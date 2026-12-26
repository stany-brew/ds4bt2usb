#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00     /* GetCurrentInputMessageSource */
/* "Sticks" window of ds4bt2usb-setup: shows the sticks live, records a guided test, picks the filter
 * settings from it and turns the correction on or off for the games where our DLL is installed. */
#include "setup.h"
#include "pad_reader.h"
#include "stick_report.h"
#include <commctrl.h>
#include <shellapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

enum { ID_TEXT = 200, ID_PROGRESS, ID_ENABLE, ID_TEST_BTN, ID_REPORT, ID_SAVE, ID_TARGET, ID_AUTO, ID_SLIDER, ID_LABEL = ID_SLIDER + 10 };
enum { TIMER_UI = 1 };
#define WM_ANALYZED (WM_APP + 2)
#define TRAIL 256            /* reports kept for drawing, about 0.4 s */
#define SETTLE_MS 1500       /* the table still shakes after the button press */

typedef enum { ST_IDLE, ST_PROMPT, ST_RECORD, ST_ANALYZE, ST_DONE } state_t;

static const struct { int phase, seconds; } k_steps[] = {
    { PHASE_REST, 10 }, { PHASE_CIRCLES, 25 }, { PHASE_FLICKS, 30 },
};
#define STEP_COUNT 3

/* Sliders on the right */
enum { SL_DEADZONE, SL_WINDOW, SL_SMOOTH, SL_HOLD, SL_COUNT };
static const int k_slider_max[SL_COUNT] = { 60, 40, 50, 50 };      /* the limits the DLL accepts */
static HWND  w_slider[SL_COUNT], w_label[SL_COUNT], w_target, w_auto, w_center;
static HWND  w_wnd, w_text, w_progress, w_enable, w_test, w_report, w_save;
static HFONT w_font;
static int   w_dpi;
static RECT  w_plot;

static state_t   w_state;
static int       w_step;
static size_t    w_step_from;            /* samples recorded before this step */
static const WCHAR *w_note;              /* why the step has to be repeated, or NULL */
static ULONGLONG w_step_start;           /* start of the recorded part of the step */
static ULONGLONG w_clicked;              /* when "Start" was clicked */
static bool      w_dirty;                /* settings differ from what is saved */
static int       w_game;                /* index of the game to change, -1 = all */
static bool      w_tested;              /* the settings themselves are new, not just on/off */
static bool      w_too_still;            /* the sticks were not moved during the test */
static WCHAR     w_report_path[PATH_CCH];   /* the last test of the chosen game, or empty */
static stick_settings_t w_new;           /* what "Save" would save */

/* Result of the last analysis */
static int   w_jerks, w_removed;
static float w_lag;
static bool  w_healthy;

/* Shared with the reader thread, under w_lock */
static CRITICAL_SECTION   w_lock;
static pad_status_t       w_pad;
static bool               w_pad_bt, w_pad_ds5, w_cross, w_lost;
static int                w_record_phase;            /* -1 = not recording */
static stick_samples_t    w_samples;
static stick_filter_cfg_t w_live;                    /* used for the live picture */
static bool               w_live_on, w_live_changed;
static uint8_t            w_raw[TRAIL][STICK_AXES], w_out[TRAIL][STICK_AXES];
static unsigned           w_count;                   /* reports received in total */
static HANDLE             w_stop;

static int px(int v) { return MulDiv(v, w_dpi, 96); }

/* ---- Reader thread ---- */
static uint64_t host_us(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart / f.QuadPart) * 1000000u + (uint64_t)(c.QuadPart % f.QuadPart) * 1000000u / (uint64_t)f.QuadPart;
}

