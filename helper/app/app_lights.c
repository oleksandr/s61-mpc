#include "app/app_lights.h"

#include <string.h>

#include "s61_assert.h"

S61_STATIC_ASSERT(
    APP_LIGHTS_STRIP_FIRST_INDEX + APP_LIGHTS_STRIP_COUNT == APP_LIGHTS_BUTTON_COUNT,
    "Touch-strip LEDs must occupy indices 44..68");
S61_STATIC_ASSERT(
    1u + APP_LIGHTS_BUTTON_COUNT <= APP_LIGHTS_BUTTON_REPORT_BYTES,
    "Button report must hold report ID plus all 69 LEDs");
S61_STATIC_ASSERT(
    1u + APP_KEY_COUNT_S61 < APP_LIGHTS_KEY_REPORT_BYTES,
    "Key report must hold report ID plus all 61 keys with trailing zero padding");
S61_STATIC_ASSERT(
    APP_KEY_COUNT_S49 < APP_KEY_COUNT_S61,
    "S49 key count must fit within S61 flushed buffer");
S61_STATIC_ASSERT(
    APP_LIGHTS_NOTE_PAD_BASE + (17u * 3u) == APP_LIGHTS_NOTE_PLAYED,
    "Pad key encoding must span 17 hues * 3 brightness levels");

static uint8_t app_lights_resolve_note_color(const app_lights_t *lights, uint8_t midi_note);

void app_lights_init(app_lights_t *lights, uint8_t key_count, uint8_t base_midi_note)
{
    s61_assert(lights != NULL);
    s61_assert(key_count == APP_KEY_COUNT_S49 || key_count == APP_KEY_COUNT_S61);
    s61_assert(base_midi_note < APP_MIDI_NOTE_COUNT);

    (void)memset(lights, 0, sizeof(*lights));
    lights->key_count = key_count;
    lights->base_midi_note = base_midi_note;

    s61_assert(lights->key_count == key_count);
    s61_assert(lights->base_midi_note == base_midi_note);
}

void app_lights_set_button(app_lights_t *lights, uint8_t light_index, uint8_t color_value)
{
    s61_assert(lights != NULL);
    s61_assert(light_index < APP_LIGHTS_BUTTON_COUNT);
    s61_assert(color_value <= APP_LIGHTS_COLOR_DIRECT_MAX);

    lights->button_desired[light_index] = color_value;
}

void app_lights_set_encoder_ring(
    app_lights_t *lights,
    bool is_mpc_mode,
    uint8_t direction_mask)
{
    s61_assert(lights != NULL);
    s61_assert((direction_mask & (uint8_t)(~APP_LIGHTS_ENCODER_DIR_ALL)) == 0u);

    static const uint8_t encoder_light_indices[4] = {
        APP_LIGHTS_ENCODER_LEFT_INDEX,
        APP_LIGHTS_ENCODER_UP_INDEX,
        APP_LIGHTS_ENCODER_DOWN_INDEX,
        APP_LIGHTS_ENCODER_RIGHT_INDEX
    };
    static const uint8_t encoder_dir_bits[4] = {
        APP_LIGHTS_ENCODER_DIR_LEFT,
        APP_LIGHTS_ENCODER_DIR_UP,
        APP_LIGHTS_ENCODER_DIR_DOWN,
        APP_LIGHTS_ENCODER_DIR_RIGHT
    };

    /* docs/controls.md: "A bright light marks a direction you can tilt, and a dim one does
     * nothing." Brightness 1 is the hardware's dim-but-lit level (see app_controller.c's
     * APP_COLOR_WHITE_DIM / APP_COLOR_RED_DIM for the same convention on these hues); brightness 0
     * would read as fully off. */
    uint8_t hue = is_mpc_mode ? APP_LIGHTS_COLOR_RED_HUE : APP_LIGHTS_COLOR_WHITE_HUE;
    for (uint8_t dir_index = 0u; dir_index < 4u; dir_index++) {
        bool is_active = (direction_mask & encoder_dir_bits[dir_index]) != 0u;
        uint8_t brightness = is_active ? 3u : 1u;
        uint8_t color_value = (uint8_t)(hue * 4u + brightness);
        s61_assert(color_value <= APP_LIGHTS_COLOR_DIRECT_MAX);
        lights->button_desired[encoder_light_indices[dir_index]] = color_value;
    }
}

