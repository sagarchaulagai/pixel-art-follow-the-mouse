#include "app.h"
#include "json_lite.h"
#include "settings_dialog.h"

#include <wtsapi32.h>
#include <algorithm>
#include <cmath>
#include <fstream>

namespace dc {

namespace {

constexpr UINT_PTR kMainTimerId = 1;
constexpr UINT kTimerMovingMs = 33;       // ~30 FPS for smooth movement & sprint
constexpr UINT kTimerSpecialAnimMs = 80;  // ~12.5 Hz for 8-10 FPS dance/boba/martabak/pout
constexpr UINT kTimerIdleStaticMs = 160;  // ~6 Hz cursor check while sitting still
constexpr UINT kTimerSleepingMs = 250;    // 4 Hz check while sleeping

} // namespace

CompanionApp::~CompanionApp() {
    shutdown();
}

uint64_t CompanionApp::hashFrameKey(const std::string& clipName, int frameIndex) noexcept {
    // FNV-1a 64-bit hash over clip name + frame index
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : clipName) {
        h ^= c;
        h *= 1099511628211ull;
    }
    h ^= static_cast<uint64_t>(frameIndex) + 0x9e3779b97f4a7c15ull;
    h *= 1099511628211ull;
    return h == 0 ? 1 : h;
}

bool CompanionApp::initialize(HINSTANCE hInstance, const LaunchOptions& options) {
    hInstance_ = hInstance;
    launchOptions_ = options;

    ::QueryPerformanceFrequency(&qpcFreq_);
    ::QueryPerformanceCounter(&lastTickQpc_);

    // 1. Load user settings and synchronize Windows startup registration
    loadSettings(settings_);
    syncStartupRegistration(settings_, !launchOptions_.skipStartupSync);
    if (launchOptions_.forceHidden) {
        settings_.visible = false;
    }

    // 2. Initialize unified animation loader with bounded LRU atlas cache
    size_t cacheBytes = static_cast<size_t>(settings_.memoryCacheLimitMB) * 1024u * 1024u;
    loader_.initialize(cacheBytes);

    // 3. Create hidden top-level controller window (NOT HWND_MESSAGE so it receives broadcasts!)
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = controllerWndProc;
    wc.hInstance = hInstance_;
    wc.lpszClassName = kControllerClassName;
    ::RegisterClassExW(&wc);

    wmTaskbarCreated_ = ::RegisterWindowMessageW(L"TaskbarCreated");

    controllerHwnd_ = ::CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kControllerClassName,
        L"DesktopCompanionController",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInstance_,
        this
    );
    if (!controllerHwnd_) return false;

    // 4. Register for Windows session lock/unlock & monitor display power state notifications
    wtsRegistered_ = (::WTSRegisterSessionNotification(controllerHwnd_, NOTIFY_FOR_THIS_SESSION) != FALSE);
    powerDisplayNotify_ = ::RegisterPowerSettingNotification(
        controllerHwnd_, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);

    // 5. Create system tray icon
    tray_.create(controllerHwnd_, hInstance_);
    tray_.updateTooltip(settings_.visible, paused_);

    // 6. Create transparent click-through character overlay window
    movement_.initNearCursor();
    int initPhys = overlay_.computePhysicalSizeForPoint(
        static_cast<int>(movement_.x()), static_cast<int>(movement_.y()), settings_.characterSize);
    if (!overlay_.create(hInstance_, initPhys)) {
        return false;
    }

    stateMachine_.resetToIdle(settings_);
    triggerInitialPlayIfRequested();

    // 7. Apply initial visibility & timer state
    setVisible(settings_.visible, false);

    if (!launchOptions_.diagDumpPath.empty()) {
        writeDiagnosticDump(launchOptions_.diagDumpPath);
    }

    return true;
}

