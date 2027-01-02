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
S61_STATIC_ASSERT(
    APP_BACKEND_PROJECTS_MAX > 0u && APP_BACKEND_PROJECTS_FILE_BYTES_MAX >= 1024u,
    "Projects parser bounds must be strictly positive");
S61_STATIC_ASSERT(
    APP_SOUND_TEXT_BYTES_MAX > sizeof("Empty project"),
    "Project name buffer must fit default Empty project label");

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

// docs/controls.md, "Projects": "Look on the drives". Sends helper/instruments.c's 'S n'
// (tell_folder), following app_backend_request_effects_slot/_instruments's exact pattern: folder
// numbers ride the same biased byte as every other command's argument, so they share its bound.
bool app_backend_request_folder(app_backend_t *be, uint8_t number)
{
    s61_assert(be != NULL);
    if ((int)number > APP_BACKEND_ARG_MAX) {
        be->commands_dropped_count += 1u;
        return false;
    }
    const uint8_t cmd[2] = {
        (uint8_t)'S',
        (uint8_t)(APP_BACKEND_CMD_BIAS + (int)number)
    };
    if (!app_backend_send_cmd(be, cmd, 2u)) {
        return false;
    }
    be->folder_ready = false;
    be->folder_failed = false;
    be->project_large = false;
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
        } else if (answer == FOLDER_THERE) {
            be->folder_ready = true;
            be->folder_failed = false;
        } else if (answer == FOLDER_FAILED) {
            be->folder_ready = false;
            be->folder_failed = true;
        } else if (answer == PROJECT_LARGE) {
            be->folder_ready = false;
            be->project_large = true;
        }
        char msg[64];
        (void)snprintf(msg, sizeof(msg), "effects answer drained: %d", answer);
        app_backend_log(be, msg);
    }
    s61_assert(drained <= limit);
    return drained;
}

static size_t app_backend_skip_hws(const uint8_t *bytes, size_t pos, size_t end)
{
    s61_assert(bytes != NULL);
    s61_assert(pos <= end);
    while (pos < end &&
           (bytes[pos] == (uint8_t)' ' ||
            bytes[pos] == (uint8_t)'\t' ||
            bytes[pos] == (uint8_t)'\r')) {
        pos += 1u;
    }
    return pos;
}

static bool app_backend_is_ident_char(uint8_t b)
{
    return (b >= (uint8_t)'a' && b <= (uint8_t)'z') ||
           (b >= (uint8_t)'A' && b <= (uint8_t)'Z') ||
           (b >= (uint8_t)'0' && b <= (uint8_t)'9') ||
           b == (uint8_t)'_';
}

static bool app_backend_match_row_quote(
    const uint8_t *bytes,
    size_t pos,
    size_t end,
    size_t *quote_pos_out)
{
    s61_assert(bytes != NULL);
    s61_assert(pos <= end);
    s61_assert(quote_pos_out != NULL);

    if (pos + 3u <= end && memcmp(bytes + pos, "now", 3u) == 0 &&
        (pos + 3u == end || !app_backend_is_ident_char(bytes[pos + 3u]))) {
        size_t after_now = app_backend_skip_hws(bytes, pos + 3u, end);
        if (after_now < end && bytes[after_now] == (uint8_t)'=') {
            pos = app_backend_skip_hws(bytes, after_now + 1u, end);
        }
    }
    if (pos < end && bytes[pos] == 0x7Bu) {
        size_t after_brace = app_backend_skip_hws(bytes, pos + 1u, end);
        if (after_brace < end && bytes[after_brace] == (uint8_t)'"') {
            *quote_pos_out = after_brace + 1u;
            return true;
        }
    }
    return false;
}

