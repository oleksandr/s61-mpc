// See wave.h.

#include "wave.h"
#include "s61_assert.h"
#include "window.h"

#include <stdlib.h>
#include <string.h>

enum {
    MPC_H = 800,
    FIRST_LAYER_X = 33,
    LAYER_UNDERLINE_Y = 412,
    SWITCH_X = 30,
    SAMPLE_Y = 575,
    OSCILLATOR_Y = 655,
    REVERSE_X = 660,
    LOOP_X = 820,
    BUTTON_Y = 560,
    ALL_X = 390,
    ALL_Y = 61
};

enum {
    INSERT_LINE = 0x404041,
    INSERT_LINES_Y = 223,
    INSERT_H = 122,
    INSERT_ON_X = 980,
    INSERT_ON_Y = 262,
    ALL_ON_Y = 140,
    WINDOW_LINE = 0x3B3C3C,
    NAME_X = 180,
    NAME_END = 860,
    NAME_Y = 660,
    NAME_BOTTOM = 700,
    INK = 0x70
};

enum { INSIDE = 0x222222, OUTSIDE = 0x171717, WHITE_LINE = 0xFFFFFF, NEAR = 6 };
enum { HALF = 110, SECOND = 112, LINE = 111 };  // channel height, lower channel start, divider
enum { START_TAG = 16, END_TAG = 152, TAG_H = 54, TAG_W = 56, NOTHING = -2000 };
enum {
    LOOP_BAR = 0x36B2FF,
    LOOP_LINE = 0x2B698F,
    LOOP_BAR_Y = 2,
    LOOP_BAR_H = 10,
    LOOP_TAG = 84,
    GAP = 4
};

S61_STATIC_ASSERT(WAVE_COLUMNS > 0, "WAVE_COLUMNS must be positive");
S61_STATIC_ASSERT(WAVE_MPC_W == 1280, "WAVE_MPC_W must match MPC screen width");
S61_STATIC_ASSERT(WAVE_MPC_Y >= 0 && WAVE_MPC_Y + WAVE_MPC_H <= MPC_H,
                  "waveform rows must fit MPC screen height");
S61_STATIC_ASSERT(WAVE_SAMPLE_Y >= WAVE_MPC_Y,
                  "sample rows must start at or after waveform top");
S61_STATIC_ASSERT((WAVE_SAMPLE_Y - WAVE_MPC_Y) + WAVE_SAMPLE_H <= WAVE_MPC_H,
                  "sample rows must fit within waveform slice");
S61_STATIC_ASSERT(SECOND + HALF <= WAVE_SAMPLE_H,
                  "two stereo channels must fit within sample height");

static uint32_t pixel_at(const struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    s61_assert(x >= 0);
    s61_assert(x < WAVE_MPC_W);
    s61_assert(y >= 0);
    s61_assert(y < MPC_H);

    int offset = p->turned ? (WAVE_MPC_W - 1 - x) * MPC_H + y : y * WAVE_MPC_W + x;
    return p->pixels[offset] & 0xFFFFFFU;
}

// Buttons that are on are 0xC7CDE1, but the MPC's own messages darken the lower half of its
// screen for a while.
static int is_lit(const struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    int color = (int)pixel_at(p, x, y);
    int red = color >> 16;
    int blue = color & 0xFF;
    return blue > 0x60 && red > 0x50 && blue > red;
}

// The switch between SAMPLE and OSC and the white line under one of the eight layers are on no
// other page.
int wave_page(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    int sample = is_lit(p, SWITCH_X, SAMPLE_Y);
    int oscillator = is_lit(p, SWITCH_X, OSCILLATOR_Y);
    int layer = 0;
    if (sample == oscillator) {
        return 0;
    }
    for (int i = 0; i < 8; i++) {
        int x = FIRST_LAYER_X + i * 1062 / 7;
        if (pixel_at(p, x + 20, LAYER_UNDERLINE_Y) != 0xFFFFFFU ||
            pixel_at(p, x + 130, LAYER_UNDERLINE_Y) != 0xFFFFFFU) {
            continue;
        }
        if (layer != 0) {
            return 0;
        }
        layer = i + 1;
    }
    int result = layer != 0 ? layer + 8 * oscillator : 0;
    s61_assert(result >= 0);
    s61_assert(result <= 16);
    return result;
}

