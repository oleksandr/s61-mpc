/*
 * s61helper: Komplete Kontrol S61/S49 MK2 host daemon for MPC.
 *
 * Thin OS shell that binds Linux signals, flock, USB, ALSA sequencer, display,
 * and options persistence to the testable app_runtime_t and app_supervisor_t.
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app/app_backend.h"
#include "app/app_daemon.h"
#include "app/app_lights.h"
#include "app/app_options.h"
#include "app/app_runtime.h"
#include "display.h"
#include "effects.h"
#include "instruments.h"
#include "levels.h"
#include "s61_assert.h"
#include "transport.h"
#include "usb.h"
#include "version.h"

#define S61_PORT_NAME "S61 Controls"
#define S61_LOG_PATH "/tmp/s61helper.log"
#define S61_LOCK_PATH "/tmp/s61helper.lock"
#define S61_OPTIONS_FILENAME "options.txt"
#define S61_SAMPLES_FILENAME "samples.txt"
#define S61_PROJECTS_LUA_PATH "/tmp/s61fx/projects.lua"
#define S61_FOLDER_LUA_PATH "/tmp/s61fx/folder.lua"

enum {
    S61_SUPERVISOR_RESTART_COUNT_MAX = 5u,
    S61_SUPERVISOR_FAST_FAIL_WINDOW_S = 60,
    S61_SUPERVISOR_RESTART_DELAY_S = 2u,
    S61_POLL_TIMEOUT_MS = 50,
    S61_STOP_ALARM_S = 2u,
    S61_SLOT_TEXT_BYTES_MAX = 1024u,
    S61_BASE_MIDI_NOTE_DEFAULT = 36u,
    S61_LOG_BYTES_MAX = 256u * 1024u,
    S61_EFFECTS_DRAIN_MAX = 16u,
    S61_PROBE_PATH_BYTES = 128u,
    S61_KEYS_SUBSCRIBE_MS = 2000,
    S61_BLINK_PERIOD_MS = 250
};

S61_STATIC_ASSERT(S61_POLL_TIMEOUT_MS > 0, "Poll timeout must be strictly positive");
S61_STATIC_ASSERT(S61_LOG_BYTES_MAX >= 4096u, "Log size cap must be at least 4 KB");
S61_STATIC_ASSERT(S61_EFFECTS_DRAIN_MAX > 0u, "Effects drain bound must be positive");
S61_STATIC_ASSERT(S61_KEYS_SUBSCRIBE_MS > 0, "Keys subscribe interval must be positive");
S61_STATIC_ASSERT(S61_BLINK_PERIOD_MS > 0, "Blink period must be positive");

static const uint8_t s61_giveback_report[APP_RUNTIME_MODE_REPORT_BYTES] = {
    APP_RUNTIME_MODE_REPORT_ID, 0x93u, 0x00u
};

typedef struct {
    transport_alsa_t transport_alsa;
    transport_t transport;
    app_daemon_t daemon;
    app_runtime_t runtime;
    app_backend_t backend;
    int usb_last_errno;
    char options_path[APP_OPTIONS_PATH_BYTES_MAX];
    bool options_path_valid;
    bool log_file_owned;
    bool usb_first_report_logged;
    bool projects_loaded;
    int64_t next_keys_subscribe_ms;
    int64_t next_blink_ms;
    bool blink_phase;
    uint8_t fixed_vel_applied;
    /* Sound page's List/Effects sub-pages, mirrored so s61_sync_effects_backend_requests can
     * tell "just opened" or "slot/kind changed" from "still showing the same one". */
    bool backend_effects_slot_open;
    uint8_t backend_effects_slot_index;
    bool backend_instruments_open;
    uint8_t backend_instruments_kind;
    /* "Look on the drives" (docs/controls.md, "Projects"): same edge-detect shape as the two
     * fields above, for the Browse view's current folder number. */
    bool backend_folder_open;
    uint8_t backend_folder_number;
    bool browse_loaded;
} s61_host_t;

static s61_host_t g_host;
static volatile sig_atomic_t g_stop_requested = 0;
static volatile sig_atomic_t g_usb_fd_active = -1;
static volatile sig_atomic_t g_usb_taken_active = 0;
static volatile sig_atomic_t g_supervisor_child_pid = -1;
static volatile sig_atomic_t g_supervisor_stop = 0;

void logf_(const char *fmt, ...);

