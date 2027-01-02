#include "app/app_pages_sound.h"

#include <stdio.h>
#include <string.h>

#include "s61_assert.h"
#include "screens.h"

S61_STATIC_ASSERT(APP_FX_SLOT_COUNT == 4u, "FX slot count must match screens.h");
S61_STATIC_ASSERT(APP_FX_PRESET_LABEL_COUNT == 3u, "FX preset label count must match screens.h");
S61_STATIC_ASSERT(APP_LIST_LEFT_ROWS == 7u, "Left list rows must match S_FX_LIST");
S61_STATIC_ASSERT(
    APP_PROJECT_VISIBLE_ROWS == APP_LIST_LEFT_ROWS,
    "Project visible rows must match screens.c page_question LIST_ROWS");
S61_STATIC_ASSERT(APP_LIST_RIGHT_ROWS == 6u, "Right list rows must match S_FX_ITEM");
S61_STATIC_ASSERT(APP_SOUND_KNOB_COUNT == 8u, "Sound knob count must match S_KNOB_NAME");
S61_STATIC_ASSERT(
    APP_FX_SLOT_COUNT * 2u == APP_SOUND_KNOB_COUNT,
    "Each FX slot must pair a preset knob with a bypass knob (docs/controls.md, \"Effects\")");
S61_STATIC_ASSERT(
    APP_SOUND_TEXT_BYTES_MAX < SLOT_SIZE,
    "Sound text buffer must fit inside SLOT_SIZE");
S61_STATIC_ASSERT(APP_SETTINGS_PAGE_COUNT == 7u, "Settings page tabs must match F1-F7");
S61_STATIC_ASSERT(APP_MATRIX_VISIBLE_ROWS == 5u, "Matrix rows must match screens.c MATRIX_ROWS");
S61_STATIC_ASSERT(APP_MATRIX_FIELD_COUNT == 6u, "Matrix fields must match screens.c");
S61_STATIC_ASSERT(APP_LETTERS_ROW_COUNT == 3u, "Letters picker must have 3 rows");

enum {
    APP_LETTERS_TEXT_MAX = 16u
};

S61_STATIC_ASSERT(
    (uint32_t)APP_LETTERS_TEXT_MAX <= (uint32_t)APP_SOUND_TEXT_BYTES_MAX,
    "Letters max length must fit inside sound text buffer");

static const char *const g_letter_rows[APP_LETTERS_ROW_COUNT] = {
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "abcdefghijklmnopqrstuvwxyz",
    "0123456789-&+#/.,()'!? "
};

static void app_pages_sound_copy_text(char *target, size_t target_cap, const char *source);
static void app_pages_sound_cache_projects(app_pages_sound_t *state);
static void app_pages_sound_update_scrollbar(app_sound_list_t *list);
static const char *app_pages_sound_list_page_name(app_list_kind_t kind);
static uint16_t app_pages_sound_project_view_total(const app_pages_sound_t *state);
static const char *app_pages_sound_project_view_label(
    const app_pages_sound_t *state,
    uint16_t index);
static void app_pages_sound_sync_project_view_list(app_pages_sound_t *state);
static bool app_pages_sound_push_browse_row(
    app_pages_sound_t *state,
    uint32_t abs_idx,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out);
