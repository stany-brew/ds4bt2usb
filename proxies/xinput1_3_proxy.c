#include "../ds4_proxy.h"

FARPROC p_xinput1_3_XInputGetState = NULL;
FARPROC p_xinput1_3_XInputSetState = NULL;
FARPROC p_xinput1_3_XInputGetCapabilities = NULL;
FARPROC p_xinput1_3_XInputEnable = NULL;
FARPROC p_xinput1_3_XInputGetDSoundAudioDeviceGuids = NULL;
FARPROC p_xinput1_3_XInputGetBatteryInformation = NULL;
FARPROC p_xinput1_3_XInputGetKeystroke = NULL;
FARPROC p_xinput1_3_ord_100 = NULL;
FARPROC p_xinput1_3_ord_101 = NULL;
FARPROC p_xinput1_3_ord_102 = NULL;
FARPROC p_xinput1_3_ord_103 = NULL;

static INIT_ONCE g_xinput1_3_once = INIT_ONCE_STATIC_INIT;
static HMODULE g_real_xinput1_3 = NULL;

static BOOL CALLBACK init_real_xinput1_3(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    WCHAR sysdir[MAX_PATH];
    UINT len = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (len == 0 || len + 32 >= MAX_PATH) return FALSE;
    lstrcatW(sysdir, L"\\xinput1_3.dll");
    g_real_xinput1_3 = LoadLibraryW(sysdir);
    if (!g_real_xinput1_3) return FALSE;
    p_xinput1_3_XInputGetState = GetProcAddress(g_real_xinput1_3, "XInputGetState");
    p_xinput1_3_XInputSetState = GetProcAddress(g_real_xinput1_3, "XInputSetState");
    p_xinput1_3_XInputGetCapabilities = GetProcAddress(g_real_xinput1_3, "XInputGetCapabilities");
    p_xinput1_3_XInputEnable = GetProcAddress(g_real_xinput1_3, "XInputEnable");
    p_xinput1_3_XInputGetDSoundAudioDeviceGuids = GetProcAddress(g_real_xinput1_3, "XInputGetDSoundAudioDeviceGuids");
    p_xinput1_3_XInputGetBatteryInformation = GetProcAddress(g_real_xinput1_3, "XInputGetBatteryInformation");
    p_xinput1_3_XInputGetKeystroke = GetProcAddress(g_real_xinput1_3, "XInputGetKeystroke");
    p_xinput1_3_ord_100 = GetProcAddress(g_real_xinput1_3, (LPCSTR)(uintptr_t)100);
    p_xinput1_3_ord_101 = GetProcAddress(g_real_xinput1_3, (LPCSTR)(uintptr_t)101);
    p_xinput1_3_ord_102 = GetProcAddress(g_real_xinput1_3, (LPCSTR)(uintptr_t)102);
    p_xinput1_3_ord_103 = GetProcAddress(g_real_xinput1_3, (LPCSTR)(uintptr_t)103);
    return TRUE;
}

void ds4_proxy_ensure_loaded(void) {
    InitOnceExecuteOnce(&g_xinput1_3_once, init_real_xinput1_3, NULL, NULL);
}
