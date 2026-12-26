#include "game_detect.h"
#include <string.h>

const char *const gd_proxy_names[PX_COUNT] = {
    "winmm", "version", "winhttp", "dinput8", "dsound", "xinput1_4", "xinput1_3"
};

/* ---- ASCII helpers ---- */
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static bool starts_with_i(const char *s, const char *prefix) {
    for (; *prefix; s++, prefix++) if (lower(*s) != lower(*prefix)) return false;
    return true;
}

bool gd_ieq(const char *a, const char *b) {
    return strlen(a) == strlen(b) && starts_with_i(a, b);
}

bool gd_icontains(const char *hay, const char *needle) {
    for (; *hay; hay++) if (starts_with_i(hay, needle)) return true;
    return false;
}

int gd_proxy_index(const char *dll_name) {
    for (int i = 0; i < PX_COUNT; i++) {
        size_t n = strlen(gd_proxy_names[i]);
        if (starts_with_i(dll_name, gd_proxy_names[i]) &&
            (dll_name[n] == 0 || gd_ieq(dll_name + n, ".dll"))) return i;
    }
    return -1;
}

/* ---- PE parsing: every offset comes from an untrusted file, so all reads are bounds-checked ---- */
static bool in_file(const pe_file_t *pe, uint64_t off, uint64_t len) {
    return off <= pe->size && len <= pe->size - off;
}
static uint16_t rd16(const pe_file_t *pe, uint64_t off) {
    if (!in_file(pe, off, 2)) return 0;
    return (uint16_t)(pe->data[off] | pe->data[off + 1] << 8);
}
static uint32_t rd32(const pe_file_t *pe, uint64_t off) {
    return rd16(pe, off) | (uint32_t)rd16(pe, off + 2) << 16;
}
static uint64_t rd64(const pe_file_t *pe, uint64_t off) {
    return rd32(pe, off) | (uint64_t)rd32(pe, off + 4) << 32;
}

/* RVA -> file offset, 0 if unmapped (offset 0 is the DOS header, never a valid target). */
static uint64_t rva_to_off(const pe_file_t *pe, uint32_t rva) {
    if (!rva) return 0;
    for (uint32_t i = 0; i < pe->section_count; i++) {
        uint64_t s = pe->sections_off + (uint64_t)i * 40;
        uint32_t va = rd32(pe, s + 12), raw_size = rd32(pe, s + 16), raw = rd32(pe, s + 20);
        if (rva >= va && rva - va < raw_size) {
            uint64_t off = (uint64_t)raw + (rva - va);
            return in_file(pe, off, 1) ? off : 0;
        }
    }
    return 0;
}

static const char *str_at(const pe_file_t *pe, uint64_t off) {
    if (!off || !in_file(pe, off, 1)) return NULL;
    return memchr(pe->data + off, 0, pe->size - off) ? (const char *)pe->data + off : NULL;
}

static uint32_t dir_rva(const pe_file_t *pe, uint32_t index) {
    return index < pe->dir_count ? rd32(pe, pe->dirs_off + (uint64_t)index * 8) : 0;
}

