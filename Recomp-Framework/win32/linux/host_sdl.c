// The Linux host for win32 guests: SDL 3 owns the main thread, the guest's WinMain runs on a game thread. The functions
// are those of cocoa32.m, with its names, because the rest of the runtime calls them. A window's "layer" is its SDL_Window.
#include "rt32.h"
#include "rt_enh.h"
#include <SDL3/SDL.h>
#include <ctype.h>
#include <strings.h>

void rt_post_message(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp);   // user32.c
void rt_dinput_key(uint8_t dik, int down);                                    // dinput8.c
void rt_dinput_foreground(int on);
uint8_t rt_keys[256];                 // VK -> down
int rt_mouse_x, rt_mouse_y;
int rt_mouse_dx, rt_mouse_dy, rt_mouse_dz;
// the settings of the game project (rt_enh.h)
RtEnh *rt_enh;
RtOptions rt_options = {.vsync = 1};

// SDL scancode -> DirectInput scan code (DIK_*) and Windows virtual key
typedef struct { uint8_t dik, vk; } Key;
static const Key keys[SDL_SCANCODE_COUNT] = {
    [SDL_SCANCODE_ESCAPE] = {0x01, 0x1B}, [SDL_SCANCODE_1] = {0x02, '1'}, [SDL_SCANCODE_2] = {0x03, '2'}, [SDL_SCANCODE_3] = {0x04, '3'},
    [SDL_SCANCODE_4] = {0x05, '4'}, [SDL_SCANCODE_5] = {0x06, '5'}, [SDL_SCANCODE_6] = {0x07, '6'}, [SDL_SCANCODE_7] = {0x08, '7'},
    [SDL_SCANCODE_8] = {0x09, '8'}, [SDL_SCANCODE_9] = {0x0A, '9'}, [SDL_SCANCODE_0] = {0x0B, '0'}, [SDL_SCANCODE_MINUS] = {0x0C, 0xBD},
    [SDL_SCANCODE_EQUALS] = {0x0D, 0xBB}, [SDL_SCANCODE_BACKSPACE] = {0x0E, 0x08}, [SDL_SCANCODE_TAB] = {0x0F, 0x09},
    [SDL_SCANCODE_Q] = {0x10, 'Q'}, [SDL_SCANCODE_W] = {0x11, 'W'}, [SDL_SCANCODE_E] = {0x12, 'E'}, [SDL_SCANCODE_R] = {0x13, 'R'},
    [SDL_SCANCODE_T] = {0x14, 'T'}, [SDL_SCANCODE_Y] = {0x15, 'Y'}, [SDL_SCANCODE_U] = {0x16, 'U'}, [SDL_SCANCODE_I] = {0x17, 'I'},
    [SDL_SCANCODE_O] = {0x18, 'O'}, [SDL_SCANCODE_P] = {0x19, 'P'}, [SDL_SCANCODE_LEFTBRACKET] = {0x1A, 0xDB},
    [SDL_SCANCODE_RIGHTBRACKET] = {0x1B, 0xDD}, [SDL_SCANCODE_RETURN] = {0x1C, 0x0D}, [SDL_SCANCODE_LCTRL] = {0x1D, 0x11},
    [SDL_SCANCODE_A] = {0x1E, 'A'}, [SDL_SCANCODE_S] = {0x1F, 'S'}, [SDL_SCANCODE_D] = {0x20, 'D'}, [SDL_SCANCODE_F] = {0x21, 'F'},
    [SDL_SCANCODE_G] = {0x22, 'G'}, [SDL_SCANCODE_H] = {0x23, 'H'}, [SDL_SCANCODE_J] = {0x24, 'J'}, [SDL_SCANCODE_K] = {0x25, 'K'},
    [SDL_SCANCODE_L] = {0x26, 'L'}, [SDL_SCANCODE_SEMICOLON] = {0x27, 0xBA}, [SDL_SCANCODE_APOSTROPHE] = {0x28, 0xDE},
    [SDL_SCANCODE_GRAVE] = {0x29, 0xC0}, [SDL_SCANCODE_LSHIFT] = {0x2A, 0x10}, [SDL_SCANCODE_BACKSLASH] = {0x2B, 0xDC},
    [SDL_SCANCODE_NONUSHASH] = {0x2B, 0xDC}, [SDL_SCANCODE_Z] = {0x2C, 'Z'}, [SDL_SCANCODE_X] = {0x2D, 'X'}, [SDL_SCANCODE_C] = {0x2E, 'C'},
    [SDL_SCANCODE_V] = {0x2F, 'V'}, [SDL_SCANCODE_B] = {0x30, 'B'}, [SDL_SCANCODE_N] = {0x31, 'N'}, [SDL_SCANCODE_M] = {0x32, 'M'},
    [SDL_SCANCODE_COMMA] = {0x33, 0xBC}, [SDL_SCANCODE_PERIOD] = {0x34, 0xBE}, [SDL_SCANCODE_SLASH] = {0x35, 0xBF},
    [SDL_SCANCODE_RSHIFT] = {0x36, 0x10}, [SDL_SCANCODE_KP_MULTIPLY] = {0x37, 0x6A}, [SDL_SCANCODE_LALT] = {0x38, 0x12},
    [SDL_SCANCODE_SPACE] = {0x39, 0x20}, [SDL_SCANCODE_CAPSLOCK] = {0x3A, 0x14}, [SDL_SCANCODE_F1] = {0x3B, 0x70}, [SDL_SCANCODE_F2] = {0x3C, 0x71},
    [SDL_SCANCODE_F3] = {0x3D, 0x72}, [SDL_SCANCODE_F4] = {0x3E, 0x73}, [SDL_SCANCODE_F5] = {0x3F, 0x74}, [SDL_SCANCODE_F6] = {0x40, 0x75},
    [SDL_SCANCODE_F7] = {0x41, 0x76}, [SDL_SCANCODE_F8] = {0x42, 0x77}, [SDL_SCANCODE_F9] = {0x43, 0x78}, [SDL_SCANCODE_F10] = {0x44, 0x79},
    [SDL_SCANCODE_F11] = {0x57, 0x7A}, [SDL_SCANCODE_F12] = {0x58, 0x7B}, [SDL_SCANCODE_NUMLOCKCLEAR] = {0x45, 0x90},
    [SDL_SCANCODE_SCROLLLOCK] = {0x46, 0x91}, [SDL_SCANCODE_KP_7] = {0x47, 0x67}, [SDL_SCANCODE_KP_8] = {0x48, 0x68},
    [SDL_SCANCODE_KP_9] = {0x49, 0x69}, [SDL_SCANCODE_KP_MINUS] = {0x4A, 0x6D}, [SDL_SCANCODE_KP_4] = {0x4B, 0x64},
    [SDL_SCANCODE_KP_5] = {0x4C, 0x65}, [SDL_SCANCODE_KP_6] = {0x4D, 0x66}, [SDL_SCANCODE_KP_PLUS] = {0x4E, 0x6B},
    [SDL_SCANCODE_KP_1] = {0x4F, 0x61}, [SDL_SCANCODE_KP_2] = {0x50, 0x62}, [SDL_SCANCODE_KP_3] = {0x51, 0x63}, [SDL_SCANCODE_KP_0] = {0x52, 0x60},
    [SDL_SCANCODE_KP_PERIOD] = {0x53, 0x6E}, [SDL_SCANCODE_NONUSBACKSLASH] = {0x56, 0xE2}, [SDL_SCANCODE_KP_ENTER] = {0x9C, 0x0D},
    [SDL_SCANCODE_RCTRL] = {0x9D, 0x11}, [SDL_SCANCODE_KP_DIVIDE] = {0xB5, 0x6F}, [SDL_SCANCODE_RALT] = {0xB8, 0x12},
    [SDL_SCANCODE_HOME] = {0xC7, 0x24}, [SDL_SCANCODE_UP] = {0xC8, 0x26}, [SDL_SCANCODE_PAGEUP] = {0xC9, 0x21}, [SDL_SCANCODE_LEFT] = {0xCB, 0x25},
    [SDL_SCANCODE_RIGHT] = {0xCD, 0x27}, [SDL_SCANCODE_END] = {0xCF, 0x23}, [SDL_SCANCODE_DOWN] = {0xD0, 0x28}, [SDL_SCANCODE_PAGEDOWN] = {0xD1, 0x22},
    [SDL_SCANCODE_INSERT] = {0xD2, 0x2D}, [SDL_SCANCODE_DELETE] = {0xD3, 0x2E},
};
static void key_event(uint32_t hwnd, SDL_Scancode code, int down) {
    if ((unsigned)code >= SDL_SCANCODE_COUNT) return;
    Key k = keys[code];
    if (k.dik) rt_dinput_key(k.dik, down);
    if (!k.vk) return;
    int repeat = down && rt_keys[k.vk];
    rt_keys[k.vk] = (uint8_t)down;
    uint32_t lp = 1u | ((uint32_t)(k.dik & 0x7F) << 16) | (k.dik & 0x80 ? 1u << 24 : 0) | (repeat ? 1u << 30 : 0) | (down ? 0 : 3u << 30);
    rt_post_message(hwnd, down ? 0x0100 : 0x0101, k.vk, lp);
}

