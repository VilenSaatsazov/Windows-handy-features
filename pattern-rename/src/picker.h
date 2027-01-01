// The block window: lists the name blocks of a folder and selects the items that contain them.
#pragma once
#include <windows.h>

// Opens the window for an Explorer window, or reloads the one that is already open.
bool ShowBlockWindow(HINSTANCE instance, HWND explorer);
void CloseBlockWindow();

// Returns the Explorer window that the block window controls if `hwnd` is the block window.
HWND BlockWindowTarget(HWND hwnd);
