#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "protocol.h"
#include "s61_assert.h"
#include "screens.h"
#include "transport.h"

enum {
    SIM_TICK_COUNT = 10000u,
    SIM_TRACK_COUNT = 8u,
    SIM_QLINK_COUNT = 8u,
    SIM_CLIP_ROW_COUNT = 6u,
    SIM_SCREEN_COUNT = 2u,
    SIM_DRAIN_STEPS_MAX = 128u,
    SIM_FAULT_CORRUPT_MODES = 6u,
    SIM_CORRUPT_PERIOD_TICKS = 97u,
    SIM_OVERFLOW_PERIOD_TICKS = 1009u,
    SIM_DISCONNECT_PERIOD_TICKS = 2003u,
    SIM_PING_PERIOD_TICKS = 25u,
    SIM_TEMPO_MIN_X10 = 600u,
    SIM_TEMPO_MAX_X10 = 2000u,
    SIM_HELLO_PAYLOAD_BYTES = 4u,
    SIM_PING_PAYLOAD_BYTES = 4u,
    SIM_TRACK_PAYLOAD_BYTES = 4u,
    SIM_TRANSPORT_PAYLOAD_BYTES = 6u,
    SIM_MIXER_PAYLOAD_BYTES = 16u,
    SIM_QLINK_PAYLOAD_BYTES = 9u,
    SIM_CMD_BUTTON_BYTES = 2u,
    SIM_CMD_CLIP_BYTES = 2u,
    SIM_CMD_PARAM_BYTES = 3u,
    SIM_CMD_QLINK_BYTES = 2u
};

S61_STATIC_ASSERT(
    SIM_TICK_COUNT >= 10000u,
    "Simulator must run at least 10,000 deterministic ticks");
S61_STATIC_ASSERT(
    (unsigned)SIM_MIXER_PAYLOAD_BYTES <= (unsigned)PROTOCOL_PAYLOAD_BYTES_MAX,
    "Mixer state payload must fit within protocol payload limit");
S61_STATIC_ASSERT(
    (unsigned)SIM_DRAIN_STEPS_MAX >= (unsigned)TRANSPORT_QUEUE_COUNT_MAX,
    "Drain step cap must cover full transport queue capacity");

static const uint64_t SIM_SEED_DEFAULT = 0x5336314D5043ULL;

typedef struct {
    uint64_t state;
} sim_prng_t;

typedef struct {
    bool handshake_done;
    bool is_playing;
    uint16_t tempo_bpm_x10;
    uint8_t track_index_active;
    uint8_t track_volume[SIM_TRACK_COUNT];
    uint8_t track_pan[SIM_TRACK_COUNT];
    uint8_t qlink_value[SIM_QLINK_COUNT];
    uint8_t clip_row_active;
    uint32_t bar_index;
    uint32_t beat_index;
} sim_mpc_state_t;

typedef struct {
    bool handshake_done;
    bool is_playing;
    uint16_t tempo_bpm_x10;
    uint8_t track_index_active;
    uint8_t qlink_value[SIM_QLINK_COUNT];
    uint32_t ping_seq_next;
    uint32_t pong_received_count;
} sim_daemon_state_t;

typedef struct {
    uint64_t ticks_completed_count;
    uint64_t sysex_roundtrip_count;
    uint64_t handshake_count;
    uint64_t ping_pong_count;
    uint64_t state_updates_count;
    uint64_t hid_commands_count;
    uint64_t disconnect_fault_count;
    uint64_t overflow_fault_count;
    uint64_t corrupt_frame_fault_count;
    uint64_t screen_hash_s61;
    uint64_t screen_hash_s49;
} sim_metrics_t;

typedef struct {
    sim_prng_t prng;
    transport_mem_pair_t transport_pair;
    transport_t mpc_side;
    transport_t daemon_side;
    sim_mpc_state_t mpc;
    sim_daemon_state_t daemon;
    sim_metrics_t metrics;
} sim_context_t;

/* Static screen buffers avoid heap allocation and large stack frames. */
static uint16_t g_screen_picture[SCREEN_H][CANVAS_W];
static uint16_t g_screen_shown[SCREEN_H][CANVAS_W];
static unsigned char g_screen_msg_bytes[DISPLAY_MESSAGE_MAX];
static sim_context_t g_sim;

