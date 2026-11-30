#include "ngo_settings_file.h"

#include "embedded_ngo_settings.h"
#include "file.h"

#include <spdlog/spdlog.h>

#include <filesystem>
#include <fstream>
#include <system_error>

bool CreateNgoSettingsFile()
{
  const auto      path = File::Path(File::Config(), true);
  std::error_code error;
  if (std::filesystem::exists(path, error) || error)
    return false;

  // Written beside it and renamed, so a crash never leaves half a settings file behind.
  auto temporary = path;
  temporary += ".ngo-tmp";
  bool written = false;
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(g_embeddedNgoSettings),
              static_cast<std::streamsize>(g_embeddedNgoSettings_SIZE));
    written = static_cast<bool>(out);
  }
  if (written)
    std::filesystem::rename(temporary, path, error);
  if (!written || error) {
    std::filesystem::remove(temporary, error);
    spdlog::warn("could not create {} from the NGO settings; starting from the defaults", File::Config());
    return false;
  }
  spdlog::info("created {} from the NGO settings", File::Config());
  return true;
}
