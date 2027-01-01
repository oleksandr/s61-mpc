// Property-based & fuzz totality test suite for helper/library.c and helper/notes.c.
// Strict C11 TigerStyle: zero heap allocation, static BSS buffers, deterministic xorshift64*.

#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "display.h"
#include "library.h"
#include "notes.h"
#include "s61_assert.h"
#include "screens.h"

void find_plugins_in(const char *root);

enum {
    JSON_FUZZ_CASES = 2500,
    XML_FUZZ_CASES = 1000,
    SHOW_FUZZ_CASES = 500,
    ARENA_FUZZ_STEPS = 4000,
    NOTES_FUZZ_CASES = 500,

    FUZZ_BUF_MAX = 2048,
    NEST_BUF_MAX = 2200,
    ARENA_SLOTS = 64,
    ARENA_ALLOC_MAX = 8192,
    ARENA_COALESCE_BYTES = 32 * 1024 * 1024,

    GUARD_BYTES = 16,
    GUARD_BUF_CAP = 128,
    GUARD_PRE_BYTE = 0xA5,
    GUARD_TAIL_BYTE = 0x5A
};

static const uint64_t PBT_SEED = 0x7336317061727365ULL;

typedef struct {
    uint64_t state;
} prng_t;

typedef struct {
    const char *suite;
    uint64_t seed;
    uint32_t step;
} pbt_ctx_t;

typedef struct {
    unsigned char pre[GUARD_BYTES];
    char buf[GUARD_BUF_CAP];
    unsigned char post[GUARD_BYTES];
} guarded_buf_t;

typedef struct {
    unsigned char *ptr;
    size_t size;
    unsigned char pattern;
} arena_slot_t;

/* Static BSS buffers: zero malloc/calloc/realloc/free in test code. */
static char g_fuzz_buf[FUZZ_BUF_MAX];
static char g_nest_buf[NEST_BUF_MAX];
static char g_verify_buf[4096];
static guarded_buf_t g_guarded;
static arena_slot_t g_slots[ARENA_SLOTS];
static char g_shown[SLOT_COUNT][SLOT_SIZE];
static unsigned g_last_slot;
static unsigned g_last_len;
static uint32_t g_log_count;

S61_STATIC_ASSERT(FUZZ_BUF_MAX >= 1024, "fuzz buffer must hold adversarial payloads");
S61_STATIC_ASSERT(NEST_BUF_MAX > 2048, "nesting buffer must exceed depth 1024");
S61_STATIC_ASSERT(GUARD_BUF_CAP >= 64, "guarded buffer must hold test outputs");

void display_set(unsigned slot, const char *text, unsigned length) {
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL || length == 0U);
    s61_assert(length < SLOT_SIZE);
    g_last_slot = slot;
    g_last_len = length;
    if (length > 0U) {
        memcpy(g_shown[slot], text, length);
    }
    g_shown[slot][length] = '\0';
}

void logf_(const char *fmt, ...) {
    (void)fmt;
    g_log_count++;
}

_Noreturn static void pbt_fail(
    const pbt_ctx_t *ctx,
    const char *file,
    int line,
    const char *cond)
{
    s61_assert(ctx != NULL);
    (void)fprintf(
        stderr,
        "PBT FAIL [%s] seed=0x%" PRIx64 " step=%" PRIu32 " at %s:%d: %s\n",
        ctx->suite,
        ctx->seed,
        ctx->step,
        file,
        line,
        cond);
    (void)fflush(stderr);
    abort();
}