// ---- windows ----
typedef struct { uint32_t hwnd; SDL_Window *win; int w, h; char title[256]; } Window;   // w, h: the game's back buffer; title: the game's. Main thread only
static Window windows[16];
static int nwindows;
static Window *by_id(SDL_WindowID id) {
    for (int i = 0; i < nwindows; i++) if (SDL_GetWindowID(windows[i].win) == id) return &windows[i];
    return NULL;
}
static Window *by_hwnd(uint32_t hwnd) {
    for (int i = 0; i < nwindows; i++) if (windows[i].hwnd == hwnd) return &windows[i];
    return NULL;
}

// ---- the foreground, and the pause in the background (cocoa32.m) ----
static int app_active_sent = -1;
static pthread_mutex_t pause_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pause_cv = PTHREAD_COND_INITIALIZER;
static void post_activate_app(int on) {
    if (on == app_active_sent || !nwindows) return;
    pthread_mutex_lock(&pause_mu);
    __atomic_store_n(&app_active_sent, on, __ATOMIC_RELAXED);
    pthread_cond_broadcast(&pause_cv);
    pthread_mutex_unlock(&pause_mu);
    rt_dinput_foreground(on);
    for (int i = 0; i < nwindows; i++) rt_post_message(windows[i].hwnd, 0x001C, (uint32_t)on, 0);   // WM_ACTIVATEAPP
}
int rt_cocoa_foreground(void) { return __atomic_load_n(&app_active_sent, __ATOMIC_RELAXED) == 1; }