static void sim_prng_init(sim_prng_t *prng, uint64_t seed_value)
{
    s61_assert(prng != NULL);
    s61_assert(seed_value != 0u);
    prng->state = seed_value;
    s61_assert(prng->state != 0u);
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

    s61_assert(prng->state != 0u);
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

static void sim_put_u32_be(uint8_t *target_bytes, uint32_t value)
{
    s61_assert(target_bytes != NULL);
    target_bytes[0] = (uint8_t)((value >> 24u) & 0xFFu);
    target_bytes[1] = (uint8_t)((value >> 16u) & 0xFFu);
    target_bytes[2] = (uint8_t)((value >> 8u) & 0xFFu);
    target_bytes[3] = (uint8_t)(value & 0xFFu);
    s61_assert(target_bytes[3] == (uint8_t)(value & 0xFFu));
}

static uint32_t sim_get_u32_be(const uint8_t *source_bytes)
{
    s61_assert(source_bytes != NULL);
    uint32_t value = ((uint32_t)source_bytes[0] << 24u) |
                     ((uint32_t)source_bytes[1] << 16u) |
                     ((uint32_t)source_bytes[2] << 8u) |
                     (uint32_t)source_bytes[3];
    s61_assert((uint8_t)(value & 0xFFu) == source_bytes[3]);
    return value;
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
    protocol_status_t encode_status = protocol_sysex_encode(
        message->message_type,
        message->payload_bytes,
        message->payload_bytes_len,
        frame_bytes,
        sizeof(frame_bytes),
        &frame_bytes_len);
    s61_assert(encode_status == PROTOCOL_STATUS_OK);
    s61_assert(frame_bytes_len >= PROTOCOL_SYSEX_OVERHEAD_BYTES);
    s61_assert(frame_bytes[0] == PROTOCOL_SYSEX_START);
    s61_assert(frame_bytes[frame_bytes_len - 1u] == PROTOCOL_SYSEX_END);

    for (size_t index = 1u; index + 1u < frame_bytes_len; index++) {
        s61_assert((frame_bytes[index] & 0x80u) == 0u);
    }

    transport_message_t decoded_message;
    size_t decoded_bytes_len = 0u;
    protocol_status_t decode_status = protocol_sysex_decode(
        frame_bytes,
        frame_bytes_len,
        &decoded_message.message_type,
        decoded_message.payload_bytes,
        sizeof(decoded_message.payload_bytes),
        &decoded_bytes_len);
    s61_assert(decode_status == PROTOCOL_STATUS_OK);
    s61_assert(decoded_message.message_type == message->message_type);
    s61_assert(decoded_bytes_len == message->payload_bytes_len);
    if (decoded_bytes_len > 0u) {
        s61_assert(
            memcmp(decoded_message.payload_bytes, message->payload_bytes, decoded_bytes_len) == 0);
    }

    decoded_message.payload_bytes_len = (uint16_t)decoded_bytes_len;
    transport_status_t send_status = transport_send(endpoint, &decoded_message);
    if (send_status == TRANSPORT_STATUS_OK) {
        metrics->sysex_roundtrip_count += 1u;
    }
    return send_status;
}

static void sim_perform_handshake(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(sim->transport_pair.is_open);

    transport_message_t hello_daemon;
    hello_daemon.message_type = MSG_HELLO;
    hello_daemon.payload_bytes_len = SIM_HELLO_PAYLOAD_BYTES;
    hello_daemon.payload_bytes[0] = PROTOCOL_VERSION_V1;
    hello_daemon.payload_bytes[1] = 0x01u;
    hello_daemon.payload_bytes[2] = 0x61u;
    hello_daemon.payload_bytes[3] = 0x00u;

    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->daemon_side, &hello_daemon, &sim->metrics) ==
        TRANSPORT_STATUS_OK);

    transport_message_t received;
    s61_assert(transport_recv(&sim->mpc_side, &received) == TRANSPORT_STATUS_OK);
    s61_assert(received.message_type == MSG_HELLO);
    s61_assert(received.payload_bytes_len == SIM_HELLO_PAYLOAD_BYTES);
    sim->mpc.handshake_done = true;

    transport_message_t hello_mpc;
    hello_mpc.message_type = MSG_HELLO;
    hello_mpc.payload_bytes_len = SIM_HELLO_PAYLOAD_BYTES;
    hello_mpc.payload_bytes[0] = PROTOCOL_VERSION_V1;
    hello_mpc.payload_bytes[1] = 0x02u;
    hello_mpc.payload_bytes[2] = 0x01u;
    hello_mpc.payload_bytes[3] = 0x00u;

    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &hello_mpc, &sim->metrics) ==
        TRANSPORT_STATUS_OK);

    s61_assert(transport_recv(&sim->daemon_side, &received) == TRANSPORT_STATUS_OK);
    s61_assert(received.message_type == MSG_HELLO);
    sim->daemon.handshake_done = true;
    sim->metrics.handshake_count += 1u;
}

