#define _POSIX_C_SOURCE 200809L

#include "app/app_options.h"
#include "s61_assert.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum {
    APP_OPTIONS_IO_RETRIES_MAX = 16u,
    APP_OPTIONS_DIGITS_MAX = 3u
};

static const char APP_OPTIONS_FILE_PREFIX[] = "S61 options 1:";
static const char APP_OPTIONS_TMP_SUFFIX[] = ".tmp";

/*
 * Human-readable choice labels (docs/controls.md, "Options"). Several options share one
 * screen list: Scene/Pattern/Instance pick among the same 12 screens, as do their Shift
 * partners and MIDI's own 12.
 */
static const char *const APP_CHOICES_SCREENS_MAIN[] = {
    "Arrange", "Grid View", "Sequences", "MIDI Learn", "Clip Launch", "Step Sequencer",
    "List Edit", "Track View", "Track Mute", "Pad Mixer", "Sample Edit", "Sounds"
};
static const char *const APP_CHOICES_SCREENS_MIDI[] = {
    "Sampler", "Sample Edit", "Arrange", "Grid View", "Sequences", "MIDI Learn",
    "Clip Launch", "Step Sequencer", "List Edit", "Track Mute", "Pad Mixer", "Sounds"
};
static const char *const APP_CHOICES_SCREENS_SHIFT[] = {
    "Arrange", "Grid View", "Song", "List Edit", "Sampler", "Looper",
    "Track View", "Track Mute", "Pad Mute", "Sample Edit", "Next Sequence", "XYFX"
};
static const char *const APP_CHOICES_SCREENS_SHIFT_MIDI[] = {
    "Sample Edit", "Sampler", "Arrange", "Grid View", "Song", "List Edit",
    "Looper", "Track View", "Track Mute", "Pad Mute", "Next Sequence", "XYFX"
};
static const char *const APP_CHOICES_SHIFT_KEYS[] = {"Record arm", "Monitor", "Mute", "Solo"};
static const char *const APP_CHOICES_SPEED[] = {"Slow", "Normal", "Fast"};
static const char *const APP_CHOICES_FIRST_PAGE[] = {
    "Track", "Effects", "Q-Links 1-8", "Q-Links 9-16"
};
static const char *const APP_CHOICES_STRIP[] = {"Roll", "Fader", "Off"};
static const char *const APP_CHOICES_KEYS[] = {"Scale", "Notes only", "Off", "Blue"};
static const char *const APP_CHOICES_KEY_LEVEL[] = {"Low", "Medium", "High"};
static const char *const APP_CHOICES_BUTTON_LEVEL[] = {"Low", "Medium"};
static const char *const APP_CHOICES_IDLE[] = {"1 min", "3 min", "10 min", "Never"};
static const char *const APP_CHOICES_MIXER_PAGE[] = {"Mixer page", "Knob page"};
static const char *const APP_CHOICES_OFF_ON[] = {"Off", "On"};
static const char *const APP_CHOICES_ON_OFF[] = {"On", "Off"};
static const char *const APP_CHOICES_REC[] = {"Record", "Overdub"};
static const char *const APP_CHOICES_MONITOR[] = {"Off", "In", "Auto", "Merge"};
static const char *const APP_CHOICES_AUTOMATION[] = {"Read", "Write", "Off"};
static const char *const APP_CHOICES_RECORD_TO[] = {"Arrangement", "Clip"};
static const char *const APP_CHOICES_CLIPS_SCREEN[] = {"Track Mixer", "Clip Launch"};

/*
 * Persisted option specifications matching kompleteKontrolS61Controls.lua.
 * Order matches the slots persisted in options.txt; new options are appended at the end.
 */
