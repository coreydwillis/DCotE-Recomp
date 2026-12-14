// Call of Cthulhu: Dark Corners of the Earth (GOG release, Engine/CoCMainWin32.exe) on Recomp-Framework win32.
//
// The game runs from its Engine folder (GOG's play task: workingDir "Engine") and opens its data relative to it
// (..\Development, ..\Pc Sound ...). Saves go to Documents\Bethesda\Call of Cthulhu, which maps to the data folder.
//
// The game folder (the one that contains Engine/CoCMainWin32.exe) comes from the second argument
// (`app <exe> <game folder>`) or COCDCOTE_GAME_DIR. The Dark Corners of the Earth Launcher starts the app this way.
// `app --prepare <game folder>` checks the folder and makes the game code for this Mac, and starts nothing: see prepare().
#include "rt32.h"
#include "convert32.h"
#include "enhance.h"
#include "fixes.h"
#include "multiplayer.h"
#include <CommonCrypto/CommonDigest.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define EXE_SHA256 "f562e71e050565775f3bcf0ddbcec07fdac0deda4491ef98c956437ab61b13fe"   // GOG 1189711155

extern char rt_cmdline[1024];
void rt_init(const char *image_path);
void rt_run(void);
void rt_registry_set(const char *key, const char *name, uint32_t type, const void *data, uint32_t size);   // registry.c
void rt_registry_default(const char *key, const char *name, uint32_t type, const void *data, uint32_t size);
void rt_cocoa_screen_size(int *w, int *h);   // cocoa32.m: the main screen in points
void coc_enh_init(void);                     // enhance.c: the enhancement settings (rt_enh.h)

// the names of a copy from another system can have other capital letters
static void fix_case(char *path, size_t n) {
#ifdef __linux__
    rt_fix_case(path, n);
#else
    (void)path; (void)n;
#endif
}

static int is_game_dir(const char *dir) {
    char p[2048];
    snprintf(p, sizeof p, "%s/Engine/CoCMainWin32.exe", dir);
    fix_case(p, sizeof p);
    return access(p, R_OK) == 0;
}

// SHA-256 of an executable as lowercase hex; 0 on a read error. The Windows version of the launcher sets the Large
// Address Aware bit in the header and changes nothing else, so the hash is that of the file without the bit.
static int sha256_file(const char *path, char hex[65]) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    struct stat st;
    if (fstat(fd, &st) != 0) { close(fd); return 0; }
    if (st.st_size <= 0 || st.st_size > (64 << 20)) { close(fd); errno = EFBIG; return 0; }
    size_t size = (size_t)st.st_size, got = 0;
    uint8_t *b = malloc(size);
    if (!b) { close(fd); return 0; }
    while (got < size) {
        ssize_t n = read(fd, b + got, size - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { if (n == 0) errno = EIO; close(fd); free(b); return 0; }
        got += (size_t)n;
    }
    close(fd);
    if (size >= 0x40) {
        size_t pe = b[0x3c] | (size_t)b[0x3d] << 8 | (size_t)b[0x3e] << 16 | (size_t)b[0x3f] << 24;
        if (pe + 0x18 <= size && memcmp(b + pe, "PE\0\0", 4) == 0) b[pe + 0x16] &= (uint8_t)~0x20;
    }
    uint8_t md[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(b, (CC_LONG)size, md);
    free(b);
    for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) snprintf(hex + 2 * i, 3, "%02x", md[i]);
    return 1;
}

// The check of a game folder: 1 when the game can start from dir (the game folder of the GOG release); else
// 0, and why tells the player the problem.
static int game_problem(const char *dir, char *why, size_t n) {
    char p[2048], hex[65];
    int r = snprintf(p, sizeof p, "%s/Engine/CoCMainWin32.exe", dir);
    if (r <= 0 || (size_t)r >= sizeof p) { snprintf(why, n, "The folder path is too long."); return 0; }
    fix_case(p, sizeof p);
    if (access(p, R_OK) != 0) {
        char inner[2048];
        r = snprintf(inner, sizeof inner, "%s/CoCMainWin32.exe", dir);
        if (r > 0 && (size_t)r < sizeof inner && access(inner, R_OK) == 0)
            snprintf(why, n, "This is the Engine folder. Choose the folder that holds it (the game folder).");
        else
            snprintf(why, n, "This folder has no Engine/CoCMainWin32.exe. Choose the game folder of the GOG release "
                             "(the folder that holds the Engine folder).");
        return 0;
    }
    if (!sha256_file(p, hex)) { snprintf(why, n, "Engine/CoCMainWin32.exe cannot be read (%s).", strerror(errno)); return 0; }
    if (strcmp(hex, EXE_SHA256) != 0) {
        snprintf(why, n, "Engine/CoCMainWin32.exe is not the GOG release (its SHA-256 is %s). Only the GOG release is "
                         "supported.", hex);
        return 0;
    }
    return 1;
}

