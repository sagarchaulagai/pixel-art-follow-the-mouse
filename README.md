# Desktop Companion

A lightweight, native Windows 11/10 x64 desktop companion inspired by Oneko, built in **C++20** with raw **Win32 API** and **Windows Imaging Component (WIC)**. No Electron, no .NET, no WebView, no Python runtime, and no VC++ Redistributable required.

## Features

- **Native Transparent Overlay**: Per-pixel premultiplied alpha via `UpdateLayeredWindow`, borderless, always-on-top, click-through (`WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW`), never steals focus, hidden from taskbar and Alt+Tab.
- **Multi-Monitor & Per-Monitor V2 DPI Aware**: Seamless movement across multiple monitors (including negative virtual coordinates), automatic DPI scaling across monitors, and safe re-clamping on display/resolution changes.
- **Smooth 8-Directional Movement**: Elapsed-time (`QueryPerformanceCounter`) cursor tracking with smooth acceleration/deceleration, cursor stopping offset (stays beside rather than on top of the pointer), angular hysteresis, and screen-edge detection.
- **Neon-Style Electric Sprint (with 30s Cooldown)**: Smoothed mouse velocity tracking triggers directional acceleration, cyan electric sprint loop, and deceleration phases, followed by a configurable **30-second cooldown** so she walks calmly instead of constantly sprinting.
- **Living Personality & Scheduled Routines**:
  - 29 data-driven animations across 6 compact sprite atlases: `idle_sitting`, `alert_surprised`, `tired_yawn`, `sleeping`, 8-directional `walk_*`, 8-directional `sprint_*`, `dance_loop`, `pouting`, `eat_martabak`, `drink_boba`, `scratch_self`, and 4 directional `scratch_*_wall` animations.
  - **Snack Break every 5 minutes**: Stops following the cursor, eats martabak, washes it down with boba tea (occasionally celebrating with a happy dance), then resumes following.
  - **Mad Corner Pout every 10 minutes** (or if teased by rapid mouse shaking): Marches over to the top-left or top-right corner of the monitor, sits down, and pouts while ignoring the cursor until she cools off.
  - **Yawn & Power Nap every 15 minutes** (plus inactivity sleep): Rubs her eyes and yawns, then curls up for a cozy nap before waking up with a surprised reaction.
  - Spontaneous idle dances, gentle desktop strolls, self-scratching, and screen-edge wall scratching between routines.
- **System Tray Integration**:
  - **Left-click** tray icon to show or hide the companion.
  - **Right-click** tray icon for Show/Hide, Pause/Resume, Enable/Disable Sprinting, Enable/Disable Random Animations, Character Size (Small 64 px / Medium 80 px / Large 96 px), Play Animation (Dance, Pout, Eat Martabak, Drink Boba, Sleep, Scratch), Start with Windows, native Settings dialog, About, and Exit.
  - Automatically restores the tray icon if Windows Explorer restarts (`TaskbarCreated`).
- **Power & Session Friendly**:
  - Pauses timers and evicts decoded sprite atlases when hidden, Windows is locked (`WM_WTSSESSION_CHANGE`), the monitor turns off (`GUID_CONSOLE_DISPLAY_STATE`), or the system suspends (`WM_POWERBROADCAST`).
  - Adaptive update timer (~30 FPS while moving, ~12.5 Hz during special animations, ~6 Hz while sitting still, ~4 Hz while sleeping, 0 Hz when hidden/paused).
- **Zero-Admin Auto-Start & Persistent Settings**:
  - Automatically registers under `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run` on first launch (never recreated once disabled by the user; automatically updates if the executable is moved).
  - Settings persisted atomically to `%LOCALAPPDATA%\DesktopCompanion\settings.json`.
  - Single-instance enforcement via a per-user named mutex.

## Distribution Formats

1. **Portable (`dist/DesktopCompanion/`)**:
   - `DesktopCompanion.exe` (~537 KB) + `assets/` folder (~2.74 MB optimized atlases + unified `animations.json`).
   - Run `DesktopCompanion.exe` directly from any folder.
2. **Single Executable (`dist/DesktopCompanion-SingleExe/`)**:
   - Self-contained `DesktopCompanion.exe` (~3.27 MB) with all optimized assets embedded as on-demand Win32 `RCDATA` resources (decoded lazily into the bounded LRU cache only when needed).

## Installation

### Portable Use
Copy `dist/DesktopCompanion/` (or the single-file `dist/DesktopCompanion-SingleExe/DesktopCompanion.exe`) anywhere and double-click `DesktopCompanion.exe`.

