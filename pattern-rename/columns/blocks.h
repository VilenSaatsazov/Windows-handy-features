// Splits a file name into blocks: "T_dogMale_baseColor.tga" -> T, dog, Male, base, Color.
#pragma once
#include <string>
#include <vector>

// The extension is ignored. Separators and camelCase boundaries delimit the blocks.
std::vector<std::wstring> SplitBlocks(const std::wstring& fileName);

// The texts that the sort columns show for "T_dogMale_baseColor.tga".
std::wstring ReversedName(const std::wstring& fileName);    // roloCesab_elaMgod_T
std::wstring NameByBlock(const std::wstring& fileName);     // T dog Male base Color
std::wstring ReversedBlocks(const std::wstring& fileName);  // Color base Male dog T
