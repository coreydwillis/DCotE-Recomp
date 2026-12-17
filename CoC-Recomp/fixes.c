// The fixes of the Windows version (CoCHD.asi, src/asi in github.com/coreydwillis/DCotE-Launcher) at the same places in
// the game. patches.txt calls these functions from the converted code.
//
// A function I_coc_... is a hook: patches.txt calls it as a statement, so the translator writes the registers to *c
// before the call and reads them after it. A hook at the start of a game function sees the function's arguments with ARG
// and ARGF. A hook that does the work of the whole function sets `handled` and removes the return address and the
// arguments from the stack; the patch then returns (coc_handled).
#include "rt32.h"
#include "fixes.h"
#include "look.h"
#include "multiplayer.h"
#include <math.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern uint8_t rt_keys[256];        // user32.c: the keys and mouse buttons that are down (virtual key codes)
void rt_drop_input_messages(void);  // user32.c
int rt_cocoa_foreground(void);      // cocoa32.m

static _Thread_local int handled;
int coc_handled(void) { return handled; }

static uint32_t now_ms(void) { return (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000u); }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float percent(int32_t v) { return (float)v / 100.0f; }

// a call of a game function that leaves the registers of the converted code as they were
static uint32_t call(CPU *c, uint32_t fn, uint32_t self, int n, const uint32_t *a) {
    CPU keep = *c;
    c->ecx = self;
    uint32_t r = guest_call(c, fn, n, a);
    *c = keep;
    return r;
}

// ---- frame rate ----
// 0x4D00F0, GameClock::Tick(seconds), replaced. Each clock adds the frame time to a 32-bit float. Hours into a
// playthrough a frame is so small next to the total that the sum is rounded on every frame. The part that is rounded
// away is kept and added to the next frame.
// GameClock: delta +0, elapsed +4, scale +8, paused +0xC, scale2 +0x10.
void I_coc_clock_tick(CPU *c) {
    static struct { uint32_t clock; float elapsed; double rest; } kept[10];
    uint32_t g = c->ecx;
    float seconds = ARGF(0);
    c->esp += 8;
    if (rd8(g + 0xC)) { wrf(g, 0.0f); return; }
    float delta = rdf(g + 0x10) * rdf(g + 8) * seconds, elapsed = rdf(g + 4);
    wrf(g, delta);
    int i = 0;
    while (i < 10 && kept[i].clock && kept[i].clock != g) i++;
    if (i == 10) { wrf(g + 4, elapsed + delta); return; }
    if (kept[i].clock != g || kept[i].elapsed != elapsed) kept[i].rest = 0.0;   // a saved game or a level set the clock
    kept[i].clock = g;
    double sum = (double)elapsed + kept[i].rest + (double)delta;
    kept[i].elapsed = (float)sum;
    kept[i].rest = sum - (double)kept[i].elapsed;
    wrf(g + 4, kept[i].elapsed);
}

// 0x444CC1: the part of a push on a loose object that is left after a frame. The game has 0.95 for each frame of 60 fps.
float coc_push_fade(float seconds) {
    float frames = seconds * 60.0f;
    return coc_cfg.fps > 60 && frames > 0.0f ? powf(0.95f, frames) : 0.95f;
}

// ---- accessibility ----
// 0x4C459E, after the subtitle object took its settings: the opacity of the background and of the text
void I_coc_subtitle_settings(CPU *c, uint32_t subs) {
    (void)c;
    if (coc_cfg.sub_back != 80) wrf(subs + 0x98C, percent(coc_cfg.sub_back));   // 80: the game's own
    if (coc_cfg.sub_color >= 0) wrf(subs + 0x990, 1.0f);   // the game's text is see-through; a chosen color is solid
}

// 0x4C42C0, the colors for each step of the fade (0 shown, 1 gone): the chosen color after the game's own
void I_coc_subtitle_fade(CPU *c) {
    static _Thread_local int inside;
    handled = 0;
    if (inside || coc_cfg.sub_color < 0) return;
    uint32_t subs = c->ecx, text = subs + 0x14, gone = ARG(0);
    inside = 1;
    call(c, 0x4C42C0u, subs, 1, &gone);
    inside = 0;
    float g;
    memcpy(&g, &gone, 4);
    uint32_t alpha = (uint32_t)(int)((1.0f - g) * rdf(subs + 0x990) * 255.0f) & 0xFFu;
    uint32_t color = alpha << 24 | (uint32_t)coc_cfg.sub_color;
    call(c, rd32(rd32(text) + 12), text, 1, &color);   // SetColor
    c->esp += 8;
    handled = 1;
}

// 0x4D6A4B: the strength of the camera shake. The controller's vibration is worked out from the shake (0x4D6D37), so it
// is scaled back there, and the shake is never quite 0.
float coc_shake(void) { return coc_cfg.shake > 0 ? percent(coc_cfg.shake) : 0.0001f; }

