#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app/app_controller.h"
#include "app/app_daemon.h"
#include "app/app_lights.h"
#include "app/app_options.h"
#include "app/app_runtime.h"
#include "protocol.h"
#include "protocol_layouts.h"
#include "s61_assert.h"
#include "screens.h"
#include "transport.h"

enum {
    PROP_CODEC_CASES = 5000u,
    PROP_FUZZ_CASES = 5000u,
    PROP_OPTIONS_CASES = 3000u,
    PROP_LIGHTS_STEPS = 5000u,
    PROP_CONTROLLER_STEPS = 5000u,
    PROP_DAEMON_HID_CASES = 3000u,
    PROP_SEMANTICS_CASES = 2000u,
    PROP_SUPERVISOR_CASES = 2000u,
    PROP_PERSISTENCE_CASES = 100u,

    PROP_FUZZ_BYTES_MAX = 620u,
    PROP_OPTIONS_RESET_INTERVAL = 200u,
    PROP_DRAIN_MESSAGES_MAX = TRANSPORT_QUEUE_COUNT_MAX + 8u,
    PROP_CONTROLLER_INCOMING_MAX = 7u
};

static const uint64_t PROP_DEFAULT_SEED = 0x706274533631ULL;

typedef struct {
    uint64_t state;
} prng_t;

typedef struct {
    const char *property_name;
    uint64_t seed;
    uint32_t case_index;
} prop_ctx_t;

typedef struct {
    uint8_t key_count;
    uint8_t base_midi_note;
    uint8_t buttons[APP_LIGHTS_BUTTON_COUNT];
    uint8_t last_button_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t note_colors[APP_MIDI_NOTE_COUNT];
    bool note_held[APP_MIDI_NOTE_COUNT];
    uint8_t last_key_report[APP_LIGHTS_KEY_REPORT_BYTES];
} lights_oracle_t;

typedef struct {
    const prop_ctx_t *prop_ctx;
    uint32_t emitted_slot_count;
} slot_verify_ctx_t;

S61_STATIC_ASSERT(
    (unsigned)PROP_FUZZ_BYTES_MAX > (unsigned)PROTOCOL_SYSEX_BYTES_MAX,
    "Fuzz buffer must exceed max valid SysEx frame size");

_Noreturn static void prop_fail(
    const prop_ctx_t *ctx,
    const char *file_path,
    int line_number,
    const char *condition_text)
{
    s61_assert(ctx != NULL);
    s61_assert(ctx->property_name != NULL);

    (void)fprintf(
        stderr,
        "PROPERTY FAILED [%s] seed=0x%" PRIx64 " (%" PRIu64 ") case=%" PRIu32 " at %s:%d: %s\n",
        ctx->property_name,
        ctx->seed,
        ctx->seed,
        ctx->case_index,
        file_path,
        line_number,
        condition_text);
    (void)fflush(stderr);
    abort();
}

#define PROP_CHECK(cond, ctx_ptr)                                           \
    do {                                                                    \
        if (!(cond)) {                                                      \
            prop_fail((ctx_ptr), __FILE__, __LINE__, #cond);                \
        }                                                                   \
    } while (0)

static void prng_init(prng_t *prng, uint64_t seed);
static uint64_t prng_next_u64(prng_t *prng);
static uint32_t prng_range_u32(prng_t *prng, uint32_t bound_exclusive);
static bool prng_bool(prng_t *prng);
static void prng_fill_bytes(prng_t *prng, uint8_t *target_bytes, size_t target_bytes_len);

static uint64_t parse_seed_arg(int argc, char **argv);
static void prop_run_codec_bijectivity(uint64_t seed);
static void prop_run_decoder_fuzz_totality(uint64_t seed);
static void prop_run_options_invariants(uint64_t seed);
static void prop_run_lights_oracle(uint64_t seed, uint8_t key_count, const char *prop_name);
static void prop_run_controller_invariants(uint64_t seed);
static void prop_run_daemon_hid_invariants(uint64_t seed);
static void prop_run_controller_semantics(uint64_t seed);
static void prop_run_supervisor_invariants(uint64_t seed);
static void prop_run_options_persistence(uint64_t seed);

int main(int argc, char **argv)
{
    uint64_t seed = parse_seed_arg(argc, argv);
    s61_assert(seed != 0u);

    clock_t start_ticks = clock();

    prop_run_codec_bijectivity(seed);
    prop_run_decoder_fuzz_totality(seed);
    prop_run_options_invariants(seed);
    prop_run_lights_oracle(seed, APP_KEY_COUNT_S61, "lights_oracle_s61");
    prop_run_lights_oracle(seed, APP_KEY_COUNT_S49, "lights_oracle_s49");
    prop_run_controller_invariants(seed);
    prop_run_daemon_hid_invariants(seed);
    prop_run_controller_semantics(seed);
    prop_run_supervisor_invariants(seed);
    prop_run_options_persistence(seed);

    clock_t end_ticks = clock();
    double elapsed_ms = 0.0;
    if (start_ticks != (clock_t)-1 && end_ticks != (clock_t)-1) {
        elapsed_ms = ((double)(end_ticks - start_ticks) * 1000.0) / (double)CLOCKS_PER_SEC;
    }

    (void)printf(
        "PASS test_properties seed=0x%" PRIx64 " "
        "codec=%u fuzz=%u options=%u lights_s61=%u lights_s49=%u controller=%u "
        "daemon_hid=%u semantics=%u supervisor=%u persist=%u elapsed_ms=%.2f\n",
        seed,
        (unsigned)PROP_CODEC_CASES,
        (unsigned)PROP_FUZZ_CASES,
        (unsigned)PROP_OPTIONS_CASES,
        (unsigned)PROP_LIGHTS_STEPS,
        (unsigned)PROP_LIGHTS_STEPS,
        (unsigned)PROP_CONTROLLER_STEPS,
        (unsigned)PROP_DAEMON_HID_CASES,
        (unsigned)PROP_SEMANTICS_CASES,
        (unsigned)PROP_SUPERVISOR_CASES,
        (unsigned)PROP_PERSISTENCE_CASES,
        elapsed_ms);
    return 0;
}

static uint64_t parse_seed_arg(int argc, char **argv)
{
    s61_assert(argc >= 1);
    s61_assert(argv != NULL);

    if (argc < 2 || argv[1] == NULL || argv[1][0] == '\0') {
        return PROP_DEFAULT_SEED;
    }

    char *end_ptr = NULL;
    unsigned long long parsed = strtoull(argv[1], &end_ptr, 0);
    if (end_ptr == NULL || *end_ptr != '\0' || parsed == 0ULL) {
        (void)fprintf(stderr, "Invalid seed argument '%s'; must be non-zero u64.\n", argv[1]);
        abort();
    }
    return (uint64_t)parsed;
}

/* --- Deterministic xorshift64* PRNG --- */

static void prng_init(prng_t *prng, uint64_t seed)
{
    s61_assert(prng != NULL);
    s61_assert(seed != 0u);
    prng->state = seed;
}

static uint64_t prng_next_u64(prng_t *prng)
{
    s61_assert(prng != NULL);
    s61_assert(prng->state != 0u);

    uint64_t x = prng->state;
    x ^= x >> 12u;
    x ^= x << 25u;
    x ^= x >> 27u;
    prng->state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

static uint32_t prng_range_u32(prng_t *prng, uint32_t bound_exclusive)
{
    s61_assert(prng != NULL);
    s61_assert(bound_exclusive > 0u);

    return (uint32_t)(prng_next_u64(prng) % (uint64_t)bound_exclusive);
}

static bool prng_bool(prng_t *prng)
{
    s61_assert(prng != NULL);
    s61_assert(prng->state != 0u);

    return (prng_next_u64(prng) & 1u) != 0u;
}

static void prng_fill_bytes(prng_t *prng, uint8_t *target_bytes, size_t target_bytes_len)
{
    s61_assert(prng != NULL);
    s61_assert(target_bytes_len == 0u || target_bytes != NULL);

    for (size_t index = 0u; index < target_bytes_len; index++) {
        target_bytes[index] = (uint8_t)(prng_next_u64(prng) & 0xFFu);
    }
}

/* --- Property 1: Protocol Codec Bijectivity --- */

static void prop_verify_canonical_frame(
    const prop_ctx_t *ctx,
    const uint8_t *frame_bytes,
    size_t frame_bytes_len)
{
    s61_assert(ctx != NULL);
    s61_assert(frame_bytes != NULL);

    PROP_CHECK(frame_bytes_len >= PROTOCOL_SYSEX_OVERHEAD_BYTES, ctx);
    PROP_CHECK(frame_bytes_len <= PROTOCOL_SYSEX_BYTES_MAX, ctx);
    PROP_CHECK(frame_bytes[0] == PROTOCOL_SYSEX_START, ctx);
    PROP_CHECK(frame_bytes[frame_bytes_len - 1u] == PROTOCOL_SYSEX_END, ctx);

    for (size_t index = 1u; index + 1u < frame_bytes_len; index++) {
        PROP_CHECK(frame_bytes[index] < 0x80u, ctx);
    }
}

static void prop_run_codec_bijectivity(uint64_t seed)
{
    s61_assert(seed != 0u);

    static const size_t edge_lengths[6] = {0u, 1u, 7u, 8u, 511u, PROTOCOL_PAYLOAD_BYTES_MAX};
    prng_t prng;
    prng_init(&prng, seed ^ 0x1111111111111111ULL);

    uint8_t payload_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];
    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    uint8_t decoded_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];

    for (uint32_t case_index = 0u; case_index < PROP_CODEC_CASES; case_index++) {
        prop_ctx_t ctx = {"protocol_codec_bijectivity", seed, case_index};

        uint8_t message_type = (uint8_t)prng_range_u32(&prng, 0x80u);
        size_t payload_bytes_len = (case_index < 6u)
            ? edge_lengths[case_index]
            : (size_t)prng_range_u32(&prng, PROTOCOL_PAYLOAD_BYTES_MAX + 1u);
        prng_fill_bytes(&prng, payload_bytes, payload_bytes_len);

        size_t frame_bytes_len = 0u;
        protocol_status_t enc_status = protocol_sysex_encode(
            message_type,
            payload_bytes,
            payload_bytes_len,
            frame_bytes,
            sizeof(frame_bytes),
            &frame_bytes_len);
        PROP_CHECK(enc_status == PROTOCOL_STATUS_OK, &ctx);
        PROP_CHECK(
            frame_bytes_len ==
                PROTOCOL_SYSEX_OVERHEAD_BYTES + protocol_packed_bytes_len(payload_bytes_len),
            &ctx);
        prop_verify_canonical_frame(&ctx, frame_bytes, frame_bytes_len);

        uint8_t decoded_type = 0xFFu;
        size_t decoded_bytes_len = 0u;
        protocol_status_t dec_status = protocol_sysex_decode(
            frame_bytes,
            frame_bytes_len,
            &decoded_type,
            decoded_bytes,
            sizeof(decoded_bytes),
            &decoded_bytes_len);
        PROP_CHECK(dec_status == PROTOCOL_STATUS_OK, &ctx);
        PROP_CHECK(decoded_type == message_type, &ctx);
        PROP_CHECK(decoded_bytes_len == payload_bytes_len, &ctx);
        if (payload_bytes_len > 0u) {
            PROP_CHECK(memcmp(decoded_bytes, payload_bytes, payload_bytes_len) == 0, &ctx);
        }
    }
    s61_assert(prng.state != 0u);
}

