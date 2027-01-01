#define _POSIX_C_SOURCE 200809L

#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <string.h>

#include "protocol.h"
#include "s61_assert.h"
#include "transport.h"

#define TRANSPORT_ALSA_DEFAULT_PORT_NAME "S61 Controls"
#define TRANSPORT_ALSA_NOTES_PORT_NAME "S61 Fixed Velocity"
#define TRANSPORT_ALSA_DEFAULT_DEVICE_NAME "default"
#define TRANSPORT_ALSA_LIB_NAME "libasound.so.2"
#define TRANSPORT_ALSA_POOL_INPUT_EVENTS 1000u
#define TRANSPORT_ALSA_KOMPLETE_S61_PREFIX "KOMPLETE KONTROL S61"
#define TRANSPORT_ALSA_KOMPLETE_S49_PREFIX "KOMPLETE KONTROL S49"

enum {
    ALSA_SYM_SEQ_OPEN = 0,
    ALSA_SYM_SEQ_CLOSE = 1,
    ALSA_SYM_SEQ_SET_CLIENT_NAME = 2,
    ALSA_SYM_SEQ_SET_CLIENT_POOL_INPUT = 3,
    ALSA_SYM_SEQ_CREATE_SIMPLE_PORT = 4,
    ALSA_SYM_SEQ_EVENT_OUTPUT_DIRECT = 5,
    ALSA_SYM_SEQ_EVENT_INPUT = 6,
    ALSA_SYM_SEQ_POLL_DESCRIPTORS_COUNT = 7,
    ALSA_SYM_SEQ_POLL_DESCRIPTORS = 8,

    ALSA_DRAIN_EVENT_COUNT_MAX = 32u,
    ALSA_EINTR_RETRY_COUNT_MAX = 4u,
    ALSA_STATE_SLOTS_MAX = 4u,
    ALSA_MIDI_NOTE_COUNT = 128u,
    ALSA_MIDI_VELOCITY_MAX = 127u,
    ALSA_CLIENTS_SCAN_MAX = 256u,
    ALSA_CLIENT_NAME_BYTES_MAX = 128u,
    ALSA_CLIENT_INFO_WORDS_MAX = 64u
};

S61_STATIC_ASSERT(
    TRANSPORT_ALSA_SYM_COUNT == 9u,
    "ALSA symbol table slot count must match enum");
S61_STATIC_ASSERT(
    (unsigned)ALSA_DRAIN_EVENT_COUNT_MAX <= (unsigned)TRANSPORT_ALSA_RECV_EVENTS_MAX,
    "ALSA drain bound must not exceed header constant");

typedef int (*alsa_seq_open_fn)(snd_seq_t **, const char *, int, int);
typedef int (*alsa_seq_close_fn)(snd_seq_t *);
typedef int (*alsa_seq_set_client_name_fn)(snd_seq_t *, const char *);
typedef int (*alsa_seq_set_client_pool_input_fn)(snd_seq_t *, size_t);
typedef int (*alsa_seq_create_simple_port_fn)(
    snd_seq_t *,
    const char *,
    unsigned int,
    unsigned int);
typedef int (*alsa_seq_event_output_fn)(snd_seq_t *, snd_seq_event_t *);
typedef int (*alsa_seq_drain_output_fn)(snd_seq_t *);
typedef int (*alsa_seq_event_input_fn)(snd_seq_t *, snd_seq_event_t **);
typedef int (*alsa_seq_poll_descriptors_count_fn)(snd_seq_t *, short);
typedef int (*alsa_seq_poll_descriptors_fn)(snd_seq_t *, struct pollfd *, unsigned int, short);
typedef size_t (*alsa_seq_client_info_sizeof_fn)(void);
typedef void (*alsa_seq_client_info_set_client_fn)(snd_seq_client_info_t *, int);
typedef const char *(*alsa_seq_client_info_get_name_fn)(snd_seq_client_info_t *);
typedef int (*alsa_seq_client_info_get_client_fn)(const snd_seq_client_info_t *);
typedef int (*alsa_seq_query_next_client_fn)(snd_seq_t *, snd_seq_client_info_t *);
typedef int (*alsa_seq_connect_from_fn)(snd_seq_t *, int, int, int);

S61_STATIC_ASSERT(
    sizeof(alsa_seq_open_fn) == sizeof(void *),
    "Function pointer size must match void pointer size for dlsym");
S61_STATIC_ASSERT(
    sizeof(alsa_seq_event_output_fn) == sizeof(void *),
    "Event output function pointer size must match void pointer size for dlsym");
S61_STATIC_ASSERT(
    sizeof(alsa_seq_drain_output_fn) == sizeof(void *),
    "Drain function pointer size must match void pointer size for dlsym");
S61_STATIC_ASSERT(
    sizeof(alsa_seq_connect_from_fn) == sizeof(void *),
    "Connect function pointer size must match void pointer size for dlsym");

