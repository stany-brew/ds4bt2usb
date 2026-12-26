/* ds4bt2usb-setup: finds installed games, works out which proxy DLL each one loads, installs it and
 * checks through ds4bt2usb.log whether it worked. Only copies files, never touches a running game.
 * Without arguments it opens the window from setup_gui.c, with arguments it works as a command. */
#include "setup.h"
#include "stick_report.h"
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_DEPTH   10
#define MAX_FILES   200000
#define MAX_CLOSURE 256
#define INI_NAME    L"ds4bt2usb.ini"
#define LOG_NAME    L"ds4bt2usb.log"
#define PREV_NAME   L"ds4bt2usb-prev.log"
#define CHOSEN_LIST L"ds4bt2usb-games.txt"     /* .exe files picked by hand, one UTF-8 path per line */
/* Present in every proxy DLL we build: tells our files from the game's own ones. */
#define OUR_MARKER  "ds4bt2usb %s proxy attached"
/* Present only in the DLLs that can correct the sticks. */
#define STICK_MARKER "Stick filter on"
#define MASK_MARKER  "presented as DualShock 4"
#define MASK_KEY     L"DualSenseAsDualShock4"
#define STICK_NAME  L"ds4bt2usb-sticks.ini"    /* settings of the pad, next to this program */
#define REPORT_NAME L"ds4bt2usb-sticks-test.html"
#define BRIDGE_MARKER "XInput bridge enabled"        /* DLLs that can carry the bridge */

bool g_russian;
bool g_access_denied;
volatile bool g_stop_test;
game_t *g_games;
int     g_game_count;
static int     g_game_cap;
static WCHAR   g_self_dir[PATH_CCH];     /* folder of this program, with trailing backslash */
static WCHAR   g_source_dir[PATH_CCH];   /* where our DLLs are, with trailing backslash */

/* ---- Output and small helpers ---- */
static void help(void);

static void out(const WCHAR *fmt, ...) {
    WCHAR buf[4096];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnwprintf(buf, 4095, fmt, ap);
    va_end(ap);
    if (n < 0 || n > 4095) n = 4095;
    buf[n] = 0;
    n = (int)wcslen(buf);
    if (gui_active()) { gui_print(buf); return; }

    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode, done;
    if (GetConsoleMode(h, &mode)) {
        WriteConsoleW(h, buf, (DWORD)n, &done, NULL);
    } else {
        char u8[4096 * 3];
        int len = WideCharToMultiByte(CP_UTF8, 0, buf, n, u8, sizeof(u8), NULL, NULL);
        WriteFile(h, u8, (DWORD)len, &done, NULL);
    }
}

/* Prints a line that the next output overwrites. Only for a real console. */
static void progress(const WCHAR *text) {
    DWORD mode;
    if (gui_active()) { gui_progress(text); return; }
    if (GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode)) out(L"\r%-70.70ls\r", text);
}

static void to_u8(const WCHAR *w, char *buf, int size) {
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, size, NULL, NULL)) buf[0] = 0;
}
static void from_u8(const char *s, WCHAR *buf, int cch) {
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, buf, cch)) buf[0] = 0;
}

static bool join(WCHAR *dst, const WCHAR *dir, const WCHAR *name) {
    size_t d = wcslen(dir), n = wcslen(name);
    bool sep = d && dir[d - 1] != L'\\';
    if (d + n + 2 > PATH_CCH) { dst[0] = 0; return false; }
    if (dst != dir) memmove(dst, dir, d * sizeof(WCHAR));
    if (sep) dst[d++] = L'\\';
    memmove(dst + d, name, (n + 1) * sizeof(WCHAR));
    return true;
}

static const WCHAR *base_name(const WCHAR *path) {
    const WCHAR *b = path;
    for (; *path; path++) if (*path == L'\\' || *path == L'/') b = path + 1;
    return b;
}

static bool is_file(const WCHAR *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool is_dir(const WCHAR *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void proxy_path(WCHAR *dst, const WCHAR *dir, int px) {
    WCHAR name[32];
    _snwprintf(name, 32, L"%hs.dll", gd_proxy_names[px]);
    join(dst, dir, name);
}

typedef struct { const uint8_t *data; size_t size; } map_t;

static bool map_file(const WCHAR *path, map_t *m) {
    m->data = NULL;
    m->size = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0) {
        HANDLE s = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL);
        if (s) {
            m->data = MapViewOfFile(s, FILE_MAP_READ, 0, 0, 0);
            m->size = (size_t)sz.QuadPart;
            CloseHandle(s);
        }
    }
    CloseHandle(f);
    return m->data != NULL;
}
static void unmap_file(map_t *m) { if (m->data) UnmapViewOfFile(m->data); m->data = NULL; }

/* Small text file as a NUL-terminated buffer; free() it. */
static char *read_text(const WCHAR *path, DWORD max) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(f, NULL), got = 0;
    if (size == INVALID_FILE_SIZE || size > max) size = max;
    char *buf = malloc((size_t)size + 1);
    if (buf) {
        if (!ReadFile(f, buf, size, &got, NULL)) got = 0;
        buf[got] = 0;
    }
    CloseHandle(f);
    return buf;
}

static bool dll_contains(const WCHAR *path, const char *marker) {
    map_t m;
    if (!map_file(path, &m)) return false;
    bool found = false;
    size_t n = strlen(marker);
    if (m.size < 8u * 1024 * 1024)
        for (size_t i = 0; i + n <= m.size && !found; i++)
            found = m.data[i] == (uint8_t)marker[0] && memcmp(m.data + i, marker, n) == 0;
    unmap_file(&m);
    return found;
}
static bool is_our_dll(const WCHAR *path) { return dll_contains(path, OUR_MARKER); }

int installed_proxy(const WCHAR *dir) {
    for (int p = 0; p < PX_COUNT; p++) {
        WCHAR path[PATH_CCH];
        proxy_path(path, dir, p);
        if (is_file(path) && is_our_dll(path)) return p;
    }
    return -1;
}

/* ---- Game list ---- */
static game_t *add_game(const WCHAR *store, const WCHAR *name, const WCHAR *root) {
    WCHAR full[PATH_CCH];
    DWORD n = GetFullPathNameW(root, PATH_CCH, full, NULL);
    if (!n || n >= PATH_CCH || !is_dir(full)) return NULL;
    while (n > 3 && full[n - 1] == L'\\') full[--n] = 0;
    for (int i = 0; i < g_game_count; i++) if (_wcsicmp(g_games[i].root, full) == 0) return NULL;
    if (g_game_count == g_game_cap) {
        int cap = g_game_cap ? g_game_cap * 2 : 64;
        game_t *p = realloc(g_games, (size_t)cap * sizeof(game_t));
        if (!p) return NULL;
        g_games = p;
        g_game_cap = cap;
    }
    game_t *g = &g_games[g_game_count++];
    memset(g, 0, sizeof(*g));
    g->store = store;
    wcscpy(g->root, full);
    wcsncpy(g->name, name && *name ? name : base_name(full), 255);
    return g;
}

static bool reg_string(HKEY root, const WCHAR *key, const WCHAR *value, WCHAR *buf, DWORD cch) {
    DWORD bytes = cch * sizeof(WCHAR);
    return RegGetValueW(root, key, value, RRF_RT_REG_SZ, NULL, buf, &bytes) == ERROR_SUCCESS && buf[0];
}

