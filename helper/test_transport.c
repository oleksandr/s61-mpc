#include <stdio.h>
#include <string.h>

#include "protocol.h"
#include "s61_assert.h"
#include "transport.h"

static void make_message(
    transport_message_t *message_out,
    uint8_t message_type,
    uint16_t payload_bytes_len,
    uint8_t seed_byte)
{
    s61_assert(message_out != NULL);
    s61_assert(payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX);

    message_out->message_type = message_type;
    message_out->payload_bytes_len = payload_bytes_len;
    for (uint16_t index = 0u; index < payload_bytes_len; index++) {
        message_out->payload_bytes[index] = (uint8_t)((seed_byte + index * 17u) & 0xFFu);
    }
}

static void test_mem_bidirectional_and_empty(void)
{
    transport_mem_pair_t pair;
    transport_t side_a;
    transport_t side_b;
    transport_mem_pair_init(&pair, &side_a, &side_b);

    s61_assert(transport_poll_fd(&side_a) == -1);
    s61_assert(transport_poll_fd(&side_b) == -1);

    transport_message_t received;
    s61_assert(transport_recv(&side_a, &received) == TRANSPORT_STATUS_EMPTY);
    s61_assert(transport_recv(&side_b, &received) == TRANSPORT_STATUS_EMPTY);

    transport_message_t msg_a_to_b;
    transport_message_t msg_b_to_a;
    make_message(&msg_a_to_b, MSG_STATE_TRANSPORT, 12u, 0x10u);
    make_message(&msg_b_to_a, MSG_CMD_PRESS_BUTTON, 4u, 0x90u);

    s61_assert(transport_send(&side_a, &msg_a_to_b) == TRANSPORT_STATUS_OK);
    s61_assert(transport_send(&side_b, &msg_b_to_a) == TRANSPORT_STATUS_OK);

    s61_assert(transport_recv(&side_b, &received) == TRANSPORT_STATUS_OK);
    s61_assert(received.message_type == MSG_STATE_TRANSPORT);
    s61_assert(received.payload_bytes_len == 12u);
    s61_assert(memcmp(received.payload_bytes, msg_a_to_b.payload_bytes, 12u) == 0);
    s61_assert(transport_recv(&side_b, &received) == TRANSPORT_STATUS_EMPTY);

    s61_assert(transport_recv(&side_a, &received) == TRANSPORT_STATUS_OK);
    s61_assert(received.message_type == MSG_CMD_PRESS_BUTTON);
    s61_assert(received.payload_bytes_len == 4u);
    s61_assert(memcmp(received.payload_bytes, msg_b_to_a.payload_bytes, 4u) == 0);
    s61_assert(transport_recv(&side_a, &received) == TRANSPORT_STATUS_EMPTY);
}

static void test_mem_overflow_and_wraparound(void)
{
    transport_mem_pair_t pair;
    transport_t side_a;
    transport_t side_b;
    transport_mem_pair_init(&pair, &side_a, &side_b);

    transport_message_t outgoing;
    transport_message_t incoming;

    for (uint32_t seq = 0u; seq < TRANSPORT_QUEUE_COUNT_MAX; seq++) {
        make_message(&outgoing, MSG_PING, 8u, (uint8_t)seq);
        s61_assert(transport_send(&side_a, &outgoing) == TRANSPORT_STATUS_OK);
    }

    make_message(&outgoing, MSG_PING, 8u, 0xFFu);
    s61_assert(transport_send(&side_a, &outgoing) == TRANSPORT_STATUS_ERR_OVERFLOW);

    for (uint32_t seq = 0u; seq < 200u; seq++) {
        s61_assert(transport_recv(&side_b, &incoming) == TRANSPORT_STATUS_OK);
        s61_assert(incoming.message_type == MSG_PING);
        s61_assert(incoming.payload_bytes_len == 8u);
        s61_assert(incoming.payload_bytes[0] == (uint8_t)(seq & 0xFFu));

        uint32_t next_seq = seq + TRANSPORT_QUEUE_COUNT_MAX;
        make_message(&outgoing, MSG_PING, 8u, (uint8_t)(next_seq & 0xFFu));
        s61_assert(transport_send(&side_a, &outgoing) == TRANSPORT_STATUS_OK);
    }

    for (uint32_t seq = 200u; seq < 200u + TRANSPORT_QUEUE_COUNT_MAX; seq++) {
        s61_assert(transport_recv(&side_b, &incoming) == TRANSPORT_STATUS_OK);
        s61_assert(incoming.payload_bytes[0] == (uint8_t)(seq & 0xFFu));
    }
    s61_assert(transport_recv(&side_b, &incoming) == TRANSPORT_STATUS_EMPTY);
}

