#include "app/app_daemon.h"

#include <string.h>

#include "s61_assert.h"

S61_STATIC_ASSERT(
    APP_DAEMON_HID_FLAG_BYTES * 8u == APP_DAEMON_HID_FLAG_BITS,
    "HID flag byte count must match flag bit count");
S61_STATIC_ASSERT(
    APP_DAEMON_HID_KNOB_OFFSET + (APP_BANK_TRACK_COUNT * 2u) <= APP_DAEMON_HID_ENCODER_OFFSET,
    "HID knob field must not overlap encoder byte");
S61_STATIC_ASSERT(
    APP_DAEMON_HID_CONTROLS_BYTES_MIN == APP_DAEMON_HID_ENCODER_OFFSET + 1u,
    "Minimum controls report length must cover encoder byte");
S61_STATIC_ASSERT(
    APP_DAEMON_HID_STRIP_BYTES_MIN == APP_DAEMON_HID_STRIP_OFFSET + 2u,
    "Minimum strip report length must cover 16-bit strip position");
S61_STATIC_ASSERT(
    APP_DAEMON_RECV_BUDGET_MAX > 0u,
    "Receive budget must be positive");
S61_STATIC_ASSERT(
    (APP_DAEMON_FLAG_BIT_KNOB_TOUCH_LAST - APP_DAEMON_FLAG_BIT_KNOB_TOUCH_FIRST + 1u) ==
        APP_SOUND_KNOB_COUNT,
    "Knob touch flag range must match 8 capacitive knobs");

static void app_daemon_assert_invariants(const app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);
    s61_assert(daemon->transport != NULL);
    s61_assert(daemon->prev_encoder_raw <= APP_DAEMON_ENCODER_MASK);
    s61_assert(daemon->strip_last_value <= APP_DAEMON_STRIP_VALUE_MAX);
    s61_assert(daemon->fixed_velocity <= APP_DAEMON_FIXED_VEL_FULL);
    s61_assert(daemon->strip_last_sent_pos <= APP_DAEMON_STRIP_RANGE);
    s61_assert(daemon->strip_pending_pos <= APP_DAEMON_STRIP_RANGE);

    for (uint8_t knob_index = 0u; knob_index < APP_BANK_TRACK_COUNT; knob_index++) {
        s61_assert(daemon->prev_knob_positions[knob_index] < APP_DAEMON_KNOB_RANGE);
    }
}

static uint16_t app_daemon_read_u16_le(const uint8_t *bytes)
{
    s61_assert(bytes != NULL);
    uint16_t low_byte = (uint16_t)bytes[0];
    uint16_t high_byte = (uint16_t)((uint16_t)bytes[1] << 8u);
    return (uint16_t)(low_byte | high_byte);
}

static bool app_daemon_flag_is_set(
    const uint8_t flag_bytes[APP_DAEMON_HID_FLAG_BYTES],
    uint8_t bit_index)
{
    s61_assert(flag_bytes != NULL);
    s61_assert(bit_index < APP_DAEMON_HID_FLAG_BITS);

    uint8_t byte_index = (uint8_t)(bit_index / 8u);
    uint8_t bit_mask = (uint8_t)(1u << (bit_index % 8u));
    return (flag_bytes[byte_index] & bit_mask) != 0u;
}

