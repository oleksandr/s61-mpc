#ifndef S61_APP_RUNTIME_H
#define S61_APP_RUNTIME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/app_daemon.h"
#include "app/app_options.h"

enum {
    APP_RUNTIME_EXIT_OK = 0,
    APP_RUNTIME_EXIT_ERROR = 1,
    APP_RUNTIME_EXIT_FAULT = 3,
    APP_RUNTIME_EXIT_RETRY = 4,

    APP_RUNTIME_USB_PROBE_MS = 1000,
    APP_RUNTIME_BACKOFF_MIN_MS = 1000,
    APP_RUNTIME_BACKOFF_MAX_MS = 30000,
    APP_RUNTIME_HID_READ_BYTES_MAX = 64u,
    APP_RUNTIME_HID_READ_BUDGET_MAX = 16u,
    APP_RUNTIME_USB_PATH_BYTES_MAX = 64u,
    APP_RUNTIME_MODE_REPORT_ID = 0xA0u,
    APP_RUNTIME_MODE_REPORT_BYTES = 3u
};

typedef struct {
    int64_t next_allowed_ms;
    int64_t current_delay_ms;
    int64_t min_delay_ms;
    int64_t max_delay_ms;
    uint32_t failure_count;
} app_backoff_t;

typedef enum {
    APP_SUPERVISOR_STOP_OK = 0,
    APP_SUPERVISOR_STOP_ERROR = 1,
    APP_SUPERVISOR_RESTART = 2
} app_supervisor_action_t;

typedef struct {
    uint32_t rapid_fail_count;
    uint32_t rapid_fail_max;
    int64_t fast_fail_window_s;
    uint32_t restart_delay_s;
} app_supervisor_t;

typedef struct {
    int (*usb_open)(void *ctx, char *path_out, size_t path_cap, uint8_t *key_count_out);
    void (*usb_close)(void *ctx, int usb_fd);
    int64_t (*usb_write)(void *ctx, int usb_fd, const uint8_t *bytes, size_t len);
    int64_t (*usb_read)(void *ctx, int usb_fd, uint8_t *bytes, size_t cap, bool *would_block_out);
    void (*display_connect)(void *ctx);
    void (*display_disconnect)(void *ctx);
    bool (*options_save)(void *ctx, const app_options_t *options);
    bool (*transport_reopen)(void *ctx);
    void (*log_event)(void *ctx, const char *event_name);
} app_runtime_ops_t;

typedef struct {
    app_daemon_t *daemon;
    const app_runtime_ops_t *ops;
    void *ops_ctx;
    int usb_fd;
    bool usb_taken_over;
    int64_t usb_next_probe_ms;
    app_backoff_t transport_backoff;
    app_backoff_t options_backoff;
    uint32_t usb_connect_count;
    uint32_t usb_disconnect_count;
    uint32_t transport_reopen_count;
    uint32_t options_save_count;
} app_runtime_t;

void app_backoff_init(app_backoff_t *backoff, int64_t min_delay_ms, int64_t max_delay_ms);
bool app_backoff_ready(const app_backoff_t *backoff, int64_t now_ms);
void app_backoff_record_failure(app_backoff_t *backoff, int64_t now_ms);
void app_backoff_reset(app_backoff_t *backoff);

void app_supervisor_init(
    app_supervisor_t *sup,
    uint32_t rapid_fail_max,
    int64_t fast_fail_window_s,
    uint32_t restart_delay_s);

app_supervisor_action_t app_supervisor_decide(
    app_supervisor_t *sup,
    int child_exit_code,
    bool child_signaled,
    bool stop_requested,
    int64_t elapsed_s,
    uint32_t *delay_s_out);

void app_runtime_init(
    app_runtime_t *rt,
    app_daemon_t *daemon,
    const app_runtime_ops_t *ops,
    void *ops_ctx);

void app_runtime_usb_disconnect(app_runtime_t *rt, bool send_giveback);
void app_runtime_usb_try_connect(app_runtime_t *rt);
bool app_runtime_usb_drain_reports(app_runtime_t *rt);
void app_runtime_options_flush(app_runtime_t *rt, int64_t now_ms);

void app_runtime_tick(
    app_runtime_t *rt,
    int64_t now_ms,
    bool usb_readable,
    bool usb_hung_up);

#endif /* S61_APP_RUNTIME_H */
