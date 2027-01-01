// Checks the column through the same system components that File Explorer uses.
//   columns_test.exe              Name splitting only.
//   columns_test.exe --installed  Also the registered column; requires Windows.
//   columns_test.exe --removed    Verifies that nothing is left after uninstalling.
#include <windows.h>
#include <propsys.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cstdio>
#include <string>
#include <vector>

#include "blocks.h"
#include "ids.h"

using Microsoft::WRL::ComPtr;

static int failures = 0;

static bool Ok(const char* what, HRESULT hr) {
    if (hr == S_OK) return true;
    ++failures;
    printf("FAIL %s: 0x%08lX\n", what, (unsigned long)hr);
    return false;
}

static void Expect(const char* what, const std::wstring& got, const std::wstring& want) {
    if (got != want) ++failures;
    printf("%s %s: '%ls'%s%ls\n", got == want ? "ok  " : "FAIL", what, got.c_str(),
           got == want ? "" : ", want ", got == want ? L"" : want.c_str());
}

static std::wstring ColumnText(const std::wstring& path) {
    ComPtr<IShellItem2> item;
    PWSTR text = nullptr;
    if (!Ok("item", SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        !Ok("value", item->GetString(kReversedByBlock, &text)))
        return L"";
    std::wstring result = text;
    CoTaskMemFree(text);
    return result;
}

static void Pump(DWORD milliseconds) {
    const ULONGLONG end = GetTickCount64() + milliseconds;
    while (GetTickCount64() < end) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

static std::wstring ViewOrder(IFolderView2* view) {
    std::wstring order;
    int count = 0;
    view->ItemCount(SVGIO_ALLVIEW, &count);
    for (int i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        PWSTR name = nullptr;
        if (SUCCEEDED(view->GetItem(i, IID_PPV_ARGS(&item))) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &name))) {
            order += (order.empty() ? L"" : L", ") + std::wstring(name);
            CoTaskMemFree(name);
        }
    }
    return order;
}

// Sorts a real Explorer folder view by the column.
static void TestView(const std::wstring& folder) {
    HWND host = CreateWindowExW(0, L"STATIC", L"Column test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0,
                                900, 500, nullptr, nullptr, nullptr, nullptr);
    RECT rc;
    GetClientRect(host, &rc);
    ComPtr<IExplorerBrowser> browser;
    FOLDERSETTINGS settings = {FVM_DETAILS, 0};
    ComPtr<IShellItem> item;
    if (!Ok("browser", CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&browser))) ||
        !Ok("browser init", browser->Initialize(host, &rc, &settings)) ||
        !Ok("folder", SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        !Ok("browse", browser->BrowseToObject(item.Get(), SBSP_ABSOLUTE)))
        return;
    Pump(3000);
    ComPtr<IFolderView2> view;
    ComPtr<IColumnManager> columns;
    if (Ok("view", browser->GetCurrentView(IID_PPV_ARGS(&view))) && Ok("columns", view.As(&columns))) {
        // The "Choose Details" dialog offers the columns from this list.
        UINT count = 0;
        columns->GetColumnCount(CM_ENUM_ALL, &count);
        std::vector<PROPERTYKEY> keys(count);
        if (count) columns->GetColumns(CM_ENUM_ALL, keys.data(), count);
        bool listed = false;
        for (const auto& key : keys)
            listed |= key.pid == kReversedByBlock.pid && key.fmtid == kReversedByBlock.fmtid;
        Expect("offered as a column", listed ? L"yes" : L"no", L"yes");
        const PROPERTYKEY shown[] = {{{0xB725F130, 0x47EF, 0x101A, {0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC}}, 10},
                                     kReversedByBlock};
        Ok("show column", columns->SetColumns(shown, 2));
        for (FOLDERVIEWMODE mode : {FVM_DETAILS, FVM_ICON, FVM_LIST, FVM_TILE}) {
            view->SetCurrentViewMode(mode);
            for (SORTDIRECTION direction : {SORT_ASCENDING, SORT_DESCENDING}) {
                const SORTCOLUMN sort = {kReversedByBlock, direction};
                Ok("sort", view->SetSortColumns(&sort, 1));
                Pump(700);
                Expect(direction == SORT_ASCENDING ? "ascending" : "descending", ViewOrder(view.Get()),
                       direction == SORT_ASCENDING
                           ? L"T_cat_baseColor.tga, T_dogMale_baseColor.tga, T_axe_normal.tga, T_bed_roughness.tga"
                           : L"T_bed_roughness.tga, T_axe_normal.tga, T_dogMale_baseColor.tga, T_cat_baseColor.tga");
            }
        }
    }
    browser->Destroy();
    DestroyWindow(host);
}

static void TestInstalled() {
    ComPtr<IPropertyDescription> description;
    PWSTR label = nullptr;
    if (Ok("schema", PSGetPropertyDescriptionByName(kReversedByBlockName, IID_PPV_ARGS(&description))) &&
        Ok("label", description->GetDisplayName(&label))) {
        Expect("label", label, L"Name reversed by block");
        CoTaskMemFree(label);
    }
    PROPERTYKEY key = {};
    if (description) description->GetPropertyKey(&key);
    Expect("key", key.pid == kReversedByBlock.pid && key.fmtid == kReversedByBlock.fmtid ? L"yes" : L"no", L"yes");

    wchar_t temp[MAX_PATH], folder[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    GetLongPathNameW(temp, temp, MAX_PATH);
    swprintf(folder, MAX_PATH, L"%lscolumns-%lu", temp, GetCurrentProcessId());
    CreateDirectoryW(folder, nullptr);
    const std::wstring dir = std::wstring(folder) + L"\\";
    const wchar_t* names[] = {L"T_axe_normal.tga", L"T_bed_roughness.tga", L"T_cat_baseColor.tga",
                              L"T_dogMale_baseColor.tga"};
    for (auto name : names)
        CloseHandle(CreateFileW((dir + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    Expect("value", ColumnText(dir + names[3]), L"Color base Male dog T");
    TestView(folder);
    MoveFileW((dir + names[0]).c_str(), (dir + L"T_axe_mask.tga").c_str());
    Expect("value after rename", ColumnText(dir + L"T_axe_mask.tga"), L"mask axe T");
    DeleteFileW((dir + L"T_axe_mask.tga").c_str());
    for (auto name : names) DeleteFileW((dir + name).c_str());
    RemoveDirectoryW(folder);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string mode = argc > 1 ? argv[1] : "";
    OleInitialize(nullptr);
    Expect("blocks", ReversedBlocks(L"T_dogMale_baseColor.tga"), L"Color base Male dog T");
    Expect("acronym", ReversedBlocks(L"HTMLFile_4K.tga"), L"4K File HTML");
    Expect("numbers", ReversedBlocks(L"T_dog01-LOD2 v3.tga"), L"v3 LOD2 dog01 T");
    Expect("separators only", ReversedBlocks(L"__.tga"), L"");
    Expect("no extension", ReversedBlocks(L"fooBar"), L"Bar foo");
    if (mode == "--installed") TestInstalled();
    if (mode == "--removed") {
        ComPtr<IPropertyDescription> description;
        Expect("schema removed",
               FAILED(PSGetPropertyDescriptionByName(kReversedByBlockName, IID_PPV_ARGS(&description)))
                   ? L"yes" : L"no", L"yes");
        Expect("class removed",
               RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\" HANDLER_CLSID_TEXT, nullptr,
                            RRF_RT_REG_SZ, nullptr, nullptr, nullptr) ? L"yes" : L"no", L"yes");
    }
    puts(failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures != 0;
}
