#ifndef S61_TRANSPORT_UNIX_H
#define S61_TRANSPORT_UNIX_H

#include <stdbool.h>
#include <stdint.h>

#include "transport.h"

/*
 * Linux AF_UNIX SOCK_SEQPACKET transport backend.
 *
 * Wire format per datagram (1-to-1 with transport_message_t):
 *   [0]      proto_ver         (0x01)
 *   [1]      message_type      (0x00..0x7F)
 *   [2..3]   payload_bytes_len (little-endian uint16_t, 0..512)
 *   [4..N]   payload_bytes     (exact payload_bytes_len bytes)
 */
enum {
    TRANSPORT_UNIX_HEADER_BYTES = 4u,
    TRANSPORT_UNIX_FRAME_BYTES_MAX =
        TRANSPORT_UNIX_HEADER_BYTES + PROTOCOL_PAYLOAD_BYTES_MAX,
    TRANSPORT_UNIX_PATH_BYTES_MAX = 104u,
    TRANSPORT_UNIX_BACKLOG_MAX = 4u,
    TRANSPORT_UNIX_EINTR_RETRIES_MAX = 4u
};

typedef struct {
    const char *socket_path;
    bool is_server;
} transport_unix_config_t;

typedef struct {
    int listen_fd;
    int peer_fd;
    bool is_server;
    bool is_open;
    char socket_path[TRANSPORT_UNIX_PATH_BYTES_MAX];
    uint8_t tx_frame_bytes[TRANSPORT_UNIX_FRAME_BYTES_MAX];
    uint8_t rx_frame_bytes[TRANSPORT_UNIX_FRAME_BYTES_MAX];
} transport_unix_t;

extern const transport_ops_t transport_unix_ops;

void transport_unix_bind(
    transport_unix_t *backend,
    transport_t *transport_out);

transport_status_t transport_unix_open_server(
    transport_unix_t *backend,
    const char *socket_path,
    transport_t *transport_out);

transport_status_t transport_unix_open_client(
    transport_unix_t *backend,
    const char *socket_path,
    transport_t *transport_out);

#endif /* S61_TRANSPORT_UNIX_H */