#define PBT_CHECK(ctx, cond)                                \
    do {                                                    \
        if (!(cond)) {                                      \
            pbt_fail((ctx), __FILE__, __LINE__, #cond);     \
        }                                                   \
    } while (0)

static uint64_t prng_next(prng_t *rng) {
    s61_assert(rng != NULL);
    uint64_t x = rng->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng->state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

static uint32_t prng_range(prng_t *rng, uint32_t limit) {
    s61_assert(limit > 0U);
    return (uint32_t)(prng_next(rng) % (uint64_t)limit);
}

static void guard_init(guarded_buf_t *g, size_t active_size) {
    s61_assert(g != NULL);
    s61_assert(active_size > 0U && active_size <= GUARD_BUF_CAP);
    memset(g->pre, GUARD_PRE_BYTE, GUARD_BYTES);
    memset(g->buf, GUARD_TAIL_BYTE, GUARD_BUF_CAP);
    memset(g->post, GUARD_PRE_BYTE, GUARD_BYTES);
    (void)active_size;
}

static void guard_verify(const pbt_ctx_t *ctx, const guarded_buf_t *g, size_t active_size) {
    s61_assert(g != NULL);
    s61_assert(active_size > 0U && active_size <= GUARD_BUF_CAP);
    for (size_t i = 0; i < GUARD_BYTES; i++) {
        PBT_CHECK(ctx, g->pre[i] == GUARD_PRE_BYTE);
        PBT_CHECK(ctx, g->post[i] == GUARD_PRE_BYTE);
    }
    for (size_t i = active_size; i < GUARD_BUF_CAP; i++) {
        PBT_CHECK(ctx, (unsigned char)g->buf[i] == GUARD_TAIL_BYTE);
    }
    PBT_CHECK(ctx, memchr(g->buf, '\0', active_size) != NULL);
}

static size_t gen_random_bytes(prng_t *rng, char *buf, size_t cap) {
    s61_assert(cap >= 2U);
    size_t len = (size_t)prng_range(rng, (uint32_t)(cap - 1U));
    for (size_t i = 0; i < len; i++) {
        buf[i] = (char)(prng_next(rng) & 0xFFU);
    }
    buf[len] = '\0';
    return len;
}

static size_t gen_json_fuzz(prng_t *rng, char *buf, size_t cap) {
    static const char *const tokens[] = {
        "{", "}", "[", "]", ":", ",", "\"", "\\", "\\\"", "\\\\",
        "\\u", "\\u00", "\\u0041", "\\u0000", "\\ud800", "\\uffff",
        "true", "false", "null", "0", "-1", "99999999999999999999",
        "\"k\"", "\"a\"", "\"name\"", "\"note\"", " ", "\n", "\t"
    };
    const uint32_t n_tok = (uint32_t)(sizeof(tokens) / sizeof(tokens[0]));
    size_t pos = 0;
    uint32_t count = prng_range(rng, 48U);

    for (uint32_t i = 0; i < count && pos + 24U < cap; i++) {
        if (prng_range(rng, 5U) == 0U) {
            buf[pos++] = (char)(prng_next(rng) & 0xFFU);
            continue;
        }
        const char *tok = tokens[prng_range(rng, n_tok)];
        size_t tlen = strlen(tok);
        if (pos + tlen >= cap) {
            break;
        }
        memcpy(buf + pos, tok, tlen);
        pos += tlen;
    }
    buf[pos] = '\0';
    return pos;
}

static size_t gen_xml_fuzz(prng_t *rng, char *buf, size_t cap) {
    static const char *const tokens[] = {
        "&amp;", "&lt;", "&gt;", "&quot;", "&apos;",
        "&", "&a", "&am", "&amp", "&unknown;", "&&amp;",
        "<PLUGIN ", "name=\"", "\"", "/>", ">", "abc", "\n"
    };
    const uint32_t n_tok = (uint32_t)(sizeof(tokens) / sizeof(tokens[0]));
    size_t pos = 0;
    uint32_t count = prng_range(rng, 32U);

    for (uint32_t i = 0; i < count && pos + 16U < cap; i++) {
        if (prng_range(rng, 4U) == 0U) {
            unsigned char b = (unsigned char)(1U + prng_range(rng, 255U));
            buf[pos++] = (char)b;
            continue;
        }
        const char *tok = tokens[prng_range(rng, n_tok)];
        size_t tlen = strlen(tok);
        if (pos + tlen >= cap) {
            break;
        }
        memcpy(buf + pos, tok, tlen);
        pos += tlen;
    }
    buf[pos] = '\0';
    return pos;
}

static void check_json_invariants(const pbt_ctx_t *ctx, const char *buf, size_t buf_len) {
    size_t c_len = strlen(buf);
    PBT_CHECK(ctx, c_len <= buf_len);

    const char *sp = space(buf);
    PBT_CHECK(ctx, sp >= buf && sp <= buf + c_len);

    const char *bh = behind(buf);
    if (bh != NULL) {
        PBT_CHECK(ctx, bh >= buf && bh <= buf + c_len);
    }

    const char *m = member(buf, "k");
    if (m != NULL) {
        PBT_CHECK(ctx, m >= buf && m <= buf + c_len);
    }

    (void)number_at(buf, -777);
    int tr = true_at(buf);
    PBT_CHECK(ctx, tr == 0 || tr == 1);

    static const size_t sizes[] = {1U, 2U, 3U, 4U, 8U, 64U};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        guard_init(&g_guarded, sizes[i]);
        string_at(buf, g_guarded.buf, sizes[i]);
        guard_verify(ctx, &g_guarded, sizes[i]);
    }
}

static void test_json_edge_cases(void) {
    pbt_ctx_t ctx = {"json_edge", PBT_SEED, 0};

    PBT_CHECK(&ctx, member(NULL, "a") == NULL);
    PBT_CHECK(&ctx, number_at(NULL, 42) == 42);
    PBT_CHECK(&ctx, true_at(NULL) == 0);
    guard_init(&g_guarded, 8U);
    string_at(NULL, g_guarded.buf, 8U);
    guard_verify(&ctx, &g_guarded, 8U);
    PBT_CHECK(&ctx, g_guarded.buf[0] == '\0');

    /* All 256 single-byte strings */
    for (unsigned b = 0; b < 256U; b++) {
        ctx.step = b;
        char single[2] = {(char)b, '\0'};
        check_json_invariants(&ctx, single, 1U);
    }

    static const char *const cases[] = {
        "", "   \t\r\n", "\"", "\"\\", "\"\\\"", "\"\\u", "\"\\u1", "\"\\u12",
        "\"\\u123", "\"\\u1234\"", "\"\\uZZZZ\"", "\"\\u0000\"", "\"\\u001f\"",
        "\"\\u007f\"", "\"\\u0080\"", "\"\\u07ff\"", "\"\\u0800\"", "\"\\ud800\"",
        "\"\\udfff\"", "\"\\uffff\"", "{", "}", "[", "]", "{]", "[}", "}}}}",
        "{\"k\":", "{\"k\":}", "{\"k\":1,", "{\"k\":true}", "{\"k\":false}",
        "9999999999999999999999999999999", "-9999999999999999999999999999999",
        "9223372036854775807", "-9223372036854775808", "-", "1e309"
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        ctx.step = 1000U + (uint32_t)i;
        check_json_invariants(&ctx, cases[i], strlen(cases[i]));
    }

    /* Exact semantic checks on surrogate & UTF-8 escapes */
    guard_init(&g_guarded, 16U);
    string_at("\"\\ud800\\u0041\"", g_guarded.buf, 16U);
    guard_verify(&ctx, &g_guarded, 16U);
    PBT_CHECK(&ctx, strcmp(g_guarded.buf, "?A") == 0);

    guard_init(&g_guarded, 16U);
    string_at("\"\\u0001\\u00e9\\u20ac\"", g_guarded.buf, 16U);
    guard_verify(&ctx, &g_guarded, 16U);
    PBT_CHECK(&ctx, g_guarded.buf[0] == '?');
}

static void test_json_deep_nesting(void) {
    pbt_ctx_t ctx = {"json_depth", PBT_SEED, 0};
    static const size_t depths[] = {1U, 16U, 128U, 255U, 256U, 257U, 512U, 1024U};

    for (size_t i = 0; i < sizeof(depths) / sizeof(depths[0]); i++) {
        size_t d = depths[i];
        s61_assert(d * 2U + 2U < NEST_BUF_MAX);
        ctx.step = (uint32_t)d;

        /* Balanced nested objects */
        memset(g_nest_buf, '{', d);
        memset(g_nest_buf + d, '}', d);
        g_nest_buf[d * 2U] = '\0';
        const char *end = behind(g_nest_buf);
        if (d <= 256U) {
            PBT_CHECK(&ctx, end == g_nest_buf + d * 2U);
        } else {
            PBT_CHECK(&ctx, end == NULL);
        }

        /* Unclosed nested arrays */
        memset(g_nest_buf, '[', d);
        g_nest_buf[d] = '\0';
        PBT_CHECK(&ctx, behind(g_nest_buf) == NULL);
        PBT_CHECK(&ctx, member(g_nest_buf, "k") == NULL);
    }
}

static void test_json_string_roundtrip(prng_t *rng) {
    pbt_ctx_t ctx = {"json_roundtrip", PBT_SEED, 0};

    for (uint32_t i = 0; i < 200U; i++) {
        ctx.step = i;
        size_t len = (size_t)prng_range(rng, 48U);
        for (size_t j = 0; j < len; j++) {
            g_fuzz_buf[j] = (char)(32U + prng_range(rng, 95U));
        }
        g_fuzz_buf[len] = '\0';

        Text t = {0};
        put_string(&t, g_fuzz_buf);
        PBT_CHECK(&ctx, !t.failed && t.data != NULL);
        const char *end = behind(t.data);
        PBT_CHECK(&ctx, end == t.data + t.size);

        guard_init(&g_guarded, 64U);
        string_at(t.data, g_guarded.buf, 64U);
        guard_verify(&ctx, &g_guarded, 64U);
        PBT_CHECK(&ctx, strcmp(g_guarded.buf, g_fuzz_buf) == 0);

        lib_free(t.data);
        PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);
    }
}

