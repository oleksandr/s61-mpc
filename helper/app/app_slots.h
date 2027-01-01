#ifndef S61_APP_SLOTS_H
#define S61_APP_SLOTS_H

#include <stdint.h>

enum {
    /* Must equal SLOT_SIZE in screens.h. app_controller.c asserts this. */
    APP_SLOT_TEXT_BYTES_MAX = 48u
};

/* Receives one text slot for the screen layer. `text` is NUL-terminated. */
typedef void (*app_slot_sink_fn)(void *ctx, uint16_t slot, const char *text);

#endif /* S61_APP_SLOTS_H */