static void sim_mpc_emit_state_update(sim_context_t *sim, uint32_t kind_index)
{
    s61_assert(sim != NULL);
    s61_assert(kind_index < 4u);

    transport_message_t message;
    if (kind_index == 0u) {
        uint8_t track = sim->mpc.track_index_active;
        message.message_type = MSG_STATE_TRACK;
        message.payload_bytes_len = SIM_TRACK_PAYLOAD_BYTES;
        message.payload_bytes[0] = track;
        message.payload_bytes[1] = sim->mpc.track_volume[track];
        message.payload_bytes[2] = sim->mpc.track_pan[track];
        message.payload_bytes[3] = (uint8_t)(sim->mpc.is_playing ? 0x01u : 0x00u);
    } else if (kind_index == 1u) {
        message.message_type = MSG_STATE_TRANSPORT;
        message.payload_bytes_len = SIM_TRANSPORT_PAYLOAD_BYTES;
        message.payload_bytes[0] = (uint8_t)(sim->mpc.is_playing ? 1u : 0u);
        message.payload_bytes[1] = (uint8_t)((sim->mpc.tempo_bpm_x10 >> 8u) & 0xFFu);
        message.payload_bytes[2] = (uint8_t)(sim->mpc.tempo_bpm_x10 & 0xFFu);
        message.payload_bytes[3] = (uint8_t)(sim->mpc.bar_index & 0xFFu);
        message.payload_bytes[4] = (uint8_t)(sim->mpc.beat_index & 0x03u);
        message.payload_bytes[5] = 0x01u;
    } else if (kind_index == 2u) {
        message.message_type = MSG_STATE_MIXER;
        message.payload_bytes_len = SIM_MIXER_PAYLOAD_BYTES;
        for (uint32_t idx = 0u; idx < SIM_TRACK_COUNT; idx++) {
            message.payload_bytes[idx] = sim->mpc.track_volume[idx];
            message.payload_bytes[SIM_TRACK_COUNT + idx] = sim->mpc.track_pan[idx];
        }
    } else {
        message.message_type = MSG_STATE_QLINK;
        message.payload_bytes_len = SIM_QLINK_PAYLOAD_BYTES;
        message.payload_bytes[0] = 0u;
        for (uint32_t idx = 0u; idx < SIM_QLINK_COUNT; idx++) {
            message.payload_bytes[1u + idx] = sim->mpc.qlink_value[idx];
        }
    }

    transport_status_t status =
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &message, &sim->metrics);
    s61_assert(status == TRANSPORT_STATUS_OK);
    sim->metrics.state_updates_count += 1u;
}

