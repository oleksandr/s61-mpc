// Tests levels.c on a PC: which of the MPC's meters goes to which of the S61's tracks, and how the
// thread borrows the display buffers of an app. It draws the MPC's pages itself, and a process of its
// own stands for the app. Run helper/test.sh.
#define LEVELS_TEST
#define EFFECTS_FOLDER "/tmp"
// levels.c calls syscall(SYS_pidfd_open/SYS_pidfd_getfd/SYS_gettid) with no __linux__ guard
// (unlike the same syscall(SYS_gettid) pattern in display.c). macOS's SDK marks syscall()
// deprecated, which the TigerStyle harness's -Werror turns into a build failure on macOS only;
// glibc raises no such warning. window.c, meters.c, and scale.c also each declare a local
// `columns` or `root` that shadows a same-named static in one of the others once all five are
// concatenated into this one translation unit (this white-box test's unity-build style).
// Both are harmless naming/platform artifacts of that style, silenced here in the test file
// rather than in the five production files, which are out of scope for this test registration.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#pragma GCC diagnostic ignored "-Wshadow"
#include "levels.c"
#include "meters.c"
#include "window.c"
#include "wave.c"
#include "scale.c"
#pragma GCC diagnostic pop

#include <signal.h>
#include <stdarg.h>
#include <sys/prctl.h>
#include <sys/wait.h>

static uint32_t page[800][1280];
static struct mixer_view view;
static int failures;

void logf_(const char *fmt, ...) { (void)fmt; }

// What the thread sees of the display, and what it sent last.
static volatile int wanted, sent[9], lowest;
static int app;
static int find_mpc(void) { return app; }
int display_mixer(struct mixer_view *v) { *v = view; return wanted; }
void display_levels(const struct mixer_view *v, const int levels[9][2]) {
    (void)v;
    for (int i = 0; i < 9; i++) sent[i] = levels[i][0];
    if (sent[0] < lowest) lowest = sent[0];
}

// The same for the copy of the MPC's window.
static volatile unsigned window_number;
static volatile int copies_made, copy_missing, copy_rows, no_copies = 1;
static uint32_t s61[COPY_ROWS][CANVAS_W];
static volatile int plugin_page, pointer_x = -1, pointer_y;
static int said = -1;
void effects_say(int value) { said = value; }
static char scale_seen[40];
static int scales_seen, pad_perform;
void effects_scale_seen(const char *scale_root, const char *name) { snprintf(scale_seen, sizeof scale_seen, "%s %s", scale_root, name), scales_seen++; }
int display_window_is(const char *name) { return pad_perform && strcmp(name, "Pad Perform") == 0; }
int display_plugin(int pointer[2]) {
    pointer[0] = pointer_x, pointer[1] = pointer_y;
    return plugin_page;
}
unsigned display_window(void) { return window_number; }
static volatile int sequences_wanted = -1, names_seen;
int display_sequences(void) { return sequences_wanted; }
int display_names_free(void) { return 3; }
void display_forget_names(void) { names_seen = 0; }
void display_name(int which, const struct name_picture *name) { names_seen += which >= 0 && name->w > 0; }
void display_copies(int possible) { no_copies = !possible; }
void display_copy(unsigned number, int from, int to, uint32_t picture[SCREEN_H][CANVAS_W]) {
    if (number != window_number) return;
    copy_missing = picture == NULL;
    if (!picture) return;
    memcpy(s61[from], picture[from], (size_t)(to - from) * sizeof s61[0]);
    copy_rows = to - from;
    copies_made++;
}

// And for the waveform of a drum pad.
static volatile int wave_kind, wave_layer = 1, waves_made, wave_missing;
static struct wave last_wave;
int display_wave_wanted(int *layer) { *layer = wave_layer; return wave_kind; }
void display_wave(unsigned number, const struct wave *w) {
    if (number != window_number) return;
    wave_missing = w == NULL;
    if (w) last_wave = *w, waves_made++;
}

static char parts[8][LANE_CELLS / 4 + 1];
void display_parts(const struct mixer_view *v, int track, const char *text) {
    (void)v;
    snprintf(parts[track], sizeof parts[track], "%s", text);
}

static void expect(const char *name, int ok) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", name);
    failures += !ok;
}

static void fill(int x, int y, int w, int h, uint32_t color) {
    for (int row = y; row < y + h; row++)
        for (int i = x; i < x + w; i++) page[row][i] = color;
}

static int shifted;                          // the strips stand this far to the right
static uint32_t color_of(int track) { return 0x900000u + (uint32_t)(track * 37 % 200) * 256 + (uint32_t)(track * 91 % 256); }

static void draw_number(int x, int y, int number, uint32_t ink, uint32_t behind) {
    char text[8];
    snprintf(text, sizeof text, "%d", number);
    for (int i = 0; text[i]; i++)
        for (int row = 0; row < DIGIT_H; row++)
            for (int k = 0; k < 10 + (text[i] == '4'); k++) {
                uint32_t c = 0;
                int part = digits[text[i] - '0'][row][k] - '0';
                for (int shift = 0; shift < 24; shift += 8)
                    c |= ((ink >> shift & 255) * (uint32_t)part + (behind >> shift & 255) * (uint32_t)(9 - part)) / 9 << shift;
                page[y + row][x + i * 11 + k] = c;
            }
}

// The Track Mixer from track `first` on, `count` tracks. A track's level is 100 + 3 * its number.
static void draw_mixer(int first, int count, int current) {
    fill(0, 0, 1280, 736, 0x171717);
    fill(0, 736, 1280, 64, 0);
    fill(16, 739, 181, 6, 0xD31145);
    for (int t = 1; t < 5; t++) fill(16 + 213 * t, 739, 181, 6, 0x242428);
    for (int s = 0; s < 8 && s < count; s++) {
        int x = 3 + 159 * s + shifted, track = first + s;
        uint32_t color = color_of(track), face = track == current ? color : 0x1E1D1E;
        fill(x, 0, 157, 736, 0x1E1D1E);
        fill(x, 0, 157, 5, color);
        fill(x, 7, 157, 95, face);
        fill(x + 157, 0, 2, 736, 0);
        draw_number(x + 32, NUMBER_Y, track, track == current ? 0xFFFFFF : color, face);
        fill(x + 45, BOTTOM_ROW - 100 - 3 * track, 33, 100 + 3 * track, color);
        fill(x + 80, BOTTOM_ROW - 3, 33, 3, color);
    }
}

// What stands before the number of a submix (B), a return (R) or an output (O).
static void draw_icon(int s, char kind, uint32_t ink) {
    int x = 3 + 159 * s + shifted + 11;
    if (kind == 'O') {
        fill(x + 6, 19, 2, 3, ink);
        for (int k = 0; k < 3; k++) fill(x + 6 * k, 21, 2, 3, ink);
        fill(x, 23, 14, 4, ink);
        fill(x + 1, 29, 12, 3, ink);
        return;
    }
    fill(x, 18, 14, 2, ink);
    fill(x + 12, 20, 2, 5, ink);
    if (kind == 'B') {
        fill(x, 20, 2, 5, ink);
        fill(x, 23, 14, 2, ink);
        fill(x + 6, 25, 2, 7, ink);
        fill(x + 3, 28, 8, 2, ink);
    } else {
        fill(x + 12, 25, 2, 7, ink);
        for (int k = 0; k < 6; k++) fill(x, 24 + k, 7 - k, 1, ink);
        fill(x + 4, 28, 3, 1, ink);
        fill(x + 6, 30, 8, 2, ink);
    }
}

// The masters in the order in which the mixer has them: 0-7 = submixes, 8-11 = returns, 12-27 = outputs.
static char kind_at(int master) { return master < 8 ? 'B' : master < 12 ? 'R' : 'O'; }
static int number_at(int master) { return master < 8 ? master + 1 : master < 12 ? master - 7 : master - 11; }
static uint32_t master_color(int master) { return master < 8 ? 0xFF6619 : master < 12 ? 0xE4DE1E : 0xA2A9AD; }

// The mixer with `tracks` tracks from `first` on and then the masters from `master` on. A master's level is
// 60 + 9 * its place.
static void draw_masters(int first, int tracks, int master, int current) {
    draw_mixer(first, tracks, 0);
    for (int s = tracks; s < 8 && master < 28; s++, master++) {
        int x = 3 + 159 * s + shifted;
        uint32_t color = master_color(master), face = master == current ? color : 0x1E1D1E, ink = master == current ? 0 : color;
        fill(x, 0, 157 - (s == 7 ? shifted : 0), 736, 0x1E1D1E);
        fill(x, 0, 157 - (s == 7 ? shifted : 0), 5, color);
        fill(x, 7, 157 - (s == 7 ? shifted : 0), 95, face);
        if (s < 7) fill(x + 157, 0, 2, 736, 0);
        draw_icon(s, kind_at(master), ink);
        draw_number(x + 32, NUMBER_Y, number_at(master), ink, face);
        fill(x + 45, BOTTOM_ROW - 60 - 9 * master, 33, 60 + 9 * master, color);
        fill(x + 80, BOTTOM_ROW - 3, 33, 3, color);
    }
}

static void draw_main(uint32_t color, int left, int right) {
    fill(0, 0, 1280, 800, 0x171717);
    fill(120, 118, 64, 612, 0x242428);
    fill(188, 118, 64, 612, 0x242428);
    fill(120, 118, 64, 5, color);
    fill(188, 118, 64, 5, 0xA2A9AD);
    fill(134, 730 - left, 34, left, color);
    fill(202, 730 - right, 34, right, 0xA2A9AD);
}

// The same page with wide strips. The right one shows the main output, or a return.
static void draw_main_wide(uint32_t color, int left, int right, int with_return) {
    uint32_t other = with_return ? 0xECEC24 : 0xA2A9AD;
    fill(0, 0, 1280, 800, 0x171717);
    fill(120, 118, 268, 612, 0x242428);
    fill(392, 118, 268, 612, 0x242428);
    fill(120, 118, 268, 5, color);
    fill(392, 118, 268, 5, other);
    fill(141, 674 - left, 22, left, color);
    fill(413, 674 - right, 22, right, other);
    if (with_return) {
        fill(412, 148, 14, 2, other);
        fill(424, 148, 2, 14, other);
    }
}

// The Arrange screen with a lane of h rows for each track, and a note in cell 3 * track + 1.
static void draw_arrange(int count, int h) {
    fill(0, 0, 1280, 800, 0x171717);
    fill(5, 104, 80, 1, 0xD31145);
    fill(119, 108, 11, 630, 0);
    for (int x = 131; x < 1272; x++) fill(x, 230, 1, 507, x % 71 == 60 ? 0x757577 : x % 71 % 9 == 0 ? 0x141414 : 0x292929);
    for (int track = 1; track <= count; track++) {
        int y = 230 + (track - 1) * (h + 1);
        if (y + h > 736) break;
        fill(0, y, 118, h, 0x242428);
        fill(0, y, 7, h, color_of(track));
        fill(0, y + h, 118, 1, 0);
        fill(131 + (3 * track + 1) * 1141 / 160 + 1, y + h / 2, 5, 3, color_of(track));
    }
    fill(700, 230, 1, 507, 0xFFFFFF);
    fill(0, 738, 1280, 62, 0);
    fill(12, 748, 828, 43, 0x171717);
}

static int part_at(int track, int cell) {
    const char *digit = parts[track] + cell / 4;
    return strlen(parts[track]) == LANE_CELLS / 4 && strtol((char[2]){*digit, 0}, NULL, 16) >> (3 - cell % 4) & 1;
}

static void show(int first, int count) {
    memset(&view, 0, sizeof view);
    view.first = first;
    view.current = -1;
    for (int i = 0; i < 8 && i < count; i++) {
        view.track[i].used = 1;
        view.track[i].color = color_of(first + i);
        view.track[i].place = first + i;
    }
}

