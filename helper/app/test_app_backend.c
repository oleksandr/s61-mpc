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

static void test_parse_instruments_projects_lua(void)
{
    static const char lua_doc[] =
        "return {\n"
        "now = { \"\\077\\121\\032\\083\\111\\110\\103\", \"\\047a\","
        " \"Apr 18, 12:34\", \"\", \"\", 1 },\n"
        "{ \"\\077\\121\\032\\083\\111\\110\\103\", \"\\047a\","
        " \"Apr 18, 12:34\", \"\\083\\068\", \"\", 1 },\n"
        "{ \"\\066\\101\\097\\116\\032\\049\", \"\\047b\","
        " \"Apr 18, 12:35\", \"\\083\\068\", \"\", 2 },\n"
        "{ \"Empty project\", \"\\047e\", \"Apr 18, 12:35\", \"\\083\\068\", \"\", 3 },\n"
        "demos = {\n"
        "{ \"\\068\\101\\109\\111\\032\\065\", \"\\047d\", \"Apr 18, 12:36\","
        " \"\\083\\068\", \"\", from = \"\\080\\097\\099\\107\", 4 },\n"
        "},\n"
        "templates = {\n"
        "{ \"\\084\\101\\109\\112\", \"\\047t\","
        " \"Apr 18, 12:37\", \"\\083\\068\", \"\", 5 },\n"
        "},\n"
        "}\n";

    char names[16][APP_SOUND_TEXT_BYTES_MAX];
    uint8_t count = app_backend_parse_projects_lua(
        (const uint8_t *)lua_doc, sizeof(lua_doc) - 1u, names, 16u);

    s61_assert(count == 5u);
    s61_assert(strcmp(names[0], "Empty project") == 0);
    s61_assert(strcmp(names[1], "My Song") == 0);
    s61_assert(strcmp(names[2], "Beat 1") == 0);
    s61_assert(strcmp(names[3], "Demo: Demo A") == 0);
    s61_assert(strcmp(names[4], "Template: Temp") == 0);

    uint8_t capped = app_backend_parse_projects_lua(
        (const uint8_t *)lua_doc, sizeof(lua_doc) - 1u, names, 3u);
    s61_assert(capped == 3u);
    s61_assert(strcmp(names[0], "Empty project") == 0);
    s61_assert(strcmp(names[1], "My Song") == 0);
    s61_assert(strcmp(names[2], "Beat 1") == 0);
}

static void test_parse_escapes_and_oversized_names(void)
{
    static const char lua_doc[] =
        "return {\n"
        "  { name = \"Live \\\"Set\\\" \\\\ 2026\", path = \"/x\" },\n"
        "  { other_name = \"Ignored\", title = \"Nope\" },\n"
        "  { name = \"\" },\n"
        "  { name = \"012345678901234567890123456789012345678901234567890123456789\" },\n"
        "  { name = \"Live \\\"Set\\\" \\\\ 2026\" },\n"
        "}\n";

    char names[8][APP_SOUND_TEXT_BYTES_MAX];
    uint8_t count = app_backend_parse_projects_lua(
        (const uint8_t *)lua_doc, sizeof(lua_doc) - 1u, names, 8u);

    s61_assert(count == 3u);
    s61_assert(strcmp(names[0], "Empty project") == 0);
    s61_assert(strcmp(names[1], "Live \"Set\" \\ 2026") == 0);
    s61_assert(strlen(names[2]) == (size_t)(APP_SOUND_TEXT_BYTES_MAX - 1u));
    s61_assert(strncmp(names[2], "0123456789012345678901234567890123456789012345", 46u) == 0);
}

static void test_parse_empty_corrupt_and_truncated(void)
{
    char names[8][APP_SOUND_TEXT_BYTES_MAX];

    s61_assert(app_backend_parse_projects_lua(NULL, 0u, names, 0u) == 0u);
    s61_assert(app_backend_parse_projects_lua(NULL, 0u, names, 8u) == 1u);
    s61_assert(strcmp(names[0], "Empty project") == 0);

    static const uint8_t corrupt[] = {
        '{', ' ', '"', 'U', 'n', 'c', 'l', 'o', 's', 'e', 'd', '\\', '\n',
        'n', 'a', 'm', 'e', '=', '"', '\\', '0', '0', '0', '"', '\n',
        '{', ' ', '"', 0x00u, 'A', '\\', '9', '9', '9', 'B', '"', ' ', '}', '\n',
        'n', 'a', 'm', 'e', ' ', '=', ' ', '"', 'T', 'r', 'u', 'n', 'c', '\\'
    };
    uint8_t count = app_backend_parse_projects_lua(corrupt, sizeof(corrupt), names, 8u);
    s61_assert(count == 2u);
    s61_assert(strcmp(names[0], "Empty project") == 0);
    s61_assert(strcmp(names[1], "AB") == 0);
}