bool pe_open(pe_file_t *pe, const void *data, size_t size) {
    memset(pe, 0, sizeof(*pe));
    pe->data = (const uint8_t *)data;
    pe->size = size;
    if (rd16(pe, 0) != 0x5A4D) return false;
    uint64_t nt = rd32(pe, 0x3C);
    if (rd32(pe, nt) != 0x00004550) return false;

    uint16_t machine = rd16(pe, nt + 4);
    uint16_t opt_size = rd16(pe, nt + 20);
    uint64_t opt = nt + 24;
    uint16_t magic = rd16(pe, opt);
    if (magic != 0x10B && magic != 0x20B) return false;

    pe->pe32plus = magic == 0x20B;
    pe->is_dll = (rd16(pe, nt + 22) & 0x2000) != 0;
    pe->section_count = rd16(pe, nt + 6);
    pe->sections_off = (uint32_t)(opt + opt_size);
    pe->dir_count = rd32(pe, opt + (pe->pe32plus ? 108 : 92));
    if (pe->dir_count > 16) pe->dir_count = 16;
    pe->dirs_off = (uint32_t)(opt + (pe->pe32plus ? 112 : 96));

    pe->runs_as_64 = machine == 0x8664;
    if (machine == 0x014C) {
        /* .NET AnyCPU images are PE32 but run as 64-bit: ILONLY and neither 32BITREQUIRED nor 32BITPREFERRED */
        uint64_t cor = rva_to_off(pe, dir_rva(pe, 14));
        uint32_t flags = cor ? rd32(pe, cor + 16) : 0;
        pe->runs_as_64 = cor && (flags & 0x1) && !(flags & (0x2 | 0x20000));
    }

    uint64_t cfg = rva_to_off(pe, dir_rva(pe, 10));
    if (cfg) {
        uint32_t field = pe->pe32plus ? 0x4E : 0x36;
        if (rd32(pe, cfg) >= field + 2) {
            uint16_t load_flags = rd16(pe, cfg + field);
            /* LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS */
            pe->system32_only = load_flags && !(load_flags & (0x200 | 0x1000));
        }
    }
    return true;
}

static bool walk_thunks(const pe_file_t *pe, const char *dll, uint32_t thunk_rva, bool delayed,
                        pe_import_cb cb, void *ctx) {
    uint64_t t = rva_to_off(pe, thunk_rva);
    uint32_t step = pe->pe32plus ? 8 : 4;
    if (!t) return cb(ctx, dll, NULL, 0, delayed);
    for (uint32_t i = 0; i < 65536 && in_file(pe, t, step); i++, t += step) {
        uint64_t v = pe->pe32plus ? rd64(pe, t) : rd32(pe, t);
        if (!v) break;
        if (v >> (pe->pe32plus ? 63 : 31)) {
            if (!cb(ctx, dll, NULL, (uint32_t)(v & 0xFFFF), delayed)) return false;
        } else {
            uint64_t hint = rva_to_off(pe, (uint32_t)v);
            const char *fn = hint ? str_at(pe, hint + 2) : NULL;
            if (fn && !cb(ctx, dll, fn, 0, delayed)) return false;
        }
    }
    return true;
}

void pe_each_import(const pe_file_t *pe, pe_import_cb cb, void *ctx) {
    uint64_t d = rva_to_off(pe, dir_rva(pe, 1));
    for (uint32_t i = 0; d && i < 4096 && in_file(pe, d, 20); i++, d += 20) {
        const char *dll = str_at(pe, rva_to_off(pe, rd32(pe, d + 12)));
        if (!dll) break;
        uint32_t ilt = rd32(pe, d), iat = rd32(pe, d + 16);
        if (!walk_thunks(pe, dll, ilt ? ilt : iat, false, cb, ctx)) return;
    }
    d = rva_to_off(pe, dir_rva(pe, 13));
    for (uint32_t i = 0; d && i < 4096 && in_file(pe, d, 32); i++, d += 32) {
        if (!(rd32(pe, d) & 1)) break;       /* pre-VC7 descriptors hold VAs, x64 never has them */
        const char *dll = str_at(pe, rva_to_off(pe, rd32(pe, d + 4)));
        if (!dll) break;
        if (!walk_thunks(pe, dll, rd32(pe, d + 16), true, cb, ctx)) return;
    }
}

bool pe_has_export(const pe_file_t *pe, const char *func, uint32_t ordinal) {
    uint64_t e = rva_to_off(pe, dir_rva(pe, 0));
    if (!e) return false;
    uint32_t base = rd32(pe, e + 16), funcs = rd32(pe, e + 20), names = rd32(pe, e + 24);
    if (!func) {
        uint64_t table = rva_to_off(pe, rd32(pe, e + 28));
        return table && ordinal >= base && ordinal - base < funcs &&
               rd32(pe, table + (uint64_t)(ordinal - base) * 4) != 0;
    }
    uint64_t table = rva_to_off(pe, rd32(pe, e + 32));
    for (uint32_t i = 0; table && i < names && i < 65536; i++) {
        const char *n = str_at(pe, rva_to_off(pe, rd32(pe, table + (uint64_t)i * 4)));
        if (n && strcmp(n, func) == 0) return true;
    }
    return false;
}

