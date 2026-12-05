#pragma once

// [ngo] officer_tabs: own tabs on the officer presets screen (Offizier-Voreinstellungen). Which preset is in which
// tab is kept per preset slot in community_patch_officer_presets.toml, on this PC only; nothing goes to the server.
// The logic without the game, so it can be tested; officer_tabs.cc shows it on the screen.

#include <toml++/toml.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace officer_tabs
{
// The fixed tab with every preset, and "in no own tab" (shown as "ohne" at a preset, not as a tab).
inline constexpr int64_t kAll  = 0;
inline constexpr int64_t kNone = -1;
// At most this many own tabs, so the column of tabs fits on the screen.
inline constexpr size_t kMaxTabs = 15;
// The game's last row, to unlock more slots, has no slot of its own.
inline constexpr int64_t kNoSlot = -1;
// Names are cut to this many bytes, on a character boundary.
inline constexpr size_t kNameLength = 24;

struct Tab {
  int64_t     id = 0;
  std::string name;
};

struct State {
  // The own tabs, left to right.
  std::vector<Tab> tabs;
  // Per preset slot, the tab it is in.
  std::map<int64_t, int64_t> assigned;
  int64_t                    selected = kAll;
  int64_t                    next_id  = 1;

  const Tab* Find(int64_t id) const
  {
    const auto found = std::ranges::find(tabs, id, &Tab::id);
    return found == tabs.end() ? nullptr : &*found;
  }
  // The own tab `slot` is in, else kNone.
  int64_t TabOf(int64_t slot) const
  {
    const auto found = assigned.find(slot);
    return found != assigned.end() && Find(found->second) ? found->second : kNone;
  }
  // The selected tab; "Alle" when the selected one was deleted, or was "Ohne Reiter" in an older file.
  int64_t Selected() const
  { return selected == kAll || Find(selected) ? selected : kAll; }
};

// The tabs a new file starts with.
inline State Defaults()
{
  State state;
  for (const char* name : {"PvE", "PvP", "Basisraid", "Armada"})
    state.tabs.push_back({state.next_id++, name});
  return state;
}

// A tab name as typed: without spaces around it and cut to kNameLength bytes; "Reiter" when nothing is left.
inline std::string CleanName(std::string_view name)
{
  const auto first = name.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos)
    return "Reiter";
  name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
  if (name.size() > kNameLength) {
    auto end = kNameLength;
    // Not inside a UTF-8 character: continuation bytes are 10xxxxxx.
    while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80)
      --end;
    name = name.substr(0, end);
    name = name.substr(0, name.find_last_not_of(' ') + 1);
  }
  return std::string(name);
}

// Whether the row of `slot` shows in tab `tab`. The row to unlock more slots shows in "Alle" only.
inline bool Shows(const State& state, int64_t slot, int64_t tab)
{
  if (tab == kAll)
    return true;
  return slot != kNoSlot && state.TabOf(slot) == tab;
}

// How many presets show in tab `tab`; the row to unlock more slots does not count.
inline int32_t Count(const State& state, const std::vector<int64_t>& slots, int64_t tab)
{
  return static_cast<int32_t>(
      std::ranges::count_if(slots, [&](int64_t slot) { return slot != kNoSlot && Shows(state, slot, tab); }));
}

// The rows of `slots` that show in tab `tab`, in the game's order.
inline std::vector<size_t> Shown(const State& state, const std::vector<int64_t>& slots, int64_t tab)
{
  std::vector<size_t> rows;
  for (size_t row = 0; row < slots.size(); ++row)
    if (Shows(state, slots[row], tab))
      rows.push_back(row);
  return rows;
}

inline bool CanAdd(const State& state)
{ return state.tabs.size() < kMaxTabs; }

// Adds a tab at the end and returns its id; 0 when there are kMaxTabs already.
inline int64_t AddTab(State& state, std::string_view name)
{
  if (!CanAdd(state))
    return 0;
  const int64_t id = state.next_id++;
  state.tabs.push_back({id, CleanName(name)});
  return id;
}

inline void RenameTab(State& state, int64_t id, std::string_view name)
{
  for (auto& tab : state.tabs)
    if (tab.id == id)
      tab.name = CleanName(name);
}

// Deletes the tab; its presets are in no tab afterwards and show under "Alle" only.
inline void DeleteTab(State& state, int64_t id)
{
  std::erase_if(state.tabs, [&](const Tab& tab) { return tab.id == id; });
  std::erase_if(state.assigned, [&](const auto& entry) { return entry.second == id; });
  if (state.selected == id)
    state.selected = kAll;
}

// Moves the tab one place left (-1) or right (+1).
inline void MoveTab(State& state, int64_t id, int32_t direction)
{
  const auto found = std::ranges::find(state.tabs, id, &Tab::id);
  if (found == state.tabs.end())
    return;
  const auto index  = found - state.tabs.begin();
  const auto target = index + (direction < 0 ? -1 : 1);
  if (target >= 0 && target < static_cast<std::ptrdiff_t>(state.tabs.size()))
    std::swap(state.tabs[static_cast<size_t>(index)], state.tabs[static_cast<size_t>(target)]);
}

// Puts the preset of `slot` into tab `tab`; kNone, or a tab that does not exist, takes it out of every tab.
inline void Assign(State& state, int64_t slot, int64_t tab)
{
  if (slot == kNoSlot)
    return;
  if (tab == kNone || !state.Find(tab))
    state.assigned.erase(slot);
  else
    state.assigned[slot] = tab;
}

inline toml::table ToToml(const State& state)
{
  toml::array tabs;
  for (const auto& tab : state.tabs)
    tabs.push_back(toml::table{{"id", tab.id}, {"name", tab.name}});
  toml::table assigned;
  for (const auto& [slot, tab] : state.assigned)
    if (state.Find(tab))
      assigned.insert(std::to_string(slot), tab);
  return toml::table{{"selected", state.Selected()},
                     {"next_id", state.next_id},
                     {"tabs", std::move(tabs)},
                     {"assigned", std::move(assigned)}};
}

// The state a file holds. Tabs without an id or a name, slots that are no number and slots in an unknown tab are
// left out.
inline State FromToml(const toml::table& table)
{
  State state;
  if (const auto* tabs = table["tabs"].as_array()) {
    for (const auto& node : *tabs) {
      const auto* entry = node.as_table();
      const auto  id    = entry ? (*entry)["id"].value<int64_t>() : std::nullopt;
      const auto  name  = entry ? (*entry)["name"].value<std::string>() : std::nullopt;
      if (!id || *id <= 0 || !name || state.Find(*id))
        continue;
      state.tabs.push_back({*id, CleanName(*name)});
      state.next_id = std::max(state.next_id, *id + 1);
    }
  }
  state.next_id = std::max(state.next_id, table["next_id"].value_or(int64_t{1}));
  if (const auto* assigned = table["assigned"].as_table()) {
    for (const auto& [key, node] : *assigned) {
      int64_t    slot = 0;
      const auto text = key.str();
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), slot);
      const auto tab          = node.value<int64_t>();
      if (error == std::errc() && end == text.data() + text.size() && tab && state.Find(*tab))
        state.assigned[slot] = *tab;
    }
  }
  state.selected = table["selected"].value_or(kAll);
  state.selected = state.Selected();
  return state;
}
} // namespace officer_tabs
