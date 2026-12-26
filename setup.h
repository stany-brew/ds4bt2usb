#ifndef SETUP_H
#define SETUP_H

/* Shared by setup.c (search, analysis, install, command line) and setup_gui.c (window). */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "game_detect.h"
#include "stick_analysis.h"

#define PATH_CCH 1024

extern bool g_russian;
#define T(en, ru) (g_russian ? L##ru : L##en)

typedef struct {
    WCHAR name[256];
    WCHAR root[PATH_CCH];
    WCHAR hint_exe[PATH_CCH];      /* launch executable from the store manifest, relative or empty */
    WCHAR chosen_exe[PATH_CCH];    /* .exe picked by the user, full path or empty */
    DWORD steam_appid;
    const WCHAR *store;            /* NULL = added by hand */
    const char *outer_anticheat;   /* found next to the game folder rather than in it */

    WCHAR exe[PATH_CCH];           /* full path, empty if no game executable was found */
    WCHAR dir[PATH_CCH];           /* folder of exe, with trailing backslash */
    bool  only_x86;
    const char *anticheat;
    gd_facts_t  facts;
    gd_result_t result;
} game_t;

extern game_t *g_games;
extern int     g_game_count;
extern bool    g_access_denied;        /* the last operation failed for lack of rights or a file in use */
extern volatile bool g_stop_test;

void scan(void);
game_t *add_chosen_exe(const WCHAR *path);     /* analyses the game and remembers the choice */
int  installed_proxy(const WCHAR *dir);        /* PX_* or -1 */
bool install(const game_t *g, int px, bool bridge);
void uninstall(const game_t *g);
void test_game(const game_t *g);
int  next_candidate(const game_t *g, int current);
int  bridge_candidate(const game_t *g);
int  standard_candidate(const game_t *g);      /* what to go back to from the XInput bridge, or -1 */
bool bridge_active(const game_t *g);
bool uses_xinput(const game_t *g);
bool mask_active(const game_t *g);             /* a DualSense is shown to the game as a DualShock 4 */
bool set_mask(const game_t *g, bool on);
bool is_refused(const game_t *g);              /* anti-cheat, 32-bit or no .exe */
const WCHAR *verdict_text(const game_t *g);
const WCHAR *state_text(const game_t *g);      /* short: how the installed DLL is doing */

/* Stick correction. The settings belong to the pad, so they are kept once next to this program and
 * copied into the INI of every game that has our DLL. */
typedef struct {
    bool on;
    stick_filter_cfg_t cfg;
} stick_settings_t;

const stick_settings_t *sticks_settings(void);
void sticks_from_analysis(stick_settings_t *st, const stick_analysis_t *a);    /* also turns them on */
bool sticks_save(const stick_settings_t *st);
bool sticks_of_game(int game, stick_settings_t *st);   /* false: the game has no settings of its own */
/* only = index of a game, or -1 for every game with our DLL. Returns how many failed. */
int  sticks_apply(const stick_settings_t *st, int only);
/* Games sticks_apply() would change; *updates = how many of them would also get a newer DLL. */
int  sticks_list_games(bool on, int only, WCHAR *buf, size_t cch, int *updates);
bool sticks_report_path(int game, WCHAR html[PATH_CCH]);      /* game = index or -1 */
void sticks_window(HWND owner, int game);      /* game = preselected one or -1; returns when closed */

int  gui_main(bool have_proxies);
bool gui_active(void);
void gui_print(const WCHAR *text);
void gui_progress(const WCHAR *text);

#endif /* SETUP_H */
