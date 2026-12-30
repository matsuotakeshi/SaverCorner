/* SPDX-License-Identifier: BSD-2-Clause */
/**
 * @file saver_corner.c
 * @brief Win32 tray controller for screen saver activation and temporary inhibition.
 * @note The controller state is owned by the GUI thread. The recovery watchdog is
 *       a separate process that communicates through inherited kernel handles.
 */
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
#include <string.h>
#include <wchar.h>
#include "resource.h"

#define APP_NAME L"SaverCorner"
#define APP_VERSION L"0.1.7"
#define AUTOSTART_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define WINDOW_CLASS L"SaverCorner.Controller.01"
#define WM_TRAY (WM_APP + 1)
#define TIMER_POLL 1
#define HOTKEY_ID 1
#define CORNER_PIXELS 3
#define POLL_INTERVAL_MS 100
#define SYSTEM_START_WAIT_MS 5000
#define WATCHDOG_READY_TIMEOUT_MS 3000
#define WATCHDOG_RESTORE_ATTEMPTS 60
#define WATCHDOG_RESTORE_INTERVAL_MS 1000
#define PROCESS_TERMINATION_WAIT_MS 2000

enum corner { CORNER_NONE, CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR };
enum command {
    CMD_START = 100,
    CMD_MANUAL,
    CMD_ENABLED,
    CMD_ABOUT,
    CMD_EXIT,
    CMD_SUPPRESS_BASE = 200,
    CMD_START_BASE = 210,
    CMD_DWELL_BASE = 220,
    CMD_HOTKEY_BASE = 230,
    CMD_MONITORS = 240,
    CMD_AUTOSTART
};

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
    struct settings config;
    WCHAR settings_path[MAX_PATH];
    BOOL diagnostic_enabled;
    BOOL owns_suppression;
    BOOL manual_suppression;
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
static const WCHAR *const corner_names[] = {L"なし", L"左上", L"右上", L"左下", L"右下"};
static const unsigned dwell_values[] = {500, 1000, 1500, 2000};

/**
 * @brief Test a point against one of the monitor's physical corner regions.
 * @param[in] point Position in screen coordinates, including negative coordinates.
 * @param[in] bounds Half-open monitor rectangle in the same coordinate space.
 * @param[in] corner One of the CORNER_* values; CORNER_NONE always returns FALSE.
 * @return TRUE if the point is inside the selected corner region.
 */
static BOOL point_in_corner(POINT point, RECT bounds, int corner) {
    if (corner == CORNER_NONE || point.x < bounds.left || point.x >= bounds.right ||
        point.y < bounds.top || point.y >= bounds.bottom) {
        return FALSE;
    }
    const BOOL left = point.x - bounds.left < CORNER_PIXELS;
    const BOOL right = bounds.right - 1 - point.x < CORNER_PIXELS;
    const BOOL top = point.y - bounds.top < CORNER_PIXELS;
    const BOOL bottom = bounds.bottom - 1 - point.y < CORNER_PIXELS;
    switch (corner) {
    case CORNER_TL:
        return left && top;
    case CORNER_TR:
        return right && top;
    case CORNER_BL:
        return left && bottom;
    case CORNER_BR:
        return right && bottom;
    default:
        return FALSE;
    }
}

/**
 * @brief Replace unsupported settings with defaults and resolve corner conflicts.
 * @param[in,out] config Non-NULL settings; stored values are normalized in place.
 */
static void normalize_settings(struct settings *config) {
    if (config->suppress_corner < CORNER_NONE || config->suppress_corner > CORNER_BR) {
        config->suppress_corner = CORNER_TL;
    }
    if (config->start_corner < CORNER_NONE || config->start_corner > CORNER_BR) {
        config->start_corner = CORNER_TR;
    }
    if (config->start_corner != CORNER_NONE && config->start_corner == config->suppress_corner) {
        config->start_corner = CORNER_NONE;
    }
    BOOL valid = FALSE;
    for (size_t i = 0; i < sizeof(dwell_values) / sizeof(dwell_values[0]); ++i) {
        if (config->dwell_ms == dwell_values[i]) {
            valid = TRUE;
        }
    }
    if (!valid) {
        config->dwell_ms = 1000;
    }
    if (config->hotkey < 0 || config->hotkey > 2) {
        config->hotkey = 2;
    }
}

static void load_settings(void) {
    app.config = (struct settings){CORNER_TL, CORNER_TR, 1000, 2, TRUE, TRUE};
    WCHAR dir[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH);
    if (!length || length >= MAX_PATH) {
        return;
    }
    if (length + wcslen(L"\\SaverCorner\\settings.ini") >= MAX_PATH) {
        return;
    }
    wcscat(dir, L"\\SaverCorner");
    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return;
    }
    swprintf(app.settings_path, MAX_PATH, L"%ls\\settings.ini", dir);
    app.config.suppress_corner =
        (int)GetPrivateProfileIntW(L"settings", L"suppress_corner", CORNER_TL, app.settings_path);
    app.config.start_corner =
        (int)GetPrivateProfileIntW(L"settings", L"start_corner", CORNER_TR, app.settings_path);
    app.config.dwell_ms =
        GetPrivateProfileIntW(L"settings", L"start_dwell_ms", 1000, app.settings_path);
    app.config.hotkey = (int)GetPrivateProfileIntW(L"settings", L"hotkey", 2, app.settings_path);
    app.config.all_monitors =
        GetPrivateProfileIntW(L"settings", L"all_monitors", 1, app.settings_path) != 0;
    app.config.enabled = GetPrivateProfileIntW(L"settings", L"enabled", 1, app.settings_path) != 0;
    normalize_settings(&app.config);
}

