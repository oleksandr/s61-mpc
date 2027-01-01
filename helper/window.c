#include "window.h"
#include "s61_assert.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 1280
#define HEIGHT 800
#define EDGE 0x6A6A6Cu                       /* border line around a window */
#define TITLE_BACK 0x171717u                 /* window header background */
#define CURSOR 0xD31145u                     /* box around the field with the cursor */
#define MIDDLE_ROW 368                       /* all windows are centered near this row */
#define LEFT_MAX 540                         /* max left edge of a centered window */
#define SMALLEST 80
#define HEADER_H 71
#define PAGE_BACK 0x2F2F34u                  /* header of a full-screen window */
#define PAGE_HEADER_H 109
#define PAGE_BOTTOM 738                      /* where F-buttons begin */
#define LIST_W 640                           /* width of a field list overlay */
#define PAD_W 800                            /* width of the number pad header */
#define PAD_BOTTOM 540                       /* bottom of number pad display area */
#define PAD_LEFT 100                         /* number pad value bounds */
#define PAD_RIGHT 699
#define PAD_FROM 290
#define PAD_TO 469
#define PATIENCE 4                           /* max consecutive torn looks */
#define STEP 6                               /* row stride; a letter is taller than this */
#define TITLE_LETTERS 16                     /* half-height of title letters in header */
#define TITLE_SCALE 690                      /* scale so icon fits in title strip */
#define SCROLL_W 14                          /* right-edge scroll bar width */
#define CLOSE_W 90                           /* right-edge close button width */

#define PLUGIN_TOP 110                       /* plugin page start row */
#define PLUGIN_H (PAGE_BOTTOM - PLUGIN_TOP)
#define TABS_H 62
#define TABS_W 720                           /* width of F1-F6 tab strip */
#define PLUGIN_CURSOR 0xE81F40u              /* cursor box color in MPC's own plugins */
#define CONTROL_W 420                        /* changes larger than this are not one control */
#define CONTROL_H 300
#define KNOBS_H 66                           /* rows covered by S61 knobs while turning */

#define MARGIN 5                             /* margin around each part on S61 */
#define PART_W (SCREEN_W - 2 * MARGIN)
#define PART_Y (WINDOW_TITLE_H + 2)
#define PART_H (WINDOW_ROWS - PART_Y - 2)
#define SCALE_MAX 800                        /* scales are in thousandths */
#define READABLE 550                         /* below this, magnify cursor neighborhood */
#define MAGNIFIED 750
#define QUIET 8                              /* max color transitions in a quiet cut row */
#define TITLE_GAP 100                        /* gap beyond which header text is not title */

#if defined(__GNUC__) && !defined(__clang__)
#define FAST __attribute__((optimize("O3")))
#else
#define FAST
#endif

S61_STATIC_ASSERT(WIDTH == 1280, "MPC width must be 1280");
S61_STATIC_ASSERT(HEIGHT == 800, "MPC height must be 800");
S61_STATIC_ASSERT(PIECES >= 16, "piece capacity too small");
S61_STATIC_ASSERT(STEP > 0 && STEP < HEIGHT, "row step out of bounds");
S61_STATIC_ASSERT(COPY_ROWS == SCREEN_H, "copy rows must match screen height");
S61_STATIC_ASSERT(PAGE_BOTTOM < HEIGHT, "page bottom must be inside screen");
S61_STATIC_ASSERT(WINDOW_ROWS > 0 && WINDOW_ROWS < COPY_ROWS, "window rows bound");

static uint32_t sheet[HEIGHT][WIDTH];        /* a turned picture, upright */

void window_forget(struct window *w) {
    s61_assert(w != NULL);
    w->found = 0;
}

static uint32_t pixel(struct picture *p, int x, int y) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    s61_assert(x >= 0);
    s61_assert(x < WIDTH);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    ++p->looks;
    int offset = p->turned ? (WIDTH - 1 - x) * HEIGHT + y : y * WIDTH + x;
    return p->pixels[offset] & 0xFFFFFFu;
}

static int smaller(int a, int b) { return a < b ? a : b; }
static int larger(int a, int b) { return a > b ? a : b; }
static int clamp_to(int v, int low, int high) {
    s61_assert(low <= high);
    return v < low ? low : v > high ? high : v;
}

// ---------------------------------------------------------------- reading
// Whole lines of the cache, 64 bytes each, are the fastest way to read the MPC's screen:
// 456 MB/s on an MPC One+, against 295 with memcpy.
typedef uint32_t block4 __attribute__((vector_size(16)));
typedef uint32_t loose4 __attribute__((vector_size(16), aligned(4)));

void window_read(uint32_t *to, const uint32_t *from, size_t n) {
    s61_assert(to != NULL);
    s61_assert(from != NULL);
    s61_assert(n <= (size_t)WIDTH * HEIGHT);
    size_t head = (-(uintptr_t)from & 63) / 4;
    if (head > n) head = n;
    memcpy(to, from, head * 4);
    for (to += head, from += head, n -= head; n >= 16; to += 16, from += 16, n -= 16) {
        const block4 *f = (const block4 *)__builtin_assume_aligned(from, 64);
        block4 a = f[0], b = f[1], c = f[2], d = f[3];
        loose4 *t = (loose4 *)to;
        t[0] = a;
        t[1] = b;
        t[2] = c;
        t[3] = d;
    }
    memcpy(to, from, n * 4);
}

// A row of a turned picture lies across its memory, so all of the window is read column by column.
static void read_turned(struct picture *p, const struct window *w) {
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    s61_assert(w->left >= 0);
    s61_assert(w->right < WIDTH);
    s61_assert(w->top >= 0);
    static uint32_t line[HEIGHT];
    // A plugin's page ends at HEIGHT (one past last row), so clamp to HEIGHT - 1.
    int h = (w->bottom < HEIGHT ? w->bottom : HEIGHT - 1) - w->top + 1;
    s61_assert(h > 0);
    s61_assert(w->top + h <= HEIGHT);
    for (int x = w->left; x <= w->right; x++) {
        const uint32_t *src = (const uint32_t *)(uintptr_t)p->pixels
            + (WIDTH - 1 - x) * HEIGHT + w->top;
        window_read(line, src, (size_t)h);
        for (int i = 0; i < h; i++) sheet[w->top + i][x] = line[i];
    }
}

// Read the window's part of a row. Returns 0 if the gray line is not at both ends: something else
// is drawn there just now. A whole row at once is many times faster than single pixels.
static int read_row(struct picture *p, struct window *w, int y, uint32_t *line) {
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    s61_assert(line != NULL);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    s61_assert(w->left >= 0);
    s61_assert(w->right < WIDTH);
    s61_assert(w->left <= w->right);
    size_t n = (size_t)(w->right - w->left + 1);
    const uint32_t *from = p->turned
        ? sheet[y]
        : (const uint32_t *)(uintptr_t)p->pixels + y * WIDTH;
    window_read(line + w->left, from + w->left, n);
    w->rows_read++;
    return w->full_screen
        || ((line[w->left] & 0xFFFFFFu) == EDGE && (line[w->right] & 0xFFFFFFu) == EDGE);
}

// A gray line through row y: where it ends, going up or down.
static int line_end(struct picture *p, int x, int y, int step) {
    s61_assert(p != NULL);
    s61_assert(step == 1 || step == -1);
    s61_assert(x >= 0);
    s61_assert(x < WIDTH);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    while (y + 16 * step >= 0 && y + 16 * step < HEIGHT && pixel(p, x, y + 16 * step) == EDGE) {
        y += 16 * step;
    }
    while (y + step >= 0 && y + step < HEIGHT && pixel(p, x, y + step) == EDGE) {
        y += step;
    }
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    return y;
}

// Where the text ends.
static int text_end(const struct window *w) {
    s61_assert(w != NULL);
    int pad = (w->full_screen == WINDOW_PAGE || w->full_screen == WINDOW_PAD) ? 2 : SCROLL_W;
    return w->right - pad;
}