### Per-User Installer (No Admin Required)
Run from PowerShell in the project root:

```powershell
# Install (portable layout by default) and enable Start with Windows
.\install.ps1

# Or install the single-executable build
.\install.ps1 -SingleExe

# Install without auto-start
.\install.ps1 -NoStartup

# Clean uninstall (stops app, removes files, Start Menu shortcut, and startup entry)
.\install.ps1 -Uninstall
```

The installer places files in `%LOCALAPPDATA%\Programs\DesktopCompanion`, creates a Start Menu shortcut, enables startup by default, and registers a standard per-user entry in Windows **Installed Apps** for easy removal.

## Building from Source

Prerequisites on the build machine:
- Windows 10/11 x64
- Visual Studio Build Tools (MSVC C++20, CMake, Ninja, Windows SDK)
- Python 3.10+ with Pillow (`pip install pillow`) — used **only** during build-time asset validation/optimization.

Run the automated build script:

```powershell
.\build.ps1
```

This script automatically detects Visual Studio Build Tools via `vswhere`, validates original sprite sheets (without modifying them), generates optimized atlases and `app.ico`, builds Release x64 executables (Portable + Single-Exe), packages `dist/`, and validates the output binaries.

## Configuration

User preferences are stored in `%LOCALAPPDATA%\DesktopCompanion\settings.json` and can be edited via **Tray Menu -> Settings...** or directly as JSON:

| Setting | Default | Description |
|---|---|---|
| `visible` | `true` | Remembered visibility across sessions |
| `startWithWindows` | `true` | Auto-start on Windows sign-in (`HKCU\...\Run`) |
| `characterSize` | `80` | Display size in logical pixels (`64` Small, `80` Medium, `96` Large, range `48–160`) |
| `walkSpeed` / `sprintSpeed` | `145` / `430` | Movement speeds (DIPs/sec) |
| `sprintActivationDistance` | `320` | Cursor distance to trigger neon sprint (DIPs) |
| `sprintCooldownSec` | `30` | Cooldown after a sprint before sprinting again (sec) |
| `mouseVelocityThreshold` | `1150` | Smoothed mouse speed to trigger sprint (DIPs/sec) |
| `cursorStopDistance` | `42` | Resting distance from cursor (DIPs) |
| `animationFps` | `10` | Reference animation speed (`10` = 1.0x clip FPS) |
| `snackIntervalSec` | `300` | Eat martabak & drink boba routine interval (5 min) |
| `poutIntervalSec` | `600` | Mad top-corner pout routine interval (10 min) |
| `sleepRoutineIntervalSec` | `900` | Yawn & power-nap routine interval (15 min) |
| `randomAnimMinSec` / `MaxSec` | `25` / `55` | Interval between spontaneous idle behaviors (sec) |
| `sleepTimeoutSec` | `180` | Inactivity duration before sleeping (sec) |
| `memoryCacheLimitMB` | `6` | Bounded decoded atlas LRU cache cap (MB) |

## Measured Performance Highlights

Tested on Windows 11 Pro (Intel Core i5-12450HX, 125% DPI) with the compiled Release x64 builds (see [BENCHMARK.md](BENCHMARK.md) for the complete report):

- **Executable Size**: `536.5 KB` (Portable) / `3.27 MB` (Single-Exe with all 176 embedded frames)
- **Asset Optimization**: `48.35 MB` → `2.73 MB` on disk (`94.36%` reduction); `95.75 MB` → `6.42 MB` total decoded (`93.29%` reduction)
- **Startup Time**: `~110–131 ms`
- **Private Memory**: `2.09–2.75 MB` when hidden (`0.21 MB` working set), `4.37–5.83 MB` idle/walking/sprinting, `≤ 8.21 MB` peak across special animations (bounded 6 MB LRU atlas cache)
- **CPU Usage**: `0.000%` when hidden/sleeping, `0.00–0.08%` idle, `~0.03%` walking, `~0.22%` sprinting
- **Resources**: `7–9` GDI objects, `7–8` USER objects, `0` leaks across soak cycles

## Optional Command-Line Flags

- `--hidden` — Start hidden to the system tray.
- `--play <name>` — Start playing a specific animation (`dance`, `pout`, `martabak`, `boba`, `sleep`, `scratch`).
- `--no-startup-reg` — Skip syncing the Windows Run registry key on launch.
- `--diag-dump <path>` — Write a JSON diagnostic snapshot of loaded assets and display state on startup.
