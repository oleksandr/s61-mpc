// Reads the MPC's Next Sequence and Song screens: the names, lengths and tempos of the sequences
// and the steps of the song, which no script can. Names are taken as pictures. A number that is
// not surely right is left out.

#ifndef SEQUENCES_H
#define SEQUENCES_H

#include "meters.h"
#include "screens.h"

#define SEQUENCES 128
#define SEQUENCE_ROWS 8                      /* that the list on either screen shows */
#define SEQUENCE_PADS 16

// What the MPC shows. Its Main page has channel strips that are narrow or wide; no Lua consumer
// yet distinguishes SEQ_MAIN from SEQ_MAIN_WIDE.
enum { SEQ_NOTHING, SEQ_NEXT, SEQ_SONG, SEQ_KEYBOARD, SEQ_MAIN, SEQ_MAIN_WIDE };

struct sequence_view {
    int screen;                              /* one of these */
    int current;                             /* marked row: sequence or step, 0 = not in sight */
    struct sequence_row {
        int number;                          /* sequence or step, 0 = not known */
        int sequence, repeats;               /* of a step: repeats 0 = HOLD */
        int bars;                            /* -1 = not known, or it has none */
        int tempo;                           /* in hundredths, -1 = unknown; Next Sequence only */
    } row[SEQUENCE_ROWS];
    int end;                                 /* step after the last one, 0 = not in sight */
    int song;                                /* number of the song, 0 = not known */
    struct {
        int number;                          /* of the sequence, 0 = not known */
        int named;                           /* 0 = the pad is empty */
        int bars, tempo;                     /* only in Song, as in a row */
    } pad[SEQUENCE_PADS];
};

// What of the picture is one of the screens, with nothing over it.
int sequences_shown(struct picture *p);

// One look at the MPC's screen. Only what was the same in two looks counts, because the MPC may
// be drawing. Returns how it went: bits of these.
enum {
    SEQ_CHANGED = 1,                         /* the view is not what it was: tell the script */
    SEQ_AGAIN = 2,                           /* something changes just now: look again soon */
    SEQ_NAMES = 4                            /* there are new names, see sequences_name */
};
int sequences_look(struct picture *p, struct sequence_view *view);
void sequences_forget(void);                 /* another project, or a new start */

// The next new name: which sequence it belongs to, from 0, or SONG_NAME. -1 = there is none.
int sequences_name(struct name_picture *name);

// Write the view as sequences.lua for the script. Returns 0 if that failed.
// See kompleteKontrolS61Controls.lua.
int sequences_write(const char *path, const struct sequence_view *view);

#endif
