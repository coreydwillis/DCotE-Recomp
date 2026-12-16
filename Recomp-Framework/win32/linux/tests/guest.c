// A small Windows program that the checks translate and run, because they can't use a game. It writes what works to
// results.txt. linux.mk builds it with MinGW, without a C library.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>

static HANDLE out;
static int failed;
static void say(const char *s) { DWORD n; WriteFile(out, s, (DWORD)lstrlenA(s), &n, NULL); }
static void check(const char *name, int ok) {
    say(ok ? "ok   " : "FAIL "); say(name); say("\r\n");
    if (!ok) failed++;
}

// the operands come from memory, so the compiler can't work out the results itself
static volatile int a = 1234567, b = -89;
static volatile unsigned u = 0xDEADBEEF;
static volatile float f = 2.5f;
static volatile double d = 1e10;
static int numbers(void) {
    return a * b == -109876463 && a / b == -13871 && a % b == 48 && (u >> 7 | u << 25) == 0xDFBD5B7D && (long long)a * u == 4612254113298953ll
        && (int)(f * 1000.0f) == 2500 && d / 4.0 == 2.5e9 && (unsigned)(d / 1e4) == 1000000u;
}
static volatile float x[4] = {1, 2, 3, 4}, y[4] = {0.5f, 0.25f, 2, -1};
static int vectors(void) {
    float r[4];
    __asm__("movups %1, %%xmm0\n movups %2, %%xmm1\n mulps %%xmm1, %%xmm0\n shufps $0x1B, %%xmm0, %%xmm0\n movups %%xmm0, %0"
            : "=m"(r) : "m"(x), "m"(y) : "xmm0", "xmm1");
    return r[0] == -4 && r[1] == 6 && r[2] == 0.5f && r[3] == 0.5f;
}
// The translator finds a function by a direct call or by the filler bytes of Microsoft's compiler before it. MinGW has
// other filler bytes, so each function that Windows or a table calls also has a direct call here.
static int __attribute__((noinline)) __cdecl twice(int v) { return v * 2; }
static int __attribute__((noinline)) __cdecl plus7(int v) { return v + 7; }
static int (__cdecl *volatile table[2])(int) = {twice, plus7};
static const char *word(int n) {
    switch (n) { case 0: return "zero"; case 1: return "one"; case 2: return "two"; case 3: return "three"; case 4: return "four"; case 5: return "five"; default: return "many"; }
}

static volatile LONG count;
static HANDLE go;
static DWORD __attribute__((noinline)) WINAPI worker(void *p) {
    WaitForSingleObject(go, INFINITE);
    for (int i = 0; i < 100000; i++) InterlockedIncrement(&count);
    return (DWORD)(UINT_PTR)p;
}
static int threads(void) {
    HANDLE t[4];
    go = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!a) worker(NULL);
    for (int i = 0; i < 4; i++) t[i] = CreateThread(NULL, 0, worker, (void *)(UINT_PTR)(i + 10), 0, NULL);
    SetEvent(go);
    DWORD code = 0;
    int ok = WaitForMultipleObjects(4, t, TRUE, 10000) == WAIT_OBJECT_0;
    GetExitCodeThread(t[2], &code);
    return ok && code == 12 && count == 400000;
}

static int files(void) {
    char text[32] = {0};
    DWORD n = 0;
    // the file is Data/Hello.txt: Windows doesn't look at the case
    HANDLE h = CreateFileA("DATA\\hello.TXT", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ReadFile(h, text, 5, &n, NULL);
    CloseHandle(h);
    WIN32_FIND_DATAA found;
    h = FindFirstFileA("data\\*.txt", &found);
    int listed = h != INVALID_HANDLE_VALUE && found.cFileName[0] == 'H';
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
    return n == 5 && text[0] == 'h' && text[4] == 'o' && listed;
}

static int created, key, active;
static HWND main_window;
static LRESULT __attribute__((noinline)) CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_CREATE) created = 1;
    if (m == WM_KEYDOWN) key = (int)wp;
    if (m == WM_ACTIVATEAPP) active = wp != 0;
    return DefWindowProcA(w, m, wp, lp);
}
static int window(void) {
    WNDCLASSEXA c = {0};
    c.cbSize = sizeof c; c.lpfnWndProc = proc; c.lpszClassName = "Test"; c.hInstance = GetModuleHandleA(NULL);
    if (!a) proc(NULL, 0, 0, 0);
    RegisterClassExA(&c);
    HWND w = CreateWindowExA(0, "Test", "Test", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, NULL, NULL, c.hInstance, NULL);
    if (!w || !created) return 0;
    main_window = w;
    ShowWindow(w, SW_SHOW);
    // the W key comes from RT_INPUT
    for (DWORD t0 = GetTickCount(); !key && GetTickCount() - t0 < 10000; Sleep(5)) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
    }
    return key == 'W';
}

