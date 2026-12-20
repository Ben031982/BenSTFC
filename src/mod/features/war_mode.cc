// The NGO War Edition's war mode, [ngo] war_mode: what it knows from the server data the game receives anyway, read
// as it arrives and never asked for. The alliance's diplomacy (the game's own markings of other alliances), the
// alliance profiles for their tags and names, and the player profiles for a player's alliance. The settings panel's
// "Kriegsmodus" tab shows and edits the lists; war_mode.h holds the lists' logic.
// While the war mode is on, every station scan also goes into the raid list (raid_list.h), with the system the HUD
// names at that moment, kept in community_patch_raid_list.toml on this PC only.

#include "config.h"
#include "features/features.h"
#include "features/raid_list.h"
#include "features/war_mode.h"
#include "file.h"
#include "game/app.h"
#include "game/hud.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/ui.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace
{
namespace war_mode_pb = Digit::PrimeServer::Models;

struct WarModeAlliance {
  std::string tag;
  std::string name;
};

// The answers may come on another thread than the panel's frame.
auto& war_mode_mutex     = *new std::mutex;
auto& war_mode_diplomacy = *new std::map<int64_t, int32_t>;
bool  war_mode_loaded    = false;
auto& war_mode_alliances = *new std::unordered_map<int64_t, WarModeAlliance>;
// Player names in ASCII lower case, to their alliance.
auto& war_mode_players = *new std::unordered_map<std::string, int64_t>;
// Player profiles by user id, for the raid list.
struct WarModeProfile {
  std::string name;
  int32_t     level    = 0;
  int64_t     alliance = 0;
};
auto& war_mode_profiles = *new std::unordered_map<std::string, WarModeProfile>;
// Scans read off the server answers, for the frame to put into the raid list with the system.
auto&             war_mode_scans      = *new std::vector<raid_list::Entry>;
std::atomic<bool> war_mode_scans_wait = false;

// The raid list; game thread only.
constexpr std::string_view kRaidListFile = "community_patch_raid_list.toml";
auto&                      war_raid      = *new raid_list::State;
bool                       war_raid_loaded  = false;
uint64_t                   war_raid_version = 1;
// When the names and the 24 h were last looked at.
std::chrono::steady_clock::time_point war_raid_checked{};

std::string WarModeLower(std::string_view text)
{
  std::string lower(text);
  for (auto& c : lower)
    c = war_mode::WarLower(c);
  return lower;
}

template <typename Message> bool WarModeParse(std::span<const uint8_t> span, Message& message)
{ return message.ParseFromArray(span.data(), static_cast<int>(span.size())); }

void WarModeDiplomacy(std::span<const uint8_t> span)
{
  war_mode_pb::AllianceDiplomacyRelationshipsResponse message;
  if (!WarModeParse(span, message))
    return;
  std::scoped_lock lock(war_mode_mutex);
  if (!war_mode_loaded)
    spdlog::info("[WarMode] alliance diplomacy read: {} alliances marked", message.relationships_size());
  war_mode_loaded = true;
  war_mode_diplomacy.clear();
  for (const auto& [alliance, status] : message.relationships())
    war_mode_diplomacy[alliance] = status;
}

void WarModeAlliances(std::span<const uint8_t> span)
{
  war_mode_pb::GetAllianceProfilesResponse message;
  if (!WarModeParse(span, message))
    return;
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& alliance : message.allianceprofiles())
    if (!alliance.tag().empty())
      war_mode_alliances[alliance.id()] = {alliance.tag(), alliance.name()};
}

void WarModePlayers(std::span<const uint8_t> span)
{
  war_mode_pb::UserProfilesResponse message;
  if (!WarModeParse(span, message))
    return;
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& profile : message.userprofiles())
    if (!profile.name().empty()) {
      war_mode_players[WarModeLower(profile.name())] = profile.allianceid();
      war_mode_profiles[profile.userid()]            = {profile.name(), profile.level(), profile.allianceid()};
    }
}