static void test_json_fuzz(prng_t *rng) {
    pbt_ctx_t ctx = {"json_fuzz", PBT_SEED, 0};

    for (uint32_t i = 0; i < JSON_FUZZ_CASES; i++) {
        ctx.step = i;
        size_t len = (i & 1U) == 0U
            ? gen_json_fuzz(rng, g_fuzz_buf, FUZZ_BUF_MAX)
            : gen_random_bytes(rng, g_fuzz_buf, FUZZ_BUF_MAX);
        check_json_invariants(&ctx, g_fuzz_buf, len);
    }
}

static void test_xml_unescape_and_text(prng_t *rng) {
    pbt_ctx_t ctx = {"xml_text", PBT_SEED, 0};

    static const struct {
        const char *in;
        const char *want;
    } exact[] = {
        {"", ""},
        {"&amp;&lt;&gt;&quot;&apos;", "&<>\"'"},
        {"&", "&"},
        {"&amp", "&amp"},
        {"&&amp;", "&&"},
        {"&unknown;x", "&unknown;x"}
    };
    for (size_t i = 0; i < sizeof(exact) / sizeof(exact[0]); i++) {
        ctx.step = (uint32_t)i;
        guard_init(&g_guarded, 32U);
        unescape(g_guarded.buf, 32U, exact[i].in, exact[i].in + strlen(exact[i].in));
        guard_verify(&ctx, &g_guarded, 32U);
        PBT_CHECK(&ctx, strcmp(g_guarded.buf, exact[i].want) == 0);
    }

    static const size_t sizes[] = {1U, 2U, 3U, 8U, 64U};
    for (uint32_t i = 0; i < XML_FUZZ_CASES; i++) {
        ctx.step = 100U + i;
        size_t len = gen_xml_fuzz(rng, g_fuzz_buf, 256U);
        for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
            guard_init(&g_guarded, sizes[s]);
            unescape(g_guarded.buf, sizes[s], g_fuzz_buf, g_fuzz_buf + len);
            guard_verify(&ctx, &g_guarded, sizes[s]);
        }
    }

    /* Text overflow rejection and copy/top_of bounds */
    Text t = {0};
    put_n(&t, "abc", (size_t)32 << 20);
    PBT_CHECK(&ctx, t.failed == 1);
    lib_free(t.data);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    guard_init(&g_guarded, 4U);
    copy(g_guarded.buf, 4U, NULL, 0U);
    guard_verify(&ctx, &g_guarded, 4U);
    PBT_CHECK(&ctx, g_guarded.buf[0] == '\0');
}

