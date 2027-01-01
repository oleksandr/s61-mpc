/*
 * s61helper: Komplete Kontrol S61/S49 MK2 host daemon for MPC.
 *
 * Bridges USB HID controls/LEDs, dual OLED screens, level meters, effects
 * scanning, and the ALSA sequencer transport (loaded dynamically via dlopen
 * inside transport_alsa.c; no direct -lasound dependency) to app_daemon_t.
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
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app/app_daemon.h"
#include "app/app_lights.h"
#include "app/app_options.h"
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

enum {
    S61_EXIT_OK = 0,
    S61_EXIT_ERROR = 1,
    S61_EXIT_FAULT = 3,

    S61_SUPERVISOR_RESTART_COUNT_MAX = 5u,
    S61_SUPERVISOR_FAST_FAIL_WINDOW_S = 60,
    S61_SUPERVISOR_RESTART_DELAY_S = 2u,

    S61_POLL_TIMEOUT_MS = 50,
    S61_USB_RETRY_INTERVAL_MS = 1000,
    S61_STOP_ALARM_S = 2u,

    S61_HID_READ_BYTES_MAX = 64u,
    S61_HID_READ_BUDGET_MAX = 16u,
    S61_USB_PATH_BYTES_MAX = 64u,
    S61_SLOT_TEXT_BYTES_MAX = 1024u,
    S61_BASE_MIDI_NOTE_DEFAULT = 36u,

    S61_MODE_REPORT_ID = 0xA0u,
    S61_MODE_REPORT_BYTES_LEN = 3u
};

S61_STATIC_ASSERT(
    S61_POLL_TIMEOUT_MS > 0,
    "Poll timeout must be strictly positive");
S61_STATIC_ASSERT(
    S61_HID_READ_BUDGET_MAX > 0u,
    "HID read budget per tick must be positive");

/* Komplete Kontrol S61/S49 MK2 HID mode report 0xA0: take over / give back controls. */
static const uint8_t s61_takeover_report[S61_MODE_REPORT_BYTES_LEN] = {
    S61_MODE_REPORT_ID, 0x00u, 0x10u
};
static const uint8_t s61_giveback_report[S61_MODE_REPORT_BYTES_LEN] = {
    S61_MODE_REPORT_ID, 0x93u, 0x00u
};

typedef struct {
    transport_alsa_t transport_alsa;
    transport_t transport;
    app_daemon_t daemon;
    int usb_fd;
    int usb_last_errno;
    int64_t usb_next_probe_ms;
    bool usb_taken_over;
    char options_path[APP_OPTIONS_PATH_BYTES_MAX];
    bool options_path_valid;
} s61_runtime_t;

static s61_runtime_t g_runtime;
static volatile sig_atomic_t g_stop_requested = 0;
static volatile sig_atomic_t g_usb_fd_active = -1;
static volatile sig_atomic_t g_usb_taken_active = 0;
static volatile sig_atomic_t g_supervisor_child_pid = -1;
static volatile sig_atomic_t g_supervisor_stop = 0;

void logf_(const char *fmt, ...);

void logf_(const char *fmt, ...)
{
    s61_assert(fmt != NULL);

    struct timespec now_ts = {0, 0};
    int clock_rc = clock_gettime(CLOCK_MONOTONIC, &now_ts);
    s61_assert(clock_rc == 0);
    s61_assert(now_ts.tv_nsec >= 0);

    (void)fprintf(
        stderr,
        "[%6ld.%03ld] ",
        (long)now_ts.tv_sec,
        now_ts.tv_nsec / 1000000L);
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
    s61_assert(now_ts.tv_nsec >= 0);
    s61_assert(now_ts.tv_nsec < 1000000000L);

    return ((int64_t)now_ts.tv_sec * 1000LL) + ((int64_t)now_ts.tv_nsec / 1000000LL);
}

static void s61_slot_sink_adapter(void *ctx, uint16_t slot, const char *text)
{
    (void)ctx;
    s61_assert(text != NULL);

    size_t text_bytes_len = strlen(text);
    s61_assert(text_bytes_len <= S61_SLOT_TEXT_BYTES_MAX);
    display_set((unsigned)slot, text, (unsigned)text_bytes_len);
}

