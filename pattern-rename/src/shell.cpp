#include "shell.h"

#include <exdisp.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

#ifndef FOFX_ADDUNDORECORD
#define FOFX_ADDUNDORECORD 0x20000000
#endif

namespace {

std::wstring Join(const std::wstring& dir, const std::wstring& name) { return dir + L"\\" + name; }

DWORD Attributes(const std::wstring& path) {
    // The prefix lifts the MAX_PATH limit for local paths.
    if (path.size() >= MAX_PATH - 1 && path[1] == L':')
        return GetFileAttributesW((L"\\\\?\\" + path).c_str());
    return GetFileAttributesW(path.c_str());
}

bool IsDesktop(HWND hwnd) {
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    return !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW");
}

ComPtr<IShellBrowser> BrowserOf(IDispatch* dispatch) {
    ComPtr<IServiceProvider> services;
    ComPtr<IShellBrowser> browser;
    if (dispatch && SUCCEEDED(dispatch->QueryInterface(IID_PPV_ARGS(&services))))
        services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser));
    return browser;
}

ComPtr<IShellBrowser> FindBrowser(HWND explorer) {
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows))))
        return nullptr;

    if (IsDesktop(explorer)) {
        VARIANT location, empty;
        VariantInit(&location);
        VariantInit(&empty);
        location.vt = VT_I4;
        location.lVal = CSIDL_DESKTOP;
        long hwnd = 0;
        ComPtr<IDispatch> dispatch;
        if (windows->FindWindowSW(&location, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH,
                                  &dispatch) != S_OK)
            return nullptr;
        return BrowserOf(dispatch.Get());
    }

    // Every Explorer tab is listed separately; the active one is the topmost tab window.
    HWND activeTab = FindWindowExW(explorer, nullptr, L"ShellTabWindowClass", nullptr);
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT index;
        VariantInit(&index);
        index.vt = VT_I4;
        index.lVal = i;
        ComPtr<IDispatch> dispatch;
        if (windows->Item(index, &dispatch) != S_OK || !dispatch) continue;
        ComPtr<IWebBrowserApp> app;
        SHANDLE_PTR top = 0;
        if (FAILED(dispatch.As(&app)) || FAILED(app->get_HWND(&top)) || (HWND)top != explorer)
            continue;
        ComPtr<IShellBrowser> browser = BrowserOf(dispatch.Get());
        HWND tab = nullptr;
        if (browser && (!activeTab || (SUCCEEDED(browser->GetWindow(&tab)) && tab == activeTab)))
            return browser;
    }
    return nullptr;
}

HRESULT RunSteps(const std::vector<Entry>& items, const std::vector<RenameStep>& steps) {
    if (steps.empty()) return S_OK;
    ComPtr<IFileOperation> op;
    HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op));
    if (FAILED(hr)) return hr;
    op->SetOperationFlags(FOF_ALLOWUNDO | FOFX_ADDUNDORECORD);
    for (const auto& step : steps) {
        ComPtr<IShellItem> item;
        const std::wstring path = Join(items[step.index].dir, step.from);
        hr = SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item));
        if (SUCCEEDED(hr)) hr = op->RenameItem(item.Get(), step.to.c_str(), nullptr);
        if (FAILED(hr)) return hr;
    }
    hr = op->PerformOperations();
    BOOL aborted = FALSE;
    if (SUCCEEDED(hr) && SUCCEEDED(op->GetAnyOperationsAborted(&aborted)) && aborted)
        hr = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    return hr;
}

}  // namespace

bool IsExplorerWindow(HWND hwnd) {
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    return !wcscmp(cls, L"CabinetWClass") || IsDesktop(hwnd);
}

std::vector<Entry> EntriesFromPaths(const std::vector<std::wstring>& paths) {
    std::vector<Entry> result;
    for (const auto& path : paths) {
        size_t slash = path.rfind(L'\\');
        // Drives and network roots have no name that can be edited.
        if (slash == std::wstring::npos || slash + 1 == path.size()) continue;
        DWORD attributes = Attributes(path);
        if (attributes == INVALID_FILE_ATTRIBUTES) continue;
        result.push_back({path.substr(0, slash), path.substr(slash + 1),
                          (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
    }
    return result;
}

std::vector<Entry> GetExplorerSelection(HWND explorer) {
    std::vector<std::wstring> paths;
    ComPtr<IShellBrowser> browser = FindBrowser(explorer);
    ComPtr<IShellView> view;
    ComPtr<IFolderView> folderView;
    ComPtr<IShellItemArray> selection;
    if (!browser || FAILED(browser->QueryActiveShellView(&view)) || FAILED(view.As(&folderView)) ||
        FAILED(folderView->Items(SVGIO_SELECTION | SVGIO_FLAG_VIEWORDER, IID_PPV_ARGS(&selection))) ||
        !selection)
        return {};
    DWORD count = 0;
    selection->GetCount(&count);
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (SUCCEEDED(selection->GetItemAt(i, &item)) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            paths.push_back(path);
            CoTaskMemFree(path);
        }
    }
    return EntriesFromPaths(paths);
}

bool FileExists(const std::wstring& dir, const std::wstring& name) {
    return Attributes(Join(dir, name)) != INVALID_FILE_ATTRIBUTES;
}

void RenameEntries(const std::vector<Entry>& items, const std::vector<std::wstring>& newNames) {
    RenamePlan plan = PlanRenames(items, newNames);
    HRESULT hr = RunSteps(items, plan.park);
    if (SUCCEEDED(hr)) hr = RunSteps(items, plan.steps);
    // Never leave a parked file behind if the operation was interrupted.
    for (const auto& step : plan.park) {
        const Entry& item = items[step.index];
        if (FileExists(item.dir, step.to))
            MoveFileW(Join(item.dir, step.to).c_str(), Join(item.dir, step.from).c_str());
    }
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED) && hr != COPYENGINE_E_USER_CANCELLED)
        MessageBoxW(nullptr, L"Some items could not be renamed.", L"Pattern Rename",
                    MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
}
