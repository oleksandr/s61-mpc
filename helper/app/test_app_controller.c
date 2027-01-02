#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_controller.h"
#include "s61_assert.h"
#include "screens.h"
#include "transport.h"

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
    size_t text_len = strlen(text);
    if (text_len >= APP_SLOT_TEXT_BYTES_MAX) {
        text_len = APP_SLOT_TEXT_BYTES_MAX - 1u;
    }
    (void)memcpy(cap->slots[slot], text, text_len);
    cap->slots[slot][text_len] = '\0';
    cap->seen[slot] = true;
}

static void test_capture_reset(test_slot_capture_t *cap)
{
    s61_assert(cap != NULL);
    (void)memset(cap, 0, sizeof(*cap));
}

static void test_put_u16_le(uint8_t *target, uint16_t value)
{
    s61_assert(target != NULL);
    target[0] = (uint8_t)(value & 0xFFu);
    target[1] = (uint8_t)((value >> 8u) & 0xFFu);
}

static void test_put_u32_le(uint8_t *target, uint32_t value)
{
    s61_assert(target != NULL);
    target[0] = (uint8_t)(value & 0xFFu);
    target[1] = (uint8_t)((value >> 8u) & 0xFFu);
    target[2] = (uint8_t)((value >> 16u) & 0xFFu);
    target[3] = (uint8_t)((value >> 24u) & 0xFFu);
}

static void test_send_and_handle(
    app_controller_t *controller,
    transport_t *mpc_side,
    transport_t *ctrl_side,
    const transport_message_t *tx_msg,
    app_controller_status_t expected_status)
{
    s61_assert(controller != NULL);
    s61_assert(mpc_side != NULL);
    s61_assert(ctrl_side != NULL);
    s61_assert(tx_msg != NULL);

    s61_assert(transport_send(mpc_side, tx_msg) == TRANSPORT_STATUS_OK);
    transport_message_t rx_msg;
    s61_assert(transport_recv(ctrl_side, &rx_msg) == TRANSPORT_STATUS_OK);
    app_controller_status_t status = app_controller_handle_message(controller, &rx_msg, ctrl_side);
    s61_assert(status == expected_status);
}

static void test_press_ok(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *ctrl_side)
{
    s61_assert(controller != NULL);
    s61_assert(ctrl_side != NULL);
    app_controller_status_t st =
        app_controller_on_button(controller, button_id, pressed, ctrl_side);
    s61_assert(st == APP_CONTROLLER_OK);
}

static void test_handshake_and_ping_pong(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    s61_assert(!ctrl.handshake_done);

    /* Reject malformed HELLO (wrong version). */
    transport_message_t bad_hello = {MSG_HELLO, 3u, {0x02u, 0x01u, 0x00u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &bad_hello, APP_CONTROLLER_ERR_MALFORMED);
    s61_assert(!ctrl.handshake_done);

    /* Valid HELLO. */
    transport_message_t hello = {MSG_HELLO, 3u, {PROTOCOL_VERSION_V1, 0x01u, 0x00u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &hello, APP_CONTROLLER_OK);
    s61_assert(ctrl.handshake_done);
    s61_assert(ctrl.peer_api_version == 0x01u);

    /* The handshake answers with the helper's options so the MPC script can mirror them. */
    transport_message_t sync;
    s61_assert(transport_recv(&mpc_side, &sync) == TRANSPORT_STATUS_OK);
    s61_assert(sync.message_type == MSG_SETUP_OPTIONS_SYNC);
    app_options_t mirrored;
    app_options_init(&mirrored);
    s61_assert(
        app_options_decode_sync(&mirrored, sync.payload_bytes, sync.payload_bytes_len) ==
        APP_OPTIONS_OK);
    /* MSG_SETUP_OPTIONS_SYNC only carries the original APP_OPTION_SYNC_COUNT_MAX slots. */
    s61_assert(memcmp(mirrored.values, ctrl.options.values, APP_OPTION_SYNC_COUNT_MAX) == 0);
    s61_assert(transport_recv(&mpc_side, &sync) == TRANSPORT_STATUS_EMPTY);
    /* PING -> PONG echo over transport_mem_pair_t. */
    transport_message_t ping = {MSG_PING, 4u, {0xDEu, 0xADu, 0xBEu, 0xEFu}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &ping, APP_CONTROLLER_OK);

    transport_message_t pong;
    s61_assert(transport_recv(&mpc_side, &pong) == TRANSPORT_STATUS_OK);
    s61_assert(pong.message_type == MSG_PONG);
    s61_assert(pong.payload_bytes_len == 4u);
    s61_assert(memcmp(pong.payload_bytes, ping.payload_bytes, 4u) == 0);
}

static void test_state_ingestion_transport_track(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Transport state: playing + loop, 128.50 BPM, 4800 ticks (bar 2, beat 2, tick 0). */
    transport_message_t tr_msg;
    (void)memset(&tr_msg, 0, sizeof(tr_msg));
    tr_msg.message_type = MSG_STATE_TRANSPORT;
    tr_msg.payload_bytes_len = 7u;
    tr_msg.payload_bytes[0] = (uint8_t)(APP_TRANSPORT_FLAG_PLAYING | APP_TRANSPORT_FLAG_LOOP);
    test_put_u16_le(&tr_msg.payload_bytes[1], 12850u);
    test_put_u32_le(&tr_msg.payload_bytes[3], 4800u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &tr_msg, APP_CONTROLLER_OK);

    s61_assert(ctrl.transport_playing);
    s61_assert(ctrl.transport_loop);
    s61_assert(ctrl.tempo_bpm_x10 == 1285u);
    s61_assert(ctrl.bar_number == 2u);
    s61_assert(ctrl.beat_number == 2u);
    s61_assert(ctrl.tick_number == 0u);

    /* Track state: track 2, solo + armed, vol 110, pan 40, name "LeadSynth". */
    const char *name = "LeadSynth";
    transport_message_t tk_msg;
    (void)memset(&tk_msg, 0, sizeof(tk_msg));
    tk_msg.message_type = MSG_STATE_TRACK;
    tk_msg.payload_bytes[0] = 2u;
    tk_msg.payload_bytes[1] = (uint8_t)(APP_TRACK_FLAG_SOLO | APP_TRACK_FLAG_ARMED);
    tk_msg.payload_bytes[2] = 110u;
    tk_msg.payload_bytes[3] = 40u;
    tk_msg.payload_bytes[4] = (uint8_t)strlen(name);
    (void)memcpy(&tk_msg.payload_bytes[5], name, strlen(name));
    tk_msg.payload_bytes_len = (uint16_t)(5u + strlen(name));
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &tk_msg, APP_CONTROLLER_OK);

    s61_assert(ctrl.current_track_index == 2u);
    s61_assert(ctrl.track_bank[2].is_used);
    s61_assert(ctrl.track_bank[2].volume_u8 == 110u);
    s61_assert(ctrl.track_bank[2].pan_u8 == 40u);
    s61_assert(strcmp(ctrl.track_bank[2].name, "LeadSynth") == 0);
}

static void test_dynamic_time_signature(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    s61_assert(ctrl.ticks_per_beat == APP_TICKS_PER_BEAT);
    s61_assert(ctrl.beats_per_bar == APP_BEATS_PER_BAR);

    /* 3/4 at 96 ticks/beat (MPC's "Display Resolution"): 200 ticks -> bar 1, beat 3, tick 8. */
    app_controller_set_time_signature(&ctrl, 96u, 3u);
    s61_assert(ctrl.ticks_per_beat == 96u);
    s61_assert(ctrl.beats_per_bar == 3u);

    transport_message_t tr_msg;
    (void)memset(&tr_msg, 0, sizeof(tr_msg));
    tr_msg.message_type = MSG_STATE_TRANSPORT;
    tr_msg.payload_bytes_len = 7u;
    test_put_u16_le(&tr_msg.payload_bytes[1], 1200u);
    test_put_u32_le(&tr_msg.payload_bytes[3], 200u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &tr_msg, APP_CONTROLLER_OK);

    s61_assert(ctrl.bar_number == 1u);
    s61_assert(ctrl.beat_number == 3u);
    s61_assert(ctrl.tick_number == 8u);

    /* Zero arguments are rejected; the signature in force is unchanged. */
    app_controller_set_time_signature(&ctrl, 0u, 4u);
    app_controller_set_time_signature(&ctrl, 960u, 0u);
    s61_assert(ctrl.ticks_per_beat == 96u);
    s61_assert(ctrl.beats_per_bar == 3u);

    /* MSG_STATE_TIME_SIGNATURE (6/8 at 240 ticks/beat) feeds the same local state. */
    transport_message_t ts_msg;
    (void)memset(&ts_msg, 0, sizeof(ts_msg));
    ts_msg.message_type = MSG_STATE_TIME_SIGNATURE;
    ts_msg.payload_bytes[LAYOUT_STATE_TIME_SIGNATURE_BEATS_PER_BAR_OFFSET] = 6u;
    test_put_u16_le(
        &ts_msg.payload_bytes[LAYOUT_STATE_TIME_SIGNATURE_TICKS_PER_BEAT_OFFSET], 240u);
    ts_msg.payload_bytes_len = LAYOUT_STATE_TIME_SIGNATURE_HEADER_BYTES;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &ts_msg, APP_CONTROLLER_OK);
    s61_assert(ctrl.ticks_per_beat == 240u);
    s61_assert(ctrl.beats_per_bar == 6u);

    /* A truncated payload is rejected. */
    ts_msg.payload_bytes_len = LAYOUT_STATE_TIME_SIGNATURE_HEADER_BYTES - 1u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &ts_msg, APP_CONTROLLER_ERR_MALFORMED);
}

static void test_state_ingestion_mixer_qlink(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Q-Link state: index 9, value 77, name "Cutoff". */
    const char *qname = "Cutoff";
    transport_message_t ql_msg;
    (void)memset(&ql_msg, 0, sizeof(ql_msg));
    ql_msg.message_type = MSG_STATE_QLINK;
    ql_msg.payload_bytes[0] = 9u;
    ql_msg.payload_bytes[1] = 77u;
    ql_msg.payload_bytes[2] = (uint8_t)strlen(qname);
    (void)memcpy(&ql_msg.payload_bytes[3], qname, strlen(qname));
    ql_msg.payload_bytes_len = (uint16_t)(3u + strlen(qname));
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &ql_msg, APP_CONTROLLER_OK);

    s61_assert(ctrl.qlinks[9].is_used);
    s61_assert(ctrl.qlinks[9].value_u8 == 77u);
    s61_assert(strcmp(ctrl.qlinks[9].name, "Cutoff") == 0);

    /* Mixer state: first track 8, 2 tracks, each an 8-byte record (flags, volume, pan, monitor,
     * send 1-4). */
    transport_message_t mx_msg;
    (void)memset(&mx_msg, 0, sizeof(mx_msg));
    mx_msg.message_type = MSG_STATE_MIXER;
    mx_msg.payload_bytes[LAYOUT_STATE_MIXER_FIRST_TRACK_OFFSET] = 8u;
    mx_msg.payload_bytes[LAYOUT_STATE_MIXER_TRACK_COUNT_OFFSET] = 2u;
    uint16_t rec0 = LAYOUT_STATE_MIXER_HEADER_BYTES;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_FLAGS_OFFSET] = APP_TRACK_FLAG_MUTE;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] = 80u;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET] = 64u;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_MONITOR_OFFSET] = 2u;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_SEND_1_OFFSET] = 127u;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_SEND_2_OFFSET] = 0u;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_SEND_3_OFFSET] = 10u;
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_SEND_4_OFFSET] = 20u;
    uint16_t rec1 = (uint16_t)(LAYOUT_STATE_MIXER_HEADER_BYTES + LAYOUT_STATE_MIXER_RECORD_BYTES);
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_FLAGS_OFFSET] = 0u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] = 95u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET] = 100u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_MONITOR_OFFSET] = 1u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_SEND_1_OFFSET] = 5u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_SEND_2_OFFSET] = 6u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_SEND_3_OFFSET] = 7u;
    mx_msg.payload_bytes[rec1 + LAYOUT_STATE_MIXER_RECORD_SEND_4_OFFSET] = 8u;
    mx_msg.payload_bytes_len = (uint16_t)(
        LAYOUT_STATE_MIXER_HEADER_BYTES + (2u * LAYOUT_STATE_MIXER_RECORD_BYTES));
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &mx_msg, APP_CONTROLLER_OK);

    s61_assert(ctrl.first_track_index == 8u);
    s61_assert(ctrl.track_bank[0].volume_u8 == 80u);
    s61_assert(ctrl.track_bank[1].pan_u8 == 100u);
    /* Task A.1/A.2: real Monitor/Send data lands on the track slot, not stale placeholders. */
    s61_assert(ctrl.track_bank[0].monitor_u8 == 2u);
    s61_assert(ctrl.track_bank[0].send_u8[0] == 127u);
    s61_assert(ctrl.track_bank[0].send_u8[3] == 20u);
    s61_assert(ctrl.track_bank[1].monitor_u8 == 1u);
    s61_assert(ctrl.track_bank[1].send_u8[1] == 6u);

    /* Out-of-range volume in Mixer state is rejected. */
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] = 200u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &mx_msg, APP_CONTROLLER_ERR_RANGE);
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] = 80u;

    /* Out-of-range monitor mode in Mixer state is rejected too. */
    mx_msg.payload_bytes[rec0 + LAYOUT_STATE_MIXER_RECORD_MONITOR_OFFSET] = APP_MONITOR_MODE_MAX + 1u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &mx_msg, APP_CONTROLLER_ERR_RANGE);
}

static void test_buttons_pages_and_leds(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Play button emits MSG_CMD_PRESS_BUTTON. */
    test_press_ok(&ctrl, APP_BTN_PLAY, true, &ctrl_side);
    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PLAY);
    s61_assert(rx.payload_bytes[1] == 1u);

    /* Shift + Record emits Overdub. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    s61_assert(ctrl.shift_held);
    test_press_ok(&ctrl, APP_BTN_RECORD, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_OVERDUB);

    /* Mixer + Shift + F2 emits Mute toggle. Release Shift first: held, APP_BTN_PAGE_MIXER
     * means Shift+Mixer (docs/controls.md, "Buttons": Out1/2 jump / Pad Mixer), not a plain
     * page switch. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_MIXER);
    /* Plain Mixer also taps the MPC's own Mixer button (docs/controls.md, "Mixer"). */
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_MIXER);
    s61_assert(rx.payload_bytes[1] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[1] == 0u);

    /* APP_OPTION_SHIFT_KEYS defaults to "Record arm" (index 0u), so Shift + F2 on the Mixer page
     * arms track 1 by default, not Mute. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_F2, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 1u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_RECORD_ARM);
    s61_assert(rx.payload_bytes[2] == 1u);

    /* Release Shift, switch to Clips, press F3 -> MSG_CMD_LAUNCH_CLIP. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    s61_assert(!ctrl.shift_held);
    test_press_ok(&ctrl, APP_BTN_PAGE_CLIPS, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_F3, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_LAUNCH_CLIP);
    s61_assert(rx.payload_bytes[0] == 2u);
    s61_assert(rx.payload_bytes[1] == 0u);

    /* Verify LED report reflects active Clips page and encoder mode toggle. */
    test_press_ok(&ctrl, APP_BTN_ENCODER_MODE, true, &ctrl_side);
    s61_assert(ctrl.encoder_mpc_mode);
    uint8_t led_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    s61_assert(app_lights_build_button_report(&ctrl.lights, led_report, true));
    s61_assert(led_report[1u + APP_LED_PAGE_CLIPS] == APP_LIGHTS_COLOR_WHITE_BRIGHT);
    uint8_t expected_red = (uint8_t)(APP_LIGHTS_COLOR_RED_HUE * 4u + 3u);
    s61_assert(led_report[1u + APP_LIGHTS_ENCODER_UP_INDEX] == expected_red);
}

