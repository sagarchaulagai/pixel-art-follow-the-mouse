#include "state_machine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace dc {

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
}

const char* companionStateName(CompanionState st) noexcept {
    switch (st) {
        case CompanionState::Idle:                return "Idle";
        case CompanionState::Alert:               return "Alert";
        case CompanionState::Walking:             return "Walking";
        case CompanionState::SprintAccel:         return "SprintAccel";
        case CompanionState::Sprinting:           return "Sprinting";
        case CompanionState::SprintDecel:         return "SprintDecel";
        case CompanionState::Tired:               return "Tired";
        case CompanionState::Sleeping:            return "Sleeping";
        case CompanionState::Dancing:             return "Dancing";
        case CompanionState::GoingToCornerToPout: return "GoingToCornerToPout";
        case CompanionState::Pouting:             return "Pouting";
        case CompanionState::EatingMartabak:      return "EatingMartabak";
        case CompanionState::DrinkingBoba:        return "DrinkingBoba";
        case CompanionState::ScratchSelf:         return "ScratchSelf";
        case CompanionState::ScratchWall:         return "ScratchWall";
        case CompanionState::Strolling:           return "Strolling";
    }
    return "Idle";
}

AnimationStateMachine::AnimationStateMachine()
    : rng_(static_cast<uint32_t>(
          std::chrono::steady_clock::now().time_since_epoch().count() ^ 0x9E3779B9u)) {}

void AnimationStateMachine::resetToIdle(const AppSettings& settings) {
    state_ = CompanionState::Idle;
    currentClipName_ = "idle_sitting";
    currentFrameIndex_ = 0;
    phaseSubIndex_ = 0;
    frameTimerSec_ = 0.0;
    stateElapsedSec_ = 0.0;
    minStateDurationSec_ = 0.0;
    completedLoops_ = 0;
    targetLoops_ = 0;
    interruptible_ = true;
    manualTrigger_ = false;
    chainBobaAfterMartabak_ = false;
    scheduledNap_ = false;
    inactivitySec_ = 0.0;

    snackTimerSec_ = settings.snackIntervalSec;
    poutTimerSec_ = settings.poutIntervalSec;
    sleepyTimerSec_ = settings.sleepRoutineIntervalSec;
    routineBreatherSec_ = 15.0;
    scheduleNextRandomIdle(settings);
}

void AnimationStateMachine::onSettingsUpdated(const AppSettings& settings) {
    snackTimerSec_ = std::min(snackTimerSec_, settings.snackIntervalSec);
    poutTimerSec_ = std::min(poutTimerSec_, settings.poutIntervalSec);
    sleepyTimerSec_ = std::min(sleepyTimerSec_, settings.sleepRoutineIntervalSec);
}

void AnimationStateMachine::scheduleNextRandomIdle(const AppSettings& settings) {
    double lo = std::max(5.0, settings.randomAnimMinSec);
    double hi = std::max(lo + 2.0, settings.randomAnimMaxSec);
    std::uniform_real_distribution<double> dist(lo, hi);
    nextRandomAnimInSec_ = dist(rng_);
}

std::string AnimationStateMachine::resolveSafeClip(const std::string& desired,
                                                   const std::string& fallback,
                                                   const AnimationLoader& loader) const {
    if (loader.hasAnimation(desired)) return desired;
    if (!fallback.empty() && loader.hasAnimation(fallback)) return fallback;
    return "idle_sitting";
}

void AnimationStateMachine::enterState(CompanionState newState,
                                       const std::string& clipName,
                                       bool interruptible,
                                       int targetLoops,
                                       double minDurationSec,
                                       const AnimationLoader& loader) {
    state_ = newState;
    currentClipName_ = resolveSafeClip(clipName, "idle_sitting", loader);
    currentFrameIndex_ = 0;
    phaseSubIndex_ = 0;
    frameTimerSec_ = 0.0;
    stateElapsedSec_ = 0.0;
    minStateDurationSec_ = minDurationSec;
    completedLoops_ = 0;
    targetLoops_ = targetLoops;
    interruptible_ = interruptible;

    if (const auto* clip = loader.getClip(currentClipName_)) {
        if (newState == CompanionState::SprintAccel && !clip->accelIndices.empty()) {
            currentFrameIndex_ = clip->accelIndices.front();
        } else if (newState == CompanionState::Sprinting && !clip->mainIndices.empty()) {
            currentFrameIndex_ = clip->mainIndices.front();
        } else if (newState == CompanionState::SprintDecel && !clip->decelIndices.empty()) {
            currentFrameIndex_ = clip->decelIndices.front();
        }
    }
}

