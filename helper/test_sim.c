#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app/app_controller.h"
#include "app/app_daemon.h"
#include "protocol.h"
#include "protocol_layouts.h"
#include "s61_assert.h"
#include "screens.h"
#include "transport.h"

enum {
    SIM_TICK_COUNT = 10000u,
    SIM_TRACK_COUNT = APP_BANK_TRACK_COUNT,
    SIM_QLINK_COUNT = APP_BANK_TRACK_COUNT,
    SIM_SCREEN_COUNT = 2u,
    SIM_DRAIN_STEPS_MAX = 128u,
    SIM_FAULT_CORRUPT_MODES = 6u,
    SIM_CORRUPT_PERIOD_TICKS = 97u,
    SIM_OVERFLOW_PERIOD_TICKS = 1009u,
    SIM_DISCONNECT_PERIOD_TICKS = 2003u,
    SIM_PING_PERIOD_TICKS = 25u,
    SIM_TEMPO_MIN_X100 = 6000u,
    SIM_TEMPO_MAX_X100 = 20000u,
    SIM_PING_PAYLOAD_BYTES = 4u,
    SIM_HID_CONTROLS_LEN = 32u,
    SIM_HID_STRIP_LEN = 16u
};

S61_STATIC_ASSERT(
    SIM_TICK_COUNT >= 10000u,
    "Simulator must run at least 10,000 deterministic ticks");
S61_STATIC_ASSERT(
    (unsigned)SIM_DRAIN_STEPS_MAX >= (unsigned)TRANSPORT_QUEUE_COUNT_MAX,
    "Drain step cap must cover full transport queue capacity");
S61_STATIC_ASSERT(
    (unsigned)SIM_HID_CONTROLS_LEN >= (unsigned)APP_DAEMON_HID_CONTROLS_BYTES_MIN,
    "HID controls report buffer must cover minimum report length");
S61_STATIC_ASSERT(
    (unsigned)SIM_HID_STRIP_LEN >= (unsigned)APP_DAEMON_HID_STRIP_BYTES_MIN,
    "HID strip report buffer must cover minimum report length");

static const uint64_t SIM_SEED_DEFAULT = 0x5336314D5043ULL;

typedef struct {
    uint64_t state;
} sim_prng_t;

typedef struct {
    bool is_playing;
    bool is_recording;
    bool is_loop;
    bool is_metro;
    uint16_t tempo_bpm_x100;
    uint32_t playhead_ticks;
    uint8_t track_index_active;
    uint8_t track_volume[SIM_TRACK_COUNT];
    uint8_t track_pan[SIM_TRACK_COUNT];
    uint8_t track_flags[SIM_TRACK_COUNT];
    uint8_t qlink_value[APP_QLINK_COUNT_MAX];
    uint32_t ping_seq_next;
    uint32_t pong_received_count;
    uint32_t options_sync_count;
} sim_mpc_state_t;

typedef struct {
    uint8_t flag_bytes[APP_DAEMON_HID_FLAG_BYTES];
    uint16_t knob_pos[APP_BANK_TRACK_COUNT];
    uint8_t encoder_raw;
    uint8_t base_note;
} sim_hid_state_t;

typedef struct {
    uint64_t ticks_completed_count;
    uint64_t sysex_roundtrip_count;
    uint64_t handshake_count;
    uint64_t ping_pong_count;
    uint64_t state_updates_count;
    uint64_t hid_reports_count;
    uint64_t hid_led_reports_count;
    uint64_t mpc_commands_count;
    uint64_t disconnect_fault_count;
    uint64_t overflow_fault_count;
    uint64_t corrupt_frame_fault_count;
    uint64_t swallow_keys_count;
    uint64_t screen_hash_s61;
    uint64_t screen_hash_s49;
} sim_metrics_t;

typedef struct {
    sim_prng_t prng;
    transport_mem_pair_t transport_pair;
    transport_t mpc_side;
    transport_t daemon_side;
    app_daemon_t daemon;
    sim_mpc_state_t mpc;
    sim_hid_state_t hid;
    sim_metrics_t metrics;
} sim_context_t;

static uint16_t g_screen_picture[SCREEN_H][CANVAS_W];
static uint16_t g_screen_shown[SCREEN_H][CANVAS_W];
static unsigned char g_screen_msg_bytes[DISPLAY_MESSAGE_MAX];
static sim_context_t g_sim;

static void sim_prng_init(sim_prng_t *prng, uint64_t seed_value)
{
    s61_assert(prng != NULL);
    s61_assert(seed_value != 0u);
    prng->state = seed_value;
}

static uint64_t sim_prng_next_u64(sim_prng_t *prng)
{
    s61_assert(prng != NULL);
    s61_assert(prng->state != 0u);

    uint64_t value = prng->state;
    value ^= value >> 12u;
    value ^= value << 25u;
    value ^= value >> 27u;
    prng->state = value;
    return value * 0x2545F4914F6CDD1DULL;
}

static uint32_t sim_prng_range_u32(sim_prng_t *prng, uint32_t bound_max)
{
    s61_assert(prng != NULL);
    s61_assert(bound_max > 0u);
    uint32_t result = (uint32_t)(sim_prng_next_u64(prng) % (uint64_t)bound_max);
    s61_assert(result < bound_max);
    return result;
}

static void sim_put_u16_le(uint8_t *target, uint16_t value)
{
    s61_assert(target != NULL);
    target[0] = (uint8_t)(value & 0xFFu);
    target[1] = (uint8_t)((value >> 8u) & 0xFFu);
}

static void sim_put_u32_le(uint8_t *target, uint32_t value)
{
    s61_assert(target != NULL);
    target[0] = (uint8_t)(value & 0xFFu);
    target[1] = (uint8_t)((value >> 8u) & 0xFFu);
    target[2] = (uint8_t)((value >> 16u) & 0xFFu);
    target[3] = (uint8_t)((value >> 24u) & 0xFFu);
}

static uint32_t sim_get_u32_le(const uint8_t *source)
{
    s61_assert(source != NULL);
    return (uint32_t)source[0] | ((uint32_t)source[1] << 8u) |
        ((uint32_t)source[2] << 16u) | ((uint32_t)source[3] << 24u);
}

static void sim_slot_sink(void *ctx, uint16_t slot, const char *text)
{
    s61_assert(ctx != NULL);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL);

    size_t text_len = strlen(text);
    s61_assert(text_len < SLOT_SIZE);
    (void)screens_set(slot, text, (unsigned)text_len);
}

static bool sim_hid_send(void *ctx, const uint8_t *report_bytes, uint16_t report_bytes_len)
{
    s61_assert(ctx != NULL);
    s61_assert(report_bytes != NULL);
    s61_assert(
        (report_bytes[0] == APP_LIGHTS_BUTTON_REPORT_ID &&
         report_bytes_len == APP_LIGHTS_BUTTON_REPORT_BYTES) ||
        (report_bytes[0] == APP_LIGHTS_KEY_REPORT_ID &&
         report_bytes_len == APP_LIGHTS_KEY_REPORT_BYTES));

    sim_context_t *sim = (sim_context_t *)ctx;
    sim->metrics.hid_led_reports_count += 1u;
    return true;
}

