// Temporary read test for a session statistics panel (Sitzungsstatistik). Log only, nothing is sent to the server: it
// reads what the game receives or keeps anyway. Logged with the prefix [SessionProbe]:
//   - which kinds of server data arrive during play: each kind the first time, with its size, and every 10 minutes
//     how many of each arrived since;
//   - the resources: the server sends the full list again and again, so the first list is the session's start and
//     each later one is compared with the one before: what changed, with the resource's name and German name from
//     the game's specs; every 10 minutes the session's sums per resource, gained and spent apart;
//   - opened chests: per chest each item with its type, resource, count and amount;
//   - battle reports the player opens: type, who won, the resources dropped and transferred, the chests gained, and
//     each ship's hull spec;
//   - new battles in the game's list of battle report headers, which needs no report opened: kind, who won, the
//     enemy ship with name and hull type, and whether there was a reward; at start how many by enemy hull type;
//   - the events, every 2 minutes from the TournamentManager, when something changed apart from times: category,
//     name, the player's rank and points, solo or alliance, metadata, and the event's timers with their due times;
// Round 7 (05.12.), to find what shows the event pictures outside the event cards (the faction events' tab), read
// only from what the game shows: every 5 s, each image downloader with a downloaded picture, the objects above it with
// the mod-relevant components and the ids in their context fields; each distinct chain once, at most 40. No
// localisation lookups, no pictures requested.
// Round 8 (05.12.), to find which fleet delivered a cargo: for the first 40 answers with a fleets part (kind 250) and
// a resources list (and the first 10 without), that part field by field as the wire carries it (its message is not
// declared), the answer's deployed fleets (249) with their state, ships and battle start, and the ships part's (251)
// ship ids; every 10 s, when changed, the fleet slots with fleet id, hull id and state, to tell the fleet ids apart.
// The specs come from the SpecService that the battle headers hold. The event lookups start 90 s after the game
// does, when the TournamentManager no longer throws. Remove before Release 2.

#include "features/features.h"
#include "game/battle.h"
#include "game/fleet.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <stfc.sync.pb.h>
#include <unity/core.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
namespace session_pb = Digit::PrimeServer::Models;

struct SessionProbeTournaments : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Tournaments", "TournamentManager">;
};

using SessionProbeClock = std::chrono::steady_clock;

constexpr auto kSessionProbeEventDelay  = std::chrono::seconds(90);
constexpr auto kSessionProbeEventPeriod = std::chrono::minutes(2);
constexpr auto kSessionProbeCountPeriod = std::chrono::minutes(10);
constexpr int  kSessionProbeRealtimeLog = 30;
constexpr auto kSessionProbeBattlePeriod = std::chrono::seconds(30);
constexpr size_t kSessionProbeChangeLog  = 40;
constexpr size_t kSessionProbeSumLog     = 80;
// EventCategories values, as the daily read test logged them on 05.12.
constexpr std::pair<int64_t, const char*> kSessionProbeCategories[] = {
    {0, "Standard"},          {3, "Leaderboard"},          {4, "Stat"},
    {18, "AllianceGame"},     {20, "MetaEventCategory"},   {22, "Invasion"},
    {28, "Factionweeklyevents"},
};

SessionProbeClock::time_point session_probe_start{};
SessionProbeClock::time_point session_probe_events{};
SessionProbeClock::time_point session_probe_counted{};
auto& session_probe_kinds_seen = *new std::set<int32_t>;
auto& session_probe_kinds      = *new std::map<int32_t, int32_t>;
auto& session_probe_amounts    = *new std::unordered_map<int64_t, int64_t>;
auto& session_probe_names      = *new std::unordered_map<int64_t, std::string>;
auto& session_probe_events_logged = *new std::map<std::string, std::string>;
auto& session_probe_classes       = *new std::set<Il2CppClass*>;
auto& session_probe_getters       = *new std::map<Il2CppClass*, std::vector<const MethodInfo*>>;
int   session_probe_realtime      = 0;
auto& session_probe_hulls         = *new std::set<int64_t>;
// The session's start amounts, and what came in and went out per resource since.
auto& session_probe_start_amounts = *new std::unordered_map<int64_t, int64_t>;
auto& session_probe_gained        = *new std::unordered_map<int64_t, int64_t>;
auto& session_probe_spent         = *new std::unordered_map<int64_t, int64_t>;
int   session_probe_lists         = 0;
// Battle report headers already seen; the first look only primes it.
auto&                         session_probe_battles = *new std::set<int64_t>;
bool                          session_probe_battles_primed = false;
SessionProbeClock::time_point session_probe_battles_checked{};
SpecService*                  session_probe_spec_service = nullptr;

// --- Specs and names ---

// The battle report headers the game keeps, newest first; empty before the game has them.
std::vector<BattleResultHeader*> SessionProbeHeaders()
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

// The game's SpecService, taken from a battle header once there is one.
SpecService* SessionProbeSpecService()
{
  if (session_probe_spec_service)
    return session_probe_spec_service;
  for (auto* header : SessionProbeHeaders())
    if (auto* service = header->specService()) {
      session_probe_spec_service = service;
      spdlog::info("[SessionProbe] SpecService found through the battle headers");
      break;
    }
  return session_probe_spec_service;
}