static void test_knobs_coarse_and_fine(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Mixer volume: default 100, coarse +2 -> 108, Shift fine +2 -> 110. */
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    transport_message_t rx;
    /* Plain Mixer also taps the MPC's own Mixer button (docs/controls.md, "Mixer"); drain the
     * press/release pair before checking the knob's own message. */
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_MIXER);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    s61_assert(app_controller_on_knob(&ctrl, 1u, 2, &ctrl_side) == APP_CONTROLLER_OK);

    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 1u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_VOLUME);
    s61_assert(rx.payload_bytes[2] == 108u);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    s61_assert(app_controller_on_knob(&ctrl, 1u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[2] == 110u);

    /* Q-Links page 1 (9-16) with Shift held -> fine_mode = 1, qlink_index = 9. */
    test_press_ok(&ctrl, APP_BTN_PAGE_QLINKS, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_QLINK_PAGE, true, &ctrl_side);
    s61_assert(ctrl.qlink_page_index == 1u);
    s61_assert(app_controller_on_knob(&ctrl, 1u, 3, &ctrl_side) == APP_CONTROLLER_OK);

    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_ROTATE_QLINK);
    s61_assert(rx.payload_bytes[0] == 9u);
    s61_assert(rx.payload_bytes[1] == 3u);
    s61_assert(rx.payload_bytes[2] == 1u);

    /* Release Shift -> fine_mode = 0. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    s61_assert(app_controller_on_knob(&ctrl, 1u, -2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_ROTATE_QLINK);
    s61_assert(rx.payload_bytes[0] == 9u);
    s61_assert((int8_t)rx.payload_bytes[1] == -2);
    s61_assert(rx.payload_bytes[2] == 0u);
}

static void test_track_page_eight_knobs(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.track_bank[0].volume_u8 = 100u;
    ctrl.track_bank[0].pan_u8 = 64u;
    ctrl.track_bank[0].monitor_u8 = 1u;
    ctrl.track_bank[0].send_u8[0] = 127u;

    /* Knob 0 (Preset) on a non-Audio track taps Preset Up/Down; it never sends TRACK_PARAM
     * (the old bug: knob_index 7 was a no-op and knob 0 doubled as Volume). */
    (void)memcpy(ctrl.current_track_type, "Plugin", 7u);
    s61_assert(app_controller_on_knob(&ctrl, APP_TRACK_KNOB_PRESET, 2, &ctrl_side) ==
        APP_CONTROLLER_OK);
    transport_message_t rx;
    for (int i = 0; i < 4; i++) {
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
        s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PRESET_UP);
    }
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Knob 1 (Volume) still maps through app_controller_apply_track_knob. */
    s61_assert(app_controller_on_knob(&ctrl, APP_TRACK_KNOB_VOLUME, 2, &ctrl_side) ==
        APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_VOLUME);
    s61_assert(rx.payload_bytes[2] == 108u);

    /* Knob 7 (Send 4) is no longer silently dropped. */
    s61_assert(app_controller_on_knob(&ctrl, APP_TRACK_KNOB_SEND_4, 2, &ctrl_side) ==
        APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_SEND_4);

    /* Render: knob name/value/bar, the Browser/Plug-in hints, and the header fields. */
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + APP_TRACK_KNOB_PRESET], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_WAYS + 0u], "BROWSER|PRESETS") == 0);
    s61_assert(strcmp(g_capture.slots[S_WAYS + 1u], "PLUG-IN|SETTINGS") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + APP_TRACK_KNOB_VOLUME], "VOLUME") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + APP_TRACK_KNOB_MONITOR], "MONITOR") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_VALUE + APP_TRACK_KNOB_MONITOR], "IN") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + APP_TRACK_KNOB_SEND_4], "SEND 4") == 0);
    s61_assert(strcmp(g_capture.slots[S_PRESET_NUMBER], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_INSTRUMENT], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_STRIP], "1|TRACK|EFFECTS") == 0);
    s61_assert(strcmp(g_capture.slots[S_FIELD], "0") == 0);

    /* Drum track: Browser leads to kits. */
    (void)memcpy(ctrl.current_track_type, "Drum", 5u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_WAYS + 0u], "BROWSER|KITS") == 0);

    /* Audio track: knob 1 becomes INPUT and no longer turns presets. */
    (void)memcpy(ctrl.current_track_type, "Audio", 6u);
    s61_assert(app_controller_on_knob(&ctrl, APP_TRACK_KNOB_PRESET, 2, &ctrl_side) ==
        APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + APP_TRACK_KNOB_PRESET], "INPUT") == 0);

    /* Tilt left/right moves the Track/Type/Preset frame, only while on the Track page. */
    app_controller_move_track_field(&ctrl, 1);
    s61_assert(ctrl.track_field_index == 1u);
    app_controller_move_track_field(&ctrl, 1);
    s61_assert(ctrl.track_field_index == 2u);
    app_controller_move_track_field(&ctrl, 1);
    s61_assert(ctrl.track_field_index == 2u);
    app_controller_move_track_field(&ctrl, -1);
    s61_assert(ctrl.track_field_index == 1u);
    ctrl.active_page = APP_PAGE_MIXER;
    app_controller_move_track_field(&ctrl, 1);
    s61_assert(ctrl.track_field_index == 1u);
}

/* docs/controls.md, "Knobs": "On the clip page the knobs work as on the Mixer page." Sound
 * Settings knobs are Q-Link screen-mode parameters (docs/controls.md, "Q-Link mode"), the same
 * channel the Q-Links page itself uses. */
static void test_clips_and_sound_settings_knobs(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    ctrl.active_page = APP_PAGE_CLIPS;
    s61_assert(app_controller_on_knob(&ctrl, 1u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_VOLUME);
    s61_assert(rx.payload_bytes[2] == 108u);

    ctrl.active_page = APP_PAGE_SOUND;
    ctrl.sound.active_page = APP_SOUND_PAGE_SETTINGS;
    s61_assert(app_controller_on_knob(&ctrl, 3u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_ROTATE_QLINK);
    s61_assert(rx.payload_bytes[0] == 3u);

    /* docs/controls.md, "Effects": knob 2 (0-based index 1) is slot 0's bypass knob; turning
     * it flips the slot's state over CMD_EFFECTS_RPC (FX_BYPASS). Knob 1 (index 0) is slot 0's
     * preset knob, still a no-op (see app_pages_sound_fx_knob_turn's comment for why). The
     * Browser list and other sub-pages stay undocumented no-ops, covered by the preset case. */
    ctrl.sound.active_page = APP_SOUND_PAGE_EFFECTS;
    s61_assert(app_controller_on_knob(&ctrl, 0u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    s61_assert(app_controller_on_knob(&ctrl, 1u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == APP_SOUND_RPC_OP_FX_BYPASS);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
}

/* docs/controls.md, "Instruments, keygroups, and kits": "Open the list of keygroups", then tilt
 * up/down to move through it. Each move on that list must tell the script which keygroup is now
 * marked (APP_SOUND_RPC_OP_SELECT_KEYGROUP's comment in app_pages_sound.h), so the MPC's Pad
 * Mixer Effects-tab column can be steered to match before the INSERTS page opens for it. */
static void test_keygroup_list_select_signal(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    ctrl.active_page = APP_PAGE_SOUND;
    (void)app_pages_sound_set_list_kind(&ctrl.sound, APP_LIST_KIND_KEYGROUPS);
    (void)app_pages_sound_set_page(&ctrl.sound, APP_SOUND_PAGE_LIST);
    const char *rows[3] = {"Kick", "Snare", "Hat"};
    s61_assert(
        app_pages_sound_set_list_rows(&ctrl.sound, APP_LIST_SIDE_LEFT, rows, 3u, 3u, 0u) ==
        APP_SOUND_OK);

    /* A zero delta turns nothing and signals nothing. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sound.list.left_cursor_row == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(
        rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == APP_SOUND_RPC_OP_SELECT_KEYGROUP);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 1u);

    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sound.list.left_cursor_row == 2u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);

    /* Turning past the last row clamps the cursor in place: no repeat signal for a row that
     * was already announced. */
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sound.list.left_cursor_row == 2u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* A different list kind (e.g. the plugin/instrument list) never sends this signal. */
    (void)app_pages_sound_set_list_kind(&ctrl.sound, APP_LIST_KIND_PLUGINS);
    s61_assert(app_controller_on_encoder(&ctrl, -1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* docs/controls.md, "Arrange", "Sequences", "Song", "Notes and automation": knobs that have an
 * existing apply-by-delta function wired from app_controller_on_knob. */
static void test_arrange_song_notes_steps_knobs(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;
    ctrl.active_page = APP_PAGE_ARRANGE;

    /* Arrange: knob 1 (Position) moves the playhead locally; knob 2 (Loop start) rides a
     * Q-Link. */
    ctrl.arrange.active_page = APP_ARRANGE_PAGE_ARRANGE;
    s61_assert(app_controller_on_knob(&ctrl, 0u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.timeline.playhead_bar == 3u);
    s61_assert(app_controller_on_knob(&ctrl, 1u, 1, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_ROTATE_QLINK);
    s61_assert(rx.payload_bytes[0] == 1u);

    /* Notes: knob 1 (Pitch) and knob 4 (Velocity). */
    ctrl.arrange.active_page = APP_ARRANGE_PAGE_NOTES;
    ctrl.arrange.notes.note_count = 1u;
    s61_assert(app_controller_on_knob(&ctrl, 0u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.notes.selected_pitch == 62u);
    s61_assert(app_controller_on_knob(&ctrl, 3u, -5, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.notes.velocity == 95u);

    /* Song: knob 1 (step nav) and knob 3 (repeats). */
    ctrl.arrange.active_page = APP_ARRANGE_PAGE_SONG;
    (void)app_pages_arrange_add_song_step(&ctrl.arrange, 0u, 4u);
    (void)app_pages_arrange_add_song_step(&ctrl.arrange, 1u, 2u);
    s61_assert(app_controller_on_knob(&ctrl, 0u, 1, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.selected_song_step_index == 1u);
    s61_assert(app_controller_on_knob(&ctrl, 2u, 3, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.song_steps[1].repeat_count == 5u);

    /* Step Sequencer: 8 step velocities, one knob each. */
    ctrl.arrange.active_page = APP_ARRANGE_PAGE_STEPS;
    s61_assert(app_controller_on_knob(&ctrl, 2u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.steps.step_vel[2] == 108u);
}

static void test_encoder_and_setup_mutation(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Track page: encoder switches current track, and tells the MPC via MSG_CMD_SELECT_TRACK. */
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 3u);
    transport_message_t select_rx;
    s61_assert(transport_recv(&mpc_side, &select_rx) == TRANSPORT_STATUS_OK);
    s61_assert(select_rx.message_type == MSG_CMD_SELECT_TRACK);
    s61_assert(select_rx.payload_bytes[0] == 3u);

    /* Mixer page: encoder Turn selects a track (docs/controls.md, "4-D encoder": "Mixer page |
     * Select a track | Knobs back to Volume"), and Push resets the knob row to Volume. Plain
     * Mixer also taps the MPC's own Mixer button; drain that press/release pair first. */
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    transport_message_t drain_rx;
    s61_assert(transport_recv(&mpc_side, &drain_rx) == TRANSPORT_STATUS_OK);
    s61_assert(drain_rx.payload_bytes[0] == APP_MPC_BTN_MIXER);
    s61_assert(transport_recv(&mpc_side, &drain_rx) == TRANSPORT_STATUS_OK);
    ctrl.mixer_row = APP_MIXER_ROW_SEND_2;
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 5u);
    transport_message_t mixer_select_rx;
    s61_assert(transport_recv(&mpc_side, &mixer_select_rx) == TRANSPORT_STATUS_OK);
    s61_assert(mixer_select_rx.message_type == MSG_CMD_SELECT_TRACK);
    s61_assert(mixer_select_rx.payload_bytes[0] == 5u);
    s61_assert(ctrl.mixer_row == APP_MIXER_ROW_SEND_2);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.mixer_row == APP_MIXER_ROW_VOLUME);

    /* Setup page: select tab 3 ("Knobs"), pick row 0 (APP_OPTION_SPEED: default 1 -> 2). Plain
     * Setup also taps the MPC's own Setup button; drain that pair too. */
    test_press_ok(&ctrl, APP_BTN_PAGE_SETUP, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &drain_rx) == TRANSPORT_STATUS_OK);
    s61_assert(drain_rx.payload_bytes[0] == APP_MPC_BTN_SETUP);
    s61_assert(transport_recv(&mpc_side, &drain_rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_F4, true, &ctrl_side);
    s61_assert(ctrl.setup_nav.tab_index == 3u);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.setup_nav.is_picking);
    s61_assert(ctrl.setup_nav.pick_choice_index == 1u);

    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.setup_nav.pick_choice_index == 2u);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.setup_nav.is_picking);
    s61_assert(app_options_get(&ctrl.options, APP_OPTION_SPEED) == 2u);

    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_SETUP_OPTION_SET);
    s61_assert(rx.payload_bytes_len == APP_OPTIONS_SET_BYTES_LEN);
    s61_assert(rx.payload_bytes[0] == APP_OPTION_SPEED);
    s61_assert(rx.payload_bytes[1] == 2u);

    /* Inbound MSG_SETUP_OPTION_SET updates options. */
    transport_message_t opt_msg = {MSG_SETUP_OPTION_SET, 2u, {APP_OPTION_FIRST_PAGE, 3u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &opt_msg, APP_CONTROLLER_OK);
    s61_assert(app_options_get(&ctrl.options, APP_OPTION_FIRST_PAGE) == 3u);
}

static void test_render_slots(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    ctrl.transport_playing = true;
    ctrl.tempo_bpm_x10 = 1255u;
    ctrl.bar_number = 4u;
    ctrl.beat_number = 3u;
    ctrl.tick_number = 120u;
    ctrl.track_bank[0].is_used = true;
    (void)memcpy(ctrl.track_bank[0].name, "Drums", 6u);

    /* Track page render. */
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "track") == 0);
    s61_assert(strcmp(g_capture.slots[S_PLAYING], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_TEMPO], "125.5") == 0);
    s61_assert(strcmp(g_capture.slots[S_POSITION], "4 3 120") == 0);
    s61_assert(strcmp(g_capture.slots[S_NAME], "Drums") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_NAME + 0u], "Drums") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 0u], "c") == 0);

    /* Mixer page render. */
    ctrl.active_page = APP_PAGE_MIXER;
    ctrl.mixer_row = APP_MIXER_ROW_SEND_1;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "mixer") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_ROW], "3") == 0);

    /* Q-Links page render. */
    ctrl.active_page = APP_PAGE_QLINKS;
    ctrl.qlink_page_index = 1u;
    ctrl.qlinks[8].is_used = true;
    ctrl.qlinks[8].value_u8 = 64u;
    (void)memcpy(ctrl.qlinks[8].name, "Reso", 5u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "qlinks") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_PAGE], "2") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + 0u], "Reso") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_VALUE + 0u], "64") == 0);

    /* Setup page render. */
    ctrl.active_page = APP_PAGE_SETUP;
    (void)app_setup_nav_select_tab(&ctrl.setup_nav, 3u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "setup") == 0);
    s61_assert(strcmp(g_capture.slots[S_TAB], "3") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Knobs") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 0u], "Speed") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION_VALUE + 0u], "Normal") == 0);

    /* Task B: the row's choice list, current choice, hint, and the version banner. */
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Slow") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Normal") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Fast") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 3u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_NOW], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT + 0u], "Knob turn step size") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT + 1u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_VERSION], APP_CONTROLLER_VERSION) == 0);

    /* Tab 0 ("Track", Task A): row 0 is Monitor with its own choice list. */
    (void)app_setup_nav_select_tab(&ctrl.setup_nav, 0u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 0u], "Monitor") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 1u], "Record arm") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 2u], "Automation") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 3u], "Record to") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Off") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_NOW], "0") == 0);

    /* Tab 6 ("Screens", Task A): 4 distinct options, no more repeated Mixer page. */
    (void)app_setup_nav_select_tab(&ctrl.setup_nav, 6u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 0u], "Idle screen after") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 1u], "In the Track Mixer") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 2u], "The MPC, for clips") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 3u], "Projects at start") == 0);
    /* Row 0 (the cursor's default) is Idle screen after. */
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "1 min") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_NOW], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT + 0u], "Idle screen shows after") == 0);
}

