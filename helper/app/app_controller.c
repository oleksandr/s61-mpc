#include "app/app_controller.h"

#include <stdio.h>
#include <string.h>

#include "app/app_feed.h"
#include "s61_assert.h"
#include "screens.h"

S61_STATIC_ASSERT(
    APP_BANK_TRACK_COUNT == 8u,
    "Track bank must hold 8 tracks");
S61_STATIC_ASSERT(
    APP_QLINK_COUNT_MAX == 16u,
    "Q-Link array must hold 2 pages of 8 Q-Links");
S61_STATIC_ASSERT(
    APP_LED_F1_BASE + APP_BANK_TRACK_COUNT <= APP_LIGHTS_STRIP_FIRST_INDEX,
    "F1-F8 LEDs must fit before touch-strip LEDs");
S61_STATIC_ASSERT(
    APP_SLOT_TEXT_BYTES_MAX == SLOT_SIZE,
    "Slot text buffer must match screens.h SLOT_SIZE");
S61_STATIC_ASSERT(
    APP_METER_LEVEL_MAX == METER_H,
    "Meter level max must match screens.h METER_H");
S61_STATIC_ASSERT(
    S_OUT_LEVEL == S_LEVEL + APP_BANK_TRACK_COUNT,
    "Main output meter slot must immediately follow 8 track meter slots");

enum {
    APP_HELLO_PAYLOAD_BYTES_MIN = LAYOUT_HELLO_HEADER_BYTES,
    APP_TRANSPORT_PAYLOAD_BYTES_MIN = LAYOUT_STATE_TRANSPORT_HEADER_BYTES,
    APP_TRACK_PAYLOAD_HEADER_BYTES = LAYOUT_STATE_TRACK_HEADER_BYTES,
    APP_MIXER_PAYLOAD_HEADER_BYTES = LAYOUT_STATE_MIXER_HEADER_BYTES,
    APP_MIXER_TRACK_STRIDE_BYTES = LAYOUT_STATE_MIXER_RECORD_BYTES,
    APP_QLINK_PAYLOAD_HEADER_BYTES = LAYOUT_STATE_QLINK_HEADER_BYTES,
    APP_CMD_BUTTON_BYTES_LEN = LAYOUT_CMD_PRESS_BUTTON_HEADER_BYTES,
    APP_CMD_CLIP_BYTES_LEN = LAYOUT_CMD_LAUNCH_CLIP_HEADER_BYTES,
    APP_CMD_PARAM_BYTES_LEN = LAYOUT_CMD_TRACK_PARAM_HEADER_BYTES,
    APP_CMD_QLINK_BYTES_LEN = LAYOUT_CMD_ROTATE_QLINK_HEADER_BYTES,

    APP_COLOR_SINGLE_DIM = 4u,
    APP_COLOR_SINGLE_BRIGHT = 7u,
    APP_COLOR_WHITE_DIM = (APP_LIGHTS_COLOR_WHITE_HUE * 4u + 1u),
    APP_COLOR_WHITE_BRIGHT = APP_LIGHTS_COLOR_WHITE_BRIGHT,
    APP_COLOR_RED_DIM = (APP_LIGHTS_COLOR_RED_HUE * 4u + 1u),
    APP_COLOR_RED_BRIGHT = (APP_LIGHTS_COLOR_RED_HUE * 4u + 3u),
    APP_COLOR_ORANGE_BRIGHT = (3u * 4u + 3u),
    APP_COLOR_GREEN_DIM = (7u * 4u + 1u),
    APP_COLOR_GREEN_BRIGHT = APP_LIGHTS_COLOR_GREEN_BRIGHT,
    APP_COLOR_BLUE_BRIGHT = (11u * 4u + 3u)
};

static void app_controller_assert_invariants(const app_controller_t *controller);
static void app_controller_refresh_lights(app_controller_t *controller);
static uint8_t app_controller_nearest_ni_color(uint8_t r, uint8_t g, uint8_t b);
static bool app_controller_current_track_has_flag(
    const app_controller_t *controller,
    uint8_t flag_bit);
static app_controller_status_t app_controller_on_mute_solo_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_key_mode_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_extra_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_toggle_current_track_flag(
    app_controller_t *controller,
    uint8_t flag_bit,
    uint8_t param_id,
    transport_t *transport);
static app_controller_status_t app_controller_clear_bank_flag(
    app_controller_t *controller,
    uint8_t flag_bit,
    uint8_t param_id,
    transport_t *transport);
static app_controller_status_t app_controller_toggle_track_flag(
    app_controller_t *controller,
    uint8_t f_index,
    uint8_t track_index,
    uint8_t flag_bit,
    uint8_t param_id,
    transport_t *transport);
