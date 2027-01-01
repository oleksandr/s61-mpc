#include <stdio.h>
#include <string.h>

#include "protocol.h"
#include "s61_assert.h"

static void test_empty_payload_wire_format(void)
{
    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;

    protocol_status_t encode_status = protocol_sysex_encode(
        MSG_HELLO,
        NULL,
        0u,
        frame_bytes,
        sizeof(frame_bytes),
        &frame_bytes_len);
    s61_assert(encode_status == PROTOCOL_STATUS_OK);
    s61_assert(frame_bytes_len == 8u);

    const uint8_t expected_bytes[8] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_HELLO, 0xF7u
    };
    s61_assert(memcmp(frame_bytes, expected_bytes, sizeof(expected_bytes)) == 0);

    uint8_t decoded_type = 0u;
    uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t decoded_bytes_len = 99u;
    protocol_status_t decode_status = protocol_sysex_decode(
        frame_bytes,
        frame_bytes_len,
        &decoded_type,
        decoded_payload,
        sizeof(decoded_payload),
        &decoded_bytes_len);
    s61_assert(decode_status == PROTOCOL_STATUS_OK);
    s61_assert(decoded_type == MSG_HELLO);
    s61_assert(decoded_bytes_len == 0u);
}

static void test_exact_7bit_wire_vector(void)
{
    /*
     * 8-byte payload: 1 full group of 7 bytes + 1 tail group of 1 byte.
     * Group 0: 0x80, 0x01, 0xFF, 0x7F, 0x81, 0x00, 0xFE
     *   high bits at indices 0, 2, 4, 6 -> flags = 0x01|0x04|0x10|0x40 = 0x55
     *   data bytes: 0x00, 0x01, 0x7F, 0x7F, 0x01, 0x00, 0x7E
     * Group 1: 0xA5
     *   high bit at index 0 -> flags = 0x01, data = 0x25
     */
    const uint8_t raw_payload[8] = {
        0x80u, 0x01u, 0xFFu, 0x7Fu, 0x81u, 0x00u, 0xFEu, 0xA5u
    };
    const uint8_t expected_frame[18] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_STATE_TRACK,
        0x55u, 0x00u, 0x01u, 0x7Fu, 0x7Fu, 0x01u, 0x00u, 0x7Eu,
        0x01u, 0x25u,
        0xF7u
    };

    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;
    protocol_status_t encode_status = protocol_sysex_encode(
        MSG_STATE_TRACK,
        raw_payload,
        sizeof(raw_payload),
        frame_bytes,
        sizeof(frame_bytes),
        &frame_bytes_len);
    s61_assert(encode_status == PROTOCOL_STATUS_OK);
    s61_assert(frame_bytes_len == sizeof(expected_frame));
    s61_assert(memcmp(frame_bytes, expected_frame, sizeof(expected_frame)) == 0);

    uint8_t decoded_type = 0u;
    uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t decoded_bytes_len = 0u;
    protocol_status_t decode_status = protocol_sysex_decode(
        frame_bytes,
        frame_bytes_len,
        &decoded_type,
        decoded_payload,
        sizeof(decoded_payload),
        &decoded_bytes_len);
    s61_assert(decode_status == PROTOCOL_STATUS_OK);
    s61_assert(decoded_type == MSG_STATE_TRACK);
    s61_assert(decoded_bytes_len == sizeof(raw_payload));
    s61_assert(memcmp(decoded_payload, raw_payload, sizeof(raw_payload)) == 0);
}

static void assert_roundtrip_payload(uint8_t message_type, const uint8_t *payload, size_t len)
{
    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;

    protocol_status_t encode_status = protocol_sysex_encode(
        message_type,
        payload,
        len,
        frame_bytes,
        sizeof(frame_bytes),
        &frame_bytes_len);
    s61_assert(encode_status == PROTOCOL_STATUS_OK);
    s61_assert(frame_bytes_len == PROTOCOL_SYSEX_OVERHEAD_BYTES + protocol_packed_bytes_len(len));

    for (size_t byte_index = 1u; byte_index + 1u < frame_bytes_len; byte_index++) {
        s61_assert((frame_bytes[byte_index] & 0x80u) == 0u);
    }

    uint8_t decoded_type = 0u;
    uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t decoded_bytes_len = 0u;
    protocol_status_t decode_status = protocol_sysex_decode(
        frame_bytes,
        frame_bytes_len,
        &decoded_type,
        decoded_payload,
        sizeof(decoded_payload),
        &decoded_bytes_len);
    s61_assert(decode_status == PROTOCOL_STATUS_OK);
    s61_assert(decoded_type == message_type);
    s61_assert(decoded_bytes_len == len);
    if (len > 0u) {
        s61_assert(memcmp(decoded_payload, payload, len) == 0);
    }
}