static bool app_backend_find_name_quote(
    const uint8_t *bytes,
    size_t line_start,
    size_t line_end,
    size_t *quote_pos_out)
{
    s61_assert(bytes != NULL);
    s61_assert(line_start <= line_end);
    s61_assert(quote_pos_out != NULL);

    size_t pos = app_backend_skip_hws(bytes, line_start, line_end);
    if (app_backend_match_row_quote(bytes, pos, line_end, quote_pos_out)) {
        return true;
    }

    for (size_t i = pos; i + 4u <= line_end; i++) {
        if (memcmp(bytes + i, "name", 4u) != 0) {
            continue;
        }
        if (i > line_start && app_backend_is_ident_char(bytes[i - 1u])) {
            continue;
        }
        if (i + 4u < line_end && app_backend_is_ident_char(bytes[i + 4u])) {
            continue;
        }
        size_t eq_pos = app_backend_skip_hws(bytes, i + 4u, line_end);
        if (eq_pos >= line_end || bytes[eq_pos] != (uint8_t)'=') {
            continue;
        }
        size_t q_pos = app_backend_skip_hws(bytes, eq_pos + 1u, line_end);
        if (q_pos < line_end && bytes[q_pos] == (uint8_t)'"') {
            *quote_pos_out = q_pos + 1u;
            return true;
        }
    }
    return false;
}

static size_t app_backend_decode_escape(
    const uint8_t *bytes,
    size_t pos,
    size_t end,
    uint8_t *decoded_out,
    bool *emit_out)
{
    s61_assert(bytes != NULL);
    s61_assert(pos < end);
    s61_assert(decoded_out != NULL);
    s61_assert(emit_out != NULL);

    *emit_out = false;
    uint8_t esc = bytes[pos++];
    if (esc >= (uint8_t)'0' && esc <= (uint8_t)'9') {
        uint32_t val = (uint32_t)(esc - (uint8_t)'0');
        for (uint8_t d = 0u; d < 2u && pos < end; d++) {
            uint8_t next = bytes[pos];
            if (next < (uint8_t)'0' || next > (uint8_t)'9') {
                break;
            }
            val = (val * 10u) + (uint32_t)(next - (uint8_t)'0');
            pos += 1u;
        }
        if (val > 0u && val <= 255u) {
            *decoded_out = (uint8_t)val;
            *emit_out = true;
        }
        return pos;
    }
    if (esc == (uint8_t)'"' || esc == (uint8_t)'\\' || esc == (uint8_t)'\'') {
        *decoded_out = esc;
        *emit_out = true;
    } else if (esc == (uint8_t)'t') {
        *decoded_out = (uint8_t)' ';
        *emit_out = true;
    } else if (esc != (uint8_t)'n' && esc != (uint8_t)'r') {
        *decoded_out = esc;
        *emit_out = true;
    }
    return pos;
}

static bool app_backend_decode_lua_string(
    const uint8_t *bytes,
    size_t pos,
    size_t end,
    char out[APP_SOUND_TEXT_BYTES_MAX])
{
    s61_assert(bytes != NULL);
    s61_assert(pos <= end);
    s61_assert(out != NULL);

    size_t out_len = 0u;
    bool closed = false;

    while (pos < end) {
        uint8_t b = bytes[pos++];
        if (b == (uint8_t)'"') {
            closed = true;
            break;
        }
        if (b == (uint8_t)'\\') {
            if (pos >= end) {
                break;
            }
            uint8_t decoded = 0u;
            bool emit = false;
            pos = app_backend_decode_escape(bytes, pos, end, &decoded, &emit);
            if (emit && out_len < APP_SOUND_TEXT_BYTES_MAX - 1u) {
                out[out_len++] = (char)decoded;
            }
            continue;
        }
        if (b != 0u && out_len < APP_SOUND_TEXT_BYTES_MAX - 1u) {
            out[out_len++] = (char)b;
        }
    }

    out[out_len] = '\0';
    s61_assert(out_len < APP_SOUND_TEXT_BYTES_MAX);
    return closed && out_len > 0u;
}

static bool app_backend_name_exists(
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count,
    const char *candidate)
{
    s61_assert(names != NULL);
    s61_assert(candidate != NULL);
    for (uint8_t i = 0u; i < count; i++) {
        if (strcmp(names[i], candidate) == 0) {
            return true;
        }
    }
    return false;
}

static uint8_t app_backend_detect_section(
    const uint8_t *bytes,
    size_t line_start,
    size_t line_end,
    uint8_t current_section)
{
    s61_assert(bytes != NULL);
    s61_assert(line_start <= line_end);
    size_t pos = app_backend_skip_hws(bytes, line_start, line_end);
    if (pos + 5u <= line_end && memcmp(bytes + pos, "demos", 5u) == 0 &&
        (pos + 5u == line_end || !app_backend_is_ident_char(bytes[pos + 5u]))) {
        return 1u;
    }
    if (pos + 9u <= line_end && memcmp(bytes + pos, "templates", 9u) == 0 &&
        (pos + 9u == line_end || !app_backend_is_ident_char(bytes[pos + 9u]))) {
        return 2u;
    }
    if (pos < line_end && bytes[pos] == 0x7Du) {
        return 0u;
    }
    return current_section;
}