static void test_options_sync_and_sound_feed(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Inbound MSG_SETUP_OPTIONS_SYNC updates options and rejects out-of-range. */
    app_options_t desired;
    app_options_init(&desired);
    s61_assert(app_options_set(&desired, APP_OPTION_FIRST_PAGE, 2u) == APP_OPTIONS_OK);
    transport_message_t sync_msg = {MSG_SETUP_OPTIONS_SYNC, 0u, {0u}};
    s61_assert(
        app_options_encode_sync(
            &desired, sync_msg.payload_bytes, sizeof(sync_msg.payload_bytes),
            &sync_msg.payload_bytes_len) == APP_OPTIONS_OK);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &sync_msg, APP_CONTROLLER_OK);
    s61_assert(app_options_get(&ctrl.options, APP_OPTION_FIRST_PAGE) == 2u);

    sync_msg.payload_bytes[2] = 99u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &sync_msg, APP_CONTROLLER_ERR_RANGE);
    s61_assert(app_options_get(&ctrl.options, APP_OPTION_FIRST_PAGE) == 2u);

    /* Sound page feeds: FX slot, presets, list, and knob. */
    transport_message_t fx = {MSG_STATE_FX_SLOT, 12u, {0u}};
    fx.payload_bytes[LAYOUT_STATE_FX_SLOT_SLOT_INDEX_OFFSET] = 1u;
    fx.payload_bytes[LAYOUT_STATE_FX_SLOT_FLAGS_OFFSET] = LAYOUT_FX_FLAG_ENABLED;
    test_put_u16_le(&fx.payload_bytes[LAYOUT_STATE_FX_SLOT_PRESET_INDEX_OFFSET], 2u);
    test_put_u16_le(&fx.payload_bytes[LAYOUT_STATE_FX_SLOT_PRESET_COUNT_OFFSET], 5u);
    fx.payload_bytes[LAYOUT_STATE_FX_SLOT_NAME_LEN_OFFSET] = 5u;
    (void)memcpy(&fx.payload_bytes[LAYOUT_STATE_FX_SLOT_HEADER_BYTES], "Delay", 5u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &fx, APP_CONTROLLER_OK);
    s61_assert(strcmp(ctrl.sound.fx_slots[1].effect_name, "Delay") == 0);

    transport_message_t presets = {MSG_STATE_FX_PRESETS, 10u, {1u, 2u, 'P', '1', 2u, 'P', '2', 2u, 'P', '3'}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &presets, APP_CONTROLLER_OK);
    s61_assert(strcmp(ctrl.sound.fx_slots[1].preset_labels[1], "P2") == 0);

    transport_message_t list = {MSG_STATE_LIST, 14u, {0u}};
    list.payload_bytes[LAYOUT_STATE_LIST_LIST_KIND_OFFSET] = APP_LIST_KIND_PLUGINS;
    list.payload_bytes[LAYOUT_STATE_LIST_LIST_SIDE_OFFSET] = APP_LIST_SIDE_LEFT;
    list.payload_bytes[LAYOUT_STATE_LIST_TAB_INDEX_OFFSET] = 1u;
    test_put_u16_le(&list.payload_bytes[LAYOUT_STATE_LIST_TOTAL_COUNT_OFFSET], 10u);
    test_put_u16_le(&list.payload_bytes[LAYOUT_STATE_LIST_SCROLL_OFFSET_OFFSET], 0u);
    list.payload_bytes[LAYOUT_STATE_LIST_ROW_COUNT_OFFSET] = 2u;
    list.payload_bytes[8] = 2u;
    list.payload_bytes[9] = 'A';
    list.payload_bytes[10] = '1';
    list.payload_bytes[11] = 2u;
    list.payload_bytes[12] = 'B';
    list.payload_bytes[13] = '2';
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &list, APP_CONTROLLER_OK);
    s61_assert(ctrl.sound.list.kind == APP_LIST_KIND_PLUGINS);

    transport_message_t knob = {MSG_STATE_SOUND_KNOB, 11u, {0u}};
    knob.payload_bytes[LAYOUT_STATE_SOUND_KNOB_KNOB_INDEX_OFFSET] = 0u;
    knob.payload_bytes[LAYOUT_STATE_SOUND_KNOB_FLAGS_OFFSET] = LAYOUT_KNOB_FLAG_BIPOLAR;
    test_put_u16_le(&knob.payload_bytes[LAYOUT_STATE_SOUND_KNOB_BAR_PERMILLE_OFFSET], 500u);
    knob.payload_bytes[4] = 3u;
    (void)memcpy(&knob.payload_bytes[5], "Cut", 3u);
    knob.payload_bytes[8] = 2u;
    (void)memcpy(&knob.payload_bytes[9], "50", 2u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &knob, APP_CONTROLLER_OK);
    s61_assert(strcmp(ctrl.sound.knobs[0].name, "Cut") == 0);

    /* Browser opens the Sound List page (docs/controls.md, "Buttons": "Browser | The list for
     * the current track"); F2 -> list tab, encoder scrolls. */
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_BROWSER, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_F2, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sound.list.left_cursor_row == 1u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "plugins") == 0);
}

static void test_arrange_feed_and_navigation(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    transport_message_t tl = {MSG_STATE_TIMELINE, LAYOUT_STATE_TIMELINE_BYTES_MAX, {0u}};
    tl.payload_bytes[LAYOUT_STATE_TIMELINE_FLAGS_OFFSET] = LAYOUT_TIMELINE_FLAG_LOOP;
    test_put_u16_le(&tl.payload_bytes[LAYOUT_STATE_TIMELINE_SONG_LENGTH_BARS_OFFSET], 32u);
    test_put_u16_le(&tl.payload_bytes[LAYOUT_STATE_TIMELINE_PLAYHEAD_BAR_OFFSET], 8u);
    test_put_u16_le(&tl.payload_bytes[LAYOUT_STATE_TIMELINE_LOOP_START_BAR_OFFSET], 4u);
    test_put_u16_le(&tl.payload_bytes[LAYOUT_STATE_TIMELINE_LOOP_END_BAR_OFFSET], 12u);
    test_put_u16_le(&tl.payload_bytes[LAYOUT_STATE_TIMELINE_PUNCH_IN_BAR_OFFSET], 1u);
    test_put_u16_le(&tl.payload_bytes[LAYOUT_STATE_TIMELINE_PUNCH_OUT_BAR_OFFSET], 8u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &tl, APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.timeline.song_length_bars == 32u);

    transport_message_t note = {MSG_STATE_NOTE, LAYOUT_STATE_NOTE_BYTES_MAX, {0u}};
    note.payload_bytes[LAYOUT_STATE_NOTE_PITCH_OFFSET] = 64u;
    test_put_u32_le(&note.payload_bytes[LAYOUT_STATE_NOTE_POSITION_TICKS_OFFSET], 960u);
    test_put_u32_le(&note.payload_bytes[LAYOUT_STATE_NOTE_LENGTH_TICKS_OFFSET], 480u);
    note.payload_bytes[LAYOUT_STATE_NOTE_VELOCITY_OFFSET] = 110u;
    test_put_u16_le(&note.payload_bytes[LAYOUT_STATE_NOTE_NOTE_COUNT_OFFSET], 12u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &note, APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.notes.selected_pitch == 64u);

    transport_message_t seq = {MSG_STATE_SEQUENCE, 9u, {0u}};
    seq.payload_bytes[LAYOUT_STATE_SEQUENCE_SEQUENCE_INDEX_OFFSET] = 0u;
    seq.payload_bytes[LAYOUT_STATE_SEQUENCE_FLAGS_OFFSET] =
        (uint8_t)(LAYOUT_SEQUENCE_FLAG_USED | LAYOUT_SEQUENCE_FLAG_ACTIVE);
    test_put_u16_le(&seq.payload_bytes[LAYOUT_STATE_SEQUENCE_BAR_COUNT_OFFSET], 8u);
    seq.payload_bytes[LAYOUT_STATE_SEQUENCE_NAME_LEN_OFFSET] = 4u;
    (void)memcpy(&seq.payload_bytes[LAYOUT_STATE_SEQUENCE_HEADER_BYTES], "Main", 4u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &seq, APP_CONTROLLER_OK);
    s61_assert(strcmp(ctrl.arrange.sequences[0].name, "Main") == 0);

    transport_message_t song = {MSG_STATE_SONG, 5u, {2u, 0u, 4u, 1u, 2u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &song, APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.song_step_count == 2u);

    /* Shift + Clips switches to Arrange page; F4 -> song, encoder moves step. */
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_SHIFT, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_PAGE_CLIPS, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_F4, true, &ctrl_side) == APP_CONTROLLER_OK);
    /* Release Shift first: held, it would forward the turn to the MPC's data dial instead
     * (docs/controls.md, "Hold Shift to work the MPC from any page"). */
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_SHIFT, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.selected_song_step_index == 1u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "song") == 0);
}

static void test_state_track_meta_clip_and_key_lights(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* STATE_TRACK_META for track 0 (current + in bank): a normal track (bank_kind 0), in a
     * 9-track project. */
    transport_message_t meta = {MSG_STATE_TRACK_META, 0u, {0u}};
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_TRACK_INDEX_OFFSET] = 0u;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_COLOR_R_OFFSET] = 0xAAu;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_COLOR_G_OFFSET] = 0x55u;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_COLOR_B_OFFSET] = 0x0Fu;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_BANK_KIND_OFFSET] = APP_TRACK_BANK_KIND_NORMAL;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_BANK_INDEX_OFFSET] = 0u;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_TOTAL_TRACK_COUNT_OFFSET] = 9u;
    uint16_t pstring1 = LAYOUT_STATE_TRACK_META_HEADER_BYTES;
    meta.payload_bytes[pstring1] = 6u;
    (void)memcpy(&meta.payload_bytes[pstring1 + 1u], "Plugin", 6u);
    uint16_t pstring2 = (uint16_t)(pstring1 + 1u + 6u);
    meta.payload_bytes[pstring2] = 4u;
    (void)memcpy(&meta.payload_bytes[pstring2 + 1u], "Lead", 4u);
    meta.payload_bytes_len = (uint16_t)(pstring2 + 1u + 4u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &meta, APP_CONTROLLER_OK);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_COLOR], "aa550f") == 0);
    s61_assert(strcmp(g_capture.slots[S_TYPE], "Plugin") == 0);
    s61_assert(strcmp(g_capture.slots[S_PRESET], "Lead") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_COLOR + 0u], "aa550f") == 0);
    /* Task C.3: total_track_count arrives regardless of the track it rode in on. */
    s61_assert(ctrl.total_track_count == 9u);

    meta.payload_bytes[LAYOUT_STATE_TRACK_META_TRACK_INDEX_OFFSET] = 200u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &meta, APP_CONTROLLER_ERR_RANGE);
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_TRACK_INDEX_OFFSET] = 0u;

    /* An out-of-range bank_kind is rejected too. */
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_BANK_KIND_OFFSET] = APP_TRACK_BANK_KIND_SUBMIX + 1u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &meta, APP_CONTROLLER_ERR_RANGE);

    /* STATE_CLIP for track 1, row 2. */
    transport_message_t clip = {MSG_STATE_CLIP, 11u, {0u}};
    clip.payload_bytes[LAYOUT_STATE_CLIP_TRACK_INDEX_OFFSET] = 1u;
    clip.payload_bytes[LAYOUT_STATE_CLIP_CLIP_ROW_OFFSET] = 2u;
    clip.payload_bytes[LAYOUT_STATE_CLIP_STATE_CHAR_OFFSET] = (uint8_t)'p';
    clip.payload_bytes[LAYOUT_STATE_CLIP_COLOR_R_OFFSET] = 0x11u;
    clip.payload_bytes[LAYOUT_STATE_CLIP_COLOR_G_OFFSET] = 0x22u;
    clip.payload_bytes[LAYOUT_STATE_CLIP_COLOR_B_OFFSET] = 0x33u;
    clip.payload_bytes[LAYOUT_STATE_CLIP_NAME_LEN_OFFSET] = 4u;
    (void)memcpy(&clip.payload_bytes[LAYOUT_STATE_CLIP_HEADER_BYTES], "Bass", 4u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &clip, APP_CONTROLLER_OK);

    ctrl.active_page = APP_PAGE_CLIPS;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    uint16_t clip_slot = (uint16_t)(S_CLIP + (2u * APP_BANK_TRACK_COUNT) + 1u);
    s61_assert(strcmp(g_capture.slots[clip_slot], "p112233Bass") == 0);

    clip.payload_bytes[LAYOUT_STATE_CLIP_CLIP_ROW_OFFSET] = APP_CLIP_ROW_COUNT;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &clip, APP_CONTROLLER_ERR_RANGE);

    /* STATE_KEY_LIGHTS: first_note 48, 3 keys; base_midi_note (36) must be preserved. */
    transport_message_t kl = {MSG_STATE_KEY_LIGHTS, 6u, {48u, 1u, 3u, 31u, 47u, 55u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &kl, APP_CONTROLLER_OK);
    s61_assert(ctrl.lights.base_midi_note == 36u);
    uint8_t key_rep[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_key_report(&ctrl.lights, key_rep, true));
    s61_assert(key_rep[1u + (48u - 36u)] == 31u);
    s61_assert(key_rep[1u + (49u - 36u)] == 47u);
    s61_assert(key_rep[1u + (50u - 36u)] == 55u);

    kl.payload_bytes[LAYOUT_STATE_KEY_LIGHTS_COUNT_OFFSET] = APP_KEY_COUNT_S61 + 1u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &kl, APP_CONTROLLER_ERR_RANGE);
}

