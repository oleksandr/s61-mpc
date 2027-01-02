// See sequences.h. The digits are compared with those in sequence_digits.h, as meters.c does it
// for the numbers of the tracks. A field is read only when a few of its rows look different from
// before, because the MPC's display memory is slow.

#include "sequences.h"
#include "s61_assert.h"
#include "sequence_digits.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EMPTY 0
#define UNSURE (-1)
#define HOLDS (-2)

enum { FIELD_W = 100, FIELD_H = 32 };        /* the largest field with a number */
#define FIELD_ROWS 22
#define LABEL_FIELD_W 58
#define NAME_FROM_H_MAX 48

S61_STATIC_ASSERT(SEQUENCES == 128, "MPC supports 128 sequences");
S61_STATIC_ASSERT(SEQUENCE_ROWS == 8, "sequence list shows 8 rows");
S61_STATIC_ASSERT(SEQUENCE_PADS == 16, "pad grid has 16 pads");
S61_STATIC_ASSERT(FIELD_W >= LABEL_FIELD_W, "label field must fit shade buffer");
S61_STATIC_ASSERT(FIELD_H >= FIELD_ROWS, "row field must fit shade buffer");
S61_STATIC_ASSERT(NAMES > SONG_NAME, "SONG_NAME must fit within NAMES");

static uint32_t seen(struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    s61_assert(x >= 0);
    s61_assert(x < 1280);
    s61_assert(y >= 0);
    s61_assert(y < 800);
    ++p->looks;
    size_t idx = p->turned ?
        (size_t)(1279 - x) * 800 + (size_t)y : (size_t)y * 1280 + (size_t)x;
    return p->pixels[idx] & 0xFFFFFF;
}

static int off_by(uint32_t a, uint32_t b) {
    int sum = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        sum += abs((int)(a >> shift & 255) - (int)(b >> shift & 255));
    }
    return sum;
}

static int is_color(struct picture *p, int x, int y, uint32_t color) {
    return off_by(seen(p, x, y), color) <= 6;
}

#define BACK 0x171717                        /* MPC colors: between the panels, */
#define HEAD 0x242428                        /* the head of the list, and the pads, */
#define LINE 0x1E1D1E                        /* a row, */
#define MARKED 0xC7CDE1                      /* and the marked one */
#define KEY_FACE 0x2F2F34                    /* the keyboard */

static const int row_y[SEQUENCE_ROWS] = {
    195, 264, 333, 402, 471, 541, 610, 679
};                                           /* 2 above the digits */
static const int pad_y[4] = {577, 426, 274, 123};
#define PAD_X(i) (436 + 209 * ((i) % 4))
#define PAD_Y(i) pad_y[(i) / 4]

static int has_ink(struct picture *p, int x0, int x1, int y0, int y1, uint32_t behind) {
    s61_assert(p != NULL);
    s61_assert(x0 >= 0);
    s61_assert(x1 <= 1280);
    s61_assert(y0 >= 0);
    s61_assert(y1 <= 800);
    int found = 0;
    for (int y = y0; y < y1; y += 2) {
        for (int x = x0; x < x1; ++x) found += off_by(seen(p, x, y), behind) > 90;
    }
    return found >= 4;
}

