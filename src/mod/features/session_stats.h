#pragma once

// The session statistics' logic (Sitzungsstatistik), without touching the game so it can be tested: the enemy group
// of a battle from the enemy hull's internal name, the resources gained and spent since the session's first full
// resource list, German names for the resources, the events' tags and the change of rank and points since first
// seen, and the German number and time texts. The day book keeps per game day what the sessions saw, for the tabs
// "Heute" and "Woche", in its own file.

#include "features/battle_stats.h"

#include <toml++/toml.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace session_stats
{
// --- Enemy groups ---

// What a battle was fought against, as the panel splits it. Ship classes do not matter, only the group.
enum class Group : int32_t {
  kMirror = 0,
  kPolaron,
  kFaction,
  kAugment,
  kBorg,
  kSwarm,
  kHostile,
  kPlayer,
  kOther,
  // Last, so the day book's older files read as before; their raids stay in kOther.
  kRaid,
};
inline constexpr size_t kGroups = 10;
inline constexpr std::array<std::string_view, kGroups> kGroupNames{
    "Spiegeluniversum", "Polaron-Prototypen", "Gruppierungsfeinde", "Augmente (Khan)",     "Borg",
    "Schwarm",          "Sonstige Feinde",    "Spieler (PvP)",      "Armadas & Stationen", "Raids",
};
// Short names for the week chart's legend.
inline constexpr std::array<std::string_view, kGroups> kGroupShort{
    "Spiegel", "Polaron", "Gruppierung", "Augmente", "Borg", "Schwarm", "Feinde", "PvP", "Armadas", "Raids",
};
// The letters on a group's generic symbol.
inline constexpr std::array<std::string_view, kGroups> kGroupMarks{
    "SU", "PP", "GF", "AK", "BO", "SW", "F", "PvP", "AR", "RD",
};

struct GroupToken {
  std::string_view token;
  Group            group;
};
// Parts of the enemy hull's internal name, as the read tests logged them: "Hull_L70_Survey_Mirror_Universe_...",
// "Hull_L68_Destroyer_Klg_Polaron_S1E1_G6", "..._AGG_...", "..._WOK_...".
inline constexpr std::array<GroupToken, 6> kGroupTokens{{
    {"Mirror_Universe", Group::kMirror},
    {"Polaron", Group::kPolaron},
    {"_AGG", Group::kFaction},
    {"WOK", Group::kAugment},
    {"Borg", Group::kBorg},
    {"Swarm", Group::kSwarm},
}};

// The group of a hostile from its hull's internal name; none when no part matches.
inline std::optional<Group> HostileGroup(std::string_view hull)
{
  for (const auto& [token, group] : kGroupTokens)
    if (hull.find(token) != std::string_view::npos)
      return group;
  return std::nullopt;
}

// Players, raids, and armadas and the own station, by the battle's kind; hostiles by their hull.
inline Group GroupOf(battle_stats::Kind kind, std::string_view hull)
{
  switch (kind) {
  case battle_stats::Kind::kHostile:
    return HostileGroup(hull).value_or(Group::kHostile);
  case battle_stats::Kind::kPlayer:
    return Group::kPlayer;
  case battle_stats::Kind::kRaid:
    return Group::kRaid;
  default:
    return Group::kOther;
  }
}

// --- Battles ---

inline constexpr int64_t kBucketSeconds = 300;

struct Tally {
  int32_t battles = 0;
  int32_t wins    = 0;
  int32_t losses  = 0;

  void Add(bool won)
  {
    ++battles;
    ++(won ? wins : losses);
  }

  Tally& operator+=(const Tally& other)
  {
    battles += other.battles;
    wins += other.wins;
    losses += other.losses;
    return *this;
  }
};

// Battles by group and by kind, with the total and how many had a reward.
struct Counts {
  std::array<Tally, kGroups>              groups{};
  std::array<Tally, battle_stats::kKinds> kinds{};
  Tally                                   total;
  int32_t                                 rewarded = 0;

  const Tally& operator[](Group group) const
  { return groups[static_cast<size_t>(group)]; }
  const Tally& operator[](battle_stats::Kind kind) const
  { return kinds[static_cast<size_t>(kind)]; }

  // Battles known only by their kind: days counted before the day book had the groups.
  int32_t Ungrouped() const
  {
    int32_t grouped = 0;
    for (const auto& tally : groups)
      grouped += tally.battles;
    return std::max(0, total.battles - grouped);
  }

  Counts& operator+=(const Counts& other)
  {
    for (size_t i = 0; i < kGroups; ++i)
      groups[i] += other.groups[i];
    for (size_t i = 0; i < battle_stats::kKinds; ++i)
      kinds[i] += other.kinds[i];
    total += other.total;
    rewarded += other.rewarded;
    return *this;
  }
};

// The session's battles by group and kind, and per 5 minutes since the session's start.
class Battles
{
public:
  Battles() = default;
  explicit Battles(int64_t start) : start_(start) {}

  // Counts a battle that started at or after the session's start; false when it started before or was counted.
  bool Add(int64_t id, int64_t started, Group group, battle_stats::Kind kind, bool won, bool reward)
  {
    if (!seen_.insert(id).second || started < start_)
      return false;
    counts_.groups[static_cast<size_t>(group)].Add(won);
    counts_.kinds[static_cast<size_t>(kind)].Add(won);
    counts_.total.Add(won);
    counts_.rewarded += reward;
    ++buckets_[(started - start_) / kBucketSeconds];
    return true;
  }

  int64_t Start() const
  { return start_; }
  bool Seen(int64_t id) const
  { return seen_.contains(id); }
  const Tally& operator[](Group group) const
  { return counts_[group]; }
  const Tally& operator[](battle_stats::Kind kind) const
  { return counts_[kind]; }
  const Tally& Total() const
  { return counts_.total; }
  int32_t Rewarded() const
  { return counts_.rewarded; }
  const Counts& Tallies() const
  { return counts_; }
  // Battles per 5 minutes, by the bucket's index since the start.
  const std::map<int64_t, int32_t>& Buckets() const
  { return buckets_; }

private:
  int64_t                                   start_ = 0;
  std::unordered_set<int64_t>               seen_;
  Counts                                    counts_;
  std::map<int64_t, int32_t>                buckets_;
};

// How many 5-minute buckets one bar of the timeline sums, so at most `bars` bars cover `buckets` buckets.
inline int64_t BucketsPerBar(int64_t buckets, int64_t bars)
{
  for (const int64_t step : {1, 2, 3, 6, 12, 24, 48})
    if ((buckets + step - 1) / step <= bars)
      return step;
  return (buckets + bars - 1) / bars;
}

// --- Resources ---

// The resources since the session's first full list: the first list is the start, and each later one is compared
// with the one before, so what came in and what went out are kept apart.
class Ledger
{
public:
  // Takes a full list in; returns what came in since the list before, by resource id (nothing for the first list).
  // What went out since then is LastSpent().
  std::vector<std::pair<int64_t, int64_t>> Update(const std::vector<std::pair<int64_t, int64_t>>& amounts)
  {
    std::vector<std::pair<int64_t, int64_t>> gains;
    const bool                               first = lists_ == 0;
    ++lists_;
    last_spent_.clear();
    for (const auto& [id, amount] : amounts) {
      if (first) {
        start_[id] = amount;
        now_[id]   = amount;
        continue;
      }
      auto       known = now_.find(id);
      const auto last  = known != now_.end() ? known->second : 0;
      if (known == now_.end())
        start_[id] = 0;
      now_[id] = amount;
      if (amount > last) {
        gained_[id] += amount - last;
        gains.emplace_back(id, amount - last);
      } else if (amount < last) {
        spent_[id] += last - amount;
        last_spent_.emplace_back(id, last - amount);
      }
    }
    return gains;
  }

  const std::vector<std::pair<int64_t, int64_t>>& LastSpent() const
  { return last_spent_; }

  bool Started() const
  { return lists_ > 0; }
  int32_t Lists() const
  { return lists_; }
  int64_t Start(int64_t id) const
  { return Of(start_, id); }
  int64_t Now(int64_t id) const
  { return Of(now_, id); }
  int64_t Gained(int64_t id) const
  { return Of(gained_, id); }
  // What went out, as a positive amount.
  int64_t Spent(int64_t id) const
  { return Of(spent_, id); }
  int64_t Net(int64_t id) const
  { return Now(id) - Start(id); }

  // Every resource that came in or went out, in no order.
  std::vector<int64_t> Moved() const
  {
    std::vector<int64_t> ids;
    for (const auto& [id, amount] : gained_)
      ids.push_back(id);
    for (const auto& [id, amount] : spent_)
      if (!gained_.contains(id))
        ids.push_back(id);
    return ids;
  }

private:
  static int64_t Of(const std::unordered_map<int64_t, int64_t>& map, int64_t id)
  {
    const auto found = map.find(id);
    return found != map.end() ? found->second : 0;
  }

  int32_t                                  lists_ = 0;
  std::vector<std::pair<int64_t, int64_t>> last_spent_;
  std::unordered_map<int64_t, int64_t>     start_;
  std::unordered_map<int64_t, int64_t> now_;
  std::unordered_map<int64_t, int64_t> gained_;
  std::unordered_map<int64_t, int64_t> spent_;
};

// The reputation resources of the three factions, as the read tests logged them, and their German names.
struct Faction {
  int64_t          reputation;
  std::string_view name;
  std::string_view mark;
};
inline constexpr std::array<Faction, 3> kFactions{{
    {970475396, "Föderation", "FÖD"},
    {156323681, "Klingonen", "KLG"},
    {4135751670, "Romulaner", "ROM"},
}};

// --- Resource names ---

// The German name of a resource and the row it is summed into: loot of one kind in several grades or rarities is one
// row, the reputation is not loot at all.
struct Label {
  std::string key;
  std::string text;
  bool        reputation = false;
  // False when the text is only the game's internal or English name.
  bool        known      = true;
};

inline std::string_view Rarity(char digit)
{
  switch (digit) {
  case '1':
    return "gewöhnlich";
  case '2':
    return "ungewöhnlich";
  case '3':
    return "selten";
  case '4':
    return "episch";
  default:
    return "";
  }
}

inline std::string_view FactionName(std::string_view internal)
{
  if (internal == "Federation")
    return "Föderation";
  if (internal == "Klingon")
    return "Klingonen";
  if (internal == "Romulan")
    return "Romulaner";
  if (internal == "Independent")
    return "Unabhängige";
  return internal;
}

inline std::vector<std::string_view> SplitUnderscore(std::string_view text)
{
  std::vector<std::string_view> parts;
  while (true) {
    const auto at = text.find('_');
    parts.push_back(text.substr(0, at));
    if (at == std::string_view::npos)
      return parts;
    text.remove_prefix(at + 1);
  }
}

// " (roh)" for "Raw", " (selten)" for "R3", nothing for anything else.
inline std::string GradeSuffix(std::string_view part)
{
  if (part == "Raw")
    return " (roh)";
  if (part.size() == 2 && part[0] == 'R' && !Rarity(part[1]).empty())
    return " (" + std::string(Rarity(part[1])) + ")";
  return "";
}

// "6" for "G6", empty for anything else.
inline std::string_view Grade(std::string_view part)
{
  if (part.size() < 2 || part[0] != 'G')
    return {};
  for (const char c : part.substr(1))
    if (c < '0' || c > '9')
      return {};
  return part.substr(1);
}

// The label of a resource from its internal id ("Resource_Parts_Battleship_G6_Raw") and the spec's plain name, which
// is often only the id again. `star` stands for the grade, "★" where the font has it.
inline Label LabelOf(std::string_view id, std::string_view plain, std::string_view star = "★")
{
  auto rest = id;
  if (rest.starts_with("Resource_"))
    rest.remove_prefix(9);
  const auto has   = [&](std::string_view part) { return rest.find(part) != std::string_view::npos; };
  const auto parts = SplitUnderscore(rest);
  const bool raw   = rest.ends_with("_Raw");
  const auto own   = [&](std::string text) { return Label{std::string(id), std::move(text)}; };

  if (rest.starts_with("FactionPoint_"))
    return {"rep:" + std::string(rest.substr(13)), "Ruf " + std::string(FactionName(rest.substr(13))), true};
  if (rest.starts_with("FactionToken_"))
    return {"faction_tokens", "Fraktionsmarken"};
  if (has("Polaron_Loot"))
    return {"polaron_loot", "Polaron-Beute"};
  if (has("Agg_Loot"))
    return {"agg_loot", "Gruppierungsbeute"};
  if (has("Augment_Loot"))
    return {"augment_loot", "Augment-Beute"};
  if (rest.starts_with("MU_WarpZone"))
    return {"mu_keys", "Spiegel-Schlüssel"};
  if (rest.starts_with("MU_Travel_Voucher"))
    return {"mu_vouchers", "Spiegel-Reisegutscheine"};
  if (rest.starts_with("SpeedUp"))
    return has("Repair") ? Label{"speedups_repair", "Reparatur-Beschleuniger"} : Label{"speedups", "Beschleuniger"};

  // Parts_<Class>_G<n>_<Raw|R<r>>
  if (parts.size() == 4 && parts[0] == "Parts" && !Grade(parts[2]).empty()) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 4> classes{{
        {"Battleship", "Kampfschiff"},
        {"Destroyer", "Abfangjäger"},
        {"Explorer", "Forschungsschiff"},
        {"Survey", "Miner"},
    }};
    std::string name(parts[1]);
    for (const auto& [internal, german] : classes)
      if (parts[1] == internal)
        name = german;
    return own(name + "-Teile " + std::string(star) + std::string(Grade(parts[2])) + GradeSuffix(parts[3]));
  }
  // G<n>_<Material>_<Raw|R<r>>
  if (parts.size() == 3 && !Grade(parts[0]).empty()) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 4> materials{{
        {"Ore", "Erz"},
        {"Crystal", "Kristall"},
        {"Gas", "Gas"},
        {"Hydrocarbon", "Kohlenwasserstoff"},
    }};
    std::string name(parts[1]);
    for (const auto& [internal, german] : materials)
      if (parts[1] == internal)
        name = german;
    return own(name + " " + std::string(star) + std::string(Grade(parts[0])) + GradeSuffix(parts[2]));
  }
  constexpr std::array<std::pair<std::string_view, std::string_view>, 3> basics{{
      {"Tritanium", "Tritanium"},
      {"Dilithium", "Dilithium"},
      {"Parsteel", "Parstahl"},
  }};
  // "Parsteel", "Parsteel_T2" (Sigma) and "_Raw"; not the tokens like "Tritanium_T2Token_10k".
  const bool basic = std::all_of(parts.begin() + 1, parts.end(),
                                 [](std::string_view part) { return part == "T2" || part == "Raw"; });
  const bool sigma = std::ranges::find(parts, std::string_view("T2")) != parts.end();
  for (const auto& [internal, german] : basics)
    if (basic && parts[0] == internal)
      return own((sigma ? "Sigma-" : "") + std::string(german) + (raw ? " (roh)" : ""));
  // Own German names; matched by the id without "Resource_" or by the game's English name.
  constexpr std::pair<std::string_view, std::string_view> named[] = {
      {"Latinum", "Latinum"},
      {"ResonanceCharge", "Resonanzladung"},
      {"Intel", "Intel"},
      {"ShipXP", "Schiffs-EP"},
      {"RelocationToken", "Umzugsmarken"},
      {"Dauntless_Ability_Juice", "Dauntless-Systemscans"},
      {"WOK_Champion_Token", "Champion-Marken (Khan)"},
      {"Territory Capture Pass Points", "Gebietseroberungs-Passpunkte"},
      {"Consulate Luminous Cores", "Leuchtende Konsulatskerne"},
      {"Consulate Quantum Cores", "Quanten-Konsulatskerne"},
      {"TC Refined Dust", "Raffinierter Gebietsstaub"},
      {"Sector Prism", "Sektorprisma"},
      {"Luminous Prism", "Leuchtprisma"},
      {"Quantum Prism", "Quantenprisma"},
      {"T1 Raw TC Material", "Gebietsmaterial T1 (roh)"},
      {"T2 Raw TC Material", "Gebietsmaterial T2 (roh)"},
      {"T3 Raw TC Material", "Gebietsmaterial T3 (roh)"},
      {"Unc Academy Credits", "Akademie-Credits (ungewöhnlich)"},
      {"Rare Academy Credits", "Akademie-Credits (selten)"},
      {"Uncommon Progenitor Alloy", "Vorläufer-Legierung (ungewöhnlich)"},
      {"Pink Particle", "Rosa Partikel"},
  };
  for (const auto& [internal, german] : named)
    if (rest == internal || plain == internal)
      return own(std::string(german));
  if (!plain.empty() && plain != id && !plain.starts_with("Resource_"))
    return {std::string(id), std::string(plain), false, false};
  std::string text(rest);
  std::ranges::replace(text, '_', ' ');
  return {std::string(id), std::move(text), false, false};
}

