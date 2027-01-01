#ifndef S61_APP_LIGHTS_H
#define S61_APP_LIGHTS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Native LED and Key-Light Engine for Komplete Kontrol S61 MK2 and S49 MK2.
 *
 * Hardware HID output reports:
 *   - Report 0x80 (80 bytes): report ID + 69 LEDs (0..43 buttons/encoder ring,
 *     44..68 touch-strip) + zero padding.
 *   - Report 0x81 (250 bytes): report ID + per-key LED color bytes (49 or 61
 *     active keys mapped from base_midi_note) + zero padding.
 *
 * Color byte encoding (S61/S49 MK2):
 *   - 0..3: off
 *   - 4..71: direct color = (hue 1..17) * 4 + (brightness 0..3)
 *   - 72..122: pad key = 72 + (hue - 1) * 3 + (brightness 0..2), brightens to
 *     brightness 3 while held
 *   - 123: played key = green (31), violet (55) while held
 *   - 124..127: blue key = blue (44..47), violet (55) while held
 */
enum {
    APP_LIGHTS_BUTTON_REPORT_ID = 0x80u,
    APP_LIGHTS_BUTTON_REPORT_BYTES = 80u,
    APP_LIGHTS_BUTTON_COUNT = 69u,

    APP_LIGHTS_ENCODER_LEFT_INDEX = 10u,
    APP_LIGHTS_ENCODER_UP_INDEX = 11u,
    APP_LIGHTS_ENCODER_DOWN_INDEX = 12u,
    APP_LIGHTS_ENCODER_RIGHT_INDEX = 13u,

    APP_LIGHTS_ENCODER_DIR_LEFT = (1u << 0),
    APP_LIGHTS_ENCODER_DIR_UP = (1u << 1),
    APP_LIGHTS_ENCODER_DIR_DOWN = (1u << 2),
    APP_LIGHTS_ENCODER_DIR_RIGHT = (1u << 3),
    APP_LIGHTS_ENCODER_DIR_ALL = 0x0Fu,

    APP_LIGHTS_STRIP_FIRST_INDEX = 44u,
    APP_LIGHTS_STRIP_COUNT = 25u,

    APP_LIGHTS_KEY_REPORT_ID = 0x81u,
    APP_LIGHTS_KEY_REPORT_BYTES = 250u,
    APP_KEY_COUNT_S49 = 49u,
    APP_KEY_COUNT_S61 = 61u,
    APP_MIDI_NOTE_COUNT = 128u,

    APP_LIGHTS_COLOR_OFF = 0u,
    APP_LIGHTS_COLOR_RED_HUE = 1u,
    APP_LIGHTS_COLOR_GREEN_BRIGHT = (7u * 4u + 3u),
    APP_LIGHTS_COLOR_BLUE_DIM = (11u * 4u),
    APP_LIGHTS_COLOR_VIOLET_BRIGHT = (13u * 4u + 3u),
    APP_LIGHTS_COLOR_WHITE_HUE = 17u,
    APP_LIGHTS_COLOR_WHITE_BRIGHT = (17u * 4u + 3u),
    APP_LIGHTS_COLOR_DIRECT_MAX = (17u * 4u + 3u),

    APP_LIGHTS_NOTE_PAD_BASE = 72u,
    APP_LIGHTS_NOTE_PLAYED = 123u,
    APP_LIGHTS_NOTE_BLUE_BASE = 124u,
    APP_LIGHTS_NOTE_COLOR_MAX = 127u
};

typedef struct {
    uint8_t key_count;
    uint8_t base_midi_note;
    uint8_t button_desired[APP_LIGHTS_BUTTON_COUNT];
    uint8_t button_flushed[APP_LIGHTS_BUTTON_COUNT];
    uint8_t note_colors[APP_MIDI_NOTE_COUNT];
    uint8_t note_held[APP_MIDI_NOTE_COUNT];
    uint8_t key_flushed[APP_KEY_COUNT_S61];
} app_lights_t;

void app_lights_init(app_lights_t *lights, uint8_t key_count, uint8_t base_midi_note);

void app_lights_set_button(app_lights_t *lights, uint8_t light_index, uint8_t color_value);

void app_lights_set_encoder_ring(
    app_lights_t *lights,
    bool is_mpc_mode,
    uint8_t direction_mask);

void app_lights_set_strip_bar(
    app_lights_t *lights,
    uint8_t position_0_to_24,
    uint8_t color_value);

void app_lights_set_note_color(
    app_lights_t *lights,
    uint8_t midi_note,
    uint8_t color_value);

void app_lights_set_key(
    app_lights_t *lights,
    uint8_t key_index,
    uint8_t color_value);

void app_lights_set_note_held(app_lights_t *lights, uint8_t midi_note, bool is_held);

void app_lights_set_base_note(app_lights_t *lights, uint8_t base_midi_note);

void app_lights_clear_all(app_lights_t *lights);

bool app_lights_build_button_report(
    app_lights_t *lights,
    uint8_t target_report[APP_LIGHTS_BUTTON_REPORT_BYTES],
    bool force);

bool app_lights_build_key_report(
    app_lights_t *lights,
    uint8_t target_report[APP_LIGHTS_KEY_REPORT_BYTES],
    bool force);

#endif /* S61_APP_LIGHTS_H */
