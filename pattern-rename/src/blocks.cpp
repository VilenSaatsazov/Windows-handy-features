#include "blocks.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <unordered_map>

std::vector<std::wstring> SplitBlocks(const std::wstring& fullName, bool folder) {
    const std::wstring name = fullName.substr(0, ExtensionOffset(fullName, folder));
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

std::vector<Block> CollectBlocks(const std::vector<Entry>& items) {
    std::vector<Block> blocks;
    std::unordered_map<std::wstring, size_t> known;
    for (size_t i = 0; i < items.size(); ++i)
        for (const auto& text : SplitBlocks(items[i].name, items[i].folder)) {
            const size_t at = known.emplace(FoldCase(text), blocks.size()).first->second;
            if (at == blocks.size()) blocks.push_back({text, {}});
            auto& list = blocks[at].items;
            if (list.empty() || list.back() != i) list.push_back(i);
        }
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) {
        if (a.items.size() != b.items.size()) return a.items.size() > b.items.size();
        return StrCmpLogicalW(a.text.c_str(), b.text.c_str()) < 0;
    });
    return blocks;
}

std::vector<bool> PickItems(const std::vector<Block>& blocks, const std::vector<BlockMark>& marks,
                            BlockMode mode, size_t itemCount) {
    std::vector<size_t> hits(itemCount);
    std::vector<bool> banned(itemCount);
    size_t chosen = 0, excluded = 0;
    for (size_t b = 0; b < blocks.size(); ++b) {
        chosen += marks[b] == BlockMark::Chosen;
        excluded += marks[b] == BlockMark::Excluded;
        for (size_t i : blocks[b].items) {
            if (marks[b] == BlockMark::Chosen) ++hits[i];
            if (marks[b] == BlockMark::Excluded) banned[i] = true;
        }
    }
    std::vector<bool> picked(itemCount);
    for (size_t i = 0; i < itemCount; ++i) {
        const bool match = !chosen ? excluded > 0 : mode == BlockMode::All ? hits[i] == chosen : hits[i] > 0;
        picked[i] = match && !banned[i];
    }
    return picked;
}
