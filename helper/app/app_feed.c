#include "app/app_feed.h"

#include <string.h>

#include "protocol_layouts.h"
#include "s61_assert.h"

S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_FX_SLOT_TEXT_BYTES_MAX <= (unsigned)APP_SOUND_TEXT_BYTES_MAX,
    "Effect name must fit the sound page text buffer");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_FX_PRESETS_PSTRING_BYTES_MAX <= (unsigned)APP_SOUND_TEXT_BYTES_MAX,
    "Preset label must fit the sound page text buffer");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_FX_PRESETS_PSTRING_COUNT_MAX == (unsigned)APP_FX_PRESET_LABEL_COUNT,
    "Preset label count must match the sound page");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_LIST_PSTRING_COUNT_MAX == (unsigned)APP_LIST_LEFT_ROWS,
    "List row count must match the widest list side");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_LIST_PSTRING_BYTES_MAX <= (unsigned)APP_SOUND_TEXT_BYTES_MAX,
    "List row must fit the sound page text buffer");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_SOUND_KNOB_PSTRING_BYTES_MAX <= (unsigned)APP_SOUND_TEXT_BYTES_MAX,
    "Knob text must fit the sound page text buffer");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_SEQUENCE_TEXT_BYTES_MAX <= (unsigned)APP_ARRANGE_NAME_BYTES_MAX,
    "Sequence name must fit the arrange page name buffer");
S61_STATIC_ASSERT(
    (unsigned)LAYOUT_STATE_SONG_RECORD_COUNT_MAX == (unsigned)APP_SONG_STEP_MAX,
    "Song step count must match the arrange page");

static uint16_t app_feed_get_u16_le(const uint8_t *bytes)
{
    s61_assert(bytes != NULL);
    return (uint16_t)((uint16_t)bytes[0] | (uint16_t)((uint16_t)bytes[1] << 8u));
}

static uint32_t app_feed_get_u32_le(const uint8_t *bytes)
{
    s61_assert(bytes != NULL);
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u) | ((uint32_t)bytes[2] << 16u) |
        ((uint32_t)bytes[3] << 24u);
}

/* Text must not contain NUL: the models store it as C strings. */
static bool app_feed_text_is_clean(const uint8_t *text_bytes, size_t text_bytes_len)
{
    s61_assert(text_bytes != NULL || text_bytes_len == 0u);
    for (size_t index = 0u; index < text_bytes_len; index++) {
        if (text_bytes[index] == 0u) {
            return false;
        }
    }
    return true;
}

static void app_feed_copy_text(
    char *target,
    size_t target_cap,
    const uint8_t *text_bytes,
    size_t text_bytes_len)
{
    s61_assert(target != NULL);
    s61_assert(text_bytes_len < target_cap);
    if (text_bytes_len > 0u) {
        (void)memcpy(target, text_bytes, text_bytes_len);
    }
    target[text_bytes_len] = '\0';
}

/*
 * Walks `count` length-prefixed strings that start at `offset`. Fills `starts`
 * and `lens`. Returns false when a string is too long, has a NUL byte, or runs
 * past the payload. The payload must also end exactly after the last string.
 */
static bool app_feed_scan_pstrings(
    const transport_message_t *message,
    size_t offset,
    uint8_t count,
    uint8_t string_bytes_max,
    const uint8_t *starts[],
    uint8_t lens[])
{
    s61_assert(message != NULL);
    s61_assert(starts != NULL);
    s61_assert(lens != NULL);

    for (uint8_t index = 0u; index < count; index++) {
        if (offset >= message->payload_bytes_len) {
            return false;
        }
        uint8_t text_len = message->payload_bytes[offset];
        offset += 1u;
        if (text_len > string_bytes_max) {
            return false;
        }
        if (offset + text_len > message->payload_bytes_len) {
            return false;
        }
        if (!app_feed_text_is_clean(&message->payload_bytes[offset], text_len)) {
            return false;
        }
        starts[index] = &message->payload_bytes[offset];
        lens[index] = text_len;
        offset += text_len;
    }
    return offset == message->payload_bytes_len;
}