static void app_controller_render_header(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_meters(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_send_msg(
    transport_t *transport,
    uint8_t msg_type,
    const uint8_t *payload_bytes,
    uint16_t payload_bytes_len);
static app_controller_status_t app_controller_handle_hello(
    app_controller_t *controller,
    const transport_message_t *message,
    transport_t *transport);
static app_controller_status_t app_controller_send_options_sync(
    const app_controller_t *controller,
    transport_t *transport);
static app_controller_status_t app_controller_handle_options_sync(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_page_message(
    app_controller_t *controller,
    const transport_message_t *message);
static app_page_t app_controller_page_for_button(
    const app_controller_t *controller,
    uint8_t button_id);
static app_controller_status_t app_controller_encoder_sound(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
static void app_controller_encoder_arrange(app_controller_t *controller, int8_t delta);
static app_controller_status_t app_controller_handle_ping(
    const transport_message_t *message,
    transport_t *transport);
static app_controller_status_t app_controller_handle_state_transport(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_track(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_mixer(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_qlink(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_track_meta(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_clip(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_key_lights(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_setup_option(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_on_transport_button(
    const app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_global_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_f_button(
    app_controller_t *controller,
    uint8_t f_index,
    transport_t *transport);
static uint8_t app_controller_clamp_u8(int32_t value, uint8_t value_max);
static app_controller_status_t app_controller_apply_qlink_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_apply_track_knob(
    app_controller_t *controller,
    uint8_t track_index,
    uint8_t bank_offset,
    app_mixer_row_t row,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_encoder_setup(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
static void app_controller_render_track_bank(
    const app_controller_t *controller,
    bool include_faders,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_track_page(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_clips(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_qlinks(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_setup(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);

void app_controller_init(
    app_controller_t *controller,
    uint8_t key_count,
    uint8_t base_midi_note)
{
    s61_assert(controller != NULL);
    s61_assert(key_count == APP_KEY_COUNT_S49 || key_count == APP_KEY_COUNT_S61);
    s61_assert(base_midi_note < APP_MIDI_NOTE_COUNT);

    (void)memset(controller, 0, sizeof(*controller));
    controller->active_page = APP_PAGE_TRACK;
    controller->mixer_row = APP_MIXER_ROW_VOLUME;
    controller->tempo_bpm_x10 = 1200u;
    controller->bar_number = 1u;
    controller->beat_number = 1u;
    controller->idle_timeout_ticks = APP_IDLE_TIMEOUT_TICKS_DEFAULT;
    controller->key_lights_enabled = true;

    for (uint8_t index = 0u; index < APP_BANK_TRACK_COUNT; index++) {
        controller->track_bank[index].volume_u8 = 100u;
        controller->track_bank[index].pan_u8 = 64u;
    }

    app_options_init(&controller->options);
    app_setup_nav_init(&controller->setup_nav);
    app_pages_sound_init(&controller->sound);
    app_pages_arrange_init(&controller->arrange);
    app_lights_init(&controller->lights, key_count, base_midi_note);
    app_controller_refresh_lights(controller);

    app_controller_assert_invariants(controller);
}

app_controller_status_t app_controller_handle_message(
    app_controller_t *controller,
    const transport_message_t *message,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);
    app_controller_assert_invariants(controller);

    app_controller_status_t status = APP_CONTROLLER_ERR_UNSUPPORTED;

    switch (message->message_type) {
    case MSG_HELLO:
        status = app_controller_handle_hello(controller, message, transport);
        break;
    case MSG_PING:
        status = app_controller_handle_ping(message, transport);
        break;
    case MSG_STATE_TRANSPORT:
        status = app_controller_handle_state_transport(controller, message);
        break;
    case MSG_STATE_TRACK:
        status = app_controller_handle_state_track(controller, message);
        break;
    case MSG_STATE_MIXER:
        status = app_controller_handle_state_mixer(controller, message);
        break;
    case MSG_STATE_QLINK:
        status = app_controller_handle_state_qlink(controller, message);
        break;
    case MSG_STATE_CLIP:
        status = app_controller_handle_state_clip(controller, message);
        break;
    case MSG_STATE_KEY_LIGHTS:
        status = app_controller_handle_state_key_lights(controller, message);
        break;
    case MSG_STATE_TRACK_META:
        status = app_controller_handle_state_track_meta(controller, message);
        break;
    case MSG_SETUP_OPTION_SET:
        status = app_controller_handle_setup_option(controller, message);
        break;
    case MSG_SETUP_OPTIONS_SYNC:
        status = app_controller_handle_options_sync(controller, message);
        break;
    default:
        status = app_controller_handle_page_message(controller, message);
        break;
    }

    app_controller_assert_invariants(controller);
    return status;
}

app_controller_status_t app_controller_on_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (button_id >= APP_BTN_COUNT) {
        return APP_CONTROLLER_ERR_RANGE;
    }

    app_controller_note_activity(controller);
    controller->shift_hold_ticks = 0u;
    app_controller_status_t status = APP_CONTROLLER_OK;

    if (button_id == APP_BTN_SHIFT) {
        controller->shift_held = pressed;
    } else if (button_id == APP_BTN_MUTE || button_id == APP_BTN_SOLO) {
        status = app_controller_on_mute_solo_button(controller, button_id, pressed, transport);
    } else if (button_id == APP_BTN_KEY_MODE) {
        status = app_controller_on_key_mode_button(controller, pressed, transport);
    } else if (button_id >= APP_BTN_PRESET_UP && button_id <= APP_BTN_SCENE) {
        status = app_controller_on_extra_button(controller, button_id, pressed, transport);
    } else if (button_id >= APP_BTN_PLAY && button_id <= APP_BTN_UNDO) {
        if (button_id == APP_BTN_STOP) {
            controller->stop_held = pressed;
        }
        status = app_controller_on_transport_button(controller, button_id, pressed, transport);
    } else if (button_id >= APP_BTN_QUANTIZE && button_id <= APP_BTN_MIDI) {
        status = app_controller_on_global_button(controller, button_id, pressed, transport);
    } else if (pressed) {
        if (button_id >= APP_BTN_PAGE_TRACK && button_id <= APP_BTN_PAGE_SETUP) {
            controller->active_page = app_controller_page_for_button(controller, button_id);
        } else if (button_id == APP_BTN_QLINK_PAGE) {
            controller->qlink_page_index = (controller->qlink_page_index == 0u) ? 1u : 0u;
        } else if (button_id == APP_BTN_ENCODER_MODE) {
            controller->encoder_mpc_mode = !controller->encoder_mpc_mode;
        } else if (button_id == APP_BTN_BANK_PREV) {
            if (controller->first_track_index >= APP_BANK_TRACK_COUNT) {
                controller->first_track_index -= APP_BANK_TRACK_COUNT;
            } else {
                controller->first_track_index = 0u;
            }
        } else if (button_id == APP_BTN_BANK_NEXT) {
            uint8_t next_first = (uint8_t)(controller->first_track_index + APP_BANK_TRACK_COUNT);
            if (next_first <= APP_TRACK_INDEX_MAX) {
                controller->first_track_index = next_first;
            }
        } else if (button_id >= APP_BTN_F1 && button_id <= APP_BTN_F8) {
            status = app_controller_on_f_button(
                controller,
                (uint8_t)(button_id - APP_BTN_F1),
                transport);
        }
    }

    app_controller_refresh_lights(controller);
    app_controller_assert_invariants(controller);
    return status;
}

app_controller_status_t app_controller_on_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (knob_index >= APP_BANK_TRACK_COUNT) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    if (delta == 0) {
        return APP_CONTROLLER_OK;
    }
    app_controller_note_activity(controller);

    if (controller->active_page == APP_PAGE_QLINKS) {
        return app_controller_apply_qlink_knob(controller, knob_index, delta, transport);
    }

    if (controller->active_page == APP_PAGE_MIXER) {
        uint16_t track_wide = (uint16_t)controller->first_track_index + (uint16_t)knob_index;
        if (track_wide > APP_TRACK_INDEX_MAX) {
            return APP_CONTROLLER_ERR_RANGE;
        }
        return app_controller_apply_track_knob(
            controller,
            (uint8_t)track_wide,
            knob_index,
            controller->mixer_row,
            delta,
            transport);
    }

    if (controller->active_page == APP_PAGE_TRACK) {
        if (knob_index >= APP_MIXER_ROW_COUNT) {
            return APP_CONTROLLER_OK;
        }
        uint8_t bank_offset = (uint8_t)(controller->current_track_index % APP_BANK_TRACK_COUNT);
        return app_controller_apply_track_knob(
            controller,
            controller->current_track_index,
            bank_offset,
            (app_mixer_row_t)knob_index,
            delta,
            transport);
    }

    return APP_CONTROLLER_OK;
}

app_controller_status_t app_controller_on_encoder(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (delta != 0 || pushed) {
        app_controller_note_activity(controller);
    }
    app_controller_status_t status = APP_CONTROLLER_OK;

    if (controller->active_page == APP_PAGE_SETUP) {
        status = app_controller_encoder_setup(controller, delta, pushed, transport);
    } else if (controller->active_page == APP_PAGE_TRACK) {
        if (delta != 0) {
            controller->current_track_index = app_controller_clamp_u8(
                (int32_t)controller->current_track_index + (int32_t)delta,
                APP_TRACK_INDEX_MAX);
            controller->first_track_index = (uint8_t)(
                (controller->current_track_index / APP_BANK_TRACK_COUNT) * APP_BANK_TRACK_COUNT);
        }
        if (pushed) {
            controller->encoder_mpc_mode = !controller->encoder_mpc_mode;
        }
    } else if (controller->active_page == APP_PAGE_MIXER) {
        if (delta != 0) {
            controller->mixer_row = (app_mixer_row_t)app_controller_clamp_u8(
                (int32_t)controller->mixer_row + (int32_t)delta,
                (uint8_t)(APP_MIXER_ROW_COUNT - 1u));
        }
        if (pushed) {
            uint8_t offset = (uint8_t)(
                ((controller->current_track_index - controller->first_track_index) + 1u)
                % APP_BANK_TRACK_COUNT);
            controller->current_track_index = (uint8_t)(controller->first_track_index + offset);
        }
    } else if (controller->active_page == APP_PAGE_CLIPS) {
        if (delta != 0) {
            controller->clip_row_index = app_controller_clamp_u8(
                (int32_t)controller->clip_row_index + (int32_t)delta,
                (uint8_t)(APP_CLIP_ROW_COUNT - 1u));
        }
        if (pushed) {
            uint8_t payload[APP_CMD_CLIP_BYTES_LEN];
            payload[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] = controller->current_track_index;
            payload[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] = controller->clip_row_index;
            status = app_controller_send_msg(
                transport,
                MSG_CMD_LAUNCH_CLIP,
                payload,
                APP_CMD_CLIP_BYTES_LEN);
        }
    } else if (controller->active_page == APP_PAGE_QLINKS) {
        if (delta != 0) {
            controller->qlink_page_index = (delta > 0) ? 1u : 0u;
        }
        if (pushed) {
            controller->qlink_page_index = (controller->qlink_page_index == 0u) ? 1u : 0u;
        }
    } else if (controller->active_page == APP_PAGE_SOUND) {
        status = app_controller_encoder_sound(controller, delta, pushed, transport);
    } else if (controller->active_page == APP_PAGE_ARRANGE) {
        app_controller_encoder_arrange(controller, delta);
    }

    app_controller_refresh_lights(controller);
    app_controller_assert_invariants(controller);
    return status;
}

app_controller_status_t app_controller_on_strip(
    app_controller_t *controller,
    uint8_t value,
    bool touched,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (value > APP_PARAM_VALUE_MAX) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    app_controller_note_activity(controller);

    uint8_t mode = LAYOUT_STRIP_MODE_OFF;
    if (touched) {
        mode = controller->shift_held ? LAYOUT_STRIP_MODE_SCRUB : LAYOUT_STRIP_MODE_FADER;
    }

    uint8_t payload[LAYOUT_CMD_STRIP_ACTION_BYTES_MAX];
    payload[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] = mode;
    payload[LAYOUT_CMD_STRIP_ACTION_VALUE_OFFSET] = value;
    payload[LAYOUT_CMD_STRIP_ACTION_PRESSED_OFFSET] = touched ? 1u : 0u;
    return app_controller_send_msg(
        transport,
        MSG_CMD_STRIP_ACTION,
        payload,
        LAYOUT_CMD_STRIP_ACTION_BYTES_MAX);
}

app_controller_status_t app_controller_select_track(
    app_controller_t *controller,
    uint8_t track_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (track_index > APP_TRACK_INDEX_MAX) {
        return APP_CONTROLLER_ERR_RANGE;
    }

    controller->current_track_index = track_index;
    controller->first_track_index = (uint8_t)(
        (track_index / APP_BANK_TRACK_COUNT) * APP_BANK_TRACK_COUNT);
    app_controller_refresh_lights(controller);

    uint8_t payload[LAYOUT_CMD_SELECT_TRACK_BYTES_MAX];
    payload[LAYOUT_CMD_SELECT_TRACK_TRACK_INDEX_OFFSET] = track_index;
    return app_controller_send_msg(
        transport,
        MSG_CMD_SELECT_TRACK,
        payload,
        LAYOUT_CMD_SELECT_TRACK_BYTES_MAX);
}

void app_controller_set_meters(
    app_controller_t *controller,
    const int meter_levels[9][2])
{
    s61_assert(controller != NULL);
    s61_assert(meter_levels != NULL);
    app_controller_assert_invariants(controller);

    for (uint8_t ch = 0u; ch < APP_METER_CHANNEL_COUNT; ch++) {
        int raw_l = meter_levels[ch][0];
        int raw_r = meter_levels[ch][1];
        if (raw_l < 0 || raw_r < 0) {
            controller->meter_used[ch] = false;
            controller->meter_left[ch] = 0u;
            controller->meter_right[ch] = 0u;
        } else {
            controller->meter_used[ch] = true;
            controller->meter_left[ch] = (raw_l > (int)APP_METER_LEVEL_MAX)
                ? (uint8_t)APP_METER_LEVEL_MAX : (uint8_t)raw_l;
            controller->meter_right[ch] = (raw_r > (int)APP_METER_LEVEL_MAX)
                ? (uint8_t)APP_METER_LEVEL_MAX : (uint8_t)raw_r;
        }
    }

    app_controller_assert_invariants(controller);
}

void app_controller_on_mpc_mode(
    app_controller_t *controller,
    uint8_t mode_id)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    controller->mpc_mode = mode_id;
    bool on_projects = controller->active_page == APP_PAGE_SOUND &&
        controller->sound.active_page == APP_SOUND_PAGE_LIST &&
        controller->sound.list.kind == APP_LIST_KIND_PROJECTS;
    if (controller->active_page == APP_PAGE_SETUP || on_projects) {
        return;
    }

    switch (mode_id) {
    case APP_MPC_MODE_MAIN:
        controller->active_page = APP_PAGE_TRACK;
        break;
    case APP_MPC_MODE_TRACK_MIXER:
        controller->active_page = APP_PAGE_MIXER;
        break;
    case APP_MPC_MODE_GRID:
        controller->active_page = APP_PAGE_ARRANGE;
        (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_NOTES);
        break;
    case APP_MPC_MODE_ARRANGE:
        controller->active_page = APP_PAGE_ARRANGE;
        (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_ARRANGE);
        break;
    case APP_MPC_MODE_SONG:
        controller->active_page = APP_PAGE_ARRANGE;
        (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_SONG);
        break;
    case APP_MPC_MODE_CLIPS:
        controller->active_page = APP_PAGE_CLIPS;
        break;
    case APP_MPC_MODE_BROWSER:
        controller->active_page = APP_PAGE_SOUND;
        (void)app_pages_sound_set_page(&controller->sound, APP_SOUND_PAGE_LIST);
        break;
    case APP_MPC_MODE_PROGRAM_EDIT:
        controller->active_page = APP_PAGE_SOUND;
        (void)app_pages_sound_set_page(&controller->sound, APP_SOUND_PAGE_EFFECTS);
        break;
    default:
        break;
    }

    app_controller_refresh_lights(controller);
    app_controller_assert_invariants(controller);
}

void app_controller_note_activity(app_controller_t *controller)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    controller->idle_ticks = 0u;
    if (controller->screen_idle) {
        controller->screen_idle = false;
        app_controller_refresh_lights(controller);
    }
}

bool app_controller_tick_idle(app_controller_t *controller)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (controller->message_ticks > 0u) {
        controller->message_ticks -= 1u;
        if (controller->message_ticks == 0u) {
            controller->message_text[0] = '\0';
        }
    }
    if (controller->shift_held && controller->shift_hold_ticks < UINT16_MAX) {
        controller->shift_hold_ticks += 1u;
    }

    if (controller->idle_timeout_ticks == 0u || controller->screen_idle) {
        return false;
    }

    controller->idle_ticks += 1u;
    if (controller->idle_ticks >= controller->idle_timeout_ticks) {
        controller->screen_idle = true;
        return true;
    }
    return false;
}

void app_controller_set_blink(app_controller_t *controller, bool phase)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    controller->blink_phase = phase;
    app_controller_refresh_lights(controller);
}

void app_controller_show_message(app_controller_t *controller, const char *text)
{
    s61_assert(controller != NULL);
    s61_assert(text != NULL);
    app_controller_assert_invariants(controller);

    size_t len = strlen(text);
    if (len >= APP_MESSAGE_BYTES_MAX) {
        len = APP_MESSAGE_BYTES_MAX - 1u;
    }
    if (len > 0u) {
        (void)memcpy(controller->message_text, text, len);
    }
    controller->message_text[len] = '\0';
    controller->message_ticks = (len > 0u) ? APP_MESSAGE_DEFAULT_TICKS : 0u;
}

void app_controller_render_slots(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);
    app_controller_assert_invariants(controller);

    static const char *const page_names[APP_PAGE_BUTTON_COUNT] = {
        [APP_PAGE_TRACK] = "track",
        [APP_PAGE_MIXER] = "mixer",
        [APP_PAGE_QLINKS] = "qlinks",
        [APP_PAGE_CLIPS] = "clips",
        [APP_PAGE_SETUP] = "setup"
    };

    app_controller_render_header(controller, sink, sink_ctx);
    if (controller->screen_idle) {
        sink(sink_ctx, S_PAGE, "idle");
        return;
    }

    /* The sound and arrange page renderers name their own screen. */
    if ((unsigned)controller->active_page < (unsigned)APP_PAGE_BUTTON_COUNT) {
        if (controller->shift_held &&
            controller->shift_hold_ticks >= APP_SHIFT_LEGEND_DELAY_TICKS &&
            controller->active_page <= APP_PAGE_CLIPS) {
            sink(sink_ctx, S_PAGE, "legend");
        } else {
            sink(sink_ctx, S_PAGE, page_names[controller->active_page]);
        }
    }

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    if (controller->active_page == APP_PAGE_TRACK) {
        app_controller_render_track_page(controller, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_MIXER) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)controller->mixer_row);
        sink(sink_ctx, S_KNOB_ROW, text_buf);
        app_controller_render_track_bank(controller, true, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_QLINKS) {
        app_controller_render_qlinks(controller, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_CLIPS) {
        app_controller_render_clips(controller, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_SETUP) {
        app_controller_render_setup(controller, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_SOUND) {
        app_pages_sound_render_slots(&controller->sound, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_ARRANGE) {
        app_pages_arrange_render_slots(&controller->arrange, sink, sink_ctx);
    }
}

/* --- Private helpers --- */

static void app_controller_assert_invariants(const app_controller_t *controller)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page < APP_PAGE_COUNT);
    s61_assert(controller->mixer_row < APP_MIXER_ROW_COUNT);
    s61_assert(controller->qlink_page_index < APP_QLINK_PAGE_COUNT);
    s61_assert(controller->clip_row_index < APP_CLIP_ROW_COUNT);
    s61_assert(controller->current_track_index <= APP_TRACK_INDEX_MAX);
    s61_assert(controller->first_track_index <= APP_TRACK_INDEX_MAX);
    s61_assert(controller->setup_nav.tab_index < APP_SETUP_TAB_COUNT);
    s61_assert(controller->sound.active_page < APP_SOUND_PAGE_COUNT);
    s61_assert(controller->arrange.active_page < APP_ARRANGE_PAGE_COUNT);
    for (uint8_t ch = 0u; ch < APP_METER_CHANNEL_COUNT; ch++) {
        s61_assert(controller->meter_left[ch] <= APP_METER_LEVEL_MAX);
        s61_assert(controller->meter_right[ch] <= APP_METER_LEVEL_MAX);
    }
}

static uint16_t app_controller_get_u16_le(const uint8_t *bytes)
{
    s61_assert(bytes != NULL);
    uint16_t lo = (uint16_t)bytes[0];
    uint16_t hi = (uint16_t)bytes[1];
    return (uint16_t)(lo | (uint16_t)(hi << 8u));
}

static uint32_t app_controller_get_u32_le(const uint8_t *bytes)
{
    s61_assert(bytes != NULL);
    uint32_t b0 = (uint32_t)bytes[0];
    uint32_t b1 = (uint32_t)bytes[1] << 8u;
    uint32_t b2 = (uint32_t)bytes[2] << 16u;
    uint32_t b3 = (uint32_t)bytes[3] << 24u;
    return b0 | b1 | b2 | b3;
}

static app_controller_status_t app_controller_send_msg(
    transport_t *transport,
    uint8_t msg_type,
    const uint8_t *payload_bytes,
    uint16_t payload_bytes_len)
{
    s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
    s61_assert(payload_bytes_len == 0u || payload_bytes != NULL);

    if (transport == NULL) {
        return APP_CONTROLLER_ERR_TRANSPORT;
    }

    transport_message_t message;
    message.message_type = msg_type;
    message.payload_bytes_len = payload_bytes_len;
    if (payload_bytes_len > 0u) {
        (void)memcpy(message.payload_bytes, payload_bytes, payload_bytes_len);
    }

    transport_status_t tx_status = transport_send(transport, &message);
    if (tx_status != TRANSPORT_STATUS_OK) {
        return APP_CONTROLLER_ERR_TRANSPORT;
    }
    return APP_CONTROLLER_OK;
}

/* Sound and arrange share the Track and Clips buttons with Shift, so those LEDs stay lit. */
static app_page_t app_controller_led_page(const app_controller_t *controller)
{
    s61_assert(controller != NULL);
    if (controller->active_page == APP_PAGE_SOUND) {
        return APP_PAGE_TRACK;
    }
    if (controller->active_page == APP_PAGE_ARRANGE) {
        return APP_PAGE_CLIPS;
    }
    return controller->active_page;
}

static uint8_t app_controller_sub_page_color(const app_controller_t *controller, uint8_t index)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page == APP_PAGE_SOUND ||
        controller->active_page == APP_PAGE_ARRANGE);

    uint8_t sub_count = (controller->active_page == APP_PAGE_SOUND)
        ? (uint8_t)APP_SOUND_PAGE_COUNT
        : (uint8_t)APP_ARRANGE_PAGE_COUNT;
    uint8_t sub_active = (controller->active_page == APP_PAGE_SOUND)
        ? (uint8_t)controller->sound.active_page
        : (uint8_t)controller->arrange.active_page;
    if (index >= sub_count) {
        return APP_LIGHTS_COLOR_OFF;
    }
    return (index == sub_active) ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM;
}

static uint8_t app_controller_nearest_ni_color(uint8_t r, uint8_t g, uint8_t b)
{
    static const uint8_t palette[16][3] = {
        {255u, 0u, 0u}, {255u, 60u, 0u}, {255u, 120u, 0u}, {255u, 180u, 0u},
        {255u, 255u, 0u}, {128u, 255u, 0u}, {0u, 255u, 0u}, {0u, 255u, 128u},
        {0u, 255u, 255u}, {0u, 160u, 255u}, {0u, 0u, 255u}, {96u, 0u, 255u},
        {150u, 0u, 255u}, {200u, 0u, 255u}, {255u, 0u, 255u}, {255u, 0u, 128u}
    };

    uint8_t high = r;
    if (g > high) {
        high = g;
    }
    if (b > high) {
        high = b;
    }
    uint8_t low = r;
    if (g < low) {
        low = g;
    }
    if (b < low) {
        low = b;
    }

    uint32_t span = (uint32_t)(high - low);
    if (span * 4u <= (uint32_t)high) {
        return APP_LIGHTS_COLOR_WHITE_HUE;
    }

    int32_t fr = (int32_t)(((uint32_t)(r - low) * 255u) / span);
    int32_t fg = (int32_t)(((uint32_t)(g - low) * 255u) / span);
    int32_t fb = (int32_t)(((uint32_t)(b - low) * 255u) / span);

    uint8_t best = 1u;
    uint32_t best_dist = UINT32_MAX;
    for (uint8_t i = 0u; i < 16u; i++) {
        int32_t dr = (int32_t)palette[i][0] - fr;
        int32_t dg = (int32_t)palette[i][1] - fg;
        int32_t db = (int32_t)palette[i][2] - fb;
        uint32_t dist = (uint32_t)((dr * dr) + (dg * dg) + (db * db));
        if (dist < best_dist) {
            best_dist = dist;
            best = (uint8_t)(i + 1u);
        }
    }
    return best;
}

static bool app_controller_current_track_has_flag(
    const app_controller_t *controller,
    uint8_t flag_bit)
{
    s61_assert(controller != NULL);
    if (controller->current_track_index < controller->first_track_index) {
        return false;
    }
    uint8_t offset = (uint8_t)(controller->current_track_index - controller->first_track_index);
    if (offset >= APP_BANK_TRACK_COUNT) {
        return false;
    }
    return (controller->track_bank[offset].flags & flag_bit) != 0u;
}

static void app_controller_refresh_transport_lights(app_controller_t *controller)
{
    s61_assert(controller != NULL);

    uint8_t rec_color = APP_COLOR_RED_DIM;
    if (controller->transport_recording) {
        rec_color = APP_COLOR_RED_BRIGHT;
    } else if (controller->transport_overdub && controller->blink_phase) {
        rec_color = APP_COLOR_RED_BRIGHT;
    }

    uint8_t tempo_color = (controller->transport_playing && controller->blink_phase)
        ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM;
    bool cur_muted = app_controller_current_track_has_flag(controller, APP_TRACK_FLAG_MUTE);
    bool cur_soloed = app_controller_current_track_has_flag(controller, APP_TRACK_FLAG_SOLO);

    app_lights_set_button(
        &controller->lights,
        APP_LED_SHIFT,
        controller->shift_held ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM);
    app_lights_set_button(
        &controller->lights,
        APP_LED_PLAY,
        controller->transport_playing ? APP_COLOR_GREEN_BRIGHT : APP_COLOR_GREEN_DIM);
    app_lights_set_button(
        &controller->lights,
        APP_LED_STOP,
        controller->stop_held ? APP_COLOR_SINGLE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_lights_set_button(&controller->lights, APP_LED_RECORD, rec_color);
    app_lights_set_button(
        &controller->lights,
        APP_LED_LOOP,
        controller->transport_loop ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM);
    app_lights_set_button(
        &controller->lights,
        APP_LED_METRO,
        controller->transport_metronome ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM);
    app_lights_set_button(&controller->lights, APP_LED_TEMPO, tempo_color);
    app_lights_set_button(
        &controller->lights,
        APP_LED_MUTE,
        cur_muted ? APP_COLOR_ORANGE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_lights_set_button(
        &controller->lights,
        APP_LED_SOLO,
        cur_soloed ? APP_COLOR_BLUE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_lights_set_button(
        &controller->lights,
        APP_LED_KEY_MODE,
        controller->key_lights_enabled ? APP_COLOR_SINGLE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_lights_set_button(
        &controller->lights,
        APP_LED_FIXED_VEL,
        controller->fixed_vel_active ? APP_COLOR_SINGLE_BRIGHT : APP_COLOR_SINGLE_DIM);
}

static void app_controller_refresh_lights(app_controller_t *controller)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page < APP_PAGE_COUNT);

    app_controller_refresh_transport_lights(controller);

    static const uint8_t page_leds[APP_PAGE_BUTTON_COUNT] = {
        [APP_PAGE_TRACK] = APP_LED_PAGE_TRACK,
        [APP_PAGE_MIXER] = APP_LED_PAGE_MIXER,
        [APP_PAGE_QLINKS] = APP_LED_PAGE_QLINKS,
        [APP_PAGE_CLIPS] = APP_LED_PAGE_CLIPS,
        [APP_PAGE_SETUP] = APP_LED_PAGE_SETUP
    };
    uint8_t lit_page = (uint8_t)app_controller_led_page(controller);
    for (uint8_t page = 0u; page < APP_PAGE_BUTTON_COUNT; page++) {
        uint8_t color = (page == lit_page) ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM;
        app_lights_set_button(&controller->lights, page_leds[page], color);
    }

    for (uint8_t index = 0u; index < APP_BANK_TRACK_COUNT; index++) {
        uint8_t color = APP_LIGHTS_COLOR_OFF;
        if (controller->active_page == APP_PAGE_SETUP) {
            if (index < APP_SETUP_TAB_COUNT) {
                color = (index == controller->setup_nav.tab_index)
                    ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM;
            }
        } else if (controller->active_page == APP_PAGE_QLINKS) {
            if (index < APP_QLINK_PAGE_COUNT) {
                color = (index == controller->qlink_page_index)
                    ? APP_COLOR_BLUE_BRIGHT : APP_COLOR_WHITE_DIM;
            }
        } else if (controller->active_page == APP_PAGE_SOUND ||
                   controller->active_page == APP_PAGE_ARRANGE) {
            color = app_controller_sub_page_color(controller, index);
        } else {
            const app_track_slot_t *slot = &controller->track_bank[index];
            uint8_t track_index = (uint8_t)(controller->first_track_index + index);
            bool selected = (track_index == controller->current_track_index);
            if ((controller->active_page == APP_PAGE_TRACK ||
                 controller->active_page == APP_PAGE_MIXER) &&
                slot->has_color) {
                uint8_t hue = app_controller_nearest_ni_color(
                    slot->color_rgb[0], slot->color_rgb[1], slot->color_rgb[2]);
                color = (uint8_t)(hue * 4u + (selected ? 3u : 0u));
            } else {
                color = selected ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM;
            }
        }
        app_lights_set_button(&controller->lights, (uint8_t)(APP_LED_F1_BASE + index), color);
    }

    bool halo_red = controller->encoder_mpc_mode || controller->shift_held;
    app_lights_set_encoder_ring(&controller->lights, halo_red, APP_LIGHTS_ENCODER_DIR_ALL);
}

static app_controller_status_t app_controller_handle_hello(
    app_controller_t *controller,
    const transport_message_t *message,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < APP_HELLO_PAYLOAD_BYTES_MIN) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }
    if (message->payload_bytes[LAYOUT_HELLO_PROTOCOL_VERSION_OFFSET] != PROTOCOL_VERSION_V1) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    controller->handshake_done = true;
    controller->peer_api_version = message->payload_bytes[LAYOUT_HELLO_API_VERSION_OFFSET];
    return app_controller_send_options_sync(controller, transport);
}

/* Lets the MPC script mirror the options the helper loaded from options.txt. */
static app_controller_status_t app_controller_send_options_sync(
    const app_controller_t *controller,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    if (transport == NULL) {
        return APP_CONTROLLER_OK;
    }

    uint8_t payload[APP_OPTIONS_SYNC_BYTES_MAX];
    uint16_t payload_len = 0u;
    app_options_status_t status = app_options_encode_sync(
        &controller->options,
        payload,
        sizeof(payload),
        &payload_len);
    s61_assert(status == APP_OPTIONS_OK);
    s61_assert(payload_len <= LAYOUT_SETUP_OPTIONS_SYNC_BYTES_MAX);
    return app_controller_send_msg(transport, MSG_SETUP_OPTIONS_SYNC, payload, payload_len);
}

static app_controller_status_t app_controller_handle_options_sync(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    app_options_status_t status = app_options_decode_sync(
        &controller->options,
        message->payload_bytes,
        message->payload_bytes_len);
    if (status == APP_OPTIONS_OK) {
        return APP_CONTROLLER_OK;
    }
    return (status == APP_OPTIONS_ERR_RANGE) ? APP_CONTROLLER_ERR_RANGE : APP_CONTROLLER_ERR_MALFORMED;
}

static app_controller_status_t app_controller_from_feed(app_feed_status_t status)
{
    if (status == APP_FEED_OK) {
        return APP_CONTROLLER_OK;
    }
    return (status == APP_FEED_ERR_RANGE) ? APP_CONTROLLER_ERR_RANGE : APP_CONTROLLER_ERR_MALFORMED;
}

static app_controller_status_t app_controller_handle_page_message(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    switch (message->message_type) {
    case MSG_STATE_FX_SLOT:
        return app_controller_from_feed(app_feed_fx_slot(&controller->sound, message));
    case MSG_STATE_FX_PRESETS:
        return app_controller_from_feed(app_feed_fx_presets(&controller->sound, message));
    case MSG_STATE_LIST:
        return app_controller_from_feed(app_feed_list(&controller->sound, message));
    case MSG_STATE_SOUND_KNOB:
        return app_controller_from_feed(app_feed_sound_knob(&controller->sound, message));
    case MSG_STATE_TIMELINE:
        return app_controller_from_feed(app_feed_timeline(&controller->arrange, message));
    case MSG_STATE_NOTE:
        return app_controller_from_feed(app_feed_note(&controller->arrange, message));
    case MSG_STATE_SEQUENCE:
        return app_controller_from_feed(app_feed_sequence(&controller->arrange, message));
    case MSG_STATE_SONG:
        return app_controller_from_feed(app_feed_song(&controller->arrange, message));
    default:
        return APP_CONTROLLER_ERR_UNSUPPORTED;
    }
}

/* Shift plus Track opens the sound pages, Shift plus Clips opens the arrange pages. */
static app_page_t app_controller_page_for_button(
    const app_controller_t *controller,
    uint8_t button_id)
{
    s61_assert(controller != NULL);
    s61_assert(button_id >= APP_BTN_PAGE_TRACK);
    s61_assert(button_id <= APP_BTN_PAGE_SETUP);

    if (controller->shift_held && button_id == APP_BTN_PAGE_TRACK) {
        return APP_PAGE_SOUND;
    }
    if (controller->shift_held && button_id == APP_BTN_PAGE_CLIPS) {
        return APP_PAGE_ARRANGE;
    }
    return (app_page_t)(button_id - APP_BTN_PAGE_TRACK);
}

static app_controller_status_t app_controller_encoder_sound(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page == APP_PAGE_SOUND);

    if (delta != 0) {
        (void)app_pages_sound_encoder_turn(&controller->sound, delta);
    }
    if (pushed) {
        uint8_t op = 0u;
        uint8_t arg_a = 0u;
        uint8_t arg_b = 0u;
        if (app_pages_sound_encoder_push(&controller->sound, &op, &arg_a, &arg_b)) {
            uint8_t payload[LAYOUT_CMD_EFFECTS_RPC_BYTES_MAX];
            payload[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] = op;
            payload[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] = arg_a;
            payload[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] = arg_b;
            return app_controller_send_msg(
                transport,
                MSG_CMD_EFFECTS_RPC,
                payload,
                LAYOUT_CMD_EFFECTS_RPC_BYTES_MAX);
        }
    }
    return APP_CONTROLLER_OK;
}

static void app_controller_encoder_arrange(app_controller_t *controller, int8_t delta)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page == APP_PAGE_ARRANGE);

    if (delta == 0) {
        return;
    }
    if (controller->arrange.active_page == APP_ARRANGE_PAGE_ARRANGE) {
        app_pages_arrange_move_playhead(&controller->arrange, (int16_t)delta);
    } else if (controller->arrange.active_page == APP_ARRANGE_PAGE_NOTES) {
        (void)app_pages_arrange_transpose_note(&controller->arrange, delta);
    } else if (controller->arrange.active_page == APP_ARRANGE_PAGE_SEQUENCES) {
        (void)app_pages_arrange_move_sequence_cursor(&controller->arrange, delta);
    } else if (controller->arrange.active_page == APP_ARRANGE_PAGE_SONG) {
        (void)app_pages_arrange_move_song_step(&controller->arrange, delta);
    }
}

static app_controller_status_t app_controller_handle_ping(
    const transport_message_t *message,
    transport_t *transport)
{
    s61_assert(message != NULL);
    s61_assert(message->payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);

    return app_controller_send_msg(
        transport,
        MSG_PONG,
        message->payload_bytes,
        message->payload_bytes_len);
}

static app_controller_status_t app_controller_handle_state_transport(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < APP_TRANSPORT_PAYLOAD_BYTES_MIN) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    uint8_t flags = message->payload_bytes[LAYOUT_STATE_TRANSPORT_FLAGS_OFFSET];
    uint16_t bpm_x100 = app_controller_get_u16_le(
        &message->payload_bytes[LAYOUT_STATE_TRANSPORT_BPM_X100_OFFSET]);
    uint32_t ticks = app_controller_get_u32_le(
        &message->payload_bytes[LAYOUT_STATE_TRANSPORT_TICKS_OFFSET]);

    controller->transport_playing = (flags & APP_TRANSPORT_FLAG_PLAYING) != 0u;
    controller->transport_recording = (flags & APP_TRANSPORT_FLAG_RECORDING) != 0u;
    controller->transport_overdub = (flags & APP_TRANSPORT_FLAG_OVERDUB) != 0u;
    controller->transport_loop = (flags & APP_TRANSPORT_FLAG_LOOP) != 0u;
    controller->transport_metronome = (flags & APP_TRANSPORT_FLAG_METRONOME) != 0u;
    controller->tempo_bpm_x10 = (uint16_t)(((uint32_t)bpm_x100 + 5u) / 10u);

    uint32_t ticks_per_bar = APP_TICKS_PER_BEAT * APP_BEATS_PER_BAR;
    controller->bar_number = (ticks / ticks_per_bar) + 1u;
    uint32_t bar_rem = ticks % ticks_per_bar;
    controller->beat_number = (uint8_t)((bar_rem / APP_TICKS_PER_BEAT) + 1u);
    controller->tick_number = (uint16_t)(bar_rem % APP_TICKS_PER_BEAT);

    app_controller_refresh_lights(controller);
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_handle_state_track(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < APP_TRACK_PAYLOAD_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    uint8_t track_index = message->payload_bytes[LAYOUT_STATE_TRACK_TRACK_INDEX_OFFSET];
    uint8_t flags = message->payload_bytes[LAYOUT_STATE_TRACK_FLAGS_OFFSET];
    uint8_t volume_u8 = message->payload_bytes[LAYOUT_STATE_TRACK_VOLUME_OFFSET];
    uint8_t pan_u8 = message->payload_bytes[LAYOUT_STATE_TRACK_PAN_OFFSET];
    uint8_t name_len = message->payload_bytes[LAYOUT_STATE_TRACK_NAME_LEN_OFFSET];

    if (track_index > APP_TRACK_INDEX_MAX ||
        volume_u8 > APP_PARAM_VALUE_MAX ||
        pan_u8 > APP_PARAM_VALUE_MAX) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    if (name_len > APP_TRACK_NAME_BYTES_MAX ||
        message->payload_bytes_len < (uint16_t)(APP_TRACK_PAYLOAD_HEADER_BYTES + name_len)) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    controller->current_track_index = track_index;
    controller->first_track_index = (uint8_t)(
        (track_index / APP_BANK_TRACK_COUNT) * APP_BANK_TRACK_COUNT);

    uint8_t slot_index = (uint8_t)(track_index % APP_BANK_TRACK_COUNT);
    app_track_slot_t *slot = &controller->track_bank[slot_index];
    slot->is_used = true;
    slot->flags = flags;
    slot->volume_u8 = volume_u8;
    slot->pan_u8 = pan_u8;
    if (name_len > 0u) {
        (void)memcpy(slot->name, &message->payload_bytes[APP_TRACK_PAYLOAD_HEADER_BYTES], name_len);
    }
    slot->name[name_len] = '\0';

    app_controller_refresh_lights(controller);
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_handle_state_mixer(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < APP_MIXER_PAYLOAD_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    uint8_t first_track = message->payload_bytes[LAYOUT_STATE_MIXER_FIRST_TRACK_OFFSET];
    uint8_t track_count = message->payload_bytes[LAYOUT_STATE_MIXER_TRACK_COUNT_OFFSET];

    if (first_track > APP_TRACK_INDEX_MAX || track_count > APP_BANK_TRACK_COUNT) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    uint16_t required_bytes = (uint16_t)(
        APP_MIXER_PAYLOAD_HEADER_BYTES + (track_count * APP_MIXER_TRACK_STRIDE_BYTES));
    if (message->payload_bytes_len < required_bytes) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    for (uint8_t index = 0u; index < track_count; index++) {
        uint16_t offset = (uint16_t)(
            APP_MIXER_PAYLOAD_HEADER_BYTES + (index * APP_MIXER_TRACK_STRIDE_BYTES));
        if (message->payload_bytes[offset + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] >
                APP_PARAM_VALUE_MAX ||
            message->payload_bytes[offset + LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET] >
                APP_PARAM_VALUE_MAX) {
            return APP_CONTROLLER_ERR_RANGE;
        }
    }

    controller->first_track_index = first_track;
    for (uint8_t index = 0u; index < track_count; index++) {
        uint16_t offset = (uint16_t)(
            APP_MIXER_PAYLOAD_HEADER_BYTES + (index * APP_MIXER_TRACK_STRIDE_BYTES));
        app_track_slot_t *slot = &controller->track_bank[index];
        slot->is_used = true;
        slot->flags = message->payload_bytes[offset + LAYOUT_STATE_MIXER_RECORD_FLAGS_OFFSET];
        slot->volume_u8 = message->payload_bytes[offset + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET];
        slot->pan_u8 = message->payload_bytes[offset + LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET];
    }

    if (track_count == 0u) {
        controller->active_page = APP_PAGE_SOUND;
        app_pages_sound_open_projects(&controller->sound);
    } else if (
        controller->active_page == APP_PAGE_SOUND &&
        controller->sound.active_page == APP_SOUND_PAGE_LIST &&
        controller->sound.list.kind == APP_LIST_KIND_PROJECTS) {
        controller->active_page = APP_PAGE_TRACK;
    }

    app_controller_refresh_lights(controller);
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_handle_state_qlink(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < APP_QLINK_PAYLOAD_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    uint8_t qlink_index = message->payload_bytes[LAYOUT_STATE_QLINK_QLINK_INDEX_OFFSET];
    uint8_t value_u8 = message->payload_bytes[LAYOUT_STATE_QLINK_VALUE_OFFSET];
    uint8_t name_len = message->payload_bytes[LAYOUT_STATE_QLINK_NAME_LEN_OFFSET];

    if (qlink_index >= APP_QLINK_COUNT_MAX || value_u8 > APP_PARAM_VALUE_MAX) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    if (name_len > APP_QLINK_NAME_BYTES_MAX ||
        message->payload_bytes_len < (uint16_t)(APP_QLINK_PAYLOAD_HEADER_BYTES + name_len)) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    app_qlink_slot_t *slot = &controller->qlinks[qlink_index];
    slot->is_used = true;
    slot->value_u8 = value_u8;
    if (name_len > 0u) {
        (void)memcpy(slot->name, &message->payload_bytes[APP_QLINK_PAYLOAD_HEADER_BYTES], name_len);
    }
    slot->name[name_len] = '\0';
    return APP_CONTROLLER_OK;
}

static bool app_controller_scan_pstring(
    const transport_message_t *message,
    size_t *offset_io,
    uint8_t max_len,
    const uint8_t **start_out,
    uint8_t *len_out)
{
    s61_assert(message != NULL);
    s61_assert(offset_io != NULL);
    s61_assert(start_out != NULL);
    s61_assert(len_out != NULL);

    if (*offset_io >= message->payload_bytes_len) {
        return false;
    }
    uint8_t len = message->payload_bytes[*offset_io];
    *offset_io += 1u;
    if (len > max_len || (*offset_io + len) > message->payload_bytes_len) {
        return false;
    }
    const uint8_t *text = &message->payload_bytes[*offset_io];
    for (uint8_t i = 0u; i < len; i++) {
        if (text[i] == 0u) {
            return false;
        }
    }
    *start_out = text;
    *len_out = len;
    *offset_io += len;
    return true;
}

static app_controller_status_t app_controller_handle_state_track_meta(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_TRACK_META_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    const uint8_t *bytes = message->payload_bytes;
    uint8_t track_index = bytes[LAYOUT_STATE_TRACK_META_TRACK_INDEX_OFFSET];
    if (track_index > APP_TRACK_INDEX_MAX) {
        return APP_CONTROLLER_ERR_RANGE;
    }

    size_t offset = LAYOUT_STATE_TRACK_META_HEADER_BYTES;
    const uint8_t *type_ptr = NULL;
    const uint8_t *preset_ptr = NULL;
    uint8_t type_len = 0u;
    uint8_t preset_len = 0u;
    if (!app_controller_scan_pstring(
            message, &offset, APP_TRACK_META_TEXT_BYTES_MAX, &type_ptr, &type_len) ||
        !app_controller_scan_pstring(
            message, &offset, APP_TRACK_META_TEXT_BYTES_MAX, &preset_ptr, &preset_len) ||
        offset != message->payload_bytes_len) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    uint8_t color_r = bytes[LAYOUT_STATE_TRACK_META_COLOR_R_OFFSET];
    uint8_t color_g = bytes[LAYOUT_STATE_TRACK_META_COLOR_G_OFFSET];
    uint8_t color_b = bytes[LAYOUT_STATE_TRACK_META_COLOR_B_OFFSET];

    if (track_index >= controller->first_track_index &&
        track_index < (uint16_t)controller->first_track_index + APP_BANK_TRACK_COUNT) {
        uint8_t bank_idx = (uint8_t)(track_index - controller->first_track_index);
        app_track_slot_t *slot = &controller->track_bank[bank_idx];
        slot->has_color = true;
        slot->color_rgb[0] = color_r;
        slot->color_rgb[1] = color_g;
        slot->color_rgb[2] = color_b;
        if (type_len > 0u) {
            (void)memcpy(slot->track_type, type_ptr, type_len);
        }
        slot->track_type[type_len] = '\0';
        if (preset_len > 0u) {
            (void)memcpy(slot->preset_name, preset_ptr, preset_len);
        }
        slot->preset_name[preset_len] = '\0';
    }

    if (track_index == controller->current_track_index) {
        controller->current_track_has_color = true;
        controller->current_track_color_rgb[0] = color_r;
        controller->current_track_color_rgb[1] = color_g;
        controller->current_track_color_rgb[2] = color_b;
        if (type_len > 0u) {
            (void)memcpy(controller->current_track_type, type_ptr, type_len);
        }
        controller->current_track_type[type_len] = '\0';
        if (preset_len > 0u) {
            (void)memcpy(controller->current_track_preset, preset_ptr, preset_len);
        }
        controller->current_track_preset[preset_len] = '\0';
    }
    app_controller_refresh_lights(controller);
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_handle_state_clip(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_CLIP_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    const uint8_t *bytes = message->payload_bytes;
    uint8_t track_index = bytes[LAYOUT_STATE_CLIP_TRACK_INDEX_OFFSET];
    uint8_t clip_row = bytes[LAYOUT_STATE_CLIP_CLIP_ROW_OFFSET];
    uint8_t state_char = bytes[LAYOUT_STATE_CLIP_STATE_CHAR_OFFSET];
    uint8_t name_len = bytes[LAYOUT_STATE_CLIP_NAME_LEN_OFFSET];

    if (track_index > APP_TRACK_INDEX_MAX || clip_row >= APP_CLIP_ROW_COUNT) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    if (name_len > APP_CLIP_NAME_BYTES_MAX ||
        message->payload_bytes_len < (uint16_t)(LAYOUT_STATE_CLIP_HEADER_BYTES + name_len)) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    if (track_index < controller->first_track_index ||
        track_index >= (uint16_t)controller->first_track_index + APP_BANK_TRACK_COUNT) {
        return APP_CONTROLLER_OK;
    }

    uint8_t col = (uint8_t)(track_index - controller->first_track_index);
    app_clip_slot_t *clip = &controller->clips[clip_row][col];
    if (state_char == 0u) {
        clip->is_used = false;
        clip->state_char = 0u;
        clip->name[0] = '\0';
        return APP_CONTROLLER_OK;
    }

    clip->is_used = true;
    clip->state_char = state_char;
    clip->color_rgb[0] = bytes[LAYOUT_STATE_CLIP_COLOR_R_OFFSET];
    clip->color_rgb[1] = bytes[LAYOUT_STATE_CLIP_COLOR_G_OFFSET];
    clip->color_rgb[2] = bytes[LAYOUT_STATE_CLIP_COLOR_B_OFFSET];
    if (name_len > 0u) {
        (void)memcpy(clip->name, &bytes[LAYOUT_STATE_CLIP_HEADER_BYTES], name_len);
    }
    clip->name[name_len] = '\0';
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_handle_state_key_lights(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_KEY_LIGHTS_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    const uint8_t *bytes = message->payload_bytes;
    uint8_t first_note = bytes[LAYOUT_STATE_KEY_LIGHTS_FIRST_NOTE_OFFSET];
    uint8_t count = bytes[LAYOUT_STATE_KEY_LIGHTS_COUNT_OFFSET];

    if (first_note >= APP_MIDI_NOTE_COUNT || count > APP_KEY_COUNT_S61) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    if (message->payload_bytes_len < (uint16_t)(LAYOUT_STATE_KEY_LIGHTS_HEADER_BYTES + count)) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    const uint8_t *colors = &bytes[LAYOUT_STATE_KEY_LIGHTS_HEADER_BYTES];
    for (uint8_t i = 0u; i < count; i++) {
        if (colors[i] > APP_LIGHTS_NOTE_COLOR_MAX) {
            return APP_CONTROLLER_ERR_RANGE;
        }
    }

    for (uint8_t i = 0u; i < count; i++) {
        uint16_t note_wide = (uint16_t)first_note + (uint16_t)i;
        if (note_wide < APP_MIDI_NOTE_COUNT) {
            uint8_t note = (uint8_t)note_wide;
            controller->key_light_colors[note] = colors[i];
            if (controller->key_lights_enabled) {
                app_lights_set_note_color(&controller->lights, note, colors[i]);
            }
        }
    }
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_handle_setup_option(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    uint8_t option_index = 0u;
    app_options_status_t opt_status = app_options_decode_set(
        &controller->options,
        message->payload_bytes,
        message->payload_bytes_len,
        &option_index);

    if (opt_status == APP_OPTIONS_OK) {
        s61_assert(option_index < APP_OPTION_COUNT_MAX);
        return APP_CONTROLLER_OK;
    }
    if (opt_status == APP_OPTIONS_ERR_RANGE) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    return APP_CONTROLLER_ERR_MALFORMED;
}

static app_controller_status_t app_controller_on_transport_button(
    const app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(button_id >= APP_BTN_PLAY);
    s61_assert(button_id <= APP_BTN_UNDO);

    uint8_t mpc_btn = 0u;
    switch (button_id) {
    case APP_BTN_PLAY:
        mpc_btn = controller->shift_held ? APP_MPC_BTN_PLAY_START : APP_MPC_BTN_PLAY;
        break;
    case APP_BTN_STOP:
        mpc_btn = APP_MPC_BTN_STOP;
        break;
    case APP_BTN_RECORD:
        mpc_btn = controller->shift_held ? APP_MPC_BTN_OVERDUB : APP_MPC_BTN_RECORD;
        break;
    case APP_BTN_LOOP:
        mpc_btn = APP_MPC_BTN_LOOP;
        break;
    case APP_BTN_METRO:
        mpc_btn = controller->shift_held ? APP_MPC_BTN_COUNT_IN : APP_MPC_BTN_METRONOME;
        break;
    case APP_BTN_UNDO:
        mpc_btn = controller->shift_held ? APP_MPC_BTN_REDO : APP_MPC_BTN_UNDO;
        break;
    default:
        return APP_CONTROLLER_ERR_RANGE;
    }

    uint8_t payload[APP_CMD_BUTTON_BYTES_LEN];
    payload[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] = mpc_btn;
    payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = pressed ? 1u : 0u;
    return app_controller_send_msg(
        transport,
        MSG_CMD_PRESS_BUTTON,
        payload,
        APP_CMD_BUTTON_BYTES_LEN);
}

static app_controller_status_t app_controller_on_global_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(button_id >= APP_BTN_QUANTIZE);
    s61_assert(button_id <= APP_BTN_MIDI);

    if (pressed && button_id == APP_BTN_FIXED_VEL) {
        controller->fixed_vel_active = !controller->fixed_vel_active;
    }
    if (pressed && button_id == APP_BTN_BROWSER) {
        controller->active_page = APP_PAGE_SOUND;
        (void)app_pages_sound_set_page(&controller->sound, APP_SOUND_PAGE_LIST);
        if (controller->sound.list.kind == APP_LIST_KIND_PROJECTS) {
            (void)app_pages_sound_set_list_kind(&controller->sound, APP_LIST_KIND_PLUGINS);
        }
    } else if (pressed && button_id == APP_BTN_INSTANCE) {
        if (controller->active_page == APP_PAGE_ARRANGE &&
            controller->arrange.active_page == APP_ARRANGE_PAGE_SEQUENCES) {
            (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_SONG);
        } else {
            controller->active_page = APP_PAGE_ARRANGE;
            (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_SEQUENCES);
        }
    }

    uint8_t mpc_btn = 0u;
    switch (button_id) {
    case APP_BTN_QUANTIZE: mpc_btn = APP_MPC_BTN_QUANTIZE; break;
    case APP_BTN_AUTO: mpc_btn = APP_MPC_BTN_AUTO; break;
    case APP_BTN_TEMPO: mpc_btn = APP_MPC_BTN_TEMPO; break;
    case APP_BTN_SCALE: mpc_btn = APP_MPC_BTN_SCALE; break;
    case APP_BTN_ARP: mpc_btn = APP_MPC_BTN_ARP; break;
    case APP_BTN_FIXED_VEL: mpc_btn = APP_MPC_BTN_FIXED_VEL; break;
    case APP_BTN_BROWSER: mpc_btn = APP_MPC_BTN_BROWSER; break;
    case APP_BTN_CLEAR: mpc_btn = APP_MPC_BTN_ERASE; break;
    case APP_BTN_INSTANCE: mpc_btn = APP_MPC_BTN_INSTANCE; break;
    case APP_BTN_MIDI: mpc_btn = APP_MPC_BTN_MIDI; break;
    default: return APP_CONTROLLER_ERR_RANGE;
    }

    uint8_t payload[APP_CMD_BUTTON_BYTES_LEN];
    payload[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] = mpc_btn;
    payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = pressed ? 1u : 0u;
    return app_controller_send_msg(
        transport,
        MSG_CMD_PRESS_BUTTON,
        payload,
        APP_CMD_BUTTON_BYTES_LEN);
}

static app_controller_status_t app_controller_clear_bank_flag(
    app_controller_t *controller,
    uint8_t flag_bit,
    uint8_t param_id,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    for (uint8_t idx = 0u; idx < APP_BANK_TRACK_COUNT; idx++) {
        app_track_slot_t *slot = &controller->track_bank[idx];
        if ((slot->flags & flag_bit) == 0u) {
            continue;
        }
        slot->flags = (uint8_t)(slot->flags & (uint8_t)(~flag_bit));
        uint16_t track_wide = (uint16_t)controller->first_track_index + (uint16_t)idx;
        if (track_wide > APP_TRACK_INDEX_MAX) {
            continue;
        }
        uint8_t payload[APP_CMD_PARAM_BYTES_LEN];
        payload[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET] = (uint8_t)track_wide;
        payload[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] = param_id;
        payload[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] = 0u;
        app_controller_status_t st = app_controller_send_msg(
            transport, MSG_CMD_TRACK_PARAM, payload, APP_CMD_PARAM_BYTES_LEN);
        if (st != APP_CONTROLLER_OK) {
            return st;
        }
    }
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_toggle_track_flag(
    app_controller_t *controller,
    uint8_t f_index,
    uint8_t track_index,
    uint8_t flag_bit,
    uint8_t param_id,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(f_index < APP_BANK_TRACK_COUNT);
    s61_assert(track_index <= APP_TRACK_INDEX_MAX);

    app_track_slot_t *slot = &controller->track_bank[f_index];
    bool next_val = (slot->flags & flag_bit) == 0u;
    slot->flags = next_val
        ? (uint8_t)(slot->flags | flag_bit)
        : (uint8_t)(slot->flags & (uint8_t)(~flag_bit));
    uint8_t payload[APP_CMD_PARAM_BYTES_LEN];
    payload[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET] = track_index;
    payload[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] = param_id;
    payload[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] = next_val ? 1u : 0u;
    return app_controller_send_msg(
        transport, MSG_CMD_TRACK_PARAM, payload, APP_CMD_PARAM_BYTES_LEN);
}

static app_controller_status_t app_controller_toggle_current_track_flag(
    app_controller_t *controller,
    uint8_t flag_bit,
    uint8_t param_id,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    uint8_t track_index = controller->current_track_index;
    if (track_index >= controller->first_track_index &&
        track_index < (uint16_t)controller->first_track_index + APP_BANK_TRACK_COUNT) {
        uint8_t f_index = (uint8_t)(track_index - controller->first_track_index);
        return app_controller_toggle_track_flag(
            controller, f_index, track_index, flag_bit, param_id, transport);
    }
    uint8_t payload[APP_CMD_PARAM_BYTES_LEN];
    payload[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET] = track_index;
    payload[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] = param_id;
    payload[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] = 1u;
    return app_controller_send_msg(
        transport, MSG_CMD_TRACK_PARAM, payload, APP_CMD_PARAM_BYTES_LEN);
}

static app_controller_status_t app_controller_on_mute_solo_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(button_id == APP_BTN_MUTE || button_id == APP_BTN_SOLO);

    bool is_mute = (button_id == APP_BTN_MUTE);
    uint8_t flag_bit = is_mute ? APP_TRACK_FLAG_MUTE : APP_TRACK_FLAG_SOLO;
    uint8_t param_id = is_mute ? APP_TRACK_PARAM_MUTE : APP_TRACK_PARAM_SOLO;
    bool *held = is_mute ? &controller->mute_held : &controller->solo_held;
    bool *used_chord = is_mute ? &controller->mute_used_chord : &controller->solo_used_chord;

    if (pressed) {
        *held = true;
        *used_chord = false;
        if (controller->shift_held) {
            *used_chord = true;
            return app_controller_clear_bank_flag(controller, flag_bit, param_id, transport);
        }
        return APP_CONTROLLER_OK;
    }

    *held = false;
    bool should_toggle = !(*used_chord) && !controller->shift_held;
    *used_chord = false;
    if (should_toggle) {
        return app_controller_toggle_current_track_flag(
            controller, flag_bit, param_id, transport);
    }
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_on_key_mode_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->shift_held) {
        uint8_t payload[APP_CMD_BUTTON_BYTES_LEN];
        payload[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] = APP_MPC_BTN_KEY_MODE_ADD;
        payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = pressed ? 1u : 0u;
        return app_controller_send_msg(
            transport, MSG_CMD_PRESS_BUTTON, payload, APP_CMD_BUTTON_BYTES_LEN);
    }
    if (!pressed) {
        return APP_CONTROLLER_OK;
    }

    controller->key_lights_enabled = !controller->key_lights_enabled;
    for (uint16_t note = 0u; note < APP_MIDI_NOTE_COUNT; note++) {
        uint8_t color = controller->key_lights_enabled
            ? controller->key_light_colors[note]
            : APP_LIGHTS_COLOR_OFF;
        app_lights_set_note_color(&controller->lights, (uint8_t)note, color);
    }
    app_controller_show_message(
        controller,
        controller->key_lights_enabled ? "Key lights on" : "Key lights off");
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_on_extra_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(button_id >= APP_BTN_PRESET_UP && button_id <= APP_BTN_SCENE);

    if (button_id == APP_BTN_PRESET_UP || button_id == APP_BTN_PRESET_DOWN) {
        uint8_t payload[APP_CMD_BUTTON_BYTES_LEN];
        payload[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] =
            (button_id == APP_BTN_PRESET_UP) ? APP_MPC_BTN_PRESET_UP : APP_MPC_BTN_PRESET_DOWN;
        payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = pressed ? 1u : 0u;
        return app_controller_send_msg(
            transport, MSG_CMD_PRESS_BUTTON, payload, APP_CMD_BUTTON_BYTES_LEN);
    }
    if (!pressed) {
        return APP_CONTROLLER_OK;
    }
    if (button_id == APP_BTN_PLUGIN) {
        controller->active_page = APP_PAGE_QLINKS;
    } else if (button_id == APP_BTN_SCENE) {
        controller->active_page = app_controller_page_for_button(controller, APP_BTN_PAGE_CLIPS);
    } else if (button_id == APP_BTN_PATTERN) {
        controller->qlink_page_index = (controller->qlink_page_index == 0u) ? 1u : 0u;
    }
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_on_f_button(
    app_controller_t *controller,
    uint8_t f_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(f_index < APP_BANK_TRACK_COUNT);

    if (controller->mute_held || controller->solo_held) {
        uint16_t track_wide = (uint16_t)controller->first_track_index + (uint16_t)f_index;
        if (track_wide > APP_TRACK_INDEX_MAX) {
            return APP_CONTROLLER_ERR_RANGE;
        }
        if (controller->mute_held) {
            controller->mute_used_chord = true;
        }
        if (controller->solo_held) {
            controller->solo_used_chord = true;
        }
        uint8_t flag_bit = controller->mute_held ? APP_TRACK_FLAG_MUTE : APP_TRACK_FLAG_SOLO;
        uint8_t param_id = controller->mute_held ? APP_TRACK_PARAM_MUTE : APP_TRACK_PARAM_SOLO;
        return app_controller_toggle_track_flag(
            controller, f_index, (uint8_t)track_wide, flag_bit, param_id, transport);
    }

    if (controller->active_page == APP_PAGE_SETUP) {
        if (f_index < APP_SETUP_TAB_COUNT) {
            (void)app_setup_nav_select_tab(&controller->setup_nav, f_index);
        }
        return APP_CONTROLLER_OK;
    }

    if (controller->active_page == APP_PAGE_QLINKS) {
        if (f_index < APP_QLINK_PAGE_COUNT) {
            controller->qlink_page_index = f_index;
        }
        return APP_CONTROLLER_OK;
    }

    if (controller->active_page == APP_PAGE_SOUND) {
        if (f_index < APP_SOUND_PAGE_COUNT) {
            (void)app_pages_sound_set_page(&controller->sound, (app_sound_page_kind_t)f_index);
        }
        return APP_CONTROLLER_OK;
    }

    if (controller->active_page == APP_PAGE_ARRANGE) {
        if (f_index < APP_ARRANGE_PAGE_COUNT) {
            (void)app_pages_arrange_set_page(&controller->arrange, (app_arrange_page_t)f_index);
        }
        return APP_CONTROLLER_OK;
    }

    uint16_t track_wide = (uint16_t)controller->first_track_index + (uint16_t)f_index;
    if (track_wide > APP_TRACK_INDEX_MAX) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    uint8_t track_index = (uint8_t)track_wide;

    if (controller->active_page == APP_PAGE_CLIPS) {
        uint8_t payload[APP_CMD_CLIP_BYTES_LEN];
        payload[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] = track_index;
        payload[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] = controller->clip_row_index;
        return app_controller_send_msg(
            transport, MSG_CMD_LAUNCH_CLIP, payload, APP_CMD_CLIP_BYTES_LEN);
    }

    if (controller->active_page == APP_PAGE_MIXER && controller->shift_held) {
        return app_controller_toggle_track_flag(
            controller, f_index, track_index, APP_TRACK_FLAG_MUTE, APP_TRACK_PARAM_MUTE, transport);
    }

    return app_controller_select_track(controller, track_index, transport);
}

static uint8_t app_controller_clamp_u8(int32_t value, uint8_t value_max)
{
    s61_assert(value_max <= APP_PARAM_VALUE_MAX);

    if (value < 0) {
        return 0u;
    }
    if (value > (int32_t)value_max) {
        return value_max;
    }
    return (uint8_t)value;
}

static app_controller_status_t app_controller_apply_qlink_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(knob_index < APP_BANK_TRACK_COUNT);

    uint8_t qlink_index =
        (uint8_t)((controller->qlink_page_index * APP_BANK_TRACK_COUNT) + knob_index);
    s61_assert(qlink_index < APP_QLINK_COUNT_MAX);

    int32_t step = controller->shift_held
        ? (int32_t)APP_KNOB_STEP_FINE
        : (int32_t)APP_KNOB_STEP_COARSE;
    controller->qlinks[qlink_index].value_u8 = app_controller_clamp_u8(
        (int32_t)controller->qlinks[qlink_index].value_u8 + ((int32_t)delta * step),
        APP_PARAM_VALUE_MAX);
    controller->qlinks[qlink_index].is_used = true;

    uint8_t payload[APP_CMD_QLINK_BYTES_LEN];
    payload[LAYOUT_CMD_ROTATE_QLINK_QLINK_INDEX_OFFSET] = qlink_index;
    payload[LAYOUT_CMD_ROTATE_QLINK_DELTA_OFFSET] = (uint8_t)delta;
    payload[LAYOUT_CMD_ROTATE_QLINK_FINE_OFFSET] = controller->shift_held ? 1u : 0u;
    return app_controller_send_msg(
        transport,
        MSG_CMD_ROTATE_QLINK,
        payload,
        APP_CMD_QLINK_BYTES_LEN);
}

static app_controller_status_t app_controller_apply_track_knob(
    app_controller_t *controller,
    uint8_t track_index,
    uint8_t bank_offset,
    app_mixer_row_t row,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(bank_offset < APP_BANK_TRACK_COUNT);
    s61_assert(row < APP_MIXER_ROW_COUNT);

    app_track_slot_t *slot = &controller->track_bank[bank_offset];
    int32_t step = controller->shift_held
        ? (int32_t)APP_KNOB_STEP_FINE
        : (int32_t)APP_KNOB_STEP_COARSE;
    uint8_t param_id = APP_TRACK_PARAM_VOLUME;
    uint8_t next_val = 0u;

    if (row == APP_MIXER_ROW_VOLUME) {
        param_id = APP_TRACK_PARAM_VOLUME;
        next_val = app_controller_clamp_u8(
            (int32_t)slot->volume_u8 + ((int32_t)delta * step),
            APP_PARAM_VALUE_MAX);
        slot->volume_u8 = next_val;
    } else if (row == APP_MIXER_ROW_PAN) {
        param_id = APP_TRACK_PARAM_PAN;
        next_val = app_controller_clamp_u8(
            (int32_t)slot->pan_u8 + ((int32_t)delta * step),
            APP_PARAM_VALUE_MAX);
        slot->pan_u8 = next_val;
    } else if (row == APP_MIXER_ROW_MONITOR) {
        param_id = APP_TRACK_PARAM_MONITOR;
        next_val = app_controller_clamp_u8(
            (int32_t)slot->monitor_u8 + (int32_t)delta,
            APP_MONITOR_MODE_MAX);
        slot->monitor_u8 = next_val;
    } else {
        uint8_t send_index = (uint8_t)(row - APP_MIXER_ROW_SEND_1);
        s61_assert(send_index < APP_SEND_COUNT_MAX);
        param_id = (uint8_t)(APP_TRACK_PARAM_SEND_1 + send_index);
        next_val = app_controller_clamp_u8(
            (int32_t)slot->send_u8[send_index] + ((int32_t)delta * step),
            APP_PARAM_VALUE_MAX);
        slot->send_u8[send_index] = next_val;
    }

    slot->is_used = true;
    uint8_t payload[APP_CMD_PARAM_BYTES_LEN];
    payload[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET] = track_index;
    payload[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] = param_id;
    payload[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] = next_val;
    return app_controller_send_msg(
        transport,
        MSG_CMD_TRACK_PARAM,
        payload,
        APP_CMD_PARAM_BYTES_LEN);
}

static app_controller_status_t app_controller_encoder_setup(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page == APP_PAGE_SETUP);

    const app_setup_tab_t *tab = app_setup_tab_get(controller->setup_nav.tab_index);
    uint8_t row = controller->setup_nav.row_index_by_tab[controller->setup_nav.tab_index];
    s61_assert(row < tab->row_count);
    uint8_t option_index = tab->option_indices[row];

    if (delta != 0) {
        if (controller->setup_nav.is_picking && option_index != APP_OPTION_INDEX_NONE) {
            const app_option_spec_t *spec = app_options_spec(option_index);
            int32_t next_pick = (int32_t)controller->setup_nav.pick_choice_index + (int32_t)delta;
            if (next_pick < (int32_t)spec->value_min) {
                next_pick = (int32_t)spec->value_min;
            } else if (next_pick > (int32_t)spec->value_max) {
                next_pick = (int32_t)spec->value_max;
            }
            controller->setup_nav.pick_choice_index = (uint8_t)next_pick;
        } else {
            app_setup_nav_step_row(&controller->setup_nav, delta);
        }
    }

    if (!pushed || option_index == APP_OPTION_INDEX_NONE) {
        return APP_CONTROLLER_OK;
    }

    if (!controller->setup_nav.is_picking) {
        controller->setup_nav.is_picking = true;
        controller->setup_nav.pick_choice_index = app_options_get(
            &controller->options,
            option_index);
        return APP_CONTROLLER_OK;
    }

    uint8_t chosen = controller->setup_nav.pick_choice_index;
    app_options_status_t set_status = app_options_set(&controller->options, option_index, chosen);
    controller->setup_nav.is_picking = false;
    if (set_status != APP_OPTIONS_OK) {
        return APP_CONTROLLER_ERR_RANGE;
    }

    if (transport == NULL) {
        return APP_CONTROLLER_OK;
    }

    uint8_t payload[APP_OPTIONS_SET_BYTES_LEN];
    uint16_t payload_len = 0u;
    app_options_status_t enc_status = app_options_encode_set(
        option_index,
        chosen,
        payload,
        sizeof(payload),
        &payload_len);
    s61_assert(enc_status == APP_OPTIONS_OK);
    s61_assert(payload_len == APP_OPTIONS_SET_BYTES_LEN);
    return app_controller_send_msg(transport, MSG_SETUP_OPTION_SET, payload, payload_len);
}

static void app_controller_render_header(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    sink(sink_ctx, S_PLAYING, controller->transport_playing ? "1" : "0");
    sink(sink_ctx, S_LOOP, controller->transport_loop ? "1" : "0");
    sink(sink_ctx, S_ENCODER, controller->encoder_mpc_mode ? "" : "1");

    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "%u.%u",
        (unsigned)(controller->tempo_bpm_x10 / 10u),
        (unsigned)(controller->tempo_bpm_x10 % 10u));
    sink(sink_ctx, S_TEMPO, text_buf);

    char status_buf[5] = {'-', '-', '-', '-', '\0'};
    if (controller->transport_overdub) {
        status_buf[0] = 'O';
    } else if (controller->transport_recording) {
        status_buf[0] = 'R';
    }
    if (controller->automation_write) {
        status_buf[1] = 'w';
    }
    if (controller->timing_correct_off) {
        status_buf[2] = 't';
    }
    sink(sink_ctx, S_STATUS, status_buf);
    sink(sink_ctx, S_MESSAGE, (controller->message_ticks > 0u) ? controller->message_text : "");

    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "%lu %u %u",
        (unsigned long)controller->bar_number,
        (unsigned)controller->beat_number,
        (unsigned)controller->tick_number);
    sink(sink_ctx, S_POSITION, text_buf);
}

static void app_controller_render_meters(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    for (uint8_t ch = 0u; ch < APP_METER_CHANNEL_COUNT; ch++) {
        uint16_t slot_id = (uint16_t)(S_LEVEL + ch);
        if (controller->meter_used[ch]) {
            (void)snprintf(
                text_buf,
                sizeof(text_buf),
                "%u %u",
                (unsigned)controller->meter_left[ch],
                (unsigned)controller->meter_right[ch]);
            sink(sink_ctx, slot_id, text_buf);
        } else {
            sink(sink_ctx, slot_id, "");
        }
    }
}

static void app_controller_render_track_bank(
    const app_controller_t *controller,
    bool include_faders,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "%u",
        (unsigned)(controller->first_track_index + 1u));
    sink(sink_ctx, S_FIRST_TRACK, text_buf);

    for (uint8_t index = 0u; index < APP_BANK_TRACK_COUNT; index++) {
        const app_track_slot_t *slot = &controller->track_bank[index];
        uint8_t track_index = (uint8_t)(controller->first_track_index + index);
        sink(sink_ctx, (uint16_t)(S_TRACK_NAME + index), slot->is_used ? slot->name : "");
        if (slot->has_color) {
            (void)snprintf(
                text_buf,
                sizeof(text_buf),
                "%02x%02x%02x",
                (unsigned)slot->color_rgb[0],
                (unsigned)slot->color_rgb[1],
                (unsigned)slot->color_rgb[2]);
            sink(sink_ctx, (uint16_t)(S_TRACK_COLOR + index), text_buf);
        } else {
            sink(sink_ctx, (uint16_t)(S_TRACK_COLOR + index), "");
        }

        char flags_buf[8];
        uint8_t flag_len = 0u;
        if (track_index == controller->current_track_index) {
            flags_buf[flag_len++] = 'c';
        }
        if ((slot->flags & APP_TRACK_FLAG_MUTE) != 0u) {
            flags_buf[flag_len++] = 'm';
        }
        if ((slot->flags & APP_TRACK_FLAG_SOLO) != 0u) {
            flags_buf[flag_len++] = 's';
        }
        if ((slot->flags & APP_TRACK_FLAG_ARMED) != 0u) {
            flags_buf[flag_len++] = 'a';
        }
        flags_buf[flag_len] = '\0';
        sink(sink_ctx, (uint16_t)(S_TRACK_FLAGS + index), flags_buf);

        if (include_faders) {
            uint16_t level_1000 = (uint16_t)(((uint32_t)slot->volume_u8 * 1000u) / 127u);
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)level_1000);
            sink(sink_ctx, (uint16_t)(S_TRACK_LEVEL + index), slot->is_used ? text_buf : "");

            int32_t pan_50 = (((int32_t)slot->pan_u8 - 64) * 50) / 64;
            (void)snprintf(text_buf, sizeof(text_buf), "%d", (int)pan_50);
            sink(sink_ctx, (uint16_t)(S_TRACK_PAN + index), slot->is_used ? text_buf : "");
        }
    }
    if (include_faders) {
        app_controller_render_meters(controller, sink, sink_ctx);
    }
}

static void app_controller_render_track_page(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(
        text_buf,
        sizeof(text_buf),
        "%u",
        (unsigned)(controller->current_track_index + 1u));
    sink(sink_ctx, S_NUMBER, text_buf);
    uint8_t offset = (uint8_t)(controller->current_track_index % APP_BANK_TRACK_COUNT);
    sink(sink_ctx, S_NAME, controller->track_bank[offset].name);
    if (controller->current_track_has_color) {
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%02x%02x%02x",
            (unsigned)controller->current_track_color_rgb[0],
            (unsigned)controller->current_track_color_rgb[1],
            (unsigned)controller->current_track_color_rgb[2]);
        sink(sink_ctx, S_COLOR, text_buf);
    } else {
        sink(sink_ctx, S_COLOR, "");
    }
    sink(sink_ctx, S_TYPE, controller->current_track_type);
    sink(sink_ctx, S_PRESET, controller->current_track_preset);
    app_controller_render_track_bank(controller, true, sink, sink_ctx);
}

static void app_controller_render_clips(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)controller->clip_row_index);
    sink(sink_ctx, S_ROW, text_buf);
    app_controller_render_track_bank(controller, false, sink, sink_ctx);

    for (uint8_t row = 0u; row < APP_CLIP_ROW_COUNT; row++) {
        for (uint8_t col = 0u; col < APP_BANK_TRACK_COUNT; col++) {
            const app_clip_slot_t *clip = &controller->clips[row][col];
            uint16_t slot = (uint16_t)(S_CLIP + (row * APP_BANK_TRACK_COUNT) + col);
            if (clip->is_used) {
                (void)snprintf(
                    text_buf,
                    sizeof(text_buf),
                    "%c%02x%02x%02x%s",
                    (char)clip->state_char,
                    (unsigned)clip->color_rgb[0],
                    (unsigned)clip->color_rgb[1],
                    (unsigned)clip->color_rgb[2],
                    clip->name);
                sink(sink_ctx, slot, text_buf);
            } else {
                sink(sink_ctx, slot, "");
            }
        }
    }
}

static void app_controller_render_qlinks(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)(controller->qlink_page_index + 1u));
    sink(sink_ctx, S_KNOB_PAGE, text_buf);

    uint8_t active_base = (uint8_t)(controller->qlink_page_index * APP_BANK_TRACK_COUNT);
    uint8_t other_base = (controller->qlink_page_index == 0u) ? APP_BANK_TRACK_COUNT : 0u;

    for (uint8_t index = 0u; index < APP_BANK_TRACK_COUNT; index++) {
        const app_qlink_slot_t *active = &controller->qlinks[active_base + index];
        sink(sink_ctx, (uint16_t)(S_KNOB_NAME + index), active->is_used ? active->name : "");
        if (active->is_used) {
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)active->value_u8);
            sink(sink_ctx, (uint16_t)(S_KNOB_VALUE + index), text_buf);
            uint16_t bar_1000 = (uint16_t)(((uint32_t)active->value_u8 * 1000u) / 127u);
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)bar_1000);
            sink(sink_ctx, (uint16_t)(S_KNOB_BAR + index), text_buf);
        } else {
            sink(sink_ctx, (uint16_t)(S_KNOB_VALUE + index), "");
            sink(sink_ctx, (uint16_t)(S_KNOB_BAR + index), "");
        }

        const app_qlink_slot_t *other = &controller->qlinks[other_base + index];
        sink(sink_ctx, (uint16_t)(S_OTHER_NAME + index), other->is_used ? other->name : "");
        if (other->is_used) {
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)other->value_u8);
            sink(sink_ctx, (uint16_t)(S_OTHER_VALUE + index), text_buf);
        } else {
            sink(sink_ctx, (uint16_t)(S_OTHER_VALUE + index), "");
        }
    }
}

