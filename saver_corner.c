/* SaverCorner 0.1.2 - original C/Win32 screen saver controller. */
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <shellapi.h>
#include <wtsapi32.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include "resource.h"

#define APP_NAME L"SaverCorner"
#define APP_VERSION L"0.1.2"
#define WINDOW_CLASS L"SaverCorner.Controller.01"
#define WM_TRAY (WM_APP + 1)
#define TIMER_POLL 1
#define HOTKEY_ID 1
#define CORNER_PIXELS 3

enum corner { CORNER_NONE, CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR };
enum command { CMD_START = 100, CMD_MANUAL, CMD_ENABLED, CMD_ABOUT, CMD_EXIT,
    CMD_SUPPRESS_BASE = 200, CMD_START_BASE = 210, CMD_DWELL_BASE = 220,
    CMD_HOTKEY_BASE = 230, CMD_MONITORS = 240 };

struct settings {
    int suppress_corner;
    int start_corner;
    unsigned dwell_ms;
    int hotkey; /* 0 = off, 1 = F11, 2 = F12; Ctrl+Alt */
    BOOL all_monitors;
    BOOL enabled;
};

struct app {
    HWND hwnd;
    HANDLE watchdog_event;
    HANDLE watchdog_process;
    HANDLE saver_job; /* All processes of our explicitly started saver. */
    struct settings cfg;
    WCHAR ini[MAX_PATH];
    BOOL owns_suppression;
    BOOL manual;
    BOOL locked;
    BOOL suspended;
    BOOL block_suppress;
    BOOL hotkey_registered;
    BOOL policy_blocked;
    BOOL suppress_error;
    BOOL start_latched;
    UINT taskbar_created;
    ULONGLONG start_since;
    BOOL start_tracking;
    BOOL system_start_pending;
    BOOL system_start_seen;
    ULONGLONG system_start_time;
};

static struct app app;
static const WCHAR *const corner_names[] = {
    L"なし", L"左上", L"右上", L"左下", L"右下"
};
static const unsigned dwell_values[] = { 500, 1000, 1500, 2000 };

static BOOL point_in_corner(POINT pt, RECT r, int corner)
{
    if (corner == CORNER_NONE || pt.x < r.left || pt.x >= r.right ||
        pt.y < r.top || pt.y >= r.bottom) {
        return FALSE;
    }
    const BOOL left = pt.x - r.left < CORNER_PIXELS;
    const BOOL right = r.right - 1 - pt.x < CORNER_PIXELS;
    const BOOL top = pt.y - r.top < CORNER_PIXELS;
    const BOOL bottom = r.bottom - 1 - pt.y < CORNER_PIXELS;
    switch (corner) {
    case CORNER_TL: return left && top;
    case CORNER_TR: return right && top;
    case CORNER_BL: return left && bottom;
    case CORNER_BR: return right && bottom;
    default: return FALSE;
    }
}

static void normalize_settings(struct settings *cfg)
{
    if (cfg->suppress_corner < CORNER_NONE || cfg->suppress_corner > CORNER_BR)
        cfg->suppress_corner = CORNER_TL;
    if (cfg->start_corner < CORNER_NONE || cfg->start_corner > CORNER_BR)
        cfg->start_corner = CORNER_TR;
    if (cfg->start_corner != CORNER_NONE && cfg->start_corner == cfg->suppress_corner)
        cfg->start_corner = CORNER_NONE;
    BOOL valid = FALSE;
    for (size_t i = 0; i < sizeof(dwell_values) / sizeof(dwell_values[0]); ++i)
        if (cfg->dwell_ms == dwell_values[i]) valid = TRUE;
    if (!valid) cfg->dwell_ms = 1000;
    if (cfg->hotkey < 0 || cfg->hotkey > 2) cfg->hotkey = 2;
}

