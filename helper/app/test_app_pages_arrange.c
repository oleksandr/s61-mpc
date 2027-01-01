#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_pages_arrange.h"
#include "s61_assert.h"
#include "screens.h"

typedef struct {
    char slots[SLOT_COUNT][APP_SLOT_TEXT_BYTES_MAX];
    bool seen[SLOT_COUNT];
} test_slot_capture_t;

static test_slot_capture_t g_capture;

static void test_slot_sink(void *ctx, uint16_t slot, const char *text)
{
    s61_assert(ctx != NULL);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL);

    test_slot_capture_t *cap = (test_slot_capture_t *)ctx;
    size_t len = strlen(text);
    if (len >= APP_SLOT_TEXT_BYTES_MAX) {
        len = APP_SLOT_TEXT_BYTES_MAX - 1u;
    }
    if (len > 0u) {
        (void)memcpy(cap->slots[slot], text, len);
    }
    cap->slots[slot][len] = '\0';
    cap->seen[slot] = true;
}

static void test_capture_reset(test_slot_capture_t *cap)
{
    s61_assert(cap != NULL);
    (void)memset(cap, 0, sizeof(*cap));
}

static void test_arrange_timeline_and_clamping(void)
{
    app_pages_arrange_t state;
    app_pages_arrange_init(&state);

    /* Negative space: invalid page, length, playhead, loop/punch ranges. */
    s61_assert(app_pages_arrange_set_page(&state, APP_ARRANGE_PAGE_COUNT) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_set_timeline(&state, 0u, 1u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_set_timeline(&state, 1000u, 1u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_set_timeline(&state, 16u, 17u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_set_loop(&state, 8u, 4u, true) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_set_loop(&state, 1u, 17u, true) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_set_punch(&state, 5u, 2u, true) == APP_ARRANGE_ERR_RANGE);

    /* Positive space: set timeline, loop, punch, and clamp playhead. */
    s61_assert(app_pages_arrange_set_timeline(&state, 32u, 16u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_set_loop(&state, 4u, 12u, true) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_set_punch(&state, 5u, 9u, true) == APP_ARRANGE_OK);

    app_pages_arrange_move_playhead(&state, -100);
    s61_assert(state.timeline.playhead_bar == 1u);
    app_pages_arrange_move_playhead(&state, 100);
    s61_assert(state.timeline.playhead_bar == 32u);

    test_capture_reset(&g_capture);
    app_pages_arrange_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "arrange") == 0);
    s61_assert(strcmp(g_capture.slots[S_SONG_VIEW], "1 32 32") == 0);
    s61_assert(strcmp(g_capture.slots[S_SONG_HEAD], "959") == 0);
    s61_assert(strcmp(g_capture.slots[S_LOOP], "1") == 0);
    s61_assert(g_capture.slots[S_SONG_LOOP][0] != '\0');
    s61_assert(g_capture.slots[S_SONG_PUNCH][0] != '\0');

    /* Shrinking timeline clamps loop and punch end bars. */
    s61_assert(app_pages_arrange_set_timeline(&state, 8u, 4u) == APP_ARRANGE_OK);
    s61_assert(state.timeline.loop_end_bar == 8u);
    s61_assert(state.timeline.punch_out_bar == 8u);
}

static void test_notes_empty_and_editing(void)
{
    app_pages_arrange_t state;
    app_pages_arrange_init(&state);
    s61_assert(app_pages_arrange_set_page(&state, APP_ARRANGE_PAGE_NOTES) == APP_ARRANGE_OK);

    /* Negative space: empty note edits and out-of-range fields. */
    s61_assert(app_pages_arrange_transpose_note(&state, 2) == APP_ARRANGE_ERR_EMPTY);
    s61_assert(app_pages_arrange_adjust_note_velocity(&state, 10) == APP_ARRANGE_ERR_EMPTY);
    s61_assert(
        app_pages_arrange_set_note(&state, 128u, 0u, 480u, 100u, 1u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(
        app_pages_arrange_set_note(&state, 60u, 0u, 0u, 100u, 1u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(
        app_pages_arrange_set_note(&state, 60u, 0u, 480u, 0u, 1u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(
        app_pages_arrange_set_note(&state, 60u, 0u, 480u, 128u, 1u) == APP_ARRANGE_ERR_RANGE);

    test_capture_reset(&g_capture);
    app_pages_arrange_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "notes") == 0);
    s61_assert(strcmp(g_capture.slots[S_ROLL_VIEW], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT], "No notes") == 0);

    /* Positive space + clamping at boundaries. */
    s61_assert(app_pages_arrange_set_note(&state, 60u, 960u, 480u, 100u, 4u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_transpose_note(&state, 100) == APP_ARRANGE_OK);
    s61_assert(state.notes.selected_pitch == APP_NOTES_PITCH_MAX);
    s61_assert(app_pages_arrange_transpose_note(&state, -127) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_transpose_note(&state, -10) == APP_ARRANGE_OK);
    s61_assert(state.notes.selected_pitch == 0u);

    s61_assert(app_pages_arrange_adjust_note_velocity(&state, -120) == APP_ARRANGE_OK);
    s61_assert(state.notes.velocity == APP_NOTES_VELOCITY_MIN);
    s61_assert(app_pages_arrange_adjust_note_velocity(&state, 127) == APP_ARRANGE_OK);
    s61_assert(state.notes.velocity == APP_NOTES_VELOCITY_MAX);

    test_capture_reset(&g_capture);
    app_pages_arrange_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "notes") == 0);
    s61_assert(strcmp(g_capture.slots[S_ROLL_INFO], "N0 P960 L480 V127") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT], "") == 0);
}

static void test_sequences_and_song_steps(void)
{
    app_pages_arrange_t state;
    app_pages_arrange_init(&state);

    /* Negative space: invalid sequence indices and empty selection. */
    s61_assert(
        app_pages_arrange_set_sequence(&state, APP_SEQUENCE_VISIBLE_MAX, "Intro", 4u)
        == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_select_sequence(&state, 0u) == APP_ARRANGE_ERR_EMPTY);
    s61_assert(
        app_pages_arrange_select_sequence(&state, APP_SEQUENCE_VISIBLE_MAX)
        == APP_ARRANGE_ERR_RANGE);

    /* Populate sequences across both halves (0..7 and 8..15). */
    s61_assert(app_pages_arrange_set_sequence(&state, 0u, "Intro", 4u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_set_sequence(&state, 9u, "Bridge", 8u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_select_sequence(&state, 0u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_move_sequence_cursor(&state, -5) == APP_ARRANGE_OK);
    s61_assert(state.focus_sequence_index == 0u);
    s61_assert(app_pages_arrange_move_sequence_cursor(&state, 30) == APP_ARRANGE_OK);
    s61_assert(state.focus_sequence_index == APP_SEQUENCE_VISIBLE_MAX - 1u);

    s61_assert(app_pages_arrange_set_page(&state, APP_ARRANGE_PAGE_SEQUENCES) == APP_ARRANGE_OK);
    test_capture_reset(&g_capture);
    app_pages_arrange_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "sequences") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEQ_CARD + 0u], "1 uc 4 -") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEQ_OTHER + 1u], "10 u") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEQ_SAY], "Intro") == 0);

    /* Song page: empty navigation and invalid repeat counts. */
    s61_assert(app_pages_arrange_set_page(&state, APP_ARRANGE_PAGE_SONG) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_select_song_step(&state, 0u) == APP_ARRANGE_ERR_EMPTY);
    s61_assert(app_pages_arrange_move_song_step(&state, 1) == APP_ARRANGE_ERR_EMPTY);
    s61_assert(app_pages_arrange_add_song_step(&state, 0u, 0u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_add_song_step(&state, 0u, 100u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(
        app_pages_arrange_add_song_step(&state, APP_SEQUENCE_VISIBLE_MAX, 2u)
        == APP_ARRANGE_ERR_RANGE);

    /* Fill all 16 song steps and verify APP_ARRANGE_ERR_FULL on 17th. */
    for (uint8_t step_idx = 0u; step_idx < APP_SONG_STEP_MAX; step_idx++) {
        s61_assert(
            app_pages_arrange_add_song_step(&state, (uint8_t)(step_idx % 2u), 2u)
            == APP_ARRANGE_OK);
    }
    s61_assert(app_pages_arrange_add_song_step(&state, 0u, 1u) == APP_ARRANGE_ERR_FULL);
    s61_assert(app_pages_arrange_set_song_step_repeats(&state, 0u, 4u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_set_song_step_repeats(&state, 16u, 4u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_select_song_step(&state, 16u) == APP_ARRANGE_ERR_RANGE);
    s61_assert(app_pages_arrange_move_song_step(&state, 50) == APP_ARRANGE_OK);
    s61_assert(state.selected_song_step_index == APP_SONG_STEP_MAX - 1u);

    test_capture_reset(&g_capture);
    app_pages_arrange_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "song") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEQ_STEP + 0u], "1 1 4 - 0") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEQ_STEP + 15u], "16 2 2 f 0") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEQ_SAY], "Steps 16") == 0);
}

int main(void)
{
    test_arrange_timeline_and_clamping();
    test_notes_empty_and_editing();
    test_sequences_and_song_steps();
    (void)printf("test_app_pages_arrange: all tests passed\n");
    return 0;
}