int sequences_shown(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    // Title, field, space bar, and one place between keys: the MPC can still draw a part of the
    // list or of the pads over the rest.
    if (is_color(p, 20, 20, KEY_FACE) &&
        is_color(p, 1200, 20, KEY_FACE) &&
        is_color(p, 100, 250, MARKED) &&
        is_color(p, 400, 250, MARKED) &&
        is_color(p, 400, 740, KEY_FACE) &&
        (is_color(p, 20, 430, BACK) || is_color(p, 400, 430, BACK) ||
         is_color(p, 20, 700, BACK) || is_color(p, 330, 700, BACK))) {
        return SEQ_KEYBOARD;
    }
    // A window dims all of this, but the MPC also shows its Main page between sequences: tell the
    // two apart so the script knows which one to wait out.
    if (!is_color(p, 14, 130, HEAD) || !is_color(p, 230, 130, HEAD) ||
        !is_color(p, 415, 130, HEAD) || !is_color(p, 200, 98, BACK) ||
        !is_color(p, 6, 400, BACK) || !is_color(p, 428, 300, BACK) ||
        !is_color(p, 428, 650, BACK) || !is_color(p, 428, 725, BACK)) {
        int width = meters_main_width(p);
        return width == 0 ? SEQ_NOTHING : width == 1 ? SEQ_MAIN : SEQ_MAIN_WIDE;
    }
    for (int i = 0; i < SEQUENCE_ROWS; ++i) {
        if (!is_color(p, 14, row_y[i] + 10, LINE) && !is_color(p, 15, row_y[i] + 10, MARKED)) {
            return SEQ_NOTHING;
        }
    }
    // The heads of the columns: LENGTH in Next Sequence, BPM in Song.
    int length = has_ink(p, 270, 300, 138, 156, HEAD);
    int tempo = has_ink(p, 312, 340, 138, 156, HEAD);
    return length && !tempo ? SEQ_NEXT : tempo && !length ? SEQ_SONG : SEQ_NOTHING;
}

// ---------------------------------------------------------------- digits
static unsigned char shade[FIELD_H][FIELD_W]; /* 0-9 of the field looked at, */
static int shade_w;                           /* its width, */
static uint32_t shade_back;                   /* the color behind its text, */
static int differs[FIELD_H][FIELD_W];         /* and how far each point is from that */

// Returns UNSURE if something else reaches into the field, EMPTY if there is nothing in it, or 1.
// open: more text follows at the right, or ends where the field begins.
enum { CLOSED, RIGHT_OPEN, LEFT_OPEN };
static int read_shade(struct picture *p, int x0, int y0, int w, int h, int open) {
    s61_assert(p != NULL);
    s61_assert(w > 0);
    s61_assert(w <= FIELD_W);
    s61_assert(h > 0);
    s61_assert(h <= FIELD_H);
    int most = 0;
    shade_back = seen(p, x0, y0);
    shade_w = w;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            differs[y][x] = off_by(seen(p, x0 + x, y0 + y), shade_back);
            if (differs[y][x] > most) most = differs[y][x];
            int on_left = x == 0 && open != LEFT_OPEN;
            int on_other_edge = open != RIGHT_OPEN && (x == w - 1 || y == 0 || y == h - 1);
            if (differs[y][x] > 6 && (on_left || on_other_edge)) return UNSURE;
        }
    }
    if (most < 60) return most > 6 ? UNSURE : EMPTY;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int val = differs[y][x] * 10 / most;
            shade[y][x] = (unsigned char)(val > 9 ? 9 : val);
        }
    }
    return 1;
}

typedef struct {
    const char *const *shapes;               /* count * each */
    int count, each, top, w, h;
    int worst, lead;                         /* max error for match, and margin to next best */
    int height;                              /* of its field */
    int gap;                                 /* what stands this far behind is another text */
} Font;

static const Font row_font = {
    &row_shapes[0][0], 10, 2, ROW_TOP, ROW_W, ROW_H, 90, 120, FIELD_ROWS, 12
};
static const Font value_font = {
    &value_shapes[0][0], 10, 2, VALUE_TOP, VALUE_W, VALUE_H, 170, 60, FIELD_ROWS, 12
};
static const Font hold_font = {
    &hold_shapes[0][0], 4, 1, HOLD_TOP, HOLD_W, HOLD_H, 200, 60, FIELD_ROWS, 12
};
static const Font small_font = {
    &small_shapes[0][0], 10, 2, SMALL_TOP, SMALL_W, SMALL_H, 80, 25, 19, 100
};
static const Font label_font = {
    &label_shapes[0][0], 19, 2, LABEL_TOP, LABEL_W, LABEL_H, 70, 12, 17, 12
};
static const Font title_font = {
    &title_shapes[0][0], 10, 2, TITLE_TOP, TITLE_W, TITLE_H, 180, 80, 28, 12
};

static int shade_at(int y, int x, int from, int end, int h) {
    return x >= from && x < end && y >= 0 && y < h ? shade[y][x] : 0;
}