static void app_controller_render_setup(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_setup_tab_t *tab = app_setup_tab_get(controller->setup_nav.tab_index);
    uint8_t selected_row = controller->setup_nav.row_index_by_tab[controller->setup_nav.tab_index];

    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)controller->setup_nav.tab_index);
    sink(sink_ctx, S_TAB, text_buf);
    sink(sink_ctx, S_TITLE, tab->title);
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)selected_row);
    sink(sink_ctx, S_OPTION_ROW, text_buf);

    for (uint8_t row = 0u; row < APP_SETUP_TAB_OPTIONS_MAX; row++) {
        uint8_t option_index = tab->option_indices[row];
        if (row < tab->row_count && option_index != APP_OPTION_INDEX_NONE) {
            const app_option_spec_t *spec = app_options_spec(option_index);
            uint8_t val = app_options_get(&controller->options, option_index);
            sink(sink_ctx, (uint16_t)(S_OPTION + row), spec->name);
            (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)val);
            sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + row), text_buf);
        } else {
            sink(sink_ctx, (uint16_t)(S_OPTION + row), "");
            sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + row), "");
        }
    }

    if (controller->setup_nav.is_picking) {
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%u",
            (unsigned)controller->setup_nav.pick_choice_index);
        sink(sink_ctx, S_CHOICE_PICK, text_buf);
    } else {
        sink(sink_ctx, S_CHOICE_PICK, "");
    }
}
