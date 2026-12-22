#include "../ds4_proxy.h"

FARPROC p_dinput8_DirectInput8Create = NULL;
FARPROC p_dinput8_DllCanUnloadNow = NULL;
FARPROC p_dinput8_DllGetClassObject = NULL;
FARPROC p_dinput8_DllRegisterServer = NULL;
FARPROC p_dinput8_DllUnregisterServer = NULL;
FARPROC p_dinput8_GetdfDIJoystick = NULL;

static INIT_ONCE g_dinput8_once = INIT_ONCE_STATIC_INIT;
static HMODULE g_real_dinput8 = NULL;

static BOOL CALLBACK init_real_dinput8(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    WCHAR sysdir[MAX_PATH];
    UINT len = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (len == 0 || len + 32 >= MAX_PATH) return FALSE;
    lstrcatW(sysdir, L"\\dinput8.dll");
    g_real_dinput8 = LoadLibraryW(sysdir);
    if (!g_real_dinput8) return FALSE;
    p_dinput8_DirectInput8Create = GetProcAddress(g_real_dinput8, "DirectInput8Create");
    p_dinput8_DllCanUnloadNow = GetProcAddress(g_real_dinput8, "DllCanUnloadNow");
    p_dinput8_DllGetClassObject = GetProcAddress(g_real_dinput8, "DllGetClassObject");
    p_dinput8_DllRegisterServer = GetProcAddress(g_real_dinput8, "DllRegisterServer");
    p_dinput8_DllUnregisterServer = GetProcAddress(g_real_dinput8, "DllUnregisterServer");
    p_dinput8_GetdfDIJoystick = GetProcAddress(g_real_dinput8, "GetdfDIJoystick");
    return TRUE;
}

void ds4_proxy_ensure_loaded(void) {
    InitOnceExecuteOnce(&g_dinput8_once, init_real_dinput8, NULL, NULL);
}