static void s61_rotate_log_if_needed(void)
{
    if (!g_host.log_file_owned) {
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

    struct timespec now_ts = {0, 0};
    int clock_rc = clock_gettime(CLOCK_MONOTONIC, &now_ts);
    s61_assert(clock_rc == 0);
    s61_assert(now_ts.tv_nsec >= 0);

    (void)fprintf(
        stderr, "[%6ld.%03ld] ", (long)now_ts.tv_sec, now_ts.tv_nsec / 1000000L);
    va_list args;
    va_start(args, fmt);
    (void)vfprintf(stderr, fmt, args);
    va_end(args);
    (void)fputc('\n', stderr);
    (void)fflush(stderr);
}

static int64_t s61_monotonic_ms(void)
{
    struct timespec now_ts = {0, 0};
    int clock_rc = clock_gettime(CLOCK_MONOTONIC, &now_ts);
    s61_assert(clock_rc == 0);
    s61_assert(now_ts.tv_nsec >= 0 && now_ts.tv_nsec < 1000000000L);
    return ((int64_t)now_ts.tv_sec * 1000LL) + ((int64_t)now_ts.tv_nsec / 1000000LL);
}

static void s61_slot_sink_adapter(void *ctx, uint16_t slot, const char *text)
{
    (void)ctx;
    s61_assert(text != NULL);
    size_t text_len = strlen(text);
    s61_assert(text_len <= S61_SLOT_TEXT_BYTES_MAX);
    display_set((unsigned)slot, text, (unsigned)text_len);
}

static bool s61_hid_send_adapter(
    void *ctx,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len)
{
    s61_assert(ctx != NULL);
    s61_assert(report_bytes != NULL);
    s61_assert(report_bytes_len > 0u);

    s61_host_t *host = (s61_host_t *)ctx;
    if (host->runtime.usb_fd < 0 || !host->runtime.usb_taken_over) {
        return false;
    }
    ssize_t written = keyboard_write(
        host->runtime.usb_fd, report_bytes, (size_t)report_bytes_len);
    if (written != (ssize_t)report_bytes_len) {
        logf_("hid write failed: %s", strerror(errno));
        return false;
    }
    return true;
}

static int s61_ops_usb_open(void *ctx, char *path_out, size_t path_cap, uint8_t *key_count_out)
{
    s61_host_t *host = (s61_host_t *)ctx;
    s61_assert(host != NULL);
    int fd = keyboard_open(path_out, path_cap);
    if (fd < 0) {
        int err = errno;
        if (err != ENODEV && err != host->usb_last_errno) {
            host->usb_last_errno = err;
            logf_("cannot open keyboard at %s: %s", path_out, strerror(err));
        }
        return -1;
    }
    host->usb_last_errno = 0;
    host->usb_first_report_logged = false;
    const char *model = (keyboard_model != NULL) ? keyboard_model->name : "S61";
    *key_count_out = (keyboard_model != NULL && keyboard_model->keys == APP_KEY_COUNT_S49)
        ? APP_KEY_COUNT_S49
        : APP_KEY_COUNT_S61;
    logf_("reading %s, %s", path_out, model);
    g_usb_fd_active = (sig_atomic_t)fd;
    return fd;
}

static void s61_ops_usb_close(void *ctx, int usb_fd)
{
    s61_host_t *host = (s61_host_t *)ctx;
    s61_assert(host != NULL);
    host->usb_first_report_logged = false;
    g_usb_taken_active = 0;
    g_usb_fd_active = -1;
    keyboard_close(usb_fd);
}

static int64_t s61_ops_usb_write(void *ctx, int usb_fd, const uint8_t *bytes, size_t len)
{
    (void)ctx;
    return (int64_t)keyboard_write(usb_fd, bytes, len);
}

static int64_t s61_ops_usb_read(
    void *ctx,
    int usb_fd,
    uint8_t *bytes,
    size_t cap,
    bool *would_block_out)
{
    s61_host_t *host = (s61_host_t *)ctx;
    s61_assert(host != NULL);
    s61_assert(bytes != NULL);
    s61_assert(would_block_out != NULL);
    ssize_t n = keyboard_read(usb_fd, bytes, cap);
    *would_block_out = (n < 0 && (errno == EAGAIN || errno == EINTR));
    if (n > 0 && !host->usb_first_report_logged) {
        host->usb_first_report_logged = true;
        logf_("first report: %u bytes, id=0x%02x", (unsigned)n, (unsigned)bytes[0]);
    }
    return (int64_t)n;
}

static void s61_ops_display_connect(void *ctx)
{
    (void)ctx;
    g_usb_taken_active = 1;
    display_connect();
}

static void s61_ops_display_disconnect(void *ctx)
{
    (void)ctx;
    g_usb_taken_active = 0;
    display_disconnect();
}

static bool s61_ops_options_save(void *ctx, const app_options_t *options)
{
    s61_host_t *host = (s61_host_t *)ctx;
    s61_assert(host != NULL);
    if (!host->options_path_valid) {
        return true;
    }
    return app_options_save_file(options, host->options_path) == APP_OPTIONS_OK;
}

static bool s61_ops_transport_reopen(void *ctx)
{
    s61_host_t *host = (s61_host_t *)ctx;
    s61_assert(host != NULL);
    transport_close(&host->transport);
    transport_alsa_config_t cfg = {.port_name = S61_PORT_NAME, .device_name = "default"};
    return transport_init(&host->transport, &cfg) == TRANSPORT_STATUS_OK;
}

static void s61_ops_log_event(void *ctx, const char *event_name)
{
    (void)ctx;
    logf_("%s", event_name);
}

static const app_runtime_ops_t g_host_ops = {
    .usb_open = s61_ops_usb_open,
    .usb_close = s61_ops_usb_close,
    .usb_write = s61_ops_usb_write,
    .usb_read = s61_ops_usb_read,
    .display_connect = s61_ops_display_connect,
    .display_disconnect = s61_ops_display_disconnect,
    .options_save = s61_ops_options_save,
    .transport_reopen = s61_ops_transport_reopen,
    .log_event = s61_ops_log_event
};

static void s61_backend_send_effects_cmd(void *ctx, const uint8_t *bytes, uint16_t len)
{
    (void)ctx;
    s61_assert(bytes != NULL);
    s61_assert(len >= 1u && len <= APP_BACKEND_CMD_BYTES_MAX);
    if (effects_fd() < 0) {
        return;
    }
    effects_command(bytes, (unsigned)len);
}

static int s61_backend_poll_answer(void *ctx)
{
    (void)ctx;
    if (effects_fd() < 0) {
        return 0;
    }
    return effects_answer();
}

static const app_backend_ops_t g_backend_ops = {
    .send_effects_cmd = s61_backend_send_effects_cmd,
    .poll_answer = s61_backend_poll_answer,
    .log_event = s61_ops_log_event
};

static void s61_levels_on_levels(
    void *ctx,
    const struct mixer_view *view,
    const int meter_levels[9][2])
{
    s61_assert(ctx != NULL);
    s61_assert(view != NULL);
    s61_assert(meter_levels != NULL);
    s61_host_t *host = (s61_host_t *)ctx;
    display_levels(view, meter_levels);
    app_controller_set_meters(&host->daemon.controller, meter_levels);
    host->daemon.slots_dirty = true;
}

static void s61_levels_on_parts(
    void *ctx,
    const struct mixer_view *view,
    int track,
    const char *digits)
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
    logf_("levels effect event drained: %d", answer);
}