void AnimationStateMachine::triggerSnackBreak(const AnimationLoader& loader) {
    manualTrigger_ = false;
    scheduledNap_ = false;
    if (loader.hasAnimation("eat_martabak")) {
        chainBobaAfterMartabak_ = loader.hasAnimation("drink_boba");
        enterState(CompanionState::EatingMartabak, "eat_martabak", false, 3, 4.5, loader);
    } else if (loader.hasAnimation("drink_boba")) {
        chainBobaAfterMartabak_ = false;
        enterState(CompanionState::DrinkingBoba, "drink_boba", false, 3, 4.5, loader);
    }
}

void AnimationStateMachine::triggerCornerPout(const MovementController& movement,
                                              int halfSizePx,
                                              const AnimationLoader& loader) {
    manualTrigger_ = false;
    chainBobaAfterMartabak_ = false;
    scheduledNap_ = false;

    // Pick top-left or top-right corner randomly (with slight bias to alternate for variety)
    std::uniform_real_distribution<double> coin(0.0, 1.0);
    bool topRight = (coin(rng_) < 0.72) ? !lastCornerTopRight_ : lastCornerTopRight_;
    lastCornerTopRight_ = topRight;

    movement.computeTopCornerPoint(topRight, halfSizePx, goalX_, goalY_);
    goalSpeedMult_ = 1.25; // Brisk huffy march to the corner!

    // Choose initial directional walk animation toward corner
    double dx = goalX_ - movement.x();
    double dy = goalY_ - movement.y();
    Direction8 initDir = (dx >= 0.0)
        ? ((dy < -20.0) ? Direction8::NorthEast : Direction8::East)
        : ((dy < -20.0) ? Direction8::NorthWest : Direction8::West);

    enterState(CompanionState::GoingToCornerToPout,
               directionWalkAnimName(initDir),
               false, // Ignores cursor completely while marching to corner!
               0,
               0.0,
               loader);
}

void AnimationStateMachine::triggerSleepyRoutine(const AnimationLoader& loader) {
    manualTrigger_ = false;
    chainBobaAfterMartabak_ = false;
    scheduledNap_ = true;

    if (loader.hasAnimation("tired_yawn")) {
        enterState(CompanionState::Tired, "tired_yawn", false, 0, 3.2, loader);
    } else {
        enterState(CompanionState::Sleeping, "sleeping", true, 0, 10.0, loader);
    }
}

