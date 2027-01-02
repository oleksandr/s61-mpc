// The pages on the S61's two color screens.
//
// screens.c draws them from short texts that the script sends, one text per slot. It knows nothing
// about USB. display.c sends the finished pictures to the keyboard.

#ifndef SCREENS_H
#define SCREENS_H

#include <stdint.h>

#include "wave.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define CANVAS_W (2 * SCREEN_W)              /* both screens, drawn as one picture */
#define WINDOW_Y 36                          /* copy of MPC's window fills rows from here on */
#define WINDOW_ROWS (SCREEN_H - WINDOW_Y)

// Slots. Those with "8 *" or a similar note hold one text per column, left to right.
enum {
    S_PAGE = 0,                              /* qlinks track mixer clips steps popup idle setup
                                                legend effects fxlist plugins keygroups kits types
                                                remove tracks settings plugin arrange tools letters
                                                sound sequences song */
    S_TRACK_NAME = 1,                        /* 8 * name, empty = no track */
    S_TRACK_COLOR = 9,                       /* 8 * rrggbb */
    S_TRACK_FLAGS = 17,                      /* 8 * letters: c current, m muted, s soloed, a armed,
                                                q silenced by another track's solo. In front of
                                                them, what is no track: R1-R4 = returns, O1 = the
                                                main output, B1 = submix 1 */
    S_TRACK_LEVEL = 25,                      /* 8 * fader, 0-1000 */
    S_TRACK_VOLUME = 33,                     /* 8 * volume as text */
    S_TRACK_PAN = 41,                        /* 8 * -50 to 50, empty = no pan */
    S_KNOB_NAME = 49,                        /* 8 * empty = this knob does nothing */
    S_KNOB_VALUE = 57,                       /* 8 * value as text */
    S_KNOB_BAR = 65,                         /* 8 * 0-1000, with a leading b from the center,
                                                empty = no bar */
    S_FOCUS = 73,                            /* 0-7 = the knob being turned, or empty */
    S_OTHER_NAME = 74,                       /* 8 * the Q-Links of the other page */
    S_OTHER_VALUE = 82,
    S_FIRST_TRACK = 90,                      /* number of the first track shown, 0 = returns,
                                                outputs or submixes */
    S_NUMBER = 91,                           /* current track: number, name, color, type, preset */
    S_NAME = 92,
    S_COLOR = 93,
    S_TYPE = 94,
    S_PRESET = 95,
    S_POSITION = 96,                         /* "bar beat tick" */
    S_PLAYING = 97,                          /* 1 = playing */
    S_TEMPO = 98,
    S_DIVISION = 99,
    S_SWING = 100,
    S_PROGRESS = 101,                        /* 0-1000 through sequence, or its loop while on */
    S_LOOP = 102,                            /* 1 = on */
    S_KNOB_PAGE = 104,                       /* 1 or 2, on the Q-Links page */
    S_PRESET_NUMBER = 105,
    S_PRESET_LIST = 106,                     /* 5 * preset names, the current one in the middle, on
                                                the Track page */
    S_FIRST_ROW = 117,                       /* number of first clip row shown, 0 = arrangement */
    S_ROW = 118,                             /* 0-5 = the row the buttons launch */
    S_BUTTON = 119,                          /* 8 * button captions in a popup and Shift legend */
    S_CLIP = 128,                            /* 48 * state letter, rrggbb, name; 6 rows of 8.
                                                r ready, q queued, p playing, o overdubbing, w
                                                waiting to record, x recording, e empty slot; a
                                                capital = MPC has it selected; nothing = no slot */
    S_STEP = 176,                            /* 16 * velocity in percent, empty = off */
    S_STEP_NOW = 192,                        /* 0-15 = step under the playhead, or empty */
    S_STEP_PAGE = 193,                       /* 1 = steps 1-8, 2 = steps 9-16 */
    S_PAD = 194,
    S_PARAMETER = 195,
    S_POPUP = 196,                           /* the popup's title */
    S_CORRECT = 197,                         /* Timing Correct: 1 = on, 0 = off, empty = other */
    S_STRENGTH = 198,
    S_MONITOR = 199,                         /* 8 * OFF, IN, AUTO or MERGE on Mixer, empty = none */
    S_TAB = 207,                             /* Setup: 0-6 = the tab shown */
    // The page settings has the plugin's pages on S_BUTTON and, in S_TAB, the column of the one
    // shown, or empty. S_PAD there is the knob (0-7) of the setting that the encoder is on.
    // S_TITLE says what the plugin is, S_POPUP its name, S_HINT what to do, and the knobs are as
    // on qlinks. The pages types and remove use some of these, too: S_TITLE, S_CHOICE and its two,
    // S_POPUP for the title on the right, S_OPTION with S_OPTION_VALUE for 2 facts, S_HINT, and
    // S_BUTTON for what a push does.
    S_TITLE = 208,                           /* the list's title, and its color or empty */
    S_TITLE_COLOR = 209,
    S_OPTION = 210,                          /* 5 * option name, empty = no more options */
    S_OPTION_VALUE = 215,                    /* 5 * its value as text */
    S_OPTION_ROW = 220,                      /* 0-4 = the option marked */
    S_CHOICE = 221,                          /* 12 * what it can be, empty = no more choices */
    S_CHOICE_NOW = 233,                      /* 0-11 = the choice in use, or empty */
    S_CHOICE_PICK = 234,                     /* 0-11 = the choice marked while choosing, or empty */
    S_HINT = 235,                            /* 2 * a line of explanation */
    S_METERS = 237,                          /* the MPC's page that has level meters: mixer, main
                                                or empty; "sequences" and a number = the helper
                                                reads its sequences, and forgets the old ones when
                                                the number changes */
    S_STATUS = 238,                          /* recording: r = Rec armed, R = recording, o and O =
                                                the same for Overdub; w = automation is written;
                                                t = Timing Correct is off; c = Rec goes into a
                                                clip; "-" for each that is not so; then the MPC's
                                                screen, in capitals, or nothing */
    S_MESSAGE = 239,                         /* what a button just did, for two seconds */
    S_LEGEND = 240,                          /* 36 * "BUTTON|what it does with Shift", 4x9 */
    S_KNOB_ROW = 276,                        /* what the knobs move on the Mixer page: 0 = volume,
                                                1 = pan, 2 = monitor, 3-6 = sends 1-4 */
    S_SEND = 277,                            /* 32 * "level text", level 0-1000, empty = the track
                                                has no sends; 4 rows of 8, on the Mixer page */
    S_LEVEL = 309,                           /* 8 * "left right", 0-METER_H, empty = no meter, on
                                                the Mixer, Track and clip pages. The helper sets
                                                these itself, see levels.c */
    S_OUT_LEVEL = 317,                       /* the same for the main output */
    S_FX_NAME = 318,                         /* Effects: 4 * effect in a slot, empty = none,
                                                a space = not known yet */
    S_FX_PRESET = 322,                       /* 4 * 3 presets, the one in use in the middle */
    S_FX_NUMBER = 334,                       /* 4 * its number, empty = settings that are no
                                                preset */
    S_FX_COUNT = 338,                        /* 4 * how many presets there are, empty = none */
    S_FX_ON = 342,                           /* 4 * 1 = on, 0 = off */
    S_FX_SLOT = 346,                         /* 0-3 = the slot marked, empty = track has none */
    S_FX_ALL = 347,                          /* 0 = all effects of the track are switched off */
    S_FX_GROUP = 348,                        /* a list (fxlist, plugins, keygroups, kits): 0-7 =
                                                the tab shown */
    S_FX_LIST_SLOT = 349,                    /* 1-4 = the slot it is for, "3 A11" = of a pad,
                                                "3 KG 9" = of a keygroup. Instruments, keygroups,
                                                kits: what is listed */
    S_FX_LIST = 350,                         /* 7 * a line on the left screen, with a leading /
                                                for a folder */
    S_FX_ROW = 357,                          /* 0-6 = the one marked */
    S_FX_BAR = 358,                          /* "top height" of the scroll bar, 0-194, empty =
                                                none */
    S_FX_SIDE = 359,                         /* 1 = encoder moves in the presets, or in a folder */
    S_FX_KIND = 360,                         /* what the right screen shows: presets, rack, folder,
                                                none, empty, plain, keygroup, kit, closed, bare,
                                                wait */
    S_FX_TITLE = 361,
    S_FX_NOTE = 362,
    S_FX_ITEM = 363,                         /* 6 * a line on it, or a keygroup's or kit's samples
                                                and size */
    S_FX_PICK = 369,                         /* 0-5 = the one marked, or -1 */
    S_ENCODER = 370,                         /* 1 = encoder works this page, which frames where in
                                                white; t = it works the S61, but nothing on the
                                                page: no frame; empty = it works the MPC */
    S_TOUCH = 371,                           /* 1 = a finger rests on the encoder */
    S_JOB = 372,                             /* 4 * what it does then: turned, pushed, tilted up or
                                                down, tilted left or right; empty = nothing */
    S_FIELD = 376,                           /* the field that the encoder is on. Track page:
                                                0 = track, 1 = type, 2 = preset, keygroup or kit.
                                                Timing Correct: 0 = division, 1 = triplet, 2 = on
                                                or off, 3 = swing, 4 = strength */
    S_WINDOW = 377,                          /* popup: the MPC's window to show a copy of, empty =
                                                none. The page plugin has a copy as well, of the
                                                MPC's plugin page, and sound has a waveform */
    S_COPY = 378,                            /* 1 = there is a copy, 0 = there cannot be one,
                                                empty = not known yet. The helper sets this itself,
                                                see levels.c */
    S_POINTER = 379,                         /* plugin: "x y" on the MPC, where a push touches it,
                                                empty = the encoder does not do that */
    S_TARGET = 380,                          /* the clip page: what Rec and Play record into */
    S_ROLL_VIEW = 381,                       /* the Notes page: "low rows beats bars first end
                                                kind": the lowest note, pad or 0; how many are
                                                shown; beats in a bar; bars shown; number of the
                                                first one; where the clip ends, 0-896; 0 = keys,
                                                1 = pads, 2 = automation. Empty = S_HINT tells why
                                                nothing is shown */
    S_ROLL_HEAD = 382,                       /* the playhead, 0-895, empty = not in sight */
    S_ROLL_PLACE = 383,                      /* "x width": where a new note or point goes, empty =
                                                nowhere */
    S_ROLL_MARK = 384,                       /* the digits 0-7 of the buttons that are on */
    S_ROLL_CLIP = 385,                       /* what is edited: Arrangement, Row 3 */
    S_ROLL_INFO = 386,                       /* the marked notes in words */
    S_ROLL_ITEM = 387,                       /* 24 * the notes in sight, six characters each: x and
                                                width in two characters of six bits (added to '0'),
                                                the row from the bottom, and velocity / 4, + 32 if
                                                marked. Automation: x and value 0-1000 in two each,
                                                and 0 = point, 1 = marked, 2 = only a value. The
                                                line keeps a value until the next one */
    // The page settings also shows the sound of a drum or keygroup track, and the page matrix its
    // Mod Matrix, with the tabs, S_TITLE, S_POPUP and the knobs in the same places. On matrix
    // S_CHOICE has 5 lines, S_CHOICE_PICK the one marked and S_CHOICE_NOW the one in use. S_OPTION
    // and S_OPTION_VALUE are the fields of the marked point, S_HINT is on the last one, and
    // S_OPTION_ROW is the field that the encoder is on, empty = it is on the lines.
    S_SHAPE = 411,                           /* settings: "type delay attack hold decay sustain
                                                release a d r marked": an envelope to draw. type:
                                                s = with sustain, a = attack and decay, e = the
                                                same with the decay at the end. Then its parts and
                                                the bends of attack, decay and release in percent,
                                                and the part (0-5) that is turned, or -1.
                                                matrix: "points first total" or
                                                "choose first total" */
    // The Arrange page. Its places are pixels from the left end of the timeline, 0-959.
    S_SONG_SOURCE = 412,                     /* 8 * what a track plays: a = the arrangement, c and
                                                the name = a clip in its place, q and the name = a
                                                clip that waits to start, - = nothing */
    S_SONG_VIEW = 420,                       /* "first count length": the first bar shown, how many
                                                are shown and how many the song has */
    S_SONG_HEAD = 421,                       /* the playhead, empty = not in view */
    S_SONG_LOOP = 422,                       /* "from to" */
    S_SONG_PUNCH = 423,                      /* the same, empty = recording does not punch in/out */
    S_SONG_AWAY = 424,                       /* how many tracks do not play the arrangement */
    S_SONG_PARTS = 425,                      /* 8 * what a track has on the timeline: 40 hex
                                                digits, one bit for each 6 pixels, empty = not
                                                known. The helper sets these itself, see levels.c */
    // The page sound, for a pad of a drum track, has S_BUTTON, S_TAB, S_PAD and the knobs as
    // settings. S_POPUP is the pad and what it plays: "A01  Kick". S_TITLE the pages of the tab,
    // "2 |AMP|FILTER|PITCH" with the one shown in front. S_HINT what knobs 5-8 belong to, and
    // after it the 8 layers, - = empty, with the number of the one worked on behind them. S_SHAPE
    // what is on the left: an envelope, wave, list, drive (see S_DRIVE), or empty for the other
    // eight settings. slots = eight fields on both screens, each above its knob, with S_HINT over
    // them. inserts = the effects of the pad in S_FX_NAME to S_FX_ALL, as on the page effects,
    // with S_HINT over them. S_CHOICE are the 6 fields on the right or the 7 lines of the list,
    // with S_CHOICE_PICK and S_CHOICE_NOW, and S_OPTION what stands above the waveform on the left
    // and on the right, what stands in its place, and "first total" of a list that is longer.
    // S_WINDOW asks for the waveform of a layer: "mono 5 1" or "stereo 5 1" for layer 1, "wave 5 1"
    // if that is not known, or, of an oscillator, "curve 5 1". Another number before that has it
    // read again, and an empty text takes it away. Pad Loop adds where the loop begins, from 0 =
    // at the start to 1000 = at the end: "mono 5 1 250".
    // The pages sequences and song. A name comes from the MPC's screen by itself, see screens_name.
    S_SEQ_CARD = 433,                        /* 8 * "number letters bars tempo" of a sequence, bars
                                                and tempo - = not known. Letters: u used, c current,
                                                f encoder is on it, p plays, r records, n comes
                                                next. On song they are what F1-F8 add. Empty =
                                                there is none */
    S_SEQ_OTHER = 441,                       /* 8 * the same without bars and tempo: the other half
                                                of the bank */
    S_SEQ_STEP = 449,                        /* 16 * "step sequence repeats letters pass": letters
                                                f and p as above, - = none, e = end of the song.
                                                repeats 0 = HOLD */
    S_SEQ_SAY = 465,                         /* 4 * a line: 2 under the sequences, a leading * is a
                                                red dot; on song the name and the length, and then
                                                what is in place of the steps */
    S_SEQ_PROGRESS = 469,                    /* 0-1000 through the sequence that plays, or step */
    S_SEQ_AWAY = 470,                        /* 1 = the MPC shows another screen */
    // The page sound with S_SHAPE drive: the files of a drive in place of the list. The helper
    // sets these itself, see samples_show in instruments.c.
    S_DRIVE = 471,                           /* 7 * a line, "name|length", a leading / = a folder.
                                                Then the line that is marked, "first total", the
                                                folder, and the line of the file that was loaded */
    S_PAGES = 482,                           /* plugin: the copy is of one of the MPC's own pages
                                                instead, MPC_BROWSER and so on in window.h. F1-F6
                                                then show their S_BUTTON over the copy */
    S_STRIP = 483,                           /* the pages that Page goes through, and which of them
                                                it is: the knob pages, or those of a tab on
                                                settings: "1|TRACK|EFFECTS" */
    S_WAYS = 484,                            /* 2 * "BUTTON|where it leads from here", or
                                                "|why there is none" */
    WAYS = 2,
    S_INSTRUMENT = 486,                      /* the plugin track's instrument, once it is known */
    S_VERSION = 487,                         /* version of the scripts; setup tells if different */
    SLOT_COUNT = 488
};

