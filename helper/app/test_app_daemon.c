#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_daemon.h"
#include "s61_assert.h"
#include "screens.h"
#include "transport.h"

typedef struct {
    char slots[SLOT_COUNT][APP_SLOT_TEXT_BYTES_MAX];
    bool seen[SLOT_COUNT];
    uint32_t total_writes;
} test_slot_sink_state_t;

typedef struct {
    uint32_t button_report_count;
    uint32_t key_report_count;
    uint8_t last_button_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t last_key_report[APP_LIGHTS_KEY_REPORT_BYTES];
    bool fail_next_send;
} test_hid_sink_state_t;

static test_slot_sink_state_t g_slots;
static test_hid_sink_state_t g_hid;

static void test_slot_sink(void *ctx, uint16_t slot, const char *text)
{
    s61_assert(ctx != NULL);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL);

    test_slot_sink_state_t *state = (test_slot_sink_state_t *)ctx;
    size_t len = strlen(text);
    if (len >= APP_SLOT_TEXT_BYTES_MAX) {
        len = APP_SLOT_TEXT_BYTES_MAX - 1u;
    }
    (void)memcpy(state->slots[slot], text, len);
    state->slots[slot][len] = '\0';
    state->seen[slot] = true;
    state->total_writes++;
}

static bool test_hid_send(
    void *ctx,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len)
{
    s61_assert(ctx != NULL);
    s61_assert(report_bytes != NULL);

    test_hid_sink_state_t *state = (test_hid_sink_state_t *)ctx;
    if (state->fail_next_send) {
        state->fail_next_send = false;
        return false;
    }

    if (report_bytes_len == APP_LIGHTS_BUTTON_REPORT_BYTES &&
        report_bytes[0] == APP_LIGHTS_BUTTON_REPORT_ID) {
        (void)memcpy(state->last_button_report, report_bytes, report_bytes_len);
        state->button_report_count++;
        return true;
    }

    if (report_bytes_len == APP_LIGHTS_KEY_REPORT_BYTES &&
        report_bytes[0] == APP_LIGHTS_KEY_REPORT_ID) {
        (void)memcpy(state->last_key_report, report_bytes, report_bytes_len);
        state->key_report_count++;
        return true;
    }

    s61_assert(false);
    return false;
}

static void test_put_u16_le(uint8_t *target, uint16_t value)
{
    s61_assert(target != NULL);
    target[0] = (uint8_t)(value & 0xFFu);
    target[1] = (uint8_t)((value >> 8u) & 0xFFu);
}

static void test_set_flag_bit(uint8_t report[32], uint8_t flag_bit)
{
    s61_assert(report != NULL);
    s61_assert(flag_bit < APP_DAEMON_HID_FLAG_BITS);
    report[1u + (flag_bit / 8u)] |= (uint8_t)(1u << (flag_bit % 8u));
}

static void test_make_controls_report(
    uint8_t report[32],
    const uint16_t knobs[APP_BANK_TRACK_COUNT],
    uint8_t encoder_raw,
    uint8_t first_key)
{
    s61_assert(report != NULL);
    (void)memset(report, 0, 32u);
    report[0] = APP_DAEMON_HID_REPORT_CONTROLS_ID;
    if (knobs != NULL) {
        for (uint8_t idx = 0u; idx < APP_BANK_TRACK_COUNT; idx++) {
            test_put_u16_le(&report[APP_DAEMON_HID_KNOB_OFFSET + (idx * 2u)], knobs[idx]);
        }
    }
    report[APP_DAEMON_HID_ENCODER_OFFSET] = (uint8_t)(encoder_raw & APP_DAEMON_ENCODER_MASK);
    report[APP_DAEMON_HID_FIRST_KEY_OFFSET] = first_key;
}

static void test_make_strip_report(uint8_t report[10], uint16_t position)
{
    s61_assert(report != NULL);
    (void)memset(report, 0, 10u);
    report[0] = APP_DAEMON_HID_REPORT_STRIP_ID;
    test_put_u16_le(&report[APP_DAEMON_HID_STRIP_OFFSET], position);
}

