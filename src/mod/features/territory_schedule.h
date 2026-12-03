#pragma once

// The alliance's zone territories as the game schedules them, merged with the player's own [ngo] loader_defenses, and
// the peace shield reminder texts. Pure logic, so it can be tested; game_defenses.cc reads the game. All text is
// German, for the NGO build.

#include "config.h"
#include "features/defense_schedule.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <span>
#include <string>
#include <vector>

namespace territory_schedule
{
// A territory the alliance holds a zone slot for, as the game reports it.
struct GameTerritory {
  int64_t id   = 0;
  int32_t tier = 0;
  // The next takeover, in Unix seconds; 0 when the game does not know it.
  int64_t next_takeover = 0;
  // The name the game's zones screens show; empty when the game has none.
  std::string name;
};

// One line of the defense list: from the game or the player's own, and for an own one or a game one named by it,
// its row in loader_defenses.
struct Entry {
  LoaderDefense defense;
  bool          from_game = false;
  int32_t       own_row   = -1;
  // A game territory with the game's own name.
  bool named_by_game = false;
};

// The name a game territory gets when neither the game nor an own defense names it.
inline constexpr const char* kUnnamed = "Gebiet";

// A weekly defense on the local weekday and time of `time`.
inline LoaderDefense WeeklyAt(std::time_t time)
{
  const auto local = defense_schedule::detail::LocalTm(time);
  return {.hour = local.tm_hour, .minute = local.tm_min, .weekday = local.tm_wday};
}

// The game's territories first, soonest takeover first, then the own defenses that match none of them, in their
// order. A game territory is matched by the first own weekly defense on its day and time, which is then not listed
// again. Its name is the game's; without one the matching own defense's, else kUnnamed. Each has the territory's tier
// as its level.
inline std::vector<Entry> Merge(std::span<const GameTerritory> game, const std::vector<LoaderDefense>& own)
{
  std::vector<GameTerritory> sorted;
  for (const auto& territory : game)
    if (territory.next_takeover > 0)
      sorted.push_back(territory);
  std::ranges::stable_sort(sorted, {}, &GameTerritory::next_takeover);

  std::vector<Entry> merged;
  std::vector<bool>  named(own.size(), false);
  for (const auto& territory : sorted) {
    Entry entry{.defense = WeeklyAt(static_cast<std::time_t>(territory.next_takeover)), .from_game = true};
    entry.defense.system = kUnnamed;
    entry.defense.level  = territory.tier;
    for (size_t row = 0; row < own.size(); ++row) {
      const auto& candidate = own[row];
      if (named[row] || candidate.weekday != entry.defense.weekday || candidate.hour != entry.defense.hour
          || candidate.minute != entry.defense.minute)
        continue;
      named[row]           = true;
      entry.defense.system = candidate.system;
      entry.own_row        = static_cast<int32_t>(row);
      break;
    }
    if (!territory.name.empty()) {
      entry.defense.system = territory.name;
      entry.named_by_game  = true;
    }
    merged.push_back(std::move(entry));
  }
  for (size_t row = 0; row < own.size(); ++row)
    if (!named[row])
      merged.push_back({.defense = own[row], .from_game = false, .own_row = static_cast<int32_t>(row)});
  return merged;
}

inline std::vector<LoaderDefense> Defenses(const std::vector<Entry>& entries)
{
  std::vector<LoaderDefense> defenses;
  defenses.reserve(entries.size());
  for (const auto& entry : entries)
    defenses.push_back(entry.defense);
  return defenses;
}

// The peace shield reminder choices of the settings panel, in the order its arrows step through them.
inline const std::vector<std::vector<int32_t>>& ShieldChoices()
{
  static const std::vector<std::vector<int32_t>> kChoices{{5}, {30}, {30, 5}, {60, 10}};
  return kChoices;
}

// The choice `minutes` is, or -1 for a list written by hand.
inline int32_t ShieldChoice(const std::vector<int32_t>& minutes)
{
  const auto& choices = ShieldChoices();
  for (size_t index = 0; index < choices.size(); ++index)
    if (choices[index] == minutes)
      return static_cast<int32_t>(index);
  return -1;
}

// The choice after (direction 1) or before (-1) `minutes`, wrapping around; a hand-written list steps to the
// default 30 and 5.
inline std::vector<int32_t> StepShieldChoice(const std::vector<int32_t>& minutes, int32_t direction)
{
  const auto& choices = ShieldChoices();
  const auto  count   = static_cast<int32_t>(choices.size());
  const auto  current = ShieldChoice(minutes);
  if (current < 0)
    return choices[2];
  return choices[static_cast<size_t>(((current + direction) % count + count) % count)];
}

// "30, 5" as [ngo] shield_reminders holds it.
inline std::string ReminderSetting(const std::vector<int32_t>& minutes)
{
  std::string text;
  for (const auto value : minutes)
    text += (text.empty() ? "" : ", ") + std::to_string(value);
  return text;
}

// "30 und 5 Min." for the panel; "aus" for none.
inline std::string ShieldLeadText(const std::vector<int32_t>& minutes)
{
  if (minutes.empty())
    return "aus";
  std::string text;
  for (size_t i = 0; i < minutes.size(); ++i)
    text += (i == 0 ? "" : i + 1 == minutes.size() ? " und " : ", ") + std::to_string(minutes[i]);
  return text + " Min.";
}

// "Friedensschild endet in 30 Min" and "Um 21:03 Uhr ist deine Station wieder angreifbar."
inline std::string ShieldTitle(int64_t remaining_seconds)
{ return "Friedensschild endet " + defense_schedule::Countdown(remaining_seconds); }

inline std::string ShieldBody(std::time_t end)
{ return "Um " + defense_schedule::Clock(end) + " ist deine Station wieder angreifbar."; }
} // namespace territory_schedule
