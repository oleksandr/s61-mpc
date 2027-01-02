#include "app/app_controller.h"

#include <math.h>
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
S61_STATIC_ASSERT(
    APP_TRACK_KNOB_COUNT == APP_BANK_TRACK_COUNT,
    "Track page must have one knob per physical knob");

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
static void app_controller_set_button_light(
    app_controller_t *controller,
    uint8_t light_index,
    uint8_t color_value);
static void app_controller_set_note_color(
    app_controller_t *controller,
    uint8_t midi_note,
    uint8_t color_value);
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
static app_controller_status_t app_controller_send_window_action(
    transport_t *transport,
    uint8_t action);
static app_controller_status_t app_controller_send_button(
    transport_t *transport,
    uint8_t mpc_btn,
    bool pressed);
static app_controller_status_t app_controller_on_browser_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport);
static void app_controller_on_instance_button(app_controller_t *controller);
static app_controller_status_t app_controller_on_clear_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_quantize_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_preset_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport);
static app_controller_status_t app_controller_on_plugin_button(
    app_controller_t *controller,
    transport_t *transport);
static app_controller_status_t app_controller_on_page_button(
    app_controller_t *controller,
    uint8_t button_id,
    transport_t *transport);
static void app_controller_step_knob_page(app_controller_t *controller, int8_t direction);
static app_controller_status_t app_controller_on_page_lr(
    app_controller_t *controller,
    int8_t direction,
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
static app_controller_status_t app_controller_encoder_local(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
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
static app_controller_status_t app_controller_handle_state_engine_mode(
    app_controller_t *controller,
    const transport_message_t *message);
static app_controller_status_t app_controller_handle_state_time_signature(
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
static int32_t app_controller_knob_step(const app_controller_t *controller, bool fine);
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
static app_controller_status_t app_controller_apply_track_preset_knob(
    app_controller_t *controller,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_on_sound_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_send_fx_knob_turn(
    app_pages_sound_t *sound,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_on_arrange_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_on_arrange_page_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_on_sequences_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);
static app_controller_status_t app_controller_on_song_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta);
static app_controller_status_t app_controller_on_notes_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta);
static app_controller_status_t app_controller_on_steps_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta);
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
static void app_controller_render_track_ways(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_sink_track_knob(
    app_slot_sink_fn sink,
    void *sink_ctx,
    uint16_t index,
    const char *name,
    const char *value,
    uint16_t bar_1000);
static void app_controller_render_track_sends(
    const app_track_slot_t *slot,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_track_knobs(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_track_effects_knobs(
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
static bool app_controller_render_popup(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_meters_slot(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static uint8_t app_controller_encoder_direction_mask(const app_controller_t *controller);
static void app_controller_render_encoder_job(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_legend(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static uint32_t app_controller_idle_timeout_ticks_for_option(uint8_t idle_option);
static void app_controller_apply_first_page(app_controller_t *controller);
static app_controller_status_t app_controller_cycle_track_monitor(
    app_controller_t *controller,
    uint8_t bank_offset,
    uint8_t track_index,
    transport_t *transport);
static app_controller_status_t app_controller_on_mixer_shift_f_button(
    app_controller_t *controller,
    uint8_t f_index,
    uint8_t track_index,
    transport_t *transport);
static void app_controller_format_volume_db(uint8_t volume_u8, char *out, size_t out_len);
static void app_controller_format_send_db(uint8_t send_u8, char *out, size_t out_len);
static void app_controller_render_mixer_extra(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_target(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_launch_clip_row(
    app_controller_t *controller,
    uint8_t clip_row,
    transport_t *transport);
static uint8_t app_controller_clip_tools_window_start(uint8_t item_index);
static bool app_controller_clip_tools_item_is_destructive(uint8_t item_index);
static void app_controller_render_clip_tools_list(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_clip_tools_confirm(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static void app_controller_render_clip_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_encoder_clip_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed);
static void app_controller_render_sequence_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_encoder_sequence_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
static void app_controller_render_arrange_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_encoder_arrange_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
static void app_controller_render_project_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_encoder_project_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
static void app_controller_render_song_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);
static app_controller_status_t app_controller_encoder_song_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);
static app_controller_status_t app_controller_on_f_button_mute_solo_chord(
    app_controller_t *controller,
    uint8_t f_index,
    transport_t *transport);
static void app_controller_render_active_page(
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
    controller->key_lights_enabled = true;
    controller->ticks_per_beat = APP_TICKS_PER_BEAT;
    controller->beats_per_bar = APP_BEATS_PER_BAR;

    for (uint8_t index = 0u; index < APP_BANK_TRACK_COUNT; index++) {
        controller->track_bank[index].volume_u8 = 100u;
        controller->track_bank[index].pan_u8 = 64u;
    }

    app_options_init(&controller->options);
    controller->idle_timeout_ticks = app_controller_idle_timeout_ticks_for_option(
        app_options_get(&controller->options, APP_OPTION_IDLE));
    app_setup_nav_init(&controller->setup_nav);
    app_pages_sound_init(&controller->sound);
    app_pages_arrange_init(&controller->arrange);
    app_lights_init(&controller->lights, key_count, base_midi_note);
    app_controller_refresh_lights(controller);

    app_controller_assert_invariants(controller);
}

/* docs/controls.md, "Options": "Idle screen after" (APP_OPTION_IDLE). Index 3 ("Never")
 * disables the timeout, matching app_controller_tick_idle's idle_timeout_ticks == 0 check. */
static uint32_t app_controller_idle_timeout_ticks_for_option(uint8_t idle_option)
{
    static const uint32_t TICKS_BY_OPTION[4] = {
        APP_IDLE_TIMEOUT_TICKS_1_MIN,
        APP_IDLE_TIMEOUT_TICKS_3_MIN,
        APP_IDLE_TIMEOUT_TICKS_10_MIN,
        0u
    };
    s61_assert(idle_option < 4u);
    return TICKS_BY_OPTION[idle_option];
}

/* docs/controls.md, "Options": "First page" (APP_OPTION_FIRST_PAGE) picks the page the
 * controller opens on at startup/reconnect; applied once the handshake lands (options.txt is
 * loaded by then, see s61helper.c's s61_resolve_sidecar_paths). */
static void app_controller_apply_first_page(app_controller_t *controller)
{
    s61_assert(controller != NULL);

    uint8_t first_page = app_options_get(&controller->options, APP_OPTION_FIRST_PAGE);
    switch (first_page) {
    case 1u:
        controller->active_page = APP_PAGE_TRACK;
        controller->knob_show_effects = true;
        break;
    case 2u:
        controller->active_page = APP_PAGE_QLINKS;
        controller->qlink_page_index = 0u;
        break;
    case 3u:
        controller->active_page = APP_PAGE_QLINKS;
        controller->qlink_page_index = 1u;
        break;
    default:
        controller->active_page = APP_PAGE_TRACK;
        controller->knob_show_effects = false;
        break;
    }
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
    case MSG_STATE_ENGINE_MODE:
        status = app_controller_handle_state_engine_mode(controller, message);
        break;
    case MSG_STATE_TIME_SIGNATURE:
        status = app_controller_handle_state_time_signature(controller, message);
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
        } else if (button_id == APP_BTN_UNDO) {
            /* docs/controls.md, "Buttons": hold Undo and turn the encoder to scrub the Undo
             * History; is_mpc_mode_active() routes the turn to the MPC's data wheel below. */
            controller->undo_held = pressed;
        }
        status = app_controller_on_transport_button(controller, button_id, pressed, transport);
    } else if (button_id >= APP_BTN_QUANTIZE && button_id <= APP_BTN_MIDI) {
        if (button_id == APP_BTN_QUANTIZE) {
            controller->quantize_held = pressed;
        } else if (button_id == APP_BTN_TEMPO) {
            controller->tempo_held = pressed;
        }
        status = app_controller_on_global_button(controller, button_id, pressed, transport);
    } else if (pressed) {
        if (button_id >= APP_BTN_PAGE_TRACK && button_id <= APP_BTN_PAGE_SETUP) {
            status = app_controller_on_page_button(controller, button_id, transport);
        } else if (button_id == APP_BTN_QLINK_PAGE) {
            controller->qlink_page_index = (controller->qlink_page_index == 0u) ? 1u : 0u;
        } else if (button_id == APP_BTN_ENCODER_MODE) {
            controller->encoder_mpc_mode = !controller->encoder_mpc_mode;
        } else if (button_id == APP_BTN_BANK_PREV) {
            status = app_controller_on_page_lr(controller, -1, transport);
        } else if (button_id == APP_BTN_BANK_NEXT) {
            status = app_controller_on_page_lr(controller, 1, transport);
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

    if (controller->active_page == APP_PAGE_MIXER || controller->active_page == APP_PAGE_CLIPS) {
        /* docs/controls.md, "Knobs": "On the clip page the knobs work as on the Mixer page." */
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

    if (controller->active_page == APP_PAGE_SOUND) {
        return app_controller_on_sound_knob(controller, knob_index, delta, transport);
    }

    if (controller->active_page == APP_PAGE_ARRANGE) {
        return app_controller_on_arrange_knob(controller, knob_index, delta, transport);
    }

    if (controller->active_page == APP_PAGE_TRACK) {
        if (controller->knob_show_effects) {
            /* docs/controls.md, "Knobs", "Effects" row: mirrors the Effects page's own
             * MSG_CMD_EFFECTS_RPC flow (see app_controller_send_fx_knob_turn). Bypass knobs
             * are wired; preset knobs stay read-only (see that function's comment). */
            return app_controller_send_fx_knob_turn(&controller->sound, knob_index, delta, transport);
        }
        if (knob_index == APP_TRACK_KNOB_PRESET) {
            return app_controller_apply_track_preset_knob(controller, delta, transport);
        }
        uint8_t bank_offset = (uint8_t)(controller->current_track_index % APP_BANK_TRACK_COUNT);
        return app_controller_apply_track_knob(
            controller,
            controller->current_track_index,
            bank_offset,
            (app_mixer_row_t)(knob_index - 1u),
            delta,
            transport);
    }

    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Q-Link mode": plugin, effect, drum, and keygroup settings ride the MPC's
 * Q-Links in Screen mode, the same channel the Q-Links page itself uses, so its knobs reuse
 * app_controller_apply_qlink_knob verbatim. The Effects page's own knobs go through
 * app_controller_send_fx_knob_turn instead. The Sound page's other sub-pages (Effects list,
 * Browser list, mod matrix, letters) have no knob behavior documented in docs/controls.md. */
static app_controller_status_t app_controller_on_sound_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->sound.active_page == APP_SOUND_PAGE_SETTINGS) {
        return app_controller_apply_qlink_knob(controller, knob_index, delta, transport);
    }
    if (controller->sound.active_page == APP_SOUND_PAGE_EFFECTS) {
        return app_controller_send_fx_knob_turn(&controller->sound, knob_index, delta, transport);
    }
    return APP_CONTROLLER_OK;
}

/* Builds and sends one MSG_CMD_EFFECTS_RPC (op, arg_a, arg_b); shared by every call site below
 * so the wire payload is assembled in exactly one place. */
static app_controller_status_t app_controller_send_effects_rpc(
    transport_t *transport,
    uint8_t op,
    uint8_t arg_a,
    uint8_t arg_b)
{
    uint8_t payload[LAYOUT_CMD_EFFECTS_RPC_BYTES_MAX];
    payload[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] = op;
    payload[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] = arg_a;
    payload[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] = arg_b;
    return app_controller_send_msg(
        transport, MSG_CMD_EFFECTS_RPC, payload, LAYOUT_CMD_EFFECTS_RPC_BYTES_MAX);
}

/* Sends FX_BYPASS over MSG_CMD_EFFECTS_RPC for a bypass-knob turn; a no-op for everything
 * else (out-of-range knob, zero delta, or a preset knob — see app_pages_sound_fx_knob_turn's
 * comment for why preset knobs are not wired). Shared by the Effects page's own knobs
 * (app_controller_on_sound_knob) and the Track page's mirrored Effects knob row. */
static app_controller_status_t app_controller_send_fx_knob_turn(
    app_pages_sound_t *sound,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(sound != NULL);

    uint8_t op = 0u;
    uint8_t arg_a = 0u;
    uint8_t arg_b = 0u;
    if (!app_pages_sound_fx_knob_turn(sound, knob_index, delta, &op, &arg_a, &arg_b)) {
        return APP_CONTROLLER_OK;
    }
    return app_controller_send_effects_rpc(transport, op, arg_a, arg_b);
}

/* docs/controls.md, "Arrange": knob 1 (Position) is local; knobs 2, 3, 4, and 7 (loop start,
 * loop end, move the loop, song length) "use the MPC's Q-Links". Knobs 5, 6, and 8 (punch in,
 * punch out, tempo) have no existing apply-by-delta function to call; left unhandled. */
static app_controller_status_t app_controller_on_arrange_page_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (knob_index == 0u) {
        app_pages_arrange_move_playhead(&controller->arrange, (int16_t)delta);
        return APP_CONTROLLER_OK;
    }
    if (knob_index == 1u || knob_index == 2u || knob_index == 3u || knob_index == 6u) {
        return app_controller_apply_qlink_knob(controller, knob_index, delta, transport);
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Sequences": "Knobs 1-3 and 6 use the MPC's Q-Links" (bars, loop start,
 * loop end, metronome). Knobs 4, 5, 7, and 8 (tempo, next starts, timing correct, swing) have
 * no existing apply-by-delta function to call; left unhandled. */
static app_controller_status_t app_controller_on_sequences_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (knob_index == 0u || knob_index == 1u || knob_index == 2u || knob_index == 5u) {
        return app_controller_apply_qlink_knob(controller, knob_index, delta, transport);
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Song": knob 1 is "Go from step to step", the same move already wired from
 * Shift+Page. Knob 3 is "How often the step plays"; it reads the step's current repeat count
 * and writes the count the turn moves it to. Knobs 2, 4, 7, and 8 (pick the sequence, move the
 * step, tempo, song select) have no existing apply-by-delta function to call; left unhandled. */
static app_controller_status_t app_controller_on_song_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta)
{
    s61_assert(controller != NULL);

    if (knob_index == 0u) {
        (void)app_pages_arrange_move_song_step(&controller->arrange, delta);
        return APP_CONTROLLER_OK;
    }
    if (knob_index == 2u) {
        uint8_t step_index = controller->arrange.selected_song_step_index;
        if (step_index >= controller->arrange.song_step_count) {
            return APP_CONTROLLER_OK;
        }
        uint8_t current = controller->arrange.song_steps[step_index].repeat_count;
        uint8_t next_repeats = app_controller_clamp_u8(
            (int32_t)current + (int32_t)delta, APP_SONG_REPEAT_MAX);
        if (next_repeats < APP_SONG_REPEAT_MIN) {
            next_repeats = APP_SONG_REPEAT_MIN;
        }
        (void)app_pages_arrange_set_song_step_repeats(
            &controller->arrange, step_index, next_repeats);
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Notes and automation": knobs 1 and 4 are pitch and velocity; knob 6 is
 * the arrangement playhead. Knobs 2, 3, 5, and 8 (place, length, step, bars shown) have no
 * existing apply-by-delta function to call; left unhandled. */
static app_controller_status_t app_controller_on_notes_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta)
{
    s61_assert(controller != NULL);

    if (knob_index == 0u) {
        (void)app_pages_arrange_transpose_note(&controller->arrange, delta);
    } else if (knob_index == 3u) {
        (void)app_pages_arrange_adjust_note_velocity(&controller->arrange, delta);
    } else if (knob_index == 5u) {
        app_pages_arrange_move_playhead(&controller->arrange, (int16_t)delta);
    }
    return APP_CONTROLLER_OK;
}

/* Step Sequencer: one knob per step of the current 8-step page (docs/controls.md, "Knobs":
 * "In the Step Sequencer they set the velocities of eight steps."). */
static app_controller_status_t app_controller_on_steps_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta)
{
    s61_assert(controller != NULL);
    s61_assert(knob_index < APP_BANK_TRACK_COUNT);

    uint8_t step_index = (uint8_t)(
        (controller->arrange.steps.step_page * APP_STEPS_PAGE_SIZE) + knob_index);
    if (step_index >= APP_STEPS_COUNT) {
        return APP_CONTROLLER_OK;
    }

    int32_t step = app_controller_knob_step(controller, controller->shift_held);
    uint8_t current = controller->arrange.steps.step_vel[step_index];
    uint8_t next_vel = app_controller_clamp_u8(
        (int32_t)current + ((int32_t)delta * step), APP_NOTES_VELOCITY_MAX);
    (void)app_pages_arrange_set_step_velocity(&controller->arrange, step_index, next_vel);
    return APP_CONTROLLER_OK;
}

static app_controller_status_t app_controller_on_arrange_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(controller->active_page == APP_PAGE_ARRANGE);

    switch (controller->arrange.active_page) {
    case APP_ARRANGE_PAGE_ARRANGE:
        return app_controller_on_arrange_page_knob(controller, knob_index, delta, transport);
    case APP_ARRANGE_PAGE_NOTES:
        return app_controller_on_notes_knob(controller, knob_index, delta);
    case APP_ARRANGE_PAGE_SEQUENCES:
        return app_controller_on_sequences_knob(controller, knob_index, delta, transport);
    case APP_ARRANGE_PAGE_SONG:
        return app_controller_on_song_knob(controller, knob_index, delta);
    case APP_ARRANGE_PAGE_STEPS:
        return app_controller_on_steps_knob(controller, knob_index, delta);
    default:
        return APP_CONTROLLER_OK;
    }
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

    /* docs/controls.md, "4-D encoder": Shift, an open MPC popup, or one of the MPC's own
     * unmapped pages turns the dial and dial-enter into mpc.controlSurface.dataDial instead
     * of local S61 navigation (see app_controller_is_mpc_mode_active). docs/controls.md,
     * "Clips": "Shift and a push stop all clips" is a page-specific override of that rule, so
     * it is checked first; a turn while Shift is held still forwards to the MPC as usual, and
     * the override does not apply while the Clip Tools menu is open (Shift there just keeps the
     * menu non-interactive, as usual). */
    app_controller_status_t status;
    if (pushed && controller->shift_held && controller->active_page == APP_PAGE_CLIPS &&
        controller->tools_menu_requested == APP_TOOLS_MENU_NONE) {
        status = app_controller_launch_clip_row(controller, 0u, transport);
    } else if (app_controller_is_mpc_mode_active(controller)) {
        status = APP_CONTROLLER_OK;
        if (delta != 0) {
            status = app_controller_send_nav_dial(transport, delta);
        }
        if (status == APP_CONTROLLER_OK && pushed) {
            status = app_controller_send_nav_button(transport, APP_NAV_BTN_DIAL_ENTER, true);
        }
    } else {
        status = app_controller_encoder_local(controller, delta, pushed, transport);
    }

    app_controller_refresh_lights(controller);
    app_controller_assert_invariants(controller);
    return status;
}

/* Whichever of the three built tools menus is open (if any) owns the encoder instead of the
 * current page; split out of app_controller_encoder_local to keep that function under the
 * 70-line limit. Returns true (with *status already set) if one of them handled it. */
static bool app_controller_encoder_tools_menu(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport,
    app_controller_status_t *status)
{
    if (controller->tools_menu_requested == APP_TOOLS_MENU_CLIP) {
        *status = app_controller_encoder_clip_tools(controller, delta, pushed);
        return true;
    }
    if (controller->tools_menu_requested == APP_TOOLS_MENU_SEQUENCE) {
        *status = app_controller_encoder_sequence_tools(controller, delta, pushed, transport);
        return true;
    }
    if (controller->tools_menu_requested == APP_TOOLS_MENU_ARRANGE) {
        *status = app_controller_encoder_arrange_tools(controller, delta, pushed, transport);
        return true;
    }
    if (controller->tools_menu_requested == APP_TOOLS_MENU_PROJECT) {
        *status = app_controller_encoder_project_tools(controller, delta, pushed, transport);
        return true;
    }
    if (controller->tools_menu_requested == APP_TOOLS_MENU_SONG) {
        *status = app_controller_encoder_song_tools(controller, delta, pushed, transport);
        return true;
    }
    return false;
}

static app_controller_status_t app_controller_encoder_local(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    app_controller_status_t tools_status = APP_CONTROLLER_OK;
    if (app_controller_encoder_tools_menu(controller, delta, pushed, transport, &tools_status)) {
        return tools_status;
    }

    app_controller_status_t status = APP_CONTROLLER_OK;

    if (controller->active_page == APP_PAGE_SETUP) {
        status = app_controller_encoder_setup(controller, delta, pushed, transport);
    } else if (controller->active_page == APP_PAGE_TRACK) {
        /* Turning the encoder must reselect the track on the MPC too, not just locally. */
        if (delta != 0) {
            uint8_t next_track = app_controller_clamp_u8(
                (int32_t)controller->current_track_index + (int32_t)delta,
                APP_TRACK_INDEX_MAX);
            status = app_controller_select_track(controller, next_track, transport);
        }
        if (pushed) {
            controller->encoder_mpc_mode = !controller->encoder_mpc_mode;
        }
    } else if (controller->active_page == APP_PAGE_MIXER) {
        /* docs/controls.md, "4-D encoder": Mixer row: Turn selects a track (like the track
         * F-buttons); Push resets the knob row to Volume. Tilt up/down picks the knob row
         * instead (app_daemon.c's app_daemon_handle_mixer_row_edge), and tilt left/right shifts
         * the bank (app_controller_shift_track_bank): both already match the docs table. */
        if (delta != 0) {
            uint8_t next_track = app_controller_clamp_u8(
                (int32_t)controller->current_track_index + (int32_t)delta,
                APP_TRACK_INDEX_MAX);
            status = app_controller_select_track(controller, next_track, transport);
        }
        if (pushed) {
            controller->mixer_row = APP_MIXER_ROW_VOLUME;
        }
    } else if (controller->active_page == APP_PAGE_CLIPS) {
        if (delta != 0) {
            controller->clip_row_index = app_controller_clamp_u8(
                (int32_t)controller->clip_row_index + (int32_t)delta,
                (uint8_t)(APP_CLIP_ROW_COUNT - 1u));
        }
        if (pushed) {
            /* docs/controls.md, "Clips": plain push launches the whole outlined row (every
             * track of the project, once MSG_STATE_TRACK_META has reported total_track_count;
             * see app_controller_launch_clip_row). Shift+push ("stop all clips") is handled
             * earlier in app_controller_on_encoder, before Shift's usual "work the MPC instead"
             * rule takes over (controller->shift_held is always false here). */
            s61_assert(!controller->shift_held);
            status = app_controller_launch_clip_row(controller, controller->clip_row_index, transport);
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

    /* docs/controls.md, "Touch strip": Shift always scrubs the playhead. Otherwise, the
     * current track's type picks Setup > Touch strip's option (Roll, Fader, or Off). */
    uint8_t mode = LAYOUT_STRIP_MODE_OFF;
    if (touched) {
        if (controller->shift_held) {
            mode = LAYOUT_STRIP_MODE_SCRUB;
        } else {
            bool is_drum = strcmp(controller->current_track_type, "Drum") == 0;
            uint8_t strip_option = app_options_get(
                &controller->options,
                is_drum ? APP_OPTION_DRUM_STRIP : APP_OPTION_OTHER_STRIP);
            if (strip_option == 0u) {
                mode = LAYOUT_STRIP_MODE_ROLL;
            } else if (strip_option == 1u) {
                mode = LAYOUT_STRIP_MODE_FADER;
            }
        }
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

/* docs/controls.md, "Clips": encoder push launches a whole row, and Shift+push stops all clips
 * by returning every track to its arrangement; both send the existing single-track
 * MSG_CMD_LAUNCH_CLIP once per track rather than needing a new wire message. MSG_CMD_LAUNCH_CLIP
 * addresses any track_index directly, so once MSG_STATE_TRACK_META has reported
 * total_track_count, every track of the project is covered, not just the 8 tracks currently
 * banked in; before that is known (total_track_count == 0u, e.g. pre-handshake), this falls back
 * to the old in-bank sweep so behavior is unchanged with no project state yet. */
static app_controller_status_t app_controller_launch_clip_row(
    app_controller_t *controller,
    uint8_t clip_row,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    bool project_known = controller->total_track_count > 0u;
    uint16_t track_count = project_known
        ? (uint16_t)controller->total_track_count
        : (uint16_t)APP_BANK_TRACK_COUNT;
    uint16_t first_track = project_known ? 0u : (uint16_t)controller->first_track_index;

    app_controller_status_t status = APP_CONTROLLER_OK;
    for (uint16_t i = 0u; i < track_count; i++) {
        uint16_t track_wide = first_track + i;
        if (track_wide > APP_TRACK_INDEX_MAX) {
            break;
        }
        uint8_t payload[APP_CMD_CLIP_BYTES_LEN];
        payload[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] = (uint8_t)track_wide;
        payload[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] = clip_row;
        status = app_controller_send_msg(
            transport, MSG_CMD_LAUNCH_CLIP, payload, APP_CMD_CLIP_BYTES_LEN);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
    }
    return status;
}

/* Track/Q-Links/Mixer pages: tilt shifts the visible 8-track bank without reselecting the
 * current track (docs/controls.md, "4-D encoder"); shared with the Bank Prev/Next buttons. */
void app_controller_shift_track_bank(app_controller_t *controller, int8_t direction)
{
    s61_assert(controller != NULL);
    s61_assert(direction == -1 || direction == 1);

    if (direction < 0) {
        controller->first_track_index = (controller->first_track_index >= APP_BANK_TRACK_COUNT)
            ? (uint8_t)(controller->first_track_index - APP_BANK_TRACK_COUNT)
            : 0u;
        return;
    }
    uint8_t next_first = (uint8_t)(controller->first_track_index + APP_BANK_TRACK_COUNT);
    if (next_first <= APP_TRACK_INDEX_MAX) {
        controller->first_track_index = next_first;
    }
}

/* Mixer/Clips pages: pick what the knobs move (docs/controls.md, "Knobs": the clip page's
 * knobs work as on the Mixer page, so both pages share controller->mixer_row). */
void app_controller_step_mixer_row(app_controller_t *controller, int8_t delta)
{
    s61_assert(controller != NULL);

    controller->mixer_row = (app_mixer_row_t)app_controller_clamp_u8(
        (int32_t)controller->mixer_row + (int32_t)delta,
        (uint8_t)(APP_MIXER_ROW_COUNT - 1u));
}

/* docs/controls.md, "Knobs": Page L/R without Shift cycles which knobs are shown: Track,
 * Effects, Q-Links 1-8, Q-Links 9-16. This is the same cycle Setup's "Knobs > First page"
 * option names (app_options.h's APP_OPTION_FIRST_PAGE); see app_controller_apply_first_page
 * for that option applied as the startup/reconnect default. */
static void app_controller_step_knob_page(app_controller_t *controller, int8_t direction)
{
    s61_assert(controller != NULL);

    uint8_t ordinal;
    if (controller->active_page == APP_PAGE_QLINKS) {
        ordinal = (controller->qlink_page_index == 0u) ? 2u : 3u;
    } else {
        ordinal = controller->knob_show_effects ? 1u : 0u;
    }
    ordinal = app_controller_clamp_u8((int32_t)ordinal + (int32_t)direction, 3u);

    switch (ordinal) {
    case 0u:
        controller->active_page = APP_PAGE_TRACK;
        controller->knob_show_effects = false;
        break;
    case 1u:
        controller->active_page = APP_PAGE_TRACK;
        controller->knob_show_effects = true;
        break;
    case 2u:
        controller->active_page = APP_PAGE_QLINKS;
        controller->qlink_page_index = 0u;
        break;
    default:
        controller->active_page = APP_PAGE_QLINKS;
        controller->qlink_page_index = 1u;
        break;
    }
}

/* docs/controls.md, "Buttons": Page L/R cycles the knob page (see app_controller_step_knob_
 * page); Shift+Page L/R instead shifts the visible 8-track bank, or 8 sequences/song steps on
 * the Sequences/Song pages (docs/controls.md, "Sequences"/"Song": "Tilt up or down, Shift +
 * Page | The 8 sequences/steps before or after"). */
static app_controller_status_t app_controller_on_page_lr(
    app_controller_t *controller,
    int8_t direction,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(direction == -1 || direction == 1);
    (void)transport;

    if (!controller->shift_held) {
        if (controller->active_page == APP_PAGE_TRACK ||
            controller->active_page == APP_PAGE_QLINKS) {
            app_controller_step_knob_page(controller, direction);
        }
        return APP_CONTROLLER_OK;
    }

    int8_t bank_delta = (int8_t)(direction * (int8_t)APP_BANK_TRACK_COUNT);
    if (controller->active_page == APP_PAGE_ARRANGE &&
        controller->arrange.active_page == APP_ARRANGE_PAGE_SEQUENCES) {
        (void)app_pages_arrange_move_sequence_cursor(&controller->arrange, bank_delta);
    } else if (controller->active_page == APP_PAGE_ARRANGE &&
               controller->arrange.active_page == APP_ARRANGE_PAGE_SONG) {
        (void)app_pages_arrange_move_song_step(&controller->arrange, bank_delta);
    } else {
        app_controller_shift_track_bank(controller, direction);
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "4-D encoder": red halo / no frame, MPC's data wheel. True while Shift is
 * held, an MPC popup is open, the encoder was manually flipped to MPC mode (Track page push or
 * APP_BTN_ENCODER_MODE), or the MPC reports a mode with no app_mpc_mode_t match (Sampler,
 * Sample Edit, List Edit, Looper; see app_controller_mpc_mode_from_name) after the handshake.
 * Plugin-copy gating needs a state flag from app_pages_sound.c; left for that page's agent. */
bool app_controller_is_mpc_mode_active(const app_controller_t *controller)
{
    s61_assert(controller != NULL);

    if (controller->encoder_mpc_mode || controller->shift_held) {
        return true;
    }
    /* docs/controls.md, "Buttons": holding Undo/Quantize/Tempo and turning the encoder scrubs
     * the Undo History, adjusts swing, or nudges tempo on the MPC itself, not this page. */
    if (controller->undo_held || controller->quantize_held || controller->tempo_held) {
        return true;
    }
    bool popup_open = controller->mpc_popup_name[0] != '\0' &&
        strcmp(controller->mpc_popup_name, "No Popup") != 0;
    if (popup_open) {
        return true;
    }
    return controller->handshake_done && controller->mpc_mode == APP_MPC_MODE_UNKNOWN;
}

void app_controller_set_encoder_touch(app_controller_t *controller, bool touched)
{
    s61_assert(controller != NULL);
    controller->encoder_touched = touched;
}

app_controller_status_t app_controller_send_nav_dial(transport_t *transport, int8_t delta)
{
    uint8_t payload[LAYOUT_CMD_NAV_DIAL_BYTES_MAX];
    payload[LAYOUT_CMD_NAV_DIAL_DELTA_OFFSET] = (uint8_t)delta;
    return app_controller_send_msg(
        transport, MSG_CMD_NAV_DIAL, payload, LAYOUT_CMD_NAV_DIAL_BYTES_MAX);
}

app_controller_status_t app_controller_send_nav_button(
    transport_t *transport,
    uint8_t nav_button_id,
    bool pressed)
{
    uint8_t payload[LAYOUT_CMD_NAV_BUTTON_BYTES_MAX];
    payload[LAYOUT_CMD_NAV_BUTTON_NAV_BUTTON_ID_OFFSET] = nav_button_id;
    payload[LAYOUT_CMD_NAV_BUTTON_PRESSED_OFFSET] = pressed ? 1u : 0u;
    return app_controller_send_msg(
        transport, MSG_CMD_NAV_BUTTON, payload, LAYOUT_CMD_NAV_BUTTON_BYTES_MAX);
}

app_controller_status_t app_controller_send_swallow_keys(transport_t *transport, bool on)
{
    uint8_t payload[LAYOUT_CMD_SWALLOW_KEYS_BYTES_MAX];
    payload[LAYOUT_CMD_SWALLOW_KEYS_ON_OFFSET] = on ? 1u : 0u;
    return app_controller_send_msg(
        transport, MSG_CMD_SWALLOW_KEYS, payload, LAYOUT_CMD_SWALLOW_KEYS_BYTES_MAX);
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

void app_controller_on_mpc_popup(
    app_controller_t *controller,
    const char *popup_name)
{
    s61_assert(controller != NULL);
    s61_assert(popup_name != NULL);
    app_controller_assert_invariants(controller);

    size_t len = strlen(popup_name);
    if (len > APP_MPC_POPUP_NAME_BYTES_MAX) {
        len = APP_MPC_POPUP_NAME_BYTES_MAX;
    }
    if (len > 0u) {
        (void)memcpy(controller->mpc_popup_name, popup_name, len);
    }
    controller->mpc_popup_name[len] = '\0';

    app_controller_assert_invariants(controller);
}

void app_controller_set_time_signature(
    app_controller_t *controller,
    uint16_t ticks_per_beat,
    uint8_t beats_per_bar)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (ticks_per_beat == 0u || beats_per_bar == 0u) {
        return;
    }
    controller->ticks_per_beat = ticks_per_beat;
    controller->beats_per_bar = beats_per_bar;

    app_controller_assert_invariants(controller);
}

void app_controller_move_track_field(app_controller_t *controller, int8_t direction)
{
    s61_assert(controller != NULL);
    app_controller_assert_invariants(controller);

    if (direction == 0 || controller->active_page != APP_PAGE_TRACK) {
        return;
    }
    int32_t next = (int32_t)controller->track_field_index + ((direction > 0) ? 1 : -1);
    if (next < 0) {
        next = 0;
    } else if (next >= (int32_t)APP_TRACK_FIELD_COUNT) {
        next = (int32_t)APP_TRACK_FIELD_COUNT - 1;
    }
    controller->track_field_index = (uint8_t)next;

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

/* The per-page body of app_controller_render_slots, split out to keep that function under the
 * 70-line limit: which page's own renderer (plus the Mixer page's per-bank dB/Monitor/Send
 * extras) runs for the current active_page. */
static void app_controller_render_active_page(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    if (controller->active_page == APP_PAGE_TRACK) {
        app_controller_render_track_page(controller, sink, sink_ctx);
    } else if (controller->active_page == APP_PAGE_MIXER) {
        (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)controller->mixer_row);
        sink(sink_ctx, S_KNOB_ROW, text_buf);
        app_controller_render_track_bank(controller, true, sink, sink_ctx);
        app_controller_render_mixer_extra(controller, sink, sink_ctx);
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

/* docs/controls.md, "Clips"/"Sequences"/"Arrange": Shift+Clear's menu is a local S61 overlay,
 * not tied to active_page, so it is checked ahead of the normal page dispatch in
 * app_controller_render_slots, the same way that function's own popup check takes priority.
 * Split out to keep that function under the 70-line limit; returns true (having already sent
 * every slot for this frame) if one of the three built tools menus is open and the legend isn't
 * showing over it instead. All three menus share this same S_PAGE/meters/encoder-job shape, so
 * only their own render function differs. */
static bool app_controller_render_tools_overlay(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx,
    bool show_legend)
{
    if (show_legend) {
        return false;
    }
    void (*render_fn)(const app_controller_t *, app_slot_sink_fn, void *) = NULL;
    if (controller->tools_menu_requested == APP_TOOLS_MENU_CLIP) {
        render_fn = app_controller_render_clip_tools;
    } else if (controller->tools_menu_requested == APP_TOOLS_MENU_SEQUENCE) {
        render_fn = app_controller_render_sequence_tools;
    } else if (controller->tools_menu_requested == APP_TOOLS_MENU_ARRANGE) {
        render_fn = app_controller_render_arrange_tools;
    } else if (controller->tools_menu_requested == APP_TOOLS_MENU_PROJECT) {
        render_fn = app_controller_render_project_tools;
    } else if (controller->tools_menu_requested == APP_TOOLS_MENU_SONG) {
        render_fn = app_controller_render_song_tools;
    }
    if (render_fn == NULL) {
        return false;
    }
    sink(sink_ctx, S_PAGE, "tools");
    render_fn(controller, sink, sink_ctx);
    app_controller_render_meters_slot(controller, sink, sink_ctx);
    app_controller_render_encoder_job(controller, sink, sink_ctx);
    return true;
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
        sink(sink_ctx, S_METERS, "");
        sink(sink_ctx, S_WINDOW, "");
        return;
    }
    if (app_controller_render_popup(controller, sink, sink_ctx)) {
        return;
    }
    sink(sink_ctx, S_WINDOW, "");

    /* Held long enough, Shift always shows the legend first (docs/controls.md, "Buttons":
     * "Hold only Shift for half a second..."), even over an open Clip Tools menu: by then the
     * encoder is forwarded to the MPC anyway (app_controller_is_mpc_mode_active), so the menu
     * isn't interactive regardless. */
    bool show_legend = controller->shift_held &&
        controller->shift_hold_ticks >= APP_SHIFT_LEGEND_DELAY_TICKS &&
        controller->active_page <= APP_PAGE_CLIPS;

    if (app_controller_render_tools_overlay(controller, sink, sink_ctx, show_legend)) {
        return;
    }

    /* The sound and arrange page renderers name their own screen. */
    if ((unsigned)controller->active_page < (unsigned)APP_PAGE_BUTTON_COUNT) {
        if (show_legend) {
            sink(sink_ctx, S_PAGE, "legend");
            app_controller_render_legend(controller, sink, sink_ctx);
        } else {
            sink(sink_ctx, S_PAGE, page_names[controller->active_page]);
        }
    }

    app_controller_render_active_page(controller, sink, sink_ctx);
    app_controller_render_meters_slot(controller, sink, sink_ctx);
    app_controller_render_encoder_job(controller, sink, sink_ctx);
}

/* docs/controls.md, "4-D encoder": resting a finger on the encoder shows what turn, push, and
 * tilt do. Sound/Arrange pages own their own job text (out of scope here); MPC-mode pages show
 * the generic data-wheel labels, since the encoder is forwarded, not interpreted locally. */
/* Shift Legend's fixed entries (docs/controls.md, "Buttons"), column-major per APP_LEGEND_ROWS.
 * NULL marks a slot app_controller_render_legend fills at render time: REC's default action
 * (7), Clear's tools-menu target (19), the Mixer button's other screen (21), the unused 17/25/26,
 * and the Encoder/Loop hints (30/31) that only show up on some pages. */
static const char *const APP_LEGEND_STATIC[APP_LEGEND_SLOT_COUNT] = {
    [0] = "SCALE|Grid View", [1] = "ARP|Arpeggiator", [2] = "UNDO|Redo",
    [3] = "QUANTIZE|TC on or off", [4] = "AUTO|Automation off", [5] = "METRO|Count-in",
    [6] = "PLAY|From the start", [8] = "STOP|Go to the start",
    [9] = "M|Unmute all tracks", [10] = "S|Unsolo all tracks", [11] = "PRESET|Steps of 10",
    [12] = "PAGE|Steps of 8 tracks", [13] = "SCENE|Arrange|Clips",
    [14] = "PATTERN|Notes|Step Sequencer", [15] = "TRACK|Main|Track View",
    [16] = "KEY MODE|Key lights|Add a track",
    [18] = "BROWSER|Save the project", [20] = "PLUG-IN|Q-Links",
    [22] = "INSTANCE|Sequences", [23] = "MIDI|Sampler|Sample Edit", [24] = "SETUP|MPC Menu",
    [27] = "KNOBS|Small steps", [28] = "STRIP|Song position", [29] = "FIXED VEL|Half Level",
    [32] = "UNDO|Hold, turn: history", [33] = "TRACK|Hold: all tracks",
    [34] = "QUANTIZE|Hold, turn: swing", [35] = "GRAY|Without Shift"
};

/* docs/controls.md, "Clear": "Clip, arrange, sequence, or song tools, or project tools." */
static const char *app_controller_legend_clear_label(const app_controller_t *controller)
{
    switch (controller->tools_menu_requested) {
    case APP_TOOLS_MENU_CLIP: return "CLEAR|Clip tools";
    case APP_TOOLS_MENU_ARRANGE: return "CLEAR|Arrange tools";
    case APP_TOOLS_MENU_SEQUENCE: return "CLEAR|Sequence tools";
    case APP_TOOLS_MENU_SONG: return "CLEAR|Song tools";
    default: return "CLEAR|Project tools";
    }
}

static void app_controller_render_legend(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    for (uint16_t i = 0u; i < APP_LEGEND_SLOT_COUNT; i++) {
        sink(sink_ctx, (uint16_t)(S_LEGEND + i), (APP_LEGEND_STATIC[i] != NULL) ? APP_LEGEND_STATIC[i] : "");
    }

    /* docs/controls.md, "Options": "Buttons > Rec"; Shift + Rec does the other action. */
    bool overdub_is_default = app_options_get(&controller->options, APP_OPTION_REC) == 1u;
    sink(sink_ctx, (uint16_t)(S_LEGEND + 7u), overdub_is_default ? "REC|Record" : "REC|Overdub");

    sink(sink_ctx, (uint16_t)(S_LEGEND + 19u), app_controller_legend_clear_label(controller));

    /* docs/controls.md, "Buttons": "Mixer | Track Mixer | On the Mixer page: Out 1/2 and back.
     * On others: Pad Mixer." */
    sink(
        sink_ctx,
        (uint16_t)(S_LEGEND + 21u),
        (controller->active_page == APP_PAGE_MIXER) ? "MIXER|Out 1/2" : "MIXER|Pad Mixer");

    /* docs/controls.md, "4-D encoder": Shift forwards it to the MPC's own data wheel. */
    if (controller->encoder_mpc_mode) {
        sink(sink_ctx, (uint16_t)(S_LEGEND + 30u), "ENCODER|MPC data wheel");
    }
    /* docs/controls.md, "4-D encoder": push sets a loop point on the Arrange page. */
    if (controller->active_page == APP_PAGE_ARRANGE) {
        sink(sink_ctx, (uint16_t)(S_LEGEND + 31u), "LOOP|Set the loop");
    }
}

static void app_controller_render_encoder_job(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_TOUCH, controller->encoder_touched ? "1" : "");
    if (!controller->encoder_touched) {
        for (uint16_t k = 0u; k < 4u; k++) {
            sink(sink_ctx, (uint16_t)(S_JOB + k), "");
        }
        return;
    }
    if (app_controller_is_mpc_mode_active(controller)) {
        static const char *const mpc_job[4] = {
            "Data wheel", "Data wheel push", "Cursor keys", "Cursor keys"
        };
        for (uint16_t k = 0u; k < 4u; k++) {
            sink(sink_ctx, (uint16_t)(S_JOB + k), mpc_job[k]);
        }
        return;
    }
    if (controller->tools_menu_requested == APP_TOOLS_MENU_CLIP ||
        controller->tools_menu_requested == APP_TOOLS_MENU_SEQUENCE ||
        controller->tools_menu_requested == APP_TOOLS_MENU_ARRANGE ||
        controller->tools_menu_requested == APP_TOOLS_MENU_PROJECT) {
        static const char *const tools_job[4] = {"Pick a line", "Select", "", ""};
        for (uint16_t k = 0u; k < 4u; k++) {
            sink(sink_ctx, (uint16_t)(S_JOB + k), tools_job[k]);
        }
        return;
    }

    static const char *const job_text[APP_PAGE_BUTTON_COUNT][4] = {
        [APP_PAGE_TRACK] = {"Change the field", "Select the field", "8 tracks", "Move the frame"},
        [APP_PAGE_MIXER] = {"Select a track", "Volume", "Pick the knobs", "8 tracks"},
        [APP_PAGE_QLINKS] = {"Select a track", "List of tracks", "8 tracks", ""},
        [APP_PAGE_CLIPS] = {"Pick a row", "Launch the row", "Pick the knobs", "Select a track"},
        [APP_PAGE_SETUP] = {"Pick an option", "Change it", "Pick an option", "Switch tabs"}
    };
    if ((unsigned)controller->active_page >= (unsigned)APP_PAGE_BUTTON_COUNT) {
        for (uint16_t k = 0u; k < 4u; k++) {
            sink(sink_ctx, (uint16_t)(S_JOB + k), "");
        }
        return;
    }
    for (uint16_t k = 0u; k < 4u; k++) {
        sink(sink_ctx, (uint16_t)(S_JOB + k), job_text[controller->active_page][k]);
    }
}

/* Covers the popup page itself (S_PAGE/S_WINDOW), which screens.c already knows how to draw.
 * Popups that a page already models through its own protocol fields (the sound pages' S_POPUP,
 * Setup's own screens) are left to that page instead of being taken over here. */
static bool app_controller_render_popup(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    bool popup_open = controller->mpc_popup_name[0] != '\0' &&
        strcmp(controller->mpc_popup_name, "No Popup") != 0;
    bool eligible = controller->active_page != APP_PAGE_SOUND &&
        controller->active_page != APP_PAGE_SETUP;
    if (!popup_open || !eligible) {
        return false;
    }

    sink(sink_ctx, S_PAGE, "popup");
    sink(sink_ctx, S_WINDOW, controller->mpc_popup_name);
    sink(sink_ctx, S_METERS, "");
    return true;
}

/* docs/controls.md: Track/Clips meter while the MPC shows Main or Track Mixer, Mixer meters
 * while it shows Track Mixer, Arrange/Sequences/Song meter independently of the MPC's mode. */
static void app_controller_render_meters_slot(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    app_page_t page = controller->active_page;
    bool main_mode = controller->mpc_mode == APP_MPC_MODE_MAIN;
    bool mixer_mode = controller->mpc_mode == APP_MPC_MODE_TRACK_MIXER;

    if ((page == APP_PAGE_TRACK || page == APP_PAGE_CLIPS) && main_mode) {
        sink(sink_ctx, S_METERS, "main");
    } else if ((page == APP_PAGE_TRACK || page == APP_PAGE_MIXER || page == APP_PAGE_CLIPS) &&
               mixer_mode) {
        sink(sink_ctx, S_METERS, "mixer");
    } else if (page == APP_PAGE_ARRANGE &&
               controller->arrange.active_page == APP_ARRANGE_PAGE_ARRANGE) {
        sink(sink_ctx, S_METERS, "arrange");
    } else if (page == APP_PAGE_ARRANGE &&
               (controller->arrange.active_page == APP_ARRANGE_PAGE_SEQUENCES ||
                controller->arrange.active_page == APP_ARRANGE_PAGE_SONG)) {
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "sequences %u",
            (unsigned)controller->arrange.active_sequence_index);
        sink(sink_ctx, S_METERS, text_buf);
    } else {
        sink(sink_ctx, S_METERS, "");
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
    s61_assert(controller->track_field_index < APP_TRACK_FIELD_COUNT);
    s61_assert(controller->tools_menu_requested < APP_TOOLS_MENU_COUNT);
    s61_assert(controller->clip_tools_item_index < APP_CLIP_TOOLS_ITEM_COUNT);
    s61_assert(controller->clip_tools_confirm_choice < 2u);
    s61_assert(controller->sequence_tools_item_index < APP_SEQUENCE_TOOLS_ITEM_COUNT);
    s61_assert(controller->sequence_tools_submenu_index < APP_SEQUENCE_TRANSPOSE_ITEM_COUNT);
    s61_assert(controller->arrange_tools_item_index < APP_ARRANGE_TOOLS_ITEM_COUNT);
    s61_assert(controller->arrange_tools_submenu_index < APP_SEQUENCE_TRANSPOSE_ITEM_COUNT);
    s61_assert(controller->song_tools_item_index < APP_SONG_TOOLS_ITEM_COUNT);
    s61_assert(controller->song_tools_confirm_choice < 2u);
    s61_assert(controller->ticks_per_beat > 0u);
    s61_assert(controller->beats_per_bar > 0u);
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

/* docs/controls.md, "Options": "Lights > Button brightness" (APP_OPTION_BUTTON_LEVEL, default
 * Low) steps up an idle button's backlight; Medium raises dim (1) to 2. An active/lit button
 * (brightness 3, the docs' "bright" state) always stays at the hardware's top level: the option
 * only dims or brightens the backlight a button shows while it is not the active indicator. */
static uint8_t app_controller_button_color_capped(
    const app_controller_t *controller,
    uint8_t color)
{
    uint8_t hue = (uint8_t)(color / 4u);
    uint8_t brightness = (uint8_t)(color % 4u);
    if (color < 4u || brightness != 1u) {
        return color;
    }
    uint8_t level = app_options_get(&controller->options, APP_OPTION_BUTTON_LEVEL);
    if (level == 1u) {
        brightness = 2u;
    }
    return (uint8_t)(hue * 4u + brightness);
}

static void app_controller_set_button_light(
    app_controller_t *controller,
    uint8_t light_index,
    uint8_t color_value)
{
    s61_assert(controller != NULL);
    app_lights_set_button(
        &controller->lights,
        light_index,
        app_controller_button_color_capped(controller, color_value));
}

/* docs/controls.md, "Options": "Lights > Key brightness" (APP_OPTION_KEY_LEVEL, default Low)
 * steps up a dim key's color (helper/app/app_lights.h: 4..71 = hue*4+brightness(0..3)); a key at
 * the hardware's top level (brightness 3, e.g. the scale's root note) always stays there, so the
 * root keeps standing out regardless of level. Pad keys, the played-key color, and blue-key
 * variants keep the hardware's own held/idle brightening untouched. */
static uint8_t app_controller_key_color_capped(const app_controller_t *controller, uint8_t color)
{
    uint8_t hue = (uint8_t)(color / 4u);
    uint8_t brightness = (uint8_t)(color % 4u);
    if (color < 4u || color > APP_LIGHTS_COLOR_DIRECT_MAX || brightness != 1u) {
        return color;
    }
    static const uint8_t BRIGHTNESS_BY_LEVEL[3] = {1u, 2u, 3u};
    uint8_t level = app_options_get(&controller->options, APP_OPTION_KEY_LEVEL);
    s61_assert(level <= 2u);
    return (uint8_t)(hue * 4u + BRIGHTNESS_BY_LEVEL[level]);
}

static void app_controller_set_note_color(
    app_controller_t *controller,
    uint8_t midi_note,
    uint8_t color_value)
{
    s61_assert(controller != NULL);
    app_lights_set_note_color(
        &controller->lights,
        midi_note,
        app_controller_key_color_capped(controller, color_value));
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

    app_controller_set_button_light(
        controller,
        APP_LED_SHIFT,
        controller->shift_held ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM);
    app_controller_set_button_light(
        controller,
        APP_LED_PLAY,
        controller->transport_playing ? APP_COLOR_GREEN_BRIGHT : APP_COLOR_GREEN_DIM);
    app_controller_set_button_light(
        controller,
        APP_LED_STOP,
        controller->stop_held ? APP_COLOR_SINGLE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_controller_set_button_light(controller, APP_LED_RECORD, rec_color);
    app_controller_set_button_light(
        controller,
        APP_LED_LOOP,
        controller->transport_loop ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM);
    app_controller_set_button_light(
        controller,
        APP_LED_METRO,
        controller->transport_metronome ? APP_COLOR_WHITE_BRIGHT : APP_COLOR_WHITE_DIM);
    app_controller_set_button_light(controller, APP_LED_TEMPO, tempo_color);
    app_controller_set_button_light(
        controller,
        APP_LED_MUTE,
        cur_muted ? APP_COLOR_ORANGE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_controller_set_button_light(
        controller,
        APP_LED_SOLO,
        cur_soloed ? APP_COLOR_BLUE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_controller_set_button_light(
        controller,
        APP_LED_KEY_MODE,
        controller->key_lights_enabled ? APP_COLOR_SINGLE_BRIGHT : APP_COLOR_SINGLE_DIM);
    app_controller_set_button_light(
        controller,
        APP_LED_FIXED_VEL,
        controller->fixed_vel_active ? APP_COLOR_SINGLE_BRIGHT : APP_COLOR_SINGLE_DIM);
}

/* docs/controls.md, "4-D encoder": bright = a valid tilt direction on the current page, dim =
 * unused. While the MPC's data wheel is active, every tilt reaches it, so all four are lit. */
static uint8_t app_controller_encoder_direction_mask(const app_controller_t *controller)
{
    s61_assert(controller != NULL);

    if (app_controller_is_mpc_mode_active(controller)) {
        return APP_LIGHTS_ENCODER_DIR_ALL;
    }

    uint8_t up_down = (uint8_t)(APP_LIGHTS_ENCODER_DIR_UP | APP_LIGHTS_ENCODER_DIR_DOWN);
    uint8_t left_right = (uint8_t)(APP_LIGHTS_ENCODER_DIR_LEFT | APP_LIGHTS_ENCODER_DIR_RIGHT);
    switch (controller->active_page) {
    case APP_PAGE_TRACK:
    case APP_PAGE_MIXER:
    case APP_PAGE_CLIPS:
    case APP_PAGE_SETUP:
        return (uint8_t)(up_down | left_right);
    case APP_PAGE_QLINKS:
        return up_down;
    default:
        /* Sound/Arrange pages own their tilt validity; left lit until that page wires this. */
        return APP_LIGHTS_ENCODER_DIR_ALL;
    }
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
        app_controller_set_button_light(controller, page_leds[page], color);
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
        app_controller_set_button_light(controller, (uint8_t)(APP_LED_F1_BASE + index), color);
    }

    bool halo_red = app_controller_is_mpc_mode_active(controller);
    uint8_t direction_mask = app_controller_encoder_direction_mask(controller);
    app_lights_set_encoder_ring(&controller->lights, halo_red, direction_mask);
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
    app_controller_apply_first_page(controller);
    controller->idle_timeout_ticks = app_controller_idle_timeout_ticks_for_option(
        app_options_get(&controller->options, APP_OPTION_IDLE));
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

/* Shift plus Clips opens the arrange pages. Shift plus Track should open the MPC's own Track
 * View (docs/controls.md, "Buttons") instead of a local page; that has no wire action yet
 * (no popup-passthrough window and no dedicated MPC button id), so it is deliberately left
 * unhandled here rather than guessing at a wrong one — Shift+Track currently behaves like a
 * plain Track press. Plug-in, not Track, is what opens APP_PAGE_SOUND (see
 * app_controller_on_extra_button). */
static app_page_t app_controller_page_for_button(
    const app_controller_t *controller,
    uint8_t button_id)
{
    s61_assert(controller != NULL);
    s61_assert(button_id >= APP_BTN_PAGE_TRACK);
    s61_assert(button_id <= APP_BTN_PAGE_SETUP);

    if (controller->shift_held && button_id == APP_BTN_PAGE_CLIPS) {
        return APP_PAGE_ARRANGE;
    }
    return (app_page_t)(button_id - APP_BTN_PAGE_TRACK);
}

/* docs/controls.md, "Buttons": Track/Mixer/Setup also tap the matching MPC hardware button, so
 * the MPC's own screen follows the S61's (docs/controls.md, "Mixer": "Press Mixer to open the
 * MPC's Track Mixer and the Mixer page together"). Q-Links/Clips stay purely local: no named
 * physical button here reaches them directly outside the Scene/Pattern/Page-cycle dispatch
 * elsewhere in this file. */
static app_controller_status_t app_controller_on_page_button(
    app_controller_t *controller,
    uint8_t button_id,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(button_id >= APP_BTN_PAGE_TRACK);
    s61_assert(button_id <= APP_BTN_PAGE_SETUP);

    if (button_id == APP_BTN_PAGE_MIXER && controller->shift_held) {
        /* docs/controls.md, "Buttons": Shift+Mixer jumps to Out1/2 on the Mixer page itself, or
         * to the Pad Mixer window elsewhere. Out1/2 isn't modeled yet, so this only flips a
         * display flag for a later agent to render; Pad Mixer needs the generic MPC window
         * passthrough (MSG_STATE_POPUP_BUTTONS) this file doesn't have yet either. */
        if (controller->active_page == APP_PAGE_MIXER) {
            controller->mixer_on_output = !controller->mixer_on_output;
            return APP_CONTROLLER_OK;
        }
        return app_controller_send_window_action(transport, APP_WINDOW_ACTION_PAD_MIXER);
    }
    if (button_id == APP_BTN_PAGE_SETUP && controller->shift_held) {
        /* docs/controls.md, "Buttons": Shift+Setup opens the MPC's own menu, not our Setup. */
        return app_controller_send_window_action(transport, APP_WINDOW_ACTION_MPC_MENU);
    }

    controller->active_page = app_controller_page_for_button(controller, button_id);
    uint8_t mpc_btn = 0u;
    if (button_id == APP_BTN_PAGE_TRACK) {
        controller->knob_show_effects = false;
        mpc_btn = APP_MPC_BTN_MAIN;
    } else if (button_id == APP_BTN_PAGE_MIXER) {
        mpc_btn = APP_MPC_BTN_MIXER;
    } else if (button_id == APP_BTN_PAGE_SETUP) {
        mpc_btn = APP_MPC_BTN_SETUP;
    } else {
        return APP_CONTROLLER_OK;
    }

    /* Synthesize a tap (press then release), matching the pattern already used for preset-step
     * clicks in app_controller_apply_track_preset_knob: this button reaches us on press only. */
    app_controller_status_t status = app_controller_send_button(transport, mpc_btn, true);
    if (status != APP_CONTROLLER_OK) {
        return status;
    }
    return app_controller_send_button(transport, mpc_btn, false);
}

/* True once the List page shows the keygroups list (docs/controls.md, "Instruments, keygroups,
 * and kits": "Open the list of keygroups"): the left cursor row is then the keygroup index. */
static bool app_controller_on_keygroup_list(const app_controller_t *controller)
{
    s61_assert(controller != NULL);
    return controller->sound.active_page == APP_SOUND_PAGE_LIST &&
        controller->sound.list.kind == APP_LIST_KIND_KEYGROUPS;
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
        bool was_keygroup_list = app_controller_on_keygroup_list(controller);
        uint8_t prev_cursor = controller->sound.list.left_cursor_row;
        (void)app_pages_sound_encoder_turn(&controller->sound, delta);

        bool is_keygroup_list = app_controller_on_keygroup_list(controller);
        if (is_keygroup_list &&
            (!was_keygroup_list || controller->sound.list.left_cursor_row != prev_cursor)) {
            /* Tells the script which keygroup to show next on the MPC's Pad Mixer Effects tab
             * (see APP_SOUND_RPC_OP_SELECT_KEYGROUP's comment in app_pages_sound.h). */
            app_controller_status_t kg_status = app_controller_send_effects_rpc(
                transport,
                APP_SOUND_RPC_OP_SELECT_KEYGROUP,
                controller->sound.list.left_cursor_row,
                0u);
            if (kg_status != APP_CONTROLLER_OK) {
                return kg_status;
            }
        }
    }
    if (pushed) {
        uint8_t op = 0u;
        uint8_t arg_a = 0u;
        uint8_t arg_b = 0u;
        if (app_pages_sound_encoder_push(&controller->sound, &op, &arg_a, &arg_b)) {
            return app_controller_send_effects_rpc(transport, op, arg_a, arg_b);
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

    uint32_t ticks_per_bar = (uint32_t)controller->ticks_per_beat * controller->beats_per_bar;
    controller->bar_number = (ticks / ticks_per_bar) + 1u;
    uint32_t bar_rem = ticks % ticks_per_bar;
    controller->beat_number = (uint8_t)((bar_rem / controller->ticks_per_beat) + 1u);
    controller->tick_number = (uint16_t)(bar_rem % controller->ticks_per_beat);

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

/* MSG_STATE_MIXER's 8-byte per-track record: flags, volume, pan, monitor, and sends 1-4. */
static bool app_controller_mixer_record_in_range(const uint8_t *record)
{
    s61_assert(record != NULL);

    if (record[LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] > APP_PARAM_VALUE_MAX ||
        record[LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET] > APP_PARAM_VALUE_MAX ||
        record[LAYOUT_STATE_MIXER_RECORD_MONITOR_OFFSET] > APP_MONITOR_MODE_MAX) {
        return false;
    }
    for (uint8_t s = 0u; s < APP_SEND_COUNT_MAX; s++) {
        if (record[LAYOUT_STATE_MIXER_RECORD_SEND_1_OFFSET + s] > APP_PARAM_VALUE_MAX) {
            return false;
        }
    }
    return true;
}

static void app_controller_mixer_decode_record(app_track_slot_t *slot, const uint8_t *record)
{
    s61_assert(slot != NULL);
    s61_assert(record != NULL);

    slot->is_used = true;
    slot->flags = record[LAYOUT_STATE_MIXER_RECORD_FLAGS_OFFSET];
    slot->volume_u8 = record[LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET];
    slot->pan_u8 = record[LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET];
    slot->monitor_u8 = record[LAYOUT_STATE_MIXER_RECORD_MONITOR_OFFSET];
    for (uint8_t s = 0u; s < APP_SEND_COUNT_MAX; s++) {
        slot->send_u8[s] = record[LAYOUT_STATE_MIXER_RECORD_SEND_1_OFFSET + s];
    }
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
        if (!app_controller_mixer_record_in_range(&message->payload_bytes[offset])) {
            return APP_CONTROLLER_ERR_RANGE;
        }
    }

    controller->first_track_index = first_track;
    for (uint8_t index = 0u; index < track_count; index++) {
        uint16_t offset = (uint16_t)(
            APP_MIXER_PAYLOAD_HEADER_BYTES + (index * APP_MIXER_TRACK_STRIDE_BYTES));
        app_controller_mixer_decode_record(
            &controller->track_bank[index], &message->payload_bytes[offset]);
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

/* MSG_STATE_TRACK_META's bank_kind byte picks what the track stands for (docs/controls.md,
 * "Mixer"); bank_kind and bank_index are a track-level fact, the same as color or type. */
static app_controller_status_t app_controller_decode_track_meta_bank(
    const uint8_t *bytes,
    uint8_t *bank_kind_out,
    uint8_t *bank_index_out)
{
    s61_assert(bytes != NULL);
    s61_assert(bank_kind_out != NULL);
    s61_assert(bank_index_out != NULL);

    uint8_t bank_kind = bytes[LAYOUT_STATE_TRACK_META_BANK_KIND_OFFSET];
    if (bank_kind > APP_TRACK_BANK_KIND_SUBMIX) {
        return APP_CONTROLLER_ERR_RANGE;
    }
    *bank_kind_out = bank_kind;
    *bank_index_out = bytes[LAYOUT_STATE_TRACK_META_BANK_INDEX_OFFSET];
    return APP_CONTROLLER_OK;
}

/* Stores the bank_kind/bank_index/color/type/preset facts STATE_TRACK_META carries for a track
 * of the currently visible bank (a no-op for a track outside it, same as the old color-only
 * store this replaces). */
static void app_controller_store_track_meta_bank_slot(
    app_controller_t *controller,
    uint8_t track_index,
    uint8_t bank_kind,
    uint8_t bank_index,
    const uint8_t *color_rgb,
    const uint8_t *type_ptr,
    uint8_t type_len,
    const uint8_t *preset_ptr,
    uint8_t preset_len)
{
    s61_assert(controller != NULL);
    s61_assert(color_rgb != NULL);

    if (track_index < controller->first_track_index ||
        track_index >= (uint16_t)controller->first_track_index + APP_BANK_TRACK_COUNT) {
        return;
    }
    uint8_t bank_idx = (uint8_t)(track_index - controller->first_track_index);
    app_track_slot_t *slot = &controller->track_bank[bank_idx];
    slot->bank_kind = bank_kind;
    slot->bank_index = bank_index;
    slot->has_color = true;
    slot->color_rgb[0] = color_rgb[0];
    slot->color_rgb[1] = color_rgb[1];
    slot->color_rgb[2] = color_rgb[2];
    if (type_len > 0u) {
        (void)memcpy(slot->track_type, type_ptr, type_len);
    }
    slot->track_type[type_len] = '\0';
    if (preset_len > 0u) {
        (void)memcpy(slot->preset_name, preset_ptr, preset_len);
    }
    slot->preset_name[preset_len] = '\0';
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
    uint8_t bank_kind = 0u;
    uint8_t bank_index = 0u;
    app_controller_status_t bank_status =
        app_controller_decode_track_meta_bank(bytes, &bank_kind, &bank_index);
    if (bank_status != APP_CONTROLLER_OK) {
        return bank_status;
    }
    controller->total_track_count = bytes[LAYOUT_STATE_TRACK_META_TOTAL_TRACK_COUNT_OFFSET];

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

    uint8_t color_rgb[3];
    color_rgb[0] = bytes[LAYOUT_STATE_TRACK_META_COLOR_R_OFFSET];
    color_rgb[1] = bytes[LAYOUT_STATE_TRACK_META_COLOR_G_OFFSET];
    color_rgb[2] = bytes[LAYOUT_STATE_TRACK_META_COLOR_B_OFFSET];

    app_controller_store_track_meta_bank_slot(
        controller, track_index, bank_kind, bank_index, color_rgb,
        type_ptr, type_len, preset_ptr, preset_len);

    if (track_index == controller->current_track_index) {
        controller->current_track_has_color = true;
        controller->current_track_color_rgb[0] = color_rgb[0];
        controller->current_track_color_rgb[1] = color_rgb[1];
        controller->current_track_color_rgb[2] = color_rgb[2];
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

/* MPC SDK 1.0 mode names (mpc.engineMode.CurrentMode); see the "Mode and popup names" table
 * in the MPC controller-scripting API reference. Names with no app_mpc_mode_t equivalent
 * (Sampler, Sample Edit, List Edit, Looper, ...) leave the S61's own page unchanged. */
static uint8_t app_controller_mpc_mode_from_name(const uint8_t *name, uint8_t len)
{
    static const struct {
        const char *name;
        uint8_t mode;
    } table[] = {
        {"Main Mode", APP_MPC_MODE_MAIN},
        {"Track Mixer", APP_MPC_MODE_TRACK_MIXER},
        {"Grid View", APP_MPC_MODE_GRID},
        {"Arrange", APP_MPC_MODE_ARRANGE},
        {"Song", APP_MPC_MODE_SONG},
        {"Clip Matrix", APP_MPC_MODE_CLIPS},
        {"Track Edit", APP_MPC_MODE_PROGRAM_EDIT},
        {"Browser", APP_MPC_MODE_BROWSER}
    };
    for (size_t i = 0u; i < sizeof(table) / sizeof(table[0]); i++) {
        size_t entry_len = strlen(table[i].name);
        if (entry_len == len && memcmp(table[i].name, name, len) == 0) {
            return table[i].mode;
        }
    }
    return APP_MPC_MODE_UNKNOWN;
}

static app_controller_status_t app_controller_handle_state_engine_mode(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    size_t offset = LAYOUT_STATE_ENGINE_MODE_HEADER_BYTES;
    const uint8_t *mode_ptr = NULL;
    const uint8_t *popup_ptr = NULL;
    uint8_t mode_len = 0u;
    uint8_t popup_len = 0u;
    if (!app_controller_scan_pstring(
            message, &offset, LAYOUT_STATE_ENGINE_MODE_PSTRING_BYTES_MAX, &mode_ptr, &mode_len) ||
        !app_controller_scan_pstring(
            message, &offset, LAYOUT_STATE_ENGINE_MODE_PSTRING_BYTES_MAX, &popup_ptr, &popup_len) ||
        offset != message->payload_bytes_len) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    char popup_text[APP_MPC_POPUP_NAME_BYTES_MAX + 1u];
    if (popup_len > 0u) {
        (void)memcpy(popup_text, popup_ptr, popup_len);
    }
    popup_text[popup_len] = '\0';
    app_controller_on_mpc_popup(controller, popup_text);

    uint8_t mode_id = app_controller_mpc_mode_from_name(mode_ptr, mode_len);
    app_controller_on_mpc_mode(controller, mode_id);
    return APP_CONTROLLER_OK;
}

/* MSG_STATE_TIME_SIGNATURE feeds app_controller_set_time_signature, the same local state an
 * earlier agent wired with no data source of its own. The original v0.9.3 script is said to
 * have read the time signature over the legacy effects_command/app_backend_t channel instead
 * (helper/effects.c, helper/app/app_backend.c); neither file has anything time-signature-shaped
 * today, so this wires the new, concrete wire message rather than guess at reviving that path.
 * Flagged here for review in case the effects channel turns out to be the intended source. */
static app_controller_status_t app_controller_handle_state_time_signature(
    app_controller_t *controller,
    const transport_message_t *message)
{
    s61_assert(controller != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_TIME_SIGNATURE_HEADER_BYTES) {
        return APP_CONTROLLER_ERR_MALFORMED;
    }

    uint8_t beats_per_bar =
        message->payload_bytes[LAYOUT_STATE_TIME_SIGNATURE_BEATS_PER_BAR_OFFSET];
    uint16_t ticks_per_beat = app_controller_get_u16_le(
        &message->payload_bytes[LAYOUT_STATE_TIME_SIGNATURE_TICKS_PER_BEAT_OFFSET]);

    app_controller_set_time_signature(controller, ticks_per_beat, beats_per_bar);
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
                app_controller_set_note_color(controller, note, colors[i]);
            }
        }
    }
    return APP_CONTROLLER_OK;
}

/* An option that caches a derived value (idle_timeout_ticks) must refresh it the moment the
 * option changes, from any source: the local Setup encoder or an inbound MSG_SETUP_OPTION_SET. */
static void app_controller_apply_option_side_effect(
    app_controller_t *controller,
    uint8_t option_index)
{
    s61_assert(controller != NULL);

    if (option_index == APP_OPTION_IDLE) {
        controller->idle_timeout_ticks = app_controller_idle_timeout_ticks_for_option(
            app_options_get(&controller->options, APP_OPTION_IDLE));
    }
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
        app_controller_apply_option_side_effect(controller, option_index);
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
        /* docs/controls.md, "Buttons": Shift+Stop rewinds to the start instead of stopping. */
        mpc_btn = controller->shift_held ? APP_MPC_BTN_GO_TO_START : APP_MPC_BTN_STOP;
        break;
    case APP_BTN_RECORD: {
        /* docs/controls.md, "Options": "Buttons > Rec" (APP_OPTION_REC) picks Rec's plain
         * action; Shift + Rec always does the other one. */
        bool overdub_is_default = app_options_get(&controller->options, APP_OPTION_REC) == 1u;
        bool want_overdub = controller->shift_held ? !overdub_is_default : overdub_is_default;
        mpc_btn = want_overdub ? APP_MPC_BTN_OVERDUB : APP_MPC_BTN_RECORD;
        break;
    }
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

    return app_controller_send_button(transport, mpc_btn, pressed);
}

/* Shared MSG_CMD_PRESS_BUTTON sender; see also app_controller_send_window_action below. */
static app_controller_status_t app_controller_send_button(
    transport_t *transport,
    uint8_t mpc_btn,
    bool pressed)
{
    uint8_t payload[APP_CMD_BUTTON_BYTES_LEN];
    payload[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] = mpc_btn;
    payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = pressed ? 1u : 0u;
    return app_controller_send_msg(
        transport,
        MSG_CMD_PRESS_BUTTON,
        payload,
        APP_CMD_BUTTON_BYTES_LEN);
}

static app_controller_status_t app_controller_send_window_action(
    transport_t *transport,
    uint8_t action)
{
    uint8_t payload[LAYOUT_CMD_WINDOW_ACTION_BYTES_MAX] = {0};
    payload[LAYOUT_CMD_WINDOW_ACTION_ACTION_OFFSET] = action;
    return app_controller_send_msg(
        transport,
        MSG_CMD_WINDOW_ACTION,
        payload,
        LAYOUT_CMD_WINDOW_ACTION_BYTES_MAX);
}

/* docs/controls.md, "Buttons": Browser opens the current track's own list; pressing it again
 * while that list is already open reaches the MPC's native Browser instead. Shift+Browser
 * saves the project; no real MPC hardware key exists for Save, so this sends the virtual
 * APP_MPC_BTN_SAVE_PROJECT id for lua/mpc_adapter.lua to learn (later work). */
static app_controller_status_t app_controller_on_browser_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->shift_held) {
        return app_controller_send_button(transport, APP_MPC_BTN_SAVE_PROJECT, pressed);
    }
    if (!pressed) {
        if (!controller->browser_mpc_forwarded) {
            return APP_CONTROLLER_OK;
        }
        controller->browser_mpc_forwarded = false;
        return app_controller_send_button(transport, APP_MPC_BTN_BROWSER, false);
    }

    bool already_listing = controller->active_page == APP_PAGE_SOUND &&
        controller->sound.active_page == APP_SOUND_PAGE_LIST;
    if (already_listing) {
        controller->browser_mpc_forwarded = true;
        return app_controller_send_button(transport, APP_MPC_BTN_BROWSER, true);
    }

    controller->active_page = APP_PAGE_SOUND;
    (void)app_pages_sound_set_page(&controller->sound, APP_SOUND_PAGE_LIST);
    if (controller->sound.list.kind == APP_LIST_KIND_PROJECTS) {
        (void)app_pages_sound_set_list_kind(&controller->sound, APP_LIST_KIND_PLUGINS);
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Buttons": Instance opens Sequences; Shift+Instance opens Song instead. */
static void app_controller_on_instance_button(app_controller_t *controller)
{
    s61_assert(controller != NULL);

    controller->active_page = APP_PAGE_ARRANGE;
    app_arrange_page_t page = controller->shift_held
        ? APP_ARRANGE_PAGE_SONG
        : APP_ARRANGE_PAGE_SEQUENCES;
    (void)app_pages_arrange_set_page(&controller->arrange, page);
}

/* docs/controls.md, "Clear"/"Clips"/"Arrange"/"Sequences"/"Song"/"Projects": Shift+Clear opens
 * a tools menu specific to the current page. Which menu is picked here; all five (Clip,
 * Sequence, Arrange, Song, Project -- see app_tools_menu_t in app_controller.h) are built. */
static app_tools_menu_t app_controller_tools_menu_for_page(const app_controller_t *controller)
{
    s61_assert(controller != NULL);

    if (controller->active_page == APP_PAGE_CLIPS) {
        return APP_TOOLS_MENU_CLIP;
    }
    if (controller->active_page == APP_PAGE_ARRANGE) {
        switch (controller->arrange.active_page) {
        case APP_ARRANGE_PAGE_ARRANGE: return APP_TOOLS_MENU_ARRANGE;
        case APP_ARRANGE_PAGE_SEQUENCES: return APP_TOOLS_MENU_SEQUENCE;
        case APP_ARRANGE_PAGE_SONG: return APP_TOOLS_MENU_SONG;
        default: break;
        }
    }
    return APP_TOOLS_MENU_PROJECT;
}

/* docs/controls.md, "Buttons": Clear erases; Shift+Clear opens the per-page tools menu instead
 * of erasing. All five menus are built (app_controller_render_clip_tools / app_controller_
 * encoder_clip_tools and their sequence_tools/arrange_tools/song_tools/project_tools
 * equivalents). Plain Clear closes whichever menu is open instead of forwarding Erase, so it
 * can't erase notes behind an open menu. */
static app_controller_status_t app_controller_on_clear_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->shift_held) {
        if (pressed) {
            controller->tools_menu_requested = app_controller_tools_menu_for_page(controller);
            controller->clip_tools_item_index = 0u;
            controller->clip_tools_confirming = false;
            controller->sequence_tools_item_index = 0u;
            controller->sequence_tools_in_submenu = false;
            controller->sequence_tools_submenu_index = 0u;
            controller->sequence_tools_confirming = false;
            controller->arrange_tools_item_index = 0u;
            controller->arrange_tools_in_submenu = false;
            controller->arrange_tools_submenu_index = 0u;
            controller->arrange_tools_confirming = false;
            controller->project_tools_item_index = 0u;
            controller->song_tools_item_index = 0u;
            controller->song_tools_confirming = false;
        }
        return APP_CONTROLLER_OK;
    }
    if (pressed && controller->tools_menu_requested != APP_TOOLS_MENU_NONE) {
        controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
        controller->clip_tools_confirming = false;
        controller->sequence_tools_in_submenu = false;
        controller->sequence_tools_confirming = false;
        controller->arrange_tools_in_submenu = false;
        controller->arrange_tools_confirming = false;
        controller->song_tools_confirming = false;
        return APP_CONTROLLER_OK;
    }
    return app_controller_send_button(transport, APP_MPC_BTN_ERASE, pressed);
}

/* docs/controls.md, "Clips", "Clip tools": the ten lines Shift+Clear opens for the outlined
 * clip, plus "Project" (docs/controls.md, "Projects": "pick Project in the clip or arrange
 * tools"), which opens APP_TOOLS_MENU_PROJECT instead of closing the menu. The other ten have no
 * wire command yet (helper/protocol_layouts.h's MSG_CMD_* list has nothing clip-tool-specific):
 * confirming one of those here only closes the menu. A later agent must add the matching MSG_
 * CMD_* and lua/mpc_adapter.lua dispatch before any of them reaches the MPC. */
static const char *const APP_CLIP_TOOLS_ITEMS[APP_CLIP_TOOLS_ITEM_COUNT] = {
    "Duplicate clip", "Duplicate row", "Name", "Loop length", "Clip settings",
    "Delete clip", "Delete row", "New row from playing", "Row into arrangement", "Row color",
    "Project"
};

enum {
    APP_CLIP_TOOLS_ITEM_DELETE_CLIP = 5u,
    APP_CLIP_TOOLS_ITEM_DELETE_ROW = 6u,
    APP_CLIP_TOOLS_ITEM_PROJECT = 10u
};

static bool app_controller_clip_tools_item_is_destructive(uint8_t item_index)
{
    return item_index == APP_CLIP_TOOLS_ITEM_DELETE_CLIP ||
        item_index == APP_CLIP_TOOLS_ITEM_DELETE_ROW;
}

/* The generic list page (screens.c's page_question) draws a fixed APP_CLIP_TOOLS_VISIBLE_ROWS
 * window starting at S_CHOICE+0 with no scroll offset of its own (unlike, say, the project
 * list's scroll_offset in app_pages_sound.c); this slides that window over our 10 items so every
 * one of them stays reachable by turning the encoder far enough. */
static uint8_t app_controller_clip_tools_window_start(uint8_t item_index)
{
    s61_assert(item_index < APP_CLIP_TOOLS_ITEM_COUNT);

    uint8_t max_start = (uint8_t)(APP_CLIP_TOOLS_ITEM_COUNT - APP_CLIP_TOOLS_VISIBLE_ROWS);
    if (item_index < APP_CLIP_TOOLS_VISIBLE_ROWS) {
        return 0u;
    }
    uint8_t start = (uint8_t)(item_index - (APP_CLIP_TOOLS_VISIBLE_ROWS - 1u));
    return (start > max_start) ? max_start : start;
}

static void app_controller_render_clip_tools_list(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t item_index = controller->clip_tools_item_index;
    uint8_t window_start = app_controller_clip_tools_window_start(item_index);
    for (uint8_t row = 0u; row < APP_CLIP_TOOLS_VISIBLE_ROWS; row++) {
        uint8_t item = (uint8_t)(window_start + row);
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), APP_CLIP_TOOLS_ITEMS[item]);
    }
    for (uint8_t row = APP_CLIP_TOOLS_VISIBLE_ROWS; row < APP_OPTION_CHOICES_MAX; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)(item_index - window_start));
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "SELECT");
    sink(sink_ctx, S_HINT, "Not sent to the MPC yet");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* docs/controls.md, "Clip tools": "Delete clip, Delete row - Ask first, and start on Keep it".
 * Modeled on the Setup page's own is_picking/pick_choice_index confirm shape
 * (app_controller_encoder_setup): this file has no pre-existing Remove-Track-style confirm to
 * reuse (that dialog lives on the MPC's own side, reached through generic popup forwarding). */
static void app_controller_render_clip_tools_confirm(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    static const char *const choices[2] = {"Keep it", "Delete"};
    for (uint8_t i = 0u; i < 2u; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), choices[i]);
    }
    for (uint8_t i = 2u; i < APP_OPTION_CHOICES_MAX; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "0");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(
        pick_buf, sizeof(pick_buf), "%u", (unsigned)controller->clip_tools_confirm_choice);
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, choices[controller->clip_tools_confirm_choice]);
    bool is_row = controller->clip_tools_item_index == APP_CLIP_TOOLS_ITEM_DELETE_ROW;
    sink(sink_ctx, S_HINT, is_row ? "Delete the whole row?" : "Delete this clip?");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "Not sent to the MPC yet");
}

static void app_controller_render_clip_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t offset = (uint8_t)(controller->current_track_index % APP_BANK_TRACK_COUNT);
    const app_track_slot_t *track = &controller->track_bank[offset];
    sink(sink_ctx, S_NAME, track->is_used ? track->name : "");
    sink(sink_ctx, S_TITLE, "Clip tools");
    sink(sink_ctx, S_POPUP, "Clip tools");
    sink(sink_ctx, S_OPTION, "");
    sink(sink_ctx, (uint16_t)(S_OPTION + 1u), "");
    char color_buf[APP_SLOT_TEXT_BYTES_MAX];
    if (track->has_color) {
        (void)snprintf(
            color_buf,
            sizeof(color_buf),
            "%02x%02x%02x",
            (unsigned)track->color_rgb[0],
            (unsigned)track->color_rgb[1],
            (unsigned)track->color_rgb[2]);
        sink(sink_ctx, S_COLOR, color_buf);
    } else {
        sink(sink_ctx, S_COLOR, "");
    }

    if (controller->clip_tools_confirming) {
        app_controller_render_clip_tools_confirm(controller, sink, sink_ctx);
    } else {
        app_controller_render_clip_tools_list(controller, sink, sink_ctx);
    }
}

/* Turn moves the marked line (or, while confirming a delete, toggles Keep it/Delete); push
 * either opens that confirm (destructive items) or closes the menu (everything else). See
 * APP_CLIP_TOOLS_ITEMS' comment: no item is sent to the MPC yet either way. */
static app_controller_status_t app_controller_encoder_clip_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed)
{
    s61_assert(controller != NULL);

    if (controller->clip_tools_confirming) {
        if (delta != 0) {
            controller->clip_tools_confirm_choice = app_controller_clamp_u8(
                (int32_t)controller->clip_tools_confirm_choice + (int32_t)delta, 1u);
        }
        if (pushed) {
            controller->clip_tools_confirming = false;
        }
        return APP_CONTROLLER_OK;
    }

    if (delta != 0) {
        controller->clip_tools_item_index = app_controller_clamp_u8(
            (int32_t)controller->clip_tools_item_index + (int32_t)delta,
            (uint8_t)(APP_CLIP_TOOLS_ITEM_COUNT - 1u));
    }
    if (pushed) {
        if (app_controller_clip_tools_item_is_destructive(controller->clip_tools_item_index)) {
            controller->clip_tools_confirming = true;
            controller->clip_tools_confirm_choice = 0u;
        } else if (controller->clip_tools_item_index == APP_CLIP_TOOLS_ITEM_PROJECT) {
            controller->tools_menu_requested = APP_TOOLS_MENU_PROJECT;
            controller->project_tools_item_index = 0u;
        } else {
            controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
        }
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Sequences", "Sequence tools": the full 11-line order (oracle commit
 * 8fe0bea3 inserted Copy bars/Transpose/Transpose notes/Tempo/Time signature into a pre-existing
 * 6-line menu, not as a standalone replacement). lua/mpc_adapter.lua's dispatch_sequence_rpc and
 * advance_sequence_action_job give each line its wire command. */
static const char *const APP_SEQUENCE_TOOLS_ITEMS[APP_SEQUENCE_TOOLS_ITEM_COUNT] = {
    "Name", "Copy to a new sequence", "Add to the song", "Double or half length",
    "Insert or delete bars", "Copy bars", "Transpose", "Transpose notes", "Tempo",
    "Time signature", "Clear"
};

enum {
    APP_SEQUENCE_TOOLS_ITEM_NAME = 0u,
    APP_SEQUENCE_TOOLS_ITEM_COPY_NEW = 1u,
    APP_SEQUENCE_TOOLS_ITEM_ADD_SONG = 2u,
    APP_SEQUENCE_TOOLS_ITEM_LENGTH = 3u,
    APP_SEQUENCE_TOOLS_ITEM_BARS = 4u,
    APP_SEQUENCE_TOOLS_ITEM_COPY_BARS = 5u,
    APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE = 6u,
    APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE_NOTES = 7u,
    APP_SEQUENCE_TOOLS_ITEM_TEMPO = 8u,
    APP_SEQUENCE_TOOLS_ITEM_TIME_SIGNATURE = 9u,
    APP_SEQUENCE_TOOLS_ITEM_CLEAR = 10u
};

/* lua/mpc_adapter.lua's RPC_OP_SEQUENCE_* (MSG_CMD_EFFECTS_RPC byte 0) and their arg_a codes.
 * Kept as a local enum, the same way app_pages_sound.h's APP_SOUND_RPC_OP_* ops are this file's
 * only other RPC ops. ACTION and ADD_TO_SONG are this agent's own addition, next free after the
 * three an earlier agent wired (WINDOW/TEMPO/TRANSPOSE). */
enum {
    APP_SEQUENCE_RPC_OP_WINDOW = 9u,
    APP_SEQUENCE_RPC_OP_TEMPO = 10u,
    APP_SEQUENCE_RPC_OP_TRANSPOSE = 11u,
    APP_SEQUENCE_RPC_OP_ACTION = 12u,
    APP_SEQUENCE_RPC_OP_ADD_TO_SONG = 13u
};

enum {
    APP_SEQUENCE_WINDOW_COPY_BARS = 0u,
    APP_SEQUENCE_WINDOW_TRANSPOSE_NOTES = 1u,
    APP_SEQUENCE_WINDOW_TIME_SIGNATURE = 2u,
    /* "Sequence Settings", the popup with the sequence's own name field (mpc-sdk api-reference.md
     * lists no currentSequence name getter/setter at all, so opening it for the player to type in
     * is the honest ceiling here, the same limit clip_tool_rename_row already flags for rows). */
    APP_SEQUENCE_WINDOW_NAME = 3u
};

enum {
    APP_SEQUENCE_TEMPO_OWN = 0u,
    APP_SEQUENCE_TEMPO_GLOBAL = 1u
};

/* RPC_OP_SEQUENCE_ACTION's arg_a: each one is a job (advance_sequence_action_job) that opens an
 * MPC popup and presses its own button by name (mpc.ui.popups.GetButtons/PushButton), never a
 * raw screen coordinate -- the only two items this agent found with no popup-button path at all
 * (Insert/delete bars' own bar-count and position fields) are left at the popup's own default. */
enum {
    APP_SEQUENCE_ACTION_COPY_NEW = 0u,
    APP_SEQUENCE_ACTION_DOUBLE_LENGTH = 1u,
    APP_SEQUENCE_ACTION_HALF_LENGTH = 2u,
    APP_SEQUENCE_ACTION_INSERT_BARS = 3u,
    APP_SEQUENCE_ACTION_DELETE_BARS = 4u,
    APP_SEQUENCE_ACTION_CLEAR_NOTES = 5u,
    APP_SEQUENCE_ACTION_CLEAR_ALL = 6u,
    /* Song Tools' own "Turn into one long sequence" (docs/controls.md, "Song"): the real
     * "Convert To Sequence" popup (mpc-sdk api-reference.md's "Mode and popup names") is just
     * another job-driven item for advance_sequence_action_job, so it reuses that job and
     * RPC_OP_SEQUENCE_ACTION wholesale instead of a Song-specific op. */
    APP_SEQUENCE_ACTION_CONVERT_SONG = 7u
};

/* The Insert/delete bars submenu's own 2 rows, and Clear's 3 (its first is the safe default). */
enum {
    APP_SEQUENCE_BARS_PICK_INSERT = 0u,
    APP_SEQUENCE_BARS_PICK_DELETE = 1u
};

enum {
    APP_SEQUENCE_CLEAR_PICK_KEEP_IT = 0u,
    APP_SEQUENCE_CLEAR_PICK_NOTES = 1u,
    APP_SEQUENCE_CLEAR_PICK_ALL = 2u
};

/* RPC_OP_SEQUENCE_TRANSPOSE's arg_a bias: -24..+24 semitones map to 0..48, so the submenu's
 * own index (0..48) already is arg_a, with this as both the bias and the default ("0") index. */
enum {
    APP_SEQUENCE_TRANSPOSE_STEPS_MAX = 24u
};

static bool app_controller_sequence_tools_item_opens_submenu(uint8_t item_index)
{
    return item_index == APP_SEQUENCE_TOOLS_ITEM_LENGTH ||
        item_index == APP_SEQUENCE_TOOLS_ITEM_BARS ||
        item_index == APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE ||
        item_index == APP_SEQUENCE_TOOLS_ITEM_TEMPO ||
        item_index == APP_SEQUENCE_TOOLS_ITEM_CLEAR;
}

/* Name/Copy bars/Transpose notes/Time signature each send RPC_OP_SEQUENCE_WINDOW straight away;
 * this is its arg_a (which MPC popup to open). Every other item never reaches here (it either
 * opens a submenu or sends a different op), so the default case is unreachable in practice but
 * still needs a value. */
static uint8_t app_controller_sequence_window_arg(uint8_t item_index)
{
    switch (item_index) {
    case APP_SEQUENCE_TOOLS_ITEM_NAME: return APP_SEQUENCE_WINDOW_NAME;
    case APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE_NOTES: return APP_SEQUENCE_WINDOW_TRANSPOSE_NOTES;
    case APP_SEQUENCE_TOOLS_ITEM_TIME_SIGNATURE: return APP_SEQUENCE_WINDOW_TIME_SIGNATURE;
    default: return APP_SEQUENCE_WINDOW_COPY_BARS;
    }
}

/* Each submenu-opening item's own row count (app_controller_sequence_tools_item_opens_submenu
 * lists exactly these five); the default case is unreachable for the same reason the window-arg
 * switch above gives one. */
static uint8_t app_controller_sequence_submenu_item_count(uint8_t item_index)
{
    switch (item_index) {
    case APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE: return APP_SEQUENCE_TRANSPOSE_ITEM_COUNT;
    case APP_SEQUENCE_TOOLS_ITEM_TEMPO: return APP_SEQUENCE_TEMPO_ITEM_COUNT;
    case APP_SEQUENCE_TOOLS_ITEM_BARS: return APP_SEQUENCE_BARS_ITEM_COUNT;
    case APP_SEQUENCE_TOOLS_ITEM_CLEAR: return APP_SEQUENCE_CLEAR_ITEM_COUNT;
    default: return APP_SEQUENCE_LENGTH_ITEM_COUNT;
    }
}

/* Which row a submenu opens on: Transpose starts at "0" semitones, Tempo at the sequence's own
 * tempo, Clear at "Keep it" (docs/controls.md: "starts on Keep it"); Length and Bars have no
 * documented default, so both start at their first row. */
static uint8_t app_controller_sequence_submenu_default_index(uint8_t item_index)
{
    switch (item_index) {
    case APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE: return APP_SEQUENCE_TRANSPOSE_STEPS_MAX;
    case APP_SEQUENCE_TOOLS_ITEM_TEMPO: return APP_SEQUENCE_TEMPO_OWN;
    case APP_SEQUENCE_TOOLS_ITEM_CLEAR: return APP_SEQUENCE_CLEAR_PICK_KEEP_IT;
    default: return 0u;
    }
}

/* Same sliding-window math as app_controller_clip_tools_window_start, generalized over the
 * item count so it also fits the Transpose (49) submenu below, not only this menu's own 11
 * top-level items. */
static uint8_t app_controller_tools_window_start(
    uint8_t item_index,
    uint8_t item_count,
    uint8_t visible_rows)
{
    s61_assert(item_index < item_count);

    if (item_count <= visible_rows) {
        return 0u;
    }
    uint8_t max_start = (uint8_t)(item_count - visible_rows);
    if (item_index < visible_rows) {
        return 0u;
    }
    uint8_t start = (uint8_t)(item_index - (visible_rows - 1u));
    return (start > max_start) ? max_start : start;
}

/* Baseline's own semitones() label (oracle commit 8fe0bea3, kompleteKontrolS61Controls.lua):
 * "0" at no shift, otherwise "+n"/"-n", with ", 1 octave" or ", 2 octaves" appended at the
 * +-12/+-24 marks. */
static void app_controller_format_sequence_transpose_label(
    int8_t steps,
    char *buf,
    size_t buf_size)
{
    s61_assert(buf != NULL);

    if (steps == 0) {
        (void)snprintf(buf, buf_size, "0");
        return;
    }
    int abs_steps = (steps < 0) ? -(int)steps : (int)steps;
    const char *octave_suffix = "";
    if (abs_steps == 12) {
        octave_suffix = ", 1 octave";
    } else if (abs_steps == 24) {
        octave_suffix = ", 2 octaves";
    }
    (void)snprintf(buf, buf_size, "%+d%s", (int)steps, octave_suffix);
}

/* Mirrors app_controller_render_clip_tools_list exactly, over this menu's own 11 items. */
static void app_controller_render_sequence_tools_list(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t item_index = controller->sequence_tools_item_index;
    uint8_t window_start = app_controller_tools_window_start(
        item_index, APP_SEQUENCE_TOOLS_ITEM_COUNT, APP_SEQUENCE_TOOLS_VISIBLE_ROWS);
    for (uint8_t row = 0u; row < APP_SEQUENCE_TOOLS_VISIBLE_ROWS; row++) {
        uint8_t item = (uint8_t)(window_start + row);
        const char *text =
            (item < APP_SEQUENCE_TOOLS_ITEM_COUNT) ? APP_SEQUENCE_TOOLS_ITEMS[item] : "";
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), text);
    }
    for (uint8_t row = APP_SEQUENCE_TOOLS_VISIBLE_ROWS; row < APP_OPTION_CHOICES_MAX; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)(item_index - window_start));
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "SELECT");
    sink(sink_ctx, S_HINT, "");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* docs/controls.md, "Sequence tools", "Transpose": "Play the whole sequence up to two octaves
 * higher or lower." Same window math as the top-level list, over 49 items instead of 5. Shared
 * by Sequence Tools and Arrange Tools (app_controller_render_arrange_tools_submenu): both menus'
 * own Transpose line opens this same list, so it takes the submenu index as a plain argument
 * instead of reading either menu's own controller field. */
static void app_controller_render_tools_transpose_list(
    uint8_t item_index,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(sink != NULL);

    uint8_t window_start = app_controller_tools_window_start(
        item_index, APP_SEQUENCE_TRANSPOSE_ITEM_COUNT, APP_SEQUENCE_TOOLS_VISIBLE_ROWS);
    for (uint8_t row = 0u; row < APP_SEQUENCE_TOOLS_VISIBLE_ROWS; row++) {
        uint8_t item = (uint8_t)(window_start + row);
        char label[APP_SLOT_TEXT_BYTES_MAX];
        app_controller_format_sequence_transpose_label(
            (int8_t)((int)item - (int)APP_SEQUENCE_TRANSPOSE_STEPS_MAX), label, sizeof(label));
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), label);
    }
    for (uint8_t row = APP_SEQUENCE_TOOLS_VISIBLE_ROWS; row < APP_OPTION_CHOICES_MAX; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)(item_index - window_start));
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "USE IT");
    sink(sink_ctx, S_HINT, "Up or down in semitones. The notes stay as they are.");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* docs/controls.md, "Sequence tools", "Tempo": "Let the sequence play at its own tempo or at
 * the global one." Only 2 items, so the window never slides; same slot shape regardless. Shared
 * with Arrange Tools' own Tempo line the same way app_controller_render_tools_transpose_list is. */
static void app_controller_render_tools_tempo_list(
    uint8_t submenu_index,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(sink != NULL);

    static const char *const choices[APP_SEQUENCE_TEMPO_ITEM_COUNT] = {
        "Its own tempo", "The global tempo"
    };
    for (uint8_t i = 0u; i < APP_SEQUENCE_TEMPO_ITEM_COUNT; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), choices[i]);
    }
    for (uint8_t i = APP_SEQUENCE_TEMPO_ITEM_COUNT; i < APP_OPTION_CHOICES_MAX; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)submenu_index);
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "USE IT");
    sink(sink_ctx, S_HINT, "Its own tempo only plays this sequence at it.");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* Shared shape for the three small, fixed submenus below (Length/Bars/Clear): a static choice
 * array, no sliding window (all fit in APP_OPTION_CHOICES_MAX), "USE IT" button, one hint line. */
static void app_controller_render_tools_fixed_submenu(
    uint8_t submenu_index,
    app_slot_sink_fn sink,
    void *sink_ctx,
    const char *const *choices,
    uint8_t choice_count,
    const char *hint)
{
    s61_assert(sink != NULL);
    s61_assert(choices != NULL);

    for (uint8_t i = 0u; i < choice_count; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), choices[i]);
    }
    for (uint8_t i = choice_count; i < APP_OPTION_CHOICES_MAX; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)submenu_index);
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "USE IT");
    sink(sink_ctx, S_HINT, hint);
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* docs/controls.md, "Sequence tools", "Double the length, Half the length": "Play the notes
 * twice, or drop the second half." */