static void test_daemon_setup(
    transport_mem_pair_t *pair,
    transport_t *mpc_side,
    transport_t *daemon_side,
    app_daemon_t *daemon)
{
    s61_assert(pair != NULL);
    s61_assert(mpc_side != NULL);
    s61_assert(daemon_side != NULL);
    s61_assert(daemon != NULL);

    (void)memset(&g_slots, 0, sizeof(g_slots));
    (void)memset(&g_hid, 0, sizeof(g_hid));
    transport_mem_pair_init(pair, mpc_side, daemon_side);

    app_daemon_config_t cfg = {
        .transport = daemon_side,
        .slot_sink = test_slot_sink,
        .slot_sink_ctx = &g_slots,
        .hid_send = test_hid_send,
        .hid_send_ctx = &g_hid,
        .key_count = APP_KEY_COUNT_S61,
        .base_midi_note = 36u
    };
    app_daemon_init(daemon, &cfg);
}

static void test_hid_buttons_and_malformed(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t bad_short[4] = {APP_DAEMON_HID_REPORT_CONTROLS_ID, 0u, 0u, 0u};
    s61_assert(app_daemon_on_hid_report(&daemon, bad_short, 0u) == APP_DAEMON_ERR_MALFORMED);
    s61_assert(app_daemon_on_hid_report(&daemon, bad_short, 4u) == APP_DAEMON_ERR_MALFORMED);
    s61_assert(daemon.hid_reports_ignored == 2u);

    /* Press Play on first report. */
    uint8_t rep[32];
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_PLAY);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PLAY);
    s61_assert(rx.payload_bytes[1] == 1u);

    /* Hold Shift + Record -> emits Overdub. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_SHIFT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    /* Play release arrives first. */
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PLAY);
    s61_assert(rx.payload_bytes[1] == 0u);

    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_RECORD);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_OVERDUB);
    s61_assert(rx.payload_bytes[1] == 1u);
}

static void test_hid_knobs_wraparound_and_tremble(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* Baseline: knob 1 (Volume; knob 0 is Preset, docs/controls.md "Knobs") at 996. First
     * report must emit zero knob commands. */
    uint16_t knobs[APP_BANK_TRACK_COUNT] = {500u, 996u, 0u, 0u, 0u, 0u, 0u, 0u};
    uint8_t rep[32];
    test_make_controls_report(rep, knobs, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    transport_message_t rx;
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Tremble within deadband (+/- 3 counts) -> must emit nothing. */
    knobs[1] = 999u;
    test_make_controls_report(rep, knobs, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    knobs[1] = 993u;
    test_make_controls_report(rep, knobs, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    /* Forward 10-bit wraparound: 996 -> 12 (+16 counts = +2 clicks, +8 volume). */
    knobs[1] = 12u;
    test_make_controls_report(rep, knobs, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[0] == 0u);
    s61_assert(rx.payload_bytes[1] == APP_TRACK_PARAM_VOLUME);
    s61_assert(rx.payload_bytes[2] == 108u);

    /* Backward 10-bit wraparound: 12 -> 996 (-16 counts = -2 clicks, back to 100). */
    knobs[1] = 996u;
    test_make_controls_report(rep, knobs, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[2] == 100u);
}

static void test_hid_encoder_wraparound_and_push(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* Switch to Setup page and set baseline encoder = 15. */
    uint8_t rep[32];
    test_make_controls_report(rep, NULL, 15u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_PAGE_SETUP);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.active_page == APP_PAGE_SETUP);
    s61_assert(daemon.controller.setup_nav.row_index_by_tab[0] == 0u);

    /* Wraparound +2 (15 -> 1) moves setup row forward by 2. */
    test_make_controls_report(rep, NULL, 1u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.row_index_by_tab[0] == 2u);

    /* Wraparound -2 (1 -> 15) moves setup row back to 0. */
    test_make_controls_report(rep, NULL, 15u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.row_index_by_tab[0] == 0u);

    /* Switch to Setup tab 1 (has configurable options) via F2, then push encoder. */
    test_make_controls_report(rep, NULL, 15u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_F2);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.tab_index == 1u);

    /* Encoder push enters option picker; release does not exit picker. */
    test_make_controls_report(rep, NULL, 15u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_ENCODER_PUSH);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.is_picking);

    test_make_controls_report(rep, NULL, 15u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.is_picking);
}

