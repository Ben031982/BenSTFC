#pragma once

// What a change of crew is worth in a battle that was fought, for the holodeck: how many times the damage it makes, how
// much longer the ship lasts, or why it does nothing there. The formulas are the community's (stfc.phd,
// stfc-toolbox), their numbers those of the report. Bonuses of one kind add up before they multiply the damage, so an
// officer's share counts for less the more the player has already. How much that was in the battle is not fully known:
// the bonuses sure to have worked give the least it can have been, and with it the most the officer can add. Works
// without touching the game, so it can be tested. German text.

#include "features/battle_crew.h"
#include "features/battle_ship.h"
#include "features/battle_summary.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace battle_effects
{
using battle_crew::Ability;
using battle_crew::Officer;
using battle_crew::Player;
using battle_summary::Summary;

// An officer on a seat; none for a free one.
struct Seated {
  const Officer* officer  = nullptr;
  int32_t        rank     = -1;
  // Whether each of their abilities works, to see what the battle was without one of them.
  bool           ability  = true;
  bool           maneuver = true;
};
// The captain first.
using Bridge = std::array<Seated, 3>;

// States a ship can be in, as the game's flags.
inline constexpr int32_t kBurning = 2, kBreached = 4, kMorale = 8, kAssimilated = 64;
struct States {
  int32_t own   = 0;
  int32_t enemy = 0;
};

// How much of the battle the ship's tech kept the enemy in a state, as the report tells. The state is among the
// battle's as well.
struct Held {
  // The tech; empty when it is not one that did it.
  std::string by;
  int32_t     rounds = 0;
  // The rounds without it, and the share of the hull damage dealt in them.
  int32_t     open_rounds = 0;
  double      open_damage = 1;
};

// What one kind of effect is worth.
struct Gain {
  // How many times the damage, and how many times as much the ship withstands.
  double      damage     = 1;
  double      protection = 1;
  // The factor is the most it can be, not what it is.
  bool        at_most    = false;
  // It works, but the report does not let it be put into a number.
  bool        more_damage     = false;
  bool        more_protection = false;
  // Why it does nothing, or what it does without a number: for a table, and as a sentence's end.
  std::string brief;
  std::string reason;

  bool Nothing() const
  { return damage == 1 && protection == 1 && !more_damage && !more_protection; }
};

// What of the battle the effects are weighed by.
struct Battle {
  const Summary*                         summary = nullptr;
  std::vector<battle_crew::detail::Seen> seen;
  // The states others than the bridge brought about.
  States                                 states;
  Held                                   burning, breached;
  // The tech on the ship, and its bonuses at its level that last the battle.
  std::vector<const battle_crew::Tech*>  tech;
  std::vector<battle_crew::Bonus>        tech_bonuses;
  // Infusion decided the battle, as it is what reached the hull.
  bool                                   infusion = false;
  // The player's ship was destroyed, and not by the round limit's decay.
  bool                                   destroyed = false;
  // The hull damage taken against the hull; 1 when the ship was destroyed.
  double                                 worn = 0;
  // The rounds fought before the decay set in.
  int32_t                                rounds = 0;
  const battle_crew::Ship*               ship   = nullptr;
  // What the player's bonuses made of these at the least: 1 without any.
  double                                 weapons = 1, isolytic = 1, cascade = 1, hull = 1, shield = 1;
  // The shield the ship set out with: the report adds everything restored of it during the battle. And the part of it
  // restored every round, and whether the report tells both.
  double                                 own_shield = 0, restored = 0;
  bool                                   shield_known = false;
  // The same for the piercing against armor, shield deflection and dodge, and for those of the player's ship.
  std::array<double, 3>                  piercing = {1, 1, 1}, defenses = {1, 1, 1};
  // The Apex Shredder and the Apex Barrier the player had at the least; the barrier in the parts it adds to 1.
  double                                 shredder = 0, barrier = 0;
  // The faction and the type of the enemy's ship; 0 and -1 while not known.
  int64_t                                enemy_faction = 0;
  int32_t                                enemy_type    = -1;
  // The share of the hits that were critical, and what a critical hit does at the least against a plain one.
  double                                 crits = 0, crit = 1, crits_in = 0, crit_in = 1;
};

namespace detail
{
  using namespace battle_crew::detail;

  // Conditions on whom or where the ability is for, none of them the battles the advisor judges.
  struct Only {
    int32_t     code;
    const char* text;
  };
  inline constexpr std::array<Only, 9> kElsewhere{{{97005, "nur gegen Geschwader"},
                                                   {69001, "nur gegen Geschwader"},
                                                   {97001, "nur gegen Geschwader"},
                                                   {28, "nur gegen Spieler"},
                                                   {114, "nur an der Station"},
                                                   {117, "nur an der Station"},
                                                   {129, "nur in Armadas"},
                                                   {208, "nur in Armadas"},
                                                   {300, "nur in Wellenabwehr"}}};
  // For a condition the advisor does not know: it may be met.
  inline constexpr const char* kUnclear = "nur unter Bedingung";
  // Conditions on a ship's state; 0 for any state.
  struct InState {
    int32_t     code;
    bool        enemy;
    int32_t     state;
    const char* text;
  };
  inline constexpr std::array<InState, 7> kInStates{{{33, false, kMorale, "nur mit Moral"},
                                                     {34, false, kBreached, "nur bei Hüllenbruch"},
                                                     {35, false, kBurning, "nur bei Brand"},
                                                     {37, true, kBreached, "nur bei Hüllenbruch"},
                                                     {38, true, kBurning, "nur bei Brand"},
                                                     {54, true, kAssimilated, "nur bei Assimilation"},
                                                     {247, true, 0, "nur bei einem Zustand"}}};
  // Against hostiles outside of armadas, outposts included.
  inline constexpr int32_t kHostileOrOutpost = 170;
  // Not in a station's defense, and not against squadrons: from the texts of the research.
  inline constexpr int32_t kNoStation = 137, kNoSquadron = 69002;
  // Goes with nearly every bonus to the Apex Barrier and with burning. The texts name no condition for it, but for one
  // that the officer Tal on the bridge stops it, and the reports show it at work.
  inline constexpr int32_t kUnlessTal = 246;
  // The enemy is an explorer, and with the next numbers an interceptor, a battleship or a survey ship.
  inline constexpr int32_t kEnemyType = 4;
  // Only for energy weapons, and only for kinetic ones.
  inline constexpr int32_t kEnergy = 39, kKinetic = 40;
  // The player's ship is of this grade or a higher one.
  struct OfGrade {
    int32_t code;
    int32_t grade;
  };
  inline constexpr std::array<OfGrade, 4> kGrades{{{123, 4}, {176, 5}, {251, 6}, {83003, 7}}};
  // The player's ship is of this faction, by the game's ids; 240 for any of the three.
  struct OfFaction {
    int32_t code;
    int64_t faction;
  };
  inline constexpr int32_t                  kAnyFaction = 240;
  inline constexpr std::array<OfFaction, 3> kFactions{{{124, 2064723306}, {125, 669838839}, {126, 4153667145}}};

  // How much of the ship's weapon damage weapons of this kind do, by their base damage.
  inline double WeaponShare(const Battle& battle, const std::set<int32_t>& conditions)
  {
    const bool energy = conditions.contains(kEnergy);
    if (energy == conditions.contains(kKinetic) || !battle.ship)
      return 1;
    double all = 0, those = 0;
    for (const auto& weapon : battle.ship->weapons) {
      if (weapon.steps.empty())
        continue;
      const auto damage = weapon.steps[0].damage * Fires(weapon, battle.rounds);
      all += damage;
      those += weapon.kind == (energy ? 1 : 2) ? damage : 0;
    }
    return all > 0 ? those / all : 1;
  }
  // How much of the battle, by its damage or by its rounds, the enemy was in the state these conditions need. How long
  // the crew's own states held is not known, so they count as always.
  inline double StateShare(const Battle& battle, const std::set<int32_t>& conditions, bool by_rounds = false)
  {
    constexpr int32_t kAny  = 247;
    double            share = 1, any = 0;
    int32_t           crew  = battle.states.enemy;
    for (const auto& [held, code, state] : {std::tuple{&battle.breached, 37, kBreached},
                                            std::tuple{&battle.burning, 38, kBurning}}) {
      if (held->by.empty())
        continue;
      const auto part = by_rounds ? static_cast<double>(held->rounds) / (held->rounds + held->open_rounds)
                                  : 1 - held->open_damage;
      any             = std::max(any, part);
      crew &= ~state;
      if (conditions.contains(code))
        share *= part;
    }
    return conditions.contains(kAny) && any > 0 && crew == 0 ? share * any : share;
  }
  // The part of the battle's damage something with these conditions has a hand in: that of its weapons, and only while
  // the enemy is in the state it needs.
  inline double WorkShare(const Battle& battle, const std::set<int32_t>& conditions)
  { return WeaponShare(battle, conditions) * StateShare(battle, conditions); }
  // The game's battle types against a hostile: the player attacks, or the hostile does.
  inline constexpr std::array<int32_t, 3> kHostileBattles{2, 5, 6};

  // Why something with these conditions does not work in this battle; null when it does. `ability` is null for a bonus.
  inline const char* Blocked(const std::set<int32_t>& conditions, int64_t faction, const Ability* ability,
                             const Battle& battle, const States& states)
  {
    const auto proven = [&](int32_t code) {
      return std::ranges::any_of(battle.seen,
                                 [&](const Seen& seen) { return seen.ability->conditions.contains(code); });
    };
    for (const auto& only : kElsewhere)
      if (conditions.contains(only.code) && !proven(only.code))
        return only.text;
    for (const auto code : conditions) {
      if (std::ranges::find(kHostile, code) != kHostile.end() || code == kHostileOrOutpost || code == kNoStation
          || code == kUnlessTal)
        continue;
      if (const auto state = std::ranges::find(kInStates, code, &InState::code); state != kInStates.end()) {
        const auto now = state->enemy ? states.enemy : states.own;
        if (state->state == 0 ? now == 0 : (now & state->state) == 0)
          return state->text;
      } else if (code >= 0 && code <= 3 && battle.ship && battle.ship->hull >= 0) {
        if (battle.ship->hull != code)
          return "anderer Schiffstyp";
      } else if (code == kNoSquadron) {
        if (std::ranges::any_of(kSquadrons, proven))
          return "nicht gegen Geschwader";
      } else if (code >= kEnemyType && code <= kEnemyType + 3 && battle.enemy_type >= 0) {
        if (battle.enemy_type != code - kEnemyType)
          return "nur gegen andere Schiffstypen";
      } else if (const auto grade = std::ranges::find(kGrades, code, &OfGrade::code);
                 grade != kGrades.end() && battle.ship && battle.ship->grade > 0) {
        if (battle.ship->grade < grade->grade)
          return "nur ab einem höheren Schiffsgrad";
      } else if (const auto of = std::ranges::find(kFactions, code, &OfFaction::code);
                 (of != kFactions.end() || code == kAnyFaction) && battle.ship && battle.ship->faction != 0) {
        if (of != kFactions.end() ? battle.ship->faction != of->faction
                                  : std::ranges::find(kFactions, battle.ship->faction, &OfFaction::faction)
                                        == kFactions.end())
          return "nur für Schiffe anderer Fraktionen";
      } else if ((code == kEnergy || code == kKinetic) && battle.ship
                 && std::ranges::any_of(battle.ship->weapons, [](const auto& weapon) { return weapon.kind != 0; })) {
        if (WeaponShare(battle, {code}) <= 0)
          return "nur für andere Waffen";
      } else if (code == kOfGroup && faction > 0 && faction == battle.enemy_faction) {
        continue;
      } else if (code == kOfGroup) {
        // The group is the same when the faction is, or a further condition of the same group's (the large codes).
        const bool group = std::ranges::any_of(battle.seen, [&](const Seen& seen) {
          return seen.ability == ability
                 || (seen.ability->conditions == conditions && seen.ability->faction == faction
                     && (faction > 0
                         || std::ranges::any_of(conditions, [](int32_t other) { return other > 1000; })));
        });
        if (!group)
          return "nur bestimmte Gegner";
        // It names the group with its further conditions together.
        return nullptr;
      } else if (!proven(code)) {
        return kUnclear;
      }
    }
    return nullptr;
  }

  // Whether a bonus for these battle types works against every hostile.
  inline bool AgainstHostiles(const std::vector<int32_t>& battle_types)
  {
    return battle_types.empty() || std::ranges::all_of(kHostileBattles, [&](int32_t type) {
             return std::ranges::find(battle_types, type) != battle_types.end();
           });
  }

  // Sums up the player's own bonuses of a kind that surely worked, those of the ship's tech included. Those from the
  // ship's launch are in the report's values already; `launch` picks them or the others.
  inline double Bonuses(const Player& player, const Battle& battle, int32_t modifier, int32_t operation, bool launch,
                        int32_t target = 1)
  {
    constexpr int32_t kOnLaunch = 24;
    double            sum       = 0;
    for (const auto* bonuses : {&player.bonuses, &battle.tech_bonuses})
      for (const auto& bonus : *bonuses)
        if (bonus.modifier == modifier && bonus.operation == operation && bonus.target == target
            && (bonus.trigger == kOnLaunch) == launch
            && AgainstHostiles(bonus.battle_types)
            && !Blocked(bonus.conditions, bonus.faction, nullptr, battle, {}))
          sum += bonus.value * WeaponShare(battle, bonus.conditions);
    return sum;
  }

  // The weapon damage bonuses the ship set out with, from the report's damage a round and what its weapons do without.
  inline double LaunchBonus(const battle_crew::Ship* ship, const battle_summary::ShipStats& stats)
  {
    double plain = 0;
    if (ship)
      for (const auto& weapon : ship->weapons)
        if (!weapon.steps.empty())
          plain += weapon.steps[0].damage / std::max(1, weapon.cool_down);
    const auto shown = plain * (1 + stats.crit_chance * stats.crit_damage);
    return shown > 0 ? std::max(0.0, stats.damage / shown - 1) : 0;
  }

  // What a captain's maneuver is worth on this bridge, by its values or its chances.
  inline double WithSynergy(const Bridge& bridge, const std::vector<double>& steps)
  {
    double      sum     = At(steps, 0);
    const auto* captain = bridge[0].officer;
    for (size_t i = 1; i < bridge.size(); ++i)
      if (const auto* other = bridge[i].officer; captain && other && captain->group != 0
                                                 && other->group == captain->group)
        sum += At(steps, other->kind == captain->kind ? 1 : 2);
    return sum;
  }

  inline constexpr int32_t kAnyState = 221;

  // How much an ability changes on average: its value times its chance; for a state only the chance.
  inline double Amount(const Ability& ability, double value, double chance)
  {
    chance = std::clamp(chance, 0.0, 1.0);
    return ability.modifier == kStatus || ability.modifier == kAnyState ? chance : value * chance;
  }
  // The game's triggers: the enemy's shield is gone, the ship's own is, hull or shield damage is taken, the ship hits,
  // is hit, hits critically (two of them), a round starts, the ship sets out, the battle starts.
  inline constexpr int32_t kEnemyShieldGone = 2, kShieldGone = 3, kHullHit = 6, kShieldHit = 7, kHitting = 10,
                           kGettingHit = 13, kCritical = 16, kCriticalToo = 17, kRoundStart = 18, kSetOut = 24,
                           kBattleStart = 25;
  // The rating of a state takes it to last this many rounds.
  inline constexpr double kStateRounds = 3;

  inline bool Triggered(const Ability& ability, std::initializer_list<int32_t> triggers)
  { return std::ranges::find(triggers, ability.trigger) != triggers.end(); }

  // Whether an ability gets stronger as the battle goes on, by its trigger or by its text. By how much the data does
  // not tell: what is calculated is what it does once.
  inline bool Grows(const Ability& ability)
  {
    if (ability.modifier == kStatus || ability.modifier == kAnyState)
      return false;
    // Repairs of several rounds side by side are each a round's own.
    const bool repairs = ability.modifier == 16 || ability.modifier == 17 || ability.modifier == 225;
    return Triggered(ability, {kHullHit, kShieldHit, kHitting, kGettingHit, kCritical, kCriticalToo})
           || (ability.trigger == kRoundStart && ability.rounds > 1 && !repairs)
           || ability.text.contains("umulativ");
  }

  // Why an ability never came to work in this battle by when it does; null when it did or that is not known.
  inline const char* TooLate(const Battle& battle, const Ability& ability)
  {
    if (std::ranges::any_of(battle.seen, [&](const Seen& seen) { return seen.ability == &ability; }))
      return nullptr;
    const auto held = [&](size_t side) {
      return battle.summary->sides[side].shield > 0 && battle.summary->sides[side].shield_left > 0;
    };
    if (ability.trigger == kShieldGone && held(0))
      return "erst wenn dein Schild bricht";
    if (ability.trigger == kEnemyShieldGone && held(1))
      return "erst ohne Schild des Gegners";
    return nullptr;
  }

  // The part of the battle in which an ability works that lasts only its first rounds: of the damage dealt for what
  // changes that, of the rounds for everything else.
  inline double TimeShare(const Battle& battle, const Ability& ability)
  {
    if (ability.rounds <= 0 || ability.rounds >= battle.rounds || !Triggered(ability, {kSetOut, kBattleStart}))
      return 1;
    const auto effect  = EffectOf(ability);
    const auto& rounds = battle.summary->hull_by_round;
    double     all = 0, first = 0;
    for (size_t i = 0; i < rounds.size() && i < static_cast<size_t>(battle.rounds); ++i) {
      all += rounds[i];
      first += i < static_cast<size_t>(ability.rounds) ? rounds[i] : 0;
    }
    return (effect == Effect::kDamage || effect == Effect::kIsolytic || effect == Effect::kInfusion) && all > 0
               ? first / all : static_cast<double>(ability.rounds) / battle.rounds;
  }

  // How likely it is in a round that a state holds that an ability brings about with this chance.
  inline double Holds(const Battle& battle, const Ability& ability, double chance)
  {
    const auto rounds = std::max(1, battle.rounds);
    const auto lasts  = std::max(1, ability.rounds);
    const auto once   = 1 - std::clamp(chance, 0.0, 1.0);
    const auto often  = [&](double times) { return 1 - std::pow(once, std::max(1.0, times) * lasts); };
    if (Triggered(ability, {kHitting, kCritical, kCriticalToo}))
      return often(static_cast<double>(battle.summary->hits_out) / rounds);
    if (Triggered(ability, {kHullHit, kShieldHit, kGettingHit}))
      return often(static_cast<double>(battle.summary->hits_in) / rounds);
    if (Triggered(ability, {kSetOut, kBattleStart}))
      return (1 - once) * std::min(1.0, static_cast<double>(lasts) / rounds);
    return often(1);
  }

  // How much an officer's ability changes on average over this battle.
  inline double Working(const Battle& battle, const Ability& ability, double value, double chance)
  {
    if (ability.modifier == kStatus && ability.rounds > 0)
      return Holds(battle, ability, chance) / kStateRounds;
    return Amount(ability, value, chance) * TimeShare(battle, ability);
  }

  // What changes armor, shield deflection and dodge, and the piercing against each of them; one alone or all three.
  inline constexpr std::array<int32_t, 3> kDefenses{12, 13, 11}, kPiercing{7, 8, 6};
  inline constexpr int32_t                kAllDefenses = 73, kAllPiercing = 74;

  // Which of the three a defense or the piercing against it is about.
  inline std::array<bool, 3> Defenses(int32_t modifier)
  {
    std::array<bool, 3> touched{};
    for (size_t i = 0; i < touched.size(); ++i)
      touched[i] = modifier == kDefenses[i] || modifier == kPiercing[i] || modifier == kAllDefenses
                   || modifier == kAllPiercing;
    return touched;
  }

  inline Gain None(std::string brief, std::string reason)
  { return {.brief = std::move(brief), .reason = std::move(reason)}; }
  inline Gain MoreDamage(std::string brief, std::string reason = {})
  { return {.more_damage = true, .brief = std::move(brief), .reason = std::move(reason)}; }
  inline Gain MoreProtection(std::string brief, std::string reason = {})
  { return {.more_protection = true, .brief = std::move(brief), .reason = std::move(reason)}; }

  // "+7,6 %" of a factor. Rounded down as the holodeck's totals are, so that +24,7 % and 124,7 % go together.
  inline std::string Share(double factor)
  { return (factor < 1 ? "" : "+") + Value(std::floor(factor * 1000 + 1e-6) / 1000 - 1, true); }

  inline constexpr const char* kHardly = "bringt hier kaum etwas";

  // A gain by a number that is at most this; nothing when it is too small to show.
  inline Gain Damage(double factor, std::string reason, bool at_most = true)
  {
    Gain gain{.damage = std::max(0.0, factor), .at_most = at_most, .reason = std::move(reason)};
    if (std::abs(factor - 1) < 0.001)
      return None(kHardly, "bringt hier weniger als 0,1 %");
    return gain;
  }
  // More than ten times as much is no number anyone needs.
  inline constexpr double kMostProtection = 10;
  // So many points of the Apex Barrier halve what gets through.
  inline constexpr double kApexPoints = 10000;
  inline Gain Protection(double factor, std::string reason, bool at_most = true)
  {
    if (std::abs(factor - 1) < 0.001)
      return None(kHardly, "bringt hier weniger als 0,1 %");
    return {.protection = std::clamp(factor, 1 / kMostProtection, kMostProtection), .at_most = at_most,
            .reason = std::move(reason)};
  }

  // The tech that was on the ship: what is on it today, unless the report has another of the same slot at work.
  inline std::vector<const battle_crew::Tech*> TechOf(const Summary& summary, const Player& player,
                                                      const battle_crew::Ship* ship)
  {
    std::vector<const battle_crew::Tech*> list;
    for (const auto& tech : player.tech)
      if (std::ranges::any_of(summary.tech, [&](const auto& name) { return Plain(name) == Plain(tech.name); }))
        list.push_back(&tech);
    for (const auto& tech : player.tech)
      if (ship && ship->id != 0 && tech.ship == ship->id
          && std::ranges::none_of(list, [&](const auto* other) { return other->slot == tech.slot; }))
        list.push_back(&tech);
    return list;
  }

  // The rounds and the damage in which the state a tech brings about did not hold, by when the report has it at work.
  inline Held HeldBy(const Summary& summary, const Battle& battle, const battle_crew::Tech& tech, int32_t lasts)
  {
    Held       held;
    const auto fired = std::ranges::find_if(summary.fired, [&](const auto& one)
                                            { return Plain(one.figure) == Plain(tech.name); });
    if (fired == summary.fired.end() || fired->rounds.empty() || battle.rounds <= 0)
      return held;
    double open = 0, all = 0;
    for (int32_t round = 1; round <= battle.rounds; ++round) {
      const auto i      = static_cast<size_t>(round) - 1;
      const auto damage = i < summary.hull_by_round.size() ? summary.hull_by_round[i] : 0;
      const bool holds  = std::ranges::any_of(fired->rounds, [&](int32_t start)
                                              { return start <= round && round < start + std::max(1, lasts); });
      all += damage;
      open += holds ? 0 : damage;
      (holds ? held.rounds : held.open_rounds) += 1;
    }
    held.by          = Plain(tech.name);
    held.open_damage = all > 0 ? open / all : static_cast<double>(held.open_rounds) / battle.rounds;
    return held;
  }

  // The game's trigger at the start of every round, and the modifiers that restore the shield and make it larger.
  inline constexpr int32_t kEachRound = 18, kShieldRepair = 16, kShieldMost = 60;

  // Takes what the crew and the tech restored out of the report's shield.
  inline void ReadShield(Battle& battle, const Summary& summary, const Player& player)
  {
    const auto& own    = summary.sides[0];
    const auto  rounds = std::max<int32_t>(1, summary.rounds);
    battle.own_shield  = own.shield;
    double all         = Bonuses(player, battle, kShieldRepair, kShare, false) * rounds;
    for (const auto& fired : summary.fired) {
      const auto* officer = Find(player.officers, fired.figure);
      if (!officer)
        continue;
      for (const auto* ability : {&officer->maneuver, &officer->bridge, &officer->below}) {
        if (ability->name.empty() || Plain(ability->name) != Plain(fired.ability))
          continue;
        if (ability->modifier == kShieldRepair && ability->target != kEnemy) {
          const auto value = battle_summary::detail::Real(fired.value);
          // Some restore by the officers' values, or not every round.
          if (ability->operation != kShare || ability->trigger != kEachRound || !value)
            return;
          all += *value * static_cast<double>(fired.rounds.empty() ? static_cast<size_t>(fired.count)
                                                                   : fired.rounds.size());
        }
        break;
      }
    }
    battle.own_shield   = own.shield / (1 + std::max(0.0, all));
    battle.restored     = std::max(0.0, all) / rounds;
    battle.shield_known = own.shield > 0;
  }

  // Puts what the ship's tech did into the battle: its bonuses, and the states the report shows it brought about.
  inline void AddTech(Battle& battle, const Summary& summary, const Player& player)
  {
    // Every round's start: what lasts a round only is there all the time then.
    constexpr int32_t kEveryRound = 18;
    battle.tech                   = TechOf(summary, player, battle.ship);
    for (const auto* tech : battle.tech)
      for (const auto& effect : tech->effects) {
        const auto& ability = effect.ability;
        if (ability.modifier == kStatus) {
          if (ability.target != kEnemy || Blocked(ability.conditions, ability.faction, nullptr, battle, battle.states))
            continue;
          // Where the crew did it as well, how long is not known.
          auto* held = (battle.states.enemy & ability.state) != 0 ? nullptr
                       : ability.state == kBreached              ? &battle.breached
                       : ability.state == kBurning               ? &battle.burning
                                                                 : nullptr;
          if (!held)
            continue;
          *held = HeldBy(summary, battle, *tech, effect.rounds);
          if (held->rounds > 0)
            battle.states.enemy |= ability.state;
          else
            *held = {};
          continue;
        }
        const auto value = At(ability.values, tech->level - 1)
                           * (ability.chances.empty() ? 1 : std::clamp(At(ability.chances, tech->level - 1), 0.0, 1.0));
        if (value == 0 || (effect.rounds > 0 && ability.trigger != kEveryRound))
          continue;
        battle.tech_bonuses.push_back({.modifier     = ability.modifier,
                                       .operation    = ability.operation,
                                       .target       = ability.target,
                                       .trigger      = ability.trigger,
                                       .faction      = ability.faction,
                                       .conditions   = ability.conditions,
                                       .battle_types = effect.battle_types,
                                       .value        = value});
      }
  }

  // Whether the battle had this state because of this very ability below deck: then it is no reason that the ability
  // does nothing.
  inline bool BroughtBelow(const Battle& battle, const Ability& ability)
  {
    return ability.modifier == kStatus && std::ranges::any_of(battle.seen, [&](const Seen& seen) {
             return seen.ability == &ability && seen.ability == &seen.officer->below;
           });
  }

  // Whether others of the crew brought the same state about.
  inline bool CrewBrings(const Battle& battle, const Ability& ability)
  {
    return std::ranges::any_of(battle.seen, [&](const Seen& seen) {
      return seen.ability != &ability && seen.ability->modifier == kStatus && seen.ability->target == ability.target
             && (seen.ability->state & ability.state) != 0;
    });
  }

  // How long the ship's tech kept the enemy in a state that the crew brought about as well.
  inline Held TechHeld(const Battle& battle, int32_t state)
  {
    for (const auto* tech : battle.tech)
      for (const auto& effect : tech->effects)
        if (effect.ability.modifier == kStatus && effect.ability.target == kEnemy
            && (effect.ability.state & state) != 0
            && !Blocked(effect.ability.conditions, effect.ability.faction, nullptr, battle, battle.states))
          if (auto held = HeldBy(*battle.summary, battle, *tech, effect.rounds); held.rounds > 0)
            return held;
    return {};
  }
} // namespace detail

// The ship's tech as a sentence, with how long its states held; empty for none.
inline std::string TechText(const Battle& battle)
{
  std::string text;
  for (const auto* tech : battle.tech) {
    const auto name = detail::Plain(tech->name);
    text += (text.empty() ? "" : ", ") + name;
    for (const auto& [held, what] : {std::pair{&battle.breached, "Hüllenbruch"}, std::pair{&battle.burning, "Brand"}})
      if (held->by == name)
        text += std::string(" (") + what + " in " + std::to_string(held->rounds) + " von "
                + std::to_string(battle.rounds) + " Runden)";
  }
  return text.empty() ? text : "Die Technologie deines Schiffs ist eingerechnet: " + text + ".";
}

inline Battle Read(const Summary& summary, const Player& player)
{
  using namespace detail;
  Battle      battle{.summary = &summary, .seen = SeenIn(summary, player.officers)};
  const auto& dealt = summary.table_dealt;
  const auto& taken = summary.table_taken;
  const auto& own   = summary.sides[0];
  const auto& enemy = summary.sides[1];
  battle.infusion   = Hull(dealt) > 0 && dealt.infusion.hull >= Hull(dealt) * 0.95 && dealt.standard.raw > 0;
  battle.destroyed  = own.hull > 0 && own.hull_left <= 0 && taken.decays == 0;
  battle.worn       = battle.destroyed ? 1 : own.hull > 0 ? Hull(taken) / own.hull : 0;
  battle.rounds     = taken.decays > 0 ? taken.decay_round - 1 : summary.rounds;
  battle.ship       = FindShip(player.ships, own.ship, own.ship_level);
  if (const auto hull = player.hulls.find(summary.enemy_hull); hull != player.hulls.end()) {
    battle.enemy_faction = hull->second.faction;
    battle.enemy_type    = hull->second.type;
  }
  for (const auto& seen : battle.seen)
    if (seen.ability->modifier == kStatus && seen.ability == &seen.officer->below)
      (seen.ability->target == kEnemy ? battle.states.enemy : battle.states.own) |= seen.ability->state;
  AddTech(battle, summary, player);

  // Without the report's damage, what the active bonuses alone gave the ship when it set out.
  battle.weapons  = 1 + std::max(LaunchBonus(battle.ship, own.stats), Bonuses(player, battle, 2, kShare, true))
                    + Bonuses(player, battle, 2, kShare, false);
  battle.cascade  = 1 + Bonuses(player, battle, kIsolytic, kShare, true)
                    + Bonuses(player, battle, kIsolytic, kShare, false);
  battle.isolytic = 1 + Bonuses(player, battle, kIsolytic, kAdd, true)
                    + Bonuses(player, battle, kIsolytic, kAdd, false);
  battle.hull     = 1 + Bonuses(player, battle, 61, kShare, true) + Bonuses(player, battle, 61, kShare, false);
  battle.shield   = 1 + Bonuses(player, battle, 60, kShare, true) + Bonuses(player, battle, 60, kShare, false);
  const auto both = [&](int32_t modifier)
  { return Bonuses(player, battle, modifier, kShare, true) + Bonuses(player, battle, modifier, kShare, false); };
  for (size_t i = 0; i < battle.piercing.size(); ++i) {
    battle.piercing[i] = 1 + both(kPiercing[i]) + both(kAllPiercing);
    battle.defenses[i] = 1 + both(kDefenses[i]) + both(kAllDefenses);
  }
  // The shredder is on the enemy.
  battle.shredder = Bonuses(player, battle, kApexShredder, kAdd, true, kEnemy)
                    + Bonuses(player, battle, kApexShredder, kAdd, false, kEnemy);
  battle.barrier  = (Bonuses(player, battle, kApexBarrier, kAdd, true)
                    + Bonuses(player, battle, kApexBarrier, kAdd, false)) / kApexPoints;
  for (const auto& seen : battle.seen) {
    if (seen.ability->operation != kAdd)
      continue;
    const auto value = At(seen.ability->values, seen.ability == &seen.officer->maneuver ? 0 : seen.officer->rank);
    if (seen.ability->modifier == kApexShredder)
      battle.shredder += value;
    else if (seen.ability->modifier == kApexBarrier)
      battle.barrier += value / kApexPoints;
  }
  const auto hits = summary.hits_in - taken.decays;
  battle.crits    = summary.hits_out > 0 ? static_cast<double>(summary.crits_out) / summary.hits_out : 0;
  battle.crits_in = hits > 0 ? static_cast<double>(summary.crits_in) / hits : 0;
  // Every ship's critical hits do half as much again without any bonus.
  battle.crit     = std::max(1.5, own.stats.crit_damage) + Bonuses(player, battle, 10, kAdd, false);
  battle.crit_in  = std::max(1.5, enemy.stats.crit_damage);
  ReadShield(battle, summary, player);
  return battle;
}

// What it is worth that this ability's amount goes from `before` to `after`. The polaron mitigation and, where infusion
// decides, the capacitors are not for this: those of the whole crew work together.
inline Gain Worth(const Battle& battle, const Ability& ability, double before, double after)
{
  using namespace detail;
  const auto& summary   = *battle.summary;
  const auto& own       = summary.sides[0];
  const auto& enemy     = summary.sides[1];
  const auto& dealt     = summary.table_dealt;
  const auto& taken     = summary.table_taken;
  const auto  change    = after - before;
  const auto  modifier  = ability.modifier;
  const auto  operation = ability.operation;
  const bool  on_enemy  = ability.target == kEnemy;
  const auto  is        = [&](std::initializer_list<int32_t> modifiers)
  { return std::ranges::find(modifiers, modifier) != modifiers.end(); };
  const bool  piercing  = is({6, 7, 8, 74});
  const bool  defenses  = is({11, 12, 13, 73});

  // The parts of what reached the hulls.
  const auto hull_out = std::max(1e-9, Hull(dealt));
  const auto hull_in  = Hull(taken);
  const auto both_in  = taken.standard.hull + taken.isolytic.hull;
  const auto unhurt   = [&] { return None("Schutz war nicht nötig", "deine Hülle blieb heil"); };
  // The hull damage taken without `amount` of it.
  const auto without  = [&](double amount) {
    return amount < hull_in * (1 - 1 / kMostProtection) ? hull_in / (hull_in - amount) : kMostProtection;
  };

  // --- Damage ---
  if (is({2, 3, 9, 10}) && !on_enemy) {
    if (modifier == 2 && operation == kShare)
      return Damage(1 + change / battle.weapons,
                    "du hast schon mindestens +" + Value(battle.weapons - 1, true) + " Waffenschaden");
    if (modifier == 2)
      return MoreDamage("fester Zuschlag", "fester Zuschlag nach den Offizierswerten");
    if (modifier == 3 && operation == kShare)
      return Damage(1 + change, "mehr Schüsse");
    if (modifier == 3 && operation == kAdd) {
      double now = 0, then = 0;
      if (battle.ship)
        for (const auto& weapon : battle.ship->weapons)
          if (!weapon.steps.empty()) {
            const auto damage = weapon.steps[0].damage * Fires(weapon, battle.rounds);
            now += damage;
            then += damage * (1 + change / std::max(1, weapon.shots));
          }
      return Damage(now > 0 ? then / now : 1 + change, "mehr Schüsse");
    }
    const auto average = 1 - battle.crits + battle.crits * battle.crit;
    if (modifier == 9 && operation == kAdd) {
      if (battle.crits >= 0.995 && change > 0)
        return None("triffst immer kritisch", "du triffst schon immer kritisch");
      const auto crits = std::clamp(battle.crits + change, 0.0, 1.0);
      return Damage((1 - crits + crits * battle.crit) / average,
                    std::to_string(std::llround(battle.crits * 100)) + " % deiner Treffer waren kritisch", false);
    }
    if (modifier == 10) {
      if (battle.crits <= 0)
        return None("du triffst nie kritisch", "in diesem Kampf war kein Treffer kritisch");
      // Whatever way the game counts it, it adds to the critical damage there is: with 1,868 % of it, 25 % more was
      // 1.4 % more damage in two reports of the same battle.
      return Damage(1 + battle.crits * change / average,
                    "ein kritischer Treffer macht schon mindestens " + Value(battle.crit, true));
    }
  }
  if ((piercing && !on_enemy) || (defenses && on_enemy)) {
    if (battle.infusion)
      return None("Infusion umgeht Schutz", "deine Infusion geht am Schutz des Gegners ohnehin vorbei");
    const auto share     = dealt.standard.hull / hull_out;
    const auto mitigated = dealt.standard.raw > 0 ? summary.dealt.mitigated / dealt.standard.raw : 0;
    if (mitigated >= 0.999)
      return None("Gegner hält alles ab", "Standardschaden kommt bei diesem Gegner nie durch");
    if (share < 0.005)
      return None("trifft nicht die Hülle", "dein Standardschaden erreicht die Hülle nicht");
    const auto& mine = own.stats;
    if (mine.armor_piercing <= 0 || mine.shield_piercing <= 0 || mine.accuracy <= 0)
      return MoreDamage("mehr Durchschlag");
    const Ratios ratios{enemy.stats.armor / mine.armor_piercing, enemy.stats.deflection / mine.shield_piercing,
                        enemy.stats.dodge / mine.accuracy};
    const auto   touched = Defenses(modifier);
    const auto   at      = [&](double amount) {
      Ratios times{1, 1, 1};
      for (size_t i = 0; i < times.size(); ++i)
        if (touched[i])
          times[i] = on_enemy ? std::max(0.0, 1 - amount) : 1 / std::max(0.01, 1 + amount / battle.piercing[i]);
      return Through(ratios, mitigated, times, -1);
    };
    // A share of the officers' values: how much is not known, but not even everything helps where the enemy's
    // defenses are far beyond.
    if (operation != kShare && operation != 4)
      return at(on_enemy ? 0.99 : 99) - 1 < 0.0005 ? None("Gegner zu stark gepanzert",
                                                         "der Schutz des Gegners ist dafür viel zu hoch")
                                                   : MoreDamage("mehr Durchschlag");
    const auto times = change >= 0 ? at(change) : 1 / at(-change);
    if (std::abs(times - 1) < 0.0005)
      return None("Gegner zu stark gepanzert", "der Schutz des Gegners ist dafür viel zu hoch");
    return Damage(Part(share, times), "mehr Standardschaden kommt durch");
  }
  if (modifier == kIsolytic && !on_enemy) {
    const auto share = dealt.isolytic.hull / hull_out;
    if (dealt.isolytic.raw <= 0)
      return MoreDamage("neuer Schaden", "isolytischer Schaden käme neu hinzu");
    if (share < 0.005)
      return None("trifft nicht die Hülle", "dein isolytischer Schaden erreicht die Hülle nicht");
    // A hit with its isolytic part: standard × (1 + isolytic) × (1 + cascade).
    const auto pool   = operation == kShare ? battle.cascade : battle.isolytic;
    const auto raw    = dealt.standard.raw > 0 ? dealt.isolytic.raw / dealt.standard.raw : 0;
    const auto better = raw > 0 ? ((1 + raw) * (pool + change) / pool - 1) / raw : 1 + change / pool;
    return Damage(Part(share, better), Value(share, true) + " deines Schadens war isolytisch");
  }
  if (modifier == kApexShredder) {
    if (battle.infusion || summary.dealt.apex <= 0)
      return None(battle.infusion ? "Infusion umgeht Schutz" : "keine Apex-Barriere",
                  battle.infusion ? "deine Infusion geht an der Apex-Barriere ohnehin vorbei"
                                  : "der Gegner hatte keine Apex-Barriere");
    const auto through = dealt.standard.Through() + dealt.isolytic.Through();
    const auto barrier = through > 0 ? summary.dealt.apex / through : 0;
    const auto share   = (dealt.standard.hull + dealt.isolytic.hull) / hull_out;
    // The enemy's barrier counts by 1 + all shredders together. The one measured has the player's own in it already.
    const auto more    = std::max(0.01, (1 + battle.shredder + change) / (1 + battle.shredder));
    return Damage(Part(share, (1 + barrier) / (1 + barrier / more)),
                  "schwächt die Apex-Barriere des Gegners");
  }
  if (modifier == 76 && on_enemy) {
    const auto hull    = dealt.standard.hull + dealt.isolytic.hull;
    const auto through = dealt.standard.Through() + dealt.isolytic.Through();
    if (battle.infusion || hull >= through * 0.995)
      return None(battle.infusion ? "Infusion umgeht Schild" : "Schild hielt nichts ab",
                  battle.infusion ? "deine Infusion geht am Schild ohnehin vorbei"
                                  : "der Schild des Gegners hielt nichts ab");
    const auto part = hull / through;
    const auto now  = std::clamp(operation == 4 ? 1 - (1 - part) * (1 - change) : part + change, 0.0, 1.0);
    return Damage(part > 0 ? Part(hull / hull_out, now / part) : 1, "mehr geht am Schild vorbei auf die Hülle");
  }
  if (modifier == kInfusion) {
    if (operation != kAdd)
      return None("keine Infusion", "ohne Infusionsschaden gibt es nichts zu verstärken");
    return Damage(1 + dealt.standard.raw * change / 100000 / hull_out, "Infusion käme neu hinzu");
  }
  if (modifier == kStatus && on_enemy) {
    // The amounts are for a state that holds three rounds. Those of officers who bring one about for longer or less
    // long are scaled to it.
    constexpr double kLasts = kStateRounds;
    // An officer below deck who brought it about is weighed against the battle without them.
    const bool       below  = BroughtBelow(battle, ability);
    const auto       held   = below ? TechHeld(battle, ability.state)
                              : ability.state == kBurning ? battle.burning : battle.breached;
    const bool       there  = below ? CrewBrings(battle, ability) || (!held.by.empty() && held.open_rounds == 0)
                                    : (battle.states.enemy & ability.state) != 0 && held.open_rounds == 0;
    // Where it needs another state itself, no longer than that one held.
    const auto       share  = StateShare(battle, ability.conditions, ability.state == kBurning);
    const auto       active = [&](double chance) { return std::min(share, chance * kLasts); };
    // What the state makes of the damage against what it made of it in the battle.
    const auto       times  = [&](double more) { return (1 + active(after) * more) / (1 + active(before) * more); };
    // Where the ship's tech does the same, only the rounds without it are left.
    const auto       only   = [&] {
      return held.by.empty() ? std::string()
                             : ", und " + held.by + " sorgte dafür schon in " + std::to_string(held.rounds) + " von "
                                   + std::to_string(battle.rounds) + " Runden";
    };
    if (ability.state == kBurning) {
      if (there)
        return None("Gegner brennt schon",
                    held.by.empty() ? "der Gegner brennt schon" : held.by + " setzt den Gegner schon in Brand");
      const auto rounds = held.by.empty() ? battle.rounds : held.open_rounds;
      return Damage(times(rounds * 0.01 * enemy.hull / hull_out),
                    "Brand kostet den Gegner 1 % Hülle je Runde" + only());
    }
    if (ability.state == kBreached) {
      if (there)
        return None("Hülle ist schon offen", held.by.empty() ? "der Gegner hat schon einen Hüllenbruch"
                                                             : held.by + " bricht die Hülle des Gegners schon auf");
      const auto average = 1 - battle.crits + battle.crits * battle.crit;
      const auto more    = held.open_damage * battle.crits * battle.crit * 0.5 / average;
      return Damage(times(more), "Hüllenbruch verstärkt kritische Treffer um die Hälfte" + only());
    }
    return MoreProtection("schwächt den Gegner");
  }
  if (modifier == kStatus && !on_enemy && ability.state == kMorale) {
    // All piercing is a tenth more while it holds, after every other bonus.
    constexpr double kMoralePiercing = 1.1;
    if (BroughtBelow(battle, ability) ? CrewBrings(battle, ability) : (battle.states.own & kMorale) != 0)
      return None("Moral ist schon da", "dein Schiff hat schon Moral");
    if (battle.infusion)
      return None("Infusion umgeht Schutz", "deine Infusion geht am Schutz des Gegners ohnehin vorbei");
    const auto share     = dealt.standard.hull / hull_out;
    const auto mitigated = dealt.standard.raw > 0 ? summary.dealt.mitigated / dealt.standard.raw : 0;
    if (share < 0.005)
      return None("trifft nicht die Hülle", "dein Standardschaden erreicht die Hülle nicht");
    const auto& mine = own.stats;
    if (mine.armor_piercing <= 0 || mine.shield_piercing <= 0 || mine.accuracy <= 0)
      return MoreDamage("mehr Durchschlag", "Moral erhöht deinen Durchschlag um 10 %");
    const Ratios ratios{enemy.stats.armor / mine.armor_piercing, enemy.stats.deflection / mine.shield_piercing,
                        enemy.stats.dodge / mine.accuracy};
    // What the enemy took off had the morale in it already when that goes.
    const auto   times  = change > 0 ? 1 / kMoralePiercing : kMoralePiercing;
    const auto   better = Through(ratios, mitigated, {times, times, times}, -1);
    if (std::abs(better - 1) < 0.0005)
      return None("Gegner zu stark gepanzert", "der Schutz des Gegners ist für 10 % mehr Durchschlag viel zu hoch");
    const auto most   = StateShare(battle, ability.conditions);
    const auto active = [&](double chance) { return std::min(most, chance * kStateRounds); };
    return Damage(Part(share * std::abs(active(after) - active(before)), better),
                  "Moral erhöht deinen Durchschlag um 10 %");
  }
  if (modifier == kStatus && !on_enemy)
    return MoreDamage("hilft nur Kombos", "hilft nur Offizieren, die diesen Zustand brauchen");

  // --- Protection ---
  if (hull_in <= 0 && EffectOf(ability) == Effect::kProtection)
    return unhurt();
  if (is({9, 10}) && on_enemy) {
    const auto average = 1 - battle.crits_in + battle.crits_in * battle.crit_in;
    if (battle.crits_in <= 0)
      return None("Gegner trifft nie krit.", "der Gegner traf in diesem Kampf nie kritisch");
    double now = average;
    if (modifier == 9 && operation == 2) {
      const auto crits = std::clamp(battle.crits_in - change, 0.0, 1.0);
      now              = 1 - crits + crits * battle.crit_in;
    } else {
      const auto less = operation == 4 ? battle.crit_in * change : change;
      now             = average - battle.crits_in * std::min(less, battle.crit_in - 1);
    }
    return Protection(average / std::max(1e-9, now), "der Gegner trifft seltener oder schwächer kritisch");
  }
  if ((defenses && !on_enemy) || (piercing && on_enemy)) {
    const auto share     = taken.standard.hull / hull_in;
    const auto mitigated = taken.standard.raw > 0 ? summary.taken.mitigated / taken.standard.raw : 0;
    if (share < 0.005)
      return None("hier kein Standardschaden", "der Schaden an deiner Hülle war kein Standardschaden");
    const auto& theirs = enemy.stats;
    if (theirs.armor_piercing <= 0 || theirs.shield_piercing <= 0 || theirs.accuracy <= 0
        || (operation != kShare && operation != 4))
      return MoreProtection("mehr Panzerung", "mehr Panzerung nach den Offizierswerten");
    const Ratios ratios{own.stats.armor / theirs.armor_piercing, own.stats.deflection / theirs.shield_piercing,
                        own.stats.dodge / theirs.accuracy};
    const auto   touched = Defenses(modifier);
    const auto   at      = [&](double amount) {
      Ratios times{1, 1, 1};
      for (size_t i = 0; i < times.size(); ++i)
        if (touched[i])
          times[i] = on_enemy ? 1 / std::max(0.01, 1 - amount) : 1 + amount / battle.defenses[i];
      return Through(ratios, mitigated, times, battle.ship ? battle.ship->hull : -1);
    };
    const auto times = change >= 0 ? at(change) : 1 / at(-change);
    if (std::abs(times - 1) < 0.0005)
      return None("Schutz schon am Limit", "deine Panzerung hält schon so viel ab, wie sie kann");
    return Protection(1 / Part(share, times), "weniger Standardschaden kommt durch");
  }
  if (modifier == kIsolyticShield && !on_enemy) {
    const auto share = taken.isolytic.hull / hull_in;
    if (taken.isolytic.raw <= 0 || share < 0.005)
      return None("kein isolyt. Schaden", "isolytischer Schaden tat deiner Hülle hier nichts");
    // Of isolytic damage 1 / (1 + defense) gets through.
    const auto through = std::clamp(1 - summary.taken.isolytic_blocked / taken.isolytic.raw, 1e-6, 1.0);
    const auto defense = 1 / through;
    return Protection(1 / Part(share, defense / std::max(1.0, defense + change)),
                      Value(share, true) + " des Schadens an deiner Hülle war isolytisch", false);
  }
  if (modifier == kApexBarrier && !on_enemy) {
    const auto share = both_in / hull_in;
    if (share < 0.005)
      return None("hält hier nichts ab", "die Apex-Barriere hilft nicht gegen den Schaden dieses Gegners");
    const auto through = taken.standard.Through() + taken.isolytic.Through();
    const auto barrier = 1 + (through > 0 ? summary.taken.apex / through : 0);
    // The enemy's shredder left only the measured part of the player's own barrier, and leaves as little of what is
    // added.
    const auto shred   = barrier > 1 ? std::max(1.0, battle.barrier / (barrier - 1)) : 1;
    const auto more    = operation == kShare ? (barrier - 1) * change : change / kApexPoints / shred;
    return Protection(1 / Part(share, barrier / std::max(1.0, barrier + more)), "stärkere Apex-Barriere");
  }
  if (modifier == 76 && !on_enemy) {
    const auto through = taken.standard.Through() + taken.isolytic.Through();
    if (both_in <= 0 || own.shield <= 0)
      return None("hält hier nichts ab", "der Schild hilft nicht gegen den Schaden dieses Gegners");
    const auto part = both_in / through;
    return Protection(1 / Part(both_in / hull_in, std::clamp(part - change, 0.0, 1.0) / part),
                      "mehr Schaden geht in den Schild");
  }
  if (modifier == 61 && !on_enemy && operation == kShare)
    return Protection(1 + change / battle.hull,
                      "du hast schon mindestens +" + Value(battle.hull - 1, true) + " Hülle");
  if (is({16, 60}) && !on_enemy && operation == kShare) {
    if (own.shield_left > 0 || both_in <= 0)
      return None("dein Schild hielt", own.shield_left > 0 ? "dein Schild hielt ohnehin bis zum Schluss"
                                                          : "der Schild hilft nicht gegen den Schaden dieses Gegners");
    const auto more = modifier == 60 ? own.shield * change / battle.shield
                                     : battle.own_shield * change * battle.rounds;
    return change >= 0 ? Protection(without(std::min(more, both_in)), "dein Schild fängt mehr ab")
                       : Protection(hull_in / (hull_in - more), "dein Schild fängt weniger ab");
  }
  if ((modifier == 17 || modifier == 225) && !on_enemy && operation == kShare) {
    const auto more = modifier == 17 ? own.hull * change * battle.rounds : hull_in * change;
    return change >= 0 ? Protection(without(more), "repariert deine Hülle jede Runde")
                       : Protection(hull_in / (hull_in - more), "weniger Reparatur jede Runde");
  }
  if (is({16, 17, 225}) && !on_enemy)
    return MoreProtection("repariert jede Runde", "repariert nach den Offizierswerten");
  if (modifier == 2 && on_enemy)
    return MoreProtection("senkt Gegnerschaden");
  if (is({3, 5}) && on_enemy)
    return MoreProtection("stoppt Gegnerwaffen");
  if (modifier == kIsolytic && on_enemy)
    return MoreProtection("senkt isolyt. Schaden");
  if (is({16, 17, 60, 61}) && on_enemy)
    return MoreDamage("schwächt den Gegner");
  if (is({56, 57, 58, 59}))
    return modifier == 56 ? MoreDamage("nur Offizierswerte", "hebt nur die Offizierswerte")
                          : MoreProtection("nur Offizierswerte", "hebt nur die Offizierswerte");
  return MoreDamage("Sondereffekt");
}
} // namespace battle_effects
