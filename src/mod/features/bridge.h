#pragma once

// [ngo] bridge: "Die Brücke", a page beside the game for the browser: the ships, every running job, what ends when, and
// the events. The logic without the game, so it can be tested: what each row says, and the data file the page
// (assets/bridge.html) loads every few seconds. bridge.cc reads the game and writes the files. German text.

#include "features/briefing.h"
#include "features/daily_reminders.h"
#include "features/defense_schedule.h"
#include "features/fleet_bar.h"

#include <toml++/toml.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bridge
{
// How soon the end of the peace shield is an alert.
inline constexpr int64_t kShieldAlert = 30 * 60;
// How many of the alliance's coming defenses the page names.
inline constexpr size_t kDefenses = 3;
// How far apart the ends of an event may lie for the player and the alliance and still be the same event.
inline constexpr std::time_t kSameEnd = 5 * 60;

// The color of a row, by the page's class name.
enum class Tone : uint8_t {
  kGood,
  kWarn,
  kFlight,
  kBad,
  kCalm,
};

inline std::string_view ToneName(Tone tone)
{
  switch (tone) {
  case Tone::kGood:
    return "gut";
  case Tone::kWarn:
    return "warn";
  case Tone::kFlight:
    return "flug";
  case Tone::kBad:
    return "rot";
  case Tone::kCalm:
    break;
  }
  return "ruhe";
}

struct Ship {
  // Its number in the fleet bar, 1 to 8.
  int32_t     key = 0;
  std::string name;
  std::string status;
  Tone        tone = Tone::kCalm;
  // What to know about it instead of a bar.
  std::string note;
  // Its cargo hold in percent, shown as a bar.
  std::optional<int32_t> cargo;
  // When its repair, warp or mining ends; 0 when the game has no timer for it.
  std::time_t end = 0;
  // Ready for something to do.
  bool free = false;

  bool operator==(const Ship&) const = default;
};

// What a job works on. Its text on the page is JobKindText.
enum class JobKind : uint8_t {
  kResearch,
  kBuilding,
  kShip,
  kTierUp,
  kAwayTeam,
  kScrap,
  kStationRepair,
  kRefinement,
};

struct Job {
  JobKind     kind = JobKind::kResearch;
  std::string name;
  std::time_t start = 0;
  std::time_t end   = 0;
};

struct Deadline {
  std::string name;
  std::time_t end = 0;

  bool operator==(const Deadline&) const = default;
};

struct Event {
  std::string name;
  // The place of the player, the alliance and the server, by briefing::Event::Side; 0 for none.
  std::array<int64_t, 3> ranks{};
  std::time_t            end = 0;

  bool operator==(const Event&) const = default;
};

struct Alert {
  std::string who;
  std::string what;
  // A time to count down to behind the text; 0 for none.
  std::time_t end = 0;
  // Already lost, not only about to be.
  bool bad = false;

  bool operator==(const Alert&) const = default;
};

// Something that happened while the game ran, for "Zuletzt passiert".
struct Happening {
  std::time_t time = 0;
  std::string tag;
  std::string name;
  Tone        tone = Tone::kCalm;

  bool operator==(const Happening&) const = default;
};

// The game day so far; -1 for what is not known.
struct Today {
  int64_t     battles = -1;
  int64_t     wins    = 0;
  int64_t     losses  = 0;
  // The net reputation as text, "+12,4 Mio".
  std::string reputation;
  // The daily goals' points, and those of the last chest; 0 until the game has shown the daily goals.
  int64_t     points = -1;
  int64_t     most   = 0;
};

struct Data {
  std::time_t now = 0;
  // Whether the page is kept up to date.
  bool on = true;
  // Whether the game has answered for events, chests and buffs yet.
  bool                  ready = false;
  std::vector<Ship>     ships;
  std::vector<Job>      jobs;
  std::vector<Deadline> deadlines;
  std::vector<Event>    events;
  std::vector<Alert>    alerts;
  size_t                free_chests = 0;
  // -1 when the game only says that some wait.
  int32_t daily_chests = 0;
  // The newest first.
  std::vector<Happening> happened;
  Today                  today;
};

inline std::string_view JobKindText(JobKind kind)
{
  switch (kind) {
  case JobKind::kResearch:
    return "Forschung";
  case JobKind::kBuilding:
    return "Bau";
  case JobKind::kShip:
    return "Schiff";
  case JobKind::kTierUp:
    return "Aufstieg";
  case JobKind::kAwayTeam:
    return "Einsatz";
  case JobKind::kScrap:
    return "Schrott";
  case JobKind::kStationRepair:
    return "Reparatur";
  case JobKind::kRefinement:
    break;
  }
  return "Raffinerie";
}

// What a job is called while the game has no name for what it works on.
inline std::string_view JobFallback(JobKind kind)
{
  switch (kind) {
  case JobKind::kResearch:
    return "Forschung läuft";
  case JobKind::kBuilding:
    return "Gebäude im Ausbau";
  case JobKind::kShip:
    return "Schiff im Bau";
  case JobKind::kTierUp:
    return "Schiff steigt auf";
  case JobKind::kAwayTeam:
    return "Außeneinsatz";
  case JobKind::kScrap:
    return "Schiff wird verschrottet";
  case JobKind::kStationRepair:
    return "Station";
  case JobKind::kRefinement:
    break;
  }
  return "Raffinerie";
}

// When a job ends that started at `start` and was sped up by `reduction` seconds.
inline std::time_t JobEnd(std::time_t start, int64_t duration, int64_t reduction)
{ return start + static_cast<std::time_t>(std::max<int64_t>(0, duration - reduction)); }

// The jobs that still run, the next to end first.
inline std::vector<Job> Running(std::vector<Job> jobs, std::time_t now)
{
  std::erase_if(jobs, [&](const Job& job) { return job.end <= now; });
  std::ranges::stable_sort(jobs, {}, &Job::end);
  return jobs;
}

// The page's row for a ship. `full`: its cargo hold is, which its status does not tell once it stopped mining.
inline Ship MakeShip(const fleet_bar::Row& row, bool full, std::time_t now)
{
  using fleet_bar::Status;
  Ship ship{.key = row.key, .name = row.name, .status = std::string(fleet_bar::StatusText(row.status))};
  if (row.remaining)
    ship.end = now + static_cast<std::time_t>(*row.remaining);
  if (full) {
    ship.status = "Frachtraum voll";
    ship.tone   = Tone::kWarn;
    ship.cargo  = 100;
    ship.end    = 0;
    return ship;
  }
  switch (row.status) {
  case Status::kMining:
    ship.cargo = row.cargo_percent;
    ship.tone  = row.protection == fleet_bar::Protection::kOver   ? Tone::kBad
                 : row.protection == fleet_bar::Protection::kNear ? Tone::kWarn
                                                                  : Tone::kGood;
    break;
  case Status::kIdle:
    ship.tone = Tone::kWarn;
    ship.note = "wartet auf dich";
    ship.free = true;
    break;
  case Status::kDocked:
    ship.note = "ohne Aufgabe";
    ship.free = true;
    break;
  case Status::kDestroyed:
    ship.tone = Tone::kBad;
    ship.note = "Reparatur nötig";
    break;
  case Status::kBattling:
    ship.tone = Tone::kBad;
    break;
  case Status::kRepairing:
  case Status::kTieringUp:
    ship.tone = Tone::kWarn;
    break;
  case Status::kWarpCharging:
  case Status::kWarping:
  case Status::kImpulsing:
  case Status::kCapturing:
  case Status::kAutoHunting:
  case Status::kOutposting:
    ship.tone = Tone::kFlight;
    break;
  case Status::kUnknown:
    break;
  }
  return ship;
}

// What needs the player now: lost ships, then a shield about to end, full holds, and cargo no longer protected.
// `shield_end` is 0 without a peace shield.
inline std::vector<Alert> Alerts(const std::vector<Ship>& ships, std::time_t shield_end, std::time_t now)
{
  std::vector<Alert> alerts;
  for (const auto& ship : ships)
    if (ship.tone == Tone::kBad && ship.note == "Reparatur nötig")
      alerts.push_back({.who = ship.name, .what = "zerstört", .bad = true});
  if (shield_end > now && shield_end - now <= kShieldAlert)
    alerts.push_back({"Friedensschild", "endet in", shield_end});
  for (const auto& ship : ships)
    if (ship.tone == Tone::kWarn && ship.cargo == 100)
      alerts.push_back({ship.name, "Frachtraum voll"});
  for (const auto& ship : ships)
    if (ship.tone == Tone::kBad && ship.cargo)
      alerts.push_back({ship.name, "Fracht nicht mehr geschützt"});
  return alerts;
}

// What ends, the next first: the peace shield, the buffs, the coming defenses, and the daily chests while one waits.
inline std::vector<Deadline> Deadlines(std::time_t shield_end, const std::vector<daily_reminders::Buff>& buffs,
                                       const std::vector<LoaderDefense>& defenses, const briefing::Chests& chests,
                                       std::time_t now)
{
  std::vector<Deadline> deadlines;
  if (shield_end > now)
    deadlines.push_back({"Friedensschild", shield_end});
  for (const auto& buff : buffs)
    if (buff.end > now)
      deadlines.push_back({"Buff „" + buff.name + "“", buff.end});
  size_t named = 0;
  for (const auto& [start, defense] : defense_schedule::Upcoming(defenses, now)) {
    if (++named > kDefenses)
      break;
    const auto name = defense_schedule::DefenseName(*defense);
    if (start > now)
      deadlines.push_back({"Gebiet " + name, start});
    else
      deadlines.push_back({"Gebiet " + name + " läuft, noch", start + defense_schedule::kDefenseRunningSeconds});
  }
  if (chests.waiting != 0 && chests.reset > now)
    deadlines.push_back({"Tagestruhen abholen", chests.reset});
  std::ranges::stable_sort(deadlines, {}, &Deadline::end);
  return deadlines;
}

// The running events, the next to end first. One that runs for the player and for the alliance is one row with both
// places.
inline std::vector<Event> Events(const std::vector<briefing::Event>& events, std::time_t now)
{
  std::vector<Event> shown;
  for (const auto& event : events)
    if (event.left > 0) {
      const auto side = static_cast<size_t>(event.side);
      const auto end  = now + static_cast<std::time_t>(event.left);
      auto       row  = std::ranges::find_if(shown, [&](const Event& other) {
        return other.name == event.title && other.ranks[side] == 0 && std::abs(other.end - end) <= kSameEnd;
      });
      if (row == shown.end())
        row = shown.insert(row, {.name = event.title, .end = end});
      row->ranks[side] = event.rank;
    }
  std::ranges::stable_sort(shown, {}, &Event::end);
  return shown;
}

// --- What happened ---

// What the game held at one moment, to compare with the next.
struct Look {
  struct ShipSeen {
    fleet_bar::Row row;
    bool           full = false;
  };
  std::vector<ShipSeen> ships;
  std::vector<Job>      jobs;
  std::time_t           shield_end = 0;
  // Whether the chests are known yet.
  bool    ready        = false;
  int32_t daily_chests = 0;
  size_t  free_chests  = 0;
};

// How early the player may finish a job for free: one that is gone with more left was cancelled or sped up by hand.
inline constexpr std::time_t kFinishedEarly = 15 * 60;
// The same thing again within this time replaces the one before.
inline constexpr std::time_t kSameHappening = 10 * 60;
// How long and how many of them are kept.
inline constexpr std::time_t kHappenedFor  = 24 * 60 * 60;
inline constexpr size_t      kMostHappened = 8;

// "Forschung Warpspulen 5", or what kind of job it was when the game has no name for it.
inline std::string FinishedName(const Job& job)
{
  if (job.kind == JobKind::kAwayTeam || job.kind == JobKind::kRefinement)
    return std::string(JobFallback(job.kind));
  const auto kind = std::string(JobKindText(job.kind));
  return job.name.empty() || job.name == JobFallback(job.kind) ? kind : kind + " " + job.name;
}

// What happened from one look to the next.
inline std::vector<Happening> Happened(const Look& before, const Look& after, std::time_t now)
{
  std::vector<Happening> happened;
  const auto             add = [&](std::string tag, std::string name, Tone tone)
  { happened.push_back({now, std::move(tag), std::move(name), tone}); };
  for (const auto& job : before.jobs) {
    // Not by its name: the game may name it only later.
    const bool there = std::ranges::any_of(
        after.jobs, [&](const Job& other) { return other.kind == job.kind && other.start == job.start; });
    if (!there && job.end - now <= kFinishedEarly)
      add("Fertig", FinishedName(job), Tone::kGood);
  }
  for (const auto& ship : after.ships) {
    const auto was = std::ranges::find_if(before.ships, [&](const Look::ShipSeen& other) {
      return other.row.fleet_id == ship.row.fleet_id && other.row.key == ship.row.key && other.row.name == ship.row.name;
    });
    if (was == before.ships.end())
      continue;
    if (ship.full && !was->full) {
      add("Voll", ship.row.name, Tone::kWarn);
      continue;
    }
    const auto change = fleet_bar::Change(was->row, ship.row);
    if (change == fleet_bar::Event::kRepaired)
      add("Repariert", ship.row.name, Tone::kGood);
    else if (change == fleet_bar::Event::kDestroyed)
      add("Zerstört", ship.row.name, Tone::kBad);
    else if (change == fleet_bar::Event::kProtectedExceeded)
      add("Fracht offen", ship.row.name, Tone::kBad);
    // A ship called back or attacked did not finish.
    else if (change == fleet_bar::Event::kMiningDone && ship.row.status == fleet_bar::Status::kIdle && !was->full)
      add("Abgebaut", ship.row.name, Tone::kGood);
  }
  if (before.shield_end > 0 && before.shield_end <= now && after.shield_end == 0)
    add("Abgelaufen", "Friedensschild", Tone::kBad);
  if (before.ready && after.ready) {
    // -1 is an unknown number of chests, but at least one.
    if (before.daily_chests == 0 ? after.daily_chests != 0
                                 : before.daily_chests > 0 && after.daily_chests > before.daily_chests)
      add("Truhe", "Tagestruhe bereit", Tone::kWarn);
    if (after.free_chests > before.free_chests)
      add("Truhe", "Gratis-Truhe bereit", Tone::kWarn);
  }
  return happened;
}

// Puts what is new in front of what is kept, and drops what is old.
inline void Keep(std::vector<Happening>& kept, const std::vector<Happening>& fresh, std::time_t now)
{
  for (const auto& one : fresh) {
    std::erase_if(kept, [&](const Happening& other) {
      return other.tag == one.tag && other.name == one.name && one.time - other.time <= kSameHappening;
    });
    kept.insert(kept.begin(), one);
  }
  std::erase_if(kept, [&](const Happening& one) { return now - one.time > kHappenedFor || one.time > now; });
  if (kept.size() > kMostHappened)
    kept.resize(kMostHappened);
}

// The file that keeps them over a restart. `account` tells whose they are: the fleet id of one of the ships.
inline toml::table ToToml(const std::vector<Happening>& kept, int64_t account)
{
  toml::array list;
  for (const auto& one : kept)
    list.push_back(toml::table{{"time", static_cast<int64_t>(one.time)}, {"tag", one.tag}, {"name", one.name},
                               {"tone", ToneName(one.tone)}});
  return toml::table{{"account", account}, {"happened", std::move(list)}};
}

// Nothing when they are another account's: when none of its `fleets` is the one in the file.
inline std::vector<Happening> FromToml(const toml::table& root, const std::vector<int64_t>& fleets, std::time_t now)
{
  std::vector<Happening> kept;
  const auto*            list = root["happened"].as_array();
  if (!list || !std::ranges::contains(fleets, root["account"].value_or(int64_t{0})))
    return kept;
  for (const auto& node : *list) {
    const auto* row = node.as_table();
    if (!row)
      continue;
    Happening  one{.time = static_cast<std::time_t>((*row)["time"].value_or(int64_t{0})),
                   .tag  = (*row)["tag"].value_or(std::string()),
                   .name = (*row)["name"].value_or(std::string())};
    const auto tone = (*row)["tone"].value_or(std::string());
    for (const auto known : {Tone::kGood, Tone::kWarn, Tone::kFlight, Tone::kBad})
      if (tone == ToneName(known))
        one.tone = known;
    if (!one.tag.empty() && !one.name.empty())
      kept.push_back(std::move(one));
  }
  Keep(kept, {}, now);
  return kept;
}

// --- The data file ---

// The game's text without what only the game can show: its markup, and the sorting mark some research names begin with
// ("7⇵ ").
inline std::string Plain(std::string_view text)
{
  std::string plain;
  while (!text.empty()) {
    const auto close = text.front() == '<' ? text.find('>') : std::string_view::npos;
    const auto inner = close == std::string_view::npos ? std::string_view() : text.substr(1, close - 1);
    if (!inner.empty() && !inner.contains('<') && inner.front() != ' ') {
      text.remove_prefix(close + 1);
      continue;
    }
    plain += text.front();
    text.remove_prefix(1);
  }
  constexpr std::string_view kMark  = "⇵";
  const auto                 digits = std::min(plain.find_first_not_of("0123456789"), plain.size());
  if (std::string_view(plain).substr(digits).starts_with(kMark))
    plain.erase(0, plain.find_first_not_of(' ', digits + kMark.size()));
  return plain;
}

// `text` as a JSON string. Control characters go out as escapes; UTF-8 stays as it is.
inline std::string Quoted(std::string_view text)
{
  constexpr std::string_view kHex = "0123456789abcdef";
  std::string                quoted = "\"";
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      quoted += '\\';
      quoted += c;
    } else if (byte < 0x20) {
      quoted += "\\u00";
      quoted += kHex[byte >> 4];
      quoted += kHex[byte & 15];
    } else {
      quoted += c;
    }
  }
  return quoted + "\"";
}

