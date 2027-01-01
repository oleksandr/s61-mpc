#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "s61_assert.h"
#include "transport_unix.h"

S61_STATIC_ASSERT(
    TRANSPORT_UNIX_HEADER_BYTES == 4u,
    "Unix transport wire header must be 4 bytes");
S61_STATIC_ASSERT(
    TRANSPORT_UNIX_FRAME_BYTES_MAX == 4u + PROTOCOL_PAYLOAD_BYTES_MAX,
    "Unix transport max frame size must equal header + max payload");
S61_STATIC_ASSERT(
    TRANSPORT_UNIX_PATH_BYTES_MAX <= sizeof(((struct sockaddr_un *)0)->sun_path),
    "Unix socket path bound must fit in sockaddr_un.sun_path");

static void transport_unix_close_fd(int *fd_slot)
{
    s61_assert(fd_slot != NULL);
    if (*fd_slot >= 0) {
        (void)close(*fd_slot);
        *fd_slot = -1;
    }
    s61_assert(*fd_slot == -1);
}

static bool transport_unix_configure_fd(int fd)
{
    s61_assert(fd >= 0);

    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags < 0) {
        return false;
    }
    if (fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC) < 0) {
        return false;
    }

    int status_flags = fcntl(fd, F_GETFL);
    if (status_flags < 0) {
        return false;
    }
    if (fcntl(fd, F_SETFL, status_flags | O_NONBLOCK) < 0) {
        return false;
    }

    s61_assert(fd >= 0);
    return true;
}

static transport_status_t transport_unix_prepare_addr(
    const char *socket_path,
    struct sockaddr_un *addr_out,
    size_t *path_bytes_len_out)
{
    s61_assert(addr_out != NULL);
    s61_assert(path_bytes_len_out != NULL);

    if (socket_path == NULL) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    size_t path_bytes_len = strnlen(socket_path, TRANSPORT_UNIX_PATH_BYTES_MAX);
    if (path_bytes_len == 0u || path_bytes_len >= TRANSPORT_UNIX_PATH_BYTES_MAX) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    memset(addr_out, 0, sizeof(*addr_out));
    addr_out->sun_family = AF_UNIX;
    memcpy(addr_out->sun_path, socket_path, path_bytes_len + 1u);
    *path_bytes_len_out = path_bytes_len;

    s61_assert(addr_out->sun_path[path_bytes_len] == '\0');
    return TRANSPORT_STATUS_OK;
}

static void transport_unix_server_try_accept(transport_unix_t *backend)
{
    s61_assert(backend != NULL);
    s61_assert(backend->is_server);

    if (backend->listen_fd < 0 || backend->peer_fd >= 0) {
        return;
    }

    for (uint32_t retry_index = 0u; retry_index < TRANSPORT_UNIX_EINTR_RETRIES_MAX; retry_index++) {
        int accepted_fd = accept(backend->listen_fd, NULL, NULL);
        if (accepted_fd >= 0) {
            if (!transport_unix_configure_fd(accepted_fd)) {
                (void)close(accepted_fd);
                return;
            }
            backend->peer_fd = accepted_fd;
            s61_assert(backend->peer_fd >= 0);
            return;
        }
        if (errno == EINTR) {
            continue;
        }
        return;
    }
}