static void app_pages_sound_emit_knobs(
    const app_sound_knob_t knobs[APP_SOUND_KNOB_COUNT],
    uint8_t focus_index,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_sound_render_effects(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_sound_render_list(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_sound_render_knobs(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_sound_render_settings(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_sound_render_matrix(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_sound_render_letters(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);

void app_pages_sound_init(app_pages_sound_t *state)
{
    s61_assert(state != NULL);

    (void)memset(state, 0, sizeof(*state));
    state->active_page = APP_SOUND_PAGE_EFFECTS;
    state->selected_slot_index = 0u;
    state->bypass_all = false;
    state->list.kind = APP_LIST_KIND_FXLIST;
    state->list.active_side = APP_LIST_SIDE_LEFT;
    state->project_view = APP_PROJECT_VIEW_MAIN;
    state->focus_knob_index = APP_SOUND_FOCUS_NONE;
    state->settings.encoder_knob = APP_SOUND_FOCUS_NONE;
    state->matrix.active_row = APP_SOUND_FOCUS_NONE;

    state->project_row_count = 1u;
    state->project_total_count = 1u;
    state->project_scroll_offset = 0u;
    app_pages_sound_copy_text(
        state->project_rows[0],
        sizeof(state->project_rows[0]),
        "Empty project");
    state->project_catalog_count = 1u;
    app_pages_sound_copy_text(
        state->project_catalog[0],
        sizeof(state->project_catalog[0]),
        "Empty project");

    s61_assert(state->selected_slot_index < APP_FX_SLOT_COUNT);
    s61_assert(state->focus_knob_index == APP_SOUND_FOCUS_NONE);
    s61_assert(state->project_row_count == 1u);
}

app_sound_status_t app_pages_sound_set_page(
    app_pages_sound_t *state,
    app_sound_page_kind_t page)
{
    s61_assert(state != NULL);
    s61_assert(state->active_page < APP_SOUND_PAGE_COUNT);

    if (page >= APP_SOUND_PAGE_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->active_page = page;
    s61_assert(state->active_page == page);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_select_slot(
    app_pages_sound_t *state,
    uint8_t slot_index)
{
    s61_assert(state != NULL);
    s61_assert(state->selected_slot_index < APP_FX_SLOT_COUNT);

    if (slot_index >= APP_FX_SLOT_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->selected_slot_index = slot_index;
    s61_assert(state->selected_slot_index < APP_FX_SLOT_COUNT);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_fx_slot(
    app_pages_sound_t *state,
    uint8_t slot_index,
    const char *effect_name,
    bool enabled,
    uint16_t preset_index,
    uint16_t preset_count)
{
    s61_assert(state != NULL);
    s61_assert(effect_name != NULL);

    if (slot_index >= APP_FX_SLOT_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }
    if (preset_count > 0u && preset_index >= preset_count) {
        return APP_SOUND_ERR_RANGE;
    }

    app_fx_slot_t *slot = &state->fx_slots[slot_index];
    slot->is_used = (effect_name[0] != '\0');
    slot->is_enabled = enabled;
    slot->preset_count = preset_count;
    slot->preset_index = (preset_count > 0u) ? preset_index : 0u;
    app_pages_sound_copy_text(slot->effect_name, sizeof(slot->effect_name), effect_name);

    s61_assert(slot->preset_count == 0u || slot->preset_index < slot->preset_count);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_fx_presets(
    app_pages_sound_t *state,
    uint8_t slot_index,
    const char *prev_label,
    const char *curr_label,
    const char *next_label)
{
    s61_assert(state != NULL);
    s61_assert(prev_label != NULL);
    s61_assert(curr_label != NULL);
    s61_assert(next_label != NULL);

    if (slot_index >= APP_FX_SLOT_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    app_fx_slot_t *slot = &state->fx_slots[slot_index];
    app_pages_sound_copy_text(slot->preset_labels[0], sizeof(slot->preset_labels[0]), prev_label);
    app_pages_sound_copy_text(slot->preset_labels[1], sizeof(slot->preset_labels[1]), curr_label);
    app_pages_sound_copy_text(slot->preset_labels[2], sizeof(slot->preset_labels[2]), next_label);
    return APP_SOUND_OK;
}

void app_pages_sound_set_bypass_all(app_pages_sound_t *state, bool bypass_all)
{
    s61_assert(state != NULL);

    state->bypass_all = bypass_all;
    s61_assert(state->bypass_all == bypass_all);
}

app_sound_status_t app_pages_sound_set_list_kind(
    app_pages_sound_t *state,
    app_list_kind_t kind)
{
    s61_assert(state != NULL);
    s61_assert(state->list.kind < APP_LIST_KIND_COUNT);

    if (kind >= APP_LIST_KIND_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->list.kind = kind;
    s61_assert(state->list.kind < APP_LIST_KIND_COUNT);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_list_tab(
    app_pages_sound_t *state,
    uint8_t tab_index)
{
    s61_assert(state != NULL);
    s61_assert(state->list.tab_index < APP_LIST_TAB_COUNT);

    if (tab_index >= APP_LIST_TAB_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->list.tab_index = tab_index;
    s61_assert(state->list.tab_index < APP_LIST_TAB_COUNT);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_list_rows(
    app_pages_sound_t *state,
    app_list_side_t side,
    const char *const *rows,
    uint8_t row_count,
    uint16_t total_item_count,
    uint16_t scroll_offset)
{
    s61_assert(state != NULL);
    s61_assert(row_count == 0u || rows != NULL);

    if (side >= APP_LIST_SIDE_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    uint8_t row_cap = (side == APP_LIST_SIDE_LEFT) ? APP_LIST_LEFT_ROWS : APP_LIST_RIGHT_ROWS;
    if (row_count > row_cap) {
        return APP_SOUND_ERR_RANGE;
    }

    app_sound_list_t *list = &state->list;
    for (uint8_t row = 0u; row < row_cap; row++) {
        char *dst = (side == APP_LIST_SIDE_LEFT) ? list->left_rows[row] : list->right_rows[row];
        if (row < row_count && rows[row] != NULL) {
            app_pages_sound_copy_text(dst, APP_SOUND_TEXT_BYTES_MAX + 1u, rows[row]);
        } else {
            dst[0] = '\0';
        }
    }

    if (side == APP_LIST_SIDE_LEFT) {
        list->left_row_count = row_count;
        if (row_count == 0u) {
            list->left_cursor_row = 0u;
        } else if (list->left_cursor_row >= row_count) {
            list->left_cursor_row = (uint8_t)(row_count - 1u);
        }
        list->total_item_count = total_item_count;
        list->scroll_offset = scroll_offset;
        app_pages_sound_update_scrollbar(list);
        if (list->kind == APP_LIST_KIND_PROJECTS && row_count > 0u) {
            app_pages_sound_cache_projects(state);
        }
    } else {
        list->right_row_count = row_count;
        if (row_count == 0u) {
            list->right_cursor_row = 0u;
        } else if (list->right_cursor_row >= row_count) {
            list->right_cursor_row = (uint8_t)(row_count - 1u);
        }
    }

    return APP_SOUND_OK;
}

static app_sound_status_t app_pages_sound_scroll_projects(
    app_pages_sound_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    app_sound_list_t *list = &state->list;
    uint16_t total = app_pages_sound_project_view_total(state);
    if (total == 0u) {
        return APP_SOUND_ERR_EMPTY;
    }

    int32_t abs_cur = (int32_t)list->scroll_offset + (int32_t)list->left_cursor_row;
    int32_t abs_next = abs_cur + (int32_t)delta;
    if (abs_next < 0) {
        abs_next = 0;
    } else if (abs_next >= (int32_t)total) {
        abs_next = (int32_t)total - 1;
    }

    uint16_t visible = (total > APP_PROJECT_VISIBLE_ROWS) ? APP_PROJECT_VISIBLE_ROWS : total;
    uint16_t scroll = list->scroll_offset;
    if ((uint16_t)abs_next < scroll) {
        scroll = (uint16_t)abs_next;
    } else if ((uint16_t)abs_next >= (uint16_t)(scroll + visible)) {
        scroll = (uint16_t)((uint16_t)abs_next - visible + 1u);
    }
    if (scroll + visible > total) {
        scroll = (uint16_t)(total - visible);
    }

    list->scroll_offset = scroll;
    list->left_cursor_row = (uint8_t)((uint16_t)abs_next - scroll);
    // total_item_count must hold the true total (including MAIN's trailing "Look on the
    // drives" row) while update_scrollbar computes the scrollbar and re-clamps scroll_offset
    // against it, or both would come out one row short.
    list->total_item_count = total;
    if (state->project_view == APP_PROJECT_VIEW_MAIN) {
        state->project_scroll_offset = scroll;
    }
    app_pages_sound_update_scrollbar(list);
    // Now restore it to project_catalog_count: app_pages_sound_scroll_list's and push_project's
    // own guards compare the two to tell a genuine catalog-backed MAIN list apart from one some
    // other path (e.g. a test's raw MSG_STATE_LIST) populated instead, and that comparison must
    // keep holding across repeated scrolls.
    if (state->project_view == APP_PROJECT_VIEW_MAIN) {
        list->total_item_count = (uint16_t)state->project_catalog_count;
    }
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_scroll_list(
    app_pages_sound_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->list.active_side < APP_LIST_SIDE_COUNT);

    app_sound_list_t *list = &state->list;
    /* The third disjunct catches a small MAIN catalog that app_pages_sound_set_projects just
     * populated (list.total_item_count == project_catalog_count exactly, the same test
     * project_view_total/_label use): it must still route through scroll_projects so its total()
     * can add MAIN's trailing "Look on the drives" row. A list.kind == PROJECTS populated by
     * some other path (e.g. raw MSG_STATE_LIST in tests, total_item_count from the wire instead)
     * does not match, and keeps the plain same-page row move below. */
    if (list->kind == APP_LIST_KIND_PROJECTS &&
        list->active_side == APP_LIST_SIDE_LEFT &&
        (state->project_view != APP_PROJECT_VIEW_MAIN ||
         state->project_catalog_count > APP_LIST_LEFT_ROWS ||
         list->total_item_count == (uint16_t)state->project_catalog_count)) {
        return app_pages_sound_scroll_projects(state, delta);
    }
    uint8_t row_count =
        (list->active_side == APP_LIST_SIDE_LEFT) ? list->left_row_count : list->right_row_count;
    if (row_count == 0u) {
        return APP_SOUND_ERR_EMPTY;
    }

    uint8_t current_row =
        (list->active_side == APP_LIST_SIDE_LEFT) ? list->left_cursor_row : list->right_cursor_row;
    int32_t next_row = (int32_t)current_row + (int32_t)delta;
    if (next_row < 0) {
        next_row = 0;
    } else if (next_row >= (int32_t)row_count) {
        next_row = (int32_t)row_count - 1;
    }

    if (list->active_side == APP_LIST_SIDE_LEFT) {
        list->left_cursor_row = (uint8_t)next_row;
        app_pages_sound_update_scrollbar(list);
        s61_assert(list->left_cursor_row < list->left_row_count);
    } else {
        list->right_cursor_row = (uint8_t)next_row;
        s61_assert(list->right_cursor_row < list->right_row_count);
    }

    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_switch_side(
    app_pages_sound_t *state,
    app_list_side_t side)
{
    s61_assert(state != NULL);
    s61_assert(state->list.active_side < APP_LIST_SIDE_COUNT);

    if (side >= APP_LIST_SIDE_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    uint8_t target_rows =
        (side == APP_LIST_SIDE_LEFT) ? state->list.left_row_count : state->list.right_row_count;
    if (target_rows == 0u) {
        return APP_SOUND_ERR_EMPTY;
    }

    state->list.active_side = side;
    s61_assert(state->list.active_side == side);
    return APP_SOUND_OK;
}

void app_pages_sound_open_projects(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->project_row_count >= 1u);
    s61_assert(state->project_row_count <= APP_LIST_LEFT_ROWS);

    if (state->active_page == APP_SOUND_PAGE_LIST &&
        state->list.kind == APP_LIST_KIND_PROJECTS &&
        state->list.left_row_count > 0u) {
        return;
    }

    state->active_page = APP_SOUND_PAGE_LIST;
    state->list.kind = APP_LIST_KIND_PROJECTS;
    state->list.active_side = APP_LIST_SIDE_LEFT;
    state->list.tab_index = 0u;
    app_pages_sound_copy_text(state->list.title, sizeof(state->list.title), "PROJECTS");
    app_pages_sound_copy_text(state->list.right_kind, sizeof(state->list.right_kind), "plain");
    state->list.right_row_count = 0u;
    state->list.right_cursor_row = 0u;
    for (uint8_t row = 0u; row < APP_LIST_RIGHT_ROWS; row++) {
        state->list.right_rows[row][0] = '\0';
    }

    const char *row_ptrs[APP_LIST_LEFT_ROWS];
    for (uint8_t row = 0u; row < state->project_row_count; row++) {
        row_ptrs[row] = state->project_rows[row];
    }
    (void)app_pages_sound_set_list_rows(
        state,
        APP_LIST_SIDE_LEFT,
        row_ptrs,
        state->project_row_count,
        state->project_total_count,
        state->project_scroll_offset);
}

void app_pages_sound_set_projects(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count)
{
    s61_assert(state != NULL);
    s61_assert(names != NULL);
    s61_assert(count >= 1u);

    uint8_t bounded = (count > APP_PROJECTS_MAX) ? (uint8_t)APP_PROJECTS_MAX : count;
    state->project_catalog_count = bounded;
    for (uint8_t i = 0u; i < bounded; i++) {
        app_pages_sound_copy_text(
            state->project_catalog[i],
            sizeof(state->project_catalog[i]),
            names[i]);
    }

    uint8_t left_count = (bounded > APP_LIST_LEFT_ROWS) ? (uint8_t)APP_LIST_LEFT_ROWS : bounded;
    state->project_row_count = left_count;
    state->project_total_count = (uint16_t)bounded;
    state->project_scroll_offset = 0u;
    for (uint8_t i = 0u; i < APP_LIST_LEFT_ROWS; i++) {
        if (i < left_count) {
            app_pages_sound_copy_text(
                state->project_rows[i],
                sizeof(state->project_rows[i]),
                state->project_catalog[i]);
        } else {
            state->project_rows[i][0] = '\0';
        }
    }

    if (state->active_page != APP_SOUND_PAGE_LIST ||
        (state->list.kind == APP_LIST_KIND_PROJECTS &&
         state->project_view == APP_PROJECT_VIEW_MAIN)) {
        const char *row_ptrs[APP_LIST_LEFT_ROWS];
        for (uint8_t i = 0u; i < left_count; i++) {
            row_ptrs[i] = state->project_rows[i];
        }
        (void)app_pages_sound_set_list_kind(state, APP_LIST_KIND_PROJECTS);
        (void)app_pages_sound_set_list_rows(
            state, APP_LIST_SIDE_LEFT, row_ptrs, left_count, (uint16_t)bounded, 0u);
    }
}

void app_pages_sound_set_project_demos(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count)
{
    s61_assert(state != NULL);
    s61_assert(count == 0u || names != NULL);

    uint8_t bounded = (count > APP_PROJECT_SUBCATALOG_MAX)
        ? (uint8_t)APP_PROJECT_SUBCATALOG_MAX
        : count;
    state->demo_count = bounded;
    for (uint8_t i = 0u; i < bounded; i++) {
        app_pages_sound_copy_text(
            state->project_demos[i],
            sizeof(state->project_demos[i]),
            names[i]);
    }
    if (state->list.kind == APP_LIST_KIND_PROJECTS &&
        state->project_view == APP_PROJECT_VIEW_DEMOS) {
        app_pages_sound_sync_project_view_list(state);
    }
}

void app_pages_sound_set_project_templates(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count)
{
    s61_assert(state != NULL);
    s61_assert(count == 0u || names != NULL);

    uint8_t bounded = (count > APP_PROJECT_SUBCATALOG_MAX)
        ? (uint8_t)APP_PROJECT_SUBCATALOG_MAX
        : count;
    state->template_count = bounded;
    for (uint8_t i = 0u; i < bounded; i++) {
        app_pages_sound_copy_text(
            state->project_templates[i],
            sizeof(state->project_templates[i]),
            names[i]);
    }
    if (state->list.kind == APP_LIST_KIND_PROJECTS &&
        state->project_view == APP_PROJECT_VIEW_TEMPLATES) {
        app_pages_sound_sync_project_view_list(state);
    }
}

app_sound_status_t app_pages_sound_set_project_view(
    app_pages_sound_t *state,
    app_project_view_t view)
{
    s61_assert(state != NULL);
    s61_assert(state->project_view < APP_PROJECT_VIEW_COUNT);

    if (view >= APP_PROJECT_VIEW_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->project_view = view;
    state->active_page = APP_SOUND_PAGE_LIST;
    state->list.kind = APP_LIST_KIND_PROJECTS;
    state->list.active_side = APP_LIST_SIDE_LEFT;
    app_pages_sound_sync_project_view_list(state);
    s61_assert(state->project_view == view);
    return APP_SOUND_OK;
}

bool app_pages_sound_project_back(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->project_view < APP_PROJECT_VIEW_COUNT);

    if (state->project_view == APP_PROJECT_VIEW_BROWSE) {
        if (state->browse_depth > 0u) {
            state->browse_depth--;
            state->browse_folder_number = state->browse_stack[state->browse_depth];
            state->browse_entry_count = 0u;
            app_pages_sound_sync_project_view_list(state);
            return true;
        }
        state->project_view = APP_PROJECT_VIEW_MAIN;
        app_pages_sound_sync_project_view_list(state);
        return true;
    }
    if (state->project_view == APP_PROJECT_VIEW_MAIN) {
        return false;
    }

    state->project_view = APP_PROJECT_VIEW_MAIN;
    app_pages_sound_sync_project_view_list(state);
    s61_assert(state->project_view == APP_PROJECT_VIEW_MAIN);
    return true;
}

// docs/controls.md, "Projects": "Look on the drives" at the end of the power-on list, reached
// by pushing that row (app_pages_sound_push_project). Requests folder 0 (the drives) the same
// way app_pages_sound_open_projects asks for the power-on list: s61helper.c's per-tick sync
// notices project_view == BROWSE and issues app_backend_request_folder for browse_folder_number.
void app_pages_sound_open_browse(app_pages_sound_t *state)
{
    s61_assert(state != NULL);

    state->project_view = APP_PROJECT_VIEW_BROWSE;
    state->browse_folder_number = 0u;
    state->browse_depth = 0u;
    state->browse_entry_count = 0u;
    state->active_page = APP_SOUND_PAGE_LIST;
    state->list.kind = APP_LIST_KIND_PROJECTS;
    state->list.active_side = APP_LIST_SIDE_LEFT;
    app_pages_sound_sync_project_view_list(state);
}

// A FOLDER_THERE answer (helper/instruments.c tell_folder), parsed by the host into plain rows:
// is_folder[i] tells a sub-folder (folder_numbers[i] is its own walked number, for a later
// descend) from a project file (resolve_folder_path opens it by row position, not by number).
void app_pages_sound_set_browse_entries(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    const bool *is_folder,
    const uint8_t *folder_numbers,
    uint8_t count)
{
    s61_assert(state != NULL);
    s61_assert(count == 0u || (names != NULL && is_folder != NULL && folder_numbers != NULL));

    uint8_t bounded = (count > APP_BROWSE_ENTRIES_MAX) ? (uint8_t)APP_BROWSE_ENTRIES_MAX : count;
    state->browse_entry_count = bounded;
    for (uint8_t i = 0u; i < bounded; i++) {
        app_pages_sound_copy_text(
            state->browse_entries[i], sizeof(state->browse_entries[i]), names[i]);
        state->browse_is_folder[i] = is_folder[i];
        state->browse_folder_numbers[i] = folder_numbers[i];
    }
    if (state->project_view == APP_PROJECT_VIEW_BROWSE) {
        app_pages_sound_sync_project_view_list(state);
    }
}

// docs/controls.md, "Projects": "it shows both numbers, and you choose Go back or Open it
// anyway". Remembers the OPEN_PROJECT arg_a a PROJECT_LARGE answer (helper/instruments.c
// check_project) was about, so push on MEMORY_WARN's row 1 can still send it.
void app_pages_sound_open_memory_warn(app_pages_sound_t *state, uint8_t project_arg)
{
    s61_assert(state != NULL);
    state->memory_warn_project_arg = project_arg;
    (void)app_pages_sound_set_project_view(state, APP_PROJECT_VIEW_MEMORY_WARN);
}

app_sound_status_t app_pages_sound_set_settings_header(
    app_pages_sound_t *state,
    const char *title,
    const char *popup,
    const char *hint)
{
    s61_assert(state != NULL);
    s61_assert(title != NULL);
    s61_assert(popup != NULL);
    s61_assert(hint != NULL);

    app_pages_sound_copy_text(state->settings.title, sizeof(state->settings.title), title);
    app_pages_sound_copy_text(state->settings.popup, sizeof(state->settings.popup), popup);
    app_pages_sound_copy_text(state->settings.hint, sizeof(state->settings.hint), hint);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_settings_tabs(
    app_pages_sound_t *state,
    const char *const *labels,
    uint8_t count,
    uint8_t active_page)
{
    s61_assert(state != NULL);
    s61_assert(count == 0u || labels != NULL);

    if (count > APP_SETTINGS_PAGE_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }
    if (count > 0u && active_page >= count) {
        return APP_SOUND_ERR_RANGE;
    }

    state->settings.page_count = count;
    state->settings.page_index = (count > 0u) ? active_page : 0u;
    for (uint8_t i = 0u; i < APP_SETTINGS_PAGE_COUNT; i++) {
        if (i < count && labels[i] != NULL) {
            app_pages_sound_copy_text(
                state->settings.tab_labels[i],
                sizeof(state->settings.tab_labels[i]),
                labels[i]);
        } else {
            state->settings.tab_labels[i][0] = '\0';
        }
    }
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_settings_page(
    app_pages_sound_t *state,
    uint8_t page_index)
{
    s61_assert(state != NULL);

    uint8_t limit = (state->settings.page_count > 0u)
        ? state->settings.page_count
        : (uint8_t)APP_SETTINGS_PAGE_COUNT;
    if (page_index >= limit) {
        return APP_SOUND_ERR_RANGE;
    }

    state->settings.page_index = page_index;
    s61_assert(state->settings.page_index < APP_SETTINGS_PAGE_COUNT);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_settings_knob(
    app_pages_sound_t *state,
    uint8_t knob_index,
    const char *name,
    const char *value_text,
    uint16_t bar_permille,
    bool is_bipolar)
{
    s61_assert(state != NULL);
    s61_assert(name != NULL);
    s61_assert(value_text != NULL);

    if (knob_index >= APP_SOUND_KNOB_COUNT || bar_permille > APP_SOUND_KNOB_BAR_MAX) {
        return APP_SOUND_ERR_RANGE;
    }

    app_sound_knob_t *knob = &state->settings.knobs[knob_index];
    knob->is_used = (name[0] != '\0');
    knob->is_bipolar = is_bipolar;
    knob->bar_permille = bar_permille;
    app_pages_sound_copy_text(knob->name, sizeof(knob->name), name);
    app_pages_sound_copy_text(knob->value_text, sizeof(knob->value_text), value_text);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_settings_focus(
    app_pages_sound_t *state,
    uint8_t knob_index)
{
    s61_assert(state != NULL);

    if (knob_index != APP_SOUND_FOCUS_NONE && knob_index >= APP_SOUND_KNOB_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->settings.encoder_knob = knob_index;
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_matrix_header(
    app_pages_sound_t *state,
    const char *title,
    const char *popup,
    uint16_t first_index,
    uint16_t total_count)
{
    s61_assert(state != NULL);
    s61_assert(title != NULL);
    s61_assert(popup != NULL);

    app_pages_sound_copy_text(state->matrix.title, sizeof(state->matrix.title), title);
    app_pages_sound_copy_text(state->matrix.popup, sizeof(state->matrix.popup), popup);
    state->matrix.first_index = first_index;
    state->matrix.total_count = total_count;
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_matrix_row(
    app_pages_sound_t *state,
    uint8_t row_index,
    uint8_t point_number,
    const char *amount,
    const char *source,
    const char *destination)
{
    s61_assert(state != NULL);
    s61_assert(amount != NULL);
    s61_assert(source != NULL);
    s61_assert(destination != NULL);

    if (row_index >= APP_MATRIX_VISIBLE_ROWS) {
        return APP_SOUND_ERR_RANGE;
    }

    app_matrix_row_t *row = &state->matrix.rows[row_index];
    row->is_used = (source[0] != '\0' || destination[0] != '\0');
    row->point_number = point_number;
    app_pages_sound_copy_text(row->amount, sizeof(row->amount), amount);
    app_pages_sound_copy_text(row->source, sizeof(row->source), source);
    app_pages_sound_copy_text(row->destination, sizeof(row->destination), destination);

    uint8_t used = 0u;
    for (uint8_t i = 0u; i < APP_MATRIX_VISIBLE_ROWS; i++) {
        if (state->matrix.rows[i].is_used) {
            used = (uint8_t)(i + 1u);
        }
    }
    state->matrix.row_count = used;
    if (used == 0u) {
        state->matrix.cursor_row = 0u;
    } else if (state->matrix.cursor_row >= used) {
        state->matrix.cursor_row = (uint8_t)(used - 1u);
    }
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_matrix_field(
    app_pages_sound_t *state,
    uint8_t field_index,
    const char *name,
    const char *value)
{
    s61_assert(state != NULL);
    s61_assert(name != NULL);
    s61_assert(value != NULL);

    if (field_index >= APP_MATRIX_FIELD_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    app_pages_sound_copy_text(
        state->matrix.field_names[field_index],
        sizeof(state->matrix.field_names[field_index]),
        name);
    app_pages_sound_copy_text(
        state->matrix.field_values[field_index],
        sizeof(state->matrix.field_values[field_index]),
        value);
    return APP_SOUND_OK;
}

// Opens or closes the chooser for the field in focus: the list of sources, targets, or shapers
// that docs/controls.md describes under "Mod matrix". Entering it drops any stale S_CHOICE_NOW
// from a previous chooser; the caller repopulates rows with app_pages_sound_set_matrix_choice_row.
app_sound_status_t app_pages_sound_set_matrix_choosing(
    app_pages_sound_t *state,
    bool choosing)
{
    s61_assert(state != NULL);

    state->matrix.choosing = choosing;
    if (choosing) {
        state->matrix.in_fields = true;
        state->matrix.active_row = APP_SOUND_FOCUS_NONE;
    }
    s61_assert(state->matrix.choosing == choosing);
    return APP_SOUND_OK;
}

// One row of the chooser's plain-text list (not a point): reuses the row slots that
// app_pages_sound_set_matrix_row fills with "point|amount|source|destination" otherwise.
app_sound_status_t app_pages_sound_set_matrix_choice_row(
    app_pages_sound_t *state,
    uint8_t row_index,
    const char *label)
{
    s61_assert(state != NULL);
    s61_assert(label != NULL);

    if (row_index >= APP_MATRIX_VISIBLE_ROWS) {
        return APP_SOUND_ERR_RANGE;
    }

    app_matrix_row_t *row = &state->matrix.rows[row_index];
    row->is_used = (label[0] != '\0');
    row->point_number = 0u;
    row->amount[0] = '\0';
    row->destination[0] = '\0';
    app_pages_sound_copy_text(row->source, sizeof(row->source), label);

    uint8_t used = 0u;
    for (uint8_t i = 0u; i < APP_MATRIX_VISIBLE_ROWS; i++) {
        if (state->matrix.rows[i].is_used) {
            used = (uint8_t)(i + 1u);
        }
    }
    state->matrix.row_count = used;
    if (used == 0u) {
        state->matrix.cursor_row = 0u;
    } else if (state->matrix.cursor_row >= used) {
        state->matrix.cursor_row = (uint8_t)(used - 1u);
    }
    return APP_SOUND_OK;
}

// S_CHOICE_NOW: the chooser row whose value is already in use for the field, or NONE.
app_sound_status_t app_pages_sound_set_matrix_active_row(
    app_pages_sound_t *state,
    uint8_t row_index)
{
    s61_assert(state != NULL);

    if (row_index != APP_SOUND_FOCUS_NONE && row_index >= APP_MATRIX_VISIBLE_ROWS) {
        return APP_SOUND_ERR_RANGE;
    }

    state->matrix.active_row = row_index;
    return APP_SOUND_OK;
}

bool app_pages_sound_matrix_back(app_pages_sound_t *state)
{
    s61_assert(state != NULL);

    if (state->matrix.choosing) {
        state->matrix.choosing = false;
        return true;
    }
    if (state->matrix.in_fields) {
        state->matrix.in_fields = false;
        return true;
    }
    return false;
}

void app_pages_sound_letters_open(
    app_pages_sound_t *state,
    const char *title,
    const char *initial_text)
{
    s61_assert(state != NULL);
    s61_assert(title != NULL);
    s61_assert(initial_text != NULL);

    state->active_page = APP_SOUND_PAGE_LETTERS;
    state->letters.row_index = 0u;
    state->letters.col_index = 0u;
    app_pages_sound_copy_text(state->letters.title, sizeof(state->letters.title), title);
    app_pages_sound_copy_text(
        state->letters.target_name,
        sizeof(state->letters.target_name),
        initial_text);
    app_pages_sound_copy_text(
        state->letters.text,
        (size_t)APP_LETTERS_TEXT_MAX + 1u,
        initial_text);
    state->letters.text_len = (uint8_t)strlen(state->letters.text);
    app_pages_sound_copy_text(
        state->letters.hint,
        sizeof(state->letters.hint),
        "F1 clear, F7 cancel, F8 done.");
    s61_assert(state->letters.text_len <= APP_LETTERS_TEXT_MAX);
}

app_sound_status_t app_pages_sound_letters_move_row(
    app_pages_sound_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->letters.row_index < APP_LETTERS_ROW_COUNT);

    int32_t next_row = (int32_t)state->letters.row_index + (int32_t)delta;
    if (next_row < 0) {
        next_row = 0;
    } else if (next_row >= (int32_t)APP_LETTERS_ROW_COUNT) {
        next_row = (int32_t)APP_LETTERS_ROW_COUNT - 1;
    }
    state->letters.row_index = (uint8_t)next_row;

    size_t row_len = strlen(g_letter_rows[state->letters.row_index]);
    s61_assert(row_len > 0u);
    if ((size_t)state->letters.col_index >= row_len) {
        state->letters.col_index = (uint8_t)(row_len - 1u);
    }
    return APP_SOUND_OK;
}

bool app_pages_sound_letters_backspace(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->letters.text_len <= APP_LETTERS_TEXT_MAX);

    if (state->letters.text_len == 0u) {
        return false;
    }
    state->letters.text_len--;
    state->letters.text[state->letters.text_len] = '\0';
    return true;
}

// F1 CLEAR: empties the typed text in one step, as the Letters page's own hint promises.
bool app_pages_sound_letters_clear(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->letters.text_len <= APP_LETTERS_TEXT_MAX);

    if (state->letters.text_len == 0u) {
        return false;
    }
    state->letters.text_len = 0u;
    state->letters.text[0] = '\0';
    return true;
}

bool app_pages_sound_letters_space(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->letters.text_len <= APP_LETTERS_TEXT_MAX);

    if (state->letters.text_len >= APP_LETTERS_TEXT_MAX) {
        return false;
    }
    state->letters.text[state->letters.text_len] = ' ';
    state->letters.text_len++;
    state->letters.text[state->letters.text_len] = '\0';
    return true;
}

bool app_pages_sound_letters_append_selected(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->letters.row_index < APP_LETTERS_ROW_COUNT);
    s61_assert(state->letters.text_len <= APP_LETTERS_TEXT_MAX);

    if (state->letters.text_len >= APP_LETTERS_TEXT_MAX) {
        return false;
    }
    const char *row = g_letter_rows[state->letters.row_index];
    size_t row_len = strlen(row);
    s61_assert(row_len > 0u);
    uint8_t col = ((size_t)state->letters.col_index < row_len)
        ? state->letters.col_index
        : (uint8_t)(row_len - 1u);
    state->letters.text[state->letters.text_len] = row[col];
    state->letters.text_len++;
    state->letters.text[state->letters.text_len] = '\0';
    return true;
}

static void app_pages_sound_turn_letters(app_sound_letters_t *letters, int8_t delta)
{
    s61_assert(letters != NULL);
    s61_assert(letters->row_index < APP_LETTERS_ROW_COUNT);

    int32_t row = (int32_t)letters->row_index;
    int32_t col = (int32_t)letters->col_index + (int32_t)delta;
    while (col < 0 && row > 0) {
        row--;
        col += (int32_t)strlen(g_letter_rows[row]);
    }
    while (row < (int32_t)(APP_LETTERS_ROW_COUNT - 1u)) {
        int32_t cur_len = (int32_t)strlen(g_letter_rows[row]);
        if (col < cur_len) {
            break;
        }
        col -= cur_len;
        row++;
    }
    int32_t final_len = (int32_t)strlen(g_letter_rows[row]);
    s61_assert(final_len > 0);
    if (col < 0) {
        col = 0;
    } else if (col >= final_len) {
        col = final_len - 1;
    }
    letters->row_index = (uint8_t)row;
    letters->col_index = (uint8_t)col;
}

static uint8_t app_pages_sound_clamp_step(uint8_t current, int8_t delta, uint8_t count)
{
    s61_assert(count > 0u);
    int32_t next = (int32_t)current + (int32_t)delta;
    if (next < 0) {
        return 0u;
    }
    if (next >= (int32_t)count) {
        return (uint8_t)(count - 1u);
    }
    return (uint8_t)next;
}

app_sound_status_t app_pages_sound_encoder_turn(
    app_pages_sound_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->active_page < APP_SOUND_PAGE_COUNT);

    if (delta == 0) {
        return APP_SOUND_OK;
    }
    if (state->active_page == APP_SOUND_PAGE_EFFECTS) {
        uint8_t next = app_pages_sound_clamp_step(
            state->selected_slot_index, delta, APP_FX_SLOT_COUNT);
        return app_pages_sound_select_slot(state, next);
    }
    if (state->active_page == APP_SOUND_PAGE_LIST) {
        return app_pages_sound_scroll_list(state, delta);
    }
    if (state->active_page == APP_SOUND_PAGE_SETTINGS) {
        uint8_t cur = (state->settings.encoder_knob == APP_SOUND_FOCUS_NONE)
            ? 0u
            : state->settings.encoder_knob;
        uint8_t next = app_pages_sound_clamp_step(cur, delta, APP_SOUND_KNOB_COUNT);
        return app_pages_sound_set_settings_focus(state, next);
    }
    if (state->active_page == APP_SOUND_PAGE_MATRIX) {
        // Turn moves through the fields of the framed point, unless a chooser is open over
        // them: then, as over the points themselves, it moves through the rows shown.
        if (state->matrix.in_fields && !state->matrix.choosing) {
            state->matrix.field_index = app_pages_sound_clamp_step(
                state->matrix.field_index, delta, APP_MATRIX_FIELD_COUNT);
            return APP_SOUND_OK;
        }
        if (state->matrix.row_count == 0u) {
            return APP_SOUND_ERR_EMPTY;
        }
        state->matrix.cursor_row = app_pages_sound_clamp_step(
            state->matrix.cursor_row, delta, state->matrix.row_count);
        return APP_SOUND_OK;
    }
    if (state->active_page == APP_SOUND_PAGE_LETTERS) {
        app_pages_sound_turn_letters(&state->letters, delta);
        return APP_SOUND_OK;
    }

    uint8_t focus = (state->focus_knob_index == APP_SOUND_FOCUS_NONE)
        ? 0u
        : state->focus_knob_index;
    uint8_t next_focus = app_pages_sound_clamp_step(focus, delta, APP_SOUND_KNOB_COUNT);
    return app_pages_sound_set_knob_focus(state, next_focus);
}

// A folder row (descend, by its own walked number) or a project-file row (resolve_folder_path's
// same 1-based row order, offset past the real projects.lua rows app_backend_parse_projects_lua
// already flattened ahead of it: project_catalog_count - 1 for "Empty project", + 1 for this row).
static bool app_pages_sound_push_browse_row(
    app_pages_sound_t *state,
    uint32_t abs_idx,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out)
{
    s61_assert(state != NULL);
    if (abs_idx >= (uint32_t)state->browse_entry_count) {
        return false;
    }
    uint16_t idx = (uint16_t)abs_idx;
    if (state->browse_is_folder[idx]) {
        if (state->browse_depth < APP_BROWSE_DEPTH_MAX) {
            state->browse_stack[state->browse_depth] = state->browse_folder_number;
            state->browse_depth++;
        }
        state->browse_folder_number = state->browse_folder_numbers[idx];
        state->browse_entry_count = 0u;
        app_pages_sound_sync_project_view_list(state);
        return false;
    }
    uint32_t lua_index = (uint32_t)state->project_catalog_count + (uint32_t)idx;
    *rpc_op_out = APP_SOUND_RPC_OP_OPEN_PROJECT;
    *rpc_arg_a_out = (lua_index > 255u) ? 255u : (uint8_t)lua_index;
    *rpc_arg_b_out = state->list.left_cursor_row;
    return true;
}

static bool app_pages_sound_push_project(
    app_pages_sound_t *state,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out)
{
    s61_assert(state != NULL);
    const app_sound_list_t *list = &state->list;
    uint32_t abs_idx = (uint32_t)list->scroll_offset + (uint32_t)list->left_cursor_row;
    if (state->project_view == APP_PROJECT_VIEW_BROWSE) {
        return app_pages_sound_push_browse_row(
            state, abs_idx, rpc_op_out, rpc_arg_a_out, rpc_arg_b_out);
    }
    if (list->left_row_count == 0u) {
        return false;
    }
    if (state->project_view == APP_PROJECT_VIEW_CONFIRM_NEW) {
        if (abs_idx == 1u) {
            *rpc_op_out = APP_SOUND_RPC_OP_SAVE_VERSION;
            return true;
        }
        if (abs_idx == 2u) {
            *rpc_op_out = APP_SOUND_RPC_OP_EMPTY_PROJECT;
            return true;
        }
        (void)app_pages_sound_project_back(state);
        return false;
    }
    if (state->project_view == APP_PROJECT_VIEW_MEMORY_WARN) {
        if (abs_idx == 1u) {
            *rpc_op_out = APP_SOUND_RPC_OP_OPEN_PROJECT;
            *rpc_arg_a_out = state->memory_warn_project_arg;
            return true;
        }
        (void)app_pages_sound_project_back(state);
        return false;
    }
    if (state->project_view == APP_PROJECT_VIEW_MAIN && abs_idx == 0u) {
        *rpc_op_out = APP_SOUND_RPC_OP_EMPTY_PROJECT;
        return true;
    }
    if (state->project_view == APP_PROJECT_VIEW_MAIN &&
        list->total_item_count == (uint16_t)state->project_catalog_count &&
        abs_idx == (uint32_t)state->project_catalog_count) {
        app_pages_sound_open_browse(state);
        return false;
    }
    *rpc_op_out = APP_SOUND_RPC_OP_OPEN_PROJECT;
    *rpc_arg_a_out = (abs_idx > 255u) ? 255u : (uint8_t)abs_idx;
    *rpc_arg_b_out = list->left_cursor_row;
    return true;
}

bool app_pages_sound_encoder_push(
    app_pages_sound_t *state,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out)
{
    s61_assert(state != NULL);
    s61_assert(rpc_op_out != NULL);
    s61_assert(rpc_arg_a_out != NULL);
    s61_assert(rpc_arg_b_out != NULL);
    s61_assert(state->active_page < APP_SOUND_PAGE_COUNT);

    *rpc_op_out = 0u;
    *rpc_arg_a_out = 0u;
    *rpc_arg_b_out = 0u;

    if (state->active_page == APP_SOUND_PAGE_EFFECTS) {
        *rpc_op_out = APP_SOUND_RPC_OP_SELECT_ITEM;
        *rpc_arg_a_out = state->selected_slot_index;
        return true;
    }
    if (state->active_page == APP_SOUND_PAGE_SETTINGS) {
        *rpc_op_out = APP_SOUND_RPC_OP_SELECT_ITEM;
        *rpc_arg_a_out = state->settings.page_index;
        *rpc_arg_b_out = (state->settings.encoder_knob < APP_SOUND_KNOB_COUNT)
            ? state->settings.encoder_knob
            : 0u;
        return true;
    }
    if (state->active_page == APP_SOUND_PAGE_MATRIX) {
        if (!state->matrix.in_fields) {
            if (state->matrix.row_count == 0u) {
                return false;
            }
            state->matrix.in_fields = true;
            state->matrix.field_index = 0u;
            return false;
        }
        // Push on a field asks the caller to open its chooser; push on a chooser row asks it
        // to apply the marked source, target, or shaper, and closes the chooser either way.
        *rpc_op_out = APP_SOUND_RPC_OP_SELECT_ITEM;
        *rpc_arg_a_out = state->matrix.cursor_row;
        *rpc_arg_b_out = state->matrix.field_index;
        state->matrix.choosing = false;
        return true;
    }
    if (state->active_page == APP_SOUND_PAGE_LETTERS) {
        (void)app_pages_sound_letters_append_selected(state);
        return false;
    }
    if (state->active_page != APP_SOUND_PAGE_LIST) {
        return false;
    }

    const app_sound_list_t *list = &state->list;
    if (list->kind == APP_LIST_KIND_PROJECTS) {
        return app_pages_sound_push_project(state, rpc_op_out, rpc_arg_a_out, rpc_arg_b_out);
    }

    uint8_t row_count =
        (list->active_side == APP_LIST_SIDE_LEFT) ? list->left_row_count : list->right_row_count;
    if (row_count == 0u) {
        return false;
    }
    uint8_t cursor = (list->active_side == APP_LIST_SIDE_LEFT)
        ? list->left_cursor_row
        : list->right_cursor_row;
    *rpc_op_out = APP_SOUND_RPC_OP_SELECT_ITEM;
    *rpc_arg_a_out = (uint8_t)list->kind;
    *rpc_arg_b_out = cursor;
    return true;
}

// docs/controls.md, "Effects": knobs 1/3/5/7 show each of the 4 slots' preset, knobs 2/4/6/8
// its on/off state. The bypass knobs are wired here; the preset knobs ("loads when you stop
// turning") are not, because nothing yet picks which preset to write into next.xfx once
// FX_PRESET's NOW/NEXT round trip runs (see docs/development.md). The Track page's own
// Effects knob row (app_controller.c, knob_show_effects) calls this too, mirroring this flow.
bool app_pages_sound_fx_knob_turn(
    const app_pages_sound_t *state,
    uint8_t knob_index,
    int8_t delta,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out)
{
    s61_assert(state != NULL);
    s61_assert(rpc_op_out != NULL);
    s61_assert(rpc_arg_a_out != NULL);
    s61_assert(rpc_arg_b_out != NULL);

    if (knob_index >= APP_SOUND_KNOB_COUNT || delta == 0) {
        return false;
    }
    bool is_bypass_knob = (knob_index % 2u) == 1u;
    if (!is_bypass_knob) {
        return false;
    }

    uint8_t slot_index = (uint8_t)(knob_index / 2u);
    s61_assert(slot_index < APP_FX_SLOT_COUNT);
    bool next_enabled = !state->fx_slots[slot_index].is_enabled;

    *rpc_op_out = APP_SOUND_RPC_OP_FX_BYPASS;
    *rpc_arg_a_out = slot_index;
    *rpc_arg_b_out = next_enabled ? 1u : 0u;
    return true;
}

app_sound_status_t app_pages_sound_set_knob(
    app_pages_sound_t *state,
    uint8_t knob_index,
    const char *name,
    const char *value_text,
    uint16_t bar_permille,
    bool is_bipolar)
{
    s61_assert(state != NULL);
    s61_assert(name != NULL);
    s61_assert(value_text != NULL);

    if (knob_index >= APP_SOUND_KNOB_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }
    if (bar_permille > APP_SOUND_KNOB_BAR_MAX) {
        return APP_SOUND_ERR_RANGE;
    }

    app_sound_knob_t *knob = &state->knobs[knob_index];
    knob->is_used = (name[0] != '\0');
    knob->is_bipolar = is_bipolar;
    knob->bar_permille = bar_permille;
    app_pages_sound_copy_text(knob->name, sizeof(knob->name), name);
    app_pages_sound_copy_text(knob->value_text, sizeof(knob->value_text), value_text);

    s61_assert(knob->bar_permille <= APP_SOUND_KNOB_BAR_MAX);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_set_knob_focus(
    app_pages_sound_t *state,
    uint8_t knob_index)
{
    s61_assert(state != NULL);

    if (knob_index != APP_SOUND_FOCUS_NONE && knob_index >= APP_SOUND_KNOB_COUNT) {
        return APP_SOUND_ERR_RANGE;
    }

    state->focus_knob_index = knob_index;
    s61_assert(
        state->focus_knob_index == APP_SOUND_FOCUS_NONE
        || state->focus_knob_index < APP_SOUND_KNOB_COUNT);
    return APP_SOUND_OK;
}

void app_pages_sound_render_slots(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);
    s61_assert(state->active_page < APP_SOUND_PAGE_COUNT);

    if (state->active_page == APP_SOUND_PAGE_EFFECTS) {
        app_pages_sound_render_effects(state, sink, sink_ctx);
    } else if (state->active_page == APP_SOUND_PAGE_LIST) {
        app_pages_sound_render_list(state, sink, sink_ctx);
    } else if (state->active_page == APP_SOUND_PAGE_SETTINGS) {
        app_pages_sound_render_settings(state, sink, sink_ctx);
    } else if (state->active_page == APP_SOUND_PAGE_MATRIX) {
        app_pages_sound_render_matrix(state, sink, sink_ctx);
    } else if (state->active_page == APP_SOUND_PAGE_LETTERS) {
        app_pages_sound_render_letters(state, sink, sink_ctx);
    } else {
        app_pages_sound_render_knobs(state, sink, sink_ctx);
    }
}

static void app_pages_sound_copy_text(char *target, size_t target_cap, const char *source)
{
    s61_assert(target != NULL);
    s61_assert(target_cap > 0u);
    s61_assert(source != NULL);

    size_t source_len = strlen(source);
    size_t copy_len = (source_len < target_cap - 1u) ? source_len : (target_cap - 1u);
    if (copy_len > 0u) {
        (void)memcpy(target, source, copy_len);
    }
    target[copy_len] = '\0';

    s61_assert(target[copy_len] == '\0');
}

static void app_pages_sound_cache_projects(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->list.left_row_count >= 1u);
    s61_assert(state->list.left_row_count <= APP_LIST_LEFT_ROWS);

    state->project_row_count = state->list.left_row_count;
    state->project_total_count = state->list.total_item_count;
    state->project_scroll_offset = state->list.scroll_offset;
    for (uint8_t row = 0u; row < APP_LIST_LEFT_ROWS; row++) {
        if (row < state->project_row_count) {
            app_pages_sound_copy_text(
                state->project_rows[row],
                sizeof(state->project_rows[row]),
                state->list.left_rows[row]);
        } else {
            state->project_rows[row][0] = '\0';
        }
    }
}

static void app_pages_sound_update_scrollbar(app_sound_list_t *list)
{
    s61_assert(list != NULL);
    s61_assert(list->left_row_count <= APP_LIST_LEFT_ROWS);

    if (list->left_row_count == 0u || list->total_item_count <= APP_LIST_LEFT_ROWS) {
        list->scroll_offset = 0u;
        list->scrollbar_top_px = 0u;
        list->scrollbar_height_px = 0u;
        return;
    }

    uint16_t offset_max = (uint16_t)(list->total_item_count - APP_LIST_LEFT_ROWS);
    if (list->scroll_offset > offset_max) {
        list->scroll_offset = offset_max;
    }

    uint32_t height_px =
        ((uint32_t)APP_LIST_SCROLLBAR_PX_MAX * (uint32_t)APP_LIST_LEFT_ROWS)
        / (uint32_t)list->total_item_count;
    if (height_px < APP_LIST_SCROLLBAR_MIN_PX) {
        height_px = APP_LIST_SCROLLBAR_MIN_PX;
    } else if (height_px > APP_LIST_SCROLLBAR_PX_MAX) {
        height_px = APP_LIST_SCROLLBAR_PX_MAX;
    }

    uint32_t travel_px = (uint32_t)APP_LIST_SCROLLBAR_PX_MAX - height_px;
    uint32_t top_px = (travel_px * (uint32_t)list->scroll_offset) / (uint32_t)offset_max;

    list->scrollbar_top_px = (uint8_t)top_px;
    list->scrollbar_height_px = (uint8_t)height_px;

    s61_assert(list->scrollbar_top_px <= APP_LIST_SCROLLBAR_PX_MAX);
    s61_assert(list->scrollbar_height_px <= APP_LIST_SCROLLBAR_PX_MAX);
    s61_assert(
        (uint16_t)list->scrollbar_top_px + (uint16_t)list->scrollbar_height_px
        <= APP_LIST_SCROLLBAR_PX_MAX);
}

static const char *app_pages_sound_list_page_name(app_list_kind_t kind)
{
    s61_assert(kind < APP_LIST_KIND_COUNT);

    static const char *const names[APP_LIST_KIND_COUNT] = {
        "fxlist",
        "plugins",
        "keygroups",
        "kits",
        "tools"
    };
    const char *name = names[kind];
    s61_assert(name != NULL);
    return name;
}

static void app_pages_sound_render_effects(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);
    s61_assert(state->selected_slot_index < APP_FX_SLOT_COUNT);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    sink(sink_ctx, S_PAGE, "effects");

    for (uint8_t slot_idx = 0u; slot_idx < APP_FX_SLOT_COUNT; slot_idx++) {
        const app_fx_slot_t *slot = &state->fx_slots[slot_idx];
        sink(sink_ctx, (uint16_t)(S_FX_NAME + slot_idx), slot->is_used ? slot->effect_name : "");

        for (uint8_t preset_pos = 0u; preset_pos < APP_FX_PRESET_LABEL_COUNT; preset_pos++) {
            uint16_t preset_slot = (uint16_t)(
                S_FX_PRESET + (slot_idx * APP_FX_PRESET_LABEL_COUNT) + preset_pos);
            sink(sink_ctx, preset_slot, slot->is_used ? slot->preset_labels[preset_pos] : "");
        }

        if (slot->is_used && slot->preset_count > 0u) {
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)(slot->preset_index + 1u));
            sink(sink_ctx, (uint16_t)(S_FX_NUMBER + slot_idx), text_buf);
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)slot->preset_count);
            sink(sink_ctx, (uint16_t)(S_FX_COUNT + slot_idx), text_buf);
        } else {
            sink(sink_ctx, (uint16_t)(S_FX_NUMBER + slot_idx), "");
            sink(sink_ctx, (uint16_t)(S_FX_COUNT + slot_idx), "");
        }

        sink(sink_ctx, (uint16_t)(S_FX_ON + slot_idx), slot->is_enabled ? "1" : "0");
    }

    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)state->selected_slot_index);
    sink(sink_ctx, S_FX_SLOT, text_buf);
    sink(sink_ctx, S_FX_ALL, state->bypass_all ? "0" : "1");
}

static uint16_t app_pages_sound_project_view_total(const app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->project_view < APP_PROJECT_VIEW_COUNT);

    if (state->project_view == APP_PROJECT_VIEW_DEMOS) {
        return (uint16_t)state->demo_count;
    }
    if (state->project_view == APP_PROJECT_VIEW_TEMPLATES) {
        return (uint16_t)state->template_count;
    }
    if (state->project_view == APP_PROJECT_VIEW_CONFIRM_NEW) {
        return 3u;
    }
    if (state->project_view == APP_PROJECT_VIEW_MEMORY_WARN) {
        return 2u;
    }
    if (state->project_view == APP_PROJECT_VIEW_BROWSE) {
        return (uint16_t)state->browse_entry_count;
    }
    // MAIN: the catalog plus its trailing "Look on the drives" row, but only once
    // app_pages_sound_set_projects (or a scroll since) set list.total_item_count to match: some
    // other path (e.g. a test's raw MSG_STATE_LIST) may have populated kind == PROJECTS from the
    // wire instead, with its own unrelated total_item_count, and must keep showing exactly that.
    if (state->project_catalog_count > 0u &&
        state->list.total_item_count == (uint16_t)state->project_catalog_count) {
        return (uint16_t)(state->project_catalog_count + 1u);
    }
    return (uint16_t)state->list.left_row_count;
}

static const char *app_pages_sound_project_view_label(
    const app_pages_sound_t *state,
    uint16_t index)
{
    s61_assert(state != NULL);
    s61_assert(state->project_view < APP_PROJECT_VIEW_COUNT);

    if (state->project_view == APP_PROJECT_VIEW_DEMOS) {
        return (index < state->demo_count) ? state->project_demos[index] : "";
    }
    if (state->project_view == APP_PROJECT_VIEW_TEMPLATES) {
        return (index < state->template_count) ? state->project_templates[index] : "";
    }
    if (state->project_view == APP_PROJECT_VIEW_CONFIRM_NEW) {
        if (index == 0u) {
            return "Keep this project";
        }
        if (index == 1u) {
            return "Save new version first...";
        }
        return (index == 2u) ? "New project" : "";
    }
    if (state->project_view == APP_PROJECT_VIEW_MEMORY_WARN) {
        if (index == 0u) {
            return "Go back";
        }
        return (index == 1u) ? "Open it anyway" : "";
    }
    if (state->project_view == APP_PROJECT_VIEW_BROWSE) {
        return (index < state->browse_entry_count) ? state->browse_entries[index] : "";
    }
    bool use_catalog = (state->project_catalog_count > 0u &&
                        state->list.total_item_count == (uint16_t)state->project_catalog_count);
    if (use_catalog) {
        if (index == (uint16_t)state->project_catalog_count) {
            return "Look on the drives";
        }
        return (index < state->project_catalog_count) ? state->project_catalog[index] : "";
    }
    return (index < state->list.left_row_count) ? state->list.left_rows[index] : "";
}

static void app_pages_sound_sync_project_view_list(app_pages_sound_t *state)
{
    s61_assert(state != NULL);
    app_sound_list_t *list = &state->list;
    uint16_t total = 0u;
    if (state->project_view == APP_PROJECT_VIEW_MAIN) {
        // total() includes MAIN's trailing "Look on the drives" row; list.total_item_count
        // does not, so that it keeps matching project_catalog_count for the guard
        // app_pages_sound_project_view_total/_label/push_project/scroll_list all share (and so
        // that the project_view_label calls in the loop below see the guard already correct).
        total = (uint16_t)(state->project_catalog_count + 1u);
        list->total_item_count = (uint16_t)state->project_catalog_count;
    } else if (state->project_view == APP_PROJECT_VIEW_DEMOS) {
        total = (uint16_t)state->demo_count;
        list->total_item_count = total;
    } else if (state->project_view == APP_PROJECT_VIEW_TEMPLATES) {
        total = (uint16_t)state->template_count;
        list->total_item_count = total;
    } else if (state->project_view == APP_PROJECT_VIEW_CONFIRM_NEW) {
        total = 3u;
        list->total_item_count = total;
    } else if (state->project_view == APP_PROJECT_VIEW_BROWSE) {
        total = (uint16_t)state->browse_entry_count;
        list->total_item_count = total;
    } else {
        total = 2u;
        list->total_item_count = total;
    }

    uint8_t visible = (total > APP_LIST_LEFT_ROWS) ? (uint8_t)APP_LIST_LEFT_ROWS : (uint8_t)total;
    list->left_row_count = visible;
    list->scroll_offset = 0u;
    list->left_cursor_row = 0u;
    for (uint8_t row = 0u; row < APP_LIST_LEFT_ROWS; row++) {
        if (row < visible) {
            app_pages_sound_copy_text(
                list->left_rows[row],
                sizeof(list->left_rows[row]),
                app_pages_sound_project_view_label(state, row));
        } else {
            list->left_rows[row][0] = '\0';
        }
    }
    app_pages_sound_update_scrollbar(list);
}

static void app_pages_sound_project_view_meta(
    app_project_view_t view,
    uint8_t cursor_row,
    const char **title_out,
    const char **hint_out,
    const char **button_out)
{
    s61_assert(view < APP_PROJECT_VIEW_COUNT);
    s61_assert(title_out != NULL);
    s61_assert(hint_out != NULL);
    s61_assert(button_out != NULL);

    if (view == APP_PROJECT_VIEW_DEMOS) {
        *title_out = "Demos";
        *hint_out = "Push encoder to open demo.";
        *button_out = "OPEN";
    } else if (view == APP_PROJECT_VIEW_TEMPLATES) {
        *title_out = "Templates";
        *hint_out = "Push encoder to open template.";
        *button_out = "OPEN";
    } else if (view == APP_PROJECT_VIEW_CONFIRM_NEW) {
        *title_out = "New project?";
        if (cursor_row == 0u) {
            *hint_out = "Nothing changes.";
            *button_out = "BACK";
        } else if (cursor_row == 1u) {
            *hint_out = "Then come back here for the new project.";
            *button_out = "OPEN";
        } else {
            *hint_out = "One drum track, no sounds. Unsaved work is";
            *button_out = "START";
        }
    } else if (view == APP_PROJECT_VIEW_MEMORY_WARN) {
        *title_out = "Low Memory";
        if (cursor_row == 0u) {
            *hint_out = "Project may exceed available RAM.";
            *button_out = "BACK";
        } else {
            *hint_out = "The MPC may run out of memory.";
            *button_out = "OPEN";
        }
    } else if (view == APP_PROJECT_VIEW_BROWSE) {
        *title_out = "Drives";
        *hint_out = "Push to open a folder or project. Tilt left to go back.";
        *button_out = "OPEN";
    } else {
        *title_out = "Open";
        *hint_out = "Push encoder to open project.";
        *button_out = "OPEN";
    }
}

static void app_pages_sound_render_projects(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_sound_list_t *list = &state->list;
    uint16_t total = app_pages_sound_project_view_total(state);
    uint16_t visible = (total > APP_PROJECT_VISIBLE_ROWS) ? APP_PROJECT_VISIBLE_ROWS : total;
    uint16_t scroll = (total > APP_PROJECT_VISIBLE_ROWS) ? list->scroll_offset : 0u;
    if (scroll + visible > total) {
        scroll = (total > visible) ? (uint16_t)(total - visible) : 0u;
    }

    const char *title_prefix = "Open";
    const char *default_hint = "Push encoder to open project.";
    const char *button_label = "OPEN";
    app_pages_sound_project_view_meta(
        state->project_view,
        list->left_cursor_row,
        &title_prefix,
        &default_hint,
        &button_label);

    sink(sink_ctx, S_PAGE, "tools");
    sink(sink_ctx, S_NAME, "Project");
    if (total > APP_PROJECT_VISIBLE_ROWS) {
        uint32_t pick_one = (uint32_t)scroll + (uint32_t)list->left_cursor_row + 1u;
        (void)snprintf(
            text_buf, sizeof(text_buf), "%s, %u of %u",
            title_prefix, (unsigned)pick_one, (unsigned)total);
        sink(sink_ctx, S_TITLE, text_buf);
    } else {
        sink(sink_ctx, S_TITLE, title_prefix);
    }

    for (uint8_t row = 0u; row < APP_PROJECT_VISIBLE_ROWS; row++) {
        const char *label = (row < visible)
            ? app_pages_sound_project_view_label(state, (uint16_t)(scroll + row))
            : "";
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), label);
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    if (visible > 0u && list->left_cursor_row < visible) {
        const char *cur = app_pages_sound_project_view_label(
            state, (uint16_t)(scroll + list->left_cursor_row));
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)list->left_cursor_row);
        sink(sink_ctx, S_CHOICE_PICK, text_buf);
        sink(sink_ctx, S_POPUP, cur);
    } else {
        sink(sink_ctx, S_CHOICE_PICK, "");
        sink(sink_ctx, S_POPUP, "");
    }
    for (uint8_t i = 0u; i < 2u; i++) {
        sink(sink_ctx, (uint16_t)(S_OPTION + i), "");
        sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + i), "");
    }
    bool is_empty_row = (state->project_view == APP_PROJECT_VIEW_MAIN &&
                         scroll == 0u && list->left_cursor_row == 0u);
    sink(sink_ctx, S_HINT, is_empty_row ? "One drum track, no sounds." : default_hint);
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
    sink(sink_ctx, S_BUTTON, button_label);
}

static void app_pages_sound_render_list(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    if (state->list.kind == APP_LIST_KIND_PROJECTS) {
        app_pages_sound_render_projects(state, sink, sink_ctx);
        return;
    }

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_sound_list_t *list = &state->list;

    sink(sink_ctx, S_PAGE, app_pages_sound_list_page_name(list->kind));
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)list->tab_index);
    sink(sink_ctx, S_FX_GROUP, text_buf);
    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "%u",
        (unsigned)(state->selected_slot_index + 1u));
    sink(sink_ctx, S_FX_LIST_SLOT, text_buf);

    for (uint8_t row = 0u; row < APP_LIST_LEFT_ROWS; row++) {
        sink(sink_ctx, (uint16_t)(S_FX_LIST + row),
            (row < list->left_row_count) ? list->left_rows[row] : "");
    }
    if (list->left_row_count > 0u) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)list->left_cursor_row);
        sink(sink_ctx, S_FX_ROW, text_buf);
    } else {
        sink(sink_ctx, S_FX_ROW, "");
    }

    if (list->scrollbar_height_px > 0u) {
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%u %u",
            (unsigned)list->scrollbar_top_px,
            (unsigned)list->scrollbar_height_px);
        sink(sink_ctx, S_FX_BAR, text_buf);
    } else {
        sink(sink_ctx, S_FX_BAR, "");
    }

    sink(sink_ctx, S_FX_SIDE, (list->active_side == APP_LIST_SIDE_RIGHT) ? "1" : "0");
    sink(sink_ctx, S_FX_TITLE, list->title);
    sink(
        sink_ctx,
        S_FX_KIND,
        (list->right_kind[0] != '\0')
            ? list->right_kind
            : ((list->right_row_count > 0u) ? "presets" : "empty"));

    for (uint8_t row = 0u; row < APP_LIST_RIGHT_ROWS; row++) {
        sink(sink_ctx, (uint16_t)(S_FX_ITEM + row),
            (row < list->right_row_count) ? list->right_rows[row] : "");
    }
    if (list->right_row_count > 0u) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)list->right_cursor_row);
        sink(sink_ctx, S_FX_PICK, text_buf);
    } else {
        sink(sink_ctx, S_FX_PICK, "-1");
    }
}