// "Resource_FactionPoint_Federation (Federation), grade 0" from the spec, or "?" while there is no spec yet. Only
// found names are kept, so a resource seen before the SpecService gets its name later.
std::string SessionProbeName(int64_t id)
{
  if (auto found = session_probe_names.find(id); found != session_probe_names.end())
    return found->second;
  auto* service = SessionProbeSpecService();
  auto* spec    = service ? service->Call<"GetResourceSpec", il2cpp::Object*>(id) : nullptr;
  if (!spec)
    return "?";
  const auto resource = il2cpp::ToUtf8(spec->Field<"resourceId_", Il2CppString*>());
  const auto plain    = il2cpp::ToUtf8(spec->Field<"name_", Il2CppString*>());
  return session_probe_names[id] = resource + (plain.empty() ? "" : " (" + plain + ")") + ", grade "
                                   + std::to_string(spec->Field<"grade_", int32_t>());
}

constexpr const char* kSessionProbeHullTypes[] = {"Destroyer (Abfangjaeger)", "Survey", "Explorer", "Battleship",
                                                  "Defense", "ArmadaTarget"};

// "Hull_L30_Destroyer_Klingon_LIVE \"Name\", type Destroyer" for a hull id, or why there is none.
std::string SessionProbeHull(int64_t hull_id, int32_t* type_out = nullptr)
{
  auto* service = SessionProbeSpecService();
  auto* hull    = service && hull_id > 0 ? service->GetHull(hull_id) : nullptr;
  if (!hull)
    return service ? "no hull spec" : "no SpecService yet";
  const auto type = static_cast<int32_t>(hull->Type());
  if (type_out)
    *type_out = type;
  const auto* type_name = type >= 0 && type < 6 ? kSessionProbeHullTypes[type] : "other";
  auto*       ids       = hull->idRefs();
  return il2cpp::ToUtf8(hull->name()) + " \"" + LocalizedShipName(ids ? ids->locaId() : 0) + "\", type " + type_name
         + " (" + std::to_string(type) + ")";
}

// Defined with the events below.
std::string     SessionProbeProperties(il2cpp::Object* object, std::string* changing = nullptr);
il2cpp::Object* SessionProbeObject(il2cpp::Object* object, std::string_view name);

// --- Server data ---

template <typename Message> std::optional<Message> SessionProbeParse(ByteString* bytes)
{
  const auto span = bytes->Span();
  Message    message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return std::nullopt;
  return message;
}

// The first full list is the session's start; each later one is compared with the one before.
void SessionProbeResources(ByteString* bytes)
{
  const auto message = SessionProbeParse<session_pb::ResourcesResponse>(bytes);
  if (!message)
    return;
  ++session_probe_lists;
  const bool                                first = session_probe_start_amounts.empty();
  std::vector<std::pair<int64_t, int64_t>> changes;
  for (const auto& resource : message->resources()) {
    const auto id     = resource.id();
    const auto amount = resource.currentamount();
    if (first) {
      session_probe_start_amounts[id] = amount;
      session_probe_amounts[id]       = amount;
      continue;
    }
    const auto known = session_probe_amounts.find(id);
    const auto last  = known != session_probe_amounts.end() ? known->second : 0;
    if (known == session_probe_amounts.end())
      session_probe_start_amounts[id] = 0;
    session_probe_amounts[id] = amount;
    if (amount == last)
      continue;
    changes.emplace_back(id, amount - last);
    (amount > last ? session_probe_gained[id] : session_probe_spent[id]) += amount - last;
  }
  if (first) {
    spdlog::info("[SessionProbe] session start: {} resources in the first full list", message->resources_size());
    return;
  }
  if (changes.empty())
    return;
  std::string text;
  for (size_t index = 0; index < changes.size() && index < kSessionProbeChangeLog; ++index) {
    const auto [id, change] = changes[index];
    text += "\n  " + std::to_string(id) + " " + SessionProbeName(id) + ": " + (change > 0 ? "+" : "")
            + std::to_string(change) + ", now " + std::to_string(session_probe_amounts[id]);
  }
  spdlog::info("[SessionProbe] full list {}: {} resources changed{}", session_probe_lists, changes.size(), text);
}

// The session's sums per resource, the largest movements first.
void SessionProbeSums()
{
  std::vector<int64_t> ids;
  for (const auto& [id, amount] : session_probe_gained)
    ids.push_back(id);
  for (const auto& [id, amount] : session_probe_spent)
    if (!session_probe_gained.contains(id))
      ids.push_back(id);
  auto moved = [](int64_t id) {
    const auto gained = session_probe_gained.contains(id) ? session_probe_gained[id] : 0;
    const auto spent  = session_probe_spent.contains(id) ? session_probe_spent[id] : 0;
    return gained - spent;
  };
  std::ranges::sort(ids, [&](int64_t a, int64_t b) { return moved(a) > moved(b); });
  std::string text;
  for (size_t index = 0; index < ids.size() && index < kSessionProbeSumLog; ++index) {
    const auto id = ids[index];
    text += "\n  " + std::to_string(id) + " " + SessionProbeName(id) + ": gained "
            + std::to_string(session_probe_gained[id]) + ", spent " + std::to_string(-session_probe_spent[id])
            + ", net " + std::to_string(session_probe_amounts[id] - session_probe_start_amounts[id]);
  }
  spdlog::info("[SessionProbe] session sums ({} resources moved, {} full lists):{}", ids.size(), session_probe_lists,
               text.empty() ? std::string(" none") : text);
}

