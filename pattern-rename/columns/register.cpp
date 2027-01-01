#include "register.h"

#include <propsys.h>

#include <algorithm>
#include <set>
#include <string>

#include "ids.h"
#include "registry.h"

namespace {

constexpr wchar_t kFileClass[] = L"SOFTWARE\\Classes\\CLSID\\" HANDLER_CLSID_TEXT;
constexpr wchar_t kImageClass[] = L"SOFTWARE\\Classes\\CLSID\\" IMAGE_CLSID_TEXT;
constexpr wchar_t kHandlers[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PropertySystem\\PropertyHandlers";

bool Same(const std::wstring& a, const wchar_t* b) { return !lstrcmpiW(a.c_str(), b); }

LSTATUS SetText(const std::wstring& key, const wchar_t* name, const std::wstring& text) {
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, key.c_str(), name, REG_SZ, text.c_str(),
                           (DWORD)((text.size() + 1) * sizeof(wchar_t)));
}

std::wstring HandlerKey(const std::wstring& extension) { return std::wstring(kHandlers) + L"\\" + extension; }

// Returns the class registered for an extension, or an empty string.
std::wstring CurrentHandler(const std::wstring& extension) {
    Key key;
    std::wstring text;
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, HandlerKey(extension).c_str(), 0, KEY_READ, &key.h))
        ReadText(key.h, nullptr, text);
    return text;
}

bool HasOldStyleHandler(const std::wstring& extension) {
    for (const std::wstring& base : {extension, L"SystemFileAssociations\\" + extension}) {
        Key key;
        if (!RegOpenKeyExW(HKEY_CLASSES_ROOT, (base + L"\\ShellEx\\PropertyHandler").c_str(), 0, KEY_READ, &key.h))
            return true;
    }
    return false;
}

// Shortcuts and the virtual folders of Windows are not ordinary files.
bool IsSpecial(const std::wstring& extension) {
    for (const wchar_t* special : {L".lnk", L".url", L".pif", L".scf", L".website"})
        if (Same(extension, special)) return true;
    return extension.size() > 3 && Same(extension.substr(extension.size() - 3), L"-ms");
}

std::vector<std::wstring> HandledExtensions() {
    Key key;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kHandlers, 0, KEY_READ, &key.h)) return {};
    return Names(key.h, false);
}

bool ModulePaths(HINSTANCE module, std::wstring& dll, std::wstring& schema) {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (!length || length == MAX_PATH) return false;
    dll = path;
    schema = dll.substr(0, dll.rfind(L'\\') + 1) + L"columns.propdesc";
    return true;
}

LSTATUS RegisterClass(const std::wstring& key, const wchar_t* title, const std::wstring& dll) {
    LSTATUS error = SetText(key, nullptr, title);
    if (!error) error = SetText(key + L"\\InprocServer32", nullptr, dll);
    if (!error) error = SetText(key + L"\\InprocServer32", L"ThreadingModel", L"Both");
    return error;
}

// Windows reads from these numbers how to open and save a file for its image handler.
LSTATUS CopyImageOptions() {
    Key source, target;
    LSTATUS error = RegOpenKeyExW(HKEY_CLASSES_ROOT, L"CLSID\\" WINDOWS_IMAGE_CLSID_TEXT, 0, KEY_READ, &source.h);
    if (!error) error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kImageClass, 0, KEY_SET_VALUE, &target.h);
    if (error) return error;
    for (const auto& name : Names(source.h, true)) {
        DWORD data = 0, size = sizeof data;
        if (!RegGetValueW(source.h, nullptr, name.c_str(), RRF_RT_REG_DWORD, nullptr, &data, &size) && !error)
            error = RegSetValueExW(target.h, name.c_str(), 0, REG_DWORD, (const BYTE*)&data, sizeof data);
    }
    return error;
}

void ConnectExtensions() {
    std::set<std::wstring> extensions = {L".tga"};
    for (const auto& name : Names(HKEY_CLASSES_ROOT, false))
        if (name.size() > 1 && name[0] == L'.') extensions.insert(name);
    for (const auto& name : HandledExtensions()) extensions.insert(name);
    for (const auto& extension : extensions) {
        const std::wstring current = CurrentHandler(extension);
        // Handlers of other programs supply data of their own, so they stay in place.
        if (Same(current, WINDOWS_IMAGE_CLSID_TEXT)) SetText(HandlerKey(extension), nullptr, IMAGE_CLSID_TEXT);
        else if (current.empty() && !IsSpecial(extension) && !HasOldStyleHandler(extension))
            SetText(HandlerKey(extension), nullptr, HANDLER_CLSID_TEXT);
    }
}

void DisconnectExtensions() {
    for (const auto& extension : HandledExtensions()) {
        const std::wstring current = CurrentHandler(extension), path = HandlerKey(extension);
        if (Same(current, IMAGE_CLSID_TEXT)) SetText(path, nullptr, WINDOWS_IMAGE_CLSID_TEXT);
        if (!Same(current, HANDLER_CLSID_TEXT)) continue;
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, path.c_str(), nullptr);
        DWORD keys = 1, values = 1;
        {
            Key key;
            if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_READ, &key.h))
                RegQueryInfoKeyW(key.h, nullptr, nullptr, nullptr, &keys, nullptr, nullptr, &values, nullptr,
                                 nullptr, nullptr, nullptr);
        }
        if (!keys && !values) RegDeleteKeyW(HKEY_LOCAL_MACHINE, path.c_str());
    }
}

}  // namespace

HRESULT RegisterColumns(HINSTANCE module) {
    std::wstring dll, schema;
    if (!ModulePaths(module, dll, schema)) return E_FAIL;
    LSTATUS error = RegisterClass(kFileClass, L"Pattern Rename sort columns", dll);
    if (!error) error = RegisterClass(kImageClass, L"Pattern Rename sort columns for images", dll);
    // Handlers that are initialized with a path must run inside the calling process.
    const DWORD one = 1;
    if (!error)
        error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, kFileClass, L"DisableProcessIsolation", REG_DWORD, &one,
                                sizeof one);
    if (!error) error = CopyImageOptions();
    if (error) return HRESULT_FROM_WIN32(error);
    // Any success code other than S_OK means that the schema was only partly accepted.
    const HRESULT hr = PSRegisterPropertySchema(schema.c_str());
    if (hr != S_OK) return FAILED(hr) ? hr : E_FAIL;
    ConnectExtensions();
    return S_OK;
}

HRESULT UnregisterColumns(HINSTANCE module) {
    std::wstring dll, schema;
    if (!ModulePaths(module, dll, schema)) return E_FAIL;
    DisconnectExtensions();
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kFileClass);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kImageClass);
    return PSUnregisterPropertySchema(schema.c_str());
}