// the app binary (loader) and the Contents folder of the app; 0 on an error, and why has the reason
static int app_paths(char loader[PATH_MAX], char contents[PATH_MAX], char *why, size_t n) {
    char exe[PATH_MAX], macos[PATH_MAX];
    uint32_t len = sizeof exe;
    if (_NSGetExecutablePath(exe, &len) != 0) { snprintf(why, n, "the path of the app is too long"); return 0; }
    if (!realpath(exe, loader)) { snprintf(why, n, "%s: %s", exe, strerror(errno)); return 0; }
    if (!dirname_r(loader, macos) || !dirname_r(macos, contents)) { snprintf(why, n, "%s: %s", loader, strerror(errno)); return 0; }
    return 1;
}

// the conversion ID of the app (Contents/Resources/conversion/id, win32.mk conv_id): 16 hex digits; 0 on an error,
// and why has the reason
static int conv_id(char id[17], char *why, size_t n) {
    char loader[PATH_MAX], contents[PATH_MAX], path[PATH_MAX + 64];
    if (!app_paths(loader, contents, why, n)) return 0;
    int r = snprintf(path, sizeof path, "%s/Resources/conversion/id", contents);
    if (r <= 0 || (size_t)r >= sizeof path) { snprintf(why, n, "the path of the app is too long"); return 0; }
    FILE *f = fopen(path, "r");
    if (!f) { snprintf(why, n, "%s: %s", path, strerror(errno)); return 0; }
    char line[64] = {0};
    int ok = fgets(line, sizeof line, f) != NULL;
    fclose(f);
    line[strcspn(line, "\r\n")] = 0;
    if (!ok || strlen(line) != 16 || strspn(line, "0123456789abcdef") != 16) { snprintf(why, n, "%s is not a conversion ID", path); return 0; }
    memcpy(id, line, 17);
    return 1;
}

// the bundle of the converted game code: <data folder>/Converted/<conversion ID>/game.bundle
static int bundle_path(const char *id, char *out, size_t n) {
    int r = snprintf(out, n, "%s/Converted/%s/game.bundle", rt_data_dir, id);
    return r > 0 && (size_t)r < n;
}

// The game code for this Mac: when the bundle of this conversion ID is missing, the app makes it from the player's
// executable (convert32.h). 1 when the bundle is there; else 0, and why has the reason.
static int ensure_game_code(const char *exe, void (*progress)(void *ctx, double done), void *ctx, atomic_int *cancel,
                            char *why, size_t n) {
    char id[17], bundle[2048], loader[PATH_MAX], contents[PATH_MAX], conv[PATH_MAX + 64], llvm[PATH_MAX + 64], logp[1100];
    if (!conv_id(id, why, n)) return 0;
    if (!bundle_path(id, bundle, sizeof bundle)) { snprintf(why, n, "the data folder path is too long"); return 0; }
    if (access(bundle, R_OK) == 0) return 1;
    if (!app_paths(loader, contents, why, n)) return 0;
    snprintf(conv, sizeof conv, "%s/Resources/conversion", contents);
#ifdef __APPLE__
    snprintf(llvm, sizeof llvm, "%s/Helpers/llvm", contents);
#else
    snprintf(llvm, sizeof llvm, "%s/Helpers", contents);
#endif
    int r = snprintf(logp, sizeof logp, "%s/convert.log", rt_data_dir);
    FILE *log = r > 0 && (size_t)r < sizeof logp ? fopen(logp, "w") : NULL;   // the messages, for a report of a problem
    W32Convert c = {0};
    c.exe = exe;
    c.conv_dir = conv;
    c.llvm = llvm;
    c.loader = loader;
    c.out = bundle;
    c.cancel = cancel;
    c.progress = progress;
    c.progress_ctx = ctx;
    c.log = log;
    if (progress) progress(ctx, 0);
    int ok = w32_convert(&c, why, n);
    if (log) {
        if (!ok) fprintf(log, "convert: %s\n", why);
        fclose(log);
    }
    return ok;
}