void SessionProbeResourcesDelta(ByteString* bytes)
{
  const auto message = SessionProbeParse<session_pb::ResourcesDeltaResponse>(bytes);
  if (!message)
    return;
  for (const auto& resource : message->resources()) {
    const auto found  = session_probe_amounts.find(resource.id());
    const auto change = found != session_probe_amounts.end() ? std::to_string(resource.amount() - found->second)
                                                             : std::string("unknown");
    session_probe_amounts[resource.id()] = resource.amount();
    spdlog::info("[SessionProbe] resource {} {}: amount {}, change {}", resource.id(), SessionProbeName(resource.id()),
                 resource.amount(), change);
  }
}

std::string SessionProbeItem(const session_pb::InventoryItem& item)
{
  std::string text = "type " + std::to_string(item.type()) + ", count " + std::to_string(item.count()) + ", quantity "
                     + std::to_string(item.quantity());
  if (item.has_commonparams()) {
    const auto ref = item.commonparams().refid();
    text += ", ref " + std::to_string(ref) + ", id " + std::to_string(item.commonparams().id());
    if (item.type() == session_pb::INVENTORYITEMTYPE_INVENTORYRESOURCE)
      text += " " + SessionProbeName(ref);
  }
  if (item.has_resourceparams())
    text += ", amount " + std::to_string(item.resourceparams().amount());
  if (item.has_chestparams())
    text += ", chest with " + std::to_string(item.chestparams().chestitems_size()) + " items, rarity "
            + std::to_string(item.chestparams().rarity()) + ", source "
            + std::to_string(item.chestparams().chestsource());
  return text;
}

void SessionProbeChests(ByteString* bytes)
{
  const auto message = SessionProbeParse<session_pb::OpenedChestsResponse>(bytes);
  if (!message) {
    spdlog::info("[SessionProbe] opened chests: could not read");
    return;
  }
  for (const auto& [chest, items] : message->openedchests()) {
    std::string text;
    for (const auto& item : items.items())
      text += "\n  " + SessionProbeItem(item);
    spdlog::info("[SessionProbe] opened chest {}: {} items{}", chest, items.items_size(), text);
  }
}

std::string SessionProbeResourceMap(const google::protobuf::Map<int64_t, int64_t>& resources)
{
  std::string text;
  for (const auto& [id, amount] : resources)
    text += "\n    " + std::to_string(id) + " " + SessionProbeName(id) + ": " + std::to_string(amount);
  return text.empty() ? " none" : text;
}

// The hull spec of each ship on one side of a report, once per hull, and the art reference the report carries.
void SessionProbeHulls(const session_pb::JournalFleetData& fleet, const char* side)
{
  if (fleet.has_refids())
    spdlog::info("[SessionProbe]   {} art reference: file \"{}\", art id {}, loca id {}", side,
                 fleet.refids().artfilereference(), fleet.refids().artid(), fleet.refids().locaid());
  for (const auto hull_id : fleet.hullids())
    if (session_probe_hulls.insert(hull_id).second)
      spdlog::info("[SessionProbe]   {} hull {}: {}", side, hull_id, SessionProbeHull(hull_id));
}

void SessionProbeJournal(ByteString* bytes)
{
  const auto message = SessionProbeParse<session_pb::JournalResponse>(bytes);
  if (!message)
    return;
  std::string chests;
  if (message->has_chestdrop())
    for (const auto& item : message->chestdrop().chestsgained())
      chests += "\n    " + SessionProbeItem(item);
  spdlog::info("[SessionProbe] battle report {}: type {}, initiator wins {}, dropped:{}\n  transferred:{}\n  chests "
               "gained:{}",
               message->id(), message->battletype(), message->initiatorwins() ? "yes" : "no",
               SessionProbeResourceMap(message->resourcesdropped()),
               SessionProbeResourceMap(message->resourcestransferred()), chests.empty() ? " none" : chests);
  spdlog::info("[SessionProbe]   data types: initiator {}, target {}", message->initiatorfleetdata().battledatatype(),
               message->targetfleetdata().battledatatype());
  if (message->has_initiatorfleetdata())
    SessionProbeHulls(message->initiatorfleetdata(), "initiator");
  if (message->has_targetfleetdata())
    SessionProbeHulls(message->targetfleetdata(), "target");
}

void SessionProbeGroup(EntityGroup* entity_group)
{
  auto* bytes = entity_group ? entity_group->Group() : nullptr;
  if (!bytes)
    return;
  const auto kind   = entity_group->Type();
  const auto number = static_cast<int32_t>(kind);
  ++session_probe_kinds[number];
  if (session_probe_kinds_seen.insert(number).second)
    spdlog::info("[SessionProbe] first server data of kind {} ({} bytes)", number, bytes->Span().size());
  switch (kind) {
  case EntityGroup::Kind::ResourcesDelta:
    SessionProbeResourcesDelta(bytes);
    break;
  case EntityGroup::Kind::OpenedChests:
    SessionProbeChests(bytes);
    break;
  case EntityGroup::Kind::BattleReport:
    SessionProbeJournal(bytes);
    break;
  case EntityGroup::Kind::Resources:
    SessionProbeResources(bytes);
    break;
  default:
    break;
  }
}

// --- Round 8: which fleet delivered a cargo ---

constexpr int     kSessionProbeFleetAnswers = 40;
constexpr int     kSessionProbeFleetOthers  = 10;
constexpr size_t  kSessionProbeWireText     = 6000;
constexpr int     kSessionProbeWireDepth    = 6;
constexpr auto    kSessionProbeSlotPeriod   = std::chrono::seconds(10);
constexpr int32_t kSessionProbeSlots        = 10;