static void load_settings(void)
{
    app.cfg = (struct settings){ CORNER_TL, CORNER_TR, 1000, 2, TRUE, TRUE };
    WCHAR dir[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH);
    if (!length || length >= MAX_PATH) return;
    if (length + wcslen(L"\\SaverCorner\\settings.ini") >= MAX_PATH) return;
    wcscat(dir, L"\\SaverCorner");
    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return;
    swprintf(app.ini, MAX_PATH, L"%ls\\settings.ini", dir);
    app.cfg.suppress_corner = (int)GetPrivateProfileIntW(L"settings", L"suppress_corner", CORNER_TL, app.ini);
    app.cfg.start_corner = (int)GetPrivateProfileIntW(L"settings", L"start_corner", CORNER_TR, app.ini);
    app.cfg.dwell_ms = GetPrivateProfileIntW(L"settings", L"start_dwell_ms", 1000, app.ini);
    app.cfg.hotkey = (int)GetPrivateProfileIntW(L"settings", L"hotkey", 2, app.ini);
    app.cfg.all_monitors = GetPrivateProfileIntW(L"settings", L"all_monitors", 1, app.ini) != 0;
    app.cfg.enabled = GetPrivateProfileIntW(L"settings", L"enabled", 1, app.ini) != 0;
    normalize_settings(&app.cfg);
}

static void save_value(const WCHAR *key, unsigned value)
{
    WCHAR buffer[32];
    if (!app.ini[0]) return;
    swprintf(buffer, 32, L"%u", value);
    WritePrivateProfileStringW(L"settings", key, buffer, app.ini);
}

static void save_settings(void)
{
    save_value(L"suppress_corner", (unsigned)app.cfg.suppress_corner);
    save_value(L"start_corner", (unsigned)app.cfg.start_corner);
    save_value(L"start_dwell_ms", app.cfg.dwell_ms);
    save_value(L"hotkey", (unsigned)app.cfg.hotkey);
    save_value(L"all_monitors", (unsigned)app.cfg.all_monitors);
    save_value(L"enabled", (unsigned)app.cfg.enabled);
}

/* Avoid overriding administrator-enforced screen saver settings. */
static BOOL enforced_policy(void)
{
    static const WCHAR *const values[] = {
        L"ScreenSaveActive", L"ScreenSaverIsSecure", L"ScreenSaveTimeOut", L"SCRNSAVE.EXE"
    };
    const HKEY roots[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); ++i) {
        HKEY key;
        if (RegOpenKeyExW(roots[i], L"Software\\Policies\\Microsoft\\Windows\\Control Panel\\Desktop",
                0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) continue;
        for (size_t j = 0; j < sizeof(values) / sizeof(values[0]); ++j) {
            if (RegQueryValueExW(key, values[j], NULL, NULL, NULL, NULL) == ERROR_SUCCESS) {
                RegCloseKey(key);
                return TRUE;
            }
        }
        RegCloseKey(key);
    }
    return FALSE;
}

static BOOL get_saver_active(BOOL *active)
{
    return SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, active, 0);
}

static BOOL set_saver_active(BOOL active)
{
    /* No SPIF_UPDATEINIFILE: do not persist a change to the user profile. */
    return SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, (UINT)active, NULL, 0);
}

static BOOL restore_saver(void)
{
    if (!app.owns_suppression) return TRUE;
    BOOL active = FALSE;
    if ((get_saver_active(&active) && active) || set_saver_active(TRUE)) {
        app.owns_suppression = FALSE;
        ResetEvent(app.watchdog_event);
        return TRUE;
    }
    return FALSE;
}

static BOOL suppress_saver(void)
{
    BOOL active = FALSE;
    if (app.owns_suppression) return TRUE;
    if (enforced_policy()) {
        app.policy_blocked = TRUE;
        return FALSE;
    }
    if (!app.watchdog_event || !app.watchdog_process ||
            WaitForSingleObject(app.watchdog_process, 0) != WAIT_TIMEOUT) {
        app.suppress_error = TRUE;
        return FALSE;
    }
    if (!get_saver_active(&active)) { app.suppress_error = TRUE; return FALSE; }
    if (!active) return TRUE; /* The user already has the saver disabled. */
    if (!SetEvent(app.watchdog_event)) { app.suppress_error = TRUE; return FALSE; }
    if (!set_saver_active(FALSE)) {
        ResetEvent(app.watchdog_event);
        app.suppress_error = TRUE;
        return FALSE;
    }
    app.owns_suppression = TRUE;
    return TRUE;
}

