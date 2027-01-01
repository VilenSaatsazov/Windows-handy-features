// Small registry helpers.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

struct Key {
    HKEY h = nullptr;
    Key() = default;
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    ~Key() { if (h) RegCloseKey(h); }
};

// Sorted names of the values or subkeys of a key.
std::vector<std::wstring> Names(HKEY key, bool values);
bool ReadText(HKEY key, const wchar_t* name, std::wstring& text);
