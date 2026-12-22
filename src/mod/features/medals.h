#pragma once

// The "NGO-Orden": medals in five levels, four special ones, and a rank from their points, all from the statistics the
// mod keeps anyway (session_stats.h, lifetime_stats.h), the factions' reputation and the mining tours it sees. The
// logic without the game, so it can be tested: what counts, the levels, the mining tours, what is new, and the badges'
// pictures. medals.cc keeps the file and shows the notice, session_stats.cc draws the tab. German text.

#include "features/battle_stats.h"
#include "features/lifetime_stats.h"
#include "features/session_stats.h"

#include <toml++/toml.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace medals
{
// --- The medals ---

inline constexpr size_t kLevels = 5;
inline constexpr std::array<std::string_view, kLevels> kLevelNames{"Bronze", "Silber", "Gold", "Platin", "Latinum"};
// The points a medal is worth at a level, not on top of the lower ones.
inline constexpr std::array<int32_t, kLevels> kLevelPoints{1, 3, 6, 10, 15};
inline constexpr int32_t kSpecialPoints = 3;

enum class Icon : uint8_t {
  kTarget,
  kSwords,
  kRaid,
  kArmada,
  kMirror,
  kAtom,
  kGem,
  kChest,
  kClock,
  kCalendar,
  kShield,
  kBolt,
  // Without lines of its own: the faction's letters go on it.
  kPlain,
};

enum class Section : uint8_t {
  kCombat,
  kFoes,
  kEconomy,
  kFactions,
  kService,
};

struct Medal {
  // The name in the file.
  std::string_view             key;
  std::string_view             name;
  std::string_view             what;
  Section                      section;
  Icon                         icon;
  std::array<int64_t, kLevels> steps;
  // Letters instead of an icon.
  std::string_view             mark = {};
};

enum Index : size_t {
  kHunter,
  kDuelist,
  kRaider,
  kArmadas,
  kMirror,
  kPolaron,
  kTours,
  kChests,
  kFederation,
  kKlingon,
  kRomulan,
  kHours,
  kDays,
  kUnharmed,
  kRecord,
  kMedals,
};

// The levels go by the pace of an active player: about a week, a month, four months, a year and three years. The
// reputation's are the game's five reputation locks, which a player cannot fall below again.
inline constexpr std::array<int64_t, kLevels> kReputationLocks{10'000'000, 1'000'000'000, 15'000'000'000,
                                                               500'000'000'000, 450'000'000'000'000};
inline constexpr std::array<Medal, kMedals> kAll{{
    {"hunter", "Jäger", "Feinde besiegt", Section::kCombat, Icon::kTarget, {2500, 15000, 50000, 150000, 500000}},
    {"duelist", "Duellant", "PvP-Kämpfe gewonnen", Section::kCombat, Icon::kSwords, {10, 50, 200, 500, 1500}},
    {"raider", "Plünderer", "Raids gewonnen", Section::kCombat, Icon::kRaid, {10, 50, 200, 500, 1500}},
    {"armadas", "Armada-Veteran", "Armadas gewonnen", Section::kCombat, Icon::kArmada, {25, 100, 400, 1200, 3500}},
    {"mirror", "Spiegelwächter", "Spiegeluniversum besiegt", Section::kFoes, Icon::kMirror,
     {1000, 6000, 25000, 75000, 200000}},
    {"polaron", "Polaron-Brecher", "Polaron-Prototypen besiegt", Section::kFoes, Icon::kAtom,
     {500, 2500, 10000, 30000, 100000}},
    {"tours", "Prospektor", "Mining-Touren", Section::kEconomy, Icon::kGem, {10, 100, 500, 1500, 5000}},
    {"chests", "Schatzsucher", "Kisten geöffnet", Section::kEconomy, Icon::kChest,
     {1000, 8000, 30000, 100000, 300000}},
    {"federation", "Föderation", "höchster Ruf", Section::kFactions, Icon::kPlain, kReputationLocks, "FÖD"},
    {"klingon", "Klingonen", "höchster Ruf", Section::kFactions, Icon::kPlain, kReputationLocks, "KLG"},
    {"romulan", "Romulaner", "höchster Ruf", Section::kFactions, Icon::kPlain, kReputationLocks, "ROM"},
    {"hours", "Dienstzeit", "Stunden im Spiel", Section::kService, Icon::kClock, {10, 100, 400, 1200, 3500}},
    {"days", "Treuer Dienst", "Tage gespielt", Section::kService, Icon::kCalendar, {7, 30, 120, 365, 1000}},
    {"unharmed", "Unversehrt", "Spieltage in Folge ohne Verlust", Section::kService, Icon::kShield,
     {3, 7, 14, 30, 60}},
    {"record", "Rekordtag", "Gefechte an einem Tag", Section::kService, Icon::kBolt, {250, 750, 1500, 3000, 5000}},
}};

struct Special {
  std::string_view key;
  std::string_view name;
  std::string_view what;
  Icon             icon;
};
enum SpecialIndex : size_t {
  kFlawless,
  kBarrage,
  kAllFoes,
  kKobayashi,
  kSpecials,
};
inline constexpr int32_t kFlawlessBattles = 500, kBarrageBattles = 300, kKobayashiLost = 5, kKobayashiWins = 50;
inline constexpr std::array<Special, kSpecials> kAllSpecials{{
    {"flawless", "Makelloser Tag", "500 Gefechte an einem Tag, keine Niederlage", Icon::kShield},
    {"barrage", "Dauerfeuer", "300 Gefechte in einer Stunde", Icon::kBolt},
    {"all_foes", "Feindkunde", "Alle Gegnerarten in einer Woche besiegt", Icon::kTarget},
    {"kobayashi", "Kobayashi Maru", "5 Schiffe an einem Tag verloren und trotzdem 50 Siege", Icon::kSwords},
}};

using Values = std::array<int64_t, kMedals>;
using Earned = std::array<bool, kSpecials>;

// The level `value` reaches, 0 for bronze to 4; -1 below bronze.
inline int32_t Level(const Medal& medal, int64_t value)
{
  int32_t level = -1;
  for (const auto step : medal.steps)
    level += value >= step;
  return level;
}

inline int32_t Points(int32_t level)
{ return level < 0 ? 0 : kLevelPoints[static_cast<size_t>(level)]; }

inline int32_t Points(const Values& values, const Earned& earned)
{
  int32_t points = 0;
  for (size_t i = 0; i < kMedals; ++i)
    points += Points(Level(kAll[i], values[i]));
  for (const bool one : earned)
    points += one ? kSpecialPoints : 0;
  return points;
}

// "9.191", "503 Mrd".
inline std::string Amount(size_t medal, int64_t value)
{
  return kAll[medal].section == Section::kFactions ? session_stats::Short(value) : battle_stats::Number(value);
}

// --- Ranks ---

struct Rank {
  int32_t          points;
  std::string_view name;
};
inline constexpr std::array<Rank, 10> kRanks{{
    {0, "Kadett"},
    {5, "Fähnrich"},
    {15, "Leutnant"},
    {30, "Lieutenant Commander"},
    {50, "Commander"},
    {75, "Captain"},
    {105, "Commodore"},
    {140, "Konteradmiral"},
    {180, "Vizeadmiral"},
    {220, "Flottenadmiral"},
}};

inline size_t RankOf(int32_t points)
{
  size_t rank = 0;
  while (rank + 1 < kRanks.size() && points >= kRanks[rank + 1].points)
    ++rank;
  return rank;
}

// --- What counts ---

struct Facts {
  Values values{};
  Earned earned{};
};

// From the days: those the day book dropped and its own. A day still running does not count for what a later battle
// of it could undo. The reputation and the mining tours are not in the days.
inline Facts FromDays(const lifetime_stats::Archive* archive, const session_stats::Book& book, int64_t today)
{
  using battle_stats::Kind;
  using session_stats::Group;
  std::map<int64_t, lifetime_stats::Line> lines;
  if (archive)
    lines = archive->Lines();
  Facts facts;
  for (const auto& [index, day] : book.Days()) {
    lines[index] = {day.counts, day.lost, day.chests, day.seconds, day.Reputation()};
    facts.earned[kBarrage] |= std::ranges::max(day.hours) >= kBarrageBattles;
  }
  auto&                             v = facts.values;
  int64_t                           seconds = 0, streak = 0;
  std::map<int64_t, session_stats::Counts> weeks;
  for (const auto& [index, line] : lines) {
    const auto& counts = line.counts;
    const auto  total  = counts.total;
    v[kHunter] += counts[Kind::kHostile].wins;
    v[kDuelist] += counts[Kind::kPlayer].wins;
    v[kRaider] += counts[Kind::kRaid].wins;
    v[kArmadas] += counts[Kind::kArmada].wins;
    v[kMirror] += counts[Group::kMirror].wins;
    v[kPolaron] += counts[Group::kPolaron].wins;
    v[kChests] += line.chests;
    v[kDays] += total.battles > 0 || line.seconds > 0;
    v[kRecord] = std::max<int64_t>(v[kRecord], total.battles);
    seconds += line.seconds;
    weeks[battle_stats::WeekStart(index)] += counts;
    int32_t lost = 0;
    for (const auto& [ship, times] : line.lost)
      lost += times;
    facts.earned[kKobayashi] |= lost >= kKobayashiLost && total.wins >= kKobayashiWins;
    if (index >= today || total.battles == 0)
      continue;
    streak       = lost == 0 ? streak + 1 : 0;
    v[kUnharmed] = std::max(v[kUnharmed], streak);
    facts.earned[kFlawless] |= total.battles >= kFlawlessBattles && total.losses == 0;
  }
  v[kHours] = seconds / 3600;
  for (const auto& [monday, counts] : weeks)
    facts.earned[kAllFoes] |=
        std::ranges::all_of(std::initializer_list<Group>{Group::kMirror, Group::kPolaron, Group::kFaction,
                                                         Group::kAugment, Group::kBorg, Group::kSwarm, Group::kHostile},
                            [&](Group group) { return counts[group].wins > 0; });
  return facts;
}

// --- Mining tours ---

enum class FleetMode : uint8_t {
  kOther,
  kMining,
  kDocked,
  // Destroyed or in repair: its cargo is gone.
  kLost,
};

struct FleetCargo {
  int64_t     id = 0;
  FleetMode   mode = FleetMode::kOther;
  int64_t     cargo = 0;
  std::string name;
};

// A tour counts when a ship that mined comes home; its amount is by how much its cargo grew while it mined, so loot
// from battles does not count. Kept over a restart: a ship may mine on while the game is closed.
class Mining
{
public:
  struct Fleet {
    int64_t cargo  = 0;
    int64_t mined  = 0;
    bool    mining = false;
  };

  // The amount of the tour that ended with this look, 0 for none.
  int64_t See(int64_t id, FleetMode mode, int64_t cargo)
  {
    const auto found = fleets_.find(id);
    if (mode == FleetMode::kDocked || mode == FleetMode::kLost) {
      if (found == fleets_.end())
        return 0;
      const auto mined = mode == FleetMode::kDocked ? found->second.mined : 0;
      fleets_.erase(found);
      if (mined > 0) {
        ++tours_;
        amount_ += mined;
      }
      return mined;
    }
    if (found == fleets_.end()) {
      // First seen away: what it holds may be mined or loot; only a mining one's counts.
      const bool mining = mode == FleetMode::kMining;
      fleets_[id]       = {cargo, mining ? cargo : 0, mining};
      return 0;
    }
    auto& fleet = found->second;
    // Also what came in between the last look at it mining and this one.
    if ((fleet.mining || mode == FleetMode::kMining) && cargo > fleet.cargo)
      fleet.mined += cargo - fleet.cargo;
    fleet.mined  = std::min(fleet.mined, cargo);
    fleet.cargo  = cargo;
    fleet.mining = mode == FleetMode::kMining;
    return 0;
  }

  int64_t Tours() const
  { return tours_; }
  int64_t Amount() const
  { return amount_; }
  const std::map<int64_t, Fleet>& Fleets() const
  { return fleets_; }

  toml::table ToToml() const
  {
    toml::table root{{"tours", tours_}, {"amount", amount_}};
    toml::array away;
    for (const auto& [id, fleet] : fleets_)
      if (fleet.mined > 0)
        away.push_back(toml::array{id, fleet.cargo, fleet.mined, int64_t{fleet.mining}});
    root.insert("away", std::move(away));
    return root;
  }
  void FromToml(const toml::node_view<const toml::node>& node)
  {
    tours_  = node["tours"].value_or(int64_t{0});
    amount_ = node["amount"].value_or(int64_t{0});
    if (const auto* away = node["away"].as_array())
      for (const auto& item : *away)
        if (const auto* row = item.as_array(); row && row->size() == 4)
          fleets_[row->get(0)->value_or(int64_t{0})] = {row->get(1)->value_or(int64_t{0}),
                                                        row->get(2)->value_or(int64_t{0}),
                                                        row->get(3)->value_or(int64_t{0}) != 0};
  }

private:
  int64_t                  tours_  = 0;
  int64_t                  amount_ = 0;
  std::map<int64_t, Fleet> fleets_;
};

// --- What the player holds ---

// What is new since the player was last told, in German; `title` empty for nothing.
struct News {
  std::string title;
  std::string text;
  // The new rank, or empty.
  std::string rank;
  // The badge beside it: a medal at a level, or a special one.
  Icon             icon    = Icon::kTarget;
  int32_t          level   = 0;
  bool             special = false;
  std::string_view mark    = {};
};

// The best values ever seen, so a medal once earned stays, and what the player was told of.
class Board
{
public:
  Mining mining;

  const Values& Best() const
  { return best_; }
  const Earned& Special() const
  { return earned_; }
  int32_t Total() const
  { return Points(best_, earned_); }
  int32_t LevelOf(size_t medal) const
  { return Level(kAll[medal], best_[medal]); }

  // Takes in what counts now. Whether anything grew.
  bool Update(Facts facts)
  {
    facts.values[kTours] = mining.Tours();
    bool grew            = false;
    for (size_t i = 0; i < kMedals; ++i)
      if (facts.values[i] > best_[i]) {
        best_[i] = facts.values[i];
        grew     = true;
      }
    for (size_t i = 0; i < kSpecials; ++i)
      if (facts.earned[i] && !earned_[i])
        grew = earned_[i] = true;
    return grew;
  }

  // The medals and levels the player was not told of yet, told with this. The first time sums them up.
  News Tell()
  {
    struct One {
      std::string_view name;
      std::string_view level;
      News             news;
    };
    std::vector<One> fresh;
    const int32_t    before = told_points_;
    for (size_t i = 0; i < kMedals; ++i) {
      const auto level = LevelOf(i);
      if (level <= told_[i])
        continue;
      const auto& medal = kAll[i];
      const auto  gain  = Points(level) - Points(told_[i]);
      One         one{medal.name, kLevelNames[static_cast<size_t>(level)], {}};
      one.news = {std::format("Neuer Orden: {}, {}", medal.name, one.level),
                  medal.section == Section::kFactions
                      ? std::format("{} Rufpunkte erreicht · +{}", Amount(i, medal.steps[static_cast<size_t>(level)]),
                                    PointsText(gain))
                      : std::format("{} {} · +{}", Amount(i, medal.steps[static_cast<size_t>(level)]), medal.what,
                                    PointsText(gain)),
                  "", medal.icon, level, false, medal.mark};
      fresh.push_back(std::move(one));
      told_[i] = level;
    }
    for (size_t i = 0; i < kSpecials; ++i) {
      if (!earned_[i] || told_special_[i])
        continue;
      const auto& special = kAllSpecials[i];
      fresh.push_back({special.name, "", {std::format("Neuer Sonderorden: {}", special.name),
                                          std::format("{} · +{}", special.what, PointsText(kSpecialPoints)), "",
                                          special.icon, 0, true}});
      told_special_[i] = true;
    }
    const bool first = !told_any_;
    told_any_        = true;
    told_points_     = Total();
    if (fresh.empty())
      return {};
    const auto rank = kRanks[RankOf(told_points_)].name;
    if (first) {
      News news = fresh.front().news;
      news.title = std::format("Dein Rang: {}", rank);
      news.text  = std::format("{} und {} schon verdient", MedalsText(), PointsText(told_points_));
      news.rank  = "Alle Orden: eigenes Profil, Statistik, Reiter Orden";
      return news;
    }
    News news;
    if (fresh.size() == 1)
      news = fresh.front().news;
    else {
      news       = fresh.front().news;
      news.title = std::format("{} neue Orden", fresh.size());
      news.text.clear();
      for (size_t i = 0; i < std::min<size_t>(fresh.size(), 3); ++i)
        news.text += (i ? ", " : "") + std::string(fresh[i].name)
                     + (fresh[i].level.empty() ? "" : std::format(" ({})", fresh[i].level));
      if (fresh.size() > 3)
        news.text += std::format(" und {} weitere", fresh.size() - 3);
    }
    if (RankOf(told_points_) > RankOf(before))
      news.rank = std::format("Neuer Rang: {}", rank);
    return news;
  }

  // "14 Orden", "14 Orden, 2 Sonderorden".
  std::string MedalsText() const
  {
    int32_t medals = 0;
    for (size_t i = 0; i < kMedals; ++i)
      medals += LevelOf(i) >= 0;
    const auto special = std::ranges::count(earned_, true);
    return std::format("{} Orden", medals) + (special > 0 ? std::format(", {} Sonderorden", special) : "");
  }

  static std::string PointsText(int32_t points)
  { return points == 1 ? "1 Punkt" : std::format("{} Punkte", points); }

  toml::table ToToml() const
  {
    toml::table best, told, special;
    for (size_t i = 0; i < kMedals; ++i) {
      best.insert(kAll[i].key, best_[i]);
      told.insert(kAll[i].key, int64_t{told_[i]});
    }
    for (size_t i = 0; i < kSpecials; ++i) {
      special.insert(kAllSpecials[i].key, earned_[i]);
      told.insert(kAllSpecials[i].key, told_special_[i]);
    }
    toml::table root{{"version", 1}, {"told_any", told_any_}, {"told_points", int64_t{told_points_}}};
    root.insert("best", std::move(best));
    root.insert("special", std::move(special));
    root.insert("told", std::move(told));
    root.insert("mining", mining.ToToml());
    return root;
  }

  // Reads what ToToml wrote; nothing for anything else.
  static std::optional<Board> FromToml(const toml::table& root)
  {
    if (root["version"].value<int64_t>() != 1 || !root["best"].is_table())
      return std::nullopt;
    Board board;
    for (size_t i = 0; i < kMedals; ++i) {
      board.best_[i] = root["best"][kAll[i].key].value_or(int64_t{0});
      board.told_[i] = static_cast<int32_t>(root["told"][kAll[i].key].value_or(int64_t{-1}));
    }
    for (size_t i = 0; i < kSpecials; ++i) {
      board.earned_[i]       = root["special"][kAllSpecials[i].key].value_or(false);
      board.told_special_[i] = root["told"][kAllSpecials[i].key].value_or(false);
    }
    board.told_any_    = root["told_any"].value_or(false);
    board.told_points_ = static_cast<int32_t>(root["told_points"].value_or(int64_t{0}));
    board.mining.FromToml(root["mining"]);
    return board;
  }

private:
  static constexpr std::array<int32_t, kMedals> None()
  {
    std::array<int32_t, kMedals> none{};
    none.fill(-1);
    return none;
  }

  Values                       best_{};
  Earned                       earned_{};
  std::array<int32_t, kMedals> told_ = None();
  Earned                       told_special_{};
  int32_t                      told_points_ = 0;
  bool                         told_any_    = false;
};

// --- The badges' pictures ---

struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
};
// The edge and the inside for no level yet, the five levels, and the special medals.
struct Colors {
  Rgb edge;
  Rgb inside;
  Rgb lines;
};
inline constexpr int32_t kSpecialLevel = static_cast<int32_t>(kLevels);
inline Colors ColorsOf(int32_t level)
{
  constexpr std::array<Colors, kLevels + 2> kColors{{
      {{0x33, 0x47, 0x5c}, {0x14, 0x1f, 0x2e}, {0x4a, 0x60, 0x77}},
      {{0xc9, 0x8a, 0x55}, {0x6b, 0x40, 0x20}, {0xe0, 0xa4, 0x70}},
      {{0xc9, 0xd6, 0xe2}, {0x5a, 0x6b, 0x7c}, {0xe6, 0xee, 0xf5}},
      {{0xff, 0xd5, 0x4a}, {0x8a, 0x64, 0x10}, {0xff, 0xe2, 0x80}},
      {{0x8f, 0xe8, 0xf0}, {0x1f, 0x6d, 0x7c}, {0xc0, 0xf4, 0xf8}},
      {{0xd9, 0xa0, 0xff}, {0x5b, 0x2a, 0x86}, {0xec, 0xcf, 0xff}},
      {{0x5e, 0xe0, 0xa0}, {0x0f, 0x4a, 0x38}, {0xc9, 0xff, 0xe4}},
  }};
  return kColors[static_cast<size_t>(std::clamp(level + 1, 0, static_cast<int32_t>(kLevels) + 1))];
}

struct Point {
  float x = 0;
  float y = 0;
};
// A line through points on a field of 100 by 100, `width` thick.
struct Stroke {
  std::vector<Point> points;
  float              width = 5;
};

inline std::vector<Point> Ellipse(float cx, float cy, float rx, float ry, float turn = 0, float from = 0,
                                  float to = 360)
{
  constexpr float    kRadian = 3.14159265f / 180;
  constexpr int      kSteps  = 40;
  std::vector<Point> points;
  for (int i = 0; i <= kSteps; ++i) {
    const float angle = (from + (to - from) * static_cast<float>(i) / kSteps) * kRadian;
    const float x = rx * std::cos(angle), y = ry * std::sin(angle);
    const float c = std::cos(turn * kRadian), s = std::sin(turn * kRadian);
    points.push_back({cx + x * c - y * s, cy + x * s + y * c});
  }
  return points;
}

inline std::vector<Stroke> Strokes(Icon icon)
{
  switch (icon) {
  case Icon::kTarget:
    return {{Ellipse(50, 50, 15, 15)}, {{{50, 26}, {50, 40}}}, {{{50, 60}, {50, 74}}}, {{{26, 50}, {40, 50}}},
            {{{60, 50}, {74, 50}}}};
  case Icon::kSwords:
    return {{{{33, 67}, {66, 34}}, 6}, {{{34, 34}, {67, 67}}, 6}, {{{29, 58}, {42, 71}}}, {{{71, 58}, {58, 71}}}};
  case Icon::kRaid:
    return {{{{32, 70}, {32, 48}, {50, 32}, {68, 48}, {68, 70}}}, {{{50, 42}, {50, 60}}},
            {{{42, 53}, {50, 62}, {58, 53}}}};
  case Icon::kArmada:
    return {{{{50, 28}, {59, 47}, {41, 47}, {50, 28}}, 4}, {{{34, 51}, {42, 69}, {26, 69}, {34, 51}}, 4},
            {{{66, 51}, {74, 69}, {58, 69}, {66, 51}}, 4}};
  case Icon::kMirror:
    return {{{{50, 28}, {50, 72}}, 4.5f}, {{{41, 36}, {27, 50}, {41, 64}, {41, 36}}, 4.5f},
            {{{59, 36}, {73, 50}, {59, 64}, {59, 36}}, 4.5f}};
  case Icon::kAtom:
    return {{{{50, 50}, {50, 50}}, 11}, {Ellipse(50, 50, 25, 10), 3.5f}, {Ellipse(50, 50, 25, 10, 60), 3.5f},
            {Ellipse(50, 50, 25, 10, 120), 3.5f}};
  case Icon::kGem:
    return {{{{50, 28}, {70, 42}, {62, 70}, {38, 70}, {30, 42}, {50, 28}}, 4}, {{{30, 42}, {70, 42}}, 4},
            {{{50, 28}, {42, 42}, {50, 70}, {58, 42}, {50, 28}}, 3.5f}};
  case Icon::kChest:
    return {{{{30, 46}, {70, 46}, {70, 70}, {30, 70}, {30, 46}}, 4.5f}, {Ellipse(50, 46, 20, 15, 0, 180, 360), 4.5f},
            {{{45, 46}, {45, 56}, {55, 56}, {55, 46}}, 4}};
  case Icon::kClock:
    return {{Ellipse(50, 50, 22, 22)}, {{{50, 36}, {50, 50}, {60, 57}}}};
  case Icon::kCalendar:
    return {{{{30, 36}, {70, 36}, {70, 70}, {30, 70}, {30, 36}}, 4.5f}, {{{30, 46}, {70, 46}}, 4},
            {{{40, 28}, {40, 38}}, 4.5f}, {{{60, 28}, {60, 38}}, 4.5f}, {{{41, 58}, {47, 64}, {59, 52}}, 4.5f}};
  case Icon::kShield:
    return {{{{50, 28}, {70, 35}, {70, 50}, {67, 60}, {60, 68}, {50, 73}, {40, 68}, {33, 60}, {30, 50}, {30, 35},
              {50, 28}}},
            {{{41, 50}, {48, 57}, {60, 44}}}};
  case Icon::kBolt:
    return {{{{54, 27}, {34, 54}, {48, 54}, {44, 74}, {66, 44}, {52, 44}, {54, 27}}, 4.5f}};
  case Icon::kPlain:
    break;
  }
  return {};
}

inline float ToSegment(Point p, Point a, Point b)
{
  const float dx = b.x - a.x, dy = b.y - a.y;
  const float length = dx * dx + dy * dy;
  const float t      = length > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0f, 1.0f) : 0.0f;
  return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

// How far `p` is from the outline, below 0 inside.
inline float ToOutline(Point p, const std::vector<Point>& outline)
{
  float distance = std::numeric_limits<float>::max();
  bool  inside   = false;
  for (size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++) {
    const auto a = outline[i], b = outline[j];
    distance     = std::min(distance, ToSegment(p, a, b));
    if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
      inside = !inside;
  }
  return inside ? -distance : distance;
}

struct Picture {
  int32_t size = 0;
  // Rows from the top, four bytes a pixel: red, green, blue, opacity.
  std::vector<uint8_t> pixels;
};

// A badge: a hexagon, or an eight-pointed star for the special medals, with its icon. `level` is -1 for not earned.
inline Picture Paint(Icon icon, int32_t level, bool star, int32_t size)
{
  constexpr float    kPi = 3.14159265f;
  std::vector<Point> outline;
  const int          corners = star ? 16 : 6;
  for (int i = 0; i < corners; ++i) {
    const float angle  = 2 * kPi * static_cast<float>(i) / static_cast<float>(corners);
    const float radius = star && i % 2 == 1 ? 37.0f : 47.0f;
    outline.push_back({50 + radius * std::sin(angle), 50 - radius * std::cos(angle)});
  }
  const auto strokes = Strokes(icon);
  const auto colors  = ColorsOf(level);
  const float unit   = 100.0f / static_cast<float>(size);
  Picture     picture{size, std::vector<uint8_t>(static_cast<size_t>(size) * static_cast<size_t>(size) * 4)};
  const auto  mix = [](float a, uint8_t b, float part) { return a + (static_cast<float>(b) - a) * part; };
  for (int32_t y = 0; y < size; ++y)
    for (int32_t x = 0; x < size; ++x) {
      const Point p{(static_cast<float>(x) + 0.5f) * unit, (static_cast<float>(y) + 0.5f) * unit};
      const auto  cover = [&](float distance) { return std::clamp(0.5f - distance / unit, 0.0f, 1.0f); };
      const float edge  = ToOutline(p, outline);
      const float whole = cover(edge);
      auto*       out   = picture.pixels.data() + (static_cast<ptrdiff_t>(y) * size + x) * 4;
      if (whole <= 0) {
        // Clear, but in the edge's colour, so scaling it down darkens nothing.
        out[0] = colors.edge.r;
        out[1] = colors.edge.g;
        out[2] = colors.edge.b;
        continue;
      }
      float      r = colors.inside.r, g = colors.inside.g, b = colors.inside.b;
      const auto lay = [&](Rgb color, float part) {
        r = mix(r, color.r, part);
        g = mix(g, color.g, part);
        b = mix(b, color.b, part);
      };
      // The edge, and for the levels a thin line inside it.
      lay(colors.edge, cover(-edge - 5));
      if (!star)
        lay(colors.edge, 0.6f * cover(std::abs(-edge - 8.5f) - 0.7f));
      float line = 0;
      for (const auto& stroke : strokes)
        for (size_t i = 0; i + 1 < stroke.points.size(); ++i)
          line = std::max(line, cover(ToSegment(p, stroke.points[i], stroke.points[i + 1]) - stroke.width / 2));
      lay(colors.lines, line);
      const auto byte = [](float value) { return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 255.0f))); };
      out[0]          = byte(r);
      out[1]          = byte(g);
      out[2]          = byte(b);
      out[3]          = byte(whole * 255);
    }
  return picture;
}

