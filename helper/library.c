// Files, the little JSON and XML that the lists need, and the plugins on this MPC. See library.h.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "library.h"
#include "display.h"
#include "s61_assert.h"
#include "screens.h"

#include <dirent.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#if defined(__APPLE__)
#define st_mtim st_mtimespec  // Darwin's struct stat names the nanosecond mtime field differently.
#endif

#define LIB_ARENA_BYTES_MAX ((size_t)64 << 20)
#define LIB_ALIGN_BYTES ((size_t)16)
#define LIB_BLOCK_HDR_BYTES ((size_t)32)
#define LIB_BLOCK_FTR_BYTES ((size_t)16)
#define LIB_BLOCK_MAGIC 0x53363141u
#define LIB_ARENA_WALK_MAX 65536u

typedef struct LibBlock {
    uint32_t magic;
    uint32_t is_free;
    size_t payload_bytes;
    struct LibBlock *prev_free;
    struct LibBlock *next_free;
} LibBlock;

typedef struct {
    size_t payload_bytes;
    uint32_t magic;
    uint32_t is_free;
} LibFooter;

S61_STATIC_ASSERT(sizeof(LibBlock) <= LIB_BLOCK_HDR_BYTES, "LibBlock exceeds 32-byte header");
S61_STATIC_ASSERT(sizeof(LibFooter) <= LIB_BLOCK_FTR_BYTES, "LibFooter exceeds 16-byte footer");
S61_STATIC_ASSERT(LIB_BLOCK_HDR_BYTES % LIB_ALIGN_BYTES == 0, "header must be 16-byte aligned");
S61_STATIC_ASSERT(LIB_BLOCK_FTR_BYTES % LIB_ALIGN_BYTES == 0, "footer must be 16-byte aligned");
S61_STATIC_ASSERT(LIB_ARENA_BYTES_MAX % LIB_ALIGN_BYTES == 0, "arena size must be 16-byte aligned");

static _Alignas(16) unsigned char g_lib_arena[LIB_ARENA_BYTES_MAX];
static LibBlock *g_lib_free_head;
static size_t g_lib_arena_used;
static int g_lib_arena_inited;

static size_t lib_align_up(size_t bytes) {
    size_t min_bytes = bytes > 0 ? bytes : LIB_ALIGN_BYTES;
    return (min_bytes + LIB_ALIGN_BYTES - 1u) & ~(LIB_ALIGN_BYTES - 1u);
}

static size_t lib_block_span(const LibBlock *b) {
    s61_assert(b != NULL);
    return LIB_BLOCK_HDR_BYTES + b->payload_bytes + LIB_BLOCK_FTR_BYTES;
}

static LibFooter *lib_block_footer(LibBlock *b) {
    s61_assert(b != NULL);
    unsigned char *raw = (unsigned char *)b + LIB_BLOCK_HDR_BYTES + b->payload_bytes;
    return (LibFooter *)(void *)raw;
}

static void lib_block_write_footer(LibBlock *b) {
    s61_assert(b != NULL);
    s61_assert(b->magic == LIB_BLOCK_MAGIC);
    LibFooter *f = lib_block_footer(b);
    f->payload_bytes = b->payload_bytes;
    f->magic = LIB_BLOCK_MAGIC;
    f->is_free = b->is_free;
}

static LibBlock *lib_block_next(LibBlock *b) {
    s61_assert(b != NULL);
    unsigned char *next = (unsigned char *)b + lib_block_span(b);
    if (next >= g_lib_arena + LIB_ARENA_BYTES_MAX) return NULL;
    LibBlock *nb = (LibBlock *)(void *)next;
    s61_assert(nb->magic == LIB_BLOCK_MAGIC);
    return nb;
}

static LibBlock *lib_block_prev(LibBlock *b) {
    s61_assert(b != NULL);
    unsigned char *raw = (unsigned char *)b;
    if (raw == g_lib_arena) return NULL;
    s61_assert(raw >= g_lib_arena + LIB_BLOCK_HDR_BYTES + LIB_BLOCK_FTR_BYTES);
    LibFooter *f = (LibFooter *)(void *)(raw - LIB_BLOCK_FTR_BYTES);
    s61_assert(f->magic == LIB_BLOCK_MAGIC);
    unsigned char *prev = raw - LIB_BLOCK_FTR_BYTES - f->payload_bytes - LIB_BLOCK_HDR_BYTES;
    s61_assert(prev >= g_lib_arena);
    LibBlock *pb = (LibBlock *)(void *)prev;
    s61_assert(pb->magic == LIB_BLOCK_MAGIC);
    return pb;
}

static void lib_free_list_push(LibBlock *b) {
    s61_assert(b != NULL);
    s61_assert(b->is_free == 1u);
    b->prev_free = NULL;
    b->next_free = g_lib_free_head;
    if (g_lib_free_head != NULL) g_lib_free_head->prev_free = b;
    g_lib_free_head = b;
}

static void lib_free_list_remove(LibBlock *b) {
    s61_assert(b != NULL);
    if (b->prev_free != NULL) {
        b->prev_free->next_free = b->next_free;
    } else {
        g_lib_free_head = b->next_free;
    }
    if (b->next_free != NULL) b->next_free->prev_free = b->prev_free;
    b->prev_free = NULL;
    b->next_free = NULL;
}

static void lib_arena_init(void) {
    if (g_lib_arena_inited) return;
    LibBlock *first = (LibBlock *)(void *)g_lib_arena;
    first->magic = LIB_BLOCK_MAGIC;
    first->is_free = 1u;
    first->payload_bytes = LIB_ARENA_BYTES_MAX - LIB_BLOCK_HDR_BYTES - LIB_BLOCK_FTR_BYTES;
    first->prev_free = NULL;
    first->next_free = NULL;
    lib_block_write_footer(first);
    g_lib_free_head = first;
    g_lib_arena_used = 0;
    g_lib_arena_inited = 1;
}