// What the light header at the top of the screen belongs to: 0 = there is none.
static int page_there(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    if (pixel(p, 3, 1) != PAGE_BACK
        || pixel(p, 3, PAGE_HEADER_H - 2) != PAGE_BACK
        || pixel(p, LIST_W - 3, 1) != PAGE_BACK) {
        return 0;
    }
    if (pixel(p, WIDTH - 3, 1) == PAGE_BACK) {
        int full = pixel(p, WIDTH - 3, PAGE_HEADER_H - 2) == PAGE_BACK
            && pixel(p, WIDTH - 3, PAGE_HEADER_H + 2) == 0;
        return full ? WINDOW_PAGE : 0;
    }
    if (pixel(p, PAD_W - 3, 1) == PAGE_BACK) {
        int pad = pixel(p, PAD_W + 3, 1) == TITLE_BACK
            && pixel(p, WIDTH - 3, HEIGHT - 3) == TITLE_BACK;
        return pad ? WINDOW_PAD : 0;
    }
    // The lowest line of a list can be the marked one.
    uint32_t low = pixel(p, 3, HEIGHT - 3);
    return pixel(p, LIST_W + 3, 1) != PAGE_BACK && (low == TITLE_BACK || low == EDGE)
        ? WINDOW_LIST : 0;
}

// The keys to type a name with fill the screen under such a header.
static int letters_there(struct picture *p) {
    s61_assert(p != NULL);
    s61_assert(p->pixels != NULL);
    return pixel(p, 3, 1) == PAGE_BACK
        && pixel(p, WIDTH - 3, PAGE_HEADER_H - 2) == PAGE_BACK
        && pixel(p, 3, PAGE_BOTTOM - 3) == TITLE_BACK
        && pixel(p, WIDTH - 3, HEIGHT - 3) == TITLE_BACK;
}

static int zero_row(struct picture *p, int y) {
    s61_assert(p != NULL);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    int zero = 0;
    for (int i = 0; i <= 16; i++) zero += pixel(p, 3 + 1273 * i / 16, y) == 0;
    s61_assert(zero >= 0);
    s61_assert(zero <= 17);
    return zero;
}

// The script says when the MPC shows a plugin's page. This only has to tell which picture has it:
// a header in one color, and black under the names of the tabs.
#define TAB_ROW 741

static int find_plugin(struct picture *p, struct window *w) {
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    uint32_t back = pixel(p, WIDTH - 3, 60);
    if ((back != TITLE_BACK && back != PAGE_BACK)
        || pixel(p, WIDTH - 3, 100) != back
        || pixel(p, 3, 104) != back
        || zero_row(p, HEIGHT - 2) < 16) {
        return 0;
    }
    w->back = back;
    w->full_screen = WINDOW_PAGE;
    w->left = 0;
    w->right = WIDTH - 1;
    w->top = PLUGIN_TOP - 1;
    w->bottom = HEIGHT;
    w->header = 0;
    w->covered = 0;
    return 1;
}

#define HANDLE 0x2F2F34u                     /* tab that pulls down MPC's menu, on every page */

// The script says which page is open. This only has to tell which picture has it.
static int find_page(struct picture *p, struct window *w) {
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    w->covered = letters_there(p);
    if (!w->covered
        && (pixel(p, WIDTH / 2, 4) != HANDLE
            || pixel(p, WIDTH / 2 - 100, 4) == HANDLE
            || zero_row(p, HEIGHT - 2) < 16)) {
        return 0;
    }
    w->full_screen = WINDOW_PAGE;
    w->left = w->top = w->header = 0;
    w->right = WIDTH - 1;
    w->bottom = HEIGHT;
    return 1;
}

// It shows itself, and not a list or number pad that opened over it.
static int on_page(const struct window *w) {
    s61_assert(w != NULL);
    return w->page && !w->header;
}

// How many of 34 points on the lines over and under a window have their color.
static int lines_there(struct picture *p, int left, int right, int top, int bottom) {
    s61_assert(p != NULL);
    s61_assert(left >= 0);
    s61_assert(right < WIDTH);
    s61_assert(left <= right);
    s61_assert(top >= 0);
    s61_assert(bottom < HEIGHT);
    int there = 0;
    for (int i = 0; i <= 16; i++) {
        int at = left + (right - left) * i / 16;
        there += (pixel(p, at, top) == EDGE) + (pixel(p, at, bottom) == EDGE);
    }
    s61_assert(there >= 0);
    s61_assert(there <= 34);
    return there;
}

// The MPC now and then paints something of the page behind over a window's edge for a moment.
// So one good row will do, and the longer of the two sides counts.
static int find(struct picture *p, struct window *w) {
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    static uint32_t line[WIDTH];
    if (w->plugin) return find_plugin(p, w);
    if (w->page && !page_there(p)) return find_page(p, w);
    for (int go = w->page ? 3 : 0; go < 3; go++) {
        int row = MIDDLE_ROW + (go == 1 ? 30 : go == 2 ? -30 : 0);
        if (p->turned) {
            for (int x = 0; x < WIDTH; x++) line[x] = pixel(p, x, row);
        } else {
            memcpy(line, (const uint32_t *)(uintptr_t)p->pixels + row * WIDTH, sizeof line);
        }
        for (int x = 1; x < LEFT_MAX; x++) {
            int right = WIDTH - 1 - x;
            if ((line[x] & 0xFFFFFFu) != EDGE) continue;
            for (int off = -1; off <= 1; off++) {
                if ((line[right + off] & 0xFFFFFFu) == EDGE) {
                    right += off;
                    break;
                }
            }
            if ((line[right] & 0xFFFFFFu) != EDGE) continue;
            int top = smaller(line_end(p, x, row, -1), line_end(p, right, row, -1));
            int bottom = larger(line_end(p, x, row, 1), line_end(p, right, row, 1));
            if (bottom - top < SMALLEST) continue;
            if (lines_there(p, x, right, top, bottom) < 30) continue;
            w->left = x;
            w->right = right;
            w->top = top;
            w->bottom = bottom;
            w->full_screen = 0;
            w->header = pixel(p, x + 3, top + 3) == TITLE_BACK && bottom - top > 2 * HEADER_H
                ? HEADER_H : 0;
            return 1;
        }
    }
    // Saving, exporting and the like fill the screen, without a line around them. The list and
    // the number pad that a push on a field opens lie over the window, at the left side.
    w->full_screen = page_there(p);
    if (!w->full_screen) return 0;
    w->left = w->top = 0;
    w->right = (w->full_screen == WINDOW_LIST ? LIST_W
        : w->full_screen == WINDOW_PAD ? PAD_W : WIDTH) - 1;
    w->bottom = w->full_screen == WINDOW_LIST ? HEIGHT - 1
        : w->full_screen == WINDOW_PAD ? PAD_BOTTOM : PAGE_BOTTOM;
    w->header = PAGE_HEADER_H;
    for (int i = 1; i < 16; i++) {
        if (pixel(p, w->right * i / 16, 1) != PAGE_BACK) return 0;
    }
    return 1;
}

// ---------------------------------------------------------------- what the rows hold
static int differs(uint32_t c, uint32_t back) {
    // The scroll bar and the lines between fields are a little lighter than the background.
    int d = (int)(c >> 8 & 255) - (int)(back >> 8 & 255);
    int red = (int)(c >> 16 & 255) - (int)(back >> 16 & 255);
    return d > 24 || d < -10 || red > 24;
}

static void look_through(struct window *w, int y) {
    s61_assert(w != NULL);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    const uint32_t *line = w->copy[y];
    struct window_row *row = &w->row[y];
    // What reaches the right end, like the marked line of a list, is background too.
    int from = w->left + 1;
    int to = text_end(w);
    s61_assert(to >= 0);
    s61_assert(to < WIDTH);
    uint32_t back = line[to];
    while (from <= to && !differs(line[from], back)) from++;
    while (to > from && !differs(line[to], back)) to--;
    *row = (struct window_row){from, to, 0, -1, 0};
    for (int x = from; x <= to; x++) {
        if (line[x] != CURSOR) continue;
        int start = x;
        while (x <= to && line[x] == CURSOR) x++;
        if (x - 1 - start > row->red_to - row->red_from) {
            row->red_from = start;
            row->red_to = x - 1;
        }
    }
}

