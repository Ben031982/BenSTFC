#pragma once

// The player's officers, ships, research and bonuses as the battle advisor needs them, from what the server sends the
// game anyway.

#include "features/battle_crew.h"

#include <cstdint>

// Every officer the game knows with the player's rank, and the player's ships with their weapons; null while they are
// not all read. The first call starts looking up their names, which takes about a second. `version` changes with the
// officers, the ships, the research, the bonuses, the tech and what the player has of what ranks and research cost.
const battle_crew::Player* PlayerRoster(int32_t& version);