static const app_option_spec_t APP_OPTION_SPECS[APP_OPTION_COUNT_MAX] = {
    [APP_OPTION_SHIFT_KEYS] = {
        "Shift + F1-F8", 0u, 3u, 0u, APP_CHOICES_SHIFT_KEYS,
        {"What Shift + F1-F8 does", "on most pages"}},
    [APP_OPTION_SCENE] = {
        "Scene", 0u, 11u, 0u, APP_CHOICES_SCREENS_MAIN, {"What Scene opens", ""}},
    [APP_OPTION_PATTERN] = {
        "Pattern", 0u, 11u, 1u, APP_CHOICES_SCREENS_MAIN, {"What Pattern opens", ""}},
    [APP_OPTION_INSTANCE] = {
        "Instance", 0u, 11u, 2u, APP_CHOICES_SCREENS_MAIN, {"What Instance opens", ""}},
    [APP_OPTION_MIDI] = {
        "MIDI", 0u, 11u, 0u, APP_CHOICES_SCREENS_MIDI, {"What MIDI opens", ""}},
    [APP_OPTION_SPEED] = {
        "Speed", 0u, 2u, 1u, APP_CHOICES_SPEED, {"Knob turn step size", ""}},
    [APP_OPTION_FIRST_PAGE] = {
        "First page", 0u, 3u, 0u, APP_CHOICES_FIRST_PAGE, {"Page at power-on", "or reconnect"}},
    [APP_OPTION_DRUM_STRIP] = {
        "Drum tracks", 0u, 2u, 0u, APP_CHOICES_STRIP, {"Touch strip on", "drum tracks"}},
    [APP_OPTION_OTHER_STRIP] = {
        "Other tracks", 0u, 2u, 1u, APP_CHOICES_STRIP, {"Touch strip on", "other tracks"}},
    [APP_OPTION_KEYS] = {
        "Keys show", 0u, 3u, 0u, APP_CHOICES_KEYS, {"What the keys show", ""}},
    [APP_OPTION_KEY_LEVEL] = {
        "Key brightness", 0u, 2u, 0u, APP_CHOICES_KEY_LEVEL, {"Key light brightness", ""}},
    [APP_OPTION_BUTTON_LEVEL] = {
        "Button brightness", 0u, 1u, 0u, APP_CHOICES_BUTTON_LEVEL,
        {"Button light brightness", ""}},
    [APP_OPTION_IDLE] = {
        "Idle screen after", 0u, 3u, 1u, APP_CHOICES_IDLE, {"Idle screen shows after", ""}},
    [APP_OPTION_MIXER_PAGE] = {
        "In the Track Mixer", 0u, 1u, 0u, APP_CHOICES_MIXER_PAGE,
        {"What the Track Mixer", "button opens"}},
    [APP_OPTION_KEYS_BEFORE] = {
        "Keys before Off", 0u, 1u, 0u, APP_CHOICES_OFF_ON, {"Reserved, unused", ""}},
    [APP_OPTION_REC] = {
        "Rec", 0u, 1u, 0u, APP_CHOICES_REC, {"Rec button's default;", "Shift + Rec swaps it"}},
    [APP_OPTION_SHIFT_SCENE] = {
        "Shift + Scene", 0u, 11u, 0u, APP_CHOICES_SCREENS_SHIFT,
        {"What Shift + Scene opens", ""}},
    [APP_OPTION_SHIFT_PATTERN] = {
        "Shift + Pattern", 0u, 11u, 1u, APP_CHOICES_SCREENS_SHIFT,
        {"What Shift + Pattern opens", ""}},
    [APP_OPTION_SHIFT_INSTANCE] = {
        "Shift + Instance", 0u, 11u, 2u, APP_CHOICES_SCREENS_SHIFT,
        {"What Shift + Instance opens", ""}},
    [APP_OPTION_SHIFT_MIDI] = {
        "Shift + MIDI", 0u, 11u, 0u, APP_CHOICES_SCREENS_SHIFT_MIDI,
        {"What Shift + MIDI opens", ""}},
    [APP_OPTION_MONITOR] = {
        "Monitor", 0u, 3u, 0u, APP_CHOICES_MONITOR, {"Current track's monitor", ""}},
    [APP_OPTION_RECORD_ARM] = {
        "Record arm", 0u, 1u, 0u, APP_CHOICES_OFF_ON, {"Current track's record arm", ""}},
    [APP_OPTION_AUTOMATION] = {
        "Automation", 0u, 2u, 0u, APP_CHOICES_AUTOMATION, {"Current track's automation", ""}},
    [APP_OPTION_RECORD_TO] = {
        "Record to", 0u, 1u, 0u, APP_CHOICES_RECORD_TO, {"Where F1-F8 records a clip", ""}},
    [APP_OPTION_CLIPS_SCREEN] = {
        "The MPC, for clips", 0u, 1u, 0u, APP_CHOICES_CLIPS_SCREEN,
        {"The MPC's screen while", "Clips is open"}},
    [APP_OPTION_PROJECTS_AT_START] = {
        "Projects at start", 0u, 1u, 0u, APP_CHOICES_ON_OFF, {"List projects", "at power-on"}}
};

