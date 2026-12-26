#ifndef DS4_PROXY_H
#define DS4_PROXY_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>
#include <stdbool.h>
#include "stick_filter.h"

typedef struct ds4_config_s {
    int enable_log;
    int spoof_device_path;
    int force_pid;          /* 0 = keep real, or 0x05C4 / 0x09CC */
    int ds5_as_ds4;         /* present a Bluetooth DualSense as a DualShock 4 */
    int force_version;      /* 0 = keep real, default 0x0100 (BCD) for libScePad */
    int set_initial_led;
    int led_r;
    int led_g;
    int led_b;
    int verify_crc;         /* 0 = accept even if BT stack strips/modifies CRC, 1 = strict */
    int hook_loaded_modules;
    int xinput_bridge;      /* expose the pad as XInput user 0 */
    int stick_fix;          /* filter stick noise, spikes and drift */
    stick_filter_cfg_t stick;
} ds4_config_t;

extern ds4_config_t g_cfg;
extern HMODULE g_self_module;

void ds4_log(const char *fmt, ...);
void ds4_load_config(HMODULE self);
void ds4_log_close(void);

void ds4_hooks_init(void);
void ds4_hooks_shutdown(bool process_terminating);
void ds4_hooks_patch_module(HMODULE mod);
FARPROC ds4_real_proc(HMODULE mod, const char *name);
bool ds4_is_our_code(const void *p);

void ds4_proxy_ensure_loaded(void);

void ds4_bridge_install(void);
void *ds4_bridge_lookup(const char *name);
void *ds4_bridge_xinput(const char *dll, const char *name, WORD ordinal, void *real);
bool ds4_bridge_hides(const WCHAR *path);

#endif /* DS4_PROXY_H */
