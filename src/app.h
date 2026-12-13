#pragma once

#include "animation_loader.h"
#include "movement.h"
#include "overlay_window.h"
#include "settings.h"
#include "state_machine.h"
#include "tray_icon.h"

#include <windows.h>
#include <cstdint>
#include <string>

namespace dc {

struct LaunchOptions {
    bool forceHidden = false;
    bool skipStartupSync = false;
    std::string initialPlayAnim;
    std::wstring diagDumpPath;
};

class CompanionApp {
public:
    static constexpr wchar_t kControllerClassName[] = L"DesktopCompanion_ControllerWnd_v1";

    CompanionApp() = default;
    ~CompanionApp();

    CompanionApp(const CompanionApp&) = delete;
    CompanionApp& operator=(const CompanionApp&) = delete;

    bool initialize(HINSTANCE hInstance, const LaunchOptions& options);
    int runMessageLoop();
    void shutdown();

private:
    static LRESULT CALLBACK controllerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void onTick();
    void onTrayCommand(UINT cmdId);
    void setVisible(bool visible, bool persist);
    void setPaused(bool paused);
    void applySettings(const AppSettings& updated);
    void updateAdaptiveTimer(UINT desiredMs);
    void stopTimer();
    void trimWorkingSet();
    void writeDiagnosticDump(const std::wstring& path);
    void triggerInitialPlayIfRequested();

    static uint64_t hashFrameKey(const std::string& clipName, int frameIndex) noexcept;

    HINSTANCE hInstance_ = nullptr;
    HWND controllerHwnd_ = nullptr;
    UINT wmTaskbarCreated_ = 0;
    HPOWERNOTIFY powerDisplayNotify_ = nullptr;
    bool wtsRegistered_ = false;

    LaunchOptions launchOptions_{};
    AppSettings settings_{};
    AnimationLoader loader_;
    MovementController movement_;
    AnimationStateMachine stateMachine_;
    OverlayWindow overlay_;
    TrayIcon tray_;

    bool paused_ = false;
    bool sessionLocked_ = false;
    bool displayOff_ = false;
    bool systemSuspended_ = false;
    bool settingsDialogOpen_ = false;

    UINT currentTimerMs_ = 0;
    LARGE_INTEGER qpcFreq_{};
    LARGE_INTEGER lastTickQpc_{};
    double cachePruneTimerSec_ = 0.0;
    double topmostRefreshSec_ = 0.0;
    MovementOutput lastMove_{};
};

} // namespace dc