static void app_pages_sound_emit_knobs(
    const app_sound_knob_t knobs[APP_SOUND_KNOB_COUNT],
    uint8_t focus_index,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(knobs != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    for (uint8_t knob_idx = 0u; knob_idx < APP_SOUND_KNOB_COUNT; knob_idx++) {
        const app_sound_knob_t *knob = &knobs[knob_idx];
        sink(sink_ctx, (uint16_t)(S_KNOB_NAME + knob_idx), knob->is_used ? knob->name : "");
        sink(sink_ctx, (uint16_t)(S_KNOB_VALUE + knob_idx), knob->is_used ? knob->value_text : "");
        if (knob->is_used) {
            (void)snprintf(
                text_buf,
                sizeof(text_buf),
                knob->is_bipolar ? "b%u" : "%u",
                (unsigned)knob->bar_permille);
            sink(sink_ctx, (uint16_t)(S_KNOB_BAR + knob_idx), text_buf);
        } else {
            sink(sink_ctx, (uint16_t)(S_KNOB_BAR + knob_idx), "");
        }
    }

    if (focus_index < APP_SOUND_KNOB_COUNT) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)focus_index);
        sink(sink_ctx, S_FOCUS, text_buf);
    } else {
        sink(sink_ctx, S_FOCUS, "");
    }
}

