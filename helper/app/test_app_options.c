#ifdef __APPLE__
/* Darwin's unistd.h hides mkdtemp() when _POSIX_C_SOURCE is set without this,
 * even though mkdtemp is POSIX.1-2008: see sys/cdefs.h's __DARWIN_C_LEVEL. */
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app/app_options.h"
#include "s61_assert.h"

static void write_raw_file(const char *path, const char *bytes, size_t bytes_len)
{
    s61_assert(path != NULL);
    s61_assert(bytes != NULL);

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    s61_assert(fd >= 0);

    size_t written = 0u;
    while (written < bytes_len) {
        ssize_t n = write(fd, bytes + written, bytes_len - written);
        s61_assert(n > 0);
        written += (size_t)n;
    }

    s61_assert(close(fd) == 0);
}

static void assert_all_defaults(const app_options_t *options)
{
    s61_assert(options != NULL);

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        const app_option_spec_t *spec = app_options_spec(index);
        s61_assert(app_options_get(options, index) == spec->value_default);
    }
    s61_assert(!app_options_is_dirty(options));
}

static void test_defaults_and_specs(void)
{
    app_options_t options;
    app_options_init(&options);
    assert_all_defaults(&options);

    s61_assert(app_options_get(&options, APP_OPTION_PATTERN) == 1u);
    s61_assert(app_options_get(&options, APP_OPTION_INSTANCE) == 2u);
    s61_assert(app_options_get(&options, APP_OPTION_SPEED) == 1u);
    s61_assert(app_options_get(&options, APP_OPTION_OTHER_STRIP) == 1u);
    s61_assert(app_options_get(&options, APP_OPTION_IDLE) == 1u);

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        const app_option_spec_t *spec = app_options_spec(index);
        s61_assert(spec->name != NULL);
        s61_assert(spec->value_min <= spec->value_default);
        s61_assert(spec->value_default <= spec->value_max);
        s61_assert(spec->value_max <= APP_OPTION_VALUE_MAX);
    }
}

static void test_set_and_bounds_rejection(void)
{
    app_options_t options;
    app_options_init(&options);

    /* Setting the existing default value must not mark options dirty. */
    s61_assert(app_options_set(&options, APP_OPTION_SPEED, 1u) == APP_OPTIONS_OK);
    s61_assert(!app_options_is_dirty(&options));

    /* Setting a valid new value updates the slot and marks dirty. */
    s61_assert(app_options_set(&options, APP_OPTION_SPEED, 2u) == APP_OPTIONS_OK);
    s61_assert(app_options_get(&options, APP_OPTION_SPEED) == 2u);
    s61_assert(app_options_is_dirty(&options));

    /* Reject out-of-range option indices and values without mutating state. */
    s61_assert(app_options_set(&options, APP_OPTION_COUNT_MAX, 0u) == APP_OPTIONS_ERR_RANGE);
    s61_assert(app_options_set(&options, 255u, 0u) == APP_OPTIONS_ERR_RANGE);
    s61_assert(app_options_set(&options, APP_OPTION_SPEED, 3u) == APP_OPTIONS_ERR_RANGE);
    s61_assert(app_options_set(&options, APP_OPTION_REC, 2u) == APP_OPTIONS_ERR_RANGE);
    s61_assert(app_options_set(&options, APP_OPTION_SCENE, 12u) == APP_OPTIONS_ERR_RANGE);
    s61_assert(app_options_get(&options, APP_OPTION_SPEED) == 2u);
}

static void test_atomic_save_reload_and_dirty_check(const char *dir_path)
{
    s61_assert(dir_path != NULL);

    char file_path[APP_OPTIONS_PATH_BYTES_MAX];
    char tmp_path[APP_OPTIONS_PATH_BYTES_MAX];
    int path_len = snprintf(file_path, sizeof(file_path), "%s/options.txt", dir_path);
    int tmp_len = snprintf(tmp_path, sizeof(tmp_path), "%s/options.txt.tmp", dir_path);
    s61_assert(path_len > 0);
    s61_assert((size_t)path_len < sizeof(file_path));
    s61_assert(tmp_len > 0);
    s61_assert((size_t)tmp_len < sizeof(tmp_path));

    app_options_t saved;
    app_options_init(&saved);
    s61_assert(app_options_set(&saved, APP_OPTION_SHIFT_KEYS, 3u) == APP_OPTIONS_OK);
    s61_assert(app_options_set(&saved, APP_OPTION_SCENE, 11u) == APP_OPTIONS_OK);
    s61_assert(app_options_set(&saved, APP_OPTION_MIXER_PAGE, 1u) == APP_OPTIONS_OK);
    s61_assert(app_options_set(&saved, APP_OPTION_SHIFT_MIDI, 9u) == APP_OPTIONS_OK);

    s61_assert(app_options_save_file(&saved, file_path) == APP_OPTIONS_OK);
    s61_assert(access(tmp_path, F_OK) != 0);

    struct stat first_stat;
    s61_assert(stat(file_path, &first_stat) == 0);

    /* Unchanged save must skip rewriting disk, preserving the inode. */
    s61_assert(app_options_save_file(&saved, file_path) == APP_OPTIONS_OK);
    s61_assert(access(tmp_path, F_OK) != 0);

    struct stat second_stat;
    s61_assert(stat(file_path, &second_stat) == 0);
    s61_assert(first_stat.st_ino == second_stat.st_ino);

    app_options_t loaded;
    app_options_init(&loaded);
    s61_assert(app_options_load_file(&loaded, file_path) == APP_OPTIONS_OK);
    s61_assert(!app_options_is_dirty(&loaded));

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        s61_assert(app_options_get(&loaded, index) == app_options_get(&saved, index));
    }

    s61_assert(unlink(file_path) == 0);
}

