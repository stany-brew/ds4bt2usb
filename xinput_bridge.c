/* XInput bridge: reads a DualShock 4 / DualSense directly over HID and presents it as XInput pad #1.
 *
 * For games that never touch HID themselves and see the pad through SDL2 / DirectInput / XInput.
 * DirectInput only understands the short Bluetooth report 0x01; as soon as anything (Steam, another
 * game, a mapper) switches the pad to report 0x11/0x31, DirectInput goes silent until the pad is
 * reconnected. Reading HID directly works in either mode.
 *
 * Works from any of our DLLs, only with XInputBridge=1. The xinput proxies (built with
 * -DDS4_XI=<proxy name>) replace the functions they export. In every DLL the XInput imports and
 * GetProcAddress results of the game are redirected here as well, whatever XInput DLL it uses. */
#include "ds4_proxy.h"
#include "ds4_protocol.h"
#include "stick_fix.h"

#include <setupapi.h>
#include <string.h>

#ifndef DS4_BRIDGE_HID_DLL
#define DS4_BRIDGE_HID_DLL   L"hid.dll"
#define DS4_BRIDGE_SETUP_DLL L"setupapi.dll"
#endif

#ifdef DS4_XI
#define XI_CAT2(a, b, c) a##b##c
#define XI_CAT(a, b, c)  XI_CAT2(a, b, c)
#define XI_PTR(fn)       XI_CAT(p_, DS4_XI, fn)
extern FARPROC XI_PTR(_XInputGetState), XI_PTR(_XInputSetState), XI_PTR(_XInputGetCapabilities), XI_PTR(_ord_100);
#endif

typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } xi_gamepad_t;
typedef struct { DWORD packet; xi_gamepad_t pad; } xi_state_t;
typedef struct { WORD left, right; } xi_vibration_t;
typedef struct { BYTE type, subtype; WORD flags; xi_gamepad_t pad; xi_vibration_t vib; } xi_caps_t;

typedef DWORD (WINAPI *PFN_XGetState)(DWORD, xi_state_t *);
typedef DWORD (WINAPI *PFN_XSetState)(DWORD, xi_vibration_t *);
typedef DWORD (WINAPI *PFN_XGetCaps)(DWORD, DWORD, xi_caps_t *);
static PFN_XGetState real_get_state, real_get_state_ex;
static PFN_XSetState real_set_state;
static PFN_XGetCaps  real_get_caps;

typedef struct { ULONG size; USHORT vid, pid, ver; } hid_attr_t;
static void    (WINAPI *pHidGuid)(GUID *);
static BOOLEAN (WINAPI *pGetAttributes)(HANDLE, hid_attr_t *);
static HDEVINFO (WINAPI *pGetClassDevsW)(const GUID *, PCWSTR, HWND, DWORD);
static BOOL (WINAPI *pEnumInterfaces)(HDEVINFO, PSP_DEVINFO_DATA, const GUID *, DWORD, PSP_DEVICE_INTERFACE_DATA);
static BOOL (WINAPI *pGetDetailW)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, PSP_DEVICE_INTERFACE_DETAIL_DATA_W, DWORD, PDWORD, PSP_DEVINFO_DATA);
static BOOL (WINAPI *pDestroyList)(HDEVINFO);

static bool     g_enabled = false;
static bool     g_ready = false;             /* the system functions are loaded */
static bool     g_used = false;              /* the game got at least one of our XInput functions */
static INIT_ONCE g_start_once = INIT_ONCE_STATIC_INIT;
static SRWLOCK  g_connect_lock = SRWLOCK_INIT; /* one attempt to open the pad at a time; taken before g_lock */
static SRWLOCK  g_lock = SRWLOCK_INIT;       /* guards everything below */
static HANDLE   g_dev = INVALID_HANDLE_VALUE;
static bool     g_connected = false;
static bool     g_is_bt, g_is_ds5;
static USHORT   g_pid;
static WCHAR    g_path[600];                 /* device path of the last pad opened */
static uint8_t  g_ds5_seq;
static xi_state_t g_state;
static BYTE     g_rumble_l, g_rumble_r;

