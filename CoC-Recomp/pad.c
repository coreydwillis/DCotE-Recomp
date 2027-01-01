// Controller input through SDL3, with the layout of the Windows version of the Dark Corners of the Earth Launcher.
//
// The PC version of the game reads only the keyboard and the mouse (DirectInput). This file reads the first connected
// controller and gives the game the keys and mouse buttons that the player's own key configuration has for each action.
//
//   Left stick      walk, with the speed of the tilt   Right stick     look around
//   A (south)       Action                             B (east)        Crouch
//   X (west)        Reload                             Y (north)       Jump
//   Left shoulder   Quick Heal                         Right shoulder  next weapon
//   Left trigger    Aim                                Right trigger   Fire
//   Left stick      analog lean on and off (option)    Right stick     Sneak
//   D-pad up, down  Skip Scene, Hide/Show Weapon       D-pad sides     Lean Left, Lean Right
//   Back            Inventory
//   Gyro (option)   a controller with a gyroscope (DualShock 4, DualSense): tilt to lean, or turn to aim; see gyro.h
//   Start           Escape (pause menu, back in menus)
// The actions are those of act_text in play(). In menus the sticks move the pointer, the D-pad gives the arrow keys, and
// A is Return after the D-pad and a click after the pointer.
//
// Key configuration: Options/Configuration.Data of the game (its first 32-bit value is the file size; the table
// comes after the other options), or the game's default table (0x642298) before the file exists. Both have 17-byte records {u32 action, u8 device,
// u32 code, u32 flags, u32 name}: device 1 is the keyboard and code a DirectInput key (DIK); device 0 is the mouse and
// code 6 to 9 a button, 2 the wheel down, 5 the wheel up. name is the number of the action's text.
#include "rt32.h"
#include "rt_enh.h"
#include "fixes.h"
#include "gyro.h"
#include "pad_bindings.h"
#include "touchpad_buttons.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

void rt_dinput_pad_key(uint8_t dik, int down);              // dinput8.c
void rt_dinput_pad_mouse(int dx, int dy, int buttons);
void rt_dinput_pad_wheel(int dz);

enum { T_FWD = 400, T_BACK = 401, T_LEFT = 402, T_RIGHT = 403, T_AIM = 411, T_FIRE = 413, T_LEANL = 416, T_LEANR = 417,
       T_INVENTORY = 586, MAX_TEXT = 640 };
#define DIK_ESCAPE 0x01
#define DIK_RETURN 0x1C
#define DIK_UP     0xC8
#define DIK_LEFT   0xCB
#define DIK_RIGHT  0xCD
#define DIK_DOWN   0xD0
#define DEADZONE   0.24
#define CURVE      2.0
#define SNAP       0.27          // straight ahead or sideways within 15 degrees
#define POLL_NS    4000000       // at most one update for each 4 ms

static const int weapon_texts[8] = {600, 601, 599, 597, 598, 603, 602, 604};   // the slots 1 to 8

