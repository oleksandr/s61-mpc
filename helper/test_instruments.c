// Tests instruments.c on a PC with a folder that looks like an MPC's drives. Run helper/test.sh.
#include "library.c"
#include <dirent.h>
#include <unistd.h>
static int slow_drive;                       // each folder below a folder Slow then takes 20 ms
static DIR *open_folder(const char *path) {
    if (slow_drive && strstr(path, "/Slow/")) usleep(20000);
    return opendir(path);
}
static int asked;                            // how often it asked what something is
static int ask_what(const char *path) { asked++; return is_folder(path); }
#define opendir open_folder
#define is_folder ask_what
// notes.c declares function-local statics named `places`, which shadow instruments.c's
// file-scope `places` array once both are concatenated into this one translation unit.
// Harmless naming clash from this white-box test's unity-build style; silenced here rather
// than renaming either production file, which is out of scope for this test registration.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#include "instruments.c"
#undef is_folder
#undef opendir
#include "notes.c"
#pragma GCC diagnostic pop
#include <fcntl.h>
#include <unistd.h>

static char shown[SLOT_COUNT][SLOT_SIZE];
void display_set(unsigned slot, const char *text, unsigned length) {
    if (slot >= SLOT_COUNT) abort();
    copy(shown[slot], SLOT_SIZE, text, length);
}
void logf_(const char *fmt, ...) { (void)fmt; }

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
static void instrument(const char *folder, const char *file, const char *plugin) {
    char path[PATH_MAX], text[2000];
    snprintf(path, sizeof path, "root/usr/share/Akai/Content/Synths/%s/Presets/%s.xpl", folder, file);
    snprintf(text, sizeof text, "<pluginstate>\n  <PLUGIN %s uid=\"41\" manufacturer=\"AIR\"/>\n  <state>1.A</state>\n</pluginstate>\n", plugin);
    put_file(path, text, 0);
}
#define XML(type, samples) "<?xml version=\"1.0\"?>\n\n<MPCVObject>\n  <Program type=\"" type "\">\n    <ProgramName>x</ProgramName>\n" samples "  </Program>\n</MPCVObject>\n"
#define SAMPLE(name) "<SampleName>" name "</SampleName><SampleFile></SampleFile>\n"
#define JSON(type, samples) "ACVS\n3.11.0.12\nSerialisableProgramData\njson\nLinux\n{\n  \"data\": {\n    \"version\": 6,\n    \"name\": \"x\",\n    \"type\": " type ",\n    \"drum\": {" samples "}\n  }\n}\n"
#define PACK "root/storage/Expansions/"

static int send(char letter, int value) {
    int answer = instruments_command(letter, value);
    instruments_show();
    return answer;
}
static void finish(void) { while (instruments_work()) {} }
static int told_number;
static char told_name[NAME];
static const char *told(void) {
    static char path[PATH_MAX];
    char *hex = read_file(PATH_FILE);
    size_t n = 0;
    for (unsigned c; hex && sscanf(hex + 8 + 4 * n, "\\%3u", &c) == 1;) path[n++] = (char)c;
    path[n] = 0;
    const char *after = hex ? strchr(hex, ',') : NULL;
    told_number = after ? atoi(after + 1) : -1;
    after = after ? strchr(after + 1, ',') : NULL;       // the name of an instrument
    n = 0;
    for (unsigned c; after && sscanf(after + 3 + 4 * n, "\\%3u", &c) == 1;) told_name[n++] = (char)c;
    told_name[n] = 0;
    lib_free(hex);
    unlink(PATH_FILE);
    return path;
}
static int tells(const char *path) {
    const char *t = told();
    if (strcmp(t, path) == 0) return 1;
    printf("      told \"%s\" instead of \"%s\"\n", t, path);
    return 0;
}

// projects.lua with its numbers as letters again.
static char *lua_text(const char *file) {
    char *text = read_file(file), *to = text;
    if (!text) return lib_strdup("");
    unlink(file);
    for (const char *p = text; *p;) {
        unsigned c;
        if (*p == '\\' && sscanf(p + 1, "%3u", &c) == 1) { *to++ = (char)c; p += 4; }
        else *to++ = *p++;
    }
    *to = 0;
    return text;
}
static char *projects_text(void) { return lua_text(PROJECTS_FILE); }

// The number of a folder in folder.lua, or -1.
static int folder_number(const char *text, const char *name) {
    char row[PATH_MAX];
    int number = -1;
    snprintf(row, sizeof row, "{ \"%s\", ", name);
    const char *p = strstr(text, row);
    return p && sscanf(p + strlen(row), "%d }", &number) == 1 ? number : -1;
}

// And of a project, in either file: the last thing in its line.
static int file_is(const char *path, const char *want) {
    char *text = read_file(path);
    int same = text && strcmp(text, want) == 0;
    if (!same) printf("%s: %s", path, text ? text : "not there\n");
    lib_free(text);
    return same;
}

// The MPC opens a project.
static int open_one(const char *path, int when) {
    char text[300];
    struct timespec t[2] = {{.tv_sec = when}, {.tv_sec = when}};
    snprintf(text, sizeof text, "<VALUE name=\"lastProjectPath\" val=\"%s\"/>", path);
    put_file("root/data/Settings/MPC/CurrentProject", text, 0);
    return utimensat(AT_FDCWD, "root/data/Settings/MPC/CurrentProject", t, 0) == 0;
}

// A project with so many bytes in front of its scale. cut: that many are missing at its end.
static int scale_project(const char *name, int before, const char *scale, const char *root, int cut) {
    static char text[80000];
    char path[200];
    struct stat s;
    int n = snprintf(text, sizeof text, "ACVS\n3.11\nSerialisableProjectData\njson\nLinux\n{\n");
    // Unsigned, not int: i climbs past 46341 when `before` is near 65536, and i * i in signed
    // arithmetic overflows there (UBSan only catches this on Linux, not on macOS).
    for (unsigned i = 0; n < before; i++) text[n++] = (char)('a' + i * i % 23);
    n += snprintf(text + n, sizeof text - (size_t)n, "\"padPerformSettings\": {\n\"version\": 6,\n\"type\": \"Scales\",\n\"scaleType\": \"%s\",\n\"baseNote\": \"%s\"\n}\n}\n", scale, root);
    snprintf(path, sizeof path, "root/sdcard/Scales/%s.xpj", name);
    return write_file(path, text, (size_t)n) && stat(path, &s) == 0 && (!cut || truncate(path, s.st_size - cut) == 0);
}

// A sound of that many megabytes with nothing but a start.
static int big_sound(const char *project, const char *name, int channels, int bytes, long long size) {
    char path[300], folder[200];
    unsigned char b[44] = "RIFF....WAVEfmt \x10\0\0\0\1\0", *at = b + 22;
    unsigned value[] = {(unsigned)channels, 44100, (unsigned)(44100 * channels * bytes), (unsigned)(channels * bytes), (unsigned)(8 * bytes)}, length[] = {2, 4, 4, 2, 2};
    snprintf(folder, sizeof folder, "root/sdcard/Scales/%s_[ProjectData]", project);
    snprintf(path, sizeof path, "%s/%s", folder, name);
    mkdir(folder, 0755);
    for (int i = 0; i < 5; i++) for (unsigned k = 0; k < length[i]; k++) *at++ = (unsigned char)(value[i] >> 8 * k);
    memcpy(b + 36, "data", 4);
    size <<= 20;
    for (int k = 0; k < 4; k++) b[40 + k] = (unsigned char)(size >> 8 * k);
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    if (channels) fwrite(b, 1, sizeof b, f);
    return fclose(f) == 0 && truncate(path, size + (channels ? 44 : 0)) == 0;
}

static int project_in(const char *text, const char *name) {
    char row[PATH_MAX];
    snprintf(row, sizeof row, "{ \"%s\", \"/", name);
    const char *p = strstr(text, row), *end = p ? strstr(p, " },") : NULL;
    while (end && end > p && end[-1] != ' ') end--;
    return end ? atoi(end) : -1;
}