// One row of the loot list: a resource, or several summed under one label.
struct LootRow {
  std::string key;
  std::string text;
  int64_t     gained = 0;
  int64_t     spent  = 0;
  int32_t     kinds  = 0;
};

struct Moved {
  Label   label;
  int64_t gained = 0;
  int64_t spent  = 0;
};

// The loot rows without the reputation: summed by label, "(4 Sorten)" where several resources went into one, what
// came in most first, then what only went out.
inline std::vector<LootRow> LootRows(const std::vector<Moved>& moved)
{
  std::vector<LootRow>               rows;
  std::unordered_map<std::string, size_t> at;
  for (const auto& item : moved) {
    if (item.label.reputation || (item.gained == 0 && item.spent == 0))
      continue;
    auto found = at.find(item.label.key);
    if (found == at.end()) {
      found = at.emplace(item.label.key, rows.size()).first;
      rows.push_back({item.label.key, item.label.text});
    }
    auto& row = rows[found->second];
    row.gained += item.gained;
    row.spent += item.spent;
    ++row.kinds;
  }
  for (auto& row : rows)
    if (row.kinds > 1)
      row.text += std::format(" ({} Sorten)", row.kinds);
  std::ranges::sort(rows, [](const LootRow& a, const LootRow& b) {
    if (a.gained != b.gained)
      return a.gained > b.gained;
    if (a.spent != b.spent)
      return a.spent > b.spent;
    return a.text < b.text;
  });
  return rows;
}

