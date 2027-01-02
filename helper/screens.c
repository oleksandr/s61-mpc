// Draws the pages of the S61's two screens. See screens.h.
//
// The look follows the MPC's own screens at three quarters of their size. Text is placed by its
// baseline. Each change marks a rectangle, and a page is drawn again only inside it.

#include "screens.h"
#include "s61_assert.h"
#include "wave.h"
#include "version.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t character;
    uint32_t mask;
    uint8_t w, h;
    int8_t left, top;
    uint8_t advance;
} Glyph;
typedef struct { uint16_t first, count; } Font;
typedef struct { uint32_t mask; uint8_t w, h; } Icon;
#include "font_data.h"

// ---------------------------------------------------------------- colors
#define BLACK 0x000000
#define WHITE 0xFFFFFF
#define NONE (-1)
enum {
    HEADER = 0x101010,       /* header band, title bar, list and graph background */
    KEY = 0x101010,          /* button caption face */
    KEY_EDGE = 0x212021,
    PAGE = 0x181818,         /* page and mixer strip background */
    PANEL = 0x242428,        /* panel, popup body, track tile */
    FIELD = 0x292829,        /* track field in the header */
    FOCUS = 0x38383C,        /* the control being moved, thin lines */
    CELL_OFF = 0x2F2F34,     /* step off, bar track */
    OUTLINE = 0x68686C,
    DISABLED = 0x6A6A6C,
    LABEL = 0x909094,
    MID = 0xC8C8C9,
    SELECT = 0xC4CCE0,       /* pale blue-gray: selected */
    ON_SELECT = 0x141414,
    ACCENT = 0xD31145,       /* crimson: value bars, focus outline */
    STEP_ON = 0x36B2FF,
    PLAYHEAD = 0x2DD06C,
    PLAY = 0x00FF00,
    MUTE = 0xFF7F00,
    SOLO = 0x00D9FF,
    QUEUE = 0xFFD836,
    VELOCITY_MID = 0xE2573F,
    VELOCITY_LOW = 0xE76F3D,
};

// ---------------------------------------------------------------- metrics
#define COLUMNS 8
#define COLUMN 120           /* one button or knob */
#define KEY_H 34             /* button captions: y 0-33 */
#define BODY_Y 36
#define KNOB_Y 206           /* knob zone: y 206-271 */
#define BAR_W 92
#define BAR_Y 228
#define BAR_H 11
#define MONITOR_Y 219        /* the Monitor state under a fader */
#define MONITOR_H 17
#define FADER_BOTTOM 206
#define TRACK_Y 105          /* Track page columns, up to the cap of a fader at +6 dB */
#define OUT_X 951            /* the main output's meter, at the right edge */
#define CLIP_ROWS 6
#define CLIP_H 24
#define FLAT_METER_Y 30      /* on the clip page, at the lower edge of the track buttons */
#define BAND_H 16            /* the status line above the mixer strips */
#define STRIP_Y (BODY_Y + BAND_H)
#define LEGEND_ROWS 9
#define LEGEND_COLUMNS 4
#define LEGEND_Y 42
#define LEGEND_H 25

// Compile-time layout invariants for the dual-screen canvas and slot table.
S61_STATIC_ASSERT(SCREEN_W == 480, "SCREEN_W must be 480 pixels");
S61_STATIC_ASSERT(SCREEN_H == 272, "SCREEN_H must be 272 pixels");
S61_STATIC_ASSERT(CANVAS_W == 2 * SCREEN_W, "CANVAS_W must span both screens");
S61_STATIC_ASSERT((SCREEN_W % 2) == 0, "SCREEN_W must be even for pixel-pair encoding");
S61_STATIC_ASSERT(WINDOW_Y > 0, "WINDOW_Y must be positive");
S61_STATIC_ASSERT(WINDOW_Y < SCREEN_H, "WINDOW_Y must lie inside screen height");
S61_STATIC_ASSERT(COLUMNS * COLUMN == CANVAS_W, "Columns must tile CANVAS_W exactly");
S61_STATIC_ASSERT(SLOT_COUNT == 488, "SLOT_COUNT must match protocol slot table");
S61_STATIC_ASSERT(SLOT_SIZE >= 16, "SLOT_SIZE must hold formatted slot strings");
S61_STATIC_ASSERT((NAME_W % 2) == 0, "NAME_W must be even for nibble packing");
S61_STATIC_ASSERT(
    DISPLAY_MESSAGE_MAX >= 64 + SCREEN_W * SCREEN_H * 2,
    "DISPLAY_MESSAGE_MAX must hold an uncompressed screen");

// ---------------------------------------------------------------- state
typedef screens_rect_t Rect;
#define DIRTY_MAX SCREENS_DIRTY_MAX
S61_STATIC_ASSERT(DIRTY_MAX > 0, "DIRTY_MAX must allow at least one dirty rect");

static screens_state_t default_state;
static screens_state_t *active_state = &default_state;

static const char *active_model_name(void) {
    s61_assert(active_state != NULL);
    return active_state->model_name != NULL ? active_state->model_name : "S61";
}

#define dirty (active_state->dirty_rects)
#define dirty_count (active_state->dirty_rect_count)

void screens_state_init(screens_state_t *state) {
    s61_assert(state != NULL);
    memset(state, 0, sizeof *state);
    state->model_name = "S61";
}

void screens_state_model(screens_state_t *state, const char *name) {
    s61_assert(state != NULL);
    s61_assert(name != NULL);
    state->model_name = name;
}

void screens_model(const char *name) {
    screens_state_model(&default_state, name);
}

static const char *text_of(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    return active_state->slots[slot];
}
static int number_of(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    return atoi(active_state->slots[slot]);
}
static int is_set(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    return active_state->slots[slot][0] != 0;
}
static int flag(int track, char letter) {
    s61_assert(track >= 0);
    s61_assert(track < COLUMNS);
    s61_assert(letter != '\0');
    return strchr(active_state->slots[S_TRACK_FLAGS + track], letter) != NULL;
}
static int page_is(const char *name) {
    s61_assert(name != NULL);
    return strcmp(active_state->slots[S_PAGE], name) == 0;
}
static int is_list(void) {
    return page_is("fxlist") || page_is("plugins") || page_is("keygroups") || page_is("kits");
}
static int is_question(void) {
    return page_is("types") || page_is("remove") || page_is("tracks") ||
           page_is("tools") || page_is("letters");
}

static int within(int slot, int first, int count) { return slot >= first && slot < first + count; }
static int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static int color_from(const char *hex, int otherwise) {
    s61_assert(hex != NULL);
    int color = 0;
    for (int i = 0; i < 6; i++) {
        char c = hex[i];
        int digit = c >= '0' && c <= '9' ? c - '0'
                  : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) return otherwise;
        color = color << 4 | digit;
    }
    return color;
}
static int track_color(int track) {
    s61_assert(track >= 0);
    s61_assert(track < COLUMNS);
    return color_from(text_of(S_TRACK_COLOR + track), DISABLED);
}

// ---------------------------------------------------------------- color arithmetic
// k is 0-1000 of the way from a to b.
static int mix(int a, int b, int k) {
    s61_assert(k >= 0);
    s61_assert(k <= 1000);
    int out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        int p = a >> shift & 255, q = b >> shift & 255;
        out = out << 8 | ((p * (1000 - k) + q * k + 500) / 1000);
    }
    return out;
}
static int brightness(int c) {
    return (299 * (c >> 16) + 587 * (c >> 8 & 255) + 114 * (c & 255)) / 1000;
}
// A track color as text on a dark tile: dark colors are lifted so they can be read.
static int ink(int c) { return brightness(c) < 70 ? mix(c, WHITE, 380) : c; }
// Text on a tile filled with a color.
static int on(int c) { return brightness(c) > 60 ? BLACK : WHITE; }
static int velocity_color(int v) {
    if (v >= 84) return mix(VELOCITY_MID, ACCENT, (v - 84) * 1000 / 43);
    return mix(VELOCITY_LOW, VELOCITY_MID, clamp(v - 64, 0, 20) * 50);
}

// ---------------------------------------------------------------- drawing
static void fill(int x, int y, int w, int h, int color) {
    const Rect c = active_state->clip;
    s61_assert(c.x0 >= 0);
    s61_assert(c.x1 <= CANVAS_W);
    s61_assert(c.y0 >= 0);
    s61_assert(c.y1 <= SCREEN_H);
    int x1 = x + w < c.x1 ? x + w : c.x1;
    int y1 = y + h < c.y1 ? y + h : c.y1;
    if (x < c.x0) x = c.x0;
    if (y < c.y0) y = c.y0;
    for (; y < y1; y++)
        for (int i = x; i < x1; i++) active_state->canvas[y][i] = (uint32_t)color;
}
static void hline(int x, int y, int w, int color) { fill(x, y, w, 1, color); }
static void vline(int x, int y, int h, int color) { fill(x, y, 1, h, color); }

// How far a rounded corner of radius r pulls in row `row` of a box.
static int corner_inset(int r, int row) {
    int inset = 0;
    while (inset < r) {
        int dx = 2 * (r - inset) - 1, dy = 2 * (r - row) - 1;
        if (dx * dx + dy * dy <= 4 * r * r) break;
        inset++;
    }
    return inset;
}
static int box_inset(int r, int h, int row) {
    if (row >= h - r) row = h - 1 - row;
    return row < r ? corner_inset(r, row) : 0;
}

// A rounded box with a face, an edge of ew pixels, or both.
static void box(int x, int y, int w, int h, int face, int edge, int r, int ew) {
    for (int row = 0; row < h; row++) {
        int out = box_inset(r, h, row);
        if (edge == NONE) {
            fill(x + out, y + row, w - 2 * out, 1, face);
            continue;
        }
        int inner = row - ew;
        if (inner < 0 || inner >= h - 2 * ew) {
            fill(x + out, y + row, w - 2 * out, 1, edge);
            continue;
        }
        int in = ew + box_inset(r > ew ? r - ew : 0, h - 2 * ew, inner);
        fill(x + out, y + row, in - out, 1, edge);
        if (face != NONE) fill(x + in, y + row, w - 2 * in, 1, face);
        fill(x + w - in, y + row, in - out, 1, edge);
    }
}
static void tile(int x, int y, int w, int h, int face) { box(x, y, w, h, face, NONE, 3, 0); }
static void frame(int x, int y, int w, int h, int edge) { box(x, y, w, h, NONE, edge, 3, 1); }

static void blend(int x, int y, int color, int level) {
    const Rect c = active_state->clip;
    s61_assert(level >= 0);
    s61_assert(level <= 15);
    if (level == 0 || x < c.x0 || x >= c.x1 || y < c.y0 || y >= c.y1) return;
    uint32_t was = active_state->canvas[y][x], now = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        int p = (int)(was >> shift & 255), q = color >> shift & 255;
        now = now << 8 | (uint32_t)((p * (15 - level) + q * level + 7) / 15);
    }
    active_state->canvas[y][x] = now;
}
static void stamp(uint32_t mask, int w, int h, int x, int y, int color) {
    const Rect c = active_state->clip;
    s61_assert(w >= 0);
    s61_assert(h >= 0);
    if (x >= c.x1 || x + w <= c.x0 || y >= c.y1 || y + h <= c.y0) return;
    for (int i = 0; i < w * h; i++) {
        int pair = pixels[mask + (uint32_t)i / 2];
        blend(x + i % w, y + i / w, color, i % 2 ? pair & 15 : pair >> 4);
    }
}
static void icon(int which, int x, int y, int color) {
    s61_assert(which >= 0);
    s61_assert((size_t)which < sizeof icons / sizeof icons[0]);
    stamp(icons[which].mask, icons[which].w, icons[which].h, x, y, color);
}

// Characters are Latin-1: one byte each. A font without the character shows nothing.
static const Glyph *glyph_of(int font, unsigned char c) {
    s61_assert(font >= 0);
    s61_assert((size_t)font < sizeof fonts / sizeof fonts[0]);
    const Glyph *g = glyphs + fonts[font].first;
    int low = 0, high = fonts[font].count - 1;
    while (low <= high) {
        int middle = (low + high) / 2;
        if (g[middle].character == c) return g + middle;
        if (g[middle].character < c) low = middle + 1;
        else high = middle - 1;
    }
    return NULL;
}
// The name that stands at t for a sequence or the song, see screens.h, or NULL.
static const struct name_picture *name_at(const char *t) {
    s61_assert(t != NULL);
    int which = t[0] == 1 && t[1] && t[2] ? (t[1] - '0') * 64 + t[2] - '0' : -1;
    return which >= 0 && which < NAMES ? &active_state->names[which] : NULL;
}
static int width_n(int font, const char *t, int n) {
    s61_assert(t != NULL);
    s61_assert(n >= 0);
    int w = 0;
    for (int i = 0; i < n; i++) {
        const struct name_picture *name = name_at(t + i);
        if (name) {
            w += name->w + (t[i + 3] == ' ');       // the picture ends right where the ink does
            i += 2;
            continue;
        }
        const Glyph *g = glyph_of(font, (unsigned char)t[i]);
        if (g) w += g->advance;
    }
    return w;
}
static int width(int font, const char *t) {
    s61_assert(t != NULL);
    return width_n(font, t, (int)strlen(t));
}

// Text with its baseline at y, starting, centered or ending at x. If it is wider than max (0 = any
// width), it is cut and ends in three dots. Returns the width drawn.
enum { LEFT, CENTER, RIGHT };

// A name fades where the room ends.
static void draw_name(const struct name_picture *name, int x, int y, int color, int room) {
    s61_assert(name != NULL);
    s61_assert(name->w >= 0);
    s61_assert(name->w <= NAME_W);
    int w = name->w < room ? name->w : room;
    for (int row = 0; row < NAME_H; row++)
        for (int i = 0; i < w; i++) {
            int pair = name->ink[row][i / 2], level = i % 2 ? pair & 15 : pair >> 4;
            if (name->w > room && i > room - 12) level = level * (room - i) / 12;
            blend(x + i, y - NAME_BASE + row, color, level);
        }
}
static int text_with_names(int x, int y, const char *t, int font, int color, int align, int max) {
    s61_assert(t != NULL);
    int w = width(font, t), room;
    if (max > 0 && w > max) w = max;
    x -= align == CENTER ? w / 2 : align == RIGHT ? w : 0;
    room = w;
    for (; *t && room > 0; t++) {
        const struct name_picture *name = name_at(t);
        const Glyph *g = name ? NULL : glyph_of(font, (unsigned char)*t);
        int step = name ? name->w + (t[3] == ' ') : g ? g->advance : 0;
        if (name) {
            draw_name(name, x, y, color, room);
            t += 2;
        } else if (g) {
            if (step > room) break;
            stamp(g->mask, g->w, g->h, x + g->left, y + g->top, color);
        }
        x += step;
        room -= step;
    }
    return w;
}
static int text(int x, int y, const char *t, int font, int color, int align, int max) {
    s61_assert(t != NULL);
    if (strchr(t, 1)) return text_with_names(x, y, t, font, color, align, max);
    int n = (int)strlen(t), dots = 0, w = width_n(font, t, n);
    if (max > 0 && w > max) {
        int dots_w = width(font, "...");
        while (n > 0 && width_n(font, t, n) + dots_w > max) n--;
        while (n > 0 && t[n - 1] == ' ') n--;
        dots = 3;
        w = width_n(font, t, n) + dots_w;
    }
    x -= align == CENTER ? w / 2 : align == RIGHT ? w : 0;
    for (int i = 0; i < n + dots; i++) {
        const Glyph *g = glyph_of(font, i < n ? (unsigned char)t[i] : '.');
        if (!g) continue;
        stamp(g->mask, g->w, g->h, x + g->left, y + g->top, color);
        x += g->advance;
    }
    return w;
}

// ---------------------------------------------------------------- components
static void badge(int right, const char *letter, int color) {
    s61_assert(letter != NULL);
    tile(right - 16, 11, 16, 16, color);
    text(right - 8, 24, letter, F_BADGE, BLACK, CENTER, 0);
}

// Returns, outputs and submixes in place of tracks.
static int masters_shown(void) { return is_set(S_FIRST_TRACK) && number_of(S_FIRST_TRACK) == 0; }
static int is_main_output(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    return strncmp(active_state->slots[S_TRACK_FLAGS + i], "O1", 2) == 0;
}
static int has_effects(void) {
    return strcmp(text_of(S_TYPE), "MIDI") != 0 && strcmp(text_of(S_TYPE), "CV") != 0;
}

// A button that stands for a track.
static void track_tile(int i, int badges) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    int x = i * COLUMN + 1;
    if (x >= active_state->clip.x1 || x + 118 <= active_state->clip.x0) return;
    if (!is_set(S_TRACK_NAME + i)) {
        fill(x, 0, 118, KEY_H, HEADER);
        if (i > 0 && is_set(S_TRACK_NAME + i - 1) && !page_is("clips") && !masters_shown())
            text(x + 59, 22, "+ TRACK", F_KEY, LABEL, CENTER, 0);
        return;
    }
    int color = track_color(i), current = flag(i, 'c'), right = x + 112;
    fill(x, 0, 118, KEY_H, current ? color : PANEL);
    fill(x, 0, 118, 3, color);
    int letters = current ? on(color) : ink(color);
    if (badges && flag(i, 'a')) {
        tile(right - 16, 11, 16, 16, current ? BLACK : HEADER);
        icon(I_DOT, right - 13, 14, current ? color : ACCENT);
        right -= 19;
    }
    if (badges && flag(i, 'm')) { badge(right, "M", MUTE); right -= 19; }
    if (badges && flag(i, 's')) { badge(right, "S", SOLO); right -= 19; }
    int name = x + 7;
    if (!masters_shown()) {
        char number[12];
        snprintf(number, sizeof number, "%d", number_of(S_FIRST_TRACK) + i);
        name += text(name, 24, number, F_NAME, letters, LEFT, 0) + 6;
    }
    text(name, 24, text_of(S_TRACK_NAME + i), F_NAME, letters, LEFT, right - name - 2);
}
static void track_tiles(int badges) {
    for (int i = 0; i < COLUMNS; i++) track_tile(i, badges);
}

// A button that stands for a function, like the MPC's own keys under its screen.
static void key(int i, const char *caption) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    s61_assert(caption != NULL);
    if (!caption[0]) return;
    int x = i * COLUMN + 2;
    box(x, 2, 116, 30, KEY, KEY_EDGE, 3, 1);
    text(x + 58, 22, caption, F_KEY, WHITE, CENTER, 108);
}

// Where the encoder is, in white. While it works the MPC there is no frame.
static int framed(void) { return is_set(S_ENCODER) && text_of(S_ENCODER)[0] != 't'; }
static void encoder_frame(int x, int y, int w, int h) {
    if (framed()) box(x, y, w, h, NONE, WHITE, 4, 2);
}

// Which button leads on from this page: a small key with its name and what it does. Returns where
// the next one can be, or 0 if there was no room.
static int way(int x, int y, int end, const char *button, const char *what) {
    s61_assert(button != NULL);
    s61_assert(what != NULL);
    int w = width(F_LABEL, button) + 10;
    if (x == 0 || x + w + 5 + width(F_VALUE_S, what) > end) return 0;
    tile(x, y - 13, w, 17, FOCUS);
    text(x + w / 2, y, button, F_LABEL, WHITE, CENTER, 0);
    return x + w + 5 + text(x + w + 5, y, what, F_VALUE_S, MID, LEFT, 0) + 10;
}
// From the Mixer page to the effects of the track marked, and to the outputs or back.
static int has_ways(void) {
    return page_is("mixer") ||
           (page_is("effects") && strlen(text_of(S_STATUS)) > 4 &&
            strcmp(text_of(S_STATUS) + 4, "TRACK MIXER") == 0);
}
static void ways(int x, int y, int end) {
    if (!has_ways()) return;
    if (page_is("effects")) {
        way(x, y, end, "MIXER", "Back to the mixer");
        return;
    }
    if (has_effects()) x = way(x, y, end, "PLUG-IN", "Effects");
    x = way(x, y, end, "SHIFT + MIXER", masters_shown() ? "Tracks" : "Outputs, returns");
    if (masters_shown()) {
        const char *label = active_state->slots[S_TRACK_FLAGS][0] == 'B' ? "Outputs" : "Submixes";
        way(x, y, end, "SHIFT + PAGE", label);
    }
}

// While a finger rests on the encoder: what it works and what it does, in place of knobs 5-8.
// The Setup page and the lists tell that themselves.
static int encoder_told(void) {
    if (!is_set(S_TOUCH) || page_is("idle") || page_is("legend")) return 0;
    return !framed() || !(page_is("setup") || is_list() || is_question());
}

// The page settings has a frame on the knobs, so there it goes above them.
static int jobs_top(void) {
    return page_is("settings") || (page_is("sound") && !is_set(S_SHAPE)) ? KNOB_Y - 66 : KNOB_Y;
}

