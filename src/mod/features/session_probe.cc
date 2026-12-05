// Temporary read test for a session statistics panel (Sitzungsstatistik). Log only, nothing is sent to the server: it
// reads what the game receives anyway. Round 1 logs, with the prefix [SessionProbe]:
//   - which kinds of server data arrive during play: each kind the first time, with its size, and every 10 minutes
//     how many of each arrived since;
//   - the resources: how many at login, then every change with the resource's name from the game's specs, the new
//     amount and the difference to the last one known;
//   - the realtime resource messages (ResourcesChangeRtcParser): the first 30 in full, then how many;
//   - opened chests: per chest each item with its type, reference id, count and amount;
//   - battle reports the player opens: type, who won, the resources dropped and transferred, and the chests gained;
//   - the running events, every 2 minutes from the TournamentManager, when something changed apart from times:
//     category, name, the player's rank and points, solo or alliance, and the properties of the local participant
//     and the event's metadata;
//   - for the first resources, which localisation key gives their German name.
// Round 2 adds where the game's pictures come from, again only logged:
//   - every image identifier the game's ImageSelector components use, the first time, with the object path and the
//     sprite shown right after (or that none is there yet), to learn the identifiers of logos, ships and events;
//   - for each ship in an opened battle report: the hull spec (name, type, grade, faction, art ids) and the art
//     reference the report itself carries for NPCs;
//   - the factions from the FactionsDirector with their properties, spec and art ids, and its icon format;
//   - which asset bundles the game loads during play, and whether each came from the cache or a download;
//   - one hidden load test: an Image with an ImageSelector outside any canvas, set to a faction image identifier,
//     logging whether a sprite arrives. The event metadata (icon and visual asset ids) is in the round 1 event lines.
// The event lookups start 90 s after the game does, when the TournamentManager no longer throws. Remove before
// Release 2.

#include "features/features.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/ui.h>

#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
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
using SessionProbeSpecs = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Navigation.Managers", "SpecManager">;
struct SessionProbeImageSelector : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.UI", "ImageSelector">;
};
struct SessionProbeFactions : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Factions", "FactionsDirector">;
};
using SessionProbeBundles =
    il2cpp::Class<"Digit.Engine.AssetBundle.Runtime", "Digit.Client.AssetBundles", "AssetBundleManager">;
struct SessionProbeBundle : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Engine.AssetBundle.Runtime", "Digit.Client.AssetBundles", "AssetBundleIndex">;
};

using SessionProbeClock = std::chrono::steady_clock;

constexpr auto kSessionProbeEventDelay  = std::chrono::seconds(90);
constexpr auto kSessionProbeEventPeriod = std::chrono::minutes(2);
constexpr auto kSessionProbeCountPeriod = std::chrono::minutes(10);
constexpr int  kSessionProbeRealtimeLog = 30;
constexpr size_t kSessionProbeImageLog  = 1500;
constexpr int    kSessionProbeBundleLog = 300;
constexpr auto   kSessionProbeLoadWait  = std::chrono::seconds(20);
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
bool  session_probe_specs_logged  = false;
auto& session_probe_images        = *new std::set<std::string>;
auto& session_probe_hulls         = *new std::set<int64_t>;
int   session_probe_bundles       = 0;
int   session_probe_bundles_cached = 0;
bool  session_probe_factions_logged = false;
bool  session_probe_factions_missing = false;
// The hidden load test: the identifier to try, when it was seen, and the test object once made.
std::string                   session_probe_test_identifier;
SessionProbeClock::time_point session_probe_test_seen{};
SessionProbeClock::time_point session_probe_test_made{};
unity::Image*                 session_probe_test_image  = nullptr;
int                           session_probe_test_checks = 0;

// --- Resource names ---

// SpecManager.<name>(id) when it is a static method; `logged` makes the first call report what was found.
il2cpp::Object* SessionProbeSpecCall(const il2cpp::Method& method, int64_t id, const char* name, bool& logged)
{
  const auto* info          = method.Info();
  const bool  static_method = info && (info->flags & METHOD_ATTRIBUTE_STATIC);
  if (!logged) {
    logged = true;
    spdlog::info("[SessionProbe] SpecManager.{}: {}", name,
                 !info ? "not found" : static_method ? "static" : "instance method, not called");
  }
  if (!static_method)
    return nullptr;
  int64_t argument = id;
  void*   args[]   = {&argument};
  return static_cast<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(info, nullptr, args));
}

// The game's spec of resource `id` through SpecManager.GetResourceSpec.
il2cpp::Object* SessionProbeSpec(int64_t id)
{
  static const il2cpp::Method method = SessionProbeSpecs::Method("GetResourceSpec", 1);
  return SessionProbeSpecCall(method, id, "GetResourceSpec", session_probe_specs_logged);
}