static void test_hid_touch_strip_and_leds(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* Flush initial dirty state. */
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    uint32_t initial_flushes = g_hid.button_report_count;

    /* Initial touch at center (512) applies immediately. */
    uint8_t strip[10];
    test_make_strip_report(strip, 512u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    s61_assert(daemon.strip_last_value > 0u);
    uint8_t center_val = daemon.strip_last_value;

    /* Small tremble (< STRIP_TREMBLE_PLAY) must be ignored. */
    test_make_strip_report(strip, 514u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    test_make_strip_report(strip, 515u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    s61_assert(daemon.strip_last_value == center_val);

    /* Deliberate move to max (1024), confirmed on next sample. */
    test_make_strip_report(strip, 1024u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    test_make_strip_report(strip, 1024u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    s61_assert(daemon.strip_last_value == APP_DAEMON_STRIP_VALUE_MAX);

    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(g_hid.button_report_count > initial_flushes);
    s61_assert(
        g_hid.last_button_report[1u + APP_LIGHTS_STRIP_FIRST_INDEX + APP_LIGHTS_STRIP_COUNT - 1u] ==
        APP_LIGHTS_COLOR_WHITE_BRIGHT);

    /* Finger lift (0) clears strip LEDs. */
    test_make_strip_report(strip, 0u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    s61_assert(daemon.strip_last_value == 0u);
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(
        g_hid.last_button_report[1u + APP_LIGHTS_STRIP_FIRST_INDEX] == APP_LIGHTS_COLOR_OFF);
}

static void test_incoming_state_and_usb_reconnect(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* Send HELLO + STATE_TRANSPORT (playing + recording) from MPC. */
    transport_message_t hello = {MSG_HELLO, 3u, {PROTOCOL_VERSION_V1, 1u, 0u}};
    s61_assert(transport_send(&mpc_side, &hello) == TRANSPORT_STATUS_OK);

    transport_message_t tr = {MSG_STATE_TRANSPORT, 7u, {0u}};
    tr.payload_bytes[0] = (uint8_t)(APP_TRANSPORT_FLAG_PLAYING | APP_TRANSPORT_FLAG_RECORDING);
    test_put_u16_le(&tr.payload_bytes[1], 1285u);
    tr.payload_bytes[3] = 2u;
    tr.payload_bytes[4] = 3u;
    s61_assert(transport_send(&mpc_side, &tr) == TRANSPORT_STATUS_OK);

    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(daemon.rx_messages_handled == 2u);
    s61_assert(daemon.controller.handshake_done);
    s61_assert(daemon.controller.transport_playing);
    s61_assert(daemon.controller.transport_recording);
    s61_assert(g_slots.total_writes > 0u);
    s61_assert(g_hid.button_report_count == 1u);
    s61_assert(g_hid.key_report_count == 1u);

    /* Second step with no changes must not re-render or re-flush. */
    uint32_t renders_before = daemon.slot_renders;
    uint32_t flushes_before = daemon.hid_led_flushes;
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(daemon.slot_renders == renders_before);
    s61_assert(daemon.hid_led_flushes == flushes_before);

    /* USB reconnect resets base_midi_note to 36 and forces full 0x80 + 0x81 LED resend. */
    uint8_t octave_rep[32];
    test_make_controls_report(octave_rep, NULL, 0u, 48u);
    s61_assert(app_daemon_on_hid_report(&daemon, octave_rep, sizeof(octave_rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.lights.base_midi_note == 48u);

    s61_assert(app_daemon_on_usb_reconnect(&daemon) == APP_DAEMON_OK);
    s61_assert(daemon.controller.lights.base_midi_note == 36u);
    s61_assert(daemon.slot_renders == renders_before + 1u);
    s61_assert(g_hid.button_report_count == 2u);
    s61_assert(g_hid.key_report_count == 2u);
    s61_assert(!daemon.hid_state_initialized);

    /* Simulate transient HID write failure during reconnect -> retry succeeds on step. */
    g_hid.fail_next_send = true;
    s61_assert(app_daemon_on_usb_reconnect(&daemon) == APP_DAEMON_ERR_IO);
    s61_assert(daemon.lights_force_flush);
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(!daemon.lights_force_flush);
    s61_assert(g_hid.button_report_count == 3u);
    s61_assert(g_hid.key_report_count == 3u);
}

static void test_bounded_drain_under_queue_flood(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* Flood full queue (64 messages) with PINGs. */
    for (uint32_t idx = 0u; idx < TRANSPORT_QUEUE_COUNT_MAX; idx++) {
        transport_message_t ping = {MSG_PING, 1u, {(uint8_t)idx}};
        s61_assert(transport_send(&mpc_side, &ping) == TRANSPORT_STATUS_OK);
    }

    /* Step 1 must drain exactly APP_DAEMON_RECV_BUDGET_MAX (32) messages. */
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(daemon.rx_messages_handled == APP_DAEMON_RECV_BUDGET_MAX);

    /* Drain the 32 PONG replies on MPC side. */
    for (uint32_t idx = 0u; idx < APP_DAEMON_RECV_BUDGET_MAX; idx++) {
        transport_message_t pong;
        s61_assert(transport_recv(&mpc_side, &pong) == TRANSPORT_STATUS_OK);
        s61_assert(pong.message_type == MSG_PONG);
        s61_assert(pong.payload_bytes[0] == (uint8_t)idx);
    }
    transport_message_t empty_check;
    s61_assert(transport_recv(&mpc_side, &empty_check) == TRANSPORT_STATUS_EMPTY);

    /* Step 2 drains remaining 32 messages. */
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(daemon.rx_messages_handled == TRANSPORT_QUEUE_COUNT_MAX);

    for (uint32_t idx = APP_DAEMON_RECV_BUDGET_MAX; idx < TRANSPORT_QUEUE_COUNT_MAX; idx++) {
        transport_message_t pong;
        s61_assert(transport_recv(&mpc_side, &pong) == TRANSPORT_STATUS_OK);
        s61_assert(pong.message_type == MSG_PONG);
        s61_assert(pong.payload_bytes[0] == (uint8_t)idx);
    }

    /* Step 3 finds queue empty. */
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_OK);
    s61_assert(daemon.rx_messages_handled == TRANSPORT_QUEUE_COUNT_MAX);
}

static void test_hid_global_buttons_and_strip_cmd(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* APP_DAEMON_FLAG_BIT_BROWSER is excluded from this generic forward-on-press loop:
     * app_controller now makes Browser stateful (docs/controls.md, "Buttons": "second
     * press -> MPC Browser"), so its first press opens a local list instead of forwarding.
     * See the dedicated Browser block below. */
    static const uint8_t flag_bits[8] = {
        APP_DAEMON_FLAG_BIT_ARP, APP_DAEMON_FLAG_BIT_QUANTIZE, APP_DAEMON_FLAG_BIT_AUTO,
        APP_DAEMON_FLAG_BIT_SCALE, APP_DAEMON_FLAG_BIT_TEMPO, APP_DAEMON_FLAG_BIT_CLEAR,
        APP_DAEMON_FLAG_BIT_MIDI, APP_DAEMON_FLAG_BIT_FIXED_VEL
    };
    static const uint8_t mpc_ids[8] = {
        LAYOUT_MPC_BUTTON_ARP, LAYOUT_MPC_BUTTON_QUANTIZE, LAYOUT_MPC_BUTTON_AUTO,
        LAYOUT_MPC_BUTTON_SCALE, LAYOUT_MPC_BUTTON_TEMPO, LAYOUT_MPC_BUTTON_ERASE,
        LAYOUT_MPC_BUTTON_MIDI, LAYOUT_MPC_BUTTON_FIXED_VEL
    };

    uint8_t rep[32];
    transport_message_t rx;
    for (uint8_t i = 0u; i < 8u; i++) {
        test_make_controls_report(rep, NULL, 0u, 36u);
        test_set_flag_bit(rep, flag_bits[i]);
        s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
        if (flag_bits[i] == APP_DAEMON_FLAG_BIT_FIXED_VEL) {
            /* Enabling Fixed Velocity sends CMD_SWALLOW_KEYS(on=1) before the button press. */
            s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
            s61_assert(rx.message_type == MSG_CMD_SWALLOW_KEYS);
            s61_assert(rx.payload_bytes[0] == 1u);
        }
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
        s61_assert(rx.payload_bytes[0] == mpc_ids[i]);
        s61_assert(rx.payload_bytes[1] == 1u);

        test_make_controls_report(rep, NULL, 0u, 36u);
        s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
        s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
        s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
        s61_assert(rx.payload_bytes[0] == mpc_ids[i]);
        s61_assert(rx.payload_bytes[1] == 0u);
    }

    /* APP_DAEMON_FLAG_BIT_BROWSER: first press opens the local list without forwarding;
     * a second press while already listing forwards to the MPC Browser. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_BROWSER);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_EMPTY);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_BROWSER);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_BROWSER);
    s61_assert(rx.payload_bytes[1] == 1u);
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[1] == 0u);

    /* Touch strip emits MSG_CMD_STRIP_ACTION (FADER, then OFF on release). */
    uint8_t strip[10];
    test_make_strip_report(strip, 512u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_STRIP_ACTION);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_FADER);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_PRESSED_OFFSET] == 1u);

    test_make_strip_report(strip, 0u);
    s61_assert(app_daemon_on_hid_report(&daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_STRIP_ACTION);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_MODE_OFFSET] == LAYOUT_STRIP_MODE_OFF);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_STRIP_ACTION_PRESSED_OFFSET] == 0u);
}

static void test_hid_mute_solo_and_fixed_vel(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t rep[32];
    transport_message_t rx;

    /* Hold Mute (bit 24) + F1 -> toggles mute on track 0. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_MUTE);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.mute_held);

    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_F1);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] == APP_TRACK_PARAM_MUTE);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] == 1u);

    /* Release Mute, hold Solo (bit 25) + F2 -> toggles solo on track 1. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_SOLO);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(!daemon.controller.mute_held);
    s61_assert(daemon.controller.solo_held);

    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_F2);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_TRACK_PARAM);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET] == 1u);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET] == APP_TRACK_PARAM_SOLO);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET] == 1u);

    /* Fixed Velocity toggle: press -> 127, Shift+press -> 64, Shift+press -> 0. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.fixed_velocity == APP_DAEMON_FIXED_VEL_FULL);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_SHIFT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.fixed_velocity == APP_DAEMON_FIXED_VEL_HALF);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_SHIFT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.fixed_velocity == 0u);
}

/* Task C: Fixed Velocity must keep the MPC's key-swallow state in lockstep, including across
 * a lost connection (docs/controls.md; helper/protocol.h MSG_CMD_SWALLOW_KEYS). */
static void test_hid_fixed_velocity_swallow_keys(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t rep[32];
    transport_message_t rx;

    /* Enable at full velocity -> CMD_SWALLOW_KEYS(on=1) precedes the button press. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.fixed_velocity == APP_DAEMON_FIXED_VEL_FULL);
    s61_assert(daemon.controller.fixed_vel_active);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SWALLOW_KEYS);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_SWALLOW_KEYS_ON_OFFSET] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);

    /* Release and re-press at the same level toggles off -> CMD_SWALLOW_KEYS(on=0). */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.fixed_velocity == 0u);
    s61_assert(!daemon.controller.fixed_vel_active);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SWALLOW_KEYS);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_SWALLOW_KEYS_ON_OFFSET] == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);

    /* A lost connection must not leave keys swallowed behind it. Release the button first:
     * the toggle fires on the press edge, and the last report above left it held. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    (void)transport_recv(&mpc_side, &rx);

    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.fixed_velocity == APP_DAEMON_FIXED_VEL_FULL);
    (void)transport_recv(&mpc_side, &rx);
    (void)transport_recv(&mpc_side, &rx);

    transport_close(&mpc_side);
    s61_assert(app_daemon_step(&daemon) == APP_DAEMON_ERR_TRANSPORT);
    s61_assert(daemon.fixed_velocity == 0u);
    s61_assert(!daemon.controller.fixed_vel_active);
}

/* Task A: tilt up/down/left/right per controller-owned page (docs/controls.md, "4-D encoder").
 * Covers bank shift (Track/Q-Links/Mixer), mixer knob row (Mixer/Clips), Clips track select
 * (with MSG_CMD_SELECT_TRACK), and Setup row-step/tab-switch. */
