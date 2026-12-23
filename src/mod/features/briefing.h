#pragma once

// [ngo] briefing: what the card "Lagebericht" says after the player was away: what happened meanwhile, what can be done
// now, and what ends soon. The logic without the game, so it can be tested; briefing.cc draws the card, and the
// features that read these things anyway hand them over (declared at the end). German text.

#include "features/daily_reminders.h"
#include "features/defense_schedule.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace briefing
{
// Away for less than this is no reason for a card, so a reload of the game brings none.
inline constexpr std::time_t kAway = 30 * 60;
// At most this many lines in each of the three parts.
inline constexpr size_t kLines = 3;
// How long before its end something is worth a line, and from when on it is urgent.
inline constexpr int64_t kShieldSoon = 2 * 3600;
inline constexpr int64_t kBuffSoon   = 3600;
inline constexpr int64_t kEventSoon  = 3 * 3600;
inline constexpr int64_t kUrgent     = 30 * 60;

// A battle the game lists: an attack on the own station, or one that destroyed an own ship.
struct Fight {
  std::time_t at      = 0;
  bool        station = false;
  // The own ships destroyed in it, by name.
  std::vector<std::string> lost;
};

enum class ShipState : uint8_t {
  kBusy,
  kDocked,
  kIdleInSpace,
  kCargoFull,
  kDestroyed,
};

struct Ship {
  // Its number in the fleet bar, 1 to 8.
  int32_t     key = 0;
  std::string name;
  ShipState   state = ShipState::kBusy;
};

struct Event {
  // Whose place `rank` is.
  enum class Side : uint8_t {
    kPlayer,
    kAlliance,
    kServer,
  };

  std::string title;
  int64_t     rank = 0;
  // Seconds.
  int64_t     left = 0;
  Side        side = Side::kPlayer;
};

// The daily chests: how many wait, -1 when the game only says that some do; and the daily reset.
struct Chests {
  int32_t     waiting = 0;
  std::time_t reset   = 0;
};

struct Data {
  // When the player was last here, 0 when not known, and when they came back.
  std::time_t        since = 0;
  std::time_t        back  = 0;
  std::vector<Fight> fights;
  std::vector<Ship>  ships;
  // Seconds left on the station's peace shield; 0 without one.
  int64_t                                  shield      = 0;
  size_t                                   free_chests = 0;
  Chests                                   chests;
  std::vector<daily_reminders::Buff>       buffs;
  std::vector<Event>                       events;
};

enum class Tone : uint8_t {
  kBad,
  kTodo,
  kSoon,
};

struct Line {
  Tone        tone = Tone::kTodo;
  std::string text;
  // At the line's right end, in red when `urgent`.
  std::string side;
  bool        urgent = false;
  // The ship a "Zeigen" button goes to, by its number in the fleet bar; 0 for none.
  int32_t     ship = 0;
  // Said when there is a card, but no reason for one: the game shows it all the time.
  bool        minor = false;

  bool operator==(const Line&) const = default;
};

struct Part {
  std::string       title;
  std::vector<Line> lines;

  bool operator==(const Part&) const = default;
};

// Whether the player has been away long enough at `now`; also when the mod never saw them before.
inline bool Returned(std::time_t since, std::time_t now)
{ return since == 0 || now - since >= kAway; }

// "7 Std. 40 Min.", "2 Tage 3 Std.".
inline std::string AwayText(std::time_t seconds)
{
  constexpr std::time_t kDay = 24 * 3600;
  if (seconds < kDay)
    return daily_reminders::Left(seconds);
  const auto days  = seconds / kDay;
  const auto hours = seconds % kDay / 3600;
  return std::to_string(days) + (days == 1 ? " Tag" : " Tage")
         + (hours > 0 ? " " + std::to_string(hours) + " Std." : std::string());
}

// The line under the title.
inline std::string Greeting(const Data& data)
{
  if (data.since == 0 || !Returned(data.since, data.back))
    return "Willkommen, Captain.";
  return "Willkommen zurück, Captain. Du warst " + AwayText(data.back - data.since) + " weg.";
}

// "Platz 1, 3 und 4".
inline std::string Places(const std::vector<int32_t>& keys)
{
  std::string text;
  for (size_t i = 0; i < keys.size(); ++i)
    text += (i == 0 ? "" : i + 1 == keys.size() ? " und " : ", ") + std::to_string(keys[i]);
  return "Platz " + text;
}

namespace detail
{
  // "04:12 Uhr", with the day in front when it is not `now`'s.
  inline std::string When(std::time_t at, std::time_t now)
  {
    const auto day = defense_schedule::Day(at);
    return (day == defense_schedule::Day(now) ? "" : day + " ") + defense_schedule::Clock(at);
  }

  // What happened from `data.since` to `data.back`.
  inline Part Meanwhile(const Data& data, std::time_t now)
  {
    Part part{"Während du weg warst", {}};
    if (data.since == 0)
      return part;
    int32_t                  attacks = 0;
    std::time_t              last    = 0;
    std::vector<std::string> lost;
    for (const auto& fight : data.fights) {
      if (fight.at < data.since || fight.at >= data.back)
        continue;
      if (fight.station) {
        ++attacks;
        last = std::max(last, fight.at);
      }
      for (const auto& name : fight.lost)
        if (!name.empty() && !std::ranges::contains(lost, name))
          lost.push_back(name);
    }
    if (attacks > 0)
      part.lines.push_back({Tone::kBad,
                            attacks == 1 ? std::string("Ein Angriff auf deine Station")
                                         : std::to_string(attacks) + " Angriffe auf deine Station",
                            (attacks == 1 ? "" : "zuletzt ") + When(last, now)});
    if (lost.size() > kLines - 1) {
      part.lines.push_back({Tone::kBad, std::to_string(lost.size()) + " Schiffe wurden zerstört", {}});
      return part;
    }
    for (const auto& name : lost) {
      Line line{Tone::kBad, name + " wurde zerstört", {}};
      if (const auto ship = std::ranges::find(data.ships, name, &Ship::name); ship != data.ships.end())
        line.ship = ship->key;
      part.lines.push_back(std::move(line));
    }
    return part;
  }

  // The most useful first, as only kLines of them stay.
  inline Part Now(const Data& data, std::time_t)
  {
    Part       part{"Das kannst du jetzt tun", {}};
    const auto ships = [&](ShipState state, const std::string& one, const std::string& many) {
      std::vector<int32_t> keys;
      const Ship*          first = nullptr;
      for (const auto& ship : data.ships)
        if (ship.state == state) {
          keys.push_back(ship.key);
          first = first ? first : &ship;
        }
      if (keys.size() == 1)
        part.lines.push_back({Tone::kTodo, first->name + one, {}, false, first->key});
      else if (!keys.empty())
        part.lines.push_back({Tone::kTodo, std::to_string(keys.size()) + many, Places(keys)});
    };
    ships(ShipState::kCargoFull, ": Frachtraum voll", " Schiffe mit vollem Frachtraum");
    ships(ShipState::kDestroyed, " braucht eine Reparatur", " Schiffe brauchen eine Reparatur");
    if (data.chests.waiting != 0)
      part.lines.push_back({Tone::kTodo,
                            data.chests.waiting < 0    ? std::string("Tagestruhen nicht abgeholt")
                            : data.chests.waiting == 1 ? std::string("Eine Tagestruhe nicht abgeholt")
                                                       : std::to_string(data.chests.waiting)
                                                             + " Tagestruhen nicht abgeholt",
                            "Reset " + defense_schedule::Clock(data.chests.reset)});
    if (data.free_chests > 0)
      part.lines.push_back({Tone::kTodo,
                            data.free_chests == 1 ? std::string("Eine Gratis-Truhe im Shop")
                                                  : std::to_string(data.free_chests) + " Gratis-Truhen im Shop",
                            {}});
    ships(ShipState::kIdleInSpace, " wartet im All", " Schiffe warten im All");
    const auto before = part.lines.size();
    ships(ShipState::kDocked, " ist ohne Aufgabe im Dock", " Schiffe ohne Aufgabe im Dock");
    if (part.lines.size() > before)
      part.lines.back().minor = true;
    return part;
  }

  inline Part Soon(const Data& data, std::time_t now)
  {
    std::vector<std::pair<int64_t, std::string>> ends;
    if (data.shield > 0 && data.shield <= kShieldSoon)
      ends.emplace_back(data.shield, "Friedensschild");
    for (const auto& buff : data.buffs)
      if (const auto left = static_cast<int64_t>(buff.end - now); left > 0 && left <= kBuffSoon)
        if (const auto text = "Buff „" + buff.name + "“"; !std::ranges::contains(ends, text, [](const auto& entry) {
              return entry.second;
            }))
          ends.emplace_back(left, text);
    for (const auto& event : data.events)
      if (event.left > 0 && event.left <= kEventSoon)
        ends.emplace_back(event.left, "Event „" + event.title + "“"
                                          + (event.rank > 0 ? ", Platz " + std::to_string(event.rank) : ""));
    std::ranges::stable_sort(ends, {}, [](const auto& entry) { return entry.first; });
    Part part{"Läuft bald ab", {}};
    for (const auto& [left, text] : ends)
      part.lines.push_back({Tone::kSoon, text, "noch " + daily_reminders::Left(left), left <= kUrgent});
    return part;
  }
} // namespace detail

// The card's parts, without the empty ones; nothing when there is nothing to say.
inline std::vector<Part> Parts(const Data& data, std::time_t now)
{
  std::vector<Part> parts{detail::Meanwhile(data, now), detail::Now(data, now), detail::Soon(data, now)};
  for (auto& part : parts)
    if (part.lines.size() > kLines)
      part.lines.resize(kLines);
  std::erase_if(parts, [](const Part& part) { return part.lines.empty(); });
  return parts;
}

// Whether `parts` are worth a card of their own.
inline bool Worth(const std::vector<Part>& parts)
{
  return std::ranges::any_of(parts, [](const Part& part) {
    return std::ranges::any_of(part.lines, [](const Line& line) { return !line.minor; });
  });
}
} // namespace briefing

// --- Where it comes from; game thread only. Each reads what the game holds anyway and asks the server for nothing. ---

// session_stats.cc: the battles in the game's list from `since` on that matter here, and the running events the
// player has a place in.
std::vector<briefing::Fight> BriefingFights(std::time_t since);
std::vector<briefing::Event> BriefingEvents();
// fleet_bar.cc
std::vector<briefing::Ship> BriefingShips();
// free_chests.cc: how many of the free chests that count can be collected.
size_t BriefingFreeChests();
// daily_reminders.cc
briefing::Chests                   BriefingChests(std::time_t now);
std::vector<daily_reminders::Buff> BriefingBuffs(std::time_t now);
// game_defenses.cc: seconds left on the peace shield; 0 without one or before the game has the station.
int64_t BriefingShield();
// Where the fleet bar's list ends at the right side of the view, from the edge; 0 while it is not there.
float BriefingRightEdge();
// briefing.cc: opens the card now, also when there is nothing to say.
void OpenBriefing();