// The files that a pad can have, from any drive.
static void put_bytes(const char *path, const void *data, size_t size, int more) {
    put_file(path, "", 0);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, size, f) != size) abort();
    for (; more > 0; more--) fputc(0, f);
    fclose(f);
}
static long long told_frames;
static const char *told_sample(void) {       // "path name", as sample.lua tells them
    static char text[2 * PATH_MAX];
    char *lua = read_file(SAMPLE_FILE);
    size_t n = 0;
    int number = -1;
    const char *p = lua ? lua : "";
    for (unsigned c; *p && strncmp(p, "\", ", 3) != 0; p++)
        if (sscanf(p, "\\%3u", &c) == 1) { text[n++] = (char)c; p += 3; }
    text[n++] = ' ';
    for (unsigned c; *p; p++) {
        if (sscanf(p, "\\%3u", &c) == 1) { text[n++] = (char)c; p += 3; }
        else if (p[0] == '"' && p[1] == ',' && text[n - 1] != ' ') break;
    }
    text[n] = 0;
    if (*p) sscanf(p, "\", %lld, %d", &told_frames, &number);
    told_number = number;
    lib_free(lua);
    unlink(SAMPLE_FILE);
    return text;
}
static int tells_sample(const char *want, long long frames, int number) {
    const char *t = told_sample();
    if (strcmp(t, want) == 0 && told_frames == frames && told_number == number) return 1;
    printf("      told \"%s\" %lld %d instead of \"%s\" %lld %d\n", t, told_frames, told_number, want, frames, number);
    return 0;
}
#define PLACE "root/sdcard/Sounds/"
static int test_samples(void) {
    static const unsigned char wav[] = "RIFF\0\0\0\0WAVELIST\3\0\0\0abc\0fmt \x10\0\0\0\1\0\2\0\x44\xAC\0\0\x10\xB1\2\0\4\0\x10\0data\0\0\1\0";
    static const unsigned char aif[] = "FORM\0\0\0\0AIFFCOMM\0\0\0\x12\0\1\0\0\x56\x22\0\x10\x40\x0E\xAC\x44\0\0\0\0\0\0";
    static const unsigned char flac[] = "fLaC\0\0\0\x22\x10\0\x10\0\0\0\0\0\0\0\x0B\xB8\x02\xF0\0\0\x2E\xE0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0";
    int bad = 0;
    put_bytes(PLACE "Kick.WAV", wav, sizeof wav - 1, 65536);
    put_bytes(PLACE "Cut off.wav", wav, sizeof wav - 1, 4000);
    put_bytes(PLACE "Bass.aiff", aif, sizeof aif - 1, 100);
    put_bytes(PLACE "Hat.flac", flac, sizeof flac - 1, 100);
    put_bytes(PLACE "Voice.mp3", "ID3", 3, 2048);
    put_file(PLACE "Broken.wav", "not a sound", 0);
    put_file(PLACE "=A|very long name of a sample that ends in its number 01.wav", "x", 0);
    put_file(PLACE "Gr\xC3\xB6\xC3\x9F" "e \xCE\xB1.wav", "x", 0);
    put_file(PLACE "readme.txt", "x", 0);
    put_file(PLACE "._Kick.wav", "x", 0);
    put_file(PLACE "Deep/er/Snare.wav", "x", 0);
    put_file(PLACE "Song_[ProjectData]/Clap.wav", "x", 0);
    put_file(PLACE "[Previews]/Kit.wav", "x", 0);

    send('C', 0);
    int before = send('I', 3);
    finish();
    int drives_there = !before && is(S_DRIVE + 9, "Drives") && is(S_DRIVE + 7, "0") && strncmp(shown[S_DRIVE], "/Internal storage|", 18) == 0;
    int at = 0;
    while (at < disks.rows.count && strcmp(disks.rows.entry[at].name, "/SD card") != 0) at++;
    bad += expect("the drives, with the kit that the MPC brings", drives_there && at < disks.rows.count && strcmp(disks.rows.entry[disks.rows.count - 1].name, "/Factory Tracks") == 0);
    bad += expect("left of them is out", send('L', 0) == SAMPLES_LEFT);
    send('T', at);
    int opened = send('P', 5);
    finish();
    bad += expect("a push opens a drive", opened == SAMPLES_NONE && is(S_DRIVE + 9, "SD card"));
    for (at = 0; at < disks.rows.count && strcmp(disks.rows.entry[at].name, "/Sounds") != 0;) at++;
    send('T', at);
    send('R', 0);
    finish();
    bad += expect("folders first, then the sounds, and nothing else", is(S_DRIVE + 9, "SD card / Sounds") & is(S_DRIVE, "/Deep|") & is(S_DRIVE + 1, "/Song_[ProjectData]|") & is(S_DRIVE + 3, "Bass|0.50 s") & (disks.rows.count == 10));
    bad += expect("a long name keeps its end, and signs of ours are not in it", is(S_DRIVE + 2, "-A/very long name... its number 01|0 KB"));
    bad += expect("a broken one has a size, a cut off one what is left", is(S_DRIVE + 4, "Broken|0 KB") & is(S_DRIVE + 5, "Cut off|0.02 s"));
    bad += expect("letters that the screens do not have", is(S_DRIVE + 6, "Gr\xF6\xDF" "e ?|0 KB"));
    send('T', 63);
    finish();
    bad += expect("other kinds of files", is(S_DRIVE + 4, "Hat|0.25 s") & is(S_DRIVE + 5, "Kick|0.37 s") & is(S_DRIVE + 6, "Voice|2 KB") & is(S_DRIVE + 7, "6") & is(S_DRIVE + 8, "3 10"));
    bad += expect("a file that does not tell its length", send('P', 6) == SAMPLES_FILE && tells_sample("/sdcard/Sounds/Voice.mp3 Voice", 0, 6));
    send('T', -1);
    bad += expect("the one chosen, as the MPC knows it", send('P', 7) == SAMPLES_FILE && tells_sample("/sdcard/Sounds/Kick.WAV Kick", 16384, 7));
    send('a', 1);
    int marked = is(S_DRIVE + 10, "5");
    send('T', 1);
    bad += expect("it stays marked while the frame moves on, until it is taken back", marked && is(S_DRIVE + 10, "5") && send('a', 2) == 0 && is(S_DRIVE + 10, ""));
    send('T', -1);

    // Closed and opened again, also by another list in between.
    send('a', 0);
    bad += expect("closed", !instruments_open());
    put_file(PLACE "Aaa.wav", "x", 0);
    send('I', 2);
    bad += expect("closing does not close another list", send('a', 0) == 0 && instruments_open() && list.kind == KITS);
    send('I', 3);
    finish();
    bad += expect("the last folder opens again, on the same file", is(S_DRIVE + 9, "SD card / Sounds") & is(S_DRIVE + 8, "4 11") & (strcmp(disks.rows.entry[disks.row[disks.depth]].name, "Kick") == 0));
    unlink(PLACE "Kick.WAV");
    int gone = send('P', 8);
    finish();
    bad += expect("a file that is gone is told, and the list is read again", gone == SAMPLES_FILE && tells_sample(" Kick", 0, 8) && is(S_DRIVE + 8, "3 10"));
    send('T', -63);
    send('T', 5);
    bad += expect("a broken one is told", send('P', 9) == SAMPLES_FILE && tells_sample("/sdcard/Sounds/Broken.wav Broken", -1, 9));
    send('L', 0);
    finish();
    bad += expect("out again, on the folder it came from", is(S_DRIVE + 9, "SD card") && strcmp(disks.rows.entry[disks.row[disks.depth]].name, "/Sounds") == 0);
    send('R', 0);
    finish();

    // Kept while the MPC is off.
    samples_remember("fx/samples.txt");
    send('T', -63);
    send('T', 7);
    const char *name = disks.rows.entry[disks.row[disks.depth]].name;
    char want[NAME];
    copy(want, sizeof want, name, strlen(name));
    send('P', 1);
    send('a', 0);
    while (disks.depth > 0) lib_free(disks.path[--disks.depth]);
    while (other_disks.depth > 0) lib_free(other_disks.path[--other_disks.depth]);
    use_disks(KITS);
    memset(other_disks.row, 0, sizeof other_disks.row);
    samples_remember("fx/samples.txt");
    send('I', 3);
    finish();
    bad += expect("the folder is there after a start", is(S_DRIVE + 9, "SD card / Sounds") && strcmp(disks.rows.entry[disks.row[disks.depth]].name, want) == 0);

    // The drive is pulled out.
    send('a', 0);
    if (rename("root/sdcard/Sounds", "root/Sounds") != 0) return 1;
    send('I', 3);
    finish();
    bad += expect("a folder that is gone closes", is(S_DRIVE + 9, "SD card"));
    if (rename("root/Sounds", "root/sdcard/Sounds") != 0) return 1;

    // Thousands of files.
    for (int i = 0; i < 5000; i++) {
        char path[PATH_MAX];
        snprintf(path, sizeof path, "root/sdcard/Many/Sound %04d.wav", i);
        int f = open(path, O_CREAT | O_WRONLY, 0600);
        if (f < 0 && mkdir("root/sdcard/Many", 0700) == 0) f = open(path, O_CREAT | O_WRONLY, 0600);
        if (f >= 0) close(f);
    }
    send('a', 0);
    send('I', 3);
    finish();
    for (at = 0; at < disks.rows.count && strcmp(disks.rows.entry[at].name, "/Many") != 0;) at++;
    send('T', at - disks.row[disks.depth]);
    long long start = now_ms();
    send('R', 0);
    long long first = now_ms() - start;
    finish();
    printf("      a folder of 5000: first answer after %lld ms, there after %lld ms\n", first, now_ms() - start);
    for (int i = 0; i < 19; i++) send('A', 1);
    finish();
    bad += expect("20 tilts go through 5000 files", is(S_DRIVE + 8, "4747 5000") && send('A', 1) == 0 && is(S_DRIVE + 8, "4993 5000") && is(S_DRIVE + 7, "6"));
    send('a', 0);
    clear_list(&other_disks.rows);
    return bad;
}

