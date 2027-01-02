#ifndef S61_APP_DAEMON_H
#define S61_APP_DAEMON_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_controller.h"
#include "app/app_lights.h"
#include "transport.h"

enum {
    APP_DAEMON_RECV_BUDGET_MAX = 32u,

    APP_DAEMON_HID_REPORT_CONTROLS_ID = 0x01u,
    APP_DAEMON_HID_REPORT_STRIP_ID = 0x02u,
    APP_DAEMON_HID_FLAG_BYTES = 8u,
    APP_DAEMON_HID_FLAG_BITS = 64u,
    APP_DAEMON_HID_KNOB_OFFSET = 10u,
    APP_DAEMON_HID_ENCODER_OFFSET = 30u,
    APP_DAEMON_HID_FIRST_KEY_OFFSET = 31u,
    APP_DAEMON_HID_CONTROLS_BYTES_MIN = 31u,
    APP_DAEMON_HID_STRIP_OFFSET = 7u,
    APP_DAEMON_HID_STRIP_BYTES_MIN = 9u,

    APP_DAEMON_KNOB_RANGE = 1000u,
    APP_DAEMON_KNOB_COUNTS_PER_CLICK = 8u,
    APP_DAEMON_ENCODER_MASK = 0x0Fu,

    APP_DAEMON_STRIP_RANGE = 1024u,
    APP_DAEMON_STRIP_TREMBLE_PLAY = 6u,
    APP_DAEMON_STRIP_VALUE_MAX = 127u,

    APP_DAEMON_FIXED_VEL_HALF = 64u,
    APP_DAEMON_FIXED_VEL_FULL = 127u,

    /* S61 MK2 HID report 0x01 flag bit numbers. */
    APP_DAEMON_FLAG_BIT_F5 = 0u,
    APP_DAEMON_FLAG_BIT_F6 = 1u,
    APP_DAEMON_FLAG_BIT_F7 = 2u,
    APP_DAEMON_FLAG_BIT_F8 = 3u,
    APP_DAEMON_FLAG_BIT_F1 = 4u,
    APP_DAEMON_FLAG_BIT_F2 = 5u,
    APP_DAEMON_FLAG_BIT_F3 = 6u,
    APP_DAEMON_FLAG_BIT_F4 = 7u,
    APP_DAEMON_FLAG_BIT_AUTO = 8u,
    APP_DAEMON_FLAG_BIT_QUANTIZE = 9u,
    APP_DAEMON_FLAG_BIT_ARP = 10u,
    APP_DAEMON_FLAG_BIT_SCALE = 11u,
    APP_DAEMON_FLAG_BIT_PLAY = 12u,
    APP_DAEMON_FLAG_BIT_LOOP = 13u,
    APP_DAEMON_FLAG_BIT_UNDO = 14u,
    APP_DAEMON_FLAG_BIT_SHIFT = 15u,
    APP_DAEMON_FLAG_BIT_STOP = 16u,
    APP_DAEMON_FLAG_BIT_RECORD = 17u,
    APP_DAEMON_FLAG_BIT_TEMPO = 18u,
    APP_DAEMON_FLAG_BIT_METRO = 19u,
    APP_DAEMON_FLAG_BIT_PRESET_UP = 20u,
    APP_DAEMON_FLAG_BIT_BANK_NEXT = 21u,
    APP_DAEMON_FLAG_BIT_PRESET_DOWN = 22u,
    APP_DAEMON_FLAG_BIT_BANK_PREV = 23u,
    APP_DAEMON_FLAG_BIT_MUTE = 24u,
    APP_DAEMON_FLAG_BIT_SOLO = 25u,
    /* Scene and Pattern are real hardware buttons (baseline fork's modeButtons[26]/[27]):
     * they open Arrange/Notes, or Clips/Step Sequencer with Shift. Neither is a "page" bit;
     * app_controller.c reads them as APP_BTN_SCENE/APP_BTN_PATTERN. */
    APP_DAEMON_FLAG_BIT_SCENE = 26u,
    APP_DAEMON_FLAG_BIT_PATTERN = 27u,
    APP_DAEMON_FLAG_BIT_PAGE_TRACK = 28u,
    APP_DAEMON_FLAG_BIT_CLEAR = 29u,
    APP_DAEMON_FLAG_BIT_KEY_MODE = 30u,
    APP_DAEMON_FLAG_BIT_PAGE_MIXER = 32u,
    /* Plug-in is a real hardware button (baseline fork's mpcButtons[33], "programEdit"): it
     * opens Plugin and sound settings, or the Q-Links window with Shift. */
    APP_DAEMON_FLAG_BIT_PLUGIN = 33u,
    APP_DAEMON_FLAG_BIT_BROWSER = 34u,
    APP_DAEMON_FLAG_BIT_PAGE_SETUP = 35u,
    APP_DAEMON_FLAG_BIT_INSTANCE = 36u,
    /* No APP_DAEMON_FLAG_BIT_ENCODER_MODE: docs/controls.md's "4-D encoder" and "Buttons"
     * sections, and the baseline fork, name no separate hardware button for the encoder's
     * S61/MPC mode switch. The only documented manual switch is pushing the encoder on the
     * Track page (app_controller_encoder_local), which does not go through this flag-bit
     * table. A prior constant aliased this name to bit 36, colliding with Instance; removed
     * rather than guessed at a replacement bit that does not exist. */
    APP_DAEMON_FLAG_BIT_MIDI = 37u,
    APP_DAEMON_FLAG_BIT_ENCODER_TOUCH = 42u,
    APP_DAEMON_FLAG_BIT_ENCODER_PUSH = 43u,
    APP_DAEMON_FLAG_BIT_CURSOR_LEFT = 44u,
    APP_DAEMON_FLAG_BIT_CURSOR_UP = 45u,
    APP_DAEMON_FLAG_BIT_CURSOR_DOWN = 46u,
    APP_DAEMON_FLAG_BIT_CURSOR_RIGHT = 47u,
    APP_DAEMON_FLAG_BIT_KNOB_TOUCH_FIRST = 48u,
    APP_DAEMON_FLAG_BIT_KNOB_TOUCH_LAST = 55u,
    APP_DAEMON_FLAG_BIT_FIXED_VEL = 58u
};