static uint64_t quit_at;   // when the player closed the window. The game thread reads it too
static int paused_now;
static uint64_t paused_total_ns;
static uint64_t mono_ns(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
int rt_paused(void) { return __atomic_load_n(&paused_now, __ATOMIC_RELAXED); }
uint64_t rt_clock_ns(void) { return mono_ns() - __atomic_load_n(&paused_total_ns, __ATOMIC_RELAXED); }
void rt_pause_point(void) {
    // only a game that had the foreground and lost it: some desktops open a window without giving it the focus
    if (rt_headless || __atomic_load_n(&app_active_sent, __ATOMIC_RELAXED) || __atomic_load_n(&quit_at, __ATOMIC_RELAXED)) return;
    uint64_t t0 = mono_ns();
    __atomic_store_n(&paused_now, 1, __ATOMIC_RELAXED);
    rt_log("[sdl] the game is in the background: it is paused");
    pthread_mutex_lock(&pause_mu);
    while (__atomic_load_n(&app_active_sent, __ATOMIC_RELAXED) != 1) pthread_cond_wait(&pause_cv, &pause_mu);
    pthread_mutex_unlock(&pause_mu);
    __atomic_add_fetch(&paused_total_ns, mono_ns() - t0, __ATOMIC_RELAXED);
    __atomic_store_n(&paused_now, 0, __ATOMIC_RELAXED);
    rt_log("[sdl] the game continues after %.1f s", (double)(mono_ns() - t0) / 1e9);
}

// ---- the mouse ----
static int held;   // the pointer is hidden and the mouse gives only movement
static void SDLCALL capture_main(void *on) {
    int want = on != NULL;
    SDL_Window *win = SDL_GetKeyboardFocus();
    if (!win && nwindows) win = windows[0].win;
    if (!win || want == held) return;
    // raw mouse input (rt_enh.h): without it the desktop's pointer acceleration stays
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, rt_enh && rt_enh->raw_mouse == 1 ? "0" : "1");
    if (!SDL_SetWindowRelativeMouseMode(win, want)) { rt_log("[sdl] the pointer cannot be %s: %s", want ? "held" : "freed", SDL_GetError()); return; }
    __atomic_store_n(&held, want, __ATOMIC_RELAXED);
}
void rt_cocoa_mouse_capture(int on) { if (!rt_headless) SDL_RunOnMainThread(capture_main, on ? (void *)1 : NULL, false); }
void rt_cocoa_release_pointer(void) { }   // the end of the program frees it
void rt_cocoa_show_pointer(void) { if (__atomic_load_n(&held, __ATOMIC_RELAXED)) SDL_RunOnMainThread(capture_main, NULL, false); }