static void app_backend_format_entry(
    uint8_t section,
    const char *raw_name,
    char out[APP_SOUND_TEXT_BYTES_MAX])
{
    s61_assert(raw_name != NULL);
    s61_assert(out != NULL);
    const char *prefix = (section == 1u) ? "Demo: " : (section == 2u) ? "Template: " : "";
    (void)snprintf(out, APP_SOUND_TEXT_BYTES_MAX, "%s%s", prefix, raw_name);
}

uint8_t app_backend_parse_projects_lua(
    const uint8_t *bytes,
    size_t bytes_len,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t names_cap)
{
    s61_assert(names_out != NULL || names_cap == 0u);
    s61_assert(bytes != NULL || bytes_len == 0u);

    if (names_cap == 0u) {
        return 0u;
    }

    (void)memset(names_out[0], 0, APP_SOUND_TEXT_BYTES_MAX);
    (void)memcpy(names_out[0], "Empty project", sizeof("Empty project"));
    uint8_t count = 1u;

    if (bytes == NULL || bytes_len == 0u) {
        return count;
    }

    uint8_t section = 0u;
    size_t pos = 0u;
    while (pos < bytes_len && count < names_cap) {
        size_t line_end = pos;
        while (line_end < bytes_len && bytes[line_end] != (uint8_t)'\n') {
            line_end += 1u;
        }

        section = app_backend_detect_section(bytes, pos, line_end, section);
        size_t quote_pos = 0u;
        char candidate[APP_SOUND_TEXT_BYTES_MAX];
        char formatted[APP_SOUND_TEXT_BYTES_MAX];
        if (app_backend_find_name_quote(bytes, pos, line_end, &quote_pos) &&
            app_backend_decode_lua_string(bytes, quote_pos, line_end, candidate)) {
            app_backend_format_entry(section, candidate, formatted);
            if (!app_backend_name_exists(
                    (const char (*)[APP_SOUND_TEXT_BYTES_MAX])names_out,
                    count,
                    formatted)) {
                (void)memcpy(names_out[count], formatted, APP_SOUND_TEXT_BYTES_MAX);
                count += 1u;
            }
        }

        pos = (line_end < bytes_len) ? (line_end + 1u) : bytes_len;
    }

    s61_assert(count >= 1u && count <= names_cap);
    return count;
}

uint8_t app_backend_load_projects_file(
    const char *path,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t names_cap)
{
    s61_assert(names_out != NULL || names_cap == 0u);
    if (names_cap == 0u) {
        return 0u;
    }
    if (path == NULL || path[0] == '\0') {
        return app_backend_parse_projects_lua(NULL, 0u, names_out, names_cap);
    }

    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return app_backend_parse_projects_lua(NULL, 0u, names_out, names_cap);
    }

    static uint8_t read_buf[APP_BACKEND_PROJECTS_FILE_BYTES_MAX];
    size_t bytes_read = fread(read_buf, 1u, sizeof(read_buf), fp);
    (void)fclose(fp);
    s61_assert(bytes_read <= sizeof(read_buf));

    return app_backend_parse_projects_lua(read_buf, bytes_read, names_out, names_cap);
}

// Position just past a quoted Lua string's closing quote, or line_end if it never closes.
// Only needs to find the quote, not decode it (app_backend_decode_lua_string does that over
// the same range once this has located where the range ends).
static size_t app_backend_find_string_end(const uint8_t *bytes, size_t pos, size_t end)
{
    s61_assert(bytes != NULL);
    s61_assert(pos <= end);
    while (pos < end) {
        uint8_t b = bytes[pos++];
        if (b == (uint8_t)'"') {
            return pos;
        }
        if (b == (uint8_t)'\\' && pos < end) {
            pos += 1u;
        }
    }
    return pos;
}