static transport_status_t sim_send_with_sysex_roundtrip(
    transport_t *endpoint,
    const transport_message_t *message,
    sim_metrics_t *metrics)
{
    s61_assert(endpoint != NULL);
    s61_assert(message != NULL);
    s61_assert(metrics != NULL);
    s61_assert(message->payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);

    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;
    protocol_status_t enc_status = protocol_sysex_encode(
        message->message_type,
        message->payload_bytes,
        message->payload_bytes_len,
        frame_bytes,
        sizeof(frame_bytes),
        &frame_bytes_len);
    s61_assert(enc_status == PROTOCOL_STATUS_OK);
    s61_assert(frame_bytes[0] == PROTOCOL_SYSEX_START);
    s61_assert(frame_bytes[frame_bytes_len - 1u] == PROTOCOL_SYSEX_END);

    for (size_t index = 1u; index + 1u < frame_bytes_len; index++) {
        s61_assert((frame_bytes[index] & 0x80u) == 0u);
    }

    transport_message_t decoded;
    size_t decoded_len = 0u;
    protocol_status_t dec_status = protocol_sysex_decode(
        frame_bytes,
        frame_bytes_len,
        &decoded.message_type,
        decoded.payload_bytes,
        sizeof(decoded.payload_bytes),
        &decoded_len);
    s61_assert(dec_status == PROTOCOL_STATUS_OK);
    s61_assert(decoded.message_type == message->message_type);
    s61_assert(decoded_len == message->payload_bytes_len);
    if (decoded_len > 0u) {
        s61_assert(memcmp(decoded.payload_bytes, message->payload_bytes, decoded_len) == 0);
    }

    decoded.payload_bytes_len = (uint16_t)decoded_len;
    transport_status_t tx_status = transport_send(endpoint, &decoded);
    if (tx_status == TRANSPORT_STATUS_OK) {
        metrics->sysex_roundtrip_count += 1u;
    }
    return tx_status;
}

static void sim_mpc_apply_button(sim_context_t *sim, const transport_message_t *message)
{
    s61_assert(sim != NULL);
    s61_assert(message->payload_bytes_len == LAYOUT_CMD_PRESS_BUTTON_BYTES_MAX);
    uint8_t btn = message->payload_bytes[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET];
    uint8_t pressed = message->payload_bytes[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET];
    if (pressed != 0u) {
        if (btn == LAYOUT_MPC_BUTTON_PLAY) {
            sim->mpc.is_playing = true;
        } else if (btn == LAYOUT_MPC_BUTTON_STOP) {
            sim->mpc.is_playing = false;
        } else if (btn == LAYOUT_MPC_BUTTON_RECORD) {
            sim->mpc.is_recording = !sim->mpc.is_recording;
        } else if (btn == LAYOUT_MPC_BUTTON_LOOP) {
            sim->mpc.is_loop = !sim->mpc.is_loop;
        } else if (btn == LAYOUT_MPC_BUTTON_METRONOME) {
            sim->mpc.is_metro = !sim->mpc.is_metro;
        }
    }
    sim->metrics.mpc_commands_count += 1u;
}

static void sim_mpc_apply_track_param(sim_context_t *sim, const transport_message_t *message)
{
    s61_assert(sim != NULL);
    s61_assert(message->payload_bytes_len == LAYOUT_CMD_TRACK_PARAM_BYTES_MAX);
    uint8_t track = message->payload_bytes[LAYOUT_CMD_TRACK_PARAM_TRACK_INDEX_OFFSET];
    uint8_t param_id = message->payload_bytes[LAYOUT_CMD_TRACK_PARAM_PARAM_ID_OFFSET];
    uint8_t val = message->payload_bytes[LAYOUT_CMD_TRACK_PARAM_VALUE_OFFSET];
    s61_assert(track <= APP_TRACK_INDEX_MAX);
    s61_assert(val <= APP_PARAM_VALUE_MAX);
    if (track < SIM_TRACK_COUNT) {
        if (param_id == LAYOUT_TRACK_PARAM_VOLUME) {
            sim->mpc.track_volume[track] = val;
        } else if (param_id == LAYOUT_TRACK_PARAM_PAN) {
            sim->mpc.track_pan[track] = val;
        } else if (param_id == LAYOUT_TRACK_PARAM_MUTE) {
            if (val != 0u) {
                sim->mpc.track_flags[track] |= LAYOUT_TRACK_FLAG_MUTE;
            } else {
                sim->mpc.track_flags[track] &= (uint8_t)(~LAYOUT_TRACK_FLAG_MUTE);
            }
        }
    }
    sim->metrics.mpc_commands_count += 1u;
}

static void sim_mpc_apply_command(sim_context_t *sim, const transport_message_t *message)
{
    s61_assert(sim != NULL);
    s61_assert(message != NULL);

    if (message->message_type == MSG_PONG) {
        s61_assert(message->payload_bytes_len == SIM_PING_PAYLOAD_BYTES);
        s61_assert(sim_get_u32_le(message->payload_bytes) < sim->mpc.ping_seq_next);
        sim->mpc.pong_received_count += 1u;
        sim->metrics.ping_pong_count += 1u;
        return;
    }
    if (message->message_type == MSG_SETUP_OPTIONS_SYNC) {
        s61_assert(message->payload_bytes_len >= LAYOUT_SETUP_OPTIONS_SYNC_HEADER_BYTES);
        s61_assert(message->payload_bytes_len <= LAYOUT_SETUP_OPTIONS_SYNC_BYTES_MAX);
        sim->mpc.options_sync_count += 1u;
        return;
    }
    if (message->message_type == MSG_SETUP_OPTION_SET) {
        s61_assert(message->payload_bytes_len == LAYOUT_SETUP_OPTION_SET_BYTES_MAX);
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_PRESS_BUTTON) {
        sim_mpc_apply_button(sim, message);
        return;
    }
    if (message->message_type == MSG_CMD_LAUNCH_CLIP) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_LAUNCH_CLIP_BYTES_MAX);
        s61_assert(
            message->payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_TRACK_INDEX_OFFSET] <=
            APP_TRACK_INDEX_MAX);
        s61_assert(
            message->payload_bytes[LAYOUT_CMD_LAUNCH_CLIP_CLIP_ROW_OFFSET] < APP_CLIP_ROW_COUNT);
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_TRACK_PARAM) {
        sim_mpc_apply_track_param(sim, message);
        return;
    }
    if (message->message_type == MSG_CMD_ROTATE_QLINK) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_ROTATE_QLINK_BYTES_MAX);
        uint8_t qlink = message->payload_bytes[LAYOUT_CMD_ROTATE_QLINK_QLINK_INDEX_OFFSET];
        int8_t delta = (int8_t)message->payload_bytes[LAYOUT_CMD_ROTATE_QLINK_DELTA_OFFSET];
        s61_assert(qlink < APP_QLINK_COUNT_MAX);
        int32_t next = (int32_t)sim->mpc.qlink_value[qlink] + (int32_t)delta;
        sim->mpc.qlink_value[qlink] = (uint8_t)(next < 0 ? 0 : (next > 127 ? 127 : next));
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_STRIP_ACTION) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_STRIP_ACTION_BYTES_MAX);
        s61_assert(
            message->payload_bytes[LAYOUT_CMD_STRIP_ACTION_VALUE_OFFSET] <= APP_PARAM_VALUE_MAX);
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_SELECT_TRACK) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_SELECT_TRACK_BYTES_MAX);
        uint8_t idx = message->payload_bytes[LAYOUT_CMD_SELECT_TRACK_TRACK_INDEX_OFFSET];
        s61_assert(idx <= APP_TRACK_INDEX_MAX);
        if (idx < SIM_TRACK_COUNT) {
            sim->mpc.track_index_active = idx;
        }
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_EFFECTS_RPC ||
        message->message_type == MSG_CMD_WINDOW_ACTION) {
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_NAV_DIAL) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_NAV_DIAL_BYTES_MAX);
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_NAV_BUTTON) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_NAV_BUTTON_BYTES_MAX);
        sim->metrics.mpc_commands_count += 1u;
        return;
    }
    if (message->message_type == MSG_CMD_SWALLOW_KEYS) {
        s61_assert(message->payload_bytes_len == LAYOUT_CMD_SWALLOW_KEYS_BYTES_MAX);
        sim->metrics.mpc_commands_count += 1u;
        sim->metrics.swallow_keys_count += 1u;
        return;
    }
    s61_assert(false);
}

