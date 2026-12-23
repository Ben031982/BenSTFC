// [ngo] session_stats: the statistics (Statistik) of the current session, today and this week, from what the game
// receives or keeps anyway, without asking the server for anything:
//   - battles from the battle report headers the game keeps (the newest 300), counted once each, split by enemy group
//     from the enemy hull's internal name (mirror universe, polaron, faction hostiles, augments, Borg, Swarm),
//     players, raids, and armadas and the own station together; own ships lost by name;
//   - resources from the full resource lists the server sends again and again: the first list is the session's
//     start, so what came in and what went out are kept apart; the reputation of the three factions among them;
//     what came in is put to its source: with opened chests to the chests, with Warchest keys going out, daily points
//     coming in or an event's reward counter going up (the daily goals' chest row's too) to the events, with raw
//     resources refined or shortly after the game's bulk claim in a refinery tab or the faction shop to the refinery,
//     only parsteel, tritanium and dilithium after an own raid to the raids, other cargo to the kind of that fleet's
//     last battle (PvP, PvE; raids bring nothing else), shortly after a battle to its kind, else to Sonstiges (the
//     loot card's switches show one source);
//   - chests from the opened chests the server sends;
//   - the running leaderboards from the TournamentManager every 2 minutes (only events the game ranks, in which the
//     player or the alliance has a place): place and points, and the change since first seen this session; their
//     pictures once the game's event screen showed them (a small copy of its downloaded picture, else its generic one);
//     the copies are kept as PNG files in community_patch_event_pictures while their events run.
// A day book keeps per game day (from [ngo] battle_stats_reset_hour) the battles, losses, resources, chests, time
// played and sessions in community_patch_session_history.toml for 14 days; on its first start it takes over the days
// of the battle statistics' file community_patch_battle_stats.toml (battles by kind only). Battles fought between
// sessions are counted from the game's list on the next start. A day it drops stays as a short line, its resources
// in a running total, in community_patch_lifetime.toml for good (lifetime_stats.h).
// A "Statistik" button in the own profile's title bar opens a large panel with the tabs "Sitzung", "Heute", "Woche",
// "Logbuch" (logbook.h) and "Orden" (medals.h), and "Krieg" while the war mode is on (the war balance, war_balance.h, kept by war_mode.cc; built with
// NGO_WAR only); on Windows
// its "Für Discord kopieren" button puts the open tab, drawn the same way with GDI, on the clipboard as an image.
// German text.

#include "config.h"
#include "features/bridge.h"
#include "features/briefing.h"
#include "features/features.h"
#include "features/lifetime_stats.h"
#include "features/logbook.h"
#include "features/medal_texture.h"
#include "features/medals.h"
#include "features/session_stats.h"
#ifdef NGO_WAR
#include "features/war_balance.h"
#include "features/war_mode.h"
#endif
#include "file.h"

#include "game/battle.h"
#include "game/fleet.h"
#include "game/inventory.h"
#include "game/profile.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <stfc.sync.pb.h>
#include <unity/core.h>
#include <unity/input.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if _WIN32
#include <Windows.h>
#endif

namespace
{
namespace session_stats_pb = Digit::PrimeServer::Models;
using session_stats::Group;
using SessionStatsClock = std::chrono::steady_clock;

struct SessionStatsTournaments : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Tournaments", "TournamentManager">;
};

constexpr auto kSessionStatsBattlePeriod = std::chrono::seconds(10);
constexpr auto kSessionStatsEventDelay   = std::chrono::seconds(90);
constexpr auto kSessionStatsEventPeriod  = std::chrono::minutes(2);
constexpr auto kSessionStatsLogPeriod    = std::chrono::minutes(10);
constexpr auto kSessionStatsRebuild      = std::chrono::seconds(10);
constexpr auto kSessionStatsFlushPeriod  = std::chrono::seconds(60);
constexpr auto kSessionStatsSavePeriod   = std::chrono::minutes(2);
constexpr auto kSessionStatsArtPeriod    = std::chrono::seconds(5);
constexpr auto kSessionStatsClaimPeriod  = std::chrono::seconds(5);
constexpr auto kSessionStatsSettlePeriod = std::chrono::seconds(2);
constexpr auto kSessionStatsSpritePeriod = std::chrono::minutes(2);
constexpr std::string_view kSessionStatsBookFile   = "community_patch_session_history.toml";
constexpr std::string_view kSessionStatsBattleFile = "community_patch_battle_stats.toml";
constexpr std::string_view kSessionStatsLifetimeFile = "community_patch_lifetime.toml";
constexpr size_t kSessionStatsUnmappedLog = 40;
// The lists put to a source that the log tells, per session.
constexpr int32_t kSessionStatsAttributionLog = 200;
// EventCategories: Standard and Factionweeklyevents hold the running events with places.
constexpr int64_t kSessionStatsCategories[] = {0, 28};
// EventCategories: Dailymilestone holds the daily goals' chest row.
constexpr int64_t kSessionStatsDailyChests = 2;

// --- The session ---

int64_t                       session_stats_start = 0;
SessionStatsClock::time_point session_stats_battles_checked{};
SessionStatsClock::time_point session_stats_events_checked{};
SessionStatsClock::time_point session_stats_claims_checked{};
SessionStatsClock::time_point session_stats_settled{};
auto&                         session_stats_counters = *new session_stats::RewardCounters;
SessionStatsClock::time_point session_stats_logged{};
SessionStatsClock::time_point session_stats_first_frame{};
auto& session_stats_battles    = *new session_stats::Battles;
auto& session_stats_events     = *new std::vector<session_stats::Event>;
auto& session_stats_event_log  = *new session_stats::EventLog;
auto& session_stats_unmapped   = *new std::unordered_set<std::string>;
// The reputation of the three factions together, at the last look in each 5-minute bucket.
auto&       session_stats_reputation = *new std::map<int64_t, int64_t>;
std::string session_stats_events_logged;

// The day book, and what of the session it holds already.
auto&                         session_stats_book        = *new session_stats::Book;
// The days the book dropped. Empty when its file is there but cannot be read: it is then not written over, and the
// book keeps its days until it can be.
auto&                         session_stats_lifetime       = *new std::optional<lifetime_stats::Archive>;
bool                          session_stats_lifetime_dirty = false;
bool                          session_stats_book_loaded = false;
bool                          session_stats_book_dirty  = false;
// The book's file is there but could not be read: it is set aside before a new one is written.
bool                          session_stats_book_unread = false;
SessionStatsClock::time_point session_stats_flushed{};
SessionStatsClock::time_point session_stats_saved{};
int64_t                       session_stats_played_until = 0;
auto&                         session_stats_booked_gained = *new std::unordered_map<int64_t, int64_t>;
auto&                         session_stats_booked_spent  = *new std::unordered_map<int64_t, int64_t>;
int32_t                       session_stats_booked_chests = 0;
auto&                         session_stats_booked_sources = *new session_stats::SourceAmounts;
int32_t                       session_stats_attributions_logged = 0;

// Written by the server data hook, read by the frame.
auto&   session_stats_mutex  = *new std::mutex;
auto&   session_stats_ledger = *new session_stats::Ledger;
int32_t session_stats_chests = 0;
// What came in, put to its source once the battles around it are known; battles go in from the frame.
auto&   session_stats_attribution = *new session_stats::Attribution;

// The resource specs' internal id and plain name, by resource id; only found ones are kept.
auto& session_stats_names = *new std::unordered_map<int64_t, std::pair<std::string, std::string>>;

// --- The button and the panel ---

auto&                         session_stats_button      = *new il2cpp::GcHandle;
auto&                         session_stats_panel       = *new il2cpp::GcHandle;
auto&                         session_stats_view        = *new il2cpp::GcHandle;
auto&                         session_stats_copy_label  = *new il2cpp::GcHandle;
bool                          session_stats_mouse_down  = false;
bool                          session_stats_open        = false;
std::string                   session_stats_place_log;
SessionStatsClock::time_point session_stats_placed{};
SessionStatsClock::time_point session_stats_built{};
SessionStatsClock::time_point session_stats_copied_until{};

enum class SessionStatsAction : int32_t {
  kClose,
  kCopy,
  kSession,
  kToday,
  kWeek,
  // The loot card's switches: all, then one per source in session_stats::Source's order.
  kLootAll,
  kLootRaid,
  kLootPvp,
  kLootPve,
  kLootEvent,
  kLootRefinery,
  kLootChest,
  kLootOther,
  kWar,
  kNewWar,
  kLogbook,
  // An entry of the logbook's list; the control's value says which.
  kLogbookEntry,
  kMedals,
};

// The loot card's switch: -1 for all, else the source.
int32_t session_stats_source = -1;

// The open tab: the session, today, this week, the logbook, the medals.
enum class SessionStatsTab : int32_t {
  kSession = 0,
  kToday,
  kWeek,
  kLogbook,
  kMedals,
  kWar,
};
SessionStatsTab session_stats_tab = SessionStatsTab::kSession;
// "Neuer Krieg" asks once: a second click until then starts the new war.
SessionStatsClock::time_point session_stats_new_war_until{};
struct SessionStatsControl {
  il2cpp::GcHandle   rect;
  SessionStatsAction action;
  int64_t            value = 0;
};
// The logbook's open entry: a game day, or one of logbook::kToday, kThisWeek and kLastWeek.
int64_t session_stats_logbook = logbook::kToday;
auto& session_stats_controls = *new std::vector<SessionStatsControl>;

// --- Time ---

int64_t SessionStatsNow()
{ return static_cast<int64_t>(std::time(nullptr)); }

// A Unix time as a local date and time, counted like Unix seconds.
int64_t SessionStatsLocal(int64_t unix_seconds)
{
  const auto time = static_cast<std::time_t>(unix_seconds);
  std::tm    local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  return battle_stats::DaysFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * 86400
         + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

// "05.12.2026".
std::string SessionStatsDate(int64_t unix_seconds)
{
  const auto date = battle_stats::CivilFromDays(battle_stats::FloorDiv(SessionStatsLocal(unix_seconds), 86400));
  return std::format("{:02}.{:02}.{}", date.day, date.month, date.year);
}

std::string SessionStatsClockOf(int64_t unix_seconds)
{ return session_stats::Clock(SessionStatsLocal(unix_seconds)); }

int32_t SessionStatsReset()
{ return Config::Get().ui.battle_stats_reset_hour; }

int64_t SessionStatsToday()
{ return battle_stats::GameDay(SessionStatsLocal(SessionStatsNow()), SessionStatsReset()); }

// --- Server data ---

// A full list into the ledger; what came in waits to be put to its source. `chests` when opened chests came in the
// same answer, `fleets` the own fleets whose cargo it delivered; `groups` names the answer's parts for the log.
void SessionStatsResources(ByteString* bytes, bool chests, const std::vector<int64_t>& fleets,
                           const std::string& groups)
{
  const auto                               span = bytes->Span();
  session_stats_pb::ResourcesResponse      message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return;
  std::vector<std::pair<int64_t, int64_t>> amounts;
  amounts.reserve(static_cast<size_t>(message.resources_size()));
  for (const auto& resource : message.resources())
    amounts.emplace_back(resource.id(), resource.currentamount());
  std::scoped_lock lock(session_stats_mutex);
  const bool       first = !session_stats_ledger.Started();
  auto gains = session_stats_ledger.Update(amounts);
  session_stats_attribution.AddGains(SessionStatsNow(), chests, fleets, groups, std::move(gains),
                                     session_stats_ledger.LastSpent());
  if (first)
    spdlog::info("[SessionStats] session start: {} resources in the first full list", amounts.size());
}

// The own fleets in a deployed fleets part whose ships are among the ships part's (`ships` may be null); all of them
// when none is.
std::vector<int64_t> SessionStatsFleets(ByteString* deployed, ByteString* ships)
{
  std::vector<int64_t>                       all, changed;
  const auto                                 span = deployed->Span();
  session_stats_pb::MyDeployedFleetsResponse message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return all;
  std::unordered_set<int64_t> changed_ships;
  if (ships) {
    const auto                          ship_span = ships->Span();
    session_stats_pb::PlayerShipsResponse ship_message;
    if (ship_message.ParseFromArray(ship_span.data(), static_cast<int>(ship_span.size())))
      for (const auto& [id, ship] : ship_message.ships())
        changed_ships.insert(id);
  }
  for (const auto& [id, fleet] : message.fleets()) {
    all.push_back(id);
    if (std::ranges::any_of(fleet.shipids(), [&](int64_t ship) { return changed_ships.contains(ship); }))
      changed.push_back(id);
  }
  return changed.empty() ? all : changed;
}

void SessionStatsChests(ByteString* bytes)
{
  const auto                             span = bytes->Span();
  session_stats_pb::OpenedChestsResponse message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return;
  std::scoped_lock lock(session_stats_mutex);
  session_stats_chests += static_cast<int32_t>(message.openedchests_size());
}

void SessionStats_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                             ServiceResponse* service_response, MethodInfo* method)
{
  if (Config::Get().ui.session_stats && service_response && service_response->Is<ServiceResponse>()) {
    // Opened chests, and the fleets (with their ships) when the answer delivered a fleet's cargo.
    bool        chests = false, cargo = false;
    ByteString *deployed = nullptr, *ships = nullptr;
    std::string groups;
    for (auto* group : il2cpp::Items(service_response->EntityGroups()))
      if (group) {
        chests |= group->Type() == EntityGroup::Kind::OpenedChests;
        cargo |= group->Type() == EntityGroup::Kind::Fleets;
        if (group->Type() == EntityGroup::Kind::MyDeployedFleets)
          deployed = group->Group();
        else if (group->Type() == EntityGroup::Kind::Ships)
          ships = group->Group();
        groups += std::format("{}{}", groups.empty() ? "" : " ", static_cast<int32_t>(group->Type()));
      }
    const auto fleets = cargo && deployed ? SessionStatsFleets(deployed, ships) : std::vector<int64_t>();
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      auto* bytes = group ? group->Group() : nullptr;
      if (!bytes)
        continue;
      if (group->Type() == EntityGroup::Kind::Resources)
        SessionStatsResources(bytes, chests, fleets, groups);
      else if (group->Type() == EntityGroup::Kind::OpenedChests)
        SessionStatsChests(bytes);
    }
  }
  return original(_this, parsing_context, service_response, method);
}

// The game's bulk claim of a shop tab, by the player's click or the refinery_all button: a purchase in a refinery tab
// or a claim in the faction shop, so what comes in next goes to the refinery.
void SessionStats_BulkClaim_Hook(auto original, ShopSceneManager* _this, int64_t category)
{
  if (Config::Get().ui.session_stats && _this) {
    {
      std::scoped_lock lock(session_stats_mutex);
      session_stats_attribution.AddRefining(SessionStatsNow());
    }
    spdlog::info("[SessionStats] {} (tab {})", _this->IsRefiningCategory() ? "refinery purchase" : "faction shop claim",
                 static_cast<int32_t>(category));
  }
  original(_this, category);
}

// --- Specs ---

std::vector<BattleResultHeader*> SessionStatsHeaders()
{
  std::vector<BattleResultHeader*> headers;
  auto*                            manager = BattleResultsManager::Instance();
  auto*                            service = manager ? manager->service() : nullptr;
  auto*                            list    = service ? service->Headers() : nullptr;
  if (!list)
    return headers;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list)))
    if (header)
      headers.push_back(header);
  return headers;
}

// The game's SpecService, from the first battle header; null before there is one.
SpecService* SessionStatsSpecs()
{
  for (auto* header : SessionStatsHeaders())
    if (auto* service = header->specService())
      return service;
  return nullptr;
}

// The resource's internal id and plain name from its spec; empty while the spec is not found.
std::pair<std::string, std::string> SessionStatsResourceName(int64_t id, SpecService* specs)
{
  if (auto found = session_stats_names.find(id); found != session_stats_names.end())
    return found->second;
  auto* spec = specs ? specs->Call<"GetResourceSpec", il2cpp::Object*>(id) : nullptr;
  if (!spec)
    return {};
  return session_stats_names[id] = {il2cpp::ToUtf8(spec->Field<"resourceId_", Il2CppString*>()),
                                    il2cpp::ToUtf8(spec->Field<"name_", Il2CppString*>())};
}

// --- Battles ---

// The name of the own ship that flies `fleet_id`, as the fleet list shows it; empty when that fleet is not found.
std::string SessionStatsShipName(int64_t fleet_id)
{
  auto* bar     = unity::Newest<FleetBarViewController>();
  auto* context = bar ? bar->CanvasContext() : nullptr;
  if (!context)
    return {};
  for (auto* fleet : il2cpp::Items(context->FleetData()))
    if (fleet && fleet->Id() == fleet_id)
      return fleet->DisplayName();
  return {};
}

// The own ships destroyed in a battle, by name: a destroyed ship ends with 0 hull points; on the own station the
// station is the player's side. The fleet bar may no longer list a destroyed ship's fleet; the hull names it then.
std::vector<std::string> SessionStatsLost(BattleResultHeader* header, battle_stats::Kind kind)
{
  std::vector<std::string> lost;
  auto* summary = kind != battle_stats::Kind::kStation ? header->playerFleetSummary() : nullptr;
  if (!summary)
    return lost;
  const auto points = summary->FinalHullPoints();
  if (points.empty() || !std::ranges::all_of(points, [](int64_t value) { return value <= 0; }))
    return lost;
  auto name = SessionStatsShipName(header->PlayerFleetId());
  if (name.empty()) {
    auto* specs = header->specService();
    auto* hull  = specs ? specs->GetHull(header->PlayerShipHullId()) : nullptr;
    auto* ids   = hull ? hull->idRefs() : nullptr;
    name        = ids ? LocalizedShipName(ids->locaId()) : std::string();
    spdlog::info("[SessionStats] fleet {} of battle {} is not in the fleet bar; named by its hull: \"{}\"",
                 header->PlayerFleetId(), header->Id(), name);
  }
  lost.push_back(name);
  return lost;
}

// New battles into the session and into the day book; battles before the session go into the day book only.
void SessionStatsCountBattles()
{
  const auto   headers = SessionStatsHeaders();
  const auto   reset   = SessionStatsReset();
  SpecService* specs   = nullptr;
  int32_t      booked  = 0;
  for (auto* header : headers) {
    const auto id = header->Id();
    const bool in_session = session_stats_battles.Seen(id);
    const bool in_book    = session_stats_book.Seen(id);
    if (in_session && in_book)
      continue;
    const auto started = header->StartTime().UnixSeconds().value_or(SessionStatsNow());
    const auto kind    = battle_stats::KindOf(static_cast<int32_t>(header->Type()), header->IsPlayerStarbase(),
                                              header->IsEnemyStarbase(), header->IsArmadaBattle(),
                                              header->IsPlayerVersusPlayer());
    std::string hull;
    if (kind == battle_stats::Kind::kHostile) {
      if (!specs)
        specs = header->specService();
      auto* spec = specs ? specs->GetHull(header->EnemyShipHullId()) : nullptr;
      hull       = spec ? il2cpp::ToUtf8(spec->name()) : std::string();
      if (started >= session_stats_start && !session_stats::HostileGroup(hull)
          && session_stats_unmapped.size() < kSessionStatsUnmappedLog && session_stats_unmapped.insert(hull).second) {
        auto* ids = spec ? spec->idRefs() : nullptr;
        spdlog::info("[SessionStats] enemy hull without a group: {} \"{}\"", hull.empty() ? "(no spec)" : hull,
                     LocalizedShipName(ids ? ids->locaId() : 0));
      }
    }
    const auto group  = session_stats::GroupOf(kind, hull);
    const bool won    = header->IsPlayerWinner();
    const bool reward = header->Get<"HasReward", bool>();
    if (!in_session && session_stats_battles.Add(id, started, group, kind, won, reward)) {
      std::scoped_lock lock(session_stats_mutex);
      session_stats_attribution.AddBattle(id, started, kind, header->PlayerFleetId());
    }
    if (!in_book
        && session_stats_book.AddBattle(id, SessionStatsLocal(started), reset, group, kind, won, reward,
                                        SessionStatsLost(header, kind),
                                        started >= session_stats_start ? session_stats_start : 0))
      ++booked;
  }
  if (booked == 0)
    return;
  session_stats_book_dirty = true;
  static bool first = true;
  if (first)
    spdlog::info("[SessionStats] day book: counted {} battles from the game's list on start", booked);
  first = false;
}

// Puts the resource lists that waited long enough to their sources, all of them when `all`, and logs where each went.
void SessionStatsSettle(bool all = false)
{
  // The internal names, from the specs when not known yet; at the end only the ones known by then.
  SpecService*                specs  = nullptr;
  bool                        looked = all;
  const session_stats::NameOf name   = [&](int64_t id) {
    if (!looked && !session_stats_names.contains(id)) {
      specs  = SessionStatsSpecs();
      looked = true;
    }
    return SessionStatsResourceName(id, specs).first;
  };
  std::vector<session_stats::Attributed> settled;
  {
    std::scoped_lock lock(session_stats_mutex);
    settled =
        session_stats_attribution.Settle(all ? (std::numeric_limits<int64_t>::max)() : SessionStatsNow(), name);
  }
  for (const auto& list : settled) {
#ifdef NGO_WAR
    // Raided resources to the war balance, for raids on enemies without a battle report.
    if (list.source == session_stats::Source::kRaid && list.battle != 0)
      WarBalanceCargo(list.battle, list.gains, list.at);
#endif
    if (session_stats_attributions_logged >= kSessionStatsAttributionLog)
      return;
    if (++session_stats_attributions_logged == kSessionStatsAttributionLog)
      spdlog::info("[SessionStats] loot: further lists are not logged in this session");
    std::string gains;
    for (size_t i = 0; i < list.gains.size() && i < 6; ++i) {
      const auto internal = name(list.gains[i].first);
      gains += std::format("{}{} {}", i == 0 ? "" : ", ", internal.empty() ? std::to_string(list.gains[i].first)
                                                                            : internal,
                           session_stats::Signed(list.gains[i].second));
    }
    if (list.gains.size() > 6)
      gains += std::format(" and {} more", list.gains.size() - 6);
    std::string why;
    if (list.battle != 0)
      why = std::format(", battle {} of fleet {} started {}, {} s before", list.battle, list.fleet,
                        SessionStatsClockOf(list.started), list.at - list.started);
    if (list.event != 0)
      why = std::format(", reward of event {}", list.event);
    std::string fleets;
    for (const auto fleet : list.fleets)
      fleets += std::format("{}{}", fleets.empty() ? "" : " ", fleet);
    spdlog::info("[SessionStats] loot of {} to {} (by {}{}): {} (answer parts {}; cargo of fleets {})",
                 SessionStatsClockOf(list.at), session_stats::kSourceNames[static_cast<size_t>(list.source)],
                 list.rule, why, gains, list.groups, fleets.empty() ? "none" : fleets);
  }
}

// --- The day book ---

std::optional<toml::table> SessionStatsReadFile(std::string_view file)
{
  const auto      path = File::Path(file);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return std::nullopt;
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name = path.u8string();
    return toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
  } catch (const std::exception& exception) {
    spdlog::warn("[SessionStats] could not read {}: {}", file, exception.what());
    return std::nullopt;
  }
}