static void find_steam_library(const WCHAR *library) {
    WCHAR apps[PATH_CCH], path[PATH_CCH];
    if (!join(apps, library, L"steamapps") || !join(path, apps, L"appmanifest_*.acf")) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!join(path, apps, fd.cFileName)) continue;
        char *text = read_text(path, 1024 * 1024);
        if (!text) continue;
        char key[128], val[1024], name[1024] = "", dir[1024] = "", id[32] = "";
        const char *cur = text;
        while (gd_vdf_next(&cur, key, sizeof(key), val, sizeof(val))) {
            if (!name[0] && gd_ieq(key, "name")) strcpy(name, val);
            else if (!dir[0] && gd_ieq(key, "installdir")) strcpy(dir, val);
            else if (!id[0] && gd_ieq(key, "appid")) snprintf(id, sizeof(id), "%.31s", val);
        }
        free(text);
        WCHAR wname[1024], wdir[1024];
        from_u8(name, wname, 1024);
        from_u8(dir, wdir, 1024);
        DWORD appid = (DWORD)strtoul(id, NULL, 10);
        if (!wdir[0] || appid == 228980 /* Steamworks Common Redistributables */) continue;
        if (!join(path, apps, L"common") || !join(path, path, wdir)) continue;
        game_t *g = add_game(L"Steam", wname, path);
        if (g) g->steam_appid = appid;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void find_steam(void) {
    WCHAR steam[PATH_CCH], path[PATH_CCH];
    if (!reg_string(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", steam, PATH_CCH) &&
        !reg_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", steam, PATH_CCH))
        return;
    find_steam_library(steam);
    if (!join(path, steam, L"steamapps\\libraryfolders.vdf")) return;
    char *text = read_text(path, 4 * 1024 * 1024);
    if (!text) return;
    char key[128], val[2048];
    const char *cur = text;
    while (gd_vdf_next(&cur, key, sizeof(key), val, sizeof(val))) {
        /* old format: "1" "D:\\Steam", new one: "1" { "path" "D:\\Steam" ... } */
        bool old_format = key[0] >= '0' && key[0] <= '9' && strchr(val, '\\');
        if (!gd_ieq(key, "path") && !old_format) continue;
        WCHAR lib[PATH_CCH];
        from_u8(val, lib, PATH_CCH);
        if (lib[0]) find_steam_library(lib);
    }
    free(text);
}

static void find_epic(void) {
    WCHAR dir[PATH_CCH], path[PATH_CCH];
    DWORD n = GetEnvironmentVariableW(L"ProgramData", dir, PATH_CCH);
    if (!n || n >= PATH_CCH || !join(dir, dir, L"Epic\\EpicGamesLauncher\\Data\\Manifests")) return;
    if (!join(path, dir, L"*.item")) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!join(path, dir, fd.cFileName)) continue;
        char *text = read_text(path, 4 * 1024 * 1024);
        if (!text) continue;
        char name[1024], loc[2048], exe[2048];
        WCHAR wname[1024] = L"", wloc[PATH_CCH] = L"";
        if (gd_json_string(text, "DisplayName", name, sizeof(name))) from_u8(name, wname, 1024);
        if (gd_json_string(text, "InstallLocation", loc, sizeof(loc))) from_u8(loc, wloc, PATH_CCH);
        game_t *g = wloc[0] ? add_game(L"Epic", wname, wloc) : NULL;
        if (g && gd_json_string(text, "LaunchExecutable", exe, sizeof(exe))) from_u8(exe, g->hint_exe, PATH_CCH);
        free(text);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void find_gog(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\GOG.com\\Games", 0, KEY_READ, &key)) return;
    WCHAR sub[256];
    for (DWORD i = 0, len = 256; RegEnumKeyExW(key, i, sub, &len, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++, len = 256) {
        WCHAR name[256] = L"", path[PATH_CCH], exe[PATH_CCH];
        if (!reg_string(key, sub, L"path", path, PATH_CCH)) continue;
        reg_string(key, sub, L"gameName", name, 256);
        game_t *g = add_game(L"GOG", name, path);
        if (g && reg_string(key, sub, L"exeFile", exe, PATH_CCH)) wcscpy(g->hint_exe, exe);
    }
    RegCloseKey(key);
}

/* ---- Analysis of one game ---- */
typedef struct { WCHAR *path; uint64_t size; bool is_exe; } bin_t;
typedef struct {
    bin_t *items;
    int count, cap, seen;
    const char *anticheat;
} files_t;

static void walk(files_t *fs, const WCHAR *dir, int depth) {
    WCHAR path[PATH_CCH];
    WIN32_FIND_DATAW fd;
    if (depth > MAX_DEPTH || !join(path, dir, L"*")) return;
    HANDLE h = FindFirstFileExW(path, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (++fs->seen > MAX_FILES) break;
        char u8[MAX_PATH * 3];
        to_u8(fd.cFileName, u8, sizeof(u8));
        if (!fs->anticheat) fs->anticheat = gd_anticheat_by_name(u8);
        if (!join(path, dir, fd.cFileName)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) walk(fs, path, depth + 1);
            continue;
        }
        const WCHAR *ext = wcsrchr(fd.cFileName, L'.');
        bool exe = ext && _wcsicmp(ext, L".exe") == 0;
        if (!exe && !(ext && _wcsicmp(ext, L".dll") == 0)) continue;
        if (fs->count == fs->cap) {
            int cap = fs->cap ? fs->cap * 2 : 128;
            bin_t *p = realloc(fs->items, (size_t)cap * sizeof(bin_t));
            if (!p) break;
            fs->items = p;
            fs->cap = cap;
        }
        bin_t *b = &fs->items[fs->count];
        b->path = _wcsdup(path);
        b->size = (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        b->is_exe = exe;
        if (b->path) fs->count++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void dir_of(const WCHAR *path, WCHAR *dir) {
    size_t n = (size_t)(base_name(path) - path);
    memmove(dir, path, n * sizeof(WCHAR));
    dir[n] = 0;
}

static void pick_exe(game_t *g, const files_t *fs) {
    int best = -1;
    bool best64 = false;
    size_t root_len = wcslen(g->root);
    for (int i = 0; i < fs->count; i++) {
        if (!fs->items[i].is_exe) continue;
        const WCHAR *path = fs->items[i].path, *rel = path + root_len;
        while (*rel == L'\\') rel++;

        map_t m;
        pe_file_t pe;
        if (!map_file(path, &m)) continue;
        bool ok = pe_open(&pe, m.data, m.size) && !pe.is_dll, is64 = ok && pe.runs_as_64;
        unmap_file(&m);
        if (!ok) continue;

        WCHAR dir[PATH_CCH], unity[PATH_CCH], hint[PATH_CCH];
        dir_of(path, dir);
        bool has_unity = join(unity, dir, L"UnityPlayer.dll") && is_file(unity);
        wcscpy(hint, g->hint_exe);
        for (WCHAR *c = hint; *c; c++) if (*c == L'/') *c = L'\\';
        char rel8[PATH_CCH * 3];
        to_u8(rel, rel8, sizeof(rel8));
        int s = gd_exe_score(rel8, fs->items[i].size, is64, has_unity, hint[0] && _wcsicmp(hint, rel) == 0);
        if (s > best) { best = s; best64 = is64; wcscpy(g->exe, path); }
    }
    if (best >= 0 && !best64) g->only_x86 = true;

    /* The user's choice wins, unless it is only a launcher: an Unreal stub in front of the real
     * -Win64-Shipping.exe, or a 32-bit file while the game itself is 64-bit. */
    map_t m;
    pe_file_t pe;
    if (g->chosen_exe[0] && map_file(g->chosen_exe, &m)) {
        bool ok = pe_open(&pe, m.data, m.size) && !pe.is_dll, is64 = ok && pe.runs_as_64;
        unmap_file(&m);
        bool stub = wcsstr(base_name(g->exe), L"-Shipping") && !wcsstr(base_name(g->chosen_exe), L"-Shipping");
        if (ok && (best < 0 || !(stub || (best64 && !is64)))) {
            wcscpy(g->exe, g->chosen_exe);
            g->only_x86 = !is64;
        }
    }
    dir_of(g->exe, g->dir);
}

typedef struct {
    game_t *g;
    gd_evidence_t static_ev, delayed_ev;
    WCHAR (*queue)[PATH_CCH];      /* local DLLs still to read, for the static closure */
    int *queue_count;
    const WCHAR *module_dir;
    const pe_file_t *ours;         /* our proxies, to compare exports */
    const char *last_dll;
} import_ctx_t;

static void queue_local(import_ctx_t *c, const WCHAR *dir, const WCHAR *name, bool *found) {
    WCHAR path[PATH_CCH];
    if (*found || !join(path, dir, name) || !is_file(path)) return;
    *found = true;
    for (int i = 0; i < *c->queue_count; i++) if (_wcsicmp(c->queue[i], path) == 0) return;
    if (*c->queue_count < MAX_CLOSURE) wcscpy(c->queue[(*c->queue_count)++], path);
}

static bool on_import(void *ctx, const char *dll, const char *func, uint32_t ordinal, bool delayed) {
    import_ctx_t *c = ctx;
    gd_facts_t *f = &c->g->facts;
    int p = gd_proxy_index(dll);
    if (p >= 0) {
        gd_evidence_t ev = delayed ? c->delayed_ev : c->static_ev;
        if (ev > f->evidence[p]) f->evidence[p] = ev;
        /* A static import our proxy does not export would stop the game from starting. */
        if ((func || ordinal) && !pe_has_export(&c->ours[p], func, ordinal)) f->blocked[p] = true;
        if (p == PX_XINPUT1_4 || p == PX_XINPUT1_3) f->xinput = true;
    }
    if (dll != c->last_dll) {
        c->last_dll = dll;
        if (gd_ieq(dll, "xinput9_1_0.dll")) f->xinput910 = true;
        if (c->queue && !delayed && p < 0 && strlen(dll) < 200) {
            WCHAR name[256];
            bool found = false;
            from_u8(dll, name, 256);
            queue_local(c, c->g->dir, name, &found);
            queue_local(c, c->module_dir, name, &found);
        }
    }
    return true;
}

static void read_module(import_ctx_t *c, const WCHAR *path, bool in_closure, bool *hid_outside_sdl) {
    map_t m;
    pe_file_t pe;
    if (!map_file(path, &m)) return;
    if (pe_open(&pe, m.data, m.size) && pe.runs_as_64) {
        gd_facts_t *f = &c->g->facts;
        WCHAR dir[PATH_CCH];
        dir_of(path, dir);
        c->module_dir = dir;
        c->last_dll = NULL;
        c->static_ev = pe.system32_only ? EV_NONE : in_closure ? EV_STATIC : EV_NEIGHBOUR;
        c->delayed_ev = EV_DELAYED;
        pe_each_import(&pe, on_import, c);

        uint32_t s = gd_scan_strings(&pe);
        if (s & GD_STR_SCEPAD) f->scepad = true;
        if (s & GD_STR_HID) {
            f->hid = true;
            if (_wcsnicmp(base_name(path), L"SDL", 3) != 0) *hid_outside_sdl = true;
        }
        if (s & GD_STR_XINPUT9_1_0) f->xinput910 = true;
        if (s & (GD_STR_XINPUT1_4 | GD_STR_XINPUT1_3)) f->xinput = true;
        if ((s & GD_STR_XINPUT1_4) && !f->evidence[PX_XINPUT1_4]) f->evidence[PX_XINPUT1_4] = EV_STRING;
        if ((s & GD_STR_XINPUT1_3) && !f->evidence[PX_XINPUT1_3]) f->evidence[PX_XINPUT1_3] = EV_STRING;
    }
    unmap_file(&m);
}

static bool is_pad_library(const WCHAR *path) {
    const WCHAR *b = base_name(path);
    return _wcsnicmp(b, L"libScePad", 9) == 0 || _wcsnicmp(b, L"SDL2", 4) == 0 || _wcsnicmp(b, L"SDL3", 4) == 0;
}

static void analyze(game_t *g, const pe_file_t *ours) {
    files_t fs = { 0 };
    memset(&g->facts, 0, sizeof(g->facts));
    memset(&g->result, 0, sizeof(g->result));
    g->exe[0] = g->dir[0] = 0;
    g->only_x86 = false;
    walk(&fs, g->root, 0);
    g->anticheat = fs.anticheat ? fs.anticheat : gd_anticheat_by_steam_appid(g->steam_appid);
    if (!g->anticheat) g->anticheat = g->outer_anticheat;

    pick_exe(g, &fs);

    WCHAR (*queue)[PATH_CCH] = g->exe[0] && !g->only_x86 && !g->anticheat
                             ? malloc(MAX_CLOSURE * sizeof(*queue)) : NULL;
    if (queue) {
        int count = 0;
        bool hid_outside_sdl = false;
        import_ctx_t c = { .g = g, .queue = queue, .queue_count = &count, .ours = ours };
        wcscpy(queue[count++], g->exe);
        for (int i = 0; i < count; i++) read_module(&c, queue[i], true, &hid_outside_sdl);

        /* DLLs loaded at run time: everything next to the exe, pad libraries wherever they are */
        c.queue = NULL;
        size_t dir_len = wcslen(g->dir);
        for (int i = 0; i < fs.count; i++) {
            const WCHAR *path = fs.items[i].path;
            bool beside = _wcsnicmp(path, g->dir, dir_len) == 0 && !wcschr(path + dir_len, L'\\');
            if (fs.items[i].is_exe || (!beside && !is_pad_library(path))) continue;
            if (beside && is_our_dll(path)) continue;
            bool done = false;
            for (int k = 0; k < count && !done; k++) done = _wcsicmp(queue[k], path) == 0;
            if (!done) read_module(&c, path, false, &hid_outside_sdl);
        }
        free(queue);
        g->facts.hid_only_in_sdl = g->facts.hid && !hid_outside_sdl;

        for (int p = 0; p < PX_COUNT; p++) {
            WCHAR path[PATH_CCH];
            proxy_path(path, g->dir, p);
            if (is_file(path) && !is_our_dll(path)) g->facts.blocked[p] = true;
            if (!ours[p].data) g->facts.blocked[p] = true;
        }
        char exe8[PATH_CCH];
        to_u8(base_name(g->exe), exe8, sizeof(exe8));
        gd_decide(&g->facts, exe8, &g->result);
    }
    for (int i = 0; i < fs.count; i++) free(fs.items[i].path);
    free(fs.items);
}

/* ---- Commands ---- */
bool is_refused(const game_t *g) { return !g->exe[0] || g->only_x86 || g->anticheat; }

/* Worth suggesting without being asked. */
static bool can_install(const game_t *g) {
    return !is_refused(g) && g->result.count > 0 && g->result.verdict != GD_NO_PAD;
}

static int rank(const game_t *g) {
    if (!can_install(g)) return 3;
    return g->result.verdict == GD_NATIVE ? 0 : g->result.verdict == GD_MAYBE ? 1 : 2;
}

static int by_rank(const void *a, const void *b) {
    int ra = rank(a), rb = rank(b);
    return ra != rb ? ra - rb : _wcsicmp(((const game_t *)a)->name, ((const game_t *)b)->name);
}

const WCHAR *verdict_text(const game_t *g) {
    static WCHAR buf[128];
    if (g->anticheat) {
        _snwprintf(buf, 127, T("skipped: anti-cheat (%hs)", "пропущена: античит (%hs)"), g->anticheat);
        return buf;
    }
    if (!g->exe[0])  return T("no game .exe found", "не найден игровой .exe");
    if (g->only_x86) return T("32-bit game, the DLLs are 64-bit only", "32-битная игра, а наши DLL только 64-битные");
    switch (g->result.verdict) {
    case GD_NATIVE: return g->result.tested ? T("native PlayStation pad support, tested", "своя поддержка геймпадов PlayStation, проверено")
                                            : T("native PlayStation pad support (libScePad)", "своя поддержка геймпадов PlayStation (libScePad)");
    case GD_MAYBE:  return g->facts.hid_only_in_sdl
                         ? T("reads pads through SDL, may work over Bluetooth without us", "читает геймпады через SDL, по Bluetooth может работать и без нас")
                         : T("reads HID pads itself, worth trying", "сама читает HID-геймпады, стоит попробовать");
    case GD_BRIDGE: return g->result.tested ? T("XInput bridge, tested", "XInput-мост, проверено")
                                            : T("XInput only, will use the bridge", "только XInput, нужен мост");
    case GD_NO_PAD: return T("no controller code found", "не нашёл кода для геймпада");
    case GD_NO_SLOT: return T("loads none of our DLLs, or their names are taken", "не загружает ни одну из наших DLL или их имена заняты");
    }
    return L"";
}

static const WCHAR *store_name(const game_t *g) { return g->store ? g->store : T("added by hand", "добавлена вручную"); }

static void print_games(void) {
    int shown = 0, rest = 0;
    out(L"\n");
    for (int i = 0; i < g_game_count; i++) {
        const game_t *g = &g_games[i];
        int px = g->dir[0] ? installed_proxy(g->dir) : -1;
        if (!can_install(g) && px < 0) { rest++; continue; }
        out(L"%3d. %ls [%ls]\n", i + 1, g->name, store_name(g));
        if (g->result.count) out(L"     %hs.dll%ls - %ls\n", gd_proxy_names[g->result.order[0]],
                                 g->result.bridge ? L" + XInputBridge=1" : L"", verdict_text(g));
        else out(L"     %ls\n", verdict_text(g));
        if (px >= 0) out(T("     installed: %hs.dll\n", "     установлена: %hs.dll\n"), gd_proxy_names[px]);
        shown++;
    }
    if (!shown) out(T("No suitable games found.\n", "Подходящих игр не нашлось.\n"));
    if (rest) {
        out(T("\nNot suitable:\n", "\nНе подходят:\n"));
        for (int i = 0; i < g_game_count; i++) {
            const game_t *g = &g_games[i];
            if (can_install(g) || (g->dir[0] && installed_proxy(g->dir) >= 0)) continue;
            out(L"%3d. %ls [%ls] - %ls\n", i + 1, g->name, store_name(g), verdict_text(g));
        }
    }
}

static map_t     g_our_maps[PX_COUNT];
static pe_file_t g_our_pe[PX_COUNT];

static int load_our_proxies(void) {
    WCHAR path[PATH_CCH];
    int found = 0;
    for (int pass = 0; pass < 2 && !found; pass++) {
        if (pass) join(g_source_dir, g_self_dir, L"dist\\");
        else wcscpy(g_source_dir, g_self_dir);
        for (int p = 0; p < PX_COUNT; p++) {
            proxy_path(path, g_source_dir, p);
            if (!is_file(path) || !is_our_dll(path) || !map_file(path, &g_our_maps[p])) continue;
            if (pe_open(&g_our_pe[p], g_our_maps[p].data, g_our_maps[p].size)) found++;
            else { unmap_file(&g_our_maps[p]); memset(&g_our_pe[p], 0, sizeof(g_our_pe[p])); }
        }
    }
    return found;
}

/* A path like Game\\Proj\\Binaries\\Win64 is only the bottom of a game: climb to Proj, so that the scan sees
 * all of it. The anti-cheat often sits one level higher still, next to Proj. */
static const char *climb_to_game(WCHAR *root) {
    static const WCHAR *const inner[] = { L"Win64", L"WinGDK", L"Binaries", L"x64", L"x86_64", L"bin", L"bin64" };
    bool climbed = false;
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < sizeof(inner) / sizeof(inner[0]) && !again; i++)
            again = wcslen(root) > 3 && _wcsicmp(base_name(root), inner[i]) == 0;
        if (!again) break;
        climbed = true;
        dir_of(root, root);
        size_t n = wcslen(root);
        if (n > 3) root[n - 1] = 0;
    }
    if (!climbed) return NULL;

    WCHAR parent[PATH_CCH], path[PATH_CCH];
    WIN32_FIND_DATAW fd;
    const char *found = NULL;
    dir_of(root, parent);
    /* Unreal keeps libScePad in Game/Engine, so Game is the root there */
    if (wcslen(parent) > 3 && join(path, parent, L"Engine\\Binaries") && is_dir(path)) {
        wcscpy(root, parent);
        root[wcslen(root) - 1] = 0;
        return NULL;
    }
    if (!parent[0] || !join(path, parent, L"*")) return NULL;
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    do {
        char u8[MAX_PATH * 3];
        to_u8(fd.cFileName, u8, sizeof(u8));
        found = gd_anticheat_by_name(u8);
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

/* Finds the game a path belongs to or adds a new one. path is a full path to a folder or an .exe. */
static game_t *game_for_path(const WCHAR *path) {
    WCHAR root[PATH_CCH];
    bool exe = is_file(path);
    if (exe) dir_of(path, root); else wcscpy(root, path);
    for (size_t n = wcslen(root); n > 3 && root[n - 1] == L'\\'; n--) root[n - 1] = 0;

    /* Inside a known store game: keep its root, or an anti-cheat one level up would go unnoticed. */
    game_t *g = NULL;
    for (int i = 0; i < g_game_count && !g; i++) {
        size_t n = wcslen(g_games[i].root);
        if (g_games[i].store && _wcsnicmp(root, g_games[i].root, n) == 0 && (root[n] == 0 || root[n] == L'\\'))
            g = &g_games[i];
    }
    if (!g) {
        const char *outer = climb_to_game(root);
        for (int i = 0; i < g_game_count && !g; i++) if (_wcsicmp(g_games[i].root, root) == 0) g = &g_games[i];
        if (!g) g = add_game(NULL, NULL, root);
        if (g && !g->store) g->outer_anticheat = outer;
    }
    if (g && exe) wcscpy(g->chosen_exe, path);
    return g;
}

static void load_chosen(void) {
    WCHAR list[PATH_CCH], path[PATH_CCH];
    if (!join(list, g_self_dir, CHOSEN_LIST)) return;
    char *text = read_text(list, 1024 * 1024);
    if (!text) return;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        from_u8(line, path, PATH_CCH);
        if (path[0] && is_file(path)) game_for_path(path);
    }
    free(text);
}

static void remember_chosen(const WCHAR *path) {
    WCHAR list[PATH_CCH], known[PATH_CCH];
    char line[PATH_CCH * 3 + 2];
    if (!join(list, g_self_dir, CHOSEN_LIST)) return;
    char *text = read_text(list, 1024 * 1024);
    bool found = false;
    for (char *l = text ? strtok(text, "\r\n") : NULL; l && !found; l = strtok(NULL, "\r\n")) {
        from_u8(l, known, PATH_CCH);
        found = _wcsicmp(known, path) == 0;
    }
    free(text);
    if (found) return;
    HANDLE f = CreateFileW(list, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;      /* read-only folder: works, only not remembered */
    DWORD done;
    to_u8(path, line, PATH_CCH * 3);
    strcat(line, "\r\n");
    WriteFile(f, line, (DWORD)strlen(line), &done, NULL);
    CloseHandle(f);
}

game_t *add_chosen_exe(const WCHAR *path) {
    game_t *g = game_for_path(path);
    if (!g) return NULL;
    analyze(g, g_our_pe);
    remember_chosen(path);
    return g;
}

void scan(void) {
    g_game_count = 0;
    out(T("Looking for games (Steam, Epic, GOG)...\n", "Ищу игры (Steam, Epic, GOG)...\n"));
    find_steam();
    find_epic();
    find_gog();
    load_chosen();
    for (int i = 0; i < g_game_count; i++) {
        WCHAR line[300];
        _snwprintf(line, 299, L"[%d/%d] %ls", i + 1, g_game_count, g_games[i].name);
        line[299] = 0;
        progress(line);
        analyze(&g_games[i], g_our_pe);
    }
    progress(L"");
    qsort(g_games, (size_t)g_game_count, sizeof(game_t), by_rank);
}

static void explain_error(const WCHAR *what, const WCHAR *path) {
    DWORD e = GetLastError();
    g_access_denied = e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION || e == ERROR_USER_MAPPED_FILE;
    out(T("  Error %lu: %ls %ls\n", "  Ошибка %lu: %ls %ls\n"), e, what, path);
    if (e == ERROR_ACCESS_DENIED)
        out(T("  Run ds4bt2usb-setup as administrator, or close the game.\n",
              "  Запусти ds4bt2usb-setup от имени администратора или закрой игру.\n"));
    else if (e == ERROR_SHARING_VIOLATION || e == ERROR_USER_MAPPED_FILE)
        out(T("  Close the game first.\n", "  Сначала закрой игру.\n"));
}

/* Puts the log of the last run aside: a log found later belongs to the next run, and that of a hung game stays. */
static bool set_log_aside(const WCHAR *dir) {
    WCHAR log[PATH_CCH], prev[PATH_CCH];
    if (!join(log, dir, LOG_NAME) || !join(prev, dir, PREV_NAME)) return false;
    return MoveFileExW(log, prev, MOVEFILE_REPLACE_EXISTING) || GetLastError() == ERROR_FILE_NOT_FOUND;
}

/* Removes only DLLs that carry our marker. */
static bool remove_our_dlls(const WCHAR *dir, int *removed) {
    bool ok = true;
    for (int p = 0; p < PX_COUNT; p++) {
        WCHAR path[PATH_CCH];
        proxy_path(path, dir, p);
        if (!is_file(path) || !is_our_dll(path)) continue;
        if (DeleteFileW(path)) { if (removed) (*removed)++; }
        else { explain_error(T("cannot delete", "не удалось удалить"), path); ok = false; }
    }
    return ok;
}

/* ---- Stick correction ---- */
static stick_settings_t g_sticks;
static bool g_sticks_saved;            /* the user has saved settings at least once */

const stick_settings_t *sticks_settings(void) { return &g_sticks; }

void sticks_from_analysis(stick_settings_t *st, const stick_analysis_t *a) {
    st->on = true;
    st->cfg = a->cfg;
}

static int ini_int(const WCHAR *ini, const WCHAR *key, int def) {
    return (int)GetPrivateProfileIntW(L"ds4bt2usb", key, def, ini);
}

static void read_sticks(const WCHAR *ini, stick_settings_t *st) {
    stick_filter_cfg_t *c = &st->cfg;
    stick_filter_defaults(c);
    st->on = ini_int(ini, L"StickFix", 0) != 0;
    c->spike_hold_ms   = ini_int(ini, L"StickSpikeHoldMs", c->spike_hold_ms);
    c->spike_enable    = c->spike_hold_ms > 0;
    c->noise_window_ms = ini_int(ini, L"StickNoiseWindowMs", c->noise_window_ms);
    c->noise_enable    = c->noise_window_ms > 0;
    c->noise_smooth_ms = ini_int(ini, L"StickNoiseSmoothMs", c->noise_smooth_ms);
    c->center_auto     = ini_int(ini, L"StickCenterAuto", c->center_auto);
    c->center[0] = (float)ini_int(ini, L"StickCenterLX", 128);
    c->center[1] = (float)ini_int(ini, L"StickCenterLY", 128);
    c->center[2] = (float)ini_int(ini, L"StickCenterRX", 128);
    c->center[3] = (float)ini_int(ini, L"StickCenterRY", 128);
    c->deadzone        = ini_int(ini, L"StickDeadzone", c->deadzone);
}

static void sticks_load(void) {
    WCHAR ini[PATH_CCH];
    stick_filter_defaults(&g_sticks.cfg);
    g_sticks.on = false;
    if (!join(ini, g_self_dir, STICK_NAME) || !is_file(ini)) return;
    g_sticks_saved = true;
    read_sticks(ini, &g_sticks);
}

bool sticks_of_game(int game, stick_settings_t *st) {
    WCHAR ini[PATH_CCH];
    if (game < 0 || game >= g_game_count || !join(ini, g_games[game].dir, INI_NAME)) return false;
    if (ini_int(ini, L"StickFix", -1) < 0) return false;
    read_sticks(ini, st);
    return true;
}

static bool write_sticks(const stick_settings_t *st, const WCHAR *ini) {
    const stick_filter_cfg_t *c = &st->cfg;
    const struct { const WCHAR *key; int v; } keys[] = {
        { L"StickFix", st->on }, { L"StickSpikeHoldMs", c->spike_enable ? c->spike_hold_ms : 0 },
        { L"StickNoiseWindowMs", c->noise_enable ? c->noise_window_ms : 0 }, { L"StickNoiseSmoothMs", c->noise_smooth_ms },
        { L"StickCenterAuto", c->center_auto }, { L"StickCenterLX", (int)(c->center[0] + 0.5f) },
        { L"StickCenterLY", (int)(c->center[1] + 0.5f) }, { L"StickCenterRX", (int)(c->center[2] + 0.5f) },
        { L"StickCenterRY", (int)(c->center[3] + 0.5f) }, { L"StickDeadzone", c->deadzone },
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); i++) {
        WCHAR v[16];
        _snwprintf(v, 16, L"%d", keys[i].v);
        if (!WritePrivateProfileStringW(L"ds4bt2usb", keys[i].key, v, ini)) return false;
    }
    return true;
}

bool sticks_save(const stick_settings_t *st) {
    WCHAR ini[PATH_CCH];
    if (!join(ini, g_self_dir, STICK_NAME) || !write_sticks(st, ini)) return false;
    g_sticks = *st;
    g_sticks_saved = true;
    return true;
}

/* The DLL in the game folder is from a version that cannot correct the sticks yet. */
static bool lacks_sticks(const game_t *g, int px) {
    WCHAR dll[PATH_CCH];
    proxy_path(dll, g->dir, px);
    return !dll_contains(dll, STICK_MARKER);
}

int sticks_list_games(bool on, int only, WCHAR *buf, size_t cch, int *updates) {
    *updates = 0;
    int count = 0;
    size_t used = 0;
    buf[0] = 0;
    for (int i = 0; i < g_game_count; i++) {
        const game_t *g = &g_games[i];
        int px = g->dir[0] ? installed_proxy(g->dir) : -1;
        if (px < 0 || (only >= 0 && i != only)) continue;
        count++;
        bool update = on && lacks_sticks(g, px);
        if (update) ++*updates;
        int n = used + 2 >= cch ? -1 : _snwprintf(buf + used, cch - used - 1, L"%ls%ls\n", g->name,
                           update ? T(" (the DLL will be updated)", " (DLL обновится)") : L"");
        if (n < 0) { buf[used] = 0; used = cch; continue; }    /* list full: keep counting */
        used += (size_t)n;
        buf[used] = 0;
    }
    return count;
}

int sticks_apply(const stick_settings_t *st, int only) {
    int failed = 0;
    g_access_denied = false;
    bool denied = false;
    for (int i = 0; i < g_game_count; i++) {
        const game_t *g = &g_games[i];
        WCHAR ini[PATH_CCH];
        int px = g->dir[0] ? installed_proxy(g->dir) : -1;
        if (px < 0 || (only >= 0 && i != only)) continue;
        join(ini, g->dir, INI_NAME);
        bool ok = true;
        if (st->on && lacks_sticks(g, px)) ok = install(g, px, ini_int(ini, L"XInputBridge", 0) != 0);
        if (ok && !write_sticks(st, ini)) {
            explain_error(T("cannot write", "не удалось записать"), ini);
            ok = false;
        }
        denied |= g_access_denied;
        if (!ok) { failed++; continue; }
        out(st->on ? T("%ls: stick correction on.\n", "%ls: коррекция стиков включена.\n")
                        : T("%ls: stick correction off.\n", "%ls: коррекция стиков выключена.\n"), g->name);
    }
    g_access_denied = denied;
    return failed;
}

/* The report of the last test: next to the DLL of the game, for -1 next to this program. */
bool sticks_report_path(int game, WCHAR html[PATH_CCH]) {
    return join(html, game >= 0 && game < g_game_count ? g_games[game].dir : g_self_dir, REPORT_NAME);
}

static bool tune_from_file(const WCHAR *path) {
    stick_samples_t s = { 0 };
    stick_analysis_t a;
    FILE *f = _wfopen(path, L"rb");
    if (f) { stick_csv_read(f, &s); fclose(f); }
    bool ok = s.n > 1 && stick_analyze(&a, s.v, s.n);
    if (ok) {
        stick_settings_t st;
        sticks_from_analysis(&st, &a);
        ok = sticks_save(&st);
        stick_analysis_free(&a);
    }
    free(s.v);
    if (!ok) out(T("Could not use the recording: %ls\n", "Не удалось использовать запись: %ls\n"), path);
    return ok;
}

static int sticks_command(const WCHAR *arg, const WCHAR *extra) {
    if (!_wcsicmp(arg, L"test")) { sticks_window(NULL, -1); return 0; }
    stick_settings_t st = g_sticks;
    if (!_wcsicmp(arg, L"on") || !_wcsicmp(arg, L"off")) {
        st.on = !_wcsicmp(arg, L"on");
        if (!sticks_save(&st)) {
            out(T("Could not save the settings.\n", "Не удалось сохранить настройки.\n"));
            return 1;
        }
        if (sticks_apply(&g_sticks, -1)) return 1;
    } else if (!_wcsicmp(arg, L"tune")) {
        if (!*extra || !tune_from_file(extra)) return 1;
        if (sticks_apply(&g_sticks, -1)) return 1;
    } else if (*arg) {
        help();
        return 2;
    }
    const stick_filter_cfg_t *c = &g_sticks.cfg;
    out(g_sticks.on ? T("Stick correction is on.\n", "Коррекция стиков включена.\n")
                    : T("Stick correction is off.\n", "Коррекция стиков выключена.\n"));
    out(T("  smoothing %d / %d ms, jump hold %d ms, deadzone %d, center L %.0f/%.0f R %.0f/%.0f\n",
          "  сглаживание %d / %d мс, удержание скачка %d мс, мёртвая зона %d, центр L %.0f/%.0f R %.0f/%.0f\n"),
        c->noise_enable ? c->noise_window_ms : 0, c->noise_smooth_ms, c->spike_enable ? c->spike_hold_ms : 0, c->deadzone,
        c->center[0], c->center[1], c->center[2], c->center[3]);
    if (!g_sticks_saved)
        out(T("  Default settings. Pick them for your pad: sticks test\n", "  Настройки по умолчанию. Подобрать под свой геймпад: sticks test\n"));
    return 0;
}

bool install(const game_t *g, int px, bool bridge) {
    WCHAR src[PATH_CCH], dst[PATH_CCH], ini[PATH_CCH];
    g_access_denied = false;
    out(L"%ls: %hs.dll%ls\n", g->name, gd_proxy_names[px], bridge ? L" + XInputBridge=1" : L"");
    proxy_path(src, g_source_dir, px);
    proxy_path(dst, g->dir, px);
    join(ini, g->dir, INI_NAME);
    if (!is_file(src)) {
        out(T("  %ls is missing, keep ds4bt2usb-setup.exe next to the DLLs.\n",
              "  Нет файла %ls: ds4bt2usb-setup.exe должен лежать рядом с DLL.\n"), src);
        return false;
    }
    if (is_file(dst) && !is_our_dll(dst)) {
        out(T("  %ls belongs to the game or another mod, not touching it.\n",
              "  %ls принадлежит игре или другому моду, не трогаю.\n"), dst);
        return false;
    }
    if (!remove_our_dlls(g->dir, NULL)) return false;
    WCHAR ini_src[PATH_CCH];
    join(ini_src, g_source_dir, INI_NAME);
    /* An existing INI keeps its stick settings: they may have been edited by hand. */
    bool need_sticks = !is_file(ini) || ini_int(ini, L"StickFix", -1) < 0;
    if (!is_file(ini) && is_file(ini_src) && !CopyFileW(ini_src, ini, TRUE)) {
        explain_error(T("cannot create", "не удалось создать"), ini);
        return false;
    }
    if (need_sticks && g_sticks_saved && !write_sticks(&g_sticks, ini)) {
        explain_error(T("cannot write", "не удалось записать"), ini);
        return false;
    }
    if (!WritePrivateProfileStringW(L"ds4bt2usb", L"XInputBridge", bridge ? L"1" : L"0", ini)) {
        explain_error(T("cannot write", "не удалось записать"), ini);
        return false;
    }
    set_log_aside(g->dir);
    if (!CopyFileW(src, dst, TRUE)) {    /* TRUE: never overwrite */
        explain_error(T("cannot copy to", "не удалось скопировать в"), dst);
        return false;
    }
    out(T("  installed into %ls\n", "  установлена в %ls\n"), g->dir);
    return true;
}

void uninstall(const game_t *g) {
    static const WCHAR *const extra[] = { INI_NAME, LOG_NAME, PREV_NAME, REPORT_NAME };
    int removed = 0;
    g_access_denied = false;
    bool ok = remove_our_dlls(g->dir, &removed);
    if (!ok) return;
    if (!removed) { out(T("%ls: nothing to remove.\n", "%ls: удалять нечего.\n"), g->name); return; }
    for (int i = 0; i < 4; i++) {
        WCHAR path[PATH_CCH];
        if (join(path, g->dir, extra[i])) DeleteFileW(path);
    }
    out(T("%ls: removed.\n", "%ls: удалено.\n"), g->name);
}

typedef enum { LOG_NONE, LOG_ATTACHED, LOG_PAD, LOG_INPUT } log_state_t;

static log_state_t read_log(const game_t *g, bool *busy, bool *wired) {
    WCHAR path[PATH_CCH];
    *busy = *wired = false;
    join(path, g->dir, LOG_NAME);
    char *t = read_text(path, 8 * 1024 * 1024);
    if (!t) return LOG_NONE;
    log_state_t s = strstr(t, "proxy attached") ? LOG_ATTACHED : LOG_NONE;
    if (s) {
        if (strstr(t, "TRACKED ") || strstr(t, "Bridge: opened pad")) s = LOG_PAD;
        if (strstr(t, "First RX report translated") || strstr(t, "Bridge: receiving input report")) s = LOG_INPUT;
        *busy = strstr(t, "found but cannot be opened") != NULL;
        *wired = strstr(t, "Ignoring non-BT Sony handle") != NULL;
    }
    free(t);
    return s;
}

/* Goes round the list, so that every DLL can be reached again. */
int next_candidate(const game_t *g, int current) {
    int n = g->result.count, i = 0;
    while (i < n && g->result.order[i] != current) i++;
    if (i == n) return n ? g->result.order[0] : -1;
    return n > 1 ? g->result.order[(i + 1) % n] : -1;
}

static bool is_xinput_proxy(int px) { return px == PX_XINPUT1_4 || px == PX_XINPUT1_3; }

bool uses_xinput(const game_t *g) { return g->facts.xinput || g->facts.xinput910; }

/* Every DLL can carry the bridge, so the installed one stays when it can. */
int bridge_candidate(const game_t *g) {
    int px = g->dir[0] ? installed_proxy(g->dir) : -1;
    if (px >= 0 && !g->facts.blocked[px]) return px;
    px = -1;
    for (int p = PX_XINPUT1_4; p <= PX_XINPUT1_3; p++)
        if (!g->facts.blocked[p] && g->facts.evidence[p] && (px < 0 || g->facts.evidence[p] > g->facts.evidence[px])) px = p;
    return px >= 0 ? px : g->result.count ? g->result.order[0] : -1;
}

int standard_candidate(const game_t *g) {
    int px = installed_proxy(g->dir);
    if (px >= 0 && !is_xinput_proxy(px)) return px;
    for (int i = 0; i < g->result.count; i++)
        if (!is_xinput_proxy(g->result.order[i])) return g->result.order[i];
    return g->result.count ? g->result.order[0] : installed_proxy(g->dir);
}

static bool game_option(const game_t *g, const WCHAR *key) {
    WCHAR ini[PATH_CCH];
    return g->dir[0] && join(ini, g->dir, INI_NAME) && ini_int(ini, key, 0) != 0;
}

bool bridge_active(const game_t *g) {
    int px = g->dir[0] ? installed_proxy(g->dir) : -1;
    WCHAR dll[PATH_CCH];
    if (px < 0 || !game_option(g, L"XInputBridge")) return false;
    proxy_path(dll, g->dir, px);
    return dll_contains(dll, BRIDGE_MARKER);
}

static bool knows_mask(const game_t *g, int px) {
    WCHAR dll[PATH_CCH];
    proxy_path(dll, g->dir, px);
    return dll_contains(dll, MASK_MARKER);
}

bool mask_active(const game_t *g) {
    int px = g->dir[0] ? installed_proxy(g->dir) : -1;
    return px >= 0 && game_option(g, MASK_KEY) && knows_mask(g, px);
}

bool set_mask(const game_t *g, bool on) {
    WCHAR ini[PATH_CCH];
    int px = g->dir[0] ? installed_proxy(g->dir) : -1;
    g_access_denied = false;
    if (px < 0) {
        out(T("%ls: install our DLL first.\n", "%ls: сначала установи нашу DLL.\n"), g->name);
        return false;
    }
    if (on && !knows_mask(g, px) && !install(g, px, game_option(g, L"XInputBridge"))) return false;   /* an older DLL */
    join(ini, g->dir, INI_NAME);
    if (!WritePrivateProfileStringW(L"ds4bt2usb", MASK_KEY, on ? L"1" : L"0", ini)) {
        explain_error(T("cannot write", "не удалось записать"), ini);
        return false;
    }
    out(on ? T("%ls: a Bluetooth DualSense is now shown as a DualShock 4. Restart the game.\n",
               "%ls: DualSense по Bluetooth теперь виден игре как DualShock 4. Перезапусти игру.\n")
           : T("%ls: the DualSense is shown as itself again. Restart the game.\n",
               "%ls: DualSense снова виден игре как есть. Перезапусти игру.\n"), g->name);
    return true;
}

const WCHAR *state_text(const game_t *g) {
    static WCHAR buf[160];
    int px = g->dir[0] ? installed_proxy(g->dir) : -1;
    if (px < 0) return verdict_text(g);
    bool busy, wired;
    log_state_t s = read_log(g, &busy, &wired);
    _snwprintf(buf, 127, T("%hs.dll installed: %ls", "установлена %hs.dll: %ls"), gd_proxy_names[px],
               s == LOG_INPUT    ? T("works", "работает")
             : s == LOG_PAD      ? T("pad opened, no input yet", "геймпад открыт, ввода ещё не было")
             : s == LOG_ATTACHED ? T("loaded, pad not opened", "загрузилась, геймпад не открыт")
                                 : T("not checked", "не проверена"));
    const WCHAR *extras[3];
    int n = 0;
    if (bridge_active(g)) extras[n++] = T("bridge", "мост");
    if (game_option(g, L"StickFix") && !lacks_sticks(g, px)) extras[n++] = T("sticks", "стики");
    if (mask_active(g)) extras[n++] = L"DualShock 4";
    for (int i = 0; i < n; i++) {
        wcscat(buf, i ? L", " : L" (");
        wcscat(buf, extras[i]);
    }
    if (n) wcscat(buf, L")");
    return buf;
}

static void print_status(const game_t *g) {
    int px = g->dir[0] ? installed_proxy(g->dir) : -1;
    if (px < 0) { out(T("%ls: not installed.\n", "%ls: не установлена.\n"), g->name); return; }
    bool busy, wired;
    log_state_t s = read_log(g, &busy, &wired);
    out(L"%ls (%hs.dll): ", g->name, gd_proxy_names[px]);
    if (s == LOG_INPUT) {
        out(T("works, input from the pad reaches the game.\n", "работает, ввод с геймпада доходит до игры.\n"));
    } else if (s == LOG_PAD) {
        out(T("the pad was opened, but no input came from it. Press a button on the pad and check again.\n",
              "геймпад открыт, но ввода с него не было. Нажми кнопку на геймпаде и проверь ещё раз.\n"));
    } else if (s == LOG_ATTACHED) {
        out(T("the DLL loaded, but the game did not open the pad.\n", "DLL загрузилась, но игра не открыла геймпад.\n"));
        if (busy)  out(T("  Another program holds the pad: close DS4Windows or Steam Input.\n",
                         "  Геймпад занят другой программой: закрой DS4Windows или отключи Steam Input.\n"));
        else if (wired) out(T("  The pad is connected by cable, the proxy is not needed for that.\n",
                              "  Геймпад подключён кабелем, прокси для этого не нужен.\n"));
        else {
            out(T("  Check that the pad is connected over Bluetooth and DS4Windows / Steam Input are off.\n",
                  "  Проверь, что геймпад подключён по Bluetooth, а DS4Windows и Steam Input выключены.\n"));
            if (uses_xinput(g) && !bridge_active(g))
                out(gui_active() ? T("  If they are, press \"XInput bridge\".\n", "  Если всё так, нажми «XInput-мост».\n")
                                 : T("  If they are, try the XInput bridge: bridge <game>\n",
                                     "  Если всё так, попробуй XInput-мост: bridge <игра>\n"));
        }
    } else {
        out(T("no log: the game was not started yet or did not load the DLL.\n",
              "лога нет: игра ещё не запускалась или не загрузила DLL.\n"));
        if (next_candidate(g, px) >= 0)
            out(gui_active() ? T("  If it was started, press \"Another DLL\".\n", "  Если запускалась, нажми «Другая DLL».\n")
                             : T("  If it was started, try the next DLL: next <game>\n",
                                 "  Если запускалась, попробуй следующую DLL: next <игра>\n"));
    }
}

/* Starts the game and watches the log until input shows up. */
void test_game(const game_t *g) {
    if (installed_proxy(g->dir) < 0) { print_status(g); return; }
    WCHAR log[PATH_CCH], url[64];
    join(log, g->dir, LOG_NAME);
    if (!set_log_aside(g->dir)) {
        explain_error(T("cannot delete", "не удалось удалить"), log);
        return;
    }
    _snwprintf(url, 64, L"steam://rungameid/%lu", g->steam_appid);
    HINSTANCE r = ShellExecuteW(NULL, L"open", g->steam_appid ? url : g->exe, NULL,
                                g->steam_appid ? NULL : g->dir, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        out(T("Cannot start the game, start it yourself.\n", "Не удалось запустить игру, запусти её сам.\n"));
    }
    out(T("Waiting for the game, up to 2 minutes. Press buttons on the pad...\n",
          "Жду игру, до 2 минут. Понажимай кнопки на геймпаде...\n"));
    bool busy, wired;
    for (int i = 0; i < 120 && !g_stop_test && read_log(g, &busy, &wired) != LOG_INPUT; i++) Sleep(1000);
    print_status(g);
}

/* A number from the list, part of a name, a game folder or an .exe. */
static game_t *select_game(const WCHAR *sel) {
    WCHAR *end;
    long n = wcstol(sel, &end, 10);
    if (*sel && !*end) {
        if (n >= 1 && n <= g_game_count) return &g_games[n - 1];
        out(T("No game with number %ls.\n", "Нет игры с номером %ls.\n"), sel);
        return NULL;
    }
    if (wcschr(sel, L'\\') || wcschr(sel, L'/')) {
        WCHAR full[PATH_CCH];
        DWORD len = GetFullPathNameW(sel, PATH_CCH, full, NULL);
        if (!len || len >= PATH_CCH || (!is_file(full) && !is_dir(full))) {
            out(T("Not found: %ls\n", "Не найдено: %ls\n"), sel);
            return NULL;
        }
        if (is_file(full)) return add_chosen_exe(full);
        game_t *g = game_for_path(full);
        if (g) analyze(g, g_our_pe);
        return g;
    }
    game_t *hit = NULL;
    int hits = 0;
    WCHAR want[256], have[256];
    wcsncpy(want, sel, 255); want[255] = 0;
    CharLowerW(want);
    for (int i = 0; i < g_game_count; i++) {
        wcscpy(have, g_games[i].name);
        CharLowerW(have);
        if (!wcscmp(have, want)) return &g_games[i];
        if (wcsstr(have, want)) { hit = &g_games[i]; hits++; }
    }
    if (hits == 1) return hit;
    out(hits ? T("Several games match \"%ls\", use the number.\n", "Под «%ls» подходит несколько игр, укажи номер.\n")
             : T("No game matches \"%ls\".\n", "Нет игры «%ls».\n"), sel);
    return NULL;
}

static void help(void) {
    out(T("\nds4bt2usb-setup without arguments opens the window.\n"
          "Commands (<game> = number, part of the name, folder or .exe):\n"
          "  <number>          install the suggested DLL\n"
          "  install <game> [dll]   same, or a specific DLL, e.g. install 3 version\n"
          "  test <game>       start the game and check that the pad works\n"
          "  status            show how the installed DLLs are doing\n"
          "  next <game>       replace the DLL with the next suitable one\n"
          "  bridge <game> [off]    switch to the XInput bridge or back to the usual DLL\n"
          "  ds4 <game> [off]  show a DualSense to the game as a DualShock 4\n"
          "  uninstall <game>  remove our files\n"
          "  install-all       install into every game with native PlayStation pad support\n"
          "  scan              list the games\n"
          "  sticks            show the stick correction settings\n"
          "  sticks test       check the pad and pick the settings\n"
          "  sticks on | off   turn the correction on or off in all games with our DLL\n"
          "  sticks tune <csv> pick the settings from a stick_recorder recording\n",
          "\nds4bt2usb-setup без аргументов открывает окно.\n"
          "Команды (<игра> = номер, часть названия, папка или .exe):\n"
          "  <номер>           установить предложенную DLL\n"
          "  install <игра> [dll]   то же или конкретная DLL, например: install 3 version\n"
          "  test <игра>       запустить игру и проверить, работает ли геймпад\n"
          "  status            показать, как дела у установленных DLL\n"
          "  next <игра>       заменить DLL на следующую подходящую\n"
          "  bridge <игра> [off]    включить XInput-мост или вернуть обычную DLL\n"
          "  ds4 <игра> [off]  показывать DualSense игре как DualShock 4\n"
          "  uninstall <игра>  удалить наши файлы\n"
          "  install-all       установить во все игры со своей поддержкой геймпадов PlayStation\n"
          "  scan              показать список игр\n"
          "  sticks            показать настройки коррекции стиков\n"
          "  sticks test       проверить геймпад и подобрать настройки\n"
          "  sticks on | off   включить или выключить коррекцию во всех играх с нашей DLL\n"
          "  sticks tune <csv> подобрать настройки по записи stick_recorder\n"));
}

/* Returns the process exit code: 0 = done. */
static int run_command(const WCHAR *verb, const WCHAR *arg, const WCHAR *extra) {
    if (!_wcsicmp(verb, L"help")) { help(); return 0; }
    if (!_wcsicmp(verb, L"scan")) { print_games(); return 0; }
    if (!_wcsicmp(verb, L"sticks")) return sticks_command(arg, extra);
    if (!_wcsicmp(verb, L"status") && !*arg) {
        int n = 0;
        for (int i = 0; i < g_game_count; i++)
            if (g_games[i].dir[0] && installed_proxy(g_games[i].dir) >= 0) { print_status(&g_games[i]); n++; }
        if (!n) out(T("Nothing is installed.\n", "Пока ничего не установлено.\n"));
        return 0;
    }
    if (!_wcsicmp(verb, L"install-all")) {
        int failed = 0, done = 0;
        for (int i = 0; i < g_game_count; i++) {
            const game_t *g = &g_games[i];
            if (!can_install(g) || g->result.verdict != GD_NATIVE || installed_proxy(g->dir) >= 0) continue;
            if (install(g, g->result.order[0], false)) done++; else failed++;
        }
        out(T("Installed: %d, failed: %d\n", "Установлено: %d, не удалось: %d\n"), done, failed);
        return failed ? 1 : 0;
    }
    WCHAR *end;
    wcstol(verb, &end, 10);
    if (*verb && !*end) { extra = arg; arg = verb; verb = L"install"; }

    static const WCHAR *const verbs[] = { L"install", L"test", L"status", L"next", L"bridge", L"uninstall", L"ds4" };
    bool known = false;
    for (int i = 0; i < 7; i++) if (!_wcsicmp(verb, verbs[i])) known = true;
    if (!known || !*arg) { help(); return 2; }

    game_t *g = select_game(arg);
    if (!g) return 1;
    if (!_wcsicmp(verb, L"uninstall")) { if (g->dir[0]) uninstall(g); return 0; }
    if (!_wcsicmp(verb, L"status"))    { print_status(g); return 0; }
    if (is_refused(g)) {
        out(L"%ls: %ls\n", g->name, verdict_text(g));
        return 1;
    }
    if (!_wcsicmp(verb, L"test")) { test_game(g); return 0; }
    bool off = !_wcsicmp(extra, L"off");
    if (!_wcsicmp(verb, L"ds4")) return set_mask(g, !off) ? 0 : 1;

    int px = -1;
    bool bridge = g->result.bridge;
    if (!_wcsicmp(verb, L"install") && *extra) {
        char dll[64];
        to_u8(extra, dll, sizeof(dll));
        px = gd_proxy_index(dll);
        if (px < 0) { out(T("Unknown DLL: %ls\n", "Неизвестная DLL: %ls\n"), extra); return 1; }
        if (g->facts.blocked[px]) {
            out(T("%hs.dll cannot be used here: the game has its own one, or needs functions ours lacks.\n",
                  "%hs.dll сюда не подходит: у игры есть своя или ей нужны функции, которых нет в нашей.\n"), gd_proxy_names[px]);
            return 1;
        }
    } else if (!_wcsicmp(verb, L"bridge") && off) {
        if (!bridge_active(g)) { out(T("%ls: the bridge is not on.\n", "%ls: мост не включён.\n"), g->name); return 1; }
        bridge = false;
        px = standard_candidate(g);
    } else if (!_wcsicmp(verb, L"bridge")) {
        bridge = true;
        px = bridge_candidate(g);
        if (px < 0) {
            out(L"%ls: %ls.\n", g->name, T("loads none of our DLLs, there is nowhere to put the bridge",
                                           "не загружает ни одну из наших DLL, мост поставить некуда"));
            return 1;
        }
        if (!uses_xinput(g)) out(T("  Warning: no XInput found in the game files, the bridge may not help.\n",
                                   "  Внимание: XInput в файлах игры не найден, мост может не помочь.\n"));
    } else if (!_wcsicmp(verb, L"next")) {
        px = next_candidate(g, installed_proxy(g->dir));
        if (installed_proxy(g->dir) >= 0) bridge = bridge_active(g);
        if (px < 0) { out(T("%ls: no more suitable DLLs.\n", "%ls: других подходящих DLL нет.\n"), g->name); return 1; }
    } else {
        if (!g->result.count) { out(L"%ls: %ls\n", g->name, verdict_text(g)); return 1; }
        if (!can_install(g)) out(T("  Warning: %ls\n", "  Внимание: %ls\n"), verdict_text(g));
        px = g->result.order[0];
    }
    if (!install(g, px, bridge)) return 1;
    out(T("  Check it with: test <game>\n", "  Проверить: test <игра>\n"));
    return 0;
}

int main(void) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    WCHAR lang[8];
    if (GetEnvironmentVariableW(L"DS4BT2USB_LANG", lang, 8)) g_russian = !_wcsicmp(lang, L"ru");
    else g_russian = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);

    if (argc > 1 && (!_wcsicmp(argv[1], L"help") || !_wcsicmp(argv[1], L"--help") || !_wcsicmp(argv[1], L"/?"))) {
        help();
        return 0;
    }
    DWORD n = GetModuleFileNameW(NULL, g_self_dir, PATH_CCH);
    if (!n || n >= PATH_CCH) return 1;
    dir_of(g_self_dir, g_self_dir);
    int proxies = load_our_proxies();
    sticks_load();
    if (argc < 2) return gui_main(proxies > 0);
    if (!proxies)
        out(T("No ds4bt2usb DLLs next to ds4bt2usb-setup.exe: unpack the whole archive into one folder.\n",
              "Рядом с ds4bt2usb-setup.exe нет DLL от ds4bt2usb: распакуй весь архив в одну папку.\n"));
    scan();
    return run_command(argv[1], argc > 2 ? argv[2] : L"", argc > 3 ? argv[3] : L"");
}