static void sim_daemon_emit_hid_command(sim_context_t *sim, uint32_t command_index)
{
    s61_assert(sim != NULL);
    s61_assert(command_index < 4u);

    transport_message_t message;
    if (command_index == 0u) {
        message.message_type = MSG_CMD_PRESS_BUTTON;
        message.payload_bytes_len = SIM_CMD_BUTTON_BYTES;
        message.payload_bytes[0] = (uint8_t)sim_prng_range_u32(&sim->prng, 16u);
        message.payload_bytes[1] = (uint8_t)sim_prng_range_u32(&sim->prng, 2u);
    } else if (command_index == 1u) {
        message.message_type = MSG_CMD_LAUNCH_CLIP;
        message.payload_bytes_len = SIM_CMD_CLIP_BYTES;
        message.payload_bytes[0] = (uint8_t)sim_prng_range_u32(&sim->prng, SIM_TRACK_COUNT);
        message.payload_bytes[1] = (uint8_t)sim_prng_range_u32(&sim->prng, SIM_CLIP_ROW_COUNT);
    } else if (command_index == 2u) {
        message.message_type = MSG_CMD_TRACK_PARAM;
        message.payload_bytes_len = SIM_CMD_PARAM_BYTES;
        message.payload_bytes[0] = (uint8_t)sim_prng_range_u32(&sim->prng, SIM_TRACK_COUNT);
        message.payload_bytes[1] = (uint8_t)sim_prng_range_u32(&sim->prng, 2u);
        message.payload_bytes[2] = (uint8_t)sim_prng_range_u32(&sim->prng, 128u);
    } else {
        message.message_type = MSG_CMD_ROTATE_QLINK;
        message.payload_bytes_len = SIM_CMD_QLINK_BYTES;
        message.payload_bytes[0] = (uint8_t)sim_prng_range_u32(&sim->prng, SIM_QLINK_COUNT);
        message.payload_bytes[1] = (uint8_t)(sim_prng_range_u32(&sim->prng, 7u) + 125u);
    }

    transport_status_t status =
        sim_send_with_sysex_roundtrip(&sim->daemon_side, &message, &sim->metrics);
    s61_assert(status == TRANSPORT_STATUS_OK);
    sim->metrics.hid_commands_count += 1u;
}

static void sim_mpc_apply_command(sim_context_t *sim, const transport_message_t *message)
{
    s61_assert(sim != NULL);
    s61_assert(message != NULL);

    if (message->message_type == MSG_PING) {
        s61_assert(message->payload_bytes_len == SIM_PING_PAYLOAD_BYTES);
        transport_message_t pong;
        pong.message_type = MSG_PONG;
        pong.payload_bytes_len = SIM_PING_PAYLOAD_BYTES;
        memcpy(pong.payload_bytes, message->payload_bytes, SIM_PING_PAYLOAD_BYTES);
        s61_assert(
            sim_send_with_sysex_roundtrip(&sim->mpc_side, &pong, &sim->metrics) ==
            TRANSPORT_STATUS_OK);
    } else if (message->message_type == MSG_CMD_PRESS_BUTTON) {
        s61_assert(message->payload_bytes_len == SIM_CMD_BUTTON_BYTES);
        if (message->payload_bytes[0] == 0u && message->payload_bytes[1] == 1u) {
            sim->mpc.is_playing = !sim->mpc.is_playing;
        }
    } else if (message->message_type == MSG_CMD_LAUNCH_CLIP) {
        s61_assert(message->payload_bytes_len == SIM_CMD_CLIP_BYTES);
        s61_assert(message->payload_bytes[0] < SIM_TRACK_COUNT);
        s61_assert(message->payload_bytes[1] < SIM_CLIP_ROW_COUNT);
        sim->mpc.track_index_active = message->payload_bytes[0];
        sim->mpc.clip_row_active = message->payload_bytes[1];
    } else if (message->message_type == MSG_CMD_TRACK_PARAM) {
        s61_assert(message->payload_bytes_len == SIM_CMD_PARAM_BYTES);
        uint8_t track = message->payload_bytes[0];
        uint8_t param_id = message->payload_bytes[1];
        uint8_t value = message->payload_bytes[2];
        s61_assert(track < SIM_TRACK_COUNT);
        s61_assert(value <= 127u);
        if (param_id == 0u) {
            sim->mpc.track_volume[track] = value;
        } else {
            sim->mpc.track_pan[track] = value;
        }
    } else if (message->message_type == MSG_CMD_ROTATE_QLINK) {
        s61_assert(message->payload_bytes_len == SIM_CMD_QLINK_BYTES);
        uint8_t qlink = message->payload_bytes[0];
        int32_t delta = (int32_t)message->payload_bytes[1] - 128;
        s61_assert(qlink < SIM_QLINK_COUNT);
        int32_t updated = (int32_t)sim->mpc.qlink_value[qlink] + delta;
        if (updated < 0) {
            updated = 0;
        } else if (updated > 127) {
            updated = 127;
        }
        sim->mpc.qlink_value[qlink] = (uint8_t)updated;
    } else {
        s61_assert(false);
    }
}

