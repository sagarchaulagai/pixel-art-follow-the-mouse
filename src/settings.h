#pragma once

#include <string>

namespace dc {

struct AppSettings {
    bool visible = true;
    bool startWithWindows = true;
    bool startupInitialized = false;
    bool sprintEnabled = true;
    bool randomAnimationsEnabled = true;

    int characterSize = 80;                  // Small=64, Medium=80, Large=96 (48..160)
    double walkSpeed = 145.0;                // DIPs / sec
    double sprintSpeed = 430.0;              // DIPs / sec
    double sprintActivationDistance = 320.0; // DIPs
    double sprintCooldownSec = 30.0;         // Cooldown after sprinting before sprinting again
    double mouseVelocityThreshold = 1150.0;  // DIPs / sec
    double cursorStopDistance = 42.0;        // DIPs from cursor
    double animationFps = 10.0;              // Reference FPS (scales clip FPS by animationFps/10.0)

    double randomAnimMinSec = 25.0;
    double randomAnimMaxSec = 55.0;
    double snackIntervalSec = 300.0;         // Eat martabak + drink boba every 5 minutes
    double poutIntervalSec = 600.0;          // Walk to top corner & pout every 10 minutes
    double sleepRoutineIntervalSec = 900.0;  // Yawn + sleep every 15 minutes
    double sleepTimeoutSec = 180.0;          // Inactivity sleep timeout (3 minutes)

    // Individual spontaneous animation relative weights
    double probDance = 0.12;
    double probEatMartabak = 0.25;
    double probDrinkBoba = 0.25;
    double probPout = 0.18;
    double probScratch = 0.20;

    int memoryCacheLimitMB = 6;            // Bounded atlas cache limit (2..32 MB)

    void clamp() noexcept;
};

// Path: %LOCALAPPDATA%\DesktopCompanion\settings.json
std::wstring getSettingsFilePath();
std::wstring getCurrentExePath();

bool loadSettings(AppSettings& outSettings);
bool saveSettings(const AppSettings& settings);

// Registry startup management (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
bool isStartupRegistered(std::wstring* outRegisteredCommand = nullptr);
bool setStartupRegistration(bool enable);
// Applies first-launch default startup registration or fixes relocated exe path without
// ever recreating the entry once the user has disabled it.
void syncStartupRegistration(AppSettings& settings, bool allowRegistryWrite);

} // namespace dc