// The cursor's box is one pixel thin: two equal red lines with none beside them.
static int thin(const struct window *w, int y) {
    s61_assert(w != NULL);
    s61_assert(y >= 1);
    s61_assert(y < HEIGHT - 1);
    const struct window_row *row = &w->row[y];
    int length = row->red_to - row->red_from;
    return length >= 12
        && w->row[y - 1].red_to - w->row[y - 1].red_from < length / 2
        && w->row[y + 1].red_to - w->row[y + 1].red_from < length / 2;
}

static void find_cursor(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->top >= 0);
    s61_assert(w->bottom <= HEIGHT);
    w->cursor[0] = -1;
    for (int y = w->top + 2; y < w->bottom - 1; y++) {
        if (!thin(w, y)) continue;
        for (int end = y + 12; end < w->bottom - 1; end++) {
            if (!thin(w, end)
                || abs(w->row[end].red_from - w->row[y].red_from) > 8
                || abs(w->row[end].red_to - w->row[y].red_to) > 8) {
                continue;
            }
            int left = w->row[y].red_from;
            int right = w->row[y].red_to;
            int middle = (y + end) / 2;
            // Corners are round, so the sides are a few pixels further out. A field with a line
            // under it has that in red as well, a little longer than the box.
            for (int k = 0; k < 6 && left > w->left && w->copy[middle][left] != CURSOR; k++) {
                left--;
            }
            for (int k = 0; k < 6 && right < w->right && w->copy[middle][right] != CURSOR; k++) {
                right++;
            }
            w->cursor[0] = left;
            w->cursor[1] = y;
            w->cursor[2] = right;
            w->cursor[3] = end;
            return;
        }
    }
}

// Every plugin may draw that box in a color of its own. So on its page this looks for a new box
// in any one color: the box appears when the cursor moves. Until then it knows the color of the
// MPC's plugins. It is a little transparent, so what lies under it changes its color by a shade.
static int alike(uint32_t a, uint32_t b) {
    for (int shift = 0; shift <= 16; shift += 8) {
        if (abs((int)(a >> shift & 255) - (int)(b >> shift & 255)) > 6) return 0;
    }
    return 1;
}

static int is_cursor(const struct window *w, uint32_t color) {
    s61_assert(w != NULL);
    return alike(color, w->marked) || alike(color, PLUGIN_CURSOR) || alike(color, CURSOR);
}

// No box is as dark as the plugins' own lines and shadows.
static int strong(uint32_t color) {
    return (color >> 16 & 255) > 150 || (color >> 8 & 255) > 150 || (color & 255) > 150;
}

// How much a line in this color looks like a part of the box.
static int likely(const struct window *w, uint32_t color) {
    s61_assert(w != NULL);
    return is_cursor(w, color) ? 2 : strong(color);
}

static void note_change(struct window *w, int y, const uint32_t *line, int is_new) {
    s61_assert(w != NULL);
    s61_assert(line != NULL);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    const uint32_t *old = w->copy[y];
    struct window_row *row = &w->row[y];
    int from = WIDTH, to = -1;
    if (y >= PAGE_BOTTOM) return;
    // What was found before counts as long as it is there.
    int had_red = row->red_to >= row->red_from;
    if (is_new || (had_red && (!alike(line[row->red_from], row->color)
                               || !alike(line[row->red_to], row->color)))) {
        row->red_from = 0;
        row->red_to = -1;
    }
    for (int x = 0; x < WIDTH; x++) {
        if (is_new ? !is_cursor(w, line[x]) : line[x] == old[x]) continue;
        int start = x;
        while (x + 1 < WIDTH && alike(line[x + 1], line[start])
               && (is_new || line[x + 1] != old[x + 1])) {
            x++;
        }
        // A line in a likely color counts more than a longer one in another.
        int prev_score = row->red_to >= row->red_from ? likely(w, row->color) : 0;
        int better = likely(w, line[start]) - prev_score;
        int longer = x - start > row->red_to - row->red_from;
        if (x - start >= 16 && (better > 0 || (better == 0 && longer))) {
            row->red_from = start;
            row->red_to = x;
            row->color = line[start];
        }
        from = smaller(from, start);
        to = x;
        w->moved_pixels += x + 1 - start;
    }
    if (is_new || to < 0) return;
    w->moved[0] = smaller(w->moved[0], from);
    w->moved[1] = smaller(w->moved[1], y);
    w->moved[2] = larger(w->moved[2], to);
    w->moved[3] = larger(w->moved[3], y);
}

static int in_line(const struct window *w, int y, int from, int to, uint32_t color) {
    s61_assert(w != NULL);
    s61_assert(y >= 0);
    s61_assert(y < HEIGHT);
    int same = 0;
    for (int i = 0; i <= 8; i++) same += alike(w->copy[y][from + (to - from) * i / 8], color);
    s61_assert(same >= 0);
    s61_assert(same <= 9);
    return same;
}

// The side of a box near x, or -1. Its corners may be round, so it can be a little further out.
static int side_near(const struct window *w, int x, int step, int top, int bottom, uint32_t color) {
    s61_assert(w != NULL);
    s61_assert(step == 1 || step == -1);
    s61_assert(top >= 0);
    s61_assert(bottom < HEIGHT);
    for (int k = 0; k < 7 && x >= 0 && x < WIDTH; k++, x += step) {
        if (alike(w->copy[(top + bottom) / 2][x], color)
            && alike(w->copy[top + (bottom - top) / 3][x], color)) {
            return x;
        }
    }
    return -1;
}

// The MPC may have drawn one half of the box at the last look, so one changed row is enough.
// When more has changed than two controls, it is another page, and that may have boxes of its own.
static void find_plugin_cursor(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->plugin != 0);
    int only_known = w->moved_pixels > 2 * CONTROL_W * CONTROL_H / 3;
    for (int y = PLUGIN_TOP; y < PAGE_BOTTOM - 20; y++) {
        const struct window_row *a = &w->row[y];
        int from = a->red_from, to = a->red_to;
        if (to - from < 16 || (only_known && !is_cursor(w, a->color))
            || !strong(a->color) || in_line(w, y, from, to, a->color) < 9) {
            continue;
        }
        if (in_line(w, y + 4, from, to, a->color) > 3) continue; // a filled area
        for (int end = y + 16; end < PAGE_BOTTOM; end++) {
            const struct window_row *b = &w->row[end];
            if (!(w->changed[y] || w->changed[end]) || !alike(b->color, a->color)
                || abs(b->red_from - from) > 3 || abs(b->red_to - to) > 3) {
                continue;
            }
            if (in_line(w, end - 4, from, to, a->color) > 3) continue;
            int left = side_near(w, from, -1, y, end, a->color);
            int right = side_near(w, to, 1, y, end, a->color);
            if (left < 0 || right < 0) continue;
            w->cursor[0] = left;
            w->cursor[1] = y;
            w->cursor[2] = right;
            w->cursor[3] = end;
            w->marked = a->color;
            memcpy(w->target, w->cursor, sizeof w->target);
            return;
        }
    }
    // Otherwise it is where it was, if it still is.
    const int *c = w->cursor;
    if (c[0] < 0) return;
    uint32_t color = w->marked;
    int middle = (c[1] + c[3]) / 2;
    if (!alike(w->copy[middle][c[0]], color) && !alike(w->copy[middle][c[2]], color)
        && in_line(w, c[1], c[0] + 8, c[2] - 8, color) < 5) {
        w->cursor[0] = -1;
    }
}

// ---------------------------------------------------------------- what goes where
static int scale_for(int w, int h) {
    int s = smaller(SCALE_MAX, smaller(PART_W * 1000 / larger(w, 1), PART_H * 1000 / larger(h, 1)));
    s61_assert(s >= 0);
    s61_assert(s <= SCALE_MAX);
    return s;
}

// Show a part of the MPC's picture on one of the screens, in the middle of it.
static void add_part(struct window *w, int screen, int x, int y, int width, int height, int scale) {
    s61_assert(w != NULL);
    s61_assert(screen == 0 || screen == 1);
    s61_assert(w->pieces < PIECES);
    s61_assert(width > 0);
    s61_assert(height > 0);
    int to_w = clamp_to((width * scale + 500) / 1000, 1, PART_W);
    int to_h = clamp_to((height * scale + 500) / 1000, 1, PART_H);
    w->piece[w->pieces++] = (struct piece){
        x, y, width, height,
        screen * SCREEN_W + (SCREEN_W - to_w) / 2,
        PART_Y + (PART_H - to_h) / 2,
        to_w, to_h,
    };
}

