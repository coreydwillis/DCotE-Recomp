// Converts and runs a program, as the app does with the game: run CONVERSION TOOLS PROGRAM.exe. CONVERSION is the folder
// of conversion.sh and TOOLS the one with clang and ld.lld. The program's folder is the game folder.
#include "rt32.h"
#include "rt_enh.h"
#include "convert32.h"
#include <limits.h>

void rt_init(const char *image_path);
void rt_run(void);
void rt_cocoa_notice(const char *text);

static void progress(void *ctx, double done) { (void)ctx; fprintf(stderr, "converting: %d%%\n", (int)(done * 100)); }

int main(int argc, char **argv) {
    char why[1400], exe[PATH_MAX], id[32] = {0}, path[PATH_MAX + 32], out[PATH_MAX + 64];
    if (argc != 4 || !realpath(argv[3], exe)) { fprintf(stderr, "usage: run CONVERSION TOOLS PROGRAM.exe\n"); return 2; }
    rt_verbose = getenv("RT_VERBOSE") != NULL;
    rt_headless = getenv("RT_HEADLESS") != NULL;
    rt_mute = getenv("RT_MUTE") != NULL;
    rt_game.name = "Test";
    rt_game.exe = basename(argv[3]);
    if (!dirname_r(exe, rt_game_dir)) { perror(exe); return 1; }
    snprintf(path, sizeof path, "%s/id", argv[1]);
    FILE *f = fopen(path, "r");
    if (!f || !fgets(id, sizeof id, f)) { perror(path); return 1; }
    fclose(f);
    id[strcspn(id, "\n")] = 0;
    snprintf(out, sizeof out, "%s/Converted/%s/game.bundle", rt_game_dir, id);
    W32Convert c = {.exe = exe, .conv_dir = argv[1], .llvm = argv[2], .out = out, .progress = progress, .log = stderr};
    if (!w32_convert(&c, why, sizeof why) || !rt_load_game(out, why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    if (chdir(rt_game_dir)) { perror(rt_game_dir); return 1; }
    snprintf(rt_data_dir, sizeof rt_data_dir, "%s/data-folder", rt_game_dir);
    mkdir(rt_data_dir, 0755);
    d3d9_enh_ui_vs("Test.vsh", 95);
    rt_cocoa_notice("Test");   // drawn over every picture (guest.c, graphics_notice)
    rt_init(exe);
    rt_run();
    return 0;
}
