// The waveform on the MPC's SAMPLES page, read from a copy of its screen: not the picture, only
// how far the sound reaches in each column and where the start and end are. The page of a sound
// draws it in its own way.

#ifndef WAVE_H
#define WAVE_H

#include "meters.h"

#define WAVE_COLUMNS 464
#define WAVE_MPC_W 1280                      // MPC screen width and rows holding the waveform
#define WAVE_MPC_Y 110
#define WAVE_MPC_H 241
#define WAVE_SAMPLE_Y 128                    // a sample takes fewer rows than an oscillator
#define WAVE_SAMPLE_H 222

struct wave {
    short up[WAVE_COLUMNS], down[WAVE_COLUMNS];  // from the middle, 0-1000
    int start, end, loop;                        // columns, or -1 = not in sight
    int head;                                    // where it plays now, or -1
};

// What the picture shows of the MPC's Track Edit: 0 = not the page with a drum pad's sample, or
// something lies over it. 1-8 = the layer that is open there, a sample or nothing. 9-16 = the
// same with an oscillator.
int wave_page(struct picture *p);

// On that page: 1 = Reverse is on, 2 = Pad Loop, 3 = both. + 4 = the MPC edits all keygroups of
// the track at once.
int wave_switches(struct picture *p);

// The page with a pad's insert effects: PAD_PAGE + 1, 2, 4 and 8 for the slots that are on +
// PAD_ALL if they are on as a whole. The Pad Mixer's window with those of a keygroup is the
// same. Or the MPC's Load window over either: PAD_WINDOW, + 1 if the name in it is that of the
// S61's file. Or the Effects tab of the Pad Mixer: PAD_MIXER + the column, 0-7, of the keygroup
// that is chosen. Or PAD_EDIT: another page of Track Edit. 0 = none of them. + PAD_EVERY on a
// page of Track Edit with All in its Keygroup field.
// PAD_MIXER, PAD_EDIT and PAD_EVERY are new: inserts.lua does not yet act on them.
enum { PAD_ALL = 16, PAD_WINDOW = 32, PAD_PAGE = 64, PAD_MIXER = 128, PAD_EDIT = 256, PAD_EVERY = 512 };
int wave_pad_effects(struct picture *p);

// Copy its waveform to rows: WAVE_MPC_H rows of WAVE_MPC_W pixels.
void wave_copy(struct picture *p, uint32_t *rows);

// Mono samples have the whole height, stereo ones a half for each channel. An oscillator is one
// curve on the whole height, without markers. A picture does not always tell mono from stereo, so
// the script says what it is, if the MPC tells it.
enum { WAVE_SAMPLE = 1, WAVE_OSCILLATOR, WAVE_MONO, WAVE_STEREO };

// rows: as wave_copy fills them, 0xRRGGBB. Returns 0 if there is no waveform.
int wave_read(const uint32_t *rows, int kind, struct wave *wave);

#endif