static void s61_levels_on_scale_seen(void *ctx, const char *root, const char *name)
{
    s61_assert(ctx != NULL);
    s61_assert(root != NULL);
    s61_assert(name != NULL);
    (void)ctx;
    logf_("levels scale seen: %s %s", root, name);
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

static void s61_signal_handler(int signal_num)
{
    if ((signal_num == SIGTERM || signal_num == SIGINT || signal_num == SIGHUP) &&
        g_stop_requested == 0) {
        g_stop_requested = 1;
        (void)alarm(S61_STOP_ALARM_S);
        return;
    }

    if (signal_num == SIGSEGV || signal_num == SIGBUS) {
        levels_fault();
    }

    char message[] = "stopped by signal 00\n";
    message[18] = (char)('0' + ((signal_num / 10) % 10));
    message[19] = (char)('0' + (signal_num % 10));
    if (write(STDERR_FILENO, message, sizeof(message) - 1u) < 0) {
        /* Best-effort diagnostic write inside signal handler. */
    }

    static const uint8_t dark_keys[APP_LIGHTS_KEY_REPORT_BYTES] = {
        APP_LIGHTS_KEY_REPORT_ID
    };
    int active_fd = (int)g_usb_fd_active;
    if (active_fd >= 0 && g_usb_taken_active != 0) {
        (void)keyboard_write(active_fd, dark_keys, sizeof(dark_keys));
        (void)keyboard_write(active_fd, s61_giveback_report, sizeof(s61_giveback_report));
    }
    if (active_fd >= 0) {
        keyboard_release(active_fd);
    }

    _exit(g_stop_requested != 0 ? APP_RUNTIME_EXIT_OK : APP_RUNTIME_EXIT_FAULT);
}

static void s61_install_signal_handlers(void)
{
    static const int handled_signals[] = {
        SIGTERM, SIGINT, SIGHUP, SIGALRM, SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL
    };
    struct sigaction action;
    (void)memset(&action, 0, sizeof(action));
    action.sa_handler = s61_signal_handler;
    (void)sigemptyset(&action.sa_mask);

    for (size_t i = 0u; i < sizeof(handled_signals) / sizeof(handled_signals[0]); i++) {
        int rc = sigaction(handled_signals[i], &action, NULL);
        s61_assert(rc == 0);
    }
    struct sigaction ignore_pipe;
    (void)memset(&ignore_pipe, 0, sizeof(ignore_pipe));
    ignore_pipe.sa_handler = SIG_IGN;
    (void)sigemptyset(&ignore_pipe.sa_mask);
    int pipe_rc = sigaction(SIGPIPE, &ignore_pipe, NULL);
    s61_assert(pipe_rc == 0);
}

static void s61_supervisor_signal_handler(int signal_num)
{
    g_supervisor_stop = 1;
    pid_t child_pid = (pid_t)g_supervisor_child_pid;
    if (child_pid > 0) {
        (void)kill(child_pid, signal_num);
    }
}

static void s61_detach_process(void)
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
        g_host.log_file_owned = true;
    }

    sigset_t empty_mask;
    (void)sigemptyset(&empty_mask);
    (void)sigprocmask(SIG_SETMASK, &empty_mask, NULL);
    for (int sig_num = 1; sig_num < NSIG; sig_num++) {
        (void)signal(sig_num, SIG_DFL);
    }
    (void)signal(SIGPIPE, SIG_IGN);
    struct sched_param sched_cfg = {0};
    (void)sched_setscheduler(0, SCHED_OTHER, &sched_cfg);
    if (chdir("/") != 0) {
        /* Non-fatal if root directory is inaccessible. */
    }
}

