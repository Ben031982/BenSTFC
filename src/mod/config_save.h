#pragma once

#include <filesystem>
#include <string>
#include <string_view>

std::string ReadConfigText(const std::filesystem::path& path);
bool        ReplaceConfigText(const std::filesystem::path& path, std::string_view bytes, std::string_view expected);

// Keeps `text`, the settings file's contents, in community_patch_backups beside the file: the last five different
// states, named by date and time. Called at game start and before the mod replaces the file with `next`. What the mod
// wrote itself is not kept again on every click, and a broken or empty file never pushes out a good state. Never
// throws: a failed backup is logged and must not stop the game or a save.
void BackUpConfigText(const std::filesystem::path& path, std::string_view text, std::string_view next = {}) noexcept;
void BackUpConfigFile(const std::filesystem::path& path) noexcept;
#if _WIN32
bool RestoreConfigBackupIfMissing(const std::filesystem::path& destination, const std::filesystem::path& backup,
                                  std::string_view expected);
#endif
