#ifndef GAME_DETECT_H
#define GAME_DETECT_H

/* Platform-independent part of ds4bt2usb-setup: reads PE files and launcher manifests from memory
 * and decides which proxy DLL fits a game. No Windows API here, so it can be unit-tested. */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Order = preference when the evidence is equally strong. */
enum { PX_WINMM, PX_VERSION, PX_WINHTTP, PX_DINPUT8, PX_DSOUND, PX_XINPUT1_4, PX_XINPUT1_3, PX_COUNT };
extern const char *const gd_proxy_names[PX_COUNT];   /* "winmm", "version", ... */

int  gd_proxy_index(const char *dll_name);           /* "WINMM.dll" / "winmm" -> PX_WINMM, else -1 */
bool gd_ieq(const char *a, const char *b);
bool gd_icontains(const char *hay, const char *needle);

/* ---- PE files (raw file contents, not a loaded module) ---- */
typedef struct {
    const uint8_t *data;
    size_t   size;
    bool     is_dll;
    bool     runs_as_64;      /* x64 image, or an AnyCPU .NET one */
    bool     system32_only;   /* linked with /DEPENDENTLOADFLAG: static imports ignore the game folder */
    bool     pe32plus;
    uint32_t sections_off, section_count, dirs_off, dir_count;
} pe_file_t;

/* func is NULL for imports by ordinal. Returning false stops the walk. */
typedef bool (*pe_import_cb)(void *ctx, const char *dll, const char *func, uint32_t ordinal, bool delayed);

bool pe_open(pe_file_t *pe, const void *data, size_t size);
void pe_each_import(const pe_file_t *pe, pe_import_cb cb, void *ctx);
bool pe_has_export(const pe_file_t *pe, const char *func, uint32_t ordinal);

/* Names worth finding outside the import table (LoadLibrary / GetProcAddress / DllImport). */
#define GD_STR_SCEPAD      0x01u
#define GD_STR_HID         0x02u
#define GD_STR_XINPUT1_4   0x04u
#define GD_STR_XINPUT1_3   0x08u
#define GD_STR_XINPUT9_1_0 0x10u
uint32_t gd_scan_strings(const pe_file_t *pe);       /* ASCII and UTF-16, code sections are skipped */

/* ---- Decision ---- */
typedef enum { EV_NONE, EV_STRING, EV_DELAYED, EV_NEIGHBOUR, EV_STATIC } gd_evidence_t;

typedef struct {
    gd_evidence_t evidence[PX_COUNT];
    bool blocked[PX_COUNT];   /* a foreign DLL with that name is there, or our proxy lacks an export */
    bool scepad;              /* Sony's libScePad */
    bool hid;                 /* reads HID devices itself */
    bool hid_only_in_sdl;
    bool xinput;              /* xinput1_4 / xinput1_3 */
    bool xinput910;
} gd_facts_t;

typedef enum {
    GD_NATIVE,        /* talks to the pad itself: the translator is what it needs */
    GD_MAYBE,         /* reads HID, but whether it knows Sony pads is unclear */
    GD_BRIDGE,        /* XInput only: needs XInputBridge=1 */
    GD_NO_PAD,        /* no sign of controller code; order still lists what the game would load */
    GD_NO_SLOT        /* needs us, but does not load any of our DLLs */
} gd_verdict_t;

typedef struct {
    gd_verdict_t verdict;
    bool bridge;
    bool tested;              /* from the list of games checked by hand */
    int  order[PX_COUNT];     /* suitable proxies, best first */
    int  count;
} gd_result_t;

void gd_decide(const gd_facts_t *facts, const char *exe_name, gd_result_t *out);

/* How likely this .exe is the game itself; < 0 = helper. rel_path is relative to the game folder. */
int gd_exe_score(const char *rel_path, uint64_t size, bool is64, bool has_unity_player, bool is_launch_hint);

/* Anti-cheat name if this file or folder name belongs to one, else NULL. */
const char *gd_anticheat_by_name(const char *file_name);
const char *gd_anticheat_by_steam_appid(uint32_t appid);

/* ---- Launcher manifests ---- */
/* Steam VDF/ACF: next key with a string value, sections are flattened. */
bool gd_vdf_next(const char **cursor, char *key, size_t key_size, char *val, size_t val_size);
/* First "key": "string" in a JSON text (enough for Epic .item files). */
bool gd_json_string(const char *text, const char *key, char *out, size_t out_size);

#endif /* GAME_DETECT_H */
