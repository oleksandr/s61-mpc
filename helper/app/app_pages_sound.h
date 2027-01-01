#ifndef S61_APP_PAGES_SOUND_H
#define S61_APP_PAGES_SOUND_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_slots.h"

enum {
    APP_FX_SLOT_COUNT = 4u,
    APP_FX_PRESET_LABEL_COUNT = 3u,
    APP_LIST_LEFT_ROWS = 7u,
    APP_LIST_RIGHT_ROWS = 6u,
    APP_PROJECT_VISIBLE_ROWS = 12u,
    APP_PROJECTS_MAX = 64u,
    APP_LIST_TAB_COUNT = 8u,
    APP_LIST_SCROLLBAR_PX_MAX = 194u,
    APP_LIST_SCROLLBAR_MIN_PX = 8u,
    APP_SOUND_KNOB_COUNT = 8u,
    APP_SOUND_KNOB_BAR_MAX = 1000u,
    APP_SOUND_FOCUS_NONE = 0xFFu,
    APP_SOUND_TEXT_BYTES_MAX = 47u,

    APP_SOUND_RPC_OP_EMPTY_PROJECT = 1u,
    APP_SOUND_RPC_OP_OPEN_PROJECT = 2u,
    APP_SOUND_RPC_OP_SELECT_ITEM = 3u
};

typedef enum {
    APP_SOUND_OK = 0,
    APP_SOUND_ERR_RANGE = 1,
    APP_SOUND_ERR_EMPTY = 2
} app_sound_status_t;

typedef enum {
    APP_SOUND_PAGE_EFFECTS = 0u,
    APP_SOUND_PAGE_LIST = 1u,
    APP_SOUND_PAGE_SOUND = 2u,
    APP_SOUND_PAGE_COUNT = 3u
} app_sound_page_kind_t;

typedef enum {
    APP_LIST_KIND_FXLIST = 0u,
    APP_LIST_KIND_PLUGINS = 1u,
    APP_LIST_KIND_KEYGROUPS = 2u,
    APP_LIST_KIND_KITS = 3u,
    APP_LIST_KIND_PROJECTS = 4u,
    APP_SOUND_LIST_PROJECTS = 4u,
    APP_LIST_KIND_COUNT = 5u
} app_list_kind_t;

typedef app_list_kind_t app_sound_list_kind_t;

typedef enum {
    APP_LIST_SIDE_LEFT = 0u,
    APP_LIST_SIDE_RIGHT = 1u,
    APP_LIST_SIDE_COUNT = 2u
} app_list_side_t;

typedef struct {
    bool is_used;
    bool is_enabled;
    uint16_t preset_index;
    uint16_t preset_count;
    char effect_name[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char preset_labels[APP_FX_PRESET_LABEL_COUNT][APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_fx_slot_t;

typedef struct {
    app_list_kind_t kind;
    app_list_side_t active_side;
    uint8_t tab_index;
    uint8_t left_row_count;
    uint8_t left_cursor_row;
    uint8_t right_row_count;
    uint8_t right_cursor_row;
    uint16_t total_item_count;
    uint16_t scroll_offset;
    uint8_t scrollbar_top_px;
    uint8_t scrollbar_height_px;
    char title[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char right_kind[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char left_rows[APP_LIST_LEFT_ROWS][APP_SOUND_TEXT_BYTES_MAX + 1u];
    char right_rows[APP_LIST_RIGHT_ROWS][APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_sound_list_t;

typedef struct {
    bool is_used;
    bool is_bipolar;
    uint16_t bar_permille;
    char name[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char value_text[APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_sound_knob_t;

typedef struct {
    app_sound_page_kind_t active_page;
    app_fx_slot_t fx_slots[APP_FX_SLOT_COUNT];
    uint8_t selected_slot_index;
    bool bypass_all;
    app_sound_list_t list;
    uint8_t project_row_count;
    uint16_t project_total_count;
    uint16_t project_scroll_offset;
    char project_rows[APP_LIST_LEFT_ROWS][APP_SOUND_TEXT_BYTES_MAX + 1u];
    uint8_t project_catalog_count;
    char project_catalog[APP_PROJECTS_MAX][APP_SOUND_TEXT_BYTES_MAX + 1u];
    app_sound_knob_t knobs[APP_SOUND_KNOB_COUNT];
    uint8_t focus_knob_index;
    char sound_title[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char sound_popup[APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_pages_sound_t;

void app_pages_sound_init(app_pages_sound_t *state);

app_sound_status_t app_pages_sound_set_page(
    app_pages_sound_t *state,
    app_sound_page_kind_t page);

app_sound_status_t app_pages_sound_select_slot(
    app_pages_sound_t *state,
    uint8_t slot_index);

app_sound_status_t app_pages_sound_set_fx_slot(
    app_pages_sound_t *state,
    uint8_t slot_index,
    const char *effect_name,
    bool enabled,
    uint16_t preset_index,
    uint16_t preset_count);

app_sound_status_t app_pages_sound_set_fx_presets(
    app_pages_sound_t *state,
    uint8_t slot_index,
    const char *prev_label,
    const char *curr_label,
    const char *next_label);

void app_pages_sound_set_bypass_all(app_pages_sound_t *state, bool bypass_all);

app_sound_status_t app_pages_sound_set_list_kind(
    app_pages_sound_t *state,
    app_list_kind_t kind);

app_sound_status_t app_pages_sound_set_list_tab(
    app_pages_sound_t *state,
    uint8_t tab_index);

app_sound_status_t app_pages_sound_set_list_rows(
    app_pages_sound_t *state,
    app_list_side_t side,
    const char *const *rows,
    uint8_t row_count,
    uint16_t total_item_count,
    uint16_t scroll_offset);

app_sound_status_t app_pages_sound_scroll_list(
    app_pages_sound_t *state,
    int8_t delta);

app_sound_status_t app_pages_sound_switch_side(
    app_pages_sound_t *state,
    app_list_side_t side);

void app_pages_sound_open_projects(app_pages_sound_t *state);

void app_pages_sound_set_projects(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count);

app_sound_status_t app_pages_sound_encoder_turn(
    app_pages_sound_t *state,
    int8_t delta);

bool app_pages_sound_encoder_push(
    app_pages_sound_t *state,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out);

app_sound_status_t app_pages_sound_set_knob(
    app_pages_sound_t *state,
    uint8_t knob_index,
    const char *name,
    const char *value_text,
    uint16_t bar_permille,
    bool is_bipolar);

app_sound_status_t app_pages_sound_set_knob_focus(
    app_pages_sound_t *state,
    uint8_t knob_index);

void app_pages_sound_render_slots(
    const app_pages_sound_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);

#endif /* S61_APP_PAGES_SOUND_H */
