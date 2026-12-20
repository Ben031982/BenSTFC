#pragma once

// The NGO War Edition's stations per system: every player station scanned while the war mode is on, kept per system
// for 7 days in community_patch_war_systems.toml, on this PC only. The galaxy map's badges show how many stations of
// the enemy alliances each system holds ("⚔ 3 MAD"), faded after 24 hours. A player's station is in one system: a
// newer sighting elsewhere moves it. The logic without the game, so it can be tested; war_mode.cc keeps the list and
// war_galaxy.cc draws the badges.

#include <toml++/toml.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace war_systems
{
inline constexpr int64_t kKeepSeconds  = 7 * 86400;
inline constexpr int64_t kFreshSeconds = 86400;
inline constexpr size_t  kMaxStations  = 1000;

struct Station {
  std::string system;
  std::string user;
  std::string name;
  std::string tag;
  int64_t     seen = 0;
};

struct State {
  std::vector<Station> stations;
};

inline char SystemLower(char c)
{ return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

inline bool SameSystem(std::string_view a, std::string_view b)
{
  return a.size() == b.size()
         && std::ranges::equal(a, b, [](char x, char y) { return SystemLower(x) == SystemLower(y); });
}

// A station seen in a system now; the player's older sighting goes, wherever it was. False without a system or user.
inline bool See(State& state, Station station)
{
  if (station.system.empty() || station.user.empty())
    return false;
  std::erase_if(state.stations, [&](const Station& old) { return old.user == station.user; });
  state.stations.push_back(std::move(station));
  if (state.stations.size() > kMaxStations) {
    std::ranges::stable_sort(state.stations, [](const Station& a, const Station& b) { return a.seen < b.seen; });
    state.stations.erase(state.stations.begin(),
                         state.stations.begin() + static_cast<std::ptrdiff_t>(state.stations.size() - kMaxStations));
  }
  return true;
}

// A sighting from elsewhere (the raid list's scans), kept unless the player was seen as late or later.
inline bool Merge(State& state, Station station)
{
  const auto known = std::ranges::find(state.stations, station.user, &Station::user);
  if (known != state.stations.end() && known->seen >= station.seen)
    return false;
  return See(state, std::move(station));
}

// Sightings older than 7 days go; true when some went.
inline bool Expire(State& state, int64_t now)
{
  return std::erase_if(state.stations, [&](const Station& station) { return now - station.seen > kKeepSeconds; })
         > 0;
}

// What a system's badge shows: the enemy stations by alliance, the most first, and when the newest was seen.
struct Badge {
  std::vector<std::pair<std::string, int32_t>> tags;
  int32_t                                      total  = 0;
  int64_t                                      newest = 0;

  bool Fresh(int64_t now) const
  { return now - newest <= kFreshSeconds; }
};

// The badges of all systems with enemy stations, by system name; `enemy` says whether a tag is an enemy's.
template <typename Enemy> std::vector<std::pair<std::string, Badge>> Badges(const State& state, const Enemy& enemy)
{
  std::vector<std::pair<std::string, Badge>> badges;
  for (const auto& station : state.stations) {
    if (station.tag.empty() || !enemy(station.tag))
      continue;
    auto found = std::ranges::find_if(badges,
                                      [&](const auto& entry) { return SameSystem(entry.first, station.system); });
    if (found == badges.end()) {
      badges.push_back({station.system, {}});
      found = badges.end() - 1;
    }
    auto& badge = found->second;
    ++badge.total;
    badge.newest = std::max(badge.newest, station.seen);
    auto tag     = std::ranges::find(badge.tags, station.tag, &std::pair<std::string, int32_t>::first);
    if (tag == badge.tags.end())
      badge.tags.push_back({station.tag, 1});
    else
      ++tag->second;
  }
  for (auto& [system, badge] : badges)
    std::ranges::stable_sort(badge.tags, [](const auto& a, const auto& b) { return a.second > b.second; });
  return badges;
}

// "3 MAD", "4 MAD · 1 SONS"; with " · vor 2 Tg" or " · vor 5 Std" once older than 24 hours.
inline std::string BadgeText(const Badge& badge, int64_t now)
{
  std::string text;
  for (const auto& [tag, count] : badge.tags)
    text += std::format("{}{} {}", text.empty() ? "" : " · ", count, tag);
  if (!badge.Fresh(now)) {
    const auto age = now - badge.newest;
    text += age >= 2 * 86400 ? std::format(" · vor {} Tg", age / 86400) : std::format(" · vor {} Std", age / 3600);
  }
  return text;
}

inline toml::table ToToml(const State& state)
{
  toml::array stations;
  for (const auto& station : state.stations)
    stations.push_back(toml::table{{"system", station.system},
                                   {"user", station.user},
                                   {"name", station.name},
                                   {"tag", station.tag},
                                   {"seen", station.seen}});
  return toml::table{{"station", std::move(stations)}};
}

inline State FromToml(const toml::table& table)
{
  State state;
  if (const auto* stations = table["station"].as_array())
    for (const auto& node : *stations) {
      const auto* entry = node.as_table();
      if (!entry)
        continue;
      const auto& t = *entry;
      Station     station;
      station.system = t["system"].value_or(std::string());
      station.user   = t["user"].value_or(std::string());
      station.name   = t["name"].value_or(std::string());
      station.tag    = t["tag"].value_or(std::string());
      station.seen   = t["seen"].value_or(int64_t{0});
      See(state, std::move(station));
    }
  return state;
}
} // namespace war_systems
