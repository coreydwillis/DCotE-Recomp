// A small Windows program that the checks translate and run, because they can't use a game. It writes what works to
// results.txt. linux.mk builds it with MinGW, without a C library.
#include <windows.h>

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
// the translator knows a function from a direct call, so these have one as well
static int __attribute__((noinline)) __cdecl twice(int v) { return v * 2; }
static int __attribute__((noinline)) __cdecl plus7(int v) { return v + 7; }
static int (__cdecl *volatile table[2])(int) = {twice, plus7};
static const char *word(int n) {
    switch (n) { case 0: return "zero"; case 1: return "one"; case 2: return "two"; case 3: return "three"; case 4: return "four"; case 5: return "five"; default: return "many"; }
}

static volatile LONG count;
static HANDLE go;
static DWORD WINAPI worker(void *p) {
    WaitForSingleObject(go, INFINITE);
    for (int i = 0; i < 100000; i++) InterlockedIncrement(&count);
    return (DWORD)(UINT_PTR)p;
}
static int threads(void) {
    HANDLE t[4];
    go = CreateEventA(NULL, TRUE, FALSE, NULL);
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

static int created, key;
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_CREATE) created = 1;
    if (m == WM_KEYDOWN) key = (int)wp;
    return DefWindowProcA(w, m, wp, lp);
}
static int window(void) {
    WNDCLASSEXA c = {0};
    c.cbSize = sizeof c; c.lpfnWndProc = proc; c.lpszClassName = "Test"; c.hInstance = GetModuleHandleA(NULL);
    RegisterClassExA(&c);
    HWND w = CreateWindowExA(0, "Test", "Test", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, NULL, NULL, c.hInstance, NULL);
    if (!w || !created) return 0;
    ShowWindow(w, SW_SHOW);
    // the W key comes from RT_INPUT
    for (DWORD t0 = GetTickCount(); !key && GetTickCount() - t0 < 10000; Sleep(5)) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
    }
    return key == 'W';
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
    say(failed ? "failed\r\n" : "passed\r\n");
    CloseHandle(out);
    ExitProcess((UINT)failed);
}
