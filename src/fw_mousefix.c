/*
 * Fire Warrior Mouse Fix - dinput8.dll proxy for Warhammer 40,000: Fire Warrior (PC, 2003).
 * MIT License, see LICENSE.
 *
 * The PC version feeds the mouse through the PS2 thumbstick code (class cJoypadInputState):
 *  1. FUN_0048D670: stick = mouse counts * sens * 0.033 / frame time, clamped to +-cap
 *     (cap = 1 + 0.025 * mMouseSens, sens = 0.01 + 0.0009 * mMouseSens). Fast mouse motion is
 *     cut off ("slows down / slow motion").
 *  2. FUN_004956B0: yaw/pitch = stick^(n+1), n from the character data. Small motions shrink,
 *     bigger ones grow: the "mouse acceleration".
 *  3. FUN_00492C80: yaw += turn speed * value * frame time * zoom (linear).
 *  The mouse poll (FUN_0052C020) reads at most 64 buffered DirectInput events per frame, so
 *  high polling rate mice at lower frame rates lose or delay motion.
 *
 * This DLL:
 *  - fix=1:   turns the 4 clamp branches and the 2 power-curve loops into jumps (in memory only),
 *             so turning is mouse counts * a constant, independent of frame rate;
 *  - drain=1: sets the mouse buffer to 1024 events and gives the game the whole buffer each frame
 *             as one X and one Y event;
 *  - scale:   multiplies mouse counts (fractional remainder carried to the next frame).
 * Every patch checks the original bytes first and is skipped (and logged) on any other exe.
 * Settings: mousefix.ini next to FireWarrior.exe. Log: mousefix.log.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define FIX_VERSION "1.0"

static FILE *g_log;
static char g_ini[MAX_PATH];
static HMODULE g_real;
static int g_fix = 1, g_drain = 1, g_logging = 1;
static double g_scale = 1.0, g_rx, g_ry;
static void *g_mouse;

static void plog(const char *fmt, ...)
{
    va_list ap;
    SYSTEMTIME t;
    if (!g_log) return;
    GetLocalTime(&t);
    fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

static int patch_bytes(DWORD va, const BYTE *old, const BYTE *new_, SIZE_T n, const char *why)
{
    DWORD prot;
    int same = 0;
    __try { same = memcmp((void *)va, old, n) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { same = -1; }
    if (same != 1) {
        plog("patch 0x%08lX skipped (%s): %s", va, why, same < 0 ? "not readable" : "unexpected bytes (different exe version?)");
        return 0;
    }
    if (!VirtualProtect((void *)va, n, PAGE_EXECUTE_READWRITE, &prot)) return 0;
    memcpy((void *)va, new_, n);
    VirtualProtect((void *)va, n, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), (void *)va, n);
    plog("patch 0x%08lX installed (%s)", va, why);
    return 1;
}

static void install_patches(void)
{
    static const BYTE j9[2] = { 0x75, 0x09 }, j3[2] = { 0x75, 0x03 }, j5[2] = { 0x75, 0x05 };
    static const BYTE e9[2] = { 0xEB, 0x09 }, e3[2] = { 0xEB, 0x03 }, e5[2] = { 0xEB, 0x05 };
    static const BYTE b0d[2] = { 0x76, 0x0D }, b06[2] = { 0x76, 0x06 };
    static const BYTE eb0d[2] = { 0xEB, 0x0D }, eb06[2] = { 0xEB, 0x06 };
    patch_bytes(0x48D782, j9, e9, 2, "no yaw speed cap (+)");
    patch_bytes(0x48D7A0, j3, e3, 2, "no yaw speed cap (-)");
    patch_bytes(0x48D7E4, j9, e9, 2, "no pitch speed cap (+)");
    patch_bytes(0x48D7FA, j5, e5, 2, "no pitch speed cap (-)");
    patch_bytes(0x495737, b0d, eb0d, 2, "linear yaw (no stick power curve)");
    patch_bytes(0x49577F, b06, eb06, 2, "linear pitch (no stick power curve)");
}

/* ---- DirectInput hooks ------------------------------------------------------------------ */
/* IDirectInput8A: 3 CreateDevice. IDirectInputDevice8A: 6 SetProperty, 10 GetDeviceData. */
typedef HRESULT (WINAPI *di_create_t)(void *, const void *, void **, void *);
typedef HRESULT (WINAPI *di_setprop_t)(void *, const void *, const void *);
typedef HRESULT (WINAPI *di_data_t)(void *, DWORD, BYTE *, DWORD *, DWORD);
static di_create_t g_create;
static di_setprop_t g_setprop;
static di_data_t g_data;
static const BYTE GUID_SysMouse_bytes[16] = {
    0x60, 0x2B, 0x1D, 0x6F, 0xA0, 0xD5, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 };

static void patch_vtbl(void **slot, void *fn, void **orig)
{
    DWORD op;
    if (*slot == fn) return;
    if (!*orig) *orig = *slot;
    if (VirtualProtect(slot, sizeof(void *), PAGE_EXECUTE_READWRITE, &op)) {
        *slot = fn;
        VirtualProtect(slot, sizeof(void *), op, &op);
    }
}

static HRESULT WINAPI my_setprop(void *self, const void *prop, const void *ph)
{
    /* DIPROP_BUFFERSIZE == (REFGUID)1; DIPROPDWORD = 16-byte header + dwData */
    if (self == g_mouse && g_drain && (DWORD_PTR)prop == 1 && ph) {
        DWORD buf[5];
        memcpy(buf, ph, sizeof(buf));
        if (buf[4] < 1024) { plog("mouse buffer %lu -> 1024 events", buf[4]); buf[4] = 1024; }
        return g_setprop(self, prop, buf);
    }
    return g_setprop(self, prop, ph);
}