static bool s61_hid_send_adapter(
    void *ctx,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len)
{
    s61_assert(ctx != NULL);
    s61_assert(report_bytes != NULL);
    s61_assert(report_bytes_len > 0u);

    s61_runtime_t *runtime = (s61_runtime_t *)ctx;
    if (runtime->usb_fd < 0 || !runtime->usb_taken_over) {
        return false;
    }

    ssize_t written_bytes = keyboard_write(
        runtime->usb_fd,
        report_bytes,
        (size_t)report_bytes_len);
    if (written_bytes != (ssize_t)report_bytes_len) {
        logf_("hid write failed: %s", strerror(errno));
        return false;
    }
    return true;
}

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
        if (keyboard_write(active_fd, dark_keys, sizeof(dark_keys)) < 0) {
            /* Best-effort cleanup inside signal handler. */
        }
        if (keyboard_write(active_fd, s61_giveback_report, sizeof(s61_giveback_report)) < 0) {
            /* Best-effort cleanup inside signal handler. */
        }
    }
    if (active_fd >= 0) {
        keyboard_release(active_fd);
    }

    _exit(g_stop_requested != 0 ? S61_EXIT_OK : S61_EXIT_FAULT);
}

static void s61_install_signal_handlers(void)
{
    static const int handled_signals[] = {
        SIGTERM, SIGINT, SIGHUP, SIGALRM,
        SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL
    };
    const size_t signal_count = sizeof(handled_signals) / sizeof(handled_signals[0]);
    s61_assert(signal_count > 0u);

    struct sigaction action;
    (void)memset(&action, 0, sizeof(action));
    action.sa_handler = s61_signal_handler;
    (void)sigemptyset(&action.sa_mask);

    for (size_t sig_index = 0u; sig_index < signal_count; sig_index++) {
        int rc = sigaction(handled_signals[sig_index], &action, NULL);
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
        _exit(S61_EXIT_ERROR);
    }
    if (pid > 0) {
        _exit(S61_EXIT_OK);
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
    s61_assert(S61_LOCK_PATH[0] == '/');

    int lock_fd = open(S61_LOCK_PATH, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock_fd < 0) {
        logf_("lockfile open failed: %s", strerror(errno));
        return -1;
    }

    if (flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
        (void)close(lock_fd);
        return -1;
    }

    s61_assert(lock_fd >= 0);
    return lock_fd;
}

static void s61_supervisor_install_signals(void)
{
    struct sigaction action;
    (void)memset(&action, 0, sizeof(action));
    action.sa_handler = s61_supervisor_signal_handler;
    (void)sigemptyset(&action.sa_mask);

    int term_rc = sigaction(SIGTERM, &action, NULL);
    int int_rc = sigaction(SIGINT, &action, NULL);
    s61_assert(term_rc == 0);
    s61_assert(int_rc == 0);
}

/*
 * Supervisor loop for --detach mode. Runs forever until the child exits
 * cleanly, SIGTERM/SIGINT arrives, or the child crashes repeatedly within
 * S61_SUPERVISOR_FAST_FAIL_WINDOW_S. Returns in the child process only.
 */
static void s61_supervisor_run(void)
{
    s61_assert(S61_SUPERVISOR_RESTART_COUNT_MAX > 0u);
    s61_assert(S61_SUPERVISOR_RESTART_DELAY_S > 0u);
    s61_supervisor_install_signals();

    uint32_t rapid_fail_count = 0u;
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
                _exit(S61_EXIT_ERROR);
            }
        }
        g_supervisor_child_pid = -1;

        if (g_supervisor_stop != 0) {
            _exit(S61_EXIT_OK);
        }
        if (WIFEXITED(wait_status) && WEXITSTATUS(wait_status) != S61_EXIT_FAULT) {
            _exit(WEXITSTATUS(wait_status));
        }

        int64_t elapsed_s = (s61_monotonic_ms() - start_ms) / 1000LL;
        rapid_fail_count = (elapsed_s < S61_SUPERVISOR_FAST_FAIL_WINDOW_S)
            ? (rapid_fail_count + 1u)
            : 1u;
        if (rapid_fail_count > S61_SUPERVISOR_RESTART_COUNT_MAX) {
            logf_("failed %u times, not restarting", rapid_fail_count);
            _exit(S61_EXIT_ERROR);
        }

        logf_("restarting after unexpected fault");
        (void)sleep(S61_SUPERVISOR_RESTART_DELAY_S);
    }
}

