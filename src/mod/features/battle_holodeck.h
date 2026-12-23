#pragma once

// The battle advisor's holodeck: a battle against a hostile once more with another bridge, other ranks or a further
// upgraded ship. For a lost one it says whether that would have won it, for a won one whether it would have cost less
// hull or fewer rounds. It calculates what follows from the report and the
// player's own bonuses, says so where a number is only the most it can be, and names what it leaves out. Works from the
// battle's summary and the data of the officers, ships and bonuses alone, without touching the game, so it can be
// tested. Nothing here changes the player's crew. German text.

#include "features/battle_crew.h"
#include "features/battle_effects.h"
#include "features/battle_ship.h"
#include "features/battle_summary.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace battle_holodeck
{
using battle_crew::Certainty;
using battle_crew::Outcome;
using battle_crew::Player;
using battle_summary::Summary;

struct Seat {
  // Without soft hyphens; empty for a free seat.
  std::string officer;
  // A place in the officer's ranks.
  int32_t     rank = -1;

  bool operator==(const Seat&) const = default;
};

// What the player set up: the captain first.
struct Program {
  std::array<Seat, 3> seats;
  // The tier all of the ship's weapons are on; 0 for the ship as it is.
  int32_t             tier   = 0;
  // The seat the officers are offered for.
  int32_t             chosen = 2;
  std::string         search;

  bool operator==(const Program&) const = default;
};

// An officer to put on the chosen seat.
struct Offer {
  std::string name;
  int32_t     rank = 0;
  std::string effect;
  // What the battle would have been with them there, or what they do or why they do nothing.
  std::string damage;
  Outcome     outcome    = Outcome::kNotEnough;
  bool        calculated = false;
  // On the bridge already, or without a use in this battle.
  bool        dim        = false;
  bool        aboard     = false;
  // The player does not have them yet.
  bool        locked     = false;
};

struct Offers {
  std::vector<Offer> officers;
  // Further ones the search found.
  size_t             more = 0;
};

struct Result {
  // The damage of the player's hits against the battle's, and what would have been needed.
  double                   damage             = 1;
  double                   needed             = 1;
  // How much the ship withstands against the battle, and what it needs to: to hold out as long as it did, or, where it
  // was destroyed, until this damage has won.
  double                   protection         = 1;
  double                   protection_needed  = 0;
  // The number is the most it can be.
  bool                     damage_at_most     = false;
  bool                     protection_at_most = false;
  Outcome                  outcome            = Outcome::kNotEnough;
  std::string              verdict;
  Certainty                certainty          = Certainty::kCalculated;
  // What it takes, what goes with the officers taken off, what the new ones' effects are worth, which do nothing here,
  // and which work without a number; empty for none.
  std::string              price;
  std::string              given_up;
  std::string              counted;
  std::string              useless;
  std::string              left_out;
  // That the player's bonuses are not there yet.
  std::string              note;
  // For a battle that was won: the hull lost and the rounds fought, then and with the program.
  bool                     won               = false;
  double                   loss_before       = 0;
  double                   loss              = 0;
  int32_t                  rounds_before     = 0;
  int32_t                  rounds            = 0;
};

// A seat or the ship as its card shows it.
struct Card {
  std::string place;
  std::string name;
  std::string effect;
  // "statt Uhura", "bisher Rang 3"; empty when it is as in the battle.
  std::string change;
  // "Rang 5", "Stufe 6"; empty when it cannot be changed.
  std::string step;
  // Whether there is a lower and a higher one.
  bool        lower  = false;
  bool        higher = false;
  bool        raised = false;
};

// All the window shows of the holodeck.
struct Stage {
  // Why there is nothing to try; empty when there is.
  std::string         closed;
  Program             program;
  std::array<Card, 3> seats;
  Card                ship;
  Offers              offers;
  Result              result;
};

// What a box of the window does when clicked, with the seat's or officer's number added.
enum Action : int32_t {
  kNone      = 0,
  kSeat      = 100,
  kRankDown  = 200,
  kRankUp    = 300,
  kTierDown  = 400,
  kTierUp    = 500,
  kTake      = 600,
  kReset     = 700,
  kClear     = 800,
  // Where the text field for the name lies; it takes its clicks itself.
  kSearchBox = 900,
};

inline constexpr size_t kMostOffers = 6;

// A battle against a hostile that the player won with something to calculate by.
inline bool Won(const Summary& summary)
{
  return summary.sides[1].hull > 0 && summary.sides[1].hull_left <= 0 && summary.sides[0].hull_left > 0
         && summary.hull_out > 0 && summary.rounds > 0;
}

namespace detail
{
  using namespace battle_effects::detail;
  using battle_effects::Bridge;
  using battle_effects::Gain;
  using battle_effects::States;

  // What a battle that was won cost, or would have cost.
  struct Cost {
    double  loss   = 0;
    int32_t rounds = 0;
    // For how many such battles a full hull lasts.
    double  fights = 0;
    // The round in which the shield was gone first; 0 when it held or that is not known.
    int32_t broken = 0;
  };

  // What more or less of the hull and the shield is restored every round, as a part of the round's damage and of the
  // whole shield, and how much larger the shield is.
  struct Restored {
    double repair = 0;
    double shield = 0;
    double most   = 0;
    bool   operator==(const Restored&) const = default;
  };

  // A hit the ship took, and what of it a shield that is up lets through to the hull.
  struct Hit {
    double all  = 0;
    double past = 0;
  };

  // What of the battle the holodeck needs again and again.
  struct Battle : battle_effects::Battle {
    // The battle's bridge with today's ranks.
    Bridge               bridge;
    // The infusion the battle's crew explains, and the part of it from below deck and from the captain's maneuver.
    Infusion             then;
    Infusion             below;
    Infusion             maneuver;
    // The report's infusion in percent of the standard damage, and whether it is the crew's alone.
    double               measured = 0;
    bool                 exact    = false;
    double               needed   = 1;
    // Protection was no matter.
    bool                 safe     = true;
    std::vector<Upgrade> upgrades;
    // The rest is for a battle that was won. What the enemy's hits took of the hull each round, and the share of it
    // that was repaired in the next round.
    bool                 won       = false;
    double               per_round = 0;
    double               repair    = 0;
    // The hits the ship took, round by round; empty while the report does not explain the shield with them.
    std::vector<std::vector<Hit>> hits;
    // The hull the fights are counted by, and whether it is the ship's full one.
    double               full      = 0;
    bool                 full_known = false;
    Cost                 cost;
  };

  // How many times one round's damage is lost in the end when every round repairs `repair` of the round before: the
  // reports show exactly that, and nothing repairs the last round.
  inline double Lost(double repair, int32_t rounds)
  { return rounds - repair * (rounds - 1); }

  // The share of the round before repaired every round that turns the hits' damage into what the hull lost.
  inline double RepairOf(double hits, double lost, int32_t rounds)
  {
    if (rounds < 2 || hits <= 0 || lost >= hits * 0.999)
      return 0;
    return std::clamp((hits - lost) / (hits / rounds * (rounds - 1)), 0.0, 1.0);
  }

  // The rounds it takes when every hit does `damage` times as much: the hits' round by round, and beyond the battle
  // their average.
  inline int32_t RoundsWith(const Summary& summary, double damage)
  {
    const auto rounds = std::max<int32_t>(1, summary.rounds);
    const auto of     = [&](int32_t round) {
      const auto i = static_cast<size_t>(round) - 1;
      return i < summary.hull_by_round.size() ? summary.hull_by_round[i] : 0;
    };
    double before = 0;
    for (int32_t round = 1; round < rounds; ++round)
      before += of(round);
    // Burning may have helped: what the hits had to do is no more than they did, and more than before the last round.
    const auto all    = before + of(rounds);
    const auto needed = std::clamp(summary.sides[1].hull, std::min(before * (1 + 1e-9), all), all);
    double     done   = 0;
    for (int32_t round = 1; round <= rounds; ++round)
      if (done += of(round) * damage; done >= needed * (1 - 1e-12))
        return round;
    constexpr double kMostRounds = 1000;
    const auto       average     = all / rounds * damage;
    const auto       more        = average > 0 ? std::ceil((needed - done) / average) : kMostRounds;
    return rounds + static_cast<int32_t>(std::min(kMostRounds, more));
  }

  // Fights the battle's hits again, for so many rounds: the shield takes them as long as it is up, the one that breaks
  // it included, and the hull what comes after. A battle that is longer goes on as it began, and the last round is as
  // short as it was, as it ends with the enemy.
  inline Cost Fought(const Battle& battle, int32_t rounds, double protection, const Restored& more, double shield)
  {
    Cost        cost{.rounds = rounds};
    const auto& hits   = battle.hits;
    const auto  full   = battle.own_shield * shield * std::max(0.0, 1 + more.most);
    const auto  back   = full * std::max(0.0, battle.restored + more.shield);
    const auto  part   = 1 / std::max(protection, 1e-9);
    const auto  repair = std::clamp(battle.repair + more.repair, 0.0, 1.0);
    double      left   = full;
    const auto   whole = std::max<size_t>(1, hits.size() - 1);
    for (int32_t round = 1; round <= rounds; ++round) {
      left += back;
      double hull = 0;
      for (const auto& hit : round == rounds ? hits.back() : hits[static_cast<size_t>(round - 1) % whole]) {
        if (left <= 0) {
          hull += hit.all * part;
          continue;
        }
        hull += hit.past * part;
        left -= (hit.all - hit.past) * part;
        if (left <= 0) {
          left = 0;
          if (cost.broken == 0)
            cost.broken = round;
        }
      }
      // Nothing repairs the last round.
      cost.loss += round == rounds ? hull : hull * (1 - repair);
    }
    return cost;
  }

  // What the battle would have cost with so many times the damage and protection, with that much more restored, and so
  // many times the hull and the shield.
  inline Cost CostWith(const Battle& battle, double damage, double protection, const Restored& more, double hull = 1,
                       double shield = 1)
  {
    Cost cost{.rounds = RoundsWith(*battle.summary, damage)};
    if (!battle.hits.empty())
      cost = Fought(battle, cost.rounds, protection, more, shield);
    else
      cost.loss = battle.per_round / std::max(protection, 1e-9)
                  * Lost(std::clamp(battle.repair + more.repair, 0.0, 1.0), cost.rounds);
    cost.fights = cost.loss > 0 ? battle.full * hull / cost.loss : std::numeric_limits<double>::infinity();
    return cost;
  }

  // "92" or, when it is only a few, "4,5"; rounded down, as a battle more must not be promised.
  inline std::string FightsText(double fights)
  {
    if (!(fights < 1000))
      return "über 1.000";
    if (fights >= 10)
      return Count(static_cast<int64_t>(fights + 1e-9));
    const auto tenths = static_cast<int64_t>(fights * 10 + 1e-9);
    return std::to_string(tenths / 10) + (tenths % 10 ? "," + std::to_string(tenths % 10) : "");
  }

  // For the order of what is offered: the hull first and as far as it shows, then the rounds. Less is better.
  inline std::pair<double, int32_t> Order(const Cost& cost)
  {
    const auto fights = std::min(cost.fights, 1000.0);
    return {-(fights >= 10 ? std::floor(fights + 1e-9) : std::floor(fights * 10 + 1e-9) / 10), cost.rounds};
  }

  // Whether the first is better (1), worse (-1) or as good as the second, as far as it shows: the hull comes first.
  inline int32_t Compare(const Cost& now, const Cost& before)
  {
    if (FightsText(now.fights) != FightsText(before.fights))
      return now.fights > before.fights ? 1 : -1;
    return now.rounds < before.rounds ? 1 : now.rounds > before.rounds ? -1 : 0;
  }

  // The battle's officer on a seat; empty without one.
  inline std::string Original(const Summary& summary, size_t seat)
  { return seat < summary.bridge.size() ? Plain(summary.bridge[seat].officer) : std::string(); }

  inline Bridge BridgeOf(const Player& player, const std::array<Seat, 3>& seats)
  {
    Bridge bridge;
    for (size_t i = 0; i < bridge.size(); ++i)
      if (const auto* officer = seats[i].officer.empty() ? nullptr : Find(player.officers, seats[i].officer))
        bridge[i] = {officer, seats[i].rank};
    return bridge;
  }

  // Takes over the hits when they explain what the battle did to the shield and the hull. What a hit does past a
  // shield that is up goes by its place in the round: the enemy's weapons fire in the same order.
  inline void ReadHits(Battle& battle, const Summary& summary)
  {
    const auto& own  = summary.sides[0];
    const auto  lost = std::max(0.0, own.hull - own.hull_left);
    if (!battle.shield_known || summary.table_taken.decays > 0 || summary.hits_taken.empty() || summary.rounds < 1)
      return;
    std::vector<std::vector<Hit>>  hits(static_cast<size_t>(summary.rounds));
    std::vector<std::vector<bool>> up(hits.size());
    std::vector<Hit>               places;
    Hit                            sum;
    const auto                     back  = battle.own_shield * battle.restored;
    double                         left  = battle.own_shield;
    int32_t                        round = 0;
    for (const auto& hit : summary.hits_taken) {
      if (hit.round < std::max(1, round) || hit.round > summary.rounds)
        return;
      for (; round < hit.round; ++round)
        left += back;
      auto&      row   = hits[static_cast<size_t>(round) - 1];
      const auto place = row.size();
      row.push_back({hit.hull + hit.shield, hit.hull});
      up[static_cast<size_t>(round) - 1].push_back(hit.shield > 0 || left > battle.own_shield * 1e-6);
      left = std::max(0.0, left - hit.shield);
      if (!up[static_cast<size_t>(round) - 1].back())
        continue;
      places.resize(std::max(places.size(), place + 1));
      for (auto* of : {&places[place], &sum}) {
        of->all += row.back().all;
        of->past += row.back().past;
      }
    }
    for (size_t i = 0; i < hits.size(); ++i)
      for (size_t place = 0; place < hits[i].size(); ++place)
        if (const auto& of = place < places.size() && places[place].all > 0 ? places[place] : sum;
            !up[i][place] && of.all > 0)
          hits[i][place].past = hits[i][place].all * of.past / of.all;
    double last = 0;
    for (const auto& hit : summary.hits_taken)
      last += hit.round == summary.rounds ? hit.hull : 0;
    const auto before = summary.hull_in - last;
    const auto was    = battle.repair;
    battle.repair     = before > 0 && lost < summary.hull_in * 0.999
                            ? std::clamp((summary.hull_in - lost) / before, 0.0, 1.0) : 0;
    battle.hits       = std::move(hits);
    const auto again  = Fought(battle, summary.rounds, 1, {}, 1);
    if (std::abs(again.loss - lost) <= std::max(lost * 0.02, own.hull * 1e-6)
        && (again.broken > 0 || own.shield_left > 0))
      return;
    battle.hits.clear();
    battle.repair = was;
  }

  inline Battle Read(const Summary& summary, const Player& player)
  {
    Battle      battle{battle_effects::Read(summary, player)};
    const auto& dealt = summary.table_dealt;
    const auto& own   = summary.sides[0];
    const auto  worn  = own.hull > 0 ? Hull(summary.table_taken) / own.hull : 0;
    for (size_t i = 0; i < battle.bridge.size(); ++i)
      if (const auto name = Original(summary, i); !name.empty())
        if (const auto* officer = Find(player.officers, name))
          battle.bridge[i] = {officer, officer->rank};
    for (const auto& entry : battle.seen) {
      battle.then.Add(*entry.ability, entry.value);
      if (entry.ability == &entry.officer->below)
        battle.below.Add(*entry.ability, entry.value);
      else if (entry.ability == &entry.officer->maneuver)
        battle.maneuver.Add(*entry.ability, entry.value);
    }
    battle.measured = battle.infusion ? dealt.infusion.raw / dealt.standard.raw * 100 : 0;
    battle.exact    = battle.measured > 0 && std::abs(battle.then.Percent() / battle.measured - 1) < 0.01;
    battle.needed   = 1 + (summary.hull_out > 0 ? std::max(0.0, summary.sides[1].hull_left) / summary.hull_out : 0);
    battle.safe     = worn < 0.25 || (summary.table_taken.decays > 0 && worn < 0.5);
    if (battle.ship)
      battle.upgrades = Upgrades(*battle.ship, battle.rounds);
    battle.won = Won(summary);
    if (battle.won) {
      const auto rounds = std::max<int32_t>(1, summary.rounds);
      const auto lost   = std::max(0.0, own.hull - own.hull_left);
      battle.per_round  = std::max(summary.hull_in, lost) / rounds;
      battle.repair     = RepairOf(summary.hull_in, lost, rounds);
      // The report's own first: the ship may have changed since.
      const auto full   = own.hull_full > 0 ? own.hull_full : battle.ship ? battle.ship->full_hull : 0;
      battle.full_known = full > 0;
      battle.full       = std::max(own.hull, full);
      ReadHits(battle, summary);
      battle.cost       = CostWith(battle, 1, 1, {});
      battle.cost.loss  = lost;
      battle.cost.fights = lost > 0 ? battle.full / lost : std::numeric_limits<double>::infinity();
    }
    return battle;
  }

  // Whether an ability is one that fights at all.
  inline bool Fights(const battle_crew::Ability& ability)
  {
    const auto effect = EffectOf(ability);
    return !ability.name.empty() && effect != battle_crew::detail::Effect::kNotInBattle
           && effect != battle_crew::detail::Effect::kNone;
  }

  // The states this bridge brings about together with the rest of the crew.
  inline States StatesOf(const Battle& battle, const Bridge& bridge)
  {
    auto       states = battle.states;
    const auto add    = [&](const battle_crew::Ability& ability) {
      if (ability.modifier != kStatus && ability.modifier != kAnyState)
        return;
      if (!Blocked(ability.conditions, ability.faction, &ability, battle, battle.states))
        (ability.target == kEnemy ? states.enemy : states.own) |= ability.state;
    };
    for (size_t i = 0; i < bridge.size(); ++i)
      if (const auto* officer = bridge[i].officer) {
        add(officer->bridge);
        if (i == 0)
          add(officer->maneuver);
      }
    return states;
  }

  // Why an ability does not work in this battle; null when it does.
  inline const char* Unfit(const battle_crew::Ability& ability, const Battle& battle, const States& states)
  { return Blocked(ability.conditions, ability.faction, &ability, battle, states); }

  // The damage the infusion of these seats makes against the battle's.
  inline double InfusionFactor(const Battle& battle, const Bridge& bridge)
  {
    auto infusion = battle.below;
    // Without anything the crew explains, what was measured is there whoever sits on the bridge.
    const bool explained = battle.then.Percent() > 0;
    if (!explained)
      infusion.capacitors = battle.measured * 1000;
    if (bridge[0].officer && bridge[0].officer == battle.bridge[0].officer) {
      infusion.capacitors += battle.maneuver.capacitors;
      infusion.raise += battle.maneuver.raise;
    }
    for (const auto& seat : bridge)
      if (seat.officer && Works(seat.officer->bridge, battle.seen))
        infusion.Add(seat.officer->bridge, At(seat.officer->bridge.values, seat.rank));
    return infusion.Percent() / (explained ? battle.then.Percent() : battle.measured);
  }

  // How much more or less of an ability there is with another bridge.
  struct Move {
    const battle_crew::Officer* officer;
    const battle_crew::Ability* ability;
    double                      before = 0;
    double                      after  = 0;
    // The ability's line with the numbers it has then.
    std::string                 text;
  };

  // The abilities of both bridges that work here, each with what it was and would be worth.
  inline std::vector<Move> Moves(const Battle& battle, const Bridge& bridge)
  {
    std::vector<Move> moves;
    const auto        take = [&](const Bridge& of, bool after) {
      const auto states = StatesOf(battle, of);
      const auto add    = [&](const battle_crew::Officer& officer, const battle_crew::Ability& ability, double value,
                              double chance) {
        if (!Fights(ability) || Unfit(ability, battle, states))
          return;
        auto move = std::ranges::find(moves, &ability, &Move::ability);
        if (move == moves.end())
          move = moves.insert(moves.end(), {.officer = &officer, .ability = &ability});
        (after ? move->after : move->before) += Amount(ability, value, chance)
                                                * WorkShare(battle, ability.conditions);
        if (after)
          move->text = EffectText(ability, value, std::min(chance, 1.0));
      };
      for (size_t i = 0; i < of.size(); ++i)
        if (const auto* officer = of[i].officer) {
          const auto& own = officer->bridge;
          add(*officer, own, At(own.values, of[i].rank), At(own.chances, of[i].rank));
          if (i == 0)
            add(*officer, officer->maneuver, WithSynergy(of, officer->maneuver.values),
                WithSynergy(of, officer->maneuver.chances));
        }
    };
    take(battle.bridge, false);
    take(bridge, true);
    return moves;
  }

  // What a bridge is worth against the battle's. The least counts what is lost and what is certain, the most also what
  // may be less than its number.
  struct Weight {
    double least           = 1;
    double most            = 1;
    double least_withstand = 1;
    double most_withstand  = 1;
    // Something without a number is lost.
    bool   less_damage     = false;
    bool   less_protection = false;
    // For a battle that was won: what more is restored every round.
    Restored restored;
    // For the result's lines; only filled for `texts`.
    std::string counted;
    std::string useless;
    std::string left_out;
  };

  inline void Append(std::string& list, const std::string& text)
  { list += (list.empty() ? "" : " · ") + text; }

  // How much of the hull damage taken is left when the polaron mitigation changes: of polaron damage
  // 50,000 / (50,000 + mitigation) gets through, and the report says how much did.
  inline Gain PolaronGain(const Battle& battle, const Infusion& before, const Infusion& after)
  {
    constexpr double kHalf = 50000;
    const auto&      taken = battle.summary->table_taken;
    const auto       share = Hull(taken) > 0 ? taken.polaron.hull / Hull(taken) : 0;
    if (taken.polaron.raw <= 0 || share < 0.005)
      return None("kein Polaronschaden", "Polaronschaden tat deiner Hülle hier nichts");
    const auto through = std::clamp(taken.polaron.Through() / taken.polaron.raw, 1e-6, 1.0);
    const auto all     = kHalf / through - kHalf;
    // What the crew does not explain comes from elsewhere and stays.
    const auto other = std::max(0.0, all / (1 + before.raise) - before.capacitors);
    const auto now   = (other + after.capacitors) * (1 + after.raise);
    return Protection(1 / Part(share, (kHalf + all) / (kHalf + now)),
                      Value(share, true) + " des Schadens an deiner Hülle war Polaronschaden", false);
  }

  // What it is worth that this ability's amount goes from `before` to `after`. For a battle that was won what the
  // report tells about repairs and the shield is known better, and `restored` takes them.
  inline Gain WorthOf(const Battle& battle, const battle_crew::Ability& ability, double before, double after,
                      Restored& restored)
  {
    // The crew's capacitors made none of the damage: more of them would not either.
    if (!battle.infusion && ability.modifier == kInfusion && battle.then.capacitors > 0
        && battle.summary->table_dealt.infusion.raw <= 0)
      return None("keine Infusion", "in diesem Kampf kam keine Infusion an");
    const bool shields = ability.target != kEnemy && ability.operation == kShare
                         && (ability.modifier == kShieldRepair || ability.modifier == kShieldMost);
    if (battle.won && ability.target != kEnemy) {
      if (ability.modifier == 225 && ability.operation == kShare && battle.per_round > 0) {
        restored.repair += after - before;
        const auto now = CostWith(battle, 1, 1, {.repair = after - before}).loss;
        return Protection(CostWith(battle, 1, 1, {}).loss / std::max(now, 1e-9),
                          "repariert jede Runde einen Teil des Hüllenschadens", false);
      }
      // It grows with every hit that reaches the hull: the first of a round do, and the others need not.
      if (ability.modifier == 76 && battle.per_round > 0)
        return MoreProtection("mehr geht in den Schild", "lenkt mehr Schaden in den Schild, wie viel hängt vom "
                                                         "Verlauf jeder Runde ab");
      // The hits are known one by one: fight them again.
      if (shields && !battle.hits.empty() && (ability.modifier == kShieldMost || ability.trigger == kEachRound)) {
        Restored   more;
        const auto change = after - before;
        // The player's bonuses are known at the least, so that this is the most it can be.
        (ability.modifier == kShieldMost ? more.most : more.shield) = ability.modifier == kShieldMost
                                                                          ? change / battle.shield : change;
        restored.shield += more.shield;
        restored.most += more.most;
        const auto was = CostWith(battle, 1, 1, {}), now = CostWith(battle, 1, 1, more);
        const auto gain = Protection(std::max(was.loss, 1e-9) / std::max(now.loss, 1e-9),
                                     now.broken > 0 && was.broken == 0 ? "sonst bricht dein Schild"
                                     : now.broken == 0 && was.broken > 0 ? "dein Schild hält dann bis zum Schluss"
                                     : change > 0 ? "dein Schild fängt mehr ab" : "dein Schild fängt weniger ab",
                                     ability.modifier == kShieldMost && change > 0);
        return gain.Nothing() && was.broken == 0
                   ? None("dein Schild hielt", "dein Schild hielt ohnehin bis zum Schluss") : gain;
      }
    }
    // The shield may have held only with what goes.
    if (const auto& own = battle.summary->sides[0]; shields && after < before && own.shield_left > 0) {
      const auto& taken = battle.summary->table_taken;
      const auto  hits  = taken.standard.shield + taken.isolytic.shield + taken.polaron.shield + taken.infusion.shield
                        + taken.other.shield;
      const auto  gone  = ability.modifier == kShieldMost ? own.shield / battle.shield
                                                          : battle.own_shield * std::max(1, battle.rounds);
      if (!battle.shield_known || hits >= own.shield + (after - before) * gone)
        return MoreProtection("hält den Schild", "hielt deinen Schild oben");
    }
    return battle_effects::Worth(battle, ability, before, after);
  }

  inline Weight Weigh(const Battle& battle, const Bridge& bridge, bool texts)
  {
    Weight                                           weight;
    // Abilities of the same kind add up before they count.
    std::vector<std::pair<Move, std::vector<Move>>> kinds;
    Infusion                                         shield_before, shield_after;
    std::vector<Move>                                shields;
    const auto                                       note = [&](const std::vector<Move>& moves, const Gain& gain) {
      for (const auto& move : moves) {
        if (!texts || move.after <= move.before + 1e-12)
          continue;
        const auto line = move.text + " (" + Plain(move.officer->name)
                          + (move.ability == &move.officer->maneuver ? " als Captain)" : ")");
        const auto why  = gain.reason.empty() ? std::string() : ", " + gain.reason;
        if (gain.Nothing())
          Append(weight.useless, line + (gain.reason.empty() ? "" : ": " + gain.reason));
        else if (gain.more_damage || gain.more_protection)
          Append(weight.left_out, line + (gain.reason.empty() ? "" : ": " + gain.reason));
        else
          Append(weight.counted, line + ": " + (gain.protection != 1 ? "Schutz " : "")
                                     + (gain.at_most ? "höchstens " : "rund ")
                                     + Share(gain.protection != 1 ? gain.protection : gain.damage) + why);
      }
    };
    const auto count = [&](const Gain& gain) {
      weight.most *= gain.damage;
      weight.most_withstand *= gain.protection;
      weight.least *= gain.at_most ? std::min(1.0, gain.damage) : gain.damage;
      weight.least_withstand *= gain.at_most ? std::min(1.0, gain.protection) : gain.protection;
    };
    for (auto& move : Moves(battle, bridge)) {
      const auto& ability = *move.ability;
      if (battle.infusion && ability.modifier == kInfusion)
        continue;
      if (ability.modifier == kPolaronShield) {
        (ability.operation == kAdd ? shield_before.capacitors : shield_before.raise) += move.before;
        (ability.operation == kAdd ? shield_after.capacitors : shield_after.raise) += move.after;
        shields.push_back(std::move(move));
        continue;
      }
      const auto same = std::ranges::find_if(kinds, [&](const auto& kind) {
        const auto& other = *kind.first.ability;
        // A state is there or not, however many bring it about.
        return other.modifier == ability.modifier
               && (other.operation == ability.operation || ability.modifier == kStatus)
               && other.target == ability.target && other.stat == ability.stat && other.state == ability.state;
      });
      if (same == kinds.end()) {
        kinds.push_back({move, {move}});
      } else {
        same->first.before += move.before;
        same->first.after += move.after;
        same->second.push_back(std::move(move));
      }
    }
    for (const auto& [sum, moves] : kinds) {
      if (std::abs(sum.after - sum.before) < 1e-12)
        continue;
      const auto was  = weight.restored;
      const auto gain = WorthOf(battle, *sum.ability, sum.before, sum.after, weight.restored);
      // What adds up over a battle is worth more than its number: how much more is lost with it is not known.
      const bool adds_up = battle.won && sum.after < sum.before && !gain.Nothing()
                           && std::ranges::any_of(moves, [](const Move& move) {
                                return move.ability->text.contains("kumulativ");
                              });
      weight.less_damage |= adds_up && gain.damage != 1;
      weight.less_protection |= adds_up && gain.protection != 1;
      if (weight.restored != was) {
        // Counted by what is restored itself.
      } else if (gain.more_damage || gain.more_protection) {
        weight.less_damage |= gain.more_damage && sum.after < sum.before;
        weight.less_protection |= gain.more_protection && sum.after < sum.before;
      } else {
        count(gain);
      }
      note(moves, gain);
    }
    if (std::ranges::any_of(shields, [](const Move& move) { return std::abs(move.after - move.before) > 1e-12; })) {
      const auto gain = PolaronGain(battle, shield_before, shield_after);
      count(gain);
      note(shields, gain);
    }
    if (battle.infusion) {
      const auto infusion = InfusionFactor(battle, bridge);
      weight.least *= infusion;
      weight.most *= infusion;
    }
    return weight;
  }

  // What the battle would have cost at best with this crew and ship, or with `sure` what it would surely have cost at
  // the most.
  inline Cost CostOf(const Battle& battle, const Weight& weight, const Lift& ship, bool sure = false)
  {
    auto restored = weight.restored;
    if (sure)
      restored.most = std::min(0.0, restored.most);
    // Where the hits are known, the ship's shield is fought with.
    return CostWith(battle, (sure ? weight.least : weight.most) * ship.damage,
                    (sure ? weight.least_withstand : weight.most_withstand)
                        * (battle.hits.empty() ? ship.protection : ship.defended),
                    restored, ship.hull, ship.shield);
  }

  // Whether it is better than the battle was, whatever of the possible comes true.
  inline bool SurelyBetter(const Battle& battle, const Weight& weight, const Lift& ship)
  {
    return !weight.less_damage && !weight.less_protection
           && Compare(CostOf(battle, weight, ship, true), battle.cost) > 0;
  }

  // The battle's ship with all its parts on that tier; as it is for a tier it cannot go to.
  inline Lift ShipOn(const Battle& battle, int32_t tier)
  {
    const auto found = std::ranges::find(battle.upgrades, tier, &Upgrade::tier);
    return found != battle.upgrades.end() ? LiftOf(*battle.summary, *found, battle.ship->hull) : Lift{};
  }

  // For how much of the battle the ship lasts, when it withstands so many times as much. A destroyed ship can last
  // longer; one that made it to the end had no more rounds to fight.
  inline double Lasts(const Battle& battle, double withstand)
  { return battle.destroyed ? withstand : battle.worn > 0 ? std::min(1.0, withstand / battle.worn) : 1; }

  // "106,4 %": rounded down for what there is and up for what is needed, so that the two never look alike by mistake.
  inline std::string Percent(double factor, bool needed = false)
  {
    const auto value  = factor * 1000;
    const auto tenths = static_cast<int64_t>(needed ? std::ceil(value - 1e-6) : std::floor(value + 1e-6));
    return Count(tenths / 10) + (tenths % 10 ? "," + std::to_string(tenths % 10) : "") + " %";
  }

  inline std::string EffectOn(const battle_crew::Ability& ability, int32_t rank)
  {
    return ability.text.empty() ? std::string()
                                : EffectText(ability, At(ability.values, rank), At(ability.chances, rank));
  }
} // namespace detail

// Whether the holodeck has something to answer: a battle that more damage would have won, or one that was won.
inline bool Applies(const Summary& summary)
{
  const auto& enemy = summary.sides[1];
  return Won(summary) || (enemy.hull > 0 && enemy.hull_left > 0 && summary.hull_out > 0);
}

// The battle's bridge with today's ranks, on the ship as it is.
inline Program Begin(const Summary& summary, const Player& player)
{
  Program program;
  for (size_t i = 0; i < program.seats.size(); ++i) {
    program.seats[i].officer = detail::Original(summary, i);
    if (const auto* officer = detail::Find(player.officers, program.seats[i].officer))
      program.seats[i].rank = officer->rank;
  }
  return program;
}

inline Result Simulate(const Summary& summary, const Player& player, const Program& program)
{
  using namespace detail;
  using battle_crew::detail::Effect;
  const auto battle = Read(summary, player);
  const auto bridge = BridgeOf(player, program.seats);
  const auto weight = Weigh(battle, bridge, true);
  const auto ship   = ShipOn(battle, program.tier);
  Result     result{.damage             = weight.most * ship.damage,
                    .needed             = battle.needed,
                    .protection         = weight.most_withstand * ship.withstands,
                    .damage_at_most     = weight.most > weight.least * 1.0005,
                    .protection_at_most = weight.most_withstand > weight.least_withstand * 1.0005,
                    .counted            = weight.counted,
                    .useless            = weight.useless,
                    .left_out           = weight.left_out};
  result.protection_needed = battle.destroyed ? battle.needed / std::max(result.damage, 1e-9) : battle.worn;

  bool                                                         swapped = false;
  std::vector<std::pair<const battle_crew::Officer*, int32_t>> ranks;
  const auto                                                   states = StatesOf(battle, bridge);
  for (size_t i = 0; i < program.seats.size(); ++i) {
    const auto& seat   = program.seats[i];
    const auto  before = Original(summary, i);
    if (const auto* officer = bridge[i].officer) {
      if (seat.rank > officer->rank)
        ranks.emplace_back(officer, seat.rank);
      // What works on others only is worth knowing before the ranks are paid.
      if (seat.officer != before || seat.rank > officer->rank)
        if (const auto* why = Fights(officer->bridge) ? Unfit(officer->bridge, battle, states) : nullptr)
          Append(result.useless, EffectOn(officer->bridge, seat.rank) + " (" + Plain(officer->name) + "): " + why);
    }
    if (seat.officer == before)
      continue;
    swapped = true;
    // An officer moved to another seat still does what they did, but only the captain has a maneuver.
    const auto* old = battle.bridge[i].officer;
    if (!old)
      continue;
    if (i == 0 && Fights(old->maneuver) && !Unfit(old->maneuver, battle, StatesOf(battle, battle.bridge)))
      Append(result.given_up, "Captain-Manöver von " + Plain(old->name));
    if (std::ranges::find(program.seats, before, &Seat::officer) != program.seats.end())
      continue;
    if (Fights(old->bridge) && !Unfit(old->bridge, battle, StatesOf(battle, battle.bridge)))
      Append(result.given_up, EffectOn(old->bridge, old->rank) + " (" + Plain(old->name) + ")");
  }
  if (const auto* captain = bridge[0].officer;
      captain && captain == battle.bridge[0].officer && Fights(captain->maneuver)
      && WithSynergy(bridge, captain->maneuver.values) < WithSynergy(battle.bridge, captain->maneuver.values))
    Append(result.given_up, "einen Teil des Captain-Manövers von " + Plain(captain->name)
                                + " (weniger Crew aus derselben Gruppe)");
  if (!player.bonuses_known && (result.damage_at_most || result.protection_at_most))
    result.note = "Deine Boni hat das Spiel noch nicht geschickt. Darum sind die Höchstwerte hier großzügig.";

  if (program.tier > 0)
    Append(result.price, "alle Teile auf Stufe " + std::to_string(program.tier));
  if (!ranks.empty()) {
    battle_crew::Plan plan;
    Promote(plan, ranks);
    Append(result.price, plan.change + ": " + plan.cost);
  }

  if (battle.won) {
    const auto& before = battle.cost;
    const auto  cost   = CostOf(battle, weight, ship);
    result.won           = true;
    result.loss_before   = before.loss;
    result.loss          = cost.loss;
    result.rounds_before = before.rounds;
    result.rounds        = cost.rounds;
    // What is restored protects as well.
    if (weight.restored != Restored{} && cost.loss > 0) {
      const auto plain  = CostWith(battle, 1, 1, {}).loss;
      result.protection *= plain / std::max(CostWith(battle, 1, 1, weight.restored).loss, 1e-9);
      result.protection_at_most |= weight.restored.repair > 0 || weight.restored.shield > 0 || weight.restored.most > 0;
    }
    const auto compared = Compare(cost, before);
    const bool other    = FightsText(cost.fights) != FightsText(before.fights);
    const auto rounds   = std::to_string(cost.rounds) + " statt " + std::to_string(before.rounds) + " Runden";
    const auto fights   = FightsText(cost.fights) + " statt " + FightsText(before.fights) + " Kämpfe je Hülle";
    const bool open     = weight.less_damage || weight.less_protection;
    const auto* up_to   = result.protection_at_most || result.damage_at_most ? "bis zu " : "";
    // What is only possible does not make it better.
    const bool sure     = SurelyBetter(battle, weight, ship);
    const auto better   = std::string(sure ? "Besser: " : "Könnte besser sein: ");
    result.outcome      = compared < 0 ? Outcome::kNotEnough : compared > 0 && sure ? Outcome::kEnough : Outcome::kClose;
    if (cost.loss >= summary.sides[0].hull * ship.hull)
      result.verdict = "Schlechter: So hielte dein Schiff den Kampf nicht durch";
    else if (compared > 0)
      result.verdict = other ? better + up_to + fights + (cost.rounds < before.rounds ? ", in " + rounds : "")
                             : better + "gleich viele Kämpfe je Hülle, " + (sure ? "aber in " : "vielleicht in ")
                                   + rounds;
    else if (compared < 0)
      result.verdict = other ? "Schlechter: nur " + fights + (cost.rounds < before.rounds ? ", aber in " + rounds : "")
                             : "Schlechter: " + rounds;
    else
      result.verdict = "Gleich gut: " + FightsText(before.fights) + " Kämpfe je Hülle in "
                       + std::to_string(before.rounds) + (before.rounds == 1 ? " Runde" : " Runden");
    if (cost.broken > 0 && (before.broken == 0 || cost.broken < before.broken))
      result.verdict += ", dein Schild bricht in Runde " + std::to_string(cost.broken);
    else if (cost.broken == 0 && before.broken > 0)
      result.verdict += ", dein Schild hält";
    if (open && compared >= 0)
      result.verdict += weight.less_protection ? ", wenn der Schutz nicht fehlt" : ", wenn der Schaden nicht fehlt";
    else if (compared == 0 && !result.left_out.empty())
      result.verdict += ", soweit berechenbar";
    if (swapped || !ranks.empty() || program.tier > 0)
      result.certainty = Certainty::kEstimated;
    return result;
  }

  // --- The verdict ---
  // What is sure to be there decides; what is only possible never makes it more than possible.
  const auto least   = weight.least * ship.damage;
  const auto lasts   = Lasts(battle, weight.least_withstand * ship.withstands);
  const auto reaches = [&](double damage) { return OutcomeOf(damage, battle.needed) != Outcome::kNotEnough; };
  // What the ship withstands more is as sure as its damage; what officers add to it is not.
  result.outcome     = OutcomeOf(least * std::min(std::max(1.0, ship.withstands), lasts), battle.needed);
  if (result.outcome != Outcome::kNotEnough) {
    result.verdict = Verdict(result.outcome, summary, least, least < battle.needed * 0.9999);
    const bool unprotected = weight.less_protection && !battle.safe;
    if (unprotected || weight.less_damage) {
      result.verdict += unprotected ? ", wenn dein Schutz hält" : ", wenn der wegfallende Schaden nicht fehlt";
      result.outcome   = std::min(result.outcome, Outcome::kClose);
      result.certainty = Certainty::kEstimated;
    }
  } else if (const auto longest = Lasts(battle, weight.most_withstand * ship.withstands);
             reaches(result.damage * longest)) {
    result.outcome = Outcome::kClose;
    result.verdict = "könnte reichen";
    if (!reaches(result.damage * std::min(1.0, longest)))
      result.verdict += ", weil du länger durchhältst";
    result.certainty = Certainty::kEstimated;
  } else {
    result.verdict = "reicht nicht";
    if (reaches(result.damage))
      result.verdict += ", weil dein Schutz zu stark sinkt";
    else if (!result.left_out.empty())
      result.verdict += ", soweit berechenbar";
    if (!result.left_out.empty())
      result.certainty = Certainty::kEstimated;
  }
  // An officer brings values of their own, and the weapons' share is an estimate.
  if (!battle.exact || swapped || program.tier > 0 || result.damage_at_most || result.protection_at_most)
    result.certainty = Certainty::kEstimated;
  return result;
}

// The officers for the chosen seat: those the search finds, or without one those that can help, the best first.
inline Offers Suggest(const Summary& summary, const Player& player, const Program& program)
{
  using namespace detail;
  using battle_crew::detail::Effect;
  const auto  battle = Read(summary, player);
  const auto  chosen = static_cast<size_t>(std::clamp(program.chosen, 0, 2));
  const auto  before = Original(summary, chosen);
  const auto  ship   = ShipOn(battle, program.tier);
  const bool  search = !program.search.empty();
  const auto  now    = BridgeOf(player, program.seats);

  struct Entry {
    const battle_crew::Officer* officer;
    int32_t                     order;
    Weight                      weight;
    double                      value;
    // Why the ability does not work here; null when it does.
    const char*                 blocked;
    // What it is worth alone.
    Gain                        gain;
    // How many of the same kind are stronger: values of different kinds do not compare.
    int32_t                     behind = 0;
    // For a battle that was won, and whether it is surely better.
    Cost                        cost;
    bool                        sure = false;
  };
  std::vector<Entry> entries;
  for (const auto& officer : player.officers) {
    const auto name = Plain(officer.name);
    if (name.empty() || officer.ranks.empty())
      continue;
    if (search ? !SearchMatches(name, program.search) : officer.rank < 0)
      continue;
    const auto on        = std::ranges::find(now, &officer, &battle_effects::Seated::officer);
    const bool same      = on != now.end() && static_cast<size_t>(on - now.begin()) == chosen;
    const bool elsewhere = on != now.end() && !same;
    if (!search && elsewhere)
      continue;
    const auto rank = same ? on->rank : std::max(officer.rank, 0);
    auto       seats = now;
    seats[chosen]    = {&officer, rank};
    auto rest        = seats;
    rest[chosen]     = {};
    const auto& own      = officer.bridge;
    const bool  fights   = Fights(own);
    const auto* blocked  = fights ? Unfit(own, battle, StatesOf(battle, seats)) : nullptr;
    const bool  infusion = battle.infusion && fights && own.modifier == kInfusion && !blocked;
    const auto  value    = OnBridge(officer, rank);
    Gain        gain;
    if (fights && !blocked && own.modifier == kPolaronShield) {
      Infusion   without, with;
      const auto sum = [](Infusion& into, const Move& move, double amount) {
        if (move.ability->modifier == kPolaronShield)
          (move.ability->operation == kAdd ? into.capacitors : into.raise) += amount;
      };
      for (const auto& move : Moves(battle, rest))
        sum(without, move, move.after);
      for (const auto& move : Moves(battle, seats))
        sum(with, move, move.after);
      // Against the battle, both.
      Infusion then;
      for (const auto& move : Moves(battle, battle.bridge))
        sum(then, move, move.after);
      const auto a = PolaronGain(battle, then, without), b = PolaronGain(battle, then, with);
      gain            = b;
      gain.protection = b.protection / a.protection;
    } else if (fights && !blocked && !infusion) {
      Restored restored;
      gain = WorthOf(battle, own, 0, value, restored);
      // One who was there already did it: more of the same may do nothing, but without them it was missing.
      if (name == before && gain.Nothing())
        if (auto lost = WorthOf(battle, own, value, 0, restored); lost.protection < 1) {
          lost.protection = 1 / lost.protection;
          gain            = std::move(lost);
        }
    }
    // Every bit of protection makes a won battle cheaper. Without a round limit the player was destroyed for want of
    // protection or damage.
    const bool protects = gain.protection > 1.0005 || gain.more_protection;
    const bool helps    = fights && !blocked && !infusion
                       && (gain.damage > 1.0005 || gain.more_damage || (protects && (battle.destroyed || battle.won)));
    if (!search && !(same || name == before || infusion || helps))
      continue;
    entries.push_back({.officer = &officer,
                       .order   = infusion || (!search && (same || name == before)) ? 0
                                  : helps && !gain.more_damage && !gain.more_protection ? 1
                                  : helps                                               ? 2
                                                                                        : 3,
                       .weight  = Weigh(battle, seats, false),
                       .value   = value,
                       .blocked = blocked,
                       .gain    = std::move(gain)});
  }
  if (battle.won)
    for (auto& entry : entries) {
      entry.cost = CostOf(battle, entry.weight, ship);
      entry.sure = SurelyBetter(battle, entry.weight, ship);
    }
  for (auto& entry : entries)
    entry.behind = static_cast<int32_t>(std::ranges::count_if(entries, [&](const Entry& other) {
      const auto& a = entry.officer->bridge;
      const auto& b = other.officer->bridge;
      return a.modifier == b.modifier && a.operation == b.operation && a.target == b.target && a.stat == b.stat
             && other.value > entry.value;
    }));
  // A ship that was destroyed wins by lasting longer as well as by more damage.
  const auto reach = [&](const Entry& entry) {
    if (battle.won)
      return -(Order(entry.cost).first * 10000 + Order(entry.cost).second);
    return entry.weight.most * (battle.destroyed ? std::max(1.0, entry.gain.protection) : 1);
  };
  std::ranges::stable_sort(entries, {}, [&](const Entry& entry) {
    return std::tuple(entry.officer->rank < 0, entry.order, battle.won && entry.order == 1 && !entry.sure,
                      entry.order < 2 ? -reach(entry) : 0, entry.behind);
  });

  Offers offers;
  for (const auto& entry : entries) {
    if (offers.officers.size() == kMostOffers) {
      offers.more = search ? entries.size() - kMostOffers : 0;
      break;
    }
    const auto& officer = *entry.officer;
    const auto& own     = officer.bridge;
    const auto& gain    = entry.gain;
    const auto  on      = std::ranges::find(now, &officer, &battle_effects::Seated::officer);
    const auto  seat    = static_cast<size_t>(on - now.begin());
    const bool  aboard  = on != now.end();
    const auto  damage  = entry.weight.most * ship.damage;
    const bool  at_most = entry.weight.most > entry.weight.least * 1.0005;
    Offer       offer{.name   = Plain(officer.name),
                      .rank   = aboard ? on->rank : std::max(officer.rank, 0),
                      .aboard = aboard,
                      .locked = officer.rank < 0};
    offer.effect = EffectOn(own, offer.rank);
    if (aboard && seat != chosen) {
      offer.damage = seat == 0 ? "ist Captain" : "auf Platz " + std::to_string(seat + 1);
      offer.dim    = true;
    } else if (own.name.empty()) {
      offer.damage = "nichts auf der Brücke";
      offer.dim    = true;
    } else if (!Fights(own)) {
      offer.damage = "wirkt nicht im Kampf";
      offer.dim    = true;
    } else if (entry.blocked) {
      offer.damage = entry.blocked;
      offer.dim    = true;
    } else if (battle.won && !gain.more_damage && !gain.more_protection
               && (!gain.Nothing() || (battle.infusion && own.modifier == kInfusion))) {
      const auto compared = Compare(entry.cost, battle.cost);
      offer.damage        = FightsText(entry.cost.fights) != FightsText(battle.cost.fights) || compared == 0
                                ? (compared > 0 ? "bis zu " : "") + FightsText(entry.cost.fights) + " Kämpfe"
                                : (compared > 0 ? "ab " : "") + std::to_string(entry.cost.rounds) + " statt "
                                      + std::to_string(battle.cost.rounds) + " Runden";
      offer.outcome       = compared > 0 && entry.sure ? Outcome::kEnough
                            : compared > 0 && !entry.weight.less_damage && !entry.weight.less_protection
                                ? Outcome::kClose
                                : Outcome::kNotEnough;
      offer.calculated    = true;
    } else if (gain.protection != 1) {
      offer.damage = (gain.at_most ? "Schutz bis " : "Schutz ") + Share(gain.protection);
    } else if (gain.damage == 1 && !(battle.infusion && own.modifier == kInfusion)) {
      offer.damage = gain.brief;
      offer.dim    = gain.Nothing();
    } else {
      offer.damage     = at_most && damage > 1 ? "höchstens " + Share(damage)
                         : at_most             ? "höchstens " + Percent(damage)
                                               : Percent(damage);
      offer.outcome    = OutcomeOf(entry.weight.least * ship.damage, battle.needed);
      if (offer.outcome == Outcome::kNotEnough && OutcomeOf(damage, battle.needed) != Outcome::kNotEnough)
        offer.outcome = Outcome::kClose;
      offer.calculated = true;
    }
    offers.officers.push_back(std::move(offer));
  }
  return offers;
}

// The next higher tier the ship's parts can go to, or the next lower with `step` -1; the program's own without one.
inline int32_t NextTier(const Summary& summary, const Player& player, const Program& program, int32_t step)
{
  const auto  battle   = detail::Read(summary, player);
  const auto& upgrades = battle.upgrades;
  const auto  now      = std::ranges::find(upgrades, program.tier, &detail::Upgrade::tier);
  if (step > 0) {
    const auto next = program.tier == 0 ? upgrades.begin() : now == upgrades.end() ? now : now + 1;
    return next != upgrades.end() ? next->tier : program.tier;
  }
  return program.tier == 0 || now == upgrades.end() || now == upgrades.begin() ? 0 : (now - 1)->tier;
}

// The officer's next rank for the seat, or the one before with `step` -1; the seat's own without one. Never below
// the player's.
inline int32_t NextRank(const Player& player, const Seat& seat, int32_t step)
{
  const auto* officer = seat.officer.empty() ? nullptr : detail::Find(player.officers, seat.officer);
  if (!officer || officer->ranks.empty())
    return seat.rank;
  return std::clamp(seat.rank + step, std::max(officer->rank, 0), static_cast<int32_t>(officer->ranks.size()) - 1);
}

// Does what the clicked box says. `offers` are the ones on screen.
inline void Click(const Summary& summary, const Player& player, const Offers& offers, int32_t action, Program& program)
{
  const auto kind  = action / 100 * 100;
  const auto index = static_cast<size_t>(action % 100);
  if (kind == kSeat && index < program.seats.size())
    program.chosen = static_cast<int32_t>(index);
  else if ((kind == kRankDown || kind == kRankUp) && index < program.seats.size())
    program.seats[index].rank = NextRank(player, program.seats[index], kind == kRankUp ? 1 : -1);
  else if (kind == kTierDown || kind == kTierUp)
    program.tier = NextTier(summary, player, program, kind == kTierUp ? 1 : -1);
  else if (kind == kTake && index < offers.officers.size() && !offers.officers[index].aboard)
    program.seats[static_cast<size_t>(std::clamp(program.chosen, 0, 2))] = {offers.officers[index].name,
                                                                            offers.officers[index].rank};
  else if (kind == kReset)
    program = Begin(summary, player);
  else if (kind == kClear)
    program.search.clear();
}

inline Stage Prepare(const Summary& summary, const Player& player, const Program& program)
{
  using namespace detail;
  Stage stage{.program = program};
  if (!Applies(summary)) {
    stage.closed = "In diesem Kampf traf nichts die Hülle des Gegners. Damit kann das Holodeck nicht rechnen.";
    return stage;
  }
  const auto battle = Read(summary, player);
  for (size_t i = 0; i < stage.seats.size(); ++i) {
    const auto& seat    = program.seats[i];
    const auto  before  = Original(summary, i);
    const auto* officer = seat.officer.empty() ? nullptr : Find(player.officers, seat.officer);
    auto&       card    = stage.seats[i];
    card.place          = i == 0 ? "Captain" : "Platz " + std::to_string(i + 1);
    card.name           = seat.officer.empty() ? "frei" : seat.officer;
    if (officer) {
      card.effect = EffectOn(officer->bridge, seat.rank);
      card.step   = "Rang " + std::to_string(seat.rank + 1);
      card.lower  = NextRank(player, seat, -1) != seat.rank;
      card.higher = NextRank(player, seat, 1) != seat.rank;
      card.raised = seat.rank > officer->rank;
    } else if (!seat.officer.empty()) {
      card.effect = "nicht in deinen Offiziersdaten gefunden";
    }
    if (seat.officer != before)
      card.change = before.empty() ? "neu" : "statt " + before;
    else if (card.raised)
      card.change = "bisher Rang " + std::to_string(officer->rank + 1);
  }
  stage.ship = {.place = "Schiff", .name = summary.sides[0].ship};
  if (battle.ship && !battle.upgrades.empty()) {
    stage.ship.effect = "alle Teile auf dieser Stufe";
    stage.ship.step   = "Stufe " + std::to_string(program.tier > 0 ? program.tier : battle.ship->tier);
    stage.ship.lower  = program.tier > 0;
    stage.ship.higher = NextTier(summary, player, program, 1) != program.tier;
    stage.ship.raised = program.tier > 0;
    if (program.tier > 0)
      stage.ship.change = "bisher Stufe " + std::to_string(battle.ship->tier);
  } else {
    stage.ship.effect = battle.ship ? "schon auf höchster Stufe" : "nicht in deinen Schiffsdaten gefunden";
  }
  stage.offers = Suggest(summary, player, program);
  stage.result = Simulate(summary, player, program);
  return stage;
}

// For a battle that was won: what it cost, what of the player's own would have done better, one change at a time, and
// what each of the crew was worth. Leaves the crew of any other battle as it is.
inline void Improve(const Summary& summary, const Player& player, battle_crew::Crew& crew)
{
  using namespace detail;
  if (!Won(summary))
    return;
  const auto battle = Read(summary, player);
  auto&      win    = crew.win.emplace();
  win.loss          = battle.cost.loss;
  win.rounds        = battle.cost.rounds;
  win.fights        = battle.cost.fights;
  win.hull          = battle.full;
  win.full          = battle.full_known;
  win.repair        = battle.repair;

  // --- What would do better ---
  const auto add = [&](std::string change, std::string effect, const Cost& cost, bool sure) {
    if (Compare(cost, battle.cost) > 0)
      win.better.push_back({std::move(change), std::move(effect), cost.loss, cost.rounds, cost.fights, sure});
  };
  const auto states = StatesOf(battle, battle.bridge);
  for (const auto& officer : player.officers) {
    if (officer.rank < 0 || officer.name.empty())
      continue;
    const auto seat = std::ranges::find(battle.bridge, &officer, &battle_effects::Seated::officer);
    if (seat != battle.bridge.end()) {
      auto next = battle.bridge;
      auto rank = officer.rank + 1;
      if (rank >= static_cast<int32_t>(officer.ranks.size()))
        continue;
      next[static_cast<size_t>(seat - battle.bridge.begin())].rank = rank;
      const auto weight = Weigh(battle, next, false);
      if (!weight.less_damage && !weight.less_protection)
        add(Plain(officer.name) + " auf Rang " + std::to_string(rank + 1), EffectOn(officer.bridge, rank),
            CostOf(battle, weight, {}), SurelyBetter(battle, weight, {}));
      continue;
    }
    // Below deck they are part of the battle's crew.
    if (std::ranges::any_of(summary.below_deck, [&](const auto& name) { return Plain(name) == Plain(officer.name); }))
      continue;
    // Each officer only where they do most.
    size_t best = battle.bridge.size();
    Cost   least;
    bool   sure = false;
    for (size_t i = 0; i < battle.bridge.size(); ++i) {
      auto next = battle.bridge;
      next[i]   = {&officer, officer.rank};
      const auto weight = Weigh(battle, next, false);
      if (weight.less_damage || weight.less_protection)
        continue;
      if (const auto cost = CostOf(battle, weight, {}); best == battle.bridge.size() || Compare(cost, least) > 0) {
        best  = i;
        least = cost;
        sure  = SurelyBetter(battle, weight, {});
      }
    }
    if (best == battle.bridge.size())
      continue;
    const auto  before   = Original(summary, best);
    const bool  maneuver = best == 0 && Fights(officer.maneuver) && !Unfit(officer.maneuver, battle, states);
    const auto& ability  = maneuver ? officer.maneuver : officer.bridge;
    add(Plain(officer.name) + (before.empty() ? " auf den freien Platz" : " statt " + before)
            + (best == 0 ? " als Captain" : ""),
        maneuver ? EffectText(ability, At(ability.values, 0), At(ability.chances, 0)) : EffectOn(ability, officer.rank),
        least, sure);
  }
  const auto sort = [&] {
    std::ranges::stable_sort(win.better, {}, [](const battle_crew::Improvement& row) {
      return std::pair(!row.sure, Order({.loss = row.loss, .rounds = row.rounds, .fights = row.fights}));
    });
  };
  // The best of the crew, and the ship's next tier wherever that comes.
  constexpr size_t kMostRows = 6;
  sort();
  if (win.better.size() > kMostRows)
    win.better.resize(kMostRows);
  if (!battle.upgrades.empty()) {
    const auto& next = battle.upgrades.front();
    const auto  ship = LiftOf(summary, next, battle.ship->hull);
    add("Alle Teile auf Stufe " + std::to_string(next.tier),
        Share(ship.damage) + " Schaden, " + Share(ship.withstands) + " Schutz", CostOf(battle, {}, ship),
        SurelyBetter(battle, {}, ship));
    sort();
  }

  // --- What each of the crew was worth ---
  const auto say = [&](battle_crew::Member& member, const Weight& without, const Gain& gain) {
    const auto cost   = CostOf(battle, without, {});
    const auto fights = std::isfinite(battle.cost.fights) ? std::floor(battle.cost.fights) - std::floor(cost.fights)
                                                          : 0;
    const auto rounds = cost.rounds - battle.cost.rounds;
    member.certainty  = Certainty::kEstimated;
    member.verdict.clear();
    // So many more rounds that the number says nothing.
    constexpr int32_t kDecides = 5;
    if (cost.rounds >= battle.cost.rounds * kDecides) {
      member.verdict = "entscheidend für den Sieg";
      return;
    }
    if (fights >= 1)
      member.verdict = (gain.at_most ? "bringt bis zu " : "bringt ") + Count(static_cast<int64_t>(fights))
                       + (fights < 2 ? " Kampf je Hülle" : " Kämpfe je Hülle");
    if (rounds > 0)
      member.verdict += (member.verdict.empty() ? gain.at_most ? "spart bis zu " : "spart " : ", spart ")
                        + std::to_string(rounds)
                        + (rounds == 1 ? " Runde" : " Runden");
    if (cost.broken > 0 && battle.cost.broken == 0)
      member.verdict += (member.verdict.empty() ? "" : ", ") + std::string("hält deinen Schild oben");
    if (without.less_damage || without.less_protection) {
      const auto* more = without.less_protection ? "schützt" : "macht mehr Schaden";
      if (member.verdict.empty())
        member.certainty = Certainty::kUnknown;
      member.verdict += member.verdict.empty() ? std::string(more) + ", wie viel ist offen" : ", " + std::string(more);
    } else if (member.verdict.empty()) {
      member.verdict = gain.Nothing() && !gain.brief.empty() ? "bringt hier nichts: " + gain.brief
                                                             : "ändert hier kaum etwas";
    }
  };
  const auto worked = [&](const battle_crew::Ability& ability) {
    return Fights(ability) && !Unfit(ability, battle, states)
           && std::ranges::any_of(battle.seen, [&](const auto& seen) { return seen.ability == &ability; });
  };
  for (size_t i = 0; i < summary.bridge.size() + summary.below_deck.size() && i < crew.members.size(); ++i) {
    const bool  below   = i >= summary.bridge.size();
    const auto* officer = Find(player.officers, below ? summary.below_deck[i - summary.bridge.size()]
                                                      : summary.bridge[i].officer);
    if (!officer)
      continue;
    if (below) {
      if (!worked(officer->below) || officer->below.modifier == kInfusion || officer->below.modifier == kPolaronShield)
        continue;
      Weight     without;
      const auto amount = Amount(officer->below, At(officer->below.values, officer->rank),
                                 At(officer->below.chances, officer->rank));
      const auto gain   = WorthOf(battle, officer->below, amount, 0, without.restored);
      without.less_damage     = gain.more_damage;
      without.less_protection = gain.more_protection;
      without.most            = gain.damage;
      if (without.restored == Restored{})
        without.most_withstand = gain.protection;
      say(crew.members[i], without, gain);
    } else if (i < battle.bridge.size() && battle.bridge[i].officer == officer) {
      const bool maneuver = i == 0 && worked(officer->maneuver);
      if (!worked(officer->bridge) && !maneuver)
        continue;
      auto rest = battle.bridge;
      rest[i]   = {};
      const auto& ability = worked(officer->bridge) ? officer->bridge : officer->maneuver;
      Restored    restored;
      const auto  gain    = WorthOf(battle, ability, OnBridge(*officer, officer->rank), 0, restored);
      say(crew.members[i], Weigh(battle, rest, false), gain);
    }
  }
}

// For a battle that was lost: which of the player's other officers would have done most in it. One on the bridge counts
// with what goes with the officer they replace; below deck there is no telling who would make room.
inline void Help(const Summary& summary, const Player& player, battle_crew::Crew& crew)
{
  using namespace detail;
  constexpr size_t kMostRows = 5;
  // Less than this is not worth a change.
  constexpr double kWorth = 1.005;
  crew.candidates.clear();
  if (Won(summary) || summary.sides[1].hull_left <= 0)
    return;
  const auto battle = Read(summary, player);

  struct Helper {
    battle_crew::Member         member;
    const battle_crew::Ability* ability;
    // How many times as near it comes to a win.
    double                      worth;
    // Something without a number comes or goes.
    bool                        open;
  };
  std::vector<Helper> helpers;
  const auto rate = [&](const Weight& weight) {
    return weight.most * Lasts(battle, weight.most_withstand) / std::max(Lasts(battle, 1), 1e-9);
  };
  const auto add = [&](std::string name, const battle_crew::Ability& ability, const std::string& effect,
                       const Weight& weight, const Gain& gain) {
    const auto  worth   = rate(weight);
    const bool  unknown = gain.more_damage || (gain.more_protection && battle.destroyed);
    const auto* lost    = weight.less_protection ? "weniger Schutz" : weight.less_damage ? "weniger Schaden" : "";
    // Without a number for what it brings, what it costs must not be seen already.
    if (unknown ? worth < 1 / kWorth || *lost : worth < kWorth)
      return;
    std::string text;
    const auto  put = [&](const std::string& part) { text += (text.empty() ? "" : ", ") + part; };
    const auto  say = [&](double most, double least, const char* what) {
      if (most >= kWorth)
        put((most > least * 1.0005 ? "bis zu " : "") + Share(most) + what);
    };
    const auto lose = [&](double most, const char* what) {
      if (most <= 1 / kWorth)
        put(Share(most) + what);
    };
    say(weight.most, weight.least, " Schaden");
    if (battle.destroyed)
      say(weight.most_withstand, weight.least_withstand, " Schutz");
    if (unknown)
      put(gain.reason.empty() ? gain.brief : gain.reason);
    lose(weight.most, " Schaden");
    lose(weight.most_withstand, " Schutz");
    if (*lost)
      put(lost);
    helpers.push_back({.member  = {.name      = std::move(name),
                                   .effect    = effect,
                                   .verdict   = std::move(text),
                                   .certainty = unknown ? Certainty::kUnknown : Certainty::kEstimated},
                       .ability = &ability,
                       .worth   = worth,
                       .open    = unknown || *lost});
  };

  // What an ability is worth beside today's crew.
  const auto alone = [&](const battle_crew::Ability& ability, double amount) {
    if (ability.modifier == kPolaronShield) {
      Infusion now;
      for (const auto& move : Moves(battle, battle.bridge))
        if (move.ability->modifier == kPolaronShield)
          (move.ability->operation == kAdd ? now.capacitors : now.raise) += move.after;
      auto with = now;
      (ability.operation == kAdd ? with.capacitors : with.raise) += amount;
      return PolaronGain(battle, now, with);
    }
    Restored restored;
    return WorthOf(battle, ability, 0, amount * WorkShare(battle, ability.conditions), restored);
  };
  // The ranks above are for these.
  const auto counts = [&](const battle_crew::Ability& ability, const States& states) {
    return Fights(ability) && !(battle.infusion && ability.modifier == kInfusion) && !Unfit(ability, battle, states);
  };
  for (const auto& officer : player.officers) {
    const auto name = Plain(officer.name);
    if (officer.rank < 0 || name.empty()
        || std::ranges::find(battle.bridge, &officer, &battle_effects::Seated::officer) != battle.bridge.end()
        || std::ranges::any_of(summary.below_deck, [&](const auto& other) { return Plain(other) == name; }))
      continue;
    if (const auto& below = officer.below; counts(below, battle.states)) {
      const auto gain = alone(below, Amount(below, At(below.values, officer.rank), At(below.chances, officer.rank)));
      Weight     weight{.most = gain.damage, .most_withstand = gain.protection};
      if (!gain.at_most) {
        weight.least           = weight.most;
        weight.least_withstand = weight.most_withstand;
      }
      add(name + " (unter Deck)", below, EffectOn(below, officer.rank), weight, gain);
    }

    // On the bridge only where they do most, and rather where nothing unknown is lost; where that is the same, on a
    // free seat first, and as captain last.
    std::optional<std::pair<Weight, size_t>> best;
    const auto                               order = [&](const Weight& weight, size_t seat) {
      return std::tuple(!weight.less_damage && !weight.less_protection, rate(weight), Original(summary, seat).empty(),
                        seat != 0);
    };
    const auto seated = [&](size_t seat) {
      auto bridge  = battle.bridge;
      bridge[seat] = {&officer, officer.rank};
      return bridge;
    };
    if (!Fights(officer.bridge) && !Fights(officer.maneuver))
      continue;
    for (size_t i = 0; i < battle.bridge.size(); ++i)
      if (auto weight = Weigh(battle, seated(i), false); !best || order(weight, i) > order(best->first, best->second))
        best = {std::move(weight), i};
    const auto& [weight, seat] = *best;
    const auto  bridge = seated(seat);
    const auto  states = StatesOf(battle, bridge);
    const auto  before = Original(summary, seat);
    // The one of the two that does more.
    const battle_crew::Ability* ability = nullptr;
    Gain                        gain;
    std::string                 effect;
    if (counts(officer.bridge, states)) {
      ability = &officer.bridge;
      gain    = alone(*ability, OnBridge(officer, officer.rank));
      effect  = EffectOn(*ability, officer.rank);
    }
    if (seat == 0 && counts(officer.maneuver, states)) {
      const auto& maneuver = officer.maneuver;
      const auto  value    = WithSynergy(bridge, maneuver.values);
      const auto  chance   = WithSynergy(bridge, maneuver.chances);
      auto        other    = alone(maneuver, Amount(maneuver, value, chance));
      if (!ability || other.damage * other.protection > gain.damage * gain.protection) {
        ability = &maneuver;
        gain    = std::move(other);
        effect  = EffectText(maneuver, value, std::min(chance, 1.0));
      }
    }
    if (ability && !gain.Nothing())
      add(name + (before.empty() ? " auf den freien Platz" : " statt " + before) + (seat == 0 ? " als Captain" : ""),
          *ability, effect, weight, gain);
  }

  std::ranges::stable_sort(helpers, {}, [](const Helper& helper) { return std::pair(helper.open, -helper.worth); });
  // Of those that do the same only the best: they are no choice of their own.
  std::vector<const battle_crew::Ability*> shown;
  for (auto& helper : helpers) {
    if (shown.size() == kMostRows)
      break;
    const auto& ability = *helper.ability;
    if (std::ranges::any_of(shown, [&](const auto* other) {
          return other->modifier == ability.modifier && other->target == ability.target && other->stat == ability.stat
                 && other->state == ability.state
                 && (other->operation == ability.operation || ability.modifier == kStatus);
        }))
      continue;
    shown.push_back(&ability);
    crew.candidates.push_back(std::move(helper.member));
  }
}

// One line for the log.
inline std::string Describe(const Stage& stage)
{
  if (!stage.closed.empty())
    return stage.closed;
  std::string text;
  for (const auto& card : stage.seats)
    text += card.name + " " + card.step + ", ";
  const auto& result = stage.result;
  return text + stage.ship.name + " " + stage.ship.step + ": " + (result.damage_at_most ? "at most " : "")
         + std::to_string(result.damage) + " of " + std::to_string(result.needed) + ", withstands "
         + (result.protection_at_most ? "at most " : "") + std::to_string(result.protection) + " of "
         + std::to_string(result.protection_needed) + ", " + result.verdict + " | price: " + result.price
         + " | given up: " + result.given_up + " | counted: " + result.counted + " | useless: " + result.useless
         + " | left out: " + result.left_out + (result.note.empty() ? "" : " | bonuses not there yet");
}
} // namespace battle_holodeck