static DWORD WINAPI reader_thread(LPVOID arg) {
    (void)arg;
    pad_t *pad = malloc(sizeof(*pad));
    while (pad && WaitForSingleObject(w_stop, 0) != WAIT_OBJECT_0) {
        pad_status_t st = pad_open(pad);
        EnterCriticalSection(&w_lock);
        w_pad = st;
        w_pad_bt = pad->bt;
        w_pad_ds5 = pad->ds5;
        w_count = 0;
        w_live_changed = true;
        /* The clock restarts with the connection, the recording goes on. */
        uint64_t base = w_samples.n ? w_samples.v[w_samples.n - 1].t_us + 1000000 : 0;
        LeaveCriticalSection(&w_lock);
        if (st != PAD_OK) {
            WaitForSingleObject(w_stop, 1000);
            continue;
        }
        stick_filter_t filter;
        stick_filter_cfg_t cfg;
        bool on = false, cross = true;   /* true: a button held since before does not count as a press */
        int silent = 0;
        while (WaitForSingleObject(w_stop, 0) != WAIT_OBJECT_0) {
            uint8_t usb[DS4_USB_INPUT_LEN];
            bool full = false;
            int r = pad_read(pad, usb, &full, 300);
            if (r < 0 || (r == 0 && ++silent > 10)) break;
            if (r == 0) continue;
            silent = 0;
            stick_sample_t v = { .t_us = base + report_clock_us(&pad->clock, usb, pad->ds5, full, host_us()) };
            memcpy(v.ax, usb + 1, STICK_AXES);
            uint8_t fixed[STICK_AXES];
            memcpy(fixed, v.ax, STICK_AXES);

            EnterCriticalSection(&w_lock);
            if (w_live_changed) {
                w_live_changed = false;
                cfg = w_live;
                on = w_live_on;
                stick_filter_init(&filter, &cfg);
            }
            if (on) stick_filter_apply(&filter, &cfg, v.t_us, fixed);
            memcpy(w_raw[w_count % TRAIL], v.ax, STICK_AXES);
            memcpy(w_out[w_count % TRAIL], fixed, STICK_AXES);
            w_count++;
            bool down = pad_cross_pressed(pad, usb, full);
            if (down && !cross) w_cross = true;
            cross = down;
            if (w_record_phase >= 0) {
                v.phase = (uint8_t)w_record_phase;
                if (!stick_samples_push(&w_samples, v)) w_lost = true;
            }
            LeaveCriticalSection(&w_lock);
        }
        EnterCriticalSection(&w_lock);
        w_pad = PAD_NOT_FOUND;
        w_count = 0;
        w_lost = true;
        LeaveCriticalSection(&w_lock);
        pad_close(pad);
    }
    free(pad);
    return 0;
}

static void show_live(void) {
    EnterCriticalSection(&w_lock);
    w_live = w_new.cfg;
    w_live_on = w_new.on;
    w_live_changed = true;
    LeaveCriticalSection(&w_lock);
}

static void set_recording(int phase) {
    EnterCriticalSection(&w_lock);
    w_record_phase = phase;
    LeaveCriticalSection(&w_lock);
}

/* ---- Analysis ---- */
/* One report per game, a new test replaces it. A game folder that cannot be written to falls back to ours. */
static bool save_report(const stick_analysis_t *a) {
    for (int game = w_game; ; game = -1) {
        FILE *f = sticks_report_path(game, w_report_path) ? _wfopen(w_report_path, L"wb") : NULL;
        if (f) {
            bool ok = stick_report_write(a, f);
            if (fclose(f) == 0 && ok) return true;
        }
        if (game < 0) return false;
    }
}

static void find_report(void) {
    if (sticks_report_path(w_game, w_report_path) && GetFileAttributesW(w_report_path) != INVALID_FILE_ATTRIBUTES) return;
    if (w_game >= 0 && sticks_report_path(-1, w_report_path) && GetFileAttributesW(w_report_path) != INVALID_FILE_ATTRIBUTES) return;
    w_report_path[0] = 0;
}

/* The recording is complete and the reader no longer touches it. */
static DWORD WINAPI analyze_thread(LPVOID arg) {
    (void)arg;
    static const int k_min_travel = 150;
    uint8_t lo[STICK_AXES] = { 255, 255, 255, 255 }, hi[STICK_AXES] = { 0 };
    for (size_t i = 0; i < w_samples.n; i++) {
        for (int k = 0; k < STICK_AXES; k++) {
            uint8_t v = w_samples.v[i].ax[k];
            if (v < lo[k]) lo[k] = v;
            if (v > hi[k]) hi[k] = v;
        }
    }
    w_too_still = false;
    for (int k = 0; k < STICK_AXES; k++) if (hi[k] - lo[k] < k_min_travel || w_samples.n < 2) w_too_still = true;

    stick_analysis_t a;
    bool ok = !w_too_still && stick_analyze(&a, w_samples.v, w_samples.n);
    w_report_path[0] = 0;
    if (ok) {
        sticks_from_analysis(&w_new, &a);
        w_jerks = w_removed = 0;
        for (int k = 0; k < STICK_AXES; k++) { w_jerks += a.axis[k].events; w_removed += a.axis[k].removed; }
        w_lag = a.lag_ms;
        w_healthy = a.healthy;
        if (!save_report(&a)) w_report_path[0] = 0;
        stick_analysis_free(&a);
    }
    PostMessageW(w_wnd, WM_ANALYZED, ok, 0);
    return 0;
}

