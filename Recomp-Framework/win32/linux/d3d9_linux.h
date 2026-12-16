// The Linux part of d3d9_bridge.cpp, included in it: the window and the options of rt_enh.h. DXVK draws into the SDL window.
extern "C" {
void rt_cocoa_set_size(uint32_t hwnd, int w, int h);
void rt_cocoa_full_screen(uint32_t hwnd, int on);
bool SDL_GetWindowSizeInPixels(struct SDL_Window *window, int *w, int *h);
}
static uint32_t frame_no, bb_w, bb_h;
extern "C" uint32_t d3d9_frame(void) { return frame_no; }
extern "C" void d3d9_enh_back_buffer(uint32_t *w, uint32_t *h) { *w = bb_w; *h = bb_h; }

namespace {
// The game's presentation parameters. DXVK always draws to a window: the host makes the window cover the screen, on the
// thread that owns it.
struct Screen { uint32_t pp[14], rate; uint64_t due; } screen;

HWND host_window(uint32_t hwnd) { return hwnd ? (HWND)rt_window_layer(hwnd) : nullptr; }
uint32_t guest_window(uint32_t hwnd, HWND host) { return host && hwnd ? hwnd : 0; }

// before CreateDevice and Reset: gpp is the guest's structure
void pp_to_host(uint32_t gpp, uint32_t focus, D3DPRESENT_PARAMETERS *h) {
    for (uint32_t i = 0; i < 14; i++) screen.pp[i] = rd32(gpp + 4 * i);
    if (!screen.pp[7]) screen.pp[7] = focus;
    pp_in(gpp, h);
    h->hDeviceWindow = host_window(screen.pp[7]);
    h->Windowed = TRUE;
    h->FullScreen_RefreshRateInHz = 0;
    if (!rt_options.vsync) h->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
}
// after them
void pp_to_guest(uint32_t gpp, const D3DPRESENT_PARAMETERS *h) {
    uint32_t window = rd32(gpp + 28), windowed = rd32(gpp + 32), hz = rd32(gpp + 48), interval = rd32(gpp + 52);
    pp_out(h, gpp);
    wr32(gpp + 28, window); wr32(gpp + 32, windowed); wr32(gpp + 48, hz); wr32(gpp + 52, interval);
    uint32_t *p = screen.pp;
    p[0] = bb_w = h->BackBufferWidth; p[1] = bb_h = h->BackBufferHeight;
    rt_log("[d3d9] %ux%u, %s", bb_w, bb_h, p[8] ? "in a window" : "full screen");
    if (!p[8]) rt_cocoa_set_size(p[7], (int)bb_w, (int)bb_h);
    rt_cocoa_full_screen(p[7], !(p[8] || rt_options.windowed));
    // a full-screen game runs at the rate it asks for, whatever the rate of the screen (d3d9_metal.m, frame pacing)
    screen.rate = p[8] ? 0 : rt_options.fps > 0 ? (uint32_t)rt_options.fps : p[13] != 0x80000000u ? p[12] : 0;
    screen.due = 0;
}
void pace() {
    if (!screen.rate) return;
    uint64_t period = 1000000000ull / screen.rate, now = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    if (!screen.due || now > screen.due + period) { screen.due = now + period; return; }
    if (now < screen.due) {
        struct timespec t = {(time_t)(screen.due / 1000000000ull), (long)(screen.due % 1000000000ull)};
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr) == EINTR) { }
    }
    screen.due += period;
}