static void s61_resolve_sidecar_paths(s61_runtime_t *runtime)
{
    s61_assert(runtime != NULL);
    s61_assert(!runtime->options_path_valid);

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

    size_t dir_bytes_len = (size_t)(last_slash - exe_path) + 1u;
    size_t name_bytes_max = sizeof(S61_OPTIONS_FILENAME);
    if (sizeof(S61_SAMPLES_FILENAME) > name_bytes_max) {
        name_bytes_max = sizeof(S61_SAMPLES_FILENAME);
    }
    if (dir_bytes_len + name_bytes_max > sizeof(runtime->options_path)) {
        return;
    }

    char samples_path[APP_OPTIONS_PATH_BYTES_MAX];
    (void)memcpy(samples_path, exe_path, dir_bytes_len);
    (void)memcpy(samples_path + dir_bytes_len, S61_SAMPLES_FILENAME, sizeof(S61_SAMPLES_FILENAME));
    samples_remember(samples_path);

    (void)memcpy(runtime->options_path, exe_path, dir_bytes_len);
    (void)memcpy(
        runtime->options_path + dir_bytes_len,
        S61_OPTIONS_FILENAME,
        sizeof(S61_OPTIONS_FILENAME));
    runtime->options_path_valid = true;

    app_options_status_t load_status = app_options_load_file(
        &runtime->daemon.controller.options,
        runtime->options_path);
    if (load_status == APP_OPTIONS_ERR_CORRUPT || load_status == APP_OPTIONS_ERR_RANGE) {
        logf_("options.txt invalid, using defaults");
    }
}

static bool s61_usb_write_checked(
    int usb_fd,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len,
    const char *label)
{
    s61_assert(usb_fd >= 0);
    s61_assert(report_bytes != NULL);
    s61_assert(report_bytes_len > 0u);
    s61_assert(label != NULL);

    ssize_t written_bytes = keyboard_write(usb_fd, report_bytes, (size_t)report_bytes_len);
    if (written_bytes != (ssize_t)report_bytes_len) {
        logf_("%s write failed: %s", label, strerror(errno));
        return false;
    }
    return true;
}

static void s61_usb_disconnect(s61_runtime_t *runtime, bool send_giveback)
{
    s61_assert(runtime != NULL);

    if (runtime->usb_fd < 0) {
        s61_assert(!runtime->usb_taken_over);
        return;
    }

    if (runtime->usb_taken_over) {
        display_disconnect();
        if (send_giveback) {
            static const uint8_t dark_buttons[APP_LIGHTS_BUTTON_REPORT_BYTES] = {
                APP_LIGHTS_BUTTON_REPORT_ID
            };
            static const uint8_t dark_keys[APP_LIGHTS_KEY_REPORT_BYTES] = {
                APP_LIGHTS_KEY_REPORT_ID
            };
            (void)s61_usb_write_checked(
                runtime->usb_fd,
                dark_buttons,
                (uint16_t)sizeof(dark_buttons),
                "dark buttons");
            (void)s61_usb_write_checked(
                runtime->usb_fd,
                dark_keys,
                (uint16_t)sizeof(dark_keys),
                "dark keys");
            if (s61_usb_write_checked(
                    runtime->usb_fd,
                    s61_giveback_report,
                    (uint16_t)sizeof(s61_giveback_report),
                    "give back")) {
                logf_("controls given back");
            }
        }
        runtime->usb_taken_over = false;
        g_usb_taken_active = 0;
    }

    keyboard_close(runtime->usb_fd);
    runtime->usb_fd = -1;
    g_usb_fd_active = -1;

    s61_assert(runtime->usb_fd < 0);
    s61_assert(!runtime->usb_taken_over);
}