/* The bridge works past our own hooks, whatever other programs did to the imports of this DLL. */
static __typeof__(&CreateFileW)         pCreateFileW;
static __typeof__(&ReadFile)            pReadFile;
static __typeof__(&WriteFile)           pWriteFile;
static __typeof__(&CloseHandle)         pCloseHandle;
static __typeof__(&GetOverlappedResult) pGetOverlappedResult;
static __typeof__(&CancelIoEx)          pCancelIoEx;

#define LOAD(var, mod, name) (var = (__typeof__(var))(void *)ds4_real_proc(mod, name))

static bool load_apis(void) {
    HMODULE hid = LoadLibraryW(DS4_BRIDGE_HID_DLL), su = LoadLibraryW(DS4_BRIDGE_SETUP_DLL);
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    if (!hid || !su || !k32) return false;
    void *gpa = (void *)GetProcAddress;
    if (gpa != (void *)ds4_real_proc(k32, "GetProcAddress"))
        ds4_log("Bridge: another program has replaced GetProcAddress in this DLL, using the real one");
    LOAD(pCreateFileW,         k32, "CreateFileW");
    LOAD(pReadFile,            k32, "ReadFile");
    LOAD(pWriteFile,           k32, "WriteFile");
    LOAD(pCloseHandle,         k32, "CloseHandle");
    LOAD(pGetOverlappedResult, k32, "GetOverlappedResult");
    LOAD(pCancelIoEx,          k32, "CancelIoEx");
    LOAD(pHidGuid,        hid, "HidD_GetHidGuid");
    LOAD(pGetAttributes,  hid, "HidD_GetAttributes");
    LOAD(pGetClassDevsW,  su, "SetupDiGetClassDevsW");
    LOAD(pEnumInterfaces, su, "SetupDiEnumDeviceInterfaces");
    LOAD(pGetDetailW,     su, "SetupDiGetDeviceInterfaceDetailW");
    LOAD(pDestroyList,    su, "SetupDiDestroyDeviceInfoList");
    return pCreateFileW && pReadFile && pWriteFile && pCloseHandle && pGetOverlappedResult && pCancelIoEx &&
           pHidGuid && pGetAttributes && pGetClassDevsW && pEnumInterfaces && pGetDetailW && pDestroyList;
}

static bool path_is_bt(const WCHAR *p) {
    for (; *p; p++) {
        if (memcmp(p, L"00001124", 8 * sizeof(WCHAR)) == 0) return true;
        if (lstrlenW(p) < 9) break;
    }
    return false;
}

