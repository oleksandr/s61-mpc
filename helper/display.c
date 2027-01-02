// Sends the pages of screens.c to the S61's two screens: USB interface 3, bulk endpoint 3.
//
// A picture takes up to about 35 ms to send, so this runs on a thread of its own and the knobs
// and buttons never wait for it. Changes that arrive meanwhile are drawn together the next time.
// Only that thread uses screens.c.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "display.h"
#include "meters.h"
#include "s61_assert.h"
#include "screens.h"
#include "usb.h"
#include "wave.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <linux/usbdevice_fs.h>

#define INTERFACE 3
#define ENDPOINT 0x03
#define PIECE 16384                  /* bytes per transfer, a whole number of USB packets */
#define TIMEOUT_MS 500               /* for one piece */
#define FRAME_MS 40                  /* at most 25 pictures a second */
#define RETRY_MS 1000
#define MAX_ERRORS 5                 /* in a row, then screens rest until next connection */
#define NAMES_MAX 20                 /* queued sequence names under copy_lock */

S61_STATIC_ASSERT(PIECE > 0, "USB bulk transfer piece must be positive");
S61_STATIC_ASSERT(PIECE <= DISPLAY_MESSAGE_MAX, "USB piece must fit display message buffer");
S61_STATIC_ASSERT(NAMES_MAX > 0, "sequence name queue capacity must be positive");
S61_STATIC_ASSERT(S_OUT_LEVEL == S_LEVEL + 8, "level slots must be 8 tracks plus main");
S61_STATIC_ASSERT(S_SONG_PARTS + 8 <= SLOT_COUNT, "song part slots must fit SLOT_COUNT");
S61_STATIC_ASSERT(SCREEN_W * 2 == CANVAS_W, "canvas width must equal two screens");

void logf_(const char *fmt, ...);

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int connected, waiting, busy;         /* waiting: there is something new to draw */
static int claimed;                          /* this program has the screens */
static int gave_up;                          /* the screens rest until the next connection */
static unsigned connection;                  /* counts connections */

static char texts[SLOT_COUNT][SLOT_SIZE];    /* newest texts, and which are not drawn yet */
static unsigned char fresh[SLOT_COUNT];

static uint32_t copy[SCREEN_H][CANVAS_W];    /* MPC window copy and its dirty row range */
static int copy_from = SCREEN_H, copy_to;
static pthread_mutex_t copy_lock = PTHREAD_MUTEX_INITIALIZER; /* never wait for lock with it */
static unsigned copy_number = 1;             /* counts windows, or times one was asked for */
static int copies;                           /* there is somebody who makes them */
static struct wave wave;                     /* the waveform of the page sound */
static int wave_new;                         /* 1 = not drawn yet, -1 = none any more */

static struct { int which; struct name_picture picture; } new_names[NAMES_MAX];
static int new_name_count, names_forgotten;

static uint16_t picture[SCREEN_H][CANVAS_W], shown[SCREEN_H][CANVAS_W];
static int have_shown[2];                    /* shown holds what this screen displays */
static unsigned char message[DISPLAY_MESSAGE_MAX];

typedef struct {
    int fd;
    int errors;
    unsigned mine;
    double last;
} screen_worker_t;

static screen_worker_t g_worker = { .fd = -1 };
static int g_thread_started;
static display_usb_ops_t g_usb_ops;
static void *g_usb_ops_ctx;
static int g_usb_ops_set;

static void lock_mutex(pthread_mutex_t *mutex) {
    s61_assert(mutex != NULL);
    int rc = pthread_mutex_lock(mutex);
    s61_assert(rc == 0);
}

static void unlock_mutex(pthread_mutex_t *mutex) {
    s61_assert(mutex != NULL);
    int rc = pthread_mutex_unlock(mutex);
    s61_assert(rc == 0);
}

static void wait_cond(pthread_cond_t *cond, pthread_mutex_t *mutex) {
    s61_assert(cond != NULL);
    s61_assert(mutex != NULL);
    int rc = pthread_cond_wait(cond, mutex);
    s61_assert(rc == 0);
}

