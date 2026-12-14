// Changes of the game's data, all in memory: the game folder stays as it is.
//   - mods: the files of <game folder>/mods take the place of the files of the game folder, as on Windows, and its
//     Settings/<name>.xml that of the settings XMLs inside the game (as sucklead's DCoTEHook does it)
//   - cheats, skipped intro videos, the Modern key layout for new players
// The offsets of the XMLs and of the scripts come from DCoTEHook, DCoTEPatch and CoCFix: CREDITS.md of the launcher.
#include "rt32.h"
#include "fixes.h"
#include <ctype.h>
#include <strings.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define BASE 0x400000u

// hooks of kernel32.c and imports.c
extern int (*rt_file_overlay)(const char *rel, char *out, size_t n);
extern void (*rt_file_opened)(uint32_t handle, int fd, const char *path, int redirected);
extern void (*rt_file_read)(uint32_t handle, uint64_t offset, uint8_t *bytes, uint32_t n);
extern void (*rt_file_closed)(uint32_t handle);

// ---- mod packs ----
static char mods_dir[1100], dub_dir[1200];
static int file_in(const char *dir, const char *rel, char *out, size_t n) {
    struct stat st;
    int r = snprintf(out, n, "%s/%s", dir, rel);
    if (r <= 0 || (size_t)r >= n) return 0;
#ifdef __linux__
    rt_fix_case(out, n);   // the game and the mod may write the name in another way
#endif
    return stat(out, &st) == 0 && S_ISREG(st.st_mode);
}
// rel: the path in the game folder, for example "Scripts/01_house.bat"
static int overlay(const char *rel, char *out, size_t n) {
    if (!mods_dir[0] || strstr(rel, "..")) return 0;
    // a mod's file comes before the Czech dub's, as on Windows
    return file_in(mods_dir, rel, out, n) || (dub_dir[0] && !strncasecmp(rel, "Pc Sound/", 9) && file_in(dub_dir, rel, out, n));
}

static const struct { const char *name, *root; uint32_t start, range, lead; } xmls[] = {
    {"settings", "DCoTESettings", 2369008, 19290, 0},
    {"LanguageRemap", "LangRemap", 2395928, 635, 0},
    {"Weapons", "WeaponAndDamageData", 2396568, 4011, 0},
    {"SoundData", "SoundData", 2400584, 1341, 0},
    {"PoolSizes", "PoolSizes", 2401936, 17414, 0},
    {"MythosRanking", "MythosRanking", 2419360, 4349, 0},
    {"MusicData", "SoundData", 2423720, 16560, 0},
    {"MemoryLayout", "MemoryLayout", 2440288, 26121, 0},
    {"Materials", "Materials", 2466416, 16939, 0},
    {"Levels", "LevelSettings", 2483360, 34233, 0},
    {"Journal", "Journal", 2517600, 501, 0},
    {"Inventory", "Inventory", 2518112, 11938, 0},
    {"DebugUser", "DebugSettings", 2530056, 75, 0},
    {"DebugScripts", "DebugScripts", 2530136, 7462, 0},
    {"DebugCulling", "DebugCulling", 2537608, 223, 0},
    {"Cinematics", "Cinematics", 2537840, 669, 0},
    {"Category0", "Category", 2538520, 4814, 0},
    {"Category1", "Category", 2543344, 18968, 0},
    {"Category2", "Category", 2562320, 14614, 0},
    {"BonusItem", "BonusItems", 2576944, 1280, 0},
    {"BloodSettings", "BloodData", 2578232, 109, 0},
    {"AnimSettings", "Anim_Settings", 2578352, 17246, 0},
    {"AITacticsSettings", "Tactics_Settings", 2595608, 4880, 0},
    {"AISpeedSettings", "AI_Speed_Settings", 2600496, 18476, 0},
    {"AICharacterTypeSettings", "AI_Settings", 2620320, 40721, 1344},   // the game's text starts `lead` bytes before
};