/* Record only launch decisions, not key presses, window titles or saver paths. */
static void log_start_diagnostic(const char *event, BOOL first, BOOL second, BOOL third,
                                 DWORD error) {
    if (!app.diagnostic_enabled || !app.settings_path[0]) {
        return;
    }
    WCHAR path[MAX_PATH];
    wcscpy(path, app.settings_path);
    WCHAR *name = wcsrchr(path, L'\\');
    if (!name || (size_t)(name - path) + wcslen(L"\\start-diagnostic.log") >= MAX_PATH) {
        return;
    }
    wcscpy(name + 1, L"start-diagnostic.log");
    FILE *file = _wfopen(path, L"a");
    if (!file) {
        return;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(file, "%04u-%02u-%02u %02u:%02u:%02u %s %d %d %d error=%lu\n", (unsigned)now.wYear,
            (unsigned)now.wMonth, (unsigned)now.wDay, (unsigned)now.wHour, (unsigned)now.wMinute,
            (unsigned)now.wSecond, event, (int)first, (int)second, (int)third,
            (unsigned long)error);
    fclose(file);
}

static void save_value(const WCHAR *key, unsigned value) {
    WCHAR buffer[32];
    if (!app.settings_path[0]) {
        return;
    }
    swprintf(buffer, 32, L"%u", value);
    WritePrivateProfileStringW(L"settings", key, buffer, app.settings_path);
}

static void save_settings(void) {
    save_value(L"suppress_corner", (unsigned)app.config.suppress_corner);
    save_value(L"start_corner", (unsigned)app.config.start_corner);
    save_value(L"start_dwell_ms", app.config.dwell_ms);
    save_value(L"hotkey", (unsigned)app.config.hotkey);
    save_value(L"all_monitors", (unsigned)app.config.all_monitors);
    save_value(L"enabled", (unsigned)app.config.enabled);
}

/**
 * @brief Read registration presence, not Windows' Startup apps enabled state.
 * @param[in] key_path HKCU subkey; tests supply an isolated non-Run subkey.
 * @param[out] registered Valid only when ERROR_SUCCESS is returned.
 */
static LSTATUS query_autostart(const WCHAR *key_path, BOOL *registered) {
    *registered = FALSE;
    HKEY key;
    LSTATUS result = RegOpenKeyExW(HKEY_CURRENT_USER, key_path, 0, KEY_QUERY_VALUE, &key);
    if (result == ERROR_FILE_NOT_FOUND) {
        return ERROR_SUCCESS;
    }
    if (result != ERROR_SUCCESS) {
        return result;
    }
    result = RegQueryValueExW(key, APP_NAME, NULL, NULL, NULL, NULL);
    RegCloseKey(key);
    if (result == ERROR_FILE_NOT_FOUND) {
        return ERROR_SUCCESS;
    }
    if (result == ERROR_SUCCESS) {
        *registered = TRUE;
    }
    return result;
}

/**
 * @brief Write the named registration or remove only that value if command is NULL.
 * @param[in] key_path HKCU subkey; tests never use the actual Run key.
 * @param[in] command Quoted absolute command line or NULL to unregister.
 */
static LSTATUS change_autostart(const WCHAR *key_path, const WCHAR *command) {
    HKEY key;
    LSTATUS result;
    if (command) {
        result = RegCreateKeyExW(HKEY_CURRENT_USER, key_path, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 KEY_SET_VALUE, NULL, &key, NULL);
    } else {
        result = RegOpenKeyExW(HKEY_CURRENT_USER, key_path, 0, KEY_SET_VALUE, &key);
        if (result == ERROR_FILE_NOT_FOUND) {
            return ERROR_SUCCESS;
        }
    }
    if (result != ERROR_SUCCESS) {
        return result;
    }
    if (command) {
        DWORD bytes = (DWORD)((wcslen(command) + 1) * sizeof(WCHAR));
        result = RegSetValueExW(key, APP_NAME, 0, REG_SZ, (const BYTE *)command, bytes);
    } else {
        result = RegDeleteValueW(key, APP_NAME);
        if (result == ERROR_FILE_NOT_FOUND) {
            result = ERROR_SUCCESS;
        }
    }
    RegCloseKey(key);
    return result;
}

/* Windows Run entries are limited to 260 command-line characters. */
static BOOL format_autostart_command(const WCHAR *path, WCHAR command[MAX_PATH + 1]) {
    const WCHAR suffix[] = L"\" --autostart";
    if (!path[0] || wcschr(path, L'"') || wcslen(path) + wcslen(suffix) + 1 > MAX_PATH) {
        return FALSE;
    }
    return swprintf(command, MAX_PATH + 1, L"\"%ls%ls", path, suffix) > 0;
}

static LSTATUS toggle_autostart(void) {
    BOOL registered;
    LSTATUS result = query_autostart(AUTOSTART_KEY, &registered);
    if (result != ERROR_SUCCESS) {
        return result;
    }
    if (registered) {
        return change_autostart(AUTOSTART_KEY, NULL);
    }
    WCHAR path[MAX_PATH];
    WCHAR command[MAX_PATH + 1];
    DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!length) {
        return GetLastError();
    }
    if (length >= MAX_PATH || !format_autostart_command(path, command)) {
        return ERROR_FILENAME_EXCED_RANGE;
    }
    return change_autostart(AUTOSTART_KEY, command);
}

/* Avoid overriding administrator-enforced screen saver settings. */
static BOOL enforced_policy(void) {
    static const WCHAR policy_path[] =
        L"Software\\Policies\\Microsoft\\Windows\\Control Panel\\Desktop";
    static const WCHAR *const values[] = {L"ScreenSaveActive", L"ScreenSaverIsSecure",
                                          L"ScreenSaveTimeOut", L"SCRNSAVE.EXE"};
    const HKEY roots[] = {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE};
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); ++i) {
        HKEY key;
        LSTATUS result = RegOpenKeyExW(roots[i], policy_path, 0, KEY_QUERY_VALUE, &key);
        if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND) {
            continue;
        }
        if (result != ERROR_SUCCESS) {
            return TRUE;
        }
        for (size_t j = 0; j < sizeof(values) / sizeof(values[0]); ++j) {
            result = RegQueryValueExW(key, values[j], NULL, NULL, NULL, NULL);
            if (result != ERROR_FILE_NOT_FOUND) {
                RegCloseKey(key);
                return TRUE;
            }
        }
        RegCloseKey(key);
    }
    return FALSE;
}

/* Secure, policy-managed and unverified configurations must remain Windows-managed. */
static BOOL requires_system_launch(BOOL policy, BOOL secure_known, BOOL secure) {
    return policy || !secure_known || secure;
}

static BOOL suppression_blocked(void) {
    BOOL policy = enforced_policy();
    BOOL secure = TRUE;
    BOOL secure_known = !policy && SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &secure, 0);
    return requires_system_launch(policy, secure_known, secure);
}

static BOOL get_saver_active(BOOL *active) {
    return SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, active, 0);
}

static BOOL set_saver_active(BOOL active) {
    /* No SPIF_UPDATEINIFILE: do not persist a change to the user profile. */
    return SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, (UINT)active, NULL, 0);
}

/**
 * @brief Restore the original enabled state only if this controller owns it.
 * @return TRUE if restoration is complete or not needed; FALSE leaves recovery armed.
 */
static BOOL restore_saver(void) {
    if (!app.owns_suppression) {
        return TRUE;
    }
    BOOL active = FALSE;
    if ((get_saver_active(&active) && active) || set_saver_active(TRUE)) {
        app.owns_suppression = FALSE;
        ResetEvent(app.watchdog_event);
        return TRUE;
    }
    return FALSE;
}

/**
 * @brief Temporarily inhibit Windows' automatic screen saver activation.
 * @return TRUE if inhibited already or successfully inhibited; FALSE on failure.
 * @note The watchdog is armed before changing the setting. An originally disabled
 *       saver is not owned by this controller and is not re-enabled on exit.
 */
static BOOL suppress_saver(void) {
    BOOL active = FALSE;
    if (suppression_blocked()) {
        app.policy_blocked = TRUE;
        app.manual_suppression = FALSE;
        restore_saver();
        return FALSE;
    }
    if (!app.watchdog_event || !app.watchdog_process ||
        WaitForSingleObject(app.watchdog_process, 0) != WAIT_TIMEOUT) {
        app.suppress_error = TRUE;
        restore_saver();
        return FALSE;
    }
    if (app.owns_suppression) {
        return TRUE;
    }
    if (!get_saver_active(&active)) {
        app.suppress_error = TRUE;
        return FALSE;
    }
    if (!active) {
        return TRUE;
    } /* The user already has the saver disabled. */
    if (!SetEvent(app.watchdog_event)) {
        app.suppress_error = TRUE;
        return FALSE;
    }
    if (!set_saver_active(FALSE)) {
        ResetEvent(app.watchdog_event);
        app.suppress_error = TRUE;
        return FALSE;
    }
    app.owns_suppression = TRUE;
    return TRUE;
}

/**
 * @brief Resolve a configured .scr path without searching PATH or invoking a shell.
 * @param[in] value Non-NULL, NUL-terminated configured filename.
 * @param[out] path Writable buffer; content must not be used when FALSE is returned.
 * @param[in] capacity Buffer capacity in WCHAR units, including the terminator.
 * @return TRUE when the path is valid and fits in the output buffer.
 */
