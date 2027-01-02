#include "meters.h"
#include "s61_assert.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 1280
#define HEIGHT 800
#define STRIP_STEP 159
#define COLOR_COLUMN 84                      /* colored line on top of first strip's header, */
#define COLOR_ROW 3                          /* beside handle hanging into strips 4 and 5 */
#define BOTTOM_ROW 651                       /* the row under the bars */
#define TAB_ROW 741
#define SHIFT_MAX 8

#define NUMBER_X 30                          /* where a strip's number can be, right of icon */
#define NUMBER_W 42
#define NUMBER_Y 18
#define DIGIT_H 14
#define DIGIT_W 12
#define WORST_MATCH 220                      /* a digit that fits seldom differs by > 180 */
#define BEST_LEAD 40                         /* next best one differs by 49 more */

S61_STATIC_ASSERT(WIDTH == 1280, "MPC screen width is 1280");
S61_STATIC_ASSERT(HEIGHT == 800, "MPC screen height is 800");
S61_STATIC_ASSERT(METER_STRIPS == 8, "Track Mixer displays 8 strips");
S61_STATIC_ASSERT(METER_FULL == 508, "full meter bar height is 508 rows");
S61_STATIC_ASSERT(LANES_MAX > 0, "arrange lane capacity must be positive");
S61_STATIC_ASSERT(LANE_CELLS > 0, "lane cell count must be positive");
S61_STATIC_ASSERT(NUMBER_W >= DIGIT_W, "number field must fit a digit");

static const int columns[2] = { 64, 99 };    /* inside the first strip's two bars */

static uint32_t look(struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    s61_assert(x >= 0);
    s61_assert(x < WIDTH);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    ++p->looks;
    size_t at = p->turned ?
        (size_t)(WIDTH - 1 - x) * HEIGHT + (size_t)y : (size_t)y * WIDTH + (size_t)x;
    return p->pixels[at] & 0xFFFFFF;
}

static int red(uint32_t c) { return (int)(c >> 16); }
static int green(uint32_t c) { return (int)(c >> 8 & 255); }
static int blue(uint32_t c) { return (int)(c & 255); }

static int near(uint32_t c, int r, int g, int b) {
    return abs(red(c) - r) <= 3 && abs(green(c) - g) <= 3 && abs(blue(c) - b) <= 3;
}

static int distance(uint32_t a, uint32_t b) {
    return abs(red(a) - red(b)) + abs(green(a) - green(b)) + abs(blue(a) - blue(b));
}

// A strip with a track has a colored header; an empty place is dark gray or black.
static int has_track(uint32_t color) {
    return red(color) > 60 || green(color) > 60 || blue(color) > 60;
}

// 1 if a tab of the Track Mixer, 0-3, is the one marked, with nothing over it.
static int tab_marked(struct picture *p, int tab) {
    s61_assert(p != NULL);
    s61_assert(tab >= 0);
    s61_assert(tab < 4);
    // The red line over that tab, the gray ones over the others, black between them.
    if (!near(look(p, 212, TAB_ROW), 0, 0, 0)) {
        return 0;
    }
    for (int t = 0; t < 4; ++t) {
        uint32_t line = look(p, 106 + 213 * t, TAB_ROW);
        if (t == tab ? !near(line, 211, 17, 69) : !near(line, 36, 36, 40)) {
            return 0;
        }
    }
    return 1;
}

// 1 if the strips stand in their places. gaps: there can be an empty place before a strip.
static int in_place(struct picture *p, int gaps) {
    s61_assert(p != NULL);
    s61_assert(gaps == 0 || gaps == 1);
    // Two black pixels to the right of each track, a pixel or two apart from page to page, and 5
    // further right at the end, where the outputs are. While dragged sideways they move elsewhere.
    int tracks = 0;
    for (int s = 0; s < METER_STRIPS - 1; ++s) {
        if (!has_track(look(p, COLOR_COLUMN + s * STRIP_STEP, COLOR_ROW))) {
            if (gaps) {
                continue;
            }
            break;
        }
        ++tracks;
        int black = 0;
        for (int x = 158; x <= 167; ++x) {
            black += look(p, x + s * STRIP_STEP, 400) == 0;
        }
        if (black < 1 || black > 4) {
            return 0;
        }
    }
    return tracks > 0;
}

int meters_mixer_shown(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    return tab_marked(p, 0) && in_place(p, 0);
}