static void broadcast_cond(pthread_cond_t *cond) {
    s61_assert(cond != NULL);
    int rc = pthread_cond_broadcast(cond);
    s61_assert(rc == 0);
}

#ifndef DISPLAY_TEST
// Open the keyboard's USB device and claim the screens. Returns -1 if that is not possible.
static int open_screens(void) {
    char path[64];
    int fd = usb_open(path, sizeof path);
    if (fd < 0) {
        if (path[0]) logf_("screens: %s: %s", path, strerror(errno));
        return -1;
    }
    s61_assert(keyboard_model != NULL);
    unsigned interface = INTERFACE;
    screens_model(keyboard_model->name);
    if (ioctl(fd, USBDEVFS_CLAIMINTERFACE, &interface) == 0) {
        s61_assert(fd >= 0);
        return fd;
    }
    logf_("screens: claim failed: %s", strerror(errno));
    (void)close(fd);
    return -1;
}

static void close_screens(int fd) {
    s61_assert(fd >= 0);
    unsigned interface = INTERFACE;
    (void)ioctl(fd, USBDEVFS_RELEASEINTERFACE, &interface);
    (void)close(fd);
}

// Returns 0 when the whole message has gone out.
static int transfer(int fd, unsigned char *data, int length) {
    s61_assert(fd >= 0);
    s61_assert(data != NULL);
    s61_assert(length >= 0);
    s61_assert(length <= DISPLAY_MESSAGE_MAX);
    while (length > 0) {
        unsigned chunk = length < PIECE ? (unsigned)length : PIECE;
        struct usbdevfs_bulktransfer piece = {
            .ep = ENDPOINT, .len = chunk, .timeout = TIMEOUT_MS, .data = data
        };
        int sent = ioctl(fd, USBDEVFS_BULK, &piece);
        if (sent <= 0) {
            int error = sent < 0 ? errno : EIO;
            unsigned endpoint = ENDPOINT;
            if (error == EPIPE) (void)ioctl(fd, USBDEVFS_CLEAR_HALT, &endpoint);
            return error;
        }
        s61_assert(sent <= length);
        data += sent;
        length -= sent;
    }
    s61_assert(length == 0);
    return 0;
}
#else
static int open_screens(void);
static void close_screens(int fd);
static int transfer(int fd, unsigned char *data, int length);
#endif

