// The parts of d3d9_metal.m that change single draws and the presented picture, for Direct3D 9 through DXVK: the
// interface in 4:3, videos in 4:3, the size of the pointer, the film grain, the brightness and the multiplayer line.
// Included in d3d9_linux.h.
#include "notice_text.h"
extern "C" {
int rt_draw_world;
unsigned rt_linux_notice(char *out, size_t n);   // host_sdl.c: the multiplayer line and a number that changes with it

// What the project gives and this version has no use for yet: they belong to the effects that run on Metal.
void d3d9_enh_light_pass(uint32_t, uint32_t, uint32_t, uint32_t) {}
void d3d9_enh_light_dir(float, float, float) {}
void d3d9_enh_light_vs(const char *, const char *, const char *, uint32_t) {}
void d3d9_enh_camera_vs(uint32_t) {}
void d3d9_enh_shadow_target(uint32_t, uint32_t, uint32_t, uint32_t) {}
}

namespace {
struct { std::string source; uint32_t creg; } ui_vs;
struct { uint32_t w, h, fmt, stage, op; } grain;
std::unordered_map<void *, bool> ui_shaders;   // the vertex shaders of d3d9_enh_ui_vs; a new shader can have the address of an old one

// releases an interface that a Get function returned
template <class T> struct Ref {
    T *p = nullptr;
    ~Ref() { if (p) p->Release(); }
    Ref() = default;
    Ref(const Ref &) = delete;
    T *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// the debug information of a shader names its source file
bool is_ui_shader(const uint32_t *tok, size_t n) {
    size_t len = ui_vs.source.size();
    for (size_t i = 1; len && i < n && (tok[i] & 0xFFFF) == 0xFFFE; ) {
        size_t words = (tok[i] >> 16) & 0x7FFF;
        if (i + 1 + words > n) return false;
        if (words >= 1 && tok[i + 1] == MAKEFOURCC('D', 'B', 'U', 'G')) {
            const char *b = (const char *)&tok[i + 2];
            size_t bytes = (words - 1) * 4;
            for (size_t j = 0; j + len < bytes; j++)
                if ((!j || b[j - 1] == '\\' || b[j - 1] == '/') && !memcmp(b + j, ui_vs.source.c_str(), len + 1)) return true;
        }
        i += 1 + words;
    }
    return false;
}

uint32_t vertex_count(uint32_t type, uint32_t prims) {
    switch (type) {
    case D3DPT_POINTLIST: return prims;
    case D3DPT_LINELIST: return prims * 2;
    case D3DPT_LINESTRIP: return prims + 1;
    case D3DPT_TRIANGLELIST: return prims * 3;
    default: return prims + 2;
    }
}

// the vertices of a draw, in guest memory
struct Vertices {
    const uint8_t *data = nullptr;    // vertex 0
    uint64_t size = 0;
    uint32_t stride = 0;
    const uint8_t *index = nullptr;   // the first index, or no indices
    uint64_t indices = 0;             // how many there are
    bool wide = false;
    int64_t first = 0;                // added to each index, or the first vertex
    const uint8_t *at(uint32_t i, uint32_t need) const {
        int64_t v = first;
        if (index) {
            if (i >= indices) return nullptr;
            if (wide) { uint32_t t; memcpy(&t, index + 4ull * i, 4); v += t; }
            else { uint16_t t; memcpy(&t, index + 2ull * i, 2); v += t; }
        } else v += i;
        return v < 0 || (uint64_t)v * stride + need > size ? nullptr : data + (uint64_t)v * stride;
    }
};
const uint8_t *buffer_memory(IUnknown *host, uint32_t *size) {
    std::lock_guard<std::mutex> l(g_mu);
    auto it = g_wraps.find(host);
    if (it == g_wraps.end() || !it->second->staging) return nullptr;
    *size = it->second->size;
    return (const uint8_t *)G2H(it->second->staging);
}

// where a draw goes: x * kx + bx, y * ky + by, in pixels of the back buffer
struct Place { float kx = 1, ky = 1, bx = 0, by = 0; bool video = false, vertices = false; uint32_t pos = 0; };

Place ui_place(IDirect3DDevice9 *d, const Vertices &v, uint32_t n) {
    const Place none;
    if (ui_vs.source.empty() || rt_draw_world || !v.data || !v.stride || !bb_w || !bb_h) return none;
    const double shape = 4.0 / 3.0, aspect = (double)bb_w / bb_h;
    bool wide = aspect > shape + 1e-6;
    Ref<IDirect3DVertexShader9> vs;
    d->GetVertexShader(&vs.p);
    if (vs) {
        auto it = ui_shaders.find(vs.p);
        if (!wide || it == ui_shaders.end() || !it->second) return none;
    }
    Ref<IDirect3DVertexDeclaration9> decl;
    D3DVERTEXELEMENT9 el[MAXD3DDECLLENGTH + 1];
    UINT nel = 0;
    if (FAILED(d->GetVertexDeclaration(&decl.p)) || !decl || FAILED(decl->GetDeclaration(nullptr, &nel)) || nel > MAXD3DDECLLENGTH + 1 ||
        FAILED(decl->GetDeclaration(el, &nel))) return none;
    const D3DVERTEXELEMENT9 *pos = nullptr;
    for (UINT i = 0; i < nel && el[i].Stream != 0xFF && !pos; i++)
        if (!el[i].Stream && !el[i].UsageIndex && el[i].Usage == (vs ? D3DDECLUSAGE_POSITION : D3DDECLUSAGE_POSITIONT)) pos = &el[i];
    if (!pos) return none;
    bool shorts = pos->Type == D3DDECLTYPE_SHORT2 || pos->Type == D3DDECLTYPE_SHORT4;
    if (!shorts && pos->Type != D3DDECLTYPE_FLOAT2 && pos->Type != D3DDECLTYPE_FLOAT3 && pos->Type != D3DDECLTYPE_FLOAT4) return none;
    Ref<IDirect3DSurface9> target, back;
    if (FAILED(d->GetRenderTarget(0, &target.p)) || FAILED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back.p)) || target.p != back.p) return none;

