// Shows the MPC's level meters on the S61's Mixer and Track pages, and the MPC's windows on its
// page popup, on a thread of its own.

#ifndef LEVELS_H
#define LEVELS_H

#include "display.h"
#include "meters.h"

#include <stdint.h>

// Typed output sink decoupling framebuffer capture from global display_* and effects_* calls.
typedef struct levels_sink {
    void (*on_levels)(void *ctx, const struct mixer_view *view, const int levels[9][2]);
    void (*on_parts)(void *ctx, const struct mixer_view *view, int track, const char *digits);
    void (*on_copy)(
        void *ctx,
        unsigned number,
        int from,
        int to,
        uint32_t picture[SCREEN_H][CANVAS_W]);
    void (*on_copies)(void *ctx, int possible);
    void (*on_wave)(void *ctx, unsigned number, const struct wave *wave);
    void (*on_name)(void *ctx, int which, const struct name_picture *name);
    void (*on_forget_names)(void *ctx);
    void (*on_effect_event)(void *ctx, int answer);
    void (*on_scale_seen)(void *ctx, const char *root, const char *name);
} levels_sink_t;

// Framebuffer capture health snapshot for hardware probes and diagnostics.
typedef struct levels_stats {
    int buffers_mapped;
    int upright_detected;
    uint32_t fault_count;
    uint32_t borrow_attempts;
    int last_errno;
} levels_stats_t;

// Install a custom output sink, or pass NULL to restore the default display_*/effects_* sink.
void levels_set_sink(const levels_sink_t *sink, void *ctx);

// Snapshot current capture health counters.
void levels_get_stats(levels_stats_t *out);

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