static void encoder_jobs(void) {
    static const struct { int x; const char *how; } moves[4] = {
        {550, "TURN"}, {642, "PUSH"}, {736, "TILT UP / DOWN"}, {843, "TILT LEFT / RIGHT"},
    };
    int here = is_set(S_ENCODER), color = here ? WHITE : ACCENT;
    int up = here && has_ways() ? 7 : 0;
    int top = jobs_top();
    fill(SCREEN_W, top, SCREEN_W, SCREEN_H - KNOB_Y, FIELD);
    fill(SCREEN_W, top, SCREEN_W, 2, color);
    tile(486, top + 18, 54, 32, color);
    text(513, top + 40, here ? active_model_name() : "MPC",
         F_VALUE_S, here ? BLACK : WHITE, CENTER, 0);
    for (int k = 0; k < 4; k++) {
        const char *job = text_of(S_JOB + k);
        text(moves[k].x, top + 26 - up, moves[k].how, F_LABEL, job[0] ? LABEL : OUTLINE, LEFT, 0);
        text(moves[k].x, top + 50 - 2 * up, job[0] ? job : "-", F_VALUE_S,
             job[0] ? WHITE : OUTLINE, LEFT, 88);
    }
    if (here) ways(550, top + 59, 954);
}

static int focused(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    return is_set(S_FOCUS) && number_of(S_FOCUS) == i;
}

static void knobs(void) {
    int first_step = number_of(S_STEP_PAGE) == 2 ? 8 : 0;
    fill(0, KNOB_Y, CANVAS_W, SCREEN_H - KNOB_Y, PAGE);
    for (int i = 1; i < COLUMNS; i++) vline(i * COLUMN, KNOB_Y, SCREEN_H - KNOB_Y, BLACK);
    for (int i = 0; i < COLUMNS; i++) {
        int x = i * COLUMN, focus = focused(i);
        if (!is_set(S_KNOB_NAME + i)) continue;
        if (focus) box(x + 2, KNOB_Y + 2, 116, 63, FOCUS, ACCENT, 3, 1);
        text(x + 60, 221, text_of(S_KNOB_NAME + i), F_LABEL, focus ? WHITE : LABEL, CENTER, 110);
        const char *bar = text_of(S_KNOB_BAR + i);
        if (bar[0]) {
            int left = x + (COLUMN - BAR_W) / 2, inside = BAR_W - 2;
            fill(left, BAR_Y, BAR_W, BAR_H, DISABLED);
            fill(left + 1, BAR_Y + 1, inside, BAR_H - 2, CELL_OFF);
            int val = clamp(atoi(bar + (bar[0] == 'b')), 0, 1000);
            int reach = (inside * val + 500) / 1000;
            if (bar[0] == 'b') {
                int middle = inside / 2, from = reach < middle ? reach : middle;
                int length = abs(reach - middle) + 2;
                if (from + length > inside) from = inside - length;
                fill(left + 1 + from, BAR_Y + 1, length, BAR_H - 2, ACCENT);
            } else {
                fill(left + 1, BAR_Y + 1, reach < 2 ? 2 : reach, BAR_H - 2, ACCENT);
            }
        }
        // A step without a note, or a value that is not set yet.
        const char *value = text_of(S_KNOB_VALUE + i);
        int empty_step = page_is("steps") && !is_set(S_STEP + first_step + i);
        int later = value[0] == 3;
        text(x + 60, 260, value + later, F_VALUE, empty_step || later ? DISABLED : WHITE,
             CENTER, 112);
    }
}

// A caption over a value, with a thin line under it.
static void field(int x, int y, const char *caption, const char *value, int w) {
    s61_assert(caption != NULL);
    s61_assert(value != NULL);
    text(x, y + 11, caption, F_LABEL, LABEL, LEFT, w);
    text(x, y + 35, value, F_VALUE, WHITE, LEFT, w);
    hline(x, y + 43, w, FOCUS);
}

// The status line: what the last button did on the left, what the MPC is doing on the right.
// Each page has its own place for it.
#define STEP_X 112                                      /* on Step Sequencer: after the pad */
typedef struct { const char *page; int x0, x1, y; } Status;  /* y = the baseline */
#define STATUS_UP 17                                    /* an accented capital */
#define STATUS_H 26                                     /* down to the line under a page's name */
static const Status status_places[] = {
    {"qlinks", 490, 952, 126}, {"plugin", 490, 840, 126}, {"track", 490, 952, 57},
    {"mixer", 490, 952, 48}, {"clips", 490, 772, 197}, {"steps", STEP_X, 472, 57},
    {"popup", 490, 940, 59}, {"idle", 490, 950, 22}, {"setup", 640, 946, 57},
    {"effects", 490, 952, 57}, {"settings", 490, 952, 57}, {"notes", 490, 952, 54},
    {"arrange", 660, 952, 193}, {"sequences", 660, 952, 193}, {"song", 660, 952, 193},
    {"matrix", 492, 944, 57}, {"sound", 490, 952, 57},
};
static int window_shown(void);
static const Status *status_place(void) {
    static const Status over_window = {"popup", 490, 952, WINDOW_Y + 17};
    if (window_shown()) return &over_window;
    for (size_t i = 0; i < sizeof status_places / sizeof status_places[0]; i++)
        if (page_is(status_places[i].page)) return status_places + i;
    return NULL;
}
static int status_tag(const Status *at, int right, const char *name,
                      int face, int edge, int letters) {
    s61_assert(at != NULL);
    s61_assert(name != NULL);
    int w = width(F_LABEL, name) + 10, y = at->y;
    if (right - w < at->x0) return right;                    // no room
    if (face != NONE || edge != NONE) box(right - w, y - 13, w, 17, face, edge, 3, 1);
    text(right - w + 5, y, name, F_LABEL, letters, LEFT, 0);
    return right - w - 6;
}
// brief: only what must not be missed, or 2 for that and TO CLIP. Returns where free space ends.
static int status_tags(const Status *at, int brief) {
    s61_assert(at != NULL);
    const char *state = text_of(S_STATUS);
    int right = at->x1;
    if (strlen(state) < 4) return right;
    int clip_tag = state[3] == 'c' && brief != 1;
    if (state[2] == 't' && !brief && !(clip_tag && at->x1 - at->x0 <= 360))
        right = status_tag(at, right, "TC OFF", NONE, OUTLINE, MID);
    if (state[1] == 'w') right = status_tag(at, right, "WRITE", ACCENT, NONE, WHITE);
    const char *take = state[0] == 'r' || state[0] == 'R' ? "REC"
                     : state[0] == 'o' || state[0] == 'O' ? "OVERDUB" : NULL;
    if (take) {
        int active = state[0] == 'R' || state[0] == 'O';
        right = status_tag(at, right, take, active ? ACCENT : NONE,
                           active ? NONE : ACCENT, WHITE);
    }
    if (clip_tag) right = status_tag(at, right, "TO CLIP", NONE, QUEUE, QUEUE);
    if (state[4] && !brief && !page_is("mixer") && !page_is("sound"))
        right = status_tag(at, right, state + 4, NONE, NONE, MID);
    return right;
}
// The knob under a finger whose name or value is longer than its place, or -1.
static int knob_told(void) {
    if (!is_set(S_FOCUS) || is_set(S_MESSAGE) || window_shown() || page_is("mixer") ||
        page_is("effects") || page_is("notes") || page_is("idle"))
        return -1;
    int i = number_of(S_FOCUS);
    if (i < 0 || i >= COLUMNS || !is_set(S_KNOB_NAME + i)) return -1;
    return width(F_LABEL, text_of(S_KNOB_NAME + i)) > 110 ||
           width(F_VALUE, text_of(S_KNOB_VALUE + i)) > 112 ? i : -1;
}
static void tell_knob(int x, int y, int room) {
    int idx = knob_told();
    s61_assert(idx >= 0);
    s61_assert(idx < COLUMNS);
    char t[2 * SLOT_SIZE + 2];
    snprintf(t, sizeof t, "%s: %s", text_of(S_KNOB_NAME + idx), text_of(S_KNOB_VALUE + idx));
    if (room > 40) text(x, y, t, F_VALUE_S, WHITE, LEFT, room);
}
// Part n of a slot that has several, with | between them.
static const char *part_of(int slot, int n) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(n >= 0);
    const char *t = text_of(slot);
    while (n-- > 0 && t) t = strchr(t, '|') ? strchr(t, '|') + 1 : NULL;
    active_state->parts_next = (active_state->parts_next + 1) % 4;
    char *out = active_state->parts[active_state->parts_next];
    snprintf(out, SLOT_SIZE, "%s", t ? t : "");
    out[strcspn(out, "|")] = 0;
    return out;
}

// The pages that the Page buttons go through, the one shown in white over a red line.
// slot: "2|FIRST|SECOND". Returns where the next one would be.
#define STRIP_GAP 22
static int page_strip(int slot, int x, int y, int end, int line) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    int total = 0, count = 0, gap = STRIP_GAP;
    while (count < 6 && part_of(slot, count + 1)[0])
        total += width(F_KEY, part_of(slot, ++count));
    if (count > 1 && total + (count - 1) * gap > end - x)
        gap = clamp((end - x - total) / (count - 1), 6, STRIP_GAP);
    for (int i = 1; i <= count; i++) {
        const char *page = part_of(slot, i);
        if (x + width(F_KEY, page) > end) break;
        int now = number_of(slot) == i;
        int w = text(x, y, page, F_KEY, now ? WHITE : DISABLED, LEFT, 0);
        if (now) fill(x, y + line, w, 3, ACCENT);
        x += w + gap;
    }
    return x;
}

static void status(void) {
    const Status *at = status_place();
    s61_assert(at != NULL);
    if (knob_told() >= 0) {
        tell_knob(at->x0, at->y, status_tags(at, at->x1 - at->x0 <= 360) - at->x0 - 6);
        return;
    }
    if (is_set(S_STRIP) && !is_set(S_MESSAGE) && !page_is("settings")) {
        int right = status_tags(at, 2);      // recording first, the others if there is room
        Status rest = *at;
        rest.x0 = page_strip(S_STRIP, at->x0 + 2, at->y, right - 8, 6);
        if (has_ways() && way(rest.x0, at->y, right, "MIXER", "Back")) return;
        if (text_of(S_STATUS)[0] && text_of(S_STATUS)[2] == 't')
            right = status_tag(&rest, right, "TC OFF", NONE, OUTLINE, MID);
        if (strlen(text_of(S_STATUS)) > 4)
            status_tag(&rest, right, text_of(S_STATUS) + 4, NONE, NONE, MID);
        return;
    }
    int brief = is_set(S_MESSAGE) && at->x1 - at->x0 <= 360;
    int right = status_tags(at, brief);
    if (!is_set(S_MESSAGE)) {
        ways(at->x0, at->y, right);
    } else if (right - at->x0 > 40) {
        text(at->x0, at->y, text_of(S_MESSAGE), F_VALUE_S, WHITE, LEFT,
             clamp(right - at->x0 - 6, 1, 460));
    }
}

static void split_position(char part[3][12]) {
    s61_assert(part != NULL);
    memset(part, 0, 3 * 12);
    sscanf(text_of(S_POSITION), "%11s %11s %11s", part[0], part[1], part[2]);
}

// Bar, beat and tick, with captions on baseline y and numbers on baseline base.
static void position(int x, int y, int base, int font, int gap) {
    static const char *const captions[] = {"BAR", "BEAT", "TICK"};
    char part[3][12], value[14];
    split_position(part);
    for (int k = 0; k < 3; k++) {
        snprintf(value, sizeof value, k < 2 && part[k][0] ? "%.11s:" : "%.11s", part[k]);
        text(x + k * gap, y, captions[k], F_LABEL, LABEL, CENTER, 0);
        text(x + k * gap, base, value, font, WHITE, CENTER, 0);
    }
}

static void progress(int y) {
    fill(0, y, CANVAS_W, 2, HEADER);
    fill(0, y, CANVAS_W * clamp(number_of(S_PROGRESS), 0, 1000) / 1000, 2, ACCENT);
}

static void split_tempo(char whole[12], char fraction[12]) {
    s61_assert(whole != NULL);
    s61_assert(fraction != NULL);
    snprintf(whole, 12, "%.11s", text_of(S_TEMPO));
    fraction[0] = 0;
    char *dot = strchr(whole, '.');
    if (dot) {
        *dot = 0;
        snprintf(fraction, 12, "%s", dot + 1);
    }
}

// ---------------------------------------------------------------- pages
// The current track under the track buttons, on the left screen.
static void track_header(void) {
    fill(0, BODY_Y, CANVAS_W, 68, HEADER);
    box(6, 40, 192, 58, FIELD, NONE, 3, 0);
    text(13, 54, "TRACK", F_LABEL, LABEL, LEFT, 0);
    int n = text(13, 86, text_of(S_NUMBER), F_TRACK, DISABLED, LEFT, 0);
    text(21 + n, 86, text_of(S_NAME), F_TRACK, WHITE, LEFT, 192 - 21 - n);
    vline(206, 46, 46, FOCUS);
    field(216, 43, "TYPE", text_of(S_TYPE), 80);
    const char *type = text_of(S_TYPE);
    const char *label = strcmp(type, "Plugin") == 0 ? "PRESET"
                      : strcmp(type, "Keygroup") == 0 ? "KEYGROUP"
                      : strcmp(type, "Drum") == 0 ? "KIT" : NULL;
    if (is_set(S_PRESET)) {
        const char *cap = is_set(S_INSTRUMENT) ? text_of(S_INSTRUMENT) : "PRESET";
        field(308, 43, cap, text_of(S_PRESET), 164);
    } else if (is_set(S_INSTRUMENT)) {
        field(308, 43, "INSTRUMENT", text_of(S_INSTRUMENT), 164);
    } else if (page_is("track") && label) {
        const char *val = label[0] == 'P' ? "Choose..."
                        : type[0] == 'K' ? "Keygroups..." : "Kits...";
        field(308, 43, label, val, 164);
    }
    if (page_is("track") || page_is("qlinks")) {
        static const struct { int x, w; } fields[] = {{4, 196}, {210, 92}, {303, 175}};
        int now = page_is("track") ? clamp(number_of(S_FIELD), 0, 2) : 0;
        encoder_frame(fields[now].x, 38, fields[now].w, 62);
    }
}

// The other eight Q-Links, for reading only, under a caption for each half.
static void other_qlinks(const char *const captions[2]) {
    s61_assert(captions != NULL);
    int second = number_of(S_KNOB_PAGE) == 2;
    fill(0, 108, CANVAS_W, 96, PAGE);
    int n = text(10, 126, captions[!second], F_LABEL, DISABLED, LEFT, 0);
    icon(I_ARROW, 10 + n + 8, 117, DISABLED);
    for (int k = 0; k < 2 && !page_is("qlinks"); k++) {
        int x = 852 + k * 52;
        fill(x, 113, 46, 3, k == second ? ACCENT : FOCUS);
        text(x + 23, 131, k ? "9-16" : "1-8", F_SMALL, k == second ? WHITE : DISABLED, CENTER, 0);
    }
    if (page_is("qlinks") && is_set(S_WAYS))
        way(232, 127, 478, part_of(S_WAYS, 0), part_of(S_WAYS, 1));
    status();
    for (int i = 0; i < COLUMNS; i++) {
        text(i * COLUMN + 60, 158, text_of(S_OTHER_NAME + i), F_LABEL, DISABLED, CENTER, 110);
        text(i * COLUMN + 60, 182, text_of(S_OTHER_VALUE + i), F_VALUE_S, LABEL, CENTER, 110);
    }
    knobs();
}

static int no_qlinks(void) {
    if (!page_is("qlinks")) return 0;
    for (int i = 0; i < COLUMNS; i++)
        if (is_set(S_KNOB_NAME + i) || is_set(S_OTHER_NAME + i)) return 0;
    return 1;
}

static void page_qlinks(void) {
    track_tiles(1);
    track_header();
    if (number_of(S_PLAYING)) icon(I_PLAY, 492, 62, PLAY);
    position(540, 54, 90, F_BIG, 64);
    vline(706, 46, 46, FOCUS);
    text(720, 54, "BPM", F_LABEL, LABEL, LEFT, 0);
    text(720, 90, text_of(S_TEMPO), F_NUMBER, WHITE, LEFT, 112);
    vline(838, 46, 46, FOCUS);
    text(872, 54, "TC", F_LABEL, LABEL, CENTER, 0);
    text(872, 90, text_of(S_DIVISION), F_NUMBER, WHITE, CENTER, 66);
    text(930, 54, "SWING", F_LABEL, LABEL, CENTER, 0);
    text(930, 90, text_of(S_SWING), F_NUMBER, WHITE, CENTER, 0);
    progress(104);

    static const char *const captions[] = {"Q-LINKS 1-8", "Q-LINKS 9-16"};
    other_qlinks(captions);
    if (!no_qlinks()) return;
    static const char *const empty[] = {
        "No Q-Links in this mode", "Shift + Plug-in: choose a mode",
    };
    for (int k = 0; k < 2; k++)
        text(SCREEN_W / 2 + k * SCREEN_W, 172, empty[k], F_VALUE_S, MID, CENTER, 460);
}

// The settings of an effect or an instrument: its pages on F1-F7, its name, and the 16 Q-Links.
// F1-F8: the pages of a plugin, or of the sound of a track.
static void page_tabs(void) {
    for (int i = 0; i < COLUMNS; i++) {
        const char *caption = text_of(S_BUTTON + i);
        if (caption[0] && is_set(S_TAB) && number_of(S_TAB) == i) {
            tile(i * COLUMN + 2, 2, 116, 30, SELECT);
            text(i * COLUMN + 60, 22, caption, F_KEY, ON_SELECT, CENTER, 110);
        } else {
            key(i, caption);
        }
    }
}

// Between two levels, bent: the half is reached after bend percent of the time. t: 0-1000.
static int bent(int t, int bend) {
    s61_assert(t >= 0);
    s61_assert(t <= 1000);
    long long k = 100 - clamp(bend, 2, 98);
    return (int)(1000LL * t * k / ((100 - 2 * k) * (1000 - t) + 1000 * k));
}

// An envelope, in the left half between the header and the knobs, with its parts named under it.
#define SHAPE_X 14
#define SHAPE_Y 116
#define SHAPE_H 66
#define SHAPE_PART_W 80                                         /* of a part at its longest */
static void envelope(void) {
    char type;
    int part[6], bend[3], turned;
    if (sscanf(text_of(S_SHAPE), "%c %d %d %d %d %d %d %d %d %d %d", &type, part, part + 1,
               part + 2, part + 3, part + 4, part + 5, bend, bend + 1, bend + 2, &turned) != 11)
        return;
    // Delay, attack, hold, decay, sustain, release: width and level (0-1000) at each end.
    static const char *const part_names[] = {"D", "A", "H", "D", "S", "R"};
    int full = type == 's', sustain = full ? clamp(part[4], 0, 100) * 10 : 0;
    int level[] = {0, 1000, 1000, sustain, sustain, 0};
    int bends[] = {50, bend[0], 50, bend[1], 50, bend[2]};
    int w[6], total = 0;
    int alone = page_is("sound");
    int base = alone ? 180 : SHAPE_Y + SHAPE_H;
    int tall = alone ? 100 : SHAPE_H;
    int scale = !alone ? SHAPE_PART_W : full ? 125 : 210;
    for (int i = 0; i < 6; i++) {
        w[i] = i == 4 ? (full ? alone ? 70 : 50 : 0)
             : i == 5 && !full ? 0
             : clamp(part[i], 0, 100) * scale / 100;
        total += w[i];
    }
    if (type == 'e') w[2] = 440 - total;                         // held until the decay starts
    if (!alone) fill(0, 108, SCREEN_W, 96, PAGE);
    hline(SHAPE_X, base, 452, FOCUS);
    for (int line = 0; line < 2; line++) {                       // area under it, then the line
        int x = SHAPE_X, from = 0, before = base;
        for (int i = 0; i < 6; i++) {
            int color = i == turned ? WHITE : ACCENT;
            for (int k = 0; k <= w[i]; k++) {
                int way_v = w[i] ? bent(1000 * k / w[i], bends[i]) : 1000;
                int y = base - tall * (from + (level[i] - from) * way_v / 1000) / 1000;
                int top = y < before ? y : before, bottom = y < before ? before : y;
                if (line) fill(x + k, top - 1, 2, bottom - top + 2, color);
                else if (y < base) fill(x + k, y, 1, base - y, FIELD);
                before = y;
            }
            if (line && w[i] > 8 && (type != 'e' || i != 2))
                text(x + w[i] / 2, alone ? 197 : 198, part_names[i], F_LABEL,
                     i == turned ? WHITE : LABEL, CENTER, 0);
            x += w[i];
            from = level[i];
        }
    }
    if (alone) return;
    // The other eight Q-Links share the right half.
    for (int i = 0; i < COLUMNS; i++) {
        int at = SCREEN_W + i % 4 * COLUMN + 60, y = 124 + i / 4 * 46;
        text(at, y, text_of(S_OTHER_NAME + i), F_LABEL, DISABLED, CENTER, 112);
        text(at, y + 22, text_of(S_OTHER_VALUE + i), F_VALUE_S, LABEL, CENTER, 112);
    }
}