// 0x4BE5F0 blends the gamma ramp with a flash: 0 all flash, 1 the normal picture. +0x70 is set for a white flash.
void I_coc_flash(CPU *c) {
    if (rd8(c->ecx + 0x70) && coc_cfg.flashes != 100)
        wrs32(c->esp + 4, fbits(1.0f - (1.0f - ARGF(0)) * percent(coc_cfg.flashes)));
}

// 0x53E4E0 turns the directions of the player's controls, in degrees (dizziness, Control Rotate). The effect goes from
// -360 to 360 and rests at -360, so the distance from straight is scaled, not the angle.
void I_coc_control_rotate(CPU *c) {
    if (coc_cfg.drift == 100) return;
    float angle = ARGF(0), turn = fmodf(fabsf(angle), 360.0f);
    if (turn > 180.0f) turn = 360.0f - turn;
    wrs32(c->esp + 4, fbits((angle < 0.0f ? -turn : turn) * percent(coc_cfg.drift)));
}

// ---- mouse ----
#define SETTINGS 0x6E5078u   // the options of the game: sensitivity slider +0x14 (0 to 10), Invert Mouse +0x1C
#define CONFIG   0x7991C8u   // the game's configuration: RotateSpeed +0x1A0, four walking speeds +0x5B8
#define TIMERS   0x79CCE8u   // the timers; the look timer is +0xC + 8 * 20, its pause flag +0xC
static uint32_t look_tick;
static int look_seen;

int coc_modern_mouse(void) { return coc_cfg.modern_mouse; }
int coc_inverts_mouse(void) { return rd32(SETTINGS + 0x1C) == 1; }
double coc_look_base(void) {
    double slider = (double)(int32_t)rd32(SETTINGS + 0x14) * 0.1, rot = (double)rdf(CONFIG + 0x1A0);
    slider = (slider < 0.0 ? 0.0 : slider > 1.0 ? 1.0 : slider) * 2.0;
    return slider * (rot > 0.0 ? rot : 400.0);
}
// the two factors of look.h that the game gets
float coc_look_mul(void) { return look_scale(coc_cfg.modern_mouse, coc_cfg.sensitivity, coc_look_base()); }
double coc_look_time(double frame_time, double sixty) { return look_time(coc_cfg.modern_mouse, frame_time, sixty); }
// 0x54C140, the player's look controller, each frame
void I_coc_look(CPU *c) { (void)c; __atomic_store_n(&look_tick, now_ms(), __ATOMIC_RELAXED); look_seen = 1; }

static int look_paused(void) { return rd8(TIMERS + 0xC + 8 * 20 + 0xC) != 0; }
static uint32_t look_age(void) { return look_seen ? now_ms() - __atomic_load_n(&look_tick, __ATOMIC_RELAXED) : 100000u; }
int coc_in_play(void) { return look_age() < 300u && !look_paused(); }
int coc_menu_open(void) { return (look_seen && look_paused()) || look_age() >= 2000u; }

// ---- the stick ----
// The movement (0x54D4D0) reads forwards and backwards and the two strafe directions, each 0 to 1. While the stick
// walks, a direction that is not 0 gets the stick's part of it, so any direction is possible.
static int walk_on;
static float walk_x = 1.0f, walk_y = 1.0f, speed_orig[4], speed_set[4];
static int speed_scaled;
float coc_walk_x(float v) { return walk_on && v > 0.0f ? walk_x : v; }
float coc_walk_y(float v) { return walk_on && v > 0.0f ? walk_y : v; }
void coc_walk(int on, float x, float y, double k) {
    uint32_t s = CONFIG + 0x5B8;
    walk_on = on; walk_x = x; walk_y = y;
    if (k >= 0.999) {
        for (uint32_t i = 0; speed_scaled && i < 4; i++) if (rdf(s + 4 * i) == speed_set[i]) wrf(s + 4 * i, speed_orig[i]);
        speed_scaled = 0;
        return;
    }
    for (uint32_t i = 0; i < 4; i++) {
        float v = rdf(s + 4 * i);
        if (!speed_scaled || v != speed_set[i]) speed_orig[i] = v;   // a value that the game loaded again
        speed_set[i] = v;
        if (!(speed_orig[i] > 0.0f && speed_orig[i] < 100000.0f)) continue;
        speed_set[i] = (float)((double)speed_orig[i] * k);
        wrf(s + 4 * i, speed_set[i]);
    }
    speed_scaled = 1;
}

// 0x53E2C5: the game still animates the lean. The stick's amount goes to its smoother (ecx) only when the game has a lean
// in the same direction.
static float lean_amount;
void coc_lean(float amount) { lean_amount = amount; }
void I_coc_lean(CPU *c) {
    uint32_t s = c->ecx;
    if (rdf(s + 0x18) * lean_amount > 0.0f) { wrf(s + 0x18, lean_amount); wrf(s + 0x90, lean_amount); }
}

