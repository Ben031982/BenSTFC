#pragma once

// The NGO War Edition's enemy ships in a system: entering a system, the game receives its fleet list (the server's
// DeployedFleets), every fleet there with its owner's user id, its system and whether it is mining. The war mode keeps
// the players' fleets by fleet id; a fleet seen again elsewhere moves, and a list for a system holds all of that
// system's fleets, so it replaces what was known there. war_enemies.cc counts the fleets of the enemy alliances in the
// system the view shows, mining ones left out, and shows the count in a strip under the system's name. The logic
// without the game, so it can be tested.

#include "features/war_systems.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace war_fleets
{
// A fleet unseen for this long is no longer counted.
inline constexpr int64_t kKeepSeconds = 30 * 60;
// The strip stays this long after the last enemy ship left the system view.
inline constexpr int64_t kGraceSeconds = 60;
inline constexpr size_t  kMaxFleets   = 3000;

// DeployedFleet: the owner's user id (1), state (2), node address (5, the system in 2), kind (6, 1 for a player's
// fleet) and the mining flag (42); state 5 is mining too.
inline constexpr uint32_t kOwnerField   = 1;
inline constexpr uint32_t kStateField   = 2;
inline constexpr uint32_t kAddressField = 5;
inline constexpr uint32_t kKindField    = 6;
inline constexpr uint32_t kMiningField  = 42;
inline constexpr uint64_t kPlayerKind   = 1;
inline constexpr uint64_t kMiningState  = 5;

struct Fleet {
  uint64_t    id = 0;
  std::string user;
  uint64_t    system = 0;
  bool        mining = false;
  int64_t     seen   = 0;
};

// The players' fleets of a fleet list: field 1 per fleet, its id (1) and the fleet (2). Fleets of the game's own
// (hostiles, marauders) are left out.
inline std::vector<Fleet> DecodeFleets(std::span<const uint8_t> data, int64_t now)
{
  std::vector<Fleet> fleets;
  for (const auto& entry : war_systems::RawFields(data)) {
    if (entry.number != 1 || entry.wire != 2)
      continue;
    Fleet    fleet;
    uint64_t kind = 0;
    for (const auto& field : war_systems::RawFields(entry.bytes)) {
      if (field.number == 1 && field.wire == 0)
        fleet.id = field.value;
      if (field.number != 2 || field.wire != 2)
        continue;
      for (const auto& part : war_systems::RawFields(field.bytes)) {
        if (part.number == kOwnerField && part.wire == 2)
          fleet.user.assign(reinterpret_cast<const char*>(part.bytes.data()), part.bytes.size());
        else if (part.number == kStateField && part.wire == 0)
          fleet.mining = fleet.mining || part.value == kMiningState;
        else if (part.number == kKindField && part.wire == 0)
          kind = part.value;
        else if (part.number == kMiningField && part.wire == 0)
          fleet.mining = fleet.mining || part.value != 0;
        else if (part.number == kAddressField && part.wire == 2)
          for (const auto& address : war_systems::RawFields(part.bytes))
            if (address.number == 2 && address.wire == 0)
              fleet.system = address.value;
      }
    }
    if (fleet.id != 0 && kind == kPlayerKind && !fleet.user.empty() && fleet.system != 0) {
      fleet.seen = now;
      fleets.push_back(std::move(fleet));
    }
  }
  return fleets;
}

// Where a player's ship was seen last: kept for the session, for the players looked for.
struct Sighting {
  uint64_t system = 0;
  int64_t  seen   = 0;
};

struct State {
  std::map<uint64_t, Fleet>       fleets;
  std::map<std::string, Sighting> last; // by user id
};

// A fleet list: its systems' fleets known before go, its fleets come in (moved when they were elsewhere).
inline void Apply(State& state, const std::vector<Fleet>& list)
{
  std::set<uint64_t> systems;
  for (const auto& fleet : list)
    systems.insert(fleet.system);
  std::erase_if(state.fleets, [&](const auto& entry) { return systems.contains(entry.second.system); });
  for (const auto& fleet : list) {
    if (state.fleets.size() < kMaxFleets || state.fleets.contains(fleet.id))
      state.fleets[fleet.id] = fleet;
    if (state.last.size() < kMaxFleets || state.last.contains(fleet.user))
      state.last[fleet.user] = {fleet.system, fleet.seen};
  }
}

// The fleets the system view shows now (`live`, all in `system`): they replace what was known there.
inline void Live(State& state, uint64_t system, const std::vector<Fleet>& live)
{
  std::erase_if(state.fleets, [&](const auto& entry) { return entry.second.system == system; });
  for (const auto& fleet : live) {
    if (state.fleets.size() < kMaxFleets || state.fleets.contains(fleet.id))
      state.fleets[fleet.id] = fleet;
    if (state.last.size() < kMaxFleets || state.last.contains(fleet.user))
      state.last[fleet.user] = {fleet.system, fleet.seen};
  }
}

// "zuletzt gesehen vor 40 s": the strip's second line once the enemy ships left.
inline std::string GoneText(int64_t since, int64_t now)
{ return std::format("zuletzt gesehen vor {} s", std::max<int64_t>(0, now - since)); }

// Drops fleets unseen for `kKeepSeconds`; true when one went.
inline bool Expire(State& state, int64_t now)
{
  return std::erase_if(state.fleets, [&](const auto& entry) { return now - entry.second.seen > kKeepSeconds; }) > 0;
}

// The enemy ships in a system: by alliance tag, and when the newest of them was seen.
struct Count {
  std::map<std::string, int32_t> tags;
  int64_t                        seen = 0;
};

// The fleets in `system` that are not mining and whose owner `enemy(user)` names an enemy alliance's tag of.
template <typename Enemy> Count CountIn(const State& state, uint64_t system, const Enemy& enemy)
{
  Count count;
  for (const auto& [id, fleet] : state.fleets) {
    if (fleet.system != system || fleet.mining)
      continue;
    if (const std::optional<std::string> tag = enemy(fleet.user)) {
      ++count.tags[*tag];
      count.seen = std::max(count.seen, fleet.seen);
    }
  }
  return count;
}

// "2 MAD-Schiffe" for one alliance; for more, the two with the most ships first and the other alliances' ships
// together, short enough for the strip: "2 KLG · 1 MAD · +3 weitere".
inline std::string ShipsText(const Count& count)
{
  std::vector<std::pair<std::string, int32_t>> tags(count.tags.begin(), count.tags.end());
  std::ranges::stable_sort(tags, [](const auto& a, const auto& b) { return a.second > b.second; });
  if (tags.size() == 1)
    return std::format("{} {}-{}", tags[0].second, tags[0].first, tags[0].second == 1 ? "Schiff" : "Schiffe");
  std::string text;
  int32_t     rest = 0;
  for (size_t at = 0; at < tags.size(); ++at)
    if (at < 2)
      text += std::format("{}{} {}", text.empty() ? "" : " · ", tags[at].second, tags[at].first);
    else
      rest += tags[at].second;
  if (rest > 0)
    text += std::format(" · +{} weitere", rest);
  return text;
}

// A player looked for who is in the system: their ships there, whether their station is, and when seen newest.
struct Watched {
  std::string name;
  int32_t     ships   = 0;
  bool        station = false;
  int64_t     seen    = 0;
};

// "Lumi (Schiff) · Anna (2 Schiffe, Station) · +1 weitere": at most two players.
inline std::string WatchedText(const std::vector<Watched>& found)
{
  std::string text;
  for (size_t at = 0; at < found.size() && at < 2; ++at) {
    const auto& player = found[at];
    std::string what;
    if (player.ships > 0)
      what = player.ships == 1 ? "Schiff" : std::format("{} Schiffe", player.ships);
    if (player.station)
      what += what.empty() ? "Station" : ", Station";
    text += std::format("{}{} ({})", text.empty() ? "" : " · ", player.name, what);
  }
  if (found.size() > 2)
    text += std::format(" · +{} weitere", found.size() - 2);
  return text;
}

// How old the count is: "gerade eben", "vor 3 Min", "vor 2 Std".
inline std::string AgeText(int64_t seen, int64_t now)
{
  const auto age = std::max<int64_t>(0, now - seen);
  if (age < 60)
    return "gerade eben";
  if (age < 3600)
    return std::format("vor {} Min", age / 60);
  return std::format("vor {} Std", age / 3600);
}
} // namespace war_fleets
