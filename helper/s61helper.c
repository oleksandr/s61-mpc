/*
 * s61helper: Komplete Kontrol S61/S49 MK2 host daemon for MPC.
 *
 * Turns the keyboard's buttons, knobs, 4-D encoder, and touch strip (USB HID)
 * into MIDI on ALSA sequencer port "S61 Controls", provides Fixed Velocity on
 * "S61 Fixed Velocity", drives button/key LEDs, screen pages, level meters,
 * and Effects/Instrument browsing while loading libasound.so.2 at runtime.
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app/app_runtime.h"
#include "display.h"
#include "effects.h"
#include "instruments.h"
#include "levels.h"
#include "s61_assert.h"
#include "usb.h"
#include "version.h"

#define S61_PORT_NAME "S61 Controls"
#define S61_NOTES_NAME "S61 Fixed Velocity"
#define S61_LOG_PATH "/tmp/s61helper.log"
#define S61_ALSA_LIB_NAME "libasound.so.2"
#define S61_OPTIONS_START "S61 options 1:"

enum {
    S61_REPORT_ID = 0x01,
    S61_FLAG_BYTES = 8,
    S61_FLAG_BITS = S61_FLAG_BYTES * 8,
    S61_KNOB_COUNT = 8,
    S61_KNOB_BYTE = 10,
    S61_KNOB_RANGE = 1000,
    S61_KNOB_COUNTS_PER_CLICK = 8,
    S61_ENCODER_BYTE = 30,
    S61_FIRST_KEY_BYTE = 31,

    S61_ENCODER_CC = 100,
    S61_FIRST_KNOB_CC = 101,
    S61_TAKEN_CC = 109,
    S61_KEY_CC = 110,
    S61_STRIP_CC = 111,
    S61_EFFECTS_CC = 112,
    S61_SWALLOW_CC = 113,

    S61_FIRST_OPTION_CC = 70,
    S61_OPTIONS_SENT_CC = 90,
    S61_OPTION_COUNT = 20,
    S61_LAST_OPTION_VALUE = 94,

    S61_STRIP_REPORT_ID = 0x02,
    S61_STRIP_BYTE = 7,
    S61_STRIP_RANGE = 1024,
    S61_STRIP_PLAY = 6,

    S61_LIGHT_REPORT_ID = 0x80,
    S61_LIGHT_REPORT_SIZE = 80,
    S61_LIGHT_COUNT = 69,
    S61_FIRST_STRIP_LIGHT = 44,
    S61_STRIP_LIGHT_COUNT = 25,

    S61_KEY_REPORT_ID = 0x81,
    S61_KEY_REPORT_SIZE = 250,
    S61_NOTE_COUNT = 128,
    S61_LAST_COLOR = 17 * 4 + 3,
    S61_MODE_REPORT_ID = 0xA0,

    S61_BLUE = 11 * 4,
    S61_VIOLET = 13 * 4 + 3,
    S61_PAD_KEY = 72,
    S61_GREEN = 7 * 4 + 3,
    S61_PLAYED_KEY = 123,
    S61_BLUE_KEY = 124,

    S61_SYSEX_CAP = 1024,
    S61_ALSA_INPUT_POOL = 1000,
    S61_ALSA_POLL_FDS_MAX = 6,
    S61_CLIENT_INFO_WORDS = 64,
    S61_LOG_BYTES_MAX = 256u * 1024u,
    S61_STOP_ALARM_S = 2u,
    S61_SUPERVISOR_RESTARTS_MAX = 5u,
    S61_SUPERVISOR_FAST_WINDOW_S = 60,
    S61_SUPERVISOR_DELAY_S = 2u,
    S61_EFFECTS_DRAIN_MAX = 64u,
    S61_PROBE_PATH_BYTES = 128u
};

S61_STATIC_ASSERT(S61_LIGHT_COUNT + 1 <= S61_LIGHT_REPORT_SIZE, "Light report too small");
S61_STATIC_ASSERT(
    S61_FIRST_STRIP_LIGHT + S61_STRIP_LIGHT_COUNT <= S61_LIGHT_COUNT,
    "Strip lights exceed light report");
S61_STATIC_ASSERT(S61_LOG_BYTES_MAX >= 4096u, "Log cap must be at least 4 KB");

typedef int (*s61_seq_open_fn)(snd_seq_t **, const char *, int, int);
typedef int (*s61_seq_close_fn)(snd_seq_t *);
typedef int (*s61_seq_set_client_name_fn)(snd_seq_t *, const char *);
typedef int (*s61_seq_set_client_pool_input_fn)(snd_seq_t *, size_t);
typedef int (*s61_seq_create_simple_port_fn)(
    snd_seq_t *, const char *, unsigned int, unsigned int);
typedef int (*s61_seq_event_output_direct_fn)(snd_seq_t *, snd_seq_event_t *);
typedef int (*s61_seq_event_input_fn)(snd_seq_t *, snd_seq_event_t **);
typedef int (*s61_seq_poll_descriptors_count_fn)(snd_seq_t *, short);
typedef int (*s61_seq_poll_descriptors_fn)(
    snd_seq_t *, struct pollfd *, unsigned int, short);
typedef size_t (*s61_seq_client_info_sizeof_fn)(void);
typedef void (*s61_seq_client_info_set_client_fn)(snd_seq_client_info_t *, int);
typedef int (*s61_seq_query_next_client_fn)(snd_seq_t *, snd_seq_client_info_t *);
typedef const char *(*s61_seq_client_info_get_name_fn)(const snd_seq_client_info_t *);
typedef int (*s61_seq_client_info_get_client_fn)(const snd_seq_client_info_t *);
typedef int (*s61_seq_connect_from_fn)(snd_seq_t *, int, int, int);

typedef struct {
    void *dl_handle;
    s61_seq_open_fn seq_open;
    s61_seq_close_fn seq_close;
    s61_seq_set_client_name_fn set_client_name;
    s61_seq_set_client_pool_input_fn set_client_pool_input;
    s61_seq_create_simple_port_fn create_simple_port;
    s61_seq_event_output_direct_fn event_output_direct;
    s61_seq_event_input_fn event_input;
    s61_seq_poll_descriptors_count_fn poll_descriptors_count;
    s61_seq_poll_descriptors_fn poll_descriptors;
    s61_seq_client_info_sizeof_fn client_info_sizeof;
    s61_seq_client_info_set_client_fn client_info_set_client;
    s61_seq_query_next_client_fn query_next_client;
    s61_seq_client_info_get_name_fn client_info_get_name;
    s61_seq_client_info_get_client_fn client_info_get_client;
    s61_seq_connect_from_fn connect_from;
} s61_alsa_api_t;

static const unsigned char g_take_report[3] = {S61_MODE_REPORT_ID, 0x00, 0x10};
static const unsigned char g_give_report[3] = {S61_MODE_REPORT_ID, 0x93, 0x00};

static s61_alsa_api_t g_alsa;
static snd_seq_t *g_seq;
static int g_port = -1;
static unsigned char g_lights[S61_LIGHT_REPORT_SIZE] = {S61_LIGHT_REPORT_ID};
static int g_lights_changed;
static unsigned char g_note_lights[S61_NOTE_COUNT];
static unsigned char g_key_lights[S61_KEY_REPORT_SIZE] = {S61_KEY_REPORT_ID};
static unsigned char g_held[S61_NOTE_COUNT];

static snd_seq_t *g_notes_seq;
static int g_notes_port = -1;
static int g_velocity_wanted;
static int g_velocity_now;
static int g_swallow_asked;
static unsigned char g_played[S61_NOTE_COUNT];
static int g_first_key = 36;
static int g_keys_client = -1;

static int g_want_takeover;
static volatile sig_atomic_t g_open_fd = -1;
static volatile sig_atomic_t g_taken_fd = -1;
static volatile sig_atomic_t g_stopping;
static volatile sig_atomic_t g_supervisor_child_pid = -1;
static volatile sig_atomic_t g_supervisor_stop;

static int g_knobs_known;
static int g_strip_sent;
static int g_strip_at;
static int g_strip_next;
static bool g_log_file_owned;
static int g_levels_sink_ctx = 1;

static char g_options_path[PATH_MAX];
static int g_options[S61_OPTION_COUNT];
static int g_option_count;
static pthread_mutex_t g_options_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_options_wait = PTHREAD_COND_INITIALIZER;
static int g_options_waiting;
static int g_options_busy;
static int g_options_failed;

static unsigned char g_sysex[S61_SYSEX_CAP];
static unsigned g_sysex_length;

void logf_(const char *fmt, ...);

static void s61_rotate_log_if_needed(void)
{
    if (!g_log_file_owned) {
        return;
    }
    struct stat st;
    if (fstat(STDERR_FILENO, &st) == 0 && st.st_size >= (off_t)S61_LOG_BYTES_MAX) {
        (void)fflush(stderr);
        if (ftruncate(STDERR_FILENO, 0) == 0) {
            (void)lseek(STDERR_FILENO, 0, SEEK_SET);
        }
    }
}

void logf_(const char *fmt, ...)
{
    s61_assert(fmt != NULL);
    s61_rotate_log_if_needed();

    struct timespec ts = {0, 0};
    int rc = clock_gettime(CLOCK_MONOTONIC, &ts);
    s61_assert(rc == 0);
    (void)fprintf(stderr, "[%6ld.%03ld] ", (long)ts.tv_sec, ts.tv_nsec / 1000000L);
    va_list ap;
    va_start(ap, fmt);
    (void)vfprintf(stderr, fmt, ap);
    va_end(ap);
    (void)fputc('\n', stderr);
    (void)fflush(stderr);
}

static int64_t s61_monotonic_ms(void)
{
    struct timespec ts = {0, 0};
    int rc = clock_gettime(CLOCK_MONOTONIC, &ts);
    s61_assert(rc == 0);
    return ((int64_t)ts.tv_sec * 1000LL) + ((int64_t)ts.tv_nsec / 1000000LL);
}

static bool s61_load_sym(void *handle, const char *name, void *fn_out, size_t fn_size)
{
    s61_assert(handle != NULL);
    s61_assert(name != NULL);
    s61_assert(fn_out != NULL);
    s61_assert(fn_size == sizeof(void *));

    void *sym = dlsym(handle, name);
    if (sym == NULL) {
        return false;
    }
    (void)memcpy(fn_out, &sym, fn_size);
    return true;
}

static bool s61_alsa_load_client_syms(void *h, s61_alsa_api_t *api)
{
    const struct {
        const char *name;
        void *dst;
        size_t size;
    } syms[] = {
        {"snd_seq_client_info_sizeof", &api->client_info_sizeof, sizeof(api->client_info_sizeof)},
        {
            "snd_seq_client_info_set_client",
            &api->client_info_set_client,
            sizeof(api->client_info_set_client)
        },
        {"snd_seq_query_next_client", &api->query_next_client, sizeof(api->query_next_client)},
        {
            "snd_seq_client_info_get_name",
            &api->client_info_get_name,
            sizeof(api->client_info_get_name)
        },
        {
            "snd_seq_client_info_get_client",
            &api->client_info_get_client,
            sizeof(api->client_info_get_client)
        },
        {"snd_seq_connect_from", &api->connect_from, sizeof(api->connect_from)}
    };
    for (size_t i = 0u; i < sizeof(syms) / sizeof(syms[0]); i++) {
        if (!s61_load_sym(h, syms[i].name, syms[i].dst, syms[i].size)) {
            return false;
        }
    }
    return true;
}

static bool s61_alsa_load(s61_alsa_api_t *api)
{
    s61_assert(api != NULL);
    (void)memset(api, 0, sizeof(*api));

    void *h = dlopen(S61_ALSA_LIB_NAME, RTLD_LAZY | RTLD_LOCAL);
    if (h == NULL) {
        return false;
    }
    const struct {
        const char *name;
        void *dst;
        size_t size;
    } syms[] = {
        {"snd_seq_open", &api->seq_open, sizeof(api->seq_open)},
        {"snd_seq_close", &api->seq_close, sizeof(api->seq_close)},
        {"snd_seq_set_client_name", &api->set_client_name, sizeof(api->set_client_name)},
        {
            "snd_seq_set_client_pool_input",
            &api->set_client_pool_input,
            sizeof(api->set_client_pool_input)
        },
        {"snd_seq_create_simple_port", &api->create_simple_port, sizeof(api->create_simple_port)},
        {
            "snd_seq_event_output_direct",
            &api->event_output_direct,
            sizeof(api->event_output_direct)
        },
        {"snd_seq_event_input", &api->event_input, sizeof(api->event_input)},
        {
            "snd_seq_poll_descriptors_count",
            &api->poll_descriptors_count,
            sizeof(api->poll_descriptors_count)
        },
        {"snd_seq_poll_descriptors", &api->poll_descriptors, sizeof(api->poll_descriptors)}
    };

    for (size_t i = 0u; i < sizeof(syms) / sizeof(syms[0]); i++) {
        if (!s61_load_sym(h, syms[i].name, syms[i].dst, syms[i].size)) {
            (void)dlclose(h);
            (void)memset(api, 0, sizeof(*api));
            return false;
        }
    }
    if (!s61_alsa_load_client_syms(h, api)) {
        (void)dlclose(h);
        (void)memset(api, 0, sizeof(*api));
        return false;
    }
    api->dl_handle = h;
    return true;
}

static void s61_alsa_unload(s61_alsa_api_t *api)
{
    s61_assert(api != NULL);
    if (api->dl_handle != NULL) {
        (void)dlclose(api->dl_handle);
    }
    (void)memset(api, 0, sizeof(*api));
}

static bool s61_open_seq(void)
{
    if (!s61_alsa_load(&g_alsa)) {
        return false;
    }
    if (g_alsa.seq_open(&g_seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) {
        g_seq = NULL;
        return false;
    }
    (void)g_alsa.set_client_name(g_seq, S61_PORT_NAME);
    (void)g_alsa.set_client_pool_input(g_seq, S61_ALSA_INPUT_POOL);
    unsigned int caps = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ |
        SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE;
    unsigned int ptype = SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION;
    g_port = g_alsa.create_simple_port(g_seq, S61_PORT_NAME, caps, ptype);
    return g_port >= 0;
}

static void s61_open_notes(void)
{
    s61_assert(g_alsa.seq_open != NULL);
    if (g_alsa.seq_open(&g_notes_seq, "default", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) < 0) {
        g_notes_seq = NULL;
        return;
    }
    (void)g_alsa.set_client_name(g_notes_seq, S61_NOTES_NAME);
    unsigned int caps = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
    unsigned int ptype = SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION;
    g_notes_port = g_alsa.create_simple_port(g_notes_seq, S61_NOTES_NAME, caps, ptype);
}

static void s61_play_fixed_note(int note, int velocity)
{
    s61_assert(note >= 0 && note < S61_NOTE_COUNT);
    if (g_notes_port < 0 || g_notes_seq == NULL) {
        return;
    }
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    if (velocity > 0) {
        snd_seq_ev_set_noteon(&ev, 0, (unsigned char)note, (unsigned char)velocity);
    } else {
        snd_seq_ev_set_noteoff(&ev, 0, (unsigned char)note, 0);
    }
    snd_seq_ev_set_source(&ev, (unsigned char)g_notes_port);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    (void)g_alsa.event_output_direct(g_notes_seq, &ev);
    g_played[note] = (unsigned char)(velocity > 0 ? 1 : 0);
}

static void s61_send_event(snd_seq_event_t *ev)
{
    s61_assert(ev != NULL);
    s61_assert(g_seq != NULL);
    s61_assert(g_port >= 0);
    snd_seq_ev_set_source(ev, (unsigned char)g_port);
    snd_seq_ev_set_subs(ev);
    snd_seq_ev_set_direct(ev);
    (void)g_alsa.event_output_direct(g_seq, ev);
}

static void s61_send_note(int note, int on)
{
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    if (on != 0) {
        snd_seq_ev_set_noteon(&ev, 0, (unsigned char)note, 127);
    } else {
        snd_seq_ev_set_noteoff(&ev, 0, (unsigned char)note, 0);
    }
    s61_send_event(&ev);
}

static void s61_send_cc(int cc, int value)
{
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_controller(&ev, 0, (unsigned int)cc, value);
    s61_send_event(&ev);
}

static int s61_keys_down(void)
{
    for (int note = 0; note < S61_NOTE_COUNT; note++) {
        if (g_held[note] != 0) {
            return 1;
        }
    }
    return 0;
}

static void s61_settle_velocity(void)
{
    if (g_velocity_wanted == 0 || g_keys_client < 0) {
        if (g_velocity_now != 0 || g_swallow_asked != 0) {
            s61_send_cc(S61_SWALLOW_CC, 0);
        }
        g_velocity_now = 0;
        g_swallow_asked = 0;
    } else if (g_velocity_now != 0) {
        g_velocity_now = g_velocity_wanted;
    } else if (g_swallow_asked == 0 && g_notes_port >= 0 && s61_keys_down() == 0) {
        g_swallow_asked = 1;
        s61_send_cc(S61_SWALLOW_CC, 127);
    }
}

static void s61_swallowed(void)
{
    if (g_swallow_asked == 0) {
        return;
    }
    g_swallow_asked = 0;
    if (s61_keys_down() != 0) {
        s61_send_cc(S61_SWALLOW_CC, 0);
    } else {
        g_velocity_now = g_velocity_wanted;
    }
}

static void s61_key_played(int note, int down)
{
    s61_assert(note >= 0 && note < S61_NOTE_COUNT);
    g_held[note] = (unsigned char)(down != 0 ? 1 : 0);
    if (down != 0 && g_velocity_now != 0) {
        s61_play_fixed_note(note, g_velocity_now);
    } else if (down == 0 && g_played[note] != 0) {
        s61_play_fixed_note(note, 0);
    }
    if (down == 0) {
        s61_settle_velocity();
    }
}

static void s61_forget_keys(void)
{
    g_keys_client = -1;
    for (int note = 0; note < S61_NOTE_COUNT; note++) {
        if (g_played[note] != 0) {
            s61_play_fixed_note(note, 0);
        }
    }
    (void)memset(g_held, 0, sizeof(g_held));
    s61_settle_velocity();
}

static void s61_listen_to_keys(void)
{
    if (keyboard_model == NULL || keyboard_model->client == NULL) {
        return;
    }
    const char *name = keyboard_model->client;
    size_t name_len = strlen(name);
    size_t info_sz = g_alsa.client_info_sizeof();
    uint64_t info_buf[S61_CLIENT_INFO_WORDS];
    s61_assert(info_sz > 0u && info_sz <= sizeof(info_buf));
    (void)memset(info_buf, 0, info_sz);

    snd_seq_client_info_t *client = (snd_seq_client_info_t *)(void *)info_buf;
    g_alsa.client_info_set_client(client, -1);
    while (g_keys_client < 0 && g_alsa.query_next_client(g_seq, client) >= 0) {
        const char *cname = g_alsa.client_info_get_name(client);
        if (cname == NULL || strncasecmp(cname, name, name_len) != 0) {
            continue;
        }
        int id = g_alsa.client_info_get_client(client);
        if (g_alsa.connect_from(g_seq, g_port, id, 0) < 0) {
            continue;
        }
        g_keys_client = id;
        logf_("listening to the keys");
        s61_settle_velocity();
    }
}

static int s61_write_report(
    int fd, const unsigned char *report, size_t size, const char *what)
{
    s61_assert(report != NULL);
    s61_assert(size > 0u);
    s61_assert(what != NULL);
    if (keyboard_write(fd, report, size) == (ssize_t)size) {
        return 1;
    }
    logf_("%s: write failed: %s", what, strerror(errno));
    return 0;
}

static void s61_send_lights(int fd)
{
    g_lights_changed = 0;
    if (g_taken_fd >= 0) {
        (void)s61_write_report(fd, g_lights, sizeof(g_lights), "lights");
    }
}

static unsigned char s61_key_color(int note)
{
    s61_assert(note >= 0 && note < S61_NOTE_COUNT);
    unsigned char value = g_note_lights[note];
    if (value >= S61_BLUE_KEY) {
        return g_held[note] != 0
            ? (unsigned char)S61_VIOLET
            : (unsigned char)(S61_BLUE + value - S61_BLUE_KEY);
    }
    if (value == S61_PLAYED_KEY) {
        return g_held[note] != 0 ? (unsigned char)S61_VIOLET : (unsigned char)S61_GREEN;
    }
    if (value < S61_PAD_KEY) {
        return value;
    }
    value = (unsigned char)(value - S61_PAD_KEY);
    return (unsigned char)((value / 3 + 1) * 4 + (g_held[note] != 0 ? 3 : value % 3));
}

static void s61_send_key_lights(int fd)
{
    unsigned char now[S61_KEY_REPORT_SIZE] = {S61_KEY_REPORT_ID};
    int key_count = (keyboard_model != NULL) ? keyboard_model->keys : 61;
    for (int key = 0; key < key_count && g_first_key + key < S61_NOTE_COUNT; key++) {
        now[1 + key] = s61_key_color(g_first_key + key);
    }
    if (g_taken_fd < 0 || memcmp(now, g_key_lights, sizeof(now)) == 0) {
        return;
    }
    if (s61_write_report(fd, now, sizeof(now), "key lights")) {
        (void)memcpy(g_key_lights, now, sizeof(now));
    }
}

static void s61_take_over(int fd)
{
    if (!s61_write_report(fd, g_take_report, sizeof(g_take_report), "take over")) {
        return;
    }
    if (g_taken_fd < 0) {
        logf_("controls taken over");
        g_knobs_known = 0;
        g_strip_sent = 0;
        g_strip_next = 0;
        g_key_lights[1] = 0xFF;
    }
    g_taken_fd = (sig_atomic_t)fd;
    s61_send_lights(fd);
    s61_send_key_lights(fd);
    display_connect();
    g_velocity_wanted = 0;
    g_velocity_now = 0;
    g_swallow_asked = 0;
    s61_send_cc(S61_TAKEN_CC, 127);
}

static void s61_give_back(void)
{
    int fd = (int)g_taken_fd;
    if (fd < 0) {
        return;
    }
    display_disconnect();
    static const unsigned char dark[S61_LIGHT_REPORT_SIZE] = {S61_LIGHT_REPORT_ID};
    (void)s61_write_report(fd, dark, sizeof(dark), "lights");
    (void)memset(g_note_lights, 0, sizeof(g_note_lights));
    s61_send_key_lights(fd);
    if (s61_write_report(fd, g_give_report, sizeof(g_give_report), "give back")) {
        logf_("controls given back");
    }
    g_taken_fd = -1;
    s61_send_cc(S61_TAKEN_CC, 0);
}

static void s61_load_options(void)
{
    char line[300] = "";
    char *p = line + sizeof(S61_OPTIONS_START) - 1;
    int values[S61_OPTION_COUNT] = {0};
    int count = 0;
    FILE *f = (g_options_path[0] != '\0') ? fopen(g_options_path, "r") : NULL;
    if (f == NULL) {
        return;
    }
    if (fgets(line, (int)sizeof(line), f) == NULL) {
        line[0] = '\0';
    }
    (void)fclose(f);
    if (strncmp(line, S61_OPTIONS_START, sizeof(S61_OPTIONS_START) - 1) != 0) {
        return;
    }
    for (;;) {
        char *end = NULL;
        long value = strtol(p, &end, 10);
        if (end == p) {
            break;
        }
        if (count == S61_OPTION_COUNT || value < 0 || value > S61_LAST_OPTION_VALUE) {
            return;
        }
        values[count++] = (int)value;
        p = end;
    }
    if (strcmp(p, " .\n") != 0) {
        return;
    }
    (void)memcpy(g_options, values, sizeof(g_options));
    g_option_count = count;
}

static int s61_write_options(const int *values, int count)
{
    size_t path_len = strlen(g_options_path);
    char next[PATH_MAX + 8];
    char line[300];
    if (path_len == 0u || path_len + 5u >= sizeof(next)) {
        return 0;
    }
    (void)memcpy(next, g_options_path, path_len);
    (void)memcpy(next + path_len, ".new", 5u);

    int n = snprintf(line, sizeof(line), "%s", S61_OPTIONS_START);
    for (int i = 0; i < count && n > 0 && (size_t)n < sizeof(line); i++) {
        n += snprintf(line + n, sizeof(line) - (size_t)n, " %d", values[i]);
    }
    if (n > 0 && (size_t)n < sizeof(line)) {
        n += snprintf(line + n, sizeof(line) - (size_t)n, " .\n");
    }
    if (n <= 0 || (size_t)n >= sizeof(line)) {
        return 0;
    }
    int fd = open(next, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        return 0;
    }
    int good = (write(fd, line, (size_t)n) == (ssize_t)n) && (fsync(fd) == 0);
    if (close(fd) != 0) {
        good = 0;
    }
    if (good != 0 && rename(next, g_options_path) == 0) {
        char *slash = strrchr(next, '/');
        if (slash != NULL) {
            *slash = '\0';
        }
        fd = open(next, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0) {
            (void)fsync(fd);
            (void)close(fd);
        }
        return 1;
    }
    int saved_err = errno;
    (void)unlink(next);
    errno = saved_err;
    return 0;
}

static void *s61_options_thread(void *unused)
{
    (void)unused;
    (void)pthread_mutex_lock(&g_options_lock);
    for (;;) {
        while (g_options_waiting == 0) {
            (void)pthread_cond_wait(&g_options_wait, &g_options_lock);
        }
        int values[S61_OPTION_COUNT];
        int count = g_option_count;
        (void)memcpy(values, g_options, sizeof(values));
        g_options_waiting = 0;
        g_options_busy = 1;
        (void)pthread_mutex_unlock(&g_options_lock);

        int good = s61_write_options(values, count);
        if (good == 0) {
            logf_("options not saved: %s", strerror(errno));
        }

        (void)pthread_mutex_lock(&g_options_lock);
        g_options_busy = 0;
        g_options_failed = (good == 0) ? 1 : 0;
    }
    return NULL;
}

static void s61_save_options(const unsigned char *value, unsigned n)
{
    int values[S61_OPTION_COUNT] = {0};
    if (n < 1u || n > S61_OPTION_COUNT || g_options_path[0] == '\0') {
        return;
    }
    for (unsigned i = 0; i < n; i++) {
        values[i] = (int)value[i] - 32;
        if (values[i] < 0 || values[i] > S61_LAST_OPTION_VALUE) {
            return;
        }
    }
    static int started;
    pthread_t thread;
    if (started == 0 && pthread_create(&thread, NULL, s61_options_thread, NULL) == 0) {
        (void)pthread_detach(thread);
        started = 1;
    }
    (void)pthread_mutex_lock(&g_options_lock);
    if (g_option_count != (int)n || memcmp(g_options, values, sizeof(values)) != 0 ||
        (g_options_failed != 0 && g_options_busy == 0)) {
        (void)memcpy(g_options, values, sizeof(values));
        g_option_count = (int)n;
        g_options_waiting = 1;
        (void)pthread_cond_signal(&g_options_wait);
    }
    (void)pthread_mutex_unlock(&g_options_lock);
}

static void s61_send_options(void)
{
    for (int i = 0; i < g_option_count; i++) {
        s61_send_cc(S61_FIRST_OPTION_CC + i, g_options[i]);
    }
    s61_send_cc(S61_OPTIONS_SENT_CC, g_option_count);
}

static void s61_find_options(void)
{
    ssize_t n = readlink("/proc/self/exe", g_options_path, sizeof(g_options_path) - 1u);
    g_options_path[n > 0 ? (size_t)n : 0u] = '\0';
    char *slash = strrchr(g_options_path, '/');
    if (slash == NULL ||
        (size_t)(slash + 1 - g_options_path) + sizeof("options.txt") > sizeof(g_options_path)) {
        g_options_path[0] = '\0';
        return;
    }
    (void)strcpy(slash + 1, "samples.txt");
    samples_remember(g_options_path);
    (void)strcpy(slash + 1, "options.txt");
    s61_load_options();
}

static void s61_read_texts(const unsigned char *p, const unsigned char *end)
{
    while (end - p >= 3) {
        if (p[0] < 32 || p[1] < 32 || p[2] < 32) {
            return;
        }
        unsigned slot = (unsigned)(p[0] - 32u) * 64u + (unsigned)(p[1] - 32u);
        unsigned length = (unsigned)(p[2] - 32u);
        unsigned out_n = 0u;
        char text[128];
        p += 3;
        if (length > (size_t)(end - p) || length > sizeof(text)) {
            return;
        }
        for (unsigned i = 0; i < length; i++) {
            if (p[i] == 2 && i + 1 < length) {
                text[out_n++] = (char)(p[++i] + 128);
            } else {
                text[out_n++] = (char)p[i];
            }
        }
        display_set(slot, text, out_n);
        p += length;
    }
}

static unsigned char s61_color_byte(unsigned char value)
{
    return (value >= 4 && value <= S61_LAST_COLOR) ? value : 0;
}

static void s61_handle_sysex_lights(int fd, int command, const unsigned char *payload, unsigned len)
{
    if (command == 4) {
        if (len != S61_NOTE_COUNT) {
            return;
        }
        for (int note = 0; note < S61_NOTE_COUNT; note++) {
            unsigned char v = payload[note];
            g_note_lights[note] = (v >= S61_PAD_KEY && v < 128) ? v : s61_color_byte(v);
        }
        if (fd >= 0) {
            s61_send_key_lights(fd);
        }
        return;
    }
    if (command == 5) {
        if (len != S61_STRIP_LIGHT_COUNT) {
            return;
        }
        for (int i = 0; i < S61_STRIP_LIGHT_COUNT; i++) {
            unsigned char *light = &g_lights[1 + S61_FIRST_STRIP_LIGHT + i];
            unsigned char next_c = s61_color_byte(payload[i]);
            if (*light != next_c) {
                g_lights_changed = 1;
            }
            *light = next_c;
        }
    }
}

static void s61_handle_sysex(int fd)
{
    static const unsigned char id[] = {0xF0, 0x7D, 0x53, 0x36, 0x31};
    if (g_sysex_length < sizeof(id) + 2u || memcmp(g_sysex, id, sizeof(id)) != 0) {
        return;
    }
    int command = g_sysex[sizeof(id)];
    const unsigned char *payload = g_sysex + sizeof(id) + 1u;
    unsigned payload_len = g_sysex_length - (unsigned)sizeof(id) - 2u;

    if (command == 3) {
        s61_read_texts(payload, payload + payload_len);
    } else if (command == 4 || command == 5) {
        s61_handle_sysex_lights(fd, command, payload, payload_len);
    } else if (command == 6) {
        s61_save_options(payload, payload_len);
    } else if (command == 7) {
        effects_command(payload, payload_len);
    } else if (command == 1) {
        s61_send_options();
        g_want_takeover = 1;
        if (fd >= 0) {
            s61_take_over(fd);
        }
    } else if (command == 8 && payload_len == 1u) {
        int value = payload[0];
        if (value == 2) {
            s61_swallowed();
        } else {
            g_velocity_wanted = (value > 2) ? value : 0;
            s61_settle_velocity();
        }
    } else if (command == 2) {
        g_want_takeover = 0;
        g_velocity_wanted = 0;
        s61_settle_velocity();
        s61_give_back();
    }
}

static void s61_read_sysex(int fd, const unsigned char *data, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        if (data[i] == 0xF0) {
            g_sysex_length = 0u;
        }
        if (g_sysex_length < sizeof(g_sysex)) {
            g_sysex[g_sysex_length] = data[i];
        }
        g_sysex_length++;
        if (data[i] == 0xF7) {
            if (g_sysex_length <= sizeof(g_sysex)) {
                s61_handle_sysex(fd);
            }
            g_sysex_length = 0u;
        }
    }
}

static void s61_read_seq(int fd)
{
    snd_seq_event_t *ev = NULL;
    int keys_changed = 0;
    while (g_alsa.event_input(g_seq, &ev) >= 0 && ev != NULL) {
        if (g_keys_client >= 0 && ev->source.client == g_keys_client) {
            if (ev->type != SND_SEQ_EVENT_NOTEON && ev->type != SND_SEQ_EVENT_NOTEOFF) {
                continue;
            }
            int note = ev->data.note.note & 127;
            int down = (ev->type == SND_SEQ_EVENT_NOTEON && ev->data.note.velocity > 0) ? 1 : 0;
            if (down != 0) {
                s61_send_cc(S61_KEY_CC, note);
            }
            if (ev->data.note.channel == 0) {
                s61_key_played(note, down);
            }
            keys_changed = 1;
            continue;
        }
        if (ev->type == SND_SEQ_EVENT_SYSEX) {
            s61_read_sysex(fd, (const unsigned char *)ev->data.ext.ptr, ev->data.ext.len);
        }
        if (ev->type != SND_SEQ_EVENT_CONTROLLER) {
            continue;
        }
        unsigned light = ev->data.control.param;
        int value = ev->data.control.value;
        if (light >= S61_LIGHT_COUNT || value < 0 || value > 127 ||
            g_lights[1 + light] == (unsigned char)value) {
            continue;
        }
        g_lights[1 + light] = (unsigned char)value;
        g_lights_changed = 1;
    }
    if (g_lights_changed != 0 && fd >= 0) {
        s61_send_lights(fd);
    }
    if (keys_changed != 0 && fd >= 0) {
        s61_send_key_lights(fd);
    }
}

static void s61_send_flag_changes(const unsigned char *was, const unsigned char *now)
{
    for (int bit = 0; bit < S61_FLAG_BITS; bit++) {
        int a = (was[bit / 8] >> (bit % 8)) & 1;
        int b = (now[bit / 8] >> (bit % 8)) & 1;
        if (a != b) {
            s61_send_note(bit, b);
        }
    }
}

static int s61_knob_clicks(int was, int now)
{
    int delta = now - was;
    if (delta > S61_KNOB_RANGE / 2) {
        delta -= S61_KNOB_RANGE;
    }
    if (delta < -S61_KNOB_RANGE / 2) {
        delta += S61_KNOB_RANGE;
    }
    return delta / S61_KNOB_COUNTS_PER_CLICK;
}

static void s61_send_strip(int position)
{
    int value = (position > 0) ? (1 + (position - 1) * 126 / (S61_STRIP_RANGE - 1)) : 0;
    g_strip_at = position;
    if (value != g_strip_sent) {
        s61_send_cc(S61_STRIP_CC, value);
    }
    g_strip_sent = value;
}

static void s61_read_strip(int position)
{
    if (position > S61_STRIP_RANGE) {
        position = S61_STRIP_RANGE;
    }
    if (position == 0 || g_strip_sent == 0) {
        g_strip_next = 0;
        s61_send_strip(position);
        return;
    }
    int moved = abs(g_strip_next - g_strip_at);
    if (g_strip_next > 0 &&
        (moved >= S61_STRIP_PLAY || g_strip_next == 1 || g_strip_next == S61_STRIP_RANGE)) {
        s61_send_strip(g_strip_next);
    }
    g_strip_next = position;
}

static int s61_read_hid(
    int fd, unsigned char *flags, int *encoder, int *knobs, int *have_start)
{
    unsigned char buf[64];
    ssize_t r = keyboard_read(fd, buf, sizeof(buf));
    if (r < 0) {
        if (errno == EINTR || errno == EAGAIN) {
            return 0;
        }
        logf_("read ended: %s", strerror(errno));
        return -1;
    }
    if (r > S61_STRIP_BYTE + 1 && buf[0] == S61_STRIP_REPORT_ID) {
        if (g_taken_fd >= 0) {
            s61_read_strip(buf[S61_STRIP_BYTE] | (buf[S61_STRIP_BYTE + 1] << 8));
        }
        return 1;
    }
    if (r <= S61_ENCODER_BYTE || buf[0] != S61_REPORT_ID) {
        return 0;
    }

    int enc = buf[S61_ENCODER_BYTE] & 0x0F;
    int position[S61_KNOB_COUNT];
    for (int k = 0; k < S61_KNOB_COUNT; k++) {
        position[k] = buf[S61_KNOB_BYTE + 2 * k] | (buf[S61_KNOB_BYTE + 2 * k + 1] << 8);
    }
    if (*have_start == 0) {
        *encoder = enc;
        g_knobs_known = 0;
        *have_start = 1;
        logf_("first report: %d bytes, encoder %d", (int)r, enc);
    }
    if (g_knobs_known == 0) {
        (void)memcpy(knobs, position, sizeof(position));
    }
    g_knobs_known = 1;

    if (r > S61_FIRST_KEY_BYTE && buf[S61_FIRST_KEY_BYTE] < S61_NOTE_COUNT &&
        buf[S61_FIRST_KEY_BYTE] != g_first_key) {
        g_first_key = buf[S61_FIRST_KEY_BYTE];
        s61_send_key_lights(fd);
    }
    s61_send_flag_changes(flags, buf + 1);
    (void)memcpy(flags, buf + 1, S61_FLAG_BYTES);

    int delta = (enc - *encoder) & 0x0F;
    if (delta >= 8) {
        delta -= 16;
    }
    *encoder = enc;
    if (delta != 0) {
        s61_send_cc(S61_ENCODER_CC, delta > 0 ? delta : 128 + delta);
    }
    for (int k = 0; k < S61_KNOB_COUNT; k++) {
        int clicks = s61_knob_clicks(knobs[k], position[k]);
        knobs[k] = (knobs[k] + clicks * S61_KNOB_COUNTS_PER_CLICK + S61_KNOB_RANGE) %
            S61_KNOB_RANGE;
        if (clicks != 0 && g_taken_fd >= 0) {
            s61_send_cc(S61_FIRST_KNOB_CC + k, clicks > 0 ? clicks : 128 + clicks);
        }
    }
    return 1;
}

static void s61_levels_on_levels(
    void *ctx, const struct mixer_view *view, const int meter_levels[9][2])
{
    s61_assert(ctx != NULL);
    s61_assert(view != NULL);
    s61_assert(meter_levels != NULL);
    (void)ctx;
    display_levels(view, meter_levels);
}

static void s61_levels_on_parts(
    void *ctx, const struct mixer_view *view, int track, const char *digits)
{
    s61_assert(ctx != NULL);
    s61_assert(view != NULL);
    s61_assert(track >= 0 && track < 8);
    s61_assert(digits != NULL);
    (void)ctx;
    display_parts(view, track, digits);
}

static void s61_levels_on_copy(
    void *ctx,
    unsigned number,
    int from,
    int to,
    uint32_t picture[SCREEN_H][CANVAS_W])
{
    s61_assert(ctx != NULL);
    s61_assert(number > 0u);
    s61_assert(from >= 0 && to >= from && to <= SCREEN_H);
    (void)ctx;
    display_copy(number, from, to, picture);
}

static void s61_levels_on_copies(void *ctx, int possible)
{
    s61_assert(ctx != NULL);
    s61_assert(possible == 0 || possible == 1);
    (void)ctx;
    display_copies(possible);
}

static void s61_levels_on_wave(void *ctx, unsigned number, const struct wave *wave)
{
    s61_assert(ctx != NULL);
    s61_assert(number > 0u);
    (void)ctx;
    display_wave(number, wave);
}

static void s61_levels_on_name(void *ctx, int which, const struct name_picture *name)
{
    s61_assert(ctx != NULL);
    s61_assert(which >= 0);
    s61_assert(name != NULL);
    (void)ctx;
    display_name(which, name);
}

static void s61_levels_on_forget_names(void *ctx)
{
    s61_assert(ctx != NULL);
    (void)ctx;
    display_forget_names();
}

static void s61_levels_on_effect_event(void *ctx, int answer)
{
    s61_assert(ctx != NULL);
    (void)ctx;
    effects_say(answer);
}

static void s61_levels_on_scale_seen(void *ctx, const char *root, const char *name)
{
    s61_assert(ctx != NULL);
    s61_assert(root != NULL);
    s61_assert(name != NULL);
    (void)ctx;
    effects_scale_seen(root, name);
}

static const levels_sink_t g_levels_sink = {
    .on_levels = s61_levels_on_levels,
    .on_parts = s61_levels_on_parts,
    .on_copy = s61_levels_on_copy,
    .on_copies = s61_levels_on_copies,
    .on_wave = s61_levels_on_wave,
    .on_name = s61_levels_on_name,
    .on_forget_names = s61_levels_on_forget_names,
    .on_effect_event = s61_levels_on_effect_event,
    .on_scale_seen = s61_levels_on_scale_seen
};

static void s61_on_stop(int s)
{
    if ((s == SIGTERM || s == SIGINT || s == SIGHUP) && g_stopping == 0) {
        g_stopping = 1;
        (void)alarm(S61_STOP_ALARM_S);
        return;
    }
    if (s == SIGSEGV || s == SIGBUS) {
        levels_fault();
    }
    char line[] = "stopped by signal 00\n";
    line[18] = (char)('0' + (s / 10) % 10);
    line[19] = (char)('0' + s % 10);
    if (write(STDERR_FILENO, line, sizeof(line) - 1u) < 0) {
        /* Best-effort diagnostic write inside signal handler. */
    }
    static const unsigned char dark_keys[S61_KEY_REPORT_SIZE] = {S61_KEY_REPORT_ID};
    int tfd = (int)g_taken_fd;
    if (tfd >= 0 && memcmp(g_key_lights, dark_keys, sizeof(dark_keys)) != 0) {
        (void)keyboard_write(tfd, dark_keys, sizeof(dark_keys));
    }
    if (tfd >= 0) {
        (void)keyboard_write(tfd, g_give_report, sizeof(g_give_report));
    }
    int ofd = (int)g_open_fd;
    if (ofd >= 0) {
        keyboard_release(ofd);
    }
    _exit(g_stopping != 0 ? APP_RUNTIME_EXIT_OK : APP_RUNTIME_EXIT_FAULT);
}

