#pragma once

// The battle summary of [ngo] battle_summary, without touching the game so it can be tested: it reads the battle
// report the game exports as tab-separated text (BattleReportCSVUtility.ExportToCSV) and sums it up. The export is
// in the game's language; columns are found by position, and only "JA"/"YES" and the German event "Kämpfer
// vernichtet" are read as words. German text.

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace battle_summary
{
// A ship's values as the report's fleet section has them: as it set out, without what only works in the battle. 0 when
// the report has none.
struct ShipStats {
  // The damage a round on average.
  double damage          = 0;
  double armor_piercing  = 0;
  double shield_piercing = 0;
  double accuracy        = 0;
  // 0.42 for 42 %, and 6.83 for 683 % of a hit's damage.
  double crit_chance     = 0;
  double crit_damage     = 0;
  double armor           = 0;
  double deflection      = 0;
  double dodge           = 0;
  // Its hull and shield health undamaged, and the bonuses its officers' attack, defense and health reach: 57 for
  // +5,700 %.
  double                hull   = 0;
  double                shield = 0;
  std::array<double, 3> officers{};
};

struct Side {
  std::string              name;
  std::string              level;
  std::string              result;
  std::string              ship;
  // The ship's strength as the game rates it; 0 when the report has none.
  double                   strength = 0;
  std::vector<std::string> officers;
  // Hit points can pass what a 64-bit integer holds (the V'ger), so they are floating point.
  // The hull is the one the ship began the battle with; the undamaged one is not in the export, 0 while not known.
  double hull        = 0;
  double hull_left   = 0;
  double hull_full   = 0;
  double shield      = 0;
  double shield_left = 0;
  // The ship's level; 0 when the report has none.
  int32_t   ship_level = 0;
  ShipStats stats;
};

// The hits' damage by type, summed over the battle as the game's detailed log shows it, except infusion: the game's
// figure for it is the hull damage's digits times 1 000 to 100 000, so infusion here is the hull damage of the hits
// that carry infusion. Left out: the game's "standard damage" total, which can be negative, and its prevented
// infusion, which flips sign.
struct DamageTypes {
  double isolytic         = 0;
  double infusion         = 0;
  double polaron          = 0;
  // What the target's defenses took off: mitigated standard damage, blocked isolytic damage, the Apex Barrier,
  // and the crit damage mitigation.
  double mitigated        = 0;
  double isolytic_blocked = 0;
  double apex             = 0;
  double crit_blocked     = 0;
};

// One type of damage summed over the battle: what the weapons made of it, and what reached the target's hull and
// shield. The difference is what the target's defenses took off, the Apex Barrier and the crit mitigation included.
struct DamageRow {
  double raw    = 0;
  double hull   = 0;
  double shield = 0;

  double Through() const
  { return hull + shield; }
};

// Every type of damage of one side's hits. `other` reached the target without a type this knows, such as a weapon new
// to the game. The decay ("Hyperthermischer Zerfall") destroys a ship at the round limit; it is no weapon's hit.
struct DamageTable {
  DamageRow standard;
  DamageRow isolytic;
  DamageRow polaron;
  DamageRow infusion;
  DamageRow other;
  DamageRow decay;
  // The round the decay first hit in, and how often it did.
  int32_t   decay_round = 0;
  int32_t   decays      = 0;
};

// An ability that fired in the battle, once per officer or tech and ability.
struct Fired {
  std::string figure;
  std::string ability;
  // As the log has it, "0,35" or "50000"; empty when it changed during the battle.
  std::string value;
  int32_t     count = 0;
  // The rounds it fired in, in order.
  std::vector<int32_t> rounds;
};

// An officer on the bridge and the abilities the report's fleet section names for the seat, fired or not.
struct Seat {
  std::string officer;
  std::string ability;
  // The captain's maneuver, on the first seat.
  std::string maneuver;
};

// How clearly a battle between two players' ships was decided ([ngo] battle_rating): the verdict and what it rests on
// in one line, then what was surprising or missing, each its own line.
struct Rating {
  enum class Outcome : int32_t { kDraw = 0, kWin, kLoss };
  Outcome                  outcome = Outcome::kDraw;
  std::string              verdict;
  std::string              reason;
  std::vector<std::string> notes;
};

// One hit the player's ship took: what reached its hull and what its shield.
struct HitTaken {
  int32_t round  = 0;
  double  hull   = 0;
  double  shield = 0;
  // Counts the enemy's weapons as they fire: hits of one weapon have the same number.
  int32_t weapon = 0;
};

struct Summary {
  // The report's first rows: the player's side first. In an armada, the first side is the players together, who
  // have no row of their own: only its result and its ship ("3 Spieler") are set.
  std::vector<Side>                                sides;
  // The players in an armada's battle log; 0 for a battle of two sides.
  int32_t                                          armada_players = 0;
  // The game's id of the enemy ship's hull, which the export leaves out; 0 while not known.
  int64_t                                          enemy_hull = 0;
  // The player's officers below deck and the Forbidden and Chaos Tech whose abilities fired, in the order they first
  // did: the log names them. Officers below deck that never fire are not in the report. Not for an armada.
  std::vector<std::string>                         below_deck;
  // The game's ids of all officers aboard the player's ship, the bridge's included, from the report itself; empty while
  // not known.
  std::vector<int64_t>                             aboard;
  std::vector<std::string>                         tech;
  // The player's abilities that fired, the bridge's included, in the order they first did, and the bridge. Not for an
  // armada.
  std::vector<Fired>                               fired;
  std::vector<Seat>                                bridge;
  std::string                                      location;
  std::string                                      time;
  std::vector<std::pair<std::string, std::string>> rewards;
  // Later two-column sections, such as the galactic anomalies' buffs: not loot.
  std::vector<std::pair<std::string, std::string>> buffs;
  // Only for a battle between two players' ships, and while the rating is switched on.
  std::optional<Rating>                            rating;
  int32_t                                          rounds    = 0;
  int32_t                                          hits_out  = 0;
  int32_t                                          hits_in   = 0;
  int32_t                                          crits_out = 0;
  int32_t                                          crits_in  = 0;
  // The player's side's ships destroyed, by name: the player's ship when its hull ends at 0; in an armada every
  // player's ship the battle log reports destroyed.
  std::vector<std::string> lost;
  // The damage the player took, hit by hit; more than the hull lost when it was repaired during the battle.
  double hull_in   = 0;
  double shield_in = 0;
  // By type: the player's hits, and the hits the player took.
  DamageTypes dealt;
  DamageTypes taken;
  // The same hits as a table, and the hull damage of the player's hits.
  DamageTable table_dealt;
  DamageTable table_taken;
  double      hull_out = 0;
  // The hull damage of the player's hits round by round, from the first.
  std::vector<double> hull_by_round;
  // The hits the player's ship took, in order; without the decay, and not for an armada.
  std::vector<HitTaken> hits_taken;
  // The header rows of sections this does not read yet, for the log.
  std::vector<std::string> unread;
};

namespace detail
{
  inline std::vector<std::string_view> Split(std::string_view line, char separator = '\t')
  {
    std::vector<std::string_view> cells;
    while (true) {
      const auto at = line.find(separator);
      cells.push_back(line.substr(0, at));
      if (at == std::string_view::npos)
        return cells;
      line.remove_prefix(at + 1);
    }
  }

  inline std::optional<int64_t> Integer(std::string_view text)
  {
    int64_t    value        = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size())
      return std::nullopt;
    return value;
  }

  // A whole number, also as the export writes large ones: "1,50000000000001E+16". Rounded; without floating point.
  inline std::optional<int64_t> Number(std::string_view text)
  {
    if (const auto value = Integer(text))
      return value;
    const auto exponent_at = text.find_first_of("Ee");
    int64_t    exponent    = 0;
    if (exponent_at != std::string_view::npos) {
      auto exponent_text = text.substr(exponent_at + 1);
      if (!exponent_text.empty() && exponent_text.front() == '+')
        exponent_text.remove_prefix(1);
      const auto parsed = Integer(exponent_text);
      if (!parsed || *parsed < -30 || *parsed > 30)
        return std::nullopt;
      exponent = *parsed;
      text     = text.substr(0, exponent_at);
    }
    const bool negative = !text.empty() && text.front() == '-';
    if (negative)
      text.remove_prefix(1);
    const auto separator = text.find_first_of(",.");
    const auto whole     = text.substr(0, separator);
    const auto fraction  = separator == std::string_view::npos ? std::string_view{} : text.substr(separator + 1);
    constexpr std::string_view kDigits = "0123456789";
    if (whole.empty() || whole.size() + fraction.size() > 18 || whole.find_first_not_of(kDigits) != whole.npos
        || fraction.find_first_not_of(kDigits) != fraction.npos)
      return std::nullopt;
    int64_t digits = 0;
    for (const auto part : {whole, fraction})
      for (const char digit : part)
        digits = digits * 10 + (digit - '0');
    exponent -= static_cast<int64_t>(fraction.size());
    for (; exponent > 0; --exponent) {
      if (digits > INT64_MAX / 10)
        return std::nullopt;
      digits *= 10;
    }
    for (; exponent < 0; ++exponent)
      digits = exponent == -1 ? (digits + 5) / 10 : digits / 10;
    return negative ? -digits : digits;
  }

  // Any number as the export writes it, "1,50000000000001E+16" too, of any size. Whole numbers below 2^53, the
  // export's mantissas times a power of ten included, come out exact.
  inline std::optional<double> Real(std::string_view text)
  {
    if (const auto value = Integer(text))
      return static_cast<double>(*value);
    const auto exponent_at = text.find_first_of("Ee");
    int64_t    exponent    = 0;
    if (exponent_at != std::string_view::npos) {
      auto exponent_text = text.substr(exponent_at + 1);
      if (!exponent_text.empty() && exponent_text.front() == '+')
        exponent_text.remove_prefix(1);
      const auto parsed = Integer(exponent_text);
      if (!parsed || *parsed < -300 || *parsed > 300)
        return std::nullopt;
      exponent = *parsed;
      text     = text.substr(0, exponent_at);
    }
    const bool negative = !text.empty() && text.front() == '-';
    if (negative)
      text.remove_prefix(1);
    const auto separator = text.find_first_of(",.");
    const auto whole     = text.substr(0, separator);
    const auto fraction  = separator == std::string_view::npos ? std::string_view{} : text.substr(separator + 1);
    constexpr std::string_view kDigits = "0123456789";
    if (whole.empty() || whole.find_first_not_of(kDigits) != whole.npos
        || fraction.find_first_not_of(kDigits) != fraction.npos)
      return std::nullopt;
    double digits = 0;
    for (const auto part : {whole, fraction})
      for (const char digit : part)
        digits = digits * 10 + (digit - '0');
    exponent -= static_cast<int64_t>(fraction.size());
    for (; exponent > 0; --exponent)
      digits *= 10;
    for (; exponent < 0; ++exponent)
      digits /= 10;
    if (!std::isfinite(digits))
      return std::nullopt;
    return negative ? -digits : digits;
  }

  inline bool Yes(std::string_view text)
  { return text == "JA" || text == "Ja" || text == "ja" || text == "YES" || text == "Yes" || text == "yes"; }

  // A cell that says nothing.
  inline bool Empty(std::string_view text)
  { return text.empty() || text == "--"; }

  // The battle log's event for a ship destroyed, which it names in the attacker's columns. Only the German export
  // is known.
  inline bool Destroyed(std::string_view event)
  { return event == "Kämpfer vernichtet"; }

  // Adds one hit to the table. What reached the hull and shield is split by type; the parts the report gives for the
  // types only say how. Exports before December 2026 leave the blocked polaron damage empty and give nonsense for the
  // standard damage of hits with infusion, so what arrived counts more than what the types add up to.
  inline void AddHit(DamageTable& table, double hull, double shield, double standard, double mitigated, double isolytic,
                     double isolytic_blocked, double reduced, double polaron, double polaron_blocked, double infusion)
  {
    // Infusion goes straight into the hull, on top of the rest of the hit.
    const auto infused = infusion == 0 ? 0 : infusion > 0 ? std::min(hull, infusion) : hull;
    table.infusion.raw += infused;
    table.infusion.hull += infused;
    hull -= infused;

    standard = std::max(standard, mitigated);
    table.standard.raw += standard;
    table.isolytic.raw += isolytic;
    table.polaron.raw += polaron;
    auto       standard_left = std::max(0.0, standard - mitigated);
    auto       isolytic_left = std::max(0.0, isolytic - isolytic_blocked);
    const auto polaron_left  = std::max(0.0, polaron - polaron_blocked);
    // The Apex Barrier and the crit mitigation take their share of standard and isolytic damage alike.
    if (const auto both = standard_left + isolytic_left; both > 0) {
      const auto keep = std::max(0.0, both - reduced) / both;
      standard_left *= keep;
      isolytic_left *= keep;
    }
    const auto arrived = hull + shield;
    const auto known   = standard_left + isolytic_left + polaron_left;
    if (arrived <= 0)
      return;
    // More than the types explain is a type of its own; less is damage the report did not say was blocked.
    const auto factor  = known > arrived ? arrived / known : 1;
    const auto unknown = arrived - known * factor;
    const auto add     = [&](DamageRow& row, double amount) {
      row.hull += amount * hull / arrived;
      row.shield += amount * shield / arrived;
    };
    add(table.standard, standard_left * factor);
    add(table.isolytic, isolytic_left * factor);
    add(table.polaron, polaron_left * factor);
    if (unknown > arrived / 100) {
      table.other.raw += unknown;
      add(table.other, unknown);
    }
  }

  // The report's sections: runs of non-empty lines, each split into cells.
  inline std::vector<std::vector<std::vector<std::string_view>>> Sections(std::string_view csv)
  {
    std::vector<std::vector<std::vector<std::string_view>>> sections(1);
    while (!csv.empty()) {
      const auto newline = csv.find('\n');
      auto       line    = csv.substr(0, newline);
      csv                = newline == std::string_view::npos ? std::string_view{} : csv.substr(newline + 1);
      if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
      if (line.find_first_not_of(" \t") == std::string_view::npos) {
        if (!sections.back().empty())
          sections.emplace_back();
        continue;
      }
      sections.back().push_back(Split(line));
    }
    if (sections.back().empty())
      sections.pop_back();
    return sections;
  }
} // namespace detail