typedef struct {
    uint8_t note;
    bool is_on;
} transport_alsa_key_event_t;

typedef struct {
    void *fn_client_info_sizeof_sym;
    void *fn_client_info_set_client_sym;
    void *fn_client_info_get_name_sym;
    void *fn_client_info_get_client_sym;
    void *fn_query_next_client_sym;
    void *fn_connect_from_sym;
} transport_alsa_key_syms_t;

/*
 * Per-instance runtime state kept file-scoped so transport_alsa_t stays compact.
 * Holds SysEx reassembly, direct keyboard listener queue, and Fixed Velocity port state.
 */
typedef struct {
    const transport_alsa_t *owner;
    void *fn_event_output_sym;
    void *fn_drain_output_sym;
    transport_alsa_key_syms_t key_syms;
    int keys_client;
    snd_seq_t *notes_seq;
    int notes_port_id;
    uint8_t fixed_velocity;
    bool played_notes[ALSA_MIDI_NOTE_COUNT];
    transport_alsa_key_event_t key_events[TRANSPORT_ALSA_KEY_EVENTS_MAX];
    uint32_t key_event_head;
    uint32_t key_event_tail;
    uint32_t key_event_count;
    uint8_t sysex_rx_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t sysex_rx_bytes_len;
    bool sysex_in_progress;
    bool sysex_overflowed;
} transport_alsa_state_t;

static transport_alsa_state_t g_alsa_states[ALSA_STATE_SLOTS_MAX];

static const char *const transport_alsa_sym_names[TRANSPORT_ALSA_SYM_COUNT] = {
    "snd_seq_open",
    "snd_seq_close",
    "snd_seq_set_client_name",
    "snd_seq_set_client_pool_input",
    "snd_seq_create_simple_port",
    "snd_seq_event_output_direct",
    "snd_seq_event_input",
    "snd_seq_poll_descriptors_count",
    "snd_seq_poll_descriptors"
};

static transport_alsa_state_t *transport_alsa_state_find(const transport_alsa_t *alsa)
{
    s61_assert(alsa != NULL);

    for (size_t index = 0u; index < ALSA_STATE_SLOTS_MAX; index++) {
        if (g_alsa_states[index].owner == alsa) {
            return &g_alsa_states[index];
        }
    }
    return NULL;
}

static void transport_alsa_state_reset(
    transport_alsa_state_t *state,
    const transport_alsa_t *owner)
{
    s61_assert(state != NULL);

    memset(state, 0, sizeof(*state));
    state->owner = owner;
    state->keys_client = -1;
    state->notes_port_id = -1;
}

static transport_alsa_state_t *transport_alsa_state_acquire(const transport_alsa_t *alsa)
{
    s61_assert(alsa != NULL);

    transport_alsa_state_t *existing = transport_alsa_state_find(alsa);
    if (existing != NULL) {
        transport_alsa_state_reset(existing, alsa);
        return existing;
    }

    for (size_t index = 0u; index < ALSA_STATE_SLOTS_MAX; index++) {
        if (g_alsa_states[index].owner == NULL) {
            transport_alsa_state_reset(&g_alsa_states[index], alsa);
            return &g_alsa_states[index];
        }
    }
    return NULL;
}

static void transport_alsa_state_release(const transport_alsa_t *alsa)
{
    s61_assert(alsa != NULL);

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    if (state != NULL) {
        memset(state, 0, sizeof(*state));
        s61_assert(state->owner == NULL);
    }
}

static void transport_alsa_sysex_reset(transport_alsa_state_t *state)
{
    s61_assert(state != NULL);

    state->sysex_rx_bytes_len = 0u;
    state->sysex_in_progress = false;
    state->sysex_overflowed = false;
    s61_assert(state->sysex_rx_bytes_len == 0u);
}

static void transport_alsa_load_key_symbols(
    void *handle,
    transport_alsa_state_t *state)
{
    s61_assert(handle != NULL);
    s61_assert(state != NULL);

    state->key_syms.fn_client_info_sizeof_sym = dlsym(handle, "snd_seq_client_info_sizeof");
    state->key_syms.fn_client_info_set_client_sym =
        dlsym(handle, "snd_seq_client_info_set_client");
    state->key_syms.fn_client_info_get_name_sym =
        dlsym(handle, "snd_seq_client_info_get_name");
    state->key_syms.fn_client_info_get_client_sym =
        dlsym(handle, "snd_seq_client_info_get_client");
    state->key_syms.fn_query_next_client_sym = dlsym(handle, "snd_seq_query_next_client");
    state->key_syms.fn_connect_from_sym = dlsym(handle, "snd_seq_connect_from");
}

