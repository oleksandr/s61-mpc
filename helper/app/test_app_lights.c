#include <stdio.h>
#include <string.h>

#include "app/app_lights.h"
#include "s61_assert.h"

static void assert_all_zero(const uint8_t *bytes, size_t bytes_len)
{
    s61_assert(bytes != NULL);
    for (size_t byte_index = 0u; byte_index < bytes_len; byte_index++) {
        s61_assert(bytes[byte_index] == 0u);
    }
}

static void test_init_and_dirty_suppression(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S61, 36u);

    uint8_t button_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t key_report[APP_LIGHTS_KEY_REPORT_BYTES];
    (void)memset(button_report, 0xAA, sizeof(button_report));
    (void)memset(key_report, 0xBB, sizeof(key_report));

    s61_assert(!app_lights_build_button_report(&lights, button_report, false));
    s61_assert(!app_lights_build_key_report(&lights, key_report, false));
    s61_assert(button_report[0] == 0xAAu);
    s61_assert(key_report[0] == 0xBBu);

    /* Setting and reverting before flush must not waste USB bandwidth. */
    app_lights_set_button(&lights, 5u, 7u);
    app_lights_set_button(&lights, 5u, APP_LIGHTS_COLOR_OFF);
    s61_assert(!app_lights_build_button_report(&lights, button_report, false));

    /* Forced build always populates full zero-padded HID reports. */
    s61_assert(app_lights_build_button_report(&lights, button_report, true));
    s61_assert(button_report[0] == APP_LIGHTS_BUTTON_REPORT_ID);
    assert_all_zero(button_report + 1u, APP_LIGHTS_BUTTON_REPORT_BYTES - 1u);

    s61_assert(app_lights_build_key_report(&lights, key_report, true));
    s61_assert(key_report[0] == APP_LIGHTS_KEY_REPORT_ID);
    assert_all_zero(key_report + 1u, APP_LIGHTS_KEY_REPORT_BYTES - 1u);
}

static void test_button_report_layout_and_dirty_clear(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S61, 36u);

    app_lights_set_button(&lights, 0u, 15u);
    app_lights_set_button(&lights, 43u, 7u);
    app_lights_set_button(&lights, 44u, 31u);
    app_lights_set_button(&lights, 68u, APP_LIGHTS_COLOR_DIRECT_MAX);

    uint8_t report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    s61_assert(app_lights_build_button_report(&lights, report, false));
    s61_assert(report[0] == APP_LIGHTS_BUTTON_REPORT_ID);
    s61_assert(report[1] == 15u);
    s61_assert(report[44] == 7u);
    s61_assert(report[45] == 31u);
    s61_assert(report[69] == APP_LIGHTS_COLOR_DIRECT_MAX);
    assert_all_zero(report + 70u, APP_LIGHTS_BUTTON_REPORT_BYTES - 70u);

    s61_assert(!app_lights_build_button_report(&lights, report, false));
    s61_assert(app_lights_build_button_report(&lights, report, true));
    s61_assert(report[69] == APP_LIGHTS_COLOR_DIRECT_MAX);
}

static void test_encoder_ring_white_vs_red(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S61, 36u);

    uint8_t report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t white_dim = (uint8_t)(APP_LIGHTS_COLOR_WHITE_HUE * 4u + 1u);
    uint8_t white_bright = (uint8_t)(APP_LIGHTS_COLOR_WHITE_HUE * 4u + 3u);
    uint8_t red_dim = (uint8_t)(APP_LIGHTS_COLOR_RED_HUE * 4u + 1u);
    uint8_t red_bright = (uint8_t)(APP_LIGHTS_COLOR_RED_HUE * 4u + 3u);

    /* S61 page mode: white directional ring. */
    uint8_t mask_lr = (uint8_t)(APP_LIGHTS_ENCODER_DIR_LEFT | APP_LIGHTS_ENCODER_DIR_RIGHT);
    app_lights_set_encoder_ring(&lights, false, mask_lr);
    s61_assert(app_lights_build_button_report(&lights, report, false));
    s61_assert(report[1u + APP_LIGHTS_ENCODER_LEFT_INDEX] == white_bright);
    s61_assert(report[1u + APP_LIGHTS_ENCODER_UP_INDEX] == white_dim);
    s61_assert(report[1u + APP_LIGHTS_ENCODER_DOWN_INDEX] == white_dim);
    s61_assert(report[1u + APP_LIGHTS_ENCODER_RIGHT_INDEX] == white_bright);

    /* MPC mode: red directional ring. */
    uint8_t mask_ud = (uint8_t)(APP_LIGHTS_ENCODER_DIR_UP | APP_LIGHTS_ENCODER_DIR_DOWN);
    app_lights_set_encoder_ring(&lights, true, mask_ud);
    s61_assert(app_lights_build_button_report(&lights, report, false));
    s61_assert(report[1u + APP_LIGHTS_ENCODER_LEFT_INDEX] == red_dim);
    s61_assert(report[1u + APP_LIGHTS_ENCODER_UP_INDEX] == red_bright);
    s61_assert(report[1u + APP_LIGHTS_ENCODER_DOWN_INDEX] == red_bright);
    s61_assert(report[1u + APP_LIGHTS_ENCODER_RIGHT_INDEX] == red_dim);

    /* No-op identical update must stay clean. */
    app_lights_set_encoder_ring(&lights, true, mask_ud);
    s61_assert(!app_lights_build_button_report(&lights, report, false));
}

