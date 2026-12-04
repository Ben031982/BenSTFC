#pragma once

// [ngo] chest_reminder and buff_reminder: when the reminders are due and what they say, without touching the game so
// they can be tested. daily_reminders.cc reads the daily chest row and the active buffs from the game.

#include "features/defense_schedule.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <format>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace daily_reminders
{
// The lead times the settings panel steps through, in minutes; 0 is off.
inline constexpr std::array<int32_t, 4> kChestChoices{30, 60, 120, 180};
inline constexpr std::array<int32_t, 4> kBuffChoices{5, 10, 15, 30};
inline constexpr int32_t                kChestDefault = 60;
inline constexpr int32_t                kBuffDefault  = 10;
// The buff the game names "7-Tage-Serie" (consumable_name_94500): it runs out every day and starts again, so it gets
// no reminder.
inline constexpr int64_t kStreakLoca = 94500;

inline bool ValidLead(std::span<const int32_t> choices, int32_t minutes)
{ return minutes == 0 || std::ranges::contains(choices, minutes); }

// The next lead time after `current` in `direction`, wrapping around; `fallback` when `current` is not one of them.
inline int32_t StepLead(std::span<const int32_t> choices, int32_t current, int32_t fallback, int32_t direction)
{
  const auto found = std::ranges::find(choices, current);
  if (found == choices.end())
    return fallback;
  const auto count = static_cast<int32_t>(choices.size());
  const auto index = static_cast<int32_t>(found - choices.begin());
  return choices[static_cast<size_t>(((index + direction) % count + count) % count)];
}

// "30 Min.", "1 Std.", "2 Std."; "aus" for none.
inline std::string LeadText(int32_t minutes)
{
  if (minutes <= 0)
    return "aus";
  if (minutes % 60 == 0)
    return std::to_string(minutes / 60) + " Std.";
  return std::to_string(minutes) + " Min.";
}

// "1 Std.", "1 Std. 20 Min." or "45 Min." for seconds left, rounded up to whole minutes.
inline std::string Left(int64_t seconds)
{
  const int64_t minutes = std::max<int64_t>(1, (seconds + 59) / 60);
  if (minutes < 60)
    return std::to_string(minutes) + " Min.";
  const auto hours = std::to_string(minutes / 60) + " Std.";
  return minutes % 60 == 0 ? hours : hours + " " + std::to_string(minutes % 60) + " Min.";
}

// --- Daily chests ---

// The daily goals' chest row as the game reports it.
struct ChestRow {
  int64_t points = 0;
  // The index of the last claimed chest, -1 for none.
  int32_t last_claimed = -1;
  // The game's own flag: a reached chest is not claimed yet.
  bool        claimable = false;
  std::time_t reset     = 0;
};

// How many chests `points` reached that are not claimed, from the chests' points (lowest first); -1 while they are
// unknown.
inline int32_t Unclaimed(const std::vector<int64_t>& thresholds, int64_t points, int32_t last_claimed)
{
  if (thresholds.empty())
    return -1;
  const auto reached = static_cast<int32_t>(
      std::ranges::count_if(thresholds, [points](int64_t threshold) { return threshold > 0 && threshold <= points; }));
  return std::max(0, reached - (last_claimed + 1));
}

// Two ends closer than this are the same: the mod reckons an end from the time left, which wobbles by a second.
inline constexpr std::time_t kSameEnd = 300;

// Due once per reset: a chest is claimable and the reset is no more than `lead` minutes away. `sent_for` is the reset
// the last reminder was for.
inline bool ChestDue(const ChestRow& row, int32_t lead, std::time_t now, std::time_t sent_for)
{
  return lead > 0 && row.claimable && row.reset > now && row.reset - now <= static_cast<std::time_t>(lead) * 60
         && std::abs(static_cast<long long>(row.reset - sent_for)) > kSameEnd;
}

inline std::string ChestTitle()
{ return "Tagestruhen nicht abgeholt"; }

// "2 Truhen sind erreicht, aber noch nicht abgeholt (200 Punkte). Neustart um 05:00 Uhr, noch 1 Std." With unknown
// thresholds (`unclaimed` -1) it says "Mindestens eine Truhe".
inline std::string ChestBody(int32_t unclaimed, int64_t points, std::time_t reset, std::time_t now)
{
  const auto chests = unclaimed == 1  ? std::string("1 Truhe ist erreicht")
                      : unclaimed > 1 ? std::to_string(unclaimed) + " Truhen sind erreicht"
                                      : std::string("Mindestens eine Truhe ist erreicht");
  // Left() ends with the period of "Min." or "Std.", which also ends the sentence.
  return chests + ", aber noch nicht abgeholt (" + std::to_string(points) + " Punkte). Neustart um "
         + defense_schedule::Clock(reset) + ", noch " + Left(reset - now);
}

// --- Buffs ---

// A buff the game shows with its name and an end time.
struct Buff {
  int64_t     id   = 0;
  std::time_t end  = 0;
  std::string name;
};

// Due once per end: the buff ends no more than `lead` minutes from now. `sent_for` is the end the last reminder for
// this buff was for; a renewed or extended buff ends later and is reminded of again.
inline bool BuffDue(std::time_t end, int32_t lead, std::time_t now, std::time_t sent_for)
{
  return lead > 0 && end > now && end - now <= static_cast<std::time_t>(lead) * 60
         && std::abs(static_cast<long long>(end - sent_for)) > kSameEnd;
}

// The buffs to remind of now, once per name and end: the game can list one buff several times under different ids
// (three "Überhitzter Strahlenverstärker" with the same end, 04.12.). `sent` holds per name the end last reminded of.
inline std::vector<Buff> DueBuffs(const std::vector<Buff>& buffs, int32_t lead, std::time_t now,
                                  std::map<std::string, std::time_t>& sent)
{
  std::vector<Buff> due;
  for (const auto& buff : buffs) {
    auto& sent_for = sent[buff.name];
    if (!BuffDue(buff.end, lead, now, sent_for))
      continue;
    sent_for = buff.end;
    due.push_back(buff);
  }
  return due;
}

// "Buff läuft in 10 Min. ab"
inline std::string BuffTitle(int64_t seconds)
{ return "Buff läuft in " + Left(seconds) + " ab"; }

// "7 Tage lang +75 % erhöhter isolytischer Schaden endet um 08:50 Uhr."
inline std::string BuffBody(const std::string& name, std::time_t end)
{ return name + " endet um " + defense_schedule::Clock(end) + "."; }

// A buff's name with its "{0...}" placeholders filled from its value the way the game shows them: "{0:P0}" as a
// percent ("75 %" for 0.75), any other as the number.
inline std::string FillName(std::string name, double value)
{
  for (auto start = name.find("{0"); start != std::string::npos; start = name.find("{0", start)) {
    const auto end = name.find('}', start);
    if (end == std::string::npos)
      break;
    const bool percent = name.compare(start, 4, "{0:P") == 0;
    auto       text    = percent ? std::format("{} %", std::lround(value * 100)) : std::format("{:.4f}", value);
    if (!percent) {
      text.erase(text.find_last_not_of('0') + 1);
      if (text.ends_with('.'))
        text.pop_back();
    }
    name.replace(start, end - start + 1, text);
    start += text.size();
  }
  return name;
}
} // namespace daily_reminders
