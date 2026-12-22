#pragma once

// The battle advisor's look at the player's research: which three would have done most against the enemy of a battle,
// with their next stage and with as many as are possible now, and what they cost. Every research the game knows takes
// part by what its bonuses do, so none is named here and new ones join by themselves. Its worth is calculated as the
// holodeck's is. Works from the battle's summary and the player's data alone, without touching the game, so it can be
// tested. German text.

#include "features/battle_crew.h"
#include "features/battle_effects.h"
#include "features/battle_holodeck.h"
#include "features/battle_summary.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace battle_research
{
using battle_crew::Player;
using battle_crew::Research;
using battle_crew::Studies;
using battle_crew::Study;
using battle_summary::Summary;

// What a stage needs first, in the game's kinds.
struct Need {
  int32_t kind   = 0;
  int64_t target = 0;
  int64_t level  = 0;
};

// How far a research goes from `level` on before it needs more than the player has, and whether something that is not
// known ends it at once. `have` gives the player's level for a need, or nothing when the advisor cannot tell it.
struct Reach {
  int32_t possible = 0;
  bool    unknown  = false;
};
template <typename Have> Reach ReachOf(int32_t level, const std::vector<std::vector<Need>>& stages, const Have& have)
{
  Reach reach{.possible = level};
  for (const auto& needs : stages) {
    bool unknown = false;
    for (const auto& need : needs) {
      const std::optional<int64_t> has = have(need);
      if (has && *has < need.level)
        return reach;
      unknown |= !has;
    }
    if (unknown) {
      reach.unknown = reach.possible == level;
      return reach;
    }
    ++reach.possible;
  }
  return reach;
}

namespace detail
{
  using namespace battle_holodeck::detail;

  // What raising a research to a level is worth in the battle.
  struct Worth {
    double damage             = 1;
    double protection         = 1;
    bool   damage_at_most     = false;
    bool   protection_at_most = false;
    // Something of it works, or may work, without a number.
    bool   open               = false;

  };

  inline bool InBattle(const battle_crew::Ability& ability)
  {
    using battle_crew::detail::Effect;
    const auto effect = EffectOf(ability);
    return effect != Effect::kOther && effect != Effect::kNotInBattle && effect != Effect::kNone;
  }

  inline Worth WorthAt(const Battle& battle, const States& states, const Research& research, int32_t level)
  {
    Worth worth;
    for (const auto& effect : research.effects) {
      const auto& ability = effect.ability;
      if (!InBattle(ability) || !AgainstHostiles(effect.battle_types))
        continue;
      if (const auto* why = Blocked(ability.conditions, ability.faction, nullptr, battle, states)) {
        worth.open |= why == kUnclear;
        continue;
      }
      // Some last a few rounds only, which the calculation does not know.
      if (effect.rounds > 0) {
        worth.open = true;
        continue;
      }
      const auto share  = WorkShare(battle, ability.conditions);
      const auto before = Amount(ability, At(ability.values, research.level - 1),
                                 ability.chances.empty() ? 1 : At(ability.chances, research.level - 1)) * share;
      const auto after  = Amount(ability, At(ability.values, level - 1),
                                 ability.chances.empty() ? 1 : At(ability.chances, level - 1)) * share;
      double     repair = 0;
      const auto gain   = ability.modifier == kPolaronShield && ability.operation == kAdd
                              ? PolaronGain(battle, {}, {.capacitors = after - before})
                              : WorthOf(battle, ability, before, after, repair);
      worth.open |= gain.more_damage || gain.more_protection;
      worth.damage *= gain.damage;
      worth.protection *= gain.protection;
      worth.damage_at_most |= gain.damage != 1 && gain.at_most;
      worth.protection_at_most |= gain.protection != 1 && gain.at_most;
    }
    return worth;
  }

  inline std::string Text(const Worth& worth)
  {
    std::string text;
    const auto  add = [&](double factor, bool at_most, const char* what) {
      if (std::abs(factor - 1) >= 0.001)
        text += (text.empty() ? "" : ", ") + std::string(at_most ? "bis zu " : "") + Share(factor) + " " + what;
    };
    add(worth.damage, worth.damage_at_most, "Schaden");
    add(worth.protection, worth.protection_at_most, "Schutz");
    return text.empty() ? "unter 0,1 %" : text;
  }

  // The costs of the first `stages` stages together that the player cannot pay, what they lack most of first.
  inline std::vector<battle_crew::Cost> Missing(const Research& research, size_t stages)
  {
    std::vector<battle_crew::Cost> costs;
    for (size_t i = 0; i < stages && i < research.costs.size(); ++i)
      AddCosts(costs, research.costs[i]);
    std::erase_if(costs, [](const battle_crew::Cost& cost) { return cost.have >= cost.amount; });
    std::ranges::stable_sort(costs, {},
                             [](const battle_crew::Cost& cost) { return Coverage(cost.have, cost.amount); });
    return costs;
  }

  // "8.668 Raffiniertes Isogenit und 900 Erz", or the first one "und mehr". Without those in `named`.
  inline std::string List(const std::vector<battle_crew::Cost>& costs, const std::vector<battle_crew::Cost>& named = {})
  {
    std::vector<std::string> parts;
    for (const auto& cost : costs)
      if (std::ranges::find(named, cost.name, &battle_crew::Cost::name) == named.end()) {
        const auto lacks = cost.amount - cost.have;
        parts.push_back((lacks < 1000000 ? Count(lacks) : battle_summary::Short(static_cast<double>(lacks))) + " "
                        + Plain(cost.name));
      }
    return parts.empty()       ? std::string()
           : parts.size() == 1 ? parts[0]
           : parts.size() == 2 ? parts[0] + " und " + parts[1]
                               : parts[0] + " und mehr";
  }
  // "222", or "4,8" below ten; rounded up, as less is not enough.
  inline std::string Times(double factor)
  {
    const auto tenths = static_cast<int64_t>(std::ceil(factor * 10 - 1e-6));
    return tenths >= 100 ? Count(static_cast<int64_t>(std::ceil(factor - 1e-6)))
                         : std::to_string(tenths / 10) + (tenths % 10 ? "," + std::to_string(tenths % 10) : "");
  }
} // namespace detail

// How many are shown.
inline constexpr size_t kMostStudies = 3;

// The research that would have done most in this battle; nothing while the player's research is not known or the battle
// gives nothing to calculate by.
inline std::optional<Studies> Find(const Summary& summary, const Player& player)
{
  using namespace detail;
  if (!player.research_known || !player.bonuses_known || !battle_holodeck::Applies(summary))
    return std::nullopt;
  const auto battle = battle_holodeck::detail::Read(summary, player);
  const auto states = StatesOf(battle, battle.bridge);
  // A ship that made it to the round limit lacked only damage.
  const auto rate = [&](const Worth& worth)
  { return worth.damage * (battle.won || battle.destroyed ? worth.protection : 1); };
  struct Candidate {
    const Research* research;
    Worth           next;
    Worth           most;
  };
  Studies                studies;
  std::vector<Candidate> candidates;
  for (const auto& research : player.research) {
    const auto next = WorthAt(battle, states, research, research.level + 1);
    if (research.possible <= research.level) {
      studies.open += research.unknown && (next.open || rate(next) >= 1.001) ? 1 : 0;
      continue;
    }
    const auto most = WorthAt(battle, states, research, research.possible);
    if (rate(most) >= 1.001)
      candidates.push_back({&research, next, most});
    else if (most.open)
      ++studies.open;
  }
  std::ranges::stable_sort(candidates, std::greater{},
                           [&](const Candidate& one) { return std::pair(rate(one.most), rate(one.next)); });
  if (candidates.size() > kMostStudies)
    candidates.resize(kMostStudies);

  double damage = 1;
  for (const auto& [research, next, most] : candidates) {
    damage *= most.damage;
    Study study{.name     = Plain(research->name),
                .tree     = Plain(research->tree),
                .building = research->building,
                .level    = research->level,
                .highest  = research->highest,
                .possible = research->possible,
                .next     = Text(next),
                .most     = Text(most)};
    const auto stages = static_cast<size_t>(research->possible - research->level);
    size_t     paid   = 0;
    while (paid < stages && Missing(*research, paid + 1).empty())
      ++paid;
    study.affordable = research->level + static_cast<int32_t>(paid);
    const auto first = paid == 0 ? Missing(*research, 1) : std::vector<battle_crew::Cost>{};
    study.missing_next = List(first);
    if (stages > std::max<size_t>(1, paid))
      study.missing_most = List(Missing(*research, stages), first);
    studies.top.push_back(std::move(study));
  }
  if (!battle.won && damage < battle.needed)
    studies.verdict = "Forschung allein dreht diesen Kampf nicht: Dir "
                      + (battle.needed >= 2 ? "fehlt das " + Times(battle.needed) + "-Fache an Schaden."
                                            : "fehlen " + Percent(battle.needed - 1, true) + " Schaden.");
  return studies;
}
} // namespace battle_research
