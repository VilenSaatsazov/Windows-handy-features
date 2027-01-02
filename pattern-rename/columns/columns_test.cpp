// Checks the column through the same system components that File Explorer uses.
//   columns_test.exe              Name splitting only.
//   columns_test.exe --installed  Also the registered column; requires Windows.
//   columns_test.exe --removed    Verifies that nothing is left after uninstalling.
// With a folder as the second argument, also checks the images in it.
#include <windows.h>
#include <propsys.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cstdio>
#include <string>
#include <vector>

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

static PROPERTYKEY KeyOf(const Column& column) { return {kColumnFormat, column.id}; }

static std::wstring ColumnText(const std::wstring& path, const Column& column) {
    ComPtr<IShellItem2> item;
    PWSTR text = nullptr;
    if (!Ok("item", SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        !Ok("value", item->GetString(KeyOf(column), &text)))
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
        const wchar_t *axe = L"T_axe_normal.tga", *bed = L"T_bed_roughness.tga",
                      *cat = L"T_cat_baseColor.tga", *dog = L"T_dogMale_baseColor.tga";
        const wchar_t* orders[][4] = {{axe, dog, cat, bed}, {axe, bed, cat, dog}, {cat, dog, axe, bed}};
        PROPERTYKEY shown[4] = {{{0xB725F130, 0x47EF, 0x101A, {0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC}}, 10}};
        for (size_t c = 0; c < std::size(kColumns); ++c) {
            bool listed = false;
            for (const auto& key : keys) listed |= key.pid == kColumns[c].id && key.fmtid == kColumnFormat;
            Expect("offered as a column", listed ? kColumns[c].label : L"no", kColumns[c].label);
            shown[c + 1] = KeyOf(kColumns[c]);
        }
        Ok("show columns", columns->SetColumns(shown, 4));
        for (FOLDERVIEWMODE mode : {FVM_DETAILS, FVM_ICON, FVM_LIST, FVM_TILE}) {
            view->SetCurrentViewMode(mode);
            for (size_t c = 0; c < std::size(kColumns); ++c)
                for (SORTDIRECTION direction : {SORT_ASCENDING, SORT_DESCENDING}) {
                    const SORTCOLUMN sort = {KeyOf(kColumns[c]), direction};
                    Ok("sort", view->SetSortColumns(&sort, 1));
                    Pump(500);
                    std::wstring want;
                    for (int i = 0; i < 4; ++i)
                        want += (i ? L", " : L"") + std::wstring(orders[c][direction == SORT_ASCENDING ? i : 3 - i]);
                    Expect(direction == SORT_ASCENDING ? "ascending" : "descending", ViewOrder(view.Get()), want);
                }
        }
    }
    browser->Destroy();
    DestroyWindow(host);
}

static std::wstring Number(IPropertyStore* store, const PROPERTYKEY& key) {
    PROPVARIANT value;
    PropVariantInit(&value);
    Ok("number", store->GetValue(key, &value));
    const std::wstring text = value.vt == VT_UI4 ? std::to_wstring(value.ulVal) : L"none";
    PropVariantClear(&value);
    return text;
}