static void test_show_and_top_of(prng_t *rng) {
    pbt_ctx_t ctx = {"show_top", PBT_SEED, 0};

    static const char *const utf8_edges[] = {
        "", "\xC2", "\xC3", "\xC2\xA9", "\xC3\xBC", "\xE2\x82\xAC",
        "\xF0\x9F\x98\x80", "\xFF\xFE\x80", "ASCII-1234567890"
    };
    for (size_t i = 0; i < sizeof(utf8_edges) / sizeof(utf8_edges[0]); i++) {
        ctx.step = (uint32_t)i;
        show((int)(i % SLOT_COUNT), utf8_edges[i]);
        PBT_CHECK(&ctx, g_last_len < SLOT_SIZE);
    }

    for (uint32_t i = 0; i < SHOW_FUZZ_CASES; i++) {
        ctx.step = 100U + i;
        (void)gen_random_bytes(rng, g_fuzz_buf, 128U);
        int slot = (int)prng_range(rng, SLOT_COUNT);
        show(slot, g_fuzz_buf);
        PBT_CHECK(&ctx, g_last_slot == (unsigned)slot);
        PBT_CHECK(&ctx, g_last_len < SLOT_SIZE);
    }

    static const int nums[] = {0, 1, -1, 42, -9999, INT_MIN, INT_MAX};
    for (size_t i = 0; i < sizeof(nums) / sizeof(nums[0]); i++) {
        show_number(0, nums[i]);
        PBT_CHECK(&ctx, g_last_len > 0U && g_last_len < SLOT_SIZE);
    }

    for (uint32_t i = 0; i < 500U; i++) {
        ctx.step = 1000U + i;
        int marked = (int)prng_range(rng, 200U) - 20;
        int count = (int)prng_range(rng, 100U);
        int shown = (int)prng_range(rng, 40U);
        int top = top_of(marked, count, shown);
        PBT_CHECK(&ctx, top >= 0);
        if (count > shown) {
            PBT_CHECK(&ctx, top <= count - shown);
        } else {
            PBT_CHECK(&ctx, top == 0);
        }
    }
}