// --- Loot by source ---

// Where loot came from, as the loot card's switches split it.
enum class Source : int32_t {
  kRaid = 0,
  kPvp,
  kPve,
  kEvent,
  kRefinery,
  kChest,
  kOther,
};
inline constexpr size_t kSources = 7;
inline constexpr std::array<std::string_view, kSources> kSourceNames{
    "Raids", "PvP", "PvE", "Events", "Raffinerie", "Kisten", "Sonstiges",
};
inline constexpr std::array<std::string_view, kSources> kSourceKeys{
    "raid", "pvp", "pve", "event", "refinery", "chest", "other",
};

// What came in, by source and then by resource id.
using SourceAmounts = std::array<std::map<int64_t, int64_t>, kSources>;

// The source of a battle's loot by its kind: raids; players and the own station; hostiles and armadas.
inline Source SourceOf(battle_stats::Kind kind)
{
  switch (kind) {
  case battle_stats::Kind::kRaid:
    return Source::kRaid;
  case battle_stats::Kind::kPlayer:
  case battle_stats::Kind::kStation:
    return Source::kPvp;
  default:
    return Source::kPve;
  }
}

// What one full list brought, put to its source by `rule` ("Kiste", "Kriegsraum", "Raffinerie", "Event", "Flotte",
// "Zeit" or "Rest"), with the battle it went to (0 for none), the event whose reward it was (0 for none), and for
// the log the own fleets the answer delivered for and the other parts of the server's answer it came in.
struct Attributed {
  int64_t                                  at      = 0;
  Source                                   source  = Source::kOther;
  std::string_view                         rule    = "Rest";
  int64_t                                  battle  = 0;
  int64_t                                  started = 0;
  int64_t                                  fleet   = 0;
  int64_t                                  event   = 0;
  std::vector<int64_t>                     fleets;
  std::string                              groups;
  std::vector<std::pair<int64_t, int64_t>> gains;
};

// The internal name of a resource by id ("Resource_G7_Ore_Raw"), empty when not known.
using NameOf = std::function<std::string(int64_t)>;

// The war room's chest: Warchest keys went out.
inline bool OpensWarchest(const std::vector<std::pair<int64_t, int64_t>>& spent, const NameOf& name)
{
  return std::ranges::any_of(spent, [&](const auto& entry) { return name(entry.first) == "Resource_Warchest_Keys"; });
}

// The refinery: a raw resource went out and a refined one of it came in ("Resource_G7_Ore_Raw" to "..._R1",
// "Resource_Parsteel_T2_Raw" to "Resource_Parsteel_T2"), or a raw material went out and anything came in
// ("Resource_TC_Resource_Raw_R1" in the territory capture tab).
inline bool Refines(const std::vector<std::pair<int64_t, int64_t>>& gains,
                    const std::vector<std::pair<int64_t, int64_t>>& spent, const NameOf& name)
{
  std::vector<std::string> raw;
  for (const auto& [id, amount] : spent)
    if (auto text = name(id); text.ends_with("_Raw"))
      raw.push_back(text.substr(0, text.size() - 4));
    else if (text.find("_Raw_") != std::string::npos && !gains.empty())
      return true;
  return std::ranges::any_of(gains, [&](const auto& entry) {
    const auto text = name(entry.first);
    return !text.ends_with("_Raw")
           && std::ranges::any_of(raw, [&](const std::string& base) { return text.starts_with(base); });
  });
}

