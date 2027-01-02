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
    APP_PROJECT_VISIBLE_ROWS = 7u,
    APP_PROJECTS_MAX = 64u,
    APP_PROJECT_SUBCATALOG_MAX = 32u,
    APP_LIST_TAB_COUNT = 8u,
    APP_LIST_SCROLLBAR_PX_MAX = 194u,
    APP_LIST_SCROLLBAR_MIN_PX = 8u,
    APP_SOUND_KNOB_COUNT = 8u,
    APP_SOUND_KNOB_BAR_MAX = 1000u,
    APP_SOUND_FOCUS_NONE = 0xFFu,
    APP_SOUND_TEXT_BYTES_MAX = 47u,
    APP_SETTINGS_PAGE_COUNT = 7u,
    APP_MATRIX_VISIBLE_ROWS = 5u,
    APP_MATRIX_FIELD_COUNT = 6u,
    APP_MATRIX_OPTION_SLOTS = 5u,
    APP_LETTERS_ROW_COUNT = 3u,
    /* docs/controls.md, "Projects": "Look on the drives" browse, one folder.lua listing
     * (helper/instruments.c tell_folder) at a time. */
    APP_BROWSE_ENTRIES_MAX = 64u,
    APP_BROWSE_DEPTH_MAX = 8u,

    APP_SOUND_RPC_OP_EMPTY_PROJECT = 1u,
    APP_SOUND_RPC_OP_OPEN_PROJECT = 2u,
    APP_SOUND_RPC_OP_SELECT_ITEM = 3u,
    APP_SOUND_RPC_OP_SAVE_VERSION = 4u,
    APP_SOUND_RPC_OP_BROWSE_DRIVES = 5u,
    APP_SOUND_RPC_OP_FX_BYPASS = 6u,
    APP_SOUND_RPC_OP_FX_PRESET = 7u,
    /* Sent on each cursor move while the List page shows the keygroups list (APP_LIST_KIND_
     * KEYGROUPS): arg_a = the row now marked. Tells the script which keygroup the MPC's Pad
     * Mixer Effects-tab column must show next (lua/mpc_adapter.lua's pad_mixer_target_keygroup,
     * read by dispatch_pad_mixer_column), ahead of the INSERTS page it opens for that keygroup. */
    APP_SOUND_RPC_OP_SELECT_KEYGROUP = 8u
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
    APP_SOUND_PAGE_SETTINGS = 3u,
    APP_SOUND_PAGE_MATRIX = 4u,
    APP_SOUND_PAGE_LETTERS = 5u,
    APP_SOUND_PAGE_COUNT = 6u
} app_sound_page_kind_t;