// Answers with a fleets part logged so far: with a resources list, and without.
int                           session_probe_fleet_answers = 0;
int                           session_probe_fleet_others  = 0;
SessionProbeClock::time_point session_probe_slots_checked{};
auto&                         session_probe_slots_logged = *new std::string;

// One varint at `at`; false when the bytes end first or it runs past 10 bytes.
bool SessionProbeVarint(std::span<const uint8_t> bytes, size_t& at, uint64_t& value)
{
  value = 0;
  for (int shift = 0; shift < 64; shift += 7) {
    if (at >= bytes.size())
      return false;
    const auto byte = bytes[at++];
    value |= static_cast<uint64_t>(byte & 0x7f) << shift;
    if (!(byte & 0x80))
      return true;
  }
  return false;
}

// The bytes as protobuf fields, "number:value" each; a nested message in braces, packed varints in brackets, text in
// quotes. False when they are not a whole message.
bool SessionProbeWire(std::span<const uint8_t> bytes, int depth, std::string& text)
{
  size_t at = 0;
  while (at < bytes.size()) {
    uint64_t key = 0;
    if (!SessionProbeVarint(bytes, at, key) || key >> 3 == 0)
      return false;
    if (text.size() > kSessionProbeWireText)
      return true;
    text += std::format(" {}:", key >> 3);
    uint64_t value = 0;
    switch (key & 7) {
    case 0:
      if (!SessionProbeVarint(bytes, at, value))
        return false;
      text += std::to_string(static_cast<int64_t>(value));
      break;
    case 1:
      if (at + 8 > bytes.size())
        return false;
      std::memcpy(&value, bytes.data() + at, 8);
      at += 8;
      text += std::format("f64 {}", value);
      break;
    case 5: {
      if (at + 4 > bytes.size())
        return false;
      float number = 0;
      std::memcpy(&number, bytes.data() + at, 4);
      at += 4;
      text += std::format("f32 {}", number);
      break;
    }
    case 2: {
      if (!SessionProbeVarint(bytes, at, value) || value > bytes.size() - at)
        return false;
      const auto  inner = bytes.subspan(at, static_cast<size_t>(value));
      at += static_cast<size_t>(value);
      std::string nested;
      if (!inner.empty() && depth < kSessionProbeWireDepth && SessionProbeWire(inner, depth + 1, nested)) {
        text += "{" + nested + " }";
        break;
      }
      size_t                packed_at = 0;
      std::vector<uint64_t> packed;
      uint64_t              number = 0;
      while (packed_at < inner.size() && SessionProbeVarint(inner, packed_at, number))
        packed.push_back(number);
      if (!inner.empty() && packed_at == inner.size()) {
        text += "[";
        for (size_t i = 0; i < packed.size(); ++i)
          text += std::format("{}{}", i ? " " : "", static_cast<int64_t>(packed[i]));
        text += "]";
      } else if (std::ranges::all_of(inner, [](uint8_t c) { return c >= 0x20 && c < 0x7f; }))
        text += "\"" + std::string(inner.begin(), inner.end()) + "\"";
      else
        text += std::format("<{} bytes>", inner.size());
      break;
    }
    default:
      return false;
    }
  }
  return true;
}

// The deployed fleets part, one line per fleet: key, fleet id, state, active, ships, battle start, last update.
std::string SessionProbeDeployed(ByteString* bytes)
{
  const auto                           span = bytes->Span();
  session_pb::MyDeployedFleetsResponse message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return " unreadable";
  std::string text;
  for (const auto& [id, fleet] : message.fleets()) {
    std::string ships;
    for (const auto ship : fleet.shipids())
      ships += std::format("{}{}", ships.empty() ? "" : " ", ship);
    text += std::format("\n  fleet {} (fleet id {}): state {}, active {}, type {}, ships [{}], battle start {}, "
                        "won {}, last update {}",
                        id, fleet.fleetid(), static_cast<int32_t>(fleet.state()), fleet.isactive() ? "yes" : "no",
                        static_cast<int32_t>(fleet.fleettype()), ships, fleet.battlestarttime().seconds(),
                        fleet.battlewon() ? "yes" : "no", fleet.lastupdatetime().seconds());
  }
  return text.empty() ? " none" : text;
}

// The ships part's ship ids, with level and level progress.
std::string SessionProbeShips(ByteString* bytes)
{
  const auto                      span = bytes->Span();
  session_pb::PlayerShipsResponse message;
  if (!message.ParseFromArray(span.data(), static_cast<int>(span.size())))
    return " unreadable";
  std::string text;
  for (const auto& [id, ship] : message.ships())
    text += std::format(" {} (hull {}, level {}, {:.3f})", id, ship.hullid(), ship.level(), ship.levelpercentage());
  return text.empty() ? " none" : text;
}

