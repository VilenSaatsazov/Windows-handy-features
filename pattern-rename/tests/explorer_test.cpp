// Drives the built program in a real File Explorer window. Requires an interactive Windows desktop.
//   explorer_test.exe <PatternRename.exe> <folder for screenshots>
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cwchar>
#include <set>
#include <string>

#include "../src/shell.h"

static int failures = 0;
static std::wstring g_shots, g_dir;
static HWND g_explorer;

static void Expect(const char* what, const std::wstring& got, const std::wstring& want) {
    if (got != want) ++failures;
    printf("%s %s: '%ls'", got == want ? "ok  " : "FAIL", what, got.c_str());
    if (got != want) printf(", want '%ls'", want.c_str());
    puts("");
}

static void Key(WORD key, bool down) {
    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key;
    input.ki.wScan = (WORD)MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
    input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &input, sizeof input);
    Sleep(40);
}
static void Press(WORD key, WORD modifier = 0) {
    if (modifier) Key(modifier, true);
    Key(key, true);
    Key(key, false);
    if (modifier) Key(modifier, false);
    Sleep(150);
}
static void Click(HWND hwnd, int x, int y, WORD modifier = 0) {
    const int dpi = GetDpiForWindow(hwnd);
    POINT p = {x * dpi / 96, y * dpi / 96};
    ClientToScreen(hwnd, &p);
    SetCursorPos(p.x, p.y);
    Sleep(80);
    if (modifier) Key(modifier, true);
    INPUT input[2] = {};
    input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, input, sizeof(INPUT));
    Sleep(150);
    if (modifier) Key(modifier, false);
    Sleep(400);
}

static void Shot(const wchar_t* name) {
    Sleep(300);
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    BITMAPINFO info = {};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, h, 1, 24, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);
    BitBlt(dc, 0, 0, w, h, screen, 0, 0, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    const DWORD size = ((w * 3 + 3) & ~3) * h;
    BITMAPFILEHEADER header = {0x4D42, 54 + size, 0, 0, 54};
    if (FILE* file = _wfopen((g_shots + L"\\" + name + L".bmp").c_str(), L"wb")) {
        fwrite(&header, 14, 1, file);
        fwrite(&info.bmiHeader, 40, 1, file);
        fwrite(bits, size, 1, file);
        fclose(file);
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

static HWND WaitWindow(const wchar_t* className, bool present = true, int tries = 50) {
    HWND hwnd = nullptr;
    for (int i = 0; i < tries; ++i, Sleep(100)) {
        hwnd = FindWindowW(className, nullptr);
        if ((hwnd && IsWindowVisible(hwnd)) == present) break;
    }
    return hwnd && IsWindowVisible(hwnd) ? hwnd : nullptr;
}

static void FocusExplorer() {
    Key(0xE8, true);
    Key(0xE8, false);
    SetForegroundWindow(g_explorer);
    Sleep(500);
}

static std::wstring Names(const std::vector<Entry>& items) {
    std::set<std::wstring> names;
    for (const auto& item : items) names.insert(item.name);
    std::wstring s;
    for (const auto& name : names) s += (s.empty() ? L"" : L" ") + name;
    return s;
}
static std::wstring Selection() { return Names(GetExplorerSelection(g_explorer)); }
static std::wstring Disk() {
    std::vector<Entry> items;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((g_dir + L"\\*").c_str(), &data);
    do {
        if (data.cFileName[0] != L'.') items.push_back({L"", data.cFileName});
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return Names(items);
}

static HWND OpenFolder(const std::wstring& dir) {
    ShellExecuteW(nullptr, L"open", L"explorer.exe", dir.c_str(), nullptr, SW_SHOWNORMAL);
    const std::wstring title = dir.substr(dir.rfind(L'\\') + 1);
    for (int i = 0; i < 150; ++i, Sleep(100))
        for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"CabinetWClass", nullptr));) {
            wchar_t text[256] = {};
            GetWindowTextW(h, text, 256);
            if (std::wstring(text).find(title) == 0) {
                Sleep(2500);
                return h;
            }
        }
    return nullptr;
}