static void test_corrupt_and_truncated_file_recovery(const char *dir_path)
{
    s61_assert(dir_path != NULL);

    char file_path[APP_OPTIONS_PATH_BYTES_MAX];
    int path_len = snprintf(file_path, sizeof(file_path), "%s/corrupt.txt", dir_path);
    s61_assert(path_len > 0);
    s61_assert((size_t)path_len < sizeof(file_path));

    app_options_t options;
    app_options_init(&options);
    s61_assert(app_options_set(&options, APP_OPTION_SPEED, 2u) == APP_OPTIONS_OK);

    /* Missing file -> IO error and reset to defaults. */
    s61_assert(app_options_load_file(&options, file_path) == APP_OPTIONS_ERR_IO);
    assert_all_defaults(&options);

    const char *corrupt_cases[] = {
        "",
        "wrong header 1 2 .\n",
        "S61 options 1: 0 1 2",
        "S61 options 1: 0 1 2 .",
        "S61 options 1: .\n",
        "S61 options 1: 0 1 2 .\nextra",
        "S61 options 1: -1 0 .\n",
        "S61 options 1: 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 .\n"
    };

    for (size_t index = 0u; index < sizeof(corrupt_cases) / sizeof(corrupt_cases[0]); index++) {
        s61_assert(app_options_set(&options, APP_OPTION_SPEED, 2u) == APP_OPTIONS_OK);
        write_raw_file(file_path, corrupt_cases[index], strlen(corrupt_cases[index]));
        s61_assert(app_options_load_file(&options, file_path) == APP_OPTIONS_ERR_CORRUPT);
        assert_all_defaults(&options);
    }

    /* Out-of-range option value -> ERR_RANGE and reset to defaults. */
    const char *range_case = "S61 options 1: 4 0 .\n";
    s61_assert(app_options_set(&options, APP_OPTION_SPEED, 2u) == APP_OPTIONS_OK);
    write_raw_file(file_path, range_case, strlen(range_case));
    s61_assert(app_options_load_file(&options, file_path) == APP_OPTIONS_ERR_RANGE);
    assert_all_defaults(&options);

    /* Oversized file (> APP_OPTIONS_FILE_BYTES_MAX) -> ERR_CORRUPT. */
    char oversized[APP_OPTIONS_FILE_BYTES_MAX + 16u];
    memset(oversized, 'A', sizeof(oversized));
    write_raw_file(file_path, oversized, sizeof(oversized));
    s61_assert(app_options_load_file(&options, file_path) == APP_OPTIONS_ERR_CORRUPT);
    assert_all_defaults(&options);

    /* Shorter valid file (older version) loads present prefix and defaults the rest. */
    const char *legacy_case = "S61 options 1: 2 5 6 .\n";
    write_raw_file(file_path, legacy_case, strlen(legacy_case));
    s61_assert(app_options_load_file(&options, file_path) == APP_OPTIONS_OK);
    s61_assert(app_options_get(&options, APP_OPTION_SHIFT_KEYS) == 2u);
    s61_assert(app_options_get(&options, APP_OPTION_SCENE) == 5u);
    s61_assert(app_options_get(&options, APP_OPTION_PATTERN) == 6u);
    s61_assert(app_options_get(&options, APP_OPTION_INSTANCE) == 2u);

    s61_assert(unlink(file_path) == 0);
}