static bool transport_alsa_key_syms_ready(const transport_alsa_key_syms_t *syms)
{
    s61_assert(syms != NULL);

    return syms->fn_client_info_sizeof_sym != NULL &&
        syms->fn_client_info_set_client_sym != NULL &&
        syms->fn_client_info_get_name_sym != NULL &&
        syms->fn_client_info_get_client_sym != NULL &&
        syms->fn_query_next_client_sym != NULL &&
        syms->fn_connect_from_sym != NULL;
}

static bool transport_alsa_load_symbols(
    transport_alsa_t *alsa,
    transport_alsa_state_t *state)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);
    s61_assert(alsa->dl_handle == NULL);

    void *handle = dlopen(TRANSPORT_ALSA_LIB_NAME, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) {
        return false;
    }

    for (size_t sym_index = 0u; sym_index < TRANSPORT_ALSA_SYM_COUNT; sym_index++) {
        void *symbol = dlsym(handle, transport_alsa_sym_names[sym_index]);
        if (symbol == NULL) {
            (void)dlclose(handle);
            memset(alsa->api_symbols, 0, sizeof(alsa->api_symbols));
            return false;
        }
        alsa->api_symbols[sym_index] = symbol;
    }

    void *output_sym = dlsym(handle, "snd_seq_event_output");
    void *drain_sym = dlsym(handle, "snd_seq_drain_output");
    if (output_sym == NULL || drain_sym == NULL) {
        (void)dlclose(handle);
        memset(alsa->api_symbols, 0, sizeof(alsa->api_symbols));
        return false;
    }

    state->fn_event_output_sym = output_sym;
    state->fn_drain_output_sym = drain_sym;
    transport_alsa_load_key_symbols(handle, state);
    alsa->dl_handle = handle;
    s61_assert(alsa->dl_handle != NULL);
    s61_assert(state->fn_event_output_sym != NULL);
    s61_assert(state->fn_drain_output_sym != NULL);
    return true;
}

static void transport_alsa_emit_fixed_note(
    transport_alsa_t *alsa,
    transport_alsa_state_t *state,
    uint8_t note,
    uint8_t velocity)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);
    s61_assert(note < ALSA_MIDI_NOTE_COUNT);
    s61_assert(velocity <= ALSA_MIDI_VELOCITY_MAX);

    if (state->notes_seq == NULL || state->notes_port_id < 0) {
        return;
    }

    alsa_seq_event_output_fn fn_out = NULL;
    memcpy(&fn_out, &alsa->api_symbols[ALSA_SYM_SEQ_EVENT_OUTPUT_DIRECT], sizeof(fn_out));
    if (fn_out == NULL) {
        return;
    }

    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    if (velocity > 0u) {
        snd_seq_ev_set_noteon(&ev, 0u, note, velocity);
    } else {
        snd_seq_ev_set_noteoff(&ev, 0u, note, 0u);
    }
    snd_seq_ev_set_source(&ev, (unsigned char)state->notes_port_id);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);

    for (uint32_t retry = 0u; retry < ALSA_EINTR_RETRY_COUNT_MAX; retry++) {
        if (fn_out(state->notes_seq, &ev) != -EINTR) {
            break;
        }
    }
    state->played_notes[note] = (velocity > 0u);
}

static void transport_alsa_release_played_notes(
    transport_alsa_t *alsa,
    transport_alsa_state_t *state)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);

    for (uint32_t note = 0u; note < ALSA_MIDI_NOTE_COUNT; note++) {
        if (state->played_notes[note]) {
            transport_alsa_emit_fixed_note(alsa, state, (uint8_t)note, 0u);
        }
    }
}

static void transport_alsa_release(transport_alsa_t *alsa)
{
    s61_assert(alsa != NULL);

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    if (state != NULL && state->notes_seq != NULL) {
        transport_alsa_release_played_notes(alsa, state);
    }

    if (state != NULL && state->notes_seq != NULL) {
        alsa_seq_close_fn fn_close = NULL;
        memcpy(&fn_close, &alsa->api_symbols[ALSA_SYM_SEQ_CLOSE], sizeof(fn_close));
        s61_assert(fn_close != NULL);
        (void)fn_close(state->notes_seq);
        state->notes_seq = NULL;
        state->notes_port_id = -1;
    }

    if (alsa->seq_handle != NULL) {
        alsa_seq_close_fn fn_close = NULL;
        memcpy(&fn_close, &alsa->api_symbols[ALSA_SYM_SEQ_CLOSE], sizeof(fn_close));
        s61_assert(fn_close != NULL);
        (void)fn_close((snd_seq_t *)alsa->seq_handle);
        alsa->seq_handle = NULL;
    }

    if (alsa->dl_handle != NULL) {
        (void)dlclose(alsa->dl_handle);
        alsa->dl_handle = NULL;
    }

    transport_alsa_state_release(alsa);
    memset(alsa->api_symbols, 0, sizeof(alsa->api_symbols));
    alsa->port_id = -1;
    alsa->poll_fd_cached = -1;
    alsa->is_open = false;
    s61_assert(!alsa->is_open);
}

