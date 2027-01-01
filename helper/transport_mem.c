#include <string.h>

#include "s61_assert.h"
#include "transport.h"

S61_STATIC_ASSERT(
    TRANSPORT_QUEUE_COUNT_MAX == 64u,
    "In-memory transport queue capacity must be 64 messages");

static void transport_mem_channel_reset(transport_mem_channel_t *channel)
{
    s61_assert(channel != NULL);
    channel->head_index = 0u;
    channel->tail_index = 0u;
    channel->item_count = 0u;
    s61_assert(channel->item_count == 0u);
}

static transport_status_t transport_mem_init(void *context, const void *config)
{
    s61_assert(context != NULL);
    (void)config;

    transport_mem_endpoint_t *endpoint = (transport_mem_endpoint_t *)context;
    s61_assert(endpoint->pair != NULL);
    s61_assert(endpoint->tx_channel != NULL);
    s61_assert(endpoint->rx_channel != NULL);

    transport_mem_channel_reset(&endpoint->pair->channel_a_to_b);
    transport_mem_channel_reset(&endpoint->pair->channel_b_to_a);
    endpoint->pair->is_open = true;
    return TRANSPORT_STATUS_OK;
}

static void transport_mem_close(void *context)
{
    s61_assert(context != NULL);
    transport_mem_endpoint_t *endpoint = (transport_mem_endpoint_t *)context;
    s61_assert(endpoint->pair != NULL);

    endpoint->pair->is_open = false;
}

static int transport_mem_poll_fd(void *context)
{
    s61_assert(context != NULL);
    return -1;
}

static transport_status_t transport_mem_send(
    void *context,
    const transport_message_t *message)
{
    s61_assert(context != NULL);
    s61_assert(message != NULL);

    transport_mem_endpoint_t *endpoint = (transport_mem_endpoint_t *)context;
    s61_assert(endpoint->pair != NULL);
    s61_assert(endpoint->tx_channel != NULL);

    if (!endpoint->pair->is_open) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }
    if (message->message_type > 0x7Fu ||
        message->payload_bytes_len > PROTOCOL_PAYLOAD_BYTES_MAX) {
        return TRANSPORT_STATUS_ERR_MALFORMED;
    }

    transport_mem_channel_t *channel = endpoint->tx_channel;
    s61_assert(channel->item_count <= TRANSPORT_QUEUE_COUNT_MAX);
    s61_assert(channel->tail_index < TRANSPORT_QUEUE_COUNT_MAX);

    if (channel->item_count == TRANSPORT_QUEUE_COUNT_MAX) {
        return TRANSPORT_STATUS_ERR_OVERFLOW;
    }

    transport_message_t *slot = &channel->items[channel->tail_index];
    slot->message_type = message->message_type;
    slot->payload_bytes_len = message->payload_bytes_len;
    if (message->payload_bytes_len > 0u) {
        memcpy(slot->payload_bytes, message->payload_bytes, message->payload_bytes_len);
    }

    channel->tail_index = (channel->tail_index + 1u) % TRANSPORT_QUEUE_COUNT_MAX;
    channel->item_count += 1u;

    s61_assert(channel->item_count <= TRANSPORT_QUEUE_COUNT_MAX);
    return TRANSPORT_STATUS_OK;
}

static transport_status_t transport_mem_recv(
    void *context,
    transport_message_t *message_out)
{
    s61_assert(context != NULL);
    s61_assert(message_out != NULL);

    transport_mem_endpoint_t *endpoint = (transport_mem_endpoint_t *)context;
    s61_assert(endpoint->pair != NULL);
    s61_assert(endpoint->rx_channel != NULL);

    if (!endpoint->pair->is_open) {
        return TRANSPORT_STATUS_DISCONNECTED;
    }

    transport_mem_channel_t *channel = endpoint->rx_channel;
    s61_assert(channel->item_count <= TRANSPORT_QUEUE_COUNT_MAX);
    s61_assert(channel->head_index < TRANSPORT_QUEUE_COUNT_MAX);

    if (channel->item_count == 0u) {
        return TRANSPORT_STATUS_EMPTY;
    }

    const transport_message_t *slot = &channel->items[channel->head_index];
    s61_assert(slot->message_type <= 0x7Fu);
    s61_assert(slot->payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);

    message_out->message_type = slot->message_type;
    message_out->payload_bytes_len = slot->payload_bytes_len;
    if (slot->payload_bytes_len > 0u) {
        memcpy(message_out->payload_bytes, slot->payload_bytes, slot->payload_bytes_len);
    }

    channel->head_index = (channel->head_index + 1u) % TRANSPORT_QUEUE_COUNT_MAX;
    channel->item_count -= 1u;

    s61_assert(channel->item_count < TRANSPORT_QUEUE_COUNT_MAX);
    return TRANSPORT_STATUS_OK;
}

const transport_ops_t transport_mem_ops = {
    .init = transport_mem_init,
    .close = transport_mem_close,
    .poll_fd = transport_mem_poll_fd,
    .recv = transport_mem_recv,
    .send = transport_mem_send
};

void transport_mem_pair_init(
    transport_mem_pair_t *pair,
    transport_t *endpoint_a_out,
    transport_t *endpoint_b_out)
{
    s61_assert(pair != NULL);
    s61_assert(endpoint_a_out != NULL);
    s61_assert(endpoint_b_out != NULL);

    memset(pair, 0, sizeof(*pair));
    transport_mem_channel_reset(&pair->channel_a_to_b);
    transport_mem_channel_reset(&pair->channel_b_to_a);
    pair->is_open = true;

    pair->endpoint_a.pair = pair;
    pair->endpoint_a.tx_channel = &pair->channel_a_to_b;
    pair->endpoint_a.rx_channel = &pair->channel_b_to_a;

    pair->endpoint_b.pair = pair;
    pair->endpoint_b.tx_channel = &pair->channel_b_to_a;
    pair->endpoint_b.rx_channel = &pair->channel_a_to_b;

    endpoint_a_out->ops = &transport_mem_ops;
    endpoint_a_out->context = &pair->endpoint_a;

    endpoint_b_out->ops = &transport_mem_ops;
    endpoint_b_out->context = &pair->endpoint_b;

    s61_assert(pair->is_open);
}