/* --- Property 2: Protocol Decoder Fuzz Totality --- */

static size_t prop_fuzz_build_mutated_frame(
    prng_t *prng,
    uint8_t *target_bytes,
    size_t target_bytes_cap)
{
    s61_assert(prng != NULL);
    s61_assert(target_bytes != NULL);
    s61_assert(target_bytes_cap >= PROP_FUZZ_BYTES_MAX);

    uint8_t payload_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t payload_bytes_len = (size_t)prng_range_u32(prng, PROTOCOL_PAYLOAD_BYTES_MAX + 1u);
    uint8_t message_type = (uint8_t)prng_range_u32(prng, 0x80u);
    prng_fill_bytes(prng, payload_bytes, payload_bytes_len);

    size_t frame_bytes_len = 0u;
    protocol_status_t status = protocol_sysex_encode(
        message_type,
        payload_bytes,
        payload_bytes_len,
        target_bytes,
        PROTOCOL_SYSEX_BYTES_MAX,
        &frame_bytes_len);
    s61_assert(status == PROTOCOL_STATUS_OK);

    uint32_t mutation_kind = prng_range_u32(prng, 6u);
    if (mutation_kind == 0u) {
        uint32_t flip_count = 1u + prng_range_u32(prng, 4u);
        for (uint32_t flip = 0u; flip < flip_count; flip++) {
            size_t byte_pos = (size_t)prng_range_u32(prng, (uint32_t)frame_bytes_len);
            uint8_t bit_mask = (uint8_t)(1u << prng_range_u32(prng, 8u));
            target_bytes[byte_pos] ^= bit_mask;
        }
    } else if (mutation_kind == 1u) {
        frame_bytes_len = (size_t)prng_range_u32(prng, (uint32_t)frame_bytes_len);
    } else if (mutation_kind == 2u) {
        size_t interior_pos = 1u + (size_t)prng_range_u32(prng, (uint32_t)(frame_bytes_len - 2u));
        target_bytes[interior_pos] |= 0x80u;
    } else if (mutation_kind == 3u) {
        target_bytes[5] = (uint8_t)(PROTOCOL_VERSION_V1 + 1u + prng_range_u32(prng, 120u));
        if (prng_bool(prng)) {
            target_bytes[6] |= 0x80u;
        }
    } else if (mutation_kind == 4u) {
        size_t extra_max = target_bytes_cap - frame_bytes_len;
        if (extra_max > 0u) {
            size_t extra_len = 1u + (size_t)prng_range_u32(prng, (uint32_t)extra_max);
            prng_fill_bytes(prng, target_bytes + frame_bytes_len, extra_len);
            frame_bytes_len += extra_len;
        }
    } else {
        target_bytes[prng_range_u32(prng, 5u)] ^= 0x55u;
    }

    s61_assert(frame_bytes_len <= target_bytes_cap);
    return frame_bytes_len;
}

