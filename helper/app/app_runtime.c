#include "app/app_runtime.h"

#include <string.h>

#include "app/app_lights.h"
#include "s61_assert.h"

static const uint8_t app_runtime_takeover_report[APP_RUNTIME_MODE_REPORT_BYTES] = {
    APP_RUNTIME_MODE_REPORT_ID, 0x00u, 0x10u
};
static const uint8_t app_runtime_giveback_report[APP_RUNTIME_MODE_REPORT_BYTES] = {
    APP_RUNTIME_MODE_REPORT_ID, 0x93u, 0x00u
};

static void app_runtime_log(const app_runtime_t *rt, const char *event_name)
{
    s61_assert(rt != NULL);
    s61_assert(event_name != NULL);
    if (rt->ops != NULL && rt->ops->log_event != NULL) {
        rt->ops->log_event(rt->ops_ctx, event_name);
    }
}

void app_backoff_init(app_backoff_t *backoff, int64_t min_delay_ms, int64_t max_delay_ms)
{
    s61_assert(backoff != NULL);
    s61_assert(min_delay_ms > 0);
    s61_assert(max_delay_ms >= min_delay_ms);

    (void)memset(backoff, 0, sizeof(*backoff));
    backoff->min_delay_ms = min_delay_ms;
    backoff->max_delay_ms = max_delay_ms;
    backoff->current_delay_ms = min_delay_ms;
    s61_assert(backoff->failure_count == 0u);
}

bool app_backoff_ready(const app_backoff_t *backoff, int64_t now_ms)
{
    s61_assert(backoff != NULL);
    s61_assert(backoff->min_delay_ms > 0);
    return now_ms >= backoff->next_allowed_ms;
}

void app_backoff_record_failure(app_backoff_t *backoff, int64_t now_ms)
{
    s61_assert(backoff != NULL);
    s61_assert(backoff->current_delay_ms >= backoff->min_delay_ms);
    s61_assert(backoff->current_delay_ms <= backoff->max_delay_ms);

    backoff->failure_count += 1u;
    backoff->next_allowed_ms = now_ms + backoff->current_delay_ms;
    if (backoff->current_delay_ms <= backoff->max_delay_ms / 2) {
        backoff->current_delay_ms *= 2;
    } else {
        backoff->current_delay_ms = backoff->max_delay_ms;
    }
    s61_assert(backoff->current_delay_ms <= backoff->max_delay_ms);
}

void app_backoff_reset(app_backoff_t *backoff)
{
    s61_assert(backoff != NULL);
    s61_assert(backoff->min_delay_ms > 0);
    backoff->next_allowed_ms = 0;
    backoff->current_delay_ms = backoff->min_delay_ms;
    backoff->failure_count = 0u;
}

void app_supervisor_init(
    app_supervisor_t *sup,
    uint32_t rapid_fail_max,
    int64_t fast_fail_window_s,
    uint32_t restart_delay_s)
{
    s61_assert(sup != NULL);
    s61_assert(rapid_fail_max > 0u);
    s61_assert(fast_fail_window_s > 0);
    s61_assert(restart_delay_s > 0u);

    sup->rapid_fail_count = 0u;
    sup->rapid_fail_max = rapid_fail_max;
    sup->fast_fail_window_s = fast_fail_window_s;
    sup->restart_delay_s = restart_delay_s;
}

app_supervisor_action_t app_supervisor_decide(
    app_supervisor_t *sup,
    int child_exit_code,
    bool child_signaled,
    bool stop_requested,
    int64_t elapsed_s,
    uint32_t *delay_s_out)
{
    s61_assert(sup != NULL);
    s61_assert(delay_s_out != NULL);
    s61_assert(sup->rapid_fail_max > 0u);

    *delay_s_out = 0u;
    if (stop_requested) {
        return APP_SUPERVISOR_STOP_OK;
    }
    if (!child_signaled && child_exit_code == APP_RUNTIME_EXIT_OK) {
        return APP_SUPERVISOR_STOP_OK;
    }
    bool retryable = child_signaled ||
        child_exit_code == APP_RUNTIME_EXIT_FAULT ||
        child_exit_code == APP_RUNTIME_EXIT_RETRY;
    if (!retryable) {
        return APP_SUPERVISOR_STOP_ERROR;
    }

    sup->rapid_fail_count = (elapsed_s < sup->fast_fail_window_s)
        ? (sup->rapid_fail_count + 1u)
        : 1u;
    if (sup->rapid_fail_count > sup->rapid_fail_max) {
        return APP_SUPERVISOR_STOP_ERROR;
    }

    *delay_s_out = sup->restart_delay_s;
    return APP_SUPERVISOR_RESTART;
}

