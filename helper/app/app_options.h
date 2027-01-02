#ifndef S61_APP_OPTIONS_H
#define S61_APP_OPTIONS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    APP_OPTION_COUNT_MAX = 26u,
    /*
     * MSG_SETUP_OPTIONS_SYNC (protocol/layouts.toml, out of this file's scope) fixes its
     * payload at the original 20 option slots. Options appended past APP_OPTION_SYNC_COUNT_MAX
     * still persist to options.txt and take effect locally; they reach the MPC/Lua side only
     * one at a time, via MSG_SETUP_OPTION_SET (app_options_encode_set has no such cap).
     */
    APP_OPTION_SYNC_COUNT_MAX = 20u,
    APP_OPTION_VALUE_MAX = 94u,
    APP_OPTIONS_FILE_BYTES_MAX = 256u,
    APP_OPTIONS_PATH_BYTES_MAX = 512u,
    APP_OPTIONS_SYNC_VERSION = 1u,
    APP_OPTIONS_SYNC_HEADER_BYTES = 2u,
    APP_OPTIONS_SYNC_BYTES_MAX = APP_OPTIONS_SYNC_HEADER_BYTES + APP_OPTION_SYNC_COUNT_MAX,
    APP_OPTIONS_SET_BYTES_LEN = 2u,
    APP_SETUP_TAB_COUNT = 7u,
    APP_SETUP_TAB_OPTIONS_MAX = 5u,
    APP_OPTION_CHOICES_MAX = 12u,
    APP_OPTION_HINT_LINES = 2u,
    APP_OPTION_INDEX_NONE = 0xFFu
};

/*
 * Persisted option indices matching the fixed slot order of options.txt.
 * New options must always be appended at the end up to APP_OPTION_COUNT_MAX.
 */
typedef enum {
    APP_OPTION_SHIFT_KEYS = 0u,
    APP_OPTION_SCENE = 1u,
    APP_OPTION_PATTERN = 2u,
    APP_OPTION_INSTANCE = 3u,
    APP_OPTION_MIDI = 4u,
    APP_OPTION_SPEED = 5u,
    APP_OPTION_FIRST_PAGE = 6u,
    APP_OPTION_DRUM_STRIP = 7u,
    APP_OPTION_OTHER_STRIP = 8u,
    APP_OPTION_KEYS = 9u,
    APP_OPTION_KEY_LEVEL = 10u,
    APP_OPTION_BUTTON_LEVEL = 11u,
    APP_OPTION_IDLE = 12u,
    APP_OPTION_MIXER_PAGE = 13u,
    APP_OPTION_KEYS_BEFORE = 14u,
    APP_OPTION_REC = 15u,
    APP_OPTION_SHIFT_SCENE = 16u,
    APP_OPTION_SHIFT_PATTERN = 17u,
    APP_OPTION_SHIFT_INSTANCE = 18u,
    APP_OPTION_SHIFT_MIDI = 19u,
    /* Track tab (docs/controls.md, "Options": act on the current track, not a global default). */
    APP_OPTION_MONITOR = 20u,
    APP_OPTION_RECORD_ARM = 21u,
    APP_OPTION_AUTOMATION = 22u,
    APP_OPTION_RECORD_TO = 23u,
    /* Screens tab. */
    APP_OPTION_CLIPS_SCREEN = 24u,
    APP_OPTION_PROJECTS_AT_START = 25u
} app_option_id_t;

typedef enum {
    APP_OPTIONS_OK = 0,
    APP_OPTIONS_ERR_RANGE = 1,
    APP_OPTIONS_ERR_IO = 2,
    APP_OPTIONS_ERR_CORRUPT = 3
} app_options_status_t;

typedef struct {
    const char *name;
    uint8_t value_min;
    uint8_t value_max;
    uint8_t value_default;
    /* Human-readable labels for values value_min..value_max, one per choice. */
    const char *const *choices;
    /* Up to 2 lines explaining the option on the Setup screen; "" for an unused line. */
    const char *hint_lines[APP_OPTION_HINT_LINES];
} app_option_spec_t;

typedef struct {
    const char *title;
    uint8_t row_count;
    uint8_t option_indices[APP_SETUP_TAB_OPTIONS_MAX];
} app_setup_tab_t;

typedef struct {
    uint8_t values[APP_OPTION_COUNT_MAX];
    bool is_dirty;
} app_options_t;

typedef struct {
    uint8_t tab_index;
    uint8_t row_index_by_tab[APP_SETUP_TAB_COUNT];
    bool is_picking;
    uint8_t pick_choice_index;
} app_setup_nav_t;

void app_options_init(app_options_t *options);

const app_option_spec_t *app_options_spec(uint8_t option_index);

/* The human-readable label for one option's value (docs/controls.md, "Options"). */
const char *app_options_choice_text(uint8_t option_index, uint8_t value);

app_options_status_t app_options_set(
    app_options_t *options,
    uint8_t option_index,
    uint8_t value);

uint8_t app_options_get(const app_options_t *options, uint8_t option_index);

bool app_options_is_dirty(const app_options_t *options);

app_options_status_t app_options_load_file(app_options_t *options, const char *path);

app_options_status_t app_options_save_file(const app_options_t *options, const char *path);

app_options_status_t app_options_encode_sync(
    const app_options_t *options,
    uint8_t *target_bytes,
    uint16_t target_bytes_cap,
    uint16_t *out_bytes_len);

app_options_status_t app_options_decode_sync(
    app_options_t *options,
    const uint8_t *source_bytes,
    uint16_t source_bytes_len);

app_options_status_t app_options_encode_set(
    uint8_t option_index,
    uint8_t value,
    uint8_t *target_bytes,
    uint16_t target_bytes_cap,
    uint16_t *out_bytes_len);

app_options_status_t app_options_decode_set(
    app_options_t *options,
    const uint8_t *source_bytes,
    uint16_t source_bytes_len,
    uint8_t *out_option_index);

const app_setup_tab_t *app_setup_tab_get(uint8_t tab_index);

void app_setup_nav_init(app_setup_nav_t *nav);

app_options_status_t app_setup_nav_select_tab(app_setup_nav_t *nav, uint8_t tab_index);

void app_setup_nav_step_row(app_setup_nav_t *nav, int8_t delta);

#endif /* S61_APP_OPTIONS_H */