static LibBlock *lib_block_from_ptr(void *ptr) {
    s61_assert(ptr != NULL);
    unsigned char *raw = (unsigned char *)ptr;
    s61_assert(raw >= g_lib_arena + LIB_BLOCK_HDR_BYTES);
    s61_assert(raw < g_lib_arena + LIB_ARENA_BYTES_MAX);
    LibBlock *b = (LibBlock *)(void *)(raw - LIB_BLOCK_HDR_BYTES);
    s61_assert(b->magic == LIB_BLOCK_MAGIC);
    s61_assert(b->is_free == 0u);
    return b;
}

static void lib_block_split(LibBlock *b, size_t want) {
    s61_assert(b != NULL);
    s61_assert(b->magic == LIB_BLOCK_MAGIC);
    s61_assert(b->payload_bytes >= want);
    size_t split_min = LIB_BLOCK_HDR_BYTES + LIB_ALIGN_BYTES + LIB_BLOCK_FTR_BYTES;
    if (b->payload_bytes >= want + split_min) {
        size_t rem_payload = b->payload_bytes - want - LIB_BLOCK_HDR_BYTES - LIB_BLOCK_FTR_BYTES;
        b->payload_bytes = want;
        b->is_free = 0u;
        lib_block_write_footer(b);
        unsigned char *rem_raw = (unsigned char *)b + lib_block_span(b);
        LibBlock *rem = (LibBlock *)(void *)rem_raw;
        rem->magic = LIB_BLOCK_MAGIC;
        rem->is_free = 1u;
        rem->payload_bytes = rem_payload;
        lib_block_write_footer(rem);
        lib_free_list_push(rem);
    } else {
        b->is_free = 0u;
        lib_block_write_footer(b);
    }
}

void *lib_alloc(size_t bytes) {
    lib_arena_init();
    if (bytes > LIB_ARENA_BYTES_MAX - LIB_BLOCK_HDR_BYTES - LIB_BLOCK_FTR_BYTES) return NULL;
    size_t want = lib_align_up(bytes);
    LibBlock *cur = g_lib_free_head;
    for (unsigned step = 0; cur != NULL && step < LIB_ARENA_WALK_MAX; step++) {
        s61_assert(cur->magic == LIB_BLOCK_MAGIC);
        s61_assert(cur->is_free == 1u);
        if (cur->payload_bytes >= want) {
            lib_free_list_remove(cur);
            lib_block_split(cur, want);
            g_lib_arena_used += cur->payload_bytes;
            return (unsigned char *)cur + LIB_BLOCK_HDR_BYTES;
        }
        cur = cur->next_free;
    }
    return NULL;
}

void *lib_calloc(size_t count, size_t elem_bytes) {
    if (count > 0 && elem_bytes > LIB_ARENA_BYTES_MAX / count) return NULL;
    size_t total = count * elem_bytes;
    void *ptr = lib_alloc(total);
    if (ptr != NULL && total > 0) memset(ptr, 0, total);
    return ptr;
}

void lib_free(void *ptr) {
    if (ptr == NULL) return;
    s61_assert(g_lib_arena_inited != 0);
    LibBlock *b = lib_block_from_ptr(ptr);
    s61_assert(g_lib_arena_used >= b->payload_bytes);
    g_lib_arena_used -= b->payload_bytes;
    b->is_free = 1u;
    LibBlock *next = lib_block_next(b);
    if (next != NULL && next->is_free == 1u) {
        lib_free_list_remove(next);
        b->payload_bytes += lib_block_span(next);
    }
    LibBlock *prev = lib_block_prev(b);
    if (prev != NULL && prev->is_free == 1u) {
        lib_free_list_remove(prev);
        prev->payload_bytes += lib_block_span(b);
        b = prev;
    }
    lib_block_write_footer(b);
    lib_free_list_push(b);
}

void *lib_realloc(void *ptr, size_t bytes) {
    if (ptr == NULL) return lib_alloc(bytes);
    if (bytes == 0) {
        lib_free(ptr);
        return NULL;
    }
    if (bytes > LIB_ARENA_BYTES_MAX - LIB_BLOCK_HDR_BYTES - LIB_BLOCK_FTR_BYTES) return NULL;
    LibBlock *b = lib_block_from_ptr(ptr);
    size_t want = lib_align_up(bytes);
    if (b->payload_bytes >= want) return ptr;
    size_t grow = want;
    if (b->payload_bytes <= (LIB_ARENA_BYTES_MAX / 4u) && grow < b->payload_bytes * 2u) {
        grow = b->payload_bytes * 2u;
    }
    LibBlock *next = lib_block_next(b);
    if (next != NULL && next->is_free == 1u && b->payload_bytes + lib_block_span(next) >= want) {
        size_t old_payload = b->payload_bytes;
        lib_free_list_remove(next);
        b->payload_bytes += lib_block_span(next);
        lib_block_split(b, b->payload_bytes >= grow ? grow : want);
        g_lib_arena_used += b->payload_bytes - old_payload;
        return ptr;
    }
    void *copy_ptr = lib_alloc(grow);
    if (copy_ptr == NULL && grow > want) copy_ptr = lib_alloc(want);
    if (copy_ptr == NULL) return NULL;
    memcpy(copy_ptr, ptr, b->payload_bytes < bytes ? b->payload_bytes : bytes);
    lib_free(ptr);
    return copy_ptr;
}

char *lib_strdup(const char *text) {
    s61_assert(text != NULL);
    size_t len = strlen(text);
    char *dup = lib_alloc(len + 1u);
    if (dup != NULL) memcpy(dup, text, len + 1u);
    return dup;
}

