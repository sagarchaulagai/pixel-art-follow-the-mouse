#include "settings_dialog.h"
#include "resource.h"

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

namespace dc {

namespace {

void setEditDouble(HWND dlg, int id, double val, int precision = 1) {
    wchar_t buf[64]{};
    if (precision == 0) {
        std::swprintf(buf, _countof(buf), L"%d", static_cast<int>(val + 0.5));
    } else if (precision == 2) {
        std::swprintf(buf, _countof(buf), L"%.2f", val);
    } else {
        std::swprintf(buf, _countof(buf), L"%.1f", val);
    }
    ::SetDlgItemTextW(dlg, id, buf);
}

void setEditInt(HWND dlg, int id, int val) {
    ::SetDlgItemInt(dlg, id, static_cast<UINT>(val), TRUE);
}

double getEditDouble(HWND dlg, int id, double fallback) {
    wchar_t buf[64]{};
    if (::GetDlgItemTextW(dlg, id, buf, _countof(buf)) <= 0) return fallback;
    wchar_t* end = nullptr;
    double v = std::wcstod(buf, &end);
    return (end != buf) ? v : fallback;
}

int getEditInt(HWND dlg, int id, int fallback) {
    BOOL ok = FALSE;
    UINT v = ::GetDlgItemInt(dlg, id, &ok, TRUE);
    return ok ? static_cast<int>(v) : fallback;
}

void populateDialog(HWND dlg, const AppSettings& s) {
    ::CheckDlgButton(dlg, IDC_CHK_VISIBLE, s.visible ? BST_CHECKED : BST_UNCHECKED);
    ::CheckDlgButton(dlg, IDC_CHK_STARTUP, s.startWithWindows ? BST_CHECKED : BST_UNCHECKED);
    ::CheckDlgButton(dlg, IDC_CHK_SPRINT, s.sprintEnabled ? BST_CHECKED : BST_UNCHECKED);
    ::CheckDlgButton(dlg, IDC_CHK_RANDOM_ANIM, s.randomAnimationsEnabled ? BST_CHECKED : BST_UNCHECKED);

    setEditInt(dlg, IDC_EDIT_CHAR_SIZE, s.characterSize);
    setEditDouble(dlg, IDC_EDIT_STOP_DIST, s.cursorStopDistance, 0);
    setEditDouble(dlg, IDC_EDIT_WALK_SPEED, s.walkSpeed, 0);
    setEditDouble(dlg, IDC_EDIT_SPRINT_SPEED, s.sprintSpeed, 0);
    setEditDouble(dlg, IDC_EDIT_SPRINT_DIST, s.sprintActivationDistance, 0);
    setEditDouble(dlg, IDC_EDIT_SPRINT_COOLDOWN, s.sprintCooldownSec, 0);
    setEditDouble(dlg, IDC_EDIT_MOUSE_VEL, s.mouseVelocityThreshold, 0);
    setEditDouble(dlg, IDC_EDIT_ANIM_FPS, s.animationFps, 1);
    setEditInt(dlg, IDC_EDIT_CACHE_MB, s.memoryCacheLimitMB);
    setEditDouble(dlg, IDC_EDIT_SLEEP_TIMEOUT, s.sleepTimeoutSec, 0);

    setEditDouble(dlg, IDC_EDIT_SNACK_INTERVAL, s.snackIntervalSec, 0);
    setEditDouble(dlg, IDC_EDIT_POUT_INTERVAL, s.poutIntervalSec, 0);
    setEditDouble(dlg, IDC_EDIT_SLEEP_INTERVAL, s.sleepRoutineIntervalSec, 0);
    setEditDouble(dlg, IDC_EDIT_RAND_MIN, s.randomAnimMinSec, 0);
    setEditDouble(dlg, IDC_EDIT_RAND_MAX, s.randomAnimMaxSec, 0);
    setEditDouble(dlg, IDC_EDIT_PROB_DANCE, s.probDance, 2);
    setEditDouble(dlg, IDC_EDIT_PROB_MARTABAK, s.probEatMartabak, 2);
    setEditDouble(dlg, IDC_EDIT_PROB_BOBA, s.probDrinkBoba, 2);
    setEditDouble(dlg, IDC_EDIT_PROB_POUT, s.probPout, 2);
    setEditDouble(dlg, IDC_EDIT_PROB_SCRATCH, s.probScratch, 2);
}

void readDialog(HWND dlg, AppSettings& s) {
    s.visible = (::IsDlgButtonChecked(dlg, IDC_CHK_VISIBLE) == BST_CHECKED);
    s.startWithWindows = (::IsDlgButtonChecked(dlg, IDC_CHK_STARTUP) == BST_CHECKED);
    s.sprintEnabled = (::IsDlgButtonChecked(dlg, IDC_CHK_SPRINT) == BST_CHECKED);
    s.randomAnimationsEnabled = (::IsDlgButtonChecked(dlg, IDC_CHK_RANDOM_ANIM) == BST_CHECKED);

    s.characterSize = getEditInt(dlg, IDC_EDIT_CHAR_SIZE, s.characterSize);
    s.cursorStopDistance = getEditDouble(dlg, IDC_EDIT_STOP_DIST, s.cursorStopDistance);
    s.walkSpeed = getEditDouble(dlg, IDC_EDIT_WALK_SPEED, s.walkSpeed);
    s.sprintSpeed = getEditDouble(dlg, IDC_EDIT_SPRINT_SPEED, s.sprintSpeed);
    s.sprintActivationDistance = getEditDouble(dlg, IDC_EDIT_SPRINT_DIST, s.sprintActivationDistance);
    s.sprintCooldownSec = getEditDouble(dlg, IDC_EDIT_SPRINT_COOLDOWN, s.sprintCooldownSec);
    s.mouseVelocityThreshold = getEditDouble(dlg, IDC_EDIT_MOUSE_VEL, s.mouseVelocityThreshold);
    s.animationFps = getEditDouble(dlg, IDC_EDIT_ANIM_FPS, s.animationFps);
    s.memoryCacheLimitMB = getEditInt(dlg, IDC_EDIT_CACHE_MB, s.memoryCacheLimitMB);
    s.sleepTimeoutSec = getEditDouble(dlg, IDC_EDIT_SLEEP_TIMEOUT, s.sleepTimeoutSec);

    s.snackIntervalSec = getEditDouble(dlg, IDC_EDIT_SNACK_INTERVAL, s.snackIntervalSec);
    s.poutIntervalSec = getEditDouble(dlg, IDC_EDIT_POUT_INTERVAL, s.poutIntervalSec);
    s.sleepRoutineIntervalSec = getEditDouble(dlg, IDC_EDIT_SLEEP_INTERVAL, s.sleepRoutineIntervalSec);
    s.randomAnimMinSec = getEditDouble(dlg, IDC_EDIT_RAND_MIN, s.randomAnimMinSec);
    s.randomAnimMaxSec = getEditDouble(dlg, IDC_EDIT_RAND_MAX, s.randomAnimMaxSec);
    s.probDance = getEditDouble(dlg, IDC_EDIT_PROB_DANCE, s.probDance);
    s.probEatMartabak = getEditDouble(dlg, IDC_EDIT_PROB_MARTABAK, s.probEatMartabak);
    s.probDrinkBoba = getEditDouble(dlg, IDC_EDIT_PROB_BOBA, s.probDrinkBoba);
    s.probPout = getEditDouble(dlg, IDC_EDIT_PROB_POUT, s.probPout);
    s.probScratch = getEditDouble(dlg, IDC_EDIT_PROB_SCRATCH, s.probScratch);

    s.clamp();
}

INT_PTR CALLBACK settingsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_INITDIALOG: {
            auto* s = reinterpret_cast<AppSettings*>(lParam);
            ::SetWindowLongPtrW(dlg, DWLP_USER, reinterpret_cast<LONG_PTR>(s));
            if (s) populateDialog(dlg, *s);

            // Apply application icon to the dialog title bar
            HICON hIcon = static_cast<HICON>(::LoadImageW(
                ::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON),
                IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
            if (hIcon) {
                ::SendMessageW(dlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIcon));
            }
            ::SetForegroundWindow(dlg);
            return TRUE;
        }
        case WM_COMMAND: {
            auto* s = reinterpret_cast<AppSettings*>(::GetWindowLongPtrW(dlg, DWLP_USER));
            switch (LOWORD(wParam)) {
                case IDC_BTN_RESET_DEFAULTS: {
                    AppSettings def;
                    if (s) def.startupInitialized = s->startupInitialized;
                    populateDialog(dlg, def);
                    return TRUE;
                }
                case IDOK:
                    if (s) readDialog(dlg, *s);
                    ::EndDialog(dlg, IDOK);
                    return TRUE;
                case IDCANCEL:
                    ::EndDialog(dlg, IDCANCEL);
                    return TRUE;
                default:
                    break;
            }
            break;
        }
        default:
            break;
    }
    return FALSE;
}

} // namespace