// The summary of an exported report, or nothing when its first section is not the two sides.
inline std::optional<Summary> Parse(std::string_view csv)
{
  using namespace detail;
  const auto sections = Sections(csv);
  if (sections.empty() || sections.front().size() < 2 || sections.front().front().size() < 16)
    return std::nullopt;

  Summary summary;
  for (size_t row = 1; row < sections.front().size(); ++row) {
    const auto& cells = sections.front()[row];
    if (cells.size() < 16)
      continue;
    Side side{.name = std::string(cells[0]), .level = std::string(cells[1]), .result = std::string(cells[2]),
              .ship = std::string(cells[3])};
    side.strength   = Real(cells[5]).value_or(0);
    side.ship_level = static_cast<int32_t>(Number(cells[4]).value_or(0));
    for (size_t officer = 7; officer <= 9; ++officer) {
      if (!Empty(cells[officer]))
        side.officers.emplace_back(cells[officer]);
      if (summary.sides.empty())
        summary.bridge.push_back({.officer = Empty(cells[officer]) ? "" : std::string(cells[officer])});
    }
    side.hull        = Real(cells[10]).value_or(0);
    side.hull_left   = Real(cells[11]).value_or(0);
    side.shield      = Real(cells[12]).value_or(0);
    side.shield_left = Real(cells[13]).value_or(0);
    if (summary.sides.empty()) {
      summary.location = std::string(cells[14]);
      summary.time     = std::string(cells[15]);
    }
    summary.sides.push_back(std::move(side));
  }
  if (summary.sides.empty())
    return std::nullopt;
  // An armada's report has a row for the armada only; the players are in the battle log, marked as in the armada.
  // Their hits are all dealt, the armada's all taken.
  const bool                    armada    = summary.sides.size() == 1;
  const std::string             player    = summary.sides.front().name;
  std::vector<std::string_view> players;
  // The armada's players whose ship was destroyed, so a ship reported twice counts once.
  std::vector<std::string_view> destroyed;
  bool                          loot_read = false;

  for (size_t index = 1; index < sections.size(); ++index) {
    const auto& section = sections[index];
    const auto& header  = section.front();
    // The battle log: every row starts with the round and the event's number.
    const bool log = header.size() >= 20 && section.size() > 1 && Number(section[1][0]) && Number(section[1][1]);
    if (log) {
      // The ships' weapons take turns: once the player's fired or loaded, the enemy's next one does.
      int32_t weapon = 0;
      for (size_t row = 1; row < section.size(); ++row) {
        const auto& cells = section[row];
        if (cells.size() < 16)
          continue;
        const bool loading = header.size() >= 33 && cells.size() >= header.size() && !Empty(cells[header.size() - 1]);
        if (loading || (cells[3] == player && !(Empty(cells[14]) && Empty(cells[15]))))
          ++weapon;
        if (const auto round = Number(cells[0]); round && *round > summary.rounds)
          summary.rounds = static_cast<int32_t>(*round);
        // An ability that fired: its kind ("Officer", "ForbiddenTechAbility") and who has it are the 7th and 4th
        // column from the end, in the older export too.
        if (!armada && cells[3] == player && header.size() >= 29 && cells.size() > header.size() - 4) {
          const auto  kind   = cells[header.size() - 7];
          const auto  figure = cells[header.size() - 4];
          const auto& bridge = summary.sides.front().officers;
          auto*       list   = kind == "Officer"                               ? &summary.below_deck
                               : kind.find("Tech") != std::string_view::npos ? &summary.tech
                                                                             : nullptr;
          if (list && !Empty(figure) && std::find(bridge.begin(), bridge.end(), figure) == bridge.end()
              && std::find(list->begin(), list->end(), figure) == list->end())
            list->emplace_back(figure);
          if (list && !Empty(figure)) {
            const auto round   = static_cast<int32_t>(Number(cells[0]).value_or(0));
            const auto ability = Empty(cells[header.size() - 5]) ? std::string_view{} : cells[header.size() - 5];
            const auto value   = cells[header.size() - 6];
            const auto known   = std::find_if(summary.fired.begin(), summary.fired.end(), [&](const Fired& fired) {
              return fired.figure == figure && fired.ability == ability;
            });
            if (known == summary.fired.end()) {
              summary.fired.push_back({std::string(figure), std::string(ability), std::string(value), 1, {round}});
            } else {
              ++known->count;
              if (known->rounds.empty() || known->rounds.back() != round)
                known->rounds.push_back(round);
              if (known->value != value)
                known->value.clear();
            }
          }
        }
        if (armada)
          for (const auto [name, in_armada] : {std::pair{cells[3], cells[6]}, std::pair{cells[7], cells[10]}})
            if (Yes(in_armada) && !Empty(name) && name != player
                && std::find(players.begin(), players.end(), name) == players.end())
              players.push_back(name);
        if (armada && Destroyed(cells[2]) && Yes(cells[6]) && !Empty(cells[3]) && cells[3] != player
            && std::find(destroyed.begin(), destroyed.end(), cells[3]) == destroyed.end()) {
          destroyed.push_back(cells[3]);
          summary.lost.emplace_back(Empty(cells[5]) ? std::string_view("?") : cells[5]);
        }
        // An attack has damage; other events leave the damage columns empty.
        if (Empty(cells[14]) && Empty(cells[15]))
          continue;
        // A shot with 0 in every damage column missed, even when it is marked critical.
        bool missed = true;
        for (size_t cell = 14; cell <= 25 && cell < cells.size() && missed; ++cell)
          missed = Real(cells[cell]).value_or(0) == 0;
        if (missed)
          continue;
        const bool out = armada ? cells[3] != player : cells[3] == player;
        (out ? summary.hits_out : summary.hits_in) += 1;
        if (Yes(cells[13]))
          (out ? summary.crits_out : summary.crits_in) += 1;
        if (!out) {
          summary.hull_in += Real(cells[14]).value_or(0);
          summary.shield_in += Real(cells[15]).value_or(0);
        }
        // The decay has its own column with its strength, and no word on being critical.
        auto& table = out ? summary.table_dealt : summary.table_taken;
        if (!Empty(cells[11]) && Empty(cells[13])) {
          const auto hull   = Real(cells[14]).value_or(0);
          const auto shield = Real(cells[15]).value_or(0);
          table.decay.raw += std::max(hull + shield, cells.size() > 19 ? Real(cells[19]).value_or(0) : 0);
          table.decay.hull += hull;
          table.decay.shield += shield;
          if (table.decays++ == 0)
            table.decay_round = static_cast<int32_t>(Number(cells[0]).value_or(0));
          continue;
        }
        if (out) {
          const auto hull  = Real(cells[14]).value_or(0);
          const auto round = Number(cells[0]).value_or(0);
          summary.hull_out += hull;
          if (round > 0 && round <= 1000) {
            if (summary.hull_by_round.size() < static_cast<size_t>(round))
              summary.hull_by_round.resize(static_cast<size_t>(round));
            summary.hull_by_round[static_cast<size_t>(round) - 1] += hull;
          }
        } else if (const auto round = Number(cells[0]).value_or(0); !armada && round > 0 && round <= 1000) {
          summary.hits_taken.push_back({.round  = static_cast<int32_t>(round),
                                        .hull   = Real(cells[14]).value_or(0),
                                        .shield = Real(cells[15]).value_or(0),
                                        .weapon = weapon});
        }
        if (cells.size() > 22) {
          const auto at   = [&](size_t cell) { return Real(cells[cell]).value_or(0); };
          auto&      sums = out ? summary.dealt : summary.taken;
          sums.mitigated += at(16);
          sums.isolytic_blocked += at(17);
          sums.apex += at(18);
          sums.isolytic += at(20);
          sums.crit_blocked += at(21);
          sums.polaron += at(22);
          if (cells.size() > 24 && at(24) != 0)
            sums.infusion += at(14);
          // The older export has no polaron and infusion columns: the ability's columns are in their place.
          const auto late = [&](size_t cell) { return cell + 7 < header.size() ? at(cell) : 0; };
          AddHit(table, at(14), at(15), at(19), at(16), at(20), at(17), at(18) + at(21), late(22), late(23), late(24));
        }
      }
    } else if (header.size() == 2) {
      // The loot comes first; a later two-column section holds buffs.
      auto& pairs = loot_read ? summary.buffs : summary.rewards;
      loot_read   = true;
      for (size_t row = 1; row < section.size(); ++row)
        if (section[row].size() >= 2)
          pairs.emplace_back(std::string(section[row][0]), std::string(section[row][1]));
    } else if (header.size() >= 20 && section.size() > 1 && !Number(section[1][0])) {
      // The fleet stats, the player's row first: the captain's maneuver, then the ability of each seat.
      const auto& cells = section[1];
      for (size_t seat = 0; seat < summary.bridge.size() && seat + 6 < cells.size(); ++seat)
        if (summary.bridge[seat].ability.empty() && !Empty(cells[seat + 6]))
          summary.bridge[seat].ability = std::string(cells[seat + 6]);
      if (!summary.bridge.empty() && cells.size() > 5 && !Empty(cells[5]))
        summary.bridge.front().maneuver = std::string(cells[5]);
      for (size_t side = 0; !armada && side < summary.sides.size() && side + 1 < section.size(); ++side) {
        const auto& row = section[side + 1];
        if (row.size() < 20)
          continue;
        const auto at             = [&](size_t cell) { return cell < row.size() ? Real(row[cell]).value_or(0) : 0; };
        summary.sides[side].stats = {.damage          = at(10),
                                     .armor_piercing  = at(11),
                                     .shield_piercing = at(12),
                                     .accuracy        = at(13),
                                     .crit_chance     = at(14),
                                     .crit_damage     = at(15),
                                     .armor           = at(17),
                                     .deflection      = at(18),
                                     .dodge           = at(19),
                                     .hull            = at(22),
                                     .shield          = at(21),
                                     .officers        = {at(9), at(16), at(20)}};
      }
    } else {
      // Unknown so far, such as cargo taken.
      std::string text;
      for (size_t cell = 0; cell < header.size() && cell < 8; ++cell)
        text += (cell ? " | " : "") + std::string(header[cell]);
      summary.unread.push_back(text);
    }
  }
  if (armada) {
    if (players.empty() || summary.rounds == 0)
      return std::nullopt;
    // The report is written as the armada saw it.
    const auto& result   = summary.sides.front().result;
    const auto  opposite = result == "SIEG"         ? "NIEDERLAGE"
                           : result == "NIEDERLAGE" ? "SIEG"
                           : result == "VICTORY"    ? "DEFEAT"
                           : result == "DEFEAT"     ? "VICTORY"
                                                    : result;
    summary.armada_players = static_cast<int32_t>(players.size());
    summary.bridge.clear();
    summary.sides.insert(summary.sides.begin(),
                         Side{.result = opposite, .ship = std::to_string(players.size()) + " Spieler"});
    return summary;
  }
  if (summary.sides.size() < 2)
    return std::nullopt;
  // Without a battle log, the damage taken is what the hull and shield lost; a destroyed ship cannot lose more than
  // the hull it had, beyond which the last hit is overkill.
  const auto& side = summary.sides.front();
  if (side.hull > 0 && side.hull_left <= 0)
    summary.lost.push_back(side.ship);
  if (summary.rounds == 0) {
    summary.hull_in   = side.hull - side.hull_left;
    summary.shield_in = side.shield - side.shield_left;
  } else if (side.hull_left == 0 && summary.hull_in > side.hull) {
    summary.hull_in = side.hull;
  }
  return summary;
}