char *lib_strndup(const char *text, size_t max_bytes) {
    s61_assert(text != NULL);
    size_t len = strnlen(text, max_bytes);
    char *dup = lib_alloc(len + 1u);
    if (dup != NULL) {
        if (len > 0) memcpy(dup, text, len);
        dup[len] = '\0';
    }
    return dup;
}

size_t lib_arena_used_bytes(void) {
    return g_lib_arena_used;
}

#define SYNTHS_FACTORY_PATH "/usr/share/Akai/Content/Synths"
#define SYNTHS_GEN2_PATH "/synths/Synths"
#define DRIVES_PATH "/media"
#define SYNTHS EFFECTS_ROOT SYNTHS_FACTORY_PATH
#define SYNTHS_GEN2 EFFECTS_ROOT SYNTHS_GEN2_PATH
#define DRIVES EFFECTS_ROOT DRIVES_PATH

#define LIBRARY_FILE_BYTES_MAX ((size_t)32 << 20)
#define LIBRARY_TEXT_BYTES_MAX ((size_t)32 << 20)
#define LIBRARY_READ_CHUNK_INIT_BYTES ((size_t)65536)
#define LIBRARY_WRITE_CHUNK_BYTES ((size_t)1 << 20)
#define LIBRARY_READ_CHUNKS_MAX 1048576u
#define LIBRARY_LIST_ENTRIES_MAX 65536
#define LIBRARY_PLUGINS_MAX 4096
#define LIBRARY_JSON_DEPTH_MAX 256

S61_STATIC_ASSERT(
    LIBRARY_FILE_BYTES_MAX >= LIBRARY_READ_CHUNK_INIT_BYTES,
    "file limit must cover initial read chunk");
S61_STATIC_ASSERT(LIBRARY_TEXT_BYTES_MAX > 0, "text buffer limit must be positive");
S61_STATIC_ASSERT(LIBRARY_LIST_ENTRIES_MAX > 0, "list entry limit must be positive");
S61_STATIC_ASSERT(LIBRARY_PLUGINS_MAX > 0, "plugin list limit must be positive");
S61_STATIC_ASSERT(NAME > 0, "plugin name buffer must be positive");
S61_STATIC_ASSERT(GROUPS > 0, "effect group count must be positive");

// The type that the MPC lists each of its effects under. The files do not tell. Vocal and Vintage
// Effects share a button here. The four with an id have no preset files.
static const struct { const char *name; int group; unsigned id; } known[] = {
    {"AIR Delay", DELAY, 0}, {"AIR Diff Delay", DELAY, 0}, {"AIR Non-Lin Reverb", DELAY, 0},
    {"AIR Reverb", DELAY, 0}, {"AIR Spring Reverb", DELAY, 0}, {"Delay Analog", DELAY, 0},
    {"Delay Analog Sync", DELAY, 0}, {"Delay HP", DELAY, 0}, {"Delay LP", DELAY, 0},
    {"Delay Mono", DELAY, 0}, {"Delay Mono Sync", DELAY, 0}, {"Delay Multi-Tap", DELAY, 0},
    {"Delay Ping Pong", DELAY, 0}, {"Delay Stereo", DELAY, 0}, {"Delay Sync", DELAY, 0},
    {"Delay Tape Sync", DELAY, 0}, {"Reverb In Gate", DELAY, 0}, {"Reverb Large", DELAY, 0},
    {"Reverb Large 2", DELAY, 0}, {"Reverb Medium", DELAY, 0}, {"Reverb Out Gate", DELAY, 0},
    {"Reverb Small", DELAY, 0}, {"Sample Delay", DELAY, 0},
    {"AIR Channel Strip", DYNAMICS, 0}, {"AIR Compressor", DYNAMICS, 0},
    {"AIR Limiter", DYNAMICS, 0}, {"AIR Maximizer", DYNAMICS, 0}, {"AIR Noise Gate", DYNAMICS, 0},
    {"AIR Pumper", DYNAMICS, 0}, {"AIR Transient", DYNAMICS, 0}, {"Bus Compressor", DYNAMICS, 0},
    {"Compressor Opto", DYNAMICS, 0}, {"Compressor VCA", DYNAMICS, 0},
    {"Compressor Vintage", DYNAMICS, 0}, {"Mother Ducker", DYNAMICS, 0},
    {"Mother Ducker Input", DYNAMICS, 0}, {"Transient Shaper", DYNAMICS, 0},
    {"AIR Enhancer", FILTER, 0}, {"AIR Filter", FILTER, 0}, {"AIR Filter Gate", FILTER, 0},
    {"AIR Kill EQ", FILTER, 0}, {"AIR Para EQ", FILTER, 0}, {"HP Filter", FILTER, 0},
    {"HP Filter Sweep", FILTER, 0}, {"HP Filter Sync", FILTER, 0},
    {"HP Shelving Filter", FILTER, 0}, {"LP Filter", FILTER, 0}, {"LP Filter Sweep", FILTER, 0},
    {"LP Filter Sync", FILTER, 0}, {"LP Shelving Filter", FILTER, 0},
    {"PEQ 2-Band, 2-Shelf", FILTER, 0}, {"PEQ 4-Band", FILTER, 0},
    {"AIR Amp Sim", HARMONIC, 0}, {"AIR Diode Clip", HARMONIC, 0},
    {"AIR Distortion", HARMONIC, 0}, {"AIR Flavor", HARMONIC, 0},
    {"AIR Freq Shift", HARMONIC, 0}, {"AIR Lo-Fi", HARMONIC, 0}, {"AIR Talk Box", HARMONIC, 0},
    {"AIR Tube Drive", HARMONIC, 0}, {"Decimator", HARMONIC, 0}, {"Distortion Amp", HARMONIC, 0},
    {"Distortion Custom", HARMONIC, 0}, {"Distortion Fuzz", HARMONIC, 0},
    {"Distortion Grimey", HARMONIC, 0}, {"Distortion Overdrive", HARMONIC, 0},
    {"Frequency Shifter", HARMONIC, 0}, {"Granulator", HARMONIC, 0}, {"Resampler", HARMONIC, 0},
    {"TouchFX", HARMONIC, 0},
    {"AIR Ensemble", MODULATION, 0}, {"AIR Flanger", MODULATION, 0},
    {"AIR Fuzz-Wah", MODULATION, 0}, {"AIR Half Speed", MODULATION, 0},
    {"AIR Multi-Chorus", MODULATION, 0}, {"AIR Phaser", MODULATION, 0},
    {"AIR Pitch Shifter", MODULATION, 0}, {"AIR Stereo Width", MODULATION, 0},
    {"AIR Stutter", MODULATION, 0}, {"Auto Wah", MODULATION, 0}, {"Autopan", MODULATION, 0},
    {"Autopan Sync", MODULATION, 0}, {"Chorus 2-voice", MODULATION, 0},
    {"Chorus 4-voice", MODULATION, 0}, {"Flanger", MODULATION, 0},
    {"Flanger Sync", MODULATION, 0}, {"Phaser 1", MODULATION, 0}, {"Phaser 2", MODULATION, 0},
    {"Phaser Sync", MODULATION, 0}, {"Tremolo", MODULATION, 0}, {"Tremolo Sync", MODULATION, 0},
    {"AIR Vocal Doubler", VOICE, 0}, {"AIR Vocal Harmonizer", VOICE, 0},
    {"AIR Vocal Tuner", VOICE, 0},
    // Sold or handed out apart from MPC OS.
    {"AIR Delay Pro", DELAY, 0}, {"AIR Ether", DELAY, 0}, {"AIR Multitap Delay", DELAY, 0},
    {"AIR Reverb Pro", DELAY, 0}, {"AIR Expander", DYNAMICS, 0},
    {"Color Compressor", DYNAMICS, 0}, {"AIR Vintage Filter", FILTER, 0},
    {"AIR Visual EQ4", FILTER, 0}, {"AIR Soft Clipper", HARMONIC, 0},
    {"AIR Chorus", MODULATION, 0}, {"AIR Jura Chorus", MODULATION, 0},
    {"MPC3000", VOICE, 0x41437666}, {"MPC60", VOICE, 0x41437665},
    {"SP1200", VOICE, 0x41437667}, {"SP1200 ring", VOICE, 0x41437668},
};
#define KNOWN ((int)(sizeof known / sizeof known[0]))

