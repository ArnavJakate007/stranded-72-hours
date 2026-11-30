#pragma once
#include "logic/Inventory.h"
#include "logic/Types.h"
#include <algorithm>
#include <deque>
#include <optional>
#include <string>
#include <vector>

// Commander Kiran Das: tile position, smooth step movement, carried items and suit oxygen.
class Player {
public:
    explicit Player(int carrySlots, std::function<int(const std::string&)> sizeOf);
    void reset(IVec tile);

    IVec tile() const { return tile_; }
    IVec from() const { return from_; }
    float progress() const { return progress_; }       // 0 when standing, 0..1 while stepping
    bool moving() const { return progress_ > 0.0f; }
    Dir facing() const { return facing_; }
    int stepParity() const { return parity_; }
    IVec front() const { IVec d = dirVec(facing_); return {tile_.x + d.x, tile_.y + d.y}; }

    // Pixel position of the feet (centre bottom) at the current point of the step.
    float pixelX() const;
    float pixelY() const;

    void face(Dir d) { facing_ = d; }
    void beginStep(IVec to, float duration);
    // Returns true on the frame the step finishes.
    bool advance(float dt);
    void teleport(IVec t);

    Inventory<std::string>& carry() { return carry_; }
    const Inventory<std::string>& carry() const { return carry_; }

    float suit() const { return suit_; }
    void setSuit(float v) { suit_ = std::clamp(v, 0.0f, suitMax_); }
    float suitMax() const { return suitMax_; }                        // +25 with the supply pod's extra tank
    void setSuitMax(float v) { suitMax_ = v; }
    float health() const { return health_; }                          // radiation, deep cold and storm debris hurt; Medical heals at the base
    void setHealth(float v) { health_ = std::clamp(v, 0.0f, 100.0f); }
    bool wasInside() const { return wasInside_; }
    void setWasInside(bool v) { wasInside_ = v; }
    float turnDelay() const { return turnDelay_; }
    void setTurnDelay(float v) { turnDelay_ = v; }
    float gustTimer() const { return gustTimer_; }
    void setGustTimer(float v) { gustTimer_ = v; }
    bool gustWarning() const { return gustWarning_; }
    void setGustWarning(bool v) { gustWarning_ = v; }
    float bumpCooldown() const { return bumpCooldown_; }
    void setBumpCooldown(float v) { bumpCooldown_ = v; }
    std::deque<IVec>& path() { return path_; }                        // click-to-walk route
    const std::deque<IVec>& path() const { return path_; }
    std::optional<IVec>& pendingTarget() { return pendingTarget_; }     // object to use on arrival
    const std::optional<IVec>& pendingTarget() const { return pendingTarget_; }
    std::deque<IVec>& trail() { return trail_; }                       // tiles left behind, for Hana to follow
    const std::deque<IVec>& trail() const { return trail_; }

private:
    IVec tile_{}, from_{};
    Dir facing_ = Dir::Down;
    float progress_ = 0.0f, duration_ = 0.17f;
    int parity_ = 0;
    Inventory<std::string> carry_;
    float suit_ = 100.0f;
    float suitMax_ = 100.0f;
    float health_ = 100.0f;
    bool wasInside_ = true;
    float turnDelay_ = 0.0f;
    float gustTimer_ = 2.5f;
    bool gustWarning_ = false;
    float bumpCooldown_ = 0.0f;
    std::deque<IVec> path_;
    std::optional<IVec> pendingTarget_;
    std::deque<IVec> trail_;
};
