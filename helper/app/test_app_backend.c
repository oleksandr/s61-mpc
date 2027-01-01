#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_backend.h"
#include "effects.h"
#include "instruments.h"
#include "s61_assert.h"

enum {
    FAKE_CMD_CAP = 128u,
    FAKE_ANSWER_CAP = 128u
};

typedef struct {
    uint8_t bytes[APP_BACKEND_CMD_BYTES_MAX];
    uint16_t len;
} recorded_cmd_t;

typedef struct {
    recorded_cmd_t cmds[FAKE_CMD_CAP];
    uint32_t cmd_count;
    int answers[FAKE_ANSWER_CAP];
    uint32_t answer_head;
    uint32_t answer_tail;
    uint32_t log_count;
} fake_backend_env_t;

static void fake_send_effects_cmd(void *ctx, const uint8_t *bytes, uint16_t len)
{
    fake_backend_env_t *env = (fake_backend_env_t *)ctx;
    s61_assert(env != NULL);
    s61_assert(bytes != NULL);
    s61_assert(len >= 1u && len <= APP_BACKEND_CMD_BYTES_MAX);
    s61_assert(env->cmd_count < FAKE_CMD_CAP);

    recorded_cmd_t *slot = &env->cmds[env->cmd_count++];
    (void)memset(slot, 0, sizeof(*slot));
    (void)memcpy(slot->bytes, bytes, len);
    slot->len = len;
}

static int fake_poll_answer(void *ctx)
{
    fake_backend_env_t *env = (fake_backend_env_t *)ctx;
    s61_assert(env != NULL);
    if (env->answer_head >= env->answer_tail) {
        return 0;
    }
    return env->answers[env->answer_head++];
}

static void fake_log_event(void *ctx, const char *msg)
{
    fake_backend_env_t *env = (fake_backend_env_t *)ctx;
    s61_assert(env != NULL);
    s61_assert(msg != NULL);
    env->log_count += 1u;
}

static void fake_push_answer(fake_backend_env_t *env, int answer)
{
    s61_assert(env != NULL);
    s61_assert(env->answer_tail < FAKE_ANSWER_CAP);
    env->answers[env->answer_tail++] = answer;
}

static const app_backend_ops_t g_fake_ops = {
    .send_effects_cmd = fake_send_effects_cmd,
    .poll_answer = fake_poll_answer,
    .log_event = fake_log_event
};

static void test_init_and_idempotent_projects(void)
{
    fake_backend_env_t env;
    (void)memset(&env, 0, sizeof(env));
    app_backend_t be;
    app_backend_init(&be, &g_fake_ops, &env);

    s61_assert(!be.projects_requested);
    s61_assert(!be.projects_ready);
    s61_assert(!be.active_list_open);
    s61_assert(be.last_answer == 0);
    s61_assert(be.answers_drained_count == 0u);

    s61_assert(app_backend_request_projects(&be));
    s61_assert(be.projects_requested);
    s61_assert(!be.projects_ready);
    s61_assert(env.cmd_count == 1u);
    s61_assert(env.cmds[0].len == 1u);
    s61_assert(env.cmds[0].bytes[0] == (uint8_t)'J');

    s61_assert(!app_backend_request_projects(&be));
    s61_assert(env.cmd_count == 1u);

    fake_push_answer(&env, PROJECTS_THERE);
    uint32_t drained = app_backend_drain_answers(&be, 8u);
    s61_assert(drained == 1u);
    s61_assert(be.projects_ready);
    s61_assert(be.last_answer == PROJECTS_THERE);
    s61_assert(be.answers_drained_count == 1u);
    s61_assert(be.pending_commands_count == 0u);

    app_backend_reset_projects_session(&be);
    s61_assert(!be.projects_requested);
    s61_assert(!be.projects_ready);
    s61_assert(app_backend_request_projects(&be));
    s61_assert(env.cmd_count == 2u);
}

static void test_effects_slot_and_instruments_bounds(void)
{
    fake_backend_env_t env;
    (void)memset(&env, 0, sizeof(env));
    app_backend_t be;
    app_backend_init(&be, &g_fake_ops, &env);

    s61_assert(app_backend_request_effects_slot(&be, 0u));
    s61_assert(be.active_list_open);
    s61_assert(env.cmds[0].len == 2u);
    s61_assert(env.cmds[0].bytes[0] == (uint8_t)'O');
    s61_assert(env.cmds[0].bytes[1] == 64u);

    s61_assert(app_backend_request_effects_slot(&be, 3u));
    s61_assert(env.cmds[1].bytes[0] == (uint8_t)'O');
    s61_assert(env.cmds[1].bytes[1] == 67u);

    s61_assert(!app_backend_request_effects_slot(&be, 4u));
    s61_assert(be.commands_dropped_count == 1u);

    s61_assert(app_backend_request_instruments(&be, 0u));
    s61_assert(env.cmds[2].len == 2u);
    s61_assert(env.cmds[2].bytes[0] == (uint8_t)'I');
    s61_assert(env.cmds[2].bytes[1] == 64u);

    s61_assert(app_backend_request_instruments(&be, 3u));
    s61_assert(env.cmds[3].bytes[0] == (uint8_t)'I');
    s61_assert(env.cmds[3].bytes[1] == 67u);

    s61_assert(!app_backend_request_instruments(&be, 4u));
    s61_assert(be.commands_dropped_count == 2u);
    s61_assert(be.commands_sent_count == 4u);
}