static transport_status_t transport_unix_init_server(
    transport_unix_t *backend,
    const struct sockaddr_un *addr,
    size_t path_bytes_len)
{
    s61_assert(backend != NULL);
    s61_assert(addr != NULL);
    s61_assert(path_bytes_len > 0u);
    s61_assert(path_bytes_len < TRANSPORT_UNIX_PATH_BYTES_MAX);

    if (unlink(addr->sun_path) < 0 && errno != ENOENT) {
        return TRANSPORT_STATUS_ERR_IO;
    }

    int listen_fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listen_fd < 0) {
        return TRANSPORT_STATUS_ERR_IO;
    }

    if (bind(listen_fd, (const struct sockaddr *)addr, sizeof(*addr)) < 0) {
        (void)close(listen_fd);
        return TRANSPORT_STATUS_ERR_IO;
    }

    if (listen(listen_fd, TRANSPORT_UNIX_BACKLOG_MAX) < 0) {
        (void)close(listen_fd);
        (void)unlink(addr->sun_path);
        return TRANSPORT_STATUS_ERR_IO;
    }

    backend->listen_fd = listen_fd;
    backend->peer_fd = -1;
    backend->is_server = true;
    backend->is_open = true;
    memcpy(backend->socket_path, addr->sun_path, path_bytes_len + 1u);

    s61_assert(backend->listen_fd >= 0);
    s61_assert(backend->is_open);
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_unix_init_client(
    transport_unix_t *backend,
    const struct sockaddr_un *addr,
    size_t path_bytes_len)
{
    s61_assert(backend != NULL);
    s61_assert(addr != NULL);
    s61_assert(path_bytes_len > 0u);
    s61_assert(path_bytes_len < TRANSPORT_UNIX_PATH_BYTES_MAX);

    int peer_fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (peer_fd < 0) {
        return TRANSPORT_STATUS_ERR_IO;
    }

    if (connect(peer_fd, (const struct sockaddr *)addr, sizeof(*addr)) < 0) {
        int saved_errno = errno;
        (void)close(peer_fd);
        if (saved_errno == ENOENT || saved_errno == ECONNREFUSED) {
            return TRANSPORT_STATUS_DISCONNECTED;
        }
        return TRANSPORT_STATUS_ERR_IO;
    }

    backend->listen_fd = -1;
    backend->peer_fd = peer_fd;
    backend->is_server = false;
    backend->is_open = true;
    memcpy(backend->socket_path, addr->sun_path, path_bytes_len + 1u);

    s61_assert(backend->peer_fd >= 0);
    s61_assert(backend->is_open);
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_unix_init(void *context, const void *config)
{
    s61_assert(context != NULL);
    s61_assert(config != NULL);

    transport_unix_t *backend = (transport_unix_t *)context;
    const transport_unix_config_t *unix_config = (const transport_unix_config_t *)config;

    memset(backend, 0, sizeof(*backend));
    backend->listen_fd = -1;
    backend->peer_fd = -1;

    struct sockaddr_un addr;
    size_t path_bytes_len = 0u;
    transport_status_t status = transport_unix_prepare_addr(
        unix_config->socket_path,
        &addr,
        &path_bytes_len);
    if (status != TRANSPORT_STATUS_OK) {
        return status;
    }

    if (unix_config->is_server) {
        return transport_unix_init_server(backend, &addr, path_bytes_len);
    }
    return transport_unix_init_client(backend, &addr, path_bytes_len);
}

static void transport_unix_close(void *context)
{
    s61_assert(context != NULL);
    transport_unix_t *backend = (transport_unix_t *)context;

    transport_unix_close_fd(&backend->peer_fd);
    transport_unix_close_fd(&backend->listen_fd);

    if (backend->is_server && backend->socket_path[0] != '\0') {
        (void)unlink(backend->socket_path);
        backend->socket_path[0] = '\0';
    }
    backend->is_open = false;

    s61_assert(backend->peer_fd == -1);
    s61_assert(backend->listen_fd == -1);
}

static int transport_unix_poll_fd(void *context)
{
    s61_assert(context != NULL);
    transport_unix_t *backend = (transport_unix_t *)context;

    if (!backend->is_open) {
        return -1;
    }
    if (backend->is_server) {
        transport_unix_server_try_accept(backend);
        if (backend->peer_fd >= 0) {
            return backend->peer_fd;
        }
        s61_assert(backend->listen_fd >= 0);
        return backend->listen_fd;
    }
    return backend->peer_fd;
}

static size_t transport_unix_encode_frame(
    const transport_message_t *message,
    uint8_t *frame_bytes,
    size_t frame_bytes_cap)
{
    s61_assert(message != NULL);
    s61_assert(frame_bytes != NULL);
    s61_assert(message->message_type <= 0x7Fu);
    s61_assert(message->payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
    s61_assert(frame_bytes_cap >= TRANSPORT_UNIX_FRAME_BYTES_MAX);

    uint16_t payload_bytes_len = message->payload_bytes_len;
    frame_bytes[0] = PROTOCOL_VERSION_V1;
    frame_bytes[1] = message->message_type;
    frame_bytes[2] = (uint8_t)(payload_bytes_len & 0xFFu);
    frame_bytes[3] = (uint8_t)((payload_bytes_len >> 8u) & 0xFFu);

    if (payload_bytes_len > 0u) {
        memcpy(
            frame_bytes + TRANSPORT_UNIX_HEADER_BYTES,
            message->payload_bytes,
            payload_bytes_len);
    }

    size_t frame_bytes_len = TRANSPORT_UNIX_HEADER_BYTES + (size_t)payload_bytes_len;
    uint16_t encoded_len = (uint16_t)frame_bytes[2] | ((uint16_t)frame_bytes[3] << 8u);
    s61_assert(frame_bytes[0] == PROTOCOL_VERSION_V1);
    s61_assert(frame_bytes[1] == message->message_type);
    s61_assert(encoded_len == payload_bytes_len);
    s61_assert(frame_bytes_len <= TRANSPORT_UNIX_FRAME_BYTES_MAX);
    return frame_bytes_len;
}

static transport_status_t transport_unix_decode_frame(
    const uint8_t *frame_bytes,
    size_t frame_bytes_len,
    transport_message_t *message_out)
{
    s61_assert(frame_bytes != NULL);
    s61_assert(message_out != NULL);

    if (frame_bytes_len < TRANSPORT_UNIX_HEADER_BYTES) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }
    if (frame_bytes_len > TRANSPORT_UNIX_FRAME_BYTES_MAX) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    uint8_t proto_ver = frame_bytes[0];
    uint8_t message_type = frame_bytes[1];
    uint16_t payload_bytes_len = (uint16_t)frame_bytes[2] | ((uint16_t)frame_bytes[3] << 8u);

    if (proto_ver != PROTOCOL_VERSION_V1) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }
    if (message_type > 0x7Fu) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }
    if (payload_bytes_len > PROTOCOL_PAYLOAD_BYTES_MAX) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }
    if (frame_bytes_len != TRANSPORT_UNIX_HEADER_BYTES + (size_t)payload_bytes_len) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    message_out->message_type = message_type;
    message_out->payload_bytes_len = payload_bytes_len;
    if (payload_bytes_len > 0u) {
        memcpy(
            message_out->payload_bytes,
            frame_bytes + TRANSPORT_UNIX_HEADER_BYTES,
            payload_bytes_len);
    }

    s61_assert(message_out->message_type <= 0x7Fu);
    s61_assert(message_out->payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);
    s61_assert(
        frame_bytes_len ==
        (size_t)TRANSPORT_UNIX_HEADER_BYTES + (size_t)message_out->payload_bytes_len);
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_unix_send_bytes(
    transport_unix_t *backend,
    const uint8_t *frame_bytes,
    size_t frame_bytes_len)
{
    s61_assert(backend != NULL);
    s61_assert(frame_bytes != NULL);
    s61_assert(backend->peer_fd >= 0);
    s61_assert(frame_bytes_len >= TRANSPORT_UNIX_HEADER_BYTES);
    s61_assert(frame_bytes_len <= TRANSPORT_UNIX_FRAME_BYTES_MAX);

    for (uint32_t retry_index = 0u; retry_index < TRANSPORT_UNIX_EINTR_RETRIES_MAX; retry_index++) {
        ssize_t bytes_sent = send(backend->peer_fd, frame_bytes, frame_bytes_len, MSG_NOSIGNAL);
        if (bytes_sent >= 0) {
            if ((size_t)bytes_sent != frame_bytes_len) {
                return TRANSPORT_STATUS_ERR_IO;
            }
            return TRANSPORT_STATUS_OK;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return TRANSPORT_STATUS_ERR_OVERFLOW;
        }
        if (errno == EPIPE || errno == ECONNRESET || errno == ENOTCONN) {
            transport_unix_close_fd(&backend->peer_fd);
            return TRANSPORT_STATUS_DISCONNECTED;
        }
        return TRANSPORT_STATUS_ERR_IO;
    }
    return TRANSPORT_STATUS_ERR_IO;
}

