#pragma once

// The NGO settings panel's logic, without touching the game so it can be tested: changing one setting in the text of
// the settings file while keeping everything else as the player wrote it, the numbers the panel steps through, and
// the territory defenses as the file holds them. German text, for the NGO build.

#include "config.h"

#include <toml++/toml.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ngo_settings
{
namespace detail
{
  // Where a line leaves the TOML parser: inside a multi-line string, or inside brackets opened on earlier lines.
  struct Scan {
    int32_t depth   = 0;
    bool    basic   = false;
    bool    literal = false;

    bool Open() const
    { return depth > 0 || basic || literal; }
  };

  inline std::string_view Trim(std::string_view text)
  {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
      text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
      text.remove_suffix(1);
    return text;
  }

  // Follows one line, without its line break: strings, comments and brackets. Returns where a comment starts on the
  // line, or npos.
  inline size_t ScanLine(std::string_view line, Scan& scan)
  {
    for (size_t i = 0; i < line.size(); ++i) {
      const char c = line[i];
      if (scan.basic) {
        if (c == '\\')
          ++i;
        else if (line.substr(i, 3) == "\"\"\"") {
          scan.basic = false;
          i += 2;
        }
        continue;
      }
      if (scan.literal) {
        if (line.substr(i, 3) == "'''") {
          scan.literal = false;
          i += 2;
        }
        continue;
      }
      if (c == '#')
        return i;
      if (line.substr(i, 3) == "\"\"\"") {
        scan.basic = true;
        i += 2;
      } else if (line.substr(i, 3) == "'''") {
        scan.literal = true;
        i += 2;
      } else if (c == '"') {
        for (++i; i < line.size() && line[i] != '"'; ++i)
          if (line[i] == '\\')
            ++i;
      } else if (c == '\'') {
        for (++i; i < line.size() && line[i] != '\''; ++i) {
        }
      } else if (c == '[' || c == '{') {
        ++scan.depth;
      } else if (c == ']' || c == '}') {
        --scan.depth;
      }
    }
    return std::string_view::npos;
  }

  // "ngo" for a "[ngo]" line, "" for an array of tables ("[[x]]") or anything else.
  inline std::optional<std::string_view> Header(std::string_view line)
  {
    line = Trim(line);
    if (const auto comment = line.find('#'); comment != std::string_view::npos)
      line = Trim(line.substr(0, comment));
    if (line.size() < 3 || line.front() != '[' || line.back() != ']')
      return std::nullopt;
    if (line[1] == '[')
      return std::string_view();
    return Trim(line.substr(1, line.size() - 2));
  }

  // The line sets `key` ("key = ...", the key bare).
  inline bool KeyLine(std::string_view line, std::string_view key)
  {
    line = Trim(line);
    if (!line.starts_with(key))
      return false;
    line = Trim(line.substr(key.size()));
    return !line.empty() && line.front() == '=';
  }

  // The line holds a setting: neither blank, a comment nor a header.
  inline bool ValueLine(std::string_view line)
  {
    line = Trim(line);
    return !line.empty() && line.front() != '#' && line.front() != '[';
  }

  struct Lines {
    std::vector<std::string_view> lines;
    std::string                   newline = "\n";
  };

  // The text's lines without their breaks; "\r\n" when the file uses it.
  inline Lines Split(std::string_view text)
  {
    Lines result;
    if (text.find("\r\n") != std::string_view::npos)
      result.newline = "\r\n";
    while (!text.empty()) {
      const auto end  = text.find('\n');
      auto       line = text.substr(0, end);
      if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
      result.lines.push_back(line);
      if (end == std::string_view::npos)
        break;
      text.remove_prefix(end + 1);
    }
    return result;
  }
} // namespace detail

// `text`, a TOML document, with `key = value` in [section]: the key's lines replaced, a trailing comment on a
// one-line value kept; or the line added after the section's last setting; or the section added at the end. `value`
// is TOML as it should be written, and may span lines ("\n"); the file's own line breaks are kept, and it ends with
// one. Everything else stays as written: comments, order, and the other sections.
inline std::string SetValue(std::string_view text, std::string_view section, std::string_view key,
                            std::string_view value)
{
  using namespace detail;
  const auto split = Split(text);
  const auto& lines = split.lines;
  const auto& nl    = split.newline;

  std::string written;
  for (const char c : value)
    written += c == '\n' ? nl : std::string(1, c);

  Scan                  scan;
  std::string_view      current;
  bool                  in_root = true;
  std::optional<size_t> header, last_value_end, found_begin, found_end;
  size_t                found_comment = std::string_view::npos;
  for (size_t i = 0; i < lines.size(); ++i) {
    const bool top = !scan.Open();
    if (top) {
      if (const auto name = Header(lines[i])) {
        current = *name;
        in_root = false;
        if (current == section && !header)
          header = i;
        ScanLine(lines[i], scan);
        continue;
      }
    }
    const bool here = !in_root && current == section;
    const auto begin = i;
    const auto comment = ScanLine(lines[i], scan);
    // A value that spans lines ends where its brackets or string close.
    while (scan.Open() && i + 1 < lines.size())
      ScanLine(lines[++i], scan);
    if (!top || !here || !ValueLine(lines[begin]))
      continue;
    last_value_end = i;
    if (!found_begin && KeyLine(lines[begin], key)) {
      found_begin   = begin;
      found_end     = i;
      found_comment = begin == i ? comment : std::string_view::npos;
    }
  }

  std::string result;
  const auto  add = [&](std::string_view line) { result.append(line).append(nl); };
  if (found_begin) {
    const auto& first  = lines[*found_begin];
    const auto  indent = first.substr(0, first.find_first_not_of(" \t"));
    std::string line   = std::string(indent) + std::string(key) + " = " + written;
    if (found_comment != std::string_view::npos)
      line += "  " + std::string(first.substr(found_comment));
    for (size_t i = 0; i < lines.size(); ++i) {
      if (i == *found_begin)
        add(line);
      else if (i < *found_begin || i > *found_end)
        add(lines[i]);
    }
  } else if (header) {
    const size_t after = last_value_end.value_or(*header);
    for (size_t i = 0; i < lines.size(); ++i) {
      add(lines[i]);
      if (i == after)
        add(std::string(key) + " = " + written);
    }
  } else {
    for (const auto line : lines)
      add(line);
    if (!lines.empty() && !Trim(lines.back()).empty())
      result += nl;
    add("[" + std::string(section) + "]");
    add(std::string(key) + " = " + written);
  }
  return result;
}

// A TOML basic string.
inline std::string Quoted(std::string_view text)
{
  std::string quoted = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\')
      quoted += '\\';
    if (c == '\n' || c == '\r' || c == '\t')
      continue;
    quoted += c;
  }
  return quoted + "\"";
}

