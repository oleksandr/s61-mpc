#ifndef S61_APP_CONTROLLER_H
#define S61_APP_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_lights.h"
#include "app/app_options.h"
#include "transport.h"

enum {
    APP_BANK_TRACK_COUNT = 8u,
    APP_QLINK_PAGE_COUNT = 2u,
    APP_QLINK_COUNT_MAX = APP_BANK_TRACK_COUNT * APP_QLINK_PAGE_COUNT,
    APP_CLIP_ROW_COUNT = 6u,
    APP_SEND_COUNT_MAX = 4u,
    APP_TRACK_INDEX_MAX = 127u,
    APP_TRACK_NAME_BYTES_MAX = 32u,
    APP_QLINK_NAME_BYTES_MAX = 32u,
    APP_PARAM_VALUE_MAX = 127u,
    APP_MONITOR_MODE_MAX = 3u,
    APP_KNOB_STEP_COARSE = 4u,
    APP_KNOB_STEP_FINE = 1u,
    APP_TICKS_PER_BEAT = 960u,
    APP_BEATS_PER_BAR = 4u,
    APP_SLOT_TEXT_BYTES_MAX = 48u,

    /* Transport state flag bits (MSG_STATE_TRANSPORT byte 0). */
    APP_TRANSPORT_FLAG_PLAYING = 0x01u,
    APP_TRANSPORT_FLAG_RECORDING = 0x02u,
    APP_TRANSPORT_FLAG_OVERDUB = 0x04u,
    APP_TRANSPORT_FLAG_LOOP = 0x08u,
    APP_TRANSPORT_FLAG_METRONOME = 0x10u,

    /* Track state flag bits (MSG_STATE_TRACK / MSG_STATE_MIXER). */
    APP_TRACK_FLAG_MUTE = 0x01u,
    APP_TRACK_FLAG_SOLO = 0x02u,
    APP_TRACK_FLAG_ARMED = 0x04u,

    /* MPC command button IDs (MSG_CMD_PRESS_BUTTON byte 0). */
    APP_MPC_BTN_PLAY = 0x01u,
    APP_MPC_BTN_STOP = 0x02u,
    APP_MPC_BTN_RECORD = 0x03u,
    APP_MPC_BTN_OVERDUB = 0x04u,
    APP_MPC_BTN_UNDO = 0x05u,
    APP_MPC_BTN_REDO = 0x06u,
    APP_MPC_BTN_LOOP = 0x07u,
    APP_MPC_BTN_METRONOME = 0x08u,

    /* Track parameter IDs (MSG_CMD_TRACK_PARAM byte 1). */
    APP_TRACK_PARAM_VOLUME = 0x01u,
    APP_TRACK_PARAM_PAN = 0x02u,
    APP_TRACK_PARAM_MUTE = 0x03u,
    APP_TRACK_PARAM_SOLO = 0x04u,
    APP_TRACK_PARAM_MONITOR = 0x05u,
    APP_TRACK_PARAM_SEND_1 = 0x06u,
    APP_TRACK_PARAM_SEND_2 = 0x07u,
    APP_TRACK_PARAM_SEND_3 = 0x08u,
    APP_TRACK_PARAM_SEND_4 = 0x09u
};

typedef enum {
    APP_CONTROLLER_OK = 0,
    APP_CONTROLLER_ERR_MALFORMED = 1,
    APP_CONTROLLER_ERR_RANGE = 2,
    APP_CONTROLLER_ERR_UNSUPPORTED = 3,
    APP_CONTROLLER_ERR_TRANSPORT = 4
} app_controller_status_t;

typedef enum {
    APP_PAGE_TRACK = 0u,
    APP_PAGE_MIXER = 1u,
    APP_PAGE_QLINKS = 2u,
    APP_PAGE_CLIPS = 3u,
    APP_PAGE_SETUP = 4u,
    APP_PAGE_COUNT = 5u
} app_page_t;

typedef enum {
    APP_MIXER_ROW_VOLUME = 0u,
    APP_MIXER_ROW_PAN = 1u,
    APP_MIXER_ROW_MONITOR = 2u,
    APP_MIXER_ROW_SEND_1 = 3u,
    APP_MIXER_ROW_SEND_2 = 4u,
    APP_MIXER_ROW_SEND_3 = 5u,
    APP_MIXER_ROW_SEND_4 = 6u,
    APP_MIXER_ROW_COUNT = 7u
} app_mixer_row_t;

