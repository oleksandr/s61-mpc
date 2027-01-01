// Reads the notes and automation of a clip from the file that the MPC saves a track to, and
// writes them as a Lua table for the script:
//   return { type = 0, pads = { 36, ... }, names = { 3, "Doubling", ... }, clips = { { key = 0,
//     from = 0, to = 7680, beats = 4, beat = 960, others = 0, notes = { ... },
//     automation = { ... } } } }
// type is the track's: 0 = drum, 1 = keygroup, 3 = plugin, 4 = MIDI. pads, only for a drum track:
// the note of each pad. names: the plugin's parameters, number and name. clips: the one clip, or
// each sequence with events. Each note is seven values: time, note, velocity, length,
// probability, ratchet, and its modifiers. These are 0 for none, a text such as "0=0.5;2=0.7"
// with the number and value of each, 1 for a muted note, or 2 for modifiers that scripts cannot
// set. The MPC finds a note only by a text that agrees in the modifier touched last, too, so that
// one comes last. Many notes have a modifier that is on and changes nothing. Each automation
// event is six: time, type, what it belongs to, parameter, value, and 1 for one that the MPC
// added itself.

#include "notes.h"
#include "s61_assert.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define READ_TRIES 20
#define READ_WAIT_US 100000

enum {
    NOTES_PAD_COUNT = 128,
    NOTES_MODIFIER_COUNT = 16,
    NOTES_PLACE_COUNT = 4
};

S61_STATIC_ASSERT(READ_TRIES > 0 && READ_TRIES <= 100, "READ_TRIES must be bounded");
S61_STATIC_ASSERT(READ_WAIT_US > 0, "READ_WAIT_US must be positive");
S61_STATIC_ASSERT(NOTES_PAD_COUNT == 128, "MPC drum tracks have 128 pads");
S61_STATIC_ASSERT(NOTES_MODIFIER_COUNT == 16, "MPC notes have 16 modifier slots");

// The MPC copies the track's samples into a folder next to the file. A file with the folder's
// name prevents that: on the MPC /tmp is memory.
void notes_start(void) {
    static const char *const folders[] = {
        TRACK_FILE "_[TrackData]",
        EFFECTS_FOLDER "/track.xty_[TrackData]",
    };
    const size_t folder_count = sizeof(folders) / sizeof(folders[0]);
    s61_assert(folder_count == 2U);
    for (size_t i = 0; i < folder_count; i++) {
        s61_assert(folders[i] != NULL);
        FILE *f = fopen(folders[i], "w");
        if (f != NULL) {
            (void)fclose(f);
        }
    }
}

// The first and the next item of a JSON list.
static const char *item(const char *p) {
    if (p == NULL) {
        return NULL;
    }
    p = space(p);
    if (*p != '[') {
        return NULL;
    }
    p = space(p + 1);
    return *p == ']' ? NULL : p;
}

static const char *next_item(const char *p) {
    p = behind(p);
    if (p == NULL) {
        return NULL;
    }
    p = space(p);
    if (*p != ',') {
        return NULL;
    }
    return space(p + 1);
}

static void put_number(Text *t, long long n) {
    s61_assert(t != NULL);

    char s[32];
    int written = snprintf(s, sizeof(s), "%lld", n);
    s61_assert(written > 0);
    s61_assert((size_t)written < sizeof(s));
    put(t, s);
}

static void put_member(Text *t, const char *in, const char *name, long long otherwise) {
    s61_assert(t != NULL);
    s61_assert(name != NULL);

    put_number(t, number_at(member(in, name), otherwise));
    put(t, ",");
}

// A number with all its digits: a velocity that is a little off would make another note of it.
static void put_exact(Text *t, const char *p) {
    s61_assert(t != NULL);

    size_t n = p != NULL ? strspn(p, "0123456789.eE+-") : 0U;
    if (n > 0U) {
        s61_assert(p != NULL);
        put_n(t, p, n);
    } else {
        put(t, "0");
    }
    put(t, ",");
}

static void put_quoted(Text *t, const char *s) {
    s61_assert(t != NULL);
    s61_assert(s != NULL);

    char hex[8];
    put(t, "\"");
    for (; *s != '\0'; s++) {
        int written = snprintf(hex, sizeof(hex), "\\%03u", (unsigned char)*s);
        s61_assert(written == 4);
        s61_assert((size_t)written < sizeof(hex));
        put(t, hex);
    }
    put(t, "\"");
}

