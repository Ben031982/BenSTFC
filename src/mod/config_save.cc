// Preserving settings-file replacement from the 2.x editor. Stage beside the file and recheck before publishing.
#include "config_save.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <format>
#include <fstream>
#include <mutex>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <toml++/toml.h>
#include <vector>
#if _WIN32
#include <Windows.h>
#endif

std::string ReadConfigText(const std::filesystem::path& path)
{
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    throw std::runtime_error("could not open config file");
  }
  std::string text;
  char        buffer[8192];
  while (input.read(buffer, sizeof(buffer)) || input.gcount()) {
    text.append(buffer, static_cast<std::size_t>(input.gcount()));
  }
  if (!input.eof() || input.bad()) {
    throw std::runtime_error("could not read config file");
  }
  return text;
}

namespace
{
constexpr std::string_view kConfigBackupFolder = "community_patch_backups";
constexpr std::size_t      kConfigBackupCount  = 5;

// What the mod last wrote itself, so its own changes are told from the player's.
struct ConfigOwnWrite {
  std::mutex            lock;
  std::filesystem::path path;
  std::string           text;
};
auto& config_own_write = *new ConfigOwnWrite;

// "<settings>_2026-12-22_094312.toml"; any other file in the folder is left alone.
bool IsConfigBackup(const std::filesystem::path& file, const std::filesystem::path& config)
{
  constexpr std::string_view kShape = "_0000-00-00_000000";
  const auto                 stem   = file.stem().native();
  const auto                 own    = config.stem().native();
  return file.extension() == config.extension() && stem.size() == own.size() + kShape.size() && stem.starts_with(own)
         && std::ranges::equal(kShape, stem.substr(own.size()), [](char shape, auto c) {
              return shape == '0' ? c >= '0' && c <= '9' : c == static_cast<decltype(c)>(shape);
            });
}

std::filesystem::path ConfigBackupName(const std::filesystem::path& config, std::chrono::system_clock::time_point at)
{
  const auto time = std::chrono::system_clock::to_time_t(at);
  std::tm    local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  auto name = config.stem();
  name += std::format("_{:04}-{:02}-{:02}_{:02}{:02}{:02}", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                      local.tm_hour, local.tm_min, local.tm_sec);
  name += config.extension();
  return name;
}

bool ConfigBackupHolds(const std::filesystem::path& backup, std::string_view text)
{
  try {
    return ReadConfigText(backup) == text;
  } catch (const std::exception&) {
    return false;
  }
}

void KeepConfigBackup(const std::filesystem::path& path, std::string_view text)
{
  try {
    if (toml::parse(text).empty())
      return;
  } catch (const toml::parse_error&) {
    spdlog::warn("the settings file does not parse, so no backup is made of it");
    return;
  }

  const auto folder = path.parent_path() / kConfigBackupFolder;
  std::filesystem::create_directories(folder);
  std::vector<std::filesystem::path> kept;
  for (const auto& entry : std::filesystem::directory_iterator(folder))
    if (entry.is_regular_file() && IsConfigBackup(entry.path(), path))
      kept.push_back(entry.path());
  // By age, not by name: local time repeats an hour when the clocks go back.
  std::ranges::sort(kept, {}, [](const std::filesystem::path& old) { return std::filesystem::last_write_time(old); });
  if (!kept.empty() && ConfigBackupHolds(kept.back(), text))
    return;

  auto at     = std::chrono::system_clock::now();
  auto backup = folder / ConfigBackupName(path, at);
  while (std::filesystem::exists(backup))
    backup = folder / ConfigBackupName(path, at += std::chrono::seconds(1));

  // Written beside it and renamed, so a crash never leaves half a backup behind.
  auto temporary = folder / path.stem();
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (!out)
      throw std::runtime_error("could not write the backup");
  }
#if !_WIN32
  // The backup holds the same sync tokens as the settings file.
  std::filesystem::permissions(temporary, std::filesystem::status(path).permissions());
#endif
  std::filesystem::rename(temporary, backup);

  // Only now that the new state is safe: older copies of the same state go, then the oldest beyond the limit.
  std::error_code ignored;
  std::erase_if(kept, [&](const std::filesystem::path& old) {
    return ConfigBackupHolds(old, text) && std::filesystem::remove(old, ignored);
  });
  for (std::size_t i = 0; i + kConfigBackupCount <= kept.size(); ++i)
    std::filesystem::remove(kept[i], ignored);
  spdlog::info("backed up the settings file to {}", kConfigBackupFolder);
}
} // namespace