Effect *effects, *instruments;
int effect_count, instrument_count;

// ---------------------------------------------------------------- files
// zlib is part of the MPC. Loaded by name, so that the helper still runs should it ever be missing.
static void *(*gz_open)(const char *, const char *);
static int (*gz_read)(void *, void *, unsigned);
static int (*gz_write)(void *, const void *, unsigned);
static int (*gz_close)(void *);

int load_zlib(void) {
    // The MPC is Linux, where this is zlib's name; dylib is tried so the native host tests
    // (this function is not hardware-specific) also find zlib on macOS.
    void *z = dlopen("libz.so.1", RTLD_NOW);
    if (!z) z = dlopen("libz.dylib", RTLD_NOW);
    if (!z) return 0;
    void *sym_open = dlsym(z, "gzopen");
    void *sym_read = dlsym(z, "gzread");
    void *sym_write = dlsym(z, "gzwrite");
    void *sym_close = dlsym(z, "gzclose");
    memcpy(&gz_open, &sym_open, sizeof gz_open);
    memcpy(&gz_read, &sym_read, sizeof gz_read);
    memcpy(&gz_write, &sym_write, sizeof gz_write);
    memcpy(&gz_close, &sym_close, sizeof gz_close);
    return gz_open && gz_read && gz_write && gz_close;
}

// The first bytes of a file, unpacked, with a 0 after them. Returns how many, or -1.
int read_start(const char *path, char *to, unsigned size) {
    s61_assert(path != NULL);
    s61_assert(to != NULL);
    s61_assert(size > 0);
    s61_assert(gz_open != NULL);
    void *f = gz_open(path, "rb");
    int n = f ? gz_read(f, to, size - 1) : -1;
    if (f) (void)gz_close(f);
    s61_assert(n < (int)size);
    to[n < 0 ? 0 : n] = '\0';
    return n;
}

char *read_file(const char *path) {
    s61_assert(path != NULL);
    s61_assert(gz_open != NULL);
    s61_assert(gz_read != NULL);
    s61_assert(gz_close != NULL);
    void *f = gz_open(path, "rb");
    if (!f) return NULL;

    size_t size = 0;
    size_t room = LIBRARY_READ_CHUNK_INIT_BYTES;
    char *data = lib_alloc(room + 1);
    if (!data) {
        (void)gz_close(f);
        return NULL;
    }

    int failed = 0;
    int eof = 0;
    for (unsigned chunk = 0; chunk < LIBRARY_READ_CHUNKS_MAX; ++chunk) {
        s61_assert(size < room);
        int n = gz_read(f, data + size, (unsigned)(room - size));
        if (n < 0) {
            failed = 1;
            break;
        }
        if (n == 0) {
            eof = 1;
            break;
        }
        if ((size_t)n > LIBRARY_FILE_BYTES_MAX - size) {
            failed = 1;
            break;
        }
        size += (size_t)n;
        if (size < room) continue;
        size_t next_room = room <= LIBRARY_FILE_BYTES_MAX / 2 ?
            room * 2 : LIBRARY_FILE_BYTES_MAX + 1;
        char *more = lib_realloc(data, next_room + 1);
        if (!more) {
            failed = 1;
            break;
        }
        data = more;
        room = next_room;
    }
    (void)gz_close(f);
    if (failed || !eof) {
        lib_free(data);
        return NULL;
    }
    s61_assert(size <= LIBRARY_FILE_BYTES_MAX);
    data[size] = '\0';
    return data;
}

