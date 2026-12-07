// game.h
// CARE's two games, for both pets: FETCH and PLAY. Game is the logic, run by App on every pass of
// the loop while the game is on screen; GameView is what the screen draws (game_screens.cpp).
//
// FETCH: a field that runs from the bottom of the screen back to a tree line, with the ball in front
// of the pet at the bottom. A swipe anywhere on the field throws it that way: sideways throws go left
// or right, upward ones farther away (it lands higher up the field, smaller, as if in the distance),
// and the faster the swipe the farther it goes, so a hard sideways throw leaves the screen. The pet
// runs to where it will stop, picks it up (the cat pounces on it first), carries it back and drops
// it at the start, and only then can it be thrown again. Each one brought back counts.
//
// PLAY: a toy on a string hangs from the finger, the dog's a squeaky toy, the cat's a feather (or a
// treasure picked on the TOYS page, in either game). The pet runs after it wherever on the screen it
// is, crouches under it a moment and leaps up to grab it; the leap follows a toy that moves, but
// only so fast, so a quick pull gets it away. A leap that reaches it is a catch (GOT IT!): the pet
// comes down with it and keeps it under its paws a moment. The next game starts with a new touch
// after that: a finger still down from the catch has to lift first. Let go, the toy falls to the
// grass, and the pet stalks it and pounces, which is a catch too.
//
// Positions are screen pixels with (0, 0) at the top left. The pet's spot is under its feet; its size
// is a fraction of its size on the home screen, smaller the farther up the field it is.
#pragma once

#include <stdint.h>

namespace luna {

enum class GameKind : uint8_t { Fetch, Play };
constexpr bool kGamesBuilt = true;

// What the pet is doing, which picks its clip (game_screens.cpp has which clip plays for each: the
// cat's own, and the dog's stand-ins until hers are in).
enum class PetMove : uint8_t {
  Ready,   // fetch: waiting for the throw, facing us
  Run,     // a gallop, side on
  Pickup,  // fetch: reaching the ball and taking it in its mouth (the cat pounces on it)
  Carry,   // fetch: bringing it back, side on
  Drop,    // fetch: dropping it at the start, facing us
  Watch,   // play: sitting, facing us, the toy out of reach in the air
  Stalk,   // play: crouched side on, creeping towards the toy
  Pounce,  // play: a leap onto the toy on the grass
  Swipe,   // play: the cat swipes, the dog snaps, at the toy just above
  Hold,    // play: the toy caught (the dog's in her mouth; the cat on his back, kicking it)
};

struct GameView {
  GameKind kind = GameKind::Fetch;
  PetMove move = PetMove::Ready;
  uint32_t moveSinceMs = 0;  // the move's clip plays from here
  int16_t petX = 0, petY = 0;  // under its feet
  int16_t petZ = 0;            // play: how far off the grass it is, in a leap
  uint16_t petScale = 0;       // of 256: its size against the home screen's
  bool faceLeft = false;       // side-on clips face right; this mirrors them
  // The ball, or the toy. Fetch: its spot on the grass and how high above it, drawn ballScale/256
  // of its near size. ballHeld: it's in the pet's mouth, drawn where the clip holds things (fetch,
  // and the dog's catch in play).
  bool ballHeld = false;
  int16_t ballX = 0, ballY = 0, ballZ = 0;
  uint16_t ballScale = 256;
  // Play: the finger holding the string the toy hangs from; no string while it's let go.
  bool string = false;
  int16_t fingerX = 0, fingerY = 0;
  bool hint = true;          // SWIPE TO THROW, or MOVE YOUR FINGER before the first touch
  // The toy: -1 for the game's own (the ball; the squeaky bone or the feather), or the pet's item
  // (finds.h) drawn in its place, its gold version with toyGold. toys: the TOYS button is there, as
  // some of the game's toys are found (the dog's; a cat picks his before the game).
  int8_t toy = -1;
  bool toyGold = false;
  bool toys = false;
  uint16_t count = 0;        // balls brought back, or catches
  // A cat's game counts towards kMinCatches (toys.h): CATCHES 2/3 and three boxes, then on as usual.
  bool goal = false;
  uint32_t cheerSinceMs = 0; // the last one counted, for a moment of GOT IT! (0 = none yet)
};

class Game {
 public:
  // What happened in an update(), for sounds.
  enum Event : uint8_t {
    kThrown = 1,    // fetch: a swipe threw the ball
    kPickedUp = 2,  // fetch: the pet has the ball (the cat's pounce)
    kReturned = 4,  // fetch: back at the start with it
    kPounced = 8,   // play: a pounce lands
    kCaught = 16,   // play: ... on the toy
  };