static void sim_daemon_apply_state(sim_context_t *sim, const transport_message_t *message)
{
    s61_assert(sim != NULL);
    s61_assert(message != NULL);

    if (message->message_type == MSG_PONG) {
        s61_assert(message->payload_bytes_len == SIM_PING_PAYLOAD_BYTES);
        uint32_t seq = sim_get_u32_be(message->payload_bytes);
        s61_assert(seq < sim->daemon.ping_seq_next);
        sim->daemon.pong_received_count += 1u;
        sim->metrics.ping_pong_count += 1u;
    } else if (message->message_type == MSG_STATE_TRACK) {
        s61_assert(message->payload_bytes_len == SIM_TRACK_PAYLOAD_BYTES);
        s61_assert(message->payload_bytes[0] < SIM_TRACK_COUNT);
        sim->daemon.track_index_active = message->payload_bytes[0];
    } else if (message->message_type == MSG_STATE_TRANSPORT) {
        s61_assert(message->payload_bytes_len == SIM_TRANSPORT_PAYLOAD_BYTES);
        sim->daemon.is_playing = (message->payload_bytes[0] != 0u);
        uint16_t tempo = (uint16_t)(((uint16_t)message->payload_bytes[1] << 8u) |
                                    (uint16_t)message->payload_bytes[2]);
        s61_assert(tempo >= SIM_TEMPO_MIN_X10);
        s61_assert(tempo <= SIM_TEMPO_MAX_X10);
        sim->daemon.tempo_bpm_x10 = tempo;
    } else if (message->message_type == MSG_STATE_MIXER) {
        s61_assert(message->payload_bytes_len == SIM_MIXER_PAYLOAD_BYTES);
    } else if (message->message_type == MSG_STATE_QLINK) {
        s61_assert(message->payload_bytes_len == SIM_QLINK_PAYLOAD_BYTES);
        for (uint32_t idx = 0u; idx < SIM_QLINK_COUNT; idx++) {
            s61_assert(message->payload_bytes[1u + idx] <= 127u);
            sim->daemon.qlink_value[idx] = message->payload_bytes[1u + idx];
        }
    } else {
        s61_assert(false);
    }
}

static void sim_drain_both_endpoints(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(sim->transport_pair.is_open);

    transport_message_t incoming;
    for (uint32_t step = 0u; step < SIM_DRAIN_STEPS_MAX; step++) {
        transport_status_t status = transport_recv(&sim->mpc_side, &incoming);
        if (status == TRANSPORT_STATUS_EMPTY) {
            break;
        }
        s61_assert(status == TRANSPORT_STATUS_OK);
        sim_mpc_apply_command(sim, &incoming);
    }

    for (uint32_t step = 0u; step < SIM_DRAIN_STEPS_MAX; step++) {
        transport_status_t status = transport_recv(&sim->daemon_side, &incoming);
        if (status == TRANSPORT_STATUS_EMPTY) {
            break;
        }
        s61_assert(status == TRANSPORT_STATUS_OK);
        sim_daemon_apply_state(sim, &incoming);
    }
}

static void sim_inject_corrupt_sysex(sim_context_t *sim)
{
    s61_assert(sim != NULL);

    uint8_t payload_bytes[8] = {0x01u, 0x82u, 0x44u, 0xFFu, 0x00u, 0x7Fu, 0x80u, 0x55u};
    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;
    protocol_status_t enc_status = protocol_sysex_encode(
        MSG_STATE_TRACK,
        payload_bytes,
        sizeof(payload_bytes),
        frame_bytes,
        sizeof(frame_bytes),
        &frame_bytes_len);
    s61_assert(enc_status == PROTOCOL_STATUS_OK);
    s61_assert(frame_bytes_len > PROTOCOL_SYSEX_OVERHEAD_BYTES);

    uint32_t mode = sim_prng_range_u32(&sim->prng, SIM_FAULT_CORRUPT_MODES);
    protocol_status_t expected_status = PROTOCOL_STATUS_ERR_BAD_HEADER;

    if (mode == 0u) {
        frame_bytes_len = 5u;
        expected_status = PROTOCOL_STATUS_ERR_TOO_SHORT;
    } else if (mode == 1u) {
        frame_bytes[0] = 0x00u;
        expected_status = PROTOCOL_STATUS_ERR_BAD_HEADER;
    } else if (mode == 2u) {
        frame_bytes[frame_bytes_len - 1u] = 0x00u;
        expected_status = PROTOCOL_STATUS_ERR_BAD_HEADER;
    } else if (mode == 3u) {
        frame_bytes[5] = 0x02u;
        expected_status = PROTOCOL_STATUS_ERR_BAD_VERSION;
    } else if (mode == 4u) {
        frame_bytes[7] = (uint8_t)(frame_bytes[7] | 0x80u);
        expected_status = PROTOCOL_STATUS_ERR_BAD_DATA_BYTE;
    } else {
        frame_bytes[6] = 0x80u;
        expected_status = PROTOCOL_STATUS_ERR_BAD_TYPE;
    }

    uint8_t decoded_type = 0u;
    uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t decoded_bytes_len = 0u;
    protocol_status_t dec_status = protocol_sysex_decode(
        frame_bytes,
        frame_bytes_len,
        &decoded_type,
        decoded_payload,
        sizeof(decoded_payload),
        &decoded_bytes_len);
    s61_assert(dec_status == expected_status);
    sim->metrics.corrupt_frame_fault_count += 1u;
}

