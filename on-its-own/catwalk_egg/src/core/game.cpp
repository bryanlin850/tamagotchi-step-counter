#include "game.h"

#include <math.h>

#include <algorithm>

namespace luna {

namespace {

// Fetch.
constexpr float kRunPxMs = 0.32f;    // the pet's gallop at kHomeScale, slower as it gets smaller
constexpr float kCarryPxMs = 0.22f;  // trotting back with the ball
constexpr float kReachPx = 50;       // feet to mouth, side on, at kHomeScale
constexpr float kCatReachPx = 26;    // the cat's: to under his front paws as his pounce lands
constexpr float kArrivePx = 2.5f;
constexpr uint32_t kBounceMs = 320;
constexpr uint32_t kDropFallMs = 180;  // from its mouth to the grass
constexpr float kDropFallPx = 26;
constexpr uint32_t kCatDropFallMs = 280;  // the cat's mouth is higher as he lets go (his drop clip's)
constexpr float kCatDropFallPx = 57;

// Play.
constexpr float kStringPx = 34;      // the toy hangs this far below the finger
constexpr float kFollowMs = 70;      // how quickly it catches up with the finger
constexpr float kGravity = 0.0016f;  // px per ms per ms, once the finger lets go
constexpr float kToyRestAbove = 6;   // the toy on the grass: this far above the pet's feet line
constexpr float kStalkPxMs = 0.05f;
constexpr float kPlayRunPxMs = 0.30f;
constexpr float kPlayReachPx = 40;   // feet to the toy under its paws, side on
constexpr float kCatPlayReachPx = 26;  // the cat's, as his pounce lands
constexpr float kLowPx = 30;         // within this of the grass, the toy is low
constexpr float kStillPx = 4;
constexpr uint32_t kStillMs = 350;   // a low toy this still gets pounced on
constexpr float kPounceRangePx = 85;
constexpr float kCatchPx = 26;
constexpr float kFarPx = 95;         // farther than this from a toy on the grass, the pet runs
constexpr float kLeapRangePx = 70;   // the toy on the finger: this near (sideways), the pet crouches to leap
constexpr uint32_t kCrouchMs = 300;  // ... for this long
constexpr float kLeapTurnPxMs = 0.12f;  // how fast a leap follows a toy that moves
constexpr uint32_t kAfterHoldMs = 1500;  // the pet sits back a moment after a catch
constexpr float kScreenWf = 240;
constexpr float kEdgePx = 12;  // the ball comes to rest at least this far inside the screen

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
int16_t px(float v) { return static_cast<int16_t>(lroundf(clampf(v, -2000, 2000))); }
bool reached(uint32_t nowMs, uint32_t atMs) { return static_cast<int32_t>(nowMs - atMs) >= 0; }

}  // namespace

uint16_t Game::scaleAt(int y) {
  int s = kHomeScale * (y - kHorizonY) / (kHomeY - kHorizonY);
  return static_cast<uint16_t>(std::max(s, 24));
}

void Game::start(GameKind kind, bool cat, uint32_t nowMs) {
  *this = Game();
  cat_ = cat;
  lastMs_ = nowMs;
  v_.kind = kind;
  v_.hint = true;
  if (kind == GameKind::Fetch) {
    px_ = kHomeX;
    py_ = kHomeY;
    ball_ = Ball::AtHome;
    setMove(PetMove::Ready, nowMs);
  } else {
    // The toy hangs on its string from the top of the screen until a finger takes it.
    px_ = 80;
    py_ = kGroundY;
    tx_ = 168;
    ty_ = 112;
    stillX_ = tx_;
    stillY_ = ty_;
    stillSinceMs_ = nowMs;
    setMove(PetMove::Watch, nowMs);
  }
  place();
}

void Game::setMove(PetMove m, uint32_t nowMs) {
  if (m == v_.move && v_.moveSinceMs) return;  // a loop carries on where it is
  v_.move = m;
  v_.moveSinceMs = nowMs ? nowMs : 1;
}

uint8_t Game::update(uint32_t nowMs, bool down, int x, int y) {
  uint32_t dt = std::min<uint32_t>(nowMs - lastMs_, 50);  // a long pass (a sync) is no leap
  lastMs_ = nowMs;
  uint8_t ev = v_.kind == GameKind::Fetch ? updateFetch(nowMs, dt, down, x, y) : updatePlay(nowMs, dt, down, x, y);
  place();
  return ev;
}

// Moves the pet towards (tx, ty) at `speed` (px/ms at kHomeScale). True once it is there.
bool Game::runTowards(float tx, float ty, float speed, uint32_t dt, bool turn) {
  float dx = tx - px_, dy = ty - py_;
  float d = sqrtf(dx * dx + dy * dy);
  if (d <= kArrivePx) {
    px_ = tx;
    py_ = ty;
    return true;
  }
  float step = speed * dt * scaleAt(static_cast<int>(py_)) / kHomeScale;
  if (step >= d) {
    px_ = tx;
    py_ = ty;
  } else {
    px_ += dx / d * step;
    py_ += dy / d * step;
  }
  if (turn && fabsf(dx) > 1) v_.faceLeft = dx < 0;
  return false;
}

// ---------------------------------------------------------------- fetch

void Game::throwBall(float dx, float dy, uint32_t ms, uint32_t nowMs) {
  float len = sqrtf(dx * dx + dy * dy);
  float speed = len / std::max<float>(static_cast<float>(ms), 30.0f);  // px per ms
  float power = clampf(speed / 1.2f, 0.3f, 1.5f);
  float ux = dx / len, uy = dy / len;
  float reach = power * 190;
  fromX_ = kHomeX;
  fromY_ = kBallRestY;
  // Upwards is away down the field; a swipe down throws it short, at the bottom of the screen.
  landY_ = clampf(kBallRestY + uy * reach * (uy < 0 ? 0.9f : 0.15f), kFarY, kNearY);
  // Farther away, the same sideways distance is fewer pixels.
  float depth = 0.4f + 0.6f * scaleAt(static_cast<int>(landY_)) / scaleAt(kNearY);
  // It stays on the screen, so a hard sideways throw still shows the pet picking it up.
  landX_ = clampf(kHomeX + ux * reach * 1.15f * depth, kEdgePx + 4, kScreenWf - kEdgePx - 4);
  restX_ = clampf(landX_ + (landX_ - fromX_) * 0.12f, kEdgePx, kScreenWf - kEdgePx);
  restY_ = clampf(landY_ + (landY_ - fromY_) * 0.12f, kFarY, kNearY);
  arcPx_ = 30 + 70 * std::min(power, 1.2f);
  throwMs_ = nowMs;
  landMs_ = nowMs + 380 + static_cast<uint32_t>(420 * std::min(power, 1.2f));
  restMs_ = landMs_ + kBounceMs;
  ball_ = Ball::Flying;
}

uint8_t Game::updateFetch(uint32_t nowMs, uint32_t dt, bool down, int x, int y) {
  uint8_t ev = 0;
  // The finger: a swipe is from where it touched to where it let go.
  if (down && !down_) {
    downX_ = lastX_ = x;
    downY_ = lastY_ = y;
    downMs_ = nowMs;
  } else if (down) {
    lastX_ = x;
    lastY_ = y;
  }
  bool released = down_ && !down;
  down_ = down;
  if (released && ball_ == Ball::AtHome && v_.move == PetMove::Ready) {
    float dx = static_cast<float>(lastX_ - downX_), dy = static_cast<float>(lastY_ - downY_);
    if (dx * dx + dy * dy >= kMinSwipePx * kMinSwipePx) {
      throwBall(dx, dy, nowMs - downMs_, nowMs);
      v_.hint = false;
      ev |= kThrown;
    }
  }

  // The ball.
  if (ball_ == Ball::Flying && reached(nowMs, landMs_)) ball_ = Ball::Bouncing;
  if (ball_ == Ball::Bouncing && reached(nowMs, restMs_)) ball_ = Ball::Resting;

  // The pet.
  const float dir = restX_ >= px_ ? 1.0f : -1.0f;
  const float reach = (cat_ ? kCatReachPx : kReachPx) * scaleAt(static_cast<int>(restY_)) / kHomeScale;
  const float atX = restX_ - dir * reach, atY = restY_ - 2;
  switch (v_.move) {
    case PetMove::Ready:
      if ((ball_ == Ball::Flying || ball_ == Ball::Bouncing || ball_ == Ball::Resting) &&
          reached(nowMs, throwMs_ + kReactMs))
        setMove(PetMove::Run, nowMs);
      break;
    case PetMove::Run:
    case PetMove::Stalk:  // there before the ball stopped: waiting, crouched, to pounce
      if (runTowards(atX, atY, kRunPxMs, dt)) {
        v_.faceLeft = dir < 0;
        if (ball_ == Ball::Resting) {
          setMove(PetMove::Pickup, nowMs);
          if (cat_) ev |= kPickedUp;  // the cat's trill, as it pounces
        } else {
          setMove(PetMove::Stalk, nowMs);
        }
      } else {
        setMove(PetMove::Run, nowMs);
      }
      break;
    case PetMove::Pickup: {
      uint32_t len = cat_ ? kCatPickupMs : kPickupMs;
      uint32_t takes = cat_ ? kPounceLandMs : len * 55 / 100;  // the cat's paws come down on it
      if (ball_ == Ball::Resting && reached(nowMs, v_.moveSinceMs + takes)) {
        ball_ = Ball::Held;
        if (!cat_) ev |= kPickedUp;
      }
      if (reached(nowMs, v_.moveSinceMs + len)) {
        ball_ = Ball::Held;
        setMove(PetMove::Carry, nowMs);
        if (fabsf(px_ - kHomeX) > 1) v_.faceLeft = px_ > kHomeX;  // turned for home
      }
      break;
    }
    case PetMove::Carry:
      if (runTowards(kHomeX, kHomeY, kCarryPxMs, dt)) {
        v_.faceLeft = false;
        setMove(PetMove::Drop, nowMs);
        v_.count++;
        v_.cheerSinceMs = nowMs;
        ev |= kReturned;
      }
      break;
    case PetMove::Drop:
      if (ball_ == Ball::Held && reached(nowMs, v_.moveSinceMs + (cat_ ? kCatDropLetGoMs : kDropLetGoMs))) {
        ball_ = Ball::Dropping;
        throwMs_ = nowMs;  // when it fell
      }
      if (ball_ == Ball::Dropping && reached(nowMs, throwMs_ + (cat_ ? kCatDropFallMs : kDropFallMs))) {
        ball_ = Ball::AtHome;
      }
      if (reached(nowMs, v_.moveSinceMs + (cat_ ? kCatDropMs : kDropMs))) {
        ball_ = Ball::AtHome;
        setMove(PetMove::Ready, nowMs);
        v_.hint = true;
      }
      break;
    default:
      setMove(PetMove::Ready, nowMs);
      break;
  }
  return ev;
}

// ---------------------------------------------------------------- play

uint8_t Game::updatePlay(uint32_t nowMs, uint32_t dt, bool fingerDown, int x, int y) {
  uint8_t ev = 0;
  const float groundToy = kGroundY - kToyRestAbove;
  const float playReach = cat_ ? kCatPlayReachPx : kPlayReachPx;
  bool busy = !reached(nowMs, busyUntilMs_);

  // A catch: the pet comes down with the toy, then keeps it a moment (Hold).
  if (carrying_ && !busy) {
    if (v_.move == PetMove::Pounce) {
      pz_ = 0;  // landed
      setMove(PetMove::Hold, nowMs);
      busyUntilMs_ = nowMs + kHoldMs;
      restUntilMs_ = busyUntilMs_ + kAfterHoldMs;
      busy = true;
    } else {
      carrying_ = false;  // and lets it lie
    }
  }
  // The toy stays the pet's until that is over and a new touch takes it up: a finger still down
  // from the catch, or put down during it, has to lift first.
  const bool fresh = fingerDown && !fingerDown_;
  fingerDown_ = fingerDown;
  if (waitTouch_ && fresh && !busy) waitTouch_ = false;
  const bool down = fingerDown && !waitTouch_;

  // The toy: on the string from the finger, falling once it lets go, or in the pet's paws.
  if (down) {
    touched_ = true;
    lastX_ = x;
    lastY_ = y;
  }
  down_ = down;
  float wasX = tx_, wasY = ty_;
  if (carrying_) {
    tx_ = px_ + (v_.faceLeft ? -playReach : playReach);
    ty_ = groundToy - pz_;
    tvx_ = tvy_ = 0;
  } else if (down) {
    float k = 1.0f - expf(-static_cast<float>(dt) / kFollowMs);
    tx_ += (x - tx_) * k;
    ty_ += (y + kStringPx - ty_) * k;
  } else if (touched_) {
    tvy_ += kGravity * dt;
    tx_ += tvx_ * dt;
    ty_ += tvy_ * dt;
    if (ty_ >= groundToy) {
      ty_ = groundToy;
      tvy_ = tvy_ > 0.25f ? -tvy_ * 0.3f : 0;  // a little bounce off the grass
      tvx_ *= 0.6f;
    }
  }
  tx_ = clampf(tx_, 10, kScreenWf - 10);
  ty_ = clampf(ty_, 20, groundToy);
  if (dt && !carrying_ && (down || !touched_)) {  // its speed as the finger moved it, for when it lets go
    tvx_ = clampf((tx_ - wasX) / dt, -1, 1);
    tvy_ = clampf((ty_ - wasY) / dt, -1, 1);
  }
  if (fabsf(tx_ - stillX_) > kStillPx || fabsf(ty_ - stillY_) > kStillPx) {
    stillX_ = tx_;
    stillY_ = ty_;
    stillSinceMs_ = nowMs;
    if (down) waitMove_ = false;  // the finger moved it: game on
  }
  v_.hint = !touched_ || (waitTouch_ && !busy && !fingerDown);  // before the first touch, and the next

  // The pet.
  const float dx = tx_ - px_, adx = fabsf(dx);
  const bool low = ty_ >= kGroundY - kLowPx;
  const float dir = dx >= 0 ? 1.0f : -1.0f;
  const float side = playReach * dir;
  const float standX = clampf(tx_ - side, 20, kScreenWf - 20);  // where its paws reach the toy from
  if (busy) {
    if (v_.move == PetMove::Pounce) {
      uint32_t in = nowMs - v_.moveSinceMs;
      if (in < kPounceLandMs) {
        if (down) {  // a leap at the toy on the finger follows it, only so fast: a quick pull gets it away
          const float turn = kLeapTurnPxMs * dt;
          pounceToX_ += clampf(clampf(tx_ - leapSide_, 20, kScreenWf - 20) - pounceToX_, -turn, turn);
          leapPx_ += clampf(groundToy - ty_ - leapPx_, -turn, turn);
        }
        float f = static_cast<float>(in) / kPounceLandMs;
        px_ = pounceFromX_ + (pounceToX_ - pounceFromX_) * f;
        pz_ = leapPx_ * (1 - (1 - f) * (1 - f));  // up to it, quick off the grass
      } else {
        float f = std::min(1.0f, static_cast<float>(in - kPounceLandMs) / (kPounceMs - kPounceLandMs));
        px_ = pounceToX_;
        pz_ = leapPx_ * (1 - f * f);  // and back down
      }
      if (!caughtThisPounce_ && in >= kPounceLandMs) {
        caughtThisPounce_ = true;
        ev |= kPounced;
        float mouth = px_ + (v_.faceLeft ? -playReach : playReach);
        if (fabsf(tx_ - mouth) <= kCatchPx && fabsf(groundToy - ty_ - pz_) <= kCatchPx) {
          ev |= kCaught;
          v_.count++;
          v_.cheerSinceMs = nowMs;
          carrying_ = true;
          waitTouch_ = true;
          down_ = false;  // off the finger: no string
          waitMove_ = true;  // so a toy left by him doesn't count up on its own
        }
      }
    }
    return ev;
  }
  pz_ = 0;
  if (!reached(nowMs, restUntilMs_)) {
    crouchSinceMs_ = 0;
    setMove(PetMove::Watch, nowMs);
    return ev;
  }
  if (down) {
    // The toy on the finger, wherever it is: after it, a crouch under it, and a leap up to it.
    if (adx > kLeapRangePx) {
      crouchSinceMs_ = 0;
      runTowards(standX, py_, kPlayRunPxMs, dt);
      setMove(PetMove::Run, nowMs);
    } else if (crouchSinceMs_ && reached(nowMs, crouchSinceMs_ + kCrouchMs)) {
      crouchSinceMs_ = 0;
      v_.faceLeft = dir < 0;
      leapSide_ = side;
      leapPx_ = groundToy - ty_;
      pounceFromX_ = px_;
      pounceToX_ = standX;
      caughtThisPounce_ = false;
      setMove(PetMove::Pounce, nowMs);
      busyUntilMs_ = nowMs + kPounceMs;
      restUntilMs_ = busyUntilMs_ + 250;
    } else {
      if (!crouchSinceMs_) crouchSinceMs_ = nowMs ? nowMs : 1;
      runTowards(standX, py_, kStalkPxMs, dt);
      setMove(PetMove::Stalk, nowMs);
    }
    return ev;
  }
  // Let go, the toy lies on the grass (or hangs, before the first touch).
  crouchSinceMs_ = 0;
  if (low && !waitMove_ && adx <= kPounceRangePx && reached(nowMs, stillSinceMs_ + kStillMs)) {
    v_.faceLeft = dir < 0;
    leapPx_ = 0;
    pounceFromX_ = px_;
    pounceToX_ = standX;
    caughtThisPounce_ = false;
    setMove(PetMove::Pounce, nowMs);
    busyUntilMs_ = nowMs + kPounceMs;
    restUntilMs_ = busyUntilMs_ + 250;
  } else if (touched_ && !waitMove_ && adx > kFarPx) {
    runTowards(standX, py_, kPlayRunPxMs, dt);
    setMove(PetMove::Run, nowMs);
  } else if (low && !waitMove_) {
    runTowards(standX, py_, kStalkPxMs, dt);
    setMove(PetMove::Stalk, nowMs);
  } else {  // hanging out of reach, or left by him after a catch
    setMove(PetMove::Watch, nowMs);
  }
  return ev;
}

// ---------------------------------------------------------------- the view

void Game::place() {
  v_.petX = px(px_);
  v_.petY = px(py_);
  if (v_.kind == GameKind::Play) {
    v_.petScale = kHomeScale;
    v_.ballX = px(tx_);
    v_.ballY = px(ty_);
    v_.ballZ = 0;
    v_.ballScale = 256;
    v_.petZ = px(pz_);
    v_.ballHeld = carrying_;  // caught: under its paws as it comes down, then the dog's in her mouth, the cat's on his back
    v_.string = !touched_ || down_;
    v_.fingerX = touched_ ? static_cast<int16_t>(lastX_) : 168;
    v_.fingerY = touched_ ? static_cast<int16_t>(lastY_) : 0;
    return;
  }
  v_.petScale = scaleAt(v_.petY);
  v_.ballHeld = ball_ == Ball::Held;
  float bx = kHomeX, by = kBallRestY, bz = 0;
  uint32_t now = lastMs_;
  switch (ball_) {
    case Ball::AtHome:
      break;
    case Ball::Flying: {
      float u = clampf(static_cast<float>(now - throwMs_) / (landMs_ - throwMs_), 0, 1);
      bx = fromX_ + (landX_ - fromX_) * u;
      by = fromY_ + (landY_ - fromY_) * u;
      bz = arcPx_ * 4 * u * (1 - u);
      break;
    }
    case Ball::Bouncing: {
      float u = clampf(static_cast<float>(now - landMs_) / kBounceMs, 0, 1);
      bx = landX_ + (restX_ - landX_) * u;
      by = landY_ + (restY_ - landY_) * u;
      bz = arcPx_ * 0.18f * 4 * u * (1 - u);
      break;
    }
    case Ball::Resting:
      bx = restX_;
      by = restY_;
      break;
    case Ball::Held:  // where the screen draws it is the clip's; this is near enough for the log
      bx = px_ + (v_.faceLeft ? -1 : 1) * kReachPx * v_.petScale / kHomeScale;
      by = py_;
      bz = 40.0f * v_.petScale / kHomeScale;
      break;
    case Ball::Dropping: {
      float u = clampf(static_cast<float>(now - throwMs_) / (cat_ ? kCatDropFallMs : kDropFallMs), 0, 1);
      bz = (cat_ ? kCatDropFallPx : kDropFallPx) * (1 - u * u);
      break;
    }
  }
  v_.ballX = px(bx);
  v_.ballY = px(by);
  v_.ballScale = static_cast<uint16_t>(scaleAt(v_.ballY) * 256 / kHomeScale);
  v_.ballZ = px(bz * v_.ballScale / 256);
}

}  // namespace luna