static double now_ms(void) {
    struct timespec t;
    int rc = clock_gettime(CLOCK_MONOTONIC, &t);
    s61_assert(rc == 0);
    double ms = (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
    s61_assert(ms >= 0.0);
    return ms;
}

static void sleep_ms(double ms) {
    if (ms <= 0.0) return;
    s61_assert(ms <= 60000.0);
    time_t secs = (time_t)(ms / 1e3);
    long nsecs = (long)((ms - 1e3 * (double)secs) * 1e6);
    if (nsecs < 0) nsecs = 0;
    if (nsecs >= 1000000000L) nsecs = 999999999L;
    struct timespec t = {secs, nsecs};
    (void)nanosleep(&t, NULL);
}

static int do_open_screens(void) {
    if (g_usb_ops_set && g_usb_ops.open_screens != NULL) {
        return g_usb_ops.open_screens(g_usb_ops_ctx);
    }
    return open_screens();
}

static void do_close_screens(int fd) {
    s61_assert(fd >= 0);
    if (g_usb_ops_set && g_usb_ops.close_screens != NULL) {
        g_usb_ops.close_screens(g_usb_ops_ctx, fd);
        return;
    }
    close_screens(fd);
}

static int do_transfer(int fd, unsigned char *data, int length) {
    s61_assert(fd >= 0);
    s61_assert(data != NULL);
    s61_assert(length >= 0);
    s61_assert(length <= DISPLAY_MESSAGE_MAX);
    if (g_usb_ops_set && g_usb_ops.transfer != NULL) {
        return g_usb_ops.transfer(g_usb_ops_ctx, fd, data, length);
    }
    return transfer(fd, data, length);
}

static double do_now_ms(void) {
    if (g_usb_ops_set && g_usb_ops.now_ms != NULL) {
        return g_usb_ops.now_ms(g_usb_ops_ctx);
    }
    return now_ms();
}

static void do_sleep_ms(double ms) {
    if (g_usb_ops_set && g_usb_ops.sleep_ms != NULL) {
        g_usb_ops.sleep_ms(g_usb_ops_ctx, ms);
        return;
    }
    sleep_ms(ms);
}

// Send both screens. Returns 0, or the error.
static int send_picture(int fd) {
    s61_assert(fd >= 0);
    for (int screen = 0; screen < 2; screen++) {
        int n = screens_encode(message, screen, picture, have_shown[screen] ? shown : NULL);
        s61_assert(n >= 0);
        s61_assert(n <= DISPLAY_MESSAGE_MAX);
        if (n == 0) continue;
        have_shown[screen] = 0;              // unknown until all of it has arrived
        int error = do_transfer(fd, message, n);
        if (error) return error;
        for (int y = 0; y < SCREEN_H; y++) {
            memcpy(
                shown[y] + screen * SCREEN_W,
                picture[y] + screen * SCREEN_W,
                SCREEN_W * sizeof(uint16_t));
        }
        have_shown[screen] = 1;
    }
    return 0;
}

// With lock held. Resets device state on disconnect or reconnect.
static void run_screens_reset(screen_worker_t *w) {
    s61_assert(w != NULL);
    if (w->fd >= 0) do_close_screens(w->fd);
    w->fd = -1;
    claimed = 0;
    w->errors = 0;
    w->mine = connection;
    have_shown[0] = 0;
    have_shown[1] = 0;
    screens_redraw_all();
}

// With lock held. Snapshots pending texts, waveform, window copy, and sequence names; unlocks lock.
static void run_screens_collect(
    char new_texts[SLOT_COUNT][SLOT_SIZE],
    unsigned char is_new[SLOT_COUNT])
{
    s61_assert(new_texts != NULL);
    s61_assert(is_new != NULL);
    busy = 1;
    waiting = 0;
    memcpy(new_texts, texts, sizeof texts);
    memcpy(is_new, fresh, sizeof fresh);
    memset(fresh, 0, sizeof fresh);
    if (wave_new) screens_wave(wave_new > 0 ? &wave : NULL);
    wave_new = 0;
    unlock_mutex(&lock);

    lock_mutex(&copy_lock);
    s61_assert(new_name_count >= 0);
    s61_assert(new_name_count <= NAMES_MAX);
    screens_window(copy_from, copy_to, copy);
    copy_from = SCREEN_H;
    copy_to = 0;
    if (names_forgotten) screens_forget_names();
    names_forgotten = 0;
    for (int i = 0; i < new_name_count; i++) {
        screens_name(new_names[i].which, &new_names[i].picture);
    }
    new_name_count = 0;
    unlock_mutex(&copy_lock);
}

// Draws and transmits one frame. Returns 0 on success or an errno value on failure.
static int run_screens_send_frame(
    char new_texts[SLOT_COUNT][SLOT_SIZE],
    const unsigned char is_new[SLOT_COUNT],
    int *fd,
    int *errors,
    double start,
    double *last)
{
    s61_assert(fd != NULL);
    s61_assert(errors != NULL);
    s61_assert(last != NULL);
    for (unsigned slot = 0; slot < SLOT_COUNT; slot++) {
        if (is_new[slot]) {
            screens_set(slot, new_texts[slot], (unsigned)strlen(new_texts[slot]));
        }
    }
    screens_draw(picture);
    if (*fd < 0) *fd = do_open_screens();
    int error = *fd < 0 ? ENODEV : send_picture(*fd);
    if (error) {
        if (*fd >= 0) {
            logf_("screens: %s", strerror(error));
            do_close_screens(*fd);
        }
        *fd = -1;
        have_shown[0] = 0;
        have_shown[1] = 0;
        if (++(*errors) == MAX_ERRORS) {
            logf_("screens: giving up until the keyboard is plugged in again");
        }
    } else if (*last == 0.0 || *errors) {
        logf_("screens: first picture took %.0f ms", do_now_ms() - start);
        *errors = 0;
    }
    *last = do_now_ms();
    return error;
}

// With lock held. Collects pending state, unlocks, draws and sends one frame, updates status
// under lock, and returns 0 on success or an errno value on failure (with lock unlocked).
static int run_screens_execute_locked(screen_worker_t *w, double *out_start) {
    static char new_texts[SLOT_COUNT][SLOT_SIZE];
    static unsigned char is_new[SLOT_COUNT];
    s61_assert(w != NULL);
    s61_assert(out_start != NULL);

    run_screens_collect(new_texts, is_new);

    double start = do_now_ms();
    *out_start = start;
    int error = run_screens_send_frame(new_texts, is_new, &w->fd, &w->errors, start, &w->last);

    lock_mutex(&lock);
    claimed = w->fd >= 0;
    busy = 0;                            // sleeping holds up nobody
    if (error) waiting = 1;
    if (w->errors >= MAX_ERRORS && w->mine == connection) gave_up = 1;
    broadcast_cond(&changed);
    unlock_mutex(&lock);
    return error;
}

static void *run_screens(void *unused) {
    (void)unused;
#if defined(__linux__)
    (void)setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 5); // MPC's own work goes first
#endif

    // Intentional daemon event loop: runs for the lifetime of the helper process, sleeping on
    // `changed` when idle or disconnected.
    for (;;) {
        lock_mutex(&lock);
        busy = 0;
        broadcast_cond(&changed);
        while (connected
                   ? !waiting || (g_worker.errors >= MAX_ERRORS && g_worker.mine == connection)
                   : g_worker.fd < 0) {
            wait_cond(&changed, &lock);
        }
        if (!connected || g_worker.mine != connection) {
            run_screens_reset(&g_worker);
            if (!connected) {
                broadcast_cond(&changed);
                unlock_mutex(&lock);
                continue;
            }
        }
        double start = 0.0;
        int error = run_screens_execute_locked(&g_worker, &start);
        do_sleep_ms(error ? RETRY_MS : FRAME_MS - (g_worker.last - start));
    }
    return NULL;
}

