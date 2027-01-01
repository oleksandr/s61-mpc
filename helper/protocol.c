#include "protocol.h"
#include "s61_assert.h"

S61_STATIC_ASSERT(
    PROTOCOL_SYSEX_HEADER_BYTES + PROTOCOL_SYSEX_FOOTER_BYTES == PROTOCOL_SYSEX_OVERHEAD_BYTES,
    "SysEx overhead must equal header plus footer bytes");
S61_STATIC_ASSERT(
    PROTOCOL_PAYLOAD_BYTES_MAX == 512u,
    "Max payload must be 512 bytes");
S61_STATIC_ASSERT(
    PROTOCOL_PACKED_BYTES_MAX == 586u,
    "Max 7-bit packed payload for 512 raw bytes must be 586 bytes");
S61_STATIC_ASSERT(
    PROTOCOL_SYSEX_BYTES_MAX == PROTOCOL_SYSEX_OVERHEAD_BYTES + PROTOCOL_PACKED_BYTES_MAX,
    "Max SysEx frame must equal overhead plus max packed bytes");
S61_STATIC_ASSERT(
    PROTOCOL_CC_FRAME_START <= 0x7Fu &&
    PROTOCOL_CC_FRAME_DATA <= 0x7Fu &&
    PROTOCOL_CC_FRAME_END <= 0x7Fu,
    "CC framing controller numbers must be valid 7-bit MIDI CC values");
S61_STATIC_ASSERT(
    PROTOCOL_CC_CHANNEL <= 15u,
    "CC framing channel must be in 0..15");

uint8_t protocol_cc_checksum(
    uint8_t message_type,
    const uint8_t *packed_bytes,
    size_t packed_bytes_len)
{
    s61_assert(message_type <= 0x7Fu);
    s61_assert(packed_bytes_len <= PROTOCOL_PACKED_BYTES_MAX);
    if (packed_bytes_len > 0u) {
        s61_assert(packed_bytes != NULL);
    }

    uint8_t checksum = (uint8_t)(message_type & 0x7Fu);
    for (size_t index = 0u; index < packed_bytes_len; index++) {
        s61_assert((packed_bytes[index] & 0x80u) == 0u);
        checksum = (uint8_t)(checksum ^ packed_bytes[index]);
    }
    checksum = (uint8_t)(checksum & 0x7Fu);
    s61_assert(checksum <= 0x7Fu);
    return checksum;
}

size_t protocol_packed_bytes_len(size_t payload_bytes_len)
{
    s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);

    size_t full_group_count = payload_bytes_len / PROTOCOL_GROUP_RAW_BYTES_MAX;
    size_t tail_bytes_len = payload_bytes_len % PROTOCOL_GROUP_RAW_BYTES_MAX;
    size_t packed_bytes_len = full_group_count * PROTOCOL_GROUP_PACKED_BYTES_MAX;

    if (tail_bytes_len > 0u) {
        packed_bytes_len += 1u + tail_bytes_len;
    }

    s61_assert(packed_bytes_len <= PROTOCOL_PACKED_BYTES_MAX);
    return packed_bytes_len;
}

size_t protocol_pack_7bit(
    const uint8_t *payload_bytes,
    size_t payload_bytes_len,
    uint8_t *packed_bytes,
    size_t packed_bytes_cap)
{
    s61_assert(packed_bytes != NULL);
    s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
    if (payload_bytes_len > 0u) {
        s61_assert(payload_bytes != NULL);
    }

    size_t source_index = 0u;
    size_t target_index = 0u;

    while (source_index < payload_bytes_len) {
        size_t remaining_bytes = payload_bytes_len - source_index;
        size_t group_bytes_len = remaining_bytes < PROTOCOL_GROUP_RAW_BYTES_MAX
            ? remaining_bytes
            : PROTOCOL_GROUP_RAW_BYTES_MAX;

        s61_assert(target_index + 1u + group_bytes_len <= packed_bytes_cap);

        uint8_t flags_byte = 0u;
        size_t flags_index = target_index;
        target_index += 1u;

        for (size_t bit_index = 0u; bit_index < group_bytes_len; bit_index++) {
            uint8_t raw_byte = payload_bytes[source_index + bit_index];
            if ((raw_byte & 0x80u) != 0u) {
                flags_byte = (uint8_t)(flags_byte | (1u << bit_index));
            }
            packed_bytes[target_index + bit_index] = (uint8_t)(raw_byte & 0x7Fu);
        }

        s61_assert(flags_byte <= 0x7Fu);
        packed_bytes[flags_index] = flags_byte;
        source_index += group_bytes_len;
        target_index += group_bytes_len;
    }

    s61_assert(source_index == payload_bytes_len);
    s61_assert(target_index <= packed_bytes_cap);
    return target_index;
}

