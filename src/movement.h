#pragma once

#include "settings.h"

#include <windows.h>
#include <array>
#include <string>
#include <vector>

namespace dc {

enum class Direction8 : int {
    North = 0,
    NorthEast,
    East,
    SouthEast,
    South,
    SouthWest,
    West,
    NorthWest
};

enum class WallEdge : int {
    None = 0,
    North,
    South,
    East,
    West
};

enum class SprintPhase : int {
    None = 0,
    Accelerating,
    Sprinting,
    Decelerating
};

struct MovementCommand {
    bool followCursor = true;
    bool walkToPoint = false;
    double goalX = 0.0;
    double goalY = 0.0;
    double speedMultiplier = 1.0;
};

struct MovementOutput {
    double posX = 0.0;              // Character center X in virtual screen coordinates
    double posY = 0.0;              // Character center Y in virtual screen coordinates
    double speed = 0.0;             // Current character movement speed (px/s)
    double distToCursor = 0.0;      // Distance from character center to cursor
    double smoothCursorSpeed = 0.0; // Exponentially smoothed mouse speed (px/s)
    double sprintCooldownRemaining = 0.0;
    bool moving = false;
    bool reachedGoal = false;
    bool cursorMovedRecently = false;
    bool suddenCursorBurst = false; // Triggers alert/startle reaction
    bool teasedByCursor = false;    // Repeated sudden direction changes -> pouting trigger!
    Direction8 direction = Direction8::South;
    SprintPhase sprintPhase = SprintPhase::None;
    WallEdge touchingWall = WallEdge::None;
};

const char* directionWalkAnimName(Direction8 dir) noexcept;
const char* directionSprintAnimName(Direction8 dir) noexcept;
const char* wallScratchAnimName(WallEdge edge) noexcept;

class MovementController {
public:
    MovementController();

    void initNearCursor();
    void refreshMonitors();
    void clampToValidMonitor(int halfSizePx);

    // Advances movement & cursor velocity tracking by dtSec.
    MovementOutput update(double dtSec, const AppSettings& settings, int halfSizePx, const MovementCommand& cmd);

    // Computes a comfortable top-left or top-right corner position on the active monitor's work area.
    void computeTopCornerPoint(bool topRight, int halfSizePx, double& outX, double& outY) const noexcept;
    // Picks a nearby playful stroll point within the current monitor work area.
    void computePlayfulStrollPoint(double angleRad, double distancePx, int halfSizePx, double& outX, double& outY) const noexcept;

    void resetCursorTracking();
    void forceCancelSprint(double applyCooldownSec = 0.0);

    double x() const noexcept { return posX_; }
    double y() const noexcept { return posY_; }
    double sprintCooldownRemaining() const noexcept { return sprintCooldown_; }
    Direction8 direction() const noexcept { return direction_; }
    int monitorCount() const noexcept { return static_cast<int>(monitors_.size()); }
    const std::vector<RECT>& monitors() const noexcept { return monitors_; }

private:
    Direction8 computeDirectionWithHysteresis(double dx, double dy) const noexcept;
    WallEdge detectAndClampBoundaries(int halfSizePx);
    bool pointInAnyMonitor(int px, int py) const noexcept;
    RECT nearestMonitorRect(double px, double py) const noexcept;
    RECT nearestWorkAreaRect(double px, double py) const noexcept;

    double posX_ = 200.0;
    double posY_ = 200.0;
    double velX_ = 0.0;
    double velY_ = 0.0;
    Direction8 direction_ = Direction8::South;

    // Cursor velocity & direction-reversal tracking
    bool hasPrevCursor_ = false;
    POINT prevCursor_{0, 0};
    double smoothCursorSpeed_ = 0.0;
    double lastCursorDirX_ = 0.0;
    double lastCursorDirY_ = 0.0;
    double timeSinceCursorMove_ = 0.0;

    // Sliding window of recent sharp mouse direction reversals (for pouting)
    std::array<double, 8> reversalTimestamps_{};
    int reversalWriteIdx_ = 0;
    double elapsedTotal_ = 0.0;
    double lastTeaseTriggerTime_ = -100.0;

    // Movement & Sprint state machine with hysteresis and cooldowns
    bool following_ = false;
    SprintPhase sprintPhase_ = SprintPhase::None;
    double sprintPhaseTimer_ = 0.0;
    double sprintCooldown_ = 0.0;

    // Cached monitor rectangles (supports multi-monitor & negative coordinates)
    std::vector<RECT> monitors_;
};

} // namespace dc
