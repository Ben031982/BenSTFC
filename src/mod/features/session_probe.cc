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
//   - one hidden load test 60 s after start: an Image with an ImageSelector outside any canvas, set to the
//     Federation logo "Factions/BasicIcon_0", logging whether a sprite arrives.
// Round 4 (05.12.), for the session statistics' German names and pictures:
//   - per class once, the properties of the events, their metadata and the resource specs that hold objects or
//     strings, and their fields, to find where the game keeps an event's title; a LocaleTextContext among them is
//     localised;
//   - for the first resources and events, a matrix of localisation keys (name_, title_, ... with the localisation id
//     or the event id, in likely categories): only the keys that give a text are logged, and the resource spec's own
//     localisation string id is tried as a key;
//   - when the own profile opens: the sprites the game shows there (the names, which the mod could copy), the
//     ImageSelector's methods, and an ImageSelector inside the profile's canvas set to the Federation logo, checked
//     after 5 and 30 seconds whether a sprite arrives.
// The specs come from the SpecService that the battle headers hold. The event lookups start 90 s after the game
// does, when the TournamentManager no longer throws. Remove before Release 2.

#include "features/features.h"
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
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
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
struct SessionProbeImageSelector : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.UI", "ImageSelector">;
};

using SessionProbeClock = std::chrono::steady_clock;

constexpr auto kSessionProbeEventDelay  = std::chrono::seconds(90);
constexpr auto kSessionProbeEventPeriod = std::chrono::minutes(2);
constexpr auto kSessionProbeCountPeriod = std::chrono::minutes(10);
constexpr int  kSessionProbeRealtimeLog = 30;
constexpr auto kSessionProbeLoadDelay    = std::chrono::seconds(60);
constexpr auto kSessionProbeBattlePeriod = std::chrono::seconds(30);
constexpr size_t kSessionProbeChangeLog  = 40;
constexpr size_t kSessionProbeSumLog     = 80;
constexpr int  kSessionProbeLocaliseLog  = 8;
constexpr const char* kSessionProbeTestImage = "Factions/BasicIcon_0";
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
int   session_probe_localised     = 0;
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
// The hidden load test: when the test object was made, its image, and how often it was checked.
SessionProbeClock::time_point session_probe_test_made{};
unity::Image*                 session_probe_test_image  = nullptr;
int                           session_probe_test_checks = 0;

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

// The localisation id of a spec, from its IdRefs; 0 when there is none.
int64_t SessionProbeLocaId(il2cpp::Object* spec)
{
  auto* refs = spec ? spec->Field<"idRefs_", IdRefs*>() : nullptr;
  return refs ? refs->locaId() : 0;
}

// Which localisation key gives a resource's German name: tried for the first few resources.
void SessionProbeLocalise(int64_t id, int64_t loca_id)
{
  if (session_probe_localised >= kSessionProbeLocaliseLog || loca_id <= 0)
    return;
  ++session_probe_localised;
  std::string text;
  for (const char* category : {"resources", "resource", "inventory", "items"}) {
    auto* context = il2cpp::New<LocaleTextContext>(il2cpp::NewString("resource_name_" + std::to_string(loca_id)),
                                                   il2cpp::NewString(category));
    const auto name = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string("(no context)");
    text += std::string(", ") + category + " \"" + name + "\"";
  }
  spdlog::info("[SessionProbe] localised resource {} as resource_name_{}{}", id, loca_id, text);
}

// Round 4: which of the likely keys give a text for `number`; only hits are listed, "none" without any.
std::string SessionProbeKeyHits(const std::vector<std::string>& numbers, std::initializer_list<const char*> prefixes,
                                std::initializer_list<const char*> categories)
{
  std::string hits;
  for (const auto& number : numbers)
    for (const char* prefix : prefixes)
      for (const char* category : categories) {
        const auto key     = prefix + number;
        auto*      context = il2cpp::New<LocaleTextContext>(il2cpp::NewString(key), il2cpp::NewString(category));
        const auto text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
        if (!text.empty() && text != key)
          hits += "\n    " + key + " in " + category + ": \"" + text + "\"";
      }
  return hits.empty() ? " none" : hits;
}