static void put_modifiers(Text *t, const char *event, const char *note) {
    s61_assert(t != NULL);
    s61_assert(event != NULL);
    s61_assert(note != NULL);

    static const char *const names[NOTES_MODIFIER_COUNT] = {
        "Tuning (coarse)", "Tuning (fine)", "Cutoff", "Resonance",
        "Filter Env Amount", "Pan", "Level", "Env Attack",
        "Env Decay", "Env Release", NULL, NULL,
        NULL, NULL, "Sample Layer", NULL  // a slice cannot be found again
    };
    const char *selected = member(note, "EnumCerealisationWrapper(selectedModifierType)");
    char name[32];
    int on = 0;
    int last = -1;
    int unknown = 0;

    for (int i = 0; i < NOTES_MODIFIER_COUNT; i++) {
        int written = snprintf(name, sizeof(name), "modifierActiveState%d", i);
        s61_assert(written > 0);
        s61_assert((size_t)written < sizeof(name));
        if (!true_at(member(note, name))) {
            continue;
        }
        on |= 1 << i;
        if (names[i] == NULL) {
            unknown = 1;
        } else if (selected == NULL) {
            if (i == 0) {
                last = i;
            }
        } else {
            size_t len = strlen(names[i]);
            if (*selected == '"' && strncmp(selected + 1, names[i], len) == 0 &&
                selected[1 + len] == '"') {
                last = i;
            }
        }
    }
    if (true_at(member(event, "muted"))) {
        put(t, "1,\n");
        return;
    }
    if (on == 0) {
        put(t, "0,\n");
        return;
    }
    if (unknown || last < 0 || !(on & (1 << 5)) != !(on & (1 << 6))) {  // pan and level together
        put(t, "2,\n");
        return;
    }
    put(t, "\"");
    for (int k = 0; k <= NOTES_MODIFIER_COUNT; k++) {
        int i = k == NOTES_MODIFIER_COUNT ? last : k;
        if ((on & (1 << i)) == 0 || k == last) {
            continue;
        }
        int written = snprintf(name, sizeof(name), "modifierValue%d", i);
        s61_assert(written > 0);
        s61_assert((size_t)written < sizeof(name));
        const char *value = member(note, name);
        put_number(t, i);
        put(t, "=");
        put_n(t, value != NULL ? value : "0",
              value != NULL ? strspn(value, "0123456789.eE+-") : 1U);
        put(t, ";");
    }
    put(t, "\",\n");
}

static void put_clip(Text *t, long long key, const char *clip) {
    s61_assert(t != NULL);
    s61_assert(key >= -1);

    static const char *const places[NOTES_PLACE_COUNT][2] = {
        {"from", "startPulses"},
        {"to", "endPulses"},
        {"loopFrom", "loopStartPulses"},
        {"loopTo", "loopEndPulses"},
    };
    const char *signature = item(member(member(clip, "timeSignatureList"), "timeSignatures"));
    const char *events = item(member(member(clip, "eventList"), "events"));
    int others = 0;

    put(t, "{key=");
    put_number(t, key);
    for (int i = 0; i < NOTES_PLACE_COUNT; i++) {
        put(t, ",");
        put(t, places[i][0]);
        put(t, "=");
        put_number(t, number_at(member(clip, places[i][1]), 0));
    }
    put(t, ",beats=");
    put_number(t, number_at(member(signature, "beatsPerBar"), 4));
    put(t, ",beat=");
    put_number(t, number_at(member(signature, "beatLength"), 960));
    put(t, ",\nnotes={");
    for (const char *e = events; e != NULL; e = next_item(e)) {
        const char *note = member(e, "note");
        if (note == NULL) {
            continue;
        }
        put_member(t, e, "time", 0);
        put_member(t, note, "note", 0);
        put_exact(t, member(note, "velocity"));
        put_member(t, note, "length", 1);
        put_member(t, note, "probability", 100);
        put_member(t, note, "ratchet", 1);
        put_modifiers(t, e, note);
    }
    put(t, "},\nautomation={");
    for (const char *e = events; e != NULL; e = next_item(e)) {
        const char *automation = member(e, "automation");
        if (automation == NULL) {
            others += member(e, "note") == NULL;
            continue;
        }
        put_member(t, e, "time", 0);
        put_member(t, e, "type", 0);
        put_member(t, automation, "note", 0);
        put_member(t, automation, "parameter", 0);
        put_exact(t, member(automation, "value"));
        put(t, true_at(member(e, "invented")) ? "1,\n" : "0,\n");
    }
    put(t, "},others=");
    put_number(t, others);
    put(t, "},\n");
}

static void put_played(Text *t, const char *map, int arrangement) {
    s61_assert(t != NULL);
    s61_assert(arrangement == 0 || arrangement == 1);

    static const char *const places[NOTES_PLACE_COUNT][2] = {
        {"from", "startPulses"},
        {"to", "endPulses"},
        {"loopFrom", "loopStartPulses"},
        {"loopTo", "loopEndPulses"},
    };
    for (const char *p = item(map); p != NULL; p = next_item(p)) {
        const char *clip = member(p, "value");
        int count = 0;
        put(t, arrangement ? "{row=0,sequence=" : "{row=");
        put_member(t, p, "key", -1);
        for (int i = 0; i < NOTES_PLACE_COUNT; i++) {
            put(t, places[i][0]);
            put(t, "=");
            put_member(t, clip, places[i][1], 0);
        }
        put(t, "notes={");
        const char *events = item(member(member(clip, "eventList"), "events"));
        for (const char *e = events; e != NULL; e = next_item(e)) {
            const char *note = member(e, "note");
            count++;
            if (note == NULL || true_at(member(e, "muted"))) {
                continue;
            }
            put_member(t, e, "time", 0);
            put_member(t, note, "note", 0);
            put_member(t, note, "length", 1);
        }
        put(t, "},count=");
        put_number(t, count);
        put(t, "},\n");
    }
}