// `value` moved one `step` up (`direction` 1) or down (-1), on the grid of `step`, kept within `min` and `max`.
inline double Step(double value, double step, double min, double max, int32_t direction)
{
  const double moved = std::round(value / step + direction) * step;
  return std::clamp(moved, min, max);
}

// "1.2", "0.25", "7": a TOML number with up to `decimals` decimals and no trailing zeros.
inline std::string TomlNumber(double value, int32_t decimals)
{
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%.*f", decimals, value);
  std::string text = buffer;
  if (text.find('.') != std::string::npos) {
    while (text.back() == '0')
      text.pop_back();
    if (text.back() == '.')
      text += '0';
  }
  return text;
}

// "1,2", "5,0", "7": as the panel shows a number, with a decimal comma and at least `decimals` decimals.
inline std::string ShownNumber(double value, int32_t decimals)
{
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%.*f", decimals, value);
  std::string text = buffer;
  std::replace(text.begin(), text.end(), '.', ',');
  return text;
}

inline constexpr std::string_view kWeekdays[] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};

inline std::string TwoDigits(int32_t value)
{ return (value < 10 ? "0" : "") + std::to_string(value); }

// "Fr 13:00" for a weekly defense; "2026-11-27 13:00" or "27.11. 13:00" for one on a date.
inline std::string DefenseTime(const LoaderDefense& defense)
{
  const auto clock = TwoDigits(defense.hour) + ":" + TwoDigits(defense.minute);
  if (defense.weekday >= 0 && defense.weekday < 7)
    return std::string(kWeekdays[defense.weekday]) + " " + clock;
  if (defense.year > 0)
    return std::to_string(defense.year) + "-" + TwoDigits(defense.month) + "-" + TwoDigits(defense.day) + " " + clock;
  return TwoDigits(defense.day) + "." + TwoDigits(defense.month) + ". " + clock;
}

