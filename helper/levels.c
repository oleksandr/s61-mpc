// Reads the MPC's level meters off its screen and gives them to the S61's Mixer and Track pages,
// and what the tracks have on the timeline of its Arrange screen to the Arrange page.
//
// A script cannot read levels. While the S61 shows one of those and the MPC its Track Mixer or
// Main page, this borrows the MPC app's display buffers, maps them read-only and looks at the bars
// 20 times a second (see meters.c). It changes nothing in the app. Where the buffers cannot be
// had, or the picture is not one it knows, the S61 shows no meters.
//
// The same thread copies the MPC's open window to the S61's page popup, up to 10 times a second
// (see window.c), and a plugin's page to its page plugin. Only the rows that changed are drawn and
// sent. For its page sound it reads the waveform of a drum pad (see wave.c), only after the script
// says that it changed.
//
// And it reads the sequences and the song off the MPC's screen (see sequences.c): the names for
// the S61's screens, the rest for the script.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "levels.h"
#include "display.h"
#include "effects.h"
#include "meters.h"
#include "s61_assert.h"
#include "scale.h"
#include "screens.h"
#include "sequences.h"
#include "wave.h"
#include "window.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif
#ifndef SYS_pidfd_getfd
#define SYS_pidfd_getfd 438
#endif

#define PICTURE_BYTES ((size_t)1280 * 800 * 4)
#define BUFFERS_MAX 8
#define PROC_ENTRIES_MAX 65536
#define FD_ENTRIES_MAX 65536
#define ASK_POLL_MAX 50
#define READ_MS 50
#define IDLE_MS 200                          /* between looks whether meters are wanted */
#define BORROW_MS 3000                       /* minimum interval between buffer searches */
#define AGAIN_MS 4                           /* before another look after a sudden fall */
#define AGAIN_MAX 3                          /* maximum re-looks on a sudden fall */
#define COPY_MS 100                          /* between two looks at a window */
#define COPY_TURNED_MS 250                   /* turned picture has to be read as a whole */
#define POINTER_MS 40                        /* smoother pointer updates on a plugin page */
#define COPY_IDLE_MS 200                     /* wait interval for an idle page */
#define COPY_IDLE_AFTER_MS 3000              /* idle threshold before slowing down */
#define SETTLE_MS 6                          /* wait between settle looks after a change */
#define SETTLE_MAX 3                         /* maximum settle looks */
#define MISSING_MS 700                       /* wait before S61 shows its own fallback page */
#define WAVE_MS 100                          /* between two readings of a waveform */
#define WAVE_SETTLE_MS 300                   /* settle time after two identical readings */
#define WAVE_END_MS 1500                     /* hard stop time after a waveform change */
#define WAVE_IDLE_MS 50                      /* poll interval while waveform is settled */
#define WAVE_AGAIN_MS 500                    /* re-check interval when waveform is missing */
#define LANE_MS 200                          /* between timeline tracks: all 8 take 1.6 s */
#define SEQUENCES_MS 250                     /* between two looks at the sequences */
#define SEQUENCES_AGAIN_MS 60                /* interval while sequences are changing */
#define CHECK_MS 1000                        /* interval to check if app still uses buffers */
#define REST_MS 15                           /* minimum rest between copies */

S61_STATIC_ASSERT(PICTURE_BYTES == (size_t)1280 * 800 * 4, "picture byte size");
S61_STATIC_ASSERT(BUFFERS_MAX > 0 && BUFFERS_MAX <= 16, "buffers max bound");
S61_STATIC_ASSERT(LANE_CELLS % 4 == 0, "lane cells must be divisible by 4");
S61_STATIC_ASSERT(METER_STRIPS > 0, "meter strips must be positive");
S61_STATIC_ASSERT(METER_STRIP_NAME > 0, "meter strip name must be positive");
S61_STATIC_ASSERT(AGAIN_MAX > 0 && SETTLE_MAX > 0, "retry bounds must be positive");

void logf_(const char *fmt, ...);

static struct {
    uint32_t *map;
    ino_t id;
    int file;                                /* descriptor number in the MPC app */
} buffers[BUFFERS_MAX];
static atomic_int buffer_count;
static int process = -1;                     /* MPC app handle as a pidfd */
static char fd_folder[64];                   /* /proc/<pid>/fd path for the app */
static atomic_int upright;                   /* app had meters in an upright buffer */
static atomic_uint stat_fault_count;
static atomic_uint stat_borrow_attempts;
static atomic_int stat_last_errno;

static void default_on_levels(void *ctx, const struct mixer_view *view, const int levels[9][2]) {
    (void)ctx;
    s61_assert(view != NULL);
    s61_assert(levels != NULL);
    display_levels(view, levels);
}

static void default_on_parts(
    void *ctx,
    const struct mixer_view *view,
    int track,
    const char *digits)
{
    (void)ctx;
    s61_assert(view != NULL);
    s61_assert(track >= 0 && track < 8);
    s61_assert(digits != NULL);
    display_parts(view, track, digits);
}