static void test_nav_encoding_and_validation(void)
{
    fake_backend_env_t env;
    (void)memset(&env, 0, sizeof(env));
    app_backend_t be;
    app_backend_init(&be, &g_fake_ops, &env);

    s61_assert(app_backend_request_effects_slot(&be, 1u));
    s61_assert(be.active_list_open);

    s61_assert(app_backend_nav(&be, (uint8_t)'T', -32));
    s61_assert(env.cmds[1].len == 2u);
    s61_assert(env.cmds[1].bytes[0] == (uint8_t)'T');
    s61_assert(env.cmds[1].bytes[1] == 32u);

    s61_assert(app_backend_nav(&be, (uint8_t)'F', 63));
    s61_assert(env.cmds[2].bytes[0] == (uint8_t)'F');
    s61_assert(env.cmds[2].bytes[1] == 127u);

    s61_assert(app_backend_nav(&be, (uint8_t)'R', 0));
    s61_assert(app_backend_nav(&be, (uint8_t)'L', 0));
    s61_assert(app_backend_nav(&be, (uint8_t)'P', 1));
    s61_assert(env.cmds[5].bytes[0] == (uint8_t)'P');
    s61_assert(env.cmds[5].bytes[1] == 65u);

    s61_assert(app_backend_nav(&be, (uint8_t)'C', 0));
    s61_assert(!be.active_list_open);
    s61_assert(env.cmds[6].bytes[0] == (uint8_t)'C');
    s61_assert(env.cmds[6].bytes[1] == 64u);

    s61_assert(!app_backend_nav(&be, (uint8_t)'Z', 0));
    s61_assert(!app_backend_nav(&be, (uint8_t)'T', -33));
    s61_assert(!app_backend_nav(&be, (uint8_t)'T', 64));
    s61_assert(be.commands_dropped_count == 3u);
}

static void test_bounded_drain_and_pending_cap(void)
{
    fake_backend_env_t env;
    (void)memset(&env, 0, sizeof(env));
    app_backend_t be;
    app_backend_init(&be, &g_fake_ops, &env);

    for (uint32_t i = 0u; i < APP_BACKEND_PENDING_MAX; i++) {
        s61_assert(app_backend_nav(&be, (uint8_t)'T', 1));
    }
    s61_assert(be.pending_commands_count == APP_BACKEND_PENDING_MAX);
    s61_assert(!app_backend_nav(&be, (uint8_t)'T', 1));
    s61_assert(be.commands_dropped_count == 1u);

    for (uint32_t i = 0u; i < 10u; i++) {
        fake_push_answer(&env, EFFECTS_SHOWN);
    }
    fake_push_answer(&env, EFFECTS_CLOSED);
    fake_push_answer(&env, PROJECTS_FAILED);

    s61_assert(app_backend_drain_answers(&be, 0u) == 0u);
    uint32_t first_batch = app_backend_drain_answers(&be, 4u);
    s61_assert(first_batch == 4u);
    s61_assert(be.answers_drained_count == 4u);
    s61_assert(be.pending_commands_count == APP_BACKEND_PENDING_MAX - 4u);

    s61_assert(app_backend_nav(&be, (uint8_t)'T', -1));

    uint32_t second_batch = app_backend_drain_answers(&be, 100u);
    s61_assert(second_batch == 8u);
    s61_assert(be.answers_drained_count == 12u);
    s61_assert(be.last_answer == PROJECTS_FAILED);
    s61_assert(!be.projects_ready);
    s61_assert(!be.active_list_open);
}

static void test_null_ops_callbacks_safe(void)
{
    app_backend_ops_t empty_ops = {0};
    app_backend_t be;
    app_backend_init(&be, &empty_ops, NULL);

    s61_assert(!app_backend_request_projects(&be));
    s61_assert(!be.projects_requested);
    s61_assert(be.commands_dropped_count == 1u);
    s61_assert(app_backend_drain_answers(&be, 16u) == 0u);
}

int main(void)
{
    test_init_and_idempotent_projects();
    test_effects_slot_and_instruments_bounds();
    test_nav_encoding_and_validation();
    test_bounded_drain_and_pending_cap();
    test_null_ops_callbacks_safe();
    (void)printf("test_app_backend: all assertions passed\n");
    return 0;
}
