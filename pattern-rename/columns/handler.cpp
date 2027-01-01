// Explorer property handler that supplies the values of the sort columns.
#include <windows.h>
#include <propsys.h>
#include <shlobj.h>

#include <new>
#include <string>

#include "blocks.h"
#include "ids.h"

namespace {

HINSTANCE g_module;
LONG g_references;

// Reads nothing but the file name, so the file itself is never opened.
class Handler : public IInitializeWithFile, public IPropertyStore, public IPropertyStoreCapabilities {
public:
    Handler() { InterlockedIncrement(&g_references); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == IID_IUnknown || iid == __uuidof(IInitializeWithFile))
            *out = static_cast<IInitializeWithFile*>(this);
        else if (iid == __uuidof(IPropertyStore)) *out = static_cast<IPropertyStore*>(this);
        else if (iid == __uuidof(IPropertyStoreCapabilities))
            *out = static_cast<IPropertyStoreCapabilities*>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&count_); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG left = InterlockedDecrement(&count_);
        if (!left) delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE Initialize(LPCWSTR path, DWORD) override {
        if (ready_) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        if (!path) return E_INVALIDARG;
        try {
            const std::wstring full = path;
            value_ = ReversedBlocks(full.substr(full.find_last_of(L"\\/") + 1));
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        }
        ready_ = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetCount(DWORD* count) override {
        if (!count) return E_POINTER;
        *count = ready_ ? 1 : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAt(DWORD index, PROPERTYKEY* key) override {
        if (!key) return E_POINTER;
        if (!ready_ || index) return E_INVALIDARG;
        *key = kReversedByBlock;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* value) override {
        if (!value) return E_POINTER;
        PropVariantInit(value);
        if (!ready_) return E_UNEXPECTED;
        // An empty value with S_OK means that the property is not present.
        if (key.pid != kReversedByBlock.pid || key.fmtid != kReversedByBlock.fmtid) return S_OK;
        const size_t size = (value_.size() + 1) * sizeof(wchar_t);
        value->pwszVal = (PWSTR)CoTaskMemAlloc(size);
        if (!value->pwszVal) return E_OUTOFMEMORY;
        memcpy(value->pwszVal, value_.c_str(), size);
        value->vt = VT_LPWSTR;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY, REFPROPVARIANT) override {
        return STG_E_ACCESSDENIED;
    }
    HRESULT STDMETHODCALLTYPE Commit() override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE IsPropertyWritable(REFPROPERTYKEY) override { return S_FALSE; }

private:
    virtual ~Handler() { InterlockedDecrement(&g_references); }

    LONG count_ = 1;
    bool ready_ = false;
    std::wstring value_;
};

class Factory : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = iid == IID_IUnknown || iid == IID_IClassFactory ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    // The only instance is static, so reference counting is not needed.
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Handler* handler = new (std::nothrow) Handler;
        if (!handler) return E_OUTOFMEMORY;
        const HRESULT hr = handler->QueryInterface(iid, out);
        handler->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_references);
        else InterlockedDecrement(&g_references);
        return S_OK;
    }
};
Factory g_factory;

constexpr wchar_t kClassKey[] = L"SOFTWARE\\Classes\\CLSID\\" HANDLER_CLSID_TEXT;
constexpr wchar_t kHandlersKey[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PropertySystem\\PropertyHandlers\\";
constexpr const wchar_t* kExtensions[] = {L".tga"};

LSTATUS SetText(const std::wstring& key, const wchar_t* name, const std::wstring& text) {
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, key.c_str(), name, REG_SZ, text.c_str(),
                           (DWORD)((text.size() + 1) * sizeof(wchar_t)));
}

// Returns the class registered for an extension, or an empty string.
std::wstring CurrentHandler(const std::wstring& extension) {
    wchar_t text[64] = {};
    DWORD size = sizeof text;
    RegGetValueW(HKEY_LOCAL_MACHINE, (kHandlersKey + extension).c_str(), nullptr, RRF_RT_REG_SZ,
                 nullptr, text, &size);
    return text;
}
bool IsOurs(const std::wstring& handler) { return !lstrcmpiW(handler.c_str(), HANDLER_CLSID_TEXT); }

bool ModulePaths(std::wstring& dll, std::wstring& schema) {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(g_module, path, MAX_PATH);
    if (!length || length == MAX_PATH) return false;
    dll = path;
    schema = dll.substr(0, dll.rfind(L'\\') + 1) + L"columns.propdesc";
    return true;
}

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() { return g_references ? S_FALSE : S_OK; }

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return clsid == kHandlerClsid ? g_factory.QueryInterface(iid, out) : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllUnregisterServer() {
    std::wstring dll, schema;
    if (!ModulePaths(dll, schema)) return E_FAIL;
    for (const wchar_t* extension : kExtensions)
        if (IsOurs(CurrentHandler(extension)))
            RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, (kHandlersKey + std::wstring(extension)).c_str(), nullptr);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kClassKey);
    const HRESULT hr = PSUnregisterPropertySchema(schema.c_str());
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return hr;
}

STDAPI DllRegisterServer() {
    std::wstring dll, schema;
    if (!ModulePaths(dll, schema)) return E_FAIL;
    // Another program's handler provides data of its own, so it is never replaced.
    for (const wchar_t* extension : kExtensions) {
        const std::wstring current = CurrentHandler(extension);
        if (!current.empty() && !IsOurs(current)) return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    }
    const std::wstring key = kClassKey;
    const DWORD one = 1;
    LSTATUS error = SetText(key, nullptr, L"Pattern Rename sort columns");
    // Handlers that are initialized with a path must run inside the calling process.
    if (!error)
        error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, kClassKey, L"DisableProcessIsolation", REG_DWORD,
                                &one, sizeof one);
    if (!error) error = SetText(key + L"\\InprocServer32", nullptr, dll);
    if (!error) error = SetText(key + L"\\InprocServer32", L"ThreadingModel", L"Both");
    HRESULT hr = HRESULT_FROM_WIN32(error);
    // Any success code other than S_OK means that the schema was only partly accepted.
    if (SUCCEEDED(hr)) hr = PSRegisterPropertySchema(schema.c_str());
    if (hr == S_OK)
        for (const wchar_t* extension : kExtensions)
            if (!error) error = SetText(kHandlersKey + std::wstring(extension), nullptr, HANDLER_CLSID_TEXT);
    if (hr == S_OK) hr = HRESULT_FROM_WIN32(error);
    else if (SUCCEEDED(hr)) hr = E_FAIL;
    if (FAILED(hr)) {
        DllUnregisterServer();
        return hr;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

}  // extern "C"