static void page_settings(void) {
    page_tabs();
    fill(0, BODY_Y, CANVAS_W, 68, HEADER);
    box(6, 40, 464, 58, FIELD, NONE, 3, 0);
    text(16, 54, text_of(S_TITLE), F_LABEL, LABEL, LEFT, 270);
    text(16, 86, text_of(S_POPUP), F_TRACK, WHITE, LEFT, 270);
    vline(298, 46, 46, FOCUS);
    text(310, 54, "TRACK", F_LABEL, LABEL, LEFT, 0);
    int n = text(310, 86, text_of(S_NUMBER), F_TRACK, DISABLED, LEFT, 0);
    text(318 + n, 86, text_of(S_NAME), F_TRACK, WHITE, LEFT, 146 - n);
    if (is_set(S_STRIP)) page_strip(S_STRIP, 492, 88, 952, 6);
    else text(492, 92, text_of(S_HINT), F_VALUE_S, LABEL, LEFT, 450);
    progress(104);
    static const char *const captions[] = {"SETTINGS 1-8", "SETTINGS 9-16"};
    other_qlinks(captions);
    if (is_set(S_SHAPE)) {
        fill(0, 108, CANVAS_W, KNOB_Y - 108, PAGE);
        envelope();
    }
    if (is_set(S_PAD))
        encoder_frame(number_of(S_PAD) * COLUMN + 1, KNOB_Y + 1,
                      COLUMN - 1, SCREEN_H - KNOB_Y - 2);
}

// The Mod Matrix of a pad or keygroup: its points, or what the marked one can have, and its fields.
#define MATRIX_ROWS 5
#define MATRIX_FIELDS 6
static void page_matrix(void) {
    char kind = 0;
    int first = 0, total = 0;
    sscanf(text_of(S_SHAPE), "%c%*s %d %d", &kind, &first, &total);
    int choosing = kind == 'c', inside = is_set(S_OPTION_ROW) && !choosing;
    int pick = is_set(S_CHOICE_PICK) ? number_of(S_CHOICE_PICK) : -1;
    page_tabs();
    for (int x = 0; x < CANVAS_W; x += 482) {
        fill(x, BODY_Y, 478, KNOB_Y - BODY_Y, PAGE);
        fill(x, BODY_Y, 478, 30, HEADER);
    }
    int n = text(14, 57, text_of(S_TITLE), F_VALUE_S, WHITE, LEFT, 260);
    text(26 + n, 57, text_of(S_POPUP), F_VALUE_S, LABEL, LEFT, 440 - n);
    status();
    for (int i = 0; i < MATRIX_ROWS; i++) {
        int y = 72 + i * 26, marked = i == pick, color = marked ? WHITE : MID;
        const char *line = text_of(S_CHOICE + i);
        if (!line[0]) continue;
        if (marked) box(6, y, 458, 25, FOCUS, OUTLINE, 4, 1);
        if (marked && !inside) encoder_frame(6, y, 458, 25);
        char num[4] = "", amt[8] = "", src[SLOT_SIZE] = "", dst[SLOT_SIZE] = "";
        if (!choosing && sscanf(line, "%3[^|]|%7[^|]|%47[^|]|%47[^|]", num, amt, src, dst) == 4) {
            text(32, y + 18, num, F_LABEL, DISABLED, RIGHT, 0);
            text(44, y + 18, src, F_VALUE_S, color, LEFT, 140);
            icon(I_ARROW, 190, y + 8, DISABLED);
            text(212, y + 18, dst, F_VALUE_S, color, LEFT, 194);
            text(454, y + 18, amt, F_VALUE_S, color, RIGHT, 0);
        } else {
            if (is_set(S_CHOICE_NOW) && i == number_of(S_CHOICE_NOW))
                fill(16, y + 9, 7, 7, ACCENT);
            text(choosing ? 34 : 44, y + 18, line, F_VALUE_S, color, LEFT, 410);
        }
    }
    if (total > MATRIX_ROWS) {
        int height = clamp(128 * MATRIX_ROWS / total, 8, 128);
        int top = clamp((128 - height) * first / (total - MATRIX_ROWS), 0, 128 - height);
        fill(470, 72, 3, 128, CELL_OFF);
        fill(470, 72 + top, 3, height, LABEL);
    }
    static const struct { int x, w; } cols[] = {{490, 150}, {644, 190}, {838, 106}};
    for (int i = 0; i < MATRIX_FIELDS; i++) {
        int x = cols[i % 3].x, w = cols[i % 3].w, y = 72 + i / 3 * 66;
        int last = i == MATRIX_FIELDS - 1;
        const char *name = last ? "POINT" : text_of(S_OPTION + i);
        const char *val = last ? text_of(S_HINT) : text_of(S_OPTION_VALUE + i);
        if (!val[0]) continue;
        tile(x, y, w, 62, FIELD);
        text(x + 10, y + 20, name, F_LABEL, LABEL, LEFT, w - 14);
        text(x + 10, y + 46, val, F_VALUE_S, WHITE, LEFT, w - 14);
        if (inside && number_of(S_OPTION_ROW) == i) encoder_frame(x, y, w, 62);
        else if (choosing && number_of(S_OPTION_ROW) == i) frame(x, y, w, 62, LABEL);
    }
    knobs();
}

// Two bars, left and right. Slot: their heights as text.
static void meter(int slot, int x, int w, int gap, int color) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    int height[2];
    if (sscanf(text_of(slot), "%d %d", &height[0], &height[1]) != 2) return;
    for (int side = 0; side < 2; side++) {
        int h = clamp(height[side], 1, METER_H);
        fill(x + side * (w + gap), FADER_BOTTOM - h, w, h, color);
    }
}
static const char *const row_names[] = {
    "VOLUME", "PAN", "MONITOR", "SEND 1", "SEND 2", "SEND 3", "SEND 4",
};
enum { VOLUME_ROW, PAN_ROW, MONITOR_ROW, FIRST_SEND_ROW, KNOB_ROWS = FIRST_SEND_ROW + 4 };
#define TAB_W 68                                                /* of their names above strips */
#define SEND_Y 79                                               /* first of 4 sends in a strip */
#define SEND_H 32

// A dial as on the MPC: three quarters of a ring, filled between two values of 0-1000.
#define DIAL_R 13                                                /* in a mixer strip */
#define BIG_DIAL_R 44                                            /* on the Track page */
#define DIAL_SPAN 270
static void dial(int cx, int cy, int radius, int from, int to, int ring) {
    s61_assert(radius == DIAL_R || radius == BIG_DIAL_R);
    static struct { signed char level; short angle; } pixels_of[2][4 * BIG_DIAL_R * BIG_DIAL_R];
    static int made_of[2];
    int big = radius == BIG_DIAL_R, size = 2 * radius;
    float inner = big ? 33.5f : 8.5f, outer = (float)radius - .5f;
    for (int k = 0; !made_of[big] && k < size * size; k++) {
        int row = k / size, column = k % size, inside = 0;
        for (int part = 0; part < 16; part++) {
            float x = (float)(column - radius) + ((float)(part % 4) + .5f) / 4;
            float y = (float)(row - radius) + ((float)(part / 4) + .5f) / 4;
            float r = hypotf(x, y), angle = fmodf(atan2f(y, x) * 57.29578f + 585, 360);
            inside += r > inner && r < outer && angle < DIAL_SPAN;
        }
        float dy = (float)(row - radius) + .5f, dx = (float)(column - radius) + .5f;
        float middle = fmodf(atan2f(dy, dx) * 57.29578f + 585, 360);
        pixels_of[big][k].level = (signed char)(inside * 15 / 16);
        // Just past an end the angle belongs to that end.
        int clamped = middle < DIAL_SPAN ? (int)middle
                    : middle < (DIAL_SPAN + 360) / 2 ? DIAL_SPAN - 1 : 0;
        pixels_of[big][k].angle = (short)clamped;
    }
    made_of[big] = 1;
    from = from * DIAL_SPAN / 1000;
    to = to * DIAL_SPAN / 1000;
    for (int k = 0; k < size * size; k++) {
        int angle = pixels_of[big][k].angle;
        int col = angle >= from && angle < to ? ACCENT : ring;
        blend(cx - radius + k % size, cy - radius + k / size, col, pixels_of[big][k].level);
    }
}

// A strip's four sends, with the one that the knobs move marked.
static void mixer_sends(int i, int row) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    s61_assert(row >= FIRST_SEND_ROW);
    s61_assert(row < KNOB_ROWS);
    int x = i * COLUMN;
    for (int send = 0; send < 4; send++) {
        const char *entry = text_of(S_SEND + send * COLUMNS + i);
        const char *value = strchr(entry, ' ');
        int y = SEND_Y + send * SEND_H, marked = row == FIRST_SEND_ROW + send;
        if (!value) continue;
        if (marked) box(x + 6, y, 108, SEND_H - 1, CELL_OFF, ACCENT, 3, 1);
        int ring = marked || focused(i) ? OUTLINE : FOCUS;
        dial(x + 26, y + 17, DIAL_R, 0, clamp(atoi(entry), 0, 1000), ring);
        text(x + 77, y + 21, value + 1, F_VALUE_S, marked ? WHITE : LABEL, CENTER, 68);
        if (marked) text(x + 60, 260, value + 1, F_VALUE, WHITE, CENTER, 112);
    }
    if (is_set(S_SEND + i))
        text(x + 60, 232, row_names[row], F_LABEL, focused(i) ? WHITE : LABEL, CENTER, 0);
}

// A fader with the MPC's law, +6 dB at the top, and level meters behind it on the same scale.
static void fader(int x, int level, int meter_slot, int color) {
    static const struct { const char *name; int level; } marks[] = {
        {"6", 1000}, {"0", 708}, {"9", 422}, {"30", 126},
    };
    const int bottom = FADER_BOTTOM, height = METER_H;
    if (meter_slot >= 0) meter(meter_slot, x + 38, 18, 2, color);
    for (int k = 0; k < 4; k++) {
        int y = bottom - marks[k].level * height / 1000;
        text(x + 22, y + 5, marks[k].name, F_SMALL, DISABLED, RIGHT, 0);
        hline(x + 30, y, 54, k == 1 ? WHITE : CELL_OFF);
    }
    int y = bottom - clamp(level, 0, 1000) * height / 1000;
    fill(x + 26, y - 1, 74, 2, WHITE);
    icon(I_CAP, x + 98, y - 5, WHITE);
}

// The main output's meter, at the right edge.
static void out_meter(void) {
    if (!is_set(S_OUT_LEVEL)) return;
    meter(S_OUT_LEVEL, OUT_X, 3, 1, MID);
    text(OUT_X + 7, 232, "OUT", F_SMALL, LABEL, RIGHT, 0);
}

static void strip_badges(int i, int x, int face) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    int muted = flag(i, 'm'), silenced = flag(i, 'q');
    int soloed = flag(i, 's'), armed = flag(i, 'a');
    box(x + 8, 55, 32, 20, muted ? MUTE : face, !muted && silenced ? MUTE : NONE, 3, 1);
    text(x + 24, 70, "M", F_BADGE, muted ? BLACK : silenced ? MUTE : WHITE, CENTER, 0);
    if (!masters_shown()) {                                      // the others have no solo
        tile(x + 44, 55, 32, 20, soloed ? SOLO : face);
        text(x + 60, 70, "S", F_BADGE, soloed ? BLACK : WHITE, CENTER, 0);
    } else if (is_main_output(i)) {
        text(x + 60, 70, "MAIN", F_LABEL, LABEL, CENTER, 0);
    }
    tile(x + 80, 55, 32, 20, armed ? ACCENT : face);
    icon(I_DOT, x + 91, 60, armed ? BLACK : MID);
}

static void strip_footer(int i, int x, int row, int focus, const char *pan_text) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    s61_assert(pan_text != NULL);
    int middle = x + 60;
    const char *monitor = text_of(S_MONITOR + i);
    if (row == PAN_ROW) {
        if (pan_text[0])
            text(middle, 232, row_names[row], F_LABEL, focus ? WHITE : LABEL, CENTER, 0);
        text(middle, 260, pan_text, F_VALUE, WHITE, CENTER, 0);
        return;
    }
    // IN and MERGE are always heard.
    int in = strcmp(monitor, "IN") == 0 || strcmp(monitor, "MERGE") == 0;
    if (row == MONITOR_ROW) {
        if (!monitor[0]) return;
        text(middle, 232, row_names[row], F_LABEL, focus ? WHITE : LABEL, CENTER, 0);
        box(x + 6, 238, 108, 30, in ? SELECT : CELL_OFF, ACCENT, 3, 1);
        text(middle, 260, monitor, F_VALUE, in ? ON_SELECT : WHITE, CENTER, 104);
        return;
    }
    if (monitor[0] && strcmp(monitor, "AUTO") != 0) {            // Auto is the usual one
        char t[24];
        snprintf(t, sizeof t, "MON %.12s", monitor);
        box(x + 18, MONITOR_Y, 84, MONITOR_H, in ? SELECT : NONE, in ? NONE : OUTLINE, 0, 1);
        text(middle, 232, t, F_LABEL, in ? ON_SELECT : LABEL, CENTER, 80);
    } else {
        text(middle, 232, row_names[row], F_LABEL, focus ? WHITE : LABEL, CENTER, 0);
    }
    text(middle, 260, text_of(S_TRACK_VOLUME + i), F_VALUE, WHITE, CENTER, 112);
}

static void strip_parts(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    int row = clamp(number_of(S_KNOB_ROW), 0, KNOB_ROWS - 1);
    int x = i * COLUMN, focus = focused(i);
    fill(x + 1, STRIP_Y, 118, SCREEN_H - STRIP_Y, PAGE);
    if (!is_set(S_TRACK_NAME + i)) return;
    if (focus) box(x + 2, STRIP_Y + 1, 116, SCREEN_H - STRIP_Y - 2, FOCUS, ACCENT, 3, 1);
    strip_badges(i, x, focus ? PANEL : HEADER);
    if (row >= FIRST_SEND_ROW) {
        mixer_sends(i, row);
        return;
    }
    char pan_text[12] = "";
    int middle = x + 60;
    if (is_set(S_TRACK_PAN + i)) {
        int pan = clamp(number_of(S_TRACK_PAN + i), -50, 50);
        if (row == PAN_ROW) box(x + 6, 77, 108, 29, CELL_OFF, ACCENT, 3, 1);
        fill(x + 8, 79, 104, 9, CELL_OFF);
        fill(x + 9, 80, 102, 7, HEADER);
        fill(middle + (pan < 0 ? pan : 0) - 1, 80, abs(pan) + 2, 7, ACCENT);
        snprintf(pan_text, sizeof pan_text, pan ? "%+d" : "C", pan);
        text(middle, 102, pan_text, F_VALUE_S, WHITE, CENTER, 0);
    }
    fader(x, number_of(S_TRACK_LEVEL + i), S_LEVEL + i, ink(track_color(i)));
    strip_footer(i, x, row, focus, pan_text);
}

static void mixer_strip(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    int x = i * COLUMN;
    if (x >= active_state->clip.x1 || x + COLUMN <= active_state->clip.x0) return;
    strip_parts(i);
    if (is_set(S_TRACK_NAME + i) && flag(i, 'c'))
        encoder_frame(x, STRIP_Y - 1, COLUMN, SCREEN_H - STRIP_Y + 1);
}

static void page_mixer(void) {
    track_tiles(0);
    fill(0, BODY_Y, CANVAS_W, BAND_H - 1, HEADER);
    status();
    // What the knobs move, like the MPC's tabs.
    int row = number_of(S_KNOB_ROW);
    for (int k = 0; k < KNOB_ROWS; k++) {
        fill(k * TAB_W + 4, BODY_Y, TAB_W - 6, 2, k == row ? ACCENT : FOCUS);
        text(k * TAB_W + TAB_W / 2 + 1, 49, row_names[k], F_LABEL,
             k == row ? WHITE : DISABLED, CENTER, 0);
    }
    for (int i = 0; i < COLUMNS; i++) mixer_strip(i);
    if (row < FIRST_SEND_ROW) out_meter();
}

// Where the current track's button is, 0-7, or -1.
static int current_column(void) {
    for (int i = 0; i < COLUMNS; i++)
        if (is_set(S_TRACK_NAME + i) && flag(i, 'c')) return i;
    return -1;
}

// The current track as one wide mixer strip: a column for each knob, with its value as a picture.
enum { PRESET_KNOB, VOLUME_KNOB, PAN_KNOB, MONITOR_KNOB, FIRST_SEND_KNOB };
// Where knob 1 has nothing to turn: buttons leading to the track's sound, or why there is none.
static void track_ways(int x) {
    for (int k = 0; k < 2; k++) {
        const char *button = part_of(S_WAYS + k, 0), *what = part_of(S_WAYS + k, 1);
        int y = 132 + k * 58, w = width(F_LABEL, button) + 12;
        if (!button[0]) {
            text(x + 60, 156 + k * 16, what, F_SMALL, LABEL, CENTER, 112);
            continue;
        }
        tile(x + 10, y - 14, w, 19, FOCUS);
        text(x + 10 + w / 2, y, button, F_LABEL, WHITE, CENTER, 0);
        text(x + 11, y + 24, what, F_VALUE_S, MID, LEFT, 104);
    }
}
static void track_column(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    int x = i * COLUMN, middle = x + 60, focus = focused(i);
    if (x >= active_state->clip.x1 || x + COLUMN <= active_state->clip.x0) return;
    fill(x + 1, TRACK_Y, 118, SCREEN_H - TRACK_Y, PAGE);
    if (!is_set(S_KNOB_NAME + i)) {
        if (i == PRESET_KNOB) track_ways(x);
        return;
    }
    if (focus) box(x + 2, TRACK_Y + 1, 116, SCREEN_H - TRACK_Y - 2, FOCUS, ACCENT, 3, 1);
    const char *value = text_of(S_KNOB_VALUE + i), *bar = text_of(S_KNOB_BAR + i);
    int amount = clamp(atoi(bar + (bar[0] == 'b')), 0, 1000), ring = focus ? OUTLINE : FOCUS;
    if (i == PRESET_KNOB && strcmp(text_of(S_KNOB_NAME + i), "INPUT") == 0) {
        // Audio track input: MPC names it; until it has, tell how to find out.
        if (!value[0]) text(middle, 164, "Turn to see", F_SMALL, DISABLED, CENTER, 112);
    } else if (i == PRESET_KNOB && !is_set(S_PRESET_NUMBER)) {
        // Plugin whose presets scripts cannot step through: instruments list has them.
        track_ways(x);
        return;
    } else if (i == PRESET_KNOB) {
        for (int r = 0; r < 5; r++) {
            int y = 111 + r * 19;
            if (r == 2) fill(x + 6, y, 108, 18, SELECT);
            text(x + 12, y + 14, text_of(S_PRESET_LIST + r), F_SMALL,
                 r == 2 ? ON_SELECT : LABEL, LEFT, 98);
        }
    } else if (i == VOLUME_KNOB) {
        int col = current_column();
        fader(x, amount, col >= 0 ? S_LEVEL + col : -1, ink(color_from(text_of(S_COLOR), WHITE)));
    } else if (i == PAN_KNOB) {
        int lo = amount < 492 ? amount : 492, hi = amount > 508 ? amount : 508;
        dial(middle, 160, BIG_DIAL_R, lo, hi, ring);
    } else if (i == MONITOR_KNOB) {
        static const char *const states[] = {"OFF", "IN", "AUTO", "MERGE"};
        for (int k = 0; k < 4; k++) {
            int y = 111 + k * 24, now = strcmp(value, states[k]) == 0;
            box(x + 14, y, 92, 22, now ? SELECT : CELL_OFF, NONE, 3, 0);
            text(middle, y + 16, states[k], F_LABEL, now ? ON_SELECT : MID, CENTER, 0);
        }
    } else {
        dial(middle, 160, BIG_DIAL_R, 0, amount, ring);
    }
    text(middle, 232, text_of(S_KNOB_NAME + i), F_LABEL, focus ? WHITE : LABEL, CENTER, 110);
    text(middle, 260, value, F_VALUE, WHITE, CENTER, 112);
}

static void whole_position(char whole[40]) {
    s61_assert(whole != NULL);
    char part[3][12];
    split_position(part);
    if (part[0][0]) {
        snprintf(whole, 40, "%.11s: %.11s: %.11s", part[0], part[1], part[2]);
    } else {
        whole[0] = '\0';
    }
}

static void page_track(void) {
    track_tiles(1);
    track_header();
    status();
    char whole[40];
    whole_position(whole);
    if (number_of(S_PLAYING)) icon(I_PLAY, 492, 76, PLAY);
    text(516, 94, whole, F_NUMBER, WHITE, LEFT, 260);
    int n = text(948, 94, text_of(S_TEMPO), F_NUMBER, WHITE, RIGHT, 0);
    text(948 - n - 10, 94, "BPM", F_LABEL, LABEL, RIGHT, 0);
    for (int i = 0; i < COLUMNS; i++) track_column(i);
    out_meter();
}

// A track's meter on the clip page, along the lower edge of its button: left over right.
static void flat_meter(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    int length[2], x = i * COLUMN + 1;
    if (sscanf(text_of(S_LEVEL + i), "%d %d", &length[0], &length[1]) != 2) return;
    fill(x, FLAT_METER_Y, 118, KEY_H - FLAT_METER_Y, BLACK);
    for (int side = 0; side < 2; side++) {
        int w = 118 * clamp(length[side], 0, METER_H) / METER_H;
        fill(x, FLAT_METER_Y + side * 2, w, 2, PLAY);
    }
}