static bool path_is_sony(const WCHAR *p) {
    for (; lstrlenW(p) >= 4; p++) {
        if (CompareStringOrdinal(p, 4, L"054c", 4, TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}

/* Find and open the first usable Sony pad. verbose: log what was seen even if nothing matched. */
static HANDLE open_pad(bool *is_bt, USHORT *pid, WCHAR path[600], bool verbose) {
    GUID guid;
    pHidGuid(&guid);
    HDEVINFO devs = pGetClassDevsW(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    HANDLE found = INVALID_HANDLE_VALUE;
    union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; BYTE raw[1200]; } det;
    int total = 0;
    for (DWORD i = 0; i < 512 && found == INVALID_HANDLE_VALUE; i++) {
        SP_DEVICE_INTERFACE_DATA ifd;
        ZeroMemory(&ifd, sizeof(ifd));
        ifd.cbSize = sizeof(ifd);
        if (!pEnumInterfaces(devs, NULL, &guid, i, &ifd)) break;
        ZeroMemory(&det, sizeof(det));
        det.d.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!pGetDetailW(devs, &ifd, &det.d, sizeof(det) - sizeof(WCHAR), NULL, NULL)) continue;
        total++;

        HANDLE q = pCreateFileW(det.d.DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (q == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            if (verbose && path_is_sony(det.d.DevicePath)) ds4_log("Bridge: cannot open err=%lu %ls", err, det.d.DevicePath);
            continue;
        }
        hid_attr_t a = { sizeof(a), 0, 0, 0 };
        BOOLEAN ok = pGetAttributes(q, &a);
        pCloseHandle(q);
        if (!ok || !sony_is_vid_pid(a.vid, a.pid)) continue;

        bool bt = path_is_bt(det.d.DevicePath);
        if (!bt && ds5_is_vid_pid(a.vid, a.pid)) {
            if (verbose) ds4_log("Bridge: wired DualSense is not supported, skipping");
            continue;
        }
        HANDLE h = pCreateFileW(det.d.DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (verbose) ds4_log("Bridge: pad PID=%04X found but cannot be opened, err=%lu", a.pid, GetLastError());
            continue;
        }
        ds4_log("Bridge: opened pad PID=%04X via %s", a.pid, bt ? "Bluetooth" : "USB");
        *is_bt = bt;
        *pid = a.pid;
        lstrcpynW(path, det.d.DevicePath, 600);
        found = h;
    }
    pDestroyList(devs);
    if (found == INVALID_HANDLE_VALUE && verbose) ds4_log("Bridge: no usable Sony pad among %d HID interfaces", total);
    return found;
}

static SHORT axis(uint8_t v)     { return (SHORT)((int)v * 257 - 32768); }
static SHORT axis_inv(uint8_t v) { return (SHORT)(32767 - (int)v * 257); }

/* r: USB-style report 0x01. DS4 and DualSense differ in where triggers and buttons live. */
static void decode(const uint8_t *r, bool ds5_full, xi_gamepad_t *g) {
    const uint8_t *b = ds5_full ? r + 8 : r + 5;
    static const WORD hat[8] = { 0x1, 0x1 | 0x8, 0x8, 0x2 | 0x8, 0x2, 0x2 | 0x4, 0x4, 0x1 | 0x4 };
    WORD w = 0;
    if ((b[0] & 0x0F) < 8) w |= hat[b[0] & 0x0F];
    if (b[0] & 0x10) w |= 0x4000; /* square   -> X */
    if (b[0] & 0x20) w |= 0x1000; /* cross    -> A */
    if (b[0] & 0x40) w |= 0x2000; /* circle   -> B */
    if (b[0] & 0x80) w |= 0x8000; /* triangle -> Y */
    if (b[1] & 0x01) w |= 0x0100; /* L1 */
    if (b[1] & 0x02) w |= 0x0200; /* R1 */
    if (b[1] & 0x10) w |= 0x0020; /* share   -> back  */
    if (b[1] & 0x20) w |= 0x0010; /* options -> start */
    if (b[1] & 0x40) w |= 0x0040; /* L3 */
    if (b[1] & 0x80) w |= 0x0080; /* R3 */
    if (b[2] & 0x01) w |= 0x0400; /* PS -> guide */
    g->buttons = w;
    g->lt = ds5_full ? r[5] : r[8];
    g->rt = ds5_full ? r[6] : r[9];
    g->lx = axis(r[1]); g->ly = axis_inv(r[2]);
    g->rx = axis(r[3]); g->ry = axis_inv(r[4]);
}

static BOOL write_report(const uint8_t *buf, DWORD len) {
    OVERLAPPED ov;
    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return FALSE;
    DWORD done = 0;
    BOOL ok = pWriteFile(g_dev, buf, len, NULL, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, 200) != WAIT_OBJECT_0) pCancelIoEx(g_dev, &ov);
        ok = pGetOverlappedResult(g_dev, &ov, &done, TRUE);
    }
    DWORD err = GetLastError();
    pCloseHandle(ov.hEvent);
    SetLastError(err);
    return ok;
}

/* Lightbar + rumble. Caller holds g_lock (at least shared is not enough: g_ds5_seq). */
static void send_output_locked(void) {
    if (g_dev == INVALID_HANDLE_VALUE) return;
    uint8_t out[DS4_BT_MAX_REPORT_LEN];
    DWORD len = DS4_BT_OUTPUT_LEN;
    ZeroMemory(out, sizeof(out));
    uint8_t r = (uint8_t)g_cfg.led_r, g = (uint8_t)g_cfg.led_g, b = (uint8_t)g_cfg.led_b;
    if (g_is_ds5) {
        ds5_build_bt_output(g_rumble_r, g_rumble_l, r, g, b, g_ds5_seq++, out);
    } else if (g_is_bt) {
        ds4_build_bt_output(g_rumble_r, g_rumble_l, r, g, b, 0, 0, 0x03, out);
    } else {
        out[0] = DS4_REPORT_USB_OUTPUT; out[1] = 0x03;
        out[4] = g_rumble_r; out[5] = g_rumble_l; out[6] = r; out[7] = g; out[8] = b;
        len = DS4_USB_OUTPUT_LEN;
    }
    BOOL ok = write_report(out, len);
    /* Some HID stacks insist on the longest output report of the descriptor (547 bytes over BT) */
    if (!ok && g_is_bt && GetLastError() == ERROR_INVALID_PARAMETER) ok = write_report(out, sizeof(out));
    if (!ok) {
        static LONG s_logs = 0;
        if (InterlockedIncrement(&s_logs) <= 5) ds4_log("Bridge: output report failed err=%lu", GetLastError());
    }
}

static bool connect_locked(bool verbose) {
    if (g_connected) return true;
    bool bt = false;
    USHORT pid = 0;
    WCHAR path[600];
    HANDLE h = open_pad(&bt, &pid, path, verbose);
    if (h == INVALID_HANDLE_VALUE) return false;
    AcquireSRWLockExclusive(&g_lock);
    g_dev = h;
    g_is_bt = bt;
    g_pid = pid;
    lstrcpyW(g_path, path);
    g_is_ds5 = ds5_is_vid_pid(DS4_VID, pid);
    g_rumble_l = g_rumble_r = 0;
    ZeroMemory(&g_state.pad, sizeof(g_state.pad));
    g_state.packet++;
    g_connected = true;
    if (g_cfg.set_initial_led) send_output_locked();
    ReleaseSRWLockExclusive(&g_lock);
    return true;
}

/* Called by the bridge thread and by the game's threads (first XInput call, opening a pad). */
static bool try_connect(bool verbose) {
    AcquireSRWLockExclusive(&g_connect_lock);
    bool ok = connect_locked(verbose);
    ReleaseSRWLockExclusive(&g_connect_lock);
    return ok;
}

static void read_until_disconnect(HANDLE ev) {
    static uint8_t raw[DS4_BT_MAX_REPORT_LEN];
    HANDLE h = g_dev; /* only this thread closes it, and nobody replaces it while g_connected */
    uint8_t last_id = 0;
    stick_fix_t sticks;
    ZeroMemory(&sticks, sizeof(sticks));
    for (;;) {
        OVERLAPPED ov;
        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = ev;
        ResetEvent(ev);
        DWORD got = 0;
        BOOL ok = pReadFile(h, raw, sizeof(raw), NULL, &ov);
        if (ok || GetLastError() == ERROR_IO_PENDING) ok = pGetOverlappedResult(h, &ov, &got, TRUE);
        if (!ok) {
            ds4_log("Bridge: pad lost, err=%lu", GetLastError());
            return;
        }
        uint8_t usb[DS4_USB_INPUT_LEN];
        bool ds5_full = false;
        if (!g_is_bt) {
            if (got < 10 || raw[0] != DS4_REPORT_USB_INPUT) continue;
            memcpy(usb, raw, got < sizeof(usb) ? got : sizeof(usb));
        } else if (g_is_ds5) {
            if (!ds5_bt_input_to_usb(raw, got, usb)) continue;
            ds5_full = raw[0] == DS5_REPORT_BT_INPUT_FULL;
        } else if (!ds4_bt_input_to_usb(raw, got, usb)) {
            continue;
        }
        if (raw[0] != last_id) {
            last_id = raw[0];
            ds4_log("Bridge: receiving input report 0x%02X (%lu bytes)", raw[0], got);
        }
        stick_fix_apply(&sticks, usb, g_is_ds5, !g_is_bt || raw[0] != DS4_REPORT_BT_INPUT_SHORT);
        xi_gamepad_t pad;
        ZeroMemory(&pad, sizeof(pad));
        decode(usb, ds5_full, &pad);
        AcquireSRWLockExclusive(&g_lock);
        if (memcmp(&pad, &g_state.pad, sizeof(pad)) != 0) {
            static bool s_pressed = false;
            if (pad.buttons && !s_pressed) { s_pressed = true; ds4_log("Bridge: first button press, XInput mask 0x%04X", pad.buttons); }
            g_state.pad = pad;
            g_state.packet++;
        }
        ReleaseSRWLockExclusive(&g_lock);
    }
}

static DWORD WINAPI bridge_thread(LPVOID arg) {
    (void)arg;
    HANDLE ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ev) return 1;
    for (;;) {
        if (g_connected) {
            read_until_disconnect(ev);
            AcquireSRWLockExclusive(&g_lock);
            pCloseHandle(g_dev);
            g_dev = INVALID_HANDLE_VALUE;
            g_connected = false;
            ReleaseSRWLockExclusive(&g_lock);
        }
        Sleep(1000);
        try_connect(false);
    }
}