static void test_hid_tilt_dispatch_per_page(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t rep[32];
    transport_message_t rx;

    /* Tilt bits are edge-triggered: a bare report with no flag bits releases whichever
     * bit the previous report pressed, so the next press registers as a fresh edge. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    /* Track page: tilt down shifts the bank forward by 8; tilt up shifts it back. */
    daemon.controller.active_page = APP_PAGE_TRACK;
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.first_track_index == APP_BANK_TRACK_COUNT);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_UP);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.first_track_index == 0u);

    /* Q-Links page: same bank-shift behavior as Track. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    daemon.controller.active_page = APP_PAGE_QLINKS;
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.first_track_index == APP_BANK_TRACK_COUNT);
    daemon.controller.first_track_index = 0u;

    /* Mixer page: tilt up/down picks the knob row; tilt left/right shifts the bank. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    daemon.controller.active_page = APP_PAGE_MIXER;
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.mixer_row == 1u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_RIGHT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.first_track_index == APP_BANK_TRACK_COUNT);
    daemon.controller.first_track_index = 0u;

    /* Clips page: tilt up/down picks the knob row (shared with Mixer); tilt left/right
     * selects a track and tells the MPC via MSG_CMD_SELECT_TRACK. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    daemon.controller.active_page = APP_PAGE_CLIPS;
    daemon.controller.mixer_row = 0u;
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.mixer_row == 1u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_RIGHT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.current_track_index == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_SELECT_TRACK);
    s61_assert(rx.payload_bytes[0] == 1u);

    /* Setup page: tilt up/down steps the picked row; tilt left/right switches tabs. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    daemon.controller.active_page = APP_PAGE_SETUP;
    uint8_t row_before = daemon.controller.setup_nav.row_index_by_tab[0];
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.row_index_by_tab[0] >= row_before);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_RIGHT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.setup_nav.tab_index == 1u);
}

/* Task B: Shift held (docs/controls.md, "Hold Shift to work the MPC from any page") forwards
 * a cursor tilt to mpc.controlSurface via MSG_CMD_NAV_BUTTON instead of local navigation. */