static void sim_drain_mpc_rx(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(sim->transport_pair.is_open);

    transport_message_t incoming;
    for (uint32_t step = 0u; step < SIM_DRAIN_STEPS_MAX; step++) {
        transport_status_t status = transport_recv(&sim->mpc_side, &incoming);
        if (status == TRANSPORT_STATUS_EMPTY) {
            return;
        }
        s61_assert(status == TRANSPORT_STATUS_OK);
        sim_mpc_apply_command(sim, &incoming);
    }
    s61_assert(false);
}

static void sim_perform_handshake(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(sim->transport_pair.is_open);

    transport_message_t hello;
    hello.message_type = MSG_HELLO;
    hello.payload_bytes_len = LAYOUT_HELLO_HEADER_BYTES;
    hello.payload_bytes[LAYOUT_HELLO_PROTOCOL_VERSION_OFFSET] = PROTOCOL_VERSION_V1;
    hello.payload_bytes[LAYOUT_HELLO_API_VERSION_OFFSET] = 0x01u;
    hello.payload_bytes[LAYOUT_HELLO_FLAGS_OFFSET] = 0x00u;

    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &hello, &sim->metrics) ==
        TRANSPORT_STATUS_OK);
    s61_assert(app_daemon_step(&sim->daemon) == APP_DAEMON_OK);
    s61_assert(sim->daemon.controller.handshake_done);

    uint32_t sync_before = sim->mpc.options_sync_count;
    sim_drain_mpc_rx(sim);
    s61_assert(sim->mpc.options_sync_count == sync_before + 1u);
    sim->metrics.handshake_count += 1u;
}

static void sim_mpc_build_page_state(
    sim_context_t *sim,
    uint32_t kind_index,
    transport_message_t *msg)
{
    s61_assert(sim != NULL);
    s61_assert(msg != NULL);

    if (kind_index == 3u) {
        uint8_t q_idx = (uint8_t)sim_prng_range_u32(&sim->prng, APP_QLINK_COUNT_MAX);
        msg->message_type = MSG_STATE_QLINK;
        msg->payload_bytes[LAYOUT_STATE_QLINK_QLINK_INDEX_OFFSET] = q_idx;
        msg->payload_bytes[LAYOUT_STATE_QLINK_VALUE_OFFSET] = sim->mpc.qlink_value[q_idx];
        msg->payload_bytes[LAYOUT_STATE_QLINK_NAME_LEN_OFFSET] = 4u;
        (void)memcpy(&msg->payload_bytes[LAYOUT_STATE_QLINK_HEADER_BYTES], "Freq", 4u);
        msg->payload_bytes_len = (uint16_t)(LAYOUT_STATE_QLINK_HEADER_BYTES + 4u);
    } else if (kind_index == 4u) {
        uint8_t slot = (uint8_t)sim_prng_range_u32(&sim->prng, APP_FX_SLOT_COUNT);
        msg->message_type = MSG_STATE_FX_SLOT;
        msg->payload_bytes[LAYOUT_STATE_FX_SLOT_SLOT_INDEX_OFFSET] = slot;
        msg->payload_bytes[LAYOUT_STATE_FX_SLOT_FLAGS_OFFSET] = LAYOUT_FX_FLAG_ENABLED;
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_FX_SLOT_PRESET_INDEX_OFFSET], 0u);
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_FX_SLOT_PRESET_COUNT_OFFSET], 4u);
        msg->payload_bytes[LAYOUT_STATE_FX_SLOT_NAME_LEN_OFFSET] = 6u;
        (void)memcpy(&msg->payload_bytes[LAYOUT_STATE_FX_SLOT_HEADER_BYTES], "Reverb", 6u);
        msg->payload_bytes_len = (uint16_t)(LAYOUT_STATE_FX_SLOT_HEADER_BYTES + 6u);
    } else {
        uint16_t bar = (uint16_t)(1u + (sim->mpc.playhead_ticks / (APP_TICKS_PER_BEAT * 4u)));
        bar = (bar > 32u) ? 32u : bar;
        msg->message_type = MSG_STATE_TIMELINE;
        msg->payload_bytes[LAYOUT_STATE_TIMELINE_FLAGS_OFFSET] =
            sim->mpc.is_loop ? LAYOUT_TIMELINE_FLAG_LOOP : 0u;
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_TIMELINE_SONG_LENGTH_BARS_OFFSET], 32u);
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_TIMELINE_PLAYHEAD_BAR_OFFSET], bar);
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_TIMELINE_LOOP_START_BAR_OFFSET], 1u);
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_TIMELINE_LOOP_END_BAR_OFFSET], 8u);
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_TIMELINE_PUNCH_IN_BAR_OFFSET], 1u);
        sim_put_u16_le(&msg->payload_bytes[LAYOUT_STATE_TIMELINE_PUNCH_OUT_BAR_OFFSET], 4u);
        msg->payload_bytes_len = LAYOUT_STATE_TIMELINE_BYTES_MAX;
    }
}