static void mouse_message(Window *w, float x, float y, uint32_t msg) {
    int ww, wh;
    SDL_GetWindowSize(w->win, &ww, &wh);
    // the picture fills the window with its own aspect ratio, centered between black bars
    double k = fmin((double)ww / w->w, (double)wh / w->h);
    if (!(k > 0.0)) return;
    rt_mouse_x = (int)fmin(fmax((x - (ww - w->w * k) / 2.0) / k, 0.0), w->w - 1.0);
    rt_mouse_y = (int)fmin(fmax((y - (wh - w->h * k) / 2.0) / k, 0.0), w->h - 1.0);
    rt_post_message(w->hwnd, msg, 0, (uint32_t)(rt_mouse_x & 0xFFFF) | ((uint32_t)rt_mouse_y << 16));
}
static void mouse_button(Window *w, const SDL_MouseButtonEvent *e) {
    static const struct { uint8_t vk; uint32_t down, up; } b[] = {{0, 0, 0}, {1, 0x0201, 0x0202}, {4, 0x0207, 0x0208}, {2, 0x0204, 0x0205}};
    if (e->button == SDL_BUTTON_X1) rt_keys[5] = e->down;
    if (e->button < 1 || e->button > 3) return;
    rt_keys[b[e->button].vk] = e->down;
    mouse_message(w, e->x, e->y, e->down ? b[e->button].down : b[e->button].up);
}
static void mouse_moved(Window *w, const SDL_MouseMotionEvent *e) {
    static double fx, fy;   // slow movement is not lost
    fx += e->xrel; fy += e->yrel;
    int ix = (int)fx, iy = (int)fy;
    fx -= ix; fy -= iy;
    __atomic_add_fetch(&rt_mouse_dx, ix, __ATOMIC_RELAXED);
    __atomic_add_fetch(&rt_mouse_dy, iy, __ATOMIC_RELAXED);
    mouse_message(w, e->x, e->y, 0x0200);
}