static BOOL normalize_saver_path(const WCHAR *value, WCHAR *path, size_t capacity) {
    WCHAR name[MAX_PATH];
    size_t length = wcslen(value);
    if (length >= 2 && value[0] == L'"' && value[length - 1] == L'"') {
        ++value;
        length -= 2;
    }
    if (length < 5 || length >= MAX_PATH) {
        return FALSE;
    }
    wmemcpy(name, value, length);
    name[length] = L'\0';
    if (wcschr(name, L'"') || _wcsicmp(name + length - 4, L".scr") != 0) {
        return FALSE;
    }
    const BOOL absolute =
        (length >= 3 && name[1] == L':' && (name[2] == L'\\' || name[2] == L'/')) ||
        (length >= 2 && name[0] == L'\\' && name[1] == L'\\');
    if (absolute) {
        if (length >= capacity) {
            return FALSE;
        }
        wcscpy(path, name);
        return TRUE;
    }
    if (wcschr(name, L'\\') || wcschr(name, L'/') || wcschr(name, L':')) {
        return FALSE;
    }
    UINT dir_length = GetSystemDirectoryW(path, (UINT)capacity);
    if (!dir_length || dir_length >= capacity || dir_length + 1 + length >= capacity) {
        return FALSE;
    }
    wcscat(path, L"\\");
    wcscat(path, name);
    return TRUE;
}

/**
 * @brief Resolve the user's configured screen saver and verify that it is a file.
 * @param[out] path Writable buffer; content must not be used on failure.
 * @param[in] capacity Buffer capacity in WCHAR units, including the terminator.
 * @return TRUE if the configured .scr file exists.
 */
static BOOL configured_saver(WCHAR *path, size_t capacity) {
    WCHAR value[MAX_PATH];
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"SCRNSAVE.EXE",
                     RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, value, &bytes) != ERROR_SUCCESS) {
        return FALSE;
    }
    if (!normalize_saver_path(value, path, capacity)) {
        return FALSE;
    }
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

/**
 * @brief Query whether a managed process tree still has living members.
 * @param[in] job Borrowed, valid job object handle.
 * @param[out] active Updated only on success.
 * @return TRUE when the query succeeds, not necessarily when processes are active.
 */
static BOOL job_active(HANDLE job, BOOL *active) {
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info = {0};
    if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info, sizeof(info),
                                   NULL)) {
        return FALSE;
    }
    *active = info.ActiveProcesses != 0;
    return TRUE;
}

/* On controller termination, the managed saver and its descendants terminate too.
   The watchdog can then safely restore the Windows automatic saver setting. */
static void close_saver_job(void) {
    if (!app.saver_job) {
        return;
    }
    CloseHandle(app.saver_job);
    app.saver_job = NULL;
}

enum managed_launch_result {
    MANAGED_LAUNCH_FAILED,
    MANAGED_LAUNCH_STARTED,
    MANAGED_LAUNCH_FOREGROUND_DENIED
};

/**
 * @brief Start an executable suspended, assign it to a job object, and resume it.
 * @param[in] executable_path Absolute, NUL-terminated executable path.
 * @param[in] argument NUL-terminated argument text, controlled by this application.
 * @param[out] out_job Receives ownership of the job handle only on success.
 * @param[in] grant_foreground Optional foreground grant API (NULL skips the handoff in tests).
 * @return Started, failed, or foreground denied with the suspended child confirmed terminated.
 * @note The caller closes the job handle to terminate remaining managed processes.
 */
static enum managed_launch_result launch_managed_process(const WCHAR *executable_path,
                                                         const WCHAR *argument, HANDLE *out_job,
                                                         BOOL(WINAPI *grant_foreground)(DWORD)) {
    WCHAR command[2 * MAX_PATH];
    WCHAR working_directory[MAX_PATH];
    if (wcslen(executable_path) >= MAX_PATH ||
        wcslen(executable_path) + wcslen(argument) + 4 >= 2 * MAX_PATH) {
        return MANAGED_LAUNCH_FAILED;
    }
    wcscpy(working_directory, executable_path);
    WCHAR *separator = wcsrchr(working_directory, L'\\');
    WCHAR *slash = wcsrchr(working_directory, L'/');
    if (slash && (!separator || slash > separator)) {
        separator = slash;
    }
    if (!separator) {
        return MANAGED_LAUNCH_FAILED;
    }
    separator[1] = L'\0';
    swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" %ls", executable_path,
             argument);
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (!job) {
        return MANAGED_LAUNCH_FAILED;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    PROCESS_INFORMATION process_info = {0};
    STARTUPINFOW startup_info = {0};
    startup_info.cb = sizeof(startup_info);
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !CreateProcessW(executable_path, command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL,
                        working_directory, &startup_info, &process_info)) {
        CloseHandle(job);
        return MANAGED_LAUNCH_FAILED;
    }
    enum managed_launch_result result = MANAGED_LAUNCH_FAILED;
    if (AssignProcessToJobObject(job, process_info.hProcess)) {
        result = MANAGED_LAUNCH_STARTED;
    }
    if (result == MANAGED_LAUNCH_STARTED && grant_foreground) {
        /* A permitted foreground process may explicitly hand off to its child.
           Respect Windows' refusal; never alter foreground-lock settings. */
        BOOL granted = grant_foreground(process_info.dwProcessId);
        DWORD error = granted ? ERROR_SUCCESS : GetLastError();
        log_start_diagnostic("foreground-grant granted unused unused", granted, FALSE, FALSE,
                             error);
        if (!granted) {
            result = MANAGED_LAUNCH_FOREGROUND_DENIED;
        }
    }
    if (result == MANAGED_LAUNCH_STARTED && ResumeThread(process_info.hThread) == (DWORD)-1) {
        result = MANAGED_LAUNCH_FAILED;
    }
    if (result != MANAGED_LAUNCH_STARTED) {
        TerminateProcess(process_info.hProcess, 1);
        DWORD wait = WaitForSingleObject(process_info.hProcess, PROCESS_TERMINATION_WAIT_MS);
        if (result == MANAGED_LAUNCH_FOREGROUND_DENIED) {
            BOOL stopped = wait == WAIT_OBJECT_0;
            DWORD stop_error = wait == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
            log_start_diagnostic("foreground-fallback child-stopped unused unused", stopped, FALSE,
                                 FALSE, stopped ? ERROR_SUCCESS : stop_error);
            if (!stopped) {
                /* Never request a second launch unless the first child is confirmed dead. */
                result = MANAGED_LAUNCH_FAILED;
            }
        }
        CloseHandle(job);
    } else {
        *out_job = job;
    }
    CloseHandle(process_info.hThread);
    CloseHandle(process_info.hProcess);
    return result;
}

/**
 * @brief Run the independent recovery watchdog until the controller terminates.
 * @param[in] parent Inherited process synchronization handle.
 * @param[in] armed Inherited event indicating controller-owned suppression.
 * @param[in] ready Inherited event to confirm watchdog startup.
 * @return Process exit code; nonzero indicates a failed handshake or wait.
 * @note These handles are owned by this child process and are closed explicitly
 *       on the normal path or by process termination on failure.
 */
static int watchdog_main(HANDLE parent, HANDLE armed, HANDLE ready) {
    if (!SetEvent(ready)) {
        return 2;
    }
    CloseHandle(ready);
    if (WaitForSingleObject(parent, INFINITE) != WAIT_OBJECT_0) {
        return 3;
    }
    if (WaitForSingleObject(armed, 0) == WAIT_OBJECT_0) {
        for (unsigned i = 0; i < WATCHDOG_RESTORE_ATTEMPTS; ++i) {
            BOOL active = FALSE;
            if ((get_saver_active(&active) && active) || set_saver_active(TRUE)) {
                break;
            }
            Sleep(WATCHDOG_RESTORE_INTERVAL_MS);
        }
    }
    CloseHandle(parent);
    CloseHandle(armed);
    return 0;
}