/* Started from the first XInput call, never from DllMain. The first connect is synchronous, so the
 * pad is already there when the game enumerates controllers at startup. */
static BOOL CALLBACK bridge_start(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    if (!load_apis()) {
        ds4_log("Bridge: HID/SetupAPI unavailable");
        return TRUE;
    }
    g_ready = true;
    try_connect(true);
    HANDLE t = CreateThread(NULL, 0, bridge_thread, NULL, 0, NULL);
    if (t) pCloseHandle(t);
    return TRUE;
}

static bool bridge_connected(void) {
    InitOnceExecuteOnce(&g_start_once, bridge_start, NULL, NULL);
    return g_connected;
}

/* While our pad is present it is user 0 and real XInput pads shift by one. */
static DWORD get_state(DWORD user, xi_state_t *st, PFN_XGetState real) {
    if (bridge_connected()) {
        if (user == 0) {
            if (!st) return ERROR_BAD_ARGUMENTS;
            AcquireSRWLockShared(&g_lock);
            *st = g_state;
            ReleaseSRWLockShared(&g_lock);
            return ERROR_SUCCESS;
        }
        user--;
    }
    return real ? real(user, st) : ERROR_DEVICE_NOT_CONNECTED;
}
static DWORD WINAPI br_XInputGetState(DWORD user, xi_state_t *st) {
    DWORD r = get_state(user, st, real_get_state);
    if (r == ERROR_SUCCESS && user == 0 && g_connected) st->pad.buttons &= (WORD)~0x0400; /* guide is Ex-only */
    return r;
}
static DWORD WINAPI br_XInputGetStateEx(DWORD user, xi_state_t *st) {
    return get_state(user, st, real_get_state_ex);
}

