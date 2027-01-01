// Strict C11 TigerStyle property-based and determinism test suite for screens.c.
// Verifies all 27 page types on S61 and S49, isolated screens_state_t instances,
// adversarial/fuzzed slot inputs under ASan+UBSan, and byte-for-byte determinism.

#include "s61_assert.h"
#include "screens.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char *const ALL_PAGES[] = {
    "qlinks",    "track",   "mixer",     "clips",  "steps",     "popup",   "idle",
    "setup",     "legend",  "effects",   "fxlist", "plugins",   "keygroups", "kits",
    "types",     "remove",  "tracks",    "settings", "plugin",  "arrange", "tools",
    "letters",   "sound",   "sequences", "song",   "matrix",    "notes",
};

#define PAGE_COUNT (sizeof(ALL_PAGES) / sizeof(ALL_PAGES[0]))

static const char *const MODELS[] = {"S61", "S49"};
#define MODEL_COUNT (sizeof(MODELS) / sizeof(MODELS[0]))

// Static buffers (zero heap allocation, zero stack overflow risk under ASan).
static screens_state_t g_state_a;
static screens_state_t g_state_b;
static screens_state_t g_state_ref;
static uint16_t g_pic_a[SCREEN_H][CANVAS_W];
static uint16_t g_pic_b[SCREEN_H][CANVAS_W];
static uint16_t g_pic_ref[SCREEN_H][CANVAS_W];
static uint32_t g_window_buf[SCREEN_H][CANVAS_W];
static unsigned char g_encode_buf[DISPLAY_MESSAGE_MAX];

static uint64_t rng_next(uint64_t *seed) {
    s61_assert(seed != NULL);
    uint64_t x = *seed;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *seed = x;
    return x * 2685821657736338717ULL;
}

static uint32_t rng_range(uint64_t *seed, uint32_t bound) {
    s61_assert(bound > 0);
    return (uint32_t)(rng_next(seed) % bound);
}

static int set_str(screens_state_t *state, unsigned slot, const char *text) {
    s61_assert(state != NULL);
    s61_assert(text != NULL);
    return screens_state_set(state, slot, text, (unsigned)strlen(text));
}

static void fill_wave(struct wave *w, int kind_seed) {
    s61_assert(w != NULL);
    for (int i = 0; i < WAVE_COLUMNS; i++) {
        w->up[i] = (short)((i * 7 + kind_seed * 13) % 1001);
        w->down[i] = (short)((i * 11 + kind_seed * 17) % 1001);
    }
    w->start = 24;
    w->end = WAVE_COLUMNS - 24;
    w->loop = 128;
    w->head = 200;
}

static void fill_name_picture(struct name_picture *np, int width_px, unsigned char fill_val) {
    s61_assert(np != NULL);
    s61_assert(width_px >= 0);
    s61_assert(width_px <= NAME_W);
    memset(np, 0, sizeof *np);
    np->w = width_px;
    for (int y = 0; y < NAME_H; y++) {
        for (int x = 0; x < NAME_W / 2; x++) {
            np->ink[y][x] = fill_val;
        }
    }
}

static void fill_window_pattern(uint32_t color_base) {
    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < CANVAS_W; x++) {
            g_window_buf[y][x] = (color_base + (uint32_t)(y * 3 + x)) & 0x00FFFFFFu;
        }
    }
}

static void populate_baseline_slots(screens_state_t *state, const char *page) {
    s61_assert(state != NULL);
    s61_assert(page != NULL);
    set_str(state, S_PAGE, page);
    set_str(state, S_NUMBER, "01");
    set_str(state, S_NAME, "Lead Synth");
    set_str(state, S_COLOR, "33aaff");
    set_str(state, S_TYPE, "Plugin");
    set_str(state, S_PRESET, "Init Pad");
    set_str(state, S_POSITION, "004 2 240");
    set_str(state, S_PLAYING, "1");
    set_str(state, S_TEMPO, "124.50");
    set_str(state, S_DIVISION, "1/16");
    set_str(state, S_SWING, "52%");
    set_str(state, S_PROGRESS, "450");
    set_str(state, S_LOOP, "1");
    set_str(state, S_KNOB_PAGE, "1");
    set_str(state, S_STATUS, "r-w-cMAIN");
    set_str(state, S_ENCODER, "1");
    set_str(state, S_TOUCH, "1");
    set_str(state, S_TITLE, "1|AMP|FILTER|PITCH");
    set_str(state, S_POPUP, "A01  Kick");
    set_str(state, S_HINT, "LFO 1");
    set_str(state, S_HINT + 1, "12------1");
    set_str(state, S_STRIP, "1|TRACK|EFFECTS");
    set_str(state, S_VERSION, "1.0.0");
}

