#include "registry.h"

#include <algorithm>

std::vector<std::wstring> Names(HKEY key, bool values) {
    std::vector<std::wstring> names;
    std::vector<wchar_t> name(16384);
    for (DWORD i = 0;; ++i) {
        DWORD size = (DWORD)name.size();
        const LSTATUS error =
            values ? RegEnumValueW(key, i, name.data(), &size, nullptr, nullptr, nullptr, nullptr)
                   : RegEnumKeyExW(key, i, name.data(), &size, nullptr, nullptr, nullptr, nullptr);
        if (error) break;
        names.push_back(name.data());
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool ReadText(HKEY key, const wchar_t* name, std::wstring& text) {
    DWORD size = 0;
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &size)) return false;
    text.resize(size / sizeof(wchar_t));
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, &text[0], &size)) return false;
    text.resize(wcslen(text.c_str()));
    return true;
}
