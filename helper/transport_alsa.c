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
#define TRANSPORT_ALSA_DEFAULT_DEVICE_NAME "default"
#define TRANSPORT_ALSA_LIB_NAME "libasound.so.2"
#define TRANSPORT_ALSA_POOL_INPUT_EVENTS 1000u

enum {
    ALSA_SYM_SEQ_OPEN = 0,
    ALSA_SYM_SEQ_CLOSE = 1,
    ALSA_SYM_SEQ_SET_CLIENT_NAME = 2,
    ALSA_SYM_SEQ_SET_CLIENT_POOL_INPUT = 3,
    ALSA_SYM_SEQ_CREATE_SIMPLE_PORT = 4,
    ALSA_SYM_SEQ_EVENT_OUTPUT_DIRECT = 5,
    ALSA_SYM_SEQ_EVENT_INPUT = 6,
    ALSA_SYM_SEQ_POLL_DESCRIPTORS_COUNT = 7,
    ALSA_SYM_SEQ_POLL_DESCRIPTORS = 8
};

S61_STATIC_ASSERT(
    TRANSPORT_ALSA_SYM_COUNT == 9u,
    "ALSA symbol table slot count must match enum");

typedef int (*alsa_seq_open_fn)(snd_seq_t **, const char *, int, int);
typedef int (*alsa_seq_close_fn)(snd_seq_t *);
typedef int (*alsa_seq_set_client_name_fn)(snd_seq_t *, const char *);
typedef int (*alsa_seq_set_client_pool_input_fn)(snd_seq_t *, size_t);
typedef int (*alsa_seq_create_simple_port_fn)(
    snd_seq_t *,
    const char *,
    unsigned int,
    unsigned int);
typedef int (*alsa_seq_event_output_direct_fn)(snd_seq_t *, snd_seq_event_t *);
typedef int (*alsa_seq_event_input_fn)(snd_seq_t *, snd_seq_event_t **);
typedef int (*alsa_seq_poll_descriptors_count_fn)(snd_seq_t *, short);
typedef int (*alsa_seq_poll_descriptors_fn)(snd_seq_t *, struct pollfd *, unsigned int, short);

S61_STATIC_ASSERT(
    sizeof(alsa_seq_open_fn) == sizeof(void *),
    "Function pointer size must match void pointer size for dlsym");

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

static bool transport_alsa_load_symbols(transport_alsa_t *alsa)
{
    s61_assert(alsa != NULL);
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

    alsa->dl_handle = handle;
    s61_assert(alsa->dl_handle != NULL);
    return true;
}

static void transport_alsa_release(transport_alsa_t *alsa)
{
    s61_assert(alsa != NULL);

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

    memset(alsa->api_symbols, 0, sizeof(alsa->api_symbols));
    alsa->port_id = -1;
    alsa->poll_fd_cached = -1;
    alsa->is_open = false;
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

static transport_status_t transport_alsa_open_port(
    transport_alsa_t *alsa,
    const char *device_name,
    const char *port_name)
{
    s61_assert(alsa != NULL);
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

    if (!transport_alsa_load_symbols(alsa)) {
        return TRANSPORT_STATUS_ERR_IO;
    }

    transport_status_t status = transport_alsa_open_port(alsa, device_name, port_name);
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

    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, (unsigned char)alsa->port_id);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_sysex(&ev, (unsigned int)frame_bytes_len, alsa->tx_frame_bytes);

    alsa_seq_event_output_direct_fn fn_out = NULL;
    memcpy(&fn_out, &alsa->api_symbols[ALSA_SYM_SEQ_EVENT_OUTPUT_DIRECT], sizeof(fn_out));
    s61_assert(fn_out != NULL);

    int rc = fn_out((snd_seq_t *)alsa->seq_handle, &ev);
    if (rc == -EAGAIN) {
        return TRANSPORT_STATUS_ERR_OVERFLOW;
    }
    if (rc < 0) {
        return TRANSPORT_STATUS_ERR_IO;
    }
    return TRANSPORT_STATUS_OK;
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

    alsa_seq_event_input_fn fn_in = NULL;
    memcpy(&fn_in, &alsa->api_symbols[ALSA_SYM_SEQ_EVENT_INPUT], sizeof(fn_in));
    s61_assert(fn_in != NULL);

    for (size_t event_index = 0u; event_index < TRANSPORT_ALSA_RECV_EVENTS_MAX; event_index++) {
        snd_seq_event_t *ev = NULL;
        int rc = fn_in((snd_seq_t *)alsa->seq_handle, &ev);
        if (rc == -EAGAIN || ev == NULL) {
            return TRANSPORT_STATUS_EMPTY;
        }
        if (rc < 0) {
            return TRANSPORT_STATUS_ERR_IO;
        }
        if (ev->type != SND_SEQ_EVENT_SYSEX) {
            continue;
        }

        uint8_t message_type = 0u;
        size_t payload_bytes_len = 0u;
        protocol_status_t proto_status = protocol_sysex_decode(
            (const uint8_t *)ev->data.ext.ptr,
            ev->data.ext.len,
            &message_type,
            message_out->payload_bytes,
            sizeof(message_out->payload_bytes),
            &payload_bytes_len);
        if (proto_status != PROTOCOL_STATUS_OK) {
            return TRANSPORT_STATUS_ERR_MALFORMED;
        }

        s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
        message_out->message_type = message_type;
        message_out->payload_bytes_len = (uint16_t)payload_bytes_len;
        return TRANSPORT_STATUS_OK;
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
