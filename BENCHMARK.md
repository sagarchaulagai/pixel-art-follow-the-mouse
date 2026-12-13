# Desktop Companion — Performance & Verification Report

All numbers below were **directly measured** on the compiled Release x64 executables unless explicitly labeled as an estimate or manual-verification item.

## Test Environment

- **OS**: Microsoft Windows 11 Pro (x64)
- **CPU**: 12th Gen Intel Core i5-12450HX (12 logical processors)
- **RAM**: 23.7 GB
- **Display**: Single display, `1920x1080` at **125% DPI scaling** (Per-Monitor V2 active)
- **Compiler**: Visual Studio Build Tools 2026 — MSVC `19.51.36260` (`/O2 /Oi /GL /LTCG /MT /W4`, C++20, Windows GUI subsystem)
- **Runtime Dependencies**: Native Windows OS DLLs only (`USER32`, `GDI32`, `SHELL32`, `ole32`, `ADVAPI32`, `SHLWAPI`, `WTSAPI32`, `COMCTL32`, `shcore`, `KERNEL32`). No VC++ Redistributable, .NET, Python, or Node.js required.

---

## 1. Binary & Distribution Sizes (Measured)

| Artifact | Size | Notes |
|---|---|---|
| Portable `DesktopCompanion.exe` | **536.5 KB** (`549,376` bytes) | Static CRT (`/MT`), icon, PerMonitorV2 manifest, native settings dialog |
| Portable `assets/` folder | **2.74 MB** (`2,876,017` bytes) | 6 optimized PNG atlases + `animations.json` (`16.2 KB`) |
| **Portable Total Distribution** | **3.27 MB** | `DesktopCompanion.exe` + `assets/` + `README.md` |
| **Single-Exe `DesktopCompanion.exe`** | **3.27 MB** (`3,425,792` bytes) | Self-contained executable with all 6 optimized PNG atlases & manifest as `RCDATA` |

---

## 2. Asset Optimization Results (Measured)

Canonical normalized frame size: **128×128** (standing height normalized to `112 px`, bottom-center anchor `(64, 122)`, zero clipped frames across all 176 frames, halo-free premultiplied-alpha LANCZOS downsampling, tight border trimming + 1px shelf-packed atlases).

| Sprite Sheet | Original Dims | JSON Meta Dims | Optimized Atlas | Original Disk | Optimized Disk | Disk Saved | Original Decoded RGBA | Optimized Decoded RGBA | RAM Saved |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `character_sprite.png` | `2720×1530` | `512×256` | `656×456` | 6.21 MB | 484.2 KB | 92.39% | 15.88 MB | 1.14 MB | 92.81% |
| `dancing_sprite.png` | `2720×1530` | `512×256` | `528×584` | 10.11 MB | 518.2 KB | 94.99% | 15.88 MB | 1.18 MB | 92.59% |
| `drinking_boba_sprite.png` | `2048×2048` | `256×256` | `300×460` | 5.72 MB | 249.4 KB | 95.74% | 16.00 MB | 0.53 MB | 96.71% |
| `eating_martabak.png` | `2048×2048` | `256×256` | `312×464` | 5.90 MB | 248.0 KB | 95.89% | 16.00 MB | 0.55 MB | 96.55% |
| `neon_style_sprite.png` | `2048×2048` | `512×512` | `832×780` | 10.94 MB | 1,047.0 KB | 90.65% | 16.00 MB | 2.48 MB | 84.53% |
| `pouting_sprite.png` | `2048×2048` | `256×256` | `312×464` | 9.47 MB | 245.6 KB | 97.47% | 16.00 MB | 0.55 MB | 96.55% |
| **TOTAL (176 frames)** | — | — | 6 atlases | **48.35 MB** | **2.73 MB** | **94.36%** | **95.75 MB** | **6.42 MB** | **93.29%** |

> Original high-resolution PNG files (`48.35 MB` disk / `95.75 MB` decoded) are preserved untouched and never decoded during normal execution.

---

## 3. Runtime Performance Benchmarks (Measured)

Measured using Win32 `GetProcessMemoryInfo` (`PROCESS_MEMORY_COUNTERS_EX`), `GetProcessTimes`, `GetGuiResources`, and `GetProcessHandleCount`.