// A name that the helper took off the MPC's screen, as a picture: no script can read it. In a text,
// the byte 1 and two characters, '0' + which / 64 and '0' + which % 64, stand for it. which: a
// sequence, from 0, or SONG_NAME.
#define SONG_NAME 128
#define NAMES 129
#define NAME_W 296
#define NAME_H 22
#define NAME_BASE 16                         /* its letters stand on this row */
#define NAME_FROM_W 480                      /* the widest text on the MPC that it is made of */
struct name_picture {
    int w;
    unsigned char ink[NAME_H][NAME_W / 2];   /* 0-15 each. w 0 = no name */
};
int screens_name(int which, const struct name_picture *name);     /* 1 = page has to be drawn */
void screens_forget_names(void);

#define ROLL_ALL 30                          /* S_ROLL_VIEW to the last S_ROLL_ITEM */
#define SLOT_SIZE 48
#define METER_H 96                           /* the height of the faders and meters */

// Store a text. Returns 1 if it changed, and marks what has to be drawn again.
int screens_set(unsigned slot, const char *text, unsigned length);

// The copy of the MPC's window that the page popup shows: its rows from `from` to before `to`,
// 0xRRGGBB. Rows from WINDOW_ROWS on belong above the others, in place of the captions of F1-F6.
void screens_window(int from, int to, uint32_t picture[SCREEN_H][CANVAS_W]);