static int s61_acquire_lockfile(void)
{
    int lock_fd = open(S61_LOCK_PATH, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock_fd < 0) {
        logf_("lockfile open failed: %s", strerror(errno));
        return -1;
    }
    if (flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
        (void)close(lock_fd);
        return -1;
    }
    return lock_fd;
}

static void s61_supervisor_run(void)
{
    struct sigaction action;
    (void)memset(&action, 0, sizeof(action));
    action.sa_handler = s61_supervisor_signal_handler;
    (void)sigemptyset(&action.sa_mask);
    s61_assert(sigaction(SIGTERM, &action, NULL) == 0);
    s61_assert(sigaction(SIGINT, &action, NULL) == 0);

    app_supervisor_t sup;
    app_supervisor_init(
        &sup,
        S61_SUPERVISOR_RESTART_COUNT_MAX,
        S61_SUPERVISOR_FAST_FAIL_WINDOW_S,
        S61_SUPERVISOR_RESTART_DELAY_S);

    for (;;) {
        int64_t start_ms = s61_monotonic_ms();
        pid_t child_pid = fork();
        if (child_pid == 0) {
            return;
        }
        if (child_pid < 0) {
            logf_("supervisor fork failed: %s", strerror(errno));
            return;
        }

        g_supervisor_child_pid = (sig_atomic_t)child_pid;
        int wait_status = 0;
        while (waitpid(child_pid, &wait_status, 0) < 0) {
            if (errno != EINTR) {
                _exit(APP_RUNTIME_EXIT_ERROR);
            }
        }
        g_supervisor_child_pid = -1;

        int exit_code = WIFEXITED(wait_status) ? WEXITSTATUS(wait_status) : APP_RUNTIME_EXIT_FAULT;
        bool signaled = WIFSIGNALED(wait_status);
        int64_t elapsed_s = (s61_monotonic_ms() - start_ms) / 1000LL;
        uint32_t delay_s = 0u;
        app_supervisor_action_t decision = app_supervisor_decide(
            &sup, exit_code, signaled, g_supervisor_stop != 0, elapsed_s, &delay_s);

        if (decision == APP_SUPERVISOR_STOP_OK) {
            _exit(APP_RUNTIME_EXIT_OK);
        }
        if (decision == APP_SUPERVISOR_STOP_ERROR) {
            logf_("failed %u times, not restarting", sup.rapid_fail_count);
            _exit(APP_RUNTIME_EXIT_ERROR);
        }
        logf_("restarting after fault or transient init failure");
        (void)sleep(delay_s);
    }
}