void display_set_usb_ops(const display_usb_ops_t *ops, void *ctx) {
    lock_mutex(&lock);
    if (ops != NULL) {
        g_usb_ops = *ops;
        g_usb_ops_ctx = ctx;
        g_usb_ops_set = 1;
    } else {
        memset(&g_usb_ops, 0, sizeof g_usb_ops);
        g_usb_ops_ctx = NULL;
        g_usb_ops_set = 0;
    }
    unlock_mutex(&lock);
}

void display_reset_state(void) {
    s61_assert(!g_thread_started);
    lock_mutex(&lock);
    connected = 0;
    waiting = 0;
    busy = 0;
    claimed = 0;
    gave_up = 0;
    connection = 0;
    memset(texts, 0, sizeof texts);
    memset(fresh, 0, sizeof fresh);
    copy_number = 1;
    copies = 0;
    memset(&wave, 0, sizeof wave);
    wave_new = 0;
    memset(picture, 0, sizeof picture);
    memset(shown, 0, sizeof shown);
    have_shown[0] = 0;
    have_shown[1] = 0;
    memset(message, 0, sizeof message);
    g_worker.fd = -1;
    g_worker.errors = 0;
    g_worker.mine = 0;
    g_worker.last = 0.0;
    g_usb_ops_set = 0;
    memset(&g_usb_ops, 0, sizeof g_usb_ops);
    g_usb_ops_ctx = NULL;
    unlock_mutex(&lock);

    lock_mutex(&copy_lock);
    memset(copy, 0, sizeof copy);
    copy_from = SCREEN_H;
    copy_to = 0;
    memset(new_names, 0, sizeof new_names);
    new_name_count = 0;
    names_forgotten = 0;
    unlock_mutex(&copy_lock);

    for (unsigned slot = 0; slot < SLOT_COUNT; slot++) {
        screens_set(slot, "", 0);
    }
    screens_wave(NULL);
    screens_forget_names();
    screens_redraw_all();
}

