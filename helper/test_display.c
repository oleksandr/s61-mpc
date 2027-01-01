#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "display.h"
#include "meters.h"
#include "s61_assert.h"
#include "screens.h"
#include "wave.h"

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    MOCK_FD = 77,
    MOCK_FRAMES_MAX = 16,
    MOCK_NAMES_MAX = 20,
    MOCK_MAX_ERRORS = 5
};

typedef struct {
    int screen;
    int y0;
    int rows;
    int length;
    unsigned char header[16];
    unsigned char trailer[4];
} captured_frame_t;

typedef struct {
    int open_count;
    int close_count;
    int last_closed_fd;
    int open_fail;
    int transfer_fail_errno;
    int transfer_calls;
    int total_bytes;
    int frame_count;
    double now_val;
    int sleep_count;
    captured_frame_t frames[MOCK_FRAMES_MAX];
    uint16_t fb[SCREEN_H][CANVAS_W];
} mock_display_t;

static mock_display_t g_mock;
static uint32_t g_win_pic[SCREEN_H][CANVAS_W];
static int g_log_count;

void logf_(const char *fmt, ...) {
    (void)fmt;
    g_log_count++;
}

static void mock_reset(mock_display_t *m) {
    s61_assert(m != NULL);
    memset(m, 0, sizeof(*m));
    m->last_closed_fd = -1;
    m->now_val = 1000.0;
}

static void mock_reset_transfer_stats(mock_display_t *m) {
    s61_assert(m != NULL);
    m->transfer_calls = 0;
    m->total_bytes = 0;
    m->frame_count = 0;
    memset(m->frames, 0, sizeof(m->frames));
}

// Validate NI 0x84 0x00 header, decode RGB565 big-endian payload into fb, verify 0x40 0x00 trailer.
static bool decode_ni_frame(
    const unsigned char *buf,
    int len,
    uint16_t fb[SCREEN_H][CANVAS_W],
    captured_frame_t *out)
{
    s61_assert(buf != NULL);
    s61_assert(fb != NULL);
    s61_assert(out != NULL);
    if (len < 28 || buf[0] != 0x84 || buf[1] != 0x00 || buf[2] > 1 || buf[3] != 0x60) {
        return false;
    }
    int x = (buf[8] << 8) | buf[9];
    int y0 = (buf[10] << 8) | buf[11];
    int w = (buf[12] << 8) | buf[13];
    int h = (buf[14] << 8) | buf[15];
    if (x != 0 || w != SCREEN_W || h < 1 || y0 + h > SCREEN_H) return false;

    out->screen = buf[2];
    out->y0 = y0;
    out->rows = h;
    out->length = len;
    memcpy(out->header, buf, 16);
    memcpy(out->trailer, buf + len - 4, 4);

    int at = 0;
    int pairs = (w * h) / 2;
    int i = 16;
    while (i + 4 <= len) {
        int code = buf[i];
        int count = (buf[i + 1] << 16) | (buf[i + 2] << 8) | buf[i + 3];
        i += 4;
        if (code == 0x40) return i == len && count == 0 && at == pairs;
        if (code == 3) continue;
        if (code > 2 || at + count > pairs) return false;
        for (int k = 0; k < count && code != 2; k++) {
            const unsigned char *pair = buf + i + (code == 0 ? 4 * k : 0);
            if (pair + 4 > buf + len) return false;
            int row = y0 + ((at + k) * 2) / w;
            int col = buf[2] * SCREEN_W + ((at + k) * 2) % w;
            fb[row][col + 0] = (uint16_t)((pair[0] << 8) | pair[1]);
            fb[row][col + 1] = (uint16_t)((pair[2] << 8) | pair[3]);
        }
        at += count;
        i += (code == 0) ? (4 * count) : (code == 1 ? 4 : 0);
    }
    return false;
}

static int mock_open_screens(void *ctx) {
    s61_assert(ctx != NULL);
    mock_display_t *m = (mock_display_t *)ctx;
    m->open_count++;
    if (m->open_fail) return -1;
    screens_model("S61");
    return MOCK_FD;
}

static void mock_close_screens(void *ctx, int fd) {
    s61_assert(ctx != NULL);
    s61_assert(fd >= 0);
    mock_display_t *m = (mock_display_t *)ctx;
    m->close_count++;
    m->last_closed_fd = fd;
}