// A page of the S61 with eight masters, or fewer.
static void show_masters(const int masters[8]) {
    memset(&view, 0, sizeof view);
    view.current = -1;
    for (int i = 0; i < 8; i++) {
        if (masters[i] < 0) continue;
        view.track[i].used = 1;
        view.track[i].color = master_color(masters[i]);
        view.track[i].place = meters_place(kind_at(masters[i]), number_at(masters[i]));
    }
}

static int levels[9][2];
static int read_page(int main_page) {
    struct picture p;
    for (int i = 0; i < 9; i++) levels[i][0] = levels[i][1] = -1;
    if (!find_picture(main_page, &p)) return 0;
    read_levels(&p, &view, main_page, levels);
    return 1;
}

// ---- the app: buffer 0 is upright and 1 is turned, as on Gen 1
static struct { volatile int busy, fresh, quiet, wiping; uint32_t page[800][1280]; volatile uint32_t *map[2]; } *shared;
static void run_app(void) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    int file[2] = {-1, -1};
    int small = memfd_create("fakedrm", 0);          // a cursor, say
    if (ftruncate(small, 4096) != 0) _exit(1);
    for (;;) {
        while (!shared->busy) {
            usleep(200);
            // Clear the first bar (1) or the line that tells the page (2) and draw it again, a hundred times a second.
            int from = shared->wiping == 1 ? 100 : 739, to = shared->wiping == 1 ? BOTTOM_ROW : 745;
            for (int part = 0; part < 2 && shared->wiping; part++) {
                for (int y = from; y < to; y++)
                    for (int x = 48; x < 160; x++) shared->map[0][y * 1280 + x] = part ? shared->page[y][x] : 0x171717;
                usleep(part ? 7000 : 2500);
            }
        }
        for (int i = 0; i < 2 && (shared->fresh == 1 || shared->fresh == 3); i++) {
            static int again[2];                     // the app has each open twice
            if (file[i] >= 0) {
                munmap((void *)shared->map[i], PICTURE_BYTES);
                close(file[i]);
                close(again[i]);
            }
            file[i] = memfd_create("fakedrm", 0);
            if (ftruncate(file[i], (off_t)PICTURE_BYTES) != 0) _exit(1);
            again[i] = dup(file[i]);
            shared->map[i] = mmap(NULL, PICTURE_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, file[i], 0);
        }
        if (shared->fresh == 2 && ftruncate(file[0], 0) != 0) _exit(1);    // memory that goes away
        if (shared->fresh == 4) {            // one more buffer, a turned one that has the page
            int more = memfd_create("fakedrm", 0);
            if (ftruncate(more, (off_t)PICTURE_BYTES) != 0) _exit(1);
            shared->map[1] = mmap(NULL, PICTURE_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, more, 0);
        }
        for (int y = 0; y < 800 && shared->fresh != 2 && shared->fresh != 3; y++)
            for (int x = 0; x < 1280; x++) {
                if (shared->quiet != 2) shared->map[0][y * 1280 + x] = shared->page[y][x];
                if (shared->quiet != 1) shared->map[1][(1279 - x) * 800 + y] = shared->page[y][x];
            }
        shared->busy = 0;
    }
}

static void start_app(void) {
    app = fork();
    if (app == 0) run_app();
}

// Show the page that was drawn. fresh: 1 = in new buffers, 2 = not at all, the memory goes away.
// 3 = as 1, but the app keeps showing nothing in them. quiet: 1 = the turned buffer stays as it was, 2 = the upright one does.
static void show_page(int fresh, int quiet) {
    memcpy(shared->page, page, sizeof page);
    shared->fresh = fresh;
    shared->quiet = quiet;
    shared->busy = 1;
    while (shared->busy) usleep(200);
}

static int borrowed_maps(int *writable) {
    FILE *f = fopen("/proc/self/maps", "r");
    char line[400];
    int n = 0;
    *writable = 0;
    while (f && fgets(line, sizeof line, f))
        if (strstr(line, "fakedrm")) {
            n++;
            *writable += strstr(line, "rw") != NULL;
        }
    if (f) fclose(f);
    return n;
}

static void on_fault(int s) {
    levels_fault();
    _exit(100 + s);
}

static int open_files(void) {
    DIR *d = opendir("/proc/self/fd");
    int n = 0;
    while (d && readdir(d)) n++;
    if (d) closedir(d);
    return n;
}

static int level_of(int track) { return ((100 + 3 * track) * METER_H + METER_FULL / 2) / METER_FULL; }

// All tracks in one color, so that only the numbers tell them apart.
static void draw_plain_mixer(int first) {
    draw_mixer(first, 8, 0);
    for (int s = 0; s < 8; s++) {
        int x = 3 + 159 * s;
        fill(x, 0, 157, 5, 0x00AAFF);
        fill(x + 45, BOTTOM_ROW - 100 - 3 * (first + s), 33, 100 + 3 * (first + s), 0x00AAFF);
    }
}

// ---- windows, drawn as the MPC draws them
static struct window seen;

static void draw_behind(void) {
    for (int y = 0; y < 800; y++)
        for (int x = 0; x < 1280; x++) page[y][x] = (uint32_t)((x / 7 + y / 5) % 9 + 3) * 0x010101;
}
static void draw_window(int left, int top, int right, int bottom) {
    fill(left, top, right - left + 1, bottom - top + 1, EDGE);
    fill(left + 1, top + 1, right - left - 1, bottom - top - 1, 0x242428);
    fill(left + 1, top + 1, right - left - 1, HEADER_H, TITLE_BACK);
    for (int i = 0; i < 9; i++) fill(left + 30 + 14 * i, top + 26, 9, 18, 0xFFFFFF);
    fill(right - 50, top + 25, 20, 20, 0xFFFFFF);
}
// The root and the scale of Pad Perform.
static void draw_scale(char letter, char sign, const char *name, int marked) {
    uint32_t back = marked ? 0x2D2D2D : 0x181818;
    fill(61, 346, 114, 54, back);
    fill(177, 346, 230, 54, 0x181818);
    for (int y = 0; letter && y < LETTER_ROWS; y++)
        for (int x = 0; x < LETTER_COLUMNS; x++) if (letter_shapes[letter - 'A'][y] >> x & 1) page[LETTER_Y + y][LETTER_X + x] = 0xFFFFFF;
    if (sign == 'b') fill(86, 363, 3, 21, 0xFFFFFF), fill(89, 370, 9, 3, 0xFFFFFF), fill(89, 381, 9, 3, 0xFFFFFF);
    if (sign == '#') fill(86, 369, 15, 3, 0xFFFFFF), fill(86, 376, 15, 3, 0xFFFFFF), fill(90, 363, 2, 21, 0xFFFFFF), fill(96, 363, 2, 21, 0xFFFFFF);
    for (size_t i = 0; i < sizeof scale_shapes / sizeof scale_shapes[0]; i++)
        for (int x = 0; strcmp(name, scale_shapes[i].name) == 0 && scale_shapes[i].columns[x]; x++) fill(NAME_X + x, 362, 1, scale_shapes[i].columns[x] - 'A', 0xFFFFFF);
    fill(150, 368, 10, 5, marked ? 0xFFFFFF : 0x404040);         // the arrow that opens a list
}
static void check_scales(void) {
    static struct window w;
    int wrong = 0;
    for (size_t i = 0; i < sizeof scale_shapes / sizeof scale_shapes[0]; i++)
        for (char letter = 'A'; letter <= 'G'; letter++)
            for (int sign = 0; sign < 3; sign++) {
                char root_text[3] = "", want[3] = {letter, "\0#b"[sign], 0};
                draw_scale(letter, "\0#b"[sign], scale_shapes[i].name, (int)i & 1);
                memcpy(w.copy, page, sizeof page);
                const char *name = scale_read(&w, root_text);
                wrong += !name || strcmp(name, scale_shapes[i].name) != 0 || strcmp(root_text, want) != 0;
            }
    expect("each scale and root is told from the others", !wrong);
    memset(w.copy, 255, sizeof w.copy);
    char root_text[3];
    int white = scale_read(&w, root_text) == NULL;
    memset(w.copy, 0, sizeof w.copy);
    int black = scale_read(&w, root_text) == NULL;
    draw_scale(0, 0, "Major", 0);
    memcpy(w.copy, page, sizeof page);
    expect("no scale without a name and a root", white && black && !scale_read(&w, root_text));
}

// Something like a line of text, and a box like the one around the field with the cursor.
static void draw_words(int x, int y, int letters, uint32_t color) {
    for (int i = 0; i < letters; i++) fill(x + 13 * i, y, i % 5 == 4 ? 0 : 3 + i % 6, 22, color);
}
static void draw_box(int left, int top, int right, int bottom) {
    fill(left + 3, top, right - left - 5, 1, CURSOR);
    fill(left, bottom, right - left + 1, 1, CURSOR);
    fill(left, top + 3, 1, bottom - top - 5, CURSOR);
    fill(right, top + 3, 1, bottom - top - 5, CURSOR);
}
static int look_at(int turned, uint32_t (*on_its_side)[800]) {
    struct picture p = {turned ? &on_its_side[0][0] : &page[0][0], turned, 0};
    return window_look(&p, &seen);
}
// Look until all rows had their turn, as the thread does, and draw.
static void follow(void) {
    for (int i = 0; i < STEP; i++) look_at(0, NULL);
    window_draw(&seen);
}
static int same_as_new(void) {
    static struct window fresh;
    struct picture p = {&page[0][0], 0, 0};
    window_forget(&fresh);
    window_look(&p, &fresh);
    window_draw(&fresh);
    return memcmp(fresh.picture, seen.picture, sizeof fresh.picture) == 0;
}
static int lit(int x0, int x1, uint32_t back) {
    int n = 0;
    for (int y = WINDOW_TITLE_H + 1; y < WINDOW_ROWS - 1; y++)
        for (int x = x0; x < x1; x++) n += seen.picture[y][x] != back;
    return n;
}