int display_flush_once(void) {
    s61_assert(!g_thread_started);
    lock_mutex(&lock);
    if (!connected) {
        if (g_worker.fd >= 0) run_screens_reset(&g_worker);
        broadcast_cond(&changed);
        unlock_mutex(&lock);
        return 0;
    }
    if (g_worker.mine != connection) {
        run_screens_reset(&g_worker);
    }
    if (!waiting || (g_worker.errors >= MAX_ERRORS && g_worker.mine == connection)) {
        unlock_mutex(&lock);
        return 0;
    }
    double start = 0.0;
    int error = run_screens_execute_locked(&g_worker, &start);
    return error ? -error : 1;
}

int display_start(void) {
    pthread_t thread;
    lock_mutex(&lock);
    g_thread_started = 1;
    unlock_mutex(&lock);
    int rc = pthread_create(&thread, NULL, run_screens, NULL);
    if (rc != 0) {
        lock_mutex(&lock);
        g_thread_started = 0;
        unlock_mutex(&lock);
    }
    return rc == 0;
}

// With lock held. Returns 1 if the text is a new one.
static int set_text(unsigned slot, const char *text, unsigned length) {
    s61_assert(slot < SLOT_COUNT);
    s61_assert(length < SLOT_SIZE);
    s61_assert(text != NULL || length == 0);
    if (strlen(texts[slot]) == length && (length == 0 || memcmp(texts[slot], text, length) == 0)) {
        return 0;
    }
    if (length > 0) memcpy(texts[slot], text, length);
    texts[slot][length] = '\0';
    fresh[slot] = 1;
    waiting = 1;
    broadcast_cond(&changed);
    return 1;
}

// With lock held.
static void forget_levels(void) {
    for (unsigned i = S_LEVEL; i <= S_OUT_LEVEL; i++) set_text(i, "", 0);
    for (unsigned i = 0; i < 8; i++) set_text(S_SONG_PARTS + i, "", 0);
}

// With lock held. Another window: nothing is known about its copy yet.
static void forget_copy(void) {
    set_text(S_COPY, "0", copies ? 0 : 1);
    if (++copy_number == 0) copy_number = 1;
    s61_assert(copy_number != 0);
}

void display_set(unsigned slot, const char *text, unsigned length) {
    s61_assert(text != NULL || length == 0);
    // The levels, the copy and the parts of the song do not come from the script.
    if (slot >= SLOT_COUNT ||
        (slot >= S_LEVEL && slot <= S_OUT_LEVEL) ||
        slot == S_COPY ||
        (slot >= S_SONG_PARTS && slot < S_SONG_PARTS + 8)) {
        return;
    }
    if (length >= SLOT_SIZE) length = SLOT_SIZE - 1;
    lock_mutex(&lock);
    // Levels that belong to other tracks go away at once.
    if (set_text(slot, text, length)) {
        if (slot == S_PAGE || slot == S_FIRST_TRACK || slot == S_METERS) forget_levels();
        if (slot == S_WINDOW) forget_copy();
        if (slot == S_WINDOW && !length) wave_new = -1;
    }
    unlock_mutex(&lock);
}

// With lock held.
static int look_at_mixer(struct mixer_view *view) {
    s61_assert(view != NULL);
    memset(view, 0, sizeof *view);
    int with_meters = strcmp(texts[S_PAGE], "mixer") == 0 ||
                      strcmp(texts[S_PAGE], "track") == 0 ||
                      strcmp(texts[S_PAGE], "clips") == 0;
    if (strcmp(texts[S_METERS], "arrange") == 0) {
        with_meters = strcmp(texts[S_PAGE], "arrange") == 0;
    }
    if (!connected || gave_up || !with_meters || !texts[S_METERS][0]) return 0;
    (void)snprintf(view->source, sizeof view->source, "%.7s", texts[S_METERS]);
    view->first = atoi(texts[S_FIRST_TRACK]);
    view->current = -1;
    for (int i = 0; i < 8; i++) {
        view->track[i].used = texts[S_TRACK_NAME + i][0] != 0;
        view->track[i].color = (unsigned)strtoul(texts[S_TRACK_COLOR + i], NULL, 16);
        const char *flags = texts[S_TRACK_FLAGS + i];
        int kind_num = flags[0] ? atoi(flags + 1) : 0;
        view->track[i].place = view->first > 0 ?
            meters_place('T', view->first + i) : meters_place(flags[0], kind_num);
        if (view->track[i].used && strchr(flags, 'c')) view->current = i;
    }
    s61_assert(view->current >= -1);
    s61_assert(view->current < 8);
    return 1;
}

