#include "../ds4_proxy.h"

FARPROC p_xinput1_4_XInputGetState = NULL;
FARPROC p_xinput1_4_XInputSetState = NULL;
FARPROC p_xinput1_4_XInputGetCapabilities = NULL;
FARPROC p_xinput1_4_XInputEnable = NULL;
FARPROC p_xinput1_4_XInputGetBatteryInformation = NULL;
FARPROC p_xinput1_4_XInputGetKeystroke = NULL;
FARPROC p_xinput1_4_XInputGetAudioDeviceIds = NULL;
FARPROC p_xinput1_4_ord_100 = NULL;
FARPROC p_xinput1_4_ord_101 = NULL;
FARPROC p_xinput1_4_ord_102 = NULL;
FARPROC p_xinput1_4_ord_103 = NULL;
FARPROC p_xinput1_4_ord_104 = NULL;
FARPROC p_xinput1_4_ord_108 = NULL;
FARPROC p_xinput1_4_ord_109 = NULL;

static INIT_ONCE g_xinput1_4_once = INIT_ONCE_STATIC_INIT;
static HMODULE g_real_xinput1_4 = NULL;

static BOOL CALLBACK init_real_xinput1_4(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    WCHAR sysdir[MAX_PATH];
    UINT len = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (len == 0 || len + 32 >= MAX_PATH) return FALSE;
    lstrcatW(sysdir, L"\\xinput1_4.dll");
    g_real_xinput1_4 = LoadLibraryW(sysdir);
    if (!g_real_xinput1_4) return FALSE;
    p_xinput1_4_XInputGetState = GetProcAddress(g_real_xinput1_4, "XInputGetState");
    p_xinput1_4_XInputSetState = GetProcAddress(g_real_xinput1_4, "XInputSetState");
    p_xinput1_4_XInputGetCapabilities = GetProcAddress(g_real_xinput1_4, "XInputGetCapabilities");
    p_xinput1_4_XInputEnable = GetProcAddress(g_real_xinput1_4, "XInputEnable");
    p_xinput1_4_XInputGetBatteryInformation = GetProcAddress(g_real_xinput1_4, "XInputGetBatteryInformation");
    p_xinput1_4_XInputGetKeystroke = GetProcAddress(g_real_xinput1_4, "XInputGetKeystroke");
    p_xinput1_4_XInputGetAudioDeviceIds = GetProcAddress(g_real_xinput1_4, "XInputGetAudioDeviceIds");
    p_xinput1_4_ord_100 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)100);
    p_xinput1_4_ord_101 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)101);
    p_xinput1_4_ord_102 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)102);
    p_xinput1_4_ord_103 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)103);
    p_xinput1_4_ord_104 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)104);
    p_xinput1_4_ord_108 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)108);
    p_xinput1_4_ord_109 = GetProcAddress(g_real_xinput1_4, (LPCSTR)(uintptr_t)109);
    return TRUE;
}

void ds4_proxy_ensure_loaded(void) {
    InitOnceExecuteOnce(&g_xinput1_4_once, init_real_xinput1_4, NULL, NULL);
}