protocol_status_t protocol_unpack_7bit(
    const uint8_t *packed_bytes,
    size_t packed_bytes_len,
    uint8_t *payload_bytes,
    size_t payload_bytes_cap,
    size_t *payload_bytes_len_out)
{
    if (packed_bytes_len > 0u) {
        s61_assert(packed_bytes != NULL);
    }
    s61_assert(payload_bytes != NULL);
    s61_assert(payload_bytes_len_out != NULL);

    if ((packed_bytes_len % PROTOCOL_GROUP_PACKED_BYTES_MAX) == 1u) {
        return PROTOCOL_STATUS_ERR_TOO_SHORT;
    }

    size_t source_index = 0u;
    size_t target_index = 0u;

    while (source_index < packed_bytes_len) {
        uint8_t flags_byte = packed_bytes[source_index];
        if ((flags_byte & 0x80u) != 0u) {
            return PROTOCOL_STATUS_ERR_BAD_DATA_BYTE;
        }
        source_index += 1u;

        size_t remaining_bytes = packed_bytes_len - source_index;
        size_t group_bytes_len = remaining_bytes < PROTOCOL_GROUP_RAW_BYTES_MAX
            ? remaining_bytes
            : PROTOCOL_GROUP_RAW_BYTES_MAX;
        s61_assert(group_bytes_len >= 1u);
        s61_assert(group_bytes_len <= PROTOCOL_GROUP_RAW_BYTES_MAX);

        if ((flags_byte >> group_bytes_len) != 0u) {
            return PROTOCOL_STATUS_ERR_BAD_DATA_BYTE;
        }
        if (target_index + group_bytes_len > PROTOCOL_PAYLOAD_BYTES_MAX ||
            target_index + group_bytes_len > payload_bytes_cap) {
            return PROTOCOL_STATUS_ERR_TOO_LONG;
        }

        for (size_t bit_index = 0u; bit_index < group_bytes_len; bit_index++) {
            uint8_t data_byte = packed_bytes[source_index + bit_index];
            if ((data_byte & 0x80u) != 0u) {
                return PROTOCOL_STATUS_ERR_BAD_DATA_BYTE;
            }
            uint8_t high_bit = (uint8_t)(((flags_byte >> bit_index) & 1u) << 7u);
            payload_bytes[target_index + bit_index] = (uint8_t)(data_byte | high_bit);
        }

        source_index += group_bytes_len;
        target_index += group_bytes_len;
    }

    s61_assert(source_index == packed_bytes_len);
    s61_assert(target_index <= PROTOCOL_PAYLOAD_BYTES_MAX);
    *payload_bytes_len_out = target_index;
    return PROTOCOL_STATUS_OK;
}

