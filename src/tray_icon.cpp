#include "tray_icon.h"
#include "resource.h"

#include <cwchar>

namespace dc {

namespace {
constexpr UINT kTrayIconId = 1;
}

TrayIcon::~TrayIcon() {
    destroy();
}

bool TrayIcon::create(HWND ownerHwnd, HINSTANCE hInstance) {
    ownerHwnd_ = ownerHwnd;
    hInstance_ = hInstance;

    HICON raw = static_cast<HICON>(::LoadImageW(
        hInstance_,
        MAKEINTRESOURCEW(IDI_APP_ICON),
        IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON),
        ::GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR
    ));
    if (!raw) {
        raw = ::LoadIconW(nullptr, IDI_APPLICATION);
    } else {
        icon_.reset(raw);
    }

    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = ownerHwnd_;
    nid_.uID = kTrayIconId;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = WM_APP_TRAY;
    nid_.hIcon = icon_ ? icon_.get() : raw;
    ::wcsncpy_s(nid_.szTip, _countof(nid_.szTip), L"Desktop Companion", _TRUNCATE);

    return addIcon();
}

bool TrayIcon::addIcon() {
    added_ = (::Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE);
    return added_;
}

bool TrayIcon::recreate() {
    if (!ownerHwnd_) return false;
    return addIcon();
}

void TrayIcon::destroy() {
    if (added_) {
        ::Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
    icon_.reset();
    ownerHwnd_ = nullptr;
}

void TrayIcon::updateTooltip(bool visible, bool paused) {
    if (!added_) return;
    const wchar_t* tip = L"Desktop Companion (Active)";
    if (!visible) {
        tip = L"Desktop Companion (Hidden - Click to Show)";
    } else if (paused) {
        tip = L"Desktop Companion (Paused)";
    }
    ::wcsncpy_s(nid_.szTip, _countof(nid_.szTip), tip, _TRUNCATE);
    nid_.uFlags = NIF_TIP;
    ::Shell_NotifyIconW(NIM_MODIFY, &nid_);
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
}

void TrayIcon::showContextMenu(const AppSettings& settings, bool paused) {
    if (!ownerHwnd_) return;

    UniqueHMenu root(::CreatePopupMenu());
    UniqueHMenu sizeMenu(::CreatePopupMenu());
    UniqueHMenu animMenu(::CreatePopupMenu());
    if (!root || !sizeMenu || !animMenu) return;

    auto checkedFlag = [](bool on) -> UINT {
        return MF_STRING | (on ? MF_CHECKED : MF_UNCHECKED);
    };

    // Character Size submenu
    ::AppendMenuW(sizeMenu.get(), checkedFlag(settings.characterSize <= 72), IDM_SIZE_SMALL, L"Small (64 px)");
    ::AppendMenuW(sizeMenu.get(), checkedFlag(settings.characterSize > 72 && settings.characterSize < 88), IDM_SIZE_MEDIUM, L"Medium (80 px)");
    ::AppendMenuW(sizeMenu.get(), checkedFlag(settings.characterSize >= 88), IDM_SIZE_LARGE, L"Large (96 px)");

    // Play Animation submenu
    ::AppendMenuW(animMenu.get(), MF_STRING, IDM_PLAY_DANCE,    L"Dance");
    ::AppendMenuW(animMenu.get(), MF_STRING, IDM_PLAY_POUT,     L"Pout");
    ::AppendMenuW(animMenu.get(), MF_STRING, IDM_PLAY_MARTABAK, L"Eat Martabak");
    ::AppendMenuW(animMenu.get(), MF_STRING, IDM_PLAY_BOBA,     L"Drink Boba");
    ::AppendMenuW(animMenu.get(), MF_STRING, IDM_PLAY_SLEEP,    L"Sleep");
    ::AppendMenuW(animMenu.get(), MF_STRING, IDM_PLAY_SCRATCH,  L"Scratch");

    // Main menu items
    ::AppendMenuW(root.get(), checkedFlag(settings.visible), IDM_TOGGLE_VISIBLE,
                  settings.visible ? L"Hide Companion" : L"Show Companion");
    ::AppendMenuW(root.get(), checkedFlag(paused), IDM_TOGGLE_PAUSE,
                  paused ? L"Resume" : L"Pause");
    ::AppendMenuW(root.get(), MF_SEPARATOR, 0, nullptr);

    ::AppendMenuW(root.get(), checkedFlag(settings.sprintEnabled), IDM_TOGGLE_SPRINT, L"Enable Sprinting");
    ::AppendMenuW(root.get(), checkedFlag(settings.randomAnimationsEnabled), IDM_TOGGLE_RANDOM_ANIM, L"Enable Random Animations");
    ::AppendMenuW(root.get(), MF_POPUP, reinterpret_cast<UINT_PTR>(sizeMenu.release()), L"Character Size");
    ::AppendMenuW(root.get(), MF_POPUP, reinterpret_cast<UINT_PTR>(animMenu.release()), L"Play Animation");
    ::AppendMenuW(root.get(), MF_SEPARATOR, 0, nullptr);

    ::AppendMenuW(root.get(), checkedFlag(settings.startWithWindows), IDM_TOGGLE_STARTUP, L"Start with Windows");
    ::AppendMenuW(root.get(), MF_STRING, IDM_SETTINGS, L"Settings...");
    ::AppendMenuW(root.get(), MF_STRING, IDM_ABOUT, L"About");
    ::AppendMenuW(root.get(), MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(root.get(), MF_STRING, IDM_EXIT, L"Exit");

    POINT pt{};
    ::GetCursorPos(&pt);
    ::SetForegroundWindow(ownerHwnd_);
    ::TrackPopupMenuEx(root.get(), TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN,
                       pt.x, pt.y, ownerHwnd_, nullptr);
    ::PostMessageW(ownerHwnd_, WM_NULL, 0, 0);
}

} // namespace dc
