#ifndef S61_APP_CONTROLLER_H
#define S61_APP_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#include "app/app_lights.h"
#include "app/app_options.h"
#include "app/app_pages_arrange.h"
#include "app/app_pages_sound.h"
#include "app/app_slots.h"
#include "protocol_layouts.h"
#include "transport.h"

enum {
    APP_BANK_TRACK_COUNT = 8u,
    APP_QLINK_PAGE_COUNT = 2u,
    APP_QLINK_COUNT_MAX = APP_BANK_TRACK_COUNT * APP_QLINK_PAGE_COUNT,
    APP_CLIP_ROW_COUNT = 6u,
    APP_SEND_COUNT_MAX = 4u,
    APP_TRACK_INDEX_MAX = 127u,
    APP_TRACK_NAME_BYTES_MAX = 32u,
    APP_TRACK_META_TEXT_BYTES_MAX = LAYOUT_STATE_TRACK_META_PSTRING_BYTES_MAX,
    APP_CLIP_NAME_BYTES_MAX = LAYOUT_STATE_CLIP_TEXT_BYTES_MAX,
    APP_QLINK_NAME_BYTES_MAX = 32u,
    APP_PARAM_VALUE_MAX = 127u,
    APP_MONITOR_MODE_MAX = 3u,
    APP_KNOB_STEP_COARSE = 4u,
    APP_KNOB_STEP_FINE = 1u,
    APP_TICKS_PER_BEAT = 960u,
    APP_BEATS_PER_BAR = 4u,
    APP_METER_CHANNEL_COUNT = 9u,
    APP_METER_LEVEL_MAX = 96u,
    APP_IDLE_TIMEOUT_TICKS_DEFAULT = 6000u,
    APP_MESSAGE_BYTES_MAX = 48u,
    APP_MESSAGE_DEFAULT_TICKS = 40u,
    APP_SHIFT_LEGEND_DELAY_TICKS = 10u,

    /* Transport state flag bits (MSG_STATE_TRANSPORT byte 0). */
    APP_TRANSPORT_FLAG_PLAYING = LAYOUT_TRANSPORT_FLAG_PLAYING,
    APP_TRANSPORT_FLAG_RECORDING = LAYOUT_TRANSPORT_FLAG_RECORDING,
    APP_TRANSPORT_FLAG_OVERDUB = LAYOUT_TRANSPORT_FLAG_OVERDUB,
    APP_TRANSPORT_FLAG_LOOP = LAYOUT_TRANSPORT_FLAG_LOOP,
    APP_TRANSPORT_FLAG_METRONOME = LAYOUT_TRANSPORT_FLAG_METRONOME,

    /* Track state flag bits (MSG_STATE_TRACK / MSG_STATE_MIXER). */
    APP_TRACK_FLAG_MUTE = LAYOUT_TRACK_FLAG_MUTE,
    APP_TRACK_FLAG_SOLO = LAYOUT_TRACK_FLAG_SOLO,
    APP_TRACK_FLAG_ARMED = LAYOUT_TRACK_FLAG_ARMED,

    /* MPC command button IDs (MSG_CMD_PRESS_BUTTON byte 0). */
    APP_MPC_BTN_PLAY = LAYOUT_MPC_BUTTON_PLAY,
    APP_MPC_BTN_STOP = LAYOUT_MPC_BUTTON_STOP,
    APP_MPC_BTN_RECORD = LAYOUT_MPC_BUTTON_RECORD,
    APP_MPC_BTN_OVERDUB = LAYOUT_MPC_BUTTON_OVERDUB,
    APP_MPC_BTN_UNDO = LAYOUT_MPC_BUTTON_UNDO,
    APP_MPC_BTN_REDO = LAYOUT_MPC_BUTTON_REDO,
    APP_MPC_BTN_LOOP = LAYOUT_MPC_BUTTON_LOOP,
    APP_MPC_BTN_METRONOME = LAYOUT_MPC_BUTTON_METRONOME,
    APP_MPC_BTN_QUANTIZE = LAYOUT_MPC_BUTTON_QUANTIZE,
    APP_MPC_BTN_AUTO = LAYOUT_MPC_BUTTON_AUTO,
    APP_MPC_BTN_TEMPO = LAYOUT_MPC_BUTTON_TEMPO,
    APP_MPC_BTN_SCALE = LAYOUT_MPC_BUTTON_SCALE,
    APP_MPC_BTN_ARP = LAYOUT_MPC_BUTTON_ARP,
    APP_MPC_BTN_FIXED_VEL = LAYOUT_MPC_BUTTON_FIXED_VEL,
    APP_MPC_BTN_SHIFT = LAYOUT_MPC_BUTTON_SHIFT,
    APP_MPC_BTN_BROWSER = LAYOUT_MPC_BUTTON_BROWSER,
    APP_MPC_BTN_ERASE = LAYOUT_MPC_BUTTON_ERASE,
    APP_MPC_BTN_INSTANCE = LAYOUT_MPC_BUTTON_INSTANCE,
    APP_MPC_BTN_MIDI = LAYOUT_MPC_BUTTON_MIDI,
    APP_MPC_BTN_PLAY_START = 26u,
    APP_MPC_BTN_COUNT_IN = 27u,
    APP_MPC_BTN_PRESET_UP = 28u,
    APP_MPC_BTN_PRESET_DOWN = 29u,
    APP_MPC_BTN_KEY_MODE_ADD = 30u,

