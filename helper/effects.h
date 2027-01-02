// The effects of the current track: reads them from the file the MPC saves them to, writes one
// with a change for the MPC to load, and keeps the lists of effects, presets and racks.
// See effects.c.

#ifndef EFFECTS_H
#define EFFECTS_H

int effects_start(void);                     /* once, at the start; 0 if it failed */

// A command from the script: a letter and its values, each 64 + a number from -32 to 63.
//   N        the MPC has saved the current track's effects to now.xfx: show them
//            (each now.xfx is read once and then deleted, so an old one never counts as a new one)
//   X        another track, whose effects are not known yet: show nothing
//   K s n    show the preset n places further for the effect in slot s
//   O s      open the list for slot s
//   T n      move n places in the list
//   F n      the list's type n, 0-7
//   R, L     go into the marked entry, or back out
//   P        choose the marked entry
//   G n      now.xfx is up to date: make the change, 1 = the one chosen in the list,
//            0 = the knobs'
//   C        the list is closed
//   E        does the track have any effects? The MPC has saved them to keep.xfx, which a
//            keygroup replaces
//   I k      open the list of instruments or keygroups, see instruments.h.
//            T, F, R, L, P and C are for it then
//   V s      which pages does the plugin in slot s have on the MPC? 4 = the instrument of the
//            current track, which the MPC has saved to track.xty. pages.lua returns
//            { name = "", pages = { { name, button, place }, ... } } and s.
//            The notes of that track go to play.lua, see notes_play
//   U        what are the columns of the Effects tab in the MPC's Track Mixer? strips.lua returns
//            8 texts, see meters_effects_strips, or none if the tab is not on the screen
//   D        what is in the current track, a drum or keygroup one, which the MPC has saved to
//            track.xty? sound.lua returns the pads or keygroups and their points of the Mod
//            Matrix, see tell_sound
//   Q        which layer of a drum pad does the MPC's SAMPLES page show? Asks its screen
//   Z a b    show the effects of the pad a + 64 * b instead, as D has found them, or -1: delete
//            the rack that G or P wrote for a pad, which the MPC could not load.
//            O, K, P and G are for it then, until N or X
//   z        what does the MPC show of a pad's effects? inserts.lua returns
//            { page, on = 0-15, all, window, named, before, total }, see wave_pad_effects, and
//            how many entries of the folder come before the S61's file and are there.
//            With the Effects tab of the Pad Mixer also column = 0-7, and with All in the
//            Keygroup field every = true. inserts.lua does not yet read either key
//   Y n      write an empty track file of a type, see instruments.h
//   W a b    read the notes of a clip, see notes.h
//   J        list the projects, see instruments.h
//   H        does the MPC count a quarter note as 96 or as 960 ticks (Display Resolution)?
//            Asks its settings file
//   k a      the scale of the project, if there is news of it. a = 1: in any case.
//            See tell_scale in instruments.c
//   S a b    what is in folder 64 * a + b, see instruments.h
void effects_command(const unsigned char *bytes, unsigned n);

// Answers for the script, sent as CC 112.
enum {
    EFFECTS_LOAD = 1,                        /* next.xfx is ready, load it */
    EFFECTS_SAVE = 2,                        /* save the effects, then send G */
    EFFECTS_CLOSED = 3,                      /* the list was left with nothing chosen */
    EFFECTS_CHANGED = 4,                     /* they are not what they were: save, then send N */
    EFFECTS_FAILED = 5,
    EFFECTS_OPENED = 6,                      /* P opened a folder, or there is nothing to choose */
    EFFECTS_UNREAD = 7,                      /* there is no now.xfx to show */
    EFFECTS_PAGES = 8,                       /* V's answer is in pages.lua */
    EFFECTS_STRIPS = 9,                      /* U's in strips.lua */
    EFFECTS_SCALE = 10,                      /* k's in scale.lua */
    EFFECTS_SCALE_NOW = 11,                  /* the MPC's Pad Perform shows scalenow.lua */
    EFFECTS_SOUND = 14,                      /* D's in sound.lua */
    EFFECTS_SEQUENCES = 15,                  /* MPC Next Sequence or Song screen -> sequences.lua */
    EFFECTS_SHOWN = 16,                      /* + 1, 2, 4 and 8 for the slots that have an effect */
    EFFECTS_GROUP = 32,                      /* + the type that the list shows */
    EFFECTS_LAYER = 40,                      /* Q's: + wave_page, 0-16, see wave.h */
    EFFECTS_SWITCHES = 57,                   /* before it, of a sample: + wave_switches, 0-3 */
    EFFECTS_PAD_SHOWN = 82,                  /* Z's */
    EFFECTS_PAD_DONE = 83,                   /* same, and pad matches rack written last */
    EFFECTS_PAD_OTHER = 84,                  /* or it has not */
    EFFECTS_PAD_TOLD = 85,                   /* z's in inserts.lua */
    EFFECTS_TICKS = 86,                      /* H's: + 1 for 960 */
    EFFECTS_ALL = 90,                        /* as EFFECTS_SWITCHES if all keygroups: + 0-3 */
    PLUGIN_TABS = 96                         /* + window_tabs, see window.h: plugin page copied */
};
int effects_fd(void);                        /* readable while there is an answer, or -1 */
void effects_say(int answer);                /* from another thread, */
void effects_scale_seen(const char *root, const char *name); /* and so is this: on MPC screen */
int effects_answer(void);                    /* the next one, or 0 */

#endif
