#pragma once

// [ngo] war_mode, war_alliances, war_watch_players: the war mode of the NGO War Edition. Off by default; the enemy
// alliances (by tag) and the players looked for (by name) are kept as comma-separated text in [ngo] and stay there
// while the war mode is off. The logic without the game, so it can be tested; war_mode.cc reads the game's diplomacy
// and the settings panel shows the tab.

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace war_mode
{
// At most this many entries per list, so the tab fits on the screen.
inline constexpr size_t kMaxEntries = 12;
// Tags and names are cut to this many bytes, on a character boundary.
inline constexpr size_t kTagLength  = 8;
inline constexpr size_t kNameLength = 32;

// The game's AllianceDiplomacyStatus.
enum class Diplomacy : int32_t {
  kNeutral    = 0,
  kEnemy      = 1,
  kFriendly   = 2,
  kAlly       = 3,
  kUnfriendly = 4,
  kCaution    = 5,
  kCivil      = 6,
};

// The German word the game uses for a diplomacy status.
inline const char* DiplomacyText(int32_t status)
{
  switch (static_cast<Diplomacy>(status)) {
  case Diplomacy::kEnemy:
    return "Feind";
  case Diplomacy::kFriendly:
    return "Freundlich";
  case Diplomacy::kAlly:
    return "Verbündet";
  case Diplomacy::kUnfriendly:
    return "Unfreundlich";
  case Diplomacy::kCaution:
    return "Vorsicht";
  case Diplomacy::kCivil:
    return "Zivil";
  case Diplomacy::kNeutral:
    break;
  }
  return "Neutral";
}

inline char WarLower(char c)
{ return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// An entry for comparing: ASCII lower case, and the Cyrillic letters that look like Latin ones as those (tags such as
// "GОLD" are written with a Cyrillic О, read test of 21.12.).
inline std::string Folded(std::string_view text)
{
  // Cyrillic capitals and small letters (UTF-8 lead byte, second byte) to the Latin letter they look like.
  struct Lookalike {
    unsigned char lead, second;
    char          latin;
  };
  static constexpr Lookalike kLookalikes[] = {
      {0xD0, 0x90, 'a'}, {0xD0, 0x92, 'b'}, {0xD0, 0x95, 'e'}, {0xD0, 0x9A, 'k'}, {0xD0, 0x9C, 'm'},
      {0xD0, 0x9D, 'h'}, {0xD0, 0x9E, 'o'}, {0xD0, 0xA0, 'p'}, {0xD0, 0xA1, 'c'}, {0xD0, 0xA2, 't'},
      {0xD0, 0xA5, 'x'}, {0xD0, 0xB0, 'a'}, {0xD0, 0xB5, 'e'}, {0xD0, 0xBE, 'o'}, {0xD1, 0x80, 'p'},
      {0xD1, 0x81, 'c'}, {0xD1, 0x85, 'x'}, {0xD1, 0x83, 'y'}, {0xD0, 0xA3, 'y'},
  };
  std::string folded;
  folded.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    const auto lead = static_cast<unsigned char>(text[i]);
    if ((lead == 0xD0 || lead == 0xD1) && i + 1 < text.size()) {
      const auto second = static_cast<unsigned char>(text[i + 1]);
      const auto found  = std::ranges::find_if(
          kLookalikes, [&](const Lookalike& entry) { return entry.lead == lead && entry.second == second; });
      if (found != std::end(kLookalikes)) {
        folded += found->latin;
        ++i;
        continue;
      }
    }
    folded += WarLower(text[i]);
  }
  return folded;
}

// Two entries are the same when they differ only in ASCII case or in Cyrillic letters that look like Latin ones.
inline bool SameEntry(std::string_view a, std::string_view b)
{ return Folded(a) == Folded(b); }

// An entry as typed, made safe for the list: no commas, quotes, backslashes or control characters, spaces trimmed,
// a tag's brackets dropped ("[MAD]" is MAD), cut to its length on a character boundary.
inline std::string Clean(std::string_view text, bool tag)
{
  std::string clean;
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte < 0x20 || c == ',' || c == '"' || c == '\\' || c == 0x7F || (tag && (c == '[' || c == ']')))
      continue;
    clean += c;
  }
  const auto first = clean.find_first_not_of(' ');
  if (first == std::string::npos)
    return {};
  clean = clean.substr(first, clean.find_last_not_of(' ') - first + 1);
  const size_t limit = tag ? kTagLength : kNameLength;
  if (clean.size() > limit) {
    size_t cut = limit;
    while (cut > 0 && (static_cast<unsigned char>(clean[cut]) & 0xC0) == 0x80)
      --cut;
    clean.resize(cut);
    while (!clean.empty() && clean.back() == ' ')
      clean.pop_back();
  }
  return clean;
}

// The entries of a comma-separated list, each once, in the file's order; at most kMaxEntries.
inline std::vector<std::string> ParseList(std::string_view text, bool tag)
{
  std::vector<std::string> list;
  size_t                   start = 0;
  while (start <= text.size() && list.size() < kMaxEntries) {
    const auto end   = text.find(',', start);
    const auto size  = end == std::string_view::npos ? text.size() - start : end - start;
    const auto entry = Clean(text.substr(start, size), tag);
    bool       known = entry.empty();
    for (const auto& kept : list)
      known = known || SameEntry(kept, entry);
    if (!known)
      list.push_back(entry);
    if (end == std::string_view::npos)
      break;
    start = end + 1;
  }
  return list;
}

inline std::string JoinList(const std::vector<std::string>& list)
{
  std::string text;
  for (const auto& entry : list)
    text += (text.empty() ? "" : ", ") + entry;
  return text;
}

enum class Added : uint8_t {
  kAdded,
  kEmpty,
  kKnown,
  kFull,
};

// Adds what was typed to `list`, cleaned.
inline Added Add(std::vector<std::string>& list, std::string_view typed, bool tag)
{
  const auto entry = Clean(typed, tag);
  if (entry.empty())
    return Added::kEmpty;
  for (const auto& kept : list)
    if (SameEntry(kept, entry))
      return Added::kKnown;
  if (list.size() >= kMaxEntries)
    return Added::kFull;
  list.push_back(entry);
  return Added::kAdded;
}

inline bool Remove(std::vector<std::string>& list, size_t index)
{
  if (index >= list.size())
    return false;
  list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
  return true;
}
} // namespace war_mode
