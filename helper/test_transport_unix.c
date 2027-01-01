#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "s61_assert.h"
#include "transport_unix.h"

static void make_temp_socket_path(
    char *dir_template,
    size_t dir_template_cap,
    char *socket_path_out,
    size_t socket_path_cap)
{
    s61_assert(dir_template != NULL);
    s61_assert(socket_path_out != NULL);
    s61_assert(dir_template_cap >= 32u);
    s61_assert(socket_path_cap >= 48u);

    const char *base_template = "/tmp/s61_unix_XXXXXX";
    memcpy(dir_template, base_template, strlen(base_template) + 1u);
    char *created_dir = mkdtemp(dir_template);
    s61_assert(created_dir != NULL);

    int written = snprintf(socket_path_out, socket_path_cap, "%s/s61.sock", created_dir);
    s61_assert(written > 0);
    s61_assert((size_t)written < socket_path_cap);
}

static void assert_roundtrip(
    transport_t *sender,
    transport_t *receiver,
    uint8_t message_type,
    const uint8_t *payload_bytes,
    uint16_t payload_bytes_len)
{
    s61_assert(sender != NULL);
    s61_assert(receiver != NULL);
    s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);

    transport_message_t tx_msg;
    memset(&tx_msg, 0, sizeof(tx_msg));
    tx_msg.message_type = message_type;
    tx_msg.payload_bytes_len = payload_bytes_len;
    if (payload_bytes_len > 0u) {
        s61_assert(payload_bytes != NULL);
        memcpy(tx_msg.payload_bytes, payload_bytes, payload_bytes_len);
    }

    s61_assert(transport_send(sender, &tx_msg) == TRANSPORT_STATUS_OK);

    transport_message_t rx_msg;
    memset(&rx_msg, 0xCC, sizeof(rx_msg));
    s61_assert(transport_recv(receiver, &rx_msg) == TRANSPORT_STATUS_OK);
    s61_assert(rx_msg.message_type == message_type);
    s61_assert(rx_msg.payload_bytes_len == payload_bytes_len);
    if (payload_bytes_len > 0u) {
        s61_assert(memcmp(rx_msg.payload_bytes, payload_bytes, payload_bytes_len) == 0);
    }
}

static int connect_raw_seqpacket_client(const char *socket_path)
{
    s61_assert(socket_path != NULL);
    size_t path_len = strlen(socket_path);
    s61_assert(path_len > 0u);
    s61_assert(path_len < TRANSPORT_UNIX_PATH_BYTES_MAX);

    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    s61_assert(fd >= 0);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, socket_path, path_len + 1u);

    s61_assert(connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) == 0);
    return fd;
}

static void test_path_bounds_and_missing_server(void)
{
    char dir_path[64];
    char socket_path[96];
    make_temp_socket_path(dir_path, sizeof(dir_path), socket_path, sizeof(socket_path));

    transport_unix_t backend;
    transport_t transport;

    /* Empty and overlong paths are rejected. */
    s61_assert(
        transport_unix_open_server(&backend, "", &transport) ==
        TRANSPORT_STATUS_ERR_MALFORMED);

    char long_path[TRANSPORT_UNIX_PATH_BYTES_MAX + 8u];
    memset(long_path, 'a', sizeof(long_path) - 1u);
    long_path[sizeof(long_path) - 1u] = '\0';
    s61_assert(
        transport_unix_open_client(&backend, long_path, &transport) ==
        TRANSPORT_STATUS_ERR_MALFORMED);

    /* Connecting to non-existent socket returns DISCONNECTED. */
    s61_assert(
        transport_unix_open_client(&backend, socket_path, &transport) ==
        TRANSPORT_STATUS_DISCONNECTED);

    s61_assert(rmdir(dir_path) == 0);
}

static void test_connect_empty_and_bidirectional_roundtrips(void)
{
    char dir_path[64];
    char socket_path[96];
    make_temp_socket_path(dir_path, sizeof(dir_path), socket_path, sizeof(socket_path));

    transport_unix_t server_backend;
    transport_unix_t client_backend;
    transport_t server;
    transport_t client;

    s61_assert(
        transport_unix_open_server(&server_backend, socket_path, &server) ==
        TRANSPORT_STATUS_OK);
    s61_assert(transport_poll_fd(&server) >= 0);

    transport_message_t rx_msg;
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_EMPTY);

    s61_assert(
        transport_unix_open_client(&client_backend, socket_path, &client) ==
        TRANSPORT_STATUS_OK);
    s61_assert(transport_poll_fd(&client) >= 0);

    /* Accept happens non-blockingly on recv/poll_fd; both sides start empty. */
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_EMPTY);
    s61_assert(transport_recv(&client, &rx_msg) == TRANSPORT_STATUS_EMPTY);

    /* 0-byte payload round-trip in both directions. */
    assert_roundtrip(&client, &server, MSG_HELLO, NULL, 0u);
    assert_roundtrip(&server, &client, MSG_PONG, NULL, 0u);

    /* 1-byte payload round-trip in both directions. */
    const uint8_t one_byte[1] = {0xA5u};
    assert_roundtrip(&client, &server, MSG_PING, one_byte, 1u);
    assert_roundtrip(&server, &client, MSG_LED_STATE, one_byte, 1u);

    /* All 256 byte values round-trip. */
    uint8_t all_bytes[256];
    for (uint32_t idx = 0u; idx < 256u; idx++) {
        all_bytes[idx] = (uint8_t)idx;
    }
    assert_roundtrip(&client, &server, MSG_SCREEN_SLOT, all_bytes, 256u);
    assert_roundtrip(&server, &client, MSG_STATE_MIXER, all_bytes, 256u);

    /* Max 512-byte payload round-trip in both directions. */
    uint8_t max_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
    for (uint32_t idx = 0u; idx < PROTOCOL_PAYLOAD_BYTES_MAX; idx++) {
        max_payload[idx] = (uint8_t)((idx * 7u + 0x5Au) & 0xFFu);
    }
    assert_roundtrip(&client, &server, MSG_KEY_LIGHTS, max_payload, PROTOCOL_PAYLOAD_BYTES_MAX);
    assert_roundtrip(&server, &client, MSG_STATE_QLINK, max_payload, PROTOCOL_PAYLOAD_BYTES_MAX);

    transport_close(&client);
    transport_close(&server);
    s61_assert(rmdir(dir_path) == 0);
}

