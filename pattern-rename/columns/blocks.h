// Splits a file name into blocks: "T_dogMale_baseColor.tga" -> T, dog, Male, base, Color.
#pragma once
#include <string>
#include <vector>

// The extension is ignored. Separators and camelCase boundaries delimit the blocks.
std::vector<std::wstring> SplitBlocks(const std::wstring& fileName);

// The blocks from last to first, separated by spaces: "Color base Male dog T".
std::wstring ReversedBlocks(const std::wstring& fileName);