// One slot of the clip page. Recording is red, whatever the clip's color.
static void clip_cell(int r, int i) {
    s61_assert(r >= 0);
    s61_assert(r < CLIP_ROWS);
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    const char *entry = text_of(S_CLIP + r * COLUMNS + i);
    int x = i * COLUMN + 1, y = BODY_Y + r * CLIP_H;
    if (strlen(entry) < 7) {
        fill(x, y, 118, 22, PAGE);
        return;
    }
    char state = entry[0];
    int selected = state >= 'A' && state <= 'Z';
    if (selected) state = (char)(state - 'A' + 'a');
    int records = state == 'w' || state == 'x';
    int color = records ? ACCENT : color_from(entry + 1, DISABLED);
    int bright = state == 'p' || state == 'o' || state == 'x';
    int letters = bright ? on(color) : WHITE;
    if (state == 'e') {
        fill(x, y, 118, 22, selected ? FIELD : PAGE);
        if (selected || r == number_of(S_ROW))
            text(x + 59, y + 17, "+", F_VALUE, selected ? WHITE : OUTLINE, CENTER, 0);
    } else {
        fill(x, y, 118, 22, bright ? color : mix(BLACK, color, 340));
        if (state == 'q' || state == 'w')
            box(x, y, 118, 22, NONE, state == 'q' ? QUEUE : ACCENT, 0, 2);
        icon(I_CORNER, x + 111, y, BLACK);
        if (state == 'p' || state == 'q')
            icon(I_PLAY, x + 6, y + 5, state == 'q' ? QUEUE : letters);
        if (state == 'o' || records) icon(I_DOT, x + 6, y + 6, letters);
        const char *label = entry[7] ? entry + 7
                          : state == 'x' ? "Recording"
                          : state == 'w' ? "Waiting" : "";
        text(x + 22, y + 16, label, F_NAME, letters, LEFT, 86);
    }
    if (selected) fill(x, y, 4, 22, WHITE);
}

static void page_clips(void) {
    track_tiles(1);
    for (int i = 0; i < COLUMNS; i++) flat_meter(i);
    for (int r = 0; r < CLIP_ROWS; r++)
        for (int i = 0; i < COLUMNS; i++) clip_cell(r, i);
    int row = clamp(number_of(S_ROW), 0, CLIP_ROWS - 1);
    int y = BODY_Y + row * CLIP_H;
    if (is_set(S_ROW) && within(number_of(S_ROW), 0, CLIP_ROWS))
        for (int x = 0; x < CANVAS_W; x += SCREEN_W) {
            box(x, y - 2, SCREEN_W, 26, NONE, OUTLINE, 4, 2);
            encoder_frame(x, y - 2, SCREEN_W, 26);
        }

    fill(0, 181, CANVAS_W, 23, HEADER);
    char value[40], part[3][12];
    text(10, 197, "ROW", F_LABEL, LABEL, LEFT, 0);
    long long display_row = (long long)number_of(S_FIRST_ROW) + row;
    if (display_row != 0)
        snprintf(value, sizeof value, "%lld", display_row);
    else snprintf(value, sizeof value, "ARR");
    text(44, 198, value, F_VALUE_S, WHITE, LEFT, 0);
    if (is_set(S_TARGET)) {
        icon(I_DOT, 100, 187, ACCENT);
        text(116, 198, text_of(S_TARGET), F_VALUE_S, WHITE, LEFT, 356);
    }
    status();
    split_position(part);
    snprintf(value, sizeof value, "%.11s:  %.11s:  %.11s", part[0], part[1], part[2]);
    if (number_of(S_PLAYING)) icon(I_PLAY, 780, 185, PLAY);
    text(798, 198, value, F_VALUE_S, WHITE, LEFT, 0);
    text(950, 198, text_of(S_TEMPO), F_VALUE_S, MID, RIGHT, 0);
    knobs();
}

static void page_steps(void) {
    int first = number_of(S_STEP_PAGE) == 2 ? 8 : 0;
    int now = is_set(S_STEP_NOW) ? number_of(S_STEP_NOW) : -1;
    const int top = BODY_Y + 30, bottom = 200;
    fill(0, BODY_Y, CANVAS_W, 30, PANEL);
    fill(0, top, CANVAS_W, KNOB_Y - top, HEADER);
    for (int v = 32; v <= 96; v += 32) {
        char mark_v[12];
        snprintf(mark_v, sizeof mark_v, "%d", v);
        hline(0, bottom - v, CANVAS_W, PANEL);
        for (int x = 0; x < CANVAS_W; x += SCREEN_W)
            text(x + 22, bottom - v + 5, mark_v, F_SMALL, DISABLED, RIGHT, 0);
    }
    for (int i = 0; i < COLUMNS; i++) {
        int step = first + i, x = i * COLUMN, set = is_set(S_STEP + step);
        int velocity = clamp(number_of(S_STEP + step), 0, 100) * 127 / 100;
        int playing = step == now;
        char number[12];
        snprintf(number, sizeof number, "%d", step + 1);
        tile(x + 2, 2, 116, 30, playing ? PLAYHEAD : set ? STEP_ON : CELL_OFF);
        int fg = playing || set ? BLACK : step % 4 == 0 ? WHITE : LABEL;
        text(x + 60, 23, number, F_NAME, fg, CENTER, 0);
        if (set) {
            int bar_col = playing ? PLAYHEAD : velocity_color(velocity);
            fill(x + 30, bottom - velocity, 64, velocity + 3, bar_col);
            hline(x + 30, bottom - velocity + 3, 64, HEADER);
        } else {
            fill(x + 30, bottom, 64, 3, WHITE);
        }
    }

    const struct { const char *caption; int slot, color, font; } facts[] = {
        {"TRACK", S_NAME, ink(color_from(text_of(S_COLOR), WHITE)), F_VALUE_S},
        {"PARAMETER", S_PARAMETER, WHITE, F_VALUE_S},
    };
    int pad_x = 12 + text(12, 56, "PAD", F_LABEL, LABEL, LEFT, 0) + 7;
    text(pad_x, 57, is_set(S_PAD) ? text_of(S_PAD) : "-", F_VALUE_S, WHITE, LEFT, 50);
    encoder_frame(4, 39, STEP_X - 14, 25);
    int x = STEP_X, right = is_set(S_MESSAGE) ? 0 : status_tags(status_place(), 0) - 12;
    if (is_set(S_MESSAGE)) status();
    for (int k = 0; k < 2; k++) {
        if (!is_set(facts[k].slot) || x + 90 > right) continue;
        x += text(x, 56, facts[k].caption, F_LABEL, LABEL, LEFT, 0) + 7;
        x += text(x, 57, text_of(facts[k].slot), facts[k].font, facts[k].color, LEFT,
                  clamp(right - x, 1, 150)) + 20;
    }
    char value[40], part[3][12];
    split_position(part);
    snprintf(value, sizeof value, "%.11s:  %.11s:  %.11s", part[0], part[1], part[2]);
    if (number_of(S_PLAYING)) icon(I_PLAY, 490, 45, PLAY);
    text(508, 57, value, F_VALUE_S, WHITE, LEFT, 0);
    // All 16 steps. The gray frame marks the eight on the knobs.
    text(718, 56, first ? "9-16" : "1-8", F_LABEL, WHITE, RIGHT, 0);
    for (int k = 0; k < 16; k++) {
        int col = k == now ? PLAYHEAD : is_set(S_STEP + k) ? STEP_ON : FOCUS;
        fill(730 + k * 13 + (k > 7 ? 4 : 0), 45, 10, 12, col);
    }
    frame(first ? 834 : 726, 41, 109, 20, OUTLINE);
    knobs();
}

static void popup_correct(void) {
    static const char *const divisions[] = {"4/4", "1/4", "1/8", "1/16", "1/32", "1/64"};
    char division[SLOT_SIZE];
    snprintf(division, sizeof division, "%s", text_of(S_DIVISION));
    char *triplet = strchr(division, 'T');
    if (triplet) *triplet = 0;
    for (int n = (int)strlen(division); n > 0 && division[n - 1] == ' '; ) division[--n] = 0;

    text(22, 96, "TIME DIVISION", F_KEY, SELECT, LEFT, 0);
    frame(20, 108, 364, 46, OUTLINE);
    for (int k = 0; k < 6; k++) {
        int x = 22 + k * 60, selected = strcmp(division, divisions[k]) == 0;
        if (selected) tile(x, 110, 60, 42, SELECT);
        text(x + 30, 137, divisions[k], selected ? F_BADGE : F_KEY,
             selected ? ON_SELECT : OUTLINE, CENTER, 0);
    }
    if (triplet) tile(392, 108, 78, 46, SELECT);
    else frame(392, 108, 78, 46, MID);
    text(431, 137, "TRIPLET", F_KEY, triplet ? ON_SELECT : OUTLINE, CENTER, 0);

    int enabled = number_of(S_CORRECT);
    text(500, 108, "GLOBAL TIMING CORRECT", F_KEY, SELECT, LEFT, 0);
    if (enabled) tile(726, 84, 214, 38, SELECT);
    else frame(726, 84, 214, 38, OUTLINE);
    text(833, 109, enabled ? "ON" : "OFF", F_KEY, enabled ? ON_SELECT : OUTLINE, CENTER, 0);
    text(500, 150, "SWING", F_LABEL, DISABLED, LEFT, 0);
    text(500, 186, text_of(S_SWING), F_NUMBER, WHITE, LEFT, 0);
    text(726, 150, "STRENGTH", F_LABEL, DISABLED, LEFT, 0);
    text(726, 186, text_of(S_STRENGTH), F_NUMBER, WHITE, LEFT, 0);

    static const struct { int x, y, w, h; } fields[] = {
        {17, 105, 370, 52}, {389, 105, 84, 52}, {723, 81, 220, 44},
        {492, 134, 120, 62}, {718, 134, 120, 62},
    };
    int now = clamp(number_of(S_FIELD), 0, 4);
    encoder_frame(fields[now].x, fields[now].y, fields[now].w, fields[now].h);
}

// A copy of the MPC's window, see window.c. Until there is one, its title. A finger on a knob
// brings up what the knobs do.
static int window_shown(void) {
    return (page_is("popup") || page_is("plugin")) &&
           is_set(S_WINDOW) && strcmp(text_of(S_COPY), "0") != 0;
}
// The page plugin falls back on the Q-Links page.
static int qlinks_shown(void) {
    return page_is("qlinks") || (page_is("plugin") && !window_shown());
}
static void popup_window(void) {
    const Rect c = active_state->clip;
    s61_assert(c.x0 >= 0);
    s61_assert(c.x1 <= CANVAS_W);
    if (is_set(S_COPY)) {
        for (int y = c.y0 < WINDOW_Y ? WINDOW_Y : c.y0; y < c.y1; y++)
            memcpy(&active_state->canvas[y][c.x0], &active_state->window[y - WINDOW_Y][c.x0],
                   (size_t)(c.x1 - c.x0) * 4);
    } else {
        fill(0, WINDOW_Y, CANVAS_W, 22, HEADER);
        for (int x = 1; x < CANVAS_W; x += SCREEN_W)
            fill(x, WINDOW_Y + 22, SCREEN_W - 2, WINDOW_ROWS - 23, PANEL);
        text(14, WINDOW_Y + 17, text_of(S_POPUP), F_VALUE_S, WHITE, LEFT, 450);
    }
    if (page_is("popup")) status();
    if (is_set(S_FOCUS) || (page_is("plugin") && is_set(S_TOUCH))) knobs();
}

// A copy of the MPC's plugin page, with its page tabs above F1-F6. Without one, Q-Links do.
// Recording shows above F7, and what a button did in a line over the picture.
static const Status over_f7 = {"plugin", 6 * COLUMN + 4, 7 * COLUMN - 2, 22};
static void page_plugin(void) {
    int shown = window_shown(), copied = shown && is_set(S_COPY);
    if (!shown) {
        page_qlinks();
        fill(0, 0, CANVAS_W, KEY_H, PAGE);
    }
    for (int i = copied ? 6 : 0; i < COLUMNS; i++) key(i, text_of(S_BUTTON + i));
    if (!shown) return;
    popup_window();
    if (is_set(S_MESSAGE) && !is_set(S_FOCUS)) {
        fill(SCREEN_W, SCREEN_H - 24, SCREEN_W, 24, HEADER);
        text(490, SCREEN_H - 7, text_of(S_MESSAGE), F_VALUE_S, WHITE, LEFT, 460);
    }
    if (!is_set(S_BUTTON + 6)) status_tags(&over_f7, 1);
    if (!copied) return;
    const Rect c = active_state->clip;
    for (int y = c.y0; y < c.y1 && y < WINDOW_Y; y++)
        if (c.x0 < 6 * COLUMN) {
            int end = c.x1 < 6 * COLUMN ? c.x1 : 6 * COLUMN;
            memcpy(&active_state->canvas[y][c.x0], &active_state->window[WINDOW_ROWS + y][c.x0],
                   (size_t)(end - c.x0) * 4);
        }
    for (int i = 0; i < 6 && is_set(S_PAGES); i++)
        if (is_set(S_BUTTON + i)) key(i, text_of(S_BUTTON + i));
}

static void page_popup(void) {
    for (int i = 0; i < COLUMNS; i++) key(i, text_of(S_BUTTON + i));
    if (window_shown()) {
        popup_window();
        return;
    }
    fill(8, 38, 944, 166, PANEL);
    fill(8, 38, 944, 28, HEADER);
    box(8, 38, 944, 166, NONE, OUTLINE, 0, 1);
    if (!is_set(S_CORRECT)) encoder_frame(6, 36, 948, 170);
    if (is_set(S_CORRECT)) {
        icon(I_CLOCK, 20, 43, WHITE);
        text(48, 59, text_of(S_POPUP), F_VALUE_S, WHITE, LEFT, 420);
        popup_correct();
    } else {
        text(20, 59, text_of(S_POPUP), F_VALUE_S, WHITE, LEFT, 450);
        int color = ink(color_from(text_of(S_COLOR), WHITE));
        fill(22, 98, 4, 62, color);
        text(38, 114, "TRACK", F_LABEL, LABEL, LEFT, 0);
        text(38, 150, text_of(S_NAME), F_IDLE_T, color, LEFT, 420);
        if (strcmp(text_of(S_POPUP), "TEMPO") == 0) {
            // The MPC's window while Tempo is held: the tempo, which the encoder sets then.
            char whole[12], fraction[12], rest[14];
            split_tempo(whole, fraction);
            if (fraction[0]) {
                snprintf(rest, sizeof rest, ".%s", fraction);
            } else {
                rest[0] = '\0';
            }
            int w = width(F_HUGE, whole), x = 750 - (w + width(F_HUGE, rest)) / 2;
            text(750, 104, "BPM", F_LABEL, LABEL, CENTER, 0);
            text(x, 160, whole, F_HUGE, WHITE, LEFT, 0);
            text(x + w, 160, rest, F_HUGE, MID, LEFT, 0);
        } else {
            if (number_of(S_PLAYING)) icon(I_PLAY, 540, 140, PLAY);
            position(640, 104, 160, F_HUGE, 110);
        }
    }
    status();
    knobs();
}

static void page_idle(void) {
    progress(0);
    status();
    text(240, 62, "BPM", F_NAME, LABEL, CENTER, 0);
    char whole[12], fraction[12];
    split_tempo(whole, fraction);
    int w = width(F_IDLE, whole), gap = 12;
    int x = 240 - (w + gap + width(F_IDLE_M, fraction)) / 2;
    text(x, 170, whole, F_IDLE, WHITE, LEFT, 0);
    text(x + w + gap, 170, fraction, F_IDLE_M, DISABLED, LEFT, 0);

    int color = color_from(text_of(S_COLOR), WHITE);
    char caption[24];
    snprintf(caption, sizeof caption, "TRACK %.12s", text_of(S_NUMBER));
    fill(520, 40, 4, 62, color);
    text(536, 56, caption, F_LABEL, LABEL, LEFT, 0);
    text(536, 92, text_of(S_NAME), F_IDLE_T, ink(color), LEFT, 214);
    text(760, 56, "TYPE", F_LABEL, LABEL, LEFT, 0);
    text(760, 80, text_of(S_TYPE), F_VALUE, WHITE, LEFT, 190);
    text(760, 100, text_of(S_PRESET), F_VALUE_S, LABEL, LEFT, 190);
    if (number_of(S_PLAYING)) icon(I_PLAY, 520, 178, PLAY);
    position(590, 140, 204, F_IDLE_M, 130);
    for (int i = 0; i < COLUMNS; i++)
        if (is_set(S_TRACK_NAME + i)) {
            int c = flag(i, 'c') ? track_color(i) : mix(BLACK, track_color(i), 400);
            fill(i * COLUMN + 1, 264, 118, 8, c);
        }
}

// One option's choices: side by side up to four, in rows of three when there are more.
#define TABS 7
#define OPTIONS 5
#define CHOICES 12
static void choices(void) {
    int count = 0, now = is_set(S_CHOICE_NOW) ? number_of(S_CHOICE_NOW) : -1;
    int pick = is_set(S_CHOICE_PICK) ? number_of(S_CHOICE_PICK) : -1;
    while (count < CHOICES && is_set(S_CHOICE + count)) count++;
    if (count == 0) return;
    int many = count > 4, per_row = many ? 3 : count, h = many ? 30 : 46;
    int w = (448 - (per_row - 1) * 8) / per_row;
    for (int i = 0; i < count; i++) {
        int x = 496 + i % per_row * (w + 8), y = many ? 76 + i / per_row * 38 : 84;
        if (i == now) tile(x, y, w, h, SELECT);
        else frame(x, y, w, h, OUTLINE);
        if (i == pick) box(x - 3, y - 3, w + 6, h + 6, NONE, OUTLINE, 4, 2);
        if (i == pick) encoder_frame(x - 3, y - 3, w + 6, h + 6);
        int fg = i == now ? ON_SELECT : i == pick ? WHITE : MID;
        text(x + w / 2, y + h / 2 + 6, text_of(S_CHOICE + i), F_KEY, fg, CENTER, w - 8);
    }
    if (many) return;                        // no room left for the explanation
    for (int k = 0; k < 2; k++)
        text(496, 162 + k * 22, text_of(S_HINT + k), F_VALUE_S, MID, LEFT, 448);
}

static void page_setup(void) {
    static const char *const tabs[TABS] = {
        "TRACK", "BUTTONS", "SHIFT", "KNOBS", "STRIP", "LIGHTS", "SCREENS",
    };
    int tab = number_of(S_TAB), row = number_of(S_OPTION_ROW), picking = is_set(S_CHOICE_PICK);
    for (int i = 0; i < TABS; i++) {
        if (i == tab) {
            tile(i * COLUMN + 2, 2, 116, 30, SELECT);
            text(i * COLUMN + 60, 22, tabs[i], F_KEY, ON_SELECT, CENTER, 108);
        } else {
            key(i, tabs[i]);
        }
    }
    int same = strcmp(text_of(S_VERSION), VERSION) == 0;
    int left = 950 - text(950, 22, VERSION, F_KEY, same ? DISABLED : ACCENT, RIGHT, 0);
    text(left - 6, 22, "SETUP", F_KEY, DISABLED, RIGHT, 0);
    for (int x = 0; x < CANVAS_W; x += 482) {
        fill(x, BODY_Y, 478, SCREEN_H - BODY_Y, PAGE);
        fill(x, BODY_Y, 478, 30, HEADER);
    }
    int color = color_from(text_of(S_TITLE_COLOR), NONE);
    if (color != NONE) fill(0, BODY_Y, 4, 30, color);
    text(14, 57, text_of(S_TITLE), F_VALUE_S, color != NONE ? ink(color) : WHITE, LEFT, 450);
    for (int i = 0; i < OPTIONS && is_set(S_OPTION + i); i++) {
        int y = 74 + i * 38, marked = i == row;
        if (marked) box(6, y, 466, 34, FOCUS, OUTLINE, 4, 1);
        if (marked && !picking) encoder_frame(6, y, 466, 34);
        text(20, y + 23, text_of(S_OPTION + i), F_VALUE_S, marked ? WHITE : MID, LEFT, 250);
        text(458, y + 23, text_of(S_OPTION_VALUE + i), F_VALUE_S,
             marked ? WHITE : LABEL, RIGHT, 180);
    }
    if (within(row, 0, OPTIONS))
        text(496, 57, text_of(S_OPTION + row), F_VALUE_S, WHITE, LEFT, 140);
    status();
    choices();
    hline(496, 236, 448, FOCUS);
    if (!same) {
        int end = 496 + text(496, 258, "HELPER AND SCRIPTS DIFFER.", F_LABEL, ACCENT, LEFT, 0);
        text(end + 6, 258, "SWITCH THE MPC OFF AND ON.", F_LABEL, MID, LEFT, 0);
        return;
    }
    static const char *const keys[2][3][2] = {
        {{"TURN", "PICK"}, {"PUSH", "CHANGE"}, {"SETUP", "CLOSE"}},
        {{"TURN", "PICK"}, {"PUSH", "KEEP"}, {"LEFT", "CANCEL"}},
    };
    for (int k = 0; k < 3; k++) {
        int x = 496 + k * 150, n = text(x, 258, keys[picking][k][0], F_LABEL, MID, LEFT, 0);
        text(x + n + 8, 258, keys[picking][k][1], F_LABEL, DISABLED, LEFT, 0);
    }
}

