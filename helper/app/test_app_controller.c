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
    s61_assert(memcmp(mirrored.values, ctrl.options.values, APP_OPTION_COUNT_MAX) == 0);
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

    /* Mixer state: first track 8, 2 tracks. */
    transport_message_t mx_msg;
    (void)memset(&mx_msg, 0, sizeof(mx_msg));
    mx_msg.message_type = MSG_STATE_MIXER;
    mx_msg.payload_bytes_len = 8u;
    mx_msg.payload_bytes[0] = 8u;
    mx_msg.payload_bytes[1] = 2u;
    mx_msg.payload_bytes[2] = APP_TRACK_FLAG_MUTE;
    mx_msg.payload_bytes[3] = 80u;
    mx_msg.payload_bytes[4] = 64u;
    mx_msg.payload_bytes[5] = 0u;
    mx_msg.payload_bytes[6] = 95u;
    mx_msg.payload_bytes[7] = 100u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &mx_msg, APP_CONTROLLER_OK);

    s61_assert(ctrl.first_track_index == 8u);
    s61_assert(ctrl.track_bank[0].volume_u8 == 80u);
    s61_assert(ctrl.track_bank[1].pan_u8 == 100u);

    /* Out-of-range volume in Mixer state is rejected. */
    mx_msg.payload_bytes[3] = 200u;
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

    /* Mixer + Shift + F2 emits Mute toggle. */
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_MIXER);
    test_press_ok(&ctrl, APP_BTN_F2, true, &ctrl_side);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 1u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_MUTE);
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
    s61_assert(app_controller_on_knob(&ctrl, 1u, 2, &ctrl_side) == APP_CONTROLLER_OK);

    transport_message_t rx;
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