static void s61_resolve_sidecar_paths(s61_host_t *host)
{
    s61_assert(host != NULL);
    char exe_path[APP_OPTIONS_PATH_BYTES_MAX];
    ssize_t link_len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1u);
    if (link_len <= 0 || (size_t)link_len >= sizeof(exe_path)) {
        return;
    }
    exe_path[link_len] = '\0';
    char *last_slash = strrchr(exe_path, '/');
    if (last_slash == NULL) {
        return;
    }
    size_t dir_len = (size_t)(last_slash - exe_path) + 1u;
    size_t max_name = (sizeof(S61_SAMPLES_FILENAME) > sizeof(S61_OPTIONS_FILENAME))
        ? sizeof(S61_SAMPLES_FILENAME)
        : sizeof(S61_OPTIONS_FILENAME);
    if (dir_len + max_name > sizeof(host->options_path)) {
        return;
    }

    char samples_path[APP_OPTIONS_PATH_BYTES_MAX];
    (void)memcpy(samples_path, exe_path, dir_len);
    (void)memcpy(samples_path + dir_len, S61_SAMPLES_FILENAME, sizeof(S61_SAMPLES_FILENAME));
    samples_remember(samples_path);

    (void)memcpy(host->options_path, exe_path, dir_len);
    (void)memcpy(host->options_path + dir_len, S61_OPTIONS_FILENAME, sizeof(S61_OPTIONS_FILENAME));
    host->options_path_valid = true;

    app_options_status_t st =
        app_options_load_file(&host->daemon.controller.options, host->options_path);
    if (st == APP_OPTIONS_ERR_CORRUPT || st == APP_OPTIONS_ERR_RANGE) {
        logf_("options.txt legacy or invalid, using defaults");
        host->daemon.controller.options.is_dirty = false;
    }
}

static bool s61_host_init(s61_host_t *host)
{
    s61_assert(host != NULL);
    bool keep_log_flag = host->log_file_owned;
    (void)memset(host, 0, sizeof(*host));
    host->log_file_owned = keep_log_flag;

    transport_alsa_bind(&host->transport_alsa, &host->transport);
    transport_alsa_config_t alsa_cfg = {.port_name = S61_PORT_NAME, .device_name = "default"};
    if (transport_init(&host->transport, &alsa_cfg) != TRANSPORT_STATUS_OK) {
        logf_("could not open ALSA transport \"%s\"", S61_PORT_NAME);
        return false;
    }

    uint8_t keys = (keyboard_model != NULL && keyboard_model->keys == APP_KEY_COUNT_S49)
        ? APP_KEY_COUNT_S49
        : APP_KEY_COUNT_S61;
    app_daemon_config_t d_cfg = {
        .transport = &host->transport,
        .slot_sink = s61_slot_sink_adapter,
        .slot_sink_ctx = host,
        .hid_send = s61_hid_send_adapter,
        .hid_send_ctx = host,
        .key_count = keys,
        .base_midi_note = S61_BASE_MIDI_NOTE_DEFAULT
    };
    app_daemon_init(&host->daemon, &d_cfg);
    app_runtime_init(&host->runtime, &host->daemon, &g_host_ops, host);
    app_backend_init(&host->backend, &g_backend_ops, host);
    s61_resolve_sidecar_paths(host);
    levels_set_sink(&g_levels_sink, host);

    int64_t now_ms = s61_monotonic_ms();
    transport_alsa_try_subscribe_keys(&host->transport);
    transport_alsa_set_fixed_velocity(&host->transport, host->daemon.fixed_velocity);
    host->fixed_vel_applied = host->daemon.fixed_velocity;
    host->next_keys_subscribe_ms = now_ms + S61_KEYS_SUBSCRIBE_MS;
    host->next_blink_ms = now_ms + S61_BLINK_PERIOD_MS;

    if (!display_start()) {
        logf_("the screens stay off: display_start failed");
    } else if (!levels_start()) {
        logf_("no meters: levels_start failed");
    }
    if (!effects_start()) {
        logf_("no Effects page: %s", strerror(errno));
    } else {
        (void)app_backend_request_projects(&host->backend);
    }
    logf_("sequencer port \"%s\" open", S61_PORT_NAME);
    return true;
}