static void app_controller_render_tools_length_list(
    uint8_t submenu_index, app_slot_sink_fn sink, void *sink_ctx)
{
    static const char *const choices[APP_SEQUENCE_LENGTH_ITEM_COUNT] = {
        "Double the length", "Half the length"
    };
    app_controller_render_tools_fixed_submenu(
        submenu_index, sink, sink_ctx, choices, APP_SEQUENCE_LENGTH_ITEM_COUNT,
        "The notes play twice, or the second half goes away.");
}

/* docs/controls.md, "Sequence tools", "Insert or delete bars": "Insert empty bars before the
 * playhead, or delete the bars of the loop; delete asks first" (the confirm is a separate state,
 * app_controller_render_tools_confirm). */
static void app_controller_render_tools_bars_list(
    uint8_t submenu_index, app_slot_sink_fn sink, void *sink_ctx)
{
    static const char *const choices[APP_SEQUENCE_BARS_ITEM_COUNT] = {
        "Insert bars", "Delete bars"
    };
    app_controller_render_tools_fixed_submenu(
        submenu_index, sink, sink_ctx, choices, APP_SEQUENCE_BARS_ITEM_COUNT,
        "Insert: before the playhead. Delete: the bars of the loop.");
}

/* docs/controls.md, "Sequence tools", "Clear": "Clear the notes, or everything. It asks first,
 * and starts on Keep it" -- here that is simply this list's own default row, not a second
 * confirm: picking "Keep it" just closes the menu (app_controller_encoder_sequence_tools_
 * submenu), same as Clear's own destructive items need no extra confirm once already a choice. */
