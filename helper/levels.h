// Shows the MPC's level meters on the S61's Mixer and Track pages, and the MPC's windows on its
// page popup, on a thread of its own.

#ifndef LEVELS_H
#define LEVELS_H

#include "meters.h"

// Start the background meter and window polling thread once. Returns 0 on failure.
int levels_start(void);

// Read meters_effects_strips from the MPC's screen. Takes up to half a second.
int levels_effects_strips(char strips[METER_STRIPS][METER_STRIP_NAME]);

// Read wave_page and wave_switches from wave.h in the same way.
int levels_drum_layer(int *switches);

// Read wave_pad_effects in the same way.
int levels_pad_effects(void);

// Call on SIGSEGV and SIGBUS; does not return if the fault occurred while reading buffers.
void levels_fault(void);

#endif
