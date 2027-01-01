#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_daemon.h"
#include "app/app_runtime.h"
#include "s61_assert.h"
#include "transport.h"

typedef struct {
    bool open_succeeds;
    bool write_succeeds;
    bool read_returns_error;
    bool options_save_succeeds;
    bool transport_reopen_succeeds;
    uint8_t open_key_count;
    int next_fd;
    uint32_t close_count;
    uint32_t write_count;
    uint32_t display_connect_count;
    uint32_t display_disconnect_count;
    uint32_t options_save_attempts;
    uint32_t transport_reopen_attempts;
    uint32_t log_count;
    transport_t *transport_to_reopen;
    uint8_t pending_report[32];
    uint16_t pending_report_len;
} fake_env_t;

static int fake_usb_open(void *ctx, char *path_out, size_t path_cap, uint8_t *key_count_out)
{
    fake_env_t *env = (fake_env_t *)ctx;
    s61_assert(env != NULL);
    if (!env->open_succeeds) {
        return -1;
    }
    (void)snprintf(path_out, path_cap, "/dev/bus/usb/001/002");
    *key_count_out = env->open_key_count;
    return env->next_fd++;
}

static void fake_usb_close(void *ctx, int usb_fd)
{
    fake_env_t *env = (fake_env_t *)ctx;
    s61_assert(env != NULL);
    s61_assert(usb_fd >= 0);
    env->close_count += 1u;
}

static int64_t fake_usb_write(void *ctx, int usb_fd, const uint8_t *bytes, size_t len)
{
    fake_env_t *env = (fake_env_t *)ctx;
    s61_assert(env != NULL);
    s61_assert(usb_fd >= 0);
    s61_assert(bytes != NULL);
    env->write_count += 1u;
    return env->write_succeeds ? (int64_t)len : -1;
}

static int64_t fake_usb_read(
    void *ctx,
    int usb_fd,
    uint8_t *bytes,
    size_t cap,
    bool *would_block_out)
{
    fake_env_t *env = (fake_env_t *)ctx;
    s61_assert(env != NULL);
    s61_assert(usb_fd >= 0);
    *would_block_out = false;
    if (env->read_returns_error) {
        return -1;
    }
    if (env->pending_report_len == 0u) {
        *would_block_out = true;
        return -1;
    }
    s61_assert(env->pending_report_len <= cap);
    (void)memcpy(bytes, env->pending_report, env->pending_report_len);
    int64_t n = (int64_t)env->pending_report_len;
    env->pending_report_len = 0u;
    return n;
}

static void fake_display_connect(void *ctx)
{
    ((fake_env_t *)ctx)->display_connect_count += 1u;
}

static void fake_display_disconnect(void *ctx)
{
    ((fake_env_t *)ctx)->display_disconnect_count += 1u;
}

static bool fake_options_save(void *ctx, const app_options_t *options)
{
    fake_env_t *env = (fake_env_t *)ctx;
    s61_assert(env != NULL);
    s61_assert(options != NULL);
    env->options_save_attempts += 1u;
    return env->options_save_succeeds;
}

static bool fake_transport_reopen(void *ctx)
{
    fake_env_t *env = (fake_env_t *)ctx;
    s61_assert(env != NULL);
    env->transport_reopen_attempts += 1u;
    if (!env->transport_reopen_succeeds) {
        return false;
    }
    return transport_init(env->transport_to_reopen, NULL) == TRANSPORT_STATUS_OK;
}

static void fake_log_event(void *ctx, const char *event_name)
{
    s61_assert(event_name != NULL);
    ((fake_env_t *)ctx)->log_count += 1u;
}

static const app_runtime_ops_t g_fake_ops = {
    .usb_open = fake_usb_open,
    .usb_close = fake_usb_close,
    .usb_write = fake_usb_write,
    .usb_read = fake_usb_read,
    .display_connect = fake_display_connect,
    .display_disconnect = fake_display_disconnect,
    .options_save = fake_options_save,
    .transport_reopen = fake_transport_reopen,
    .log_event = fake_log_event
};

static void test_backoff_policy(void)
{
    app_backoff_t b;
    app_backoff_init(&b, 1000, 5000);
    s61_assert(app_backoff_ready(&b, 0));

    app_backoff_record_failure(&b, 100);
    s61_assert(!app_backoff_ready(&b, 1099));
    s61_assert(app_backoff_ready(&b, 1100));
    s61_assert(b.current_delay_ms == 2000);

    app_backoff_record_failure(&b, 1100);
    s61_assert(b.next_allowed_ms == 3100);
    s61_assert(b.current_delay_ms == 4000);

    app_backoff_record_failure(&b, 3100);
    s61_assert(b.current_delay_ms == 5000);

    app_backoff_reset(&b);
    s61_assert(b.failure_count == 0u);
    s61_assert(b.current_delay_ms == 1000);
    s61_assert(app_backoff_ready(&b, 0));
}