static void test_save_error_cleans_up_tmp(const char *dir_path)
{
    s61_assert(dir_path != NULL);

    char target_dir[APP_OPTIONS_PATH_BYTES_MAX];
    char tmp_path[APP_OPTIONS_PATH_BYTES_MAX];
    int dir_len = snprintf(target_dir, sizeof(target_dir), "%s/target_is_dir", dir_path);
    int tmp_len = snprintf(tmp_path, sizeof(tmp_path), "%s/target_is_dir.tmp", dir_path);
    s61_assert(dir_len > 0);
    s61_assert((size_t)dir_len < sizeof(target_dir));
    s61_assert(tmp_len > 0);
    s61_assert((size_t)tmp_len < sizeof(tmp_path));
    s61_assert(mkdir(target_dir, 0755) == 0);

    app_options_t options;
    app_options_init(&options);

    /* rename() onto an existing directory fails, and .tmp must be removed. */
    s61_assert(app_options_save_file(&options, target_dir) == APP_OPTIONS_ERR_IO);
    s61_assert(access(tmp_path, F_OK) != 0);

    /* Empty and overly long paths must fail cleanly. */
    s61_assert(app_options_save_file(&options, "") == APP_OPTIONS_ERR_IO);
    char long_path[APP_OPTIONS_PATH_BYTES_MAX + 8u];
    memset(long_path, 'x', sizeof(long_path) - 1u);
    long_path[sizeof(long_path) - 1u] = '\0';
    s61_assert(app_options_save_file(&options, long_path) == APP_OPTIONS_ERR_IO);

    s61_assert(rmdir(target_dir) == 0);
}

static void test_sync_and_set_binary_codec(void)
{
    app_options_t source;
    app_options_init(&source);
    s61_assert(app_options_set(&source, APP_OPTION_SHIFT_KEYS, 2u) == APP_OPTIONS_OK);
    s61_assert(app_options_set(&source, APP_OPTION_KEYS, 3u) == APP_OPTIONS_OK);
    s61_assert(app_options_set(&source, APP_OPTION_REC, 1u) == APP_OPTIONS_OK);

    uint8_t wire_bytes[APP_OPTIONS_SYNC_BYTES_MAX];
    uint16_t wire_bytes_len = 0u;
    s61_assert(app_options_encode_sync(
        &source, wire_bytes, (uint16_t)(APP_OPTIONS_SYNC_BYTES_MAX - 1u), &wire_bytes_len) ==
        APP_OPTIONS_ERR_RANGE);

    s61_assert(app_options_encode_sync(
        &source, wire_bytes, sizeof(wire_bytes), &wire_bytes_len) == APP_OPTIONS_OK);
    s61_assert(wire_bytes_len == APP_OPTIONS_SYNC_BYTES_MAX);

    app_options_t target;
    app_options_init(&target);
    s61_assert(app_options_decode_sync(&target, wire_bytes, wire_bytes_len) == APP_OPTIONS_OK);
    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        s61_assert(app_options_get(&target, index) == app_options_get(&source, index));
    }

    /* Corrupt framing and transactional range rejection. */
    s61_assert(app_options_decode_sync(&target, wire_bytes, 1u) == APP_OPTIONS_ERR_CORRUPT);
    s61_assert(app_options_decode_sync(
        &target, wire_bytes, (uint16_t)(wire_bytes_len - 1u)) == APP_OPTIONS_ERR_CORRUPT);

    uint8_t bad_wire[APP_OPTIONS_SYNC_BYTES_MAX];
    memcpy(bad_wire, wire_bytes, sizeof(bad_wire));
    bad_wire[0] = 0x99u;
    s61_assert(app_options_decode_sync(&target, bad_wire, sizeof(bad_wire)) ==
        APP_OPTIONS_ERR_CORRUPT);

    memcpy(bad_wire, wire_bytes, sizeof(bad_wire));
    bad_wire[APP_OPTIONS_SYNC_HEADER_BYTES + APP_OPTION_SHIFT_KEYS] = 0u;
    bad_wire[APP_OPTIONS_SYNC_HEADER_BYTES + APP_OPTION_REC] = 9u;
    s61_assert(app_options_decode_sync(&target, bad_wire, sizeof(bad_wire)) ==
        APP_OPTIONS_ERR_RANGE);
    s61_assert(app_options_get(&target, APP_OPTION_SHIFT_KEYS) == 2u);

    /* Single-option MSG_SETUP_OPTION_SET codec round-trip and negative checks. */
    uint8_t set_wire[APP_OPTIONS_SET_BYTES_LEN];
    uint16_t set_bytes_len = 0u;
    s61_assert(app_options_encode_set(
        APP_OPTION_IDLE, 3u, set_wire, sizeof(set_wire), &set_bytes_len) == APP_OPTIONS_OK);
    s61_assert(set_bytes_len == APP_OPTIONS_SET_BYTES_LEN);

    uint8_t decoded_index = APP_OPTION_INDEX_NONE;
    s61_assert(app_options_decode_set(&target, set_wire, set_bytes_len, &decoded_index) ==
        APP_OPTIONS_OK);
    s61_assert(decoded_index == APP_OPTION_IDLE);
    s61_assert(app_options_get(&target, APP_OPTION_IDLE) == 3u);

    s61_assert(app_options_decode_set(&target, set_wire, 1u, &decoded_index) ==
        APP_OPTIONS_ERR_CORRUPT);
    s61_assert(app_options_encode_set(
        APP_OPTION_IDLE, 9u, set_wire, sizeof(set_wire), &set_bytes_len) == APP_OPTIONS_ERR_RANGE);
}

