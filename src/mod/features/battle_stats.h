#pragma once

// The battle statistics' logic, without touching the game so it can be tested: which kind of battle a battle report
// header is, which game day and week it belongs to, and the daily totals of the earlier battle statistics' file,
// which the statistics' day book (session_stats.h) takes over once. German text, for the NGO build.

#include <toml++/toml.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace battle_stats
{
// What a battle was fought against. Station battles do not count towards the wins and losses on top.
enum class Kind : int32_t {
  kHostile = 0,
  kPlayer,
  kArmada,
  kRaid,
  kStation,
};
inline constexpr size_t kKinds = 5;
inline constexpr std::array<std::string_view, kKinds> kKindKeys{"hostile", "player", "armada", "raid", "station"};

// The game's BattleType values the kinds need.
inline constexpr int32_t kBattleTypeBase = 1;

// The kind of a battle from its header's flags: the own station first, then a station attacked, armadas, players,
// and everything else is a hostile.
inline Kind KindOf(int32_t battle_type, bool player_starbase, bool enemy_starbase, bool armada, bool pvp)
{
  if (player_starbase)
    return Kind::kStation;
  if (enemy_starbase || battle_type == kBattleTypeBase)
    return Kind::kRaid;
  if (armada)
    return Kind::kArmada;
  if (pvp)
    return Kind::kPlayer;
  return Kind::kHostile;
}

// One battle as the statistics count it.
struct Battle {
  int64_t id    = 0;
  // Local seconds: the battle's start as a local date and time, counted like Unix seconds.
  int64_t local = 0;
  Kind    kind  = Kind::kHostile;
  bool    won   = false;
  // The own ships destroyed in it, by name.
  std::vector<std::string> lost;
};

struct Tally {
  int32_t battles = 0;
  int32_t wins    = 0;
  int32_t losses  = 0;

  Tally& operator+=(const Tally& other)
  {
    battles += other.battles;
    wins += other.wins;
    losses += other.losses;
    return *this;
  }
};

// The totals of one game day, or of several summed up.
struct Totals {
  std::array<Tally, kKinds>      kinds{};
  std::map<std::string, int32_t> lost;

  Tally& operator[](Kind kind)
  { return kinds[static_cast<size_t>(kind)]; }
  const Tally& operator[](Kind kind) const
  { return kinds[static_cast<size_t>(kind)]; }

  // Hostiles, players and armadas: the counts on top.
  Tally Fights() const
  {
    Tally sum = (*this)[Kind::kHostile];
    sum += (*this)[Kind::kPlayer];
    sum += (*this)[Kind::kArmada];
    return sum;
  }

  Totals& operator+=(const Totals& other)
  {
    for (size_t i = 0; i < kKinds; ++i)
      kinds[i] += other.kinds[i];
    for (const auto& [name, count] : other.lost)
      lost[name] += count;
    return *this;
  }
};

// --- Days ---

// Days since 1970-01-01 for a date, and back (Howard Hinnant's civil calendar algorithms).
inline int64_t DaysFromCivil(int64_t year, int32_t month, int32_t day)
{
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const auto    yoe = static_cast<int32_t>(year - era * 400);
  const int32_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

struct Date {
  int64_t year  = 1970;
  int32_t month = 1;
  int32_t day   = 1;
};

inline Date CivilFromDays(int64_t days)
{
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const auto    doe = static_cast<int32_t>(days - era * 146097);
  const int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int32_t mp  = (5 * doy + 2) / 153;
  const int32_t day = doy - (153 * mp + 2) / 5 + 1;
  const int32_t mon = mp < 10 ? mp + 3 : mp - 9;
  return {yoe + era * 400 + (mon <= 2), mon, day};
}

// "2026-12-02", the key of a game day in the file.
inline std::string DayKey(int64_t day)
{
  const auto date = CivilFromDays(day);
  return std::format("{:04}-{:02}-{:02}", date.year, date.month, date.day);
}

inline std::optional<int64_t> DayFromKey(std::string_view key)
{
  int32_t year = 0, month = 0, day = 0;
  if (key.size() != 10 || key[4] != '-' || key[7] != '-')
    return std::nullopt;
  for (size_t i : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u})
    if (key[i] < '0' || key[i] > '9')
      return std::nullopt;
  year  = (key[0] - '0') * 1000 + (key[1] - '0') * 100 + (key[2] - '0') * 10 + (key[3] - '0');
  month = (key[5] - '0') * 10 + (key[6] - '0');
  day   = (key[8] - '0') * 10 + (key[9] - '0');
  if (month < 1 || month > 12 || day < 1 || day > 31)
    return std::nullopt;
  return DaysFromCivil(year, month, day);
}

inline int64_t FloorDiv(int64_t value, int64_t by)
{ return value / by - (value % by != 0 && (value < 0) != (by < 0)); }

// The game day of a local time: it starts at `reset_hour` local time, so 04:59 still counts to the day before.
inline int64_t GameDay(int64_t local_seconds, int32_t reset_hour)
{ return FloorDiv(local_seconds - int64_t{reset_hour} * 3600, 86400); }

// The Monday that starts the game week of `day`. 1970-01-01 was a Thursday.
inline int64_t WeekStart(int64_t day)
{ return day - ((day + 3) % 7 + 7) % 7; }

// --- The store ---

// The daily totals and the ids of the last battles counted, so a battle the game lists again is not counted twice.
class Store
{
public:
  static constexpr size_t  kRemembered = 2000;
  static constexpr int64_t kKeptDays   = 14;

  // Counts a battle on `day`; false when it was counted before.
  bool Add(const Battle& battle, int64_t day)
  {
    if (!seen_.insert(battle.id).second)
      return false;
    recent_.push_back(battle.id);
    while (recent_.size() > kRemembered) {
      seen_.erase(recent_.front());
      recent_.pop_front();
    }
    auto& totals = days_[day];
    auto& tally  = totals[battle.kind];
    ++tally.battles;
    ++(battle.won ? tally.wins : tally.losses);
    for (const auto& name : battle.lost)
      ++totals.lost[name.empty() ? std::string("Unbekanntes Schiff") : name];
    return true;
  }

  bool Seen(int64_t id) const
  { return seen_.contains(id); }

  // Drops the days before the last kKeptDays up to `today`.
  void Prune(int64_t today)
  { std::erase_if(days_, [&](const auto& entry) { return entry.first <= today - kKeptDays; }); }

  // The totals of the days from `first` to `last`, both included.
  Totals Sum(int64_t first, int64_t last) const
  {
    Totals sum;
    for (auto it = days_.lower_bound(first); it != days_.end() && it->first <= last; ++it)
      sum += it->second;
    return sum;
  }

  const std::map<int64_t, Totals>& Days() const
  { return days_; }

  toml::table ToToml() const
  {
    toml::table root;
    root.insert("version", 1);
    toml::array ids;
    for (const auto id : recent_)
      ids.push_back(id);
    root.insert("recent", std::move(ids));
    toml::table days;
    for (const auto& [day, totals] : days_) {
      toml::table entry;
      for (size_t i = 0; i < kKinds; ++i) {
        const auto& tally = totals.kinds[i];
        entry.insert(kKindKeys[i], toml::array{tally.battles, tally.wins, tally.losses});
      }
      toml::table lost;
      for (const auto& [name, count] : totals.lost)
        lost.insert(name, count);
      entry.insert("lost", std::move(lost));
      days.insert(DayKey(day), std::move(entry));
    }
    root.insert("days", std::move(days));
    return root;
  }

  // Reads what ToToml wrote; what does not fit is left out.
  static Store FromToml(const toml::table& root)
  {
    Store store;
    if (const auto* ids = root["recent"].as_array())
      for (const auto& node : *ids)
        if (const auto id = node.value<int64_t>(); id && store.seen_.insert(*id).second)
          store.recent_.push_back(*id);
    while (store.recent_.size() > kRemembered) {
      store.seen_.erase(store.recent_.front());
      store.recent_.pop_front();
    }
    if (const auto* days = root["days"].as_table())
      for (const auto& [key, node] : *days) {
        const auto  day   = DayFromKey(key.str());
        const auto* entry = node.as_table();
        if (!day || !entry)
          continue;
        auto& totals = store.days_[*day];
        for (size_t i = 0; i < kKinds; ++i)
          if (const auto* values = (*entry)[kKindKeys[i]].as_array(); values && values->size() == 3) {
            totals.kinds[i].battles = values->get(0)->value_or(0);
            totals.kinds[i].wins    = values->get(1)->value_or(0);
            totals.kinds[i].losses  = values->get(2)->value_or(0);
          }
        if (const auto* lost = (*entry)["lost"].as_table())
          for (const auto& [name, count] : *lost)
            if (const auto value = count.value<int32_t>(); value && *value > 0)
              totals.lost[std::string(name.str())] = *value;
      }
    return store;
  }

private:
  std::map<int64_t, Totals>   days_;
  std::deque<int64_t>         recent_;
  std::unordered_set<int64_t> seen_;
};

// --- Text ---

// "1.240": the game's German thousands separator.
inline std::string Number(int64_t value)
{
  auto       digits = std::to_string(value < 0 ? -value : value);
  std::string text;
  for (size_t i = 0; i < digits.size(); ++i) {
    if (i > 0 && (digits.size() - i) % 3 == 0)
      text += '.';
    text += digits[i];
  }
  return value < 0 ? "-" + text : text;
}

// One log line: "1.240 Kämpfe (1.231 Siege, 9 Niederlagen); Feinde 1.198/3, ...".
inline std::string Summary(const Totals& totals)
{
  const auto fights = totals.Fights();
  auto       line   = std::format("{} Kämpfe ({} Siege, {} Niederlagen)", Number(fights.battles), Number(fights.wins),
                                  Number(fights.losses));
  constexpr std::array<std::string_view, kKinds> names{"Feinde", "Spieler", "Armadas", "Raids", "Station"};
  for (size_t i = 0; i < kKinds; ++i)
    line += std::format("; {} {} ({} verloren)", names[i], Number(totals.kinds[i].battles),
                        Number(totals.kinds[i].losses));
  int32_t lost = 0;
  for (const auto& [name, count] : totals.lost)
    lost += count;
  return line + std::format("; eigene Verluste {}", Number(lost));
}
} // namespace battle_stats