static struct { uint8_t set, dev; uint32_t code; } binds[MAX_TEXT];
static int binds_from = -1;      // 0: the game's table, 1: the player's file
static struct timespec binds_mtime;
static int sdl_state;            // 0 not started, 1 running, -1 SDL_Init failed
static SDL_Gamepad *pad;
static Gyro motion;
static int has_motion, motion_on, motion_logged, motion_fail_logged;   // the open controller has a gyroscope and an accelerometer; their reports are on
static uint8_t keys[256], held[256];
static int buttons, held_buttons;
static uint32_t now_buttons, prev_buttons;
static TouchpadButtons touch;
// The buttons that can be rebound, in the order of PAD_BTN_, and the game action (its text id) of each PAD_ACT_
static const SDL_GamepadButton bind_button[PAD_BTN_COUNT] = {
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_BACK,
    SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
// the buttons a touchpad half can be, in the order of TOUCHPAD_ACT_
static const SDL_GamepadButton touchpad_button[TOUCHPAD_ACT_COUNT] = {
    SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
    SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
static double move_x, move_y;
static int lean_mode, menu_keys, weapon_slot, pulse_text, view_inventory;
static uint32_t pulse_until, view_pressed, menu_dpad, menu_pulse_end, menu_next_pulse, rumble_ms;
static uint16_t rumble_low, rumble_high;
static uint64_t last_ns, last_detect_ns, last_binds_ns;

static int is_record(const uint8_t *r) {
    uint32_t action, text;
    memcpy(&action, r, 4);
    memcpy(&text, r + 13, 4);
    return action < 256 && r[4] <= 2 && text >= 100 && text < 2000;
}
static void add_binds(const uint8_t *r, size_t n) {
    memset(binds, 0, sizeof binds);
    for (; n >= 17; r += 17, n -= 17) {
        uint32_t text, code;
        memcpy(&code, r + 5, 4);
        memcpy(&text, r + 13, 4);
        if (text >= MAX_TEXT || binds[text].set || !code || code > 0xFF) continue;   // the first record is the primary key
        binds[text].set = 1;
        binds[text].dev = r[4];
        binds[text].code = code;
    }
}
static void binds_load(void) {
    char p[1200];
    struct stat st;
    snprintf(p, sizeof p, "%s/Bethesda/Call of Cthulhu/Options/Configuration.Data", rt_data_dir);
    int there = stat(p, &st) == 0;
    if (there && binds_from == 1 && st.st_mtimespec.tv_sec == binds_mtime.tv_sec && st.st_mtimespec.tv_nsec == binds_mtime.tv_nsec) return;
    if (there) {
        uint8_t b[4096];
        uint32_t size = 0;
        FILE *f = fopen(p, "rb");
        size_t n = f ? fread(b, 1, sizeof b, f) : 0;
        if (f) fclose(f);
        if (n >= 4) memcpy(&size, b, 4);
        size_t at = 8, end = 0;                             // the table: the first run of at least 18 records
        for (; n < sizeof b && size == n && at + 18 * 17 <= n; at++) {
            for (end = at; end + 17 <= n && is_record(b + end); end += 17) { }
            if (end - at >= 18 * 17) break;
            end = 0;
        }
        if (end) {
            add_binds(b + at, end - at);
            binds_mtime = st.st_mtimespec;
            binds_from = 1;
            rt_log("[pad] the keys of %s", p);
            return;
        }
    }
    if (binds_from >= 0) return;
    add_binds(G2H(0x642298u), 29 * 17);
    binds_from = 0;
    rt_log("[pad] the game's default keys");
}

static void hold(int text) {
    if (text <= 0 || text >= MAX_TEXT || !binds[text].set) return;
    uint32_t code = binds[text].code;
    if (binds[text].dev == 1) keys[code] = 1;
    else if (code >= 6 && code <= 9) buttons |= 1 << (code - 6);
}
// the wheel has single steps: only on the press
static void press(int text) {
    if (text > 0 && text < MAX_TEXT && binds[text].set && binds[text].dev == 0 && (binds[text].code == 2 || binds[text].code == 5))
        rt_dinput_pad_wheel(binds[text].code == 5 ? 120 : -120);
    else hold(text);
}
// makes the held keys and buttons those of keys and buttons, and adds mouse movement
static void apply(int dx, int dy) {
    for (int k = 1; k < 256; k++)
        if (keys[k] != held[k]) { held[k] = keys[k]; rt_dinput_pad_key((uint8_t)k, keys[k]); }
    if (dx || dy || buttons != held_buttons) rt_dinput_pad_mouse(dx, dy, buttons);
    held_buttons = buttons;
}
static void rest(void) {
    memset(keys, 0, sizeof keys);
    buttons = 0;
    move_x = move_y = 0;
    lean_mode = 0;
    coc_lean(0.0f);
    coc_walk(0, 1.0f, 1.0f, 1.0);
    apply(0, 0);
}
static void close_pad(void) {
    if (pad) { SDL_CloseGamepad(pad); pad = NULL; has_motion = motion_on = 0; gyro_reset(&motion); rest(); }
}
static void open_first_pad(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    if (!ids) { rt_log("[pad] SDL_GetGamepads failed: %s", SDL_GetError()); return; }
    for (int i = 0; i < n && !pad; i++) {
        pad = SDL_OpenGamepad(ids[i]);
        if (!pad) rt_log("[pad] SDL_OpenGamepad failed: %s", SDL_GetError());
        else {
            rt_log("[pad] controller connected: %s", SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "(no name)");
            has_motion = SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO) && SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL);
            motion_on = 0;   // the sensors are switched on only while a gyro mode is chosen (coc_pad_poll)
            gyro_reset(&motion);
            motion_logged = 0;
            rt_log("[pad] gyro %s", has_motion ? "available" : "not available on this controller");
        }
    }
    SDL_free(ids);
    prev_buttons = ~0u;                                     // a button that is already down doesn't count
}
static int start(void) {
    if (sdl_state == 0) {
        if (!SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1")) {
            rt_log("[pad] SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS) failed: %s; controllers are not available", SDL_GetError());
            sdl_state = -1;
            return 0;
        }
        sdl_state = SDL_Init(SDL_INIT_GAMEPAD) ? 1 : -1;
        if (sdl_state == 1) SDL_SetGamepadEventsEnabled(false);   // the state is read directly; no event queue
        else rt_log("[pad] SDL_Init(SDL_INIT_GAMEPAD) failed: %s; controllers are not available", SDL_GetError());
    }
    return sdl_state == 1;
}