static void test_strip_select_track_and_global_buttons(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Strip: FADER when not shifted, SCRUB when shifted, OFF on release. */
    s61_assert(app_controller_on_strip(&ctrl, 64u, true, &ctrl_side) == APP_CONTROLLER_OK);
    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_STRIP_ACTION);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_FADER);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_VALUE_OFFSET] == 64u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_PRESSED_OFFSET] == 1u);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "track") == 0);
    for (uint8_t t = 0u; t < APP_SHIFT_LEGEND_DELAY_TICKS; t++) {
        (void)app_controller_tick_idle(&ctrl);
    }
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "legend") == 0);

    s61_assert(app_controller_on_strip(&ctrl, 90u, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_SCRUB);

    s61_assert(app_controller_on_strip(&ctrl, 0u, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_OFF);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_PRESSED_OFFSET] == 0u);
    s61_assert(app_controller_on_strip(&ctrl, 128u, true, &ctrl_side) == APP_CONTROLLER_ERR_RANGE);

    /* Select track directly and via F-button on Track page. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    s61_assert(app_controller_select_track(&ctrl, 10u, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 10u);
    s61_assert(ctrl.first_track_index == 8u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SELECT_TRACK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_SELECT_TRACK_TRACK_INDEX_OFFSET] == 10u);

    test_press_ok(&ctrl, APP_BTN_F4, true, &ctrl_side);
    s61_assert(ctrl.current_track_index == 11u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SELECT_TRACK);
    s61_assert(rx.payload_bytes[0] == 11u);

    /* Global MPC button forwarding on press & release. APP_BTN_BROWSER is excluded: it is
     * stateful (docs/controls.md, "Buttons": "second press -> MPC Browser") and is covered
     * by its own block below instead of this unconditional-forward loop. */
    static const uint8_t btn_ids[9] = {
        APP_BTN_QUANTIZE, APP_BTN_AUTO, APP_BTN_TEMPO, APP_BTN_SCALE, APP_BTN_ARP,
        APP_BTN_FIXED_VEL, APP_BTN_CLEAR, APP_BTN_INSTANCE, APP_BTN_MIDI
    };
    static const uint8_t mpc_ids[9] = {
        LAYOUT_MPC_BUTTON_QUANTIZE, LAYOUT_MPC_BUTTON_AUTO, LAYOUT_MPC_BUTTON_TEMPO,
        LAYOUT_MPC_BUTTON_SCALE, LAYOUT_MPC_BUTTON_ARP, LAYOUT_MPC_BUTTON_FIXED_VEL,
        LAYOUT_MPC_BUTTON_ERASE, LAYOUT_MPC_BUTTON_INSTANCE, LAYOUT_MPC_BUTTON_MIDI
    };
    for (uint8_t i = 0u; i < 9u; i++) {
        test_press_ok(&ctrl, btn_ids[i], true, &ctrl_side);
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
        s61_assert(rx.payload_bytes[0] == mpc_ids[i]);
        s61_assert(rx.payload_bytes[1] == 1u);

        test_press_ok(&ctrl, btn_ids[i], false, &ctrl_side);
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
        s61_assert(rx.payload_bytes[0] == mpc_ids[i]);
        s61_assert(rx.payload_bytes[1] == 0u);
    }

    /* APP_BTN_BROWSER: first press opens the local list without forwarding; a second
     * press while already listing forwards to the MPC Browser (docs/controls.md, "Buttons"). */
    s61_assert(ctrl.active_page != APP_PAGE_SOUND);
    test_press_ok(&ctrl, APP_BTN_BROWSER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_BROWSER, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    test_press_ok(&ctrl, APP_BTN_BROWSER, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_BROWSER);
    s61_assert(rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_BROWSER, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[1] == 0u);

    /* Shift+Browser saves the project instead of opening the list. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_BROWSER, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_SAVE_PROJECT);
    s61_assert(rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_BROWSER, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[1] == 0u);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
}

static void test_project_selector_and_browser_instance_nav(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Mixer state with 0 tracks automatically opens the Project Selector. */
    transport_message_t empty_mx = {MSG_STATE_MIXER, 2u, {0u, 0u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &empty_mx, APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.active_page == APP_SOUND_PAGE_LIST);
    s61_assert(ctrl.sound.list.kind == APP_SOUND_LIST_PROJECTS);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_NAME], "Project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Empty project") == 0);

    /* Encoder push on Empty project emits MSG_CMD_EFFECTS_RPC (op=1). */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes_len == LAYOUT_CMD_EFFECTS_RPC_BYTES_MAX);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] ==
        APP_SOUND_RPC_OP_EMPTY_PROJECT);

    /* Populate projects list via MSG_STATE_LIST, scroll +1, push -> op=2. */
    transport_message_t proj_list = {MSG_STATE_LIST, 0u, {0u}};
    proj_list.payload_bytes[LAYOUT_STATE_LIST_LIST_KIND_OFFSET] = APP_SOUND_LIST_PROJECTS;
    proj_list.payload_bytes[LAYOUT_STATE_LIST_LIST_SIDE_OFFSET] = APP_LIST_SIDE_LEFT;
    proj_list.payload_bytes[LAYOUT_STATE_LIST_TAB_INDEX_OFFSET] = 0u;
    test_put_u16_le(&proj_list.payload_bytes[LAYOUT_STATE_LIST_TOTAL_COUNT_OFFSET], 2u);
    test_put_u16_le(&proj_list.payload_bytes[LAYOUT_STATE_LIST_SCROLL_OFFSET_OFFSET], 0u);
    proj_list.payload_bytes[LAYOUT_STATE_LIST_ROW_COUNT_OFFSET] = 2u;
    proj_list.payload_bytes[8] = 5u;
    (void)memcpy(&proj_list.payload_bytes[9], "Empty", 5u);
    proj_list.payload_bytes[14] = 4u;
    (void)memcpy(&proj_list.payload_bytes[15], "Beat", 4u);
    proj_list.payload_bytes_len = 19u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &proj_list, APP_CONTROLLER_OK);

    s61_assert(app_controller_on_encoder(&ctrl, 1, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] ==
        APP_SOUND_RPC_OP_OPEN_PROJECT);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 1u);

    /* Mixer state with track_count > 0 returns automatically to APP_PAGE_TRACK. */
    transport_message_t loaded_mx = {
        MSG_STATE_MIXER, 10u, {0u, 1u, 0u, 100u, 64u, 0u, 0u, 0u, 0u, 0u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &loaded_mx, APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);

    /* APP_BTN_BROWSER first opens APP_PAGE_SOUND list locally, without forwarding
     * (docs/controls.md, "Buttons": "Browser | The list for the current track"). */
    test_press_ok(&ctrl, APP_BTN_BROWSER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.active_page == APP_SOUND_PAGE_LIST);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_BROWSER, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* A second Browser press while already listing forwards to the MPC Browser. */
    test_press_ok(&ctrl, APP_BTN_BROWSER, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_BROWSER);
    s61_assert(rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_BROWSER, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[1] == 0u);

    /* APP_BTN_INSTANCE opens APP_PAGE_ARRANGE Sequences and forwards button. */
    test_press_ok(&ctrl, APP_BTN_INSTANCE, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_SEQUENCES);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_INSTANCE);
    test_press_ok(&ctrl, APP_BTN_INSTANCE, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    /* Shift+Instance opens Song instead (docs/controls.md, "Buttons"). */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_INSTANCE, true, &ctrl_side);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_SONG);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_INSTANCE);
    test_press_ok(&ctrl, APP_BTN_INSTANCE, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Encoder on Arrange Timeline and Notes pages scrolls playhead and transposes pitch. */
    s61_assert(app_pages_arrange_set_timeline(&ctrl.arrange, 16u, 4u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_ARRANGE) ==
        APP_ARRANGE_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.timeline.playhead_bar == 6u);

    s61_assert(app_pages_arrange_set_note(&ctrl.arrange, 60u, 0u, 480u, 100u, 1u) ==
        APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_NOTES) ==
        APP_ARRANGE_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange.notes.selected_pitch == 63u);
}

static void test_meters_clamping_and_rendering(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    static const int levels[9][2] = {
        {24, 48},
        {-1, -1},
        {-1, -1},
        {150, 1000},
        {-1, -1},
        {-1, -1},
        {-1, -1},
        {-1, -1},
        {64, 96}
    };

    app_controller_set_meters(&ctrl, levels);
    s61_assert(ctrl.meter_used[0]);
    s61_assert(ctrl.meter_left[0] == 24u && ctrl.meter_right[0] == 48u);
    s61_assert(!ctrl.meter_used[1]);
    s61_assert(ctrl.meter_left[1] == 0u && ctrl.meter_right[1] == 0u);
    s61_assert(ctrl.meter_used[3]);
    s61_assert(ctrl.meter_left[3] == APP_METER_LEVEL_MAX);
    s61_assert(ctrl.meter_right[3] == APP_METER_LEVEL_MAX);
    s61_assert(ctrl.meter_used[8]);
    s61_assert(ctrl.meter_left[8] == 64u && ctrl.meter_right[8] == 96u);

    /* Render on Track page: S_LEVEL + 0..7 and S_OUT_LEVEL (S_LEVEL + 8). */
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_LEVEL + 0u], "24 48") == 0);
    s61_assert(strcmp(g_capture.slots[S_LEVEL + 1u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_LEVEL + 3u], "96 96") == 0);
    s61_assert(strcmp(g_capture.slots[S_OUT_LEVEL], "64 96") == 0);

    /* Render on Mixer page as well. */
    ctrl.active_page = APP_PAGE_MIXER;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_LEVEL + 0u], "24 48") == 0);
    s61_assert(strcmp(g_capture.slots[S_OUT_LEVEL], "64 96") == 0);
}

static void test_meters_and_popup_overlay(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Track/Clips show the Main-mode meter; Mixer does not follow Main mode. */
    ctrl.mpc_mode = APP_MPC_MODE_MAIN;
    ctrl.active_page = APP_PAGE_TRACK;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "main") == 0);

    ctrl.active_page = APP_PAGE_CLIPS;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "main") == 0);

    ctrl.active_page = APP_PAGE_MIXER;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "") == 0);

    /* Track/Mixer/Clips all show the Mixer meter while Track Mixer is up. */
    ctrl.mpc_mode = APP_MPC_MODE_TRACK_MIXER;
    ctrl.active_page = APP_PAGE_TRACK;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "mixer") == 0);

    ctrl.active_page = APP_PAGE_MIXER;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "mixer") == 0);

    /* Arrange meters independently of the MPC's mode. */
    ctrl.active_page = APP_PAGE_ARRANGE;
    (void)app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_ARRANGE);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "arrange") == 0);

    (void)app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_SEQUENCES);
    ctrl.arrange.active_sequence_index = 3u;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "sequences 3") == 0);

    (void)app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_SONG);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "sequences 3") == 0);

    /* Setup/Notes have no meter. */
    (void)app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_NOTES);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "") == 0);

    ctrl.active_page = APP_PAGE_SETUP;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_METERS], "") == 0);

    /* An open popup takes over S_PAGE/S_WINDOW and blanks S_METERS, on ordinary pages. */
    ctrl.active_page = APP_PAGE_TRACK;
    app_controller_on_mpc_popup(&ctrl, "Save Project");
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "popup") == 0);
    s61_assert(strcmp(g_capture.slots[S_WINDOW], "Save Project") == 0);
    s61_assert(strcmp(g_capture.slots[S_METERS], "") == 0);

    /* "No Popup" and the empty string both mean no popup is open. */
    app_controller_on_mpc_popup(&ctrl, "No Popup");
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "track") == 0);

    /* Setup/Sound manage their own popups; an engine popup must not override them. */
    app_controller_on_mpc_popup(&ctrl, "Save Project");
    ctrl.active_page = APP_PAGE_SETUP;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "setup") == 0);

    ctrl.active_page = APP_PAGE_SOUND;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "effects") == 0);
}

static void test_mpc_mode_following(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_TRACK_MIXER);
    s61_assert(ctrl.active_page == APP_PAGE_MIXER);

    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_MAIN);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);

    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_GRID);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_NOTES);

    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_ARRANGE);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_ARRANGE);

    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_SONG);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_SONG);

    /* User-opened Setup page is respected and not overridden. */
    ctrl.active_page = APP_PAGE_SETUP;
    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_TRACK_MIXER);
    s61_assert(ctrl.active_page == APP_PAGE_SETUP);

    /* Projects selector is respected and not overridden. */
    ctrl.active_page = APP_PAGE_SOUND;
    app_pages_sound_open_projects(&ctrl.sound);
    app_controller_on_mpc_mode(&ctrl, APP_MPC_MODE_MAIN);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.list.kind == APP_LIST_KIND_PROJECTS);
}

static void test_state_engine_mode_dispatch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* "Track Mixer" + "No Popup": Lua's periodic MSG_STATE_ENGINE_MODE (no header bytes). */
    transport_message_t mode_msg = {MSG_STATE_ENGINE_MODE, 0u, {0u}};
    mode_msg.payload_bytes[0] = 11u;
    (void)memcpy(&mode_msg.payload_bytes[1], "Track Mixer", 11u);
    mode_msg.payload_bytes[12] = 8u;
    (void)memcpy(&mode_msg.payload_bytes[13], "No Popup", 8u);
    mode_msg.payload_bytes_len = 21u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &mode_msg, APP_CONTROLLER_OK);
    s61_assert(ctrl.mpc_mode == APP_MPC_MODE_TRACK_MIXER);
    s61_assert(ctrl.active_page == APP_PAGE_MIXER);
    s61_assert(strcmp(ctrl.mpc_popup_name, "No Popup") == 0);

    /* "Main Mode" with an empty popup pstring. */
    transport_message_t main_msg = {MSG_STATE_ENGINE_MODE, 0u, {0u}};
    main_msg.payload_bytes[0] = 9u;
    (void)memcpy(&main_msg.payload_bytes[1], "Main Mode", 9u);
    main_msg.payload_bytes[10] = 0u;
    main_msg.payload_bytes_len = 11u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &main_msg, APP_CONTROLLER_OK);
    s61_assert(ctrl.mpc_mode == APP_MPC_MODE_MAIN);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);
    s61_assert(strcmp(ctrl.mpc_popup_name, "") == 0);

    /* A mode name with no app_mpc_mode_t equivalent (e.g. "Sampler") leaves the page alone. */
    transport_message_t unknown_msg = {MSG_STATE_ENGINE_MODE, 0u, {0u}};
    unknown_msg.payload_bytes[0] = 7u;
    (void)memcpy(&unknown_msg.payload_bytes[1], "Sampler", 7u);
    unknown_msg.payload_bytes[8] = 8u;
    (void)memcpy(&unknown_msg.payload_bytes[9], "No Popup", 8u);
    unknown_msg.payload_bytes_len = 17u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &unknown_msg, APP_CONTROLLER_OK);
    s61_assert(ctrl.mpc_mode == APP_MPC_MODE_UNKNOWN);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);

    /* Truncated pstring (declared length overruns the payload) is rejected. */
    transport_message_t bad_msg = {MSG_STATE_ENGINE_MODE, 0u, {0u}};
    bad_msg.payload_bytes[0] = 40u;
    bad_msg.payload_bytes_len = 2u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &bad_msg, APP_CONTROLLER_ERR_MALFORMED);
}

static void test_hardware_chords_mute_solo_transport(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.first_track_index = 8u;

    /* M + F2 toggles Mute for track 9 (8 + 1). */
    test_press_ok(&ctrl, APP_BTN_MUTE, true, &ctrl_side);
    s61_assert(ctrl.mute_held);
    test_press_ok(&ctrl, APP_BTN_F2, true, &ctrl_side);
    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 9u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_MUTE);
    s61_assert(rx.payload_bytes[2] == 1u);
    s61_assert((ctrl.track_bank[1].flags & APP_TRACK_FLAG_MUTE) != 0u);
    test_press_ok(&ctrl, APP_BTN_MUTE, false, &ctrl_side);
    s61_assert(!ctrl.mute_held);

    /* S + F4 toggles Solo for track 11 (8 + 3). */
    test_press_ok(&ctrl, APP_BTN_SOLO, true, &ctrl_side);
    s61_assert(ctrl.solo_held);
    test_press_ok(&ctrl, APP_BTN_F4, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 11u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_SOLO);
    s61_assert(rx.payload_bytes[2] == 1u);
    s61_assert((ctrl.track_bank[3].flags & APP_TRACK_FLAG_SOLO) != 0u);
    test_press_ok(&ctrl, APP_BTN_SOLO, false, &ctrl_side);
    s61_assert(!ctrl.solo_held);

    /* Shift + M unmutes all muted tracks in bank. */
    ctrl.track_bank[5].flags |= APP_TRACK_FLAG_MUTE;
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_MUTE, true, &ctrl_side);
    s61_assert((ctrl.track_bank[1].flags & APP_TRACK_FLAG_MUTE) == 0u);
    s61_assert((ctrl.track_bank[5].flags & APP_TRACK_FLAG_MUTE) == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == 9u && rx.payload_bytes[1] == APP_TRACK_PARAM_MUTE);
    s61_assert(rx.payload_bytes[2] == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == 13u && rx.payload_bytes[1] == APP_TRACK_PARAM_MUTE);
    s61_assert(rx.payload_bytes[2] == 0u);
    test_press_ok(&ctrl, APP_BTN_MUTE, false, &ctrl_side);

    /* Shift + S unsolos all soloed tracks in bank. */
    test_press_ok(&ctrl, APP_BTN_SOLO, true, &ctrl_side);
    s61_assert((ctrl.track_bank[3].flags & APP_TRACK_FLAG_SOLO) == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == 11u && rx.payload_bytes[1] == APP_TRACK_PARAM_SOLO);
    s61_assert(rx.payload_bytes[2] == 0u);
    test_press_ok(&ctrl, APP_BTN_SOLO, false, &ctrl_side);

    /* Shift + Play emits play-from-start; Shift + Metro emits count-in toggle. */
    test_press_ok(&ctrl, APP_BTN_PLAY, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PLAY_START);

    test_press_ok(&ctrl, APP_BTN_METRO, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_COUNT_IN);
}

static void test_idle_timeout_and_wake(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Timeout 0 disables idle. */
    ctrl.idle_timeout_ticks = 0u;
    s61_assert(!app_controller_tick_idle(&ctrl));
    s61_assert(!ctrl.screen_idle);

    /* Timeout after 3 ticks. */
    ctrl.idle_timeout_ticks = 3u;
    s61_assert(!app_controller_tick_idle(&ctrl));
    s61_assert(!app_controller_tick_idle(&ctrl));
    s61_assert(!ctrl.screen_idle);
    s61_assert(app_controller_tick_idle(&ctrl));
    s61_assert(ctrl.screen_idle);
    s61_assert(!app_controller_tick_idle(&ctrl));

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "idle") == 0);

    /* Activity wakes from idle and resets idle_ticks. */
    app_controller_note_activity(&ctrl);
    s61_assert(!ctrl.screen_idle);
    s61_assert(ctrl.idle_ticks == 0u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "track") == 0);

    /* Entering idle again and waking via button press. */
    s61_assert(!app_controller_tick_idle(&ctrl));
    s61_assert(!app_controller_tick_idle(&ctrl));
    s61_assert(app_controller_tick_idle(&ctrl));
    s61_assert(ctrl.screen_idle);
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(!ctrl.screen_idle);
    s61_assert(ctrl.idle_ticks == 0u);
}