static void test_hid_tilt_mpc_mode_forwarding(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t rep[32];
    transport_message_t rx;

    daemon.controller.active_page = APP_PAGE_TRACK;
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_SHIFT);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.first_track_index == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_NAV_BUTTON);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_NAV_BUTTON_NAV_BUTTON_ID_OFFSET] == APP_NAV_BTN_CURSOR_DOWN);
    s61_assert(rx.payload_bytes[LAYOUT_CMD_NAV_BUTTON_PRESSED_OFFSET] == 1u);
}

static void test_hid_cursor_projects_letters_and_matrix(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t rep[32];
    daemon.controller.active_page = APP_PAGE_SOUND;

    /* Projects: 16 entries -> Down scrolls +7, Up scrolls -7, Left goes back from Demos. */
    static const char names[16][APP_SOUND_TEXT_BYTES_MAX] = {
        "Proj 0", "Proj 1", "Proj 2", "Proj 3", "Proj 4", "Proj 5", "Proj 6", "Proj 7",
        "Proj 8", "Proj 9", "Proj 10", "Proj 11", "Proj 12", "Proj 13", "Proj 14", "Proj 15"
    };
    app_pages_sound_set_projects(&daemon.controller.sound, names, 16u);
    app_pages_sound_open_projects(&daemon.controller.sound);
    s61_assert(daemon.controller.sound.list.scroll_offset == 0u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.sound.list.scroll_offset > 0u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_UP);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.sound.list.scroll_offset == 0u);

    s61_assert(app_pages_sound_set_project_view(
        &daemon.controller.sound, APP_PROJECT_VIEW_DEMOS) == APP_SOUND_OK);
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_LEFT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.sound.project_view == APP_PROJECT_VIEW_MAIN);

    /* Letters: Down moves row, Right adds space, Left backspaces. */
    app_pages_sound_letters_open(&daemon.controller.sound, "Name", "AB");
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.sound.letters.row_index == 1u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_RIGHT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(strcmp(daemon.controller.sound.letters.text, "AB ") == 0);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_LEFT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(strcmp(daemon.controller.sound.letters.text, "AB") == 0);

    /* Matrix: Left exits field editing via app_pages_sound_matrix_back(). */
    s61_assert(app_pages_sound_set_page(
        &daemon.controller.sound, APP_SOUND_PAGE_MATRIX) == APP_SOUND_OK);
    daemon.controller.sound.matrix.in_fields = true;
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_CURSOR_LEFT);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(!daemon.controller.sound.matrix.in_fields);
}