static void test_windows(void) {
    static uint32_t on_its_side[1280][800];
    draw_behind();
    expect("no window, no copy", look_at(0, NULL) == WINDOW_NONE);
    draw_mixer(1, 8, 0);
    expect("the Track Mixer is not a window", look_at(0, NULL) == WINDOW_NONE);

    static const int sizes[][4] = {{214, 55, 1065, 682}, {172, 244, 1107, 493}, {70, 195, 1209, 604}, {32, 5, 1247, 732}, {256, 169, 1023, 568}, {121, 9, 1158, 728}};
    int found = 1, drawn = 1;
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        const int *s = sizes[i];
        draw_behind();
        draw_window(s[0], s[1], s[2], s[3]);
        draw_words(s[0] + 40, 380, 20, 0xFFFFFF);
        window_forget(&seen);
        found = found && look_at(0, NULL) == WINDOW_CHANGED && seen.left == s[0] && seen.top == s[1] && seen.right == s[2] && seen.bottom == s[3];
        drawn = drawn && window_draw(&seen) && lit(1, 479, 0x242428) > 200 && look_at(0, NULL) == WINDOW_SAME;
    }
    expect("windows of every size are found", found);
    expect("and drawn", drawn);

    // The one that asks about a project of MPC 2 grows between the same sides when it lists the sequences.
    int grows = 1;
    draw_behind();
    for (int i = 0; i < 2; i++) {
        int top = i ? 126 : 247, bottom = i ? 634 : 490;
        draw_window(90, top, 1189, bottom);
        draw_words(130, top + 120, 20, 0xFFFFFF);
        for (int k = 0; k < 3; k++) look_at(0, NULL);
        window_draw(&seen);
        grows = grows && seen.found && seen.top == top && seen.bottom == bottom && same_as_new();
        if (!i) window_forget(&seen), look_at(0, NULL), window_draw(&seen);
    }
    expect("a window that grows is found again", grows);

    // One line of text fits one screen. The second stays empty.
    draw_behind();
    draw_window(172, 244, 1107, 493);
    draw_words(400, 380, 30, 0xFFFFFF);
    window_forget(&seen);
    look_at(0, NULL);
    window_draw(&seen);
    expect("a short message is on the left screen", lit(1, 479, 0x242428) > 1000 && lit(481, 959, 0x242428) == 0 && seen.piece[1].to_w * 1000 / seen.piece[1].w > 750);

    // Many fields: the upper half left, the lower half right, not cut through a line of text.
    draw_behind();
    draw_window(214, 55, 1065, 682);
    for (int row = 0; row < 7; row++) draw_words(265, 160 + 72 * row, 55, 0xC0C0C0);
    window_forget(&seen);
    look_at(0, NULL);
    window_draw(&seen);
    int cut = seen.piece[2].y, clean = 1;
    for (int row = 0; row < 7; row++) clean = clean && (cut <= 160 + 72 * row || cut >= 182 + 72 * row);
    expect("a full window is cut between two lines of text", seen.pieces == 3 && !seen.magnified && clean &&
           seen.piece[1].to_w * 1000 / seen.piece[1].w > 600 && lit(481, 959, 0x242428) > 1000);

    // Wide ones would get too small: all of it left, the field with the cursor right, which follows it.
    draw_behind();
    draw_window(90, 55, 1189, 682);
    for (int row = 0; row < 7; row++) {
        draw_words(130, 160 + 72 * row, 30, 0xC0C0C0);
        draw_words(660, 160 + 72 * row, 38, 0xC0C0C0);
    }
    draw_box(111, 140, 600, 200);
    window_forget(&seen);
    look_at(0, NULL);
    window_draw(&seen);
    expect("a wide window shows the field with the cursor larger", seen.magnified && seen.cursor[0] == 111 && seen.cursor[1] == 140 && seen.cursor[2] == 600 &&
           seen.cursor[3] == 200 && seen.piece[2].to_w * 1000 / seen.piece[2].w > 740);
    struct piece first = seen.piece[2];
    draw_words(660, 160, 38, 0xFFFFFF);
    follow();
    int stays = memcmp(&first, &seen.piece[2], sizeof first) == 0 && same_as_new();
    fill(111, 140, 490, 61, 0x242428);
    draw_box(640, 570, 1170, 640);
    follow();
    expect("which stays while the cursor does, and goes with it", stays && seen.piece[2].x <= 640 && seen.piece[2].x + seen.piece[2].w >= 1170 &&
           seen.piece[2].y <= 570 && seen.piece[2].y + seen.piece[2].h >= 640);
    expect("the old box is gone", same_as_new());

    // Only changed rows are read, once each, and all changes are found.
    srand(3);
    int right = 1;
    window_taken(&seen);
    for (int round = 0; round < 60; round++) {
        int row = rand() % 7, side = rand() % 2;
        draw_words(side ? 660 : 130, 160 + 72 * row, 28, 0x808080 + (uint32_t)(rand() % 100) * 0x010101);
        follow();
        right = right && same_as_new();
        window_taken(&seen);
    }
    expect("a copy that was kept up to date looks like a new one", right);
    unsigned long before = seen.rows_read;
    look_at(0, NULL);
    unsigned long quiet = seen.rows_read - before;
    draw_words(130, 304, 28, 0xFF8800);
    before = seen.rows_read;
    look_at(0, NULL);
    expect("a quiet window costs a sixth of its rows, a changed line little more", quiet <= 626 / STEP + 1 && seen.rows_read - before < quiet + 40);
    follow();
    expect("text is drawn and sent again only where it changed", seen.new_from > 0 && seen.new_to < WINDOW_ROWS && same_as_new());

    window_taken(&seen);
    int before_bar = seen.piece[2].x;
    fill(1179, 130, 9, 540, 0x55555A);
    int unmoved = 1;
    for (int i = 0; i < STEP; i++) unmoved = unmoved && look_at(0, NULL) == WINDOW_SAME;
    expect("the scroll bar fades in without a new picture", unmoved && !window_draw(&seen) && seen.piece[2].x == before_bar);
    fill(1179, 130, 9, 540, 0x242428);

    // The MPC paints what is behind first. The old rows stay until the window is whole again.
    static uint32_t whole[800][1280];
    memcpy(whole, page, sizeof whole);
    memcpy(s61, seen.picture, sizeof s61);
    fill(60, 300, 1100, 60, 0x00AA00);
    int torn = look_at(0, NULL) == WINDOW_TORN;
    window_draw(&seen);
    expect("a window that is just being drawn does not show through", torn && memcmp(s61, seen.picture, sizeof s61) == 0);
    memcpy(page, whole, sizeof page);
    follow();
    expect("and is right afterwards", same_as_new());

    for (int y = 0; y < 800; y++)
        for (int x = 0; x < 1280; x++) on_its_side[1279 - x][y] = page[y][x];
    window_forget(&seen);
    int turned = look_at(1, on_its_side);
    window_draw(&seen);
    expect("a turned picture gives the same copy", turned == WINDOW_CHANGED && same_as_new());

    draw_behind();
    draw_window(172, 244, 1107, 493);
    window_forget(&seen);
    look_at(0, NULL);
    draw_behind();
    draw_window(256, 169, 1023, 568);
    expect("another window: the old one is dropped", look_at(0, NULL) == WINDOW_NONE && look_at(0, NULL) == WINDOW_CHANGED && seen.left == 256);
    window_draw(&seen);
    expect("an empty window is drawn too", lit(1, 479, 0x242428) == 0);

    // The windows for saving and exporting fill the screen.
    fill(0, 0, 1280, 109, PAGE_BACK);
    fill(0, 109, 1280, 691, 0);
    draw_words(100, 45, 8, 0xFFFFFF);
    for (int row = 0; row < 6; row++) draw_words(40, 160 + 90 * row, 70, 0xC0C0C0);
    draw_words(900, 760, 10, 0xFFFFFF);
    window_forget(&seen);
    int page_found = look_at(0, NULL) == WINDOW_CHANGED && seen.full_screen && seen.header == 109;
    window_draw(&seen);
    page_found = page_found && seen.pieces == 3 && lit(1, 479, 0) > 1000 && lit(481, 959, 0) > 1000 && look_at(0, NULL) == WINDOW_SAME;
    fill(300, 340, 50, 22, 0x00FF00);
    follow();
    expect("a window that fills the screen is copied too", page_found && same_as_new());
    draw_mixer(1, 8, 0);
    expect("and is gone when another page is there", look_at(0, NULL) == WINDOW_NONE && look_at(0, NULL) == WINDOW_NONE);

    // A push on a field opens a list at the left side. Its marked line has the color of a window's edge.
    draw_behind();
    draw_window(90, 55, 1189, 682);
    window_forget(&seen);
    look_at(0, NULL);
    draw_behind();
    fill(0, 0, 640, 110, PAGE_BACK);
    fill(0, 110, 640, 690, TITLE_BACK);
    draw_words(56, 45, 4, 0xFFFFFF);
    for (int line = 0; line < 8; line++) draw_words(56, 140 + 80 * line, 5, 0xC0C0C0);
    fill(0, 320, 640, 80, EDGE);
    draw_words(56, 350, 5, 0xFFFFFF);
    int list_found = look_at(0, NULL) == WINDOW_NONE && look_at(0, NULL) == WINDOW_CHANGED && seen.full_screen == WINDOW_LIST;
    window_draw(&seen);
    list_found = list_found && seen.pieces == 3 && lit(1, 479, TITLE_BACK) > 500 && lit(481, 959, TITLE_BACK) > 500;
    fill(0, 320, 640, 80, TITLE_BACK);
    draw_words(56, 350, 5, 0xC0C0C0);
    fill(0, 720, 640, 80, EDGE);
    draw_words(56, 740, 5, 0xFFFFFF);
    follow();
    expect("the list of a field is copied, and its marked line moves", list_found && seen.full_screen == WINDOW_LIST && same_as_new());

    // Or a number pad.
    draw_behind();
    fill(0, 0, 800, 110, PAGE_BACK);
    fill(800, 0, 480, 800, TITLE_BACK);
    fill(0, 110, 800, 690, 0x030303);
    draw_words(110, 45, 4, 0xFFFFFF);
    fill(300, 340, 90, 120, 0xFFFFFF);
    int pad_found = look_at(0, NULL) == WINDOW_NONE && look_at(0, NULL) == WINDOW_CHANGED && seen.full_screen == WINDOW_PAD;
    window_draw(&seen);
    expect("the number of a number pad is copied", pad_found && lit(1, 479, 0x030303) > 1000 && lit(481, 959, 0x030303) == 0);
    draw_mixer(1, 8, 0);

    // Something behind the window keeps being painted over its edge, even on the row where it is looked for.
    draw_behind();
    draw_window(90, 55, 1189, 682);
    draw_words(300, 300, 30, 0xFFFFFF);
    int stubborn = 1;
    for (int side = 0; side < 2; side++) {
        memcpy(whole, page, sizeof whole);
        fill(side ? 1172 : 60, 359, 100, 11, 0x1E1D1E);
        window_forget(&seen);
        stubborn = stubborn && look_at(0, NULL) == WINDOW_TORN && seen.found && seen.left == 90 && seen.top == 55 && seen.right == 1189 && seen.bottom == 682;
        window_draw(&seen);
        fill(300, 560, 200, 22, 0x00FF00);
        for (int i = 0; i < 4 * STEP; i++) look_at(0, NULL);
        stubborn = stubborn && seen.copy[570][310] == 0x00FF00 && look_at(0, NULL) == WINDOW_SAME;
        memcpy(page, whole, sizeof page);
        follow();
        stubborn = stubborn && same_as_new();
    }
    expect("a window with a scrap over its edge is found and followed", stubborn);

    // Nonsense inside must not hurt.
    int kept = 1;
    for (int round = 0; round < 40; round++) {
        int left = 20 + rand() % 400, top = 2 + rand() % 250, bottom = 480 + rand() % 310;
        draw_behind();
        draw_window(left, top, 1279 - left, bottom);
        for (int i = 0; i < 30; i++) {
            int x = left + 1 + rand() % (1200 - 2 * left), y = top + 1 + rand() % (bottom - top - 30);
            fill(x, y, 1 + rand() % (1278 - left - x), 1 + rand() % 28, i % 3 ? CURSOR : (uint32_t)rand() & 0xFFFFFF);
        }
        window_forget(&seen);
        kept = kept && look_at(0, NULL) == WINDOW_CHANGED;
        follow();
        kept = kept && same_as_new();
    }
    expect("anything can be in a window", kept);
}