static void test_load_projects_file(void)
{
    const char *tmp_path = "/tmp/test_s61_projects_lua.tmp";
    FILE *fp = fopen(tmp_path, "wb");
    s61_assert(fp != NULL);
    static const char body[] =
        "return {\n"
        "{ \"\\074\\097\\122\\122\", \"\\047j\", \"Apr 18, 10:00\", \"\\083\\068\", \"\", 1 },\n"
        "{ \"\\068\\117\\098\", \"\\047d\", \"Apr 18, 10:01\", \"\\083\\068\", \"\", 2 },\n"
        "}\n";
    s61_assert(fwrite(body, 1u, sizeof(body) - 1u, fp) == sizeof(body) - 1u);
    s61_assert(fclose(fp) == 0);

    char names[8][APP_SOUND_TEXT_BYTES_MAX];
    uint8_t count = app_backend_load_projects_file(tmp_path, names, 8u);
    (void)remove(tmp_path);

    s61_assert(count == 3u);
    s61_assert(strcmp(names[0], "Empty project") == 0);
    s61_assert(strcmp(names[1], "Jazz") == 0);
    s61_assert(strcmp(names[2], "Dub") == 0);

    uint8_t missing = app_backend_load_projects_file(
        "/tmp/nonexistent_s61_projects_999999.lua", names, 8u);
    s61_assert(missing == 1u);
    s61_assert(strcmp(names[0], "Empty project") == 0);
    s61_assert(app_backend_load_projects_file(NULL, names, 8u) == 1u);
    s61_assert(app_backend_load_projects_file(tmp_path, names, 0u) == 0u);
}

// docs/controls.md, "Projects": "Look on the drives". helper/instruments.c's 'S n' (tell_folder):
// app_backend_request_folder follows the same bound as every nav/request command (the folder
// number rides the same biased byte as a delta), and drain_answers must recognize its 3 answers.
static void test_request_folder_and_drain_answers(void)
{
    fake_backend_env_t env;
    (void)memset(&env, 0, sizeof(env));
    app_backend_t be;
    app_backend_init(&be, &g_fake_ops, &env);

    s61_assert(!be.folder_ready);
    s61_assert(!be.folder_failed);
    s61_assert(!be.project_large);

    s61_assert(app_backend_request_folder(&be, 0u));
    s61_assert(env.cmds[0].len == 2u);
    s61_assert(env.cmds[0].bytes[0] == (uint8_t)'S');
    s61_assert(env.cmds[0].bytes[1] == 64u);

    s61_assert(app_backend_request_folder(&be, (uint8_t)APP_BACKEND_ARG_MAX));
    s61_assert(env.cmds[1].bytes[1] == 127u);

    s61_assert(!app_backend_request_folder(&be, (uint8_t)(APP_BACKEND_ARG_MAX + 1)));
    s61_assert(be.commands_dropped_count == 1u);

    fake_push_answer(&env, FOLDER_THERE);
    s61_assert(app_backend_drain_answers(&be, 8u) == 1u);
    s61_assert(be.folder_ready);
    s61_assert(!be.folder_failed);

    fake_push_answer(&env, FOLDER_FAILED);
    s61_assert(app_backend_drain_answers(&be, 8u) == 1u);
    s61_assert(!be.folder_ready);
    s61_assert(be.folder_failed);

    fake_push_answer(&env, PROJECT_LARGE);
    s61_assert(app_backend_drain_answers(&be, 8u) == 1u);
    s61_assert(!be.folder_ready);
    s61_assert(be.project_large);

    // Requesting again clears all 3, matching app_backend_request_projects resetting
    // projects_ready before the new answer lands.
    s61_assert(app_backend_request_folder(&be, 1u));
    s61_assert(!be.folder_ready);
    s61_assert(!be.folder_failed);
    s61_assert(!be.project_large);
}