/* S61 physical button IDs passed to app_controller_on_button(). */
typedef enum {
    APP_BTN_SHIFT = 0u,
    APP_BTN_PLAY = 1u,
    APP_BTN_STOP = 2u,
    APP_BTN_RECORD = 3u,
    APP_BTN_LOOP = 4u,
    APP_BTN_METRO = 5u,
    APP_BTN_UNDO = 6u,
    APP_BTN_PAGE_TRACK = 7u,
    APP_BTN_PAGE_MIXER = 8u,
    APP_BTN_PAGE_QLINKS = 9u,
    APP_BTN_PAGE_CLIPS = 10u,
    APP_BTN_PAGE_SETUP = 11u,
    APP_BTN_QLINK_PAGE = 12u,
    APP_BTN_ENCODER_MODE = 13u,
    APP_BTN_BANK_PREV = 14u,
    APP_BTN_BANK_NEXT = 15u,
    APP_BTN_F1 = 16u,
    APP_BTN_F2 = 17u,
    APP_BTN_F3 = 18u,
    APP_BTN_F4 = 19u,
    APP_BTN_F5 = 20u,
    APP_BTN_F6 = 21u,
    APP_BTN_F7 = 22u,
    APP_BTN_F8 = 23u,
    APP_BTN_COUNT = 24u
} app_button_id_t;

/* Button LED indices in app_lights_t (indices 0..43). */
enum {
    APP_LED_SHIFT = 0u,
    APP_LED_PLAY = 1u,
    APP_LED_STOP = 2u,
    APP_LED_RECORD = 3u,
    APP_LED_LOOP = 4u,
    APP_LED_METRO = 5u,
    APP_LED_PAGE_TRACK = 20u,
    APP_LED_PAGE_MIXER = 21u,
    APP_LED_PAGE_QLINKS = 22u,
    APP_LED_PAGE_CLIPS = 23u,
    APP_LED_PAGE_SETUP = 24u,
    APP_LED_F1_BASE = 28u
};

typedef struct {
    bool is_used;
    uint8_t flags;
    uint8_t volume_u8;
    uint8_t pan_u8;
    uint8_t monitor_u8;
    uint8_t send_u8[APP_SEND_COUNT_MAX];
    char name[APP_TRACK_NAME_BYTES_MAX + 1u];
} app_track_slot_t;

typedef struct {
    bool is_used;
    uint8_t value_u8;
    char name[APP_QLINK_NAME_BYTES_MAX + 1u];
} app_qlink_slot_t;

typedef struct {
    app_page_t active_page;
    app_mixer_row_t mixer_row;

    uint8_t first_track_index;
    uint8_t current_track_index;
    uint8_t qlink_page_index;
    uint8_t clip_row_index;

    bool shift_held;
    bool encoder_mpc_mode;
    bool handshake_done;
    uint8_t peer_api_version;

    bool transport_playing;
    bool transport_recording;
    bool transport_overdub;
    bool transport_loop;
    bool transport_metronome;
    uint16_t tempo_bpm_x10;
    uint32_t bar_number;
    uint8_t beat_number;
    uint16_t tick_number;

    app_track_slot_t track_bank[APP_BANK_TRACK_COUNT];
    app_qlink_slot_t qlinks[APP_QLINK_COUNT_MAX];

    app_options_t options;
    app_setup_nav_t setup_nav;
    app_lights_t lights;
} app_controller_t;

typedef void (*app_slot_sink_fn)(void *ctx, uint16_t slot, const char *text);

void app_controller_init(
    app_controller_t *controller,
    uint8_t key_count,
    uint8_t base_midi_note);

app_controller_status_t app_controller_handle_message(
    app_controller_t *controller,
    const transport_message_t *message,
    transport_t *transport);

app_controller_status_t app_controller_on_button(
    app_controller_t *controller,
    uint8_t button_id,
    bool pressed,
    transport_t *transport);

app_controller_status_t app_controller_on_knob(
    app_controller_t *controller,
    uint8_t knob_index,
    int8_t delta,
    transport_t *transport);

app_controller_status_t app_controller_on_encoder(
    app_controller_t *controller,
    int8_t delta,
    bool pushed,
    transport_t *transport);

void app_controller_render_slots(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);

#endif /* S61_APP_CONTROLLER_H */
