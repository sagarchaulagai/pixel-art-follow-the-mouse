#include "movement.h"

#include <algorithm>
#include <cmath>

namespace dc {

namespace {

constexpr double kPi = 3.14159265358979323846;

BOOL CALLBACK enumMonitorProc(HMONITOR, HDC, LPRECT lprcMonitor, LPARAM dwData) {
    if (lprcMonitor && dwData) {
        auto* list = reinterpret_cast<std::vector<RECT>*>(dwData);
        list->push_back(*lprcMonitor);
    }
    return TRUE;
}

} // namespace

const char* directionWalkAnimName(Direction8 dir) noexcept {
    switch (dir) {
        case Direction8::North:     return "walk_north";
        case Direction8::NorthEast: return "walk_northeast";
        case Direction8::East:      return "walk_east";
        case Direction8::SouthEast: return "walk_southeast";
        case Direction8::South:     return "walk_south";
        case Direction8::SouthWest: return "walk_southwest";
        case Direction8::West:      return "walk_west";
        case Direction8::NorthWest: return "walk_northwest";
    }
    return "walk_south";
}

const char* directionSprintAnimName(Direction8 dir) noexcept {
    switch (dir) {
        case Direction8::North:     return "sprint_north";
        case Direction8::NorthEast: return "sprint_northeast";
        case Direction8::East:      return "sprint_east";
        case Direction8::SouthEast: return "sprint_southeast";
        case Direction8::South:     return "sprint_south";
        case Direction8::SouthWest: return "sprint_southwest";
        case Direction8::West:      return "sprint_west";
        case Direction8::NorthWest: return "sprint_northwest";
    }
    return "sprint_south";
}

const char* wallScratchAnimName(WallEdge edge) noexcept {
    switch (edge) {
        case WallEdge::North: return "scratch_north_wall";
        case WallEdge::South: return "scratch_south_wall";
        case WallEdge::East:  return "scratch_east_wall";
        case WallEdge::West:  return "scratch_west_wall";
        default:              return "scratch_self";
    }
}

MovementController::MovementController() {
    reversalTimestamps_.fill(-100.0);
    refreshMonitors();
}

void MovementController::refreshMonitors() {
    monitors_.clear();
    ::EnumDisplayMonitors(nullptr, nullptr, enumMonitorProc, reinterpret_cast<LPARAM>(&monitors_));
    if (monitors_.empty()) {
        RECT r{0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
        if (r.right <= 0) r.right = 1920;
        if (r.bottom <= 0) r.bottom = 1080;
        monitors_.push_back(r);
    }
}

void MovementController::initNearCursor() {
    refreshMonitors();
    POINT pt{};
    if (::GetCursorPos(&pt)) {
        posX_ = static_cast<double>(pt.x) + 64.0;
        posY_ = static_cast<double>(pt.y) + 48.0;
        prevCursor_ = pt;
        hasPrevCursor_ = true;
    } else {
        const RECT& r = monitors_.front();
        posX_ = (r.left + r.right) * 0.5;
        posY_ = (r.top + r.bottom) * 0.5;
    }
    clampToValidMonitor(40);
}

void MovementController::resetCursorTracking() {
    hasPrevCursor_ = false;
    smoothCursorSpeed_ = 0.0;
    velX_ = 0.0;
    velY_ = 0.0;
}

void MovementController::forceCancelSprint(double applyCooldownSec) {
    if (sprintPhase_ != SprintPhase::None && applyCooldownSec > 0.0) {
        sprintCooldown_ = std::max(sprintCooldown_, applyCooldownSec);
    }
    sprintPhase_ = SprintPhase::None;
    sprintPhaseTimer_ = 0.0;
}

bool MovementController::pointInAnyMonitor(int px, int py) const noexcept {
    for (const auto& r : monitors_) {
        if (px >= r.left && px < r.right && py >= r.top && py < r.bottom) {
            return true;
        }
    }
    return false;
}

RECT MovementController::nearestMonitorRect(double px, double py) const noexcept {
    POINT pt{static_cast<LONG>(std::lround(px)), static_cast<LONG>(std::lround(py))};
    HMONITOR hmon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(hmon, &mi)) {
            return mi.rcMonitor;
        }
    }
    return monitors_.empty() ? RECT{0, 0, 1920, 1080} : monitors_.front();
}