// The row where the body can be cut in two with the least harm: in the middle of a wide gap.
// A narrow one is often that between a caption and its value.
static int cut_row(const struct window *w, int top, int bottom) {
    s61_assert(w != NULL);
    s61_assert(top >= 0);
    s61_assert(bottom < HEIGHT);
    s61_assert(top <= bottom);
    int middle = (top + bottom) / 2;
    int reach = (bottom - top) / 6;
    int best = middle, most = -(1 << 30), start = -1;
    for (int y = middle - reach; y <= middle + reach + 1; y++) {
        const uint32_t *line = w->copy[y];
        int edges = y > middle + reach ? WIDTH : 0;
        for (int x = w->from + 1; x <= w->to && edges <= QUIET; x++) {
            edges += line[x] != line[x - 1];
        }
        if (edges <= QUIET) {
            if (start < 0) start = y;
            continue;
        }
        if (start < 0) continue;
        int at = (start + y) / 2;
        int good = smaller(y - start, 60) - abs(at - middle) / 3;
        if (good > most) {
            most = good;
            best = at;
        }
        start = -1;
    }
    s61_assert(best >= top);
    s61_assert(best <= bottom);
    return best;
}

// The part of the body around the cursor, as large as the screen can show it.
static void place_magnifier(struct window *w, struct piece *part, int top, int bottom) {
    s61_assert(w != NULL);
    s61_assert(part != NULL);
    s61_assert(top <= bottom);
    int width = smaller(PART_W * 1000 / MAGNIFIED, w->to - w->from + 1);
    int height = smaller(PART_H * 1000 / MAGNIFIED, bottom - top + 1);
    int x = part->x, y = part->y;
    const int *c = w->cursor;
    // It stays while the field is inside. A field that does not fit starts at the left edge.
    if (!w->magnified || c[0] - 8 < x || c[2] + 8 > x + width) {
        x = c[2] - c[0] + 16 > width ? c[0] - 8 : (c[0] + c[2] - width) / 2;
    }
    if (!w->magnified || c[1] - 8 < y || c[3] + 8 > y + height) {
        y = (c[1] + c[3] - height) / 2;
    }
    part->x = clamp_to(x, w->from, w->to + 1 - width);
    part->y = clamp_to(y, top, bottom + 1 - height);
    part->w = width;
    part->h = height;
    s61_assert(part->w > 0);
    s61_assert(part->h > 0);
}

// All of a plugin's page on the left, and on the right the control that was last picked or moved.
// The marked line of a list, which opens at the left edge over the page. 0 = there is none.
#define MARKED_W 400

static int list_line(const struct window *w) {
    s61_assert(w != NULL);
    for (int y = PLUGIN_TOP; y < HEIGHT - 8; y++) {
        const uint32_t *line = w->copy[y];
        int x = 2;
        while (x < MARKED_W && (line[x] & 255) > 80 && alike(line[x], line[2])) x += 2;
        if (x >= MARKED_W) return y + 36;
    }
    return 0;
}

static void plan_plugin(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->plugin != 0);
    int width = SCREEN_W * 1000 / MAGNIFIED;
    int height = WINDOW_ROWS * 1000 / MAGNIFIED;
    // The knobs or the encoder's jobs can cover the bottom KNOBS_H rows.
    int free_h = (WINDOW_ROWS - KNOBS_H) * 1000 / MAGNIFIED;
    int x = w->pieces == 3 ? w->piece[2].x : (WIDTH - width) / 2;
    int y = w->pieces == 3 ? w->piece[2].y : PLUGIN_TOP + (PLUGIN_H - height) / 2;
    const int *m = w->moved;
    int one_control = m[0] <= m[2] && m[2] - m[0] < CONTROL_W && m[3] - m[1] < CONTROL_H;
    if (w->turning && one_control) memcpy(w->target, m, sizeof w->target);
    int t[4] = {w->target[0], w->target[1], w->target[2], w->target[3]};
    int line = w->covered ? list_line(w) : 0;
    if (line) {
        t[0] = 8;
        t[2] = MARKED_W;
        t[1] = t[3] = line;
    } else if (w->covered) {
        // The MPC's large knob is in the middle of the screen.
        t[0] = t[2] = WIDTH / 2;
        t[1] = t[3] = HEIGHT / 2;
    } else if (w->pointer[0] >= 0) {
        t[0] = t[2] = w->pointer[0];
        t[1] = t[3] = w->pointer[1];
    }
    int room = w->pointer[0] >= 0 ? 60 : 8;
    if (t[0] - room < x || t[2] + room > x + width) x = (t[0] + t[2] - width) / 2;
    if (t[1] - room < y || t[3] + room > y + free_h) y = (t[1] + t[3] - free_h) / 2;
    w->pieces = 3;
    w->piece[0] = (struct piece){0, PAGE_BOTTOM, WIDTH, TABS_H, 0, WINDOW_ROWS, TABS_W,
                                 WINDOW_Y - 1};
    w->piece[1] = (struct piece){0, PLUGIN_TOP, WIDTH, PLUGIN_H, 0, 0, SCREEN_W, WINDOW_ROWS};
    w->piece[2] = (struct piece){
        clamp_to(x, 0, WIDTH - width),
        clamp_to(y, PLUGIN_TOP, HEIGHT - height),
        width, height, SCREEN_W, 0, SCREEN_W, WINDOW_ROWS,
    };
}

static void plan_title(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->header > 0);
    s61_assert(w->pieces < PIECES);
    int y = w->top + 1 + w->header / 2 - TITLE_LETTERS;
    int x0 = w->right, x1 = w->right;
    for (int x = w->left + 1; x < w->right - CLOSE_W && x < x1 + TITLE_GAP; x++) {
        int used = 0;
        for (int k = 0; k < 2 * TITLE_LETTERS && !used; k++) {
            used = differs(w->copy[y + k][x], w->copy[y + k][w->right - 2]);
        }
        if (used) {
            x0 = smaller(x0, x);
            x1 = x;
        }
    }
    if (x0 < x1) {
        int width = smaller(x1 - x0 + 2, PART_W * 1000 / TITLE_SCALE);
        w->piece[w->pieces++] = (struct piece){
            x0, y, width, 2 * TITLE_LETTERS,
            14, 0, width * TITLE_SCALE / 1000, 2 * TITLE_LETTERS * TITLE_SCALE / 1000,
        };
    }
}

static void plan(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->top >= 0);
    s61_assert(w->bottom <= HEIGHT);
    int first = w->top + 1 + w->header, last = w->bottom - 1;
    int top = last, bottom = first;
    int from = w->right, to = w->left;
    struct piece before = w->piece[w->magnified ? w->pieces - 1 : 0];
    for (int y = first; y <= last; y++) {
        const struct window_row *row = &w->row[y];
        if (row->from > row->to) continue;
        top = smaller(top, y);
        bottom = y;
        from = smaller(from, row->from);
        to = larger(to, row->to);
    }
    if (from > to) {
        top = first;
        bottom = last;
        from = w->left + 1;
        to = w->right - 1;
    }
    w->from = from = larger(from - 4, w->left + 1);
    w->to = to = smaller(to + 4, w->right - 1);
    top = larger(top - 4, first);
    bottom = smaller(bottom + 4, last);
    if (w->full_screen == WINDOW_PAD) {
        w->from = from = PAD_LEFT;
        w->to = to = PAD_RIGHT;
        top = PAD_FROM;
        bottom = PAD_TO;
    }
    w->pieces = 0;
    if (w->header) plan_title(w);
    int width = to - from + 1, height = bottom - top + 1;
    int one = scale_for(width, height);
    int cut = cut_row(w, top, bottom);
    int two = scale_for(width, larger(cut - top, bottom + 1 - cut));
    int magnify = 0;
    if (larger(one, two) < READABLE && w->cursor[0] >= 0 && w->cursor[1] >= top) {
        // All of it, small, and beside it the field with the cursor.
        add_part(w, 0, from, top, width, height, one);
        magnify = 1;
    } else if (one * 10 >= two * 9) {
        add_part(w, 0, from, top, width, height, one);
    } else {
        // Left edges in line, one scale: the right screen continues where the left one ends.
        add_part(w, 0, from, top, width, cut - top, two);
        add_part(w, 1, from, cut, width, bottom + 1 - cut, two);
    }
    if (magnify) {
        struct piece part = before;
        place_magnifier(w, &part, top, bottom);
        add_part(w, 1, part.x, part.y, part.w, part.h, MAGNIFIED);
    }
    w->magnified = magnify;
    s61_assert(w->pieces > 0);
    s61_assert(w->pieces <= PIECES);
}