// How high a bar reaches; full: how many rows it has at +6 dB. The fader's line can cross it and
// a peak line can hang over it, but both are thinner than 6 rows, so two rows 6 apart that have
// the color belong to the bar. The search comes from above: while drawing, part can be missing.
static int bar_level(struct picture *p, int x, int bottom, int full, uint32_t color) {
    s61_assert(p != NULL);
    s61_assert(full > 0);
    s61_assert(bottom >= full + 2);
    s61_assert(bottom < HEIGHT);
    int top = bottom;
    for (int row = bottom - full - 2; row <= bottom - 9; row += 11) {
        if (look(p, x, row) == color && look(p, x, row + 6) == color) {
            top = row;
            break;
        }
    }
    for (int row = top - 1; row >= bottom - full && top - row <= 6; --row) {
        if (look(p, x, row) == color) {
            top = row;
        }
    }
    // The 3 rows that are always drawn are the "inf" line.
    int level = bottom - top;
    level = level <= 3 ? 0 : level > full ? full : level;
    int scaled = (level * METER_FULL + full / 2) / full;
    s61_assert(scaled >= 0);
    s61_assert(scaled <= METER_FULL);
    return scaled;
}

// ---------------------------------------------------------------- track numbers
// The digits of the track numbers as the Track Mixer draws them, 0 = background to 9 = letter.
static const char digits[10][14][13] = {
    { "001699720000", "029999996000", "089976999300", "399200089600", "696000039900",
      "795000029910", "895000019910", "894000019910", "895000029910", "796000029910",
      "698000049900", "299600299600", "089999999200", "007999991000" },
    { "000167100000", "004999200000", "179999200000", "899689200000", "492089200000",
      "000089200000", "000089200000", "000089200000", "000089200000", "000089200000",
      "000089200000", "000089200000", "000089200000", "000089200000" },
    { "269998300000", "799999950000", "787689992000", "000002992000", "000001893000",
      "000002992000", "000007971000", "000079920000", "000699200000", "005993000000",
      "049930000000", "499300000000", "899999996000", "899999996000" },
    { "058999610000", "599999981000", "497657996000", "000000697000", "000000597000",
      "000003995000", "029999971000", "029999982000", "001114997100", "000000398100",
      "000000398100", "100000798100", "699999994000", "699999970000" },
    { "000376100000", "000796000000", "002992000000", "005970000000", "018940000000",
      "039810451000", "069601893000", "189201893000", "497001893000", "797556997400",
      "899999999700", "788888999700", "000001893000", "000001893000" },
    { "177777776100", "299999998100", "299888887100", "395000000000", "395000000000",
      "494477510000", "499999994000", "499888998100", "000000399100", "000000189200",
      "000000189100", "100000798100", "699999995000", "699999960000" },
    { "000488875100", "028999999200", "089975567100", "399200000000", "796000000000",
      "894477610000", "899999996000", "899878999200", "893000089500", "894000069700",
      "696000069600", "299400399500", "079999998100", "007999981000" },
    { "677777773000", "899999994000", "788888994000", "000000893000", "000003981000",
      "000008940000", "000039910000", "000079500000", "000299100000", "000696000000",
      "001892000000", "006970000000", "018930000000", "049810000000" },
    { "001688860000", "049999999300", "299976899820", "399300039920", "398200029930",
      "299700179820", "049999999400", "049999999300", "299821399820", "598100028940",
      "697000018940", "499500069930", "289999999700", "038999997100" },
    { "003898500000", "069999982000", "399867997000", "796000299200", "894000079500",
      "794000059600", "799300389700", "299999999800", "038999889700", "000000069600",
      "000000189500", "000000799200", "399999996000", "499999940000" },
};

// The digit in columns from to end of a number, or -1.
static int read_digit(int shade[DIGIT_H][NUMBER_W], int from, int end) {
    s61_assert(shade != NULL);
    s61_assert(from >= 0);
    s61_assert(end >= from);
    s61_assert(end <= NUMBER_W);
    int best = -1, best_off = 100000, next_off = 100000;
    if (end - from > DIGIT_W) {
        return -1;
    }
    for (int digit = 0; digit < 10; ++digit) {
        int digit_off = 100000;
        for (int shift = -1; shift <= 1; ++shift) {
            int off = 0;
            for (int y = 0; y < DIGIT_H; ++y) {
                for (int x = 0; x < DIGIT_W; ++x) {
                    int at = from + x - shift;
                    int got = at >= from && at < end ? shade[y][at] : 0;
                    off += abs(got - (digits[digit][y][x] - '0'));
                }
            }
            if (off < digit_off) digit_off = off;
        }
        if (digit_off < best_off) {
            next_off = best_off;
            best_off = digit_off;
            best = digit;
        } else if (digit_off < next_off) {
            next_off = digit_off;
        }
    }
    return best_off <= WORST_MATCH && next_off - best_off >= BEST_LEAD ? best : -1;
}