int display_mixer(struct mixer_view *view) {
    s61_assert(view != NULL);
    lock_mutex(&lock);
    int shown_now = look_at_mixer(view);
    unlock_mutex(&lock);
    s61_assert(shown_now == 0 || shown_now == 1);
    return shown_now;
}

void display_levels(const struct mixer_view *view, const int levels[9][2]) {
    s61_assert(view != NULL);
    s61_assert(levels != NULL);
    struct mixer_view now;
    lock_mutex(&lock);
    if (look_at_mixer(&now) && memcmp(&now, view, sizeof now) == 0) {
        for (unsigned i = 0; i < 9; i++) {
            char text[24] = "";
            if (levels[i][0] >= 0) {
                int written = snprintf(text, sizeof text, "%d %d", levels[i][0], levels[i][1]);
                s61_assert(written > 0);
                s61_assert((size_t)written < sizeof text);
            }
            set_text(S_LEVEL + i, text, (unsigned)strlen(text));
        }
    }
    unlock_mutex(&lock);
}

// With lock held.
static unsigned window_wanted(void) {
    int page_shows = strcmp(texts[S_PAGE], "popup") == 0 ||
                     strcmp(texts[S_PAGE], "plugin") == 0 ||
                     strcmp(texts[S_PAGE], "sound") == 0;
    s61_assert(copy_number != 0);
    return connected && !gave_up && texts[S_WINDOW][0] && page_shows ? copy_number : 0;
}

unsigned display_window(void) {
    lock_mutex(&lock);
    unsigned wanted = window_wanted();
    unlock_mutex(&lock);
    return wanted;
}

int display_window_is(const char *name) {
    s61_assert(name != NULL);
    lock_mutex(&lock);
    int same = strcmp(texts[S_PAGE], "popup") == 0 && strcmp(texts[S_WINDOW], name) == 0;
    unlock_mutex(&lock);
    s61_assert(same == 0 || same == 1);
    return same;
}

int display_plugin(int pointer[2]) {
    s61_assert(pointer != NULL);
    lock_mutex(&lock);
    int plugin = strcmp(texts[S_PAGE], "plugin") != 0 ? 0 :
                 texts[S_PAGES][0] ? -atoi(texts[S_PAGES]) :
                 texts[S_FOCUS][0] ? 2 : 1;
    if (!plugin || sscanf(texts[S_POINTER], "%d %d", &pointer[0], &pointer[1]) != 2) {
        pointer[0] = -1;
        pointer[1] = -1;
    }
    unlock_mutex(&lock);
    return plugin;
}

void display_copy(
    unsigned number,
    int from,
    int to,
    uint32_t new_picture[SCREEN_H][CANVAS_W])
{
    if (!number || number != display_window()) return;
    if (new_picture && from < to) {          // the thread that sends MIDI must not wait for this
        s61_assert(from >= 0);
        s61_assert(to <= SCREEN_H);
        lock_mutex(&copy_lock);
        memcpy(copy[from], new_picture[from], (size_t)(to - from) * sizeof copy[0]);
        if (from < copy_from) copy_from = from;
        if (to > copy_to) copy_to = to;
        unlock_mutex(&copy_lock);
    }
    lock_mutex(&lock);
    if (number == window_wanted()) {
        if (new_picture && from < to) {
            waiting = 1;
            broadcast_cond(&changed);
        }
        set_text(S_COPY, new_picture ? "1" : "0", 1);
    }
    unlock_mutex(&lock);
}

