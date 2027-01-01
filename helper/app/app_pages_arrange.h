#ifndef S61_APP_PAGES_ARRANGE_H
#define S61_APP_PAGES_ARRANGE_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_slots.h"

enum {
    APP_SEQUENCE_VISIBLE_MAX = 16u,
    APP_SEQUENCE_BANK_HALF = 8u,
    APP_SONG_STEP_MAX = 16u,
    APP_ARRANGE_NAME_BYTES_MAX = 32u,
    APP_ARRANGE_BARS_MIN = 1u,
    APP_ARRANGE_BARS_MAX = 999u,
    APP_ARRANGE_TIMELINE_PX_MAX = 959u,
    APP_NOTES_PITCH_MAX = 127u,
    APP_NOTES_VELOCITY_MIN = 1u,
    APP_NOTES_VELOCITY_MAX = 127u,
    APP_NOTES_TICKS_LEN_MIN = 1u,
    APP_NOTES_TICKS_MAX = 3840000u,
    APP_NOTES_COUNT_MAX = 4096u,
    APP_NOTES_ROLL_PX_MAX = 895u,
    APP_NOTES_ROLL_SLOT_COUNT = 24u,
    APP_NOTES_ROLL_ITEM_BYTES_MAX = 47u,
    APP_NOTES_ROLL_ROWS_MIN = 1u,
    APP_NOTES_ROLL_ROWS_MAX = 43u,
    APP_NOTES_ROLL_ROWS_DEFAULT = 16u,
    APP_SONG_REPEAT_MIN = 1u,
    APP_SONG_REPEAT_MAX = 99u,
    APP_STEPS_COUNT = 16u,
    APP_STEPS_PAGE_SIZE = 8u,
    APP_STEPS_PAGE_COUNT = 2u,
    APP_STEPS_PAD_MAX = 127u,
    APP_STEPS_VELOCITY_DEFAULT = 100u,
    APP_STEPS_PLAYHEAD_NONE = 0xFFu
};

typedef enum {
    APP_ARRANGE_OK = 0,
    APP_ARRANGE_ERR_RANGE = 1,
    APP_ARRANGE_ERR_EMPTY = 2,
    APP_ARRANGE_ERR_FULL = 3
} app_arrange_status_t;

typedef enum {
    APP_ARRANGE_PAGE_ARRANGE = 0u,
    APP_ARRANGE_PAGE_NOTES = 1u,
    APP_ARRANGE_PAGE_SEQUENCES = 2u,
    APP_ARRANGE_PAGE_SONG = 3u,
    APP_ARRANGE_PAGE_STEPS = 4u,
    APP_ARRANGE_PAGE_COUNT = 5u
} app_arrange_page_t;

typedef enum {
    APP_ARRANGE_OP_NONE = 0u,
    APP_ARRANGE_OP_SELECT_SEQUENCE = 1u,
    APP_ARRANGE_OP_SELECT_SONG_STEP = 2u,
    APP_ARRANGE_OP_TOGGLE_LOOP = 3u,
    APP_ARRANGE_OP_TOGGLE_STEP = 4u
} app_arrange_op_t;

typedef struct {
    uint16_t loop_start_bar;
    uint16_t loop_end_bar;
    uint16_t punch_in_bar;
    uint16_t punch_out_bar;
    uint16_t song_length_bars;
    uint16_t playhead_bar;
    bool loop_enabled;
    bool punch_enabled;
} app_arrange_timeline_t;

typedef struct {
    uint8_t selected_pitch;
    uint32_t position_ticks;
    uint32_t length_ticks;
    uint8_t velocity;
    uint16_t note_count;
    uint8_t roll_low_note;
    uint8_t roll_rows;
    bool roll_is_pads;
    bool roll_view_custom;
    char roll_items[APP_NOTES_ROLL_SLOT_COUNT][APP_NOTES_ROLL_ITEM_BYTES_MAX + 1u];
} app_arrange_notes_t;

typedef struct {
    uint16_t step_mask;
    uint8_t step_vel[APP_STEPS_COUNT];
    uint8_t step_page;
    uint8_t selected_pad;
    uint16_t bar_index;
    uint8_t playhead_step;
} app_arrange_steps_t;

typedef struct {
    bool is_used;
    uint16_t bar_count;
    char name[APP_ARRANGE_NAME_BYTES_MAX + 1u];
} app_sequence_slot_t;

typedef struct {
    bool is_used;
    uint8_t sequence_index;
    uint8_t repeat_count;
} app_song_step_t;