static void test_blink_and_encoder_halo_leds(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S49, 36u);

    uint8_t rep[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t white_bright = APP_LIGHTS_COLOR_WHITE_BRIGHT;
    uint8_t white_dim = (uint8_t)(APP_LIGHTS_COLOR_WHITE_HUE * 4u + 1u);
    uint8_t red_bright = (uint8_t)(APP_LIGHTS_COLOR_RED_HUE * 4u + 3u);
    uint8_t red_dim = (uint8_t)(APP_LIGHTS_COLOR_RED_HUE * 4u + 1u);

    /* Default S49 page: halo is white. */
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == white_bright);

    /* Shift held turns halo red; releasing restores white. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == red_bright);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == white_bright);

    /* Overdub blinks Rec LED; Playing blinks Tempo LED. */
    ctrl.transport_overdub = true;
    ctrl.transport_playing = true;
    app_controller_set_blink(&ctrl, true);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_RECORD] == red_bright);
    s61_assert(rep[1u + APP_LED_TEMPO] == white_bright);

    app_controller_set_blink(&ctrl, false);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_RECORD] == red_dim);
    s61_assert(rep[1u + APP_LED_TEMPO] == white_dim);

    /* Solid Recording keeps Rec bright regardless of blink_phase. */
    ctrl.transport_recording = true;
    app_controller_set_blink(&ctrl, false);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_RECORD] == red_bright);
}

/* docs/controls.md, "4-D encoder": bright = a valid tilt direction on the current page, dim =
 * unused. Q-Links has no left/right tilt; every other controller-owned page uses all four. */
static void test_encoder_ring_direction_mask_per_page(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    uint8_t white_bright = APP_LIGHTS_COLOR_WHITE_BRIGHT;
    /* app_lights_set_encoder_ring encodes an unused direction at brightness 1 (dim but lit), the
     * same convention as every other LED in this file; see app_lights.c. */
    uint8_t white_dim = (uint8_t)(APP_LIGHTS_COLOR_WHITE_HUE * 4u + 1u);
    uint8_t rep[APP_LIGHTS_BUTTON_REPORT_BYTES];

    /* Track page: all four tilt directions are valid (field move, bank shift). */
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_LEFT_INDEX] == white_bright);
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == white_bright);

    /* Q-Links page: only up/down (bank shift) is valid; left/right stays dim. */
    test_press_ok(&ctrl, APP_BTN_PAGE_QLINKS, true, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == white_bright);
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_DOWN_INDEX] == white_bright);
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_LEFT_INDEX] == white_dim);
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_RIGHT_INDEX] == white_dim);

    /* Mixer page: all four (up/down picks the knob row, left/right shifts the bank). */
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_LEFT_INDEX] == white_bright);
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == white_bright);

    /* Shift held forces the MPC's data wheel: all four light red regardless of page. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    uint8_t red_bright = (uint8_t)(APP_LIGHTS_COLOR_RED_HUE * 4u + 3u);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_LEFT_INDEX] == red_bright);
    s61_assert(rep[1u + APP_LIGHTS_ENCODER_UP_INDEX] == red_bright);
}

/* docs/controls.md, "4-D encoder": "Hold Shift to work the MPC from any page." Shift, or an
 * open MPC popup, must forward the dial and dial-enter instead of running local navigation. */
static void test_encoder_mpc_mode_forwarding(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    /* Shift held: a turn forwards CMD_NAV_DIAL, not the Track page's local track change. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_NAV_DIAL);
    s61_assert((int8_t)rx.payload_bytes[LAYOUT_CMD_NAV_DIAL_DELTA_OFFSET] == 3);

    /* Shift held: a push forwards CMD_NAV_BUTTON(DIAL_ENTER, pressed). */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_NAV_BUTTON);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_NAV_BUTTON_NAV_BUTTON_ID_OFFSET] == APP_NAV_BTN_DIAL_ENTER);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_NAV_BUTTON_PRESSED_OFFSET] == 1u);

    /* Release Shift: an open MPC popup keeps forwarding active even with Shift up. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    app_controller_on_mpc_popup(&ctrl, "Save As");
    s61_assert(app_controller_is_mpc_mode_active(&ctrl));
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_NAV_DIAL);

    /* Popup closed, no Shift: back to local Track page navigation with MSG_CMD_SELECT_TRACK. */
    app_controller_on_mpc_popup(&ctrl, "No Popup");
    s61_assert(!app_controller_is_mpc_mode_active(&ctrl));
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 2u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SELECT_TRACK);
}

/* docs/controls.md, "4-D encoder": resting a finger shows what turn, push, and tilt do. */
static void test_encoder_touch_job_hints(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TOUCH], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_JOB], "") == 0);

    app_controller_set_encoder_touch(&ctrl, true);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TOUCH], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_JOB], "Change the field") == 0);
    s61_assert(strcmp(g_capture.slots[S_JOB + 3], "Move the frame") == 0);

    ctrl.shift_held = true;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_JOB], "Data wheel") == 0);
    s61_assert(strcmp(g_capture.slots[S_JOB + 1], "Data wheel push") == 0);

    ctrl.shift_held = false;
    app_controller_set_encoder_touch(&ctrl, false);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TOUCH], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_JOB], "") == 0);
}

static void test_hardware_led_indices_and_colors(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    /* Pin all NI S49/S61 MK2 Report 0x80 LED indices (0..41). */
    s61_assert(APP_LED_MUTE == 0u);
    s61_assert(APP_LED_SOLO == 1u);
    s61_assert(APP_LED_F1_BASE == 2u);
    s61_assert(APP_LED_ENC_LEFT == 10u);
    s61_assert(APP_LED_ENC_UP == 11u);
    s61_assert(APP_LED_ENC_DOWN == 12u);
    s61_assert(APP_LED_ENC_RIGHT == 13u);
    s61_assert(APP_LED_SHIFT == 14u);
    s61_assert(APP_LED_SCALE == 15u);
    s61_assert(APP_LED_ARP == 16u);
    s61_assert(APP_LED_SCENE == 17u);
    s61_assert(APP_LED_UNDO == 18u);
    s61_assert(APP_LED_QUANTIZE == 19u);
    s61_assert(APP_LED_AUTO == 20u);
    s61_assert(APP_LED_PATTERN == 21u);
    s61_assert(APP_LED_PRESET_UP == 22u);
    s61_assert(APP_LED_PAGE_TRACK == 23u);
    s61_assert(APP_LED_LOOP == 24u);
    s61_assert(APP_LED_METRO == 25u);
    s61_assert(APP_LED_TEMPO == 26u);
    s61_assert(APP_LED_PRESET_DOWN == 27u);
    s61_assert(APP_LED_KEY_MODE == 28u);
    s61_assert(APP_LED_PLAY == 29u);
    s61_assert(APP_LED_RECORD == 30u);
    s61_assert(APP_LED_STOP == 31u);
    s61_assert(APP_LED_PAGE_LEFT == 32u);
    s61_assert(APP_LED_PAGE_RIGHT == 33u);
    s61_assert(APP_LED_CLEAR == 34u);
    s61_assert(APP_LED_BROWSER == 35u);
    s61_assert(APP_LED_PLUGIN == 36u);
    s61_assert(APP_LED_PAGE_MIXER == 37u);
    s61_assert(APP_LED_INSTANCE == 38u);
    s61_assert(APP_LED_MIDI == 39u);
    s61_assert(APP_LED_PAGE_SETUP == 40u);
    s61_assert(APP_LED_FIXED_VEL == 41u);
    s61_assert(APP_LED_PAGE_QLINKS == 36u);
    s61_assert(APP_LED_PAGE_CLIPS == 17u);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    uint8_t rep[APP_LIGHTS_BUTTON_REPORT_BYTES];

    /* STOP LED is bright ONLY while held (dim otherwise, never inverted). */
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_STOP] == 4u);
    s61_assert(rep[1u + APP_LED_FIXED_VEL] == 4u);
    test_press_ok(&ctrl, APP_BTN_STOP, true, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_STOP] == 7u);
    test_press_ok(&ctrl, APP_BTN_STOP, false, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_STOP] == 4u);

    /* FIXED_VEL LED toggles bright (7) / dim (4). */
    test_press_ok(&ctrl, APP_BTN_FIXED_VEL, true, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_FIXED_VEL] == 7u);
    test_press_ok(&ctrl, APP_BTN_FIXED_VEL, true, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_FIXED_VEL] == 4u);

    /* F1..F8 track RGB maps to nearest NI 17-color palette on Track & Mixer pages. */
    transport_message_t m0 = {
        MSG_STATE_TRACK_META, 9u, {0u, 255u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}};
    transport_message_t m1 = {
        MSG_STATE_TRACK_META, 9u, {1u, 0u, 0u, 255u, 0u, 0u, 0u, 0u, 0u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &m0, APP_CONTROLLER_OK);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &m1, APP_CONTROLLER_OK);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_F1_BASE + 0u] == (uint8_t)(1u * 4u + 3u));
    s61_assert(rep[1u + APP_LED_F1_BASE + 1u] == (uint8_t)(11u * 4u + 0u));
}

static void test_key_mode_toggle_and_key_lights(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    s61_assert(ctrl.key_lights_enabled);

    uint8_t btn_rep[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t key_rep[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_button_report(&ctrl.lights, btn_rep, true));
    s61_assert(btn_rep[1u + APP_LED_KEY_MODE] == 7u);

    transport_message_t kl = {MSG_STATE_KEY_LIGHTS, 6u, {48u, 1u, 3u, 31u, 47u, 55u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &kl, APP_CONTROLLER_OK);
    s61_assert(ctrl.lights.base_midi_note == 36u);
    s61_assert(app_lights_build_key_report(&ctrl.lights, key_rep, true));
    s61_assert(key_rep[1u + 12u] == 31u && key_rep[1u + 13u] == 47u && key_rep[1u + 14u] == 55u);

    /* Short press KEY_MODE turns key lights off, dims LED 28, shows banner. */
    test_press_ok(&ctrl, APP_BTN_KEY_MODE, true, &ctrl_side);
    s61_assert(!ctrl.key_lights_enabled);
    s61_assert(app_lights_build_button_report(&ctrl.lights, btn_rep, true));
    s61_assert(btn_rep[1u + APP_LED_KEY_MODE] == 4u);
    s61_assert(app_lights_build_key_report(&ctrl.lights, key_rep, true));
    s61_assert(key_rep[1u + 12u] == 0u && key_rep[1u + 13u] == 0u && key_rep[1u + 14u] == 0u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_MESSAGE], "Key lights off") == 0);

    /* Second press restores cached key lights and brightens LED 28. */
    test_press_ok(&ctrl, APP_BTN_KEY_MODE, true, &ctrl_side);
    s61_assert(ctrl.key_lights_enabled);
    s61_assert(app_lights_build_button_report(&ctrl.lights, btn_rep, true));
    s61_assert(btn_rep[1u + APP_LED_KEY_MODE] == 7u);
    s61_assert(app_lights_build_key_report(&ctrl.lights, key_rep, true));
    s61_assert(key_rep[1u + 12u] == 31u && key_rep[1u + 13u] == 47u && key_rep[1u + 14u] == 55u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_MESSAGE], "Key lights on") == 0);
}

static void test_mute_solo_tap_vs_chord_and_leds(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    uint8_t rep[APP_LIGHTS_BUTTON_REPORT_BYTES];
    transport_message_t rx;

    /* Initially unmuted/unsoloed -> both LEDs dim white (4). */
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_MUTE] == 4u);
    s61_assert(rep[1u + APP_LED_SOLO] == 4u);

    /* Tap MUTE: nothing on press, toggles current track on release, LED 0 = Orange (15). */
    test_press_ok(&ctrl, APP_BTN_MUTE, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_MUTE, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 0u && rx.payload_bytes[1] == APP_TRACK_PARAM_MUTE);
    s61_assert(rx.payload_bytes[2] == 1u);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_MUTE] == 15u);

    /* Tap SOLO: toggles current track on release, LED 1 = Blue (47). */
    test_press_ok(&ctrl, APP_BTN_SOLO, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_SOLO, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == 0u && rx.payload_bytes[1] == APP_TRACK_PARAM_SOLO);
    s61_assert(rx.payload_bytes[2] == 1u);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_SOLO] == 47u);

    /* MUTE + F3 chord toggles track 2, and releasing MUTE does NOT toggle track 0. */
    test_press_ok(&ctrl, APP_BTN_MUTE, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_F3, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == 2u && rx.payload_bytes[1] == APP_TRACK_PARAM_MUTE);
    test_press_ok(&ctrl, APP_BTN_MUTE, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

static void test_status_banner_and_shift_legend_delay(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* S_STATUS formatting and S_MESSAGE countdown. */
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_STATUS], "----") == 0);
    s61_assert(strcmp(g_capture.slots[S_MESSAGE], "") == 0);

    ctrl.transport_recording = true;
    ctrl.automation_write = true;
    ctrl.timing_correct_off = true;
    app_controller_show_message(&ctrl, "Quantize on");
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_STATUS], "Rwt-") == 0);
    s61_assert(strcmp(g_capture.slots[S_MESSAGE], "Quantize on") == 0);

    ctrl.transport_overdub = true;
    for (uint16_t t = 0u; t < APP_MESSAGE_DEFAULT_TICKS; t++) {
        (void)app_controller_tick_idle(&ctrl);
    }
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_STATUS], "Owt-") == 0);
    s61_assert(strcmp(g_capture.slots[S_MESSAGE], "") == 0);

    /* Shift legend waits 10 ticks and resets on any other button. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    for (uint8_t t = 0u; t < APP_SHIFT_LEGEND_DELAY_TICKS - 1u; t++) {
        (void)app_controller_tick_idle(&ctrl);
    }
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "track") == 0);

    (void)app_controller_tick_idle(&ctrl);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "legend") == 0);

    test_press_ok(&ctrl, APP_BTN_LOOP, true, &ctrl_side);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "track") == 0);
}

/* docs/controls.md, "Buttons": Scene alone opens Arrange, Shift+Scene opens Clips (the two
 * are swapped from a naive reading of the button name); Pattern alone opens Notes, Shift+
 * Pattern opens the Step Sequencer. */
static void test_scene_and_pattern_dispatch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    test_press_ok(&ctrl, APP_BTN_SCENE, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_ARRANGE);
    test_press_ok(&ctrl, APP_BTN_SCENE, false, &ctrl_side);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SCENE, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_CLIPS);
    test_press_ok(&ctrl, APP_BTN_SCENE, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    test_press_ok(&ctrl, APP_BTN_PATTERN, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_NOTES);
    test_press_ok(&ctrl, APP_BTN_PATTERN, false, &ctrl_side);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PATTERN, true, &ctrl_side);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_STEPS);
    test_press_ok(&ctrl, APP_BTN_PATTERN, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
}

/* docs/controls.md, "Plugin and sound settings": Plug-in opens Settings (the MPC's own
 * Settings/Copy/Close cycle takes over on later presses); Shift+Plug-in opens the Q-Links
 * mode-picker window. */
static void test_plugin_button_settings_and_qlink_picker(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    test_press_ok(&ctrl, APP_BTN_PLUGIN, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.active_page == APP_SOUND_PAGE_SETTINGS);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PROGRAM_EDIT && rx.payload_bytes[1] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PROGRAM_EDIT && rx.payload_bytes[1] == 0u);
    test_press_ok(&ctrl, APP_BTN_PLUGIN, false, &ctrl_side);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PLUGIN, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_WINDOW_ACTION);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_WINDOW_ACTION_ACTION_OFFSET] ==
        APP_WINDOW_ACTION_QLINK_MODE_PICKER);
    test_press_ok(&ctrl, APP_BTN_PLUGIN, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
}

/* docs/controls.md, "Knobs": Page L/R without Shift cycles Track -> Effects -> Q-Links 1-8 ->
 * Q-Links 9-16 and clamps at both ends; with Shift it instead shifts the 8-track bank. */