// ---- rumble ----
// 0x4CD870 and 0x4CD880 set the right and the left motor of a vibration (ecx). The values are kept, never the pointer.
static pthread_mutex_t rumble_mu = PTHREAD_MUTEX_INITIALIZER;
static struct { uint32_t source, written; uint16_t low, high; } rumbles[32];
static void rumble_set(CPU *c, int high) {
    uint32_t caller = rds32(c->esp), now = now_ms(), slot = 0, i;
    if ((caller >= 0x4CC900u && caller < 0x4CCD00u) || (caller >= 0x475700u && caller < 0x475900u)) return;
    pthread_mutex_lock(&rumble_mu);
    for (i = 0; i < 32; i++) {
        if (rumbles[i].source == c->ecx) { slot = i; break; }
        if (!rumbles[i].source || now - rumbles[i].written > now - rumbles[slot].written) slot = i;
    }
    if (rumbles[slot].source != c->ecx) {
        rumbles[slot].source = c->ecx;
        rumbles[slot].low = rd16(c->ecx);
        rumbles[slot].high = rd16(c->ecx + 2);
    }
    if (high) rumbles[slot].high = (uint16_t)ARG(0); else rumbles[slot].low = (uint16_t)ARG(0);
    rumbles[slot].written = now;
    pthread_mutex_unlock(&rumble_mu);
}
void I_coc_rumble_right(CPU *c) { rumble_set(c, 1); }
void I_coc_rumble_left(CPU *c) { rumble_set(c, 0); }
void coc_rumble(uint16_t *low, uint16_t *high) {
    uint32_t now = now_ms();
    *low = *high = 0;
    pthread_mutex_lock(&rumble_mu);
    for (int i = 0; i < 32; i++) {
        if (!rumbles[i].source || now - rumbles[i].written > 2000u) continue;
        if (rumbles[i].low > *low) *low = rumbles[i].low;
        if (rumbles[i].high > *high) *high = rumbles[i].high;
    }
    pthread_mutex_unlock(&rumble_mu);
}

// ---- loading screens ----
// The game takes a loading screen down when the level is ready, on an SSD before the first hint. The screen has its own
// thread, so it draws on while the game waits here.
#define LOAD_STOP    0x79CC94u   // 1: no more hints
#define LOAD_TIME    0x79CC98u   // seconds since the screen appeared
#define LOAD_NEXT    0x79CCA0u   // when the next hint is due
#define LOAD_MIN     0x79CCA4u   // the game's own shortest time for a hint
#define LOAD_PAGES   0x79CCACu
#define LOAD_VISIBLE 0x79CCB4u
static int reading;
int coc_loading_on(void) { return coc_cfg.loading != 0; }
int coc_loading_reading(void) { return __atomic_load_n(&reading, __ATOMIC_RELAXED); }
static int loading_keys(void) {
    if (!rt_headless && !rt_cocoa_foreground()) return 0;
    int k = coc_pad_loading_keys();
    if (rt_keys[0x20] || rt_keys[0x0D] || rt_keys[0x1B] || rt_keys[1]) k |= 1;   // Space, Return, Escape, a click
    if (rt_keys[0x27]) k |= 2;                                                   // Right
    return k;
}
// 0x4B4C80 (keep): the end of a loading screen. With keep set the game leaves the screen up and calls this again.
void I_coc_loading_done(CPU *c) {
    if (!coc_cfg.loading || (uint8_t)ARG(0) || !rd32(LOAD_VISIBLE) || !rd32(LOAD_PAGES)) return;
    if (coc_mp_active()) {                           // multiplayer: the level as soon as it is ready, no hints held
        wr8(LOAD_STOP, 1);
        wrf(LOAD_MIN, 0.0f);
        rt_log("[fixes] loading screen: %.1f s, not held in multiplayer", (double)rdf(LOAD_TIME));
        return;
    }
    uint32_t start = now_ms();
    float from = rdf(LOAD_TIME);
    int before = 3;                                  // a key that is already down doesn't count
    __atomic_store_n(&reading, 1, __ATOMIC_RELAXED);
    while (rd32(LOAD_VISIBLE)) {
        uint32_t waited = now_ms() - start;
        float t = rdf(LOAD_TIME);
        if (coc_cfg.loading > 0 && (t >= (float)coc_cfg.loading - 0.1f || waited >= (uint32_t)coc_cfg.loading * 1000u)) break;
        if (waited > 5000u && t == from && (rt_headless || rt_cocoa_foreground())) break;   // the screen's thread has stopped
        int k = loading_keys();
        if (k & ~before & 1) break;
        if (k & ~before & 2) wrf(LOAD_NEXT, 0.0f);
        before = k;
        rt_drop_input_messages();                    // it must not skip the cutscene that follows
        usleep(15000);
    }
    for (uint32_t up = now_ms(); (loading_keys() & 1) && now_ms() - up < 1000u; usleep(15000)) rt_drop_input_messages();
    wr8(LOAD_STOP, 1);                               // the game does not add its own shortest time
    wrf(LOAD_MIN, 0.0f);
    __atomic_store_n(&reading, 0, __ATOMIC_RELAXED);
    rt_log("[fixes] loading screen: %.1f s, held for %u ms", (double)rdf(LOAD_TIME), now_ms() - start);
}