// The letter in columns from to end, or -1.
static int read_letter(const Font *font, int from, int end) {
    s61_assert(font != NULL);
    s61_assert(from >= 0);
    s61_assert(end >= from);
    s61_assert(end <= shade_w);
    int best = -1, best_off = 100000, next_off = 100000;
    if (end - from > font->w + 1) return -1;
    for (int letter = 0; letter < font->count; ++letter) {
        int letter_off = 100000;
        for (int k = 0; k < font->each * 9; ++k) {
            const char *shape = font->shapes[letter * font->each + k / 9];
            int off = 0, down = k % 9 / 3 - 1, right = k % 3 - 1;
            if (!shape) continue;
            // All of it counts, also what stands beside the shape.
            for (int y = -1; y <= font->h && off < letter_off; ++y) {
                for (int x = -1; x <= font->w; ++x) {
                    int in_box = x >= 0 && x < font->w && y >= 0 && y < font->h;
                    int there = in_box ? shape[y * font->w + x] - '0' : 0;
                    int got = shade_at(font->top + y + down, from + x + right,
                                       from, end, font->height);
                    off += abs(got - there);
                }
            }
            if (off < letter_off) letter_off = off;
        }
        if (letter_off < best_off) {
            next_off = best_off;
            best_off = letter_off;
            best = letter;
        } else if (letter_off < next_off) {
            next_off = letter_off;
        }
    }
    return best_off <= font->worst && next_off - best_off >= font->lead ? best : -1;
}

// The parts of the text up to the next gap.
#define PARTS_MAX 10
typedef struct { int from, end; } Part;

static int find_parts(Part parts[PARTS_MAX], const Font *font) {
    s61_assert(parts != NULL);
    s61_assert(font != NULL);
    s61_assert(shade_w <= FIELD_W);
    s61_assert(font->height <= FIELD_H);
    int count = 0, from = -1;
    for (int x = 0; x <= shade_w; ++x) {
        int ink = 0;
        for (int y = 0; y < font->height && x < shade_w; ++y) {
            ink = ink || shade[y][x] >= 3;
        }
        if (ink && from < 0) {
            if (count > 0 && x - parts[count - 1].end >= font->gap) return count;
            from = x;
        } else if (!ink && from >= 0) {
            if (count == PARTS_MAX) return 0;
            parts[count++] = (Part){from, x};
            from = -1;
        }
    }
    s61_assert(count >= 0);
    s61_assert(count <= PARTS_MAX);
    return count;
}

// How many separate marks a narrow part has: 1 = a point, 2 = a colon.
static int marks_in(Part part, int h) {
    s61_assert(part.from >= 0);
    s61_assert(part.end <= shade_w);
    s61_assert(h > 0);
    s61_assert(h <= FIELD_H);
    int marks = 0, was = 0;
    for (int y = 0; y < h; ++y) {
        int ink = 0;
        for (int x = part.from; x < part.end; ++x) ink = ink || shade[y][x] >= 3;
        marks += ink && !was;
        was = ink;
    }
    return marks;
}

static int number_of(const Font *font, const Part *parts, int count) {
    s61_assert(font != NULL);
    s61_assert(parts != NULL);
    int number = 0;
    if (count < 1 || count > 4) return UNSURE;
    for (int i = 0; i < count; ++i) {
        int digit = read_letter(font, parts[i].from, parts[i].end);
        if (digit < 0 || digit > 9) return UNSURE;
        number = number * 10 + digit;
    }
    return number;
}

// ---------------------------------------------------------------- fields
// A pad's text ends in "bars" or "BPM". The gap before that is no wider than between two digits,
// so the letters themselves have to be there; the last two of "bars" may touch. Returns the count
// of parts before them, or 0.
static int before_word(const Part *parts, int count, int bpm) {
    s61_assert(parts != NULL);
    s61_assert(count >= 0);
    static const struct { int letters, width[4]; } words[3] = {
        {4, {7, 7, 4, 7}}, {3, {7, 7, 12}}, {3, {9, 9, 12}}
    };
    for (int word = bpm ? 2 : 0; word < (bpm ? 3 : 2); ++word) {
        int before = count - words[word].letters;
        int same = before > 0;
        for (int i = 0; same && i < words[word].letters; ++i) {
            int width = parts[before + i].end - parts[before + i].from;
            same = width >= words[word].width[i] && width <= words[word].width[i] + 1;
        }
        if (same) return before;
    }
    return 0;
}