// The picture as a PNG file, not compressed, which the game's own decoder makes a texture of.
inline std::vector<uint8_t> Png(const Picture& picture)
{
  std::vector<uint8_t> file{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  const auto           number = [](std::vector<uint8_t>& to, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
      to.push_back(static_cast<uint8_t>(value >> shift));
  };
  const auto chunk = [&](std::string_view type, const std::vector<uint8_t>& data) {
    number(file, static_cast<uint32_t>(data.size()));
    const auto start = file.size();
    file.insert(file.end(), type.begin(), type.end());
    file.insert(file.end(), data.begin(), data.end());
    uint32_t crc = 0xffffffffu;
    for (size_t i = start; i < file.size(); ++i) {
      crc ^= file[i];
      for (int bit = 0; bit < 8; ++bit)
        crc = crc & 1 ? 0xedb88320u ^ (crc >> 1) : crc >> 1;
    }
    number(file, ~crc);
  };
  const auto           size = static_cast<size_t>(picture.size);
  std::vector<uint8_t> header;
  number(header, static_cast<uint32_t>(size));
  number(header, static_cast<uint32_t>(size));
  header.insert(header.end(), {8, 6, 0, 0, 0});
  chunk("IHDR", header);

  std::vector<uint8_t> rows;
  for (size_t y = 0; y < size; ++y) {
    rows.push_back(0);
    rows.insert(rows.end(), picture.pixels.begin() + static_cast<ptrdiff_t>(y * size * 4),
                picture.pixels.begin() + static_cast<ptrdiff_t>((y + 1) * size * 4));
  }
  std::vector<uint8_t> packed{0x78, 0x01};
  uint32_t             a = 1, b = 0;
  for (const auto byte : rows) {
    a = (a + byte) % 65521;
    b = (b + a) % 65521;
  }
  for (size_t at = 0; at < rows.size();) {
    const auto part = std::min<size_t>(rows.size() - at, 65535);
    packed.push_back(at + part == rows.size());
    for (const auto value : {part, part ^ 0xffff}) {
      packed.push_back(static_cast<uint8_t>(value));
      packed.push_back(static_cast<uint8_t>(value >> 8));
    }
    packed.insert(packed.end(), rows.begin() + static_cast<ptrdiff_t>(at),
                  rows.begin() + static_cast<ptrdiff_t>(at + part));
    at += part;
  }
  number(packed, b << 16 | a);
  chunk("IDAT", packed);
  chunk("IEND", {});
  return file;
}
} // namespace medals

// --- Where it comes from ---

// session_stats.cc: what counts for the medals now, with the highest reputation this session; nothing before the
// statistics and the first resource list are there.
std::optional<medals::Facts> MedalFacts();
// fleet_bar.cc: the player's ships and their cargo; empty while the fleet bar is not there.
std::vector<medals::FleetCargo> MedalFleets();
// medals.cc: what the player holds.
const medals::Board& MedalBoard();