// Replaces the file as a whole; false, with the old one left as it is, when that fails.
bool SessionStatsWriteFile(std::string_view file, const std::string& text)
{
  const auto path      = File::Path(file);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.close();
    if (!stream) {
      spdlog::warn("[SessionStats] could not write {}", file);
      return false;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[SessionStats] could not replace {}: {}", file, error.message());
  return !error;
}

// Reads the kept days, or on the first start takes over what the battle statistics' file has from before the book.
void SessionStatsLoadLifetime()
{
  std::error_code error;
  const auto      size = std::filesystem::file_size(File::Path(kSessionStatsLifetimeFile), error);
  // An error other than "not there" is a file that cannot be read now, not a first start.
  if ((error && error != std::errc::no_such_file_or_directory) || (!error && size > 0)) {
    if (const auto root = SessionStatsReadFile(kSessionStatsLifetimeFile))
      session_stats_lifetime = lifetime_stats::Archive::FromToml(*root);
    if (session_stats_lifetime)
      spdlog::info("[SessionStats] lifetime: read {} days from {}", session_stats_lifetime->Lines().size(),
                   kSessionStatsLifetimeFile);
    else
      spdlog::warn("[SessionStats] lifetime: {} is not readable; it stays as it is and the day book keeps its days",
                   kSessionStatsLifetimeFile);
    return;
  }
  session_stats_lifetime.emplace();
  session_stats_lifetime_dirty = true;
  size_t taken                 = 0;
  if (const auto root = SessionStatsReadFile(kSessionStatsBattleFile))
    taken = session_stats_lifetime->Import(*root, session_stats_book);
  spdlog::info("[SessionStats] lifetime: starting, with {} days from {}", taken, kSessionStatsBattleFile);
}

// Renames the unreadable day book. False when that did not work: the file must then not be written over.
bool SessionStatsSetBookAside()
{
  const auto aside = session_stats::SetAside(File::Path(kSessionStatsBookFile), SessionStatsLocal(SessionStatsNow()));
  if (!aside) {
    spdlog::warn("[SessionStats] day book: {} is not readable and could not be renamed; not saving over it",
                 kSessionStatsBookFile);
    return false;
  }
  session_stats_book_unread = false;
  spdlog::warn("[SessionStats] day book: {} was not readable; kept as {}, starting a new one", kSessionStatsBookFile,
               aside->filename().string());
  return true;
}

// Puts the days the book is about to drop into the lifetime file. True when they are safely in it.
bool SessionStatsKeepExpired(int64_t today)
{
  if (!session_stats_lifetime)
    return false;
  if (const auto kept = session_stats_lifetime->KeepExpired(session_stats_book, today)) {
    session_stats_lifetime_dirty = true;
    spdlog::info("[SessionStats] lifetime: {} more days, {} in all", kept, session_stats_lifetime->Lines().size());
  }
  if (!session_stats_lifetime_dirty)
    return true;
  std::ostringstream text;
  text << "# Dauerhafte Statistik der NGO-Mod: jeder Spieltag, der aus dem Tagesbuch fällt, als kurze Zeile (Kämpfe,\n"
       << "# Siege, Niederlagen, Verluste, Kisten, Spielzeit in Sekunden, Ruf), dazu die Rohstoffe als Gesamtsumme.\n"
       << "# Nur auf diesem PC. Die Mod schreibt diese Datei selbst; gelöschte Tage kommen nicht wieder.\n\n"
       << session_stats_lifetime->ToToml() << '\n';
  session_stats_lifetime_dirty = !SessionStatsWriteFile(kSessionStatsLifetimeFile, text.str());
  return !session_stats_lifetime_dirty;
}

// Reads the day book, or takes over the battle statistics' file on the first start. A book that cannot be read is
// renamed and kept; a new one is started.
void SessionStatsLoadBook()
{
  session_stats_book_loaded = true;
  const auto      path      = File::Path(kSessionStatsBookFile);
  std::error_code error;
  // Twice, as another program may hold the file for a moment.
  for (int attempt = 0; attempt < 2 && std::filesystem::exists(path, error); ++attempt) {
    if (attempt > 0)
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (const auto root = SessionStatsReadFile(kSessionStatsBookFile);
        root && session_stats::Book::Readable(*root)) {
      session_stats_book        = session_stats::Book::FromToml(*root);
      session_stats_book_unread = false;
      spdlog::info("[SessionStats] day book: read {} days from {}", session_stats_book.Days().size(),
                   kSessionStatsBookFile);
      return;
    }
    session_stats_book_unread = true;
  }
  if (session_stats_book_unread)
    SessionStatsSetBookAside();
  if (auto root = SessionStatsReadFile(kSessionStatsBattleFile)) {
    session_stats_book.Import(*root);
    session_stats_book_dirty = true;
    spdlog::info("[SessionStats] day book: took over {} days from {}", session_stats_book.Days().size(),
                 kSessionStatsBattleFile);
  }
}

void SessionStatsSaveBook()
{
  if (!session_stats_book_dirty || !session_stats_book_loaded)
    return;
  session_stats_saved = SessionStatsClock::now();
  if (session_stats_book_unread && !SessionStatsSetBookAside())
    return;
  session_stats_book_dirty = false;
  // A day leaves the book only once it is in the lifetime file.
  if (const auto today = SessionStatsToday(); SessionStatsKeepExpired(today))
    session_stats_book.Prune(today);
  std::ostringstream text;
  text << "# Tagesbuch der NGO-Mod (Statistik): je Spieltag Kämpfe, Verluste, Beute, Kisten, Spielzeit\n"
       << "# und Sitzungen.\n"
       << "# Die Mod schreibt diese Datei selbst; recent sind die zuletzt gezählten Kämpfe.\n\n"
       << session_stats_book.ToToml() << '\n';
  SessionStatsWriteFile(kSessionStatsBookFile, text.str());
}

// Writes the session's time played, resources, chests and reputation since the last time into the day book.
void SessionStatsFlush()
{
  if (!session_stats_book_loaded || session_stats_start == 0)
    return;
  session_stats_flushed = SessionStatsClock::now();
  const auto reset      = SessionStatsReset();
  const auto local      = SessionStatsLocal(SessionStatsNow());
  if (session_stats_played_until == 0)
    session_stats_played_until = SessionStatsLocal(session_stats_start);
  if (local > session_stats_played_until) {
    session_stats_book.Played(session_stats_start, session_stats_played_until, local, reset);
    session_stats_played_until = local;
    session_stats_book_dirty   = true;
  }
  session_stats::Ledger        ledger;
  session_stats::SourceAmounts by_source;
  int32_t                      chests = 0;
  {
    std::scoped_lock lock(session_stats_mutex);
    ledger    = session_stats_ledger;
    by_source = session_stats_attribution.Gained();
    chests    = session_stats_chests;
  }
  session_stats::SourceAmounts sources;
  bool                         sourced = false;
  for (size_t i = 0; i < session_stats::kSources; ++i)
    for (const auto& [id, amount] : by_source[i]) {
      auto& booked = session_stats_booked_sources[i][id];
      if (amount > booked) {
        sources[i][id] = amount - booked;
        sourced        = true;
      }
      booked = amount;
    }
  std::map<int64_t, int64_t> gained, spent;
  for (const auto id : ledger.Moved()) {
    if (const auto more = ledger.Gained(id) - session_stats_booked_gained[id]; more > 0)
      gained[id] = more;
    if (const auto more = ledger.Spent(id) - session_stats_booked_spent[id]; more > 0)
      spent[id] = more;
    session_stats_booked_gained[id] = ledger.Gained(id);
    session_stats_booked_spent[id]  = ledger.Spent(id);
  }
  int64_t reputation = 0;
  for (const auto& faction : session_stats::kFactions) {
    if (const auto found = gained.find(faction.reputation); found != gained.end())
      reputation += found->second;
    if (const auto found = spent.find(faction.reputation); found != spent.end())
      reputation -= found->second;
  }
  const auto new_chests       = chests - session_stats_booked_chests;
  session_stats_booked_chests = chests;
  if (gained.empty() && spent.empty() && new_chests == 0 && !sourced)
    return;
  session_stats_book.Moved(session_stats_start, local, reset, gained, spent, new_chests, reputation, sources);
  session_stats_book_dirty = true;
}

// --- Events ---

// The instance getter get_<name> without parameters of the object's class or a parent; cached per class.
const MethodInfo* SessionStatsGetter(il2cpp::Object* object, std::string_view name)
{
  static auto& cache = *new std::map<std::pair<Il2CppClass*, std::string>, const MethodInfo*>;
  if (!object)
    return nullptr;
  const auto key = std::pair{object->klass, std::string(name)};
  if (auto found = cache.find(key); found != cache.end())
    return found->second;
  const auto        wanted = "get_" + std::string(name);
  const MethodInfo* getter = nullptr;
  for (auto* base = object->klass; base && !getter; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(base, &iter))
      if (method->parameters_count == 0 && !(method->flags & METHOD_ATTRIBUTE_STATIC) && method->methodPointer
          && wanted == method->name) {
        getter = method;
        break;
      }
  }
  return cache[key] = getter;
}

// A number, flag or enum property as a number; 0 when there is none.
double SessionStatsNumber(il2cpp::Object* object, std::string_view name)
{
  const auto* getter = SessionStatsGetter(object, name);
  const auto* type   = getter ? getter->return_type : nullptr;
  if (!type || type->byref)
    return 0;
  auto*      klass = il2cpp_class_from_type(type);
  const auto kind  = type->type;
  const bool flag  = kind == IL2CPP_TYPE_BOOLEAN;
  const bool whole = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
                     || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
  if (!flag && !whole && kind != IL2CPP_TYPE_R4 && kind != IL2CPP_TYPE_R8)
    return 0;
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  if (!result)
    return 0;
  void* data = il2cpp_object_unbox(result);
  if (flag)
    return *static_cast<bool*>(data) ? 1 : 0;
  if (kind == IL2CPP_TYPE_R4)
    return *static_cast<float*>(data);
  if (kind == IL2CPP_TYPE_R8)
    return *static_cast<double*>(data);
  uint32_t   alignment = 0;
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return 0;
  int64_t value = 0;
  std::memcpy(&value, data, static_cast<size_t>(size));
  if (size < 8 && kind != IL2CPP_TYPE_U1 && kind != IL2CPP_TYPE_U2 && kind != IL2CPP_TYPE_U4
      && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return static_cast<double>(value);
}

bool SessionStatsFlag(il2cpp::Object* object, std::string_view name)
{ return SessionStatsNumber(object, name) != 0; }

std::string SessionStatsText(il2cpp::Object* object, std::string_view name)
{
  const auto* getter = SessionStatsGetter(object, name);
  const auto* type   = getter ? getter->return_type : nullptr;
  if (!type || type->byref || type->type != IL2CPP_TYPE_STRING)
    return {};
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  return result ? il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(result)) : std::string();
}

// A TimeSpan property in seconds; 0 when there is none.
int64_t SessionStatsSeconds(il2cpp::Object* object, std::string_view name)
{
  const auto* getter = SessionStatsGetter(object, name);
  const auto* type   = getter ? getter->return_type : nullptr;
  auto*       klass  = type && !type->byref && type->type == IL2CPP_TYPE_VALUETYPE ? il2cpp_class_from_type(type)
                                                                                    : nullptr;
  if (!klass || std::string_view(il2cpp_class_get_name(klass)) != "TimeSpan")
    return 0;
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  if (!result)
    return 0;
  int64_t ticks = 0;
  std::memcpy(&ticks, il2cpp_object_unbox(result), sizeof(ticks));
  return ticks / 10000000;
}

il2cpp::Object* SessionStatsChild(il2cpp::Object* object, std::string_view name)
{
  const auto* getter = SessionStatsGetter(object, name);
  const auto* type   = getter ? getter->return_type : nullptr;
  if (!type || type->byref
      || (type->type != IL2CPP_TYPE_CLASS && type->type != IL2CPP_TYPE_OBJECT && type->type != IL2CPP_TYPE_GENERICINST))
    return nullptr;
  return static_cast<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(getter, object, nullptr));
}

// TryGetTournaments(EventCategories[] { category }, out List<ITournament>).
std::vector<il2cpp::Object*> SessionStatsTournamentList(SessionStatsTournaments* manager, int64_t category)
{
  static const il2cpp::Method method = SessionStatsTournaments::Class::Method("TryGetTournaments", 2);
  const auto*                 info   = method.Info();
  std::vector<il2cpp::Object*> items;
  if (!info || info->parameters_count != 2)
    return items;
  auto*      array_class = il2cpp_class_from_type(info->parameters[0]);
  auto*      element     = array_class ? array_class->element_class : nullptr;
  uint32_t   alignment   = 0;
  const auto size        = element ? il2cpp_class_value_size(element, &alignment) : 0;
  auto*      array       = element ? il2cpp::Array<uint8_t>::New(element, 1) : nullptr;
  if (!array || size <= 0 || size > 8)
    return items;
  std::memcpy(array->data(), &category, static_cast<size_t>(size));
  il2cpp::Object* list   = nullptr;
  void*           args[] = {array, &list};
  auto*           result = il2cpp::detail::InvokeBoxed(info, manager, args);
  if (!result || !*static_cast<bool*>(il2cpp_object_unbox(result)) || !list)
    return items;
  for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::List<il2cpp::Object*>*>(list)))
    if (item)
      items.push_back(item);
  return items;
}

// The leaderboard as the panel shows it; none when it does not run, is no leaderboard or has no place for the player.
std::optional<session_stats::Event> SessionStatsEvent(il2cpp::Object* item)
{
  if (!SessionStatsFlag(item, "IsActive") || !SessionStatsFlag(item, "IsRankProgression"))
    return std::nullopt;
  auto*      player = SessionStatsChild(item, "LocalPlayer");
  const auto rank   = player ? static_cast<int64_t>(SessionStatsNumber(player, "Position")) : 0;
  if (rank <= 0)
    return std::nullopt;
  auto* timer = SessionStatsChild(item, "Timer");
  auto  left  = timer ? SessionStatsSeconds(timer, "RemainingTime") : 0;
  if (left <= 0)
    if (auto* expiry = SessionStatsChild(item, "ExpiryTimer"))
      left = SessionStatsSeconds(expiry, "RemainingTime");
  if (left <= 0)
    return std::nullopt;
  session_stats::Event event;
  event.id        = static_cast<int64_t>(SessionStatsNumber(item, "EventId"));
  event.remaining = left;
  event.scope     = SessionStatsFlag(item, "IsSoloParticipation")       ? session_stats::Scope::kSolo
                    : SessionStatsFlag(item, "IsAllianceParticipation") ? session_stats::Scope::kAlliance
                                                                        : session_stats::Scope::kServer;
  auto* meta      = SessionStatsChild(item, "MetaData");
  event.cross     = meta && SessionStatsFlag(meta, "IsCrossServer");
  event.rank      = rank;
  event.ranked    = true;
  // A leaderboard's PointsAccumulated is only 1; the points are the player's entry in the ranking.
  event.score = static_cast<int64_t>(SessionStatsNumber(player, "ScoreDouble"));
  event.next_reward = static_cast<int64_t>(SessionStatsNumber(item, "NextRewardScorePosition"));
  auto asset        = SessionStatsText(item, "LiveOpsImageId");
  if (asset.empty() || asset == "None")
    asset = SessionStatsText(item, "MarketingImageId");
  event.title = session_stats::TitleFromAsset(asset);
  event.asset = meta ? SessionStatsText(meta, "VisualAsset") : std::string();
  return event;
}

void SessionStatsReadEvents()
{
  auto* manager = SessionStatsTournaments::Class::Field<"s_instance", SessionStatsTournaments*>();
  if (!manager)
    return;
  std::vector<session_stats::Event> events;
  std::set<int64_t>                 seen;
  for (const auto category : kSessionStatsCategories)
    for (auto* item : SessionStatsTournamentList(manager, category))
      if (auto event = SessionStatsEvent(item); event && seen.insert(event->id).second) {
        session_stats_event_log.See(*event);
        events.push_back(std::move(*event));
      }
  session_stats_events = session_stats::Running(std::move(events));
  std::string line;
  for (const auto& event : session_stats_events)
    line += std::format("\n  {} {} (id {}): {}{} Pkt., noch {}", session_stats::Tag(event), event.title, event.id,
                        event.rank > 0 ? std::format("#{}, ", event.rank) : std::string(), event.score,
                        session_stats::TimeLeft(event.remaining));
  std::string ids;
  for (const auto& event : session_stats_events)
    ids += std::to_string(event.id) + ",";
  if (ids == session_stats_events_logged)
    return;
  session_stats_events_logged = ids;
  spdlog::info("[SessionStats] {} running events:{}", session_stats_events.size(), line);
}

// Looks at every event's reward counter (also milestone events') and at the daily goals' chest row's; a counter that
// went up by n is n rewards paid now.
void SessionStatsReadClaims()
{
  auto* manager = SessionStatsTournaments::Class::Field<"s_instance", SessionStatsTournaments*>();
  if (!manager)
    return;
  const auto now  = SessionStatsNow();
  const auto read = [&](int64_t category, bool daily) {
    for (auto* item : SessionStatsTournamentList(manager, category)) {
      const auto id    = static_cast<int64_t>(SessionStatsNumber(item, "EventId"));
      const auto index = static_cast<int64_t>(SessionStatsNumber(item, "LastClaimedRewardIndex"));
      const auto paid  = id == 0 ? 0 : session_stats_counters.See(id, index);
      if (paid <= 0)
        continue;
      {
        std::scoped_lock lock(session_stats_mutex);
        for (int64_t i = 0; i < paid; ++i)
          session_stats_attribution.AddClaim(now, id, daily);
      }
      if (daily) {
        spdlog::info("[SessionStats] daily goals' chest row {} paid {} chest(s), up to {}", id, paid, index);
        continue;
      }
      auto asset = SessionStatsText(item, "LiveOpsImageId");
      if (asset.empty() || asset == "None")
        asset = SessionStatsText(item, "MarketingImageId");
      spdlog::info("[SessionStats] event {} ({}) paid reward {}", id, session_stats::TitleFromAsset(asset), index);
    }
  };
  for (const auto category : kSessionStatsCategories)
    read(category, false);
  read(kSessionStatsDailyChests, true);
}

// --- Event pictures ---

struct SessionStatsCarousel : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Tournaments", "TournamentSelectionCarouselWidget">;
};
struct SessionStatsDetail : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Tournaments", "TournamentDetailSectionViewController">;
};
struct SessionStatsRawImage : il2cpp::Object {
  using Class = il2cpp::Class<"UnityEngine.UI", "UnityEngine.UI", "RawImage">;
};

struct SessionStatsRenderTexture : il2cpp::Object {
  using Class = il2cpp::Class<"UnityEngine.CoreModule", "UnityEngine", "RenderTexture">;
};
struct SessionStatsGraphics : il2cpp::Object {
  using Class = il2cpp::Class<"UnityEngine.CoreModule", "UnityEngine", "Graphics">;
};

// The size of the mod's own copy of an event's picture, which the game cannot throw away.
constexpr int32_t kSessionStatsArtSize = 256;
// HideFlags.DontUnloadUnusedAsset: the copy stays when the game unloads unused pictures.
constexpr int32_t kSessionStatsKeepLoaded = 32;

// A picture to show: a texture (the mod's copy, or a sprite sheet the game keeps loaded), its size and the part of it
// to show, in pixels; for a copy the name of the game's picture it was copied from.
struct SessionStatsArt {
  il2cpp::GcHandle texture;
  float            width  = 0;
  float            height = 0;
  unity::Rect      region{};
  std::string      source;
  // A copy the mod can save as PNG, and whether it is saved.
  bool readable = false;
  bool stored   = false;
};
// The copies kept over a restart: a folder in the mod's directory with the pictures and their list.
constexpr std::string_view kSessionStatsPictureDir   = "community_patch_event_pictures";
constexpr std::string_view kSessionStatsPictureIndex = "pictures.toml";
auto& session_stats_pictures        = *new session_stats::PictureIndex;
bool  session_stats_pictures_loaded = false;
// The copies of each event's own picture, by event id, as its event screen showed it; the generic pictures by name.
auto&                         session_stats_art     = *new std::unordered_map<int64_t, SessionStatsArt>;
auto&                         session_stats_sprites = *new std::unordered_map<std::string, SessionStatsArt>;
// Per event, which picture its card shows, so each change is logged once.
auto&                         session_stats_art_used = *new std::unordered_map<int64_t, std::string>;
SessionStatsClock::time_point session_stats_art_checked{};
SessionStatsClock::time_point session_stats_sprites_scanned{};
bool                          session_stats_sprites_ever = false;
bool                          session_stats_copy_failed  = false;

// The reference field `name` of the object or a parent, read from memory; null for anything else.
il2cpp::Object* SessionStatsField(il2cpp::Object* object, std::string_view name, bool by_type = false)
{
  for (auto* base = object ? object->klass : nullptr; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(base, &iter)) {
      const auto* type  = field->type;
      auto*       klass = type ? il2cpp_class_from_type(type) : nullptr;
      if (!klass || (type->attrs & FIELD_ATTRIBUTE_STATIC))
        continue;
      if (name != (by_type ? std::string_view(il2cpp_class_get_name(klass)) : std::string_view(field->name)))
        continue;
      const bool reference = type->type == IL2CPP_TYPE_CLASS || type->type == IL2CPP_TYPE_OBJECT
                             || (type->type == IL2CPP_TYPE_GENERICINST && !il2cpp_class_is_valuetype(klass));
      if (!reference)
        return nullptr;
      il2cpp::Object* value = nullptr;
      std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
      return value;
    }
  }
  return nullptr;
}

// A whole-number field `name` of the object or a parent, read from memory; 0 when there is none.
int64_t SessionStatsFieldNumber(il2cpp::Object* object, std::string_view name)
{
  for (auto* base = object ? object->klass : nullptr; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(base, &iter)) {
      if (name != field->name)
        continue;
      const auto* type = field->type;
      if (!type || (type->attrs & FIELD_ATTRIBUTE_STATIC) || type->type < IL2CPP_TYPE_I1
          || type->type > IL2CPP_TYPE_U8)
        return 0;
      uint32_t   alignment = 0;
      auto*      klass     = il2cpp_class_from_type(type);
      const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
      int64_t    value     = 0;
      if (size == 4) {
        int32_t narrow = 0;
        std::memcpy(&narrow, reinterpret_cast<const char*>(object) + field->offset, sizeof(narrow));
        value = narrow;
      } else if (size == 8) {
        std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
      }
      return value;
    }
  }
  return 0;
}

// The active loaded instances of T, when T is a Unity object.
template <typename T> std::vector<il2cpp::Object*> SessionStatsLoaded()
{
  static const bool unity_object = [] {
    auto* klass  = T::Class::Raw();
    auto* object = unity::UnityObject::Class::Raw();
    return klass && object && il2cpp_class_is_assignable_from(object, klass);
  }();
  std::vector<il2cpp::Object*> found;
  auto*                        array = unity_object ? unity::FindObjectsOfType<T>() : nullptr;
  for (size_t index = 0; array && index < array->size(); ++index)
    if (auto* item = (*array)[index])
      found.push_back(item);
  return found;
}

// The picture an image downloader of the event screen shows: the downloaded texture of its RawImage, none before the
// download (the game's pictures are named by a hash, ".png").
unity::Texture2D* SessionStatsDownloaded(il2cpp::Object* downloader)
{
  auto* raw     = SessionStatsField(downloader, "_rawImage");
  auto* texture = raw ? SessionStatsChild(raw, "texture") : nullptr;
  auto* klass   = unity::Texture2D::Class::Raw();
  if (!texture || !klass || !il2cpp_class_is_assignable_from(klass, texture->klass) || !unity::Alive(texture))
    return nullptr;
  const auto name = SessionStatsText(texture, "name");
  if (!name.ends_with(".png") && !name.ends_with(".jpg"))
    return nullptr;
  return static_cast<unity::Texture2D*>(texture);
}

// Copies the game's picture of an event, shrunk on the graphics card, into a texture of the mod's own: the game throws
// its pictures away when its event screen closes. A living copy of the same picture stays.
void SessionStatsKeepArt(int64_t event, unity::Texture2D* texture)
{
  if (event == 0 || !texture || session_stats_copy_failed)
    return;
  const auto name = SessionStatsText(texture, "name");
  auto&      art  = session_stats_art[event];
  if (art.source == name && unity::Alive(art.texture.Get<il2cpp::Object>()))
    return;
  const auto width  = texture->width();
  const auto height = texture->Get<"height", int32_t>();
  if (width <= 0 || height <= 0)
    return;
  auto* copy = il2cpp::New<SessionStatsRenderTexture>(kSessionStatsArtSize, kSessionStatsArtSize, int32_t{0});
  if (!copy) {
    session_stats_copy_failed = true;
    spdlog::warn("[SessionStats] cannot make a texture for the event pictures; they stay off");
    return;
  }
  copy->Set<"hideFlags">(kSessionStatsKeepLoaded);
  SessionStatsGraphics::Class::Call<"Blit", void>(texture, copy);
  constexpr auto size = static_cast<float>(kSessionStatsArtSize);
  // Read back into a plain texture, which can be saved as PNG and keeps its pixels when the graphics device resets;
  // the render texture stays only when that fails.
  il2cpp::Object* kept = copy;
  // Texture2D(width, height, TextureFormat.RGBA32, mipChain).
  auto* readable = il2cpp::New<unity::Texture2D>(kSessionStatsArtSize, kSessionStatsArtSize, int32_t{4}, false);
  if (readable) {
    auto* previous = SessionStatsRenderTexture::Class::Get<"active", SessionStatsRenderTexture*>();
    SessionStatsRenderTexture::Class::Set<"active">(copy);
    readable->Call<"ReadPixels", void>(unity::Rect{0, 0, size, size}, int32_t{0}, int32_t{0});
    readable->Call<"Apply", void>(false, false);
    SessionStatsRenderTexture::Class::Set<"active">(previous);
    readable->Set<"hideFlags">(kSessionStatsKeepLoaded);
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(copy);
    kept = readable;
  }
  const bool again = !art.source.empty();
  art.texture      = il2cpp::GcHandle::Strong(kept);
  art.width        = size;
  art.height       = size;
  art.region       = {0, 0, size, size};
  art.source       = name;
  art.readable     = readable != nullptr;
  art.stored       = false;
  spdlog::info("[SessionStats] picture of event {}: {} ({}x{}) copied{}{}", event, name, width, height,
               again ? " again" : "", readable ? "" : " (not readable: for this session only)");
}

