// Copies the MPC's open window from a picture of its screen (1280 x 800) to the S61's two screens.
//
// Every window of the MPC looks alike: one gray line around it, a black header with the title and a
// close button, a dark gray body, and one thin red box around the field that has the cursor. That
// is enough to find it and to pick what to show, so there is no list of windows here. A few, for
// saving and exporting, fill the screen instead, with a lighter header. So have the list and the
// number pad that a push on a field opens.
//
// The MPC's screen memory is slow to read. So this looks at every sixth row, each time at others,
// and reads the rows between only where one has changed.
//
// A plugin's page is no window: it fills the MPC's screen between the header and the six page tabs.
// The left screen shows all of it, the right one the part around the control that was last picked
// or moved. The tabs go above F1-F6.
//
// Five of the MPC's own pages, its Browser and so on, are copied as well. All of one would be too
// small to read. So for each there is a plan of its parts and their places on the two screens. A
// list or number pad that opens over a page is found as over a window.

#ifndef WINDOW_H
#define WINDOW_H

#include "meters.h"
#include <stddef.h>
#include "screens.h"

#define PIECES 24
#define WINDOW_TITLE_H 22                    /* title strip at top of left screen */
#define COPY_ROWS SCREEN_H                   /* rows under captions, then caption rows */

struct piece {                               /* part of window and its place on S61 screens */
    int x, y, w, h;                          /* on the MPC */
    int to_x, to_y, to_w, to_h;
};

struct window_row {                          /* what a row of the window holds */
    int from, to;                            /* anything but background; from > to = nothing */
    int red_from, red_to;                    /* longest line in cursor color, likewise */
    uint32_t color;                          /* on a plugin's page: color of that line */
};

struct window {
    int found;
    int full_screen;                         /* no border: WINDOW_PAGE, _LIST, or _PAD */
    int left, top, right, bottom;            /* the gray border line */
    int header;                              /* rows of header under border */
    struct piece piece[PIECES];              /* title, then body parts; more on a page */
    int pieces;
    int cursor[4];                           /* red box: left, top, right, bottom; < 0 = none */
    int from, to;                            /* columns of the body that hold something */
    int magnified;                           /* second part is neighborhood of cursor */
    int phase;                               /* which rows come next */
    int tries;                               /* looks since last one without a torn row */
    int new_from, new_to;                    /* rows of picture changed since window_taken */
    unsigned long rows_read;
    int plugin;                              /* set by caller: look for plugin's page */
    int page;                                /* or MPC page: MPC_BROWSER..MPC_LOOPER */
    int turning;                             /* one of S61's knobs is in use */
    int pointer[2];                          /* pointer position on MPC; x < 0 = none */
    int drawn[2];                            /* pointer position in picture */
    int view[2];                             /* page list and cursor view start rows */
    int covered;                             /* something large is open over the page */
    int target[4];                           /* right screen target: left, top, right, bottom */
    int moved[4];                            /* changed bounds since last window_draw */
    int moved_pixels;
    uint32_t back;                           /* color of page's header */
    uint32_t marked;                         /* color of box around control with cursor */
    struct window_row row[800];
    unsigned char changed[800], fresh[800];
    unsigned char same[800];                 /* equal to the row above it */
    short like[800];                         /* first of equal rows it belongs to */
    uint32_t copy[800][1280];                /* the window as it was read */
    uint32_t picture[COPY_ROWS][CANVAS_W];   /* 0xRRGGBB */
};

enum { MPC_BROWSER = 1, MPC_SAMPLER, MPC_SAMPLE_EDIT, MPC_LIST_EDIT, MPC_LOOPER };
enum { WINDOW_PAGE = 1, WINDOW_LIST, WINDOW_PAD };
enum { WINDOW_NONE, WINDOW_SAME, WINDOW_CHANGED, WINDOW_TORN };

// Forget the window, so that the next look searches for one.
void window_forget(struct window *w);

// Which page of a plugin is open, from the row of tabs: 0-5 = the tab above that F key, 7 = none
// that shows, + 8 or 16 if there is something on its left or right: another tab, or an arrow.
int window_tabs(const struct window *w);

// State of one of the MPC's own pages, with numbers that no tabs have: a list, number pad, or
// typing keys open over it, or the Sampler recording.
enum { PAGE_ITSELF = 6, PAGE_LIST = 14, PAGE_LETTERS = 22, PAGE_RECORDS = 30 };
int window_over(const struct window *w);

// One look. WINDOW_TORN: the MPC is just drawing, and what it has not finished was left out.
int window_look(struct picture *p, struct window *w);

// Put what has changed into w->picture. Returns 1 if that changed.
int window_draw(struct window *w);
void window_taken(struct window *w);

// Read pixels that lie one after another in screen memory, in the way that is fastest there.
void window_read(uint32_t *to, const uint32_t *from, size_t n);

#endif
