#pragma once

#include "animation_loader.h"
#include "movement.h"
#include "settings.h"

#include <windows.h>
#include <random>
#include <string>
#include <unordered_map>

namespace dc {

enum class CompanionState : int {
    Idle = 0,
    Alert,
    Walking,
    SprintAccel,
    Sprinting,
    SprintDecel,
    Tired,
    Sleeping,
    Dancing,
    GoingToCornerToPout,
    Pouting,
    EatingMartabak,
    DrinkingBoba,
    ScratchSelf,
    ScratchWall,
    Strolling
};

const char* companionStateName(CompanionState st) noexcept;

struct AnimationFrameOutput {
    std::string clipName;
    int frameIndex = 0;
    CompanionState state = CompanionState::Idle;
    bool isMovingState = false;
    bool isStaticIdle = false;
    bool isSleeping = false;
};

class AnimationStateMachine {
public:
    AnimationStateMachine();

    // Forces playback of a specific animation or routine (from tray menu or CLI).
    void triggerManualAnimation(CompanionState targetState,
                                const MovementController& movement,
                                int halfSizePx,
                                WallEdge wall = WallEdge::None);

    // Starts the 5-minute combo snack break (eat martabak -> drink boba, ignoring cursor).
    void triggerSnackBreak(const AnimationLoader& loader);

    // Starts the 10-minute mad corner-pout routine (walk to top-left/top-right corner -> pout, ignoring cursor).
    void triggerCornerPout(const MovementController& movement, int halfSizePx, const AnimationLoader& loader);

    // Starts the 15-minute sleepy routine (yawn -> nap).
    void triggerSleepyRoutine(const AnimationLoader& loader);

    // Returns movement command for the current state (cursor follow, stationary, or autonomous waypoint).
    MovementCommand getMovementCommand(const MovementOutput& move, const AppSettings& settings) const noexcept;

    // Advances state transitions, scheduled personality routines, and current frame playback.
    AnimationFrameOutput update(double dtSec,
                                const MovementOutput& move,
                                const MovementController& movement,
                                int halfSizePx,
                                const AppSettings& settings,
                                const AnimationLoader& loader);

    CompanionState state() const noexcept { return state_; }
    const std::string& currentClipName() const noexcept { return currentClipName_; }
    int currentFrameIndex() const noexcept { return currentFrameIndex_; }

    void resetToIdle(const AppSettings& settings);
    void onSettingsUpdated(const AppSettings& settings);

private:
    void enterState(CompanionState newState,
                    const std::string& clipName,
                    bool interruptible,
                    int targetLoops,
                    double minDurationSec,
                    const AnimationLoader& loader);

    void scheduleNextRandomIdle(const AppSettings& settings);
    bool tryTriggerScheduledRoutine(const MovementOutput& move,
                                    const MovementController& movement,
                                    int halfSizePx,
                                    const AppSettings& settings,
                                    const AnimationLoader& loader);
    bool tryTriggerSpontaneousIdle(const MovementOutput& move,
                                   const MovementController& movement,
                                   int halfSizePx,
                                   const AppSettings& settings,
                                   const AnimationLoader& loader);
    void advanceFrame(double dtSec, const AppSettings& settings, const AnimationLoader& loader);
    std::string resolveSafeClip(const std::string& desired,
                                const std::string& fallback,
                                const AnimationLoader& loader) const;
    bool shouldInterruptSpecial(const MovementOutput& move, const AppSettings& settings) const noexcept;

    CompanionState state_ = CompanionState::Idle;
    std::string currentClipName_ = "idle_sitting";
    int currentFrameIndex_ = 0;
    int phaseSubIndex_ = 0;
    double frameTimerSec_ = 0.0;
    double stateElapsedSec_ = 0.0;
    double minStateDurationSec_ = 0.0;
    int completedLoops_ = 0;
    int targetLoops_ = 0; // 0 = infinite until transition
    bool interruptible_ = true;
    bool manualTrigger_ = false;
    POINT manualAnchorCursor_{0, 0};
    WallEdge activeWall_ = WallEdge::None;

    // Autonomous waypoint & routine chaining state
    double goalX_ = 0.0;
    double goalY_ = 0.0;
    double goalSpeedMult_ = 1.0;
    bool chainBobaAfterMartabak_ = false;
    bool scheduledNap_ = false;
    bool lastCornerTopRight_ = false;

    // Periodic personality routine countdowns (5m snack, 10m corner pout, 15m yawn/sleep)
    double snackTimerSec_ = 300.0;
    double poutTimerSec_ = 600.0;
    double sleepyTimerSec_ = 900.0;
    double routineBreatherSec_ = 0.0;

    // Inactivity & spontaneous behavior timers
    double inactivitySec_ = 0.0;
    double nextRandomAnimInSec_ = 30.0;
    double totalTimeSec_ = 0.0;
    CompanionState lastSpecialState_ = CompanionState::Idle;
    std::unordered_map<int, double> stateLastPlayedTime_;
    std::mt19937 rng_;
};

} // namespace dc