/**
 * @brief Start the recovery watchdog and wait for its readiness event.
 * @return TRUE if the controller receives ownership of the watchdog event and process.
 * @note Only the successfully established handles are published to application state.
 */
static BOOL launch_watchdog(void) {
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, TRUE};
    HANDLE parent = NULL;
    HANDLE armed = CreateEventW(&attributes, TRUE, FALSE, NULL);
    HANDLE ready = CreateEventW(&attributes, TRUE, FALSE, NULL);
    WCHAR executable_path[MAX_PATH];
    WCHAR command[MAX_PATH + 160];
    PROCESS_INFORMATION process_info = {0};
    STARTUPINFOW startup_info = {0};
    BOOL ok = FALSE;
    startup_info.cb = sizeof(startup_info);
    if (!armed || !ready ||
        !DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &parent,
                         SYNCHRONIZE, TRUE, 0)) {
        goto finish;
    }
    DWORD length = GetModuleFileNameW(NULL, executable_path, MAX_PATH);
    if (!length || length >= MAX_PATH) {
        goto finish;
    }
    swprintf(command, sizeof(command) / sizeof(command[0]), L"\"%ls\" --watchdog %llu %llu %llu",
             executable_path, (unsigned long long)(uintptr_t)parent,
             (unsigned long long)(uintptr_t)armed, (unsigned long long)(uintptr_t)ready);
    if (!CreateProcessW(executable_path, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL,
                        &startup_info, &process_info)) {
        goto finish;
    }
    CloseHandle(process_info.hThread);
    HANDLE waits[] = {ready, process_info.hProcess};
    if (WaitForMultipleObjects(2, waits, FALSE, WATCHDOG_READY_TIMEOUT_MS) != WAIT_OBJECT_0) {
        goto finish;
    }
    app.watchdog_event = armed;
    app.watchdog_process = process_info.hProcess;
    ok = TRUE;
finish:
    if (parent) {
        CloseHandle(parent);
    }
    if (ready) {
        CloseHandle(ready);
    }
    if (!ok) {
        if (armed) {
            CloseHandle(armed);
        }
        if (process_info.hProcess) {
            CloseHandle(process_info.hProcess);
        }
    }
    return ok;
}

static const WCHAR *status_text(void) {
    if (app.locked) {
        return L"ロック中";
    }
    if (app.saver_job) {
        return L"強制起動中（Windows 自動起動抑制）";
    }
    if (app.owns_suppression) {
        return L"スクリーンセーバー抑制中";
    }
    if (app.policy_blocked) {
        return L"保護設定・ポリシーにより抑制不可";
    }
    if (app.suppress_error) {
        return L"抑制できません（復旧機構・設定を確認）";
    }
    if (!app.config.enabled) {
        return L"ホットコーナー停止中";
    }
    return L"待機中";
}

static void tray_update(DWORD action) {
    NOTIFYICONDATAW notification = {0};
    notification.cbSize = sizeof(notification);
    notification.hWnd = app.hwnd;
    notification.uID = 1;
    notification.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    notification.uCallbackMessage = WM_TRAY;
    const BOOL active = app.owns_suppression || app.saver_job != NULL;
    notification.hIcon =
        LoadIconW(GetModuleHandleW(NULL),
                  MAKEINTRESOURCEW(active ? IDI_SAVERCORNER_ACTIVE : IDI_SAVERCORNER));
    if (!notification.hIcon) {
        notification.hIcon = LoadIconW(NULL, active ? IDI_WARNING : IDI_APPLICATION);
    }
    swprintf(notification.szTip, sizeof(notification.szTip) / sizeof(notification.szTip[0]),
             L"%ls: %ls", APP_NAME, status_text());
    if (Shell_NotifyIconW(action, &notification) && action == NIM_ADD) {
        notification.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &notification);
    }
}

static void tray_notice(const WCHAR *message) {
    NOTIFYICONDATAW notification = {0};
    notification.cbSize = sizeof(notification);
    notification.hWnd = app.hwnd;
    notification.uID = 1;
    notification.uFlags = NIF_INFO;
    notification.dwInfoFlags = NIIF_INFO;
    wcsncpy(notification.szInfoTitle, APP_NAME, 63);
    wcsncpy(notification.szInfo, message, 255);
    Shell_NotifyIconW(NIM_MODIFY, &notification);
}

static void refresh_hotkey(void) {
    if (app.hotkey_registered) {
        UnregisterHotKey(app.hwnd, HOTKEY_ID);
    }
    app.hotkey_registered = FALSE;
    if (app.config.hotkey) {
        app.hotkey_registered =
            RegisterHotKey(app.hwnd, HOTKEY_ID, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,
                           app.config.hotkey == 1 ? VK_F11 : VK_F12);
        if (!app.hotkey_registered) {
            tray_notice(L"ホットキーを登録できません。他のアプリと競合している可能性があります。");
        }
    }
}

enum system_start_action {
    SYSTEM_START_REQUEST,
    SYSTEM_START_ALREADY_RUNNING,
    SYSTEM_START_UNKNOWN
};

static enum system_start_action system_start_action(BOOL fallback, BOOL known, BOOL running) {
    if (known && running) {
        return SYSTEM_START_ALREADY_RUNNING;
    }
    if (fallback && !known) {
        return SYSTEM_START_UNKNOWN;
    }
    return SYSTEM_START_REQUEST;
}

/**
 * @brief Restore automatic activation and request Windows-managed saver activation.
 * @param[in] fallback TRUE when the suspended direct-start child was cancelled and reaped.
 * @note Never re-enable a saver disabled by the user, or request a second start when
 *       Windows already reports a running saver. Fallback also requires a known running state.
 */
static void start_system_saver(BOOL fallback) {
    BOOL active = FALSE;
    if (!restore_saver() || !get_saver_active(&active) || !active) {
        log_start_diagnostic("system-start-blocked fallback unused unused", fallback, FALSE, FALSE,
                             0);
        tray_notice(L"Windowsの設定でスクリーンセーバーを有効にしてください。");
        return;
    }
    BOOL running = FALSE;
    BOOL known = SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &running, 0);
    enum system_start_action action = system_start_action(fallback, known, running);
    if (action == SYSTEM_START_UNKNOWN) {
        log_start_diagnostic("system-start-unknown fallback unused unused", fallback, FALSE, FALSE,
                             GetLastError());
        tray_notice(L"実行中のスクリーンセーバーを確認できないため、起動を中止しました。");
        return;
    }
    app.system_start_pending = TRUE;
    app.system_start_seen = action == SYSTEM_START_ALREADY_RUNNING;
    app.system_start_time = GetTickCount64();
    if (app.system_start_seen) {
        log_start_diagnostic("system-already-running fallback unused unused", fallback, FALSE,
                             FALSE, 0);
        return;
    }
    log_start_diagnostic("system-launch fallback unused unused", fallback, FALSE, FALSE, 0);
    DefWindowProcW(app.hwnd, WM_SYSCOMMAND, SC_SCREENSAVE, 0);
}

/**
 * @brief Request a screen saver start while preventing overlapping requests.
 * @param[in] source Constant diagnostic label identifying the start trigger.
 * @note Secure or administrator-managed savers use the system command. Other
 *       savers are directly managed only after automatic activation is inhibited.
 */
