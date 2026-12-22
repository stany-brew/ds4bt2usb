#include "../ds4_proxy.h"

FARPROC p_version_GetFileVersionInfoA = NULL;
FARPROC p_version_GetFileVersionInfoByHandle = NULL;
FARPROC p_version_GetFileVersionInfoExA = NULL;
FARPROC p_version_GetFileVersionInfoExW = NULL;
FARPROC p_version_GetFileVersionInfoSizeA = NULL;
FARPROC p_version_GetFileVersionInfoSizeExA = NULL;
FARPROC p_version_GetFileVersionInfoSizeExW = NULL;
FARPROC p_version_GetFileVersionInfoSizeW = NULL;
FARPROC p_version_GetFileVersionInfoW = NULL;
FARPROC p_version_VerFindFileA = NULL;
FARPROC p_version_VerFindFileW = NULL;
FARPROC p_version_VerInstallFileA = NULL;
FARPROC p_version_VerInstallFileW = NULL;
FARPROC p_version_VerLanguageNameA = NULL;
FARPROC p_version_VerLanguageNameW = NULL;
FARPROC p_version_VerQueryValueA = NULL;
FARPROC p_version_VerQueryValueW = NULL;

static INIT_ONCE g_version_once = INIT_ONCE_STATIC_INIT;
static HMODULE g_real_version = NULL;

static BOOL CALLBACK init_real_version(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    WCHAR sysdir[MAX_PATH];
    UINT len = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (len == 0 || len + 32 >= MAX_PATH) return FALSE;
    lstrcatW(sysdir, L"\\version.dll");
    g_real_version = LoadLibraryW(sysdir);
    if (!g_real_version) return FALSE;
    p_version_GetFileVersionInfoA = GetProcAddress(g_real_version, "GetFileVersionInfoA");
    p_version_GetFileVersionInfoByHandle = GetProcAddress(g_real_version, "GetFileVersionInfoByHandle");
    p_version_GetFileVersionInfoExA = GetProcAddress(g_real_version, "GetFileVersionInfoExA");
    p_version_GetFileVersionInfoExW = GetProcAddress(g_real_version, "GetFileVersionInfoExW");
    p_version_GetFileVersionInfoSizeA = GetProcAddress(g_real_version, "GetFileVersionInfoSizeA");
    p_version_GetFileVersionInfoSizeExA = GetProcAddress(g_real_version, "GetFileVersionInfoSizeExA");
    p_version_GetFileVersionInfoSizeExW = GetProcAddress(g_real_version, "GetFileVersionInfoSizeExW");
    p_version_GetFileVersionInfoSizeW = GetProcAddress(g_real_version, "GetFileVersionInfoSizeW");
    p_version_GetFileVersionInfoW = GetProcAddress(g_real_version, "GetFileVersionInfoW");
    p_version_VerFindFileA = GetProcAddress(g_real_version, "VerFindFileA");
    p_version_VerFindFileW = GetProcAddress(g_real_version, "VerFindFileW");
    p_version_VerInstallFileA = GetProcAddress(g_real_version, "VerInstallFileA");
    p_version_VerInstallFileW = GetProcAddress(g_real_version, "VerInstallFileW");
    p_version_VerLanguageNameA = GetProcAddress(g_real_version, "VerLanguageNameA");
    p_version_VerLanguageNameW = GetProcAddress(g_real_version, "VerLanguageNameW");
    p_version_VerQueryValueA = GetProcAddress(g_real_version, "VerQueryValueA");
    p_version_VerQueryValueW = GetProcAddress(g_real_version, "VerQueryValueW");
    return TRUE;
}

void ds4_proxy_ensure_loaded(void) {
    InitOnceExecuteOnce(&g_version_once, init_real_version, NULL, NULL);
}
