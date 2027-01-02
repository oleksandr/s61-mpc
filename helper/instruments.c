// Choosing an instrument for a plugin track, a keygroup for a keygroup track, a kit for a drum
// track, or a sample for a layer of a pad.
//
// A script can load a preset file (.xpl) onto the current track, which gives it that preset's
// instrument, and a file of a keygroup (.xpm or .xty) or a drum kit (.xpm or .xtd). It cannot
// look at the drives, so this program lists what is there and tells it the path of what was
// chosen. An instrument that has no preset files gets one here, with nothing in it but its name:
// it then starts with its first preset.
//
// Other tracks are .xpm files too. What one is stands at the start of each, so every one has to
// be opened once. That can take a while on a full card: the list fills while the user looks, and
// what a file was is remembered.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "instruments.h"
#include "effects.h"
#include "library.h"
#include "s61_assert.h"
#include "screens.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#if defined(__APPLE__)
#define st_mtim st_mtimespec  // Darwin's struct stat names the nanosecond mtime field differently.
#endif
#include <unistd.h>

#define PATH_FILE EFFECTS_FOLDER "/path.lua"         /* must match the script */
#define PRESET_FILE EFFECTS_FOLDER "/next.xpl"
#define SAMPLE_FILE EFFECTS_FOLDER "/sample.lua"     /* must match the script */
#define FACTORY EFFECTS_ROOT "/usr/share/Akai/SME0/Factory Tracks"

#define ROWS 7                               /* of the list on the left screen */
#define ITEMS 6                              /* and on the right one */
#define BAR 194                              /* the height of the scroll bar */
#define DEPTH 8                              /* folders in folders, where all are searched */
#define DISK_DEPTH 24                        /* and where the user opens them */
#define WORK_MS 20                           /* then see whether a command has come */
#define READ_MS 100                          /* a folder that takes longer is read bit by bit */
#define SHOW_MS 200                          /* how often the list shows what was found */
#define DRIVES_MAX 16

#define DIR_ENTRIES_MAX 200000
#define WAITING_FOLDERS_MAX 200000
#define PACKED_CHUNKS_MAX 65536
#define SEEN_ROOM_MAX (1u << 22)
#define VISIT_COUNT_MAX 200000
#define PLACE_FOLDERS_MAX 65536
#define LIST_ENTRIES_MAX 200000
#define FACTS_SAMPLES_MAX 200000
#define MEMINFO_LINES_MAX 4096
#define PROJECT_SAMPLES_MAX 100000
#define WORK_STEPS_MAX 100000
#define AUDIO_CHUNKS_MAX 64
#define ATTR_BYTES_MAX 4096u
#define MARK_LINES_MAX 200000

S61_STATIC_ASSERT(ROWS > 0, "ROWS must be positive");
S61_STATIC_ASSERT(ITEMS > 0, "ITEMS must be positive");
S61_STATIC_ASSERT(DEPTH > 0, "DEPTH must be positive");
S61_STATIC_ASSERT(DISK_DEPTH > 0, "DISK_DEPTH must be positive");
S61_STATIC_ASSERT(DRIVES_MAX == 16, "DRIVES_MAX must match fixed drives array");

enum { PLUGINS, KEYGROUPS, KITS, SAMPLES, KINDS };
enum { EXPANSIONS, MINE, DISKS, TABS };

typedef struct { char *name, *path; List files; } Folder;
typedef struct { Folder *folder; int count; } Place;

static struct {
    int open, kind;
    struct { int tab, row, item, inside; char name[NAME]; } plugin;
    int tab[KINDS];                          /* of the keygroups and of the kits */
    struct { int row, folder; } at[KINDS][2];/* in the first two. folder: opened, or -1 */
    int moved;                               /* encoder was used since the list opened */
    char marked[PATH_MAX];                   /* file or folder that the screen marks, or "" */
} list = {
    .at = {
        [KEYGROUPS] = {{0, -1}, {0, -1}},
        [KITS] = {{0, -1}, {0, -1}},
        [SAMPLES] = {{0, -1}, {0, -1}}
    },
    .tab = {[SAMPLES] = DISKS}               /* samples have no other tab */
};

static Place places[KINDS][2];               /* what the last look at the drives found */
static int looked;                           /* there was one */

// The third tab: the drives, and any folder on them.
typedef struct {
    char *path[DISK_DEPTH];                  /* the folders opened, one in the other */
    int row[DISK_DEPTH + 1], depth;
    List rows;                               /* a folder's name starts with a / */
    int read, kind;                          /* the kind of files that the rows are */
    DIR *dir;                                /* folder being read; list is empty until done */
    char want[PATH_MAX];                     /* file to mark once the folder is read, or "" */
} Disks;
static Disks disks, other_disks;             /* samples have their own: see use_disks */

static struct {
    Entry entry[DRIVES_MAX];
    dev_t device[DRIVES_MAX];
    ino_t inode[DRIVES_MAX];
    int count;
} drives;

