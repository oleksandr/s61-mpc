#ifndef S61_APP_FEED_H
#define S61_APP_FEED_H

#include "app/app_pages_arrange.h"
#include "app/app_pages_sound.h"
#include "transport.h"

/*
 * Decoders that apply page state messages (0x20..0x27) to the page models.
 *
 * Every decoder validates the whole payload before it changes any state, so a
 * rejected message leaves the page exactly as it was. Payload offsets come
 * from protocol_layouts.h, which is generated from protocol/layouts.toml.
 */

typedef enum {
    APP_FEED_OK = 0,
    APP_FEED_ERR_MALFORMED = 1,
    APP_FEED_ERR_RANGE = 2
} app_feed_status_t;

app_feed_status_t app_feed_fx_slot(app_pages_sound_t *sound, const transport_message_t *message);
app_feed_status_t app_feed_fx_presets(app_pages_sound_t *sound, const transport_message_t *message);
app_feed_status_t app_feed_list(app_pages_sound_t *sound, const transport_message_t *message);
app_feed_status_t app_feed_sound_knob(app_pages_sound_t *sound, const transport_message_t *message);
app_feed_status_t app_feed_timeline(app_pages_arrange_t *arrange, const transport_message_t *message);
app_feed_status_t app_feed_note(app_pages_arrange_t *arrange, const transport_message_t *message);
app_feed_status_t app_feed_sequence(app_pages_arrange_t *arrange, const transport_message_t *message);
app_feed_status_t app_feed_song(app_pages_arrange_t *arrange, const transport_message_t *message);

#endif /* S61_APP_FEED_H */