typedef enum {
    APP_DAEMON_OK = 0,
    APP_DAEMON_ERR_MALFORMED = 1,
    APP_DAEMON_ERR_TRANSPORT = 2,
    APP_DAEMON_ERR_IO = 3
} app_daemon_status_t;

typedef bool (*app_daemon_hid_send_fn)(
    void *ctx,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len);

typedef struct {
    transport_t *transport;
    app_slot_sink_fn slot_sink;
    void *slot_sink_ctx;
    app_daemon_hid_send_fn hid_send;
    void *hid_send_ctx;
    uint8_t key_count;
    uint8_t base_midi_note;
} app_daemon_config_t;

typedef struct {
    app_controller_t controller;

    transport_t *transport;
    app_slot_sink_fn slot_sink;
    void *slot_sink_ctx;
    app_daemon_hid_send_fn hid_send;
    void *hid_send_ctx;

    uint8_t prev_flag_bytes[APP_DAEMON_HID_FLAG_BYTES];
    uint16_t prev_knob_positions[APP_BANK_TRACK_COUNT];
    uint8_t prev_encoder_raw;
    bool hid_state_initialized;

    uint16_t strip_last_sent_pos;
    uint16_t strip_pending_pos;
    uint8_t strip_last_value;
    uint8_t fixed_velocity;

    bool slots_dirty;
    bool lights_force_flush;

    uint8_t tx_button_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t tx_key_report[APP_LIGHTS_KEY_REPORT_BYTES];

    uint32_t rx_messages_handled;
    uint32_t rx_messages_malformed;
    uint32_t hid_reports_handled;
    uint32_t hid_reports_ignored;
    uint32_t hid_led_flushes;
    uint32_t slot_renders;
} app_daemon_t;

void app_daemon_init(
    app_daemon_t *daemon,
    const app_daemon_config_t *config);

app_daemon_status_t app_daemon_on_hid_report(
    app_daemon_t *daemon,
    const uint8_t *report_bytes,
    uint16_t report_bytes_len);

app_daemon_status_t app_daemon_step(app_daemon_t *daemon);

app_daemon_status_t app_daemon_on_usb_reconnect(app_daemon_t *daemon);

#endif /* S61_APP_DAEMON_H */