static void prop_fuzz_verify_accepted_payload(
    const prop_ctx_t *ctx,
    uint8_t decoded_type,
    const uint8_t *decoded_bytes,
    size_t decoded_bytes_len)
{
    s61_assert(ctx != NULL);
    s61_assert(decoded_bytes != NULL);

    PROP_CHECK(decoded_type <= 0x7Fu, ctx);
    PROP_CHECK(decoded_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX, ctx);

    uint8_t canonical_frame[PROTOCOL_SYSEX_BYTES_MAX];
    size_t canonical_frame_len = 0u;
    protocol_status_t reenc_status = protocol_sysex_encode(
        decoded_type,
        decoded_bytes,
        decoded_bytes_len,
        canonical_frame,
        sizeof(canonical_frame),
        &canonical_frame_len);
    PROP_CHECK(reenc_status == PROTOCOL_STATUS_OK, ctx);
    prop_verify_canonical_frame(ctx, canonical_frame, canonical_frame_len);

    uint8_t roundtrip_type = 0xFFu;
    uint8_t roundtrip_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];
    size_t roundtrip_len = 0u;
    protocol_status_t redec_status = protocol_sysex_decode(
        canonical_frame,
        canonical_frame_len,
        &roundtrip_type,
        roundtrip_bytes,
        sizeof(roundtrip_bytes),
        &roundtrip_len);
    PROP_CHECK(redec_status == PROTOCOL_STATUS_OK, ctx);
    PROP_CHECK(roundtrip_type == decoded_type, ctx);
    PROP_CHECK(roundtrip_len == decoded_bytes_len, ctx);
    if (decoded_bytes_len > 0u) {
        PROP_CHECK(memcmp(roundtrip_bytes, decoded_bytes, decoded_bytes_len) == 0, ctx);
    }
}

static void prop_run_decoder_fuzz_totality(uint64_t seed)
{
    s61_assert(seed != 0u);

    prng_t prng;
    prng_init(&prng, seed ^ 0x2222222222222222ULL);

    uint8_t fuzz_bytes[PROP_FUZZ_BYTES_MAX];
    uint8_t decoded_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];

    for (uint32_t case_index = 0u; case_index < PROP_FUZZ_CASES; case_index++) {
        prop_ctx_t ctx = {"protocol_decoder_fuzz_totality", seed, case_index};

        size_t fuzz_bytes_len = 0u;
        if ((case_index & 1u) == 0u) {
            fuzz_bytes_len = (size_t)prng_range_u32(&prng, PROP_FUZZ_BYTES_MAX + 1u);
            prng_fill_bytes(&prng, fuzz_bytes, fuzz_bytes_len);
        } else {
            fuzz_bytes_len = prop_fuzz_build_mutated_frame(&prng, fuzz_bytes, sizeof(fuzz_bytes));
        }

        uint8_t decoded_type = 0xFFu;
        size_t decoded_bytes_len = 0u;
        protocol_status_t dec_status = protocol_sysex_decode(
            fuzz_bytes,
            fuzz_bytes_len,
            &decoded_type,
            decoded_bytes,
            sizeof(decoded_bytes),
            &decoded_bytes_len);
        PROP_CHECK((unsigned)dec_status <= (unsigned)PROTOCOL_STATUS_ERR_BAD_TYPE, &ctx);

        if (dec_status == PROTOCOL_STATUS_OK) {
            prop_fuzz_verify_accepted_payload(&ctx, decoded_type, decoded_bytes, decoded_bytes_len);
        }
    }
    s61_assert(prng.state != 0u);
}

/* --- Property 3: Options State & Codec Invariants --- */

static void prop_options_verify_sync_roundtrip(const prop_ctx_t *ctx, const app_options_t *options)
{
    s61_assert(ctx != NULL);
    s61_assert(options != NULL);

    uint8_t sync_bytes[APP_OPTIONS_SYNC_BYTES_MAX];
    uint16_t sync_bytes_len = 0u;
    app_options_status_t enc_status = app_options_encode_sync(
        options,
        sync_bytes,
        (uint16_t)sizeof(sync_bytes),
        &sync_bytes_len);
    PROP_CHECK(enc_status == APP_OPTIONS_OK, ctx);
    PROP_CHECK(sync_bytes_len == APP_OPTIONS_SYNC_BYTES_MAX, ctx);

    app_options_t decoded;
    app_options_init(&decoded);
    app_options_status_t dec_status = app_options_decode_sync(&decoded, sync_bytes, sync_bytes_len);
    PROP_CHECK(dec_status == APP_OPTIONS_OK, ctx);
    /* MSG_SETUP_OPTIONS_SYNC only carries the original APP_OPTION_SYNC_COUNT_MAX slots
     * (app_options.h); options past that stay local and never round-trip here. */
    PROP_CHECK(memcmp(decoded.values, options->values, APP_OPTION_SYNC_COUNT_MAX) == 0, ctx);

    uint8_t reencoded_bytes[APP_OPTIONS_SYNC_BYTES_MAX];
    uint16_t reencoded_bytes_len = 0u;
    app_options_status_t reenc_status = app_options_encode_sync(
        &decoded,
        reencoded_bytes,
        (uint16_t)sizeof(reencoded_bytes),
        &reencoded_bytes_len);
    PROP_CHECK(reenc_status == APP_OPTIONS_OK, ctx);
    PROP_CHECK(reencoded_bytes_len == sync_bytes_len, ctx);
    PROP_CHECK(memcmp(reencoded_bytes, sync_bytes, sync_bytes_len) == 0, ctx);
}

static void prop_options_apply_case(
    const prop_ctx_t *ctx,
    prng_t *prng,
    app_options_t *options)
{
    s61_assert(ctx != NULL);
    s61_assert(prng != NULL);
    s61_assert(options != NULL);

    app_options_t snapshot = *options;
    uint32_t mode = prng_range_u32(prng, 3u);

    if (mode == 0u) {
        uint8_t bad_index = (uint8_t)(
            APP_OPTION_COUNT_MAX + prng_range_u32(prng, 256u - APP_OPTION_COUNT_MAX));
        uint8_t any_value = (uint8_t)prng_range_u32(prng, 256u);
        app_options_status_t status = app_options_set(options, bad_index, any_value);
        PROP_CHECK(status == APP_OPTIONS_ERR_RANGE, ctx);
        PROP_CHECK(memcmp(options, &snapshot, sizeof(*options)) == 0, ctx);
    } else if (mode == 1u) {
        uint8_t option_index = (uint8_t)prng_range_u32(prng, APP_OPTION_COUNT_MAX);
        const app_option_spec_t *spec = app_options_spec(option_index);
        uint32_t above_min = (uint32_t)spec->value_max + 1u;
        uint8_t bad_value = (uint8_t)(above_min + prng_range_u32(prng, 256u - above_min));
        app_options_status_t status = app_options_set(options, option_index, bad_value);
        PROP_CHECK(status == APP_OPTIONS_ERR_RANGE, ctx);
        PROP_CHECK(memcmp(options, &snapshot, sizeof(*options)) == 0, ctx);
    } else {
        uint8_t option_index = (uint8_t)prng_range_u32(prng, APP_OPTION_COUNT_MAX);
        const app_option_spec_t *spec = app_options_spec(option_index);
        uint32_t span = (uint32_t)(spec->value_max - spec->value_min) + 1u;
        uint8_t valid_value = (uint8_t)(spec->value_min + prng_range_u32(prng, span));
        app_options_status_t status = app_options_set(options, option_index, valid_value);
        PROP_CHECK(status == APP_OPTIONS_OK, ctx);
        PROP_CHECK(app_options_get(options, option_index) == valid_value, ctx);
        if (snapshot.values[option_index] != valid_value) {
            PROP_CHECK(app_options_is_dirty(options), ctx);
        }
    }
}

static void prop_run_options_invariants(uint64_t seed)
{
    s61_assert(seed != 0u);

    prng_t prng;
    prng_init(&prng, seed ^ 0x3333333333333333ULL);

    app_options_t options;
    app_options_init(&options);

    for (uint32_t case_index = 0u; case_index < PROP_OPTIONS_CASES; case_index++) {
        prop_ctx_t ctx = {"options_state_and_codec", seed, case_index};

        if (case_index > 0u && (case_index % PROP_OPTIONS_RESET_INTERVAL) == 0u) {
            app_options_init(&options);
            PROP_CHECK(!app_options_is_dirty(&options), &ctx);
        }

        prop_options_apply_case(&ctx, &prng, &options);
        prop_options_verify_sync_roundtrip(&ctx, &options);
    }
    s61_assert(prng.state != 0u);
}

