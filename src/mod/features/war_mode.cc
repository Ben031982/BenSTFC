// The NGO War Edition's war mode, [ngo] war_mode: what it knows from the server data the game receives anyway, read
// as it arrives and never asked for. The alliance's diplomacy (the game's own markings of other alliances), the
// alliance profiles for their tags and names, and the player profiles for a player's alliance. The settings panel's
// "Kriegsmodus" tab shows and edits the lists; war_mode.h holds the lists' logic.
// While the war mode is on, every station scan also goes into the raid list (raid_list.h), with the system the HUD
// names at that moment, kept in community_patch_raid_list.toml on this PC only.
// And every fight against an enemy alliance goes into the war balance (war_balance.h): the game's battle headers say
// who fought whom and who won, the battle reports the game loads say what changed hands. Kept in
// community_patch_war_balance.toml on this PC only; the statistics' "Krieg" tab shows it.
// The scanned stations are also kept per system for 7 days (war_systems.h, community_patch_war_systems.toml) for the
// galaxy map's badges, from scans and from the player lists the game receives when entering a system.
// The territories' tiers, weekly takeover plans and owners (war_territories.h) are kept in memory for the HUD panel
// with the next defense of an enemy territory.

#include "config.h"
#include "features/battle_stats.h"
#include "features/features.h"
#include "features/raid_list.h"
#include "features/war_balance.h"
#include "features/war_mode.h"
#include "features/war_systems.h"
#include "features/war_territories.h"
#include "file.h"
#include "game/app.h"
#include "game/battle.h"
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
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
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

// The stations per system; game thread only.
constexpr std::string_view kWarSystemsFile    = "community_patch_war_systems.toml";
auto&                      war_systems_state  = *new war_systems::State;
bool                       war_systems_loaded = false;
bool                       war_systems_merged = false;
uint64_t                   war_systems_version = 1;

// The war balance; game thread only.
constexpr std::string_view kWarBalanceFile   = "community_patch_war_balance.toml";
auto&                      war_balance_state = *new war_balance::State;
bool                       war_balance_loaded  = false;
uint64_t                   war_balance_version = 1;
std::chrono::steady_clock::time_point war_balance_checked{};
// Battle headers decided on; those whose enemy profile is not there yet, since when they wait.
auto& war_balance_seen    = *new std::unordered_set<int64_t>;
auto& war_balance_waiting = *new std::unordered_map<int64_t, std::chrono::steady_clock::time_point>;
// Battle reports read off the server answers by battle id: what changed hands; under war_mode_mutex.
constexpr size_t kWarReportsKept = 500;
auto&             war_mode_reports      = *new std::map<int64_t, std::map<int64_t, int64_t>>;
std::atomic<bool> war_mode_reports_wait = false;
// Player lists off the server answers, under war_mode_mutex; then waiting for their system, game thread only.
auto&             war_mode_lists_new  = *new std::vector<war_systems::Arrival>;
std::atomic<bool> war_mode_lists_wait = false;
auto&             war_mode_lists      = *new war_systems::Lists;
std::chrono::steady_clock::time_point war_mode_lists_checked{};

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