// While the game's event screen is open: the pictures of its event cards and of its detail view.
void SessionStatsCollectArt()
{
  for (auto* card : SessionStatsLoaded<SessionStatsCarousel>()) {
    auto* context    = SessionStatsField(card, "TournamentSelectionCarouselWidgetContext", true);
    auto* tournament = SessionStatsField(context, "<Tournament>k__BackingField");
    if (tournament)
      SessionStatsKeepArt(static_cast<int64_t>(SessionStatsNumber(tournament, "EventId")),
                          SessionStatsDownloaded(SessionStatsField(card, "_iconImageDownloader")));
  }
  for (auto* detail : SessionStatsLoaded<SessionStatsDetail>()) {
    auto* context = SessionStatsField(detail, "TournamentDetailSectionViewControllerContext", true);
    SessionStatsKeepArt(SessionStatsFieldNumber(context, "SelectedEventId"),
                        SessionStatsDownloaded(SessionStatsField(detail, "_iconImageDownload")));
  }
}

// The game's generic event pictures ("Event_Eliminator"), found among the loaded sprites; looked for again at most
// every 2 minutes while one is missing.
void SessionStatsFindSprites(const std::vector<session_stats::Event>& events)
{
  bool missing = false;
  for (const auto& event : events)
    if (!event.asset.empty() && !session_stats_art.contains(event.id)
        && !session_stats_sprites.contains("Event_" + event.asset))
      missing = true;
  if (!missing || (session_stats_sprites_ever
                   && SessionStatsClock::now() - session_stats_sprites_scanned < kSessionStatsSpritePeriod))
    return;
  session_stats_sprites_ever    = true;
  session_stats_sprites_scanned = SessionStatsClock::now();
  auto*       sprites = unity::FindObjectsOfTypeAll<unity::Sprite>();
  std::string found;
  for (size_t index = 0; sprites && index < sprites->size(); ++index) {
    auto* sprite = (*sprites)[index];
    if (!sprite)
      continue;
    const auto name = il2cpp::ToUtf8(sprite->Get<"name", Il2CppString*>());
    if (!name.starts_with("Event_") || name.ends_with("_THUMB") || session_stats_sprites.contains(name))
      continue;
    auto*      texture = sprite->Get<"texture", unity::Texture2D*>();
    const auto rect    = sprite->Get<"rect", unity::Rect>();
    if (!texture || rect.width <= 0 || rect.height <= 0)
      continue;
    auto& art   = session_stats_sprites[name];
    art.texture = il2cpp::GcHandle::Strong(texture);
    art.width   = static_cast<float>(texture->width());
    art.height  = static_cast<float>(texture->Get<"height", int32_t>());
    art.region  = rect;
    found += std::format(" {} ({}, {:.0f}x{:.0f} of {:.0f}x{:.0f});", name, SessionStatsText(texture, "name"),
                         rect.width, rect.height, art.width, art.height);
  }
  std::string wanted;
  for (const auto& event : events)
    if (!event.asset.empty() && wanted.find("Event_" + event.asset) == std::string::npos)
      wanted += " Event_" + event.asset;
  spdlog::info("[SessionStats] generic event pictures: {} known, wanted:{}; new:{}", session_stats_sprites.size(),
               wanted.empty() ? " none" : wanted, found.empty() ? " none" : found);
}

// The picture for an event: the copy of the game's own, else its generic one; null when there is none or it is gone.
// Each change of what an event's card shows is logged once.
const SessionStatsArt* SessionStatsArtOf(const session_stats::Event& event)
{
  const SessionStatsArt* art = nullptr;
  std::string            used;
  const auto             own = session_stats_art.find(event.id);
  if (own != session_stats_art.end() && unity::Alive(own->second.texture.Get<il2cpp::Object>())) {
    art  = &own->second;
    used = "own picture " + own->second.source;
  } else {
    used           = own != session_stats_art.end() ? "own picture gone" : "no own picture yet";
    const auto key = "Event_" + event.asset;
    if (auto found = session_stats_sprites.find(key); event.asset.empty() || found == session_stats_sprites.end())
      used += event.asset.empty() ? ", no generic name" : ", no " + key;
    else if (!unity::Alive(found->second.texture.Get<il2cpp::Object>()))
      used += ", " + key + " gone";
    else {
      art  = &found->second;
      used += ", generic " + key;
    }
  }
  if (auto& logged = session_stats_art_used[event.id]; logged != used) {
    logged = used;
    spdlog::info("[SessionStats] card of event {} ({}): {}", event.id, event.title, used);
  }
  return art;
}

// --- Event pictures kept over a restart ---

std::filesystem::path SessionStatsPictureDir()
{ return File::Path(kSessionStatsPictureDir); }

void SessionStatsSavePictureIndex()
{
  std::error_code error;
  std::filesystem::create_directories(SessionStatsPictureDir(), error);
  const auto path      = SessionStatsPictureDir() / File::FromUtf8(kSessionStatsPictureIndex);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << "# Bilder der laufenden Events für die Statistik der NGO-Mod; die Mod schreibt diese Datei selbst.\n\n"
         << session_stats_pictures.ToToml() << '\n';
    if (!file) {
      spdlog::warn("[SessionStats] could not write the event pictures' list");
      return;
    }
  }
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[SessionStats] could not replace the event pictures' list: {}", error.message());
}

// Reads the kept pictures of the events that still run, drops the ended ones and deletes the picture files no event
// uses any more. Once per game start.
void SessionStatsLoadPictures()
{
  session_stats_pictures_loaded = true;
  const auto      dir = SessionStatsPictureDir();
  std::error_code error;
  if (!std::filesystem::is_directory(dir, error))
    return;
  const auto index_path = dir / File::FromUtf8(kSessionStatsPictureIndex);
  if (std::filesystem::exists(index_path, error)) {
    try {
      const auto name = index_path.u8string();
      session_stats_pictures = session_stats::PictureIndex::FromToml(
          toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())));
    } catch (const std::exception& exception) {
      spdlog::warn("[SessionStats] could not read the event pictures' list: {}", exception.what());
    }
  }
  const bool expired = session_stats_pictures.Expire(SessionStatsNow());
  // Each file decoded once, shared by the events that use it.
  std::unordered_map<std::string, il2cpp::GcHandle> decoded;
  int32_t                                           loaded = 0;
  for (const auto& [event, entry] : session_stats_pictures.Entries()) {
    auto& handle = decoded[entry.picture];
    if (!handle.Get()) {
      std::ifstream        file(dir / File::FromUtf8(entry.picture), std::ios::binary);
      std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      auto*                texture = bytes.empty() ? nullptr : unity::Texture2D::Decode(bytes.data(), bytes.size());
      if (!texture)
        continue;
      texture->Set<"hideFlags">(kSessionStatsKeepLoaded);
      handle = il2cpp::GcHandle::Strong(texture);
    }
    auto* texture = handle.Get<unity::Texture2D>();
    auto& art     = session_stats_art[event];
    art.texture   = il2cpp::GcHandle::Strong(texture);
    art.width     = static_cast<float>(texture->width());
    art.height    = static_cast<float>(texture->height());
    art.region    = {0, 0, art.width, art.height};
    art.source    = entry.picture;
    art.readable  = true;
    art.stored    = true;
    ++loaded;
  }
  // Only picture files of the mod's own naming go.
  const auto used    = session_stats_pictures.Pictures();
  int32_t    removed = 0;
  for (const auto& item : std::filesystem::directory_iterator(dir, error)) {
    const auto file = item.path().filename().u8string();
    const auto name = std::string(file.begin(), file.end());
    if (session_stats::PictureIndex::ValidName(name) && !used.contains(name) && std::filesystem::remove(item, error))
      ++removed;
  }
  if (expired)
    SessionStatsSavePictureIndex();
  spdlog::info("[SessionStats] kept event pictures: {} events loaded, {} files removed", loaded, removed);
}

// Saves the copies of the running events' pictures that are not saved yet, with when the event ends.
void SessionStatsStorePictures()
{
  if (!session_stats_pictures_loaded)
    return;
  const auto now     = SessionStatsNow();
  bool       changed = false;
  for (const auto& event : session_stats_events) {
    auto found = session_stats_art.find(event.id);
    if (found == session_stats_art.end())
      continue;
    auto& art     = found->second;
    auto* texture = art.texture.Get<unity::Texture2D>();
    if (art.stored || !art.readable || !session_stats::PictureIndex::ValidName(art.source) || !unity::Alive(texture))
      continue;
    art.stored = true;
    std::error_code error;
    std::filesystem::create_directories(SessionStatsPictureDir(), error);
    const auto path = SessionStatsPictureDir() / File::FromUtf8(art.source);
    if (!std::filesystem::exists(path, error)) {
      using ImageConversion = il2cpp::Class<"UnityEngine.ImageConversionModule", "UnityEngine", "ImageConversion">;
      auto*         png     = ImageConversion::Call<"EncodeToPNG", il2cpp::Array<uint8_t>*>(texture);
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      if (png && png->size() > 0)
        file.write(reinterpret_cast<const char*>(png->data()), static_cast<std::streamsize>(png->size()));
      if (!png || png->size() == 0 || !file) {
        file.close();
        std::filesystem::remove(path, error);
        spdlog::warn("[SessionStats] could not save the picture of event {}", event.id);
        continue;
      }
      spdlog::info("[SessionStats] saved the picture of event {} ({}, {} bytes)", event.id, art.source, png->size());
    }
    changed = session_stats_pictures.Set(event.id, art.source, now + event.remaining, now) || changed;
  }
  if (changed)
    SessionStatsSavePictureIndex();
}

// --- What the panel and the image show ---

// What the font can draw, so the texts fall back to plain letters where it cannot. A place's change is written as
// "+2" and "-2": the game's font claims the triangles but draws another sign for them.
struct SessionStatsSymbols {
  std::string star = "★";
};

SessionStatsSymbols SessionStatsSymbolsFor(il2cpp::Object* font)
{
  static il2cpp::Object*     checked = nullptr;
  static SessionStatsSymbols symbols;
  if (!font || font == checked)
    return symbols;
  checked       = font;
  const auto has = [&](int32_t codepoint) { return font->Call<"HasCharacter", bool>(codepoint); };
  symbols.star  = has(0x2605) ? "★" : "G";
  spdlog::info("[SessionStats] the panel's font draws {}", symbols.star);
  return symbols;
}

struct SessionStatsFaction {
  std::string_view name;
  std::string_view mark;
  int64_t          now   = 0;
  int64_t          net   = 0;
  int64_t          spent = 0;
};

// What the open tab shows: the session, today's game day or this week's.
struct SessionStatsShown {
  SessionStatsTab                      tab   = SessionStatsTab::kSession;
  std::string                          star;
  int64_t                              start = 0;
  int64_t                              now   = 0;
  session_stats::Counts                counts;
  std::vector<session_stats::LootRow>  loot;
  int32_t                              loot_kinds = 0;
  // What came in by source, and its loot rows.
  session_stats::SourceAmounts                                       sources{};
  size_t                                                             pending = 0;
  std::array<std::vector<session_stats::LootRow>, session_stats::kSources> source_loot{};
  std::array<SessionStatsFaction, 3>   factions{};
  int64_t                              reputation_net   = 0;
  int64_t                              reputation_spent = 0;
  int32_t                              chests = 0;
  bool                                 resources = false;
  // The session: its events, and battles per bar and the reputation at each bar's end for the timeline.
  std::vector<session_stats::Event>    events;
  std::vector<int32_t>                 bars;
  std::vector<std::optional<int64_t>>  bar_reputation;
  int64_t                              buckets_per_bar = 1;
  // Today and this week: the game day of today, the first day shown, the days (one for today, seven for the week)
  // and all of them summed.
  int64_t                              today = 0;
  int64_t                              first = 0;
  std::vector<session_stats::Day>      days;
  session_stats::Day                   sum;
};

// The loot rows and the factions from what came in and went out by resource id; the factions' current reputation
// from the ledger.
void SessionStatsLootOf(SessionStatsShown& shown, const std::map<int64_t, std::pair<int64_t, int64_t>>& moved,
                        const session_stats::Ledger& ledger, std::string_view star)
{
  auto*      specs    = SessionStatsSpecs();
  const auto label_of = [&](int64_t id) {
    const auto [internal, plain] = SessionStatsResourceName(id, specs);
    return internal.empty() ? session_stats::Label{std::to_string(id), "Rohstoff " + std::to_string(id)}
                            : session_stats::LabelOf(internal, plain, star);
  };
  std::vector<session_stats::Moved> rows;
  for (const auto& [id, amounts] : moved) {
    auto label = label_of(id);
    if (!label.reputation)
      ++shown.loot_kinds;
    rows.push_back({std::move(label), amounts.first, amounts.second});
  }
  shown.loot = session_stats::LootRows(rows);
  for (size_t i = 0; i < session_stats::kSources; ++i) {
    std::vector<session_stats::Moved> part;
    for (const auto& [id, amount] : shown.sources[i])
      part.push_back({label_of(id), amount, 0});
    shown.source_loot[i] = session_stats::LootRows(part);
  }
  for (size_t i = 0; i < session_stats::kFactions.size(); ++i) {
    const auto& faction = session_stats::kFactions[i];
    const auto  found   = moved.find(faction.reputation);
    const auto  gained  = found != moved.end() ? found->second.first : 0;
    const auto  spent   = found != moved.end() ? found->second.second : 0;
    shown.factions[i]   = {faction.name, faction.mark, ledger.Now(faction.reputation), gained - spent, spent};
    shown.reputation_net += gained - spent;
    shown.reputation_spent += spent;
  }
}

void SessionStatsGatherSession(SessionStatsShown& shown, const session_stats::Ledger& ledger, std::string_view star)
{
  shown.counts = session_stats_battles.Tallies();
  shown.events = session_stats_events;
  // The time since the last look at the events.
  const auto since = std::chrono::duration_cast<std::chrono::seconds>(SessionStatsClock::now()
                                                                      - session_stats_events_checked)
                         .count();
  for (auto& event : shown.events)
    event.remaining -= since;
  shown.events = session_stats::Running(std::move(shown.events));
  {
    std::scoped_lock lock(session_stats_mutex);
    shown.sources = session_stats_attribution.Gained();
    shown.pending = session_stats_attribution.Pending();
  }
  std::map<int64_t, std::pair<int64_t, int64_t>> moved;
  for (const auto id : ledger.Moved())
    moved[id] = {ledger.Gained(id), ledger.Spent(id)};
  SessionStatsLootOf(shown, moved, ledger, star);

  const int64_t buckets = std::max<int64_t>(1, (shown.now - shown.start) / session_stats::kBucketSeconds + 1);
  shown.buckets_per_bar = session_stats::BucketsPerBar(buckets, 24);
  const auto bars       = (buckets + shown.buckets_per_bar - 1) / shown.buckets_per_bar;
  shown.bars.assign(static_cast<size_t>(bars), 0);
  shown.bar_reputation.assign(static_cast<size_t>(bars), std::nullopt);
  for (const auto& [bucket, count] : session_stats_battles.Buckets())
    if (bucket >= 0 && bucket / shown.buckets_per_bar < bars)
      shown.bars[static_cast<size_t>(bucket / shown.buckets_per_bar)] += count;
  for (const auto& [bucket, total] : session_stats_reputation)
    if (bucket >= 0 && bucket / shown.buckets_per_bar < bars)
      shown.bar_reputation[static_cast<size_t>(bucket / shown.buckets_per_bar)] = total;
  for (size_t i = 1; i < shown.bar_reputation.size(); ++i)
    if (!shown.bar_reputation[i])
      shown.bar_reputation[i] = shown.bar_reputation[i - 1];
}

// Today, or the week from its Monday, from the day book after writing the session into it.
void SessionStatsGatherDays(SessionStatsShown& shown, const session_stats::Ledger& ledger, std::string_view star)
{
  SessionStatsFlush();
  shown.today = SessionStatsToday();
  shown.first = shown.tab == SessionStatsTab::kWeek ? battle_stats::WeekStart(shown.today) : shown.today;
  const auto count = shown.tab == SessionStatsTab::kWeek ? 7 : 1;
  for (int64_t day = shown.first; day < shown.first + count; ++day) {
    shown.days.push_back(session_stats_book.Of(day));
    shown.sum += shown.days.back();
  }
  shown.counts  = shown.sum.counts;
  shown.chests  = shown.sum.chests;
  shown.sources = shown.sum.sources;
  std::map<int64_t, std::pair<int64_t, int64_t>> moved;
  for (const auto& [id, amount] : shown.sum.gained)
    moved[id].first = amount;
  for (const auto& [id, amount] : shown.sum.spent)
    moved[id].second = amount;
  SessionStatsLootOf(shown, moved, ledger, star);
}

SessionStatsShown SessionStatsGather(std::string_view star, SessionStatsTab tab)
{
  SessionStatsShown shown;
  shown.tab   = tab;
  shown.star  = std::string(star);
  shown.start = session_stats_start;
  shown.now   = SessionStatsNow();
  // The war balance and the logbook read their own data while they are drawn.
  if (tab == SessionStatsTab::kWar || tab == SessionStatsTab::kLogbook || tab == SessionStatsTab::kMedals)
    return shown;
  session_stats::Ledger ledger;
  {
    std::scoped_lock lock(session_stats_mutex);
    ledger       = session_stats_ledger;
    shown.chests = session_stats_chests;
  }
  shown.resources = ledger.Started();
  if (tab == SessionStatsTab::kSession)
    SessionStatsGatherSession(shown, ledger, star);
  else
    SessionStatsGatherDays(shown, ledger, star);
  return shown;
}

// The groups a card shows: the ones fought most first, then players and the rest when there is room; at most `tiles`,
// the last summing up what does not fit.
std::vector<std::pair<Group, session_stats::Tally>> SessionStatsGroups(const session_stats::Counts& counts, bool all,
                                                                       size_t tiles = 6)
{
  std::vector<std::pair<Group, session_stats::Tally>> groups;
  for (size_t i = 0; i < session_stats::kGroups; ++i) {
    const auto group = static_cast<Group>(i);
    if (counts[group].battles > 0)
      groups.emplace_back(group, counts[group]);
  }
  std::ranges::stable_sort(groups, [](const auto& a, const auto& b) { return a.second.battles > b.second.battles; });
  if (all)
    return groups;
  for (const auto group : {Group::kPlayer, Group::kOther})
    if (groups.size() < tiles
        && std::ranges::none_of(groups, [&](const auto& entry) { return entry.first == group; }))
      groups.emplace_back(group, counts[group]);
  if (groups.size() > tiles) {
    session_stats::Tally rest;
    for (size_t i = tiles - 1; i < groups.size(); ++i)
      rest += groups[i].second;
    groups.resize(tiles - 1);
    groups.emplace_back(Group::kHostile, rest);
  }
  return groups;
}

// The event whose place got best since first seen; null when no place changed for the better.
const session_stats::Event* SessionStatsClimber(const std::vector<session_stats::Event>& events, int64_t* by)
{
  const session_stats::Event* best = nullptr;
  *by                              = 0;
  for (const auto& event : events)
    if (const auto change = session_stats_event_log.RankChange(event); change > *by) {
      *by  = change;
      best = &event;
    }
  return best;
}

std::string SessionStatsTallyText(const session_stats::Tally& tally)
{
  if (tally.battles == 0)
    return "keine Kämpfe";
  return std::format("{} {} · {} verloren", battle_stats::Number(tally.wins), tally.wins == 1 ? "Sieg" : "Siege",
                     battle_stats::Number(tally.losses));
}

std::string SessionStatsRankChange(int64_t change)
{
  if (change > 0)
    return "+" + std::to_string(change);
  if (change < 0)
    return "-" + std::to_string(-change);
  return "=";
}

// The periodic log line, for the logs the player sends.
void SessionStatsLog()
{
  const auto  shown = SessionStatsGather("G", SessionStatsTab::kSession);
  std::string groups;
  for (const auto& [group, tally] : SessionStatsGroups(shown.counts, true))
    groups += std::format("; {} {}", session_stats::kGroupNames[static_cast<size_t>(group)], tally.battles);
  std::string loot;
  for (size_t i = 0; i < shown.loot.size() && i < 5; ++i)
    loot += std::format("; {} {}", shown.loot[i].text, session_stats::Signed(shown.loot[i].gained));
  std::string sources;
  for (size_t i = 0; i < session_stats::kSources; ++i)
    if (const auto& rows = shown.source_loot[i]; !rows.empty() && rows.front().gained > 0)
      sources += std::format("; {}: {} {} ({} Sorten)", session_stats::kSourceNames[i], rows.front().text,
                             session_stats::Signed(rows.front().gained), rows.size());
  spdlog::info("[SessionStats] seit {} ({}): {} Kämpfe ({} verloren){}; Kisten {}; Ruf {} ({} verloren){}",
               SessionStatsClockOf(shown.start), session_stats::Duration(shown.now - shown.start),
               shown.counts.total.battles, shown.counts.total.losses, groups, shown.chests,
               session_stats::Signed(shown.reputation_net), session_stats::Short(shown.reputation_spent), loot);
  if (!sources.empty())
    spdlog::info("[SessionStats] Beute nach Quelle{}", sources);
  const auto today = SessionStatsGather("G", SessionStatsTab::kToday);
  spdlog::info("[SessionStats] Spieltag {}: {} Kämpfe ({} verloren), {} Schiffe verloren; Kisten {}; Ruf {}; "
               "Spielzeit {} in {} Sitzungen; {} Tage im Tagesbuch",
               session_stats::DayLabel(today.today), today.counts.total.battles, today.counts.total.losses,
               today.sum.Lost(), today.chests, session_stats::Signed(today.reputation_net),
               session_stats::Duration(today.sum.seconds), today.sum.sessions.size(),
               session_stats_book.Days().size());
}

// --- The panel ---

constexpr unity::Color kSessionStatsWindow{0.043f, 0.086f, 0.149f, 0.98f};
constexpr unity::Color kSessionStatsBorder{0.23f, 0.42f, 0.61f, 1};
constexpr unity::Color kSessionStatsTop{0.086f, 0.204f, 0.322f, 1};
constexpr unity::Color kSessionStatsCard{0.067f, 0.133f, 0.22f, 1};
constexpr unity::Color kSessionStatsCardEdge{0.157f, 0.29f, 0.44f, 1};
constexpr unity::Color kSessionStatsTile{0.043f, 0.094f, 0.157f, 1};
constexpr unity::Color kSessionStatsLine{0.10f, 0.20f, 0.31f, 1};
constexpr unity::Color kSessionStatsHeading{0.56f, 0.71f, 0.86f, 1};
constexpr unity::Color kSessionStatsWhite{0.89f, 0.93f, 0.96f, 1};
constexpr unity::Color kSessionStatsMuted{0.62f, 0.71f, 0.81f, 1};
constexpr unity::Color kSessionStatsGreen{0.37f, 0.88f, 0.54f, 1};
constexpr unity::Color kSessionStatsRed{1, 0.54f, 0.54f, 1};
constexpr unity::Color kSessionStatsGold{1, 0.84f, 0.29f, 1};
constexpr unity::Color kSessionStatsBar{0.18f, 0.48f, 0.88f, 1};
constexpr unity::Color kSessionStatsBarBack{0.04f, 0.086f, 0.15f, 1};
constexpr unity::Color kSessionStatsDiscord{0.28f, 0.32f, 0.77f, 1};
constexpr unity::Color kSessionStatsClose{0.32f, 0.12f, 0.17f, 1};
constexpr unity::Color kSessionStatsButton{0.14f, 0.20f, 0.28f, 1};
constexpr unity::Color kSessionStatsTime{0.478f, 0.12f, 0.165f, 1};
constexpr unity::Color kSessionStatsTabOn{0.16f, 0.36f, 0.58f, 1};
constexpr unity::Color kSessionStatsWarOn{0.70f, 0.14f, 0.10f, 1};
constexpr unity::Color kSessionStatsWarOff{0.29f, 0.10f, 0.09f, 1};
constexpr unity::Color kSessionStatsWarRed{1, 0.23f, 0.18f, 1};
constexpr unity::Color kSessionStatsOnline{0.09f, 0.19f, 0.30f, 1};
constexpr unity::Color kSessionStatsUngrouped{0.25f, 0.32f, 0.40f, 1};
constexpr unity::Color kSessionStatsRunning{0.07f, 0.19f, 0.31f, 1};
constexpr std::array<unity::Color, 3> kSessionStatsScopes{{
    {0.24f, 0.18f, 0.42f, 1},
    {0.10f, 0.25f, 0.42f, 1},
    {0.40f, 0.31f, 0.06f, 1},
}};
constexpr std::array<unity::Color, session_stats::kGroups> kSessionStatsGroupColors{{
    {0.42f, 0.25f, 0.60f, 1},
    {0.10f, 0.47f, 0.58f, 1},
    {0.65f, 0.38f, 0.10f, 1},
    {0.60f, 0.18f, 0.18f, 1},
    {0.15f, 0.45f, 0.20f, 1},
    {0.55f, 0.50f, 0.10f, 1},
    {0.25f, 0.35f, 0.50f, 1},
    {0.20f, 0.35f, 0.70f, 1},
    {0.35f, 0.30f, 0.45f, 1},
    {0.62f, 0.22f, 0.36f, 1},
}};
constexpr std::array<unity::Color, 3> kSessionStatsFactionColors{{
    {0.15f, 0.35f, 0.75f, 1},
    {0.70f, 0.15f, 0.15f, 1},
    {0.15f, 0.55f, 0.30f, 1},
}};