/* Texts: 12, length, 12: Verse, 2 or HOLD, 92.00. */
typedef enum { NUMBER, LENGTH, SEQUENCE, REPEATS, TEMPO } Kind;

static int read_field(struct picture *p, int x, int y, int w, const Font *font, Kind kind) {
    s61_assert(p != NULL);
    s61_assert(font != NULL);
    s61_assert(w > 0);
    s61_assert(w <= FIELD_W);
    Part parts[PARTS_MAX];
    int h = font->height;
    int open = kind == SEQUENCE ? RIGHT_OPEN : kind == LENGTH ? LEFT_OPEN : CLOSED;
    int state = read_shade(p, x, y, w, h, open);
    if (state != 1) return state;
    int count = find_parts(parts, font);
    if (font == &small_font) count = before_word(parts, count, kind == TEMPO);
    if (kind == NUMBER || kind == LENGTH) return number_of(font, parts, count);
    if (kind == REPEATS) {
        int same = 0;
        while (count == 4 && same < 4 &&
               read_letter(&hold_font, parts[same].from, parts[same].end) == same) {
            ++same;
        }
        if (same == 4) return HOLDS;
        return number_of(font, parts, count);
    }
    int point = 0;
    int max_dot_w = font == &small_font ? 2 : 3;
    while (point < count && parts[point].end - parts[point].from > max_dot_w) ++point;
    if (kind == SEQUENCE) {
        return point < count && marks_in(parts[point], h) == 2 ?
            number_of(font, parts, point) : UNSURE;
    }
    if (count - point != 3 || marks_in(parts[point], h) != 1) return UNSURE; // TEMPO
    int whole = number_of(font, parts, point);
    int rest = number_of(font, parts + point + 1, 2);
    return whole < 1 || rest < 0 ? UNSURE : whole * 100 + rest;
}

// The label of a pad: S and the number of the sequence, or the bank and the number of the pad.
// The letter is brighter than the digits, so those have to be told apart from their own brightest
// point.
static int read_label(struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(x >= 0);
    s61_assert(y >= 0);
    Part parts[PARTS_MAX];
    int h = label_font.height;
    int state = read_shade(p, x, y, LABEL_FIELD_W, h, CLOSED);
    int most = 0;
    if (state != 1 || find_parts(parts, &label_font) < 1) return state == 1 ? UNSURE : state;
    int bank = read_letter(&label_font, parts[0].from, parts[0].end) - 10;
    int from = parts[0].end + 1;
    for (int row = 0; row < h; ++row) {
        for (int i = from; i < LABEL_FIELD_W; ++i) {
            if (differs[row][i] > most) most = differs[row][i];
        }
    }
    if (bank < 0 || most < 60) return UNSURE;
    for (int row = 0; row < h; ++row) {
        for (int i = 0; i < LABEL_FIELD_W; ++i) {
            int val = i < from ? 0 : differs[row][i] * 10 / most;
            shade[row][i] = (unsigned char)(val > 9 ? 9 : val);
        }
    }
    int pad = number_of(&label_font, parts, find_parts(parts, &label_font));
    if (pad < 1 || (bank < 8 && pad > SEQUENCE_PADS) || pad > SEQUENCES) return UNSURE;
    return bank < 8 ? bank * SEQUENCE_PADS + pad : pad;
}

typedef struct { uint32_t rows; int value, times; } Cell;
enum { NUMBER_CELL, SEQUENCE_CELL, REPEATS_CELL, BARS_CELL, TEMPO_CELL, ROW_CELLS };
enum { LABEL_CELL, NAME_CELL, PAD_BARS_CELL, PAD_TEMPO_CELL, PAD_CELLS };
static Cell row_cells[SEQUENCE_ROWS][ROW_CELLS];
static Cell pad_cells[SEQUENCE_PADS][PAD_CELLS];
static Cell title_cells[3];
static int turn, asked, moving;              /* one cell a look is read in any case */