static void sim_inject_queue_overflow(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    sim_drain_both_endpoints(sim);
    s61_assert(sim->transport_pair.channel_a_to_b.item_count == 0u);

    transport_message_t fill_msg;
    fill_msg.message_type = MSG_STATE_MIXER;
    fill_msg.payload_bytes_len = SIM_MIXER_PAYLOAD_BYTES;

    for (uint32_t seq = 0u; seq < TRANSPORT_QUEUE_COUNT_MAX; seq++) {
        memset(fill_msg.payload_bytes, (int)(seq & 0x7Fu), SIM_MIXER_PAYLOAD_BYTES);
        s61_assert(
            sim_send_with_sysex_roundtrip(&sim->mpc_side, &fill_msg, &sim->metrics) ==
            TRANSPORT_STATUS_OK);
    }

    memset(fill_msg.payload_bytes, 0x7Fu, SIM_MIXER_PAYLOAD_BYTES);
    s61_assert(
        sim_send_with_sysex_roundtrip(&sim->mpc_side, &fill_msg, &sim->metrics) ==
        TRANSPORT_STATUS_ERR_OVERFLOW);

    transport_message_t drained;
    for (uint32_t seq = 0u; seq < TRANSPORT_QUEUE_COUNT_MAX; seq++) {
        s61_assert(transport_recv(&sim->daemon_side, &drained) == TRANSPORT_STATUS_OK);
        s61_assert(drained.message_type == MSG_STATE_MIXER);
        s61_assert(drained.payload_bytes[0] == (uint8_t)(seq & 0x7Fu));
    }

    s61_assert(transport_recv(&sim->daemon_side, &drained) == TRANSPORT_STATUS_EMPTY);
    sim->metrics.overflow_fault_count += 1u;
}

static void sim_inject_disconnect_and_reinit(sim_context_t *sim)
{
    s61_assert(sim != NULL);
    s61_assert(sim->transport_pair.is_open);

    transport_close(&sim->mpc_side);
    s61_assert(!sim->transport_pair.is_open);

    transport_message_t probe;
    probe.message_type = MSG_PING;
    probe.payload_bytes_len = SIM_PING_PAYLOAD_BYTES;
    sim_put_u32_be(probe.payload_bytes, 0xDEADBEEFu);

    s61_assert(transport_send(&sim->mpc_side, &probe) == TRANSPORT_STATUS_DISCONNECTED);
    s61_assert(transport_recv(&sim->daemon_side, &probe) == TRANSPORT_STATUS_DISCONNECTED);

    s61_assert(transport_init(&sim->mpc_side, NULL) == TRANSPORT_STATUS_OK);
    s61_assert(sim->transport_pair.is_open);

    sim->mpc.handshake_done = false;
    sim->daemon.handshake_done = false;
    sim_perform_handshake(sim);
    sim->metrics.disconnect_fault_count += 1u;
}