static void test_disconnect_and_reconnect(void)
{
    char dir_path[64];
    char socket_path[96];
    make_temp_socket_path(dir_path, sizeof(dir_path), socket_path, sizeof(socket_path));

    transport_unix_t server_backend;
    transport_unix_t client_a_backend;
    transport_unix_t client_b_backend;
    transport_t server;
    transport_t client_a;
    transport_t client_b;

    s61_assert(
        transport_unix_open_server(&server_backend, socket_path, &server) ==
        TRANSPORT_STATUS_OK);
    s61_assert(
        transport_unix_open_client(&client_a_backend, socket_path, &client_a) ==
        TRANSPORT_STATUS_OK);

    const uint8_t first_tag[2] = {0x11u, 0x22u};
    assert_roundtrip(&client_a, &server, MSG_HELLO, first_tag, 2u);

    /* Client A disconnects; server detects DISCONNECTED cleanly. */
    transport_close(&client_a);
    transport_message_t rx_msg;
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_DISCONNECTED);
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_EMPTY);

    /* Client B connects and replaces Client A on the same server. */
    s61_assert(
        transport_unix_open_client(&client_b_backend, socket_path, &client_b) ==
        TRANSPORT_STATUS_OK);
    const uint8_t second_tag[3] = {0x33u, 0x44u, 0x55u};
    assert_roundtrip(&client_b, &server, MSG_PING, second_tag, 3u);
    assert_roundtrip(&server, &client_b, MSG_PONG, second_tag, 3u);

    /* Server closes; Client B detects DISCONNECTED cleanly. */
    transport_close(&server);
    s61_assert(transport_recv(&client_b, &rx_msg) == TRANSPORT_STATUS_DISCONNECTED);

    transport_close(&client_b);
    s61_assert(rmdir(dir_path) == 0);
}

static void test_malformed_frames_rejected(void)
{
    char dir_path[64];
    char socket_path[96];
    make_temp_socket_path(dir_path, sizeof(dir_path), socket_path, sizeof(socket_path));

    transport_unix_t server_backend;
    transport_t server;
    s61_assert(
        transport_unix_open_server(&server_backend, socket_path, &server) ==
        TRANSPORT_STATUS_OK);

    int raw_fd = connect_raw_seqpacket_client(socket_path);
    transport_message_t rx_msg;

    /* 1. Too short (< 4-byte header). */
    const uint8_t short_frame[2] = {0x01u, MSG_PING};
    s61_assert(send(raw_fd, short_frame, sizeof(short_frame), 0) == 2);
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    /* 2. Bad protocol version. */
    const uint8_t bad_ver[4] = {0x02u, MSG_PING, 0x00u, 0x00u};
    s61_assert(send(raw_fd, bad_ver, sizeof(bad_ver), 0) == 4);
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    /* 3. Bad message type (> 0x7F). */
    const uint8_t bad_type[4] = {0x01u, 0x80u, 0x00u, 0x00u};
    s61_assert(send(raw_fd, bad_type, sizeof(bad_type), 0) == 4);
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    /* 4. Header payload_bytes_len mismatches datagram length. */
    const uint8_t len_mismatch[6] = {0x01u, MSG_PING, 0x04u, 0x00u, 0xAAu, 0xBBu};
    s61_assert(send(raw_fd, len_mismatch, sizeof(len_mismatch), 0) == 6);
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    /* 5. Oversize datagram triggers MSG_TRUNC -> ERR_MALFORMED. */
    uint8_t oversize[TRANSPORT_UNIX_FRAME_BYTES_MAX + 8u];
    memset(oversize, 0x01u, sizeof(oversize));
    s61_assert(
        send(raw_fd, oversize, sizeof(oversize), 0) == (ssize_t)sizeof(oversize));
    s61_assert(transport_recv(&server, &rx_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    /* 6. Outbound malformed message rejected before send. */
    transport_message_t bad_out;
    memset(&bad_out, 0, sizeof(bad_out));
    bad_out.message_type = 0x80u;
    s61_assert(transport_send(&server, &bad_out) == TRANSPORT_STATUS_ERR_MALFORMED);

    bad_out.message_type = MSG_PING;
    bad_out.payload_bytes_len = PROTOCOL_PAYLOAD_BYTES_MAX + 1u;
    s61_assert(transport_send(&server, &bad_out) == TRANSPORT_STATUS_ERR_MALFORMED);

    s61_assert(close(raw_fd) == 0);
    transport_close(&server);
    s61_assert(rmdir(dir_path) == 0);
}

int main(void)
{
    test_path_bounds_and_missing_server();
    test_connect_empty_and_bidirectional_roundtrips();
    test_disconnect_and_reconnect();
    test_malformed_frames_rejected();
    (void)printf("PASS  test_transport_unix (all 4 suites)\n");
    return 0;
}