// The panel's size in base units, as the mockup: a top bar, a row of six numbers, then two rows of cards on a grid
// of twelve columns.
constexpr float kSessionStatsWidth  = 1560;
constexpr float kSessionStatsHeight = 936;
constexpr float kSessionStatsPad    = 20;
constexpr float kSessionStatsGap    = 12;
constexpr float kSessionStatsColumn = (kSessionStatsWidth - 2 * kSessionStatsPad - 11 * kSessionStatsGap) / 12;

constexpr float SessionStatsX(int column)
{ return kSessionStatsPad + static_cast<float>(column) * (kSessionStatsColumn + kSessionStatsGap); }
constexpr float SessionStatsSpan(int columns)
{ return static_cast<float>(columns) * kSessionStatsColumn + static_cast<float>(columns - 1) * kSessionStatsGap; }

using SessionStatsAlign = unity::TMP_Text::Alignment;

// Where a piece goes: its Unity parent while the panel is built, and its top left in base units from the panel's top
// left, which the Discord image draws at.
struct SessionStatsNode {
  unity::Transform* transform = nullptr;
  float             x         = 0;
  float             y         = 0;
  bool              valid     = true;

  explicit operator bool() const
  { return valid; }
};

#if _WIN32
COLORREF SessionStatsRgb(unity::Color color)
{
  const auto byte = [](float value) { return static_cast<BYTE>(std::clamp(value, 0.0f, 1.0f) * 255 + 0.5f); };
  return RGB(byte(color.r), byte(color.g), byte(color.b));
}

std::wstring SessionStatsWide(std::string_view text)
{
  if (text.empty())
    return {};
  const int    size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}
#endif

// Builds the panel in base units: as Unity objects under `parent`, `unit` scaling them to the profile canvas, or, on
// Windows with `dc` set, drawn into the Discord image at one pixel per base unit, without the buttons.
struct SessionStatsBuilder {
  unity::Transform* parent;
  il2cpp::Object*   font;
  float             unit;
#if _WIN32
  HDC                   dc = nullptr;
  std::map<int, HFONT>* fonts = nullptr;
#endif

  bool Drawing() const
  {
#if _WIN32
    return dc != nullptr;
#else
    return false;
#endif
  }

  SessionStatsNode Place(const char* name, float x, float y, float w, float h, SessionStatsNode in)
  {
    SessionStatsNode node{nullptr, in.x + x, in.y + y, true};
    if (Drawing())
      return node;
    il2cpp::GcHandle root;
    auto*            rect = unity::CreateUiObject(name, in.transform ? in.transform : parent, root);
    if (!rect)
      return {nullptr, node.x, node.y, false};
    rect->Place({0, 1}, {0, 1}, {0, 1}, {w * unit, h * unit}, {x * unit, -y * unit});
    rect->gameObject()->SetActive(true);
    node.transform = rect;
    return node;
  }

  SessionStatsNode Box(float x, float y, float w, float h, unity::Color color, SessionStatsNode in = {})
  {
    auto node = Place("NgoSessionStatsBox", x, y, w, h, in);
#if _WIN32
    if (Drawing()) {
      RECT area{static_cast<LONG>(std::lround(node.x)), static_cast<LONG>(std::lround(node.y)),
                static_cast<LONG>(std::lround(node.x + w)), static_cast<LONG>(std::lround(node.y + h))};
      area.right  = std::max(area.right, area.left + 1);
      area.bottom = std::max(area.bottom, area.top + 1);
      HBRUSH brush = CreateSolidBrush(SessionStatsRgb(color));
      FillRect(dc, &area, brush);
      DeleteObject(brush);
      return node;
    }
#endif
    if (auto* image = node.transform ? node.transform->gameObject()->AddComponent<unity::Image>() : nullptr) {
      image->SetColor(color);
      image->SetRaycastTarget(true);
    }
    return node;
  }

  // A card with a thin edge and an upper-case heading.
  SessionStatsNode Card(float x, float y, float w, float h, std::string_view heading)
  {
    Box(x - 1, y - 1, w + 2, h + 2, kSessionStatsCardEdge);
    auto card = Box(x, y, w, h, kSessionStatsCard);
    if (card && !heading.empty())
      Text(14, 10, w - 28, 22, heading, 14, kSessionStatsHeading, SessionStatsAlign::Left, card);
    return card;
  }

  unity::TMP_Text* Text(float x, float y, float w, float h, std::string_view text, float size, unity::Color color,
                        SessionStatsAlign alignment = SessionStatsAlign::Left, SessionStatsNode in = {},
                        bool wrap = false)
  {
    auto node = Place("NgoSessionStatsText", x, y, w, h, in);
#if _WIN32
    if (Drawing()) {
      Paint(node, w, h, text, size, color, alignment, wrap);
      return nullptr;
    }
#endif
    auto* label = node.transform ? node.transform->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label)
      return nullptr;
    label->SetFont(font);
    label->SetFontSize(size * unit);
    label->SetColor(color);
    label->SetAlignment(alignment);
    label->SetRaycastTarget(false);
    label->SetEnableWordWrapping(wrap);
    label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
    label->SetText(text);
    return label;
  }

#if _WIN32
  // The text in Segoe UI, centred on its box's height as the panel's texts are, cut with "..." when too long.
  void Paint(SessionStatsNode node, float w, float h, std::string_view text, float size, unity::Color color,
                SessionStatsAlign alignment, bool wrap)
  {
    const int pixels = std::max(6, static_cast<int>(std::lround(size)));
    auto&     font_of = (*fonts)[pixels];
    if (!font_of)
      font_of = CreateFontW(-pixels, 0, 0, 0, pixels >= 24 ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                            DEFAULT_PITCH, L"Segoe UI");
    SelectObject(dc, font_of);
    SetTextColor(dc, SessionStatsRgb(color));
    auto wide = SessionStatsWide(text);
    RECT area{static_cast<LONG>(std::lround(node.x)), static_cast<LONG>(std::lround(node.y)),
              static_cast<LONG>(std::lround(node.x + w)), static_cast<LONG>(std::lround(node.y + h))};
    UINT flags = DT_NOPREFIX | DT_END_ELLIPSIS
                 | (alignment == SessionStatsAlign::Center  ? DT_CENTER
                    : alignment == SessionStatsAlign::Right ? DT_RIGHT
                                                            : DT_LEFT);
    if (!wrap) {
      DrawTextW(dc, wide.data(), static_cast<int>(wide.size()), &area, flags | DT_SINGLELINE | DT_VCENTER);
      return;
    }
    RECT measure = area;
    DrawTextW(dc, wide.data(), static_cast<int>(wide.size()), &measure, flags | DT_WORDBREAK | DT_CALCRECT);
    const LONG used = std::min(measure.bottom - measure.top, area.bottom - area.top);
    area.top += (area.bottom - area.top - used) / 2;
    DrawTextW(dc, wide.data(), static_cast<int>(wide.size()), &area, flags | DT_WORDBREAK);
  }
#endif

  // Paragraphs, wrapped, with *stars* around what stands out, and a quieter last one. The game's label gets them as
  // one text; the image draws them word by word. How far down the image's text goes, 0 for the label; without `draw`
  // it is only measured.
  float Story(float x, float y, float w, float h, const std::vector<std::string>& lines, const std::string& closing,
              float size, SessionStatsNode in = {}, bool draw = true)
  {
#if _WIN32
    if (Drawing()) {
      float at = y;
      for (const auto& line : lines)
        at = Flow(in.x + x, in.y, at, w, line, size, kSessionStatsWhite, false, draw) + size * 0.55f;
      if (!closing.empty())
        at = Flow(in.x + x, in.y, at, w, closing, size, kSessionStatsMuted, true, draw);
      return at;
    }
#endif
    std::string text;
    for (const auto& line : lines)
      text += logbook::Rich(line) + "\n<size=50%> </size>\n";
    if (!closing.empty())
      text += "<i><color=#9EB5CF>" + closing + "</color></i>";
    if (auto* label = draw ? Text(x, y, w, h, "", size, kSessionStatsWhite, SessionStatsAlign::TopLeft, in, true)
                           : nullptr) {
      label->SetRichText(true);
      label->SetText(text);
    }
    return 0;
  }

#if _WIN32
  HFONT Font(int pixels, bool bold, bool italic)
  {
    auto& font_of = (*fonts)[pixels + (bold ? 1000 : 0) + (italic ? 2000 : 0)];
    if (!font_of)
      font_of = CreateFontW(-pixels, 0, 0, 0, bold || pixels >= 24 ? FW_SEMIBOLD : FW_NORMAL, italic, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                            DEFAULT_PITCH, L"Segoe UI");
    return font_of;
  }

  // One paragraph from `top` below `y0`, wrapped at `w`. Where the next one starts.
  float Flow(float x, float y0, float top, float w, std::string_view line, float size, unity::Color color, bool italic,
             bool draw)
  {
    struct Part {
      std::wstring text;
      bool         bold  = false;
      float        width = 0;
    };
    const int   pixels = std::max(6, static_cast<int>(std::lround(size)));
    const float step   = size * 1.42f;
    const auto  width  = [&](std::wstring_view text, bool bold) {
      SIZE extent{};
      SelectObject(dc, Font(pixels, bold, italic));
      GetTextExtentPoint32W(dc, text.data(), static_cast<int>(text.size()), &extent);
      return static_cast<float>(extent.cx);
    };
    const float       space = width(L" ", false);
    std::vector<Part> word;
    float             at   = 0;
    const auto        flush = [&] {
      float whole = 0;
      for (auto& part : word)
        whole += part.width = width(part.text, part.bold);
      if (at > 0 && at + whole > w) {
        at = 0;
        top += step;
      }
      for (const auto& part : word) {
        if (draw) {
          SelectObject(dc, Font(pixels, part.bold, italic));
          SetTextColor(dc, SessionStatsRgb(part.bold ? unity::Color{1, 1, 1, 1} : color));
          TextOutW(dc, static_cast<int>(std::lround(x + at)), static_cast<int>(std::lround(y0 + top)),
                   part.text.data(), static_cast<int>(part.text.size()));
        }
        at += part.width;
      }
      if (!word.empty())
        at += space;
      word.clear();
    };
    for (const auto& [piece, bold] : logbook::Pieces(line)) {
      const auto        wide = SessionStatsWide(piece);
      std::wstring_view rest = wide;
      while (true) {
        const auto end = rest.find(L' ');
        if (end != 0 && !rest.empty())
          word.push_back({std::wstring(rest.substr(0, end)), bold});
        if (end == std::wstring_view::npos)
          break;
        flush();
        rest.remove_prefix(end + 1);
      }
    }
    flush();
    return top + step;
  }
#endif

  // A generic symbol: letters on a coloured square, where the game's picture would be.
  void Symbol(float x, float y, float size, std::string_view mark, unity::Color color, SessionStatsNode in)
  {
    if (auto box = Box(x, y, size, size, color, in))
      Text(0, 0, size, size, mark, size * (mark.size() > 2 ? 0.30f : 0.38f), kSessionStatsWhite,
           SessionStatsAlign::Center, box);
  }

  // A picture of the game's, cut to fill the box from its middle; the image leaves it out.
  bool Picture(float x, float y, float w, float h, const SessionStatsArt& art, SessionStatsNode in)
  {
    auto*       texture = art.texture.Get<il2cpp::Object>();
    const float width = art.width, height = art.height;
    if (Drawing() || !unity::Alive(texture) || art.region.width <= 0 || art.region.height <= 0 || w <= 0 || h <= 0
        || width <= 0 || height <= 0)
      return false;
    auto  node = Place("NgoSessionStatsPicture", x, y, w, h, in);
    auto* raw  = node.transform ? node.transform->gameObject()->AddComponent<SessionStatsRawImage>() : nullptr;
    if (!raw) {
      static bool logged = false;
      if (!logged)
        spdlog::warn("[SessionStats] cannot add a RawImage for an event picture");
      logged = true;
      return false;
    }
    auto        part = art.region;
    const float want = w / h;
    if (part.width / part.height > want) {
      const float cut = part.height * want;
      part.x += (part.width - cut) / 2;
      part.width = cut;
    } else {
      const float cut = part.width / want;
      part.y += (part.height - cut) / 2;
      part.height = cut;
    }
    raw->Set<"texture">(texture);
    raw->Set<"uvRect">(unity::Rect{part.x / width, part.y / height, part.width / width, part.height / height});
    raw->Set<"color">(unity::Color{1, 1, 1, 1});
    raw->Set<"raycastTarget">(false);
    return true;
  }

  // A medal's badge (medals.h), with letters on it for a medal without an icon of its own.
  void Badge(float x, float y, float size, medals::Icon icon, int32_t level, bool star, std::string_view mark,
             SessionStatsNode in)
  {
    auto node = Place("NgoSessionStatsBadge", x, y, size, size, in);
    if (!node)
      return;
#if _WIN32
    if (Drawing()) {
      // Laid on the one colour that is there already.
      const int  left = static_cast<int>(std::lround(node.x)), top = static_cast<int>(std::lround(node.y));
      const auto back    = GetPixel(dc, left, top);
      const auto picture = medals::Paint(icon, level, star, static_cast<int32_t>(size));
      std::vector<uint8_t> pixels(picture.pixels.size());
      for (size_t i = 0; i < pixels.size(); i += 4) {
        const int  part = picture.pixels[i + 3];
        const auto lay  = [&](uint8_t color, uint8_t under) {
          return static_cast<uint8_t>((color * part + under * (255 - part)) / 255);
        };
        pixels[i]     = lay(picture.pixels[i + 2], GetBValue(back));
        pixels[i + 1] = lay(picture.pixels[i + 1], GetGValue(back));
        pixels[i + 2] = lay(picture.pixels[i], GetRValue(back));
      }
      BITMAPINFO info{};
      info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
      info.bmiHeader.biWidth       = picture.size;
      info.bmiHeader.biHeight      = -picture.size;
      info.bmiHeader.biPlanes      = 1;
      info.bmiHeader.biBitCount    = 32;
      info.bmiHeader.biCompression = BI_RGB;
      const auto side              = static_cast<DWORD>(picture.size);
      SetDIBitsToDevice(dc, left, top, side, side, 0, 0, 0, side, pixels.data(), &info, DIB_RGB_COLORS);
    }
#endif
    if (!Drawing())
      AddMedalPicture(node.transform, icon, level, star);
    if (!mark.empty())
      Text(0, 0, size, size, mark, size * 0.23f, level < 0 ? kSessionStatsMuted : kSessionStatsWhite,
           SessionStatsAlign::Center, node);
  }

  // A clickable box; the image leaves the buttons out.
  unity::TMP_Text* Button(float x, float y, float w, float h, std::string_view label, unity::Color color,
                          SessionStatsAction action, float size = 17)
  {
    if (Drawing())
      return nullptr;
    auto rect = Box(x, y, w, h, color);
    if (!rect.transform)
      return nullptr;
    session_stats_controls.push_back({il2cpp::GcHandle::Strong(rect.transform), action});
    return Text(0, 0, w, h, label, size, kSessionStatsWhite, SessionStatsAlign::Center, rect);
  }
};

void SessionStatsKpi(SessionStatsBuilder& b, int index, std::string_view label, const std::string& value,
                     unity::Color color, const std::string& sub)
{
  constexpr float y = 78;
  const float     x = SessionStatsX(index * 2);
  const float     w = SessionStatsSpan(2);
  auto            card = b.Card(x, y, w, 122, "");
  if (!card)
    return;
  b.Box(0, 0, 4, 122, color, card);
  b.Text(18, 14, w - 32, 20, label, 14, kSessionStatsHeading, SessionStatsAlign::Left, card);
  b.Text(18, 38, w - 32, 42, value, 33, color, SessionStatsAlign::Left, card);
  b.Text(18, 86, w - 32, 24, sub, 13, kSessionStatsMuted, SessionStatsAlign::Left, card);
}

std::string_view SessionStatsTabName(SessionStatsTab tab)
{
  switch (tab) {
  case SessionStatsTab::kSession:
    return "SITZUNG";
  case SessionStatsTab::kToday:
    return "HEUTE";
  case SessionStatsTab::kLogbook:
    return "LOGBUCH";
  case SessionStatsTab::kMedals:
    return "ORDEN";
#ifdef NGO_WAR
  case SessionStatsTab::kWar:
    return "KRIEG";
#endif
  default:
    return "WOCHE";
  }
}

std::string SessionStatsSessionCount(size_t count)
{ return count == 1 ? std::string("1 Sitzung") : std::format("{} Sitzungen", count); }

// Whether the "Krieg" tab shows: the NGO War Edition is built in and its war mode is on.
bool SessionStatsWarOn()
{
#ifdef NGO_WAR
  return Config::Get().ui.war_mode;
#else
  return false;
#endif
}

#ifdef NGO_WAR
// "9 Std", "2 Tg 5 Std" for how long the war runs.
std::string SessionStatsWarSpan(int64_t seconds)
{
  seconds = std::max<int64_t>(0, seconds);
  if (seconds < 3600)
    return std::format("{} Min", seconds / 60);
  if (seconds < 86400)
    return std::format("{} Std", seconds / 3600);
  return std::format("{} Tg {} Std", seconds / 86400, seconds % 86400 / 3600);
}
#endif

// The top bar: the title, the tabs, what the tab covers, and the buttons; the image names the tab in the title and
// leaves the buttons out.
void SessionStatsTop(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  constexpr float w = kSessionStatsWidth;
  b.Box(0, 0, w, 64, kSessionStatsTop);
  b.Box(0, 63, w, 1, kSessionStatsBorder);
  const bool  war  = SessionStatsWarOn();
  // Six narrower tabs with the war's, else five.
  const float step = war ? 88 : 106;
  float       live = 744;
  float       wide = std::min(560.0f, w - 22 - 48 - 12 - 280 - 12 - live);
  if (b.Drawing()) {
    b.Text(22, 12, 380, 40, std::format("STATISTIK · {}", SessionStatsTabName(shown.tab)), 27, kSessionStatsWhite);
    live = 410;
    wide = 560;
  } else {
    b.Text(22, 12, 170, 40, "STATISTIK", 27, kSessionStatsWhite);
    using Tab = std::pair<std::string_view, SessionStatsAction>;
    constexpr std::array kTabs{
        Tab{"Sitzung", SessionStatsAction::kSession},
        Tab{"Heute", SessionStatsAction::kToday},
        Tab{"Woche", SessionStatsAction::kWeek},
        Tab{"Logbuch", SessionStatsAction::kLogbook},
        Tab{"Orden", SessionStatsAction::kMedals},
#ifdef NGO_WAR
        Tab{"Krieg", SessionStatsAction::kWar},
#endif
    };
    for (size_t i = 0; i < kTabs.size(); ++i) {
      if (kTabs[i].second == SessionStatsAction::kWar && !war)
        continue;
      const bool on   = static_cast<size_t>(shown.tab) == i;
      const auto back = kTabs[i].second == SessionStatsAction::kWar ? (on ? kSessionStatsWarOn : kSessionStatsWarOff)
                        : on                                        ? kSessionStatsTabOn
                                                                    : kSessionStatsButton;
      b.Button(200 + static_cast<float>(i) * step, 12, step - 6, 40, kTabs[i].first, back, kTabs[i].second);
    }
#ifdef NGO_WAR
    if (shown.tab == SessionStatsTab::kWar) {
      const bool ask = SessionStatsClock::now() < session_stats_new_war_until;
      b.Button(w - 22 - 48 - 12 - 280 - 12 - 190, 12, 190, 40, ask ? "Wirklich? Nochmal" : "Neuer Krieg",
               ask ? kSessionStatsWarOn : kSessionStatsWarOff, SessionStatsAction::kNewWar);
      wide = w - 22 - 48 - 12 - 280 - 12 - 190 - 12 - live;
    }
#endif
  }
  std::string text;
  if (shown.tab == SessionStatsTab::kSession) {
    b.Box(live, 27, 10, 10, kSessionStatsGreen);
    text = std::format("{}online seit {} · {}", b.Drawing() ? SessionStatsDate(shown.start) + " · " : std::string(),
                       SessionStatsClockOf(shown.start), session_stats::Duration(shown.now - shown.start));
    live += 18;
  } else if (shown.tab == SessionStatsTab::kToday) {
    text = std::format("Spieltag {} ab {:02}:00 · {}", session_stats::DayLabel(shown.today), SessionStatsReset(),
                       SessionStatsSessionCount(shown.sum.sessions.size()));
  } else if (shown.tab == SessionStatsTab::kLogbook) {
    text = std::format("die letzten {} Tage in Worten", session_stats::Book::kKeptDays);
  } else if (shown.tab == SessionStatsTab::kMedals) {
    text = "seit Beginn der Statistik";
#ifdef NGO_WAR
  } else if (shown.tab == SessionStatsTab::kWar) {
    const auto started = WarBalance().started;
    text = started > 0 ? std::format("seit {} {} · {}", SessionStatsDate(started).substr(0, 6),
                                     SessionStatsClockOf(started), SessionStatsWarSpan(shown.now - started))
                       : std::string("seit Kriegsbeginn");
#endif
  } else {
    text = std::format("{} – {} · {}", session_stats::DayLabel(shown.first),
                       session_stats::DayLabel(shown.first + 6), SessionStatsSessionCount(shown.sum.sessions.size()));
  }
  b.Text(live, 14, wide, 36, text, 18, kSessionStatsMuted);
  if (b.Drawing()) {
    b.Text(w - 22 - 360, 12, 360, 40, "NGO Community Mod", 16, kSessionStatsMuted, SessionStatsAlign::Right);
    return;
  }
  b.Button(w - 22 - 48, 12, 48, 40, "X", kSessionStatsClose, SessionStatsAction::kClose);
#if _WIN32
  auto* label = b.Button(w - 22 - 48 - 12 - 280, 12, 280, 40, "Für Discord kopieren", kSessionStatsDiscord,
                         SessionStatsAction::kCopy);
  session_stats_copy_label = label ? il2cpp::GcHandle::Strong(label) : il2cpp::GcHandle();
  if (label && SessionStatsClock::now() < session_stats_copied_until)
    label->SetText("Kopiert: mit Strg+V einfügen");
#endif
}