static uint8_t app_daemon_map_flag_bit(uint8_t flag_bit)
{
    s61_assert(flag_bit < APP_DAEMON_HID_FLAG_BITS);

    switch (flag_bit) {
    case APP_DAEMON_FLAG_BIT_F1: return APP_BTN_F1;
    case APP_DAEMON_FLAG_BIT_F2: return APP_BTN_F2;
    case APP_DAEMON_FLAG_BIT_F3: return APP_BTN_F3;
    case APP_DAEMON_FLAG_BIT_F4: return APP_BTN_F4;
    case APP_DAEMON_FLAG_BIT_F5: return APP_BTN_F5;
    case APP_DAEMON_FLAG_BIT_F6: return APP_BTN_F6;
    case APP_DAEMON_FLAG_BIT_F7: return APP_BTN_F7;
    case APP_DAEMON_FLAG_BIT_F8: return APP_BTN_F8;
    case APP_DAEMON_FLAG_BIT_AUTO: return APP_BTN_AUTO;
    case APP_DAEMON_FLAG_BIT_QUANTIZE: return APP_BTN_QUANTIZE;
    case APP_DAEMON_FLAG_BIT_ARP: return APP_BTN_ARP;
    case APP_DAEMON_FLAG_BIT_SCALE: return APP_BTN_SCALE;
    case APP_DAEMON_FLAG_BIT_PLAY: return APP_BTN_PLAY;
    case APP_DAEMON_FLAG_BIT_LOOP: return APP_BTN_LOOP;
    case APP_DAEMON_FLAG_BIT_UNDO: return APP_BTN_UNDO;
    case APP_DAEMON_FLAG_BIT_SHIFT: return APP_BTN_SHIFT;
    case APP_DAEMON_FLAG_BIT_STOP: return APP_BTN_STOP;
    case APP_DAEMON_FLAG_BIT_RECORD: return APP_BTN_RECORD;
    case APP_DAEMON_FLAG_BIT_TEMPO: return APP_BTN_TEMPO;
    case APP_DAEMON_FLAG_BIT_METRO: return APP_BTN_METRO;
    case APP_DAEMON_FLAG_BIT_PRESET_UP: return APP_BTN_PRESET_UP;
    case APP_DAEMON_FLAG_BIT_BANK_NEXT: return APP_BTN_BANK_NEXT;
    case APP_DAEMON_FLAG_BIT_PRESET_DOWN: return APP_BTN_PRESET_DOWN;
    case APP_DAEMON_FLAG_BIT_BANK_PREV: return APP_BTN_BANK_PREV;
    case APP_DAEMON_FLAG_BIT_MUTE: return APP_BTN_MUTE;
    case APP_DAEMON_FLAG_BIT_SOLO: return APP_BTN_SOLO;
    case APP_DAEMON_FLAG_BIT_SCENE: return APP_BTN_SCENE;
    case APP_DAEMON_FLAG_BIT_PATTERN: return APP_BTN_PATTERN;
    case APP_DAEMON_FLAG_BIT_PAGE_TRACK: return APP_BTN_PAGE_TRACK;
    case APP_DAEMON_FLAG_BIT_CLEAR: return APP_BTN_CLEAR;
    case APP_DAEMON_FLAG_BIT_KEY_MODE: return APP_BTN_KEY_MODE;
    case APP_DAEMON_FLAG_BIT_PAGE_MIXER: return APP_BTN_PAGE_MIXER;
    case APP_DAEMON_FLAG_BIT_PLUGIN: return APP_BTN_PLUGIN;
    case APP_DAEMON_FLAG_BIT_BROWSER: return APP_BTN_BROWSER;
    case APP_DAEMON_FLAG_BIT_PAGE_SETUP: return APP_BTN_PAGE_SETUP;
    case APP_DAEMON_FLAG_BIT_INSTANCE: return APP_BTN_INSTANCE;
    case APP_DAEMON_FLAG_BIT_MIDI: return APP_BTN_MIDI;
    case APP_DAEMON_FLAG_BIT_FIXED_VEL: return APP_BTN_FIXED_VEL;
    default: return APP_BTN_COUNT;
    }
}

static void app_daemon_reset_hid_state(app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);

    (void)memset(daemon->prev_flag_bytes, 0, sizeof(daemon->prev_flag_bytes));
    (void)memset(daemon->prev_knob_positions, 0, sizeof(daemon->prev_knob_positions));
    daemon->prev_encoder_raw = 0u;
    daemon->hid_state_initialized = false;
    daemon->strip_last_sent_pos = 0u;
    daemon->strip_pending_pos = 0u;
    daemon->strip_last_value = 0u;

    s61_assert(!daemon->hid_state_initialized);
}

static int8_t app_daemon_knob_clicks(uint16_t prev_pos, uint16_t curr_pos)
{
    s61_assert(prev_pos < APP_DAEMON_KNOB_RANGE);
    s61_assert(curr_pos < APP_DAEMON_KNOB_RANGE);

    int32_t delta = (int32_t)curr_pos - (int32_t)prev_pos;
    int32_t half_range = (int32_t)(APP_DAEMON_KNOB_RANGE / 2u);
    if (delta > half_range) {
        delta -= (int32_t)APP_DAEMON_KNOB_RANGE;
    } else if (delta < -half_range) {
        delta += (int32_t)APP_DAEMON_KNOB_RANGE;
    }

    int32_t clicks = delta / (int32_t)APP_DAEMON_KNOB_COUNTS_PER_CLICK;
    if (clicks > 127) {
        clicks = 127;
    } else if (clicks < -127) {
        clicks = -127;
    }
    return (int8_t)clicks;
}

static void app_daemon_note_hid_activity(app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);
    bool was_idle = daemon->controller.screen_idle;
    app_controller_note_activity(&daemon->controller);
    if (was_idle) {
        daemon->slots_dirty = true;
    }
}

/* Track page: tilt left/right moves the white frame between Track/Type/Preset
 * (docs/controls.md, "Track page"; app_controller_move_track_field feeds S_FIELD). */