static void default_on_copy(
    void *ctx,
    unsigned number,
    int from,
    int to,
    uint32_t picture[SCREEN_H][CANVAS_W])
{
    (void)ctx;
    s61_assert(number > 0);
    s61_assert(from >= 0 && to >= from && to <= SCREEN_H);
    display_copy(number, from, to, picture);
}

static void default_on_copies(void *ctx, int possible) {
    (void)ctx;
    s61_assert(possible == 0 || possible == 1);
    display_copies(possible);
}

static void default_on_wave(void *ctx, unsigned number, const struct wave *wave) {
    (void)ctx;
    s61_assert(number > 0);
    display_wave(number, wave);
}

static void default_on_name(void *ctx, int which, const struct name_picture *name) {
    (void)ctx;
    s61_assert(which >= 0);
    s61_assert(name != NULL);
    display_name(which, name);
}

static void default_on_forget_names(void *ctx) {
    (void)ctx;
    display_forget_names();
}

static void default_on_effect_event(void *ctx, int answer_code) {
    (void)ctx;
    effects_say(answer_code);
}

static void default_on_scale_seen(void *ctx, const char *root, const char *name) {
    (void)ctx;
    s61_assert(root != NULL);
    s61_assert(name != NULL);
    effects_scale_seen(root, name);
}

static const levels_sink_t default_sink = {
    .on_levels = default_on_levels,
    .on_parts = default_on_parts,
    .on_copy = default_on_copy,
    .on_copies = default_on_copies,
    .on_wave = default_on_wave,
    .on_name = default_on_name,
    .on_forget_names = default_on_forget_names,
    .on_effect_event = default_on_effect_event,
    .on_scale_seen = default_on_scale_seen,
};

static pthread_mutex_t sink_mutex = PTHREAD_MUTEX_INITIALIZER;
static levels_sink_t active_sink;
static void *active_sink_ctx;
static int active_sink_custom;

static void sink_snapshot(levels_sink_t *out_sink, void **out_ctx) {
    s61_assert(out_sink != NULL);
    s61_assert(out_ctx != NULL);
    int rc = pthread_mutex_lock(&sink_mutex);
    s61_assert(rc == 0);
    if (active_sink_custom) {
        *out_sink = active_sink;
        *out_ctx = active_sink_ctx;
    } else {
        *out_sink = default_sink;
        *out_ctx = NULL;
    }
    rc = pthread_mutex_unlock(&sink_mutex);
    s61_assert(rc == 0);
}

void levels_set_sink(const levels_sink_t *sink, void *ctx) {
    int rc = pthread_mutex_lock(&sink_mutex);
    s61_assert(rc == 0);
    if (sink != NULL) {
        active_sink = *sink;
        active_sink_ctx = ctx;
        active_sink_custom = 1;
    } else {
        memset(&active_sink, 0, sizeof active_sink);
        active_sink_ctx = NULL;
        active_sink_custom = 0;
    }
    rc = pthread_mutex_unlock(&sink_mutex);
    s61_assert(rc == 0);
}

void levels_get_stats(levels_stats_t *out) {
    s61_assert(out != NULL);
    int mapped = atomic_load(&buffer_count);
    int is_upright = atomic_load(&upright);
    s61_assert(mapped >= 0);
    s61_assert(mapped <= BUFFERS_MAX);
    s61_assert(is_upright == 0 || is_upright == 1);
    out->buffers_mapped = mapped;
    out->upright_detected = is_upright;
    out->fault_count = (uint32_t)atomic_load(&stat_fault_count);
    out->borrow_attempts = (uint32_t)atomic_load(&stat_borrow_attempts);
    out->last_errno = atomic_load(&stat_last_errno);
}

static void sink_emit_levels(const struct mixer_view *view, const int levels[9][2]) {
    s61_assert(view != NULL);
    s61_assert(levels != NULL);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_levels != NULL) sink.on_levels(ctx, view, levels);
}

static void sink_emit_parts(const struct mixer_view *view, int track, const char *digits) {
    s61_assert(view != NULL);
    s61_assert(track >= 0 && track < 8);
    s61_assert(digits != NULL);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_parts != NULL) sink.on_parts(ctx, view, track, digits);
}

static void sink_emit_copy(
    unsigned number,
    int from,
    int to,
    uint32_t picture[SCREEN_H][CANVAS_W])
{
    s61_assert(number > 0);
    s61_assert(from >= 0 && to >= from && to <= SCREEN_H);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_copy != NULL) sink.on_copy(ctx, number, from, to, picture);
}

static void sink_emit_copies(int possible) {
    s61_assert(possible == 0 || possible == 1);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_copies != NULL) sink.on_copies(ctx, possible);
}

static void sink_emit_wave(unsigned number, const struct wave *wave) {
    s61_assert(number > 0);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_wave != NULL) sink.on_wave(ctx, number, wave);
}

static void sink_emit_name(int which, const struct name_picture *name) {
    s61_assert(which >= 0);
    s61_assert(name != NULL);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_name != NULL) sink.on_name(ctx, which, name);
}