namespace detail
{
  template <typename Items, typename Write> std::string List(const Items& items, Write write)
  {
    std::string list = "[";
    for (const auto& item : items) {
      if (list.size() > 1)
        list += ",\n ";
      list += write(item);
    }
    return list + "]";
  }

  inline std::string Number(int64_t value)
  { return std::to_string(value); }
} // namespace detail

// The file the page loads as a script: a call of its function bruecke. Times are Unix seconds, 0 for none; the page
// counts down by itself. The field order in each list is the page's.
inline std::string Script(const Data& data)
{
  using detail::List;
  using detail::Number;
  std::string text = "bruecke({\"zeit\":" + Number(data.now) + ",\"an\":" + (data.on ? "true" : "false")
                     + ",\"bereit\":" + (data.ready ? "true" : "false");
  text += ",\n\"schiffe\":" + List(data.ships, [](const Ship& ship) {
    return "[" + Number(ship.key) + "," + Quoted(Plain(ship.name)) + "," + Quoted(ship.status) + ","
           + Quoted(ToneName(ship.tone)) + "," + Quoted(ship.note) + ","
           + (ship.cargo ? Number(*ship.cargo) : std::string("null")) + "," + Number(ship.end) + "]";
  });
  text += ",\n\"auftraege\":" + List(data.jobs, [](const Job& job) {
    return "[" + Quoted(JobKindText(job.kind)) + "," + Quoted(Plain(job.name)) + "," + Number(job.start) + ","
           + Number(job.end) + "]";
  });
  text += ",\n\"fristen\":" + List(data.deadlines, [](const Deadline& deadline) {
    return "[" + Quoted(Plain(deadline.name)) + "," + Number(deadline.end) + "]";
  });
  text += ",\n\"events\":" + List(data.events, [](const Event& event) {
    return "[" + Quoted(Plain(event.name)) + "," + Number(event.ranks[0]) + "," + Number(event.ranks[1]) + ","
           + Number(event.ranks[2]) + "," + Number(event.end) + "]";
  });
  text += ",\n\"alarme\":" + List(data.alerts, [](const Alert& alert) {
    return "[" + Quoted(Plain(alert.who)) + "," + Quoted(alert.what) + "," + Number(alert.end) + ","
           + (alert.bad ? "1" : "0") + "]";
  });
  text += ",\n\"zuletzt\":" + List(data.happened, [](const Happening& one) {
    return "[" + Number(one.time) + "," + Quoted(one.tag) + "," + Quoted(Plain(one.name)) + ","
           + Quoted(ToneName(one.tone)) + "]";
  });
  text += ",\n\"heute\":[" + Number(data.today.battles) + "," + Number(data.today.wins) + ","
          + Number(data.today.losses) + "," + Quoted(data.today.reputation) + "," + Number(data.today.points) + ","
          + Number(data.today.most) + "]";
  text += ",\n\"gratis\":" + Number(static_cast<int64_t>(data.free_chests)) + ",\"truhen\":"
          + Number(data.daily_chests) + ",\"frei\":" + Number(std::ranges::count(data.ships, true, &Ship::free));
  return text + "});\n";
}
} // namespace bridge

// fleet_bar.cc: the ships 1 to 8 as the fleet bar shows them; empty while the game has no fleet bar. Game thread only.
std::vector<fleet_bar::Row> BridgeShips();
// session_stats.cc: the game day's battles and reputation. daily_reminders.cc: the daily goals' points. Each leaves
// alone what it does not know.
void BridgeBattlesToday(bridge::Today& today);
void BridgePointsToday(bridge::Today& today, std::time_t now);
