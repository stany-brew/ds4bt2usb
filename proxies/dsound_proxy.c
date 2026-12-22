#include "../ds4_proxy.h"

FARPROC p_dsound_DirectSoundCreate = NULL;
FARPROC p_dsound_DirectSoundEnumerateA = NULL;
FARPROC p_dsound_DirectSoundEnumerateW = NULL;
FARPROC p_dsound_DllCanUnloadNow = NULL;
FARPROC p_dsound_DllGetClassObject = NULL;
FARPROC p_dsound_DirectSoundCaptureCreate = NULL;
FARPROC p_dsound_DirectSoundCaptureEnumerateA = NULL;
FARPROC p_dsound_DirectSoundCaptureEnumerateW = NULL;
FARPROC p_dsound_GetDeviceID = NULL;
FARPROC p_dsound_DirectSoundFullDuplexCreate = NULL;
FARPROC p_dsound_DirectSoundCreate8 = NULL;
FARPROC p_dsound_DirectSoundCaptureCreate8 = NULL;

static INIT_ONCE g_dsound_once = INIT_ONCE_STATIC_INIT;
static HMODULE g_real_dsound = NULL;

static BOOL CALLBACK init_real_dsound(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    WCHAR sysdir[MAX_PATH];
    UINT len = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (len == 0 || len + 32 >= MAX_PATH) return FALSE;
    lstrcatW(sysdir, L"\\dsound.dll");
    g_real_dsound = LoadLibraryW(sysdir);
    if (!g_real_dsound) return FALSE;
    p_dsound_DirectSoundCreate = GetProcAddress(g_real_dsound, "DirectSoundCreate");
    p_dsound_DirectSoundEnumerateA = GetProcAddress(g_real_dsound, "DirectSoundEnumerateA");
    p_dsound_DirectSoundEnumerateW = GetProcAddress(g_real_dsound, "DirectSoundEnumerateW");
    p_dsound_DllCanUnloadNow = GetProcAddress(g_real_dsound, "DllCanUnloadNow");
    p_dsound_DllGetClassObject = GetProcAddress(g_real_dsound, "DllGetClassObject");
    p_dsound_DirectSoundCaptureCreate = GetProcAddress(g_real_dsound, "DirectSoundCaptureCreate");
    p_dsound_DirectSoundCaptureEnumerateA = GetProcAddress(g_real_dsound, "DirectSoundCaptureEnumerateA");
    p_dsound_DirectSoundCaptureEnumerateW = GetProcAddress(g_real_dsound, "DirectSoundCaptureEnumerateW");
    p_dsound_GetDeviceID = GetProcAddress(g_real_dsound, "GetDeviceID");
    p_dsound_DirectSoundFullDuplexCreate = GetProcAddress(g_real_dsound, "DirectSoundFullDuplexCreate");
    p_dsound_DirectSoundCreate8 = GetProcAddress(g_real_dsound, "DirectSoundCreate8");
    p_dsound_DirectSoundCaptureCreate8 = GetProcAddress(g_real_dsound, "DirectSoundCaptureCreate8");
    return TRUE;
}

void ds4_proxy_ensure_loaded(void) {
    InitOnceExecuteOnce(&g_dsound_once, init_real_dsound, NULL, NULL);
}
