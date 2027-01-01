// Explorer integration: reading the selection and renaming through the shell.
#pragma once
#include <windows.h>

#include <memory>
#include <vector>

#include "core.h"

bool IsExplorerWindow(HWND hwnd);
std::vector<Entry> GetExplorerSelection(HWND explorer);
std::vector<Entry> EntriesFromPaths(const std::vector<std::wstring>& paths);

// The items of an Explorer view and control over which of them are selected.
class FolderContents {
public:
    FolderContents();
    ~FolderContents();
    // Reads the selected items, or all items if nothing is selected.
    bool Load(HWND explorer);
    const std::vector<Entry>& Items() const { return items_; }
    // Replaces the selection. Fails when the view no longer exists.
    bool Select(const std::vector<bool>& selected);

private:
    struct View;
    std::unique_ptr<View> view_;
    std::vector<Entry> items_;
};

bool FileExists(const std::wstring& dir, const std::wstring& name);
void RenameEntries(const std::vector<Entry>& items, const std::vector<std::wstring>& newNames);