RECT MovementController::nearestWorkAreaRect(double px, double py) const noexcept {
    POINT pt{static_cast<LONG>(std::lround(px)), static_cast<LONG>(std::lround(py))};
    HMONITOR hmon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(hmon, &mi)) {
            return mi.rcWork;
        }
    }
    return nearestMonitorRect(px, py);
}

void MovementController::computeTopCornerPoint(bool topRight, int halfSizePx,
                                               double& outX, double& outY) const noexcept {
    RECT w = nearestWorkAreaRect(posX_, posY_);
    int pad = std::max(18, halfSizePx + 18);
    if (topRight) {
        outX = static_cast<double>(w.right - pad);
    } else {
        outX = static_cast<double>(w.left + pad);
    }
    outY = static_cast<double>(w.top + pad);
    // Guard against unusually small screens
    if (w.left + pad <= w.right - pad) {
        outX = std::clamp(outX, static_cast<double>(w.left + pad), static_cast<double>(w.right - pad));
    }
    if (w.top + pad <= w.bottom - pad) {
        outY = std::clamp(outY, static_cast<double>(w.top + pad), static_cast<double>(w.bottom - pad));
    }
}

void MovementController::computePlayfulStrollPoint(double angleRad, double distancePx, int halfSizePx,
                                                   double& outX, double& outY) const noexcept {
    RECT w = nearestWorkAreaRect(posX_, posY_);
    int pad = std::max(24, halfSizePx + 20);
    double gx = posX_ + std::cos(angleRad) * distancePx;
    double gy = posY_ + std::sin(angleRad) * distancePx;
    if (w.left + pad <= w.right - pad) {
        gx = std::clamp(gx, static_cast<double>(w.left + pad), static_cast<double>(w.right - pad));
    }
    if (w.top + pad <= w.bottom - pad) {
        gy = std::clamp(gy, static_cast<double>(w.top + pad), static_cast<double>(w.bottom - pad));
    }
    outX = gx;
    outY = gy;
}

void MovementController::clampToValidMonitor(int halfSizePx) {
    RECT r = nearestMonitorRect(posX_, posY_);
    int margin = std::max(8, halfSizePx);
    double minX = static_cast<double>(r.left + margin);
    double maxX = static_cast<double>(r.right - margin);
    double minY = static_cast<double>(r.top + margin);
    double maxY = static_cast<double>(r.bottom - margin);
    if (minX <= maxX) posX_ = std::clamp(posX_, minX, maxX);
    if (minY <= maxY) posY_ = std::clamp(posY_, minY, maxY);
}

WallEdge MovementController::detectAndClampBoundaries(int halfSizePx) {
    int margin = std::max(8, halfSizePx);
    int ix = static_cast<int>(std::lround(posX_));
    int iy = static_cast<int>(std::lround(posY_));

    // Only clamp when moving outside the union of all monitors (allows seamless multi-monitor traversal!)
    RECT mon = nearestMonitorRect(posX_, posY_);
    WallEdge hit = WallEdge::None;

    if (!pointInAnyMonitor(ix - margin, iy) && posX_ < mon.left + margin) {
        posX_ = static_cast<double>(mon.left + margin);
        if (velX_ < 0) velX_ = 0;
        hit = WallEdge::West;
    } else if (!pointInAnyMonitor(ix + margin, iy) && posX_ > mon.right - margin) {
        posX_ = static_cast<double>(mon.right - margin);
        if (velX_ > 0) velX_ = 0;
        hit = WallEdge::East;
    }

    if (!pointInAnyMonitor(ix, iy - margin) && posY_ < mon.top + margin) {
        posY_ = static_cast<double>(mon.top + margin);
        if (velY_ < 0) velY_ = 0;
        hit = WallEdge::North;
    } else if (!pointInAnyMonitor(ix, iy + margin) && posY_ > mon.bottom - margin) {
        posY_ = static_cast<double>(mon.bottom - margin);
        if (velY_ > 0) velY_ = 0;
        hit = WallEdge::South;
    }

    // Even if not actively clamping, report if resting right beside an outer screen edge
    if (hit == WallEdge::None) {
        constexpr int kEdgeSense = 4;
        if (!pointInAnyMonitor(ix - margin - kEdgeSense, iy)) hit = WallEdge::West;
        else if (!pointInAnyMonitor(ix + margin + kEdgeSense, iy)) hit = WallEdge::East;
        else if (!pointInAnyMonitor(ix, iy - margin - kEdgeSense)) hit = WallEdge::North;
        else if (!pointInAnyMonitor(ix, iy + margin + kEdgeSense)) hit = WallEdge::South;
    }

    return hit;
}