void app_runtime_init(
    app_runtime_t *rt,
    app_daemon_t *daemon,
    const app_runtime_ops_t *ops,
    void *ops_ctx)
{
    s61_assert(rt != NULL);
    s61_assert(daemon != NULL);
    s61_assert(ops != NULL);

    (void)memset(rt, 0, sizeof(*rt));
    rt->daemon = daemon;
    rt->ops = ops;
    rt->ops_ctx = ops_ctx;
    rt->usb_fd = -1;
    app_backoff_init(
        &rt->transport_backoff, APP_RUNTIME_BACKOFF_MIN_MS, APP_RUNTIME_BACKOFF_MAX_MS);
    app_backoff_init(
        &rt->options_backoff, APP_RUNTIME_BACKOFF_MIN_MS, APP_RUNTIME_BACKOFF_MAX_MS);

    s61_assert(rt->usb_fd < 0);
    s61_assert(!rt->usb_taken_over);
}

void app_runtime_usb_disconnect(app_runtime_t *rt, bool send_giveback)
{
    s61_assert(rt != NULL);

    if (rt->usb_fd < 0) {
        s61_assert(!rt->usb_taken_over);
        return;
    }

    if (rt->usb_taken_over) {
        if (rt->ops->display_disconnect != NULL) {
            rt->ops->display_disconnect(rt->ops_ctx);
        }
        if (send_giveback && rt->ops->usb_write != NULL) {
            static const uint8_t dark_buttons[APP_LIGHTS_BUTTON_REPORT_BYTES] = {
                APP_LIGHTS_BUTTON_REPORT_ID
            };
            static const uint8_t dark_keys[APP_LIGHTS_KEY_REPORT_BYTES] = {
                APP_LIGHTS_KEY_REPORT_ID
            };
            (void)rt->ops->usb_write(rt->ops_ctx, rt->usb_fd, dark_buttons, sizeof(dark_buttons));
            (void)rt->ops->usb_write(rt->ops_ctx, rt->usb_fd, dark_keys, sizeof(dark_keys));
            if (rt->ops->usb_write(
                    rt->ops_ctx, rt->usb_fd, app_runtime_giveback_report,
                    sizeof(app_runtime_giveback_report)) ==
                (int64_t)sizeof(app_runtime_giveback_report)) {
                app_runtime_log(rt, "controls given back");
            }
        }
        rt->usb_taken_over = false;
    }

    if (rt->ops->usb_close != NULL) {
        rt->ops->usb_close(rt->ops_ctx, rt->usb_fd);
    }
    rt->usb_fd = -1;
    rt->usb_disconnect_count += 1u;
    s61_assert(rt->usb_fd < 0);
    s61_assert(!rt->usb_taken_over);
}