static DWORD WINAPI br_XInputSetState(DWORD user, xi_vibration_t *v) {
    if (bridge_connected()) {
        if (user == 0) {
            if (!v) return ERROR_BAD_ARGUMENTS;
            BYTE l = (BYTE)(v->left >> 8), r = (BYTE)(v->right >> 8);
            AcquireSRWLockExclusive(&g_lock);
            if (l != g_rumble_l || r != g_rumble_r) {
                g_rumble_l = l;
                g_rumble_r = r;
                send_output_locked();
            }
            ReleaseSRWLockExclusive(&g_lock);
            return ERROR_SUCCESS;
        }
        user--;
    }
    return real_set_state ? real_set_state(user, v) : ERROR_DEVICE_NOT_CONNECTED;
}

static DWORD WINAPI br_XInputGetCapabilities(DWORD user, DWORD flags, xi_caps_t *c) {
    if (bridge_connected()) {
        if (user == 0) {
            if (!c) return ERROR_BAD_ARGUMENTS;
            ZeroMemory(c, sizeof(*c));
            c->type = 1; c->subtype = 1; c->flags = 0x0001; /* gamepad, force feedback */
            c->pad.buttons = 0xF3FF;
            c->pad.lt = c->pad.rt = 0xFF;
            c->pad.lx = c->pad.ly = c->pad.rx = c->pad.ry = (SHORT)0xFFC0;
            c->vib.left = c->vib.right = 0xFFFF;
            return ERROR_SUCCESS;
        }
        user--;
    }
    return real_get_caps ? real_get_caps(user, flags, c) : ERROR_DEVICE_NOT_CONNECTED;
}