static void app_controller_render_tools_clear_list(
    uint8_t submenu_index, app_slot_sink_fn sink, void *sink_ctx)
{
    static const char *const choices[APP_SEQUENCE_CLEAR_ITEM_COUNT] = {
        "Keep it", "Clear notes", "Clear everything"
    };
    app_controller_render_tools_fixed_submenu(
        submenu_index, sink, sink_ctx, choices, APP_SEQUENCE_CLEAR_ITEM_COUNT,
        "Clear everything also clears the name, length and tempo.");
}

/* Mirrors app_controller_render_clip_tools_confirm exactly (same 2-choice "Keep it"/"Delete"
 * shape, starting on "Keep it"), reached only from the Insert/delete bars submenu's own
 * "Delete bars" row. Shared with Arrange Tools' own Insert/delete bars confirm. */
static void app_controller_render_tools_confirm(
    uint8_t confirm_choice, app_slot_sink_fn sink, void *sink_ctx)
{
    s61_assert(sink != NULL);

    static const char *const choices[2] = {"Keep it", "Delete"};
    for (uint8_t i = 0u; i < 2u; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), choices[i]);
    }
    for (uint8_t i = 2u; i < APP_OPTION_CHOICES_MAX; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "0");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)confirm_choice);
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, choices[confirm_choice]);
    sink(sink_ctx, S_HINT, "Delete the bars of the loop?");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* Picks whichever of the five submenus app_controller_sequence_tools_item_opens_submenu lists
 * is open, keyed by the same sequence_tools_item_index the top-level list left behind. */
