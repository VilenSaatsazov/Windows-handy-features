// Name blocks: "T_dogMale_baseColor.tga" consists of T, dog, Male, base and Color.
#pragma once
#include <string>
#include <vector>

#include "core.h"

// Separators and camelCase boundaries delimit the blocks. The extension of a file is ignored.
std::vector<std::wstring> SplitBlocks(const std::wstring& name, bool folder);

struct Block {
    std::wstring text;
    std::vector<size_t> items;  // Ascending indices of the items whose name contains the block.
};

// Collects the blocks of all items, the most common ones first. Letter case is ignored.
std::vector<Block> CollectBlocks(const std::vector<Entry>& items);

enum class BlockMark { None, Chosen, Excluded };
enum class BlockMode { Any, All };

// Picks the items that contain any or all of the chosen blocks and none of the excluded ones.
// Without a chosen block every item qualifies if something is excluded, and none otherwise.
std::vector<bool> PickItems(const std::vector<Block>& blocks, const std::vector<BlockMark>& marks,
                            BlockMode mode, size_t itemCount);