static void sim_mpc_emit_state_update(sim_context_t *sim, uint32_t kind_index)
{
    s61_assert(sim != NULL);
    s61_assert(kind_index < 6u);

    transport_message_t msg;
    (void)memset(&msg, 0, sizeof(msg));

    if (kind_index == 0u) {
        msg.message_type = MSG_STATE_TRANSPORT;
        msg.payload_bytes_len = LAYOUT_STATE_TRANSPORT_BYTES_MAX;
        uint8_t flags = (uint8_t)(
            (sim->mpc.is_playing ? LAYOUT_TRANSPORT_FLAG_PLAYING : 0u) |
            (sim->mpc.is_recording ? LAYOUT_TRANSPORT_FLAG_RECORDING : 0u) |
            (sim->mpc.is_loop ? LAYOUT_TRANSPORT_FLAG_LOOP : 0u) |
            (sim->mpc.is_metro ? LAYOUT_TRANSPORT_FLAG_METRONOME : 0u));
        msg.payload_bytes[LAYOUT_STATE_TRANSPORT_FLAGS_OFFSET] = flags;
        sim_put_u16_le(
            &msg.payload_bytes[LAYOUT_STATE_TRANSPORT_BPM_X100_OFFSET],
            sim->mpc.tempo_bpm_x100);
        sim_put_u32_le(
            &msg.payload_bytes[LAYOUT_STATE_TRANSPORT_TICKS_OFFSET],
            sim->mpc.playhead_ticks);
    } else if (kind_index == 1u) {
        uint8_t trk = sim->mpc.track_index_active;
        char name_buf[16];
        int name_len = snprintf(name_buf, sizeof(name_buf), "Track %u", (unsigned)(trk + 1u));
        s61_assert(name_len > 0 && name_len <= (int)LAYOUT_STATE_TRACK_TEXT_BYTES_MAX);
        msg.message_type = MSG_STATE_TRACK;
        msg.payload_bytes[LAYOUT_STATE_TRACK_TRACK_INDEX_OFFSET] = trk;
        msg.payload_bytes[LAYOUT_STATE_TRACK_FLAGS_OFFSET] = sim->mpc.track_flags[trk];
        msg.payload_bytes[LAYOUT_STATE_TRACK_VOLUME_OFFSET] = sim->mpc.track_volume[trk];
        msg.payload_bytes[LAYOUT_STATE_TRACK_PAN_OFFSET] = sim->mpc.track_pan[trk];
        msg.payload_bytes[LAYOUT_STATE_TRACK_NAME_LEN_OFFSET] = (uint8_t)name_len;
        (void)memcpy(
            &msg.payload_bytes[LAYOUT_STATE_TRACK_HEADER_BYTES], name_buf, (size_t)name_len);
        msg.payload_bytes_len = (uint16_t)(LAYOUT_STATE_TRACK_HEADER_BYTES + (uint16_t)name_len);
    } else if (kind_index == 2u) {
        msg.message_type = MSG_STATE_MIXER;
        msg.payload_bytes[LAYOUT_STATE_MIXER_FIRST_TRACK_OFFSET] = 0u;
        msg.payload_bytes[LAYOUT_STATE_MIXER_TRACK_COUNT_OFFSET] = SIM_TRACK_COUNT;
        for (uint8_t idx = 0u; idx < SIM_TRACK_COUNT; idx++) {
            uint16_t off = (uint16_t)(
                LAYOUT_STATE_MIXER_HEADER_BYTES + (idx * LAYOUT_STATE_MIXER_RECORD_BYTES));
            msg.payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_FLAGS_OFFSET] =
                sim->mpc.track_flags[idx];
            msg.payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] =
                sim->mpc.track_volume[idx];
            msg.payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET] =
                sim->mpc.track_pan[idx];
        }
        msg.payload_bytes_len = (uint16_t)(
            LAYOUT_STATE_MIXER_HEADER_BYTES + (SIM_TRACK_COUNT * LAYOUT_STATE_MIXER_RECORD_BYTES));
    } else {
        sim_mpc_build_page_state(sim, kind_index, &msg);
    }

    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &msg, &sim->metrics) ==
        TRANSPORT_STATUS_OK);
    sim->metrics.state_updates_count += 1u;
}

/* Builds one HID controls report from the sim's persisted button/knob/encoder state and feeds
 * it to the daemon, exactly as a real controller report would. Shared by the random-fuzz input
 * (sim_emit_hid_controls) and the deterministic scenarios below, which flip one bit at a time. */
static void sim_send_hid_controls(sim_context_t *sim)
{
    s61_assert(sim != NULL);

    uint8_t report[SIM_HID_CONTROLS_LEN];
    (void)memset(report, 0, sizeof(report));
    report[0] = APP_DAEMON_HID_REPORT_CONTROLS_ID;
    (void)memcpy(&report[1], sim->hid.flag_bytes, APP_DAEMON_HID_FLAG_BYTES);
    for (uint8_t knob = 0u; knob < APP_BANK_TRACK_COUNT; knob++) {
        uint16_t off = (uint16_t)(APP_DAEMON_HID_KNOB_OFFSET + (knob * 2u));
        sim_put_u16_le(&report[off], sim->hid.knob_pos[knob]);
    }
    report[APP_DAEMON_HID_ENCODER_OFFSET] = sim->hid.encoder_raw;
    report[APP_DAEMON_HID_FIRST_KEY_OFFSET] = sim->hid.base_note;

    s61_assert(app_daemon_on_hid_report(&sim->daemon, report, sizeof(report)) == APP_DAEMON_OK);
    sim->metrics.hid_reports_count += 1u;
}

/* Advances the daemon one step and drains whatever commands that produced, the same pair the
 * fuzz loop's sim_run_tick runs after every injected event. */
static void sim_step_and_drain(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(app_daemon_step(&sim->daemon) == APP_DAEMON_OK);
    sim_drain_mpc_rx(sim);
}

/* Sets or clears one HID flag bit in the sim's persisted button state and re-sends the controls
 * report, so the daemon's own edge detector (app_daemon_process_buttons) sees a real press or
 * release edge. Used by the deterministic scenarios to tap a single button. */
static void sim_set_flag_bit(sim_context_t *sim, uint8_t bit, bool pressed)
{
    s61_assert(sim != NULL);
    s61_assert(bit < APP_DAEMON_HID_FLAG_BITS);

    uint8_t mask = (uint8_t)(1u << (bit % 8u));
    if (pressed) {
        sim->hid.flag_bytes[bit / 8u] |= mask;
    } else {
        sim->hid.flag_bytes[bit / 8u] &= (uint8_t)(~mask);
    }
    sim_send_hid_controls(sim);
}

/* Taps a button: a press edge immediately followed by a release edge, each driven through the
 * daemon and drained, matching how the fuzz loop's own button presses are processed. */
static void sim_tap_flag_bit(sim_context_t *sim, uint8_t bit)
{
    s61_assert(sim != NULL);
    sim_set_flag_bit(sim, bit, true);
    sim_step_and_drain(sim);
    sim_set_flag_bit(sim, bit, false);
    sim_step_and_drain(sim);
}