/* ---- String scan ---- */
static const struct { const char *text; uint32_t flag; } k_needles[] = {   /* lower case */
    { "scepadopen",         GD_STR_SCEPAD },
    { "libscepad",          GD_STR_SCEPAD },
    { "hid.dll",            GD_STR_HID },
    { "hidd_getattributes", GD_STR_HID },
    { "xinput1_4",          GD_STR_XINPUT1_4 },
    { "xinput1_3",          GD_STR_XINPUT1_3 },
    { "xinput9_1_0",        GD_STR_XINPUT9_1_0 },
};
#define NEEDLE_COUNT (sizeof(k_needles) / sizeof(k_needles[0]))

static bool match_at(const uint8_t *p, size_t left, const char *needle, size_t step) {
    size_t n = strlen(needle);
    if (left < n * step) return false;
    for (size_t i = 0; i < n; i++) {
        if (lower((char)p[i * step]) != needle[i]) return false;
        if (step == 2 && p[i * 2 + 1] != 0) return false;
    }
    return true;
}

static bool is_word(uint8_t c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static uint32_t scan_range(const uint8_t *p, size_t len) {
    uint32_t found = 0;
    for (size_t i = 0; i < len; i++) {
        char c = lower((char)p[i]);
        if (c != 's' && c != 'l' && c != 'h' && c != 'x') continue;
        for (size_t k = 0; k < NEEDLE_COUNT; k++) {
            const char *n = k_needles[k].text;
            if (n[0] != c || (found & k_needles[k].flag)) continue;
            /* "hid.dll" must not match inside e.g. "libfoohid.dll" */
            if (match_at(p + i, len - i, n, 1) && (i == 0 || !is_word(p[i - 1]))) found |= k_needles[k].flag;
            else if (match_at(p + i, len - i, n, 2) && (i < 2 || p[i - 1] != 0 || !is_word(p[i - 2])))
                found |= k_needles[k].flag;
        }
    }
    return found;
}

uint32_t gd_scan_strings(const pe_file_t *pe) {
    uint32_t found = 0;
    for (uint32_t i = 0; i < pe->section_count; i++) {
        uint64_t s = pe->sections_off + (uint64_t)i * 40;
        uint64_t raw_size = rd32(pe, s + 16), raw = rd32(pe, s + 20);
        /* .NET keeps DllImport names in .text, native code sections only waste time */
        bool code = (rd32(pe, s + 36) & 0x20) != 0 && !dir_rva(pe, 14);
        if (code || raw >= pe->size) continue;
        if (raw_size > pe->size - raw) raw_size = pe->size - raw;
        found |= scan_range(pe->data + raw, (size_t)raw_size);
    }
    return found;
}

/* ---- Decision ---- */
/* Games checked by hand. Transistor ships libScePad but never calls it (see README). */
static const struct { const char *exe; int proxy; bool bridge; } k_tested[] = {
    { "Sifu-Win64-Shipping.exe", PX_WINMM,     false },
    { "Transistor.exe",          PX_XINPUT1_4, true  },
};

static bool is_xinput(int p) { return p == PX_XINPUT1_4 || p == PX_XINPUT1_3; }

void gd_decide(const gd_facts_t *f, const char *exe_name, gd_result_t *out) {
    memset(out, 0, sizeof(*out));
    int tested_proxy = -1;
    for (size_t i = 0; i < sizeof(k_tested) / sizeof(k_tested[0]); i++) {
        if (gd_ieq(exe_name, k_tested[i].exe) && !f->blocked[k_tested[i].proxy]) {
            tested_proxy = k_tested[i].proxy;
            out->tested = true;
            out->bridge = k_tested[i].bridge;
        }
    }

    if (out->tested)         out->verdict = out->bridge ? GD_BRIDGE : GD_NATIVE;
    else if (f->scepad)      out->verdict = GD_NATIVE;
    else if (f->hid)         out->verdict = GD_MAYBE;
    else if (f->xinput || f->xinput910) out->verdict = GD_BRIDGE;
    else                     out->verdict = GD_NO_PAD;    /* still list the DLLs: packed games hide their strings */
    out->bridge = out->verdict == GD_BRIDGE;

    if (tested_proxy >= 0) out->order[out->count++] = tested_proxy;
    /* The bridge works from every DLL, but in place of XInput itself it depends on nothing else. */
    for (int pass = out->bridge ? 0 : 1; pass < 2; pass++) {
        for (int ev = EV_STATIC; ev > EV_NONE; ev--) {
            for (int p = 0; p < PX_COUNT; p++) {
                if ((int)f->evidence[p] != ev || f->blocked[p] || p == tested_proxy) continue;
                if (out->bridge && is_xinput(p) != (pass == 0)) continue;
                out->order[out->count++] = p;
            }
        }
    }
    if (!out->count && out->verdict != GD_NO_PAD) out->verdict = GD_NO_SLOT;
}

int gd_exe_score(const char *rel, uint64_t size, bool is64, bool has_unity_player, bool is_launch_hint) {
    static const char *const helpers[] = {
        "unins", "setup", "install", "redist", "crashreport", "crashhandler", "crashpad", "crashsend",
        "crashdump", "bugreport", "launcher", "helper", "updater", "patcher", "dotnet", "prereq",
        "easyanticheat", "beservice", "touchup", "cleanup", "config", "settings", "benchmark", "dedicated",
        "-server", "_server", "win64server", "editor", "subprocess", "cefprocess", "activation", "ffmpeg",
        "7z", "start_protected_game", "diagnos", "modkit"
    };
    static const char *const helper_dirs[] = {
        "_CommonRedist", "CommonRedist", "Redist", "Engine\\Extras", "Engine\\Binaries", "DirectX", "Support\\",
        "__Installer", "MonoBleedingEdge", "Tools\\", "_Data\\"
    };
    const char *base = rel;
    int depth = 0;
    for (const char *p = rel; *p; p++) if (*p == '\\' || *p == '/') { base = p + 1; depth++; }

    char dir[1024];
    size_t dl = (size_t)(base - rel);
    if (dl >= sizeof(dir)) dl = sizeof(dir) - 1;
    memcpy(dir, rel, dl);
    dir[dl] = 0;
    for (size_t i = 0; i < sizeof(helper_dirs) / sizeof(helper_dirs[0]); i++)
        if (gd_icontains(dir, helper_dirs[i])) return -1;

    bool shipping = gd_icontains(base, "-Win64-Shipping") || gd_icontains(base, "-WinGDK-Shipping");
    if (!shipping)
        for (size_t i = 0; i < sizeof(helpers) / sizeof(helpers[0]); i++)
            if (gd_icontains(base, helpers[i])) return -1;

    int score = 0;
    for (uint64_t s = size >> 16; s; s >>= 1) score += 3;    /* 64 KB -> 3, 100 MB -> 33 */
    if (is64) score += 40;
    if (shipping) score += 60;
    if (has_unity_player) score += 40;
    if (is_launch_hint) score += 25;
    score -= depth;
    return score < 0 ? 0 : score;
}

const char *gd_anticheat_by_name(const char *n) {
    static const struct { const char *prefix, *name; } k[] = {
        { "EasyAntiCheat", "Easy Anti-Cheat" }, { "start_protected_game", "Easy Anti-Cheat" },
        { "BattlEye", "BattlEye" }, { "BEService", "BattlEye" }, { "BEClient", "BattlEye" },
        { "EAAntiCheat", "EA Javelin" }, { "vgk.sys", "Riot Vanguard" }, { "vgc.exe", "Riot Vanguard" },
        { "GameGuard", "nProtect GameGuard" }, { "GameMon", "nProtect GameGuard" },
        { "x3.xem", "XIGNCODE3" }, { "xigncode", "XIGNCODE3" },
        { "AntiCheatExpert", "Anti-Cheat Expert" }, { "ACE-Base", "Anti-Cheat Expert" },
        { "mhyprot", "mhyprot" }, { "HoYoKProtect", "HoYoKProtect" }, { "randgrid.sys", "Ricochet" },
        { "PnkBstr", "PunkBuster" }, { "pbsvc", "PunkBuster" }, { "equ8", "EQU8" },
        { "FACEIT", "FACEIT" }, { "Denuvo Anti-Cheat", "Denuvo Anti-Cheat" }, { "nep2.dll", "NetEase" },
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++) if (starts_with_i(n, k[i].prefix)) return k[i].name;
    return NULL;
}

/* VAC leaves no files in the game folder, so the popular VAC games are listed by id. */
const char *gd_anticheat_by_steam_appid(uint32_t id) {
    static const uint32_t vac[] = { 10, 20, 30, 40, 50, 60, 70, 80, 240, 300, 320, 360, 440, 500, 550, 570,
                                    730, 4000, 1422450 };
    for (size_t i = 0; i < sizeof(vac) / sizeof(vac[0]); i++) if (vac[i] == id) return "VAC";
    return NULL;
}

/* ---- Launcher manifests ---- */
/* Returns '"' for a string token, '{' / '}' for braces, 0 at the end. */
static char vdf_token(const char **cur, char *out, size_t size) {
    const char *p = *cur;
    for (;;) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        break;
    }
    char kind = *p;
    if (kind == '"') {
        size_t n = 0;
        for (p++; *p && *p != '"'; p++) {
            char c = *p;
            if (c == '\\' && p[1]) { p++; c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p; }
            if (n + 1 < size) out[n++] = c;
        }
        out[n] = 0;
        if (*p == '"') p++;
    } else if (kind) {
        p++;
    }
    *cur = p;
    return kind;
}