// "All" in the field with the number of the keygroup: the two bars of its l, which reach higher
// than a digit.
static int is_all(const struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    for (int y = ALL_Y; y <= ALL_Y + 18; y += 6) {
        if ((pixel_at(p, ALL_X, y) & 255U) < 0xC0U ||
            (pixel_at(p, ALL_X + 3, y) & 255U) > 0x80U ||
            (pixel_at(p, ALL_X + 7, y) & 255U) < 0xC0U) {
            return 0;
        }
    }
    return 1;
}

int wave_switches(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    int result = is_lit(p, REVERSE_X, BUTTON_Y) +
                 2 * is_lit(p, LOOP_X, BUTTON_Y) +
                 4 * is_all(p);
    s61_assert(result >= 0);
    s61_assert(result <= 7);
    return result;
}

static int is_about(const struct picture *p, int x, int y, int color) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    int now = (int)pixel_at(p, x, y);
    int good = 1;
    for (int shift = 0; shift < 24; shift += 8) {
        good &= abs(((now >> shift) & 255) - ((color >> shift) & 255)) <= 6;
    }
    return good;
}

static int is_ink(const struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    uint32_t color = pixel_at(p, x, y);
    return (color >> 16) > INK || ((color >> 8) & 255U) > INK || (color & 255U) > INK;
}

// Whether the window's File Name is "0 S61 pad": where its letters begin and end.
static int is_our_file(const struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    static const short letters[][2] = {
        {197, 213}, {224, 238}, {243, 257}, {264, 272},
        {289, 301}, {306, 320}, {323, 336}
    };
    enum { LETTERS = sizeof(letters) / sizeof(letters[0]) };

    int count = 0;
    int from = -1;
    for (int x = NAME_X; x < NAME_END; x++) {
        int ink = 0;
        for (int y = NAME_Y; y < NAME_BOTTOM && !ink; y++) {
            ink = is_ink(p, x, y);
        }
        if (ink && from < 0) {
            from = x;
        }
        if (ink || from < 0) {
            continue;
        }
        if (count == LETTERS || abs(from - letters[count][0]) > 1 ||
            abs(x - 1 - letters[count][1]) > 1) {
            return 0;
        }
        count++;
        from = -1;
    }
    return count == LETTERS;
}

// The Pad Mixer's window with a keygroup's effects: the lines between the slots reach the right
// edge of the screen, not just the panel.
enum { KEYGROUP_LINE = 0x353536, KEYGROUP_ON_X = 1176, KEYGROUP_HEAD = 0x2F2F34 };
static int keygroup_effects(const struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    int on = PAD_PAGE;
    if (!is_about(p, 1270, 100, KEYGROUP_HEAD) || !is_about(p, 1270, 711, 0)) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        int y = INSERT_LINES_Y + i * INSERT_H;
        if (!is_about(p, 110, y, KEYGROUP_LINE) || !is_about(p, 1270, y, KEYGROUP_LINE) ||
            !is_about(p, 90, y, 0) || !is_about(p, 1270, y + 2, 0)) {
            return 0;
        }
        on += is_lit(p, KEYGROUP_ON_X, INSERT_ON_Y + i * INSERT_H) << i;
    }
    return on + (is_lit(p, KEYGROUP_ON_X, ALL_ON_Y) ? PAD_ALL : 0);
}

// The Pad Mixer with its Effects tab open: the line over that tab is red, and the head of the
// chosen column has the track's color, neither a column's nor the panel's background.
enum {
    MIXER_TAB_LINE = 0x242428, MIXER_TAB_RED = 0xD31145, MIXER_TAB_Y = 741, MIXER_TAB_X = 106,
    MIXER_TAB_W = 213, MIXER_EFFECTS = 3, MIXER_COLUMN_W = 160, MIXER_HEAD_Y = 90,
    MIXER_COLUMN = 0x1E1D1E, MIXER_NO_COLUMN = 0x171717
};
static int mixer_column(const struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    int chosen = -1;
    for (int i = 0; i < 5; i++) {
        int want = i == MIXER_EFFECTS ? MIXER_TAB_RED : MIXER_TAB_LINE;
        if (!is_about(p, MIXER_TAB_X + i * MIXER_TAB_W, MIXER_TAB_Y, want)) {
            return 0;
        }
    }
    for (int i = 0; i < 8; i++) {
        int x = MIXER_COLUMN_W / 2 + i * MIXER_COLUMN_W;
        if (is_about(p, x, MIXER_HEAD_Y, MIXER_COLUMN) ||
            is_about(p, x, MIXER_HEAD_Y, MIXER_NO_COLUMN)) {
            continue;
        }
        if (chosen >= 0) {
            return 0;
        }
        chosen = i;
    }
    return chosen < 0 ? 0 : PAD_MIXER + chosen;
}