static void sim_emit_hid_controls(sim_context_t *sim)
{
    s61_assert(sim != NULL);

    static const uint8_t sim_button_bits[14] = {
        APP_DAEMON_FLAG_BIT_PLAY,
        APP_DAEMON_FLAG_BIT_STOP,
        APP_DAEMON_FLAG_BIT_RECORD,
        APP_DAEMON_FLAG_BIT_LOOP,
        APP_DAEMON_FLAG_BIT_METRO,
        APP_DAEMON_FLAG_BIT_PAGE_TRACK,
        APP_DAEMON_FLAG_BIT_PAGE_MIXER,
        APP_DAEMON_FLAG_BIT_PLUGIN,
        APP_DAEMON_FLAG_BIT_SCENE,
        APP_DAEMON_FLAG_BIT_PAGE_SETUP,
        APP_DAEMON_FLAG_BIT_F1,
        APP_DAEMON_FLAG_BIT_F2,
        APP_DAEMON_FLAG_BIT_SHIFT,
        APP_DAEMON_FLAG_BIT_ENCODER_PUSH
    };

    uint32_t action = sim_prng_range_u32(&sim->prng, 4u);
    if (action == 0u) {
        uint8_t bit = sim_button_bits[sim_prng_range_u32(&sim->prng, 14u)];
        sim->hid.flag_bytes[bit / 8u] ^= (uint8_t)(1u << (bit % 8u));
    } else if (action == 1u) {
        uint8_t knob = (uint8_t)sim_prng_range_u32(&sim->prng, APP_BANK_TRACK_COUNT);
        int32_t step = ((int32_t)sim_prng_range_u32(&sim->prng, 5u) - 2) *
            (int32_t)APP_DAEMON_KNOB_COUNTS_PER_CLICK;
        int32_t next = ((int32_t)sim->hid.knob_pos[knob] + step +
            (int32_t)APP_DAEMON_KNOB_RANGE) % (int32_t)APP_DAEMON_KNOB_RANGE;
        sim->hid.knob_pos[knob] = (uint16_t)next;
    } else if (action == 2u) {
        int32_t delta = (int32_t)sim_prng_range_u32(&sim->prng, 3u) - 1;
        sim->hid.encoder_raw = (uint8_t)((sim->hid.encoder_raw + delta) & APP_DAEMON_ENCODER_MASK);
    } else {
        uint8_t strip[SIM_HID_STRIP_LEN];
        (void)memset(strip, 0, sizeof(strip));
        strip[0] = APP_DAEMON_HID_REPORT_STRIP_ID;
        uint16_t pos = (uint16_t)sim_prng_range_u32(&sim->prng, APP_DAEMON_STRIP_RANGE + 1u);
        sim_put_u16_le(&strip[APP_DAEMON_HID_STRIP_OFFSET], pos);
        s61_assert(app_daemon_on_hid_report(&sim->daemon, strip, sizeof(strip)) == APP_DAEMON_OK);
        sim->metrics.hid_reports_count += 1u;
        return;
    }

    sim_send_hid_controls(sim);
}

static void sim_inject_corrupt_sysex(sim_context_t *sim)
{
    s61_assert(sim != NULL);

    uint8_t payload[8] = {0x01u, 0x82u, 0x44u, 0xFFu, 0x00u, 0x7Fu, 0x80u, 0x55u};
    uint8_t frame[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_len = 0u;
    s61_assert(
        protocol_sysex_encode(MSG_STATE_TRACK, payload, sizeof(payload), frame, sizeof(frame),
            &frame_len) == PROTOCOL_STATUS_OK);

    uint32_t mode = sim_prng_range_u32(&sim->prng, SIM_FAULT_CORRUPT_MODES);
    protocol_status_t expected = PROTOCOL_STATUS_ERR_BAD_HEADER;
    if (mode == 0u) {
        frame_len = 5u;
        expected = PROTOCOL_STATUS_ERR_TOO_SHORT;
    } else if (mode == 1u) {
        frame[0] = 0x00u;
    } else if (mode == 2u) {
        frame[frame_len - 1u] = 0x00u;
    } else if (mode == 3u) {
        frame[5] = 0x02u;
        expected = PROTOCOL_STATUS_ERR_BAD_VERSION;
    } else if (mode == 4u) {
        frame[7] |= 0x80u;
        expected = PROTOCOL_STATUS_ERR_BAD_DATA_BYTE;
    } else {
        frame[6] = 0x80u;
        expected = PROTOCOL_STATUS_ERR_BAD_TYPE;
    }

    uint8_t dec_type = 0u;
    uint8_t dec_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t dec_len = 0u;
    s61_assert(
        protocol_sysex_decode(frame, frame_len, &dec_type, dec_payload, sizeof(dec_payload),
            &dec_len) == expected);
    sim->metrics.corrupt_frame_fault_count += 1u;
}

static void sim_inject_queue_overflow(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(app_daemon_step(&sim->daemon) == APP_DAEMON_OK);
    sim_drain_mpc_rx(sim);

    transport_message_t fill;
    fill.message_type = MSG_STATE_TRANSPORT;
    fill.payload_bytes_len = LAYOUT_STATE_TRANSPORT_BYTES_MAX;
    (void)memset(fill.payload_bytes, 0, sizeof(fill.payload_bytes));

    for (uint32_t seq = 0u; seq < TRANSPORT_QUEUE_COUNT_MAX; seq++) {
        sim_put_u32_le(&fill.payload_bytes[LAYOUT_STATE_TRANSPORT_TICKS_OFFSET], seq);
        s61_assert(
            sim_send_with_sysex_roundtrip(&sim->mpc_side, &fill, &sim->metrics) ==
            TRANSPORT_STATUS_OK);
    }

    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &fill, &sim->metrics) ==
        TRANSPORT_STATUS_ERR_OVERFLOW);

    /* Drain the queued updates through the real daemon step (bounded budget). */
    for (uint32_t steps = 0u; steps < 8u; steps++) {
        s61_assert(app_daemon_step(&sim->daemon) == APP_DAEMON_OK);
        if (sim->transport_pair.channel_a_to_b.item_count == 0u) {
            break;
        }
    }
    s61_assert(sim->transport_pair.channel_a_to_b.item_count == 0u);
    sim->metrics.overflow_fault_count += 1u;
}

static void sim_inject_disconnect_and_reinit(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(sim->transport_pair.is_open);

    transport_close(&sim->mpc_side);
    s61_assert(!sim->transport_pair.is_open);
    s61_assert(app_daemon_step(&sim->daemon) == APP_DAEMON_ERR_TRANSPORT);

    s61_assert(transport_init(&sim->mpc_side, NULL) == TRANSPORT_STATUS_OK);
    s61_assert(app_daemon_on_usb_reconnect(&sim->daemon) == APP_DAEMON_OK);
    sim->daemon.controller.handshake_done = false;
    sim_perform_handshake(sim);
    sim->metrics.disconnect_fault_count += 1u;
}

