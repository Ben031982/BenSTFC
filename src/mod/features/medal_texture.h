#pragma once

// The medals' badges (medals.h) as pictures in the game's UI; medals.cc keeps the textures.

#include "features/medals.h"

#include <unity/ui.h>

// Puts a badge on `node`, filling it. False when the game cannot show one.
bool AddMedalPicture(unity::Transform* node, medals::Icon icon, int32_t level, bool star);