protocol_status_t protocol_sysex_encode(
    uint8_t message_type,
    const uint8_t *payload_bytes,
    size_t payload_bytes_len,
    uint8_t *frame_bytes,
    size_t frame_bytes_cap,
    size_t *frame_bytes_len_out)
{
    s61_assert(frame_bytes != NULL);
    s61_assert(frame_bytes_len_out != NULL);
    if (payload_bytes_len > 0u) {
        s61_assert(payload_bytes != NULL);
    }

    if (message_type > 0x7Fu) {
        return PROTOCOL_STATUS_ERR_BAD_TYPE;
    }
    if (payload_bytes_len > PROTOCOL_PAYLOAD_BYTES_MAX) {
        return PROTOCOL_STATUS_ERR_TOO_LONG;
    }

    size_t expected_packed_len = protocol_packed_bytes_len(payload_bytes_len);
    size_t total_frame_len = PROTOCOL_SYSEX_OVERHEAD_BYTES + expected_packed_len;
    if (frame_bytes_cap < total_frame_len) {
        return PROTOCOL_STATUS_ERR_TOO_LONG;
    }

    frame_bytes[0] = PROTOCOL_SYSEX_START;
    frame_bytes[1] = PROTOCOL_MANUFACTURER_ID;
    frame_bytes[2] = PROTOCOL_MAGIC_BYTE_0;
    frame_bytes[3] = PROTOCOL_MAGIC_BYTE_1;
    frame_bytes[4] = PROTOCOL_MAGIC_BYTE_2;
    frame_bytes[5] = PROTOCOL_VERSION_V1;
    frame_bytes[6] = message_type;

    size_t actual_packed_len = protocol_pack_7bit(
        payload_bytes,
        payload_bytes_len,
        frame_bytes + PROTOCOL_SYSEX_HEADER_BYTES,
        frame_bytes_cap - PROTOCOL_SYSEX_OVERHEAD_BYTES);
    s61_assert(actual_packed_len == expected_packed_len);

    frame_bytes[PROTOCOL_SYSEX_HEADER_BYTES + actual_packed_len] = PROTOCOL_SYSEX_END;

    s61_assert(frame_bytes[0] == PROTOCOL_SYSEX_START);
    s61_assert(frame_bytes[total_frame_len - 1u] == PROTOCOL_SYSEX_END);
    s61_assert(total_frame_len <= PROTOCOL_SYSEX_BYTES_MAX);

    *frame_bytes_len_out = total_frame_len;
    return PROTOCOL_STATUS_OK;
}

protocol_status_t protocol_sysex_decode(
    const uint8_t *frame_bytes,
    size_t frame_bytes_len,
    uint8_t *message_type_out,
    uint8_t *payload_bytes,
    size_t payload_bytes_cap,
    size_t *payload_bytes_len_out)
{
    s61_assert(frame_bytes != NULL);
    s61_assert(message_type_out != NULL);
    s61_assert(payload_bytes != NULL);
    s61_assert(payload_bytes_len_out != NULL);

    if (frame_bytes_len < PROTOCOL_SYSEX_OVERHEAD_BYTES) {
        return PROTOCOL_STATUS_ERR_TOO_SHORT;
    }
    if (frame_bytes_len > PROTOCOL_SYSEX_BYTES_MAX) {
        return PROTOCOL_STATUS_ERR_TOO_LONG;
    }

    if (frame_bytes[0] != PROTOCOL_SYSEX_START ||
        frame_bytes[1] != PROTOCOL_MANUFACTURER_ID ||
        frame_bytes[2] != PROTOCOL_MAGIC_BYTE_0 ||
        frame_bytes[3] != PROTOCOL_MAGIC_BYTE_1 ||
        frame_bytes[4] != PROTOCOL_MAGIC_BYTE_2 ||
        frame_bytes[frame_bytes_len - 1u] != PROTOCOL_SYSEX_END) {
        return PROTOCOL_STATUS_ERR_BAD_HEADER;
    }

    if (frame_bytes[5] != PROTOCOL_VERSION_V1) {
        return PROTOCOL_STATUS_ERR_BAD_VERSION;
    }

    uint8_t message_type = frame_bytes[6];
    if (message_type > 0x7Fu) {
        return PROTOCOL_STATUS_ERR_BAD_TYPE;
    }

    size_t packed_bytes_len = frame_bytes_len - PROTOCOL_SYSEX_OVERHEAD_BYTES;
    size_t decoded_bytes_len = 0u;
    protocol_status_t status = protocol_unpack_7bit(
        frame_bytes + PROTOCOL_SYSEX_HEADER_BYTES,
        packed_bytes_len,
        payload_bytes,
        payload_bytes_cap,
        &decoded_bytes_len);
    if (status != PROTOCOL_STATUS_OK) {
        return status;
    }

    s61_assert(message_type <= 0x7Fu);
    s61_assert(decoded_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
    s61_assert(decoded_bytes_len <= payload_bytes_cap);

    *message_type_out = message_type;
    *payload_bytes_len_out = decoded_bytes_len;
    return PROTOCOL_STATUS_OK;
}
