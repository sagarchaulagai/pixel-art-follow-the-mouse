#pragma once

#include "animation_loader.h"
#include "settings.h"

#include <windows.h>

namespace dc {

// Displays the native Win32 modal Settings dialog. Returns true if user clicked OK.
bool showSettingsDialog(HINSTANCE hInstance, HWND parentHwnd, AppSettings& inOutSettings);

// Displays a concise native About dialog with runtime asset & cache status.
void showAboutDialog(HWND parentHwnd, const AnimationLoader& loader, const AppSettings& settings);

} // namespace dc