static void populate_track_and_knob_slots(screens_state_t *state) {
    s61_assert(state != NULL);
    for (unsigned i = 0; i < 8; i++) {
        char buf[32];
        snprintf(buf, sizeof buf, "Trk %u", i + 1);
        set_str(state, S_TRACK_NAME + i, buf);
        set_str(state, S_TRACK_COLOR + i, (i % 2 == 0) ? "d31145" : "00aaff");
        set_str(state, S_TRACK_FLAGS + i, (i == 0) ? "ca" : "m");
        set_str(state, S_TRACK_LEVEL + i, "720");
        set_str(state, S_TRACK_VOLUME + i, "-3.2 dB");
        set_str(state, S_TRACK_PAN + i, "12");
        snprintf(buf, sizeof buf, "Knob %u", i + 1);
        set_str(state, S_KNOB_NAME + i, buf);
        set_str(state, S_KNOB_VALUE + i, "64%");
        set_str(state, S_KNOB_BAR + i, (i % 2 == 0) ? "640" : "b500");
        set_str(state, S_OTHER_NAME + i, "Alt");
        set_str(state, S_OTHER_VALUE + i, "50%");
        set_str(state, S_BUTTON + i, "BTN");
        set_str(state, S_MONITOR + i, "AUTO");
        set_str(state, S_LEVEL + i, "48 42");
        set_str(state, S_SONG_SOURCE + i, "a");
        set_str(state, S_SONG_PARTS + i, "ffff00ff00ff00ff00ff00ff00ff00ff00ff00ff");
        snprintf(buf, sizeof buf, "%u ucp 4 120", i + 1);
        set_str(state, S_SEQ_CARD + i, buf);
        snprintf(buf, sizeof buf, "%u u", i + 9);
        set_str(state, S_SEQ_OTHER + i, buf);
    }
    set_str(state, S_FOCUS, "2");
    set_str(state, S_OUT_LEVEL, "60 58");
}

static void populate_page_specific_slots(screens_state_t *state, const char *page) {
    s61_assert(state != NULL);
    s61_assert(page != NULL);
    if (strcmp(page, "clips") == 0) {
        set_str(state, S_CLIP, "p00ff00Intro");
        set_str(state, S_CLIP + 1, "Rff0000Verse");
        set_str(state, S_ROW, "0");
    } else if (strcmp(page, "steps") == 0) {
        set_str(state, S_STEP, "100");
        set_str(state, S_STEP + 4, "80");
        set_str(state, S_STEP_NOW, "4");
        set_str(state, S_STEP_PAGE, "1");
    } else if (strcmp(page, "popup") == 0 || strcmp(page, "plugin") == 0) {
        set_str(state, S_WINDOW, "1");
        set_str(state, S_COPY, "1");
        set_str(state, S_CORRECT, "1");
        fill_window_pattern(0x203040u);
        screens_state_window(state, 0, SCREEN_H, g_window_buf);
    } else if (strcmp(page, "sound") == 0) {
        struct wave w;
        fill_wave(&w, 1);
        set_str(state, S_SHAPE, "wave");
        set_str(state, S_WINDOW, "mono 5 1 250");
        screens_state_wave(state, &w);
    } else if (strcmp(page, "notes") == 0) {
        set_str(state, S_ROLL_VIEW, "60 13 4 2 1 448 0");
        set_str(state, S_ROLL_HEAD, "120");
        set_str(state, S_ROLL_ITEM, "000<0Z");
    } else if (strcmp(page, "arrange") == 0) {
        set_str(state, S_SONG_VIEW, "1 8 16");
        set_str(state, S_SONG_HEAD, "240");
        set_str(state, S_SONG_LOOP, "100 500");
    } else if (strcmp(page, "sequences") == 0 || strcmp(page, "song") == 0) {
        struct name_picture np;
        fill_name_picture(&np, 64, 0x88);
        screens_state_name(state, 0, &np);
        set_str(state, S_SEQ_STEP, "1 1 2 p 1");
        set_str(state, S_SEQ_PROGRESS, "500");
    }
}

