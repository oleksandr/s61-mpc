// The scale that the MPC's Pad Perform window shows. See scale.c.

#ifndef SCALE_H
#define SCALE_H

#include "window.h"

// Reads it off the copy of the window. root gets a letter and maybe # or b. Returns the name,
// or NULL if it does not show one, such as with chord progressions.
const char *scale_read(const struct window *w, char root[3]);

#endif