int64_t WarModeNow()
{
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// A station scan, kept for the frame while the war mode is on.
void WarModeScan(std::span<const uint8_t> span)
{
  war_mode_pb::StarbaseDetailedScanResponse message;
  if (!WarModeParse(span, message) || !message.has_starbasedetailedscan())
    return;
  const auto&      scan = message.starbasedetailedscan();
  raid_list::Entry entry;
  entry.user    = scan.owneruserid();
  entry.scanned = WarModeNow();
  if (scan.has_playershield()) {
    entry.shield_from  = scan.playershield().triggeredon().seconds();
    entry.shield_until = scan.playershield().expirytime().seconds();
  }
  for (const auto& [resource, amount] : scan.resources()) {
    if (resource == raid_list::kParsteel)
      entry.parsteel = amount;
    else if (resource == raid_list::kTritanium)
      entry.tritanium = amount;
    else if (resource == raid_list::kDilithium)
      entry.dilithium = amount;
  }
  if (entry.user.empty())
    return;
  std::scoped_lock lock(war_mode_mutex);
  war_mode_scans.push_back(std::move(entry));
  war_mode_scans_wait = true;
}

void WarMode_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                        ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      auto* bytes = group ? group->Group() : nullptr;
      if (!bytes)
        continue;
      switch (group->Type()) {
      case EntityGroup::Kind::AllianceDiplomacy:
        WarModeDiplomacy(bytes->Span());
        break;
      case EntityGroup::Kind::AllianceProfiles:
        WarModeAlliances(bytes->Span());
        break;
      case EntityGroup::Kind::UserProfiles:
        WarModePlayers(bytes->Span());
        break;
      case EntityGroup::Kind::StarbaseDetailedScan:
        WarModeScan(bytes->Span());
        break;
      default:
        break;
      }
    }
  return original(_this, parsing_context, service_response, method);
}

// --- The raid list ---

void WarRaidLoad()
{
  war_raid_loaded = true;
  const auto      path = File::Path(kRaidListFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return;
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name = path.u8string();
    war_raid        = raid_list::FromToml(
        toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())));
    raid_list::Expire(war_raid, WarModeNow());
    spdlog::info("[WarMode] read {} stations from {}", war_raid.entries.size(), kRaidListFile);
  } catch (const std::exception& exception) {
    war_raid = {};
    spdlog::warn("[WarMode] could not read {}: {}; starting an empty raid list", kRaidListFile, exception.what());
  }
}