// The day as the panel shows it: "Fr", or "27.11." for a defense on a date.
inline std::string DefenseDay(const LoaderDefense& defense)
{
  if (defense.weekday >= 0 && defense.weekday < 7)
    return std::string(kWeekdays[defense.weekday]);
  return TwoDigits(defense.day) + "." + TwoDigits(defense.month) + ".";
}

// loader_defenses as the file holds it: one inline table per line, "[]" without any.
inline std::string DefenseList(const std::vector<LoaderDefense>& defenses)
{
  if (defenses.empty())
    return "[]";
  std::string list = "[\n";
  for (const auto& defense : defenses) {
    list += "  { system = " + Quoted(defense.system);
    if (defense.level > 0)
      list += ", level = " + std::to_string(defense.level);
    list += ", time = " + Quoted(DefenseTime(defense)) + " },\n";
  }
  return list + "]";
}

// The next or previous weekday; a defense on a date keeps its date.
inline void ShiftDay(LoaderDefense& defense, int32_t direction)
{
  if (defense.weekday >= 0)
    defense.weekday = (defense.weekday + direction + 7) % 7;
}

// The time moved by `minutes` within its day, onto the grid of `minutes`.
inline void ShiftTime(LoaderDefense& defense, int32_t minutes)
{
  const int32_t step  = std::abs(minutes);
  int32_t       total = (defense.hour * 60 + defense.minute) / step * step;
  if (minutes < 0 && (defense.hour * 60 + defense.minute) % step != 0)
    total += step;
  total          = ((total + minutes) % (24 * 60) + 24 * 60) % (24 * 60);
  defense.hour   = total / 60;
  defense.minute = total % 60;
}

// [ngo] fleet_notifications as the file holds it.
inline std::string NotificationList(const FleetNotifications& wanted)
{
  std::string list;
  const auto  add = [&](bool on, const char* name) {
    if (on)
      list += (list.empty() ? "" : ", ") + std::string(name);
  };
  add(wanted.repaired, "repair");
  add(wanted.arrived, "arrived");
  add(wanted.cargo_full, "cargo_full");
  add(wanted.mining_done, "mining_done");
  add(wanted.destroyed, "destroyed");
  add(wanted.protected_cargo, "protected_cargo");
  add(wanted.building, "building");
  add(wanted.research, "research");
  add(wanted.ship_built, "ship_built");
  add(wanted.ship_tier_up, "ship_tier_up");
  add(wanted.away_team, "away_team");
  return list;
}

// "30 und 10 Min vorher", "keine".
inline std::string ReminderText(const std::vector<int32_t>& minutes)
{
  if (minutes.empty())
    return "keine";
  std::string text;
  for (size_t i = 0; i < minutes.size(); ++i)
    text += (i == 0 ? "" : i + 1 == minutes.size() ? " und " : ", ") + std::to_string(minutes[i]);
  return text + " Min vorher";
}

// How many days an announcement posted at `posted` is still shown: at least 1 while it is.
inline int32_t DaysLeft(int64_t posted, int64_t now, int32_t max_days)
{
  const int64_t left = posted + static_cast<int64_t>(max_days) * 24 * 3600 - now;
  return left <= 0 ? 0 : static_cast<int32_t>((left + 24 * 3600 - 1) / (24 * 3600));
}
// The sync target for next.spocks.club, as the settings file has it.
struct SpocksTarget {
  // Its table under [sync.targets].
  std::string name = std::string(kSpocksTarget);
  // The file has the table with the next.spocks.club url; otherwise the url is written with the token.
  bool has_url   = false;
  bool has_token = false;

  static constexpr std::string_view kSpocksTarget = "nextspocksclub";
  static constexpr std::string_view kSpocksUrl    = "https://next.spocks.club/sync/ingress/";
};