void app_lights_set_strip_bar(
    app_lights_t *lights,
    uint8_t position_0_to_24,
    uint8_t color_value)
{
    s61_assert(lights != NULL);
    s61_assert(position_0_to_24 < APP_LIGHTS_STRIP_COUNT);
    s61_assert(color_value <= APP_LIGHTS_COLOR_DIRECT_MAX);

    for (uint8_t strip_index = 0u; strip_index < APP_LIGHTS_STRIP_COUNT; strip_index++) {
        uint8_t light_index = (uint8_t)(APP_LIGHTS_STRIP_FIRST_INDEX + strip_index);
        s61_assert(light_index < APP_LIGHTS_BUTTON_COUNT);
        if (strip_index <= position_0_to_24) {
            lights->button_desired[light_index] = color_value;
        } else {
            lights->button_desired[light_index] = APP_LIGHTS_COLOR_OFF;
        }
    }
}

void app_lights_set_note_color(
    app_lights_t *lights,
    uint8_t midi_note,
    uint8_t color_value)
{
    s61_assert(lights != NULL);
    s61_assert(midi_note < APP_MIDI_NOTE_COUNT);
    s61_assert(color_value <= APP_LIGHTS_NOTE_COLOR_MAX);

    lights->note_colors[midi_note] = color_value;
}

void app_lights_set_key(
    app_lights_t *lights,
    uint8_t key_index,
    uint8_t color_value)
{
    s61_assert(lights != NULL);
    s61_assert(key_index < APP_KEY_COUNT_S61);
    s61_assert(color_value <= APP_LIGHTS_NOTE_COLOR_MAX);

    uint16_t midi_note = (uint16_t)lights->base_midi_note + (uint16_t)key_index;
    if (midi_note < APP_MIDI_NOTE_COUNT) {
        lights->note_colors[midi_note] = color_value;
    }
}

void app_lights_set_note_held(app_lights_t *lights, uint8_t midi_note, bool is_held)
{
    s61_assert(lights != NULL);
    s61_assert(midi_note < APP_MIDI_NOTE_COUNT);

    lights->note_held[midi_note] = is_held ? 1u : 0u;
}

void app_lights_set_base_note(app_lights_t *lights, uint8_t base_midi_note)
{
    s61_assert(lights != NULL);
    s61_assert(base_midi_note < APP_MIDI_NOTE_COUNT);

    lights->base_midi_note = base_midi_note;
}

void app_lights_clear_all(app_lights_t *lights)
{
    s61_assert(lights != NULL);
    s61_assert(lights->key_count == APP_KEY_COUNT_S49 || lights->key_count == APP_KEY_COUNT_S61);

    (void)memset(lights->button_desired, 0, sizeof(lights->button_desired));
    (void)memset(lights->note_colors, 0, sizeof(lights->note_colors));
    (void)memset(lights->note_held, 0, sizeof(lights->note_held));
}

bool app_lights_build_button_report(
    app_lights_t *lights,
    uint8_t target_report[APP_LIGHTS_BUTTON_REPORT_BYTES],
    bool force)
{
    s61_assert(lights != NULL);
    s61_assert(target_report != NULL);

    if (!force &&
        memcmp(lights->button_desired, lights->button_flushed, APP_LIGHTS_BUTTON_COUNT) == 0) {
        return false;
    }

    (void)memset(target_report, 0, APP_LIGHTS_BUTTON_REPORT_BYTES);
    target_report[0] = APP_LIGHTS_BUTTON_REPORT_ID;
    (void)memcpy(target_report + 1u, lights->button_desired, APP_LIGHTS_BUTTON_COUNT);
    (void)memcpy(lights->button_flushed, lights->button_desired, APP_LIGHTS_BUTTON_COUNT);

    s61_assert(target_report[0] == APP_LIGHTS_BUTTON_REPORT_ID);
    s61_assert(target_report[APP_LIGHTS_BUTTON_REPORT_BYTES - 1u] == 0u);
    return true;
}