static int down(SDL_GamepadButton b) { return (now_buttons >> b) & 1; }
static int pressed(SDL_GamepadButton b) { return (now_buttons & ~prev_buttons) >> b & 1; }
// whether a button that is set to the action is down, or has just gone down
static int act_down(int act) {
    for (int i = 0; i < PAD_BTN_COUNT; i++) if (pad_bindings_clean(i, coc_cfg.pad_bind[i]) == act && down(bind_button[i])) return 1;
    return 0;
}
static int act_pressed(int act) {
    for (int i = 0; i < PAD_BTN_COUNT; i++) if (pad_bindings_clean(i, coc_cfg.pad_bind[i]) == act && pressed(bind_button[i])) return 1;
    return 0;
}
static double axis(SDL_GamepadAxis a) { double v = SDL_GetGamepadAxis(pad, a); return v < 0 ? v / 32768.0 : v / 32767.0; }
static double pad_deadzone(void) {
    int p = coc_cfg.pad_deadzone;
    if (p < 5) p = 5;
    if (p > 60) p = 60;
    return p / 100.0;
}
static double pad_curve(void) {
    int p = coc_cfg.pad_curve;
    if (p < 100) p = 100;
    if (p > 300) p = 300;
    return p / 100.0;
}
// the strength after the dead zone and the curve, 0 to 1, and the direction
static double shape(double x, double y, double *nx, double *ny) {
    double dz = pad_deadzone(), cv = pad_curve();
    double m = sqrt(x * x + y * y);
    if (m < dz) { *nx = *ny = 0; return 0; }
    *nx = x / m; *ny = y / m;
    return pow(((m > 1 ? 1 : m) - dz) / (1 - dz), cv);
}