// Which localisation key gives a resource's name: tried for the first few resources.
void SessionProbeLocalise(int64_t id)
{
  if (session_probe_localised >= 5)
    return;
  ++session_probe_localised;
  std::string text;
  for (const char* category : {"resources", "resource", "inventory", "items"}) {
    auto* context = il2cpp::New<LocaleTextContext>(il2cpp::NewString("resource_name_" + std::to_string(id)),
                                                   il2cpp::NewString(category));
    const auto name = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string("(no context)");
    text += std::string(", ") + category + " \"" + name + "\"";
  }
  spdlog::info("[SessionProbe] localised resource_name_{}{}", id, text);
}

// "Resource_FactionPoint_Federation (Federation)" from the spec, or the id alone.
const std::string& SessionProbeName(int64_t id)
{
  if (auto found = session_probe_names.find(id); found != session_probe_names.end())
    return found->second;
  std::string name;
  if (auto* spec = SessionProbeSpec(id)) {
    const auto resource = il2cpp::ToUtf8(spec->Field<"resourceId_", Il2CppString*>());
    const auto plain    = il2cpp::ToUtf8(spec->Field<"name_", Il2CppString*>());
    name = resource + (plain.empty() ? "" : " (" + plain + ")") + ", grade "
           + std::to_string(spec->Field<"grade_", int32_t>());
    SessionProbeLocalise(id);
  }
  return session_probe_names[id] = name.empty() ? "?" : name;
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

void SessionProbeResources(ByteString* bytes)
{
  const auto message = SessionProbeParse<session_pb::ResourcesResponse>(bytes);
  if (!message)
    return;
  for (const auto& resource : message->resources())
    session_probe_amounts[resource.id()] = resource.currentamount();
  spdlog::info("[SessionProbe] all resources: {} kinds", message->resources_size());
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
  static const il2cpp::Method method = SessionProbeSpecs::Method("GetHull", 1);
  static bool                 logged = false;
  if (fleet.has_refids())
    spdlog::info("[SessionProbe]   {} art reference: file \"{}\", art id {}, loca id {}", side,
                 fleet.refids().artfilereference(), fleet.refids().artid(), fleet.refids().locaid());
  for (const auto hull_id : fleet.hullids()) {
    if (!session_probe_hulls.insert(hull_id).second)
      continue;
    auto* hull = SessionProbeSpecCall(method, hull_id, "GetHull", logged);
    auto* refs = hull ? SessionProbeObject(hull, "IdRefs") : nullptr;
    spdlog::info("[SessionProbe]   {} hull {}: {}\n    art: {}", side, hull_id,
                 hull ? SessionProbeProperties(hull) : std::string("no spec"), SessionProbeProperties(refs));
  }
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
  if (!text && !flag && !number)
    return {};
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  if (!result)
    return "null";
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
      spdlog::info("[SessionProbe] event {}: {}\n  local participant: {}\n  metadata: {}", key, line, player_line,
                   SessionProbeProperties(meta));
    }
  }
}

// --- Images ---

// "Parent/Object" names of a component's object and up to three parents, nearest last.
std::string SessionProbePath(il2cpp::Object* component)
{
  auto*       object    = component->Get<"gameObject", unity::GameObject*>();
  auto*       transform = object ? object->transform() : nullptr;
  std::string path;
  for (int depth = 0; transform && depth < 4; ++depth) {
    auto* owner = transform->gameObject();
    path        = (owner ? owner->Name() : std::string("?")) + (path.empty() ? "" : "/" + path);
    transform   = transform->parent();
  }
  return path;
}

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

void SessionProbeImage(SessionProbeImageSelector* selector)
{
  if (!selector || session_probe_images.size() >= kSessionProbeImageLog)
    return;
  const auto identifier = il2cpp::ToUtf8(selector->Field<"m_identifier", Il2CppString*>());
  const auto current    = il2cpp::ToUtf8(selector->Field<"m_currentIdentifier", Il2CppString*>());
  if ((identifier.empty() && current.empty()) || !session_probe_images.insert(identifier + "|" + current).second)
    return;
  auto* image = static_cast<unity::Image*>(selector->Get<"Target", il2cpp::Object*>());
  spdlog::info("[SessionProbe] image \"{}\" (current \"{}\") at {}: {}", identifier, current,
               SessionProbePath(selector), SessionProbeSprite(image));
  if (!session_probe_test_identifier.empty())
    return;
  std::string lower = identifier + " " + current;
  for (auto& c : lower)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (lower.find("faction") == std::string::npos)
    return;
  session_probe_test_identifier = current.empty() ? identifier : current;
  session_probe_test_seen       = SessionProbeClock::now();
}

void SessionProbe_ImageLocalize_Hook(auto original, SessionProbeImageSelector* _this)
{
  original(_this);
  SessionProbeImage(_this);
}