// ---------------------------------------------------------------- the MPC's own pages
// Where things are on the MPC's screen, and how large they get. Letters are about 3/4 of the
// MPC's where there is room, and never less than half of them. The captions of F1-F6 are taken
// one by one, each with what is around it, because all six buttons at once would be too small.
#define PAGE_SCALE 750
#define SMALL_SCALE 600
#define BUTTON_W (WIDTH / 6)
#define CAPTION_FROM 756                     /* rows of button caption letters */
#define CAPTION_TO 784
#define CAPTION_W 160
#define KEY_W (CANVAS_W / 8)                 /* width above one of F1-F8 */
#define LIST_LINE 0xC7CDE1u                  /* marked line of a list */
#define EVENT_LINE 0x343336u                 /* marked line of List Edit */

// A part of the page, its size on the S61 in thousandths.
static void put(
    struct window *w,
    int x,
    int y,
    int width,
    int height,
    int to_x,
    int to_y,
    int scale)
{
    s61_assert(w != NULL);
    s61_assert(width > 0);
    s61_assert(height > 0);
    s61_assert(scale > 0);
    if (w->pieces < PIECES) {
        w->piece[w->pieces++] = (struct piece){
            x, y, width, height, to_x, to_y,
            width * scale / 1000, height * scale / 1000,
        };
    }
}

static int bright(uint32_t c) {
    return (int)((c >> 16 & 255) + (c >> 8 & 255) + (c & 255));
}

// Whether a column of the buttons has a part of a letter in it.
static int has_ink(const struct window *w, int x) {
    s61_assert(w != NULL);
    s61_assert(x >= 0);
    s61_assert(x < WIDTH);
    int back = bright(w->copy[CAPTION_FROM - 2][x]);
    for (int y = CAPTION_FROM; y < CAPTION_TO; y++) {
        if (abs(bright(w->copy[y][x]) - back) > 90) return 1;
    }
    return 0;
}

static void put_captions(struct window *w) {
    s61_assert(w != NULL);
    for (int i = 0; i < 6; i++) {
        int columns = 1;
        int from = i * BUTTON_W + 8;
        int to = (i + 1) * BUTTON_W - 8;
        // One button with two ends, like - ZOOM +, has letters where two others meet.
        if (i < 5) {
            for (int x = to - 4; x < to + 20 && columns == 1; x++) columns += has_ink(w, x);
        }
        if (columns == 2) to += BUTTON_W;
        int middle = (from + to) / 2;
        while (from < to && !has_ink(w, from)) from++;
        while (to > from && !has_ink(w, to)) to--;
        if (from < to) {
            s61_assert(w->pieces < PIECES);
            int width = larger(columns == 2 ? 2 * CAPTION_W : CAPTION_W, to - from + 9);
            int height = width * (WINDOW_Y - 1) / (columns * KEY_W);
            if (width > CAPTION_W) middle = (from + to) / 2;
            int x = clamp_to(middle - width / 2, 0, WIDTH - width);
            int y = smaller(CAPTION_FROM + 14 - height * 9 / 14, HEIGHT - 2 - height);
            w->piece[w->pieces++] = (struct piece){
                x, larger(y, PAGE_BOTTOM + 1), width, height,
                i * KEY_W + 1, WINDOW_ROWS, columns * KEY_W - 2, WINDOW_Y - 1,
            };
        }
        i += columns - 1;
    }
}

// The marked line of a list: the first and last row of this color at column x.
static int marked_rows(
    const struct window *w,
    int x,
    int top,
    int bottom,
    uint32_t color,
    int rows[2])
{
    s61_assert(w != NULL);
    s61_assert(rows != NULL);
    s61_assert(x >= 0);
    s61_assert(x < WIDTH);
    s61_assert(top >= 0);
    s61_assert(bottom <= HEIGHT);
    for (int y = top; y < bottom; y++) {
        if (!alike(w->copy[y][x], color)) continue;
        rows[0] = y;
        while (y < bottom && alike(w->copy[y][x], color)) y++;
        rows[1] = y - 1;
        if (y - rows[0] >= 20) return 1;
    }
    return 0;
}

// Which rows of a list to show: height of those from top to bottom, with the marked line,
// or at least row other. They stay while that is among them.
static int list_from(
    struct window *w,
    int x,
    int top,
    int bottom,
    int height,
    uint32_t color,
    int other)
{
    s61_assert(w != NULL);
    s61_assert(top <= bottom);
    s61_assert(height > 0);
    int rows[2] = {other, other};
    int y = w->view[0];
    marked_rows(w, x, top, bottom, color, rows);
    if (rows[0] < y + 8 || rows[1] > y + height - 8) y = (rows[0] + rows[1] - height) / 2;
    w->view[0] = clamp_to(y, top, larger(top, bottom - height));
    return w->view[0];
}

#define BROWSER_LIST 301                     /* first row of Browser file list */

static void plan_browser(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->page == MPC_BROWSER);
    int height = WINDOW_ROWS * 1000 / PAGE_SCALE;
    if ((w->copy[TAB_ROW][120] >> 16 & 255) > 150) {
        // Sample Assign: the samples, and the pads they go to.
        put(w, 14, 30, 566, 66, 4, 0, SMALL_SCALE);
        put(w, 826, 30, 230, 66, 342, 0, SMALL_SCALE);
        int rows = (WINDOW_ROWS - 42) * 1000 / PAGE_SCALE;
        int from = list_from(w, 200, 170, 722, rows, LIST_LINE, 170);
        put(w, 16, from, 404, rows, 4, 42, PAGE_SCALE);
        for (int i = 0; i < 4; i++) {
            put(w, 434, 122 + i * 151, 836, 102, SCREEN_W + 4, i * 59, 565);
        }
        return;
    }
    put(w, 14, 20, 696, 86, 2, 0, 685);                                    // folder
    put(w, 0, 112, 420, (WINDOW_ROWS - 62) * 1000 / SMALL_SCALE, 0, 62, SMALL_SCALE); // Places
    put(w, 438, 122, 378, 60, 253, 62, SMALL_SCALE);                       // Search
    for (int i = 0; i < 2; i++) {
        put(w, 437 + i * 381, 192, 378, 53, 253, 103 + i * 35, SMALL_SCALE); // filters
    }
    put(w, 484, 252, 378, 48, 253, 180, SMALL_SCALE);                      // item count
    int from = list_from(w, 430, BROWSER_LIST, PAGE_BOTTOM, height, LIST_LINE, BROWSER_LIST);
    put(w, 436, from, 640, height, SCREEN_W, 0, PAGE_SCALE);
}

// The inputs on the left are the same for the Sampler and the Looper.
static void plan_input(struct window *w) {
    s61_assert(w != NULL);
    put(w, 4, 4, 418, 132, 2, 0, 760);
    put(w, 4, 138, 212, 170, 2, 104, SMALL_SCALE);                         // insert effects
    put(w, 4, 654, 212, 80, 180, 188, 560);                                // monitor
    put(w, 220, 278, 204, 418, 340, 0, 564);                               // threshold and level
}

static void plan_sampler(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->page == MPC_SAMPLER);
    plan_input(w);
    put(w, 640, 104, 426, 202, SCREEN_W + 4, 4, PAGE_SCALE);               // duration
    put(w, 780, 374, 158, 154, SCREEN_W + 342, 2, PAGE_SCALE);             // record
    put(w, 754, 534, 200, 196, SCREEN_W + 341, 119, SMALL_SCALE);          // max duration
    put(w, 620, 412, 66, 74, SCREEN_W + 80, 170, PAGE_SCALE);              // tuner / Auto Sampler
    put(w, 1016, 412, 74, 74, SCREEN_W + 200, 170, PAGE_SCALE);
}