/* --- Property 4: Lights Differential Reference-Model Oracle --- */

static void lights_oracle_init(lights_oracle_t *oracle, uint8_t key_count, uint8_t base_midi_note)
{
    s61_assert(oracle != NULL);
    s61_assert(key_count == APP_KEY_COUNT_S49 || key_count == APP_KEY_COUNT_S61);
    s61_assert(base_midi_note < APP_MIDI_NOTE_COUNT);

    (void)memset(oracle, 0, sizeof(*oracle));
    oracle->key_count = key_count;
    oracle->base_midi_note = base_midi_note;
    oracle->last_button_report[0] = APP_LIGHTS_BUTTON_REPORT_ID;
    oracle->last_key_report[0] = APP_LIGHTS_KEY_REPORT_ID;
}

static uint8_t lights_oracle_map_key_color(uint8_t color_value, bool is_held)
{
    s61_assert(color_value <= APP_LIGHTS_NOTE_COLOR_MAX);

    uint8_t result = color_value;
    if (color_value >= 124u) {
        result = is_held ? 55u : (uint8_t)(44u + (color_value - 124u));
    } else if (color_value == 123u) {
        result = is_held ? 55u : 31u;
    } else if (color_value >= 72u) {
        uint8_t offset = (uint8_t)(color_value - 72u);
        uint8_t hue = (uint8_t)((offset / 3u) + 1u);
        uint8_t bri = is_held ? 3u : (uint8_t)(offset % 3u);
        result = (uint8_t)(hue * 4u + bri);
    } else if (color_value >= 4u && is_held) {
        uint8_t bri = (uint8_t)(color_value & 3u);
        result = (bri < 3u) ? (uint8_t)((color_value & 0xFCu) | 3u) : 71u;
    }

    s61_assert(result <= APP_LIGHTS_COLOR_DIRECT_MAX);
    return result;
}

static bool lights_oracle_build_button(
    lights_oracle_t *oracle,
    uint8_t out_report[APP_LIGHTS_BUTTON_REPORT_BYTES],
    bool force)
{
    s61_assert(oracle != NULL);
    s61_assert(out_report != NULL);

    uint8_t candidate[APP_LIGHTS_BUTTON_REPORT_BYTES];
    (void)memset(candidate, 0, sizeof(candidate));
    candidate[0] = APP_LIGHTS_BUTTON_REPORT_ID;
    for (uint8_t idx = 0u; idx < APP_LIGHTS_BUTTON_COUNT; idx++) {
        candidate[1u + idx] = oracle->buttons[idx];
    }

    if (!force && memcmp(candidate, oracle->last_button_report, sizeof(candidate)) == 0) {
        return false;
    }

    (void)memcpy(oracle->last_button_report, candidate, sizeof(candidate));
    (void)memcpy(out_report, candidate, sizeof(candidate));
    return true;
}

static bool lights_oracle_build_key(
    lights_oracle_t *oracle,
    uint8_t out_report[APP_LIGHTS_KEY_REPORT_BYTES],
    bool force)
{
    s61_assert(oracle != NULL);
    s61_assert(out_report != NULL);

    uint8_t candidate[APP_LIGHTS_KEY_REPORT_BYTES];
    (void)memset(candidate, 0, sizeof(candidate));
    candidate[0] = APP_LIGHTS_KEY_REPORT_ID;

    for (uint8_t key = 0u; key < oracle->key_count; key++) {
        uint16_t midi_note = (uint16_t)oracle->base_midi_note + (uint16_t)key;
        if (midi_note < APP_MIDI_NOTE_COUNT) {
            candidate[1u + key] = lights_oracle_map_key_color(
                oracle->note_colors[midi_note],
                oracle->note_held[midi_note]);
        }
    }

    if (!force && memcmp(candidate, oracle->last_key_report, sizeof(candidate)) == 0) {
        return false;
    }

    (void)memcpy(oracle->last_key_report, candidate, sizeof(candidate));
    (void)memcpy(out_report, candidate, sizeof(candidate));
    return true;
}

static void lights_oracle_apply_encoder_ring(
    lights_oracle_t *oracle,
    bool is_mpc_mode,
    uint8_t direction_mask)
{
    s61_assert(oracle != NULL);
    s61_assert((direction_mask & (uint8_t)(~APP_LIGHTS_ENCODER_DIR_ALL)) == 0u);

    /* An unused direction is dim-but-lit (brightness 1), not off (0): see app_lights.c's
     * app_lights_set_encoder_ring and docs/controls.md's "a dim one does nothing". */
    uint8_t hue = is_mpc_mode ? 1u : 17u;
    oracle->buttons[10] = (uint8_t)(hue * 4u + ((direction_mask & 1u) ? 3u : 1u));
    oracle->buttons[11] = (uint8_t)(hue * 4u + ((direction_mask & 2u) ? 3u : 1u));
    oracle->buttons[12] = (uint8_t)(hue * 4u + ((direction_mask & 4u) ? 3u : 1u));
    oracle->buttons[13] = (uint8_t)(hue * 4u + ((direction_mask & 8u) ? 3u : 1u));
}

static void lights_oracle_apply_strip_bar(
    lights_oracle_t *oracle,
    uint8_t position_0_to_24,
    uint8_t color_value)
{
    s61_assert(oracle != NULL);
    s61_assert(position_0_to_24 < APP_LIGHTS_STRIP_COUNT);

    for (uint8_t idx = 0u; idx < APP_LIGHTS_STRIP_COUNT; idx++) {
        oracle->buttons[44u + idx] = (idx <= position_0_to_24) ? color_value : 0u;
    }
}

static void prop_lights_verify_button_report(
    const prop_ctx_t *ctx,
    app_lights_t *lights,
    lights_oracle_t *oracle,
    bool force)
{
    s61_assert(ctx != NULL);
    s61_assert(lights != NULL);
    s61_assert(oracle != NULL);

    uint8_t actual_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t expected_report[APP_LIGHTS_BUTTON_REPORT_BYTES];
    uint8_t repeat_report[APP_LIGHTS_BUTTON_REPORT_BYTES];

    bool actual_changed = app_lights_build_button_report(lights, actual_report, force);
    bool expected_changed = lights_oracle_build_button(oracle, expected_report, force);
    PROP_CHECK(actual_changed == expected_changed, ctx);

    if (actual_changed) {
        PROP_CHECK(memcmp(actual_report, expected_report, sizeof(actual_report)) == 0, ctx);
        bool repeat_changed = app_lights_build_button_report(lights, repeat_report, false);
        PROP_CHECK(!repeat_changed, ctx);
    }
}

static void prop_lights_verify_key_report(
    const prop_ctx_t *ctx,
    app_lights_t *lights,
    lights_oracle_t *oracle,
    bool force)
{
    s61_assert(ctx != NULL);
    s61_assert(lights != NULL);
    s61_assert(oracle != NULL);

    uint8_t actual_report[APP_LIGHTS_KEY_REPORT_BYTES];
    uint8_t expected_report[APP_LIGHTS_KEY_REPORT_BYTES];
    uint8_t repeat_report[APP_LIGHTS_KEY_REPORT_BYTES];

    bool actual_changed = app_lights_build_key_report(lights, actual_report, force);
    bool expected_changed = lights_oracle_build_key(oracle, expected_report, force);
    PROP_CHECK(actual_changed == expected_changed, ctx);

    if (actual_changed) {
        PROP_CHECK(memcmp(actual_report, expected_report, sizeof(actual_report)) == 0, ctx);
        bool repeat_changed = app_lights_build_key_report(lights, repeat_report, false);
        PROP_CHECK(!repeat_changed, ctx);
    }
}