// ---- a plugin's page: any drawing between the header and the tabs, and a box in any color
static void draw_page(uint32_t header) {
    fill(0, 0, 1280, 109, header);
    fill(0, 109, 1280, 691, 0);
    for (int y = 110; y < 738; y++)
        for (int x = 0; x < 1280; x++) page[y][x] = (uint32_t)((x / 90 + y / 70) * 11 % 60 + 40) * 0x010101;
    for (int i = 0; i < 6; i++) fill(16 + 213 * i, 739, 181, 6, i ? 0x242428 : 0xD31145), draw_words(60 + 213 * i, 760, 6, 0xFFFFFF);
}
static void draw_ring(int left, int top, int right, int bottom, uint32_t color, int thick) {
    fill(left, top, right - left + 1, thick, color);
    fill(left, bottom - thick + 1, right - left + 1, thick, color);
    fill(left + 40, bottom - thick + 1, 30, thick, color ^ 0x010001);            // something shows through
    fill(left, top, thick, bottom - top + 1, color);
    fill(right - thick + 1, top, thick, bottom - top + 1, color);
}
static int seen_at(int x, int y, const struct piece *a, uint32_t color) {
    int px = a->to_x + (x - a->x) * a->to_w / a->w, py = a->to_y + (y - a->y) * a->to_h / a->h;
    return px >= a->to_x && px < a->to_x + a->to_w && py >= a->to_y && py < a->to_y + a->to_h && seen.picture[py][px] == color;
}
static int is_marked(int left, int top, int right, int bottom) {
    const int *c = seen.cursor;
    return abs(c[0] - left) < 3 && abs(c[1] - top) < 3 && abs(c[2] - right) < 3 && abs(c[3] - bottom) < 3 && seen_at((left + right) / 2, top, &seen.piece[2], CURSOR);
}
// ---- the MPC's own pages: a handle at the top, six buttons on black at the bottom
static void draw_own_page(void) {
    fill(0, 0, 1280, 738, 0x171717);
    fill(0, 738, 1280, 62, 0);
    fill(575, 0, 130, 10, HANDLE);
    for (int i = 0; i < 6; i++) fill(6 + 213 * i, 749, 200, 43, 0x171717);
}
// The piece that shows this place, or NULL.
static const struct piece *piece_with(int x, int y) {
    for (int i = 0; i < seen.pieces; i++) {
        const struct piece *a = &seen.piece[i];
        if (x >= a->x && x < a->x + a->w && y >= a->y && y < a->y + a->h) return a;
    }
    return NULL;
}
static int shows(int x, int y, uint32_t color) { const struct piece *a = piece_with(x, y); return a && seen_at(x, y, a, color); }
static int inside_both(void) {
    int good = seen.pieces > 0 && seen.pieces <= PIECES;
    for (int i = 0; i < seen.pieces; i++) {
        const struct piece *a = &seen.piece[i];
        good = good && a->x >= 0 && a->y >= 1 && a->w > 0 && a->h > 0 && a->x + a->w <= WIDTH && a->y + a->h <= HEIGHT && a->to_x >= 0 && a->to_w > 0 && a->to_h > 0;
        good = good && a->to_x + a->to_w <= CANVAS_W && a->to_y >= 0 && a->to_y + a->to_h <= (a->to_y < WINDOW_ROWS ? WINDOW_ROWS : COPY_ROWS - 1);
        good = good && (a->to_y >= WINDOW_ROWS || a->to_x >= SCREEN_W || a->to_x + a->to_w <= SCREEN_W || a->to_w == CANVAS_W);      // not across the gap
        good = good && a->to_w * 1000 / a->w >= 290 && a->to_w * 1000 / a->w <= 760;
    }
    return good;
}
static void new_page(int which) {
    window_forget(&seen);
    seen.page = which;
    look_at(0, NULL);
    window_draw(&seen);
    window_taken(&seen);
}
static void test_pages(void) {
    memset(&seen, 0, sizeof seen);
    seen.page = MPC_BROWSER;
    seen.pointer[0] = seen.pointer[1] = -1;
    draw_mixer(1, 8, 0);
    expect("the Track Mixer is none of the pages", look_at(0, NULL) == WINDOW_NONE);
    draw_own_page();
    int fits = 1;
    for (int which = MPC_BROWSER; which <= MPC_LOOPER; which++) new_page(which), fits = fits && seen.found && window_over(&seen) == PAGE_ITSELF && inside_both();
    expect("each page is found and fits the screens", fits);

    // Captions: one that is too wide gets smaller, one across two buttons goes over both.
    draw_words(40, 760, 8, 0xFFFFFF);
    fill(436, 749, 410, 43, 0x171717);
    draw_words(510, 760, 1, 0xFFFFFF), draw_words(600, 760, 7, 0xFFFFFF), draw_words(760, 760, 1, 0xFFFFFF);
    fill(880, 770, 170, 8, 0xFFFFFF);
    new_page(MPC_BROWSER);
    const struct piece *first = piece_with(60, 770), *both = piece_with(640, 770), *wide_piece = piece_with(960, 770);
    expect("each caption is above its button", first && first->to_x < KEY_W && first->to_y == WINDOW_ROWS && wide_piece && wide_piece->to_x / KEY_W == 4 && shows(890, 774, 0xFFFFFF) && shows(1040, 774, 0xFFFFFF));
    expect("one for two buttons is above both", both && both == piece_with(515, 770) && both->to_x / KEY_W == 2 && both->to_w > KEY_W && inside_both());
    expect("a button without one shows nothing", !piece_with(320, 770) && !piece_with(1170, 770));

    // The Browser's list follows its marked line, and rests while that is in view.
    int follows = 1, rests = 1;
    for (int line = 0, before = -1; line < 7; line++) {
        fill(426, 301, 841, 437, 0x171717);
        fill(426, 301 + 62 * line, 841, 62, LIST_LINE);
        follow();
        window_taken(&seen);
        const struct piece *list = piece_with(500, 301 + 62 * line + 30);
        follows = follows && list && list->to_x >= SCREEN_W && list->y <= 301 + 62 * line && list->y + list->h >= 301 + 62 * line + 62;
        if (line == 1) rests = list && before == list->y;
        before = list ? list->y : -1;
    }
    expect("the marked line of the Browser is always there", follows && inside_both());
    expect("and the list only moves when it has to", rests);
    fill(30, 739, 170, 6, 0xD31145);
    new_page(MPC_BROWSER);
    expect("Sample Assign has the samples and the pads", inside_both() && piece_with(200, 300) && piece_with(1200, 140) && piece_with(1200, 600));

    // The cursor's box.
    draw_own_page();
    draw_box(623, 555, 871, 635);
    new_page(MPC_SAMPLE_EDIT);
    expect("a field with the cursor has its box", seen.cursor[0] == 623 && shows(700, 555, CURSOR) && shows(623, 600, CURSOR) && inside_both());
    int trim = piece_with(700, 600)->x;
    for (int i = 0; i < 6; i++) fill(32 + 9 * i, 562, 5, 12, 0xC0C0C0);
    new_page(MPC_SAMPLE_EDIT);
    expect("Chop is cut in two elsewhere", inside_both() && piece_with(700, 600)->x < trim);
    draw_own_page();
    new_page(MPC_LIST_EDIT);
    int plain = piece_with(100, 200)->to_y;
    draw_box(996, 15, 1202, 99);
    follow();
    window_taken(&seen);
    expect("List Edit shows its header while the cursor is there", inside_both() && shows(1100, 15, CURSOR) && piece_with(100, 200)->to_y > plain);
    fill(0, 640, 14, 26, CURSOR);
    fill(990, 10, 220, 95, 0x171717);
    follow();
    window_taken(&seen);
    expect("and else the event at the playhead", piece_with(1, 650) && inside_both());

    // The Sampler's round button: red with a word in it, or with a white square.
    draw_own_page();
    fill(790, 384, 136, 136, 0xCF1F3E);
    draw_words(830, 440, 5, 0xFFFFFF);
    new_page(MPC_SAMPLER);
    int waits = window_over(&seen);
    fill(836, 430, 44, 44, 0xFFFFFF);
    follow();
    window_taken(&seen);
    expect("the Sampler tells when it records", waits == PAGE_ITSELF && window_over(&seen) == PAGE_RECORDS);
    new_page(MPC_LOOPER);
    expect("and no other page does", window_over(&seen) == PAGE_ITSELF);

    // A finger: all of the page on the left, and its neighborhood on the right.
    int there = 1;
    for (int i = 0; i < 40; i++) {
        seen.pointer[0] = 4 + rand() % 1272, seen.pointer[1] = 4 + rand() % 792;
        there = there && window_draw(&seen) == 1 && inside_both();
        window_taken(&seen);
        const struct piece *part = &seen.piece[1];
        there = there && part->to_x == SCREEN_W && seen_at(seen.pointer[0] + (seen.pointer[0] > 1200 ? -9 : 9), seen.pointer[1], part, 0xFFFFFF);
    }
    expect("the finger is in both pictures, wherever it is", there && window_draw(&seen) == 0);
    seen.pointer[0] = seen.pointer[1] = -1;

    // What opens over a page and goes away again.
    fill(0, 0, 640, 109, PAGE_BACK), fill(0, 109, 640, 691, TITLE_BACK), fill(640, 0, 640, 800, 0x060606);
    draw_words(60, 300, 12, 0xFFFFFF);
    look_at(0, NULL);
    look_at(0, NULL);
    window_draw(&seen);
    int none = 0;
    for (int y = WINDOW_ROWS; y < COPY_ROWS; y++) for (int x = 0; x < CANVAS_W; x++) none += seen.picture[y][x] != 0;
    expect("a list over it is copied as a window, without captions", seen.found && window_over(&seen) == PAGE_LIST && lit(1, 479, TITLE_BACK) > 200 && none == 0);
    window_taken(&seen);
    draw_own_page();
    look_at(0, NULL);
    look_at(0, NULL);
    window_draw(&seen);
    expect("then the page is back", seen.found && window_over(&seen) == PAGE_ITSELF && inside_both());
    fill(0, 0, 1280, 109, PAGE_BACK), fill(0, 109, 1280, 290, 0x030303), fill(0, 400, 1280, 400, TITLE_BACK);
    look_at(0, NULL);
    look_at(0, NULL);
    window_draw(&seen);
    expect("and so are keys to type with", seen.found && window_over(&seen) == PAGE_LETTERS && inside_both());

    // Turned, and bit by bit.
    for (int y = 0; y < 738; y++) for (int x = 0; x < 1280; x++) page[y][x] = (uint32_t)((x / 40 + y / 30) * 11 % 60 + 20) * 0x010101;
    fill(0, 738, 1280, 62, 0);
    fill(400, 0, 500, 12, 0x171717), fill(575, 0, 130, 10, HANDLE);
    draw_words(40, 760, 8, 0xFFFFFF);
    static uint32_t upright_copy[SCREEN_H][CANVAS_W];
    new_page(MPC_LOOPER);
    memcpy(upright_copy, seen.picture, sizeof upright_copy);
    uint32_t (*on_its_side)[800] = malloc(1280 * sizeof *on_its_side);
    for (int y = 0; y < 800; y++) for (int x = 0; x < 1280; x++) on_its_side[1279 - x][y] = page[y][x];
    window_forget(&seen);
    int turned = look_at(1, on_its_side) == WINDOW_CHANGED;
    window_draw(&seen);
    window_taken(&seen);
    free(on_its_side);
    expect("a turned page gives the same copy", turned && memcmp(upright_copy, seen.picture, sizeof upright_copy) == 0);
    static uint32_t bit_by_bit[COPY_ROWS][CANVAS_W];
    int kept = 1;
    for (int which = MPC_BROWSER; which <= MPC_LOOPER; which++) {
        new_page(which);
        for (int i = 0; i < 12; i++) {
            int x = rand() % 1100, y = 20 + rand() % 760;
            fill(x, y, 1 + rand() % 170, 1 + rand() % (y > 738 ? 10 : 50), (uint32_t)rand() & 0xFFFFFF);
            follow();
            window_taken(&seen);
        }
        memcpy(bit_by_bit, seen.picture, sizeof bit_by_bit);
        int kept_view = seen.view[0];
        window_forget(&seen);
        look_at(0, NULL);
        seen.view[0] = kept_view;                         // a list may rest elsewhere
        window_draw(&seen);
        kept = kept && memcmp(bit_by_bit, seen.picture, sizeof bit_by_bit) == 0;
        window_taken(&seen);
    }
    expect("changes one by one give the same picture as all at once", kept);
}