static void test_setup_tab_navigation(void)
{
    app_setup_nav_t nav;
    app_setup_nav_init(&nav);
    s61_assert(nav.tab_index == 0u);

    s61_assert(app_setup_nav_select_tab(&nav, APP_SETUP_TAB_COUNT) == APP_OPTIONS_ERR_RANGE);
    s61_assert(app_setup_nav_select_tab(&nav, 1u) == APP_OPTIONS_OK);
    s61_assert(nav.tab_index == 1u);

    app_setup_nav_step_row(&nav, 10);
    s61_assert(nav.row_index_by_tab[1] == app_setup_tab_get(1u)->row_count - 1u);

    app_setup_nav_step_row(&nav, -20);
    s61_assert(nav.row_index_by_tab[1] == 0u);
}

/* Task A: Track (tab 0) and Screens (tab 6) must have 4 distinct real options each, not
 * APP_OPTION_INDEX_NONE placeholders or repeats of one option (docs/controls.md, "Options"). */
static void test_track_and_screens_tabs_have_distinct_options(void)
{
    const app_setup_tab_t *track_tab = app_setup_tab_get(0u);
    s61_assert(strcmp(track_tab->title, "Track") == 0);
    s61_assert(track_tab->row_count == 4u);
    s61_assert(track_tab->option_indices[0] == APP_OPTION_MONITOR);
    s61_assert(track_tab->option_indices[1] == APP_OPTION_RECORD_ARM);
    s61_assert(track_tab->option_indices[2] == APP_OPTION_AUTOMATION);
    s61_assert(track_tab->option_indices[3] == APP_OPTION_RECORD_TO);

    const app_setup_tab_t *screens_tab = app_setup_tab_get(6u);
    s61_assert(strcmp(screens_tab->title, "Screens") == 0);
    s61_assert(screens_tab->row_count == 4u);
    s61_assert(screens_tab->option_indices[0] == APP_OPTION_IDLE);
    s61_assert(screens_tab->option_indices[1] == APP_OPTION_MIXER_PAGE);
    s61_assert(screens_tab->option_indices[2] == APP_OPTION_CLIPS_SCREEN);
    s61_assert(screens_tab->option_indices[3] == APP_OPTION_PROJECTS_AT_START);

    uint8_t seen[APP_SETUP_TAB_OPTIONS_MAX];
    for (uint8_t i = 0u; i < screens_tab->row_count; i++) {
        seen[i] = screens_tab->option_indices[i];
        for (uint8_t j = 0u; j < i; j++) {
            s61_assert(seen[j] != seen[i]);
        }
    }
}

static void test_choice_text_matches_docs(void)
{
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_SPEED, 0u), "Slow") == 0);
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_SPEED, 1u), "Normal") == 0);
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_SPEED, 2u), "Fast") == 0);
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_MIXER_PAGE, 0u), "Mixer page") == 0);
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_MIXER_PAGE, 1u), "Knob page") == 0);
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_RECORD_ARM, 0u), "Off") == 0);
    s61_assert(strcmp(app_options_choice_text(APP_OPTION_PROJECTS_AT_START, 0u), "On") == 0);

    for (uint8_t index = 0u; index < APP_OPTION_COUNT_MAX; index++) {
        const app_option_spec_t *spec = app_options_spec(index);
        for (uint8_t value = spec->value_min; value <= spec->value_max; value++) {
            s61_assert(app_options_choice_text(index, value) != NULL);
        }
        s61_assert(spec->hint_lines[0] != NULL);
    }
}

int main(void)
{
    char dir_template[] = "/tmp/s61_test_options_XXXXXX";
    char *dir_path = mkdtemp(dir_template);
    s61_assert(dir_path != NULL);

    test_defaults_and_specs();
    test_set_and_bounds_rejection();
    test_atomic_save_reload_and_dirty_check(dir_path);
    test_corrupt_and_truncated_file_recovery(dir_path);
    test_save_error_cleans_up_tmp(dir_path);
    test_sync_and_set_binary_codec();
    test_setup_tab_navigation();
    test_track_and_screens_tabs_have_distinct_options();
    test_choice_text_matches_docs();

    s61_assert(rmdir(dir_path) == 0);
    (void)printf("test_app_options: all tests passed\n");
    return 0;
}