// `app --prepare <game folder>`, for the launcher: the game code for the executable of the folder. Standard output has
// "progress <0 to 1>" lines, then "ready" (exit status 0) or "error <reason>" (exit status 1).
static void prepare_progress(void *ctx, double done) {
    (void)ctx;
    printf("progress %.3f\n", done);   // one write for each line: the conversion calls this from other threads
}
static int prepare(const char *dir) {
    char exe[2048], why[1400];
    setvbuf(stdout, NULL, _IOLBF, 0);
    int r = snprintf(exe, sizeof exe, "%s/Engine/%s", dir, rt_game.exe);
    if (r <= 0 || (size_t)r >= sizeof exe) snprintf(why, sizeof why, "the game folder path is too long");
    else if (fix_case(exe, sizeof exe), game_problem(dir, why, sizeof why) && ensure_game_code(exe, prepare_progress, NULL, NULL, why, sizeof why)) {
        puts("ready");
        return 0;
    }
    printf("error %s\n", why);
    return 1;
}

// An error that stops the start: the text goes to the error stream (the log file of rt_log_file when the player
// opened the app from Finder) and into an alert (rt_fatal_alert). Returns the exit status 1.
static int start_error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int start_error(const char *fmt, ...) {
    char msg[1800];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", msg);
    rt_fatal_alert(msg);
    return 1;
}

static void print_progress(void *ctx, double done) {
    int *last = ctx, pct = (int)(done * 100);
    if (pct / 10 != *last / 10 || pct == 100) { fprintf(stderr, "setting up the game: %d%%\n", pct); *last = pct; }
}