static void test_page_lr_knob_cycle_and_bank_shift(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    s61_assert(ctrl.active_page == APP_PAGE_TRACK && !ctrl.knob_show_effects);
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK && ctrl.knob_show_effects);
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_QLINKS && ctrl.qlink_page_index == 0u);
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_QLINKS && ctrl.qlink_page_index == 1u);
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_QLINKS && ctrl.qlink_page_index == 1u);

    test_press_ok(&ctrl, APP_BTN_BANK_PREV, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_BANK_PREV, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_BANK_PREV, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK && !ctrl.knob_show_effects);
    test_press_ok(&ctrl, APP_BTN_BANK_PREV, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK && !ctrl.knob_show_effects);

    /* Shift+Page L/R shifts the 8-track bank on the Track page. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.first_track_index == 8u);
    test_press_ok(&ctrl, APP_BTN_BANK_PREV, true, &ctrl_side);
    s61_assert(ctrl.first_track_index == 0u);

    /* Shift+Page L/R shifts 8 sequences on the Sequences page. */
    ctrl.active_page = APP_PAGE_ARRANGE;
    (void)app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_SEQUENCES);
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.arrange.focus_sequence_index == 8u);

    /* Shift+Page L/R shifts 8 song steps on the Song page. */
    (void)app_pages_arrange_set_page(&ctrl.arrange, APP_ARRANGE_PAGE_SONG);
    for (uint8_t i = 0u; i < 10u; i++) {
        s61_assert(app_pages_arrange_add_song_step(&ctrl.arrange, 0u, 1u) == APP_ARRANGE_OK);
    }
    test_press_ok(&ctrl, APP_BTN_BANK_NEXT, true, &ctrl_side);
    s61_assert(ctrl.arrange.selected_song_step_index == 8u);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
}

/* docs/controls.md, "Knobs", "Effects" row: the Track page's mirrored Effects knob row
 * (reached by Page L/R, knob_show_effects) sends FX_BYPASS for a bypass-knob turn, same as
 * the Effects page's own knobs (test_clips_and_sound_settings_knobs). */
static void test_track_effects_knob_row_bypass(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    ctrl.active_page = APP_PAGE_TRACK;
    ctrl.knob_show_effects = true;
    s61_assert(app_pages_sound_set_fx_slot(&ctrl.sound, 2u, "Reverb", true, 0u, 0u) ==
        APP_SOUND_OK);

    /* Knob 5 (index 4, slot 2's preset) stays a no-op. */
    s61_assert(app_controller_on_knob(&ctrl, 4u, 1, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Knob 6 (index 5, slot 2's bypass) flips Reverb from on to off. */
    s61_assert(app_controller_on_knob(&ctrl, 5u, 1, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == APP_SOUND_RPC_OP_FX_BYPASS);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 0u);
}

/* docs/controls.md, "Buttons": Mixer opens Track Mixer; Shift+Mixer jumps to Out1/2 when
 * already on Mixer, or opens the Pad Mixer window otherwise. Setup opens Options; Shift+
 * Setup opens the MPC's own menu. Track opens Main+Track (Shift+Track has no dedicated
 * behavior yet; it currently acts like a plain Track press, per app_controller_on_page_
 * button's comment). */
static void test_page_buttons_shift_variants(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    /* Shift+Mixer from elsewhere opens the Pad Mixer window, no page change. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_WINDOW_ACTION);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_WINDOW_ACTION_ACTION_OFFSET] ==
        APP_WINDOW_ACTION_PAD_MIXER);
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Plain Mixer opens the page and taps the MPC Mixer button. */
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_MIXER);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_MIXER && rx.payload_bytes[1] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    /* Shift+Mixer while already on Mixer toggles the Out1/2 display flag instead. */
    s61_assert(!ctrl.mixer_on_output);
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(ctrl.mixer_on_output);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Shift+Setup opens the MPC's own menu rather than our Options page. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PAGE_SETUP, true, &ctrl_side);
    s61_assert(ctrl.active_page != APP_PAGE_SETUP);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_WINDOW_ACTION);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_WINDOW_ACTION_ACTION_OFFSET] ==
        APP_WINDOW_ACTION_MPC_MENU);
    test_press_ok(&ctrl, APP_BTN_PAGE_SETUP, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Plain Track and Shift+Track both open Track and tap the MPC Main button (stub). */
    test_press_ok(&ctrl, APP_BTN_PAGE_TRACK, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_MAIN && rx.payload_bytes[1] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_PAGE_TRACK, false, &ctrl_side);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_PAGE_TRACK, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_MAIN);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_PAGE_TRACK, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
}

/* docs/controls.md, "Buttons": Shift+Clear opens a context-sensitive tools menu per page
 * instead of forwarding Erase; Shift+MIDI opens Sample Edit instead of the Sampler. */
static void test_shift_clear_tools_menu_and_shift_midi_sample_edit(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_PROJECT);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_CLEAR, false, &ctrl_side);

    ctrl.active_page = APP_PAGE_CLIPS;
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_CLIP);
    test_press_ok(&ctrl, APP_BTN_CLEAR, false, &ctrl_side);

    /* Shift+MIDI forwards the virtual Sample Edit id instead of the Sampler button. */
    test_press_ok(&ctrl, APP_BTN_MIDI, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_SAMPLE_EDIT && rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_MIDI, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_SAMPLE_EDIT && rx.payload_bytes[1] == 0u);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Plain MIDI (no Shift) still forwards the Sampler button normally. */
    test_press_ok(&ctrl, APP_BTN_MIDI, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_MIDI && rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_MIDI, false, &ctrl_side);
}

/* docs/controls.md, "Buttons": Shift+Stop rewinds to the start instead of plain Stop; Shift+
 * Quantize toggles Timing Correct directly instead of opening its window; Shift+Preset jumps
 * by 10 instead of 1. */
static void test_shift_stop_quantize_and_preset(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_STOP, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_GO_TO_START && rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_STOP, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_GO_TO_START && rx.payload_bytes[1] == 0u);

    s61_assert(!ctrl.timing_correct_off);
    test_press_ok(&ctrl, APP_BTN_QUANTIZE, true, &ctrl_side);
    s61_assert(ctrl.timing_correct_off);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_TIMING_CORRECT_TOGGLE &&
        rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_QUANTIZE, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_QUANTIZE, true, &ctrl_side);
    s61_assert(!ctrl.timing_correct_off);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_QUANTIZE, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    /* A single Shift+Preset press fires 10 press/release pairs at once, not one per press. */
    test_press_ok(&ctrl, APP_BTN_PRESET_UP, true, &ctrl_side);
    for (uint8_t i = 0u; i < 10u; i++) {
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PRESET_UP && rx.payload_bytes[1] == 1u);
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PRESET_UP && rx.payload_bytes[1] == 0u);
    }
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_PRESET_UP, false, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Plain Preset (no Shift) fires a single press/release as before. */
    test_press_ok(&ctrl, APP_BTN_PRESET_DOWN, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PRESET_DOWN && rx.payload_bytes[1] == 1u);
    test_press_ok(&ctrl, APP_BTN_PRESET_DOWN, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* docs/controls.md, "Buttons": holding Undo, Quantize, or Tempo and turning the encoder
 * redirects it to the MPC's own data wheel (Undo History scrub, Swing, BPM) instead of local
 * S61 navigation; app_controller_is_mpc_mode_active is what makes this true during a hold. */
static void test_hold_undo_quantize_tempo_encoder_forwarding(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    static const uint8_t hold_buttons[3] = {APP_BTN_UNDO, APP_BTN_QUANTIZE, APP_BTN_TEMPO};
    for (uint8_t i = 0u; i < 3u; i++) {
        test_press_ok(&ctrl, hold_buttons[i], true, &ctrl_side);
        s61_assert(app_controller_is_mpc_mode_active(&ctrl));
        (void)transport_recv(&mpc_side, &rx);

        s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
        s61_assert(ctrl.current_track_index == 0u);
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_NAV_DIAL);
        s61_assert((int8_t)rx.payload_bytes[LAYOUT_CMD_NAV_DIAL_DELTA_OFFSET] == 2);

        test_press_ok(&ctrl, hold_buttons[i], false, &ctrl_side);
        s61_assert(!app_controller_is_mpc_mode_active(&ctrl));
        (void)transport_recv(&mpc_side, &rx);
    }

    /* Without any hold, the same turn goes back to local Track-page navigation. */
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 1u);
}

/* docs/controls.md, "Options": "Screens > Idle screen after" (APP_OPTION_IDLE) picks
 * idle_timeout_ticks, both from a local Setup commit and from an inbound MSG_SETUP_OPTION_SET. */
static void test_idle_timeout_option_live_effect(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    s61_assert(ctrl.idle_timeout_ticks == APP_IDLE_TIMEOUT_TICKS_3_MIN);

    /* Setup tab 6 ("Screens"), row 0 (APP_OPTION_IDLE): push to pick, turn twice 1 -> 3
     * ("Never"), push to commit. Drain the Setup button's own press/release pair first. */
    transport_message_t drain_rx;
    test_press_ok(&ctrl, APP_BTN_PAGE_SETUP, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &drain_rx) == TRANSPORT_STATUS_OK);
    s61_assert(transport_recv(&mpc_side, &drain_rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_F7, true, &ctrl_side);
    s61_assert(ctrl.setup_nav.tab_index == 6u);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.setup_nav.pick_choice_index == 1u);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.setup_nav.pick_choice_index == 3u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);

    s61_assert(app_options_get(&ctrl.options, APP_OPTION_IDLE) == 3u);
    s61_assert(ctrl.idle_timeout_ticks == 0u);
    transport_message_t commit_rx;
    s61_assert(transport_recv(&mpc_side, &commit_rx) == TRANSPORT_STATUS_OK);
    s61_assert(commit_rx.message_type == MSG_SETUP_OPTION_SET);

    /* An inbound MSG_SETUP_OPTION_SET applies the same side effect. */
    transport_message_t opt_msg = {MSG_SETUP_OPTION_SET, 2u, {APP_OPTION_IDLE, 0u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &opt_msg, APP_CONTROLLER_OK);
    s61_assert(ctrl.idle_timeout_ticks == APP_IDLE_TIMEOUT_TICKS_1_MIN);
}

/* docs/controls.md, "Options": "Knobs > Speed" (APP_OPTION_SPEED) picks the coarse knob step;
 * Shift always uses the fine step regardless of Speed. */
static void test_knob_speed_option_live_effect(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    /* Fast (2): coarse step 8. Volume starts at 100. */
    app_options_set(&ctrl.options, APP_OPTION_SPEED, 2u);
    s61_assert(app_controller_on_knob(&ctrl, 1u, 2, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[2] == 116u);

    /* Slow (0): coarse step 2. */
    app_options_set(&ctrl.options, APP_OPTION_SPEED, 0u);
    s61_assert(app_controller_on_knob(&ctrl, 1u, 1, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[2] == 118u);
}

/* docs/controls.md, "Options": "Touch strip" (APP_OPTION_DRUM_STRIP / APP_OPTION_OTHER_STRIP)
 * pick Roll/Fader/Off for the touch strip; Shift always scrubs regardless of track type. */
static void test_strip_mode_option_live_effect(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    /* Default, non-Drum track: Other strip default 1 (Fader). */
    s61_assert(app_controller_on_strip(&ctrl, 64u, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_FADER);

    /* Other strip set to Off (2). */
    app_options_set(&ctrl.options, APP_OPTION_OTHER_STRIP, 2u);
    s61_assert(app_controller_on_strip(&ctrl, 64u, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_OFF);

    /* Drum track: Drum strip default 0 (Roll). */
    (void)memcpy(ctrl.current_track_type, "Drum", 5u);
    s61_assert(app_controller_on_strip(&ctrl, 64u, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_ROLL);

    /* Shift always scrubs, regardless of track type or option. */
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    s61_assert(app_controller_on_strip(&ctrl, 64u, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_SCRUB);
}

/* docs/controls.md, "Options": "Buttons > Rec" (APP_OPTION_REC) picks Rec's plain action;
 * Shift + Rec always does the other one. */
static void test_rec_overdub_option_live_effect(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    /* Default (0, Record): plain Rec records, Shift + Rec overdubs. Each press/release pair
     * sends one MSG_CMD_PRESS_BUTTON each; drain the release too. */
    test_press_ok(&ctrl, APP_BTN_RECORD, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_RECORD);
    test_press_ok(&ctrl, APP_BTN_RECORD, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_RECORD, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_OVERDUB);
    test_press_ok(&ctrl, APP_BTN_RECORD, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    /* Overdub (1): the two swap. */
    app_options_set(&ctrl.options, APP_OPTION_REC, 1u);
    test_press_ok(&ctrl, APP_BTN_RECORD, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_OVERDUB);
    test_press_ok(&ctrl, APP_BTN_RECORD, false, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_RECORD, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_RECORD);
}

/* docs/controls.md, "Options": "Screens > First page" (APP_OPTION_FIRST_PAGE) picks the page
 * shown at startup/reconnect; app_controller_handle_hello applies it on every MSG_HELLO. */
static void test_first_page_option_applied_at_handshake(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    app_options_set(&ctrl.options, APP_OPTION_FIRST_PAGE, 3u);
    ctrl.active_page = APP_PAGE_MIXER;

    transport_message_t hello = {MSG_HELLO, 3u, {PROTOCOL_VERSION_V1, 0x01u, 0x00u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &hello, APP_CONTROLLER_OK);

    s61_assert(ctrl.active_page == APP_PAGE_QLINKS);
    s61_assert(ctrl.qlink_page_index == 1u);
}

/* docs/controls.md, "Options": "Lights > Button brightness" / "Key brightness"
 * (APP_OPTION_BUTTON_LEVEL / APP_OPTION_KEY_LEVEL) step up a dim button/key's backlight; the
 * active/bright state always stays at the hardware's top level. */
static void test_button_and_key_brightness_option_live_effect(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    uint8_t rep[APP_LIGHTS_BUTTON_REPORT_BYTES];

    uint8_t white_dim = (uint8_t)(APP_LIGHTS_COLOR_WHITE_HUE * 4u + 1u);
    uint8_t white_dim_medium = (uint8_t)(APP_LIGHTS_COLOR_WHITE_HUE * 4u + 2u);

    /* Low (default): LOOP idles at white-dim; STOP, which uses brightness 0, never moves. */
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_LOOP] == white_dim);
    s61_assert(rep[1u + APP_LED_STOP] == 4u /* APP_COLOR_SINGLE_DIM, private to app_controller.c */);

    /* Medium: LOOP's idle dim steps up one level; STOP still doesn't move. */
    app_options_set(&ctrl.options, APP_OPTION_BUTTON_LEVEL, 1u);
    test_press_ok(&ctrl, APP_BTN_STOP, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_STOP, false, &ctrl_side);
    s61_assert(app_lights_build_button_report(&ctrl.lights, rep, true));
    s61_assert(rep[1u + APP_LED_LOOP] == white_dim_medium);
    s61_assert(rep[1u + APP_LED_STOP] == 4u /* APP_COLOR_SINGLE_DIM, private to app_controller.c */);

    /* Key brightness: one dim (root-less) key and one bright (root) key. */
    uint8_t dim_color = (uint8_t)(1u * 4u + 1u);
    uint8_t bright_color = (uint8_t)(1u * 4u + 3u);
    transport_message_t kl =
        {MSG_STATE_KEY_LIGHTS, 5u, {48u, 1u, 2u, dim_color, bright_color}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &kl, APP_CONTROLLER_OK);
    uint8_t key_rep[APP_LIGHTS_KEY_REPORT_BYTES];
    s61_assert(app_lights_build_key_report(&ctrl.lights, key_rep, true));
    s61_assert(key_rep[1u + (48u - 36u)] == dim_color);
    s61_assert(key_rep[1u + (49u - 36u)] == bright_color);

    app_options_set(&ctrl.options, APP_OPTION_KEY_LEVEL, 1u);
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &kl, APP_CONTROLLER_OK);
    s61_assert(app_lights_build_key_report(&ctrl.lights, key_rep, true));
    s61_assert(key_rep[1u + (48u - 36u)] == (uint8_t)(1u * 4u + 2u));
    s61_assert(key_rep[1u + (49u - 36u)] == bright_color);
}

/* docs/controls.md, "Options": "Buttons with Shift > Shift + F1-F8" (APP_OPTION_SHIFT_KEYS)
 * picks Record arm, Monitor, Mute, or Solo on the Mixer page. */
static void test_shift_f1f8_monitor_solo_option_on_mixer_page(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);

    /* Record arm (0): Shift + F8 arms track 7. */
    app_options_set(&ctrl.options, APP_OPTION_SHIFT_KEYS, 0u);
    test_press_ok(&ctrl, APP_BTN_F8, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 7u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_RECORD_ARM);
    s61_assert(rx.payload_bytes[2] == 1u);
    s61_assert((ctrl.track_bank[7].flags & APP_TRACK_FLAG_ARMED) != 0u);

    /* Monitor (1): Shift + F1 cycles track 0's monitor mode. */
    app_options_set(&ctrl.options, APP_OPTION_SHIFT_KEYS, 1u);
    test_press_ok(&ctrl, APP_BTN_F1, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_MONITOR);
    s61_assert(rx.payload_bytes[2] == 1u);
    s61_assert(ctrl.track_bank[0].monitor_u8 == 1u);

    /* Solo (3): Shift + F2 toggles track 1's solo. */
    app_options_set(&ctrl.options, APP_OPTION_SHIFT_KEYS, 3u);
    test_press_ok(&ctrl, APP_BTN_F2, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_SOLO);
    s61_assert((ctrl.track_bank[1].flags & APP_TRACK_FLAG_SOLO) != 0u);
}

/* Task D: docs/controls.md, "Buttons" Shift-chord column; helper/screens.c's page_legend reads
 * 36 S_LEGEND slots (4 columns x 9 rows, column-major). Cover every slot for two representative
 * states: the defaults, and one with every dynamic slot's non-default branch active. */
static void test_legend_renders_36_slots(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.shift_held = true;
    ctrl.shift_hold_ticks = APP_SHIFT_LEGEND_DELAY_TICKS;

    static const char *const EXPECTED[APP_LEGEND_SLOT_COUNT] = {
        [0] = "SCALE|Grid View", [1] = "ARP|Arpeggiator", [2] = "UNDO|Redo",
        [3] = "QUANTIZE|TC on or off", [4] = "AUTO|Automation off", [5] = "METRO|Count-in",
        [6] = "PLAY|From the start", [7] = "REC|Overdub", [8] = "STOP|Go to the start",
        [9] = "M|Unmute all tracks", [10] = "S|Unsolo all tracks", [11] = "PRESET|Steps of 10",
        [12] = "PAGE|Steps of 8 tracks", [13] = "SCENE|Arrange|Clips",
        [14] = "PATTERN|Notes|Step Sequencer", [15] = "TRACK|Main|Track View",
        [16] = "KEY MODE|Key lights|Add a track", [17] = "", [18] = "BROWSER|Save the project",
        [19] = "CLEAR|Project tools", [20] = "PLUG-IN|Q-Links", [21] = "MIXER|Pad Mixer",
        [22] = "INSTANCE|Sequences", [23] = "MIDI|Sampler|Sample Edit", [24] = "SETUP|MPC Menu",
        [25] = "", [26] = "", [27] = "KNOBS|Small steps", [28] = "STRIP|Song position",
        [29] = "FIXED VEL|Half Level", [30] = "", [31] = "",
        [32] = "UNDO|Hold, turn: history", [33] = "TRACK|Hold: all tracks",
        [34] = "QUANTIZE|Hold, turn: swing", [35] = "GRAY|Without Shift"
    };

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "legend") == 0);
    for (uint16_t i = 0u; i < APP_LEGEND_SLOT_COUNT; i++) {
        s61_assert(strcmp(g_capture.slots[S_LEGEND + i], EXPECTED[i]) == 0);
    }

    /* Every dynamic slot's other branch: Overdub default, Clip tools, Mixer page, MPC-mode
     * encoder, and Arrange's loop hint. */
    app_options_set(&ctrl.options, APP_OPTION_REC, 1u);
    ctrl.tools_menu_requested = APP_TOOLS_MENU_CLIP;
    ctrl.active_page = APP_PAGE_MIXER;
    ctrl.encoder_mpc_mode = true;

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "legend") == 0);
    s61_assert(strcmp(g_capture.slots[S_LEGEND + 7u], "REC|Record") == 0);
    s61_assert(strcmp(g_capture.slots[S_LEGEND + 19u], "CLEAR|Clip tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_LEGEND + 21u], "MIXER|Out 1/2") == 0);
    s61_assert(strcmp(g_capture.slots[S_LEGEND + 30u], "ENCODER|MPC data wheel") == 0);
}

/* Task A.2: docs/controls.md's Mixer page sinks a dB string per track (S_TRACK_VOLUME), a
 * monitor-mode word per track (S_MONITOR), and a "level dBtext" pair per send per track
 * (S_SEND). An unused bank slot sinks blanks rather than stale/fake data. */
static void test_mixer_screen_slots(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_MIXER;

    ctrl.track_bank[0].is_used = true;
    ctrl.track_bank[0].volume_u8 = APP_PARAM_VALUE_MAX;
    ctrl.track_bank[0].monitor_u8 = 2u;
    ctrl.track_bank[0].send_u8[0] = APP_PARAM_VALUE_MAX;
    ctrl.track_bank[0].send_u8[1] = 0u;
    ctrl.track_bank[1].is_used = false;

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);

    s61_assert(strcmp(g_capture.slots[S_TRACK_VOLUME + 0u], "+6.00dB") == 0);
    s61_assert(strcmp(g_capture.slots[S_MONITOR + 0u], "AUTO") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEND + (0u * APP_BANK_TRACK_COUNT) + 0u], "1000 0.00dB") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEND + (1u * APP_BANK_TRACK_COUNT) + 0u], "0 -INF dB") == 0);

    s61_assert(strcmp(g_capture.slots[S_TRACK_VOLUME + 1u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_MONITOR + 1u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_SEND + (0u * APP_BANK_TRACK_COUNT) + 1u], "") == 0);

    /* docs/controls.md, "4-D encoder": Mixer Turn selects a track (MSG_CMD_SELECT_TRACK),
     * Push resets the knob row to Volume; this replaces the old (buggy) Turn-steps-mixer_row. */
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);
    ctrl.mixer_row = APP_MIXER_ROW_SEND_1;
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SELECT_TRACK);
    s61_assert(rx.payload_bytes[0] == 1u);
    s61_assert(ctrl.mixer_row == APP_MIXER_ROW_SEND_1);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.mixer_row == APP_MIXER_ROW_VOLUME);
}