/* Resolve only the exact configured .scr path, never through PATH or a shell. */
static BOOL normalize_saver_path(const WCHAR *value, WCHAR *path, size_t capacity)
{
    WCHAR name[MAX_PATH];
    size_t length = wcslen(value);
    if (length >= 2 && value[0] == L'"' && value[length - 1] == L'"') {
        ++value;
        length -= 2;
    }
    if (length < 5 || length >= MAX_PATH) return FALSE;
    wmemcpy(name, value, length);
    name[length] = L'\0';
    if (wcschr(name, L'"') || _wcsicmp(name + length - 4, L".scr") != 0) return FALSE;
    const BOOL absolute = (length >= 3 && name[1] == L':' && (name[2] == L'\\' || name[2] == L'/')) ||
        (length >= 2 && name[0] == L'\\' && name[1] == L'\\');
    if (absolute) {
        if (length >= capacity) return FALSE;
        wcscpy(path, name);
        return TRUE;
    }
    if (wcschr(name, L'\\') || wcschr(name, L'/') || wcschr(name, L':')) return FALSE;
    UINT dir_length = GetSystemDirectoryW(path, (UINT)capacity);
    if (!dir_length || dir_length >= capacity || dir_length + 1 + length >= capacity) return FALSE;
    wcscat(path, L"\\");
    wcscat(path, name);
    return TRUE;
}

static BOOL configured_saver(WCHAR *path, size_t capacity)
{
    WCHAR value[MAX_PATH];
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"SCRNSAVE.EXE",
            RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, value, &bytes) != ERROR_SUCCESS)
        return FALSE;
    if (!normalize_saver_path(value, path, capacity)) return FALSE;
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL job_active(HANDLE job, BOOL *active)
{
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info = { 0 };
    if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info, sizeof(info), NULL))
        return FALSE;
    *active = info.ActiveProcesses != 0;
    return TRUE;
}

/* On controller termination, the managed saver and its descendants terminate too.
   The watchdog can then safely restore the Windows automatic saver setting. */
static void close_saver_job(void)
{
    if (!app.saver_job) return;
    CloseHandle(app.saver_job);
    app.saver_job = NULL;
}

static BOOL launch_managed_process(const WCHAR *exe, const WCHAR *argument, HANDLE *out_job)
{
    WCHAR command[2 * MAX_PATH], workdir[MAX_PATH];
    if (wcslen(exe) >= MAX_PATH || wcslen(exe) + wcslen(argument) + 4 >= 2 * MAX_PATH) return FALSE;
    wcscpy(workdir, exe);
    WCHAR *separator = wcsrchr(workdir, L'\\');
    WCHAR *slash = wcsrchr(workdir, L'/');
    if (slash && (!separator || slash > separator)) separator = slash;
    if (!separator) return FALSE;
    separator[1] = L'\0';
    swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" %ls", exe, argument);
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (!job) return FALSE;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    PROCESS_INFORMATION pi = { 0 };
    STARTUPINFOW si = { 0 };
    si.cb = sizeof(si);
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
            !CreateProcessW(exe, command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, workdir, &si, &pi)) {
        CloseHandle(job);
        return FALSE;
    }
    BOOL ok = AssignProcessToJobObject(job, pi.hProcess) && ResumeThread(pi.hThread) != (DWORD)-1;
    if (!ok) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
        CloseHandle(job);
    } else {
        *out_job = job;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

/* A second process restores the temporary setting if the controller dies. */
static int watchdog_main(HANDLE parent, HANDLE armed, HANDLE ready)
{
    if (!SetEvent(ready)) return 2;
    CloseHandle(ready);
    if (WaitForSingleObject(parent, INFINITE) != WAIT_OBJECT_0) return 3;
    if (WaitForSingleObject(armed, 0) == WAIT_OBJECT_0) {
        for (unsigned i = 0; i < 60; ++i) {
            BOOL active = FALSE;
            if ((get_saver_active(&active) && active) || set_saver_active(TRUE)) break;
            Sleep(1000);
        }
    }
    CloseHandle(parent);
    CloseHandle(armed);
    return 0;
}

static BOOL launch_watchdog(void)
{
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE parent = NULL;
    HANDLE armed = CreateEventW(&sa, TRUE, FALSE, NULL);
    HANDLE ready = CreateEventW(&sa, TRUE, FALSE, NULL);
    WCHAR exe[MAX_PATH], command[MAX_PATH + 160];
    PROCESS_INFORMATION pi = { 0 };
    STARTUPINFOW si = { 0 };
    BOOL ok = FALSE;
    si.cb = sizeof(si);
    if (!armed || !ready || !DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(),
            GetCurrentProcess(), &parent, SYNCHRONIZE, TRUE, 0)) goto finish;
    DWORD length = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!length || length >= MAX_PATH) goto finish;
    swprintf(command, sizeof(command) / sizeof(command[0]),
        L"\"%ls\" --watchdog %llu %llu %llu", exe,
        (unsigned long long)(uintptr_t)parent, (unsigned long long)(uintptr_t)armed,
        (unsigned long long)(uintptr_t)ready);
    if (!CreateProcessW(exe, command, NULL, NULL, TRUE, CREATE_NO_WINDOW,
            NULL, NULL, &si, &pi)) goto finish;
    CloseHandle(pi.hThread);
    HANDLE waits[] = { ready, pi.hProcess };
    if (WaitForMultipleObjects(2, waits, FALSE, 3000) != WAIT_OBJECT_0) goto finish;
    app.watchdog_event = armed;
    app.watchdog_process = pi.hProcess;
    ok = TRUE;