static void test_strip_bar_bounds_and_updates(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S61, 36u);
    app_lights_set_button(&lights, 29u, 7u);

    uint8_t report[APP_LIGHTS_BUTTON_REPORT_BYTES];

    app_lights_set_strip_bar(&lights, 0u, 31u);
    s61_assert(app_lights_build_button_report(&lights, report, false));
    s61_assert(report[1u + 29u] == 7u);
    s61_assert(report[1u + APP_LIGHTS_STRIP_FIRST_INDEX] == 31u);
    assert_all_zero(report + 1u + APP_LIGHTS_STRIP_FIRST_INDEX + 1u, APP_LIGHTS_STRIP_COUNT - 1u);

    app_lights_set_strip_bar(&lights, 24u, 47u);
    s61_assert(app_lights_build_button_report(&lights, report, false));
    for (uint8_t strip_index = 0u; strip_index < APP_LIGHTS_STRIP_COUNT; strip_index++) {
        s61_assert(report[1u + APP_LIGHTS_STRIP_FIRST_INDEX + strip_index] == 47u);
    }

    app_lights_set_strip_bar(&lights, 3u, 15u);
    s61_assert(app_lights_build_button_report(&lights, report, false));
    for (uint8_t strip_index = 0u; strip_index < APP_LIGHTS_STRIP_COUNT; strip_index++) {
        uint8_t expected = strip_index <= 3u ? 15u : APP_LIGHTS_COLOR_OFF;
        s61_assert(report[1u + APP_LIGHTS_STRIP_FIRST_INDEX + strip_index] == expected);
    }
    s61_assert(report[1u + 29u] == 7u);
}

static void test_s61_vs_s49_key_bounds(void)
{
    app_lights_t s61;
    app_lights_init(&s61, APP_KEY_COUNT_S61, 36u);
    app_lights_set_note_color(&s61, 36u, 12u);
    app_lights_set_note_color(&s61, 96u, 28u);
    app_lights_set_note_color(&s61, 97u, 44u);

    uint8_t report[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_key_report(&s61, report, false));
    s61_assert(report[0] == APP_LIGHTS_KEY_REPORT_ID);
    s61_assert(report[1] == 12u);
    s61_assert(report[61] == 28u);
    assert_all_zero(report + 62u, APP_LIGHTS_KEY_REPORT_BYTES - 62u);

    /* Changing an out-of-window note must not trigger a USB HID write. */
    app_lights_set_note_color(&s61, 97u, 52u);
    s61_assert(!app_lights_build_key_report(&s61, report, false));

    app_lights_t s49;
    app_lights_init(&s49, APP_KEY_COUNT_S49, 36u);
    app_lights_set_note_color(&s49, 36u, 16u);
    app_lights_set_note_color(&s49, 84u, 32u);
    app_lights_set_note_color(&s49, 85u, 48u);

    s61_assert(app_lights_build_key_report(&s49, report, false));
    s61_assert(report[1] == 16u);
    s61_assert(report[49] == 32u);
    assert_all_zero(report + 50u, APP_LIGHTS_KEY_REPORT_BYTES - 50u);

    app_lights_set_note_color(&s49, 85u, 60u);
    s61_assert(!app_lights_build_key_report(&s49, report, false));
}

static void test_octave_shift_and_midi_clipping(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S61, 36u);
    app_lights_set_note_color(&lights, 0u, 8u);
    app_lights_set_note_color(&lights, 36u, 16u);
    app_lights_set_note_color(&lights, 60u, 24u);
    app_lights_set_note_color(&lights, 127u, 40u);

    uint8_t report[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1] == 16u);
    s61_assert(report[1u + 24u] == 24u);

    /* Shift down to MIDI 0: note 0 at key 0, note 36 at key 36, note 60 at key 60. */
    app_lights_set_base_note(&lights, 0u);
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1] == 8u);
    s61_assert(report[1u + 36u] == 16u);
    s61_assert(report[1u + 60u] == 24u);

    /* Shift up to MIDI 96: keys past MIDI 127 clip cleanly to off (0). */
    app_lights_set_base_note(&lights, 96u);
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1u + 31u] == 40u);
    assert_all_zero(report + 1u + 32u, APP_LIGHTS_KEY_REPORT_BYTES - 33u);

    /* Shift up to extreme MIDI 127: only key 0 shows note 127. */
    app_lights_set_base_note(&lights, 127u);
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1] == 40u);
    assert_all_zero(report + 2u, APP_LIGHTS_KEY_REPORT_BYTES - 2u);
}