static void app_controller_render_sequence_tools_submenu(
    const app_controller_t *controller, app_slot_sink_fn sink, void *sink_ctx)
{
    uint8_t submenu_index = controller->sequence_tools_submenu_index;
    switch (controller->sequence_tools_item_index) {
    case APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE:
        app_controller_render_tools_transpose_list(submenu_index, sink, sink_ctx);
        return;
    case APP_SEQUENCE_TOOLS_ITEM_TEMPO:
        app_controller_render_tools_tempo_list(submenu_index, sink, sink_ctx);
        return;
    case APP_SEQUENCE_TOOLS_ITEM_LENGTH:
        app_controller_render_tools_length_list(submenu_index, sink, sink_ctx);
        return;
    case APP_SEQUENCE_TOOLS_ITEM_BARS:
        app_controller_render_tools_bars_list(submenu_index, sink, sink_ctx);
        return;
    default:
        app_controller_render_tools_clear_list(submenu_index, sink, sink_ctx);
        return;
    }
}

/* Mirrors app_controller_render_clip_tools: same S_NAME/S_TITLE/S_POPUP/S_COLOR shape, with
 * no track to name (this menu is not track-scoped), and the submenu/confirming flags picking
 * the list the same way clip_tools_confirming picks its confirm dialog. */