static void sink_emit_forget_names(void) {
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_forget_names != NULL) sink.on_forget_names(ctx);
}

static void sink_emit_effect_event(int answer_code) {
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_effect_event != NULL) sink.on_effect_event(ctx, answer_code);
}

static void sink_emit_scale_seen(const char *root, const char *name) {
    s61_assert(root != NULL);
    s61_assert(name != NULL);
    levels_sink_t sink;
    void *ctx = NULL;
    sink_snapshot(&sink, &ctx);
    if (sink.on_scale_seen != NULL) sink.on_scale_seen(ctx, root, name);
}

// Set while this thread looks at the app's memory. Should that ever go away under it, the meters
// stay off and the rest of the helper goes on.
static __thread volatile sig_atomic_t looking;
static sigjmp_buf give_up;

void levels_fault(void) {
    if (looking) siglongjmp(give_up, 1);
}

static atomic_int question, answer, switches; /* inter-thread query state; see ask() */
enum { NO_QUESTION, ASK_STRIPS, ASK_LAYER, ASK_PAD };
static char strip_names[METER_STRIPS][METER_STRIP_NAME];

static double now_ms(void) {
    struct timespec t;
    int rc = clock_gettime(CLOCK_MONOTONIC, &t);
    s61_assert(rc == 0);
    double ms = (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
    s61_assert(ms >= 0.0);
    return ms;
}

static void sleep_ms(double ms) {
    s61_assert(ms == ms);
    if (ms <= 0.0) return;
    time_t sec = (time_t)(ms / 1e3);
    long nsec = (long)((ms - 1e3 * (double)sec) * 1e6);
    if (nsec < 0) nsec = 0;
    if (nsec >= 1000000000L) nsec = 999999999L;
    s61_assert(sec >= 0);
    s61_assert(nsec >= 0);
    s61_assert(nsec < 1000000000L);
    struct timespec t = {sec, nsec};
    nanosleep(&t, NULL);
}

#ifndef LEVELS_TEST
// The process whose program is called MPC, or 0.
static int find_mpc(void) {
    DIR *proc = opendir("/proc");
    struct dirent *e;
    int found = 0;
    for (int scanned = 0;
         proc && !found && scanned < PROC_ENTRIES_MAX && (e = readdir(proc)) != NULL;
         scanned++) {
        char path[300], program[300];
        int pid = atoi(e->d_name);
        if (pid <= 0) continue;
        int written = snprintf(path, sizeof path, "/proc/%d/exe", pid);
        s61_assert(written > 0);
        s61_assert((size_t)written < sizeof path);
        ssize_t n = readlink(path, program, sizeof program - 1);
        if (n <= 0) continue;
        s61_assert((size_t)n < sizeof program);
        program[n] = '\0';
        const char *name = strrchr(program, '/');
        if (name && strcmp(name, "/MPC") == 0) found = pid;
    }
    if (proc) closedir(proc);
    s61_assert(found >= 0);
    return found;
}
#else
static int find_mpc(void);
#endif

static struct window window;                 /* the MPC's window, as last seen */
static struct picture window_picture;        /* buffer it was last seen in */

static void return_buffers(void) {
    s61_assert(buffer_count >= 0);
    s61_assert(buffer_count <= BUFFERS_MAX);
    window_forget(&window);
    while (buffer_count > 0) {
        buffer_count--;
        s61_assert(buffers[buffer_count].map != NULL);
        munmap(buffers[buffer_count].map, PICTURE_BYTES);
        buffers[buffer_count].map = NULL;
    }
    if (process >= 0) close(process);
    process = -1;
    s61_assert(buffer_count == 0);
    s61_assert(process == -1);
}

// Whether a file is display memory. "memfd:fakedrm" is the display of the test emulator.
static int is_display(const char *path) {
    s61_assert(path != NULL);
    s61_assert(path[0] != '\0');
    char target[200];
    ssize_t n = readlink(path, target, sizeof target - 1);
    if (n <= 0) return 0;
    s61_assert((size_t)n < sizeof target);
    target[n] = '\0';
    return strstr(target, "dmabuf") != NULL || strstr(target, "memfd:fakedrm") != NULL;
}

// Whether the app is running and still has every borrowed buffer. It may have replaced them.
static int still_used(void) {
    s61_assert(buffer_count >= 0);
    s61_assert(buffer_count <= BUFFERS_MAX);
    struct pollfd ended = {process, POLLIN, 0};
    if (process < 0 || poll(&ended, 1, 0) != 0) return 0;
    for (int i = 0; i < buffer_count; i++) {
        char path[100];
        struct stat st;
        int written = snprintf(path, sizeof path, "%s/%d", fd_folder, buffers[i].file);
        s61_assert(written > 0);
        s61_assert((size_t)written < sizeof path);
        if (!is_display(path) || stat(path, &st) != 0 || st.st_ino != buffers[i].id) return 0;
    }
    return 1;
}

// Attempt to borrow one file descriptor from the MPC app if it is a new display buffer.
static void borrow_one_fd(const char *d_name, int *error_out) {
    s61_assert(d_name != NULL);
    s61_assert(error_out != NULL);
    s61_assert(process >= 0);
    s61_assert(buffer_count < BUFFERS_MAX);
    char path[400];
    struct stat st;
    int written = snprintf(path, sizeof path, "%s/%s", fd_folder, d_name);
    if (written <= 0 || (size_t)written >= sizeof path) return;
    if (!is_display(path)) return;
    int target_fd = atoi(d_name);
    int fd = (int)syscall(SYS_pidfd_getfd, process, target_fd, 0);
    if (fd < 0) {
        *error_out = errno;
        return;
    }
    // The app may have closed that file and opened another in between. Its offset is shared with
    // the app, so nothing but display memory may be seeked.
    written = snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
    s61_assert(written > 0);
    s61_assert((size_t)written < sizeof path);
    if (!is_display(path)) {
        close(fd);
        return;
    }
    off_t size = lseek(fd, 0, SEEK_END);
    int wanted = fstat(fd, &st) == 0 && size >= (off_t)PICTURE_BYTES
        && size < (off_t)PICTURE_BYTES + 65536;
    for (int i = 0; i < buffer_count; i++) {
        wanted = wanted && buffers[i].id != st.st_ino;
    }
    void *map = wanted ? mmap(NULL, PICTURE_BYTES, PROT_READ, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (map != MAP_FAILED) {
        buffers[buffer_count].map = map;
        buffers[buffer_count].file = target_fd;
        buffers[buffer_count].id = st.st_ino;
        buffer_count++;
    }
    close(fd);
}

// Map the app's display buffers that have the size of the screen.
static void borrow_buffers(void) {
    static int said;                         // one line in the log is enough
    static int last;
    int error = 0;
    atomic_fetch_add(&stat_borrow_attempts, 1U);
    return_buffers();
    int pid = find_mpc();
    s61_assert(pid >= 0);
    if (pid != last) upright = 0;
    last = pid;
    process = pid ? (int)syscall(SYS_pidfd_open, pid, 0) : -1;
    if (process < 0) {
        error = pid ? errno : ESRCH;
        atomic_store(&stat_last_errno, error);
        if (!said++) {
            logf_("meters: cannot reach the MPC app: %s",
                  pid ? strerror(error) : "not found");
        }
        return;
    }
    fcntl(process, F_SETFD, FD_CLOEXEC);
    int written = snprintf(fd_folder, sizeof fd_folder, "/proc/%d/fd", pid);
    s61_assert(written > 0);
    s61_assert((size_t)written < sizeof fd_folder);
    DIR *files = opendir(fd_folder);
    if (!files) error = errno;
    struct dirent *e;
    for (int scanned = 0;
         files && buffer_count < BUFFERS_MAX && scanned < FD_ENTRIES_MAX
         && (e = readdir(files)) != NULL;
         scanned++) {
        borrow_one_fd(e->d_name, &error);
    }
    if (files) closedir(files);
    atomic_store(&stat_last_errno, error);
    int mapped = atomic_load(&buffer_count);
    s61_assert(mapped >= 0);
    s61_assert(mapped <= BUFFERS_MAX);
    if (!said++) {
        logf_("meters: %d display buffers%s%s",
              mapped, error ? ", " : "", error ? strerror(error) : "");
    }
}

enum { MIXER_PAGE, MAIN_PAGE, ARRANGE_PAGE };

static int shown_in(int buffer, int turned, int which, struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(buffer >= 0);
    s61_assert(buffer < buffer_count);
    s61_assert(turned == 0 || turned == 1);
    s61_assert(which >= MIXER_PAGE);
    s61_assert(which <= ARRANGE_PAGE);
    *p = (struct picture){buffers[buffer].map, turned, 0};
    if (which == ARRANGE_PAGE) return meters_arrange_shown(p);
    if (which == MAIN_PAGE) return meters_main_shown(p);
    return meters_mixer_shown(p);
}

// Find the picture with the meters. Where the app keeps an upright picture, the turned ones are
// copies that can be older, so they do not count.
static int find_picture(int which, struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(which >= MIXER_PAGE);
    s61_assert(which <= ARRANGE_PAGE);
    s61_assert(buffer_count >= 0);
    s61_assert(buffer_count <= BUFFERS_MAX);
    int ways = (upright ? 1 : 2) * buffer_count;
    for (int way = 0; way < ways; way++) {
        int turned = way >= buffer_count;
        if (!shown_in(way % buffer_count, turned, which, p)) continue;
        upright = !turned;
        return 1;
    }
    return 0;
}

static int same_color(unsigned a, unsigned b) {
    for (int shift = 0; shift <= 16; shift += 8) {
        if (abs((int)(a >> shift & 255) - (int)(b >> shift & 255)) > 4) return 0;
    }
    return 1;
}

static void set_level(int level[2], const struct strip *strip) {
    s61_assert(level != NULL);
    s61_assert(strip != NULL);
    for (int side = 0; side < 2; side++) {
        s61_assert(strip->level[side] >= 0);
        level[side] = (strip->level[side] * METER_H + METER_FULL / 2) / METER_FULL;
        s61_assert(level[side] >= 0);
    }
}

// The levels for the S61's eight tracks and the main output. A track gets a meter only if its
// place in the mixer and its color both fit.
static void read_levels(
    struct picture *p,
    const struct mixer_view *view,
    int main_page,
    int levels[9][2])
{
    s61_assert(p != NULL);
    s61_assert(view != NULL);
    s61_assert(levels != NULL);
    s61_assert(main_page == 0 || main_page == 1);
    struct strip strips[METER_STRIPS];
    if (main_page) {
        meters_read_main(p, strips);
        if (strips[1].used) set_level(levels[8], &strips[1]);
        if (view->current >= 0 && view->current < 8 && strips[0].used
            && same_color(strips[0].color, view->track[view->current].color)) {
            set_level(levels[view->current], &strips[0]);
        }
        return;
    }
    meters_read_mixer(p, strips);
    for (int i = 0; i < 8; i++) {
        for (int s = 0; s < METER_STRIPS && view->track[i].used && view->track[i].place; s++) {
            if (strips[s].place == view->track[i].place
                && same_color(strips[s].color, view->track[i].color)) {
                set_level(levels[i], &strips[s]);
            }
        }
    }
}

// One look at the picture. Returns 0 if it does not show the meters.
static int look_at_levels(const struct mixer_view *view, int main_page, int levels[9][2]) {
    s61_assert(view != NULL);
    s61_assert(levels != NULL);
    s61_assert(main_page == 0 || main_page == 1);
    struct picture p;
    for (int i = 0; i < 9; i++) levels[i][0] = levels[i][1] = -1;
    looking = 1;
    int found = find_picture(main_page, &p);
    if (found) read_levels(&p, view, main_page, levels);
    looking = 0;
    s61_assert(found == 0 || found == 1);
    return found;
}

static void keep_highest(int levels[9][2], const int other[9][2]) {
    s61_assert(levels != NULL);
    s61_assert(other != NULL);
    for (int i = 0; i < 9; i++) {
        for (int side = 0; side < 2; side++) {
            if (other[i][side] > levels[i][side]) levels[i][side] = other[i][side];
        }
    }
}

// Whether a meter is gone, or fell faster than the MPC lets them fall.
static int fell(const int levels[9][2], const int before[9][2]) {
    s61_assert(levels != NULL);
    s61_assert(before != NULL);
    for (int i = 0; i < 9; i++) {
        for (int side = 0; side < 2; side++) {
            int limit = levels[i][side] < 0 ? 0 : METER_H / 8;
            if (before[i][side] - levels[i][side] > limit) return 1;
        }
    }
    return 0;
}

// The MPC clears a meter before it draws it again. A look in between finds it empty, so a sudden
// fall calls for another look, and what the last reading found counts as well.
static int read_steady(const struct mixer_view *view, int main_page, int levels[9][2]) {
    s61_assert(view != NULL);
    s61_assert(levels != NULL);
    s61_assert(main_page == 0 || main_page == 1);
    static struct mixer_view last_view;
    static int last[9][2];
    int now[9][2], again[9][2];
    if (memcmp(&last_view, view, sizeof last_view) != 0) memset(last, -1, sizeof last);
    last_view = *view;
    int found = look_at_levels(view, main_page, now);
    for (int i = 0;
         i < AGAIN_MAX && fell((const int (*)[2])now, (const int (*)[2])last);
         i++) {
        sleep_ms(AGAIN_MS);
        found |= look_at_levels(view, main_page, again);
        keep_highest(now, (const int (*)[2])again);
    }
    memcpy(levels, now, sizeof now);
    keep_highest(levels, (const int (*)[2])last);
    memcpy(last, now, sizeof last);
    return found;
}

// What the MPC's Effects tab shows, or its page of a sample. The script may have just opened
// that, so look at the buffers of now.
static void look_for_answer(void) {
    int q = question;
    s61_assert(q == ASK_STRIPS || q == ASK_LAYER || q == ASK_PAD);
    if (buffer_count == 0 || !still_used()) borrow_buffers();
    s61_assert(buffer_count >= 0);
    s61_assert(buffer_count <= BUFFERS_MAX);
    looking = 1;
    int ways = (upright ? 1 : 2) * buffer_count;
    int behind = 0;                      /* a stale PAD_EDIT answer: kept only if nothing else is seen */
    for (int way = 0; way < ways && !answer; way++) {
        struct picture p = {buffers[way % buffer_count].map, way >= buffer_count, 0};
        int seen = q == ASK_LAYER ? wave_page(&p)
            : q == ASK_PAD ? wave_pad_effects(&p)
            : meters_effects_strips(&p, strip_names);
        if (!seen) continue;
        upright = way < buffer_count;
        if (q == ASK_LAYER) switches = wave_switches(&p);
        if (q == ASK_PAD && (seen & PAD_EDIT)) behind = seen;
        else answer = seen;
    }
    if (!answer) answer = behind;
    looking = 0;
}

// Only one thread asks, that of effects.c.
static int ask(int what) {
    s61_assert(what == ASK_STRIPS || what == ASK_LAYER || what == ASK_PAD);
    question = NO_QUESTION;
    answer = 0;
    question = what;
    for (int i = 0; i < ASK_POLL_MAX && question; i++) sleep_ms(10);
    int result = question ? 0 : answer;      // a late answer waits for the next question
    s61_assert(result >= 0);
    return result;
}

int levels_drum_layer(int *on) {
    s61_assert(on != NULL);
    int page = ask(ASK_LAYER);
    *on = page ? switches : 0;
    s61_assert(page >= 0);
    return page;
}

int levels_pad_effects(void) {
    return ask(ASK_PAD);
}

int levels_effects_strips(char strips[METER_STRIPS][METER_STRIP_NAME]) {
    s61_assert(strips != NULL);
    if (!ask(ASK_STRIPS)) return 0;
    memcpy(strips, strip_names, sizeof strip_names);
    return 1;
}

// ---- the MPC's window
// One look at the window, or for it.
static int look_at_window(void) {
    s61_assert(buffer_count >= 0);
    s61_assert(buffer_count <= BUFFERS_MAX);
    int seen = WINDOW_NONE;
    if (window.found) seen = window_look(&window_picture, &window);
    int ways = (upright ? 1 : 2) * buffer_count;
    for (int way = 0; way < ways && seen == WINDOW_NONE; way++) {
        window_picture = (struct picture){buffers[way % buffer_count].map, way >= buffer_count, 0};
        seen = window_look(&window_picture, &window);
        if (seen != WINDOW_NONE) upright = !window_picture.turned;
    }
    s61_assert(seen >= WINDOW_NONE);
    s61_assert(seen <= WINDOW_TORN);
    return seen;
}

// Pad Perform is open: the script hears of each scale that it shows. The MPC may be drawing, so
// two looks have to agree.
static const char *name_before, *name_told;

static void follow_scale(void) {
    static char root_before[3], root_told[3];
    char root[3] = "";
    const char *name = scale_read(&window, root);
    if (!name) return;
    size_t root_len = strnlen(root, sizeof root);
    s61_assert(root_len < sizeof root);
    int settled = name == name_before && strcmp(root, root_before) == 0;
    name_before = name;
    memcpy(root_before, root, root_len + 1);
    if (!settled || (name == name_told && strcmp(root, root_told) == 0)) return;
    name_told = name;
    memcpy(root_told, root, root_len + 1);
    s61_assert(strcmp(root_told, root) == 0);
    sink_emit_scale_seen(root, name);
}

// Send what has changed to the S61. Returns 0 if there is no window.
static int copy_window(unsigned number, double *wait) {
    s61_assert(number > 0);
    s61_assert(wait != NULL);
    s61_assert(*wait > 0.0);
    static unsigned last;
    static int tabs;                         // the ones the script knows
    static double last_seen, last_new;
    int plugin = display_plugin(window.pointer);
    int page = plugin < 0 && plugin >= -MPC_LOOPER ? -plugin : 0;
    if (number != last || page != window.page) {
        window_forget(&window);
        last_seen = last_new = now_ms();
        last = number;
        name_before = name_told = NULL;
        tabs = -1;
    }
    window.page = page;
    window.plugin = plugin > 0;
    window.turning = plugin == 2;
    looking = 1;
    int seen = look_at_window();
    // The MPC may be drawing just now: wait for the rest rather than show half of it.
    for (int i = 0; i < SETTLE_MAX && (seen == WINDOW_CHANGED || seen == WINDOW_TORN); i++) {
        sleep_ms(SETTLE_MS);
        seen = look_at_window();
    }
    looking = 0;
    if (!window.found) {
        if (now_ms() - last_seen > MISSING_MS) sink_emit_copy(number, 0, 0, NULL);
        return 0;
    }
    last_seen = now_ms();
    if (window_draw(&window)) {
        sink_emit_copy(number, window.new_from, window.new_to, window.picture);
        last_new = last_seen;
    }
    window_taken(&window);
    if (!window.page && !window.plugin && display_window_is("Pad Perform")) follow_scale();
    int now = window.page ? window_over(&window) : window.plugin ? window_tabs(&window) : tabs;
    if (now != tabs) {
        tabs = now;
        sink_emit_effect_event(PLUGIN_TABS + tabs);
    }
    if ((window.plugin || window.page) && !window_picture.turned) {
        *wait = window.pointer[0] >= 0 ? POINTER_MS
            : last_seen - last_new > COPY_IDLE_AFTER_MS ? COPY_IDLE_MS
            : COPY_MS;
    }
    s61_assert(*wait > 0.0);
    return 1;
}

// The waveform for the page sound, page being what wave_page has to say and kind one of wave.h's.
// Each number is a change on the MPC: read until it has drawn that, and then leave its screen
// alone. Returns 0 if its page is not on the screen.
static int read_waveform(unsigned number, int page, int kind) {
    s61_assert(number > 0);
    s61_assert(page > 0);
    s61_assert(kind > 0);
    s61_assert(buffer_count >= 0);
    s61_assert(buffer_count <= BUFFERS_MAX);
    static uint32_t rows[WAVE_MPC_H * WAVE_MPC_W];
    static struct wave last, now;
    static unsigned reading;
    static int done, shown;
    static double since, looked;
    double start = now_ms();
    if (number != reading) {
        reading = number;
        since = start;
        done = shown = 0;
    }
    if (done && (shown || start - looked < WAVE_AGAIN_MS)) {
        sleep_ms(WAVE_IDLE_MS);
        return shown;
    }
    looked = start;
    int seen = 0;
    looking = 1;
    int ways = (upright ? 1 : 2) * buffer_count;
    for (int way = 0; way < ways && seen != page; way++) {
        struct picture p = {buffers[way % buffer_count].map, way >= buffer_count, 0};
        if ((seen = wave_page(&p)) != page) continue;
        upright = !p.turned;
        wave_copy(&p, rows);
    }
    looking = 0;
    if (seen == page) {
        wave_read(rows, kind, &now);
        now.head = -1;                       // showing playhead would require reading constantly
        int same = shown && memcmp(&now, &last, sizeof now) == 0;
        last = now;
        if (!same) sink_emit_wave(number, &now);
        done = start - since >= (same ? WAVE_SETTLE_MS : WAVE_END_MS);
        shown = 1;
    } else if (!done && start - since > MISSING_MS) {
        sink_emit_wave(number, NULL);
        done = 1;
        shown = 0;
    }
    double rest = WAVE_MS - (now_ms() - start);
    sleep_ms(rest > REST_MS ? rest : REST_MS);
    return seen == page;
}

// What the next of the S61's tracks has on the MPC's timeline. Returns 0 if not shown.
static int read_parts(const struct mixer_view *view) {
    s61_assert(view != NULL);
    static struct mixer_view last_view;
    static unsigned char last[8][LANE_CELLS];
    static int turn, odd;
    struct lane lanes[LANES_MAX];
    struct picture p;
    unsigned char cells[LANE_CELLS];
    char digits[LANE_CELLS / 4 + 1] = "";
    if (memcmp(&last_view, view, sizeof last_view) != 0) {
        memset(last, 0, sizeof last);
        turn = 0;
    }
    last_view = *view;
    for (int i = 0; i < 8 && !view->track[turn].used; i++) turn = (turn + 1) % 8;
    s61_assert(turn >= 0);
    s61_assert(turn < 8);
    int track = turn, found = 0, shown = 0;
    looking = 1;
    shown = find_picture(ARRANGE_PAGE, &p);
    if (shown && view->first > 0) {
        // The MPC's first lane is track 1. Only if every color fits are they the tracks we think.
        int count = meters_find_lanes(&p, lanes);
        int at = view->first - 1 + track;
        found = at < count;
        for (int i = 0; i < 8 && view->first - 1 + i < count; i++) {
            found = found && (!view->track[i].used
                || same_color(lanes[view->first - 1 + i].color, view->track[i].color));
        }
        if (found) meters_read_lane(&p, &lanes[at], odd, cells);
    }
    looking = 0;
    if (++turn == 8) {
        turn = 0;
        odd ^= 1;
    }
    if (!found) return shown;
    // The MPC clears what it draws again. So a part is gone only if two readings do not have it.
    for (int k = 0; k < LANE_CELLS / 4; k++) {
        int digit = 0;
        for (int bit = 0; bit < 4; bit++) {
            digit = digit << 1 | (cells[4 * k + bit] || last[track][4 * k + bit]);
        }
        s61_assert(digit >= 0);
        s61_assert(digit < 16);
        digits[k] = "0123456789abcdef"[digit];
    }
    digits[LANE_CELLS / 4] = '\0';
    memcpy(last[track], cells, sizeof cells);
    sink_emit_parts(view, track, digits);
    return 1;
}

#ifndef EFFECTS_FOLDER
#define EFFECTS_FOLDER "/tmp/s61fx"          /* as in effects.c, which makes it */
#endif

// One look at the sequences or the song. Returns 0 if the MPC shows neither, and sets *wait.
static int read_sequences(int number, int first, double *wait) {
    s61_assert(number >= 0);
    s61_assert(first == 0 || first == 1);
    s61_assert(wait != NULL);
    static struct sequence_view view;
    static int last_number;
    struct picture p = {NULL, 0, 0};
    int shown = 0;
    if (first) view.screen = -1;             // the script knows nothing yet
    if (number != last_number) {
        sequences_forget();
        sink_emit_forget_names();
    }
    last_number = number;
    looking = 1;
    int ways = (upright ? 1 : 2) * buffer_count;
    for (int way = 0; way < ways && !shown; way++) {
        p = (struct picture){buffers[way % buffer_count].map, way >= buffer_count, 0};
        shown = sequences_shown(&p);
        if (shown) upright = !p.turned;
    }
    int result = buffer_count > 0 ? sequences_look(&p, &view) : 0;
    looking = 0;
    struct name_picture name;
    for (int iter = 0, which;
         iter < NAMES && display_names_free() > 0 && (which = sequences_name(&name)) >= 0;
         iter++) {
        sink_emit_name(which, &name);
    }
    if (result & SEQ_CHANGED) {
        if (sequences_write(EFFECTS_FOLDER "/sequences.lua", &view)) {
            sink_emit_effect_event(EFFECTS_SEQUENCES);
        } else {
            view.screen = -1;                // try again
        }
    }
    *wait = result & (SEQ_CHANGED | SEQ_AGAIN) ? SEQUENCES_AGAIN_MS : SEQUENCES_MS;
    s61_assert(*wait > 0.0);
    return shown;
}

static void run_levels_configure_thread(void) {
// Stay out of the way of the audio: low priority, and off the cores the MPC keeps for it.
#if defined(__linux__)
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
    cpu_set_t cores;
    CPU_ZERO(&cores);
    CPU_SET(0, &cores);
    CPU_SET(1, &cores);
    sched_setaffinity(0, sizeof cores, &cores);
#endif
}

static void run_levels_handle_fault(void) {
    static const int none[9][2] = {
        {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
        {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
    };
    struct mixer_view view;
    looking = 0;
    atomic_fetch_add(&stat_fault_count, 1U);
    return_buffers();
    sink_emit_copies(0);
    if (display_mixer(&view)) sink_emit_levels(&view, none);
    logf_("meters: the MPC's picture went away; no more meters and windows");
}

static void run_levels_refresh_buffers(
    double start,
    double *borrowed,
    double *checked,
    int *found)
{
    s61_assert(borrowed != NULL);
    s61_assert(checked != NULL);
    s61_assert(found != NULL);
    if (buffer_count > 0 && start - *checked >= CHECK_MS) {
        *checked = start;
        if (!still_used()) {
            return_buffers();
            upright = 0;
            *found = 0;
            *borrowed = -BORROW_MS;
        }
    }
    // Not found: none borrowed yet, or the app has made more of them since.
    if (!*found && start - *borrowed >= BORROW_MS) {
        borrow_buffers();
        *borrowed = *checked = start;
    }
}

static void run_levels_step(double *borrowed, double *checked, int *found, int *read_before) {
    s61_assert(borrowed != NULL);
    s61_assert(checked != NULL);
    s61_assert(found != NULL);
    s61_assert(read_before != NULL);
    struct mixer_view view;
    double start = now_ms();
    if (question) {
        look_for_answer();
        question = NO_QUESTION;
    }
    unsigned number = display_window();
    int sequences = number ? -1 : display_sequences();
    if (sequences < 0) *read_before = 0;
    if (!number && sequences < 0 && !display_mixer(&view)) {
        return_buffers();
        *found = 0;
        *borrowed = -BORROW_MS;
        sleep_ms(IDLE_MS);
        return;
    }
    run_levels_refresh_buffers(start, borrowed, checked, found);
    if (number) {
        int layer, kind = display_wave_wanted(&layer);
        if (kind) {
            *found = read_waveform(number, kind == WAVE_OSCILLATOR ? layer + 8 : layer, kind);
            return;
        }
        double wait = window_picture.turned ? COPY_TURNED_MS : COPY_MS;
        *found = copy_window(number, &wait);
        double left = wait - (now_ms() - start);
        sleep_ms(left > REST_MS ? left : REST_MS);
        return;
    }
    if (sequences >= 0) {
        double wait = SEQUENCES_MS;
        *found = read_sequences(sequences, !*read_before, &wait);
        *read_before = 1;
        sleep_ms(wait - (now_ms() - start));
        return;
    }
    if (strcmp(view.source, "arrange") == 0) {
        *found = read_parts(&view);
        sleep_ms(LANE_MS - (now_ms() - start));
        return;
    }
    int levels[9][2], main_page = strcmp(view.source, "main") == 0;
    *found = read_steady(&view, main_page, levels);
    sink_emit_levels(&view, (const int (*)[2])levels);
    sleep_ms(READ_MS - (now_ms() - start));
}

static void *run_levels(void *unused) {
    (void)unused;
    run_levels_configure_thread();
    static double borrowed = -BORROW_MS, checked;
    static int found, read_before;
    if (sigsetjmp(give_up, 1)) {
        run_levels_handle_fault();
        return NULL;
    }
    sink_emit_copies(1);
    // Intentional infinite worker thread loop: runs for the lifetime of the helper process
    // (exiting only via SIGSEGV/SIGBUS siglongjmp fault handler above or process termination).
    for (;;) {
        run_levels_step(&borrowed, &checked, &found, &read_before);
    }
    return NULL;
}

int levels_start(void) {
    pthread_t thread;
    return pthread_create(&thread, NULL, run_levels, NULL) == 0;
}