// Direct3D 9: a blue picture with a red triangle in it, read back
static IDirect3DDevice9 *device;
static D3DPRESENT_PARAMETERS pp;
static DWORD pixel(int px, int py) {
    IDirect3DSurface9 *back = NULL, *copy = NULL, *plain = NULL;   // plain: one sample for each pixel
    D3DLOCKED_RECT lock;
    DWORD v = 1;
    IDirect3DDevice9_GetRenderTarget(device, 0, &back);
    IDirect3DDevice9_CreateOffscreenPlainSurface(device, pp.BackBufferWidth, pp.BackBufferHeight, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, NULL);
    IDirect3DDevice9_CreateRenderTarget(device, pp.BackBufferWidth, pp.BackBufferHeight, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &plain, NULL);
    if (back && copy && plain && SUCCEEDED(IDirect3DDevice9_StretchRect(device, back, NULL, plain, NULL, D3DTEXF_NONE)) &&
        SUCCEEDED(IDirect3DDevice9_GetRenderTargetData(device, plain, copy)) &&
        SUCCEEDED(IDirect3DSurface9_LockRect(copy, &lock, NULL, D3DLOCK_READONLY))) {
        v = ((DWORD *)((char *)lock.pBits + py * lock.Pitch))[px] & 0xFFFFFF;
        IDirect3DSurface9_UnlockRect(copy);
    }
    if (plain) IDirect3DSurface9_Release(plain);
    if (copy) IDirect3DSurface9_Release(copy);
    if (back) IDirect3DSurface9_Release(back);
    return v;
}
static IDirect3D9 *d3d;
// the list has the screen itself, and every mode has the 60 Hz that a game asks for, whatever the screen has
static int display_modes(void) {
    D3DDISPLAYMODE now, m;
    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d || FAILED(IDirect3D9_GetAdapterDisplayMode(d3d, 0, &now))) return 0;
    UINT n = IDirect3D9_GetAdapterModeCount(d3d, 0, D3DFMT_X8R8G8B8);
    int found = 0;
    for (UINT i = 0; i < n; i++) {
        if (FAILED(IDirect3D9_EnumAdapterModes(d3d, 0, D3DFMT_X8R8G8B8, i, &m)) || m.RefreshRate != 60) return 0;
        found += m.Width == now.Width && m.Height == now.Height;
    }
    return found == 1 && (int)now.Width == GetSystemMetrics(SM_CXSCREEN) && FAILED(IDirect3D9_EnumAdapterModes(d3d, 0, D3DFMT_X8R8G8B8, n, &m));
}
static int graphics_start(void) {
    if (!d3d) return 0;
    pp.BackBufferWidth = 640; pp.BackBufferHeight = 480; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = main_window; pp.FullScreen_RefreshRateInHz = 60;
    pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    return SUCCEEDED(IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, main_window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &device)) &&
           device && pp.hDeviceWindow == main_window && !pp.Windowed;
}
typedef struct { float x, y, z, w; DWORD color; } Vertex;
static int graphics_draw(void) {
    static const Vertex v[3] = {{100, 100, 0.5f, 1, 0xFFFF0000}, {500, 100, 0.5f, 1, 0xFFFF0000}, {100, 400, 0.5f, 1, 0xFFFF0000}};
    IDirect3DVertexBuffer9 *vb = NULL;
    void *to = NULL;
    if (!device || FAILED(IDirect3DDevice9_CreateVertexBuffer(device, sizeof v, D3DUSAGE_WRITEONLY, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, D3DPOOL_MANAGED, &vb, NULL)) ||
        FAILED(IDirect3DVertexBuffer9_Lock(vb, 0, 0, &to, 0))) return 0;
    for (unsigned i = 0; i < sizeof v / 4; i++) ((volatile DWORD *)to)[i] = ((const DWORD *)v)[i];
    IDirect3DVertexBuffer9_Unlock(vb);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF0000FF, 1.0f, 0);
    IDirect3DDevice9_BeginScene(device);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_SetStreamSource(device, 0, vb, 0, sizeof(Vertex));
    IDirect3DDevice9_DrawPrimitive(device, D3DPT_TRIANGLELIST, 0, 1);
    IDirect3DDevice9_EndScene(device);
    return pixel(150, 150) == 0xFF0000 && pixel(600, 450) == 0x0000FF;
}
// on a wide screen the pointer keeps its shape and moves with the interface, which is in the 4:3 area in the middle
static int graphics_pointer(void) {
    static const Vertex v[4] = {{100, 100, 0, 1, 0xFFFF0000}, {164, 100, 0, 1, 0xFFFF0000}, {100, 164, 0, 1, 0xFFFF0000}, {164, 164, 0, 1, 0xFFFF0000}};
    if (!device) return 0;
    pp.BackBufferWidth = 1280; pp.BackBufferHeight = 720;
    if (FAILED(IDirect3DDevice9_Reset(device, &pp))) return 0;
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF0000FF, 1.0f, 0);
    IDirect3DDevice9_BeginScene(device);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex));
    IDirect3DDevice9_EndScene(device);
    return pixel(110, 110) == 0x0000FF && pixel(230, 110) == 0x0000FF && pixel(240, 110) == 0xFF0000 && pixel(290, 160) == 0xFF0000 && pixel(305, 110) == 0x0000FF;
}
// the brightness setting of a game is a gamma ramp
static int graphics_brightness(void) {
    static D3DGAMMARAMP ramp;
    if (!device) return 0;
    for (int i = 0; i < 256; i++) { ramp.red[i] = (WORD)((i > 127 ? 255 : i * 2) << 8); ramp.green[i] = (WORD)(i << 8); ramp.blue[i] = (WORD)((i / 2) << 8); }
    IDirect3DDevice9_SetGammaRamp(device, 0, 0, &ramp);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xFF404080, 1.0f, 0);
    IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
    // the picture that was shown is in the only back buffer
    DWORD shown = pixel(600, 300);
    say("     shown: "); char hex[9] = {0};
    for (int i = 0; i < 6; i++) hex[i] = "0123456789ABCDEF"[shown >> (20 - 4 * i) & 15];
    say(hex); say("\r\n");
    return shown == 0x804040;
}
// 4x MSAA: an edge has colors between those of the triangle and of the background, also after the brightness pass
static int graphics_smooth(void) {
    static const Vertex v[3] = {{100, 100, 0.5f, 1, 0xFFFF0000}, {500, 100, 0.5f, 1, 0xFFFF0000}, {100, 400, 0.5f, 1, 0xFFFF0000}};
    static D3DGAMMARAMP ramp;
    if (!device) return 0;
    for (int i = 0; i < 256; i++) ramp.red[i] = ramp.green[i] = ramp.blue[i] = (WORD)((i / 2) << 8);
    IDirect3DDevice9_SetGammaRamp(device, 0, 0, &ramp);
    pp.BackBufferWidth = 640; pp.BackBufferHeight = 480; pp.MultiSampleType = D3DMULTISAMPLE_4_SAMPLES;
    if (FAILED(IDirect3DDevice9_Reset(device, &pp)) || pp.MultiSampleType != D3DMULTISAMPLE_4_SAMPLES) return 0;
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF0000FF, 1.0f, 0);
    IDirect3DDevice9_BeginScene(device);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, v, sizeof(Vertex));
    IDirect3DDevice9_EndScene(device);
    if (FAILED(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL))) return 0;
    int between = 0;
    for (unsigned x = 290; x < 310; x++) {
        DWORD red = pixel(x, 250) >> 16 & 255;
        between += red > 5 && red < 122;
    }
    return between && pixel(150, 150) == 0x7F0000 && pixel(600, 450) == 0x00007F;
}
// the multiplayer line (run.c says "Test"): dark grey near the bottom in the middle, over the picture after the brightness
static int graphics_notice(void) {
    if (!device) return 0;
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xFFFFFFFF, 1.0f, 0);
    if (FAILED(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL))) return 0;
    // 640 by 480: the line is drawn at half size, 22 pixels high, 14 above the bottom; under the letters is the grey
    DWORD box = pixel(320, 463), above = pixel(320, 300), grey = box & 255;
    return above == 0x7F7F7F && box == grey * 0x010101u && grey > 0x20 && grey < 0x40;
}
// a full-screen game asks for 60 Hz: 60 pictures take about a second
static int graphics_pace(void) {
    if (!device) return 0;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < 60; i++) {
        IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xFF000000 | (DWORD)i, 1.0f, 0);
        if (FAILED(IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL))) return 0;
    }
    return GetTickCount() - t0 >= 900;
}

void start(void) {
    out = CreateFileA("results.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    check("numbers", numbers());
    check("vectors", vectors());
    check("calls through pointers", twice(a) == a * 2 && plus7(b) == -82 && table[a & 1](5) == 12 && table[(a & 1) ^ 1](5) == 10);
    check("a jump table", word(a % 7)[0] == 'f' && word(a % 7)[1] == 'i');
    check("threads", threads());
    check("files", files());
    check("a window and a key", window());
    // a game can wait for this message before it draws, and on Wayland a window without a picture never gets the focus
    check("active before the first picture", active);
    check("display modes", display_modes());
    check("a Direct3D device", graphics_start());
    check("a triangle", graphics_draw());
    check("60 pictures a second", graphics_pace());
    check("a pointer on a wide screen", graphics_pointer());
    check("brightness", graphics_brightness());
    check("anti-aliasing", graphics_smooth());
    check("the multiplayer line", graphics_notice());
    say(failed ? "failed\r\n" : "passed\r\n");
    CloseHandle(out);
    ExitProcess((UINT)failed);
}