static void plan_looper(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->page == MPC_LOOPER);
    plan_input(w);
    put(w, 440, 8, 800, 118, SCREEN_W, 0, SMALL_SCALE);
    s61_assert(w->pieces < PIECES);
    w->piece[w->pieces++] = (struct piece){426, 142, WIDTH - 426, 470, SCREEN_W, 72, SCREEN_W, 102};
    put(w, 456, 620, 800, 98, SCREEN_W, 176, SMALL_SCALE);
}

#define FIELDS_FROM 553
#define FIELDS_H 178                         /* rows of the two lines of fields */
#define FIELDS_TO 1258                       /* last column with a field */

static void plan_sample_edit(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->page == MPC_SAMPLE_EDIT);
    // Chop has its fields further to the left, Start at the edge, Cue where screen 1 would end.
    int chop = 0;
    for (int y = FIELDS_FROM + 6; y < FIELDS_FROM + 26 && !chop; y++) {
        for (int x = 31; x < 76; x++) {
            chop |= abs(bright(w->copy[y][x]) - bright(w->copy[y][x - 1])) > 40;
        }
    }
    int cut = chop ? 556 : 616;
    int scale = SCREEN_W * 1000 / (FIELDS_TO - cut);
    int fields = FIELDS_H * scale / 1000;
    int wave = WINDOW_ROWS - fields - 4;
    put(w, 12, 8, 542, 78, 2, 0, SMALL_SCALE);
    put(w, 880, 8, 176, 78, 366, 0, SMALL_SCALE);
    s61_assert(w->pieces < PIECES);
    w->piece[w->pieces++] = (struct piece){0, 136, WIDTH, 402, 0, 48, CANVAS_W, wave - 48};
    put(w, 20, FIELDS_FROM, cut - 22, FIELDS_H, 0, WINDOW_ROWS - fields, scale);
    put(w, cut, FIELDS_FROM, FIELDS_TO - cut, FIELDS_H, SCREEN_W, WINDOW_ROWS - fields, scale);
}

#define EVENTS_FROM 168

static void plan_list_edit(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->page == MPC_LIST_EDIT);
    int scale = 730, y = 0, arrow = EVENTS_FROM;
    // The fields at the top only while the cursor is there.
    if (w->cursor[0] >= 0 && w->cursor[3] < 110) {
        put(w, 430, 2, 390, 100, 40, 0, SMALL_SCALE);
        put(w, 990, 2, 214, 100, SCREEN_W + 40, 0, SMALL_SCALE);
        y = 62;
    }
    // Without a marked line, the arrow at the left end tells where it plays.
    for (int row = EVENTS_FROM; row < PAGE_BOTTOM; row++) {
        if (alike(w->copy[row][1], CURSOR)) {
            arrow = row;
            break;
        }
    }
    int head = 28 * scale / 1000;
    int height = (WINDOW_ROWS - y - head) * 1000 / scale;
    int from = list_from(w, 40, EVENTS_FROM, PAGE_BOTTOM, height, EVENT_LINE, arrow);
    for (int i = 0; i < 2; i++) {
        put(w, i ? 600 : 0, 126, i ? 657 : 598, 28, i * SCREEN_W, y, scale);
        put(w, i ? 600 : 0, from, i ? 657 : 598, height, i * SCREEN_W, y + head, scale);
    }
}

// While the encoder is a finger, all of the page on the left, and on the right what is around
// the finger. So with letters to pick: only a finger can.
static void plan_touch(struct window *w) {
    s61_assert(w != NULL);
    int width = SCREEN_W * 1000 / PAGE_SCALE;
    int height = WINDOW_ROWS * 1000 / PAGE_SCALE;
    int x = w->pointer[0] < 0 ? WIDTH / 2 : w->pointer[0];
    int y = w->pointer[0] < 0 ? HEIGHT / 2 : w->pointer[1];
    put(w, 0, 1, WIDTH, HEIGHT - 2, (SCREEN_W - 378) / 2, 0, 295);
    if (abs(x - w->view[0] - width / 2) > width / 2 - 60) w->view[0] = x - width / 2;
    if (abs(y - w->view[1] - height / 2) > height / 2 - 60) w->view[1] = y - height / 2;
    w->view[0] = clamp_to(w->view[0], 0, WIDTH - width);
    w->view[1] = clamp_to(w->view[1], 1, HEIGHT - 1 - height);
    put(w, w->view[0], w->view[1], width, height, SCREEN_W, 0, PAGE_SCALE);
    s61_assert(w->pieces == 2);
}

static void plan_page(struct window *w) {
    s61_assert(w != NULL);
    s61_assert(w->page >= MPC_BROWSER);
    s61_assert(w->page <= MPC_LOOPER);
    static void (*const plans[])(struct window *) = {
        NULL, plan_browser, plan_sampler, plan_sample_edit, plan_list_edit, plan_looper,
    };
    w->pieces = 0;
    if (w->pointer[0] >= 0 || w->covered) plan_touch(w);
    else plans[w->page](w);
    if (!w->covered) put_captions(w);
    s61_assert(w->pieces > 0);
    s61_assert(w->pieces <= PIECES);
}

// ---------------------------------------------------------------- one look
// Each tab has a line on top, gray or in color; an arrow has a gray box instead.
int window_tabs(const struct window *w) {
    s61_assert(w != NULL);
    int open = 7, first = 6, last = -1, arrows = 0;
    for (int i = 0; i < 6; i++) {
        int x = i * WIDTH / 6 + 107;
        uint32_t line = w->copy[TAB_ROW][x], box = w->copy[TAB_ROW + 9][x];
        if (alike(line, 0) && alike(box, 0)) continue;
        first = smaller(first, i);
        last = i;
        if (alike(line, 0)) arrows |= i == 0 ? 8 : 16;
        if ((int)(line >> 16 & 255) > 150) open = i;
    }
    int result = open == 7
        ? open + arrows
        : open + (first < open ? 8 : 0) + (last > open ? 16 : 0);
    s61_assert(result >= 0);
    s61_assert(result <= 31);
    return result;
}

// The round button of the Sampler has a white square while it records.
static int records(const struct window *w) {
    s61_assert(w != NULL);
    return w->page == MPC_SAMPLER
        && alike(w->copy[440][846], 0xFFFFFFu)
        && alike(w->copy[464][870], 0xFFFFFFu)
        && alike(w->copy[387][858], 0xCF1F3Eu);
}

int window_over(const struct window *w) {
    s61_assert(w != NULL);
    if (!on_page(w)) return PAGE_LIST;
    if (w->covered) return PAGE_LETTERS;
    return records(w) ? PAGE_RECORDS : PAGE_ITSELF;
}

// Clears the byte that holds no color. Returns 0 if the row is as before.
FAST static uint32_t compare_row(uint32_t *line, const uint32_t *before, int n) {
    s61_assert(line != NULL);
    s61_assert(before != NULL);
    s61_assert(n >= 0);
    s61_assert(n <= WIDTH);
    uint32_t other = 0;
    for (int i = 0; i < n; i++) {
        line[i] &= 0xFFFFFFu;
        other |= line[i] ^ before[i];
    }
    return other;
}

static void window_look_init(struct window *w) {
    s61_assert(w != NULL);
    w->phase = w->tries = 0;
    w->magnified = 0;
    memset(w->changed, 0, sizeof w->changed);
    memset(w->picture, 0, sizeof w->picture);
    w->new_from = 0;
    w->new_to = w->plugin || w->page ? COPY_ROWS : WINDOW_ROWS;
    w->view[0] = w->view[1] = -HEIGHT;
    w->pieces = w->plugin ? 0 : w->pieces;
    w->cursor[0] = -1;
    w->target[0] = w->target[2] = WIDTH / 2;
    w->target[1] = w->target[3] = PLUGIN_TOP + PLUGIN_H / 2;
    w->moved[0] = w->moved[1] = WIDTH;
    w->moved[2] = w->moved[3] = -1;
    w->moved_pixels = 0;
    w->marked = PLUGIN_CURSOR;
    s61_assert(w->new_to <= COPY_ROWS);
}