// The hull repaired during the battle: what the hits took beyond what the hull lost. Nothing when the ship was
// destroyed (the last hit's overkill is no repair) or for rounding noise below 1 %.
inline double Repaired(const Summary& summary)
{
  const auto& player   = summary.sides.front();
  const auto  repaired = summary.hull_in - (player.hull - player.hull_left);
  return player.hull_left > 0 && repaired > 0 && repaired * 100 >= summary.hull_in ? repaired : 0;
}

// What the enemy's hull lost beyond the player's hits, such as by burning, which the report does not list. Negative
// when it was repaired. Nothing once the hull is gone, as the last hit does more than was left.
inline double BeyondHits(const Summary& summary)
{
  const auto& enemy = summary.sides[1];
  if (summary.rounds == 0 || enemy.hull_left <= 0)
    return 0;
  const auto lost   = enemy.hull - enemy.hull_left - summary.table_dealt.decay.hull;
  const auto beyond = lost - summary.hull_out;
  return std::abs(beyond) * 100 > lost ? beyond : 0;
}

// The export's time, "22.12.2026 13:00:21" in UTC, in the computer's time zone. Another format stays as it is.
inline std::string LocalTime(const std::string& utc)
{
  constexpr std::string_view kFormat = "00.00.0000 00:00:00";
  bool                       fits    = utc.size() == kFormat.size();
  for (size_t i = 0; fits && i < utc.size(); ++i)
    fits = kFormat[i] == '0' ? utc[i] >= '0' && utc[i] <= '9' : utc[i] == kFormat[i];
  if (!fits)
    return utc;
  const auto number = [&](size_t at, size_t digits) {
    int32_t value = 0;
    std::from_chars(utc.data() + at, utc.data() + at + digits, value);
    return value;
  };
  const auto day = number(0, 2), month = number(3, 2), year = number(6, 4);
  const auto hour = number(11, 2), minute = number(14, 2), second = number(17, 2);
  const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(static_cast<unsigned>(month)),
                                         std::chrono::day(static_cast<unsigned>(day))};
  if (!date.ok() || hour > 23 || minute > 59 || second > 60)
    return utc;
  const auto        days = std::chrono::sys_days(date).time_since_epoch().count();
  const std::time_t time = static_cast<std::time_t>(days) * 86400 + hour * 3600 + minute * 60 + second;
  std::tm           local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  char text[32];
  std::snprintf(text, sizeof text, "%02d.%02d.%04d %02d:%02d:%02d", local.tm_mday, local.tm_mon + 1,
                local.tm_year + 1900, local.tm_hour, local.tm_min, local.tm_sec);
  return text;
}