/* docs/controls.md, "Mixer": "Returns, outputs, and submixes: two more groups follow the last
 * tracks: Returns 1-4 with the first four outputs, and the submixes." A bank of returns/outputs/
 * submixes renders S_FIRST_TRACK as the "0" sentinel screens.c's masters_shown() reads, and each
 * such slot's S_TRACK_FLAGS starts with its label (screens.h's S_TRACK_FLAGS comment: "R1-R4 =
 * returns, O1 = the main output, B1 = submix 1") instead of a plain track number. */
static void test_mixer_returns_outputs_submix_bank_labels(void)
{
    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_MIXER;
    ctrl.first_track_index = 16u;

    /* A normal bank (still all bank_kind NORMAL, the init default) shows real track numbers. */
    ctrl.track_bank[0].is_used = true;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_FIRST_TRACK], "17") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 0u], "") == 0);

    /* Returns 1-4 followed by Outputs 1-4: bank_kind/bank_index per slot, as STATE_TRACK_META
     * would set them (app_controller_store_track_meta_bank_slot). */
    for (uint8_t i = 0u; i < 4u; i++) {
        ctrl.track_bank[i].is_used = true;
        ctrl.track_bank[i].bank_kind = APP_TRACK_BANK_KIND_RETURN;
        ctrl.track_bank[i].bank_index = i;
        ctrl.track_bank[4u + i].is_used = true;
        ctrl.track_bank[4u + i].bank_kind = APP_TRACK_BANK_KIND_OUTPUT;
        ctrl.track_bank[4u + i].bank_index = i;
    }
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_FIRST_TRACK], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 0u], "R1") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 3u], "R4") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 4u], "O1") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 7u], "O4") == 0);

    /* A muted Return still carries its label ahead of the usual flag letters. */
    ctrl.track_bank[0].flags |= APP_TRACK_FLAG_MUTE;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 0u], "R1m") == 0);

    /* Submixes: B1, B2, ... */
    (void)memset(ctrl.track_bank, 0, sizeof(ctrl.track_bank));
    ctrl.track_bank[0].is_used = true;
    ctrl.track_bank[0].bank_kind = APP_TRACK_BANK_KIND_SUBMIX;
    ctrl.track_bank[0].bank_index = 0u;
    ctrl.track_bank[1].is_used = true;
    ctrl.track_bank[1].bank_kind = APP_TRACK_BANK_KIND_SUBMIX;
    ctrl.track_bank[1].bank_index = 1u;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_FIRST_TRACK], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 0u], "B1") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_FLAGS + 1u], "B2") == 0);
}

/* Task B.1/B.2/B.3: S_FIRST_ROW is always "0" (no scroll state of its own); S_TARGET names the
 * outlined track plus "arrangement" or "row N"; a plain encoder push launches every visible
 * track's outlined row (looping the single-track MSG_CMD_LAUNCH_CLIP); Shift+push stops all
 * (visible) clips by sending clip_row 0 to every visible track instead. */
static void test_clips_first_row_target_and_row_launch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_CLIPS;
    ctrl.track_bank[0].is_used = true;
    (void)snprintf(ctrl.track_bank[0].name, sizeof(ctrl.track_bank[0].name), "Drums");

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_FIRST_ROW], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_TARGET], "Drums, arrangement") == 0);

    ctrl.clip_row_index = 3u;
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_FIRST_ROW], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_TARGET], "Drums, row 3") == 0);

    /* Plain push: one MSG_CMD_LAUNCH_CLIP per visible track, all at the outlined row. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    transport_message_t rx;
    for (uint8_t i = 0u; i < APP_BANK_TRACK_COUNT; i++) {
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_LAUNCH_CLIP);
        s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] == i);
        s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] == 3u);
    }
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Shift+push: clip_row 0 (arrangement) for every visible track, regardless of the outlined
     * row; this overrides Shift's usual "send the turn/push to the MPC instead" rule. */
    ctrl.shift_held = true;
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    for (uint8_t i = 0u; i < APP_BANK_TRACK_COUNT; i++) {
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_LAUNCH_CLIP);
        s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] == i);
        s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] == 0u);
    }
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Shift+F2 returns only track 1 to its arrangement (clip_row 0), not the outlined row. */
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_F2, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_LAUNCH_CLIP);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] == 1u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* Once MSG_STATE_TRACK_META has reported total_track_count, row launch and stop-all cover every
 * track of the project by track_index (0..total_track_count-1), not just the 8 tracks currently
 * banked in (app_controller_launch_clip_row). */
static void test_clips_row_launch_covers_full_project_track_count(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_CLIPS;
    ctrl.first_track_index = 8u;
    ctrl.total_track_count = 11u;

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    transport_message_t rx;
    for (uint8_t i = 0u; i < 11u; i++) {
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_LAUNCH_CLIP);
        s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] == i);
        s61_assert(rx.payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] == 0u);
    }
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* Task B.5: the Clip Tools menu (Shift+Clear) lists all 10 items through a sliding 7-row
 * window, and a destructive item (Delete clip / Delete row) opens a Keep it/Delete confirm
 * before closing the menu; nothing is sent to the MPC yet (no matching MSG_CMD_* exists). */
static void test_clip_tools_menu_scroll_and_delete_confirm(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_CLIPS;
    transport_message_t rx;

    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_CLIP);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Clip tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Clip tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Duplicate clip") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 6u], "Delete row") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT], "Not sent to the MPC yet") == 0);

    /* Turn to the last item (index 10, "Project"): the window slides to start at index 4
     * ("Clip settings") so index 10 stays the last (7th) of the 7 visible rows. */
    for (uint8_t i = 0u; i < APP_CLIP_TOOLS_ITEM_COUNT - 1u; i++) {
        s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    }
    s61_assert(ctrl.clip_tools_item_index == APP_CLIP_TOOLS_ITEM_COUNT - 1u);
    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Clip settings") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Delete row") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 6u], "Project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "6") == 0);

    /* Picking "Project" here (docs/controls.md, "Projects": "pick Project in the clip or
     * arrange tools") opens Project Tools instead of closing the menu. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_PROJECT);
    s61_assert(ctrl.project_tools_item_index == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Back to Clip Tools, turning onto "Delete row" (item index 6; app_controller.c's own
     * APP_CLIP_TOOLS_ITEM_DELETE_ROW is file-scope, so the literal is repeated here) and pushing
     * opens the destructive confirm. */
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_SHIFT, true, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_CLIP);
    test_press_ok(&ctrl, APP_BTN_SHIFT, false, &ctrl_side);
    for (uint8_t i = 0u; i < 6u; i++) {
        s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    }
    s61_assert(ctrl.clip_tools_item_index == 6u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.clip_tools_confirming);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_CLIP);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Keep it") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Delete") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT], "Delete the whole row?") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT + 1u], "Not sent to the MPC yet") == 0);

    /* Turn to "Delete" and push closes the menu; nothing went to the MPC. */
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.clip_tools_confirm_choice == 1u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.clip_tools_confirming);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_CLIP);

    /* No MSG_CMD_* exists for any Clip Tools item yet, so nothing reached the MPC this whole
     * test: Shift+Clear, the encoder turns/pushes, and the confirm all stayed purely local. */
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* Re-opens the Sequence Tools menu (Shift+Clear), the same four presses every sub-test below
 * needs between checks; factored out once rather than repeated 11 times. */
static void test_sequence_tools_reopen(app_controller_t *ctrl, transport_t *ctrl_side)
{
    test_press_ok(ctrl, APP_BTN_SHIFT, true, ctrl_side);
    test_press_ok(ctrl, APP_BTN_CLEAR, true, ctrl_side);
    s61_assert(ctrl->tools_menu_requested == APP_TOOLS_MENU_SEQUENCE);
    test_press_ok(ctrl, APP_BTN_SHIFT, false, ctrl_side);
}

/* Sequence Tools (Shift+Clear on the Sequences page): the full 11-line order docs/controls.md
 * gives (Name, Copy to a new sequence, Add to the song, Double or half length, Insert or delete
 * bars, Copy bars, Transpose, Transpose notes, Tempo, Time signature, Clear). Length/Bars/
 * Transpose/Tempo/Clear each open a submenu instead of sending straight away; Bars' own "Delete
 * bars" row additionally needs a confirm, the same shape Clip Tools' own destructive items use. */
