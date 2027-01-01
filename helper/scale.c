// Reads the root note and the scale off the MPC's Pad Perform window. No script function tells
// them, and the project's file has them only once it is saved.
//
// The MPC draws the same text the same way each time, so shapes of its letters and names are
// enough. A name can stand on a lighter ground, where the cursor is: only what is nearly white
// counts.

#include "scale.h"
#include "s61_assert.h"

#include <stdlib.h>

#define LETTER_X 63                          /* on the MPC's screen: the root, */
#define LETTER_Y 361
#define LETTER_ROWS 26
#define LETTER_COLUMNS 20
#define ROOT_END 122
#define LETTER_SLACK 14                      /* points that may differ; letters differ by >= 36 */
#define NAME_X 179                           /* and the name of the scale */
#define NAME_END 376
#define NAME_Y 350
#define NAME_ROWS 46
#define NAME_SLACK 130                       /* here it is 300 or more */
#define STEM 15                              /* rows of the line that a b starts with */

#define SCALE_SCREEN_W 1280
#define SCALE_SCREEN_H 800
#define SCALE_ROOT_LETTER_COUNT 7
#define SCALE_WHITE_SUM_MIN 460

#include "scale_shapes.h"

S61_STATIC_ASSERT(LETTER_X >= 0 && LETTER_X + LETTER_COLUMNS <= SCALE_SCREEN_W,
                  "root letter x-range must fit screen width");
S61_STATIC_ASSERT(LETTER_Y >= 0 && LETTER_Y + LETTER_ROWS <= SCALE_SCREEN_H,
                  "root letter y-range must fit screen height");
S61_STATIC_ASSERT(LETTER_COLUMNS <= 32,
                  "letter_shapes bitmask width must fit uint32_t");
S61_STATIC_ASSERT(ROOT_END > LETTER_X && ROOT_END <= SCALE_SCREEN_W,
                  "root accidental scan range must fit screen width");
S61_STATIC_ASSERT(NAME_X >= 0 && NAME_END > NAME_X && NAME_END <= SCALE_SCREEN_W,
                  "scale name x-range must fit screen width");
S61_STATIC_ASSERT(NAME_Y >= 0 && NAME_Y + NAME_ROWS <= SCALE_SCREEN_H,
                  "scale name y-range must fit screen height");
S61_STATIC_ASSERT(sizeof(letter_shapes) / sizeof(letter_shapes[0]) == SCALE_ROOT_LETTER_COUNT,
                  "letter_shapes must hold exactly A..G");
S61_STATIC_ASSERT(sizeof(scale_shapes) / sizeof(scale_shapes[0]) > 0U,
                  "scale_shapes must be non-empty");

static int is_white(const struct window *w, int x, int y) {
    s61_assert(w != NULL);
    s61_assert(x >= 0);
    s61_assert(x < SCALE_SCREEN_W);
    s61_assert(y >= 0);
    s61_assert(y < SCALE_SCREEN_H);

    uint32_t c = w->copy[y][x];
    uint32_t sum = ((c >> 16) & 255U) + ((c >> 8) & 255U) + (c & 255U);
    return sum > SCALE_WHITE_SUM_MIN;
}

static int white_in(const struct window *w, int x, int from, int rows) {
    s61_assert(w != NULL);
    s61_assert(x >= 0);
    s61_assert(x < SCALE_SCREEN_W);
    s61_assert(from >= 0);
    s61_assert(rows > 0);
    s61_assert(from + rows <= SCALE_SCREEN_H);

    int ink = 0;
    for (int y = from; y < from + rows; y++) {
        ink += is_white(w, x, y);
    }
    s61_assert(ink >= 0);
    s61_assert(ink <= rows);
    return ink;
}

static int read_root(const struct window *w) {
    s61_assert(w != NULL);

    for (int letter = 0; letter < SCALE_ROOT_LETTER_COUNT; letter++) {
        int other = 0;
        for (int y = 0; y < LETTER_ROWS && other <= LETTER_SLACK; y++) {
            for (int x = 0; x < LETTER_COLUMNS; x++) {
                int expected = (int)((letter_shapes[letter][y] >> x) & 1U);
                other += is_white(w, LETTER_X + x, LETTER_Y + y) != expected;
            }
        }
        if (other <= LETTER_SLACK) {
            int result = 'A' + letter;
            s61_assert(result >= 'A');
            s61_assert(result <= 'G');
            return result;
        }
    }
    return 0;
}

// What stands behind the letter, after a gap: 'b', '#' or nothing.
static char read_sign(const struct window *w) {
    s61_assert(w != NULL);

    int x = LETTER_X;
    while (x < ROOT_END && !white_in(w, x, LETTER_Y, LETTER_ROWS)) {
        x++;
    }
    while (x < ROOT_END && white_in(w, x, LETTER_Y, LETTER_ROWS)) {
        x++;
    }
    while (x < ROOT_END && !white_in(w, x, LETTER_Y, LETTER_ROWS)) {
        x++;
    }
    s61_assert(x >= LETTER_X);
    s61_assert(x <= ROOT_END);
    if (x >= ROOT_END - 1) {
        return 0;
    }

    int stem_here = white_in(w, x, LETTER_Y, LETTER_ROWS) >= STEM;
    int stem_next = white_in(w, x + 1, LETTER_Y, LETTER_ROWS) >= STEM;
    return (stem_here || stem_next) ? 'b' : '#';
}

const char *scale_read(const struct window *w, char root[3]) {
    s61_assert(w != NULL);
    s61_assert(root != NULL);

    int columns[NAME_END - NAME_X];
    for (int x = 0; x < NAME_END - NAME_X; x++) {
        columns[x] = white_in(w, NAME_X + x, NAME_Y, NAME_ROWS);
    }

    const size_t shape_count = sizeof(scale_shapes) / sizeof(scale_shapes[0]);
    for (size_t i = 0; i < shape_count; i++) {
        const char *shape = scale_shapes[i].columns;
        s61_assert(shape != NULL);
        s61_assert(scale_shapes[i].name != NULL);

        int other = 0;
        for (int x = 0; x < NAME_END - NAME_X && other <= NAME_SLACK; x++) {
            int expected = *shape != '\0' ? (*shape - 'A') : 0;
            other += abs(columns[x] - expected);
            shape += (*shape != '\0');
        }
        if (other > NAME_SLACK) {
            continue;
        }
        root[0] = (char)read_root(w);
        root[1] = read_sign(w);
        root[2] = '\0';
        if (root[0] != '\0') {
            s61_assert(root[0] >= 'A');
            s61_assert(root[0] <= 'G');
            s61_assert(root[2] == '\0');
            return scale_shapes[i].name;
        }
        return NULL;
    }
    return NULL;
}