// One row of helper/instruments.c FOLDER_FILE (tell_folder): { "name", number } for a
// sub-folder, { "name", "path", "when", number } for a project file. Tells the two shapes
// apart the same way lua/mpc_adapter.lua's resolve_folder_path does: whether the field right
// after the name is a quoted path or a bare number.
static bool app_backend_parse_folder_row(
    const uint8_t *bytes,
    size_t line_start,
    size_t line_end,
    char name_out[APP_SOUND_TEXT_BYTES_MAX],
    bool *is_folder_out,
    uint8_t *folder_number_out)
{
    s61_assert(bytes != NULL);
    s61_assert(line_start <= line_end);
    s61_assert(name_out != NULL);
    s61_assert(is_folder_out != NULL);
    s61_assert(folder_number_out != NULL);

    size_t pos = app_backend_skip_hws(bytes, line_start, line_end);
    if (pos >= line_end || bytes[pos] != (uint8_t)'{') {
        return false;
    }
    pos = app_backend_skip_hws(bytes, pos + 1u, line_end);
    if (pos >= line_end || bytes[pos] != (uint8_t)'"') {
        return false;
    }
    size_t name_start = pos + 1u;
    size_t name_end = app_backend_find_string_end(bytes, name_start, line_end);
    if (!app_backend_decode_lua_string(bytes, name_start, name_end, name_out)) {
        return false;
    }

    pos = app_backend_skip_hws(bytes, name_end, line_end);
    if (pos >= line_end || bytes[pos] != (uint8_t)',') {
        return false;
    }
    pos = app_backend_skip_hws(bytes, pos + 1u, line_end);
    if (pos < line_end && bytes[pos] == (uint8_t)'"') {
        *is_folder_out = false;
        *folder_number_out = 0u;
        return true;
    }

    uint32_t value = 0u;
    bool any_digit = false;
    while (pos < line_end && bytes[pos] >= (uint8_t)'0' && bytes[pos] <= (uint8_t)'9') {
        value = (value * 10u) + (uint32_t)(bytes[pos] - (uint8_t)'0');
        value = (value > 255u) ? 255u : value;
        pos += 1u;
        any_digit = true;
    }
    if (!any_digit) {
        return false;
    }
    *is_folder_out = true;
    *folder_number_out = (uint8_t)value;
    return true;
}

uint8_t app_backend_parse_folder_lua(
    const uint8_t *bytes,
    size_t bytes_len,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    bool is_folder_out[],
    uint8_t folder_number_out[],
    uint8_t entries_cap)
{
    s61_assert(names_out != NULL || entries_cap == 0u);
    s61_assert(bytes != NULL || bytes_len == 0u);

    if (entries_cap == 0u || bytes == NULL || bytes_len == 0u) {
        return 0u;
    }

    uint8_t count = 0u;
    size_t pos = 0u;
    while (pos < bytes_len && count < entries_cap) {
        size_t line_end = pos;
        while (line_end < bytes_len && bytes[line_end] != (uint8_t)'\n') {
            line_end += 1u;
        }
        bool is_folder = false;
        uint8_t folder_number = 0u;
        if (app_backend_parse_folder_row(
                bytes, pos, line_end, names_out[count], &is_folder, &folder_number)) {
            is_folder_out[count] = is_folder;
            folder_number_out[count] = folder_number;
            count += 1u;
        }
        pos = (line_end < bytes_len) ? (line_end + 1u) : bytes_len;
    }

    s61_assert(count <= entries_cap);
    return count;
}

uint8_t app_backend_load_folder_file(
    const char *path,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    bool is_folder_out[],
    uint8_t folder_number_out[],
    uint8_t entries_cap)
{
    s61_assert(names_out != NULL || entries_cap == 0u);
    if (entries_cap == 0u || path == NULL || path[0] == '\0') {
        return 0u;
    }

    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return 0u;
    }

    static uint8_t read_buf[APP_BACKEND_PROJECTS_FILE_BYTES_MAX];
    size_t bytes_read = fread(read_buf, 1u, sizeof(read_buf), fp);
    (void)fclose(fp);
    s61_assert(bytes_read <= sizeof(read_buf));

    return app_backend_parse_folder_lua(
        read_buf, bytes_read, names_out, is_folder_out, folder_number_out, entries_cap);
}