static void test_arena_edge_cases(void) {
    pbt_ctx_t ctx = {"arena_edge", PBT_SEED, 0};
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    lib_free(NULL);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    void *z = lib_alloc(0U);
    PBT_CHECK(&ctx, z != NULL);
    PBT_CHECK(&ctx, ((uintptr_t)z & 15U) == 0U);
    lib_free(z);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    PBT_CHECK(&ctx, lib_alloc(SIZE_MAX) == NULL);
    PBT_CHECK(&ctx, lib_alloc((size_t)64 << 20) == NULL);
    PBT_CHECK(&ctx, lib_calloc(SIZE_MAX, 2U) == NULL);
    PBT_CHECK(&ctx, lib_calloc((size_t)1 << 20, (size_t)1 << 20) == NULL);

    unsigned char *c = lib_calloc(32U, 4U);
    PBT_CHECK(&ctx, c != NULL);
    for (size_t i = 0; i < 128U; i++) {
        PBT_CHECK(&ctx, c[i] == 0U);
    }
    memset(c, 0x3C, 128U);
    PBT_CHECK(&ctx, lib_realloc(c, SIZE_MAX) == NULL);
    for (size_t i = 0; i < 128U; i++) {
        PBT_CHECK(&ctx, c[i] == 0x3CU);
    }
    PBT_CHECK(&ctx, lib_realloc(c, 0U) == NULL);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    char *d1 = lib_strdup("hello");
    char *d2 = lib_strndup("abcdef", 3U);
    PBT_CHECK(&ctx, d1 != NULL && strcmp(d1, "hello") == 0);
    PBT_CHECK(&ctx, d2 != NULL && strcmp(d2, "abc") == 0);
    lib_free(d1);
    lib_free(d2);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);
}

static void arena_check_slot(const pbt_ctx_t *ctx, const arena_slot_t *s) {
    if (s->ptr == NULL) {
        return;
    }
    PBT_CHECK(ctx, ((uintptr_t)s->ptr & 15U) == 0U);
    for (size_t i = 0; i < s->size; i++) {
        PBT_CHECK(ctx, s->ptr[i] == s->pattern);
    }
}

static void arena_do_realloc(const pbt_ctx_t *ctx, prng_t *rng, arena_slot_t *s) {
    size_t next_sz = (size_t)prng_range(rng, ARENA_ALLOC_MAX);
    unsigned char *next_ptr = lib_realloc(s->ptr, next_sz);
    if (next_sz == 0U) {
        PBT_CHECK(ctx, next_ptr == NULL);
        s->ptr = NULL;
        s->size = 0U;
        return;
    }
    PBT_CHECK(ctx, next_ptr != NULL);
    PBT_CHECK(ctx, ((uintptr_t)next_ptr & 15U) == 0U);
    size_t keep = s->size < next_sz ? s->size : next_sz;
    for (size_t i = 0; i < keep; i++) {
        PBT_CHECK(ctx, next_ptr[i] == s->pattern);
    }
    s->pattern = (unsigned char)(1U + prng_range(rng, 254U));
    memset(next_ptr, s->pattern, next_sz);
    s->ptr = next_ptr;
    s->size = next_sz;
}

static void test_arena_fuzz(prng_t *rng) {
    pbt_ctx_t ctx = {"arena_fuzz", PBT_SEED, 0};
    memset(g_slots, 0, sizeof(g_slots));

    for (uint32_t step = 0; step < ARENA_FUZZ_STEPS; step++) {
        ctx.step = step;
        arena_slot_t *s = &g_slots[prng_range(rng, ARENA_SLOTS)];
        uint32_t op = prng_range(rng, 3U);

        if (s->ptr == NULL) {
            size_t sz = (size_t)prng_range(rng, ARENA_ALLOC_MAX);
            unsigned char *p = (op == 0U) ? lib_calloc(1U, sz) : lib_alloc(sz);
            PBT_CHECK(&ctx, p != NULL);
            if (op == 0U) {
                for (size_t i = 0; i < sz; i++) {
                    PBT_CHECK(&ctx, p[i] == 0U);
                }
            }
            s->pattern = (unsigned char)(1U + prng_range(rng, 254U));
            if (sz > 0U) {
                memset(p, s->pattern, sz);
            }
            s->ptr = p;
            s->size = sz;
        } else if (op == 0U) {
            arena_check_slot(&ctx, s);
            lib_free(s->ptr);
            s->ptr = NULL;
            s->size = 0U;
        } else {
            arena_check_slot(&ctx, s);
            arena_do_realloc(&ctx, rng, s);
        }
    }

    for (size_t i = 0; i < ARENA_SLOTS; i++) {
        arena_check_slot(&ctx, &g_slots[i]);
        lib_free(g_slots[i].ptr);
        g_slots[i].ptr = NULL;
        g_slots[i].size = 0U;
    }
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    /* Coalescing verification: single 32 MiB block must succeed after full free. */
    void *big = lib_alloc(ARENA_COALESCE_BYTES);
    PBT_CHECK(&ctx, big != NULL);
    lib_free(big);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);
}