    float c[4] = {1.0f / bb_w, 0, 0, 0};
    if (vs && FAILED(d->GetVertexShaderConstantF(ui_vs.creg, c, 1))) return none;
    double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *q = v.at(i, pos->Offset + (shorts ? 2 : 8));
        if (!q) return none;
        q += pos->Offset;
        double x;
        if (shorts) { int16_t t; memcpy(&t, q, 2); x = t; }
        else { float t[2]; memcpy(t, q, 8); x = t[0]; y0 = fmin(y0, t[1]); }
        x = x * c[0] + c[2];
        x0 = fmin(x0, x); x1 = fmax(x1, x);
    }
    if (!(x0 <= x1)) return none;
    Place p;
    float k = wide ? (float)(shape / aspect) : 1.0f, side = (float)bb_w * 0.5f * (1.0f - k);
    if (!vs && n <= 8 && !shorts) {
        p.vertices = true; p.pos = pos->Offset;
        if (x1 - x0 > 0.5) {   // a video has a texture that changes, or one in 4:3
            Ref<IDirect3DBaseTexture9> t;
            D3DSURFACE_DESC s;
            if (!rt_options.pillarbox || !wide || FAILED(d->GetTexture(0, &t.p)) || !t || t->GetType() != D3DRTYPE_TEXTURE ||
                FAILED(static_cast<IDirect3DTexture9 *>(t.p)->GetLevelDesc(0, &s)) || (s.Usage & D3DUSAGE_RENDERTARGET) ||
                (!(s.Usage & D3DUSAGE_DYNAMIC) && s.Width * 3 != s.Height * 4)) return none;
            p.kx = k; p.bx = side; p.video = true;
            return p;
        }
        // the pointer keeps the size of its texture, and its top left corner shows the place
        float size = rt_options.cursor > 0 ? (float)rt_options.cursor / 100.0f : bb_h > 720 ? (float)bb_h / 720.0f : 1.0f;
        if (size > 8.0f) size = 8.0f;
        p.kx = p.ky = size;
        p.bx = (float)(x0 * bb_w) * k + side - (float)(x0 * bb_w) * size;
        p.by = (float)y0 * (1.0f - size);
        return p;
    }
    if (!wide || !vs || (x0 <= 0.001 && x1 >= 0.999)) return none;   // the full width
    p.kx = k; p.bx = side;
    return p;
}

