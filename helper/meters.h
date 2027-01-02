// Reads the level meters off a picture of the MPC's screen (1280 x 800).
//
// The MPC tells a script no levels, but it draws them. The Track Mixer's Volume tab has two bars
// for each of eight tracks, the Main page two for the current track and two for the main output.
// This finds how high each bar reaches with few looks at the picture, because the MPC's screen
// memory is slow to read.

#ifndef METERS_H
#define METERS_H

#include <stdint.h>

#define METER_STRIPS 8
#define METER_FULL 508                       /* a level at the top of the scale, +6 dB */

// The picture. If turned, it is stored on its side, 800 x 1280, as the screen of Gen 1 takes it.
struct picture {
    const volatile uint32_t *pixels;         /* 0xXXRRGGBB */
    int turned;
    unsigned long looks;                     /* pixels read so far */
};

// Where a strip of the Track Mixer stands: 1, 2, ... = the tracks, then from MASTERS + 1 on
// submixes 1-8, returns 1-4 and the outputs. 0 = unknown.
#define MASTERS 1000
static inline int meters_place(char kind, int number) {
    switch (kind) {
        case 'T': return number >= 1 && number < MASTERS ? number : 0;
        case 'B': return number >= 1 && number <= 8 ? MASTERS + number : 0;
        case 'R': return number >= 1 && number <= 4 ? MASTERS + 8 + number : 0;
        case 'O': return number >= 1 && number <= 16 ? MASTERS + 12 + number : 0;
        default: return 0;
    }
}

struct strip {
    int used;                                /* 0 = nothing here */
    int place;                               /* see above */
    uint32_t color;                          /* the track's, 0xRRGGBB */
    int level[2];                            /* left and right, 0-METER_FULL; fader scale */
};

// 1 if the picture shows the Track Mixer's Volume tab with nothing over it.
int meters_mixer_shown(struct picture *p);

// The number of the first track there, or 0 if it cannot be read. The others follow it.
int meters_first_track(struct picture *p);

// What the strips of its Effects tab are, such as t12 = track 12, s1 = submix 1, r1 = return 1,
// o1 = the first output, or empty if there is none or it cannot be read. Returns 0 if that tab
// is not shown with nothing over it.
#define METER_STRIP_NAME 8
int meters_effects_strips(struct picture *p, char strips[METER_STRIPS][METER_STRIP_NAME]);

// Read all strips of the Track Mixer.
void meters_read_mixer(struct picture *p, struct strip strips[METER_STRIPS]);

// 1 if the picture shows the Main page with nothing over its meters.
int meters_main_shown(struct picture *p);

// Width of its channel strips: 0 = another page, 1 = narrow, 2 = wide. No Lua consumer yet.
int meters_main_width(struct picture *p);

// Read the Main page: 0 = the current track, 1 = the main output. The strips there can be narrow
// or wide, and one of the two can be missing: the MPC shows a return or a single pad in its place.
void meters_read_main(struct picture *p, struct strip strips[2]);

// 1 if the picture shows Arrange with nothing over it.
int meters_arrange_shown(struct picture *p);

// The tracks on its timeline, from the top: where each lane begins, how high it is and its color.
#define LANES_MAX 40
struct lane { int y, h; uint32_t color; };
int meters_find_lanes(struct picture *p, struct lane lanes[LANES_MAX]);

// Where a lane has notes, audio or automation: one number per cell, 0 = nothing there. The cells
// divide the timeline from edge to edge, which is the whole song at the lowest zoom.
// It looks at every other column, so read once with odd = 0 and once with 1 for short notes.
#define LANE_CELLS 160
void meters_read_lane(
    struct picture *p,
    const struct lane *lane,
    int odd,
    unsigned char cells[LANE_CELLS]);

// A level in dB; -100 for silence.
double meters_db(int level);

#endif