// How far strips are right of their usual place: 4 at the end of the mixer, for the outputs.
static int strips_shift(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    int x = 158;
    while (x < 167 && look(p, x, 400) != 0) {
        ++x;
    }
    return x >= 164 ? 4 : 0;
}

// The number in a strip's header, or 0. Track's color, or black/white on the track's color.
static int read_number(struct picture *p, int s) {
    s61_assert(p != NULL);
    s61_assert(s >= 0);
    s61_assert(s < METER_STRIPS);
    int shade[DIGIT_H][NUMBER_W], most = 0, number = 0, from = -1;
    int left = NUMBER_X + strips_shift(p);
    uint32_t behind = look(p, s * STRIP_STEP + 100, 12);
    for (int y = 0; y < DIGIT_H; ++y) {
        for (int x = 0; x < NUMBER_W; ++x) {
            shade[y][x] = distance(look(p, s * STRIP_STEP + left + x, NUMBER_Y + y), behind);
            if (shade[y][x] > most) most = shade[y][x];
        }
    }
    if (most < 60) {
        return 0;
    }
    for (int x = 0; x <= NUMBER_W; ++x) {
        int part = 0;                        // of a digit
        for (int y = 0; y < DIGIT_H && x < NUMBER_W; ++y) {
            part = part || shade[y][x] * 3 >= most;
            int val = shade[y][x] * 10 / most;
            shade[y][x] = val > 9 ? 9 : val;
        }
        if (part && from < 0) {
            from = x;
        } else if (!part && from >= 0) {
            int digit = read_digit(shade, from, x);
            if (digit < 0 || number > 99) {
                return 0;
            }
            number = number * 10 + digit;
            from = -1;
        }
    }
    return from < 0 ? number : 0;
}

int meters_first_track(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    int first = read_number(p, 0);
    if (first > 0 &&
        has_track(look(p, COLOR_COLUMN + STRIP_STEP, COLOR_ROW)) &&
        read_number(p, 1) != first + 1) {
        return 0;
    }
    return first;
}

// ---------------------------------------------------------------- strips
// Submixes, returns and outputs are numbered from 1 as well, but have icons of their own. Five
// rows tell them apart:
//        submix           return           output
//   19   a line           a line           the tip of a crown
//   22   its two ends     its right end    three tips
//   24   a line           an arrow's head  a line
//   28   an arrow         its shaft        nothing
//   30   the arrow's tip  a line           a line
#define ICON_X 10                            /* where an icon can be */
#define ICON_W 22

static char kind_of(struct picture *p, int s) {
    s61_assert(p != NULL);
    s61_assert(s >= 0);
    s61_assert(s < METER_STRIPS);
    enum { TOP, UPPER, MIDDLE, MAIN_GAP, BASE, ROWS };
    static const int rows[ROWS] = { 19, 22, 24, 28, 30 };
    int shade[ROWS][ICON_W], most = 0, count[ROWS] = { 0 }, longest[ROWS] = { 0 };
    uint32_t behind = look(p, s * STRIP_STEP + 100, 12);
    for (int row = 0; row < ROWS; ++row) {
        for (int x = 0; x < ICON_W; ++x) {
            shade[row][x] = distance(look(p, s * STRIP_STEP + ICON_X + x, rows[row]), behind);
            if (shade[row][x] > most) most = shade[row][x];
        }
    }
    if (most < 60) {
        return 'T';
    }
    for (int row = 0; row < ROWS; ++row) {
        for (int x = 0, run = 0; x < ICON_W; ++x) {
            int lit = shade[row][x] * 3 >= most;
            count[row] += lit;
            run = lit ? run + 1 : 0;
            if (run > longest[row]) longest[row] = run;
        }
    }
    int line_on_top = longest[TOP] >= 12 && count[UPPER] <= 5;
    int line_below = longest[BASE] >= 11 && count[MAIN_GAP] == 0;
    if (line_on_top && !line_below && longest[MIDDLE] >= 12 &&
        longest[BASE] <= 5 && count[UPPER] >= 3) {
        return 'B';
    } else if (line_on_top && !line_below && longest[MIDDLE] >= 4 &&
               longest[MIDDLE] <= 9 && longest[BASE] >= 7 && count[UPPER] <= 3) {
        return 'R';
    } else if (line_below && !line_on_top && longest[MIDDLE] >= 12 && count[TOP] <= 4) {
        return 'O';
    }
    return line_on_top || line_below ? '?' : 'T';
}