// the length of the game's own text, checked against the length that the game keeps after it
static uint32_t xml_length(uint32_t at, uint32_t range, uint32_t lead) {
    uint32_t z = 0;
    while (z < range + 8 && rd8(at + z)) z++;
    for (uint32_t l = z + 1; l-- > 0 && l + 4 >= z;)
        if (rd32(at + ((l + lead + 3) & ~3u) - lead) == l + lead) return l;
    return 0;
}
// the first element of the text (after comments) is <root
static int xml_root_is(const char *t, size_t n, const char *root) {
    size_t i = 0, k = strlen(root);
    while (i + 4 <= n) {
        if (!memcmp(t + i, "<!--", 4)) {
            for (i += 4; i + 3 <= n && memcmp(t + i, "-->", 3); i++) { }
            i += 3;
        } else if (t[i] == '<') return i + 1 + k <= n && !memcmp(t + i + 1, root, k);
        else i++;
    }
    return 0;
}
// The game reads its settings line by line into 1024 bytes without a check, and stops at the first empty line: the text
// gets the length of the game's own with lines of spaces, and empty lines get a space.
static int xml_fit(char *t, size_t size, size_t len) {
    size_t line = 0;
    while (size && strchr(" \t\r\n", t[size - 1])) size--;
    for (size_t i = size; i < len; i++) t[i] = (i - size) % 100 == 99 ? '\n' : ' ';
    for (size_t i = 0; i < len; i++) {
        if (t[i] != '\n') continue;
        if (i == line) {
            if (!i) { t[i] = ' '; continue; }
            t[i - 1] = ' ';
        }
        line = i + 1;
    }
    line = 0;
    for (size_t i = 0; i < len; i++) {
        if (t[i] == '\n') line = i + 1;
        else if (i - line >= 1022) return 0;
    }
    return 1;
}
static void import_xmls(void) {
    for (size_t i = 0; i < sizeof xmls / sizeof xmls[0]; i++) {
        char rel[64], path[1300];
        snprintf(rel, sizeof rel, "Settings/%s.xml", xmls[i].name);
        if (!overlay(rel, path, sizeof path)) continue;
        uint32_t at = BASE + xmls[i].start, len = xml_length(at, xmls[i].range, xmls[i].lead);
        if (!len || !xml_root_is(G2H(at), len, xmls[i].root)) { rt_log("[mods] %s skipped: the game has other settings there", rel); continue; }
        FILE *f = fopen(path, "rb");
        if (!f) { rt_log("[mods] %s skipped: it cannot be read", rel); continue; }
        char *buf = malloc((size_t)len + 1);
        size_t size = buf ? fread(buf, 1, (size_t)len + 1, f) : 0;
        fclose(f);
        if (!buf || !size || size > len) rt_log("[mods] %s skipped: the game has room for %u bytes", rel, len);
        else if (!xml_root_is(buf, size, xmls[i].root)) rt_log("[mods] %s skipped: it does not start with <%s>", rel, xmls[i].root);
        else if (!xml_fit(buf, size, len)) rt_log("[mods] %s skipped: it has a line of more than 1022 characters", rel);
        else { memcpy(G2H(at), buf, len); rt_log("[mods] %s loaded (%zu of %u bytes)", rel, size, len); }
        free(buf);
    }
}

// ---- values in the settings XML ----
static char *find_tag(char *at, char *end, const char *tag) {
    size_t n = strlen(tag);
    while (at < end && (at = memchr(at, '<', (size_t)(end - at)))) {
        if (end - at >= 4 && !memcmp(at, "<!--", 4)) {
            for (at += 4; end - at >= 3 && memcmp(at, "-->", 3); at++) { }
            if (end - at < 3) return NULL;
            at += 3;
        } else if ((size_t)(end - at) >= n && !memcmp(at, tag, n)) return at;
        else at++;
    }
    return NULL;
}
static char *find_value(char *start, char *end, const char *tag, size_t *width) {
    char open[48], close[48];
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close, sizeof close, "</%s>", tag);
    char *v = find_tag(start, end, open);
    if (!v) return NULL;
    v += strlen(open);
    char *next = memchr(v, '<', (size_t)(end - v));
    if (!next || (size_t)(end - next) < strlen(close) || memcmp(next, close, strlen(close))) return NULL;
    *width = (size_t)(next - v);
    return v;
}
static void set_value(int on, char *start, char *end, const char *parent, const char *tag, char value) {
    size_t width = 0;
    if (!on) return;
    if (parent) {
        char open[48], close[48];
        snprintf(open, sizeof open, "<%s>", parent);
        snprintf(close, sizeof close, "</%s>", parent);
        start = find_tag(start, end, open);
        end = start ? find_tag(start, end, close) : NULL;
    }
    char *v = start && end ? find_value(start, end, tag, &width) : NULL;
    if (!v || !width) { rt_log("[cheats] <%s> skipped: the settings are different", tag); return; }
    memset(v, ' ', width);
    v[width - 1] = value;
    rt_log("[cheats] <%s> applied", tag);
}