finish:
    if (parent) CloseHandle(parent);
    if (ready) CloseHandle(ready);
    if (!ok) {
        if (armed) CloseHandle(armed);
        if (pi.hProcess) CloseHandle(pi.hProcess);
    }
    return ok;
}

static const WCHAR *status_text(void)
{
    if (app.locked) return L"ロック中";
    if (app.saver_job) return L"強制起動中（Windows 自動起動抑制）";
    if (app.owns_suppression) return L"スクリーンセーバー抑制中";
    if (app.policy_blocked) return L"ポリシーにより抑制不可";
    if (app.suppress_error) return L"抑制できません（復旧機構・設定を確認）";
    if (!app.cfg.enabled) return L"ホットコーナー停止中";
    return L"待機中";
}

static void tray_update(DWORD action)
{
    NOTIFYICONDATAW nid = { 0 };
    nid.cbSize = sizeof(nid);
    nid.hWnd = app.hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_TRAY;
    const BOOL active = app.owns_suppression || app.saver_job != NULL;
    nid.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(active ? IDI_SAVERCORNER_ACTIVE : IDI_SAVERCORNER));
    if (!nid.hIcon) nid.hIcon = LoadIconW(NULL, active ? IDI_WARNING : IDI_APPLICATION);
    swprintf(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]), L"%ls: %ls", APP_NAME, status_text());
    if (Shell_NotifyIconW(action, &nid) && action == NIM_ADD) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
}

static void tray_notice(const WCHAR *message)
{
    NOTIFYICONDATAW nid = { 0 };
    nid.cbSize = sizeof(nid);
    nid.hWnd = app.hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    wcsncpy(nid.szInfoTitle, APP_NAME, 63);
    wcsncpy(nid.szInfo, message, 255);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void refresh_hotkey(void)
{
    if (app.hotkey_registered) UnregisterHotKey(app.hwnd, HOTKEY_ID);
    app.hotkey_registered = FALSE;
    if (app.cfg.hotkey) {
        app.hotkey_registered = RegisterHotKey(app.hwnd, HOTKEY_ID,
            MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, app.cfg.hotkey == 1 ? VK_F11 : VK_F12);
        if (!app.hotkey_registered)
            tray_notice(L"ホットキーを登録できません。他のアプリと競合している可能性があります。");
    }
}

static void start_saver(void)
{
    BOOL active = FALSE, running = FALSE, secure = TRUE;
    if (app.locked || app.suspended || app.saver_job || app.system_start_pending) return;
    BOOL running_known = SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &running, 0);
    if (running_known && running) return;
    app.manual = FALSE;
    app.block_suppress = TRUE;
    /* A password-protected or policy-managed saver must run through Windows.
       Direct /s launch would not preserve the Windows secure-saver semantics. */
    if (enforced_policy() || !SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &secure, 0) || secure) {
        if (!restore_saver() || !get_saver_active(&active) || !active) {
            tray_notice(L"Windowsの設定でスクリーンセーバーを有効にしてください。");
            return;
        }
        app.system_start_pending = TRUE;
        app.system_start_seen = FALSE;
        app.system_start_time = GetTickCount64();
        DefWindowProcW(app.hwnd, WM_SYSCOMMAND, SC_SCREENSAVE, 0);
        return;
    }
    WCHAR path[MAX_PATH];
    if (!running_known) {
        restore_saver();
        tray_notice(L"実行中のスクリーンセーバーを確認できないため、起動を中止しました。");
        return;
    }
    if (!configured_saver(path, MAX_PATH)) {
        restore_saver();
        tray_notice(L"Windowsに有効なスクリーンセーバー（.scr）を設定してください。");
        return;
    }
    /* Disable Windows' automatic launch BEFORE starting our own process. */
    if (!suppress_saver() || !get_saver_active(&active) || active) {
        restore_saver();
        tray_notice(L"自動起動を抑制できないため、多重起動防止のため起動を中止しました。");
        return;
    }
    if (!SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &running, 0) || running) {
        restore_saver();
        return;
    }
    if (!launch_managed_process(path, L"/s", &app.saver_job)) {
        restore_saver();
        tray_notice(L"スクリーンセーバーの起動またはプロセス監視の確立に失敗しました。");
        return;
    }
    tray_update(NIM_MODIFY);
}