static void sim_run_tick(sim_context_t *sim, uint32_t tick_index)
{
    s61_assert(sim != NULL);
    s61_assert(tick_index < SIM_TICK_COUNT);
    s61_assert(sim->daemon.controller.handshake_done);

    if ((tick_index % SIM_PING_PERIOD_TICKS) == 0u) {
        transport_message_t ping;
        ping.message_type = MSG_PING;
        ping.payload_bytes_len = SIM_PING_PAYLOAD_BYTES;
        sim_put_u32_le(ping.payload_bytes, sim->mpc.ping_seq_next);
        sim->mpc.ping_seq_next += 1u;
        s61_assert(
            sim_send_with_sysex_roundtrip(&sim->mpc_side, &ping, &sim->metrics) ==
            TRANSPORT_STATUS_OK);
    }

    sim_emit_hid_controls(sim);

    if (sim->mpc.is_playing) {
        sim->mpc.playhead_ticks += 240u;
    }

    uint32_t state_kind = sim_prng_range_u32(&sim->prng, 6u);
    sim_mpc_emit_state_update(sim, state_kind);

    s61_assert(app_daemon_step(&sim->daemon) == APP_DAEMON_OK);
    sim_drain_mpc_rx(sim);

    if (tick_index > 0u && (tick_index % SIM_CORRUPT_PERIOD_TICKS) == 0u) {
        sim_inject_corrupt_sysex(sim);
    }
    if (tick_index > 0u && (tick_index % SIM_OVERFLOW_PERIOD_TICKS) == 0u) {
        sim_inject_queue_overflow(sim);
    }
    if (tick_index > 0u && (tick_index % SIM_DISCONNECT_PERIOD_TICKS) == 0u) {
        sim_inject_disconnect_and_reinit(sim);
    }

    sim->metrics.ticks_completed_count += 1u;
}

/* Sends an MSG_STATE_ENGINE_MODE update the way the real MPC does (protocol_layouts.h: two
 * Pascal strings, mode name then popup name), driving app_controller_on_mpc_mode the same way
 * app_controller_handle_state_engine_mode does for the real wire message. The fuzz loop above
 * never sends this message, so active_page stays on Track/Unknown for all 10,000 ticks. */
static void sim_send_engine_mode(sim_context_t *sim, const char *mode_name)
{
    s61_assert(sim != NULL);
    s61_assert(mode_name != NULL);

    size_t mode_len = strlen(mode_name);
    s61_assert(mode_len <= LAYOUT_STATE_ENGINE_MODE_PSTRING_BYTES_MAX);

    transport_message_t msg;
    (void)memset(&msg, 0, sizeof(msg));
    msg.message_type = MSG_STATE_ENGINE_MODE;
    msg.payload_bytes[0] = (uint8_t)mode_len;
    (void)memcpy(&msg.payload_bytes[1], mode_name, mode_len);
    msg.payload_bytes[1u + mode_len] = 0u;
    msg.payload_bytes_len = (uint16_t)(2u + mode_len);

    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &msg, &sim->metrics) ==
        TRANSPORT_STATUS_OK);
    sim_step_and_drain(sim);
}

/* Releases every HID button and clears the idle timer, so a scenario run after 10,000 ticks of
 * random fuzzing starts from a known state instead of whatever Shift/idle state fuzzing left
 * behind (sim_button_bits above flips Shift with no guaranteed release). */
static void sim_reset_to_known_state(sim_context_t *sim)
{
    s61_assert(sim != NULL);

    (void)memset(sim->hid.flag_bytes, 0, sizeof(sim->hid.flag_bytes));
    sim_send_hid_controls(sim);
    sim_step_and_drain(sim);

    sim->daemon.controller.screen_idle = false;
    sim->daemon.controller.idle_ticks = 0u;
}

/* docs/controls.md, "Buttons", "Fixed Vel": toggling Fixed Velocity must fire CMD_SWALLOW_KEYS
 * exactly once per true enable/disable transition (the Lua-side zero-double-note handshake in
 * mpc_adapter.lua's apply_pending_swallow waits on this), never once per button press, and never
 * again while Fixed Velocity stays on and only its Half/Full level changes
 * (app_daemon_toggle_fixed_velocity). test_sim.c runs the C daemon only, with no simulated key
 * matrix, so this checks the one C-observable half of the handshake: the message itself. */
static void sim_scenario_fixed_velocity_swallow_keys(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    app_daemon_t *daemon = &sim->daemon;

    sim_reset_to_known_state(sim);
    s61_assert(daemon->fixed_velocity == 0u);
    uint64_t swallow_before = sim->metrics.swallow_keys_count;

    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(daemon->fixed_velocity == APP_DAEMON_FIXED_VEL_FULL);
    s61_assert(sim->metrics.swallow_keys_count == swallow_before + 1u);

    /* An unrelated report with no edge on this bit must not resend the handshake message. */
    sim_send_hid_controls(sim);
    sim_step_and_drain(sim);
    s61_assert(sim->metrics.swallow_keys_count == swallow_before + 1u);

    daemon->controller.shift_held = true;
    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(daemon->fixed_velocity == APP_DAEMON_FIXED_VEL_HALF);
    s61_assert(sim->metrics.swallow_keys_count == swallow_before + 1u);

    daemon->controller.shift_held = false;
    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(daemon->fixed_velocity == APP_DAEMON_FIXED_VEL_FULL);
    s61_assert(sim->metrics.swallow_keys_count == swallow_before + 1u);

    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_FIXED_VEL);
    s61_assert(daemon->fixed_velocity == 0u);
    s61_assert(sim->metrics.swallow_keys_count == swallow_before + 2u);
}

typedef struct {
    char text[SLOT_COUNT][SLOT_SIZE];
} sim_slot_capture_t;

static sim_slot_capture_t g_slot_capture;

static void sim_capture_sink(void *ctx, uint16_t slot, const char *text)
{
    s61_assert(ctx != NULL);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL);

    size_t text_len = strlen(text);
    s61_assert(text_len < SLOT_SIZE);
    sim_slot_capture_t *capture = (sim_slot_capture_t *)ctx;
    (void)memcpy(capture->text[slot], text, text_len + 1u);
}

/* helper/app/app_controller.c's app_controller_render_meters_slot: Track/Clips show "main" while
 * the MPC is on its Main screen, "mixer" while it is on Track Mixer, Arrange shows "arrange",
 * and Sequences/Song show "sequences <N>". Driven purely by MSG_STATE_ENGINE_MODE, the one wire
 * message the fuzz loop above never sends. */