bool gd_vdf_next(const char **cur, char *key, size_t key_size, char *val, size_t val_size) {
    for (;;) {
        char t = vdf_token(cur, key, key_size);
        if (!t) return false;
        if (t != '"') continue;
        const char *after_key = *cur;
        t = vdf_token(cur, val, val_size);
        if (t == '"') return true;
        if (!t) return false;
        if (t != '{') *cur = after_key;
    }
}

static size_t put_utf8(char *o, uint32_t c) {
    if (c < 0x80)    { o[0] = (char)c; return 1; }
    if (c < 0x800)   { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63));
    o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
    return 4;
}

static bool hex4(const char *p, uint32_t *v) {
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c = lower(p[i]);
        if (c >= '0' && c <= '9') *v = *v * 16 + (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') *v = *v * 16 + (uint32_t)(c - 'a' + 10);
        else return false;
    }
    return true;
}

bool gd_json_string(const char *text, const char *key, char *out, size_t size) {
    size_t kl = strlen(key);
    for (const char *p = text; (p = strchr(p, '"')) != NULL; p++) {
        if (strncmp(p + 1, key, kl) != 0 || p[1 + kl] != '"') continue;
        const char *q = p + kl + 2;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
        if (*q++ != ':') continue;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
        if (*q++ != '"') continue;
        size_t n = 0;
        while (*q && *q != '"') {
            uint32_t c = (uint8_t)*q++;
            bool raw = true;
            if (c == '\\' && *q) {
                c = (uint8_t)*q++;
                if (c == 'n') c = '\n';
                else if (c == 't') c = '\t';
                else if (c == 'u' && hex4(q, &c)) {
                    uint32_t lo;
                    q += 4;
                    if (c >= 0xD800 && c < 0xDC00 && q[0] == '\\' && q[1] == 'u' && hex4(q + 2, &lo)) {
                        c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                        q += 6;
                    }
                    raw = false;
                }
            }
            if (n + 5 > size) return false;
            if (raw) out[n++] = (char)c;
            else n += put_utf8(out + n, c);
        }
        out[n] = 0;
        return true;
    }
    return false;
}
