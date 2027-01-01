// Explorer property handlers that supply the values of the sort columns.
#include <windows.h>
#include <propsys.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <new>
#include <string>

#include "ids.h"
#include "menu.h"
#include "register.h"

using Microsoft::WRL::ComPtr;

namespace {

HINSTANCE g_module;
LONG g_references;

// Plain files are never opened; their name is enough. For images, every other property is
// passed through to and from the handler of Windows.
class Handler : public IPropertyStore,
                public IPropertyStoreCapabilities,
                public IInitializeWithFile,
                public IInitializeWithStream {
public:
    explicit Handler(bool image) : image_(image) { InterlockedIncrement(&g_references); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == __uuidof(IPropertyStore)) *out = static_cast<IPropertyStore*>(this);
        else if (iid == __uuidof(IPropertyStoreCapabilities))
            *out = static_cast<IPropertyStoreCapabilities*>(this);
        else if (!image_ && iid == __uuidof(IInitializeWithFile)) *out = static_cast<IInitializeWithFile*>(this);
        else if (image_ && iid == __uuidof(IInitializeWithStream))
            *out = static_cast<IInitializeWithStream*>(this);
        if (!*out) return E_NOINTERFACE;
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
        const HRESULT hr = SetName(path);
        ready_ = SUCCEEDED(hr);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Initialize(IStream* stream, DWORD mode) override {
        if (ready_) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        if (!stream) return E_INVALIDARG;
        ComPtr<IInitializeWithStream> init;
        HRESULT hr = CoCreateInstance(kWindowsImageClsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&init));
        if (SUCCEEDED(hr)) hr = init->Initialize(stream, mode);
        if (SUCCEEDED(hr)) hr = init.As(&inner_);
        if (FAILED(hr)) return hr;
        // A stream without a name only leaves the columns empty.
        STATSTG stat = {};
        if (SUCCEEDED(stream->Stat(&stat, STATFLAG_DEFAULT)) && stat.pwcsName) {
            hr = SetName(stat.pwcsName);
            CoTaskMemFree(stat.pwcsName);
        }
        ready_ = SUCCEEDED(hr);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE GetCount(DWORD* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        if (!ready_) return S_OK;
        const HRESULT hr = inner_ ? inner_->GetCount(count) : S_OK;
        if (SUCCEEDED(hr) && !name_.empty()) *count += (DWORD)std::size(kColumns);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetAt(DWORD index, PROPERTYKEY* key) override {
        if (!key) return E_POINTER;
        if (!ready_) return E_UNEXPECTED;
        DWORD before = 0;
        if (inner_) {
            const HRESULT hr = inner_->GetCount(&before);
            if (FAILED(hr)) return hr;
            if (index < before) return inner_->GetAt(index, key);
        }
        index -= before;
        if (name_.empty() || index >= std::size(kColumns)) return E_INVALIDARG;
        *key = {kColumnFormat, kColumns[index].id};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* value) override {
        if (!value) return E_POINTER;
        PropVariantInit(value);
        if (!ready_) return E_UNEXPECTED;
        if (key.fmtid == kColumnFormat) {
            for (const Column& column : kColumns)
                if (column.id == key.pid && !name_.empty()) return CopyText(column, value);
            return S_OK;
        }
        // An empty value with S_OK means that the property is not present.
        return inner_ ? inner_->GetValue(key, value) : S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY key, REFPROPVARIANT value) override {
        return inner_ && key.fmtid != kColumnFormat ? inner_->SetValue(key, value) : STG_E_ACCESSDENIED;
    }
    HRESULT STDMETHODCALLTYPE Commit() override { return inner_ ? inner_->Commit() : STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE IsPropertyWritable(REFPROPERTYKEY key) override {
        if (!inner_ || key.fmtid == kColumnFormat) return S_FALSE;
        ComPtr<IPropertyStoreCapabilities> capabilities;
        return SUCCEEDED(inner_.As(&capabilities)) ? capabilities->IsPropertyWritable(key) : S_OK;
    }

private:
    virtual ~Handler() { InterlockedDecrement(&g_references); }

    HRESULT SetName(const wchar_t* path) {
        try {
            const std::wstring full = path;
            name_ = full.substr(full.find_last_of(L"\\/") + 1);
            return S_OK;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        }
    }
    HRESULT CopyText(const Column& column, PROPVARIANT* value) const {
        try {
            const std::wstring text = column.text(name_);
            const size_t size = (text.size() + 1) * sizeof(wchar_t);
            value->pwszVal = (PWSTR)CoTaskMemAlloc(size);
            if (!value->pwszVal) return E_OUTOFMEMORY;
            memcpy(value->pwszVal, text.c_str(), size);
            value->vt = VT_LPWSTR;
            return S_OK;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        }
    }

    LONG count_ = 1;
    const bool image_;
    bool ready_ = false;
    std::wstring name_;
    ComPtr<IPropertyStore> inner_;
};

class Factory : public IClassFactory {
public:
    explicit Factory(bool image) : image_(image) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = iid == IID_IUnknown || iid == IID_IClassFactory ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    // The instances are static, so reference counting is not needed.
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Handler* handler = new (std::nothrow) Handler(image_);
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

private:
    const bool image_;
};
Factory g_fileFactory(false), g_imageFactory(true);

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
    if (clsid == kHandlerClsid) return g_fileFactory.QueryInterface(iid, out);
    if (clsid == kImageClsid) return g_imageFactory.QueryInterface(iid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllRegisterServer() {
    const HRESULT hr = RegisterColumns(g_module);
    if (FAILED(hr)) UnregisterColumns(g_module);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return hr;
}

STDAPI DllUnregisterServer() {
    const HRESULT hr = UnregisterColumns(g_module);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return hr;
}

// Called by "regsvr32 /i" for the settings of the current user.
STDAPI DllInstall(BOOL install, PCWSTR) {
    const LSTATUS error = install ? AddToSortMenu() : RemoveFromSortMenu();
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return HRESULT_FROM_WIN32(error);
}

}  // extern "C"