/* SDL2 skips a DirectInput device if its raw-input name contains "IG_" (= also an XInput device).
 * Report that for our pad, otherwise the game would see it twice. */
static UINT WINAPI hook_GetRawInputDeviceInfoA(HANDLE dev, UINT cmd, LPVOID data, PUINT size) {
    if (cmd == RIDI_DEVICENAME && data && size && *size >= 4 && bridge_connected()) {
        RID_DEVICE_INFO info;
        UINT n = sizeof(info);
        ZeroMemory(&info, sizeof(info));
        info.cbSize = sizeof(info);
        if (GetRawInputDeviceInfoA(dev, RIDI_DEVICEINFO, &info, &n) != (UINT)-1 && info.dwType == RIM_TYPEHID &&
            info.hid.dwVendorId == DS4_VID && info.hid.dwProductId == g_pid) {
            memcpy(data, "IG_", 4);
            static LONG s_logged = 0;
            if (InterlockedExchange(&s_logged, 1) == 0) ds4_log("Bridge: hiding the DirectInput duplicate of the pad");
            return 4;
        }
    }
    return GetRawInputDeviceInfoA(dev, cmd, data, size);
}

/* Games on SDL2-CS pick PlayStation glyphs by the device GUID. Report the DS4 GUID for our pad. */
typedef struct { uint8_t data[16]; } sdl_guid_t;
static sdl_guid_t hook_SDL_JoystickGetDeviceGUID(int index) {
    sdl_guid_t g;
    ZeroMemory(&g, sizeof(g));
    HMODULE sdl = GetModuleHandleW(L"SDL2.dll");
    sdl_guid_t (*real)(int) = sdl ? (sdl_guid_t (*)(int))(void *)GetProcAddress(sdl, "SDL_JoystickGetDeviceGUID") : NULL;
    if (real) g = real(index);
    /* XInput devices get an all-zero GUID in SDL 2.0.3 and "xinput" in later versions. */
    static const uint8_t zero[16] = { 0 };
    int (*count)(void) = sdl ? (int (*)(void))(void *)GetProcAddress(sdl, "SDL_NumJoysticks") : NULL;
    if (g_connected && count && index >= 0 && index < count() &&
        (memcmp(g.data, zero, sizeof(zero)) == 0 || memcmp(g.data, "xinput", 6) == 0)) {
        static const uint8_t ds4[16] = { 0x4C, 0x05, 0xCC, 0x09, 0, 0, 0, 0, 0, 0, 'P', 'I', 'D', 'V', 'I', 'D' };
        memcpy(g.data, ds4, sizeof(ds4));
        static LONG s_logged = 0;
        if (InterlockedExchange(&s_logged, 1) == 0) ds4_log("Bridge: reporting DS4 GUID for PlayStation glyphs");
    }
    return g;
}

void *ds4_bridge_lookup(const char *name) {
    if (!g_enabled) return NULL;
    if (strcmp(name, "GetRawInputDeviceInfoA") == 0)     return (void *)hook_GetRawInputDeviceInfoA;
    if (strcmp(name, "SDL_JoystickGetDeviceGUID") == 0)  return (void *)hook_SDL_JoystickGetDeviceGUID;
    return NULL;
}