void AnimationStateMachine::triggerManualAnimation(CompanionState targetState,
                                                   const MovementController& movement,
                                                   int halfSizePx,
                                                   WallEdge wall) {
    activeWall_ = wall;
    manualTrigger_ = true;
    chainBobaAfterMartabak_ = false;
    scheduledNap_ = false;
    ::GetCursorPos(&manualAnchorCursor_);
    stateElapsedSec_ = 0.0;
    completedLoops_ = 0;
    frameTimerSec_ = 0.0;
    currentFrameIndex_ = 0;
    phaseSubIndex_ = 0;

    switch (targetState) {
        case CompanionState::Dancing:
            state_ = CompanionState::Dancing;
            currentClipName_ = "dance_loop";
            interruptible_ = true;
            targetLoops_ = 2;
            minStateDurationSec_ = 2.0;
            break;
        case CompanionState::GoingToCornerToPout:
        case CompanionState::Pouting: {
            // March to top-left or top-right corner and pout while ignoring cursor!
            std::uniform_real_distribution<double> coin(0.0, 1.0);
            bool topRight = (coin(rng_) < 0.72) ? !lastCornerTopRight_ : lastCornerTopRight_;
            lastCornerTopRight_ = topRight;
            movement.computeTopCornerPoint(topRight, halfSizePx, goalX_, goalY_);
            goalSpeedMult_ = 1.25;
            state_ = CompanionState::GoingToCornerToPout;
            currentClipName_ = (goalX_ >= movement.x()) ? "walk_northeast" : "walk_northwest";
            interruptible_ = false;
            targetLoops_ = 0;
            minStateDurationSec_ = 0.0;
            break;
        }
        case CompanionState::EatingMartabak:
            state_ = CompanionState::EatingMartabak;
            currentClipName_ = "eat_martabak";
            interruptible_ = false; // Does not follow cursor while eating!
            targetLoops_ = 3;
            minStateDurationSec_ = 4.5;
            break;
        case CompanionState::DrinkingBoba:
            state_ = CompanionState::DrinkingBoba;
            currentClipName_ = "drink_boba";
            interruptible_ = false; // Does not follow cursor while drinking boba!
            targetLoops_ = 3;
            minStateDurationSec_ = 4.5;
            break;
        case CompanionState::Sleeping:
            state_ = CompanionState::Sleeping;
            currentClipName_ = "sleeping";
            interruptible_ = true;
            targetLoops_ = 0;
            minStateDurationSec_ = 2.0;
            break;
        case CompanionState::ScratchSelf:
            state_ = CompanionState::ScratchSelf;
            currentClipName_ = "scratch_self";
            interruptible_ = true;
            targetLoops_ = 3;
            minStateDurationSec_ = 1.2;
            break;
        case CompanionState::ScratchWall:
            state_ = CompanionState::ScratchWall;
            currentClipName_ = wallScratchAnimName(wall);
            interruptible_ = true;
            targetLoops_ = 4;
            minStateDurationSec_ = 1.2;
            break;
        case CompanionState::Tired:
            state_ = CompanionState::Tired;
            currentClipName_ = "tired_yawn";
            interruptible_ = false;
            scheduledNap_ = true;
            targetLoops_ = 0;
            minStateDurationSec_ = 3.2;
            break;
        case CompanionState::Alert:
            state_ = CompanionState::Alert;
            currentClipName_ = "alert_surprised";
            interruptible_ = false;
            targetLoops_ = 0;
            minStateDurationSec_ = 0.6;
            break;
        default:
            state_ = CompanionState::Idle;
            currentClipName_ = "idle_sitting";
            interruptible_ = true;
            targetLoops_ = 0;
            minStateDurationSec_ = 0.0;
            manualTrigger_ = false;
            break;
    }
}

bool AnimationStateMachine::shouldInterruptSpecial(const MovementOutput& move,
                                                   const AppSettings& settings) const noexcept {
    if (!interruptible_) return false;
    if (stateElapsedSec_ < 0.45) return false;

    // During a scheduled 15-min nap, let her sleep undisturbed for the first minStateDurationSec_
    if (state_ == CompanionState::Sleeping && scheduledNap_ && stateElapsedSec_ < minStateDurationSec_) {
        return false;
    }

    if (manualTrigger_) {
        POINT cur{};
        if (!::GetCursorPos(&cur)) return false;
        double movedFromMenu = std::hypot(
            static_cast<double>(cur.x - manualAnchorCursor_.x),
            static_cast<double>(cur.y - manualAnchorCursor_.y)
        );
        double wakeDist = std::max(settings.cursorStopDistance + 120.0, 180.0);
        return movedFromMenu > 160.0 && move.distToCursor > wakeDist;
    }

    double wakeDist = std::max(settings.cursorStopDistance + 55.0, 105.0);
    return move.distToCursor > wakeDist;
}

