#include "game_detect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed;
#define CHECK(x) do { if (!(x)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)

static void test_names(void) {
    CHECK(gd_proxy_index("WINMM.dll") == PX_WINMM);
    CHECK(gd_proxy_index("XINPUT1_3.dll") == PX_XINPUT1_3);
    CHECK(gd_proxy_index("version") == PX_VERSION);
    CHECK(gd_proxy_index("versions.dll") == -1);
    CHECK(gd_proxy_index("api-ms-win-core-version-l1-1-0.dll") == -1);
    CHECK(gd_anticheat_by_name("EasyAntiCheat_EOS_Setup.exe") != NULL);
    CHECK(gd_anticheat_by_name("BattlEye") != NULL);
    CHECK(gd_anticheat_by_name("Game.exe") == NULL);
    CHECK(gd_anticheat_by_steam_appid(730) != NULL);
    CHECK(gd_anticheat_by_steam_appid(237930) == NULL);
}

static void test_exe_score(void) {
    int stub = gd_exe_score("Sifu.exe", 300 << 10, true, false, true);
    int ship = gd_exe_score("Sifu\\Binaries\\Win64\\Sifu-Win64-Shipping.exe", 80 << 20, true, false, false);
    CHECK(ship > stub && stub > 0);
    CHECK(gd_exe_score("Engine\\Binaries\\Win64\\CrashReportClient.exe", 20 << 20, true, false, false) < 0);
    CHECK(gd_exe_score("UnityCrashHandler64.exe", 1 << 20, true, true, false) < 0);
    CHECK(gd_exe_score("_CommonRedist\\vcredist\\x64.exe", 20 << 20, true, false, false) < 0);
    CHECK(gd_exe_score("CrashBandicootNSaneTrilogy.exe", 60 << 20, true, false, false) > 0);
    CHECK(gd_exe_score("Observer.exe", 60 << 20, true, false, false) > 0);
    CHECK(gd_exe_score("x64\\Transistor.exe", 2 << 20, true, false, false) >
          gd_exe_score("Transistor.exe", 2 << 20, false, false, false));
}

static void test_decide(void) {
    gd_result_t r;

    gd_facts_t native = { .scepad = true, .hid = true, .xinput = true };
    native.evidence[PX_WINMM] = EV_NEIGHBOUR;
    native.evidence[PX_VERSION] = EV_STATIC;
    native.evidence[PX_XINPUT1_3] = EV_STATIC;
    gd_decide(&native, "Game.exe", &r);
    CHECK(r.verdict == GD_NATIVE && !r.bridge && r.count == 3);
    CHECK(r.order[0] == PX_VERSION && r.order[1] == PX_XINPUT1_3 && r.order[2] == PX_WINMM);

    native.blocked[PX_VERSION] = native.blocked[PX_XINPUT1_3] = native.blocked[PX_WINMM] = true;
    gd_decide(&native, "Game.exe", &r);
    CHECK(r.verdict == GD_NO_SLOT && r.count == 0);

    gd_facts_t xi = { .xinput = true };
    xi.evidence[PX_WINMM] = EV_STATIC;
    xi.evidence[PX_XINPUT1_4] = EV_STRING;
    gd_decide(&xi, "Game.exe", &r);
    CHECK(r.verdict == GD_BRIDGE && r.bridge && r.count == 2 && r.order[0] == PX_XINPUT1_4 && r.order[1] == PX_WINMM);

    /* The game's own xinput DLL is in the way: another DLL carries the bridge. */
    xi.blocked[PX_XINPUT1_4] = true;
    gd_decide(&xi, "Game.exe", &r);
    CHECK(r.verdict == GD_BRIDGE && r.count == 1 && r.order[0] == PX_WINMM);

    gd_facts_t tr = { .scepad = true };
    gd_decide(&tr, "Transistor.exe", &r);
    CHECK(r.tested && r.bridge && r.order[0] == PX_XINPUT1_4);

    gd_facts_t old = { .xinput910 = true };
    old.evidence[PX_VERSION] = EV_STATIC;
    gd_decide(&old, "Game.exe", &r);
    CHECK(r.verdict == GD_BRIDGE && r.bridge && r.count == 1 && r.order[0] == PX_VERSION);

    gd_facts_t none = { 0 };
    none.evidence[PX_VERSION] = EV_STATIC;
    gd_decide(&none, "Game.exe", &r);
    CHECK(r.verdict == GD_NO_PAD && !r.bridge && r.count == 1);
}