static int mock_transfer(void *ctx, int fd, const unsigned char *data, int length) {
    s61_assert(ctx != NULL);
    s61_assert(fd == MOCK_FD);
    s61_assert(data != NULL);
    s61_assert(length > 0);
    mock_display_t *m = (mock_display_t *)ctx;
    m->transfer_calls++;
    if (m->transfer_fail_errno != 0) return m->transfer_fail_errno;
    m->total_bytes += length;
    captured_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    bool ok = decode_ni_frame(data, length, m->fb, &frame);
    s61_assert(ok);
    if (m->frame_count < MOCK_FRAMES_MAX) {
        m->frames[m->frame_count++] = frame;
    }
    return 0;
}

static double mock_now_ms(void *ctx) {
    s61_assert(ctx != NULL);
    mock_display_t *m = (mock_display_t *)ctx;
    m->now_val += 5.0;
    return m->now_val;
}

static void mock_sleep_ms(void *ctx, double ms) {
    s61_assert(ctx != NULL);
    (void)ms;
    mock_display_t *m = (mock_display_t *)ctx;
    m->sleep_count++;
}

static void setup_mock_display(void) {
    display_reset_state();
    mock_reset(&g_mock);
    static const display_usb_ops_t ops = {
        .open_screens = mock_open_screens,
        .close_screens = mock_close_screens,
        .transfer = mock_transfer,
        .now_ms = mock_now_ms,
        .sleep_ms = mock_sleep_ms
    };
    display_set_usb_ops(&ops, &g_mock);
}

static void set_str(unsigned slot, const char *s) {
    s61_assert(s != NULL);
    display_set(slot, s, (unsigned)strlen(s));
}

static void test_slot_updates_bounds_and_dirty_tracking(void) {
    setup_mock_display();
    display_connect();
    set_str(S_PAGE, "qlinks");
    set_str(S_NAME, "Bass");
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.transfer_calls == 2);
    s61_assert(g_mock.total_bytes > 0);

    // Redundant set with identical text does not mark dirty.
    mock_reset_transfer_stats(&g_mock);
    set_str(S_NAME, "Bass");
    s61_assert(display_flush_once() == 0);
    s61_assert(g_mock.transfer_calls == 0);
    s61_assert(g_mock.total_bytes == 0);

    // Invalid slot >= SLOT_COUNT is safely ignored.
    display_set(SLOT_COUNT, "bad", 3);
    display_set(SLOT_COUNT + 50, "bad", 3);
    s61_assert(display_flush_once() == 0);

    // Protected slots (levels, copy, song parts) are ignored by display_set.
    set_str(S_LEVEL, "10 20");
    set_str(S_OUT_LEVEL, "30 40");
    set_str(S_COPY, "1");
    set_str(S_SONG_PARTS, "ffff");
    set_str(S_SONG_PARTS + 7, "aaaa");
    s61_assert(display_flush_once() == 0);

    // Oversized text (>= SLOT_SIZE) is safely clamped to SLOT_SIZE - 1.
    char long_text[96];
    memset(long_text, 'X', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = '\0';
    display_set(S_NAME, long_text, (unsigned)(sizeof(long_text) - 1));
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.transfer_calls >= 1);

    // Changing S_WINDOW bumps window number; clearing S_WINDOW triggers wave clear.
    set_str(S_PAGE, "popup");
    set_str(S_WINDOW, "WinA");
    unsigned w1 = display_window();
    s61_assert(w1 > 0);
    set_str(S_WINDOW, "WinB");
    unsigned w2 = display_window();
    s61_assert(w2 > w1);
    set_str(S_WINDOW, "");
    s61_assert(display_window() == 0);

    display_disconnect();
    s61_assert(g_mock.close_count == 1);
}

static void setup_mixer_slots(void) {
    set_str(S_PAGE, "mixer");
    set_str(S_METERS, "mixer");
    set_str(S_FIRST_TRACK, "1");
    set_str(S_TRACK_NAME + 0, "Kick");
    set_str(S_TRACK_COLOR + 0, "ff2200");
    set_str(S_TRACK_FLAGS + 0, "ca");
    set_str(S_TRACK_NAME + 1, "Snare");
    set_str(S_TRACK_COLOR + 1, "00aa55");
    set_str(S_TRACK_FLAGS + 1, "m");
}