static void start_saver(const char *source) {
    BOOL active = FALSE;
    BOOL running = FALSE;
    BOOL secure = TRUE;
    if (app.locked || app.suspended || app.saver_job || app.system_start_pending) {
        return;
    }
    BOOL running_known = SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &running, 0);
    if (running_known && running) {
        return;
    }
    log_start_diagnostic(source, FALSE, FALSE, FALSE, 0);
    app.manual_suppression = FALSE;
    app.block_suppress = TRUE;
    /* A password-protected or policy-managed saver must run through Windows.
       Direct /s launch would not preserve the Windows secure-saver semantics. */
    BOOL policy = enforced_policy();
    BOOL secure_known = !policy && SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &secure, 0);
    DWORD secure_error = !policy && !secure_known ? GetLastError() : ERROR_SUCCESS;
    log_start_diagnostic("route policy secure-known secure", policy, secure_known, secure,
                         secure_error);
    if (requires_system_launch(policy, secure_known, secure)) {
        start_system_saver(FALSE);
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
    log_start_diagnostic("managed-launch unused unused unused", FALSE, FALSE, FALSE, 0);
    enum managed_launch_result result =
        launch_managed_process(path, L"/s", &app.saver_job, AllowSetForegroundWindow);
    if (result == MANAGED_LAUNCH_FOREGROUND_DENIED) {
        start_system_saver(TRUE);
        return;
    }
    if (result != MANAGED_LAUNCH_STARTED) {
        restore_saver();
        tray_notice(L"スクリーンセーバーの起動またはプロセス監視の確立に失敗しました。");
        return;
    }
    tray_update(NIM_MODIFY);
}

static void start_saver_from_corner(void) {
    start_saver("start-corner unused unused unused");
}

static void apply_corner_suppression(BOOL suppress) {
    BOOL desired = !app.locked && !app.suspended &&
                   (app.manual_suppression || (suppress && !app.block_suppress));
    if (desired && !app.policy_blocked && !app.suppress_error) {
        suppress_saver();
    } else {
        restore_saver();
        if (!desired) {
            app.policy_blocked = FALSE;
            app.suppress_error = FALSE;
        }
    }
}

/**
 * @brief Process one idle corner sample and hand off to a newly started saver.
 * @param[in] suppress Whether the pointer is in the suppression corner.
 * @param[in] start Whether the pointer is in the start corner.
 * @param[in] now_ms Current monotonic tick count in milliseconds.
 * @param[in] request_start Non-NULL callback that attempts to start the saver.
 * @param[in] update_suppression Non-NULL callback for ordinary corner suppression.
 * @return TRUE if ordinary corner processing completed; FALSE if a saver session owns this tick.
 * @note A successful start takes ownership immediately, before the ordinary corner logic
 *       can restore automatic activation. A failed start leaves ordinary processing enabled.
 */
static BOOL poll_idle_corners(BOOL suppress, BOOL start, ULONGLONG now_ms,
                              void (*request_start)(void), void (*update_suppression)(BOOL)) {
    if (!suppress) {
        app.block_suppress = FALSE;
    }
    if (!start) {
        app.start_tracking = FALSE;
        app.start_latched = FALSE;
    } else if (!app.start_tracking) {
        app.start_tracking = TRUE;
        app.start_since = now_ms;
    } else if (!app.start_latched && now_ms - app.start_since >= app.config.dwell_ms) {
        app.start_latched = TRUE;
        request_start();
    }

    /* The same tick that launches a saver must not release its suppression. */
    if (app.saver_job || app.system_start_pending) {
        return FALSE;
    }
    update_suppression(suppress);
    return TRUE;
}

/**
 * @brief Advance process supervision, corner detection, and temporary suppression.
 * @note Called only on the GUI thread. A start handoff ends the current polling tick.
 */
static void poll_corners(void) {
    if (app.saver_job) {
        BOOL running = FALSE;
        if (job_active(app.saver_job, &running) && running) {
            /* Keep suppression independent of pointer movement during the
               managed saver session. */
            BOOL active = FALSE;
            if (suppression_blocked() ||
                (app.owns_suppression &&
                 (!app.watchdog_process ||
                  WaitForSingleObject(app.watchdog_process, 0) != WAIT_TIMEOUT)) ||
                !get_saver_active(&active) || (active && !suppress_saver()) ||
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
        BOOL known = SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &running, 0);
        if (known && running) {
            if (!app.system_start_seen) {
                log_start_diagnostic("system-start-observed unused unused unused", FALSE, FALSE,
                                     FALSE, 0);
            }
            app.system_start_seen = TRUE;
            return;
        }
        if (app.system_start_seen && !known) {
            return;
        }
        if (!app.system_start_seen &&
            GetTickCount64() - app.system_start_time < SYSTEM_START_WAIT_MS) {
            return;
        }
        log_start_diagnostic("system-start-finished seen status-known unused",
                             app.system_start_seen, known, FALSE, 0);
        app.system_start_pending = FALSE;
        app.start_latched = TRUE;
        app.start_tracking = FALSE;
        app.block_suppress = TRUE;
    }
    POINT point;
    MONITORINFO monitor_info = {0};
    BOOL suppress = FALSE;
    BOOL start = FALSE;
    const BOOL old_owned = app.owns_suppression;
    const BOOL old_policy = app.policy_blocked;
    const BOOL old_error = app.suppress_error;
    monitor_info.cbSize = sizeof(monitor_info);
    if (!app.locked && !app.suspended && app.config.enabled && GetCursorPos(&point)) {
        HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONULL);
        if (monitor && GetMonitorInfoW(monitor, &monitor_info) &&
            (app.config.all_monitors || (monitor_info.dwFlags & MONITORINFOF_PRIMARY))) {
            suppress = point_in_corner(point, monitor_info.rcMonitor, app.config.suppress_corner);
            start = point_in_corner(point, monitor_info.rcMonitor, app.config.start_corner);
        }
    }
    if (!poll_idle_corners(suppress, start, GetTickCount64(), start_saver_from_corner,
                           apply_corner_suppression)) {
        return;
    }
    if (old_owned != app.owns_suppression || old_policy != app.policy_blocked ||
        old_error != app.suppress_error) {
        tray_update(NIM_MODIFY);
    }
}

static void add_corner_menu(HMENU menu, UINT base, int current) {
    for (int i = CORNER_NONE; i <= CORNER_BR; ++i) {
        AppendMenuW(menu, MF_STRING | ((i == current) ? MF_CHECKED : 0), base + (UINT)i,
                    corner_names[i]);
    }
}

