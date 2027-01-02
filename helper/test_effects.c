// Tests effects.c on a PC with a folder that looks like an MPC's drives. Run helper/test.sh.
//
// effects.c calls syscall(SYS_gettid) to set its own thread's priority, with no __linux__ guard
// (unlike the same pattern in display.c). macOS's SDK marks syscall() deprecated, which the
// TigerStyle harness's -Werror turns into a build failure on macOS only; glibc raises no such
// warning. Silenced here, in the test file, rather than in effects.c, which is out of scope for
// this test registration.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#include "effects.c"
#pragma GCC diagnostic pop
#include "library.c"
#include <stdarg.h>
#include <poll.h>

static char shown[SLOT_COUNT][SLOT_SIZE];
void display_set(unsigned slot, const char *text, unsigned length) {
    if (slot >= SLOT_COUNT) abort();
    copy(shown[slot], SLOT_SIZE, text, length);
}
static int logged;
void logf_(const char *fmt, ...) { (void)fmt; logged++; }

static int expect(const char *name, int ok) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", name);
    return !ok;
}
static int is(int slot, const char *t) {
    if (strcmp(shown[slot], t) == 0) return 1;
    printf("      slot %d shows \"%s\" instead of \"%s\"\n", slot, shown[slot], t);
    return 0;
}

static void put_file(const char *path, const char *content, int packed) {
    char folder[PATH_MAX];
    copy(folder, sizeof folder, path, strlen(path));
    for (char *p = strchr(folder, '/'); p; p = strchr(p + 1, '/')) { *p = 0; mkdir(folder, 0700); *p = '/'; }
    void *f = gz_open(path, packed ? "wb" : "wbT");
    gz_write(f, content, (unsigned)strlen(content));
    gz_close(f);
}
static void preset(const char *folder, const char *file, const char *plugin, const char *state) {
    char path[PATH_MAX], text[2000];
    snprintf(path, sizeof path, "root/%s/Presets/%s.xpl", folder, file);
    snprintf(text, sizeof text, "<?xml version=\"1.0\"?>\n<pluginstate>\n  <version file=\"1\"/>\n  <PLUGIN %s\n          numInputs=\"2\"/>\n  <state>%s</state>\n</pluginstate>\n", plugin, state);
    put_file(path, text, 0);
}
#define ONE(index, name, uid, preset, on) "{\"index\": " index ", \"plugin\": {\"version\": 2, \"description\": {\"name\": \"" name "\", \"pluginFormatName\": \"MPC\", \"uid\": " uid \
    "}, \"state\": \"5.OLD\", \"programNumber\": 0, \"presetName\": \"" preset "\", \"presetEdited\": false}, \"enable\": " on "}"
#define FILE_OF(all) "ACVS\n3.11.0.12\nSerialisableInsertStripData\njson\nLinux\n{\"data\": {\"version\": 2, \"note\": \"a \\\"}] b\", \"inserts\": {\"insertsEnabled\": true, \"effects\": [" all "]}, \"more\": [1, {\"effects\": []}]}}"

// The MPC saves the effects anew for each N and G. Without a new file here, G gets the last one again.
static int send(char letter, int a, int b) {
    if (access(NOW, F_OK) == 0) {
        unlink("kept");
        if (link(NOW, "kept") != 0) return -1;
    } else if (letter == 'G' && link("kept", NOW) != 0 && errno != ENOENT) return -1;
    int answer = carry_out(letter, a, b);
    show_slots();
    if (list.open) show_list();
    return answer;
}
static int next_has(const char *part) {
    char *data = read_file(NEXT);
    int found = data && strstr(data, part) != NULL;
    if (!found) printf("      no \"%s\" in %s\n", part, data ? data : "nothing");
    lib_free(data);
    return found;
}
static int next_lacks(const char *part) {
    char *data = read_file(NEXT);
    int lacks = data && !strstr(data, part);
    lib_free(data);
    return lacks;
}
// next.xfx as the MPC would load it and save it again.
static void take_next(void) {
    char *data = read_file(NEXT);
    put_file(NOW, data, 1);
    lib_free(data);
    send('N', 0, 0);
}

static int layer = 9;                        // an oscillator on layer 1
static int layer_switches = 2;
int levels_drum_layer(int *switches) { *switches = layer_switches; return layer; }
static int mixer_shown, pad_seen;
int levels_pad_effects(void) { return pad_seen; }
int levels_effects_strips(char strips[METER_STRIPS][METER_STRIP_NAME]) {
    static const char strip_names[METER_STRIPS][METER_STRIP_NAME] = {"t12", "", "s1", "s2", "r1", "r2", "o1", "o10"};
    if (mixer_shown) memcpy(strips, strip_names, sizeof strip_names);
    return mixer_shown;
}