static void verify_encode_valid(uint16_t pic[SCREEN_H][CANVAS_W]) {
    for (int screen = 0; screen < 2; screen++) {
        int len = screens_encode(g_encode_buf, screen, pic, NULL);
        s61_assert(len > 0);
        s61_assert(len <= DISPLAY_MESSAGE_MAX);
        int same = screens_encode(g_encode_buf, screen, pic, pic);
        s61_assert(same == 0);
    }
}

static void test_all_pages_and_models(void) {
    for (size_t m = 0; m < MODEL_COUNT; m++) {
        for (size_t p = 0; p < PAGE_COUNT; p++) {
            screens_state_init(&g_state_a);
            screens_state_model(&g_state_a, MODELS[m]);
            populate_baseline_slots(&g_state_a, ALL_PAGES[p]);
            populate_track_and_knob_slots(&g_state_a);
            populate_page_specific_slots(&g_state_a, ALL_PAGES[p]);

            memset(g_pic_a, 0xA5, sizeof g_pic_a);
            memset(g_pic_b, 0x5A, sizeof g_pic_b);
            s61_assert(screens_state_draw(&g_state_a, g_pic_a) == 1);
            s61_assert(screens_state_draw(&g_state_a, g_pic_a) == 0);

            screens_state_redraw_all(&g_state_a);
            s61_assert(screens_state_draw(&g_state_a, g_pic_b) == 1);
            s61_assert(memcmp(g_pic_a, g_pic_b, sizeof g_pic_a) == 0);
            verify_encode_valid(g_pic_a);
        }
    }

    // Confirm S61 vs S49 model badge differs visibly when encoder overlay is shown.
    screens_state_init(&g_state_a);
    screens_state_init(&g_state_b);
    screens_state_model(&g_state_a, "S61");
    screens_state_model(&g_state_b, "S49");
    populate_baseline_slots(&g_state_a, "qlinks");
    populate_baseline_slots(&g_state_b, "qlinks");
    s61_assert(screens_state_draw(&g_state_a, g_pic_a) == 1);
    s61_assert(screens_state_draw(&g_state_b, g_pic_b) == 1);
    s61_assert(memcmp(g_pic_a, g_pic_b, sizeof g_pic_a) != 0);
}

static void setup_isolation_case_a(screens_state_t *state) {
    screens_state_init(state);
    screens_state_model(state, "S61");
    populate_baseline_slots(state, "mixer");
    populate_track_and_knob_slots(state);
    set_str(state, S_KNOB_ROW, "0");
}

static void setup_isolation_case_b(screens_state_t *state) {
    struct wave w;
    struct name_picture np;
    fill_wave(&w, 3);
    fill_name_picture(&np, 80, 0xCC);
    screens_state_init(state);
    screens_state_model(state, "S49");
    populate_baseline_slots(state, "sound");
    populate_track_and_knob_slots(state);
    set_str(state, S_SHAPE, "wave");
    set_str(state, S_WINDOW, "mono 5 1 400");
    screens_state_wave(state, &w);
    screens_state_name(state, 0, &np);
}

static void test_isolated_instances(void) {
    // Render reference for A alone.
    setup_isolation_case_a(&g_state_ref);
    memset(g_pic_ref, 0, sizeof g_pic_ref);
    s61_assert(screens_state_draw(&g_state_ref, g_pic_ref) == 1);

    // Interleave setup and mutation of A, B, and legacy global state.
    setup_isolation_case_a(&g_state_a);
    setup_isolation_case_b(&g_state_b);
    screens_model("S49");
    screens_set(S_PAGE, "idle", 4);
    screens_set(S_NAME, "Global Interference", 19);

    memset(g_pic_a, 0, sizeof g_pic_a);
    memset(g_pic_b, 0, sizeof g_pic_b);
    s61_assert(screens_state_draw(&g_state_b, g_pic_b) == 1);
    s61_assert(screens_state_draw(&g_state_a, g_pic_a) == 1);
    s61_assert(memcmp(g_pic_a, g_pic_ref, sizeof g_pic_a) == 0);
    s61_assert(memcmp(g_pic_a, g_pic_b, sizeof g_pic_a) != 0);

    // Render reference for B alone and confirm exact match.
    setup_isolation_case_b(&g_state_ref);
    memset(g_pic_ref, 0, sizeof g_pic_ref);
    s61_assert(screens_state_draw(&g_state_ref, g_pic_ref) == 1);
    s61_assert(memcmp(g_pic_b, g_pic_ref, sizeof g_pic_b) == 0);
}