static void show_menu(void) {
    HMENU menu = CreatePopupMenu();
    HMENU suppress = CreatePopupMenu();
    HMENU start = CreatePopupMenu();
    HMENU dwell = CreatePopupMenu();
    HMENU hotkey = CreatePopupMenu();
    if (!menu || !suppress || !start || !dwell || !hotkey) {
        if (menu) {
            DestroyMenu(menu);
        }
        if (suppress) {
            DestroyMenu(suppress);
        }
        if (start) {
            DestroyMenu(start);
        }
        if (dwell) {
            DestroyMenu(dwell);
        }
        if (hotkey) {
            DestroyMenu(hotkey);
        }
        return;
    }
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, status_text());
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | ((app.saver_job || app.system_start_pending) ? MF_GRAYED : 0),
                CMD_START, L"今すぐスクリーンセーバー起動");
    AppendMenuW(menu, MF_STRING | (app.manual_suppression ? MF_CHECKED : 0), CMD_MANUAL,
                L"手動抑制（解除まで）");
    AppendMenuW(menu, MF_STRING | (app.config.enabled ? MF_CHECKED : 0), CMD_ENABLED,
                L"ホットコーナーを有効にする");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    add_corner_menu(suppress, CMD_SUPPRESS_BASE, app.config.suppress_corner);
    add_corner_menu(start, CMD_START_BASE, app.config.start_corner);
    for (unsigned i = 0; i < sizeof(dwell_values) / sizeof(dwell_values[0]); ++i) {
        WCHAR label[32];
        swprintf(label, 32, L"%u ms", dwell_values[i]);
        AppendMenuW(dwell, MF_STRING | (app.config.dwell_ms == dwell_values[i] ? MF_CHECKED : 0),
                    CMD_DWELL_BASE + i, label);
    }
    const WCHAR *keys[] = {L"なし", L"Ctrl + Alt + F11", L"Ctrl + Alt + F12"};
    for (unsigned i = 0; i < 3; ++i) {
        AppendMenuW(hotkey, MF_STRING | (app.config.hotkey == (int)i ? MF_CHECKED : 0),
                    CMD_HOTKEY_BASE + i, keys[i]);
    }
    if (app.config.hotkey && !app.hotkey_registered) {
        AppendMenuW(hotkey, MF_STRING | MF_GRAYED, 0, L"現在の登録に失敗しています");
    }
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)suppress, L"抑制コーナー");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)start, L"起動コーナー");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)dwell, L"起動までの滞在時間");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)hotkey, L"即時起動ホットキー");
    AppendMenuW(menu, MF_STRING | (app.config.all_monitors ? MF_CHECKED : 0), CMD_MONITORS,
                L"すべてのモニターを対象にする");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    BOOL registered;
    LSTATUS autostart_status = query_autostart(AUTOSTART_KEY, &registered);
    UINT autostart_flags = MF_STRING | (registered ? MF_CHECKED : 0);
    const WCHAR *autostart_label = L"Windowsログオン時の自動起動を登録";
    if (autostart_status != ERROR_SUCCESS) {
        autostart_flags |= MF_GRAYED;
        autostart_label = L"自動起動（状態の取得に失敗）";
    }
    AppendMenuW(menu, autostart_flags, CMD_AUTOSTART, autostart_label);
    AppendMenuW(menu, MF_STRING, CMD_ABOUT, L"SaverCorner について");
    AppendMenuW(menu, MF_STRING, CMD_EXIT, L"終了");
    POINT point;
    if (GetCursorPos(&point)) {
        SetForegroundWindow(app.hwnd);
        UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x,
                                      point.y, 0, app.hwnd, NULL);
        PostMessageW(app.hwnd, WM_NULL, 0, 0);
        if (command) {
            PostMessageW(app.hwnd, WM_COMMAND, command, 0);
        }
    }
    DestroyMenu(menu);
}