/* ---- Text and buttons ---- */
static void set_text(const WCHAR *fmt, ...) {
    WCHAR buf[1024], old[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(buf, 1023, fmt, ap);
    va_end(ap);
    buf[1023] = 0;
    GetWindowTextW(w_text, old, 1024);
    if (wcscmp(old, buf) != 0) SetWindowTextW(w_text, buf);     /* no flicker on every timer tick */
}

static void set_label(HWND h, const WCHAR *text) {
    WCHAR old[64];
    GetWindowTextW(h, old, 64);
    if (wcscmp(old, text) != 0) SetWindowTextW(h, text);
}

static const WCHAR *step_text(int step) {
    switch (step) {
    case 0:  return T("Step 1 of 3. Put the pad on a table and take your hands off it for 10 seconds.",
                      "Шаг 1 из 3. Положи геймпад на стол и не трогай его 10 секунд.");
    case 1:  return T("Step 2 of 3. Slowly rotate both sticks in full circles for 25 seconds.",
                      "Шаг 2 из 3. 25 секунд медленно вращай оба стика по кругу, до упора.");
    default: return T("Step 3 of 3. For 30 seconds flick the sticks in different directions and let go. "
                      "After each flick keep your thumbs off for about a second.",
                      "Шаг 3 из 3. 30 секунд резко отклоняй стики в разные стороны и отпускай. "
                      "После каждого броска убирай пальцы примерно на секунду.");
    }
}

static void refresh(void) {
    pad_status_t pad;
    bool bt, ds5;
    EnterCriticalSection(&w_lock);
    pad = w_pad; bt = w_pad_bt; ds5 = w_pad_ds5;
    LeaveCriticalSection(&w_lock);
    const WCHAR *cable = pad == PAD_OK && !bt
        ? T("\nThe pad is connected by cable. In games the correction works only over Bluetooth.",
            "\nГеймпад подключён кабелем. В играх коррекция работает только по Bluetooth.") : L"";

    switch (w_state) {
    case ST_IDLE:
        if (pad == PAD_BUSY)
            set_text(T("Another program holds the pad. Close DS4Windows and the like.",
                       "Геймпад занят другой программой. Закрой DS4Windows и подобные."));
        else if (pad != PAD_OK)
            set_text(T("No pad found. Connect a DualSense or DualShock 4.",
                       "Геймпад не найден. Подключи DualSense или DualShock 4."));
        else
            set_text(T("%ls is connected. Move the sticks: jumps show up in orange.\n"
                       "The test takes about a minute and picks the settings for this pad.%ls",
                       "%ls подключён. Подвигай стики: рывки видны оранжевым.\n"
                       "Тест займёт около минуты и подберёт настройки под этот геймпад.%ls"),
                     ds5 ? L"DualSense" : L"DualShock 4", cable);
        break;
    case ST_PROMPT:
        if (pad != PAD_OK)
            set_text(T("%ls%lsNo connection to the pad. Turn it on, the test will go on from this step.",
                       "%ls%lsНет связи с геймпадом. Включи его, тест продолжится с этого шага."),
                     w_note ? w_note : L"", w_note ? L"\n" : L"");
        else
            set_text(T("%ls%ls%ls\n\nPress \"Start\" or Cross on the pad.", "%ls%ls%ls\n\nНажми «Начать» или крестик на геймпаде."),
                     w_note ? w_note : L"", w_note ? L"\n" : L"", step_text(w_step));
        break;
    case ST_RECORD: {
        ULONGLONG now = GetTickCount64();
        int left = now < w_step_start ? k_steps[w_step].seconds
                                      : k_steps[w_step].seconds - (int)((now - w_step_start) / 1000);
        set_text(T("%ls\n\n%d s left", "%ls\n\nОсталось %d с"), step_text(w_step), left > 0 ? left : 0);
        break;
    }
    case ST_ANALYZE:
        set_text(T("Picking the settings...", "Подбираю настройки..."));
        break;
    case ST_DONE:
        if (w_healthy)
            set_text(T("Done. There are almost no jumps while moving, so smoothing stays off and adds no delay.\n"
                       "The center and deadzone for this pad are already on the right, press Save to keep them.%ls",
                       "Готово. Рывков при движении почти нет, поэтому сглаживание выключено и задержки не добавляет.\n"
                       "Центр и мёртвая зона уже подставлены справа, осталось нажать «Сохранить».%ls"), cable);
        else
            set_text(T("Done. Jumps found: %d, the picked settings remove %d. Delay on fast moves: about %.0f ms.\n"
                       "They are already on the right: move the sticks to see the result, then press Save.%ls",
                       "Готово. Найдено рывков: %d, подобранные настройки убирают %d. Задержка быстрых движений: около %.0f мс.\n"
                       "Они уже подставлены справа: подвигай стики, посмотри результат и нажми «Сохранить».%ls"), w_jerks, w_removed, w_lag, cable);
        break;
    }
    bool calm = w_state == ST_IDLE || w_state == ST_DONE;
    set_label(w_test, w_state == ST_PROMPT ? T("Start", "Начать") : w_state == ST_RECORD ? T("Stop", "Остановить")
                    : w_state == ST_DONE ? T("Test again", "Пройти ещё раз") : T("Run the test", "Пройти тест"));
    EnableWindow(w_test, w_state != ST_ANALYZE && pad == PAD_OK);
    EnableWindow(w_enable, calm);
    EnableWindow(w_target, calm);
    EnableWindow(w_auto, calm && w_new.on);
    for (int i = 0; i < SL_COUNT; i++) EnableWindow(w_slider[i], calm && w_new.on);
    EnableWindow(w_save, calm && (w_dirty || w_new.on));     /* unchanged settings can be applied to the games again */
    EnableWindow(w_report, calm && w_report_path[0]);
    ShowWindow(w_progress, w_state == ST_RECORD ? SW_SHOW : SW_HIDE);
}

/* ---- Settings on the right ---- */
static int *setting(int slider) {
    stick_filter_cfg_t *c = &w_new.cfg;
    return slider == SL_DEADZONE ? &c->deadzone : slider == SL_WINDOW ? &c->noise_window_ms
         : slider == SL_SMOOTH ? &c->noise_smooth_ms : &c->spike_hold_ms;
}

static void show_values(void) {
    static const struct { const WCHAR *en, *ru; } names[SL_COUNT] = {
        { L"Deadzone", L"Мёртвая зона" }, { L"Smoothing", L"Сглаживание" },
        { L"Smoothing strength", L"Сила сглаживания" }, { L"Jump hold", L"Удержание скачка" },
    };
    WCHAR text[128];
    for (int i = 0; i < SL_COUNT; i++) {
        const WCHAR *name = g_russian ? names[i].ru : names[i].en;
        int v = *setting(i);
        if (!v) _snwprintf(text, 127, T("%ls: off", "%ls: выключено"), name);
        else if (i == SL_DEADZONE) _snwprintf(text, 127, L"%ls: %d (%d %%)", name, v, (v * 100 + 63) / 127);
        else _snwprintf(text, 127, T("%ls: %d ms", "%ls: %d мс"), name, v);
        set_label(w_label[i], text);
    }
    const float *c = w_new.cfg.center;
    _snwprintf(text, 127, T("Center: L %.0f / %.0f, R %.0f / %.0f", "Центр: левый %.0f / %.0f, правый %.0f / %.0f"), c[0], c[1], c[2], c[3]);
    set_label(w_center, text);
}

static void sync_controls(void) {
    SendMessageW(w_enable, BM_SETCHECK, w_new.on ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(w_auto, BM_SETCHECK, w_new.cfg.center_auto ? BST_CHECKED : BST_UNCHECKED, 0);
    for (int i = 0; i < SL_COUNT; i++) SendMessageW(w_slider[i], TBM_SETPOS, TRUE, *setting(i));
    show_values();
    show_live();
}

static void on_slider(HWND from) {
    for (int i = 0; i < SL_COUNT; i++) {
        int v = (int)SendMessageW(w_slider[i], TBM_GETPOS, 0, 0);
        if (from != w_slider[i] || *setting(i) == v) continue;
        *setting(i) = v;
        w_new.cfg.noise_enable = w_new.cfg.noise_window_ms > 0;
        w_new.cfg.spike_enable = w_new.cfg.spike_hold_ms > 0;
        w_dirty = true;
        show_values();
        show_live();
        refresh();
    }
}

/* Unsaved changes stay when another game is chosen, otherwise the settings of that game are shown. */
static void choose_target(void) {
    int i = (int)SendMessageW(w_target, CB_GETCURSEL, 0, 0);
    w_game = i < 0 ? -1 : (int)SendMessageW(w_target, CB_GETITEMDATA, (WPARAM)i, 0);
    find_report();
    if (w_dirty) return;
    if (!sticks_of_game(w_game, &w_new)) w_new = *sticks_settings();
    sync_controls();
}

static void fill_targets(int game) {
    int i = (int)SendMessageW(w_target, CB_ADDSTRING, 0, (LPARAM)T("all games with our DLL", "всех игр с нашей DLL"));
    SendMessageW(w_target, CB_SETITEMDATA, (WPARAM)i, -1);
    SendMessageW(w_target, CB_SETCURSEL, (WPARAM)i, 0);
    for (int g = 0; g < g_game_count; g++) {
        if (!g_games[g].dir[0] || installed_proxy(g_games[g].dir) < 0) continue;
        i = (int)SendMessageW(w_target, CB_ADDSTRING, 0, (LPARAM)g_games[g].name);
        SendMessageW(w_target, CB_SETITEMDATA, (WPARAM)i, g);
        if (g == game) SendMessageW(w_target, CB_SETCURSEL, (WPARAM)i, 0);
    }
    choose_target();
}

/* ---- Test steps ---- */
static void stop_test(const WCHAR *why) {
    set_recording(-1);
    w_state = ST_IDLE;
    refresh();
    if (why) MessageBoxW(w_wnd, why, L"ds4bt2usb", MB_OK | MB_ICONINFORMATION);
}

/* Only the interrupted step is recorded again, the finished ones are kept. */
static void repeat_step(const WCHAR *why) {
    EnterCriticalSection(&w_lock);
    w_record_phase = -1;
    w_samples.n = w_step_from;
    w_cross = false;
    LeaveCriticalSection(&w_lock);
    w_note = why;
    w_state = ST_PROMPT;
    refresh();
}

static void start_step(void) {
    w_state = ST_RECORD;
    w_note = NULL;
    w_step_start = GetTickCount64() + (k_steps[w_step].phase == PHASE_REST ? SETTLE_MS : 0);
    EnterCriticalSection(&w_lock);
    w_step_from = w_samples.n;
    w_lost = false;
    LeaveCriticalSection(&w_lock);
    refresh();
}

static void next_prompt(int step) {
    if (step == 0) {
        EnterCriticalSection(&w_lock);
        w_samples.n = 0;
        LeaveCriticalSection(&w_lock);
    }
    w_step = step;
    w_note = NULL;
    w_state = ST_PROMPT;
    EnterCriticalSection(&w_lock);
    w_cross = false;
    LeaveCriticalSection(&w_lock);
    refresh();
}

static void tick(void) {
    EnterCriticalSection(&w_lock);
    bool cross = w_cross, lost = w_lost || w_pad != PAD_OK;
    w_cross = false;
    LeaveCriticalSection(&w_lock);

    if (w_state == ST_PROMPT && cross) { start_step(); return; }
    if (w_state == ST_RECORD) {
        if (lost) {
            MessageBeep(MB_ICONWARNING);
            repeat_step(T("The connection to the pad was lost. This step has to be repeated.",
                          "Связь с геймпадом прервалась. Этот шаг нужно повторить."));
            return;
        }
        ULONGLONG now = GetTickCount64(), len = (ULONGLONG)k_steps[w_step].seconds * 1000;
        if (now >= w_step_start) {
            if (now - w_step_start >= len) {
                set_recording(-1);
                MessageBeep(MB_OK);      /* the user is looking at the pad, not at the screen */
                if (w_step + 1 < STEP_COUNT) { next_prompt(w_step + 1); return; }
                w_state = ST_ANALYZE;
                refresh();
                HANDLE t = CreateThread(NULL, 0, analyze_thread, NULL, 0, NULL);
                if (t) CloseHandle(t);
                else stop_test(NULL);
                return;
            }
            set_recording(k_steps[w_step].phase);
            SendMessageW(w_progress, PBM_SETPOS, (WPARAM)((now - w_step_start) * 1000 / len), 0);
        } else {
            SendMessageW(w_progress, PBM_SETPOS, 0, 0);
        }
    }
    refresh();
}

/* ---- Saving ---- */
static bool save(void) {
    WCHAR list[1500] = L"", text[2048];
    int updates, count = sticks_list_games(w_new.on, w_game, list, 1500, &updates);
    if (count && (w_game < 0 || updates)) {
        _snwprintf(text, 2047, T("The stick settings in these games will be replaced:\n\n%ls\nContinue?",
                                 "Настройки стиков в этих играх будут заменены:\n\n%ls\nПродолжить?"), list);
        text[2047] = 0;
        if (MessageBoxW(w_wnd, text, L"ds4bt2usb", MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
    }
    /* Settings for one game do not change those of the pad, which new games get. A test does. */
    if ((w_game < 0 || w_tested) && !sticks_save(&w_new)) {
        MessageBoxW(w_wnd, T("Could not save the settings next to the program.",
                             "Не удалось сохранить настройки рядом с программой."), L"ds4bt2usb", MB_OK | MB_ICONWARNING);
        return false;
    }
    int failed = sticks_apply(&w_new, w_game);
    w_dirty = w_tested = false;
    refresh();
    const WCHAR *msg = failed && g_access_denied
        ? T("Saved, but Windows denied access to some games. If a game is running, close it and save again. If not, close this window and agree to restart as administrator.",
            "Сохранено, но Windows не дала изменить некоторые игры. Если игра запущена, закрой её и сохрани ещё раз. Если нет, закрой это окно и согласись на перезапуск от имени администратора, потом снова нажми «Сохранить» здесь.")
        : failed
        ? T("Saved, but some games could not be changed. Close them and save again.",
            "Сохранено, но некоторые игры изменить не удалось. Закрой их и сохрани ещё раз.")
        : !count ? T("Saved. The settings will be used in the games you install the DLL into.",
                     "Сохранено. Настройки попадут в игры, в которые ты установишь DLL.")
                 : T("Saved. Restart the game if it is running.", "Сохранено. Если игра запущена, перезапусти её.");
    if (failed && !g_access_denied) w_dirty = true;
    MessageBoxW(w_wnd, msg, L"ds4bt2usb", MB_OK | (failed ? MB_ICONWARNING : MB_ICONINFORMATION));
    refresh();
    return !failed;
}

/* ---- Drawing ---- */
#define C_RAW  RGB(0xF4, 0x72, 0x30)
#define C_OUT  RGB(0x25, 0x7D, 0xE0)
#define C_GRID RGB(0xC2, 0xC2, 0xC2)

static void draw_trail(HDC dc, const uint8_t (*v)[STICK_AXES], unsigned count, int axis, int cx, int cy, int r, COLORREF color, int dot) {
    POINT pt[TRAIL];
    unsigned n = count < TRAIL ? count : TRAIL;
    if (!n) return;
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *s = v[(count - n + i) % TRAIL];
        pt[i].x = cx + ((int)s[axis] - 128) * r / 128;
        pt[i].y = cy + ((int)s[axis + 1] - 128) * r / 128;
    }
    HPEN pen = CreatePen(PS_SOLID, px(2), color);
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, brush);
    Polyline(dc, pt, (int)n);
    Ellipse(dc, pt[n - 1].x - dot, pt[n - 1].y - dot, pt[n - 1].x + dot, pt[n - 1].y + dot);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(brush);
}

static void draw(HDC target) {
    int w = w_plot.right - w_plot.left, h = w_plot.bottom - w_plot.top;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, w, h);
    HGDIOBJ old = SelectObject(dc, bmp), of = SelectObject(dc, w_font);
    RECT all = { 0, 0, w, h };
    FillRect(dc, &all, GetSysColorBrush(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));

    static uint8_t raw[TRAIL][STICK_AXES], fixed[TRAIL][STICK_AXES];
    EnterCriticalSection(&w_lock);
    unsigned count = w_count;
    memcpy(raw, w_raw, sizeof(raw));
    memcpy(fixed, w_out, sizeof(fixed));
    bool on = w_live_on;
    LeaveCriticalSection(&w_lock);

    int legend = px(30), r = (h - legend - px(36)) / 2, cy = px(26) + r;
    HPEN grid = CreatePen(PS_SOLID, 1, C_GRID);
    for (int s = 0; s < 2; s++) {
        int cx = w * (s ? 3 : 1) / 4;
        RECT title = { cx - r, px(4), cx + r, px(24) };
        DrawTextW(dc, s ? T("Right stick", "Правый стик") : T("Left stick", "Левый стик"), -1, &title, DT_CENTER | DT_SINGLELINE);
        HGDIOBJ op = SelectObject(dc, grid), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        MoveToEx(dc, cx - r, cy, NULL); LineTo(dc, cx + r, cy);
        MoveToEx(dc, cx, cy - r, NULL); LineTo(dc, cx, cy + r);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        draw_trail(dc, raw, count, s * 2, cx, cy, r, C_RAW, px(5));
        int dead = w_new.on ? w_new.cfg.deadzone * r / 128 : 0;
        if (dead > 0) {
            HPEN pen = CreatePen(PS_DOT, 1, C_OUT);
            op = SelectObject(dc, pen);
            ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, cx - dead, cy - dead, cx + dead + 1, cy + dead + 1);
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(pen);
        }
        if (on) draw_trail(dc, fixed, count, s * 2, cx, cy, r, C_OUT, px(5));
    }
    DeleteObject(grid);

    const WCHAR *names[2] = { T("Pad signal", "Сигнал геймпада"), T("After correction", "После коррекции") };
    const COLORREF colors[2] = { C_RAW, C_OUT };
    int x = px(16), y = h - legend + px(4);
    for (int i = 0; i < (on ? 2 : 1); i++) {
        RECT key = { x, y + px(8), x + px(18), y + px(11) };
        HBRUSH b = CreateSolidBrush(colors[i]);
        FillRect(dc, &key, b);
        DeleteObject(b);
        SIZE sz;
        GetTextExtentPoint32W(dc, names[i], (int)wcslen(names[i]), &sz);
        TextOutW(dc, x + px(25), y, names[i], (int)wcslen(names[i]));
        x += px(25) + sz.cx + px(24);
    }
    BitBlt(target, w_plot.left, w_plot.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    SelectObject(dc, of);
    DeleteObject(bmp);
    DeleteDC(dc);
}

/* ---- Window ---- */
static HWND child(const WCHAR *cls, const WCHAR *text, DWORD style, int id, int x, int y, int w, int h) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, w_wnd, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)w_font, TRUE);
    return c;
}