// RT_INPUT="SECONDS:KEY,...": key presses for runs without a user, as in cocoa32.m. The names are SDL's (Return, W, F1)
typedef struct { uint64_t at; SDL_Scancode code; uint32_t hwnd; int down; } Press;
static Press presses[128];
static int npresses;
static void input_schedule(uint32_t hwnd) {
    static int done;
    const char *spec = getenv("RT_INPUT");
    if (done || !spec || !*spec) return;
    done = 1;
    for (const char *q = spec; *q;) {
        char *end, name[32];
        double t = strtod(q, &end);
        if (end == q || *end != ':' || !(t >= 0.0 && t <= 3600.0)) rt_fatal("RT_INPUT: bad time in \"%s\"", q);
        q = end + 1;
        size_t len = strcspn(q, ",");
        snprintf(name, sizeof name, "%.*s", (int)len, q);
        SDL_Scancode code = SDL_GetScancodeFromName(name);
        if (code == SDL_SCANCODE_UNKNOWN) rt_fatal("RT_INPUT: unknown key \"%s\"", name);
        if (npresses + 2 > 128) rt_fatal("RT_INPUT: too many entries");
        uint64_t at = mono_ns() + (uint64_t)(t * 1e9);
        presses[npresses++] = (Press){at, code, hwnd, 1};
        presses[npresses++] = (Press){at + 100000000ull, code, hwnd, 0};
        q += len;
        if (*q == ',') q++;
    }
}
static void input_run(void) {
    uint64_t now = mono_ns();
    for (int i = 0; i < npresses; i++)
        if (presses[i].at && now >= presses[i].at) {
            key_event(presses[i].hwnd, presses[i].code, presses[i].down);
            presses[i].at = 0;
        }
}

