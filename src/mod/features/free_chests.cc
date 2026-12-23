// [ngo] free_chests: a Windows notification when free chests can be collected in the shop. It reads the shop offers
// the game receives by itself at game start and after a purchase, which say for each chest when its lock ends, and
// asks the server for nothing; collecting stays with the player. Chests with a short lock are left out, see
// free_chests.h. Real money offers are of another category and name no cost at all.

#include "features/free_chests.h"
#include "config.h"
#include "features/briefing.h"
#include "features/features.h"
#include "file.h"

#include "game/inventory.h"
#include "game/server.h"

#include <Digit.PrimePlatform.Content.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <toml++/toml.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
constexpr std::string_view kFreeChestsFile     = "community_patch_free_chests.toml";
constexpr std::string_view kFreeChestsCategory = "chests";
// Bundle.category (field 8) holding "chests", as it stands in the answer: only answers with it are copied and parsed.
constexpr std::string_view kFreeChestsWire = "\x42\x06\x63hests";
// The shop answers only once the player is loaded.
constexpr auto kFreeChestsStartDelay = std::chrono::seconds(90);

// Shop answers the response hook copied out, for the frame to read. The hook may run off the game thread.
auto& free_chests_mutex   = *new std::mutex;
auto& free_chests_pending = *new std::vector<std::vector<uint8_t>>;

// Game thread only.
auto& free_chests_watch  = *new free_chests::Watch;
bool  free_chests_loaded = false;

void FreeChestsLoad()
{
  free_chests_loaded   = true;
  const auto      path = File::Path(kFreeChestsFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return;
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name = path.u8string();
    const auto file = toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
    if (const auto* ids = file["long_locked"].as_array())
      for (const auto& id : *ids)
        if (const auto value = id.value<int64_t>())
          free_chests_watch.long_locked.insert(*value);
  } catch (const std::exception& exception) {
    spdlog::warn("[FreeChests] could not read {}: {}; learning the chests again", kFreeChestsFile, exception.what());
  }
}