// Whether all that came in is parsteel, tritanium or dilithium, Sigma ones too: what a raid on a station brings.
inline bool RaidCargo(const std::vector<std::pair<int64_t, int64_t>>& gains, const NameOf& name)
{
  static constexpr std::string_view kRaided[] = {"Resource_Parsteel", "Resource_Tritanium", "Resource_Dilithium"};
  return !gains.empty() && std::ranges::all_of(gains, [&](const auto& entry) {
    const auto       text = name(entry.first);
    std::string_view base = text;
    if (base.ends_with("_T2"))
      base.remove_suffix(3);
    return std::ranges::find(kRaided, base) != std::end(kRaided);
  });
}

// A daily goal's reward: the daily points (Resource_Daily_Meta1) that fill the daily goals' chest row came in.
inline bool DailyPoints(const std::vector<std::pair<int64_t, int64_t>>& gains, const NameOf& name)
{
  return std::ranges::any_of(gains, [&](const auto& entry) { return name(entry.first) == "Resource_Daily_Meta1"; });
}

// The events' reward counters (the index of the last reward paid out, per event): a counter that goes up by n is n
// rewards paid; the first look at an event only learns its counter, and one going down (a new day) pays none.
class RewardCounters
{
public:
  // How many rewards the event paid since the last look: by how much its counter went up.
  int64_t See(int64_t event, int64_t index)
  {
    const auto [found, added] = last_.try_emplace(event, index);
    if (added)
      return 0;
    const auto paid = index > found->second ? index - found->second : 0;
    found->second   = index;
    return paid;
  }

private:
  std::unordered_map<int64_t, int64_t> last_;
};

// Puts what came in to where it came from; the game does not say, so in this order (times in Unix seconds):
//   1. with opened chests in the same answer to the chests;
//   2. when Warchest keys went out, to the events (the war room's chest);
//   3. when daily points came in without a fleet's cargo, to the events (a daily goal: the game keeps a claimed goal
//      in its list until the goals' screen closes, so the list cannot tell when);
//   4. when a raw resource went out and a refined one of it came in, or, without a fleet's cargo, up to kRefine seconds
//      after a refinery purchase or a faction shop claim, to the refinery;
//   5. when the answer delivered no fleet's cargo and an event's reward counter went up (the daily goals' chest row's
//      too) up to kClaim seconds before or after, to the events (each reward to one list);
//   6. when only parsteel, tritanium and dilithium (Sigma ones too) came in and nothing went out, to the raids if an
//      own raid started up to kFleetAfter before when the answer delivered a fleet's cargo, up to kAfter before when
//      not (or kFleetBefore after, as the game's clock may differ): the answer often leaves the raider out, and
//      another fleet's later battle would win;
//   7. when the answer delivered a fleet's cargo (`fleets`), to the kind of that fleet's last battle (the same times);
//   8. to the kind of the battle that started last up to kAfter seconds before;
//   9. else to Sonstiges.
// In steps 7 and 8 a raid counts only for parsteel, tritanium and dilithium: a raid on a station brings nothing else.
// Steps 1 to 5 decide as soon as they apply; else a list waits kSettle seconds, so its battle is listed and a
// reward counter looked at by then.
class Attribution
{
public:
  static constexpr int64_t kSettle      = 45;
  static constexpr int64_t kAfter       = 90;
  static constexpr int64_t kClaim       = 10;
  static constexpr int64_t kFleetBefore = 30;
  static constexpr int64_t kFleetAfter  = 30 * 60;
  static constexpr size_t  kBattles     = 128;
  static constexpr size_t  kClaims      = 64;
  static constexpr int64_t kRefine      = 15;
  static constexpr size_t  kRefinings   = 64;

  void AddBattle(int64_t id, int64_t started, battle_stats::Kind kind, int64_t fleet)
  {
    battles_.push_back({id, started, kind, fleet});
    while (battles_.size() > kBattles)
      battles_.pop_front();
  }

  // A reward of `event` paid out at `at`; `daily` for a chest of the daily goals' chest row.
  void AddClaim(int64_t at, int64_t event, bool daily = false)
  {
    claims_.push_back({at, event, daily, false});
    while (claims_.size() > kClaims)
      claims_.pop_front();
  }

  // A refinery purchase or a faction shop claim at `at`.
  void AddRefining(int64_t at)
  {
    refinings_.push_back(at);
    while (refinings_.size() > kRefinings)
      refinings_.pop_front();
  }

  // What a full list brought and took: `chests` when opened chests came in the same answer, `fleets` the own fleets
  // whose cargo the answer delivered (none when it delivered no cargo).
  void AddGains(int64_t at, bool chests, std::vector<int64_t> fleets, std::string groups,
                std::vector<std::pair<int64_t, int64_t>> gains, std::vector<std::pair<int64_t, int64_t>> spent = {})
  {
    if (!gains.empty())
      pending_.push_back({at, chests, std::move(fleets), std::move(groups), std::move(gains), std::move(spent)});
  }

  // Puts the lists that can be decided at `now` to their sources, and returns them; `name` gives the resources'
  // internal names for steps 2 to 4 and 6 (left out without it).
  std::vector<Attributed> Settle(int64_t now, const NameOf& name = {})
  {
    std::vector<Attributed> done;
    for (auto it = pending_.begin(); it != pending_.end();) {
      auto       result = Decide(*it, name);
      const bool waited = now - it->at >= kSettle;
      if (!result && !waited) {
        ++it;
        continue;
      }
      if (!result)
        result = Late(*it, name);
      for (const auto& [id, amount] : result->gains)
        gained_[static_cast<size_t>(result->source)][id] += amount;
      done.push_back(std::move(*result));
      it = pending_.erase(it);
    }
    return done;
  }

  const SourceAmounts& Gained() const
  { return gained_; }
  // The lists still waiting.
  size_t Pending() const
  { return pending_.size(); }

private:
  struct Battle {
    int64_t            id;
    int64_t            started;
    battle_stats::Kind kind;
    int64_t            fleet;
  };
  struct Claim {
    int64_t at;
    int64_t event;
    bool    daily = false;
    bool    used  = false;
  };
  struct List {
    int64_t                                  at;
    bool                                     chests;
    std::vector<int64_t>                     fleets;
    std::string                              groups;
    std::vector<std::pair<int64_t, int64_t>> gains;
    std::vector<std::pair<int64_t, int64_t>> spent;
  };

  static Attributed Result(const List& list, Source source, std::string_view rule)
  {
    return {.at     = list.at,
            .source = source,
            .rule   = rule,
            .fleets = list.fleets,
            .groups = list.groups,
            .gains  = list.gains};
  }

  // Steps 1 to 5, which decide at once; none when they do not apply (yet).
  std::optional<Attributed> Decide(const List& list, const NameOf& name)
  {
    if (list.chests)
      return Result(list, Source::kChest, "Kiste");
    if (name && OpensWarchest(list.spent, name))
      return Result(list, Source::kEvent, "Kriegsraum");
    if (name && list.fleets.empty() && DailyPoints(list.gains, name))
      return Result(list, Source::kEvent, "Tagesziel");
    if ((name && Refines(list.gains, list.spent, name)) || (list.fleets.empty() && RefinedAt(list.at)))
      return Result(list, Source::kRefinery, "Raffinerie");
    if (auto* claim = list.fleets.empty() ? ClaimAt(list.at) : nullptr) {
      claim->used  = true;
      auto result  = Result(list, Source::kEvent, claim->daily ? "Tagesziel-Kiste" : "Event");
      result.event = claim->event;
      return result;
    }
    return std::nullopt;
  }