// "1,24 Mrd", "312 Tsd" or "950": short enough for the panel. Up to Trd (Trillion, 10^18): the V'ger's numbers.
inline std::string Short(double value)
{
  const auto whole = [](double number) {
    char buffer[400];
    std::snprintf(buffer, sizeof buffer, "%.0f", std::floor(number + 0.5));
    return std::string(buffer);
  };
  const auto scaled = [&](double number, double unit, const char* name) {
    // One decimal below 10, none above.
    const auto tenths = static_cast<int64_t>(std::floor(number * 10 / unit + 0.5));
    if (tenths >= 100)
      return whole(number / unit) + " " + name;
    std::string text = std::to_string(tenths / 10);
    if (tenths % 10 != 0)
      text += "," + std::to_string(tenths % 10);
    return text + " " + name;
  };
  if (value < 0)
    return "-" + Short(-value);
  if (value >= 1e18)
    return scaled(value, 1e18, "Trd");
  if (value >= 1e15)
    return scaled(value, 1e15, "Brd");
  if (value >= 1e12)
    return scaled(value, 1e12, "Bio");
  if (value >= 1e9)
    return scaled(value, 1e9, "Mrd");
  if (value >= 1e6)
    return scaled(value, 1e6, "Mio");
  if (value >= 1e4)
    return scaled(value, 1e3, "Tsd");
  return whole(value);
}