static void test_mixer_view_levels_and_stale_drop(void) {
    setup_mock_display();
    struct mixer_view view;

    // Disconnected => display_mixer returns 0.
    setup_mixer_slots();
    s61_assert(display_mixer(&view) == 0);

    display_connect();
    s61_assert(display_mixer(&view) == 1);
    s61_assert(strcmp(view.source, "mixer") == 0);
    s61_assert(view.first == 1);
    s61_assert(view.current == 0);
    s61_assert(view.track[0].used == 1);
    s61_assert(view.track[0].color == 0xff2200U);
    s61_assert(view.track[0].place == meters_place('T', 1));
    s61_assert(view.track[1].used == 1);
    s61_assert(view.track[1].place == meters_place('T', 2));
    s61_assert(view.track[2].used == 0);

    // Flush baseline mixer screen, then send matching levels.
    s61_assert(display_flush_once() == 1);
    mock_reset_transfer_stats(&g_mock);

    const int levels[9][2] = {
        {60, 75}, {-1, -1}, {-1, -1}, {-1, -1},
        {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
        {80, 82}
    };
    display_levels(&view, levels);
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.transfer_calls >= 1);

    // Stale view: change first track, then submit levels using old view -> must be dropped.
    set_str(S_FIRST_TRACK, "9");
    s61_assert(display_flush_once() == 1);
    mock_reset_transfer_stats(&g_mock);
    const int stale_levels[9][2] = {
        {90, 90}, {-1, -1}, {-1, -1}, {-1, -1},
        {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
        {80, 82}
    };
    display_levels(&view, stale_levels);
    s61_assert(display_flush_once() == 0);
    s61_assert(g_mock.transfer_calls == 0);

    // Master/return places when S_FIRST_TRACK == "0".
    set_str(S_FIRST_TRACK, "0");
    set_str(S_TRACK_FLAGS + 0, "R2");
    set_str(S_TRACK_FLAGS + 1, "B1c");
    s61_assert(display_mixer(&view) == 1);
    s61_assert(view.track[0].place == meters_place('R', 2));
    s61_assert(view.track[1].place == meters_place('B', 1));
    s61_assert(view.current == 1);

    // Arrange meters only active on arrange page.
    set_str(S_METERS, "arrange");
    s61_assert(display_mixer(&view) == 0);
    set_str(S_PAGE, "arrange");
    s61_assert(display_mixer(&view) == 1);
    s61_assert(strcmp(view.source, "arrange") == 0);

    display_disconnect();
}

static void fill_win_rows(int from, int to, int x0, int x1, uint32_t rgb) {
    s61_assert(from >= 0 && to <= SCREEN_H);
    s61_assert(x0 >= 0 && x1 <= CANVAS_W);
    for (int y = from; y < to; y++) {
        for (int x = x0; x < x1; x++) {
            g_win_pic[y][x] = rgb;
        }
    }
}

static void test_window_copy_plugin_and_dirty_row_merging(void) {
    setup_mock_display();
    memset(g_win_pic, 0, sizeof(g_win_pic));
    display_connect();

    // Plugin page queries: mode 1, mode 2 (focus), negative MPC page, and pointer.
    int ptr[2] = {0, 0};
    set_str(S_PAGE, "qlinks");
    s61_assert(display_plugin(ptr) == 0);
    s61_assert(ptr[0] == -1 && ptr[1] == -1);

    set_str(S_PAGE, "plugin");
    set_str(S_POINTER, "120 340");
    s61_assert(display_plugin(ptr) == 1);
    s61_assert(ptr[0] == 120 && ptr[1] == 340);

    set_str(S_FOCUS, "3");
    s61_assert(display_plugin(ptr) == 2);

    set_str(S_PAGES, "4");
    s61_assert(display_plugin(ptr) == -4);
    set_str(S_PAGES, "");
    set_str(S_FOCUS, "");

    // Popup window copy lifecycle and display_window_is / display_copies.
    set_str(S_PAGE, "popup");
    set_str(S_WINDOW, "Pad Perform");
    s61_assert(display_window_is("Pad Perform") == 1);
    s61_assert(display_window_is("Other") == 0);
    unsigned w_before = display_window();
    s61_assert(w_before > 0);
    display_copies(1);
    unsigned w = display_window();
    s61_assert(w > w_before);

    // Dirty-row merging: two disjoint ranges [40, 50) and [10, 20) merged before one flush.
    fill_win_rows(40, 50, 20, 60, 0x00FF00U);   /* RGB565 0x07E0 */
    display_copy(w, 40, 50, g_win_pic);
    fill_win_rows(10, 20, 20, 60, 0xFF0000U);   /* RGB565 0xF800 */
    display_copy(w, 10, 20, g_win_pic);
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.fb[WINDOW_Y + 15][30] == 0xF800U);
    s61_assert(g_mock.fb[WINDOW_Y + 45][30] == 0x07E0U);

    // Stale window copy is dropped.
    mock_reset_transfer_stats(&g_mock);
    fill_win_rows(10, 20, 20, 60, 0x0000FFU);
    display_copy(0, 10, 20, g_win_pic);
    display_copy(w - 1, 10, 20, g_win_pic);
    s61_assert(display_flush_once() == 0);
    s61_assert(g_mock.transfer_calls == 0);
    s61_assert(g_mock.fb[WINDOW_Y + 15][30] == 0xF800U);

    // NULL picture clears copy state.
    display_copy(w, 0, 0, NULL);
    s61_assert(display_flush_once() == 1);
    display_disconnect();
}