static void sim_scenario_meters_window_slots(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    app_controller_t *controller = &sim->daemon.controller;

    /* app_controller_on_mpc_mode ignores every engine-mode update while the Setup page (or the
     * Sound page's Projects list) is open, by design; leave Setup/Projects first, since either
     * can be wherever the fuzz loop's random page presses left it for this seed. */
    controller->active_page = APP_PAGE_MIXER;

    sim_send_engine_mode(sim, "Main Mode");
    s61_assert(controller->active_page == APP_PAGE_TRACK);
    (void)memset(&g_slot_capture, 0, sizeof(g_slot_capture));
    app_controller_render_slots(controller, sim_capture_sink, &g_slot_capture);
    s61_assert(strcmp(g_slot_capture.text[S_METERS], "main") == 0);
    s61_assert(strcmp(g_slot_capture.text[S_WINDOW], "") == 0);

    sim_send_engine_mode(sim, "Track Mixer");
    s61_assert(controller->active_page == APP_PAGE_MIXER);
    (void)memset(&g_slot_capture, 0, sizeof(g_slot_capture));
    app_controller_render_slots(controller, sim_capture_sink, &g_slot_capture);
    s61_assert(strcmp(g_slot_capture.text[S_METERS], "mixer") == 0);

    sim_send_engine_mode(sim, "Arrange");
    s61_assert(controller->active_page == APP_PAGE_ARRANGE);
    (void)memset(&g_slot_capture, 0, sizeof(g_slot_capture));
    app_controller_render_slots(controller, sim_capture_sink, &g_slot_capture);
    s61_assert(strcmp(g_slot_capture.text[S_METERS], "arrange") == 0);

    sim_send_engine_mode(sim, "Song");
    s61_assert(controller->active_page == APP_PAGE_ARRANGE);
    char expected[SLOT_SIZE];
    (void)snprintf(
        expected, sizeof(expected), "sequences %u",
        (unsigned)controller->arrange.active_sequence_index);
    (void)memset(&g_slot_capture, 0, sizeof(g_slot_capture));
    app_controller_render_slots(controller, sim_capture_sink, &g_slot_capture);
    s61_assert(strcmp(g_slot_capture.text[S_METERS], expected) == 0);

    /* Leave Track/Main active so later scenarios start from the usual page. */
    sim_send_engine_mode(sim, "Main Mode");
}

/* helper/app/app_daemon.c's app_daemon_handle_bank_shift_edge: on the Track page, tilting the
 * 4-D encoder up/down shifts the visible 8-track bank by a full APP_BANK_TRACK_COUNT, clamped to
 * APP_TRACK_INDEX_MAX. The fuzz loop above never injects a cursor-tilt bit (sim_button_bits has
 * no CURSOR_* entry), so this is its first exercise. */
static void sim_scenario_track_tilt_bank_shift(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    app_controller_t *controller = &sim->daemon.controller;

    s61_assert(controller->active_page == APP_PAGE_TRACK);
    controller->first_track_index = 0u;

    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_CURSOR_DOWN);
    s61_assert(controller->first_track_index == APP_BANK_TRACK_COUNT);

    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_CURSOR_UP);
    s61_assert(controller->first_track_index == 0u);

    /* Tilting up again at the bottom of the bank clamps instead of underflowing. */
    sim_tap_flag_bit(sim, APP_DAEMON_FLAG_BIT_CURSOR_UP);
    s61_assert(controller->first_track_index == 0u);
}

/* helper/app/app_controller.c's app_controller_on_knob: the Q-Links page dispatches every knob
 * turn to app_controller_apply_qlink_knob, scaled by the Setup "Speed" option's coarse step. No
 * HID flag bit reaches the Q-Links page directly (app_daemon_map_flag_bit has no entry for it),
 * so the fuzz loop above never exercises this branch of the per-page knob dispatch table. */
static void sim_scenario_qlinks_knob_dispatch(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    app_controller_t *controller = &sim->daemon.controller;

    s61_assert(app_options_set(&controller->options, APP_OPTION_SPEED, 1u) == APP_OPTIONS_OK);
    controller->active_page = APP_PAGE_QLINKS;
    controller->qlink_page_index = 0u;
    controller->shift_held = false;
    controller->qlinks[0].value_u8 = 50u;
    controller->qlinks[0].is_used = false;

    uint64_t commands_before = sim->metrics.mpc_commands_count;
    int32_t mpc_qlink_expect = (int32_t)sim->mpc.qlink_value[0] + 1;
    mpc_qlink_expect = (mpc_qlink_expect > 127) ? 127 : mpc_qlink_expect;

    s61_assert(
        app_controller_on_knob(controller, 0u, 1, sim->daemon.transport) == APP_CONTROLLER_OK);
    sim_drain_mpc_rx(sim);

    s61_assert(controller->qlinks[0].value_u8 == (uint8_t)(50u + APP_KNOB_STEP_COARSE));
    s61_assert(controller->qlinks[0].is_used);
    s61_assert(sim->metrics.mpc_commands_count == commands_before + 1u);
    s61_assert(sim->mpc.qlink_value[0] == (uint8_t)mpc_qlink_expect);
}

/* helper/app/app_controller.c's app_controller_apply_first_page, run from the HELLO handler at
 * every handshake: the Setup "First page" option picks the page (and Q-Links sub-page) the
 * daemon lands on at connect/reconnect. Exercised through a real disconnect/reconnect, not a
 * direct field write, so the option is proven to take live effect end to end. */
static void sim_scenario_setup_option_first_page(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    app_controller_t *controller = &sim->daemon.controller;

    s61_assert(
        app_options_set(&controller->options, APP_OPTION_FIRST_PAGE, 3u) == APP_OPTIONS_OK);

    sim_inject_disconnect_and_reinit(sim);

    s61_assert(controller->active_page == APP_PAGE_QLINKS);
    s61_assert(controller->qlink_page_index == 1u);

    s61_assert(app_options_set(&controller->options, APP_OPTION_FIRST_PAGE, 0u) == APP_OPTIONS_OK);
}

static uint64_t sim_hash_bytes(const void *source_bytes, size_t source_bytes_len)
{
    s61_assert(source_bytes != NULL);
    s61_assert(source_bytes_len > 0u);

    uint64_t hash = 14695981039346656037ULL;
    const uint8_t *bytes = (const uint8_t *)source_bytes;
    for (size_t index = 0u; index < source_bytes_len; index++) {
        hash ^= (uint64_t)bytes[index];
        hash *= 1099511628211ULL;
    }
    s61_assert(hash != 0u);
    return hash;
}