// the stage of the film grain, when this draw has it and the player doesn't want it; else -1
int grain_stage(IDirect3DDevice9 *d) {
    if (!grain.w || !rt_enh || rt_enh->grain != 1) return -1;
    DWORD op = 0;
    if (FAILED(d->GetTextureStageState(grain.stage, D3DTSS_COLOROP, &op)) || op != grain.op) return -1;
    Ref<IDirect3DPixelShader9> ps;
    d->GetPixelShader(&ps.p);
    if (ps) return -1;
    Ref<IDirect3DBaseTexture9> t;
    D3DSURFACE_DESC s;
    if (FAILED(d->GetTexture(grain.stage, &t.p)) || !t || t->GetType() != D3DRTYPE_TEXTURE || FAILED(static_cast<IDirect3DTexture9 *>(t.p)->GetLevelDesc(0, &s)) ||
        s.Width != grain.w || s.Height != grain.h || (uint32_t)s.Format != grain.fmt) return -1;
    return (int)grain.stage;
}

// one draw: `own` makes the game's call
template <class F> uint32_t draw(IDirect3DDevice9 *d, uint32_t type, uint32_t prims, const Vertices &v, bool up, F own) {
    if (!prims || prims > 0x555555) return (uint32_t)own();
    int g = grain_stage(d);
    if (g >= 0) d->SetTextureStageState((DWORD)g, D3DTSS_COLOROP, D3DTOP_DISABLE);
    uint32_t n = vertex_count(type, prims);
    Place p = ui_place(d, v, n);
    HRESULT hr;
    if (p.kx == 1 && p.ky == 1 && p.bx == 0 && p.by == 0) hr = own();
    else {
        D3DVIEWPORT9 vp;
        d->GetViewport(&vp);
        if (p.video) {   // the rest of the picture is black
            D3DVIEWPORT9 all = {0, 0, bb_w, bb_h, 0, 1};
            DWORD scissor = 0;
            d->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissor);
            d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            d->SetViewport(&all);
            d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1, 0);
            d->SetViewport(&vp);
            d->SetRenderState(D3DRS_SCISSORTESTENABLE, scissor);
        }
        if (p.vertices) {   // the viewport doesn't move these vertices
            std::vector<uint8_t> moved((size_t)n * v.stride);
            for (uint32_t i = 0; i < n; i++) {
                const uint8_t *from = v.at(i, v.stride);
                if (!from) from = v.at(i, p.pos + 8);
                size_t have = (size_t)(v.data + v.size - from);
                uint8_t *to = &moved[(size_t)i * v.stride];
                memcpy(to, from, have < v.stride ? have : v.stride);
                float xy[2];
                memcpy(xy, to + p.pos, 8);
                xy[0] = xy[0] * p.kx + p.bx; xy[1] = xy[1] * p.ky + p.by;
                memcpy(to + p.pos, xy, 8);
            }
            Ref<IDirect3DVertexBuffer9> vb;
            UINT off = 0, stride = 0;
            if (!up) d->GetStreamSource(0, &vb.p, &off, &stride);
            hr = d->DrawPrimitiveUP((D3DPRIMITIVETYPE)type, prims, moved.data(), v.stride);
            if (!up) d->SetStreamSource(0, vb.p, off, stride);   // DrawPrimitiveUP clears it
        } else {
            D3DVIEWPORT9 in = vp;
            in.X = (DWORD)lroundf((float)vp.X * p.kx + p.bx); in.Width = (DWORD)lroundf((float)vp.Width * p.kx);
            RECT r, rin;
            d->GetScissorRect(&r);
            rin = r;
            rin.left = (LONG)floorf((float)r.left * p.kx + p.bx); rin.right = (LONG)ceilf((float)r.right * p.kx + p.bx);
            d->SetViewport(&in); d->SetScissorRect(&rin);
            hr = own();
            d->SetViewport(&vp); d->SetScissorRect(&r);
        }
    }
    if (g >= 0) d->SetTextureStageState((DWORD)g, D3DTSS_COLOROP, grain.op);
    return (uint32_t)hr;
}
Vertices bound_vertices(IDirect3DDevice9 *d) {
    Vertices v;
    Ref<IDirect3DVertexBuffer9> vb;
    UINT off = 0;
    uint32_t size = 0;
    if (FAILED(d->GetStreamSource(0, &vb.p, &off, &v.stride)) || !vb) return v;
    const uint8_t *p = buffer_memory(vb.p, &size);
    if (p && off <= size) { v.data = p + off; v.size = size - off; }
    return v;
}
uint32_t m_DrawPrimitive(CPU *c, ComObj *self, const ComMethod *m) {
    auto *d = device_of(self);
    Vertices v;
    if (!rt_draw_world) { v = bound_vertices(d); v.first = M(2); }
    return draw(d, M(1), M(3), v, false, [&] { return d->DrawPrimitive((D3DPRIMITIVETYPE)M(1), M(2), M(3)); });
}
uint32_t m_DrawIndexedPrimitive(CPU *c, ComObj *self, const ComMethod *m) {
    auto *d = device_of(self);
    Vertices v;
    Ref<IDirect3DIndexBuffer9> ib;
    if (!rt_draw_world && SUCCEEDED(d->GetIndices(&ib.p)) && ib) {
        v = bound_vertices(d);
        D3DINDEXBUFFER_DESC s;
        uint32_t size = 0, start = M(5);
        const uint8_t *p = buffer_memory(ib.p, &size);
        ib->GetDesc(&s);
        v.wide = s.Format == D3DFMT_INDEX32;
        uint32_t each = v.wide ? 4 : 2;
        if (p && start <= size / each) { v.index = p + (uint64_t)start * each; v.indices = size / each - start; v.first = (int32_t)M(2); }
        else v.data = nullptr;
    }
    return draw(d, M(1), M(6), v, false, [&] { return d->DrawIndexedPrimitive((D3DPRIMITIVETYPE)M(1), (INT)M(2), M(3), M(4), M(5), M(6)); });
}
uint32_t m_DrawPrimitiveUP(CPU *c, ComObj *self, const ComMethod *m) {
    auto *d = device_of(self);
    Vertices v;
    v.data = (const uint8_t *)gp(M(3)); v.stride = M(4); v.size = (uint64_t)vertex_count(M(1), M(2)) * v.stride;
    return draw(d, M(1), M(2), v, true, [&] { return d->DrawPrimitiveUP((D3DPRIMITIVETYPE)M(1), M(2), v.data, v.stride); });
}
uint32_t m_DrawIndexedPrimitiveUP(CPU *c, ComObj *self, const ComMethod *m) {
    auto *d = device_of(self);
    Vertices v;
    v.data = (const uint8_t *)gp(M(7)); v.stride = M(8); v.size = (uint64_t)(M(2) + M(3)) * v.stride;
    v.index = (const uint8_t *)gp(M(5)); v.wide = M(6) == D3DFMT_INDEX32; v.indices = vertex_count(M(1), M(4));
    if (!v.index) v.data = nullptr;
    return draw(d, M(1), M(4), v, true, [&] {
        return d->DrawIndexedPrimitiveUP((D3DPRIMITIVETYPE)M(1), M(2), M(3), M(4), gp(M(5)), (D3DFORMAT)M(6), gp(M(7)), M(8)); });
}