static int transport_alsa_query_poll_fd(transport_alsa_t *alsa, snd_seq_t *seq)
{
    s61_assert(alsa != NULL);
    s61_assert(seq != NULL);

    alsa_seq_poll_descriptors_count_fn fn_count = NULL;
    alsa_seq_poll_descriptors_fn fn_fds = NULL;
    memcpy(&fn_count, &alsa->api_symbols[ALSA_SYM_SEQ_POLL_DESCRIPTORS_COUNT], sizeof(fn_count));
    memcpy(&fn_fds, &alsa->api_symbols[ALSA_SYM_SEQ_POLL_DESCRIPTORS], sizeof(fn_fds));
    s61_assert(fn_count != NULL);
    s61_assert(fn_fds != NULL);

    if (fn_count(seq, POLLIN) < 1) {
        return -1;
    }

    struct pollfd pfd;
    memset(&pfd, 0, sizeof(pfd));
    if (fn_fds(seq, &pfd, 1u, POLLIN) < 1) {
        return -1;
    }
    return pfd.fd;
}

/*
 * Open a dedicated ALSA output client for Fixed Velocity notes so MPC lists
 * "S61 Fixed Velocity" as its own MIDI device/port name. Non-fatal on error.
 */
static void transport_alsa_open_notes_client(
    transport_alsa_t *alsa,
    transport_alsa_state_t *state,
    const char *device_name)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);
    s61_assert(device_name != NULL);

    alsa_seq_open_fn fn_open = NULL;
    alsa_seq_close_fn fn_close = NULL;
    alsa_seq_set_client_name_fn fn_name = NULL;
    alsa_seq_create_simple_port_fn fn_port = NULL;
    memcpy(&fn_open, &alsa->api_symbols[ALSA_SYM_SEQ_OPEN], sizeof(fn_open));
    memcpy(&fn_close, &alsa->api_symbols[ALSA_SYM_SEQ_CLOSE], sizeof(fn_close));
    memcpy(&fn_name, &alsa->api_symbols[ALSA_SYM_SEQ_SET_CLIENT_NAME], sizeof(fn_name));
    memcpy(&fn_port, &alsa->api_symbols[ALSA_SYM_SEQ_CREATE_SIMPLE_PORT], sizeof(fn_port));

    snd_seq_t *notes_seq = NULL;
    if (fn_open(&notes_seq, device_name, SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) < 0 ||
        notes_seq == NULL) {
        state->notes_seq = NULL;
        state->notes_port_id = -1;
        return;
    }

    (void)fn_name(notes_seq, TRANSPORT_ALSA_NOTES_PORT_NAME);

    unsigned int notes_caps = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
    unsigned int type = SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION;
    int notes_port = fn_port(notes_seq, TRANSPORT_ALSA_NOTES_PORT_NAME, notes_caps, type);
    if (notes_port < 0) {
        (void)fn_close(notes_seq);
        state->notes_seq = NULL;
        state->notes_port_id = -1;
        return;
    }

    state->notes_seq = notes_seq;
    state->notes_port_id = notes_port;
}