static void generate_adversarial_string(uint64_t *seed, char *out, size_t cap, unsigned *out_len) {
    static const char *const CORPUS[] = {
        "",
        " ",
        "zzzzzz",
        "#12345",
        "GGGGGG",
        "-2147483648",
        "2147483647",
        "999999999999999999999",
        "-999999999999999999999",
        "|||||||||||||",
        "\x01" "00" " \x01" "zz",
        "Umlaut \xC3\x9C\xC3\xA4\xC3\xB6 \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E \xF0\x9F\x8E\xB9",
        "s 999 -5 100 100 1000 100 0 100 999 9",
        "wave",
        "list",
        "drive",
        "slots",
        "inserts",
        "points -5 9999",
        "choose 99999 2",
        "999999 ucfprn -99 -99",
        "0 999 0 fp -5",
        "-100 -100 -100 -100 -100 -100 -100",
        "////////////////////////////////////////////////",
    };
    s61_assert(cap >= SLOT_SIZE + 16);
    uint32_t mode = rng_range(seed, 4);
    if (mode < 2) {
        const char *s = CORPUS[rng_range(seed, (uint32_t)(sizeof(CORPUS) / sizeof(CORPUS[0])))];
        size_t len = strlen(s);
        if (len >= cap) len = cap - 1;
        memcpy(out, s, len);
        out[len] = '\0';
        *out_len = (unsigned)len;
        return;
    }
    unsigned len = (mode == 2) ? (unsigned)(SLOT_SIZE + rng_range(seed, 12))
                               : (unsigned)rng_range(seed, SLOT_SIZE);
    for (unsigned i = 0; i < len; i++) {
        uint32_t b = rng_range(seed, 255) + 1;
        out[i] = (char)b;
    }
    out[len] = '\0';
    *out_len = len;
}

static void fuzz_one_page(uint64_t *seed, const char *page, const char *model) {
    char buf[SLOT_SIZE + 24];
    screens_state_init(&g_state_a);
    screens_state_model(&g_state_a, model);
    set_str(&g_state_a, S_PAGE, page);

    // Invalid slot bounds and empty/NULL edge cases must be safely ignored.
    s61_assert(screens_state_set(&g_state_a, SLOT_COUNT, "oob", 3) == 0);
    s61_assert(screens_state_set(&g_state_a, SLOT_COUNT + 99, "oob", 3) == 0);
    s61_assert(screens_state_set(&g_state_a, UINT_MAX, "oob", 3) == 0);
    (void)screens_state_set(&g_state_a, S_NAME, NULL, 0);

    for (int step = 0; step < 96; step++) {
        unsigned slot = 1 + rng_range(seed, SLOT_COUNT - 1);
        unsigned len = 0;
        generate_adversarial_string(seed, buf, sizeof buf, &len);
        (void)screens_state_set(&g_state_a, slot, buf, len);
    }

    struct wave w;
    fill_wave(&w, (int)rng_range(seed, 100));
    screens_state_wave(&g_state_a, rng_range(seed, 2) ? &w : NULL);
    struct name_picture np;
    fill_name_picture(&np, (int)rng_range(seed, NAME_W + 1), (unsigned char)rng_range(seed, 256));
    (void)screens_state_name(&g_state_a, (int)rng_range(seed, NAMES), &np);
    fill_window_pattern((uint32_t)rng_next(seed));
    screens_state_window(&g_state_a, -4, SCREEN_H + 4, g_window_buf);

    memset(g_pic_a, 0, sizeof g_pic_a);
    memset(g_pic_b, 0, sizeof g_pic_b);
    screens_state_redraw_all(&g_state_a);
    s61_assert(screens_state_draw(&g_state_a, g_pic_a) == 1);
    screens_state_redraw_all(&g_state_a);
    s61_assert(screens_state_draw(&g_state_a, g_pic_b) == 1);
    s61_assert(memcmp(g_pic_a, g_pic_b, sizeof g_pic_a) == 0);
}

static void test_adversarial_fuzzing(void) {
    uint64_t seed = 0x5610C0DECAFEBABEULL;
    for (int round = 0; round < 8; round++) {
        for (size_t m = 0; m < MODEL_COUNT; m++) {
            for (size_t p = 0; p < PAGE_COUNT; p++) {
                fuzz_one_page(&seed, ALL_PAGES[p], MODELS[m]);
            }
        }
    }
}

int main(void) {
    test_all_pages_and_models();
    test_isolated_instances();
    test_adversarial_fuzzing();
    printf("PASS test_screens_pbt: %zu pages x %zu models, isolation, and fuzz determinism OK\n",
           PAGE_COUNT, MODEL_COUNT);
    return 0;
}
