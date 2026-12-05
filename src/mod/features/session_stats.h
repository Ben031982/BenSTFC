#pragma once

// The session statistics' logic (Sitzungsstatistik), without touching the game so it can be tested: the enemy group
// of a battle from the enemy hull's internal name, the resources gained and spent since the session's first full
// resource list, German names for the resources, the events' tags and the change of rank and points since first
// seen, and the German number and time texts. Only the current session; nothing is kept in a file.

#include "features/battle_stats.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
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
};
inline constexpr size_t kGroups = 9;
inline constexpr std::array<std::string_view, kGroups> kGroupNames{
    "Spiegeluniversum", "Polaron-Prototypen", "Gruppierungsfeinde", "Augmente (Khan)",          "Borg",
    "Schwarm",          "Sonstige Feinde",    "Spieler (PvP)",      "Armadas & Stationen",
};
// The letters on a group's generic symbol.
inline constexpr std::array<std::string_view, kGroups> kGroupMarks{
    "SU", "PP", "GF", "AK", "BO", "SW", "F", "PvP", "AR",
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

// Players, and armadas, raids and the own station, by the battle's kind; hostiles by their hull.
inline Group GroupOf(battle_stats::Kind kind, std::string_view hull)
{
  switch (kind) {
  case battle_stats::Kind::kHostile:
    return HostileGroup(hull).value_or(Group::kHostile);
  case battle_stats::Kind::kPlayer:
    return Group::kPlayer;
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
    groups_[static_cast<size_t>(group)].Add(won);
    kinds_[static_cast<size_t>(kind)].Add(won);
    total_.Add(won);
    rewarded_ += reward;
    ++buckets_[(started - start_) / kBucketSeconds];
    return true;
  }

  int64_t Start() const
  { return start_; }
  bool Seen(int64_t id) const
  { return seen_.contains(id); }
  const Tally& operator[](Group group) const
  { return groups_[static_cast<size_t>(group)]; }
  const Tally& operator[](battle_stats::Kind kind) const
  { return kinds_[static_cast<size_t>(kind)]; }
  const Tally& Total() const
  { return total_; }
  int32_t Rewarded() const
  { return rewarded_; }
  // Battles per 5 minutes, by the bucket's index since the start.
  const std::map<int64_t, int32_t>& Buckets() const
  { return buckets_; }

private:
  int64_t                                   start_ = 0;
  std::unordered_set<int64_t>               seen_;
  std::array<Tally, kGroups>                groups_{};
  std::array<Tally, battle_stats::kKinds>   kinds_{};
  Tally                                     total_;
  int32_t                                   rewarded_ = 0;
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
  void Update(const std::vector<std::pair<int64_t, int64_t>>& amounts)
  {
    const bool first = lists_ == 0;
    ++lists_;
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
      if (amount > last)
        gained_[id] += amount - last;
      else if (amount < last)
        spent_[id] += last - amount;
    }
  }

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

  int32_t                              lists_ = 0;
  std::unordered_map<int64_t, int64_t> start_;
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
  for (const auto& [internal, german] : basics)
    if (parts[0] == internal)
      return own(std::string(german) + (raw ? " (roh)" : ""));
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
    return own(std::string(plain));
  std::string text(rest);
  std::ranges::replace(text, '_', ' ');
  return own(text);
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
} // namespace session_stats
