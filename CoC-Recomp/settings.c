// The settings of fixes.h: their keys in Enhancements.cfg, their ranges and their defaults. The defaults are those of the
// Windows version of the launcher.
#include "fixes.h"

CocCfg coc_cfg;

#define KEY(name, field, min, max, def) {name, offsetof(CocCfg, field), min, max, def}
#define CHEAT(name, field) KEY("cheat_" name, field, 0, 1, 0)
const CocCfgKey coc_cfg_keys[] = {
    KEY("resolution_width", width, 0, 16384, 0),
    KEY("resolution_height", height, 0, 16384, 0),
    KEY("windowed", windowed, 0, 1, 0),
    KEY("vsync", vsync, 0, 1, 1),
    KEY("frame_rate", fps, 30, 240, 60),
    KEY("pillarbox_videos", pillarbox, 0, 1, 1),
    KEY("cursor_size", cursor, 0, 800, 0),
    KEY("xbox_brightness", xbox_brightness, 0, 1, 0),
    KEY("field_of_view_percent", fov, 50, 160, 100),
    KEY("lamp_glow", glow, 0, 1, 1),
    KEY("xbox_lighting", xbox_lighting, 0, 1, 0),
    KEY("character_lighting", character_lighting, 0, 2, 0),
    KEY("character_specular", character_specular, 0, 100, 100),
    KEY("subtitle_color", sub_color, -1, 0xFFFFFF, -1),
    KEY("subtitle_size_percent", sub_size, 50, 200, 100),
    KEY("subtitle_background", sub_back, 0, 100, 80),
    KEY("screen_shake", shake, 0, 100, 100),
    KEY("flashes", flashes, 0, 100, 100),
    KEY("view_distortion", distortion, 0, 100, 100),
    KEY("control_drift", drift, 0, 100, 100),
    KEY("modern_mouse", modern_mouse, 0, 1, 1),
    KEY("mouse_sensitivity", sensitivity, 10, 1000, 200),
    KEY("controller", pad, 0, 1, 1),
    KEY("controller_look_speed", pad_look, 60, 400, 200),
    KEY("controller_invert", pad_invert, 0, 1, 0),
    KEY("controller_rumble", pad_rumble, 0, 1, 1),
    KEY("controller_analog_lean", pad_lean, 0, 1, 0),
    KEY("language", language, 0, 2, 0),
    KEY("czech_voices", czech, 0, 1, 0),
    KEY("save_time_24h", time24, 0, 1, 1),
    KEY("skip_legal_video", legal_skip, 0, 1, 1),
    KEY("skip_intro_videos", intros, 0, INTRO_ALL, INTRO_RECOMMENDED),
    KEY("body_fade_seconds", body_fade, -1, 900, 300),
    KEY("loading_screen_time", loading, -1, 20, 10),
    CHEAT("god_mode", god),
    CHEAT("infinite_ammo", ammo),
    CHEAT("all_weapons", weapons),
    CHEAT("double_escape_time", escape_time),
    CHEAT("unlock_difficulty", difficulty),
    CHEAT("unlock_cinematics", cinematics),
    CHEAT("unlock_bonus_content", bonus),
    CHEAT("extended_end_movie", end_movie),
    CHEAT("no_film_effects", no_film),
    CHEAT("debug_menu", debug_menu),
    CHEAT("dev_continue", dev_continue),
    CHEAT("start_in_fly_mode", fly),
    CHEAT("reach_arm", reach_arm),
    CHEAT("pick_start_map", start_map),
};
const size_t coc_cfg_nkeys = sizeof coc_cfg_keys / sizeof coc_cfg_keys[0];