static uint32_t look_over(struct picture *p, int x, int y, int w, int h) {
    s61_assert(p != NULL);
    s61_assert(w > 0);
    s61_assert(h > 0);
    uint32_t hash = 2166136261u;
    for (int row = 2; row < h; row += 4) {
        for (int i = 0; i < w; ++i) {
            hash = (hash ^ seen(p, x + i, y + row)) * 16777619u;
        }
    }
    return hash;
}

// 1 if the cell has to be read: it looks different, was read once only or not at all, or its turn
// has come.
static int is_due(Cell *cell, uint32_t rows) {
    s61_assert(cell != NULL);
    int due = cell->rows != rows || cell->times < 2 || cell->value == UNSURE || asked == turn;
    ++asked;
    if (cell->rows != rows) cell->times = 0;
    cell->rows = rows;
    return due;
}

static void keep(Cell *cell, int value) {
    s61_assert(cell != NULL);
    cell->times = cell->times > 0 && cell->value == value ? 2 : 1;
    cell->value = value;
    moving = moving || cell->times < 2;
}

// 1 if the value is there in two looks. A field that cannot be read is no value.
static int look_at_field(
    struct picture *p,
    Cell *cell,
    int x,
    int y,
    int w,
    const Font *font,
    Kind kind)
{
    s61_assert(p != NULL);
    s61_assert(cell != NULL);
    s61_assert(font != NULL);
    if (is_due(cell, look_over(p, x, y, w, font->height))) {
        keep(cell, read_field(p, x, y, w, font, kind));
    }
    return cell->times == 2 && cell->value != UNSURE;
}

// ---------------------------------------------------------------- names
static struct name_picture names[NAMES], first_look[SEQUENCE_PADS + 1];
static unsigned char is_new[NAMES], is_there[NAMES];

// White text as a picture in the size of the S61's own. scale: in thousandths. base: the row its
// letters stand on. Returns 0 if there is none, which Song shows as "-" and Next Sequence as
// nothing at all (blank), or -1 if something else is in the way.
static int read_name(
    struct picture *p,
    int x0,
    int y0,
    int w,
    int h,
    int base,
    int scale,
    int blank,
    struct name_picture *name)
{
    s61_assert(p != NULL);
    s61_assert(name != NULL);
    s61_assert(w > 0);
    s61_assert(w <= NAME_FROM_W);
    s61_assert(h > 0);
    s61_assert(h <= NAME_FROM_H_MAX);
    s61_assert(scale > 0);

    static int ink[NAME_FROM_H_MAX][NAME_FROM_W];
    int most = 0, last = -1, high = h, low = 0;
    uint32_t back = seen(p, x0, y0);
    int dark = (int)(back >> 8 & 255);
    memset(name, 0, sizeof *name);
    if (dark > 200) return -1;               // no white text on that
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint32_t c = seen(p, x0 + x, y0 + y);
            int level = ((int)(c >> 8 & 255) - dark) * 255 / (255 - dark);
            if ((x == 0 || y == 0 || y == h - 1) && off_by(c, back) > 6) return -1;
            ink[y][x] = level < 0 ? 0 : level;
            if (level > most) most = level;
            if (level > 60) {
                if (x > last) last = x;
                if (y < high) high = y;
                low = y;
            }
        }
    }
    if (last < 0) return blank && most < 20 ? 0 : -1;
    if (most < 200) return -1;               // something dims it
    if (low - high < 3 && last < 14) return 0; // the "-" of an empty pad in Song
    if (y0 + low < base - 2) return -1;      // MPC is drawing: letters without lower half
    int scaled_w = (last + 2) * scale / 1000 + 1;
    name->w = scaled_w < NAME_W ? scaled_w : NAME_W;
    // Each point of the small picture is the mean of what it covers, in thousandths of a point.
    int step = 1000000 / scale;
    for (int y = 0; y < NAME_H; ++y) {
        for (int x = 0; x < name->w; ++x) {
            int top = (base - y0) * 1000 + (y - NAME_BASE) * step;
            int left = x * step, sum = 0;
            for (int v = 0; v < 4; ++v) {
                for (int u = 0; u < 4; ++u) {
                    int from_y = (top + (2 * v + 1) * step / 8) / 1000;
                    int from_x = (left + (2 * u + 1) * step / 8) / 1000;
                    if (top >= 0 && from_y < h && from_x < w) sum += ink[from_y][from_x];
                }
            }
            int level = (sum * 5 / 4 / 16 * 15 + 127) / 255; // thin letters lose weight
            if (level > 15) level = 15;
            name->ink[y][x / 2] |= (unsigned char)(x % 2 ? level : level << 4);
        }
    }
    return 1;
}