static void test_plugin(void) {
    memset(&seen, 0, sizeof seen);
    seen.plugin = 1;
    seen.pointer[0] = seen.pointer[1] = -1;
    draw_mixer(1, 8, 0);
    fill(1270, 0, 10, 736, 0x303030);
    expect("other pages are no plugin's page", look_at(0, NULL) == WINDOW_NONE);
    draw_page(0x171717);
    draw_ring(277, 208, 377, 322, PLUGIN_CURSOR, 1);
    int found = look_at(0, NULL) == WINDOW_CHANGED;
    window_draw(&seen);
    window_taken(&seen);
    expect("a plugin's page is found, with the box of the MPC's own plugins", found && seen.pieces == 3 && is_marked(277, 208, 377, 322));
    expect("the page fills the left screen, and the tabs go above F1-F6", seen.picture[0][0] && seen.picture[WINDOW_ROWS - 1][SCREEN_W - 1] &&
           seen.picture[WINDOW_ROWS + 1][60] != 0 && seen.picture[WINDOW_ROWS + 1][700] == seen.picture[WINDOW_ROWS + 1][180]);
    // On its side, in memory of just that size, so that a look beyond it is noticed.
    static uint32_t upright_copy[SCREEN_H][CANVAS_W];
    memcpy(upright_copy, seen.picture, sizeof upright_copy);
    uint32_t (*on_its_side)[800] = malloc(1280 * sizeof *on_its_side);
    for (int y = 0; y < 800; y++)
        for (int x = 0; x < 1280; x++) on_its_side[1279 - x][y] = page[y][x];
    window_forget(&seen);
    int turned = look_at(1, on_its_side) == WINDOW_CHANGED;
    window_draw(&seen);
    window_taken(&seen);
    expect("a turned one gives the same copy", turned && memcmp(upright_copy, seen.picture, sizeof upright_copy) == 0);
    free(on_its_side);
    window_forget(&seen);
    static const int rows[][3] = {{0x3F, 0, 0 + 16}, {0x3F, 5, 5 + 8}, {0x01, 0, 0}, {0x3E, 4, 4 + 8 + 16}, {0x1F, 4, 4 + 8 + 16}, {0x1F, -1, 7 + 16}, {0x3E, -1, 7 + 8}, {0x03, 1, 1 + 8}, {0, -1, 7}};
    int right = 1;
    for (int i = 0; i < 9; i++) {
        for (int key = 0; key < 6; key++) {
            int tab = rows[i][0] >> key & 1, arrow = !tab && ((i == 3 || i == 6) ? key == 0 : (i == 4 || i == 5) && key == 5);
            fill(key * 213 + 16, 738, 180, 62, arrow ? 0x171717 : 0);
            fill(key * 213 + 16, 738, 180, 4, rows[i][1] == key ? 0xD31145 : tab ? 0x242428 : 0);
        }
        follow();
        window_taken(&seen);
        if (window_tabs(&seen) != rows[i][2]) right = 0, printf("tabs %d: %d\n", i, window_tabs(&seen));
    }
    expect("the open tab is found, and whether more are beside it", right);
    static const uint32_t colors[] = {0x00F0FF, 0xFFB23E, 0xE81F40, 0xEEF6F8};
    int all = 1;
    for (int i = 0; i < 4; i++) {
        int x = 80 + 260 * i, y = 180 + 90 * i;
        draw_page(0x171717);
        draw_ring(x, y, x + 130, y + 90, colors[i], 1 + i % 2);
        follow();
        window_taken(&seen);
        all = all && is_marked(x, y, x + 130, y + 90);
        int copied = 1;
        for (int row = 110; row < 800; row++) copied = copied && memcmp(seen.copy[row], page[row], sizeof page[row]) == 0;
        all = all && copied;
    }
    expect("a box in any color is marked when the cursor moves", all);
    draw_page(0x171717);
    follow();
    window_taken(&seen);
    draw_ring(300, 200, 430, 330, 0x5BE381, 1);
    fill(298, 270, 135, 64, page[400][20]);
    follow();
    window_taken(&seen);
    draw_ring(300, 200, 430, 330, 0x5BE381, 1);
    follow();
    window_taken(&seen);
    expect("a box that is drawn in two halves is marked", is_marked(300, 200, 430, 330));
    draw_page(0x171717);
    draw_ring(860, 450, 990, 540, colors[3], 2);
    follow();
    window_taken(&seen);
    fill(500, 300, 90, 60, 0x123456);
    follow();
    window_taken(&seen);
    expect("a filled area is no box, and the marked one stays", is_marked(860, 450, 990, 540));
    draw_page(0x171717);
    follow();
    window_taken(&seen);
    expect("without a box nothing is marked", seen.cursor[0] < 0);

    seen.turning = 1;
    fill(100, 640, 80, 60, 0x00FF00);
    follow();
    window_taken(&seen);
    const struct piece *part = &seen.piece[2];
    expect("a knob's change is shown on the right, above the knobs", seen_at(140, 670, part, seen.picture[(670 - part->y) * part->to_h / part->h][SCREEN_W + (140 - part->x) * part->to_w / part->w]) &&
           part->x <= 100 && part->x + part->w >= 180 && (part->y == HEIGHT - part->h || (700 - part->y) * part->to_h / part->h < WINDOW_ROWS - KNOBS_H));
    seen.turning = 0;
    int stays = part->x;
    fill(1100, 200, 60, 60, 0xFF0000);
    follow();
    window_taken(&seen);
    expect("a change without one moves nothing", seen.piece[2].x == stays);

    int inside = 1;
    for (int i = 0; i < 40; i++) {
        seen.pointer[0] = 8 + rand() % 1264, seen.pointer[1] = 118 + rand() % 612;
        inside = inside && window_draw(&seen) == 1;
        window_taken(&seen);
        inside = inside && seen_at(seen.pointer[0] + 9, seen.pointer[1], &seen.piece[2], 0xFFFFFF) + seen_at(seen.pointer[0] - 9, seen.pointer[1], &seen.piece[2], 0xFFFFFF) > 0;
    }
    inside = inside && window_draw(&seen) == 0;
    expect("the pointer is drawn wherever it is, and costs nothing while it rests", inside);
    seen.pointer[0] = -1;
    window_draw(&seen);
    window_taken(&seen);

    // The MPC's large knob covers everything, the header as well.
    for (int y = 0; y < 800; y++)
        for (int x = 0; x < 1280; x++) page[y][x] = page[y][x] >> 3 & 0x1F1F1F;
    fill(420, 230, 440, 380, 0x242428);
    follow();
    window_taken(&seen);
    part = &seen.piece[2];
    expect("a large knob over the page is still copied", seen.found && seen.covered && part->x + part->w / 2 == 640 && part->y + part->h / 2 >= 390);
    fill(420, 230, 440, 380, 0x040404);
    fill(0, 110, 420, 690, 0x121212);
    fill(0, 480, 414, 74, 0x7F7D7D);
    fill(40, 500, 120, 30, 0xFFFFFF);
    follow();
    window_taken(&seen);
    part = &seen.piece[2];
    expect("a list over it is shown around its marked line", seen.covered && part->x == 0 && part->y < 480 && part->y + part->h > 554);
    draw_page(0x2F2F34);
    window_forget(&seen);
    expect("an effect's page is one, too", look_at(0, NULL) == WINDOW_CHANGED);
    int kept = 1;
    for (int round = 0; round < 60; round++) {
        for (int i = 0; i < 12; i++) fill(rand() % 1200, 110 + rand() % 600, 1 + rand() % 80, 1 + rand() % 28, i % 3 ? PLUGIN_CURSOR : (uint32_t)rand() & 0xFFFFFF);
        seen.turning = round & 1;
        follow();
        window_taken(&seen);
        kept = kept && seen.found && seen.piece[2].x >= 0 && seen.piece[2].x + seen.piece[2].w <= 1280 && seen.piece[2].y >= 110 && seen.piece[2].y + seen.piece[2].h <= 738;
    }
    expect("anything can be on a page", kept);
}

// The MPC's SAMPLES page: layer 1-8 is open, with a sample or an oscillator, and the sound begins at column `start`.
static void draw_samples(int layer, int oscillator, int start) {
    fill(0, 0, 1280, 800, 0x171717);
    fill(0, WAVE_MPC_Y, 1280, WAVE_MPC_H, 0x222222);
    if (oscillator) for (int x = 0; x < 1280; x++) fill(x, WAVE_MPC_Y + 60 + x / 16, 1, 6, 0xD31145);
    else fill(start, WAVE_SAMPLE_Y + 111 - 50, 1280 - start, 100, 0xFF0000), fill(start, WAVE_SAMPLE_Y, 1, WAVE_SAMPLE_H, 0x2DD06C);
    if (layer) fill(33 + (layer - 1) * 1062 / 7, 411, 152, 4, 0xFFFFFF);
    fill(21, oscillator ? 638 : 558, 130, 76, 0xC7CDE1);
}

// Track Edit's page of a pad's effects, and the MPC's Load window with the name of a file.
static void draw_inserts(int on, int all) {
    fill(0, 0, 1280, 800, 0x171717);
    fill(1064, 115, 1, 623, 0x3F3F40);
    fill(968, 130, 75, 75, all ? 0xC7CDE1 : 0x171717);
    for (int i = 0; i < 4; i++) {
        fill(82, 223 + i * 122, 982, 1, 0x404041);
        if (on >> i & 1) fill(968, 248 + i * 122, 75, 75, 0xC7CDE1);
    }
}
// Track Edit's page with the Keygroup field, but no insert effects of its own: the line beside
// the field, and the one under the track's name.
static void draw_edit_head(int every) {
    fill(350, 22, 1, 70, 0x6A6A6C);
    fill(14, 91, 321, 1, 0x2F2F34);
    if (every) fill(390, 60, 2, 22, 0xFFFFFF), fill(397, 60, 2, 22, 0xFFFFFF);
}
// The Pad Mixer's window with a keygroup's effects.
static void draw_keygroup(int on, int all) {
    fill(0, 0, 1280, 800, 0);
    fill(0, 0, 1280, 110, 0x2F2F34);
    fill(1164, 130, 75, 75, all ? 0xC7CDE1 : 0);
    for (int i = 0; i < 4; i++) {
        fill(99, 223 + i * 122, 1181, 1, 0x353536);
        if (on >> i & 1) fill(1164, 248 + i * 122, 75, 75, 0xC7CDE1);
    }
}
// The Pad Mixer with its tabs, and the head of the chosen column in the track's color.
static void draw_pad_mixer(int columns, int chosen, int tab, unsigned color) {
    fill(0, 0, 1280, 800, 0x171717);
    for (int i = 0; i < columns; i++) {
        fill(i * 160 + 2, 0, 158, 738, 0x1E1D1E);
        fill(i * 160 + 2, 0, 158, i == chosen ? 102 : 5, color);
    }
    fill(0, 738, 1280, 62, 0);
    for (int i = 0; i < 5; i++) fill(19 + i * 213, 740, 175, 4, i == tab ? 0xD31145 : 0x242428);
}
static void draw_load(const int *letters) {
    fill(0, 0, 1280, 800, 0);
    fill(426, 138, 1, 480, 0x3B3C3C);
    fill(0, 618, 1280, 1, 0x3B3C3C);
    fill(172, 654, 760, 1, 0x3B3C3C);
    fill(172, 702, 760, 1, 0x3B3C3C);
    fill(172, 654, 1, 48, 0x3B3C3C);
    for (; *letters; letters += 2) fill(letters[0], 668, letters[1] - letters[0] + 1, 20, 0xFFFFFF);
}
static void test_inserts(void) {
    static const int ours[] = {197, 213, 224, 238, 243, 257, 264, 272, 289, 301, 306, 320, 323, 336, 0}, longer[] = {197, 213, 224, 238, 243, 257, 264, 272, 289, 301, 306, 320, 323, 336, 350, 360, 0},
        another[] = {197, 213, 224, 238, 243, 262, 0}, none[] = {0};
    static uint32_t turned[1280][800];
    struct picture p = {page[0], 0, 0}, side = {turned[0], 1, 0};
    int told = 1;
    for (int on = 0; on < 16; on++) {
        draw_inserts(on, on % 3 > 0);
        told = told && wave_pad_effects(&p) == PAD_PAGE + on + (on % 3 > 0 ? PAD_ALL : 0);
    }
    for (int y = 0; y < 800; y++) for (int x = 0; x < 1280; x++) turned[1279 - x][y] = page[y][x];
    expect("which effects of a pad are on, also on a screen on its side", told && wave_pad_effects(&side) == wave_pad_effects(&p));
    show_page(1, 0);
    expect("for the script that asks", levels_pad_effects() == PAD_PAGE + 15);
    fill(0, 0, 1100, 400, 0x202020);
    expect("not with something over them", wave_pad_effects(&p) == 0);
    fill(0, 0, 1280, 800, 0x101010);
    expect("nor on another page", wave_pad_effects(&p) == 0);
    fill(0, 0, 1280, 800, 0x171717);
    draw_edit_head(0);
    told = wave_pad_effects(&p) == PAD_EDIT;
    draw_edit_head(1);
    told = told && wave_pad_effects(&p) == PAD_EDIT + PAD_EVERY;
    draw_inserts(5, 1);
    draw_edit_head(1);
    expect("All in the Keygroup field", told && wave_pad_effects(&p) == PAD_PAGE + 5 + PAD_ALL + PAD_EVERY);
    told = 1;
    for (int on = 0; on < 16; on++) {
        draw_keygroup(on, on % 3 > 0);
        told = told && wave_pad_effects(&p) == PAD_PAGE + on + (on % 3 > 0 ? PAD_ALL : 0);
    }
    fill(0, 300, 1280, 60, 0x2F2F34);
    expect("the effects of a keygroup in the Pad Mixer", told && wave_pad_effects(&p) == 0);
    told = 1;
    for (int i = 0; i < 8; i++) {
        draw_pad_mixer(8, i, 3, i % 2 ? 0x00FF00 : 0x5A3200);
        told = told && wave_pad_effects(&p) == PAD_MIXER + i;
        draw_pad_mixer(i + 1, i, 3, 0xFFFFFF);
        told = told && wave_pad_effects(&p) == PAD_MIXER + i;
    }
    draw_pad_mixer(8, 2, 0, 0x00FF00);
    expect("and its column there, only on the Effects tab", told && wave_pad_effects(&p) == 0);
    draw_load(ours);
    told = wave_pad_effects(&p) == PAD_WINDOW + 1;
    draw_load(longer);
    told = told && wave_pad_effects(&p) == PAD_WINDOW;
    draw_load(another);
    told = told && wave_pad_effects(&p) == PAD_WINDOW;
    draw_load(none);
    expect("the MPC's Load window, and whether it has the S61's file", told && wave_pad_effects(&p) == PAD_WINDOW);
}