static bool app_daemon_handle_track_cursor_edge(app_daemon_t *daemon, uint8_t bit)
{
    s61_assert(daemon != NULL);

    if (daemon->controller.active_page != APP_PAGE_TRACK) {
        return false;
    }
    if (bit == APP_DAEMON_FLAG_BIT_CURSOR_LEFT) {
        app_controller_move_track_field(&daemon->controller, -1);
        return true;
    }
    if (bit == APP_DAEMON_FLAG_BIT_CURSOR_RIGHT) {
        app_controller_move_track_field(&daemon->controller, 1);
        return true;
    }
    return false;
}

/* Track/Mixer/Q-Links: tilt up/down shifts the visible 8-track bank, except on Mixer, where
 * up/down instead picks what the knobs move and left/right shifts the bank (docs/controls.md,
 * "4-D encoder"). */
static bool app_daemon_handle_bank_shift_edge(app_daemon_t *daemon, uint8_t bit)
{
    s61_assert(daemon != NULL);

    bool is_up_down = (bit == APP_DAEMON_FLAG_BIT_CURSOR_UP || bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    app_page_t page = daemon->controller.active_page;
    bool wants_shift = (is_up_down && (page == APP_PAGE_TRACK || page == APP_PAGE_QLINKS)) ||
        (!is_up_down && page == APP_PAGE_MIXER);
    if (!wants_shift) {
        return false;
    }

    int8_t direction =
        (bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN || bit == APP_DAEMON_FLAG_BIT_CURSOR_RIGHT) ? 1 : -1;
    app_controller_shift_track_bank(&daemon->controller, direction);
    return true;
}

/* Mixer/Clips: tilt up/down picks what the knobs move (docs/controls.md, "Knobs": the clip
 * page's knobs work as on the Mixer page, so both share controller->mixer_row). */
static bool app_daemon_handle_mixer_row_edge(app_daemon_t *daemon, uint8_t bit)
{
    s61_assert(daemon != NULL);

    bool is_up_down = (bit == APP_DAEMON_FLAG_BIT_CURSOR_UP || bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    app_page_t page = daemon->controller.active_page;
    if (!is_up_down || (page != APP_PAGE_MIXER && page != APP_PAGE_CLIPS)) {
        return false;
    }

    int8_t delta = (bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN) ? 1 : -1;
    app_controller_step_mixer_row(&daemon->controller, delta);
    return true;
}

/* Clips: tilt left/right selects a track, same as the Track page's encoder turn
 * (docs/controls.md, "4-D encoder"), so it must also tell the MPC via MSG_CMD_SELECT_TRACK. */
static bool app_daemon_handle_clips_track_select_edge(
    app_daemon_t *daemon,
    uint8_t bit,
    transport_t *transport)
{
    s61_assert(daemon != NULL);

    bool is_left_right = (bit == APP_DAEMON_FLAG_BIT_CURSOR_LEFT || bit == APP_DAEMON_FLAG_BIT_CURSOR_RIGHT);
    if (!is_left_right || daemon->controller.active_page != APP_PAGE_CLIPS) {
        return false;
    }

    uint8_t current = daemon->controller.current_track_index;
    uint8_t next_track = (bit == APP_DAEMON_FLAG_BIT_CURSOR_RIGHT)
        ? (uint8_t)((current < APP_TRACK_INDEX_MAX) ? current + 1u : current)
        : (uint8_t)((current > 0u) ? current - 1u : 0u);
    (void)app_controller_select_track(&daemon->controller, next_track, transport);
    return true;
}

/* Setup: tilt up/down picks an option (same as turn), tilt left/right switches tabs
 * (docs/controls.md, "4-D encoder"). */
static bool app_daemon_handle_setup_tilt_edge(app_daemon_t *daemon, uint8_t bit)
{
    s61_assert(daemon != NULL);

    if (daemon->controller.active_page != APP_PAGE_SETUP) {
        return false;
    }
    bool is_up_down = (bit == APP_DAEMON_FLAG_BIT_CURSOR_UP || bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    int8_t direction =
        (bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN || bit == APP_DAEMON_FLAG_BIT_CURSOR_RIGHT) ? 1 : -1;
    if (is_up_down) {
        app_setup_nav_step_row(&daemon->controller.setup_nav, direction);
        return true;
    }

    uint8_t tab_count = APP_SETUP_TAB_COUNT;
    uint8_t next_tab = (uint8_t)(
        (daemon->controller.setup_nav.tab_index + tab_count + direction) % tab_count);
    (void)app_setup_nav_select_tab(&daemon->controller.setup_nav, next_tab);
    return true;
}

static void app_daemon_handle_cursor_edge(app_daemon_t *daemon, uint8_t bit, transport_t *transport)
{
    s61_assert(daemon != NULL);
    s61_assert(
        bit >= APP_DAEMON_FLAG_BIT_CURSOR_LEFT &&
        bit <= APP_DAEMON_FLAG_BIT_CURSOR_RIGHT);

    bool handled = app_daemon_handle_track_cursor_edge(daemon, bit) ||
        app_daemon_handle_bank_shift_edge(daemon, bit) ||
        app_daemon_handle_mixer_row_edge(daemon, bit) ||
        app_daemon_handle_clips_track_select_edge(daemon, bit, transport) ||
        app_daemon_handle_setup_tilt_edge(daemon, bit);
    if (handled) {
        daemon->slots_dirty = true;
        return;
    }
    if (daemon->controller.active_page != APP_PAGE_SOUND) {
        return;
    }
    app_pages_sound_t *sound = &daemon->controller.sound;
    bool sound_handled = false;

    if (sound->active_page == APP_SOUND_PAGE_LIST &&
        sound->list.kind == APP_LIST_KIND_PROJECTS) {
        if (bit == APP_DAEMON_FLAG_BIT_CURSOR_LEFT) {
            sound_handled = app_pages_sound_project_back(sound);
        } else if (bit == APP_DAEMON_FLAG_BIT_CURSOR_UP) {
            sound_handled = app_pages_sound_scroll_list(
                sound, -(int8_t)APP_PROJECT_VISIBLE_ROWS) == APP_SOUND_OK;
        } else if (bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN) {
            sound_handled = app_pages_sound_scroll_list(
                sound, (int8_t)APP_PROJECT_VISIBLE_ROWS) == APP_SOUND_OK;
        }
    } else if (sound->active_page == APP_SOUND_PAGE_LETTERS) {
        if (bit == APP_DAEMON_FLAG_BIT_CURSOR_LEFT) {
            sound_handled = app_pages_sound_letters_backspace(sound);
        } else if (bit == APP_DAEMON_FLAG_BIT_CURSOR_RIGHT) {
            sound_handled = app_pages_sound_letters_space(sound);
        } else if (bit == APP_DAEMON_FLAG_BIT_CURSOR_UP) {
            sound_handled = app_pages_sound_letters_move_row(sound, -1) == APP_SOUND_OK;
        } else if (bit == APP_DAEMON_FLAG_BIT_CURSOR_DOWN) {
            sound_handled = app_pages_sound_letters_move_row(sound, 1) == APP_SOUND_OK;
        }
    } else if (sound->active_page == APP_SOUND_PAGE_MATRIX &&
               bit == APP_DAEMON_FLAG_BIT_CURSOR_LEFT) {
        sound_handled = app_pages_sound_matrix_back(sound);
    }

    if (sound_handled) {
        daemon->slots_dirty = true;
    }
}

static void app_daemon_handle_knob_touch(
    app_daemon_t *daemon,
    uint8_t bit,
    bool is_set)
{
    s61_assert(daemon != NULL);
    s61_assert(
        bit >= APP_DAEMON_FLAG_BIT_KNOB_TOUCH_FIRST &&
        bit <= APP_DAEMON_FLAG_BIT_KNOB_TOUCH_LAST);

    uint8_t knob_index = (uint8_t)(APP_DAEMON_FLAG_BIT_KNOB_TOUCH_LAST - bit);
    s61_assert(knob_index < APP_SOUND_KNOB_COUNT);

    uint8_t focus = is_set ? knob_index : APP_SOUND_FOCUS_NONE;
    (void)app_pages_sound_set_knob_focus(&daemon->controller.sound, focus);
    daemon->slots_dirty = true;
}

/* Maps an S61 HID cursor-tilt bit to the mpc.controlSurface nav button MSG_CMD_NAV_BUTTON
 * forwards (protocol_layouts.h: the cursor IDs are not laid out in HID bit order). */
static uint8_t app_daemon_nav_button_for_cursor_bit(uint8_t bit)
{
    switch (bit) {
    case APP_DAEMON_FLAG_BIT_CURSOR_LEFT: return APP_NAV_BTN_CURSOR_LEFT;
    case APP_DAEMON_FLAG_BIT_CURSOR_UP: return APP_NAV_BTN_CURSOR_UP;
    case APP_DAEMON_FLAG_BIT_CURSOR_DOWN: return APP_NAV_BTN_CURSOR_DOWN;
    default: return APP_NAV_BTN_CURSOR_RIGHT;
    }
}

/* docs/controls.md, "4-D encoder": Shift, an open MPC popup, or one of the MPC's own unmapped
 * pages turns a tilt press into mpc.controlSurface cursor navigation instead of local S61
 * navigation (see app_controller_is_mpc_mode_active). Release edges are not forwarded: the
 * MPC SDK's cursor buttons are momentary, matching this driver's press-only tilt handling
 * everywhere else (app_controller_move_track_field and friends). */
static app_daemon_status_t app_daemon_dispatch_cursor_edge(
    app_daemon_t *daemon,
    uint8_t bit,
    bool is_set)
{
    s61_assert(daemon != NULL);

    if (!is_set) {
        return APP_DAEMON_OK;
    }
    if (app_controller_is_mpc_mode_active(&daemon->controller)) {
        app_controller_status_t ctrl_st = app_controller_send_nav_button(
            daemon->transport, app_daemon_nav_button_for_cursor_bit(bit), true);
        return (ctrl_st == APP_CONTROLLER_ERR_TRANSPORT) ? APP_DAEMON_ERR_TRANSPORT : APP_DAEMON_OK;
    }
    app_daemon_handle_cursor_edge(daemon, bit, daemon->transport);
    return APP_DAEMON_OK;
}

/* Fixed Velocity swallows the key's real velocity; the Lua-side zero-double-note fix
 * (CMD_SWALLOW_KEYS) must start and stop swallowing the raw key in lockstep. */
static void app_daemon_toggle_fixed_velocity(app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);

    uint8_t target = daemon->controller.shift_held
        ? APP_DAEMON_FIXED_VEL_HALF
        : APP_DAEMON_FIXED_VEL_FULL;
    bool was_active = daemon->fixed_velocity > 0u;
    daemon->fixed_velocity = (daemon->fixed_velocity == target) ? 0u : target;
    bool is_active = daemon->fixed_velocity > 0u;
    if (is_active != was_active) {
        (void)app_controller_send_swallow_keys(daemon->transport, is_active);
    }
}

static app_daemon_status_t app_daemon_dispatch_flag_edge(
    app_daemon_t *daemon,
    uint8_t bit,
    bool is_set,
    bool *encoder_pushed_edge_out)
{
    s61_assert(daemon != NULL);
    s61_assert(bit < APP_DAEMON_HID_FLAG_BITS);
    s61_assert(encoder_pushed_edge_out != NULL);

    app_daemon_note_hid_activity(daemon);

    if (bit == APP_DAEMON_FLAG_BIT_ENCODER_PUSH) {
        if (is_set) {
            *encoder_pushed_edge_out = true;
        }
        return APP_DAEMON_OK;
    }
    if (bit == APP_DAEMON_FLAG_BIT_ENCODER_TOUCH) {
        app_controller_set_encoder_touch(&daemon->controller, is_set);
        daemon->slots_dirty = true;
        return APP_DAEMON_OK;
    }
    if (bit >= APP_DAEMON_FLAG_BIT_CURSOR_LEFT &&
        bit <= APP_DAEMON_FLAG_BIT_CURSOR_RIGHT) {
        return app_daemon_dispatch_cursor_edge(daemon, bit, is_set);
    }
    if (bit >= APP_DAEMON_FLAG_BIT_KNOB_TOUCH_FIRST &&
        bit <= APP_DAEMON_FLAG_BIT_KNOB_TOUCH_LAST) {
        app_daemon_handle_knob_touch(daemon, bit, is_set);
        return APP_DAEMON_OK;
    }

    uint8_t button_id = app_daemon_map_flag_bit(bit);
    if (button_id >= APP_BTN_COUNT) {
        return APP_DAEMON_OK;
    }
    if (button_id == APP_BTN_FIXED_VEL && is_set) {
        app_daemon_toggle_fixed_velocity(daemon);
    }

    app_controller_status_t ctrl_st = app_controller_on_button(
        &daemon->controller,
        button_id,
        is_set,
        daemon->transport);
    daemon->slots_dirty = true;
    return (ctrl_st == APP_CONTROLLER_ERR_TRANSPORT)
        ? APP_DAEMON_ERR_TRANSPORT
        : APP_DAEMON_OK;
}

static app_daemon_status_t app_daemon_process_buttons(
    app_daemon_t *daemon,
    const uint8_t new_flags[APP_DAEMON_HID_FLAG_BYTES],
    bool *encoder_pushed_edge_out)
{
    s61_assert(daemon != NULL);
    s61_assert(new_flags != NULL);
    s61_assert(encoder_pushed_edge_out != NULL);

    *encoder_pushed_edge_out = false;
    app_daemon_status_t status = APP_DAEMON_OK;

    for (uint8_t bit = 0u; bit < APP_DAEMON_HID_FLAG_BITS; bit++) {
        bool was_set = app_daemon_flag_is_set(daemon->prev_flag_bytes, bit);
        bool is_set = app_daemon_flag_is_set(new_flags, bit);
        if (was_set == is_set) {
            continue;
        }
        app_daemon_status_t edge_st = app_daemon_dispatch_flag_edge(
            daemon, bit, is_set, encoder_pushed_edge_out);
        if (edge_st != APP_DAEMON_OK) {
            status = edge_st;
        }
    }

    (void)memcpy(daemon->prev_flag_bytes, new_flags, APP_DAEMON_HID_FLAG_BYTES);
    return status;
}

static app_daemon_status_t app_daemon_process_knobs(
    app_daemon_t *daemon,
    const uint16_t raw_positions[APP_BANK_TRACK_COUNT])
{
    s61_assert(daemon != NULL);
    s61_assert(raw_positions != NULL);

    app_daemon_status_t status = APP_DAEMON_OK;
    for (uint8_t knob_index = 0u; knob_index < APP_BANK_TRACK_COUNT; knob_index++) {
        uint16_t curr_pos = raw_positions[knob_index];
        s61_assert(curr_pos < APP_DAEMON_KNOB_RANGE);

        int8_t clicks = app_daemon_knob_clicks(daemon->prev_knob_positions[knob_index], curr_pos);
        if (clicks == 0) {
            continue;
        }
        app_daemon_note_hid_activity(daemon);

        int32_t advanced = (int32_t)daemon->prev_knob_positions[knob_index] +
            ((int32_t)clicks * (int32_t)APP_DAEMON_KNOB_COUNTS_PER_CLICK) +
            (int32_t)APP_DAEMON_KNOB_RANGE;
        daemon->prev_knob_positions[knob_index] =
            (uint16_t)(advanced % (int32_t)APP_DAEMON_KNOB_RANGE);

        app_controller_status_t ctrl_st = app_controller_on_knob(
            &daemon->controller,
            knob_index,
            clicks,
            daemon->transport);
        daemon->slots_dirty = true;
        if (ctrl_st == APP_CONTROLLER_ERR_TRANSPORT) {
            status = APP_DAEMON_ERR_TRANSPORT;
        }
    }

    return status;
}

static app_daemon_status_t app_daemon_process_controls_report(
    app_daemon_t *daemon,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len)
{
    s61_assert(daemon != NULL);
    s61_assert(report_bytes != NULL);
    s61_assert(report_bytes_len >= APP_DAEMON_HID_CONTROLS_BYTES_MIN);

    uint8_t enc_raw = (uint8_t)(report_bytes[APP_DAEMON_HID_ENCODER_OFFSET] &
        APP_DAEMON_ENCODER_MASK);
    uint16_t raw_positions[APP_BANK_TRACK_COUNT];
    for (uint8_t knob_index = 0u; knob_index < APP_BANK_TRACK_COUNT; knob_index++) {
        uint16_t offset = (uint16_t)(APP_DAEMON_HID_KNOB_OFFSET + (knob_index * 2u));
        uint16_t raw_val = app_daemon_read_u16_le(&report_bytes[offset]);
        raw_positions[knob_index] = (uint16_t)(raw_val % APP_DAEMON_KNOB_RANGE);
    }

    if (!daemon->hid_state_initialized) {
        daemon->prev_encoder_raw = enc_raw;
        (void)memcpy(daemon->prev_knob_positions, raw_positions, sizeof(raw_positions));
        daemon->hid_state_initialized = true;
    }

    if (report_bytes_len > APP_DAEMON_HID_FIRST_KEY_OFFSET) {
        uint8_t first_key = report_bytes[APP_DAEMON_HID_FIRST_KEY_OFFSET];
        if (first_key < APP_MIDI_NOTE_COUNT &&
            first_key != daemon->controller.lights.base_midi_note) {
            app_lights_set_base_note(&daemon->controller.lights, first_key);
        }
    }

    bool enc_pushed = false;
    app_daemon_status_t btn_status =
        app_daemon_process_buttons(daemon, &report_bytes[1], &enc_pushed);

    int32_t enc_delta =
        (int32_t)((enc_raw - daemon->prev_encoder_raw) & APP_DAEMON_ENCODER_MASK);
    if (enc_delta >= 8) {
        enc_delta -= 16;
    }
    daemon->prev_encoder_raw = enc_raw;

    app_daemon_status_t enc_status = APP_DAEMON_OK;
    if (enc_delta != 0 || enc_pushed) {
        app_daemon_note_hid_activity(daemon);
        app_controller_status_t ctrl_st = app_controller_on_encoder(
            &daemon->controller,
            (int8_t)enc_delta,
            enc_pushed,
            daemon->transport);
        daemon->slots_dirty = true;
        if (ctrl_st == APP_CONTROLLER_ERR_TRANSPORT) {
            enc_status = APP_DAEMON_ERR_TRANSPORT;
        }
    }

    app_daemon_status_t knob_status = app_daemon_process_knobs(daemon, raw_positions);
    if (btn_status != APP_DAEMON_OK) {
        return btn_status;
    }
    if (enc_status != APP_DAEMON_OK) {
        return enc_status;
    }
    return knob_status;
}

static void app_daemon_apply_strip_position(app_daemon_t *daemon, uint16_t position)
{
    s61_assert(daemon != NULL);
    s61_assert(position <= APP_DAEMON_STRIP_RANGE);

    uint8_t strip_value = 0u;
    if (position > 0u) {
        uint32_t scaled = 1u + (((uint32_t)(position - 1u) * (APP_DAEMON_STRIP_VALUE_MAX - 1u)) /
            (APP_DAEMON_STRIP_RANGE - 1u));
        strip_value = (uint8_t)scaled;
    }

    daemon->strip_last_sent_pos = position;
    if (strip_value == daemon->strip_last_value) {
        return;
    }

    app_daemon_note_hid_activity(daemon);
    daemon->strip_last_value = strip_value;
    if (strip_value == 0u) {
        for (uint8_t idx = 0u; idx < APP_LIGHTS_STRIP_COUNT; idx++) {
            app_lights_set_button(
                &daemon->controller.lights,
                (uint8_t)(APP_LIGHTS_STRIP_FIRST_INDEX + idx),
                APP_LIGHTS_COLOR_OFF);
        }
    } else {
        uint8_t bar_pos = (uint8_t)(((uint32_t)(strip_value - 1u) *
            (APP_LIGHTS_STRIP_COUNT - 1u)) / (APP_DAEMON_STRIP_VALUE_MAX - 1u));
        app_lights_set_strip_bar(
            &daemon->controller.lights,
            bar_pos,
            APP_LIGHTS_COLOR_WHITE_BRIGHT);
    }
    (void)app_controller_on_strip(
        &daemon->controller,
        strip_value,
        strip_value > 0u,
        daemon->transport);
    daemon->slots_dirty = true;
}

static void app_daemon_process_strip_report(
    app_daemon_t *daemon,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len)
{
    s61_assert(daemon != NULL);
    s61_assert(report_bytes != NULL);
    s61_assert(report_bytes_len >= APP_DAEMON_HID_STRIP_BYTES_MIN);

    uint16_t position = app_daemon_read_u16_le(&report_bytes[APP_DAEMON_HID_STRIP_OFFSET]);
    if (position > APP_DAEMON_STRIP_RANGE) {
        position = APP_DAEMON_STRIP_RANGE;
    }

    if (position == 0u || daemon->strip_last_value == 0u) {
        daemon->strip_pending_pos = 0u;
        app_daemon_apply_strip_position(daemon, position);
        return;
    }

    uint16_t moved = (daemon->strip_pending_pos > daemon->strip_last_sent_pos)
        ? (uint16_t)(daemon->strip_pending_pos - daemon->strip_last_sent_pos)
        : (uint16_t)(daemon->strip_last_sent_pos - daemon->strip_pending_pos);

    if (daemon->strip_pending_pos > 0u &&
        (moved >= APP_DAEMON_STRIP_TREMBLE_PLAY ||
         daemon->strip_pending_pos == 1u ||
         daemon->strip_pending_pos == APP_DAEMON_STRIP_RANGE)) {
        app_daemon_apply_strip_position(daemon, daemon->strip_pending_pos);
    }
    daemon->strip_pending_pos = position;
}

static app_daemon_status_t app_daemon_flush_outputs(app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);
    app_daemon_assert_invariants(daemon);

    if (daemon->slots_dirty && daemon->slot_sink != NULL) {
        app_controller_render_slots(
            &daemon->controller,
            daemon->slot_sink,
            daemon->slot_sink_ctx);
        daemon->slots_dirty = false;
        daemon->slot_renders++;
    }

    if (daemon->hid_send == NULL) {
        daemon->lights_force_flush = false;
        return APP_DAEMON_OK;
    }

    bool force = daemon->lights_force_flush;
    bool btn_dirty = app_lights_build_button_report(
        &daemon->controller.lights,
        daemon->tx_button_report,
        force);
    if (btn_dirty) {
        if (!daemon->hid_send(
                daemon->hid_send_ctx,
                daemon->tx_button_report,
                APP_LIGHTS_BUTTON_REPORT_BYTES)) {
            daemon->lights_force_flush = true;
            return APP_DAEMON_ERR_IO;
        }
        daemon->hid_led_flushes++;
    }

    if (app_lights_build_key_report(&daemon->controller.lights, daemon->tx_key_report, force)) {
        if (!daemon->hid_send(
                daemon->hid_send_ctx,
                daemon->tx_key_report,
                APP_LIGHTS_KEY_REPORT_BYTES)) {
            daemon->lights_force_flush = true;
            return APP_DAEMON_ERR_IO;
        }
        daemon->hid_led_flushes++;
    }

    daemon->lights_force_flush = false;
    return APP_DAEMON_OK;
}

void app_daemon_init(
    app_daemon_t *daemon,
    const app_daemon_config_t *config)
{
    s61_assert(daemon != NULL);
    s61_assert(config != NULL);
    s61_assert(config->transport != NULL);
    s61_assert(
        config->key_count == APP_KEY_COUNT_S49 || config->key_count == APP_KEY_COUNT_S61);
    s61_assert(config->base_midi_note < APP_MIDI_NOTE_COUNT);

    (void)memset(daemon, 0, sizeof(*daemon));
    daemon->transport = config->transport;
    daemon->slot_sink = config->slot_sink;
    daemon->slot_sink_ctx = config->slot_sink_ctx;
    daemon->hid_send = config->hid_send;
    daemon->hid_send_ctx = config->hid_send_ctx;

    app_controller_init(&daemon->controller, config->key_count, config->base_midi_note);
    app_daemon_reset_hid_state(daemon);
    app_lights_set_base_note(&daemon->controller.lights, 36u);
    daemon->slots_dirty = true;
    daemon->lights_force_flush = true;

    app_daemon_assert_invariants(daemon);
}

app_daemon_status_t app_daemon_on_hid_report(
    app_daemon_t *daemon,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len)
{
    s61_assert(daemon != NULL);
    s61_assert(report_bytes != NULL);
    app_daemon_assert_invariants(daemon);

    if (report_bytes_len == 0u) {
        daemon->hid_reports_ignored++;
        return APP_DAEMON_ERR_MALFORMED;
    }

    uint8_t report_id = report_bytes[0];
    if (report_id == APP_DAEMON_HID_REPORT_CONTROLS_ID) {
        if (report_bytes_len < APP_DAEMON_HID_CONTROLS_BYTES_MIN) {
            daemon->hid_reports_ignored++;
            return APP_DAEMON_ERR_MALFORMED;
        }
        daemon->hid_reports_handled++;
        app_daemon_status_t status =
            app_daemon_process_controls_report(daemon, report_bytes, report_bytes_len);
        app_daemon_assert_invariants(daemon);
        return status;
    }

    if (report_id == APP_DAEMON_HID_REPORT_STRIP_ID) {
        if (report_bytes_len < APP_DAEMON_HID_STRIP_BYTES_MIN) {
            daemon->hid_reports_ignored++;
            return APP_DAEMON_ERR_MALFORMED;
        }
        daemon->hid_reports_handled++;
        app_daemon_process_strip_report(daemon, report_bytes, report_bytes_len);
        app_daemon_assert_invariants(daemon);
        return APP_DAEMON_OK;
    }

    daemon->hid_reports_ignored++;
    return APP_DAEMON_OK;
}

app_daemon_status_t app_daemon_step(app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);
    app_daemon_assert_invariants(daemon);

    app_daemon_status_t transport_err = APP_DAEMON_OK;

    for (uint32_t msg_index = 0u; msg_index < APP_DAEMON_RECV_BUDGET_MAX; msg_index++) {
        transport_message_t rx_msg;
        transport_status_t rx_status = transport_recv(daemon->transport, &rx_msg);

        if (rx_status == TRANSPORT_STATUS_EMPTY) {
            break;
        }
        if (rx_status == TRANSPORT_STATUS_DISCONNECTED || rx_status == TRANSPORT_STATUS_ERR_IO) {
            /* Fixed Velocity must not stay swallowing keys across a lost connection; best
             * effort since the transport is already going away. */
            if (rx_status == TRANSPORT_STATUS_DISCONNECTED && daemon->fixed_velocity > 0u) {
                daemon->fixed_velocity = 0u;
                daemon->controller.fixed_vel_active = false;
                (void)app_controller_send_swallow_keys(daemon->transport, false);
            }
            transport_err = APP_DAEMON_ERR_TRANSPORT;
            break;
        }
        if (rx_status != TRANSPORT_STATUS_OK) {
            daemon->rx_messages_malformed++;
            continue;
        }

        app_controller_status_t ctrl_st =
            app_controller_handle_message(&daemon->controller, &rx_msg, daemon->transport);
        if (ctrl_st == APP_CONTROLLER_OK) {
            daemon->rx_messages_handled++;
            daemon->slots_dirty = true;
        } else if (ctrl_st == APP_CONTROLLER_ERR_TRANSPORT) {
            transport_err = APP_DAEMON_ERR_TRANSPORT;
            break;
        } else {
            daemon->rx_messages_malformed++;
        }
    }

    app_daemon_status_t flush_status = app_daemon_flush_outputs(daemon);
    app_daemon_assert_invariants(daemon);
    return (transport_err != APP_DAEMON_OK) ? transport_err : flush_status;
}

app_daemon_status_t app_daemon_on_usb_reconnect(app_daemon_t *daemon)
{
    s61_assert(daemon != NULL);
    app_daemon_assert_invariants(daemon);

    app_daemon_reset_hid_state(daemon);
    app_lights_set_base_note(&daemon->controller.lights, 36u);
    daemon->slots_dirty = true;
    daemon->lights_force_flush = true;

    app_daemon_status_t status = app_daemon_flush_outputs(daemon);
    app_daemon_assert_invariants(daemon);
    return status;
}