static void test_waveform_lifecycle(void) {
    setup_mock_display();
    display_connect();

    // Waveform queries for all 4 kinds + non-sound rejection.
    int layer = -1;
    set_str(S_PAGE, "qlinks");
    s61_assert(display_wave_wanted(&layer) == 0);

    set_str(S_PAGE, "sound");
    set_str(S_SHAPE, "wave");
    set_str(S_WINDOW, "curve 5 2");
    s61_assert(display_wave_wanted(&layer) == WAVE_OSCILLATOR && layer == 2);
    set_str(S_WINDOW, "mono 5 3");
    s61_assert(display_wave_wanted(&layer) == WAVE_MONO && layer == 3);
    set_str(S_WINDOW, "stereo 5 4");
    s61_assert(display_wave_wanted(&layer) == WAVE_STEREO && layer == 4);
    set_str(S_WINDOW, "wave 5 1");
    s61_assert(display_wave_wanted(&layer) == WAVE_SAMPLE && layer == 1);

    unsigned win = display_window();
    s61_assert(win > 0);
    struct wave w;
    memset(&w, 0, sizeof(w));
    for (int i = 0; i < WAVE_COLUMNS; i++) {
        w.up[i] = 500;
        w.down[i] = 500;
    }
    w.start = 10;
    w.end = 400;
    w.loop = 100;
    w.head = 200;
    display_wave(win, &w);
    s61_assert(display_flush_once() == 1);

    // Stale wave dropped; NULL wave clears.
    mock_reset_transfer_stats(&g_mock);
    display_wave(win + 99, &w);
    s61_assert(display_flush_once() == 0);
    display_wave(win, NULL);
    s61_assert(display_flush_once() == 1);

    display_disconnect();
}

static void test_parts_and_sequence_names(void) {
    setup_mock_display();
    display_connect();

    // Timeline parts on arrange page + stale drop.
    set_str(S_PAGE, "arrange");
    set_str(S_METERS, "arrange");
    set_str(S_FIRST_TRACK, "1");
    set_str(S_TRACK_NAME + 0, "Drums");
    struct mixer_view view;
    s61_assert(display_mixer(&view) == 1);
    s61_assert(display_flush_once() == 1);
    mock_reset_transfer_stats(&g_mock);
    display_parts(&view, 0, "ffff0000ffff0000ffff0000ffff0000ffff0000");
    s61_assert(display_flush_once() == 1);
    set_str(S_FIRST_TRACK, "9");
    s61_assert(display_flush_once() == 1);
    mock_reset_transfer_stats(&g_mock);
    display_parts(&view, 0, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    s61_assert(display_flush_once() == 0);

    // Sequence name queue capacity, overflow protection, forget, and drain.
    s61_assert(display_sequences() == -1);
    set_str(S_METERS, "sequences 7");
    s61_assert(display_sequences() == 7);
    s61_assert(display_names_free() == MOCK_NAMES_MAX);

    static struct name_picture np;
    memset(&np, 0, sizeof(np));
    np.w = 64;
    for (int i = 0; i < MOCK_NAMES_MAX + 3; i++) {
        display_name(i, &np);
    }
    s61_assert(display_names_free() == 0);
    display_forget_names();
    s61_assert(display_names_free() == MOCK_NAMES_MAX);

    display_name(0, &np);
    s61_assert(display_names_free() == MOCK_NAMES_MAX - 1);
    s61_assert(display_flush_once() == 1);
    s61_assert(display_names_free() == MOCK_NAMES_MAX);

    display_disconnect();
}

static void test_usb_framing_and_delta_rect_flushing(void) {
    setup_mock_display();
    memset(g_win_pic, 0, sizeof(g_win_pic));
    display_connect();
    display_copies(1);
    set_str(S_PAGE, "popup");
    set_str(S_WINDOW, "FrameCheck");
    unsigned w = display_window();
    s61_assert(w > 0);
    fill_win_rows(0, WINDOW_ROWS, 0, CANVAS_W, 0x101010U);
    display_copy(w, 0, WINDOW_ROWS, g_win_pic);

    // Initial full flush: both screens transferred with valid 0x84 0x00 header & 0x40 0x00 trailer.
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.open_count == 1);
    s61_assert(g_mock.frame_count == 2);
    for (int s = 0; s < 2; s++) {
        const captured_frame_t *f = &g_mock.frames[s];
        s61_assert(f->screen == s);
        s61_assert(f->header[0] == 0x84 && f->header[1] == 0x00);
        s61_assert(f->header[2] == (unsigned char)s && f->header[3] == 0x60);
        s61_assert(f->y0 == 0 && f->rows == SCREEN_H);
        s61_assert(f->trailer[0] == 0x40 && f->trailer[1] == 0x00);
        s61_assert(f->trailer[2] == 0x00 && f->trailer[3] == 0x00);
    }
    int full_bytes = g_mock.total_bytes;
    s61_assert(full_bytes > 0);

    // Idle flush sends zero bytes; invisible slot change also sends zero bytes.
    mock_reset_transfer_stats(&g_mock);
    s61_assert(display_flush_once() == 0);
    s61_assert(g_mock.total_bytes == 0);
    set_str(S_SWING, "55");
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.transfer_calls == 0);
    s61_assert(g_mock.total_bytes == 0);

    // Partial dirty-rect update: 2 rows on screen 0 only, bright blue 0x0000FF (RGB565 0x001F).
    fill_win_rows(12, 14, 100, 140, 0x0000FFU);
    display_copy(w, 12, 14, g_win_pic);
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.frame_count == 1);
    s61_assert(g_mock.frames[0].screen == 0);
    s61_assert(g_mock.frames[0].y0 == WINDOW_Y + 12);
    s61_assert(g_mock.frames[0].rows == 2);
    s61_assert(g_mock.total_bytes > 0 && g_mock.total_bytes < full_bytes);
    s61_assert(g_mock.fb[WINDOW_Y + 12][120] == 0x001FU);
    s61_assert(g_mock.fb[WINDOW_Y + 13][120] == 0x001FU);
    s61_assert(g_mock.fb[WINDOW_Y + 11][120] != 0x001FU);

    display_disconnect();
}

