#include "blocks.h"

#include <windows.h>

#include "../src/core.h"

std::vector<std::wstring> SplitBlocks(const std::wstring& fileName) {
    const std::wstring name = fileName.substr(0, ExtensionOffset(fileName, false));
    auto upper = [&](size_t i) { return i < name.size() && IsCharUpperW(name[i]); };
    auto lower = [&](size_t i) { return i < name.size() && IsCharLowerW(name[i]); };
    std::vector<std::wstring> blocks;
    bool open = false;
    for (size_t i = 0; i < name.size(); ++i) {
        if (!IsWordChar(name[i])) {
            open = false;
            continue;
        }
        // "dogMale" and "HTMLFile" are split before the last capital; "4K" stays whole.
        if (open && upper(i) && (lower(i - 1) || lower(i + 1))) open = false;
        if (!open) blocks.emplace_back();
        open = true;
        blocks.back() += name[i];
    }
    return blocks;
}

std::wstring ReversedBlocks(const std::wstring& fileName) {
    std::wstring result;
    const auto blocks = SplitBlocks(fileName);
    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) {
        if (!result.empty()) result += L' ';
        result += *it;
    }
    return result;
}