static void s61_install_signals(void)
{
    static const int stops[] = {
        SIGTERM, SIGINT, SIGHUP, SIGALRM, SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL
    };
    struct sigaction sa;
    (void)memset(&sa, 0, sizeof(sa));
    sa.sa_handler = s61_on_stop;
    (void)sigemptyset(&sa.sa_mask);
    for (size_t i = 0u; i < sizeof(stops) / sizeof(stops[0]); i++) {
        int rc = sigaction(stops[i], &sa, NULL);
        s61_assert(rc == 0);
    }
    struct sigaction ign;
    (void)memset(&ign, 0, sizeof(ign));
    ign.sa_handler = SIG_IGN;
    (void)sigemptyset(&ign.sa_mask);
    s61_assert(sigaction(SIGPIPE, &ign, NULL) == 0);
}

static void s61_detach(void)
{
    pid_t pid = fork();
    if (pid < 0) {
        _exit(APP_RUNTIME_EXIT_ERROR);
    }
    if (pid > 0) {
        _exit(APP_RUNTIME_EXIT_OK);
    }
    (void)setsid();
    for (int fd = 3; fd < 256; fd++) {
        (void)close(fd);
    }
    int null_fd = open("/dev/null", O_RDWR);
    int log_fd = open(S61_LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (null_fd >= 0) {
        (void)dup2(null_fd, STDIN_FILENO);
        if (null_fd > STDERR_FILENO) {
            (void)close(null_fd);
        }
    }
    if (log_fd >= 0) {
        (void)dup2(log_fd, STDOUT_FILENO);
        (void)dup2(log_fd, STDERR_FILENO);
        if (log_fd > STDERR_FILENO) {
            (void)close(log_fd);
        }
        g_log_file_owned = true;
    }
    sigset_t none;
    (void)sigemptyset(&none);
    (void)sigprocmask(SIG_SETMASK, &none, NULL);
    for (int sig = 1; sig < NSIG; sig++) {
        (void)signal(sig, SIG_DFL);
    }
    (void)signal(SIGPIPE, SIG_IGN);
    struct sched_param sp = {0};
    (void)sched_setscheduler(0, SCHED_OTHER, &sp);
    if (chdir("/") != 0) {
        /* Non-fatal if root directory is inaccessible. */
    }
}

static int s61_claim_single_instance(void)
{
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return 0;
    }
    struct sockaddr_un addr;
    (void)memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    const char name[] = "\0s61helper";
    (void)memcpy(addr.sun_path, name, sizeof(name) - 1u);
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + sizeof(name) - 1u);
    if (bind(fd, (struct sockaddr *)&addr, len) != 0) {
        (void)close(fd);
        return 0;
    }
    return 1;
}