static void test_waveform(void) {
    static uint32_t turned[1280][800], one[WAVE_MPC_H * WAVE_MPC_W], two[WAVE_MPC_H * WAVE_MPC_W];
    int right = 1;
    for (int layer = 0; layer <= 8; layer++)
        for (int oscillator = 0; oscillator < 2; oscillator++) {
            draw_samples(layer, oscillator, 100 * layer);
            for (int y = 0; y < 800; y++) for (int x = 0; x < 1280; x++) turned[1279 - x][y] = page[y][x];
            struct picture p = {&page[0][0], 0, 0}, q = {&turned[0][0], 1, 0};
            int want = layer ? layer + 8 * oscillator : 0;
            right = right && wave_page(&p) == want && wave_page(&q) == want;
            struct wave a, b;
            wave_copy(&p, one), wave_copy(&q, two);
            right = right && wave_read(one, 1 + oscillator, &a) && wave_read(two, 1 + oscillator, &b) && memcmp(&a, &b, sizeof a) == 0;
            right = right && (oscillator || a.start == 100 * layer * WAVE_COLUMNS / WAVE_MPC_W);
        }
    expect("the layer on the SAMPLES page and its waveform, in a turned picture as well", right);
    // One slow wave as a thin line over the black middle line, that is a mono sample. Then two of them, one for each channel.
    right = 1;
    for (int channels = 1; channels <= 2; channels++) {
        draw_samples(1, 0, 0);
        fill(0, WAVE_SAMPLE_Y, 1280, WAVE_SAMPLE_H, 0x222222);
        fill(0, WAVE_SAMPLE_Y + 111, 1280, 1, 0);
        for (int c = 0; c < channels; c++)
            for (int x = 0; x < 1280; x++) fill(x, WAVE_SAMPLE_Y + (channels == 1 ? 111 : 55 + 112 * c) - (int)lround(sin(x * .01) * 50 * exp(-x * .003)), 1, 1, 0x404040);
        struct picture p = {&page[0][0], 0, 0};
        struct wave told, guessed;
        wave_copy(&p, one);
        right = right && wave_read(one, channels == 1 ? WAVE_MONO : WAVE_STEREO, &told) && wave_read(one, WAVE_SAMPLE, &guessed) && memcmp(&told, &guessed, sizeof told) == 0;
        for (int i = 0; i < WAVE_COLUMNS; i++) {
            double x = i * 1280. / WAVE_COLUMNS + 1, want = sin(x * .01) * 50 * exp(-x * .003) * 1000 / (channels == 1 ? 111 : 55);
            right = right && fabs(told.up[i] - want) < 50 && fabs(told.down[i] + want) < 50;
        }
    }
    expect("a slow wave of a mono and of a stereo sample", right);
    // An oscillator's curve is taller than a sample: from row 115 to 344, over the dots that count the layers.
    fill(0, 110, 1280, 241, 0x171717);
    for (int x = 0; x < 1280; x++) {
        int y = 230 - (int)lround(sin(x * .01) * 113);
        if (y < 230) fill(x, y, 1, 230 - y, 0x2A030D);
        else fill(x, 230, 1, y - 230, 0x2A030D);
        fill(x, y - 1, 1, 3, 0xD31145);
    }
    for (int i = 0; i < 8; i++) fill(595 + 12 * i, 336, 5, 5, i ? 0x333333 : 0xFFFFFF);
    struct picture curve = {&page[0][0], 0, 0};
    struct wave got;
    fill(300, 110, 40, 241, 0x171717);                     // a part that the MPC has left out
    wave_copy(&curve, one);
    right = wave_read(one, WAVE_OSCILLATOR, &got);
    for (int i = 1; i < WAVE_COLUMNS; i++) right = right && got.up[i] >= -got.down[i - 1] && got.up[i - 1] >= -got.down[i];
    for (int i = 0; i < WAVE_COLUMNS; i++) right = right && fabs((got.up[i] - got.down[i]) / 2. - sin((i * 1280. / WAVE_COLUMNS + 1) * .01) * 113 * 1000 / 120) < 25;
    expect("the whole curve of an oscillator, without a gap", right);
    draw_samples(3, 0, 0);
    fill(300, 160, 700, 500, 0x2F2F34);
    struct picture p = {&page[0][0], 0, 0};
    expect("not with a window over it", wave_page(&p) == 0);
    int told = 1;
    for (int oscillator = 0; oscillator < 2; oscillator++) {     // the MPC's message, darker toward the bottom
        draw_samples(2, oscillator, 0);
        fill(650, 544, 138, 66, 0xC7CDE1);
        for (int y = 500; y < 740; y++) for (int x = 0; x < 1280; x++) {
            uint32_t c = page[y][x], light = (uint32_t)(256 - (y - 500) * 3 / 4);
            page[y][x] = ((c >> 16 & 255) * light >> 8) << 16 | ((c >> 8 & 255) * light >> 8) << 8 | (c & 255) * light >> 8;
        }
        told = told && wave_page(&p) == 2 + 8 * oscillator && wave_switches(&p) == 1;
    }
    expect("but with one of the MPC's messages over it", told);
    // "All" in the Keygroup field: the two bars of the l, with the field chosen or not. A 1 has one, and is lower.
    draw_samples(2, 0, 0);
    fill(379, 62, 3, 19, 0xFFFFFF);
    int all = wave_switches(&p) == 0;
    fill(379, 62, 3, 19, 0x171717);
    for (int chosen = 0; chosen < 2; chosen++) {
        fill(367, 15, 111, 76, chosen ? 0x3A3A3A : 0x171717);
        fill(390, 60, 2, 21, 0xFFFFFF), fill(396, 60, 3, 21, 0xFFFFFF);
        all = all && wave_switches(&p) == 4 && wave_page(&p) == 2;
    }
    fill(393, 60, 3, 21, 0xFFFFFF);
    expect("whether the MPC edits all keygroups", all && wave_switches(&p) == 0);
    draw_samples(2, 0, 0);
    for (int y = 0; y < 800; y++) for (int x = 0; x < 1280; x++) page[y][x] = page[y][x] >> 2 & 0x3F3F3F;
    expect("and not behind a popup", wave_page(&p) == 0);

    int on = 5;
    show_page(1, 0);
    expect("no layer to tell then", levels_drum_layer(&on) == 0 && on == 0);
    draw_samples(3, 0, 640);
    fill(813, 540, 140, 74, 0xC7CDE1);
    show_page(1, 0);
    expect("the layer that the script asks for, and that Pad Loop is on", levels_drum_layer(&on) == 3 && on == 2);
    draw_samples(8, 1, 0);
    show_page(1, 0);
    expect("and an oscillator", levels_drum_layer(&on) == 16);
    draw_samples(3, 0, 640);
    show_page(1, 0);
    wave_kind = 1, wave_layer = 3, waves_made = 0, window_number = 700;
    usleep(700000);
    expect("the waveform is read", waves_made == 1 && last_wave.start == 232 && last_wave.up[100] == 0 && last_wave.up[300] > 300);
    draw_samples(3, 0, 320);
    show_page(0, 0);
    usleep(400000);
    expect("and then the MPC's screen is left alone", waves_made == 1 && last_wave.start == 232);
    window_number = 701;
    usleep(700000);
    expect("until the script says that something changed", waves_made == 2 && last_wave.start == 116);
    window_number = 702;
    usleep(150000);
    draw_samples(3, 0, 960);
    show_page(0, 0);
    usleep(600000);
    expect("a change that the MPC draws late is not missed", last_wave.start == 348);
    waves_made = 0, wave_layer = 2, window_number = 703;
    usleep(1100000);
    expect("another layer's waveform is not shown", waves_made == 0 && wave_missing);
    wave_layer = 3;
    usleep(900000);
    expect("the right one is, once it is there", waves_made == 1 && !wave_missing);
    wave_kind = 0, window_number = 0;
    usleep(300000);
    int writable;
    expect("and after it the buffers go back", borrowed_maps(&writable) == 0);
}

struct test_sink_ctx {
    atomic_int levels_calls;
    atomic_int last_level0;
    atomic_int parts_calls;
    atomic_int copy_calls;
    atomic_int last_copy_rows;
    atomic_int copies_calls;
    atomic_int last_copies;
    atomic_int wave_calls;
    atomic_int last_wave_start;
    atomic_int name_calls;
    atomic_int forget_names_calls;
    atomic_int effect_calls;
    atomic_int last_effect;
    atomic_int scale_calls;
    char last_scale[40];
};

static struct test_sink_ctx sink_ctx;

static void test_sink_on_levels(
    void *ctx,
    const struct mixer_view *mv,
    const int lv[9][2])
{
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    s61_assert(mv != NULL);
    atomic_store(&s->last_level0, lv[0][0]);
    atomic_fetch_add(&s->levels_calls, 1);
}

static void test_sink_on_parts(
    void *ctx,
    const struct mixer_view *mv,
    int track,
    const char *hex)
{
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    s61_assert(mv != NULL);
    s61_assert(track >= 0 && track < 8);
    s61_assert(hex != NULL);
    atomic_fetch_add(&s->parts_calls, 1);
}

static void test_sink_on_copy(
    void *ctx,
    unsigned number,
    int from,
    int to,
    uint32_t picture[SCREEN_H][CANVAS_W])
{
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    if (number != window_number || picture == NULL) return;
    atomic_store(&s->last_copy_rows, to - from);
    atomic_fetch_add(&s->copy_calls, 1);
}

static void test_sink_on_copies(void *ctx, int possible) {
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    atomic_store(&s->last_copies, possible);
    atomic_fetch_add(&s->copies_calls, 1);
}

static void test_sink_on_wave(void *ctx, unsigned number, const struct wave *w) {
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    if (number != window_number || w == NULL) return;
    atomic_store(&s->last_wave_start, w->start);
    atomic_fetch_add(&s->wave_calls, 1);
}

static void test_sink_on_name(void *ctx, int which, const struct name_picture *np) {
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    if (which >= 0 && np != NULL && np->w > 0) atomic_fetch_add(&s->name_calls, 1);
}

static void test_sink_on_forget_names(void *ctx) {
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    atomic_fetch_add(&s->forget_names_calls, 1);
}

static void test_sink_on_effect_event(void *ctx, int event_code) {
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    atomic_store(&s->last_effect, event_code);
    atomic_fetch_add(&s->effect_calls, 1);
}