static void test_small_and_max_payloads(void)
{
    uint8_t payload[PROTOCOL_PAYLOAD_BYTES_MAX];

    for (size_t payload_len = 1u; payload_len <= 15u; payload_len++) {
        for (size_t byte_index = 0u; byte_index < payload_len; byte_index++) {
            payload[byte_index] = (uint8_t)((byte_index * 37u + payload_len * 13u) & 0xFFu);
        }
        assert_roundtrip_payload((uint8_t)(MSG_HELLO + (payload_len % 16u)), payload, payload_len);
    }

    for (size_t byte_index = 0u; byte_index < 256u; byte_index++) {
        payload[byte_index] = (uint8_t)byte_index;
    }
    assert_roundtrip_payload(MSG_STATE_LIST, payload, 256u);

    for (size_t byte_index = 0u; byte_index < PROTOCOL_PAYLOAD_BYTES_MAX; byte_index++) {
        payload[byte_index] = (uint8_t)((byte_index * 3u + 0xA0u) & 0xFFu);
    }
    s61_assert(protocol_packed_bytes_len(PROTOCOL_PAYLOAD_BYTES_MAX) == PROTOCOL_PACKED_BYTES_MAX);
    assert_roundtrip_payload(MSG_STATE_SONG, payload, PROTOCOL_PAYLOAD_BYTES_MAX);
}

static void test_all_message_types(void)
{
    const uint8_t types[] = {
        0x00u, MSG_HELLO, MSG_PING, MSG_PONG, MSG_STATE_TRACK, MSG_STATE_TRANSPORT,
        MSG_STATE_MIXER, MSG_STATE_QLINK, MSG_CMD_TRACK_PARAM, MSG_CMD_LAUNCH_CLIP,
        MSG_CMD_PRESS_BUTTON, MSG_CMD_ROTATE_QLINK, MSG_SETUP_OPTION_SET,
        MSG_SETUP_OPTIONS_SYNC, MSG_STATE_FX_SLOT, MSG_STATE_FX_PRESETS, MSG_STATE_LIST,
        MSG_STATE_SOUND_KNOB, MSG_STATE_TIMELINE, MSG_STATE_NOTE, MSG_STATE_SEQUENCE,
        MSG_STATE_SONG, 0x7Fu
    };
    const uint8_t sample[3] = {0x00u, 0x80u, 0xFFu};

    for (size_t index = 0u; index < sizeof(types); index++) {
        assert_roundtrip_payload(types[index], sample, sizeof(sample));
    }
}

static void test_encode_negative_cases(void)
{
    uint8_t payload[PROTOCOL_PAYLOAD_BYTES_MAX + 1u];
    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;
    memset(payload, 0x5Au, sizeof(payload));

    s61_assert(
        protocol_sysex_encode(0x80u, payload, 1u, frame_bytes, sizeof(frame_bytes),
            &frame_bytes_len) == PROTOCOL_STATUS_ERR_BAD_TYPE);
    s61_assert(
        protocol_sysex_encode(0xFFu, payload, 1u, frame_bytes, sizeof(frame_bytes),
            &frame_bytes_len) == PROTOCOL_STATUS_ERR_BAD_TYPE);
    s61_assert(
        protocol_sysex_encode(MSG_PING, payload, PROTOCOL_PAYLOAD_BYTES_MAX + 1u,
            frame_bytes, sizeof(frame_bytes), &frame_bytes_len) == PROTOCOL_STATUS_ERR_TOO_LONG);
    s61_assert(
        protocol_sysex_encode(MSG_PING, NULL, 0u, frame_bytes, 7u, &frame_bytes_len) ==
        PROTOCOL_STATUS_ERR_TOO_LONG);
    s61_assert(
        protocol_sysex_encode(MSG_PING, payload, 7u, frame_bytes, 15u, &frame_bytes_len) ==
        PROTOCOL_STATUS_ERR_TOO_LONG);
}