MovementCommand AnimationStateMachine::getMovementCommand(const MovementOutput& move,
                                                          const AppSettings& settings) const noexcept {
    MovementCommand cmd;

    // Autonomous corner march when mad (ignores cursor completely!)
    if (state_ == CompanionState::GoingToCornerToPout) {
        cmd.followCursor = false;
        cmd.walkToPoint = true;
        cmd.goalX = goalX_;
        cmd.goalY = goalY_;
        cmd.speedMultiplier = goalSpeedMult_;
        return cmd;
    }

    // Playful idle stroll (yields to cursor if mouse moves far away)
    if (state_ == CompanionState::Strolling) {
        if (shouldInterruptSpecial(move, settings)) {
            cmd.followCursor = true;
            cmd.walkToPoint = false;
        } else {
            cmd.followCursor = false;
            cmd.walkToPoint = true;
            cmd.goalX = goalX_;
            cmd.goalY = goalY_;
            cmd.speedMultiplier = goalSpeedMult_;
        }
        return cmd;
    }

    // Never follow cursor while eating martabak, drinking boba, pouting in corner, or yawning!
    if (state_ == CompanionState::EatingMartabak ||
        state_ == CompanionState::DrinkingBoba ||
        state_ == CompanionState::Pouting ||
        state_ == CompanionState::Tired) {
        cmd.followCursor = false;
        cmd.walkToPoint = false;
        return cmd;
    }

    // Normal cursor-following states
    if (state_ == CompanionState::Idle ||
        state_ == CompanionState::Walking ||
        state_ == CompanionState::SprintAccel ||
        state_ == CompanionState::Sprinting ||
        state_ == CompanionState::SprintDecel) {
        cmd.followCursor = true;
        return cmd;
    }

    if (state_ == CompanionState::Alert) {
        cmd.followCursor = (stateElapsedSec_ >= minStateDurationSec_);
        return cmd;
    }

    // Sleeping / Dancing / Scratching stay put until interrupted
    cmd.followCursor = shouldInterruptSpecial(move, settings);
    return cmd;
}

bool AnimationStateMachine::tryTriggerScheduledRoutine(const MovementOutput& move,
                                                       const MovementController& movement,
                                                       int halfSizePx,
                                                       const AppSettings& settings,
                                                       const AnimationLoader& loader) {
    if (!settings.randomAnimationsEnabled) return false;
    if (routineBreatherSec_ > 0.0) return false;
    // Wait politely if mid-sprint so we don't snap abruptly out of lightning speed
    if (move.sprintPhase != SprintPhase::None) return false;

    // Priority: 15-min Sleepy > 10-min Mad Corner Pout > 5-min Eat Martabak + Drink Boba
    if (sleepyTimerSec_ <= 0.0 && (loader.hasAnimation("tired_yawn") || loader.hasAnimation("sleeping"))) {
        sleepyTimerSec_ = settings.sleepRoutineIntervalSec;
        triggerSleepyRoutine(loader);
        return true;
    }

    if (poutTimerSec_ <= 0.0 && loader.hasAnimation("pouting")) {
        poutTimerSec_ = settings.poutIntervalSec;
        triggerCornerPout(movement, halfSizePx, loader);
        return true;
    }

    if (snackTimerSec_ <= 0.0 && (loader.hasAnimation("eat_martabak") || loader.hasAnimation("drink_boba"))) {
        snackTimerSec_ = settings.snackIntervalSec;
        triggerSnackBreak(loader);
        return true;
    }

    return false;
}