static void app_controller_render_sequence_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_NAME, "");
    sink(sink_ctx, S_TITLE, "Sequence tools");
    sink(sink_ctx, S_POPUP, "Sequence tools");
    sink(sink_ctx, S_OPTION, "");
    sink(sink_ctx, (uint16_t)(S_OPTION + 1u), "");
    sink(sink_ctx, S_COLOR, "");

    if (controller->sequence_tools_confirming) {
        app_controller_render_tools_confirm(
            controller->sequence_tools_confirm_choice, sink, sink_ctx);
    } else if (!controller->sequence_tools_in_submenu) {
        app_controller_render_sequence_tools_list(controller, sink, sink_ctx);
    } else {
        app_controller_render_sequence_tools_submenu(controller, sink, sink_ctx);
    }
}

/* The Insert/delete bars submenu's own "Delete bars" row (index APP_SEQUENCE_BARS_PICK_DELETE)
 * needs a confirm first; every other submenu row sends its RPC straight away. Shared by both
 * callers below so the op/arg_a mapping lives in exactly one place. */
static app_controller_status_t app_controller_send_sequence_submenu_rpc(
    transport_t *transport, uint8_t item, uint8_t pick)
{
    switch (item) {
    case APP_SEQUENCE_TOOLS_ITEM_TRANSPOSE:
        return app_controller_send_effects_rpc(transport, APP_SEQUENCE_RPC_OP_TRANSPOSE, pick, 0u);
    case APP_SEQUENCE_TOOLS_ITEM_TEMPO:
        return app_controller_send_effects_rpc(transport, APP_SEQUENCE_RPC_OP_TEMPO, pick, 0u);
    case APP_SEQUENCE_TOOLS_ITEM_LENGTH: {
        uint8_t arg_a = (pick == 0u)
            ? APP_SEQUENCE_ACTION_DOUBLE_LENGTH
            : APP_SEQUENCE_ACTION_HALF_LENGTH;
        return app_controller_send_effects_rpc(transport, APP_SEQUENCE_RPC_OP_ACTION, arg_a, 0u);
    }
    case APP_SEQUENCE_TOOLS_ITEM_BARS:
        /* pick == APP_SEQUENCE_BARS_PICK_DELETE never reaches here: the caller diverts it to
         * the confirm instead. */
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_INSERT_BARS, 0u);
    default: {
        uint8_t arg_a = (pick == APP_SEQUENCE_CLEAR_PICK_NOTES)
            ? APP_SEQUENCE_ACTION_CLEAR_NOTES
            : APP_SEQUENCE_ACTION_CLEAR_ALL;
        return app_controller_send_effects_rpc(transport, APP_SEQUENCE_RPC_OP_ACTION, arg_a, 0u);
    }
    }
}

/* Turn scrolls whichever of the five submenus is showing; push either diverts to the bars
 * confirm, closes the menu with nothing sent ("Keep it" on both Bars and Clear), or sends the
 * picked row's RPC and closes the menu. */