static int has_instrument(const char *name) {
    s61_assert(name != NULL);
    for (int i = 0; i < instrument_count; i++) {
        if (strcmp(instruments[i].name, name) == 0) return 1;
    }
    return 0;
}

static int has_place_path(const Place *place, const char *suffix) {
    s61_assert(place != NULL);
    s61_assert(suffix != NULL);
    for (int i = 0; i < place->count; i++) {
        if (strstr(place->folder[i].path, suffix) != NULL) return 1;
    }
    return 0;
}

static int test_nvme_storage(void) {
    int bad = 0;
    put_file("root/nvme/Synths/AIR - MPC - Jura/Presets/000-Init.xpl",
        "<pluginstate>\n  <PLUGIN name=\"Jura\" format=\"MPC\" file=\"MPC:Jura\" "
        "isInstrument=\"1\" uid=\"61504A75\" manufacturer=\"AIR\"/>\n"
        "  <state>1.J</state>\n</pluginstate>\n", 0);
    put_file("root/media/My Content/VST2 Plugins/me - VST - ExtSynth/plugin.json",
        "{\"name\": \"ExtSynth\", \"manufacturer\": \"me\", "
        "\"kind\": \"instrument\", \"uid\": \"AcEx\"}", 0);
    find_plugins();
    bad += expect("nvme synths and media plugins are both discovered",
        has_instrument("Jura") && has_instrument("ExtSynth") && has_instrument("TubeSynth"));

    put_file("root/nvme/MPC Documents/Projects/Live3 Song.xpj", "x", 0);
    put_file("root/media/My Content/External Song.xpj", "x", 0);
    int listed = send('J', 0) == PROJECTS_THERE;
    char *all = projects_text();
    bad += expect("nvme and media projects are discovered together",
        listed && strstr(all, "/nvme/MPC Documents/Projects/Live3 Song.xpj") != NULL &&
        strstr(all, "/media/My Content/External Song.xpj") != NULL);
    lib_free(all);

    int drives_ok = send('S', 0) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    bad += expect("nvme appears as Internal SSD alongside media drives",
        drives_ok && folder_number(all, "Internal SSD") > 0 &&
        folder_number(all, "My Content") > 0 && folder_number(all, "SD card") > 0);
    lib_free(all);

    put_file("root/nvme/Expansions/Gen2 Pack/Gen2 Lead.xpm", XML("Keygroup", ""), 0);
    put_file("root/nvme/MPC Documents/NVMe Patch.xty", "ACVS\n", 1);
    send('C', 0);
    send('I', 1);
    finish();
    bad += expect("nvme expansions and MPC Documents keygroups are discovered",
        has_place_path(&places[KEYGROUPS][EXPANSIONS], "/nvme/Expansions/Gen2 Pack") &&
        has_place_path(&places[KEYGROUPS][MINE], "/nvme/MPC Documents"));
    send('C', 0);
    return bad;
}