app_feed_status_t app_feed_fx_slot(app_pages_sound_t *sound, const transport_message_t *message)
{
    s61_assert(sound != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_FX_SLOT_HEADER_BYTES) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *bytes = message->payload_bytes;
    uint8_t name_len = bytes[LAYOUT_STATE_FX_SLOT_NAME_LEN_OFFSET];
    if (name_len > LAYOUT_STATE_FX_SLOT_TEXT_BYTES_MAX ||
        message->payload_bytes_len != (uint16_t)(LAYOUT_STATE_FX_SLOT_HEADER_BYTES + name_len)) {
        return APP_FEED_ERR_MALFORMED;
    }
    if (!app_feed_text_is_clean(&bytes[LAYOUT_STATE_FX_SLOT_HEADER_BYTES], name_len)) {
        return APP_FEED_ERR_MALFORMED;
    }

    uint8_t flags = bytes[LAYOUT_STATE_FX_SLOT_FLAGS_OFFSET];
    uint16_t preset_index = app_feed_get_u16_le(&bytes[LAYOUT_STATE_FX_SLOT_PRESET_INDEX_OFFSET]);
    uint16_t preset_count = app_feed_get_u16_le(&bytes[LAYOUT_STATE_FX_SLOT_PRESET_COUNT_OFFSET]);
    if (bytes[LAYOUT_STATE_FX_SLOT_SLOT_INDEX_OFFSET] >= APP_FX_SLOT_COUNT) {
        return APP_FEED_ERR_RANGE;
    }
    if (preset_count > 0u && preset_index >= preset_count) {
        return APP_FEED_ERR_RANGE;
    }

    char name[LAYOUT_STATE_FX_SLOT_TEXT_BYTES_MAX + 1u];
    app_feed_copy_text(name, sizeof(name), &bytes[LAYOUT_STATE_FX_SLOT_HEADER_BYTES], name_len);
    app_sound_status_t status = app_pages_sound_set_fx_slot(
        sound,
        bytes[LAYOUT_STATE_FX_SLOT_SLOT_INDEX_OFFSET],
        name,
        (flags & LAYOUT_FX_FLAG_ENABLED) != 0u,
        preset_index,
        preset_count);
    s61_assert(status == APP_SOUND_OK);
    return APP_FEED_OK;
}

app_feed_status_t app_feed_fx_presets(app_pages_sound_t *sound, const transport_message_t *message)
{
    s61_assert(sound != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_FX_PRESETS_HEADER_BYTES) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *starts[LAYOUT_STATE_FX_PRESETS_PSTRING_COUNT_MAX];
    uint8_t lens[LAYOUT_STATE_FX_PRESETS_PSTRING_COUNT_MAX];
    if (!app_feed_scan_pstrings(
            message,
            LAYOUT_STATE_FX_PRESETS_HEADER_BYTES,
            LAYOUT_STATE_FX_PRESETS_PSTRING_COUNT_MAX,
            LAYOUT_STATE_FX_PRESETS_PSTRING_BYTES_MAX,
            starts,
            lens)) {
        return APP_FEED_ERR_MALFORMED;
    }
    uint8_t slot_index = message->payload_bytes[LAYOUT_STATE_FX_PRESETS_SLOT_INDEX_OFFSET];
    if (slot_index >= APP_FX_SLOT_COUNT) {
        return APP_FEED_ERR_RANGE;
    }

    char labels[LAYOUT_STATE_FX_PRESETS_PSTRING_COUNT_MAX]
               [LAYOUT_STATE_FX_PRESETS_PSTRING_BYTES_MAX + 1u];
    for (uint8_t index = 0u; index < LAYOUT_STATE_FX_PRESETS_PSTRING_COUNT_MAX; index++) {
        app_feed_copy_text(labels[index], sizeof(labels[index]), starts[index], lens[index]);
    }
    app_sound_status_t status =
        app_pages_sound_set_fx_presets(sound, slot_index, labels[0], labels[1], labels[2]);
    s61_assert(status == APP_SOUND_OK);
    return APP_FEED_OK;
}