namespace detail
{
  // A table name the panel can write into: a bare TOML key, so its header is plain "[sync.targets.<name>]".
  inline bool BareKey(std::string_view name)
  {
    return !name.empty() && std::ranges::all_of(name, [](char c) {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
  }
} // namespace detail

// Where the panel puts the next.spocks.club token: a target the player already has for that server, one with a token
// first, so nothing syncs twice. Otherwise the built-in name.
inline SpocksTarget FindSpocksTarget(const toml::table& file)
{
  SpocksTarget found;
  const auto*  targets = file["sync"]["targets"].as_table();
  if (!targets)
    return found;
  for (const auto& [key, node] : *targets) {
    const auto* values = node.as_table();
    const auto  url    = values ? (*values)["url"].value<std::string>() : std::nullopt;
    const auto  name   = std::string_view(key.str());
    if (!url || url->find("next.spocks.club") == std::string::npos || !detail::BareKey(name))
      continue;
    const auto token     = (*values)["token"].value<std::string>();
    const bool has_token = token && !token->empty();
    if (!found.has_url || (has_token && !found.has_token))
      found = {std::string(name), true, has_token};
  }
  return found;
}

// The [sync] layout of a settings file for the log: how often [sync] and [sync.targets] head a section, the names of
// the target sections, and whether targets are set as keys (an inline table or dotted keys), which the panel cannot
// add a section to. Only names, never values, so no token reaches the log.
inline std::string SyncLayout(std::string_view text)
{
  using namespace detail;
  int32_t          sync_headers = 0, targets_headers = 0;
  bool             keyed = false;
  std::string      names;
  std::string_view current;
  bool             in_root = true;
  Scan             scan;
  const auto       split = Split(text);
  for (const auto line : split.lines) {
    const bool top = !scan.Open();
    ScanLine(line, scan);
    if (!top)
      continue;
    if (const auto name = Header(line)) {
      current = *name;
      in_root = false;
      sync_headers += current == "sync";
      targets_headers += current == "sync.targets";
      if (current.starts_with("sync.targets.")) {
        auto target = current.substr(13);
        names += (names.empty() ? "" : ", ") + std::string(target.substr(0, 40));
      }
      continue;
    }
    if (!ValueLine(line))
      continue;
    const auto value = Trim(line);
    if ((in_root && (KeyLine(value, "sync") || value.starts_with("sync.")))
        || (!in_root && current == "sync" && (KeyLine(value, "targets") || value.starts_with("targets.")))
        || (!in_root && current == "sync.targets"))
      keyed = true;
  }
  return "[sync] " + std::to_string(sync_headers) + ", [sync.targets] " + std::to_string(targets_headers)
         + ", target sections: "
         + (names.empty() ? std::string("none") : names) + "; targets as keys: " + (keyed ? "yes" : "no");
}

// Why the panel could not place the sync token: `log` in English for the log, `status` in German for the panel.
// Neither holds the token.
struct TokenProblem {
  std::string log;
  std::string status;
};

// Why `written`, the settings text `before` with the token set in [section], does not hold `token` there: `before`
// already does not parse, the edit breaks the file, or the token ends up elsewhere.
inline TokenProblem DiagnoseToken(std::string_view before, std::string_view written, std::string_view section)
{
  const auto at = [](const toml::parse_error& error) { return std::to_string(error.source().begin.line); };
  try {
    (void)toml::parse(before);
  } catch (const toml::parse_error& error) {
    return {"the settings file does not parse at line " + at(error) + ", column "
                + std::to_string(error.source().begin.column) + ", before the edit",
            "Einstellungsdatei hat einen Fehler in Zeile " + at(error) + " – bitte dort prüfen"};
  }
  const auto manual = "Token bitte von Hand unter [" + std::string(section) + "] eintragen";
  try {
    (void)toml::parse(written);
  } catch (const toml::parse_error& error) {
    return {"the edit would break the file at line " + at(error) + "; the [sync] layout is one the panel cannot edit",
            "[sync] ist anders aufgebaut – " + manual};
  }
  return {"the token did not land in [" + std::string(section) + "]", "Token landete woanders – " + manual};
}

// Pasted text that can be a sync token: printable, without spaces or quotes, of a sensible length.
inline bool PlausibleToken(std::string_view token)
{
  return token.size() >= 8 && token.size() <= 256
         && std::ranges::all_of(token, [](char c) { return c > ' ' && c < 127 && c != '"' && c != '\\'; });
}
} // namespace ngo_settings