// What a file for the script says, with its texts readable.
static int file_is(const char *path, const char *expected) {
    char *data = read_file(path), text[1000];
    size_t n = 0;
    for (const char *p = data ? data : ""; *p && n < sizeof text - 1; p++) {
        if (*p == '\\') { text[n++] = (char)((p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0'); p += 3; }
        else text[n++] = *p;
    }
    text[n] = 0;
    lib_free(data);
    if (strcmp(text, expected) == 0) return 1;
    printf("      %s: %s\n", path, text);
    return 0;
}
static int pages_are(const char *expected) { return file_is(PAGES, expected); }

// Every answer goes out as the same CC, so no two may share a number.
static int answers_differ(void) {
    static const struct { int from, count; } all[] = {
        {EFFECTS_LOAD, 1}, {EFFECTS_SAVE, 1}, {EFFECTS_CLOSED, 1}, {EFFECTS_CHANGED, 1}, {EFFECTS_FAILED, 1}, {EFFECTS_OPENED, 1},
        {EFFECTS_UNREAD, 1}, {EFFECTS_PAGES, 1}, {EFFECTS_STRIPS, 1}, {EFFECTS_SOUND, 1}, {EFFECTS_SEQUENCES, 1}, {EFFECTS_SHOWN, 16},
        {EFFECTS_GROUP, 8}, {EFFECTS_LAYER, 17}, {EFFECTS_SWITCHES, 4}, {EFFECTS_PAD_SHOWN, 1}, {EFFECTS_PAD_DONE, 1},
        {EFFECTS_PAD_OTHER, 1}, {EFFECTS_PAD_TOLD, 1}, {EFFECTS_TICKS, 2}, {EFFECTS_ALL, 4}, {PLUGIN_TABS, 32}, {SAMPLES_FILE, 1}, {SAMPLES_LEFT, 1},
        {SAMPLES_NONE, 1}, {INSTRUMENTS_LOAD, 1}, {INSTRUMENTS_CLOSED, 1}, {INSTRUMENTS_OPENED, 1}, {INSTRUMENTS_FAILED, 1},
        {INSTRUMENTS_EFFECTS, 1}, {INSTRUMENTS_NO_EFFECTS, 1}, {INSTRUMENTS_WRITTEN, 1}, {INSTRUMENTS_TAB, 3}, {FOLDER_THERE, 1},
        {FOLDER_FAILED, 1}, {NOTES_READ, 1}, {NOTES_FAILED, 1}, {PROJECTS_THERE, 1}, {PROJECTS_FAILED, 1}};
    int used[128] = {0}, ok = 1;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        for (int n = all[i].from; n < all[i].from + all[i].count; n++)
            if (n < 1 || n > 127 || used[n]++) { printf("      answer %d is used twice\n", n); ok = 0; }
    return ok;
}

static int test_nvme_storage(void) {
    int bad = 0;
    preset("nvme/Synths/AIR - MPC - AIR NVMe Delay", "000-Init",
        "name=\"AIR NVMe Delay\" format=\"MPC\" manufacturer=\"AIR\" "
        "file=\"MPC:AIR NVMe Delay\" uid=\"61504E44\" isInstrument=\"0\"", "2.ND");
    preset("media/My Content/Synths/AIR - MPC - AIR Ext Filter", "000-Init",
        "name=\"AIR Ext Filter\" format=\"MPC\" manufacturer=\"AIR\" "
        "file=\"MPC:AIR Ext Filter\" uid=\"61504546\" isInstrument=\"0\"", "2.EF");
    put_file("root/nvme/VST2 Plugins/me - VST - NvmeVerb/plugin.json",
        "{\"name\": \"NvmeVerb\", \"manufacturer\": \"me\", "
        "\"kind\": \"effect\", \"uid\": \"AcNv\"}", 0);
    find_effects();
    bad += expect("nvme synths and plugins are discovered alongside media",
        find_effect("AIR NVMe Delay", 0x61504E44u) >= 0 &&
        find_effect("NvmeVerb", 0x41634E76u) >= 0 &&
        find_effect("AIR Ext Filter", 0x61504546u) >= 0 &&
        find_effect("AIR Reverb", 0x61465276u) >= 0);

    mkdir("root/nvme", 0700);
    mkdir("root/nvme/MPC Documents", 0700);
    mkdir("root/media/acvs-content", 0700);
    mkdir("root/media/acvs-content/MPC Documents", 0700);
    int saw_nvme = 0, saw_gen1 = 0;
    char path[PATH_MAX];
    for (int n = 0; n < RACKS_FOLDERS_MAX && racks_folder(n, path); n++) {
        if (strcmp(path, "root/nvme/MPC Documents/FX Racks") == 0) saw_nvme = 1;
        if (strcmp(path, "root/media/acvs-content/MPC Documents/FX Racks") == 0) saw_gen1 = 1;
    }
    bad += expect("racks_folder finds both nvme and gen1 acvs-content", saw_nvme && saw_gen1);

    const char *nvme_rack = "root/nvme/MPC Documents/FX Racks/" PAD_RACK;
    const char *gen1_rack = "root/media/acvs-content/MPC Documents/FX Racks/" PAD_RACK;
    const char *track = "ACVS\n3.11.0.12\nSerialisableTrackData\njson\nLinux\n"
        "{\"data\": {\"program\": {\"drum\": {\"instruments\": ["
        "{\"layersv\": [], \"mixable\": {\"sends\": [], \"inserts\": "
        "{\"insertsEnabled\": true, \"effects\": ["
        ONE("2", "AIR Reverb", "1631998582", "Room-Tight", "false")
        "]}}}]}}}}";
    put_file(TRACK, track, 1);
    int ok = send('D', 0, 0) == EFFECTS_SOUND && send('Z', 0, 0) == EFFECTS_PAD_SHOWN;
    send('K', 2, 1);
    ok = ok && send('G', 0, 0) == EFFECTS_LOAD &&
         access(nvme_rack, F_OK) == 0 && access(gen1_rack, F_OK) == 0;
    ok = ok && send('Z', -1, 0) == 0 &&
         access(nvme_rack, F_OK) != 0 && access(gen1_rack, F_OK) != 0;
    bad += expect("pad racks write to and clean up nvme alongside gen1", ok);

    send('X', 0, 0);
    if (system("rm -r root/nvme root/media") != 0) return bad + 1;
    find_effects();
    return bad;
}

int main(void) {
    char folder[] = "/tmp/s61effectsXXXXXX";
    int bad = 0;
    bad += expect("no two answers share a number", answers_differ());
    if (!mkdtemp(folder) || chdir(folder) != 0 || !load_zlib()) return 1;
    const char *synths = "usr/share/Akai/Content/Synths";
    char at[PATH_MAX];
#define SYNTH(name) (snprintf(at, sizeof at, "%s/%s", synths, name), at)
    preset(SYNTH("AIR - MPC - AIR Reverb"), "000-Init", "name=\"AIR Reverb\" format=\"MPC\" category=\"\" manufacturer=\"AIR &amp; Co\"\n          file=\"MPC:AIR Reverb\" uid=\"61465276\" isInstrument=\"0\"", "3.RV0");
    preset(at, "001-Room-Tight", "name=\"x\"", "3.RV1");
    preset(at, "002-Caf\xC3\xA9", "name=\"x\"", "3.RV2");
    preset(SYNTH("Akai - MPC - PEQ"), "000-Init", "name=\"PEQ 4-Band\" format=\"MPC\" manufacturer=\"Akai\" file=\"PEQ 4-Band\" uid=\"41435666\" isInstrument=\"0\"", "2.PQ");
    preset(SYNTH("AIR - MPC - AIR Compressor"), "000-Init", "name=\"AIR Compressor\" format=\"MPC\" manufacturer=\"AIR\" file=\"MPC:AIR Compressor\" uid=\"61464370\" isInstrument=\"1\"", "2.CP");
    preset(SYNTH("AIR - MPC - TubeSynth"), "000-Init", "name=\"TubeSynth\" format=\"MPC\" manufacturer=\"AIR\" file=\"MPC:TubeSynth\" uid=\"1\" isInstrument=\"1\"", "2.TS");
    mkdir("root/usr/share/Akai/Content/Synths/Generic", 0700);
#define ADDED(name) (snprintf(at, sizeof at, "media/acvs-synths/Synths/%s", name), at)
    preset(ADDED("AIR - MPC - AIR Reverb Pro"), "000-Init", "name=\"AIR Reverb Pro\" format=\"MPC\" manufacturer=\"AIR\" file=\"MPC:AIR Reverb Pro\" uid=\"61505276\" isInstrument=\"0\"", "2.RP");
    preset(ADDED("AIR - MPC - AIR New EQ"), "000-Init", "name=\"AIR New EQ\" format=\"MPC\" manufacturer=\"AIR\" file=\"MPC:AIR New EQ\" uid=\"61505277\" isInstrument=\"0\"", "2.EQ");
    put_file("root/media/My Card/VST2 Plugins/me - VST - Wob/plugin.json", "{\n  \"name\": \"Wob \\\"X\\\"\", \"manufacturer\": \"me\", \"kind\": \"effect\", \"uid\": \"AcWb\"\n}", 0);
    put_file("root/storage/VST2 Plugins/me - VST - Wob/plugin.json", "{\"name\": \"Wob \\\"X\\\"\", \"manufacturer\": \"me\", \"kind\": \"effect\", \"uid\": \"AcWb\"}", 0);
    put_file("root/storage/VST2 Plugins/me - VST - Keys/plugin.json", "{\"name\": \"Keys\", \"manufacturer\": \"me\", \"kind\": \"instrument\", \"uid\": \"AcKy\"}", 0);
    put_file("root/storage/VST2 Plugins/broken/plugin.json", "{\"name\": \"Broken", 0);
    put_file("root/usr/share/Akai/SME0/FX Racks/001-Drums/Buss.xfx", FILE_OF(ONE("0", "AIR Compressor", "1", "Init", "true") "," ONE("2", "AIR Reverb", "2", "Init", "true")), 1);
    put_file("root/usr/share/Akai/SME0/FX Racks/001-Drums/Old.xfx", "<?xml version=\"1.0\"?><MPCVObject/>", 0);
    put_file("root/usr/share/Akai/SME0/FX Racks/002-Voice/Air.xfx", FILE_OF(""), 1);
    mkdir(EFFECTS_FOLDER, 0700);
    list.folder = -1;
    send('X', 0, 0);

    // What a track has.
#define REVERB ONE("2", "AIR Reverb", "1631998582", "Room-Tight", "false")
#define UNKNOWN ONE("0", "Mystery", "77", "Mine", "true")
    put_file(NOW, FILE_OF(UNKNOWN ",\n " REVERB), 1);
    bad += expect("reading tells which slots are used", send('N', 0, 0) == EFFECTS_SHOWN + 1 + 4 && access(NOW, F_OK) != 0);
    bad += expect("the slots show their effects", is(S_FX_NAME, "Mystery") & is(S_FX_NAME + 1, "") & is(S_FX_NAME + 2, "AIR Reverb") & is(S_FX_NAME + 3, ""));
    bad += expect("a known preset shows with its neighbors", is(S_FX_PRESET + 6, "Init") & is(S_FX_PRESET + 7, "Room-Tight") & is(S_FX_PRESET + 8, "Caf\xE9") & is(S_FX_NUMBER + 2, "001") & is(S_FX_COUNT + 2, "3"));
    bad += expect("an unknown effect shows its preset's name", is(S_FX_PRESET + 1, "Mine") & is(S_FX_COUNT, "") & is(S_FX_NUMBER, ""));

    put_file("fx/keep.xfx", FILE_OF(REVERB), 1);
    int keeps = send('E', 0, 0) == INSTRUMENTS_EFFECTS;
    put_file("fx/keep.xfx", FILE_OF(""), 1);
    keeps = keeps && send('E', 0, 0) == INSTRUMENTS_NO_EFFECTS;
    unlink("fx/keep.xfx");
    bad += expect("effects to keep before a keygroup loads", keeps && send('E', 0, 0) == INSTRUMENTS_FAILED);

    // Knobs.
    send('K', 2, 5);
    bad += expect("a knob stops at the last preset", is(S_FX_NUMBER + 2, "002") & is(S_FX_PRESET + 8, ""));
    send('K', 0, 1);
    bad += expect("a preset is changed", send('G', 0, 0) == EFFECTS_LOAD);
    bad += expect("with its settings and its name", next_has("\"state\": \"3.RV2\"") & next_has("Caf\xC3\xA9") & next_has("AIR & Co") & next_has("\"uid\": 1631998582"));
    bad += expect("still switched off, the rest as it was", next_has("\"enable\": false") & next_has(UNKNOWN) & next_has("\"note\": \"a \\\"}] b\"") & next_has("\"more\": [1, {\"effects\": []}]}}"));
    take_next();
    bad += expect("and shows after it is read again", is(S_FX_NUMBER + 2, "002"));
    send('K', 2, -1);
    send('K', 2, 1);
    bad += expect("a knob turned back changes nothing", send('G', 0, 0) == EFFECTS_CHANGED);
    send('K', 2, -1);
    put_file(NOW, FILE_OF(ONE("2", "PEQ 4-Band", "1094932070", "Init", "true")), 1);
    bad += expect("nor does one whose effect has gone", send('G', 0, 0) == EFFECTS_CHANGED);
    put_file(NOW, FILE_OF(ONE("2", "PEQ 4-Band", "1094932070", "Init", "true")), 1);
    send('N', 0, 0);
    bad += expect("the new effect shows", is(S_FX_NAME + 2, "PEQ 4-Band") & is(S_FX_NAME, ""));

    // The list.
    send('O', 2, 0);
    bad += expect("the list opens on the slot's effect", is(S_FX_GROUP, "2") & is(S_FX_LIST, "None") & is(S_FX_LIST + 2, "PEQ 4-Band") & is(S_FX_ROW, "2") & is(S_FX_LIST_SLOT, "3") & is(S_FX_KIND, "presets") & is(S_FX_ITEM, "Init"));
    send('F', 0, 0);
    bad += expect("another type", is(S_FX_LIST + 1, "AIR Reverb") & is(S_FX_NOTE, "3 PRESETS"));
    bad += expect("an effect that came later is among its kind", is(S_FX_LIST + 2, "AIR Reverb Pro") & is(S_FX_LIST + 3, ""));
    send('F', 2, 0);
    bad += expect("also one that nobody has told us of", is(S_FX_LIST + 1, "AIR New EQ") & is(S_FX_LIST + 2, "PEQ 4-Band") & is(S_FX_LIST + 3, ""));
    send('F', 1, 0);
    bad += expect("a preset that calls itself an instrument does not hide its effect", is(S_FX_LIST + 1, "AIR Compressor"));
    send('F', 6, 0);
    bad += expect("effects of the user's own, each once, no instruments", is(S_FX_LIST + 1, "Wob \"X\"") & is(S_FX_LIST + 2, ""));
    send('R', 0, 0);
    bad += expect("without presets there is nothing to go into", is(S_FX_SIDE, "0"));
    bad += expect("choosing asks for the newest file", send('P', 0, 0) == EFFECTS_SAVE);
    bad += expect("then the effect is there", send('G', 1, 0) == EFFECTS_LOAD && next_has("\"name\": \"Wob \\\"X\\\"\"") && next_has("\"VST:Wob") && next_has("\"uid\": 1097029474") && next_has("\"state\": \"\"") && next_lacks("PEQ"));
    send('C', 0, 0);
    take_next();
    bad += expect("and shows", is(S_FX_NAME + 2, "Wob \"X\""));
    send('O', 3, 0);
    send('F', 0, 0);
    send('R', 0, 0);
    send('T', 1, 0);
    bad += expect("a preset is marked", is(S_FX_SIDE, "1") & is(S_FX_PICK, "1"));
    send('P', 0, 0);
    bad += expect("and loaded into an empty slot, with its number", next_lacks("\"programNumber\": 1") && send('G', 1, 0) == EFFECTS_LOAD && next_has("\"index\": 3") && next_has("3.RV1") && next_has("\"programNumber\": 1") && next_has("Wob"));
    take_next();
    send('O', 2, 0);
    send('T', -20, 0);
    bad += expect("\"None\" says so", is(S_FX_ROW, "0") & is(S_FX_KIND, "none"));
    send('P', 0, 0);
    bad += expect("and empties the slot", send('G', 1, 0) == EFFECTS_LOAD && next_lacks("Wob") && next_has("AIR Reverb"));
    take_next();
    send('O', 3, 0);
    send('P', 0, 0);
    send('T', -20, 0);
    bad += expect("back leaves the list", send('L', 0, 0) == EFFECTS_CLOSED);
    send('K', 3, 1);
    send('P', 0, 0);
    send('C', 0, 0);
    bad += expect("a choice that was dropped is not made later", send('G', 1, 0) == EFFECTS_FAILED && send('G', 0, 0) == EFFECTS_LOAD && next_has("3.RV2") && next_has("\"index\": 3"));

    // Presets of the user's own effects: two with the same name, and a name as JSON may spell it.
    put_file("root/storage/VST2 Plugins/me - VST - Dub/plugin.json", "{\"name\": \"D\\u00fcb\", \"manufacturer\": \"me\", \"kind\": \"effect\", \"uid\": \"AcDb\"}", 0);
    preset("storage/VST2 Plugins/me - VST - Dub", "Bank1/Default", "name=\"D\xC3\xBC" "b\" format=\"VST\" manufacturer=\"me\" file=\"x\" uid=\"41634462\" isInstrument=\"0\"", "1.A");
    preset("storage/VST2 Plugins/me - VST - Dub", "Bank2/Default", "name=\"x\"", "1.B");
    preset("storage/VST2 Plugins/me - VST - Dub", "Bank3/Wet \xE2\x80\x93 Dry", "name=\"x\"", "1.C");
    put_file(NOW, FILE_OF(ONE("1", "D\\u00fcb", "1097024610", "Default", "true")), 1);
    send('O', 1, 0);
    send('N', 0, 0);
    bad += expect("a name spelled as \\u00fc is known", is(S_FX_NAME + 1, "D\xFC" "b") & is(S_FX_NUMBER + 1, "000"));
    send('K', 1, 1);
    bad += expect("the second preset of a name", send('G', 0, 0) == EFFECTS_LOAD && next_has("1.B"));
    take_next();
    bad += expect("stays the second one", is(S_FX_NUMBER + 1, "001"));

    put_file(NOW, FILE_OF(ONE("1", "D\\u00fcb", "1097024610", "Wet \\u2013 Dry", "true")), 1);
    send('N', 0, 0);
    bad += expect("a name with a longer character is known too", is(S_FX_NUMBER + 1, "002") & is(S_FX_PRESET + 4, "Wet ? Dry"));

    // A drive goes while a knob waits.
    send('K', 1, -1);
    if (system("rm -r 'root/storage/VST2 Plugins/me - VST - Dub'") != 0) return 1;
    send('I', 0, 0);                         // the list of instruments reads the plugins again, too
    bad += expect("the list of instruments notices that a drive has gone", is(S_FX_COUNT + 1, "") & is(S_FX_NUMBER + 1, ""));
    send('C', 0, 0);
    send('O', 1, 0);
    bad += expect("without its drive an effect has no presets", is(S_FX_COUNT + 1, "") & is(S_FX_NUMBER + 1, "") && send('G', 0, 0) == EFFECTS_CHANGED);
    if (system("rm -r root/storage/VST2* root/media") != 0) return 1;
    send('O', 1, 0);
    send('F', 6, 0);
    bad += expect("without effects of the user's own there is nothing to choose", is(S_FX_KIND, "empty") & is(S_FX_LIST, "") & is(S_FX_ROW, "-1") && send('P', 0, 0) == EFFECTS_OPENED);

    // Racks.
    send('F', 7, 0);
    bad += expect("folders of racks", is(S_FX_LIST, "Drums") & is(S_FX_LIST + 1, "Voice") & is(S_FX_KIND, "folder") & is(S_FX_ROW, "0"));
    bad += expect("push opens one", send('P', 0, 0) == EFFECTS_OPENED && is(S_FX_LIST, "Buss") && is(S_FX_KIND, "rack") && is(S_FX_ITEM, "AIR Compressor") && is(S_FX_ITEM + 1, "") && is(S_FX_ITEM + 2, "AIR Reverb") && is(S_FX_NOTE, "Drums"));
    bad += expect("a rack is loaded whole", send('P', 0, 0) == EFFECTS_LOAD && next_has("AIR Compressor"));
    send('T', 9, 0);
    bad += expect("one in an old form shows no effects but loads", is(S_FX_LIST + 1, "Old") && is(S_FX_ROW, "1") && is(S_FX_ITEM, "") && send('P', 0, 0) == EFFECTS_LOAD && next_has("<MPCVObject/>"));
    bad += expect("back goes to the folders", send('L', 0, 0) == 0 && is(S_FX_LIST, "Drums") && send('L', 0, 0) == EFFECTS_CLOSED);

    // Files that are not what they should be.
    static const char *const broken[] = {"", "ACVS\n", "ACVS\n\n{", "ACVS\n\n{\"data\": {\"inserts\": {\"effects\": [{\"index\": 0, \"plugin\": {\"desc", "ACVS\n\n{\"data\": {\"inserts\": {\"effects\": 5}}}",
        "ACVS\n\n{\"data\": [\"\\", "ACVS\n\n{\"data\": {\"inserts\": {\"effects\": [{\"index\": 9}, {\"index\": -1}, {}, 7]}}}"};
    int fine = 1;
    for (size_t i = 0; i < sizeof broken / sizeof broken[0]; i++) {
        put_file(NOW, broken[i], (int)i % 2);
        int read = send('N', 0, 0);
        fine = fine && read == EFFECTS_UNREAD;
        for (int k = 0; k < SLOTS; k++) fine = fine && is(S_FX_NAME + k, " ");
        send('O', 0, 0);
        send('F', 0, 0);
        send('P', 0, 0);
        fine = fine && send('G', 1, 0) == EFFECTS_FAILED && send('G', 0, 0) == EFFECTS_FAILED;
    }
    unlink("kept");
    bad += expect("broken files and missing ones are told and not changed", fine && send('N', 0, 0) == EFFECTS_UNREAD && is(S_FX_NAME, " ") && send('G', 0, 0) == EFFECTS_FAILED);
    // Every beginning of a real file.
    char *good = lib_strdup(FILE_OF(UNKNOWN "," REVERB));
    Chain c;
    for (size_t n = strlen(good); n > 0; n--) {
        char *part = lib_strndup(good, n - 1);
        fine = fine && !find_chain(part, &c);
        lib_free(part);
    }
    lib_free(good);
    srand(1);
    for (int i = 0; i < 4000; i++) {
        static const char letters[] = "XNKKKOOTTTTTFFRRLLPPGC";
        if (i % 50 == 0) put_file(NOW, i % 100 ? FILE_OF(UNKNOWN "," REVERB) : FILE_OF(""), 1);
        send(letters[(size_t)rand() % (sizeof letters - 1)], rand() % 12 - 3, rand() % 12 - 6);
    }
    bad += expect("any order of commands", fine);

    // Settings in the usual base 64, turned into the MPC's own. The same bytes twice: see the SDK's presets.py.
    static const char *const same[][2] = {
        {"AQ==", "1.A."},
        {"/wA=", "2.+C."},
        {"YWJj", "3.gI1X"},
        {"AAcOF\n RwjKjE4P0ZNVFtiaXB3foWMk5qhqK+2vcTL0tng5+71", "36..bfCUvwHpDCN+XTSTskXoA2c9UHiSpYnn9ps8R7xRmM3m6d8"},
        {"AAAAAAA=", "5........"},
        {"Q2NuS/+A", "6.CMlaK8Of"}};
    int alike = 1;
    for (size_t i = 0; i < sizeof same / sizeof same[0]; i++) {
        Text t = {0};
        char xml[400];
        snprintf(xml, sizeof xml, "<a><state64>%s</state64></a>", same[i][0]);
        alike = alike && put_state(&t, xml) && t.data && strcmp(t.data, same[i][1]) == 0;
        lib_free(t.data);
    }
    Text none = {0};
    alike = alike && !put_state(&none, "<state64>AB?D</state64>") && !put_state(&none, "<state>3.\n</state>") && !put_state(&none, "<a/>");
    bad += expect("settings in base 64", alike);

    // The pages of a plugin.
#define PAGE(name, button, place) "{\"version\": 3, \"tabName\": \"" name "\", \"fnKeyIndex\": " button ", \"fnKeySubIndex\": " place ", \"qlinkBoundsData\": [\"1 2 3 4\"]}"
    put_file("root/usr/share/Akai/Content/Synths/AIR - MPC - AIR Reverb/Plugin Skins/TUI.json",
        "{\"pageData\": {\"componentDefinitions\": {\"tabs\": [1]}, \"info\": {\"type\": \"CompleteDescription\"}, \"tabs\": [" PAGE("ROOM", "0", "0") ",\n" PAGE("A \\\"B\\\"", "0", "1") "," PAGE("MIX", "3", "0") "]}}", 0);
    put_file("root/usr/share/Akai/Content/Synths/AIR - MPC - TubeSynth/Plugin Skins/TUI.json",
        "{\"pageData\": {\"info\": {\"type\": \"PartialDescription\"}, \"tabs\": [" PAGE("X", "0", "0") "]}}", 0);
    put_file(NOW, FILE_OF(UNKNOWN "," REVERB), 1);
    send('N', 0, 0);
    bad += expect("the pages of an effect", send('V', 2, 0) == EFFECTS_PAGES &&
        pages_are("return { name = \"AIR Reverb\", pages = { { \"ROOM\", 0, 0 }, { \"A \"B\"\", 0, 1 }, { \"MIX\", 3, 0 }, } }, 2\n"));
    bad += expect("an unknown effect and an empty slot have none", send('V', 0, 0) == EFFECTS_PAGES && pages_are("return { name = \"Mystery\", pages = { } }, 0\n") &&
        send('V', 1, 0) == EFFECTS_PAGES && pages_are("return { name = \"\", pages = { } }, 1\n") && send('V', 5, 0) == 0 && send('V', -1, 0) == 0);
#define TRACK_OF(name) "ACVS\n3.11.0.12\nSerialisableTrackData\njson\nLinux\n{\n \"data\": {\"program\": {\"mixable\": {\"plugin\": 1}, \"plugin\": {\"version\": 2, \"plugin\": {\"description\": {\"name\": \"" name "\", \"uid\": 1}}}}}}"
    put_file(TRACK, TRACK_OF("TubeSynth"), 1);
    bad += expect("the instrument of a track", send('V', 4, 0) == EFFECTS_PAGES && pages_are("return { name = \"TubeSynth\", pages = { } }, 4\n") && access(TRACK, F_OK) != 0);
    put_file(TRACK, "ACVS\nx\n{\"data\": {\"program\"", 1);
    bad += expect("a track file that ends too early", send('V', 4, 0) == EFFECTS_PAGES && pages_are("return { name = \"\", pages = { } }, 4\n"));

    // The sound of a drum track: pad 1 has a sample and a changed point, pad 2 nothing, pad 3 an oscillator.
#define VALUE(name, value) "\"" name "\": {\"value0\": " value "}"
#define PART(sample, on, osc, points) "{\"layersv\": [{\"sampleName\": \"" sample "\", \"oscillatorMode\": " on ", \"OscillatorType\": \"" osc "\", " \
    "\"sliceIndex\": 129, \"sliceInfo\": {\"Start\": 20, \"End\": 70000, \"LoopStart\": 30, \"LoopMode\": 3, \"TailLength\": 0.5, \"NumLoopRepeats\": 2}, \"direction\": 1, \"coarseTune\": -12, \"fineTune\": 5}, {\"sampleName\": \"\"}], \"loopLock\": true, \"triggerMode\": 2, " \
    "\"noteCounters\": {\"value1\": 9}, \"synthSection\": {\"rampData\": {\"value0\": 0.5}, \"lfoData\": {\"value1\": {\"lfoDelay\": 0.25, \"lfoDelaySync\": 3, \"lfoWaveformType\": 5, \"lfoReset\": true}}, \"ampEnvelope\": {" VALUE("AttackCurve", "0.5") ", " VALUE("DecayCurve", "0.25") "}}, \"modLinks\": [" points "]}"
#define POINT(source, amount, on) "{\"link.source\": " source ", \"link.target\": 0, \"link.min\": 0.0, \"link.max\": 1.0, \"link.amount\": " amount ", \"link.bipolar\": " on "}"
    put_file(TRACK, "ACVS\nx\n{\"data\": {\"program\": {\"drum\": {\"instruments\": [" PART("A \\\"b\\\"", "false", "Sine", POINT("0", "1.0", "false") "," POINT("11", "-0.5", "true")) ",\n"
        PART("", "false", "Sine", POINT("0", "1.0", "false")) "," PART("", "true", "Sine", "") "]}}}}", 1);
#define KEPT "kept = { 0.5, 0, 2, 9, 0, 0, 0, 0, 0, 1, 0.25, 3, 0, 0, 1, 5, 0.5, 0, 1 }, "
#define LAYER(names) ", layer = { [1] = { name = " names ", slice = 129, first = 20, last = 70000, loop = 30, mode = 3, reverse = 1, semi = -12, fine = 5, tail = true }, }, "
#define REST "0.375, 0.375, 0.375, 0.375, 0.375, 0.375, 0.375, 0.375, 0.375, "
    int sounds = send('D', 0, 0) == EFFECTS_SOUND && file_is(SOUND, "return { ok = true, legacy = false,\n[0] = { points = { [2] = { 11, -0.5, 0, 1, 0, 1, 0, 1, 0, 1, }, }, layers = 1, layerPlay = 0, samplePlay = 2, poly = 0, muteGroup = 0, name = \"A \"b\"\"" LAYER("\"A \"b\"\"") KEPT "curves = { 0.5, 0.25, 0.375, " REST "} },\n"
        "[2] = { points = { }, layers = 1, layerPlay = 0, samplePlay = 2, poly = 0, muteGroup = 0, name = \"Sine\"" LAYER("\"\", osc = \"Sine\"") KEPT "curves = { 0.5, 0.25, 0.375, " REST "} },\n}\n");
    bad += expect("the pads of a drum track and their points of the Mod Matrix", sounds);
    put_file(TRACK, "ACVS\nx\n{\"data\": {\"program\": {\"drum\": {\"instruments\": [" PART("", "false", "Sine", "") "]}, \"keygroup\": {\"modlinksData\": {\"value0\": "
        POINT("0", "1.0", "false") ", \"value1\": " POINT("23", "0.25", "true") "}, \"legacyMode\": true}}}}", 1);
    bad += expect("a keygroup track has one Mod Matrix", send('D', 0, 0) == EFFECTS_SOUND &&
        file_is(SOUND, "return { ok = true, legacy = true,\npoints = { [2] = { 23, 0.25, 0, 1, 0, 1, 0, 1, 0, 1, }, },\n}\n"));
#define KEYS_LAYER(names, tail, root) ", low = 36, high = 40, layer = { [1] = { name = " names ", slice = 129, first = 20, last = 70000, loop = 30, mode = 3, reverse = 1, semi = -12, fine = 5, tail = " tail ", root = " root " }, }, "
#define KEYGROUP(sample, more) "{\"lowNote\": 36, \"highNote\": 40, \"triggerMode\": 2, \"layersv\": [{\"sampleName\": \"" sample "\", \"sliceIndex\": 129, \"sliceInfo\": {\"Start\": 20, " \
    "\"End\": 70000, \"LoopStart\": 30, \"LoopMode\": 3" more ", \"direction\": 1, \"coarseTune\": -12, \"fineTune\": 5}]}"
    int keys = 1;
    for (int old = 0; old < 2; old++) {      // both kinds, with the loop's crossfade off, on, and as the MPC writes none
        put_file(TRACK, old ? "ACVS\nx\n{\"data\": {\"program\": {\"drum\": {\"instruments\": [" KEYGROUP("A", ", \"LoopCrossfadeLength\": -1}, \"rootNote\": 61") "," KEYGROUP("B", ", \"LoopCrossfadeLength\": 9}") "]}, \"keygroup\": {\"legacyMode\": true}}}}"
                               : "ACVS\nx\n{\"data\": {\"program\": {\"drum\": {\"instruments\": [" KEYGROUP("A", ", \"LoopCrossfadeLength\": 0}, \"rootNote\": 61") "," KEYGROUP("B", ", \"LoopCrossfadeLength\": 9}") "]}, \"keygroup\": {\"legacyMode\": false}}}}", 1);
        keys = keys && send('D', 0, 0) == EFFECTS_SOUND;
        char *told = read_file(SOUND);
        keys = keys && told && strstr(told, KEYS_LAYER("\"\\065\"", "false", "61")) && strstr(told, KEYS_LAYER("\"\\066\"", "true", "0"));
        lib_free(told);
    }
    bad += expect("the samples of keygroups, with their keys", keys);
    put_file(TRACK, "ACVS\nx\n{\"data\": {\"program\": {\"drum\": {\"instruments\": [" PART("A", "false", "Sine", "") "]}, \"keygroup\": {\"legacyMode\": false, "
        "\"synthSection\": {\"ampEnvelope\": {" VALUE("AttackCurve", "0.75") "}}}}}}", 1);
#define KEYGROUP_LAYER ", layer = { [1] = { name = \"A\", slice = 129, first = 20, last = 70000, loop = 30, mode = 3, reverse = 1, semi = -12, fine = 5, tail = true, root = 0 }, }, "
    bad += expect("the envelopes that all keygroups share", send('D', 0, 0) == EFFECTS_SOUND && file_is(SOUND, "return { ok = true, legacy = false,\n"
        "[0] = { points = { }, layers = 1, layerPlay = 0, samplePlay = 2, poly = 0, muteGroup = 0, name = \"A\", low = 0, high = 127" KEYGROUP_LAYER KEPT "curves = { 0.75, 0.375, 0.375, " REST "} },\n}\n"));
    put_file(TRACK, TRACK_OF("TubeSynth"), 1);
    bad += expect("a track with no pads", send('D', 0, 0) == EFFECTS_SOUND && file_is(SOUND, "return { ok = false, legacy = false,\n}\n") && access(TRACK, F_OK) != 0);

    // The effects of a pad: pad 1 has none, pad 2 two, and those of pad 3 are off as a whole.
#define PAD(on, all) "{\"layersv\": [], \"mixable\": {\"sends\": [], \"inserts\": {\"insertsEnabled\": " on ", \"effects\": [" all "]}}}"
#define PAD_FILE "root/storage/MPC Documents/FX Racks/0 S61 pad.xfx"
    const char *pads_track = "ACVS\n3.11.0.12\nSerialisableTrackData\njson\nLinux\n{\n \"data\": {\"program\": {\"drum\": {\"instruments\": [" PAD("true", "") ", "
        PAD("true", UNKNOWN ",\n" REVERB) "," PAD("false", "") "]}}}}";
    mkdir("root/storage/MPC Documents", 0700);
    put_file(TRACK, pads_track, 1);
    bad += expect("which slots of a pad are used and on", send('D', 0, 0) == EFFECTS_SOUND &&
        file_is(SOUND, "return { ok = true, legacy = false,\ninserts = { [1] = { 5, 1, true }, [2] = { 0, 0, false }, },\n}\n"));
    bad += expect("a pad's effects show in place of the track's", send('Z', 1, 0) == EFFECTS_PAD_SHOWN && is(S_FX_NAME, "Mystery") & is(S_FX_NAME + 1, "") & is(S_FX_NAME + 2, "AIR Reverb") & is(S_FX_NUMBER + 2, "001"));
    bad += expect("and of one without any", send('Z', 0, 0) == EFFECTS_PAD_SHOWN && is(S_FX_NAME, "") & is(S_FX_NAME + 2, "") && send('Z', 0, 2) == 0);
    send('Z', 1, 0);
    send('O', 1, 0);
    send('F', 0, 0);
    send('T', -9, 0);
    send('T', 1, 0);
    bad += expect("choosing an effect for it saves it first", is(S_FX_LIST_SLOT, "2 A02") && send('P', 0, 0) == EFFECTS_SAVE);
    unlink(NEXT);
    int packs = send('G', 1, 0) == EFFECTS_LOAD && access(NEXT, F_OK) != 0;
    char *rack = read_file(PAD_FILE);
    bad += expect("a rack among the user's has the change and the rest as it was", packs && rack && strstr(rack, "ACVS\n3.11.0.12\nSerialisableInsertStripData\njson\nLinux\n{\"data\": ") == rack &&
        strstr(rack, UNKNOWN) && strstr(rack, REVERB) && strstr(rack, "{\"index\": 1, ") && strstr(rack, "\"state\": \"3.RV0\""));
    lib_free(rack);
    put_file("root/storage/MPC Documents/FX Racks/- Mine.xfx", "x", 0);
    put_file("root/storage/MPC Documents/FX Racks/0 A/x.xfx", "x", 0);
    put_file("root/storage/MPC Documents/FX Racks/00.xfx", "x", 0);
    put_file("root/storage/MPC Documents/FX Racks/! note.txt", "x", 0);
    pad_seen = PAD_WINDOW + 1;
    bad += expect("where the MPC lists it", send('z', 0, 0) == EFFECTS_PAD_TOLD && file_is(INSERTS, "return { page = false, on = 0, all = false, window = true, named = true, before = 2, total = 4 }\n"));
    pad_seen = PAD_PAGE + PAD_ALL + 5;
    bad += expect("which of them the MPC's screen shows as on", send('z', 0, 0) == EFFECTS_PAD_TOLD && file_is(INSERTS, "return { page = true, on = 5, all = true, window = false, named = false, before = 0, total = 0 }\n"));
    pad_seen = PAD_EDIT + PAD_EVERY;
    bad += expect("that the MPC edits all keygroups", send('z', 0, 0) == EFFECTS_PAD_TOLD && file_is(INSERTS, "return { every = true, page = false, on = 0, all = false, window = false, named = false, before = 0, total = 0 }\n"));
    pad_seen = PAD_MIXER + 6;
    bad += expect("the column of a keygroup in the Pad Mixer", send('z', 0, 0) == EFFECTS_PAD_TOLD && file_is(INSERTS, "return { column = 6, page = false, on = 0, all = false, window = false, named = false, before = 0, total = 0 }\n"));
    pad_seen = 0;
    bad += expect("or that it shows something else", send('z', 0, 0) == EFFECTS_PAD_TOLD && file_is(INSERTS, "return { page = false, on = 0, all = false, window = false, named = false, before = 0, total = 0 }\n"));
    put_file(TRACK, pads_track, 1);
    bad += expect("the rack goes once the MPC has loaded it, and the user's stay", send('D', 0, 0) == EFFECTS_SOUND && access(PAD_FILE, F_OK) != 0 && access("root/storage/MPC Documents/FX Racks/00.xfx", F_OK) == 0);
    bad += expect("the pad has not got what was chosen", send('Z', 1, 0) == EFFECTS_PAD_OTHER && send('Z', 1, 0) == EFFECTS_PAD_SHOWN);
    send('K', 2, 1);
    packs = send('G', 0, 0) == EFFECTS_LOAD && access(PAD_FILE, F_OK) == 0;
    put_file(TRACK, pads_track, 1);
    send('D', 0, 0);
    bad += expect("a knob's preset, and the pad has its effects", packs && send('Z', 1, 0) == EFFECTS_PAD_DONE);
    send('C', 0, 0);
    send('O', 0, 0);
    send('F', 7, 0);
    send('R', 0, 0);
    packs = send('P', 0, 0) == EFFECTS_LOAD && access(PAD_FILE, F_OK) == 0 && access(NEXT, F_OK) != 0;
    bad += expect("a rack for the pad, and none if it is given up", packs && send('Z', -1, 0) == 0 && access(PAD_FILE, F_OK) != 0);
    send('C', 0, 0);
    put_file(TRACK, "ACVS\n3.11.0.12\nSerialisableTrackData\njson\nLinux\n{\n \"data\": {\"program\": {\"drum\": {\"instruments\": [" PAD("true", "") ", "
        PAD("true", UNKNOWN ",\n" REVERB) "]}, \"keygroup\": {\"legacyMode\": false}}}}", 1);
    send('D', 0, 0);
    send('Z', 1, 0);
    send('O', 2, 0);
    bad += expect("the list names the keygroup that it is for", is(S_FX_LIST_SLOT, "3 KG 2") & is(S_FX_NAME + 2, "AIR Reverb"));
    send('C', 0, 0);
    put_file(NOW, FILE_OF(REVERB), 1);
    bad += expect("the track's effects are back with N", send('N', 0, 0) == EFFECTS_SHOWN + 4 && is(S_FX_NAME, "") & is(S_FX_NAME + 2, "AIR Reverb"));
    send('K', 2, 1);
    bad += expect("and a change goes to the track", send('G', 0, 0) == EFFECTS_LOAD && access(NEXT, F_OK) == 0 && access(PAD_FILE, F_OK) != 0);
    put_file(TRACK, "ACVS\nx\n{\"data\"", 1);
    send('D', 0, 0);
    bad += expect("nothing is known of a pad after a file that ends too early", send('Z', 1, 0) == EFFECTS_PAD_SHOWN && is(S_FX_NAME, " ") && send('G', 0, 0) == EFFECTS_FAILED);
    send('X', 0, 0);

    int tells = 1;
    for (mixer_shown = 0; mixer_shown < 2; mixer_shown++) {
        tells = tells && send('U', 0, 0) == EFFECTS_STRIPS;
        char *strips = read_file(STRIPS);
        tells = tells && strips && strcmp(strips, mixer_shown ? "return { \"t12\", \"\", \"s1\", \"s2\", \"r1\", \"r2\", \"o1\", \"o10\", }\n" : "return { }\n") == 0;
        lib_free(strips);
    }
    bad += expect("the columns of the MPC's mixer", tells);

    bad += expect("the layer on the MPC's SAMPLES page", send('Q', 0, 0) == EFFECTS_LAYER + 9);

    bad += test_nvme_storage();

    // The thread and its answers.
    bad += expect("it starts", effects_start());
    static const unsigned char commands[][3] = {{'N', 64, 64}, {'O', 65, 64}, {'F', 64, 64}, {'P', 64, 64}, {'G', 65, 64}};
    int answers_[5] = {0};
    for (int i = 0; i < 5; i++) {
        if (i == 0 || i == 4) put_file(NOW, FILE_OF(REVERB), 1);
        effects_command(commands[i], 3);
        struct pollfd p = {.fd = effects_fd(), .events = POLLIN};
        poll(&p, 1, 5000);
        answers_[i] = effects_answer();
    }
    layer = 3;                               // a sample, with Pad Loop on
    effects_command((const unsigned char *)"Q", 1);
    int both[2];
    for (int i = 0; i < 2; i++) {
        struct pollfd p = {.fd = effects_fd(), .events = POLLIN};
        poll(&p, 1, 5000);
        both[i] = effects_answer();
    }
    bad += expect("the switches of a sample come before its layer", both[0] == EFFECTS_SWITCHES + 2 && both[1] == EFFECTS_LAYER + 3);
    int all = 1;
    for (layer = 3; layer <= 11; layer += 8) {               // the MPC has all keygroups open: said for an oscillator, too
        layer_switches = layer == 3 ? 5 : 4;
        effects_command((const unsigned char *)"Q", 1);
        for (int i = 0; i < 2; i++) {
            struct pollfd p = {.fd = effects_fd(), .events = POLLIN};
            poll(&p, 1, 5000);
            both[i] = effects_answer();
        }
        all = all && both[0] == EFFECTS_ALL + layer_switches - 4 && both[1] == EFFECTS_LAYER + layer;
    }
    bad += expect("and tell whether that is for all keygroups", all);
    bad += expect("commands are answered in order", answers_[0] == EFFECTS_SHOWN + 4 && answers_[1] >= EFFECTS_GROUP && answers_[2] == EFFECTS_GROUP && answers_[3] == EFFECTS_SAVE && answers_[4] == EFFECTS_LOAD && effects_answer() == 0);
    static const unsigned char odd[8] = {0};
    effects_command(odd, 0);
    effects_command(odd, 8);

    int ticks = send('H', 0, 0) == EFFECTS_TICKS;
    put_file("root/data/Settings/MPC/MPC.settings", "<PROPERTIES>\n  <VALUE name=\"other\" val=\"0\"/>\n  <VALUE name=\"displayAs96PPQN\" val=\"0\"/>\n</PROPERTIES>\n", 0);
    ticks = ticks && send('H', 0, 0) == EFFECTS_TICKS + 1;
    put_file("root/data/Settings/MPC/MPC.settings", "<PROPERTIES>\n  <VALUE name=\"displayAs96PPQN\" val=\"1\"/>\n  <VALUE name=\"other\" val=\"0\"/>\n</PROPERTIES>\n", 0);
    bad += expect("96 or 960 ticks, as the MPC's settings say", ticks && send('H', 0, 0) == EFFECTS_TICKS);

    // Security: EFFECTS_FOLDER's parent (/tmp) is world-writable, so effects_folder_ready
    // must not trust whatever is already sitting at that path (effects_start's caller).
    if (system("rm -rf '" EFFECTS_FOLDER "'") != 0) return 1;
    bad += expect("a missing effects folder is made, closed", effects_folder_ready());
    struct stat made;
    bad += expect(
        "the new folder is a 0700 directory",
        lstat(EFFECTS_FOLDER, &made) == 0 && S_ISDIR(made.st_mode) && (made.st_mode & 0777) == 0700);
    bad += expect("an already-closed folder we own is accepted", effects_folder_ready());

    if (chmod(EFFECTS_FOLDER, 0770) != 0) return 1;
    bad += expect("a group-writable folder is rejected", !effects_folder_ready());
    if (chmod(EFFECTS_FOLDER, 0700) != 0) return 1;

    if (system("rm -rf '" EFFECTS_FOLDER "'") != 0 || symlink("/tmp", EFFECTS_FOLDER) != 0) return 1;
    bad += expect("a symlink where the folder should be is rejected", !effects_folder_ready());
    if (unlink(EFFECTS_FOLDER) != 0 || mkdir(EFFECTS_FOLDER, 0700) != 0) return 1;

    // geteuid() can't be made to mismatch without a second real account, so the owner
    // check is proven here on a made-up stat instead of a real one (effects_folder_ready
    // above already proves the real lstat/mkdir path around it).
    struct stat other_owner = made;
    other_owner.st_mode = (mode_t)(S_IFDIR | 0700);
    other_owner.st_uid = geteuid() + 1u;
    bad += expect(
        "a folder owned by someone else is rejected",
        !effects_folder_stat_is_safe(&other_owner, geteuid()));

    if (chdir("/") == 0) {
        char command[80];
        snprintf(command, sizeof command, "rm -r '%s'", folder);
        if (system(command) != 0) return 1;
    }

    printf(bad ? "%d failed\n" : "all passed\n", bad);
    return bad != 0;
}
