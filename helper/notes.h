// The notes and automation of a clip, for the script, which can change them but not read them.
// See notes.c.

#ifndef NOTES_H
#define NOTES_H

#include "library.h"

#define TRACK_FILE EFFECTS_FOLDER "/track"   /* MPC saves the current track here */
#define NOTES_FILE EFFECTS_FOLDER "/notes.lua"
#define PLAY_FILE EFFECTS_FOLDER "/play.lua"

void notes_start(void);                      /* once, at the start */

// Command W a b, passed on by effects.c: row 64 * a + b of the clips, or 0 for the arrangement.
// Reads the track file once and deletes it, so that an old one never counts as a new one.
// Returns an answer.
int notes_command(int row);

// Write when the notes of a track start and end, of all its clips, for the key lights:
// PLAY_FILE returns { drum = false, clips = { { row = 0, sequence = 0, from = 0, to = 7680,
// loopFrom = 0, loopTo = 7680, count = 1, notes = { time, note, length, ... } }, ... } }.
// Row 0 is the arrangement, which has a clip for each sequence. Muted notes are left out, but
// count, how many events the clip has, includes them. track: the "data" of a file that the MPC
// saved a track to, or NULL if there is none. Then PLAY_FILE is gone afterwards, so that an old
// one never counts as a new one.
void notes_play(const char *track);

// Answers for the script, sent as CC 112 like those in effects.h.
enum { NOTES_READ = 80, NOTES_FAILED = 81 };

#endif
