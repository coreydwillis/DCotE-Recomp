// Runs a translated program: run GAME.so PROGRAM.exe. The program's folder is the game folder.
#include "rt32.h"
#include "rt_enh.h"
#include <limits.h>

void rt_init(const char *image_path);
void rt_run(void);

int main(int argc, char **argv) {
    char why[512], exe[PATH_MAX];
    if (argc != 3 || !realpath(argv[2], exe)) { fprintf(stderr, "usage: run GAME.so PROGRAM.exe\n"); return 2; }
    rt_verbose = getenv("RT_VERBOSE") != NULL;
    rt_headless = getenv("RT_HEADLESS") != NULL;
    rt_mute = getenv("RT_MUTE") != NULL;
    rt_game.name = "Test";
    rt_game.exe = basename(argv[2]);
    if (!rt_load_game(argv[1], why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    if (!dirname_r(exe, rt_game_dir) || chdir(rt_game_dir)) { perror(rt_game_dir); return 1; }
    snprintf(rt_data_dir, sizeof rt_data_dir, "%s/data-folder", rt_game_dir);
    mkdir(rt_data_dir, 0755);
    d3d9_enh_ui_vs("Test.vsh", 95);
    rt_init(exe);
    rt_run();
    return 0;
}