bool AnimationStateMachine::tryTriggerSpontaneousIdle(const MovementOutput& move,
                                                      const MovementController& movement,
                                                      int halfSizePx,
                                                      const AppSettings& settings,
                                                      const AnimationLoader& loader) {
    struct Candidate {
        CompanionState state;
        std::string clip;
        double weight;
        double cooldownSec;
        int loops;
        bool interruptible;
    };

    std::vector<Candidate> pool;
    auto addIfReady = [&](CompanionState st, const std::string& clip, double weight,
                          double cd, int loops, bool interruptible) {
        if (weight <= 0.0 || (!clip.empty() && !loader.hasAnimation(clip))) return;
        auto it = stateLastPlayedTime_.find(static_cast<int>(st));
        if (it != stateLastPlayedTime_.end() && (totalTimeSec_ - it->second) < cd) return;
        if (st == lastSpecialState_) weight *= 0.15;
        pool.push_back({st, clip, weight, cd, loops, interruptible});
    };

    addIfReady(CompanionState::Dancing,        "dance_loop",   settings.probDance * 1.3, 140.0, 1, true);
    addIfReady(CompanionState::EatingMartabak, "eat_martabak", settings.probEatMartabak * 0.5, 180.0, 2, false);
    addIfReady(CompanionState::DrinkingBoba,   "drink_boba",   settings.probDrinkBoba * 0.5,   180.0, 2, false);
    addIfReady(CompanionState::Pouting,        "pouting",      settings.probPout * 0.35,       220.0, 4, false);

    // Lively curiosity stroll around her neighborhood on the desktop
    addIfReady(CompanionState::Strolling, "walk_south", 0.22, 65.0, 0, true);

    if (move.touchingWall != WallEdge::None) {
        addIfReady(CompanionState::ScratchWall, wallScratchAnimName(move.touchingWall),
                   settings.probScratch * 1.6, 50.0, 4, true);
    } else {
        addIfReady(CompanionState::ScratchSelf, "scratch_self", settings.probScratch * 1.2, 55.0, 3, true);
    }

    if (pool.empty()) {
        if (loader.hasAnimation("scratch_self")) {
            pool.push_back({CompanionState::ScratchSelf, "scratch_self", 1.0, 0.0, 3, true});
        } else {
            return false;
        }
    }

    double totalW = 0.0;
    for (const auto& c : pool) totalW += c.weight;
    if (totalW <= 0.0) return false;

    std::uniform_real_distribution<double> pick(0.0, totalW);
    double r = pick(rng_);
    const Candidate* chosen = &pool.back();
    for (const auto& c : pool) {
        if (r <= c.weight) {
            chosen = &c;
            break;
        }
        r -= c.weight;
    }

    manualTrigger_ = false;
    chainBobaAfterMartabak_ = false;
    scheduledNap_ = false;
    activeWall_ = move.touchingWall;
    lastSpecialState_ = chosen->state;
    stateLastPlayedTime_[static_cast<int>(chosen->state)] = totalTimeSec_;

    if (chosen->state == CompanionState::Pouting) {
        triggerCornerPout(movement, halfSizePx, loader);
        return true;
    }

    if (chosen->state == CompanionState::Strolling) {
        std::uniform_real_distribution<double> angDist(0.0, kTwoPi);
        std::uniform_real_distribution<double> radDist(90.0, 175.0);
        movement.computePlayfulStrollPoint(angDist(rng_), radDist(rng_), halfSizePx, goalX_, goalY_);
        goalSpeedMult_ = 0.72;
        enterState(CompanionState::Strolling, directionWalkAnimName(move.direction), true, 0, 0.0, loader);
        return true;
    }

    enterState(chosen->state, chosen->clip, chosen->interruptible, chosen->loops, 1.5, loader);
    return true;
}

void AnimationStateMachine::advanceFrame(double dtSec,
                                         const AppSettings& settings,
                                         const AnimationLoader& loader) {
    const AnimationClip* clip = loader.getClip(currentClipName_);
    if (!clip || clip->frames.empty()) return;

    double fpsScale = std::clamp(settings.animationFps / 10.0, 0.25, 3.0);

    const std::vector<int>* phaseList = nullptr;
    if (state_ == CompanionState::SprintAccel && !clip->accelIndices.empty()) {
        phaseList = &clip->accelIndices;
    } else if (state_ == CompanionState::Sprinting && !clip->mainIndices.empty()) {
        phaseList = &clip->mainIndices;
    } else if (state_ == CompanionState::SprintDecel && !clip->decelIndices.empty()) {
        phaseList = &clip->decelIndices;
    }

    int count = phaseList ? static_cast<int>(phaseList->size()) : static_cast<int>(clip->frames.size());
    if (count <= 0) return;

    int safeFrame = std::clamp(currentFrameIndex_, 0, static_cast<int>(clip->frames.size()) - 1);
    double frameDurSec = 0.1;
    if (clip->frames[safeFrame].durationMs > 0) {
        frameDurSec = (clip->frames[safeFrame].durationMs / 1000.0) / fpsScale;
    } else {
        double effFps = std::max(0.5, clip->fps * fpsScale);
        frameDurSec = 1.0 / effFps;
    }

    frameTimerSec_ += dtSec;
    while (frameTimerSec_ >= frameDurSec) {
        frameTimerSec_ -= frameDurSec;
        if (phaseList) {
            ++phaseSubIndex_;
            if (phaseSubIndex_ >= count) {
                if (state_ == CompanionState::Sprinting) {
                    phaseSubIndex_ = 0;
                    ++completedLoops_;
                } else {
                    phaseSubIndex_ = count - 1;
                    ++completedLoops_;
                    break;
                }
            }
            currentFrameIndex_ = (*phaseList)[phaseSubIndex_];
        } else {
            if (count == 1) {
                ++completedLoops_;
                break;
            }
            ++currentFrameIndex_;
            if (currentFrameIndex_ >= count) {
                if (clip->loop) {
                    currentFrameIndex_ = 0;
                    ++completedLoops_;
                } else {
                    currentFrameIndex_ = count - 1;
                    ++completedLoops_;
                    break;
                }
            }
        }
    }
}