// The hull that counts as 100 %, as in the game: the undamaged one, or the one at the start when that is not known.
inline double FullHull(const Side& side)
{ return std::max(side.hull, side.hull_full); }

// Whole percent of `part` in `total`, rounded down.
inline std::string Percent(double part, double total)
{ return std::to_string(static_cast<int64_t>(part * 100 / total)) + " %"; }

// "5,6 %" below 10, whole and rounded down above; "unter 0,1 %" for what is left but would read 0.
inline std::string PercentLeft(double part, double total)
{
  const auto tenths = static_cast<int64_t>(std::floor(part * 1000 / total + 0.5));
  if (tenths >= 100)
    return Percent(part, total) == "9 %" ? "10 %" : Percent(part, total);
  if (tenths == 0)
    return part > 0 ? "unter 0,1 %" : "0 %";
  return std::to_string(tenths / 10) + (tenths % 10 ? "," + std::to_string(tenths % 10) : "") + " %";
}

// ", 4,2 % verloren" for a ship that was damaged when the battle began: the hull it has left says nothing of the battle
// then. Empty for any other.
inline std::string LostInBattle(const Side& side, const char* before = ", ", const char* after = "")
{
  return side.hull < side.hull_full * 0.999 && side.hull_left > 0 && side.hull_left < side.hull
             ? before + PercentLeft(side.hull - side.hull_left, side.hull_full) + " verloren" + after
             : std::string();
}

// The rating of a battle between two players' ships by the hull the winner has left of what it began with, in whole
// percent: above limits[0] crushing, from limits[1] clear, from limits[2] close, below that by a hair's breadth. The
// text names what is left of the undamaged hull, as the game does. `won` is what
// the game says of the player: it tells which side is theirs, should the report list the other one first. Nothing
// without both hulls.
inline std::optional<Rating> Rate(const Summary& summary, bool won, const std::array<int32_t, 3>& limits)
{
  if (summary.sides.size() < 2 || summary.armada_players > 0 || summary.sides[0].hull <= 0
      || summary.sides[1].hull <= 0)
    return std::nullopt;
  const bool  decided = (summary.sides[0].hull_left > 0) != (summary.sides[1].hull_left > 0);
  const bool  swapped = decided && (summary.sides[0].hull_left > 0) != won;
  const auto& player  = summary.sides[swapped ? 1 : 0];
  const auto& enemy   = summary.sides[swapped ? 0 : 1];
  const auto  left    = [](const Side& side) {
    const auto percent = static_cast<int32_t>(side.hull_left * 100 / FullHull(side));
    return percent == 0 && side.hull_left > 0 ? std::string("unter 1 %") : std::to_string(percent) + " %";
  };

  Rating rating;
  if (!decided) {
    rating.verdict = "Unentschieden";
    rating.reason  = player.hull_left > 0 ? "dir blieben " + left(player) + ", dem Gegner " + left(enemy) + " Hülle"
                                          : std::string("beide Schiffe wurden zerstört");
    return rating;
  }
  const auto& winner  = won ? player : enemy;
  const auto  percent = static_cast<int32_t>(winner.hull_left * 100 / winner.hull);
  rating.outcome      = won ? Rating::Outcome::kWin : Rating::Outcome::kLoss;
  if (percent > limits[0])
    rating.verdict = won ? "Vernichtender Sieg" : "Haushohe Niederlage";
  else if (percent >= limits[1])
    rating.verdict = won ? "Klarer Sieg" : "Klare Niederlage";
  else if (percent >= limits[2])
    rating.verdict = won ? "Knapper Sieg" : "Knappe Niederlage";
  else
    rating.verdict = won ? "Sieg um Haaresbreite" : "Niederlage um Haaresbreite";
  rating.reason = (won ? "dir blieben " : "dem Gegner blieben ") + left(winner) + " Hülle" + LostInBattle(winner);

  // The strengths only when they make the outcome a surprise: at least a fifth apart, the wrong way round.
  if (player.strength > 0 && enemy.strength > 0) {
    const auto apart = std::abs(enemy.strength - player.strength) * 100 / player.strength;
    const auto both  = " (" + Short(enemy.strength) + " zu " + Short(player.strength) + ")";
    const auto text  = std::to_string(static_cast<int64_t>(apart)) + " %";
    if (won && enemy.strength > player.strength && apart >= 20)
      rating.notes.push_back("Überraschungssieg: Der Gegner war " + text + " stärker" + both);
    else if (!won && enemy.strength < player.strength && apart >= 20)
      rating.notes.push_back("Unerwartete Niederlage: Der Gegner war " + text + " schwächer" + both);
  }
  // A rough guess: the rounds the enemy's hull would have lasted at the damage it took per round so far.
  if (!won && summary.rounds > 0) {
    const auto per_round = (enemy.hull - enemy.hull_left) / summary.rounds;
    const auto rounds    = per_round > 0 ? std::ceil(enemy.hull_left / per_round) : 0;
    if (per_round <= 0)
      rating.notes.emplace_back("Was hat gefehlt? Die Hülle des Gegners blieb unversehrt");
    else if (rounds > 20)
      rating.notes.emplace_back("Was hat gefehlt? Weit mehr als 20 Runden bei gleichem Schaden");
    else if (rounds > 1)
      rating.notes.push_back("Was hat gefehlt? Etwa " + std::to_string(static_cast<int32_t>(rounds))
                             + " Runden mehr bei gleichem Schaden");
    else
      rating.notes.emplace_back("Was hat gefehlt? Etwa eine Runde mehr bei gleichem Schaden");
  }
  return rating;
}

// "8.268.261": a whole number with dots between the thousands; anything else as it is.
inline std::string Grouped(const std::string& text)
{
  if (text.empty() || text.size() > 30 || text.find_first_not_of("0123456789") != std::string::npos)
    return text;
  std::string grouped;
  for (size_t i = 0; i < text.size(); ++i) {
    if (i > 0 && (text.size() - i) % 3 == 0)
      grouped += '.';
    grouped += text[i];
  }
  return grouped;
}

// "1 – PRAEFORTIS" or "2 – KOS'KARII, SNAKEHEAD": how many ships were lost and their names.
inline std::string Lost(const std::vector<std::string>& ships)
{
  std::string names;
  for (const auto& ship : ships)
    names += (names.empty() ? "" : ", ") + ship;
  return std::to_string(ships.size()) + " – " + names;
}

// "1,3" or "4": with one decimal, rounded up so that it is enough, and whole from 100.
inline std::string AtLeast(double value)
{
  if (value >= 100)
    return std::to_string(static_cast<int64_t>(std::ceil(value - 1e-6)));
  const auto tenths = static_cast<int64_t>(std::ceil(value * 10 - 1e-6));
  return std::to_string(tenths / 10) + (tenths % 10 ? "," + std::to_string(tenths % 10) : "");
}