// Whether nobody has written to a file since the last look.
int same_file(const struct stat *a, const struct stat *b) {
    s61_assert(a != NULL);
    s61_assert(b != NULL);
    return a->st_ino == b->st_ino &&
           a->st_size == b->st_size &&
           a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
           a->st_mtim.tv_nsec == b->st_mtim.tv_nsec;
}

void *open_packed(const char *path) {
    s61_assert(path != NULL);
    s61_assert(gz_open != NULL);
    return gz_open(path, "rb");
}

int read_packed(void *file, char *to, unsigned size) {
    s61_assert(file != NULL);
    s61_assert(to != NULL);
    s61_assert(gz_read != NULL);
    return gz_read(file, to, size);
}

int close_packed(void *file) {
    s61_assert(file != NULL);
    s61_assert(gz_close != NULL);
    return gz_close(file);
}

int write_file(const char *path, const char *data, size_t size) {
    s61_assert(path != NULL);
    s61_assert(data != NULL || size == 0);
    s61_assert(gz_open != NULL);
    void *f = gz_open(path, "wb1");
    if (!f) return 0;
    int good = 1;
    while (good && size > 0) {
        unsigned n = size < LIBRARY_WRITE_CHUNK_BYTES ?
            (unsigned)size : (unsigned)LIBRARY_WRITE_CHUNK_BYTES;
        good = gz_write(f, data, n) == (int)n;
        data += n;
        size -= n;
    }
    return gz_close(f) == 0 && good;
}

int write_scale(const char *path, const char *root, const char *name) {
    s61_assert(path != NULL);
    s61_assert(root != NULL);
    s61_assert(name != NULL);
    char next[PATH_MAX];
    if (strpbrk(root, "\\\"\n") || strpbrk(name, "\\\"\n")) return 0;
    int path_len = snprintf(next, sizeof next, "%s.new", path);
    if (path_len < 0 || (size_t)path_len >= sizeof next) return 0;
    FILE *f = fopen(next, "w");
    if (!f) return 0;
    int written = fprintf(f, "return { \"%s\", \"%s\" }\n", root, name);
    int closed = fclose(f) == 0;
    return written > 0 && closed && rename(next, path) == 0;
}

// ---------------------------------------------------------------- text
void copy(char *to, size_t size, const char *from, size_t n) {
    s61_assert(to != NULL);
    s61_assert(size > 0);
    s61_assert(from != NULL || n == 0);
    if (n >= size) n = size - 1;
    if (n > 0) memcpy(to, from, n);
    to[n] = '\0';
}

void put_n(Text *t, const char *s, size_t n) {
    s61_assert(t != NULL);
    s61_assert(s != NULL || n == 0);
    if (t->failed) return;
    if (n >= LIBRARY_TEXT_BYTES_MAX || t->size > LIBRARY_TEXT_BYTES_MAX - n - 1) {
        t->failed = 1;
        return;
    }
    size_t needed = t->size + n + 1;
    if (needed > t->room) {
        size_t room = needed <= LIBRARY_TEXT_BYTES_MAX / 2 ? needed * 2 : LIBRARY_TEXT_BYTES_MAX;
        char *more = lib_realloc(t->data, room);
        if (!more) {
            t->failed = 1;
            return;
        }
        t->data = more;
        t->room = room;
    }
    s61_assert(t->data != NULL);
    s61_assert(t->size + n < t->room);
    if (n > 0) memcpy(t->data + t->size, s, n);
    t->size += n;
    t->data[t->size] = '\0';
}

void put(Text *t, const char *s) {
    s61_assert(t != NULL);
    s61_assert(s != NULL);
    put_n(t, s, strlen(s));
}

void put_string(Text *t, const char *s) {    /* as JSON */
    s61_assert(t != NULL);
    s61_assert(s != NULL);
    put(t, "\"");
    for (; *s; s++) {
        char hex[8];
        if (*s == '"' || *s == '\\') put_n(t, "\\", 1);
        if ((unsigned char)*s < 32) {
            int written = snprintf(hex, sizeof hex, "\\u%04x", (unsigned char)*s);
            s61_assert(written == 6);
            put(t, hex);
        } else {
            put_n(t, s, 1);
        }
    }
    put(t, "\"");
}

// Show a text. Names in files are UTF-8, the screens take Latin-1.
void show(int slot, const char *t) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(t != NULL);
    char out[SLOT_SIZE];
    unsigned n = 0;
    for (const unsigned char *p = (const unsigned char *)t; *p && n < sizeof out - 1; p++) {
        if (*p < 128) {
            out[n++] = (char)*p;
        } else if ((*p == 0xC2 || *p == 0xC3) && (p[1] & 0xC0) == 0x80) {
            out[n++] = (char)(*p << 6 | (p[1] & 0x3F));
            p++;
        } else if (*p >= 0xC0) {
            out[n++] = '?';
        }
    }
    s61_assert(n < SLOT_SIZE);
    display_set((unsigned)slot, out, n);
}

void show_number(int slot, int value) {
    s61_assert(slot >= 0);
    s61_assert(slot < SLOT_COUNT);
    char t[16];
    int written = snprintf(t, sizeof t, "%d", value);
    s61_assert(written > 0);
    s61_assert((size_t)written < sizeof t);
    show(slot, t);
}

