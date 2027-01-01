// What the lists of effects, instruments and keygroups share: reading the files on the MPC's
// drives, and the plugins that are there.

#ifndef LIBRARY_H
#define LIBRARY_H

#include <limits.h>
#include <stddef.h>
#include <sys/stat.h>

#ifndef EFFECTS_FOLDER
#define EFFECTS_FOLDER "/tmp/s61fx"          /* must match the script */
#endif
#ifndef EFFECTS_ROOT
#define EFFECTS_ROOT ""
#endif
#define NAME 96

void logf_(const char *fmt, ...);

// ---------------------------------------------------------------- static arena
void *lib_alloc(size_t bytes);
void *lib_calloc(size_t count, size_t elem_bytes);
void *lib_realloc(void *ptr, size_t bytes);
char *lib_strdup(const char *text);
char *lib_strndup(const char *text, size_t max_bytes);
void lib_free(void *ptr);
size_t lib_arena_used_bytes(void);

// ---------------------------------------------------------------- files
int load_zlib(void);                         /* before any of the rest; 0 if it is missing */
int is_folder(const char *path);
char *read_file(const char *path);           /* unpacked if gzip, NUL-terminated, or NULL */
int same_file(const struct stat *a, const struct stat *b);
int read_start(const char *path, char *to, unsigned size);
void *open_packed(const char *path);         /* read bit by bit; NULL if not there */
int read_packed(void *file, char *to, unsigned size); /* bytes read: 0 EOF, -1 broken */
int close_packed(void *file);                /* not 0 if the file was cut off */
int write_file(const char *path, const char *data, size_t size);
/* For the script: { "C", "Major" }, or { "", "" }. */
int write_scale(const char *path, const char *root, const char *name);
#define SCALE_FILE EFFECTS_FOLDER "/scale.lua"        /* the project's, */
#define SCALE_NOW_FILE EFFECTS_FOLDER "/scalenow.lua" /* MPC's Pad Perform; must match script */
void look_in(const char *folder, void (*look)(const char *)); /* each folder in it */

typedef struct { char *name, *path; } Entry; /* the name as shown, the file */
typedef struct { Entry *entry; int count; } List;
void clear_list(List *l);
void read_list(List *l, const char *folder, const char *ending, int deeper);

// ---------------------------------------------------------------- text
void copy(char *to, size_t size, const char *from, size_t n);
typedef struct { char *data; size_t size, room; int failed; } Text;
void put_n(Text *t, const char *s, size_t n);
void put(Text *t, const char *s);
void put_string(Text *t, const char *s);     /* as JSON */
void unescape(char *to, size_t size, const char *from, const char *end); /* XML */
void show(int slot, const char *t);          /* on the screens */
void show_number(int slot, int value);
int top_of(int marked, int count, int shown);

const char *space(const char *p);            /* JSON: behind the spaces */
const char *behind(const char *p);
const char *member(const char *p, const char *name);
long long number_at(const char *p, long long otherwise);
int true_at(const char *p);
void string_at(const char *p, char *to, size_t size);

// ---------------------------------------------------------------- the plugins
enum {
    DELAY, DYNAMICS, FILTER, HARMONIC, MODULATION, VOICE, EXTERNAL, RACK, GROUPS
};                                           /* of an effect */
enum { SYNTH, DRUMSYNTH, OWN };              /* of an instrument */
typedef struct {
    char name[NAME], maker[NAME], format[8], file[NAME + 8], folder[PATH_MAX];
    unsigned id;
    int group;
    List presets;
    int have_presets;                        /* the list has been read */
} Effect;
extern Effect *effects, *instruments;        /* sorted by type, then by name */
extern int effect_count, instrument_count;
void find_plugins(void);
List *presets_of(Effect *e);

#endif