static const app_setup_tab_t APP_SETUP_TABS[APP_SETUP_TAB_COUNT] = {
    {"Track", 4u, {
        APP_OPTION_MONITOR, APP_OPTION_RECORD_ARM,
        APP_OPTION_AUTOMATION, APP_OPTION_RECORD_TO, APP_OPTION_INDEX_NONE
    }},
    {"Buttons", 5u, {
        APP_OPTION_REC, APP_OPTION_SCENE, APP_OPTION_PATTERN,
        APP_OPTION_INSTANCE, APP_OPTION_MIDI
    }},
    {"Buttons with Shift", 5u, {
        APP_OPTION_SHIFT_KEYS, APP_OPTION_SHIFT_SCENE, APP_OPTION_SHIFT_PATTERN,
        APP_OPTION_SHIFT_INSTANCE, APP_OPTION_SHIFT_MIDI
    }},
    {"Knobs", 2u, {
        APP_OPTION_SPEED, APP_OPTION_FIRST_PAGE,
        APP_OPTION_INDEX_NONE, APP_OPTION_INDEX_NONE, APP_OPTION_INDEX_NONE
    }},
    {"Touch strip", 2u, {
        APP_OPTION_DRUM_STRIP, APP_OPTION_OTHER_STRIP,
        APP_OPTION_INDEX_NONE, APP_OPTION_INDEX_NONE, APP_OPTION_INDEX_NONE
    }},
    {"Lights", 3u, {
        APP_OPTION_KEYS, APP_OPTION_KEY_LEVEL, APP_OPTION_BUTTON_LEVEL,
        APP_OPTION_INDEX_NONE, APP_OPTION_INDEX_NONE
    }},
    {"Screens", 4u, {
        APP_OPTION_IDLE, APP_OPTION_MIXER_PAGE,
        APP_OPTION_CLIPS_SCREEN, APP_OPTION_PROJECTS_AT_START, APP_OPTION_INDEX_NONE
    }}
};

S61_STATIC_ASSERT(
    APP_OPTION_COUNT_MAX == 26u,
    "Persisted option slot count must be 26");
S61_STATIC_ASSERT(
    APP_OPTION_SYNC_COUNT_MAX <= APP_OPTION_COUNT_MAX,
    "The synced option prefix cannot exceed the persisted option count");
S61_STATIC_ASSERT(
    APP_OPTIONS_SYNC_BYTES_MAX == 22u,
    "Sync payload must be 2-byte header plus the original 20 option values");
S61_STATIC_ASSERT(
    APP_OPTIONS_FILE_BYTES_MAX >= 128u,
    "Options file line buffer must fit all 26 options plus framing");

static bool app_options_value_in_range(uint8_t option_index, uint8_t value)
{
    s61_assert(option_index < APP_OPTION_COUNT_MAX);

    const app_option_spec_t *spec = &APP_OPTION_SPECS[option_index];
    s61_assert(spec->value_min <= spec->value_max);
    s61_assert(spec->value_max <= APP_OPTION_VALUE_MAX);

    return value >= spec->value_min && value <= spec->value_max;
}

static void app_options_assert_valid(const app_options_t *options)
{
    s61_assert(options != NULL);

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        s61_assert(app_options_value_in_range(index, options->values[index]));
    }
}

void app_options_init(app_options_t *options)
{
    s61_assert(options != NULL);

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        const app_option_spec_t *spec = &APP_OPTION_SPECS[index];
        s61_assert(spec->value_default >= spec->value_min);
        s61_assert(spec->value_default <= spec->value_max);
        options->values[index] = spec->value_default;
    }
    options->is_dirty = false;

    app_options_assert_valid(options);
}