// One of the current track's four effects, with a knob for its preset and one for on and off.
#define FX_SLOTS 4
#define FX_W 240
S61_STATIC_ASSERT(FX_SLOTS * FX_W == CANVAS_W, "FX cards must tile CANVAS_W exactly");
static void effect_card(int i) {
    s61_assert(i >= 0);
    s61_assert(i < FX_SLOTS);
    int x = i * FX_W, marked = framed() && number_of(S_FX_SLOT) == i;
    int used = is_set(S_FX_NAME + i);
    int active = strcmp(text_of(S_FX_ON + i), "0") != 0 && strcmp(text_of(S_FX_ALL), "0") != 0;
    if (x >= active_state->clip.x1 || x + FX_W <= active_state->clip.x0) return;
    fill(x + 1, TRACK_Y, FX_W - 2, SCREEN_H - TRACK_Y, PAGE);
    if (marked) encoder_frame(x + 1, TRACK_Y, FX_W - 2, SCREEN_H - TRACK_Y);
    char number[2] = {(char)('1' + i), 0};
    text(x + 12, 132, number, F_TRACK, marked ? WHITE : DISABLED, LEFT, 0);
    if (strcmp(text_of(S_FX_NAME + i), " ") == 0) return;        // not known yet
    text(x + 32, 132, used ? text_of(S_FX_NAME + i) : "No effect", F_TRACK,
         used && active ? WHITE : DISABLED, LEFT, 198);
    if (!used) {
        if (!marked) return;
        frame(x + 60, 166, 120, 34, OUTLINE);
        text(x + 120, 188, "PUSH TO ADD", F_LABEL, WHITE, CENTER, 110);
        return;
    }
    for (int k = 0; k < 2; k++)
        if (focused(2 * i + k)) box(x + 5 + k * 118, 142, 113, 126, FOCUS, ACCENT, 3, 1);
    int preset = x + 62, state = x + 180;
    if (is_set(S_FX_COUNT + i)) {
        for (int k = 0; k < 3; k++) {
            int y = 147 + k * 20;
            if (k == 1) fill(x + 9, y, 106, 19, active ? SELECT : DISABLED);
            text(x + 14, y + 14, text_of(S_FX_PRESET + 3 * i + k), F_SMALL,
                 k == 1 ? ON_SELECT : LABEL, LEFT, 97);
        }
        text(preset, 232, "PRESET", F_LABEL, focused(2 * i) ? WHITE : LABEL, CENTER, 0);
        const char *num = is_set(S_FX_NUMBER + i) ? text_of(S_FX_NUMBER + i) : "-";
        text(preset, 260, num, F_VALUE, WHITE, CENTER, 106);
    } else {
        text(preset, 180, "No presets", F_SMALL, DISABLED, CENTER, 0);
    }
    static const char *const states[] = {"ON", "OFF"};
    int on_now = strcmp(text_of(S_FX_ON + i), "0") != 0;
    for (int k = 0; k < 2; k++) {
        int now = k != on_now;
        tile(state - 46, 149 + k * 26, 92, 23, now ? SELECT : CELL_OFF);
        text(state, 165 + k * 26, states[k], F_LABEL, now ? ON_SELECT : MID, CENTER, 0);
    }
    text(state, 232, "EFFECT", F_LABEL, focused(2 * i + 1) ? WHITE : LABEL, CENTER, 0);
    text(state, 260, states[!on_now], F_VALUE, on_now ? WHITE : DISABLED, CENTER, 0);
}

#define FX_WAY_END 826                                           /* the position is right of it */
static void page_effects(void) {
    track_tiles(1);
    track_header();
    status();
    char whole[40];
    whole_position(whole);
    int n = text(492, 94, "EFFECTS", F_NUMBER, WHITE, LEFT, 0);
    if (strcmp(text_of(S_FX_ALL), "0") == 0) {
        box(502 + n, 76, 62, 20, NONE, ACCENT, 3, 1);
        text(533 + n, 91, "ALL OFF", F_LABEL, WHITE, CENTER, 0);
    }
    text(948, 94, whole, F_NUMBER, WHITE, RIGHT, 0);
    if (number_of(S_PLAYING)) icon(I_PLAY, 948 - width(F_NUMBER, whole) - 24, 76, PLAY);
    if (is_set(S_WAYS)) {
        int wx = (strcmp(text_of(S_FX_ALL), "0") == 0 ? 576 : 516) + n;
        way(wx, 91, FX_WAY_END, part_of(S_WAYS, 0), part_of(S_WAYS, 1));
    }
    if (is_set(S_FX_SLOT)) {
        for (int i = 0; i < FX_SLOTS; i++) effect_card(i);
    } else {
        fill(0, TRACK_Y, SCREEN_W - 2, SCREEN_H - TRACK_Y, PAGE);
        fill(SCREEN_W + 2, TRACK_Y, SCREEN_W - 2, SCREEN_H - TRACK_Y, PAGE);
        text(SCREEN_W / 2, 190, "This track has no effects.", F_VALUE_S, LABEL, CENTER, 0);
        encoder_frame(1, TRACK_Y, SCREEN_W - 2, SCREEN_H - TRACK_Y);
    }
}

// A list: of effects, instruments, keygroups or kits. F1-F8 are its tabs, the left screen has
// the lines and the right one tells about the line marked.
#define LIST_TABS 8
#define LIST_ROWS 7
#define LIST_ITEMS 6
static void list_tabs(const char *const tabs[LIST_TABS], int now) {
    s61_assert(tabs != NULL);
    for (int i = 0; i < LIST_TABS; i++) {
        if (i == now) {
            tile(i * COLUMN + 2, 2, 116, 30, SELECT);
            text(i * COLUMN + 60, 22, tabs[i], F_KEY, ON_SELECT, CENTER, 110);
        } else {
            key(i, tabs[i] ? tabs[i] : "");
        }
    }
}

static void list_header(const char *what) {
    s61_assert(what != NULL);
    for (int x = 0; x < CANVAS_W; x += 482) {
        fill(x, BODY_Y, 478, SCREEN_H - BODY_Y, PAGE);
        fill(x, BODY_Y, 478, 30, HEADER);
    }
    fill(0, BODY_Y, 4, 30, color_from(text_of(S_COLOR), DISABLED));
    int at = 14 + text(14, 57, text_of(S_NAME), F_VALUE_S, WHITE, LEFT, 180) + 12;
    text(at, 57, what, F_VALUE_S, LABEL, LEFT, 468 - at);
    int note = width(F_LABEL, text_of(S_FX_NOTE));
    if (note > 200) note = 200;
    text(944, 57, text_of(S_FX_NOTE), F_LABEL, DISABLED, RIGHT, 200);
    text(496, 57, text_of(S_FX_TITLE), F_VALUE_S, WHITE, LEFT, 436 - note);
}

static void list_rows(int framed_here) {
    for (int i = 0; i < LIST_ROWS; i++) {
        int y = 72 + i * 28, marked = i == number_of(S_FX_ROW);
        const char *name = text_of(S_FX_LIST + i);
        if (!name[0]) continue;
        if (marked) box(6, y, 458, 27, FOCUS, OUTLINE, 4, 1);
        if (marked && framed_here) encoder_frame(6, y, 458, 27);
        if (name[0] == '/')
            text(452, y + 19, ">", F_VALUE_S, marked ? WHITE : DISABLED, RIGHT, 0);
        text(20, y + 19, name[0] == '/' ? name + 1 : name, F_VALUE_S,
             marked ? WHITE : MID, LEFT, 420);
    }
    int top = 0, height = 0;
    if (sscanf(text_of(S_FX_BAR), "%d %d", &top, &height) == 2) {
        fill(470, 72, 3, 194, CELL_OFF);
        fill(470, 72 + clamp(top, 0, 190), 3, clamp(height, 4, 194), LABEL);
    }
}

static void list_items(int inside) {
    for (int i = 0; i < LIST_ITEMS; i++) {
        int y = 72 + i * 27, marked = i == number_of(S_FX_PICK);
        if (!is_set(S_FX_ITEM + i)) continue;
        if (marked) box(488, y, 456, 26, inside ? FOCUS : NONE, OUTLINE, 4, 1);
        if (marked && inside) encoder_frame(488, y, 456, 26);
        text(502, y + 18, text_of(S_FX_ITEM + i), F_VALUE_S, marked ? WHITE : LABEL, LEFT, 420);
    }
}

// What the encoder does here. nothing: there is no line to choose.
static void list_keys(const char *const keys[4][2], int nothing) {
    s61_assert(keys != NULL);
    hline(496, 240, 448, FOCUS);
    for (int k = 0; k < 4; k++) {
        if (!keys[k][0] || !keys[k][1] || (nothing && strcmp(keys[k][0], "LEFT") != 0)) continue;
        int x = 496 + k * 113, n = text(x, 260, keys[k][0], F_LABEL, MID, LEFT, 0);
        text(x + n + 6, 260, keys[k][1], F_LABEL, DISABLED, LEFT, 0);
    }
}

// Choosing an effect, one of its presets, or a rack.
#define RACK_GROUP 7
static void page_fxlist(void) {
    static const char *const groups[LIST_TABS] = {
        "DELAY/REVERB", "DYNAMICS", "EQ/FILTER", "HARMONIC",
        "MODULATION", "VOCAL/VINT.", "EXTERNAL", "RACKS",
    };
    int group = number_of(S_FX_GROUP), inside = number_of(S_FX_SIDE) == 1;
    int racks = group == RACK_GROUP;
    const char *kind = text_of(S_FX_KIND);
    int slot = number_of(S_FX_LIST_SLOT);
    const char *of_pad = strchr(text_of(S_FX_LIST_SLOT), ' ');
    char what[2 * SLOT_SIZE + 24], place[SLOT_SIZE + 8] = "";
    if (of_pad) {
        int keygroup = strncmp(of_pad, " KG", 3) == 0;
        snprintf(place, sizeof place, "%s%s  ", keygroup ? "" : "Pad", of_pad + keygroup);
    }
    snprintf(what, sizeof what, "%sAll four slots", place);
    if (!racks && within(slot, 1, FX_SLOTS)) {
        const char *fx = is_set(S_FX_NAME + slot - 1) ? text_of(S_FX_NAME + slot - 1)
                                                      : "No effect";
        snprintf(what, sizeof what, "%sSlot %d: %s", place, slot, fx);
    }
    list_tabs(groups, group);
    list_header(what);
    list_rows(racks || !inside);
    if (strcmp(kind, "rack") == 0) {
        for (int i = 0; i < FX_SLOTS; i++) {
            int y = 76 + i * 38, used = is_set(S_FX_ITEM + i);
            char number[2] = {(char)('1' + i), 0};
            tile(496, y, 448, 34, PANEL);
            text(510, y + 23, number, F_VALUE_S, DISABLED, LEFT, 0);
            text(534, y + 23, used ? text_of(S_FX_ITEM + i) : "No effect", F_VALUE_S,
                 used ? WHITE : DISABLED, LEFT, 400);
        }
    } else if (strcmp(kind, "presets") == 0) {
        list_items(inside);
        if (!is_set(S_FX_ITEM)) text(502, 90, "No presets", F_VALUE_S, DISABLED, LEFT, 0);
    } else {
        const char *hint = strcmp(kind, "folder") == 0 ? "A rack fills all four slots."
                         : strcmp(kind, "empty") == 0
                               ? "No effects of your own on this MPC's drives."
                               : "Takes the effect out of the slot.";
        text(502, 90, hint, F_VALUE_S, MID, LEFT, 440);
    }

    static const char *const keys[4][4][2] = {
        {{"TURN", "PICK"}, {"PUSH", "LOAD"}, {"RIGHT", "PRESETS"}, {"LEFT", "CANCEL"}},
        {{"TURN", "PICK"}, {"PUSH", "LOAD"}, {"LEFT", "BACK"}},
        {{"TURN", "PICK"}, {"PUSH", "OPEN"}, {"LEFT", "CANCEL"}},
        {{"TURN", "PICK"}, {"PUSH", "LOAD"}, {"LEFT", "FOLDERS"}},
    };
    static const char *const no_presets[4][2] = {
        {"TURN", "PICK"}, {"PUSH", "LOAD"}, {NULL, NULL}, {"LEFT", "CANCEL"},
    };
    int choose_presets = racks || inside || is_set(S_FX_ITEM);
    list_keys(choose_presets ? keys[2 * racks + inside] : no_presets, strcmp(kind, "empty") == 0);
}

// Choosing the instrument of a plugin track.
static void page_plugins(void) {
    static const char *const tabs[LIST_TABS] = {"SYNTHS", "DRUMSYNTH", "EXTERNAL"};
    static const char *const keys[3][4][2] = {
        {{"TURN", "PICK"}, {"PUSH", "LOAD"}, {"RIGHT", "PRESETS"}, {"LEFT", "CANCEL"}},
        {{"TURN", "PICK"}, {"PUSH", "LOAD"}, {"LEFT", "BACK"}},
        {{"TURN", "PICK"}, {"PUSH", "LOAD"}, {"LEFT", "CANCEL"}},
    };
    int inside = number_of(S_FX_SIDE) == 1;
    int presets = strcmp(text_of(S_FX_KIND), "presets") == 0;
    list_tabs(tabs, clamp(number_of(S_FX_GROUP), 0, 2));
    list_header(text_of(S_FX_LIST_SLOT));
    list_rows(!inside);
    if (presets) {
        list_items(inside);
    } else if (strcmp(text_of(S_FX_KIND), "plain") == 0) {
        text(502, 90, "Starts with its first preset.", F_VALUE_S, MID, LEFT, 440);
        text(502, 114, "Knob 1 on the Track page picks another.", F_VALUE_S, MID, LEFT, 440);
    } else {
        const char *msg = number_of(S_FX_GROUP) == 2
                        ? "No instruments of your own on this MPC's drives."
                        : "None on this MPC.";
        text(502, 90, msg, F_VALUE_S, MID, LEFT, 440);
    }
    list_keys(keys[inside ? 1 : presets ? 0 : 2], !is_set(S_FX_LIST));
}

// Choosing the keygroup of a keygroup track, or the kit of a drum track.
static void page_keygroups(void) {
    static const char *const tabs[LIST_TABS] = {"EXPANSIONS", "MY FILES", "DRIVES"};
    static const char *const nothing[2][3] = {
        {"No expansions with keygroups on this MPC's drives.",
         "No keygroups in MPC Documents.", "No drives found."},
        {"No expansions with kits on this MPC's drives.",
         "No kits in MPC Documents.", "No drives found."},
    };
    int kits = page_is("kits");
    const char *kind = text_of(S_FX_KIND), *hint = NULL;
    int tab = clamp(number_of(S_FX_GROUP), 0, 2);
    int inside = number_of(S_FX_SIDE) == 1;
    int file = strcmp(kind, kits ? "kit" : "keygroup") == 0;
    list_tabs(tabs, tab);
    list_header(text_of(S_FX_LIST_SLOT));
    list_rows(1);
    if (file) {
        static const char *const field_names[] = {"SAMPLES", "SIZE"};
        for (int i = 0; i < 2; i++) {
            text(502, 94 + i * 26, field_names[i], F_LABEL, LABEL, LEFT, 0);
            text(620, 94 + i * 26, text_of(S_FX_ITEM + i), F_VALUE_S, WHITE, LEFT, 310);
        }
        text(502, 156, "Your notes, volume, pan, sends and effects stay.",
             F_VALUE_S, MID, LEFT, 440);
    } else if (strcmp(kind, "folder") == 0) {
        list_items(0);
    } else {
        hint = strcmp(kind, "closed") == 0 ? "Push to look inside."
             : strcmp(kind, "wait") == 0 ? (kits ? "Looking for kits..."
                                                 : "Looking for keygroups...")
             : strcmp(kind, "bare") == 0 ? (kits ? "No kits in this folder."
                                                 : "No keygroups in this folder.")
             : nothing[kits][tab];
        text(502, 90, hint, F_VALUE_S, MID, LEFT, 440);
    }
    const char *back_label = !inside ? "CANCEL" : tab == 2 ? "BACK" : "FOLDERS";
    const char *const keys[4][2] = {
        {"TURN", "PICK"}, {"PUSH", file ? "LOAD" : "OPEN"}, {"LEFT", back_label},
    };
    list_keys(keys, !is_set(S_FX_LIST));
}

// A track in the list of tracks: "rrggbb", a letter for its type, m s a c for muted, soloed,
// armed and playing a clip, then "|number  name".
static int track_row(const char *row, int y, int marked) {
    s61_assert(row != NULL);
    static const char *const types[] = {
        "DDRUM", "KKEYGROUP", "PPLUGIN", "AAUDIO", "MMIDI", "VCV",
    };
    const char *name = strchr(row, '|');
    if (!name || name - row < 7) return 0;
    char flags[SLOT_SIZE];
    snprintf(flags, sizeof flags, "%.*s", (int)(name - row - 7), row + 7);
    fill(12, y + 4, 4, 19, color_from(row, DISABLED));
    text(24, y + 19, name + 1, F_VALUE_S, marked ? WHITE : MID, LEFT, 244);
    for (int i = 0; i < 6; i++)
        if (types[i][0] == row[6]) text(276, y + 18, types[i] + 1, F_LABEL, LABEL, LEFT, 66);
    if (strchr(flags, 'm')) {
        fill(344, y + 5, 16, 17, MUTE);
        text(352, y + 18, "M", F_LABEL, BLACK, CENTER, 0);
    }
    if (strchr(flags, 's')) {
        fill(363, y + 5, 16, 17, SOLO);
        text(371, y + 18, "S", F_LABEL, BLACK, CENTER, 0);
    }
    if (strchr(flags, 'a')) icon(I_DOT, 384, y + 8, ACCENT);
    if (strchr(flags, 'c')) text(399, y + 18, "CLIP", F_LABEL, QUEUE, LEFT, 0);
    return 1;
}

// A name, letter by letter: what it is so far, and the rows of letters with the encoder frame.
#define LETTER_W 17
#define LETTER_Y 116
#define LETTER_H 38
static void page_letters(void) {
    for (int i = 0; i < COLUMNS; i++) key(i, text_of(S_BUTTON + i));
    for (int x = 0; x < CANVAS_W; x += 482) {
        fill(x, BODY_Y, 478, SCREEN_H - BODY_Y, PAGE);
        fill(x, BODY_Y, 478, 30, HEADER);
    }
    fill(0, BODY_Y, 4, 30, color_from(text_of(S_COLOR), DISABLED));
    text(14, 57, text_of(S_TITLE), F_VALUE_S, LABEL, LEFT, 440);
    box(8, 72, 456, 34, FOCUS, OUTLINE, 4, 1);
    int end = 18 + text(18, 97, text_of(S_OPTION), F_TRACK, WHITE, LEFT, 432);
    fill(end + 2, 78, 2, 22, ACCENT);
    for (int row = 0; row < 3; row++) {
        const char *letters = text_of(S_CHOICE + row);
        int here = is_set(S_CHOICE_NOW) && row == number_of(S_CHOICE_NOW);
        int y = LETTER_Y + row * LETTER_H;
        for (int i = 0; letters[i]; i++) {
            char letter[2] = {letters[i], 0};
            int x = 15 + i * LETTER_W, marked = here && i == number_of(S_CHOICE_PICK);
            if (marked) {
                box(x - 3, y, LETTER_W + 6, 32, SELECT, NONE, 4, 0);
                encoder_frame(x - 3, y, LETTER_W + 6, 32);
            }
            int fg = marked ? ON_SELECT : here ? WHITE : DISABLED;
            text(x + LETTER_W / 2, y + 23, letter, F_VALUE, fg, CENTER, 0);
        }
    }
    text(496, 57, text_of(S_NAME), F_VALUE_S, WHITE, LEFT, 300);
    text(944, 57, text_of(S_POPUP), F_VALUE_S, LABEL, RIGHT, 130);
    static const char *const jobs[][2] = {
        {"TURN", "Pick a letter"}, {"PUSH", "Add it to the name"},
        {"LEFT", "Delete the last one"}, {"RIGHT", "Add a space"},
        {"UP, DOWN", "Capitals, small letters, numbers"},
    };
    for (int i = 0; i < 5; i++) {
        text(502, 92 + i * 26, jobs[i][0], F_LABEL, MID, LEFT, 80);
        text(576, 92 + i * 26, jobs[i][1], F_VALUE_S, WHITE, LEFT, 368);
    }
    hline(496, 240, 448, FOCUS);
    text(496, 260, text_of(S_HINT), F_VALUE_S, MID, LEFT, 448);
}

// Choosing the type of a track, whether to remove it, or a clip tool: the choices on the left,
// what the marked one does on the right.
static void page_question(void) {
    for (int x = 0; x < CANVAS_W; x += 482) {
        fill(x, BODY_Y, 478, SCREEN_H - BODY_Y, PAGE);
        fill(x, BODY_Y, 478, 30, HEADER);
    }
    fill(0, BODY_Y, 4, 30, color_from(text_of(S_COLOR), DISABLED));
    int at = 14 + text(14, 57, text_of(S_NAME), F_VALUE_S, WHITE, LEFT, 180) + 12;
    text(at, 57, text_of(S_TITLE), F_VALUE_S, LABEL, LEFT, 468 - at);
    for (int i = 0; i < LIST_ROWS; i++) {
        int y = 72 + i * 28, marked = i == number_of(S_CHOICE_PICK);
        if (!is_set(S_CHOICE + i)) continue;
        if (marked) {
            box(6, y, 458, 27, FOCUS, OUTLINE, 4, 1);
            encoder_frame(6, y, 458, 27);
        }
        if (page_is("tracks") && track_row(text_of(S_CHOICE + i), y, marked)) {
            if (is_set(S_CHOICE_NOW) && i == number_of(S_CHOICE_NOW))
                text(458, y + 18, "NOW", F_LABEL, WHITE, RIGHT, 0);
            continue;
        }
        text(20, y + 19, text_of(S_CHOICE + i), F_VALUE_S, marked ? WHITE : MID, LEFT, 380);
        if (is_set(S_CHOICE_NOW) && i == number_of(S_CHOICE_NOW))
            text(452, y + 19, "NOW", F_LABEL, LABEL, RIGHT, 0);
    }
    text(496, 57, text_of(S_POPUP), F_VALUE_S, WHITE, LEFT, 440);
    int y = 94;
    for (int i = 0; i < 2; i++) {
        if (!is_set(S_OPTION + i)) continue;
        text(502, y, text_of(S_OPTION + i), F_LABEL, LABEL, LEFT, 100);
        text(570, y, text_of(S_OPTION_VALUE + i), F_VALUE_S, WHITE, LEFT, 374);
        y += 26;
    }
    if (y > 94) y += 10;
    for (int i = 0; i < 2; i++, y += 24)
        text(502, y, text_of(S_HINT + i), F_VALUE_S, MID, LEFT, 440);
    // A track has the frame, not one of the last lines.
    const int can_rename = page_is("tracks") && is_set(S_OPTION);
    const char *const keys[4][2] = {
        {"TURN", "PICK"}, {"PUSH", text_of(S_BUTTON)},
        {"LEFT", page_is("tools") ? "BACK" : "CANCEL"},
        {can_rename ? "RIGHT" : NULL, "NAME"},
    };
    if (is_set(S_BUTTON)) list_keys(keys, 0);                    // none while the track changes
}