// ---------------------------------------------------------------- JSON, as little as needed
const char *space(const char *p) {
    s61_assert(p != NULL);
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
    return p;
}

// Behind the value that starts at p, or NULL if it does not end.
const char *behind(const char *p) {
    s61_assert(p != NULL);
    int depth = 0;
    for (p = space(p); *p; p++) {
        if (*p == '"') {
            for (p++; *p != '"'; p++) {
                if (*p == '\\') p++;
                if (!*p) return NULL;
            }
        } else if (*p == '{' || *p == '[') {
            depth++;
            if (depth > LIBRARY_JSON_DEPTH_MAX) return NULL;
            continue;
        } else if (*p == '}' || *p == ']') {
            depth--;
        } else if (depth > 0) {
            continue;
        } else {
            while (*p && !strchr(",}] \n\r\t", *p)) p++; // a number or a word
            return p;
        }
        if (depth <= 0) return depth < 0 ? NULL : p + 1;
    }
    return NULL;
}

// The value of a key in the object at p, or NULL.
const char *member(const char *p, const char *name) {
    s61_assert(name != NULL);
    if (!p || *(p = space(p)) != '{') return NULL;
    size_t name_len = strlen(name);
    for (p = space(p + 1); *p == '"'; p = space(p + 1)) {
        const char *key = p;
        const char *end = behind(p);
        if (!end || *(p = space(end)) != ':') return NULL;
        p = space(p + 1);
        if ((size_t)(end - key) == name_len + 2 && strncmp(key + 1, name, name_len) == 0) {
            return p;
        }
        if (!(p = behind(p)) || *(p = space(p)) != ',') return NULL;
    }
    return NULL;
}

long long number_at(const char *p, long long otherwise) {
    return p && (*p == '-' || (*p >= '0' && *p <= '9')) ? strtoll(p, NULL, 10) : otherwise;
}

int true_at(const char *p) { return p && strncmp(p, "true", 4) == 0; }

void string_at(const char *p, char *to, size_t size) {
    s61_assert(to != NULL);
    s61_assert(size > 0);
    size_t n = 0;
    if (p && *p == '"') {
        for (p++; *p && *p != '"' && n < size - 1; p++) {
            if (*p == '\\' && p[1]) {
                p++;
                if (*p == 'u' && strspn(p + 1, "0123456789abcdefABCDEF") >= 4) {
                    char digits[5] = {p[1], p[2], p[3], p[4], '\0'};
                    unsigned c = (unsigned)strtoul(digits, NULL, 16);
                    p += 4;
                    if (c < 32 || (c >= 0xD800 && c < 0xE000)) c = '?';
                    if (n + 3 >= size) break;
                    if (c > 0x7FF) {
                        to[n++] = (char)(0xE0 | c >> 12);
                        to[n++] = (char)(0x80 | (c >> 6 & 0x3F));
                    } else if (c > 127) {
                        to[n++] = (char)(0xC0 | c >> 6);
                    }
                    to[n++] = (char)(c > 127 ? 0x80 | (c & 0x3F) : c);
                    continue;
                }
            }
            to[n++] = *p;
        }
    }
    s61_assert(n < size);
    to[n] = '\0';
}

// ---------------------------------------------------------------- the effects there are
int is_folder(const char *path) {
    s61_assert(path != NULL);
    struct stat s;
    return stat(path, &s) == 0 && S_ISDIR(s.st_mode);
}

void clear_list(List *l) {
    s61_assert(l != NULL);
    s61_assert(l->count >= 0);
    for (int i = 0; i < l->count; i++) {
        lib_free(l->entry[i].name);
        lib_free(l->entry[i].path);
    }
    lib_free(l->entry);
    *l = (List){0};
}

static int by_path(const void *a, const void *b) {
    s61_assert(a != NULL);
    s61_assert(b != NULL);
    return strcmp(((const Entry *)a)->path, ((const Entry *)b)->path);
}

// The files in a folder with this ending, or its folders if there is none, in the order of their
// names, which start with a number that is not shown. deeper: also those one folder further in.
void read_list(List *l, const char *folder, const char *ending, int deeper) {
    s61_assert(l != NULL);
    s61_assert(folder != NULL);
    s61_assert(l->count >= 0);
    DIR *d = opendir(folder);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && l->count < LIBRARY_LIST_ENTRIES_MAX) {
        char path[PATH_MAX];
        size_t n = strlen(e->d_name);
        size_t tail = ending ? strlen(ending) : 0;
        int len = snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
        if (e->d_name[0] == '.' || len < 0 || (size_t)len >= sizeof path) continue;
        int is_dir = is_folder(path);
        if (is_dir && deeper) read_list(l, path, ending, 0);
        if (l->count >= LIBRARY_LIST_ENTRIES_MAX) break;
        int skip = ending ?
            (is_dir || n <= tail || strcasecmp(e->d_name + n - tail, ending) != 0) : !is_dir;
        if (skip) continue;
        const char *name = e->d_name;
        size_t digits = strspn(name, "0123456789");
        if (digits > 0 && name[digits] == '-' && digits + 1 < n - tail) {
            name += digits + 1;
            n -= digits + 1;
        }
        Entry *more = lib_realloc(l->entry, (size_t)(l->count + 1) * sizeof *more);
        if (!more) break;
        l->entry = more;
        char *dup_name = lib_strndup(name, n - tail);
        char *dup_path = lib_strdup(path);
        if (!dup_name || !dup_path) {
            lib_free(dup_name);
            lib_free(dup_path);
            break;
        }
        l->entry[l->count++] = (Entry){dup_name, dup_path};
    }
    (void)closedir(d);
    if (l->count > 1) qsort(l->entry, (size_t)l->count, sizeof *l->entry, by_path);
}