static void test_hid_knob_touch_and_idle_wake(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    /* Force controller into idle after 2 ticks. */
    daemon.controller.idle_timeout_ticks = 2u;
    s61_assert(!app_controller_tick_idle(&daemon.controller));
    s61_assert(app_controller_tick_idle(&daemon.controller));
    s61_assert(daemon.controller.screen_idle);
    daemon.slots_dirty = false;

    /* Capacitive knob 1 touch (bit 55 -> index 0) wakes idle and sets focus. */
    uint8_t rep[32];
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_KNOB_TOUCH_LAST);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(!daemon.controller.screen_idle);
    s61_assert(daemon.controller.idle_ticks == 0u);
    s61_assert(daemon.controller.sound.focus_knob_index == 0u);
    s61_assert(daemon.slots_dirty);

    /* Release clears focus to APP_SOUND_FOCUS_NONE. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.sound.focus_knob_index == APP_SOUND_FOCUS_NONE);

    /* Capacitive knob 8 touch (bit 48 -> index 7). */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_KNOB_TOUCH_FIRST);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.sound.focus_knob_index == 7u);

    /* Return to idle and wake via encoder touch (bit 42). */
    s61_assert(!app_controller_tick_idle(&daemon.controller));
    s61_assert(app_controller_tick_idle(&daemon.controller));
    s61_assert(daemon.controller.screen_idle);
    daemon.slots_dirty = false;

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_ENCODER_TOUCH);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(!daemon.controller.screen_idle);
    s61_assert(daemon.slots_dirty);
}