static void test_max_errors_backoff_and_reconnect_recovery(void) {
    setup_mock_display();
    display_connect();
    setup_mixer_slots();
    struct mixer_view view;
    s61_assert(display_mixer(&view) == 1);

    // Inject transfer EIO for MAX_ERRORS consecutive attempts.
    g_mock.transfer_fail_errno = EIO;
    for (int i = 0; i < MOCK_MAX_ERRORS; i++) {
        int rc = display_flush_once();
        s61_assert(rc == -EIO);
        s61_assert(g_mock.close_count == i + 1);
    }

    // After MAX_ERRORS, gave_up is active: further flushes do nothing and mixer/window report off.
    int opens_at_giveup = g_mock.open_count;
    int xfers_at_giveup = g_mock.transfer_calls;
    s61_assert(display_mixer(&view) == 0);
    s61_assert(display_flush_once() == 0);
    s61_assert(g_mock.open_count == opens_at_giveup);
    s61_assert(g_mock.transfer_calls == xfers_at_giveup);

    // Disconnect + reconnect clears gave_up and recovers full transfer.
    display_disconnect();
    g_mock.transfer_fail_errno = 0;
    mock_reset_transfer_stats(&g_mock);
    display_connect();
    s61_assert(display_mixer(&view) == 1);
    s61_assert(display_flush_once() == 1);
    s61_assert(g_mock.frame_count == 2);
    s61_assert(g_mock.frames[0].rows == SCREEN_H);
    s61_assert(g_mock.frames[1].rows == SCREEN_H);

    // Also verify open_screens failure (ENODEV) backoff.
    display_disconnect();
    display_connect();
    g_mock.open_fail = 1;
    for (int i = 0; i < MOCK_MAX_ERRORS; i++) {
        s61_assert(display_flush_once() == -ENODEV);
    }
    s61_assert(display_flush_once() == 0);
    display_disconnect();
}

int main(void) {
    test_slot_updates_bounds_and_dirty_tracking();
    test_mixer_view_levels_and_stale_drop();
    test_window_copy_plugin_and_dirty_row_merging();
    test_waveform_lifecycle();
    test_parts_and_sequence_names();
    test_usb_framing_and_delta_rect_flushing();
    test_max_errors_backoff_and_reconnect_recovery();
    printf("OK   test_display (7 suites passed)\n");
    return 0;
}