static void create_children(void) {
    RECT rc;
    GetClientRect(w_wnd, &rc);
    int m = px(14), side = px(270), gap = px(8), bh = px(30), by = rc.bottom - m - bh;
    int w = rc.right - 3 * m - side, sx = 2 * m + w;
    int py = by - px(20), text_h = px(84), ty = py - px(4) - text_h;
    w_plot = (RECT){ m, m, m + w, ty - px(10) };
    w_text = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, ID_TEXT, m, ty, w, text_h);
    w_progress = child(PROGRESS_CLASSW, L"", 0, ID_PROGRESS, m, py, w, px(8));
    SendMessageW(w_progress, PBM_SETRANGE32, 0, 1000);
    int bw = px(150);
    w_test = child(L"BUTTON", L"", WS_TABSTOP, ID_TEST_BTN, m, by, bw, bh);
    w_report = child(L"BUTTON", T("Test results", "Результаты теста"), WS_TABSTOP, ID_REPORT, m + bw + gap, by, bw, bh);
    if (!g_russian) ShowWindow(w_report, SW_HIDE);       /* the report is in Russian only */

    int y = m;
    child(L"STATIC", T("Settings for", "Настройки для"), SS_LEFT, -1, sx, y, side, px(18));
    y += px(20);
    w_target = child(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, ID_TARGET, sx, y, side, px(300));
    y += px(36);
    w_enable = child(L"BUTTON", T("Stick correction", "Коррекция стиков"), WS_TABSTOP | BS_AUTOCHECKBOX, ID_ENABLE, sx, y, side, px(24));
    y += px(34);
    for (int i = 0; i < SL_COUNT; i++) {
        w_label[i] = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, ID_LABEL + i, sx, y, side, px(18));
        y += px(20);
        w_slider[i] = child(TRACKBAR_CLASSW, L"", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, ID_SLIDER + i, sx - px(6), y, side + px(12), px(28));
        SendMessageW(w_slider[i], TBM_SETRANGEMAX, FALSE, k_slider_max[i]);
        SendMessageW(w_slider[i], TBM_SETPAGESIZE, 0, 5);
        y += px(38);
    }
    w_auto = child(L"BUTTON", T("Keep adjusting the center", "Подстраивать центр во время игры"), WS_TABSTOP | BS_AUTOCHECKBOX, ID_AUTO,
                   sx, y, side, px(24));
    y += px(28);
    w_center = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, -1, sx, y, side, px(18));
    y += px(26);
    child(L"STATIC", T("More smoothing and hold make the stick steadier, but it reacts later.",
                       "Чем больше сглаживание и удержание, тем ровнее стик, но тем позже он реагирует."),
          SS_LEFT | SS_NOPREFIX, -1, sx, y, side, px(36));
    int half = (side - gap) / 2;
    w_save = child(L"BUTTON", T("Save", "Сохранить"), WS_TABSTOP, ID_SAVE, sx, by, half, bh);
    child(L"BUTTON", T("Close", "Закрыть"), WS_TABSTOP, IDCANCEL, sx + side - half, by, half, bh);
}