static size_t read_play_file(char *out, size_t cap) {
    FILE *f = fopen(PLAY_FILE, "rb");
    if (f == NULL) {
        return 0U;
    }
    size_t n = fread(out, 1U, cap - 1U, f);
    (void)fclose(f);
    out[n] = '\0';
    return n;
}

static size_t gen_track_json_fuzz(prng_t *rng, char *buf, size_t cap) {
    static const char *const base_tracks[] = {
        "{\"program\":{\"type\":0},\"arrangementClipMap\":[{\"key\":0,\"value\":"
        "{\"startPulses\":0,\"endPulses\":7680,\"eventList\":{\"events\":["
        "{\"time\":0,\"note\":{\"note\":36,\"length\":480}},"
        "{\"time\":480,\"muted\":true,\"note\":{\"note\":38,\"length\":240}}]}}}]}",
        "{\"program\":{\"type\":3},\"sharedClipMap\":[{\"key\":1,\"value\":"
        "{\"loopStartPulses\":0,\"loopEndPulses\":3840,\"eventList\":{\"events\":["
        "{\"time\":960,\"note\":{\"note\":60,\"length\":960}}]}}}]}"
    };
    if (prng_range(rng, 3U) == 0U) {
        return gen_json_fuzz(rng, buf, cap);
    }
    const char *src = base_tracks[prng_range(rng, 2U)];
    size_t len = strlen(src);
    s61_assert(len < cap);
    memcpy(buf, src, len + 1U);

    /* Mutate 1..8 bytes and optionally truncate at a random offset */
    uint32_t flips = 1U + prng_range(rng, 8U);
    for (uint32_t i = 0; i < flips && len > 0U; i++) {
        size_t idx = (size_t)prng_range(rng, (uint32_t)len);
        buf[idx] = (char)(prng_next(rng) & 0xFFU);
    }
    if (prng_range(rng, 2U) == 0U && len > 1U) {
        len = (size_t)prng_range(rng, (uint32_t)len);
        buf[len] = '\0';
    }
    return len;
}

static void test_notes_play_edge_cases(void) {
    pbt_ctx_t ctx = {"notes_edge", PBT_SEED, 0};
    (void)mkdir(EFFECTS_FOLDER, 0700);

    notes_play(NULL);
    PBT_CHECK(&ctx, access(PLAY_FILE, F_OK) != 0);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);

    static const char *const valid_drum =
        "{\"program\":{\"type\":0},\"arrangementClipMap\":[{\"key\":0,\"value\":"
        "{\"startPulses\":0,\"endPulses\":7680,\"loopStartPulses\":0,\"loopEndPulses\":7680,"
        "\"eventList\":{\"events\":[{\"time\":120,\"note\":{\"note\":36,\"length\":480}},"
        "{\"time\":240,\"muted\":true,\"note\":{\"note\":38,\"length\":240}}]}}}]}";
    notes_play(valid_drum);
    PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);
    size_t n = read_play_file(g_verify_buf, sizeof(g_verify_buf));
    PBT_CHECK(&ctx, n > 0U);
    PBT_CHECK(&ctx, strncmp(g_verify_buf, "return {drum=true,clips={\n", 26U) == 0);
    PBT_CHECK(&ctx, strstr(g_verify_buf, "notes={120,36,480,},count=2") != NULL);

    static const char *const bad_tracks[] = {
        "", "{}", "{", "[]", "null", "{\"program\":123}",
        "{\"arrangementClipMap\":[1,2,3]}",
        "{\"sharedClipMap\":[{\"key\":\"bad\",\"value\":[]}]}"
    };
    for (size_t i = 0; i < sizeof(bad_tracks) / sizeof(bad_tracks[0]); i++) {
        ctx.step = (uint32_t)i;
        notes_play(bad_tracks[i]);
        PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);
        n = read_play_file(g_verify_buf, sizeof(g_verify_buf));
        PBT_CHECK(&ctx, n > 0U && strncmp(g_verify_buf, "return {drum=", 13U) == 0);
    }
}