// ---- brightness ----
// DXVK uses the ramp of the game in its own full-screen mode only, and here the host has the window. So the ramp goes over
// the finished picture: each channel looks up its new value in a texture with one row per channel.
D3DGAMMARAMP ramp;
bool ramp_set, ramp_dirty;
struct { IDirect3DTexture9 *copy, *table; IDirect3DPixelShader9 *shader; IDirect3DStateBlock9 *state; } ramp_pass;

void ramp_reset() {
    for (int i = 0; i < 256; i++) ramp.red[i] = ramp.green[i] = ramp.blue[i] = (WORD)(i * 257);
    ramp_set = false;
}
// before Reset: these belong to the old back buffer
void ramp_release() {
    if (ramp_pass.copy) ramp_pass.copy->Release();
    if (ramp_pass.table) ramp_pass.table->Release();
    if (ramp_pass.shader) ramp_pass.shader->Release();
    if (ramp_pass.state) ramp_pass.state->Release();
    ramp_pass = {};
    ramp_dirty = true;
}
// The brightness curve of the Xbox version (d3d9_metal.m, gamma_xbox)
void ramp_xbox(WORD *r) {
    static uint8_t pc[11][256], xbox[11][256];
    static bool ready;
    for (int s = 0; !ready && s <= 10; s++)
        for (int i = 0; i < 256; i++) {
            pc[s][i] = (uint8_t)(255.0 * pow(i / 255.0, 1.0 / (0.5 + s * 0.10)));
            xbox[s][i] = (uint8_t)(255.0 * pow(i / 255.0, 1.0 / (0.5 + s * 0.07)));
        }
    ready = true;
    if (memcmp(r, r + 256, 512) || memcmp(r, r + 512, 512)) return;
    int best = -1, best_error = 513;
    for (int s = 0; s <= 10; s++) {
        int error = 0, i = 0;
        for (; i < 256; i++) { int e = abs((r[i] >> 8) - pc[s][i]); if (e > 2) break; error += e; }
        if (i == 256 && error < best_error) { best = s; best_error = error; }
    }
    for (int i = 0; best >= 0 && i < 256; i++) r[i] = r[i + 256] = r[i + 512] = (WORD)(xbox[best][i] << 8);
}
uint32_t m_SetGammaRamp(CPU *c, ComObj *, const ComMethod *) {
    if (M(1) || !M(3)) return 0;
    memcpy(&ramp, G2H(M(3)), sizeof ramp);
    if (rt_options.xbox_brightness) ramp_xbox(ramp.red);
    ramp_set = false;
    for (int i = 0; i < 256; i++)
        if (ramp.red[i] >> 8 != i || ramp.green[i] >> 8 != i || ramp.blue[i] >> 8 != i) ramp_set = true;
    ramp_dirty = true;
    return 0;
}
uint32_t m_GetGammaRamp(CPU *c, ComObj *, const ComMethod *) {
    if (!M(1) && M(2)) memcpy(G2H(M(2)), &ramp, sizeof ramp);
    return 0;
}
bool ramp_make(IDirect3DDevice9 *d, const D3DSURFACE_DESC &s) {
    // ps_2_0: r0 = picture(t0); r0.rgb = r0 * 255/256 + 1/512; result = (table(r0.r, row 1), table(r0.g, row 2), table(r0.b, row 3))
    static const DWORD code[] = {0xFFFF0200,
        0x05000051, 0xA00F0000, 0x3F7F0000, 0x3B000000, 0, 0x3F800000,             // def c0, 255/256, 1/512, 0, 1
        0x05000051, 0xA00F0001, 0x3E2AAAAB, 0x3F000000, 0x3F555555, 0,             // def c1, 1/6, 3/6, 5/6, 0
        0x0200001F, 0x80000000, 0xB0030000, 0x0200001F, 0x90000000, 0xA00F0800, 0x0200001F, 0x90000000, 0xA00F0801,
        0x03000042, 0x800F0000, 0xB0E40000, 0xA0E40800,                            // texld r0, t0, s0
        0x04000004, 0x80070000, 0x80E40000, 0xA0000000, 0xA0550000,                // mad r0.xyz, r0, c0.x, c0.y
        0x02000001, 0x80010001, 0x80000000, 0x02000001, 0x80020001, 0xA0000001, 0x03000042, 0x800F0001, 0x80E40001, 0xA0E40801,
        0x02000001, 0x80010002, 0x80550000, 0x02000001, 0x80020002, 0xA0550001, 0x03000042, 0x800F0002, 0x80E40002, 0xA0E40801,
        0x02000001, 0x80010003, 0x80AA0000, 0x02000001, 0x80020003, 0xA0AA0001, 0x03000042, 0x800F0003, 0x80E40003, 0xA0E40801,
        0x02000001, 0x80010000, 0x80E40001, 0x02000001, 0x80020000, 0x80E40002, 0x02000001, 0x80040000, 0x80E40003,
        0x02000001, 0x800F0800, 0x80E40000, 0x0000FFFF};                           // mov oC0, r0
    if (ramp_pass.state) return true;
    return SUCCEEDED(d->CreateTexture(s.Width, s.Height, 1, D3DUSAGE_RENDERTARGET, s.Format, D3DPOOL_DEFAULT, &ramp_pass.copy, nullptr)) &&
           SUCCEEDED(d->CreateTexture(256, 3, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &ramp_pass.table, nullptr)) &&
           SUCCEEDED(d->CreatePixelShader(code, &ramp_pass.shader)) && SUCCEEDED(d->CreateStateBlock(D3DSBT_ALL, &ramp_pass.state));
}
void ramp_apply(IDirect3DDevice9 *d) {
    if (!ramp_set || screen.pp[8]) return;   // a game in a window has no ramp
    Ref<IDirect3DSurface9> back, copy, target, depth;
    D3DSURFACE_DESC s;
    if (FAILED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back.p)) || FAILED(back->GetDesc(&s))) return;
    if (!ramp_make(d, s) || FAILED(ramp_pass.copy->GetSurfaceLevel(0, &copy.p))) {
        static bool said;
        if (!said) rt_log("[d3d9] the brightness setting of the game has no effect: its pass can't be made");
        said = true;
        ramp_release();
        return;
    }
    if (ramp_dirty) {
        D3DLOCKED_RECT l;
        if (FAILED(ramp_pass.table->LockRect(0, &l, nullptr, D3DLOCK_DISCARD))) return;
        const WORD *rows[3] = {ramp.red, ramp.green, ramp.blue};
        for (int y = 0; y < 3; y++)
            for (int i = 0; i < 256; i++) ((uint32_t *)((char *)l.pBits + y * l.Pitch))[i] = (uint32_t)(rows[y][i] >> 8) * 0x01010101u;
        ramp_pass.table->UnlockRect(0);
        ramp_dirty = false;
    }
    ramp_pass.state->Capture();
    d->GetRenderTarget(0, &target.p);
    d->GetDepthStencilSurface(&depth.p);
    d->StretchRect(back.p, nullptr, copy.p, nullptr, D3DTEXF_NONE);
    d->SetRenderTarget(0, back.p);   // sets the whole surface as the viewport
    d->SetDepthStencilSurface(nullptr);
    static const DWORD off[] = {D3DRS_ZENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_STENCILENABLE, D3DRS_FOGENABLE,
                                D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_CLIPPLANEENABLE};
    for (DWORD r : off) d->SetRenderState((D3DRENDERSTATETYPE)r, 0);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    d->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    for (DWORD i = 0; i < 2; i++) {
        d->SetTexture(i, i ? ramp_pass.table : ramp_pass.copy);
        for (D3DSAMPLERSTATETYPE f : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER}) d->SetSamplerState(i, f, D3DTEXF_POINT);
        d->SetSamplerState(i, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        d->SetSamplerState(i, D3DSAMP_SRGBTEXTURE, 0);
        for (D3DSAMPLERSTATETYPE a : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV}) d->SetSamplerState(i, a, D3DTADDRESS_CLAMP);
    }
    d->SetVertexShader(nullptr);
    d->SetPixelShader(ramp_pass.shader);
    d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    float w = (float)s.Width - 0.5f, h = (float)s.Height - 0.5f;
    const float v[4][6] = {{-0.5f, -0.5f, 0, 1, 0, 0}, {w, -0.5f, 0, 1, 1, 0}, {-0.5f, h, 0, 1, 0, 1}, {w, h, 0, 1, 1, 1}};
    if (SUCCEEDED(d->BeginScene())) { d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]); d->EndScene(); }
    d->SetRenderTarget(0, target.p);
    d->SetDepthStencilSurface(depth.p);
    ramp_pass.state->Apply();
}

