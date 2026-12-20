#pragma once

// The NGO War Edition's raid list: every station scan while the war mode is on, kept per player in
// community_patch_raid_list.toml, on this PC only. The settings panel's "Raidliste" tab shows the stations without a
// shield by loot and those with one by the shield's end. The logic without the game, so it can be tested;
// war_mode.cc reads the scans and the panel shows them.

#include <toml++/toml.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace raid_list
{
// The resources a station scan shows as loot, by the game's resource id.
inline constexpr int64_t kParsteel  = 2325683920;
inline constexpr int64_t kTritanium = 743985951;
inline constexpr int64_t kDilithium = 2614028847;

// At most this many rows per part of the list; the rest is counted.
inline constexpr size_t kShownDown = 8;
inline constexpr size_t kShownUp   = 5;
// A scan is kept this long, and is shown as old after kOldSeconds.
inline constexpr int64_t kKeepSeconds = 24 * 3600;
inline constexpr int64_t kOldSeconds  = 3600;
// At most this many stations are kept; the oldest scans go first.
inline constexpr size_t kMaxEntries = 300;

struct Entry {
  // The station owner's user id; one entry per player.
  std::string user;
  // From the player's profile; empty while the game has not loaded it.
  std::string name;
  std::string tag;
  int32_t     level = 0;
  // The system the station was scanned in; empty when it was not known.
  std::string system;
  // Unix seconds.
  int64_t scanned = 0;
  // The last peace shield the scan showed; both 0 when it showed none.
  int64_t shield_from  = 0;
  int64_t shield_until = 0;
  // What the scan shows as loot; the protected part is already left out.
  int64_t parsteel  = 0;
  int64_t tritanium = 0;
  int64_t dilithium = 0;

  bool Shielded(int64_t now) const
  { return shield_until > now; }
};

struct State {
  std::vector<Entry> entries;

  const Entry* Find(std::string_view user) const
  {
    for (const auto& entry : entries)
      if (entry.user == user)
        return &entry;
    return nullptr;
  }
};

// A new scan replaces the player's old one. What the new scan does not know (the name, the system) is kept.
inline void Upsert(State& state, Entry entry)
{
  if (entry.user.empty())
    return;
  for (auto& old : state.entries)
    if (old.user == entry.user) {
      if (entry.name.empty()) {
        entry.name  = old.name;
        entry.tag   = old.tag;
        entry.level = old.level;
      }
      if (entry.system.empty())
        entry.system = old.system;
      old = std::move(entry);
      return;
    }
  state.entries.push_back(std::move(entry));
  if (state.entries.size() > kMaxEntries) {
    const auto oldest = std::ranges::min_element(state.entries, {}, &Entry::scanned);
    state.entries.erase(oldest);
  }
}

// Drops the scans older than kKeepSeconds; true when one went.
inline bool Expire(State& state, int64_t now)
{ return std::erase_if(state.entries, [&](const Entry& entry) { return entry.scanned < now - kKeepSeconds; }) > 0; }

inline bool Remove(State& state, std::string_view user)
{ return std::erase_if(state.entries, [&](const Entry& entry) { return entry.user == user; }) > 0; }

struct Layout {
  // Without a shield, most parsteel first; with one, the soonest end first. At most kShownDown and kShownUp.
  std::vector<const Entry*> down;
  std::vector<const Entry*> up;
  size_t                    more_down = 0;
  size_t                    more_up   = 0;
  // When the first station not shown with a shield loses it; 0 when none is hidden.
  int64_t next_free = 0;
  // How many stations the filter let through.
  size_t total = 0;
};

inline Layout Arrange(const State& state, int64_t now, const std::function<bool(const Entry&)>& shown)
{
  Layout layout;
  for (const auto& entry : state.entries)
    if (!shown || shown(entry)) {
      (entry.Shielded(now) ? layout.up : layout.down).push_back(&entry);
      ++layout.total;
    }
  std::ranges::stable_sort(layout.down, [](const Entry* a, const Entry* b) {
    return a->parsteel != b->parsteel ? a->parsteel > b->parsteel : a->scanned > b->scanned;
  });
  std::ranges::stable_sort(layout.up, [](const Entry* a, const Entry* b) { return a->shield_until < b->shield_until; });
  if (layout.down.size() > kShownDown) {
    layout.more_down = layout.down.size() - kShownDown;
    layout.down.resize(kShownDown);
  }
  if (layout.up.size() > kShownUp) {
    layout.more_up   = layout.up.size() - kShownUp;
    layout.next_free = layout.up[kShownUp]->shield_until;
    layout.up.resize(kShownUp);
  }
  return layout;
}

// An amount the German way, short: "950", "12,5 Tsd.", "3,4 Mio.", "125,6 Mrd.", "717 Bio.".
inline std::string Amount(int64_t amount)
{
  if (amount < 0)
    amount = 0;
  static constexpr std::pair<double, const char*> kSteps[] = {
      {1e15, "Brd."}, {1e12, "Bio."}, {1e9, "Mrd."}, {1e6, "Mio."}, {1e3, "Tsd."}};
  for (const auto& [step, unit] : kSteps) {
    if (static_cast<double>(amount) < step)
      continue;
    const double value = static_cast<double>(amount) / step;
    if (value >= 100)
      return std::to_string(std::llround(value)) + " " + unit;
    const auto  tenths = std::llround(value * 10);
    std::string text   = std::to_string(tenths / 10);
    if (tenths % 10 != 0)
      text += "," + std::to_string(tenths % 10);
    return text + " " + unit;
  }
  return std::to_string(amount);
}

// A span the German way, short: "12 Min", "1 Std 19 Min", "2 Tg 3 Std"; under a minute "1 Min".
inline std::string Span(int64_t seconds)
{
  const int64_t minutes = std::max<int64_t>(seconds, 0) / 60;
  if (minutes >= 48 * 60)
    return std::to_string(minutes / 1440) + " Tg " + std::to_string(minutes % 1440 / 60) + " Std";
  if (minutes >= 60)
    return std::to_string(minutes / 60) + " Std " + std::to_string(minutes % 60) + " Min";
  return std::to_string(std::max<int64_t>(minutes, 1)) + " Min";
}

// The system's name alone: without the number the HUD puts in front ("6 Littledove") and the level the galaxy map
// puts behind ("Littledove (6)").
inline std::string SystemName(std::string_view text)
{
  const auto space = [](char c) { return c == ' ' || c == '\t'; };
  while (!text.empty() && space(text.front()))
    text.remove_prefix(1);
  while (!text.empty() && space(text.back()))
    text.remove_suffix(1);
  size_t digits = 0;
  while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9')
    ++digits;
  if (digits > 0 && digits < text.size() && space(text[digits])) {
    text.remove_prefix(digits);
    while (!text.empty() && space(text.front()))
      text.remove_prefix(1);
  }
  if (text.ends_with(')'))
    if (const auto open = text.rfind(" ("); open != std::string_view::npos) {
      const auto inside = text.substr(open + 2, text.size() - open - 3);
      if (!inside.empty() && std::ranges::all_of(inside, [](char c) { return c >= '0' && c <= '9'; }))
        text = text.substr(0, open);
    }
  return std::string(text);
}

inline toml::table ToToml(const State& state)
{
  toml::array stations;
  for (const auto& entry : state.entries)
    stations.push_back(toml::table{{"user", entry.user},
                                   {"name", entry.name},
                                   {"tag", entry.tag},
                                   {"level", entry.level},
                                   {"system", entry.system},
                                   {"scanned", entry.scanned},
                                   {"shield_from", entry.shield_from},
                                   {"shield_until", entry.shield_until},
                                   {"parsteel", entry.parsteel},
                                   {"tritanium", entry.tritanium},
                                   {"dilithium", entry.dilithium}});
  return toml::table{{"station", std::move(stations)}};
}

// The stations a file holds; one without a user is left out, a player's second one too.
inline State FromToml(const toml::table& table)
{
  State state;
  if (const auto* stations = table["station"].as_array())
    for (const auto& node : *stations) {
      const auto* station = node.as_table();
      if (!station)
        continue;
      const auto& t = *station;
      Entry       entry;
      entry.user         = t["user"].value_or(std::string());
      entry.name         = t["name"].value_or(std::string());
      entry.tag          = t["tag"].value_or(std::string());
      entry.level        = static_cast<int32_t>(t["level"].value_or(int64_t{0}));
      entry.system       = SystemName(t["system"].value_or(std::string()));
      entry.scanned      = t["scanned"].value_or(int64_t{0});
      entry.shield_from  = t["shield_from"].value_or(int64_t{0});
      entry.shield_until = t["shield_until"].value_or(int64_t{0});
      entry.parsteel     = t["parsteel"].value_or(int64_t{0});
      entry.tritanium    = t["tritanium"].value_or(int64_t{0});
      entry.dilithium    = t["dilithium"].value_or(int64_t{0});
      if (!entry.user.empty() && !state.Find(entry.user))
        state.entries.push_back(std::move(entry));
    }
  return state;
}
} // namespace raid_list
