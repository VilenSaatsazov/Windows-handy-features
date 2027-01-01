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

ComPtr<IFolderView> ViewOf(HWND explorer) {
    ComPtr<IShellBrowser> browser = FindBrowser(explorer);
    ComPtr<IShellView> view;
    ComPtr<IFolderView> folderView;
    if (browser && SUCCEEDED(browser->QueryActiveShellView(&view))) view.As(&folderView);
    return folderView;
}

std::vector<ComPtr<IShellItem>> ReadItems(IFolderView* view, UINT which) {
    std::vector<ComPtr<IShellItem>> result;
    ComPtr<IShellItemArray> array;
    DWORD count = 0;
    if (!view || FAILED(view->Items(which | SVGIO_FLAG_VIEWORDER, IID_PPV_ARGS(&array))) || !array ||
        FAILED(array->GetCount(&count)))
        return result;
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(array->GetItemAt(i, &item))) result.push_back(item);
    }
    return result;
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
    for (const auto& item : ReadItems(ViewOf(explorer).Get(), SVGIO_SELECTION)) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            paths.push_back(path);
            CoTaskMemFree(path);
        }
    }
    return EntriesFromPaths(paths);
}

struct FolderContents::View {
    ComPtr<IFolderView> view;
    std::vector<PITEMID_CHILD> ids;
    ~View() { Clear(); }
    void Clear() {
        for (PITEMID_CHILD id : ids) CoTaskMemFree(id);
        ids.clear();
    }
};

FolderContents::FolderContents() : view_(new View) {}
FolderContents::~FolderContents() = default;

bool FolderContents::Load(HWND explorer) {
    view_->Clear();
    items_.clear();
    view_->view = ViewOf(explorer);
    auto items = ReadItems(view_->view.Get(), SVGIO_SELECTION);
    if (items.empty()) items = ReadItems(view_->view.Get(), SVGIO_ALLVIEW);
    for (const auto& item : items) {
        PWSTR name = nullptr;
        PIDLIST_ABSOLUTE id = nullptr;
        SFGAOF flags = 0;
        item->GetAttributes(SFGAO_FILESYSTEM | SFGAO_FOLDER | SFGAO_STREAM, &flags);
        if (!(flags & SFGAO_FILESYSTEM) ||
            FAILED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &name)))
            continue;
        if (SUCCEEDED(SHGetIDListFromObject(item.Get(), &id))) {
            view_->ids.push_back(ILCloneChild(ILFindLastID(id)));
            // Archives are folders and streams at once, and their names have an extension.
            items_.push_back({L"", name, (flags & SFGAO_FOLDER) && !(flags & SFGAO_STREAM)});
            CoTaskMemFree(id);
        }
        CoTaskMemFree(name);
    }
    return !items_.empty();
}

bool FolderContents::Select(const std::vector<bool>& selected) {
    ComPtr<IShellView> shellView;
    if (!view_->view || FAILED(view_->view.As(&shellView)) ||
        FAILED(shellView->SelectItem(nullptr, SVSI_DESELECTOTHERS)))
        return false;
    std::vector<PCUITEMID_CHILD> ids;
    for (size_t i = 0; i < selected.size(); ++i)
        if (selected[i]) ids.push_back(view_->ids[i]);
    if (ids.empty()) return true;
    if (FAILED(view_->view->SelectAndPositionItems((UINT)ids.size(), ids.data(), nullptr, SVSI_SELECT)))
        for (PCUITEMID_CHILD id : ids) shellView->SelectItem(id, SVSI_SELECT);
    shellView->SelectItem(ids[0], SVSI_SELECT | SVSI_ENSUREVISIBLE);
    return true;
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