static void prop_lights_apply_step(
    const prop_ctx_t *ctx,
    prng_t *prng,
    app_lights_t *lights,
    lights_oracle_t *oracle)
{
    s61_assert(ctx != NULL);
    s61_assert(prng != NULL);
    s61_assert(lights != NULL);
    s61_assert(oracle != NULL);

    uint32_t op_kind = prng_range_u32(prng, 9u);
    if (op_kind == 0u) {
        uint8_t light_index = (uint8_t)prng_range_u32(prng, APP_LIGHTS_BUTTON_COUNT);
        uint8_t color_value = (uint8_t)prng_range_u32(prng, APP_LIGHTS_COLOR_DIRECT_MAX + 1u);
        app_lights_set_button(lights, light_index, color_value);
        oracle->buttons[light_index] = color_value;
    } else if (op_kind == 1u) {
        bool is_mpc_mode = prng_bool(prng);
        uint8_t dir_mask = (uint8_t)prng_range_u32(prng, APP_LIGHTS_ENCODER_DIR_ALL + 1u);
        app_lights_set_encoder_ring(lights, is_mpc_mode, dir_mask);
        lights_oracle_apply_encoder_ring(oracle, is_mpc_mode, dir_mask);
    } else if (op_kind == 2u) {
        uint8_t pos = (uint8_t)prng_range_u32(prng, APP_LIGHTS_STRIP_COUNT);
        uint8_t color_value = (uint8_t)prng_range_u32(prng, APP_LIGHTS_COLOR_DIRECT_MAX + 1u);
        app_lights_set_strip_bar(lights, pos, color_value);
        lights_oracle_apply_strip_bar(oracle, pos, color_value);
    } else if (op_kind == 3u) {
        uint8_t midi_note = (uint8_t)prng_range_u32(prng, APP_MIDI_NOTE_COUNT);
        uint8_t color_value = (uint8_t)prng_range_u32(prng, APP_LIGHTS_NOTE_COLOR_MAX + 1u);
        app_lights_set_note_color(lights, midi_note, color_value);
        oracle->note_colors[midi_note] = color_value;
    } else if (op_kind == 4u) {
        uint8_t midi_note = (uint8_t)prng_range_u32(prng, APP_MIDI_NOTE_COUNT);
        bool is_held = prng_bool(prng);
        app_lights_set_note_held(lights, midi_note, is_held);
        oracle->note_held[midi_note] = is_held;
    } else if (op_kind == 5u) {
        int32_t next_base = (int32_t)oracle->base_midi_note;
        if (prng_bool(prng)) {
            next_base += prng_bool(prng) ? 12 : -12;
            if (next_base < 0) {
                next_base = 0;
            } else if (next_base >= (int32_t)APP_MIDI_NOTE_COUNT) {
                next_base = (int32_t)APP_MIDI_NOTE_COUNT - 1;
            }
        } else {
            next_base = (int32_t)prng_range_u32(prng, APP_MIDI_NOTE_COUNT);
        }
        app_lights_set_base_note(lights, (uint8_t)next_base);
        oracle->base_midi_note = (uint8_t)next_base;
    } else if (op_kind == 6u) {
        app_lights_clear_all(lights);
        (void)memset(oracle->buttons, 0, sizeof(oracle->buttons));
        (void)memset(oracle->note_colors, 0, sizeof(oracle->note_colors));
        (void)memset(oracle->note_held, 0, sizeof(oracle->note_held));
    } else if (op_kind == 7u) {
        prop_lights_verify_button_report(ctx, lights, oracle, prng_bool(prng));
    } else {
        prop_lights_verify_key_report(ctx, lights, oracle, prng_bool(prng));
    }
}

static void prop_run_lights_oracle(uint64_t seed, uint8_t key_count, const char *prop_name)
{
    s61_assert(seed != 0u);
    s61_assert(key_count == APP_KEY_COUNT_S49 || key_count == APP_KEY_COUNT_S61);
    s61_assert(prop_name != NULL);

    prng_t prng;
    uint64_t salt = (key_count == APP_KEY_COUNT_S61)
        ? 0x4444444444444444ULL
        : 0x4545454545454545ULL;
    prng_init(&prng, seed ^ salt);

    app_lights_t lights;
    lights_oracle_t oracle;
    uint8_t initial_base_note = 36u;
    app_lights_init(&lights, key_count, initial_base_note);
    lights_oracle_init(&oracle, key_count, initial_base_note);

    for (uint32_t step_index = 0u; step_index < PROP_LIGHTS_STEPS; step_index++) {
        prop_ctx_t ctx = {prop_name, seed, step_index};
        prop_lights_apply_step(&ctx, &prng, &lights, &oracle);
    }

    prop_ctx_t final_ctx = {prop_name, seed, PROP_LIGHTS_STEPS};
    prop_lights_verify_button_report(&final_ctx, &lights, &oracle, true);
    prop_lights_verify_key_report(&final_ctx, &lights, &oracle, true);
}

/* --- Property 5: Controller State-Machine Bounds & Slot Invariants --- */

static void prop_controller_slot_sink(void *raw_ctx, uint16_t slot, const char *text)
{
    s61_assert(raw_ctx != NULL);
    slot_verify_ctx_t *verify_ctx = (slot_verify_ctx_t *)raw_ctx;
    s61_assert(verify_ctx->prop_ctx != NULL);

    PROP_CHECK(slot < SLOT_COUNT, verify_ctx->prop_ctx);
    PROP_CHECK(text != NULL, verify_ctx->prop_ctx);
    PROP_CHECK(strlen(text) < SLOT_SIZE, verify_ctx->prop_ctx);

    verify_ctx->emitted_slot_count += 1u;
}

static void prop_controller_verify_bounds(
    const prop_ctx_t *ctx,
    const app_controller_t *controller)
{
    s61_assert(ctx != NULL);
    s61_assert(controller != NULL);

    PROP_CHECK(controller->active_page < APP_PAGE_COUNT, ctx);
    PROP_CHECK(controller->current_track_index <= APP_TRACK_INDEX_MAX, ctx);
    PROP_CHECK(controller->first_track_index <= APP_TRACK_INDEX_MAX, ctx);
    PROP_CHECK(controller->mixer_row < APP_MIXER_ROW_COUNT, ctx);
    PROP_CHECK(controller->qlink_page_index < APP_QLINK_PAGE_COUNT, ctx);
    PROP_CHECK(controller->clip_row_index < APP_CLIP_ROW_COUNT, ctx);
    PROP_CHECK(controller->setup_nav.tab_index < APP_SETUP_TAB_COUNT, ctx);
}