static void test_manifests(void) {
    const char *vdf =
        "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"D:\\\\Games\\\\Steam\"\n"
        "\t\t\"apps\"\n\t\t{\n\t\t\t\"730\"\t\t\"123\"\n\t\t}\n\t}\n}\n";
    const char *cur = vdf;
    char k[64], v[256];
    CHECK(gd_vdf_next(&cur, k, sizeof(k), v, sizeof(v)) && !strcmp(k, "path") && !strcmp(v, "D:\\Games\\Steam"));
    CHECK(gd_vdf_next(&cur, k, sizeof(k), v, sizeof(v)) && !strcmp(k, "730"));
    CHECK(!gd_vdf_next(&cur, k, sizeof(k), v, sizeof(v)));
    cur = "\"unterminated";
    CHECK(!gd_vdf_next(&cur, k, sizeof(k), v, sizeof(v)));

    const char *json = "{ \"AppName\": \"DisplayName\", \"DisplayName\": \"Caf\\u00e9 \\\"X\\\"\",\n"
                       " \"InstallLocation\": \"C:\\\\Epic\\\\Game\", \"bad\": 5 }";
    CHECK(gd_json_string(json, "DisplayName", v, sizeof(v)) && !strcmp(v, "Caf\xC3\xA9 \"X\""));
    CHECK(gd_json_string(json, "InstallLocation", v, sizeof(v)) && !strcmp(v, "C:\\Epic\\Game"));
    CHECK(!gd_json_string(json, "bad", v, sizeof(v)));
    CHECK(!gd_json_string(json, "missing", v, sizeof(v)));
}

static uint8_t *load(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *d = malloc((size_t)n);
    *size = d ? fread(d, 1, (size_t)n, f) : 0;
    fclose(f);
    return d;
}

static bool find_kernel32(void *ctx, const char *dll, const char *func, uint32_t ordinal, bool delayed) {
    (void)ordinal; (void)delayed;
    if (gd_ieq(dll, "KERNEL32.dll") && func && !strcmp(func, "VirtualProtect")) *(bool *)ctx = true;
    return true;
}

static bool ignore_import(void *ctx, const char *dll, const char *func, uint32_t ordinal, bool delayed) {
    *(size_t *)ctx += strlen(dll) + (func ? strlen(func) : 0) + ordinal + delayed;
    return true;
}

static void test_pe(const char *dist) {
    char path[1024];
    size_t size = 0;
    pe_file_t pe;
    snprintf(path, sizeof(path), "%s/xinput1_3.dll", dist);
    uint8_t *d = load(path, &size);
    CHECK(d != NULL);
    if (!d) return;
    CHECK(pe_open(&pe, d, size) && pe.is_dll && pe.runs_as_64 && !pe.system32_only);
    CHECK(pe_has_export(&pe, "XInputGetState", 0));
    CHECK(!pe_has_export(&pe, "XInputGetStat", 0));
    CHECK(pe_has_export(&pe, NULL, 100));      /* NONAME XInputGetStateEx */
    CHECK(!pe_has_export(&pe, NULL, 99));
    bool found = false;
    pe_each_import(&pe, find_kernel32, &found);
    CHECK(found);
    CHECK(gd_scan_strings(&pe) & GD_STR_HID);

    /* Broken files must not crash the parser: truncate and corrupt the headers. */
    size_t sink = 0;
    srand(1);
    for (int i = 0; i < 3000; i++) {
        size_t n = (i % 2) ? (size_t)rand() % size : size;
        uint8_t *c = malloc(n ? n : 1);
        memcpy(c, d, n);
        for (int k = 0; k < 8 && n > 0x400; k++) c[0x40 + (size_t)rand() % (0x400 - 0x40)] = (uint8_t)rand();
        if (pe_open(&pe, c, n)) {
            pe_each_import(&pe, ignore_import, &sink);
            pe_has_export(&pe, "nope", 0);
            pe_has_export(&pe, NULL, 100);
            if (i % 30 == 0) gd_scan_strings(&pe);
        }
        free(c);
    }
    free(d);
}

int main(int argc, char **argv) {
    test_names();
    test_exe_score();
    test_decide();
    test_manifests();
    test_pe(argc > 1 ? argv[1] : "dist");
    if (g_failed) { printf("%d checks failed\n", g_failed); return 1; }
    printf("All detection tests passed\n");
    return 0;
}