void CompanionApp::triggerInitialPlayIfRequested() {
    if (launchOptions_.initialPlayAnim.empty()) return;
    int halfPx = std::max(24, overlay_.computePhysicalSizeForPoint(
        static_cast<int>(movement_.x()), static_cast<int>(movement_.y()), settings_.characterSize) / 2);
    const auto& a = launchOptions_.initialPlayAnim;
    if (a == "dance" || a == "dance_loop") {
        stateMachine_.triggerManualAnimation(CompanionState::Dancing, movement_, halfPx);
    } else if (a == "pout" || a == "pouting" || a == "corner_pout") {
        stateMachine_.triggerCornerPout(movement_, halfPx, loader_);
    } else if (a == "snack") {
        stateMachine_.triggerSnackBreak(loader_);
    } else if (a == "martabak" || a == "eat_martabak") {
        stateMachine_.triggerManualAnimation(CompanionState::EatingMartabak, movement_, halfPx);
    } else if (a == "boba" || a == "drink_boba") {
        stateMachine_.triggerManualAnimation(CompanionState::DrinkingBoba, movement_, halfPx);
    } else if (a == "sleep" || a == "sleeping") {
        stateMachine_.triggerManualAnimation(CompanionState::Sleeping, movement_, halfPx);
    } else if (a == "sleepy" || a == "tired" || a == "tired_yawn") {
        stateMachine_.triggerSleepyRoutine(loader_);
    } else if (a == "scratch" || a == "scratch_self") {
        stateMachine_.triggerManualAnimation(CompanionState::ScratchSelf, movement_, halfPx);
    }
}