static void prop_controller_drain_and_verify(const prop_ctx_t *ctx, transport_t *peer_endpoint)
{
    s61_assert(ctx != NULL);
    s61_assert(peer_endpoint != NULL);

    uint8_t frame_bytes[PROTOCOL_SYSEX_BYTES_MAX];
    uint8_t decoded_bytes[PROTOCOL_PAYLOAD_BYTES_MAX];

    for (uint32_t msg_index = 0u; msg_index < PROP_DRAIN_MESSAGES_MAX; msg_index++) {
        transport_message_t outbound;
        transport_status_t rx_status = transport_recv(peer_endpoint, &outbound);
        if (rx_status == TRANSPORT_STATUS_EMPTY) {
            return;
        }
        PROP_CHECK(rx_status == TRANSPORT_STATUS_OK, ctx);
        PROP_CHECK(outbound.payload_bytes_len <= PROTOCOL_PAYLOAD_BYTES_MAX, ctx);

        size_t frame_bytes_len = 0u;
        protocol_status_t enc_status = protocol_sysex_encode(
            outbound.message_type,
            outbound.payload_bytes,
            outbound.payload_bytes_len,
            frame_bytes,
            sizeof(frame_bytes),
            &frame_bytes_len);
        PROP_CHECK(enc_status == PROTOCOL_STATUS_OK, ctx);
        prop_verify_canonical_frame(ctx, frame_bytes, frame_bytes_len);

        uint8_t decoded_type = 0xFFu;
        size_t decoded_bytes_len = 0u;
        protocol_status_t dec_status = protocol_sysex_decode(
            frame_bytes,
            frame_bytes_len,
            &decoded_type,
            decoded_bytes,
            sizeof(decoded_bytes),
            &decoded_bytes_len);
        PROP_CHECK(dec_status == PROTOCOL_STATUS_OK, ctx);
        PROP_CHECK(decoded_type == outbound.message_type, ctx);
        PROP_CHECK(decoded_bytes_len == outbound.payload_bytes_len, ctx);
    }

    PROP_CHECK(false, ctx);
}