// What an ability did, as the log has it: "Leben zurückerobern 35 % · 7×". A fraction is a percentage and a large
// number an amount; what a number in between means differs from ability to ability, so it is left out.
inline std::string AbilityText(const Fired& fired)
{
  std::string text = fired.ability;
  if (const auto value = detail::Real(fired.value); value && !text.empty()) {
    if (*value != std::floor(*value)) {
      const auto tenths = static_cast<int64_t>(std::floor(*value * 1000 + 0.5));
      text += " " + std::to_string(tenths / 10) + (tenths % 10 ? "," + std::to_string(tenths % 10) : "") + " %";
    } else if (*value >= 1000 && *value < 1e15) {
      text += " " + Grouped(std::to_string(static_cast<int64_t>(*value)));
    }
  }
  if (fired.count > 1 || text.empty())
    text += (text.empty() ? "" : " · ") + std::to_string(fired.count) + "×";
  return text;
}

// The part of a text in one color, "#RRGGBB" or empty for the default. Text from the game or a player must not be read
// as tags; the result is larger and bold.
struct Run {
  std::string text;
  std::string color    = {};
  bool        game     = false;
  bool        headline = false;
  bool        small    = false;

  bool operator==(const Run&) const = default;
};

// A line of text in its box, from the view's top left. It ends in "…" when it does not fit.
struct Text {
  float            x      = 0;
  float            y      = 0;
  float            width  = 0;
  float            height = 0;
  bool             right  = false;
  std::vector<Run> runs;
  // The text in the same box, on its other side, that this one makes room for; -1 for none.
  int32_t          beside = -1;
  // The text this one follows right after, wherever that ends; -1 for none.
  int32_t          after  = -1;
  // In the middle of its box.
  bool             centre = false;
  // Runs on in further lines, from the top of its box.
  bool             wrap   = false;

  bool operator==(const Text&) const = default;
};

struct Box {
  float       x      = 0;
  float       y      = 0;
  float       width  = 0;
  float       height = 0;
  std::string color;
  // The text it is drawn behind, as wide as that is; -1 for a place of its own.
  int32_t     behind = -1;
  // What a click on it does, a number of the window's own; 0 for nothing.
  int32_t     action = 0;

  bool operator==(const Box&) const = default;
};

// The summary as it is drawn, in the report's own units.
struct View {
  float             width  = 0;
  float             height = 0;
  std::vector<Text> texts;
  std::vector<Box>  boxes;

  bool operator==(const View&) const = default;
};

inline constexpr const char* kGrey  = "#8FA3B8";
inline constexpr const char* kGreen = "#5EE07A";
inline constexpr const char* kRed   = "#FF6B6B";
inline constexpr const char* kAmber = "#FFC857";
inline constexpr const char* kBlue  = "#4EA3FF";
inline constexpr const char* kTrack = "#1A2738";
inline constexpr const char* kRule  = "#24364E";

inline constexpr float kViewWidth = 1300;
// Higher than this, the panel would cover the "VS." between the ships: long loot is cut short.
inline constexpr float kPanelHeight = 910;
// The bottom right corner, kept free for the panel's buttons or the image's footer.
inline constexpr float kPanelCorner = 48;
inline constexpr float kImageCorner = 30;

// What decided the battle, in one line, and its color.
inline Run Verdict(const Summary& summary)
{
  const auto& player = summary.sides[0];
  const auto& enemy  = summary.sides[1];
  if (const auto& rating = summary.rating)
    return {rating->verdict + " – " + rating->reason, rating->outcome == Rating::Outcome::kWin    ? kGreen
                                                      : rating->outcome == Rating::Outcome::kLoss ? kRed
                                                                                                  : kAmber};
  const bool  armada = summary.armada_players > 0;
  const auto  round  = "in Runde " + std::to_string(summary.rounds);
  const auto  hull   = [](const Side& side) {
    return PercentLeft(side.hull_left, FullHull(side)) + " Hülle" + LostInBattle(side);
  };
  const auto  mine   = player.hull > 0 ? "dir blieben " + hull(player) : "";
  const auto  theirs = enemy.hull > 0 ? (armada ? "der Armada blieben " : "dem Gegner blieben ")
                                           + hull(enemy)
                                      : std::string();
  const auto  joined = [](std::string first, const std::string& second) {
    return first.empty() || second.empty() ? first + second : first + " · " + second;
  };
  if (enemy.hull > 0 && enemy.hull_left <= 0 && (armada || player.hull_left > 0))
    return {joined(summary.rounds > 0 ? (armada ? "Armada " : "Gegner ") + round + " zerstört" : "", mine), kAmber};
  if (!armada && player.hull > 0 && player.hull_left <= 0) {
    const auto& table = summary.table_taken;
    if (table.decays == 0)
      return {joined(summary.rounds > 0 ? "Dein Schiff wurde " + round + " zerstört" : "", theirs), kAmber};
    auto text = joined("Rundenlimit: Zerfall in Runde " + std::to_string(table.decay_round), theirs);
    // How much more the player's hits had to do to the hull in the same rounds. Burning goes by the enemy's hull,
    // not by the player's damage, so it would not have grown with it.
    if (enemy.hull_left > 0 && summary.hull_out > 0) {
      const auto missing = enemy.hull_left / summary.hull_out;
      text += missing < 1 ? ", es fehlten " + PercentLeft(missing, 1) + " Schaden"
                          : ", nötig wäre das " + AtLeast(1 + missing) + "-Fache an Schaden";
    }
    return {text, kAmber};
  }
  auto text = joined(mine, theirs);
  if (!text.empty())
    text.front() = 'D';
  return {std::move(text), kAmber};
}