int main(int argc, char **argv) {
    rt_verbose = getenv("RT_VERBOSE") != NULL;
    rt_headless = getenv("RT_HEADLESS") != NULL;
    rt_mute = getenv("RT_MUTE") != NULL;
    rt_game.name = "Call of Cthulhu: Dark Corners of the Earth";
    rt_game.exe = "CoCMainWin32.exe";
    rt_game.win_dir = "C:\\Games\\CoCDCoTE\\Engine";
    rt_game.docs_dir = "C:\\Users\\Player\\Documents";
    rt_game.steam_app_id = 0;

    // saves, settings and the registry: ~/Library/Application Support/DCoTE Recomp, or ~/.local/share/dcote-recomp on
    // Linux (the launcher writes the settings file there)
    const char *home = getenv("HOME");
    if (!home || !*home) return start_error("HOME is not set");
#ifdef __APPLE__
    snprintf(rt_data_dir, sizeof rt_data_dir, "%s/Library/Application Support/DCoTE Recomp", home);
#else
    const char *data = getenv("XDG_DATA_HOME");
    if (data && *data == '/') snprintf(rt_data_dir, sizeof rt_data_dir, "%s/dcote-recomp", data);
    else snprintf(rt_data_dir, sizeof rt_data_dir, "%s/.local/share/dcote-recomp", home);
    for (char *p = rt_data_dir + 1; (p = strchr(p, '/')); p++) { *p = 0; mkdir(rt_data_dir, 0700); *p = '/'; }
#endif
    int multiplayer = coc_mp_configure();
    if (multiplayer < 0) return start_error("The multiplayer LAN session or 01 House arena bundle is invalid.");
    if (multiplayer) {
        const char *profile = getenv("DCOTE_MP_PROFILE");
        if (!profile || profile[0] != '/' || strlen(profile) >= sizeof rt_data_dir)
            return start_error("Choose an isolated multiplayer profile folder.");
        strcpy(rt_data_dir, profile);
    }
    if (mkdir(rt_data_dir, 0755) != 0 && errno != EEXIST) return start_error("can't create %s: %s", rt_data_dir, strerror(errno));
    if (argc == 3 && !strcmp(argv[1], "--prepare")) return prepare(argv[2]);
    rt_log_file("game.log");

    // the game folder
    const char *game = NULL;
    if (argc >= 3 && is_game_dir(argv[2])) game = argv[2];
    else if (argc >= 3) return start_error("%s is not the game folder: it has no Engine/CoCMainWin32.exe", argv[2]);
    else if (getenv("COCDCOTE_GAME_DIR")) {
        game = getenv("COCDCOTE_GAME_DIR");
        if (!is_game_dir(game)) return start_error("COCDCOTE_GAME_DIR=%s has no Engine/CoCMainWin32.exe", game);
    }
    if (!game) return start_error("Open the Dark Corners of the Earth Launcher and click Play.");
    char root[1024];
    if (!realpath(game, root)) return start_error("%s: %s", game, strerror(errno));
    snprintf(rt_game_dir, sizeof rt_game_dir, "%s/Engine", root);
    fix_case(rt_game_dir, sizeof rt_game_dir);
    if (chdir(rt_game_dir) != 0) return start_error("can't enter %s: %s", rt_game_dir, strerror(errno));

    // the supported executable only: the runtime loads it from the game folder
    char image[2048], hex[65];
    int r = snprintf(image, sizeof image, "%s/%s", rt_game_dir, rt_game.exe);
    if (r <= 0 || (size_t)r >= sizeof image) return start_error("the game folder path is too long");
    fix_case(image, sizeof image);
    if (!sha256_file(image, hex)) return start_error("can't read %s: %s", image, strerror(errno));
    if (strcmp(hex, EXE_SHA256) != 0) {
        return start_error("Unsupported CoCMainWin32.exe (SHA-256 %s). This build supports only the GOG release "
                           "(SHA-256 " EXE_SHA256 ").", hex);
    }

    // the converted game code (the launcher made it with --prepare; else it is made here)
    char id[17], bundle[2048], why[1400];
    int last = -10;
    if (!ensure_game_code(image, print_progress, &last, NULL, why, sizeof why)) {
        return start_error("The game could not be set up for this computer: %s", why);
    }
    if (!conv_id(id, why, sizeof why)) return start_error("can't read the conversion ID: %s", why);
    if (!bundle_path(id, bundle, sizeof bundle)) return start_error("the data folder path is too long");
    if (!rt_load_game(bundle, why, sizeof why)) return start_error("can't load the game code %s: %s", bundle, why);

    snprintf(rt_cmdline, sizeof rt_cmdline, "\"%s\\%s\"", rt_game.win_dir, rt_game.exe);

    rt_init(image);
    coc_enh_init();
    static const char key[] = "HKEY_CURRENT_USER\\Software\\Bethesda Softworks\\Call Of Cthulhu DCoTE\\Settings";
    // the value GOG's installer writes (goggame-1189711155.script, registryKey2)
    static const char exe_name[] = "CoCMainWin32.exe";
    rt_registry_default(key, "Executable", 1 /* REG_SZ */, exe_name, sizeof exe_name);
    // The video settings CoCDCoTELauncher.exe writes. The game exits ("Please start the launcher app manually")
    // until VideoModeSet is nonzero, and creates its device from ScreenWidth/ScreenHeight/RefreshRate. The mode is
    // the main display's: the Metal Direct3D 9 adapter lists that size (in points, from the same function) at 60 Hz.
    // The size and the language come from the settings file at each start; other values in the registry are kept.
    int sw = 0, sh = 0;
    rt_cocoa_screen_size(&sw, &sh);
    if (sw <= 0 || sh <= 0) return start_error("can't read the main display's size");
    if (coc_cfg.width >= 640 && coc_cfg.height >= 480) { sw = coc_cfg.width; sh = coc_cfg.height; }
#ifndef __APPLE__
    rt_options.width = sw; rt_options.height = sh;   // in the list of display modes, also when it isn't a common size
#endif
    const uint32_t size[2] = {(uint32_t)sw, (uint32_t)sh};
    rt_registry_set(key, "ScreenWidth", 4 /* REG_DWORD */, &size[0], 4);
    rt_registry_set(key, "ScreenHeight", 4, &size[1], 4);
    static const char *const languages[] = {"English", "Deutsch", "Francais"};
    const char *language = languages[coc_cfg.language];
    rt_registry_set(key, "Language", 1, language, (uint32_t)strlen(language) + 1);
    const struct { const char *name; uint32_t v; } dw[] = {
        {"VideoModeSet", 1}, {"RefreshRate", 60},
        {"Adapter", 0}, {"MultisampleMode", 0 /* D3DMULTISAMPLE_NONE */}, {"ActivateSubtitles", 1},
    };
    for (size_t i = 0; i < sizeof dw / sizeof dw[0]; i++)
        rt_registry_default(key, dw[i].name, 4 /* REG_DWORD */, &dw[i].v, 4);
#ifndef __APPLE__
    // the game's own anti-aliasing. macOS has others in its place (d3d9_enhance.m)
    const uint32_t samples = rt_enh && rt_enh->aa ? 1u << rt_enh->aa : 0;   // D3DMULTISAMPLE_TYPE: 0, 2, 4, 8
    rt_registry_set(key, "MultisampleMode", 4, &samples, 4);
#endif
    rt_run();
    return 0;
}