static int look_at_name(
    struct picture *p,
    Cell *cell,
    int which,
    int x,
    int y,
    int w,
    int h,
    int base,
    int scale,
    int blank)
{
    s61_assert(p != NULL);
    s61_assert(cell != NULL);
    s61_assert(which >= 0);
    s61_assert(which <= SEQUENCE_PADS);
    if (!is_due(cell, look_over(p, x, y, w, h))) {
        return cell->times == 2 && cell->value != UNSURE;
    }
    struct name_picture now;
    int found = read_name(p, x, y, w, h, base, scale, blank, &now);
    if (found == 1 && memcmp(&now, &first_look[which], sizeof now) != 0) cell->times = 0;
    first_look[which] = now;
    keep(cell, found == 1 ? 1 : found == 0 ? EMPTY : UNSURE);
    return cell->times == 2 && cell->value != UNSURE;
}

static void take_name(int which, const struct name_picture *name, int named) {
    s61_assert(which >= 0);
    s61_assert(which < NAMES);
    s61_assert(name != NULL);
    static const struct name_picture none;
    name = named ? name : &none;
    if (is_there[which] && memcmp(&names[which], name, sizeof *name) == 0) return;
    names[which] = *name;
    is_there[which] = 1;
    is_new[which] = 1;
}

int sequences_name(struct name_picture *name) {
    s61_assert(name != NULL);
    for (int i = 0; i < NAMES; ++i) {
        if (!is_new[i]) continue;
        is_new[i] = 0;
        *name = names[i];
        return i;
    }
    return -1;
}

void sequences_forget(void) {
    memset(row_cells, 0, sizeof row_cells);
    memset(pad_cells, 0, sizeof pad_cells);
    memset(title_cells, 0, sizeof title_cells);
    memset(is_there, 0, sizeof is_there);
    memset(is_new, 0, sizeof is_new);
}

// ---------------------------------------------------------------- the two screens
static void look_at_next(struct picture *p, struct sequence_view *view) {
    s61_assert(p != NULL);
    s61_assert(view != NULL);
    for (int i = 0; i < SEQUENCE_ROWS; ++i) {
        struct sequence_row *row = &view->row[i];
        Cell *cell = row_cells[i];
        int y = row_y[i];
        int marked = is_color(p, 15, y + 10, MARKED);
        int number = look_at_field(p, &cell[NUMBER_CELL], 16, y, 46, &row_font, NUMBER);
        int bars = look_at_field(p, &cell[BARS_CELL], 257, y, 46, &value_font, LENGTH);
        int tempo = look_at_field(p, &cell[TEMPO_CELL], 334, y, 84, &value_font, TEMPO);
        if (!number || cell[NUMBER_CELL].value < 1 || cell[NUMBER_CELL].value > SEQUENCES) {
            continue;
        }
        row->number = cell[NUMBER_CELL].value;
        // One that is not used has no bars or tempo.
        row->bars = bars && cell[BARS_CELL].value > 0 ? cell[BARS_CELL].value : -1;
        row->tempo = tempo && cell[TEMPO_CELL].value > 0 ? cell[TEMPO_CELL].value : -1;
        if (marked) view->current = row->number;
    }
}