// Which bundles load, and whether from the cache; the first ones by name, then only how many.
void* SessionProbe_LoadBundle_Hook(auto original, void* _this, SessionProbeBundle* bundle, int32_t priority)
{
  if (bundle) {
    ++session_probe_bundles;
    const bool cached = bundle->Field<"IsCached", bool>();
    session_probe_bundles_cached += cached ? 1 : 0;
    if (session_probe_bundles <= kSessionProbeBundleLog)
      spdlog::info("[SessionProbe] bundle {} \"{}\": cached {}, prebundled {}", session_probe_bundles,
                   il2cpp::ToUtf8(bundle->Field<"_name", Il2CppString*>()), cached ? "yes" : "no",
                   bundle->Field<"PreBundled", bool>() ? "yes" : "no");
  }
  return original(_this, bundle, priority);
}

// The factions the FactionsDirector knows, once it exists: properties, spec and art ids, and its icon format.
void SessionProbeFactionList()
{
  if (session_probe_factions_logged)
    return;
  auto* director = unity::FindObject<SessionProbeFactions>();
  if (!director) {
    if (!session_probe_factions_missing)
      spdlog::info("[SessionProbe] FactionsDirector not there yet; open the factions screen once");
    session_probe_factions_missing = true;
    return;
  }
  session_probe_factions_logged = true;
  spdlog::info("[SessionProbe] faction icon format \"{}\"",
               il2cpp::ToUtf8(director->Field<"_factionsIconFormat", Il2CppString*>()));
  const auto factions = SessionProbeItems(director->Call<"GetFactions", il2cpp::Object*>());
  spdlog::info("[SessionProbe] {} factions", factions.size());
  for (auto* faction : factions) {
    auto* spec = SessionProbeObject(faction, "Spec");
    if (!spec)
      spec = SessionProbeObject(faction, "FactionSpec");
    auto* refs = spec ? SessionProbeObject(spec, "IdRefs") : nullptr;
    spdlog::info("[SessionProbe] faction: {}\n  spec: {}\n  art: {}", SessionProbeProperties(faction),
                 SessionProbeProperties(spec), SessionProbeProperties(refs));
  }
}

// The hidden load test: an Image with an ImageSelector on an object outside any canvas, so nothing is drawn, set
// to the first faction identifier seen. Checked 5 and 30 seconds later, then switched off.
void SessionProbeLoadTest(SessionProbeClock::time_point now)
{
  if (session_probe_test_identifier.empty() || session_probe_test_checks >= 2
      || now - session_probe_test_seen < kSessionProbeLoadWait)
    return;
  if (!session_probe_test_image) {
    if (session_probe_test_made != SessionProbeClock::time_point{})
      return;
    session_probe_test_made = now;
    auto* object            = unity::GameObject::Create("SessionProbeImageTest");
    auto* image             = object ? object->AddComponent<unity::Image>() : nullptr;
    auto* selector          = image ? object->AddComponent<SessionProbeImageSelector>() : nullptr;
    spdlog::info("[SessionProbe] load test \"{}\": object {}, image {}, selector {}", session_probe_test_identifier,
                 object ? "yes" : "no", image ? "yes" : "no", selector ? "yes" : "no");
    if (!selector)
      return;
    selector->Call<"set_Identifier", void>(il2cpp::NewString(session_probe_test_identifier));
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
    spdlog::info("[SessionProbe] server data in the last 10 min (kind:count):{}; realtime resources so far {}; "
                 "bundles loaded {} ({} from the cache); image identifiers {}",
                 text.empty() ? std::string(" none") : text, session_probe_realtime, session_probe_bundles,
                 session_probe_bundles_cached, session_probe_images.size());
    session_probe_kinds.clear();
  }
  SessionProbeLoadTest(now);
  if (now - session_probe_start < kSessionProbeEventDelay || now - session_probe_events < kSessionProbeEventPeriod)
    return;
  session_probe_events = now;
  SessionProbeEvents();
  SessionProbeFactionList();
}

bool InstallSessionProbe()
{
  il2cpp::HookSet hooks("SessionProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               SessionProbe_ProcessResultInternal_Hook);
  IL2CPP_STAGE(hooks, ResourcesChangeRtcParser::Method("ParseFinalPayload"), SessionProbe_ResourcesChange_Hook);
  IL2CPP_STAGE(hooks, SessionProbeImageSelector::Class::Method("Localize", 0), SessionProbe_ImageLocalize_Hook);
  IL2CPP_STAGE(hooks, SessionProbeBundles::Method("LoadAssetBundleInternal", 2), SessionProbe_LoadBundle_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kSessionProbe{"SessionProbe", nullptr, InstallSessionProbe, SessionProbeFrame};