static void prop_controller_build_state_msg(prng_t *prng, transport_message_t *message_out)
{
    s61_assert(prng != NULL);
    s61_assert(message_out != NULL);

    if (message_out->message_type == MSG_STATE_TRACK) {
        uint8_t name_len = (uint8_t)prng_range_u32(prng, APP_TRACK_NAME_BYTES_MAX + 1u);
        message_out->payload_bytes[0] = (uint8_t)prng_range_u32(prng, APP_TRACK_INDEX_MAX + 1u);
        message_out->payload_bytes[1] = (uint8_t)prng_range_u32(prng, 8u);
        message_out->payload_bytes[2] = (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
        message_out->payload_bytes[3] = (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
        message_out->payload_bytes[4] = name_len;
        for (uint8_t i = 0u; i < name_len; i++) {
            message_out->payload_bytes[5u + i] = (uint8_t)('A' + prng_range_u32(prng, 26u));
        }
        message_out->payload_bytes_len = (uint16_t)(5u + name_len);
    } else if (message_out->message_type == MSG_STATE_MIXER) {
        uint8_t track_count = (uint8_t)prng_range_u32(prng, APP_BANK_TRACK_COUNT + 1u);
        message_out->payload_bytes[0] = (uint8_t)(
            prng_range_u32(prng, 16u) * APP_BANK_TRACK_COUNT);
        message_out->payload_bytes[1] = track_count;
        for (uint8_t i = 0u; i < track_count; i++) {
            uint16_t off = (uint16_t)(2u + (i * LAYOUT_STATE_MIXER_RECORD_BYTES));
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_FLAGS_OFFSET] =
                (uint8_t)prng_range_u32(prng, 8u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_VOLUME_OFFSET] =
                (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_PAN_OFFSET] =
                (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_MONITOR_OFFSET] =
                (uint8_t)prng_range_u32(prng, 4u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_SEND_1_OFFSET] =
                (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_SEND_2_OFFSET] =
                (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_SEND_3_OFFSET] =
                (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
            message_out->payload_bytes[off + LAYOUT_STATE_MIXER_RECORD_SEND_4_OFFSET] =
                (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
        }
        message_out->payload_bytes_len =
            (uint16_t)(2u + (track_count * LAYOUT_STATE_MIXER_RECORD_BYTES));
    } else {
        uint8_t name_len = (uint8_t)prng_range_u32(prng, APP_QLINK_NAME_BYTES_MAX + 1u);
        message_out->payload_bytes[0] = (uint8_t)prng_range_u32(prng, APP_QLINK_COUNT_MAX);
        message_out->payload_bytes[1] = (uint8_t)prng_range_u32(prng, APP_PARAM_VALUE_MAX + 1u);
        message_out->payload_bytes[2] = name_len;
        for (uint8_t i = 0u; i < name_len; i++) {
            message_out->payload_bytes[3u + i] = (uint8_t)('a' + prng_range_u32(prng, 26u));
        }
        message_out->payload_bytes_len = (uint16_t)(3u + name_len);
    }
}

static void prop_controller_build_incoming(prng_t *prng, transport_message_t *message_out)
{
    s61_assert(prng != NULL);
    s61_assert(message_out != NULL);

    static const uint8_t incoming_types[PROP_CONTROLLER_INCOMING_MAX] = {
        MSG_HELLO,
        MSG_PING,
        MSG_STATE_TRANSPORT,
        MSG_STATE_TRACK,
        MSG_STATE_MIXER,
        MSG_STATE_QLINK,
        MSG_SETUP_OPTION_SET
    };

    uint32_t kind = prng_range_u32(prng, PROP_CONTROLLER_INCOMING_MAX);
    message_out->message_type = incoming_types[kind];

    if (prng_range_u32(prng, 4u) == 0u) {
        uint16_t len = (uint16_t)prng_range_u32(prng, 48u);
        message_out->payload_bytes_len = len;
        prng_fill_bytes(prng, message_out->payload_bytes, len);
        return;
    }

    if (message_out->message_type == MSG_HELLO) {
        message_out->payload_bytes_len = 3u;
        message_out->payload_bytes[0] = PROTOCOL_VERSION_V1;
        message_out->payload_bytes[1] = 1u;
        message_out->payload_bytes[2] = 0u;
    } else if (message_out->message_type == MSG_PING) {
        uint16_t len = (uint16_t)prng_range_u32(prng, 16u);
        message_out->payload_bytes_len = len;
        prng_fill_bytes(prng, message_out->payload_bytes, len);
    } else if (message_out->message_type == MSG_STATE_TRANSPORT) {
        message_out->payload_bytes_len = 7u;
        prng_fill_bytes(prng, message_out->payload_bytes, 7u);
    } else if (message_out->message_type == MSG_SETUP_OPTION_SET) {
        uint8_t option_index = (uint8_t)prng_range_u32(prng, APP_OPTION_COUNT_MAX);
        const app_option_spec_t *spec = app_options_spec(option_index);
        uint32_t span = (uint32_t)(spec->value_max - spec->value_min) + 1u;
        message_out->payload_bytes[0] = option_index;
        message_out->payload_bytes[1] = (uint8_t)(spec->value_min + prng_range_u32(prng, span));
        message_out->payload_bytes_len = 2u;
    } else {
        prop_controller_build_state_msg(prng, message_out);
    }
}

static void prop_controller_apply_step(
    prng_t *prng,
    app_controller_t *controller,
    transport_t *controller_endpoint)
{
    s61_assert(prng != NULL);
    s61_assert(controller != NULL);
    s61_assert(controller_endpoint != NULL);

    uint32_t action = prng_range_u32(prng, 4u);
    if (action == 0u) {
        uint8_t button_id = (uint8_t)prng_range_u32(prng, APP_BTN_COUNT + 2u);
        bool pressed = prng_bool(prng);
        (void)app_controller_on_button(controller, button_id, pressed, controller_endpoint);
    } else if (action == 1u) {
        uint8_t knob_index = (uint8_t)prng_range_u32(prng, APP_BANK_TRACK_COUNT + 2u);
        int8_t delta = (int8_t)((int32_t)prng_range_u32(prng, 17u) - 8);
        (void)app_controller_on_knob(controller, knob_index, delta, controller_endpoint);
    } else if (action == 2u) {
        int8_t delta = (int8_t)((int32_t)prng_range_u32(prng, 9u) - 4);
        bool pushed = prng_bool(prng);
        (void)app_controller_on_encoder(controller, delta, pushed, controller_endpoint);
    } else {
        transport_message_t incoming;
        prop_controller_build_incoming(prng, &incoming);
        (void)app_controller_handle_message(controller, &incoming, controller_endpoint);
    }
}

static void prop_run_controller_invariants(uint64_t seed)
{
    s61_assert(seed != 0u);

    prng_t prng;
    prng_init(&prng, seed ^ 0x5555555555555555ULL);

    transport_mem_pair_t mem_pair;
    transport_t controller_endpoint;
    transport_t peer_endpoint;
    transport_mem_pair_init(&mem_pair, &controller_endpoint, &peer_endpoint);
    s61_assert(transport_init(&controller_endpoint, NULL) == TRANSPORT_STATUS_OK);

    app_controller_t controller;
    app_controller_init(&controller, APP_KEY_COUNT_S61, 36u);

    for (uint32_t step_index = 0u; step_index < PROP_CONTROLLER_STEPS; step_index++) {
        prop_ctx_t ctx = {"controller_state_and_slots", seed, step_index};

        prop_controller_apply_step(&prng, &controller, &controller_endpoint);
        prop_controller_verify_bounds(&ctx, &controller);

        slot_verify_ctx_t sink_ctx = {&ctx, 0u};
        app_controller_render_slots(&controller, prop_controller_slot_sink, &sink_ctx);
        PROP_CHECK(sink_ctx.emitted_slot_count > 0u, &ctx);

        prop_controller_drain_and_verify(&ctx, &peer_endpoint);
    }

    transport_close(&controller_endpoint);
}

/* --- Property 6: Daemon HID Fuzz, Knob Conservation, and Drain Liveness --- */

static void prop_daemon_check_knob_wrap(
    const prop_ctx_t *ctx,
    prng_t *prng,
    app_daemon_t *daemon,
    transport_t *peer_endpoint)
{
    s61_assert(ctx != NULL);
    s61_assert(prng != NULL);
    s61_assert(daemon != NULL);

    uint8_t knob = (uint8_t)prng_range_u32(prng, APP_BANK_TRACK_COUNT);
    int32_t clicks = (int32_t)prng_range_u32(prng, 9u) - 4;
    uint16_t start_pos = (uint16_t)prng_range_u32(prng, APP_DAEMON_KNOB_RANGE);
    uint16_t end_pos = (uint16_t)(((int32_t)start_pos +
        (clicks * (int32_t)APP_DAEMON_KNOB_COUNTS_PER_CLICK) +
        (int32_t)APP_DAEMON_KNOB_RANGE) % (int32_t)APP_DAEMON_KNOB_RANGE);

    daemon->hid_state_initialized = true;
    daemon->prev_knob_positions[knob] = start_pos;
    daemon->controller.active_page = APP_PAGE_QLINKS;

    uint8_t report[32];
    (void)memset(report, 0, sizeof(report));
    report[0] = APP_DAEMON_HID_REPORT_CONTROLS_ID;
    for (uint8_t idx = 0u; idx < APP_BANK_TRACK_COUNT; idx++) {
        uint16_t pos = (idx == knob) ? end_pos : daemon->prev_knob_positions[idx];
        uint16_t off = (uint16_t)(APP_DAEMON_HID_KNOB_OFFSET + (idx * 2u));
        report[off] = (uint8_t)(pos & 0xFFu);
        report[off + 1u] = (uint8_t)((pos >> 8u) & 0xFFu);
    }
    report[APP_DAEMON_HID_ENCODER_OFFSET] = daemon->prev_encoder_raw;
    (void)memcpy(&report[1], daemon->prev_flag_bytes, APP_DAEMON_HID_FLAG_BYTES);

    app_daemon_status_t st = app_daemon_on_hid_report(daemon, report, sizeof(report));
    PROP_CHECK(st == APP_DAEMON_OK, ctx);
    PROP_CHECK(daemon->prev_knob_positions[knob] == end_pos, ctx);

    transport_message_t out;
    if (clicks != 0) {
        PROP_CHECK(transport_recv(peer_endpoint, &out) == TRANSPORT_STATUS_OK, ctx);
        PROP_CHECK(out.message_type == MSG_CMD_ROTATE_QLINK, ctx);
        PROP_CHECK((int8_t)out.payload_bytes[LAYOUT_CMD_ROTATE_QLINK_DELTA_OFFSET] == clicks, ctx);
    }
    PROP_CHECK(transport_recv(peer_endpoint, &out) == TRANSPORT_STATUS_EMPTY, ctx);
}

static void prop_run_daemon_hid_invariants(uint64_t seed)
{
    s61_assert(seed != 0u);
    prng_t prng;
    prng_init(&prng, seed ^ 0x6666666666666666ULL);

    transport_mem_pair_t pair;
    transport_t daemon_ep;
    transport_t peer_ep;
    transport_mem_pair_init(&pair, &daemon_ep, &peer_ep);

    app_daemon_t daemon;
    app_daemon_config_t cfg = {
        .transport = &daemon_ep,
        .slot_sink = NULL,
        .slot_sink_ctx = NULL,
        .hid_send = NULL,
        .hid_send_ctx = NULL,
        .key_count = APP_KEY_COUNT_S61,
        .base_midi_note = 36u
    };
    app_daemon_init(&daemon, &cfg);

    for (uint32_t i = 0u; i < PROP_DAEMON_HID_CASES; i++) {
        prop_ctx_t ctx = {"daemon_hid_invariants", seed, i};
        if ((i & 3u) == 0u) {
            prop_daemon_check_knob_wrap(&ctx, &prng, &daemon, &peer_ep);
            continue;
        }
        uint8_t fuzz[64];
        uint16_t len = (uint16_t)prng_range_u32(&prng, sizeof(fuzz) + 1u);
        prng_fill_bytes(&prng, fuzz, len);
        if (len > 0u && prng_bool(&prng)) {
            fuzz[0] = prng_bool(&prng)
                ? APP_DAEMON_HID_REPORT_CONTROLS_ID
                : APP_DAEMON_HID_REPORT_STRIP_ID;
        }
        app_daemon_status_t st = app_daemon_on_hid_report(&daemon, fuzz, len);
        PROP_CHECK((unsigned)st <= (unsigned)APP_DAEMON_ERR_IO, &ctx);
        prop_controller_drain_and_verify(&ctx, &peer_ep);
    }

    /* Liveness: bounded drain monotonically empties a full inbound queue. */
    prop_ctx_t drain_ctx = {"daemon_drain_liveness", seed, PROP_DAEMON_HID_CASES};
    transport_message_t fill = {MSG_STATE_TRANSPORT, LAYOUT_STATE_TRANSPORT_BYTES_MAX, {0u}};
    for (uint32_t q = 0u; q < TRANSPORT_QUEUE_COUNT_MAX; q++) {
        PROP_CHECK(transport_send(&peer_ep, &fill) == TRANSPORT_STATUS_OK, &drain_ctx);
    }
    uint32_t prev_count = pair.channel_b_to_a.item_count;
    for (uint32_t step = 0u; step < 16u && prev_count > 0u; step++) {
        PROP_CHECK(app_daemon_step(&daemon) == APP_DAEMON_OK, &drain_ctx);
        uint32_t curr_count = pair.channel_b_to_a.item_count;
        PROP_CHECK(curr_count < prev_count, &drain_ctx);
        PROP_CHECK((prev_count - curr_count) <= APP_DAEMON_RECV_BUDGET_MAX, &drain_ctx);
        prev_count = curr_count;
    }
    PROP_CHECK(prev_count == 0u, &drain_ctx);
}

/* --- Property 7: Controller Semantics & State-Message Idempotence --- */

static void prop_run_controller_semantics(uint64_t seed)
{
    s61_assert(seed != 0u);
    prng_t prng;
    prng_init(&prng, seed ^ 0x7777777777777777ULL);

    transport_mem_pair_t pair;
    transport_t ctrl_ep;
    transport_t peer_ep;
    transport_mem_pair_init(&pair, &ctrl_ep, &peer_ep);

    app_controller_t ctrl;
    app_controller_init(&ctrl, APP_KEY_COUNT_S61, 36u);

    for (uint32_t i = 0u; i < PROP_SEMANTICS_CASES; i++) {
        prop_ctx_t ctx = {"controller_semantics", seed, i};

        transport_message_t msg;
        static const uint8_t state_types[4] = {
            MSG_STATE_TRANSPORT, MSG_STATE_TRACK, MSG_STATE_MIXER, MSG_STATE_QLINK
        };
        msg.message_type = state_types[prng_range_u32(&prng, 4u)];
        if (msg.message_type == MSG_STATE_TRANSPORT) {
            msg.payload_bytes_len = LAYOUT_STATE_TRANSPORT_BYTES_MAX;
            prng_fill_bytes(&prng, msg.payload_bytes, LAYOUT_STATE_TRANSPORT_BYTES_MAX);
        } else {
            prop_controller_build_state_msg(&prng, &msg);
        }

        PROP_CHECK(
            app_controller_handle_message(&ctrl, &msg, &ctrl_ep) == APP_CONTROLLER_OK, &ctx);
        app_controller_t after_first = ctrl;
        PROP_CHECK(
            app_controller_handle_message(&ctrl, &msg, &ctrl_ep) == APP_CONTROLLER_OK, &ctx);
        PROP_CHECK(memcmp(&ctrl, &after_first, sizeof(ctrl)) == 0, &ctx);

        /* Play button press emits exactly one CMD_PRESS_BUTTON(PLAY, 1). */
        PROP_CHECK(
            app_controller_on_button(&ctrl, APP_BTN_PLAY, true, &ctrl_ep) == APP_CONTROLLER_OK,
            &ctx);
        transport_message_t cmd;
        PROP_CHECK(transport_recv(&peer_ep, &cmd) == TRANSPORT_STATUS_OK, &ctx);
        PROP_CHECK(cmd.message_type == MSG_CMD_PRESS_BUTTON, &ctx);
        PROP_CHECK(cmd.payload_bytes_len == LAYOUT_CMD_PRESS_BUTTON_BYTES_MAX, &ctx);
        PROP_CHECK(
            cmd.payload_bytes[LAYOUT_CMD_PRESS_BUTTON_BUTTON_ID_OFFSET] == LAYOUT_MPC_BUTTON_PLAY,
            &ctx);
        PROP_CHECK(cmd.payload_bytes[LAYOUT_CMD_PRESS_BUTTON_PRESSED_OFFSET] == 1u, &ctx);
        PROP_CHECK(transport_recv(&peer_ep, &cmd) == TRANSPORT_STATUS_EMPTY, &ctx);
    }

    /* Disconnected transport returns ERR_TRANSPORT without breaking bounds. */
    prop_ctx_t disc_ctx = {"controller_disconnected", seed, PROP_SEMANTICS_CASES};
    transport_close(&ctrl_ep);
    PROP_CHECK(
        app_controller_on_button(&ctrl, APP_BTN_PLAY, true, &ctrl_ep) ==
        APP_CONTROLLER_ERR_TRANSPORT,
        &disc_ctx);
    prop_controller_verify_bounds(&disc_ctx, &ctrl);
}

/* --- Property 8: Supervisor Restart Bound Invariants --- */

static void prop_run_supervisor_invariants(uint64_t seed)
{
    s61_assert(seed != 0u);
    prng_t prng;
    prng_init(&prng, seed ^ 0x8888888888888888ULL);

    for (uint32_t i = 0u; i < PROP_SUPERVISOR_CASES; i++) {
        prop_ctx_t ctx = {"supervisor_invariants", seed, i};
        uint32_t max_fails = 1u + prng_range_u32(&prng, 8u);
        int64_t window_s = 1 + (int64_t)prng_range_u32(&prng, 120u);
        uint32_t delay_cfg = 1u + prng_range_u32(&prng, 10u);

        app_supervisor_t sup;
        app_supervisor_init(&sup, max_fails, window_s, delay_cfg);

        uint32_t delay_out = 0u;
        PROP_CHECK(
            app_supervisor_decide(&sup, APP_RUNTIME_EXIT_OK, false, false, 0, &delay_out) ==
            APP_SUPERVISOR_STOP_OK,
            &ctx);
        PROP_CHECK(
            app_supervisor_decide(&sup, APP_RUNTIME_EXIT_FAULT, true, true, 0, &delay_out) ==
            APP_SUPERVISOR_STOP_OK,
            &ctx);
        PROP_CHECK(
            app_supervisor_decide(&sup, APP_RUNTIME_EXIT_ERROR, false, false, 0, &delay_out) ==
            APP_SUPERVISOR_STOP_ERROR,
            &ctx);

        for (uint32_t f = 0u; f < max_fails; f++) {
            int code = prng_bool(&prng) ? APP_RUNTIME_EXIT_FAULT : APP_RUNTIME_EXIT_RETRY;
            PROP_CHECK(
                app_supervisor_decide(&sup, code, false, false, window_s - 1, &delay_out) ==
                APP_SUPERVISOR_RESTART,
                &ctx);
            PROP_CHECK(delay_out == delay_cfg, &ctx);
        }
        PROP_CHECK(
            app_supervisor_decide(&sup, APP_RUNTIME_EXIT_FAULT, false, false, 0, &delay_out) ==
            APP_SUPERVISOR_STOP_ERROR,
            &ctx);
    }
}

/* --- Property 9: Options File Persistence Round-Trip --- */

static void prop_run_options_persistence(uint64_t seed)
{
    s61_assert(seed != 0u);
    prng_t prng;
    prng_init(&prng, seed ^ 0x9999999999999999ULL);

    char temp_path[64];
    (void)snprintf(
        temp_path, sizeof(temp_path), "/tmp/s61_prop_opts_%" PRIx64 ".txt", seed);

    for (uint32_t i = 0u; i < PROP_PERSISTENCE_CASES; i++) {
        prop_ctx_t ctx = {"options_persistence", seed, i};
        app_options_t saved;
        app_options_init(&saved);

        for (uint8_t idx = 0u; idx < APP_OPTION_COUNT_MAX; idx++) {
            const app_option_spec_t *spec = app_options_spec(idx);
            uint32_t span = (uint32_t)(spec->value_max - spec->value_min) + 1u;
            uint8_t val = (uint8_t)(spec->value_min + prng_range_u32(&prng, span));
            PROP_CHECK(app_options_set(&saved, idx, val) == APP_OPTIONS_OK, &ctx);
        }

        PROP_CHECK(app_options_save_file(&saved, temp_path) == APP_OPTIONS_OK, &ctx);
        app_options_t loaded;
        app_options_init(&loaded);
        PROP_CHECK(app_options_load_file(&loaded, temp_path) == APP_OPTIONS_OK, &ctx);
        PROP_CHECK(memcmp(loaded.values, saved.values, APP_OPTION_COUNT_MAX) == 0, &ctx);
    }

    (void)remove(temp_path);
}