const app_option_spec_t *app_options_spec(uint8_t option_index)
{
    s61_assert(option_index < APP_OPTION_COUNT_MAX);

    const app_option_spec_t *spec = &APP_OPTION_SPECS[option_index];
    s61_assert(spec->name != NULL);
    return spec;
}

const char *app_options_choice_text(uint8_t option_index, uint8_t value)
{
    const app_option_spec_t *spec = app_options_spec(option_index);
    s61_assert(value >= spec->value_min);
    s61_assert(value <= spec->value_max);
    s61_assert(spec->choices != NULL);

    const char *text = spec->choices[value - spec->value_min];
    s61_assert(text != NULL);
    return text;
}

app_options_status_t app_options_set(
    app_options_t *options,
    uint8_t option_index,
    uint8_t value)
{
    s61_assert(options != NULL);
    app_options_assert_valid(options);

    if (option_index >= APP_OPTION_COUNT_MAX) {
        return APP_OPTIONS_ERR_RANGE;
    }
    if (!app_options_value_in_range(option_index, value)) {
        return APP_OPTIONS_ERR_RANGE;
    }

    if (options->values[option_index] != value) {
        options->values[option_index] = value;
        options->is_dirty = true;
    }

    s61_assert(options->values[option_index] == value);
    return APP_OPTIONS_OK;
}

uint8_t app_options_get(const app_options_t *options, uint8_t option_index)
{
    s61_assert(options != NULL);
    s61_assert(option_index < APP_OPTION_COUNT_MAX);

    uint8_t value = options->values[option_index];
    s61_assert(app_options_value_in_range(option_index, value));
    return value;
}

bool app_options_is_dirty(const app_options_t *options)
{
    s61_assert(options != NULL);
    app_options_assert_valid(options);

    return options->is_dirty;
}

static size_t app_options_format_line(
    const app_options_t *options,
    char *target_bytes,
    size_t target_bytes_cap)
{
    s61_assert(options != NULL);
    s61_assert(target_bytes != NULL);
    s61_assert(target_bytes_cap >= APP_OPTIONS_FILE_BYTES_MAX);
    app_options_assert_valid(options);

    int written = snprintf(target_bytes, target_bytes_cap, "%s", APP_OPTIONS_FILE_PREFIX);
    s61_assert(written > 0);
    size_t used_bytes_len = (size_t)written;

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        s61_assert(used_bytes_len < target_bytes_cap);
        int part_len = snprintf(
            target_bytes + used_bytes_len,
            target_bytes_cap - used_bytes_len,
            " %u",
            (unsigned)options->values[index]);
        s61_assert(part_len > 0);
        used_bytes_len += (size_t)part_len;
    }

    s61_assert(used_bytes_len + 4u <= target_bytes_cap);
    int tail_len = snprintf(
        target_bytes + used_bytes_len,
        target_bytes_cap - used_bytes_len,
        " .\n");
    s61_assert(tail_len == 3);
    used_bytes_len += (size_t)tail_len;

    s61_assert(used_bytes_len < target_bytes_cap);
    return used_bytes_len;
}

