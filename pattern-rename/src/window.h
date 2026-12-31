// The rename flyout: a single pattern field, a matching option and a conflict prompt.
#pragma once
#include <windows.h>

#include <vector>

#include "core.h"

// Opens the flyout, or replaces the content of the one that is already open.
// `anchor` is the window to center on and to return the focus to; it may be null.
bool ShowRenameWindow(HINSTANCE instance, HWND anchor, std::vector<Entry> items);
HWND RenameWindow();

// Shows the current update state in the open flyout, if there is one.
void RefreshRenameWindow();