static void test_sequence_tools_menu_items_and_rpc_dispatch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_ARRANGE;
    ctrl.arrange.active_page = APP_ARRANGE_PAGE_SEQUENCES;
    ctrl.arrange.active_sequence_index = 5u;
    transport_message_t rx;

    test_sequence_tools_reopen(&ctrl, &ctrl_side);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Sequence tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Sequence tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Name") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Copy to a new sequence") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Add to the song") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 3u], "Double or half length") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 4u], "Insert or delete bars") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 5u], "Copy bars") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 6u], "Transpose") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);

    /* "Name" (item 0): sends RPC_OP_SEQUENCE_WINDOW (op 9) with arg_a 3 (Sequence Settings). */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 9u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 3u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Copy to a new sequence" (item 1): op 12 (RPC_OP_SEQUENCE_ACTION), arg_a 0. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Add to the song" (item 2): op 13 (RPC_OP_SEQUENCE_ADD_TO_SONG), arg_a is the active
     * sequence index (set to 5 above). */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 13u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 5u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Double or half length" (item 3) opens a 2-entry submenu; "Half the length" (index 1)
     * sends op 12, arg_a 2 (APP_SEQUENCE_ACTION_HALF_LENGTH). */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.sequence_tools_submenu_index == 0u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Double the length") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Half the length") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);
    s61_assert(!ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Insert or delete bars" (item 4) opens a 2-entry submenu; "Insert bars" (index 0) sends
     * op 12, arg_a 3 straight away. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 4, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_in_submenu);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Insert bars") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Delete bars") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 3u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Delete bars" (index 1) instead asks first, starting on "Keep it"; "Keep it" backs out
     * to the Bars submenu with nothing sent, "Delete" sends op 12, arg_a 4 and closes the menu. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 4, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_confirming);
    s61_assert(ctrl.sequence_tools_confirm_choice == 0u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Keep it") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Delete") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.sequence_tools_confirming);
    s61_assert(ctrl.sequence_tools_in_submenu); /* "Keep it": back to the Bars submenu */
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_SEQUENCE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_confirming);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_confirm_choice == 1u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.sequence_tools_confirming);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 4u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Copy bars" (item 5): op 9, arg_a 0, straight away (unchanged from before this menu grew
     * its five new items). */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 5, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 9u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Transpose notes" (item 7): op 9, arg_a 1. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 7, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_item_index == 7u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 9u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Time signature" (item 9): op 9, arg_a 2. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 9, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_item_index == 9u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 9u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Transpose" (item 6) opens a 49-entry submenu (-24..+24), defaulting to "0" (index 24),
     * window sliding so it is the 7th (last) visible row. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 6, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.sequence_tools_submenu_index == 24u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_SEQUENCE);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 6u], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "6") == 0);

    /* Turn +1 (to "+1", index 25) and push: op 11 (RPC_OP_SEQUENCE_TRANSPOSE), arg_a 25. */
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_submenu_index == 25u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 11u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 25u);
    s61_assert(!ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Tempo" (item 8) opens a 2-entry submenu, defaulting to "Its own tempo" (0). */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 8, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.sequence_tools_submenu_index == 0u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Its own tempo") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "The global tempo") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);

    /* Turn to "The global tempo" (index 1) and push: op 10 (RPC_OP_SEQUENCE_TEMPO), arg_a 1. */
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_submenu_index == 1u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 10u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Clear" (item 10) opens a 3-entry submenu, starting on "Keep it" (docs/controls.md:
     * "starts on Keep it"); picking it closes the menu with nothing sent. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 10, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.sequence_tools_submenu_index == 0u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Keep it") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Clear notes") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Clear everything") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.sequence_tools_in_submenu);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* "Clear everything" (index 2): op 12, arg_a 6 (APP_SEQUENCE_ACTION_CLEAR_ALL). */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 10, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 6u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* Re-open, then plain Clear (no Shift) closes the whole menu without sending anything,
     * the same convention Clip Tools' own menu closes by. */
    test_sequence_tools_reopen(&ctrl, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* Re-opens the Arrange Tools menu (Shift+Clear on the Arrange page's own Arrange sub-page), the
 * same three presses every sub-test below needs between checks; mirrors test_sequence_tools_
 * reopen exactly. */
static void test_arrange_tools_reopen(app_controller_t *ctrl, transport_t *ctrl_side)
{
    test_press_ok(ctrl, APP_BTN_SHIFT, true, ctrl_side);
    test_press_ok(ctrl, APP_BTN_CLEAR, true, ctrl_side);
    s61_assert(ctrl->tools_menu_requested == APP_TOOLS_MENU_ARRANGE);
    test_press_ok(ctrl, APP_BTN_SHIFT, false, ctrl_side);
}

/* Arrange Tools (Shift+Clear on the Arrange page): docs/controls.md, "Arrange", "Arrange tools":
 * "insert, delete, or copy bars, double or halve the length, transpose, switch the tempo, set
 * the time signature, copy the arrangement to a new sequence, or clear it. They work like the
 * sequence tools." The 8-line order below follows that sentence; every op/arg_a is the exact one
 * Sequence Tools already sends, with arg_b 1 instead of 0 (see app_controller.c's
 * APP_ARRANGE_RPC_ARG_B) so lua/mpc_adapter.lua shows the MPC's Next Sequence screen and returns
 * to Arrange. */
static void test_arrange_tools_menu_items_and_rpc_dispatch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    ctrl.active_page = APP_PAGE_ARRANGE;
    ctrl.arrange.active_page = APP_ARRANGE_PAGE_ARRANGE;
    transport_message_t rx;

    test_arrange_tools_reopen(&ctrl, &ctrl_side);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Arrange tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Arrange tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Insert or delete bars") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Copy bars") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Double or half length") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 3u], "Transpose") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 4u], "Tempo") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 5u], "Time signature") == 0);
    s61_assert(
        strcmp(g_capture.slots[S_CHOICE + 6u], "Copy the arrangement to a new sequence") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);

    /* "Insert or delete bars" (item 0) opens a 2-entry submenu; "Insert bars" (index 0) sends
     * op 12 (RPC_OP_SEQUENCE_ACTION), arg_a 3, arg_b 1. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange_tools_in_submenu);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Insert bars") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Delete bars") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 3u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Delete bars" (index 1) asks first, same as Sequence Tools' own Bars submenu. "Delete"
     * sends op 12, arg_a 4, arg_b 1. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange_tools_confirming);
    s61_assert(ctrl.arrange_tools_confirm_choice == 0u);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange_tools_confirm_choice == 1u);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.arrange_tools_confirming);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 4u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Copy bars" (item 1): op 9 (RPC_OP_SEQUENCE_WINDOW), arg_a 0, arg_b 1, straight away. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 9u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Double or half length" (item 2) opens a 2-entry submenu; "Half the length" (index 1)
     * sends op 12, arg_a 2, arg_b 1. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Transpose" (item 3) opens the same 49-entry submenu, defaulting to "0" (index 24); turn
     * +1 and push sends op 11 (RPC_OP_SEQUENCE_TRANSPOSE), arg_a 25, arg_b 1. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange_tools_in_submenu);
    s61_assert(ctrl.arrange_tools_submenu_index == 24u);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 11u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 25u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(!ctrl.arrange_tools_in_submenu);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Tempo" (item 4) opens the same 2-entry own/global submenu; "The global tempo" (index 1)
     * sends op 10 (RPC_OP_SEQUENCE_TEMPO), arg_a 1, arg_b 1. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 4, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 10u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 1u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Time signature" (item 5): op 9, arg_a 2, arg_b 1, straight away. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 5, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 9u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Copy the arrangement to a new sequence" (item 6): op 12, arg_a 0 (the exact arg_a Sequence
     * Tools' own "Copy to a new sequence" sends), arg_b 1, straight away. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 6, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Clear" (item 7) opens the same 3-entry submenu, starting on "Keep it"; "Clear everything"
     * (index 2) sends op 12, arg_a 6, arg_b 1. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 7, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.arrange_tools_in_submenu);
    s61_assert(ctrl.arrange_tools_submenu_index == 0u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Keep it") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Clear notes") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Clear everything") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 6u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Project" (item 8, docs/controls.md, "Projects": "pick Project in the clip or arrange
     * tools") opens Project Tools instead of closing the menu or sending anything. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 8, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_PROJECT);
    s61_assert(ctrl.project_tools_item_index == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* Re-open, then plain Clear (no Shift) closes the whole menu without sending anything,
     * the same convention Clip/Sequence Tools' own menus close by. */
    test_arrange_tools_reopen(&ctrl, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* Re-opens the Project Tools menu (Shift+Clear on the Track page, outside the clip, arrange,
 * sequence, and song pages) the same four presses every sub-test below needs between checks. */
static void test_project_tools_reopen(app_controller_t *ctrl, transport_t *ctrl_side)
{
    ctrl->active_page = APP_PAGE_TRACK;
    test_press_ok(ctrl, APP_BTN_SHIFT, true, ctrl_side);
    test_press_ok(ctrl, APP_BTN_CLEAR, true, ctrl_side);
    s61_assert(ctrl->tools_menu_requested == APP_TOOLS_MENU_PROJECT);
    test_press_ok(ctrl, APP_BTN_SHIFT, false, ctrl_side);
}

/* Project Tools (Shift+Clear outside the clip, arrange, sequence, and song pages, or the
 * "Project" line the two sibling tests above add to Clip/Arrange Tools): docs/controls.md,
 * "Projects", "Project tools": "Save new version, Open a project, New project, Export mix,
 * Notes and automation." Three reuse the existing Project Selector flow (app_pages_sound.c);
 * "Notes and automation" is a plain local page switch; only "Export mix" sends a new RPC op. */
static void test_project_tools_menu_items_and_dispatch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    transport_message_t rx;

    test_project_tools_reopen(&ctrl, &ctrl_side);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Project tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Project tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Save new version") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Open a project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "New project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 3u], "Export mix") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 4u], "Notes and automation") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 5u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);

    /* "Save new version" (item 0): op 4 (APP_SOUND_RPC_OP_SAVE_VERSION), straight away. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == APP_SOUND_RPC_OP_SAVE_VERSION);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Open a project" (item 1): switches to the existing Project Selector's own main list,
     * the same page app_pages_sound_open_projects already builds for the power-on list --
     * nothing new sent to the MPC. */
    test_project_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.active_page == APP_SOUND_PAGE_LIST);
    s61_assert(ctrl.sound.list.kind == APP_LIST_KIND_PROJECTS);
    s61_assert(ctrl.sound.project_view == APP_PROJECT_VIEW_MAIN);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* "New project" (item 2): switches to that same Project Selector's own "ask first" confirm
     * (APP_PROJECT_VIEW_CONFIRM_NEW), not straight to APP_SOUND_RPC_OP_EMPTY_PROJECT -- docs/
     * controls.md: "It asks first, because this discards unsaved work." */
    test_project_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.project_view == APP_PROJECT_VIEW_CONFIRM_NEW);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* "Export mix" (item 3): op 14 (the next free op after Sequence/Arrange Tools' own 9-13),
     * arg_a 0, arg_b 0, straight away -- the only genuinely new RPC this menu needs. */
    test_project_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_EFFECTS_RPC);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 14u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 0u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Notes and automation" (item 4): a plain local page switch to the existing Notes page,
     * nothing sent to the MPC. */
    test_project_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 4, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_NOTES);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Re-open, then plain Clear (no Shift) closes the whole menu without sending anything, the
     * same convention every other tools menu closes by. */
    test_project_tools_reopen(&ctrl, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

/* Re-opens the Song Tools menu (Shift+Clear on the Song page) the same four presses every
 * sub-test below needs between checks. */
static void test_song_tools_reopen(app_controller_t *ctrl, transport_t *ctrl_side)
{
    ctrl->active_page = APP_PAGE_ARRANGE;
    (void)app_pages_arrange_set_page(&ctrl->arrange, APP_ARRANGE_PAGE_SONG);
    test_press_ok(ctrl, APP_BTN_SHIFT, true, ctrl_side);
    test_press_ok(ctrl, APP_BTN_CLEAR, true, ctrl_side);
    s61_assert(ctrl->tools_menu_requested == APP_TOOLS_MENU_SONG);
    test_press_ok(ctrl, APP_BTN_SHIFT, false, ctrl_side);
}

/* Song Tools (Shift+Clear on the Song page): docs/controls.md, "Song", "Song tools": "play from
 * the step, copy it, or remove it. They also name, export, or clear the song, and turn it into
 * one long sequence." Two steps are added first (sequence 2/repeats 5 at step 0, sequence 7/
 * repeats 1 at step 1) so "Copy the step"/"Remove the step" have real data to act on; step 0
 * stays framed (app_pages_arrange_add_song_step does not move the selection). */
static void test_song_tools_menu_items_and_rpc_dispatch(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);
    s61_assert(app_pages_arrange_add_song_step(&ctrl.arrange, 2u, 5u) == APP_ARRANGE_OK);
    s61_assert(app_pages_arrange_add_song_step(&ctrl.arrange, 7u, 1u) == APP_ARRANGE_OK);
    transport_message_t rx;

    test_song_tools_reopen(&ctrl, &ctrl_side);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Song tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Song tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Play from the step") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Copy the step") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "Remove the step") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 3u], "Name the song") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 4u], "Export") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 5u], "Clear") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 6u], "Turn into one long sequence") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);

    /* "Play from the step" (item 0): synthesizes a tap (press then release) of the real Play
     * button, the same way app_controller_on_button's page-switch taps already do. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PLAY && rx.payload_bytes[1] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PLAY && rx.payload_bytes[1] == 0u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Copy the step" (item 1): the framed step (0, sequence 2, repeats 5) stages first (op 15,
     * arg_a = sequence, arg_b = repeats), then commits the insert one step after it (op 16,
     * arg_a = 1) -- mpc.song.InsertStep takes three arguments, one more than the 3-byte wire
     * payload has room for. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 1, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 15u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 2u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 5u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 16u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 1u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Remove the step" (item 2): op 17, arg_a is the framed step index -- a single real
     * mpc.song.DeleteStep(stepIndex) call. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 17u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 0u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Name the song" (item 3): op 18, straight away. No real dispatch exists for it yet (see
     * lua/mpc_adapter.lua's RPC_OP_SONG_NAME comment): no on-controller text entry exists
     * anywhere yet in this codebase, and mpc-sdk has no Song-specific naming popup either. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 18u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Export" (item 4): reuses Project Tools' own op 14 (Audio Mixdown Export) straight away --
     * mpc-sdk's popup-names list has no separate Song-specific export popup. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 4, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 14u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Clear" (item 5) asks first, and starts on Keep it, the same 2-choice shape Sequence/
     * Arrange Tools' own Clear items use. "Keep it" (turn to 0, push) just closes back to the
     * list, sending nothing, the menu staying open. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 5, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.song_tools_confirming);
    s61_assert(ctrl.song_tools_confirm_choice == 0u);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Keep it") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Clear") == 0);

    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(!ctrl.song_tools_confirming);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_SONG);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Push again on the still-framed "Clear" line to re-open the confirm, then pick "Clear"
     * (turn to 1, push): sends op 19 (mpc.song.Clear()) and closes the whole menu. */
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.song_tools_confirming);
    s61_assert(app_controller_on_encoder(&ctrl, 1, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 19u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* "Turn into one long sequence" (item 6): reuses RPC_OP_SEQUENCE_ACTION's own op 12 with
     * arg_a 7 (APP_SEQUENCE_ACTION_CONVERT_SONG), arg_b 0 (not from Arrange) -- the real
     * "Convert To Sequence" popup-button job, the same shape every other job-driven item uses. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 6, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_encoder(&ctrl, 0, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_OP_OFFSET] == 12u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_A_OFFSET] == 7u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_EFFECTS_RPC_ARG_B_OFFSET] == 0u);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);

    /* Re-open, then plain Clear (no Shift) closes the whole menu without sending anything, the
     * same convention every other tools menu closes by. */
    test_song_tools_reopen(&ctrl, &ctrl_side);
    test_press_ok(&ctrl, APP_BTN_CLEAR, true, &ctrl_side);
    s61_assert(ctrl.tools_menu_requested == APP_TOOLS_MENU_NONE);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
}

int main(void)
{
    test_handshake_and_ping_pong();
    test_state_ingestion_transport_track();
    test_dynamic_time_signature();
    test_state_ingestion_mixer_qlink();
    test_buttons_pages_and_leds();
    test_knobs_coarse_and_fine();
    test_track_page_eight_knobs();
    test_clips_and_sound_settings_knobs();
    test_keygroup_list_select_signal();
    test_arrange_song_notes_steps_knobs();
    test_encoder_and_setup_mutation();
    test_render_slots();
    test_options_sync_and_sound_feed();
    test_arrange_feed_and_navigation();
    test_state_track_meta_clip_and_key_lights();
    test_strip_select_track_and_global_buttons();
    test_project_selector_and_browser_instance_nav();
    test_meters_clamping_and_rendering();
    test_meters_and_popup_overlay();
    test_mpc_mode_following();
    test_state_engine_mode_dispatch();
    test_hardware_chords_mute_solo_transport();
    test_idle_timeout_and_wake();
    test_blink_and_encoder_halo_leds();
    test_encoder_ring_direction_mask_per_page();
    test_encoder_mpc_mode_forwarding();
    test_encoder_touch_job_hints();
    test_hardware_led_indices_and_colors();
    test_key_mode_toggle_and_key_lights();
    test_mute_solo_tap_vs_chord_and_leds();
    test_status_banner_and_shift_legend_delay();
    test_scene_and_pattern_dispatch();
    test_plugin_button_settings_and_qlink_picker();
    test_page_lr_knob_cycle_and_bank_shift();
    test_track_effects_knob_row_bypass();
    test_page_buttons_shift_variants();
    test_shift_clear_tools_menu_and_shift_midi_sample_edit();
    test_shift_stop_quantize_and_preset();
    test_hold_undo_quantize_tempo_encoder_forwarding();
    test_idle_timeout_option_live_effect();
    test_knob_speed_option_live_effect();
    test_strip_mode_option_live_effect();
    test_rec_overdub_option_live_effect();
    test_first_page_option_applied_at_handshake();
    test_button_and_key_brightness_option_live_effect();
    test_shift_f1f8_monitor_solo_option_on_mixer_page();
    test_legend_renders_36_slots();
    test_mixer_screen_slots();
    test_mixer_returns_outputs_submix_bank_labels();
    test_clips_first_row_target_and_row_launch();
    test_clips_row_launch_covers_full_project_track_count();
    test_clip_tools_menu_scroll_and_delete_confirm();
    test_sequence_tools_menu_items_and_rpc_dispatch();
    test_arrange_tools_menu_items_and_rpc_dispatch();
    test_project_tools_menu_items_and_dispatch();
    test_song_tools_menu_items_and_rpc_dispatch();

    (void)printf("test_app_controller: all 55 test suites passed\n");
    return 0;
}
