// The lists of instruments, for a plugin track, of keygroups, for a keygroup track, and of kits,
// for a drum track. See instruments.c.

#ifndef INSTRUMENTS_H
#define INSTRUMENTS_H

// A command from the script, passed on by effects.c, whose thread runs all of this:
//   I k      open the list: 0 = instruments, 1 = keygroups, 2 = drum kits, 3 = samples
//   P n      take the marked line. path.lua also returns n, so that the script knows a late
//            answer, and the name of an instrument
//   Y n      write an empty track file of a type, TYPE.xpm in the folder: 0 = Drum, 1 = Keygroup,
//            2 = Plugin, 3 = MIDI, 4 = CV, 5 = Audio. Loading it changes the current track's type
//   J        write projects.lua: a table with the newest projects as { name, path, when, drive,
//            path that is free for a new version }. Those in expansions come after all others and
//            have from = the expansion's name. demos, templates: the same, by name, for the
//            folders of that name in expansions. now: the one that is open, if known.
//            unsaved: true if it has no file yet
//   S n      write folder.lua: what is in folder number n, 0 = the drives, as { number = n, ... }.
//            A folder in it is { name, its number } and a project { name, path, when }.
//            S 0 starts the numbers again
//   T n, F n, R, L, C   as in the list of effects, see effects.h
//   a n      samples: 0 = close the list if it is open, 1 = the one told last is loaded,
//            2 = none is
//   A n      samples: n jumps in the list, each a twentieth of it or 5 lines. For samples P
//            writes sample.lua, see tell_sample, and answers are those that start with SAMPLES
// Returns an answer, or 0.
int instruments_command(char command, int value);
int instruments_open(void);                  /* the commands are for this list now */
void instruments_show(void);
void samples_remember(const char *file);     /* once, before effects_start: last folder file */
void projects_start(void);                   /* once, before the MPC opens a project */
int instruments_work(void);                  /* look at drives for a moment; 0 = nothing left */

// Answers for the script, sent as CC 112 like those in effects.h.
enum {
    SAMPLES_FILE = 61,                       /* sample.lua tells which one was chosen */
    SAMPLES_LEFT = 62,                       /* L left the list of drives */
    SAMPLES_NONE = 63,                       /* P opened a folder, or there is nothing to choose */
    INSTRUMENTS_LOAD = 64,                   /* path.lua returns path to load, and P's n */
    INSTRUMENTS_CLOSED = 65,                 /* the list was left with nothing chosen */
    INSTRUMENTS_OPENED = 66,                 /* P opened a folder, or there is nothing to choose */
    INSTRUMENTS_FAILED = 67,
    INSTRUMENTS_EFFECTS = 68,                /* E: the track has effects of its own */
    INSTRUMENTS_NO_EFFECTS = 69,
    INSTRUMENTS_WRITTEN = 70,                /* Y's file is there */
    INSTRUMENTS_TAB = 72,                    /* + the tab that the list shows, 0-2 */
    FOLDER_THERE = 75,                       /* S's file is there */
    FOLDER_FAILED = 76,
    PROJECT_LARGE = 77,                      /* s: low memory; memory.lua has MB needed and free */
    PROJECTS_THERE = 88,                     /* J's file is there */
    PROJECTS_FAILED = 89
};

#endif