// The columns must not take anything away from the image properties of Windows.
static void TestImage(const std::wstring& path, bool columns, bool writable) {
    const GUID image = {0x6444048F, 0x4C8B, 0x11D1, {0x8B, 0x70, 0x08, 0x00, 0x36, 0xB1, 0x1A, 0x03}};
    const PROPERTYKEY width = {image, 3}, height = {image, 4};
    const PROPERTYKEY rating = {{0x64440492, 0x4C8B, 0x11D1, {0x8B, 0x70, 0x08, 0x00, 0x36, 0xB1, 0x1A, 0x03}}, 9};
    printf("     %ls\n", path.c_str());
    if (columns) {
        Expect("image column", ColumnText(path, kColumns[0]), L"roloCesab_elaMgod_T");
        Expect("image column", ColumnText(path, kColumns[2]), L"Color base Male dog T");
    }
    {
        ComPtr<IPropertyStore> store;
        if (!Ok("open", SHGetPropertyStoreFromParsingName(path.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store))))
            return;
        Expect("width", Number(store.Get(), width), L"64");
        Expect("height", Number(store.Get(), height), L"32");
    }
    if (!writable) return;
    for (ULONG stars : {75, 25}) {
        {
            ComPtr<IPropertyStore> store;
            PROPVARIANT value;
            PropVariantInit(&value);
            value.vt = VT_UI4;
            value.ulVal = stars;
            if (Ok("open for writing", SHGetPropertyStoreFromParsingName(path.c_str(), nullptr, GPS_READWRITE,
                                                                         IID_PPV_ARGS(&store))) &&
                Ok("set rating", store->SetValue(rating, value)))
                Ok("save", store->Commit());
        }
        ComPtr<IPropertyStore> store;
        if (Ok("reopen", SHGetPropertyStoreFromParsingName(path.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store)))) {
            Expect("saved rating", Number(store.Get(), rating), std::to_wstring(stars));
            Expect("width after saving", Number(store.Get(), width), L"64");
        }
    }
}

static void TestImages(const std::wstring& dir, bool columns) {
    TestImage(dir + L"\\T_dogMale_baseColor.jpg", columns, true);
    TestImage(dir + L"\\T_dogMale_baseColor.png", columns, false);
}

static void TestInstalled() {
    for (const Column& column : kColumns) {
        ComPtr<IPropertyDescription> description;
        PWSTR label = nullptr;
        PROPERTYKEY key = {};
        if (!Ok("schema", PSGetPropertyDescriptionByName(column.name, IID_PPV_ARGS(&description))) ||
            !Ok("label", description->GetDisplayName(&label)) || !Ok("key", description->GetPropertyKey(&key)))
            continue;
        Expect("label", label, column.label);
        Expect("key", key.pid == column.id && key.fmtid == kColumnFormat ? L"yes" : L"no", L"yes");
        CoTaskMemFree(label);
    }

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
    Expect("value", ColumnText(dir + names[3], kColumns[0]), L"roloCesab_elaMgod_T");
    Expect("value", ColumnText(dir + names[3], kColumns[1]), L"T dog Male base Color");
    Expect("value", ColumnText(dir + names[3], kColumns[2]), L"Color base Male dog T");
    TestView(folder);
    MoveFileW((dir + names[0]).c_str(), (dir + L"T_axe_mask.tga").c_str());
    Expect("value after rename", ColumnText(dir + L"T_axe_mask.tga", kColumns[2]), L"mask axe T");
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
    Expect("reversed name", ReversedName(L"ab\xD83D\xDE00.c.tga"), L"c.\xD83D\xDE00" L"ba");
    Expect("no extension", ReversedBlocks(L"fooBar"), L"Bar foo");
    if (mode == "--installed") TestInstalled();
    // The arguments are a folder with images and, once installed, a file of a type found in the registry.
    if (argc > 2) {
        const std::string dir = argv[2];
        TestImages(std::wstring(dir.begin(), dir.end()), mode == "--installed");
    }
    if (argc > 3) {
        const std::string file = argv[3];
        Expect("registered type", ColumnText(std::wstring(file.begin(), file.end()), kColumns[2]), L"Color base dog");
    }
    if (mode == "--removed") {
        ComPtr<IPropertyDescription> description;
        Expect("schema removed",
               FAILED(PSGetPropertyDescriptionByName(kColumns[0].name, IID_PPV_ARGS(&description)))
                   ? L"yes" : L"no", L"yes");
        Expect("class removed",
               RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\" HANDLER_CLSID_TEXT, nullptr,
                            RRF_RT_REG_SZ, nullptr, nullptr, nullptr) ? L"yes" : L"no", L"yes");
    }
    puts(failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures != 0;
}
