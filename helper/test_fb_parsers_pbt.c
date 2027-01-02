#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "meters.h"
#include "s61_assert.h"
#include "scale.h"
#include "screens.h"
#include "sequences.h"
#include "wave.h"
#include "window.h"

enum {
    FB_W = 1280,
    FB_H = 800,
    FB_PIXELS = FB_W * FB_H,

    METERS_FUZZ_CASES = 40,
    WAVE_FUZZ_CASES = 40,
    SCALE_FUZZ_CASES = 80,
    WINDOW_FUZZ_CASES = 24,
    SEQ_FUZZ_CASES = 32,

    MPC_COLOR_COUNT = 11,
    EXTREME_PAT_COUNT = 6,
    MUTATE_BLOCKS = 24
};

static const uint64_t PBT_DEFAULT_SEED = 0x6662706172736572ULL;

static const uint32_t MPC_UI_COLORS[MPC_COLOR_COUNT] = {
    0x171717u, 0x222222u, 0x242428u, 0x1E1D1Eu,
    0x2F2F34u, 0x6A6A6Cu, 0xC7CDE1u, 0xD31145u,
    0xE81F40u, 0x36B2FFu, 0x404041u
};

/* Static BSS buffers: zero heap allocation (TigerStyle). */
static uint32_t g_fb[FB_PIXELS];
static uint32_t g_wave_rows[WAVE_MPC_H * WAVE_MPC_W];
static struct window g_win;
static struct sequence_view g_seq_view;
static struct name_picture g_name_pic;

typedef struct {
    uint64_t state;
} prng_t;

typedef struct {
    const char *suite_name;
    uint64_t seed;
    uint32_t case_index;
    int turned;
} pbt_ctx_t;

S61_STATIC_ASSERT(FB_W == 1280 && FB_H == 800, "MPC framebuffer must be 1280x800");
S61_STATIC_ASSERT(FB_W == WAVE_MPC_W, "Wave width must match MPC width");
S61_STATIC_ASSERT(COPY_ROWS == SCREEN_H, "Window copy rows must match SCREEN_H");

_Noreturn static void pbt_fail(
    const pbt_ctx_t *ctx,
    const char *file_path,
    int line_number,
    const char *cond_text)
{
    s61_assert(ctx != NULL);
    (void)fprintf(
        stderr,
        "PBT FAILED [%s] seed=0x%" PRIx64 " case=%" PRIu32 " turned=%d at %s:%d: %s\n",
        ctx->suite_name,
        ctx->seed,
        ctx->case_index,
        ctx->turned,
        file_path,
        line_number,
        cond_text);
    (void)fflush(stderr);
    abort();
}

#define PBT_CHECK(cond, ctx_ptr)                                        \
    do {                                                                \
        if (!(cond)) {                                                  \
            pbt_fail((ctx_ptr), __FILE__, __LINE__, #cond);             \
        }                                                               \
    } while (0)

static void prng_init(prng_t *rng, uint64_t seed)
{
    s61_assert(rng != NULL);
    rng->state = seed != 0u ? seed : PBT_DEFAULT_SEED;
}

static uint64_t prng_next_u64(prng_t *rng)
{
    s61_assert(rng != NULL);
    uint64_t x = rng->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng->state = x;
    return x * 2685821657736338717ULL;
}

static uint32_t prng_next_u32(prng_t *rng)
{
    return (uint32_t)(prng_next_u64(rng) >> 32);
}

static uint32_t prng_range(prng_t *rng, uint32_t bound)
{
    s61_assert(bound > 0u);
    return prng_next_u32(rng) % bound;
}

static uint64_t parse_seed_arg(int argc, char **argv)
{
    if (argc < 2 || argv[1] == NULL || argv[1][0] == '\0') {
        return PBT_DEFAULT_SEED;
    }
    char *end = NULL;
    unsigned long long parsed = strtoull(argv[1], &end, 0);
    if (end == argv[1] || *end != '\0' || parsed == 0ULL) {
        return PBT_DEFAULT_SEED;
    }
    return (uint64_t)parsed;
}

static void fb_put(int turned, int x, int y, uint32_t color)
{
    s61_assert(x >= 0 && x < FB_W);
    s61_assert(y >= 0 && y < FB_H);
    size_t idx = turned != 0
        ? (size_t)(FB_W - 1 - x) * (size_t)FB_H + (size_t)y
        : (size_t)y * (size_t)FB_W + (size_t)x;
    g_fb[idx] = color;
}

static void fb_fill_solid(uint32_t color)
{
    for (size_t i = 0; i < (size_t)FB_PIXELS; ++i) {
        g_fb[i] = color;
    }
}

static void fb_fill_rect(int turned, int x0, int y0, int w, int h, uint32_t color)
{
    int x1 = x0 + w;
    int y1 = y0 + h;
    if (x0 < 0) { x0 = 0; }
    if (y0 < 0) { y0 = 0; }
    if (x1 > FB_W) { x1 = FB_W; }
    if (y1 > FB_H) { y1 = FB_H; }
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            fb_put(turned, x, y, color);
        }
    }
}