static void test_notes_play_fuzz(prng_t *rng) {
    pbt_ctx_t ctx = {"notes_fuzz", PBT_SEED, 0};

    for (uint32_t i = 0; i < NOTES_FUZZ_CASES; i++) {
        ctx.step = i;
        (void)gen_track_json_fuzz(rng, g_fuzz_buf, FUZZ_BUF_MAX);
        notes_play(g_fuzz_buf);
        PBT_CHECK(&ctx, lib_arena_used_bytes() == 0U);
        if ((i & 31U) == 0U) {
            size_t n = read_play_file(g_verify_buf, sizeof(g_verify_buf));
            PBT_CHECK(&ctx, n > 0U && strncmp(g_verify_buf, "return {drum=", 13U) == 0);
        }
    }
    (void)unlink(PLAY_FILE);
}

static void make_dirs(const pbt_ctx_t *ctx, const char *root, const char *rel) {
    s61_assert(ctx != NULL);
    s61_assert(root != NULL);
    s61_assert(rel != NULL);
    char path[PATH_MAX];
    int len = snprintf(path, sizeof(path), "%s/%s", root, rel);
    PBT_CHECK(ctx, len > 0 && (size_t)len < sizeof(path));
    size_t root_len = strlen(root);
    for (size_t i = root_len + 1U; path[i] != '\0'; i++) {
        if (path[i] == '/') {
            path[i] = '\0';
            (void)mkdir(path, 0700);
            path[i] = '/';
        }
    }
    (void)mkdir(path, 0700);
}

static void write_synth_preset(
    const pbt_ctx_t *ctx,
    const char *root,
    const char *rel_dir,
    const char *plugin_name,
    const char *uid_hex,
    int is_instrument)
{
    s61_assert(ctx != NULL);
    s61_assert(root != NULL);
    s61_assert(rel_dir != NULL);
    s61_assert(plugin_name != NULL);
    s61_assert(uid_hex != NULL);
    make_dirs(ctx, root, rel_dir);
    char path[PATH_MAX];
    int len = snprintf(path, sizeof(path), "%s/%s/01-Init.xpl", root, rel_dir);
    PBT_CHECK(ctx, len > 0 && (size_t)len < sizeof(path));
    FILE *f = fopen(path, "wb");
    PBT_CHECK(ctx, f != NULL);
    int n = fprintf(
        f,
        "<PRESET><PLUGIN name=\"%s\" uid=\"%s\" file=\"%s\" format=\"MPC\" "
        "manufacturer=\"Akai Professional\" isInstrument=\"%d\"/></PRESET>\n",
        plugin_name,
        uid_hex,
        plugin_name,
        is_instrument ? 1 : 0);
    PBT_CHECK(ctx, n > 0);
    PBT_CHECK(ctx, fclose(f) == 0);
}

static int count_plugin_name(const Effect *list, int count, const char *name) {
    s61_assert(count >= 0);
    s61_assert(name != NULL);
    int found = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(list[i].name, name) == 0) {
            found++;
        }
    }
    return found;
}

static void cleanup_synth_tree(const char *root) {
    static const char *const files[] = {
        "usr/share/Akai/Content/Synths/FactorySynthA/Presets/01-Init.xpl",
        "usr/share/Akai/Content/Synths/SharedSynth/Presets/01-Init.xpl",
        "synths/Synths/Gen2SynthB/Presets/01-Init.xpl",
        "synths/Synths/SharedSynth/Presets/01-Init.xpl",
        "synths/Synths/Gen2Effect/Presets/01-Init.xpl",
        "nvme/Synths/NvmeSynthC/Presets/01-Init.xpl",
        "nvme/Synths/Gen2SynthB/Presets/01-Init.xpl"
    };
    static const char *const dirs[] = {
        "usr/share/Akai/Content/Synths/FactorySynthA/Presets",
        "usr/share/Akai/Content/Synths/FactorySynthA",
        "usr/share/Akai/Content/Synths/SharedSynth/Presets",
        "usr/share/Akai/Content/Synths/SharedSynth",
        "usr/share/Akai/Content/Synths",
        "usr/share/Akai/Content",
        "usr/share/Akai",
        "usr/share",
        "usr",
        "synths/Synths/Gen2SynthB/Presets",
        "synths/Synths/Gen2SynthB",
        "synths/Synths/SharedSynth/Presets",
        "synths/Synths/SharedSynth",
        "synths/Synths/Gen2Effect/Presets",
        "synths/Synths/Gen2Effect",
        "synths/Synths",
        "synths",
        "nvme/Synths/NvmeSynthC/Presets",
        "nvme/Synths/NvmeSynthC",
        "nvme/Synths/Gen2SynthB/Presets",
        "nvme/Synths/Gen2SynthB",
        "nvme/Synths",
        "nvme"
    };
    char path[PATH_MAX];
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        int len = snprintf(path, sizeof(path), "%s/%s", root, files[i]);
        if (len > 0 && (size_t)len < sizeof(path)) {
            (void)unlink(path);
        }
    }
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        int len = snprintf(path, sizeof(path), "%s/%s", root, dirs[i]);
        if (len > 0 && (size_t)len < sizeof(path)) {
            (void)rmdir(path);
        }
    }
    (void)rmdir(root);
}

