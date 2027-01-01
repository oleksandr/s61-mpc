#include "app/app_backend.h"

#include <stdio.h>
#include <string.h>

#include "effects.h"
#include "instruments.h"
#include "s61_assert.h"

S61_STATIC_ASSERT(
    APP_BACKEND_CMD_BIAS + APP_BACKEND_ARG_MIN >= 0,
    "Biased minimum command argument must be non-negative");
S61_STATIC_ASSERT(
    APP_BACKEND_CMD_BIAS + APP_BACKEND_ARG_MAX <= 127,
    "Biased maximum command argument must fit in 7-bit MIDI byte");
S61_STATIC_ASSERT(
    APP_BACKEND_DRAIN_BUDGET_MAX > 0u && APP_BACKEND_PENDING_MAX > 0u,
    "Backend bounds must be strictly positive");

static void app_backend_log(const app_backend_t *be, const char *msg)
{
    s61_assert(be != NULL);
    s61_assert(msg != NULL);
    if (be->ops != NULL && be->ops->log_event != NULL) {
        be->ops->log_event(be->ops_ctx, msg);
    }
}

static bool app_backend_send_cmd(
    app_backend_t *be,
    const uint8_t *bytes,
    uint16_t len)
{
    s61_assert(be != NULL);
    s61_assert(bytes != NULL);
    s61_assert(len >= 1u && len <= APP_BACKEND_CMD_BYTES_MAX);
    s61_assert(be->pending_commands_count <= APP_BACKEND_PENDING_MAX);

    if (be->ops == NULL || be->ops->send_effects_cmd == NULL) {
        be->commands_dropped_count += 1u;
        return false;
    }
    if (be->pending_commands_count >= APP_BACKEND_PENDING_MAX) {
        be->commands_dropped_count += 1u;
        app_backend_log(be, "backend command dropped: pending bound reached");
        return false;
    }

    be->ops->send_effects_cmd(be->ops_ctx, bytes, len);
    be->commands_sent_count += 1u;
    be->pending_commands_count += 1u;
    s61_assert(be->pending_commands_count <= APP_BACKEND_PENDING_MAX);
    return true;
}

static bool app_backend_is_nav_cmd(uint8_t cmd_char)
{
    return cmd_char == (uint8_t)'T' ||
           cmd_char == (uint8_t)'F' ||
           cmd_char == (uint8_t)'R' ||
           cmd_char == (uint8_t)'L' ||
           cmd_char == (uint8_t)'P' ||
           cmd_char == (uint8_t)'C';
}

void app_backend_init(app_backend_t *be, const app_backend_ops_t *ops, void *ctx)
{
    s61_assert(be != NULL);
    s61_assert(ops != NULL);
    (void)memset(be, 0, sizeof(*be));
    be->ops = ops;
    be->ops_ctx = ctx;
}

void app_backend_reset_projects_session(app_backend_t *be)
{
    s61_assert(be != NULL);
    be->projects_requested = false;
    be->projects_ready = false;
}

bool app_backend_request_projects(app_backend_t *be)
{
    s61_assert(be != NULL);
    if (be->projects_requested) {
        return false;
    }
    const uint8_t cmd[1] = { (uint8_t)'J' };
    if (!app_backend_send_cmd(be, cmd, 1u)) {
        return false;
    }
    be->projects_requested = true;
    be->projects_ready = false;
    app_backend_log(be, "backend requested projects list");
    return true;
}

bool app_backend_request_effects_slot(app_backend_t *be, uint8_t slot_index)
{
    s61_assert(be != NULL);
    if (slot_index > APP_BACKEND_EFFECTS_SLOT_MAX) {
        be->commands_dropped_count += 1u;
        return false;
    }
    const uint8_t cmd[2] = {
        (uint8_t)'O',
        (uint8_t)(APP_BACKEND_CMD_BIAS + (int)slot_index)
    };
    if (!app_backend_send_cmd(be, cmd, 2u)) {
        return false;
    }
    be->active_list_open = true;
    return true;
}

bool app_backend_request_instruments(app_backend_t *be, uint8_t kind)
{
    s61_assert(be != NULL);
    if (kind > APP_BACKEND_INSTRUMENT_KIND_MAX) {
        be->commands_dropped_count += 1u;
        return false;
    }
    const uint8_t cmd[2] = {
        (uint8_t)'I',
        (uint8_t)(APP_BACKEND_CMD_BIAS + (int)kind)
    };
    if (!app_backend_send_cmd(be, cmd, 2u)) {
        return false;
    }
    be->active_list_open = true;
    return true;
}

bool app_backend_nav(app_backend_t *be, uint8_t cmd_char, int8_t delta)
{
    s61_assert(be != NULL);
    if (!app_backend_is_nav_cmd(cmd_char)) {
        be->commands_dropped_count += 1u;
        return false;
    }
    if ((int)delta < APP_BACKEND_ARG_MIN || (int)delta > APP_BACKEND_ARG_MAX) {
        be->commands_dropped_count += 1u;
        return false;
    }
    const uint8_t cmd[2] = {
        cmd_char,
        (uint8_t)(APP_BACKEND_CMD_BIAS + (int)delta)
    };
    if (!app_backend_send_cmd(be, cmd, 2u)) {
        return false;
    }
    if (cmd_char == (uint8_t)'C') {
        be->active_list_open = false;
    }
    return true;
}

uint32_t app_backend_drain_answers(app_backend_t *be, uint32_t budget_max)
{
    s61_assert(be != NULL);
    if (budget_max == 0u || be->ops == NULL || be->ops->poll_answer == NULL) {
        return 0u;
    }
    uint32_t limit = (budget_max > APP_BACKEND_DRAIN_BUDGET_MAX)
        ? APP_BACKEND_DRAIN_BUDGET_MAX
        : budget_max;
    uint32_t drained = 0u;

    for (uint32_t i = 0u; i < limit; i++) {
        int answer = be->ops->poll_answer(be->ops_ctx);
        if (answer <= 0) {
            break;
        }
        be->last_answer = answer;
        be->answers_drained_count += 1u;
        drained += 1u;
        if (be->pending_commands_count > 0u) {
            be->pending_commands_count -= 1u;
        }
        if (answer == PROJECTS_THERE) {
            be->projects_ready = true;
        } else if (answer == PROJECTS_FAILED) {
            be->projects_ready = false;
        } else if (answer == EFFECTS_CLOSED || answer == INSTRUMENTS_CLOSED ||
                   answer == EFFECTS_LOAD || answer == INSTRUMENTS_LOAD) {
            be->active_list_open = false;
        }
        char msg[64];
        (void)snprintf(msg, sizeof(msg), "effects answer drained: %d", answer);
        app_backend_log(be, msg);
    }
    s61_assert(drained <= limit);
    return drained;
}
