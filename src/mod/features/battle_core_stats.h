#pragma once

// What the officers' own attack, defense and health do for their ship. The values of all officers aboard add up, the
// player's officer boosts raise the sums, and each sum reaches one of the steps the ship's hull sets: its bonus works
// on the ship's damage, on its main defense, or on its hull and shield. The report has the bonuses reached and who was
// aboard. Only a crew whose values of today make just the bonuses of the report can tell what another would have
// reached. Works from data alone, without touching the game, so it can be tested.

#include "features/battle_crew.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace battle_core_stats
{
using battle_crew::CoreStats;
using battle_crew::Officer;
using battle_crew::Player;
using battle_crew::Ship;

// The captain first; null for a free seat.
using Bridge = std::array<const Officer*, 3>;

// The crew of a battle, for which the bonuses of the report follow from the officers' values.
struct Crew {
  const Player*               player = nullptr;
  const Ship*                 ship   = nullptr;
  std::vector<const Officer*> below;
  // The bonuses of the battle, 57 for +5,700 %.
  CoreStats                   then{};
};

namespace detail
{
  // The bonus that so much of a value reaches on this ship.
  inline double Reached(const Player& player, const Ship& ship, size_t stat, double total)
  {
    double bonus = 0;
    for (const auto& step : player.core_steps[stat])
      if (total >= step.total * ship.core[stat].threshold)
        bonus = std::max(bonus, step.bonus * ship.core[stat].bonus);
    return bonus;
  }

  template <typename Officers> bool Has(const Officers& officers, const Officer* officer)
  { return std::ranges::find(officers, officer) != officers.end(); }

  // The most that the crew's own abilities may raise the officers' values by as the ship sets out: by a share, and by
  // an amount for each officer. For whom exactly each of them counts matters too little to tell apart.
  struct Raise {
    double share  = 0;
    double amount = 0;

    void Add(const battle_crew::Ability& ability, size_t stat, double times = 1)
    {
      constexpr int32_t kAll = 59, kFirst = 56, kAtLaunch = 24;
      if ((ability.modifier != kAll && ability.modifier != kFirst + static_cast<int32_t>(stat))
          || ability.trigger != kAtLaunch || ability.values.empty())
        return;
      (ability.operation == battle_crew::detail::kAdd ? amount : share) +=
          std::max(0.0, std::ranges::max(ability.values) * times);
    }
  };
} // namespace detail

// The bonuses with these officers on the bridge and the rest of the crew as it was; nothing where one depends on boosts
// that may not have been there.
inline std::optional<CoreStats> With(const Crew& crew, const Bridge& bridge)
{
  CoreStats reached{};
  for (size_t stat = 0; stat < reached.size(); ++stat) {
    double        sum   = 0;
    double        count = 0;
    detail::Raise raise;
    const auto    add = [&](const Officer& officer, const battle_crew::Ability& ability) {
      sum += officer.values[stat];
      ++count;
      raise.Add(ability, stat);
    };
    for (const auto* officer : bridge)
      if (officer)
        add(*officer, officer->bridge);
    // The captain's maneuver gains by each of the other two.
    if (bridge[0])
      raise.Add(bridge[0]->maneuver, stat, 3);
    // Whoever goes up to the bridge leaves their place below deck.
    for (const auto* officer : crew.below)
      if (!detail::Has(bridge, officer))
        add(*officer, officer->below);
    const auto low  = detail::Reached(*crew.player, *crew.ship, stat, sum * (1 + crew.player->core_least[stat]));
    const auto high = detail::Reached(*crew.player, *crew.ship, stat,
                                      (sum + raise.amount * count)
                                          * (1 + crew.player->core_most[stat] + raise.share));
    if (std::abs(low - high) > 1e-6)
      return std::nullopt;
    reached[stat] = low;
  }
  return reached;
}

// The crew of a battle by who was aboard and on the bridge; nothing unless it makes just the bonuses the report has.
inline std::optional<Crew> Read(const Player& player, const Ship* ship, const CoreStats& reported, const Bridge& bridge,
                                const std::vector<int64_t>& aboard)
{
  if (!ship || aboard.empty() || std::ranges::any_of(player.core_steps, &std::vector<battle_crew::CoreStep>::empty))
    return std::nullopt;
  Crew   crew{.player = &player, .ship = ship, .then = reported};
  size_t seated = 0;
  for (const auto id : aboard) {
    const auto officer = std::ranges::find(player.officers, id, &Officer::id);
    if (officer == player.officers.end())
      return std::nullopt;
    if (detail::Has(bridge, &*officer))
      ++seated;
    else
      crew.below.push_back(&*officer);
  }
  // Another ship's crew, or one that is not all there.
  if (seated != bridge.size() - static_cast<size_t>(std::ranges::count(bridge, nullptr)))
    return std::nullopt;
  const auto reached = With(crew, bridge);
  if (!reached)
    return std::nullopt;
  for (size_t stat = 0; stat < reached->size(); ++stat)
    if (std::abs((*reached)[stat] - reported[stat]) > 0.005 * std::max(1.0, reported[stat]))
      return std::nullopt;
  return crew;
}
} // namespace battle_core_stats