static void s61_load_projects_into_selector(s61_host_t *host)
{
    s61_assert(host != NULL);
    host->projects_loaded = true;

    char names[APP_BACKEND_PROJECTS_MAX][APP_SOUND_TEXT_BYTES_MAX];
    uint8_t total_count = app_backend_load_projects_file(
        S61_PROJECTS_LUA_PATH, names, APP_BACKEND_PROJECTS_MAX);
    s61_assert(total_count >= 1u && total_count <= APP_BACKEND_PROJECTS_MAX);

    app_pages_sound_set_projects(
        &host->daemon.controller.sound,
        (const char (*)[APP_SOUND_TEXT_BYTES_MAX])names,
        total_count);
    host->daemon.slots_dirty = true;
    logf_("projects loaded into selector: %u entries", (unsigned)total_count);
}

/* docs/controls.md, "Projects": "Look on the drives". Mirrors s61_load_projects_into_selector
 * above for a FOLDER_THERE answer (helper/instruments.c tell_folder): reads the same folder.lua
 * lua/mpc_adapter.lua's poll_folder_file/resolve_folder_path read, into the Browse view's rows. */
static void s61_load_folder_into_browser(s61_host_t *host)
{
    s61_assert(host != NULL);
    host->browse_loaded = true;

    char names[APP_BROWSE_ENTRIES_MAX][APP_SOUND_TEXT_BYTES_MAX];
    bool is_folder[APP_BROWSE_ENTRIES_MAX];
    uint8_t folder_numbers[APP_BROWSE_ENTRIES_MAX];
    uint8_t count = app_backend_load_folder_file(
        S61_FOLDER_LUA_PATH, names, is_folder, folder_numbers, APP_BROWSE_ENTRIES_MAX);

    app_pages_sound_set_browse_entries(
        &host->daemon.controller.sound,
        (const char (*)[APP_SOUND_TEXT_BYTES_MAX])names,
        is_folder,
        folder_numbers,
        count);
    host->daemon.slots_dirty = true;
    logf_("folder loaded into browser: %u entries", (unsigned)count);
}

/* "Look on the drives": same edge-detect shape as the effects-slot/instruments-kind blocks in
 * s61_sync_effects_backend_requests below (its own tail calls this), split out to keep that
 * function's body under TigerStyle's line bound. Requests helper/instruments.c's 'S n' only
 * while the Browse view is the one actually shown, and only when the folder number it wants
 * changed (descend/ascend), never on every tick the same folder stays open. */
static void s61_sync_folder_backend_request(s61_host_t *host, const app_controller_t *controller)
{
    s61_assert(host != NULL);
    s61_assert(controller != NULL);

    bool on_browse = controller->active_page == APP_PAGE_SOUND &&
        controller->sound.active_page == APP_SOUND_PAGE_LIST &&
        controller->sound.list.kind == APP_LIST_KIND_PROJECTS &&
        controller->sound.project_view == APP_PROJECT_VIEW_BROWSE;
    if (!on_browse) {
        host->backend_folder_open = false;
        return;
    }

    uint8_t number = controller->sound.browse_folder_number;
    if (!host->backend_folder_open || number != host->backend_folder_number) {
        if (app_backend_request_folder(&host->backend, number)) {
            host->backend_folder_open = true;
            host->backend_folder_number = number;
            host->browse_loaded = false;
        }
    }
}

/*
 * Drives helper/effects.c's and helper/instruments.c's letter-command queue (app_backend.h)
 * from the Sound page's own state, re-issued each tick the page/slot/kind stays the same so it
 * is a no-op: app_backend_request_effects_slot/_instruments are themselves idempotent per call
 * (they only drop on range error), so the edge-detect here exists to avoid flooding the MIDI
 * link with a repeat request every 50ms rather than to keep correctness.
 *
 * docs/controls.md, "Instruments, keygroups, and kits": F1/F2/F3 on a plugin track list
 * instruments (instruments.h I 0); on a keygroup or drum track, keygroups (I 1) or kits (I 2).
 * The Effects page's own F-list (FXLIST) instead opens with effects.h's O (open list for slot).
 */
