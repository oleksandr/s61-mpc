// Sends the pages of screens.c to the S61's screens, on a thread of its own.

#ifndef DISPLAY_H
#define DISPLAY_H

#include "screens.h"

// Optional USB screen I/O backend for host unit testing without real USB hardware.
// Any NULL callback (or passing ops == NULL to display_set_usb_ops) falls back to the real
// Linux usbdevfs and clock implementation.
typedef struct {
    int (*open_screens)(void *ctx);
    void (*close_screens)(void *ctx, int fd);
    int (*transfer)(void *ctx, int fd, const unsigned char *data, int length);
    double (*now_ms)(void *ctx);
    void (*sleep_ms)(void *ctx, double ms);
} display_usb_ops_t;

void display_set_usb_ops(const display_usb_ops_t *ops, void *ctx);
void display_reset_state(void);
// Synchronously run one screen-worker step for deterministic host unit testing when
// display_start() is not running. Returns 1 if a frame was sent, 0 if idle/disconnected/gave up,
// or a negative errno value on USB error.
int display_flush_once(void);

int display_start(void);                     /* once, at the start; 0 if it failed */
void display_set(unsigned slot, const char *text, unsigned length);

// What the Mixer, Track or Arrange page shows, for the thread that reads the MPC's screen.
struct mixer_view {
    char source[8];                          /* MPC page with meters: mixer, main, or arrange */
    int first;                               /* number of the first track */
    int current;                             /* 0-7 = the MPC's current track, or -1 */
    struct {
        int used;
        unsigned color;
        int place;                           /* the place in the mixer, see meters.h */
    } track[8];
};
int display_mixer(struct mixer_view *view);  /* 0 if the S61 shows no page with meters now */
// Heights of the bars, 0-METER_H; -1 = no meter. 8 tracks and the main output. Dropped if the
// page has changed since it was looked at.
void display_levels(const struct mixer_view *view, const int levels[9][2]);

// For the same thread: the number of the MPC's window that the page popup wants a copy of, or 0.
// Each new one gets a new number.
unsigned display_window(void);
int display_window_is(const char *name);     /* whether that is the window with this name */
// Whether that window is a plugin's page: 0 = no, 1 = yes, 2 = and one of the S61's knobs is in
// use; or, below 0, one of the MPC's own pages, -MPC_BROWSER and so on, see window.h. The pointer
// is on it at x and y, or x < 0.
int display_plugin(int pointer[2]);
// Rows `from` to before `to` of that copy have changed. picture NULL = there is none, so the page
// shows its own. Dropped if another window is wanted by now.
void display_copy(
    unsigned number,
    int from,
    int to,
    uint32_t picture[SCREEN_H][CANVAS_W]);
// For the same thread: which waveform the page sound wants, with the numbers of display_window:
// 0 = none, or one of wave.h's kinds. And of which layer, 1-8.
int display_wave_wanted(int *layer);
struct wave;
void display_wave(unsigned number, const struct wave *wave); /* NULL = MPC does not show it */
void display_copies(int possible);           /* whether anybody makes copies; initially nobody */
// The same for what one of the tracks has on the timeline: 40 hex digits, see S_SONG_PARTS.
void display_parts(const struct mixer_view *view, int track, const char *digits);

// Whether the script wants the sequences read off the MPC's screen: -1 = no, or a number that is
// another one when those from before are of no use, so display_forget_names. A name goes to the
// thread that draws, see screens_name. There is room for as many as display_names_free tells.
int display_sequences(void);
int display_names_free(void);
void display_forget_names(void);
void display_name(int which, const struct name_picture *name);

void display_connect(void);                  /* the keyboard's controls are taken over */
void display_disconnect(void);               /* before they are given back, or keyboard is gone */

#endif