/* dll: file name of the DLL the function comes from; name, or NULL and an ordinal. Returns our function
 * and remembers the real one, or NULL when it is not an XInput function we replace. */
void *ds4_bridge_xinput(const char *dll, const char *name, WORD ordinal, void *real) {
    enum { STATE, STATE_EX, VIBRATION, CAPS } fn;
    if (!g_enabled || !dll || CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, dll, 6, "xinput", 6) != CSTR_EQUAL) return NULL;
    bool v910 = CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, dll, 9, "xinput9_1", 9) == CSTR_EQUAL;
    if (name) {
        if (strcmp(name, "XInputGetState") == 0)             fn = STATE;
        else if (strcmp(name, "XInputSetState") == 0)        fn = VIBRATION;
        else if (strcmp(name, "XInputGetCapabilities") == 0) fn = CAPS;
        else return NULL;
    } else if (v910) {                       /* numbered differently from the other versions */
        if (ordinal == 2)      fn = CAPS;
        else if (ordinal == 4) fn = STATE;
        else if (ordinal == 5) fn = VIBRATION;
        else return NULL;
    } else {
        if (ordinal == 2)        fn = STATE;
        else if (ordinal == 3)   fn = VIBRATION;
        else if (ordinal == 4)   fn = CAPS;
        else if (ordinal == 100) fn = STATE_EX;
        else return NULL;
    }
    void *const ours[] = { (void *)br_XInputGetState, (void *)br_XInputGetStateEx, (void *)br_XInputSetState,
                           (void *)br_XInputGetCapabilities };
#ifndef DS4_XI
    if (real != ours[fn]) {
        if (fn == STATE && !real_get_state)            real_get_state = (PFN_XGetState)real;
        else if (fn == STATE_EX && !real_get_state_ex) real_get_state_ex = (PFN_XGetState)real;
        else if (fn == VIBRATION && !real_set_state)   real_set_state = (PFN_XSetState)real;
        else if (fn == CAPS && !real_get_caps)         real_get_caps = (PFN_XGetCaps)real;
    }
#else
    (void)real;                              /* taken from the system DLL in ds4_bridge_install() */
#endif
    if (!g_used) { g_used = true; ds4_log("Bridge: the game uses %s", dll); }
    return ours[fn];
}

/* A game that also reads PlayStation pads itself would get every press twice. Once it has our XInput
 * functions, the pad the bridge reads is not there for it. */
bool ds4_bridge_hides(const WCHAR *path) {
    if (!g_enabled || !g_used || !path) return false;
    /* A pad switched on after the start: take it before the game does, not a second later. */
    if (!bridge_connected() && g_ready) try_connect(false);
    AcquireSRWLockShared(&g_lock);
    bool hide = g_path[0] && lstrcmpiW(path, g_path) == 0;
    ReleaseSRWLockShared(&g_lock);
    static LONG s_logged = 0;
    if (hide && InterlockedExchange(&s_logged, 1) == 0) ds4_log("Bridge: hiding the pad itself, the game gets it through XInput only");
    return hide;
}

/* Called from DllMain after the real xinput exports are resolved. Only swaps pointers. */
void ds4_bridge_install(void) {
    if (!g_cfg.xinput_bridge) return;
#ifdef DS4_XI
    real_get_state    = (PFN_XGetState)XI_PTR(_XInputGetState);
    real_get_state_ex = (PFN_XGetState)XI_PTR(_ord_100);
    real_set_state    = (PFN_XSetState)XI_PTR(_XInputSetState);
    real_get_caps     = (PFN_XGetCaps)XI_PTR(_XInputGetCapabilities);
    XI_PTR(_XInputGetState)        = (FARPROC)br_XInputGetState;
    XI_PTR(_ord_100)               = (FARPROC)br_XInputGetStateEx;
    XI_PTR(_XInputSetState)        = (FARPROC)br_XInputSetState;
    XI_PTR(_XInputGetCapabilities) = (FARPROC)br_XInputGetCapabilities;
#endif
    g_enabled = true;
    ds4_log("XInput bridge enabled");
}