static void s61_sync_effects_backend_requests(s61_host_t *host)
{
    s61_assert(host != NULL);
    if (effects_fd() < 0) {
        /* effects_start() never ran or failed (see s61_host_init): app_backend_send_cmd would
         * still count a "sent" command that s61_backend_send_effects_cmd silently drops, so
         * pending_commands_count would drift until the bound trips on every later tick. */
        host->backend_effects_slot_open = false;
        host->backend_instruments_open = false;
        return;
    }
    const app_controller_t *controller = &host->daemon.controller;
    bool on_sound_page = controller->active_page == APP_PAGE_SOUND;
    const app_sound_list_t *list = &controller->sound.list;

    /* The Effects page itself, or the List page browsing FXLIST (the slot row's own F-list,
     * app_pages_sound_render_list's S_FX_LIST_SLOT): both show slot selected_slot_index's
     * effects, so both open it with effects.h's O (app_backend_request_effects_slot). */
    bool on_effects_slot =
        on_sound_page && controller->sound.active_page == APP_SOUND_PAGE_EFFECTS;
    bool on_fxlist = on_sound_page &&
        controller->sound.active_page == APP_SOUND_PAGE_LIST &&
        list->kind == APP_LIST_KIND_FXLIST;
    if (on_effects_slot || on_fxlist) {
        uint8_t slot = controller->sound.selected_slot_index;
        if (!host->backend_effects_slot_open || slot != host->backend_effects_slot_index) {
            if (app_backend_request_effects_slot(&host->backend, slot)) {
                host->backend_effects_slot_open = true;
                host->backend_effects_slot_index = slot;
            }
        }
    } else {
        host->backend_effects_slot_open = false;
    }

    /* The List page browsing instruments, keygroups, or kits (not FXLIST/PROJECTS, handled
     * above/by app_backend_request_projects): opens with instruments.h's I. */
    bool on_instruments_list = on_sound_page &&
        controller->sound.active_page == APP_SOUND_PAGE_LIST &&
        list->kind != APP_LIST_KIND_FXLIST &&
        list->kind != APP_LIST_KIND_PROJECTS;
    if (on_instruments_list) {
        /* instruments.h I: 0 = instruments, 1 = keygroups, 2 = drum kits (app_list_kind_t's
         * PLUGINS/KEYGROUPS/KITS are 1/2/3, one past the instruments.h numbering). */
        uint8_t kind = (uint8_t)list->kind - 1u;
        if (!host->backend_instruments_open || kind != host->backend_instruments_kind) {
            if (app_backend_request_instruments(&host->backend, kind)) {
                host->backend_instruments_open = true;
                host->backend_instruments_kind = kind;
            }
        }
    } else {
        host->backend_instruments_open = false;
    }
    s61_sync_folder_backend_request(host, controller);
}

static void s61_drain_key_events(s61_host_t *host)
{
    s61_assert(host != NULL);
    bool any_key = false;

    for (uint32_t idx = 0u; idx < TRANSPORT_ALSA_KEY_EVENTS_MAX; idx++) {
        uint8_t note = 0u;
        bool is_on = false;
        if (!transport_alsa_poll_key_event(&host->transport, &note, &is_on)) {
            break;
        }
        if (note < APP_MIDI_NOTE_COUNT) {
            app_lights_set_note_held(&host->daemon.controller.lights, note, is_on);
        }
        any_key = true;
    }

    if (any_key) {
        bool was_idle = host->daemon.controller.screen_idle;
        app_controller_note_activity(&host->daemon.controller);
        if (was_idle) {
            host->daemon.slots_dirty = true;
        }
        host->daemon.lights_force_flush = true;
    }
}

static void s61_sync_fixed_velocity(s61_host_t *host)
{
    s61_assert(host != NULL);
    uint8_t desired = host->daemon.fixed_velocity;
    if (desired != host->fixed_vel_applied) {
        transport_alsa_set_fixed_velocity(&host->transport, desired);
        host->fixed_vel_applied = desired;
    }
}

static void s61_tick_timers(s61_host_t *host, int64_t now_ms)
{
    s61_assert(host != NULL);
    if (now_ms >= host->next_keys_subscribe_ms) {
        transport_alsa_try_subscribe_keys(&host->transport);
        host->next_keys_subscribe_ms = now_ms + S61_KEYS_SUBSCRIBE_MS;
    }
    if (app_controller_tick_idle(&host->daemon.controller)) {
        host->daemon.slots_dirty = true;
        host->daemon.lights_force_flush = true;
    }
    if (now_ms >= host->next_blink_ms) {
        host->blink_phase = !host->blink_phase;
        app_controller_set_blink(&host->daemon.controller, host->blink_phase);
        host->next_blink_ms = now_ms + S61_BLINK_PERIOD_MS;
    }
}