static void poll_corners(void)
{
    if (app.saver_job) {
        BOOL running = FALSE;
        if (job_active(app.saver_job, &running) && running) {
            /* Never release the suppression because of pointer movement while the saver is running. */
            BOOL active = FALSE;
            if ((app.owns_suppression && (!app.watchdog_process ||
                    WaitForSingleObject(app.watchdog_process, 0) != WAIT_TIMEOUT)) ||
                    !get_saver_active(&active) || (active && enforced_policy()) ||
                    (active && !suppress_saver()) ||
                    (active && !set_saver_active(FALSE))) {
                close_saver_job();
                restore_saver();
                tray_notice(L"自動起動抑制を維持できないため、強制起動を終了しました。");
            } else {
                return;
            }
        }
        close_saver_job();
        restore_saver();
        app.start_latched = TRUE;
        app.start_tracking = FALSE;
        app.block_suppress = TRUE;
        tray_update(NIM_MODIFY);
    }
    if (app.system_start_pending) {
        BOOL running = FALSE;
        if (SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &running, 0) && running) {
            app.system_start_seen = TRUE;
            return;
        }
        if (!app.system_start_seen && GetTickCount64() - app.system_start_time < 5000) return;
        app.system_start_pending = FALSE;
        app.start_latched = TRUE;
        app.start_tracking = FALSE;
        app.block_suppress = TRUE;
    }
    POINT pt;
    MONITORINFO mi = { 0 };
    BOOL suppress = FALSE, start = FALSE;
    const BOOL old_owned = app.owns_suppression;
    const BOOL old_policy = app.policy_blocked;
    const BOOL old_error = app.suppress_error;
    mi.cbSize = sizeof(mi);
    if (!app.locked && !app.suspended && app.cfg.enabled && GetCursorPos(&pt)) {
        HMONITOR monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONULL);
        if (monitor && GetMonitorInfoW(monitor, &mi) &&
                (app.cfg.all_monitors || (mi.dwFlags & MONITORINFOF_PRIMARY))) {
            suppress = point_in_corner(pt, mi.rcMonitor, app.cfg.suppress_corner);
            start = point_in_corner(pt, mi.rcMonitor, app.cfg.start_corner);
        }
    }
    if (!suppress) app.block_suppress = FALSE;
    if (!start) {
        app.start_tracking = FALSE;
        app.start_latched = FALSE;
    } else if (!app.start_tracking) {
        app.start_tracking = TRUE;
        app.start_since = GetTickCount64();
    } else if (!app.start_latched && GetTickCount64() - app.start_since >= app.cfg.dwell_ms) {
        app.start_latched = TRUE;
        start_saver();
    }

    BOOL desired = !app.locked && !app.suspended && (app.manual || (suppress && !app.block_suppress));
    if (desired) {
        if (!app.owns_suppression && !app.policy_blocked && !app.suppress_error) suppress_saver();
    } else {
        restore_saver();
        app.policy_blocked = FALSE;
        app.suppress_error = FALSE;
    }
    if (old_owned != app.owns_suppression || old_policy != app.policy_blocked || old_error != app.suppress_error)
        tray_update(NIM_MODIFY);
}