typedef struct { uint32_t hwnd; const char *title; int w, h, on; SDL_Window *win; char why[300]; } Ask;
static void SDLCALL create_main(void *p) {
    Ask *a = p;
    if (nwindows == 16) return;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_VULKAN | (rt_headless ? SDL_WINDOW_HIDDEN : 0);
    a->win = SDL_CreateWindow(a->title ? a->title : "", a->w, a->h, flags);
    if (!a->win) { snprintf(a->why, sizeof a->why, "%s", SDL_GetError()); return; }   // SDL keeps it for this thread only
    windows[nwindows] = (Window){a->hwnd, a->win, a->w, a->h, ""};
    snprintf(windows[nwindows++].title, sizeof windows[0].title, "%s", a->title ? a->title : "");
    if (rt_headless) {
        __atomic_store_n(&app_active_sent, 1, __ATOMIC_RELAXED);
        rt_post_message(a->hwnd, 0x001C, 1, 0);   // WM_ACTIVATEAPP
        rt_post_message(a->hwnd, 0x0006, 1, 0);   // WM_ACTIVATE
    } else {
        SDL_RaiseWindow(a->win);
        // Windows makes the window of a program that starts the active one. The game draws nothing before it hears that, and
        // on Wayland a window gets the focus only after its first picture: waiting for the focus here would never end
        if (app_active_sent == 1) rt_post_message(a->hwnd, 0x001C, 1, 0); else post_activate_app(1);
        rt_post_message(a->hwnd, 0x0006, 1, 0);
    }
    input_schedule(a->hwnd);
}
void *rt_cocoa_create_window(uint32_t hwnd, const char *title, int w, int h) {
    Ask a = {.hwnd = hwnd, .title = title, .w = w, .h = h};
    SDL_RunOnMainThread(create_main, &a, true);
    if (!a.win && strcasestr(a.why, "vulkan"))
        rt_fatal("The game needs a graphics driver with Vulkan 1.3 or newer (%s). Update the system and its graphics drivers, then try again.", a.why);
    if (!a.win) rt_fatal("The game's window can't be opened: %s", a.why);
    return a.win;
}
static void SDLCALL size_main(void *p) {
    Ask *a = p;
    Window *w = by_hwnd(a->hwnd);
    if (w) {
        w->w = a->w; w->h = a->h;
        if (!(SDL_GetWindowFlags(w->win) & SDL_WINDOW_FULLSCREEN)) {
            // a picture larger than the screen: the window has its shape and fits the screen
            SDL_Rect vis;
            double k = SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(w->win), &vis) ? fmin(1.0, fmin((double)vis.w / a->w, (double)vis.h / a->h)) : 1.0;
            SDL_SetWindowSize(w->win, (int)(a->w * k), (int)(a->h * k));
            SDL_SetWindowPosition(w->win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
    }
    free(a);
}
static void SDLCALL full_main(void *p) {
    Ask *a = p;
    Window *w = by_hwnd(a->hwnd);
    if (w && !!(SDL_GetWindowFlags(w->win) & SDL_WINDOW_FULLSCREEN) != a->on) SDL_SetWindowFullscreen(w->win, a->on);
    free(a);
}
// The multiplayer line (rt_cocoa_notice): SDL draws no text, so for now it goes after the game's title. Main thread only
static char notice_text[256];
static void show_title(Window *w) {
    char t[sizeof w->title + sizeof notice_text + 4];
    if (notice_text[0]) snprintf(t, sizeof t, "%s | %s", w->title, notice_text);
    else snprintf(t, sizeof t, "%s", w->title);
    SDL_SetWindowTitle(w->win, t);
}
static void SDLCALL title_main(void *p) {
    Ask *a = p;
    Window *w = by_hwnd(a->hwnd);
    if (w) {
        snprintf(w->title, sizeof w->title, "%s", a->title ? a->title : "");
        show_title(w);
    }
    free((void *)a->title);
    free(a);
}
static void SDLCALL notice_main(void *p) {
    Ask *a = p;
    snprintf(notice_text, sizeof notice_text, "%s", a->title ? a->title : "");
    for (int i = 0; i < nwindows; i++) show_title(&windows[i]);
    free((void *)a->title);
    free(a);
}
static void later(SDL_MainThreadCallback f, Ask a) {
    Ask *p = malloc(sizeof *p);
    if (!p) return;
    *p = a;
    SDL_RunOnMainThread(f, p, false);
}
void rt_cocoa_set_size(uint32_t hwnd, int w, int h) { later(size_main, (Ask){.hwnd = hwnd, .w = w, .h = h}); }
void rt_cocoa_full_screen(uint32_t hwnd, int on) { if (!rt_headless) later(full_main, (Ask){.hwnd = hwnd, .on = on != 0}); }
void rt_cocoa_set_title(uint32_t hwnd, const char *title) { later(title_main, (Ask){.hwnd = hwnd, .title = strdup(title)}); }
void rt_cocoa_notice(const char *text) { later(notice_main, (Ask){.title = text && text[0] ? strdup(text) : NULL}); }
static void SDLCALL screen_main(void *p) {
    Ask *a = p;
    const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (m) { a->w = (int)(m->w * m->pixel_density); a->h = (int)(m->h * m->pixel_density); }
}
// The window system, on the main thread. game.c asks for the size of the screen before rt_cocoa_run.
static void video_start(void) {
    if (SDL_WasInit(SDL_INIT_VIDEO)) return;
    if (rt_headless) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11,offscreen,dummy");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    SDL_SetAppMetadata(rt_game.name, NULL, NULL);
    if (!SDL_Init(SDL_INIT_VIDEO)) rt_fatal("The window system can't be used: %s", SDL_GetError());
    const char *desktop = getenv("XDG_CURRENT_DESKTOP");
    rt_log("[sdl] SDL %d, %s, desktop %s", SDL_GetVersion(), SDL_GetCurrentVideoDriver(), desktop ? desktop : "unknown");
}
static int running;
void rt_cocoa_screen_size(int *w, int *h) {
    if (!__atomic_load_n(&running, __ATOMIC_ACQUIRE)) video_start();
    Ask a = {.w = 1920, .h = 1080};
    SDL_RunOnMainThread(screen_main, &a, true);
    *w = a.w; *h = a.h;
}

// ---- errors ----
typedef struct { const char *title, *text; int shown; } Alert;
static void SDLCALL alert_main(void *p) {
    Alert *a = p;
    // a window that covers the screen would hide the message
    for (int i = 0; i < nwindows; i++) SDL_HideWindow(windows[i].win);
    a->shown = SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, a->title, a->text, NULL);
}
int rt_host_alert(const char *title, const char *text) {
    Alert a = {title, text, 0};
    if (__atomic_load_n(&running, __ATOMIC_ACQUIRE)) SDL_RunOnMainThread(alert_main, &a, true);
    else alert_main(&a);
    return a.shown;
}

