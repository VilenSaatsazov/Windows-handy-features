// File name logic: pattern detection, name building, conflicts, rename order.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

// One position in the edited pattern: a plain character or a wildcard chip.
struct Cell {
    wchar_t ch = 0;
    int wild = -1;  // Index of the wildcard, or -1 for a plain character.
    bool operator==(const Cell& o) const { return ch == o.ch && wild == o.wild; }
};
using Cells = std::vector<Cell>;

// values[file][wildcard] is the text the wildcard stands for in that file.
using WildValues = std::vector<std::vector<std::wstring>>;

struct Pattern {
    Cells cells;
    WildValues values;
};

struct Entry {
    std::wstring dir;   // Parent folder without a trailing backslash.
    std::wstring name;  // Name with extension.
    bool folder = false;
};

enum class NameError { None, Empty, BadChar, BadEnd, Reserved, TooLong };

struct RenameStep {
    size_t index;
    std::wstring from;
    std::wstring to;
};

// Cyclic renames (A -> B, B -> A) need some items parked under a temporary name first.
struct RenamePlan {
    std::vector<RenameStep> park;
    std::vector<RenameStep> steps;
};

using ExistsFn = std::function<bool(const std::wstring& dir, const std::wstring& name)>;

bool IsForbiddenChar(wchar_t c);
bool IsWordChar(wchar_t c);
std::wstring FoldCase(std::wstring s);

// Returns the offset of the extension dot, or name.size() if there is no extension.
size_t ExtensionOffset(const std::wstring& name, bool folder);

Pattern BuildPattern(const std::vector<std::wstring>& names, const std::vector<bool>& folders,
                     bool byCharacters);
std::wstring ApplyPattern(const Cells& cells, const std::vector<std::wstring>& values);
NameError CheckName(const std::wstring& name);

// Returns the indices of the items whose new name clashes with another item or an existing file.
std::vector<size_t> FindConflicts(const std::vector<Entry>& items,
                                  const std::vector<std::wstring>& newNames,
                                  const ExistsFn& exists);

// Adds .0001, .0002, ... before the extension of every conflicting name.
void NumberConflicts(const std::vector<Entry>& items, const std::vector<size_t>& conflicts,
                     std::vector<std::wstring>& newNames, const ExistsFn& exists);

RenamePlan PlanRenames(const std::vector<Entry>& items, const std::vector<std::wstring>& newNames);