void SessionStatsKpis(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const auto& total = shown.counts.total;
  SessionStatsKpi(b, 0, "KÄMPFE", battle_stats::Number(total.battles), kSessionStatsWhite,
                  SessionStatsTallyText(total));
  if (!shown.loot.empty() && shown.loot.front().gained > 0) {
    // The source most of the top resource came from, when known.
    const auto& top = shown.loot.front();
    std::string sub = std::format("{} · {} Rohstoffe", top.text, shown.loot_kinds);
    int64_t     most = 0;
    for (size_t i = 0; i < session_stats::kSources; ++i)
      for (const auto& row : shown.source_loot[i])
        if (row.key == top.key && row.gained > most) {
          most = row.gained;
          sub  = std::format("{} · davon {} {}", top.text, session_stats::kSourceNames[i], session_stats::Short(most));
        }
    SessionStatsKpi(b, 1, "BEUTE", session_stats::Short(top.gained), kSessionStatsWhite, sub);
  } else
    SessionStatsKpi(b, 1, "BEUTE", "-", kSessionStatsWhite,
                    shown.resources || shown.tab != SessionStatsTab::kSession ? "noch keine Beute"
                                                                              : "warte auf die Rohstoffliste");
  SessionStatsKpi(b, 2, "RUFPUNKTE", session_stats::Signed(shown.reputation_net),
                  shown.reputation_net >= 0 ? kSessionStatsGreen : kSessionStatsRed,
                  shown.reputation_spent > 0
                      ? std::format("3 Fraktionen · -{} verloren", session_stats::Short(shown.reputation_spent))
                      : std::string("3 Fraktionen · kein Verlust"));
  SessionStatsKpi(b, 3, "KISTEN", battle_stats::Number(shown.chests), kSessionStatsGold,
                  std::format("aus {} Kämpfen mit Belohnung", battle_stats::Number(shown.counts.rewarded)));
  const auto& raids   = shown.counts[battle_stats::Kind::kRaid];
  const auto& station = shown.counts[battle_stats::Kind::kStation];
  SessionStatsKpi(b, 4, "RAIDS", battle_stats::Number(raids.battles), kSessionStatsWhite,
                  station.battles == 0 ? std::string("Station nicht angegriffen")
                                       : std::format("Station {}× angegriffen", station.battles));
  if (shown.tab == SessionStatsTab::kSession) {
    const auto  best    = session_stats::BestRank(shown.events);
    int64_t     by      = 0;
    const auto* climber = SessionStatsClimber(shown.events, &by);
    SessionStatsKpi(b, 5, "BESTE PLÄTZE",
                    best.rank == 0   ? std::string("-")
                    : best.count > 1 ? std::format("{}× #{}", best.count, best.rank)
                                     : std::format("#{}", best.rank),
                    kSessionStatsGold,
                    climber ? std::format("+{} {}", by, climber->title)
                    : shown.events.empty() ? std::string("keine Bestenliste mit Platz")
                                           : std::string("seit Beginn unverändert"));
    return;
  }
  const auto  sessions = SessionStatsSessionCount(shown.sum.sessions.size());
  std::string sub;
  if (shown.tab == SessionStatsTab::kToday) {
    const auto start = std::max(SessionStatsLocal(shown.start),
                                session_stats::Book::DayStart(shown.today, SessionStatsReset()));
    sub              = std::format("{} · online seit {}", sessions, session_stats::Clock(start));
  } else {
    const auto played = std::ranges::count_if(shown.days, [](const auto& day) { return day.seconds > 0; });
    sub               = std::format("{} an {} {}", sessions, played, played == 1 ? "Tag" : "Tagen");
  }
  SessionStatsKpi(b, 5, "SPIELZEIT", session_stats::Duration(shown.sum.seconds), kSessionStatsWhite, sub);
}