  // Steps 6 to 9, after the wait.
  Attributed Late(const List& list, const NameOf& name) const
  {
    const bool  cargo  = !list.fleets.empty();
    const bool  raided = name && RaidCargo(list.gains, name);
    const bool  raids  = !name || raided;
    const auto* raid   = raided && list.spent.empty() ? RaidBattle(list.at, cargo ? kFleetAfter : kAfter) : nullptr;
    const auto* fleet  = raid ? raid : cargo ? FleetBattle(list.at, list.fleets, raids) : nullptr;
    const auto* battle = fleet ? fleet : BattleAt(list.at, raids);
    auto        result = Result(list, Source::kOther, raid ? "Raid" : fleet ? "Flotte" : battle ? "Zeit" : "Rest");
    if (battle) {
      result.source  = SourceOf(battle->kind);
      result.battle  = battle->id;
      result.started = battle->started;
      result.fleet   = battle->fleet;
    }
    return result;
  }

  static bool IsRaid(const Battle& battle)
  { return battle.kind == battle_stats::Kind::kRaid; }

  // The latest battle that started up to kAfter seconds before `at`; raids only when `raids`.
  const Battle* BattleAt(int64_t at, bool raids) const
  {
    const Battle* best = nullptr;
    for (const auto& battle : battles_)
      if ((raids || !IsRaid(battle)) && battle.started <= at && at - battle.started <= kAfter
          && (!best || battle.started > best->started))
        best = &battle;
    return best;
  }

  // The latest own raid that started up to `before` seconds before `at`, or kFleetBefore after.
  const Battle* RaidBattle(int64_t at, int64_t before) const
  {
    const Battle* best = nullptr;
    for (const auto& battle : battles_)
      if (IsRaid(battle) && battle.started <= at + kFleetBefore && at - battle.started <= before
          && (!best || battle.started > best->started))
        best = &battle;
    return best;
  }

  // The latest battle of one of `fleets` around `at`; raids only when `raids`.
  const Battle* FleetBattle(int64_t at, const std::vector<int64_t>& fleets, bool raids) const
  {
    const Battle* best = nullptr;
    for (const auto& battle : battles_)
      if ((raids || !IsRaid(battle)) && std::ranges::find(fleets, battle.fleet) != fleets.end()
          && battle.started <= at + kFleetBefore && at - battle.started <= kFleetAfter
          && (!best || battle.started > best->started))
        best = &battle;
    return best;
  }

  // A refinery purchase up to kRefine seconds before `at`.
  bool RefinedAt(int64_t at) const
  {
    return std::ranges::any_of(refinings_, [&](int64_t refined) { return refined <= at && at - refined <= kRefine; });
  }

  // The reward paid out nearest to `at`, up to kClaim seconds away, that no list took yet.
  Claim* ClaimAt(int64_t at)
  {
    Claim* best = nullptr;
    for (auto& claim : claims_)
      if (!claim.used && std::abs(claim.at - at) <= kClaim
          && (!best || std::abs(claim.at - at) < std::abs(best->at - at)))
        best = &claim;
    return best;
  }

  std::deque<Battle> battles_;
  std::deque<Claim>  claims_;
  std::deque<int64_t> refinings_;
  std::deque<List>   pending_;
  SourceAmounts      gained_{};
};

// --- Text ---

// "1,25" with the German decimal comma.
inline std::string Decimal(double value, int decimals)
{
  auto text = std::format("{:.{}f}", value, decimals);
  std::ranges::replace(text, '.', ',');
  return text;
}

// "9.999", "23 Tsd.", "1,25 Mio", "13,1 Mio", "309 Mio", "40,1 Mrd", "354 Bio.".
inline std::string Short(int64_t value)
{
  const double amount = value < 0 ? -static_cast<double>(value) : static_cast<double>(value);
  if (amount < 10000)
    return battle_stats::Number(value);
  constexpr std::array<std::pair<double, std::string_view>, 4> units{{
      {1e12, "Bio."},
      {1e9, "Mrd"},
      {1e6, "Mio"},
      {1e3, "Tsd."},
  }};
  for (const auto& [size, unit] : units) {
    if (amount < size)
      continue;
    const double scaled   = amount / size;
    const int    decimals = size == 1e3 || scaled >= 100 ? 0 : scaled >= 10 ? 1 : 2;
    return (value < 0 ? "-" : "") + Decimal(scaled, decimals) + " " + std::string(unit);
  }
  return battle_stats::Number(value);
}

// "+13,1 Mio", "-300", "0".
inline std::string Signed(int64_t value)
{ return value > 0 ? "+" + Short(value) : Short(value); }

// "45 min", "5 h 07", "2 T 5 h"; "vorbei" once it ran out.
inline std::string TimeLeft(int64_t seconds)
{
  if (seconds <= 0)
    return "vorbei";
  if (seconds < 3600)
    return std::format("{} min", std::max<int64_t>(1, seconds / 60));
  if (seconds < 86400)
    return std::format("{} h {:02}", seconds / 3600, seconds % 3600 / 60);
  return std::format("{} T {} h", seconds / 86400, seconds % 86400 / 3600);
}

// "0:29 h" for how long the session runs.
inline std::string Duration(int64_t seconds)
{
  seconds = std::max<int64_t>(0, seconds);
  return std::format("{}:{:02} h", seconds / 3600, seconds % 3600 / 60);
}

// "12:25" for local seconds (a local date and time counted like Unix seconds).
inline std::string Clock(int64_t local)
{
  const auto in_day = ((local % 86400) + 86400) % 86400;
  return std::format("{:02}:{:02}", in_day / 3600, in_day % 3600 / 60);
}