// The Unix time the current game day began, at [ngo] battle_stats_reset_hour local time.
int64_t WarModeDayStart()
{
  const auto  now  = WarModeNow();
  const auto  time = static_cast<std::time_t>(now);
  std::tm     local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  const auto seconds = battle_stats::DaysFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * 86400
                       + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
  return war_balance::DayStart(now, seconds, Config::Get().ui.battle_stats_reset_hour);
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

// A battle report, kept for the frame while the war mode is on.
// A player list: every station node of the system being entered, with the players whose station it holds.
void WarModeLists(std::span<const uint8_t> span)
{
  auto nodes = war_systems::ContainerNodes(span);
  if (nodes.empty())
    return;
  std::scoped_lock lock(war_mode_mutex);
  if (war_mode_lists_new.size() < 50)
    war_mode_lists_new.push_back({std::move(nodes), WarModeNow(), {}});
  war_mode_lists_wait = true;
}

void WarModeReport(std::span<const uint8_t> span)
{
  war_mode_pb::JournalResponse message;
  if (!WarModeParse(span, message) || message.id() == 0)
    return;
  std::map<int64_t, int64_t> moved;
  for (const auto& [resource, amount] : message.resourcestransferred())
    if (amount > 0)
      moved[resource] += amount;
  std::scoped_lock lock(war_mode_mutex);
  war_mode_reports[message.id()] = std::move(moved);
  while (war_mode_reports.size() > kWarReportsKept)
    war_mode_reports.erase(war_mode_reports.begin());
  war_mode_reports_wait = true;
}

// --- Territories ---

// Tier and plan by territory, and the owning alliance; under war_mode_mutex.
auto& war_territories_plan   = *new std::map<int64_t, war_territories::Territory>;
auto& war_territories_owners = *new std::map<int64_t, int64_t>;

void WarTerritoriesPlan(std::span<const uint8_t> span)
{
  war_mode_pb::TerritoriesStaticDataResponse message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return;
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& [id, territory] : message.territories()) {
    auto& plan = war_territories_plan[id];
    plan.tier  = territory.tier();
    plan.windows.clear();
    for (const auto& period : territory.takeoverperiods())
      plan.windows.push_back({period.weekday(), period.starthour(), period.duration()});
  }
}

// A TerritoryOwner (not among the generated messages): the territory (1) and the owning alliance (2), 0 for none.
void WarTerritoriesOwner(std::span<const uint8_t> bytes)
{
  int64_t territory = 0, owner = 0;
  for (const auto& field : war_systems::RawFields(bytes)) {
    if (field.number == 1 && field.wire == 0)
      territory = static_cast<int64_t>(field.value);
    if (field.number == 2 && field.wire == 0)
      owner = static_cast<int64_t>(field.value);
  }
  if (territory != 0)
    war_territories_owners[territory] = owner;
}

// TerritoryAllOwners: field 1 per territory with the owner in its value (2); TerritoryOwner: the owner (1).
void WarTerritoriesOwners(std::span<const uint8_t> span, bool all)
{
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& entry : war_systems::RawFields(span)) {
    if (entry.number != 1 || entry.wire != 2)
      continue;
    if (!all) {
      WarTerritoriesOwner(entry.bytes);
      continue;
    }
    for (const auto& value : war_systems::RawFields(entry.bytes))
      if (value.number == 2 && value.wire == 2)
        WarTerritoriesOwner(value.bytes);
  }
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
      case EntityGroup::Kind::BattleReport:
        if (Config::Get().ui.war_mode)
          WarModeReport(bytes->Span());
        break;
      case EntityGroup::Kind::PlayerContainer:
        if (Config::Get().ui.war_mode)
          WarModeLists(bytes->Span());
        break;
      case EntityGroup::Kind::DeployedFleets:
        if (Config::Get().ui.war_mode)
          WarFleetsReceived(bytes->Span());
        break;
      // Kept while the war mode is off too: the game sends them only at start.
      case EntityGroup::Kind::TerritoryStaticData:
        WarTerritoriesPlan(bytes->Span());
        break;
      case EntityGroup::Kind::TerritoryAllOwners:
        WarTerritoriesOwners(bytes->Span(), true);
        break;
      case EntityGroup::Kind::TerritoryOwner:
        WarTerritoriesOwners(bytes->Span(), false);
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

// --- The stations per system ---

void WarSystemsLoad()
{
  war_systems_loaded = true;
  const auto      path = File::Path(kWarSystemsFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return;
  try {
    const auto name   = path.u8string();
    war_systems_state = war_systems::FromToml(
        toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())));
    war_systems::Expire(war_systems_state, WarModeNow());
    spdlog::info("[WarMode] read {} stations in systems from {}", war_systems_state.stations.size(),
                 kWarSystemsFile);
  } catch (const std::exception& exception) {
    war_systems_state = {};
    spdlog::warn("[WarMode] could not read {}: {}; starting an empty list", kWarSystemsFile, exception.what());
  }
}