void SessionStatsTimeline(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(0), y = 212, w = SessionStatsSpan(4), h = 268;
  auto        card = b.Card(x, y, w, h, "VERLAUF DER SITZUNG");
  if (!card)
    return;
  b.Box(w - 250, 16, 10, 10, kSessionStatsBar, card);
  b.Text(w - 234, 10, 120, 22, shown.buckets_per_bar == 1 ? "Kämpfe je 5 min"
                                                          : std::format("Kämpfe je {} min",
                                                                        shown.buckets_per_bar * 5),
         12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  b.Box(w - 104, 16, 10, 10, kSessionStatsGold, card);
  b.Text(w - 88, 10, 80, 22, "Ruf gesamt", 12, kSessionStatsMuted, SessionStatsAlign::Left, card);

  const float left = 16, right = w - 16, top = 48, bottom = h - 36;
  b.Box(left, bottom, right - left, 1, kSessionStatsLine, card);
  const auto  count = shown.bars.size();
  const float slot  = (right - left) / static_cast<float>(std::max<size_t>(1, count));
  int32_t     most  = 1;
  for (const auto value : shown.bars)
    most = std::max(most, value);
  std::optional<int64_t> low, high;
  for (const auto& value : shown.bar_reputation)
    if (value) {
      low  = low ? std::min(*low, *value) : *value;
      high = high ? std::max(*high, *value) : *value;
    }
  for (size_t i = 0; i < count; ++i) {
    const float bx     = left + static_cast<float>(i) * slot;
    const float height = (bottom - top - 20) * static_cast<float>(shown.bars[i]) / static_cast<float>(most);
    if (shown.bars[i] > 0) {
      b.Box(bx + slot * 0.19f, bottom - height, slot * 0.62f, height, kSessionStatsBar, card);
      if (slot >= 22)
        b.Text(bx, bottom - height - 18, slot, 16, std::to_string(shown.bars[i]), 12, kSessionStatsWhite,
               SessionStatsAlign::Center, card);
    }
    if (const auto& value = shown.bar_reputation[i]; value && low && high) {
      const float share = *high > *low ? static_cast<float>(*value - *low) / static_cast<float>(*high - *low) : 0.5f;
      b.Box(bx + slot / 2 - 4, bottom - 8 - share * (bottom - top - 16), 8, 8, kSessionStatsGold, card);
    }
  }
  b.Text(left, bottom + 6, 100, 20, SessionStatsClockOf(shown.start), 12, kSessionStatsMuted, SessionStatsAlign::Left,
         card);
  if (count >= 4)
    b.Text((left + right) / 2 - 50, bottom + 6, 100, 20,
           SessionStatsClockOf(shown.start + (shown.now - shown.start) / 2), 12, kSessionStatsMuted,
           SessionStatsAlign::Center, card);
  b.Text(right - 100, bottom + 6, 100, 20, "jetzt", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
}

// Today from the day's start to the next: battles per hour, the reputation summed up hour by hour, and the sessions
// behind them.
void SessionStatsDayTimeline(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(0), y = 212, w = SessionStatsSpan(4), h = 268;
  auto        card = b.Card(x, y, w, h, "VERLAUF DES TAGES");
  if (!card || shown.days.empty())
    return;
  const auto& day = shown.days.front();
  b.Box(w - 300, 16, 10, 10, kSessionStatsBar, card);
  b.Text(w - 284, 10, 120, 22, "Kämpfe je Stunde", 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  b.Box(w - 160, 16, 10, 10, kSessionStatsGold, card);
  b.Text(w - 144, 10, 70, 22, "Ruf gesamt", 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  b.Box(w - 68, 16, 10, 10, kSessionStatsOnline, card);
  b.Text(w - 52, 10, 50, 22, "online", 12, kSessionStatsMuted, SessionStatsAlign::Left, card);

  const float left = 16, right = w - 16, top = 48, bottom = h - 36;
  const auto  begin = session_stats::Book::DayStart(shown.today, SessionStatsReset());
  const auto  at    = [&](int64_t local) {
    return left + (right - left) * static_cast<float>(std::clamp<int64_t>(local - begin, 0, 86400)) / 86400.0f;
  };
  for (const auto& [start, part] : day.sessions) {
    const float from = at(part.start), to = at(part.end);
    b.Box(from, top, std::max(2.0f, to - from), bottom - top, kSessionStatsOnline, card);
  }
  b.Box(left, bottom, right - left, 1, kSessionStatsLine, card);
  const float slot = (right - left) / 24;
  int32_t     most = 1;
  for (const auto value : day.hours)
    most = std::max(most, value);
  const auto now_hour = session_stats::Book::Hour(SessionStatsLocal(shown.now), SessionStatsReset());
  int64_t    running = 0, low = 0, high = 0;
  for (size_t i = 0; i <= now_hour; ++i) {
    running += day.reputation[i];
    low  = std::min(low, running);
    high = std::max(high, running);
  }
  running = 0;
  for (size_t i = 0; i < 24; ++i) {
    const float bx     = left + static_cast<float>(i) * slot;
    const float height = (bottom - top - 20) * static_cast<float>(day.hours[i]) / static_cast<float>(most);
    if (day.hours[i] > 0) {
      b.Box(bx + slot * 0.15f, bottom - height, slot * 0.7f, height, kSessionStatsBar, card);
      if (day.hours[i] * 2 >= most)
        b.Text(bx - slot, bottom - height - 17, slot * 3, 15, std::to_string(day.hours[i]), 11, kSessionStatsWhite,
               SessionStatsAlign::Center, card);
    }
    if (i <= now_hour && day.Detailed()) {
      running += day.reputation[i];
      const float share = high > low ? static_cast<float>(running - low) / static_cast<float>(high - low) : 0.0f;
      b.Box(bx + slot / 2 - 3, bottom - 7 - share * (bottom - top - 16), 6, 6, kSessionStatsGold, card);
    }
  }
  const float now = at(SessionStatsLocal(shown.now));
  b.Box(now, top - 4, 1, bottom - top + 4, kSessionStatsGold, card);
  b.Text(now + 4, top - 6, 60, 16, "jetzt", 11, kSessionStatsGold, SessionStatsAlign::Left, card);
  for (int64_t k = 0; k <= 4; ++k) {
    const float lx = left + (right - left) * static_cast<float>(k) / 4;
    b.Text(lx - 30, bottom + 6, 60, 20, session_stats::Clock(begin + k * 21600), 12, kSessionStatsMuted,
           k == 0 ? SessionStatsAlign::Left : k == 4 ? SessionStatsAlign::Right : SessionStatsAlign::Center, card);
  }
}

// The week's days as bars, each split by enemy group, with the net reputation of each day.
void SessionStatsWeekChart(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(0), y = 212, w = SessionStatsSpan(7), h = 300;
  auto        card = b.Card(x, y, w, h, "DIE WOCHE NACH TAGEN");
  if (!card)
    return;
  // The legend: the groups fought most this week, the days without groups, the reputation.
  std::vector<std::pair<unity::Color, std::string>> legend;
  for (const auto& [group, tally] : SessionStatsGroups(shown.counts, true))
    if (legend.size() < 4)
      legend.emplace_back(kSessionStatsGroupColors[static_cast<size_t>(group)],
                          std::string(session_stats::kGroupShort[static_cast<size_t>(group)]));
  if (shown.counts.Ungrouped() > 0)
    legend.emplace_back(kSessionStatsUngrouped, "ältere Tage");
  legend.emplace_back(kSessionStatsGold, "Ruf je Tag");
  float lx = w - 14;
  for (auto it = legend.rbegin(); it != legend.rend(); ++it) {
    const float item = 22 + static_cast<float>(it->second.size()) * 7.2f;
    lx -= item;
    b.Box(lx, 16, 10, 10, it->first, card);
    b.Text(lx + 14, 10, item - 14, 22, it->second, 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  }

  const float left = 16, right = w - 16, top = 60, bottom = h - 44;
  b.Box(left, bottom, right - left, 1, kSessionStatsLine, card);
  const float slot = (right - left) / 7;
  int32_t     most = 1;
  int64_t     low = 0, high = 0;
  for (const auto& day : shown.days) {
    most = std::max(most, day.counts.total.battles);
    if (day.Detailed()) {
      low  = std::min(low, day.Reputation());
      high = std::max(high, day.Reputation());
    }
  }
  for (size_t i = 0; i < shown.days.size(); ++i) {
    const auto& day   = shown.days[i];
    const auto  index = shown.first + static_cast<int64_t>(i);
    const float bx    = left + static_cast<float>(i) * slot;
    const float bw    = slot * 0.5f;
    float       at    = bottom;
    const auto  piece = [&](int32_t battles, unity::Color color) {
      if (battles <= 0)
        return;
      const float height = (bottom - top - 22) * static_cast<float>(battles) / static_cast<float>(most);
      at -= height;
      b.Box(bx + (slot - bw) / 2, at, bw, height, color, card);
    };
    for (size_t g = 0; g < session_stats::kGroups; ++g)
      piece(day.counts.groups[g].battles, kSessionStatsGroupColors[g]);
    piece(day.counts.Ungrouped(), kSessionStatsUngrouped);
    if (day.counts.total.battles > 0)
      b.Text(bx, at - 18, slot, 16, battle_stats::Number(day.counts.total.battles), 12, kSessionStatsWhite,
             SessionStatsAlign::Center, card);
    else if (index > shown.today)
      b.Text(bx, bottom - 22, slot, 18, "noch offen", 11, kSessionStatsMuted, SessionStatsAlign::Center, card);
    if (day.Detailed()) {
      const float share = high > low ? static_cast<float>(day.Reputation() - low) / static_cast<float>(high - low)
                                     : 0.0f;
      b.Box(bx + slot / 2 - 4, bottom - 8 - share * (bottom - top - 16), 8, 8, kSessionStatsGold, card);
    }
    b.Text(bx, bottom + 8, slot, 20, session_stats::DayLabel(index), index == shown.today ? 13 : 12,
           index == shown.today ? kSessionStatsWhite : kSessionStatsMuted, SessionStatsAlign::Center, card);
  }
}

// Battles by enemy group in two columns of tiles `tile_h` high, at most `tiles`; days without groups are named in the
// heading or below the tiles.
void SessionStatsFoes(SessionStatsBuilder& b, const session_stats::Counts& counts, float x, float y, float w, float h,
                      size_t tiles, float tile_h)
{
  const auto ungrouped = counts.Ungrouped();
  const auto heading =
      ungrouped > 0 && tiles <= 6
          ? std::format("KÄMPFE NACH GEGNERGRUPPE (+{} OHNE GRUPPE)", battle_stats::Number(ungrouped))
          : std::string("KÄMPFE NACH GEGNERGRUPPE");
  auto card = b.Card(x, y, w, h, heading);
  if (!card)
    return;
  const auto  groups = SessionStatsGroups(counts, false, tiles);
  const float tile   = (w - 28 - 8) / 2;
  const auto  total  = std::max(1, counts.total.battles - ungrouped);
  const float symbol = tile_h - 18;
  const bool  compact = tile_h < 60;
  for (size_t i = 0; i < groups.size(); ++i) {
    const auto& [group, tally] = groups[i];
    const float tx            = 14 + static_cast<float>(i % 2) * (tile + 8);
    const float ty            = 40 + static_cast<float>(i / 2) * (tile_h + 8);
    auto        box           = b.Box(tx, ty, tile, tile_h, kSessionStatsTile, card);
    if (!box)
      continue;
    const bool rest = i + 1 == tiles && group == Group::kHostile && groups.size() == tiles
                      && tally.battles != counts[Group::kHostile].battles;
    const auto index = static_cast<size_t>(group);
    b.Symbol(8, 9, symbol, rest ? "+" : session_stats::kGroupMarks[index], kSessionStatsGroupColors[index], box);
    b.Text(symbol + 18, compact ? 4 : 8, tile - symbol - 104, compact ? 22 : 24,
           rest ? "Weitere Gruppen" : session_stats::kGroupNames[index], compact ? 15 : 16, kSessionStatsWhite,
           SessionStatsAlign::Left, box);
    b.Text(symbol + 18, compact ? 24 : 32, tile - symbol - 104, 18, SessionStatsTallyText(tally), 12,
           kSessionStatsMuted, SessionStatsAlign::Left, box);
    b.Text(tile - 92, compact ? 6 : 8, 82, compact ? 30 : 36, battle_stats::Number(tally.battles), compact ? 22 : 26,
           kSessionStatsWhite, SessionStatsAlign::Right, box);
    const float bar_y = tile_h - (compact ? 8 : 12);
    b.Box(symbol + 18, bar_y, tile - symbol - 28, 4, kSessionStatsBarBack, box);
    if (tally.battles > 0)
      b.Box(symbol + 18, bar_y,
            (tile - symbol - 28) * std::min(1.0f, static_cast<float>(tally.battles) / static_cast<float>(total)), 4,
            kSessionStatsBar, box);
  }
  if (ungrouped > 0 && tiles > 6)
    b.Text(14, h - 26, w - 28, 20,
           std::format("+ {} Kämpfe ohne Gruppe (Tage vor dem Tagesbuch, nur nach Art gezählt)",
                       battle_stats::Number(ungrouped)),
           12, kSessionStatsMuted, SessionStatsAlign::Left, card);
}

void SessionStatsReputation(SessionStatsBuilder& b, const SessionStatsShown& shown, float x, float y, float w,
                            float h)
{
  auto card = b.Card(x, y, w, h, "RUF BEI DEN FRAKTIONEN");
  if (!card)
    return;
  for (size_t i = 0; i < shown.factions.size(); ++i) {
    const auto& faction = shown.factions[i];
    const float ry      = 40 + static_cast<float>(i) * 72;
    if (i > 0)
      b.Box(14, ry - 6, w - 28, 1, kSessionStatsLine, card);
    b.Symbol(14, ry + 6, 46, faction.mark, kSessionStatsFactionColors[i], card);
    b.Text(72, ry + 4, w - 200, 24, faction.name, 16, kSessionStatsWhite, SessionStatsAlign::Left, card);
    b.Text(72, ry + 30, w - 200, 20,
           shown.resources ? std::format("jetzt {}", session_stats::Short(faction.now)) : std::string("warte ..."), 12,
           kSessionStatsMuted, SessionStatsAlign::Left, card);
    b.Text(w - 140, ry + 2, 126, 28, session_stats::Signed(faction.net), 19,
           faction.net >= 0 ? kSessionStatsGreen : kSessionStatsRed, SessionStatsAlign::Right, card);
    if (faction.spent > 0)
      b.Text(w - 160, ry + 30, 146, 20, std::format("-{} verloren", session_stats::Short(faction.spent)), 12,
             kSessionStatsRed, SessionStatsAlign::Right, card);
  }
  if (shown.tab == SessionStatsTab::kWeek && h > 290)
    b.Text(14, 40 + 3 * 72, w - 28, 54, "Ruf, Beute und Kisten erst ab dem Tagesbuch; ältere Tage kennen nur Kämpfe.",
           12, kSessionStatsMuted, SessionStatsAlign::Left, card, true);
}

// The loot, all of it or from one source as the switches under the heading choose; the image shows the chosen part
// and names it in the heading.
void SessionStatsLoot(SessionStatsBuilder& b, const SessionStatsShown& shown, float x, float y, float w, float h)
{
  const bool filtered =
      session_stats_source >= 0 && session_stats_source < static_cast<int32_t>(session_stats::kSources);
  const auto  index    = static_cast<size_t>(filtered ? session_stats_source : 0);
  const auto& loot     = filtered ? shown.source_loot[index] : shown.loot;
  auto        card     = b.Card(x, y, w, h,
                                filtered && b.Drawing() ? std::format("BEUTE · {}", session_stats::kSourceNames[index])
                                                        : std::string("BEUTE"));
  if (!card)
    return;
  float top = 40;
  if (!b.Drawing()) {
    // The switches: Alle, then the sources.
    constexpr std::array<float, session_stats::kSources + 1> kWidths{38, 50, 40, 40, 54, 74, 52, 72};
    float                                                    sx = x + 14;
    for (size_t i = 0; i < kWidths.size(); ++i) {
      const bool on    = filtered ? i == index + 1 : i == 0;
      const auto label = i == 0 ? std::string_view("Alle") : session_stats::kSourceNames[i - 1];
      b.Button(sx, y + 38, kWidths[i], 24, label, on ? kSessionStatsTabOn : kSessionStatsButton,
               static_cast<SessionStatsAction>(static_cast<int32_t>(SessionStatsAction::kLootAll)
                                               + static_cast<int32_t>(i)),
               12);
      sx += kWidths[i] + 4;
    }
    top = 70;
    if (shown.pending > 0)
      b.Text(80, 12, w - 80 - 14 - 80 - 8 - 96 - 8, 18,
             shown.pending == 1 ? std::string("1 Lieferung wird zugeordnet")
                                : std::format("{} Lieferungen werden zugeordnet", shown.pending),
             12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  }
  const float spent_at  = w - 14 - 80;
  const float gained_at = spent_at - 8 - 96;
  b.Text(gained_at, 12, 96, 18, "erhalten", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  if (!filtered)
    b.Text(spent_at, 12, 80, 18, "ausgegeben", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  if (loot.empty()) {
    std::string empty = shown.resources || shown.tab != SessionStatsTab::kSession
                            ? std::string("noch nichts bewegt")
                            : std::string("warte auf die erste Rohstoffliste");
    if (filtered)
      empty = std::format("noch nichts aus {} zugeordnet", session_stats::kSourceNames[index]);
    b.Text(14, top + 4, w - 28, 24, empty, 14, kSessionStatsMuted, SessionStatsAlign::Left, card);
    return;
  }
  const auto   rows       = static_cast<size_t>(std::max(1.0f, (h - top - 10) / 28));
  const bool   more       = loot.size() > rows;
  const size_t shown_rows = more ? rows - 1 : loot.size();
  for (size_t i = 0; i < shown_rows; ++i) {
    const auto& row = loot[i];
    const float ry  = top + static_cast<float>(i) * 28;
    b.Box(14, ry + 9, 10, 10, row.kinds > 1 ? kSessionStatsGroupColors[0] : kSessionStatsBar, card);
    b.Text(32, ry, gained_at - 40, 28, row.text, 14, kSessionStatsWhite, SessionStatsAlign::Left, card);
    if (row.gained > 0)
      b.Text(gained_at, ry, 96, 28, session_stats::Signed(row.gained), 14, kSessionStatsGreen,
             SessionStatsAlign::Right, card);
    if (row.spent > 0)
      b.Text(spent_at, ry, 80, 28, "-" + session_stats::Short(row.spent), 13, kSessionStatsRed,
             SessionStatsAlign::Right, card);
  }
  if (more)
    b.Text(32, top + static_cast<float>(shown_rows) * 28, w - 46, 28,
           std::format("und {} weitere", loot.size() - shown_rows), 13, kSessionStatsMuted, SessionStatsAlign::Left,
           card);
}

// An event: its picture with the tag and the time left on it when the game has shown one, else a coloured band; then
// the title, the place and the points.
void SessionStatsEventCard(SessionStatsBuilder& b, SessionStatsNode card, float x, float y, float w,
                           const session_stats::Event& event)
{
  constexpr float h   = 176;
  auto            box = b.Box(x, y, w, h, kSessionStatsTile, card);
  if (!box)
    return;
  const auto* art     = SessionStatsArtOf(event);
  const bool  picture = art && b.Picture(0, 0, w, 66, *art, box);
  const auto  scope   = kSessionStatsScopes[static_cast<size_t>(event.scope)];
  float       top     = 36;
  if (picture) {
    const auto tag   = session_stats::Tag(event);
    const auto width = std::min(w - 112, 24 + static_cast<float>(tag.size()) * 7.5f);
    if (auto label = b.Box(6, 6, width, 22, scope, box))
      b.Text(8, 0, width - 16, 22, tag, 12, kSessionStatsWhite, SessionStatsAlign::Left, label);
    top = 70;
  } else {
    b.Box(0, 0, w, 32, scope, box);
    b.Text(10, 0, w - 110, 32, session_stats::Tag(event), 13, kSessionStatsWhite, SessionStatsAlign::Left, box);
  }
  if (auto time = b.Box(w - 96, 6, 88, 20, kSessionStatsTime, box))
    b.Text(0, 0, 88, 20, session_stats::TimeLeft(event.remaining), 12, kSessionStatsWhite, SessionStatsAlign::Center,
           time);
  // The title on one line under a picture, else on up to two.
  const float title_h = picture ? 22 : 44;
  b.Text(10, top, w - 20, title_h, event.title, 15, kSessionStatsWhite, SessionStatsAlign::Left, box, !picture);
  const float rank_y = top + title_h + 2;
  const float big    = picture ? 26 : 30;
  const auto  change = session_stats_event_log.ScoreChange(event);
  if (event.rank > 0) {
    const auto rank_change = session_stats_event_log.RankChange(event);
    b.Text(10, rank_y, 120, big + 8, std::format("#{}", event.rank), big, kSessionStatsGold, SessionStatsAlign::Left,
           box);
    b.Text(130, rank_y + 8, w - 140, 26, SessionStatsRankChange(rank_change), 16,
           rank_change > 0   ? kSessionStatsGreen
           : rank_change < 0 ? kSessionStatsRed
                             : kSessionStatsMuted,
           SessionStatsAlign::Left, box);
    if (!picture)
      b.Text(10, 122, w - 20, 22, std::format("{} Pkt.", session_stats::Short(event.score)), 14, kSessionStatsWhite,
             SessionStatsAlign::Left, box);
  } else {
    b.Text(10, rank_y, w - 20, big + 8, std::format("{} Pkt.", session_stats::Short(event.score)), big - 4,
           kSessionStatsGold, SessionStatsAlign::Left, box);
    if (!picture)
      b.Text(10, 122, w - 20, 22,
             event.next_reward > event.score
                 ? std::format("Meilenstein · nächste bei {}", session_stats::Short(event.next_reward))
                 : std::string("Meilenstein"),
             13, kSessionStatsWhite, SessionStatsAlign::Left, box);
  }
  std::string last = change != 0 ? std::format("{} seit Beginn", session_stats::Signed(change))
                                 : std::string("+0 seit Beginn");
  if (picture && event.rank > 0)
    last = std::format("{} Pkt. · {}", session_stats::Short(event.score), last);
  b.Text(10, 146, w - 20, 22, last, 12, change > 0 ? kSessionStatsGreen : kSessionStatsMuted, SessionStatsAlign::Left,
         box);
}

struct SessionStatsScrollRect : il2cpp::Object {
  using Class = il2cpp::Class<"UnityEngine.UI", "UnityEngine.UI", "ScrollRect">;
};
struct SessionStatsRectMask : il2cpp::Object {
  using Class = il2cpp::Class<"UnityEngine.UI", "UnityEngine.UI", "RectMask2D">;
};

// The leaderboards' scrolling: the list and the scroll bar's thumb while the panel is open, the sizes in base units,
// and how far the list is scrolled, kept over the panel's rebuilds.
struct SessionStatsScroll {
  il2cpp::GcHandle list;
  il2cpp::GcHandle thumb;
  float            view   = 0;
  float            total  = 0;
  float            unit   = 1;
  float            offset = 0;
};
auto& session_stats_scroll = *new SessionStatsScroll;

// How far the list is scrolled, in base units: from the open panel, else as kept.
float SessionStatsScrolled()
{
  auto* list = session_stats_scroll.list.Get<unity::RectTransform>();
  if (unity::Alive(list) && session_stats_scroll.unit > 0)
    session_stats_scroll.offset = list->Get<"anchoredPosition", unity::Vector2>().y / session_stats_scroll.unit;
  return session_stats_scroll.offset;
}

// Moves the scroll bar's thumb to where the list is; every frame while the panel is open.
void SessionStatsScrollFrame()
{
  auto*       thumb  = session_stats_scroll.thumb.Get<unity::RectTransform>();
  const float view   = session_stats_scroll.view;
  const float total  = session_stats_scroll.total;
  if (!unity::Alive(thumb) || total <= view)
    return;
  const float offset = std::clamp(SessionStatsScrolled(), 0.0f, total - view);
  const float top    = (view - view * view / total) * offset / (total - view);
  thumb->Set<"anchoredPosition">(
      unity::Vector2{thumb->Get<"anchoredPosition", unity::Vector2>().x, -top * session_stats_scroll.unit});
}

void SessionStatsEvents(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(4), y = 492, w = SessionStatsSpan(8), h = 430;
  const auto  heading =
      std::format("BESTENLISTEN · DEINE PLÄTZE (VERÄNDERUNG SEIT {})", SessionStatsClockOf(shown.start));
  auto        card    = b.Card(x, y, w, h, heading);
  if (!card)
    return;
  constexpr std::array<std::string_view, 3> kScopeNames{"Solo", "Allianz", "Server"};
  for (size_t i = 0; i < kScopeNames.size(); ++i) {
    const float lx = w - 270 + static_cast<float>(i) * 88;
    b.Box(lx, 16, 10, 10, kSessionStatsScopes[i], card);
    b.Text(lx + 15, 10, 70, 22, kScopeNames[i], 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  }
  if (shown.events.empty()) {
    b.Text(14, 44, w - 28, 24,
           SessionStatsClock::now() - session_stats_first_frame < kSessionStatsEventDelay + std::chrono::seconds(5)
               ? "die Events werden 90 Sekunden nach dem Start gelesen"
               : "keine laufende Bestenliste mit deinem Platz",
           14, kSessionStatsMuted, SessionStatsAlign::Left, card);
    return;
  }
  const float cw = (w - 28 - 30) / 4;
  // The image cannot scroll: seven cards and how many more.
  if (b.Drawing()) {
    const bool more  = shown.events.size() > 8;
    const auto cards = more ? size_t{7} : shown.events.size();
    for (size_t i = 0; i < cards; ++i)
      SessionStatsEventCard(b, card, 14 + static_cast<float>(i % 4) * (cw + 10),
                            42 + static_cast<float>(i / 4) * 186, cw, shown.events[i]);
    if (more)
      if (auto box = b.Box(14 + 3 * (cw + 10), 42 + 186, cw, 176, kSessionStatsTile, card))
        b.Text(10, 0, cw - 20, 176, std::format("+{} weitere Events", shown.events.size() - 7), 18,
               kSessionStatsMuted, SessionStatsAlign::Center, box);
    return;
  }
  // In the game every event, four to a row and two rows in view; the mouse wheel or dragging scrolls the rest into
  // view. The view cuts off what sticks out; the list starts above the view by as far as it was scrolled.
  constexpr float view  = 362;
  const auto      rows  = (shown.events.size() + 3) / 4;
  const float     total = std::max(view, static_cast<float>(rows) * 186 - 10);
  auto            frame = b.Box(14, 42, w - 28, view, unity::Color{0, 0, 0, 0}, card);
  if (!frame.transform)
    return;
  auto* object = frame.transform->gameObject();
  object->AddComponent<SessionStatsRectMask>();
  const float offset = std::clamp(session_stats_scroll.offset, 0.0f, total - view);
  auto        list   = b.Place("NgoSessionStatsEventList", 0, -offset, w - 28, total, frame);
  if (!list.transform)
    return;
  for (size_t i = 0; i < shown.events.size(); ++i)
    SessionStatsEventCard(b, list, static_cast<float>(i % 4) * (cw + 10), static_cast<float>(i / 4) * 186, cw,
                          shown.events[i]);
  session_stats_scroll.list   = il2cpp::GcHandle::Strong(list.transform);
  session_stats_scroll.view   = view;
  session_stats_scroll.total  = total;
  session_stats_scroll.unit   = b.unit;
  session_stats_scroll.offset = offset;
  if (total > view) {
    if (auto* scroll = object->AddComponent<SessionStatsScrollRect>()) {
      scroll->Set<"content">(list.transform);
      scroll->Set<"viewport">(frame.transform);
      scroll->Set<"horizontal">(false);
      scroll->Set<"vertical">(true);
      // MovementType.Clamped: no bouncing past the ends.
      scroll->Set<"movementType">(int32_t{2});
      scroll->Set<"inertia">(false);
      scroll->Set<"scrollSensitivity">(60 * b.unit);
    }
    // The scroll bar in the card's right edge.
    if (auto track = b.Box(w - 11, 42, 5, view, kSessionStatsBarBack, card)) {
      const float height = view * view / total;
      auto        thumb  = b.Box(0, (view - height) * offset / (total - view), 5, height, kSessionStatsHeading, track);
      session_stats_scroll.thumb = thumb.transform ? il2cpp::GcHandle::Strong(thumb.transform) : il2cpp::GcHandle();
    }
    b.Text(w - 274, h - 24, 260, 18, "Mausrad: weitere Events", 12, kSessionStatsMuted, SessionStatsAlign::Right,
           card);
  }
  if (std::ranges::any_of(shown.events, [](const auto& event) { return !SessionStatsArtOf(event); }))
    b.Text(14, h - 24, w - 300, 18,
           "Die Bilder erscheinen, sobald der Event-Bildschirm des Spiels sie einmal gezeigt hat.", 12,
           kSessionStatsMuted, SessionStatsAlign::Left, card);
}

// A table of six columns: the first left-aligned up to its edge, the others right-aligned up to theirs.
using SessionStatsColumns = std::array<float, 6>;
using SessionStatsCells   = std::array<std::string, 6>;

void SessionStatsRow(SessionStatsBuilder& b, SessionStatsNode card, const SessionStatsColumns& edges, float y,
                     const SessionStatsCells& cells, float size, unity::Color color, unity::Color last)
{
  b.Text(14, y, edges[0] - 14, 26, cells[0], size, color, SessionStatsAlign::Left, card);
  for (size_t i = 1; i < cells.size(); ++i)
    b.Text(edges[i - 1] + 4, y, edges[i] - edges[i - 1] - 4, 26, cells[i], size, i + 1 == cells.size() ? last : color,
           SessionStatsAlign::Right, card);
}

void SessionStatsHeadings(SessionStatsBuilder& b, SessionStatsNode card, const SessionStatsColumns& edges, float w,
                          const SessionStatsCells& cells)
{
  SessionStatsRow(b, card, edges, 38, cells, 12, kSessionStatsMuted, kSessionStatsMuted);
  b.Box(14, 66, w - 28, 1, kSessionStatsLine, card);
}

std::string SessionStatsReputationCell(int64_t reputation)
{ return reputation == 0 ? std::string("0") : session_stats::Signed(reputation); }

// Today's sessions from the day book, the running one marked, and the battles fought between them.
void SessionStatsSessions(SessionStatsBuilder& b, const SessionStatsShown& shown, float x, float y, float w, float h)
{
  auto card = b.Card(x, y, w, h, "SITZUNGEN HEUTE");
  if (!card || shown.days.empty())
    return;
  const auto&               day = shown.days.front();
  const SessionStatsColumns edges{200, 290, 380, 470, 580, w - 14};
  SessionStatsHeadings(b, card, edges, w, {"von – bis", "Dauer", "Kämpfe", "verloren", "Kisten", "Ruf"});
  const auto rows = static_cast<size_t>(std::max(1.0f, (h - 76 - 30) / 28));
  float      ry   = 72;
  size_t     row  = 0;
  int32_t    in_sessions = 0;
  for (const auto& [start, part] : day.sessions) {
    in_sessions += part.battles;
    if (row++ >= rows)
      continue;
    const bool running = start == shown.start;
    if (running)
      b.Box(8, ry, w - 16, 28, kSessionStatsRunning, card);
    SessionStatsRow(b, card, edges, ry + 1,
                    {std::format("{} – {}", session_stats::Clock(part.start),
                                 running ? std::string("jetzt") : session_stats::Clock(part.end)),
                     session_stats::Duration(part.end - part.start), battle_stats::Number(part.battles),
                     battle_stats::Number(part.losses), battle_stats::Number(part.chests),
                     SessionStatsReputationCell(part.reputation)},
                    14, kSessionStatsWhite, part.reputation < 0 ? kSessionStatsRed : kSessionStatsGreen);
    ry += 28;
  }
  if (day.sessions.size() > rows)
    b.Text(14, ry, w - 28, 26, std::format("und {} weitere", day.sessions.size() - rows), 13, kSessionStatsMuted,
           SessionStatsAlign::Left, card);
  if (const auto between = day.counts.total.battles - in_sessions; between > 0)
    b.Text(14, h - 30, w - 28, 22,
           std::format("+ {} Kämpfe zwischen den Sitzungen (aus der Liste des Spiels nachgezählt)",
                       battle_stats::Number(between)),
           12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  if (day.sessions.empty())
    b.Text(14, 76, w - 28, 24, "noch keine Sitzung", 14, kSessionStatsMuted, SessionStatsAlign::Left, card);
}

// The own ships destroyed, most often first.
void SessionStatsLosses(SessionStatsBuilder& b, const SessionStatsShown& shown, float x, float y, float w, float h)
{
  auto card = b.Card(x, y, w, h, "EIGENE VERLUSTE");
  if (!card)
    return;
  const auto lost = shown.sum.Lost();
  b.Text(14, 38, w - 28, 22,
         std::format("{} Kämpfe verloren · {} {} zerstört", battle_stats::Number(shown.counts.total.losses),
                     battle_stats::Number(lost), lost == 1 ? "Schiff" : "Schiffe"),
         13, kSessionStatsMuted, SessionStatsAlign::Left, card);
  b.Box(14, 66, w - 28, 1, kSessionStatsLine, card);
  if (shown.sum.lost.empty()) {
    b.Text(14, 76, w - 28, 24, "kein Schiff verloren", 14, kSessionStatsMuted, SessionStatsAlign::Left, card);
    return;
  }
  std::vector<std::pair<std::string, int32_t>> ships(shown.sum.lost.begin(), shown.sum.lost.end());
  std::ranges::stable_sort(ships, [](const auto& x, const auto& y) { return x.second > y.second; });
  const auto   rows       = static_cast<size_t>(std::max(1.0f, (h - 76) / 28));
  const bool   more       = ships.size() > rows;
  const size_t shown_rows = more ? rows - 1 : ships.size();
  for (size_t i = 0; i < shown_rows; ++i) {
    const float ry = 72 + static_cast<float>(i) * 28;
    b.Box(14, ry + 9, 10, 10, kSessionStatsRed, card);
    b.Text(32, ry, w - 110, 28, ships[i].first, 14, kSessionStatsWhite, SessionStatsAlign::Left, card);
    b.Text(w - 80, ry, 66, 28, std::format("{}×", ships[i].second), 14, kSessionStatsRed, SessionStatsAlign::Right,
           card);
  }
  if (more)
    b.Text(32, 72 + static_cast<float>(shown_rows) * 28, w - 46, 28,
           std::format("und {} weitere", ships.size() - shown_rows), 13, kSessionStatsMuted, SessionStatsAlign::Left,
           card);
}

// The week's days, today marked, and the week summed.
void SessionStatsDays(SessionStatsBuilder& b, const SessionStatsShown& shown, float x, float y, float w, float h)
{
  auto card = b.Card(x, y, w, h, "DIE TAGE DER WOCHE");
  if (!card)
    return;
  const SessionStatsColumns edges{140, 240, 330, 420, 530, w - 14};
  SessionStatsHeadings(b, card, edges, w, {"Tag", "Spielzeit", "Kämpfe", "verloren", "Kisten", "Ruf"});
  float ry = 72;
  for (size_t i = 0; i < shown.days.size(); ++i, ry += 34) {
    const auto& day   = shown.days[i];
    const auto  index = shown.first + static_cast<int64_t>(i);
    if (index == shown.today)
      b.Box(8, ry, w - 16, 32, kSessionStatsRunning, card);
    if (index > shown.today) {
      b.Text(14, ry + 3, edges[0] - 14, 26, session_stats::DayLabel(index), 14, kSessionStatsMuted,
             SessionStatsAlign::Left, card);
      b.Text(edges[0] + 4, ry + 3, w - 18 - edges[0], 26, "noch offen", 13, kSessionStatsMuted,
             SessionStatsAlign::Right, card);
      continue;
    }
    const bool detailed = day.Detailed();
    SessionStatsRow(b, card, edges, ry + 3,
                    {session_stats::DayLabel(index),
                     day.seconds > 0 ? session_stats::Duration(day.seconds) : std::string("-"),
                     battle_stats::Number(day.counts.total.battles), battle_stats::Number(day.counts.total.losses),
                     detailed ? battle_stats::Number(day.chests) : std::string("-"),
                     detailed ? SessionStatsReputationCell(day.Reputation()) : std::string("-")},
                    14, detailed || day.counts.total.battles > 0 ? kSessionStatsWhite : kSessionStatsMuted,
                    !detailed ? kSessionStatsMuted : day.Reputation() < 0 ? kSessionStatsRed : kSessionStatsGreen);
  }
  b.Box(14, ry + 4, w - 28, 1, kSessionStatsLine, card);
  SessionStatsRow(b, card, edges, ry + 10,
                  {"Woche", session_stats::Duration(shown.sum.seconds),
                   battle_stats::Number(shown.counts.total.battles), battle_stats::Number(shown.counts.total.losses),
                   battle_stats::Number(shown.chests),
                   SessionStatsReputationCell(shown.reputation_net)},
                  15, kSessionStatsWhite, shown.reputation_net < 0 ? kSessionStatsRed : kSessionStatsGreen);
}

#ifdef NGO_WAR
// --- The war balance ---

std::string SessionStatsWarWhen(int64_t time, int64_t now)
{
  const auto day = battle_stats::FloorDiv(SessionStatsLocal(time), 86400);
  if (day == battle_stats::FloorDiv(SessionStatsLocal(now), 86400))
    return SessionStatsClockOf(time);
  return SessionStatsDate(time).substr(0, 6) + " " + SessionStatsClockOf(time);
}

std::string SessionStatsWarKind(const war_balance::Fight& fight)
{
  switch (fight.kind) {
  case war_balance::Kind::kStation:
    return fight.ours ? "Stationsangriff (wir)" : "Stationsangriff (auf uns)";
  case war_balance::Kind::kMining:
    return fight.ours ? "Mining-Überfall (wir)" : "Mining-Überfall (auf uns)";
  default:
    return fight.ours ? "PvP (wir)" : "PvP (auf uns)";
  }
}

std::string SessionStatsWarCount(int32_t count, std::string_view one, std::string_view many)
{ return std::format("{} {}", count, count == 1 ? one : many); }

std::string SessionStatsWarLabel(int64_t id, SpecService* specs, std::string_view star)
{
  const auto [internal, plain] = SessionStatsResourceName(id, specs);
  return internal.empty() ? "Rohstoff " + std::to_string(id) : session_stats::LabelOf(internal, plain, star).text;
}

// The six tiles: fights, loot, losses, the parsteel balance, station attacks both ways, fights between ships.
void SessionStatsWarTiles(SessionStatsBuilder& b, const war_balance::Summary& summary)
{
  const auto looted = war_balance::Parsteel(summary.loot);
  const auto lost   = war_balance::Parsteel(summary.lost_resources);
  SessionStatsKpi(b, 0, "KÄMPFE GEGEN GEGNER", battle_stats::Number(summary.fights), kSessionStatsWhite,
                  std::format("{} · {} verloren", SessionStatsWarCount(summary.won, "Sieg", "Siege"), summary.lost));
  SessionStatsKpi(b, 1, "ERBEUTET", session_stats::Short(looted), kSessionStatsGold,
                  std::format("Parstahl · aus {}",
                              SessionStatsWarCount(summary.looted_stations, "Stationsangriff", "Stationsangriffen")));
  SessionStatsKpi(b, 2, "VERLOREN", session_stats::Short(lost), kSessionStatsRed,
                  std::format("Parstahl · {} mit Verlust", SessionStatsWarCount(summary.robbed, "Kampf", "Kämpfe")));
  SessionStatsKpi(b, 3, "BILANZ PARSTAHL", session_stats::Signed(looted - lost),
                  looted >= lost ? kSessionStatsGreen : kSessionStatsRed, "erbeutet minus verloren");
  SessionStatsKpi(b, 4, "STATIONSANGRIFFE", std::format("{} : {}", summary.station_ours, summary.station_theirs),
                  kSessionStatsBar, "von uns : auf uns");
  SessionStatsKpi(b, 5, "PVP UND MINING", battle_stats::Number(summary.ships.won + summary.ships.lost),
                  kSessionStatsBar,
                  std::format("{} · {} verloren", SessionStatsWarCount(summary.ships.won, "Sieg", "Siege"),
                              summary.ships.lost));
}

// One row per enemy alliance, the most fights first.
void SessionStatsWarSides(SessionStatsBuilder& b, const war_balance::Summary& summary, bool enemies, float x, float y,
                          float w, float h)
{
  auto card = b.Card(x, y, w, h, "NACH GEGNER-ALLIANZ");
  if (!card)
    return;
  b.Text(w - 14 - 460, 10, 460, 22, "gewonnen : verloren · Beute und Verluste in Parstahl", 12, kSessionStatsMuted,
         SessionStatsAlign::Right, card);
  if (summary.sides.empty()) {
    b.Text(14, 60, w - 28, 60,
           enemies ? "Noch keine Kämpfe gegen deine Gegner-Allianzen seit Kriegsbeginn."
                   : "Keine Gegner-Allianzen eingetragen: im NGO-Fenster unter „Kriegsmodus“.",
           16, kSessionStatsMuted, SessionStatsAlign::Left, card, true);
    return;
  }
  constexpr std::array<std::string_view, 3> kKinds{"Stationen", "PvP", "Mining"};
  const std::array<float, 3> centers{w - 560, w - 470, w - 380};
  b.Text(84, 38, 200, 22, "Allianz", 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  for (size_t i = 0; i < kKinds.size(); ++i)
    b.Text(centers[i] - 45, 38, 90, 22, kKinds[i], 12, kSessionStatsMuted, SessionStatsAlign::Center, card);
  b.Text(w - 300, 38, 140, 22, "erbeutet", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  b.Text(w - 154, 38, 140, 22, "verloren", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  b.Box(14, 64, w - 28, 1, kSessionStatsLine, card);

  constexpr float kRow  = 58;
  const auto      fits  = static_cast<size_t>((h - 74 - 28) / kRow);
  const auto      most  = std::max(1, summary.sides.front().fights);
  const float     names = w - 610 - 84;
  float           row   = 74;
  for (size_t i = 0; i < summary.sides.size() && i < fits; ++i, row += kRow) {
    const auto& side = summary.sides[i];
    if (auto badge = b.Box(14, row + 6, 58, 34, kSessionStatsWarOn, card))
      b.Text(0, 0, 58, 34, side.tag.empty() ? "?" : side.tag, side.tag.size() > 4 ? 11 : 14, kSessionStatsWhite,
             SessionStatsAlign::Center, badge);
    auto name = WarAllianceName(side.tag);
    b.Text(84, row, names, 24, name.empty() ? side.tag : name, 17, kSessionStatsWhite, SessionStatsAlign::Left, card);
    b.Text(84, row + 23, names, 18,
           std::format("{} · zuletzt {}", SessionStatsWarCount(side.fights, "Kampf", "Kämpfe"),
                       SessionStatsWarWhen(side.last, SessionStatsNow())),
           12, kSessionStatsMuted, SessionStatsAlign::Left, card);
    b.Box(84, row + 45, names, 4, kSessionStatsBarBack, card);
    b.Box(84, row + 45, std::max(2.0f, names * static_cast<float>(side.fights) / static_cast<float>(most)), 4,
          kSessionStatsWarRed, card);
    for (size_t k = 0; k < centers.size(); ++k)
      b.Text(centers[k] - 45, row + 8, 90, 26, std::format("{} : {}", side.kinds[k].won, side.kinds[k].lost), 17,
             kSessionStatsWhite, SessionStatsAlign::Center, card);
    b.Text(w - 300, row + 8, 140, 26, side.loot > 0 ? session_stats::Signed(side.loot) : std::string("0"), 17,
           side.loot > 0 ? kSessionStatsGreen : kSessionStatsMuted, SessionStatsAlign::Right, card);
    b.Text(w - 154, row + 8, 140, 26, side.lost > 0 ? "-" + session_stats::Short(side.lost) : std::string("0"), 17,
           side.lost > 0 ? kSessionStatsRed : kSessionStatsMuted, SessionStatsAlign::Right, card);
  }
  std::string foot = "Stationen = Angriffe in beide Richtungen · Mining = Schiffskampf, in dem Fracht erbeutet wurde";
  if (summary.sides.size() > fits)
    foot = std::format("+ {} weitere · ", summary.sides.size() - fits) + foot;
  b.Text(14, h - 28, w - 28, 20, foot, 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
}

// Loot and losses per resource, the most moved first.
void SessionStatsWarResources(SessionStatsBuilder& b, const war_balance::Summary& summary, std::string_view star,
                              float x, float y, float w, float h)
{
  auto card = b.Card(x, y, w, h, "BEUTE UND VERLUSTE");
  if (!card)
    return;
  b.Text(w - 14 - 300, 10, 300, 22, "aus Kampfberichten, sonst der Fracht", 12, kSessionStatsMuted,
         SessionStatsAlign::Right, card);
  const auto order = war_balance::ResourceOrder(summary);
  if (order.empty()) {
    b.Text(14, 60, w - 28, 80,
           summary.reports == 0 ? "Noch kein Kampfbericht gegen einen Gegner gelesen: die Beute steht in den "
                                  "Kampfberichten, die das Spiel lädt."
                                : "In den gelesenen Kampfberichten wechselten keine Rohstoffe den Besitzer.",
           16, kSessionStatsMuted, SessionStatsAlign::Left, card, true);
    return;
  }
  const std::array<float, 3> edges{w - 264, w - 139, w - 14};
  constexpr std::array<std::string_view, 3> kHeads{"erbeutet", "verloren", "Bilanz"};
  b.Text(14, 38, 200, 22, "Rohstoff", 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  for (size_t i = 0; i < edges.size(); ++i)
    b.Text(edges[i] - 120, 38, 120, 22, kHeads[i], 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  b.Box(14, 64, w - 28, 1, kSessionStatsLine, card);
  auto*           specs = SessionStatsSpecs();
  constexpr float kRow  = 32;
  const auto      fits  = static_cast<size_t>((h - 72 - 30) / kRow);
  float           row   = 72;
  for (size_t i = 0; i < order.size() && i < fits; ++i, row += kRow) {
    const auto id     = order[i];
    const auto looted = summary.loot.contains(id) ? summary.loot.at(id) : 0;
    const auto lost   = summary.lost_resources.contains(id) ? summary.lost_resources.at(id) : 0;
    b.Box(14, row + 9, 10, 10, kSessionStatsBar, card);
    b.Text(32, row, edges[0] - 120 - 40, 28, SessionStatsWarLabel(id, specs, star), 15, kSessionStatsWhite,
           SessionStatsAlign::Left, card);
    b.Text(edges[0] - 120, row, 120, 28, looted > 0 ? session_stats::Signed(looted) : std::string("0"), 15,
           looted > 0 ? kSessionStatsGreen : kSessionStatsMuted, SessionStatsAlign::Right, card);
    b.Text(edges[1] - 120, row, 120, 28, lost > 0 ? "-" + session_stats::Short(lost) : std::string("0"), 15,
           lost > 0 ? kSessionStatsRed : kSessionStatsMuted, SessionStatsAlign::Right, card);
    b.Text(edges[2] - 120, row, 120, 28, session_stats::Signed(looted - lost), 15,
           looted >= lost ? kSessionStatsGreen : kSessionStatsRed, SessionStatsAlign::Right, card);
  }
  if (order.size() > fits)
    b.Text(14, row + 2, w - 28, 24, std::format("und {} weitere", order.size() - fits), 13, kSessionStatsMuted,
           SessionStatsAlign::Left, card);
}

// The newest fights.
void SessionStatsWarRecent(SessionStatsBuilder& b, const war_balance::Summary& summary, std::string_view star,
                           int64_t now, float x, float y, float w, float h)
{
  auto card = b.Card(x, y, w, h, "LETZTE KÄMPFE GEGEN GEGNER");
  if (!card)
    return;
  b.Text(w - 14 - 200, 10, 200, 22, std::format("die neuesten {}", summary.recent.size()), 12, kSessionStatsMuted,
         SessionStatsAlign::Right, card);
  if (summary.recent.empty())
    return;
  const std::array<float, 4> lefts{14, 124, 330, 560};
  constexpr std::array<std::string_view, 4> kHeads{"Zeit", "Art", "Gegner", "Ergebnis"};
  for (size_t i = 0; i < lefts.size(); ++i)
    b.Text(lefts[i], 38, 180, 22, kHeads[i], 12, kSessionStatsMuted, SessionStatsAlign::Left, card);
  b.Text(w - 14 - 240, 38, 240, 22, "Beute / Verlust", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  b.Box(14, 64, w - 28, 1, kSessionStatsLine, card);
  auto*           specs = SessionStatsSpecs();
  constexpr float kRow  = 40;
  float           row   = 70;
  for (const auto* fight : summary.recent) {
    if (row + kRow > h)
      break;
    b.Text(lefts[0], row, 106, 30, SessionStatsWarWhen(fight->time, now), 15, kSessionStatsWhite,
           SessionStatsAlign::Left, card);
    b.Text(lefts[1], row, 200, 30, SessionStatsWarKind(*fight), 15, kSessionStatsWhite, SessionStatsAlign::Left, card);
    b.Text(lefts[2], row, 224, 30,
           (fight->name.empty() ? std::string("Spieler") : fight->name) + " [" + fight->tag + "]", 15,
           kSessionStatsWhite, SessionStatsAlign::Left, card);
    b.Text(lefts[3], row, 110, 30, fight->won ? "gewonnen" : "verloren", 15,
           fight->won ? kSessionStatsGreen : kSessionStatsRed, SessionStatsAlign::Left, card);
    // The resource most moved, as loot or as loss.
    std::string  moved = "kein Bericht";
    unity::Color color = kSessionStatsMuted;
    if (fight->report || fight->cargo) {
      moved           = "–";
      const auto& map = fight->won ? fight->loot : fight->lost;
      const auto  top = std::ranges::max_element(map, {}, [](const auto& entry) { return entry.second; });
      if (top != map.end()) {
        moved = (fight->won ? "+" : "-") + session_stats::Short(top->second) + " "
                + SessionStatsWarLabel(top->first, specs, star) + (fight->cargo ? " (Fracht)" : "");
        color = fight->won ? kSessionStatsGreen : kSessionStatsRed;
      }
    }
    b.Text(w - 14 - 240, row, 240, 30, moved, 15, color, SessionStatsAlign::Right, card);
    b.Box(14, row + kRow - 2, w - 28, 1, kSessionStatsLine, card);
    row += kRow;
  }
}

// What the war balance counts and from where.
void SessionStatsWarNotes(SessionStatsBuilder& b, const war_balance::Summary& summary, float x, float y, float w,
                          float h)
{
  auto card = b.Card(x, y, w, h, "SO ZÄHLT DIE KRIEGSBILANZ");
  if (!card)
    return;
  std::string enemies;
  for (const auto& tag : war_mode::ParseList(Config::Get().ui.war_alliances, true))
    enemies += (enemies.empty() ? "" : ", ") + tag;
  const std::array<std::string, 5> notes{
      "Gegner: " + (enemies.empty() ? std::string("keine eingetragen") : enemies),
      "Nur Kämpfe gegen diese Allianzen seit Kriegsbeginn; alle anderen zählen in Sitzung, Heute und Woche.",
      std::format("Beute = was der Kampfbericht als übertragen zeigt, sonst der Anteil an der Fracht beim nächsten "
                  "Andocken. Kampfberichte gelesen: {} von {}.",
                  summary.reports, summary.fights),
      "Mining = Schiffskampf, in dem Fracht den Besitzer wechselte.",
      "Keine Anfragen an den Server: nur was das Spiel ohnehin lädt.",
  };
  const float step = (h - 44) / static_cast<float>(notes.size());
  float       row  = 40;
  for (const auto& note : notes) {
    b.Box(14, row + step / 2 - 3, 6, 6, kSessionStatsWarRed, card);
    b.Text(30, row, w - 44, step, note, 14, kSessionStatsWhite, SessionStatsAlign::Left, card, true);
    row += step;
  }
}

void SessionStatsWar(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  // A red and dark dashed edge under the top bar, as the war mode's tab has.
  for (float x = 0; x < kSessionStatsWidth; x += 36)
    b.Box(x, 64, std::min(18.0f, kSessionStatsWidth - x), 5, kSessionStatsWarRed);
  const auto summary = war_balance::Summarize(WarBalance(), 7);
  const bool enemies = !war_mode::ParseList(Config::Get().ui.war_alliances, true).empty();
  SessionStatsWarTiles(b, summary);
  SessionStatsWarSides(b, summary, enemies, SessionStatsX(0), 212, SessionStatsSpan(7), 330);
  SessionStatsWarResources(b, summary, shown.star, SessionStatsX(7), 212, SessionStatsSpan(5), 330);
  SessionStatsWarRecent(b, summary, shown.star, shown.now, SessionStatsX(0), 554, SessionStatsSpan(7), 368);
  SessionStatsWarNotes(b, summary, SessionStatsX(7), 554, SessionStatsSpan(5), 368);
}
#endif // NGO_WAR

// --- The logbook ---

// The open entry. The names of the resources come from the game, so this runs on its thread.
logbook::Entry SessionStatsLogbookEntry(std::string_view star)
{
  auto*      specs    = SessionStatsSpecs();
  const auto label_of = [&](int64_t id) {
    const auto [internal, plain] = SessionStatsResourceName(id, specs);
    return internal.empty() ? session_stats::Label{std::to_string(id), "", false, false}
                            : session_stats::LabelOf(internal, plain, star);
  };
  const auto today = SessionStatsToday();
  if (session_stats_logbook != logbook::kThisWeek && session_stats_logbook != logbook::kLastWeek) {
    const auto index = session_stats_logbook == logbook::kToday ? today : session_stats_logbook;
    const auto day   = session_stats_book.Of(index);
    return logbook::DayEntry(index, day, logbook::BestLoot(day, label_of), SessionStatsReset(), index == today);
  }
  const bool running = session_stats_logbook == logbook::kThisWeek;
  const auto first   = battle_stats::WeekStart(today) - (running ? 0 : 7);
  std::vector<session_stats::Day> days;
  for (int64_t day = first; day < first + 7; ++day)
    days.push_back(session_stats_book.Of(day));
  const auto* archive = session_stats_lifetime ? &*session_stats_lifetime : nullptr;
  return logbook::WeekEntry(first, days, logbook::BestLoot(session_stats_book.Sum(first, first + 6), label_of),
                            running ? 0 : logbook::WeekBattles(session_stats_book, archive, first - 7), running);
}

// The entry from the top left of a box `w` wide. How far down the image's text goes; without `draw` only measured.
float SessionStatsLogbookText(SessionStatsBuilder& b, SessionStatsNode in, const logbook::Entry& entry, float w,
                              float h, float size, bool draw)
{
  constexpr float pad  = 34;
  const float     wide = w - 2 * pad;
  if (draw) {
    b.Box(0, 0, 5, h, kSessionStatsGold, in);
    b.Text(pad, 22, wide, 42, entry.title, 30, kSessionStatsGold, SessionStatsAlign::Left, in);
    b.Text(pad, 64, wide, 26, entry.sub, 17, kSessionStatsMuted, SessionStatsAlign::Left, in);
  }
  float top = 108;
  if (!entry.tiles.empty()) {
    const float tile = (wide - 3 * kSessionStatsGap) / 4;
    for (size_t i = 0; draw && i < entry.tiles.size(); ++i)
      if (auto box = b.Box(pad + static_cast<float>(i) * (tile + kSessionStatsGap), top, tile, 78, kSessionStatsTile,
                           in)) {
        b.Text(14, 8, tile - 28, 20, entry.tiles[i].label, 14, kSessionStatsHeading, SessionStatsAlign::Left, box);
        b.Text(14, 30, tile - 28, 40, entry.tiles[i].value, 28, kSessionStatsWhite, SessionStatsAlign::Left, box);
      }
    top += 98;
  }
  return b.Story(pad, top, wide, h - top - 20, entry.lines, entry.closing, size, in, draw);
}

void SessionStatsLogbook(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  SessionStatsFlush();
  const auto  today = SessionStatsToday();
  const float x = SessionStatsX(0), w = SessionStatsSpan(3);
  float       y = 78;
  const auto  list = [&](std::string_view heading, const std::vector<logbook::Item>& items) {
    b.Text(x, y, w, 24, heading, 14, kSessionStatsHeading);
    y += 28;
    for (const auto& item : items) {
      const bool on  = item.key == session_stats_logbook;
      auto       row = b.Box(x, y, w, 40, on ? kSessionStatsTabOn : kSessionStatsCard);
      if (row.transform)
        session_stats_controls.push_back(
            {il2cpp::GcHandle::Strong(row.transform), SessionStatsAction::kLogbookEntry, item.key});
      if (row) {
        b.Text(16, 0, w - 140, 40, item.label, 17, kSessionStatsWhite, SessionStatsAlign::Left, row);
        b.Text(w - 126, 0, 110, 40, item.side, 14, on ? kSessionStatsWhite : kSessionStatsMuted,
               SessionStatsAlign::Right, row);
      }
      y += 44;
    }
    y += 10;
  };
  list("WOCHEN", logbook::WeekItems(session_stats_book, today));
  list("TAGE", logbook::DayItems(session_stats_book, today));
  const float height = kSessionStatsHeight - 78 - 14;
  if (auto card = b.Card(SessionStatsX(3), 78, SessionStatsSpan(9), height, ""))
    SessionStatsLogbookText(b, card, SessionStatsLogbookEntry(shown.star), SessionStatsSpan(9), height, 21, true);
}

// --- The medals ---

unity::Color SessionStatsMedalColor(int32_t level)
{
  if (level < 0)
    return kSessionStatsMuted;
  const auto edge = medals::ColorsOf(level).edge;
  return {static_cast<float>(edge.r) / 255, static_cast<float>(edge.g) / 255, static_cast<float>(edge.b) / 255, 1};
}

void SessionStatsMedalBar(SessionStatsBuilder& b, SessionStatsNode in, float x, float y, float w, float h,
                          double part, unity::Color color)
{
  b.Box(x, y, w, h, kSessionStatsTile, in);
  if (const float full = w * static_cast<float>(std::clamp(part, 0.0, 1.0)); full > 0)
    b.Box(x, y, std::max(full, 3.0f), h, color, in);
}

void SessionStatsMedalCard(SessionStatsBuilder& b, size_t index, float x, float y, float w, float h)
{
  const auto& board = MedalBoard();
  const auto& medal = medals::kAll[index];
  const auto  value = board.Best()[index];
  const auto  level = board.LevelOf(index);
  auto        card  = b.Card(x, y, w, h, "");
  if (!card)
    return;
  constexpr float badge = 88, left = badge + 28;
  const float     wide  = w - left - 14;
  const bool      top   = level + 1 >= static_cast<int32_t>(medals::kLevels);
  const auto      next  = static_cast<size_t>(top ? level : level + 1);
  b.Badge(14, (h - badge) / 2, badge, medal.icon, level, false, medal.mark, card);
  b.Text(left, 14, wide - 70, 26, medal.name, 18, kSessionStatsWhite, SessionStatsAlign::Left, card);
  b.Text(left + wide - 90, 14, 90, 26, level < 0 ? "noch offen" : medals::kLevelNames[static_cast<size_t>(level)], 14,
         SessionStatsMedalColor(level), SessionStatsAlign::Right, card);
  const auto mined = index == medals::kTours ? board.mining.Amount() : 0;
  b.Text(left, 40, wide, 22,
         mined > 0 ? std::format("{} · {} abgebaut", medal.what, session_stats::Short(mined)) : std::string(medal.what),
         14, kSessionStatsMuted, SessionStatsAlign::Left, card);
  SessionStatsMedalBar(b, card, left, 70, wide, 8,
                       static_cast<double>(value) / static_cast<double>(medal.steps[next]),
                       SessionStatsMedalColor(static_cast<int32_t>(next)));
  b.Text(left, 86, wide / 2, 24, medals::Amount(index, value), 16, kSessionStatsWhite, SessionStatsAlign::Left, card);
  b.Text(left + wide / 2 - 40, 86, wide / 2 + 40, 24,
         top ? std::string("höchste Stufe")
             : std::format("{} ab {}", medals::kLevelNames[next], medals::Amount(index, medal.steps[next])),
         14, kSessionStatsMuted, SessionStatsAlign::Right, card);
}

void SessionStatsMedals(SessionStatsBuilder& b)
{
  using medals::Section;
  const auto& board  = MedalBoard();
  const auto  points = board.Total();
  const auto  rank   = medals::RankOf(points);
  const bool  last   = rank + 1 >= medals::kRanks.size();
  float       y      = 78;
  if (auto card = b.Card(SessionStatsX(0), y, SessionStatsSpan(12), 62, "")) {
    const float w = SessionStatsSpan(12);
    b.Text(18, 6, 400, 18, "DEIN RANG", 13, kSessionStatsHeading, SessionStatsAlign::Left, card);
    b.Text(18, 23, 400, 34, medals::kRanks[rank].name, 26, kSessionStatsGold, SessionStatsAlign::Left, card);
    const auto from = medals::kRanks[rank].points;
    const auto to   = last ? points : medals::kRanks[rank + 1].points;
    SessionStatsMedalBar(b, card, 430, 26, w - 430 - 340, 10,
                         last ? 1.0 : static_cast<double>(points - from) / (to - from), kSessionStatsGold);
    b.Text(w - 318, 5, 300, 28, medals::Board::PointsText(points), 21, kSessionStatsWhite, SessionStatsAlign::Right,
           card);
    b.Text(w - 318, 33, 300, 22,
           last ? std::string("höchster Rang")
                : std::format("{} ab {} Punkten", medals::kRanks[rank + 1].name, medals::kRanks[rank + 1].points),
           14, kSessionStatsMuted, SessionStatsAlign::Right, card);
  }
  y += 62 + 8;

  constexpr float height = 124, heading = 24;
  // One section from grid column `column` on, its cards `span` columns wide.
  const auto section = [&](Section which, std::string_view name, int column, int span) {
    b.Text(SessionStatsX(column), y, SessionStatsSpan(12 - column), heading, name, 14, kSessionStatsHeading);
    for (size_t i = 0; i < medals::kMedals; ++i)
      if (medals::kAll[i].section == which) {
        SessionStatsMedalCard(b, i, SessionStatsX(column), y + heading, SessionStatsSpan(span), height);
        column += span;
      }
  };
  constexpr float row = heading + height + 10;
  section(Section::kCombat, "KAMPF", 0, 3);
  y += row;
  section(Section::kFoes, "GEGNER", 0, 3);
  section(Section::kEconomy, "WIRTSCHAFT", 6, 3);
  y += row;
  section(Section::kFactions, "FRAKTIONEN · höchster Ruf, Stufen wie die fünf Ruf-Sperren im Spiel", 0, 4);
  y += row;
  section(Section::kService, "DIENST", 0, 3);
  y += row;
  b.Text(SessionStatsX(0), y, SessionStatsSpan(12), heading,
         std::format("SONDERORDEN · einmalig, je {} Punkte", medals::kSpecialPoints), 14, kSessionStatsHeading);
  y += heading;
  for (size_t i = 0; i < medals::kSpecials; ++i) {
    const auto&     special = medals::kAllSpecials[i];
    const bool      earned  = board.Special()[i];
    constexpr float badge   = 76;
    if (auto card = b.Card(SessionStatsX(static_cast<int>(i) * 3), y, SessionStatsSpan(3), 96, "")) {
      const float wide = SessionStatsSpan(3) - badge - 40;
      b.Badge(14, 10, badge, special.icon, earned ? medals::kSpecialLevel : -1, true, "", card);
      b.Text(badge + 28, 12, wide, 26, special.name, 18, earned ? kSessionStatsWhite : kSessionStatsMuted,
             SessionStatsAlign::Left, card);
      b.Text(badge + 28, 40, wide, 44, special.what, 14, kSessionStatsMuted, SessionStatsAlign::Left, card, true);
    }
  }
}

// The whole panel inside its one-unit edge, for the game and for the image alike.
void SessionStatsLayout(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  b.Box(1, 1, kSessionStatsWidth - 2, kSessionStatsHeight - 2, kSessionStatsWindow);
  SessionStatsTop(b, shown);
  if (shown.tab == SessionStatsTab::kWar) {
#ifdef NGO_WAR
    SessionStatsWar(b, shown);
#endif
    return;
  }
  if (shown.tab == SessionStatsTab::kLogbook) {
    SessionStatsLogbook(b, shown);
    return;
  }
  if (shown.tab == SessionStatsTab::kMedals) {
    SessionStatsMedals(b);
    return;
  }
  SessionStatsKpis(b, shown);
  switch (shown.tab) {
  case SessionStatsTab::kSession:
    SessionStatsTimeline(b, shown);
    SessionStatsFoes(b, shown.counts, SessionStatsX(4), 212, SessionStatsSpan(5), 268, 6, 66);
    SessionStatsReputation(b, shown, SessionStatsX(9), 212, SessionStatsSpan(3), 268);
    SessionStatsLoot(b, shown, SessionStatsX(0), 492, SessionStatsSpan(4), 430);
    SessionStatsEvents(b, shown);
    break;
  case SessionStatsTab::kToday:
    SessionStatsDayTimeline(b, shown);
    SessionStatsFoes(b, shown.counts, SessionStatsX(4), 212, SessionStatsSpan(5), 268, 6, 66);
    SessionStatsReputation(b, shown, SessionStatsX(9), 212, SessionStatsSpan(3), 268);
    SessionStatsLoot(b, shown, SessionStatsX(0), 492, SessionStatsSpan(4), 430);
    SessionStatsSessions(b, shown, SessionStatsX(4), 492, SessionStatsSpan(5), 430);
    SessionStatsLosses(b, shown, SessionStatsX(9), 492, SessionStatsSpan(3), 430);
    break;
  case SessionStatsTab::kWeek:
    SessionStatsWeekChart(b, shown);
    SessionStatsFoes(b, shown.counts, SessionStatsX(7), 212, SessionStatsSpan(5), 300, 8, 50);
    SessionStatsReputation(b, shown, SessionStatsX(0), 524, SessionStatsSpan(3), 398);
    SessionStatsLoot(b, shown, SessionStatsX(3), 524, SessionStatsSpan(4), 398);
    SessionStatsDays(b, shown, SessionStatsX(7), 524, SessionStatsSpan(5), 398);
    break;
  case SessionStatsTab::kLogbook:
  case SessionStatsTab::kMedals:
  case SessionStatsTab::kWar:
    break;
  }
}

void CloseSessionStats()
{
  if (auto* panel = session_stats_panel.Get<unity::GameObject>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel);
  session_stats_panel      = il2cpp::GcHandle();
  session_stats_copy_label = il2cpp::GcHandle();
  session_stats_controls.clear();
  session_stats_open   = false;
  session_stats_scroll = SessionStatsScroll{};
}

// Builds the panel anew in the middle of the profile, as large as the profile allows; the leaderboards stay scrolled
// as they were.
void ShowSessionStats(unity::RectTransform* space, il2cpp::Object* font)
{
  SessionStatsScrolled();
  session_stats_scroll.list  = il2cpp::GcHandle();
  session_stats_scroll.thumb = il2cpp::GcHandle();
  if (auto* panel = session_stats_panel.Get<unity::GameObject>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel);
  session_stats_controls.clear();
  session_stats_built = SessionStatsClock::now();
  if (session_stats_tab == SessionStatsTab::kWar && !SessionStatsWarOn())
    session_stats_tab = SessionStatsTab::kSession;

  const auto  area = space->rect();
  const float unit = std::min(area.width * 0.97f / kSessionStatsWidth, area.height * 0.95f / kSessionStatsHeight);
  if (unit <= 0)
    return;
  il2cpp::GcHandle root;
  auto*            rect = unity::CreateUiObject("CommunityMod_SessionStats", space, root);
  if (!rect)
    return;
  auto* object = rect->gameObject();
  if (auto* image = object->AddComponent<unity::Image>()) {
    image->SetColor(kSessionStatsBorder);
    image->SetRaycastTarget(true);
  }
  rect->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {kSessionStatsWidth * unit, kSessionStatsHeight * unit},
              {0, 0});
  SessionStatsBuilder builder{rect, font, unit};
  const auto          symbols = SessionStatsSymbolsFor(font);
  if (session_stats_tab == SessionStatsTab::kSession)
    SessionStatsFindSprites(session_stats_events);
  SessionStatsLayout(builder, SessionStatsGather(symbols.star, session_stats_tab));
  rect->SetAsLastSibling();
  object->SetActive(true);
  session_stats_panel = il2cpp::GcHandle::Strong(object);
  session_stats_open  = true;
}

// --- The Discord image ---

#if _WIN32
constexpr float kSessionStatsLogbookWidth = 960;

// The logbook's open entry alone, with the mod's name below. The image's height; without `draw` only measured.
float SessionStatsLogbookPicture(SessionStatsBuilder& b, const logbook::Entry& entry, float height, bool draw)
{
  constexpr float w = kSessionStatsLogbookWidth;
  SessionStatsNode in;
  if (draw)
    in = b.Box(1, 1, w - 2, height - 2, kSessionStatsCard);
  const float end = SessionStatsLogbookText(b, in, entry, w - 2, height - 2, 21, draw);
  if (draw) {
    b.Box(34, height - 48, w - 70, 1, kSessionStatsLine, in);
    b.Text(34, height - 42, w - 70, 28, "NGO Community Mod", 15, kSessionStatsMuted, SessionStatsAlign::Left, in);
  }
  return end + 24 + 48;
}

constexpr float kSessionStatsMedalsWidth = 860;

// The rank, the six best medals and the special ones, without the player's name. The image's height, as above.
float SessionStatsMedalsPicture(SessionStatsBuilder& b, float height, bool draw)
{
  struct One {
    std::string_view name;
    std::string_view level;
    std::string_view mark;
    medals::Icon     icon;
    int32_t          tier;
    bool             star;
  };
  const auto&      board = MedalBoard();
  std::vector<One> best;
  int32_t          held = 0, special = 0;
  for (size_t i = 0; i < medals::kMedals; ++i)
    if (const auto level = board.LevelOf(i); level >= 0) {
      const auto& medal = medals::kAll[i];
      best.push_back(
          {medal.name, medals::kLevelNames[static_cast<size_t>(level)], medal.mark, medal.icon, level, false});
      ++held;
    }
  std::ranges::stable_sort(best, std::ranges::greater{}, &One::tier);
  best.resize(std::min<size_t>(best.size(), 6), One{});
  for (size_t i = 0; i < medals::kSpecials; ++i)
    if (board.Special()[i]) {
      const auto& medal = medals::kAllSpecials[i];
      best.push_back({medal.name, "Sonderorden", "", medal.icon, medals::kSpecialLevel, true});
      ++special;
    }
  constexpr float w = kSessionStatsMedalsWidth, pad = 34, badge = 104, row = 172;
  const size_t    columns = best.size() > 8 ? 5 : 4;
  const auto      rows    = static_cast<float>((best.size() + columns - 1) / columns);
  const float     end     = 116 + rows * row + 52;
  if (!draw)
    return end;
  auto in = b.Box(1, 1, w - 2, height - 2, kSessionStatsCard);
  b.Box(0, 0, 5, height - 2, kSessionStatsGold, in);
  b.Text(pad, 20, w - 2 * pad, 44, medals::kRanks[medals::RankOf(board.Total())].name, 34, kSessionStatsGold,
         SessionStatsAlign::Left, in);
  b.Text(pad, 66, w - 2 * pad, 26,
         std::format("{} · {} von {} Orden · {} von {} Sonderorden", medals::Board::PointsText(board.Total()), held,
                     size_t{medals::kMedals}, special, size_t{medals::kSpecials}),
         18, kSessionStatsMuted, SessionStatsAlign::Left, in);
  const float cell = (w - 2 * pad) / static_cast<float>(columns);
  for (size_t i = 0; i < best.size(); ++i) {
    const auto& one = best[i];
    const float x   = pad + static_cast<float>(i % columns) * cell;
    const float y   = 116 + static_cast<float>(i / columns) * row;
    b.Badge(x + (cell - badge) / 2, y, badge, one.icon, one.tier, one.star, one.mark, in);
    b.Text(x, y + badge + 4, cell, 24, one.name, 17, kSessionStatsWhite, SessionStatsAlign::Center, in);
    b.Text(x, y + badge + 28, cell, 20, one.level, 14, SessionStatsMedalColor(one.tier), SessionStatsAlign::Center, in);
  }
  b.Box(pad, height - 48, w - 2 * pad - 2, 1, kSessionStatsLine, in);
  b.Text(pad, height - 42, w - 2 * pad, 28, "NGO Community Mod", 15, kSessionStatsMuted, SessionStatsAlign::Left, in);
  return end;
}

// Draws the panel as the game shows it, at one pixel per base unit and without its buttons, or the logbook's open
// entry or the best medals alone, and puts it on the clipboard as a bitmap (CF_DIB), which Discord pastes as an image.
// Nothing is saved.
bool CopySessionStatsImage()
{
  const SessionStatsSymbols symbols;
  std::map<int, HFONT>      fonts;
  SessionStatsBuilder       builder{nullptr, nullptr, 1};
  builder.fonts      = &fonts;
  const bool     log    = session_stats_tab == SessionStatsTab::kLogbook;
  const bool     orders = session_stats_tab == SessionStatsTab::kMedals;
  logbook::Entry entry;
  int            width = static_cast<int>(kSessionStatsWidth), height = static_cast<int>(kSessionStatsHeight);
  if (log) {
    entry      = SessionStatsLogbookEntry(symbols.star);
    builder.dc = CreateCompatibleDC(nullptr);
    if (!builder.dc)
      return false;
    width  = static_cast<int>(kSessionStatsLogbookWidth);
    height = static_cast<int>(std::ceil(SessionStatsLogbookPicture(builder, entry, 0, false)));
    // The fonts stay for the drawing; none may be selected when they are deleted.
    SelectObject(builder.dc, GetStockObject(DEFAULT_GUI_FONT));
    DeleteDC(builder.dc);
  } else if (orders) {
    width  = static_cast<int>(kSessionStatsMedalsWidth);
    height = static_cast<int>(SessionStatsMedalsPicture(builder, 0, false));
  }
  const auto free_fonts = [&] {
    for (const auto& [size, font] : fonts)
      DeleteObject(font);
  };
  BITMAPINFO info{};
  info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth       = width;
  info.bmiHeader.biHeight      = height;
  info.bmiHeader.biPlanes      = 1;
  info.bmiHeader.biBitCount    = 24;
  info.bmiHeader.biCompression = BI_RGB;
  void*   bits                 = nullptr;
  HDC     dc                   = CreateCompatibleDC(nullptr);
  HBITMAP bitmap               = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (bitmap)
      DeleteObject(bitmap);
    if (dc)
      DeleteDC(dc);
    free_fonts();
    return false;
  }
  auto* old_bitmap = SelectObject(dc, bitmap);
  auto* old_font   = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
  SetBkMode(dc, TRANSPARENT);

  builder.dc = dc;
  builder.Box(0, 0, static_cast<float>(width), static_cast<float>(height), kSessionStatsBorder);
  if (log)
    SessionStatsLogbookPicture(builder, entry, static_cast<float>(height), true);
  else if (orders)
    SessionStatsMedalsPicture(builder, static_cast<float>(height), true);
  else
    SessionStatsLayout(builder, SessionStatsGather(symbols.star, session_stats_tab));
  GdiFlush();

  // CF_DIB: the header, then the rows bottom-up, each padded to four bytes, as the DIB section holds them.
  const size_t stride = (static_cast<size_t>(width) * 3 + 3) & ~static_cast<size_t>(3);
  const size_t bytes  = stride * static_cast<size_t>(height);
  bool         copied = false;
  if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + bytes)) {
    if (auto* target = static_cast<unsigned char*>(GlobalLock(memory))) {
      auto header        = info.bmiHeader;
      header.biSizeImage = static_cast<DWORD>(bytes);
      std::memcpy(target, &header, sizeof header);
      std::memcpy(target + sizeof header, bits, bytes);
      GlobalUnlock(memory);
      HWND owner = GetActiveWindow();
      if (!owner)
        owner = GetForegroundWindow();
      if (OpenClipboard(owner)) {
        EmptyClipboard();
        copied = SetClipboardData(CF_DIB, memory) != nullptr;
        CloseClipboard();
      }
    }
    if (!copied)
      GlobalFree(memory);
  }

  SelectObject(dc, old_font);
  SelectObject(dc, old_bitmap);
  free_fonts();
  DeleteObject(bitmap);
  DeleteDC(dc);
  return copied;
}
#endif

void SessionStatsCopy()
{
#if _WIN32
  const bool copied = CopySessionStatsImage();
  spdlog::info("[SessionStats] {}", copied ? "copied the statistics to the clipboard as an image"
                                           : "could not copy the statistics to the clipboard");
  if (auto* label = session_stats_copy_label.Get<unity::TMP_Text>(); unity::Alive(label))
    label->SetText(copied ? "Kopiert: mit Strg+V einfügen" : "Kopieren fehlgeschlagen");
  session_stats_copied_until = SessionStatsClock::now() + std::chrono::seconds(3);
#endif
}

// --- The button ---

// The profile's title text and close button, found as the battle statistics find them.
struct SessionStatsTitleBar {
  unity::Rect     title;
  float           title_end = 0;
  unity::Rect     close;
  il2cpp::Object* font = nullptr;
};

std::optional<SessionStatsTitleBar> SessionStatsFindTitleBar(unity::Transform* view, unity::RectTransform* space)
{
  auto* title_transform = view->FindNamed("Title");
  auto* title_object    = title_transform ? title_transform->gameObject() : nullptr;
  auto* title_text      = title_object && title_object->activeInHierarchy()
                              ? title_object->GetComponent<unity::TMP_Text>()
                              : nullptr;
  auto* title_rect      = title_text ? title_transform->As<unity::RectTransform>() : nullptr;
  if (!title_rect)
    return std::nullopt;
  SessionStatsTitleBar bar;
  bar.title         = title_rect->RectIn(space);
  bar.font          = title_text->font();
  const float scale = title_rect->rect().width > 0 ? bar.title.width / title_rect->rect().width : 1;
  bar.title_end     = bar.title.x + std::min(bar.title.width, title_text->preferredWidth() * scale);

  bool  found   = false;
  auto* object  = view->gameObject();
  auto* buttons = object ? object->GetComponentsInChildren<unity::Selectable>(false) : nullptr;
  for (size_t i = 0; buttons && i < buttons->size(); ++i) {
    auto* button = (*buttons)[i];
    auto* rect   = button ? button->transform()->As<unity::RectTransform>() : nullptr;
    if (!rect)
      continue;
    const auto  box    = rect->RectIn(space);
    const float middle = box.y + box.height / 2;
    if (middle < bar.title.y || middle > bar.title.y + bar.title.height || box.x < bar.title_end)
      continue;
    if (!found || box.x > bar.close.x) {
      bar.close = box;
      found     = true;
    }
  }
  if (!found)
    return std::nullopt;
  return bar;
}

void HideSessionStatsButton()
{
  if (auto* button = session_stats_button.Get<unity::GameObject>(); unity::Alive(button))
    button->SetActive(false);
}

// Places the button left of the close button, as tall as it; below it when the title bar has no room left.
void PlaceSessionStatsButton(PlayerProfileViewController* view)
{
  auto*       transform = view->transform();
  auto*       space     = transform ? transform->As<unity::RectTransform>() : nullptr;
  const auto  bar       = space ? SessionStatsFindTitleBar(transform, space) : std::nullopt;
  std::string how;
  if (!bar) {
    HideSessionStatsButton();
    how = "no title bar found";
  } else {
    const float height    = bar->close.height;
    const float gap       = height * 0.3f;
    const auto  neighbour = bar->close;
    const float right     = neighbour.x - gap;
    const float room      = right - (bar->title_end + gap);
    float       width     = std::min(room, height * 4.2f);
    unity::Rect place{};
    if (width >= height * 2.6f) {
      place = {right - width, bar->close.y, width, height};
      how   = std::format("left of the close button ({:.0f} wide)", width);
    } else {
      width = height * 4.2f;
      place = {neighbour.x + neighbour.width - width, neighbour.y - height - gap * 0.5f, width, height};
      how   = std::format("below the close button (title bar room {:.0f})", room);
    }
    auto* button = session_stats_button.Get<unity::GameObject>();
    if (!unity::Alive(button) || button->transform()->parent() != transform) {
      il2cpp::GcHandle root, text;
      auto*            rect   = unity::CreateUiObject("CommunityMod_SessionStatsButton", transform, root);
      auto*            object = rect ? rect->gameObject() : nullptr;
      if (auto* image = object ? object->AddComponent<unity::Image>() : nullptr) {
        image->SetColor(kSessionStatsButton);
        image->SetRaycastTarget(true);
        auto* label_rect = unity::CreateUiObject("Label", rect, text);
        auto* label = label_rect ? text.Get<unity::GameObject>()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
        if (label) {
          label->SetFont(bar->font);
          label->SetFontSize(height * 0.42f);
          label->SetAlignment(unity::TMP_Text::Alignment::Center);
          label->SetColor(kSessionStatsWhite);
          label->SetRaycastTarget(false);
          label->SetEnableWordWrapping(false);
          label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
          label->SetText("Statistik");
          label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-height * 0.3f, 0}, {0, 0});
          text.Get<unity::GameObject>()->SetActive(true);
        }
        session_stats_button = il2cpp::GcHandle::Strong(object);
        button               = object;
      }
    }
    if (unity::Alive(button)) {
      auto*      rect = button->transform()->As<unity::RectTransform>();
      const auto own  = space->rect();
      rect->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {place.width, place.height},
                  {place.x + place.width / 2 - (own.x + own.width / 2),
                   place.y + place.height / 2 - (own.y + own.height / 2)});
      button->SetActive(true);
    }
  }
  if (how != session_stats_place_log) {
    session_stats_place_log = how;
    spdlog::info("[SessionStats] profile button: {}", how);
  }
}

bool SessionStatsPressed()
{
  const bool down          = unity::Input::GetMouseButton(0);
  const bool press         = down && !session_stats_mouse_down;
  session_stats_mouse_down = down;
  return press;
}

void SessionStatsProfileFrame()
{
  PlayerProfileViewController* view = nullptr;
  for (auto* instance : unity::Instances<PlayerProfileViewController>())
    if (unity::Alive(instance))
      view = instance;
  if (!view) {
    session_stats_mouse_down = unity::Input::GetMouseButton(0);
    if (session_stats_open)
      CloseSessionStats();
    session_stats_view = il2cpp::GcHandle();
    return;
  }
  if (session_stats_view.Get<PlayerProfileViewController>() != view) {
    session_stats_view = il2cpp::GcHandle::Strong(view);
    CloseSessionStats();
    session_stats_placed = {};
  }
  const bool press = SessionStatsPressed();
  if (SessionStatsClock::now() - session_stats_placed >= std::chrono::milliseconds(250)) {
    session_stats_placed = SessionStatsClock::now();
    if (view->IsOwn())
      PlaceSessionStatsButton(view);
    else {
      HideSessionStatsButton();
      if (session_stats_open)
        CloseSessionStats();
    }
  }

  auto* space = view->transform() ? view->transform()->As<unity::RectTransform>() : nullptr;
  auto* title = space ? view->transform()->FindNamed("Title") : nullptr;
  auto* text  = title && title->gameObject() ? title->gameObject()->GetComponent<unity::TMP_Text>() : nullptr;
  if (press && space && text) {
    if (session_stats_open)
      for (const auto& control : session_stats_controls) {
        auto* rect = control.rect.Get<unity::RectTransform>();
        if (!unity::Alive(rect) || !MouseOver(rect))
          continue;
        switch (control.action) {
        case SessionStatsAction::kClose:
          CloseSessionStats();
          break;
        case SessionStatsAction::kCopy:
          SessionStatsCopy();
          break;
        case SessionStatsAction::kSession:
        case SessionStatsAction::kToday:
        case SessionStatsAction::kWeek:
          session_stats_tab = control.action == SessionStatsAction::kSession ? SessionStatsTab::kSession
                              : control.action == SessionStatsAction::kToday ? SessionStatsTab::kToday
                                                                             : SessionStatsTab::kWeek;
          ShowSessionStats(space, text->font());
          break;
        case SessionStatsAction::kLootAll:
        case SessionStatsAction::kLootRaid:
        case SessionStatsAction::kLootPvp:
        case SessionStatsAction::kLootPve:
        case SessionStatsAction::kLootEvent:
        case SessionStatsAction::kLootRefinery:
        case SessionStatsAction::kLootChest:
        case SessionStatsAction::kLootOther:
          session_stats_source = static_cast<int32_t>(control.action)
                                 - static_cast<int32_t>(SessionStatsAction::kLootRaid);
          ShowSessionStats(space, text->font());
          break;
        case SessionStatsAction::kWar:
          session_stats_tab = SessionStatsTab::kWar;
          ShowSessionStats(space, text->font());
          break;
        case SessionStatsAction::kLogbookEntry:
          session_stats_logbook = control.value;
          [[fallthrough]];
        case SessionStatsAction::kLogbook:
          session_stats_tab = SessionStatsTab::kLogbook;
          ShowSessionStats(space, text->font());
          spdlog::info("[SessionStats] logbook entry {} opened", session_stats_logbook);
          break;
        case SessionStatsAction::kMedals:
          session_stats_tab = SessionStatsTab::kMedals;
          ShowSessionStats(space, text->font());
          break;
        case SessionStatsAction::kNewWar:
          if (SessionStatsClock::now() < session_stats_new_war_until) {
            session_stats_new_war_until = {};
#ifdef NGO_WAR
            WarBalanceNewWar();
#endif
          } else {
            session_stats_new_war_until = SessionStatsClock::now() + std::chrono::seconds(5);
          }
          ShowSessionStats(space, text->font());
          break;
        }
        return;
      }
    auto* button = session_stats_button.Get<unity::GameObject>();
    auto* rect   = unity::Alive(button) && button->activeInHierarchy()
                       ? button->transform()->As<unity::RectTransform>()
                       : nullptr;
    if (rect && MouseOver(rect)) {
      if (session_stats_open)
        CloseSessionStats();
      else
        ShowSessionStats(space, text->font());
      return;
    }
  }
  if (session_stats_open && space && text) {
    if (SessionStatsClock::now() >= session_stats_copied_until
        && session_stats_copied_until != SessionStatsClock::time_point{}) {
      session_stats_copied_until = {};
      if (auto* label = session_stats_copy_label.Get<unity::TMP_Text>(); unity::Alive(label))
        label->SetText("Für Discord kopieren");
    }
    const bool asked = session_stats_new_war_until != SessionStatsClock::time_point{}
                       && SessionStatsClock::now() >= session_stats_new_war_until;
    if (asked)
      session_stats_new_war_until = {};
    if (asked || SessionStatsClock::now() - session_stats_built >= kSessionStatsRebuild)
      ShowSessionStats(space, text->font());
    SessionStatsScrollFrame();
  }
}

// --- Frame ---

void SessionStatsFrame()
{
  if (!Config::Get().ui.session_stats) {
    if (session_stats_open)
      CloseSessionStats();
    HideSessionStatsButton();
    return;
  }
  const auto now = SessionStatsClock::now();
  if (session_stats_start == 0) {
    session_stats_start       = SessionStatsNow();
    session_stats_first_frame = now;
    session_stats_logged      = now;
    session_stats_battles     = session_stats::Battles(session_stats_start);
    session_stats_flushed     = now;
    session_stats_saved       = now;
  }
  if (!session_stats_book_loaded) {
    SessionStatsLoadBook();
    SessionStatsLoadLifetime();
  }
  if (!session_stats_pictures_loaded)
    SessionStatsLoadPictures();
  SessionStatsProfileFrame();
  if (now - session_stats_battles_checked >= kSessionStatsBattlePeriod) {
    session_stats_battles_checked = now;
    SessionStatsCountBattles();
    int64_t reputation = 0;
    bool    started    = false;
    {
      std::scoped_lock lock(session_stats_mutex);
      started = session_stats_ledger.Started();
      for (const auto& faction : session_stats::kFactions)
        reputation += session_stats_ledger.Now(faction.reputation);
    }
    if (started)
      session_stats_reputation[(SessionStatsNow() - session_stats_start) / session_stats::kBucketSeconds] =
          reputation;
  }
  if (now - session_stats_first_frame >= kSessionStatsEventDelay
      && now - session_stats_events_checked >= kSessionStatsEventPeriod) {
    session_stats_events_checked = now;
    SessionStatsReadEvents();
    SessionStatsFindSprites(session_stats_events);
  }
  if (now - session_stats_first_frame >= kSessionStatsEventDelay
      && now - session_stats_claims_checked >= kSessionStatsClaimPeriod) {
    session_stats_claims_checked = now;
    SessionStatsReadClaims();
  }
  if (now - session_stats_settled >= kSessionStatsSettlePeriod) {
    session_stats_settled = now;
    SessionStatsSettle();
  }
  if (now - session_stats_art_checked >= kSessionStatsArtPeriod) {
    session_stats_art_checked = now;
    SessionStatsCollectArt();
    SessionStatsStorePictures();
  }
  if (now - session_stats_flushed >= kSessionStatsFlushPeriod)
    SessionStatsFlush();
  if (now - session_stats_saved >= kSessionStatsSavePeriod)
    SessionStatsSaveBook();
  if (now - session_stats_logged >= kSessionStatsLogPeriod) {
    session_stats_logged = now;
    SessionStatsLog();
  }
}

void ResetSessionStats()
{
  // The day book is written now, with what came in put to its sources as far as known; the session's numbers and the
  // mod's picture copies stay; the game's objects are gone.
  SessionStatsSettle(true);
  SessionStatsFlush();
  SessionStatsSaveBook();
  session_stats_sprites.clear();
  session_stats_sprites_ever = false;
  session_stats_button     = il2cpp::GcHandle();
  session_stats_panel      = il2cpp::GcHandle();
  session_stats_view       = il2cpp::GcHandle();
  session_stats_copy_label = il2cpp::GcHandle();
  session_stats_controls.clear();
  session_stats_open   = false;
  session_stats_scroll = SessionStatsScroll{};
}

bool InstallSessionStats()
{
  unity::Track<PlayerProfileViewController>("AboutToShow", "AboutToHide");
  il2cpp::HookSet hooks("SessionStats");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               SessionStats_ProcessResultInternal_Hook);
  // Apart, so the statistics go in without it when the game changed the method.
  il2cpp::HookSet refinery("SessionStatsRefinery");
  IL2CPP_STAGE(refinery, ShopSceneManager::Class::Method("BulkClaimSelectionByCategory", 1),
               SessionStats_BulkClaim_Hook);
  refinery.Commit();
  return hooks.Commit();
}
} // namespace

const Feature kSessionStats{"SessionStats", nullptr, InstallSessionStats, SessionStatsFrame, ResetSessionStats};

std::vector<briefing::Fight> BriefingFights(std::time_t since)
{
  // Read once per battle: naming a lost ship looks it up and may log.
  static auto& known = *new std::unordered_map<int64_t, briefing::Fight>;
  std::vector<briefing::Fight> fights;
  for (auto* header : SessionStatsHeaders()) {
    if (const auto found = known.find(header->Id()); found != known.end()) {
      fights.push_back(found->second);
      continue;
    }
    const auto at = static_cast<std::time_t>(header->StartTime().UnixSeconds().value_or(0));
    if (at < since)
      continue;
    const auto kind = battle_stats::KindOf(static_cast<int32_t>(header->Type()), header->IsPlayerStarbase(),
                                           header->IsEnemyStarbase(), header->IsArmadaBattle(),
                                           header->IsPlayerVersusPlayer());
    briefing::Fight fight{.at = at, .station = kind == battle_stats::Kind::kStation,
                          .lost = SessionStatsLost(header, kind)};
    fights.push_back(known.emplace(header->Id(), std::move(fight)).first->second);
  }
  return fights;
}

std::vector<briefing::Event> BriefingEvents()
{
  auto* manager = SessionStatsTournaments::Class::Field<"s_instance", SessionStatsTournaments*>();
  if (!manager)
    return {};
  std::vector<briefing::Event> events;
  std::set<int64_t>            seen;
  for (const auto category : kSessionStatsCategories)
    for (auto* item : SessionStatsTournamentList(manager, category))
      if (auto event = SessionStatsEvent(item); event && seen.insert(event->id).second)
        events.push_back({.title = std::move(event->title), .rank = event->rank, .left = event->remaining,
                          .side = event->scope == session_stats::Scope::kSolo       ? briefing::Event::Side::kPlayer
                                  : event->scope == session_stats::Scope::kAlliance ? briefing::Event::Side::kAlliance
                                                                                    : briefing::Event::Side::kServer});
  return events;
}

void BridgeBattlesToday(bridge::Today& today)
{
  if (!session_stats_book_loaded)
    return;
  const auto  day   = session_stats_book.Of(SessionStatsToday());
  const auto& total = day.counts.total;
  today.battles     = total.battles;
  today.wins        = total.wins;
  today.losses      = total.losses;
  today.reputation  = session_stats::Signed(day.Reputation());
}

std::optional<medals::Facts> MedalFacts()
{
  if (!session_stats_book_loaded)
    return std::nullopt;
  std::array<int64_t, session_stats::kFactions.size()> reputation{};
  {
    std::scoped_lock lock(session_stats_mutex);
    if (!session_stats_ledger.Started())
      return std::nullopt;
    for (size_t i = 0; i < reputation.size(); ++i)
      reputation[i] = session_stats_ledger.Now(session_stats::kFactions[i].reputation);
  }
  const auto* archive = session_stats_lifetime ? &*session_stats_lifetime : nullptr;
  auto        facts   = medals::FromDays(archive, session_stats_book, SessionStatsToday());
  // Both in the order Federation, Klingons, Romulans.
  static_assert(medals::kRomulan == medals::kFederation + 2);
  for (size_t i = 0; i < reputation.size(); ++i)
    facts.values[medals::kFederation + i] = reputation[i];
  return facts;
}
