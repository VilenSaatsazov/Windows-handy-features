// Background process that adds two shortcuts to Explorer: Alt+F2 renames the selected
// files, Alt+F3 selects files by the blocks of their names.
//
//   PatternRename.exe                     Wait for the shortcuts (started at sign-in).
//   PatternRename.exe --rename <paths>    Open the flyout once for the given files.
//   PatternRename.exe --updated           Same as no option, but reports a finished update.
//   PatternRename.exe --quit              Stop the background process.
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "picker.h"
#include "shell.h"
#include "update.h"
#include "window.h"

#define WIDEN2(s) L##s
#define WIDEN(s) WIDEN2(s)
#define APP_VERSION_W WIDEN(APP_VERSION)

namespace {

constexpr wchar_t kHostClass[] = L"PatternRenameHost";
constexpr UINT kShortcutMessage = WM_APP + 1;
constexpr UINT kUpdateMessage = WM_APP + 2;
constexpr DWORD kKeys[] = {VK_F2, VK_F3};

HINSTANCE g_instance;
HWND g_host;
HHOOK g_hook;
bool g_active;
bool g_registered[2];

// Used only for shortcuts that another program already owns; installed only while Explorer is active.
LRESULT CALLBACK KeyboardHook(int code, WPARAM wp, LPARAM lp) {
    static bool swallowed[2];
    const auto* key = (const KBDLLHOOKSTRUCT*)lp;
    for (int i = 0; code == HC_ACTION && i < 2; ++i) {
        if (key->vkCode != kKeys[i] || g_registered[i]) continue;
        const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
        const bool others = GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_SHIFT) < 0 ||
                            GetAsyncKeyState(VK_LWIN) < 0 || GetAsyncKeyState(VK_RWIN) < 0;
        if (down && (key->flags & LLKHF_ALTDOWN) && !others) {
            if (!swallowed[i]) PostMessageW(g_host, kShortcutMessage, kKeys[i], 0);
            swallowed[i] = true;
            return 1;
        }
        if (!down && swallowed[i]) {
            swallowed[i] = false;
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// The Explorer window that a shortcut pressed in `hwnd` refers to, or null.
HWND ShortcutTarget(HWND hwnd) {
    if (HWND explorer = BlockWindowTarget(hwnd)) return explorer;
    return IsExplorerWindow(hwnd) ? hwnd : nullptr;
}

// The shortcuts belong to this program only while Explorer, the desktop or the block window is active.
void UpdateShortcuts(HWND foreground) {
    if (!foreground) return;  // The focus is moving between windows.
    const bool wanted = ShortcutTarget(foreground) != nullptr;
    if (wanted == g_active) return;
    g_active = wanted;
    bool taken = false;
    for (int i = 0; i < 2; ++i) {
        if (wanted) g_registered[i] = RegisterHotKey(g_host, i, MOD_ALT | MOD_NOREPEAT, kKeys[i]);
        else if (g_registered[i]) UnregisterHotKey(g_host, i);
        taken |= wanted && !g_registered[i];
    }
    if (taken) g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHook, g_instance, 0);
    else if (g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
    }
}

void CALLBACK ForegroundChanged(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    UpdateShortcuts(hwnd);
}

void OnShortcut(DWORD key, bool fromHook) {
    const HWND explorer = ShortcutTarget(GetForegroundWindow());
    if (!explorer) return;
    if (fromHook) {
        // A hook does not grant the right to take the focus; sending input does.
        // The unassigned key also keeps Explorer from reacting to the released Alt.
        INPUT input[2] = {};
        input[0].type = input[1].type = INPUT_KEYBOARD;
        input[0].ki.wVk = input[1].ki.wVk = 0xE8;
        input[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, input, sizeof(INPUT));
    }
    if (key == VK_F3) {
        ShowBlockWindow(g_instance, explorer);
        return;
    }
    std::vector<Entry> items = GetExplorerSelection(explorer);
    if (items.empty()) return;
    ShowRenameWindow(g_instance, explorer, std::move(items));
    CloseBlockWindow();
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_HOTKEY:
            OnShortcut(kKeys[wp & 1], false);
            return 0;
        case WM_TIMER:
            UpdateShortcuts(GetForegroundWindow());
            return 0;
        case kShortcutMessage:
            OnShortcut((DWORD)wp, true);
            return 0;
        case kUpdateMessage:
            RefreshRenameWindow();
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void PumpMessages(bool untilFlyoutCloses) {
    MSG msg;
    while ((!untilFlyoutCloses || RenameWindow()) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

int RunHost(bool updated) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\PatternRenameHost");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = HostProc;
    wc.hInstance = g_instance;
    wc.lpszClassName = kHostClass;
    RegisterClassW(&wc);
    g_host = CreateWindowW(kHostClass, L"Pattern Rename", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                           g_instance, nullptr);
    if (!g_host) return 1;
    HWINEVENTHOOK events =
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, ForegroundChanged,
                        0, 0, WINEVENT_OUTOFCONTEXT);
    UpdateShortcuts(GetForegroundWindow());
    // Windows does not report every focus change, for example after a progress window closes.
    SetTimer(g_host, 1, 500, nullptr);
    StartUpdateChecks(g_host, kUpdateMessage);
    if (updated)
        MessageBoxW(nullptr, L"Pattern Rename was updated to version " APP_VERSION_W L".",
                    L"Pattern Rename", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
    PumpMessages(false);
    if (events) UnhookWinEvent(events);
    if (g_hook) UnhookWindowsHookEx(g_hook);
    CloseHandle(mutex);
    return 0;
}

int QuitHost() {
    HWND host = FindWindowW(kHostClass, nullptr);
    if (!host) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(host, &pid);
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    PostMessageW(host, WM_CLOSE, 0, 0);
    if (process) {
        WaitForSingleObject(process, 5000);
        CloseHandle(process);
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    g_instance = instance;
    int argc = 0;
    PWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const std::wstring command = argc > 1 ? argv[1] : L"";
    if (command == L"--quit") return QuitHost();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
    int result = 0;
    if (command == L"--rename") {
        std::vector<std::wstring> paths(argv + 2, argv + argc);
        if (ShowRenameWindow(instance, nullptr, EntriesFromPaths(paths))) PumpMessages(true);
    } else {
        result = RunHost(command == L"--updated");
    }
    CoUninitialize();
    return result;
}
