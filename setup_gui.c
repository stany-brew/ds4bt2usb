/* Window of ds4bt2usb-setup: the list of games and buttons over the functions of setup.c. */
#include "setup.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

enum { ID_LIST = 100, ID_LOG, ID_HINT, ID_PICK, ID_INSTALL, ID_TEST, ID_NEXT, ID_BRIDGE, ID_MASK, ID_REMOVE, ID_SCAN, ID_STICKS };
enum { FIRST_BUTTON = ID_PICK, LAST_BUTTON = ID_STICKS };
enum { JOB_SCAN, JOB_ANALYZE, JOB_TEST };
/* Rows of buttons: what is installed into the game, then adding, starting and finding games. */
#define COLUMNS 6
static const int k_rows[2][COLUMNS] = {
    { ID_INSTALL, ID_NEXT, ID_MASK, ID_BRIDGE, ID_STICKS, ID_REMOVE },
    { ID_PICK, ID_TEST, ID_SCAN },
};
#define WM_JOB_DONE (WM_APP + 1)

static HWND  g_wnd, g_list, g_log, g_hint, g_buttons[LAST_BUTTON + 1];
static HFONT g_font;
static int   g_dpi = 96;

/* Slow work runs on a thread, one job at a time. Until WM_JOB_DONE the window does not touch g_games. */
static bool    g_busy;
static int     g_job, g_job_game;
static WCHAR   g_job_path[PATH_CCH];
static game_t *g_job_result;

bool gui_active(void) { return g_wnd != NULL; }

void gui_progress(const WCHAR *text) { SetWindowTextW(g_hint, text); }

void gui_print(const WCHAR *text) {
    WCHAR buf[8192];
    size_t n = 0;
    for (; *text && n < 8189; text++) {
        if (*text == L'\n') buf[n++] = L'\r';
        buf[n++] = *text;
    }
    buf[n] = 0;
    int end = GetWindowTextLengthW(g_log);
    SendMessageW(g_log, EM_SETSEL, (WPARAM)end, end);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)buf);
}

static int px(int v) { return MulDiv(v, g_dpi, 96); }

