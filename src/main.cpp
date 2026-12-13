#include "app.h"
#include "win_raii.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>

namespace {

std::string wideToUtf8(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    int n = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), n, nullptr, nullptr);
    return out;
}

dc::LaunchOptions parseCommandLine() {
    dc::LaunchOptions opts;
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (!argv) return opts;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--hidden") {
            opts.forceHidden = true;
        } else if (arg == L"--no-startup-reg") {
            opts.skipStartupSync = true;
        } else if (arg == L"--play" && i + 1 < argc) {
            opts.initialPlayAnim = wideToUtf8(argv[++i]);
        } else if (arg == L"--diag-dump" && i + 1 < argc) {
            opts.diagDumpPath = argv[++i];
        }
    }
    ::LocalFree(argv);
    return opts;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    // Enforce single instance using a per-user named mutex
    dc::UniqueHandle instanceMutex(
        ::CreateMutexW(nullptr, TRUE, L"Local\\DesktopCompanion_SingleInstance_Mutex_v1"));
    if (::GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = ::FindWindowW(dc::CompanionApp::kControllerClassName, nullptr);
        if (existing) {
            ::PostMessageW(existing, dc::WM_APP_SECOND_INSTANCE, 0, 0);
        }
        return 0;
    }

    // Ensure Per-Monitor V2 DPI awareness even if launched without manifest override
    ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Initialize Common Controls v6 for modern native Settings dialog
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    ::InitCommonControlsEx(&icc);

    dc::ComScope com;
    dc::LaunchOptions opts = parseCommandLine();

    dc::CompanionApp app;
    if (!app.initialize(hInstance, opts)) {
        ::MessageBoxW(nullptr,
                      L"Failed to initialize Desktop Companion.",
                      L"Desktop Companion",
                      MB_OK | MB_ICONERROR);
        return 1;
    }

    int exitCode = app.runMessageLoop();
    app.shutdown();
    return exitCode;
}