// The folder.lua helper/instruments.c tell_folder writes: { "name", number } for a sub-folder,
// { "name", "path", "when", number } for a project file (the field right after the name tells
// them apart, same as lua/mpc_adapter.lua's resolve_folder_path).
static void test_parse_folder_lua(void)
{
    static const char lua_doc[] =
        "return { number = 1,\n"
        "{ \"Samples\", 3 },\n"
        "{ \"My Song\", \"/media/usb/My Song.xpj\", \"Apr 18, 12:34\", 4 },\n"
        "{ \"Live \\\"Set\\\" \\\\ 2026\", \"/media/usb/live.xpj\", \"Apr 18, 12:35\", 5 },\n"
        "}\n";

    char names[8][APP_SOUND_TEXT_BYTES_MAX];
    bool is_folder[8];
    uint8_t folder_numbers[8];
    uint8_t count = app_backend_parse_folder_lua(
        (const uint8_t *)lua_doc, sizeof(lua_doc) - 1u, names, is_folder, folder_numbers, 8u);

    s61_assert(count == 3u);
    s61_assert(strcmp(names[0], "Samples") == 0);
    s61_assert(is_folder[0]);
    s61_assert(folder_numbers[0] == 3u);
    s61_assert(strcmp(names[1], "My Song") == 0);
    s61_assert(!is_folder[1]);
    s61_assert(strcmp(names[2], "Live \"Set\" \\ 2026") == 0);
    s61_assert(!is_folder[2]);

    uint8_t capped = app_backend_parse_folder_lua(
        (const uint8_t *)lua_doc, sizeof(lua_doc) - 1u, names, is_folder, folder_numbers, 1u);
    s61_assert(capped == 1u);
    s61_assert(strcmp(names[0], "Samples") == 0);

    s61_assert(app_backend_parse_folder_lua(NULL, 0u, names, is_folder, folder_numbers, 8u) == 0u);
    s61_assert(app_backend_parse_folder_lua(
        (const uint8_t *)lua_doc, sizeof(lua_doc) - 1u, names, is_folder, folder_numbers, 0u)
        == 0u);
}

static void test_load_folder_file(void)
{
    const char *tmp_path = "/tmp/test_s61_folder_lua.tmp";
    FILE *fp = fopen(tmp_path, "wb");
    s61_assert(fp != NULL);
    static const char body[] =
        "return { number = 0,\n"
        "{ \"Internal SSD\", 1 },\n"
        "{ \"USB Drive\", 2 },\n"
        "}\n";
    s61_assert(fwrite(body, 1u, sizeof(body) - 1u, fp) == sizeof(body) - 1u);
    s61_assert(fclose(fp) == 0);

    char names[8][APP_SOUND_TEXT_BYTES_MAX];
    bool is_folder[8];
    uint8_t folder_numbers[8];
    uint8_t count = app_backend_load_folder_file(tmp_path, names, is_folder, folder_numbers, 8u);
    (void)remove(tmp_path);

    s61_assert(count == 2u);
    s61_assert(strcmp(names[0], "Internal SSD") == 0);
    s61_assert(is_folder[0]);
    s61_assert(folder_numbers[0] == 1u);
    s61_assert(strcmp(names[1], "USB Drive") == 0);
    s61_assert(is_folder[1]);
    s61_assert(folder_numbers[1] == 2u);

    uint8_t missing = app_backend_load_folder_file(
        "/tmp/nonexistent_s61_folder_999999.lua", names, is_folder, folder_numbers, 8u);
    s61_assert(missing == 0u);
    s61_assert(app_backend_load_folder_file(NULL, names, is_folder, folder_numbers, 8u) == 0u);
    s61_assert(app_backend_load_folder_file(tmp_path, names, is_folder, folder_numbers, 0u) == 0u);
}

int main(void)
{
    test_init_and_idempotent_projects();
    test_effects_slot_and_instruments_bounds();
    test_nav_encoding_and_validation();
    test_bounded_drain_and_pending_cap();
    test_null_ops_callbacks_safe();
    test_parse_instruments_projects_lua();
    test_parse_escapes_and_oversized_names();
    test_parse_empty_corrupt_and_truncated();
    test_load_projects_file();
    test_request_folder_and_drain_answers();
    test_parse_folder_lua();
    test_load_folder_file();
    (void)printf("test_app_backend: all assertions passed\n");
    return 0;
}
