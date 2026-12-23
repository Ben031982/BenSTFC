#pragma once

// The battle advisor's look at what the player can change without waiting: the Forbidden and Chaos Tech on the ship and
// the fleet commanders. Every tech and every commander of the player's takes part by what they do, so none is named
// here and new ones join by themselves. What is replaced is taken off. The worth is calculated as the holodeck's is.
// Works from the battle's summary and the player's data alone, without touching the game, so it can be tested. German
// text.

#include "features/battle_crew.h"
#include "features/battle_effects.h"
#include "features/battle_holodeck.h"
#include "features/battle_research.h"
#include "features/battle_summary.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace battle_fittings
{
using battle_crew::Advice;
using battle_crew::Commander;
using battle_crew::Fittings;
using battle_crew::LevelEffect;
using battle_crew::Player;
using battle_crew::Skill;
using battle_crew::Swap;
using battle_crew::Tech;
using battle_summary::Summary;

// The game's kinds of commander skills: always at work, while deployed, one of a row, and those the player sets off.
enum SkillKind : int32_t { kAlways = 1, kOnDuty = 2, kSelectable = 3, kActivated = 4 };

namespace detail
{
  using namespace battle_research::detail;
  using battle_effects::kBreached;
  using battle_effects::kBurning;

  // An effect at the level it has.
  struct Part {
    const LevelEffect* effect = nullptr;
    int32_t            level  = 0;
  };
  using Parts = std::vector<Part>;

  // What putting some effects in the place of others is worth.
  struct Change {
    Worth                                       worth;
    // What becomes more or less, with how much it matters: below 0 for less.
    std::vector<std::pair<double, std::string>> what;
  };

  // The game's triggers for the ship's launch, the start of the battle and of every round.
  inline constexpr int32_t kLaunch = 24, kStart = 25, kEveryRound = 18;

  // What a modifier changes, as in "mehr …" and "weniger …".
  inline const char* Noun(int32_t modifier)
  {
    switch (modifier) {
      case 2: return "Waffenschaden";
      case 3: return "Schüsse";
      case 9: return "kritische Chance";
      case 10: return "kritischer Schaden";
      case 6:
      case 7:
      case 8:
      case kAllPiercing: return "Durchschlag";
      case 11:
      case 12:
      case 13:
      case kAllDefenses: return "Panzerung";
      case 16: return "Schildreparatur";
      case 60: return "Schild";
      case 61: return "Hülle";
      case 76: return "Schaden am Schild vorbei";
      case 225: return "Hüllenreparatur";
      case kIsolytic: return "isolytischer Schaden";
      case kIsolyticShield: return "isolytische Abwehr";
      case kApexBarrier: return "Apex-Barriere";
      case kApexShredder: return "Apex-Schredder";
      case kInfusion: return "Infusion";
      case kPolaronShield: return "Polaron-Abwehr";
      default: return "";
    }
  }

  // Whether protection would have made a difference: a ship that made it to the round limit lacked only damage.
  inline bool Matters(const Battle& battle)
  { return battle.won || battle.destroyed; }
  inline double Rate(const Battle& battle, const Worth& worth)
  { return worth.damage * (Matters(battle) ? worth.protection : 1); }

  // How likely a state holds in a round, when it comes with this chance and lasts `rounds` rounds.
  inline double Coverage(const LevelEffect& effect, double chance, int32_t rounds)
  {
    const auto lasts = std::max(1, effect.rounds);
    if (effect.ability.trigger == kEveryRound)
      return 1 - std::pow(1 - std::clamp(chance, 0.0, 1.0), lasts);
    return chance * std::min(1.0, static_cast<double>(lasts) / std::max(1, rounds));
  }

  // The share of the battle's damage in each round.
  inline std::vector<double> ByRound(const Battle& battle)
  {
    const auto          rounds = static_cast<size_t>(std::max(1, battle.rounds));
    std::vector<double> shares(rounds, 0);
    double              all = 0;
    for (size_t i = 0; i < rounds && i < battle.summary->hull_by_round.size(); ++i)
      all += shares[i] = std::max(0.0, battle.summary->hull_by_round[i]);
    for (auto& share : shares)
      share = all > 0 ? share / all : 1.0 / static_cast<double>(rounds);
    return shares;
  }

  // Puts `after` in the place of `before`; `gone` is the tech `before` is of, for the states it brought about.
  inline Change Replace(const Battle& battle, const Parts& before, const Parts& after, const std::string& gone = {})
  {
    Change      change;
    auto&       worth = change.worth;
    const auto  add   = [&](double damage, double protection, bool at_most, std::string what) {
      worth.damage *= damage;
      worth.protection *= protection;
      worth.damage_at_most |= at_most && damage != 1;
      worth.protection_at_most |= at_most && protection != 1;
      const auto rate = std::log(std::max(1e-9, damage * (Matters(battle) ? protection : 1)));
      if (std::abs(rate) >= 0.001 && !what.empty())
        change.what.emplace_back(rate, std::move(what));
    };

    // The states that go with it, and the battle without them.
    auto        without = battle;
    const auto& dealt   = battle.summary->table_dealt;
    if (!gone.empty() && battle.breached.by == gone) {
      const auto average = 1 - battle.crits + battle.crits * battle.crit;
      const auto open    = average / (average + battle.crits * battle.crit * 0.5);
      add(1 - (1 - battle.breached.open_damage) * (1 - open), 1, true, "Hüllenbruch");
      without.breached = {};
      without.states.enemy &= ~kBreached;
    }
    if (!gone.empty() && battle.burning.by == gone) {
      const auto burnt = battle.burning.rounds * 0.01 * battle.summary->sides[1].hull;
      add(std::clamp(1 - burnt / std::max(1.0, Hull(dealt)), 0.01, 1.0), 1, true, "Brand");
      without.burning = {};
      without.states.enemy &= ~kBurning;
    }
    const auto states_before = StatesOf(battle, battle.bridge);
    const auto states_after  = StatesOf(without, without.bridge);

    // The rest by what it changes, round by round, as what replaces something may do the same for less long.
    struct Sum {
      battle_crew::Ability ability;
      std::vector<double>  before, after;
    };
    using Key = std::tuple<int32_t, int32_t, int32_t>;
    const auto         rounds = static_cast<size_t>(std::max(1, battle.rounds));
    std::map<Key, Sum> sums;
    const auto         collect = [&](const Parts& parts, bool is_new) {
      const auto& now    = is_new ? without : battle;
      const auto& states = is_new ? states_after : states_before;
      for (const auto& [effect, level] : parts) {
        const auto& ability = effect->ability;
        const auto  value   = level > 0 ? At(ability.values, level - 1) : 0;
        const auto  chance  = level <= 0 ? 0 : ability.chances.empty() ? 1 : At(ability.chances, level - 1);
        const auto  amount  = Amount(ability, value, chance);
        if (amount == 0 || !InBattle(ability) || !AgainstHostiles(effect->battle_types))
          continue;
        if (const auto* why = Blocked(ability.conditions, ability.faction, nullptr, now, states)) {
          worth.open |= why == kUnclear;
          continue;
        }
        if (ability.modifier == kStatus && ability.target == kEnemy) {
          // What went with the old one is taken off already.
          if (!is_new)
            continue;
          // The rating takes a state for three rounds; how long this one lasts is known.
          constexpr double kTaken = 3;
          const auto       holds  = Coverage(*effect, chance, now.rounds);
          const auto       gain   = battle_effects::Worth(without, ability, 0, holds / kTaken);
          worth.open |= gain.more_damage || gain.more_protection;
          add(gain.damage, gain.protection, true,
              ability.state == kBurning ? "Brand" : ability.state == kBreached ? "Hüllenbruch" : "");
          continue;
        }
        const bool limited = effect->rounds > 0 && ability.trigger != kEveryRound;
        if (limited && ability.trigger != kStart && ability.trigger != kLaunch) {
          worth.open = true;
          continue;
        }
        auto& sum   = sums[{ability.modifier, ability.operation, ability.target}];
        sum.ability = ability;
        sum.ability.conditions.clear();
        sum.before.resize(rounds, 0);
        sum.after.resize(rounds, 0);
        const auto lasts = limited ? std::min(rounds, static_cast<size_t>(effect->rounds)) : rounds;
        const auto part  = amount * WorkShare(now, ability.conditions);
        auto&      list  = is_new ? sum.after : sum.before;
        // What is repaired each round adds up over the battle; before the first there is nothing to repair.
        if (ability.modifier == 16)
          for (auto& one : list)
            one += part * static_cast<double>(std::min(lasts, rounds - 1)) / static_cast<double>(rounds);
        else
          for (size_t i = 0; i < lasts; ++i)
            list[i] += part;
      }
    };
    collect(before, false);
    collect(after, true);

    const auto shares = ByRound(battle);
    for (const auto& [key, sum] : sums) {
      std::map<std::pair<double, double>, std::pair<double, double>> parts;
      for (size_t i = 0; i < rounds; ++i) {
        auto& [damage, time] = parts[{sum.before[i], sum.after[i]}];
        damage += shares[i];
        time += 1.0 / static_cast<double>(rounds);
      }
      double damage = 0, withstood = 0;
      bool   at_most = false;
      for (const auto& [amounts, share] : parts) {
        const auto [was, is] = amounts;
        Gain gain;
        if (std::abs(is - was) > 1e-9) {
          Restored restored;
          gain          = sum.ability.modifier == kPolaronShield && sum.ability.operation == kAdd
                              ? PolaronGain(battle, {}, {.capacitors = is - was})
                              : WorthOf(battle, sum.ability, was, is, restored);
          // Above 100 % a hit is no more critical than at 100 %, so less of the chance may cost less.
          at_most |= gain.at_most || (sum.ability.modifier == 9 && is < was && battle.crits >= 0.995);
          worth.open |= gain.more_damage || gain.more_protection;
        }
        damage += share.first * gain.damage;
        withstood += share.second / std::max(1e-9, gain.protection);
      }
      add(damage, 1 / std::max(1e-9, withstood), at_most, Noun(sum.ability.modifier));
    }
    return change;
  }

  inline Parts PartsOf(const Tech* tech)
  {
    Parts parts;
    if (tech)
      for (const auto& effect : tech->effects)
        parts.push_back({&effect, tech->level});
    return parts;
  }
  inline void Append(Parts& parts, const Skill& skill, int32_t level)
  {
    for (const auto& effect : skill.effects)
      parts.push_back({&effect, level});
  }

  // "mehr kritischer Schaden, aber weniger kritische Chance": what matters most each way, the deciding way first.
  inline std::string Why(const Change& change, bool better)
  {
    std::pair<double, std::string> more, less;
    for (const auto& one : change.what) {
      auto& most = one.first > 0 ? more : less;
      if (std::abs(one.first) > std::abs(most.first))
        most = one;
    }
    const auto plus  = more.second.empty() ? std::string() : "mehr " + more.second;
    const auto minus = less.second.empty() ? std::string() : "weniger " + less.second;
    if (plus.empty() || minus.empty())
      return plus + minus;
    return better ? plus + ", aber " + minus : minus + ", dafür " + plus;
  }

  // The worth in words, without the protection where that made no difference.
  inline std::string Said(const Battle& battle, Worth worth)
  {
    if (!Matters(battle))
      worth.protection = 1;
    return Text(worth);
  }
  // "bis zu 43,8 % Schaden", for what a change costs.
  inline std::string Cost(double factor, bool at_most, const char* what)
  { return (at_most ? "bis zu " : "") + Value(1 - factor, true) + " " + what; }

  inline constexpr double kWorthIt = 1.001;
  // Less than this is no reason to fit another tech, as the worth is an estimate.
  inline constexpr double kWorthFitting = 1.02;

  inline std::string PlaceOf(int64_t slot)
  { return slot == 3502081615 ? "Verboten" : slot == 953301906 ? "Chaos" : "Platz"; }
  inline std::string LevelOf(const Tech& tech)
  { return "Stufe " + std::to_string(tech.tier) + ", Level " + std::to_string(tech.level); }

  // The best tech of the player's for each slot of the ship.
  inline std::vector<Swap> Techs(const Battle& battle, const Player& player, double& damage)
  {
    std::vector<int64_t> slots;
    for (const auto* tech : battle.tech)
      slots.push_back(tech->slot);
    if (battle.ship)
      slots.insert(slots.end(), battle.ship->slots.begin(), battle.ship->slots.end());
    // The Forbidden Tech has the larger id and comes first in the game.
    std::ranges::sort(slots, std::greater{});
    slots.erase(std::ranges::unique(slots).begin(), slots.end());

    std::vector<Swap> swaps;
    for (const auto slot : slots) {
      const auto  found = std::ranges::find(battle.tech, slot, &Tech::slot);
      const auto* now   = found != battle.tech.end() ? *found : nullptr;
      const Tech* best  = nullptr;
      Change      change;
      for (const auto& tech : player.tech) {
        if (tech.slot != slot || &tech == now)
          continue;
        auto one = Replace(battle, PartsOf(now), PartsOf(&tech), now ? Plain(now->name) : std::string());
        if (!best || Rate(battle, one.worth) > Rate(battle, change.worth)) {
          best   = &tech;
          change = std::move(one);
        }
      }
      if (!best)
        continue;
      const auto& worth  = change.worth;
      const auto  rate   = Rate(battle, worth);
      const bool  better = rate >= kWorthFitting;
      const auto  ship   = std::ranges::find(player.ships, best->ship, &battle_crew::Ship::id);
      Swap        swap{.place = PlaceOf(slot), .change = better, .reason = Why(change, better)};
      swap.now       = now ? Plain(now->name) : "leer";
      swap.now_level = now ? LevelOf(*now) : "";
      swap.other     = Plain(best->name);
      swap.where     = best->ship == 0               ? "liegt auf keinem Schiff"
                       : ship == player.ships.end() ? "liegt auf einem anderen Schiff"
                                                    : "liegt auf " + Plain(ship->name);
      if (better) {
        swap.verdict = (now ? "Wechseln: " : "Einsetzen: ") + Said(battle, worth);
        damage *= std::max(1.0, worth.damage);
      } else {
        const bool less = worth.damage <= 0.999;
        swap.verdict    = std::string(now ? "Behalten: Wechsel " : "Lohnt nicht: ")
                       + (less ? "kostet " + Cost(worth.damage, worth.damage_at_most, "Schaden")
                          : Matters(battle) && worth.protection <= 0.999
                              ? "kostet " + Cost(worth.protection, worth.protection_at_most, "Schutz")
                          : rate >= kWorthIt ? "bringt nur " + Said(battle, worth)
                                             : "bringt unter 0,1 %");
      }
      swaps.push_back(std::move(swap));
    }
    return swaps;
  }

  inline std::string Quoted(const Skill& skill)
  { return "„" + Plain(skill.name) + "“"; }
  inline std::string StageOf(const Skill& skill)
  { return "Stufe " + std::to_string(skill.level) + " von " + std::to_string(skill.highest); }

  // One thing the player can do with a commander.
  struct Option {
    const Commander* commander = nullptr;
    Change           change;
    Advice           advice;
    // Puts the commander in the place of another.
    bool             deploys = false;
  };

  // What a deployed commander has at work besides what is always at work.
  inline Parts OnDuty(const Commander& commander)
  {
    Parts parts;
    for (const auto& skill : commander.skills)
      if (skill.level > 0 && (skill.kind == kOnDuty || (skill.kind == kSelectable && skill.active)))
        Append(parts, skill, skill.level);
    return parts;
  }

  // The best of a deployed commander's own: set a skill off, choose another one of a row, or raise one.
  inline void Within(const Battle& battle, const Commander& commander, const std::function<void(Option)>& offer)
  {
    for (const auto& skill : commander.skills) {
      const bool selectable = skill.kind == kSelectable && !skill.active;
      if (!commander.deployed && skill.kind != kAlways)
        continue;
      // Of a row only one is at work: the one chosen now makes way.
      Parts        before;
      const Skill* chosen = nullptr;
      if (selectable)
        for (const auto& other : commander.skills)
          if (other.kind == kSelectable && other.row == skill.row && other.active)
            chosen = &other;
      if (chosen)
        Append(before, *chosen, chosen->level);
      if (skill.level > 0 && (selectable || skill.kind == kActivated)) {
        Parts after;
        Append(after, skill, skill.level);
        Option option{.commander = &commander, .change = Replace(battle, before, after)};
        option.advice.detail = "gelernt, " + StageOf(skill);
        option.advice.action = Quoted(skill)
                               + (skill.kind == kActivated ? std::string(" vor dem Kampf auslösen")
                                  : chosen                 ? " statt " + Quoted(*chosen) + " wählen"
                                                           : std::string(" wählen"));
        if (skill.kind == kActivated)
          option.advice.reason = "wirkt nur, solange sie läuft; lief sie schon, kommt nichts dazu";
        offer(std::move(option));
      }
      if (skill.level >= skill.highest || skill.kind == kActivated)
        continue;
      if (!selectable)
        Append(before, skill, skill.level);
      Parts after;
      Append(after, skill, skill.highest);
      Option option{.commander = &commander, .change = Replace(battle, before, after)};
      option.advice.action = Quoted(skill) + " bis Stufe " + std::to_string(skill.highest) + " steigern"
                             + (chosen ? " und wählen" : "");
      option.advice.detail = "jetzt " + StageOf(skill)
                             + (chosen ? ", ersetzt " + Quoted(*chosen) : std::string());
      offer(std::move(option));
    }
  }

  // An undeployed commander in the best place for them, with the best skill of each row.
  inline void Deploy(const Battle& battle, const Player& player, const Commander& commander,
                     const std::function<void(Option)>& offer)
  {
    struct Best {
      const Skill* skill = nullptr;
      double       rate  = 0;
    };
    std::map<int64_t, Best> rows;
    Best                    most;
    Parts                   after;
    for (const auto& skill : commander.skills) {
      if (skill.level <= 0 || (skill.kind != kOnDuty && skill.kind != kSelectable))
        continue;
      Parts alone;
      Append(alone, skill, skill.level);
      const Best one{&skill, Rate(battle, Replace(battle, {}, alone).worth)};
      if (one.rate > most.rate)
        most = one;
      if (skill.kind == kOnDuty)
        Append(after, skill, skill.level);
      else if (auto& row = rows[skill.row]; one.rate > row.rate)
        row = one;
    }
    for (const auto& [row, best] : rows)
      Append(after, *best.skill, best.skill->level);
    if (!most.skill)
      return;
    const auto detail = "vor allem " + Quoted(*most.skill) + ", " + StageOf(*most.skill);
    if (player.free_commander_slot) {
      offer({.commander = &commander,
             .change    = Replace(battle, {}, after),
             .advice    = {.action = "auf den freien Platz einsetzen", .detail = detail},
             .deploys   = true});
      return;
    }
    for (const auto& other : player.commanders)
      if (other.deployed)
        offer({.commander = &commander,
               .change    = Replace(battle, OnDuty(other), after),
               .advice    = {.action = "statt " + Plain(other.name) + " einsetzen", .detail = detail},
               .deploys   = true});
  }

  inline constexpr size_t kMostAdvice = 3;

  // The commanders who can do most, each with their best; of those not deployed at least one, to say what they are
  // worth here.
  inline std::vector<Advice> Commanders(const Battle& battle, const Player& player, double& damage)
  {
    std::vector<Option> options;
    for (const auto& commander : player.commanders) {
      std::optional<Option> best;
      const auto            offer = [&](Option option) {
        // Where nothing helps, what deploying them would do says more than what raising a skill would.
        const auto rank = [&](const Option& one) {
          const auto rate = Rate(battle, one.change.worth);
          return std::tuple(rate >= kWorthIt, rate >= kWorthIt || one.deploys, rate);
        };
        if (!best || rank(option) > rank(*best))
          best = std::move(option);
      };
      Within(battle, commander, offer);
      if (!commander.deployed)
        Deploy(battle, player, commander, offer);
      if (best)
        options.push_back(std::move(*best));
    }
    const auto rate = [&](const Option& option) { return Rate(battle, option.change.worth); };
    std::ranges::stable_sort(options, std::greater{}, rate);

    std::vector<Advice> list;
    bool                other = false;
    for (auto& option : options) {
      const bool good = rate(option) >= kWorthIt;
      if (good ? list.size() >= kMostAdvice : option.commander->deployed || other)
        continue;
      auto& advice    = option.advice;
      advice.name     = Plain(option.commander->name);
      advice.deployed = option.commander->deployed;
      advice.good     = good;
      advice.small    = rate(option) < 1.01;
      const auto said = Said(battle, option.change.worth);
      advice.verdict  = good ? said : "Lohnt nicht: " + (said == "unter 0,1 %" ? "hilft gegen diesen Gegner nicht" : said);
      if (advice.reason.empty())
        advice.reason = good ? Why(option.change, true) : !option.deploys ? "" : "bester Tausch mit diesem Kommandanten";
      other |= !advice.deployed;
      if (good)
        damage *= std::max(1.0, option.change.worth.damage);
      list.push_back(std::move(advice));
    }
    return list;
  }
} // namespace detail

// What other tech and the commanders would have done in this battle; nothing while the player's bonuses are not known
// or the battle gives nothing to calculate by.
inline std::optional<Fittings> Find(const Summary& summary, const Player& player)
{
  if (!player.bonuses_known || (player.tech.empty() && player.commanders.empty()) || !battle_holodeck::Applies(summary))
    return std::nullopt;
  const auto battle = battle_holodeck::detail::Read(summary, player);
  Fittings   fittings;
  double     damage   = 1;
  fittings.tech       = detail::Techs(battle, player, damage);
  fittings.commanders = detail::Commanders(battle, player, damage);
  fittings.known      = !player.commanders.empty();
  if (!battle.won && damage < battle.needed)
    fittings.verdict = "Technologie und Kommandanten allein drehen diesen Kampf nicht: Dir "
                       + (battle.needed >= 2
                              ? "fehlt das " + detail::Times(battle.needed) + "-Fache an Schaden."
                              : "fehlen " + detail::Percent(battle.needed - 1, true) + " Schaden.");
  return fittings;
}
} // namespace battle_fittings