static void sim_run_tick(sim_context_t *sim, uint32_t tick_index)
{
    s61_assert(sim != NULL);
    s61_assert(tick_index < SIM_TICK_COUNT);
    s61_assert(sim->mpc.handshake_done);
    s61_assert(sim->daemon.handshake_done);

    if ((tick_index % SIM_PING_PERIOD_TICKS) == 0u) {
        transport_message_t ping;
        ping.message_type = MSG_PING;
        ping.payload_bytes_len = SIM_PING_PAYLOAD_BYTES;
        sim_put_u32_be(ping.payload_bytes, sim->daemon.ping_seq_next);
        sim->daemon.ping_seq_next += 1u;
        s61_assert(
            sim_send_with_sysex_roundtrip(&sim->daemon_side, &ping, &sim->metrics) ==
            TRANSPORT_STATUS_OK);
    }

    uint32_t command_index = sim_prng_range_u32(&sim->prng, 4u);
    sim_daemon_emit_hid_command(sim, command_index);

    if (sim->mpc.is_playing) {
        sim->mpc.beat_index = (sim->mpc.beat_index + 1u) % 4u;
        if (sim->mpc.beat_index == 0u) {
            sim->mpc.bar_index += 1u;
        }
    }

    uint32_t state_kind = sim_prng_range_u32(&sim->prng, 4u);
    sim_mpc_emit_state_update(sim, state_kind);
    sim_drain_both_endpoints(sim);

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

static void sim_set_slot_text(unsigned slot, const char *text)
{
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL);
    size_t text_bytes_len = strlen(text);
    s61_assert(text_bytes_len <= SLOT_SIZE);
    (void)screens_set(slot, text, (unsigned)text_bytes_len);
}

static void sim_populate_screen_slots(const sim_mpc_state_t *mpc)
{
    s61_assert(mpc != NULL);
    s61_assert(mpc->track_index_active < SIM_TRACK_COUNT);

    sim_set_slot_text(S_PAGE, "mixer");
    sim_set_slot_text(S_FIRST_TRACK, "1");
    sim_set_slot_text(S_NUMBER, "1");
    sim_set_slot_text(S_NAME, "Drums");
    sim_set_slot_text(S_COLOR, "36b2ff");
    sim_set_slot_text(S_TYPE, "Drum");
    sim_set_slot_text(S_POSITION, "001 1 00");
    sim_set_slot_text(S_PLAYING, mpc->is_playing ? "1" : "0");
    sim_set_slot_text(S_TEMPO, "120.0");
    sim_set_slot_text(S_KNOB_ROW, "0");
    sim_set_slot_text(S_ENCODER, "1");
    sim_set_slot_text(S_TOUCH, "1");

    for (unsigned col = 0u; col < SIM_TRACK_COUNT; col++) {
        char name_buf[16];
        char level_buf[16];
        int name_len = snprintf(name_buf, sizeof(name_buf), "Trk %u", col + 1u);
        int level_len = snprintf(
            level_buf,
            sizeof(level_buf),
            "%u",
            (unsigned)mpc->track_volume[col] * 7u);
        s61_assert(name_len > 0);
        s61_assert(level_len > 0);

        sim_set_slot_text(S_TRACK_NAME + col, name_buf);
        sim_set_slot_text(S_TRACK_COLOR + col, "d31145");
        sim_set_slot_text(
            S_TRACK_FLAGS + col,
            col == mpc->track_index_active ? "c" : "");
        sim_set_slot_text(S_TRACK_LEVEL + col, level_buf);
        sim_set_slot_text(S_TRACK_VOLUME + col, "-3.0 dB");
    }
}