// An answer with a fleets part: that part as wire fields, with the deployed fleets and ships beside it.
void SessionProbeFleetAnswer(ServiceResponse* service_response)
{
  EntityGroup *fleets = nullptr, *deployed = nullptr, *ships = nullptr;
  bool         resources = false;
  std::string  groups;
  for (auto* group : il2cpp::Items(service_response->EntityGroups()))
    if (group) {
      const auto kind = group->Type();
      fleets          = kind == EntityGroup::Kind::Fleets ? group : fleets;
      deployed        = kind == EntityGroup::Kind::MyDeployedFleets ? group : deployed;
      ships           = kind == EntityGroup::Kind::Ships ? group : ships;
      resources |= kind == EntityGroup::Kind::Resources;
      groups += std::format("{}{}", groups.empty() ? "" : " ", static_cast<int32_t>(kind));
    }
  auto* fleet_bytes = fleets ? fleets->Group() : nullptr;
  auto& logged      = resources ? session_probe_fleet_answers : session_probe_fleet_others;
  if (!fleet_bytes || logged >= (resources ? kSessionProbeFleetAnswers : kSessionProbeFleetOthers))
    return;
  ++logged;
  const auto  span = fleet_bytes->Span();
  std::string wire;
  const bool  whole = SessionProbeWire(span, 0, wire);
  auto*       deployed_bytes = deployed ? deployed->Group() : nullptr;
  auto*       ship_bytes     = ships ? ships->Group() : nullptr;
  spdlog::info("[SessionProbe] round 8: answer {} {} resources (parts {}); fleets part {} bytes{}:{}{}\n deployed "
               "fleets:{}\n ships:{}",
               logged, resources ? "with" : "without", groups, span.size(), whole ? "" : " (not a whole message)", wire,
               wire.size() > kSessionProbeWireText ? " ..." : "",
               deployed_bytes ? SessionProbeDeployed(deployed_bytes) : std::string(" not in the answer"),
               ship_bytes ? SessionProbeShips(ship_bytes) : std::string(" not in the answer"));
}

// Every 10 s, when changed: the fleet slots with fleet id, hull id and state.
void SessionProbeSlots()
{
  auto* manager = FleetsManager::Instance();
  if (!manager || !manager->HasFleetService())
    return;
  std::string text;
  for (int32_t index = 0; index < kSessionProbeSlots; ++index) {
    auto* fleet = manager->GetFleetPlayerData(index);
    if (fleet && fleet->HasShip())
      text += std::format(" slot {}: fleet {}, hull {}, state {};", index, fleet->Id(), fleet->HullId(),
                          static_cast<int32_t>(fleet->CurrentState()));
  }
  if (text.empty() || text == session_probe_slots_logged)
    return;
  session_probe_slots_logged = text;
  spdlog::info("[SessionProbe] round 8: fleet slots:{}", text);
}

void SessionProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                             ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>()) {
    for (auto* group : il2cpp::Items(service_response->EntityGroups()))
      SessionProbeGroup(group);
    SessionProbeFleetAnswer(service_response);
  }
  return original(_this, parsing_context, service_response, method);
}

void* SessionProbe_ResourcesChange_Hook(auto original, void* _this, CentrifugoInfo centrifugo_info,
                                        RealtimeDataPayload* payload, void* final_payload)
{
  ++session_probe_realtime;
  if (session_probe_realtime <= kSessionProbeRealtimeLog && payload) {
    auto text = il2cpp::ToUtf8(payload->Data());
    if (text.size() > 800)
      text = text.substr(0, 800) + "...";
    spdlog::info("[SessionProbe] realtime resources {} (type {}): {}", session_probe_realtime,
                 il2cpp::ToUtf8(payload->DataType()), text);
  }
  return original(_this, centrifugo_info, payload, final_payload);
}

// --- Events ---

// The instance getters (get_X without parameters) of the class and its parents, nearest first. Cached per class.
const std::vector<const MethodInfo*>& SessionProbeGetters(Il2CppClass* klass)
{
  if (auto found = session_probe_getters.find(klass); found != session_probe_getters.end())
    return found->second;
  std::vector<const MethodInfo*> getters;
  std::set<std::string>          seen;
  for (auto* base = klass; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(base, &iter)) {
      if (method->parameters_count != 0 || (method->flags & (METHOD_ATTRIBUTE_STATIC | METHOD_ATTRIBUTE_ABSTRACT))
          || !method->methodPointer || std::strncmp(method->name, "get_", 4) != 0)
        continue;
      if (seen.insert(method->name).second)
        getters.push_back(method);
    }
  }
  return session_probe_getters[klass] = std::move(getters);
}

// A property's value as text when it is a number, flag, enum or string; empty for any other type.
std::string SessionProbeValue(il2cpp::Object* object, const MethodInfo* getter)
{
  const auto* type = getter->return_type;
  if (!type || type->byref)
    return {};
  auto*      klass  = il2cpp_class_from_type(type);
  const auto kind   = type->type;
  const bool text   = kind == IL2CPP_TYPE_STRING;
  const bool flag   = kind == IL2CPP_TYPE_BOOLEAN;
  const bool number = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_R8)
                      || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
  const std::string_view struct_name =
      kind == IL2CPP_TYPE_VALUETYPE && klass ? il2cpp_class_get_name(klass) : std::string_view();
  const bool date = struct_name == "DateTime";
  const bool span = struct_name == "TimeSpan";
  if (!text && !flag && !number && !date && !span)
    return {};
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  if (!result)
    return "null";
  if (date || span) {
    int64_t raw = 0;
    std::memcpy(&raw, il2cpp_object_unbox(result), sizeof(raw));
    if (span)
      return std::to_string(raw / 10000000) + " s";
    const auto unix = unity::DateTime{static_cast<uint64_t>(raw)}.UnixSeconds();
    if (!unix)
      return "unset";
    return "unix " + std::to_string(*unix) + " (in " + std::to_string((*unix - std::time(nullptr)) / 60) + " min)";
  }
  if (text)
    return "\"" + il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(result)) + "\"";
  void* data = il2cpp_object_unbox(result);
  if (flag)
    return *static_cast<bool*>(data) ? "yes" : "no";
  if (kind == IL2CPP_TYPE_R4)
    return std::to_string(*static_cast<float*>(data));
  if (kind == IL2CPP_TYPE_R8)
    return std::to_string(*static_cast<double*>(data));
  uint32_t   alignment = 0;
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return "?";
  int64_t value = 0;
  std::memcpy(&value, data, static_cast<size_t>(size));
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return std::to_string(value);
}