static void test_find_plugins_gen2_synths(void) {
    pbt_ctx_t ctx = {"gen2_synths", PBT_SEED, 0};
    PBT_CHECK(&ctx, load_zlib() != 0);

    char tmpl[] = "/tmp/s61_gen2_synths_XXXXXX";
    char *root = mkdtemp(tmpl);
    PBT_CHECK(&ctx, root != NULL);

    write_synth_preset(
        &ctx, root, "usr/share/Akai/Content/Synths/FactorySynthA/Presets",
        "FactorySynthA", "41437331", 1);
    write_synth_preset(
        &ctx, root, "usr/share/Akai/Content/Synths/SharedSynth/Presets",
        "SharedSynth", "41437332", 1);
    write_synth_preset(
        &ctx, root, "synths/Synths/Gen2SynthB/Presets",
        "Gen2SynthB", "41437333", 1);
    write_synth_preset(
        &ctx, root, "synths/Synths/SharedSynth/Presets",
        "SharedSynth", "41437332", 1);
    write_synth_preset(
        &ctx, root, "synths/Synths/Gen2Effect/Presets",
        "AIR Reverb", "41436531", 0);
    write_synth_preset(
        &ctx, root, "nvme/Synths/NvmeSynthC/Presets",
        "NvmeSynthC", "41437334", 1);
    write_synth_preset(
        &ctx, root, "nvme/Synths/Gen2SynthB/Presets",
        "Gen2SynthB", "41437333", 1);

    find_plugins_in(root);

    PBT_CHECK(&ctx, instrument_count == 4);
    PBT_CHECK(&ctx, count_plugin_name(instruments, instrument_count, "FactorySynthA") == 1);
    PBT_CHECK(&ctx, count_plugin_name(instruments, instrument_count, "Gen2SynthB") == 1);
    PBT_CHECK(&ctx, count_plugin_name(instruments, instrument_count, "NvmeSynthC") == 1);
    PBT_CHECK(&ctx, count_plugin_name(instruments, instrument_count, "SharedSynth") == 1);
    PBT_CHECK(&ctx, effect_count == 5);
    PBT_CHECK(&ctx, count_plugin_name(effects, effect_count, "AIR Reverb") == 1);

    cleanup_synth_tree(root);
}

int main(void) {
    struct timespec t0;
    struct timespec t1;
    (void)clock_gettime(CLOCK_MONOTONIC, &t0);

    prng_t rng = {.state = PBT_SEED};

    test_json_edge_cases();
    test_json_deep_nesting();
    test_json_string_roundtrip(&rng);
    test_json_fuzz(&rng);
    test_xml_unescape_and_text(&rng);
    test_show_and_top_of(&rng);
    test_arena_edge_cases();
    test_arena_fuzz(&rng);
    test_notes_play_edge_cases();
    test_notes_play_fuzz(&rng);
    test_find_plugins_gen2_synths();

    (void)clock_gettime(CLOCK_MONOTONIC, &t1);
    double elapsed = (double)(t1.tv_sec - t0.tv_sec) +
                     (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9;

    (void)printf(
        "PASS test_file_parsers_pbt: json=%d xml=%d show=%d arena=%d notes=%d (%.3fs)\n",
        JSON_FUZZ_CASES,
        XML_FUZZ_CASES,
        SHOW_FUZZ_CASES,
        ARENA_FUZZ_STEPS,
        NOTES_FUZZ_CASES,
        elapsed);
    return 0;
}