// The notes of a clip as in the MPC's Grid View, or one parameter's automation.
#define ROLL_X 64
#define ROLL_W 896
#define ROLL_Y 74
#define ROLL_H 130
#define ROLL_SLOTS 24
#define ROLL_RULER_Y 60
static int six_bits(const char *p) {
    s61_assert(p != NULL);
    return clamp(p[0] - '0', 0, 63);
}
static int twelve_bits(const char *p) {
    s61_assert(p != NULL);
    return six_bits(p) * 64 + six_bits(p + 1);
}

static void roll_rows(int low, int rows, int h, int pads, int bottom) {
    s61_assert(rows >= 1);
    s61_assert(h >= 1);
    static const char *const naturals = "C D EF G A B";
    for (int i = 0; i < rows; i++) {
        int n = low + i, y = bottom - (i + 1) * h, tone = n % 12;
        int black = !pads && naturals[tone] == ' ';
        char name[16] = "";
        fill(ROLL_X, y, ROLL_W, h, black || (pads && n / 4 % 2) ? HEADER : PAGE);
        if (h > 4 && (pads || tone == 0 || tone == 5)) hline(ROLL_X, y + h - 1, ROLL_W, BLACK);
        if (!pads)
            fill(ROLL_X - 18, y, 16, h - (h > 4 || tone == 4 || tone == 11),
                 black ? KEY_EDGE : MID);
        if (pads && (h > 9 || n % 4 == 0))
            snprintf(name, sizeof name, "%c%02d", 'A' + n / 16 % 8, n % 16 + 1);
        if (!pads && (tone == 0 || (h > 9 && !black && tone != 4 && tone != 11)))
            snprintf(name, sizeof name, "%c%d", naturals[tone], n / 12 - 2);
        if (name[0])
            text(ROLL_X - (pads ? 8 : 24), y + h / 2 + 4, name, F_SMALL,
                 tone == 0 && !pads ? WHITE : LABEL, RIGHT, 0);
    }
}

static void roll_notes(int rows, int h, int bottom, int frame_color) {
    s61_assert(rows >= 1);
    s61_assert(h >= 1);
    for (int marked = 0; marked < 2; marked++)                       // the marked ones on top
        for (int i = 0; i < ROLL_SLOTS; i++)
            for (const char *p = text_of(S_ROLL_ITEM + i); strlen(p) >= 6; p += 6) {
                int x = ROLL_X + twelve_bits(p), w = twelve_bits(p + 2);
                int row = six_bits(p + 4), v = six_bits(p + 5);
                if (v / 32 != marked || row >= rows) continue;
                int y = bottom - (row + 1) * h, color = velocity_color(v % 32 * 127 / 31);
                w = clamp(w - 1, 3, ROLL_X + ROLL_W - x);
                if (marked && h > 6 && w > 6) box(x, y, w, h - 1, color, frame_color, 0, 2);
                else fill(x, y, w, h > 4 ? h - 1 : h, marked ? frame_color : color);
            }
}

static void roll_line(int bottom, int end, int frame_color) {
    int from = -1, was = 0;
    for (int half = 0; half < 3; half++) {
        static const char *const marks[] = {"0", "50", "100"};
        int y = bottom - half * (ROLL_H - 8) / 2 - 4;
        hline(ROLL_X, y, ROLL_W, PANEL);
        text(ROLL_X - 8, y + (half == 2 ? 9 : 4), marks[half], F_SMALL, DISABLED, RIGHT, 0);
    }
    for (int i = 0; i < ROLL_SLOTS; i++)
        for (const char *p = text_of(S_ROLL_ITEM + i); strlen(p) >= 5; p += 5) {
            int x = twelve_bits(p);
            int y = bottom - 4 - clamp(twelve_bits(p + 2), 0, 1000) * (ROLL_H - 8) / 1000;
            int kind = six_bits(p + 4);
            if (from >= 0) {
                fill(ROLL_X + from, was, x - from + 1, 2, ACCENT);
                fill(ROLL_X + x, was < y ? was : y, 2, abs(was - y) + 2, ACCENT);
            }
            from = x;
            was = y;
            if (kind == 0) fill(ROLL_X + x - 2, y - 2, 6, 6, VELOCITY_LOW);
            if (kind == 1) box(ROLL_X + x - 4, y - 4, 10, 10, ACCENT, frame_color, 2, 2);
        }
    if (from >= 0 && end > from) fill(ROLL_X + from, was, end - from, 2, ACCENT);
}

static void page_notes(void) {
    for (int i = 0; i < COLUMNS; i++) {
        const char *caption = text_of(S_BUTTON + i);
        if (caption[0] && strchr(text_of(S_ROLL_MARK), '0' + i)) {
            tile(i * COLUMN + 2, 2, 116, 30, SELECT);
            text(i * COLUMN + 60, 22, caption, F_KEY, ON_SELECT, CENTER, 108);
        } else {
            key(i, caption);
        }
    }
    fill(0, BODY_Y, CANVAS_W, ROLL_RULER_Y - BODY_Y, PANEL);
    fill(0, BODY_Y, 4, ROLL_RULER_Y - BODY_Y, color_from(text_of(S_COLOR), DISABLED));
    int at = 14 + text(14, 54, text_of(S_NAME), F_VALUE_S, WHITE, LEFT, 200) + 12;
    text(at, 54, text_of(S_ROLL_CLIP), F_VALUE_S, LABEL, LEFT, 470 - at);
    if (!is_set(S_MESSAGE))
        text(496, 54, text_of(S_ROLL_INFO), F_VALUE_S, WHITE, LEFT,
             clamp(status_tags(status_place(), 0) - 500, 1, 440));
    status();

    fill(0, ROLL_RULER_Y, CANVAS_W, KNOB_Y - ROLL_RULER_Y, HEADER);
    int low = 0, rows = 0, beats = 0, bars = 0, first = 0, end = 0, kind = 0;
    if (sscanf(text_of(S_ROLL_VIEW), "%d %d %d %d %d %d %d",
               &low, &rows, &beats, &bars, &first, &end, &kind) != 7) {
        for (int k = 0; k < 2; k++)
            text(SCREEN_W / 2 + k * SCREEN_W, 140, text_of(S_HINT + k),
                 F_VALUE_S, MID, CENTER, 460);
        knobs();
        return;
    }
    rows = clamp(rows, 1, 43);
    beats = clamp(beats, 1, 32);
    bars = clamp(bars, 1, 16);
    end = clamp(end, 0, ROLL_W);
    int h = ROLL_H / rows, bottom = ROLL_Y + rows * h;
    if (kind == 2) bottom = ROLL_Y + ROLL_H;
    else roll_rows(clamp(low, 0, 127), rows, h, kind == 1, bottom);
    for (int i = 0; i <= bars * beats; i++) {
        int x = ROLL_X + i * ROLL_W / (bars * beats), bar = i % beats == 0;
        if (i == bars * beats) break;
        if (!bar && bars > 4) continue;
        int line_y = bar ? ROLL_RULER_Y : ROLL_Y;
        vline(x, line_y, bottom - line_y, bar ? DISABLED : FOCUS);
        char name[32];
        snprintf(name, sizeof name, bar ? "%d" : "%d.%d", first + i / beats, i % beats + 1);
        if (bar || bars < 3)
            text(x + 5, ROLL_RULER_Y + 11, name, F_SMALL, bar ? WHITE : DISABLED, LEFT, 0);
    }
    int frame_color = is_set(S_ENCODER) ? WHITE : DISABLED;
    if (kind == 2) roll_line(bottom, end, frame_color);
    else roll_notes(rows, h, bottom, frame_color);
    if (end < ROLL_W) {                                                // behind the clip's end
        for (int y = ROLL_RULER_Y; y < bottom; y += 4)
            hline(ROLL_X + end, y, ROLL_W - end, BLACK);
        vline(ROLL_X + end, ROLL_RULER_Y, bottom - ROLL_RULER_Y, SELECT);
    }
    int x, w;
    if (sscanf(text_of(S_ROLL_PLACE), "%d %d", &x, &w) == 2)
        box(ROLL_X + clamp(x, 0, ROLL_W - 4), ROLL_RULER_Y, clamp(w, 4, ROLL_W),
            bottom - ROLL_RULER_Y, NONE, frame_color, 2, 1);
    if (is_set(S_ROLL_HEAD))
        vline(ROLL_X + clamp(number_of(S_ROLL_HEAD), 0, ROLL_W - 1), ROLL_RULER_Y,
              bottom - ROLL_RULER_Y, PLAYHEAD);
    knobs();
}

// While Shift is held: what the buttons do then.
static void page_legend(void) {
    for (int i = 0; i < COLUMNS; i++) key(i, text_of(S_BUTTON + i));
    for (int x = 0; x < CANVAS_W; x += 482) fill(x, BODY_Y, 478, SCREEN_H - BODY_Y, PAGE);
    for (int i = 0; i < LEGEND_ROWS * LEGEND_COLUMNS; i++) {
        const char *entry = text_of(S_LEGEND + i), *job = strchr(entry, '|');
        if (!job) continue;
        char button[SLOT_SIZE];
        snprintf(button, sizeof button, "%.*s", (int)(job - entry), entry);
        int x = i / LEGEND_ROWS * 240 + 8, y = LEGEND_Y + i % LEGEND_ROWS * LEGEND_H;
        int end = x + 230;
        tile(x, y, 74, 21, FOCUS);
        text(x + 37, y + 15, button, F_LABEL, WHITE, CENTER, 70);
        const char *shifted = strchr(++job, '|');       // its job without Shift comes before that
        if (shifted) {
            char plain[SLOT_SIZE];
            snprintf(plain, sizeof plain, "%.*s", (int)(shifted - job), job);
            int from = x + 88 + text(x + 82, y + 15, plain, F_LABEL, LABEL, LEFT, 90);
            int f = width(F_VALUE_S, shifted + 1) <= end - from ? F_VALUE_S : F_NAME;
            text(from, y + 16, shifted + 1, f, WHITE, LEFT, end - from);
        } else {
            text(x + 82, y + 16, job, F_VALUE_S, MID, LEFT, end - x - 82);
        }
    }
}

// The arrangement: what each track plays, the song as a timeline with a lane for each track, and
// whether clips play over it.
#define SOURCE_Y 36
#define RULER_Y 57
#define LANES_Y 76
#define LANE_H 11
#define LANES_END (LANES_Y + COLUMNS * LANE_H)
#define SONG_Y 168                                               /* the line under the timeline */
#define PART_W 6
static void song_source(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    const char *source = text_of(S_SONG_SOURCE + i);
    int x = i * COLUMN + 1;
    if (!is_set(S_TRACK_NAME + i) || !source[0]) return;
    if (source[0] == 'c' || source[0] == 'q') {
        int plays = source[0] == 'c';
        if (plays) fill(x, SOURCE_Y, 118, 17, QUEUE);
        else box(x, SOURCE_Y, 118, 17, NONE, QUEUE, 0, 1);
        text(x + 6, SOURCE_Y + 13, "CLIP", F_LABEL, plays ? BLACK : QUEUE, LEFT, 0);
        text(x + 34, SOURCE_Y + 13, source + 1, F_SMALL, plays ? BLACK : QUEUE, LEFT, 80);
    } else {
        int plays = source[0] == 'a';
        if (plays) fill(x, SOURCE_Y, 118, 17, PAGE);
        else box(x, SOURCE_Y, 118, 17, NONE, QUEUE, 0, 1);
        text(x + 6, SOURCE_Y + 13, plays ? "ARRANGEMENT" : "STOPPED",
             F_LABEL, plays ? LABEL : QUEUE, LEFT, 0);
    }
}

static int two_places(int slot, int *from, int *to) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(from != NULL);
    s61_assert(to != NULL);
    return sscanf(text_of(slot), "%d %d", from, to) == 2;
}

static int song_head(void) {
    return is_set(S_SONG_HEAD) ? clamp(number_of(S_SONG_HEAD), 0, CANVAS_W - 1) : -1;
}

static void song_line(void) {
    int first = 1, count = 0, length = 0, from, to;
    fill(0, RULER_Y, CANVAS_W, LANES_Y - RULER_Y - 1, HEADER);
    fill(0, LANES_Y, CANVAS_W, LANES_END - LANES_Y, BLACK);
    sscanf(text_of(S_SONG_VIEW), "%d %d %d", &first, &count, &length);
    if (count < 1 || count > 9999) return;
    first = clamp(first, 1, 99999);
    int end = clamp(length - first + 1, 0, count) * CANVAS_W / count;
    for (int i = 0; i < COLUMNS; i++) {
        int y = LANES_Y + i * LANE_H;
        if (!is_set(S_TRACK_NAME + i)) continue;
        fill(0, y, end, LANE_H - 1, flag(i, 'c') ? FOCUS : PAGE);
        const char *parts = text_of(S_SONG_PARTS + i);
        int color = flag(i, 'm') || flag(i, 'q') ? DISABLED : ink(track_color(i));
        for (int k = 0; parts[k] && k < CANVAS_W / PART_W / 4; k++) {
            int c = parts[k];
            int digit = c >= '0' && c <= '9' ? c - '0'
                      : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0;
            for (int bit = 0; bit < 4; bit++)
                if (digit & 8 >> bit)
                    fill((4 * k + bit) * PART_W, y + 1, PART_W, LANE_H - 3, color);
        }
    }
    int step = 1;                                                // bars between two numbers
    while (step * CANVAS_W / count < 44) step *= 2;
    for (int bar = first; bar <= first + count; bar++) {
        if ((bar - 1) % step && CANVAS_W / count < 6) continue;
        int x = (bar - first) * CANVAS_W / count, numbered = (bar - 1) % step == 0;
        vline(x, numbered ? RULER_Y + 5 : RULER_Y + 14, numbered ? 13 : 4, OUTLINE);
        if (numbered) vline(x, LANES_Y, LANES_END - LANES_Y, CELL_OFF);
        char number[12];
        snprintf(number, sizeof number, "%d", bar);
        if (numbered)
            text(x + 4, RULER_Y + 16, number, F_LABEL, bar > length ? OUTLINE : MID, LEFT, 0);
    }
    if (two_places(S_SONG_PUNCH, &from, &to) && to > from) {
        for (int i = 0; i < COLUMNS; i++)
            fill(from, LANES_Y + (i + 1) * LANE_H - 1, to - from, 1, ACCENT);
        fill(from, RULER_Y + 15, to - from, 3, ACCENT);
    }
    if (two_places(S_SONG_LOOP, &from, &to) && to > from) {
        int color = number_of(S_LOOP) ? STEP_ON : DISABLED;
        fill(from, RULER_Y, to - from, 4, color);
        vline(from, RULER_Y, LANES_END - RULER_Y, color);
        vline(to - 1, RULER_Y, LANES_END - RULER_Y, color);
    }
}

static void page_arrange(void) {
    int away = number_of(S_SONG_AWAY);
    track_tiles(1);
    for (int i = 0; i < COLUMNS; i++) song_source(i);
    song_line();
    if (away <= 0) encoder_frame(0, RULER_Y - 2, CANVAS_W, LANES_END - RULER_Y + 3);
    int head = song_head();
    if (head >= 0) {
        fill(head - 3, RULER_Y + 5, 8, 6, PLAYHEAD);
        fill(head, RULER_Y, 2, LANES_END - RULER_Y, PLAYHEAD);
    }

    fill(0, SONG_Y, CANVAS_W, KNOB_Y - 2 - SONG_Y, HEADER);
    tile(6, SONG_Y + 4, 84, 28, SELECT);
    text(48, SONG_Y + 23, "ARRANGE", F_KEY, ON_SELECT, CENTER, 0);
    frame(94, SONG_Y + 4, 84, 28, OUTLINE);
    text(136, SONG_Y + 23, "CLIPS", F_KEY, LABEL, CENTER, 0);
    if (away > 0) {
        char value[48];
        snprintf(value, sizeof value,
                 away == 1 ? "1 track does not play the arrangement"
                           : "%d tracks do not play the arrangement", away);
        text(192, SONG_Y + 14, value, F_LABEL, QUEUE, LEFT, 274);
        text(192, SONG_Y + 30, "PUSH: ALL BACK TO THE ARRANGEMENT", F_LABEL, WHITE, LEFT, 274);
        encoder_frame(184, SONG_Y + 1, 290, 34);
    } else if (is_set(S_ENCODER)) {
        static const char *const how[] = {"TURN", "PUSH"};
        for (int k = 0; k < 2; k++) {
            text(196, SONG_Y + 14 + k * 16, how[k], F_LABEL, LABEL, LEFT, 0);
            text(236, SONG_Y + 14 + k * 16, text_of(S_JOB + k), F_LABEL, WHITE, LEFT, 200);
        }
    }
    char part[3][12], value[40];
    split_position(part);
    snprintf(value, sizeof value, "%.11s: %.11s: %.11s", part[0], part[1], part[2]);
    if (number_of(S_PLAYING)) icon(I_PLAY, 490, SONG_Y + 10, PLAY);
    text(514, SONG_Y + 26, value, F_NUMBER, WHITE, LEFT, 140);
    status();
    knobs();
}

#include "sound_pages.h"

// ---- the sequences and the song
static void mark(int x, int y, int w, int h);
static const int hues[8] = {
    0x5B8DEF, 0xE8734A, 0x9B6BE0, 0x3FB6A8, 0xD9619B, 0xB8A13C, 0x6FA8C9, 0xB07A52,
};
enum {
    PLAYS_FACE = 0x0E3A1C,
    RECORDS_FACE = 0x3A1018,
    HERE_FACE = 0x30323E,
    VOID_FACE = 0x0A0A0A,
};
#define OTHER_Y 117                                              /* the small row */
#define SAY_Y 142                                                /* and the line under it */
#define STEPS_Y 58
#define STEPS_H 54

typedef struct {
    int number, sequence, repeats, pass;
    char letters[8], bars[8], tempo[12];
} Place;
static int has(const Place *place, char letter) {
    s61_assert(place != NULL);
    return strchr(place->letters, letter) != NULL;
}
static int color_of(const Place *place) {
    s61_assert(place != NULL);
    return hues[(place->sequence - 1) & 7];
}
static int read_place(int slot, int is_step, Place *place) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(place != NULL);
    memset(place, 0, sizeof *place);
    if (is_step)
        return sscanf(text_of(slot), "%d %d %d %7s %d", &place->number, &place->sequence,
                      &place->repeats, place->letters, &place->pass) >= 4;
    if (sscanf(text_of(slot), "%d %7s %7s %11s", &place->number, place->letters,
               place->bars, place->tempo) < 2)
        return 0;
    place->sequence = place->number;
    return place->number > 0;
}
static void sequence_name(int x, int y, const Place *place, int color, int max) {
    s61_assert(place != NULL);
    if (place->sequence >= 1 && place->sequence <= SONG_NAME && max > 0)
        draw_name(&active_state->names[place->sequence - 1], x, y, color, max);
}
// The number in front of a name goes if that shows all of the name: "Sequence 02", not "2 Seq...".
static int number_before(int x, int y, const Place *place, int number, int color, int end) {
    s61_assert(place != NULL);
    char t[12];
    snprintf(t, sizeof t, "%d", number);
    int from = x + 6 + width(F_NAME, t);
    int w = place->sequence >= 1 && place->sequence <= SONG_NAME
          ? active_state->names[place->sequence - 1].w : 0;
    if (w > end - from && w <= end - x) return x;
    text(x, y, t, F_NAME, color, LEFT, 0);
    return from;
}
static void through(int x, int y, int h, int color) {
    fill(x, y, 118, h, HEADER);
    fill(x, y, 118 * clamp(number_of(S_SEQ_PROGRESS), 0, 1000) / 1000, h, color);
}