IDirect3DDevice9 *device_of(ComObj *self) { return reinterpret_cast<IDirect3DDevice9 *>(reinterpret_cast<Wrap *>(self)->host); }
}   // namespace
#include "d3d9_draw.h"
namespace {
// The display modes, as in d3d9_metal.m: common sizes that fit the screen, the screen itself and the player's resolution,
// at the 60 Hz that the game asks for. The real modes don't matter, because the game always draws in a window.
std::vector<std::pair<uint32_t, uint32_t>> mode_list() {
    static const uint16_t common[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1152, 864}, {1280, 720}, {1280, 768}, {1280, 800},
                                         {1280, 960}, {1280, 1024}, {1360, 768}, {1366, 768}, {1440, 900}, {1600, 900}, {1600, 1200},
                                         {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600}};
    int sw = 0, sh = 0;
    rt_cocoa_screen_size(&sw, &sh);
    std::vector<std::pair<uint32_t, uint32_t>> v;
    auto add = [&v](int w, int h) {
        std::pair<uint32_t, uint32_t> m(w, h);
        if (w > 0 && h > 0 && std::find(v.begin(), v.end(), m) == v.end()) v.push_back(m);
    };
    for (auto &s : common) if (s[0] <= sw && s[1] <= sh) add(s[0], s[1]);
    add(sw, sh);
    add(rt_options.width, rt_options.height);
    return v;
}
void write_mode(uint32_t p, uint32_t w, uint32_t h) { wr32(p, w); wr32(p + 4, h); wr32(p + 8, 60); wr32(p + 12, D3DFMT_X8R8G8B8); }
uint32_t m_GetAdapterModeCount(CPU *c, ComObj *self, const ComMethod *m) {
    return M(1) || M(2) != D3DFMT_X8R8G8B8 ? 0 : (uint32_t)mode_list().size();
}
uint32_t m_EnumAdapterModes(CPU *c, ComObj *self, const ComMethod *m) {
    if (M(1) || !M(4)) return (uint32_t)D3DERR_INVALIDCALL;
    if (M(2) != D3DFMT_X8R8G8B8) return (uint32_t)D3DERR_NOTAVAILABLE;
    auto modes = mode_list();
    if (M(3) >= modes.size()) return (uint32_t)D3DERR_INVALIDCALL;
    write_mode(M(4), modes[M(3)].first, modes[M(3)].second);
    return 0;
}
uint32_t m_GetAdapterDisplayMode(CPU *c, ComObj *self, const ComMethod *m) {
    if (M(1) || !M(2)) return (uint32_t)D3DERR_INVALIDCALL;
    int w = 0, h = 0;
    rt_cocoa_screen_size(&w, &h);
    write_mode(M(2), (uint32_t)w, (uint32_t)h);
    return 0;
}
uint32_t m_GetDisplayMode(CPU *c, ComObj *self, const ComMethod *m) {
    if (M(1) || !M(2)) return (uint32_t)D3DERR_INVALIDCALL;
    int w = (int)bb_w, h = (int)bb_h;
    if (screen.pp[8]) rt_cocoa_screen_size(&w, &h);
    write_mode(M(2), (uint32_t)w, (uint32_t)h);
    return 0;
}
uint32_t m_CreateDevice(CPU *c, ComObj *self, const ComMethod *m) {
    auto *d = reinterpret_cast<IDirect3D9 *>(reinterpret_cast<Wrap *>(self)->host);
    if (!M(5) || !M(6)) return (uint32_t)D3DERR_INVALIDCALL;
    D3DPRESENT_PARAMETERS pp = {};
    pp_to_host(M(5), M(3), &pp);
    IDirect3DDevice9 *dev = nullptr;
    // DXVK makes its own threads, and the game's float settings are in its CPU state, not in the processor
    HRESULT hr = d->CreateDevice(M(1), (D3DDEVTYPE)M(2), host_window(M(3)), M(4) | D3DCREATE_FPU_PRESERVE, &pp, &dev);
    wr32(M(6), SUCCEEDED(hr) ? wrap(dev, 'd') : 0);
    if (SUCCEEDED(hr)) { pp_to_guest(M(5), &pp); ramp_reset(); notice_release(); }
    else rt_log("[d3d9] CreateDevice failed (0x%x)", (unsigned)hr);
    return (uint32_t)hr;
}
uint32_t m_Reset(CPU *c, ComObj *self, const ComMethod *m) {
    if (!M(1)) return (uint32_t)D3DERR_INVALIDCALL;
    D3DPRESENT_PARAMETERS pp = {};
    pp_to_host(M(1), screen.pp[7], &pp);
    ramp_release();
    notice_release();
    HRESULT hr = device_of(self)->Reset(&pp);
    if (SUCCEEDED(hr)) pp_to_guest(M(1), &pp);
    else rt_log("[d3d9] Reset failed (0x%x)", (unsigned)hr);
    return (uint32_t)hr;
}
// The picture keeps its shape in a window of another shape, between black bars (host_sdl.c puts the pointer there too).
// False: it fills the window.
bool picture_place(uint32_t hwnd, RECT *r) {
    int w = 0, h = 0;
    auto *win = (struct SDL_Window *)host_window(hwnd ? hwnd : screen.pp[7]);
    if (!win || !bb_w || !bb_h || !SDL_GetWindowSizeInPixels(win, &w, &h) || w <= 0 || h <= 0) return false;
    double k = fmin((double)w / bb_w, (double)h / bb_h);
    int pw = (int)lround(bb_w * k), ph = (int)lround(bb_h * k);
    if (pw < 1 || ph < 1 || (w - pw < 2 && h - ph < 2)) return false;
    r->left = (w - pw) / 2; r->top = (h - ph) / 2;
    r->right = r->left + pw; r->bottom = r->top + ph;
    return true;
}
uint32_t m_Present(CPU *c, ComObj *self, const ComMethod *m) {
    ramp_apply(device_of(self));
    notice_apply(device_of(self));
    RECT place;
    const RECT *to = (const RECT *)gp(M(2));
    if (!to && picture_place(M(3), &place)) to = &place;
    HRESULT hr = device_of(self)->Present((const RECT *)gp(M(1)), to, host_window(M(3)), nullptr);
    frame_no++;
    pace();
    rt_pause_point();
    return (uint32_t)hr;
}
// anisotropic filtering for every texture with mipmaps (rt_enh.h)
uint32_t m_SetSamplerState(CPU *c, ComObj *self, const ComMethod *m) {
    auto *d = device_of(self);
    uint32_t s = M(1), state = M(2), v = M(3);
    int level = rt_enh ? rt_enh->aniso : 0;
    HRESULT hr = d->SetSamplerState(s, (D3DSAMPLERSTATETYPE)state, v);
    if (level < 1 || level > 4 || (state != D3DSAMP_MINFILTER && state != D3DSAMP_MIPFILTER && state != D3DSAMP_MAXANISOTROPY)) return (uint32_t)hr;
    static uint32_t min_of[16], mip_of[16], max_of[16];   // the game's own values
    if (s < 16) {
        (state == D3DSAMP_MINFILTER ? min_of : state == D3DSAMP_MIPFILTER ? mip_of : max_of)[s] = v;
        bool on = mip_of[s] != D3DTEXF_NONE && min_of[s] >= D3DTEXF_LINEAR;
        d->SetSamplerState(s, D3DSAMP_MINFILTER, on ? (DWORD)D3DTEXF_ANISOTROPIC : min_of[s] ? min_of[s] : (DWORD)D3DTEXF_POINT);
        d->SetSamplerState(s, D3DSAMP_MAXANISOTROPY, on ? 1u << level : max_of[s] ? max_of[s] : 1);
    }
    return (uint32_t)hr;
}
// another shader in place of the game's (rt_shader_replace, as in d3d9_metal.m)
size_t shader_words(const uint32_t *t) {
    size_t n = 1;
    for (; n < 65536; ) {
        uint32_t op = t[n] & 0xFFFF;
        if (op == 0xFFFF) return n + 1;
        n += op == 0xFFFE ? 1 + ((t[n] >> 16) & 0x7FFF) : 1;   // a comment, else word by word
    }
    return 0;
}
}   // namespace
extern "C" { const uint32_t *(*rt_shader_replace)(int ps, const uint32_t *tok, size_t n, size_t *out_n); }
namespace {
uint32_t make_shader(CPU *c, ComObj *self, int ps) {
    if (!M(1) || !M(2)) return (uint32_t)D3DERR_INVALIDCALL;
    const uint32_t *tok = (const uint32_t *)G2H(M(1));
    size_t n = shader_words(tok), rn = 0;
    const uint32_t *r = n && rt_shader_replace ? rt_shader_replace(ps, tok, n, &rn) : nullptr;
    void *out = nullptr;
    HRESULT hr = ps ? device_of(self)->CreatePixelShader((const DWORD *)(r ? r : tok), (IDirect3DPixelShader9 **)&out)
                    : device_of(self)->CreateVertexShader((const DWORD *)(r ? r : tok), (IDirect3DVertexShader9 **)&out);
    if (SUCCEEDED(hr) && !ps) ui_shaders[out] = n && is_ui_shader(tok, n);
    wr32(M(2), SUCCEEDED(hr) ? wrap(out, ps ? 'P' : 'K') : 0);
    return (uint32_t)hr;
}
uint32_t m_CreateVertexShader(CPU *c, ComObj *self, const ComMethod *m) { return make_shader(c, self, 0); }
uint32_t m_CreatePixelShader(CPU *c, ComObj *self, const ComMethod *m) { return make_shader(c, self, 1); }
}   // namespace