static void test_hid_flag_bit_hardware_conformance(void)
{
    s61_assert(APP_DAEMON_FLAG_BIT_AUTO == 8u);
    s61_assert(APP_DAEMON_FLAG_BIT_QUANTIZE == 9u);
    s61_assert(APP_DAEMON_FLAG_BIT_ARP == 10u);
    s61_assert(APP_DAEMON_FLAG_BIT_PRESET_UP == 20u);
    s61_assert(APP_DAEMON_FLAG_BIT_PRESET_DOWN == 22u);
    s61_assert(APP_DAEMON_FLAG_BIT_MUTE == 24u);
    s61_assert(APP_DAEMON_FLAG_BIT_SOLO == 25u);
    s61_assert(APP_DAEMON_FLAG_BIT_KEY_MODE == 30u);
    s61_assert(APP_DAEMON_FLAG_BIT_INSTANCE == 36u);
    s61_assert(APP_DAEMON_FLAG_BIT_FIXED_VEL == 58u);

    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);

    uint8_t rep[32];
    transport_message_t rx;

    /* Bit 8 is AUTO (not ARP), bit 10 is ARP (not AUTO), bit 36 is INSTANCE. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, 8u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_AUTO);
    s61_assert(rx.payload_bytes[1] == 1u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, 10u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_AUTO);
    s61_assert(rx.payload_bytes[1] == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_ARP);
    s61_assert(rx.payload_bytes[1] == 1u);

    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_ARP);
    s61_assert(rx.payload_bytes[1] == 0u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == LAYOUT_MPC_BUTTON_INSTANCE);
    s61_assert(rx.payload_bytes[1] == 1u);

    /* KEY_MODE (30), PRESET_UP (20), PRESET_DOWN (22) dispatch cleanly. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, 30u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, 20u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, 22u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
}

/* Task A: Plug-in (bit 33), Pattern (bit 27), and Scene (bit 26) each have their own real HID
 * bit (helper/app/app_daemon.h), matching the baseline fork's modeButtons/mpcButtons table, and
 * each reaches app_controller.c's dispatch. */