// ---- the multiplayer line ----
// SDL draws no text, so the line of the multiplayer code (rt_cocoa_notice in host_sdl.c) goes over the finished picture
// here, after the brightness, as cocoa32.m shows it on macOS: centred, near the bottom, white on dark grey.
struct { IDirect3DTexture9 *tex; IDirect3DStateBlock9 *state; unsigned gen, bb_w, bb_h; int w, h; bool made, failed; } notice;

// before Reset and a new device
void notice_release() {
    if (notice.tex) notice.tex->Release();
    if (notice.state) notice.state->Release();
    bool failed = notice.failed;
    notice = {};
    notice.failed = failed;
}
// the picture is made again when the text or the size of the back buffer changes
bool notice_make(IDirect3DDevice9 *d, const char *text, const D3DSURFACE_DESC &s, float k) {
    if (notice.tex) notice.tex->Release();
    notice.tex = nullptr;
    std::vector<uint32_t> px;
    int max_w = (int)(s.Width * 0.8f / k) - 2 * notice_text::PAD_X;
    if (!notice_text::paint(text, max_w, px, notice.w, notice.h)) return true;
    D3DLOCKED_RECT l;
    if (FAILED(d->CreateTexture(notice.w, notice.h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &notice.tex, nullptr)) ||
        FAILED(notice.tex->LockRect(0, &l, nullptr, 0)))
        return false;
    for (int y = 0; y < notice.h; y++) memcpy((char *)l.pBits + y * l.Pitch, &px[(size_t)y * notice.w], (size_t)notice.w * 4);
    notice.tex->UnlockRect(0);
    return true;
}
void notice_apply(IDirect3DDevice9 *d) {
    char text[256];
    unsigned gen = rt_linux_notice(text, sizeof text);
    if (notice.failed || (!text[0] && !notice.tex)) return;
    Ref<IDirect3DSurface9> back, target, depth;
    D3DSURFACE_DESC s;
    if (FAILED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back.p)) || FAILED(back->GetDesc(&s))) return;
    float k = fminf(fmaxf(s.Height / 1080.0f, 0.5f), 4.0f);   // the letters are 26 pixels high on a picture 1080 high
    if (!notice.made || gen != notice.gen || s.Width != notice.bb_w || s.Height != notice.bb_h) {
        notice.made = true;
        notice.gen = gen;
        notice.bb_w = s.Width;
        notice.bb_h = s.Height;
        if (!notice_make(d, text, s, k) || (!notice.state && FAILED(d->CreateStateBlock(D3DSBT_ALL, &notice.state)))) {
            rt_log("[d3d9] the multiplayer line can't be drawn over the picture");
            notice_release();
            notice.failed = true;
            return;
        }
    }
    if (!notice.tex) return;
    notice.state->Capture();
    d->GetRenderTarget(0, &target.p);
    d->GetDepthStencilSurface(&depth.p);
    d->SetRenderTarget(0, back.p);   // sets the whole surface as the viewport
    d->SetDepthStencilSurface(nullptr);
    static const DWORD off[] = {D3DRS_ZENABLE, D3DRS_ALPHATESTENABLE, D3DRS_STENCILENABLE, D3DRS_FOGENABLE, D3DRS_LIGHTING,
                                D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_CLIPPLANEENABLE, D3DRS_SEPARATEALPHABLENDENABLE};
    for (DWORD r : off) d->SetRenderState((D3DRENDERSTATETYPE)r, 0);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    d->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
    d->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTexture(0, notice.tex);
    d->SetTexture(1, nullptr);
    for (D3DSAMPLERSTATETYPE f : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER}) d->SetSamplerState(0, f, D3DTEXF_LINEAR);
    d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    d->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, 0);
    for (D3DSAMPLERSTATETYPE a : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV}) d->SetSamplerState(0, a, D3DTADDRESS_CLAMP);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    d->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    d->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    d->SetVertexShader(nullptr);
    d->SetPixelShader(nullptr);
    d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    float w = roundf(notice.w * k), h = roundf(notice.h * k);
    float x = roundf((s.Width - w) / 2) - 0.5f, y = roundf(s.Height - 28 * k - h) - 0.5f;
    const float v[4][6] = {{x, y, 0, 1, 0, 0}, {x + w, y, 0, 1, 1, 0}, {x, y + h, 0, 1, 0, 1}, {x + w, y + h, 0, 1, 1, 1}};
    if (SUCCEEDED(d->BeginScene())) { d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]); d->EndScene(); }
    d->SetRenderTarget(0, target.p);
    d->SetDepthStencilSurface(depth.p);
    notice.state->Apply();
}
}   // namespace

extern "C" {
void d3d9_enh_ui_vs(const char *source, uint32_t creg) { ui_vs.source = source; ui_vs.creg = creg; }
void d3d9_enh_grain(uint32_t w, uint32_t h, uint32_t fmt, uint32_t stage, uint32_t op) { grain = {w, h, fmt, stage, op}; }
}