app_feed_status_t app_feed_list(app_pages_sound_t *sound, const transport_message_t *message)
{
    s61_assert(sound != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_LIST_HEADER_BYTES) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *bytes = message->payload_bytes;
    uint8_t row_count = bytes[LAYOUT_STATE_LIST_ROW_COUNT_OFFSET];
    if (row_count > LAYOUT_STATE_LIST_PSTRING_COUNT_MAX) {
        return APP_FEED_ERR_MALFORMED;
    }

    const uint8_t *starts[LAYOUT_STATE_LIST_PSTRING_COUNT_MAX];
    uint8_t lens[LAYOUT_STATE_LIST_PSTRING_COUNT_MAX];
    if (!app_feed_scan_pstrings(
            message,
            LAYOUT_STATE_LIST_HEADER_BYTES,
            row_count,
            LAYOUT_STATE_LIST_PSTRING_BYTES_MAX,
            starts,
            lens)) {
        return APP_FEED_ERR_MALFORMED;
    }

    uint8_t kind = bytes[LAYOUT_STATE_LIST_LIST_KIND_OFFSET];
    uint8_t side = bytes[LAYOUT_STATE_LIST_LIST_SIDE_OFFSET];
    uint8_t tab_index = bytes[LAYOUT_STATE_LIST_TAB_INDEX_OFFSET];
    uint8_t row_cap = (side == APP_LIST_SIDE_LEFT) ? APP_LIST_LEFT_ROWS : APP_LIST_RIGHT_ROWS;
    if (kind >= APP_LIST_KIND_COUNT || side >= APP_LIST_SIDE_COUNT ||
        tab_index >= APP_LIST_TAB_COUNT || row_count > row_cap) {
        return APP_FEED_ERR_RANGE;
    }

    char rows[LAYOUT_STATE_LIST_PSTRING_COUNT_MAX][LAYOUT_STATE_LIST_PSTRING_BYTES_MAX + 1u];
    const char *row_ptrs[LAYOUT_STATE_LIST_PSTRING_COUNT_MAX];
    for (uint8_t index = 0u; index < row_count; index++) {
        app_feed_copy_text(rows[index], sizeof(rows[index]), starts[index], lens[index]);
        row_ptrs[index] = rows[index];
    }

    app_sound_status_t kind_status = app_pages_sound_set_list_kind(sound, (app_list_kind_t)kind);
    app_sound_status_t tab_status = app_pages_sound_set_list_tab(sound, tab_index);
    app_sound_status_t rows_status = app_pages_sound_set_list_rows(
        sound,
        (app_list_side_t)side,
        row_ptrs,
        row_count,
        app_feed_get_u16_le(&bytes[LAYOUT_STATE_LIST_TOTAL_COUNT_OFFSET]),
        app_feed_get_u16_le(&bytes[LAYOUT_STATE_LIST_SCROLL_OFFSET_OFFSET]));
    s61_assert(kind_status == APP_SOUND_OK);
    s61_assert(tab_status == APP_SOUND_OK);
    s61_assert(rows_status == APP_SOUND_OK);
    return APP_FEED_OK;
}

app_feed_status_t app_feed_sound_knob(app_pages_sound_t *sound, const transport_message_t *message)
{
    s61_assert(sound != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_SOUND_KNOB_HEADER_BYTES) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *starts[LAYOUT_STATE_SOUND_KNOB_PSTRING_COUNT_MAX];
    uint8_t lens[LAYOUT_STATE_SOUND_KNOB_PSTRING_COUNT_MAX];
    if (!app_feed_scan_pstrings(
            message,
            LAYOUT_STATE_SOUND_KNOB_HEADER_BYTES,
            LAYOUT_STATE_SOUND_KNOB_PSTRING_COUNT_MAX,
            LAYOUT_STATE_SOUND_KNOB_PSTRING_BYTES_MAX,
            starts,
            lens)) {
        return APP_FEED_ERR_MALFORMED;
    }

    const uint8_t *bytes = message->payload_bytes;
    uint16_t bar_permille = app_feed_get_u16_le(&bytes[LAYOUT_STATE_SOUND_KNOB_BAR_PERMILLE_OFFSET]);
    if (bytes[LAYOUT_STATE_SOUND_KNOB_KNOB_INDEX_OFFSET] >= APP_SOUND_KNOB_COUNT ||
        bar_permille > APP_SOUND_KNOB_BAR_MAX) {
        return APP_FEED_ERR_RANGE;
    }

    char name[LAYOUT_STATE_SOUND_KNOB_PSTRING_BYTES_MAX + 1u];
    char value_text[LAYOUT_STATE_SOUND_KNOB_PSTRING_BYTES_MAX + 1u];
    app_feed_copy_text(name, sizeof(name), starts[0], lens[0]);
    app_feed_copy_text(value_text, sizeof(value_text), starts[1], lens[1]);
    app_sound_status_t status = app_pages_sound_set_knob(
        sound,
        bytes[LAYOUT_STATE_SOUND_KNOB_KNOB_INDEX_OFFSET],
        name,
        value_text,
        bar_permille,
        (bytes[LAYOUT_STATE_SOUND_KNOB_FLAGS_OFFSET] & LAYOUT_KNOB_FLAG_BIPOLAR) != 0u);
    s61_assert(status == APP_SOUND_OK);
    return APP_FEED_OK;
}

