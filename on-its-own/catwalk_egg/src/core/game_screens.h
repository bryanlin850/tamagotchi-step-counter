// game_screens.h
// The screens of CARE's games (game.h), a find's reveal and TREASURES (finds.h): kit::drawGame,
// drawFind and drawTreasures (screen_kit.h), in game_screens.cpp, which drawScreen() calls for
// Screen::Game, Find and Treasures.
//
// Each move plays one of the pet's clips (petClip()): Waymond's own care clips for the cat, and for
// the dog stand-ins from the clips the egg already has until hers are in. The field, the ball, the
// toys and the found items are drawn here, in code.
#pragma once

#include <stdint.h>

#include "game.h"
#include "screen_kit.h"

namespace luna {

// What plays for a pet's move, and where in it the pet holds things: frame by frame where the clip
// was measured (held, art/pet/waymond_anchors.py), else the mouth as a share of the drawn clip's
// width and height (of 100), for a clip facing right or facing us.
struct PetClip {
  kit::Art art;
  uint16_t speedPct;  // 100 = as drawn
  bool sideOn;        // side on: mirrored to face the other way
  uint8_t mouthX, mouthY;
  const uint8_t (*held)[2] = nullptr;  // {x, y} a frame in the clip's own pixels; 255 = nothing held
  uint8_t heldFrames = 0;
  bool drawnFacingLeft = false;  // a side-on clip faces right as drawn, unless this
};
const PetClip& petClip(Pet pet, PetMove move);

}  // namespace luna