static int notes_write_atomic(const char *path, const char *tmp_path, const Text *t) {
    s61_assert(path != NULL);
    s61_assert(tmp_path != NULL);
    s61_assert(t != NULL);

    if (t->failed) {
        return 0;
    }
    FILE *f = fopen(tmp_path, "w");
    if (f == NULL) {
        return 0;
    }
    int good = fwrite(t->data, 1, t->size, f) == t->size;
    if (fclose(f) != 0) {
        good = 0;
    }
    return good && rename(tmp_path, path) == 0;
}

static const char *notes_read_track_file(char **file_out) {
    s61_assert(file_out != NULL);
    s61_assert(*file_out == NULL);

    char *file = NULL;
    const char *data = NULL;
    // The MPC can still be writing the file when it says that it is done.
    struct stat before = {0};
    struct stat now;
    for (int tries = 0; tries < READ_TRIES && data == NULL; tries++) {
        if (tries > 0) {
            (void)usleep(READ_WAIT_US);
        }
        if (stat(TRACK_FILE, &now) != 0 || same_file(&before, &now)) {
            continue;
        }
        before = now;
        lib_free(file);
        file = read_file(TRACK_FILE);
        data = file != NULL ? strchr(file, '{') : NULL;
        if (data != NULL && behind(data) == NULL) {
            data = NULL;  // cut off
        }
    }
    (void)unlink(TRACK_FILE);
    *file_out = file;
    return data;
}

static void notes_put_program(Text *t, const char *program) {
    s61_assert(t != NULL);

    put(t, "return {type=");
    long long type = number_at(member(program, "type"), -1);
    put_number(t, type);
    if (type == 0) {
        const char *pads = member(member(program, "padNoteMap"), "noteForPad");
        put(t, ",pads={");
        for (int i = 0; i < NOTES_PAD_COUNT; i++) {
            char name[32];
            int written = snprintf(name, sizeof(name), "value%d", i);
            s61_assert(written > 0);
            s61_assert((size_t)written < sizeof(name));
            put_member(t, pads, name, -1);
        }
        put(t, "}");
    }
    put(t, ",\nnames={");
    const char *mapping = item(member(member(program, "customisable"), "mapping"));
    for (const char *p = mapping; p != NULL; p = next_item(p)) {
        char name[NAME];
        string_at(member(p, "name"), name, sizeof(name));
        long long number = number_at(member(p, "automationIndex"), -1);
        if (number < 0 || name[0] == '\0') {
            continue;
        }
        put_number(t, number);
        put(t, ",");
        put_quoted(t, name);
        put(t, ",");
    }
    put(t, "},\nclips={");
}

void notes_play(const char *track) {
    (void)unlink(PLAY_FILE);
    if (track == NULL) {
        return;
    }
    s61_assert(track != NULL);

    Text t = {0};
    long long type = number_at(member(member(track, "program"), "type"), -1);
    put(&t, type == 0 ? "return {drum=true,clips={\n" : "return {drum=false,clips={\n");
    put_played(&t, member(track, "arrangementClipMap"), 1);
    put_played(&t, member(track, "sharedClipMap"), 0);
    put(&t, "}}\n");
    s61_assert(t.failed || t.size > 0U);
    if (!notes_write_atomic(PLAY_FILE, PLAY_FILE ".new", &t)) {
        logf_("notes: cannot write what plays");
    }
    lib_free(t.data);
}

int notes_command(int row) {
    s61_assert(row >= 0);

    (void)unlink(NOTES_FILE);
    char *file = NULL;
    const char *root = notes_read_track_file(&file);
    const char *data = member(root, "data");
    const char *program = member(data, "program");

    Text t = {0};
    notes_put_program(&t, program);
    int found = 0;
    const char *map_name = row != 0 ? "sharedClipMap" : "arrangementClipMap";
    for (const char *p = item(member(data, map_name)); p != NULL; p = next_item(p)) {
        long long key = number_at(member(p, "key"), -1);
        const char *clip = member(p, "value");
        if (key < -1) {
            continue;
        }
        if (row != 0 && key != row) {
            continue;  // for the arrangement include all sequences, also empty ones
        }
        put_clip(&t, key, clip);
        found++;
    }
    put(&t, "}}\n");
    s61_assert(t.failed || t.size > 0U);

    int good = found > 0 && notes_write_atomic(NOTES_FILE, NOTES_FILE ".new", &t);
    if (!good) {
        logf_("notes: %s", file != NULL ? "no such clip in the file" : "no file");
    }
    lib_free(t.data);
    lib_free(file);
    return good ? NOTES_READ : NOTES_FAILED;
}
