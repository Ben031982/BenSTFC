#pragma once

// The NGO War Edition's stations per system: every player station scanned while the war mode is on, kept per system
// for 7 days in community_patch_war_systems.toml, on this PC only. The galaxy map's badges show how many stations of
// the enemy alliances each system holds ("⚔ 3 MAD"), faded after 24 hours. A player's station is in one system: a
// newer sighting elsewhere moves it. The logic without the game, so it can be tested; war_mode.cc keeps the list and
// war_galaxy.cc draws the badges.
// Besides scans, the server's player lists (PlayerContainer) count: entering a system, the game receives every
// station node there with the players whose station it holds, and their profiles a moment later. A list goes to the
// system the HUD names a few seconds after it came (the lists come while the view changes), or to the system its
// node was found in before.
// The galaxy map's banners hang over a system's star wherever the view is: where each star lies on the map (the
// game's plane y=0) is learnt from the game's star widgets and kept in the same file, without expiry.

#include <toml++/toml.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace war_systems
{
inline constexpr int64_t kKeepSeconds  = 7 * 86400;
inline constexpr int64_t kFreshSeconds = 86400;
inline constexpr size_t  kMaxStations  = 1000;
inline constexpr size_t  kMaxPlaces    = 3000;
inline constexpr float   kPlaceMoved   = 1.0F;

struct Station {
  std::string system;
  std::string user;
  std::string name;
  std::string tag;
  int64_t     seen = 0;
};

// Where a system's star lies on the galaxy map: the game's world plane y=0.
struct Place {
  std::string system;
  float       x = 0;
  float       z = 0;
};

struct State {
  std::vector<Station> stations;
  std::vector<Place>   places;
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

inline const Place* FindPlace(const State& state, std::string_view system)
{
  const auto found = std::ranges::find_if(state.places, [&](const Place& place) {
    return SameSystem(place.system, system);
  });
  return found == state.places.end() ? nullptr : &*found;
}

// A system's star seen at x, z; true when it is new or lies more than a unit from where it was.
inline bool SetPlace(State& state, Place place)
{
  if (place.system.empty())
    return false;
  const auto found = std::ranges::find_if(state.places, [&](const Place& old) {
    return SameSystem(old.system, place.system);
  });
  if (found != state.places.end()) {
    if (std::abs(found->x - place.x) <= kPlaceMoved && std::abs(found->z - place.z) <= kPlaceMoved)
      return false;
    *found = std::move(place);
    return true;
  }
  if (state.places.size() >= kMaxPlaces)
    state.places.erase(state.places.begin());
  state.places.push_back(std::move(place));
  return true;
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

// The banner's count: the strongest enemy alliance only ("82 MAD"), with the age once older than 24 hours.
inline std::string BannerText(const Badge& badge, int64_t now)
{
  if (badge.tags.empty())
    return {};
  auto text = std::format("{} {}", badge.tags.front().second, badge.tags.front().first);
  if (!badge.Fresh(now)) {
    const auto age = now - badge.newest;
    text += age >= 2 * 86400 ? std::format(" · vor {} Tg", age / 86400) : std::format(" · vor {} Std", age / 3600);
  }
  return text;
}

// The base list for Discord: a row per system with enemy stations, the most first, at most `kMaxBaseRows`; and how
// many systems and stations there are in all.
inline constexpr size_t kMaxBaseRows = 25;

struct BaseRow {
  std::string system;
  int32_t     total = 0;
  std::string tags;  // "12 MAD · 3 KLG"
  std::string age;   // "vor 2 Tg" once older than 24 hours, else empty
};

struct BaseList {
  std::vector<BaseRow> rows;
  size_t               systems  = 0;
  int32_t              stations = 0;
};

template <typename Enemy> BaseList Bases(const State& state, const Enemy& enemy, int64_t now)
{
  auto badges = Badges(state, enemy);
  std::ranges::stable_sort(badges, [](const auto& a, const auto& b) {
    return a.second.total != b.second.total ? a.second.total > b.second.total : a.first < b.first;
  });
  BaseList list;
  list.systems = badges.size();
  for (const auto& [system, badge] : badges) {
    list.stations += badge.total;
    if (list.rows.size() >= kMaxBaseRows)
      continue;
    BaseRow row{system, badge.total, {}, {}};
    for (const auto& [tag, count] : badge.tags)
      row.tags += std::format("{}{} {}", row.tags.empty() ? "" : " · ", count, tag);
    if (!badge.Fresh(now)) {
      const auto age = now - badge.newest;
      row.age = age >= 2 * 86400 ? std::format("vor {} Tg", age / 86400) : std::format("vor {} Std", age / 3600);
    }
    list.rows.push_back(std::move(row));
  }
  return list;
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
  toml::array places;
  for (const auto& place : state.places)
    places.push_back(toml::table{{"system", place.system},
                                 {"x", static_cast<double>(place.x)},
                                 {"z", static_cast<double>(place.z)}});
  return toml::table{{"station", std::move(stations)}, {"place", std::move(places)}};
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
  if (const auto* places = table["place"].as_array())
    for (const auto& node : *places) {
      const auto* entry = node.as_table();
      if (!entry)
        continue;
      const auto& t = *entry;
      SetPlace(state, {t["system"].value_or(std::string()), static_cast<float>(t["x"].value_or(0.0)),
                       static_cast<float>(t["z"].value_or(0.0))});
    }
  return state;
}
// --- The server's player lists ---

inline bool ReadVarint(std::span<const uint8_t> data, size_t& at, uint64_t& value)
{
  value = 0;
  for (int shift = 0; shift < 64 && at < data.size(); shift += 7) {
    const auto byte = data[at++];
    value |= static_cast<uint64_t>(byte & 0x7F) << shift;
    if (!(byte & 0x80))
      return true;
  }
  return false;
}

// A message's top-level fields: numbers (wire type 0) and byte strings (wire type 2); stops at what it cannot read.
struct RawField {
  uint32_t                 number = 0;
  uint32_t                 wire   = 0;
  uint64_t                 value  = 0;
  std::span<const uint8_t> bytes;
};

inline std::vector<RawField> RawFields(std::span<const uint8_t> data)
{
  std::vector<RawField> fields;
  size_t                at = 0;
  while (at < data.size()) {
    uint64_t tag = 0;
    if (!ReadVarint(data, at, tag))
      break;
    RawField field{static_cast<uint32_t>(tag >> 3), static_cast<uint32_t>(tag & 7), 0, {}};
    if (field.wire == 0) {
      if (!ReadVarint(data, at, field.value))
        break;
    } else if (field.wire == 2) {
      uint64_t size = 0;
      if (!ReadVarint(data, at, size) || size > data.size() - at)
        break;
      field.bytes = data.subspan(at, static_cast<size_t>(size));
      at += static_cast<size_t>(size);
    } else if (field.wire == 1 && data.size() - at >= 8) {
      at += 8;
    } else if (field.wire == 5 && data.size() - at >= 4) {
      at += 4;
    } else {
      break;
    }
    fields.push_back(field);
  }
  return fields;
}

// One station node of a player list: its id and the players whose station it holds ("None" places left out).
struct Node {
  uint64_t                 id = 0;
  std::vector<std::string> users;
};

// The nodes of a PlayerContainer message: field 1 per node, with its id (1) and players (2, a user id in field 1).
inline std::vector<Node> ContainerNodes(std::span<const uint8_t> data)
{
  std::vector<Node> nodes;
  for (const auto& entry : RawFields(data)) {
    if (entry.number != 1 || entry.wire != 2)
      continue;
    Node node;
    for (const auto& field : RawFields(entry.bytes)) {
      if (field.number == 1 && field.wire == 0)
        node.id = field.value;
      if (field.number == 2 && field.wire == 2)
        for (const auto& part : RawFields(field.bytes))
          if (part.number == 1 && part.wire == 2) {
            std::string user(reinterpret_cast<const char*>(part.bytes.data()), part.bytes.size());
            if (!user.empty() && user != "None")
              node.users.push_back(std::move(user));
          }
    }
    if (node.id != 0 && !node.users.empty())
      nodes.push_back(std::move(node));
  }
  return nodes;
}

inline constexpr int64_t kSettleSeconds = 3;
inline constexpr int64_t kGiveUpSeconds = 20;

// Player lists waiting for their system and their players' profiles.
struct Arrival {
  std::vector<Node> nodes;
  int64_t           at = 0;
  std::string       system;
};

struct Lists {
  std::vector<Arrival>            waiting;
  std::map<uint64_t, std::string> nodes; // the system each node was found in
};

// The lists whose system is known and whose players have profiles (or that waited long enough), as stations seen
// now. A list takes the system its nodes were found in before, else the one the HUD names `kSettleSeconds` after it
// came; without one in `kGiveUpSeconds` it goes. `who(user)` gives a player's name and tag once the profile is there.
template <typename Who>
std::vector<Station> Settle(Lists& lists, std::string_view hud, int64_t now, const Who& who)
{
  std::vector<Station> seen;
  std::erase_if(lists.waiting, [&](Arrival& arrival) {
    if (arrival.system.empty()) {
      for (const auto& node : arrival.nodes)
        if (const auto known = lists.nodes.find(node.id); known != lists.nodes.end()) {
          arrival.system = known->second;
          break;
        }
      if (arrival.system.empty() && now - arrival.at >= kSettleSeconds && !hud.empty())
        arrival.system = std::string(hud);
    }
    const bool late = now - arrival.at >= kGiveUpSeconds;
    if (arrival.system.empty())
      return late;
    std::vector<Station> stations;
    bool                 complete = true;
    for (const auto& node : arrival.nodes)
      for (const auto& user : node.users) {
        Station station{arrival.system, user, {}, {}, now};
        if (const std::optional<std::pair<std::string, std::string>> profile = who(user)) {
          station.name = profile->first;
          station.tag  = profile->second;
        } else {
          complete = false;
        }
        stations.push_back(std::move(station));
      }
    if (!complete && !late)
      return false;
    for (const auto& node : arrival.nodes)
      lists.nodes.emplace(node.id, arrival.system);
    std::ranges::move(stations, std::back_inserter(seen));
    return true;
  });
  return seen;
}
} // namespace war_systems
