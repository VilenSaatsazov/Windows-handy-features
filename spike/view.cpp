// view.exe add <folder> <property>   shows one more column in an open window
// view.exe list <folder>             lists all and visible columns
#include <windows.h>
#include <shlobj.h>
#include <exdisp.h>
#include <propsys.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;
int wmain(int argc, wchar_t** argv) {
    CoInitialize(nullptr);
    ComPtr<IShellWindows> windows; CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows));
    long n = 0; windows->get_Count(&n);
    for (long i = 0; i < n; ++i) {
        VARIANT v; v.vt = VT_I4; v.lVal = i; ComPtr<IDispatch> d;
        if (windows->Item(v, &d) != S_OK) continue;
        ComPtr<IServiceProvider> sp; ComPtr<IShellBrowser> sb; ComPtr<IShellView> sv; ComPtr<IFolderView2> fv; ComPtr<IShellItem> item;
        if (FAILED(d.As(&sp)) || FAILED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&sb))) || FAILED(sb->QueryActiveShellView(&sv)) || FAILED(sv.As(&fv)) || FAILED(fv->GetFolder(IID_PPV_ARGS(&item)))) continue;
        PWSTR p = nullptr; if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) || lstrcmpiW(p, argv[2])) continue;
        ComPtr<IColumnManager> cm; HRESULT hr = fv.As(&cm); if (FAILED(hr)) { printf("no column manager %08lx\n", hr); return 1; }
        auto get = [&](CM_ENUM_FLAGS f) { UINT c = 0; cm->GetColumnCount(f, &c); std::vector<PROPERTYKEY> k(c); if (c) printf("get %08lx\n", cm->GetColumns(f, k.data(), c)); return k; };
        auto vis = get(CM_ENUM_VISIBLE);
        if (!lstrcmpW(argv[1], L"add")) { PROPERTYKEY k; printf("key %08lx\n", PSGetPropertyKeyFromName(argv[3], &k)); vis.push_back(k); printf("set %08lx\n", cm->SetColumns(vis.data(), vis.size())); }
        printf("all %zu; visible:", get(CM_ENUM_ALL).size());
        for (auto& k : get(CM_ENUM_VISIBLE)) { PWSTR s = nullptr; PSGetNameFromPropertyKey(k, &s); printf(" %ls", s ? s : L"?"); }
        puts(""); return 0;
    }
    puts("window not found"); return 1;
}
