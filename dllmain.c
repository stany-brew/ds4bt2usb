#include "ds4_proxy.h"
#include <stdarg.h>
#include <stdio.h>

#ifndef DS4_PROXY_NAME
#define DS4_PROXY_NAME "proxy.dll"
#endif

ds4_config_t g_cfg;
HMODULE g_self_module = NULL;

static HANDLE g_log_file = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_log_cs;
static bool g_log_cs_init = false;

static void get_dll_dir(HMODULE self, WCHAR out_dir[MAX_PATH]) {
    out_dir[0] = 0;
    DWORD len = GetModuleFileNameW(self, out_dir, MAX_PATH);
    if (len == 0) return;
    for (DWORD i = len; i > 0; i--) {
        if (out_dir[i - 1] == L'\\' || out_dir[i - 1] == L'/') {
            out_dir[i] = 0;
            break;
        }
    }
}

void ds4_load_config(HMODULE self) {
    WCHAR dir[MAX_PATH], ini[MAX_PATH];
    get_dll_dir(self, dir);
    wsprintfW(ini, L"%lsds4bt2usb.ini", dir);

    g_cfg.enable_log          = GetPrivateProfileIntW(L"ds4bt2usb", L"EnableLog", 1, ini);
    g_cfg.spoof_device_path   = GetPrivateProfileIntW(L"ds4bt2usb", L"SpoofDevicePath", 1, ini);
    g_cfg.force_pid           = GetPrivateProfileIntW(L"ds4bt2usb", L"ForcePid", 0, ini);
    g_cfg.force_version       = GetPrivateProfileIntW(L"ds4bt2usb", L"ForceVersion", 0x0100, ini);
    g_cfg.set_initial_led     = GetPrivateProfileIntW(L"ds4bt2usb", L"SetInitialLed", 1, ini);
    g_cfg.led_r               = GetPrivateProfileIntW(L"ds4bt2usb", L"LedR", 0, ini);
    g_cfg.led_g               = GetPrivateProfileIntW(L"ds4bt2usb", L"LedG", 180, ini);
    g_cfg.led_b               = GetPrivateProfileIntW(L"ds4bt2usb", L"LedB", 255, ini);
    g_cfg.verify_crc          = GetPrivateProfileIntW(L"ds4bt2usb", L"VerifyCrc", 0, ini);
    g_cfg.hook_loaded_modules = GetPrivateProfileIntW(L"ds4bt2usb", L"HookLoadedModules", 1, ini);
    g_cfg.xinput_bridge       = GetPrivateProfileIntW(L"ds4bt2usb", L"XInputBridge", 0, ini);

    if (g_cfg.enable_log) {
        WCHAR log_path[MAX_PATH];
        wsprintfW(log_path, L"%lsds4bt2usb.log", dir);
        InitializeCriticalSection(&g_log_cs);
        g_log_cs_init = true;
        g_log_file = CreateFileW(log_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
}

void ds4_log(const char *fmt, ...) {
    if (!g_cfg.enable_log || g_log_file == INVALID_HANDLE_VALUE || !g_log_cs_init) return;

    char line[1024];
    SYSTEMTIME st;
    GetLocalTime(&st);
    int prefix = snprintf(line, sizeof(line), "[%02d:%02d:%02d.%03d] ",
                          st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    if (prefix < 0) prefix = 0;

    va_list ap;
    va_start(ap, fmt);
    int body = vsnprintf(line + prefix, sizeof(line) - (size_t)prefix - 2, fmt, ap);
    va_end(ap);
    if (body < 0) body = 0;

    int total = prefix + body;
    if (total > (int)sizeof(line) - 2) total = (int)sizeof(line) - 2;
    line[total++] = '\r';
    line[total++] = '\n';

    EnterCriticalSection(&g_log_cs);
    DWORD written = 0;
    WriteFile(g_log_file, line, (DWORD)total, &written, NULL);
    LeaveCriticalSection(&g_log_cs);
}

void ds4_log_close(void) {
    if (g_log_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log_file);
        g_log_file = INVALID_HANDLE_VALUE;
    }
    if (g_log_cs_init) {
        DeleteCriticalSection(&g_log_cs);
        g_log_cs_init = false;
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self_module = hModule;
        DisableThreadLibraryCalls(hModule);
        /* Games often LoadLibrary/FreeLibrary xinput while probing for pads. Patched IATs and the
         * bridge thread live in this DLL, so it must never be unmapped before the process exits. */
        HMODULE pinned = NULL;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           (LPCWSTR)(void *)&g_self_module, &pinned);
        ds4_load_config(hModule);
        ds4_proxy_ensure_loaded();
        ds4_log("ds4bt2usb %s proxy attached (spoofPath=%d forcePid=0x%04X forceVer=0x%04X verifyCrc=%d)",
                DS4_PROXY_NAME, g_cfg.spoof_device_path, g_cfg.force_pid, g_cfg.force_version, g_cfg.verify_crc);
        ds4_bridge_install();
        ds4_hooks_init();
    } else if (reason == DLL_PROCESS_DETACH) {
        ds4_log("ds4bt2usb detaching (terminating=%d)", reserved != NULL ? 1 : 0);
        ds4_hooks_shutdown(reserved != NULL);
        ds4_log_close();
    }
    return TRUE;
}