int CompanionApp::runMessageLoop() {
    MSG msg{};
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void CompanionApp::shutdown() {
    stopTimer();
    if (powerDisplayNotify_) {
        ::UnregisterPowerSettingNotification(powerDisplayNotify_);
        powerDisplayNotify_ = nullptr;
    }
    if (wtsRegistered_ && controllerHwnd_) {
        ::WTSUnRegisterSessionNotification(controllerHwnd_);
        wtsRegistered_ = false;
    }
    tray_.destroy();
    overlay_.destroy();
    loader_.evictAll();
    if (controllerHwnd_) {
        ::DestroyWindow(controllerHwnd_);
        controllerHwnd_ = nullptr;
    }
}

void CompanionApp::stopTimer() {
    if (controllerHwnd_ && currentTimerMs_ != 0) {
        ::KillTimer(controllerHwnd_, kMainTimerId);
        currentTimerMs_ = 0;
    }
}

void CompanionApp::updateAdaptiveTimer(UINT desiredMs) {
    if (!controllerHwnd_) return;
    if (desiredMs == 0) {
        stopTimer();
        return;
    }
    if (currentTimerMs_ != desiredMs) {
        ::SetTimer(controllerHwnd_, kMainTimerId, desiredMs, nullptr);
        currentTimerMs_ = desiredMs;
    }
}

void CompanionApp::trimWorkingSet() {
    ::SetProcessWorkingSetSize(::GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

void CompanionApp::setVisible(bool visible, bool persist) {
    settings_.visible = visible;
    if (persist) {
        saveSettings(settings_);
    }

    tray_.updateTooltip(settings_.visible, paused_);

    if (!settings_.visible) {
        stopTimer();
        overlay_.setVisible(false);
        movement_.forceCancelSprint();
        // Release decoded sprite atlases and trim memory footprint while hidden
        loader_.evictAll();
        trimWorkingSet();
        return;
    }

    if (!paused_ && !sessionLocked_ && !displayOff_ && !systemSuspended_) {
        ::QueryPerformanceCounter(&lastTickQpc_);
        movement_.resetCursorTracking();
        movement_.refreshMonitors();
        int phys = overlay_.computePhysicalSizeForPoint(
            static_cast<int>(movement_.x()), static_cast<int>(movement_.y()), settings_.characterSize);
        movement_.clampToValidMonitor(phys / 2);

        overlay_.setVisible(true);
        // Immediately render first frame so there is zero blank delay
        auto resolved = loader_.resolveFrame(stateMachine_.currentClipName(), stateMachine_.currentFrameIndex());
        overlay_.present(
            resolved,
            static_cast<int>(std::lround(movement_.x())),
            static_cast<int>(std::lround(movement_.y())),
            phys,
            hashFrameKey(stateMachine_.currentClipName(), stateMachine_.currentFrameIndex()),
            true
        );
        updateAdaptiveTimer(kTimerMovingMs);
    } else {
        overlay_.setVisible(true);
    }
}

void CompanionApp::setPaused(bool paused) {
    paused_ = paused;
    tray_.updateTooltip(settings_.visible, paused_);
    if (paused_) {
        stopTimer();
        movement_.forceCancelSprint();
    } else if (settings_.visible && !sessionLocked_ && !displayOff_ && !systemSuspended_) {
        ::QueryPerformanceCounter(&lastTickQpc_);
        movement_.resetCursorTracking();
        updateAdaptiveTimer(kTimerMovingMs);
    }
}

void CompanionApp::applySettings(const AppSettings& updated) {
    bool startupChanged = (updated.startWithWindows != settings_.startWithWindows);
    bool visibleChanged = (updated.visible != settings_.visible);
    bool sizeChanged = (updated.characterSize != settings_.characterSize);

    settings_ = updated;
    settings_.clamp();
    settings_.startupInitialized = true;

    if (startupChanged) {
        setStartupRegistration(settings_.startWithWindows);
    }
    loader_.setCacheLimitBytes(static_cast<size_t>(settings_.memoryCacheLimitMB) * 1024u * 1024u);
    stateMachine_.onSettingsUpdated(settings_);
    saveSettings(settings_);

    if (visibleChanged) {
        setVisible(settings_.visible, false);
    } else if (sizeChanged && settings_.visible) {
        int phys = overlay_.computePhysicalSizeForPoint(
            static_cast<int>(movement_.x()), static_cast<int>(movement_.y()), settings_.characterSize);
        movement_.clampToValidMonitor(phys / 2);
        auto resolved = loader_.resolveFrame(stateMachine_.currentClipName(), stateMachine_.currentFrameIndex());
        overlay_.present(
            resolved,
            static_cast<int>(std::lround(movement_.x())),
            static_cast<int>(std::lround(movement_.y())),
            phys,
            hashFrameKey(stateMachine_.currentClipName(), stateMachine_.currentFrameIndex()),
            true
        );
    }
}

void CompanionApp::onTick() {
    if (!settings_.visible || paused_ || sessionLocked_ || displayOff_ || systemSuspended_) {
        stopTimer();
        return;
    }

    LARGE_INTEGER now{};
    ::QueryPerformanceCounter(&now);
    double dt = static_cast<double>(now.QuadPart - lastTickQpc_.QuadPart) /
                static_cast<double>(std::max<LONGLONG>(1, qpcFreq_.QuadPart));
    lastTickQpc_ = now;
    dt = std::clamp(dt, 0.001, 0.1);

    int physSize = overlay_.computePhysicalSizeForPoint(
        static_cast<int>(std::lround(movement_.x())),
        static_cast<int>(std::lround(movement_.y())),
        settings_.characterSize
    );

    MovementCommand moveCmd = stateMachine_.getMovementCommand(lastMove_, settings_);
    MovementOutput move = movement_.update(dt, settings_, physSize / 2, moveCmd);
    lastMove_ = move;

    AnimationFrameOutput anim = stateMachine_.update(dt, move, movement_, physSize / 2, settings_, loader_);

    // Resolve and present current frame (no-op if stationary on same frame!)
    ResolvedFrame resolved = loader_.resolveFrame(anim.clipName, anim.frameIndex);
    overlay_.present(
        resolved,
        static_cast<int>(std::lround(move.posX)),
        static_cast<int>(std::lround(move.posY)),
        physSize,
        hashFrameKey(anim.clipName, anim.frameIndex)
    );

    // Periodically release rarely-used special atlases when sitting idle or sleeping
    if (anim.isStaticIdle || anim.isSleeping) {
        cachePruneTimerSec_ += dt;
        if (cachePruneTimerSec_ >= 45.0) {
            cachePruneTimerSec_ = 0.0;
            if (loader_.loadedAtlasCount() > 1) {
                loader_.evictUnusedExcept("character");
                trimWorkingSet();
            }
        }
    } else {
        cachePruneTimerSec_ = 0.0;
    }

    // Periodically ensure TOPMOST z-order stays above newly opened windows without stealing focus
    topmostRefreshSec_ += dt;
    if (topmostRefreshSec_ >= 5.0) {
        topmostRefreshSec_ = 0.0;
        overlay_.ensureTopmost();
    }

    // Adaptive timer selection: high FPS only while moving; low frequency while idle/sleeping
    UINT nextMs = kTimerSpecialAnimMs;
    if (anim.isMovingState || move.moving || move.cursorMovedRecently) {
        nextMs = kTimerMovingMs;
    } else if (anim.isSleeping) {
        nextMs = kTimerSleepingMs;
    } else if (anim.isStaticIdle) {
        nextMs = kTimerIdleStaticMs;
    }
    updateAdaptiveTimer(nextMs);
}

void CompanionApp::onTrayCommand(UINT cmdId) {
    switch (cmdId) {
        case IDM_TOGGLE_VISIBLE:
            setVisible(!settings_.visible, true);
            break;
        case IDM_TOGGLE_PAUSE:
            setPaused(!paused_);
            break;
        case IDM_TOGGLE_SPRINT:
            settings_.sprintEnabled = !settings_.sprintEnabled;
            if (!settings_.sprintEnabled) movement_.forceCancelSprint();
            saveSettings(settings_);
            break;
        case IDM_TOGGLE_RANDOM_ANIM:
            settings_.randomAnimationsEnabled = !settings_.randomAnimationsEnabled;
            saveSettings(settings_);
            break;
        case IDM_SIZE_SMALL: {
            AppSettings s = settings_;
            s.characterSize = 64;
            applySettings(s);
            break;
        }
        case IDM_SIZE_MEDIUM: {
            AppSettings s = settings_;
            s.characterSize = 80;
            applySettings(s);
            break;
        }
        case IDM_SIZE_LARGE: {
            AppSettings s = settings_;
            s.characterSize = 96;
            applySettings(s);
            break;
        }
        case IDM_PLAY_DANCE:
        case IDM_PLAY_POUT:
        case IDM_PLAY_MARTABAK:
        case IDM_PLAY_BOBA:
        case IDM_PLAY_SLEEP:
        case IDM_PLAY_SCRATCH: {
            if (!settings_.visible) setVisible(true, true);
            if (paused_) setPaused(false);
            movement_.forceCancelSprint(settings_.sprintCooldownSec);
            int halfPx = std::max(24, overlay_.computePhysicalSizeForPoint(
                static_cast<int>(movement_.x()), static_cast<int>(movement_.y()), settings_.characterSize) / 2);
            CompanionState target = CompanionState::Dancing;
            if (cmdId == IDM_PLAY_POUT) target = CompanionState::GoingToCornerToPout;
            else if (cmdId == IDM_PLAY_MARTABAK) target = CompanionState::EatingMartabak;
            else if (cmdId == IDM_PLAY_BOBA) target = CompanionState::DrinkingBoba;
            else if (cmdId == IDM_PLAY_SLEEP) target = CompanionState::Tired;
            else if (cmdId == IDM_PLAY_SCRATCH) target = CompanionState::ScratchSelf;
            stateMachine_.triggerManualAnimation(target, movement_, halfPx);
            updateAdaptiveTimer(target == CompanionState::GoingToCornerToPout ? kTimerMovingMs : kTimerSpecialAnimMs);
            onTick();
            break;
        }
        case IDM_TOGGLE_STARTUP:
            settings_.startWithWindows = !settings_.startWithWindows;
            settings_.startupInitialized = true;
            setStartupRegistration(settings_.startWithWindows);
            saveSettings(settings_);
            break;
        case IDM_SETTINGS:
            if (!settingsDialogOpen_) {
                settingsDialogOpen_ = true;
                AppSettings edited = settings_;
                if (showSettingsDialog(hInstance_, controllerHwnd_, edited)) {
                    applySettings(edited);
                }
                settingsDialogOpen_ = false;
            }
            break;
        case IDM_ABOUT:
            showAboutDialog(controllerHwnd_, loader_, settings_);
            break;
        case IDM_EXIT:
            saveSettings(settings_);
            ::PostQuitMessage(0);
            break;
        default:
            break;
    }
}

void CompanionApp::writeDiagnosticDump(const std::wstring& path) {
    JsonValue::Object root;
    root["assetSource"] = loader_.assetSourceDescription();
    root["animationCount"] = loader_.totalAnimationCount();
    root["loadedAtlases"] = loader_.loadedAtlasCount();
    root["cachedBytes"] = static_cast<double>(loader_.currentCachedBytes());
    root["canonicalSize"] = loader_.canonicalSize();
    root["visible"] = settings_.visible;
    root["characterSize"] = settings_.characterSize;
    root["physicalSize"] = overlay_.currentPhysicalSize();
    root["state"] = companionStateName(stateMachine_.state());
    root["currentClip"] = stateMachine_.currentClipName();
    root["posX"] = static_cast<int>(std::lround(movement_.x()));
    root["posY"] = static_cast<int>(std::lround(movement_.y()));
    root["sprintCooldownRemaining"] = movement_.sprintCooldownRemaining();
    root["monitorCount"] = movement_.monitorCount();
    root["startupRegistered"] = isStartupRegistered();

    JsonValue::Array anims;
    for (const auto& name : loader_.listAnimations()) {
        anims.push_back(name);
    }
    root["animations"] = JsonValue(std::move(anims));

    JsonValue::Array mons;
    for (const auto& r : movement_.monitors()) {
        JsonValue::Object mo;
        mo["left"] = static_cast<int>(r.left);
        mo["top"] = static_cast<int>(r.top);
        mo["right"] = static_cast<int>(r.right);
        mo["bottom"] = static_cast<int>(r.bottom);
        mons.push_back(JsonValue(std::move(mo)));
    }
    root["monitors"] = JsonValue(std::move(mons));

    std::ofstream ofs(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        ofs << serializeJson(JsonValue(std::move(root)), 2);
    }
}

LRESULT CALLBACK CompanionApp::controllerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* self = reinterpret_cast<CompanionApp*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }
    auto* self = reinterpret_cast<CompanionApp*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->handleMessage(hwnd, msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CompanionApp::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (wmTaskbarCreated_ != 0 && msg == wmTaskbarCreated_) {
        // Explorer restarted: automatically restore the system tray icon
        tray_.recreate();
        tray_.updateTooltip(settings_.visible, paused_);
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == kMainTimerId) {
                onTick();
            }
            return 0;

        case WM_APP_TRAY: {
            UINT ev = LOWORD(lParam);
            if (ev == WM_LBUTTONUP) {
                setVisible(!settings_.visible, true);
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                tray_.showContextMenu(settings_, paused_);
            }
            return 0;
        }

        case WM_APP_SECOND_INSTANCE:
            // A second launch was attempted: ensure companion is visible if hidden
            if (!settings_.visible) {
                setVisible(true, true);
            } else {
                overlay_.ensureTopmost();
            }
            return 0;

        case WM_APP_DUMP_DIAG:
            if (!launchOptions_.diagDumpPath.empty()) {
                writeDiagnosticDump(launchOptions_.diagDumpPath);
            }
            return 0;

        case WM_COMMAND:
            onTrayCommand(LOWORD(wParam));
            return 0;

        case WM_DISPLAYCHANGE:
            movement_.refreshMonitors();
            if (settings_.visible) {
                int phys = overlay_.computePhysicalSizeForPoint(
                    static_cast<int>(movement_.x()), static_cast<int>(movement_.y()), settings_.characterSize);
                movement_.clampToValidMonitor(phys / 2);
                onTick();
            }
            return 0;

        case WM_WTSSESSION_CHANGE:
            if (wParam == WTS_SESSION_LOCK) {
                sessionLocked_ = true;
                stopTimer();
                loader_.evictAll();
                trimWorkingSet();
            } else if (wParam == WTS_SESSION_UNLOCK) {
                sessionLocked_ = false;
                if (settings_.visible && !paused_ && !displayOff_ && !systemSuspended_) {
                    ::QueryPerformanceCounter(&lastTickQpc_);
                    movement_.resetCursorTracking();
                    updateAdaptiveTimer(kTimerIdleStaticMs);
                    onTick();
                }
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMSUSPEND) {
                systemSuspended_ = true;
                stopTimer();
                loader_.evictAll();
                trimWorkingSet();
            } else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                systemSuspended_ = false;
                movement_.refreshMonitors();
                if (settings_.visible && !paused_ && !sessionLocked_ && !displayOff_) {
                    ::QueryPerformanceCounter(&lastTickQpc_);
                    movement_.resetCursorTracking();
                    updateAdaptiveTimer(kTimerIdleStaticMs);
                    onTick();
                }
            } else if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0) {
                const auto* pbs = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
                if (::IsEqualGUID(pbs->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) &&
                    pbs->DataLength == sizeof(DWORD)) {
                    DWORD state = *reinterpret_cast<const DWORD*>(pbs->Data);
                    if (state == 0) { // Display off
                        displayOff_ = true;
                        stopTimer();
                    } else { // Display on or dimmed
                        bool wasOff = displayOff_;
                        displayOff_ = false;
                        if (wasOff && settings_.visible && !paused_ && !sessionLocked_ && !systemSuspended_) {
                            ::QueryPerformanceCounter(&lastTickQpc_);
                            movement_.resetCursorTracking();
                            updateAdaptiveTimer(kTimerIdleStaticMs);
                            onTick();
                        }
                    }
                }
            }
            return TRUE;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wParam) {
                saveSettings(settings_);
                shutdown();
            }
            return 0;

        case WM_DESTROY:
            ::PostQuitMessage(0);
            return 0;

        default:
            return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace dc