static void Create(const std::wstring& path) {
    CloseHandle(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) return 2;
    g_shots = argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_dir = L"C:\\blocktest";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    for (auto name : {L"T_dog_baseColor.tga", L"T_dog_normal.tga", L"T_cat_baseColor.tga", L"T_cat_mask.tga"})
        Create(g_dir + L"\\" + name);
    const std::wstring big = L"C:\\bigtest";
    CreateDirectoryW(big.c_str(), nullptr);
    for (int i = 0; i < 2000; ++i) Create(big + L"\\T_item" + std::to_wstring(i) + L"_base.tga");

    HWND bigWindow = OpenFolder(big);
    Expect("big folder opened", bigWindow ? L"yes" : L"no", L"yes");
    FolderContents contents;
    ULONGLONG start = GetTickCount64();
    contents.Load(bigWindow);
    printf("     read %d items in %d ms\n", (int)contents.Items().size(), (int)(GetTickCount64() - start));
    Expect("big folder items", std::to_wstring(contents.Items().size()), L"2000");
    std::vector<bool> half(contents.Items().size());
    for (size_t i = 0; i < half.size(); i += 2) half[i] = true;
    start = GetTickCount64();
    contents.Select(half);
    printf("     selected half in %d ms\n", (int)(GetTickCount64() - start));
    Sleep(500);
    Expect("big folder selection", std::to_wstring(GetExplorerSelection(bigWindow).size()), L"1000");
    PostMessageW(bigWindow, WM_CLOSE, 0, 0);
    Sleep(1000);

    SHELLEXECUTEINFOW run = {};
    run.cbSize = sizeof run;
    run.lpFile = argv[1];
    run.fMask = SEE_MASK_NOASYNC;
    run.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&run);
    Expect("program started", FindWindowW(L"PatternRenameHost", nullptr) || (Sleep(3000), FindWindowW(L"PatternRenameHost", nullptr)) ? L"yes" : L"no", L"yes");

    g_explorer = OpenFolder(g_dir);
    SetWindowPos(g_explorer, nullptr, 20, 20, 940, 660, SWP_NOZORDER);
    FocusExplorer();
    Expect("nothing selected", Selection(), L"");

    // Alt+F3: the chips are sorted by count, then by name: T, baseColor is split into base and Color.
    // Order: T 4, base 2, cat 2, Color 2, dog 2, mask 1, normal 1.
    Press(VK_F3, VK_MENU);
    HWND blocks = WaitWindow(L"PatternRenameBlocks");
    Expect("Alt+F3 opens the window", blocks ? L"yes" : L"no", L"yes");
    Shot(L"1-blocks");
    if (blocks) {
        RECT rc;
        GetClientRect(blocks, &rc);
        printf("     window %ldx%ld, foreground %d\n", rc.right, rc.bottom, GetForegroundWindow() == blocks);
        // Finds the chips by walking along the first row and watching what gets selected.
        std::vector<std::pair<std::wstring, int>> seen;
        for (int x = 24; x < 470; x += 20) {
            Click(blocks, x, 31);
            const std::wstring now = Selection();
            if (seen.empty() || seen.back().first != now) seen.push_back({now, x});
        }
        for (auto& s : seen) printf("     x=%d '%ls'\n", s.second, s.first.c_str());
        auto at = [&](size_t i) { return i < seen.size() ? seen[i].second + 6 : 24; };
        const std::wstring base = L"T_cat_baseColor.tga T_dog_baseColor.tga", cat = L"T_cat_baseColor.tga T_cat_mask.tga";
        Click(blocks, at(1), 31);
        Expect("click", Selection(), base);
        Click(blocks, at(2), 31);
        Expect("second click", Selection(), cat);
        // Shift changes the selection only when it is released.
        Key(VK_SHIFT, true);
        Click(blocks, at(1), 31);
        Expect("Shift held", Selection(), cat);
        Key(VK_SHIFT, false);
        Sleep(400);
        Expect("Shift released", Selection(), L"T_cat_baseColor.tga T_cat_mask.tga T_dog_baseColor.tga");
        Shot(L"2-shift");
        Click(blocks, at(1), 31, VK_MENU);
        Expect("Alt removes a chosen block", Selection(), cat);
        Click(blocks, at(1), 31, VK_CONTROL);
        Expect("Ctrl", Selection(), L"T_cat_baseColor.tga");
        Click(blocks, at(0), 31);
        Click(blocks, at(2), 31, VK_MENU);
        Expect("Alt excludes another block", Selection(), L"T_dog_baseColor.tga T_dog_normal.tga");
        Shot(L"3-exclude");
        // With a selection, the list is limited to the selected files.
        Press(VK_F3, VK_MENU);
        Sleep(700);
        Shot(L"4-limited");
        Click(blocks, 24, 31);
        Expect("limited to the selection", Selection(), L"T_dog_baseColor.tga T_dog_normal.tga");
        // Alt+F2 works straight from the block window.
        Press(VK_F2, VK_MENU);
    }
    HWND rename = WaitWindow(L"PatternRenameFlyout");
    Expect("Alt+F2 opens the rename window", rename ? L"yes" : L"no", L"yes");
    Expect("block window closed", WaitWindow(L"PatternRenameBlocks", false, 10) ? L"no" : L"yes", L"yes");
    Shot(L"5-rename");
    if (rename) {
        Press(VK_HOME);
        Press('X');
        Press(VK_RETURN);
        Sleep(2500);
        Expect("renamed", Disk(), L"T_cat_baseColor.tga T_cat_mask.tga xT_dog_baseColor.tga xT_dog_normal.tga");
        Expect("Explorer is active again", GetForegroundWindow() == g_explorer ? L"yes" : L"no", L"yes");
        Shot(L"6-renamed");
        Press('Z', VK_CONTROL);
        Sleep(2500);
        Expect("Ctrl+Z restores the names", Disk(), L"T_cat_baseColor.tga T_cat_mask.tga T_dog_baseColor.tga T_dog_normal.tga");
    }
    FocusExplorer();
    Press(VK_F3, VK_MENU);
    Expect("Alt+F3 opens the window again", WaitWindow(L"PatternRenameBlocks") ? L"yes" : L"no", L"yes");
    Sleep(500);
    Shot(L"7-again");
    Press(VK_ESCAPE);
    Expect("Esc closes the block window", WaitWindow(L"PatternRenameBlocks", false, 20) ? L"no" : L"yes", L"yes");
    PostMessageW(g_explorer, WM_CLOSE, 0, 0);
    Sleep(500);

    // A long list of blocks: T and base are in every file, the rest are single.
    g_explorer = OpenFolder(big);
    SetWindowPos(g_explorer, nullptr, 20, 20, 940, 660, SWP_NOZORDER);
    FocusExplorer();
    start = GetTickCount64();
    Press(VK_F3, VK_MENU);
    blocks = WaitWindow(L"PatternRenameBlocks");
    printf("     opened in %d ms\n", (int)(GetTickCount64() - start));
    Sleep(500);
    if (blocks) {
        INPUT wheel = {};
        wheel.mi.dwFlags = MOUSEEVENTF_WHEEL;
        wheel.mi.mouseData = (DWORD)-WHEEL_DELTA;
        Click(blocks, 30, 31);
        Expect("common block", std::to_wstring(GetExplorerSelection(g_explorer).size()), L"2000");
        for (int i = 0; i < 5; ++i) SendInput(1, &wheel, sizeof wheel);
        Sleep(400);
        Click(blocks, 60, 200);
        Expect("single block", std::to_wstring(GetExplorerSelection(g_explorer).size()), L"1");
        Shot(L"8-long");
    }
    PostMessageW(g_explorer, WM_CLOSE, 0, 0);
    puts(failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures != 0;
}