- **Startup Time** (process creation to first frame ready & diagnostic write): **110–131 ms**

### Portable Distribution (`dist/DesktopCompanion/DesktopCompanion.exe`)

| State / Activity | Private Memory | Working Set | Atlas Cache | CPU % (System / 1 Core) | GDI Obj | USER Obj | Handles |
|---|---:|---:|---:|---:|---:|---:|---:|
| **Hidden** (disabled via tray) | **2.63 – 2.75 MB** | **0.21 MB** | 0.00 MB (0 atlases) | **0.000%** / 0.000% | 7 | 7 | 169 |
| **Sleeping** (after idle cache prune) | **3.29 MB** | **3.71 MB** | 1.14 MB (1 atlas) | **0.000%** / 0.000% | 9 | 8 | 169 |
| **Idle Visible** (1–2 atlases resident) | **5.81 – 5.83 MB** | **16.78 – 16.86 MB** | 1.14–3.62 MB | **0.000 – 0.078%** / ≤0.94% | 9 | 8 | 169 |
| **Walking (8-directional)** | **5.81 MB** | **16.86 MB** | 3.62 MB (2 atlases) | **0.025%** / 0.295% | 9 | 8 | 169 |
| **Neon Sprinting** (full-screen sweeps) | **5.81 MB** | **16.86 MB** | 3.62 MB (2 atlases) | **0.224%** / 2.684% | 9 | 8 | 169 |
| **Dancing** (`dance_loop`, 32 frames) | **6.99 – 7.01 MB** | **17.96 – 18.04 MB** | 4.79 MB (3 atlases) | **0.065 – 0.104%** / ≤1.25% | 9 | 8 | 169 |
| **Pouting** (`pouting`, 16 frames) | **7.57 – 7.65 MB** | **18.57 – 18.65 MB** | 5.35 MB (4 atlases) | **0.000 – 0.052%** / ≤0.62% | 9 | 8 | 169 |
| **Eating Martabak** (`eat_martabak`) | **8.13 – 8.21 MB** | **19.13 – 19.21 MB** | 5.90 MB (5 atlases) | **0.000 – 0.104%** / ≤1.25% | 9 | 8 | 169 |
| **Drinking Boba** (`drink_boba`, LRU evicts) | **7.48 – 7.59 MB** | **18.48 – 18.59 MB** | 5.28 MB (5 atlases, capped ≤6 MB) | **0.065 – 0.104%** / ≤1.24% | 9 | 8 | 169 |
| **Sleeping** (pre-prune) | **6.25 – 7.39 MB** | **17.28 – 18.43 MB** | 3.95 MB | **0.000%** / 0.000% | 9 | 8 | 169 |

### Single-Executable Distribution (`dist/DesktopCompanion-SingleExe/DesktopCompanion.exe`)

| State / Activity | Private Memory | Working Set | Atlas Cache | CPU % (System) | GDI Obj | USER Obj | Handles |
|---|---:|---:|---:|---:|---:|---:|---:|
| **Hidden** | **2.09 – 2.13 MB** | **0.31 – 0.84 MB** | 0.00 MB (0 atlases) | **0.000%** | 7 | 7 | 161 |
| **Idle Visible** (pure `character` only) | **4.37 MB** | **7.35 MB** | 1.14 MB (1 atlas) | **0.000 – 0.043%** | 9 | 8 | 169 |
| **Dancing** (`character` + `dancing`) | **4.52 – 6.98 MB** | **8.06 – 11.50 MB** | 2.32 MB (2 atlases) | **0.000 – 0.260%** | 9 | 8 | 169 |

> Embedding all 6 optimized PNG atlases as Win32 `RCDATA` does **not** increase runtime private memory — Windows pages resource data from the image on demand only during transient WIC decoding.

### Memory Leak & Handle Stability Soak (28 Rapid State & Hide/Show Transitions)

| Metric | Before Soak | After Soak | Delta |
|---|---:|---:|---:|
| Private Memory | 5.77 MB | 3.29 MB (1 atlas) / 5.71 MB (run 1) | **0.00 MB growth** |
| Working Set | 6.29 MB | 3.71 MB | **≤ 0 MB** |
| GDI Objects | 9 | 9 | **0** |
| USER Objects | 8 | 8 | **0** |
| OS Handles | 169 | 169 | **0** |