void WarSystemsSave()
{
  ++war_systems_version;
  std::ostringstream text;
  text << "# Stationen je System der NGO War Edition (Galaxie-Abzeichen), nur auf diesem PC. Die Mod schreibt diese "
          "Datei selbst; ein Eintrag bleibt 7 Tage.\n\n"
       << war_systems::ToToml(war_systems_state) << '\n';
  const auto path      = File::Path(kWarSystemsFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text.str();
    if (!file) {
      spdlog::warn("[WarMode] could not write {}", kWarSystemsFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[WarMode] could not replace {}: {}", kWarSystemsFile, error.message());
}

// The raid list's scans into the stations per system, once: scans from before the list existed count too.
void WarSystemsMerge()
{
  if (war_systems_merged)
    return;
  war_systems_merged = true;
  if (!war_raid_loaded)
    WarRaidLoad();
  if (!war_systems_loaded)
    WarSystemsLoad();
  int32_t taken = 0;
  for (const auto& entry : war_raid.entries)
    if (war_systems::Merge(war_systems_state, {entry.system, entry.user, entry.name, entry.tag, entry.scanned}))
      ++taken;
  war_systems::Expire(war_systems_state, WarModeNow());
  if (taken == 0)
    return;
  spdlog::info("[WarMode] {} scans of the raid list taken into the stations per system", taken);
  WarSystemsSave();
}

// --- The war balance ---

void WarBalanceLoad()
{
  war_balance_loaded = true;
  const auto      path = File::Path(kWarBalanceFile);
  std::error_code error;
  if (std::filesystem::exists(path, error))
    try {
      const auto name   = path.u8string();
      war_balance_state = war_balance::FromToml(
          toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())));
      spdlog::info("[WarMode] read {} fights from {}", war_balance_state.fights.size(), kWarBalanceFile);
    } catch (const std::exception& exception) {
      war_balance_state = {};
      spdlog::warn("[WarMode] could not read {}: {}; starting a new war balance", kWarBalanceFile, exception.what());
    }
  // The war begins with the game day on which the war mode is first on.
  if (war_balance_state.started == 0)
    war_balance_state.started = WarModeDayStart();
}

void WarBalanceSave()
{
  ++war_balance_version;
  std::ostringstream text;
  text << "# Kriegsbilanz der NGO War Edition, nur auf diesem PC. Die Mod schreibt diese Datei selbst; \"Neuer Krieg\" "
          "in der Statistik leert sie.\n\n"
       << war_balance::ToToml(war_balance_state) << '\n';
  const auto path      = File::Path(kWarBalanceFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text.str();
    if (!file) {
      spdlog::warn("[WarMode] could not write {}", kWarBalanceFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[WarMode] could not replace {}: {}", kWarBalanceFile, error.message());
}

const char* WarBalanceKindText(const war_balance::Fight& fight)
{
  switch (fight.kind) {
  case war_balance::Kind::kStation:
    return fight.ours ? "station attack by us" : "station attack on us";
  case war_balance::Kind::kMining:
    return fight.ours ? "cargo raid by us" : "cargo raid on us";
  default:
    return fight.ours ? "ship fight started by us" : "ship fight started by them";
  }
}

// What a report moved, into its fight; false when the fight is not kept.
bool WarBalanceApply(int64_t id, const std::map<int64_t, int64_t>& moved)
{
  auto* fight = war_balance_state.Find(id);
  if (!fight || !war_balance::Report(*fight, moved))
    return false;
  int64_t total = 0;
  for (const auto& [resource, amount] : moved)
    total += amount;
  spdlog::info("[WarMode] battle report {} read for the war balance: {} against {} [{}], {} resources ({} in all) {}",
               id, WarBalanceKindText(*fight), fight->name, fight->tag, moved.size(), total,
               fight->won ? "taken" : "lost");
  return true;
}

// The battle headers the game holds: each fight against an enemy alliance since the war began goes in once.
bool WarBalanceBattles()
{
  auto* manager = BattleResultsManager::Instance();
  auto* service = manager ? manager->service() : nullptr;
  auto* list    = service ? service->Headers() : nullptr;
  if (!list)
    return false;
  const auto enemies = war_mode::ParseList(Config::Get().ui.war_alliances, true);
  const auto clock   = std::chrono::steady_clock::now();
  bool       changed = false;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list))) {
    if (!header)
      continue;
    const auto id = header->Id();
    if (id == 0 || war_balance_seen.contains(id))
      continue;
    const bool our_station   = header->IsPlayerStarbase();
    const bool their_station =
        !our_station && (header->IsEnemyStarbase() || header->Type() == ::BattleType::Base);
    if ((!our_station && !their_station && !header->IsPlayerVersusPlayer()) || header->IsArmadaBattle()) {
      war_balance_seen.insert(id);
      continue;
    }
    const auto time = header->StartTime().UnixSeconds().value_or(0);
    if (time < war_balance_state.started) {
      war_balance_seen.insert(id);
      continue;
    }
    auto*             enemy = header->EnemyUserProfile();
    war_balance::Fight fight;
    fight.user = enemy ? il2cpp::ToUtf8(enemy->UserId()) : std::string();
    fight.name = enemy ? il2cpp::ToUtf8(enemy->name()) : std::string();
    fight.tag  = il2cpp::ToUtf8(header->EnemyAllianceTag());
    {
      std::scoped_lock lock(war_mode_mutex);
      const auto       profile = war_mode_profiles.find(fight.user);
      if (profile != war_mode_profiles.end()) {
        if (fight.name.empty())
          fight.name = profile->second.name;
        if (fight.tag.empty())
          if (const auto alliance = war_mode_alliances.find(profile->second.alliance);
              alliance != war_mode_alliances.end())
            fight.tag = alliance->second.tag;
      }
    }
    // Without the enemy's profile, the alliance is not known yet: tried again for five minutes.
    if (fight.user.empty() || (fight.tag.empty() && fight.name.empty())) {
      const auto waiting = war_balance_waiting.try_emplace(id, clock).first;
      if (clock - waiting->second < std::chrono::minutes(5))
        continue;
      war_balance_waiting.erase(waiting);
      war_balance_seen.insert(id);
      continue;
    }
    war_balance_waiting.erase(id);
    war_balance_seen.insert(id);
    const bool enemy_alliance = !fight.tag.empty() && std::ranges::any_of(enemies, [&](const std::string& entry) {
      return war_mode::SameEntry(entry, fight.tag);
    });
    if (!enemy_alliance)
      continue;
    fight.id   = id;
    fight.time = time;
    fight.kind = our_station || their_station ? war_balance::Kind::kStation : war_balance::Kind::kPvp;
    fight.ours = their_station || (!our_station && header->IsPlayerInitiator());
    fight.won  = header->IsPlayerWinner();
    std::optional<std::map<int64_t, int64_t>> report;
    {
      std::scoped_lock lock(war_mode_mutex);
      if (const auto found = war_mode_reports.find(id); found != war_mode_reports.end())
        report = found->second;
    }
    spdlog::info("[WarMode] fight kept in the war balance: {} against {} [{}], {}; its battle report is {}",
                 WarBalanceKindText(fight), fight.name, fight.tag, fight.won ? "won" : "lost",
                 report ? "here" : "not loaded yet");
    if (war_balance::Add(war_balance_state, std::move(fight))) {
      changed = true;
      if (report)
        WarBalanceApply(id, *report);
    }
  }
  return changed;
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
  WarSystemsMerge();
  bool changed = false;
  bool systems = false;
  if (war_mode_scans_wait.exchange(false)) {
    const auto       system = raid_list::SystemName(WarModeSystemName());
    std::scoped_lock lock(war_mode_mutex);
    for (auto& entry : war_mode_scans) {
      entry.system     = system;
      const bool named = WarModeName(entry);
      spdlog::info("[WarMode] scan kept in the raid list: {} [{}] {}, system '{}', shield {} to {}, parsteel {}",
                   named ? entry.name : "user " + entry.user, entry.tag, entry.level, entry.system,
                   entry.shield_from, entry.shield_until, entry.parsteel);
      systems |= war_systems::See(war_systems_state, {entry.system, entry.user, entry.name, entry.tag, entry.scanned});
      raid_list::Upsert(war_raid, std::move(entry));
    }
    war_mode_scans.clear();
    changed = true;
  }
  // Once a second: the player lists whose system and profiles are there, as stations of that system.
  const auto now = std::chrono::steady_clock::now();
  if (now - war_mode_lists_checked >= std::chrono::seconds(1)
      && (war_mode_lists_wait.exchange(false) || !war_mode_lists.waiting.empty())) {
    war_mode_lists_checked = now;
    const auto                        hud = raid_list::SystemName(WarModeSystemName());
    std::vector<war_systems::Station> seen;
    {
      std::scoped_lock lock(war_mode_mutex);
      std::ranges::move(war_mode_lists_new, std::back_inserter(war_mode_lists.waiting));
      war_mode_lists_new.clear();
      seen = war_systems::Settle(war_mode_lists, hud, WarModeNow(), [](const std::string& user) {
        raid_list::Entry entry;
        entry.user = user;
        return WarModeName(entry) ? std::optional(std::pair(entry.name, entry.tag)) : std::nullopt;
      });
    }
    std::map<std::string, std::map<std::string, int32_t>> counts;
    for (auto& station : seen) {
      ++counts[station.system][station.tag.empty() ? "-" : station.tag];
      systems |= war_systems::See(war_systems_state, std::move(station));
    }
    for (const auto& [system, tags] : counts) {
      std::string line;
      for (const auto& [tag, count] : tags)
        line += std::format("{}{} {}", line.empty() ? "" : ", ", count, tag);
      spdlog::info("[WarMode] stations in '{}' from the player lists: {}", system, line);
    }
  }
  // Once a minute: names whose profile came later, and scans past 24 h.
  if (now - war_raid_checked > std::chrono::minutes(1)) {
    war_raid_checked = now;
    changed |= raid_list::Expire(war_raid, WarModeNow());
    systems |= war_systems::Expire(war_systems_state, WarModeNow());
    std::scoped_lock lock(war_mode_mutex);
    for (auto& entry : war_raid.entries)
      if (entry.name.empty() && WarModeName(entry))
        changed = true;
    // The alliance of a station whose profile came after its scan.
    for (auto& station : war_systems_state.stations)
      if (station.name.empty()) {
        raid_list::Entry entry;
        entry.user = station.user;
        if (WarModeName(entry)) {
          station.name = entry.name;
          station.tag  = entry.tag;
          systems      = true;
        }
      }
  }
  if (changed)
    WarRaidSave();
  if (systems)
    WarSystemsSave();

  // The war balance: new battle headers every two seconds, reports as they come.
  if (!war_balance_loaded)
    WarBalanceLoad();
  bool balance = false;
  if (now - war_balance_checked > std::chrono::seconds(2)) {
    war_balance_checked = now;
    balance |= WarBalanceBattles();
  }
  if (war_mode_reports_wait.exchange(false)) {
    std::map<int64_t, std::map<int64_t, int64_t>> reports;
    {
      std::scoped_lock lock(war_mode_mutex);
      reports = war_mode_reports;
    }
    for (const auto& [id, moved] : reports)
      balance |= WarBalanceApply(id, moved);
  }
  if (balance)
    WarBalanceSave();
}

void ResetWarMode()
{
  std::scoped_lock lock(war_mode_mutex);
  war_mode_scans.clear();
  war_mode_scans_wait = false;
  war_balance_waiting.clear();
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

const war_balance::State& WarBalance()
{
  if (!war_balance_loaded)
    WarBalanceLoad();
  return war_balance_state;
}

uint64_t WarBalanceVersion()
{ return war_balance_version; }

const war_systems::State& WarSystems()
{
  WarSystemsMerge();
  return war_systems_state;
}

std::string WarModeCurrentSystem()
{ return raid_list::SystemName(WarModeSystemName()); }

std::optional<WarEnemyDefense> WarEnemyDefenseNext()
{
  const auto& config = Config::Get();
  if (!config.ui.war_mode)
    return std::nullopt;
  const auto enemies = war_mode::ParseList(config.ui.war_alliances, true);
  if (enemies.empty())
    return std::nullopt;
  const auto                         now = WarModeNow();
  std::optional<war_territories::Next> next;
  std::string                        tag;
  {
    std::scoped_lock lock(war_mode_mutex);
    const auto       enemy = [&](int64_t alliance) {
      const auto found = war_mode_alliances.find(alliance);
      if (found == war_mode_alliances.end())
        return false;
      const auto& tag = found->second.tag;
      return std::ranges::any_of(enemies, [&](const std::string& name) { return war_mode::SameEntry(name, tag); });
    };
    next = war_territories::NextEnemy(war_territories_plan, war_territories_owners, enemy, now);
    if (next)
      tag = war_mode_alliances[next->alliance].tag;
  }
  if (!next)
    return std::nullopt;
  // The name the game's zones screens show: "title_{id}" in the category "entity"; looked up once per territory.
  static auto& names = *new std::map<int64_t, std::string>;
  auto [name, added] = names.try_emplace(next->territory);
  if (added) {
    const auto identifier = "title_" + std::to_string(next->territory);
    auto*      context    = LocaleTextContext::New(identifier, "entity");
    auto       text       = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
    name->second          = text == identifier ? std::string() : text;
  }
  static int64_t logged = 0;
  if (logged != next->territory * 1000003 + next->start) {
    logged = next->territory * 1000003 + next->start;
    spdlog::info("[WarMode] next enemy defense: {} ({}) of [{}], tier {}, {} {} for {} min", name->second,
                 next->territory, tag, next->tier, defense_schedule::Day(static_cast<std::time_t>(next->start)),
                 defense_schedule::Clock(static_cast<std::time_t>(next->start)), (next->end - next->start) / 60);
  }
  return WarEnemyDefense{war_territories::PanelText(*next, tag, name->second, now), next->start <= now};
}

uint64_t WarSystemsVersion()
{ return war_systems_version; }

void WarSystemsPlaces(const std::vector<war_systems::Place>& places)
{
  WarSystemsMerge();
  int32_t changed = 0;
  for (const auto& place : places)
    if (war_systems::SetPlace(war_systems_state, place))
      ++changed;
  if (changed == 0)
    return;
  spdlog::info("[WarMode] {} star places learnt from the galaxy map, {} known", changed,
               war_systems_state.places.size());
  WarSystemsSave();
}

void WarBalanceNewWar()
{
  if (!war_balance_loaded)
    WarBalanceLoad();
  war_balance::NewWar(war_balance_state, WarModeDayStart());
  war_balance_seen.clear();
  war_balance_waiting.clear();
  spdlog::info("[WarMode] a new war begins with today's game day: the war balance counts again from then");
  WarBalanceSave();
}

void WarBalanceCargo(int64_t battle, const std::vector<std::pair<int64_t, int64_t>>& gains, int64_t at)
{
  if (!Config::Get().ui.war_mode)
    return;
  if (!war_balance_loaded)
    WarBalanceLoad();
  std::map<int64_t, int64_t> moved;
  for (const auto& [resource, amount] : gains)
    if (amount > 0)
      moved[resource] += amount;
  if (moved.empty())
    return;
  const auto since  = war_balance_state.docked;
  const bool booked = war_balance::Cargo(war_balance_state, battle, moved, at);
  if (booked) {
    int32_t shares = 0;
    for (const auto& fight : war_balance_state.fights)
      shares += fight.cargo && fight.time > since && fight.time <= at ? 1 : 0;
    spdlog::info("[WarMode] cargo after raid {} docked: {} resources go to {} station attacks without a report",
                 battle, moved.size(), shares);
  }
  WarBalanceSave();
}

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

std::optional<std::string> WarUserAlliance(std::string_view user)
{
  raid_list::Entry entry;
  entry.user = std::string(user);
  std::scoped_lock lock(war_mode_mutex);
  if (!WarModeName(entry))
    return std::nullopt;
  return entry.tag;
}

std::string WarUserName(std::string_view user)
{
  raid_list::Entry entry;
  entry.user = std::string(user);
  std::scoped_lock lock(war_mode_mutex);
  return WarModeName(entry) ? entry.name : std::string();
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
