#pragma once

// The statistics kept for good, for the planned awards (NGO-Orden) and logbook: before the day book drops a day, its
// battles, ships lost, chests, time played and reputation go in here as one short line, and its resources into one
// running total. A lifetime's numbers are this plus the days still in the day book. The logic without the game, so it
// can be tested; session_stats.cc keeps the file.

#include "features/session_stats.h"

#include <toml++/toml.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace lifetime_stats
{
inline constexpr int64_t kVersion = 1;

// What stays of a game day. A day taken over from the battle statistics knows only the kinds and the ships lost.
struct Line {
  session_stats::Counts          counts;
  std::map<std::string, int32_t> lost;
  int32_t                        chests     = 0;
  int64_t                        seconds    = 0;
  int64_t                        reputation = 0;
};

class Archive
{
public:
  // Takes a day in once: false when it is in already, as after a crash between writing this file and the day book.
  bool Keep(int64_t index, const session_stats::Day& day)
  {
    const Line line{day.counts, day.lost, day.chests, day.seconds, day.Reputation()};
    if (!lines_.try_emplace(index, line).second)
      return false;
    for (const auto& [id, amount] : day.gained)
      gained_[id] += amount;
    for (const auto& [id, amount] : day.spent)
      spent_[id] += amount;
    return true;
  }

  // Takes in the days of `book` that it drops on `today`. How many were new.
  size_t KeepExpired(const session_stats::Book& book, int64_t today)
  {
    size_t kept = 0;
    for (const auto& [index, day] : book.Days())
      if (session_stats::Book::Expired(index, today))
        kept += Keep(index, day);
    return kept;
  }

  // Takes in the days of the battle statistics' old file that `book` does not have. How many were new.
  size_t Import(const toml::table& root, const session_stats::Book& book)
  {
    session_stats::Book old;
    old.Import(root);
    size_t kept = 0;
    for (const auto& [index, day] : old.Days())
      if (!book.Days().contains(index))
        kept += Keep(index, day);
    return kept;
  }

  const std::map<int64_t, Line>& Lines() const
  { return lines_; }
  const std::map<int64_t, int64_t>& Gained() const
  { return gained_; }
  const std::map<int64_t, int64_t>& Spent() const
  { return spent_; }

  toml::table ToToml() const
  {
    toml::table root;
    root.insert("version", kVersion);
    toml::table days;
    for (const auto& [index, line] : lines_) {
      toml::table entry;
      entry.insert("groups", session_stats::TallyArray(line.counts.groups));
      entry.insert("kinds", session_stats::TallyArray(line.counts.kinds));
      entry.insert("rewarded", line.counts.rewarded);
      entry.insert("chests", line.chests);
      entry.insert("seconds", line.seconds);
      entry.insert("reputation", line.reputation);
      toml::table lost;
      for (const auto& [name, count] : line.lost)
        lost.insert(name, count);
      lost.is_inline(true);
      entry.insert("lost", std::move(lost));
      entry.is_inline(true);
      days.insert(battle_stats::DayKey(index), std::move(entry));
    }
    root.insert("days", std::move(days));
    root.insert("gained", session_stats::AmountTable(gained_));
    root.insert("spent", session_stats::AmountTable(spent_));
    return root;
  }

  // Reads what ToToml wrote. Nothing for a file of another version or without its days, so it is not written over.
  static std::optional<Archive> FromToml(const toml::table& root)
  {
    const auto* days = root["days"].as_table();
    if (root["version"].value<int64_t>() != kVersion || !days)
      return std::nullopt;
    Archive archive;
    for (const auto& [key, node] : *days) {
      const auto index = battle_stats::DayFromKey(key.str());
      if (!index || !node.is_table())
        return std::nullopt;
      const toml::node_view<const toml::node> entry(node);
      auto&                                   line = archive.lines_[*index];
      session_stats::ReadTallies(entry["groups"], line.counts.groups);
      session_stats::ReadTallies(entry["kinds"], line.counts.kinds);
      for (const auto& tally : line.counts.kinds)
        line.counts.total += tally;
      line.counts.rewarded = entry["rewarded"].value_or(0);
      line.chests          = entry["chests"].value_or(0);
      line.seconds         = entry["seconds"].value_or(int64_t{0});
      line.reputation      = entry["reputation"].value_or(int64_t{0});
      if (const auto* lost = entry["lost"].as_table())
        for (const auto& [name, count] : *lost)
          if (const auto value = count.value<int32_t>(); value && *value > 0)
            line.lost[std::string(name.str())] = *value;
    }
    session_stats::ReadAmounts(root["gained"], archive.gained_);
    session_stats::ReadAmounts(root["spent"], archive.spent_);
    return archive;
  }

private:
  std::map<int64_t, Line>    lines_;
  std::map<int64_t, int64_t> gained_;
  std::map<int64_t, int64_t> spent_;
};
} // namespace lifetime_stats