void app_runtime_usb_try_connect(app_runtime_t *rt)
{
    s61_assert(rt != NULL);
    s61_assert(rt->usb_fd < 0);

    if (rt->ops->usb_open == NULL) {
        return;
    }

    char usb_path[APP_RUNTIME_USB_PATH_BYTES_MAX];
    uint8_t key_count = APP_KEY_COUNT_S61;
    int usb_fd = rt->ops->usb_open(rt->ops_ctx, usb_path, sizeof(usb_path), &key_count);
    if (usb_fd < 0) {
        return;
    }

    rt->usb_fd = usb_fd;
    rt->daemon->controller.lights.key_count =
        (key_count == APP_KEY_COUNT_S49) ? APP_KEY_COUNT_S49 : APP_KEY_COUNT_S61;

    if (rt->ops->usb_write == NULL ||
        rt->ops->usb_write(
            rt->ops_ctx, usb_fd, app_runtime_takeover_report,
            sizeof(app_runtime_takeover_report)) != (int64_t)sizeof(app_runtime_takeover_report)) {
        app_runtime_log(rt, "take over write failed");
        app_runtime_usb_disconnect(rt, false);
        return;
    }

    rt->usb_taken_over = true;
    rt->usb_connect_count += 1u;
    app_runtime_log(rt, "controls taken over");

    if (rt->ops->display_connect != NULL) {
        rt->ops->display_connect(rt->ops_ctx);
    }
    (void)app_daemon_on_usb_reconnect(rt->daemon);
}

bool app_runtime_usb_drain_reports(app_runtime_t *rt)
{
    s61_assert(rt != NULL);
    s61_assert(rt->usb_fd >= 0);

    if (rt->ops->usb_read == NULL) {
        return true;
    }

    for (uint32_t read_index = 0u; read_index < APP_RUNTIME_HID_READ_BUDGET_MAX; read_index++) {
        uint8_t report[APP_RUNTIME_HID_READ_BYTES_MAX];
        bool would_block = false;
        int64_t bytes_read = rt->ops->usb_read(
            rt->ops_ctx, rt->usb_fd, report, sizeof(report), &would_block);
        if (bytes_read < 0) {
            return would_block;
        }
        if (bytes_read == 0) {
            break;
        }
        s61_assert((size_t)bytes_read <= sizeof(report));
        (void)app_daemon_on_hid_report(rt->daemon, report, (uint16_t)bytes_read);
    }
    return true;
}

void app_runtime_options_flush(app_runtime_t *rt, int64_t now_ms)
{
    s61_assert(rt != NULL);
    if (rt->ops->options_save == NULL) {
        return;
    }
    if (!app_options_is_dirty(&rt->daemon->controller.options)) {
        return;
    }
    if (!app_backoff_ready(&rt->options_backoff, now_ms)) {
        return;
    }

    if (rt->ops->options_save(rt->ops_ctx, &rt->daemon->controller.options)) {
        rt->daemon->controller.options.is_dirty = false;
        rt->options_save_count += 1u;
        app_backoff_reset(&rt->options_backoff);
    } else {
        app_runtime_log(rt, "options save failed");
        app_backoff_record_failure(&rt->options_backoff, now_ms);
    }
}

void app_runtime_tick(
    app_runtime_t *rt,
    int64_t now_ms,
    bool usb_readable,
    bool usb_hung_up)
{
    s61_assert(rt != NULL);
    s61_assert(rt->daemon != NULL);

    if (rt->usb_fd < 0 && now_ms >= rt->usb_next_probe_ms) {
        app_runtime_usb_try_connect(rt);
        rt->usb_next_probe_ms = now_ms + APP_RUNTIME_USB_PROBE_MS;
    }

    if (rt->usb_fd >= 0) {
        if (usb_hung_up) {
            app_runtime_log(rt, "keyboard gone");
            app_runtime_usb_disconnect(rt, false);
        } else if (usb_readable && !app_runtime_usb_drain_reports(rt)) {
            app_runtime_log(rt, "usb read ended");
            app_runtime_usb_disconnect(rt, false);
        }
    }

    app_daemon_status_t step_status = app_daemon_step(rt->daemon);
    if (step_status == APP_DAEMON_ERR_TRANSPORT) {
        if (app_backoff_ready(&rt->transport_backoff, now_ms)) {
            app_runtime_log(rt, "transport step error");
            if (rt->ops->transport_reopen != NULL && rt->ops->transport_reopen(rt->ops_ctx)) {
                rt->transport_reopen_count += 1u;
                app_backoff_reset(&rt->transport_backoff);
            } else {
                app_backoff_record_failure(&rt->transport_backoff, now_ms);
            }
        }
    } else {
        app_backoff_reset(&rt->transport_backoff);
    }

    app_runtime_options_flush(rt, now_ms);
}