    /* Track parameter IDs (MSG_CMD_TRACK_PARAM byte 1). */
    APP_TRACK_PARAM_VOLUME = LAYOUT_TRACK_PARAM_VOLUME,
    APP_TRACK_PARAM_PAN = LAYOUT_TRACK_PARAM_PAN,
    APP_TRACK_PARAM_MUTE = LAYOUT_TRACK_PARAM_MUTE,
    APP_TRACK_PARAM_SOLO = LAYOUT_TRACK_PARAM_SOLO,
    APP_TRACK_PARAM_MONITOR = LAYOUT_TRACK_PARAM_MONITOR,
    APP_TRACK_PARAM_SEND_1 = LAYOUT_TRACK_PARAM_SEND_1,
    APP_TRACK_PARAM_SEND_2 = LAYOUT_TRACK_PARAM_SEND_2,
    APP_TRACK_PARAM_SEND_3 = LAYOUT_TRACK_PARAM_SEND_3,
    APP_TRACK_PARAM_SEND_4 = LAYOUT_TRACK_PARAM_SEND_4
};

typedef enum {
    APP_CONTROLLER_OK = 0,
    APP_CONTROLLER_ERR_MALFORMED = 1,
    APP_CONTROLLER_ERR_RANGE = 2,
    APP_CONTROLLER_ERR_UNSUPPORTED = 3,
    APP_CONTROLLER_ERR_TRANSPORT = 4
} app_controller_status_t;

typedef enum {
    APP_MPC_MODE_UNKNOWN = 0u,
    APP_MPC_MODE_MAIN = 1u,
    APP_MPC_MODE_TRACK_MIXER = 2u,
    APP_MPC_MODE_GRID = 3u,
    APP_MPC_MODE_ARRANGE = 4u,
    APP_MPC_MODE_SONG = 5u,
    APP_MPC_MODE_CLIPS = 6u,
    APP_MPC_MODE_PROGRAM_EDIT = 7u,
    APP_MPC_MODE_BROWSER = 8u
} app_mpc_mode_t;

typedef enum {
    APP_PAGE_TRACK = 0u,
    APP_PAGE_MIXER = 1u,
    APP_PAGE_QLINKS = 2u,
    APP_PAGE_CLIPS = 3u,
    APP_PAGE_SETUP = 4u,
    APP_PAGE_SOUND = 5u,
    APP_PAGE_ARRANGE = 6u,
    APP_PAGE_COUNT = 7u
} app_page_t;

/* Pages that have their own physical page button and LED. */
enum {
    APP_PAGE_BUTTON_COUNT = 5u
};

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
    APP_BTN_QUANTIZE = 24u,
    APP_BTN_AUTO = 25u,
    APP_BTN_TEMPO = 26u,
    APP_BTN_SCALE = 27u,
    APP_BTN_ARP = 28u,
    APP_BTN_FIXED_VEL = 29u,
    APP_BTN_BROWSER = 30u,
    APP_BTN_CLEAR = 31u,
    APP_BTN_INSTANCE = 32u,
    APP_BTN_MIDI = 33u,
    APP_BTN_MUTE = 34u,
    APP_BTN_SOLO = 35u,
    APP_BTN_KEY_MODE = 36u,
    APP_BTN_PRESET_UP = 37u,
    APP_BTN_PRESET_DOWN = 38u,
    APP_BTN_PLUGIN = 39u,
    APP_BTN_PATTERN = 40u,
    APP_BTN_SCENE = 41u,
    APP_BTN_COUNT = 42u
} app_button_id_t;

