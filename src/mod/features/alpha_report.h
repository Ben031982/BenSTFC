#pragma once

// The alpha's error report ("Fehlerbericht"): what may leave the PC, and the ZIP file it goes into. Built with -Dalpha
// only; alpha_report.cc collects the files. The report holds no sync section, no token and no chat text.

#include <toml++/toml.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace alpha_report
{
struct Entry {
  std::string name;
  std::string data;
};

namespace detail
{
  inline std::string Lower(std::string_view text)
  {
    std::string lower(text);
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
  }

  // A key whose value is an access key or leads to somebody's server.
  inline bool SecretKey(std::string_view key)
  {
    const auto lower = Lower(key);
    return std::ranges::any_of(std::array{"token", "secret", "password", "proxy", "url", "api_key"},
                               [&](const char* word) { return lower.contains(word); });
  }

  // Every text under `node`, long enough not to be part of an ordinary word.
  inline void Texts(const toml::node& node, std::vector<std::string>& texts)
  {
    if (const auto* text = node.as_string()) {
      if (text->get().size() >= 8)
        texts.push_back(text->get());
    } else if (const auto* table = node.as_table()) {
      for (const auto& [key, value] : *table)
        Texts(value, texts);
    } else if (const auto* array = node.as_array()) {
      for (const auto& value : *array)
        Texts(value, texts);
    }
  }

  inline void Clean(toml::table& table)
  {
    std::vector<std::string> gone;
    for (auto&& [key, value] : table) {
      if (SecretKey(key.str()))
        gone.emplace_back(key.str());
      else if (auto* inner = value.as_table())
        Clean(*inner);
      else if (auto* array = value.as_array())
        for (auto& item : *array)
          if (auto* row = item.as_table())
            Clean(*row);
    }
    for (const auto& key : gone)
      table.erase(key);
  }

  inline void Replace(std::string& text, std::string_view from, std::string_view to)
  {
    if (from.empty())
      return;
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
      text.replace(at, from.size(), to);
  }

  inline void Put(std::string& out, uint32_t value, int bytes)
  {
    for (int i = 0; i < bytes; ++i)
      out += static_cast<char>(value >> (8 * i) & 0xFF);
  }

  inline std::string Deflate(const std::string& data)
  {
    z_stream stream{};
    // Raw, as ZIP files hold it.
    if (deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
      throw std::runtime_error("deflateInit2 failed");
    std::string out(deflateBound(&stream, static_cast<uLong>(data.size())), '\0');
    stream.next_in   = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    stream.avail_in  = static_cast<uInt>(data.size());
    stream.next_out  = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    const int result = deflate(&stream, Z_FINISH);
    out.resize(stream.total_out);
    deflateEnd(&stream);
    if (result != Z_STREAM_END)
      throw std::runtime_error("deflate failed");
    return out;
  }
} // namespace detail

// The settings without the sync section and without anything named like an access key; nothing when they do not parse,
// as then it is not known what is one.
inline std::optional<std::string> CleanSettings(std::string_view text)
{
  try {
    toml::table table = toml::parse(text);
    std::vector<std::string> gone;
    for (auto&& [key, value] : table)
      if (detail::Lower(key.str()).starts_with("sync"))
        gone.emplace_back(key.str());
    for (const auto& key : gone)
      table.erase(key);
    detail::Clean(table);
    std::ostringstream out;
    out << "# Ohne [sync]: Token und Adressen kommen nicht in den Fehlerbericht.\n" << table << "\n";
    return out.str();
  } catch (const toml::parse_error&) {
    return std::nullopt;
  }
}

// Every text of the settings' sync section, to take out of the logs should one hold it.
inline std::vector<std::string> Secrets(std::string_view settings)
{
  std::vector<std::string> texts;
  try {
    const toml::table table = toml::parse(settings);
    for (auto&& [key, value] : table)
      if (detail::Lower(key.str()).starts_with("sync"))
        detail::Texts(value, texts);
  } catch (const toml::parse_error&) {
  }
  // The longest first, so none leaves the rest of another behind.
  std::ranges::sort(texts, [](const auto& a, const auto& b) { return a.size() > b.size(); });
  return texts;
}

// `text` without the secrets and the Windows user's folder.
inline std::string Redact(std::string text, const std::vector<std::string>& secrets, std::string_view home)
{
  for (const auto& secret : secrets)
    detail::Replace(text, secret, "[entfernt]");
  detail::Replace(text, home, "%USERPROFILE%");
  return text;
}

// What the tester wrote, as plain lines: one kind of line break, no other control characters, nothing blank around it.
// Empty when nothing was written.
inline std::string Description(std::string_view typed)
{
  std::string out;
  for (size_t i = 0; i < typed.size(); ++i) {
    const char c = typed[i];
    // The game's text field uses \v for a line broken with Shift.
    if (c == '\v' || c == '\n' || (c == '\r' && (i + 1 == typed.size() || typed[i + 1] != '\n')))
      out += '\n';
    else if (c == '\t')
      out += ' ';
    else if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F)
      out += c;
  }
  const auto first = out.find_first_not_of(" \n");
  if (first == std::string::npos)
    return {};
  return out.substr(first, out.find_last_not_of(" \n") - first + 1);
}

// A log without what must not leave the PC: entries about tokens and the sync settings, announcements (their text is
// from alliance chat), the secrets anywhere else, and the Windows user's folder.
inline std::string CleanLog(std::string_view log, const std::vector<std::string>& secrets, std::string_view home)
{
  std::string out;
  out.reserve(log.size());
  bool keep = true;
  while (!log.empty()) {
    const auto end  = log.find('\n');
    const auto line = log.substr(0, end == std::string_view::npos ? log.size() : end + 1);
    log.remove_prefix(line.size());
    // "[2026-12-22 ..." starts an entry; the lines after it belong to it.
    if (line.starts_with("[20")) {
      const auto lower = detail::Lower(line);
      keep = !lower.contains("token") && !lower.contains("config sync") && !lower.contains("[announcements]");
    }
    if (keep)
      out += line;
  }
  return Redact(std::move(out), secrets, home);
}

// The end of `text` from a line's start, at most `limit` bytes.
inline std::string_view Tail(std::string_view text, size_t limit)
{
  if (text.size() <= limit)
    return text;
  text.remove_prefix(text.size() - limit);
  const auto line = text.find('\n');
  return line == std::string_view::npos ? text : text.substr(line + 1);
}

// A ZIP file of `entries`, dated `time`. Throws when one cannot be packed.
inline std::string Zip(const std::vector<Entry>& entries, const std::tm& time)
{
  const auto clock = static_cast<uint32_t>(time.tm_hour << 11 | time.tm_min << 5 | time.tm_sec / 2);
  const auto date  = static_cast<uint32_t>((time.tm_year - 80) << 9 | (time.tm_mon + 1) << 5 | time.tm_mday);
  std::string out;
  std::string directory;
  for (const auto& entry : entries) {
    const auto  packed = detail::Deflate(entry.data);
    const auto  offset = static_cast<uint32_t>(out.size());
    std::string head;
    // Version 2.0, names in UTF-8, deflated.
    detail::Put(head, 20, 2);
    detail::Put(head, 0x0800, 2);
    detail::Put(head, 8, 2);
    detail::Put(head, clock, 2);
    detail::Put(head, date, 2);
    detail::Put(head,
                static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(entry.data.data()),
                                            static_cast<uInt>(entry.data.size()))),
                4);
    detail::Put(head, static_cast<uint32_t>(packed.size()), 4);
    detail::Put(head, static_cast<uint32_t>(entry.data.size()), 4);
    detail::Put(head, static_cast<uint32_t>(entry.name.size()), 2);
    detail::Put(head, 0, 2);
    detail::Put(out, 0x04034B50, 4);
    out += head + entry.name + packed;
    detail::Put(directory, 0x02014B50, 4);
    detail::Put(directory, 20, 2);
    directory += head;
    // No comment, disk 0, no attributes.
    detail::Put(directory, 0, 2);
    detail::Put(directory, 0, 2);
    detail::Put(directory, 0, 2);
    detail::Put(directory, 0, 4);
    detail::Put(directory, offset, 4);
    directory += entry.name;
  }
  const auto start = static_cast<uint32_t>(out.size());
  out += directory;
  detail::Put(out, 0x06054B50, 4);
  detail::Put(out, 0, 4);
  detail::Put(out, static_cast<uint32_t>(entries.size()), 2);
  detail::Put(out, static_cast<uint32_t>(entries.size()), 2);
  detail::Put(out, static_cast<uint32_t>(directory.size()), 4);
  detail::Put(out, start, 4);
  detail::Put(out, 0, 2);
  return out;
}

// A clicked button's label for the log: on one line, without tags, at most `limit` bytes.
inline std::string Label(std::string_view text, size_t limit = 60)
{
  std::string out;
  bool        tag = false;
  for (const char c : text) {
    if (c == '<')
      tag = true;
    if (!tag)
      out += c == '\n' || c == '\r' ? ' ' : c;
    if (c == '>')
      tag = false;
  }
  if (out.size() > limit) {
    // Not inside a letter of several bytes.
    while (limit > 0 && (static_cast<unsigned char>(out[limit]) & 0xC0) == 0x80)
      --limit;
    out.resize(limit);
  }
  return out;
}
} // namespace alpha_report