// The waveform that the page sound shows, or NULL.
void screens_wave(const struct wave *wave);

// Explicit renderer state for isolated, deterministic rendering without hidden globals.
#define SCREENS_DIRTY_MAX 32

typedef struct screens_rect {
    int x0;
    int y0;
    int x1;
    int y1;
} screens_rect_t;

typedef struct screens_state {
    char slots[SLOT_COUNT][SLOT_SIZE];
    const char *model_name;
    uint32_t canvas[SCREEN_H][CANVAS_W];
    uint32_t window[SCREEN_H][CANVAS_W];
    screens_rect_t dirty_rects[SCREENS_DIRTY_MAX];
    int dirty_rect_count;
    screens_rect_t clip;
    struct name_picture names[NAMES];
    struct wave wave;
    int has_wave;
    char parts[4][SLOT_SIZE];
    int parts_next;
} screens_state_t;

void screens_state_init(screens_state_t *state);
void screens_state_model(screens_state_t *state, const char *name);
int screens_state_set(screens_state_t *state, unsigned slot, const char *text, unsigned length);
void screens_state_window(screens_state_t *state, int from, int to,
                          uint32_t picture[SCREEN_H][CANVAS_W]);
void screens_state_wave(screens_state_t *state, const struct wave *wave);
int screens_state_name(screens_state_t *state, int which, const struct name_picture *name);
void screens_state_forget_names(screens_state_t *state);
void screens_state_redraw_all(screens_state_t *state);
int screens_state_draw(screens_state_t *state, uint16_t picture[SCREEN_H][CANVAS_W]);

// What the pages call the keyboard, "S61" or "S49".
void screens_model(const char *name);

// Draw everything again the next time.
void screens_redraw_all(void);

// Draw what changed into the picture, as RGB565 in the processor's own byte order. Returns 0 if
// nothing did.
int screens_draw(uint16_t picture[SCREEN_H][CANVAS_W]);

// The keyboard's display message for one screen: the rows that differ from `shown`, or all of them
// if shown is NULL. Returns its length, 0 if nothing differs. out holds DISPLAY_MESSAGE_MAX bytes.
#define DISPLAY_MESSAGE_MAX (64 + SCREEN_W * SCREEN_H * 2)
int screens_encode(unsigned char *out, int screen, uint16_t picture[SCREEN_H][CANVAS_W],
                   uint16_t shown[SCREEN_H][CANVAS_W]);

#endif