static void fb_fill_extreme(int pat, int turned, prng_t *rng)
{
    if (pat == 0) {
        fb_fill_solid(0x00000000u);
    } else if (pat == 1) {
        fb_fill_solid(0xFFFFFFFFu);
    } else if (pat == 2) {
        for (int y = 0; y < FB_H; ++y) {
            for (int x = 0; x < FB_W; ++x) {
                uint32_t c = ((x ^ y) & 1) != 0 ? 0xFFFFFFFFu : 0x00000000u;
                fb_put(turned, x, y, c);
            }
        }
    } else if (pat == 3) {
        for (int y = 0; y < FB_H; ++y) {
            for (int x = 0; x < FB_W; ++x) {
                uint32_t r = (uint32_t)((x * 255) / (FB_W - 1));
                uint32_t g = (uint32_t)(((FB_W - 1 - x) * 255) / (FB_W - 1));
                fb_put(turned, x, y, (r << 16) | (g << 8) | (r ^ g));
            }
        }
    } else if (pat == 4) {
        for (int y = 0; y < FB_H; ++y) {
            uint32_t v = (uint32_t)((y * 255) / (FB_H - 1));
            uint32_t c = (v << 16) | ((255u - v) << 8) | ((v * 3u) & 255u);
            for (int x = 0; x < FB_W; ++x) {
                fb_put(turned, x, y, c);
            }
        }
    } else {
        for (size_t i = 0; i < (size_t)FB_PIXELS; ++i) {
            g_fb[i] = prng_next_u32(rng);
        }
    }
}

static void fb_mutate_random(int turned, prng_t *rng, int blocks)
{
    for (int i = 0; i < blocks; ++i) {
        int x0 = (int)prng_range(rng, FB_W);
        int y0 = (int)prng_range(rng, FB_H);
        int w = 1 + (int)prng_range(rng, 96u);
        int h = 1 + (int)prng_range(rng, 64u);
        uint32_t c = (prng_next_u32(rng) & 1u) != 0u
            ? MPC_UI_COLORS[prng_range(rng, MPC_COLOR_COUNT)]
            : prng_next_u32(rng);
        fb_fill_rect(turned, x0, y0, w, h, c);
    }
}

static void fb_synth_mixer(int turned, prng_t *rng)
{
    fb_fill_solid(0x171717u);
    fb_put(turned, 212, 741, 0x000000u);
    int active_tab = (int)prng_range(rng, 4u);
    for (int t = 0; t < 4; ++t) {
        uint32_t tc = t == active_tab ? 0xD31145u : 0x242428u;
        fb_put(turned, 106 + 213 * t, 741, tc);
    }
    for (int s = 0; s < METER_STRIPS; ++s) {
        uint32_t col = 0x4080C0u ^ (prng_next_u32(rng) & 0xBF7F3Fu);
        fb_fill_rect(turned, 10 + s * 159, 0, 140, 10, col);
        fb_put(turned, 160 + s * 159, 400, 0x000000u);
        fb_put(turned, 161 + s * 159, 400, 0x000000u);
        int h_left = (int)prng_range(rng, METER_FULL);
        int h_right = (int)prng_range(rng, METER_FULL);
        fb_fill_rect(turned, 64 + s * 159, 651 - h_left, 4, h_left, col);
        fb_fill_rect(turned, 99 + s * 159, 651 - h_right, 4, h_right, col);
    }
}

static void fb_synth_arrange(int turned, prng_t *rng)
{
    fb_fill_solid(0x171717u);
    fb_put(turned, 40, 104, 0xD31145u);
    fb_put(turned, 300, 90, 0x171717u);
    fb_put(turned, 1200, 104, 0x171717u);
    fb_put(turned, 850, 770, 0x000000u);
    fb_put(turned, 30, 770, 0x171717u);
    fb_put(turned, 640, 742, 0x000000u);
    int y = 232;
    while (y < 720) {
        int h = 12 + (int)prng_range(rng, 48u);
        if (y + h > 734) { break; }
        uint32_t col = 0x505050u | (prng_next_u32(rng) & 0xAFAFAFu);
        fb_fill_rect(turned, 0, y, 8, h, col);
        fb_fill_rect(turned, 200, y + 3, 180, h > 6 ? h - 6 : 2, col);
        y += h + 2;
    }
}