// The line beside the Keygroup field and the one under the track's name: another page of Track
// Edit, of the kind that has no insert effects of its own drawn over it.
static int edit_page(const struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    if (!is_about(p, 350, 50, 0x6A6A6C) || !is_about(p, 349, 50, 0x171717) ||
        !is_about(p, 351, 50, 0x171717) || !is_about(p, 200, 91, 0x2F2F34)) {
        return 0;
    }
    return PAD_EDIT + (is_all(p) ? PAD_EVERY : 0);
}

int wave_pad_effects(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);

    if (is_about(p, 300, 618, WINDOW_LINE) && is_about(p, 1200, 618, WINDOW_LINE) &&
        is_about(p, 426, 600, WINDOW_LINE) && is_about(p, 400, 654, WINDOW_LINE) &&
        is_about(p, 400, 702, WINDOW_LINE) && is_about(p, 172, 690, WINDOW_LINE)) {
        return PAD_WINDOW + is_our_file(p);
    }
    int other = keygroup_effects(p);
    if (!other) {
        other = mixer_column(p);
    }
    if (other) {
        return other;
    }
    int on = PAD_PAGE;
    if (!is_about(p, 1064, 300, INSERT_LINE) || !is_about(p, 1064, 700, INSERT_LINE)) {
        return edit_page(p);
    }
    for (int i = 0; i < 4; i++) {
        int y = INSERT_LINES_Y + i * INSERT_H;
        if (!is_about(p, 90, y, INSERT_LINE) ||
            !is_about(p, 1050, y, INSERT_LINE) ||
            is_about(p, 1050, y + 2, INSERT_LINE)) {
            return edit_page(p);
        }
        on += is_lit(p, INSERT_ON_X, INSERT_ON_Y + i * INSERT_H) << i;
    }
    return on + (is_lit(p, INSERT_ON_X, ALL_ON_Y) ? PAD_ALL : 0) + (is_all(p) ? PAD_EVERY : 0);
}

void wave_copy(struct picture *p, uint32_t *rows) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    s61_assert(rows != NULL);

    const uint32_t *pixels = (const uint32_t *)(uintptr_t)p->pixels;
    if (!p->turned) {
        for (int y = 0; y < WAVE_MPC_H; y++) {
            window_read(rows + y * WAVE_MPC_W,
                        pixels + (WAVE_MPC_Y + y) * WAVE_MPC_W,
                        WAVE_MPC_W);
        }
    } else {  // a row lies across the memory
        uint32_t line[WAVE_MPC_H];
        for (int x = 0; x < WAVE_MPC_W; x++) {
            window_read(line,
                        pixels + (WAVE_MPC_W - 1 - x) * MPC_H + WAVE_MPC_Y,
                        WAVE_MPC_H);
            for (int y = 0; y < WAVE_MPC_H; y++) {
                rows[y * WAVE_MPC_W + x] = line[y];
            }
        }
    }
    for (int i = 0; i < WAVE_MPC_H * WAVE_MPC_W; i++) {
        rows[i] &= 0xFFFFFFU;
    }
}

static int apart(uint32_t a, uint32_t b) {
    int most = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        int d = abs((int)((a >> shift) & 255U) - (int)((b >> shift) & 255U));
        if (d > most) {
            most = d;
        }
    }
    s61_assert(most >= 0);
    s61_assert(most <= 255);
    return most;
}

static const uint32_t line_color[2] = {0x2DD06C, 0xD31145};
static const uint32_t tag_color[2] = {0x299B56, 0x9E163A};

// A marker, 0 = the start, 1 = the end: a line through the whole height and a half-transparent
// square to the right of it, or to the left. The sound can cover the one, the edge of the screen
// the other. Returns its place, or -1.
static int find_marker(const uint32_t *rows, int end) {
    s61_assert(rows != NULL);
    s61_assert(end == 0 || end == 1);

    const int top = end ? END_TAG : START_TAG;
    for (int x = 0; x < WAVE_MPC_W; x++) {
        int hits = 0;
        for (int y = 0; y < WAVE_SAMPLE_H; y += 4) {
            hits += rows[y * WAVE_MPC_W + x] == line_color[end];
        }
        if (hits >= 15) {
            return x;
        }
    }
    int run = 0;
    for (int x = 0; x < WAVE_MPC_W; x++) {
        int hits = 0;
        for (int y = top + 6; y < top + 48; y += 6) {
            hits += apart(rows[y * WAVE_MPC_W + x], tag_color[end]) < 12;
        }
        run = hits >= 2 ? run + 1 : 0;
        if (run == 5 && !end) {
            return x < 20 ? 0 : x - 4;  // at the very left the sound can cover its first pixels
        }
        if (run != 0 && end && x == WAVE_MPC_W - 1) {
            return x;
        }
    }
    return -1;
}