// The summary as the panel and the copied image show it: the result and the matchup, what decided the battle, then two
// columns, everything of the player's on the left and of the enemy's on the right: hull and shield left, the damage
// by type with what the other side's defenses took off, the player's crew and tech with what they did, and below the
// enemy's damage the loot. Types without damage are left out. An armada is summed up for all players together. For the
// panel, long loot is cut short. Without `details`, the crew, the tech and the loot are left out.
inline View Layout(const Summary& summary, bool panel, bool details = true)
{
  constexpr float kPadding = 30;
  constexpr float kTop     = 18;
  constexpr float kGap     = 44;
  constexpr float kColumn  = (kViewWidth - 2 * kPadding - kGap) / 2;
  constexpr float kLeft    = kPadding;
  constexpr float kRight   = kPadding + kColumn + kGap;
  constexpr float kRow     = 28;
  constexpr float kSpace   = 11;

  const auto& player = summary.sides[0];
  const auto& enemy  = summary.sides[1];
  const bool  armada = summary.armada_players > 0;
  const auto  corner = panel ? kPanelCorner : kImageCorner;

  View       view{.width = kViewWidth};
  const auto text = [&](float x, float y, float width, float height, std::vector<Run> runs, bool right = false) {
    for (auto& run : runs)
      // A soft hyphen only says where a word may break.
      for (auto at = run.text.find("\xC2\xAD"); at != std::string::npos; at = run.text.find("\xC2\xAD", at))
        run.text.erase(at, 2);
    view.texts.push_back(
        {.x = x, .y = y, .width = width, .height = height, .right = right, .runs = std::move(runs)});
    return static_cast<int32_t>(view.texts.size()) - 1;
  };
  // Two texts at both ends of a row; when they do not both fit, the first or the second is cut.
  const auto pair = [&](float x, float y, Run name, Run value, bool cut_name) {
    const auto first  = text(x, y, kColumn, kRow, {std::move(name)});
    const auto second = text(x, y, kColumn, kRow, {std::move(value)}, true);
    view.texts[static_cast<size_t>(cut_name ? first : second)].beside = cut_name ? second : first;
  };
  const auto caption = [&](float x, float y, std::string name) {
    text(x, y, kColumn, kRow, {{std::move(name), kGrey}});
  };

  float y = kTop;
  text(kLeft, y, kViewWidth - 2 * kPadding, 42,
       {{player.result,
         player.result == "SIEG" || player.result == "VICTORY"        ? kGreen
         : player.result == "NIEDERLAGE" || player.result == "DEFEAT" ? kRed
                                                                      : kAmber,
         true, true},
        {"   "},
        {player.ship, "", true},
        {" gegen "},
        {enemy.name, "", true},
        {" ("},
        {enemy.level, "", true},
        {")"}});
  y += 42;
  if (auto verdict = Verdict(summary); !verdict.text.empty()) {
    text(kLeft, y, kViewWidth - 2 * kPadding, 30, {std::move(verdict)});
    y += 30;
  }
  if (summary.rating)
    for (const auto& note : summary.rating->notes) {
      text(kLeft, y, kViewWidth - 2 * kPadding, kRow, {{note, kAmber}});
      y += kRow;
    }
  y += kSpace;

  // What is left of both sides. An armada's players have no hull in the report: their losses are in its place.
  // `lost` is what the battle took, in its own color behind what is left.
  const auto bar = [&](float x, float at, const char* name, double left, double full, const char* color,
                       double lost = 0, const char* lost_color = "") {
    text(x, at, 90, kRow, {{name, kGrey}});
    const auto share = static_cast<float>(std::clamp(left / full, 0.0, 1.0));
    const auto width = kColumn - 90 - 110;
    view.boxes.push_back({x + 90, at + 8, width, 13, kTrack});
    if (share > 0 && lost > 0)
      view.boxes.push_back({x + 90, at + 8,
                            width * static_cast<float>(std::clamp((left + lost) / full, 0.0, 1.0)), 13, lost_color});
    if (share > 0)
      view.boxes.push_back({x + 90, at + 8, std::max(2.0f, width * share), 13, color});
    text(x + kColumn - 106, at, 106, kRow, {{PercentLeft(left, full)}}, true);
  };
  const auto after = [&](float x, const char* name, const Side& side, const char* color) {
    float at = y;
    const bool started = side.hull > 0 && side.hull_full <= 0 && side.hull_left > 0;
    caption(x, at, std::string(name) + (started ? " (von der Hülle zu Beginn)" : ""));
    at += kRow;
    if (side.hull > 0) {
      bar(x, at, "Hülle", side.hull_left, FullHull(side), color, side.hull - side.hull_left,
          color == kRed ? "#7A4A4A" : kRed);
      at += kRow;
    }
    if (side.shield > 0) {
      bar(x, at, "Schild", side.shield_left, side.shield, kBlue);
      at += kRow;
    }
    return at;
  };
  float left = y;
  if (armada) {
    caption(kLeft, left, "Eure Verluste");
    left += kRow;
    text(kLeft, left, kColumn, kRow, {summary.lost.empty() ? Run{"keine"} : Run{Lost(summary.lost), kRed, true}});
    left += kRow;
  } else {
    left = after(kLeft, "Du nach dem Kampf", player, kGreen);
  }
  y = std::max(left, after(kRight, armada ? "Armada nach dem Kampf" : "Gegner nach dem Kampf", enemy, kRed)) + kSpace;

  // The battle in one grey line; its time without the seconds.
  const auto hits = [](int32_t count, int32_t crits, const char* way) {
    return " · " + std::to_string(count) + " Treffer " + way + " (" + std::to_string(crits) + " kritisch)";
  };
  std::vector<Run> facts{{std::to_string(summary.rounds) + (summary.rounds == 1 ? " Runde" : " Runden")
                              + hits(summary.hits_out, summary.crits_out, "raus")
                              + hits(summary.hits_in, summary.crits_in, "rein"),
                          kGrey}};
  if (const auto repaired = Repaired(summary))
    facts.push_back({" · " + Short(repaired) + " repariert", kGrey});
  if (!armada && !summary.lost.empty()) {
    facts.push_back({" · Verlust: ", kGrey});
    facts.push_back({summary.lost.front(), kGrey, true});
  }
  if (!summary.location.empty()) {
    facts.push_back({" · ", kGrey});
    facts.push_back({summary.location, kGrey, true});
  }
  const auto& time  = summary.time;
  const auto  colon = time.rfind(':');
  const bool  long_time = colon != std::string::npos && colon + 3 == time.size() && time.find(':') != colon;
  facts.push_back({summary.location.empty() ? " · " : ", ", kGrey});
  facts.push_back({long_time ? time.substr(0, colon) : time, kGrey, true});
  text(kLeft, y, kViewWidth - 2 * kPadding, kRow, std::move(facts));
  y += kRow + kSpace;

  // The damage tables.
  const auto table = [&](float x, const char* name, const DamageTable& damage, double burning, const char* color) {
    float at = y;
    caption(x, at, name);
    at += kRow;
    const auto cells = [&](Run type, Run raw, Run blocked, Run through) {
      text(x, at, kColumn * 0.4f, kRow, {std::move(type)});
      text(x, at, kColumn * 0.4f, kRow, {std::move(raw)}, true);
      text(x + kColumn * 0.4f, at, kColumn * 0.25f, kRow, {std::move(blocked)}, true);
      text(x + kColumn * 0.65f, at, kColumn * 0.35f, kRow, {std::move(through)}, true);
      at += kRow;
    };
    cells({"Art", kGrey}, {"erzeugt", kGrey}, {"abgewehrt", kGrey}, {"kam durch", kGrey});
    view.boxes.push_back({x, at, kColumn, 1.5f, kRule});
    at += 3;
    const auto top  = at;
    const auto type = [&](const std::string& what, const DamageRow& row) {
      if (row.raw <= 0)
        return;
      const auto through = row.Through();
      // Where it went, when practically all of it went to one place.
      const char* where = row.hull >= through * 0.995 ? " (Hülle)" : row.shield >= through * 0.995 ? " (Schild)" : "";
      cells({what}, {Short(row.raw)}, {Percent(std::max(0.0, row.raw - through), row.raw)},
            {through > 0 ? Short(through) + where : "0", through > 0 ? color : kGrey});
    };
    type("Standard", damage.standard);
    type("Isolytisch", damage.isolytic);
    type("Polaron", damage.polaron);
    type("Infusion", damage.infusion);
    type("Sonstiger", damage.other);
    type("Brennen u. a.", {burning, burning, 0});
    type((damage.decays > 1 ? "Zerfall ab Runde " : "Zerfall Runde ") + std::to_string(damage.decay_round),
         damage.decay);
    if (at == top) {
      text(x, at, kColumn, kRow, {{"keiner", kGrey}});
      at += kRow;
    }
    return at;
  };
  left = table(kLeft, armada ? "Euer Schaden" : "Dein Schaden", summary.table_dealt, BeyondHits(summary), kGreen);
  y    = std::max(left, table(kRight, "Schaden vom Gegner", summary.table_taken, 0, kRed)) + kSpace;
  if (!details) {
    view.height = y + corner + kTop;
    return view;
  }

  // The player's crew and tech.
  left             = y;
  const auto block = [&](const char* name) {
    if (left > y)
      left += kSpace;
    caption(kLeft, left, name);
    left += kRow;
  };
  const auto fired_by = [&](const std::string& figure, const std::string& ability) {
    const auto found = std::find_if(summary.fired.begin(), summary.fired.end(), [&](const Fired& fired) {
      return fired.figure == figure && fired.ability == ability;
    });
    return found == summary.fired.end() ? ability : AbilityText(*found);
  };
  if (std::any_of(summary.bridge.begin(), summary.bridge.end(),
                  [](const Seat& seat) { return !seat.officer.empty(); }))
    block("Deine Brücke");
  for (const auto& seat : summary.bridge) {
    if (seat.officer.empty())
      continue;
    pair(kLeft, left, {seat.officer, "", true}, {fired_by(seat.officer, seat.ability), kGrey, true}, false);
    left += kRow;
    if (!seat.maneuver.empty()) {
      pair(kLeft, left, {"   als Captain", kGrey}, {fired_by(seat.officer, seat.maneuver), kGrey, true}, false);
      left += kRow;
    }
  }
  // Everything an officer below deck or a tech did, in one text.
  const auto did = [&](const std::string& figure) {
    std::string all;
    for (const auto& fired : summary.fired)
      if (fired.figure == figure)
        all += (all.empty() ? "" : ", ") + AbilityText(fired);
    return all;
  };
  if (!summary.below_deck.empty())
    block("Unter Deck (ausgelöst)");
  if (summary.below_deck.size() < 5) {
    for (const auto& officer : summary.below_deck) {
      pair(kLeft, left, {officer, "", true}, {did(officer), kGrey, true}, false);
      left += kRow;
    }
  } else {
    // Many of them: two in a row, only with how often they fired.
    for (size_t i = 0; i < summary.below_deck.size(); ++i) {
      int32_t count = 0;
      for (const auto& fired : summary.fired)
        if (fired.figure == summary.below_deck[i])
          count = std::max(count, fired.count);
      text(kLeft + (i % 2 ? kColumn / 2 : 0), left, kColumn / 2 - 8, kRow,
           {{summary.below_deck[i], "", true}, {" " + std::to_string(count) + "×", kGrey}});
      if (i % 2 || i + 1 == summary.below_deck.size())
        left += kRow;
    }
  }
  if (!summary.tech.empty())
    block("Tech (ausgelöst)");
  for (const auto& tech : summary.tech) {
    pair(kLeft, left, {tech, "", true}, {did(tech), kGrey, true}, false);
    left += kRow;
  }

  // The loot, on the left when there is no crew.
  const auto loot_x = left > y ? kRight : kLeft;
  float      loot   = y;
  caption(loot_x, loot, "Beute");
  loot += kRow;
  size_t shown = summary.rewards.size();
  if (panel) {
    const auto room = std::max(left, kPanelHeight - kTop) - corner - loot;
    const auto rows = static_cast<size_t>(std::max(2.0f, std::floor(room / kRow)));
    if (shown > rows)
      shown = rows - 1;
  }
  for (size_t i = 0; i < shown; ++i) {
    pair(loot_x, loot, {summary.rewards[i].first, "", true}, {Grouped(summary.rewards[i].second), "", true}, true);
    loot += kRow;
  }
  if (summary.rewards.empty() || shown < summary.rewards.size()) {
    const auto more = summary.rewards.size() - shown;
    text(loot_x, loot, kColumn, kRow, {more ? Run{"+ " + std::to_string(more) + " weitere", kGrey} : Run{"keine"}});
    loot += kRow;
  }
  view.height = std::max(left, loot + corner) + kTop;
  return view;
}