void SessionProbeShape(il2cpp::Object* object, std::string_view what);

int session_probe_round4_resources = 0;

// Round 4: German resource names from a matrix of keys and from the spec's own localisation string id.
void SessionProbeResourceKeys(int64_t id, il2cpp::Object* spec)
{
  if (session_probe_round4_resources >= 6 || !spec)
    return;
  ++session_probe_round4_resources;
  auto*       refs    = spec->Field<"idRefs_", IdRefs*>();
  const auto  loca    = refs ? refs->locaId() : 0;
  const auto  string_id = refs ? il2cpp::ToUtf8(refs->locaStringId()) : std::string();
  std::vector<std::string> numbers{std::to_string(loca)};
  if (!string_id.empty())
    numbers.push_back(string_id);
  spdlog::info("[SessionProbe] round 4: resource {} (loca {}, loca string \"{}\") keys:{}", id, loca, string_id,
               SessionProbeKeyHits(numbers, {"", "resource_name_", "resource_", "name_", "title_", "item_name_"},
                                   {"resources", "resource", "items", "entity", "inventory", "currency", "general"}));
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
  SessionProbeLocalise(id, SessionProbeLocaId(spec));
  SessionProbeResourceKeys(id, spec);
  SessionProbeShape(spec, "resource spec");
  SessionProbeShape(spec->Field<"idRefs_", IdRefs*>(), "resource IdRefs");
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
void            SessionProbeShape(il2cpp::Object* object, std::string_view what);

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

void SessionProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                             ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups()))
      SessionProbeGroup(group);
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

// Round 4: the properties holding objects or strings and the fields of a class, once per class; a
// LocaleTextContext among the properties is localised.
void SessionProbeShape(il2cpp::Object* object, std::string_view what)
{
  static auto& shaped = *new std::set<Il2CppClass*>;
  if (!object || !shaped.insert(object->klass).second)
    return;
  std::string properties;
  for (const auto* getter : SessionProbeGetters(object->klass)) {
    const auto* type = getter->return_type;
    if (!type || type->byref
        || (type->type != IL2CPP_TYPE_CLASS && type->type != IL2CPP_TYPE_GENERICINST && type->type != IL2CPP_TYPE_STRING
            && type->type != IL2CPP_TYPE_OBJECT))
      continue;
    auto*             klass = il2cpp_class_from_type(type);
    const std::string type_name = klass ? il2cpp_class_get_name(klass) : "?";
    properties += "\n    " + std::string(getter->name + 4) + ": " + type_name;
    if (type_name == "LocaleTextContext")
      if (auto* context = il2cpp::detail::InvokeBoxed(getter, object, nullptr))
        properties += " = \"" + il2cpp::ToUtf8(Localizer::Localise(static_cast<LocaleTextContext*>(
                                    static_cast<il2cpp::Object*>(context)))) + "\"";
  }
  std::string fields;
  for (auto* base = object->klass; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(base, &iter)) {
      auto* klass = field->type ? il2cpp_class_from_type(field->type) : nullptr;
      fields += std::string(" ") + field->name + ":" + (klass ? il2cpp_class_get_name(klass) : "?");
    }
  }
  spdlog::info("[SessionProbe] round 4: {} ({}) object and text properties:{}\n  fields:{}", what,
               il2cpp::ClassName(object->klass), properties.empty() ? " none" : properties, fields);
}

auto& session_probe_round4_events = *new std::set<std::string>;