static void walk_and_lean(double lx, double ly) {
    double dz = pad_deadzone();
    float lean = 0.0f, dir_x = 1.0f, dir_y = 1.0f;
    double speed = 1.0;
    int dir_on = 0;
    if (!coc_cfg.pad_lean) lean_mode = 0;
    else if (pressed(SDL_GAMEPAD_BUTTON_LEFT_STICK)) lean_mode = !lean_mode;
    if (lean_mode) {
        double side = fabs(lx);
        if (side > dz) {
            double tilt = (side - dz) / (1.0 - dz);
            lean = (float)(lx < 0 ? -tilt : tilt);
            hold(lx < 0 ? T_LEANL : T_LEANR);
        }
        lx = 0.0;
    }
    if (lean == 0.0f && coc_cfg.pad_gyro == 1 && motion_on) {      // gyro lean: tilt the controller sideways
        double g = gyro_lean_amount(motion.roll_deg, coc_cfg.pad_gyro_sens / 100.0, coc_cfg.pad_gyro_invert);
        if (g != 0.0) { lean = (float)g; hold(g < 0 ? T_LEANL : T_LEANR); }
    }
    double m = sqrt(lx * lx + ly * ly);
    if (m >= dz) {
        // The speed follows the tilt. The circle of the stick becomes a square, so a full diagonal is as fast as two keys.
        double f = ((m > 1 ? 1 : m) - dz) / (1.0 - dz), nx = fabs(lx / m), ny = fabs(ly / m), big = nx > ny ? nx : ny;
        double fx = nx / big * f, fy = ny / big * f;
        if (fx < fy * SNAP) fx = 0;
        else if (fy < fx * SNAP) fy = 0;
        if (fy > 0.08) hold(ly > 0 ? T_FWD : T_BACK);
        if (fx > 0.08) hold(lx > 0 ? T_RIGHT : T_LEFT);
        if (fx > 0.08 || fy > 0.08) {
            big = fx > fy ? fx : fy;
            dir_x = (float)(fx / big);
            dir_y = (float)(fy / big);
            dir_on = 1;
            speed = 0.2 + 0.8 * f;
        }
    }
    coc_lean(lean);
    coc_walk(dir_on, dir_x, dir_y, speed);
}
static void play(uint32_t now) {
    static const int act_text[PAD_ACT_COUNT] = {0, 418, 410, 424, 408, 585, T_INVENTORY, 526, 566, 605, T_LEANL, T_LEANR, 0};
    for (int i = 0; i < PAD_BTN_COUNT; i++) {
        int text = act_text[pad_bindings_clean(i, coc_cfg.pad_bind[i])];
        if (pressed(bind_button[i])) press(text);
        else if (down(bind_button[i])) hold(text);
    }
    if (act_pressed(PAD_ACT_INVENTORY)) { view_inventory = 1; view_pressed = now; }
    else if (now - view_pressed > 1000) view_inventory = 0;
    if (axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 0.35) hold(T_AIM);
    if (axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 0.35) hold(T_FIRE);
    if (act_pressed(PAD_ACT_NEXT_SLOT)) {                   // the key of the next slot; the game skips an empty slot
        weapon_slot = (weapon_slot + 1) % 8;
        pulse_text = weapon_texts[weapon_slot];
        pulse_until = now + 120;
    }
    if (pulse_text && (int32_t)(pulse_until - now) > 0) hold(pulse_text);
}
static void menu(uint32_t now) {
    static const struct { SDL_GamepadButton button; uint8_t dik; } arrows[4] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, DIK_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, DIK_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, DIK_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, DIK_RIGHT}};
    uint32_t dpad = 0;
    for (int i = 0; i < 4; i++) if (down(arrows[i].button)) dpad |= 1u << i;
    if (dpad) {                                             // one step for a press, then repeated while it is held
        if (dpad != menu_dpad) { menu_pulse_end = now + 60; menu_next_pulse = now + 400; }
        else if ((int32_t)(now - menu_next_pulse) >= 0) { menu_pulse_end = now + 60; menu_next_pulse = now + 120; }
        for (int i = 0; i < 4; i++) if ((dpad >> i & 1) && (int32_t)(menu_pulse_end - now) > 0) keys[arrows[i].dik] = 1;
        menu_keys = 1;
    }
    menu_dpad = dpad;
    if (view_inventory && act_pressed(PAD_ACT_INVENTORY)) press(T_INVENTORY);   // it opened the inventory, so it closes it
    else if (view_inventory && act_down(PAD_ACT_INVENTORY)) hold(T_INVENTORY);
    if (down(SDL_GAMEPAD_BUTTON_SOUTH)) { if (menu_keys) keys[DIK_RETURN] = 1; else buttons |= 1; }
}
static uint16_t scale_rumble(uint16_t v, int pct) {
    if (pct <= 0) return 0;
    uint32_t s = ((uint32_t)v * (uint32_t)pct + 50u) / 100u;
    return s > 0xFFFFu ? 0xFFFFu : (uint16_t)s;
}
static void rumble(uint32_t now) {
    uint16_t low = 0, high = 0;
    if (coc_cfg.pad_rumble && coc_in_play()) {
        coc_rumble(&low, &high);
        int pct = coc_cfg.pad_rumble_strength;
        if (pct < 0) pct = 0;
        if (pct > 200) pct = 200;
        low = scale_rumble(low, pct);
        high = scale_rumble(high, pct);
    }
    if (low == rumble_low && high == rumble_high && (!(low | high) || now - rumble_ms < 100)) return;
    rumble_low = low; rumble_high = high; rumble_ms = now;
    SDL_RumbleGamepad(pad, low, high, low | high ? 250 : 0);
}