static void test_mem_malformed_and_disconnect(void)
{
    transport_mem_pair_t pair;
    transport_t side_a;
    transport_t side_b;
    transport_mem_pair_init(&pair, &side_a, &side_b);

    transport_message_t bad_type_msg;
    make_message(&bad_type_msg, 0x80u, 2u, 0x01u);
    s61_assert(transport_send(&side_a, &bad_type_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    transport_message_t bad_len_msg;
    bad_len_msg.message_type = MSG_HELLO;
    bad_len_msg.payload_bytes_len = PROTOCOL_PAYLOAD_BYTES_MAX + 1u;
    s61_assert(transport_send(&side_a, &bad_len_msg) == TRANSPORT_STATUS_ERR_MALFORMED);

    transport_close(&side_a);

    transport_message_t ok_msg;
    make_message(&ok_msg, MSG_HELLO, 0u, 0u);
    s61_assert(transport_send(&side_a, &ok_msg) == TRANSPORT_STATUS_DISCONNECTED);
    s61_assert(transport_recv(&side_b, &ok_msg) == TRANSPORT_STATUS_DISCONNECTED);

    s61_assert(transport_init(&side_a, NULL) == TRANSPORT_STATUS_OK);
    s61_assert(transport_send(&side_a, &ok_msg) == TRANSPORT_STATUS_OK);
    s61_assert(transport_recv(&side_b, &ok_msg) == TRANSPORT_STATUS_OK);
}

static void test_paired_protocol_and_transport_invariants(void)
{
    transport_mem_pair_t pair;
    transport_t side_a;
    transport_t side_b;
    transport_mem_pair_init(&pair, &side_a, &side_b);

    const uint16_t lengths[] = {0u, 1u, 6u, 7u, 8u, 14u, 15u, 255u, PROTOCOL_PAYLOAD_BYTES_MAX};
    for (size_t idx = 0u; idx < sizeof(lengths) / sizeof(lengths[0]); idx++) {
        uint16_t payload_len = lengths[idx];
        transport_message_t sent;
        make_message(&sent, (uint8_t)(MSG_HELLO + (idx % 16u)), payload_len, (uint8_t)(idx * 9u));

        uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
        size_t frame_bytes_len = 0u;
        s61_assert(
            protocol_sysex_encode(
                sent.message_type,
                sent.payload_bytes,
                sent.payload_bytes_len,
                frame_bytes,
                sizeof(frame_bytes),
                &frame_bytes_len) == PROTOCOL_STATUS_OK);

        s61_assert(transport_send(&side_a, &sent) == TRANSPORT_STATUS_OK);

        transport_message_t received;
        s61_assert(transport_recv(&side_b, &received) == TRANSPORT_STATUS_OK);

        uint8_t decoded_type = 0u;
        uint8_t decoded_payload[PROTOCOL_PAYLOAD_BYTES_MAX];
        size_t decoded_bytes_len = 0u;
        s61_assert(
            protocol_sysex_decode(
                frame_bytes,
                frame_bytes_len,
                &decoded_type,
                decoded_payload,
                sizeof(decoded_payload),
                &decoded_bytes_len) == PROTOCOL_STATUS_OK);

        s61_assert(received.message_type == decoded_type);
        s61_assert(received.payload_bytes_len == decoded_bytes_len);
        if (payload_len > 0u) {
            s61_assert(memcmp(received.payload_bytes, decoded_payload, payload_len) == 0);
        }
    }
}

static void test_alsa_unopened_state(void)
{
    transport_alsa_t alsa;
    transport_t transport;
    transport_alsa_bind(&alsa, &transport);

    s61_assert(transport_poll_fd(&transport) == -1);

    transport_message_t msg;
    make_message(&msg, MSG_PING, 0u, 0u);
    s61_assert(transport_send(&transport, &msg) == TRANSPORT_STATUS_DISCONNECTED);
    s61_assert(transport_recv(&transport, &msg) == TRANSPORT_STATUS_DISCONNECTED);

    uint8_t note = 0xFFu;
    bool is_on = true;
    s61_assert(!transport_alsa_poll_key_event(&transport, &note, &is_on));
    s61_assert(note == 0xFFu);
    s61_assert(is_on);

    transport_alsa_try_subscribe_keys(&transport);
    transport_alsa_set_fixed_velocity(&transport, 0u);
    transport_alsa_set_fixed_velocity(&transport, 64u);
    transport_alsa_set_fixed_velocity(&transport, 127u);
    transport_alsa_set_fixed_velocity(&transport, 255u);

    transport_close(&transport);
    s61_assert(transport_poll_fd(&transport) == -1);
}

static void test_alsa_key_and_velocity_noops(void)
{
    uint8_t note = 42u;
    bool is_on = true;

    /* NULL transport and NULL output pointers must be safe no-ops. */
    s61_assert(!transport_alsa_poll_key_event(NULL, &note, &is_on));
    s61_assert(!transport_alsa_poll_key_event(NULL, NULL, NULL));
    transport_alsa_try_subscribe_keys(NULL);
    transport_alsa_set_fixed_velocity(NULL, 0u);
    transport_alsa_set_fixed_velocity(NULL, 127u);
    transport_alsa_set_fixed_velocity(NULL, 200u);

    /* Non-ALSA (memory) transport must be a safe no-op. */
    transport_mem_pair_t pair;
    transport_t side_a;
    transport_t side_b;
    transport_mem_pair_init(&pair, &side_a, &side_b);

    s61_assert(!transport_alsa_poll_key_event(&side_a, &note, &is_on));
    s61_assert(!transport_alsa_poll_key_event(&side_a, NULL, &is_on));
    s61_assert(!transport_alsa_poll_key_event(&side_a, &note, NULL));
    s61_assert(note == 42u);
    s61_assert(is_on);

    transport_alsa_try_subscribe_keys(&side_a);
    transport_alsa_set_fixed_velocity(&side_a, 0u);
    transport_alsa_set_fixed_velocity(&side_a, 64u);
    transport_alsa_set_fixed_velocity(&side_a, 127u);
    transport_alsa_set_fixed_velocity(&side_a, 255u);

    /* Partially initialized transport_t with NULL context must be a safe no-op. */
    transport_t null_ctx = {.ops = &transport_alsa_ops, .context = NULL};
    s61_assert(!transport_alsa_poll_key_event(&null_ctx, &note, &is_on));
    transport_alsa_try_subscribe_keys(&null_ctx);
    transport_alsa_set_fixed_velocity(&null_ctx, 127u);
}

int main(void)
{
    test_mem_bidirectional_and_empty();
    test_mem_overflow_and_wraparound();
    test_mem_malformed_and_disconnect();
    test_paired_protocol_and_transport_invariants();
    test_alsa_unopened_state();
    test_alsa_key_and_velocity_noops();
    (void)printf("PASS  test_transport (all 6 suites)\n");
    return 0;
}