static void sequence_card(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    Place s;
    int x = i * COLUMN + 1;
    char t[40];
    if (!read_place(S_SEQ_CARD + i, 0, &s)) return;
    int used = has(&s, 'u'), here = has(&s, 'c');
    int plays = has(&s, 'p'), records = has(&s, 'r');
    int face = records ? RECORDS_FACE : plays ? PLAYS_FACE : here ? HERE_FACE
             : used ? PANEL : HEADER;
    fill(x, 0, 118, 112, face);
    if (used) fill(x, 0, 118, 4, color_of(&s));
    snprintf(t, sizeof t, "%d", s.number);
    text(x + 8, 26, t, F_VALUE, used || here ? WHITE : LABEL, LEFT, 0);
    if (plays || records) icon(records ? I_DOT : I_PLAY, x + 98, 14, records ? ACCENT : PLAY);
    if (has(&s, 'n')) {
        box(x + 68, 10, 46, 18, QUEUE, NONE, 3, 1);
        text(x + 91, 24, "NEXT", F_LABEL, BLACK, CENTER, 0);
    }
    if (used) {
        sequence_name(x + 8, 54, &s, WHITE, 106);
        if (atoi(s.bars) > 0) {
            snprintf(t, sizeof t, atoi(s.bars) == 1 ? "%d bar" : "%d bars", atoi(s.bars));
            text(x + 8, 78, t, F_VALUE_S, MID, LEFT, 0);
        }
        if (atoi(s.tempo) > 0) text(x + 8, 98, s.tempo, F_VALUE_S, LABEL, LEFT, 0);
    } else if (here) {
        text(x + 8, 54, "New", F_VALUE_S, WHITE, LEFT, 0);
        text(x + 8, 78, "Rec, Play", F_VALUE_S, MID, LEFT, 0);
    } else {
        text(x + 59, 62, "+", F_NUMBER, OUTLINE, CENTER, 0);
    }
    if (plays) through(x, 108, 4, records ? ACCENT : PLAY);
    if (has(&s, 'f')) encoder_frame(x - 1, 0, COLUMN, 113);
}

static void other_sequence(int i) {
    s61_assert(i >= 0);
    s61_assert(i < COLUMNS);
    Place s;
    int x = i * COLUMN + 1;
    if (!read_place(S_SEQ_OTHER + i, 0, &s)) return;
    int used = has(&s, 'u'), next = has(&s, 'n');
    int face = has(&s, 'p') ? PLAYS_FACE : has(&s, 'c') ? HERE_FACE : used ? PANEL : HEADER;
    fill(x, OTHER_Y, 118, 22, face);
    if (used) fill(x, OTHER_Y, 3, 22, next ? QUEUE : color_of(&s));
    int end = x + (has(&s, 'p') ? 102 : 114);
    int num_col = next ? QUEUE : used ? LABEL : DISABLED;
    int from = number_before(x + 8, OTHER_Y + 16, &s, s.number, num_col, used ? end : x + 8);
    if (used) sequence_name(from, OTHER_Y + 16, &s, MID, end - from);
    if (has(&s, 'p')) icon(I_PLAY, x + 104, OTHER_Y + 5, PLAY);
}

static void half_as_bright(int height) {
    const Rect c = active_state->clip;
    s61_assert(height >= 0);
    s61_assert(height <= SCREEN_H);
    for (int y = c.y0; y < height && y < c.y1; y++)
        for (int x = c.x0; x < c.x1; x++)
            active_state->canvas[y][x] = active_state->canvas[y][x] >> 1 & 0x7F7F7F;
}

// The line above the knobs: which of the two pages this is, the encoder's jobs, and MPC state.
static void sequence_band(int song) {
    static const struct { const char *name; int x, w; } tabs[] = {
        {"SEQUENCES", 6, 98}, {"SONG", 108, 70},
    };
    static const char *const how[] = {"TURN", "PUSH"};
    char part[3][12], value[40];
    fill(0, SONG_Y, CANVAS_W, KNOB_Y - 2 - SONG_Y, HEADER);
    for (int i = 0; i < 2; i++) {
        if (i == song) tile(tabs[i].x, SONG_Y + 4, tabs[i].w, 28, SELECT);
        else frame(tabs[i].x, SONG_Y + 4, tabs[i].w, 28, OUTLINE);
        text(tabs[i].x + tabs[i].w / 2, SONG_Y + 23, tabs[i].name, F_KEY,
             i == song ? ON_SELECT : LABEL, CENTER, 0);
    }
    for (int k = 0; k < 2 && is_set(S_ENCODER); k++) {
        if (!is_set(S_JOB + k)) continue;
        int y = SONG_Y + (is_set(S_JOB) ? 14 + k * 16 : 22);
        text(194, y, how[k], F_LABEL, LABEL, LEFT, 0);
        text(234, y, text_of(S_JOB + k), F_LABEL, WHITE, LEFT, 236);
    }
    // Frame only once the pushed job is named; else it frames a row still holding its old value.
    if (is_set(S_SEQ_AWAY) && is_set(S_JOB + 1)) encoder_frame(188, SONG_Y + 1, 286, 34);
    split_position(part);
    snprintf(value, sizeof value, "%.11s: %.11s: %.11s", part[0], part[1], part[2]);
    if (number_of(S_PLAYING)) icon(I_PLAY, 490, SONG_Y + 10, PLAY);
    text(514, SONG_Y + 26, value, F_NUMBER, WHITE, LEFT, 140);
    status();
}

static void page_sequences(void) {
    for (int i = 0; i < COLUMNS; i++) {
        sequence_card(i);
        other_sequence(i);
    }
    if (is_set(S_SEQ_AWAY)) half_as_bright(SAY_Y);
    for (int k = 0; k < 2; k++) {
        const char *say = text_of(S_SEQ_SAY + k);
        int x = k ? 490 : 8, dot = say[0] == '*';
        if (dot) icon(I_DOT, x, SAY_Y + 7, ACCENT);
        int fg = k ? MID : is_set(S_SEQ_AWAY) ? QUEUE : WHITE;
        text(x + 16 * dot, SAY_Y + 18, say + dot, F_VALUE_S, fg, LEFT, 462 - 16 * dot);
    }
    sequence_band(0);
    knobs();
}

static void song_step(int i) {
    s61_assert(i >= 0);
    s61_assert(i < 2 * COLUMNS);
    Place s;
    int x = i % COLUMNS * COLUMN + 1, y = STEPS_Y + i / COLUMNS * STEPS_H, framed_here;
    char t[40];
    if (!read_place(S_SEQ_STEP + i, 1, &s)) {
        fill(x, y, 118, 50, VOID_FACE);
        return;
    }
    framed_here = has(&s, 'f');
    if (has(&s, 'e')) {
        fill(x, y, 118, 50, HEADER);
        text(x + 59, y + 30, "END OF SONG", F_LABEL, LABEL, CENTER, 0);
        if (framed_here) encoder_frame(x - 1, y - 1, COLUMN, 52);
        return;
    }
    int plays = has(&s, 'p');
    fill(x, y, 118, 50, plays ? PLAYS_FACE : PANEL);
    fill(x, y, 4, 50, color_of(&s));
    snprintf(t, sizeof t, "%d", s.number);
    text(x + 11, y + 17, t, F_LABEL, LABEL, LEFT, 0);
    if (s.repeats == 0) snprintf(t, sizeof t, "HOLD");
    else if (plays && s.repeats > 1 && s.pass > 0)
        snprintf(t, sizeof t, "%d of %d", s.pass, s.repeats);
    else snprintf(t, sizeof t, "x %d", s.repeats);
    if (s.repeats != 1 || framed_here)
        text(x + 111, y + 18, t, F_NAME, s.repeats ? WHITE : QUEUE, RIGHT, 0);
    int from = number_before(x + 11, y + 40, &s, s.sequence, LABEL, x + 115);
    sequence_name(from, y + 40, &s, WHITE, x + 115 - from);
    if (plays) through(x, y + 47, 3, PLAY);
    if (framed_here) encoder_frame(x - 1, y - 1, COLUMN, 52);
}

static void page_song(void) {
    for (int i = 0; i < COLUMNS; i++) {                          // what F1-F8 add
        Place s;
        int x = i * COLUMN + 1;
        if (!read_place(S_SEQ_CARD + i, 0, &s)) continue;
        int used = has(&s, 'u');
        fill(x, 0, 118, KEY_H, used ? PANEL : HEADER);
        if (!used) continue;
        fill(x, 0, 118, 3, color_of(&s));
        int from = x + 10 + text(x + 6, 24, "+", F_NAME, LABEL, LEFT, 0);
        from = number_before(from, 24, &s, s.number, WHITE, x + 114);
        sequence_name(from, 24, &s, WHITE, x + 114 - from);
    }
    fill(0, BODY_Y, CANVAS_W, 19, HEADER);
    text(8, 50, text_of(S_SEQ_SAY), F_NAME, WHITE, LEFT, 460);
    text(490, 50, text_of(S_SEQ_SAY + 1), F_NAME, MID, LEFT, 460);
    if (is_set(S_SEQ_SAY + 2)) {
        fill(0, STEPS_Y, CANVAS_W, 104, VOID_FACE);
        text(24, 96, text_of(S_SEQ_SAY + 2), F_VALUE_S, WHITE, LEFT, 440);
        text(24, 124, text_of(S_SEQ_SAY + 3), F_VALUE_S, MID, LEFT, 440);
    } else {
        for (int i = 0; i < 2 * COLUMNS; i++) song_step(i);
        if (is_set(S_SEQ_AWAY)) half_as_bright(SONG_Y - 4);
    }
    sequence_band(1);
    knobs();
}

// The part of these pages that shows a slot. Returns 0 if they show it as every page does.
static int mark_sequences(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    int song = page_is("song");
    if (slot < S_SEQ_CARD) {
        if (slot != S_POSITION && slot != S_PLAYING && !within(slot, S_JOB, 2)) return 0;
        if (slot == S_POSITION || slot == S_PLAYING) mark(484, SONG_Y, 174, KNOB_Y - 2 - SONG_Y);
        else mark(188, SONG_Y, 288, KNOB_Y - 2 - SONG_Y);
        return !within(slot, S_JOB, 2);
    }
    if (slot < S_SEQ_OTHER) mark((slot - S_SEQ_CARD) * COLUMN, 0, COLUMN, song ? KEY_H : 114);
    else if (slot < S_SEQ_STEP) mark((slot - S_SEQ_OTHER) * COLUMN, OTHER_Y, COLUMN, 22);
    else if (slot < S_SEQ_SAY) {
        int idx = slot - S_SEQ_STEP;
        mark(idx % COLUMNS * COLUMN, STEPS_Y - 1 + idx / COLUMNS * STEPS_H, COLUMN, 53);
    } else if (slot < S_SEQ_PROGRESS && !song) {
        mark((slot - S_SEQ_SAY) % 2 * SCREEN_W, SAY_Y, SCREEN_W, 24);
    } else if (slot < S_SEQ_SAY + 2) {
        mark((slot - S_SEQ_SAY) * SCREEN_W, BODY_Y, SCREEN_W, 19);
    } else if (slot != S_SEQ_PROGRESS) {
        mark(0, 0, CANVAS_W, KNOB_Y);
    }
    for (int i = 0; i < 2 * COLUMNS && slot == S_SEQ_PROGRESS; i++) {
        Place s;
        if (!read_place((song ? S_SEQ_STEP : S_SEQ_CARD) + i, song, &s) || !has(&s, 'p')) continue;
        if (song) mark(i % COLUMNS * COLUMN, STEPS_Y - 1 + i / COLUMNS * STEPS_H, COLUMN, 53);
        else if (i < COLUMNS) mark(i * COLUMN, 0, COLUMN, 114);
    }
    return 1;
}

int screens_state_name(screens_state_t *state, int which, const struct name_picture *name) {
    s61_assert(state != NULL);
    s61_assert(name != NULL);
    if (which < 0 || which >= NAMES || memcmp(&state->names[which], name, sizeof *name) == 0)
        return 0;
    state->names[which] = *name;
    screens_state_t *prev = active_state;
    active_state = state;
    int visible = page_is("sequences") || page_is("song") || page_is("tools");
    if (visible) screens_state_redraw_all(state);
    active_state = prev;
    return visible;
}

int screens_name(int which, const struct name_picture *name) {
    return screens_state_name(&default_state, which, name);
}

void screens_state_forget_names(screens_state_t *state) {
    s61_assert(state != NULL);
    memset(state->names, 0, sizeof state->names);
    screens_state_redraw_all(state);
}

void screens_forget_names(void) {
    screens_state_forget_names(&default_state);
}

static const struct { const char *name; void (*draw)(void); } pages[] = {
    {"sound", page_sound}, {"qlinks", page_qlinks}, {"track", page_track},
    {"mixer", page_mixer}, {"clips", page_clips}, {"steps", page_steps},
    {"popup", page_popup}, {"plugin", page_plugin}, {"idle", page_idle},
    {"setup", page_setup}, {"legend", page_legend}, {"effects", page_effects},
    {"fxlist", page_fxlist}, {"plugins", page_plugins}, {"keygroups", page_keygroups},
    {"kits", page_keygroups}, {"types", page_question}, {"remove", page_question},
    {"tracks", page_question}, {"tools", page_question}, {"letters", page_letters},
    {"settings", page_settings}, {"matrix", page_matrix}, {"notes", page_notes},
    {"arrange", page_arrange}, {"sequences", page_sequences}, {"song", page_song},
};

// ---------------------------------------------------------------- what to draw again
static void redraw_all_active(void) {
    dirty[0] = (Rect){0, 0, CANVAS_W, SCREEN_H};
    dirty_count = 1;
}

static void mark(int x, int y, int w, int h) {
    s61_assert(x >= 0);
    s61_assert(y >= 0);
    s61_assert(w >= 0);
    s61_assert(h >= 0);
    s61_assert(x + w <= CANVAS_W);
    s61_assert(y + h <= SCREEN_H);
    s61_assert(dirty_count >= 0);
    s61_assert(dirty_count <= DIRTY_MAX);
    for (int i = 0; i < dirty_count; i++)
        if (dirty[i].x0 <= x && dirty[i].y0 <= y &&
            dirty[i].x1 >= x + w && dirty[i].y1 >= y + h)
            return;
    if (dirty_count == DIRTY_MAX) {
        redraw_all_active();
        return;
    }
    dirty[dirty_count++] = (Rect){x, y, x + w, y + h};
}

void screens_state_redraw_all(screens_state_t *state) {
    s61_assert(state != NULL);
    state->dirty_rects[0] = (Rect){0, 0, CANVAS_W, SCREEN_H};
    state->dirty_rect_count = 1;
}

void screens_redraw_all(void) {
    screens_state_redraw_all(&default_state);
}

// The part of the current page that shows a slot. Everything, where a smaller part is not worth
// working out: only what changes while playing or turning a knob matters.
static void mark_matrix(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    if (slot == S_PAGE) redraw_all_active();
    else if (within(slot, S_KNOB_NAME, 3 * COLUMNS))
        mark((slot - S_KNOB_NAME) % COLUMNS * COLUMN, KNOB_Y, COLUMN, SCREEN_H - KNOB_Y);
    else if (slot == S_FOCUS) mark(0, KNOB_Y, CANVAS_W, SCREEN_H - KNOB_Y);
    else if (within(slot, S_BUTTON, COLUMNS)) mark((slot - S_BUTTON) * COLUMN, 0, COLUMN, KEY_H);
    else if (slot == S_TAB) mark(0, 0, CANVAS_W, KEY_H);
    else if (slot == S_TITLE || slot == S_POPUP) mark(0, BODY_Y, SCREEN_W, 32);
    else if (slot == S_STATUS || slot == S_MESSAGE) mark(SCREEN_W, BODY_Y, SCREEN_W, 32);
    else if (within(slot, S_CHOICE, 14) || slot == S_SHAPE || slot == S_ENCODER ||
             slot == S_OPTION_ROW || within(slot, S_OPTION, 10) || slot == S_HINT)
        mark(0, 68, CANVAS_W, KNOB_Y - 68);
    if (slot == S_ENCODER || slot == S_TOUCH || within(slot, S_JOB, 4))
        mark(SCREEN_W, jobs_top(), SCREEN_W, SCREEN_H - KNOB_Y);
}

static int mark_slot_special(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    if (slot == S_STRIP) {
        const Status *at = status_place();
        if (page_is("settings")) mark(SCREEN_W, BODY_Y + 30, SCREEN_W, 38);
        else if (at) mark(at->x0 - 2, at->y - STATUS_UP, at->x1 - at->x0 + 4, STATUS_H);
        return 1;
    }
    if (slot == S_INSTRUMENT) {
        if (page_is("track") || page_is("qlinks") || page_is("plugin") || page_is("effects"))
            mark(303, BODY_Y, 175, 68);
        return 1;
    }
    if (slot == S_PAGES) {
        if (page_is("popup") || page_is("plugin")) redraw_all_active();
        return 1;
    }
    if (slot == S_VERSION) {
        if (page_is("setup")) mark(SCREEN_W, 0, SCREEN_W, SCREEN_H);
        return 1;
    }
    if (within(slot, S_WAYS, WAYS)) {
        if (page_is("track")) mark(0, TRACK_Y, COLUMN, SCREEN_H - TRACK_Y);
        else if (page_is("qlinks")) mark(228, 108, 252, 28);
        else if (page_is("effects")) mark(484, 64, FX_WAY_END - 484, 38);
        return 1;
    }
    if (page_is("sequences") || page_is("song")) {
        if (mark_sequences(slot)) return 1;
    } else if (slot >= S_SEQ_CARD && !(slot >= S_DRIVE && page_is("sound"))) {
        return 1;
    }
    if (page_is("matrix")) {
        mark_matrix(slot);
        return 1;
    }
    if (page_is("sound") && slot != S_PAGE) {
        mark_sound(slot);
        return 1;
    }
    if (slot == S_SHAPE) {
        if (page_is("settings")) mark(0, 108, CANVAS_W, KNOB_Y - 108);
        return 1;
    }
    if (is_question()) {
        int btn_count = page_is("letters") ? COLUMNS : 1;
        if (slot == S_PAGE || within(slot, S_NAME, 2) || within(slot, S_BUTTON, btn_count) ||
            slot == S_POPUP || slot == S_ENCODER || slot == S_TITLE || slot == S_TOUCH ||
            within(slot, S_JOB, 4) || within(slot, S_OPTION, 10) || within(slot, S_CHOICE, 16))
            redraw_all_active();
        return 1;
    }
    if (slot == S_WINDOW || slot == S_COPY) {
        if (page_is("popup") || page_is("plugin")) redraw_all_active();
        return 1;
    }
    if (window_shown()) {
        if (slot == S_TOUCH || (slot == S_ENCODER && is_set(S_TOUCH)))
            mark(0, KNOB_Y, CANVAS_W, SCREEN_H - KNOB_Y);
        if (slot == S_POSITION || slot == S_PLAYING || slot == S_PROGRESS || slot == S_ENCODER)
            return 1;
    }
    if (slot == S_TARGET) {
        if (page_is("clips")) mark(98, 181, 380, 23);
        return 1;
    }
    return 0;
}

static int mark_slot_notes_and_song(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    if (within(slot, S_ROLL_VIEW, ROLL_ALL) && !page_is("notes")) return 1;
    if (page_is("notes")) {
        if (slot == S_ROLL_HEAD)
            mark(ROLL_X + clamp(number_of(slot), 0, ROLL_W - 1),
                 ROLL_RULER_Y, 1, KNOB_Y - ROLL_RULER_Y);
        else if (slot == S_ROLL_CLIP || slot == S_ROLL_INFO)
            mark(0, BODY_Y, CANVAS_W, ROLL_RULER_Y - BODY_Y);
        else if (slot == S_ROLL_MARK || within(slot, S_BUTTON, COLUMNS))
            mark(0, 0, CANVAS_W, KEY_H);
        else if (within(slot, S_ROLL_VIEW, ROLL_ALL) || within(slot, S_HINT, 2))
            mark(0, ROLL_RULER_Y, CANVAS_W, KNOB_Y - ROLL_RULER_Y);
        if (slot == S_ROLL_HEAD || within(slot, S_ROLL_VIEW, ROLL_ALL) ||
            within(slot, S_BUTTON, COLUMNS) || within(slot, S_HINT, 2) ||
            slot == S_POSITION || slot == S_PLAYING || within(slot, S_TRACK_NAME, 6 * COLUMNS))
            return 1;
    }
    if (slot >= S_SONG_SOURCE) {
        if (!page_is("arrange")) return 1;
        if (slot < S_SONG_VIEW) mark((slot - S_SONG_SOURCE) * COLUMN, SOURCE_Y, COLUMN, 17);
        else if (slot >= S_SONG_PARTS)
            mark(0, LANES_Y + (slot - S_SONG_PARTS) * LANE_H, CANVAS_W, LANE_H);
        else mark(0, RULER_Y - 2, CANVAS_W, KNOB_Y - RULER_Y + 2);
        return 1;
    }
    if (slot == S_FIELD) {
        if (page_is("track")) mark(0, BODY_Y, SCREEN_W, 68);
        else if (page_is("popup") && is_set(S_CORRECT))
            mark(0, BODY_Y, CANVAS_W, KNOB_Y - BODY_Y);
        return 1;
    }
    if (slot == S_ENCODER) {
        for (int i = 0; i < COLUMNS && page_is("mixer"); i++)
            if (flag(i, 'c')) mark(i * COLUMN, BODY_Y, COLUMN, SCREEN_H - BODY_Y);
        if (page_is("track") || page_is("qlinks")) mark(0, BODY_Y, SCREEN_W, 68);
        else if (page_is("steps")) mark(0, BODY_Y, STEP_X - 2, 30);
        else if (page_is("clips")) mark(0, KEY_H, CANVAS_W, KNOB_Y - KEY_H);
        else if (page_is("sequences")) mark(0, 0, CANVAS_W, SCREEN_H);
        else if (page_is("settings")) mark(0, KNOB_Y, CANVAS_W, SCREEN_H - KNOB_Y);
        else if (!page_is("mixer") && !qlinks_shown() && !page_is("idle"))
            mark(0, BODY_Y, CANVAS_W, SCREEN_H - BODY_Y);
    }
    if (slot == S_ENCODER || slot == S_TOUCH || within(slot, S_JOB, 4)) {
        if (page_is("arrange")) mark(184, SONG_Y, 292, KNOB_Y - SONG_Y);
        mark(SCREEN_W, jobs_top(), SCREEN_W, SCREEN_H - KNOB_Y);
        return 1;
    }
    return 0;
}