// ---- combat positions ----
// 0x5C011B, GetWaypointsInRange: a level without an .AI3 file has no combat positions, and a character can stand outside
// every zone. The game's check of the zone does nothing in the release build, and it crashed. Answer with an empty set,
// as when no position is near: the character goes straight to its target. The set has 16 words of bits, then 8 (the bytes
// of a block) and 512 (the number of bits).
int coc_no_waypoints(uint32_t set, uint32_t tree, uint32_t zone) {
    if (zone < rd16(tree + 4)) return 0;
    for (uint32_t i = 0; i < 16; i++) wr32(set + 4 * i, 0);
    wr32(set + 0x40, 8);
    wr32(set + 0x44, 512);
    return 1;
}

// ---- attackers and threats ----
// A character has a list of 8 attackers (from +0x18, 20 bytes each, an id or -1) and one of 8 melee threats (from +0xC0,
// their count at +0xE0). The game's checks for a full list do nothing in the release build, and a ninth entry overwrote
// other values. Leave it out: an attacker's place is free again a moment after its last attack, and the threats are
// counted anew each time.
// 0x592930: a character (the first argument) attacks this one (ecx)
void I_coc_attacker(CPU *c) {
    handled = 0;
    for (uint32_t i = 0; i < 8; i++) {
        uint32_t id = rd32(c->ecx + 0x18 + 20 * i);
        if (id == ARG(0) || id == 0xFFFFFFFFu) return;
    }
    c->esp += 12;
    handled = 1;
}

// 0x592D40: a melee threat for this character (ecx)
void I_coc_threat(CPU *c) {
    handled = rd32(c->ecx + 0xE0) >= 8;
    if (handled) c->esp += 8;
}

// 0x4A6FA0: MoveAI::GetCurrentZones (thiscall, 0 args, returns 64-bit zone bitmask in eax:edx).
// When an actor stands off the navigation mesh (mesh == -1, gone, or poly out of range), the game only asserts
// and crashes at 0x4A6FD4 ([esi+0x10]) or 0x4A7007 ([esi]). Return 0 cleanly so off-mesh characters never crash.
void I_coc_actor_zones(CPU *c) {
    handled = 0;
    uint32_t actor = c->ecx;
    if (actor) {
        uint32_t mesh = rd32(actor + 4u);
        uint32_t poly = rd32(actor + 8u);
        uint32_t list = rd32(0x0078E124u);
        if (list && mesh != 0xFFFFFFFFu) {
            uint32_t data = rd32(list);
            uint32_t count = rd32(list + 0xCu);
            if (data && mesh < count) {
                uint32_t nav = rd32(data + 4u * mesh);
                if (nav && poly < rd32(nav + 0x10u) && rd32(nav + 0x14u))
                    return;
            }
        }
    }
    c->eax = 0;
    c->edx = 0;
    c->esp += 4;
    handled = 1;
}

// ---- the save notice ----
// 0x41F5D0: the notices of saving and loading go below the slots that they would cover (as in CoCFix)
void I_coc_save_notice(CPU *c) {
    uint32_t d = c->ecx, id = rd32(d + 0xAFC);
    if (id != 0xF94 && id != 0xF95 && id != 0xF9D && id != 0xFA1) return;
    uint32_t menu = rd32(0x6C8590u);
    float top = 0.80f;
    if (menu) {
        float below = rdf(menu + 0x258) + 0.04f, header = rdf(menu + 0x240);
        if (below > 0.85f) top = header >= 0.14f && header <= 1.0f ? header - 0.12f : 0.85f;
        else if (below > top) top = below;
    }
    wrf(d + 0x8D8, top);
}

// ---- wide interface ----
// 0x4E129A, 0x4E1438, 0x4E145C: the interface stores its positions in 16 bits, as pixels x 10. Above 3000 pixels they do
// not fit, so the factor is smaller there.
void d3d9_enh_back_buffer(uint32_t *w, uint32_t *h);
float coc_ui_pack(float stock) {
    uint32_t w, h;
    d3d9_enh_back_buffer(&w, &h);
    float m = (float)(w > h ? w : h);
    while (m * stock > 30000.0f) stock *= 0.5f;
    return stock;
}