  // The field and its depth. The nearest of it sits above BACK and TOYS (ui.h's kGamePillTop),
  // so a toy on the grass by either isn't hidden behind it.
  static constexpr int kHorizonY = 60;    // the tree line: the field's far edge, at no size
  static constexpr int kHomeY = 232;      // the pet's feet at the start, ...
  static constexpr int kHomeX = 120;
  static constexpr uint16_t kHomeScale = 192;  // ... at 3/4 of its home-screen size
  static constexpr int kBallRestY = 250;  // the ball, in front of its paws
  static constexpr int kFarY = 112;       // no throw lands farther up the field
  static constexpr int kNearY = 258;      // ... or nearer
  static constexpr int kMinSwipePx = 20;  // shorter is a tap, which throws nothing
  // Play: the pet stays on the grass along the bottom.
  static constexpr int kGroundY = 236;

  // How long each once-through move takes: the lengths of the clips (the cat's drop is longer).
  static constexpr uint32_t kReactMs = 200;      // fetch: from the throw to setting off
  static constexpr uint32_t kPickupMs = 640;     // the dog's pickup; the cat pounces on it instead
  static constexpr uint32_t kCatPickupMs = 700;
  static constexpr uint32_t kDropMs = 900, kCatDropMs = 1200;
  static constexpr uint32_t kDropLetGoMs = 360;     // the ball leaves its mouth (frame 5)
  static constexpr uint32_t kCatDropLetGoMs = 400;  // ... his (frame 5 of 12 at 100 ms)
  static constexpr uint32_t kPounceMs = 700;
  static constexpr uint32_t kPounceLandMs = 420;  // its paws come down (frame 7); the cat's pickup too
  static constexpr uint32_t kSwipeMs = 700;
  static constexpr uint32_t kHoldMs = 1000;
  static constexpr uint32_t kCheerMs = 1200;     // GOT IT!, or the count going up

  void start(GameKind kind, bool cat, uint32_t nowMs);
  void setToy(int toy, bool toys, bool gold = false) {  // the game goes on with it, wherever the old one was
    v_.toy = static_cast<int8_t>(toy);
    v_.toyGold = toy >= 0 && gold;
    v_.toys = toys;
  }
  void setGoal(bool goal) { v_.goal = goal; }
  // One pass: the finger (down, and where). Returns the Events that happened.
  uint8_t update(uint32_t nowMs, bool down, int x, int y);
  const GameView& view() const { return v_; }

  // Its size at a spot on the field, of 256: kHomeScale at kHomeY, nothing at the tree line.
  static uint16_t scaleAt(int y);

 private:
  void setMove(PetMove m, uint32_t nowMs);
  uint8_t updateFetch(uint32_t nowMs, uint32_t dt, bool down, int x, int y);
  uint8_t updatePlay(uint32_t nowMs, uint32_t dt, bool down, int x, int y);
  void throwBall(float dx, float dy, uint32_t ms, uint32_t nowMs);
  bool runTowards(float tx, float ty, float speed, uint32_t dt, bool turn = true);
  void place();

  GameView v_;
  bool cat_ = false;
  uint32_t lastMs_ = 0;
  float px_ = 0, py_ = 0;  // the pet, to a fraction of a pixel

  // The finger.
  bool down_ = false;
  int downX_ = 0, downY_ = 0, lastX_ = 0, lastY_ = 0;
  uint32_t downMs_ = 0;
  bool touched_ = false;  // play: the finger has touched the screen at least once

  // Fetch: the throw in the air (from (fromX, fromY) to (landX, landY) by landMs), the bounce to
  // its rest (restX, restY) by restMs, and where the pet is going.
  enum class Ball : uint8_t { AtHome, Flying, Bouncing, Resting, Held, Dropping };
  Ball ball_ = Ball::AtHome;
  float fromX_ = 0, fromY_ = 0, landX_ = 0, landY_ = 0, restX_ = 0, restY_ = 0, arcPx_ = 0;
  uint32_t throwMs_ = 0, landMs_ = 0, restMs_ = 0;

  // Play: the toy, its speed, and since when it's been still.
  float tx_ = 0, ty_ = 0, tvx_ = 0, tvy_ = 0;
  uint32_t stillSinceMs_ = 0;
  float stillX_ = 0, stillY_ = 0;
  uint32_t busyUntilMs_ = 0;   // a once-through move (pounce, swipe, hold) runs to here
  uint32_t restUntilMs_ = 0;   // and the pet waits to here before the next
  bool caughtThisPounce_ = false;
  bool waitMove_ = false;  // after a catch: the toy left lying isn't pounced on until it's moved
  float pounceFromX_ = 0, pounceToX_ = 0;
  float pz_ = 0;                 // the pet's height off the grass, in a leap
  float leapPx_ = 0, leapSide_ = 0;  // how high the leap goes, and which side of the toy it lands
  uint32_t crouchSinceMs_ = 0;   // crouched under the toy on the finger since then (0 = not)
  bool carrying_ = false;        // the toy caught, in its paws
  bool waitTouch_ = false;       // after a catch: the next game starts with a new touch, once the catch is over
  bool fingerDown_ = false;      // the finger itself, whether or not the toy follows it
};

}  // namespace luna