static app_controller_status_t app_controller_encoder_sequence_tools_submenu(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    uint8_t item = controller->sequence_tools_item_index;
    uint8_t item_count = app_controller_sequence_submenu_item_count(item);
    if (delta != 0) {
        controller->sequence_tools_submenu_index = app_controller_clamp_u8(
            (int32_t)controller->sequence_tools_submenu_index + (int32_t)delta,
            (uint8_t)(item_count - 1u));
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    uint8_t pick = controller->sequence_tools_submenu_index;
    if (item == APP_SEQUENCE_TOOLS_ITEM_BARS && pick == APP_SEQUENCE_BARS_PICK_DELETE) {
        controller->sequence_tools_confirming = true;
        controller->sequence_tools_confirm_choice = 0u;
        return APP_CONTROLLER_OK;
    }
    if (item == APP_SEQUENCE_TOOLS_ITEM_CLEAR && pick == APP_SEQUENCE_CLEAR_PICK_KEEP_IT) {
        controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
        controller->sequence_tools_in_submenu = false;
        return APP_CONTROLLER_OK;
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    controller->sequence_tools_in_submenu = false;
    return app_controller_send_sequence_submenu_rpc(transport, item, pick);
}

/* Reached only while sequence_tools_confirming is set (the Insert/delete bars submenu's own
 * "Delete bars" row); mirrors app_controller_encoder_clip_tools' confirm branch exactly. */
static app_controller_status_t app_controller_encoder_sequence_tools_confirm(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (delta != 0) {
        controller->sequence_tools_confirm_choice = app_controller_clamp_u8(
            (int32_t)controller->sequence_tools_confirm_choice + (int32_t)delta, 1u);
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    controller->sequence_tools_confirming = false;
    if (controller->sequence_tools_confirm_choice == 0u) {
        return APP_CONTROLLER_OK; /* Keep it: back to the Insert/delete bars submenu */
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    controller->sequence_tools_in_submenu = false;
    return app_controller_send_effects_rpc(
        transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_DELETE_BARS, 0u);
}

/* Turn scrolls whichever list is showing (top-level, a submenu, or the bars confirm); push on a
 * top-level item either opens its submenu (Length/Bars/Transpose/Tempo/Clear) or sends its RPC
 * straight away (Name/Copy to a new sequence/Add to the song/Copy bars/Transpose notes/Time
 * signature) and closes the menu. */
static app_controller_status_t app_controller_encoder_sequence_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->sequence_tools_confirming) {
        return app_controller_encoder_sequence_tools_confirm(controller, delta, pushed, transport);
    }
    if (controller->sequence_tools_in_submenu) {
        return app_controller_encoder_sequence_tools_submenu(controller, delta, pushed, transport);
    }

    if (delta != 0) {
        controller->sequence_tools_item_index = app_controller_clamp_u8(
            (int32_t)controller->sequence_tools_item_index + (int32_t)delta,
            (uint8_t)(APP_SEQUENCE_TOOLS_ITEM_COUNT - 1u));
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    uint8_t item = controller->sequence_tools_item_index;
    if (app_controller_sequence_tools_item_opens_submenu(item)) {
        controller->sequence_tools_in_submenu = true;
        controller->sequence_tools_submenu_index = app_controller_sequence_submenu_default_index(item);
        return APP_CONTROLLER_OK;
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    if (item == APP_SEQUENCE_TOOLS_ITEM_COPY_NEW) {
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_COPY_NEW, 0u);
    }
    if (item == APP_SEQUENCE_TOOLS_ITEM_ADD_SONG) {
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ADD_TO_SONG, controller->arrange.active_sequence_index, 0u);
    }
    return app_controller_send_effects_rpc(
        transport, APP_SEQUENCE_RPC_OP_WINDOW, app_controller_sequence_window_arg(item), 0u);
}

/* docs/controls.md, "Arrange", "Arrange tools": the menu's full 8-line order -- the same
 * sequence-edit actions as Sequence Tools, minus Name, Add to the song, and Transpose notes
 * (none of which the "Arrange tools" line mentions), in the order that line gives them, plus the
 * same "Project" line Clip Tools adds (docs/controls.md, "Projects": "pick Project in the clip
 * or arrange tools"). Every RPC op and arg_a code below is the exact one Sequence Tools already
 * sends (APP_SEQUENCE_RPC_OP_*, APP_SEQUENCE_WINDOW_*, APP_SEQUENCE_ACTION_*): both menus act on
 * the same mpc.currentSequence and the same real "Sequence Edit ..." popups, so the wire command
 * is identical (mpc-sdk's api-reference.md lists no separate "the arrangement" object to act on
 * instead). The one difference lua/mpc_adapter.lua needs is arg_b, sent as APP_ARRANGE_RPC_ARG_B
 * (1) here instead of Sequence Tools' 0, so it knows to show the MPC's Next Sequence screen
 * first and return to Arrange afterward (docs/controls.md: "The MPC shows its Next Sequence
 * screen meanwhile and comes back at the end"). */
static const char *const APP_ARRANGE_TOOLS_ITEMS[APP_ARRANGE_TOOLS_ITEM_COUNT] = {
    "Insert or delete bars", "Copy bars", "Double or half length", "Transpose", "Tempo",
    "Time signature", "Copy the arrangement to a new sequence", "Clear", "Project"
};

enum {
    APP_ARRANGE_TOOLS_ITEM_BARS = 0u,
    APP_ARRANGE_TOOLS_ITEM_COPY_BARS = 1u,
    APP_ARRANGE_TOOLS_ITEM_LENGTH = 2u,
    APP_ARRANGE_TOOLS_ITEM_TRANSPOSE = 3u,
    APP_ARRANGE_TOOLS_ITEM_TEMPO = 4u,
    APP_ARRANGE_TOOLS_ITEM_TIME_SIGNATURE = 5u,
    APP_ARRANGE_TOOLS_ITEM_COPY_NEW = 6u,
    APP_ARRANGE_TOOLS_ITEM_CLEAR = 7u,
    APP_ARRANGE_TOOLS_ITEM_PROJECT = 8u
};

/* Sent as every Arrange Tools RPC's arg_b, in place of Sequence Tools' 0 (see the comment on
 * APP_ARRANGE_TOOLS_ITEMS above). */
enum {
    APP_ARRANGE_RPC_ARG_B = 1u
};

static bool app_controller_arrange_tools_item_opens_submenu(uint8_t item_index)
{
    return item_index == APP_ARRANGE_TOOLS_ITEM_LENGTH ||
        item_index == APP_ARRANGE_TOOLS_ITEM_BARS ||
        item_index == APP_ARRANGE_TOOLS_ITEM_TRANSPOSE ||
        item_index == APP_ARRANGE_TOOLS_ITEM_TEMPO ||
        item_index == APP_ARRANGE_TOOLS_ITEM_CLEAR;
}

/* Copy bars/Time signature send RPC_OP_SEQUENCE_WINDOW straight away; this is its arg_a. Every
 * other item either opens a submenu or sends a different op, so the default case is unreachable
 * in practice (mirrors app_controller_sequence_window_arg). */
static uint8_t app_controller_arrange_window_arg(uint8_t item_index)
{
    return (item_index == APP_ARRANGE_TOOLS_ITEM_TIME_SIGNATURE)
        ? APP_SEQUENCE_WINDOW_TIME_SIGNATURE
        : APP_SEQUENCE_WINDOW_COPY_BARS;
}

/* Mirrors app_controller_sequence_submenu_item_count, keyed by this menu's own item enum. */
static uint8_t app_controller_arrange_submenu_item_count(uint8_t item_index)
{
    switch (item_index) {
    case APP_ARRANGE_TOOLS_ITEM_TRANSPOSE: return APP_SEQUENCE_TRANSPOSE_ITEM_COUNT;
    case APP_ARRANGE_TOOLS_ITEM_TEMPO: return APP_SEQUENCE_TEMPO_ITEM_COUNT;
    case APP_ARRANGE_TOOLS_ITEM_BARS: return APP_SEQUENCE_BARS_ITEM_COUNT;
    case APP_ARRANGE_TOOLS_ITEM_CLEAR: return APP_SEQUENCE_CLEAR_ITEM_COUNT;
    default: return APP_SEQUENCE_LENGTH_ITEM_COUNT;
    }
}

/* Mirrors app_controller_sequence_submenu_default_index, keyed by this menu's own item enum. */
static uint8_t app_controller_arrange_submenu_default_index(uint8_t item_index)
{
    switch (item_index) {
    case APP_ARRANGE_TOOLS_ITEM_TRANSPOSE: return APP_SEQUENCE_TRANSPOSE_STEPS_MAX;
    case APP_ARRANGE_TOOLS_ITEM_TEMPO: return APP_SEQUENCE_TEMPO_OWN;
    case APP_ARRANGE_TOOLS_ITEM_CLEAR: return APP_SEQUENCE_CLEAR_PICK_KEEP_IT;
    default: return 0u;
    }
}

/* Mirrors app_controller_render_sequence_tools_list exactly, over this menu's own 8 items. */
static void app_controller_render_arrange_tools_list(
    const app_controller_t *controller, app_slot_sink_fn sink, void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t item_index = controller->arrange_tools_item_index;
    uint8_t window_start = app_controller_tools_window_start(
        item_index, APP_ARRANGE_TOOLS_ITEM_COUNT, APP_ARRANGE_TOOLS_VISIBLE_ROWS);
    for (uint8_t row = 0u; row < APP_ARRANGE_TOOLS_VISIBLE_ROWS; row++) {
        uint8_t item = (uint8_t)(window_start + row);
        const char *text =
            (item < APP_ARRANGE_TOOLS_ITEM_COUNT) ? APP_ARRANGE_TOOLS_ITEMS[item] : "";
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), text);
    }
    for (uint8_t row = APP_ARRANGE_TOOLS_VISIBLE_ROWS; row < APP_OPTION_CHOICES_MAX; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)(item_index - window_start));
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "SELECT");
    sink(sink_ctx, S_HINT, "");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* Picks whichever of the five submenus app_controller_arrange_tools_item_opens_submenu lists is
 * open, keyed by the same arrange_tools_item_index the top-level list left behind. Mirrors
 * app_controller_render_sequence_tools_submenu, over the same shared render_tools_* helpers. */
static void app_controller_render_arrange_tools_submenu(
    const app_controller_t *controller, app_slot_sink_fn sink, void *sink_ctx)
{
    uint8_t submenu_index = controller->arrange_tools_submenu_index;
    switch (controller->arrange_tools_item_index) {
    case APP_ARRANGE_TOOLS_ITEM_TRANSPOSE:
        app_controller_render_tools_transpose_list(submenu_index, sink, sink_ctx);
        return;
    case APP_ARRANGE_TOOLS_ITEM_TEMPO:
        app_controller_render_tools_tempo_list(submenu_index, sink, sink_ctx);
        return;
    case APP_ARRANGE_TOOLS_ITEM_LENGTH:
        app_controller_render_tools_length_list(submenu_index, sink, sink_ctx);
        return;
    case APP_ARRANGE_TOOLS_ITEM_BARS:
        app_controller_render_tools_bars_list(submenu_index, sink, sink_ctx);
        return;
    default:
        app_controller_render_tools_clear_list(submenu_index, sink, sink_ctx);
        return;
    }
}

/* Mirrors app_controller_render_sequence_tools's own S_NAME/S_TITLE/S_POPUP/S_COLOR shape. */
static void app_controller_render_arrange_tools(
    const app_controller_t *controller, app_slot_sink_fn sink, void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_NAME, "");
    sink(sink_ctx, S_TITLE, "Arrange tools");
    sink(sink_ctx, S_POPUP, "Arrange tools");
    sink(sink_ctx, S_OPTION, "");
    sink(sink_ctx, (uint16_t)(S_OPTION + 1u), "");
    sink(sink_ctx, S_COLOR, "");

    if (controller->arrange_tools_confirming) {
        app_controller_render_tools_confirm(
            controller->arrange_tools_confirm_choice, sink, sink_ctx);
    } else if (!controller->arrange_tools_in_submenu) {
        app_controller_render_arrange_tools_list(controller, sink, sink_ctx);
    } else {
        app_controller_render_arrange_tools_submenu(controller, sink, sink_ctx);
    }
}

/* Mirrors app_controller_send_sequence_submenu_rpc exactly, keyed by this menu's own item enum
 * and always arg_b = APP_ARRANGE_RPC_ARG_B (see the comment on APP_ARRANGE_TOOLS_ITEMS). */
static app_controller_status_t app_controller_send_arrange_submenu_rpc(
    transport_t *transport, uint8_t item, uint8_t pick)
{
    switch (item) {
    case APP_ARRANGE_TOOLS_ITEM_TRANSPOSE:
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_TRANSPOSE, pick, APP_ARRANGE_RPC_ARG_B);
    case APP_ARRANGE_TOOLS_ITEM_TEMPO:
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_TEMPO, pick, APP_ARRANGE_RPC_ARG_B);
    case APP_ARRANGE_TOOLS_ITEM_LENGTH: {
        uint8_t arg_a = (pick == 0u)
            ? APP_SEQUENCE_ACTION_DOUBLE_LENGTH
            : APP_SEQUENCE_ACTION_HALF_LENGTH;
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, arg_a, APP_ARRANGE_RPC_ARG_B);
    }
    case APP_ARRANGE_TOOLS_ITEM_BARS:
        /* pick == APP_SEQUENCE_BARS_PICK_DELETE never reaches here: the caller diverts it to
         * the confirm instead. */
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_INSERT_BARS,
            APP_ARRANGE_RPC_ARG_B);
    default: {
        uint8_t arg_a = (pick == APP_SEQUENCE_CLEAR_PICK_NOTES)
            ? APP_SEQUENCE_ACTION_CLEAR_NOTES
            : APP_SEQUENCE_ACTION_CLEAR_ALL;
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, arg_a, APP_ARRANGE_RPC_ARG_B);
    }
    }
}

/* Mirrors app_controller_encoder_sequence_tools_submenu exactly, over arrange_tools_* fields. */
static app_controller_status_t app_controller_encoder_arrange_tools_submenu(
    app_controller_t *controller, int8_t delta, bool pushed, transport_t *transport)
{
    s61_assert(controller != NULL);

    uint8_t item = controller->arrange_tools_item_index;
    uint8_t item_count = app_controller_arrange_submenu_item_count(item);
    if (delta != 0) {
        controller->arrange_tools_submenu_index = app_controller_clamp_u8(
            (int32_t)controller->arrange_tools_submenu_index + (int32_t)delta,
            (uint8_t)(item_count - 1u));
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    uint8_t pick = controller->arrange_tools_submenu_index;
    if (item == APP_ARRANGE_TOOLS_ITEM_BARS && pick == APP_SEQUENCE_BARS_PICK_DELETE) {
        controller->arrange_tools_confirming = true;
        controller->arrange_tools_confirm_choice = 0u;
        return APP_CONTROLLER_OK;
    }
    if (item == APP_ARRANGE_TOOLS_ITEM_CLEAR && pick == APP_SEQUENCE_CLEAR_PICK_KEEP_IT) {
        controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
        controller->arrange_tools_in_submenu = false;
        return APP_CONTROLLER_OK;
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    controller->arrange_tools_in_submenu = false;
    return app_controller_send_arrange_submenu_rpc(transport, item, pick);
}

/* Mirrors app_controller_encoder_sequence_tools_confirm exactly, over arrange_tools_* fields. */
static app_controller_status_t app_controller_encoder_arrange_tools_confirm(
    app_controller_t *controller, int8_t delta, bool pushed, transport_t *transport)
{
    s61_assert(controller != NULL);

    if (delta != 0) {
        controller->arrange_tools_confirm_choice = app_controller_clamp_u8(
            (int32_t)controller->arrange_tools_confirm_choice + (int32_t)delta, 1u);
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    controller->arrange_tools_confirming = false;
    if (controller->arrange_tools_confirm_choice == 0u) {
        return APP_CONTROLLER_OK; /* Keep it: back to the Insert/delete bars submenu */
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    controller->arrange_tools_in_submenu = false;
    return app_controller_send_effects_rpc(
        transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_DELETE_BARS,
        APP_ARRANGE_RPC_ARG_B);
}

/* Mirrors app_controller_encoder_sequence_tools exactly, over arrange_tools_* fields and this
 * menu's own 8-item order; Copy bars/Time signature send RPC_OP_SEQUENCE_WINDOW straight away,
 * and Copy the arrangement to a new sequence sends RPC_OP_SEQUENCE_ACTION's COPY_NEW arg_a --
 * the exact one Sequence Tools' own "Copy to a new sequence" line sends (docs/controls.md,
 * "Arrange tools": "copy the arrangement to a new sequence" is that same action, reused). */
static app_controller_status_t app_controller_encoder_arrange_tools(
    app_controller_t *controller, int8_t delta, bool pushed, transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->arrange_tools_confirming) {
        return app_controller_encoder_arrange_tools_confirm(controller, delta, pushed, transport);
    }
    if (controller->arrange_tools_in_submenu) {
        return app_controller_encoder_arrange_tools_submenu(controller, delta, pushed, transport);
    }

    if (delta != 0) {
        controller->arrange_tools_item_index = app_controller_clamp_u8(
            (int32_t)controller->arrange_tools_item_index + (int32_t)delta,
            (uint8_t)(APP_ARRANGE_TOOLS_ITEM_COUNT - 1u));
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    uint8_t item = controller->arrange_tools_item_index;
    if (app_controller_arrange_tools_item_opens_submenu(item)) {
        controller->arrange_tools_in_submenu = true;
        controller->arrange_tools_submenu_index = app_controller_arrange_submenu_default_index(item);
        return APP_CONTROLLER_OK;
    }
    if (item == APP_ARRANGE_TOOLS_ITEM_PROJECT) {
        controller->tools_menu_requested = APP_TOOLS_MENU_PROJECT;
        controller->project_tools_item_index = 0u;
        return APP_CONTROLLER_OK;
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    if (item == APP_ARRANGE_TOOLS_ITEM_COPY_NEW) {
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_COPY_NEW,
            APP_ARRANGE_RPC_ARG_B);
    }
    return app_controller_send_effects_rpc(
        transport, APP_SEQUENCE_RPC_OP_WINDOW, app_controller_arrange_window_arg(item),
        APP_ARRANGE_RPC_ARG_B);
}

/* docs/controls.md, "Projects", "Project tools": the menu's full 5-line order. Reached by
 * Shift+Clear outside the clip, arrange, sequence, and song pages (app_controller_tools_menu_
 * for_page's default case), or from the "Project" line Clip Tools/Arrange Tools now add. Three
 * lines reuse the existing Project Selector flow (app_pages_sound.c) an earlier agent already
 * built for the power-on project list; "Notes and automation" is a plain local page switch to
 * the Notes page an earlier agent already built (app_pages_arrange.h's APP_ARRANGE_PAGE_NOTES);
 * only "Export mix" needs a new wire command (APP_PROJECT_RPC_OP_EXPORT_MIX). */
static const char *const APP_PROJECT_TOOLS_ITEMS[APP_PROJECT_TOOLS_ITEM_COUNT] = {
    "Save new version", "Open a project", "New project", "Export mix", "Notes and automation"
};

enum {
    APP_PROJECT_TOOLS_ITEM_SAVE_VERSION = 0u,
    APP_PROJECT_TOOLS_ITEM_OPEN = 1u,
    APP_PROJECT_TOOLS_ITEM_NEW = 2u,
    APP_PROJECT_TOOLS_ITEM_EXPORT_MIX = 3u,
    APP_PROJECT_TOOLS_ITEM_NOTES = 4u
};

/* lua/mpc_adapter.lua's RPC_OP_EXPORT_MIX (MSG_CMD_EFFECTS_RPC byte 0): next free op after
 * Sequence/Arrange Tools' own 9-13 (see APP_SEQUENCE_RPC_OP_* above). "Export mix" is the only
 * one of Project Tools' five lines needing a new wire command; it opens the MPC's own "Audio
 * Mixdown Export" popup (mpc-sdk api-reference.md, "Mode and popup names") the exact "just open
 * a popup" way RPC_OP_SEQUENCE_WINDOW already does, so it needs no job either. */
enum {
    APP_PROJECT_RPC_OP_EXPORT_MIX = 14u
};

/* Mirrors app_controller_render_sequence_tools_list/app_controller_render_clip_tools_list, over
 * this menu's own 5 items; the window never slides (5 < APP_PROJECT_TOOLS_VISIBLE_ROWS). */
static void app_controller_render_project_tools_list(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t item_index = controller->project_tools_item_index;
    uint8_t window_start = app_controller_tools_window_start(
        item_index, APP_PROJECT_TOOLS_ITEM_COUNT, APP_PROJECT_TOOLS_VISIBLE_ROWS);
    for (uint8_t row = 0u; row < APP_PROJECT_TOOLS_VISIBLE_ROWS; row++) {
        uint8_t item = (uint8_t)(window_start + row);
        const char *text =
            (item < APP_PROJECT_TOOLS_ITEM_COUNT) ? APP_PROJECT_TOOLS_ITEMS[item] : "";
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), text);
    }
    for (uint8_t row = APP_PROJECT_TOOLS_VISIBLE_ROWS; row < APP_OPTION_CHOICES_MAX; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)(item_index - window_start));
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "SELECT");
    sink(sink_ctx, S_HINT, "");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* Mirrors app_controller_render_sequence_tools: same S_NAME/S_TITLE/S_POPUP/S_COLOR shape, with
 * no track to name (this menu is not track-scoped) and no submenu/confirm sub-state of its own
 * (every line either acts at once or hands off to another page's own flow). */
static void app_controller_render_project_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_NAME, "");
    sink(sink_ctx, S_TITLE, "Project tools");
    sink(sink_ctx, S_POPUP, "Project tools");
    sink(sink_ctx, S_OPTION, "");
    sink(sink_ctx, (uint16_t)(S_OPTION + 1u), "");
    sink(sink_ctx, S_COLOR, "");
    app_controller_render_project_tools_list(controller, sink, sink_ctx);
}

/* Picks the line's own transition and closes the menu first, the same order every other tools
 * menu's one-shot items use. "Open a project"/"New project" switch to the existing Project
 * Selector's own main list/APP_PROJECT_VIEW_CONFIRM_NEW state (app_pages_sound.c); that page
 * owns its own confirm/browse UI from there on, same as picking it from the power-on list does. */
static app_controller_status_t app_controller_activate_project_tools_item(
    app_controller_t *controller,
    uint8_t item_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    switch (item_index) {
    case APP_PROJECT_TOOLS_ITEM_SAVE_VERSION:
        return app_controller_send_effects_rpc(transport, APP_SOUND_RPC_OP_SAVE_VERSION, 0u, 0u);
    case APP_PROJECT_TOOLS_ITEM_OPEN:
        controller->active_page = APP_PAGE_SOUND;
        app_pages_sound_open_projects(&controller->sound);
        return APP_CONTROLLER_OK;
    case APP_PROJECT_TOOLS_ITEM_NEW:
        controller->active_page = APP_PAGE_SOUND;
        (void)app_pages_sound_set_project_view(&controller->sound, APP_PROJECT_VIEW_CONFIRM_NEW);
        return APP_CONTROLLER_OK;
    case APP_PROJECT_TOOLS_ITEM_EXPORT_MIX:
        return app_controller_send_effects_rpc(transport, APP_PROJECT_RPC_OP_EXPORT_MIX, 0u, 0u);
    default: /* APP_PROJECT_TOOLS_ITEM_NOTES */
        controller->active_page = APP_PAGE_ARRANGE;
        (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_NOTES);
        return APP_CONTROLLER_OK;
    }
}

