// Checks for new releases and installs them in place.
#pragma once
#include <windows.h>

#include <string>

enum class UpdateState { None, Available, Downloading, Failed };

// Starts checking in the background. `notify` receives `message` whenever the state changes.
void StartUpdateChecks(HWND notify, UINT message);
UpdateState GetUpdateState();
std::wstring AvailableVersion();

// Downloads the available version and starts its installer, which restarts this program.
void InstallUpdate();