int display_wave_wanted(int *layer) {
    s61_assert(layer != NULL);
    char kind = 0;
    int n = 0;
    lock_mutex(&lock);
    int wanted = strcmp(texts[S_PAGE], "sound") == 0 &&
                 sscanf(texts[S_WINDOW], "%c%*s %d %d", &kind, &n, layer) == 3;
    unlock_mutex(&lock);
    if (!wanted) return 0;
    if (kind == 'c') return WAVE_OSCILLATOR;
    if (kind == 'm') return WAVE_MONO;
    if (kind == 's') return WAVE_STEREO;
    return WAVE_SAMPLE;
}

void display_wave(unsigned number, const struct wave *new_wave) {
    lock_mutex(&lock);
    if (number && number == window_wanted()) {
        if (new_wave) wave = *new_wave;
        wave_new = new_wave ? 1 : -1;
        waiting = 1;
        broadcast_cond(&changed);
        set_text(S_COPY, new_wave ? "1" : "0", 1);
    }
    unlock_mutex(&lock);
}

void display_copies(int possible) {
    lock_mutex(&lock);
    copies = possible;
    forget_copy();
    unlock_mutex(&lock);
}

void display_parts(const struct mixer_view *view, int track, const char *digits) {
    s61_assert(view != NULL);
    s61_assert(digits != NULL);
    s61_assert(track >= 0);
    s61_assert(track < 8);
    struct mixer_view now;
    lock_mutex(&lock);
    if (look_at_mixer(&now) && memcmp(&now, view, sizeof now) == 0) {
        size_t len = strlen(digits);
        if (len >= SLOT_SIZE) len = SLOT_SIZE - 1;
        set_text(S_SONG_PARTS + (unsigned)track, digits, (unsigned)len);
    }
    unlock_mutex(&lock);
}

int display_sequences(void) {
    lock_mutex(&lock);
    int wanted = -1;
    if (connected && !gave_up && strncmp(texts[S_METERS], "sequences ", 10) == 0) {
        wanted = atoi(texts[S_METERS] + 10);
    }
    unlock_mutex(&lock);
    return wanted;
}

int display_names_free(void) {
    lock_mutex(&copy_lock);
    s61_assert(new_name_count >= 0);
    s61_assert(new_name_count <= NAMES_MAX);
    int room = NAMES_MAX - new_name_count;
    unlock_mutex(&copy_lock);
    s61_assert(room >= 0);
    return room;
}

void display_forget_names(void) {
    lock_mutex(&copy_lock);
    names_forgotten = 1;
    new_name_count = 0;
    unlock_mutex(&copy_lock);
}

void display_name(int which, const struct name_picture *name) {
    s61_assert(which >= 0);
    s61_assert(name != NULL);
    lock_mutex(&copy_lock);
    s61_assert(new_name_count >= 0);
    s61_assert(new_name_count <= NAMES_MAX);
    if (new_name_count < NAMES_MAX) {
        new_names[new_name_count].which = which;
        new_names[new_name_count++].picture = *name;
    }
    unlock_mutex(&copy_lock);
    lock_mutex(&lock);
    waiting = 1;
    broadcast_cond(&changed);
    unlock_mutex(&lock);
}

void display_connect(void) {
    lock_mutex(&lock);
    if (!connected) {
        connected = 1;
        connection++;
        gave_up = 0;
        forget_levels();                     // they are from before
        forget_copy();
        waiting = 1;
        broadcast_cond(&changed);
    }
    unlock_mutex(&lock);
}

// Returns once nothing more is being sent and the screens are released.
void display_disconnect(void) {
    lock_mutex(&lock);
    connected = 0;
    broadcast_cond(&changed);
    if (!g_thread_started) {
        if (g_worker.fd >= 0 || claimed) run_screens_reset(&g_worker);
    } else {
        while (busy || claimed) wait_cond(&changed, &lock);
    }
    s61_assert(!busy);
    s61_assert(!claimed);
    unlock_mutex(&lock);
}
