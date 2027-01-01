// The options and fixes of the Windows version of the Dark Corners of the Earth Launcher (CoCHD.asi), for this version
// of the game. fixes.c has the code; patches.txt has the places in the game where it runs. The launcher writes these
// settings to Enhancements.cfg, next to the settings of rt_enh.h (enhance.c reads and writes the file).
#pragma once
#include <stddef.h>
#include <stdint.h>

// the intro videos that are skipped (skip_intro_videos)
enum { INTRO_LEGAL = 1, INTRO_BETH_LOGO = 2, INTRO_HF_LOGO = 4, INTRO_WARNING = 8, INTRO_COC_LOGO = 16, INTRO_ALL = 31,
       INTRO_RECOMMENDED = INTRO_LEGAL | INTRO_BETH_LOGO };

typedef struct CocCfg {
    // display
    int32_t width, height;          // the resolution; 0: that of the screen
    int32_t windowed;               // 0: full screen; 1: a window
    int32_t vsync;
    int32_t fps;                    // the highest frame rate
    int32_t pillarbox;              // videos in 4:3 with black bars
    int32_t cursor;                 // the size of the pointer in percent; 0: from the height of the screen
    int32_t xbox_brightness;
    int32_t fov;                    // percent
    // graphics
    int32_t glow;                   // the glow around lamps
    int32_t xbox_lighting;          // the scenery and objects
    int32_t character_lighting;     // 0: as xbox_lighting; 1: PC; 2: Xbox
    int32_t character_specular;     // percent
    // accessibility
    int32_t sub_color;              // 0xRRGGBB; -1: the game's
    int32_t sub_size, sub_back;     // percent
    int32_t shake, flashes, distortion, drift;   // percent of what the game does
    // mouse and controller
    int32_t modern_mouse;
    int32_t sensitivity;            // hundredths (200: 2.00, the scale of Counter-Strike)
    int32_t pad, pad_look, pad_invert, pad_rumble, pad_lean;   // pad_look: degrees per second
    int32_t pad_deadzone, pad_curve, pad_rumble_strength;      // percent (15, 100, 100)
    int32_t pad_gyro;               // 0 off, 1 lean by tilting, 2 aim, 3 aim only while the left trigger is held
    int32_t pad_gyro_sens, pad_gyro_invert;   // percent (100); 1: lean the other way
    int32_t pad_bind[12];           // what each button does: PAD_ACT_ of pad_bindings.h; the buttons in the order of PAD_BTN_
    int32_t pad_touchpad;           // PlayStation touchpad: 0 nothing, 1 its two halves are buttons
    int32_t pad_touchpad_left, pad_touchpad_right;   // TOUCHPAD_ACT_ of touchpad_buttons.h (1 Back, 2 Start)
    // game
    int32_t language;               // 0 English, 1 German, 2 French
    int32_t czech;                  // 1: the voices of the Czech dub, from mods/.VoicePacks/Czech
    int32_t time24, legal_skip;
    int32_t intros;                 // INTRO_ bits of the videos to skip
    int32_t body_fade;              // seconds; -1: the game's own timing; 0: bodies stay
    int32_t loading;                // seconds; -1: until a button is pressed; 0: the game's own timing
    // cheats
    int32_t god, ammo, weapons, escape_time, difficulty, cinematics, bonus, end_movie, debug_menu, dev_continue,
            fly, reach_arm, start_map;
} CocCfg;
extern CocCfg coc_cfg;

typedef struct CocCfgKey { const char *key; size_t off; int32_t min, max, def; } CocCfgKey;
extern const CocCfgKey coc_cfg_keys[];
extern const size_t coc_cfg_nkeys;

// After rt_init and the settings: the fixes that change the game's data.
void coc_fixes_init(void);
// lighting.c
int coc_lighting_on(void);
void coc_lighting_init(void);
void coc_lighting_file(const char *path, int redirected);

// for the controller (pad.c)
double coc_look_base(void);         // the game's own radians per (mouse count x look scale)
float coc_look_mul(void);           // the look scale in use
int coc_in_play(void);              // the player looks around
int coc_menu_open(void);            // a menu is on the screen
int coc_inverts_mouse(void);        // the game's own Invert Mouse option
void coc_walk(int on, float x, float y, double speed);   // the direction and speed that the stick gives
void coc_lean(float amount);        // -1 to 1; 0: the game's own lean
void coc_rumble(uint16_t *low, uint16_t *high);
int coc_pad_loading_keys(void);     // pad.c: bit 0 continue, bit 1 next hint