static void test_sink_on_scale_seen(void *ctx, const char *sc_root, const char *sc_name) {
    struct test_sink_ctx *s = ctx;
    s61_assert(s == &sink_ctx);
    snprintf(s->last_scale, sizeof s->last_scale, "%s %s", sc_root, sc_name);
    atomic_fetch_add(&s->scale_calls, 1);
}

static void test_sink_meters_and_window(void) {
    static const levels_sink_t custom = {
        .on_levels = test_sink_on_levels,
        .on_parts = test_sink_on_parts,
        .on_copy = test_sink_on_copy,
        .on_copies = test_sink_on_copies,
        .on_wave = test_sink_on_wave,
        .on_name = test_sink_on_name,
        .on_forget_names = test_sink_on_forget_names,
        .on_effect_event = test_sink_on_effect_event,
        .on_scale_seen = test_sink_on_scale_seen,
    };
    memset(&sink_ctx, 0, sizeof sink_ctx);
    levels_set_sink(&custom, &sink_ctx);

    draw_plain_mixer(1);
    show_page(0, 0);
    sent[0] = -99;
    wanted = 1;
    usleep(350000);
    levels_stats_t st;
    levels_get_stats(&st);
    expect("custom sink receives meters without touching globals",
           atomic_load(&sink_ctx.levels_calls) > 0
           && atomic_load(&sink_ctx.last_level0) == level_of(1)
           && sent[0] == -99);
    expect("levels_get_stats reports active capture health",
           st.buffers_mapped == 2 && st.upright_detected == 1
           && st.borrow_attempts > 0 && st.last_errno == 0 && st.fault_count == 0);

    wanted = 0;
    copies_made = 0;
    scales_seen = 0;
    scale_seen[0] = '\0';
    draw_window(32, 5, 1247, 732);
    draw_scale('D', '#', "Dorian", 1);
    show_page(0, 0);
    pad_perform = 1;
    window_number = 900;
    usleep(450000);
    expect("custom sink receives window copy and scale without touching globals",
           atomic_load(&sink_ctx.copy_calls) > 0
           && atomic_load(&sink_ctx.last_copy_rows) == WINDOW_ROWS
           && atomic_load(&sink_ctx.scale_calls) == 1
           && strcmp(sink_ctx.last_scale, "D# Dorian") == 0
           && copies_made == 0 && scales_seen == 0);
    pad_perform = 0;
    window_number = 0;
}

static void test_sink_wave_seq_and_reset(void) {
    waves_made = 0;
    draw_samples(3, 0, 640);
    show_page(0, 0);
    wave_kind = 1;
    wave_layer = 3;
    window_number = 901;
    usleep(700000);
    expect("custom sink receives waveform without touching globals",
           atomic_load(&sink_ctx.wave_calls) >= 1
           && atomic_load(&sink_ctx.last_wave_start) == 232
           && waves_made == 0);
    wave_kind = 0;
    window_number = 0;

    remove("/tmp/sequences.lua");
    said = -1;
    names_seen = 42;
    fill(0, 0, 1280, 60, 0x2F2F34);
    fill(60, 230, 1160, 100, 0xC7CDE1);
    fill(300, 710, 500, 80, 0x2F2F34);
    show_page(0, 0);
    sequences_wanted = 99;
    usleep(450000);
    expect("custom sink receives sequence events without touching globals",
           atomic_load(&sink_ctx.forget_names_calls) >= 1
           && atomic_load(&sink_ctx.effect_calls) >= 1
           && atomic_load(&sink_ctx.last_effect) == EFFECTS_SEQUENCES
           && said == -1 && names_seen == 42);
    sequences_wanted = -1;
    remove("/tmp/sequences.lua");

    levels_set_sink(NULL, NULL);
    int prev_levels = atomic_load(&sink_ctx.levels_calls);
    draw_plain_mixer(1);
    show_page(0, 0);
    sent[0] = -99;
    wanted = 1;
    usleep(350000);
    expect("resetting levels_set_sink(NULL, NULL) restores default sink",
           sent[0] == level_of(1) && atomic_load(&sink_ctx.levels_calls) == prev_levels);
    wanted = 0;
    usleep(300000);
    levels_stats_t st;
    levels_get_stats(&st);
    expect("levels_get_stats reports zero mapped buffers when idle", st.buffers_mapped == 0);
}

