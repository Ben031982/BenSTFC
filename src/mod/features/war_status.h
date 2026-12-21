#pragma once

// The NGO War Edition's "Aktueller Stand": beside the card of an enemy alliance's station, while the war mode is on,
// what the war mode knows of that player: the fights with them (from the war balance, either way), the loot taken
// from them, and their station (from the raid list's scan). Nothing when it knows neither fights nor a scan. The
// logic without the game, so it can be tested; war_card.cc shows it.

#include "features/raid_list.h"
#include "features/war_balance.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace war_status
{
struct Status {
  std::string fights;
  std::string loot;
  std::string station;
};

// "20.12." in local time.
inline std::string LocalDay(int64_t at)
{
  const auto time = static_cast<std::time_t>(at);
  std::tm    local{};
#ifdef _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  char text[16]{};
  std::strftime(text, sizeof(text), "%d.%m.", &local);
  return text;
}

// The three lines for the player with this user id; none when there were no fights with them and no scan.
inline std::optional<Status> Of(const war_balance::State& balance, const raid_list::Entry* scan, std::string_view user,
                                int64_t now)
{
  int32_t fights = 0, won = 0;
  int64_t last   = 0;
  std::array<std::pair<int64_t, const char*>, 3> loot{{{0, "Parstahl"}, {0, "Tritanium"}, {0, "Dilithium"}}};
  for (const auto& fight : balance.fights) {
    if (user.empty() || fight.user != user)
      continue;
    ++fights;
    won += fight.won ? 1 : 0;
    last = std::max(last, fight.time);
    if (!fight.won)
      continue;
    for (const auto& [resource, amount] : fight.loot) {
      if (resource == raid_list::kParsteel)
        loot[0].first += amount;
      else if (resource == raid_list::kTritanium)
        loot[1].first += amount;
      else if (resource == raid_list::kDilithium)
        loot[2].first += amount;
    }
  }
  if (fights == 0 && !scan)
    return std::nullopt;
  Status status;
  status.fights = fights == 0 ? std::string("noch keine")
                              : std::to_string(fights) + " · " + std::to_string(won) + " gewonnen · "
                                    + std::to_string(fights - won) + " verloren · zuletzt " + LocalDay(last);
  std::ranges::stable_sort(loot, [](const auto& a, const auto& b) { return a.first > b.first; });
  for (size_t index = 0; index < 2; ++index)
    if (loot[index].first > 0)
      status.loot += (status.loot.empty() ? "" : " · ") + raid_list::Amount(loot[index].first) + " "
                     + loot[index].second;
  if (status.loot.empty())
    status.loot = "noch keine";
  if (!scan)
    status.station = "noch nicht gescannt";
  else
    status.station = (scan->system.empty() ? std::string("System unbekannt") : scan->system) + " · gescannt vor "
                     + raid_list::Span(now - scan->scanned);
  return status;
}
} // namespace war_status