bool showSettingsDialog(HINSTANCE hInstance, HWND parentHwnd, AppSettings& inOutSettings) {
    INT_PTR res = ::DialogBoxParamW(
        hInstance,
        MAKEINTRESOURCEW(IDD_SETTINGS),
        parentHwnd,
        settingsDlgProc,
        reinterpret_cast<LPARAM>(&inOutSettings)
    );
    return res == IDOK;
}

void showAboutDialog(HWND parentHwnd, const AnimationLoader& loader, const AppSettings& settings) {
    double cacheMB = static_cast<double>(loader.currentCachedBytes()) / (1024.0 * 1024.0);
    std::wstring srcW(loader.assetSourceDescription().begin(), loader.assetSourceDescription().end());

    wchar_t msg[1024]{};
    std::swprintf(
        msg, _countof(msg),
        L"Desktop Companion v1.0.0\n"
        L"Native C++20 / Win32 / WIC Lightweight Desktop Companion\n\n"
        L"Asset Source: %ls\n"
        L"Loaded Animations: %d\n"
        L"Active Atlas Cache: %.2f MB / %d MB (%d atlas(es) decoded)\n"
        L"Settings File:\n%ls\n\n"
        L"Tip: Left-click the tray icon to show or hide the companion.\n"
        L"Right-click the tray icon for animations, size, and settings.",
        srcW.c_str(),
        loader.totalAnimationCount(),
        cacheMB,
        settings.memoryCacheLimitMB,
        loader.loadedAtlasCount(),
        getSettingsFilePath().c_str()
    );

    ::MessageBoxW(parentHwnd, msg, L"About Desktop Companion", MB_OK | MB_ICONINFORMATION);
}

} // namespace dc