/* DIDEVICEOBJECTDATA (DX8): ofs, data, timestamp, sequence, appdata = 20 bytes */
static HRESULT mouse_drain(void *self, DWORD cbo, BYTE *rg, DWORD *n, DWORD fl)
{
    DWORD cap = *n, keep = 0, got, i, ts = 0, seq = 0;
    LONG sx = 0, sy = 0, ox, oy;
    HRESULT hr = S_OK, r;
    int loops = 0, any = 0;
    BYTE other[62 * 20];
    double fx, fy;
    if (cap < 3) return g_data(self, cbo, rg, n, fl);
    do {
        got = cap;
        r = g_data(self, cbo, rg, &got, fl);
        if (FAILED(r)) { if (!any) { *n = 0; return r; } break; }
        any = 1;
        if (r != S_OK) hr = r;
        for (i = 0; i < got; i++) {
            BYTE *e = rg + i * cbo;
            DWORD ofs = *(DWORD *)e;
            LONG dat = *(LONG *)(e + 4);
            ts = *(DWORD *)(e + 8); seq = *(DWORD *)(e + 12);
            if (ofs == 0) sx += dat;
            else if (ofs == 4) sy += dat;
            else if (keep < cap - 2 && keep < 62) { memcpy(other + keep * 20, e, 20); keep++; }
        }
    } while (got == cap && ++loops < 64);
    fx = sx * g_scale + g_rx; fy = sy * g_scale + g_ry;
    ox = (LONG)fx; oy = (LONG)fy;
    g_rx = fx - ox; g_ry = fy - oy;
    memset(rg, 0, cap * cbo);
    i = 0;
    if (ox) { DWORD *e = (DWORD *)(rg + i++ * cbo); e[0] = 0; e[1] = (DWORD)ox; e[2] = ts; e[3] = seq; }
    if (oy) { DWORD *e = (DWORD *)(rg + i++ * cbo); e[0] = 4; e[1] = (DWORD)oy; e[2] = ts; e[3] = seq; }
    if (keep) { memcpy(rg + i * cbo, other, keep * 20); i += keep; }
    *n = i;
    return hr == 1 ? S_OK : hr;   /* DI_BUFFEROVERFLOW: nothing is lost any more */
}

static HRESULT WINAPI my_data(void *self, DWORD cbo, BYTE *rg, DWORD *n, DWORD fl)
{
    if (self == g_mouse && g_drain && rg && n && cbo == 20 && !(fl & 1))
        return mouse_drain(self, cbo, rg, n, fl);
    return g_data(self, cbo, rg, n, fl);
}

static HRESULT WINAPI my_create(void *self, const void *guid, void **dev, void *outer)
{
    HRESULT hr = g_create(self, guid, dev, outer);
    if (SUCCEEDED(hr) && dev && *dev && guid && memcmp(guid, GUID_SysMouse_bytes, 16) == 0) {
        void **vt = *(void ***)*dev;
        g_mouse = *dev;
        patch_vtbl(&vt[6], (void *)my_setprop, (void **)&g_setprop);
        patch_vtbl(&vt[10], (void *)my_data, (void **)&g_data);
        plog("mouse device created (drain=%d scale=%.3f)", g_drain, g_scale);
    }
    return hr;
}

typedef HRESULT (WINAPI *DirectInput8Create_t)(HINSTANCE, DWORD, const void *, void **, void *);

HRESULT WINAPI proxy_DirectInput8Create(HINSTANCE inst, DWORD ver, const void *riid, void **out, void *outer)
{
    static DirectInput8Create_t real;
    HRESULT hr;
    if (!real) {
        if (!g_real) {
            char path[MAX_PATH];
            GetSystemDirectoryA(path, MAX_PATH);
            strcat(path, "\\dinput8.dll");
            g_real = LoadLibraryA(path);
        }
        if (g_real) real = (DirectInput8Create_t)GetProcAddress(g_real, "DirectInput8Create");
        if (!real) return E_FAIL;
    }
    hr = real(inst, ver, riid, out, outer);
    if (SUCCEEDED(hr) && out && *out) {
        void **vt = *(void ***)*out;
        patch_vtbl(&vt[3], (void *)my_create, (void **)&g_create);
    }
    return hr;
}

static void startup(void)
{
    char dir[MAX_PATH], path[MAX_PATH], s[32], *p;
    GetModuleFileNameA(NULL, dir, MAX_PATH);
    p = strrchr(dir, '\\');
    if (p) *p = 0;
    sprintf(g_ini, "%s\\mousefix.ini", dir);
    g_fix = GetPrivateProfileIntA("mouse", "fix", 1, g_ini);
    g_drain = GetPrivateProfileIntA("mouse", "drain", 1, g_ini);
    g_logging = GetPrivateProfileIntA("mouse", "log", 1, g_ini);
    GetPrivateProfileStringA("mouse", "scale", "1.0", s, sizeof(s), g_ini);
    g_scale = atof(s);
    if (g_scale <= 0.0 || g_scale > 20.0) g_scale = 1.0;
    if (g_logging) {
        sprintf(path, "%s\\mousefix.log", dir);
        g_log = fopen(path, "w");
    }
    plog("Fire Warrior Mouse Fix %s: fix=%d drain=%d scale=%.3f", FIX_VERSION, g_fix, g_drain, g_scale);
    if (g_fix) install_patches();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        startup();
    } else if (reason == DLL_PROCESS_DETACH && g_log) {
        fclose(g_log);
    }
    return TRUE;
}