static int bonus_on;
static void settings_xml(void) {
    uint32_t at = BASE + xmls[0].start, len = xml_length(at, xmls[0].range, 0);
    char *s = G2H(at), *end = s + len;
    if (!len || !xml_root_is(s, len, xmls[0].root)) { rt_log("[fixes] the game's settings are different: cheats and intro videos are skipped"); return; }
    set_value(coc_cfg.god, s, end, NULL, "GodMode", '1');
    set_value(coc_cfg.debug_menu, s, end, NULL, "AllowDebugMenu", '1');
    set_value(coc_cfg.dev_continue, s, end, NULL, "ReleaseMode", '0');
    set_value(coc_cfg.reach_arm, s, end, NULL, "UseReachArm", '1');
    set_value(coc_cfg.start_map, s, end, "StartupLoading", "GameStartLevel", ' ');
    set_value(coc_cfg.fly, s, end, "WindowsFlyMode", "StartInFlyMode", '1');
    // the bonus content reads a value that is always 1 (0x4AD496)
    size_t w = 0;
    char *black = find_value(s, end, "StartWithBlackScreen", &w);
    while (black && w && isspace((unsigned char)*black)) { black++; w--; }
    bonus_on = coc_cfg.bonus && black && w && *black == '1';
    if (coc_cfg.bonus && !bonus_on) rt_log("[cheats] bonus content skipped: the settings are different");

    // The intro videos, in a list for each language: <Video>name.xmv</Video>, and <VideoNoSkip> for one that a key does
    // not skip. When all are skipped the game skips its list itself (coc_enh_skip_intro).
    static const struct { int bit; const char *name; } intros[] = {
        {INTRO_LEGAL, "legal"}, {INTRO_BETH_LOGO, "beth_logo"}, {INTRO_HF_LOGO, "hf_logo"},
        {INTRO_WARNING, "warning"}, {INTRO_COC_LOGO, "cocdcote_logo"}};
    static const char *const tags[] = {"Video", "VideoNoSkip"}, *const languages[] = {"", "_french", "_german"};
    if (coc_cfg.intros == INTRO_ALL) return;
    for (size_t i = 0; i < sizeof intros / sizeof intros[0]; i++)
        for (int l = 0; l < 3; l++) for (int t = 0; t < 2; t++) {
            char entry[96], with[96], *e = s;
            int skip = (coc_cfg.intros & intros[i].bit) != 0;
            if (!skip && !(t == 1 && coc_cfg.legal_skip)) continue;
            snprintf(entry, sizeof entry, "<%s>%s%s.xmv</%s>", tags[t], intros[i].name, languages[l], tags[t]);
            snprintf(with, sizeof with, "<Video>%s%s.xmv</Video>", intros[i].name, languages[l]);
            while ((e = find_tag(e, end, entry))) {
                memset(e, ' ', strlen(entry));
                if (!skip) memcpy(e, with, strlen(with));
                e += strlen(entry);
            }
        }
}

// ---- cheats in the code (patches.txt) ----
int coc_cheat_ammo(void) { return coc_cfg.ammo; }
int coc_cheat_film(void) { return coc_cfg.no_film; }
uint32_t coc_bonus_key(void) { return bonus_on ? 0x6413C0u : 0x641478u; }   // "StartWithBlackScreen", "AllContentUnlocked"

// ---- cheats in the level scripts ----
// The scripts are changed while the game reads them. The offsets are those of the GOG archives; every byte is checked.
enum { X_TIME = 1, X_MOVIE = 2 };
static const struct { const char *name; uint32_t size, at; int extra; uint32_t extra_at; } scripts[] = {
    {"01_house.bat", 611051, 594044, 0, 0}, {"02_streets_one.bat", 850661, 833654, 0, 0},
    {"03_streets_two.bat", 1198150, 1181614, 0, 0}, {"04_jail_break.bat", 787062, 770526, 0, 0},
    {"05_streets_three.bat", 823179, 806643, 0, 0}, {"06_refinery.bat", 1405171, 1388635, 0, 0},
    {"07_esoteric_order.bat", 991325, 974318, 0, 0}, {"08_boat.bat", 754408, 737872, 0, 0},
    {"09_reef.bat", 552844, 536308, 0, 0}, {"10_air_filled_tunnels.bat", 959305, 942769, X_TIME, 604310},
    {"misc01_city_of_dreams_01.bat", 334490, 317954, 0, 0}, {"misc01_city_of_dreams_02.bat", 327649, 311113, 0, 0},
    {"misc01_city_of_dreams_03.bat", 385172, 368636, X_MOVIE, 3790}, {"misc02_jacks_office_cutscene.bat", 340639, 323632, 0, 0},
    {"misc03_asylum_cutscene.bat", 322830, 305823, 0, 0}, {"misc03_asylum_cutscene_feds.bat", 374145, 357609, 0, 0},
};
typedef struct { uint32_t at, n; uint8_t b[4]; } Edit;
typedef struct { uint32_t handle; int count; Edit e[11]; } Edits;
static Edits files[32];
static pthread_mutex_t files_mu = PTHREAD_MUTEX_INITIALIZER;