static void test_decode_header_and_length_errors(void)
{
    uint8_t valid_frame[10] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_PING, 0x01u, 0x2Au, 0xF7u
    };
    uint8_t decoded_type = 0u;
    uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t decoded_bytes_len = 0u;

    s61_assert(
        protocol_sysex_decode(valid_frame, 0u, &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_TOO_SHORT);
    s61_assert(
        protocol_sysex_decode(valid_frame, 7u, &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_TOO_SHORT);

    uint8_t oversize[PROTOCOL_SYSEX_BYTES_MAX + 1u];
    memset(oversize, 0x00u, sizeof(oversize));
    s61_assert(
        protocol_sysex_decode(oversize, sizeof(oversize), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_TOO_LONG);

    const size_t header_positions[6] = {0u, 1u, 2u, 3u, 4u, 9u};
    for (size_t idx = 0u; idx < 6u; idx++) {
        uint8_t bad_frame[10];
        memcpy(bad_frame, valid_frame, sizeof(bad_frame));
        bad_frame[header_positions[idx]] ^= 0x01u;
        s61_assert(
            protocol_sysex_decode(bad_frame, sizeof(bad_frame), &decoded_type, decoded_payload,
                sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_BAD_HEADER);
    }

    uint8_t bad_ver[10];
    memcpy(bad_ver, valid_frame, sizeof(bad_ver));
    bad_ver[5] = 0x02u;
    s61_assert(
        protocol_sysex_decode(bad_ver, sizeof(bad_ver), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_BAD_VERSION);

    uint8_t bad_type[10];
    memcpy(bad_type, valid_frame, sizeof(bad_type));
    bad_type[6] = 0x80u;
    s61_assert(
        protocol_sysex_decode(bad_type, sizeof(bad_type), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_BAD_TYPE);
}

static void test_decode_data_and_capacity_errors(void)
{
    uint8_t decoded_type = 0u;
    uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t decoded_bytes_len = 0u;

    /* High bit set in flags byte. */
    const uint8_t bad_flags[10] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_PING, 0x80u, 0x01u, 0xF7u
    };
    s61_assert(
        protocol_sysex_decode(bad_flags, sizeof(bad_flags), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_BAD_DATA_BYTE);

    /* High bit set in data byte. */
    const uint8_t bad_data[10] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_PING, 0x00u, 0x80u, 0xF7u
    };
    s61_assert(
        protocol_sysex_decode(bad_data, sizeof(bad_data), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_BAD_DATA_BYTE);

    /* Unused flag bit set for 1-byte group (bit 1 set when group len is 1). */
    const uint8_t unused_flag[10] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_PING, 0x02u, 0x01u, 0xF7u
    };
    s61_assert(
        protocol_sysex_decode(unused_flag, sizeof(unused_flag), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_BAD_DATA_BYTE);

    /* Truncated trailing group (lone flags byte, packed_len == 1). */
    const uint8_t lone_flags[9] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_PING, 0x00u, 0xF7u
    };
    s61_assert(
        protocol_sysex_decode(lone_flags, sizeof(lone_flags), &decoded_type, decoded_payload,
            sizeof(decoded_payload), &decoded_bytes_len) == PROTOCOL_STATUS_ERR_TOO_SHORT);

    /* Output payload buffer too small for valid 1-byte payload. */
    const uint8_t valid_one[10] = {
        0xF0u, 0x7Du, 0x53u, 0x36u, 0x31u, 0x01u, MSG_PING, 0x01u, 0x2Au, 0xF7u
    };
    s61_assert(
        protocol_sysex_decode(valid_one, sizeof(valid_one), &decoded_type, decoded_payload,
            0u, &decoded_bytes_len) == PROTOCOL_STATUS_ERR_TOO_LONG);
}

static void assert_pack_unpack_roundtrip(const uint8_t *payload, size_t len)
{
    uint8_t packed[PROTOCOL_PACKED_BYTES_MAX];
    size_t packed_len = protocol_pack_7bit(payload, len, packed, sizeof(packed));
    s61_assert(packed_len == protocol_packed_bytes_len(len));

    for (size_t idx = 0u; idx < packed_len; idx++) {
        s61_assert((packed[idx] & 0x80u) == 0u);
    }

    uint8_t unpacked[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t unpacked_len = 999u;
    protocol_status_t status = protocol_unpack_7bit(
        packed,
        packed_len,
        unpacked,
        sizeof(unpacked),
        &unpacked_len);
    s61_assert(status == PROTOCOL_STATUS_OK);
    s61_assert(unpacked_len == len);
    if (len > 0u) {
        s61_assert(memcmp(unpacked, payload, len) == 0);
    }
}

static void test_pack_unpack_7bit_roundtrips(void)
{
    /* Empty payload (0 bytes), including NULL input pointers. */
    uint8_t packed[PROTOCOL_PACKED_BYTES_MAX];
    uint8_t unpacked[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t unpacked_len = 42u;
    s61_assert(protocol_pack_7bit(NULL, 0u, packed, sizeof(packed)) == 0u);
    s61_assert(
        protocol_unpack_7bit(NULL, 0u, unpacked, sizeof(unpacked), &unpacked_len) ==
        PROTOCOL_STATUS_OK);
    s61_assert(unpacked_len == 0u);

    /* 1 byte, 7 bytes, 8 bytes. */
    const uint8_t one_byte[1] = {0xA5u};
    assert_pack_unpack_roundtrip(one_byte, sizeof(one_byte));

    const uint8_t seven_bytes[7] = {0x80u, 0x01u, 0xFFu, 0x7Fu, 0x81u, 0x00u, 0xFEu};
    assert_pack_unpack_roundtrip(seven_bytes, sizeof(seven_bytes));

    const uint8_t eight_bytes[8] = {0x80u, 0x01u, 0xFFu, 0x7Fu, 0x81u, 0x00u, 0xFEu, 0xA5u};
    assert_pack_unpack_roundtrip(eight_bytes, sizeof(eight_bytes));

    /* All high-bit bytes 0x80..0xFF (128 bytes). */
    uint8_t high_bytes[128];
    for (size_t idx = 0u; idx < sizeof(high_bytes); idx++) {
        high_bytes[idx] = (uint8_t)(0x80u + idx);
    }
    assert_pack_unpack_roundtrip(high_bytes, sizeof(high_bytes));

    /* Max 512-byte payload. */
    uint8_t max_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    for (size_t idx = 0u; idx < sizeof(max_payload); idx++) {
        max_payload[idx] = (uint8_t)((idx * 5u + 0x80u) & 0xFFu);
    }
    assert_pack_unpack_roundtrip(max_payload, sizeof(max_payload));
}

static void test_cc_framing_and_checksum(void)
{
    s61_assert(PROTOCOL_CC_FRAME_START == 114u);
    s61_assert(PROTOCOL_CC_FRAME_DATA == 115u);
    s61_assert(PROTOCOL_CC_FRAME_END == 116u);
    s61_assert(PROTOCOL_CC_CHANNEL == 0u);

    /* Empty packed payload: checksum equals message_type. */
    s61_assert(protocol_cc_checksum(MSG_HELLO, NULL, 0u) == MSG_HELLO);
    s61_assert(protocol_cc_checksum(0x00u, NULL, 0u) == 0x00u);
    s61_assert(protocol_cc_checksum(0x7Fu, NULL, 0u) == 0x7Fu);

    /* Known 8-byte payload vector: verify XOR checksum matches packed SysEx slice. */
    const uint8_t raw_payload[8] = {
        0x80u, 0x01u, 0xFFu, 0x7Fu, 0x81u, 0x00u, 0xFEu, 0xA5u
    };
    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    size_t frame_bytes_len = 0u;
    s61_assert(
        protocol_sysex_encode(
            MSG_CMD_PRESS_BUTTON,
            raw_payload,
            sizeof(raw_payload),
            frame_bytes,
            sizeof(frame_bytes),
            &frame_bytes_len) == PROTOCOL_STATUS_OK);

    const uint8_t *packed_slice = frame_bytes + PROTOCOL_SYSEX_HEADER_BYTES;
    size_t packed_len = frame_bytes_len - PROTOCOL_SYSEX_OVERHEAD_BYTES;
    s61_assert(packed_len == 10u);

    uint8_t expected_xor = MSG_CMD_PRESS_BUTTON;
    for (size_t idx = 0u; idx < packed_len; idx++) {
        expected_xor = (uint8_t)(expected_xor ^ packed_slice[idx]);
    }
    expected_xor = (uint8_t)(expected_xor & 0x7Fu);

    uint8_t actual_xor = protocol_cc_checksum(MSG_CMD_PRESS_BUTTON, packed_slice, packed_len);
    s61_assert(actual_xor == expected_xor);
    s61_assert(actual_xor <= 0x7Fu);

    /* Max 586 packed bytes checksum stays within 0..127. */
    uint8_t max_packed[PROTOCOL_PACKED_BYTES_MAX];
    for (size_t idx = 0u; idx < sizeof(max_packed); idx++) {
        max_packed[idx] = (uint8_t)(idx & 0x7Fu);
    }
    uint8_t max_xor = protocol_cc_checksum(MSG_STATE_SONG, max_packed, sizeof(max_packed));
    s61_assert(max_xor <= 0x7Fu);
}

int main(void)
{
    test_empty_payload_wire_format();
    test_exact_7bit_wire_vector();
    test_small_and_max_payloads();
    test_all_message_types();
    test_encode_negative_cases();
    test_decode_header_and_length_errors();
    test_decode_data_and_capacity_errors();
    test_pack_unpack_7bit_roundtrips();
    test_cc_framing_and_checksum();
    (void)printf("PASS  test_protocol (all 9 suites)\n");
    return 0;
}