static void s61_usb_try_connect(s61_runtime_t *runtime)
{
    s61_assert(runtime != NULL);
    s61_assert(runtime->usb_fd < 0);

    char usb_path[S61_USB_PATH_BYTES_MAX];
    int usb_fd = keyboard_open(usb_path, sizeof(usb_path));
    if (usb_fd < 0) {
        int err = errno;
        if (err != ENODEV && err != runtime->usb_last_errno) {
            runtime->usb_last_errno = err;
            logf_("cannot open keyboard at %s: %s", usb_path, strerror(err));
        }
        return;
    }

    const char *model_name = (keyboard_model != NULL) ? keyboard_model->name : "S61";
    uint8_t detected_key_count =
        (keyboard_model != NULL && keyboard_model->keys == APP_KEY_COUNT_S49)
            ? APP_KEY_COUNT_S49
            : APP_KEY_COUNT_S61;

    logf_("reading %s, %s", usb_path, model_name);
    runtime->usb_fd = usb_fd;
    runtime->usb_last_errno = 0;
    g_usb_fd_active = (sig_atomic_t)usb_fd;
    runtime->daemon.controller.lights.key_count = detected_key_count;

    if (!s61_usb_write_checked(
            usb_fd,
            s61_takeover_report,
            (uint16_t)sizeof(s61_takeover_report),
            "take over")) {
        s61_usb_disconnect(runtime, false);
        return;
    }

    runtime->usb_taken_over = true;
    g_usb_taken_active = 1;
    logf_("controls taken over");

    display_connect();
    app_daemon_status_t reconnect_status = app_daemon_on_usb_reconnect(&runtime->daemon);
    if (reconnect_status != APP_DAEMON_OK) {
        logf_("usb reconnect flush returned %d", (int)reconnect_status);
    }
}

static bool s61_usb_drain_reports(s61_runtime_t *runtime)
{
    s61_assert(runtime != NULL);
    s61_assert(runtime->usb_fd >= 0);

    for (uint32_t read_index = 0u; read_index < S61_HID_READ_BUDGET_MAX; read_index++) {
        uint8_t report_bytes[S61_HID_READ_BYTES_MAX];
        ssize_t bytes_read = keyboard_read(
            runtime->usb_fd,
            report_bytes,
            sizeof(report_bytes));
        if (bytes_read < 0) {
            if (errno == EAGAIN || errno == EINTR) {
                return true;
            }
            logf_("usb read ended: %s", strerror(errno));
            return false;
        }
        if (bytes_read == 0) {
            break;
        }

        s61_assert((size_t)bytes_read <= sizeof(report_bytes));
        app_daemon_status_t report_status = app_daemon_on_hid_report(
            &runtime->daemon,
            report_bytes,
            (uint16_t)bytes_read);
        if (report_status == APP_DAEMON_ERR_TRANSPORT) {
            logf_("transport write failed while handling hid report");
        }
    }

    return true;
}

static void s61_options_flush_if_dirty(s61_runtime_t *runtime)
{
    s61_assert(runtime != NULL);

    if (!runtime->options_path_valid) {
        return;
    }
    if (!app_options_is_dirty(&runtime->daemon.controller.options)) {
        return;
    }

    s61_assert(runtime->options_path[0] != '\0');
    app_options_status_t save_status = app_options_save_file(
        &runtime->daemon.controller.options,
        runtime->options_path);
    if (save_status == APP_OPTIONS_OK) {
        runtime->daemon.controller.options.is_dirty = false;
    } else {
        logf_("options save failed (%d)", (int)save_status);
    }
}