void BackUpConfigText(const std::filesystem::path& path, std::string_view text, std::string_view next) noexcept
{
  try {
    const std::scoped_lock guard(config_own_write.lock);
    if (config_own_write.path != path || config_own_write.text != text)
      KeepConfigBackup(path, text);
    if (!next.empty()) {
      config_own_write.path = path;
      config_own_write.text = next;
    }
  } catch (const std::exception& error) {
    spdlog::warn("could not back up the settings file: {}", error.what());
  }
}

void BackUpConfigFile(const std::filesystem::path& path) noexcept
{
  try {
    BackUpConfigText(path, ReadConfigText(path));
  } catch (const std::exception& error) {
    spdlog::warn("could not back up the settings file: {}", error.what());
  }
}

#if _WIN32
bool RestoreConfigBackupIfMissing(const std::filesystem::path& destination, const std::filesystem::path& backup,
                                  std::string_view expected)
{
  try {
    // MoveFileW refuses an existing destination, including one an editor has just created.
    return ReadConfigText(backup) == expected && MoveFileW(backup.c_str(), destination.c_str());
  } catch (const std::exception&) {
    return false;
  }
}
#endif

bool ReplaceConfigText(const std::filesystem::path& path, std::string_view bytes, std::string_view expected)
{
  (void)toml::parse(bytes);
  BackUpConfigText(path, expected, bytes);

  // Follow existing symlinks as the former ofstream save did. A sibling stays on
  // the same filesystem. Exclusive creation avoids truncating another save's file.
  const auto                             destination = std::filesystem::weakly_canonical(path);
  static std::atomic<unsigned long long> sequence{0};
  auto                                   temporary = destination;
  temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-"
               + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));

  // C11 exclusive creation avoids depending on newer libc++ fstream runtime
  // support on our minimum supported macOS version.
#if _WIN32
  std::FILE* file = nullptr;
  _wfopen_s(&file, temporary.c_str(), L"wbx");
#else
  auto* file = std::fopen(temporary.c_str(), "wbx");
#endif
  if (!file) {
    throw std::system_error(errno, std::generic_category(), "could not create temporary config file");
  }

  bool replacing = false;
  try {
    if (std::fwrite(bytes.data(), 1, bytes.size(), file) != bytes.size()) {
      throw std::system_error(errno, std::generic_category(), "could not write temporary config file");
    }
    const auto closed = std::fclose(file); // Includes flushing; failure prevents replacement.
    file              = nullptr;
    if (closed != 0) {
      throw std::system_error(errno, std::generic_category(), "could not close temporary config file");
    }
    // Recheck after staging, immediately before commit. Another editor can still
    // race the native replacement; arbitrary external editors do not share our lock.
    if (ReadConfigText(path) != expected) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      return false;
    }
#if _WIN32
    // Let Windows retain the existing file's permissions and streams. A backup
    // protects the old contents in ReplaceFile's documented partial-failure cases.
    auto backup = temporary;
    backup += ".bak";
    if (!ReplaceFileW(destination.c_str(), temporary.c_str(), backup.c_str(), 0, nullptr, nullptr)) {
      const auto error = GetLastError();
      replacing = error == ERROR_UNABLE_TO_MOVE_REPLACEMENT || error == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2;
      if (error == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2) {
        // Windows moved the original to the backup name before failing to publish the replacement.
        const auto restored = RestoreConfigBackupIfMissing(destination, backup, expected);
        throw std::filesystem::filesystem_error(
            restored ? "config replacement failed; original file restored"
                     : "config replacement failed; original backup was retained for recovery",
            backup, destination, std::error_code(error, std::system_category()));
      }
      throw std::filesystem::filesystem_error(
          replacing ? "config replacement failed; retain temporary/backup for recovery" : "config replacement failed",
          temporary, destination, std::error_code(error, std::system_category()));
    }
    std::error_code ignored;
    std::filesystem::remove(backup, ignored);
#else
    // Preserve ordinary permission bits when replacing an existing config.
    std::filesystem::permissions(temporary, std::filesystem::status(destination).permissions());
    std::filesystem::rename(temporary, destination);
#endif
  } catch (...) {
    if (file) {
      std::fclose(file);
    }
    std::error_code ignored;
    if (!replacing) {
      std::filesystem::remove(temporary, ignored);
    }
    throw;
  }
  return true;
}