static int mark_slot_columns(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    int column = -1;
    if (within(slot, S_TRACK_NAME, COLUMNS - 1) && !page_is("idle"))
        mark((slot - S_TRACK_NAME + 1) * COLUMN, 0, COLUMN, KEY_H);
    if (within(slot, S_TRACK_NAME, 6 * COLUMNS)) column = (slot - S_TRACK_NAME) % COLUMNS;
    if (within(slot, S_KNOB_NAME, 3 * COLUMNS)) column = (slot - S_KNOB_NAME) % COLUMNS;
    if (column >= 0) {
        int x = column * COLUMN;
        if (page_is("arrange") && slot < S_TRACK_LEVEL) {      // it has a lane as well
            mark(x, 0, COLUMN, RULER_Y - 2);
            mark(0, LANES_Y + column * LANE_H, CANVAS_W, LANE_H);
            return 1;
        }
        if (page_is("mixer")) mark(x, 0, COLUMN, SCREEN_H);
        else if ((page_is("effects") || is_list()) && slot >= S_KNOB_NAME) return 1;
        else if (page_is("track") && slot >= S_KNOB_NAME)
            mark(x, TRACK_Y, COLUMN, SCREEN_H - TRACK_Y);
        else if (slot >= S_KNOB_NAME) mark(x, KNOB_Y, COLUMN, SCREEN_H - KNOB_Y);
        else if (page_is("idle")) mark(x, 264, COLUMN, 8);
        else if (slot < S_TRACK_LEVEL) mark(x, 0, COLUMN, KEY_H);
        // The meter belongs to the button marked as the current track.
        if (page_is("track") && slot < S_TRACK_LEVEL)
            mark(VOLUME_KNOB * COLUMN, TRACK_Y, COLUMN, SCREEN_H - TRACK_Y);
        return 1;
    }
    if (slot == S_POSITION || slot == S_PLAYING) {
        if (page_is("settings")) return 1;
        if (qlinks_shown()) mark(484, 60, 220, 36);
        else if (page_is("arrange")) mark(484, SONG_Y, 174, KNOB_Y - 2 - SONG_Y);
        else if (page_is("track")) mark(484, 64, 300, 38);
        else if (page_is("effects")) mark(700, 64, 260, 38);
        else if (page_is("clips")) mark(776, 181, 184, 23);
        else if (page_is("steps")) mark(484, 40, 190, 22);
        else if (page_is("popup")) mark(536, 110, 400, 60);
        else if (page_is("idle")) mark(516, 150, 444, 64);
        return 1;
    }
    if (slot == S_PROGRESS) {
        if (qlinks_shown() || page_is("settings")) mark(0, 104, CANVAS_W, 2);
        else if (page_is("idle")) mark(0, 0, CANVAS_W, 2);
        return 1;
    }
    if (slot == S_PAD && page_is("settings")) {
        mark(0, KNOB_Y, CANVAS_W, SCREEN_H - KNOB_Y);
        return 1;
    }
    if (slot == S_FOCUS) {
        int y = page_is("mixer") ? BODY_Y
              : page_is("track") || page_is("effects") ? TRACK_Y : KNOB_Y;
        mark(0, y, CANVAS_W, SCREEN_H - y);
        return 1;
    }
    if (within(slot, S_OTHER_NAME, 2 * COLUMNS)) {
        if (page_is("settings") && is_set(S_SHAPE))
            mark(SCREEN_W + (slot - S_OTHER_NAME) % 4 * COLUMN, 108, COLUMN, KNOB_Y - 108);
        else mark((slot - S_OTHER_NAME) % COLUMNS * COLUMN, 140, COLUMN, 60);
        return 1;
    }
    if (within(slot, S_MONITOR, COLUMNS)) {
        if (page_is("mixer"))
            mark((slot - S_MONITOR) * COLUMN, MONITOR_Y, COLUMN, SCREEN_H - MONITOR_Y);
        return 1;
    }
    return 0;
}

static int mark_slot_status_and_mixer(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    if ((slot == S_STATUS || slot == S_MESSAGE) && page_is("plugin") && window_shown()) {
        if (slot == S_MESSAGE) mark(SCREEN_W, SCREEN_H - 24, SCREEN_W, 24);
        else mark(6 * COLUMN, 0, COLUMN, WINDOW_Y);
        return 1;
    }
    if (slot == S_STATUS || slot == S_MESSAGE) {
        const Status *at = status_place();
        if (at) mark(at->x0 - 2, at->y - STATUS_UP, at->x1 - at->x0 + 4, STATUS_H);
        if (slot == S_STATUS && page_is("effects") && is_set(S_TOUCH))
            mark(SCREEN_W, KNOB_Y, SCREEN_W, SCREEN_H - KNOB_Y);
        return 1;
    }
    if (slot == S_TYPE && page_is("mixer")) {
        mark(488, BODY_Y, 466, BAND_H);                          // whether it has effects
        if (is_set(S_TOUCH)) mark(SCREEN_W, KNOB_Y, SCREEN_W, SCREEN_H - KNOB_Y);
        return 1;
    }
    if (within(slot, S_LEGEND, LEGEND_ROWS * LEGEND_COLUMNS)) {
        int i = slot - S_LEGEND;
        if (page_is("legend"))
            mark(i / LEGEND_ROWS * 240, LEGEND_Y + i % LEGEND_ROWS * LEGEND_H, 240, LEGEND_H);
        return 1;
    }
    if (slot == S_METERS) return 1;
    if (within(slot, S_SEND, 4 * COLUMNS)) {
        int row = number_of(S_KNOB_ROW);
        if (page_is("mixer") && row >= FIRST_SEND_ROW)
            mark((slot - S_SEND) % COLUMNS * COLUMN, STRIP_Y, COLUMN, SCREEN_H - STRIP_Y);
        return 1;
    }
    if (slot == S_KNOB_ROW) {
        if (page_is("mixer")) redraw_all_active();
        return 1;
    }
    if (within(slot, S_LEVEL, COLUMNS)) {
        if (page_is("clips")) mark((slot - S_LEVEL) * COLUMN, 0, COLUMN, KEY_H);
        if (page_is("mixer") && number_of(S_KNOB_ROW) < FIRST_SEND_ROW)
            mark((slot - S_LEVEL) * COLUMN + 38, FADER_BOTTOM - METER_H, 38, METER_H);
        else if (page_is("track") && slot - S_LEVEL == current_column())
            mark(VOLUME_KNOB * COLUMN + 38, FADER_BOTTOM - METER_H, 38, METER_H);
        return 1;
    }
    if (slot == S_OUT_LEVEL) {
        if (page_is("track") || (page_is("mixer") && number_of(S_KNOB_ROW) < FIRST_SEND_ROW))
            mark(OUT_X - 20, FADER_BOTTOM - METER_H, 29, 130);
        return 1;
    }
    return 0;
}

static void mark_slot_tail(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    if (slot >= S_FX_NAME) {
        int i = slot < S_FX_PRESET ? slot - S_FX_NAME
              : slot < S_FX_NUMBER ? (slot - S_FX_PRESET) / 3
              : slot < S_FX_SLOT ? (slot - S_FX_NUMBER) % FX_SLOTS : -1;
        if (is_list() && (i < 0 || slot < S_FX_PRESET)) redraw_all_active();
        else if (page_is("effects") && i >= 0) mark(i * FX_W, TRACK_Y, FX_W, SCREEN_H - TRACK_Y);
        else if (page_is("effects") && slot <= S_FX_ALL)
            mark(0, BODY_Y, CANVAS_W, SCREEN_H - BODY_Y);
        return;
    }
    if (page_is("settings") && slot == S_KNOB_PAGE) {
        mark(0, 108, CANVAS_W, SCREEN_H - 108);
        return;
    }
    if (page_is("settings") && within(slot, S_BUTTON, COLUMNS)) {
        mark((slot - S_BUTTON) * COLUMN, 0, COLUMN, KEY_H);
        return;
    }
    if (page_is("settings") && slot == S_TAB) {
        mark(0, 0, CANVAS_W, KEY_H);
        return;
    }
    if (slot >= S_TAB && !page_is("setup") &&
        !(page_is("settings") && (slot == S_TITLE || slot == S_HINT)))
        return;
    if (within(slot, S_CLIP, CLIP_ROWS * COLUMNS) && page_is("clips")) {
        int i = slot - S_CLIP;
        mark(i % COLUMNS * COLUMN, BODY_Y + i / COLUMNS * CLIP_H - 2, COLUMN, CLIP_H + 4);
        return;
    }
    if (within(slot, S_STEP, 17) && page_is("steps")) {
        mark(0, 0, CANVAS_W, SCREEN_H);
        return;
    }
    if (slot == S_PAGE || slot == S_FIRST_TRACK || !page_is("mixer")) redraw_all_active();
}

static void mark_slot(int slot) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    if (mark_slot_special(slot)) return;
    if (mark_slot_notes_and_song(slot)) return;
    if (mark_slot_columns(slot)) return;
    if (mark_slot_status_and_mixer(slot)) return;
    mark_slot_tail(slot);
}

static void mark_head(int x) {
    int left = clamp(x - 3, 0, CANVAS_W), right = clamp(x + 5, 0, CANVAS_W);
    if (x >= 0) mark(left, RULER_Y - 2, right - left, LANES_END - RULER_Y + 3);
}

static int set_slot(unsigned slot, const char *t, unsigned length);
static int set_named(unsigned slot, const char *t, unsigned length);
static int set_active(unsigned slot, const char *t, unsigned length) {
    if (length > 0) s61_assert(t != NULL);
    if (within((int)slot, S_KNOB_NAME, COLUMNS) || within((int)slot, S_OTHER_NAME, COLUMNS)) {
        int none = no_qlinks(), changed = set_named(slot, t, length);
        if (none != no_qlinks()) mark(0, 108, CANVAS_W, KNOB_Y - 108);
        return changed;
    }
    return set_named(slot, t, length);
}

int screens_state_set(screens_state_t *state, unsigned slot, const char *t, unsigned length) {
    s61_assert(state != NULL);
    screens_state_t *prev = active_state;
    active_state = state;
    int changed = set_active(slot, t, length);
    active_state = prev;
    return changed;
}

int screens_set(unsigned slot, const char *t, unsigned length) {
    return screens_state_set(&default_state, slot, t, length);
}
static int set_named(unsigned slot, const char *t, unsigned length) {
    if (slot != S_FOCUS && (slot < S_KNOB_NAME || slot >= S_KNOB_NAME + 2 * COLUMNS))
        return set_slot(slot, t, length);
    int before = knob_told(), changed = set_slot(slot, t, length);
    if (changed && (before >= 0 || knob_told() >= 0)) mark_slot(S_MESSAGE);
    return changed;
}
static int set_slot(unsigned slot, const char *t, unsigned length) {
    if (slot >= SLOT_COUNT) return 0;
    if (length > 0) s61_assert(t != NULL);
    if (length >= SLOT_SIZE) length = SLOT_SIZE - 1;
    char *dst = active_state->slots[slot];
    if (strlen(dst) == length && (length == 0 || memcmp(dst, t, length) == 0)) return 0;
    if (slot == S_FOCUS && !page_is("mixer") && !window_shown()) {
        // Only the cells that gain or lose the focus.
        int y = page_is("track") || page_is("effects") ||
                (page_is("sound") && sound_has("inserts")) ? TRACK_Y : KNOB_Y;
        int was = is_set(S_FOCUS) ? number_of(S_FOCUS) : -1;
        if (length > 0) memcpy(dst, t, length);
        dst[length] = 0;
        int now = is_set(S_FOCUS) ? number_of(S_FOCUS) : -1;
        if (within(was, 0, COLUMNS)) mark(was * COLUMN, y, COLUMN, SCREEN_H - y);
        if (within(now, 0, COLUMNS)) mark(now * COLUMN, y, COLUMN, SCREEN_H - y);
        return 1;
    }
    if (slot == S_ROLL_HEAD && is_set(S_ROLL_HEAD)) mark_slot(S_ROLL_HEAD);
    int before = song_head();
    if (length > 0) memcpy(dst, t, length);
    dst[length] = 0;
    if (slot == S_SONG_HEAD) {
        // Only the places that the playhead leaves and comes to.
        if (!page_is("arrange")) return 1;
        mark_head(before);
        mark_head(song_head());
        return 1;
    }
    mark_slot((int)slot);
    return 1;
}

void screens_state_window(screens_state_t *state, int from, int to,
                          uint32_t picture[SCREEN_H][CANVAS_W]) {
    s61_assert(state != NULL);
    s61_assert(picture != NULL);
    if (from < 0) from = 0;
    if (to > SCREEN_H) to = SCREEN_H;
    if (from >= to) return;
    memcpy(state->window[from], picture[from], (size_t)(to - from) * sizeof state->window[0]);
    screens_state_t *prev = active_state;
    active_state = state;
    if (window_shown() && is_set(S_COPY)) {
        if (from < WINDOW_ROWS)
            mark(0, WINDOW_Y + from, CANVAS_W, (to < WINDOW_ROWS ? to : WINDOW_ROWS) - from);
        if (to > WINDOW_ROWS)
            mark(0, from < WINDOW_ROWS ? 0 : from - WINDOW_ROWS,
                 6 * COLUMN, to - (from < WINDOW_ROWS ? WINDOW_ROWS : from));
    }
    active_state = prev;
}

void screens_window(int from, int to, uint32_t picture[SCREEN_H][CANVAS_W]) {
    screens_state_window(&default_state, from, to, picture);
}

void screens_state_wave(screens_state_t *state, const struct wave *wave) {
    s61_assert(state != NULL);
    screens_state_t *prev = active_state;
    active_state = state;
    state->has_wave = wave != NULL;
    if (wave) state->wave = *wave;
    if (page_is("sound")) mark(sound_lists() ? SCREEN_W : 0, SOUND_Y, SCREEN_W, KNOB_Y - SOUND_Y);
    active_state = prev;
}

// To 16 bits. Near-gray pixels get the same 5-bit level in all three colors, because green's extra
// bit would tint dark grays.
static uint16_t to_565(uint32_t c) {
    int r = (int)(c >> 16), g = (int)(c >> 8 & 255), b = (int)(c & 255);
    int high = r > g ? r : g, low = r < g ? r : g;
    if (b > high) high = b;
    if (b < low) low = b;
    if (high - low <= 3) {
        int k = g >> 3;
        return (uint16_t)(k << 11 | (k << 1 | k >> 4) << 5 | k);
    }
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}

int screens_state_draw(screens_state_t *state, uint16_t picture[SCREEN_H][CANVAS_W]) {
    s61_assert(state != NULL);
    if (state->model_name == NULL) {
        state->model_name = "S61";
    }
    s61_assert(state->model_name != NULL);
    s61_assert(picture != NULL);
    s61_assert(state->dirty_rect_count >= 0);
    s61_assert(state->dirty_rect_count <= SCREENS_DIRTY_MAX);
    if (state->dirty_rect_count == 0) return 0;
    screens_state_t *prev_state = active_state;
    int prev_has_wave = has_wave;
    struct wave prev_wave;
    if (prev_has_wave) prev_wave = sound_wave;
    active_state = state;
    has_wave = state->has_wave;
    if (has_wave) sound_wave = state->wave;
    for (int i = 0; i < state->dirty_rect_count; i++) {
        state->clip = state->dirty_rects[i];
        fill(0, 0, CANVAS_W, SCREEN_H, BLACK);
        for (size_t k = 0; k < sizeof pages / sizeof pages[0]; k++)
            if (page_is(pages[k].name)) pages[k].draw();
        if (encoder_told()) encoder_jobs();
        for (int y = state->clip.y0; y < state->clip.y1; y++)
            for (int x = state->clip.x0; x < state->clip.x1; x++)
                picture[y][x] = to_565(state->canvas[y][x]);
    }
    state->dirty_rect_count = 0;
    s61_assert(state->dirty_rect_count == 0);
    has_wave = prev_has_wave;
    if (prev_has_wave) sound_wave = prev_wave;
    active_state = prev_state;
    return 1;
}

int screens_draw(uint16_t picture[SCREEN_H][CANVAS_W]) {
    default_state.has_wave = has_wave;
    if (has_wave) default_state.wave = sound_wave;
    return screens_state_draw(&default_state, picture);
}

// ---------------------------------------------------------------- the keyboard's display message
// Header, then commands that each cover a number of pixel pairs, left to right and top to bottom:
// 0 = the pairs follow, 1 = one pair repeated, 2 = leave them as they are. 3 shows the result and
// 0x40 ends the message. The rectangle is always the full width.
static unsigned char *command(unsigned char *p, int code, int count) {
    s61_assert(p != NULL);
    s61_assert(count >= 0);
    *p++ = (unsigned char)code;
    *p++ = (unsigned char)(count >> 16);
    *p++ = (unsigned char)(count >> 8);
    *p++ = (unsigned char)count;
    return p;
}
static unsigned char *put_pair(unsigned char *p, const uint16_t *pair) {
    s61_assert(p != NULL);
    s61_assert(pair != NULL);
    *p++ = (unsigned char)(pair[0] >> 8);
    *p++ = (unsigned char)pair[0];
    *p++ = (unsigned char)(pair[1] >> 8);
    *p++ = (unsigned char)pair[1];
    return p;
}

int screens_encode(unsigned char *out, int screen, uint16_t picture[SCREEN_H][CANVAS_W],
                   uint16_t shown[SCREEN_H][CANVAS_W]) {
    s61_assert(out != NULL);
    s61_assert(picture != NULL);
    s61_assert(screen >= 0);
    s61_assert(screen < 2);
    const int left = screen * SCREEN_W, pairs_per_row = SCREEN_W / 2;
    const size_t row_bytes = SCREEN_W * sizeof(uint16_t);
    int y0 = 0, y1 = SCREEN_H;
    if (shown) {
        while (y0 < y1 && memcmp(picture[y0] + left, shown[y0] + left, row_bytes) == 0) y0++;
        while (y1 > y0 && memcmp(picture[y1 - 1] + left, shown[y1 - 1] + left, row_bytes) == 0)
            y1--;
        if (y0 == y1) return 0;
    }
    const int pairs = (y1 - y0) * pairs_per_row, rows = y1 - y0;
    const unsigned char header[16] = {
        0x84, 0, (unsigned char)screen, 0x60, 0, 0, 0, 0, 0, 0,
        (unsigned char)(y0 >> 8), (unsigned char)y0,
        SCREEN_W >> 8, SCREEN_W & 255, (unsigned char)(rows >> 8), (unsigned char)rows,
    };
    memcpy(out, header, sizeof header);
    unsigned char *p = out + sizeof header;
#define PAIR(i) (picture[y0 + (i) / pairs_per_row] + left + (i) % pairs_per_row * 2)
#define SHOWN(i) (shown[y0 + (i) / pairs_per_row] + left + (i) % pairs_per_row * 2)
#define SPARE 24                     /* one more short command and the end of the message */
#define SAME(a, b) ((a)[0] == (b)[0] && (a)[1] == (b)[1])
    int i = 0;
    while (i < pairs) {
        int from = i++;
        const uint16_t *pair = PAIR(from);
        if (shown && SAME(pair, SHOWN(from))) {
            while (i < pairs && SAME(PAIR(i), SHOWN(i))) i++;
            p = command(p, 2, i - from);
        } else if (i < pairs && SAME(pair, PAIR(i))) {
            while (i < pairs && SAME(pair, PAIR(i))) i++;
            p = put_pair(command(p, 1, i - from), pair);
        } else {
            while (i < pairs && !(shown && SAME(PAIR(i), SHOWN(i))) &&
                   !(i + 1 < pairs && SAME(PAIR(i), PAIR(i + 1))))
                i++;
            if (p - out + 4 + 4 * (i - from) > DISPLAY_MESSAGE_MAX - SPARE) { i = 0; break; }
            p = command(p, 0, i - from);
            for (int k = from; k < i; k++) p = put_pair(p, PAIR(k));
            continue;
        }
        if (p - out > DISPLAY_MESSAGE_MAX - SPARE) { i = 0; break; }
    }
    if (i < pairs || p - out > 20 + 4 * pairs) {
        p = command(out + sizeof header, 0, pairs);
        for (int k = 0; k < pairs; k++) p = put_pair(p, PAIR(k));
    }
    p = command(p, 2, 0);
    p = command(p, 3, 0);
    p = command(p, 0x40, 0);
    int encoded_bytes = (int)(p - out);
    s61_assert(encoded_bytes > 0);
    s61_assert(encoded_bytes <= DISPLAY_MESSAGE_MAX);
    return encoded_bytes;
}