static void s61_event_loop_tick(s61_runtime_t *runtime)
{
    s61_assert(runtime != NULL);

    if (runtime->usb_fd < 0) {
        int64_t now_ms = s61_monotonic_ms();
        if (now_ms >= runtime->usb_next_probe_ms) {
            s61_usb_try_connect(runtime);
            runtime->usb_next_probe_ms = now_ms + S61_USB_RETRY_INTERVAL_MS;
        }
    }

    struct pollfd poll_fds[2];
    nfds_t poll_fd_count = 0u;
    int usb_poll_index = -1;

    if (runtime->usb_fd >= 0) {
        usb_poll_index = (int)poll_fd_count;
        poll_fds[poll_fd_count].fd = runtime->usb_fd;
        poll_fds[poll_fd_count].events = KEYBOARD_READY;
        poll_fds[poll_fd_count].revents = 0;
        poll_fd_count++;
    }

    int transport_fd = transport_poll_fd(&runtime->transport);
    if (transport_fd >= 0) {
        poll_fds[poll_fd_count].fd = transport_fd;
        poll_fds[poll_fd_count].events = POLLIN;
        poll_fds[poll_fd_count].revents = 0;
        poll_fd_count++;
    }

    s61_assert(poll_fd_count <= 2u);
    int ready_count = poll(poll_fds, poll_fd_count, S61_POLL_TIMEOUT_MS);
    if (ready_count < 0) {
        if (errno != EINTR) {
            logf_("poll failed: %s", strerror(errno));
        }
        return;
    }

    if (usb_poll_index >= 0) {
        short usb_revents = poll_fds[usb_poll_index].revents;
        if ((usb_revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            logf_("keyboard gone");
            s61_usb_disconnect(runtime, false);
        } else if ((usb_revents & KEYBOARD_READY) != 0) {
            if (!s61_usb_drain_reports(runtime)) {
                s61_usb_disconnect(runtime, false);
            }
        }
    }

    app_daemon_status_t step_status = app_daemon_step(&runtime->daemon);
    if (step_status == APP_DAEMON_ERR_IO) {
        logf_("hid output flush failed");
    } else if (step_status == APP_DAEMON_ERR_TRANSPORT) {
        logf_("transport step error");
    }

    s61_options_flush_if_dirty(runtime);
}

static bool s61_runtime_init(s61_runtime_t *runtime)
{
    s61_assert(runtime != NULL);

    (void)memset(runtime, 0, sizeof(*runtime));
    runtime->usb_fd = -1;

    transport_alsa_bind(&runtime->transport_alsa, &runtime->transport);
    transport_alsa_config_t alsa_config = {
        .port_name = S61_PORT_NAME,
        .device_name = "default"
    };
    transport_status_t alsa_status = transport_init(&runtime->transport, &alsa_config);
    if (alsa_status != TRANSPORT_STATUS_OK) {
        logf_("could not open ALSA transport \"%s\" (%d)", S61_PORT_NAME, (int)alsa_status);
        return false;
    }

    uint8_t initial_key_count =
        (keyboard_model != NULL && keyboard_model->keys == APP_KEY_COUNT_S49)
            ? APP_KEY_COUNT_S49
            : APP_KEY_COUNT_S61;
    app_daemon_config_t daemon_config = {
        .transport = &runtime->transport,
        .slot_sink = s61_slot_sink_adapter,
        .slot_sink_ctx = runtime,
        .hid_send = s61_hid_send_adapter,
        .hid_send_ctx = runtime,
        .key_count = initial_key_count,
        .base_midi_note = S61_BASE_MIDI_NOTE_DEFAULT
    };
    app_daemon_init(&runtime->daemon, &daemon_config);

    s61_resolve_sidecar_paths(runtime);

    if (!display_start()) {
        logf_("the screens stay off: display_start failed");
    } else if (!levels_start()) {
        logf_("no meters: levels_start failed");
    }
    if (!effects_start()) {
        logf_("no Effects page: %s", strerror(errno));
    }

    logf_("sequencer port \"%s\" open", S61_PORT_NAME);
    s61_assert(runtime->usb_fd == -1);
    return true;
}

int main(int argc, char **argv)
{
    s61_assert(argc >= 0);
    s61_assert(argv != NULL || argc == 0);

    bool detached = (argc > 1 && argv != NULL && argv[1] != NULL &&
        strcmp(argv[1], "--detach") == 0);
    if (detached) {
        s61_detach_process();
        if (s61_acquire_lockfile() < 0) {
            logf_("already running");
            return S61_EXIT_OK;
        }
        if (ftruncate(STDERR_FILENO, 0) != 0) {
            /* Keep existing log content if truncation fails. */
        }
        s61_supervisor_run();
    } else {
        if (s61_acquire_lockfile() < 0) {
            logf_("already running");
            return S61_EXIT_OK;
        }
    }

    s61_install_signal_handlers();
    logf_("s61helper %s", VERSION);

    if (!s61_runtime_init(&g_runtime)) {
        return S61_EXIT_ERROR;
    }

    /* Main daemon event loop; exits cleanly when g_stop_requested is set. */
    while (g_stop_requested == 0) {
        s61_event_loop_tick(&g_runtime);
    }

    s61_options_flush_if_dirty(&g_runtime);
    s61_usb_disconnect(&g_runtime, true);
    transport_close(&g_runtime.transport);
    logf_("stopped");
    return S61_EXIT_OK;
}