static uint64_t sim_verify_model_screens(const char *model_name, const sim_mpc_state_t *mpc)
{
    s61_assert(model_name != NULL);
    s61_assert(mpc != NULL);

    screens_model(model_name);
    sim_populate_screen_slots(mpc);
    screens_redraw_all();

    memset(g_screen_picture, 0, sizeof(g_screen_picture));
    memset(g_screen_shown, 0, sizeof(g_screen_shown));

    s61_assert(screens_draw(g_screen_picture) == 1);
    s61_assert(screens_draw(g_screen_picture) == 0);

    for (int screen_index = 0; screen_index < (int)SIM_SCREEN_COUNT; screen_index++) {
        int full_bytes_len =
            screens_encode(g_screen_msg_bytes, screen_index, g_screen_picture, NULL);
        s61_assert(full_bytes_len > 16);
        s61_assert(full_bytes_len <= DISPLAY_MESSAGE_MAX);

        memcpy(g_screen_shown, g_screen_picture, sizeof(g_screen_shown));
        int delta_bytes_len = screens_encode(
            g_screen_msg_bytes,
            screen_index,
            g_screen_picture,
            g_screen_shown);
        s61_assert(delta_bytes_len == 0);
    }

    uint64_t first_hash = sim_hash_bytes(g_screen_picture, sizeof(g_screen_picture));

    /* Render a second time from scratch to prove byte-for-byte determinism. */
    memset(g_screen_shown, 0, sizeof(g_screen_shown));
    screens_redraw_all();
    s61_assert(screens_draw(g_screen_shown) == 1);
    s61_assert(memcmp(g_screen_picture, g_screen_shown, sizeof(g_screen_picture)) == 0);

    return first_hash;
}

static void sim_init(sim_context_t *sim, uint64_t seed_value)
{
    s61_assert(sim != NULL);
    s61_assert(seed_value != 0u);

    memset(sim, 0, sizeof(*sim));
    sim_prng_init(&sim->prng, seed_value);
    transport_mem_pair_init(&sim->transport_pair, &sim->mpc_side, &sim->daemon_side);

    sim->mpc.tempo_bpm_x10 = 1200u;
    sim->daemon.tempo_bpm_x10 = 1200u;
    for (uint32_t idx = 0u; idx < SIM_TRACK_COUNT; idx++) {
        sim->mpc.track_volume[idx] = 100u;
        sim->mpc.track_pan[idx] = 64u;
    }
    for (uint32_t idx = 0u; idx < SIM_QLINK_COUNT; idx++) {
        sim->mpc.qlink_value[idx] = 64u;
        sim->daemon.qlink_value[idx] = 64u;
    }

    sim_perform_handshake(sim);
    s61_assert(sim->mpc.handshake_done);
    s61_assert(sim->daemon.handshake_done);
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

    sim_drain_both_endpoints(&g_sim);
    g_sim.metrics.screen_hash_s61 = sim_verify_model_screens("S61", &g_sim.mpc);
    g_sim.metrics.screen_hash_s49 = sim_verify_model_screens("S49", &g_sim.mpc);
    s61_assert(g_sim.metrics.screen_hash_s61 != g_sim.metrics.screen_hash_s49);

    s61_assert(g_sim.metrics.ticks_completed_count == SIM_TICK_COUNT);
    s61_assert(g_sim.metrics.sysex_roundtrip_count > SIM_TICK_COUNT * 2u);
    s61_assert(g_sim.metrics.handshake_count >= 5u);
    s61_assert(g_sim.metrics.ping_pong_count == SIM_TICK_COUNT / SIM_PING_PERIOD_TICKS);
    s61_assert(g_sim.metrics.disconnect_fault_count >= 4u);
    s61_assert(g_sim.metrics.overflow_fault_count >= 9u);
    s61_assert(g_sim.metrics.corrupt_frame_fault_count >= 100u);

    clock_t end_ticks = clock();
    double elapsed_ms = ((double)(end_ticks - start_ticks) * 1000.0) / (double)CLOCKS_PER_SEC;

    (void)printf(
        "test_sim: PASS seed=0x%016llx ticks=%llu sysex_rt=%llu "
        "handshakes=%llu pings=%llu faults(disc=%llu,ovf=%llu,corrupt=%llu) "
        "screens(S61=0x%016llx,S49=0x%016llx) elapsed_ms=%.2f\n",
        (unsigned long long)seed_value,
        (unsigned long long)g_sim.metrics.ticks_completed_count,
        (unsigned long long)g_sim.metrics.sysex_roundtrip_count,
        (unsigned long long)g_sim.metrics.handshake_count,
        (unsigned long long)g_sim.metrics.ping_pong_count,
        (unsigned long long)g_sim.metrics.disconnect_fault_count,
        (unsigned long long)g_sim.metrics.overflow_fault_count,
        (unsigned long long)g_sim.metrics.corrupt_frame_fault_count,
        (unsigned long long)g_sim.metrics.screen_hash_s61,
        (unsigned long long)g_sim.metrics.screen_hash_s49,
        elapsed_ms);
    return 0;
}