static void s61_supervisor_signal(int signal_num)
{
    g_supervisor_stop = 1;
    pid_t child_pid = (pid_t)g_supervisor_child_pid;
    if (child_pid > 0) {
        (void)kill(child_pid, signal_num);
    }
}

static void s61_supervisor_run(void)
{
    struct sigaction sa;
    (void)memset(&sa, 0, sizeof(sa));
    sa.sa_handler = s61_supervisor_signal;
    (void)sigemptyset(&sa.sa_mask);
    s61_assert(sigaction(SIGTERM, &sa, NULL) == 0);
    s61_assert(sigaction(SIGINT, &sa, NULL) == 0);

    app_supervisor_t sup;
    app_supervisor_init(
        &sup,
        S61_SUPERVISOR_RESTARTS_MAX,
        S61_SUPERVISOR_FAST_WINDOW_S,
        S61_SUPERVISOR_DELAY_S);

    for (;;) {
        int64_t start_ms = s61_monotonic_ms();
        pid_t child_pid = fork();
        if (child_pid == 0) {
            return;
        }
        if (child_pid < 0) {
            logf_("nothing starts it again after a fault: %s", strerror(errno));
            return;
        }
        g_supervisor_child_pid = (sig_atomic_t)child_pid;
        int status = 0;
        while (waitpid(child_pid, &status, 0) < 0) {
            if (errno != EINTR) {
                _exit(APP_RUNTIME_EXIT_ERROR);
            }
        }
        g_supervisor_child_pid = -1;

        int exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : APP_RUNTIME_EXIT_FAULT;
        bool signaled = WIFSIGNALED(status);
        int64_t elapsed_s = (s61_monotonic_ms() - start_ms) / 1000LL;
        uint32_t delay_s = 0u;
        app_supervisor_action_t decision = app_supervisor_decide(
            &sup, exit_code, signaled, g_supervisor_stop != 0, elapsed_s, &delay_s);
        if (decision == APP_SUPERVISOR_STOP_OK) {
            _exit(APP_RUNTIME_EXIT_OK);
        }
        if (decision == APP_SUPERVISOR_STOP_ERROR) {
            logf_("failed %u times, not started again", sup.rapid_fail_count);
            _exit(APP_RUNTIME_EXIT_ERROR);
        }
        logf_("started again after a fault");
        (void)sleep(delay_s);
    }
}