// The MPC does not always draw all of a curve: a straight line goes over what is missing, and
// each column reaches the one before.
static void join_curve(struct wave *w) {
    s61_assert(w != NULL);

    int before = -1;
    for (int i = 0; i < WAVE_COLUMNS; i++) {
        if (w->up[i] == NOTHING) {
            continue;
        }
        for (int k = before + 1; k < i; k++) {
            int from = before < 0 ? i : before;
            int part = before < 0 ? 0 : k - before;
            int whole = before < 0 ? 1 : i - before;
            s61_assert(whole > 0);
            w->up[k] = (short)(w->up[from] + (w->up[i] - w->up[from]) * part / whole);
            w->down[k] = (short)(w->down[from] + (w->down[i] - w->down[from]) * part / whole);
        }
        before = i;
    }
    for (int k = before + 1; k < WAVE_COLUMNS && before >= 0; k++) {
        w->up[k] = w->up[before];
        w->down[k] = w->down[before];
    }
    for (int i = 1; i < WAVE_COLUMNS && before >= 0; i++) {
        if (-w->down[i] > w->up[i - 1]) {
            w->down[i] = (short)-w->up[i - 1];
        }
        if (w->up[i] < -w->down[i - 1]) {
            w->up[i] = (short)-w->down[i - 1];
        }
    }
}

static int wave_pixel_ignored(
    uint32_t p, int row, int x, int oscillator, const int at_x[2], int loop_x) {
    s61_assert(at_x != NULL);
    s61_assert(x >= 0);
    s61_assert(x < WAVE_MPC_W);

    if (oscillator && (((p >> 16) & 255U) < 120U || ((p >> 8) & 255U) > 90U)) {
        return 1;  // the area under the curve, the dots
    }
    if (row == LINE && p == 0U) {
        return 1;
    }
    if (!oscillator && row >= 200 && row <= 212 && x > 560 && x < 720) {
        return 1;  // the dots that count the layers
    }
    if (!oscillator && (p == line_color[0] || p == line_color[1])) {
        return 1;
    }
    if (at_x[0] >= 0 && x >= at_x[0] && x < at_x[0] + TAG_W &&
        row >= START_TAG && row <= START_TAG + TAG_H) {
        return 1;
    }
    if (at_x[1] >= 0 && x <= at_x[1] && x > at_x[1] - TAG_W &&
        row >= END_TAG && row <= END_TAG + TAG_H) {
        return 1;
    }
    if (loop_x < WAVE_MPC_W &&
        (row < LOOP_BAR_H || p == LOOP_BAR || apart(p, LOOP_LINE) < NEAR ||
         (x >= loop_x && x < loop_x + TAG_W && row >= LOOP_TAG && row <= LOOP_TAG + TAG_H))) {
        return 1;
    }
    return 0;
}

static void wave_scan_channel(
    const uint32_t *rows, int c, int height, int oscillator, const int at_x[2], int loop_x,
    short first[WAVE_MPC_W], short last[WAVE_MPC_W], short white[WAVE_MPC_W]) {
    s61_assert(rows != NULL);
    s61_assert(c == 0 || c == 1);
    s61_assert(height > 0);
    s61_assert(height <= WAVE_MPC_H);

    // Row by row, as it lies in memory. Nearly all of it is background.
    for (int y = 0; y < height; y++) {
        int row = c * SECOND + y;
        const uint32_t *line = rows + row * WAVE_MPC_W;
        for (int x = 0; x < WAVE_MPC_W; x++) {
            uint32_t p = line[x];
            if (p == INSIDE || p == OUTSIDE ||
                apart(p, INSIDE) < NEAR || apart(p, OUTSIDE) < NEAR) {
                continue;
            }
            if (p == WHITE_LINE) {
                white[x]++;
            }
            if (wave_pixel_ignored(p, row, x, oscillator, at_x, loop_x)) {
                continue;
            }
            if (first[x] < 0) {
                first[x] = (short)y;
            }
            last[x] = (short)y;
        }
    }
}