// The submixes, returns and outputs from strip s on. They always come in the same order, so the
// numbers of the first and last strip and icons of all must agree. Otherwise none has a place.
static void place_masters(
    struct picture *p,
    struct strip strips[METER_STRIPS],
    const char kinds[METER_STRIPS],
    int s)
{
    s61_assert(p != NULL);
    s61_assert(strips != NULL);
    s61_assert(kinds != NULL);
    s61_assert(s >= 0);
    s61_assert(s < METER_STRIPS);
    int last = s;
    while (last + 1 < METER_STRIPS && strips[last + 1].used) {
        ++last;
    }
    int first_place = meters_place(kinds[s], read_number(p, s));
    if (first_place == 0 ||
        (last > s && meters_place(kinds[last], read_number(p, last)) != first_place + last - s)) {
        return;
    }
    for (int i = s; i <= last; ++i) {
        int place = first_place + i - s;
        char expected = place <= MASTERS + 8 ? 'B' : place <= MASTERS + 12 ? 'R' : 'O';
        if (kinds[i] != expected) {
            return;
        }
    }
    for (int i = s; i <= last; ++i) {
        strips[i].place = first_place + i - s;
    }
}

void meters_read_mixer(struct picture *p, struct strip strips[METER_STRIPS]) {
    s61_assert(p != NULL);
    s61_assert(strips != NULL);
    // The tracks come first, so all strips left of a track are tracks.
    char kinds[METER_STRIPS];
    int tracks = 0;
    for (int s = METER_STRIPS - 1; s >= 0; --s) {
        struct strip *strip = &strips[s];
        strip->color = look(p, COLOR_COLUMN + s * STRIP_STEP, COLOR_ROW);
        strip->used = has_track(strip->color);
        strip->place = 0;
        kinds[s] = !strip->used ? 0 : tracks ? 'T' : kind_of(p, s);
        tracks = tracks ? tracks : kinds[s] == 'T' ? s + 1 : 0;
    }
    int first = tracks > 1 ? meters_first_track(p) : tracks ? read_number(p, 0) : 0;
    for (int s = 0; s < tracks && first; ++s) {
        strips[s].place = strips[s].used ? first + s : 0;
    }
    for (int s = tracks; s < METER_STRIPS; ++s) { // after tracks can be the place for a new one
        if (strips[s].used) {
            place_masters(p, strips, kinds, s);
            break;
        }
    }
    for (int s = 0; s < METER_STRIPS; ++s) {
        for (int side = 0; side < 2; ++side) {
            strips[s].level[side] = strips[s].used ?
                bar_level(p, columns[side] + s * STRIP_STEP, BOTTOM_ROW, METER_FULL,
                          strips[s].color) : 0;
        }
    }
}

int meters_effects_strips(struct picture *p, char strips[METER_STRIPS][METER_STRIP_NAME]) {
    s61_assert(p != NULL);
    s61_assert(strips != NULL);
    if (!tab_marked(p, 3)) {
        return 0;
    }
    // At its far end the mixer stands a few pixels further right than among the tracks, at the
    // submixes further left.
    int shift = -SHIFT_MAX, first = 0;
    while (first < METER_STRIPS - 2 &&
           !has_track(look(p, COLOR_COLUMN + first * STRIP_STEP, COLOR_ROW))) {
        ++first;
    }
    while (shift < SHIFT_MAX && look(p, (first + 1) * STRIP_STEP + 2 + shift, 400) != 0) {
        ++shift;
    }
    struct picture moved = *p;
    moved.pixels = p->turned ? p->pixels - shift * HEIGHT : p->pixels + shift;
    p = &moved;
    if (!in_place(p, 1)) {
        return 0;
    }
    for (int s = 0; s < METER_STRIPS; ++s) {
        int has = has_track(look(p, COLOR_COLUMN + s * STRIP_STEP, COLOR_ROW));
        int number = has ? read_number(p, s) : 0;
        strips[s][0] = '\0';
        char kind = number > 0 && number < 1000 ? kind_of(p, s) : '?';
        if (kind != '?') {
            char prefix = kind == 'T' ? 't' : kind == 'B' ? 's' : kind == 'R' ? 'r' : 'o';
            int written = snprintf(strips[s], METER_STRIP_NAME, "%c%d", prefix, number);
            s61_assert(written > 0);
            s61_assert(written < METER_STRIP_NAME);
        }
    }
    return 1;
}