AnimationFrameOutput AnimationStateMachine::update(double dtSec,
                                                   const MovementOutput& move,
                                                   const MovementController& movement,
                                                   int halfSizePx,
                                                   const AppSettings& settings,
                                                   const AnimationLoader& loader) {
    dtSec = std::clamp(dtSec, 0.001, 0.1);
    totalTimeSec_ += dtSec;
    stateElapsedSec_ += dtSec;

    // Advance scheduled 5-min snack, 10-min corner pout, and 15-min sleepy timers continuously
    if (settings.randomAnimationsEnabled) {
        snackTimerSec_ = std::max(0.0, snackTimerSec_ - dtSec);
        poutTimerSec_ = std::max(0.0, poutTimerSec_ - dtSec);
        sleepyTimerSec_ = std::max(0.0, sleepyTimerSec_ - dtSec);
        if (routineBreatherSec_ > 0.0) {
            routineBreatherSec_ = std::max(0.0, routineBreatherSec_ - dtSec);
        }
    }

    // Track cursor inactivity
    if (move.moving || move.cursorMovedRecently) {
        inactivitySec_ = 0.0;
    } else {
        inactivitySec_ += dtSec;
    }

    bool isSpecialState = (state_ == CompanionState::Dancing ||
                           state_ == CompanionState::Pouting ||
                           state_ == CompanionState::EatingMartabak ||
                           state_ == CompanionState::DrinkingBoba ||
                           state_ == CompanionState::ScratchSelf ||
                           state_ == CompanionState::ScratchWall);

    // 1. Alert reaction completing -> resume chase or idle
    if (state_ == CompanionState::Alert) {
        if (stateElapsedSec_ >= minStateDurationSec_) {
            if (move.moving) {
                if (move.sprintPhase != SprintPhase::None && settings.sprintEnabled) {
                    enterState(CompanionState::SprintAccel,
                               resolveSafeClip(directionSprintAnimName(move.direction),
                                               directionWalkAnimName(move.direction), loader),
                               true, 0, 0.0, loader);
                } else {
                    enterState(CompanionState::Walking, directionWalkAnimName(move.direction),
                               true, 0, 0.0, loader);
                }
            } else {
                enterState(CompanionState::Idle, "idle_sitting", true, 0, 0.0, loader);
            }
        }
    }
    // 2. Mad march to top-left / top-right corner -> sit and pout without following cursor!
    else if (state_ == CompanionState::GoingToCornerToPout) {
        if (move.reachedGoal || stateElapsedSec_ >= 15.0) {
            enterState(CompanionState::Pouting,
                       "pouting",
                       false, // Completely ignores cursor while pouting in the corner!
                       6,     // ~12 seconds of grumpy crossed-arms pouting
                       10.0,
                       loader);
        } else {
            std::string walkClip = resolveSafeClip(directionWalkAnimName(move.direction), "idle_sitting", loader);
            if (currentClipName_ != walkClip) {
                int savedFrame = currentFrameIndex_;
                double savedTimer = frameTimerSec_;
                enterState(CompanionState::GoingToCornerToPout, walkClip, false, 0, 0.0, loader);
                if (const auto* c = loader.getClip(currentClipName_); c && !c->frames.empty()) {
                    currentFrameIndex_ = savedFrame % static_cast<int>(c->frames.size());
                    frameTimerSec_ = savedTimer;
                }
            }
        }
    }
    // 3. Playful idle stroll
    else if (state_ == CompanionState::Strolling) {
        if (shouldInterruptSpecial(move, settings)) {
            enterState(CompanionState::Walking, directionWalkAnimName(move.direction), true, 0, 0.0, loader);
        } else if (move.reachedGoal || stateElapsedSec_ >= 5.0) {
            // Arrive from stroll: occasionally scratch or sit happily
            enterState(CompanionState::Idle, "idle_sitting", true, 0, 0.0, loader);
            scheduleNextRandomIdle(settings);
        } else {
            std::string walkClip = resolveSafeClip(directionWalkAnimName(move.direction), "idle_sitting", loader);
            if (currentClipName_ != walkClip) {
                int savedFrame = currentFrameIndex_;
                double savedTimer = frameTimerSec_;
                enterState(CompanionState::Strolling, walkClip, true, 0, 0.0, loader);
                if (const auto* c = loader.getClip(currentClipName_); c && !c->frames.empty()) {
                    currentFrameIndex_ = savedFrame % static_cast<int>(c->frames.size());
                    frameTimerSec_ = savedTimer;
                }
            }
        }
    }
    // 4. Tired (yawning) -> Sleeping -> Waking up
    else if (state_ == CompanionState::Tired) {
        if (stateElapsedSec_ >= minStateDurationSec_) {
            sleepyTimerSec_ = settings.sleepRoutineIntervalSec; // Reset 15-min timer upon sleeping
            double napMin = scheduledNap_ ? 10.0 : 0.45;
            enterState(CompanionState::Sleeping, "sleeping", true, 0, napMin, loader);
        }
    } else if (state_ == CompanionState::Sleeping) {
        if (scheduledNap_ && stateElapsedSec_ >= 22.0) {
            // Scheduled 15-min power nap completes naturally with a refreshed wake-up!
            scheduledNap_ = false;
            manualTrigger_ = false;
            routineBreatherSec_ = 25.0;
            enterState(CompanionState::Alert, "alert_surprised", false, 0, 0.35, loader);
        } else if (shouldInterruptSpecial(move, settings)) {
            scheduledNap_ = false;
            manualTrigger_ = false;
            routineBreatherSec_ = 20.0;
            enterState(CompanionState::Alert, "alert_surprised", false, 0, 0.35, loader);
        }
    }
    // 5. Special states: EatingMartabak, DrinkingBoba, Pouting, Dancing, Scratch
    else if (isSpecialState) {
        if (shouldInterruptSpecial(move, settings)) {
            manualTrigger_ = false;
            chainBobaAfterMartabak_ = false;
            if (move.suddenCursorBurst) {
                enterState(CompanionState::Alert, "alert_surprised", false, 0, 0.28, loader);
            } else {
                enterState(CompanionState::Walking, directionWalkAnimName(move.direction), true, 0, 0.0, loader);
            }
        } else if (targetLoops_ > 0 && completedLoops_ >= targetLoops_ &&
                   stateElapsedSec_ >= minStateDurationSec_) {
            CompanionState finishedState = state_;
            manualTrigger_ = false;

            if (finishedState == CompanionState::EatingMartabak && chainBobaAfterMartabak_) {
                // Wash down the martabak with boba tea (still non-interruptible, ignoring cursor!)
                chainBobaAfterMartabak_ = false;
                enterState(CompanionState::DrinkingBoba, "drink_boba", false, 3, 4.5, loader);
            } else if (finishedState == CompanionState::DrinkingBoba &&
                       loader.hasAnimation("dance_loop") &&
                       std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < 0.30) {
                // Happy little dance after enjoying martabak & boba!
                routineBreatherSec_ = 25.0;
                enterState(CompanionState::Dancing, "dance_loop", true, 1, 1.5, loader);
            } else {
                if (finishedState == CompanionState::Pouting ||
                    finishedState == CompanionState::EatingMartabak ||
                    finishedState == CompanionState::DrinkingBoba) {
                    routineBreatherSec_ = 25.0;
                }
                enterState(CompanionState::Idle, "idle_sitting", true, 0, 0.0, loader);
                scheduleNextRandomIdle(settings);
            }
        }
    }
    // 6. Normal movement & idle states
    else {
        // First check if a scheduled 5m snack / 10m corner pout / 15m yawn+sleep routine is due!
        if (tryTriggerScheduledRoutine(move, movement, halfSizePx, settings, loader)) {
            // Routine started cleanly
        }
        // Teased by repeated rapid cursor reversals -> storm off to top corner and pout!
        else if (move.teasedByCursor && settings.randomAnimationsEnabled && loader.hasAnimation("pouting")) {
            poutTimerSec_ = settings.poutIntervalSec;
            lastSpecialState_ = CompanionState::Pouting;
            stateLastPlayedTime_[static_cast<int>(CompanionState::Pouting)] = totalTimeSec_;
            triggerCornerPout(movement, halfSizePx, loader);
        } else if (move.moving) {
            if (state_ == CompanionState::Idle && move.suddenCursorBurst &&
                move.distToCursor > settings.cursorStopDistance + 80.0 &&
                stateElapsedSec_ > 1.5) {
                enterState(CompanionState::Alert, "alert_surprised", false, 0, 0.22, loader);
            } else if (move.sprintPhase != SprintPhase::None && settings.sprintEnabled) {
                CompanionState desiredSprintState = CompanionState::Sprinting;
                if (move.sprintPhase == SprintPhase::Accelerating) desiredSprintState = CompanionState::SprintAccel;
                else if (move.sprintPhase == SprintPhase::Decelerating) desiredSprintState = CompanionState::SprintDecel;

                std::string desiredClip = resolveSafeClip(
                    directionSprintAnimName(move.direction),
                    directionWalkAnimName(move.direction),
                    loader
                );
                if (state_ != desiredSprintState || currentClipName_ != desiredClip) {
                    bool sameSprintLoop = (state_ == CompanionState::Sprinting &&
                                           desiredSprintState == CompanionState::Sprinting);
                    int savedSub = phaseSubIndex_;
                    double savedTimer = frameTimerSec_;
                    enterState(desiredSprintState, desiredClip, true, 0, 0.0, loader);
                    if (sameSprintLoop) {
                        if (const auto* c = loader.getClip(currentClipName_); c && !c->mainIndices.empty()) {
                            phaseSubIndex_ = savedSub % static_cast<int>(c->mainIndices.size());
                            currentFrameIndex_ = c->mainIndices[phaseSubIndex_];
                            frameTimerSec_ = savedTimer;
                        }
                    }
                }
            } else {
                std::string walkClip = resolveSafeClip(directionWalkAnimName(move.direction),
                                                       "idle_sitting", loader);
                if (state_ != CompanionState::Walking || currentClipName_ != walkClip) {
                    bool dirChange = (state_ == CompanionState::Walking);
                    int savedFrame = currentFrameIndex_;
                    double savedTimer = frameTimerSec_;
                    enterState(CompanionState::Walking, walkClip, true, 0, 0.0, loader);
                    if (dirChange) {
                        if (const auto* c = loader.getClip(currentClipName_); c && !c->frames.empty()) {
                            currentFrameIndex_ = savedFrame % static_cast<int>(c->frames.size());
                            frameTimerSec_ = savedTimer;
                        }
                    }
                }
            }
        } else {
            // Stationary -> Idle
            if (state_ != CompanionState::Idle) {
                enterState(CompanionState::Idle, "idle_sitting", true, 0, 0.0, loader);
                scheduleNextRandomIdle(settings);
            } else {
                // Prolonged mouse inactivity -> yawn then sleep
                double tiredAt = std::max(15.0, settings.sleepTimeoutSec - 20.0);
                if (inactivitySec_ >= settings.sleepTimeoutSec) {
                    scheduledNap_ = false;
                    sleepyTimerSec_ = settings.sleepRoutineIntervalSec;
                    enterState(CompanionState::Sleeping, "sleeping", true, 0, 0.45, loader);
                } else if (inactivitySec_ >= tiredAt && loader.hasAnimation("tired_yawn")) {
                    scheduledNap_ = false;
                    enterState(CompanionState::Tired, "tired_yawn", false, 0, 3.0, loader);
                } else if (settings.randomAnimationsEnabled) {
                    nextRandomAnimInSec_ -= dtSec;
                    if (nextRandomAnimInSec_ <= 0.0) {
                        if (!tryTriggerSpontaneousIdle(move, movement, halfSizePx, settings, loader)) {
                            scheduleNextRandomIdle(settings);
                        }
                    }
                }
            }
        }
    }

    advanceFrame(dtSec, settings, loader);

    AnimationFrameOutput out;
    out.clipName = currentClipName_;
    out.frameIndex = currentFrameIndex_;
    out.state = state_;
    out.isMovingState = (state_ == CompanionState::Walking ||
                         state_ == CompanionState::SprintAccel ||
                         state_ == CompanionState::Sprinting ||
                         state_ == CompanionState::SprintDecel ||
                         state_ == CompanionState::GoingToCornerToPout ||
                         state_ == CompanionState::Strolling ||
                         state_ == CompanionState::Alert);
    out.isStaticIdle = (state_ == CompanionState::Idle);
    out.isSleeping = (state_ == CompanionState::Sleeping);
    return out;
}

} // namespace dc