static transport_status_t transport_alsa_open_port(
    transport_alsa_t *alsa,
    transport_alsa_state_t *state,
    const char *device_name,
    const char *port_name)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);
    s61_assert(device_name != NULL);
    s61_assert(port_name != NULL);

    alsa_seq_open_fn fn_open = NULL;
    alsa_seq_set_client_name_fn fn_name = NULL;
    alsa_seq_set_client_pool_input_fn fn_pool = NULL;
    alsa_seq_create_simple_port_fn fn_port = NULL;
    memcpy(&fn_open, &alsa->api_symbols[ALSA_SYM_SEQ_OPEN], sizeof(fn_open));
    memcpy(&fn_name, &alsa->api_symbols[ALSA_SYM_SEQ_SET_CLIENT_NAME], sizeof(fn_name));
    memcpy(&fn_pool, &alsa->api_symbols[ALSA_SYM_SEQ_SET_CLIENT_POOL_INPUT], sizeof(fn_pool));
    memcpy(&fn_port, &alsa->api_symbols[ALSA_SYM_SEQ_CREATE_SIMPLE_PORT], sizeof(fn_port));

    snd_seq_t *seq = NULL;
    if (fn_open(&seq, device_name, SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0 || seq == NULL) {
        return TRANSPORT_STATUS_ERR_IO;
    }
    alsa->seq_handle = seq;

    (void)fn_name(seq, port_name);
    (void)fn_pool(seq, TRANSPORT_ALSA_POOL_INPUT_EVENTS);

    unsigned int caps = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ |
        SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE;
    unsigned int type = SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION;
    int port_id = fn_port(seq, port_name, caps, type);
    if (port_id < 0) {
        return TRANSPORT_STATUS_ERR_IO;
    }

    transport_alsa_open_notes_client(alsa, state, device_name);

    alsa->port_id = port_id;
    alsa->poll_fd_cached = transport_alsa_query_poll_fd(alsa, seq);
    alsa->is_open = true;
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_alsa_init(void *context, const void *config)
{
    s61_assert(context != NULL);
    transport_alsa_t *alsa = (transport_alsa_t *)context;
    s61_assert(!alsa->is_open);

    const transport_alsa_config_t *cfg = (const transport_alsa_config_t *)config;
    const char *port_name = (cfg != NULL && cfg->port_name != NULL)
        ? cfg->port_name
        : TRANSPORT_ALSA_DEFAULT_PORT_NAME;
    const char *device_name = (cfg != NULL && cfg->device_name != NULL)
        ? cfg->device_name
        : TRANSPORT_ALSA_DEFAULT_DEVICE_NAME;

    transport_alsa_state_t *state = transport_alsa_state_acquire(alsa);
    if (state == NULL) {
        return TRANSPORT_STATUS_ERR_OVERFLOW;
    }

    if (!transport_alsa_load_symbols(alsa, state)) {
        transport_alsa_state_release(alsa);
        return TRANSPORT_STATUS_ERR_IO;
    }

    transport_status_t status = transport_alsa_open_port(alsa, state, device_name, port_name);
    if (status != TRANSPORT_STATUS_OK) {
        transport_alsa_release(alsa);
        return status;
    }

    s61_assert(alsa->is_open);
    s61_assert(alsa->port_id >= 0);
    return TRANSPORT_STATUS_OK;
}

static void transport_alsa_close(void *context)
{
    s61_assert(context != NULL);
    transport_alsa_t *alsa = (transport_alsa_t *)context;
    transport_alsa_release(alsa);
    s61_assert(!alsa->is_open);
}

static int transport_alsa_poll_fd(void *context)
{
    s61_assert(context != NULL);
    const transport_alsa_t *alsa = (const transport_alsa_t *)context;
    return alsa->is_open ? alsa->poll_fd_cached : -1;
}

static transport_status_t transport_alsa_map_errno(int rc)
{
    s61_assert(rc < 0);

    if (rc == -EAGAIN || rc == -EWOULDBLOCK) {
        return TRANSPORT_STATUS_ERR_OVERFLOW;
    }
    return TRANSPORT_STATUS_ERR_IO;
}

static transport_status_t transport_alsa_queue_cc_event(
    transport_alsa_t *alsa,
    const transport_alsa_state_t *state,
    uint8_t cc_number,
    uint8_t cc_value)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);
    s61_assert(cc_number <= 0x7Fu);
    s61_assert(cc_value <= 0x7Fu);

    alsa_seq_event_output_fn fn_out = NULL;
    memcpy(&fn_out, &state->fn_event_output_sym, sizeof(fn_out));
    s61_assert(fn_out != NULL);

    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, (unsigned char)alsa->port_id);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_controller(
        &ev,
        (unsigned char)PROTOCOL_CC_CHANNEL,
        (unsigned int)cc_number,
        (int)cc_value);

    int rc = -EINTR;
    for (uint32_t retry = 0u; retry < ALSA_EINTR_RETRY_COUNT_MAX; retry++) {
        rc = fn_out((snd_seq_t *)alsa->seq_handle, &ev);
        if (rc != -EINTR) {
            break;
        }
    }
    if (rc < 0) {
        return transport_alsa_map_errno(rc);
    }
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_alsa_drain_output(
    transport_alsa_t *alsa,
    const transport_alsa_state_t *state)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);

    alsa_seq_drain_output_fn fn_drain = NULL;
    memcpy(&fn_drain, &state->fn_drain_output_sym, sizeof(fn_drain));
    s61_assert(fn_drain != NULL);

    int drain_rc = -EINTR;
    for (uint32_t retry = 0u; retry < ALSA_EINTR_RETRY_COUNT_MAX; retry++) {
        drain_rc = fn_drain((snd_seq_t *)alsa->seq_handle);
        if (drain_rc != -EINTR) {
            break;
        }
    }
    if (drain_rc < 0) {
        return transport_alsa_map_errno(drain_rc);
    }
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_alsa_send(
    void *context,
    const transport_message_t *message)
{
    s61_assert(context != NULL);
    s61_assert(message != NULL);

    transport_alsa_t *alsa = (transport_alsa_t *)context;
    if (!alsa->is_open) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }
    s61_assert(alsa->seq_handle != NULL);
    s61_assert(alsa->port_id >= 0);

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    s61_assert(state != NULL);

    size_t frame_bytes_len = 0u;
    protocol_status_t proto_status = protocol_sysex_encode(
        message->message_type,
        message->payload_bytes,
        message->payload_bytes_len,
        alsa->tx_frame_bytes,
        sizeof(alsa->tx_frame_bytes),
        &frame_bytes_len);
    if (proto_status == PROTOCOL_STATUS_ERR_TOO_LONG) {
        return TRANSPORT_STATUS_ERR_OVERFLOW;
    }
    if (proto_status != PROTOCOL_STATUS_OK) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    s61_assert(frame_bytes_len >= PROTOCOL_SYSEX_OVERHEAD_BYTES);
    const uint8_t *packed_bytes = alsa->tx_frame_bytes + PROTOCOL_SYSEX_HEADER_BYTES;
    size_t packed_bytes_len = frame_bytes_len - PROTOCOL_SYSEX_OVERHEAD_BYTES;
    uint8_t checksum = protocol_cc_checksum(
        message->message_type,
        packed_bytes,
        packed_bytes_len);

    transport_status_t status = transport_alsa_queue_cc_event(
        alsa, state, PROTOCOL_CC_FRAME_START, message->message_type);
    if (status != TRANSPORT_STATUS_OK) {
        return status;
    }

    for (size_t index = 0u; index < packed_bytes_len; index++) {
        status = transport_alsa_queue_cc_event(
            alsa, state, PROTOCOL_CC_FRAME_DATA, packed_bytes[index]);
        if (status != TRANSPORT_STATUS_OK) {
            return status;
        }
    }

    status = transport_alsa_queue_cc_event(
        alsa, state, PROTOCOL_CC_FRAME_END, checksum);
    if (status != TRANSPORT_STATUS_OK) {
        return status;
    }

    return transport_alsa_drain_output(alsa, state);
}