// ---------------------------------------------------------------- the Main page
// Its two channel strips are narrow, or wide after a tap on their icons. In both, thin and
// lighter bars beside the meter show the input. The wide strips keep the meter in its place on
// all four of their tabs.
#define CAP_ROW 120                          /* the colored line on top of each strip */
#define MAIN_STRIP 0x242428
#define MAIN_GAP 0x171717

struct main_page {
    int caps[2][2];                          /* two places on each strip's colored line */
    int columns[2][2];                       /* inside its two bars */
    int bottom, full;                        /* row under the bars, and how many they have */
    int panel[3][2], gap[3][2];              /* places on the strips, and beside and below them */
    int icon[2];                             /* the corner of the right strip's icon */
};

static const struct main_page narrow = {
    { { 126, 178 }, { 194, 246 } },
    { { 140, 160 }, { 210, 228 } },
    730,
    METER_FULL,
    { { 122, 400 }, { 248, 200 }, { 248, 400 } },
    { { 185, 400 }, { 256, 400 }, { 220, 733 } },
    { 198, 142 }
};
static const struct main_page wide = {
    { { 126, 380 }, { 398, 650 } },
    { { 145, 157 }, { 417, 429 } },
    674,
    362,
    { { 380, 212 }, { 650, 212 }, { 386, 726 } },
    { { 390, 400 }, { 664, 400 }, { 500, 733 } },
    { 412, 148 }
};

static int near_color(uint32_t a, uint32_t b) { return near(a, red(b), green(b), blue(b)); }

static int main_fits(struct picture *p, const struct main_page *page) {
    s61_assert(p != NULL);
    s61_assert(page != NULL);
    for (int i = 0; i < 3; ++i) {
        if (!near_color(look(p, page->panel[i][0], page->panel[i][1]), MAIN_STRIP) ||
            !near_color(look(p, page->gap[i][0], page->gap[i][1]), MAIN_GAP)) {
            return 0;
        }
    }
    for (int m = 0; m < 2; ++m) {
        uint32_t color = look(p, page->caps[m][0], CAP_ROW);
        if (!has_track(color) || !near_color(look(p, page->caps[m][1], CAP_ROW), color)) {
            return 0;
        }
    }
    // Bars always have 3 rows of the strip's color. While drawing, those rows can be blank.
    uint32_t end = look(p, page->columns[1][0], page->bottom - 2);
    return near_color(end, look(p, page->caps[1][0], CAP_ROW)) || near_color(end, MAIN_GAP);
}

static const struct main_page *main_page_of(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    return main_fits(p, &narrow) ? &narrow : main_fits(p, &wide) ? &wide : NULL;
}

int meters_main_shown(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    return main_page_of(p) != NULL;
}

// 0 = another page, 1 = narrow strips, 2 = wide strips. No Lua consumer yet.
int meters_main_width(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    const struct main_page *page = main_page_of(p);
    return page == NULL ? 0 : page == &wide ? 2 : 1;
}

// 1 if the right strip has the icon of a return: a line on top that turns down at its right end.
static int is_return(struct picture *p, const struct main_page *page) {
    s61_assert(p != NULL);
    s61_assert(page != NULL);
    int x = page->icon[0], y = page->icon[1];
    for (int i = 1; i < 13; ++i) {
        if (distance(look(p, x + i, y), MAIN_STRIP) < 60) {
            return 0;
        }
    }
    return distance(look(p, x + 12, y + 3), MAIN_STRIP) >= 60 &&
           distance(look(p, x + 2, y + 3), MAIN_STRIP) < 60 &&
           distance(look(p, x + 7, y + 3), MAIN_STRIP) < 60;
}

void meters_read_main(struct picture *p, struct strip strips[2]) {
    s61_assert(p != NULL);
    s61_assert(strips != NULL);
    memset(strips, 0, 2 * sizeof *strips);
    const struct main_page *page = main_page_of(p);
    if (page == NULL) {
        return;
    }
    // Usually the track is on the left and the main output, in gray, on the right. After a send
    // was touched, its return is on the right. While the left one shows a single pad or keygroup,
    // the track is on the right.
    int output = near(look(p, page->caps[1][0], CAP_ROW), 162, 169, 173);
    int track = output || is_return(p, page) ? 0 : 1;
    for (int m = 0; m < 2; ++m) {
        struct strip *strip = &strips[m == track ? 0 : 1];
        if (m != track && !(m == 1 && output)) {
            continue;
        }
        strip->used = 1;
        strip->color = look(p, page->caps[m][0], CAP_ROW);
        for (int side = 0; side < 2; ++side) {
            strip->level[side] = bar_level(
                p, page->columns[m][side], page->bottom, page->full, strip->color);
        }
    }
}