static void add_edit(Edits *x, uint32_t at, const void *b, uint32_t n) {
    Edit *e = &x->e[x->count++];
    e->at = at; e->n = n; memcpy(e->b, b, n);
}
static void add_switch(int fd, Edits *x, uint32_t at, const char *what, const char *file) {
    static const uint8_t zero[6] = {2, 0, 0, 0, 0, 2}, one = 1;
    uint8_t b[6];
    int ok = pread(fd, b, sizeof b, at - 1) == (ssize_t)sizeof b && !memcmp(b, zero, sizeof b);
    if (ok) add_edit(x, at, &one, 1);
    rt_log("[cheats] %s %s for %s", what, ok ? "ready" : "skipped (the script is different)", file);
}
static void double_times(int fd, Edits *x, uint32_t at, const char *file) {
    static const float times[7] = {22, 25, 20, 20, 20, 20, 35};
    uint8_t code[66];
    int ok = pread(fd, code, sizeof code, at - 1) == (ssize_t)sizeof code;
    for (int i = 0; ok && i < 7; i++)
        ok = code[10 * i] == 1 && code[10 * i + 5] == (i == 6 ? 2 : 3) && !memcmp(code + 10 * i + 1, &times[i], 4);
    for (uint32_t i = 0; ok && i < 7; i++) { float t = times[i] * 2; add_edit(x, at + 10 * i, &t, 4); }
    rt_log("[cheats] longer escape times %s for %s", ok ? "ready" : "skipped (the script is different)", file);
}
// A rebuilt archive can move the weapon switch: general\generalprelevelsetup.hfs must be the game's own, apart from its
// three switches.
static uint32_t rebuilt_weapon_switch(const uint8_t *a, uint32_t size) {
    static const char name[] = "scripts\\general\\generalprelevelsetup.hfs";
    enum { SIZE = 5011, FIRST = 1802, WEAPONS = FIRST + 10 };
    uint32_t count, at = 4, found = 0;
    if (size < 4) return 0;
    memcpy(&count, a, 4);
    if (count > (size - at) / 5) return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t n;
        if (size - at < 4) return 0;
        memcpy(&n, a + at, 4);
        at += 4;
        if (!n || n > size - at) return 0;
        const uint8_t *e = a + at;
        if (n >= sizeof name && !strncasecmp((const char *)e, name, sizeof name)) {
            uint64_t h = 14695981039346656037ull;
            if (found || n != SIZE || e[FIRST] > 1 || e[FIRST + 5] > 1 || e[WEAPONS] > 1) return 0;
            for (uint32_t j = 0; j < n; j++) h = (h ^ (j == FIRST || j == FIRST + 5 || j == WEAPONS ? 0 : e[j])) * 1099511628211ull;
            if (h != 0x71208522355A7EE8ull) return 0;
            found = at + WEAPONS;
        }
        at += n;
    }
    return at == size ? found : 0;
}
static void rebuilt_weapons(int fd, Edits *x, off_t size, const char *file) {
    static const uint8_t one = 1;
    if (!coc_cfg.weapons || size <= 0 || size > (64 << 20)) return;
    uint8_t *a = malloc((size_t)size);
    uint32_t at = a && pread(fd, a, (size_t)size, 0) == (ssize_t)size ? rebuilt_weapon_switch(a, (uint32_t)size) : 0;
    if (at && a[at] != one) add_edit(x, at, &one, 1);
    free(a);
    rt_log("[cheats] all weapons %s for %s", at ? "ready" : "skipped (the rebuilt script is different)", file);
}
static void file_opened(uint32_t handle, int fd, const char *path, int redirected) {
    if (coc_lighting_on()) coc_lighting_file(path, redirected);
    int level = coc_cfg.weapons || coc_cfg.difficulty || coc_cfg.cinematics;
    const char *base = strrchr(path, '/');
    if (!base || base - path < 8 || strncasecmp(base - 8, "/Scripts", 8)) return;
    base++;
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        int x_time = (scripts[i].extra & X_TIME) && coc_cfg.escape_time, x_movie = (scripts[i].extra & X_MOVIE) && coc_cfg.end_movie;
        struct stat st;
        Edits x = {0};
        if (strcasecmp(base, scripts[i].name) || !(level || x_time || x_movie) || fstat(fd, &st)) continue;
        if (!redirected && st.st_size == (off_t)scripts[i].size) {
            if (coc_cfg.difficulty) add_switch(fd, &x, scripts[i].at, "difficulty", base);
            if (coc_cfg.cinematics) add_switch(fd, &x, scripts[i].at + 5, "cinematics", base);
            if (coc_cfg.weapons) add_switch(fd, &x, scripts[i].at + 10, "all weapons", base);
            if (x_movie) add_switch(fd, &x, scripts[i].extra_at, "the longer ending", base);
            if (x_time) double_times(fd, &x, scripts[i].extra_at, base);
        } else rebuilt_weapons(fd, &x, st.st_size, base);
        if (!x.count) return;
        x.handle = handle;
        pthread_mutex_lock(&files_mu);
        for (size_t k = 0; k < sizeof files / sizeof files[0]; k++) if (!files[k].count) { files[k] = x; break; }
        pthread_mutex_unlock(&files_mu);
        return;
    }
}
static void file_read(uint32_t handle, uint64_t offset, uint8_t *bytes, uint32_t n) {
    pthread_mutex_lock(&files_mu);
    for (size_t k = 0; k < sizeof files / sizeof files[0]; k++) {
        if (!files[k].count || files[k].handle != handle) continue;
        for (int i = 0; i < files[k].count; i++)
            for (uint32_t j = 0; j < files[k].e[i].n; j++) {
                uint64_t at = (uint64_t)files[k].e[i].at + j;
                if (at >= offset && at < offset + n) bytes[at - offset] = files[k].e[i].b[j];
            }
        break;
    }
    pthread_mutex_unlock(&files_mu);
}
static void file_closed(uint32_t handle) {
    pthread_mutex_lock(&files_mu);
    for (size_t k = 0; k < sizeof files / sizeof files[0]; k++) if (files[k].count && files[k].handle == handle) files[k].count = 0;
    pthread_mutex_unlock(&files_mu);
}

