// Explorer integration: reading the selection and renaming through the shell.
#pragma once
#include <windows.h>

#include <vector>

#include "core.h"

bool IsExplorerWindow(HWND hwnd);
std::vector<Entry> GetExplorerSelection(HWND explorer);
std::vector<Entry> EntriesFromPaths(const std::vector<std::wstring>& paths);
bool FileExists(const std::wstring& dir, const std::wstring& name);
void RenameEntries(const std::vector<Entry>& items, const std::vector<std::wstring>& newNames);