// Round 4: an event's title from a matrix of keys with its ids.
void SessionProbeEventKeys(il2cpp::Object* item)
{
  if (session_probe_round4_events.size() >= 8)
    return;
  std::string event_id, group_id, config_id;
  for (const auto* getter : SessionProbeGetters(item->klass)) {
    const std::string name = getter->name + 4;
    if (name == "EventId")
      event_id = SessionProbeValue(item, getter);
    else if (name == "GroupId")
      group_id = SessionProbeValue(item, getter);
    else if (name == "ConfigId")
      config_id = SessionProbeValue(item, getter);
  }
  if (config_id.size() >= 2 && config_id.front() == '"')
    config_id = config_id.substr(1, config_id.size() - 2);
  if (event_id.empty() || !session_probe_round4_events.insert(event_id).second)
    return;
  std::vector<std::string> numbers{event_id};
  if (!config_id.empty())
    numbers.push_back(config_id);
  spdlog::info("[SessionProbe] round 4: event {} (group {}, config {}) keys:{}", event_id, group_id, config_id,
               SessionProbeKeyHits(numbers, {"", "title_", "name_", "event_title_", "event_name_", "tournament_title_",
                                             "tournament_name_", "event_"},
                                   {"events", "event", "tournaments", "tournament", "entity", "liveops", "general"}));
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
      SessionProbeShape(item, "event");
      SessionProbeShape(meta, "event metadata");
      SessionProbeEventKeys(item);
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

// --- Load test ---

// "sprite \"name\"" for what the image shows, or that it shows nothing yet.
std::string SessionProbeSprite(unity::Image* image)
{
  if (!image)
    return "no image";
  auto* sprite = image->overrideSprite();
  if (!sprite)
    sprite = image->sprite();
  return sprite ? "sprite \"" + il2cpp::ToUtf8(sprite->Get<"name", Il2CppString*>()) + "\"" : "no sprite yet";
}

// An Image with an ImageSelector on an object outside any canvas, so nothing is drawn, set to the Federation logo.
// Checked 5 and 30 seconds later, then switched off.
void SessionProbeLoadTest(SessionProbeClock::time_point now)
{
  if (session_probe_test_checks >= 2 || now - session_probe_start < kSessionProbeLoadDelay)
    return;
  if (session_probe_test_made == SessionProbeClock::time_point{}) {
    session_probe_test_made = now;
    auto* object            = unity::GameObject::Create("SessionProbeImageTest");
    auto* image             = object ? object->AddComponent<unity::Image>() : nullptr;
    auto* selector          = image ? object->AddComponent<SessionProbeImageSelector>() : nullptr;
    spdlog::info("[SessionProbe] load test \"{}\": object {}, image {}, selector {}", kSessionProbeTestImage,
                 object ? "yes" : "no", image ? "yes" : "no", selector ? "yes" : "no");
    if (!selector) {
      session_probe_test_checks = 2;
      return;
    }
    selector->Call<"set_Identifier", void>(il2cpp::NewString(kSessionProbeTestImage));
    session_probe_test_image = image;
    return;
  }
  const auto waited = now - session_probe_test_made;
  if ((session_probe_test_checks == 0 && waited < std::chrono::seconds(5))
      || (session_probe_test_checks == 1 && waited < std::chrono::seconds(30)))
    return;
  ++session_probe_test_checks;
  spdlog::info("[SessionProbe] load test after {} s: {}",
               std::chrono::duration_cast<std::chrono::seconds>(waited).count(),
               SessionProbeSprite(session_probe_test_image));
  if (session_probe_test_checks == 2)
    if (auto* object = session_probe_test_image->Get<"gameObject", unity::GameObject*>())
      object->SetActive(false);
}

// --- Round 4: pictures in the profile ---

auto&                         session_probe_profile_image = *new il2cpp::GcHandle;
SessionProbeClock::time_point session_probe_profile_made{};
int                           session_probe_profile_checks = 0;
bool                          session_probe_profile_listed = false;

// When the own profile opens: the sprites it shows and the ImageSelector's methods, once; then an ImageSelector on a
// one-pixel Image inside the profile's canvas, set to the Federation logo, checked after 5 and 30 seconds.
void SessionProbeProfileImages(SessionProbeClock::time_point now)
{
  if (session_probe_profile_checks >= 2)
    return;
  PlayerProfileViewController* view = nullptr;
  for (auto* instance : unity::Instances<PlayerProfileViewController>())
    if (unity::Alive(instance))
      view = instance;
  auto* image = session_probe_profile_image.Get<unity::Image>();
  if (session_probe_profile_made != SessionProbeClock::time_point{}) {
    const auto waited = now - session_probe_profile_made;
    if ((session_probe_profile_checks == 0 && waited < std::chrono::seconds(5))
        || (session_probe_profile_checks == 1 && waited < std::chrono::seconds(30)))
      return;
    ++session_probe_profile_checks;
    spdlog::info("[SessionProbe] round 4: image in the profile's canvas after {} s: {}",
                 std::chrono::duration_cast<std::chrono::seconds>(waited).count(),
                 unity::Alive(image) ? SessionProbeSprite(image) : std::string("gone (profile closed)"));
    if (session_probe_profile_checks == 2 && unity::Alive(image))
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(image->gameObject());
    return;
  }
  if (!view || !view->IsOwn())
    return;
  auto* transform = view->transform();
  if (!transform)
    return;
  if (!session_probe_profile_listed) {
    session_probe_profile_listed = true;
    std::set<std::string> names;
    auto*                 images = view->gameObject()->GetComponentsInChildren<unity::Image>(true);
    for (size_t i = 0; images && i < images->size() && names.size() < 40; ++i)
      if (auto* shown = (*images)[i]; shown && shown->sprite())
        names.insert(il2cpp::ToUtf8(shown->sprite()->Get<"name", Il2CppString*>()));
    std::string list;
    for (const auto& name : names)
      list += " \"" + name + "\"";
    spdlog::info("[SessionProbe] round 4: sprites in the own profile:{}", list.empty() ? " none" : list);
    std::string methods;
    for (auto* base = SessionProbeImageSelector::Class::Raw(); base; base = il2cpp_class_get_parent(base)) {
      void* iter = nullptr;
      while (const auto* method = il2cpp_class_get_methods(base, &iter))
        methods += std::string(" ") + il2cpp_class_get_name(base) + "." + method->name + "/"
                   + std::to_string(method->parameters_count);
      if (std::string_view(il2cpp_class_get_name(base)) == "MonoBehaviour")
        break;
    }
    spdlog::info("[SessionProbe] round 4: ImageSelector methods:{}", methods);
  }
  il2cpp::GcHandle root;
  auto*            rect     = unity::CreateUiObject("SessionProbeProfileImage", transform, root);
  auto*            object   = rect ? rect->gameObject() : nullptr;
  auto*            made     = object ? object->AddComponent<unity::Image>() : nullptr;
  auto*            selector = made ? object->AddComponent<SessionProbeImageSelector>() : nullptr;
  session_probe_profile_made = now;
  if (!selector) {
    spdlog::info("[SessionProbe] round 4: no ImageSelector in the profile's canvas");
    session_probe_profile_checks = 2;
    return;
  }
  rect->Place({0, 0}, {0, 0}, {0, 0}, {1, 1}, {0, 0});
  object->SetActive(true);
  selector->Call<"set_Identifier", void>(il2cpp::NewString(kSessionProbeTestImage));
  // Asks the selector to load now, where it has such a method.
  for (const char* name : {"ForceLocalize", "Localize", "Refresh"})
    if (selector->HasMethod<void()>(name)) {
      if (std::string_view(name) == "ForceLocalize")
        selector->Call<"ForceLocalize", void>();
      else if (std::string_view(name) == "Localize")
        selector->Call<"Localize", void>();
      else
        selector->Call<"Refresh", void>();
      spdlog::info("[SessionProbe] round 4: called ImageSelector.{}()", name);
    }
  session_probe_profile_image = il2cpp::GcHandle::Strong(made);
  spdlog::info("[SessionProbe] round 4: image in the profile's canvas set to \"{}\": {}", kSessionProbeTestImage,
               SessionProbeSprite(made));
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
  SessionProbeLoadTest(now);
  SessionProbeProfileImages(now);
  if (now - session_probe_start < kSessionProbeEventDelay || now - session_probe_events < kSessionProbeEventPeriod)
    return;
  session_probe_events = now;
  SessionProbeEvents();
}

bool InstallSessionProbe()
{
  unity::Track<PlayerProfileViewController>("AboutToShow", "AboutToHide");
  il2cpp::HookSet hooks("SessionProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               SessionProbe_ProcessResultInternal_Hook);
  IL2CPP_STAGE(hooks, ResourcesChangeRtcParser::Method("ParseFinalPayload"), SessionProbe_ResourcesChange_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kSessionProbe{"SessionProbe", nullptr, InstallSessionProbe, SessionProbeFrame};