static void s61_drain_effects(void)
{
    for (uint32_t i = 0u; i < S61_EFFECTS_DRAIN_MAX; i++) {
        int answer = effects_answer();
        if (answer == 0) {
            break;
        }
        s61_send_cc(S61_EFFECTS_CC, answer);
    }
}

static void s61_run_loop(int fd, unsigned char *flags)
{
    int have_start = 0;
    int encoder = 0;
    int knobs[S61_KNOB_COUNT] = {0};

    if (fd >= 0 && g_want_takeover != 0) {
        s61_take_over(fd);
    }
    int64_t until = s61_monotonic_ms() + 1000LL;
    int nseq = g_alsa.poll_descriptors_count(g_seq, POLLIN);
    if (nseq < 0 || nseq > S61_ALSA_POLL_FDS_MAX) {
        nseq = 0;
    }

    for (;;) {
        struct pollfd pfd[8];
        int n = 0;
        if (fd >= 0) {
            pfd[n++] = (struct pollfd){.fd = fd, .events = KEYBOARD_READY, .revents = 0};
        }
        int seq_first = n;
        n += g_alsa.poll_descriptors(g_seq, pfd + n, (unsigned)nseq, POLLIN);
        pfd[n] = (struct pollfd){.fd = effects_fd(), .events = POLLIN, .revents = 0};

        if (g_stopping != 0) {
            s61_forget_keys();
            s61_give_back();
            if (g_open_fd >= 0) {
                keyboard_release((int)g_open_fd);
            }
            logf_("stopped");
            _exit(APP_RUNTIME_EXIT_OK);
        }
        if (fd >= 0 && g_keys_client < 0) {
            s61_listen_to_keys();
        }
        int64_t left = until - s61_monotonic_ms();
        if (fd < 0 && left <= 0) {
            return;
        }
        int timeout_ms = (fd < 0) ? (int)left : (g_keys_client < 0 ? 1000 : -1);
        int ready = poll(pfd, (nfds_t)n + 1u, timeout_ms);
        if (ready < 0 && errno != EINTR) {
            return;
        }
        if (ready <= 0) {
            continue;
        }

        s61_drain_effects();
        for (int i = seq_first; i < n; i++) {
            if ((pfd[i].revents & POLLIN) != 0) {
                s61_read_seq(fd);
                break;
            }
        }
        if (fd >= 0 && (pfd[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            logf_("keyboard gone");
            return;
        }
        if (fd >= 0 && (pfd[0].revents & KEYBOARD_READY) != 0 &&
            s61_read_hid(fd, flags, &encoder, knobs, &have_start) < 0) {
            return;
        }
    }
}

static void s61_use_keyboard(int fd)
{
    static const unsigned char all_off[S61_FLAG_BYTES];
    unsigned char flags[S61_FLAG_BYTES] = {0};
    s61_run_loop(fd, flags);

    int was_taken = (g_taken_fd >= 0) ? 1 : 0;
    g_taken_fd = -1;
    s61_forget_keys();
    g_first_key = 36;
    (void)memset(g_key_lights + 1, 0, sizeof(g_key_lights) - 1u);
    if (was_taken != 0) {
        s61_send_cc(S61_TAKEN_CC, 0);
    }
    s61_send_flag_changes(flags, all_off);
    if (was_taken != 0) {
        display_disconnect();
    }
}

static const char *s61_arch_name(void)
{
#if defined(__aarch64__)
    return "aarch64";
#elif defined(__arm__)
    return "armv7";
#else
    return "host";
#endif
}

static void s61_probe_alsa(void)
{
    s61_alsa_api_t probe_api;
    if (!s61_alsa_load(&probe_api)) {
        (void)printf("alsa: unavailable (dlopen failed)\n");
        return;
    }
    snd_seq_t *probe_seq = NULL;
    int rc = probe_api.seq_open(&probe_seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK);
    if (rc >= 0 && probe_seq != NULL) {
        struct pollfd pfd = {.fd = -1, .events = 0, .revents = 0};
        (void)probe_api.poll_descriptors(probe_seq, &pfd, 1u, POLLIN);
        (void)probe_api.seq_close(probe_seq);
        (void)printf("alsa: ok poll_fd=%d\n", pfd.fd);
    } else {
        (void)printf("alsa: unavailable rc=%d\n", rc);
    }
    s61_alsa_unload(&probe_api);
}

static int s61_run_probe(void)
{
    unsigned ptr_bits = (unsigned)(sizeof(void *) * 8u);
    s61_assert(ptr_bits == 32u || ptr_bits == 64u);
    (void)printf("s61helper %s (%u-bit, %s)\n", VERSION, ptr_bits, s61_arch_name());

    char usb_path[S61_PROBE_PATH_BYTES];
    usb_path[0] = '\0';
    errno = 0;
    int usb_fd = usb_open(usb_path, sizeof(usb_path));
    if (usb_fd >= 0) {
        const struct keyboard_model *model = keyboard_model;
        const char *mname = (model != NULL && model->name != NULL) ? model->name : "unknown";
        int keys = (model != NULL) ? model->keys : 0;
        (void)close(usb_fd);
        (void)printf("usb: model=%s keys=%d path=%s\n", mname, keys, usb_path);
    } else {
        int usb_err = errno;
        (void)printf(
            "usb: model=none keys=0 path=none errno=%d (%s)\n", usb_err, strerror(usb_err));
    }

    s61_probe_alsa();

    levels_stats_t fb_stats;
    (void)memset(&fb_stats, 0, sizeof(fb_stats));
    levels_get_stats(&fb_stats);
    (void)printf(
        "framebuffer: buffers_mapped=%d upright=%d faults=%u borrow_attempts=%u last_errno=%d\n",
        fb_stats.buffers_mapped,
        fb_stats.upright_detected,
        fb_stats.fault_count,
        fb_stats.borrow_attempts,
        fb_stats.last_errno);
    (void)fflush(stdout);
    return APP_RUNTIME_EXIT_OK;
}

static void s61_serve_forever(void)
{
    int last_error = 0;
    for (;;) {
        char path[64];
        int fd = keyboard_open(path, sizeof(path));
        if (fd >= 0) {
            const char *mname = (keyboard_model != NULL) ? keyboard_model->name : "S61";
            logf_("reading %s, %s", path, mname);
            last_error = 0;
            g_open_fd = (sig_atomic_t)fd;
            s61_use_keyboard(fd);
            keyboard_close(fd);
            g_open_fd = -1;
        } else if (errno != ENODEV && errno != last_error) {
            last_error = errno;
            logf_("cannot use the keyboard at %s: %s", path, strerror(errno));
        }
        s61_run_loop(-1, NULL);
    }
}

int main(int argc, char **argv)
{
    s61_assert(argc >= 0);
    s61_assert(argv != NULL || argc == 0);

    if (argc > 1 && argv != NULL && argv[1] != NULL && strcmp(argv[1], "--probe") == 0) {
        return s61_run_probe();
    }

    bool detached = (argc > 1 && argv != NULL && argv[1] != NULL &&
        strcmp(argv[1], "--detach") == 0);
    if (detached) {
        s61_detach();
        if (s61_claim_single_instance() == 0) {
            logf_("already running");
            return APP_RUNTIME_EXIT_OK;
        }
        if (ftruncate(STDERR_FILENO, 0) != 0) {
            /* Keep existing log content if truncation fails. */
        }
        s61_supervisor_run();
    }

    s61_install_signals();
    if (!detached && s61_claim_single_instance() == 0) {
        logf_("already running");
        return APP_RUNTIME_EXIT_OK;
    }

    logf_("s61helper %s", VERSION);
    if (!s61_open_seq()) {
        logf_("could not open the ALSA sequencer");
        return APP_RUNTIME_EXIT_ERROR;
    }
    s61_open_notes();
    if (g_notes_port < 0) {
        logf_("no Fixed Velocity: no port for its notes");
    }
    s61_find_options();
    levels_set_sink(&g_levels_sink, &g_levels_sink_ctx);
    if (!display_start()) {
        logf_("the screens stay off: no thread");
    } else if (!levels_start()) {
        logf_("no meters: no thread");
    }
    if (!effects_start()) {
        logf_("no Effects page: %s", strerror(errno));
    }
    logf_("sequencer port \"%s\" open", S61_PORT_NAME);

    s61_serve_forever();
    return APP_RUNTIME_EXIT_OK;
}