// ---- the default keys ----
// A new player gets the launcher's Modern layout. The game loads saved keys after this table, so they never change.
static void modern_keys(void) {
    static const struct { uint32_t text, from, to; } k[] = {
        {401, 0x2D, 0x1F}, {418, 0x1F, 0x21}, {595, 0x21, 0x2F}, {586, 0x17, 0x0F}, {605, 0x2C, 0x2D}};
    const uint32_t table = BASE + 0x242298u;
    uint32_t at[5];
    for (int i = 0; i < 5; i++) {
        at[i] = 0;
        for (uint32_t r = table; r < table + 29 * 17; r += 17) if (rd32(r + 13) == k[i].text) { at[i] = r; break; }
        if (!at[i] || rd8(at[i] + 4) != 1 || rd32(at[i] + 5) != k[i].from) { rt_log("[fixes] the default keys are the game's own"); return; }
    }
    for (int i = 0; i < 5; i++) wr32(at[i] + 5, k[i].to);
}

void coc_fixes_init(void) {
    struct stat st;
    int r = snprintf(mods_dir, sizeof mods_dir, "%s/../mods", rt_game_dir);
    if (r <= 0 || (size_t)r >= sizeof mods_dir || stat(mods_dir, &st) || !S_ISDIR(st.st_mode)) mods_dir[0] = 0;
    if (mods_dir[0]) {
        char imported[1300];
        rt_log("[mods] %s", mods_dir);
        if (coc_cfg.czech) {
            // the launcher puts the player's own copy there, and the marker last
            snprintf(dub_dir, sizeof dub_dir, "%s/.VoicePacks/Czech", mods_dir);
            if (!file_in(dub_dir, ".imported", imported, sizeof imported)) dub_dir[0] = 0;
            rt_log("[mods] the Czech dub %s", dub_dir[0] ? "is on" : "is not there");
        }
        import_xmls();
        rt_file_overlay = overlay;
    }
    settings_xml();
    modern_keys();
    coc_lighting_init();
    if (coc_lighting_on() || coc_cfg.weapons || coc_cfg.difficulty || coc_cfg.cinematics || coc_cfg.escape_time || coc_cfg.end_movie) {
        rt_file_opened = file_opened;
        rt_file_read = file_read;
        rt_file_closed = file_closed;
    }
}
