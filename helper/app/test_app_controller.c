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

int main(void)
{
    test_handshake_and_ping_pong();
    test_state_ingestion_transport_track();
    test_state_ingestion_mixer_qlink();
    test_buttons_pages_and_leds();
    test_knobs_coarse_and_fine();
    test_encoder_and_setup_mutation();
    test_render_slots();

    (void)printf("test_app_controller: all 7 test suites passed\n");
    return 0;
}
