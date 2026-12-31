// Background process that opens the rename flyout when Alt+F2 is pressed in Explorer.
//
//   PatternRename.exe                     Wait for the shortcut (started at sign-in).
//   PatternRename.exe --rename <paths>    Open the flyout once for the given files.
//   PatternRename.exe --updated           Same as no option, but reports a finished update.
//   PatternRename.exe --quit              Stop the background process.
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <string>
#include <vector>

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
constexpr int kHotkeyId = 1;

HINSTANCE g_instance;
HWND g_host;
HHOOK g_hook;
bool g_hotkey;

// Used only when another program already owns Alt+F2; installed only while Explorer is active.
LRESULT CALLBACK KeyboardHook(int code, WPARAM wp, LPARAM lp) {
    static bool swallowed = false;
    const auto* key = (const KBDLLHOOKSTRUCT*)lp;
    if (code == HC_ACTION && key->vkCode == VK_F2) {
        const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
        const bool others = GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_SHIFT) < 0 ||
                            GetAsyncKeyState(VK_LWIN) < 0 || GetAsyncKeyState(VK_RWIN) < 0;
        if (down && (key->flags & LLKHF_ALTDOWN) && !others) {
            if (!swallowed) PostMessageW(g_host, kShortcutMessage, 0, 0);
            swallowed = true;
            return 1;
        }
        if (!down && swallowed) {
            swallowed = false;
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// The shortcut belongs to this program only while Explorer or the desktop is active.
void UpdateShortcut(HWND foreground) {
    const bool wanted = IsExplorerWindow(foreground);
    if (wanted == (g_hotkey || g_hook)) return;
    if (wanted) {
        g_hotkey = RegisterHotKey(g_host, kHotkeyId, MOD_ALT | MOD_NOREPEAT, VK_F2);
        if (!g_hotkey) g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHook, g_instance, 0);
        return;
    }
    if (g_hotkey) UnregisterHotKey(g_host, kHotkeyId);
    if (g_hook) UnhookWindowsHookEx(g_hook);
    g_hotkey = false;
    g_hook = nullptr;
}

void CALLBACK ForegroundChanged(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    UpdateShortcut(hwnd);
}

void OnShortcut(bool fromHook) {
    const HWND explorer = GetForegroundWindow();
    if (!IsExplorerWindow(explorer)) return;
    std::vector<Entry> items = GetExplorerSelection(explorer);
    if (items.empty()) return;
    if (fromHook) {
        // A hook does not grant the right to take the focus; sending input does.
        // The unassigned key also keeps Explorer from reacting to the released Alt.
        INPUT input[2] = {};
        input[0].type = input[1].type = INPUT_KEYBOARD;
        input[0].ki.wVk = input[1].ki.wVk = 0xE8;
        input[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, input, sizeof(INPUT));
    }
    ShowRenameWindow(g_instance, explorer, std::move(items));
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_HOTKEY:
            OnShortcut(false);
            return 0;
        case kShortcutMessage:
            OnShortcut(true);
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
    UpdateShortcut(GetForegroundWindow());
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