// "Name value, ..." for every simple property; `changing` collects the ones that are no time value.
std::string SessionProbeProperties(il2cpp::Object* object, std::string* changing)
{
  if (!object)
    return "null";
  std::string line = il2cpp::ClassName(object->klass);
  for (const auto* getter : SessionProbeGetters(object->klass)) {
    const auto value = SessionProbeValue(object, getter);
    if (value.empty())
      continue;
    const std::string name = getter->name + 4;
    line += ", " + name + " " + value;
    bool time = false;
    for (const char* part : {"Time", "Remaining", "Second", "Left", "Expir", "Duration", "Tick", "Date"})
      time = time || name.find(part) != std::string::npos;
    if (changing && !time)
      *changing += name + "=" + value + ";";
  }
  return line;
}

// The reference property `name` of `object` (get_<name>), or null.
il2cpp::Object* SessionProbeObject(il2cpp::Object* object, std::string_view name)
{
  for (const auto* getter : SessionProbeGetters(object->klass)) {
    if (name != getter->name + 4)
      continue;
    const auto* type = getter->return_type;
    if (!type || type->byref
        || (type->type != IL2CPP_TYPE_CLASS && type->type != IL2CPP_TYPE_OBJECT
            && type->type != IL2CPP_TYPE_GENERICINST))
      return nullptr;
    return static_cast<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(getter, object, nullptr));
  }
  return nullptr;
}

std::vector<il2cpp::Object*> SessionProbeItems(il2cpp::Object* collection)
{
  std::vector<il2cpp::Object*> items;
  if (!collection)
    return items;
  if (collection->klass->rank > 0) {
    for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::Array<il2cpp::Object*>*>(collection)))
      if (item)
        items.push_back(item);
  } else {
    for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::List<il2cpp::Object*>*>(collection)))
      if (item)
        items.push_back(item);
  }
  return items;
}

// TryGetTournaments(EventCategories[] { category }, out List<ITournament>).
std::vector<il2cpp::Object*> SessionProbeTournamentList(SessionProbeTournaments* manager, int64_t category)
{
  static const il2cpp::Method method = SessionProbeTournaments::Class::Method("TryGetTournaments", 2);
  const auto*                 info   = method.Info();
  if (!info || info->parameters_count != 2)
    return {};
  auto*      array_class = il2cpp_class_from_type(info->parameters[0]);
  auto*      element     = array_class ? array_class->element_class : nullptr;
  uint32_t   alignment   = 0;
  const auto size        = element ? il2cpp_class_value_size(element, &alignment) : 0;
  auto*      array       = element ? il2cpp::Array<uint8_t>::New(element, 1) : nullptr;
  if (!array || size <= 0 || size > 8)
    return {};
  std::memcpy(array->data(), &category, static_cast<size_t>(size));
  il2cpp::Object* list   = nullptr;
  void*           args[] = {array, &list};
  auto*           result = il2cpp::detail::InvokeBoxed(info, manager, args);
  if (!result || !*static_cast<bool*>(il2cpp_object_unbox(result)))
    return {};
  return SessionProbeItems(list);
}

// Logs a class's properties once, for the shape of the participant and metadata objects.
void SessionProbeDescribe(il2cpp::Object* object, std::string_view what)
{
  if (!object || !session_probe_classes.insert(object->klass).second)
    return;
  spdlog::info("[SessionProbe] {} looks like: {}", what, SessionProbeProperties(object));
}

void SessionProbeEvents()
{
  auto* manager = SessionProbeTournaments::Class::Field<"s_instance", SessionProbeTournaments*>();
  if (!manager)
    return;
  for (const auto& [category, label] : kSessionProbeCategories) {
    const auto items = SessionProbeTournamentList(manager, category);
    for (size_t index = 0; index < items.size(); ++index) {
      auto*       item = items[index];
      std::string state;
      const auto  line   = SessionProbeProperties(item, &state);
      auto*       player = SessionProbeObject(item, "LocalPlayer");
      auto*       meta   = SessionProbeObject(item, "MetaData");
      SessionProbeDescribe(player, "local participant");
      SessionProbeDescribe(meta, "event metadata");
      std::string player_state;
      const auto  player_line = SessionProbeProperties(player, &player_state);
      const auto  key         = std::string(label) + " " + std::to_string(index);
      if (session_probe_events_logged[key] == state + player_state)
        continue;
      session_probe_events_logged[key] = state + player_state;
      spdlog::info("[SessionProbe] event {}: {}\n  local participant: {}\n  metadata: {}\n  timer: {}\n  expiry "
                   "timer: {}",
                   key, line, player_line, SessionProbeProperties(meta),
                   SessionProbeProperties(SessionProbeObject(item, "Timer")),
                   SessionProbeProperties(SessionProbeObject(item, "ExpiryTimer")));
    }
  }
}

// --- Battles ---