static app_options_status_t app_options_parse_uint(
    const char *line_bytes,
    size_t line_bytes_len,
    size_t *cursor_io,
    uint32_t *out_value)
{
    s61_assert(line_bytes != NULL);
    s61_assert(cursor_io != NULL);
    s61_assert(out_value != NULL);

    size_t cursor = *cursor_io;
    if (cursor >= line_bytes_len) {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    uint32_t value = 0u;
    uint8_t digit_count = 0u;

    while (cursor < line_bytes_len && line_bytes[cursor] >= '0' && line_bytes[cursor] <= '9') {
        if (digit_count >= APP_OPTIONS_DIGITS_MAX) {
            return APP_OPTIONS_ERR_CORRUPT;
        }
        value = (value * 10u) + (uint32_t)(line_bytes[cursor] - '0');
        digit_count += 1u;
        cursor += 1u;
    }

    if (digit_count == 0u) {
        return APP_OPTIONS_ERR_CORRUPT;
    }
    if (cursor >= line_bytes_len || line_bytes[cursor] != ' ') {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    *cursor_io = cursor;
    *out_value = value;
    return APP_OPTIONS_OK;
}

static app_options_status_t app_options_parse_line(
    const char *line_bytes,
    size_t line_bytes_len,
    uint8_t *out_values,
    uint8_t *out_count)
{
    s61_assert(line_bytes != NULL);
    s61_assert(out_values != NULL);
    s61_assert(out_count != NULL);

    const size_t prefix_bytes_len = sizeof(APP_OPTIONS_FILE_PREFIX) - 1u;
    if (line_bytes_len < prefix_bytes_len + 3u) {
        return APP_OPTIONS_ERR_CORRUPT;
    }
    if (memcmp(line_bytes, APP_OPTIONS_FILE_PREFIX, prefix_bytes_len) != 0) {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    size_t cursor = prefix_bytes_len;
    uint32_t raw_values[APP_OPTION_COUNT_MAX];
    uint8_t parsed_count = 0u;
    bool found_terminator = false;

    while (cursor < line_bytes_len) {
        if (line_bytes[cursor] != ' ') {
            return APP_OPTIONS_ERR_CORRUPT;
        }
        cursor += 1u;
        if (cursor >= line_bytes_len) {
            return APP_OPTIONS_ERR_CORRUPT;
        }
        if (line_bytes[cursor] == '.') {
            if (cursor + 2u != line_bytes_len || line_bytes[cursor + 1u] != '\n') {
                return APP_OPTIONS_ERR_CORRUPT;
            }
            found_terminator = true;
            break;
        }
        if (parsed_count >= APP_OPTION_COUNT_MAX) {
            return APP_OPTIONS_ERR_CORRUPT;
        }

        uint32_t parsed_value = 0u;
        app_options_status_t uint_status = app_options_parse_uint(
            line_bytes, line_bytes_len, &cursor, &parsed_value);
        if (uint_status != APP_OPTIONS_OK) {
            return uint_status;
        }
        raw_values[parsed_count] = parsed_value;
        parsed_count += 1u;
    }

    if (!found_terminator || parsed_count == 0u) {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    for (uint8_t index = 0u; index < parsed_count; index++) {
        if (raw_values[index] > APP_OPTION_VALUE_MAX) {
            return APP_OPTIONS_ERR_RANGE;
        }
        if (!app_options_value_in_range(index, (uint8_t)raw_values[index])) {
            return APP_OPTIONS_ERR_RANGE;
        }
        out_values[index] = (uint8_t)raw_values[index];
    }

    *out_count = parsed_count;
    return APP_OPTIONS_OK;
}

static app_options_status_t app_options_read_bounded(
    const char *path,
    char *target_bytes,
    size_t target_bytes_cap,
    size_t *out_bytes_len)
{
    s61_assert(path != NULL);
    s61_assert(target_bytes != NULL);
    s61_assert(out_bytes_len != NULL);
    s61_assert(target_bytes_cap >= APP_OPTIONS_FILE_BYTES_MAX);

    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return APP_OPTIONS_ERR_IO;
    }

    size_t total_bytes_len = 0u;
    app_options_status_t status = APP_OPTIONS_OK;

    for (uint8_t attempt = 0u; attempt < APP_OPTIONS_IO_RETRIES_MAX; attempt++) {
        if (total_bytes_len >= target_bytes_cap) {
            char extra_byte = 0;
            ssize_t probe_len = read(fd, &extra_byte, 1u);
            status = (probe_len == 0) ? APP_OPTIONS_OK : APP_OPTIONS_ERR_CORRUPT;
            break;
        }

        ssize_t chunk_len = read(
            fd,
            target_bytes + total_bytes_len,
            target_bytes_cap - total_bytes_len);
        if (chunk_len < 0) {
            if (errno == EINTR) {
                continue;
            }
            status = APP_OPTIONS_ERR_IO;
            break;
        }
        if (chunk_len == 0) {
            status = APP_OPTIONS_OK;
            break;
        }
        total_bytes_len += (size_t)chunk_len;
    }

    (void)close(fd);
    if (status == APP_OPTIONS_OK) {
        *out_bytes_len = total_bytes_len;
    }
    return status;
}

app_options_status_t app_options_load_file(app_options_t *options, const char *path)
{
    s61_assert(options != NULL);
    s61_assert(path != NULL);

    app_options_init(options);

    char line_bytes[APP_OPTIONS_FILE_BYTES_MAX];
    size_t line_bytes_len = 0u;
    app_options_status_t read_status = app_options_read_bounded(
        path, line_bytes, sizeof(line_bytes), &line_bytes_len);
    if (read_status != APP_OPTIONS_OK) {
        app_options_assert_valid(options);
        return read_status;
    }

    uint8_t parsed_values[APP_OPTION_COUNT_MAX];
    uint8_t parsed_count = 0u;
    app_options_status_t parse_status = app_options_parse_line(
        line_bytes, line_bytes_len, parsed_values, &parsed_count);
    if (parse_status != APP_OPTIONS_OK) {
        app_options_assert_valid(options);
        return parse_status;
    }

    s61_assert(parsed_count >= 1u);
    s61_assert(parsed_count <= APP_OPTION_COUNT_MAX);
    for (uint8_t index = 0u; index < parsed_count; index++) {
        options->values[index] = parsed_values[index];
    }
    options->is_dirty = false;

    app_options_assert_valid(options);
    return APP_OPTIONS_OK;
}

static bool app_options_file_matches(
    const char *path,
    const char *expected_bytes,
    size_t expected_bytes_len)
{
    s61_assert(path != NULL);
    s61_assert(expected_bytes != NULL);
    s61_assert(expected_bytes_len < APP_OPTIONS_FILE_BYTES_MAX);

    char existing_bytes[APP_OPTIONS_FILE_BYTES_MAX];
    size_t existing_bytes_len = 0u;
    app_options_status_t read_status = app_options_read_bounded(
        path, existing_bytes, sizeof(existing_bytes), &existing_bytes_len);
    if (read_status != APP_OPTIONS_OK) {
        return false;
    }

    if (existing_bytes_len != expected_bytes_len) {
        return false;
    }
    return memcmp(existing_bytes, expected_bytes, expected_bytes_len) == 0;
}

static app_options_status_t app_options_write_all(
    int fd,
    const char *source_bytes,
    size_t source_bytes_len)
{
    s61_assert(fd >= 0);
    s61_assert(source_bytes != NULL);
    s61_assert(source_bytes_len > 0u);

    size_t written_bytes_len = 0u;

    for (uint8_t attempt = 0u; attempt < APP_OPTIONS_IO_RETRIES_MAX; attempt++) {
        if (written_bytes_len == source_bytes_len) {
            return APP_OPTIONS_OK;
        }
        ssize_t chunk_len = write(
            fd,
            source_bytes + written_bytes_len,
            source_bytes_len - written_bytes_len);
        if (chunk_len < 0) {
            if (errno == EINTR) {
                continue;
            }
            return APP_OPTIONS_ERR_IO;
        }
        if (chunk_len == 0) {
            return APP_OPTIONS_ERR_IO;
        }
        written_bytes_len += (size_t)chunk_len;
    }

    return (written_bytes_len == source_bytes_len) ? APP_OPTIONS_OK : APP_OPTIONS_ERR_IO;
}

static void app_options_sync_parent_dir(const char *path)
{
    s61_assert(path != NULL);

    const char *last_slash = strrchr(path, '/');
    char dir_path[APP_OPTIONS_PATH_BYTES_MAX];

    if (last_slash == NULL) {
        dir_path[0] = '.';
        dir_path[1] = '\0';
    } else {
        size_t dir_bytes_len = (size_t)(last_slash - path);
        if (dir_bytes_len == 0u) {
            dir_path[0] = '/';
            dir_path[1] = '\0';
        } else {
            s61_assert(dir_bytes_len < sizeof(dir_path));
            memcpy(dir_path, path, dir_bytes_len);
            dir_path[dir_bytes_len] = '\0';
        }
    }

    int dir_fd = open(dir_path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir_fd >= 0) {
        (void)fsync(dir_fd);
        (void)close(dir_fd);
    }
}

app_options_status_t app_options_save_file(const app_options_t *options, const char *path)
{
    s61_assert(options != NULL);
    s61_assert(path != NULL);
    app_options_assert_valid(options);

    size_t path_bytes_len = strlen(path);
    const size_t suffix_bytes_len = sizeof(APP_OPTIONS_TMP_SUFFIX) - 1u;
    if (path_bytes_len == 0u || path_bytes_len + suffix_bytes_len >= APP_OPTIONS_PATH_BYTES_MAX) {
        return APP_OPTIONS_ERR_IO;
    }

    char line_bytes[APP_OPTIONS_FILE_BYTES_MAX];
    size_t line_bytes_len = app_options_format_line(options, line_bytes, sizeof(line_bytes));

    if (app_options_file_matches(path, line_bytes, line_bytes_len)) {
        return APP_OPTIONS_OK;
    }

    char temp_path[APP_OPTIONS_PATH_BYTES_MAX];
    memcpy(temp_path, path, path_bytes_len);
    memcpy(temp_path + path_bytes_len, APP_OPTIONS_TMP_SUFFIX, suffix_bytes_len + 1u);

    int fd = open(temp_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        return APP_OPTIONS_ERR_IO;
    }

    app_options_status_t write_status = app_options_write_all(fd, line_bytes, line_bytes_len);
    bool synced = (write_status == APP_OPTIONS_OK) && (fsync(fd) == 0);
    bool closed = (close(fd) == 0);

    if (!synced || !closed) {
        (void)unlink(temp_path);
        return APP_OPTIONS_ERR_IO;
    }

    if (rename(temp_path, path) != 0) {
        (void)unlink(temp_path);
        return APP_OPTIONS_ERR_IO;
    }

    app_options_sync_parent_dir(path);
    return APP_OPTIONS_OK;
}

app_options_status_t app_options_encode_sync(
    const app_options_t *options,
    uint8_t *target_bytes,
    uint16_t target_bytes_cap,
    uint16_t *out_bytes_len)
{
    s61_assert(options != NULL);
    s61_assert(target_bytes != NULL);
    s61_assert(out_bytes_len != NULL);
    app_options_assert_valid(options);

    if (target_bytes_cap < APP_OPTIONS_SYNC_BYTES_MAX) {
        return APP_OPTIONS_ERR_RANGE;
    }

    target_bytes[0] = APP_OPTIONS_SYNC_VERSION;
    target_bytes[1] = APP_OPTION_SYNC_COUNT_MAX;
    memcpy(
        target_bytes + APP_OPTIONS_SYNC_HEADER_BYTES,
        options->values,
        APP_OPTION_SYNC_COUNT_MAX);

    *out_bytes_len = APP_OPTIONS_SYNC_BYTES_MAX;
    s61_assert(*out_bytes_len == APP_OPTIONS_SYNC_BYTES_MAX);
    return APP_OPTIONS_OK;
}

app_options_status_t app_options_decode_sync(
    app_options_t *options,
    const uint8_t *source_bytes,
    uint16_t source_bytes_len)
{
    s61_assert(options != NULL);
    s61_assert(source_bytes != NULL);
    app_options_assert_valid(options);

    if (source_bytes_len < APP_OPTIONS_SYNC_HEADER_BYTES) {
        return APP_OPTIONS_ERR_CORRUPT;
    }
    if (source_bytes[0] != APP_OPTIONS_SYNC_VERSION) {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    uint8_t option_count = source_bytes[1];
    if (option_count == 0u || option_count > APP_OPTION_SYNC_COUNT_MAX) {
        return APP_OPTIONS_ERR_CORRUPT;
    }
    if (source_bytes_len != (uint16_t)(APP_OPTIONS_SYNC_HEADER_BYTES + option_count)) {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    for (uint8_t index = 0u; index < option_count; index++) {
        uint8_t value = source_bytes[APP_OPTIONS_SYNC_HEADER_BYTES + index];
        if (!app_options_value_in_range(index, value)) {
            return APP_OPTIONS_ERR_RANGE;
        }
    }

    for (uint8_t index = 0u; index < option_count; index++) {
        uint8_t value = source_bytes[APP_OPTIONS_SYNC_HEADER_BYTES + index];
        if (options->values[index] != value) {
            options->values[index] = value;
            options->is_dirty = true;
        }
    }

    app_options_assert_valid(options);
    return APP_OPTIONS_OK;
}

app_options_status_t app_options_encode_set(
    uint8_t option_index,
    uint8_t value,
    uint8_t *target_bytes,
    uint16_t target_bytes_cap,
    uint16_t *out_bytes_len)
{
    s61_assert(target_bytes != NULL);
    s61_assert(out_bytes_len != NULL);

    if (option_index >= APP_OPTION_COUNT_MAX) {
        return APP_OPTIONS_ERR_RANGE;
    }
    if (!app_options_value_in_range(option_index, value)) {
        return APP_OPTIONS_ERR_RANGE;
    }
    if (target_bytes_cap < APP_OPTIONS_SET_BYTES_LEN) {
        return APP_OPTIONS_ERR_RANGE;
    }

    target_bytes[0] = option_index;
    target_bytes[1] = value;
    *out_bytes_len = APP_OPTIONS_SET_BYTES_LEN;

    s61_assert(*out_bytes_len == APP_OPTIONS_SET_BYTES_LEN);
    return APP_OPTIONS_OK;
}

app_options_status_t app_options_decode_set(
    app_options_t *options,
    const uint8_t *source_bytes,
    uint16_t source_bytes_len,
    uint8_t *out_option_index)
{
    s61_assert(options != NULL);
    s61_assert(source_bytes != NULL);
    s61_assert(out_option_index != NULL);
    app_options_assert_valid(options);

    if (source_bytes_len != APP_OPTIONS_SET_BYTES_LEN) {
        return APP_OPTIONS_ERR_CORRUPT;
    }

    uint8_t option_index = source_bytes[0];
    uint8_t value = source_bytes[1];
    app_options_status_t set_status = app_options_set(options, option_index, value);
    if (set_status != APP_OPTIONS_OK) {
        return set_status;
    }

    *out_option_index = option_index;
    s61_assert(*out_option_index < APP_OPTION_COUNT_MAX);
    return APP_OPTIONS_OK;
}

const app_setup_tab_t *app_setup_tab_get(uint8_t tab_index)
{
    s61_assert(tab_index < APP_SETUP_TAB_COUNT);

    const app_setup_tab_t *tab = &APP_SETUP_TABS[tab_index];
    s61_assert(tab->title != NULL);
    s61_assert(tab->row_count > 0u);
    s61_assert(tab->row_count <= APP_SETUP_TAB_OPTIONS_MAX);
    return tab;
}

void app_setup_nav_init(app_setup_nav_t *nav)
{
    s61_assert(nav != NULL);

    nav->tab_index = 0u;
    for (uint8_t tab = 0u; tab < APP_SETUP_TAB_COUNT; tab++) {
        nav->row_index_by_tab[tab] = 0u;
    }
    nav->is_picking = false;
    nav->pick_choice_index = 0u;

    s61_assert(nav->tab_index < APP_SETUP_TAB_COUNT);
}

app_options_status_t app_setup_nav_select_tab(app_setup_nav_t *nav, uint8_t tab_index)
{
    s61_assert(nav != NULL);
    s61_assert(nav->tab_index < APP_SETUP_TAB_COUNT);

    if (tab_index >= APP_SETUP_TAB_COUNT) {
        return APP_OPTIONS_ERR_RANGE;
    }

    nav->tab_index = tab_index;
    nav->is_picking = false;
    s61_assert(nav->tab_index == tab_index);
    return APP_OPTIONS_OK;
}

void app_setup_nav_step_row(app_setup_nav_t *nav, int8_t delta)
{
    s61_assert(nav != NULL);
    s61_assert(nav->tab_index < APP_SETUP_TAB_COUNT);

    const app_setup_tab_t *tab = app_setup_tab_get(nav->tab_index);
    int32_t next_row = (int32_t)nav->row_index_by_tab[nav->tab_index] + (int32_t)delta;

    if (next_row < 0) {
        next_row = 0;
    } else if (next_row >= (int32_t)tab->row_count) {
        next_row = (int32_t)tab->row_count - 1;
    }

    nav->row_index_by_tab[nav->tab_index] = (uint8_t)next_row;
    s61_assert(nav->row_index_by_tab[nav->tab_index] < tab->row_count);
}