static void s61_poll_and_tick(s61_host_t *host)
{
    s61_assert(host != NULL);
    struct pollfd fds[3];
    nfds_t nfds = 0u;
    int usb_idx = -1;

    if (host->runtime.usb_fd >= 0) {
        usb_idx = (int)nfds;
        fds[nfds].fd = host->runtime.usb_fd;
        fds[nfds].events = KEYBOARD_READY;
        fds[nfds].revents = 0;
        nfds++;
    }
    int tr_fd = transport_poll_fd(&host->transport);
    if (tr_fd >= 0) {
        fds[nfds].fd = tr_fd;
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        nfds++;
    }
    int fx_fd = effects_fd();
    if (fx_fd >= 0) {
        fds[nfds].fd = fx_fd;
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        nfds++;
    }
    s61_assert(nfds <= 3u);

    int ready = poll(fds, nfds, S61_POLL_TIMEOUT_MS);
    if (ready < 0) {
        if (errno != EINTR) {
            logf_("poll failed: %s", strerror(errno));
        }
        return;
    }

    (void)app_backend_drain_answers(&host->backend, S61_EFFECTS_DRAIN_MAX);
    if (!host->backend.projects_ready) {
        host->projects_loaded = false;
    } else if (!host->projects_loaded) {
        s61_load_projects_into_selector(host);
    }
    if (!host->backend.folder_ready) {
        host->browse_loaded = false;
    } else if (!host->browse_loaded) {
        s61_load_folder_into_browser(host);
    }
    s61_sync_effects_backend_requests(host);

    bool usb_hung_up = false;
    bool usb_readable = false;
    if (usb_idx >= 0) {
        short rev = fds[usb_idx].revents;
        usb_hung_up = (rev & (POLLERR | POLLHUP | POLLNVAL)) != 0;
        usb_readable = !usb_hung_up && ((rev & KEYBOARD_READY) != 0);
    }
    int64_t now_ms = s61_monotonic_ms();
    s61_tick_timers(host, now_ms);
    app_runtime_tick(&host->runtime, now_ms, usb_readable, usb_hung_up);
    s61_drain_key_events(host);
    s61_sync_fixed_velocity(host);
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
        const char *model_name = (model != NULL && model->name != NULL) ? model->name : "unknown";
        int keys = (model != NULL) ? model->keys : 0;
        (void)close(usb_fd);
        (void)printf("usb: model=%s keys=%d path=%s\n", model_name, keys, usb_path);
    } else {
        int usb_err = errno;
        (void)printf(
            "usb: model=none keys=0 path=none errno=%d (%s)\n",
            usb_err,
            strerror(usb_err));
    }

    transport_alsa_t alsa;
    transport_t tr;
    (void)memset(&alsa, 0, sizeof(alsa));
    transport_alsa_bind(&alsa, &tr);
    transport_alsa_config_t alsa_cfg = {.port_name = "S61 Probe", .device_name = "default"};
    transport_status_t alsa_st = transport_init(&tr, &alsa_cfg);
    if (alsa_st == TRANSPORT_STATUS_OK) {
        int alsa_fd = transport_poll_fd(&tr);
        transport_close(&tr);
        (void)printf("alsa: ok poll_fd=%d\n", alsa_fd);
    } else {
        (void)printf("alsa: unavailable status=%d\n", (int)alsa_st);
    }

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

int main(int argc, char **argv)
{
    s61_assert(argc >= 0);
    s61_assert(argv != NULL || argc == 0);

    if (argc > 1 && argv != NULL && argv[1] != NULL &&
        strcmp(argv[1], "--probe") == 0) {
        return s61_run_probe();
    }

    bool detached = (argc > 1 && argv != NULL && argv[1] != NULL &&
        strcmp(argv[1], "--detach") == 0);
    if (detached) {
        s61_detach_process();
        if (s61_acquire_lockfile() < 0) {
            logf_("already running");
            return APP_RUNTIME_EXIT_OK;
        }
        if (ftruncate(STDERR_FILENO, 0) != 0) {
            /* Keep existing log content if truncation fails. */
        }
        s61_supervisor_run();
    } else if (s61_acquire_lockfile() < 0) {
        logf_("already running");
        return APP_RUNTIME_EXIT_OK;
    }

    s61_install_signal_handlers();
    logf_("s61helper %s", VERSION);

    if (!s61_host_init(&g_host)) {
        return APP_RUNTIME_EXIT_RETRY;
    }

    while (g_stop_requested == 0) {
        s61_poll_and_tick(&g_host);
    }

    app_runtime_options_flush(&g_host.runtime, INT64_MAX);
    app_runtime_usb_disconnect(&g_host.runtime, true);
    transport_close(&g_host.transport);
    logf_("stopped");
    return APP_RUNTIME_EXIT_OK;
}