static void app_pages_sound_render_knobs(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_PAGE, "sound");
    sink(sink_ctx, S_TITLE, state->sound_title);
    sink(sink_ctx, S_POPUP, state->sound_popup);
    app_pages_sound_emit_knobs(state->knobs, state->focus_knob_index, sink, sink_ctx);
}

static void app_pages_sound_render_settings(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_sound_settings_t *settings = &state->settings;

    sink(sink_ctx, S_PAGE, "settings");
    sink(sink_ctx, S_TITLE, settings->title);
    sink(sink_ctx, S_POPUP, settings->popup);
    sink(sink_ctx, S_HINT, settings->hint);
    sink(sink_ctx, S_SHAPE, settings->shape);

    for (uint8_t i = 0u; i < APP_SETTINGS_PAGE_COUNT; i++) {
        sink(sink_ctx, (uint16_t)(S_BUTTON + i),
            (i < settings->page_count) ? settings->tab_labels[i] : "");
    }
    sink(sink_ctx, (uint16_t)(S_BUTTON + APP_SETTINGS_PAGE_COUNT), "");

    if (settings->page_count > 0u) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)settings->page_index);
        sink(sink_ctx, S_TAB, text_buf);
    } else {
        sink(sink_ctx, S_TAB, "");
    }

    if (settings->encoder_knob < APP_SOUND_KNOB_COUNT) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)settings->encoder_knob);
        sink(sink_ctx, S_PAD, text_buf);
    } else {
        sink(sink_ctx, S_PAD, "");
    }

    app_pages_sound_emit_knobs(settings->knobs, settings->encoder_knob, sink, sink_ctx);
}