// "Sa" for a day counted from 1970-01-01, which was a Thursday.
inline std::string_view Weekday(int64_t day)
{
  constexpr std::array<std::string_view, 7> kNames{"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
  return kNames[static_cast<size_t>(((day + 3) % 7 + 7) % 7)];
}

// "Sa 05.12." for a day counted from 1970-01-01.
inline std::string DayLabel(int64_t day)
{
  const auto date = battle_stats::CivilFromDays(day);
  return std::format("{} {:02}.{:02}.", Weekday(day), date.day, date.month);
}

// --- Events ---

enum class Scope : int32_t {
  kSolo = 0,
  kAlliance,
  kServer,
};

// A running event as the panel shows it.
struct Event {
  int64_t     id = 0;
  std::string title;
  Scope       scope = Scope::kSolo;
  // A cross-server event (XEBL, XABL).
  bool cross = false;
  // A ranking: the player (or the alliance) has a place; else only milestones.
  bool    ranked      = false;
  int64_t rank        = 0;
  int64_t score       = 0;
  int64_t remaining   = 0;
  int64_t next_reward = 0;
  // The event's art name ("Eliminator"), for the game's generic picture "Event_Eliminator".
  std::string asset;
};

inline std::string_view ScopeWord(Scope scope)
{
  switch (scope) {
  case Scope::kSolo:
    return "SOLO";
  case Scope::kAlliance:
    return "ALLIANZ";
  default:
    return "SERVER";
  }
}

// The event's kind as the event names end in the game: EBL, EMS, ABL, AMS, GMS, XEBL, XABL.
inline std::string Code(const Event& event)
{
  std::string code = event.cross ? "X" : "";
  code += event.scope == Scope::kSolo ? "E" : event.scope == Scope::kAlliance ? "A" : "G";
  return code + (event.ranked ? "BL" : "MS");
}

// "SOLO · EBL".
inline std::string Tag(const Event& event)
{ return std::string(ScopeWord(event.scope)) + " · " + Code(event); }

// A title from the event's art name while the game's German title is not found:
// "m96_polaron_war_strongholds_sms_visual_asset_filename" gives "Polaron War Strongholds".
inline std::string TitleFromAsset(std::string_view asset)
{
  constexpr std::string_view kTail = "_visual_asset_filename";
  if (asset.ends_with(kTail))
    asset.remove_suffix(kTail.size());
  auto parts = SplitUnderscore(asset);
  // A leading season ("m96") or "postbug" is no part of the name.
  if (!parts.empty()) {
    const auto first   = parts.front();
    const bool season  = first.size() >= 2 && first[0] == 'm'
                        && std::ranges::all_of(first.substr(1), [](char c) { return c >= '0' && c <= '9'; });
    if (season || first == "postbug")
      parts.erase(parts.begin());
  }
  constexpr std::array<std::string_view, 12> kDropped{"sms", "ems", "ebl", "abl", "slb", "gms",
                                                      "yellow", "blue", "red", "green", "purple", "orange"};
  while (!parts.empty() && std::ranges::find(kDropped, parts.back()) != kDropped.end())
    parts.pop_back();
  std::string title;
  for (const auto part : parts) {
    if (part.empty())
      continue;
    if (!title.empty())
      title += ' ';
    title += part;
    const auto at = title.size() - part.size();
    if (title[at] >= 'a' && title[at] <= 'z')
      title[at] = static_cast<char>(title[at] - 'a' + 'A');
  }
  return title.empty() ? "Event" : title;
}

// The rank and points of each event when the session first saw it, for the change since.
class EventLog
{
public:
  void See(const Event& event)
  { first_.try_emplace(event.id, First{event.rank, event.score}); }

  // Places gained since first seen: positive is better (a smaller number).
  int64_t RankChange(const Event& event) const
  {
    const auto found = first_.find(event.id);
    if (found == first_.end() || found->second.rank <= 0 || event.rank <= 0)
      return 0;
    return found->second.rank - event.rank;
  }

  int64_t ScoreChange(const Event& event) const
  {
    const auto found = first_.find(event.id);
    return found == first_.end() ? 0 : event.score - found->second.score;
  }

private:
  struct First {
    int64_t rank  = 0;
    int64_t score = 0;
  };
  std::unordered_map<int64_t, First> first_;
};

// The running events, solo first, then alliance, then server, each the one ending soonest first.
inline std::vector<Event> Running(std::vector<Event> events)
{
  std::erase_if(events, [](const Event& event) { return event.remaining <= 0; });
  std::ranges::stable_sort(events, [](const Event& a, const Event& b) {
    if (a.scope != b.scope)
      return a.scope < b.scope;
    return a.remaining < b.remaining;
  });
  return events;
}

// The best place in the running ranked events: how many are first, or the best place; 0 without any.
struct Best {
  int64_t rank  = 0;
  int32_t count = 0;
};
inline Best BestRank(const std::vector<Event>& events)
{
  Best best;
  for (const auto& event : events) {
    if (!event.ranked || event.rank <= 0)
      continue;
    if (best.rank == 0 || event.rank < best.rank)
      best = {event.rank, 1};
    else if (event.rank == best.rank)
      ++best.count;
  }
  return best;
}

// --- The day book ---

// One session's part of a game day, for the day's table of sessions. Times are local seconds.
struct SessionPart {
  int64_t start      = 0;
  int64_t end        = 0;
  int32_t battles    = 0;
  int32_t losses     = 0;
  int32_t chests     = 0;
  int64_t reputation = 0;
};

// What the day book keeps of one game day: the battles by group and kind (days taken over from the battle statistics
// know only the kinds), the own ships lost, what came in and went out by resource id, what came in by source (days
// before the sources know none), the chests, the time played, the battles and the reputation per hour since the
// day's start, and the sessions by their start (Unix seconds).
struct Day {
  int64_t                         seconds = 0;
  Counts                          counts;
  std::map<std::string, int32_t>  lost;
  std::map<int64_t, int64_t>      gained;
  std::map<int64_t, int64_t>      spent;
  SourceAmounts                   sources{};
  int32_t                         chests = 0;
  std::array<int32_t, 24>         hours{};
  std::array<int64_t, 24>         reputation{};
  std::map<int64_t, SessionPart>  sessions;

  // Played in, with resources: not a day taken over from the battle statistics.
  bool Detailed() const
  { return seconds > 0 || !gained.empty() || !spent.empty() || chests > 0; }

  // The net reputation of the three factions.
  int64_t Reputation() const
  {
    int64_t net = 0;
    for (const auto& faction : kFactions) {
      if (const auto found = gained.find(faction.reputation); found != gained.end())
        net += found->second;
      if (const auto found = spent.find(faction.reputation); found != spent.end())
        net -= found->second;
    }
    return net;
  }

  int32_t Lost() const
  {
    int32_t count = 0;
    for (const auto& [name, times] : lost)
      count += times;
    return count;
  }

  // Sums another day in; the sessions are kept by their start, so a session over two days counts on both.
  Day& operator+=(const Day& other)
  {
    seconds += other.seconds;
    counts += other.counts;
    for (const auto& [name, count] : other.lost)
      lost[name] += count;
    for (const auto& [id, amount] : other.gained)
      gained[id] += amount;
    for (const auto& [id, amount] : other.spent)
      spent[id] += amount;
    for (size_t i = 0; i < kSources; ++i)
      for (const auto& [id, amount] : other.sources[i])
        sources[i][id] += amount;
    chests += other.chests;
    for (size_t i = 0; i < 24; ++i) {
      hours[i] += other.hours[i];
      reputation[i] += other.reputation[i];
    }
    for (const auto& [start, part] : other.sessions)
      sessions.try_emplace(start, part);
    return *this;
  }
};

// Tallies as [battles, wins, losses] each, and amounts by resource id, as the statistics' files keep them.
inline toml::array TallyArray(const auto& list)
{
  toml::array array;
  for (const auto& tally : list)
    array.push_back(toml::array{tally.battles, tally.wins, tally.losses});
  return array;
}

inline toml::table AmountTable(const std::map<int64_t, int64_t>& map)
{
  toml::table table;
  for (const auto& [id, amount] : map)
    if (amount != 0)
      table.insert(std::to_string(id), amount);
  return table;
}

inline void ReadTallies(const toml::node_view<const toml::node>& node, auto& list)
{
  const auto* array = node.as_array();
  for (size_t i = 0; array && i < array->size() && i < list.size(); ++i)
    if (const auto* values = array->get(i)->as_array(); values && values->size() == 3)
      list[i] = {values->get(0)->value_or(0), values->get(1)->value_or(0), values->get(2)->value_or(0)};
}

inline void ReadAmounts(const toml::node_view<const toml::node>& node, std::map<int64_t, int64_t>& map)
{
  if (const auto* table = node.as_table())
    for (const auto& [key, value] : *table) {
      int64_t    id     = 0;
      const auto text   = key.str();
      const auto parsed = std::from_chars(text.data(), text.data() + text.size(), id);
      if (parsed.ec == std::errc() && parsed.ptr == text.data() + text.size())
        if (const auto amount = value.value<int64_t>(); amount && *amount != 0)
          map[id] = *amount;
    }
}

// Renames a file that cannot be read to "<name>_unlesbar_<date>_<time>.toml" beside it (`local` in seconds), so it is
// not written over. The new path, or nothing when that failed and the file is still where it was.
inline std::optional<std::filesystem::path> SetAside(const std::filesystem::path& path, int64_t local)
{
  const std::chrono::sys_seconds time{std::chrono::seconds{local}};
  auto                           aside = path;
  aside.replace_filename(path.stem().string() + std::format("_unlesbar_{:%Y-%m-%d_%H%M%S}", time)
                         + path.extension().string());
  std::error_code error;
  if (std::filesystem::exists(aside, error) || error)
    return std::nullopt;
  std::filesystem::rename(path, aside, error);
  if (error)
    return std::nullopt;
  return aside;
}

// The game days the sessions saw, kept for kKeptDays, and the ids of the last battles counted, so a battle the game
// lists again (also after a restart) is not counted twice. The game day starts at `reset` local time.
class Book
{
public:
  static constexpr size_t  kRemembered = 2000;
  static constexpr int64_t kKeptDays   = 14;

  // The local seconds a game day starts at.
  static int64_t DayStart(int64_t day, int32_t reset)
  { return day * 86400 + int64_t{reset} * 3600; }

  // The hour since the game day's start, 0 to 23.
  static size_t Hour(int64_t local, int32_t reset)
  {
    const auto day = battle_stats::GameDay(local, reset);
    return static_cast<size_t>(std::clamp<int64_t>((local - DayStart(day, reset)) / 3600, 0, 23));
  }

  bool Seen(int64_t id) const
  { return seen_.contains(id); }

  // Counts a battle once by its id on the game day and hour it started (local seconds); `session` is the start of the
  // session it was fought in (Unix seconds), 0 for a battle between sessions. False when it was counted before.
  bool AddBattle(int64_t id, int64_t local, int32_t reset, Group group, battle_stats::Kind kind, bool won, bool reward,
                 const std::vector<std::string>& lost, int64_t session)
  {
    if (!Remember(id))
      return false;
    auto& day = days_[battle_stats::GameDay(local, reset)];
    day.counts.groups[static_cast<size_t>(group)].Add(won);
    day.counts.kinds[static_cast<size_t>(kind)].Add(won);
    day.counts.total.Add(won);
    day.counts.rewarded += reward;
    ++day.hours[Hour(local, reset)];
    for (const auto& name : lost)
      ++day.lost[name.empty() ? std::string("Unbekanntes Schiff") : name];
    if (session != 0) {
      auto& part = Part(day, session, local);
      ++part.battles;
      part.losses += !won;
    }
    return true;
  }

  // The time played from `from` to `to` (local seconds) in the session that started at `session`, split at the
  // game days' starts.
  void Played(int64_t session, int64_t from, int64_t to, int32_t reset)
  {
    while (from < to) {
      const auto day   = battle_stats::GameDay(from, reset);
      const auto until = std::min(to, DayStart(day + 1, reset));
      auto&      entry = days_[day];
      entry.seconds += until - from;
      auto& part = Part(entry, session, from);
      part.end   = std::max(part.end, until);
      from       = until;
    }
  }

  // What came in and went out by resource id, the chests, the net reputation and what came in by source since the
  // last call, on the game day and hour of `local`.
  void Moved(int64_t session, int64_t local, int32_t reset, const std::map<int64_t, int64_t>& gained,
             const std::map<int64_t, int64_t>& spent, int32_t chests, int64_t reputation,
             const SourceAmounts& sources = {})
  {
    auto& day = days_[battle_stats::GameDay(local, reset)];
    for (const auto& [id, amount] : gained)
      day.gained[id] += amount;
    for (const auto& [id, amount] : spent)
      day.spent[id] += amount;
    for (size_t i = 0; i < kSources; ++i)
      for (const auto& [id, amount] : sources[i])
        day.sources[i][id] += amount;
    day.chests += chests;
    day.reputation[Hour(local, reset)] += reputation;
    if (session != 0) {
      auto& part = Part(day, session, local);
      part.chests += chests;
      part.reputation += reputation;
    }
  }

  // Whether `day` is before the last kKeptDays up to `today`.
  static bool Expired(int64_t day, int64_t today)
  { return day <= today - kKeptDays; }

  // Drops the expired days.
  void Prune(int64_t today)
  { std::erase_if(days_, [&](const auto& entry) { return Expired(entry.first, today); }); }

  // The day, or an empty one.
  Day Of(int64_t day) const
  {
    const auto found = days_.find(day);
    return found != days_.end() ? found->second : Day{};
  }

  // The days from `first` to `last`, both included, summed.
  Day Sum(int64_t first, int64_t last) const
  {
    Day sum;
    for (auto it = days_.lower_bound(first); it != days_.end() && it->first <= last; ++it)
      sum += it->second;
    return sum;
  }

  const std::map<int64_t, Day>& Days() const
  { return days_; }

  // Takes over the battle statistics' file: its days the book does not have, which know only the battles by kind and
  // the ships lost, and the ids of the battles it counted.
  void Import(const toml::table& root)
  {
    const auto store = battle_stats::Store::FromToml(root);
    for (const auto& [index, totals] : store.Days()) {
      if (days_.contains(index))
        continue;
      auto& day = days_[index];
      for (size_t i = 0; i < battle_stats::kKinds; ++i) {
        const auto& tally   = totals.kinds[i];
        day.counts.kinds[i] = {tally.battles, tally.wins, tally.losses};
        day.counts.total += day.counts.kinds[i];
      }
      day.lost = totals.lost;
    }
    if (const auto* ids = root["recent"].as_array())
      for (const auto& node : *ids)
        if (const auto id = node.value<int64_t>())
          Remember(*id);
  }

  toml::table ToToml() const
  {
    toml::table root;
    root.insert("version", 1);
    toml::array ids;
    for (const auto id : recent_)
      ids.push_back(id);
    root.insert("recent", std::move(ids));
    toml::table days;
    for (const auto& [index, day] : days_) {
      toml::table entry;
      entry.insert("seconds", day.seconds);
      entry.insert("chests", day.chests);
      entry.insert("rewarded", day.counts.rewarded);
      entry.insert("groups", TallyArray(day.counts.groups));
      entry.insert("kinds", TallyArray(day.counts.kinds));
      toml::array hours, reputation;
      for (size_t i = 0; i < 24; ++i) {
        hours.push_back(day.hours[i]);
        reputation.push_back(day.reputation[i]);
      }
      entry.insert("hours", std::move(hours));
      entry.insert("reputation", std::move(reputation));
      toml::table lost;
      for (const auto& [name, count] : day.lost)
        lost.insert(name, count);
      entry.insert("lost", std::move(lost));
      entry.insert("gained", AmountTable(day.gained));
      entry.insert("spent", AmountTable(day.spent));
      toml::table sources;
      for (size_t i = 0; i < kSources; ++i)
        if (!day.sources[i].empty())
          sources.insert(kSourceKeys[i], AmountTable(day.sources[i]));
      if (!sources.empty())
        entry.insert("sources", std::move(sources));
      toml::array sessions;
      for (const auto& [start, part] : day.sessions) {
        toml::table row;
        row.insert("session", start);
        row.insert("start", part.start);
        row.insert("end", part.end);
        row.insert("battles", part.battles);
        row.insert("losses", part.losses);
        row.insert("chests", part.chests);
        row.insert("reputation", part.reputation);
        sessions.push_back(std::move(row));
      }
      entry.insert("sessions", std::move(sessions));
      days.insert(battle_stats::DayKey(index), std::move(entry));
    }
    root.insert("days", std::move(days));
    return root;
  }

  // Whether `root` is a day book at all: ToToml always writes its days, also when there are none.
  static bool Readable(const toml::table& root)
  { return root["days"].is_table(); }

  // Reads what ToToml wrote; what does not fit is left out.
  static Book FromToml(const toml::table& root)
  {
    Book book;
    if (const auto* ids = root["recent"].as_array())
      for (const auto& node : *ids)
        if (const auto id = node.value<int64_t>())
          book.Remember(*id);
    if (const auto* days = root["days"].as_table())
      for (const auto& [key, node] : *days) {
        const auto index = battle_stats::DayFromKey(key.str());
        if (!index || !node.is_table())
          continue;
        const toml::node_view<const toml::node> entry(node);
        auto&                                   day = book.days_[*index];
        day.seconds                                 = entry["seconds"].value_or(int64_t{0});
        day.chests                                  = entry["chests"].value_or(0);
        day.counts.rewarded                         = entry["rewarded"].value_or(0);
        ReadTallies(entry["groups"], day.counts.groups);
        ReadTallies(entry["kinds"], day.counts.kinds);
        for (const auto& tally : day.counts.kinds)
          day.counts.total += tally;
        const auto* hours      = entry["hours"].as_array();
        const auto* reputation = entry["reputation"].as_array();
        for (size_t i = 0; i < 24; ++i) {
          if (hours && i < hours->size())
            day.hours[i] = hours->get(i)->value_or(0);
          if (reputation && i < reputation->size())
            day.reputation[i] = reputation->get(i)->value_or(int64_t{0});
        }
        if (const auto* lost = entry["lost"].as_table())
          for (const auto& [name, count] : *lost)
            if (const auto value = count.value<int32_t>(); value && *value > 0)
              day.lost[std::string(name.str())] = *value;
        ReadAmounts(entry["gained"], day.gained);
        ReadAmounts(entry["spent"], day.spent);
        for (size_t i = 0; i < kSources; ++i)
          ReadAmounts(entry["sources"][kSourceKeys[i]], day.sources[i]);
        if (const auto* sessions = entry["sessions"].as_array())
          for (const auto& row_node : *sessions) {
            const auto* row = row_node.as_table();
            if (!row)
              continue;
            const toml::node_view<const toml::node> row_view(row_node);
            const auto start = row_view["session"].value_or(int64_t{0});
            if (start == 0)
              continue;
            auto& part      = day.sessions[start];
            part.start      = row_view["start"].value_or(int64_t{0});
            part.end        = row_view["end"].value_or(int64_t{0});
            part.battles    = row_view["battles"].value_or(0);
            part.losses     = row_view["losses"].value_or(0);
            part.chests     = row_view["chests"].value_or(0);
            part.reputation = row_view["reputation"].value_or(int64_t{0});
          }
      }
    return book;
  }

private:
  bool Remember(int64_t id)
  {
    if (!seen_.insert(id).second)
      return false;
    recent_.push_back(id);
    while (recent_.size() > kRemembered) {
      seen_.erase(recent_.front());
      recent_.pop_front();
    }
    return true;
  }

  // The day's part of the session, begun at `local` when it is new.
  static SessionPart& Part(Day& day, int64_t session, int64_t local)
  {
    auto& part = day.sessions[session];
    if (part.start == 0 || local < part.start)
      part.start = local;
    part.end = std::max(part.end, local);
    return part;
  }

  std::map<int64_t, Day>      days_;
  std::deque<int64_t>         recent_;
  std::unordered_set<int64_t> seen_;
};

// --- Event pictures kept over a restart ---

// Which picture file each running event uses and until when (Unix seconds); events with the same picture share the
// file. The file names are the game's own (40 hex digits, ".png"), so a changed list cannot point anywhere else.
class PictureIndex
{
public:
  static constexpr int64_t kMaxSeconds = 14 * 86400;

  struct Entry {
    std::string picture;
    int64_t     until = 0;
  };

  static bool ValidName(std::string_view name)
  {
    return name.size() == 44 && name.ends_with(".png")
           && std::ranges::all_of(name.substr(0, 40), [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
              });
  }

  // False when the name is no picture file or nothing changed.
  bool Set(int64_t event, std::string_view picture, int64_t until, int64_t now)
  {
    if (!ValidName(picture))
      return false;
    const Entry entry{std::string(picture), std::min(until, now + kMaxSeconds)};
    auto&       kept = entries_[event];
    if (kept.picture == entry.picture && kept.until == entry.until)
      return false;
    kept = entry;
    return true;
  }

  // Drops the events that ended; true when one went.
  bool Expire(int64_t now)
  { return std::erase_if(entries_, [&](const auto& entry) { return entry.second.until <= now; }) > 0; }

  const Entry* Of(int64_t event) const
  {
    const auto found = entries_.find(event);
    return found != entries_.end() ? &found->second : nullptr;
  }

  // The picture files still in use.
  std::unordered_set<std::string> Pictures() const
  {
    std::unordered_set<std::string> pictures;
    for (const auto& [event, entry] : entries_)
      pictures.insert(entry.picture);
    return pictures;
  }

  const std::map<int64_t, Entry>& Entries() const
  { return entries_; }

  toml::table ToToml() const
  {
    toml::table events;
    for (const auto& [event, entry] : entries_)
      events.insert(std::to_string(event), toml::table{{"picture", entry.picture}, {"until", entry.until}});
    return toml::table{{"version", 1}, {"events", std::move(events)}};
  }

  // Reads what ToToml wrote; entries with a bad id or file name are left out.
  static PictureIndex FromToml(const toml::table& root)
  {
    PictureIndex index;
    if (const auto* events = root["events"].as_table())
      for (const auto& [key, node] : *events) {
        int64_t    event = 0;
        const auto text  = key.str();
        const auto end   = text.data() + text.size();
        const auto read  = std::from_chars(text.data(), end, event);
        const auto* entry = node.as_table();
        if (read.ec != std::errc() || read.ptr != end || !entry)
          continue;
        const auto picture = (*entry)["picture"].value_or(std::string());
        if (ValidName(picture))
          index.entries_[event] = {picture, (*entry)["until"].value_or(int64_t{0})};
      }
    return index;
  }

private:
  std::map<int64_t, Entry> entries_;
};
} // namespace session_stats