int main(void) {
    char folder[] = "/tmp/s61instrumentsXXXXXX";
    int bad = 0;
    if (!mkdtemp(folder) || chdir(folder) != 0 || !load_zlib()) return 1;
    mkdir(EFFECTS_FOLDER, 0700);
    instrument("AIR - MPC - TubeSynth", "000-Init", "name=\"TubeSynth\" format=\"MPC\" file=\"MPC:TubeSynth\" isInstrument=\"1\"");
    instrument("AIR - MPC - Bassline", "000-Acid", "name=\"Bassline\" format=\"MPC\" file=\"MPC:Bassline\" isInstrument=\"1\"");
    instrument("AIR - MPC - Bassline", "001-Deep & Low", "name=\"Bassline\" format=\"MPC\" file=\"MPC:Bassline\" isInstrument=\"1\"");
    instrument("AIR - MPC - DrumSynth Kick", "000-Init", "name=\"DrumSynth Kick\" format=\"MPC\" file=\"MPC:DrumSynth Kick\" isInstrument=\"1\"");
    instrument("AIR - MPC - AIR Reverb", "000-Init", "name=\"AIR Reverb\" format=\"MPC\" file=\"MPC:AIR Reverb\" isInstrument=\"0\"");
    instrument("AIR - MPC - AIR Compressor", "000-Init", "name=\"AIR Compressor\" format=\"MPC\" file=\"MPC:AIR Compressor\" isInstrument=\"1\"");
    put_file("root/media/My Card/VST2 Plugins/me - VST - Keys/plugin.json", "{\"name\": \"Keys \\\"A\\\" & B\", \"manufacturer\": \"me <x>\", \"kind\": \"instrument\", \"uid\": \"AcKy\"}", 0);
    put_file("root/media/My Card/VST2 Plugins/me - VST - Wob/plugin.json", "{\"name\": \"Wob\", \"manufacturer\": \"me\", \"kind\": \"effect\", \"uid\": \"AcWb\"}", 0);

    // The notes and automation of a clip. The file is as the MPC 3.11 writes it, without what is not read.
#define NOTE(time, n, v, more) "{\"version\": 2, \"time\": " time ", \"type\": 3, \"muted\": false, \"invented\": false, \"note\": {\"note\": " n ", \"velocity\": " v ", \"length\": 240, \"probability\": 90, \"ratchet\": 2, \"modifierValue0\": 0.5, \"modifierActiveState0\": " more "}}"
#define CLIP(key, events) "{\"key\": " key ", \"value\": {\"startPulses\": 0, \"endPulses\": 7680, \"loopStartPulses\": 0, \"loopEndPulses\": 3840, \"eventList\": {\"events\": [" events "]}, " \
    "\"timeSignatureList\": {\"timeSignatures\": [{\"beatsPerBar\": 3, \"beatLength\": 960, \"barStart\": 0}]}}}"
#define AUTOMATION(time, value, invented) "{\"time\": " time ", \"type\": 2, \"invented\": " invented ", \"automation\": {\"note\": 257, \"value\": " value ", \"parameter\": 7}}"
    static const char track[] = "ACVS\n3.11.0.12\nSerialisableTrackData\njson\nLinux\n{\"data\": {\"name\": \"x\", \"program\": {\"type\": 0, \"customisable\": {\"mapping\": "
        "[{\"parameterIndex\": \"0 0 0\", \"automationIndex\": 3, \"value\": 0.0, \"name\": \"A \\\"1\\\"\"}]}, \"padNoteMap\": {\"noteForPad\": {\"value0\": 36, \"value1\": 38}}}, "
        "\"arrangementClipMap\": [" CLIP("0", "") ", " CLIP("1", "") ", " CLIP("2", NOTE("0", "60", "0.5", "false")) "], "
        "\"sharedClipMap\": [" CLIP("70", NOTE("960", "61", "0.30000001192092896", "true") ", " AUTOMATION("0", "0.75", "true") ", {\"time\": 5, \"type\": 9}") "]}}";
    notes_start();
    bad += expect("no track file", notes_command(0) == NOTES_FAILED && access(NOTES_FILE, F_OK) != 0);
    put_file(TRACK_FILE, track, 1);
    char *lua = notes_command(70) == NOTES_READ ? read_file(NOTES_FILE) : NULL;
    bad += expect("a clip's notes", lua && strstr(lua, "{type=0,pads={36,38,-1,") && strstr(lua, "names={3,\"\\065\\032\\034\\049\\034\",}") &&
        strstr(lua, "clips={{key=70,from=0,to=7680,loopFrom=0,loopTo=3840,beats=3,beat=960,\nnotes={960,61,0.30000001192092896,240,90,2,\"0=0.5;\",\n}") &&
        strstr(lua, "automation={0,2,257,7,0.75,1,\n},others=1}") && access(TRACK_FILE, F_OK) != 0);
    lib_free(lua);
    put_file(TRACK_FILE, track, 1);
    lua = notes_command(0) == NOTES_READ ? read_file(NOTES_FILE) : NULL;
    bad += expect("the arrangement's sequences", lua && strstr(lua, "{key=0,") && strstr(lua, "{key=1,") && strstr(lua, "{key=2,") && strstr(lua, "0,60,0.5,240,90,2,0,\n"));
    lib_free(lua);
    // What plays: of all clips, without muted notes, which count as events.
    {
        const char *data = member(strchr(track, '{'), "data");
        notes_play(data);
        lua = read_file(PLAY_FILE);
        bad += expect("what plays", lua && !strncmp(lua, "return {drum=true,clips={\n{row=0,sequence=0,from=0,to=7680,loopFrom=0,loopTo=3840,notes={},count=0},\n", 96) &&
            strstr(lua, "{row=0,sequence=2,from=0,to=7680,loopFrom=0,loopTo=3840,notes={0,60,240,},count=1},\n") &&
            strstr(lua, "{row=70,from=0,to=7680,loopFrom=0,loopTo=3840,notes={960,61,240,},count=3},\n}}\n"));
        lib_free(lua);
        notes_play("{\"program\": {\"type\": 3}, \"sharedClipMap\": [{\"key\": 1, \"value\": {\"eventList\": {\"events\": [{\"time\": 5, \"muted\": true, \"note\": {\"note\": 60, \"length\": 9}}]}}}]}");
        lua = read_file(PLAY_FILE);
        bad += expect("a muted note does not", lua && !strcmp(lua, "return {drum=false,clips={\n{row=1,from=0,to=0,loopFrom=0,loopTo=0,notes={},count=1},\n}}\n"));
        lib_free(lua);
        notes_play(NULL);
        bad += expect("nothing plays without a file", access(PLAY_FILE, F_OK) != 0);
    }
    // Modifiers: two at once, pan without level, one without a name, a muted note.
    static const struct { const char *event, *want; } kinds[] = {
        {"\"muted\": false, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue2\": 0.25, \"modifierActiveState2\": true, \"modifierValue14\": 1e-05, \"modifierActiveState14\": true, \"EnumCerealisationWrapper(selectedModifierType)\": \"Cutoff\"}", "0,60,1,9,100,1,\"14=1e-05;2=0.25;\",\n"},
        {"\"muted\": false, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue2\": 0.25, \"modifierActiveState2\": true, \"EnumCerealisationWrapper(selectedModifierType)\": \"Tuning (coarse)\"}", "0,60,1,9,100,1,2,\n"},
        {"\"muted\": false, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue15\": 0.5, \"modifierActiveState15\": true}", "0,60,1,9,100,1,2,\n"},
        {"\"muted\": false, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue5\": 0.5, \"modifierActiveState5\": true}", "0,60,1,9,100,1,2,\n"},
        {"\"muted\": false, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue5\": 0.5, \"modifierActiveState5\": true, \"modifierValue6\": 1.0, \"modifierActiveState6\": true, \"EnumCerealisationWrapper(selectedModifierType)\": \"Level\"}", "0,60,1,9,100,1,\"5=0.5;6=1.0;\",\n"},
        {"\"muted\": false, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue11\": 0.5, \"modifierActiveState11\": true}", "0,60,1,9,100,1,2,\n"},
        {"\"muted\": true, \"note\": {\"note\": 60, \"velocity\": 1, \"length\": 9, \"modifierValue2\": 0.5, \"modifierActiveState2\": true}", "0,60,1,9,100,1,1,\n"},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        char one[2000];
        snprintf(one, sizeof one, "ACVS\n{\"data\": {\"program\": {\"type\": 3}, \"arrangementClipMap\": [], \"sharedClipMap\": [{\"key\": 70, \"value\": {\"startPulses\": 0, \"endPulses\": 7680, "
            "\"eventList\": {\"events\": [{\"time\": 0, \"type\": 3, %s}]}}}]}}", kinds[i].event);
        put_file(TRACK_FILE, one, 1);
        lua = notes_command(70) == NOTES_READ ? read_file(NOTES_FILE) : NULL;
        bad += expect("a note's modifiers", lua && strstr(lua, kinds[i].want));
        lib_free(lua);
    }
    put_file(TRACK_FILE, track, 1);
    bad += expect("no such clip", notes_command(3) == NOTES_FAILED && access(NOTES_FILE, F_OK) != 0);
    char *half = lib_strdup(track);
    half[sizeof track - 40] = 0;
    put_file(TRACK_FILE, half, 1);
    bad += expect("half a file", notes_command(70) == NOTES_FAILED);
    lib_free(half);

    // Instruments.
    bad += expect("the instruments open", send('I', 0) == INSTRUMENTS_TAB + SYNTH && instruments_open());
    bad += expect("sorted, without effects", is(S_FX_LIST, "Bassline") & is(S_FX_LIST + 1, "TubeSynth") & is(S_FX_LIST + 2, "") & is(S_FX_ROW, "0") & is(S_FX_LIST_SLOT, "Plugin track"));
    bad += expect("with their presets", is(S_FX_KIND, "presets") & is(S_FX_TITLE, "Bassline") & is(S_FX_NOTE, "2 PRESETS") & is(S_FX_ITEM, "Acid") & is(S_FX_ITEM + 1, "Deep & Low"));
    bad += expect("the first preset is loaded", send('P', 0) == INSTRUMENTS_LOAD && tells("root/usr/share/Akai/Content/Synths/AIR - MPC - Bassline/Presets/000-Acid.xpl"));
    bad += expect("with the number of the push", send('P', 7) == INSTRUMENTS_LOAD && told()[0] && told_number == 7 && strcmp(told_name, "Bassline") == 0);
    send('R', 0);
    send('T', 5);
    bad += expect("or the one picked", is(S_FX_SIDE, "1") & is(S_FX_PICK, "1") && send('P', 0) == INSTRUMENTS_LOAD && tells("root/usr/share/Akai/Content/Synths/AIR - MPC - Bassline/Presets/001-Deep & Low.xpl"));
    bad += expect("back out, then closed", send('L', 0) == 0 && is(S_FX_SIDE, "0") && send('L', 0) == INSTRUMENTS_CLOSED);
    bad += expect("drum synths have a tab", send('F', 1) == INSTRUMENTS_TAB + DRUMSYNTH && is(S_FX_LIST, "DrumSynth Kick") & is(S_FX_LIST + 1, ""));
    send('F', 2);
    bad += expect("the user's own have one too", is(S_FX_LIST, "Keys \"A\" & B") & is(S_FX_KIND, "plain") & is(S_FX_NOTE, "me <x>") & is(S_FX_PICK, "-1"));
    send('R', 0);
    bad += expect("without presets there is nothing to go into", is(S_FX_SIDE, "0"));
    bad += expect("a preset file is written for it", send('P', 0) == INSTRUMENTS_LOAD && tells(PRESET_FILE));
    char *xml = read_file(PRESET_FILE);
    bad += expect("with its name and id", xml && strstr(xml, "name=\"Keys &#34;A&#34; &#38; B\"") && strstr(xml, "file=\"VST:Keys &#34;") && strstr(xml, "manufacturer=\"me &#60;x&#62;\"") && strstr(xml, "uid=\"41634b79\"") && strstr(xml, "<state64>AAAAAA=="));
    lib_free(xml);
    send('C', 0);
    bad += expect("closed", !instruments_open());
    send('I', 0);
    bad += expect("opens where it was", is(S_FX_GROUP, "2") & is(S_FX_ROW, "0"));
    send('C', 0);

    // Keygroups.
    put_file(PACK "com.x.strings/Expansion.xml", "<expansion><local/><title>Strings &amp; Co</title></expansion>", 0);
    put_file(PACK "com.x.strings/Cello.xpm", XML("Keygroup", SAMPLE("C 1") SAMPLE("C &amp; 2") SAMPLE("C 1") SAMPLE("")), 0);
    put_file(PACK "com.x.strings/C 1.wav", "1234567890", 0);
    put_file(PACK "com.x.strings/C & 2.WAV", "12345", 0);
    put_file(PACK "com.x.strings/More/alto.xpm", JSON("1", "\"sampleFile\": \"a.wav\", \"x\": 1, \"sampleFile\": \"\", \"sampleFile\": \"b.wav\""), 1);
    put_file(PACK "com.x.strings/More/alto_[ProgramData]/a.wav", "123", 0);
    put_file(PACK "com.x.strings/Kit.xpm", XML("Drum", ""), 0);
    put_file(PACK "com.x.drums/Kit.xpm", JSON("0", ""), 1);
    put_file(PACK "Bells/Bell.XPM", XML("keygroup", ""), 0);
    put_file("root/storage/MPC Documents/Mine/Lead.xty", "ACVS\n", 1);
    put_file("root/storage/MPC Documents/Top.xpm", JSON("1", ""), 1);
    put_file("root/storage/MPC Documents/Song_[ProjectData]/Inside.xpm", XML("Keygroup", ""), 0);
    put_file("root/media/My Card/Packs/Old/Organ.xpm", XML("Keygroup", ""), 0);
    put_file("root/media/My Card/Packs/Old/Kit.xpm", XML("Drum", ""), 0);
    mkdir("root/media/acvs-synths", 0700);
    mkdir("root/sdcard", 0700);
    int types_good = send('Y', 5) == INSTRUMENTS_WRITTEN && send('Y', 0) == INSTRUMENTS_WRITTEN;
    char *type_file = read_file(EFFECTS_FOLDER "/Audio.xpm");
    bad += expect("an empty track of a type", types_good && type_file && strstr(type_file, "<Program type=\"Audio\">") && access(EFFECTS_FOLDER "/Drum.xpm", R_OK) == 0);
    lib_free(type_file);
    bad += expect("no type that there is not", send('Y', 6) == INSTRUMENTS_FAILED && send('Y', -1) == INSTRUMENTS_FAILED);
    bad += expect("the keygroups open", send('I', 1) == INSTRUMENTS_TAB + EXPANSIONS && is(S_FX_KIND, "wait") & is(S_FX_ROW, "-1"));
    finish();
    bad += expect("only expansions with keygroups", is(S_FX_LIST, "/Bells") & is(S_FX_LIST + 1, "/Strings & Co") & is(S_FX_LIST + 2, "") & is(S_FX_KIND, "folder") & is(S_FX_NOTE, "1 KEYGROUP") & is(S_FX_ITEM, "Bell"));
    send('T', 1);
    bad += expect("the marked one shows what it has", is(S_FX_NOTE, "2 KEYGROUPS") & is(S_FX_ITEM, "alto") & is(S_FX_ITEM + 1, "Cello") & is(S_FX_ITEM + 2, ""));
    bad += expect("a push opens it", send('P', 0) == INSTRUMENTS_OPENED && is(S_FX_LIST_SLOT, "Strings & Co") & is(S_FX_LIST, "alto") & is(S_FX_LIST + 1, "Cello") & is(S_FX_SIDE, "1") & is(S_FX_ROW, "0"));
    finish();
    bad += expect("samples beside a new keygroup", is(S_FX_KIND, "keygroup") & is(S_FX_ITEM, "2, 1 missing") & is(S_FX_ITEM + 1, "0.1 MB") && facts.bytes == 3);
    send('T', 9);
    finish();
    bad += expect("samples of an older one, each once", is(S_FX_TITLE, "Cello") & is(S_FX_ITEM, "2") && facts.bytes == 15);
    bad += expect("a push loads it", send('P', 0) == INSTRUMENTS_LOAD && tells("root/storage/Expansions/com.x.strings/Cello.xpm"));
    send('C', 0);
    put_file(PACK "Alpha/One.xpm", XML("Keygroup", ""), 0);
    put_file(PACK "com.x.strings/Bass.xpm", XML("Keygroup", ""), 0);
    send('I', 1);
    bad += expect("opens where it was, at once", is(S_FX_LIST_SLOT, "Strings & Co") & is(S_FX_ROW, "1") & is(S_FX_TITLE, "Cello"));
    finish();
    bad += expect("and stays there when more is found", is(S_FX_LIST + 1, "Bass") & is(S_FX_ROW, "2") & is(S_FX_TITLE, "Cello"));
    bad += expect("back to its folder", send('L', 0) == 0 && is(S_FX_LIST, "/Alpha") & is(S_FX_ROW, "2") && send('L', 0) == INSTRUMENTS_CLOSED);
    send('F', 1);
    bad += expect("folders of the user's own, without projects", is(S_FX_LIST, "/Mine") & is(S_FX_LIST + 1, "/MPC Documents") & is(S_FX_LIST + 2, ""));
    send('F', 2);
    bad += expect("the drives, without empty ones and the MPC's own", is(S_FX_LIST, "/Internal storage") & is(S_FX_LIST + 1, "/My Card") & is(S_FX_LIST + 2, "") & is(S_FX_KIND, "closed") & is(S_FX_NOTE, "DRIVE"));
    send('T', 1);
    send('R', 0);
    bad += expect("a drive opens", is(S_FX_LIST_SLOT, "My Card") & is(S_FX_LIST, "/Packs") & is(S_FX_LIST + 1, "/VST2 Plugins"));
    send('P', 0);
    send('P', 0);
    bad += expect("down to a keygroup", is(S_FX_LIST_SLOT, "Old") & is(S_FX_LIST, "Organ") & is(S_FX_LIST + 1, ""));
    bad += expect("which loads", send('P', 0) == INSTRUMENTS_LOAD && tells("root/media/My Card/Packs/Old/Organ.xpm"));
    send('C', 0);
    if (rename("root/media/My Card", "gone") != 0) return 1;
    send('I', 1);
    finish();
    bad += expect("a drive that is gone leaves the drives", is(S_FX_LIST_SLOT, "Keygroup track") & is(S_FX_LIST, "/Internal storage") & is(S_FX_LIST + 1, ""));
    send('F', 0);
    send('R', 0);
    send('C', 0);
    if (rename("root/storage/Expansions", "gone2") != 0) return 1;
    send('I', 1);
    finish();
    bad += expect("so does an expansion", is(S_FX_LIST, "") & is(S_FX_KIND, "none") & is(S_FX_LIST_SLOT, "Keygroup track") && send('P', 0) == INSTRUMENTS_OPENED);

    // Drum kits: the same lists, of the other files. What a file was is remembered from the look for keygroups.
    if (rename("gone2", "root/storage/Expansions") != 0) return 1;
    #define FACTORY_FOLDER "root/usr/share/Akai/SME0/Factory Tracks/"
    put_file(FACTORY_FOLDER "First-Kit.xtd", JSON("0", "\"sampleFile\": \"kick.wav\""), 1);
    put_file(FACTORY_FOLDER "First-Kit_[TrackData]/kick.wav", "1234567", 0);
    put_file(FACTORY_FOLDER "first-keys.xty", "ACVS\n", 1);
    put_file(PACK "com.x.drums/More/New.xpm", JSON("0", "\"sampleFile\": \"a.wav\", \"sampleFile\": \"a.wav\""), 1);
    put_file(PACK "com.x.drums/More/New_[ProgramData]/a.wav", "123", 0);
    put_file("root/storage/MPC Documents/Mine/Beat.xtd", "ACVS\n", 1);
    send('F', 0);
    send('C', 0);
    size_t seen_before_kits = seen_count;
    bad += expect("the kits open on tabs of their own", send('I', 2) == INSTRUMENTS_TAB + EXPANSIONS && is(S_FX_LIST_SLOT, "Drum track"));
    finish();
    bad += expect("only expansions with kits, and the MPC's own", is(S_FX_LIST, "/com.x.drums") & is(S_FX_LIST + 1, "/Factory Tracks") & is(S_FX_LIST + 2, "/Strings & Co") & is(S_FX_LIST + 3, "") & is(S_FX_NOTE, "2 KITS") & is(S_FX_ITEM, "Kit") & is(S_FX_ITEM + 1, "New"));
    bad += expect("files looked at before are not read again", seen_count == seen_before_kits + 1);
    send('P', 0);
    finish();
    bad += expect("an old kit", is(S_FX_LIST_SLOT, "com.x.drums") & is(S_FX_KIND, "kit") & is(S_FX_NOTE, "KIT") & is(S_FX_ITEM, "0") & is(S_FX_ITEM + 1, "-"));
    send('T', 1);
    finish();
    bad += expect("a new one with its samples, each once", is(S_FX_TITLE, "New") & is(S_FX_ITEM, "1") && facts.bytes == 3);
    bad += expect("which loads", send('P', 9) == INSTRUMENTS_LOAD && tells(PACK "com.x.drums/More/New.xpm") && told_number == 9 && !told_name[0]);
    send('L', 0);
    send('T', 1);
    send('P', 0);
    finish();
    bad += expect("a track file is a kit too, with its samples", is(S_FX_LIST_SLOT, "Factory Tracks") & is(S_FX_LIST, "First-Kit") & is(S_FX_LIST + 1, "") & is(S_FX_ITEM, "1") && facts.bytes == 7);
    send('F', 1);
    bad += expect("the user's own", is(S_FX_LIST, "/Mine") & is(S_FX_LIST + 1, "") & is(S_FX_ITEM, "Beat"));
    send('F', 2);
    send('R', 0);
    send('R', 0);
    finish();
    int in_kits = is(S_FX_LIST_SLOT, "Expansions") & is(S_FX_NOTE, "FOLDER");
    send('T', 2);
    send('C', 0);
    send('I', 1);
    bad += expect("the keygroups keep their own place", in_kits && is(S_FX_GROUP, "0") & is(S_FX_LIST_SLOT, "Keygroup track"));
    send('F', 2);
    bad += expect("and start at the top of a folder", is(S_FX_LIST_SLOT, "Expansions") & is(S_FX_ROW, "0"));
    send('L', 0);
    send('L', 0);
    send('F', 0);
    send('C', 0);

    // A long kit is read in pieces: names on their edges count, and another line stops it.
    Text big = {0};
    put(&big, "ACVS\n{\"data\": {\"type\": 0,\n");
    for (int i = 0; i < 9000; i++) {
        char entry[200];
        snprintf(entry, sizeof entry, "\"sampleFile\":%*s\"Sample \\\"%d\\\" long name.wav\", \"x\": \"%0*d\",\n", i % 5, "", i % 700, i % 97 + 1, i);
        put(&big, entry);
    }
    put(&big, "}}\n");
    put_file(PACK "com.x.drums/Huge.xpm", big.data, 1);
    start_facts(PACK "com.x.drums/Huge.xpm");
    int pieces = 0;
    while (reading.path[0]) read_facts_on(), pieces++;
    bad += expect("a long kit is read in pieces", facts.samples == 700 && pieces == (int)(big.size / PIECE) + 2);
    lib_free(big.data);
    start_facts(PACK "com.x.drums/Huge.xpm");
    read_facts_on();
    start_facts(PACK "com.x.drums/More/New.xpm");
    while (reading.path[0]) read_facts_on();
    bad += expect("another line stops that", facts.samples == 1 && strstr(facts.path, "New.xpm"));
    start_facts(PACK "com.x.drums/Huge.xpm");
    send('C', 0);
    bad += expect("so does closing the list", !reading.file && !reading.path[0]);
    if (rename("root/storage/Expansions", "gone2") != 0) return 1;

    // What is found while the user looks goes above the line marked. A push means the one on the screen.
    put_file(PACK "Mid/M.xpm", XML("Keygroup", ""), 0);
    put_file(PACK "Early/E.xpm", XML("Keygroup", ""), 0);
    put_file(PACK "Early/Folder.xty/Inside.xpm", XML("Keygroup", ""), 0);
    /* Valid 10-byte gzip header + corrupt deflate payload fails on both zlib and zlib-ng. */
    {
        static const unsigned char broken_gz[14] = {
            0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0xff, 0xff, 0xff, 0xff
        };
        FILE *bf = fopen(PACK "Early/Broken.xpm", "wb");
        if (!bf || fwrite(broken_gz, 1, sizeof broken_gz, bf) != sizeof broken_gz || fclose(bf) != 0)
            return 1;
    }
    for (int i = 0; i < 2 * KINDS; i++) clear_place(&places[i / 2][i % 2]);
    looked = 0;
    send('C', 0);
    send('I', 1);
    found_file(KEYGROUPS, PACK "Mid", EXPANSIONS, PACK "Mid/M.xpm");
    instruments_show();
    found_file(KEYGROUPS, PACK "Early", EXPANSIONS, PACK "Early/E.xpm");
    bad += expect("a push opens the folder on the screen", is(S_FX_TITLE, "Mid") && send('P', 0) == INSTRUMENTS_OPENED && is(S_FX_LIST_SLOT, "Mid"));
    look_on();
    send('C', 0);
    bad += expect("no folder stays open with the list closed", !look.dir && !look.count && !look.running && !shown_place(0)->count);
    size_t before = seen_count;
    send('I', 1);
    finish();
    bad += expect("a folder is no keygroup, whatever its name", is(S_FX_LIST, "/Early") & is(S_FX_NOTE, "2 KEYGROUPS") & is(S_FX_ITEM + 1, "Inside"));
    bad += expect("a file that cannot be read is tried again", seen_count == before + 3);
    send('F', 2);
    send('R', 0);
    send('R', 0);
    clear_list(&disks.rows);
    disks.dir = opendir(disks.path[disks.depth - 1]);               // as if it were a slow one
    instruments_show();
    bad += expect("a big folder shows that it is being read", is(S_FX_KIND, "wait") & is(S_FX_ROW, "-1") && send('P', 0) == INSTRUMENTS_OPENED);
    finish();
    bad += expect("and then what is in it", !disks.dir && is(S_FX_LIST_SLOT, "Expansions") & is(S_FX_LIST, "/Early") & is(S_FX_ROW, "0"));
    send('F', 0);
    if (rename("root/storage/Expansions", "gone3") != 0) return 1;

    // Before the MPC opened a project, its file tells of the time before.
    put_file("root/data/Settings/MPC/CurrentProject", "<VALUE name=\"lastProjectPath\" val=\"/sdcard/Songs/808.xpj\"/>", 0);
    projects_start();

    // Projects: the newest first, each with a free name for a new version.
    const char *const songs[] = {"root/sdcard/Songs/Alpha.xpj", "root/sdcard/Songs/Alpha 2.xpj", "root/storage/MPC Documents/Projects/Old & \"new\".xpj"};
    for (int i = 0; i < 3; i++) {
        put_file(songs[i], "x", 0);
        struct timespec at[2] = {{1700000000 + i * 60, 0}, {1700000000 + i * 60, 0}};
        if (utimensat(AT_FDCWD, songs[i], at, 0) != 0) return 1;
    }
    put_file("root/sdcard/Songs/Alpha 2_[ProjectData]/Kick.xpj", "x", 0);
    put_file("root/sdcard/Songs/Alpha 7_[ProjectData]/Kick.wav", "x", 0);
    put_file("root/sdcard/Songs/Alphabet 9.xpj", "x", 0);
    put_file("root/sdcard/Songs/808.xpj", "x", 0);
    int listed = send('J', 0) == PROJECTS_THERE;
    char *all = projects_text();
    const char *first = strstr(all, "\"Alphabet 9\""), *second = strstr(all, "\"Old & \"new\"\""), *third = strstr(all, "\"Alpha 2\""), *last = strstr(all, "\"Alpha\"");
    bad += expect("the newest projects come first", listed && first && second && third && last && first < second && second < third && third < last && !strstr(all, "Kick"));
    bad += expect("the next version is one that nothing has", third && strstr(third, "\"/sdcard/Songs/Alpha 8.xpj\"") < last && last && strstr(last, "\"/sdcard/Songs/Alpha 8.xpj\""));
    bad += expect("a number is only a version after a name", strstr(all, "\"/sdcard/Songs/808 2.xpj\"") && strstr(all, "\"/sdcard/Songs/Alphabet 10.xpj\"") && strstr(all, "new\" 2.xpj\""));
    bad += expect("an old note of the open project does not count", !strstr(all, "now =") && !strstr(all, "unsaved"));
    lib_free(all);

    // Expansions: many new projects of a course do not push out the user's own, and demos and templates have their own lists.
    for (int i = 0; i < 25; i++) {
        char name[200];
        snprintf(name, sizeof name, "root/sdcard/Expansions/A Course/B%02d/Lesson %02d.xpj", i, i);
        put_file(name, "x", 0);
    }
    put_file("root/storage/Expansions/Demos/Demos/Trap Demo.xpj", "x", 0);
    put_file("root/storage/Expansions/Demos/Demos/House Demo.xpj", "x", 0);
    put_file("root/sdcard/Expansions/Keys Demos and Templates/Demos/Pop Demo.xpj", "x", 0);
    put_file("root/storage/Expansions/Demos/Templates/House Template.xpj", "x", 0);
    put_file("root/sdcard/Songs/Demos/My Demo.xpj", "x", 0);
    put_file("root/storage/Expansions/Demos/Expansion.xml", "<expansion><title>MPC &amp; Demos</title></expansion>", 0);
    listed = send('J', 0) == PROJECTS_THERE;
    all = projects_text();
    const char *demos = strstr(all, "demos = {"), *templates = strstr(all, "templates = {"), *mine = strstr(all, "\"Alpha\""), *lesson = strstr(all, "\"Lesson ");
    const char *house = strstr(all, "\"House Demo\""), *pop = strstr(all, "\"Pop Demo\""), *trap = strstr(all, "\"Trap Demo\"");
    int lessons = 0;
    for (const char *p = all; (p = strstr(p, "{ \"Lesson ")) != NULL; p++) lessons++;
    bad += expect("projects of expansions come after your own", listed && mine && lesson && demos && mine < lesson && lesson < demos && lessons == 14);
    bad += expect("demos have a list of their own, by name", demos && templates && house && pop && trap && demos < house && house < pop && pop < trap && trap < templates);
    bad += expect("they tell which expansion they are from", house && trap && pop && strstr(house, "from = \"MPC & Demos\"") < pop && strstr(house, "from = \"MPC & Demos\"") &&
                  strstr(pop, "from = \"Keys Demos and Templates\"") && strstr(pop, "from = \"Keys Demos and Templates\"") < trap && strstr(trap, "from = \"MPC & Demos\""));
    bad += expect("your own are from none", strstr(mine, "from = ") > lesson && !strstr(strstr(all, "\"My Demo\""), "from = \"Songs"));
    bad += expect("templates have one too", templates && strstr(templates, "\"House Template\", \"/storage/Expansions/Demos/Templates/House Template.xpj\""));
    bad += expect("a folder Demos of your own is no expansion", strstr(all, "\"My Demo\"") && strstr(all, "\"My Demo\"") < demos);
    lib_free(all);
    if (system("rm -r root/sdcard/Expansions/A\\ Course root/sdcard/Expansions/Keys\\ Demos\\ and\\ Templates root/storage/Expansions/Demos root/sdcard/Songs/Demos") != 0) return 1;

    // A card that takes far longer to go through than there is time: the usual places come first.
    for (int i = 0; i < 8 * 250; i++) {
        char name[200];
        snprintf(name, sizeof name, "root/sdcard/%s%d/Slow/Set %02d/Kit %02d/Far.xpj", i % 8 ? "Many " : "Expansions/Many ", i % 8, i / 8 / 25, i / 8 % 25);
        put_file(name, "x", 0);
    }
    put_file("root/sdcard/Projects/My Song.xpj", "x", 0);
    put_file("root/sdcard/Projects/Album/My Other Song.xpj", "x", 0);
    put_file("root/sdcard/Expansions/A Pack/Demos/Pack Demo.xpj", "x", 0);
    slow_drive = 1;
    asked = 0;
    long long began = now_ms();
    listed = send('J', 0) == PROJECTS_THERE;
    long long took = now_ms() - began;
    slow_drive = 0;
    bad += expect("it does not ask what each folder is", asked == 0);
    all = projects_text();
    demos = strstr(all, "demos = {");
    bad += expect("a slow card shows your own projects and the demos in time", listed && took < USUAL_MS + 1000 && strstr(all, "\"My Song\"") &&
                  strstr(all, "\"My Other Song\"") && demos && strstr(demos, "\"Pack Demo\""));
    lib_free(all);
    if (system("rm -r root/sdcard/Many* root/sdcard/Projects root/sdcard/Expansions/A\\ Pack root/sdcard/Expansions/Many*") != 0) return 1;
    put_file("root/data/Settings/MPC/CurrentProject", "<VALUE name=\"lastProjectPath\" val=\"/storage/MPC Documents/Projects/Old &amp; &quot;new&quot;.xpj\"/>", 0);
    struct timespec later[2] = {{1900000000, 0}, {1900000000, 0}};
    if (utimensat(AT_FDCWD, "root/data/Settings/MPC/CurrentProject", later, 0) != 0) return 1;
    send('J', 0);
    all = projects_text();
    bad += expect("the open project is told", strstr(all, "now = { \"Old & \"new\"\"") && !strstr(all, "unsaved"));
    lib_free(all);
    put_file("root/sdcard/Songs/Full 9998.xpj", "x", 0);
    put_file("root/sdcard/Songs/Full 9999.xpj", "x", 0);
    send('J', 0);
    all = projects_text();
    const char *full = strstr(all, "\"Full 9998\"");
    bad += expect("no version rather than one that is there", full && strstr(full, ", \"\", "));
    unlink("root/sdcard/Songs/Full 9998.xpj");
    unlink("root/sdcard/Songs/Full 9999.xpj");
    lib_free(all);
    put_file("root/data/Settings/MPC/CurrentProject", "<VALUE name=\"lastProjectPath\" val=\"\"/>", 0);
    later[0].tv_sec = later[1].tv_sec = 1900000060;
    if (utimensat(AT_FDCWD, "root/data/Settings/MPC/CurrentProject", later, 0) != 0) return 1;
    send('J', 0);
    all = projects_text();
    bad += expect("and that it has no file yet", !strstr(all, "now =") && strstr(all, "unsaved = true"));
    lib_free(all);

    // The folders of the drives, for the older ones.
    put_file("root/sdcard/Songs/Old \\ 2024/Early.xpj", "x", 0);
    put_file("root/sdcard/Songs/.hidden/Not.xpj", "x", 0);
    put_file("root/sdcard/Songs/Alpha_[AutoSave]/Not.xpj", "x", 0);
    put_file("root/sdcard/Songs/Loop.wav", "x", 0);
    if (symlink("Alpha.xpj", "root/sdcard/Songs/Link.xpj") != 0) return 1;
    bad += expect("no folder before the drives", send('S', 1) == FOLDER_FAILED && send('S', -1) == FOLDER_FAILED);
    int there = send('S', 0) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    int card = folder_number(all, "SD card"), inside = folder_number(all, "Internal storage");
    bad += expect("the drives, each with a number", there && strstr(all, "number = 0,") && card > 0 && inside > 0 && card != inside);
    lib_free(all);
    there = send('S', card) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    int songs_number = folder_number(all, "Songs");
    bad += expect("a folder in a drive", there && songs_number > inside);
    lib_free(all);
    there = send('S', songs_number) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    const char *old = strstr(all, "\"Old \\ 2024\""), *song = strstr(all, "{ \"808\", \"/sdcard/Songs/808.xpj\", \"");
    bad += expect("folders first, then the projects with their paths", there && old && song && old < song && strstr(all, "\"Alpha 2\", \"/sdcard/Songs/Alpha 2.xpj\", \"Nov 14 2023, "));
    bad += expect("and nothing else", !strstr(all, "Not") && !strstr(all, "Link") && !strstr(all, "Loop") && !strstr(all, "Data") && !strstr(all, "AutoSave") && !strstr(all, "hidden"));
    int old_number = folder_number(all, "Old \\ 2024");
    lib_free(all);
    there = send('S', old_number) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    bad += expect("a folder in a folder", there && strstr(all, "\"/sdcard/Songs/Old \\ 2024/Early.xpj\""));
    lib_free(all);
    there = send('S', songs_number) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    bad += expect("a folder keeps its number", there && folder_number(all, "Old \\ 2024") == old_number);
    lib_free(all);
    if (unlink("root/sdcard/Songs/Old \\ 2024/Early.xpj") != 0 || rmdir("root/sdcard/Songs/Old \\ 2024") != 0) return 1;
    bad += expect("one that is gone", send('S', old_number) == FOLDER_FAILED && access(FOLDER_FILE, F_OK) != 0);
    char long_name[260];
    for (int i = 0; i < FOLDER_ROWS + 5; i++) {
        snprintf(long_name, sizeof long_name, "root/sdcard/Many/%0200d.xpj", i);
        put_file(long_name, "x", 0);
    }
    send('S', 0);
    lib_free(lua_text(FOLDER_FILE));
    send('S', card);
    all = lua_text(FOLDER_FILE);
    int many = folder_number(all, "Many");
    lib_free(all);
    there = send('S', many) == FOLDER_THERE;
    all = lua_text(FOLDER_FILE);
    int found = 0;
    for (const char *p = all; (p = strstr(p, "/sdcard/Many/")) != NULL; p++) found++;
    bad += expect("a very full folder", there && found == FOLDER_ROWS);
    lib_free(all);

    // Whether a project is all there.
    char json[30000] = "ACVS\n3.11\nSerialisableProjectData\njson\nLinux\n{\n";
    for (size_t i = strlen(json); i < sizeof json - 3; i++) json[i] = (char)('a' + i * i % 23);
    memcpy(json + sizeof json - 4, "\n}\n", 4);
    mkdir("root/sdcard/Kinds", 0755);
    write_file("root/sdcard/Kinds/Whole.xpj", json, sizeof json - 1);
    write_file("root/sdcard/Kinds/Half.xpj", json, sizeof json / 2);
    if (truncate("root/sdcard/Kinds/Half.xpj", 9000) != 0) return 1;
    write_file("root/sdcard/Kinds/Unfinished.xpj", json, sizeof json / 2);
    put_file("root/sdcard/Kinds/Nothing.xpj", "", 0);
    put_file("root/sdcard/Kinds/Zeros.xpj", "", 0);
    if (truncate("root/sdcard/Kinds/Zeros.xpj", 5000) != 0) return 1;
    put_file("root/sdcard/Kinds/Older.xpj", "<?xml version=\"1.0\"?><MPCVObject></MPCVObject>\n", 0);
    put_file("root/sdcard/Kinds/Gone.xpj", "x", 0);
    listed = send('J', 0) == PROJECTS_THERE;
    all = projects_text();
    int whole = project_in(all, "Whole"), part = project_in(all, "Half");
    bad += expect("projects have numbers", listed && whole > 0 && part > 0 && whole != part);
    bad += expect("a whole one", send('s', whole) == FOLDER_THERE);
    bad += expect("one that was cut off", send('s', part) == FOLDER_FAILED);
    bad += expect("one that was packed but not finished", send('s', project_in(all, "Unfinished")) == FOLDER_FAILED);
    bad += expect("one with nothing in it", send('s', project_in(all, "Nothing")) == FOLDER_FAILED && send('s', project_in(all, "Zeros")) == FOLDER_FAILED);
    bad += expect("one of an older kind is the MPC's to judge", send('s', project_in(all, "Older")) == FOLDER_THERE);
    int gone = project_in(all, "Gone");
    if (unlink("root/sdcard/Kinds/Gone.xpj") != 0) return 1;
    bad += expect("and so is one that is gone", gone > 0 && send('s', gone) == FOLDER_THERE && send('s', 0) == FOLDER_THERE && send('s', 4000) == FOLDER_THERE);
    lib_free(all);

    // The scale of the project that is open.
    int time_now = 1900000100;
    bad += expect("a new project has the MPC's own scale, told once", send('k', 0) == EFFECTS_SCALE && file_is(SCALE_FILE, "return { \"C\", \"Major\" }\n") && !send('k', 0));
    bad += expect("or again when asked", send('k', 1) == EFFECTS_SCALE && !send('k', 0));
    mkdir("root/sdcard/Scales", 0755);
    bad += expect("not while the MPC writes the project", open_one("/sdcard/Scales/One.xpj", ++time_now) && !send('k', 0) && scale_project("One", 100, "Lydian", "F#", 60) && !send('k', 0));
    bad += expect("but once it is there", scale_project("One", 100, "Lydian", "F#", 0) && send('k', 0) == EFFECTS_SCALE && file_is(SCALE_FILE, "return { \"F#\", \"Lydian\" }\n") && !send('k', 0));
    bad += expect("and after each change", scale_project("One", 120, "Blues", "Bb", 0) && send('k', 0) == EFFECTS_SCALE && file_is(SCALE_FILE, "return { \"Bb\", \"Blues\" }\n"));
    int anywhere = 1;
    for (int bytes = 65536 - 700; bytes < 65536 + 100; bytes += 23)
        anywhere = anywhere && scale_project("One", bytes, "Dorian", "A", 0) && send('k', 0) == EFFECTS_SCALE && file_is(SCALE_FILE, "return { \"A\", \"Dorian\" }\n") &&
                   scale_project("One", bytes, "Gypsy", "E", 0) && send('k', 0) == EFFECTS_SCALE && file_is(SCALE_FILE, "return { \"E\", \"Gypsy\" }\n");
    bad += expect("wherever it is in the file", anywhere);
    put_file("root/sdcard/Scales/None.xpj", "<?xml version=\"1.0\"?><MPCVObject></MPCVObject>\n", 0);
    bad += expect("one without a scale", open_one("/sdcard/Scales/None.xpj", ++time_now) && send('k', 0) == EFFECTS_SCALE && file_is(SCALE_FILE, "return { \"\", \"\" }\n") && !send('k', 0));

    // The memory that its samples need.
    mkdir("root/proc", 0755);
    int made = big_sound("Large", "A.wav", 2, 2, 400) && big_sound("Large", "B.wav", 2, 2, 400) && big_sound("Large", "C.mp3", 0, 0, 1) && big_sound("Other", "A.wav", 1, 3, 75);
    put_file("root/sdcard/Scales/Large.xpj", "ACVS\n3.11\nSerialisableProjectData\njson\nLinux\n{\n\"data\": {\n\"mixer\": { \"name\": \"samples\", \"input\": { \"samples\": [] }, \"samples\": [ { \"path\": \"A.wav\" }, { \"path\": \"A.wav\" } ] },\n\"name\": \"samples\", \"tags\": [ \"samples\", \"{\" ],\n\"samples\": [\n"
             "{ \"version\": 1, \"name\": \"a ] \\\" }\", \"path\": \"A.wav\", \"loadImpl\": 0, \"metadata\": { \"tune\": [ 1 ] } },\n{ \"path\": \"B.wav\", \"loadImpl\": 1 },\n"
             "{ \"path\": \"Gone.wav\" },\n{ \"path\": \"C.mp3\", \"loadImpl\": -1 }\n],\n\"tracks\": [ { \"samples\": [ { \"path\": \"A.wav\" } ] } ]\n}\n}\n", 1);
    put_file("root/sdcard/Scales/Other.xpj", "ACVS\n3.11\nSerialisableProjectData\njson\nLinux\n{\n\"data\": {\n\"samples\": [ { \"path\": \"A.wav\" } ]\n}\n}\n", 1);
    listed = send('J', 0) == PROJECTS_THERE;
    all = projects_text();
    int large = project_in(all, "Large"), other = project_in(all, "Other");
    lib_free(all);
    bad += expect("without a word about the memory there is no warning", made && listed && large > 0 && other > 0 && send('s', large) == FOLDER_THERE);
    put_file("root/proc/meminfo", "MemTotal: 2000000 kB\nMemFree: 1 kB\nMemAvailable:  1000000 kB\n", 0);
    bad += expect("nor if there is enough", send('s', large) == FOLDER_THERE);
    put_file("root/proc/meminfo", "MemTotal: 2000000 kB\nMemFree: 1 kB\nMemAvailable:  900000 kB\n", 0);
    bad += expect("a project that needs more", send('s', large) == PROJECT_LARGE && file_is(MEMORY_FILE, "return { 810, 728 }\n") && send('s', other) == FOLDER_THERE);
    bad += expect("the open one makes room", open_one("/sdcard/Scales/Other.xpj", ++time_now) && send('s', large) == FOLDER_THERE);
    bad += expect("but not for itself", open_one("/sdcard/Scales/Large.xpj", ++time_now) && send('s', large) == PROJECT_LARGE && file_is(MEMORY_FILE, "return { 810, 728 }\n"));

    // Many of them.
    for (int i = 0; i < 1500; i++) {
        char path[PATH_MAX];
        snprintf(path, sizeof path, "root/storage/Expansions/Pack %02d/Key %04d.xpm", i % 40, i);
        put_file(path, i % 3 ? XML("Drum", "") : XML("Keygroup", ""), 0);
    }
    send('C', 0);
    send('I', 1);
    finish();
    send('T', 63);
    int rows = line_count();
    bad += expect("a scroll bar for a long list", rows == 40 && is(S_FX_ROW, "6") & is(S_FX_LIST + 6, "/Pack 39") & is(S_FX_BAR, "160 33"));

    bad += test_samples();
    bad += test_nvme_storage();

    for (int i = 0; i < 2 * KINDS; i++) clear_place(&places[i / 2][i % 2]);
    clear_list(&disks.rows);
    char command[PATH_MAX + 20];
    snprintf(command, sizeof command, "rm -r '%s'", folder);
    if (chdir("/") != 0 || system(command) != 0) return 1;
    return bad ? 1 : 0;
}