static void test_hid_plugin_pattern_scene_bits(void)
{
    s61_assert(APP_DAEMON_FLAG_BIT_SCENE == 26u);
    s61_assert(APP_DAEMON_FLAG_BIT_PATTERN == 27u);
    s61_assert(APP_DAEMON_FLAG_BIT_PLUGIN == 33u);

    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);
    uint8_t rep[32];
    transport_message_t rx;

    /* Scene opens Arrange. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_SCENE);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.active_page == APP_PAGE_ARRANGE);
    s61_assert(daemon.controller.arrange.active_page == APP_ARRANGE_PAGE_ARRANGE);
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    /* Pattern opens Notes: a different screen than Scene, from a different bit. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_PATTERN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.active_page == APP_PAGE_ARRANGE);
    s61_assert(daemon.controller.arrange.active_page == APP_ARRANGE_PAGE_NOTES);
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);

    /* Plug-in opens the Sound Settings page and taps Program Edit on the MPC. */
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_PLUGIN);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(daemon.controller.active_page == APP_PAGE_SOUND);
    s61_assert(daemon.controller.sound.active_page == APP_SOUND_PAGE_SETTINGS);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PROGRAM_EDIT && rx.payload_bytes[1] == 1u);
    s61_assert(transport_recv(&mpc_side, &rx) == TRANSPORT_STATUS_OK);
    s61_assert(rx.payload_bytes[0] == APP_MPC_BTN_PROGRAM_EDIT && rx.payload_bytes[1] == 0u);
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
}

/* Task A: Instance (bit 36) must not also flip encoder_mpc_mode. A prior constant aliased
 * "encoder mode" to bit 36 too; it is removed, since no real hardware bit backs it. */
static void test_hid_instance_does_not_toggle_encoder_mode(void)
{
    transport_mem_pair_t pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    test_daemon_setup(&pair, &mpc_side, &daemon_side, &daemon);
    uint8_t rep[32];

    s61_assert(!daemon.controller.encoder_mpc_mode);
    test_make_controls_report(rep, NULL, 0u, 36u);
    test_set_flag_bit(rep, APP_DAEMON_FLAG_BIT_INSTANCE);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(!daemon.controller.encoder_mpc_mode);
    test_make_controls_report(rep, NULL, 0u, 36u);
    s61_assert(app_daemon_on_hid_report(&daemon, rep, sizeof(rep)) == APP_DAEMON_OK);
    s61_assert(!daemon.controller.encoder_mpc_mode);
}

int main(void)
{
    test_hid_buttons_and_malformed();
    test_hid_knobs_wraparound_and_tremble();
    test_hid_encoder_wraparound_and_push();
    test_hid_touch_strip_and_leds();
    test_incoming_state_and_usb_reconnect();
    test_bounded_drain_under_queue_flood();
    test_hid_global_buttons_and_strip_cmd();
    test_hid_mute_solo_and_fixed_vel();
    test_hid_fixed_velocity_swallow_keys();
    test_hid_tilt_dispatch_per_page();
    test_hid_tilt_mpc_mode_forwarding();
    test_hid_cursor_projects_letters_and_matrix();
    test_hid_knob_touch_and_idle_wake();
    test_hid_flag_bit_hardware_conformance();
    test_hid_plugin_pattern_scene_bits();
    test_hid_instance_does_not_toggle_encoder_mode();
    (void)printf("PASS  test_app_daemon (all 16 suites)\n");
    return 0;
}
