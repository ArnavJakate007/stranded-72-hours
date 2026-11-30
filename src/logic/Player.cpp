#include "logic/Player.h"

Player::Player(int carrySlots, std::function<int(const std::string&)> sizeOf) : carry_(carrySlots, std::move(sizeOf)) {}

void Player::reset(IVec tile) {
    teleport(tile);
    facing_ = Dir::Down;
    suitMax_ = 100.0f;
    suit_ = 100.0f;
    health_ = 100.0f;
    wasInside_ = true;
    turnDelay_ = 0.0f;
    gustTimer_ = 2.5f;
    gustWarning_ = false;
    carry_.clear();
    trail_.clear();
}

void Player::teleport(IVec t) {
    tile_ = from_ = t;
    progress_ = 0.0f;
    path_.clear();
    pendingTarget_.reset();
}

float Player::pixelX() const { return (from_.x + (tile_.x - from_.x) * progress_) * 16.0f + 8.0f; }
float Player::pixelY() const { return (from_.y + (tile_.y - from_.y) * progress_) * 16.0f + 13.0f; }

void Player::beginStep(IVec to, float duration) {
    trail_.push_front(tile_);
    if (trail_.size() > 4) trail_.pop_back();
    from_ = tile_;
    tile_ = to;
    duration_ = duration;
    progress_ = 0.0001f;
}

bool Player::advance(float dt) {
    if (progress_ <= 0.0f) return false;
    progress_ += dt / duration_;
    if (progress_ < 1.0f) return false;
    progress_ = 0.0f;
    from_ = tile_;
    parity_ ^= 1;
    return true;
}
