#ifndef S61_PROTOCOL_H
#define S61_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/*
 * Binary SysEx wire format (v1):
 *   0xF0, 0x7D, 'S', '6', '1', <proto_ver=0x01>, <msg_type (0x00..0x7F)>,
 *   <packed_7bit_bytes...>, 0xF7
 *
 * 7-bit packing (standard MIDI 7-to-8 group encoding):
 *   For each group of g = min(7, remaining) raw bytes:
 *     - 1 flags byte: bit i (1u << i, 0 <= i < g) set if (raw[i] & 0x80) != 0
 *     - g data bytes: raw[i] & 0x7F
 *   Empty payload (0 bytes) produces 0 packed bytes (8-byte SysEx frame).
 */
enum {
    PROTOCOL_SYSEX_START = 0xF0u,
    PROTOCOL_SYSEX_END = 0xF7u,
    PROTOCOL_MANUFACTURER_ID = 0x7Du,
    PROTOCOL_MAGIC_BYTE_0 = 0x53u, /* 'S' */
    PROTOCOL_MAGIC_BYTE_1 = 0x36u, /* '6' */
    PROTOCOL_MAGIC_BYTE_2 = 0x31u, /* '1' */
    PROTOCOL_VERSION_V1 = 0x01u,

    PROTOCOL_SYSEX_HEADER_BYTES = 7u,
    PROTOCOL_SYSEX_FOOTER_BYTES = 1u,
    PROTOCOL_SYSEX_OVERHEAD_BYTES = 8u,

    PROTOCOL_GROUP_RAW_BYTES_MAX = 7u,
    PROTOCOL_GROUP_PACKED_BYTES_MAX = 8u,

    PROTOCOL_PAYLOAD_BYTES_MAX = 512u,
    PROTOCOL_PACKED_BYTES_MAX = 586u,
    PROTOCOL_SYSEX_BYTES_MAX = 594u,

    /*
     * CC-framed downlink (Helper -> MPC):
     *   CC 114: frame start, value = message_type (0..127)
     *   CC 115: packed 7-bit payload byte (0..127), repeated for each packed byte
     *   CC 116: frame end, value = 7-bit XOR checksum over message_type and packed bytes
     */
    PROTOCOL_CC_FRAME_START = 114u,
    PROTOCOL_CC_FRAME_DATA = 115u,
    PROTOCOL_CC_FRAME_END = 116u,
    PROTOCOL_CC_CHANNEL = 0u
};

typedef enum {
    PROTOCOL_STATUS_OK = 0,
    PROTOCOL_STATUS_ERR_TOO_SHORT = 1,
    PROTOCOL_STATUS_ERR_TOO_LONG = 2,
    PROTOCOL_STATUS_ERR_BAD_HEADER = 3,
    PROTOCOL_STATUS_ERR_BAD_VERSION = 4,
    PROTOCOL_STATUS_ERR_BAD_DATA_BYTE = 5,
    PROTOCOL_STATUS_ERR_BAD_TYPE = 6
} protocol_status_t;

typedef enum {
    MSG_HELLO = 0x10u,
    MSG_PING = 0x11u,
    MSG_PONG = 0x12u,
    MSG_STATE_TRACK = 0x13u,
    MSG_STATE_TRANSPORT = 0x14u,
    MSG_STATE_MIXER = 0x15u,
    MSG_STATE_QLINK = 0x16u,
    MSG_CMD_TRACK_PARAM = 0x17u,
    MSG_CMD_LAUNCH_CLIP = 0x18u,
    MSG_CMD_PRESS_BUTTON = 0x19u,
    MSG_CMD_ROTATE_QLINK = 0x1Au,
    MSG_SETUP_OPTION_SET = 0x1Bu,
    MSG_SETUP_OPTIONS_SYNC = 0x1Cu,
    /* 0x1D..0x1F are retired. Never reuse them for another meaning. */
    MSG_STATE_FX_SLOT = 0x20u,
    MSG_STATE_FX_PRESETS = 0x21u,
    MSG_STATE_LIST = 0x22u,
    MSG_STATE_SOUND_KNOB = 0x23u,
    MSG_STATE_TIMELINE = 0x24u,
    MSG_STATE_NOTE = 0x25u,
    MSG_STATE_SEQUENCE = 0x26u,
    MSG_STATE_SONG = 0x27u,
    MSG_STATE_CLIP = 0x28u,
    MSG_STATE_KEY_LIGHTS = 0x29u,
    MSG_CMD_STRIP_ACTION = 0x2Au,
    MSG_CMD_EFFECTS_RPC = 0x2Bu,
    MSG_CMD_WINDOW_ACTION = 0x2Cu,
    MSG_CMD_SELECT_TRACK = 0x2Du,
    MSG_STATE_TRACK_META = 0x2Eu,
    /* 0x2F..0x35: encoder/cursor forwarding for MPC mode, popup button
     * mirroring, CurrentMode/CurrentPopup sync, and the SwallowKeys
     * handshake. */
    MSG_CMD_NAV_DIAL = 0x2Fu,
    MSG_CMD_NAV_BUTTON = 0x30u,
    MSG_STATE_POPUP_BUTTONS = 0x31u,
    MSG_CMD_POPUP_BUTTON = 0x32u,
    MSG_STATE_ENGINE_MODE = 0x33u,
    MSG_CMD_SWALLOW_KEYS = 0x34u,
    MSG_STATE_SWALLOW_KEYS = 0x35u,
    MSG_CMD_CLIP_TOOL = 0x36u,
    MSG_STATE_TIME_SIGNATURE = 0x37u
} protocol_message_type_t;

size_t protocol_packed_bytes_len(size_t payload_bytes_len);

uint8_t protocol_cc_checksum(
    uint8_t message_type,
    const uint8_t *packed_bytes,
    size_t packed_bytes_len);

size_t protocol_pack_7bit(
    const uint8_t *payload_bytes,
    size_t payload_bytes_len,
    uint8_t *packed_bytes,
    size_t packed_bytes_cap);

protocol_status_t protocol_unpack_7bit(
    const uint8_t *packed_bytes,
    size_t packed_bytes_len,
    uint8_t *payload_bytes,
    size_t payload_bytes_cap,
    size_t *payload_bytes_len_out);

protocol_status_t protocol_sysex_encode(
    uint8_t message_type,
    const uint8_t *payload_bytes,
    size_t payload_bytes_len,
    uint8_t *frame_bytes,
    size_t frame_bytes_cap,
    size_t *frame_bytes_len_out);

protocol_status_t protocol_sysex_decode(
    const uint8_t *frame_bytes,
    size_t frame_bytes_len,
    uint8_t *message_type_out,
    uint8_t *payload_bytes,
    size_t payload_bytes_cap,
    size_t *payload_bytes_len_out);

#endif /* S61_PROTOCOL_H */