// New battles in the game's list of battle report headers; the first look only counts the ones there by enemy type.
void SessionProbeBattles()
{
  const auto headers = SessionProbeHeaders();
  if (headers.empty())
    return;
  if (!session_probe_battles_primed) {
    session_probe_battles_primed = true;
    std::map<int32_t, int32_t> types;
    for (auto* header : headers) {
      session_probe_battles.insert(header->Id());
      int32_t type = -1;
      SessionProbeHull(header->EnemyShipHullId(), &type);
      ++types[type];
    }
    std::string text;
    for (const auto& [type, count] : types)
      text += " " + std::string(type >= 0 && type < 6 ? kSessionProbeHullTypes[type] : "unknown") + ": "
              + std::to_string(count) + ";";
    spdlog::info("[SessionProbe] {} battles in the game's list, by enemy hull type:{}", headers.size(), text);
    return;
  }
  for (auto* header : headers) {
    if (!session_probe_battles.insert(header->Id()).second)
      continue;
    spdlog::info("[SessionProbe] new battle {}: type {}, {}, pvp {}, armada {}, enemy station {}, own station {}, "
                 "reward {}, chest {}\n  enemy hull {}: {}",
                 header->Id(), static_cast<int32_t>(header->Type()), header->IsPlayerWinner() ? "won" : "lost",
                 header->IsPlayerVersusPlayer() ? "yes" : "no", header->IsArmadaBattle() ? "yes" : "no",
                 header->IsEnemyStarbase() ? "yes" : "no", header->IsPlayerStarbase() ? "yes" : "no",
                 header->Get<"HasReward", bool>() ? "yes" : "no", header->Get<"UserChestId", int64_t>(),
                 header->EnemyShipHullId(), SessionProbeHull(header->EnemyShipHullId()));
  }
}

// --- Round 7: what shows the event pictures ---

// The value of the property `name` (get_<name>) as text, from the object's own class; empty when there is none.
std::string SessionProbeGetterText(il2cpp::Object* object, std::string_view name)
{
  if (!object)
    return {};
  for (const auto* getter : SessionProbeGetters(object->klass))
    if (name == getter->name + 4)
      return SessionProbeValue(object, getter);
  return {};
}

// An instance field's value read from memory when it is a number, flag, enum or string; empty for other types.
std::string SessionProbeFieldValue(il2cpp::Object* object, const FieldInfo* field)
{
  const auto* type = field->type;
  if (!type || (type->attrs & FIELD_ATTRIBUTE_STATIC))
    return {};
  const char* data  = reinterpret_cast<const char*>(object) + field->offset;
  auto*       klass = il2cpp_class_from_type(type);
  const auto  kind  = type->type;
  if (kind == IL2CPP_TYPE_STRING) {
    Il2CppString* text = nullptr;
    std::memcpy(&text, data, sizeof(text));
    return text ? "\"" + il2cpp::ToUtf8(text) + "\"" : "null";
  }
  if (kind == IL2CPP_TYPE_BOOLEAN)
    return *data ? "yes" : "no";
  if (kind == IL2CPP_TYPE_R4 || kind == IL2CPP_TYPE_R8) {
    double value = 0;
    if (kind == IL2CPP_TYPE_R4) {
      float single = 0;
      std::memcpy(&single, data, sizeof(single));
      value = single;
    } else {
      std::memcpy(&value, data, sizeof(value));
    }
    return std::to_string(value);
  }
  const bool number = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
                      || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
  uint32_t   alignment = 0;
  const auto size      = number && klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return {};
  int64_t value = 0;
  std::memcpy(&value, data, static_cast<size_t>(size));
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return std::to_string(value);
}

// The object a reference field holds, read from memory; null for value types, statics and empty fields.
il2cpp::Object* SessionProbeRead(il2cpp::Object* object, const FieldInfo* field)
{
  const auto* type = field->type;
  if (!object || !type || (type->attrs & FIELD_ATTRIBUTE_STATIC))
    return nullptr;
  auto*      klass     = il2cpp_class_from_type(type);
  const auto kind      = type->type;
  const bool reference = kind == IL2CPP_TYPE_CLASS || kind == IL2CPP_TYPE_OBJECT
                         || (kind == IL2CPP_TYPE_GENERICINST && klass && !il2cpp_class_is_valuetype(klass));
  if (!reference)
    return nullptr;
  il2cpp::Object* value = nullptr;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
  return value;
}

// The reference field `name` of the object or its parents, or null.
il2cpp::Object* SessionProbeRef(il2cpp::Object* object, const char* name)
{
  for (auto* base = object ? object->klass : nullptr; base; base = il2cpp_class_get_parent(base))
    if (auto* field = il2cpp_class_get_field_from_name(base, name))
      return SessionProbeRead(object, field);
  return nullptr;
}

struct SessionProbeDownloader : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.UI", "ImageDownloader">;
};

constexpr auto   kSessionProbeScreenPeriod = std::chrono::seconds(5);
constexpr size_t kSessionProbeChainLog     = 40;
constexpr int    kSessionProbeChainDepth   = 8;

SessionProbeClock::time_point session_probe_screen_checked{};
auto&                         session_probe_chains = *new std::set<std::string>;

// The active loaded instances of T, when T is a Unity object; the first call logs whether it is.
template <typename T> std::vector<il2cpp::Object*> SessionProbeLoaded()
{
  static const bool unity_object = [] {
    auto*      klass  = T::Class::Raw();
    auto*      object = unity::UnityObject::Class::Raw();
    const bool is     = klass && object && il2cpp_class_is_assignable_from(object, klass);
    spdlog::info("[SessionProbe] round 7: {} {}", klass ? il2cpp::ClassName(klass) : std::string("missing class"),
                 is ? "is a Unity object" : "is no Unity object, not looked for");
    return is;
  }();
  std::vector<il2cpp::Object*> found;
  auto*                        array = unity_object ? unity::FindObjectsOfType<T>() : nullptr;
  for (size_t index = 0; array && index < array->size(); ++index)
    if (auto* item = (*array)[index])
      found.push_back(item);
  return found;
}