static void test_supervisor_policy(void)
{
    app_supervisor_t sup;
    app_supervisor_init(&sup, 3u, 60, 2u);

    uint32_t delay = 0u;
    s61_assert(
        app_supervisor_decide(&sup, APP_RUNTIME_EXIT_OK, false, false, 5, &delay) ==
        APP_SUPERVISOR_STOP_OK);
    s61_assert(
        app_supervisor_decide(&sup, APP_RUNTIME_EXIT_FAULT, false, true, 5, &delay) ==
        APP_SUPERVISOR_STOP_OK);
    s61_assert(
        app_supervisor_decide(&sup, APP_RUNTIME_EXIT_ERROR, false, false, 5, &delay) ==
        APP_SUPERVISOR_STOP_ERROR);

    /* Retryable init error (e.g. ALSA not ready at boot) restarts up to cap. */
    for (uint32_t attempt = 0u; attempt < 3u; attempt++) {
        s61_assert(
            app_supervisor_decide(&sup, APP_RUNTIME_EXIT_RETRY, false, false, 1, &delay) ==
            APP_SUPERVISOR_RESTART);
        s61_assert(delay == 2u);
    }
    s61_assert(
        app_supervisor_decide(&sup, APP_RUNTIME_EXIT_RETRY, false, false, 1, &delay) ==
        APP_SUPERVISOR_STOP_ERROR);

    /* Long-lived run resets the rapid-fail counter. */
    s61_assert(
        app_supervisor_decide(&sup, 0, true, false, 120, &delay) == APP_SUPERVISOR_RESTART);
    s61_assert(sup.rapid_fail_count == 1u);
}

static void test_runtime_usb_and_backoff(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    transport_mem_pair_init(&pair, &mpc_side, &daemon_side);

    app_daemon_t daemon;
    app_daemon_config_t cfg = {
        .transport = &daemon_side,
        .slot_sink = NULL,
        .slot_sink_ctx = NULL,
        .hid_send = NULL,
        .hid_send_ctx = NULL,
        .key_count = APP_KEY_COUNT_S61,
        .base_midi_note = 36u
    };
    app_daemon_init(&daemon, &cfg);

    fake_env_t env;
    (void)memset(&env, 0, sizeof(env));
    env.open_succeeds = true;
    env.write_succeeds = true;
    env.open_key_count = APP_KEY_COUNT_S49;
    env.next_fd = 10;
    env.transport_to_reopen = &daemon_side;

    app_runtime_t rt;
    app_runtime_init(&rt, &daemon, &g_fake_ops, &env);

    /* First tick connects USB, detects S49, sends takeover, connects display. */
    app_runtime_tick(&rt, 1000, false, false);
    s61_assert(rt.usb_fd == 10);
    s61_assert(rt.usb_taken_over);
    s61_assert(rt.usb_connect_count == 1u);
    s61_assert(daemon.controller.lights.key_count == APP_KEY_COUNT_S49);
    s61_assert(env.display_connect_count == 1u);

    /* Options save failure backs off instead of spamming every 50 ms tick. */
    s61_assert(
        app_options_set(&daemon.controller.options, APP_OPTION_FIRST_PAGE, 2u) == APP_OPTIONS_OK);
    env.options_save_succeeds = false;
    app_runtime_tick(&rt, 1050, false, false);
    app_runtime_tick(&rt, 1100, false, false);
    app_runtime_tick(&rt, 1150, false, false);
    s61_assert(env.options_save_attempts == 1u);

    env.options_save_succeeds = true;
    app_runtime_tick(&rt, 2050, false, false);
    s61_assert(env.options_save_attempts == 2u);
    s61_assert(!app_options_is_dirty(&daemon.controller.options));

    /* Transport disconnect triggers rate-limited reopen and recovers. */
    transport_close(&mpc_side);
    env.transport_reopen_succeeds = false;
    app_runtime_tick(&rt, 3000, false, false);
    app_runtime_tick(&rt, 3050, false, false);
    s61_assert(env.transport_reopen_attempts == 1u);

    env.transport_reopen_succeeds = true;
    app_runtime_tick(&rt, 4000, false, false);
    s61_assert(env.transport_reopen_attempts == 2u);
    s61_assert(rt.transport_reopen_count == 1u);

    /* Clean disconnect sends giveback and closes fd. */
    app_runtime_usb_disconnect(&rt, true);
    s61_assert(rt.usb_fd < 0);
    s61_assert(!rt.usb_taken_over);
    s61_assert(env.close_count == 1u);
    s61_assert(env.display_disconnect_count == 1u);
}

int main(void)
{
    test_backoff_policy();
    test_supervisor_policy();
    test_runtime_usb_and_backoff();
    (void)printf("PASS  test_app_runtime (all 3 suites)\n");
    return 0;
}