List *presets_of(Effect *e) {
    s61_assert(e != NULL);
    if (!e->have_presets) {
        char path[PATH_MAX];
        int len = snprintf(path, sizeof path, "%s/Presets", e->folder);
        if (len >= 0 && (size_t)len < sizeof path) read_list(&e->presets, path, ".xpl", 1);
        e->have_presets = 1;
    }
    return &e->presets;
}

void unescape(char *to, size_t size, const char *from, const char *end) {
    s61_assert(to != NULL);
    s61_assert(size > 0);
    s61_assert(from != NULL);
    s61_assert(end != NULL);
    s61_assert(from <= end);
    static const struct { const char *code; char c; } codes[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}
    };
    size_t out = 0;
    for (; from < end && out < size - 1; from++) {
        char c = *from;
        for (size_t i = 0; c == '&' && i < sizeof codes / sizeof codes[0]; i++) {
            size_t code = strlen(codes[i].code);
            if ((size_t)(end - from) >= code && strncmp(from, codes[i].code, code) == 0) {
                c = codes[i].c;
                from += code - 1;
                break;
            }
        }
        to[out++] = c;
    }
    s61_assert(out < size);
    to[out] = '\0';
}

// An attribute of the PLUGIN element of a preset file.
static int attribute(const char *xml, const char *name, char *to, size_t size) {
    s61_assert(xml != NULL);
    s61_assert(name != NULL);
    s61_assert(to != NULL);
    s61_assert(size > 0);
    const char *p = strstr(xml, "<PLUGIN");
    const char *end = p ? strchr(p, '>') : NULL;
    size_t n = strlen(name);
    to[0] = '\0';
    while (p && end && (p = strstr(p + 1, name)) != NULL && p < end) {
        if (p[-1] != ' ' || p[n] != '=' || p[n + 1] != '"') continue;
        const char *close = strchr(p + n + 2, '"');
        unescape(to, size, p + n + 2, close ? close : p + n + 2);
        return 1;
    }
    return 0;
}

static void add_to(Effect **all, int *count, const Effect *e) {
    s61_assert(all != NULL);
    s61_assert(count != NULL);
    s61_assert(e != NULL);
    s61_assert(*count >= 0);
    if (*count >= LIBRARY_PLUGINS_MAX) return;
    for (int i = 0; i < *count; i++) {
        if ((*all)[i].id == e->id && strcmp((*all)[i].name, e->name) == 0) return;
    }
    Effect *more = lib_realloc(*all, (size_t)(*count + 1) * sizeof *more);
    if (!more) return;
    *all = more;
    more[(*count)++] = *e;
}

static int group_of(const char *name) {
    s61_assert(name != NULL);
    for (int i = 0; i < KNOWN; i++) {
        if (strcmp(known[i].name, name) == 0) return known[i].group;
    }
    return EXTERNAL;
}

// Where an effect of the MPC's that is not in the table belongs, as far as its name tells.
static int group_by_words(const char *name) {
    s61_assert(name != NULL);
    static const struct { const char *word; int group; } words[] = {
        {"vocal", VOICE}, {"reverb", DELAY}, {"delay", DELAY}, {"echo", DELAY},
        {"compressor", DYNAMICS}, {"limiter", DYNAMICS}, {"expander", DYNAMICS},
        {"gate", DYNAMICS}, {"maximizer", DYNAMICS}, {"channel strip", DYNAMICS},
        {"filter", FILTER}, {" eq", FILTER}, {"distortion", HARMONIC}, {"clip", HARMONIC},
        {"saturat", HARMONIC}, {"chorus", MODULATION}, {"flanger", MODULATION},
        {"phaser", MODULATION}, {"tremolo", MODULATION},
    };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (strcasestr(name, words[i].word)) return words[i].group;
    }
    return EXTERNAL;
}

// A plugin as the MPC keeps its own: what it is stands in its presets. A few of those call an
// effect of ours an instrument, so for the ones in the table that does not count.
static void look_at_synth(const char *folder) {
    s61_assert(folder != NULL);
    Effect e = {0};
    copy(e.folder, sizeof e.folder, folder, strlen(folder));
    List *presets = presets_of(&e);
    char *xml = presets->count > 0 ? read_file(presets->entry[0].path) : NULL;
    char id[16], kind[8] = "";
    if (xml &&
        attribute(xml, "name", e.name, sizeof e.name) &&
        attribute(xml, "uid", id, sizeof id) &&
        attribute(xml, "file", e.file, sizeof e.file) &&
        attribute(xml, "format", e.format, sizeof e.format)) {
        attribute(xml, "manufacturer", e.maker, sizeof e.maker);
        attribute(xml, "isInstrument", kind, sizeof kind);
        e.id = (unsigned)strtoul(id, NULL, 16);
        e.group = group_of(e.name);
        int is_effect = e.group != EXTERNAL || strcmp(kind, "0") == 0;
        int before = effect_count + instrument_count;
        if (e.group == EXTERNAL && strcmp(e.format, "MPC") == 0) {
            e.group = group_by_words(e.name);
        }
        if (is_effect) {
            add_to(&effects, &effect_count, &e);
        } else if (strcmp(kind, "1") == 0) {
            e.group = strcmp(e.format, "MPC") != 0 ? OWN :
                      strncmp(e.name, "DrumSynth", 9) == 0 ? DRUMSYNTH : SYNTH;
            add_to(&instruments, &instrument_count, &e);
        }
        if (effect_count + instrument_count > before) presets = NULL; // list belongs to it now
    }
    lib_free(xml);
    if (presets) clear_list(presets);
}