static void add_corner_menu(HMENU menu, UINT base, int current)
{
    for (int i = CORNER_NONE; i <= CORNER_BR; ++i)
        AppendMenuW(menu, MF_STRING | ((i == current) ? MF_CHECKED : 0), base + (UINT)i, corner_names[i]);
}

static void show_menu(void)
{
    HMENU menu = CreatePopupMenu();
    HMENU suppress = CreatePopupMenu(), start = CreatePopupMenu();
    HMENU dwell = CreatePopupMenu(), hotkey = CreatePopupMenu();
    if (!menu || !suppress || !start || !dwell || !hotkey) {
        if (menu) DestroyMenu(menu);
        if (suppress) DestroyMenu(suppress);
        if (start) DestroyMenu(start);
        if (dwell) DestroyMenu(dwell);
        if (hotkey) DestroyMenu(hotkey);
        return;
    }
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, status_text());
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | ((app.saver_job || app.system_start_pending) ? MF_GRAYED : 0), CMD_START, L"今すぐスクリーンセーバー起動");
    AppendMenuW(menu, MF_STRING | (app.manual ? MF_CHECKED : 0), CMD_MANUAL, L"手動抑制（解除まで）");
    AppendMenuW(menu, MF_STRING | (app.cfg.enabled ? MF_CHECKED : 0), CMD_ENABLED, L"ホットコーナーを有効にする");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    add_corner_menu(suppress, CMD_SUPPRESS_BASE, app.cfg.suppress_corner);
    add_corner_menu(start, CMD_START_BASE, app.cfg.start_corner);
    for (unsigned i = 0; i < sizeof(dwell_values) / sizeof(dwell_values[0]); ++i) {
        WCHAR label[32];
        swprintf(label, 32, L"%u ms", dwell_values[i]);
        AppendMenuW(dwell, MF_STRING | (app.cfg.dwell_ms == dwell_values[i] ? MF_CHECKED : 0), CMD_DWELL_BASE + i, label);
    }
    const WCHAR *keys[] = { L"なし", L"Ctrl + Alt + F11", L"Ctrl + Alt + F12" };
    for (unsigned i = 0; i < 3; ++i)
        AppendMenuW(hotkey, MF_STRING | (app.cfg.hotkey == (int)i ? MF_CHECKED : 0), CMD_HOTKEY_BASE + i, keys[i]);
    if (app.cfg.hotkey && !app.hotkey_registered)
        AppendMenuW(hotkey, MF_STRING | MF_GRAYED, 0, L"現在の登録に失敗しています");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)suppress, L"抑制コーナー");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)start, L"起動コーナー");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)dwell, L"起動までの滞在時間");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)hotkey, L"即時起動ホットキー");
    AppendMenuW(menu, MF_STRING | (app.cfg.all_monitors ? MF_CHECKED : 0), CMD_MONITORS, L"すべてのモニターを対象にする");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, CMD_ABOUT, L"SaverCorner について");
    AppendMenuW(menu, MF_STRING, CMD_EXIT, L"終了");
    POINT pt;
    if (GetCursorPos(&pt)) {
        SetForegroundWindow(app.hwnd);
        UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
            pt.x, pt.y, 0, app.hwnd, NULL);
        PostMessageW(app.hwnd, WM_NULL, 0, 0);
        if (command) PostMessageW(app.hwnd, WM_COMMAND, command, 0);
    }
    DestroyMenu(menu);
}