static transport_status_t transport_unix_send(
    void *context,
    const transport_message_t *message)
{
    s61_assert(context != NULL);
    s61_assert(message != NULL);

    transport_unix_t *backend = (transport_unix_t *)context;
    if (!backend->is_open) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }
    if (backend->is_server && backend->peer_fd < 0) {
        transport_unix_server_try_accept(backend);
    }
    if (backend->peer_fd < 0) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }
    if (message->message_type > 0x7Fu ||
        message->payload_bytes_len > PROTOCOL_PAYLOAD_BYTES_MAX) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    size_t frame_bytes_len = transport_unix_encode_frame(
        message,
        backend->tx_frame_bytes,
        sizeof(backend->tx_frame_bytes));
    return transport_unix_send_bytes(backend, backend->tx_frame_bytes, frame_bytes_len);
}

static transport_status_t transport_unix_recv_bytes(
    transport_unix_t *backend,
    size_t *frame_bytes_len_out)
{
    s61_assert(backend != NULL);
    s61_assert(frame_bytes_len_out != NULL);
    s61_assert(backend->peer_fd >= 0);

    for (uint32_t retry_index = 0u; retry_index < TRANSPORT_UNIX_EINTR_RETRIES_MAX; retry_index++) {
        struct iovec iov;
        iov.iov_base = backend->rx_frame_bytes;
        iov.iov_len = sizeof(backend->rx_frame_bytes);

        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1u;

        ssize_t bytes_read = recvmsg(backend->peer_fd, &msg, 0);
        if (bytes_read > 0) {
            if ((msg.msg_flags & MSG_TRUNC) != 0) {
                return TRANSPORT_STATUS_ERR_MALFORMED;
            }
            *frame_bytes_len_out = (size_t)bytes_read;
            s61_assert(*frame_bytes_len_out <= sizeof(backend->rx_frame_bytes));
            return TRANSPORT_STATUS_OK;
        }
        if (bytes_read == 0) {
            transport_unix_close_fd(&backend->peer_fd);
            return TRANSPORT_STATUS_DISCONNECTED;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return TRANSPORT_STATUS_EMPTY;
        }
        if (errno == ECONNRESET || errno == EPIPE || errno == ENOTCONN) {
            transport_unix_close_fd(&backend->peer_fd);
            return TRANSPORT_STATUS_DISCONNECTED;
        }
        return TRANSPORT_STATUS_ERR_IO;
    }
    return TRANSPORT_STATUS_ERR_IO;
}