void WarRaidSave()
{
  ++war_raid_version;
  std::ostringstream text;
  text << "# Raidliste der NGO War Edition, nur auf diesem PC. Die Mod schreibt diese Datei selbst; ein Scan bleibt "
          "24 Stunden.\n\n"
       << raid_list::ToToml(war_raid) << '\n';
  const auto path      = File::Path(kRaidListFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text.str();
    if (!file) {
      spdlog::warn("[WarMode] could not write {}", kRaidListFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[WarMode] could not replace {}: {}", kRaidListFile, error.message());
}

// The system the HUD names, in the system view; empty elsewhere.
std::string WarModeSystemName()
{
  if (Hub::CurrentSection() != SectionID::Navigation_System)
    return {};
  auto* nav    = ScreenManager::View<HudNavigationViewController>();
  auto* helper = nav ? nav->factionInformationHelper() : nullptr;
  auto* label  = il2cpp::At(helper ? helper->systemName() : nullptr, 0);
  auto* object = unity::Alive(label) ? label->gameObject() : nullptr;
  auto* text   = object ? object->GetComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!text)
    return {};
  // Without the rich text tags.
  std::string plain;
  bool        tag = false;
  for (const char c : text->text()) {
    if (c == '<')
      tag = true;
    else if (c == '>')
      tag = false;
    else if (!tag && c != '\n' && c != '\r')
      plain += c;
  }
  return plain;
}

// The name, level and alliance tag from the profiles the game loaded; false when the profile is not there yet.
bool WarModeName(raid_list::Entry& entry)
{
  const auto profile = war_mode_profiles.find(entry.user);
  if (profile == war_mode_profiles.end())
    return false;
  entry.name          = profile->second.name;
  entry.level         = profile->second.level;
  const auto alliance = war_mode_alliances.find(profile->second.alliance);
  entry.tag           = alliance != war_mode_alliances.end() ? alliance->second.tag : std::string();
  return true;
}

void WarModeFrame()
{
  if (!Config::Get().ui.war_mode) {
    if (war_mode_scans_wait.exchange(false)) {
      std::scoped_lock lock(war_mode_mutex);
      war_mode_scans.clear();
    }
    return;
  }
  if (!war_raid_loaded)
    WarRaidLoad();
  bool changed = false;
  if (war_mode_scans_wait.exchange(false)) {
    const auto       system = WarModeSystemName();
    std::scoped_lock lock(war_mode_mutex);
    for (auto& entry : war_mode_scans) {
      entry.system     = system;
      const bool named = WarModeName(entry);
      spdlog::info("[WarMode] scan kept in the raid list: {} [{}] {}, system '{}', shield {} to {}, parsteel {}",
                   named ? entry.name : "user " + entry.user, entry.tag, entry.level, entry.system,
                   entry.shield_from, entry.shield_until, entry.parsteel);
      raid_list::Upsert(war_raid, std::move(entry));
    }
    war_mode_scans.clear();
    changed = true;
  }
  // Once a minute: names whose profile came later, and scans past 24 h.
  const auto now = std::chrono::steady_clock::now();
  if (now - war_raid_checked > std::chrono::minutes(1)) {
    war_raid_checked = now;
    changed |= raid_list::Expire(war_raid, WarModeNow());
    std::scoped_lock lock(war_mode_mutex);
    for (auto& entry : war_raid.entries)
      if (entry.name.empty() && WarModeName(entry))
        changed = true;
  }
  if (changed)
    WarRaidSave();
}

void ResetWarMode()
{
  std::scoped_lock lock(war_mode_mutex);
  war_mode_scans.clear();
  war_mode_scans_wait = false;
}

bool InstallWarMode()
{
  il2cpp::HookSet hooks("WarMode");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), WarMode_ProcessResultInternal_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kWarMode{"WarMode", nullptr, InstallWarMode, WarModeFrame, ResetWarMode};

const raid_list::State& RaidList()
{
  if (!war_raid_loaded)
    WarRaidLoad();
  return war_raid;
}

uint64_t RaidListVersion()
{ return war_raid_version; }

void RaidListRemove(std::string_view user)
{
  if (raid_list::Remove(war_raid, user))
    WarRaidSave();
}

void RaidListClear()
{
  war_raid.entries.clear();
  WarRaidSave();
}

bool WarDiplomacyLoaded()
{
  std::scoped_lock lock(war_mode_mutex);
  return war_mode_loaded;
}

std::vector<WarAlliance> WarDiplomacy()
{
  std::scoped_lock         lock(war_mode_mutex);
  std::vector<WarAlliance> marked;
  for (const auto& [id, status] : war_mode_diplomacy) {
    const auto found = war_mode_alliances.find(id);
    marked.push_back({id, found != war_mode_alliances.end() ? found->second.tag : std::string(),
                      found != war_mode_alliances.end() ? found->second.name : std::string(), status});
  }
  return marked;
}

std::string WarAllianceName(std::string_view tag)
{
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& [id, alliance] : war_mode_alliances)
    if (war_mode::SameEntry(alliance.tag, tag))
      return alliance.name;
  return {};
}

std::optional<int32_t> WarDiplomacyStatus(std::string_view tag)
{
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& [id, alliance] : war_mode_alliances)
    if (war_mode::SameEntry(alliance.tag, tag)) {
      const auto status = war_mode_diplomacy.find(id);
      if (status != war_mode_diplomacy.end())
        return status->second;
    }
  return std::nullopt;
}

std::string WarPlayerAlliance(std::string_view name)
{
  std::scoped_lock lock(war_mode_mutex);
  const auto       player = war_mode_players.find(WarModeLower(name));
  if (player == war_mode_players.end() || player->second == 0)
    return {};
  const auto alliance = war_mode_alliances.find(player->second);
  return alliance != war_mode_alliances.end() ? alliance->second.tag : std::string();
}