static void handle_command(UINT command)
{
    if (command == CMD_START) { start_saver(); return; }
    if (command == CMD_MANUAL) {
        if (app.saver_job || app.system_start_pending) return;
        app.manual = !app.manual;
        if (!app.manual) { app.block_suppress = TRUE; restore_saver(); }
        app.policy_blocked = FALSE;
        app.suppress_error = FALSE;
        poll_corners();
    } else if (command == CMD_ENABLED) {
        app.cfg.enabled = !app.cfg.enabled;
        app.start_tracking = FALSE;
        app.start_latched = FALSE;
        poll_corners();
    } else if (command == CMD_MONITORS) {
        app.cfg.all_monitors = !app.cfg.all_monitors;
    } else if (command >= CMD_SUPPRESS_BASE && command <= CMD_SUPPRESS_BASE + CORNER_BR) {
        app.cfg.suppress_corner = (int)(command - CMD_SUPPRESS_BASE);
        if (app.cfg.suppress_corner != CORNER_NONE && app.cfg.suppress_corner == app.cfg.start_corner)
            app.cfg.start_corner = CORNER_NONE;
    } else if (command >= CMD_START_BASE && command <= CMD_START_BASE + CORNER_BR) {
        app.cfg.start_corner = (int)(command - CMD_START_BASE);
        if (app.cfg.start_corner != CORNER_NONE && app.cfg.start_corner == app.cfg.suppress_corner)
            app.cfg.suppress_corner = CORNER_NONE;
        app.start_tracking = FALSE;
        app.start_latched = FALSE;
    } else if (command >= CMD_DWELL_BASE && command < CMD_DWELL_BASE + sizeof(dwell_values) / sizeof(dwell_values[0])) {
        app.cfg.dwell_ms = dwell_values[command - CMD_DWELL_BASE];
        app.start_tracking = FALSE;
    } else if (command >= CMD_HOTKEY_BASE && command <= CMD_HOTKEY_BASE + 2) {
        app.cfg.hotkey = (int)(command - CMD_HOTKEY_BASE);
        refresh_hotkey();
    } else if (command == CMD_ABOUT) {
        MessageBoxW(app.hwnd,
            APP_NAME L" " APP_VERSION L"\nWindows 11 x64 / C + Win32 API\n\n"
            L"ホットコーナーとホットキーによるスクリーンセーバー制御。\n"
            L"抑制は一時的で、電源・スリープ設定は変更しません。\n"
            L"旧製品とは独立した新規実装です。",
            APP_NAME, MB_OK | MB_ICONINFORMATION);
        return;
    } else if (command == CMD_EXIT) { DestroyWindow(app.hwnd); return; }
    else return;
    save_settings();
    poll_corners();
    tray_update(NIM_MODIFY);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (app.taskbar_created && msg == app.taskbar_created) { tray_update(NIM_ADD); return 0; }
    switch (msg) {
    case WM_TIMER: if (wp == TIMER_POLL) poll_corners(); return 0;
    case WM_HOTKEY: if (wp == HOTKEY_ID) start_saver(); return 0;
    case WM_TRAY:
        if (LOWORD(lp) == WM_CONTEXTMENU || LOWORD(lp) == WM_RBUTTONUP ||
                LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT) show_menu();
        return 0;
    case WM_COMMAND: handle_command(LOWORD(wp)); return 0;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK || wp == WTS_SESSION_LOGOFF || wp == WTS_CONSOLE_DISCONNECT || wp == WTS_REMOTE_DISCONNECT) {
            app.locked = TRUE;
            app.manual = FALSE;
            close_saver_job();
            restore_saver();
        } else if (wp == WTS_SESSION_UNLOCK || wp == WTS_CONSOLE_CONNECT || wp == WTS_REMOTE_CONNECT) {
            app.locked = FALSE;
            app.block_suppress = TRUE;
            app.start_latched = TRUE;
            app.start_tracking = FALSE;
        }
        tray_update(NIM_MODIFY);
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMSUSPEND) {
            app.suspended = TRUE; app.manual = FALSE; close_saver_job(); restore_saver();
        } else if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
            app.suspended = FALSE; app.block_suppress = TRUE; app.start_latched = TRUE;
        }
        return TRUE;
    case WM_QUERYENDSESSION: app.suspended = TRUE; app.manual = FALSE; close_saver_job(); restore_saver(); return TRUE;
    case WM_ENDSESSION:
        if (wp) { app.manual = FALSE; restore_saver(); }
        else { app.suspended = FALSE; app.block_suppress = TRUE; }
        return 0;
    case WM_CLOSE: DestroyWindow(hwnd); return 0;
    case WM_DESTROY:
        KillTimer(hwnd, TIMER_POLL);
        if (app.hotkey_registered) UnregisterHotKey(hwnd, HOTKEY_ID);
        WTSUnRegisterSessionNotification(hwnd);
        close_saver_job();
        restore_saver();
        tray_update(NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static int self_test(void)
{
    RECT r = { -1920, -200, 0, 880 };
    if (!point_in_corner((POINT){-1920, -200}, r, CORNER_TL)) return 1;
    if (!point_in_corner((POINT){-1, -200}, r, CORNER_TR)) return 2;
    if (!point_in_corner((POINT){-1920, 879}, r, CORNER_BL)) return 3;
    if (!point_in_corner((POINT){-1, 879}, r, CORNER_BR)) return 4;
    if (point_in_corner((POINT){0, 879}, r, CORNER_BR)) return 5;
    if (point_in_corner((POINT){-1917, -200}, r, CORNER_TL)) return 6;
    if (point_in_corner((POINT){-1920, -200}, r, CORNER_NONE)) return 7;
    struct settings cfg = { CORNER_TR, CORNER_TR, 42, 9, TRUE, TRUE };
    normalize_settings(&cfg);
    if (cfg.start_corner != CORNER_NONE || cfg.dwell_ms != 1000 || cfg.hotkey != 2) return 8;
    WCHAR path[MAX_PATH];
    if (!normalize_saver_path(L"\"C:\\Program Files\\my saver.scr\"", path, MAX_PATH) ||
            wcscmp(path, L"C:\\Program Files\\my saver.scr") != 0) return 11;
    if (normalize_saver_path(L"other\\foo.scr", path, MAX_PATH) ||
            normalize_saver_path(L"C:\\foo.exe", path, MAX_PATH) ||
            normalize_saver_path(L"C:\\foo.scr /s", path, MAX_PATH)) return 12;
    WCHAR exe[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!length || length >= MAX_PATH || !launch_managed_process(exe, L"--test-child", &app.saver_job)) return 13;
    BOOL running = FALSE;
    if (!job_active(app.saver_job, &running) || !running) return 14;
    ULONGLONG started = GetTickCount64();
    do {
        Sleep(50);
        if (!job_active(app.saver_job, &running)) return 15;
    } while (running && GetTickCount64() - started < 5000);
    if (running) return 16;
    close_saver_job();
    /* Exercise the real watchdog launch/ready handshake without arming it. */
    if (!launch_watchdog()) return 9;
    if (WaitForSingleObject(app.watchdog_event, 0) != WAIT_TIMEOUT) return 10;
    CloseHandle(app.watchdog_event);
    CloseHandle(app.watchdog_process);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show)
{
    (void)previous; (void)command_line; (void)show;
    int argc;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    if (argc == 2 && wcscmp(argv[1], L"--self-test") == 0) { LocalFree(argv); return self_test(); }
    if (argc == 2 && wcscmp(argv[1], L"--test-child") == 0) { LocalFree(argv); Sleep(1000); return 0; }
    if (argc == 5 && wcscmp(argv[1], L"--watchdog") == 0) {
        HANDLE parent = (HANDLE)(uintptr_t)wcstoull(argv[2], NULL, 10);
        HANDLE armed = (HANDLE)(uintptr_t)wcstoull(argv[3], NULL, 10);
        HANDLE ready = (HANDLE)(uintptr_t)wcstoull(argv[4], NULL, 10);
        LocalFree(argv);
        return watchdog_main(parent, armed, ready);
    }
    LocalFree(argv);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\SaverCorner.Controller.01");
    if (!mutex) return 2;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        MessageBoxW(NULL, L"SaverCorner は既に起動しています。通知領域を確認してください。", APP_NAME, MB_ICONINFORMATION);
        return 0;
    }
    load_settings();
    app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = WINDOW_CLASS;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_SAVERCORNER));
    if (!RegisterClassW(&wc)) { CloseHandle(mutex); return 3; }
    app.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, APP_NAME, WS_OVERLAPPED,
        0, 0, 0, 0, NULL, NULL, instance, NULL);
    if (!app.hwnd) { CloseHandle(mutex); return 4; }
    if (!launch_watchdog()) app.suppress_error = TRUE;
    WTSRegisterSessionNotification(app.hwnd, NOTIFY_FOR_THIS_SESSION);
    tray_update(NIM_ADD);
    refresh_hotkey();
    if (!SetTimer(app.hwnd, TIMER_POLL, 100, NULL)) { DestroyWindow(app.hwnd); CloseHandle(mutex); return 5; }
    MSG msg;
    int result;
    while ((result = GetMessageW(&msg, NULL, 0, 0)) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    close_saver_job();
    restore_saver();
    if (app.watchdog_event) CloseHandle(app.watchdog_event);
    if (app.watchdog_process) CloseHandle(app.watchdog_process);
    CloseHandle(mutex);
    return result < 0 ? 6 : (int)msg.wParam;
}