### Comparison Against Target Goals

| Target | Measured Result | Status |
|---|---|---|
| `< 15 MB` private memory (normal operation) | **4.37 – 8.21 MB** across all animations | **Met** (well below target) |
| `< 5–10 MB` memory when hidden | **2.09 – 2.75 MB** private / **0.21 – 0.84 MB** WS | **Met** (well below target) |
| `< 0.5%` average CPU while idle | **0.000 – 0.078%** system CPU | **Met** |
| Near-zero CPU when disabled/hidden | **0.000%** (timer stopped) | **Met** |
| No continuous growth in memory or handles | **0** GDI/USER/handle growth across soak test | **Met** |

---

## 4. Verification Matrix

### Automated Live Tests (Verified Against Compiled Release x64)

| Feature | Method | Result |
|---|---|---|
| Overlay styles (`LAYERED \| TRANSPARENT \| TOOLWINDOW \| NOACTIVATE \| TOPMOST`) | `GetWindowLongPtr(GWL_EXSTYLE)` | **PASS** |
| Click-through (`WM_NCHITTEST == HTTRANSPARENT`) | `SendMessage(WM_NCHITTEST)` | **PASS** |
| Does not steal focus on launch/show | `GetForegroundWindow()` before vs after | **PASS** |
| Per-Monitor V2 DPI scaling (125% display) | `Small=64→80px`, `Medium=80→100px`, `Large=96→120px` | **PASS** |
| Mouse following & 8-directional walking | Observed all 8 `walk_*` clips (`N, NE, E, SE, S, SW, W, NW`) | **PASS** |
| Neon-style electric sprinting | Observed `SprintAccel` & `Sprinting` states, `sprint_*` clips, `neon_sprint` atlas loaded, peak burst movement | **PASS** |
| Special animations (Dance, Pout, Eat Martabak, Drink Boba, Sleep, Scratch) | Triggered via tray `WM_COMMAND`, verified active state/clip & LRU cache enforcement | **PASS** |
| Hide/Show via tray | Verified overlay hidden, 0 atlases cached, Working Set trimmed to `0.21 MB`, 0% CPU | **PASS** |
| Corrupt `settings.json` recovery | Wrote invalid JSON before launch; app recovered cleanly to defaults and rewrote valid JSON | **PASS** |
| Startup registration (first launch + disable persistence) | Verified quoted `HKCU\...\Run` entry created on first launch, removed when disabled, and NOT recreated on relaunch | **PASS** |
| Single-instance enforcement | Second launch exited immediately (`exitCode=0`), only 1 process remained | **PASS** |
| Clean shutdown (`IDM_EXIT`) | Process exited cleanly with `exitCode=0` | **PASS** |
| Original asset preservation | All 12 original PNG/JSON files verified unmodified | **PASS** |

### Items Requiring Manual Visual / Hardware Verification

Because the test machine had a single `1920x1080` monitor and automated scripts cannot substitute for human visual inspection or hardware power transitions, please manually verify:

1. **Visual rendering quality**: Confirm crisp per-pixel alpha transparency, zero halo fringes around the sprite and neon cyan sparks over light and dark windows, and zero visual jumping between animations.
2. **Multi-monitor & negative coordinate traversal**: Connect a second monitor (including left-of-primary negative X coordinates and mixed DPI scaling) and move the cursor across displays.
3. **Interactive tray UX & Settings dialog**: Right-click the tray icon, open **Settings...**, edit parameters, click **Reset Defaults** / **OK**, and confirm immediate live behavior.
4. **Windows Explorer restart**: Restart `explorer.exe` in Task Manager and confirm the tray icon automatically reappears (`TaskbarCreated`).
5. **Screen lock (`Win+L`) & Windows Sleep/Resume**: Lock/unlock the session and sleep/wake the laptop to verify automatic pause and seamless resume.
6. **Per-user installer (`install.ps1`)**: Run `.\install.ps1` and `.\install.ps1 -Uninstall` if you choose to install it permanently into `%LOCALAPPDATA%\Programs\DesktopCompanion`.