// enhance.c's input hook: once for each keyboard read of the game
void coc_pad_poll(void) {
    if (!coc_cfg.pad) { close_pad(); return; }
    uint64_t t = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (t - last_ns < POLL_NS || !start()) return;
    double dt = last_ns ? (double)(t - last_ns) * 1e-9 : 0.0;
    if (dt > 0.1) dt = 0.1;
    last_ns = t;
    uint32_t now = (uint32_t)(t / 1000000u);
    SDL_UpdateGamepads();
    if (pad && !SDL_GamepadConnected(pad)) { rt_log("[pad] controller disconnected"); close_pad(); }
    if (!pad && t - last_detect_ns >= 1000000000u) { last_detect_ns = t; open_first_pad(); }
    if (!pad) return;
    if (t - last_binds_ns >= 2000000000u || binds_from < 0) { last_binds_ns = t; binds_load(); }

    now_buttons = 0;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && b < 32; b++) if (SDL_GetGamepadButton(pad, (SDL_GamepadButton)b)) now_buttons |= 1u << b;
    if (coc_cfg.pad_touchpad == 1 && SDL_GetNumGamepadTouchpads(pad) > 0) {    // a click on a half of the touchpad is a button
        bool finger = false;
        float fx = 0, fy = 0, fp = 0;
        if (!SDL_GetGamepadTouchpadFinger(pad, 0, 0, &finger, &fx, &fy, &fp)) finger = false;
        int side = touchpad_buttons_update(&touch, SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_TOUCHPAD), finger, (int)(fx * (TOUCHPAD_WIDTH - 1)));
        int act = side == TOUCHPAD_LEFT ? coc_cfg.pad_touchpad_left : side == TOUCHPAD_RIGHT ? coc_cfg.pad_touchpad_right : 0;
        if (act > 0 && act < TOUCHPAD_ACT_COUNT) now_buttons |= 1u << touchpad_button[act];
    } else touchpad_buttons_reset(&touch);
    if (has_motion && (coc_cfg.pad_gyro != 0) != motion_on) {     // the reports cost battery on a wireless pad, so only while it's used
        int want = coc_cfg.pad_gyro != 0;
        bool g = SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, want);      // both, whatever the first one does
        bool a = SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, want);
        if (g && a) {
            motion_on = want;
            gyro_reset(&motion);
            motion_logged = 0;
            motion_fail_logged = 0;
        } else if (!motion_fail_logged) {     // it is tried again on the next update; say so once
            motion_fail_logged = 1;
            rt_log("[pad] gyro: could not switch the sensors %s: %s", want ? "on" : "off", SDL_GetError());
        }
    }
    if (has_motion && motion_on) {
        float gv[3], av[3];
        if (SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, gv, 3) && SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, av, 3)) {
            gyro_update(&motion, gv, av, dt);
            if (coc_cfg.pad_gyro && !motion_logged) { motion_logged = 1; rt_log("[pad] gyro mode %d, first sample gyro %.3f %.3f %.3f accel %.2f %.2f %.2f", (int)coc_cfg.pad_gyro, gv[0], gv[1], gv[2], av[0], av[1], av[2]); }
        }
        if (!coc_cfg.pad_gyro || !coc_in_play()) { double y, p; gyro_take(&motion, &y, &p); }   // not used: drop it
    }
    memset(keys, 0, sizeof keys);
    buttons = 0;
    if (down(SDL_GAMEPAD_BUTTON_START)) keys[DIK_ESCAPE] = 1;
    double lx = axis(SDL_GAMEPAD_AXIS_LEFTX), ly = -axis(SDL_GAMEPAD_AXIS_LEFTY), nx, ny;   // up is positive
    double rx = axis(SDL_GAMEPAD_AXIS_RIGHTX), ry = -axis(SDL_GAMEPAD_AXIS_RIGHTY);
    if (coc_in_play()) {
        walk_and_lean(lx, ly);
        play(now);
        double turn = coc_cfg.pad_look * M_PI / 180.0 * shape(rx, ry, &nx, &ny) * dt;
        double per_count = (double)coc_look_mul() * coc_look_base();
        if (turn > 0 && per_count > 0) {
            move_x += turn * nx / per_count;
            move_y += turn * (coc_cfg.pad_invert != coc_inverts_mouse() ? ny : -ny) / per_count;
        }
        if (motion_on) {
            double gyaw = 0, gpitch = 0, gs = coc_cfg.pad_gyro_sens / 100.0;     // degrees turned right and up
            gyro_take(&motion, &gyaw, &gpitch);                                  // always, so a held-back turn can't jump later
            if ((coc_cfg.pad_gyro == 2 || (coc_cfg.pad_gyro == 3 && axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 0.35)) && per_count > 0) {
                move_x += gyaw * M_PI / 180.0 * gs / per_count;
                move_y += -gpitch * M_PI / 180.0 * gs * (coc_cfg.pad_invert != coc_inverts_mouse() ? -1 : 1) / per_count;
            }
        }
        menu_dpad = 0;
    } else {
        lean_mode = 0;
        coc_lean(0.0f);
        coc_walk(0, 1.0f, 1.0f, 1.0);
        if (coc_menu_open()) {
            uint32_t w = 0, h = 0;
            d3d9_enh_back_buffer(&w, &h);
            double f = shape(fabs(lx) > fabs(rx) ? lx : rx, fabs(ly) > fabs(ry) ? ly : ry, &nx, &ny), speed = (h ? h : 1080) * 0.9 * dt;
            move_x += speed * f * nx;                       // a full tilt crosses the height of the screen in about a second
            move_y -= speed * f * ny;
            if (f > 0) menu_keys = 0;
            menu(now);
        } else menu_dpad = 0;
    }
    prev_buttons = now_buttons;
    int dx = (int)move_x, dy = (int)move_y;
    move_x -= dx; move_y -= dy;
    apply(dx, dy);
    rumble(now);
}

// a loading screen that waits (fixes.c): bit 0 A or Start, bit 1 the D-pad to the right
int coc_pad_loading_keys(void) {
    if (!coc_cfg.pad || !pad || sdl_state != 1) return 0;
    SDL_UpdateGamepads();
    return (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH) || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START) ? 1 : 0) |
           (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ? 2 : 0);
}