// ---- the program ----
static void event(const SDL_Event *e) {
    Window *w;
    switch (e->type) {
    case SDL_EVENT_QUIT:
        for (int i = 0; i < nwindows; i++) rt_post_message(windows[i].hwnd, 0x0010, 0, 0);   // WM_CLOSE
        if (!quit_at) {
            rt_log("[sdl] the window was closed");
            __atomic_store_n(&quit_at, mono_ns(), __ATOMIC_RELAXED);
        }
        post_activate_app(1);   // a paused game has to continue to see the message
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: if ((w = by_id(e->window.windowID)) && nwindows > 1) rt_post_message(w->hwnd, 0x0010, 0, 0); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if ((w = by_id(e->window.windowID))) { post_activate_app(1); rt_post_message(w->hwnd, 0x0006, 1, 0); }
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if ((w = by_id(e->window.windowID))) {
            memset(rt_keys, 0, sizeof rt_keys);
            rt_post_message(w->hwnd, 0x0006, 0, 0);
            if (!SDL_GetKeyboardFocus()) post_activate_app(0);
        }
        break;
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: if ((w = by_id(e->key.windowID))) key_event(w->hwnd, e->key.scancode, e->key.down); break;
    case SDL_EVENT_MOUSE_MOTION: if ((w = by_id(e->motion.windowID))) mouse_moved(w, &e->motion); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: if ((w = by_id(e->button.windowID))) mouse_button(w, &e->button); break;
    case SDL_EVENT_MOUSE_WHEEL: __atomic_add_fetch(&rt_mouse_dz, (int)(e->wheel.y * 120.0f), __ATOMIC_RELAXED); break;
    default: break;
    }
}
// For the log of a game that shows nothing, and the end of one that doesn't react to a closed window
uint32_t d3d9_frame(void);   // d3d9_linux.h: the pictures so far
static void watch(void) {
    static uint64_t opened;
    static int said;
    uint64_t now = mono_ns();
    if (quit_at && now - quit_at > 10000000000ull) {
        rt_log("[sdl] the game did not end in 10 s, so it is stopped");
        fflush(NULL);
        _exit(0);
    }
    if (said == 2 || !nwindows) return;
    if (!opened) opened = now;
    double s = (double)(now - opened) / 1e9;
    if (d3d9_frame()) { rt_log("[sdl] the first picture came after %.1f s", s); said = 2; }
    else if (!said && s > 20.0) {
        rt_log("[sdl] no picture after 20 s (active %d, focus %d)", app_active_sent, SDL_GetKeyboardFocus() != NULL);
        said = 1;
    }
}
static void (*game_main)(void);
static void *game_thread(void *p) { (void)p; game_main(); return NULL; }
void rt_cocoa_run(void (*fn)(void)) {
    video_start();
    __atomic_store_n(&running, 1, __ATOMIC_RELEASE);
    game_main = fn;
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256u << 20);   // translated frames are large; the guest recurses deeply at load
    int err = pthread_create(&t, &a, game_thread, NULL);
    if (err) rt_fatal("the game thread was not created (%d)", err);
    pthread_attr_destroy(&a);
    for (;;) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, npresses ? 10 : 250)) do event(&e); while (SDL_PollEvent(&e));
        input_run();
        watch();
    }
}
