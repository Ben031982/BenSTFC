#pragma once

// The NGO War Edition's war balance: every fight against the war mode's enemy alliances since the war began (the
// start of the game day on which the war mode was first switched on or "Neuer Krieg" was clicked), kept in
// community_patch_war_balance.toml on this PC only. The statistics' "Krieg" tab shows it. A fight comes from the
// game's battle headers; what it moved comes from its battle report when the game loaded that one, else, for our
// station attacks, from the raided resources that came into the station at the next docking ("aus Fracht"). The
// logic without the game, so it can be tested; war_mode.cc reads the battles and the statistics panel shows them.

#include <toml++/toml.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace war_balance
{
// The fights kept; the oldest go first.
inline constexpr size_t kMaxFights = 2000;
// Parsteel, by the game's resource id: the balance tiles and the alliance rows count it.
inline constexpr int64_t kParsteel = 2325683920;

// A station attack either way; a fight between ships; a fight between ships in which cargo changed hands, which is
// what a raid on a mining ship is.
enum class Kind : int32_t {
  kStation = 0,
  kPvp     = 1,
  kMining  = 2,
};
inline constexpr size_t kKinds = 3;

struct Fight {
  int64_t     id   = 0;
  int64_t     time = 0;
  Kind        kind = Kind::kPvp;
  // We attacked: our fleet started it, or it was their station.
  bool        ours = false;
  bool        won  = false;
  std::string user;
  std::string name;
  std::string tag;
  // The battle report was read; without it, nothing is known of what it moved, unless the cargo told.
  bool        report = false;
  // The loot is the fight's share of what came in at the next docking, not the report's.
  bool        cargo = false;
  // What it moved by resource id: to us when we won, from us when we lost.
  std::map<int64_t, int64_t> loot;
  std::map<int64_t, int64_t> lost;
};

struct State {
  int64_t            started = 0;
  // When raided resources last came into the station: a docking's cargo comes from the raids after it.
  int64_t            docked = 0;
  std::vector<Fight> fights;

  Fight* Find(int64_t id)
  {
    for (auto& fight : fights)
      if (fight.id == id)
        return &fight;
    return nullptr;
  }
  const Fight* Find(int64_t id) const
  { return const_cast<State*>(this)->Find(id); }
};

// The report's moved resources to the fight: the winner took them. A fight between ships that moved some was a raid
// on cargo. False when it adds nothing new.
inline bool Report(Fight& fight, const std::map<int64_t, int64_t>& moved)
{
  if (fight.report)
    return false;
  fight.report = true;
  // The report is exact: it replaces what the cargo told.
  if (fight.cargo) {
    fight.loot.clear();
    fight.cargo = false;
  }
  for (const auto& [resource, amount] : moved)
    if (amount > 0)
      (fight.won ? fight.loot : fight.lost)[resource] += amount;
  if (fight.kind == Kind::kPvp && std::ranges::any_of(moved, [](const auto& entry) { return entry.second > 0; }))
    fight.kind = Kind::kMining;
  return true;
}

// A fight not kept yet, after the war began; the oldest go when there are too many. False when it is not added.
inline bool Add(State& state, Fight fight)
{
  if (fight.id == 0 || state.Find(fight.id) || (state.started > 0 && fight.time < state.started))
    return false;
  state.fights.push_back(std::move(fight));
  std::ranges::stable_sort(state.fights, [](const Fight& a, const Fight& b) { return a.time < b.time; });
  if (state.fights.size() > kMaxFights)
    state.fights.erase(state.fights.begin(),
                       state.fights.begin() + static_cast<std::ptrdiff_t>(state.fights.size() - kMaxFights));
  return true;
}

// Raided resources came into the station at `at`, after the raid `battle`: they go in equal shares to our won station
// attacks on enemies since the last docking that have neither a report nor cargo yet. False when `battle` is none of
// them (a raid on someone else); the docking counts either way.
inline bool Cargo(State& state, int64_t battle, const std::map<int64_t, int64_t>& gains, int64_t at)
{
  const auto          since = state.docked;
  std::vector<Fight*> raids;
  for (auto& fight : state.fights)
    if (fight.kind == Kind::kStation && fight.ours && fight.won && !fight.report && !fight.cargo
        && fight.time > since && fight.time <= at)
      raids.push_back(&fight);
  state.docked = std::max(state.docked, at);
  if (std::ranges::none_of(raids, [&](const Fight* fight) { return fight->id == battle; }))
    return false;
  const auto count = static_cast<int64_t>(raids.size());
  for (size_t i = 0; i < raids.size(); ++i) {
    auto& fight = *raids[i];
    fight.cargo = true;
    for (const auto& [resource, amount] : gains)
      if (amount > 0)
        // The first share takes what does not divide evenly.
        fight.loot[resource] += amount / count + (i == 0 ? amount % count : 0);
  }
  return true;
}

// The Unix time the game day of `now` began: `local` is `now` as a local date and time counted like Unix seconds,
// and the day begins at `reset_hour`.
inline int64_t DayStart(int64_t now, int64_t local, int32_t reset_hour)
{
  const int64_t shifted = local - static_cast<int64_t>(reset_hour) * 3600;
  const int64_t day     = (shifted >= 0 ? shifted : shifted - 86399) / 86400;
  return now - (local - (day * 86400 + static_cast<int64_t>(reset_hour) * 3600));
}

// A new war from `start` (the game day's start): the fights go.
inline void NewWar(State& state, int64_t start)
{
  state.started = start;
  state.docked  = 0;
  state.fights.clear();
}

struct WinLoss {
  int32_t won  = 0;
  int32_t lost = 0;
};

// One enemy alliance's fights.
struct Side {
  std::string                 tag;
  int32_t                     fights = 0;
  int64_t                     last   = 0;
  std::array<WinLoss, kKinds> kinds{};
  int64_t                     loot = 0;
  int64_t                     lost = 0;
};

struct Summary {
  int32_t fights = 0;
  int32_t won    = 0;
  int32_t lost   = 0;
  // Station attacks by us and on us.
  int32_t station_ours   = 0;
  int32_t station_theirs = 0;
  // Our station attacks that brought parsteel; the fights in which we lost some.
  int32_t looted_stations = 0;
  int32_t robbed          = 0;
  // Fights between ships, raids on cargo included.
  WinLoss ships;
  int32_t reports = 0;
  std::map<int64_t, int64_t> loot;
  std::map<int64_t, int64_t> lost_resources;
  // The alliances by fights, most first.
  std::vector<Side>         sides;
  // The newest fights first.
  std::vector<const Fight*> recent;
};

inline int64_t Parsteel(const std::map<int64_t, int64_t>& resources)
{
  const auto found = resources.find(kParsteel);
  return found != resources.end() ? found->second : 0;
}

inline Summary Summarize(const State& state, size_t recent)
{
  Summary summary;
  for (const auto& fight : state.fights) {
    ++summary.fights;
    ++(fight.won ? summary.won : summary.lost);
    if (fight.kind == Kind::kStation)
      ++(fight.ours ? summary.station_ours : summary.station_theirs);
    else
      ++(fight.won ? summary.ships.won : summary.ships.lost);
    if (fight.kind == Kind::kStation && fight.ours && Parsteel(fight.loot) > 0)
      ++summary.looted_stations;
    if (!fight.lost.empty())
      ++summary.robbed;
    if (fight.report)
      ++summary.reports;
    for (const auto& [resource, amount] : fight.loot)
      summary.loot[resource] += amount;
    for (const auto& [resource, amount] : fight.lost)
      summary.lost_resources[resource] += amount;

    auto side = std::ranges::find(summary.sides, fight.tag, &Side::tag);
    if (side == summary.sides.end()) {
      summary.sides.push_back({});
      side      = summary.sides.end() - 1;
      side->tag = fight.tag;
    }
    ++side->fights;
    side->last  = std::max(side->last, fight.time);
    auto& kind  = side->kinds[static_cast<size_t>(fight.kind)];
    ++(fight.won ? kind.won : kind.lost);
    side->loot += Parsteel(fight.loot);
    side->lost += Parsteel(fight.lost);
  }
  std::ranges::stable_sort(summary.sides, [](const Side& a, const Side& b) { return a.fights > b.fights; });
  for (auto fight = state.fights.rbegin(); fight != state.fights.rend() && summary.recent.size() < recent; ++fight)
    summary.recent.push_back(&*fight);
  return summary;
}

// The resources of loot and losses together, the most moved first.
inline std::vector<int64_t> ResourceOrder(const Summary& summary)
{
  std::map<int64_t, int64_t> total;
  for (const auto& [resource, amount] : summary.loot)
    total[resource] += amount;
  for (const auto& [resource, amount] : summary.lost_resources)
    total[resource] += amount;
  std::vector<std::pair<int64_t, int64_t>> sorted(total.begin(), total.end());
  std::ranges::stable_sort(sorted, [](const auto& a, const auto& b) { return a.second > b.second; });
  std::vector<int64_t> order;
  for (const auto& [resource, amount] : sorted)
    order.push_back(resource);
  return order;
}

inline toml::array ResourcesToToml(const std::map<int64_t, int64_t>& resources)
{
  toml::array list;
  for (const auto& [resource, amount] : resources)
    list.push_back(toml::array{resource, amount});
  return list;
}

inline std::map<int64_t, int64_t> ResourcesFromToml(const toml::node_view<const toml::node> node)
{
  std::map<int64_t, int64_t> resources;
  if (const auto* list = node.as_array())
    for (const auto& item : *list)
      if (const auto* pair = item.as_array(); pair && pair->size() == 2) {
        const auto resource = (*pair)[0].value_or(int64_t{0});
        const auto amount   = (*pair)[1].value_or(int64_t{0});
        if (resource != 0 && amount > 0)
          resources[resource] += amount;
      }
  return resources;
}

inline toml::table ToToml(const State& state)
{
  toml::array fights;
  for (const auto& fight : state.fights)
    fights.push_back(toml::table{{"id", fight.id},
                                 {"time", fight.time},
                                 {"kind", static_cast<int64_t>(fight.kind)},
                                 {"ours", fight.ours},
                                 {"won", fight.won},
                                 {"user", fight.user},
                                 {"name", fight.name},
                                 {"tag", fight.tag},
                                 {"report", fight.report},
                                 {"cargo", fight.cargo},
                                 {"loot", ResourcesToToml(fight.loot)},
                                 {"lost", ResourcesToToml(fight.lost)}});
  return toml::table{{"started", state.started}, {"docked", state.docked}, {"fight", std::move(fights)}};
}

// The fights a file holds; one without an id is left out, a second one with the same id too.
inline State FromToml(const toml::table& table)
{
  State state;
  state.started = table["started"].value_or(int64_t{0});
  state.docked  = table["docked"].value_or(int64_t{0});
  if (const auto* fights = table["fight"].as_array())
    for (const auto& node : *fights) {
      const auto* entry = node.as_table();
      if (!entry)
        continue;
      const auto& t = *entry;
      Fight       fight;
      fight.id          = t["id"].value_or(int64_t{0});
      fight.time        = t["time"].value_or(int64_t{0});
      const auto kind   = t["kind"].value_or(int64_t{1});
      fight.kind        = kind >= 0 && kind < static_cast<int64_t>(kKinds) ? static_cast<Kind>(kind) : Kind::kPvp;
      fight.ours        = t["ours"].value_or(false);
      fight.won         = t["won"].value_or(false);
      fight.user        = t["user"].value_or(std::string());
      fight.name        = t["name"].value_or(std::string());
      fight.tag         = t["tag"].value_or(std::string());
      fight.report      = t["report"].value_or(false);
      fight.cargo       = t["cargo"].value_or(false);
      fight.loot        = ResourcesFromToml(t["loot"]);
      fight.lost        = ResourcesFromToml(t["lost"]);
      if (fight.id != 0 && !state.Find(fight.id))
        state.fights.push_back(std::move(fight));
    }
  std::ranges::stable_sort(state.fights, [](const Fight& a, const Fight& b) { return a.time < b.time; });
  return state;
}
} // namespace war_balance