void FreeChestsSave()
{
  const auto path      = File::Path(kFreeChestsFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << "# Gratis-Truhen im Shop, die länger als 30 Minuten gesperrt sind (NGO-Mod), nur auf diesem PC. Nur diese\n"
         << "# werden gemeldet. Die Mod schreibt diese Datei selbst.\nlong_locked = [\n";
    for (const auto id : free_chests_watch.long_locked)
      file << "  " << id << ",\n";
    file << "]\n";
    file.close();
    if (!file) {
      spdlog::warn("[FreeChests] could not write {}", kFreeChestsFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[FreeChests] could not replace {}: {}", kFreeChestsFile, error.message());
}

// A chest that names a cost of nothing and asks for nothing else.
bool FreeChestsIsFree(const Digit::PrimePlatform::Content::Bundle& bundle)
{
  if (bundle.category() != kFreeChestsCategory || bundle.cost().empty() || !bundle.requirements().empty()
      || bundle.ischainedoffer())
    return false;
  return std::ranges::all_of(bundle.cost(), [](const auto& entry) {
    return !entry.cost_().empty() && std::ranges::all_of(entry.cost_(), [](const auto& resource) {
      return resource.amount() == 0 && resource.amountulong() == 0;
    });
  });
}

void FreeChestsRead(const std::vector<uint8_t>& bytes)
{
  Digit::PrimePlatform::Content::Bundles offers;
  if (!offers.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    spdlog::warn("[FreeChests] shop offers do not parse ({} bytes)", bytes.size());
    return;
  }
  std::vector<free_chests::Chest> chests;
  for (const auto& bundle : offers.bundles_()) {
    if (!FreeChestsIsFree(bundle))
      continue;
    const auto& details = bundle.offerdetails();
    chests.push_back({.id    = bundle.bundleid(),
                      .uses  = details.validcount(),
                      .from  = static_cast<std::time_t>(details.validfromtimestamp().seconds()),
                      .until = static_cast<std::time_t>(details.validuntiltimestamp().seconds())});
  }
  if (chests.empty())
    return;
  if (!free_chests_loaded)
    FreeChestsLoad();
  const auto now = std::time(nullptr);
  if (free_chests_watch.Take(chests, now))
    FreeChestsSave();
  const auto open = std::ranges::count_if(chests, [&](const auto& chest) { return free_chests::Free(chest, now); });
  spdlog::info("[FreeChests] {} free chests in the shop, {} open now, {} of those with a long lock; {} known by now",
               chests.size(), open, free_chests_watch.Ready(now).size(), free_chests_watch.long_locked.size());
}

void FreeChests_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                           ServiceResponse* service_response, MethodInfo* method)
{
  auto* platform = service_response ? service_response->As<PlatformServiceResponse>() : nullptr;
  if (platform)
    for (auto* group : il2cpp::Items(platform->EntityGroups())) {
      auto* bytes = group && group->Type() == PlatformEntityGroup::Kind::StoreOffers ? group->Group() : nullptr;
      if (!bytes)
        continue;
      const auto             span = bytes->Span();
      const std::string_view text(reinterpret_cast<const char*>(span.data()), span.size());
      if (!text.contains(kFreeChestsWire))
        continue;
      std::scoped_lock lock(free_chests_mutex);
      free_chests_pending.emplace_back(span.begin(), span.end());
    }
  return original(_this, parsing_context, service_response, method);
}

void FreeChestsNotify(std::time_t now)
{
  auto ready = free_chests_watch.Ready(now);
  if (!free_chests_watch.Due(ready, now))
    return;
#if _WIN32
  // Kept for later while the game is in front: the chests stay free until they are collected.
  if (Config::Get().ui.notify_only_in_background && GameWindowActive())
    return;
#endif
  // The game's own word on the chests it lists as open. One whose lock ran out since then may still be closed there
  // until the shop is opened, so its answer is only logged.
  auto*  shop    = ShopSceneManager::Existing();
  size_t refused = 0, still_closed = 0;
  std::erase_if(ready, [&](const free_chests::Chest& chest) {
    if (!shop || shop->BundleAvailable(chest.id).value_or(true))
      return false;
    ++(chest.uses != 0 ? refused : still_closed);
    return chest.uses != 0;
  });
  spdlog::info("[FreeChests] {} chests to report; left out as not offered: {}; still closed in the game: {}",
               ready.size(), refused, still_closed);
  free_chests_watch.Told(free_chests_watch.Ready(now), now);
#if _WIN32
  if (!ready.empty())
    ShowDesktopNotification("Gratis-Truhen bereit", free_chests::Body(ready.size()));
#endif
}

void FreeChestsFrame()
{
  static const auto                 first = std::chrono::steady_clock::now();
  std::vector<std::vector<uint8_t>> pending;
  {
    std::scoped_lock lock(free_chests_mutex);
    pending.swap(free_chests_pending);
  }
  // Also read while switched off, so the long-locked chests are known once it is switched on.
  for (const auto& bytes : pending)
    FreeChestsRead(bytes);

  static Throttle throttle(std::chrono::seconds(10));
  if (!Config::Get().ui.free_chests || std::chrono::steady_clock::now() - first < kFreeChestsStartDelay
      || !throttle.Due())
    return;
  FreeChestsNotify(std::time(nullptr));
}

bool InstallFreeChests()
{
  il2cpp::HookSet hooks("FreeChests");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), FreeChests_ProcessResultInternal_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kFreeChests{"FreeChests", nullptr, InstallFreeChests, FreeChestsFrame};

size_t BriefingFreeChests()
{
  // Without those the game itself says cannot be collected.
  auto* shop = ShopSceneManager::Existing();
  return static_cast<size_t>(std::ranges::count_if(
      free_chests_watch.Ready(std::time(nullptr)),
      [&](const free_chests::Chest& chest) { return !shop || shop->BundleAvailable(chest.id).value_or(true); }));
}