static void app_pages_sound_render_matrix(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_sound_matrix_t *matrix = &state->matrix;

    sink(sink_ctx, S_PAGE, "matrix");
    sink(sink_ctx, S_TITLE, matrix->title);
    sink(sink_ctx, S_POPUP, matrix->popup);
    (void)snprintf(
        text_buf, sizeof(text_buf), "%s %u %u",
        matrix->choosing ? "choose" : "points",
        (unsigned)matrix->first_index,
        (unsigned)matrix->total_count);
    sink(sink_ctx, S_SHAPE, text_buf);

    for (uint8_t i = 0u; i < APP_MATRIX_VISIBLE_ROWS; i++) {
        const app_matrix_row_t *row = &matrix->rows[i];
        if (!row->is_used) {
            sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
        } else if (matrix->choosing) {
            // The chooser shows one plain name a row: no point number, amount, or arrow.
            sink(sink_ctx, (uint16_t)(S_CHOICE + i), row->source);
        } else {
            (void)snprintf(
                text_buf, sizeof(text_buf), "%u|%.7s|%.16s|%.16s",
                (unsigned)row->point_number,
                row->amount,
                row->source,
                row->destination);
            sink(sink_ctx, (uint16_t)(S_CHOICE + i), text_buf);
        }
    }

    if (matrix->row_count > 0u) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)matrix->cursor_row);
        sink(sink_ctx, S_CHOICE_PICK, text_buf);
    } else {
        sink(sink_ctx, S_CHOICE_PICK, "");
    }
    if (matrix->active_row < matrix->row_count) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)matrix->active_row);
        sink(sink_ctx, S_CHOICE_NOW, text_buf);
    } else {
        sink(sink_ctx, S_CHOICE_NOW, "");
    }

    for (uint8_t i = 0u; i < APP_MATRIX_OPTION_SLOTS; i++) {
        sink(sink_ctx, (uint16_t)(S_OPTION + i), matrix->field_names[i]);
        sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + i), matrix->field_values[i]);
    }
    sink(sink_ctx, S_HINT, matrix->field_values[APP_MATRIX_OPTION_SLOTS]);

    if (matrix->in_fields || matrix->choosing) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)matrix->field_index);
        sink(sink_ctx, S_OPTION_ROW, text_buf);
    } else {
        sink(sink_ctx, S_OPTION_ROW, "");
    }
}

