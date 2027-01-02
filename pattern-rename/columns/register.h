// Registers the columns and connects them to the file types of this computer.
#pragma once
#include <windows.h>

HRESULT RegisterColumns(HINSTANCE module);
HRESULT UnregisterColumns(HINSTANCE module);