/* Turn moves the marked line; push activates it (app_controller_activate_project_tools_item).
 * No submenu and no confirm of this menu's own: Export mix/Save new version/Notes and automation
 * act at once, and Open a project/New project hand off to a page that owns its own confirm. */
static app_controller_status_t app_controller_encoder_project_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (delta != 0) {
        controller->project_tools_item_index = app_controller_clamp_u8(
            (int32_t)controller->project_tools_item_index + (int32_t)delta,
            (uint8_t)(APP_PROJECT_TOOLS_ITEM_COUNT - 1u));
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    return app_controller_activate_project_tools_item(
        controller, controller->project_tools_item_index, transport);
}

/* docs/controls.md, "Song", "Song tools": "play from the step, copy it, or remove it. They also
 * name, export, or clear the song, and turn it into one long sequence." Reached by Shift+Clear
 * on the Song page (app_controller_tools_menu_for_page's APP_ARRANGE_PAGE_SONG case).
 *
 * "Remove the step" and "Clear" (once confirmed) are each one real, single-call mpc.song
 * function (DeleteStep/Clear); "Turn into one long sequence" reuses RPC_OP_SEQUENCE_ACTION's
 * existing job wholesale (APP_SEQUENCE_ACTION_CONVERT_SONG, above) to open the real "Convert To
 * Sequence" popup and press its own button, the same job-driven shape every other item with no
 * direct script API already uses. "Export" reuses Project Tools' own APP_PROJECT_RPC_OP_EXPORT_
 * MIX straight: mpc-sdk's popup-names list has only the one "Audio Mixdown Export" popup, no
 * separate Song-specific export popup. "Play from the step" sends no RPC at all: it synthesizes
 * a tap of the real Play button, the same as app_controller_on_button's page-switch taps -- the
 * MPC's own Song mode is already active whenever this menu is reachable (app_controller_on_mpc_
 * mode mirrors it into this same page), so its own engine already knows where to play from.
 *
 * "Copy the step" is the one line needing a real API (mpc.song.InsertStep(stepIndex,
 * sequenceIndex, repeats)) with three arguments; MSG_CMD_EFFECTS_RPC's 3-byte payload (op plus
 * two args) has room for only two, so it stages the sequence/repeats pair in one RPC and commits
 * the insert position in a second, sent back to back the same way a synthesized tap sends press
 * then release.
 *
 * "Name the song" is the one line with no wire command of any kind. mpc.song.SetName(name) is a
 * real, single-call setter, but nothing in this script can produce the string it needs: no
 * on-controller text entry exists anywhere yet in this codebase (Clip Tools' own Name line sends
 * nothing yet either), and mpc-sdk's popup-names list has no Song-specific naming popup the way
 * Sequence Tools' own Name line has "Sequence Settings". APP_SONG_RPC_OP_NAME still exists so a
 * later agent wiring real text entry has somewhere to send it, the same honest gap clip_tool_
 * rename_row already flags for clip rows rather than guessing a popup or screen coordinate. */
static const char *const APP_SONG_TOOLS_ITEMS[APP_SONG_TOOLS_ITEM_COUNT] = {
    "Play from the step", "Copy the step", "Remove the step", "Name the song", "Export",
    "Clear", "Turn into one long sequence"
};

enum {
    APP_SONG_TOOLS_ITEM_PLAY = 0u,
    APP_SONG_TOOLS_ITEM_COPY = 1u,
    APP_SONG_TOOLS_ITEM_REMOVE = 2u,
    APP_SONG_TOOLS_ITEM_NAME = 3u,
    APP_SONG_TOOLS_ITEM_EXPORT = 4u,
    APP_SONG_TOOLS_ITEM_CLEAR = 5u,
    APP_SONG_TOOLS_ITEM_FLATTEN = 6u
};

/* lua/mpc_adapter.lua's RPC_OP_SONG_* (MSG_CMD_EFFECTS_RPC byte 0): next free ops after Project
 * Tools' own 14. STEP_STAGE/STEP_COPY split "Copy the step" across two messages (see the comment
 * above); STEP_REMOVE and CLEAR each carry one real mpc.song call's only argument; NAME carries
 * no data at all yet (see the same comment). */
enum {
    APP_SONG_RPC_OP_STEP_STAGE = 15u,
    APP_SONG_RPC_OP_STEP_COPY = 16u,
    APP_SONG_RPC_OP_STEP_REMOVE = 17u,
    APP_SONG_RPC_OP_NAME = 18u,
    APP_SONG_RPC_OP_CLEAR = 19u
};

/* Mirrors app_controller_render_project_tools_list exactly, over this menu's own 7 items; the
 * window never slides (7 == APP_SONG_TOOLS_VISIBLE_ROWS). */
static void app_controller_render_song_tools_list(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t item_index = controller->song_tools_item_index;
    uint8_t window_start = app_controller_tools_window_start(
        item_index, APP_SONG_TOOLS_ITEM_COUNT, APP_SONG_TOOLS_VISIBLE_ROWS);
    for (uint8_t row = 0u; row < APP_SONG_TOOLS_VISIBLE_ROWS; row++) {
        uint8_t item = (uint8_t)(window_start + row);
        const char *text =
            (item < APP_SONG_TOOLS_ITEM_COUNT) ? APP_SONG_TOOLS_ITEMS[item] : "";
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), text);
    }
    for (uint8_t row = APP_SONG_TOOLS_VISIBLE_ROWS; row < APP_OPTION_CHOICES_MAX; row++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + row), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)(item_index - window_start));
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, "SELECT");
    sink(sink_ctx, S_HINT, "");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* Mirrors app_controller_render_tools_confirm's own 2-choice, "Keep it"-first shape (docs/
 * controls.md, "Song": "clear the song... starts on Keep it"), with "Clear" instead of "Delete"
 * as the second choice. */
static void app_controller_render_song_tools_confirm(
    uint8_t confirm_choice, app_slot_sink_fn sink, void *sink_ctx)
{
    s61_assert(sink != NULL);

    static const char *const choices[2] = {"Keep it", "Clear"};
    for (uint8_t i = 0u; i < 2u; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), choices[i]);
    }
    for (uint8_t i = 2u; i < APP_OPTION_CHOICES_MAX; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
    }
    sink(sink_ctx, S_CHOICE_NOW, "0");
    char pick_buf[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(pick_buf, sizeof(pick_buf), "%u", (unsigned)confirm_choice);
    sink(sink_ctx, S_CHOICE_PICK, pick_buf);
    sink(sink_ctx, S_BUTTON, choices[confirm_choice]);
    sink(sink_ctx, S_HINT, "Clear the song?");
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
}

/* Mirrors app_controller_render_project_tools: same S_NAME/S_TITLE/S_POPUP/S_COLOR shape, with
 * no track to name (this menu is not track-scoped either) and the confirming flag picking the
 * Clear confirm the same way clip_tools_confirming picks its own. */
static void app_controller_render_song_tools(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_NAME, "");
    sink(sink_ctx, S_TITLE, "Song tools");
    sink(sink_ctx, S_POPUP, "Song tools");
    sink(sink_ctx, S_OPTION, "");
    sink(sink_ctx, (uint16_t)(S_OPTION + 1u), "");
    sink(sink_ctx, S_COLOR, "");

    if (controller->song_tools_confirming) {
        app_controller_render_song_tools_confirm(
            controller->song_tools_confirm_choice, sink, sink_ctx);
    } else {
        app_controller_render_song_tools_list(controller, sink, sink_ctx);
    }
}

/* Picks the line's own transition and closes the menu first, the same order every other tools
 * menu's one-shot items use -- except Clear, which instead opens this menu's own confirm (see
 * APP_SONG_TOOLS_ITEMS' comment). "Copy the step" sends the two back-to-back RPCs that comment
 * also describes; both reads of controller->arrange.song_steps happen before either send, so a
 * step with nothing framed (song_step_count == 0) is a safe no-op instead of a stale read. */
static app_controller_status_t app_controller_activate_song_tools_item(
    app_controller_t *controller,
    uint8_t item_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    uint8_t step_index = controller->arrange.selected_song_step_index;
    if (item_index == APP_SONG_TOOLS_ITEM_CLEAR) {
        controller->song_tools_confirming = true;
        controller->song_tools_confirm_choice = 0u;
        return APP_CONTROLLER_OK; /* menu stays open for the confirm */
    }

    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    switch (item_index) {
    case APP_SONG_TOOLS_ITEM_PLAY: {
        app_controller_status_t status =
            app_controller_send_button(transport, APP_MPC_BTN_PLAY, true);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
        return app_controller_send_button(transport, APP_MPC_BTN_PLAY, false);
    }
    case APP_SONG_TOOLS_ITEM_COPY: {
        if (step_index >= controller->arrange.song_step_count) {
            return APP_CONTROLLER_OK;
        }
        const app_song_step_t *step = &controller->arrange.song_steps[step_index];
        app_controller_status_t status = app_controller_send_effects_rpc(
            transport, APP_SONG_RPC_OP_STEP_STAGE, step->sequence_index, step->repeat_count);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
        return app_controller_send_effects_rpc(
            transport, APP_SONG_RPC_OP_STEP_COPY, (uint8_t)(step_index + 1u), 0u);
    }
    case APP_SONG_TOOLS_ITEM_REMOVE:
        if (step_index >= controller->arrange.song_step_count) {
            return APP_CONTROLLER_OK;
        }
        return app_controller_send_effects_rpc(
            transport, APP_SONG_RPC_OP_STEP_REMOVE, step_index, 0u);
    case APP_SONG_TOOLS_ITEM_NAME:
        return app_controller_send_effects_rpc(transport, APP_SONG_RPC_OP_NAME, 0u, 0u);
    case APP_SONG_TOOLS_ITEM_EXPORT:
        return app_controller_send_effects_rpc(transport, APP_PROJECT_RPC_OP_EXPORT_MIX, 0u, 0u);
    default: /* APP_SONG_TOOLS_ITEM_FLATTEN */
        return app_controller_send_effects_rpc(
            transport, APP_SEQUENCE_RPC_OP_ACTION, APP_SEQUENCE_ACTION_CONVERT_SONG, 0u);
    }
}

/* Reached only while song_tools_confirming is set (the "Clear" line's own confirm); mirrors
 * app_controller_encoder_clip_tools' confirm branch, sending APP_SONG_RPC_OP_CLEAR (mpc.song.
 * Clear(), a real, single-call function -- no job needed) once "Clear" is picked. */
static app_controller_status_t app_controller_encoder_song_tools_confirm(
    app_controller_t *controller, int8_t delta, bool pushed, transport_t *transport)
{
    s61_assert(controller != NULL);

    if (delta != 0) {
        controller->song_tools_confirm_choice = app_controller_clamp_u8(
            (int32_t)controller->song_tools_confirm_choice + (int32_t)delta, 1u);
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    controller->song_tools_confirming = false;
    if (controller->song_tools_confirm_choice == 0u) {
        return APP_CONTROLLER_OK; /* Keep it: back to the Song tools list */
    }
    controller->tools_menu_requested = APP_TOOLS_MENU_NONE;
    return app_controller_send_effects_rpc(transport, APP_SONG_RPC_OP_CLEAR, 0u, 0u);
}

/* Turn moves the marked line (or, while confirming Clear, toggles Keep it/Clear); push activates
 * it (app_controller_activate_song_tools_item). No submenu of its own beyond that one confirm. */
static app_controller_status_t app_controller_encoder_song_tools(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->song_tools_confirming) {
        return app_controller_encoder_song_tools_confirm(controller, delta, pushed, transport);
    }

    if (delta != 0) {
        controller->song_tools_item_index = app_controller_clamp_u8(
            (int32_t)controller->song_tools_item_index + (int32_t)delta,
            (uint8_t)(APP_SONG_TOOLS_ITEM_COUNT - 1u));
    }
    if (!pushed) {
        return APP_CONTROLLER_OK;
    }
    return app_controller_activate_song_tools_item(
        controller, controller->song_tools_item_index, transport);
}

/* docs/controls.md, "Buttons": Quantize opens the Timing Correct window; Shift+Quantize
 * toggles Timing Correct on/off directly. Needs lua/mpc_adapter.lua to learn the virtual
 * APP_MPC_BTN_TIMING_CORRECT_TOGGLE id (later work); the local flag only drives our own
 * status line (app_controller_render_header's "TC OFF") until the MPC confirms it back. */
static app_controller_status_t app_controller_on_quantize_button(
    app_controller_t *controller,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->shift_held) {
        if (pressed) {
            controller->timing_correct_off = !controller->timing_correct_off;
        }
        return app_controller_send_button(transport, APP_MPC_BTN_TIMING_CORRECT_TOGGLE, pressed);
    }
    return app_controller_send_button(transport, APP_MPC_BTN_QUANTIZE, pressed);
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
    if (button_id == APP_BTN_BROWSER) {
        return app_controller_on_browser_button(controller, pressed, transport);
    }
    if (button_id == APP_BTN_CLEAR) {
        return app_controller_on_clear_button(controller, pressed, transport);
    }
    if (button_id == APP_BTN_QUANTIZE) {
        return app_controller_on_quantize_button(controller, pressed, transport);
    }
    if (pressed && button_id == APP_BTN_INSTANCE) {
        app_controller_on_instance_button(controller);
    }
    if (button_id == APP_BTN_MIDI && controller->shift_held) {
        /* docs/controls.md, "Buttons": Shift+MIDI opens Sample Edit instead of the Sampler.
         * Needs lua/mpc_adapter.lua to learn APP_MPC_BTN_SAMPLE_EDIT (later work). */
        return app_controller_send_button(transport, APP_MPC_BTN_SAMPLE_EDIT, pressed);
    }

    uint8_t mpc_btn = 0u;
    switch (button_id) {
    case APP_BTN_AUTO: mpc_btn = APP_MPC_BTN_AUTO; break;
    case APP_BTN_TEMPO: mpc_btn = APP_MPC_BTN_TEMPO; break;
    case APP_BTN_SCALE: mpc_btn = APP_MPC_BTN_SCALE; break;
    case APP_BTN_ARP: mpc_btn = APP_MPC_BTN_ARP; break;
    case APP_BTN_FIXED_VEL: mpc_btn = APP_MPC_BTN_FIXED_VEL; break;
    case APP_BTN_INSTANCE: mpc_btn = APP_MPC_BTN_INSTANCE; break;
    case APP_BTN_MIDI: mpc_btn = APP_MPC_BTN_MIDI; break;
    default: return APP_CONTROLLER_ERR_RANGE;
    }

    return app_controller_send_button(transport, mpc_btn, pressed);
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

/* docs/controls.md, "Options": "Buttons with Shift > Shift + F1-F8" set to "Monitor" steps
 * the track's monitor mode (Off, In, Auto, Merge), wrapping past Merge back to Off. */
static app_controller_status_t app_controller_cycle_track_monitor(
    app_controller_t *controller,
    uint8_t bank_offset,
    uint8_t track_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(bank_offset < APP_BANK_TRACK_COUNT);
    s61_assert(track_index <= APP_TRACK_INDEX_MAX);

    app_track_slot_t *slot = &controller->track_bank[bank_offset];
    uint8_t next_val = (uint8_t)((slot->monitor_u8 + 1u) % (APP_MONITOR_MODE_MAX + 1u));
    slot->monitor_u8 = next_val;
    slot->is_used = true;

    uint8_t payload[APP_CMD_PARAM_BYTES_LEN];
    payload[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET] = track_index;
    payload[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] = APP_TRACK_PARAM_MONITOR;
    payload[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] = next_val;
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
        app_controller_set_note_color(controller, (uint8_t)note, color);
    }
    app_controller_show_message(
        controller,
        controller->key_lights_enabled ? "Key lights on" : "Key lights off");
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "Buttons": Preset up/down jump by 1 per tap; Shift jumps by 10, fired as
 * 10 quick press/release pairs, the same idiom app_controller_apply_track_preset_knob uses for
 * the Track page's preset knob. */
static app_controller_status_t app_controller_on_preset_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(button_id == APP_BTN_PRESET_UP || button_id == APP_BTN_PRESET_DOWN);

    uint8_t mpc_btn = (button_id == APP_BTN_PRESET_UP)
        ? APP_MPC_BTN_PRESET_UP : APP_MPC_BTN_PRESET_DOWN;
    if (!controller->shift_held) {
        return app_controller_send_button(transport, mpc_btn, pressed);
    }
    if (!pressed) {
        return APP_CONTROLLER_OK;
    }

    app_controller_status_t status = APP_CONTROLLER_OK;
    for (uint8_t i = 0u; i < 10u; i++) {
        status = app_controller_send_button(transport, mpc_btn, true);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
        status = app_controller_send_button(transport, mpc_btn, false);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
    }
    return status;
}

/* docs/controls.md, "Plugin and sound settings": plain Plug-in opens Settings. Pressing it
 * again cycles to the Plugin Copy, and a third time closes it; that cycle is the MPC's own
 * native Program-Edit behavior, so every press simply taps the same MPC button regardless of
 * which of the three states it is currently in. Shift+Plug-in opens the Q-Links mode-picker
 * window; only the MSG_CMD_WINDOW_ACTION request is wired here; showing it needs the generic
 * MPC window passthrough (MSG_STATE_POPUP_BUTTONS) this file doesn't have yet. */
static app_controller_status_t app_controller_on_plugin_button(
    app_controller_t *controller,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    if (controller->shift_held) {
        return app_controller_send_window_action(transport, APP_WINDOW_ACTION_QLINK_MODE_PICKER);
    }

    controller->active_page = APP_PAGE_SOUND;
    (void)app_pages_sound_set_page(&controller->sound, APP_SOUND_PAGE_SETTINGS);
    app_controller_status_t status = app_controller_send_button(
        transport, APP_MPC_BTN_PROGRAM_EDIT, true);
    if (status != APP_CONTROLLER_OK) {
        return status;
    }
    return app_controller_send_button(transport, APP_MPC_BTN_PROGRAM_EDIT, false);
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
        return app_controller_on_preset_button(controller, button_id, pressed, transport);
    }
    if (!pressed) {
        return APP_CONTROLLER_OK;
    }

    if (button_id == APP_BTN_PLUGIN) {
        return app_controller_on_plugin_button(controller, transport);
    }
    if (button_id == APP_BTN_SCENE) {
        /* docs/controls.md, "Buttons": Scene opens Arrange; Shift+Scene opens Clips. */
        controller->active_page = controller->shift_held ? APP_PAGE_CLIPS : APP_PAGE_ARRANGE;
        if (controller->active_page == APP_PAGE_ARRANGE) {
            (void)app_pages_arrange_set_page(&controller->arrange, APP_ARRANGE_PAGE_ARRANGE);
        }
    } else if (button_id == APP_BTN_PATTERN) {
        /* docs/controls.md, "Buttons": Pattern opens Notes with Grid View; Shift+Pattern opens
         * the Step Sequencer. */
        controller->active_page = APP_PAGE_ARRANGE;
        app_arrange_page_t page = controller->shift_held
            ? APP_ARRANGE_PAGE_STEPS
            : APP_ARRANGE_PAGE_NOTES;
        (void)app_pages_arrange_set_page(&controller->arrange, page);
    }
    return APP_CONTROLLER_OK;
}

/* docs/controls.md, "F1-F8": "Hold M or S and press F1-F8 to mute or solo that track". */
static app_controller_status_t app_controller_on_f_button_mute_solo_chord(
    app_controller_t *controller,
    uint8_t f_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);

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

static app_controller_status_t app_controller_on_f_button(
    app_controller_t *controller,
    uint8_t f_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(f_index < APP_BANK_TRACK_COUNT);

    if (controller->mute_held || controller->solo_held) {
        return app_controller_on_f_button_mute_solo_chord(controller, f_index, transport);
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
        /* docs/controls.md, "F1-F8": plain F1-F8 launches that track's clip in the outlined
         * row; Shift+F1-F8 "ends the clip and plays the track's arrangement" instead (clip_row
         * 0; lua/mpc_adapter.lua's dispatch_launch_clip already treats clip_row 0 as
         * TriggerArrangeTrack, so no new wire message is needed here). */
        uint8_t payload[APP_CMD_CLIP_BYTES_LEN];
        payload[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] = track_index;
        payload[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] =
            controller->shift_held ? 0u : controller->clip_row_index;
        return app_controller_send_msg(
            transport, MSG_CMD_LAUNCH_CLIP, payload, APP_CMD_CLIP_BYTES_LEN);
    }

    if (controller->active_page == APP_PAGE_MIXER && controller->shift_held) {
        return app_controller_on_mixer_shift_f_button(controller, f_index, track_index, transport);
    }

    return app_controller_select_track(controller, track_index, transport);
}