static transport_status_t transport_alsa_decode_accumulated(
    transport_alsa_state_t *state,
    transport_message_t *message_out)
{
    s61_assert(state != NULL);
    s61_assert(message_out != NULL);
    s61_assert(state->sysex_rx_bytes_len <= PROTOCOL_SYSEX_BYTES_MAX);

    uint8_t message_type = 0u;
    size_t payload_bytes_len = 0u;
    protocol_status_t proto_status = protocol_sysex_decode(
        state->sysex_rx_bytes,
        state->sysex_rx_bytes_len,
        &message_type,
        message_out->payload_bytes,
        sizeof(message_out->payload_bytes),
        &payload_bytes_len);

    transport_alsa_sysex_reset(state);

    if (proto_status != PROTOCOL_STATUS_OK) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
    message_out->message_type = message_type;
    message_out->payload_bytes_len = (uint16_t)payload_bytes_len;
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_alsa_consume_sysex_chunk(
    transport_alsa_state_t *state,
    const uint8_t *chunk_bytes,
    size_t chunk_bytes_len,
    transport_message_t *message_out)
{
    s61_assert(state != NULL);
    s61_assert(message_out != NULL);

    if (chunk_bytes == NULL || chunk_bytes_len == 0u) {
        return TRANSPORT_STATUS_EMPTY;
    }

    for (size_t byte_index = 0u; byte_index < chunk_bytes_len; byte_index++) {
        uint8_t byte_val = chunk_bytes[byte_index];

        if (byte_val == PROTOCOL_SYSEX_START) {
            state->sysex_rx_bytes[0] = byte_val;
            state->sysex_rx_bytes_len = 1u;
            state->sysex_in_progress = true;
            state->sysex_overflowed = false;
            continue;
        }

        if (!state->sysex_in_progress) {
            continue;
        }

        if (byte_val == PROTOCOL_SYSEX_END) {
            if (state->sysex_overflowed || state->sysex_rx_bytes_len >= PROTOCOL_SYSEX_BYTES_MAX) {
                transport_alsa_sysex_reset(state);
                return TRANSPORT_STATUS_ERR_OVERFLOW;
            }
            state->sysex_rx_bytes[state->sysex_rx_bytes_len] = byte_val;
            state->sysex_rx_bytes_len++;
            return transport_alsa_decode_accumulated(state, message_out);
        }

        if (!state->sysex_overflowed) {
            if (state->sysex_rx_bytes_len < PROTOCOL_SYSEX_BYTES_MAX) {
                state->sysex_rx_bytes[state->sysex_rx_bytes_len] = byte_val;
                state->sysex_rx_bytes_len++;
            } else {
                state->sysex_overflowed = true;
            }
        }
    }

    return TRANSPORT_STATUS_EMPTY;
}

static char transport_alsa_ascii_lower(char ch)
{
    if (ch >= 'A' && ch <= 'Z') {
        return (char)(ch + ('a' - 'A'));
    }
    return ch;
}

static bool transport_alsa_prefix_eq_ci(const char *str, const char *prefix)
{
    s61_assert(str != NULL);
    s61_assert(prefix != NULL);

    for (size_t idx = 0u; idx < ALSA_CLIENT_NAME_BYTES_MAX; idx++) {
        char p = prefix[idx];
        if (p == '\0') {
            return true;
        }
        char s = str[idx];
        if (s == '\0') {
            return false;
        }
        if (transport_alsa_ascii_lower(s) != transport_alsa_ascii_lower(p)) {
            return false;
        }
    }
    return false;
}

static bool transport_alsa_is_komplete_client(const char *name)
{
    if (name == NULL) {
        return false;
    }
    return transport_alsa_prefix_eq_ci(name, TRANSPORT_ALSA_KOMPLETE_S61_PREFIX) ||
        transport_alsa_prefix_eq_ci(name, TRANSPORT_ALSA_KOMPLETE_S49_PREFIX);
}

static void transport_alsa_key_queue_push(
    transport_alsa_state_t *state,
    uint8_t note,
    bool is_on)
{
    s61_assert(state != NULL);
    s61_assert(note < ALSA_MIDI_NOTE_COUNT);
    s61_assert(state->key_event_count <= TRANSPORT_ALSA_KEY_EVENTS_MAX);

    if (state->key_event_count == TRANSPORT_ALSA_KEY_EVENTS_MAX) {
        state->key_event_head = (state->key_event_head + 1u) % TRANSPORT_ALSA_KEY_EVENTS_MAX;
        state->key_event_count--;
    }

    state->key_events[state->key_event_tail].note = note;
    state->key_events[state->key_event_tail].is_on = is_on;
    state->key_event_tail = (state->key_event_tail + 1u) % TRANSPORT_ALSA_KEY_EVENTS_MAX;
    state->key_event_count++;
    s61_assert(state->key_event_count <= TRANSPORT_ALSA_KEY_EVENTS_MAX);
}

static void transport_alsa_handle_key_event(
    transport_alsa_t *alsa,
    transport_alsa_state_t *state,
    const snd_seq_event_t *ev)
{
    s61_assert(alsa != NULL);
    s61_assert(state != NULL);
    s61_assert(ev != NULL);

    uint8_t note = (uint8_t)(ev->data.note.note & 0x7Fu);
    bool is_on = (ev->type == SND_SEQ_EVENT_NOTEON) && (ev->data.note.velocity > 0u);
    transport_alsa_key_queue_push(state, note, is_on);

    if (ev->data.note.channel != 0u) {
        return;
    }
    if (is_on && state->fixed_velocity > 0u) {
        transport_alsa_emit_fixed_note(alsa, state, note, state->fixed_velocity);
    } else if (!is_on && state->played_notes[note]) {
        transport_alsa_emit_fixed_note(alsa, state, note, 0u);
    }
}

static transport_status_t transport_alsa_recv(
    void *context,
    transport_message_t *message_out)
{
    s61_assert(context != NULL);
    s61_assert(message_out != NULL);

    transport_alsa_t *alsa = (transport_alsa_t *)context;
    if (!alsa->is_open) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }
    s61_assert(alsa->seq_handle != NULL);

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    s61_assert(state != NULL);

    alsa_seq_event_input_fn fn_in = NULL;
    memcpy(&fn_in, &alsa->api_symbols[ALSA_SYM_SEQ_EVENT_INPUT], sizeof(fn_in));
    s61_assert(fn_in != NULL);

    for (size_t event_index = 0u; event_index < ALSA_DRAIN_EVENT_COUNT_MAX; event_index++) {
        snd_seq_event_t *ev = NULL;
        int rc = fn_in((snd_seq_t *)alsa->seq_handle, &ev);
        if (rc == -EINTR) {
            continue;
        }
        if (rc == -EAGAIN || rc == -EWOULDBLOCK || ev == NULL) {
            return TRANSPORT_STATUS_EMPTY;
        }
        if (rc < 0) {
            return TRANSPORT_STATUS_ERR_IO;
        }
        if (ev->type == SND_SEQ_EVENT_PORT_UNSUBSCRIBED &&
            state->keys_client >= 0 &&
            (int)ev->data.connect.sender.client == state->keys_client) {
            state->keys_client = -1;
            transport_alsa_release_played_notes(alsa, state);
            continue;
        }
        if (state->keys_client >= 0 && (int)ev->source.client == state->keys_client) {
            if (ev->type == SND_SEQ_EVENT_NOTEON || ev->type == SND_SEQ_EVENT_NOTEOFF) {
                transport_alsa_handle_key_event(alsa, state, ev);
            }
            continue;
        }
        if (ev->type != SND_SEQ_EVENT_SYSEX) {
            continue;
        }

        transport_status_t chunk_status = transport_alsa_consume_sysex_chunk(
            state,
            (const uint8_t *)ev->data.ext.ptr,
            ev->data.ext.len,
            message_out);
        if (chunk_status != TRANSPORT_STATUS_EMPTY) {
            return chunk_status;
        }
    }

    return TRANSPORT_STATUS_EMPTY;
}

