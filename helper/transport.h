#ifndef S61_TRANSPORT_H
#define S61_TRANSPORT_H

#include <stdbool.h>
#include <stdint.h>

#include "protocol.h"
#include "s61_assert.h"

enum {
    TRANSPORT_QUEUE_COUNT_MAX = 64u,
    TRANSPORT_ALSA_SYM_COUNT = 9u,
    TRANSPORT_ALSA_RECV_EVENTS_MAX = 64u,
    TRANSPORT_ALSA_KEY_EVENTS_MAX = 32u
};

typedef enum {
    TRANSPORT_STATUS_OK = 0,
    TRANSPORT_STATUS_EMPTY = 1,
    TRANSPORT_STATUS_DISCONNECTED = 2,
    TRANSPORT_STATUS_ERR_MALFORMED = 3,
    TRANSPORT_STATUS_ERR_OVERFLOW = 4,
    TRANSPORT_STATUS_ERR_IO = 5
} transport_status_t;

typedef struct {
    uint8_t message_type;
    uint16_t payload_bytes_len;
    uint8_t payload_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];
} transport_message_t;

typedef struct {
    transport_status_t (*init)(void *context, const void *config);
    void (*close)(void *context);
    int (*poll_fd)(void *context);
    transport_status_t (*recv)(void *context, transport_message_t *message_out);
    transport_status_t (*send)(void *context, const transport_message_t *message);
} transport_ops_t;

typedef struct {
    const transport_ops_t *ops;
    void *context;
} transport_t;

static inline transport_status_t transport_init(
    transport_t *transport,
    const void *config)
{
    s61_assert(transport != NULL);
    s61_assert(transport->ops != NULL);
    s61_assert(transport->ops->init != NULL);
    return transport->ops->init(transport->context, config);
}

static inline void transport_close(transport_t *transport)
{
    s61_assert(transport != NULL);
    s61_assert(transport->ops != NULL);
    s61_assert(transport->ops->close != NULL);
    transport->ops->close(transport->context);
}

static inline int transport_poll_fd(const transport_t *transport)
{
    s61_assert(transport != NULL);
    s61_assert(transport->ops != NULL);
    s61_assert(transport->ops->poll_fd != NULL);
    return transport->ops->poll_fd(transport->context);
}

static inline transport_status_t transport_recv(
    transport_t *transport,
    transport_message_t *message_out)
{
    s61_assert(transport != NULL);
    s61_assert(transport->ops != NULL);
    s61_assert(transport->ops->recv != NULL);
    s61_assert(message_out != NULL);
    return transport->ops->recv(transport->context, message_out);
}

static inline transport_status_t transport_send(
    transport_t *transport,
    const transport_message_t *message)
{
    s61_assert(transport != NULL);
    s61_assert(transport->ops != NULL);
    s61_assert(transport->ops->send != NULL);
    s61_assert(message != NULL);
    return transport->ops->send(transport->context, message);
}

/* --- In-memory bidirectional ring-buffer backend (transport_mem.c) --- */

typedef struct {
    uint32_t head_index;
    uint32_t tail_index;
    uint32_t item_count;
    transport_message_t items[TRANSPORT_QUEUE_COUNT_MAX];
} transport_mem_channel_t;

typedef struct transport_mem_pair transport_mem_pair_t;

typedef struct {
    transport_mem_pair_t *pair;
    transport_mem_channel_t *tx_channel;
    transport_mem_channel_t *rx_channel;
} transport_mem_endpoint_t;

struct transport_mem_pair {
    bool is_open;
    transport_mem_channel_t channel_a_to_b;
    transport_mem_channel_t channel_b_to_a;
    transport_mem_endpoint_t endpoint_a;
    transport_mem_endpoint_t endpoint_b;
};

extern const transport_ops_t transport_mem_ops;

void transport_mem_pair_init(
    transport_mem_pair_t *pair,
    transport_t *endpoint_a_out,
    transport_t *endpoint_b_out);

/* --- ALSA Sequencer backend via dlopen (transport_alsa.c) --- */

typedef struct {
    const char *port_name;
    const char *device_name;
} transport_alsa_config_t;

typedef struct {
    void *dl_handle;
    void *api_symbols[TRANSPORT_ALSA_SYM_COUNT];
    void *seq_handle;
    int port_id;
    int poll_fd_cached;
    bool is_open;
    uint8_t tx_frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
} transport_alsa_t;

extern const transport_ops_t transport_alsa_ops;

void transport_alsa_bind(
    transport_alsa_t *alsa,
    transport_t *transport_out);

bool transport_alsa_poll_key_event(
    transport_t *transport,
    uint8_t *note_out,
    bool *is_on_out);

void transport_alsa_try_subscribe_keys(transport_t *transport);

void transport_alsa_set_fixed_velocity(
    transport_t *transport,
    uint8_t velocity);

#endif /* S61_TRANSPORT_H */
