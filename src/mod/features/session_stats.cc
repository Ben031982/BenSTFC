// [ngo] session_stats: the session statistics (Sitzungsstatistik) for the current session, from what the game receives
// or keeps anyway, without asking the server for anything:
//   - battles from the battle report headers the game keeps (the newest 300), counted once each from the game's start,
//     split by enemy group from the enemy hull's internal name (mirror universe, polaron, faction hostiles,
//     augments, Borg, Swarm), players, and armadas, raids and the own station together;
//   - resources from the full resource lists the server sends again and again: the first list is the session's
//     start, so what came in and what went out are kept apart; the reputation of the three factions among them;
//   - chests from the opened chests the server sends;
//   - the running leaderboards from the TournamentManager every 2 minutes (only events the game ranks, in which the
//     player or the alliance has a place; milestone events report a meaningless place): place and points, and the
//     change since first seen this session.
// A "Sitzung" button in the own profile's title bar, left of the "Kampf-Statistik" button, opens a large panel; on
// Windows its "Für Discord kopieren" button puts the statistics on the clipboard as an image. Generic symbols stand in
// for the game's pictures, and the resource and event names come from the internal names while the game's German
// names are not found. German text.

#include "config.h"
#include "features/features.h"
#include "features/session_stats.h"

#include "game/battle.h"
#include "game/fleet.h"
#include "game/profile.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/input.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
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
constexpr size_t kSessionStatsUnmappedLog = 40;
// EventCategories: Standard and Factionweeklyevents hold the running events with places.
constexpr int64_t kSessionStatsCategories[] = {0, 28};

// --- The session ---

int64_t                       session_stats_start = 0;
SessionStatsClock::time_point session_stats_battles_checked{};
SessionStatsClock::time_point session_stats_events_checked{};
SessionStatsClock::time_point session_stats_logged{};
SessionStatsClock::time_point session_stats_first_frame{};
auto& session_stats_battles    = *new session_stats::Battles;
auto& session_stats_events     = *new std::vector<session_stats::Event>;
auto& session_stats_event_log  = *new session_stats::EventLog;
auto& session_stats_unmapped   = *new std::unordered_set<std::string>;
// The reputation of the three factions together, at the last look in each 5-minute bucket.
auto&       session_stats_reputation = *new std::map<int64_t, int64_t>;
std::string session_stats_events_logged;

// Written by the server data hook, read by the frame.
auto&   session_stats_mutex  = *new std::mutex;
auto&   session_stats_ledger = *new session_stats::Ledger;
int32_t session_stats_chests = 0;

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
};
struct SessionStatsControl {
  il2cpp::GcHandle   rect;
  SessionStatsAction action;
};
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

// --- Server data ---

void SessionStatsResources(ByteString* bytes)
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
  session_stats_ledger.Update(amounts);
  if (first)
    spdlog::info("[SessionStats] session start: {} resources in the first full list", amounts.size());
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
  if (Config::Get().ui.session_stats && service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      auto* bytes = group ? group->Group() : nullptr;
      if (!bytes)
        continue;
      if (group->Type() == EntityGroup::Kind::Resources)
        SessionStatsResources(bytes);
      else if (group->Type() == EntityGroup::Kind::OpenedChests)
        SessionStatsChests(bytes);
    }
  return original(_this, parsing_context, service_response, method);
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