static void look_at_steps(struct picture *p, struct sequence_view *view) {
    s61_assert(p != NULL);
    s61_assert(view != NULL);
    for (int i = 0; i < SEQUENCE_ROWS; ++i) {
        struct sequence_row *row = &view->row[i];
        Cell *cell = row_cells[i];
        int y = row_y[i];
        int marked = is_color(p, 15, y + 10, MARKED);
        int all = look_at_field(p, &cell[NUMBER_CELL], 16, y, 41, &row_font, NUMBER);
        if (all && cell[NUMBER_CELL].value == EMPTY) {
            // END OF SONG, once. Only the row after a step or the very first one can have it.
            if (view->end == 0 &&
                has_ink(p, 143, 290, y + 2, y + 18, LINE) &&
                (i == 0 || view->row[i - 1].number > 0)) {
                view->end = i == 0 ? 1 : view->row[i - 1].number + 1;
            }
            continue;
        }
        all &= look_at_field(p, &cell[SEQUENCE_CELL], 57, y, 50, &value_font, SEQUENCE);
        all &= look_at_field(p, &cell[REPEATS_CELL], 217, y, 66, &value_font, REPEATS);
        int bars = look_at_field(p, &cell[BARS_CELL], 364, y, 54, &value_font, NUMBER);
        if (!all || cell[NUMBER_CELL].value < 1 ||
            cell[SEQUENCE_CELL].value < 1 || cell[SEQUENCE_CELL].value > SEQUENCES ||
            cell[REPEATS_CELL].value == EMPTY) {
            continue;
        }
        row->number = cell[NUMBER_CELL].value;
        row->sequence = cell[SEQUENCE_CELL].value;
        row->repeats = cell[REPEATS_CELL].value == HOLDS ? 0 : cell[REPEATS_CELL].value;
        row->bars = bars && cell[BARS_CELL].value > 0 ? cell[BARS_CELL].value : -1;
        if (marked) view->current = row->number;
    }
    // The number of the song, and its name.
    if (look_at_field(p, &title_cells[0], 17, 58, 35, &title_font, NUMBER) &&
        title_cells[0].value >= 1 && title_cells[0].value <= 32) {
        view->song = title_cells[0].value;
        if (look_at_name(p, &title_cells[1], SEQUENCE_PADS, 48, 55, 470, 35, 81, 630, 0)) {
            take_name(SONG_NAME, &first_look[SEQUENCE_PADS], title_cells[1].value);
        }
    }
}

static void look_at_pads(struct picture *p, struct sequence_view *view, int song) {
    s61_assert(p != NULL);
    s61_assert(view != NULL);
    for (int i = 0; i < SEQUENCE_PADS; ++i) {
        Cell *cell = pad_cells[i];
        int x = PAD_X(i), y = PAD_Y(i), bars = 0, tempo = 0;
        Cell *label = &cell[LABEL_CELL];
        if (is_due(label, look_over(p, x + 6, y + 14, LABEL_FIELD_W, label_font.height))) {
            keep(label, read_label(p, x + 6, y + 14));
        }
        // The same place in every bank: that is a second check of the number.
        if (label->times < 2 || label->value < 1 || (label->value - 1) % SEQUENCE_PADS != i) {
            continue;
        }
        int named = song ?
            look_at_name(p, &cell[NAME_CELL], i, x + 13, y + 41, 183, 30, y + 63, 780, 0) :
            look_at_name(p, &cell[NAME_CELL], i, x + 13, y + 97, 183, 42, y + 127, 617, 1);
        if (song) {
            bars = look_at_field(p, &cell[PAD_BARS_CELL], x + 10, y + 74, 88, &small_font, NUMBER);
            tempo = look_at_field(
                p, &cell[PAD_TEMPO_CELL], x + 10, y + 102, 100, &small_font, TEMPO);
        }
        if (!named) continue;
        view->pad[i].number = cell[LABEL_CELL].value;
        view->pad[i].named = cell[NAME_CELL].value;
        view->pad[i].bars = song && bars && cell[PAD_BARS_CELL].value > 0 ?
            cell[PAD_BARS_CELL].value : -1;
        view->pad[i].tempo = song && tempo && cell[PAD_TEMPO_CELL].value > 0 ?
            cell[PAD_TEMPO_CELL].value : -1;
        take_name(view->pad[i].number - 1, &first_look[i], view->pad[i].named);
    }
}