static void test_held_key_brighten_and_restore(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S61, 36u);

    /* Note 36: direct dim green (28), Note 37: direct bright green (31),
     * Note 38: off (0), Note 39: pad orange brightness 1 (72 + 2*3 + 1 = 79),
     * Note 40: played key (123), Note 41: blue key brightness 1 (125). */
    app_lights_set_note_color(&lights, 36u, 28u);
    app_lights_set_note_color(&lights, 37u, 31u);
    app_lights_set_note_color(&lights, 38u, 0u);
    app_lights_set_note_color(&lights, 39u, 79u);
    app_lights_set_note_color(&lights, 40u, APP_LIGHTS_NOTE_PLAYED);
    app_lights_set_note_color(&lights, 41u, 125u);

    uint8_t report[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1] == 28u);
    s61_assert(report[2] == 31u);
    s61_assert(report[3] == 0u);
    s61_assert(report[4] == 13u);
    s61_assert(report[5] == APP_LIGHTS_COLOR_GREEN_BRIGHT);
    s61_assert(report[6] == (uint8_t)(APP_LIGHTS_COLOR_BLUE_DIM + 1u));

    /* Hold an unlit key and an out-of-window key: must not dirty the report. */
    app_lights_set_note_held(&lights, 38u, true);
    app_lights_set_note_held(&lights, 120u, true);
    s61_assert(!app_lights_build_key_report(&lights, report, false));

    /* Hold all lit keys: each brightens or highlights. */
    app_lights_set_note_held(&lights, 36u, true);
    app_lights_set_note_held(&lights, 37u, true);
    app_lights_set_note_held(&lights, 39u, true);
    app_lights_set_note_held(&lights, 40u, true);
    app_lights_set_note_held(&lights, 41u, true);
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1] == 31u);
    s61_assert(report[2] == APP_LIGHTS_COLOR_WHITE_BRIGHT);
    s61_assert(report[3] == 0u);
    s61_assert(report[4] == 15u);
    s61_assert(report[5] == APP_LIGHTS_COLOR_VIOLET_BRIGHT);
    s61_assert(report[6] == APP_LIGHTS_COLOR_VIOLET_BRIGHT);

    /* Release all keys: exact original colors restore. */
    app_lights_set_note_held(&lights, 36u, false);
    app_lights_set_note_held(&lights, 37u, false);
    app_lights_set_note_held(&lights, 39u, false);
    app_lights_set_note_held(&lights, 40u, false);
    app_lights_set_note_held(&lights, 41u, false);
    s61_assert(app_lights_build_key_report(&lights, report, false));
    s61_assert(report[1] == 28u);
    s61_assert(report[2] == 31u);
    s61_assert(report[4] == 13u);
    s61_assert(report[5] == APP_LIGHTS_COLOR_GREEN_BRIGHT);
    s61_assert(report[6] == (uint8_t)(APP_LIGHTS_COLOR_BLUE_DIM + 1u));
}

static void test_clear_all_flushes_dark_and_preserves_geometry(void)
{
    app_lights_t lights;
    app_lights_init(&lights, APP_KEY_COUNT_S49, 48u);

    app_lights_set_button(&lights, 14u, 7u);
    app_lights_set_encoder_ring(&lights, false, APP_LIGHTS_ENCODER_DIR_ALL);
    app_lights_set_strip_bar(&lights, 10u, 31u);
    app_lights_set_note_color(&lights, 60u, 28u);
    app_lights_set_note_held(&lights, 60u, true);

    uint8_t button_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t key_report[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_button_report(&lights, button_report, false));
    s61_assert(app_lights_build_key_report(&lights, key_report, false));

    app_lights_clear_all(&lights);
    s61_assert(lights.key_count == APP_KEY_COUNT_S49);
    s61_assert(lights.base_midi_note == 48u);

    s61_assert(app_lights_build_button_report(&lights, button_report, false));
    s61_assert(button_report[0] == APP_LIGHTS_BUTTON_REPORT_ID);
    assert_all_zero(button_report + 1u, APP_LIGHTS_BUTTON_REPORT_BYTES - 1u);

    s61_assert(app_lights_build_key_report(&lights, key_report, false));
    s61_assert(key_report[0] == APP_LIGHTS_KEY_REPORT_ID);
    assert_all_zero(key_report + 1u, APP_LIGHTS_KEY_REPORT_BYTES - 1u);

    s61_assert(!app_lights_build_button_report(&lights, button_report, false));
    s61_assert(!app_lights_build_key_report(&lights, key_report, false));
}

int main(void)
{
    test_init_and_dirty_suppression();
    test_button_report_layout_and_dirty_clear();
    test_encoder_ring_white_vs_red();
    test_strip_bar_bounds_and_updates();
    test_s61_vs_s49_key_bounds();
    test_octave_shift_and_midi_clipping();
    test_held_key_brighten_and_restore();
    test_clear_all_flushes_dark_and_preserves_geometry();

    (void)printf("test_app_lights: all 8 test suites passed\n");
    return 0;
}
