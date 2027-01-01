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
    APP_SOUND_TEXT_BYTES_MAX < SLOT_SIZE,
    "Sound text buffer must fit inside SLOT_SIZE");

static void app_pages_sound_copy_text(char *target, size_t target_cap, const char *source);
static void app_pages_sound_cache_projects(app_pages_sound_t *state);
static void app_pages_sound_update_scrollbar(app_sound_list_t *list);
static const char *app_pages_sound_list_page_name(app_list_kind_t kind);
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

void app_pages_sound_init(app_pages_sound_t *state)
{
    s61_assert(state != NULL);

    (void)memset(state, 0, sizeof(*state));
    state->active_page = APP_SOUND_PAGE_EFFECTS;
    state->selected_slot_index = 0u;
    state->bypass_all = false;
    state->list.kind = APP_LIST_KIND_FXLIST;
    state->list.active_side = APP_LIST_SIDE_LEFT;
    state->focus_knob_index = APP_SOUND_FOCUS_NONE;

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
    uint16_t total = (uint16_t)state->project_catalog_count;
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
    list->total_item_count = total;
    state->project_scroll_offset = scroll;
    app_pages_sound_update_scrollbar(list);
    return APP_SOUND_OK;
}

app_sound_status_t app_pages_sound_scroll_list(
    app_pages_sound_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->list.active_side < APP_LIST_SIDE_COUNT);

    app_sound_list_t *list = &state->list;
    if (list->kind == APP_LIST_KIND_PROJECTS &&
        list->active_side == APP_LIST_SIDE_LEFT &&
        state->project_catalog_count > APP_LIST_LEFT_ROWS) {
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
        state->list.kind == APP_LIST_KIND_PROJECTS) {
        const char *row_ptrs[APP_LIST_LEFT_ROWS];
        for (uint8_t i = 0u; i < left_count; i++) {
            row_ptrs[i] = state->project_rows[i];
        }
        (void)app_pages_sound_set_list_kind(state, APP_LIST_KIND_PROJECTS);
        (void)app_pages_sound_set_list_rows(
            state, APP_LIST_SIDE_LEFT, row_ptrs, left_count, (uint16_t)bounded, 0u);
    }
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
        int32_t next = (int32_t)state->selected_slot_index + (int32_t)delta;
        if (next < 0) {
            next = 0;
        } else if (next >= (int32_t)APP_FX_SLOT_COUNT) {
            next = (int32_t)APP_FX_SLOT_COUNT - 1;
        }
        return app_pages_sound_select_slot(state, (uint8_t)next);
    }
    if (state->active_page == APP_SOUND_PAGE_LIST) {
        return app_pages_sound_scroll_list(state, delta);
    }

    uint8_t focus = (state->focus_knob_index == APP_SOUND_FOCUS_NONE)
        ? 0u
        : state->focus_knob_index;
    int32_t next_focus = (int32_t)focus + (int32_t)delta;
    if (next_focus < 0) {
        next_focus = 0;
    } else if (next_focus >= (int32_t)APP_SOUND_KNOB_COUNT) {
        next_focus = (int32_t)APP_SOUND_KNOB_COUNT - 1;
    }
    return app_pages_sound_set_knob_focus(state, (uint8_t)next_focus);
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
        *rpc_arg_b_out = 0u;
        return true;
    }
    if (state->active_page != APP_SOUND_PAGE_LIST) {
        return false;
    }

    const app_sound_list_t *list = &state->list;
    if (list->kind == APP_LIST_KIND_PROJECTS) {
        if (list->left_row_count == 0u) {
            return false;
        }
        uint32_t abs_idx = (uint32_t)list->scroll_offset + (uint32_t)list->left_cursor_row;
        if (abs_idx == 0u) {
            *rpc_op_out = APP_SOUND_RPC_OP_EMPTY_PROJECT;
            return true;
        }
        *rpc_op_out = APP_SOUND_RPC_OP_OPEN_PROJECT;
        *rpc_arg_a_out = (abs_idx > 255u) ? 255u : (uint8_t)abs_idx;
        *rpc_arg_b_out = list->left_cursor_row;
        return true;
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

static void app_pages_sound_render_projects(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_sound_list_t *list = &state->list;
    bool use_catalog = (state->project_catalog_count > 0u &&
                        list->total_item_count == (uint16_t)state->project_catalog_count);
    uint16_t total = use_catalog
        ? (uint16_t)state->project_catalog_count
        : (uint16_t)list->left_row_count;
    uint16_t visible = (total > APP_PROJECT_VISIBLE_ROWS) ? APP_PROJECT_VISIBLE_ROWS : total;
    uint16_t scroll = use_catalog ? list->scroll_offset : 0u;
    if (scroll + visible > total) {
        scroll = (total > visible) ? (uint16_t)(total - visible) : 0u;
    }

    sink(sink_ctx, S_PAGE, "tools");
    sink(sink_ctx, S_NAME, "Project");
    if (total > APP_PROJECT_VISIBLE_ROWS) {
        uint32_t pick_one = (uint32_t)scroll + (uint32_t)list->left_cursor_row + 1u;
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "Open, %u of %u",
            (unsigned)pick_one,
            (unsigned)total);
        sink(sink_ctx, S_TITLE, text_buf);
    } else {
        sink(sink_ctx, S_TITLE, "Open");
    }

    for (uint8_t row = 0u; row < APP_PROJECT_VISIBLE_ROWS; row++) {
        const char *label = "";
        if (row < visible) {
            label = use_catalog
                ? state->project_catalog[scroll + row]
                : ((row < list->left_row_count) ? list->left_rows[row] : "");
        }
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), label);
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    if (visible > 0u && list->left_cursor_row < visible) {
        const char *cur_label = use_catalog
            ? state->project_catalog[scroll + list->left_cursor_row]
            : list->left_rows[list->left_cursor_row];
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)list->left_cursor_row);
        sink(sink_ctx, S_CHOICE_PICK, text_buf);
        sink(sink_ctx, S_POPUP, cur_label);
    } else {
        sink(sink_ctx, S_CHOICE_PICK, "");
        sink(sink_ctx, S_POPUP, "");
    }
    for (uint8_t i = 0u; i < 2u; i++) {
        sink(sink_ctx, (uint16_t)(S_OPTION + i), "");
        sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + i), "");
    }
    bool is_empty_row = (scroll == 0u && list->left_cursor_row == 0u);
    sink(
        sink_ctx,
        S_HINT,
        is_empty_row ? "One drum track, no sounds." : "Push encoder to open project.");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
    sink(sink_ctx, S_BUTTON, "OPEN");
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

static void app_pages_sound_render_knobs(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    sink(sink_ctx, S_PAGE, "sound");
    sink(sink_ctx, S_TITLE, state->sound_title);
    sink(sink_ctx, S_POPUP, state->sound_popup);

    for (uint8_t knob_idx = 0u; knob_idx < APP_SOUND_KNOB_COUNT; knob_idx++) {
        const app_sound_knob_t *knob = &state->knobs[knob_idx];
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

    if (state->focus_knob_index < APP_SOUND_KNOB_COUNT) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)state->focus_knob_index);
        sink(sink_ctx, S_FOCUS, text_buf);
    } else {
        sink(sink_ctx, S_FOCUS, "");
    }
}