int sequences_look(struct picture *p, struct sequence_view *view) {
    s61_assert(p != NULL);
    s61_assert(view != NULL);
    static int last_screen;
    struct sequence_view now;
    memset(&now, 0, sizeof now);
    now.screen = sequences_shown(p);
    if (now.screen != last_screen) {
        // The cells of one screen are something else on the other.
        memset(row_cells, 0, sizeof row_cells);
        memset(pad_cells, 0, sizeof pad_cells);
        memset(title_cells, 0, sizeof title_cells);
        last_screen = now.screen;
    }
    moving = 0;
    asked = 0;
    if (now.screen == SEQ_NEXT) look_at_next(p, &now);
    if (now.screen == SEQ_SONG) look_at_steps(p, &now);
    if (now.screen == SEQ_NEXT || now.screen == SEQ_SONG) {
        look_at_pads(p, &now, now.screen == SEQ_SONG);
    }
    turn = asked > 0 ? (turn + 1) % asked : 0;
    int result = moving ? SEQ_AGAIN : 0;
    for (int i = 0; i < NAMES; ++i) result |= is_new[i] ? SEQ_NAMES : 0;
    if (memcmp(&now, view, sizeof now) != 0) result |= SEQ_CHANGED;
    *view = now;
    return result;
}

// ---------------------------------------------------------------- for the script
// The first sequence with the same name, from 1, 0 if it has none, or -1 if not read yet.
static int name_like(int which) {
    s61_assert(which >= 0);
    s61_assert(which < NAMES);
    if (!is_there[which]) return -1;
    if (names[which].w == 0) return 0;
    for (int i = 0; i < which; ++i) {
        if (is_there[i] && memcmp(&names[i], &names[which], sizeof names[i]) == 0) return i + 1;
    }
    return which + 1;
}

// return { screen = "song", current = 1, finish = 3, song = 1,
//   rows = { number, sequence, repeats, bars, tempo, ... },
//   pads = { number, name, bars, tempo, ... } }
// screen: next, song, keys, main, wide or none. A name is the number of the first sequence with
// that name, 0 = none, -1 = not read yet. Tempos are in hundredths, and -1 is a value that could
// not be read.
int sequences_write(const char *path, const struct sequence_view *view) {
    s61_assert(path != NULL);
    s61_assert(view != NULL);
    s61_assert(view->screen >= SEQ_NOTHING);
    s61_assert(view->screen <= SEQ_MAIN_WIDE);
    static const char *const screens[] = {"none", "next", "song", "keys", "main", "wide"};
    char new_path[300];
    int path_len = snprintf(new_path, sizeof new_path, "%s.new", path);
    if (path_len < 0 || (size_t)path_len >= sizeof new_path) return 0;
    FILE *f = fopen(new_path, "w");
    if (!f) return 0;
    int good = fprintf(
        f,
        "return { screen = \"%s\", current = %d, finish = %d, song = %d,\nrows = {",
        screens[view->screen],
        view->current,
        view->end,
        view->song) > 0;
    for (int i = 0; good && i < SEQUENCE_ROWS; ++i) {
        const struct sequence_row *row = &view->row[i];
        if (row->number) {
            good = fprintf(
                f,
                " %d, %d, %d, %d, %d,",
                row->number,
                row->sequence,
                row->repeats,
                row->bars,
                row->tempo) > 0;
        }
    }
    good = good && fprintf(f, " },\npads = {") > 0;
    for (int i = 0; good && i < SEQUENCE_PADS; ++i) {
        if (view->pad[i].number) {
            good = fprintf(
                f,
                " %d, %d, %d, %d,",
                view->pad[i].number,
                name_like(view->pad[i].number - 1),
                view->pad[i].bars,
                view->pad[i].tempo) > 0;
        }
    }
    good = good && fprintf(f, " } }\n") > 0;
    good = fclose(f) == 0 && good;
    return good && rename(new_path, path) == 0;
}