static int window_look_validate(
    struct picture *p,
    struct window *w,
    int is_new,
    int seen,
    int torn)
{
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    if (is_new) {
        if (torn * 16 > seen) return 0;      // the next look starts again
        w->found = 1;
        return 1;
    }
    if (w->full_screen && !w->plugin) {
        int want = on_page(w) ? 0 : w->full_screen;
        if (page_there(p) != want || (on_page(w) && letters_there(p) != w->covered)) {
            w->found = 0;
            return 0;
        }
    } else if (!w->full_screen && !w->plugin
               && lines_there(p, w->left, w->right, w->top, w->bottom) < 17) {
        w->found = 0;                        // it has grown or shrunk between the same sides
        return 0;
    } else if (torn) {
        // Gone, or in another size?
        if (torn * 2 > seen
            || (pixel(p, w->left, w->top) != EDGE && pixel(p, w->right, w->bottom) != EDGE)) {
            w->found = 0;
            return 0;
        }
    }
    return 1;
}

int window_look(struct picture *p, struct window *w) {
    s61_assert(p != NULL);
    s61_assert(w != NULL);
    static uint32_t line[WIDTH];
    int is_new = !w->found, torn = 0, changed = 0;
    if (is_new) {
        if (!find(p, w)) return WINDOW_NONE;
        window_look_init(w);
    }
    if (p->turned) read_turned(p, w);
    if (w->plugin) {
        w->covered = pixel(p, WIDTH - 3, 60) != w->back && pixel(p, WIDTH - 3, 100) != w->back;
    }
    memset(w->fresh, 0, sizeof w->fresh);
    int step = is_new ? 1 : STEP, seen = 0;
    for (int y = w->top + 1 + (is_new ? 0 : w->phase); y < w->bottom; y += step) {
        for (int k = 0; k < 2 * step - 1; k++) {
            // The row itself first, then the ones around it.
            int at = y + (k == 0 ? 0 : k < step ? -k : k - step + 1);
            if (at <= w->top || at >= w->bottom || w->fresh[at]) continue;
            w->fresh[at] = 1;
            seen += k == 0;
            int whole = read_row(p, w, at, line);
            torn += !whole;
            int text = text_end(w) + 1 - w->left;
            uint32_t other = compare_row(line + w->left, w->copy[at] + w->left, text);
            compare_row(line + w->left + text, w->copy[at] + w->left + text,
                        w->right + 1 - w->left - text);
            if (is_new || (whole && other)) {
                if (w->plugin) note_change(w, at, line, is_new);
                memcpy(w->copy[at] + w->left, line + w->left,
                       (size_t)(w->right - w->left + 1) * 4);
                w->changed[at] = 1;
                changed = 1;
            }
            if (k == 0 && (!other || !whole)) break;
        }
    }
    if (!window_look_validate(p, w, is_new, seen, torn)) return WINDOW_NONE;
    // Torn rows are read again, but nobody waits for them forever.
    w->tries = torn ? w->tries + 1 : 0;
    if (!torn || w->tries >= PATIENCE) w->phase = (w->phase + 1) % STEP;
    return torn && w->tries < PATIENCE ? WINDOW_TORN : changed ? WINDOW_CHANGED : WINDOW_SAME;
}

// ---------------------------------------------------------------- the S61's picture
// Each pixel is the mean of the MPC's pixels under it, by how much of each it covers. The mean
// is taken of the squares, which is close to the light they give: otherwise thin letters get too
// dim. The MPC's gray captions are hard to read this small, so lighter grays get lifted further.
#define LIFT_FROM 64

static uint8_t root[4096];

static void make_table(void) {
    for (int i = 0; i < 4096; i++) {
        double v = sqrt(16.0 * i + 8);
        if (v > LIFT_FROM) {
            v = LIFT_FROM + (255 - LIFT_FROM) * pow((v - LIFT_FROM) / (255 - LIFT_FROM), 0.75);
        }
        root[i] = (uint8_t)(v < 255 ? v + 0.5 : 255);
    }
    s61_assert(root[0] > 0);
    s61_assert(root[4095] == 255);
}

// Four numbers at once, which the compiler turns into NEON on the MPC: blue, green, red, zero.
typedef uint16_t short4 __attribute__((vector_size(8)));
typedef uint32_t long4 __attribute__((vector_size(16)));

// A row of the MPC's picture in the width of the S61's: the mean of the squares, 0-65025.
FAST static void shrink_row(const uint32_t *line, const struct piece *a, long4 *out) {
    s61_assert(line != NULL);
    s61_assert(a != NULL);
    s61_assert(out != NULL);
    s61_assert(a->w > 0);
    s61_assert(a->w <= WIDTH);
    s61_assert(a->to_w > 0);
    s61_assert(a->to_w <= CANVAS_W);
    static short4 square[WIDTH];
    const uint8_t *in = (const uint8_t *)line;
    uint16_t *to = (uint16_t *)square;
    for (int i = 0; i < 4 * a->w; i++) to[i] = (uint16_t)(in[i] * in[i]);
    uint32_t step = ((uint32_t)a->w << 8) / (uint32_t)a->to_w; // in 256ths of a pixel
    uint32_t at = 0;
    uint32_t share = (1u << 22) / step;                        // keeps intermediates in 32 bits
    for (int i = 0; i < a->to_w; i++) {
        uint32_t end = at + step;
        long4 sum = {0};
        while (at < end) {
            uint32_t next = (at | 255) + 1;
            uint32_t part = (next < end ? next : end) - at;
            sum += __builtin_convertvector(square[at >> 8], long4) * part;
            at += part;
        }
        out[i] = (sum >> 8) * share >> 14;
    }
}

FAST static void add_row(long4 *sum, const long4 *row, int n, uint32_t part) {
    s61_assert(sum != NULL);
    s61_assert(row != NULL);
    s61_assert(n >= 0);
    s61_assert(n <= CANVAS_W);
    for (int x = 0; x < n; x++) sum[x] += row[x] * part;
}

FAST static void finish_row(const long4 *sum, int n, uint32_t share, uint32_t *out) {
    s61_assert(sum != NULL);
    s61_assert(out != NULL);
    s61_assert(n >= 0);
    s61_assert(n <= CANVAS_W);
    for (int x = 0; x < n; x++) {
        long4 v = (sum[x] >> 8) * share >> 18;
        out[x] = (uint32_t)root[v[2]] << 16 | (uint32_t)root[v[1]] << 8 | root[v[0]];
    }
}

// Draw the rows of a part that show rows of the MPC that changed. Most rows of a window look
// like the one above them, and are not worked out again.
static void draw_piece(struct window *w, const struct piece *a, int all) {
    s61_assert(w != NULL);
    s61_assert(a != NULL);
    s61_assert(a->w > 0);
    s61_assert(a->h > 0);
    s61_assert(a->to_w > 0);
    s61_assert(a->to_h > 0);
    s61_assert(a->to_x >= 0);
    s61_assert(a->to_x + a->to_w <= CANVAS_W);
    s61_assert(a->to_y >= 0);
    s61_assert(a->to_y + a->to_h <= COPY_ROWS);
    static long4 row[2][CANVAS_W], sum[CANVAS_W];
    int kept[2] = {-1, -1}, turn = 0, last = -1;
    uint32_t step = ((uint32_t)a->h << 8) / (uint32_t)a->to_h;
    uint32_t share = (1u << 22) / step;
    for (int i = 0; i < a->to_h; i++) {
        uint32_t at = (uint32_t)i * step, end = at + step;
        uint32_t *out = w->picture[a->to_y + i] + a->to_x;
        int first = a->y + (int)(at >> 8), needed = all;
        for (uint32_t y = at >> 8; y <= (end - 1) >> 8 && !needed; y++) {
            needed = w->changed[a->y + (int)y];
        }
        if (!needed) {
            last = -1;
            continue;
        }
        w->new_from = smaller(w->new_from, a->to_y + i);
        w->new_to = larger(w->new_to, a->to_y + i + 1);
        int alone = w->like[a->y + (int)((end - 1) >> 8)] <= first ? w->like[first] : -1;
        if (alone >= 0 && alone == last) {
            memcpy(out, out - CANVAS_W, (size_t)a->to_w * 4);
            continue;
        }
        last = alone;
        memset(sum, 0, (size_t)a->to_w * sizeof sum[0]);
        while (at < end) {
            int y = w->like[a->y + (int)(at >> 8)];
            uint32_t part = 0;
            do {
                uint32_t next = (at | 255) + 1;
                uint32_t more = (next < end ? next : end) - at;
                part += more;
                at += more;
            } while (at < end && w->like[a->y + (int)(at >> 8)] == y);
            int k = kept[0] == y ? 0 : kept[1] == y ? 1 : -1;
            if (k < 0) {
                k = turn;
                turn = !turn;
                shrink_row(w->copy[y] + a->x, a, row[k]);
                kept[k] = y;
            }
            add_row(sum, row[k], a->to_w, part);
        }
        finish_row(sum, a->to_w, share, out);
    }
}