static void test_thread(void) {
    int writable;
    shared = mmap(NULL, sizeof *shared, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    start_app();
    show(1, 8);
    strcpy(view.source, "mixer");
    for (int i = 0; i < 8; i++) view.track[i].color = 0x00AAFF;
    draw_plain_mixer(1);
    show_page(1, 0);
    levels_start();
    usleep(300000);
    expect("nothing is borrowed until meters are wanted", borrowed_maps(&writable) == 0);
    char strips[METER_STRIPS][METER_STRIP_NAME];
    expect("the Volume tab does not pass for the Effects tab", !levels_effects_strips(strips));
    fill(16, 739, 181, 6, 0x242428);
    fill(16 + 639, 739, 181, 6, 0xD31145);
    show_page(1, 0);
    int read_them = levels_effects_strips(strips) && strcmp(strips[0], "t1") == 0 && strcmp(strips[7], "t8") == 0;
    draw_plain_mixer(9);
    fill(16, 739, 181, 6, 0x242428);
    fill(16 + 639, 739, 181, 6, 0xD31145);
    show_page(1, 0);
    expect("the tracks on the Effects tab", read_them && levels_effects_strips(strips) && strcmp(strips[0], "t9") == 0 && strcmp(strips[7], "t16") == 0);
    usleep(300000);
    expect("and the buffers go back", borrowed_maps(&writable) == 0);
    test_inserts();
    test_waveform();
    draw_plain_mixer(1);
    show_page(1, 0);
    wanted = 1;
    usleep(400000);
    expect("the thread finds the app's meters", sent[0] == level_of(1) && sent[7] == level_of(8) && sent[8] == -1);
    expect("each buffer is borrowed once, read-only", borrowed_maps(&writable) == 2 && writable == 0);

    int stale = 0;
    for (int round = 0; round < 6; round++) {
        draw_plain_mixer(1);
        show_page(0, 0);
        usleep(150000 + 7000 * (unsigned)round);
        draw_plain_mixer(9);
        show_page(0, 0);
        usleep(170000);
        for (int i = 0; i < 8; i++) stale += sent[i] != -1;
    }
    expect("tracks 9-16 never pass for 1-8, even in the same color", stale == 0);

    draw_plain_mixer(1);
    show_page(0, 0);
    usleep(170000);
    int before = sent[0];
    for (int wiping = 1; wiping <= 2; wiping++) {
        shared->wiping = wiping;
        usleep(150000);
        lowest = before;
        usleep(2500000);
        expect(wiping == 1 ? "a bar that is being drawn does not drop out" : "nor do all while the page is being drawn", lowest == level_of(1));
        shared->wiping = 0;
        usleep(20000);
    }
    // A louder and a softer first track.
    fill(48, BOTTOM_ROW - 400, 33, 400, 0x00AAFF);
    show_page(0, 0);
    usleep(75000);
    int loud = sent[0];
    fill(48, BOTTOM_ROW - 400, 33, 390, 0x1E1D1E);
    show_page(0, 0);
    usleep(150000);
    expect("a rise shows at once and a fall soon after", loud > 3 * before && sent[0] == (10 * METER_H + METER_FULL / 2) / METER_FULL);
    draw_plain_mixer(1);
    show_page(0, 0);
    usleep(150000);
    draw_main(0x00AAFF, METER_FULL, METER_FULL / 2);
    show_page(0, 1);
    usleep(150000);
    expect("an older turned picture does not count", before == level_of(1) && sent[0] == -1);
    strcpy(view.source, "main");
    view.current = 2;
    usleep(150000);
    expect("the Main page is read too", sent[2] == METER_H && sent[8] == METER_H / 2);
    draw_main_wide(0x00AAFF, 181, 362, 0);
    show_page(0, 0);
    usleep(250000);
    expect("its wide strips give the same levels", sent[2] == METER_H / 2 && sent[8] == METER_H);
    draw_main_wide(0x00AAFF, 362, 181, 1);
    show_page(0, 0);
    usleep(250000);
    expect("a return beside the track is not the main output", sent[2] == METER_H && sent[8] == -1);

    // What the script asks for on its page with the sequences: here the MPC's keyboard is all there is to see.
    char line[200] = "";
    remove("/tmp/sequences.lua");
    fill(0, 0, 1280, 800, 0x171717);
    show_page(0, 0);
    said = wanted = 0;
    sequences_wanted = 5;
    usleep(400000);
    int none_there = said == EFFECTS_SEQUENCES;
    fill(0, 0, 1280, 60, 0x2F2F34);
    fill(60, 230, 1160, 100, 0xC7CDE1);
    fill(300, 710, 500, 80, 0x2F2F34);
    said = 0;
    show_page(0, 0);
    usleep(600000);
    FILE *f = fopen("/tmp/sequences.lua", "r");
    if (f && !fgets(line, sizeof line, f)) line[0] = 0;
    if (f) fclose(f);
    remove("/tmp/sequences.lua");
    expect("the script hears when the MPC's keyboard opens", none_there && said == EFFECTS_SEQUENCES && strstr(line, "screen = \"keys\""));
    sequences_wanted = -1;
    said = 0;
    wanted = 1;

    // The timeline of Arrange, one track after the other.
    draw_arrange(12, 40);
    show_page(0, 0);
    show(1, 8);
    strcpy(view.source, "arrange");
    usleep(2000000);
    int right = 1, extra = 0;
    for (int i = 0; i < 8; i++)
        for (int cell = 0; cell < LANE_CELLS; cell++)
            if (part_at(i, cell)) extra += cell != 3 * (i + 1) + 1;
            else right = right && cell != 3 * (i + 1) + 1;
    expect("what a track has on the timeline is found, and nothing else", right && extra == 0);
    show(9, 4);
    strcpy(view.source, "arrange");
    memset(parts, 0, sizeof parts);
    usleep(1000000);
    expect("tracks further down as well, if the MPC shows them", part_at(0, 28) && part_at(3, 37) && !parts[4][0]);
    view.track[1].color ^= 0x707070;
    memset(parts, 0, sizeof parts);
    usleep(1000000);
    expect("but not if the lanes are other tracks", !parts[0][0] && !parts[1][0]);
    show(1, 8);
    for (int i = 0; i < 8; i++) view.track[i].color = 0x00AAFF;
    strcpy(view.source, "mixer");

    // The upright picture shows something else, a turned one still has the mixer. That holds after
    // the S61 has left its Mixer page and come back, too.
    draw_plain_mixer(1);
    show_page(0, 0);
    usleep(150000);
    draw_main(0x00AAFF, METER_FULL, METER_FULL / 2);
    show_page(0, 1);
    wanted = 0;
    usleep(300000);
    wanted = 1;
    usleep(300000);
    expect("nor does it after the page was left", sent[0] == -1);

    draw_plain_mixer(1);
    show_page(1, 0);
    usleep(1300000);
    expect("new buffers of the app are found", sent[7] == level_of(8) && borrowed_maps(&writable) == 2);
    wanted = 0;
    usleep(300000);
    expect("the buffers go back when no meters are wanted", borrowed_maps(&writable) == 0);

    // The same thread and buffers for a window.
    draw_behind();
    draw_window(214, 55, 1065, 682);
    draw_words(300, 300, 30, 0xFFFFFF);
    show_page(0, 0);
    window_number = 1;
    usleep(400000);
    int first = copies_made;
    usleep(400000);
    expect("a window is copied once while nothing changes", first >= 1 && copies_made == first && !copy_missing && copy_rows == WINDOW_ROWS && !no_copies);
    draw_words(300, 300, 30, 0x00FF00);
    show_page(0, 0);
    usleep(250000);
    expect("a change comes over by itself", copies_made > first && copies_made <= first + 2 && copy_rows < 40);
    draw_behind();
    show_page(0, 0);
    usleep(300000);
    int patient = !copy_missing;
    usleep(900000);
    expect("no window to be found: the S61 is told, after a while", patient && copy_missing);
    draw_window(172, 244, 1107, 493);
    show_page(0, 0);
    window_number = 2;
    usleep(400000);
    expect("the next one is copied again", !copy_missing);
    // Pad Perform tells its scale.
    draw_window(32, 5, 1247, 732);
    draw_scale('F', '#', "Lydian", 1);
    show_page(0, 0);
    pad_perform = 1;
    window_number = 20;
    usleep(400000);
    expect("the script hears of the scale in Pad Perform", scales_seen == 1 && strcmp(scale_seen, "F# Lydian") == 0);
    draw_scale('B', 'b', "Natural Minor", 0);
    show_page(0, 0);
    usleep(400000);
    int second = scales_seen == 2 && strcmp(scale_seen, "Bb Natural Minor") == 0;
    draw_scale(0, 0, "", 0);
    show_page(0, 0);
    usleep(300000);
    expect("of each new one once, and of none where there is none", second && scales_seen == 2);
    pad_perform = 0;
    // A page, then another of the same number: the script's texts come one after the other.
    draw_own_page();
    show_page(0, 0);
    said = -1;
    plugin_page = -MPC_BROWSER;
    window_number = 3;
    usleep(500000);
    expect("a page is copied, and the script hears of it", !copy_missing && said == PLUGIN_TABS + PAGE_ITSELF && window.page == MPC_BROWSER && window.pieces > 5);
    said = -1;
    plugin_page = -MPC_LIST_EDIT;
    usleep(500000);
    expect("another page gets its own plan", said == PLUGIN_TABS + PAGE_ITSELF && window.page == MPC_LIST_EDIT);
    fill(0, 0, 640, 109, PAGE_BACK), fill(0, 109, 640, 691, TITLE_BACK), fill(640, 0, 640, 800, 0x060606);
    show_page(0, 0);
    usleep(500000);
    expect("the script hears of a list over it", said == PLUGIN_TABS + PAGE_LIST);
    plugin_page = 0;
    window_number = 0;
    usleep(300000);
    expect("the buffers go back when the window is closed", borrowed_maps(&writable) == 0);
    test_sink_meters_and_window();
    test_sink_wave_seq_and_reset();
    draw_plain_mixer(1);
    show_page(0, 0);

    int files = open_files();
    for (int i = 0; i < 6; i++) {
        wanted = 1;
        usleep(260000);
        wanted = 0;
        usleep(260000);
    }
    expect("no descriptor stays open", open_files() == files);
    wanted = 1;
    usleep(400000);
    for (int i = 0; i < 3000; i++) {
        levels_fault();                      // a crash of another thread is none of the meters' business
        usleep(20);
    }
    expect("only a fault of the meters themselves ends them", sent[7] == level_of(8));
    kill(app, SIGKILL);
    waitpid(app, NULL, 0);
    usleep(1300000);
    expect("no meters once the app has ended", sent[0] == -1 && borrowed_maps(&writable) == 0);

    // The app starts again and shows the mixer only in a buffer that it makes later.
    start_app();
    draw_plain_mixer(1);
    show_page(3, 0);
    usleep(3300000);
    before = borrowed_maps(&writable);
    show_page(4, 2);
    usleep(3300000);
    expect("buffers that come later are found", before == 2 && sent[7] == level_of(8));
    kill(app, SIGKILL);
    waitpid(app, NULL, 0);

    wanted = 0;
    start_app();
    show_page(1, 2);
    usleep(300000);
    wanted = 1;
    usleep(400000);
    expect("a turned picture will do where there is no other", sent[0] == level_of(1));
    show_page(0, 0);
    usleep(150000);
    before = sent[0];
    signal(SIGBUS, on_fault);
    show_page(2, 0);
    usleep(300000);
    expect("memory that goes away ends the meters and nothing else", before == level_of(1) && sent[0] == -1 && borrowed_maps(&writable) == 0 && no_copies);
    levels_stats_t fault_stats;
    levels_get_stats(&fault_stats);
    expect("levels_get_stats records fault count after SIGBUS",
           fault_stats.fault_count == 1 && fault_stats.buffers_mapped == 0);
    kill(app, SIGKILL);
    waitpid(app, NULL, 0);
}

int main(void) {
    static uint32_t empty[800][1280];
    buffers[0].map = &empty[0][0];
    buffers[1].map = &page[0][0];
    buffer_count = 2;

    check_scales();
    memset(page, 0, sizeof page);
    // Every place the MPC can scroll to, against every group of eight on the S61.
    int numbers = 1, right = 1, alone = 1;
    for (int first = 1; first <= 121; first++) {
        draw_mixer(first, 8, first + first % 9);
        struct picture p = {&page[0][0], 0, 0};
        numbers = numbers && meters_first_track(&p) == first;
        for (int group = 1; group <= 121; group += 8) {
            show(group, 8);
            if (!read_page(0)) { right = 0; continue; }
            for (int i = 0; i < 8; i++) {
                int track = group + i, on = track >= first && track < first + 8;
                int want = ((100 + 3 * track) * METER_H + METER_FULL / 2) / METER_FULL;
                if (on ? abs(levels[i][0] - want) > 1 || levels[i][1] != 0 : levels[i][0] != -1) right = 0;
            }
            alone = alone && levels[8][0] == -1;
        }
    }
    expect("the first track's number is read, 1 to 121", numbers);
    expect("each meter goes to its own track, and only if the MPC shows it", right);
    expect("the Track Mixer gives no level for the main output", alone);

    draw_mixer(6, 3, 0);
    show(1, 8);
    expect("three tracks are three meters", read_page(0) && levels[4][0] == -1 && levels[5][0] > 0 && levels[7][0] > 0);
    view.track[6].color ^= 0x404040;
    expect("a track whose color does not fit gets no meter", read_page(0) && levels[5][0] > 0 && levels[6][0] == -1);

    // Submix 4 after three tracks, with the number and the color that track 4 has.
    draw_mixer(1, 8, 0);
    show(1, 8);
    for (int s = 3; s < 8; s++) {
        draw_icon(s, s < 5 ? 'B' : s == 5 ? 'R' : 'O', color_of(1 + s));
    }
    expect("submixes, returns and outputs are not tracks", read_page(0) && levels[2][0] > 0 && levels[3][0] == -1 && levels[5][0] == -1 && levels[7][0] == -1);
    static const char *const kinds[] = {"t1", "t2", "t3", "s4", "s5", "r6", "o7", "o8"};
    char names[METER_STRIPS][METER_STRIP_NAME];
    struct picture effects = {&page[0][0], 0, 0};
    fill(16, 739, 181, 6, 0x242428);
    fill(16 + 639, 739, 181, 6, 0xD31145);
    int named = meters_effects_strips(&effects, names);
    for (int s = 0; s < 8; s++) named = named && strcmp(names[s], kinds[s]) == 0;
    for (int y = 0; y < 736; y++) memmove(&page[y][4], &page[y][0], 1276 * sizeof page[0][0]);
    named = named && meters_effects_strips(&effects, names);
    for (int s = 0; s < 8; s++) named = named && strcmp(names[s], kinds[s]) == 0;
    expect("each strip has a name of its own, at the far end too", named);
    for (int y = 0; y < 736; y++) memmove(&page[y][0], &page[y][6], 1274 * sizeof page[0][0]);
    named = meters_effects_strips(&effects, names);
    for (int s = 0; s < 8; s++) named = named && strcmp(names[s], kinds[s]) == 0;
    expect("and a bit further left", named);
    fill(0, 0, 160, 736, 0x171717);
    named = meters_effects_strips(&effects, names) && names[0][0] == '\0';
    for (int s = 1; s < 8; s++) named = named && strcmp(names[s], kinds[s]) == 0;
    expect("also after the place for a new track", named);
    draw_mixer(1, 8, 0);
    for (int s = 0; s < 8; s++) fill(3 + 159 * s + 9, 18, 14, 14, color_of(1 + s));
    expect("a track with a square icon is one", read_page(0) && levels[0][0] > 0 && levels[7][0] > 0);

    // Submixes, returns and outputs, wherever the MPC's mixer stands and whichever is current.
    static const int pages_of_masters[2][8] = {{8, 9, 10, 11, 12, 13, 14, 15}, {0, 1, 2, 3, 4, 5, 6, 7}};
    int own = 1, no_track = 1;
    for (int tracks = 0; tracks < 8; tracks++) {
        for (int master = 0; master <= (tracks ? 0 : 20); master++) {
            for (int s = 0; s < 8; s++) {
                shifted = tracks ? 0 : s % 2 * 4;
                draw_masters(1, tracks, master, s < tracks ? -1 : master + s - tracks);
                for (int k = 0; k < 2; k++) {
                    show_masters(pages_of_masters[k]);
                    own = own && read_page(0);
                    for (int i = 0; i < 8; i++) {
                        int m = pages_of_masters[k][i], on = m >= master && m < master + 8 - tracks;
                        int want = on ? ((60 + 9 * m) * METER_H + METER_FULL / 2) / METER_FULL : -1;
                        own = own && abs(levels[i][0] - want) <= on;
                    }
                }
                show(1, 8);
                for (int i = 0; i < 8; i++) view.track[i].color = i < tracks ? color_of(1 + i) : master_color(master + i - tracks);
                read_page(0);
                for (int i = 0; i < 8; i++) no_track = no_track && (levels[i][0] >= 0) == (i < tracks);
            }
        }
    }
    shifted = 0;
    expect("each submix, return and output has its own meter, and only if the MPC shows it", own);
    expect("none of them passes for a track with its number and color", no_track);
    int none = 1;
    show_masters(pages_of_masters[0]);
    for (int wrong = 0; wrong < 4; wrong++) {
        draw_masters(1, 0, 8, -1);
        if (wrong == 0) draw_number(35, NUMBER_Y, 2, master_color(8), 0x1E1D1E);                  // two returns 2
        if (wrong == 1) draw_number(35 + 7 * 159, NUMBER_Y, 7, master_color(15), 0x1E1D1E);       // output 7 after 3
        if (wrong >= 2) fill(12 + 3 * 159, 17, 16, 16, 0x1E1D1E), draw_icon(3, wrong == 2 ? 'B' : 'O', master_color(11));
        none = none && read_page(0);
        for (int i = 0; i < 8; i++) none = none && levels[i][0] == -1;
    }
    expect("no meters for them if numbers and icons do not agree", none);
    draw_masters(1, 0, 8, -1);
    view.track[4].color ^= 0x404040;
    expect("nor for one with another color", read_page(0) && levels[3][0] > 0 && levels[4][0] == -1 && levels[5][0] > 0);

    draw_mixer(9, 8, 0);
    show(9, 8);
    read_page(0);
    for (int i = 0; i < 8; i++) view.track[i].color = 0x00AAFF;
    for (int s = 0; s < 8; s++) fill(3 + 159 * s, 0, 157, 5, 0x00AAFF);
    draw_number(35, NUMBER_Y, 88, color_of(9), 0x1E1D1E);
    expect("no meters if the numbers make no sense", read_page(0) && levels[0][0] == -1 && levels[7][0] == -1);

    draw_main(0x00AAFF, METER_FULL, METER_FULL / 2);
    show(9, 8);
    view.current = 3;
    view.track[3].color = 0x00ABFE;
    expect("the Main page fills the current track and the output", read_page(1) && levels[3][0] == METER_H && levels[3][1] == METER_H &&
           levels[2][0] == -1 && levels[8][0] == METER_H / 2);
    view.track[3].color = 0xFFAA00;
    expect("the Main page's meter needs the right color too", read_page(1) && levels[3][0] == -1 && levels[8][0] == METER_H / 2);
    view.current = -1;
    expect("only the output if the S61 does not show the current track", read_page(1) && levels[3][0] == -1 && levels[8][0] == METER_H / 2);
    expect("the Main page is not taken for the Track Mixer", !read_page(0));
    fill(100, 300, 600, 300, 0x2F2F34);
    expect("no meters with a window over them", !read_page(1));
    buffer_count = 0;
    upright = 0;
    test_windows();
    test_plugin();
    test_pages();
    test_thread();
    printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures != 0;
}