// ---------------------------------------------------------------- Arrange
#define ARRANGE_X0 130                       /* the timeline */
#define ARRANGE_X1 1272
#define ARRANGE_Y0 230
#define ARRANGE_Y1 736
#define LANE_COLOR_X 3                       /* the track's color, left of its name */

int meters_arrange_shown(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    // Red line under first tab, bar below it, and buttons at bottom. A window dims them all.
    return near(look(p, 40, 104), 211, 17, 69) &&
           near(look(p, 300, 90), 23, 23, 23) &&
           near(look(p, 1200, 104), 23, 23, 23) &&
           near(look(p, 850, 770), 0, 0, 0) &&
           near(look(p, 30, 770), 23, 23, 23) &&
           near(look(p, 640, 742), 0, 0, 0);
}

int meters_find_lanes(struct picture *p, struct lane lanes[LANES_MAX]) {
    s61_assert(p != NULL);
    s61_assert(lanes != NULL);
    int count = 0;
    // One black row between two lanes. A name can reach into the colored edge at the right, not
    // at the left.
    for (int y = ARRANGE_Y0, start = -1; y <= ARRANGE_Y1; ++y) {
        uint32_t color = y < ARRANGE_Y1 ? look(p, LANE_COLOR_X, y) : 0;
        int changed = start >= 0 &&
                      distance(color, look(p, LANE_COLOR_X, y - 1)) > 60 &&
                      y - start > 8;
        int line = !has_track(color) || changed;
        if (line && start >= 0) {
            if (y - start >= 8 && count < LANES_MAX) {
                lanes[count++] = (struct lane){
                    start, y - start, look(p, LANE_COLOR_X, (start + y) / 2)
                };
            }
            start = -1;
        } else if (!line && start < 0) {
            start = y;
        }
    }
    s61_assert(count >= 0);
    s61_assert(count <= LANES_MAX);
    return count;
}

// The timeline and its grid are gray, the lines of the loop and the playhead white and one pixel
// wide. What lies on it has the track's color; on a gray or white track only its width tells.
static int is_colored(uint32_t c) {
    int high = red(c) > green(c) ? red(c) : green(c);
    int low = red(c) < green(c) ? red(c) : green(c);
    return (blue(c) > high ? blue(c) : high) - (blue(c) < low ? blue(c) : low) > 40;
}

void meters_read_lane(
    struct picture *p,
    const struct lane *lane,
    int odd,
    unsigned char cells[LANE_CELLS])
{
    s61_assert(p != NULL);
    s61_assert(lane != NULL);
    s61_assert(cells != NULL);
    s61_assert(odd == 0 || odd == 1);
    s61_assert(lane->y >= 0);
    s61_assert(lane->h >= 0);
    s61_assert(lane->y + lane->h <= HEIGHT);
    int colored = is_colored(lane->color);
    for (int cell = 0; cell < LANE_CELLS; ++cell) {
        int from = ARRANGE_X0 + 1 + cell * (ARRANGE_X1 - ARRANGE_X0 - 1) / LANE_CELLS;
        int to = ARRANGE_X0 + 1 + (cell + 1) * (ARRANGE_X1 - ARRANGE_X0 - 1) / LANE_CELLS;
        cells[cell] = 0;
        // The thinnest note is 3 rows high.
        for (int x = from + odd; x < to && !cells[cell]; x += 2) {
            for (int y = lane->y + 2; y < lane->y + lane->h - 2 && !cells[cell]; y += 2) {
                uint32_t c = look(p, x, y);
                cells[cell] = colored ?
                    (unsigned char)is_colored(c) :
                    (unsigned char)(red(c) > 130 &&
                                    red(look(p, x + 1, y)) > 130 &&
                                    red(look(p, x + 2, y)) > 130);
            }
        }
    }
}

double meters_db(int level) {
    double db = level <= 0 ? -100.0 : 6.0 + 40.0 * log10((double)level / METER_FULL);
    s61_assert(!isnan(db));
    return db;
}