const transport_ops_t transport_alsa_ops = {
    .init = transport_alsa_init,
    .close = transport_alsa_close,
    .poll_fd = transport_alsa_poll_fd,
    .recv = transport_alsa_recv,
    .send = transport_alsa_send
};

static transport_alsa_t *transport_alsa_unwrap(transport_t *transport)
{
    if (transport == NULL || transport->ops != &transport_alsa_ops || transport->context == NULL) {
        return NULL;
    }
    transport_alsa_t *alsa = (transport_alsa_t *)transport->context;
    if (!alsa->is_open) {
        return NULL;
    }
    return alsa;
}

void transport_alsa_bind(
    transport_alsa_t *alsa,
    transport_t *transport_out)
{
    s61_assert(alsa != NULL);
    s61_assert(transport_out != NULL);

    memset(alsa, 0, sizeof(*alsa));
    alsa->port_id = -1;
    alsa->poll_fd_cached = -1;
    alsa->is_open = false;

    transport_out->ops = &transport_alsa_ops;
    transport_out->context = alsa;
}

bool transport_alsa_poll_key_event(
    transport_t *transport,
    uint8_t *note_out,
    bool *is_on_out)
{
    if (note_out == NULL || is_on_out == NULL) {
        return false;
    }

    transport_alsa_t *alsa = transport_alsa_unwrap(transport);
    if (alsa == NULL) {
        return false;
    }

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    if (state == NULL || state->key_event_count == 0u) {
        return false;
    }

    *note_out = state->key_events[state->key_event_head].note;
    *is_on_out = state->key_events[state->key_event_head].is_on;
    state->key_event_head = (state->key_event_head + 1u) % TRANSPORT_ALSA_KEY_EVENTS_MAX;
    state->key_event_count--;
    return true;
}