static void check_meters_on_picture(struct picture *p, const pbt_ctx_t *ctx)
{
    unsigned long prev_looks = p->looks;
    int mixer_ok = meters_mixer_shown(p);
    PBT_CHECK(mixer_ok == 0 || mixer_ok == 1, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    prev_looks = p->looks;

    int first_trk = meters_first_track(p);
    PBT_CHECK(first_trk >= 0, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    prev_looks = p->looks;

    char fx_names[METER_STRIPS][METER_STRIP_NAME];
    memset(fx_names, 'Z', sizeof fx_names);
    int fx_ok = meters_effects_strips(p, fx_names);
    PBT_CHECK(fx_ok == 0 || fx_ok == 1, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    if (fx_ok != 0) {
        for (int s = 0; s < METER_STRIPS; ++s) {
            PBT_CHECK(memchr(fx_names[s], '\0', METER_STRIP_NAME) != NULL, ctx);
        }
    }
    prev_looks = p->looks;

    struct strip mixer_strips[METER_STRIPS];
    meters_read_mixer(p, mixer_strips);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    for (int s = 0; s < METER_STRIPS; ++s) {
        PBT_CHECK(mixer_strips[s].used == 0 || mixer_strips[s].used == 1, ctx);
        PBT_CHECK(mixer_strips[s].level[0] >= -1 && mixer_strips[s].level[0] <= METER_FULL, ctx);
        PBT_CHECK(mixer_strips[s].level[1] >= -1 && mixer_strips[s].level[1] <= METER_FULL, ctx);
    }
    prev_looks = p->looks;

    int main_ok = meters_main_shown(p);
    PBT_CHECK(main_ok == 0 || main_ok == 1, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    prev_looks = p->looks;

    int main_width = meters_main_width(p);
    PBT_CHECK(main_width >= 0 && main_width <= 2, ctx);
    PBT_CHECK(main_width == 0 || main_ok == 1, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    prev_looks = p->looks;

    struct strip main_strips[2];
    meters_read_main(p, main_strips);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    for (int s = 0; s < 2; ++s) {
        PBT_CHECK(main_strips[s].used == 0 || main_strips[s].used == 1, ctx);
        PBT_CHECK(main_strips[s].level[0] >= -1 && main_strips[s].level[0] <= METER_FULL, ctx);
        PBT_CHECK(main_strips[s].level[1] >= -1 && main_strips[s].level[1] <= METER_FULL, ctx);
    }
}

static void check_arrange_on_picture(struct picture *p, const pbt_ctx_t *ctx)
{
    unsigned long prev_looks = p->looks;
    int arr_ok = meters_arrange_shown(p);
    PBT_CHECK(arr_ok == 0 || arr_ok == 1, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);
    prev_looks = p->looks;

    struct lane lanes[LANES_MAX];
    int n_lanes = meters_find_lanes(p, lanes);
    PBT_CHECK(n_lanes >= 0 && n_lanes <= LANES_MAX, ctx);
    PBT_CHECK(p->looks >= prev_looks, ctx);

    unsigned char cells[LANE_CELLS];
    for (int i = 0; i < n_lanes; ++i) {
        PBT_CHECK(lanes[i].y >= 0, ctx);
        PBT_CHECK(lanes[i].h > 0, ctx);
        PBT_CHECK(lanes[i].y + lanes[i].h <= FB_H, ctx);
        for (int odd = 0; odd <= 1; ++odd) {
            prev_looks = p->looks;
            meters_read_lane(p, &lanes[i], odd, cells);
            PBT_CHECK(p->looks >= prev_looks, ctx);
            for (int c = 0; c < LANE_CELLS; ++c) {
                PBT_CHECK(cells[c] == 0u || cells[c] == 1u, ctx);
            }
        }
    }
}

static void test_meters_pure_helpers(uint64_t seed)
{
    pbt_ctx_t ctx = { "meters_pure", seed, 0u, 0 };
    PBT_CHECK(meters_place('T', 1) == 1, &ctx);
    PBT_CHECK(meters_place('T', MASTERS - 1) == MASTERS - 1, &ctx);
    PBT_CHECK(meters_place('T', 0) == 0 && meters_place('T', MASTERS) == 0, &ctx);
    PBT_CHECK(meters_place('B', 1) == MASTERS + 1 && meters_place('B', 8) == MASTERS + 8, &ctx);
    PBT_CHECK(meters_place('B', 0) == 0 && meters_place('B', 9) == 0, &ctx);
    PBT_CHECK(meters_place('R', 1) == MASTERS + 9 && meters_place('R', 4) == MASTERS + 12, &ctx);
    PBT_CHECK(meters_place('R', 0) == 0 && meters_place('R', 5) == 0, &ctx);
    PBT_CHECK(meters_place('O', 1) == MASTERS + 13 && meters_place('O', 16) == MASTERS + 28, &ctx);
    PBT_CHECK(meters_place('O', 0) == 0 && meters_place('O', 17) == 0, &ctx);
    PBT_CHECK(meters_place('X', 1) == 0 && meters_place('\0', 1) == 0, &ctx);

    PBT_CHECK(meters_db(-10) == -100.0 && meters_db(0) == -100.0, &ctx);
    double prev_db = meters_db(1);
    PBT_CHECK(isfinite(prev_db), &ctx);
    for (int lvl = 2; lvl <= METER_FULL; ++lvl) {
        double db = meters_db(lvl);
        PBT_CHECK(isfinite(db) && db > prev_db, &ctx);
        prev_db = db;
    }
    PBT_CHECK(fabs(meters_db(METER_FULL) - 6.0) < 1e-9, &ctx);
}

// Draws the Main page at its narrow or wide layout (see the `narrow`/`wide` struct main_page in
// meters.c) and checks meters_main_width tells the two apart. No Lua consumer of the width yet.
static void draw_main_narrow(int turned, uint32_t color, int left, int right)
{
    fb_fill_rect(turned, 0, 0, 1280, 800, 0x171717u);
    fb_fill_rect(turned, 120, 118, 64, 612, 0x242428u);
    fb_fill_rect(turned, 188, 118, 64, 612, 0x242428u);
    fb_fill_rect(turned, 120, 118, 64, 5, color);
    fb_fill_rect(turned, 188, 118, 64, 5, 0xA2A9ADu);
    fb_fill_rect(turned, 134, 730 - left, 34, left, color);
    fb_fill_rect(turned, 202, 730 - right, 34, right, 0xA2A9ADu);
}

static void draw_main_wide(int turned, uint32_t color, int left, int right)
{
    fb_fill_rect(turned, 0, 0, 1280, 800, 0x171717u);
    fb_fill_rect(turned, 120, 118, 268, 612, 0x242428u);
    fb_fill_rect(turned, 392, 118, 268, 612, 0x242428u);
    fb_fill_rect(turned, 120, 118, 268, 5, color);
    fb_fill_rect(turned, 392, 118, 268, 5, 0xA2A9ADu);
    fb_fill_rect(turned, 141, 674 - left, 22, left, color);
    fb_fill_rect(turned, 413, 674 - right, 22, right, 0xA2A9ADu);
}

static void test_meters_main_width_exact(const pbt_ctx_t *base_ctx)
{
    pbt_ctx_t ctx = *base_ctx;
    for (int turned = 0; turned <= 1; ++turned) {
        ctx.turned = turned;
        struct picture pic = { g_fb, turned, 0UL };

        ctx.case_index++;
        draw_main_narrow(turned, 0x00AAFFu, METER_FULL, METER_FULL / 2);
        PBT_CHECK(meters_main_shown(&pic) == 1, &ctx);
        PBT_CHECK(meters_main_width(&pic) == 1, &ctx);

        ctx.case_index++;
        draw_main_wide(turned, 0x00AAFFu, METER_FULL, METER_FULL / 2);
        PBT_CHECK(meters_main_shown(&pic) == 1, &ctx);
        PBT_CHECK(meters_main_width(&pic) == 2, &ctx);

        ctx.case_index++;
        fb_fill_solid(0x171717u);
        PBT_CHECK(meters_main_shown(&pic) == 0, &ctx);
        PBT_CHECK(meters_main_width(&pic) == 0, &ctx);
    }
}

static void run_meters_suite(uint64_t seed)
{
    test_meters_pure_helpers(seed);
    pbt_ctx_t exact_ctx = { "meters_main_width", seed, 0u, 0 };
    test_meters_main_width_exact(&exact_ctx);
    prng_t rng;
    prng_init(&rng, seed ^ 0x11111111ULL);
    pbt_ctx_t ctx = { "meters", seed, 0u, 0 };

    for (int turned = 0; turned <= 1; ++turned) {
        ctx.turned = turned;
        struct picture pic = { g_fb, turned, 0UL };
        for (int p = 0; p < EXTREME_PAT_COUNT; ++p) {
            ctx.case_index++;
            fb_fill_extreme(p, turned, &rng);
            check_meters_on_picture(&pic, &ctx);
            check_arrange_on_picture(&pic, &ctx);
        }
        for (int c = 0; c < MPC_COLOR_COUNT; ++c) {
            ctx.case_index++;
            fb_fill_solid(MPC_UI_COLORS[c]);
            check_meters_on_picture(&pic, &ctx);
            check_arrange_on_picture(&pic, &ctx);
        }
        for (int i = 0; i < METERS_FUZZ_CASES; ++i) {
            ctx.case_index++;
            if ((i % 3) == 0) {
                fb_synth_mixer(turned, &rng);
            } else if ((i % 3) == 1) {
                fb_synth_arrange(turned, &rng);
            } else {
                fb_mutate_random(turned, &rng, MUTATE_BLOCKS);
            }
            check_meters_on_picture(&pic, &ctx);
            check_arrange_on_picture(&pic, &ctx);
        }
    }
}

static void check_wave_struct(const struct wave *w, const pbt_ctx_t *ctx)
{
    PBT_CHECK(w->start >= -1 && w->start < WAVE_COLUMNS, ctx);
    PBT_CHECK(w->end >= -1 && w->end < WAVE_COLUMNS, ctx);
    PBT_CHECK(w->loop >= -1 && w->loop < WAVE_COLUMNS, ctx);
    PBT_CHECK(w->head >= -1 && w->head < WAVE_COLUMNS, ctx);
    for (int i = 0; i < WAVE_COLUMNS; ++i) {
        PBT_CHECK(w->up[i] >= -1000 && w->up[i] <= 1000, ctx);
        PBT_CHECK(w->down[i] >= -1000 && w->down[i] <= 1000, ctx);
    }
}

static void check_wave_on_picture(struct picture *p, const pbt_ctx_t *ctx)
{
    int page = wave_page(p);
    PBT_CHECK(page >= 0 && page <= 16, ctx);

    int sw = wave_switches(p);
    PBT_CHECK(sw >= 0 && sw <= 7, ctx);

    int pfx = wave_pad_effects(p);
    PBT_CHECK(pfx >= 0 && pfx <= (PAD_PAGE | PAD_WINDOW | PAD_ALL | 15), ctx);

    wave_copy(p, g_wave_rows);

    static const int kinds[4] = {
        WAVE_SAMPLE, WAVE_OSCILLATOR, WAVE_MONO, WAVE_STEREO
    };
    for (int k = 0; k < 4; ++k) {
        struct wave w;
        memset(&w, 0xA5, sizeof w);
        int ok = wave_read(g_wave_rows, kinds[k], &w);
        PBT_CHECK(ok == 0 || ok == 1, ctx);
        if (ok != 0) {
            check_wave_struct(&w, ctx);
        }
    }
}

static void fb_synth_wave(int turned, prng_t *rng)
{
    fb_fill_solid(0x171717u);
    int is_osc = (int)prng_range(rng, 2u);
    fb_put(turned, 30, is_osc != 0 ? 655 : 575, 0xC7CDE1u);
    int layer = (int)prng_range(rng, 8u);
    int lx = 33 + layer * 1062 / 7;
    fb_put(turned, lx + 20, 412, 0xFFFFFFu);
    fb_put(turned, lx + 130, 412, 0xFFFFFFu);

    fb_fill_rect(turned, 0, WAVE_MPC_Y, WAVE_MPC_W, WAVE_MPC_H, 0x222222u);
    int x0 = (int)prng_range(rng, 400u);
    int x1 = x0 + 200 + (int)prng_range(rng, 600u);
    if (x1 > WAVE_MPC_W) { x1 = WAVE_MPC_W; }
    fb_fill_rect(turned, x0, WAVE_SAMPLE_Y, x1 - x0, WAVE_SAMPLE_H, 0x36B2FFu);
    for (int i = 0; i < 12; ++i) {
        int rx = (int)prng_range(rng, WAVE_MPC_W);
        int ry = WAVE_MPC_Y + (int)prng_range(rng, WAVE_MPC_H);
        fb_fill_rect(turned, rx, ry, 4, 40, 0xFFFFFFu);
    }
}

static void run_wave_suite(uint64_t seed)
{
    prng_t rng;
    prng_init(&rng, seed ^ 0x22222222ULL);
    pbt_ctx_t ctx = { "wave", seed, 0u, 0 };

    for (int turned = 0; turned <= 1; ++turned) {
        ctx.turned = turned;
        struct picture pic = { g_fb, turned, 0UL };
        for (int p = 0; p < EXTREME_PAT_COUNT; ++p) {
            ctx.case_index++;
            fb_fill_extreme(p, turned, &rng);
            check_wave_on_picture(&pic, &ctx);
        }
        for (int c = 0; c < MPC_COLOR_COUNT; ++c) {
            ctx.case_index++;
            fb_fill_solid(MPC_UI_COLORS[c]);
            check_wave_on_picture(&pic, &ctx);
        }
        for (int i = 0; i < WAVE_FUZZ_CASES; ++i) {
            ctx.case_index++;
            if ((i & 1) == 0) {
                fb_synth_wave(turned, &rng);
            } else {
                fb_mutate_random(turned, &rng, MUTATE_BLOCKS);
            }
            check_wave_on_picture(&pic, &ctx);
        }
    }
}

static void check_scale_window(const struct window *w, const pbt_ctx_t *ctx)
{
    char root[3] = { '\0', '\0', '\0' };
    const char *name = scale_read(w, root);
    PBT_CHECK(root[2] == '\0', ctx);
    if (name != NULL) {
        PBT_CHECK(name[0] != '\0', ctx);
        PBT_CHECK(strlen(name) < 64u, ctx);
        PBT_CHECK(root[0] >= 'A' && root[0] <= 'G', ctx);
        PBT_CHECK(root[1] == '\0' || root[1] == '#' || root[1] == 'b', ctx);
    }
}

static void synth_scale_major(struct window *w, char sign)
{
    static const uint32_t c_rows[26] = {
        0x0u, 0x0u, 0x1FF80u, 0x1FFC0u, 0x183E0u, 0xE0u, 0x70u, 0x70u,
        0x30u, 0x30u, 0x30u, 0x30u, 0x30u, 0x30u, 0x30u, 0x30u,
        0x30u, 0x70u, 0x70u, 0x60u, 0x1E0u, 0x1FFC0u, 0x1FF80u, 0x0u, 0x0u, 0x0u
    };
    static const char major_cols[] =
        "AAAAAVVDGGGGGFDFGHHHHEVVVAAABJKHGGGGGHPNCECDXWTAAAFLNGEEEEEGINJAAAAPPCCDDCC";

    memset(w->copy, 0, sizeof w->copy);
    for (int y = 0; y < 26; ++y) {
        for (int x = 0; x < 20; ++x) {
            if (((c_rows[y] >> x) & 1u) != 0u) {
                w->copy[361 + y][63 + x] = 0xFFFFFFu;
            }
        }
    }
    if (sign == 'b' || sign == '#') {
        int stem = sign == 'b' ? 18 : 6;
        for (int y = 0; y < stem; ++y) {
            w->copy[361 + y][90] = 0xFFFFFFu;
        }
    }
    for (size_t x = 0; major_cols[x] != '\0'; ++x) {
        int count = major_cols[x] - 'A';
        for (int y = 0; y < count; ++y) {
            w->copy[350 + y][179 + (int)x] = 0xFFFFFFu;
        }
    }
}

static void run_scale_suite(uint64_t seed)
{
    prng_t rng;
    prng_init(&rng, seed ^ 0x33333333ULL);
    pbt_ctx_t ctx = { "scale", seed, 0u, 0 };

    memset(&g_win, 0, sizeof g_win);
    static const char signs[3] = { '\0', '#', 'b' };
    for (int s = 0; s < 3; ++s) {
        ctx.case_index++;
        synth_scale_major(&g_win, signs[s]);
        char root[3] = { '\0', '\0', '\0' };
        const char *name = scale_read(&g_win, root);
        PBT_CHECK(name != NULL && strcmp(name, "Major") == 0, &ctx);
        PBT_CHECK(root[0] == 'C' && root[1] == signs[s] && root[2] == '\0', &ctx);
    }
    for (int p = 0; p < EXTREME_PAT_COUNT; ++p) {
        ctx.case_index++;
        fb_fill_extreme(p, 0, &rng);
        memcpy(g_win.copy, g_fb, sizeof g_win.copy);
        check_scale_window(&g_win, &ctx);
    }
    for (int c = 0; c < MPC_COLOR_COUNT; ++c) {
        ctx.case_index++;
        for (int y = 345; y < 405; ++y) {
            for (int x = 55; x < 385; ++x) {
                g_win.copy[y][x] = MPC_UI_COLORS[c];
            }
        }
        check_scale_window(&g_win, &ctx);
    }
    for (int i = 0; i < SCALE_FUZZ_CASES; ++i) {
        ctx.case_index++;
        for (int y = 350; y < 396; ++y) {
            for (int x = 63; x < 376; ++x) {
                g_win.copy[y][x] = (prng_next_u32(&rng) & 3u) == 0u
                    ? 0xFFFFFFu : prng_next_u32(&rng);
            }
        }
        check_scale_window(&g_win, &ctx);
    }
}

static void fb_synth_window(int turned, prng_t *rng, int mode)
{
    fb_fill_solid(0x171717u);
    if (mode == 0) {
        int left = 120 + (int)prng_range(rng, 220u);
        int right = FB_W - left;
        int top = 120 + (int)prng_range(rng, 120u);
        int bottom = 580 + (int)prng_range(rng, 120u);
        fb_fill_rect(turned, left, top, right - left + 1, 1, 0x6A6A6Cu);
        fb_fill_rect(turned, left, bottom, right - left + 1, 1, 0x6A6A6Cu);
        fb_fill_rect(turned, left, top, 1, bottom - top + 1, 0x6A6A6Cu);
        fb_fill_rect(turned, right, top, 1, bottom - top + 1, 0x6A6A6Cu);
        fb_fill_rect(turned, left + 1, top + 1, right - left - 1, 70, 0x171717u);
        fb_fill_rect(turned, left + 1, top + 72, right - left - 1,
                     bottom - top - 72, 0x242428u);
        fb_fill_rect(turned, left + 40, top + 120, 120, 40, 0xD31145u);
    } else if (mode == 1) {
        fb_fill_rect(turned, 0, 0, FB_W, 109, 0x2F2F34u);
        fb_fill_rect(turned, 0, 110, FB_W, 628, 0x222222u);
        fb_fill_rect(turned, 100, 200, 140, 60, 0xE81F40u);
    } else {
        fb_fill_rect(turned, 0, 0, 640, 109, 0x2F2F34u);
        fb_fill_rect(turned, 0, 110, 640, 628, 0x171717u);
        fb_fill_rect(turned, 20, 180, 300, 44, 0xD31145u);
    }
    fb_mutate_random(turned, rng, 6);
}

static void check_window_cycle(struct picture *p, const pbt_ctx_t *ctx)
{
    int status = window_look(p, &g_win);
    PBT_CHECK(status >= WINDOW_NONE && status <= WINDOW_TORN, ctx);
    PBT_CHECK(g_win.new_from >= 0 && g_win.new_to <= SCREEN_H, ctx);

    int drawn = window_draw(&g_win);
    PBT_CHECK(drawn == 0 || drawn == 1, ctx);
    if (drawn != 0) {
        PBT_CHECK(g_win.new_from >= 0, ctx);
        PBT_CHECK(g_win.new_to <= SCREEN_H, ctx);
        PBT_CHECK(g_win.new_from <= g_win.new_to, ctx);
    }

    int tabs = window_tabs(&g_win);
    PBT_CHECK(tabs >= 0 && tabs <= 31, ctx);

    int over = window_over(&g_win);
    PBT_CHECK(
        over == PAGE_ITSELF || over == PAGE_LIST ||
        over == PAGE_LETTERS || over == PAGE_RECORDS,
        ctx);

    window_taken(&g_win);
    PBT_CHECK(g_win.new_from == COPY_ROWS && g_win.new_to == 0, ctx);
}

static void run_window_suite(uint64_t seed)
{
    prng_t rng;
    prng_init(&rng, seed ^ 0x44444444ULL);
    pbt_ctx_t ctx = { "window", seed, 0u, 0 };

    for (int turned = 0; turned <= 1; ++turned) {
        ctx.turned = turned;
        struct picture pic = { g_fb, turned, 0UL };
        for (int p = 0; p < EXTREME_PAT_COUNT; ++p) {
            ctx.case_index++;
            memset(&g_win, 0, sizeof g_win);
            g_win.pointer[0] = -1;
            window_forget(&g_win);
            fb_fill_extreme(p, turned, &rng);
            check_window_cycle(&pic, &ctx);
        }
        for (int i = 0; i < WINDOW_FUZZ_CASES; ++i) {
            ctx.case_index++;
            memset(&g_win, 0, sizeof g_win);
            g_win.plugin = (i % 4) == 1 ? 1 : 0;
            g_win.page = (i % 4) == 2 ? (1 + (i % 5)) : 0;
            g_win.turning = (i % 3) == 0 ? 1 : 0;
            g_win.pointer[0] = (i & 1) != 0 ? (int)prng_range(&rng, FB_W) : -1;
            g_win.pointer[1] = (int)prng_range(&rng, FB_H);
            window_forget(&g_win);
            fb_synth_window(turned, &rng, i % 3);
            check_window_cycle(&pic, &ctx);
            fb_mutate_random(turned, &rng, 4);
            check_window_cycle(&pic, &ctx);
        }
    }
}

static void fb_synth_sequences(int turned, prng_t *rng, int mode)
{
    fb_fill_solid(0x171717u);
    if (mode == 0) {
        fb_put(turned, 20, 20, 0x2F2F34u);
        fb_put(turned, 1200, 20, 0x2F2F34u);
        fb_put(turned, 100, 250, 0xC7CDE1u);
        fb_put(turned, 400, 250, 0xC7CDE1u);
        fb_put(turned, 400, 740, 0x2F2F34u);
        fb_put(turned, 20, 430, 0x171717u);
        return;
    }
    fb_fill_rect(turned, 10, 120, 412, 48, 0x242428u);
    static const int row_y[SEQUENCE_ROWS] = {
        195, 264, 333, 402, 471, 541, 610, 679
    };
    int marked = (int)prng_range(rng, SEQUENCE_ROWS);
    for (int i = 0; i < SEQUENCE_ROWS; ++i) {
        uint32_t bg = i == marked ? 0xC7CDE1u : 0x1E1D1Eu;
        fb_fill_rect(turned, 10, row_y[i], 410, 40, bg);
    }
    if (mode == 1) {
        fb_fill_rect(turned, 272, 140, 20, 12, 0xFFFFFFu);
    } else {
        fb_fill_rect(turned, 314, 140, 20, 12, 0xFFFFFFu);
    }
    fb_mutate_random(turned, rng, 8);
}

static void check_sequences_step(struct picture *p, const pbt_ctx_t *ctx)
{
    int shown = sequences_shown(p);
    PBT_CHECK(shown >= SEQ_NOTHING && shown <= SEQ_MAIN_WIDE, ctx);

    int flags = sequences_look(p, &g_seq_view);
    PBT_CHECK((flags & ~(SEQ_CHANGED | SEQ_AGAIN | SEQ_NAMES)) == 0, ctx);
    PBT_CHECK(g_seq_view.screen >= SEQ_NOTHING && g_seq_view.screen <= SEQ_MAIN_WIDE, ctx);
    PBT_CHECK(g_seq_view.current >= 0 && g_seq_view.current <= SEQUENCES, ctx);
    PBT_CHECK(g_seq_view.end >= 0, ctx);
    PBT_CHECK(g_seq_view.song >= 0, ctx);

    int drained = 0;
    for (;;) {
        int which = sequences_name(&g_name_pic);
        if (which == -1) {
            break;
        }
        PBT_CHECK(which >= 0 && which < NAMES, ctx);
        PBT_CHECK(g_name_pic.w >= 0 && g_name_pic.w <= NAME_W, ctx);
        ++drained;
        PBT_CHECK(drained <= NAMES, ctx);
    }
}

static void run_sequences_suite(uint64_t seed)
{
    prng_t rng;
    prng_init(&rng, seed ^ 0x55555555ULL);
    pbt_ctx_t ctx = { "sequences", seed, 0u, 0 };

    for (int turned = 0; turned <= 1; ++turned) {
        ctx.turned = turned;
        struct picture pic = { g_fb, turned, 0UL };
        for (int p = 0; p < EXTREME_PAT_COUNT; ++p) {
            ctx.case_index++;
            sequences_forget();
            memset(&g_seq_view, 0, sizeof g_seq_view);
            fb_fill_extreme(p, turned, &rng);
            check_sequences_step(&pic, &ctx);
            check_sequences_step(&pic, &ctx);
        }
        for (int c = 0; c < MPC_COLOR_COUNT; ++c) {
            ctx.case_index++;
            sequences_forget();
            memset(&g_seq_view, 0, sizeof g_seq_view);
            fb_fill_solid(MPC_UI_COLORS[c]);
            check_sequences_step(&pic, &ctx);
        }
        for (int i = 0; i < SEQ_FUZZ_CASES; ++i) {
            ctx.case_index++;
            if ((i % 4) == 0) {
                sequences_forget();
                memset(&g_seq_view, 0, sizeof g_seq_view);
            }
            fb_synth_sequences(turned, &rng, i % 3);
            check_sequences_step(&pic, &ctx);
            check_sequences_step(&pic, &ctx);
        }
    }
    sequences_forget();
}

int main(int argc, char **argv)
{
    uint64_t seed = parse_seed_arg(argc, argv);
    s61_assert(seed != 0u);

    clock_t start_ticks = clock();

    run_meters_suite(seed);
    run_wave_suite(seed);
    run_scale_suite(seed);
    run_window_suite(seed);
    run_sequences_suite(seed);

    double elapsed_sec = (double)(clock() - start_ticks) / (double)CLOCKS_PER_SEC;
    (void)printf(
        "OK   fb_parsers_pbt passed (seed=0x%" PRIx64 ", %.3fs)\n",
        seed,
        elapsed_sec);
    return 0;
}