typedef enum {
    APP_PROJECT_VIEW_MAIN = 0u,
    APP_PROJECT_VIEW_DEMOS = 1u,
    APP_PROJECT_VIEW_TEMPLATES = 2u,
    APP_PROJECT_VIEW_CONFIRM_NEW = 3u,
    APP_PROJECT_VIEW_MEMORY_WARN = 4u,
    APP_PROJECT_VIEW_BROWSE = 5u,
    APP_PROJECT_VIEW_COUNT = 6u
} app_project_view_t;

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
    uint8_t page_index;
    uint8_t page_count;
    uint8_t encoder_knob;
    char tab_labels[APP_SETTINGS_PAGE_COUNT][APP_SOUND_TEXT_BYTES_MAX + 1u];
    char title[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char popup[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char hint[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char shape[APP_SOUND_TEXT_BYTES_MAX + 1u];
    app_sound_knob_t knobs[APP_SOUND_KNOB_COUNT];
} app_sound_settings_t;

typedef struct {
    bool is_used;
    uint8_t point_number;
    char amount[12];
    char source[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char destination[APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_matrix_row_t;

typedef struct {
    bool in_fields;
    bool choosing;
    uint8_t row_count;
    uint8_t cursor_row;
    uint8_t active_row;
    uint16_t first_index;
    uint16_t total_count;
    uint8_t field_index;
    char title[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char popup[APP_SOUND_TEXT_BYTES_MAX + 1u];
    app_matrix_row_t rows[APP_MATRIX_VISIBLE_ROWS];
    char field_names[APP_MATRIX_FIELD_COUNT][APP_SOUND_TEXT_BYTES_MAX + 1u];
    char field_values[APP_MATRIX_FIELD_COUNT][APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_sound_matrix_t;

typedef struct {
    uint8_t row_index;
    uint8_t col_index;
    uint8_t text_len;
    char text[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char title[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char target_name[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char popup[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char hint[APP_SOUND_TEXT_BYTES_MAX + 1u];
} app_sound_letters_t;

typedef struct {
    app_sound_page_kind_t active_page;
    app_fx_slot_t fx_slots[APP_FX_SLOT_COUNT];
    uint8_t selected_slot_index;
    bool bypass_all;
    app_sound_list_t list;
    app_project_view_t project_view;
    uint8_t project_row_count;
    uint16_t project_total_count;
    uint16_t project_scroll_offset;
    char project_rows[APP_LIST_LEFT_ROWS][APP_SOUND_TEXT_BYTES_MAX + 1u];
    uint8_t project_catalog_count;
    char project_catalog[APP_PROJECTS_MAX][APP_SOUND_TEXT_BYTES_MAX + 1u];
    uint8_t demo_count;
    char project_demos[APP_PROJECT_SUBCATALOG_MAX][APP_SOUND_TEXT_BYTES_MAX + 1u];
    uint8_t template_count;
    char project_templates[APP_PROJECT_SUBCATALOG_MAX][APP_SOUND_TEXT_BYTES_MAX + 1u];
    /* "Look on the drives" (docs/controls.md, "Projects"): one folder.lua listing, the stack of
     * folder numbers above it (for "L" ascend), and the pending arg_a for a MEMORY_WARN opened
     * from here (see app_pages_sound_open_memory_warn). */
    uint8_t browse_folder_number;
    uint8_t browse_depth;
    uint8_t browse_stack[APP_BROWSE_DEPTH_MAX];
    uint8_t browse_entry_count;
    bool browse_is_folder[APP_BROWSE_ENTRIES_MAX];
    uint8_t browse_folder_numbers[APP_BROWSE_ENTRIES_MAX];
    char browse_entries[APP_BROWSE_ENTRIES_MAX][APP_SOUND_TEXT_BYTES_MAX + 1u];
    uint8_t memory_warn_project_arg;
    app_sound_knob_t knobs[APP_SOUND_KNOB_COUNT];
    uint8_t focus_knob_index;
    char sound_title[APP_SOUND_TEXT_BYTES_MAX + 1u];
    char sound_popup[APP_SOUND_TEXT_BYTES_MAX + 1u];
    app_sound_settings_t settings;
    app_sound_matrix_t matrix;
    app_sound_letters_t letters;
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

void app_pages_sound_set_project_demos(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count);

void app_pages_sound_set_project_templates(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t count);

app_sound_status_t app_pages_sound_set_project_view(
    app_pages_sound_t *state,
    app_project_view_t view);

bool app_pages_sound_project_back(app_pages_sound_t *state);

void app_pages_sound_open_browse(app_pages_sound_t *state);

void app_pages_sound_set_browse_entries(
    app_pages_sound_t *state,
    const char names[][APP_SOUND_TEXT_BYTES_MAX],
    const bool *is_folder,
    const uint8_t *folder_numbers,
    uint8_t count);

void app_pages_sound_open_memory_warn(app_pages_sound_t *state, uint8_t project_arg);

app_sound_status_t app_pages_sound_set_settings_header(
    app_pages_sound_t *state,
    const char *title,
    const char *popup,
    const char *hint);

app_sound_status_t app_pages_sound_set_settings_tabs(
    app_pages_sound_t *state,
    const char *const *labels,
    uint8_t count,
    uint8_t active_page);

app_sound_status_t app_pages_sound_set_settings_page(
    app_pages_sound_t *state,
    uint8_t page_index);

app_sound_status_t app_pages_sound_set_settings_knob(
    app_pages_sound_t *state,
    uint8_t knob_index,
    const char *name,
    const char *value_text,
    uint16_t bar_permille,
    bool is_bipolar);

app_sound_status_t app_pages_sound_set_settings_focus(
    app_pages_sound_t *state,
    uint8_t knob_index);

app_sound_status_t app_pages_sound_set_matrix_header(
    app_pages_sound_t *state,
    const char *title,
    const char *popup,
    uint16_t first_index,
    uint16_t total_count);

app_sound_status_t app_pages_sound_set_matrix_row(
    app_pages_sound_t *state,
    uint8_t row_index,
    uint8_t point_number,
    const char *amount,
    const char *source,
    const char *destination);

app_sound_status_t app_pages_sound_set_matrix_field(
    app_pages_sound_t *state,
    uint8_t field_index,
    const char *name,
    const char *value);

app_sound_status_t app_pages_sound_set_matrix_choosing(
    app_pages_sound_t *state,
    bool choosing);

app_sound_status_t app_pages_sound_set_matrix_choice_row(
    app_pages_sound_t *state,
    uint8_t row_index,
    const char *label);

app_sound_status_t app_pages_sound_set_matrix_active_row(
    app_pages_sound_t *state,
    uint8_t row_index);

bool app_pages_sound_matrix_back(app_pages_sound_t *state);

void app_pages_sound_letters_open(
    app_pages_sound_t *state,
    const char *title,
    const char *initial_text);

app_sound_status_t app_pages_sound_letters_move_row(
    app_pages_sound_t *state,
    int8_t delta);

bool app_pages_sound_letters_backspace(app_pages_sound_t *state);

bool app_pages_sound_letters_clear(app_pages_sound_t *state);

bool app_pages_sound_letters_space(app_pages_sound_t *state);

bool app_pages_sound_letters_append_selected(app_pages_sound_t *state);

app_sound_status_t app_pages_sound_encoder_turn(
    app_pages_sound_t *state,
    int8_t delta);

bool app_pages_sound_encoder_push(
    app_pages_sound_t *state,
    uint8_t *rpc_op_out,
    uint8_t *rpc_arg_a_out,
    uint8_t *rpc_arg_b_out);

bool app_pages_sound_fx_knob_turn(
    const app_pages_sound_t *state,
    uint8_t knob_index,
    int8_t delta,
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