static const char *path_base(const char *path) {
    s61_assert(path != NULL);
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static long long now_ms(void) {
    struct timespec t;
    int rc = clock_gettime(CLOCK_MONOTONIC, &t);
    s61_assert(rc == 0);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

// ---------------------------------------------------------------- the drives
static int is_empty(const char *folder) {
    s61_assert(folder != NULL);
    DIR *d = opendir(folder);
    struct dirent *e;
    int found = 0;
    for (int n = 0; d && !found && n < DIR_ENTRIES_MAX && (e = readdir(d)) != NULL; n++) {
        found = e->d_name[0] != '.';
    }
    if (d) closedir(d);
    return !found;
}

// The same drive can be there under two paths.
static void add_drive(const char *name, const char *path) {
    s61_assert(name != NULL);
    s61_assert(path != NULL);
    struct stat s;
    int n = drives.count;
    s61_assert(n >= 0);
    s61_assert(n <= DRIVES_MAX);
    if (n == DRIVES_MAX || stat(path, &s) != 0 || !S_ISDIR(s.st_mode) || is_empty(path)) return;
    for (int i = 0; i < n; i++) {
        if (drives.device[i] == s.st_dev && drives.inode[i] == s.st_ino) return;
    }
    char *dup_name = lib_strdup(name);
    char *dup_path = lib_strdup(path);
    if (!dup_name || !dup_path) {
        lib_free(dup_name);
        lib_free(dup_path);
        return;
    }
    drives.entry[n] = (Entry){dup_name, dup_path};
    drives.device[n] = s.st_dev;
    drives.inode[n] = s.st_ino;
    drives.count++;
}

static void look_at_media(const char *path) {
    s61_assert(path != NULL);
    const char *name = path_base(path);
    if (strcmp(name, "acvs-synths") == 0 || strcmp(name, "az01-internal") == 0) return;
    if (strcmp(name, "acvs-content") != 0) {
        add_drive(name, path);
    } else if (drives.count == 0 || strcmp(drives.entry[0].name, "Internal storage") != 0) {
        add_drive("Internal storage", path);
    }
}

static void find_drives(void) {
    s61_assert(drives.count >= 0);
    s61_assert(drives.count <= DRIVES_MAX);
    for (int i = 0; i < drives.count; i++) {
        lib_free(drives.entry[i].name);
        lib_free(drives.entry[i].path);
    }
    drives.count = 0;
    add_drive("Internal storage", EFFECTS_ROOT "/storage");
    add_drive("Internal SSD", EFFECTS_ROOT "/nvme");
    add_drive("Factory content", EFFECTS_ROOT "/synths");
    add_drive("SD card", EFFECTS_ROOT "/sdcard");
    look_in(EFFECTS_ROOT "/media", look_at_media);
}

// ---------------------------------------------------------------- projects
#define OPEN_FILE EFFECTS_ROOT "/data/Settings/MPC/CurrentProject"
#define PROJECTS_FILE EFFECTS_FOLDER "/projects.lua"         /* must match the script */
#define PROJECTS 20
#define STARTERS 200
#define PROJECT_MS 4000                      /* then tell what was found so far */
#define USUAL_MS 8000                        /* where projects usually are; script waits 10 s */
#define FAR_MS 3000                          /* after this it goes nowhere else */

S61_STATIC_ASSERT(PROJECTS > 0, "PROJECTS must be positive");
S61_STATIC_ASSERT(STARTERS > 0, "STARTERS must be positive");

static struct {
    struct { char *path; time_t at; int drive, bought; } project[PROJECTS + 1];
    int count;
    struct { char *path; int drive; } starter[2][STARTERS];  /* demos and templates */
    int starters[2];
    long long until;
} newest;

static int ends_with(const char *name, const char *ending);
static char *name_of(const char *path, int place);

static struct stat open_before;              // OPEN_FILE when the helper started
void projects_start(void) {
    static int done;
    if (!done && stat(OPEN_FILE, &open_before) != 0) memset(&open_before, 0, sizeof open_before);
    done = 1;
}

// Path of the project that is open, as the MPC knows it. Returns 0 if not known, and an empty
// path for a project that was not saved yet.
static int open_project(char *path, size_t size) {
    s61_assert(path != NULL);
    s61_assert(size > 0);
    struct stat now;
    if (stat(OPEN_FILE, &now) != 0 ||
        (now.st_ino == open_before.st_ino &&
         now.st_mtim.tv_sec == open_before.st_mtim.tv_sec &&
         now.st_mtim.tv_nsec == open_before.st_mtim.tv_nsec)) {
        return 0;
    }
    char *text = read_file(OPEN_FILE);
    static const char key[] = "name=\"lastProjectPath\" val=\"";
    const char *p = text ? strstr(text, key) : NULL;
    const char *end = p ? strchr(p + sizeof key - 1, '"') : NULL;
    if (end) unescape(path, size, p + sizeof key - 1, end);
    lib_free(text);
    return end != NULL;
}

// Value of a text in a project, such as "scaleType": "Major". Returns 0 if not there.
static int text_in(const char *data, const char *name, char *to, size_t size) {
    s61_assert(data != NULL);
    s61_assert(name != NULL);
    s61_assert(to != NULL);
    s61_assert(size > 0);
    const char *p = strstr(data, name);
    if (!p) return 0;
    p += strlen(name);
    p += strspn(p, ": \t\r\n");
    const char *end = *p == '"' ? strchr(++p, '"') : NULL;
    if (!end || end == p || (size_t)(end - p) >= size) return 0;
    memcpy(to, p, (size_t)(end - p));
    to[end - p] = 0;
    return 1;
}

// Scale that the MPC's Pad Perform has in a project. Returns 0 if none, -1 if unreadable.
#define PERFORM "\"padPerformSettings\""
#define PERFORM_SIZE 2048                    /* that part of the project, and more */
static int read_scale(const char *path, char root[8], char name[NAME]) {
    s61_assert(path != NULL);
    s61_assert(root != NULL);
    s61_assert(name != NULL);
    char data[65536 + PERFORM_SIZE + 1];
    size_t kept = 0;
    int n = 0, found = 0;
    void *file = load_zlib() ? open_packed(path) : NULL;
    if (!file) return -1;
    for (int chunk = 0; chunk < PACKED_CHUNKS_MAX &&
         (n = read_packed(file, data + kept, 65536)) > 0; chunk++) {
        size_t size = kept + (size_t)n;
        s61_assert(size < sizeof data);
        data[size] = 0;
        if (!found) {
            char *at = memmem(data, size, PERFORM, sizeof PERFORM - 1);
            if (at && (size_t)(data + size - at) >= PERFORM_SIZE) {
                int ok = text_in(at, "\"scaleType\"", name, NAME) &&
                         text_in(at, "\"baseNote\"", root, 8);
                found = ok ? 1 : -1;
            }
        }
        kept = size < PERFORM_SIZE ? size : PERFORM_SIZE;
        memmove(data, data + size - kept, kept);
    }
    data[kept] = 0;
    if (!found) {
        char *at = memmem(data, kept, PERFORM, sizeof PERFORM - 1);
        found = at && text_in(at, "\"scaleType\"", name, NAME) &&
                text_in(at, "\"baseNote\"", root, 8);
    }
    return close_packed(file) != 0 || n < 0 ? -1 : found > 0;
}

// Tells the scale of the open project if there is news of it. again: in any case.
static int tell_scale(int again) {
    static char last[PATH_MAX];
    static struct stat before;
    static int told;
    char now[PATH_MAX], path[PATH_MAX];
    char root[8] = "C", name[NAME] = "Major";
    struct stat s = {0};
    if (again) told = 0;
    if (!open_project(now, sizeof now)) return 0;
    if (now[0]) {
        int path_len = snprintf(path, sizeof path, "%s%s", EFFECTS_ROOT, now);
        if (path_len < 0 || (size_t)path_len >= sizeof path || stat(path, &s) != 0) return 0;
        if (told && strcmp(now, last) == 0 && same_file(&s, &before)) return 0;
        int there = read_scale(path, root, name);
        if (there < 0) return 0;
        if (!there) root[0] = name[0] = 0;
    } else if (told && !last[0]) {
        return 0;
    }
    if (!write_scale(SCALE_FILE, root, name)) return 0;
    copy(last, sizeof last, now, strlen(now));
    before = s;
    told = 1;
    return EFFECTS_SCALE;
}

// The part of a path that follows a folder name, or NULL.
static const char *after(const char *path, const char *name) {
    s61_assert(name != NULL);
    s61_assert(name[0] != 0);
    const char *p = path ? strcasestr(path, name) : NULL;
    return p ? p + strlen(name) - 1 : NULL;
}

typedef struct Waiting { struct Waiting *next; int drive; char path[]; } Waiting;
static struct { Waiting *first, *last; } waiting[DEPTH + 1];
static int waiting_total;

static void wait_in_row(int row, int drive, const char *path) {
    s61_assert(row >= 0);
    s61_assert(drive >= 0);
    s61_assert(path != NULL);
    if (row > DEPTH || waiting_total >= WAITING_FOLDERS_MAX) return;
    size_t size = strlen(path) + 1;
    s61_assert(size <= PATH_MAX);
    Waiting *w = lib_alloc(sizeof *w + size);
    if (!w) return;
    w->next = NULL;
    w->drive = drive;
    memcpy(w->path, path, size);
    if (waiting[row].last) waiting[row].last->next = w;
    else waiting[row].first = w;
    waiting[row].last = w;
    waiting_total++;
}

static int is_usual(const char *name) {
    s61_assert(name != NULL);
    static const char *const names[] = {
        "MPC Documents", "Projects", "Expansions", "Demos", "Templates"
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (strcasecmp(name, names[i]) == 0) return 1;
    }
    return 0;
}

static void record_project(const char *path, int drive, time_t mtime) {
    s61_assert(path != NULL);
    s61_assert(drive >= 0);
    s61_assert(drive < drives.count);
    const char *pack = after(path, "/Expansions/");
    const char *inside = pack ? strchr(pack + 1, '/') : NULL;
    int kind = after(inside, "/Templates/") ? 1 : after(inside, "/Demos/") ? 0 : -1;
    if (kind >= 0) {
        if (newest.starters[kind] == STARTERS) return;
        char *dup = lib_strdup(path);
        if (!dup) return;
        newest.starter[kind][newest.starters[kind]].drive = drive;
        newest.starter[kind][newest.starters[kind]++].path = dup;
        return;
    }
    int at = newest.count, bought = pack != NULL;
    while (at > 0 &&
           (newest.project[at - 1].bought > bought ||
            (newest.project[at - 1].bought == bought && newest.project[at - 1].at < mtime))) {
        at--;
    }
    if (at == PROJECTS) return;
    char *dup = lib_strdup(path);
    if (!dup) return;
    memmove(&newest.project[at + 1], &newest.project[at],
        (size_t)(newest.count - at) * sizeof newest.project[0]);
    newest.project[at].path = dup;
    newest.project[at].at = mtime;
    newest.project[at].drive = drive;
    newest.project[at].bought = bought;
    if (++newest.count > PROJECTS) lib_free(newest.project[--newest.count].path);
}

static void look_for_projects(const char *folder, int drive, int row) {
    s61_assert(folder != NULL);
    s61_assert(drive >= 0);
    s61_assert(row >= 0);
    DIR *d = opendir(folder);
    struct dirent *e;
    for (int n = 0; d && n < DIR_ENTRIES_MAX && now_ms() < newest.until &&
         (e = readdir(d)) != NULL; n++) {
        char path[PATH_MAX];
        struct stat s;
        if (e->d_name[0] == '.' || e->d_type == DT_LNK ||
            ends_with(e->d_name, "Data]") || ends_with(e->d_name, "[AutoSave]")) {
            continue;
        }
        int path_len = snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
        if (path_len < 0 || (size_t)path_len >= sizeof path) continue;
        if (!ends_with(path, ".xpj")) {
            if (e->d_type == DT_DIR || (e->d_type == DT_UNKNOWN && is_folder(path))) {
                wait_in_row(is_usual(e->d_name) ? row : row + 1, drive, path);
            }
            continue;
        }
        if (stat(path, &s) == 0 && S_ISREG(s.st_mode)) record_project(path, drive, s.st_mtime);
    }
    if (d) closedir(d);
}

static void look_on_all_drives(void) {
    long long began = now_ms();
    int looked_in = 0, left = 0;
    waiting_total = 0;
    for (int i = 0; i < drives.count; i++) wait_in_row(0, i, drives.entry[i].path);
    for (int row = 0; row <= DEPTH; row++) {
        for (int n = 0; n < WAITING_FOLDERS_MAX && waiting[row].first != NULL; n++) {
            Waiting *w = waiting[row].first;
            waiting[row].first = w->next;
            if (!w->next) waiting[row].last = NULL;
            newest.until = began + (row < 2 ? USUAL_MS : FAR_MS);
            if (now_ms() < newest.until) {
                look_for_projects(w->path, w->drive, row);
                looked_in++;
            } else {
                left++;
            }
            lib_free(w);
        }
        s61_assert(waiting[row].first == NULL);
        s61_assert(waiting[row].last == NULL);
    }
    logf_("projects: looked in %d folders, %d left, %lld ms",
        looked_in, left, now_ms() - began);
}

// A text for Lua: every byte as a number.
static void put_lua(FILE *f, const char *text, size_t n) {
    s61_assert(f != NULL);
    s61_assert(text != NULL);
    fputc('"', f);
    for (size_t i = 0; i < n && text[i]; i++) fprintf(f, "\\%03u", (unsigned char)text[i]);
    fputc('"', f);
}

static const char *outside(const char *path) {
    s61_assert(path != NULL);
    size_t root_len = strlen(EFFECTS_ROOT);
    s61_assert(strlen(path) >= root_len);
    return path + root_len;
}

// Number for the next version of a project: one more than the highest in its folder.
static int next_number(const char *folder, const char *name, size_t length) {
    s61_assert(folder != NULL);
    s61_assert(name != NULL);
    DIR *d = opendir(folder);
    struct dirent *e;
    int next = 2;
    for (int i = 0; d && i < DIR_ENTRIES_MAX && (e = readdir(d)) != NULL; i++) {
        char *end;
        if (strncasecmp(e->d_name, name, length) != 0 || e->d_name[length] != ' ' ||
            !isdigit((unsigned char)e->d_name[length + 1])) {
            continue;
        }
        long val = strtol(e->d_name + length + 1, &end, 10);
        if ((*end == '.' || *end == '_') && val >= next && val < 9999) next = (int)val + 1;
    }
    if (d) closedir(d);
    s61_assert(next >= 2);
    s61_assert(next <= 9999);
    return next;
}

// The path for the next version: "Song.xpj" -> "Song 2.xpj" -> "Song 3.xpj".
static void version_of(const char *path, char *to, size_t size) {
    s61_assert(path != NULL);
    s61_assert(to != NULL);
    s61_assert(size > 0);
    char folder[PATH_MAX];
    snprintf(folder, sizeof folder, "%s", path);
    char *slash = strrchr(folder, '/');
    if (!slash) {
        to[0] = 0;
        return;
    }
    char *name = slash + 1;
    size_t name_len = strlen(name);
    if (name_len <= 4) {
        to[0] = 0;
        return;
    }
    size_t length = name_len - 4, at = length;
    *slash = 0;
    while (at > 1 && isdigit((unsigned char)name[at - 1])) at--;
    if (at < length && at > 1 && name[at - 1] == ' ') length = at - 1;
    name[length] = 0;
    int next = next_number(folder, name, length);
    int written = snprintf(to, size, "%s/%s %d.xpj", folder, name, next);
    if (written < 0 || (size_t)written >= size || access(to, F_OK) == 0) to[0] = 0;
}

// Folders and projects that the script was told of, named by number.
#define WALKED 4095                          /* what a number has room for */
S61_STATIC_ASSERT(WALKED > 0, "WALKED must be positive");
static struct { char *path[WALKED + 1]; int count; } walked;                 /* from 1 */

static int walk_to(const char *path) {
    s61_assert(path != NULL);
    s61_assert(walked.count >= 0);
    s61_assert(walked.count <= WALKED);
    for (int i = 1; i <= walked.count; i++) {
        if (strcmp(walked.path[i], path) == 0) return i;
    }
    if (walked.count == WALKED) return 0;
    char *dup = lib_strdup(path);
    if (!dup) return 0;
    walked.path[++walked.count] = dup;
    return walked.count;
}

// The name of the expansion that a project is in. Many in a row are in the same one.
static void put_expansion(FILE *f, const char *path) {
    s61_assert(f != NULL);
    s61_assert(path != NULL);
    static char folder[PATH_MAX], *name;
    const char *pack = after(path, "/Expansions/");
    const char *end = pack ? strchr(pack + 1, '/') : NULL;
    if (!end) return;
    size_t n = (size_t)(end - path);
    if (n >= sizeof folder) return;
    if (!name || strncmp(folder, path, n) != 0 || folder[n]) {
        memcpy(folder, path, n);
        folder[n] = 0;
        lib_free(name);
        name = name_of(folder, EXPANSIONS);
        if (!name) return;
    }
    fputs(", from = ", f);
    put_lua(f, name, NAME);
}

static void put_project(FILE *f, const char *path, const struct stat *s, const char *drive) {
    s61_assert(f != NULL);
    s61_assert(path != NULL);
    s61_assert(s != NULL);
    s61_assert(drive != NULL);
    const char *name = path_base(path);
    size_t name_len = strlen(name);
    s61_assert(name_len >= 4);
    char when[32], version[PATH_MAX];
    struct tm t;
    localtime_r(&s->st_mtime, &t);
    strftime(when, sizeof when, "%b %d, %H:%M", &t);
    version_of(path, version, sizeof version);
    fputs("{ ", f);
    put_lua(f, name, name_len - 4);
    fputs(", ", f);
    put_lua(f, outside(path), PATH_MAX);
    fprintf(f, ", \"%s\", ", when);
    put_lua(f, drive, NAME);
    fputs(", ", f);
    put_lua(f, version[0] ? outside(version) : "", PATH_MAX);
    put_expansion(f, path);
    fprintf(f, ", %d },\n", walk_to(path));
}

static int by_file(const void *a, const void *b) {
    s61_assert(a != NULL);
    s61_assert(b != NULL);
    const char *left = *(char *const *)a, *right = *(char *const *)b;
    int order = strcasecmp(path_base(left), path_base(right));
    return order ? order : strcmp(left, right);
}

static int tell_projects(void) {
    char now[PATH_MAX], path[PATH_MAX];
    struct stat s;
    for (int i = 0; i < newest.count; i++) lib_free(newest.project[i].path);
    newest.count = 0;
    for (int kind = 0; kind < 2; kind++) {
        while (newest.starters[kind] > 0) {
            lib_free(newest.starter[kind][--newest.starters[kind]].path);
        }
    }
    while (walked.count > 0) lib_free(walked.path[walked.count--]);
    find_drives();
    look_on_all_drives();
    FILE *f = fopen(PROJECTS_FILE ".new", "w");
    if (!f) return PROJECTS_FAILED;
    fputs("return {\n", f);
    if (open_project(now, sizeof now)) {
        if (!now[0]) {
            fputs("unsaved = true,\n", f);
        } else {
            int plen = snprintf(path, sizeof path, "%s%s", EFFECTS_ROOT, now);
            if (plen > 0 && (size_t)plen < sizeof path && strchr(now, '/') &&
                ends_with(path, ".xpj") && stat(path, &s) == 0) {
                fputs("now = ", f);
                put_project(f, path, &s, "");
            }
        }
    }
    for (int i = 0; i < newest.count; i++) {
        if (stat(newest.project[i].path, &s) == 0) {
            put_project(f, newest.project[i].path, &s,
                drives.entry[newest.project[i].drive].name);
        }
    }
    for (int kind = 0; kind < 2; kind++) {
        qsort(newest.starter[kind], (size_t)newest.starters[kind],
            sizeof newest.starter[kind][0], by_file);
        fputs(kind ? "templates = {\n" : "demos = {\n", f);
        for (int i = 0; i < newest.starters[kind]; i++) {
            if (stat(newest.starter[kind][i].path, &s) == 0) {
                put_project(f, newest.starter[kind][i].path, &s,
                    drives.entry[newest.starter[kind][i].drive].name);
            }
        }
        fputs("},\n", f);
    }
    fputs("}\n", f);
    return fclose(f) == 0 && rename(PROJECTS_FILE ".new", PROJECTS_FILE) == 0
        ? PROJECTS_THERE : PROJECTS_FAILED;
}

// ---------------------------------------------------------------- what a file is
// What was read before: hash of path, size, mtime, and kind in lowest two bits.
static uint64_t *seen;
static size_t seen_room, seen_count;

static uint64_t *place_in(uint64_t *table, size_t room, uint64_t key) {
    s61_assert(table != NULL);
    s61_assert(room > 0);
    s61_assert((room & (room - 1)) == 0);
    size_t i = (size_t)(key >> 2) & (room - 1);
    for (size_t probe = 0; probe < room; probe++) {
        if (!table[i] || table[i] >> 2 == key >> 2) return &table[i];
        i = (i + 1) & (room - 1);
    }
    s61_assert(0);                           // seen hash table must never become completely full
    return &table[i];
}

static void remember(uint64_t key) {
    s61_assert((key & ~(uint64_t)3) != 0);
    if (2 * seen_count >= seen_room) {
        size_t room = seen_room ? 2 * seen_room : 1024;
        if (room > SEEN_ROOM_MAX) return;
        uint64_t *more = lib_calloc(room, sizeof *more);
        if (!more) return;
        for (size_t i = 0; i < seen_room; i++) {
            if (seen[i]) *place_in(more, room, seen[i]) = seen[i];
        }
        lib_free(seen);
        seen = more;
        seen_room = room;
    }
    s61_assert(seen != NULL);
    *place_in(seen, seen_room, key) = key;
    seen_count++;
}

static int ends_with(const char *name, const char *ending) {
    s61_assert(name != NULL);
    s61_assert(ending != NULL);
    size_t n = strlen(name), tail = strlen(ending);
    return n > tail && strcasecmp(name + n - tail, ending) == 0;
}

// KEYGROUPS, KITS, or PLUGINS for everything else.
static int kind_of(const char *path) {
    s61_assert(path != NULL);
    struct stat s;
    int track = ends_with(path, ".xty") ? KEYGROUPS : ends_with(path, ".xtd") ? KITS : PLUGINS;
    if ((!track && !ends_with(path, ".xpm")) || stat(path, &s) != 0 || !S_ISREG(s.st_mode)) {
        return PLUGINS;
    }
    if (track) return track;
    uint64_t key = 14695981039346656037u;
    for (size_t i = 0; i < PATH_MAX && path[i]; i++) {
        key = (key ^ (unsigned char)path[i]) * 1099511628211u;
    }
    key = (key ^ (uint64_t)s.st_size) * 1099511628211u;
    key = (key ^ (uint64_t)s.st_mtime) * 1099511628211u;
    key = (key & ~(uint64_t)3) | 4;          // never 0, which means free
    if (seen_room) {
        uint64_t before = *place_in(seen, seen_room, key);
        if (before) return (int)(before & 3);
    }
    char start[8192];
    int kind = PLUGINS, n = read_start(path, start, sizeof start);
    if (n < 0) return PLUGINS;               // perhaps the next time
    if (n > 0) {
        const char *p = strstr(start, start[0] == '<' ? "<Program type=\"" : "\"type\":");
        long long type = p && start[0] != '<' ? number_at(space(p + 7), -1) : -1;
        if (type == 1 || (p && strncasecmp(p + 15, "Keygroup\"", 9) == 0)) kind = KEYGROUPS;
        else if (type == 0 || (p && strncasecmp(p + 15, "Drum\"", 5) == 0)) kind = KITS;
    }
    remember(key | (uint64_t)kind);
    return kind;
}

// ---------------------------------------------------------------- looking at the drives
static void clear_place(Place *p) {
    s61_assert(p != NULL);
    s61_assert(p->count >= 0);
    for (int i = 0; i < p->count; i++) {
        lib_free(p->folder[i].name);
        lib_free(p->folder[i].path);
        clear_list(&p->folder[i].files);
    }
    lib_free(p->folder);
    *p = (Place){0};
}

typedef struct { char *path, *owner; int place, depth; } Visit;
static struct {
    int running;
    Place found[KINDS][2];
    Visit *visit;
    int count;
    DIR *dir;
    Visit now;
} look;

static int has_files(void) { return list.kind != PLUGINS; }

static Place *shown_place(int tab) {
    s61_assert(list.kind >= 0);
    s61_assert(list.kind < KINDS);
    s61_assert(tab >= 0);
    s61_assert(tab < 2);
    return looked ? &places[list.kind][tab] : &look.found[list.kind][tab];
}

static void visit_later(const char *path, const char *owner, int place, int depth) {
    s61_assert(path != NULL);
    s61_assert(owner != NULL);
    if (depth > DEPTH || look.count >= VISIT_COUNT_MAX) return;
    Visit *more = lib_realloc(look.visit, (size_t)(look.count + 1) * sizeof *more);
    if (!more) return;
    look.visit = more;
    char *dup_path = lib_strdup(path);
    char *dup_owner = lib_strdup(owner);
    if (!dup_path || !dup_owner) {
        lib_free(dup_path);
        lib_free(dup_owner);
        return;
    }
    more[look.count++] = (Visit){dup_path, dup_owner, place, depth};
}

// The list closed. Keep no folder open: its drive could not be ejected.
static void stop_looking(void) {
    if (!look.running) return;
    if (look.dir) {
        closedir(look.dir);
        lib_free(look.now.path);
        lib_free(look.now.owner);
    }
    while (look.count > 0) {
        lib_free(look.visit[--look.count].path);
        lib_free(look.visit[look.count].owner);
    }
    lib_free(look.visit);
    for (int k = 2 * KEYGROUPS; k < 2 * KINDS; k++) {
        clear_place(&look.found[k / 2][k % 2]);
        if (looked) continue;
        list.at[k / 2][k % 2].folder = -1;
        list.at[k / 2][k % 2].row = 0;
    }
    memset(&look, 0, sizeof look);
}

static void start_looking(void) {
    static const char *const folders[2] = {"MPC Documents", "Force Documents"};
    char path[PATH_MAX];
    s61_assert(drives.count >= 0);
    s61_assert(drives.count <= DRIVES_MAX);
    look.running = 1;
    for (int i = drives.count - 1; i >= 0; i--) {
        for (int k = 0; k < 2; k++) {
            int n = snprintf(path, sizeof path, "%s/%s", drives.entry[i].path, folders[k]);
            if (n > 0 && (size_t)n < sizeof path && is_folder(path)) {
                visit_later(path, path, MINE, 0);
            }
        }
        int n = snprintf(path, sizeof path, "%s/Expansions", drives.entry[i].path);
        if (n > 0 && (size_t)n < sizeof path && is_folder(path)) {
            visit_later(path, "", EXPANSIONS, 0);
        }
    }
    visit_later(FACTORY, FACTORY, EXPANSIONS, 1);
}

// An expansion calls itself something else than its folder.
static char *name_of(const char *path, int place) {
    s61_assert(path != NULL);
    char file[PATH_MAX], text[8192], name[NAME] = "";
    if (place == EXPANSIONS) {
        int n = snprintf(file, sizeof file, "%s/Expansion.xml", path);
        if (n > 0 && (size_t)n < sizeof file && read_start(file, text, sizeof text) > 0) {
            const char *p = strstr(text, "<title>");
            const char *end = p ? strstr(p, "</title>") : NULL;
            if (end) unescape(name, sizeof name, p + 7, end);
        }
    }
    return lib_strdup(name[0] ? name : path_base(path));
}

// Where a name belongs among the others.
static int compare(const char *name, const char *path, const char *name2, const char *path2) {
    s61_assert(name != NULL);
    s61_assert(path != NULL);
    s61_assert(name2 != NULL);
    s61_assert(path2 != NULL);
    int order = strcasecmp(name, name2);
    return order ? order : strcmp(path, path2);
}

static int ensure_owner_folder(int kind, const char *owner, int place, int visible) {
    s61_assert(owner != NULL);
    Place *p = &look.found[kind][place];
    int at = 0;
    while (at < p->count && strcmp(p->folder[at].path, owner) != 0) at++;
    if (at < p->count) return at;
    if (p->count >= PLACE_FOLDERS_MAX) return -1;
    char *name = name_of(owner, place), *path = lib_strdup(owner);
    Folder *more = name && path
        ? lib_realloc(p->folder, (size_t)(p->count + 1) * sizeof *more)
        : NULL;
    if (!more) {
        lib_free(name);
        lib_free(path);
        return -1;
    }
    p->folder = more;
    for (at = 0; at < p->count && compare(more[at].name, more[at].path, name, path) < 0;) at++;
    memmove(more + at + 1, more + at, (size_t)(p->count++ - at) * sizeof *more);
    more[at] = (Folder){name, path, {0}};
    if (list.at[kind][place].folder >= at && !looked) {
        list.at[kind][place].folder++;
    } else if (visible && list.at[kind][place].folder < 0 && list.moved &&
               list.at[kind][place].row >= at && p->count > 1) {
        list.at[kind][place].row++;
    }
    return at;
}

static void found_file(int kind, const char *owner, int place, const char *file) {
    s61_assert(kind > PLUGINS);
    s61_assert(kind < KINDS);
    s61_assert(place >= 0);
    s61_assert(place < 2);
    s61_assert(file != NULL);
    int visible = !looked && list.open && list.kind == kind && list.tab[kind] == place;
    int at = ensure_owner_folder(kind, owner, place, visible);
    if (at < 0) return;
    List *l = &look.found[kind][place].folder[at].files;
    if (l->count >= LIST_ENTRIES_MAX) return;
    const char *start = path_base(file);
    size_t start_len = strlen(start);
    s61_assert(start_len >= 4);
    char *name = lib_strndup(start, start_len - 4), *path = lib_strdup(file);
    Entry *more = name && path
        ? lib_realloc(l->entry, (size_t)(l->count + 1) * sizeof *more)
        : NULL;
    if (!more) {
        lib_free(name);
        lib_free(path);
        return;
    }
    l->entry = more;
    int row = 0;
    while (row < l->count && compare(more[row].name, more[row].path, name, path) < 0) row++;
    memmove(more + row + 1, more + row, (size_t)(l->count++ - row) * sizeof *more);
    more[row] = (Entry){name, path};
    if (visible && list.at[kind][place].folder == at && list.moved &&
        list.at[kind][place].row >= row) {
        list.at[kind][place].row++;
    }
}

static int find_folder(const Place *p, const char *path) {
    s61_assert(p != NULL);
    s61_assert(p->count >= 0);
    for (int i = 0; path && i < p->count; i++) {
        if (strcmp(p->folder[i].path, path) == 0) return i;
    }
    return -1;
}

// The drives have been looked at: show the new lists, on the same line as before.
static void finish_looking(void) {
    for (int k = 2 * KEYGROUPS; k < 2 * KINDS; k++) {
        Place *shown = &places[k / 2][k % 2], *found = &look.found[k / 2][k % 2];
        int *folder_now = &list.at[k / 2][k % 2].folder;
        int *row_there = &list.at[k / 2][k % 2].row;
        int folder = *folder_now, row = *row_there;
        if (looked) {
            if (folder >= 0) {
                int at = find_folder(found, shown->folder[folder].path);
                const List *before = &shown->folder[folder].files;
                const char *path = row < before->count ? before->entry[row].path : "";
                *folder_now = at;
                *row_there = 0;
                for (int i = 0; at >= 0 && i < found->folder[at].files.count; i++) {
                    if (strcmp(found->folder[at].files.entry[i].path, path) == 0) *row_there = i;
                }
            } else {
                int at = row < shown->count ? find_folder(found, shown->folder[row].path) : 0;
                *row_there = at < 0 ? 0 : at;
            }
        }
        clear_place(shown);
        *shown = *found;
        *found = (Place){0};
    }
    lib_free(look.visit);
    look.visit = NULL;
    look.running = 0;
    looked = 1;
}

// One step of it: the next file or folder.
static void look_on(void) {
    if (!look.dir) {
        if (look.count == 0) {
            finish_looking();
            return;
        }
        s61_assert(look.count > 0);
        look.now = look.visit[--look.count];
        look.dir = opendir(look.now.path);
    }
    struct dirent *e = look.dir ? readdir(look.dir) : NULL;
    if (!e) {
        if (look.dir) closedir(look.dir);
        look.dir = NULL;
        lib_free(look.now.path);
        lib_free(look.now.owner);
        return;
    }
    char path[PATH_MAX];
    int n = snprintf(path, sizeof path, "%s/%s", look.now.path, e->d_name);
    if (e->d_name[0] == '.' || e->d_type == DT_LNK || n < 0 || (size_t)n >= sizeof path) return;
    int top = look.now.place == EXPANSIONS && look.now.depth == 0;
    int kind = kind_of(path);
    if (kind != PLUGINS) {
        if (!top && (kind == KITS || strcmp(look.now.owner, FACTORY) != 0)) {
            found_file(kind, look.now.owner, look.now.place, path);
        }
    } else if (!ends_with(path, "Data]") && is_folder(path)) {
        const char *owner = look.now.place == MINE || top ? path : look.now.owner;
        visit_later(path, owner, look.now.place, look.now.depth + 1);
    }
}

// ---------------------------------------------------------------- what a sound is
static int sound_ending(const char *name) {
    s61_assert(name != NULL);
    static const char *const endings[] = {".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg"};
    for (size_t i = 0; i < sizeof endings / sizeof endings[0]; i++) {
        if (ends_with(name, endings[i])) return (int)strlen(endings[i]);
    }
    return 0;
}

static unsigned number_in(const unsigned char *p, int bytes, int big) {
    s61_assert(p != NULL);
    s61_assert(bytes > 0);
    s61_assert(bytes <= 4);
    unsigned v = 0;
    for (int i = 0; i < bytes; i++) v |= (unsigned)p[i] << 8 * (big ? bytes - 1 - i : i);
    return v;
}

struct sound { long long frames, size; int rate, channels; };

static void read_sound_chunks(FILE *f, off_t file_size, int big, struct sound *to) {
    s61_assert(f != NULL);
    s61_assert(to != NULL);
    unsigned char b[28];
    long long at = 12;
    int block = 0;
    for (int chunk = 0; chunk < AUDIO_CHUNKS_MAX && at < file_size && !to->frames; chunk++) {
        size_t n;
        if (fseeko(f, (off_t)at, SEEK_SET) != 0 || (n = fread(b, 1, sizeof b, f)) < 8) break;
        unsigned size = number_in(b + 4, 4, big);
        if (!big && n >= 24 && memcmp(b, "fmt ", 4) == 0) {
            to->channels = (int)number_in(b + 10, 2, 0);
            to->rate = (int)number_in(b + 12, 4, 0);
            block = (int)number_in(b + 20, 2, 0);
        } else if (big && n >= 26 && memcmp(b, "COMM", 4) == 0) {
            int shift = 30 - (int)(number_in(b + 16, 2, 1) - 16383);
            to->channels = (int)number_in(b + 8, 2, 1);
            to->frames = number_in(b + 10, 4, 1);
            to->rate = shift >= 0 && shift < 31 ? (int)(number_in(b + 18, 4, 1) >> shift >> 1) : 0;
        } else if (!big && memcmp(b, "data", 4) == 0) {
            long long avail = file_size - at - 8;
            long long bytes = (long long)size < avail ? (long long)size : avail;
            to->frames = block > 0 ? bytes / block : 0;
            break;
        }
        at += 8 + (long long)size + (size & 1u);
    }
}

// What a file says about its sound: frames is 0 if it does not tell. Returns 0 if unreadable.
static int read_sound(const char *path, struct sound *to) {
    s61_assert(path != NULL);
    s61_assert(to != NULL);
    unsigned char b[42];
    struct stat s;
    memset(to, 0, sizeof *to);
    FILE *f = fopen(path, "rbe");
    if (!f) return 0;
    if (fstat(fileno(f), &s) != 0 || !S_ISREG(s.st_mode)) {
        fclose(f);
        return 0;
    }
    to->size = s.st_size;
    size_t n = fread(b, 1, sizeof b, f);
    int big = n >= 12 && memcmp(b, "FORM", 4) == 0 && memcmp(b + 8, "AIF", 3) == 0;
    if (n == sizeof b && memcmp(b, "fLaC", 4) == 0) {
        to->rate = (int)(number_in(b + 18, 3, 1) >> 4);
        to->channels = (b[20] >> 1 & 7) + 1;
        to->frames = (long long)(b[21] & 15) << 32 | number_in(b + 22, 4, 1);
    } else if (big || (n >= 12 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WAVE", 4) == 0)) {
        read_sound_chunks(f, s.st_size, big, to);
    }
    fclose(f);
    return 1;
}

// ---------------------------------------------------------------- a folder on a drive
static int by_row(const void *a, const void *b) {
    s61_assert(a != NULL);
    s61_assert(b != NULL);
    const Entry *x = a, *y = b;
    if ((x->name[0] == '/') != (y->name[0] == '/')) return x->name[0] == '/' ? -1 : 1;
    return compare(x->name, x->path, y->name, y->path);
}

static void add_entry(List *l, const char *mark, const char *name, size_t n, const char *path) {
    s61_assert(l != NULL);
    s61_assert(mark != NULL);
    s61_assert(name != NULL);
    s61_assert(path != NULL);
    if (l->count >= LIST_ENTRIES_MAX || n >= PATH_MAX) return;
    Entry *more = lib_realloc(l->entry, (size_t)(l->count + 1) * sizeof *more);
    if (!more) return;
    l->entry = more;
    Entry item = {lib_alloc(n + 2), lib_strdup(path)};
    if (!item.name || !item.path) {
        lib_free(item.name);
        lib_free(item.path);
        return;
    }
    snprintf(item.name, n + 2, "%s%.*s", mark, (int)n, name);
    more[l->count++] = item;
}

static void mark_wanted(void) {
    s61_assert(disks.depth >= 0);
    s61_assert(disks.depth <= DISK_DEPTH);
    for (int i = 0; disks.want[0] && i < disks.rows.count; i++) {
        if (strcmp(disks.rows.entry[i].path, disks.want) == 0) disks.row[disks.depth] = i;
    }
    disks.want[0] = 0;
}

static void add_row(const char *name, size_t n, const char *path, int is_dir) {
    add_entry(&disks.rows, is_dir ? "/" : "", name, n, path);
}

static void stop_reading(void) {
    if (disks.dir) closedir(disks.dir);
    disks.dir = NULL;
}

// The next file or folder in it.
static void read_on(void) {
    s61_assert(disks.dir != NULL);
    s61_assert(disks.depth > 0);
    s61_assert(disks.depth <= DISK_DEPTH);
    const char *folder = disks.path[disks.depth - 1];
    struct dirent *e = readdir(disks.dir);
    if (!e) {
        stop_reading();
        if (disks.rows.count > 1) {
            qsort(disks.rows.entry, (size_t)disks.rows.count, sizeof(Entry), by_row);
        }
        if (disks.row[disks.depth] >= disks.rows.count) disks.row[disks.depth] = 0;
        mark_wanted();
        return;
    }
    char path[PATH_MAX];
    size_t n = strlen(e->d_name);
    int plen = snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
    if (e->d_name[0] == '.' || strcmp(e->d_name, "lost+found") == 0 ||
        plen < 0 || (size_t)plen >= sizeof path) {
        return;
    }
    if (disks.kind == SAMPLES) {
        int is_dir = e->d_type == DT_DIR || (e->d_type != DT_REG && is_folder(path));
        int tail = is_dir ? 0 : sound_ending(e->d_name);
        if (tail || (is_dir && disks.depth < DISK_DEPTH &&
                     strcmp(e->d_name, "[Previews]") != 0)) {
            add_row(e->d_name, n - (size_t)tail, path, is_dir);
        }
    } else if (kind_of(path) == disks.kind) {
        add_row(e->d_name, n - 4, path, 0);
    } else if (!ends_with(path, "Data]") && disks.depth < DISK_DEPTH && is_folder(path)) {
        add_row(e->d_name, n, path, 1);
    }
}

static void read_disks(void) {
    stop_reading();
    clear_list(&disks.rows);
    disks.read = 1;
    if (disks.kind != list.kind) disks.row[disks.depth] = 0;
    disks.kind = list.kind;
    // A drive that has gone takes its folders with it.
    while (disks.depth > 0 && !is_folder(disks.path[disks.depth - 1])) {
        const char *gone = disks.path[disks.depth - 1];
        copy(disks.want, sizeof disks.want, gone, strlen(gone));
        lib_free(disks.path[--disks.depth]);
    }
    if (disks.depth > 0) {
        disks.dir = opendir(disks.path[disks.depth - 1]);
        long long start = now_ms();
        for (int step = 0; step < WORK_STEPS_MAX && disks.dir &&
             now_ms() - start < READ_MS; step++) {
            read_on();
        }
        return;
    }
    for (int i = 0; i < drives.count; i++) {
        add_row(drives.entry[i].name, strlen(drives.entry[i].name), drives.entry[i].path, 1);
    }
    if (disks.kind == SAMPLES && is_folder(FACTORY)) add_row("Factory Tracks", 14, FACTORY, 1);
    mark_wanted();
    if (disks.row[0] >= disks.rows.count) disks.row[0] = 0;
}

// ---------------------------------------------------------------- the folders with projects
#define FOLDER_FILE EFFECTS_FOLDER "/folder.lua"             /* must match the script */
#define FOLDER_ROWS 1000
#define MEMORY_FILE EFFECTS_FOLDER "/memory.lua"             /* must match the script */
#define CHECK_MS 8000
#define SPARE (150LL << 20)                  /* for the project's tracks, effects and plugins */
#define PACKED 10                            /* what a packed sound can grow to in memory */

S61_STATIC_ASSERT(FOLDER_ROWS > 0, "FOLDER_ROWS must be positive");

static void put_folder(FILE *f, const char *name, const char *path) {
    s61_assert(f != NULL);
    s61_assert(name != NULL);
    s61_assert(path != NULL);
    int number = walk_to(path);
    if (!number) return;
    fputs("{ ", f);
    put_lua(f, name, PATH_MAX);
    fprintf(f, ", %d },\n", number);
}

static void collect_folder_entries(DIR *d, const char *folder, List *l) {
    s61_assert(l != NULL);
    struct dirent *e;
    long long until = now_ms() + PROJECT_MS;
    for (int i = 0; d && i < DIR_ENTRIES_MAX && l->count < FOLDER_ROWS &&
         now_ms() < until && (e = readdir(d)) != NULL; i++) {
        char path[PATH_MAX];
        size_t n = strlen(e->d_name);
        int project = ends_with(e->d_name, ".xpj");
        if (e->d_name[0] == '.' || e->d_type == DT_LNK ||
            (e->d_type == DT_REG && !project) ||
            strcmp(e->d_name, "lost+found") == 0 ||
            ends_with(e->d_name, "Data]") || ends_with(e->d_name, "[AutoSave]")) {
            continue;
        }
        int plen = snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
        if (plen < 0 || (size_t)plen >= sizeof path) continue;
        if (is_folder(path)) add_entry(l, "/", e->d_name, n, path);
        else if (project) add_entry(l, "", e->d_name, n - 4, path);
    }
}

static void write_folder_entries(FILE *f, const List *l) {
    s61_assert(f != NULL);
    s61_assert(l != NULL);
    for (int i = 0; i < l->count; i++) {
        struct stat s;
        struct tm t;
        char when[32];
        if (l->entry[i].name[0] == '/') {
            put_folder(f, l->entry[i].name + 1, l->entry[i].path);
        } else if (stat(l->entry[i].path, &s) == 0) {
            localtime_r(&s.st_mtime, &t);
            strftime(when, sizeof when, "%b %d %Y, %H:%M", &t);
            fputs("{ ", f);
            put_lua(f, l->entry[i].name, PATH_MAX);
            fputs(", ", f);
            put_lua(f, outside(l->entry[i].path), PATH_MAX);
            fprintf(f, ", \"%s\", %d },\n", when, walk_to(l->entry[i].path));
        }
    }
}

static int tell_folder(int number) {
    if (number < 0 || number > walked.count) return FOLDER_FAILED;
    const char *folder = number ? walked.path[number] : NULL;
    DIR *d = folder ? opendir(folder) : NULL;
    if (folder && !d) return FOLDER_FAILED;
    FILE *f = fopen(FOLDER_FILE ".new", "w");
    if (!f) {
        if (d) closedir(d);
        return FOLDER_FAILED;
    }
    fprintf(f, "return { number = %d,\n", number);
    if (!folder) {
        find_drives();
        for (int i = 0; i < drives.count; i++) {
            put_folder(f, drives.entry[i].name, drives.entry[i].path);
        }
    }
    List l = {0};
    collect_folder_entries(d, folder, &l);
    if (d) closedir(d);
    if (l.count > 1) qsort(l.entry, (size_t)l.count, sizeof(Entry), by_row);
    write_folder_entries(f, &l);
    clear_list(&l);
    fputs("}\n", f);
    return fclose(f) == 0 && rename(FOLDER_FILE ".new", FOLDER_FILE) == 0
        ? FOLDER_THERE : FOLDER_FAILED;
}

// The list of samples in a project, taken out of its text as that goes by.
#define SAMPLES_MAX 4000000
struct samples { Text text; int depth, quoted, escaped, matched, is_key, wanted, open, done; };

static void find_samples(struct samples *to, const char *data, int n) {
    s61_assert(to != NULL);
    s61_assert(data != NULL);
    s61_assert(n >= 0);
    static const char key[] = "samples";
    enum { KEY_LEN = (int)(sizeof key - 1) };
    for (int i = 0; i < n && !to->done; i++) {
        char c = data[i];
        if (to->quoted) {
            int same = !to->escaped && to->matched >= 0 &&
                       to->matched < KEY_LEN && c == key[to->matched];
            if (c == '"' && !to->escaped) {
                to->quoted = 0;
                to->is_key = to->depth == 2 && to->matched == KEY_LEN;
            } else {
                to->matched = same ? to->matched + 1 : -1;
            }
            to->escaped = c == '\\' && !to->escaped;
        } else if (c == '"') {
            to->quoted = 1;
            to->matched = to->is_key = to->wanted = 0;
        } else if (c == ':') {
            to->wanted = to->is_key;
        } else if (c == '[' || c == '{') {
            if (to->wanted && c == '[') to->open = 1;
            to->depth++;
            to->wanted = to->is_key = 0;
        } else if (c == ']' || c == '}') {
            to->done = --to->depth == 2 && to->open;
        } else if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
            to->wanted = to->is_key = 0;
        }
        if (to->open) put_n(&to->text, &c, 1);
        if (to->text.size > SAMPLES_MAX) to->done = 1;
    }
}

// How much memory the samples of a project take.
static long long memory_for(const char *project, const struct samples *from, long long until) {
    s61_assert(project != NULL);
    s61_assert(from != NULL);
    const char *p = from->text.data;
    char name[PATH_MAX], path[PATH_MAX];
    long long bytes = 0;
    size_t proj_len = strlen(project);
    if (!from->done || from->text.failed || !p || *p != '[' || proj_len <= 4) return 0;
    int count = 0;
    for (p = space(p + 1); p && *p == '{' && count < PROJECT_SAMPLES_MAX &&
         now_ms() < until; p = space(p + 1), count++) {
        struct sound info;
        string_at(member(p, "path"), name, sizeof name);
        int plen = name[0] ? snprintf(path, sizeof path, "%.*s_[ProjectData]/%s",
            (int)(proj_len - 4), project, name) : -1;
        if (plen > 0 && (size_t)plen < sizeof path &&
            number_at(member(p, "loadImpl"), 0) != 1 && read_sound(path, &info)) {
            if (info.frames > 0) bytes += info.frames * info.channels * 4;
            else if (ends_with(name, ".mp3") || ends_with(name, ".ogg")) {
                bytes += info.size * PACKED;
            }
        }
        const char *end = behind(p);
        if (!end || *(p = space(end)) != ',') break;
    }
    s61_assert(bytes >= 0);
    return bytes;
}

// Reads all of a project. Returns 1 if whole, 0 if damaged, -1 if unknown.
static int read_project(const char *path, long long *memory) {
    s61_assert(path != NULL);
    s61_assert(memory != NULL);
    char data[65536], last = 0;
    *memory = 0;
    void *file = access(path, R_OK) == 0 && load_zlib() ? open_packed(path) : NULL;
    if (!file) return -1;
    struct samples sdata = {0};
    long long until = now_ms() + CHECK_MS, size = 0;
    int n = 0, ours = 0;
    for (int chunk = 0; chunk < PACKED_CHUNKS_MAX &&
         (n = read_packed(file, data, sizeof data)) > 0 && now_ms() < until; chunk++) {
        if (size == 0) ours = n > 4 && memcmp(data, "ACVS", 4) == 0;
        size += n;
        if (ours) find_samples(&sdata, data, n);
        for (int i = n - 1; i >= 0; i--) {
            if ((unsigned char)data[i] > ' ') {
                last = data[i];
                break;
            }
        }
    }
    int whole = close_packed(file) == 0 && n == 0;
    if (n > 0) whole = -1;
    else whole = whole && size > 0 && last != 0 && (!ours || last == '}');
    if (whole) *memory = memory_for(path, &sdata, until);
    lib_free(sdata.text.data);
    return whole;
}

// What the MPC has free, in bytes, or -1.
static long long free_memory(void) {
    char line[128];
    long long kb = -1;
    FILE *f = fopen(EFFECTS_ROOT "/proc/meminfo", "re");
    for (int i = 0; f && kb < 0 && i < MEMINFO_LINES_MAX &&
         fgets(line, sizeof line, f); i++) {
        if (sscanf(line, "MemAvailable: %lld", &kb) != 1) kb = -1;
    }
    if (f) fclose(f);
    return kb < 0 ? -1 : kb * 1024;
}

// Whether to open a project: fails only on damaged files, warns if memory may be tight.
static int check_project(int number) {
    char now[PATH_MAX], path[PATH_MAX];
    long long need = 0, open_mem = 0;
    if (number < 1 || number > walked.count) return FOLDER_THERE;
    int whole = read_project(walked.path[number], &need);
    if (!whole) return FOLDER_FAILED;
    long long room = free_memory();
    if (room < 0 || need + SPARE <= room) return FOLDER_THERE;
    if (open_project(now, sizeof now) && now[0]) {
        int plen = snprintf(path, sizeof path, "%s%s", EFFECTS_ROOT, now);
        if (plen > 0 && (size_t)plen < sizeof path && strcmp(path, walked.path[number]) != 0) {
            read_project(path, &open_mem);
        }
    }
    room += open_mem - SPARE;
    if (need <= room) return FOLDER_THERE;
    FILE *f = fopen(MEMORY_FILE, "w");
    if (!f) return FOLDER_THERE;
    fprintf(f, "return { %lld, %lld }\n", need >> 20, room > 0 ? room >> 20 : 0);
    return fclose(f) == 0 ? PROJECT_LARGE : FOLDER_THERE;
}

// ---------------------------------------------------------------- the lines of the list
static int first_of(int tab) {
    s61_assert(tab >= 0);
    s61_assert(instrument_count >= 0);
    int i = 0;
    while (i < instrument_count && instruments[i].group < tab) i++;
    return i;
}

static int *row_now(void) {
    s61_assert(list.kind >= 0);
    s61_assert(list.kind < KINDS);
    if (list.kind == PLUGINS) return &list.plugin.row;
    if (list.tab[list.kind] == DISKS) return &disks.row[disks.depth];
    return &list.at[list.kind][list.tab[list.kind]].row;
}

// Line i: what it says, and the file or folder it stands for. Returns 0 if there is none.
static int line(int i, const char **name, const char **path, List **files) {
    s61_assert(name != NULL);
    s61_assert(path != NULL);
    s61_assert(files != NULL);
    *files = NULL;
    if (i < 0) return 0;
    if (list.kind == PLUGINS) {
        int at = first_of(list.plugin.tab) + i;
        if (at >= first_of(list.plugin.tab + 1)) return 0;
        *name = instruments[at].name;
        *path = instruments[at].folder;
        return 1;
    }
    const Entry *e;
    int tab = list.tab[list.kind];
    if (tab == DISKS) {
        if (disks.dir || i >= disks.rows.count) return 0;
        e = &disks.rows.entry[i];
    } else {
        const Place *p = shown_place(tab);
        int folder = list.at[list.kind][tab].folder;
        if (folder < 0) {
            if (i >= p->count) return 0;
            *name = p->folder[i].name;
            *path = p->folder[i].path;
            *files = &p->folder[i].files;
            return 1;
        }
        if (i >= p->folder[folder].files.count) return 0;
        e = &p->folder[folder].files.entry[i];
    }
    *name = e->name;
    *path = e->path;
    return 1;
}

static int line_count(void) {
    s61_assert(list.kind >= 0);
    s61_assert(list.kind < KINDS);
    if (list.kind == PLUGINS) {
        return first_of(list.plugin.tab + 1) - first_of(list.plugin.tab);
    }
    int tab = list.tab[list.kind];
    if (tab == DISKS) return disks.dir ? 0 : disks.rows.count;
    int folder = list.at[list.kind][tab].folder;
    return folder < 0 ? shown_place(tab)->count : shown_place(tab)->folder[folder].files.count;
}

static Effect *marked_plugin(void) {
    if (list.kind == PLUGINS && list.plugin.row >= 0 && list.plugin.row < line_count()) {
        return &instruments[first_of(list.plugin.tab) + list.plugin.row];
    }
    return NULL;
}

// The keygroup or kit marked, or NULL on a folder.
static const char *marked_file(void) {
    const char *name, *path;
    List *files;
    if (list.kind == PLUGINS || !line(*row_now(), &name, &path, &files) ||
        files || name[0] == '/') {
        return NULL;
    }
    return path;
}

// ---------------------------------------------------------------- what is in a keygroup or kit
static struct { char path[PATH_MAX]; int samples, missing; long long bytes; } facts;

#define PIECE 65536
#define LONGEST 512                          /* a sample's name */
S61_STATIC_ASSERT(PIECE > 0, "PIECE must be positive");
S61_STATIC_ASSERT(LONGEST > 0, "LONGEST must be positive");

static struct {
    char path[PATH_MAX];                     /* "" = none is being read */
    void *file;
    char text[PIECE + LONGEST + 32];
    size_t left;
    int xml, started;
    char **name;
    int count, room;
} reading;

static int by_name(const void *a, const void *b) {
    s61_assert(a != NULL);
    s61_assert(b != NULL);
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static void stop_facts(void) {
    if (reading.file) close_packed(reading.file);
    for (int i = 0; i < reading.count; i++) lib_free(reading.name[i]);
    lib_free(reading.name);
    memset(&reading, 0, sizeof reading);
}

static void start_facts(const char *path) {
    s61_assert(path != NULL);
    stop_facts();
    copy(reading.path, sizeof reading.path, path, strlen(path));
    reading.file = open_packed(path);
}

static void add_sample(const char *name) {
    s61_assert(name != NULL);
    if (reading.count >= FACTS_SAMPLES_MAX) return;
    if (reading.count == reading.room) {
        int next_room = reading.room ? 2 * reading.room : 64;
        if (next_room > FACTS_SAMPLES_MAX) next_room = FACTS_SAMPLES_MAX;
        char **more = lib_realloc(reading.name, (size_t)next_room * sizeof *more);
        if (!more) return;
        reading.name = more;
        reading.room = next_room;
    }
    char *dup = lib_strdup(name);
    if (dup) reading.name[reading.count++] = dup;
}

// All of it is read: each sample counts once.
static void finish_facts(void) {
    const char *path = reading.path;
    char folder[PATH_MAX], file[PATH_MAX];
    int xml = reading.xml;
    const char *slash = strrchr(path, '/');
    size_t path_len = strlen(path);
    size_t base = xml ? (slash ? (size_t)(slash - path) : 0)
                      : (path_len > 4 ? path_len - 4 : 0);
    const char *suffix = xml ? "" : ends_with(path, ".xpm") ? "_[ProgramData]" : "_[TrackData]";
    int flen = snprintf(folder, sizeof folder, "%.*s%s", (int)base, path, suffix);
    if (flen < 0 || (size_t)flen >= sizeof folder) folder[0] = 0;
    copy(facts.path, sizeof facts.path, path, path_len);
    facts.samples = facts.missing = 0;
    facts.bytes = 0;
    if (reading.count > 1) {
        qsort(reading.name, (size_t)reading.count, sizeof *reading.name, by_name);
    }
    for (int i = 0; i < reading.count; i++) {
        struct stat s;
        if (i > 0 && strcasecmp(reading.name[i], reading.name[i - 1]) == 0) continue;
        facts.samples++;
        long long before = facts.bytes;
        for (int k = 0; k < (xml ? 2 : 1); k++) {
            const char *ext = !xml ? "" : k ? ".WAV" : ".wav";
            int n = snprintf(file, sizeof file, "%s/%s%s", folder, reading.name[i], ext);
            if (n < 0 || (size_t)n >= sizeof file || stat(file, &s) != 0) continue;
            facts.bytes += s.st_size;
            break;
        }
        facts.missing += !xml && facts.bytes == before;
    }
    stop_facts();
}

// The next piece of the file.
static void read_facts_on(void) {
    s61_assert(reading.left <= sizeof reading.text - PIECE - 1);
    int n = reading.file ? read_packed(reading.file, reading.text + reading.left, PIECE) : 0;
    size_t size = reading.left + (n > 0 ? (size_t)n : 0);
    s61_assert(size < sizeof reading.text);
    reading.text[size] = 0;
    if (!reading.started) reading.xml = reading.text[0] == '<';
    reading.started = 1;
    const char *key = reading.xml ? "<SampleName>" : "\"sampleFile\":";
    size_t key_len = strlen(key);
    const char *p = reading.text, *end = reading.text + size, *next = NULL;
    for (int hits = 0; hits < FACTS_SAMPLES_MAX && (next = strstr(p, key)) != NULL; hits++) {
        if (n > 0 && end - next < LONGEST) break;
        char name[LONGEST];
        p = next + key_len;
        const char *close = reading.xml ? strchr(p, '<') : NULL;
        if (reading.xml) unescape(name, sizeof name, p, close ? close : p);
        else string_at(space(p), name, sizeof name);
        if (name[0]) add_sample(name);
    }
    if (n <= 0) {
        finish_facts();
        return;
    }
    if (!next) next = (size_t)(end - p) < key_len ? p : end - key_len;
    reading.left = (size_t)(end - next);
    s61_assert(reading.left <= sizeof reading.text - PIECE - 1);
    memmove(reading.text, next, reading.left);
}

// ---------------------------------------------------------------- the commands
static void open_tab(int tab) {
    s61_assert(tab >= 0);
    s61_assert(tab < TABS);
    if (list.kind == PLUGINS) {
        list.plugin.tab = tab;
        list.plugin.row = list.plugin.item = list.plugin.inside = 0;
    } else {
        list.tab[list.kind] = tab;
        if (tab == DISKS && !disks.read) read_disks();
    }
}

static void read_again(void);

// The folder of the samples is another one than that of the keygroups and kits.
static void use_disks(int kind) {
    s61_assert(kind >= 0);
    s61_assert(kind < KINDS);
    static int samples_mode;
    if ((kind == SAMPLES) == samples_mode) return;
    samples_mode = !samples_mode;
    stop_reading();
    Disks now = disks;
    disks = other_disks;
    other_disks = now;
}

static void open_list(int kind) {
    s61_assert(kind >= 0);
    s61_assert(kind < KINDS);
    list.open = 1;
    list.kind = kind;
    list.moved = 0;
    if (kind == PLUGINS) {
        find_plugins();
        open_tab(list.plugin.tab);
        for (int i = 0; i < instrument_count; i++) {
            if (strcmp(instruments[i].name, list.plugin.name) == 0 &&
                instruments[i].group == list.plugin.tab) {
                list.plugin.row = i - first_of(list.plugin.tab);
            }
        }
    } else {
        stop_looking();
        find_drives();
        use_disks(kind);
        if (kind != SAMPLES) start_looking();
        else if (disks.read) read_again();
        disks.read = kind == SAMPLES && disks.read;
        open_tab(list.tab[kind]);
    }
}

static int go_in(void) {
    const char *name, *path;
    List *files;
    int row = *row_now();
    if (list.kind == PLUGINS) {
        Effect *e = marked_plugin();
        if (e && presets_of(e)->count > 0) list.plugin.inside = 1;
    } else if (!line(row, &name, &path, &files) || marked_file()) {
        return 0;
    } else if (list.tab[list.kind] != DISKS) {
        list.at[list.kind][list.tab[list.kind]].folder = row;
        list.at[list.kind][list.tab[list.kind]].row = 0;
        list.moved = 0;
    } else if (disks.depth < DISK_DEPTH) {
        char *dup = lib_strdup(path);
        if (dup) {
            disks.path[disks.depth] = dup;
            disks.row[++disks.depth] = 0;
            read_disks();
        }
    }
    return 1;
}

// Returns 0 if there was nothing to leave but the list itself.
static int go_back(void) {
    s61_assert(list.kind >= 0);
    s61_assert(list.kind < KINDS);
    if (list.kind == PLUGINS) {
        int inside = list.plugin.inside;
        list.plugin.inside = 0;
        return inside;
    }
    int tab = list.tab[list.kind];
    if (tab == DISKS) {
        if (disks.depth == 0) return 0;
        lib_free(disks.path[--disks.depth]);
        read_disks();
        return 1;
    }
    if (list.at[list.kind][tab].folder < 0) return 0;
    list.at[list.kind][tab].row = list.at[list.kind][tab].folder;
    list.at[list.kind][tab].folder = -1;
    list.moved = 1;
    return 1;
}

static void move(int count) {
    if (has_files() && list.tab[list.kind] == DISKS && disks.dir) return;
    Effect *e = marked_plugin();
    int in_presets = list.kind == PLUGINS && list.plugin.inside && e;
    int *at = in_presets ? &list.plugin.item : row_now();
    int last = (in_presets ? presets_of(e)->count : line_count()) - 1;
    *at += count;
    if (*at > last) *at = last;
    if (*at < 0) *at = 0;
    if (list.kind == PLUGINS && !in_presets) list.plugin.item = 0;
    list.moved = 1;
}

// A script cannot read a text file, only run Lua. So the path becomes a line of that.
static int tell_path(const char *path, int number, const char *plugin) {
    s61_assert(path != NULL);
    FILE *f = fopen(PATH_FILE ".new", "w");
    if (!f) return INSTRUMENTS_FAILED;
    fputs("return ", f);
    put_lua(f, path, PATH_MAX);
    fprintf(f, ", %d", number);
    if (plugin) {
        fputs(", ", f);
        put_lua(f, plugin, NAME);
    }
    fputc('\n', f);
    return fclose(f) == 0 && rename(PATH_FILE ".new", PATH_FILE) == 0
        ? INSTRUMENTS_LOAD : INSTRUMENTS_FAILED;
}

static void put_attribute(FILE *f, const char *name, const char *value) {
    s61_assert(f != NULL);
    s61_assert(name != NULL);
    s61_assert(value != NULL);
    fprintf(f, " %s=\"", name);
    for (size_t i = 0; i < ATTR_BYTES_MAX && value[i]; i++) {
        if (strchr("&<>\"", value[i])) fprintf(f, "&#%d;", (unsigned char)value[i]);
        else fputc(value[i], f);
    }
    fputc('"', f);
}

static int tell_sample(const char *path, int number);
static int samples_command(char command, int value);
static int samples_work(void);
static void samples_show(void);

static int write_instrument_preset(const Effect *e, int number) {
    s61_assert(e != NULL);
    FILE *f = fopen(PRESET_FILE, "w");
    if (!f) return INSTRUMENTS_FAILED;
    fputs("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
          "<pluginstate>\n  <version file=\"1\"/>\n  <PLUGIN", f);
    put_attribute(f, "name", e->name);
    put_attribute(f, "format", e->format);
    put_attribute(f, "category", "Synth");
    put_attribute(f, "manufacturer", e->maker);
    put_attribute(f, "version", "");
    put_attribute(f, "file", e->file);
    fprintf(f,
        " uid=\"%x\" isInstrument=\"1\" fileTime=\"0\" infoUpdateTime=\"0\""
        " numInputs=\"0\" numOutputs=\"2\" isShell=\"0\"/>\n"
        "  <preset name=\"\"/>\n  <state64>AAAAAA==</state64>\n</pluginstate>\n",
        e->id);
    return fclose(f) == 0 ? tell_path(PRESET_FILE, number, e->name) : INSTRUMENTS_FAILED;
}

static int choose(int number) {
    Effect *e = marked_plugin();
    if (e) {
        const List *presets = presets_of(e);
        copy(list.plugin.name, NAME, e->name, strlen(e->name));
        if (presets->count > 0) {
            int idx = list.plugin.item < presets->count ? list.plugin.item : 0;
            return tell_path(presets->entry[idx].path, number, e->name);
        }
        return write_instrument_preset(e, number);
    }
    const char *file = marked_file();
    if (file && list.kind == SAMPLES) return tell_sample(file, number);
    if (file) return tell_path(file, number, NULL);
    if (has_files()) go_in();
    return INSTRUMENTS_OPENED;
}

int instruments_open(void) { return list.open; }

// Until the encoder turns, the first line stays marked while the lists fill.
static void mark_what_shows(void) {
    const char *name, *path;
    List *files;
    if (has_files() && list.marked[0]) {
        for (int i = 0; i < MARK_LINES_MAX && line(i, &name, &path, &files); i++) {
            if (strcmp(path, list.marked) == 0) {
                *row_now() = i;
                break;
            }
        }
    }
    list.marked[0] = 0;
}

// An empty track of a type.
static int write_type(int type) {
    static const char *const types[] = {"Drum", "Keygroup", "Plugin", "MIDI", "CV", "Audio"};
    enum { TYPE_COUNT = (int)(sizeof types / sizeof types[0]) };
    char path[PATH_MAX];
    if (type < 0 || type >= TYPE_COUNT) return INSTRUMENTS_FAILED;
    int plen = snprintf(path, sizeof path, "%s/%s.xpm", EFFECTS_FOLDER, types[type]);
    s61_assert(plen > 0);
    s61_assert((size_t)plen < sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) return INSTRUMENTS_FAILED;
    fprintf(f,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<MPCVObject><Program type=\"%s\"><ProgramName>%s</ProgramName>"
        "</Program></MPCVObject>\n",
        types[type], types[type]);
    int good = !ferror(f);
    return fclose(f) == 0 && good ? INSTRUMENTS_WRITTEN : INSTRUMENTS_FAILED;
}

int instruments_command(char command, int value) {
    if (command == 'k') return tell_scale(value);
    if (command == 'Y') return write_type(value);
    if (command == 'J') return tell_projects();
    if (command == 'S') return tell_folder(value);
    if (command == 's') return check_project(value);
    mark_what_shows();
    if (command == 'a' && (!list.open || list.kind != SAMPLES)) return 0;
    if (list.open && list.kind == SAMPLES && command != 'I') {
        return samples_command(command, value);
    }
    if (command == 'I') {
        open_list(value > PLUGINS && value < KINDS ? value : PLUGINS);
        if (list.kind == SAMPLES) return 0;
        return INSTRUMENTS_TAB + (has_files() ? list.tab[list.kind] : list.plugin.tab);
    }
    if (command == 'C') {
        list.open = 0;
        stop_looking();
        stop_reading();
        stop_facts();
    } else if (command == 'T') {
        move(value);
    } else if (command == 'F' && value >= 0 && value < TABS) {
        open_tab(value);
        return INSTRUMENTS_TAB + value;
    } else if (command == 'R') {
        go_in();
    } else if (command == 'L') {
        return go_back() ? 0 : INSTRUMENTS_CLOSED;
    } else if (command == 'P') {
        return choose(value);
    }
    return 0;
}

// ---------------------------------------------------------------- samples
#define SAMPLE_NAME 34
static struct { char path[PATH_MAX], text[24]; } lengths[ROWS];
static char sample_told[PATH_MAX], sample_there[PATH_MAX];
static char folder_file[PATH_MAX];
static char folder_kept[PATH_MAX];

void samples_remember(const char *file) {
    s61_assert(file != NULL);
    snprintf(folder_file, sizeof folder_file, "%s", file);
    FILE *f = fopen(folder_file, "re");
    char path[PATH_MAX] = "";
    size_t n = f ? fread(path, 1, sizeof path - 1, f) : 0;
    size_t root = strlen(EFFECTS_ROOT);
    if (f) fclose(f);
    path[n] = 0;
    if (n < 2 || path[n - 1] != '\n' || n <= root) return;
    path[n - 1] = 0;
    copy(folder_kept, sizeof folder_kept, path, n);
    copy(other_disks.want, sizeof other_disks.want, path, n);
    char *from = path + root;
    size_t factory_rel = strlen(FACTORY) - root;
    if (strncmp(from, &FACTORY[root], factory_rel) == 0) from += factory_rel - 1;
    else if (strncmp(from, "/media/", 7) == 0) from += 7;
    else from += 1;
    for (char *p = strchr(from, '/'); p && other_disks.depth < DISK_DEPTH;
         p = strchr(p + 1, '/')) {
        *p = 0;
        char *dup = lib_strdup(path);
        if (dup) other_disks.path[other_disks.depth++] = dup;
        *p = '/';
    }
}

static void keep_folder(const char *file) {
    s61_assert(file != NULL);
    char next[PATH_MAX + 4];
    if (!folder_file[0] || strcmp(folder_kept, file) == 0) return;
    copy(folder_kept, sizeof folder_kept, file, strlen(file));
    int n = snprintf(next, sizeof next, "%s.new", folder_file);
    if (n < 0 || (size_t)n >= sizeof next) return;
    FILE *f = fopen(next, "we");
    if (!f) return;
    int good = fprintf(f, "%s\n", file) > 0;
    if (fclose(f) == 0 && good) rename(next, folder_file);
    else unlink(next);
}

// sample.lua returns path, name, frame count, and P's number.
static int tell_sample(const char *path, int number) {
    s61_assert(path != NULL);
    struct sound about;
    int there = read_sound(path, &about);
    int tells = ends_with(path, ".wav") || ends_with(path, ".aif") || ends_with(path, ".aiff");
    const char *name = path_base(path);
    FILE *f = fopen(SAMPLE_FILE ".new", "w");
    if (!f) return SAMPLES_NONE;
    fputs("return ", f);
    put_lua(f, there ? outside(path) : "", PATH_MAX);
    fputs(", ", f);
    put_lua(f, name, strlen(name) - (size_t)sound_ending(name));
    fprintf(f, ", %lld, %d\n", there && tells && about.frames == 0 ? -1 : about.frames, number);
    if (fclose(f) != 0 || rename(SAMPLE_FILE ".new", SAMPLE_FILE) != 0) return SAMPLES_NONE;
    copy(sample_told, sizeof sample_told, path, strlen(path));
    if (there) keep_folder(path);
    else read_again();
    return SAMPLES_FILE;
}

// A long name without its middle: most of them differ at the end.
static void short_name(char *to, size_t size, const char *from) {
    s61_assert(to != NULL);
    s61_assert(from != NULL);
    s61_assert(size >= 5);
    int letters = 0, i = 0;
    size_t n = 0;
    for (size_t k = 0; k < PATH_MAX && from[k]; k++) letters += (from[k] & 0xC0) != 0x80;
    for (const char *p = from; *p && n < size - 4; p++) {
        i += (*p & 0xC0) != 0x80;
        if (letters > SAMPLE_NAME && i > SAMPLE_NAME / 2 &&
            i <= letters - SAMPLE_NAME / 2 + 3) {
            if (i == SAMPLE_NAME / 2 + 1 && (*p & 0xC0) != 0x80) {
                int w = snprintf(to + n, size - n, "...");
                s61_assert(w == 3);
                n += (size_t)w;
            }
            continue;
        }
        to[n++] = *p == '|' ? '/' : *p == '=' && p == from ? '-' : *p;
    }
    s61_assert(n < size);
    to[n] = 0;
}

static void tell_length(int i, const char *path) {
    s61_assert(i >= 0);
    s61_assert(i < ROWS);
    s61_assert(path != NULL);
    struct sound about;
    int ok = read_sound(path, &about);
    copy(lengths[i].path, sizeof lengths[i].path, path, strlen(path));
    char *to = lengths[i].text;
    double seconds = about.frames > 0 && about.rate > 0 ? (double)about.frames / about.rate : 0;
    if (!ok) {
        to[0] = 0;
    } else if (seconds >= 60) {
        snprintf(to, sizeof lengths[i].text, "%d:%02d",
            (int)(seconds / 60) % 10000, (int)seconds % 60);
    } else if (seconds > 0) {
        snprintf(to, sizeof lengths[i].text, "%.2f s", seconds);
    } else if (about.size < 1048576) {
        snprintf(to, sizeof lengths[i].text, "%d KB", (int)(about.size / 1024));
    } else {
        snprintf(to, sizeof lengths[i].text, "%.1f MB", (double)about.size / 1048576);
    }
}

// The lengths of the files on the screen, one at a time. Returns 1 while there is more to do.
static int samples_work(void) {
    if (disks.dir) {
        long long start = now_ms();
        for (int step = 0; step < WORK_STEPS_MAX && disks.dir &&
             now_ms() - start < WORK_MS; step++) {
            read_on();
        }
        if (!disks.dir) samples_show();
        return 1;
    }
    int top = top_of(disks.row[disks.depth], disks.rows.count, ROWS), any = 0;
    for (int i = 0; i < ROWS && top + i < disks.rows.count; i++) {
        const Entry *e = &disks.rows.entry[top + i];
        int at = (top + i) % ROWS;
        if (e->name[0] == '/' || strcmp(lengths[at].path, e->path) == 0) continue;
        if (any) return 1;
        tell_length(at, e->path);
        any = 1;
    }
    if (any) samples_show();
    return any;
}

// Another look at the drives. The marked line stays, if it is still there.
static void read_again(void) {
    s61_assert(disks.depth >= 0);
    s61_assert(disks.depth <= DISK_DEPTH);
    int row = disks.row[disks.depth];
    if (!disks.want[0] && !disks.dir && row >= 0 && row < disks.rows.count) {
        const char *p = disks.rows.entry[row].path;
        copy(disks.want, sizeof disks.want, p, strlen(p));
    }
    find_drives();
    read_disks();
}

static int samples_command(char command, int value) {
    int jump = disks.rows.count / 20;
    if (command == 'C' || (command == 'a' && value == 0)) {
        list.open = 0;
        stop_reading();
        sample_told[0] = sample_there[0] = 0;
    } else if (command == 'a') {
        const char *src = value == 1 ? sample_told : "";
        copy(sample_there, sizeof sample_there, src, strlen(src));
    } else if (command == 'T') {
        move(value);
    } else if (command == 'A') {
        move(value * (jump > ROWS - 2 ? jump : ROWS - 2));
    } else if (command == 'R') {
        go_in();
    } else if (command == 'L') {
        if (disks.depth > 0) {
            const char *p = disks.path[disks.depth - 1];
            copy(disks.want, sizeof disks.want, p, strlen(p));
        }
        return go_back() ? 0 : SAMPLES_LEFT;
    } else if (command == 'P') {
        return choose(value) == INSTRUMENTS_OPENED ? SAMPLES_NONE : SAMPLES_FILE;
    }
    return 0;
}

static void samples_show_header(void) {
    char name[200], where[260] = "";
    const char *drive = "Drives";
    for (int i = 0; disks.depth > 0 && i < drives.count; i++) {
        if (strcmp(drives.entry[i].path, disks.path[0]) == 0) drive = drives.entry[i].name;
    }
    if (disks.depth > 0 && strcmp(disks.path[0], FACTORY) == 0) drive = "Factory Tracks";
    snprintf(where, sizeof where, "%.16s", drive);
    if (disks.depth > 1) {
        short_name(name, sizeof name, path_base(disks.path[disks.depth - 1]));
        snprintf(where, sizeof where, "%.16s%s%s",
            drive, disks.depth > 2 ? " / .. / " : " / ", name);
    }
    show(S_DRIVE + 9, where);
}

static void samples_show(void) {
    if (!list.open) return;
    int count = disks.dir ? 0 : disks.rows.count;
    int row = disks.row[disks.depth];
    int top = top_of(row, count, ROWS);
    char text[SLOT_SIZE] = "", name[200], where[260] = "";
    int there = -1;
    for (int i = 0; i < ROWS; i++) {
        text[0] = 0;
        if (top + i < count) {
            const Entry *e = &disks.rows.entry[top + i];
            int at = (top + i) % ROWS, is_dir = e->name[0] == '/';
            short_name(name, sizeof name, e->name + is_dir);
            const char *len = is_dir || strcmp(lengths[at].path, e->path) != 0
                ? "" : lengths[at].text;
            snprintf(where, sizeof where, "%s%s|%s", is_dir ? "/" : "", name, len);
            show(S_DRIVE + i, where);
            if (strcmp(e->path, sample_there) == 0) there = i;
        } else {
            if (i == 0) {
                const char *msg = disks.dir ? "=Reading the folder"
                    : disks.depth > 0 ? "=No samples in this folder" : "=No drives";
                snprintf(text, sizeof text, "%s", msg);
            }
            show(S_DRIVE + i, text);
        }
    }
    if (count > 0) show_number(S_DRIVE + 7, row - top);
    else show(S_DRIVE + 7, "");
    snprintf(text, sizeof text, "%d %d", top, count);
    show(S_DRIVE + 8, text);
    if (there >= 0) show_number(S_DRIVE + 10, there);
    else show(S_DRIVE + 10, "");
    samples_show_header();
}

// ---------------------------------------------------------------- the screens
int instruments_work(void) {
    static long long shown_at;
    if (!list.open) return 0;
    if (list.kind == SAMPLES) return samples_work();
    const char *file = marked_file();
    if (disks.dir) {
        long long start = now_ms();
        for (int step = 0; step < WORK_STEPS_MAX && disks.dir &&
             now_ms() - start < WORK_MS; step++) {
            read_on();
        }
        if (!disks.dir && has_files() && list.tab[list.kind] == DISKS) instruments_show();
    } else if (file && strcmp(file, facts.path) != 0) {
        long long start = now_ms();
        if (strcmp(file, reading.path) != 0) start_facts(file);
        for (int step = 0; step < WORK_STEPS_MAX && reading.path[0] &&
             now_ms() - start < WORK_MS; step++) {
            read_facts_on();
        }
        if (!reading.path[0]) instruments_show();
    } else if (!look.running) {
        return 0;
    } else {
        long long start = now_ms();
        for (int step = 0; step < WORK_STEPS_MAX && look.running &&
             now_ms() - start < WORK_MS; step++) {
            look_on();
        }
        if (look.running && now_ms() - shown_at < SHOW_MS) return 1;
        shown_at = now_ms();
        instruments_show();
    }
    return 1;
}

static void instruments_show_left(int count, int row, int top, int plugins, int tab) {
    s61_assert(count >= 0);
    s61_assert(tab >= 0);
    const char *name, *path;
    const char *where = plugins ? "Plugin track"
        : list.kind == KITS ? "Drum track" : "Keygroup track";
    List *files;
    char bar[24] = "";
    if (!plugins && tab == DISKS && disks.depth > 0) {
        where = path_base(disks.path[disks.depth - 1]);
        for (int i = 0; i < drives.count; i++) {
            if (disks.depth == 1 && strcmp(drives.entry[i].path, disks.path[0]) == 0) {
                where = drives.entry[i].name;
            }
        }
    } else if (!plugins && tab != DISKS && list.at[list.kind][tab].folder >= 0) {
        where = shown_place(tab)->folder[list.at[list.kind][tab].folder].name;
    }
    show(S_FX_LIST_SLOT, where);
    show_number(S_FX_GROUP, plugins ? list.plugin.tab : tab);
    show_number(S_FX_ROW, count > 0 ? row - top : -1);
    for (int i = 0; i < ROWS; i++) {
        char text[SLOT_SIZE] = "";
        if (line(top + i, &name, &path, &files)) {
            snprintf(text, sizeof text, "%s%s", files ? "/" : "", name);
        }
        show(S_FX_LIST + i, text);
    }
    if (count > ROWS) snprintf(bar, sizeof bar, "%d %d", BAR * top / count, BAR * ROWS / count);
    show(S_FX_BAR, bar);
    list.marked[0] = 0;
    if (!plugins && line(row, &name, &path, &files)) {
        copy(list.marked, sizeof list.marked, path, strlen(path));
    }
}

static void instruments_show_right(int row, int plugins, int tab) {
    s61_assert(tab >= 0);
    const char *name, *path, *kind = "", *title = "", *item[ITEMS] = {0};
    List *files;
    char note[NAME] = "", size[24] = "", sample_text[32] = "";
    int mark = -1, kits = list.kind == KITS;
    Effect *e = marked_plugin();
    int inside = plugins ? list.plugin.inside
        : tab == DISKS ? disks.depth > 0 : list.at[list.kind][tab].folder >= 0;
    if (e) {
        const List *presets = presets_of(e);
        int from = top_of(list.plugin.item, presets->count, ITEMS);
        title = e->name;
        kind = presets->count > 0 ? "presets" : "plain";
        mark = presets->count > 0 ? list.plugin.item - from : -1;
        if (presets->count > 0) {
            snprintf(note, sizeof note, "%d %s",
                presets->count, presets->count == 1 ? "PRESET" : "PRESETS");
        } else {
            snprintf(note, sizeof note, "%s", e->maker);
        }
        for (int i = 0; i < ITEMS && from + i < presets->count; i++) {
            item[i] = presets->entry[from + i].name;
        }
    } else if (plugins) {
        kind = "none";
    } else if (!line(row, &name, &path, &files)) {
        int waiting_scan = tab == DISKS ? disks.dir != NULL : look.running && !looked;
        kind = waiting_scan ? "wait" : tab == DISKS && disks.depth > 0 ? "bare" : "none";
    } else if (files) {
        kind = "folder";
        title = name;
        const char *unit = kits ? (files->count == 1 ? "KIT" : "KITS")
                                : (files->count == 1 ? "KEYGROUP" : "KEYGROUPS");
        snprintf(note, sizeof note, "%d %s", files->count, unit);
        for (int i = 0; i < ITEMS && i < files->count; i++) item[i] = files->entry[i].name;
    } else if (name[0] == '/') {
        kind = "closed";
        title = name + 1;
        snprintf(note, sizeof note, "%s", disks.depth > 0 ? "FOLDER" : "DRIVE");
    } else {
        kind = kits ? "kit" : "keygroup";
        title = name;
        snprintf(note, sizeof note, "%s", kits ? "KIT" : "KEYGROUP");
        if (strcmp(facts.path, path) == 0) {
            double mb = (double)facts.bytes / 1048576;
            if (facts.missing) {
                snprintf(sample_text, sizeof sample_text, "%d, %d missing",
                    facts.samples, facts.missing);
            } else {
                snprintf(sample_text, sizeof sample_text, "%d", facts.samples);
            }
            if (facts.bytes == 0) snprintf(size, sizeof size, "-");
            else if (mb >= 1000) snprintf(size, sizeof size, "%.1f GB", mb / 1024);
            else snprintf(size, sizeof size, mb < 10 ? "%.1f MB" : "%.0f MB",
                mb < 0.1 ? 0.1 : mb);
        }
        item[0] = sample_text;
        item[1] = size;
    }
    show_number(S_FX_SIDE, inside);
    show(S_FX_KIND, kind);
    show(S_FX_TITLE, title);
    show(S_FX_NOTE, note);
    show_number(S_FX_PICK, mark);
    for (int i = 0; i < ITEMS; i++) show(S_FX_ITEM + i, item[i] ? item[i] : "");
}

void instruments_show(void) {
    if (list.kind == SAMPLES) {
        samples_show();
        return;
    }
    int count = line_count(), row = *row_now(), top = top_of(row, count, ROWS);
    int plugins = list.kind == PLUGINS;
    int tab = list.tab[list.kind];
    instruments_show_left(count, row, top, plugins, tab);
    instruments_show_right(row, plugins, tab);
}