static uint64_t sim_verify_model_screens(const char *model_name, app_controller_t *controller)
{
    s61_assert(model_name != NULL);
    s61_assert(controller != NULL);

    screens_model(model_name);
    controller->active_page = APP_PAGE_MIXER;
    app_controller_render_slots(controller, sim_slot_sink, &g_sim);
    screens_redraw_all();

    (void)memset(g_screen_picture, 0, sizeof(g_screen_picture));
    (void)memset(g_screen_shown, 0, sizeof(g_screen_shown));

    s61_assert(screens_draw(g_screen_picture) == 1);
    s61_assert(screens_draw(g_screen_picture) == 0);

    for (int screen_index = 0; screen_index < (int)SIM_SCREEN_COUNT; screen_index++) {
        int full_len = screens_encode(g_screen_msg_bytes, screen_index, g_screen_picture, NULL);
        s61_assert(full_len > 16);
        s61_assert(full_len <= DISPLAY_MESSAGE_MAX);

        (void)memcpy(g_screen_shown, g_screen_picture, sizeof(g_screen_shown));
        s61_assert(
            screens_encode(g_screen_msg_bytes, screen_index, g_screen_picture, g_screen_shown) ==
            0);
    }

    uint64_t first_hash = sim_hash_bytes(g_screen_picture, sizeof(g_screen_picture));
    (void)memset(g_screen_shown, 0, sizeof(g_screen_shown));
    screens_redraw_all();
    s61_assert(screens_draw(g_screen_shown) == 1);
    s61_assert(memcmp(g_screen_picture, g_screen_shown, sizeof(g_screen_picture)) == 0);
    return first_hash;
}

static void sim_init(sim_context_t *sim, uint64_t seed_value)
{
    s61_assert(sim != NULL);
    s61_assert(seed_value != 0u);

    (void)memset(sim, 0, sizeof(*sim));
    sim_prng_init(&sim->prng, seed_value);
    transport_mem_pair_init(&sim->transport_pair, &sim->mpc_side, &sim->daemon_side);

    app_daemon_config_t cfg = {
        .transport = &sim->daemon_side,
        .slot_sink = sim_slot_sink,
        .slot_sink_ctx = sim,
        .hid_send = sim_hid_send,
        .hid_send_ctx = sim,
        .key_count = APP_KEY_COUNT_S61,
        .base_midi_note = 36u
    };
    app_daemon_init(&sim->daemon, &cfg);

    sim->mpc.tempo_bpm_x100 = 12000u;
    sim->hid.base_note = 36u;
    for (uint32_t idx = 0u; idx < SIM_TRACK_COUNT; idx++) {
        sim->mpc.track_volume[idx] = 100u;
        sim->mpc.track_pan[idx] = 64u;
    }
    for (uint32_t idx = 0u; idx < APP_QLINK_COUNT_MAX; idx++) {
        sim->mpc.qlink_value[idx] = 64u;
    }

    sim_perform_handshake(sim);
    s61_assert(sim->daemon.controller.handshake_done);
}

static uint64_t sim_parse_seed(int argc, char **argv)
{
    s61_assert(argc >= 1);
    s61_assert(argv != NULL);
    if (argc < 2) {
        return SIM_SEED_DEFAULT;
    }

    char *end_ptr = NULL;
    unsigned long long parsed = strtoull(argv[1], &end_ptr, 0);
    if (end_ptr == argv[1] || *end_ptr != '\0' || parsed == 0ULL) {
        return SIM_SEED_DEFAULT;
    }
    return (uint64_t)parsed;
}

int main(int argc, char **argv)
{
    uint64_t seed_value = sim_parse_seed(argc, argv);
    clock_t start_ticks = clock();

    sim_init(&g_sim, seed_value);
    for (uint32_t tick_index = 0u; tick_index < SIM_TICK_COUNT; tick_index++) {
        sim_run_tick(&g_sim, tick_index);
    }

    s61_assert(app_daemon_step(&g_sim.daemon) == APP_DAEMON_OK);
    sim_drain_mpc_rx(&g_sim);

    /* Deterministic scenarios for behaviors the 10,000-tick random fuzz loop above never
     * reaches: see each scenario function's own comment for which gap it covers. Order matters
     * for the first two: the engine-mode scenario takes mpc_mode out of APP_MPC_MODE_UNKNOWN
     * (otherwise app_controller_is_mpc_mode_active forwards every cursor tilt to the MPC
     * instead of handling it locally) and leaves the daemon on the Track page. */
    sim_scenario_fixed_velocity_swallow_keys(&g_sim);
    sim_scenario_meters_window_slots(&g_sim);
    sim_scenario_track_tilt_bank_shift(&g_sim);
    sim_scenario_qlinks_knob_dispatch(&g_sim);
    sim_scenario_setup_option_first_page(&g_sim);

    g_sim.metrics.screen_hash_s61 = sim_verify_model_screens("S61", &g_sim.daemon.controller);
    g_sim.metrics.screen_hash_s49 = sim_verify_model_screens("S49", &g_sim.daemon.controller);

    s61_assert(g_sim.metrics.ticks_completed_count == SIM_TICK_COUNT);
    s61_assert(g_sim.metrics.sysex_roundtrip_count > SIM_TICK_COUNT);
    s61_assert(g_sim.metrics.handshake_count >= 5u);
    s61_assert(g_sim.metrics.ping_pong_count == SIM_TICK_COUNT / SIM_PING_PERIOD_TICKS);
    /* >= rather than ==: the deterministic scenarios above send their own HID reports, on top
     * of the fuzz loop's one per tick. */
    s61_assert(g_sim.metrics.hid_reports_count >= SIM_TICK_COUNT);
    s61_assert(g_sim.metrics.hid_led_reports_count > 0u);
    s61_assert(g_sim.metrics.mpc_commands_count > 0u);
    s61_assert(g_sim.metrics.disconnect_fault_count >= 4u);
    s61_assert(g_sim.metrics.overflow_fault_count >= 9u);
    s61_assert(g_sim.metrics.corrupt_frame_fault_count >= 100u);
    s61_assert(g_sim.metrics.swallow_keys_count >= 2u);

    clock_t end_ticks = clock();
    double elapsed_ms = ((double)(end_ticks - start_ticks) * 1000.0) / (double)CLOCKS_PER_SEC;

    (void)printf(
        "test_sim: PASS seed=0x%016llx ticks=%llu sysex_rt=%llu "
        "handshakes=%llu pings=%llu cmds=%llu leds=%llu "
        "faults(disc=%llu,ovf=%llu,corrupt=%llu) "
        "screens(S61=0x%016llx,S49=0x%016llx) elapsed_ms=%.2f\n",
        (unsigned long long)seed_value,
        (unsigned long long)g_sim.metrics.ticks_completed_count,
        (unsigned long long)g_sim.metrics.sysex_roundtrip_count,
        (unsigned long long)g_sim.metrics.handshake_count,
        (unsigned long long)g_sim.metrics.ping_pong_count,
        (unsigned long long)g_sim.metrics.mpc_commands_count,
        (unsigned long long)g_sim.metrics.hid_led_reports_count,
        (unsigned long long)g_sim.metrics.disconnect_fault_count,
        (unsigned long long)g_sim.metrics.overflow_fault_count,
        (unsigned long long)g_sim.metrics.corrupt_frame_fault_count,
        (unsigned long long)g_sim.metrics.screen_hash_s61,
        (unsigned long long)g_sim.metrics.screen_hash_s49,
        elapsed_ms);
    return 0;
}