static void handle_command(UINT command) {
    if (command == CMD_START) {
        start_saver("start-tray unused unused unused");
        return;
    }
    if (command == CMD_MANUAL) {
        if (app.saver_job || app.system_start_pending) {
            return;
        }
        app.manual_suppression = !app.manual_suppression;
        if (!app.manual_suppression) {
            app.block_suppress = TRUE;
            restore_saver();
        }
        app.policy_blocked = FALSE;
        app.suppress_error = FALSE;
        poll_corners();
        if (app.policy_blocked) {
            tray_notice(L"保護設定・ポリシーによりスクリーンセーバーを抑制できません。");
        }
    } else if (command == CMD_ENABLED) {
        app.config.enabled = !app.config.enabled;
        app.start_tracking = FALSE;
        app.start_latched = FALSE;
        poll_corners();
    } else if (command == CMD_MONITORS) {
        app.config.all_monitors = !app.config.all_monitors;
    } else if (command >= CMD_SUPPRESS_BASE && command <= CMD_SUPPRESS_BASE + CORNER_BR) {
        app.config.suppress_corner = (int)(command - CMD_SUPPRESS_BASE);
        if (app.config.suppress_corner != CORNER_NONE &&
            app.config.suppress_corner == app.config.start_corner) {
            app.config.start_corner = CORNER_NONE;
        }
    } else if (command >= CMD_START_BASE && command <= CMD_START_BASE + CORNER_BR) {
        app.config.start_corner = (int)(command - CMD_START_BASE);
        if (app.config.start_corner != CORNER_NONE &&
            app.config.start_corner == app.config.suppress_corner) {
            app.config.suppress_corner = CORNER_NONE;
        }
        app.start_tracking = FALSE;
        app.start_latched = FALSE;
    } else if (command >= CMD_DWELL_BASE &&
               command < CMD_DWELL_BASE + sizeof(dwell_values) / sizeof(dwell_values[0])) {
        app.config.dwell_ms = dwell_values[command - CMD_DWELL_BASE];
        app.start_tracking = FALSE;
    } else if (command >= CMD_HOTKEY_BASE && command <= CMD_HOTKEY_BASE + 2) {
        app.config.hotkey = (int)(command - CMD_HOTKEY_BASE);
        refresh_hotkey();
    } else if (command == CMD_AUTOSTART) {
        LSTATUS result = toggle_autostart();
        if (result != ERROR_SUCCESS) {
            WCHAR message[160];
            swprintf(message, 160, L"自動起動の登録・解除に失敗しました。エラー: %ld",
                     (long)result);
            MessageBoxW(app.hwnd, message, APP_NAME, MB_OK | MB_ICONERROR);
        }
        return;
    } else if (command == CMD_ABOUT) {
        MessageBoxW(app.hwnd,
                    APP_NAME L" " APP_VERSION L"\nWindows 11 x64 / C + Win32 API\n\n"
                             L"ホットコーナーとホットキーによるスクリーンセーバー制御。\n"
                             L"非保護のスクリーンセーバーの自動起動を一時的に抑制します。\n"
                             L"保護設定・管理者ポリシーがある場合は抑制しません。\n"
                             L"離席時は Windows+L でロックしてください。\n"
                             L"電源・スリープ設定は変更しません。\n"
                             L"旧製品とは独立した新規実装です。",
                    APP_NAME, MB_OK | MB_ICONINFORMATION);
        return;
    } else if (command == CMD_EXIT) {
        DestroyWindow(app.hwnd);
        return;
    } else {
        return;
    }
    save_settings();
    poll_corners();
    tray_update(NIM_MODIFY);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (app.taskbar_created && message == app.taskbar_created) {
        tray_update(NIM_ADD);
        return 0;
    }
    switch (message) {
    case WM_TIMER:
        if (wparam == TIMER_POLL) {
            poll_corners();
        }
        return 0;
    case WM_HOTKEY:
        if (wparam == HOTKEY_ID) {
            start_saver("start-hotkey unused unused unused");
        }
        return 0;
    case WM_TRAY:
        if (LOWORD(lparam) == WM_CONTEXTMENU || LOWORD(lparam) == WM_RBUTTONUP ||
            LOWORD(lparam) == WM_LBUTTONUP || LOWORD(lparam) == NIN_SELECT ||
            LOWORD(lparam) == NIN_KEYSELECT) {
            show_menu();
        }
        return 0;
    case WM_COMMAND:
        handle_command(LOWORD(wparam));
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wparam == WTS_SESSION_LOCK || wparam == WTS_SESSION_LOGOFF ||
            wparam == WTS_CONSOLE_DISCONNECT || wparam == WTS_REMOTE_DISCONNECT) {
            app.locked = TRUE;
            app.manual_suppression = FALSE;
            close_saver_job();
            restore_saver();
        } else if (wparam == WTS_SESSION_UNLOCK || wparam == WTS_CONSOLE_CONNECT ||
                   wparam == WTS_REMOTE_CONNECT) {
            app.locked = FALSE;
            app.block_suppress = TRUE;
            app.start_latched = TRUE;
            app.start_tracking = FALSE;
        }
        tray_update(NIM_MODIFY);
        return 0;
    case WM_POWERBROADCAST:
        if (wparam == PBT_APMSUSPEND) {
            app.suspended = TRUE;
            app.manual_suppression = FALSE;
            close_saver_job();
            restore_saver();
        } else if (wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND) {
            app.suspended = FALSE;
            app.block_suppress = TRUE;
            app.start_latched = TRUE;
        }
        return TRUE;
    case WM_QUERYENDSESSION:
        app.suspended = TRUE;
        app.manual_suppression = FALSE;
        close_saver_job();
        restore_saver();
        return TRUE;
    case WM_ENDSESSION:
        if (wparam) {
            app.manual_suppression = FALSE;
            restore_saver();
        } else {
            app.suspended = FALSE;
            app.block_suppress = TRUE;
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, TIMER_POLL);
        if (app.hotkey_registered) {
            UnregisterHotKey(hwnd, HOTKEY_ID);
        }
        WTSUnRegisterSessionNotification(hwnd);
        close_saver_job();
        restore_saver();
        tray_update(NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

enum test_start_mode { TEST_START_MANAGED, TEST_START_SYSTEM, TEST_START_FAILURE };

struct corner_test_state {
    enum test_start_mode mode;
    unsigned start_requests;
    unsigned suppression_updates;
};

static struct corner_test_state corner_test;

static void test_request_corner_start(void) {
    corner_test.start_requests++;
    if (corner_test.mode == TEST_START_MANAGED) {
        /* Non-NULL sentinel only; the test never passes it to a Windows API. */
        app.saver_job = (HANDLE)(uintptr_t)1;
        app.owns_suppression = TRUE;
    } else if (corner_test.mode == TEST_START_SYSTEM) {
        app.system_start_pending = TRUE;
    }
}

static void test_update_corner_suppression(BOOL suppress) {
    (void)suppress;
    corner_test.suppression_updates++;
}

/**
 * @brief Exercise the start-corner dwell and same-tick handoff without OS changes.
 * @param[in] mode Simulated result of the start request.
 * @return TRUE if the request and ordinary suppression callback counts are correct.
 */
static BOOL test_corner_start_handoff(enum test_start_mode mode) {
    const struct app saved_app = app;
    app = (struct app){0};
    app.config.dwell_ms = 1000;
    corner_test = (struct corner_test_state){mode, 0, 0};

    /* Enter the corner, then sample one millisecond before and at the dwell boundary. */
    BOOL initial = poll_idle_corners(FALSE, TRUE, 100, test_request_corner_start,
                                     test_update_corner_suppression);
    BOOL before = poll_idle_corners(FALSE, TRUE, 1099, test_request_corner_start,
                                    test_update_corner_suppression);
    BOOL result = initial && before && corner_test.start_requests == 0 &&
                  corner_test.suppression_updates == 2;
    BOOL at_boundary = poll_idle_corners(FALSE, TRUE, 1100, test_request_corner_start,
                                         test_update_corner_suppression);
    result = result && app.start_latched && corner_test.start_requests == 1;

    if (mode == TEST_START_FAILURE) {
        result = result && at_boundary && corner_test.suppression_updates == 3;
        BOOL next = poll_idle_corners(FALSE, TRUE, 1200, test_request_corner_start,
                                      test_update_corner_suppression);
        result = result && next && corner_test.start_requests == 1 &&
                 corner_test.suppression_updates == 4;
    } else {
        result = result && !at_boundary && corner_test.suppression_updates == 2;
        if (mode == TEST_START_MANAGED) {
            result = result && app.saver_job != NULL && app.owns_suppression;
        } else {
            result = result && app.system_start_pending;
        }
    }

    app = saved_app;
    return result;
}

static BOOL test_autostart_command(void) {
    WCHAR command[MAX_PATH + 1];
    const WCHAR *path = L"C:\\Program Files\\SaverCorner\\SaverCorner.exe";
    if (!format_autostart_command(path, command) ||
        wcscmp(command, L"\"C:\\Program Files\\SaverCorner\\SaverCorner.exe\" --autostart") ||
        format_autostart_command(L"", command) ||
        format_autostart_command(L"C:\\bad\"path.exe", command)) {
        return FALSE;
    }
    WCHAR long_path[MAX_PATH + 1];
    wmemset(long_path, L'x', MAX_PATH);
    long_path[MAX_PATH] = L'\0';
    if (format_autostart_command(long_path, command) || !format_autostart_command(path, command)) {
        return FALSE;
    }
    return TRUE;
}

/* Use a private volatile key, never the user's actual startup registration. */
static BOOL test_autostart_registry(void) {
    WCHAR command[MAX_PATH + 1];
    if (!format_autostart_command(L"C:\\Program Files\\SaverCorner\\SaverCorner.exe", command)) {
        return FALSE;
    }
    WCHAR key_path[100];
    swprintf(key_path, 100, L"Software\\SaverCorner.AutostartTest.%lu.%llu",
             (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    HKEY key;
    DWORD disposition;
    LSTATUS result = RegCreateKeyExW(HKEY_CURRENT_USER, key_path, 0, NULL, REG_OPTION_VOLATILE,
                                     KEY_QUERY_VALUE, NULL, &key, &disposition);
    if (result != ERROR_SUCCESS) {
        return FALSE;
    }
    if (disposition != REG_CREATED_NEW_KEY) {
        RegCloseKey(key);
        return FALSE;
    }
    BOOL registered;
    BOOL ok = query_autostart(key_path, &registered) == ERROR_SUCCESS && !registered &&
              change_autostart(key_path, command) == ERROR_SUCCESS &&
              query_autostart(key_path, &registered) == ERROR_SUCCESS && registered;
    WCHAR stored[MAX_PATH + 1];
    DWORD type;
    DWORD bytes = sizeof(stored);
    result = RegQueryValueExW(key, APP_NAME, NULL, &type, (BYTE *)stored, &bytes);
    ok = ok && result == ERROR_SUCCESS && type == REG_SZ &&
         bytes == (wcslen(command) + 1) * sizeof(WCHAR) && memcmp(command, stored, bytes) == 0;
    ok = change_autostart(key_path, NULL) == ERROR_SUCCESS && ok;
    ok = query_autostart(key_path, &registered) == ERROR_SUCCESS && !registered && ok;
    ok = change_autostart(key_path, NULL) == ERROR_SUCCESS && ok;
    RegCloseKey(key);
    return RegDeleteKeyW(HKEY_CURRENT_USER, key_path) == ERROR_SUCCESS && ok;
}

static HANDLE test_foreground_child;

static BOOL WINAPI test_deny_foreground(DWORD pid) {
    test_foreground_child =
        OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static BOOL WINAPI test_grant_foreground(DWORD pid) {
    return pid != 0;
}

/* The denied child must be terminated, not merely detached from its job. */
static BOOL test_foreground_rejection(const WCHAR *executable_path) {
    HANDLE job = NULL;
    enum managed_launch_result result =
        launch_managed_process(executable_path, L"--test-child", &job, test_deny_foreground);
    DWORD exit_code = 0;
    BOOL ok = result == MANAGED_LAUNCH_FOREGROUND_DENIED && !job && test_foreground_child &&
              WaitForSingleObject(test_foreground_child, 0) == WAIT_OBJECT_0 &&
              GetExitCodeProcess(test_foreground_child, &exit_code) && exit_code == 1;
    if (test_foreground_child) {
        CloseHandle(test_foreground_child);
        test_foreground_child = NULL;
    }
    if (job) {
        CloseHandle(job);
    }
    return ok;
}

static BOOL test_system_start_actions(void) {
    return system_start_action(TRUE, TRUE, FALSE) == SYSTEM_START_REQUEST &&
           system_start_action(TRUE, TRUE, TRUE) == SYSTEM_START_ALREADY_RUNNING &&
           system_start_action(TRUE, FALSE, FALSE) == SYSTEM_START_UNKNOWN &&
           system_start_action(FALSE, TRUE, TRUE) == SYSTEM_START_ALREADY_RUNNING &&
           system_start_action(FALSE, FALSE, FALSE) == SYSTEM_START_REQUEST;
}

static int self_test(void) {
    if (!test_autostart_command()) {
        return 21;
    }
    for (int policy = 0; policy <= 1; ++policy) {
        for (int known = 0; known <= 1; ++known) {
            for (int secure = 0; secure <= 1; ++secure) {
                BOOL direct = !policy && known && !secure;
                if (requires_system_launch(policy, known, secure) == direct) {
                    return 20;
                }
            }
        }
    }
    RECT bounds = {-1920, -200, 0, 880};
    if (!point_in_corner((POINT){-1920, -200}, bounds, CORNER_TL)) {
        return 1;
    }
    if (!point_in_corner((POINT){-1, -200}, bounds, CORNER_TR)) {
        return 2;
    }
    if (!point_in_corner((POINT){-1920, 879}, bounds, CORNER_BL)) {
        return 3;
    }
    if (!point_in_corner((POINT){-1, 879}, bounds, CORNER_BR)) {
        return 4;
    }
    if (point_in_corner((POINT){0, 879}, bounds, CORNER_BR)) {
        return 5;
    }
    if (point_in_corner((POINT){-1917, -200}, bounds, CORNER_TL)) {
        return 6;
    }
    if (point_in_corner((POINT){-1920, -200}, bounds, CORNER_NONE)) {
        return 7;
    }
    struct settings config = {CORNER_TR, CORNER_TR, 42, 9, TRUE, TRUE};
    normalize_settings(&config);
    if (config.start_corner != CORNER_NONE || config.dwell_ms != 1000 || config.hotkey != 2) {
        return 8;
    }
    if (!test_corner_start_handoff(TEST_START_MANAGED)) {
        return 17;
    }
    if (!test_corner_start_handoff(TEST_START_SYSTEM)) {
        return 18;
    }
    if (!test_corner_start_handoff(TEST_START_FAILURE)) {
        return 19;
    }
    WCHAR path[MAX_PATH];
    if (!normalize_saver_path(L"\"C:\\Program Files\\my saver.scr\"", path, MAX_PATH) ||
        wcscmp(path, L"C:\\Program Files\\my saver.scr") != 0) {
        return 11;
    }
    if (normalize_saver_path(L"other\\foo.scr", path, MAX_PATH) ||
        normalize_saver_path(L"C:\\foo.exe", path, MAX_PATH) ||
        normalize_saver_path(L"C:\\foo.scr /s", path, MAX_PATH)) {
        return 12;
    }
    WCHAR executable_path[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, executable_path, MAX_PATH);
    if (!length || length >= MAX_PATH) {
        return 13;
    }
    if (!test_foreground_rejection(executable_path) || app.saver_job) {
        return 23;
    }
    if (!test_system_start_actions()) {
        return 24;
    }
    if (launch_managed_process(executable_path, L"--test-child", &app.saver_job,
                               test_grant_foreground) != MANAGED_LAUNCH_STARTED) {
        return 13;
    }
    BOOL running = FALSE;
    if (!job_active(app.saver_job, &running) || !running) {
        return 14;
    }
    ULONGLONG started = GetTickCount64();
    do {
        Sleep(50);
        if (!job_active(app.saver_job, &running)) {
            return 15;
        }
    } while (running && GetTickCount64() - started < 5000);
    if (running) {
        return 16;
    }
    close_saver_job();
    /* Exercise the real watchdog launch/ready handshake without arming it. */
    if (!launch_watchdog()) {
        return 9;
    }
    if (WaitForSingleObject(app.watchdog_event, 0) != WAIT_TIMEOUT) {
        return 10;
    }
    CloseHandle(app.watchdog_event);
    CloseHandle(app.watchdog_process);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show) {
    (void)previous;
    (void)command_line;
    (void)show;
    int argc;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return 1;
    }
    if (argc == 2 && wcscmp(argv[1], L"--self-test") == 0) {
        LocalFree(argv);
        return self_test();
    }
    if (argc == 2 && wcscmp(argv[1], L"--self-test-autostart-registry") == 0) {
        LocalFree(argv);
        return test_autostart_registry() ? 0 : 22;
    }
    if (argc == 2 && wcscmp(argv[1], L"--test-child") == 0) {
        LocalFree(argv);
        Sleep(1000);
        return 0;
    }
    if (argc == 5 && wcscmp(argv[1], L"--watchdog") == 0) {
        HANDLE parent = (HANDLE)(uintptr_t)wcstoull(argv[2], NULL, 10);
        HANDLE armed = (HANDLE)(uintptr_t)wcstoull(argv[3], NULL, 10);
        HANDLE ready = (HANDLE)(uintptr_t)wcstoull(argv[4], NULL, 10);
        LocalFree(argv);
        return watchdog_main(parent, armed, ready);
    }
    app.diagnostic_enabled = argc == 2 && wcscmp(argv[1], L"--diagnostic") == 0;
    const BOOL autostart = argc == 2 && wcscmp(argv[1], L"--autostart") == 0;
    LocalFree(argv);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\SaverCorner.Controller.01");
    if (!mutex) {
        return 2;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        if (!autostart) {
            MessageBoxW(NULL, L"SaverCorner は既に起動しています。通知領域を確認してください。",
                        APP_NAME, MB_ICONINFORMATION);
        }
        return 0;
    }
    load_settings();
    app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW window_class = {0};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = WINDOW_CLASS;
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_SAVERCORNER));
    if (!RegisterClassW(&window_class)) {
        CloseHandle(mutex);
        return 3;
    }
    app.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, APP_NAME, WS_OVERLAPPED, 0, 0, 0, 0,
                               NULL, NULL, instance, NULL);
    if (!app.hwnd) {
        CloseHandle(mutex);
        return 4;
    }
    if (!launch_watchdog()) {
        app.suppress_error = TRUE;
    }
    WTSRegisterSessionNotification(app.hwnd, NOTIFY_FOR_THIS_SESSION);
    tray_update(NIM_ADD);
    refresh_hotkey();
    if (!SetTimer(app.hwnd, TIMER_POLL, POLL_INTERVAL_MS, NULL)) {
        DestroyWindow(app.hwnd);
        CloseHandle(mutex);
        return 5;
    }
    MSG message;
    int result;
    while ((result = GetMessageW(&message, NULL, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    close_saver_job();
    restore_saver();
    if (app.watchdog_event) {
        CloseHandle(app.watchdog_event);
    }
    if (app.watchdog_process) {
        CloseHandle(app.watchdog_process);
    }
    CloseHandle(mutex);
    return result < 0 ? 6 : (int)message.wParam;
}