static void test_encoder_and_setup_mutation(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t ctrl_side;
    transport_mem_pair_init(&pair, &mpc_side, &ctrl_side);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    /* Track page: encoder switches current track. */
    s61_assert(app_controller_on_encoder(&ctrl, 3, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.current_track_index == 3u);

    /* Mixer page: encoder switches mixer row. */
    test_press_ok(&ctrl, APP_BTN_PAGE_MIXER, true, &ctrl_side);
    s61_assert(app_controller_on_encoder(&ctrl, 2, false, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(ctrl.mixer_row == APP_MIXER_ROW_MONITOR);

    /* Setup page: select tab 3 ("Knobs"), pick row 0 (APP_OPTION_SPEED: default 1 -> 2). */
    test_press_ok(&ctrl, APP_BTN_PAGE_SETUP, true, &ctrl_side);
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
    s61_assert(strcmp(g_capture.slots[S_OPTION_VALUE + 0u], "1") == 0);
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

    /* Shift + Track switches to Sound page; F2 -> list, encoder scrolls. */
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_SHIFT, true, &ctrl_side) == APP_CONTROLLER_OK);
    s61_assert(app_controller_on_button(&ctrl, APP_BTN_PAGE_TRACK, true, &ctrl_side) == APP_CONTROLLER_OK);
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

    /* STATE_TRACK_META for track 0 (current + in bank). */
    transport_message_t meta = {MSG_STATE_TRACK_META, 0u, {0u}};
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_TRACK_INDEX_OFFSET] = 0u;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_COLOR_R_OFFSET] = 0xAAu;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_COLOR_G_OFFSET] = 0x55u;
    meta.payload_bytes[LAYOUT_STATE_TRACK_META_COLOR_B_OFFSET] = 0x0Fu;
    meta.payload_bytes[4] = 6u;
    (void)memcpy(&meta.payload_bytes[5], "Plugin", 6u);
    meta.payload_bytes[11] = 4u;
    (void)memcpy(&meta.payload_bytes[12], "Lead", 4u);
    meta.payload_bytes_len = 16u;
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &meta, APP_CONTROLLER_OK);

    test_capture_reset(&g_capture);
    app_controller_render_slots(&ctrl, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_COLOR], "aa550f") == 0);
    s61_assert(strcmp(g_capture.slots[S_TYPE], "Plugin") == 0);
    s61_assert(strcmp(g_capture.slots[S_PRESET], "Lead") == 0);
    s61_assert(strcmp(g_capture.slots[S_TRACK_COLOR + 0u], "aa550f") == 0);

    meta.payload_bytes[0] = 200u;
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

    /* Global MPC button forwarding on press & release. */
    static const uint8_t btn_ids[10] = {
        APP_BTN_QUANTIZE, APP_BTN_AUTO, APP_BTN_TEMPO, APP_BTN_SCALE, APP_BTN_ARP,
        APP_BTN_FIXED_VEL, APP_BTN_BROWSER, APP_BTN_CLEAR, APP_BTN_INSTANCE, APP_BTN_MIDI
    };
    static const uint8_t mpc_ids[10] = {
        LAYOUT_MPC_BUTTON_QUANTIZE, LAYOUT_MPC_BUTTON_AUTO, LAYOUT_MPC_BUTTON_TEMPO,
        LAYOUT_MPC_BUTTON_SCALE, LAYOUT_MPC_BUTTON_ARP, LAYOUT_MPC_BUTTON_FIXED_VEL,
        LAYOUT_MPC_BUTTON_BROWSER, LAYOUT_MPC_BUTTON_ERASE, LAYOUT_MPC_BUTTON_INSTANCE,
        LAYOUT_MPC_BUTTON_MIDI
    };
    for (uint8_t i = 0u; i < 10u; i++) {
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
    transport_message_t loaded_mx = {MSG_STATE_MIXER, 5u, {0u, 1u, 0u, 100u, 64u}};
    test_send_and_handle(&ctrl, &mpc_side, &ctrl_side, &loaded_mx, APP_CONTROLLER_OK);
    s61_assert(ctrl.active_page == APP_PAGE_TRACK);

    /* APP_BTN_BROWSER opens APP_PAGE_SOUND list and forwards MPC button. */
    test_press_ok(&ctrl, APP_BTN_BROWSER, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_SOUND);
    s61_assert(ctrl.sound.active_page == APP_SOUND_PAGE_LIST);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_BROWSER);

    /* APP_BTN_INSTANCE opens APP_PAGE_ARRANGE Sequences -> Song and forwards button. */
    test_press_ok(&ctrl, APP_BTN_INSTANCE, true, &ctrl_side);
    s61_assert(ctrl.active_page == APP_PAGE_ARRANGE);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_SEQUENCES);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_INSTANCE);

    test_press_ok(&ctrl, APP_BTN_INSTANCE, true, &ctrl_side);
    s61_assert(ctrl.arrange.active_page == APP_ARRANGE_PAGE_SONG);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);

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
    transport_message_t m0 = {MSG_STATE_TRACK_META, 6u, {0u, 255u, 0u, 0u, 0u, 0u}};
    transport_message_t m1 = {MSG_STATE_TRACK_META, 6u, {1u, 0u, 0u, 255u, 0u, 0u}};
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

int main(void)
{
    test_handshake_and_ping_pong();
    test_state_ingestion_transport_track();
    test_state_ingestion_mixer_qlink();
    test_buttons_pages_and_leds();
    test_knobs_coarse_and_fine();
    test_encoder_and_setup_mutation();
    test_render_slots();
    test_options_sync_and_sound_feed();
    test_arrange_feed_and_navigation();
    test_state_track_meta_clip_and_key_lights();
    test_strip_select_track_and_global_buttons();
    test_project_selector_and_browser_instance_nav();
    test_meters_clamping_and_rendering();
    test_mpc_mode_following();
    test_hardware_chords_mute_solo_transport();
    test_idle_timeout_and_wake();
    test_blink_and_encoder_halo_leds();
    test_hardware_led_indices_and_colors();
    test_key_mode_toggle_and_key_lights();
    test_mute_solo_tap_vs_chord_and_leds();
    test_status_banner_and_shift_legend_delay();

    (void)printf("test_app_controller: all 21 test suites passed\n");
    return 0;
}