static transport_status_t transport_unix_recv(
    void *context,
    transport_message_t *message_out)
{
    s61_assert(context != NULL);
    s61_assert(message_out != NULL);

    transport_unix_t *backend = (transport_unix_t *)context;
    if (!backend->is_open) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }
    if (backend->is_server && backend->peer_fd < 0) {
        transport_unix_server_try_accept(backend);
        if (backend->peer_fd < 0) {
            return TRANSPORT_STATUS_EMPTY;
        }
    }
    if (backend->peer_fd < 0) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }

    size_t frame_bytes_len = 0u;
    transport_status_t read_status = transport_unix_recv_bytes(backend, &frame_bytes_len);
    if (read_status != TRANSPORT_STATUS_OK) {
        return read_status;
    }

    return transport_unix_decode_frame(backend->rx_frame_bytes, frame_bytes_len, message_out);
}

const transport_ops_t transport_unix_ops = {
    .init = transport_unix_init,
    .close = transport_unix_close,
    .poll_fd = transport_unix_poll_fd,
    .recv = transport_unix_recv,
    .send = transport_unix_send
};

void transport_unix_bind(
    transport_unix_t *backend,
    transport_t *transport_out)
{
    s61_assert(backend != NULL);
    s61_assert(transport_out != NULL);

    transport_out->ops = &transport_unix_ops;
    transport_out->context = backend;
}

transport_status_t transport_unix_open_server(
    transport_unix_t *backend,
    const char *socket_path,
    transport_t *transport_out)
{
    s61_assert(backend != NULL);
    s61_assert(transport_out != NULL);

    transport_unix_bind(backend, transport_out);
    transport_unix_config_t config = {
        .socket_path = socket_path,
        .is_server = true
    };
    return transport_init(transport_out, &config);
}

transport_status_t transport_unix_open_client(
    transport_unix_t *backend,
    const char *socket_path,
    transport_t *transport_out)
{
    s61_assert(backend != NULL);
    s61_assert(transport_out != NULL);

    transport_unix_bind(backend, transport_out);
    transport_unix_config_t config = {
        .socket_path = socket_path,
        .is_server = false
    };
    return transport_init(transport_out, &config);
}