Direction8 MovementController::computeDirectionWithHysteresis(double dx, double dy) const noexcept {
    // Screen coordinates: +X is East, +Y is South, -Y is North
    double angleDeg = std::atan2(dy, dx) * (180.0 / kPi); // -180..180, 0=E, 90=S, -90=N
    // Map so 0 deg = North, clockwise: E=90, S=180, W=270
    double cwDeg = std::fmod(angleDeg + 90.0 + 360.0, 360.0);

    // Check angular distance from current direction center (hysteresis +/- 8 deg)
    double currentCenter = static_cast<int>(direction_) * 45.0;
    double diff = std::abs(cwDeg - currentCenter);
    if (diff > 180.0) diff = 360.0 - diff;
    if (diff < 22.5 + 8.0) {
        return direction_;
    }

    int sector = static_cast<int>(std::floor((cwDeg + 22.5) / 45.0)) % 8;
    return static_cast<Direction8>(sector);
}

MovementOutput MovementController::update(double dtSec, const AppSettings& settings,
                                          int halfSizePx, const MovementCommand& cmd) {
    dtSec = std::clamp(dtSec, 0.001, 0.1);
    elapsedTotal_ += dtSec;
    if (sprintCooldown_ > 0.0) {
        sprintCooldown_ = std::max(0.0, sprintCooldown_ - dtSec);
    }

    MovementOutput out;
    POINT cursor{static_cast<LONG>(posX_), static_cast<LONG>(posY_)};
    bool gotCursor = (::GetCursorPos(&cursor) != FALSE);

    // 1. Smoothed mouse velocity & sudden movement / teasing detection
    if (gotCursor) {
        if (!hasPrevCursor_) {
            prevCursor_ = cursor;
            hasPrevCursor_ = true;
        }
        double cdx = static_cast<double>(cursor.x - prevCursor_.x);
        double cdy = static_cast<double>(cursor.y - prevCursor_.y);
        double cdist = std::hypot(cdx, cdy);
        prevCursor_ = cursor;

        // Filter impossible single-tick teleports (e.g. RDP / desktop switch)
        double instSpeed = (cdist < 2500.0) ? (cdist / dtSec) : 0.0;
        double alpha = 1.0 - std::exp(-dtSec / 0.12); // ~120 ms smoothing window
        smoothCursorSpeed_ += (instSpeed - smoothCursorSpeed_) * alpha;
        if (smoothCursorSpeed_ < 1.0) smoothCursorSpeed_ = 0.0;

        if (cdist >= 2.0) {
            timeSinceCursorMove_ = 0.0;
            out.cursorMovedRecently = true;

            // Detect sharp direction reversals (teasing back and forth)
            if (cdist >= 18.0 && instSpeed >= 350.0) {
                double ndx = cdx / cdist;
                double ndy = cdy / cdist;
                double dot = ndx * lastCursorDirX_ + ndy * lastCursorDirY_;
                if ((lastCursorDirX_ != 0.0 || lastCursorDirY_ != 0.0) && dot < -0.55) {
                    reversalTimestamps_[reversalWriteIdx_] = elapsedTotal_;
                    reversalWriteIdx_ = (reversalWriteIdx_ + 1) % static_cast<int>(reversalTimestamps_.size());
                }
                lastCursorDirX_ = ndx;
                lastCursorDirY_ = ndy;
            }
        } else {
            timeSinceCursorMove_ += dtSec;
        }

        // Count reversals within last 3.5 seconds
        int recentReversals = 0;
        for (double ts : reversalTimestamps_) {
            if (elapsedTotal_ - ts <= 3.5) ++recentReversals;
        }
        if (recentReversals >= 4 && (elapsedTotal_ - lastTeaseTriggerTime_) > 25.0) {
            out.teasedByCursor = true;
            lastTeaseTriggerTime_ = elapsedTotal_;
            reversalTimestamps_.fill(-100.0);
        }

        if (smoothCursorSpeed_ >= settings.mouseVelocityThreshold * 0.75) {
            out.suddenCursorBurst = true;
        }
    }

    // 2. Vector from character to cursor
    double dxCursor = static_cast<double>(cursor.x) - posX_;
    double dyCursor = static_cast<double>(cursor.y) - posY_;
    double distCursor = std::hypot(dxCursor, dyCursor);

    double stopR = settings.cursorStopDistance;
    double startR = stopR + 18.0;

    if (cmd.walkToPoint) {
        // Autonomous waypoint walk (e.g., stomping to top-left/top-right corner to pout, or playful stroll).
        // Completely ignores the mouse cursor and does not sprint!
        forceCancelSprint(settings.sprintCooldownSec);
        following_ = false;

        double toX = cmd.goalX - posX_;
        double toY = cmd.goalY - posY_;
        double distGoal = std::hypot(toX, toY);

        if (distGoal <= 10.0) {
            posX_ = cmd.goalX;
            posY_ = cmd.goalY;
            velX_ = 0.0;
            velY_ = 0.0;
            out.reachedGoal = true;
        } else {
            double slowFactor = std::clamp(distGoal / 45.0, 0.45, 1.0);
            double desiredSpeed = settings.walkSpeed * std::clamp(cmd.speedMultiplier, 0.4, 1.8) * slowFactor;
            double dirX = toX / distGoal;
            double dirY = toY / distGoal;
            double blend = 1.0 - std::exp(-dtSec * 10.0);
            velX_ += (dirX * desiredSpeed - velX_) * blend;
            velY_ += (dirY * desiredSpeed - velY_) * blend;
            direction_ = computeDirectionWithHysteresis(dirX, dirY);

            double stepX = velX_ * dtSec;
            double stepY = velY_ * dtSec;
            if (std::hypot(stepX, stepY) >= distGoal) {
                posX_ = cmd.goalX;
                posY_ = cmd.goalY;
                velX_ = 0.0;
                velY_ = 0.0;
                out.reachedGoal = true;
            } else {
                posX_ += stepX;
                posY_ += stepY;
            }
        }
    } else if (!cmd.followCursor) {
        // Stationary autonomous activity (eating martabak, drinking boba, pouting in corner, napping)
        forceCancelSprint(settings.sprintCooldownSec);
        double brake = std::exp(-dtSec * 14.0);
        velX_ *= brake;
        velY_ *= brake;
        if (std::hypot(velX_, velY_) < 6.0) {
            velX_ = 0.0;
            velY_ = 0.0;
        }
        following_ = false;
    } else {
        // Normal cursor following with hysteresis
        if (!following_ && distCursor > startR) {
            following_ = true;
        } else if (following_ && distCursor <= stopR) {
            following_ = false;
        }

        double targetX = posX_;
        double targetY = posY_;
        if (distCursor > 1.0) {
            double ux = dxCursor / distCursor;
            double uy = dyCursor / distCursor;
            targetX = static_cast<double>(cursor.x) - ux * (stopR * 0.85);
            targetY = static_cast<double>(cursor.y) - uy * (stopR * 0.85);
        }

        double toTargetX = targetX - posX_;
        double toTargetY = targetY - posY_;
        double distToTarget = std::hypot(toTargetX, toTargetY);

        // 3. Neon Sprint State Machine with hysteresis & configurable 30-second cooldown
        const double sprintTriggerDist = settings.sprintActivationDistance;
        const double sprintExitDist = std::clamp(std::max(stopR * 2.1, sprintTriggerDist * 0.36), 75.0, sprintTriggerDist * 0.60);

        bool wantsSprint = settings.sprintEnabled &&
                           sprintCooldown_ <= 0.0 &&
                           (distCursor >= sprintTriggerDist ||
                            (smoothCursorSpeed_ >= settings.mouseVelocityThreshold && distCursor >= stopR * 2.8));

        if (!settings.sprintEnabled) {
            forceCancelSprint(settings.sprintCooldownSec);
        } else {
            switch (sprintPhase_) {
                case SprintPhase::None:
                    if (following_ && wantsSprint) {
                        sprintPhase_ = SprintPhase::Accelerating;
                        sprintPhaseTimer_ = 0.0;
                    }
                    break;

                case SprintPhase::Accelerating:
                    sprintPhaseTimer_ += dtSec;
                    if (!following_ || distCursor <= sprintExitDist) {
                        sprintPhase_ = SprintPhase::Decelerating;
                        sprintPhaseTimer_ = 0.0;
                    } else if (sprintPhaseTimer_ >= 0.13) {
                        sprintPhase_ = SprintPhase::Sprinting;
                        sprintPhaseTimer_ = 0.0;
                    }
                    break;

                case SprintPhase::Sprinting:
                    sprintPhaseTimer_ += dtSec;
                    if (!following_ || distCursor <= sprintExitDist) {
                        sprintPhase_ = SprintPhase::Decelerating;
                        sprintPhaseTimer_ = 0.0;
                    }
                    break;

                case SprintPhase::Decelerating:
                    sprintPhaseTimer_ += dtSec;
                    if (sprintPhaseTimer_ >= 0.16 || distCursor <= stopR) {
                        sprintPhase_ = SprintPhase::None;
                        sprintPhaseTimer_ = 0.0;
                        // Enforce full 30-second (configurable) sprint cooldown after sprinting
                        sprintCooldown_ = settings.sprintCooldownSec;
                    }
                    break;
            }
        }

        // 4. Smooth acceleration & deceleration toward target
        double desiredSpeed = 0.0;
        double accelRate = 8.0;
        if (following_ && distToTarget > 1.0) {
            if (sprintPhase_ == SprintPhase::Accelerating) {
                desiredSpeed = settings.walkSpeed + (settings.sprintSpeed - settings.walkSpeed) * 0.65;
                accelRate = 14.0;
            } else if (sprintPhase_ == SprintPhase::Sprinting) {
                desiredSpeed = settings.sprintSpeed;
                accelRate = 16.0;
            } else if (sprintPhase_ == SprintPhase::Decelerating) {
                desiredSpeed = settings.walkSpeed * 0.85;
                accelRate = 11.0;
            } else {
                double slowZone = 55.0;
                double factor = std::clamp(distToTarget / slowZone, 0.35, 1.0);
                desiredSpeed = settings.walkSpeed * factor;
                accelRate = 9.5;
            }

            double dirX = toTargetX / distToTarget;
            double dirY = toTargetY / distToTarget;
            double desiredVx = dirX * desiredSpeed;
            double desiredVy = dirY * desiredSpeed;
            double blend = 1.0 - std::exp(-dtSec * accelRate);
            velX_ += (desiredVx - velX_) * blend;
            velY_ += (desiredVy - velY_) * blend;

            direction_ = computeDirectionWithHysteresis(dirX, dirY);
        } else {
            double brake = std::exp(-dtSec * 14.0);
            velX_ *= brake;
            velY_ *= brake;
            if (std::hypot(velX_, velY_) < 6.0) {
                velX_ = 0.0;
                velY_ = 0.0;
            }
        }

        double stepX = velX_ * dtSec;
        double stepY = velY_ * dtSec;
        if (following_ && std::hypot(stepX, stepY) > distToTarget && distToTarget > 0.0) {
            posX_ = targetX;
            posY_ = targetY;
            velX_ *= 0.5;
            velY_ *= 0.5;
        } else {
            posX_ += stepX;
            posY_ += stepY;
        }
    }

    WallEdge wall = detectAndClampBoundaries(halfSizePx);
    double curSpeed = std::hypot(velX_, velY_);

    out.posX = posX_;
    out.posY = posY_;
    out.speed = curSpeed;
    out.distToCursor = distCursor;
    out.smoothCursorSpeed = smoothCursorSpeed_;
    out.sprintCooldownRemaining = sprintCooldown_;
    out.moving = cmd.walkToPoint ? !out.reachedGoal : (following_ || (curSpeed >= 12.0));
    out.direction = direction_;
    out.sprintPhase = sprintPhase_;
    out.touchingWall = wall;
    return out;
}

} // namespace dc