static void app_pages_sound_render_letters(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_sound_letters_t *letters = &state->letters;

    sink(sink_ctx, S_PAGE, "letters");
    sink(sink_ctx, S_TITLE, letters->title);
    sink(sink_ctx, S_NAME, letters->target_name);
    (void)snprintf(
        text_buf, sizeof(text_buf), "%u of %u letters",
        (unsigned)letters->text_len,
        (unsigned)APP_LETTERS_TEXT_MAX);
    sink(sink_ctx, S_POPUP, text_buf);
    sink(sink_ctx, S_OPTION, letters->text);
    sink(sink_ctx, S_HINT, letters->hint);

    for (uint8_t row = 0u; row < APP_LETTERS_ROW_COUNT; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), g_letter_rows[row]);
    }
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)letters->row_index);
    sink(sink_ctx, S_CHOICE_NOW, text_buf);
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)letters->col_index);
    sink(sink_ctx, S_CHOICE_PICK, text_buf);

    sink(sink_ctx, (uint16_t)(S_BUTTON + 0u), "CLEAR");
    for (uint8_t i = 1u; i < 6u; i++) {
        sink(sink_ctx, (uint16_t)(S_BUTTON + i), "");
    }
    sink(sink_ctx, (uint16_t)(S_BUTTON + 6u), "CANCEL");
    sink(sink_ctx, (uint16_t)(S_BUTTON + 7u), "DONE");
}
