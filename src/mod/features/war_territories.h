#pragma once

// The NGO War Edition's enemy defenses: the territories of the enemy alliances and their weekly takeover windows, as
// the game receives them at start (TerritoriesStaticData: tier and plan; TerritoryAllOwners and TerritoryOwner: the
// owning alliance). The HUD shows the next window of an enemy territory under the own defense panel. Read test of
// 21.12.: the plan's weekday counts from Sunday (0), its hour is UTC and its duration is in minutes; the next window
// worked out from it matched the game's "Allianzgebiet" screen to the minute. The logic without the game, so it can be
// tested; war_mode.cc reads the server data.

#include "features/defense_schedule.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace war_territories
{
struct Window {
  int32_t weekday = 0; // 0 = Sunday
  int32_t hour    = 0; // UTC
  int32_t minutes = 0;
};

struct Territory {
  int32_t             tier = 0;
  std::vector<Window> windows;
};

// The start of the window that has not ended by `now` (the running one, else the next), in Unix seconds; 0 for an
// impossible plan.
inline int64_t NextStart(const Window& window, int64_t now)
{
  if (window.weekday < 0 || window.weekday > 6 || window.hour < 0 || window.hour > 23 || window.minutes <= 0)
    return 0;
  const int64_t today = now / 86400;
  for (int64_t day = today - 1; day <= today + 7; ++day) {
    const int64_t start = day * 86400 + int64_t{window.hour} * 3600;
    // 1 January 1970 was a Thursday (4).
    if ((day + 4) % 7 == window.weekday && start + int64_t{window.minutes} * 60 > now)
      return start;
  }
  return 0;
}

struct Next {
  int64_t territory = 0;
  int64_t alliance  = 0;
  int32_t tier      = 0;
  int64_t start     = 0;
  int64_t end       = 0;
};

// The territory of an enemy alliance whose window comes first (a running one first of all); `enemy` says whether an
// alliance id is an enemy's.
template <typename Enemy>
std::optional<Next> NextEnemy(const std::map<int64_t, Territory>& territories, const std::map<int64_t, int64_t>& owners,
                              const Enemy& enemy, int64_t now)
{
  std::optional<Next> next;
  for (const auto& [id, owner] : owners) {
    const auto territory = territories.find(id);
    if (owner == 0 || territory == territories.end() || !enemy(owner))
      continue;
    for (const auto& window : territory->second.windows) {
      const auto start = NextStart(window, now);
      if (start != 0 && (!next || start < next->start))
        next = Next{id, owner, territory->second.tier, start, start + int64_t{window.minutes} * 60};
    }
  }
  return next;
}

// The panel's two lines: "Gegner [MAD]: Abilakk (Stufe 2)" and "Di 12:00 Uhr, in 1 T 3 Std", or while it runs
// "läuft gerade, noch 23 Min". The territory's id stands in for an unknown name.
inline std::string PanelText(const Next& next, const std::string& tag, const std::string& name, int64_t now)
{
  std::string text = "Gegner [" + tag + "]: " + (name.empty() ? std::to_string(next.territory) : name);
  if (next.tier > 0)
    text += " (Stufe " + std::to_string(next.tier) + ")";
  text += "\n";
  if (next.start <= now)
    text += "läuft gerade, noch " + std::to_string(std::max<int64_t>(1, (next.end - now + 59) / 60)) + " Min";
  else
    text += defense_schedule::Day(static_cast<std::time_t>(next.start)).substr(0, 2) + " "
            + defense_schedule::Clock(static_cast<std::time_t>(next.start)) + ", "
            + defense_schedule::Countdown(next.start - now);
  return text;
}
} // namespace war_territories