// The fields of a context object that may name the event: simple ones with "Id" in the name, and references whose
// object has an EventId.
std::string SessionProbeIds(il2cpp::Object* object)
{
  if (!object)
    return "null";
  std::string line = il2cpp::ClassName(object->klass) + ":";
  for (auto* base = object->klass; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(base, &iter)) {
      const std::string_view name = field->name;
      if (const auto value = SessionProbeFieldValue(object, field); !value.empty()) {
        if (name.find("Id") != std::string_view::npos)
          line += std::format(" {} {},", name, value);
      } else if (auto* child = SessionProbeRead(object, field)) {
        if (const auto id = SessionProbeGetterText(child, "EventId"); !id.empty())
          line += std::format(" {}.EventId {},", name, id);
      }
    }
  }
  return line;
}

// Round 7: every 5 s, each image downloader on screen that shows a downloaded picture, with the objects above it,
// their own components (not Unity's) and, for each component's context fields, what may name the event. Each
// distinct chain once, at most 40.
void SessionProbeDownloaders()
{
  if (session_probe_chains.size() >= kSessionProbeChainLog)
    return;
  auto* behaviour = unity::Behaviour::Class::TypeObject();
  for (auto* downloader : SessionProbeLoaded<SessionProbeDownloader>()) {
    auto*      raw     = SessionProbeRef(downloader, "_rawImage");
    auto*      texture = raw ? SessionProbeObject(raw, "texture") : nullptr;
    const auto picture = SessionProbeGetterText(texture, "name");
    if (!picture.ends_with(".png") || !behaviour)
      continue;
    std::string chain, contexts;
    auto*       transform = static_cast<unity::Component*>(downloader)->transform();
    for (int level = 0; transform && level < kSessionProbeChainDepth; ++level, transform = transform->parent()) {
      auto* object = transform->gameObject();
      if (!object)
        break;
      chain += "\n    " + object->Name() + ":";
      auto* components = object->Call<"GetComponents", il2cpp::Array<il2cpp::Object*>*>(behaviour);
      for (size_t index = 0; components && index < components->size(); ++index) {
        auto* component = (*components)[index];
        if (!component)
          continue;
        const auto name = il2cpp::ClassName(component->klass);
        if (name.starts_with("UnityEngine.") || name.starts_with("TMPro."))
          continue;
        chain += " " + name;
        for (auto* base = component->klass; base; base = il2cpp_class_get_parent(base)) {
          void* iter = nullptr;
          while (auto* field = il2cpp_class_get_fields(base, &iter)) {
            auto* klass = field->type ? il2cpp_class_from_type(field->type) : nullptr;
            if (!klass || !std::string_view(il2cpp_class_get_name(klass)).ends_with("Context"))
              continue;
            if (auto* context = SessionProbeRead(component, field))
              contexts += std::format("\n    {}.{}: {}", name, field->name, SessionProbeIds(context));
          }
        }
      }
    }
    if (session_probe_chains.size() >= kSessionProbeChainLog || !session_probe_chains.insert(chain).second)
      continue;
    spdlog::info("[SessionProbe] round 7: picture {} shown by (downloader first):{}\n  contexts:{}", picture, chain,
                 contexts.empty() ? " none" : contexts);
  }
}

void SessionProbeFrame()
{
  const auto now = SessionProbeClock::now();
  if (session_probe_start == SessionProbeClock::time_point{}) {
    session_probe_start   = now;
    session_probe_counted = now;
  }
  if (now - session_probe_counted >= kSessionProbeCountPeriod) {
    session_probe_counted = now;
    std::string text;
    for (const auto& [kind, count] : session_probe_kinds)
      text += " " + std::to_string(kind) + ":" + std::to_string(count);
    spdlog::info("[SessionProbe] server data in the last 10 min (kind:count):{}; realtime resources so far {}",
                 text.empty() ? std::string(" none") : text, session_probe_realtime);
    session_probe_kinds.clear();
    SessionProbeSums();
  }
  if (now - session_probe_battles_checked >= kSessionProbeBattlePeriod) {
    session_probe_battles_checked = now;
    SessionProbeBattles();
  }
  if (now - session_probe_start >= std::chrono::seconds(30)
      && now - session_probe_screen_checked >= kSessionProbeScreenPeriod) {
    session_probe_screen_checked = now;
    SessionProbeDownloaders();
  }
  if (now - session_probe_start >= std::chrono::seconds(30)
      && now - session_probe_slots_checked >= kSessionProbeSlotPeriod) {
    session_probe_slots_checked = now;
    SessionProbeSlots();
  }
  if (now - session_probe_start < kSessionProbeEventDelay || now - session_probe_events < kSessionProbeEventPeriod)
    return;
  session_probe_events = now;
  SessionProbeEvents();
}

bool InstallSessionProbe()
{
  il2cpp::HookSet hooks("SessionProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               SessionProbe_ProcessResultInternal_Hook);
  IL2CPP_STAGE(hooks, ResourcesChangeRtcParser::Method("ParseFinalPayload"), SessionProbe_ResourcesChange_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kSessionProbe{"SessionProbe", nullptr, InstallSessionProbe, SessionProbeFrame};