app_feed_status_t app_feed_timeline(
    app_pages_arrange_t *arrange,
    const transport_message_t *message)
{
    s61_assert(arrange != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len != LAYOUT_STATE_TIMELINE_BYTES_MAX) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *bytes = message->payload_bytes;
    uint16_t length = app_feed_get_u16_le(&bytes[LAYOUT_STATE_TIMELINE_SONG_LENGTH_BARS_OFFSET]);
    uint16_t playhead = app_feed_get_u16_le(&bytes[LAYOUT_STATE_TIMELINE_PLAYHEAD_BAR_OFFSET]);
    uint16_t loop_start = app_feed_get_u16_le(&bytes[LAYOUT_STATE_TIMELINE_LOOP_START_BAR_OFFSET]);
    uint16_t loop_end = app_feed_get_u16_le(&bytes[LAYOUT_STATE_TIMELINE_LOOP_END_BAR_OFFSET]);
    uint16_t punch_in = app_feed_get_u16_le(&bytes[LAYOUT_STATE_TIMELINE_PUNCH_IN_BAR_OFFSET]);
    uint16_t punch_out = app_feed_get_u16_le(&bytes[LAYOUT_STATE_TIMELINE_PUNCH_OUT_BAR_OFFSET]);

    bool length_ok = length >= APP_ARRANGE_BARS_MIN && length <= APP_ARRANGE_BARS_MAX;
    bool playhead_ok = playhead >= APP_ARRANGE_BARS_MIN && playhead <= length;
    bool loop_ok = loop_start >= APP_ARRANGE_BARS_MIN && loop_start <= loop_end && loop_end <= length;
    bool punch_ok = punch_in >= APP_ARRANGE_BARS_MIN && punch_in <= punch_out && punch_out <= length;
    if (!length_ok || !playhead_ok || !loop_ok || !punch_ok) {
        return APP_FEED_ERR_RANGE;
    }

    uint8_t flags = bytes[LAYOUT_STATE_TIMELINE_FLAGS_OFFSET];
    app_arrange_status_t timeline_status = app_pages_arrange_set_timeline(arrange, length, playhead);
    app_arrange_status_t loop_status = app_pages_arrange_set_loop(
        arrange, loop_start, loop_end, (flags & LAYOUT_TIMELINE_FLAG_LOOP) != 0u);
    app_arrange_status_t punch_status = app_pages_arrange_set_punch(
        arrange, punch_in, punch_out, (flags & LAYOUT_TIMELINE_FLAG_PUNCH) != 0u);
    s61_assert(timeline_status == APP_ARRANGE_OK);
    s61_assert(loop_status == APP_ARRANGE_OK);
    s61_assert(punch_status == APP_ARRANGE_OK);
    return APP_FEED_OK;
}

app_feed_status_t app_feed_note(app_pages_arrange_t *arrange, const transport_message_t *message)
{
    s61_assert(arrange != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len != LAYOUT_STATE_NOTE_BYTES_MAX) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *bytes = message->payload_bytes;
    app_arrange_status_t status = app_pages_arrange_set_note(
        arrange,
        bytes[LAYOUT_STATE_NOTE_PITCH_OFFSET],
        app_feed_get_u32_le(&bytes[LAYOUT_STATE_NOTE_POSITION_TICKS_OFFSET]),
        app_feed_get_u32_le(&bytes[LAYOUT_STATE_NOTE_LENGTH_TICKS_OFFSET]),
        bytes[LAYOUT_STATE_NOTE_VELOCITY_OFFSET],
        app_feed_get_u16_le(&bytes[LAYOUT_STATE_NOTE_NOTE_COUNT_OFFSET]));
    return (status == APP_ARRANGE_OK) ? APP_FEED_OK : APP_FEED_ERR_RANGE;
}