/* docs/controls.md, "Options": "Buttons with Shift > Shift + F1-F8" (APP_OPTION_SHIFT_KEYS)
 * picks Record arm, Monitor, Mute, or Solo here (APP_CHOICES_SHIFT_KEYS's order in
 * app_options.c). MSG_CMD_TRACK_PARAM's RECORD_ARM id backs "Record arm"; any other value falls
 * back to Mute, this page's prior default. */
static app_controller_status_t app_controller_on_mixer_shift_f_button(
    app_controller_t *controller,
    uint8_t f_index,
    uint8_t track_index,
    transport_t *transport)
{
    s61_assert(controller != NULL);

    uint8_t shift_action = app_options_get(&controller->options, APP_OPTION_SHIFT_KEYS);
    if (shift_action == 0u) {
        return app_controller_toggle_track_flag(
            controller, f_index, track_index, APP_TRACK_FLAG_ARMED, APP_TRACK_PARAM_RECORD_ARM,
            transport);
    }
    if (shift_action == 1u) {
        return app_controller_cycle_track_monitor(controller, f_index, track_index, transport);
    }
    if (shift_action == 3u) {
        return app_controller_toggle_track_flag(
            controller, f_index, track_index, APP_TRACK_FLAG_SOLO, APP_TRACK_PARAM_SOLO,
            transport);
    }
    return app_controller_toggle_track_flag(
        controller, f_index, track_index, APP_TRACK_FLAG_MUTE, APP_TRACK_PARAM_MUTE, transport);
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

/* docs/controls.md, "Options": "Knobs > Speed" (APP_OPTION_SPEED) scales the coarse step;
 * Shift always asks for the smallest (fine) step, regardless of Speed. */
static int32_t app_controller_knob_step(const app_controller_t *controller, bool fine)
{
    s61_assert(controller != NULL);

    if (fine) {
        return (int32_t)APP_KNOB_STEP_FINE;
    }
    static const int32_t COARSE_BY_SPEED[3] = {2, (int32_t)APP_KNOB_STEP_COARSE, 8};
    uint8_t speed = app_options_get(&controller->options, APP_OPTION_SPEED);
    s61_assert(speed <= 2u);
    return COARSE_BY_SPEED[speed];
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

    int32_t step = app_controller_knob_step(controller, controller->shift_held);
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
    int32_t step = app_controller_knob_step(controller, controller->shift_held);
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

/* Track page knob 1: on a plugin/drum/keygroup track, each detent steps through the
 * instrument's presets (docs/controls.md, "knob 1 picks another [preset]"). There is no
 * wire command for an audio track's input yet (knob 1 there), so it is left a no-op. */
static app_controller_status_t app_controller_apply_track_preset_knob(
    app_controller_t *controller,
    int8_t delta,
    transport_t *transport)
{
    s61_assert(controller != NULL);
    s61_assert(delta != 0);

    if (strcmp(controller->current_track_type, "Audio") == 0) {
        return APP_CONTROLLER_OK;
    }

    uint8_t mpc_button = (delta > 0)
        ? APP_MPC_BTN_PRESET_UP
        : APP_MPC_BTN_PRESET_DOWN;
    uint8_t steps = (uint8_t)((delta < 0) ? -delta : delta);
    app_controller_status_t status = APP_CONTROLLER_OK;
    for (uint8_t i = 0u; i < steps; i++) {
        uint8_t payload[APP_CMD_BUTTON_BYTES_LEN];
        payload[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] = mpc_button;
        payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = 1u;
        status = app_controller_send_msg(
            transport, MSG_CMD_PRESS_BUTTON, payload, APP_CMD_BUTTON_BYTES_LEN);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
        payload[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] = 0u;
        status = app_controller_send_msg(
            transport, MSG_CMD_PRESS_BUTTON, payload, APP_CMD_BUTTON_BYTES_LEN);
        if (status != APP_CONTROLLER_OK) {
            return status;
        }
    }
    return status;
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
    app_controller_apply_option_side_effect(controller, option_index);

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

/* docs/controls.md, "Mixer": S_TRACK_VOLUME's dB text, the MPC's own law (screens.c's fader
 * marks: level 1000 = +6dB, 708 = 0dB, 422 = -9dB, 126 = -30dB; meters.c's meters_db uses the
 * same 40*log10(value)+6 formula for meter bars). volume_u8 is 0..APP_PARAM_VALUE_MAX. */
static void app_controller_format_volume_db(uint8_t volume_u8, char *out, size_t out_len)
{
    s61_assert(out != NULL);

    if (volume_u8 == 0u) {
        (void)snprintf(out, out_len, "-INF dB");
        return;
    }
    double value = (double)volume_u8 / (double)APP_PARAM_VALUE_MAX;
    double db = 40.0 * log10(value) + 6.0;
    if (fabs(db) < 0.005) {
        (void)snprintf(out, out_len, "0.00dB");
    } else {
        (void)snprintf(out, out_len, "%+.2fdB", db);
    }
}

/* docs/controls.md, "Mixer": a send's dB text; unity (0dB) at the top, since a send cannot go
 * louder than the track itself. */
static void app_controller_format_send_db(uint8_t send_u8, char *out, size_t out_len)
{
    s61_assert(out != NULL);

    if (send_u8 == 0u) {
        (void)snprintf(out, out_len, "-INF dB");
        return;
    }
    double value = (double)send_u8 / (double)APP_PARAM_VALUE_MAX;
    double db = 20.0 * log10(value);
    bool near_zero = fabs(db) < 0.005;
    if (db > -9.995) {
        (void)snprintf(out, out_len, near_zero ? "0.00dB" : "%.2fdB", db);
    } else {
        (void)snprintf(out, out_len, "%.1fdB", db);
    }
}

/* docs/controls.md, "Mixer": S_TRACK_VOLUME, S_MONITOR, and S_SEND for every track of the
 * visible bank. Mirrors the per-track values the Track page already shows for the CURRENT track
 * only (app_controller_render_track_knobs); here every visible track needs its own. */
static void app_controller_render_mixer_extra(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    static const char *const monitor_states[] = {"OFF", "IN", "AUTO", "MERGE"};
    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    for (uint8_t i = 0u; i < APP_BANK_TRACK_COUNT; i++) {
        const app_track_slot_t *slot = &controller->track_bank[i];
        if (!slot->is_used) {
            sink(sink_ctx, (uint16_t)(S_TRACK_VOLUME + i), "");
            sink(sink_ctx, (uint16_t)(S_MONITOR + i), "");
            for (uint8_t s = 0u; s < APP_SEND_COUNT_MAX; s++) {
                sink(sink_ctx, (uint16_t)(S_SEND + (s * APP_BANK_TRACK_COUNT) + i), "");
            }
            continue;
        }
        app_controller_format_volume_db(slot->volume_u8, text_buf, sizeof(text_buf));
        sink(sink_ctx, (uint16_t)(S_TRACK_VOLUME + i), text_buf);

        uint8_t monitor_idx = (slot->monitor_u8 <= APP_MONITOR_MODE_MAX) ? slot->monitor_u8 : 0u;
        sink(sink_ctx, (uint16_t)(S_MONITOR + i), monitor_states[monitor_idx]);

        for (uint8_t s = 0u; s < APP_SEND_COUNT_MAX; s++) {
            char db_buf[APP_SLOT_TEXT_BYTES_MAX];
            uint16_t level_1000 =
                (uint16_t)(((uint32_t)slot->send_u8[s] * 1000u) / APP_PARAM_VALUE_MAX);
            app_controller_format_send_db(slot->send_u8[s], db_buf, sizeof(db_buf));
            (void)snprintf(text_buf, sizeof(text_buf), "%u %s", (unsigned)level_1000, db_buf);
            sink(sink_ctx, (uint16_t)(S_SEND + (s * APP_BANK_TRACK_COUNT) + i), text_buf);
        }
    }
}

/* docs/controls.md, "Mixer": "Returns, outputs, and submixes: two more groups follow the last
 * tracks: Returns 1-4 with the first four outputs, and the submixes." screens.h's S_TRACK_FLAGS:
 * a non-normal slot's flags text starts with its label (R1-R4, O1-O4, B1..) in place of the
 * usual number; S_FIRST_TRACK: "0" tells screens.c's masters_shown() this bank is one of them. */
static bool app_controller_track_bank_is_masters(const app_controller_t *controller)
{
    s61_assert(controller != NULL);

    for (uint8_t index = 0u; index < APP_BANK_TRACK_COUNT; index++) {
        const app_track_slot_t *slot = &controller->track_bank[index];
        if (slot->is_used && slot->bank_kind != APP_TRACK_BANK_KIND_NORMAL) {
            return true;
        }
    }
    return false;
}

static uint8_t app_controller_track_flags_label(
    const app_track_slot_t *slot,
    char *out,
    size_t out_len)
{
    s61_assert(slot != NULL);
    s61_assert(out != NULL);

    switch (slot->bank_kind) {
    case APP_TRACK_BANK_KIND_RETURN:
        return (uint8_t)snprintf(out, out_len, "R%u", (unsigned)(slot->bank_index + 1u));
    case APP_TRACK_BANK_KIND_OUTPUT:
        return (uint8_t)snprintf(out, out_len, "O%u", (unsigned)(slot->bank_index + 1u));
    case APP_TRACK_BANK_KIND_SUBMIX:
        return (uint8_t)snprintf(out, out_len, "B%u", (unsigned)(slot->bank_index + 1u));
    default:
        return 0u;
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
    if (app_controller_track_bank_is_masters(controller)) {
        sink(sink_ctx, S_FIRST_TRACK, "0");
    } else {
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%u",
            (unsigned)(controller->first_track_index + 1u));
        sink(sink_ctx, S_FIRST_TRACK, text_buf);
    }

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

        char flags_buf[APP_SLOT_TEXT_BYTES_MAX];
        uint8_t flag_len = app_controller_track_flags_label(slot, flags_buf, sizeof(flags_buf));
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

    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)controller->track_field_index);
    sink(sink_ctx, S_FIELD, text_buf);
    sink(sink_ctx, S_STRIP, "1|TRACK|EFFECTS");
    sink(sink_ctx, S_INSTRUMENT, "");

    app_controller_render_track_bank(controller, true, sink, sink_ctx);
    app_controller_render_track_knobs(controller, sink, sink_ctx);
}

/* Knob 1's column when it has no preset/input to turn: the Browser/Plug-in hints
 * docs/controls.md describes ("The column of knob 1 names the buttons that lead to the
 * track's sound"). screens.c falls back to this whenever S_KNOB_NAME's first entry is empty. */
static void app_controller_render_track_ways(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    const char *type = controller->current_track_type;
    const char *browse_what = "PRESETS";
    if (strcmp(type, "Drum") == 0) {
        browse_what = "KITS";
    } else if (strcmp(type, "Keygroup") == 0) {
        browse_what = "KEYGROUPS";
    }
    char way_text[APP_SLOT_TEXT_BYTES_MAX];
    (void)snprintf(way_text, sizeof(way_text), "BROWSER|%s", browse_what);
    sink(sink_ctx, S_WAYS, way_text);
    sink(sink_ctx, S_WAYS + 1, "PLUG-IN|SETTINGS");
}

static void app_controller_sink_track_knob(
    app_slot_sink_fn sink,
    void *sink_ctx,
    uint16_t index,
    const char *name,
    const char *value,
    uint16_t bar_1000)
{
    s61_assert(sink != NULL);
    s61_assert(name != NULL);
    s61_assert(value != NULL);

    char bar_buf[APP_SLOT_TEXT_BYTES_MAX];
    sink(sink_ctx, (uint16_t)(S_KNOB_NAME + index), name);
    sink(sink_ctx, (uint16_t)(S_KNOB_VALUE + index), value);
    (void)snprintf(bar_buf, sizeof(bar_buf), "%u", (unsigned)bar_1000);
    sink(sink_ctx, (uint16_t)(S_KNOB_BAR + index), bar_buf);
}

static void app_controller_render_track_sends(
    const app_track_slot_t *slot,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(slot != NULL);
    s61_assert(sink != NULL);

    char name_buf[APP_SLOT_TEXT_BYTES_MAX];
    char value_buf[APP_SLOT_TEXT_BYTES_MAX];
    for (uint8_t i = 0u; i < APP_SEND_COUNT_MAX; i++) {
        uint16_t bar = (uint16_t)(((uint32_t)slot->send_u8[i] * 1000u) / APP_PARAM_VALUE_MAX);
        (void)snprintf(name_buf, sizeof(name_buf), "SEND %u", (unsigned)(i + 1u));
        (void)snprintf(value_buf, sizeof(value_buf), "%u", (unsigned)bar);
        app_controller_sink_track_knob(
            sink, sink_ctx, (uint16_t)(APP_TRACK_KNOB_SEND_1 + i), name_buf, value_buf, bar);
    }
}

/* Knobs 1-8 of the Track page: Preset/Input, Volume, Pan, Monitor, Send 1-4
 * (docs/controls.md, "Knobs"; screens.c's PRESET_KNOB..FIRST_SEND_KNOB layout). */
static void app_controller_render_track_knobs(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    if (controller->knob_show_effects) {
        app_controller_render_track_effects_knobs(controller, sink, sink_ctx);
        return;
    }

    uint8_t bank_offset = (uint8_t)(controller->current_track_index % APP_BANK_TRACK_COUNT);
    const app_track_slot_t *slot = &controller->track_bank[bank_offset];
    bool is_audio = strcmp(controller->current_track_type, "Audio") == 0;

    sink(sink_ctx, S_PRESET_NUMBER, "");
    if (is_audio) {
        sink(sink_ctx, S_KNOB_NAME, "INPUT");
        sink(sink_ctx, S_KNOB_VALUE, "");
        sink(sink_ctx, S_KNOB_BAR, "");
    } else {
        sink(sink_ctx, S_KNOB_NAME, "");
        sink(sink_ctx, S_KNOB_VALUE, "");
        sink(sink_ctx, S_KNOB_BAR, "");
        app_controller_render_track_ways(controller, sink, sink_ctx);
    }

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    uint16_t volume_bar = (uint16_t)(((uint32_t)slot->volume_u8 * 1000u) / APP_PARAM_VALUE_MAX);
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)volume_bar);
    app_controller_sink_track_knob(
        sink, sink_ctx, APP_TRACK_KNOB_VOLUME, "VOLUME", text_buf, volume_bar);

    int32_t pan_50 = (((int32_t)slot->pan_u8 - 64) * 50) / 64;
    uint16_t pan_bar = (uint16_t)(((uint32_t)slot->pan_u8 * 1000u) / APP_PARAM_VALUE_MAX);
    (void)snprintf(text_buf, sizeof(text_buf), "%d", (int)pan_50);
    app_controller_sink_track_knob(sink, sink_ctx, APP_TRACK_KNOB_PAN, "PAN", text_buf, pan_bar);

    static const char *const monitor_states[] = {"OFF", "IN", "AUTO", "MERGE"};
    uint8_t monitor_idx = (slot->monitor_u8 <= APP_MONITOR_MODE_MAX) ? slot->monitor_u8 : 0u;
    uint16_t monitor_bar = (uint16_t)(((uint32_t)slot->monitor_u8 * 1000u) / APP_MONITOR_MODE_MAX);
    app_controller_sink_track_knob(
        sink, sink_ctx, APP_TRACK_KNOB_MONITOR, "MONITOR", monitor_states[monitor_idx], monitor_bar);

    app_controller_render_track_sends(slot, sink, sink_ctx);
}

/* docs/controls.md, "Knobs", "Effects" row: knobs 1/3/5/7 show each effect's preset, knobs
 * 2/4/6/8 show its on/off state. Reached via Page L/R (app_controller_step_knob_page). Read-
 * only for now: turning these knobs doesn't yet send an FX preset/bypass command (see the
 * APP_PAGE_TRACK branch of app_controller_on_knob). */
static void app_controller_render_track_effects_knobs(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    sink(sink_ctx, S_PRESET_NUMBER, "");
    sink(sink_ctx, S_KNOB_NAME, "");
    sink(sink_ctx, S_KNOB_VALUE, "");
    sink(sink_ctx, S_KNOB_BAR, "");

    char value_buf[APP_SLOT_TEXT_BYTES_MAX];
    for (uint8_t i = 0u; i < APP_FX_SLOT_COUNT; i++) {
        const app_fx_slot_t *fx = &controller->sound.fx_slots[i];
        uint16_t preset_knob = (uint16_t)(i * 2u);
        uint16_t bypass_knob = (uint16_t)(preset_knob + 1u);
        const char *name = fx->is_used ? fx->effect_name : "";

        (void)snprintf(value_buf, sizeof(value_buf), "%u", (unsigned)fx->preset_index);
        app_controller_sink_track_knob(
            sink, sink_ctx, preset_knob, name, fx->is_used ? value_buf : "", 0u);
        app_controller_sink_track_knob(
            sink, sink_ctx, bypass_knob, name,
            fx->is_enabled ? "ON" : "OFF", fx->is_enabled ? 1000u : 0u);
    }
}

/* docs/controls.md, "Clips": "the line under the clips tells where Rec records" (S_TARGET).
 * Matches the original script's placeName: "<track>, row N", or "<track>, arrangement" when the
 * outlined row is the arrangement pseudo-row (clip_row_index 0). */
static void app_controller_render_target(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    uint8_t offset = (uint8_t)(controller->current_track_index % APP_BANK_TRACK_COUNT);
    const char *name = controller->track_bank[offset].name;
    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    if (controller->clip_row_index == 0u) {
        (void)snprintf(text_buf, sizeof(text_buf), "%s, arrangement", name);
    } else {
        (void)snprintf(
            text_buf,
            sizeof(text_buf),
            "%s, row %u",
            name,
            (unsigned)controller->clip_row_index);
    }
    sink(sink_ctx, S_TARGET, text_buf);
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

    /* docs/controls.md: "S_FIRST_ROW ... 0 = arrangement". This file has no clip-row scroll
     * state (unlike the track bank's first_track_index): the 6-row window always starts at row
     * 0, which dispatch_launch_clip (lua/mpc_adapter.lua) already treats as the arrangement
     * pseudo-row whenever clip_row_index is 0 (see app_controller_launch_clip_row and the
     * Shift+F1-F8 branch of app_controller_on_f_button). So the first row shown is always
     * project row 0. */
    sink(sink_ctx, S_FIRST_ROW, "0");
    app_controller_render_target(controller, sink, sink_ctx);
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

/* The side panel for the row under the cursor: every choice it can become, which one is
 * current, and a 2-line explanation (docs/controls.md, "Options"; helper/screens.c's choices()
 * and page_setup read these). */
static void app_controller_render_setup_choices(
    const app_controller_t *controller,
    uint8_t option_index,
    app_slot_sink_fn sink,
    void *sink_ctx)
{
    s61_assert(controller != NULL);
    s61_assert(sink != NULL);

    if (option_index == APP_OPTION_INDEX_NONE) {
        for (uint8_t i = 0u; i < APP_OPTION_CHOICES_MAX; i++) {
            sink(sink_ctx, (uint16_t)(S_CHOICE + i), "");
        }
        sink(sink_ctx, S_CHOICE_NOW, "");
        sink(sink_ctx, S_HINT, "");
        sink(sink_ctx, (uint16_t)(S_HINT + 1u), "");
        return;
    }

    char text_buf[APP_SLOT_TEXT_BYTES_MAX];
    const app_option_spec_t *spec = app_options_spec(option_index);
    uint8_t choice_count = (uint8_t)(spec->value_max - spec->value_min + 1u);
    for (uint8_t i = 0u; i < APP_OPTION_CHOICES_MAX; i++) {
        sink(sink_ctx, (uint16_t)(S_CHOICE + i), (i < choice_count) ? spec->choices[i] : "");
    }

    uint8_t current = app_options_get(&controller->options, option_index);
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)(current - spec->value_min));
    sink(sink_ctx, S_CHOICE_NOW, text_buf);
    sink(sink_ctx, S_HINT, spec->hint_lines[0]);
    sink(sink_ctx, (uint16_t)(S_HINT + 1u), spec->hint_lines[1]);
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

    sink(sink_ctx, S_VERSION, APP_CONTROLLER_VERSION);
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)controller->setup_nav.tab_index);
    sink(sink_ctx, S_TAB, text_buf);
    sink(sink_ctx, S_TITLE, tab->title);
    (void)snprintf(text_buf, sizeof(text_buf), "%u", (unsigned)selected_row);
    sink(sink_ctx, S_OPTION_ROW, text_buf);

    uint8_t selected_option = APP_OPTION_INDEX_NONE;
    for (uint8_t row = 0u; row < APP_SETUP_TAB_OPTIONS_MAX; row++) {
        uint8_t option_index = tab->option_indices[row];
        if (row < tab->row_count && option_index != APP_OPTION_INDEX_NONE) {
            const app_option_spec_t *spec = app_options_spec(option_index);
            uint8_t val = app_options_get(&controller->options, option_index);
            sink(sink_ctx, (uint16_t)(S_OPTION + row), spec->name);
            sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + row), app_options_choice_text(option_index, val));
            if (row == selected_row) {
                selected_option = option_index;
            }
        } else {
            sink(sink_ctx, (uint16_t)(S_OPTION + row), "");
            sink(sink_ctx, (uint16_t)(S_OPTION_VALUE + row), "");
        }
    }
    app_controller_render_setup_choices(controller, selected_option, sink, sink_ctx);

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
