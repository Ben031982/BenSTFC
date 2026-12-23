#pragma once

// The battle advisor's look at the crew of a battle against a hostile: what each officer did for its outcome, and which
// ranks, officers and ship tiers of the player's would have won it. Works from the battle's summary and the data
// of the officers and ships alone, without touching the game, so it can be tested. An ability counts as working on this
// enemy when the battle log proves its conditions, so no rule here names an enemy or an officer. German text.

#include "features/battle_ship.h"
#include "features/battle_summary.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace battle_crew
{
using battle_summary::Summary;

enum class Certainty : int32_t {
  // Follows from the report's numbers.
  kCalculated = 0,
  // Assumes that things go on as they did.
  kEstimated,
  // The report does not say.
  kUnknown,
};

struct Ability {
  std::string name;
  // The game's one line about it, with {0:…} for its value and {1:…} for its chance.
  std::string text;
  // What it changes, how, on whom, when and under which conditions, in the game's codes.
  int32_t           modifier  = 0;
  int32_t           operation = 0;
  int32_t           target    = 0;
  int32_t           trigger   = 0;
  int32_t           stat      = 0;
  // The state it puts a ship into, as one of the game's flags.
  int32_t           state     = 0;
  int64_t           faction   = 0;
  std::set<int32_t> conditions;
  // By rank, from the first.
  std::vector<double> values;
  std::vector<double> chances;
  // How many rounds it lasts each time; 0 for the whole battle, or while that is not known.
  int32_t             rounds = 0;
};

struct Cost {
  std::string name;
  int64_t     amount = 0;
  int64_t     have   = 0;
};

struct Rank {
  // Counted from the first shard, not from the last rank.
  int32_t           shards    = 0;
  int32_t           max_level = 0;
  std::vector<Cost> costs;
};

// An amount each for attack, defense and health.
using CoreStats = std::array<double, 3>;

// A step of the officers' bonus: what their values must add up to, and the bonus, both for a hull that counts once.
struct CoreStep {
  double total = 0;
  double bonus = 0;
};

struct Officer {
  std::string       name;
  // The player's rank as a place in `ranks`; -1 for an officer not unlocked.
  int32_t           rank   = -1;
  int32_t           level  = 0;
  int32_t           shards = 0;
  // The synergy group and the class: they decide what a captain's maneuver gains by the other officers.
  int64_t           group  = 0;
  int32_t           kind   = 0;
  // Its values are not by rank: what it is worth alone, then what each officer of the captain's group adds who is of
  // the same class, and who is of another.
  Ability           maneuver;
  Ability           bridge;
  Ability           below;
  std::vector<Rank> ranks;
  // Their own attack, defense and health at their level, before the player's boosts; at the first for one not unlocked.
  CoreStats         values{};
  // The game's id.
  int64_t           id = 0;
};
using Roster = std::vector<Officer>;

// A bonus the player has without the crew, from research, the station or something activated.
struct Bonus {
  int32_t              modifier  = 0;
  int32_t              operation = 0;
  int32_t              target    = 0;
  int32_t              trigger   = 0;
  int64_t              faction   = 0;
  std::set<int32_t>    conditions;
  // The game's battle types it is for; empty for all.
  std::vector<int32_t> battle_types;
  double               value     = 0;
};

// What a kind of ship is, the hostiles' included.
struct HullKind {
  // The game's id of its faction, which some bonuses are for; 0 for none.
  int64_t faction = 0;
  // As Ship::hull.
  int32_t type    = -1;
};

// What a research or a tech does.
struct LevelEffect {
  // Its values by the level of the research or tech, from the first.
  Ability              ability;
  // The game's battle types it is for; empty for all.
  std::vector<int32_t> battle_types;
  // How many rounds it lasts; 0 for the whole battle.
  int32_t              rounds = 0;
};

// A Forbidden or Chaos Tech of the player's.
struct Tech {
  std::string              name;
  int32_t                  tier  = 0;
  int32_t                  level = 0;
  // The game's id of the kind of slot it goes into; a ship has one of each.
  int64_t                  slot  = 0;
  // The ship it is on, as Ship::id; 0 for none.
  int64_t                  ship  = 0;
  // What its tier has unlocked.
  std::vector<LevelEffect> effects;
};

// A skill of a fleet commander.
struct Skill {
  std::string              name;
  // 1 always at work, 2 while the commander is deployed, 3 one of a row, 4 set off by the player.
  int32_t                  kind    = 0;
  // The row it is in.
  int64_t                  row     = 0;
  int32_t                  level   = 0;
  int32_t                  highest = 0;
  // It is at work now.
  bool                     active  = false;
  std::vector<LevelEffect> effects;
};

// A fleet commander of the player's.
struct Commander {
  std::string        name;
  bool               deployed = false;
  std::vector<Skill> skills;
};

// A research that is not at its last level.
struct Research {
  using Effect = LevelEffect;
  std::string                    name;
  // Where the game lists it.
  std::string                    tree;
  int32_t                        level    = 0;
  int32_t                        highest  = 0;
  // The level the research building needs for its first stage; 0 for none.
  int32_t                        building = 0;
  // As far as it goes before it needs another research or building first.
  int32_t                        possible = 0;
  // Its next stage needs something the server does not tell in a way the advisor reads.
  bool                           unknown  = false;
  // What each stage from the next to the last possible one costs.
  std::vector<std::vector<Cost>> costs;
  std::vector<Effect>            effects;
};

// What the player has, as far as the advisor needs it.
struct Player {
  Roster             officers;
  Ships              ships;
  std::vector<Bonus> bonuses;
  // The server has sent the bonuses.
  bool               bonuses_known = false;
  // By the game's id of the hull.
  std::map<int64_t, HullKind> hulls;
  std::vector<Research>       research;
  // The server has sent the player's research and buildings.
  bool                        research_known = false;
  std::vector<Tech>           tech;
  std::vector<Commander>      commanders;
  bool                        free_commander_slot = false;
  // The steps of the officers' bonus, and what the player's boosts add to the officers' values: those that last, and
  // with those that run out.
  std::array<std::vector<CoreStep>, 3> core_steps;
  CoreStats                            core_least{};
  CoreStats                            core_most{};
};

// An officer of the battle's crew: the ability that mattered most and what it was worth here.
struct Member {
  std::string name;
  std::string effect;
  std::string verdict;
  Certainty   certainty = Certainty::kCalculated;
  // The officer's place in the report, the bridge before those below deck, and whether it is the captain's maneuver.
  // Those with two abilities that fight are there once for each.
  size_t      place      = 0;
  bool        maneuver   = false;
  bool        one_of_two = false;
};

// Whether it would have won: not, only with luck, mostly, or surely.
enum class Outcome : int32_t { kNotEnough = 0, kClose, kMostly, kEnough };

// A change to the crew. `infusion` is what it makes of the infusion, in percent of the standard damage.
struct Plan {
  std::string change;
  double      infusion = 0;
  Outcome     outcome  = Outcome::kNotEnough;
  std::string verdict;
  Certainty   certainty = Certainty::kCalculated;
  std::string cost;
  // Shards missing, and how much the player has of what they lack most, from 0 to 1: for the order.
  int64_t     shards   = 0;
  double      coverage = 1;
};

// The ship with all its parts on a higher tier.
struct ShipTier {
  int32_t     tier    = 0;
  // How much more damage it makes and how much more it withstands, in percent.
  double      more    = 0;
  double      safer   = 0;
  // How the battle would have gone with today's crew.
  Outcome     outcome = Outcome::kNotEnough;
  std::string verdict;
  // The ranks that make it sure; empty when none are needed or known.
  std::string sure;
};

// A change that would have made a battle that was won cheaper.
struct Improvement {
  std::string change;
  std::string effect;
  // The hull lost then, the rounds fought, and for how many such battles a full hull would last.
  double      loss   = 0;
  int32_t     rounds = 0;
  double      fights = 0;
  // It does better even without what is only possible.
  bool        sure   = false;
};

// What a battle that was won cost, and what would have done better.
struct Win {
  double                   loss   = 0;
  int32_t                  rounds = 0;
  double                   fights = 0;
  // The hull the fights are counted by: the ship's full one, or the one it began with when that is not known.
  double                   hull = 0;
  bool                     full = false;
  // The share of the hull damage of the round before that was repaired every round; 0 for none.
  double                   repair = 0;
  // The officers' own attack, defense and health are reckoned with.
  bool                     values = false;
  // The best first.
  std::vector<Improvement> better;
};

// A research that helps against the enemy of the battle.
struct Study {
  std::string name;
  std::string tree;
  int32_t     building = 0;
  int32_t     level    = 0;
  int32_t     highest  = 0;
  int32_t     possible = 0;
  // "+1,6 % Schaden" with the next stage, and with as many as are possible now.
  std::string next;
  std::string most;
  // As far as the player's materials last, and what is missing for the next stage and for all that are possible.
  int32_t     affordable = 0;
  std::string missing_next;
  std::string missing_most;
};

// The player's research against the enemy of the battle, the best first.
struct Studies {
  std::vector<Study> top;
  // Those that work in battle, but whose worth here is not known.
  int32_t            open = 0;
  // Why research alone does not win a lost battle; empty where it may or where that is not known.
  std::string        verdict;
};

// A slot of the ship for tech, with the best other tech of the player's for it.
struct Swap {
  std::string place;
  std::string now;
  std::string now_level;
  std::string other;
  std::string where;
  // "Wechseln: bis zu +419 % Schaden", or why not to.
  std::string verdict;
  bool        change = false;
  std::string reason;
};

// What the player can do with a commander.
struct Advice {
  std::string name;
  bool        deployed = false;
  std::string action;
  std::string detail;
  std::string verdict;
  // It helps at all, and by less than one percent.
  bool        good  = false;
  bool        small = false;
  std::string reason;
};

// The tech and the commanders against the enemy of the battle.
struct Fittings {
  std::vector<Swap>   tech;
  std::vector<Advice> commanders;
  // The server has sent the player's commanders.
  bool                known = false;
  // Why these alone do not win a lost battle; empty where they may.
  std::string         verdict;
};

struct Crew {
  std::vector<Member> members;
  // What would have won the battle, first what the player lacks least for; then what would not.
  std::vector<Plan>   plans;
  // The player's other officers who would have done most in a battle that was lost, the best first; battle_holodeck.h
  // fills them. An unknown certainty is for those who help without a number.
  std::vector<Member> candidates;
  // For them the officers' own attack, defense and health are reckoned with.
  bool                values   = false;
  // Infusion now, and needed; 0 when nothing was missing.
  double              infusion = 0;
  double              needed   = 0;
  // The two are the damage of the battle's hits instead, as infusion does not decide the battle.
  bool                damage   = false;
  // The crew's infusion officers are among the player's, so its ranks could be tried.
  bool                known    = false;
  // The ship of the battle, "SNAKEHEAD, Stufe 5, Level 25", and what higher tiers would do; empty when not known.
  std::string           ship;
  std::vector<ShipTier> tiers;
  // More to say below the tables.
  std::vector<std::string> notes;
  // The ship's tech that was reckoned with, as a sentence; empty for none.
  std::string              tech;
  // Only for a battle that was won.
  std::optional<Win>       win;
  // None while the server has not sent the player's research.
  std::optional<Studies>   studies;
  // None while neither tech nor commanders are known.
  std::optional<Fittings>  fittings;
};

namespace detail
{
  constexpr int32_t kInfusion      = 94005;
  constexpr int32_t kPolaronShield = 94006;
  constexpr int32_t kApexShredder  = 76001;
  constexpr int32_t kApexBarrier   = 67001;
  constexpr int32_t kIsolyticShield = 808;
  constexpr int32_t kIsolytic      = 707;
  constexpr int32_t kStatus        = 18;
  // How an ability changes a value: by an amount, or by a share of it.
  constexpr int32_t kAdd    = 1;
  constexpr int32_t kShare  = 3;
  constexpr int32_t kEnemy  = 6;
  // The enemy is of the ability's own group, which only its text names.
  constexpr int32_t kOfGroup = 17;
  // The enemy is no player, and no armada: true for every battle the advisor judges.
  constexpr std::array<int32_t, 2> kHostile{27, 131};
  // Only against squadrons, all of them, single ones or raids: from the texts of the infusion officers.
  constexpr std::array<int32_t, 3> kSquadrons{97005, 69001, 97001};
  // How much less the same crew did with bad luck, in four reports of the same ship.
  constexpr double kLuck = 1.14;
  // With less to spare than this, a battle is as likely lost as won.
  constexpr double kReserve = 1.08;

  enum class Effect : int32_t { kOther = 0, kInfusion, kDamage, kIsolytic, kProtection, kStatus, kNotInBattle, kNone };

  inline Effect EffectOf(const Ability& ability)
  {
    const auto is = [&](std::initializer_list<int32_t> modifiers)
    { return std::ranges::find(modifiers, ability.modifier) != modifiers.end(); };
    // Weapon damage. An officer without a maneuver has it too, with nothing to change it by.
    if (ability.modifier == 2 && std::ranges::none_of(ability.values, [](double value) { return value != 0; }))
      return Effect::kNone;
    if (ability.modifier == kInfusion)
      return Effect::kInfusion;
    if (ability.modifier == kStatus)
      return Effect::kStatus;
    if (ability.modifier == kApexShredder)
      return Effect::kDamage;
    const bool enemy = ability.target == kEnemy;
    if (ability.modifier == kIsolytic)
      return enemy ? Effect::kProtection : Effect::kIsolytic;
    // Weapon damage, shots, piercing, critical hits and the officers' attack. The same on the enemy protects the
    // player.
    if (is({2, 3, 6, 7, 8, 9, 10, 56, 74}))
      return enemy ? Effect::kProtection : Effect::kDamage;
    // Mitigation, hull, shield, repair, and the officers' defense and health; on the enemy it means damage.
    if (is({11, 12, 13, 16, 17, 57, 58, 60, 61, 73, 76, 225, kIsolyticShield, kApexBarrier, kPolaronShield}))
      return enemy ? Effect::kDamage : Effect::kProtection;
    // Mining, cargo, speed, range, loot, repair time and costs, experience, reputation.
    if (is({23,    24,    25,    29,    62,    63,    64,    66,    67,    77,    78,    79,   83,
            105,   106,   145,   147,   149,   150,   151,   205,   209,   215,   216,   242,  244,
            252,   253,   65003, 67003, 71001, 75004, 78010, 84004, 92002, 93007, 93009, 95040}))
      return Effect::kNotInBattle;
    return Effect::kOther;
  }

  // Without the soft hyphens some names carry.
  inline std::string Plain(std::string_view text)
  {
    std::string plain;
    for (size_t i = 0; i < text.size(); ++i)
      if (text.substr(i, 2) == "\xC2\xAD")
        ++i;
      else
        plain += text[i];
    return plain;
  }

  inline std::string Count(int64_t value)
  { return battle_summary::Grouped(std::to_string(value)); }

  inline void AddCosts(std::vector<Cost>& costs, const std::vector<Cost>& more)
  {
    for (const auto& cost : more)
      if (const auto same = std::ranges::find(costs, cost.name, &Cost::name); same == costs.end())
        costs.push_back(cost);
      else
        same->amount += cost.amount;
  }

  // How much of what is needed the player has: 1 when nothing is missing.
  inline double Coverage(int64_t have, int64_t needed)
  { return needed <= 0 ? 1 : std::clamp(static_cast<double>(have) / static_cast<double>(needed), 0.0, 1.0); }

  inline double At(const std::vector<double>& values, int32_t rank)
  { return rank >= 0 && static_cast<size_t>(rank) < values.size() ? values[static_cast<size_t>(rank)] : 0; }

  inline std::string Value(double value, bool percent)
  {
    if (percent)
      value *= 100;
    const auto tenths = std::llround(std::abs(value) * 10);
    return (value < 0 ? "-" : "") + Count(tenths / 10)
           + (tenths % 10 ? "," + std::to_string(tenths % 10) : "") + (percent ? " %" : "");
  }

  // The ability's line with its numbers in place, without markup and without whom it works on, as far as that comes
  // last: "+50.000 Infusionskondensatoren".
  inline std::string EffectText(const Ability& ability, double value, double chance)
  {
    std::string text;
    size_t      numbers_end = 0;
    for (size_t i = 0; i < ability.text.size(); ++i) {
      const auto c   = ability.text[i];
      const auto end = c == '<' ? ability.text.find('>', i) : c == '{' ? ability.text.find('}', i) : std::string::npos;
      if (end == std::string::npos) {
        text += c == '\n' ? ' ' : c;
        continue;
      }
      if (c == '{') {
        const auto field = std::string_view(ability.text).substr(i + 1, end - i - 1);
        if (field.starts_with('0') || field.starts_with('1'))
          text += Value(field.starts_with('0') ? value : chance, field.contains('%'));
        numbers_end = text.size();
      }
      i = end;
    }
    for (const auto* whom : {" gegen ", " auf FKR-"})
      if (const auto at = text.find(whom, numbers_end); numbers_end > 0 && at != std::string::npos && at > 12)
        text.resize(at);
    // What is left of a condition that named whom: ", wenn du".
    if (const auto at = text.rfind(", wenn"); numbers_end > 0 && at != std::string::npos && text.size() - at < 12)
      text.resize(at);
    while (!text.empty() && (text.back() == '.' || text.back() == ' ' || text.back() == ','))
      text.pop_back();
    return Plain(text);
  }

  inline const Officer* Find(const Roster& roster, std::string_view name)
  {
    const auto plain = Plain(name);
    const auto found = std::ranges::find(roster, plain, [](const Officer& officer) { return Plain(officer.name); });
    return found != roster.end() ? &*found : nullptr;
  }

  // An ability the battle log saw at work, and the value it had there.
  struct Seen {
    const Officer* officer;
    const Ability* ability;
    double         value;
  };

  inline std::vector<Seen> SeenIn(const Summary& summary, const Roster& roster)
  {
    std::vector<Seen> seen;
    for (const auto& fired : summary.fired)
      if (const auto* officer = Find(roster, fired.figure))
        for (const auto* ability : {&officer->maneuver, &officer->bridge, &officer->below})
          if (!ability->name.empty() && Plain(ability->name) == Plain(fired.ability)) {
            seen.push_back({officer, ability, battle_summary::detail::Real(fired.value).value_or(0)});
            break;
          }
    return seen;
  }

  // Whether the battle proves that the ability works on this enemy.
  inline bool Works(const Ability& ability, const std::vector<Seen>& seen)
  {
    // The group is the same when the faction is, or a further condition of the same group's (the large codes).
    if (ability.conditions.contains(kOfGroup))
      return std::ranges::any_of(seen, [&](const Seen& other) {
        if (other.ability == &ability)
          return true;
        return other.ability->conditions == ability.conditions && other.ability->faction == ability.faction
               && (ability.faction > 0
                   || std::ranges::any_of(ability.conditions, [](int32_t code) { return code > 1000; }));
      });
    return std::ranges::all_of(ability.conditions, [&](int32_t code) {
      return std::ranges::find(kHostile, code) != kHostile.end()
             || std::ranges::any_of(seen, [&](const Seen& other) { return other.ability->conditions.contains(code); });
    });
  }

  inline double Hull(const battle_summary::DamageTable& table)
  { return table.standard.hull + table.isolytic.hull + table.polaron.hull + table.infusion.hull + table.other.hull; }

  // Infusion capacitors and what they are raised by: every 1,000 turn 1 % of the standard damage into infusion.
  struct Infusion {
    double capacitors = 0;
    double raise      = 0;

    void Add(const Ability& ability, double value)
    {
      if (ability.modifier == kInfusion && ability.operation == kAdd)
        capacitors += value;
      else if (ability.modifier == kInfusion && ability.operation == kShare)
        raise += value;
    }
    double Percent() const
    { return capacitors * (1 + raise) / 1000; }
  };

  // What taking `officer` to `rank` costs from now on, summed over the ranks.
  struct Bill {
    int64_t           shards = 0;
    int32_t           level  = 0;
    std::vector<Cost> costs;
  };

  inline Bill BillFor(const Officer& officer, int32_t rank)
  {
    Bill bill;
    for (auto i = officer.rank + 1; i <= rank && static_cast<size_t>(i) < officer.ranks.size(); ++i)
      AddCosts(bill.costs, officer.ranks[static_cast<size_t>(i)].costs);
    if (rank > officer.rank && static_cast<size_t>(rank) < officer.ranks.size())
      bill.shards = std::max(0, officer.ranks[static_cast<size_t>(rank)].shards - officer.shards);
    if (rank > 0 && static_cast<size_t>(rank) < officer.ranks.size()) {
      // The game wants the last rank's top level first.
      const auto level = officer.ranks[static_cast<size_t>(rank) - 1].max_level;
      bill.level       = level > officer.level ? level : 0;
    }
    return bill;
  }

  // Names these ranks as the plan's change and adds up what they cost.
  inline void Promote(Plan& plan, const std::vector<std::pair<const Officer*, int32_t>>& ranks)
  {
    std::vector<Cost>        costs;
    std::vector<std::string> parts;
    for (const auto& [officer, rank] : ranks) {
      const auto name = Plain(officer->name);
      const auto bill = BillFor(*officer, rank);
      plan.change += (plan.change.empty() ? "" : " + ") + name + " auf Rang " + std::to_string(rank + 1);
      plan.shards += bill.shards;
      plan.coverage = std::min(plan.coverage, Coverage(officer->shards, officer->shards + bill.shards));
      if (bill.shards > 0)
        parts.push_back((ranks.size() > 1 ? name + ": " : std::string()) + Count(bill.shards) + " Splitter fehlen");
      AddCosts(costs, bill.costs);
    }
    if (plan.shards == 0)
      parts.push_back("Splitter vorhanden");
    bool missing = false;
    for (const auto& cost : costs)
      if (cost.amount > cost.have) {
        missing       = true;
        plan.coverage = std::min(plan.coverage, Coverage(cost.have, cost.amount));
        parts.push_back(Count(cost.amount) + " " + cost.name + ", es fehlen\xC2\xA0" + Count(cost.amount - cost.have));
      }
    if (!missing)
      parts.push_back("Material vorhanden");
    for (const auto& part : parts)
      plan.cost += (plan.cost.empty() ? "" : " · ") + part;
  }

  // The round the enemy's hull would have ended in with `factor` times the damage by the hits; 0 when it would not.
  inline int32_t WinRound(const Summary& summary, double factor)
  {
    const auto fought = summary.table_taken.decays > 0 ? summary.table_taken.decay_round - 1 : summary.rounds;
    if (fought <= 0)
      return 0;
    const auto beyond = std::max(0.0, battle_summary::BeyondHits(summary)) / fought;
    auto       left   = summary.sides[1].hull;
    for (int32_t i = 0; i < fought; ++i) {
      if (static_cast<size_t>(i) < summary.hull_by_round.size())
        left -= summary.hull_by_round[static_cast<size_t>(i)] * factor;
      left -= beyond;
      if (left <= summary.sides[1].hull * 1e-6)
        return i + 1;
    }
    return 0;
  }

  inline Outcome OutcomeOf(double infusion, double needed)
  {
    // A hair below what is needed is rounding.
    return infusion >= needed * kLuck      ? Outcome::kEnough
           : infusion >= needed * kReserve ? Outcome::kMostly
           : infusion >= needed * 0.9999   ? Outcome::kClose
                                           : Outcome::kNotEnough;
  }

  // `factor` is how many times the damage of the battle it makes. `longer` when that is enough only because the ship
  // lasts longer.
  inline std::string Verdict(Outcome outcome, const Summary& summary, double factor, bool longer = false)
  {
    if (outcome == Outcome::kNotEnough)
      return "reicht nicht";
    if (outcome == Outcome::kClose)
      return "knapp, nur mit Glück";
    std::string verdict = outcome == Outcome::kEnough ? "reicht" : "reicht meist";
    if (longer)
      return verdict + ", weil du länger durchhältst";
    if (const auto round = WinRound(summary, factor); round > 0)
      verdict += ", Sieg etwa in Runde " + std::to_string(round);
    return verdict;
  }

  // The crew's infusion officers at every set of ranks from today's on.
  class Ladder
  {
  public:
    using Ranks = std::vector<int32_t>;

    // `measured` is the infusion with today's ranks.
    Ladder(const std::vector<const Officer*>& bridge, const std::vector<Seen>& seen, double measured)
        : measured(measured)
    {
      for (const auto* officer : bridge)
        if (officer->bridge.modifier == kInfusion && Works(officer->bridge, seen) && officer->rank >= 0) {
          officers.push_back(officer);
          today.push_back(officer->rank);
        }
      now = Sum(today);
    }

    double Percent(const Ranks& ranks) const
    { return now > 0 ? Sum(ranks) / now * measured : measured; }

    // Every set of ranks that reaches `goal` and of which none can be one lower.
    std::vector<Ranks> Smallest(double goal) const
    {
      std::vector<Ranks> sets;
      if (now <= 0)
        return sets;
      auto ranks = today;
      while (true) {
        if (ranks != today && Percent(ranks) >= goal) {
          bool smallest = true;
          for (size_t i = 0; i < ranks.size() && smallest; ++i)
            if (ranks[i] > today[i]) {
              auto lower = ranks;
              --lower[i];
              smallest = Percent(lower) < goal;
            }
          if (smallest)
            sets.push_back(ranks);
        }
        size_t i = 0;
        while (i < ranks.size() && static_cast<size_t>(++ranks[i]) >= officers[i]->ranks.size()) {
          ranks[i] = today[i];
          ++i;
        }
        if (i == ranks.size())
          return sets;
      }
    }

    // One officer's next rank each.
    std::vector<Ranks> Next() const
    {
      std::vector<Ranks> sets;
      for (size_t i = 0; i < today.size() && now > 0; ++i)
        if (auto next = today; static_cast<size_t>(++next[i]) < officers[i]->ranks.size())
          sets.push_back(std::move(next));
      return sets;
    }

    // The change to these ranks with its costs, still without a verdict.
    Plan To(const Ranks& ranks) const
    {
      Plan                                            plan{.infusion = Percent(ranks)};
      std::vector<std::pair<const Officer*, int32_t>> raised;
      for (size_t i = 0; i < ranks.size(); ++i)
        if (ranks[i] != today[i])
          raised.emplace_back(officers[i], ranks[i]);
      Promote(plan, raised);
      return plan;
    }

  private:
    double Sum(const Ranks& ranks) const
    {
      Infusion infusion;
      for (size_t i = 0; i < officers.size(); ++i)
        infusion.Add(officers[i]->bridge, At(officers[i]->bridge.values, ranks[i]));
      return infusion.Percent();
    }

    std::vector<const Officer*> officers;
    Ranks                       today;
    double                      measured;
    double                      now = 0;
  };

  // What wins first, of that what the player lacks least for; the best three of it. Then what may win, and what does
  // not, as far as there is room.
  inline void Choose(std::vector<Plan>& plans)
  {
    const auto wins  = [](const Plan& plan) { return plan.outcome >= Outcome::kMostly; };
    const auto order = [&](const Plan& plan) {
      return std::tuple(!wins(plan), plan.outcome == Outcome::kNotEnough, -plan.coverage, -plan.infusion);
    };
    std::ranges::stable_sort(plans, [&](const Plan& a, const Plan& b) { return order(a) < order(b); });
    int32_t won = 0;
    std::erase_if(plans, [&](const Plan& plan) { return wins(plan) && ++won > 3; });
    if (plans.size() > 6)
      plans.resize(6);
  }

  // What a further upgraded ship is worth in a battle, each as so many times what the battle had.
  struct Lift {
    double damage     = 1;
    double hull       = 1;
    // How many times less of the same hits its hull takes.
    double protection = 1;
    // What it withstands with all of that.
    double withstands = 1;
    // How many times less of the same hits arrives, and how many times the shield, for who knows the hits one by one.
    double defended = 1;
    double shield   = 1;
  };

  inline Lift LiftOf(const Summary& summary, const Upgrade& upgrade, int32_t hull)
  {
    constexpr double kMost  = 10;
    const auto&      own    = summary.sides[0];
    const auto&      enemy  = summary.sides[1];
    const auto&      dealt  = summary.table_dealt;
    const auto&      taken  = summary.table_taken;
    Lift             lift{.damage = upgrade.damage, .hull = upgrade.hull, .shield = upgrade.shield};

    // Piercing and defenses are about standard damage only.
    const auto  mitigated = [](double amount, double raw) { return raw > 0 ? amount / raw : 0; };
    const auto  hull_out  = Hull(dealt);
    const auto& mine      = own.stats;
    if (hull_out > 0 && mine.armor_piercing > 0 && mine.shield_piercing > 0 && mine.accuracy > 0) {
      Ratios times;
      for (size_t i = 0; i < times.size(); ++i)
        times[i] = 1 / upgrade.piercing[i];
      lift.damage *= Part(dealt.standard.hull / hull_out,
                          Through({enemy.stats.armor / mine.armor_piercing,
                                   enemy.stats.deflection / mine.shield_piercing, enemy.stats.dodge / mine.accuracy},
                                  mitigated(summary.dealt.mitigated, dealt.standard.raw), times, -1));
    }
    const auto hull_in = Hull(taken);
    if (hull_in <= 0) {
      lift.withstands = lift.hull;
      return lift;
    }
    double      defended = 1;
    const auto& theirs   = enemy.stats;
    if (theirs.armor_piercing > 0 && theirs.shield_piercing > 0 && theirs.accuracy > 0)
      defended = 1 / Part(taken.standard.hull / hull_in,
                          Through({own.stats.armor / theirs.armor_piercing,
                                   own.stats.deflection / theirs.shield_piercing, own.stats.dodge / theirs.accuracy},
                                  mitigated(summary.taken.mitigated, taken.standard.raw), upgrade.defenses, hull));
    // More shield helps only once the shield was gone, and only against what it stops.
    const auto shield = own.shield_left > 0
                            ? 0
                            : std::min(own.shield * (upgrade.shield - 1), taken.standard.hull + taken.isolytic.hull);
    lift.defended     = defended;
    lift.protection   = std::min(kMost, defended * hull_in / std::max(hull_in - shield, hull_in / kMost));
    // A destroyed ship had this shield besides its hull. The hits go on once both are gone.
    lift.withstands = own.hull_left <= 0 ? defended * (lift.hull + shield / hull_in) : lift.hull * lift.protection;
    return lift;
  }

  // The ship's next three tiers, and the first one that is enough with today's crew when it comes later. `measured` is
  // what the battle had of the infusion, `today` what today's ranks make of it.
  inline void JudgeShip(Crew& crew, const Summary& summary, const std::vector<Upgrade>& upgrades, int32_t hull,
                        const Ladder* ladder, double measured, double today)
  {
    // A ship the enemy destroyed fights on for as long as it withstands more; the round limit does not wait.
    const bool lasts = summary.sides[0].hull_left <= 0 && summary.table_taken.decays == 0;
    if (!upgrades.empty() && summary.table_taken.decays > 0)
      crew.notes.push_back("Mehr Schutz hilft hier nicht: Das Rundenlimit hat den Kampf entschieden, nur Schaden "
                           "zählt.");
    for (size_t i = 0; i < upgrades.size(); ++i) {
      const auto& upgrade = upgrades[i];
      const auto  lift    = LiftOf(summary, upgrade, hull);
      const auto  total   = lift.damage * (lasts ? lift.withstands : 1);
      const auto  outcome = OutcomeOf(today * total, crew.needed);
      if (i >= 3 && outcome != Outcome::kEnough)
        continue;
      ShipTier tier{.tier    = upgrade.tier,
                    .more    = (lift.damage - 1) * 100,
                    .safer   = (lift.withstands - 1) * 100,
                    .outcome = outcome,
                    .verdict = Verdict(outcome, summary, today * lift.damage / measured,
                                       today * lift.damage < crew.needed * 0.9999)};
      if (ladder && outcome != Outcome::kEnough) {
        Plan best;
        for (const auto& ranks : ladder->Smallest(crew.needed * kLuck / total))
          if (auto plan = ladder->To(ranks); best.change.empty() || plan.coverage > best.coverage)
            best = std::move(plan);
        tier.sure = best.change.empty() ? "auch nicht mit höchsten Rängen" : best.change;
      }
      crew.tiers.push_back(std::move(tier));
      if (outcome == Outcome::kEnough)
        return;
    }
    if (!upgrades.empty())
      crew.notes.push_back("Mit der heutigen Crew reicht das Schiff allein auch auf Stufe "
                           + std::to_string(upgrades.back().tier) + " nicht sicher.");
  }
} // namespace detail

// The crew and ship of a battle of two sides, the player's first, with the player's officers and ships as they are now.
inline Crew Assess(const Summary& summary, const Roster& roster, const Ships& ships = {})
{
  using namespace detail;
  using battle_summary::PercentLeft;
  Crew        crew;
  const auto& player    = summary.sides[0];
  const auto& enemy     = summary.sides[1];
  const auto& dealt     = summary.table_dealt;
  const auto& taken     = summary.table_taken;
  const auto  seen      = SeenIn(summary, roster);
  const bool  won       = enemy.hull > 0 && enemy.hull_left <= 0 && player.hull_left > 0;
  const bool  destroyed = player.hull > 0 && player.hull_left <= 0;
  const auto  worn      = player.hull > 0 ? Hull(taken) / player.hull : 0;
  const auto  hull      = Hull(dealt);
  const auto  missing   = summary.hull_out > 0 ? std::max(0.0, enemy.hull_left) / summary.hull_out : 0;
  // Infusion decides the battle when it is what reaches the hull.
  const bool  infusion  = hull > 0 && dealt.infusion.hull >= hull * 0.95 && dealt.standard.raw > 0;
  const bool  isolytic  = hull > 0 && dealt.isolytic.hull >= hull * 0.05;
  // Protection was no matter: hardly any hull damage, or little of it when the round limit ended the battle.
  const bool  safe      = worn < 0.25 || (taken.decays > 0 && worn < 0.5);
  const auto  beyond    = battle_summary::BeyondHits(summary);

  // --- What each officer did ---
  const auto judge = [&](const std::string& name, const std::vector<const Ability*>& abilities, const Officer* officer,
                         bool below) {
    Member member{.name = Plain(name) + (below ? " (unter Deck)" : "")};
    if (!officer) {
      member.verdict   = "nicht in deinen Offiziersdaten gefunden";
      member.certainty = Certainty::kUnknown;
      return member;
    }
    // Of a captain's two abilities, the one that matters more to the outcome.
    const auto matters = [&](const Ability* ability) {
      const auto effect = EffectOf(*ability);
      return effect == Effect::kInfusion     ? 5
             : effect == Effect::kDamage     ? 4
             : effect == Effect::kIsolytic   ? 3
             : effect == Effect::kProtection ? 2
             : effect == Effect::kNotInBattle ? 0
             : effect == Effect::kNone        ? -1
                                              : 1;
    };
    const auto* ability = *std::ranges::max_element(abilities, {}, matters);
    const auto  found   = std::ranges::find(seen, ability, &Seen::ability);
    const bool  fired   = found != seen.end();
    const auto  chance  = At(ability->chances, officer->rank);
    // The log has the value of the battle, except for a chance, where it is the state's.
    const auto  value   = fired && found->value != 0 ? found->value : At(ability->values, officer->rank);
    member.effect       = EffectText(*ability, value, chance);
    const auto rank     = "Rang " + std::to_string(officer->rank + 1) + " von " + std::to_string(officer->ranks.size());
    const auto effect   = EffectOf(*ability);
    if (effect == Effect::kNotInBattle || effect == Effect::kNone) {
      member.verdict = "wirkt nicht im Kampf";
    } else if (!fired) {
      member.verdict = "hat laut Kampflog nicht ausgelöst";
    } else if (effect == Effect::kInfusion && infusion) {
      member.verdict = (ability->operation == kAdd ? "entscheidend, " : "verstärkt die Infusion, ") + rank;
    } else if (effect == Effect::kInfusion || effect == Effect::kDamage) {
      member.verdict   = "mehr Schaden, " + rank;
      member.certainty = Certainty::kEstimated;
    } else if (effect == Effect::kIsolytic) {
      member.verdict   = isolytic ? "mehr Schaden, " + rank : "bringt hier nichts, trifft nicht die Hülle";
      member.certainty = isolytic ? Certainty::kEstimated : Certainty::kCalculated;
    } else if (effect == Effect::kProtection) {
      const auto lost = PercentLeft(worn, 1) + " Hüllenschaden";
      member.verdict  = safe                               ? "Schutz war nicht knapp: " + lost
                        : destroyed && taken.decays == 0 ? "wichtig, dein Schutz war knapp"
                                                           : "Schutz half: " + lost;
    } else if (effect == Effect::kStatus && ability->target == kEnemy && ability->text.contains("Brennen")
               && beyond > 0) {
      member.verdict   = "hilft: rund " + PercentLeft(beyond, enemy.hull) + " der Gegnerhülle";
      member.certainty = Certainty::kEstimated;
    } else if (effect == Effect::kStatus && ability->target != kEnemy && ability->text.contains("Moral")) {
      member.verdict   = "mehr Durchschlag, " + rank;
      member.certainty = Certainty::kEstimated;
    } else {
      member.verdict   = "Nutzen hier nicht messbar";
      member.certainty = Certainty::kUnknown;
    }
    return member;
  };
  std::vector<const Officer*> bridge;
  std::set<std::string>       aboard;
  for (const auto& seat : summary.bridge) {
    const auto*                 officer = Find(roster, seat.officer);
    std::vector<const Ability*> abilities;
    if (officer) {
      bridge.push_back(officer);
      abilities.push_back(&officer->bridge);
      if (!seat.maneuver.empty())
        abilities.push_back(&officer->maneuver);
    }
    aboard.insert(Plain(seat.officer));
    const auto place  = static_cast<size_t>(&seat - summary.bridge.data());
    const auto fights = [](const Ability* ability) {
      const auto effect = EffectOf(*ability);
      return effect != Effect::kNotInBattle && effect != Effect::kNone;
    };
    // Two that fight are judged one by one, or the verdict on one would stand beside the other.
    if (abilities.size() == 2 && std::ranges::all_of(abilities, fights)) {
      for (const bool maneuver : {true, false}) {
        auto member       = judge(seat.officer, {abilities[maneuver ? 1 : 0]}, officer, false);
        member.name      += maneuver ? " (Captain-Manöver)" : " (Brücke)";
        member.place      = place;
        member.maneuver   = maneuver;
        member.one_of_two = true;
        crew.members.push_back(std::move(member));
      }
      continue;
    }
    crew.members.push_back(judge(seat.officer, abilities, officer, false));
    crew.members.back().place = place;
  }
  for (const auto& name : summary.below_deck) {
    const auto* officer = Find(roster, name);
    aboard.insert(Plain(name));
    crew.members.push_back(
        judge(name, officer ? std::vector<const Ability*>{&officer->below} : std::vector<const Ability*>{}, officer,
              true));
    crew.members.back().place = summary.bridge.size() + static_cast<size_t>(&name - summary.below_deck.data());
  }
  if (won || missing <= 0)
    return crew;

  // --- The ship ---
  const auto  fought   = taken.decays > 0 ? taken.decay_round - 1 : summary.rounds;
  const auto* ship     = FindShip(ships, player.ship, player.ship_level);
  const auto  upgrades = ship ? Upgrades(*ship, fought) : std::vector<Upgrade>{};
  if (ship)
    crew.ship = ship->name + ", Stufe " + std::to_string(ship->tier) + ", Level " + std::to_string(ship->level);

  // --- What would have won ---
  if (infusion) {
    Infusion then, today;
    for (const auto& entry : seen)
      then.Add(*entry.ability, entry.value);
    for (const auto* officer : bridge)
      if (Works(officer->bridge, seen))
        today.Add(officer->bridge, At(officer->bridge.values, officer->rank));
    const auto measured = dealt.infusion.raw / dealt.standard.raw * 100;
    // Something else than the crew adds to the infusion when its abilities do not make up what was measured.
    const bool exact    = then.Percent() > 0 && std::abs(then.Percent() / measured - 1) < 0.01;
    const auto sure     = exact ? Certainty::kCalculated : Certainty::kEstimated;
    crew.needed         = measured * (1 + missing);
    // Today's ranks may be higher than the battle's.
    crew.infusion       = then.Percent() > 0 && today.Percent() > 0 ? measured * today.Percent() / then.Percent()
                                                                    : measured;
    crew.known = today.Percent() > 0;
    if (crew.known && crew.infusion >= crew.needed)
      crew.notes.push_back("Seit diesem Kampf hast du befördert: Mit den heutigen Rängen kommst du auf "
                           + battle_summary::AtLeast(std::round(crew.infusion * 10) / 10) + " % Infusion.");
    // A hair below what is needed is rounding.
    const auto needed_least = crew.needed * 0.9999;
    const auto judge_plan   = [&](Plan plan, Certainty certainty) {
      plan.certainty = certainty;
      plan.outcome   = OutcomeOf(plan.infusion, crew.needed);
      plan.verdict   = Verdict(plan.outcome, summary, plan.infusion / measured);
      crew.plans.push_back(std::move(plan));
    };
    const Ladder ladder(bridge, seen, crew.infusion);
    if (crew.known) {
      std::set<Ladder::Ranks> chosen;
      for (const auto goal : {needed_least, crew.needed * kReserve, crew.needed * kLuck})
        for (auto& ranks : ladder.Smallest(goal))
          chosen.insert(std::move(ranks));
      for (auto& ranks : ladder.Next())
        if (ladder.Percent(ranks) < needed_least)
          chosen.insert(std::move(ranks));
      for (const auto& ranks : chosen)
        judge_plan(ladder.To(ranks), sure);
    }

    // An officer of the player's in place of one on the bridge who adds no infusion; the captain stays.
    std::vector<std::string> useless;
    for (const auto& officer : roster) {
      if (officer.rank < 0 || officer.bridge.modifier != kInfusion || aboard.contains(Plain(officer.name)))
        continue;
      if (!Works(officer.bridge, seen)) {
        const auto& conditions = officer.bridge.conditions;
        if (crew.known
            && std::ranges::any_of(kSquadrons, [&](int32_t code) { return conditions.contains(code); }))
          useless.push_back(Plain(officer.name));
        continue;
      }
      for (size_t i = 1; i < bridge.size() && crew.known; ++i) {
        if (bridge[i]->bridge.modifier == kInfusion)
          continue;
        auto with = today;
        with.Add(officer.bridge, At(officer.bridge.values, officer.rank));
        Plan plan{.change   = Plain(officer.name) + " statt " + Plain(bridge[i]->name),
                  .infusion = crew.infusion * with.Percent() / today.Percent(),
                  .cost     = "sofort möglich"};
        if (EffectOf(bridge[i]->bridge) == Effect::kProtection)
          plan.cost += bridge[i]->bridge.modifier == kPolaronShield ? ", Polaron-Schutz entfällt" : ", Schutz entfällt";
        // Another officer brings values of their own to the ship, which this leaves out.
        judge_plan(std::move(plan), Certainty::kEstimated);
        break;
      }
    }
    Choose(crew.plans);
    if (!useless.empty()) {
      std::string names;
      for (size_t i = 0; i < useless.size(); ++i)
        names += (i == 0 ? "" : i + 1 == useless.size() ? " und " : ", ") + useless[i];
      crew.notes.push_back("Nicht einwechseln: " + names + ". Ihre Infusion gilt nur gegen Geschwader.");
    }
    if (!crew.known)
      crew.notes.push_back("Für diese Crew lassen sich keine Ränge durchrechnen: Ihre Infusionsoffiziere stehen nicht "
                           "in deinen Offiziersdaten.");
    else if (crew.infusion < needed_least
             && std::ranges::all_of(crew.plans, [](const Plan& p) { return p.outcome == Outcome::kNotEnough; }))
      crew.notes.push_back("Mit den Rängen dieser Crew allein ist der Gegner nicht zu schaffen.");
    JudgeShip(crew, summary, upgrades, ship ? ship->hull : -1, crew.known ? &ladder : nullptr, measured, crew.infusion);
  } else if (!upgrades.empty()) {
    // Every hit grows with the weapons, whatever its kind.
    crew.damage   = true;
    crew.infusion = 100;
    crew.needed   = 100 * (1 + missing);
    JudgeShip(crew, summary, upgrades, ship->hull, nullptr, 100, 100);
  }
  return crew;
}

// The change to name first: of those that win, the one the player lacks least for; else one that may win. Null without.
inline const Plan* Best(const Crew& crew)
{ return !crew.plans.empty() && crew.plans.front().outcome != Outcome::kNotEnough ? &crew.plans.front() : nullptr; }
} // namespace battle_crew