typedef struct {
    app_arrange_page_t active_page;
    app_arrange_timeline_t timeline;
    app_arrange_notes_t notes;
    app_arrange_steps_t steps;
    app_sequence_slot_t sequences[APP_SEQUENCE_VISIBLE_MAX];
    uint8_t active_sequence_index;
    uint8_t focus_sequence_index;
    app_song_step_t song_steps[APP_SONG_STEP_MAX];
    uint8_t song_step_count;
    uint8_t selected_song_step_index;
} app_pages_arrange_t;

void app_pages_arrange_init(app_pages_arrange_t *state);

app_arrange_status_t app_pages_arrange_set_page(
    app_pages_arrange_t *state,
    app_arrange_page_t page);

app_arrange_status_t app_pages_arrange_set_timeline(
    app_pages_arrange_t *state,
    uint16_t song_length_bars,
    uint16_t playhead_bar);

app_arrange_status_t app_pages_arrange_set_loop(
    app_pages_arrange_t *state,
    uint16_t start_bar,
    uint16_t end_bar,
    bool enabled);

app_arrange_status_t app_pages_arrange_set_punch(
    app_pages_arrange_t *state,
    uint16_t in_bar,
    uint16_t out_bar,
    bool enabled);

bool app_pages_arrange_toggle_loop(app_pages_arrange_t *state);

bool app_pages_arrange_toggle_punch(app_pages_arrange_t *state);

void app_pages_arrange_move_playhead(
    app_pages_arrange_t *state,
    int16_t delta_bars);

app_arrange_status_t app_pages_arrange_set_note(
    app_pages_arrange_t *state,
    uint8_t pitch,
    uint32_t position_ticks,
    uint32_t length_ticks,
    uint8_t velocity,
    uint16_t note_count);

app_arrange_status_t app_pages_arrange_set_roll_view(
    app_pages_arrange_t *state,
    uint8_t low_note,
    uint8_t rows,
    bool is_pads);

app_arrange_status_t app_pages_arrange_set_roll_slot(
    app_pages_arrange_t *state,
    uint8_t slot_idx,
    const char *encoded_items);

void app_pages_arrange_clear_roll_slots(app_pages_arrange_t *state);

app_arrange_status_t app_pages_arrange_transpose_note(
    app_pages_arrange_t *state,
    int8_t delta_semitones);

app_arrange_status_t app_pages_arrange_adjust_note_velocity(
    app_pages_arrange_t *state,
    int8_t delta_velocity);

app_arrange_status_t app_pages_arrange_set_sequence(
    app_pages_arrange_t *state,
    uint8_t sequence_index,
    const char *name,
    uint16_t bar_count);

app_arrange_status_t app_pages_arrange_select_sequence(
    app_pages_arrange_t *state,
    uint8_t sequence_index);

app_arrange_status_t app_pages_arrange_move_sequence_cursor(
    app_pages_arrange_t *state,
    int8_t delta);

app_arrange_status_t app_pages_arrange_add_song_step(
    app_pages_arrange_t *state,
    uint8_t sequence_index,
    uint8_t repeat_count);

/* Removes every song step and selects step 0. */
void app_pages_arrange_clear_song(app_pages_arrange_t *state);

app_arrange_status_t app_pages_arrange_set_song_step_repeats(
    app_pages_arrange_t *state,
    uint8_t step_index,
    uint8_t repeat_count);

app_arrange_status_t app_pages_arrange_select_song_step(
    app_pages_arrange_t *state,
    uint8_t step_index);

app_arrange_status_t app_pages_arrange_move_song_step(
    app_pages_arrange_t *state,
    int8_t delta);

app_arrange_status_t app_pages_arrange_set_step_page(
    app_pages_arrange_t *state,
    uint8_t step_page);

app_arrange_status_t app_pages_arrange_toggle_step(
    app_pages_arrange_t *state,
    uint8_t f_key,
    uint8_t *step_index_out,
    bool *enabled_out);

app_arrange_status_t app_pages_arrange_set_step_velocity(
    app_pages_arrange_t *state,
    uint8_t step_index,
    uint8_t velocity);

app_arrange_status_t app_pages_arrange_set_step_playhead(
    app_pages_arrange_t *state,
    uint8_t step_index);

app_arrange_status_t app_pages_arrange_step_pad(
    app_pages_arrange_t *state,
    int8_t delta);

app_arrange_status_t app_pages_arrange_step_bar(
    app_pages_arrange_t *state,
    int16_t delta);

bool app_pages_arrange_confirm(
    app_pages_arrange_t *state,
    app_arrange_op_t *op_out,
    uint8_t *arg_out);

void app_pages_arrange_render_slots(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);

#endif /* S61_APP_PAGES_ARRANGE_H */