/* Button LED indices in app_lights_t (NI S49/S61 MK2 Report 0x80, indices 0..41). */
enum {
    APP_LED_MUTE = 0u,
    APP_LED_SOLO = 1u,
    APP_LED_F1_BASE = 2u,
    APP_LED_ENC_LEFT = 10u,
    APP_LED_ENC_UP = 11u,
    APP_LED_ENC_DOWN = 12u,
    APP_LED_ENC_RIGHT = 13u,
    APP_LED_SHIFT = 14u,
    APP_LED_SCALE = 15u,
    APP_LED_ARP = 16u,
    APP_LED_SCENE = 17u,
    APP_LED_UNDO = 18u,
    APP_LED_QUANTIZE = 19u,
    APP_LED_AUTO = 20u,
    APP_LED_PATTERN = 21u,
    APP_LED_PRESET_UP = 22u,
    APP_LED_PAGE_TRACK = 23u,
    APP_LED_LOOP = 24u,
    APP_LED_METRO = 25u,
    APP_LED_TEMPO = 26u,
    APP_LED_PRESET_DOWN = 27u,
    APP_LED_KEY_MODE = 28u,
    APP_LED_PLAY = 29u,
    APP_LED_RECORD = 30u,
    APP_LED_STOP = 31u,
    APP_LED_PAGE_LEFT = 32u,
    APP_LED_PAGE_RIGHT = 33u,
    APP_LED_CLEAR = 34u,
    APP_LED_BROWSER = 35u,
    APP_LED_PLUGIN = 36u,
    APP_LED_PAGE_MIXER = 37u,
    APP_LED_INSTANCE = 38u,
    APP_LED_MIDI = 39u,
    APP_LED_PAGE_SETUP = 40u,
    APP_LED_FIXED_VEL = 41u,
    APP_LED_PAGE_QLINKS = APP_LED_PLUGIN,
    APP_LED_PAGE_CLIPS = APP_LED_SCENE
};

typedef struct {
    bool is_used;
    bool has_color;
    uint8_t flags;
    uint8_t volume_u8;
    uint8_t pan_u8;
    uint8_t monitor_u8;
    uint8_t send_u8[APP_SEND_COUNT_MAX];
    uint8_t color_rgb[3];
    char name[APP_TRACK_NAME_BYTES_MAX + 1u];
    char track_type[APP_TRACK_META_TEXT_BYTES_MAX + 1u];
    char preset_name[APP_TRACK_META_TEXT_BYTES_MAX + 1u];
} app_track_slot_t;

typedef struct {
    bool is_used;
    uint8_t state_char;
    uint8_t color_rgb[3];
    char name[APP_CLIP_NAME_BYTES_MAX + 1u];
} app_clip_slot_t;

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
    bool stop_held;
    bool mute_held;
    bool solo_held;
    bool mute_used_chord;
    bool solo_used_chord;
    bool fixed_vel_active;
    bool key_lights_enabled;
    bool automation_write;
    bool timing_correct_off;
    bool blink_phase;
    bool encoder_mpc_mode;
    bool handshake_done;
    uint8_t peer_api_version;
    uint8_t mpc_mode;

    uint16_t shift_hold_ticks;
    char message_text[APP_MESSAGE_BYTES_MAX];
    uint16_t message_ticks;
    uint8_t key_light_colors[APP_MIDI_NOTE_COUNT];

    bool screen_idle;
    uint32_t idle_ticks;
    uint32_t idle_timeout_ticks;

    uint8_t meter_left[APP_METER_CHANNEL_COUNT];
    uint8_t meter_right[APP_METER_CHANNEL_COUNT];
    bool meter_used[APP_METER_CHANNEL_COUNT];

    bool transport_playing;
    bool transport_recording;
    bool transport_overdub;
    bool transport_loop;
    bool transport_metronome;
    uint16_t tempo_bpm_x10;
    uint32_t bar_number;
    uint8_t beat_number;
    uint16_t tick_number;

    bool current_track_has_color;
    uint8_t current_track_color_rgb[3];
    char current_track_type[APP_TRACK_META_TEXT_BYTES_MAX + 1u];
    char current_track_preset[APP_TRACK_META_TEXT_BYTES_MAX + 1u];

    app_track_slot_t track_bank[APP_BANK_TRACK_COUNT];
    app_clip_slot_t clips[APP_CLIP_ROW_COUNT][APP_BANK_TRACK_COUNT];
    app_qlink_slot_t qlinks[APP_QLINK_COUNT_MAX];

    app_options_t options;
    app_setup_nav_t setup_nav;
    app_lights_t lights;

    app_pages_sound_t sound;
    app_pages_arrange_t arrange;
} app_controller_t;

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

app_controller_status_t app_controller_on_strip(
    app_controller_t *controller,
    uint8_t value,
    bool touched,
    transport_t *transport);

app_controller_status_t app_controller_select_track(
    app_controller_t *controller,
    uint8_t track_index,
    transport_t *transport);

void app_controller_set_meters(
    app_controller_t *controller,
    const int meter_levels[9][2]);

void app_controller_on_mpc_mode(
    app_controller_t *controller,
    uint8_t mode_id);

void app_controller_note_activity(app_controller_t *controller);

bool app_controller_tick_idle(app_controller_t *controller);

void app_controller_set_blink(app_controller_t *controller, bool phase);

void app_controller_show_message(app_controller_t *controller, const char *text);

void app_controller_render_slots(
    const app_controller_t *controller,
    app_slot_sink_fn sink,
    void *sink_ctx);

#endif /* S61_APP_CONTROLLER_H */
