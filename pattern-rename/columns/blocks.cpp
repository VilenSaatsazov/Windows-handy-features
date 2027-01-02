#include "blocks.h"

#include <windows.h>

#include <algorithm>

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

static std::wstring Join(const std::vector<std::wstring>& blocks) {
    std::wstring result;
    for (const auto& block : blocks) result += (result.empty() ? L"" : L" ") + block;
    return result;
}

std::wstring NameByBlock(const std::wstring& fileName) { return Join(SplitBlocks(fileName)); }

std::wstring ReversedBlocks(const std::wstring& fileName) {
    auto blocks = SplitBlocks(fileName);
    std::reverse(blocks.begin(), blocks.end());
    return Join(blocks);
}

std::wstring ReversedName(const std::wstring& fileName) {
    std::wstring name = fileName.substr(0, ExtensionOffset(fileName, false));
    std::reverse(name.begin(), name.end());
    // Restores the order inside surrogate pairs.
    for (size_t i = 0; i + 1 < name.size(); ++i)
        if (IS_LOW_SURROGATE(name[i]) && IS_HIGH_SURROGATE(name[i + 1])) std::swap(name[i], name[i + 1]), ++i;
    return name;
}