// A plugin that the user has installed.
static void look_at_plugin(const char *folder) {
    s61_assert(folder != NULL);
    Effect e = {.group = EXTERNAL, .format = "VST"};
    char path[PATH_MAX], id[32], kind[32];
    int path_len = snprintf(path, sizeof path, "%s/plugin.json", folder);
    if (path_len < 0 || (size_t)path_len >= sizeof path) return;
    char *json = read_file(path);
    const char *raw = json ? (strncmp(json, "\xEF\xBB\xBF", 3) == 0 ? json + 3 : json) : NULL;
    const char *top = raw ? space(raw) : NULL;
    if (top && behind(top)) {
        const char *uid = member(top, "uid");
        string_at(member(top, "name"), e.name, sizeof e.name);
        string_at(member(top, "manufacturer"), e.maker, sizeof e.maker);
        string_at(member(top, "kind"), kind, sizeof kind);
        string_at(uid, id, sizeof id);
        if (strlen(id) == 4) {
            e.id = ((unsigned)(unsigned char)id[0] << 24) |
                   ((unsigned)(unsigned char)id[1] << 16) |
                   ((unsigned)(unsigned char)id[2] << 8) |
                   (unsigned char)id[3];
        } else {
            e.id = id[0] ? (unsigned)strtoul(id, NULL, 0) : (unsigned)number_at(uid, 0);
        }
        int instrument = kind[0] ? strcmp(kind, "effect") != 0 :
                                   true_at(member(top, "isInstrument"));
        if (e.name[0] && e.id) {
            (void)snprintf(e.file, sizeof e.file, "VST:%s", e.name);
            copy(e.folder, sizeof e.folder, folder, strlen(folder));
            if (instrument) {
                e.group = OWN;
                add_to(&instruments, &instrument_count, &e);
            } else {
                add_to(&effects, &effect_count, &e);
            }
        }
    }
    lib_free(json);
}

void look_in(const char *folder, void (*look)(const char *)) {
    s61_assert(folder != NULL);
    s61_assert(look != NULL);
    DIR *d = opendir(folder);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char path[PATH_MAX];
        int len = snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
        if (e->d_name[0] == '.' || len < 0 || (size_t)len >= sizeof path) continue;
        if (is_folder(path)) look(path);
    }
    (void)closedir(d);
}

static void look_at_drive(const char *drive) {
    s61_assert(drive != NULL);
    char path[PATH_MAX];
    int len = snprintf(path, sizeof path, "%s/VST2 Plugins", drive);
    if (len >= 0 && (size_t)len < sizeof path) look_in(path, look_at_plugin);
    len = snprintf(path, sizeof path, "%s/Synths", drive);
    if (len >= 0 && (size_t)len < sizeof path) look_in(path, look_at_synth);
}

static int by_group(const void *a, const void *b) {
    s61_assert(a != NULL);
    s61_assert(b != NULL);
    const Effect *x = a, *y = b;
    return x->group != y->group ? x->group - y->group : strcasecmp(x->name, y->name);
}

static void forget_all(Effect **all, int *count) {
    s61_assert(all != NULL);
    s61_assert(count != NULL);
    s61_assert(*count >= 0);
    for (int i = 0; i < *count; i++) clear_list(&(*all)[i].presets);
    lib_free(*all);
    *all = NULL;
    *count = 0;
}

static void scan_subpath(const char *root, const char *subpath, void (*fn)(const char *)) {
    s61_assert(root != NULL);
    s61_assert(subpath != NULL);
    s61_assert(fn != NULL);
    char path[PATH_MAX];
    int len = snprintf(path, sizeof path, "%s%s", root, subpath);
    if (len >= 0 && (size_t)len < sizeof path) fn(path);
}

static void look_in_synths(const char *folder) {
    s61_assert(folder != NULL);
    look_in(folder, look_at_synth);
}

static void look_in_drives(const char *folder) {
    s61_assert(folder != NULL);
    look_in(folder, look_at_drive);
}

void find_plugins_in(const char *root) {
    s61_assert(root != NULL);
    forget_all(&effects, &effect_count);
    forget_all(&instruments, &instrument_count);
    scan_subpath(root, SYNTHS_FACTORY_PATH, look_in_synths);
    scan_subpath(root, SYNTHS_GEN2_PATH, look_in_synths);
    for (int i = 0; i < KNOWN; i++) {
        if (!known[i].id) continue;
        Effect e = {
            .id = known[i].id,
            .group = known[i].group,
            .format = "MPC",
            .maker = "Akai Professional",
            .have_presets = 1
        };
        copy(e.name, sizeof e.name, known[i].name, strlen(known[i].name));
        copy(e.file, sizeof e.file, known[i].name, strlen(known[i].name));
        add_to(&effects, &effect_count, &e);
    }
    scan_subpath(root, DRIVES_PATH, look_in_drives);
    scan_subpath(root, "/storage", look_at_drive);
    scan_subpath(root, "/nvme", look_at_drive);
    scan_subpath(root, "/sdcard", look_at_drive);
    if (effect_count > 1) qsort(effects, (size_t)effect_count, sizeof *effects, by_group);
    if (instrument_count > 1) {
        qsort(instruments, (size_t)instrument_count, sizeof *instruments, by_group);
    }
}

void find_plugins(void) {
    find_plugins_in(EFFECTS_ROOT);
}

// The first of `shown` rows, with the marked one near the middle.
int top_of(int marked, int count, int shown) {
    s61_assert(count >= 0);
    s61_assert(shown >= 0);
    int top = marked - shown / 2;
    if (top > count - shown) top = count - shown;
    if (top < 0) top = 0;
    s61_assert(top >= 0);
    return top;
}