static void paint(struct window *w, int x, int y, int width, int height, uint32_t color) {
    s61_assert(w != NULL);
    s61_assert(color <= 0xFFFFFFu);
    int y_end = smaller(y + height, COPY_ROWS);
    int x_end = smaller(x + width, CANVAS_W);
    for (int i = larger(y, 0); i < y_end; i++) {
        for (int k = larger(x, 0); k < x_end; k++) w->picture[i][k] = color;
    }
}

// The thin red box would nearly vanish when it is shrunk, so it is drawn anew.
static void draw_cursor(struct window *w, const struct piece *a) {
    s61_assert(w != NULL);
    s61_assert(a != NULL);
    s61_assert(a->w > 0);
    s61_assert(a->h > 0);
    const int *c = w->cursor;
    int x0 = a->to_x + (c[0] - a->x) * a->to_w / a->w;
    int x1 = a->to_x + (c[2] - a->x) * a->to_w / a->w;
    int y0 = a->to_y + (c[1] - a->y) * a->to_h / a->h;
    int y1 = a->to_y + (c[3] - a->y) * a->to_h / a->h;
    int left = a->to_x, right = a->to_x + a->to_w - 1;
    int top = a->to_y, bottom = a->to_y + a->to_h - 1;
    if (x1 < left || x0 > right || y1 < top || y0 > bottom) return;
    int from = larger(x0, left), to = smaller(x1, right);
    int up = larger(y0, top), down = smaller(y1, bottom);
    if (y0 >= top) paint(w, from, y0, to - from + 1, 1, CURSOR);
    if (y1 <= bottom) paint(w, from, y1, to - from + 1, 1, CURSOR);
    if (x0 >= left) paint(w, x0, up, 1, down - up + 1, CURSOR);
    if (x1 <= right) paint(w, x1, up, 1, down - up + 1, CURSOR);
}

// A cross with a free middle, so that what it points at can be seen.
static void draw_pointer(struct window *w, const struct piece *a, int size) {
    s61_assert(w != NULL);
    s61_assert(a != NULL);
    s61_assert(a->w > 0);
    s61_assert(a->h > 0);
    s61_assert(size > 0);
    int x = a->to_x + (w->pointer[0] - a->x) * a->to_w / a->w;
    int y = a->to_y + (w->pointer[1] - a->y) * a->to_h / a->h;
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < 4; k++) {
            int along = k & 1 ? size / 3 : -size;
            int edge = pass ? 0 : 1;
            int n = size - size / 3;
            struct piece bar = k < 2
                ? (struct piece){.x = x + along, .y = y, .w = n, .h = 1}
                : (struct piece){.x = x, .y = y + along, .w = 1, .h = n};
            int left = larger(bar.x - edge, a->to_x);
            int right = smaller(bar.x + bar.w + edge, a->to_x + a->to_w);
            int top = larger(bar.y - edge, a->to_y);
            int bottom = smaller(bar.y + bar.h + edge, a->to_y + a->to_h);
            paint(w, left, top, right - left, bottom - top, pass ? 0xFFFFFFu : 0u);
        }
    }
}

void window_taken(struct window *w) {
    s61_assert(w != NULL);
    w->new_from = COPY_ROWS;
    w->new_to = 0;
}

static int window_draw_plan(struct window *w, int any) {
    s61_assert(w != NULL);
    int cursor_moved = 0;
    if (w->plugin) {
        int cursor[4];
        memcpy(cursor, w->cursor, sizeof cursor);
        if (any) find_plugin_cursor(w);
        plan_plugin(w);
        cursor_moved = memcmp(cursor, w->cursor, sizeof cursor) != 0;
        memcpy(w->drawn, w->pointer, sizeof w->drawn);
        w->moved[0] = w->moved[1] = WIDTH;
        w->moved[2] = w->moved[3] = -1;
        w->moved_pixels = 0;
    } else {
        find_cursor(w);
        if (on_page(w)) plan_page(w);
        else plan(w);
        memcpy(w->drawn, w->pointer, sizeof w->drawn);
    }
    s61_assert(w->pieces <= PIECES);
    return cursor_moved;
}

static void window_draw_background(struct window *w) {
    s61_assert(w != NULL);
    if (on_page(w)) {
        paint(w, 0, 0, CANVAS_W, WINDOW_ROWS, w->copy[PAGE_HEADER_H - 3][WIDTH - 3]);
        return;
    }
    if (w->plugin) return;
    uint32_t back = w->full_screen == WINDOW_LIST
        ? TITLE_BACK
        : w->copy[w->top + 1 + w->header][w->full_screen ? w->right - 2 : w->left + 2];
    for (int screen = 0; screen < 2; screen++) {
        paint(w, screen * SCREEN_W + 1, WINDOW_TITLE_H,
              SCREEN_W - 2, WINDOW_ROWS - WINDOW_TITLE_H - 1, back);
    }
    paint(w, 0, 0, CANVAS_W, WINDOW_TITLE_H,
          w->header ? w->copy[w->top + 2][w->right - 2] : back);
}

int window_draw(struct window *w) {
    s61_assert(w != NULL);
    struct piece old[PIECES];
    int pieces = w->pieces, any = 0;
    if (!root[4095]) make_table();
    if (!w->found) return 0;
    for (int y = w->top + 1; y < w->bottom; y++) {
        if (!w->changed[y]) continue;
        if (!w->plugin) look_through(w, y);
        any = 1;
    }
    int moved = (w->plugin || w->page) && memcmp(w->pointer, w->drawn, sizeof w->drawn) != 0;
    for (int y = w->top + 1; y < w->bottom; y++) {
        // The first of the equal rows above it, or itself.
        if ((w->changed[y] || w->changed[y - 1]) && any) {
            size_t bytes = (size_t)(w->right - w->left + 1) * 4;
            w->same[y] = y > w->top + 1
                && memcmp(w->copy[y] + w->left, w->copy[y - 1] + w->left, bytes) == 0;
        }
        w->like[y] = w->same[y] ? w->like[y - 1] : (short)y;
    }
    if (!any && !moved && w->new_to <= w->new_from) return 0;
    memcpy(old, w->piece, sizeof old);
    int cursor_moved = window_draw_plan(w, any);
    moved = moved || cursor_moved;
    int height = w->plugin || w->page ? COPY_ROWS : WINDOW_ROWS;
    int all = moved || pieces != w->pieces
        || memcmp(old, w->piece, sizeof(struct piece) * (size_t)pieces) != 0
        || w->new_to == height;
    if (all) {
        memset(w->picture, 0, sizeof w->picture);
        w->new_from = 0;
        w->new_to = height;
        window_draw_background(w);
    }
    for (int i = 0; i < w->pieces; i++) draw_piece(w, &w->piece[i], all);
    if (w->cursor[0] >= 0) {
        int start_piece = (w->header || w->plugin) && w->pieces > 1 ? 1 : 0;
        for (int i = start_piece; i < w->pieces; i++) draw_cursor(w, &w->piece[i]);
    }
    if ((w->plugin || on_page(w)) && w->pointer[0] >= 0) {
        for (int i = 0; i < 2; i++) {
            draw_pointer(w, &w->piece[i + (w->plugin != 0)], i == 0 ? 9 : 15);
        }
    }
    memset(w->changed, 0, sizeof w->changed);
    s61_assert(w->new_to <= COPY_ROWS);
    return w->new_to > w->new_from;
}