static void on_command(int id) {
    switch (id) {
    case ID_TEST_BTN:
        if (w_state == ST_RECORD) {
            /* a double click on "Start" must not stop the step at once */
            if (GetTickCount64() >= w_clicked + 1000) repeat_step(T("The step was stopped.", "Шаг остановлен."));
        }
        else if (w_state == ST_PROMPT) { w_clicked = GetTickCount64(); start_step(); }
        else if (w_state != ST_ANALYZE) next_prompt(0);
        break;
    case ID_ENABLE:
        w_new.on = SendMessageW(w_enable, BM_GETCHECK, 0, 0) == BST_CHECKED;
        w_dirty = true;
        show_live();
        refresh();
        break;
    case ID_AUTO:
        w_new.cfg.center_auto = SendMessageW(w_auto, BM_GETCHECK, 0, 0) == BST_CHECKED;
        w_dirty = true;
        show_live();
        refresh();
        break;
    case ID_REPORT:
        find_report();                                   /* it may have been deleted meanwhile */
        if (w_report_path[0]) ShellExecuteW(w_wnd, L"open", w_report_path, NULL, NULL, SW_SHOWNORMAL);
        refresh();
        break;
    case ID_SAVE:
        save();
        break;
    case IDCANCEL:
        SendMessageW(w_wnd, WM_CLOSE, 0, 0);
        break;
    }
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        tick();
        InvalidateRect(h, &w_plot, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        draw(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    case WM_COMMAND:
        if (LOWORD(wp) == ID_TARGET) {
            if (HIWORD(wp) == CBN_SELCHANGE) { choose_target(); refresh(); }
        } else if (HIWORD(wp) == BN_CLICKED) {
            on_command(LOWORD(wp));
        }
        return 0;
    case WM_HSCROLL:
        on_slider((HWND)lp);
        return 0;
    case WM_ANALYZED:
        if (wp) {
            w_state = ST_DONE;
            w_dirty = w_tested = true;
            sync_controls();
            refresh();
        } else {
            stop_test(w_too_still ? T("The sticks hardly moved, there is nothing to pick the settings from. Run the test again "
                                      "and move both sticks all the way.",
                                      "Стики почти не двигались, подбирать настройки не по чему. Пройди тест ещё раз и отклоняй "
                                      "оба стика до упора.")
                                  : T("Could not analyze the recording.", "Не удалось разобрать запись."));
        }
        return 0;
    case WM_CLOSE:
        if (w_state == ST_ANALYZE) return 0;         /* takes a second or two */
        if (w_dirty) {
            int r = MessageBoxW(h, T("Save the stick settings?", "Сохранить настройки стиков?"), L"ds4bt2usb",
                                MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL || (r == IDYES && !save())) return 0;
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        KillTimer(h, TIMER_UI);
        w_wnd = NULL;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* Steam turns the pad into a keyboard and mouse on the desktop: the left stick presses the arrows, which
 * would move the sliders, Options is Esc, a trigger clicks. Keys that did not come from a keyboard are
 * ignored, during the test clicks are too, and so is the keyboard itself while recording. */
static bool is_stray_input(const MSG *m) {
    bool key = m->message >= WM_KEYFIRST && m->message <= WM_KEYLAST;
    bool wheel = m->message == WM_MOUSEWHEEL || m->message == WM_MOUSEHWHEEL;
    bool click = m->message >= WM_LBUTTONDOWN && m->message <= WM_MOUSELAST;
    if (!key && !click) return false;
    bool testing = w_state == ST_PROMPT || w_state == ST_RECORD || w_state == ST_ANALYZE;
    if (key && w_state == ST_RECORD) return true;
    if (!testing && !key && !wheel) return false;
    INPUT_MESSAGE_SOURCE src;
    return GetCurrentInputMessageSource(&src) && src.originId == IMO_INJECTED;
}

void sticks_window(HWND owner, int game) {
    static bool registered;
    INITCOMMONCONTROLSEX ic = { sizeof(ic), ICC_PROGRESS_CLASS | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);
    HDC dc = GetDC(NULL);
    w_dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(NULL, dc);
    if (!registered) {
        WNDCLASSW wc = { .lpfnWndProc = wnd_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"ds4bt2usb_sticks",
                         .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), .hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION),
                         .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1) };
        if (!RegisterClassW(&wc)) return;
        NONCLIENTMETRICSW nm = { .cbSize = sizeof(nm) };
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0);
        w_font = CreateFontIndirectW(&nm.lfMessageFont);
        InitializeCriticalSection(&w_lock);
        registered = true;
    }
    w_new = *sticks_settings();
    w_state = ST_IDLE;
    w_dirty = w_tested = false;
    w_pad = PAD_NOT_FOUND;
    w_record_phase = -1;
    w_count = 0;
    w_report_path[0] = 0;
    w_note = NULL;
    w_clicked = 0;

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    RECT rc = { 0, 0, px(904), px(530) }, at;
    AdjustWindowRect(&rc, style, FALSE);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (owner) GetWindowRect(owner, &at);
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &at, 0);
    w_wnd = CreateWindowExW(0, L"ds4bt2usb_sticks", T("ds4bt2usb: stick correction", "ds4bt2usb: коррекция стиков"), style,
                            at.left + (at.right - at.left - w) / 2, at.top + (at.bottom - at.top - h) / 2, w, h,
                            owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!w_wnd) return;
    create_children();
    fill_targets(game);
    w_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE reader = CreateThread(NULL, 0, reader_thread, NULL, 0, NULL);
    refresh();
    SetTimer(w_wnd, TIMER_UI, 33, NULL);
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(w_wnd, SW_SHOWNORMAL);

    MSG msg;
    while (w_wnd && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (is_stray_input(&msg)) continue;
        if (w_wnd && IsDialogMessageW(w_wnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    SetEvent(w_stop);
    if (reader) { WaitForSingleObject(reader, 3000); CloseHandle(reader); }
    CloseHandle(w_stop);
    free(w_samples.v);
    w_samples = (stick_samples_t){ 0 };
}
