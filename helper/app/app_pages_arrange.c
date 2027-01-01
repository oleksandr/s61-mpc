#include "app/app_pages_arrange.h"

#include <stdio.h>
#include <string.h>

#include "s61_assert.h"
#include "screens.h"

S61_STATIC_ASSERT(APP_SEQUENCE_VISIBLE_MAX == 16u, "Visible sequence count must be 16");
S61_STATIC_ASSERT(APP_SEQUENCE_BANK_HALF == 8u, "Sequence bank half must match S_SEQ_CARD");
S61_STATIC_ASSERT(APP_SONG_STEP_MAX == 16u, "Song step count must match S_SEQ_STEP");
S61_STATIC_ASSERT(APP_STEPS_COUNT == 16u, "Step count must match S_STEP");
S61_STATIC_ASSERT(APP_STEPS_PAGE_SIZE == 8u, "Steps per page must match F1-F8");
S61_STATIC_ASSERT(APP_NOTES_ROLL_SLOT_COUNT == 24u, "Roll slot count must match S_ROLL_ITEM");
S61_STATIC_ASSERT(
    APP_ARRANGE_NAME_BYTES_MAX < SLOT_SIZE,
    "Arrange name buffer must fit inside SLOT_SIZE");
S61_STATIC_ASSERT(
    APP_NOTES_ROLL_ITEM_BYTES_MAX < SLOT_SIZE,
    "Roll item buffer must fit inside SLOT_SIZE");
S61_STATIC_ASSERT(
    S_ROLL_ITEM + APP_NOTES_ROLL_SLOT_COUNT <= SLOT_COUNT,
    "Roll item slots must stay within SLOT_COUNT");
S61_STATIC_ASSERT(
    S_STEP + APP_STEPS_COUNT <= SLOT_COUNT,
    "Step slots must stay within SLOT_COUNT");