void transport_alsa_try_subscribe_keys(transport_t *transport)
{
    transport_alsa_t *alsa = transport_alsa_unwrap(transport);
    if (alsa == NULL || alsa->seq_handle == NULL || alsa->port_id < 0) {
        return;
    }

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    if (state == NULL || state->keys_client >= 0) {
        return;
    }
    if (!transport_alsa_key_syms_ready(&state->key_syms)) {
        return;
    }

    alsa_seq_client_info_sizeof_fn fn_sizeof = NULL;
    alsa_seq_client_info_set_client_fn fn_set_client = NULL;
    alsa_seq_client_info_get_name_fn fn_get_name = NULL;
    alsa_seq_client_info_get_client_fn fn_get_client = NULL;
    alsa_seq_query_next_client_fn fn_query_next = NULL;
    alsa_seq_connect_from_fn fn_connect_from = NULL;
    memcpy(&fn_sizeof, &state->key_syms.fn_client_info_sizeof_sym, sizeof(fn_sizeof));
    memcpy(&fn_set_client, &state->key_syms.fn_client_info_set_client_sym, sizeof(fn_set_client));
    memcpy(&fn_get_name, &state->key_syms.fn_client_info_get_name_sym, sizeof(fn_get_name));
    memcpy(&fn_get_client, &state->key_syms.fn_client_info_get_client_sym, sizeof(fn_get_client));
    memcpy(&fn_query_next, &state->key_syms.fn_query_next_client_sym, sizeof(fn_query_next));
    memcpy(&fn_connect_from, &state->key_syms.fn_connect_from_sym, sizeof(fn_connect_from));

    uint64_t info_buf[ALSA_CLIENT_INFO_WORDS_MAX];
    size_t info_size = fn_sizeof();
    if (info_size == 0u || info_size > sizeof(info_buf)) {
        return;
    }

    memset(info_buf, 0, info_size);
    snd_seq_client_info_t *client = (snd_seq_client_info_t *)info_buf;
    fn_set_client(client, -1);

    snd_seq_t *seq = (snd_seq_t *)alsa->seq_handle;
    for (uint32_t step = 0u; step < ALSA_CLIENTS_SCAN_MAX; step++) {
        if (fn_query_next(seq, client) < 0) {
            break;
        }
        if (!transport_alsa_is_komplete_client(fn_get_name(client))) {
            continue;
        }
        int client_id = fn_get_client(client);
        if (client_id < 0) {
            continue;
        }
        if (fn_connect_from(seq, alsa->port_id, client_id, 0) < 0) {
            continue;
        }
        state->keys_client = client_id;
        break;
    }
}

void transport_alsa_set_fixed_velocity(
    transport_t *transport,
    uint8_t velocity)
{
    transport_alsa_t *alsa = transport_alsa_unwrap(transport);
    if (alsa == NULL) {
        return;
    }

    transport_alsa_state_t *state = transport_alsa_state_find(alsa);
    if (state == NULL) {
        return;
    }

    state->fixed_velocity =
        (velocity <= ALSA_MIDI_VELOCITY_MAX) ? velocity : ALSA_MIDI_VELOCITY_MAX;
}