static int wave_reduce_channel(
    struct wave *wave, int c, int height, int oscillator,
    const short first[WAVE_MPC_W], const short last[WAVE_MPC_W], const short white[WAVE_MPC_W]) {
    s61_assert(wave != NULL);
    s61_assert(height > 1);

    int any = 0;
    int middle = height / 2;
    s61_assert(middle > 0);
    for (int x = 0; x < WAVE_MPC_W; x++) {
        int column = x * WAVE_COLUMNS / WAVE_MPC_W;
        s61_assert(column >= 0);
        s61_assert(column < WAVE_COLUMNS);
        if (!oscillator && white[x] > height * 6 / 10) {  // where it plays now
            if (c == 0) {
                wave->head = column;
            }
            continue;
        }
        if (first[x] < 0) {
            continue;
        }
        any = 1;
        // An oscillator's curve can be on one side of the middle only: then one is negative.
        int up = (middle - first[x]) * 1000 / middle;
        int down = (last[x] - middle) * 1000 / middle;
        if (up > wave->up[column]) {
            wave->up[column] = (short)up;
        }
        if (down > wave->down[column]) {
            wave->down[column] = (short)down;
        }
    }
    return any;
}

static void wave_fill_gaps(struct wave *wave) {
    s61_assert(wave != NULL);

    for (int i = 0; i < WAVE_COLUMNS; i++) {
        if (wave->up[i] != NOTHING) {
            continue;
        }
        // No gap where a thin line is too faint for a moment.
        int next = i + 1;
        while (next < WAVE_COLUMNS && next < i + GAP && wave->up[next] == NOTHING) {
            next++;
        }
        int go_on = i > 0 && next < i + GAP && next < WAVE_COLUMNS;
        wave->up[i] = go_on ? wave->up[i - 1] : 0;
        wave->down[i] = go_on ? wave->down[i - 1] : 0;
    }
}

int wave_read(const uint32_t *rows, int kind, struct wave *wave) {
    s61_assert(rows != NULL);
    s61_assert(wave != NULL);
    s61_assert(kind >= 0);
    s61_assert(kind <= WAVE_STEREO);

    static short first[2][WAVE_MPC_W];
    static short last[2][WAVE_MPC_W];
    static short white[2][WAVE_MPC_W];
    int at_x[2] = {-1, -1};
    int black = 0;
    int any = 0;
    int oscillator = kind == WAVE_OSCILLATOR;

    memset(wave, 0, sizeof(*wave));
    if (!oscillator) {
        rows += (WAVE_SAMPLE_Y - WAVE_MPC_Y) * WAVE_MPC_W;
    }
    for (int i = 0; i < WAVE_COLUMNS; i++) {
        wave->up[i] = NOTHING;
        wave->down[i] = NOTHING;
    }
    wave->start = -1;
    wave->end = -1;
    wave->loop = -1;
    wave->head = -1;

    for (int k = 0; k < 2 && !oscillator; k++) {
        at_x[k] = find_marker(rows, k);
    }
    for (int x = 0; x < WAVE_MPC_W; x++) {
        black += rows[LINE * WAVE_MPC_W + x] == 0U;
    }
    int loop_x = 0;  // where the bar begins; it goes on to the end marker
    while (loop_x < WAVE_MPC_W &&
           (oscillator || rows[LOOP_BAR_Y * WAVE_MPC_W + loop_x] != LOOP_BAR)) {
        loop_x++;
    }
    if (loop_x < WAVE_MPC_W) {
        wave->loop = loop_x * WAVE_COLUMNS / WAVE_MPC_W;
    }

    // The black line lies between two channels, but also under the sound of one, which covers it.
    int channels = (kind == WAVE_STEREO ||
                    (kind == WAVE_SAMPLE && black > WAVE_MPC_W - 10)) ? 2 : 1;
    int height = oscillator ? WAVE_MPC_H : (channels == 2 ? HALF : WAVE_SAMPLE_H);
    memset(first, -1, sizeof(first));
    memset(white, 0, sizeof(white));

    for (int c = 0; c < channels; c++) {
        wave_scan_channel(rows, c, height, oscillator, at_x, loop_x, first[c], last[c], white[c]);
        any |= wave_reduce_channel(wave, c, height, oscillator, first[c], last[c], white[c]);
    }
    if (oscillator && any) {
        join_curve(wave);
    }
    wave_fill_gaps(wave);
    if (at_x[0] >= 0) {
        wave->start = at_x[0] * WAVE_COLUMNS / WAVE_MPC_W;
    }
    if (at_x[1] >= 0) {
        wave->end = at_x[1] * WAVE_COLUMNS / WAVE_MPC_W;
    }
    return any;
}