app_feed_status_t app_feed_sequence(
    app_pages_arrange_t *arrange,
    const transport_message_t *message)
{
    s61_assert(arrange != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_SEQUENCE_HEADER_BYTES) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *bytes = message->payload_bytes;
    uint8_t name_len = bytes[LAYOUT_STATE_SEQUENCE_NAME_LEN_OFFSET];
    if (name_len > LAYOUT_STATE_SEQUENCE_TEXT_BYTES_MAX ||
        message->payload_bytes_len != (uint16_t)(LAYOUT_STATE_SEQUENCE_HEADER_BYTES + name_len) ||
        !app_feed_text_is_clean(&bytes[LAYOUT_STATE_SEQUENCE_HEADER_BYTES], name_len)) {
        return APP_FEED_ERR_MALFORMED;
    }

    uint8_t sequence_index = bytes[LAYOUT_STATE_SEQUENCE_SEQUENCE_INDEX_OFFSET];
    uint8_t flags = bytes[LAYOUT_STATE_SEQUENCE_FLAGS_OFFSET];
    uint16_t bar_count = app_feed_get_u16_le(&bytes[LAYOUT_STATE_SEQUENCE_BAR_COUNT_OFFSET]);
    bool is_used = (flags & LAYOUT_SEQUENCE_FLAG_USED) != 0u;
    bool is_active = (flags & LAYOUT_SEQUENCE_FLAG_ACTIVE) != 0u;
    if (sequence_index >= APP_SEQUENCE_VISIBLE_MAX || bar_count > APP_ARRANGE_BARS_MAX) {
        return APP_FEED_ERR_RANGE;
    }
    if (is_used && (name_len == 0u || bar_count < APP_ARRANGE_BARS_MIN)) {
        return APP_FEED_ERR_RANGE;
    }
    if (is_active && !is_used) {
        return APP_FEED_ERR_RANGE;
    }

    char name[LAYOUT_STATE_SEQUENCE_TEXT_BYTES_MAX + 1u];
    app_feed_copy_text(name, sizeof(name), &bytes[LAYOUT_STATE_SEQUENCE_HEADER_BYTES], name_len);
    app_arrange_status_t set_status = app_pages_arrange_set_sequence(
        arrange, sequence_index, is_used ? name : "", is_used ? bar_count : 0u);
    s61_assert(set_status == APP_ARRANGE_OK);
    if (is_active) {
        app_arrange_status_t select_status = app_pages_arrange_select_sequence(arrange, sequence_index);
        s61_assert(select_status == APP_ARRANGE_OK);
    }
    return APP_FEED_OK;
}

app_feed_status_t app_feed_song(app_pages_arrange_t *arrange, const transport_message_t *message)
{
    s61_assert(arrange != NULL);
    s61_assert(message != NULL);

    if (message->payload_bytes_len < LAYOUT_STATE_SONG_HEADER_BYTES) {
        return APP_FEED_ERR_MALFORMED;
    }
    const uint8_t *bytes = message->payload_bytes;
    uint8_t step_count = bytes[LAYOUT_STATE_SONG_STEP_COUNT_OFFSET];
    if (step_count > LAYOUT_STATE_SONG_RECORD_COUNT_MAX ||
        message->payload_bytes_len !=
            (uint16_t)(LAYOUT_STATE_SONG_HEADER_BYTES + (step_count * LAYOUT_STATE_SONG_RECORD_BYTES))) {
        return APP_FEED_ERR_MALFORMED;
    }

    for (uint8_t step = 0u; step < step_count; step++) {
        const uint8_t *record = &bytes[LAYOUT_STATE_SONG_HEADER_BYTES + (step * LAYOUT_STATE_SONG_RECORD_BYTES)];
        uint8_t sequence_index = record[LAYOUT_STATE_SONG_RECORD_SEQUENCE_INDEX_OFFSET];
        uint8_t repeat_count = record[LAYOUT_STATE_SONG_RECORD_REPEAT_COUNT_OFFSET];
        if (sequence_index >= APP_SEQUENCE_VISIBLE_MAX || repeat_count < APP_SONG_REPEAT_MIN ||
            repeat_count > APP_SONG_REPEAT_MAX) {
            return APP_FEED_ERR_RANGE;
        }
    }

    app_pages_arrange_clear_song(arrange);
    for (uint8_t step = 0u; step < step_count; step++) {
        const uint8_t *record = &bytes[LAYOUT_STATE_SONG_HEADER_BYTES + (step * LAYOUT_STATE_SONG_RECORD_BYTES)];
        app_arrange_status_t status = app_pages_arrange_add_song_step(
            arrange,
            record[LAYOUT_STATE_SONG_RECORD_SEQUENCE_INDEX_OFFSET],
            record[LAYOUT_STATE_SONG_RECORD_REPEAT_COUNT_OFFSET]);
        s61_assert(status == APP_ARRANGE_OK);
    }
    return APP_FEED_OK;
}