// A text of the view as TextMeshPro rich text.
inline std::string RichText(const Text& text)
{
  std::string rich;
  for (const auto& run : text.runs) {
    if (run.text.empty())
      continue;
    auto piece = run.game ? "<noparse>" + run.text + "</noparse>" : run.text;
    if (!run.color.empty())
      piece = "<color=" + run.color + ">" + piece + "</color>";
    if (run.headline)
      piece = "<size=130%><b>" + piece + "</b></size>";
    if (run.small)
      piece = "<size=72%>" + piece + "</size>";
    rich += piece;
  }
  return rich;
}

// One line for the log: what the panel will show.
inline std::string Describe(const Summary& summary)
{
  const auto& player = summary.sides[0];
  const auto& enemy  = summary.sides[1];
  std::string text   = player.result + ": " + player.ship + " gegen " + enemy.name + " (" + enemy.level + ")";
  if (!summary.location.empty())
    text += " in " + summary.location;
  text += ", " + summary.time + "; Runden " + std::to_string(summary.rounds);
  text += "; Treffer " + std::to_string(summary.hits_out) + " raus / " + std::to_string(summary.hits_in) + " rein";
  text += "; Crits " + std::to_string(summary.crits_out) + " raus / " + std::to_string(summary.crits_in) + " rein";
  text += "; Schaden raus " + Short(enemy.hull - enemy.hull_left) + " Hülle + "
          + Short(enemy.shield - enemy.shield_left) + " Schild";
  text += "; Schaden rein " + Short(summary.hull_in) + " Hülle";
  if (const auto repaired = Repaired(summary))
    text += " (" + Short(repaired) + " repariert)";
  text += " + " + Short(summary.shield_in) + " Schild";
  if (player.hull > 0)
    text += "; Hülle danach " + Percent(player.hull_left, FullHull(player)) + LostInBattle(player);
  if (summary.armada_players > 0 && enemy.hull > 0)
    text += "; Armada-Hülle danach " + Percent(enemy.hull_left, enemy.hull);
  if (!summary.lost.empty())
    text += "; Verluste " + Lost(summary.lost);
  if (!player.officers.empty())
    text += "; Brücke:";
  for (size_t i = 0; i < player.officers.size(); ++i)
    text += (i ? ", " : " ") + player.officers[i];
  if (!summary.below_deck.empty())
    text += "; Unter Deck:";
  for (size_t i = 0; i < summary.below_deck.size(); ++i)
    text += (i ? ", " : " ") + summary.below_deck[i];
  if (!summary.tech.empty())
    text += "; Tech:";
  for (size_t i = 0; i < summary.tech.size(); ++i)
    text += (i ? ", " : " ") + summary.tech[i];
  text += "; Beute:";
  if (summary.rewards.empty())
    text += " keine";
  for (size_t i = 0; i < summary.rewards.size(); ++i)
    text += (i ? ", " : " ") + summary.rewards[i].first + " " + summary.rewards[i].second;
  if (!summary.buffs.empty())
    text += "; Buffs:";
  for (size_t i = 0; i < summary.buffs.size(); ++i)
    text += (i ? ", " : " ") + summary.buffs[i].first + " " + summary.buffs[i].second;
  return text;
}

// A second log line: the damage by type, dealt / taken, every type.
inline std::string DescribeDamage(const Summary& summary)
{
  const auto& out  = summary.dealt;
  const auto& in   = summary.taken;
  const auto  pair = [](const char* name, double dealt, double taken) {
    return std::string(name) + " " + Short(dealt) + " / " + Short(taken);
  };
  return "Schaden nach Art, raus / rein: " + pair("Isolytisch", out.isolytic, in.isolytic) + "; "
         + pair("Infusion", out.infusion, in.infusion) + "; " + pair("Polaron", out.polaron, in.polaron) + "; "
         + pair("Abgemildert", out.mitigated, in.mitigated) + "; "
         + pair("Isolytisch abgewehrt", out.isolytic_blocked, in.isolytic_blocked) + "; "
         + pair("Apex abgemildert", out.apex, in.apex) + "; " + pair("Krit abgewehrt", out.crit_blocked, in.crit_blocked);
}
} // namespace battle_summary