void SessionStatsCountBattles()
{
  const auto headers = SessionStatsHeaders();
  SpecService* specs = nullptr;
  for (auto* header : headers) {
    const auto id = header->Id();
    if (session_stats_battles.Seen(id))
      continue;
    const auto started = header->StartTime().UnixSeconds().value_or(SessionStatsNow());
    const auto kind    = battle_stats::KindOf(static_cast<int32_t>(header->Type()), header->IsPlayerStarbase(),
                                              header->IsEnemyStarbase(), header->IsArmadaBattle(),
                                              header->IsPlayerVersusPlayer());
    std::string hull;
    if (started >= session_stats_start && kind == battle_stats::Kind::kHostile) {
      if (!specs)
        specs = header->specService();
      auto* spec = specs ? specs->GetHull(header->EnemyShipHullId()) : nullptr;
      hull       = spec ? il2cpp::ToUtf8(spec->name()) : std::string();
      if (!session_stats::HostileGroup(hull) && session_stats_unmapped.size() < kSessionStatsUnmappedLog
          && session_stats_unmapped.insert(hull).second) {
        auto* ids = spec ? spec->idRefs() : nullptr;
        spdlog::info("[SessionStats] enemy hull without a group: {} \"{}\"", hull.empty() ? "(no spec)" : hull,
                     LocalizedShipName(ids ? ids->locaId() : 0));
      }
    }
    session_stats_battles.Add(id, started, session_stats::GroupOf(kind, hull), kind, header->IsPlayerWinner(),
                              header->Get<"HasReward", bool>());
  }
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

// --- What the panel and the image show ---

// What the font can draw, so the texts fall back to plain letters where it cannot.
struct SessionStatsSymbols {
  std::string star = "★";
  std::string up   = "▲";
  std::string down = "▼";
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
  symbols.up    = has(0x25B2) ? "▲" : "+";
  symbols.down  = has(0x25BC) ? "▼" : "-";
  spdlog::info("[SessionStats] the panel's font draws {} {} {}", symbols.star, symbols.up, symbols.down);
  return symbols;
}

struct SessionStatsFaction {
  std::string_view name;
  std::string_view mark;
  int64_t          now   = 0;
  int64_t          net   = 0;
  int64_t          spent = 0;
};

struct SessionStatsShown {
  int64_t                              start   = 0;
  int64_t                              now     = 0;
  session_stats::Battles               battles;
  std::vector<session_stats::LootRow>  loot;
  int32_t                              loot_kinds = 0;
  std::array<SessionStatsFaction, 3>   factions{};
  int64_t                              reputation_net   = 0;
  int64_t                              reputation_spent = 0;
  int32_t                              chests = 0;
  std::vector<session_stats::Event>    events;
  // Battles per bar and the reputation at each bar's end, for the timeline.
  std::vector<int32_t>                 bars;
  std::vector<std::optional<int64_t>>  bar_reputation;
  int64_t                              buckets_per_bar = 1;
  bool                                 resources = false;
};

SessionStatsShown SessionStatsGather(std::string_view star)
{
  SessionStatsShown shown;
  shown.start   = session_stats_start;
  shown.now     = SessionStatsNow();
  shown.battles = session_stats_battles;
  shown.events  = session_stats_events;
  // The time since the last look at the events.
  const auto since = std::chrono::duration_cast<std::chrono::seconds>(SessionStatsClock::now()
                                                                      - session_stats_events_checked)
                         .count();
  for (auto& event : shown.events)
    event.remaining -= since;
  shown.events = session_stats::Running(std::move(shown.events));

  session_stats::Ledger ledger;
  {
    std::scoped_lock lock(session_stats_mutex);
    ledger       = session_stats_ledger;
    shown.chests = session_stats_chests;
  }
  shown.resources = ledger.Started();
  auto* specs     = SessionStatsSpecs();
  std::vector<session_stats::Moved> moved;
  for (const auto id : ledger.Moved()) {
    const auto [internal, plain] = SessionStatsResourceName(id, specs);
    auto label = internal.empty() ? session_stats::Label{std::to_string(id), "Rohstoff " + std::to_string(id)}
                                  : session_stats::LabelOf(internal, plain, star);
    if (!label.reputation)
      ++shown.loot_kinds;
    moved.push_back({std::move(label), ledger.Gained(id), ledger.Spent(id)});
  }
  shown.loot = session_stats::LootRows(moved);
  for (size_t i = 0; i < session_stats::kFactions.size(); ++i) {
    const auto& faction = session_stats::kFactions[i];
    shown.factions[i]   = {faction.name, faction.mark, ledger.Now(faction.reputation), ledger.Net(faction.reputation),
                           ledger.Spent(faction.reputation)};
    shown.reputation_net += shown.factions[i].net;
    shown.reputation_spent += shown.factions[i].spent;
  }

  const int64_t buckets = std::max<int64_t>(1, (shown.now - shown.start) / session_stats::kBucketSeconds + 1);
  shown.buckets_per_bar = session_stats::BucketsPerBar(buckets, 24);
  const auto bars       = (buckets + shown.buckets_per_bar - 1) / shown.buckets_per_bar;
  shown.bars.assign(static_cast<size_t>(bars), 0);
  shown.bar_reputation.assign(static_cast<size_t>(bars), std::nullopt);
  for (const auto& [bucket, count] : shown.battles.Buckets())
    if (bucket >= 0 && bucket / shown.buckets_per_bar < bars)
      shown.bars[static_cast<size_t>(bucket / shown.buckets_per_bar)] += count;
  for (const auto& [bucket, total] : session_stats_reputation)
    if (bucket >= 0 && bucket / shown.buckets_per_bar < bars)
      shown.bar_reputation[static_cast<size_t>(bucket / shown.buckets_per_bar)] = total;
  for (size_t i = 1; i < shown.bar_reputation.size(); ++i)
    if (!shown.bar_reputation[i])
      shown.bar_reputation[i] = shown.bar_reputation[i - 1];
  return shown;
}

// The groups the panel shows: the ones fought most first, then players and the rest when there is room; at most
// six, the sixth summing up what does not fit.
std::vector<std::pair<Group, session_stats::Tally>> SessionStatsGroups(const session_stats::Battles& battles,
                                                                       bool all)
{
  std::vector<std::pair<Group, session_stats::Tally>> groups;
  for (size_t i = 0; i < session_stats::kGroups; ++i) {
    const auto group = static_cast<Group>(i);
    if (battles[group].battles > 0)
      groups.emplace_back(group, battles[group]);
  }
  std::ranges::stable_sort(groups, [](const auto& a, const auto& b) { return a.second.battles > b.second.battles; });
  if (all)
    return groups;
  for (const auto group : {Group::kPlayer, Group::kOther})
    if (groups.size() < 6 && std::ranges::none_of(groups, [&](const auto& entry) { return entry.first == group; }))
      groups.emplace_back(group, battles[group]);
  if (groups.size() > 6) {
    session_stats::Tally rest;
    for (size_t i = 5; i < groups.size(); ++i) {
      rest.battles += groups[i].second.battles;
      rest.wins += groups[i].second.wins;
      rest.losses += groups[i].second.losses;
    }
    groups.resize(5);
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

std::string SessionStatsRankChange(int64_t change, const SessionStatsSymbols& symbols)
{
  if (change > 0)
    return symbols.up + " " + std::to_string(change);
  if (change < 0)
    return symbols.down + " " + std::to_string(-change);
  return "=";
}

// The periodic log line, for the logs the player sends.
void SessionStatsLog()
{
  const auto shown = SessionStatsGather("G");
  std::string groups;
  for (const auto& [group, tally] : SessionStatsGroups(shown.battles, true))
    groups += std::format("; {} {}", session_stats::kGroupNames[static_cast<size_t>(group)], tally.battles);
  std::string loot;
  for (size_t i = 0; i < shown.loot.size() && i < 5; ++i)
    loot += std::format("; {} {}", shown.loot[i].text, session_stats::Signed(shown.loot[i].gained));
  spdlog::info("[SessionStats] seit {} ({}): {} Kämpfe ({} verloren){}; Kisten {}; Ruf {} ({} verloren){}",
               SessionStatsClockOf(shown.start), session_stats::Duration(shown.now - shown.start),
               shown.battles.Total().battles, shown.battles.Total().losses, groups, shown.chests,
               session_stats::Signed(shown.reputation_net), session_stats::Short(shown.reputation_spent), loot);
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

// Builds in base units from the top left of `parent`; `unit` scales them to the profile canvas.
struct SessionStatsBuilder {
  unity::Transform* parent;
  il2cpp::Object*   font;
  float             unit;

  unity::RectTransform* Rect(const char* name, float x, float y, float w, float h, unity::Transform* in = nullptr)
  {
    il2cpp::GcHandle root;
    auto*            rect = unity::CreateUiObject(name, in ? in : parent, root);
    if (!rect)
      return nullptr;
    rect->Place({0, 1}, {0, 1}, {0, 1}, {w * unit, h * unit}, {x * unit, -y * unit});
    rect->gameObject()->SetActive(true);
    return rect;
  }

  unity::RectTransform* Box(float x, float y, float w, float h, unity::Color color, unity::Transform* in = nullptr)
  {
    auto* rect = Rect("NgoSessionStatsBox", x, y, w, h, in);
    if (auto* image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr) {
      image->SetColor(color);
      image->SetRaycastTarget(true);
    }
    return rect;
  }

  // A card with a thin edge and an upper-case heading.
  unity::RectTransform* Card(float x, float y, float w, float h, std::string_view heading)
  {
    Box(x - 1, y - 1, w + 2, h + 2, kSessionStatsCardEdge);
    auto* card = Box(x, y, w, h, kSessionStatsCard);
    if (card && !heading.empty())
      Text(14, 10, w - 28, 22, heading, 14, kSessionStatsHeading, SessionStatsAlign::Left, card);
    return card;
  }

  unity::TMP_Text* Text(float x, float y, float w, float h, std::string_view text, float size, unity::Color color,
                        SessionStatsAlign alignment = SessionStatsAlign::Left, unity::Transform* in = nullptr,
                        bool wrap = false)
  {
    auto* rect  = Rect("NgoSessionStatsText", x, y, w, h, in);
    auto* label = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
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

  // A generic symbol: letters on a coloured square, where the game's picture would be.
  void Symbol(float x, float y, float size, std::string_view mark, unity::Color color, unity::Transform* in)
  {
    if (auto* box = Box(x, y, size, size, color, in))
      Text(0, 0, size, size, mark, size * (mark.size() > 2 ? 0.30f : 0.38f), kSessionStatsWhite,
           SessionStatsAlign::Center, box);
  }

  unity::TMP_Text* Button(float x, float y, float w, float h, std::string_view label, unity::Color color,
                          SessionStatsAction action)
  {
    auto* rect = Box(x, y, w, h, color);
    if (!rect)
      return nullptr;
    session_stats_controls.push_back({il2cpp::GcHandle::Strong(rect), action});
    return Text(0, 0, w, h, label, 17, kSessionStatsWhite, SessionStatsAlign::Center, rect);
  }
};

void SessionStatsKpi(SessionStatsBuilder& b, int index, std::string_view label, const std::string& value,
                     unity::Color color, const std::string& sub)
{
  constexpr float y = 78;
  const float     x = SessionStatsX(index * 2);
  const float     w = SessionStatsSpan(2);
  auto*           card = b.Card(x, y, w, 122, "");
  if (!card)
    return;
  b.Box(0, 0, 4, 122, color, card);
  b.Text(18, 14, w - 32, 20, label, 14, kSessionStatsHeading, SessionStatsAlign::Left, card);
  b.Text(18, 38, w - 32, 42, value, 33, color, SessionStatsAlign::Left, card);
  b.Text(18, 86, w - 32, 24, sub, 13, kSessionStatsMuted, SessionStatsAlign::Left, card);
}

void SessionStatsTop(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  constexpr float w = kSessionStatsWidth;
  b.Box(0, 0, w, 64, kSessionStatsTop);
  b.Box(0, 63, w, 1, kSessionStatsBorder);
  b.Text(22, 12, 300, 40, "SITZUNGSSTATISTIK", 27, kSessionStatsWhite);
  b.Box(330, 27, 10, 10, kSessionStatsGreen);
  b.Text(348, 14, 420, 36,
         std::format("online seit {} · {}", SessionStatsClockOf(shown.start),
                     session_stats::Duration(shown.now - shown.start)),
         18, kSessionStatsMuted);
  b.Button(w - 22 - 48, 12, 48, 40, "X", kSessionStatsClose, SessionStatsAction::kClose);
#if _WIN32
  auto* label = b.Button(w - 22 - 48 - 12 - 280, 12, 280, 40, "Für Discord kopieren", kSessionStatsDiscord,
                         SessionStatsAction::kCopy);
  session_stats_copy_label = label ? il2cpp::GcHandle::Strong(label) : il2cpp::GcHandle();
  if (label && SessionStatsClock::now() < session_stats_copied_until)
    label->SetText("Kopiert: mit Strg+V einfügen");
#endif
}

void SessionStatsKpis(SessionStatsBuilder& b, const SessionStatsShown& shown, const SessionStatsSymbols& symbols)
{
  const auto& total = shown.battles.Total();
  SessionStatsKpi(b, 0, "KÄMPFE", battle_stats::Number(total.battles), kSessionStatsWhite,
                  SessionStatsTallyText(total));
  if (!shown.loot.empty() && shown.loot.front().gained > 0)
    SessionStatsKpi(b, 1, "BEUTE", session_stats::Short(shown.loot.front().gained), kSessionStatsWhite,
                    std::format("{} · {} Rohstoffe", shown.loot.front().text, shown.loot_kinds));
  else
    SessionStatsKpi(b, 1, "BEUTE", "-", kSessionStatsWhite,
                    shown.resources ? "noch keine Beute" : "warte auf die Rohstoffliste");
  SessionStatsKpi(b, 2, "RUFPUNKTE", session_stats::Signed(shown.reputation_net),
                  shown.reputation_net >= 0 ? kSessionStatsGreen : kSessionStatsRed,
                  shown.reputation_spent > 0
                      ? std::format("3 Fraktionen · -{} verloren", session_stats::Short(shown.reputation_spent))
                      : std::string("3 Fraktionen · kein Verlust"));
  SessionStatsKpi(b, 3, "KISTEN", battle_stats::Number(shown.chests), kSessionStatsGold,
                  std::format("aus {} Kämpfen mit Belohnung", battle_stats::Number(shown.battles.Rewarded())));
  const auto& raids   = shown.battles[battle_stats::Kind::kRaid];
  const auto& station = shown.battles[battle_stats::Kind::kStation];
  SessionStatsKpi(b, 4, "RAIDS", battle_stats::Number(raids.battles), kSessionStatsWhite,
                  station.battles == 0 ? std::string("Station nicht angegriffen")
                                       : std::format("Station {}× angegriffen", station.battles));
  const auto best = session_stats::BestRank(shown.events);
  int64_t    by   = 0;
  const auto* climber = SessionStatsClimber(shown.events, &by);
  SessionStatsKpi(b, 5, "BESTE PLÄTZE",
                  best.rank == 0  ? std::string("-")
                  : best.count > 1 ? std::format("{}× #{}", best.count, best.rank)
                                   : std::format("#{}", best.rank),
                  kSessionStatsGold,
                  climber ? std::format("{} {} {}", symbols.up, by, climber->title)
                  : shown.events.empty() ? std::string("keine Bestenliste mit Platz")
                                         : std::string("seit Beginn unverändert"));
}

void SessionStatsTimeline(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(0), y = 212, w = SessionStatsSpan(4), h = 268;
  auto*       card = b.Card(x, y, w, h, "VERLAUF DER SITZUNG");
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

void SessionStatsFoes(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(4), y = 212, w = SessionStatsSpan(5), h = 268;
  auto*       card = b.Card(x, y, w, h, "KÄMPFE NACH GEGNERGRUPPE");
  if (!card)
    return;
  const auto  groups = SessionStatsGroups(shown.battles, false);
  const float tile   = (w - 28 - 8) / 2;
  const auto  total  = std::max(1, shown.battles.Total().battles);
  for (size_t i = 0; i < groups.size(); ++i) {
    const auto& [group, tally] = groups[i];
    const float tx            = 14 + static_cast<float>(i % 2) * (tile + 8);
    const float ty            = 40 + static_cast<float>(i / 2) * 74;
    auto*       box           = b.Box(tx, ty, tile, 66, kSessionStatsTile, card);
    if (!box)
      continue;
    const bool rest = i == 5 && group == Group::kHostile && groups.size() == 6
                      && tally.battles != shown.battles[Group::kHostile].battles;
    const auto index = static_cast<size_t>(group);
    b.Symbol(8, 9, 48, rest ? "+" : session_stats::kGroupMarks[index], kSessionStatsGroupColors[index], box);
    b.Text(66, 8, tile - 150, 24, rest ? "Weitere Gruppen" : session_stats::kGroupNames[index], 16,
           kSessionStatsWhite, SessionStatsAlign::Left, box);
    b.Text(66, 32, tile - 150, 18, SessionStatsTallyText(tally), 12, kSessionStatsMuted, SessionStatsAlign::Left,
           box);
    b.Text(tile - 84, 8, 74, 36, battle_stats::Number(tally.battles), 26, kSessionStatsWhite,
           SessionStatsAlign::Right, box);
    b.Box(66, 54, tile - 76, 5, kSessionStatsBarBack, box);
    if (tally.battles > 0)
      b.Box(66, 54, (tile - 76) * static_cast<float>(tally.battles) / static_cast<float>(total), 5,
            kSessionStatsBar, box);
  }
}

void SessionStatsReputation(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(9), y = 212, w = SessionStatsSpan(3), h = 268;
  auto*       card = b.Card(x, y, w, h, "RUF BEI DEN FRAKTIONEN");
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
}

void SessionStatsLoot(SessionStatsBuilder& b, const SessionStatsShown& shown)
{
  const float x = SessionStatsX(0), y = 492, w = SessionStatsSpan(4), h = 430;
  auto*       card = b.Card(x, y, w, h, "BEUTE");
  if (!card)
    return;
  const float spent_at  = w - 14 - 80;
  const float gained_at = spent_at - 8 - 96;
  b.Text(gained_at, 12, 96, 18, "erhalten", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  b.Text(spent_at, 12, 80, 18, "ausgegeben", 12, kSessionStatsMuted, SessionStatsAlign::Right, card);
  if (shown.loot.empty()) {
    b.Text(14, 44, w - 28, 24, shown.resources ? "noch nichts bewegt" : "warte auf die erste Rohstoffliste", 14,
           kSessionStatsMuted, SessionStatsAlign::Left, card);
    return;
  }
  constexpr size_t kRows = 13;
  const bool       more  = shown.loot.size() > kRows;
  const size_t     shown_rows = more ? kRows - 1 : shown.loot.size();
  for (size_t i = 0; i < shown_rows; ++i) {
    const auto& row = shown.loot[i];
    const float ry  = 40 + static_cast<float>(i) * 28;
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
    b.Text(32, 40 + static_cast<float>(shown_rows) * 28, w - 46, 28,
           std::format("und {} weitere", shown.loot.size() - shown_rows), 13, kSessionStatsMuted,
           SessionStatsAlign::Left, card);
}

void SessionStatsEventCard(SessionStatsBuilder& b, unity::Transform* card, float x, float y, float w,
                           const session_stats::Event& event, const SessionStatsSymbols& symbols)
{
  constexpr float h   = 176;
  auto*           box = b.Box(x, y, w, h, kSessionStatsTile, card);
  if (!box)
    return;
  b.Box(0, 0, w, 32, kSessionStatsScopes[static_cast<size_t>(event.scope)], box);
  b.Text(10, 0, w - 110, 32, session_stats::Tag(event), 13, kSessionStatsWhite, SessionStatsAlign::Left, box);
  if (auto* time = b.Box(w - 96, 6, 88, 20, kSessionStatsTime, box))
    b.Text(0, 0, 88, 20, session_stats::TimeLeft(event.remaining), 12, kSessionStatsWhite, SessionStatsAlign::Center,
           time);
  b.Text(10, 36, w - 20, 44, event.title, 15, kSessionStatsWhite, SessionStatsAlign::Left, box, true);
  const auto change = session_stats_event_log.ScoreChange(event);
  if (event.rank > 0) {
    const auto rank_change = session_stats_event_log.RankChange(event);
    b.Text(10, 82, 120, 38, std::format("#{}", event.rank), 30, kSessionStatsGold, SessionStatsAlign::Left, box);
    b.Text(130, 90, w - 140, 26, SessionStatsRankChange(rank_change, symbols), 16,
           rank_change > 0   ? kSessionStatsGreen
           : rank_change < 0 ? kSessionStatsRed
                             : kSessionStatsMuted,
           SessionStatsAlign::Left, box);
    b.Text(10, 122, w - 20, 22, std::format("{} Pkt.", session_stats::Short(event.score)), 14, kSessionStatsWhite,
           SessionStatsAlign::Left, box);
  } else {
    b.Text(10, 82, w - 20, 38, std::format("{} Pkt.", session_stats::Short(event.score)), 26, kSessionStatsGold,
           SessionStatsAlign::Left, box);
    b.Text(10, 122, w - 20, 22,
           event.next_reward > event.score
               ? std::format("Meilenstein · nächste bei {}", session_stats::Short(event.next_reward))
               : std::string("Meilenstein"),
           13, kSessionStatsWhite, SessionStatsAlign::Left, box);
  }
  b.Text(10, 146, w - 20, 22,
         change != 0 ? std::format("{} seit Beginn", session_stats::Signed(change)) : std::string("+0 seit Beginn"), 12,
         change > 0 ? kSessionStatsGreen : kSessionStatsMuted, SessionStatsAlign::Left, box);
}

void SessionStatsEvents(SessionStatsBuilder& b, const SessionStatsShown& shown, const SessionStatsSymbols& symbols)
{
  const float x = SessionStatsX(4), y = 492, w = SessionStatsSpan(8), h = 430;
  const auto  heading =
      std::format("BESTENLISTEN · DEINE PLÄTZE (VERÄNDERUNG SEIT {})", SessionStatsClockOf(shown.start));
  auto*       card    = b.Card(x, y, w, h, heading);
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
  const float cw     = (w - 28 - 30) / 4;
  const bool  more   = shown.events.size() > 8;
  const auto  cards  = more ? size_t{7} : shown.events.size();
  for (size_t i = 0; i < cards; ++i)
    SessionStatsEventCard(b, card, 14 + static_cast<float>(i % 4) * (cw + 10), 42 + static_cast<float>(i / 4) * 186,
                          cw, shown.events[i], symbols);
  if (more)
    if (auto* box = b.Box(14 + 3 * (cw + 10), 42 + 186, cw, 176, kSessionStatsTile, card))
      b.Text(10, 0, cw - 20, 176, std::format("+{} weitere Events", shown.events.size() - 7), 18, kSessionStatsMuted,
             SessionStatsAlign::Center, box);
}

void CloseSessionStats()
{
  if (auto* panel = session_stats_panel.Get<unity::GameObject>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel);
  session_stats_panel      = il2cpp::GcHandle();
  session_stats_copy_label = il2cpp::GcHandle();
  session_stats_controls.clear();
  session_stats_open = false;
}

// Builds the panel anew in the middle of the profile, as large as the profile allows.
void ShowSessionStats(unity::RectTransform* space, il2cpp::Object* font)
{
  if (auto* panel = session_stats_panel.Get<unity::GameObject>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel);
  session_stats_controls.clear();
  session_stats_built = SessionStatsClock::now();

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
  builder.Box(1, 1, kSessionStatsWidth - 2, kSessionStatsHeight - 2, kSessionStatsWindow);
  const auto symbols = SessionStatsSymbolsFor(font);
  const auto shown   = SessionStatsGather(symbols.star);
  SessionStatsTop(builder, shown);
  SessionStatsKpis(builder, shown, symbols);
  SessionStatsTimeline(builder, shown);
  SessionStatsFoes(builder, shown);
  SessionStatsReputation(builder, shown);
  SessionStatsLoot(builder, shown);
  SessionStatsEvents(builder, shown, symbols);
  rect->SetAsLastSibling();
  object->SetActive(true);
  session_stats_panel = il2cpp::GcHandle::Strong(object);
  session_stats_open  = true;
}

// --- The Discord image ---

#if _WIN32
std::wstring SessionStatsWide(std::string_view text)
{
  if (text.empty())
    return {};
  const int    size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}

// Draws the statistics on a dark background, a column of battles and reputation beside a column of loot, the events
// below, and puts it on the clipboard as a bitmap (CF_DIB), which Discord pastes as an image. Nothing is saved.
bool CopySessionStatsImage()
{
  const SessionStatsSymbols symbols;
  const auto                shown  = SessionStatsGather(symbols.star);
  const auto                groups = SessionStatsGroups(shown.battles, true);
  const size_t              loot   = std::min<size_t>(shown.loot.size(), 14);

  constexpr int kWidth = 1100, kPad = 28, kRow = 27, kColumn = 520;
  const int     left_rows  = 1 + std::max<int>(1, static_cast<int>(groups.size())) + 2 + 3;
  const int     right_rows = 1 + std::max<int>(1, static_cast<int>(loot));
  const int     event_rows = 1 + std::max<int>(1, static_cast<int>(shown.events.size()));
  const int     columns_y  = kPad + 48 + 70;
  const int     events_y   = columns_y + std::max(left_rows, right_rows) * kRow + 18;
  const int     height     = events_y + event_rows * kRow + 44;

  BITMAPINFO info{};
  info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth       = kWidth;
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
    return false;
  }
  const auto font_of = [](int size, int weight) {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
  };
  HFONT text_font     = font_of(18, FW_NORMAL);
  HFONT small_font    = font_of(15, FW_NORMAL);
  HFONT section_font  = font_of(17, FW_BOLD);
  HFONT value_font    = font_of(26, FW_BOLD);
  HFONT headline_font = font_of(30, FW_BOLD);
  auto* old_bitmap    = SelectObject(dc, bitmap);
  auto* old_font      = SelectObject(dc, text_font);

  RECT   all{0, 0, kWidth, height};
  HBRUSH background = CreateSolidBrush(RGB(11, 22, 38));
  FillRect(dc, &all, background);
  DeleteObject(background);
  SetBkMode(dc, TRANSPARENT);

  constexpr COLORREF kWhite = RGB(227, 237, 245), kGrey = RGB(143, 163, 184), kHead = RGB(143, 180, 220),
                     kGreen = RGB(95, 224, 138), kRed = RGB(255, 138, 138), kGold = RGB(255, 213, 74);
  const auto draw = [&](int x, int y, std::string_view text, HFONT font, COLORREF color, bool right = false) {
    SelectObject(dc, font);
    SetTextColor(dc, color);
    const auto wide = SessionStatsWide(text);
    SIZE       extent{};
    GetTextExtentPoint32W(dc, wide.c_str(), static_cast<int>(wide.size()), &extent);
    TextOutW(dc, right ? x - extent.cx : x, y, wide.c_str(), static_cast<int>(wide.size()));
    return static_cast<int>(extent.cx);
  };

  // The headline and the numbers on top.
  draw(kPad, kPad - 4, "Sitzungsstatistik", headline_font, kWhite);
  draw(kWidth - kPad, kPad + 6,
       std::format("{} · {}–{} · {}", SessionStatsDate(shown.start), SessionStatsClockOf(shown.start),
                   SessionStatsClockOf(shown.now), session_stats::Duration(shown.now - shown.start)),
       small_font, kGrey, true);
  const auto& total = shown.battles.Total();
  const std::array<std::tuple<std::string, std::string, COLORREF>, 4> numbers{{
      {"Kämpfe", std::format("{} ({} verloren)", battle_stats::Number(total.battles), total.losses), kWhite},
      {"Rufpunkte", session_stats::Signed(shown.reputation_net), shown.reputation_net >= 0 ? kGreen : kRed},
      {"Kisten", battle_stats::Number(shown.chests), kGold},
      {"Raids", battle_stats::Number(shown.battles[battle_stats::Kind::kRaid].battles), kWhite},
  }};
  for (size_t i = 0; i < numbers.size(); ++i) {
    const int x = kPad + static_cast<int>(i) * (kWidth - 2 * kPad) / 4;
    draw(x, kPad + 48, std::get<0>(numbers[i]), small_font, kHead);
    draw(x, kPad + 68, std::get<1>(numbers[i]), value_font, std::get<2>(numbers[i]));
  }

  // Left: the enemy groups and the reputation.
  int y = columns_y;
  draw(kPad, y, "Kämpfe nach Gegnergruppe", section_font, kHead);
  y += kRow;
  if (groups.empty()) {
    draw(kPad, y, "noch keine Kämpfe", text_font, kGrey);
    y += kRow;
  }
  for (const auto& [group, tally] : groups) {
    draw(kPad, y, session_stats::kGroupNames[static_cast<size_t>(group)], text_font, kWhite);
    if (tally.losses > 0)
      draw(kPad + kColumn - 90, y + 2, std::format("{} verloren", tally.losses), small_font, kRed, true);
    draw(kPad + kColumn, y, battle_stats::Number(tally.battles), text_font, kWhite, true);
    y += kRow;
  }
  y += kRow;
  draw(kPad, y, "Ruf bei den Fraktionen", section_font, kHead);
  y += kRow;
  for (const auto& faction : shown.factions) {
    draw(kPad, y, faction.name, text_font, kWhite);
    if (faction.spent > 0)
      draw(kPad + kColumn - 130, y + 2, std::format("-{} verloren", session_stats::Short(faction.spent)), small_font,
           kRed, true);
    draw(kPad + kColumn, y, session_stats::Signed(faction.net), text_font, faction.net >= 0 ? kGreen : kRed, true);
    y += kRow;
  }

  // Right: the loot.
  const int rx = kWidth - kPad - kColumn;
  y            = columns_y;
  draw(rx, y, "Beute", section_font, kHead);
  y += kRow;
  if (loot == 0) {
    draw(rx, y, "noch nichts bewegt", text_font, kGrey);
    y += kRow;
  }
  for (size_t i = 0; i < loot; ++i) {
    const auto& row = shown.loot[i];
    draw(rx, y, row.text, text_font, kWhite);
    if (row.spent > 0)
      draw(rx + kColumn - 120, y + 2, "-" + session_stats::Short(row.spent), small_font, kRed, true);
    if (row.gained > 0)
      draw(rx + kColumn, y, session_stats::Signed(row.gained), text_font, kGreen, true);
    y += kRow;
  }

  // Below: the events.
  y = events_y;
  draw(kPad, y, std::format("Bestenlisten · Plätze (Veränderung seit {})", SessionStatsClockOf(shown.start)),
       section_font, kHead);
  y += kRow;
  if (shown.events.empty())
    draw(kPad, y, "keine laufende Bestenliste mit Platz", text_font, kGrey);
  for (const auto& event : shown.events) {
    draw(kPad, y + 2, session_stats::Tag(event), small_font, kGrey);
    draw(kPad + 150, y, event.title, text_font, kWhite);
    if (event.rank > 0) {
      const int width = draw(kPad + 560, y, std::format("#{}", event.rank), text_font, kGold);
      const auto change = session_stats_event_log.RankChange(event);
      if (change != 0)
        draw(kPad + 568 + width, y + 2, SessionStatsRankChange(change, symbols), small_font,
             change > 0 ? kGreen : kRed);
    }
    const auto gained = session_stats_event_log.ScoreChange(event);
    draw(kPad + 690, y, std::format("{} Pkt.", session_stats::Short(event.score)), text_font, kWhite);
    if (gained > 0)
      draw(kPad + 860, y + 2, session_stats::Signed(gained), small_font, kGreen);
    draw(kWidth - kPad, y + 2, "noch " + session_stats::TimeLeft(event.remaining), small_font, kGrey, true);
    y += kRow;
  }
  draw(kWidth - kPad, height - 30, "NGO Community Mod", small_font, kGrey, true);
  GdiFlush();

  // CF_DIB: the header, then the rows bottom-up, each padded to four bytes, as the DIB section holds them.
  const size_t stride = (static_cast<size_t>(kWidth) * 3 + 3) & ~static_cast<size_t>(3);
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
  for (HFONT font : {text_font, small_font, section_font, value_font, headline_font})
    DeleteObject(font);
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

// Places the button left of the battle statistics' button (or of the close button without it), as tall as the close
// button; below the battle statistics' button when the title bar has no room left.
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
    const float height = bar->close.height;
    const float gap    = height * 0.3f;
    auto*       other  = transform->FindNamed("CommunityMod_BattleStatsButton");
    auto*       other_object = other ? other->gameObject() : nullptr;
    auto*       other_rect   = other_object && other_object->activeInHierarchy()
                                   ? other->As<unity::RectTransform>()
                                   : nullptr;
    const auto  neighbour = other_rect ? other_rect->RectIn(space) : bar->close;
    const float right     = neighbour.x - gap;
    const float room      = right - (bar->title_end + gap);
    float       width     = std::min(room, height * 4.2f);
    unity::Rect place{};
    if (width >= height * 2.6f) {
      place = {right - width, bar->close.y, width, height};
      how   = std::format("left of the {} ({:.0f} wide)", other_rect ? "battle statistics' button" : "close button",
                          width);
    } else {
      width = height * 4.2f;
      place = {neighbour.x + neighbour.width - width, neighbour.y - height - gap * 0.5f, width, height};
      how   = std::format("below the {} (title bar room {:.0f})",
                          other_rect ? "battle statistics' button" : "close button", room);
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
          label->SetText("Sitzung");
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
        if (control.action == SessionStatsAction::kClose)
          CloseSessionStats();
        else
          SessionStatsCopy();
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
    if (SessionStatsClock::now() - session_stats_built >= kSessionStatsRebuild)
      ShowSessionStats(space, text->font());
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
  }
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
  }
  if (now - session_stats_logged >= kSessionStatsLogPeriod) {
    session_stats_logged = now;
    SessionStatsLog();
  }
}

void ResetSessionStats()
{
  // The session's numbers stay; the game's objects are gone.
  session_stats_button     = il2cpp::GcHandle();
  session_stats_panel      = il2cpp::GcHandle();
  session_stats_view       = il2cpp::GcHandle();
  session_stats_copy_label = il2cpp::GcHandle();
  session_stats_controls.clear();
  session_stats_open = false;
}

bool InstallSessionStats()
{
  unity::Track<PlayerProfileViewController>("AboutToShow", "AboutToHide");
  il2cpp::HookSet hooks("SessionStats");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               SessionStats_ProcessResultInternal_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kSessionStats{"SessionStats", nullptr, InstallSessionStats, SessionStatsFrame, ResetSessionStats};
