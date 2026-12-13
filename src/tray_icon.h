#pragma once

#include "settings.h"
#include "win_raii.h"

#include <windows.h>
#include <shellapi.h>

namespace dc {

// Custom window messages & tray menu command IDs
inline constexpr UINT WM_APP_TRAY = WM_APP + 1;
inline constexpr UINT WM_APP_SECOND_INSTANCE = WM_APP + 2;
inline constexpr UINT WM_APP_DUMP_DIAG = WM_APP + 3;

enum TrayCommandId : UINT {
    IDM_TOGGLE_VISIBLE = 40001,
    IDM_TOGGLE_PAUSE,
    IDM_TOGGLE_SPRINT,
    IDM_TOGGLE_RANDOM_ANIM,
    IDM_SIZE_SMALL,
    IDM_SIZE_MEDIUM,
    IDM_SIZE_LARGE,
    IDM_PLAY_DANCE,
    IDM_PLAY_POUT,
    IDM_PLAY_MARTABAK,
    IDM_PLAY_BOBA,
    IDM_PLAY_SLEEP,
    IDM_PLAY_SCRATCH,
    IDM_TOGGLE_STARTUP,
    IDM_SETTINGS,
    IDM_ABOUT,
    IDM_EXIT,
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool create(HWND ownerHwnd, HINSTANCE hInstance);
    void destroy();

    // Call when WM_TASKBARCREATED arrives after Explorer restarts.
    bool recreate();

    void updateTooltip(bool visible, bool paused);
    void showContextMenu(const AppSettings& settings, bool paused);

private:
    bool addIcon();

    HWND ownerHwnd_ = nullptr;
    HINSTANCE hInstance_ = nullptr;
    UniqueHIcon icon_;
    NOTIFYICONDATAW nid_{};
    bool added_ = false;
};

} // namespace dc