static void app_pages_arrange_copy_text(char *target, size_t target_cap, const char *source);
static uint16_t app_pages_arrange_bar_to_px(uint16_t bar_edge, uint16_t song_length_bars);
static bool app_pages_arrange_has_roll_items(const app_arrange_notes_t *notes);
static void app_pages_arrange_render_timeline(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_arrange_render_notes(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_arrange_render_sequences(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_arrange_render_song(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_pages_arrange_render_steps(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx);

void app_pages_arrange_init(app_pages_arrange_t *state)
{
    s61_assert(state != NULL);

    (void)memset(state, 0, sizeof(*state));
    state->active_page = APP_ARRANGE_PAGE_ARRANGE;
    state->timeline.song_length_bars = 16u;
    state->timeline.playhead_bar = 1u;
    state->timeline.loop_start_bar = 1u;
    state->timeline.loop_end_bar = 4u;
    state->timeline.punch_in_bar = 1u;
    state->timeline.punch_out_bar = 4u;
    state->timeline.loop_enabled = false;
    state->timeline.punch_enabled = false;

    state->notes.selected_pitch = 60u;
    state->notes.position_ticks = 0u;
    state->notes.length_ticks = 480u;
    state->notes.velocity = 100u;
    state->notes.note_count = 0u;
    state->notes.roll_low_note = 52u;
    state->notes.roll_rows = APP_NOTES_ROLL_ROWS_DEFAULT;
    state->notes.roll_is_pads = false;
    state->notes.roll_view_custom = false;

    for (uint8_t step_idx = 0u; step_idx < APP_STEPS_COUNT; step_idx++) {
        state->steps.step_vel[step_idx] = APP_STEPS_VELOCITY_DEFAULT;
    }
    state->steps.step_mask = 0u;
    state->steps.step_page = 0u;
    state->steps.selected_pad = 0u;
    state->steps.bar_index = 0u;
    state->steps.playhead_step = APP_STEPS_PLAYHEAD_NONE;

    s61_assert(state->timeline.song_length_bars >= APP_ARRANGE_BARS_MIN);
    s61_assert(state->notes.velocity >= APP_NOTES_VELOCITY_MIN);
    s61_assert(state->notes.roll_rows >= APP_NOTES_ROLL_ROWS_MIN);
    s61_assert(state->steps.step_page < APP_STEPS_PAGE_COUNT);
}

app_arrange_status_t app_pages_arrange_set_page(
    app_pages_arrange_t *state,
    app_arrange_page_t page)
{
    s61_assert(state != NULL);
    s61_assert(state->active_page < APP_ARRANGE_PAGE_COUNT);

    if (page >= APP_ARRANGE_PAGE_COUNT) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->active_page = page;
    s61_assert(state->active_page == page);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_timeline(
    app_pages_arrange_t *state,
    uint16_t song_length_bars,
    uint16_t playhead_bar)
{
    s61_assert(state != NULL);

    if (song_length_bars < APP_ARRANGE_BARS_MIN || song_length_bars > APP_ARRANGE_BARS_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (playhead_bar < APP_ARRANGE_BARS_MIN || playhead_bar > song_length_bars) {
        return APP_ARRANGE_ERR_RANGE;
    }

    app_arrange_timeline_t *tl = &state->timeline;
    tl->song_length_bars = song_length_bars;
    tl->playhead_bar = playhead_bar;

    if (tl->loop_end_bar > song_length_bars) {
        tl->loop_end_bar = song_length_bars;
    }
    if (tl->loop_start_bar > tl->loop_end_bar) {
        tl->loop_start_bar = tl->loop_end_bar;
    }
    if (tl->punch_out_bar > song_length_bars) {
        tl->punch_out_bar = song_length_bars;
    }
    if (tl->punch_in_bar > tl->punch_out_bar) {
        tl->punch_in_bar = tl->punch_out_bar;
    }
    if (state->steps.bar_index >= song_length_bars) {
        state->steps.bar_index = (uint16_t)(song_length_bars - 1u);
    }

    s61_assert(tl->playhead_bar <= tl->song_length_bars);
    s61_assert(tl->loop_start_bar <= tl->loop_end_bar);
    s61_assert(state->steps.bar_index < tl->song_length_bars);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_loop(
    app_pages_arrange_t *state,
    uint16_t start_bar,
    uint16_t end_bar,
    bool enabled)
{
    s61_assert(state != NULL);
    s61_assert(state->timeline.song_length_bars >= APP_ARRANGE_BARS_MIN);

    if (start_bar < APP_ARRANGE_BARS_MIN || end_bar > state->timeline.song_length_bars) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (start_bar > end_bar) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->timeline.loop_start_bar = start_bar;
    state->timeline.loop_end_bar = end_bar;
    state->timeline.loop_enabled = enabled;

    s61_assert(state->timeline.loop_start_bar <= state->timeline.loop_end_bar);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_punch(
    app_pages_arrange_t *state,
    uint16_t in_bar,
    uint16_t out_bar,
    bool enabled)
{
    s61_assert(state != NULL);
    s61_assert(state->timeline.song_length_bars >= APP_ARRANGE_BARS_MIN);

    if (in_bar < APP_ARRANGE_BARS_MIN || out_bar > state->timeline.song_length_bars) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (in_bar > out_bar) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->timeline.punch_in_bar = in_bar;
    state->timeline.punch_out_bar = out_bar;
    state->timeline.punch_enabled = enabled;

    s61_assert(state->timeline.punch_in_bar <= state->timeline.punch_out_bar);
    return APP_ARRANGE_OK;
}

bool app_pages_arrange_toggle_loop(app_pages_arrange_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->timeline.loop_start_bar <= state->timeline.loop_end_bar);

    state->timeline.loop_enabled = !state->timeline.loop_enabled;
    return state->timeline.loop_enabled;
}

bool app_pages_arrange_toggle_punch(app_pages_arrange_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->timeline.punch_in_bar <= state->timeline.punch_out_bar);

    state->timeline.punch_enabled = !state->timeline.punch_enabled;
    return state->timeline.punch_enabled;
}

void app_pages_arrange_move_playhead(
    app_pages_arrange_t *state,
    int16_t delta_bars)
{
    s61_assert(state != NULL);
    s61_assert(state->timeline.song_length_bars >= APP_ARRANGE_BARS_MIN);

    int32_t next_bar = (int32_t)state->timeline.playhead_bar + (int32_t)delta_bars;
    if (next_bar < (int32_t)APP_ARRANGE_BARS_MIN) {
        next_bar = (int32_t)APP_ARRANGE_BARS_MIN;
    } else if (next_bar > (int32_t)state->timeline.song_length_bars) {
        next_bar = (int32_t)state->timeline.song_length_bars;
    }

    state->timeline.playhead_bar = (uint16_t)next_bar;
    s61_assert(state->timeline.playhead_bar >= APP_ARRANGE_BARS_MIN);
    s61_assert(state->timeline.playhead_bar <= state->timeline.song_length_bars);
}

app_arrange_status_t app_pages_arrange_set_note(
    app_pages_arrange_t *state,
    uint8_t pitch,
    uint32_t position_ticks,
    uint32_t length_ticks,
    uint8_t velocity,
    uint16_t note_count)
{
    s61_assert(state != NULL);

    if (pitch > APP_NOTES_PITCH_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (position_ticks > APP_NOTES_TICKS_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (length_ticks < APP_NOTES_TICKS_LEN_MIN || length_ticks > APP_NOTES_TICKS_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (velocity < APP_NOTES_VELOCITY_MIN || velocity > APP_NOTES_VELOCITY_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (note_count > APP_NOTES_COUNT_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->notes.selected_pitch = pitch;
    state->notes.position_ticks = position_ticks;
    state->notes.length_ticks = length_ticks;
    state->notes.velocity = velocity;
    state->notes.note_count = note_count;

    s61_assert(state->notes.selected_pitch <= APP_NOTES_PITCH_MAX);
    s61_assert(state->notes.velocity >= APP_NOTES_VELOCITY_MIN);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_roll_view(
    app_pages_arrange_t *state,
    uint8_t low_note,
    uint8_t rows,
    bool is_pads)
{
    s61_assert(state != NULL);

    if (low_note > APP_NOTES_PITCH_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (rows < APP_NOTES_ROLL_ROWS_MIN || rows > APP_NOTES_ROLL_ROWS_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->notes.roll_low_note = low_note;
    state->notes.roll_rows = rows;
    state->notes.roll_is_pads = is_pads;
    state->notes.roll_view_custom = true;

    s61_assert(state->notes.roll_low_note <= APP_NOTES_PITCH_MAX);
    s61_assert(state->notes.roll_rows >= APP_NOTES_ROLL_ROWS_MIN);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_roll_slot(
    app_pages_arrange_t *state,
    uint8_t slot_idx,
    const char *encoded_items)
{
    s61_assert(state != NULL);
    s61_assert(encoded_items != NULL);

    if (slot_idx >= APP_NOTES_ROLL_SLOT_COUNT) {
        return APP_ARRANGE_ERR_RANGE;
    }

    app_pages_arrange_copy_text(
        state->notes.roll_items[slot_idx],
        sizeof(state->notes.roll_items[slot_idx]),
        encoded_items);
    return APP_ARRANGE_OK;
}

void app_pages_arrange_clear_roll_slots(app_pages_arrange_t *state)
{
    s61_assert(state != NULL);

    (void)memset(state->notes.roll_items, 0, sizeof(state->notes.roll_items));
    s61_assert(state->notes.roll_items[0][0] == '\0');
}

app_arrange_status_t app_pages_arrange_transpose_note(
    app_pages_arrange_t *state,
    int8_t delta_semitones)
{
    s61_assert(state != NULL);
    s61_assert(state->notes.selected_pitch <= APP_NOTES_PITCH_MAX);

    if (state->notes.note_count == 0u) {
        return APP_ARRANGE_ERR_EMPTY;
    }

    int32_t next_pitch = (int32_t)state->notes.selected_pitch + (int32_t)delta_semitones;
    if (next_pitch < 0) {
        next_pitch = 0;
    } else if (next_pitch > (int32_t)APP_NOTES_PITCH_MAX) {
        next_pitch = (int32_t)APP_NOTES_PITCH_MAX;
    }

    state->notes.selected_pitch = (uint8_t)next_pitch;
    s61_assert(state->notes.selected_pitch <= APP_NOTES_PITCH_MAX);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_adjust_note_velocity(
    app_pages_arrange_t *state,
    int8_t delta_velocity)
{
    s61_assert(state != NULL);
    s61_assert(state->notes.velocity >= APP_NOTES_VELOCITY_MIN);

    if (state->notes.note_count == 0u) {
        return APP_ARRANGE_ERR_EMPTY;
    }

    int32_t next_vel = (int32_t)state->notes.velocity + (int32_t)delta_velocity;
    if (next_vel < (int32_t)APP_NOTES_VELOCITY_MIN) {
        next_vel = (int32_t)APP_NOTES_VELOCITY_MIN;
    } else if (next_vel > (int32_t)APP_NOTES_VELOCITY_MAX) {
        next_vel = (int32_t)APP_NOTES_VELOCITY_MAX;
    }

    state->notes.velocity = (uint8_t)next_vel;
    s61_assert(state->notes.velocity >= APP_NOTES_VELOCITY_MIN);
    s61_assert(state->notes.velocity <= APP_NOTES_VELOCITY_MAX);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_sequence(
    app_pages_arrange_t *state,
    uint8_t sequence_index,
    const char *name,
    uint16_t bar_count)
{
    s61_assert(state != NULL);
    s61_assert(name != NULL);

    if (sequence_index >= APP_SEQUENCE_VISIBLE_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (bar_count > APP_ARRANGE_BARS_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }

    app_sequence_slot_t *seq = &state->sequences[sequence_index];
    seq->is_used = (name[0] != '\0' && bar_count >= APP_ARRANGE_BARS_MIN);
    seq->bar_count = seq->is_used ? bar_count : 0u;
    app_pages_arrange_copy_text(seq->name, sizeof(seq->name), seq->is_used ? name : "");

    s61_assert(!seq->is_used || seq->bar_count >= APP_ARRANGE_BARS_MIN);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_select_sequence(
    app_pages_arrange_t *state,
    uint8_t sequence_index)
{
    s61_assert(state != NULL);
    s61_assert(state->active_sequence_index < APP_SEQUENCE_VISIBLE_MAX);

    if (sequence_index >= APP_SEQUENCE_VISIBLE_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (!state->sequences[sequence_index].is_used) {
        return APP_ARRANGE_ERR_EMPTY;
    }

    state->active_sequence_index = sequence_index;
    state->focus_sequence_index = sequence_index;
    s61_assert(state->active_sequence_index < APP_SEQUENCE_VISIBLE_MAX);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_move_sequence_cursor(
    app_pages_arrange_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->focus_sequence_index < APP_SEQUENCE_VISIBLE_MAX);

    int32_t next_idx = (int32_t)state->focus_sequence_index + (int32_t)delta;
    if (next_idx < 0) {
        next_idx = 0;
    } else if (next_idx >= (int32_t)APP_SEQUENCE_VISIBLE_MAX) {
        next_idx = (int32_t)APP_SEQUENCE_VISIBLE_MAX - 1;
    }

    state->focus_sequence_index = (uint8_t)next_idx;
    s61_assert(state->focus_sequence_index < APP_SEQUENCE_VISIBLE_MAX);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_add_song_step(
    app_pages_arrange_t *state,
    uint8_t sequence_index,
    uint8_t repeat_count)
{
    s61_assert(state != NULL);
    s61_assert(state->song_step_count <= APP_SONG_STEP_MAX);

    if (state->song_step_count >= APP_SONG_STEP_MAX) {
        return APP_ARRANGE_ERR_FULL;
    }
    if (sequence_index >= APP_SEQUENCE_VISIBLE_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (repeat_count < APP_SONG_REPEAT_MIN || repeat_count > APP_SONG_REPEAT_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }

    uint8_t step_idx = state->song_step_count;
    state->song_steps[step_idx].is_used = true;
    state->song_steps[step_idx].sequence_index = sequence_index;
    state->song_steps[step_idx].repeat_count = repeat_count;
    state->song_step_count = (uint8_t)(step_idx + 1u);

    s61_assert(state->song_step_count <= APP_SONG_STEP_MAX);
    return APP_ARRANGE_OK;
}

void app_pages_arrange_clear_song(app_pages_arrange_t *state)
{
    s61_assert(state != NULL);
    s61_assert(state->song_step_count <= APP_SONG_STEP_MAX);

    (void)memset(state->song_steps, 0, sizeof(state->song_steps));
    state->song_step_count = 0u;
    state->selected_song_step_index = 0u;

    s61_assert(state->song_step_count == 0u);
    s61_assert(!state->song_steps[0].is_used);
}

app_arrange_status_t app_pages_arrange_set_song_step_repeats(
    app_pages_arrange_t *state,
    uint8_t step_index,
    uint8_t repeat_count)
{
    s61_assert(state != NULL);
    s61_assert(state->song_step_count <= APP_SONG_STEP_MAX);

    if (step_index >= state->song_step_count) {
        return APP_ARRANGE_ERR_RANGE;
    }
    if (repeat_count < APP_SONG_REPEAT_MIN || repeat_count > APP_SONG_REPEAT_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->song_steps[step_index].repeat_count = repeat_count;
    s61_assert(state->song_steps[step_index].repeat_count >= APP_SONG_REPEAT_MIN);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_select_song_step(
    app_pages_arrange_t *state,
    uint8_t step_index)
{
    s61_assert(state != NULL);
    s61_assert(state->song_step_count <= APP_SONG_STEP_MAX);

    if (state->song_step_count == 0u) {
        return APP_ARRANGE_ERR_EMPTY;
    }
    if (step_index >= state->song_step_count) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->selected_song_step_index = step_index;
    s61_assert(state->selected_song_step_index < state->song_step_count);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_move_song_step(
    app_pages_arrange_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->song_step_count <= APP_SONG_STEP_MAX);

    if (state->song_step_count == 0u) {
        return APP_ARRANGE_ERR_EMPTY;
    }

    int32_t next_idx = (int32_t)state->selected_song_step_index + (int32_t)delta;
    if (next_idx < 0) {
        next_idx = 0;
    } else if (next_idx >= (int32_t)state->song_step_count) {
        next_idx = (int32_t)state->song_step_count - 1;
    }

    state->selected_song_step_index = (uint8_t)next_idx;
    s61_assert(state->selected_song_step_index < state->song_step_count);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_step_page(
    app_pages_arrange_t *state,
    uint8_t step_page)
{
    s61_assert(state != NULL);
    s61_assert(state->steps.step_page < APP_STEPS_PAGE_COUNT);

    if (step_page >= APP_STEPS_PAGE_COUNT) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->steps.step_page = step_page;
    s61_assert(state->steps.step_page < APP_STEPS_PAGE_COUNT);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_toggle_step(
    app_pages_arrange_t *state,
    uint8_t f_key,
    uint8_t *step_index_out,
    bool *enabled_out)
{
    s61_assert(state != NULL);
    s61_assert(state->steps.step_page < APP_STEPS_PAGE_COUNT);

    if (f_key >= APP_STEPS_PAGE_SIZE) {
        return APP_ARRANGE_ERR_RANGE;
    }

    uint8_t step_idx = (uint8_t)((state->steps.step_page * APP_STEPS_PAGE_SIZE) + f_key);
    uint16_t bit = (uint16_t)(1u << step_idx);
    state->steps.step_mask ^= bit;
    bool enabled = (state->steps.step_mask & bit) != 0u;
    if (enabled && state->steps.step_vel[step_idx] == 0u) {
        state->steps.step_vel[step_idx] = APP_STEPS_VELOCITY_DEFAULT;
    }

    if (step_index_out != NULL) {
        *step_index_out = step_idx;
    }
    if (enabled_out != NULL) {
        *enabled_out = enabled;
    }

    s61_assert(step_idx < APP_STEPS_COUNT);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_step_velocity(
    app_pages_arrange_t *state,
    uint8_t step_index,
    uint8_t velocity)
{
    s61_assert(state != NULL);

    if (step_index >= APP_STEPS_COUNT || velocity > APP_NOTES_VELOCITY_MAX) {
        return APP_ARRANGE_ERR_RANGE;
    }

    uint16_t bit = (uint16_t)(1u << step_index);
    state->steps.step_vel[step_index] = velocity;
    if (velocity == 0u) {
        state->steps.step_mask &= (uint16_t)(~bit);
    } else {
        state->steps.step_mask |= bit;
    }

    s61_assert(state->steps.step_vel[step_index] <= APP_NOTES_VELOCITY_MAX);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_set_step_playhead(
    app_pages_arrange_t *state,
    uint8_t step_index)
{
    s61_assert(state != NULL);

    if (step_index >= APP_STEPS_COUNT && step_index != APP_STEPS_PLAYHEAD_NONE) {
        return APP_ARRANGE_ERR_RANGE;
    }

    state->steps.playhead_step = step_index;
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_step_pad(
    app_pages_arrange_t *state,
    int8_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->steps.selected_pad <= APP_STEPS_PAD_MAX);

    int32_t next_pad = (int32_t)state->steps.selected_pad + (int32_t)delta;
    if (next_pad < 0) {
        next_pad = 0;
    } else if (next_pad > (int32_t)APP_STEPS_PAD_MAX) {
        next_pad = (int32_t)APP_STEPS_PAD_MAX;
    }

    state->steps.selected_pad = (uint8_t)next_pad;
    s61_assert(state->steps.selected_pad <= APP_STEPS_PAD_MAX);
    return APP_ARRANGE_OK;
}

app_arrange_status_t app_pages_arrange_step_bar(
    app_pages_arrange_t *state,
    int16_t delta)
{
    s61_assert(state != NULL);
    s61_assert(state->timeline.song_length_bars >= APP_ARRANGE_BARS_MIN);

    int32_t max_bar_idx = (int32_t)state->timeline.song_length_bars - 1;
    int32_t next_bar = (int32_t)state->steps.bar_index + (int32_t)delta;
    if (next_bar < 0) {
        next_bar = 0;
    } else if (next_bar > max_bar_idx) {
        next_bar = max_bar_idx;
    }

    state->steps.bar_index = (uint16_t)next_bar;
    s61_assert(state->steps.bar_index < state->timeline.song_length_bars);
    return APP_ARRANGE_OK;
}

bool app_pages_arrange_confirm(
    app_pages_arrange_t *state,
    app_arrange_op_t *op_out,
    uint8_t *arg_out)
{
    s61_assert(state != NULL);
    s61_assert(op_out != NULL);
    s61_assert(arg_out != NULL);
    s61_assert(state->active_page < APP_ARRANGE_PAGE_COUNT);

    *op_out = APP_ARRANGE_OP_NONE;
    *arg_out = 0u;

    if (state->active_page == APP_ARRANGE_PAGE_SEQUENCES) {
        uint8_t focus = state->focus_sequence_index;
        s61_assert(focus < APP_SEQUENCE_VISIBLE_MAX);
        if (!state->sequences[focus].is_used) {
            return false;
        }
        state->active_sequence_index = focus;
        *op_out = APP_ARRANGE_OP_SELECT_SEQUENCE;
        *arg_out = focus;
        return true;
    }

    if (state->active_page == APP_ARRANGE_PAGE_SONG) {
        if (state->song_step_count == 0u) {
            return false;
        }
        uint8_t step_idx = state->selected_song_step_index;
        s61_assert(step_idx < state->song_step_count);
        if (!state->song_steps[step_idx].is_used) {
            return false;
        }
        *op_out = APP_ARRANGE_OP_SELECT_SONG_STEP;
        *arg_out = step_idx;
        return true;
    }

    if (state->active_page == APP_ARRANGE_PAGE_ARRANGE) {
        bool enabled = app_pages_arrange_toggle_loop(state);
        *op_out = APP_ARRANGE_OP_TOGGLE_LOOP;
        *arg_out = enabled ? 1u : 0u;
        return true;
    }

    return false;
}

void app_pages_arrange_render_slots(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);
    s61_assert(state->active_page < APP_ARRANGE_PAGE_COUNT);

    if (state->active_page == APP_ARRANGE_PAGE_ARRANGE) {
        app_pages_arrange_render_timeline(state, sink, sink_ctx);
    } else if (state->active_page == APP_ARRANGE_PAGE_NOTES) {
        app_pages_arrange_render_notes(state, sink, sink_ctx);
    } else if (state->active_page == APP_ARRANGE_PAGE_SEQUENCES) {
        app_pages_arrange_render_sequences(state, sink, sink_ctx);
    } else if (state->active_page == APP_ARRANGE_PAGE_SONG) {
        app_pages_arrange_render_song(state, sink, sink_ctx);
    } else {
        app_pages_arrange_render_steps(state, sink, sink_ctx);
    }
}

static void app_pages_arrange_copy_text(char *target, size_t target_cap, const char *source)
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

static uint16_t app_pages_arrange_bar_to_px(uint16_t bar_edge, uint16_t song_length_bars)
{
    s61_assert(song_length_bars >= APP_ARRANGE_BARS_MIN);

    uint16_t clamped_edge = (bar_edge > song_length_bars) ? song_length_bars : bar_edge;
    uint32_t width = (uint32_t)APP_ARRANGE_TIMELINE_PX_MAX + 1u;
    uint32_t px = (((uint32_t)clamped_edge * width) + ((uint32_t)song_length_bars / 2u))
        / (uint32_t)song_length_bars;
    s61_assert(px <= width);
    return (uint16_t)px;
}

static void app_pages_arrange_render_timeline(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_arrange_timeline_t *tl = &state->timeline;
    s61_assert(tl->playhead_bar >= APP_ARRANGE_BARS_MIN);
    s61_assert(tl->loop_start_bar >= APP_ARRANGE_BARS_MIN);
    s61_assert(tl->punch_in_bar >= APP_ARRANGE_BARS_MIN);

    sink(sink_ctx, S_PAGE, "arrange");
    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "1 %u %u",
        (unsigned)tl->song_length_bars,
        (unsigned)tl->song_length_bars);
    sink(sink_ctx, S_SONG_VIEW, text_buf);

    uint16_t head_px = app_pages_arrange_bar_to_px(
        (uint16_t)(tl->playhead_bar - 1u),
        tl->song_length_bars);
    if (head_px > APP_ARRANGE_TIMELINE_PX_MAX) {
        head_px = APP_ARRANGE_TIMELINE_PX_MAX;
    }
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)head_px);
    sink(sink_ctx, S_SONG_HEAD, text_buf);

    sink(sink_ctx, S_LOOP, tl->loop_enabled ? "1" : "0");
    if (tl->loop_end_bar >= tl->loop_start_bar) {
        uint16_t loop_from = app_pages_arrange_bar_to_px(
            (uint16_t)(tl->loop_start_bar - 1u),
            tl->song_length_bars);
        uint16_t loop_to = app_pages_arrange_bar_to_px(
            tl->loop_end_bar,
            tl->song_length_bars);
        (void)snprintf(text_buf, sizeof(text_buf), "%u %u", (unsigned)loop_from, (unsigned)loop_to);
        sink(sink_ctx, S_SONG_LOOP, text_buf);
    } else {
        sink(sink_ctx, S_SONG_LOOP, "");
    }

    if (tl->punch_enabled && tl->punch_out_bar >= tl->punch_in_bar) {
        uint16_t punch_in = app_pages_arrange_bar_to_px(
            (uint16_t)(tl->punch_in_bar - 1u),
            tl->song_length_bars);
        uint16_t punch_out = app_pages_arrange_bar_to_px(
            tl->punch_out_bar,
            tl->song_length_bars);
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%u %u",
            (unsigned)punch_in,
            (unsigned)punch_out);
        sink(sink_ctx, S_SONG_PUNCH, text_buf);
    } else {
        sink(sink_ctx, S_SONG_PUNCH, "");
    }
    sink(sink_ctx, S_SONG_AWAY, "0");
}

static bool app_pages_arrange_has_roll_items(const app_arrange_notes_t *notes)
{
    s61_assert(notes != NULL);

    for (uint8_t slot_idx = 0u; slot_idx < APP_NOTES_ROLL_SLOT_COUNT; slot_idx++) {
        if (notes->roll_items[slot_idx][0] != '\0') {
            return true;
        }
    }
    return false;
}

static void app_pages_arrange_render_notes(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_arrange_notes_t *notes = &state->notes;
    bool has_items = app_pages_arrange_has_roll_items(notes);

    sink(sink_ctx, S_PAGE, "notes");
    sink(sink_ctx, S_ROLL_CLIP, "Arrangement");

    if (notes->note_count == 0u && !has_items) {
        sink(sink_ctx, S_ROLL_VIEW, "");
        sink(sink_ctx, S_ROLL_HEAD, "");
        sink(sink_ctx, S_ROLL_INFO, "");
        for (uint8_t slot_idx = 0u; slot_idx < APP_NOTES_ROLL_SLOT_COUNT; slot_idx++) {
            sink(sink_ctx, (uint16_t)(S_ROLL_ITEM + slot_idx), "");
        }
        sink(sink_ctx, S_HINT, "No notes");
        return;
    }

    uint8_t low_note = notes->roll_view_custom
        ? notes->roll_low_note
        : ((notes->selected_pitch >= 8u) ? (uint8_t)(notes->selected_pitch - 8u) : 0u);
    uint8_t rows = (notes->roll_rows >= APP_NOTES_ROLL_ROWS_MIN)
        ? notes->roll_rows
        : APP_NOTES_ROLL_ROWS_DEFAULT;
    uint8_t kind = notes->roll_is_pads ? 1u : 0u;
    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "%u %u 4 2 1 896 %u",
        (unsigned)low_note,
        (unsigned)rows,
        (unsigned)kind);
    sink(sink_ctx, S_ROLL_VIEW, text_buf);

    uint16_t head_px = (uint16_t)(notes->position_ticks % (APP_NOTES_ROLL_PX_MAX + 1u));
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)head_px);
    sink(sink_ctx, S_ROLL_HEAD, text_buf);

    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "N%u P%u L%u V%u",
        (unsigned)notes->selected_pitch,
        (unsigned)notes->position_ticks,
        (unsigned)notes->length_ticks,
        (unsigned)notes->velocity);
    sink(sink_ctx, S_ROLL_INFO, text_buf);

    for (uint8_t slot_idx = 0u; slot_idx < APP_NOTES_ROLL_SLOT_COUNT; slot_idx++) {
        sink(sink_ctx, (uint16_t)(S_ROLL_ITEM + slot_idx), notes->roll_items[slot_idx]);
    }
    sink(sink_ctx, S_HINT, "");
}

static void app_pages_arrange_render_sequences(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    sink(sink_ctx, S_PAGE, "sequences");

    for (uint8_t seq_idx = 0u; seq_idx < APP_SEQUENCE_VISIBLE_MAX; seq_idx++) {
        const app_sequence_slot_t *seq = &state->sequences[seq_idx];
        uint16_t slot = (seq_idx < APP_SEQUENCE_BANK_HALF)
            ? (uint16_t)(S_SEQ_CARD + seq_idx)
            : (uint16_t)(S_SEQ_OTHER + (seq_idx - APP_SEQUENCE_BANK_HALF));
        if (!seq->is_used) {
            sink(sink_ctx, slot, "");
            continue;
        }

        char letters[5];
        uint8_t len = 0u;
        letters[len++] = 'u';
        if (seq_idx == state->active_sequence_index) {
            letters[len++] = 'c';
        }
        if (seq_idx == state->focus_sequence_index) {
            letters[len++] = 'f';
        }
        letters[len] = '\0';

        if (seq_idx < APP_SEQUENCE_BANK_HALF) {
            (void)snprintf(
                text_buf,
                sizeof(text_buf),
                "%u %s %u -",
                (unsigned)(seq_idx + 1u),
                letters,
                (unsigned)seq->bar_count);
        } else {
            (void)snprintf(text_buf, sizeof(text_buf), "%u %s", (unsigned)(seq_idx + 1u), letters);
        }
        sink(sink_ctx, slot, text_buf);
    }

    const app_sequence_slot_t *active = &state->sequences[state->active_sequence_index];
    sink(sink_ctx, S_SEQ_SAY, active->is_used ? active->name : "");
    sink(sink_ctx, S_SEQ_PROGRESS, "0");
}

static void app_pages_arrange_render_song(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    sink(sink_ctx, S_PAGE, "song");

    for (uint8_t step_idx = 0u; step_idx < APP_SONG_STEP_MAX; step_idx++) {
        uint16_t slot = (uint16_t)(S_SEQ_STEP + step_idx);
        if (step_idx >= state->song_step_count || !state->song_steps[step_idx].is_used) {
            sink(sink_ctx, slot, "");
            continue;
        }

        const app_song_step_t *step = &state->song_steps[step_idx];
        const char *letters = (step_idx == state->selected_song_step_index) ? "f" : "-";
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%u %u %u %s 0",
            (unsigned)(step_idx + 1u),
            (unsigned)(step->sequence_index + 1u),
            (unsigned)step->repeat_count,
            letters);
        sink(sink_ctx, slot, text_buf);
    }

    if (state->song_step_count > 0u) {
        (void)snprintf(text_buf, sizeof(text_buf), "Steps %u", (unsigned)state->song_step_count);
        sink(sink_ctx, S_SEQ_SAY, text_buf);
    } else {
        sink(sink_ctx, S_SEQ_SAY, "Empty");
    }
    sink(sink_ctx, S_SEQ_PROGRESS, "0");
}

static void app_pages_arrange_render_steps(
    const app_pages_arrange_t *state,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(state != NULL);
    s61_assert(sink != NULL);
    s61_assert(state->steps.step_page < APP_STEPS_PAGE_COUNT);
    s61_assert(state->steps.selected_pad <= APP_STEPS_PAD_MAX);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_arrange_steps_t *steps = &state->steps;

    sink(sink_ctx, S_PAGE, "steps");
    sink(sink_ctx, S_STEP_PAGE, (steps->step_page == 0u) ? "1" : "2");

    for (uint8_t step_idx = 0u; step_idx < APP_STEPS_COUNT; step_idx++) {
        uint16_t slot = (uint16_t)(S_STEP + step_idx);
        if ((steps->step_mask & (uint16_t)(1u << step_idx)) != 0u) {
            uint8_t vel = steps->step_vel[step_idx];
            uint8_t pct = (uint8_t)((((uint16_t)vel * 100u) + 63u) / 127u);
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)pct);
            sink(sink_ctx, slot, text_buf);
        } else {
            sink(sink_ctx, slot, "");
        }
    }

    if (steps->playhead_step < APP_STEPS_COUNT) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)steps->playhead_step);
        sink(sink_ctx, S_STEP_NOW, text_buf);
    } else {
        sink(sink_ctx, S_STEP_NOW, "");
    }

    char bank = (char)('A' + (steps->selected_pad / 16u));
    uint8_t pad_num = (uint8_t)((steps->selected_pad % 16u) + 1u);
    (void)snprintf(text_buf, sizeof(text_buf), "%c%02u", bank, (unsigned)pad_num);
    sink(sink_ctx, S_PAD, text_buf);

    (void)snprintf(text_buf, sizeof(text_buf), "Bar %u", (unsigned)(steps->bar_index + 1u));
    sink(sink_ctx, S_PARAMETER, text_buf);
}
