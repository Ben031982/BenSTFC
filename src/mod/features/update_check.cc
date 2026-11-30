// [ngo] update_check: at game start and every few hours, asks GitHub for the NGO fork's latest release and whether it
// has commits this build lacks. A newer release shows in the settings panel (ALT-E), with a button to its page, and as
// a loading screen tip. Two requests to api.github.com, nothing of the player's sent along, nothing downloaded. Local
// builds, which carry no commit, never check.

#include "config.h"
#include "features/features.h"
#include "features/update_check.h"
#include "version.h"

#include <cpr/cpr.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <chrono>
#include <exception>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace
{
constexpr auto kUpdateCheckEvery = std::chrono::hours(6);

// Shared with the check's thread, which may still run during static teardown, so it is never destroyed.
struct UpdateCheckState {
  std::mutex                             mutex;
  std::optional<update_check::Release>   release;
  bool                                   running = false;
};
auto& update_check_state = *new UpdateCheckState;
// Game thread only: when to look again, and whether the setting was on at the last frame.
std::chrono::steady_clock::time_point update_check_next;
bool                                  update_check_was_on = false;

std::optional<nlohmann::json> UpdateCheckGet(const std::string& url)
{
  cpr::Session http;
  http.SetUrl(cpr::Url{url});
  http.SetUserAgent("stfc community mod " VER_FILE_VERSION_STR " (libcurl/" LIBCURL_VERSION ")");
  http.SetHeader({{"Accept", "application/vnd.github+json"}});
  http.SetConnectTimeout(cpr::ConnectTimeout{5'000});
  http.SetTimeout(cpr::Timeout{15'000});
  const auto response = http.Get();
  if (response.error || response.status_code != 200) {
    spdlog::info("[UpdateCheck] GitHub answered {}{}", response.status_code,
                 response.error ? " (" + response.error.message + ")" : std::string());
    return std::nullopt;
  }
  auto parsed = nlohmann::json::parse(response.text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
    return std::nullopt;
  return parsed;
}

std::string UpdateCheckText(const nlohmann::json& object, const char* key)
{
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

// On its own thread. A check that fails keeps what the last one found.
void RunUpdateCheck()
{
  std::optional<std::optional<update_check::Release>> checked;
  try {
    const auto latest = UpdateCheckGet(std::string("https://api.github.com/repos/")
                                       + std::string(update_check::kRepository) + "/releases/latest");
    const auto tag    = latest ? UpdateCheckText(*latest, "tag_name") : std::string();
    if (update_check::PlainTag(tag)) {
      const auto compare = UpdateCheckGet(std::string("https://api.github.com/repos/")
                                          + std::string(update_check::kRepository) + "/compare/" VERSION_COMMIT_HASH
                                          + "..." + tag);
      const auto status  = compare ? UpdateCheckText(*compare, "status") : std::string();
      if (!status.empty()) {
        spdlog::info("[UpdateCheck] latest NGO release {}, this build {}: {}", tag, VERSION_COMMIT_HASH, status);
        // Engaged and empty: checked, nothing newer.
        checked.emplace();
        if (update_check::ReleaseIsNewer(status))
          *checked = update_check::Release{tag, update_check::ReleasePage(UpdateCheckText(*latest, "html_url"))};
      }
    }
  } catch (const std::exception& error) {
    spdlog::warn("[UpdateCheck] the check failed: {}", error.what());
  }

  std::lock_guard lock(update_check_state.mutex);
  if (checked)
    update_check_state.release = std::move(*checked);
  update_check_state.running = false;
}

void StartUpdateCheck()
{
  if (!update_check::StampedCommit(VERSION_COMMIT_HASH))
    return;
  {
    std::lock_guard lock(update_check_state.mutex);
    if (std::exchange(update_check_state.running, true))
      return;
  }
  try {
    std::thread(RunUpdateCheck).detach();
  } catch (const std::exception& error) {
    spdlog::warn("[UpdateCheck] could not start the check: {}", error.what());
    std::lock_guard lock(update_check_state.mutex);
    update_check_state.running = false;
  }
}

bool InstallUpdateCheck()
{
  if (!update_check::StampedCommit(VERSION_COMMIT_HASH))
    spdlog::info("[UpdateCheck] a local build without a commit; not looking for NGO releases");
  // Early, so the first loading screens can already tell.
  update_check_next   = std::chrono::steady_clock::now() + kUpdateCheckEvery;
  update_check_was_on = Config::Get().ui.update_check;
  if (update_check_was_on)
    StartUpdateCheck();
  return true;
}

void UpdateCheckFrame()
{
  // Switched on in the panel or the file: look at once.
  const bool on = Config::Get().ui.update_check;
  if (on && !std::exchange(update_check_was_on, on))
    update_check_next = {};
  update_check_was_on = on;
  if (!on)
    return;
  static Throttle throttle(std::chrono::seconds(10));
  if (!throttle.Due())
    return;
  if (const auto now = std::chrono::steady_clock::now(); now >= update_check_next) {
    update_check_next = now + kUpdateCheckEvery;
    StartUpdateCheck();
  }
}
} // namespace

std::optional<update_check::Release> AvailableUpdate()
{
  if (!Config::Get().ui.update_check)
    return std::nullopt;
  std::lock_guard lock(update_check_state.mutex);
  return update_check_state.release;
}

std::optional<std::string> UpdateTip(bool rich)
{
  const auto release = AvailableUpdate();
  return release ? std::optional(update_check::TipText(*release, rich)) : std::nullopt;
}

const Feature kUpdateCheck{"UpdateCheck", nullptr, InstallUpdateCheck, UpdateCheckFrame};