bool app_lights_build_key_report(
    app_lights_t *lights,
    uint8_t target_report[APP_LIGHTS_KEY_REPORT_BYTES],
    bool force)
{
    s61_assert(lights != NULL);
    s61_assert(target_report != NULL);
    s61_assert(lights->key_count == APP_KEY_COUNT_S49 || lights->key_count == APP_KEY_COUNT_S61);
    s61_assert(lights->base_midi_note < APP_MIDI_NOTE_COUNT);

    uint8_t rendered_keys[APP_KEY_COUNT_S61];
    (void)memset(rendered_keys, 0, sizeof(rendered_keys));

    for (uint8_t key_index = 0u; key_index < lights->key_count; key_index++) {
        uint16_t midi_note_wide = (uint16_t)lights->base_midi_note + (uint16_t)key_index;
        if (midi_note_wide < APP_MIDI_NOTE_COUNT) {
            rendered_keys[key_index] = app_lights_resolve_note_color(
                lights,
                (uint8_t)midi_note_wide);
        } else {
            rendered_keys[key_index] = APP_LIGHTS_COLOR_OFF;
        }
    }

    if (!force && memcmp(rendered_keys, lights->key_flushed, lights->key_count) == 0) {
        return false;
    }

    (void)memset(target_report, 0, APP_LIGHTS_KEY_REPORT_BYTES);
    target_report[0] = APP_LIGHTS_KEY_REPORT_ID;
    (void)memcpy(target_report + 1u, rendered_keys, lights->key_count);
    (void)memcpy(lights->key_flushed, rendered_keys, lights->key_count);

    s61_assert(target_report[0] == APP_LIGHTS_KEY_REPORT_ID);
    s61_assert(target_report[1u + lights->key_count] == 0u);
    s61_assert(target_report[APP_LIGHTS_KEY_REPORT_BYTES - 1u] == 0u);
    return true;
}

static uint8_t app_lights_resolve_note_color(const app_lights_t *lights, uint8_t midi_note)
{
    s61_assert(lights != NULL);
    s61_assert(midi_note < APP_MIDI_NOTE_COUNT);

    uint8_t value = lights->note_colors[midi_note];
    bool is_held = lights->note_held[midi_note] != 0u;
    s61_assert(value <= APP_LIGHTS_NOTE_COLOR_MAX);

    if (value >= APP_LIGHTS_NOTE_BLUE_BASE) {
        if (is_held) {
            return APP_LIGHTS_COLOR_VIOLET_BRIGHT;
        }
        return (uint8_t)(APP_LIGHTS_COLOR_BLUE_DIM + (value - APP_LIGHTS_NOTE_BLUE_BASE));
    }

    if (value == APP_LIGHTS_NOTE_PLAYED) {
        return is_held ? APP_LIGHTS_COLOR_VIOLET_BRIGHT : APP_LIGHTS_COLOR_GREEN_BRIGHT;
    }

    if (value >= APP_LIGHTS_NOTE_PAD_BASE) {
        uint8_t pad_offset = (uint8_t)(value - APP_LIGHTS_NOTE_PAD_BASE);
        uint8_t hue = (uint8_t)((pad_offset / 3u) + 1u);
        uint8_t brightness = is_held ? 3u : (uint8_t)(pad_offset % 3u);
        return (uint8_t)(hue * 4u + brightness);
    }

    if (value < 4u) {
        return value;
    }

    if (!is_held) {
        return value;
    }

    if ((value & 3u) < 3u) {
        return (uint8_t)((value & 0xFCu) | 3u);
    }
    return APP_LIGHTS_COLOR_WHITE_BRIGHT;
}