static int selected(void) {
    int i = (int)SendMessageW(g_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    return i >= 0 && i < g_game_count ? i : -1;
}

static void update_buttons(void) {
    const game_t *g = !g_busy && selected() >= 0 ? &g_games[selected()] : NULL;
    bool installed = g && g->dir[0] && installed_proxy(g->dir) >= 0;
    bool testing = g_busy && g_job == JOB_TEST;
    EnableWindow(g_buttons[ID_PICK], !g_busy);
    EnableWindow(g_buttons[ID_SCAN], !g_busy);
    EnableWindow(g_buttons[ID_STICKS], !g_busy);
    EnableWindow(g_buttons[ID_INSTALL], g != NULL);
    EnableWindow(g_buttons[ID_TEST], installed || testing);
    EnableWindow(g_buttons[ID_NEXT], installed && !is_refused(g) && next_candidate(g, installed_proxy(g->dir)) >= 0);
    bool bridged = installed && bridge_active(g), masked = installed && mask_active(g);
    EnableWindow(g_buttons[ID_BRIDGE], g && !is_refused(g));     /* says why when there is no way to install it */
    SetWindowTextW(g_buttons[ID_BRIDGE], bridged ? T("Turn the bridge off", "Выключить мост")
                                                 : T("XInput bridge", "XInput-мост"));
    EnableWindow(g_buttons[ID_MASK], installed && !is_refused(g) && (masked || !bridged));    /* the bridge hides the pad anyway */
    SetWindowTextW(g_buttons[ID_MASK], masked ? T("Turn DualShock 4 off", "Выключить DualShock 4")
                                              : T("DualShock 4 mode", "Режим DualShock 4"));
    EnableWindow(g_buttons[ID_REMOVE], installed);
    SetWindowTextW(g_buttons[ID_TEST], testing ? T("Stop checking", "Остановить проверку") : T("Start game", "Запустить"));
}

static void set_cell(int row, int col, const WCHAR *text) {
    LVITEMW it = { .iSubItem = col, .pszText = (WCHAR *)text };
    SendMessageW(g_list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&it);
}

static void dll_text(const game_t *g, WCHAR *buf, int cch) {
    if (is_refused(g) || !g->result.count || g->result.verdict == GD_NO_PAD) wcscpy(buf, L"-");
    else _snwprintf(buf, (size_t)cch, L"%hs.dll%ls", gd_proxy_names[g->result.order[0]],
                    g->result.bridge ? T(" + bridge", " + мост") : L"");
}

static void fill_list(int select) {
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_list, LVM_DELETEALLITEMS, 0, 0);
    for (int i = 0; i < g_game_count; i++) {
        const game_t *g = &g_games[i];
        WCHAR dll[64];
        LVITEMW it = { .mask = LVIF_TEXT, .iItem = i, .pszText = (WCHAR *)g->name };
        SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
        dll_text(g, dll, 64);
        set_cell(i, 1, g->store ? g->store : T("by hand", "вручную"));
        set_cell(i, 2, dll);
        set_cell(i, 3, state_text(g));
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    if (select >= 0) {
        LVITEMW it = { .state = LVIS_SELECTED | LVIS_FOCUSED, .stateMask = LVIS_SELECTED | LVIS_FOCUSED };
        SendMessageW(g_list, LVM_SETITEMSTATE, (WPARAM)select, (LPARAM)&it);
        SendMessageW(g_list, LVM_ENSUREVISIBLE, (WPARAM)select, FALSE);
    }
    SetWindowTextW(g_hint, T("Select a game and press Install. If it is not in the list, press Add game.",
                             "Выбери игру и нажми «Установить». Если её нет в списке, нажми «Добавить игру»."));
    update_buttons();
}

/* ---- Jobs ---- */
static DWORD WINAPI job_thread(LPVOID arg) {
    (void)arg;
    if (g_job == JOB_SCAN) scan();
    else if (g_job == JOB_ANALYZE) g_job_result = add_chosen_exe(g_job_path);
    else test_game(&g_games[g_job_game]);
    PostMessageW(g_wnd, WM_JOB_DONE, 0, 0);
    return 0;
}

static void start_job(int job) {
    g_busy = true;
    g_job = job;
    g_stop_test = false;
    HANDLE t = CreateThread(NULL, 0, job_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
    else g_busy = false;
    update_buttons();
}

/* ---- Actions ---- */
static void offer_admin(void) {
    if (!g_access_denied) return;
    if (MessageBoxW(g_wnd, T("Windows denied access to the game folder.\n\nClose the game if it is running. If it is not, "
                             "administrator rights are needed.\n\nRestart ds4bt2usb-setup as administrator?",
                             "Windows не дала изменить файлы в папке игры.\n\nЕсли игра запущена, закрой её. Если нет, нужны "
                             "права администратора.\n\nПерезапустить ds4bt2usb-setup от имени администратора?"),
                    L"ds4bt2usb", MB_YESNO | MB_ICONWARNING) != IDYES) return;
    WCHAR self[PATH_CCH];
    DWORD n = GetModuleFileNameW(NULL, self, PATH_CCH);
    if (n && n < PATH_CCH && (INT_PTR)ShellExecuteW(g_wnd, L"runas", self, NULL, NULL, SW_SHOWNORMAL) > 32)
        DestroyWindow(g_wnd);
}

/* Shows what would be installed and why, installs only after "Yes". */
static void propose(int index, int proxy, bool bridge) {
    const game_t *g = &g_games[index];
    WCHAR text[PATH_CCH * 3 + 1024], note[PATH_CCH + 256] = L"";
    if (is_refused(g) || proxy < 0) {
        _snwprintf(text, sizeof(text) / sizeof(text[0]) - 1, T("%ls\n\nCannot install: %ls.", "%ls\n\nУстановить нельзя: %ls."),
                   g->name, verdict_text(g));
        text[sizeof(text) / sizeof(text[0]) - 1] = 0;
        MessageBoxW(g_wnd, text, L"ds4bt2usb", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (g->chosen_exe[0] && _wcsicmp(g->chosen_exe, g->exe) != 0)
        wcscpy(note, T("The file you chose is only a launcher, this is the game itself.\n",
                       "Выбранный файл только запускает игру, а сама игра здесь.\n"));
    int old = installed_proxy(g->dir);
    WCHAR replaces[128] = L"";
    const WCHAR *why = !bridge || g->result.bridge ? verdict_text(g)
        : uses_xinput(g) ? T("the game understands Xbox pads (XInput)", "игра понимает геймпады Xbox (XInput)")
                         : T("you asked for it. No XInput found in the game files, the bridge may not help",
                             "по твоему выбору. XInput в файлах игры не найден, мост может не помочь");
    if (old >= 0 && old != proxy) _snwprintf(replaces, 127, T("Replaces our installed %hs.dll.\n", "Заменит нашу установленную %hs.dll.\n"), gd_proxy_names[old]);

    _snwprintf(text, sizeof(text) / sizeof(text[0]) - 1,
               T("%ls\n\nGame file: %ls\n%ls\nSuggested DLL: %hs.dll%ls\nWhy: %ls\n%ls\nInstall it into the game folder?",
                 "%ls\n\nФайл игры: %ls\n%ls\nПодходит DLL: %hs.dll%ls\nПочему: %ls\n%ls\nУстановить в папку игры?"),
               g->name, g->exe, note, gd_proxy_names[proxy], bridge ? T(" + XInput bridge", " + XInput-мост") : L"",
               why, replaces);
    text[sizeof(text) / sizeof(text[0]) - 1] = 0;
    UINT icon = g->result.verdict == GD_NO_PAD ? MB_ICONWARNING : MB_ICONQUESTION;
    if (MessageBoxW(g_wnd, text, L"ds4bt2usb", MB_YESNO | icon) != IDYES) return;
    install(g, proxy, bridge);
    fill_list(index);
    offer_admin();
}

static void toggle_mask(int index) {
    const game_t *g = &g_games[index];
    bool on = !mask_active(g);
    if (on) {
        WCHAR text[1024];
        _snwprintf(text, 1023, T("%ls\n\nThe game will see a DualSense connected over Bluetooth as a DualShock 4. This is for games that "
                                 "know only the older pad.\n\nSticks, buttons, touchpad, gyro, rumble and lightbar work. Adaptive triggers "
                                 "do not, and the game shows DualShock 4 button hints.\n\nTurn it on?",
                                 "%ls\n\nИгра будет видеть DualSense, подключённый по Bluetooth, как DualShock 4. Это для игр, которые "
                                 "знают только старый геймпад.\n\nСтики, кнопки, тачпад, гироскоп, вибрация и подсветка работают. "
                                 "Адаптивные курки работать не будут, подсказки кнопок будут от DualShock 4.\n\nВключить?"), g->name);
        text[1023] = 0;
        if (MessageBoxW(g_wnd, text, L"ds4bt2usb", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    set_mask(g, on);
    fill_list(index);
    offer_admin();
}

static void pick_file(void) {
    static WCHAR file[PATH_CCH];
    file[0] = 0;
    OPENFILENAMEW of = {
        .lStructSize = sizeof(of), .hwndOwner = g_wnd, .lpstrFile = file, .nMaxFile = PATH_CCH,
        .lpstrFilter = T("Game (*.exe)\0*.exe\0", "Игра (*.exe)\0*.exe\0"),
        .lpstrTitle = T("Choose the game .exe", "Выбери .exe игры"),
        .Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR,
    };
    if (!GetOpenFileNameW(&of)) return;
    wcscpy(g_job_path, file);
    SetWindowTextW(g_hint, T("Checking the game...", "Проверяю игру..."));
    start_job(JOB_ANALYZE);
}

static void on_job_done(void) {
    int job = g_job;
    g_busy = false;
    if (job == JOB_ANALYZE) {
        int i = g_job_result ? (int)(g_job_result - g_games) : -1;
        fill_list(i);
        if (i >= 0) propose(i, g_games[i].result.count ? g_games[i].result.order[0] : -1, g_games[i].result.bridge);
    } else {
        fill_list(job == JOB_TEST ? g_job_game : -1);
    }
}

static void on_command(int id) {
    if (id == ID_TEST && g_busy) { g_stop_test = true; return; }
    if (g_busy) return;
    if (id == ID_PICK) { pick_file(); return; }
    if (id == ID_SCAN) { SetWindowTextW(g_log, L""); start_job(JOB_SCAN); return; }
    int i = selected();
    if (id == ID_STICKS) {
        g_access_denied = false;
        sticks_window(g_wnd, i);
        fill_list(i);
        offer_admin();
        return;
    }
    if (i < 0) return;
    const game_t *g = &g_games[i];
    switch (id) {
    case ID_INSTALL: propose(i, g->result.count ? g->result.order[0] : -1, g->result.bridge); break;
    case ID_NEXT:    propose(i, next_candidate(g, installed_proxy(g->dir)), bridge_active(g)); break;
    case ID_BRIDGE:
        if (bridge_active(g)) propose(i, standard_candidate(g), false);
        else if (bridge_candidate(g) >= 0) propose(i, bridge_candidate(g), true);
        else MessageBoxW(g_wnd, T("The game loads none of our DLLs, or their names are taken by its own files. There is nowhere to put the bridge.",
                                  "Игра не загружает ни одну из наших DLL, или их имена заняты её собственными файлами. Мост поставить некуда."),
                         L"ds4bt2usb", MB_OK | MB_ICONINFORMATION);
        break;
    case ID_MASK:    toggle_mask(i); break;
    case ID_REMOVE:  uninstall(g); fill_list(i); offer_admin(); break;
    case ID_TEST:    g_job_game = i; start_job(JOB_TEST); break;
    }
}

/* ---- Window ---- */
static void layout(void) {
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int m = px(10), bh = px(30), log_h = px(120), hint_h = px(20), w = rc.right - 2 * m;
    int y = m;
    MoveWindow(g_hint, m, y, w, hint_h, TRUE);
    y += hint_h + px(4);
    int gap = px(6), list_h = rc.bottom - y - m - log_h - m - (2 * bh + gap) - m;
    MoveWindow(g_list, m, y, w, list_h > 0 ? list_h : 0, TRUE);
    y += list_h + m;
    int bw = (w - gap * (COLUMNS - 1)) / COLUMNS;
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < COLUMNS; c++)
            if (k_rows[r][c]) MoveWindow(g_buttons[k_rows[r][c]], m + c * (bw + gap), y, bw, bh, TRUE);
        y += bh + (r ? m : gap);
    }
    MoveWindow(g_log, m, y, w, log_h, TRUE);

    static const int part[] = { 30, 11, 20 };
    int left = w - GetSystemMetrics(SM_CXVSCROLL) - px(4);
    for (int c = 0; c < 4; c++) {
        int cw = c < 3 ? w * part[c] / 100 : left;
        left -= cw;
        SendMessageW(g_list, LVM_SETCOLUMNWIDTH, (WPARAM)c, cw);
    }
}

static HWND child(const WCHAR *cls, const WCHAR *text, DWORD style, DWORD ex, int id) {
    HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, g_wnd,
                             (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h;
}

static void create_children(void) {
    const WCHAR *cols[] = { T("Game", "Игра"), T("Source", "Откуда"), T("Suitable DLL", "Подходит"), T("State", "Состояние") };
    const WCHAR *labels[] = { T("Add game...", "Добавить игру..."), T("Install", "Установить"), T("Start game", "Запустить"),
                              T("Another DLL", "Другая DLL"), T("XInput bridge", "XInput-мост"),
                              T("DualShock 4 mode", "Режим DualShock 4"), T("Remove", "Удалить"),
                              T("Find installed games", "Поиск установленных игр"), T("Stick correction", "Коррекция стиков") };
    g_hint = child(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, 0, ID_HINT);
    g_list = child(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                   WS_EX_CLIENTEDGE, ID_LIST);
    SendMessageW(g_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
    for (int c = 0; c < 4; c++) {
        LVCOLUMNW col = { .mask = LVCF_TEXT | LVCF_WIDTH, .cx = 100, .pszText = (WCHAR *)cols[c] };
        SendMessageW(g_list, LVM_INSERTCOLUMNW, (WPARAM)c, (LPARAM)&col);
    }
    for (int r = 0; r < 2; r++)           /* created in the order Tab goes through them */
        for (int c = 0; c < COLUMNS; c++)
            if (k_rows[r][c]) g_buttons[k_rows[r][c]] = child(L"BUTTON", labels[k_rows[r][c] - FIRST_BUTTON], WS_TABSTOP, 0, k_rows[r][c]);
    g_log = child(L"EDIT", L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, WS_EX_CLIENTEDGE, ID_LOG);
    SendMessageW(g_log, EM_SETLIMITTEXT, 1024 * 1024, 0);
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        if (g_log) layout();
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = px(1020);
        ((MINMAXINFO *)lp)->ptMinTrackSize.y = px(460);
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) >= FIRST_BUTTON && LOWORD(wp) <= LAST_BUTTON) on_command(LOWORD(wp));
        return 0;
    case WM_NOTIFY: {
        const NMHDR *n = (const NMHDR *)lp;
        if (n->idFrom == ID_LIST && n->code == LVN_ITEMCHANGED && !g_busy) update_buttons();
        if (n->idFrom == ID_LIST && n->code == NM_DBLCLK) on_command(ID_INSTALL);
        return 0;
    }
    case WM_JOB_DONE:
        on_job_done();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int gui_main(bool have_proxies) {
    FreeConsole();
    INITCOMMONCONTROLSEX ic = { sizeof(ic), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);
    HDC dc = GetDC(NULL);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(NULL, dc);
    NONCLIENTMETRICSW nm = { .cbSize = sizeof(nm) };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0);
    g_font = CreateFontIndirectW(&nm.lfMessageFont);

    WNDCLASSW wc = { .lpfnWndProc = wnd_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"ds4bt2usb_setup",
                     .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), .hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION),
                     .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1) };
    if (!RegisterClassW(&wc)) return 1;
    HWND h = CreateWindowExW(0, wc.lpszClassName, L"ds4bt2usb", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             px(1060), px(640), NULL, NULL, wc.hInstance, NULL);
    if (!h) return 1;
    g_wnd = h;
    create_children();
    layout();
    ShowWindow(h, SW_SHOWNORMAL);
    if (!have_proxies)
        MessageBoxW(h, T("There are no ds4bt2usb DLLs next to this program.\nUnpack the whole archive into one folder.",
                         "Рядом с программой нет DLL от ds4bt2usb.\nРаспакуй весь архив в одну папку."),
                    L"ds4bt2usb", MB_OK | MB_ICONWARNING);
    start_job(JOB_SCAN);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(h, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    ExitProcess(0);     /* a job may still be running */
}
