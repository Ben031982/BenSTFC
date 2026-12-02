// Temporary read test for the battle statistics (Kampf-Statistik), log only. It learns what the profile button and
// its popup can read. Round 2: round 1 found 300 headers kept, the reports' resource and destroyed unit lists unread,
// and the own profile not told apart. It logs:
//   - every 10 s, the battle report headers the game keeps (BattleResultService.GetBattleReportHeaders): once how
//     many and how far back, then each new battle with every number, flag, enum and time property and the fleet
//     summaries (hulls, final hull points); the service's LastRaidedInfo when it changes;
//   - every 2 s, the report the game has fetched (the last one opened in the inbox), once: its fields three levels
//     deep, then its transferred resources, destroyed units and extrapolated resources on their own;
//   - when a player profile opens: whether it is the own one (the avatar edit button shows only there), the view's
//     fields, and where the texts and buttons below the profile's frame sit. Texts only on the own profile.
// Nothing is fetched, sent or changed. Remove before Release 2.

#include "features/features.h"

#include "game/battle.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
// Digit.Prime.PlayerProfile.PlayerProfileViewController: a player's profile, own or another's.
struct BattleStatsProbeProfile : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.PlayerProfile", "PlayerProfileViewController">;
};

using BattleStatsProbeClock = std::chrono::steady_clock;

BattleStatsProbeClock::time_point battle_stats_probe_last{};
BattleStatsProbeClock::time_point battle_stats_probe_searched{};
BattleStatsProbeClock::time_point battle_stats_probe_profile_last{};
BattleStatsProbeClock::time_point battle_stats_probe_reports_last{};
auto&       battle_stats_probe_manager = *new il2cpp::GcHandle;
bool        battle_stats_probe_described = false;
bool        battle_stats_probe_profile_open = false;
std::string battle_stats_probe_found, battle_stats_probe_raided;
auto&       battle_stats_probe_seen    = *new std::set<std::string>;
auto&       battle_stats_probe_reports = *new std::set<std::string>;
auto&       battle_stats_probe_classes = *new std::set<Il2CppClass*>;
auto&       battle_stats_probe_ids     = *new std::vector<std::string>;

// --- Reading any game object through its metadata ---

std::string BattleStatsProbeTypeName(const Il2CppType* type)
{
  char*       name = type ? il2cpp_type_get_name(type) : nullptr;
  std::string text = name ? name : "?";
  if (name)
    il2cpp_free(name);
  return text;
}

// A number, flag, enum, string or DateTime at `data` as text; empty for every other type.
std::string BattleStatsProbeSimple(const Il2CppType* type, const void* data)
{
  if (!type || type->byref)
    return {};
  auto*      klass = il2cpp_class_from_type(type);
  const auto kind  = type->type;
  if (kind == IL2CPP_TYPE_STRING) {
    Il2CppString* text = nullptr;
    std::memcpy(&text, data, sizeof(text));
    return text ? "\"" + il2cpp::ToUtf8(text) + "\"" : "null";
  }
  if (kind == IL2CPP_TYPE_BOOLEAN)
    return *static_cast<const bool*>(data) ? "yes" : "no";
  if (kind == IL2CPP_TYPE_R4)
    return std::format("{:g}", *static_cast<const float*>(data));
  if (kind == IL2CPP_TYPE_R8)
    return std::format("{:g}", *static_cast<const double*>(data));
  if (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp::ClassName(klass) == "System.DateTime") {
    unity::DateTime time{};
    std::memcpy(&time, data, sizeof(time));
    const auto seconds = time.UnixSeconds();
    return seconds ? std::format("unix {} ({} min ago)", *seconds, (std::time(nullptr) - *seconds) / 60) : "unset";
  }
  const bool number = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
                      || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
  if (!number)
    return {};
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

FieldInfo* BattleStatsProbeField(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (auto* field = il2cpp_class_get_field_from_name(klass, name))
      return field;
  return nullptr;
}

il2cpp::Object* BattleStatsProbeRef(il2cpp::Object* object, const char* name)
{
  auto* field = BattleStatsProbeField(object, name);
  if (!field)
    return nullptr;
  il2cpp::Object* value = nullptr;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
  return value;
}

// Classes that are not data: their fields are not followed.
bool BattleStatsProbeOpaque(const std::string& name)
{
  for (const char* part : {"UnityEngine.", "Service", "Manager", "Handler", "Cache", "Context", "Action", "Func",
                           "Parser", "Descriptor", "Delegate", "Coroutine"})
    if (name.find(part) != std::string::npos)
      return true;
  return false;
}

std::string BattleStatsProbeDump(il2cpp::Object* object, int32_t depth);

// A struct of `klass` held at `data` (unboxed): its instance fields, references dumped `depth` levels deep.
std::string BattleStatsProbeStruct(Il2CppClass* klass, const char* data, int32_t depth)
{
  std::string text  = "{";
  bool        first = true;
  void*       iter  = nullptr;
  while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
    if (!field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
      continue;
    // Field offsets of a value type count the object header it would have boxed.
    const auto offset = field->offset - static_cast<int32_t>(sizeof(Il2CppObject));
    if (offset < 0)
      continue;
    auto value = BattleStatsProbeSimple(field->type, data + offset);
    if (value.empty()) {
      auto* type_class = il2cpp_class_from_type(field->type);
      if (type_class && !il2cpp_class_is_valuetype(type_class)) {
        il2cpp::Object* reference = nullptr;
        std::memcpy(&reference, data + offset, sizeof(reference));
        value = BattleStatsProbeDump(reference, depth - 1);
      } else {
        value = "(" + BattleStatsProbeTypeName(field->type) + ")";
      }
    }
    text += std::format("{}{}={}", first ? "" : ", ", field->name, value);
    first = false;
  }
  return text + "}";
}

// The elements of an array (`count` of them at most): numbers as numbers, objects dumped.
std::string BattleStatsProbeArray(il2cpp::Object* array, int64_t count, int32_t depth)
{
  if (!array || array->klass->rank == 0)
    return "?";
  auto*       element = array->klass->element_class;
  const auto* bytes   = reinterpret_cast<const char*>(reinterpret_cast<Il2CppArraySize*>(array)->vector);
  std::string text    = "[";
  const auto  shown   = std::min<int64_t>(count, 12);
  for (int64_t index = 0; index < shown; ++index) {
    if (element && il2cpp_class_is_valuetype(element)) {
      uint32_t   alignment = 0;
      const auto size      = il2cpp_class_value_size(element, &alignment);
      const auto* at    = bytes + index * size;
      auto        value = BattleStatsProbeSimple(il2cpp_class_get_type(element), at);
      text += (index ? ", " : "") + (value.empty() ? BattleStatsProbeStruct(element, at, depth) : value);
    } else {
      il2cpp::Object* item = nullptr;
      std::memcpy(&item, bytes + index * sizeof(item), sizeof(item));
      text += (index ? ", " : "") + BattleStatsProbeDump(item, depth);
    }
  }
  return text + (count > shown ? std::format(", ... {} in all]", count) : "]");
}

// An object's instance fields `depth` levels deep: simple values, protobuf repeated fields and arrays with their
// elements, other references by class.
std::string BattleStatsProbeDump(il2cpp::Object* object, int32_t depth)
{
  if (!object)
    return "null";
  const auto class_name = il2cpp::ClassName(object->klass);
  if (object->klass->rank > 0) {
    const auto size = reinterpret_cast<Il2CppArray*>(object)->max_length;
    return BattleStatsProbeArray(object, static_cast<int64_t>(size), depth - 1);
  }
  if (class_name.find("RepeatedField") != std::string::npos) {
    const auto* count = BattleStatsProbeField(object, "count");
    int32_t     size  = 0;
    if (count)
      std::memcpy(&size, reinterpret_cast<const char*>(object) + count->offset, sizeof(size));
    return BattleStatsProbeArray(BattleStatsProbeRef(object, "array"), size, depth - 1);
  }
  if (depth <= 0 || BattleStatsProbeOpaque(class_name))
    return "(" + class_name + ")";
  std::string text = class_name + " {";
  bool        first = true;
  for (auto* klass = object->klass; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto name = il2cpp::ClassName(klass);
    if (name.starts_with("UnityEngine.") || name == "System.Object" || name == "System.ValueType")
      break;
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
      if (!field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC)
          || std::string_view(field->name) == "_unknownFields")
        continue;
      const auto* data  = reinterpret_cast<const char*>(object) + field->offset;
      auto        value = BattleStatsProbeSimple(field->type, data);
      if (value.empty()) {
        auto* type_class = il2cpp_class_from_type(field->type);
        if (type_class && !il2cpp_class_is_valuetype(type_class)) {
          il2cpp::Object* reference = nullptr;
          std::memcpy(&reference, data, sizeof(reference));
          value = BattleStatsProbeDump(reference, depth - 1);
        } else {
          value = "(" + BattleStatsProbeTypeName(field->type) + ")";
        }
      }
      text += std::format("{}{}={}", first ? "" : ", ", field->name, value);
      first = false;
    }
  }
  text += "}";
  return text.size() > 6000 ? text.substr(0, 6000) + " ..." : text;
}

// The parameterless instance getters of simple types (see BattleStatsProbeSimple), nearest class first. Cached per
// class.
const std::vector<const MethodInfo*>& BattleStatsProbeGetters(Il2CppClass* klass)
{
  static auto& cache = *new std::map<Il2CppClass*, std::vector<const MethodInfo*>>;
  if (auto found = cache.find(klass); found != cache.end())
    return found->second;
  std::vector<const MethodInfo*> getters;
  std::set<std::string>          seen;
  for (auto* base = klass; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(base, &iter)) {
      if (method->parameters_count != 0 || (method->flags & (METHOD_ATTRIBUTE_STATIC | METHOD_ATTRIBUTE_ABSTRACT))
          || !method->methodPointer || std::strncmp(method->name, "get_", 4) != 0 || !method->return_type)
        continue;
      const auto  kind  = method->return_type->type;
      auto*       type  = il2cpp_class_from_type(method->return_type);
      const bool simple = kind == IL2CPP_TYPE_STRING || kind == IL2CPP_TYPE_BOOLEAN
                          || (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_R8)
                          || (kind == IL2CPP_TYPE_VALUETYPE && type
                              && (il2cpp_class_is_enum(type) || il2cpp::ClassName(type) == "System.DateTime"));
      if (simple && seen.insert(method->name).second)
        getters.push_back(method);
    }
  }
  return cache[klass] = std::move(getters);
}

// A simple property's value as text: "null" for a null result.
std::string BattleStatsProbeValue(il2cpp::Object* object, const MethodInfo* getter)
{
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  if (!result)
    return "null";
  const bool  reference = getter->return_type->type == IL2CPP_TYPE_STRING;
  const void* data      = reference ? static_cast<const void*>(&result) : il2cpp_object_unbox(result);
  return BattleStatsProbeSimple(getter->return_type, data);
}

// A header's ID property as text, empty when it has none.
std::string BattleStatsProbeId(il2cpp::Object* header)
{
  for (const auto* getter : BattleStatsProbeGetters(header->klass))
    if (std::string_view(getter->name) == "get_ID")
      return BattleStatsProbeValue(header, getter);
  return {};
}

// Every simple property's value, "Name value" each.
std::string BattleStatsProbeProperties(il2cpp::Object* object)
{
  if (battle_stats_probe_classes.insert(object->klass).second) {
    std::string names;
    for (const auto* getter : BattleStatsProbeGetters(object->klass))
      names += std::format(" {}:{}", getter->name + 4, BattleStatsProbeTypeName(getter->return_type));
    spdlog::info("[BattleStatsProbe] properties of {}:{}", il2cpp::ClassName(object->klass), names);
  }
  std::string text;
  for (const auto* getter : BattleStatsProbeGetters(object->klass))
    text += std::format("{}{} {}", text.empty() ? "" : ", ", getter->name + 4, BattleStatsProbeValue(object, getter));
  return text;
}

// --- Battles ---

// The game's BattleResultsManager: its singleton instance, or the scene's one. Looked for at most every 30 s.
BattleResultsManager* BattleStatsProbeManager()
{
  if (auto* held = battle_stats_probe_manager.Get<BattleResultsManager>())
    return held;
  if (BattleStatsProbeClock::now() - battle_stats_probe_searched < std::chrono::seconds(30))
    return nullptr;
  battle_stats_probe_searched = BattleStatsProbeClock::now();
  std::string how   = "not found";
  auto*       klass = BattleResultsManager::Class::Raw();
  // A missing static field reads as null; the library logs it once.
  auto* manager = BattleResultsManager::Class::Field<"s_instance", BattleResultsManager*>();
  if (manager)
    how = "s_instance";
  using UnityObjectClass = il2cpp::Class<"UnityEngine.CoreModule", "UnityEngine", "Object">;
  if (!manager && klass && UnityObjectClass::Raw() && il2cpp_class_is_assignable_from(UnityObjectClass::Raw(), klass)) {
    manager = unity::FindObject<BattleResultsManager>();
    how     = manager ? "FindObjectOfType" : "FindObjectOfType (none)";
  }
  if (how != battle_stats_probe_found) {
    battle_stats_probe_found = how;
    spdlog::info("[BattleStatsProbe] battle results manager: {}", how);
  }
  if (manager)
    battle_stats_probe_manager = il2cpp::GcHandle::Strong(manager);
  return manager;
}

// The items of a returned array, List<T> or other list with Count and an indexer.
std::vector<il2cpp::Object*> BattleStatsProbeItems(il2cpp::Object* collection)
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

void BattleStatsProbeBattles()
{
  auto* manager = BattleStatsProbeManager();
  auto* service = manager ? BattleStatsProbeRef(manager, "_cachedService") : nullptr;
  if (!service)
    return;
  if (!battle_stats_probe_described) {
    battle_stats_probe_described = true;
    spdlog::info("[BattleStatsProbe] service {}", BattleStatsProbeProperties(service));
  }

  // The last raid on the own station, or by the player: the property's type is not known, so it is read boxed.
  if (const auto* getter = il2cpp_class_get_method_from_name(service->klass, "get_LastRaidedInfo", 0)) {
    auto* boxed  = static_cast<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(getter, service, nullptr));
    auto  raided = BattleStatsProbeTypeName(getter->return_type) + " " + BattleStatsProbeDump(boxed, 2);
    if (raided != battle_stats_probe_raided) {
      battle_stats_probe_raided = raided;
      spdlog::info("[BattleStatsProbe] LastRaidedInfo: {}", raided);
    }
  }

  auto*      list    = service->Call<"GetBattleReportHeaders", il2cpp::Object*>();
  const auto headers = BattleStatsProbeItems(list);
  const bool first   = battle_stats_probe_seen.empty();
  if (first)
    spdlog::info("[BattleStatsProbe] {} battle report headers in a {}", headers.size(),
                 list ? il2cpp::ClassName(list->klass) : std::string("null"));
  size_t newer = 0;
  battle_stats_probe_ids.clear();
  for (auto* header : headers) {
    const auto id = BattleStatsProbeId(header);
    battle_stats_probe_ids.push_back(id);
    if (id.empty() || !battle_stats_probe_seen.insert(id).second)
      continue;
    ++newer;
    spdlog::info("[BattleStatsProbe] {} header {}; player fleet {}; enemy fleet {}", first ? "kept" : "new",
                 BattleStatsProbeProperties(header),
                 BattleStatsProbeDump(BattleStatsProbeRef(header, "_playerFleetSummary"), 2),
                 BattleStatsProbeDump(BattleStatsProbeRef(header, "_enemyFleetSummary"), 2));
  }
  if (!first && newer)
    spdlog::info("[BattleStatsProbe] {} new, {} headers kept", newer, headers.size());
}

// The reports the game has fetched, as the inbox opened them: each once. The game seems to keep only the last one.
void BattleStatsProbeReports()
{
  auto* manager = battle_stats_probe_manager.Get<BattleResultsManager>();
  if (!manager)
    return;
  for (const auto& id : battle_stats_probe_ids) {
    if (id.empty() || battle_stats_probe_reports.contains(id))
      continue;
    int64_t number = 0;
    if (std::from_chars(id.data(), id.data() + id.size(), number).ec != std::errc{})
      continue;
    auto* report = manager->Report(number);
    if (!report)
      continue;
    battle_stats_probe_reports.insert(id);
    spdlog::info("[BattleStatsProbe] report {}: {}", id, BattleStatsProbeDump(report, 3));
    for (const char* name : {"_resourcesTransferred", "_destroyedUnits", "_extrapolatedResources"})
      spdlog::info("[BattleStatsProbe] report {} {}: {}", id, name,
                   BattleStatsProbeDump(BattleStatsProbeRef(report, name), 4));
  }
}

// --- The profile ---

// The active texts and buttons below `transform`, with their boxes in `space`, a few levels deep.
void BattleStatsProbeLayout(unity::Transform* transform, unity::Transform* space, int32_t depth, bool texts,
                            std::string& out, int32_t& lines)
{
  auto* object = transform ? transform->gameObject() : nullptr;
  if (!object || !object->activeInHierarchy() || lines >= 150)
    return;
  auto* text   = object->GetComponent<unity::TMP_Text>();
  auto* button = object->GetComponent<unity::Selectable>();
  auto* rect   = transform->As<unity::RectTransform>();
  if ((text || button) && rect) {
    const auto box = rect->RectIn(space);
    const std::string indent(static_cast<size_t>(depth) * 2, ' ');
    out += std::format("\n  {}{} [{}] at {:.0f},{:.0f} size {:.0f}x{:.0f}", indent, object->Name(),
                       button ? "button" : "text", box.x, box.y, box.width, box.height);
    if (text && texts)
      out += " \"" + text->text() + "\"";
    ++lines;
  }
  if (depth < 9)
    for (auto* child : transform->Children())
      BattleStatsProbeLayout(child, space, depth + 1, texts, out, lines);
}

void BattleStatsProbeProfiles()
{
  BattleStatsProbeProfile* view = nullptr;
  for (auto* instance : unity::Instances<BattleStatsProbeProfile>())
    if (unity::Alive(instance))
      view = instance;
  const bool open = view != nullptr;
  if (open == battle_stats_probe_profile_open)
    return;
  battle_stats_probe_profile_open = open;
  if (!open)
    return;

  // The avatar and title edit buttons show only on the own profile.
  auto shows = [&](const char* name) {
    auto* button = static_cast<unity::Component*>(BattleStatsProbeRef(view, name));
    auto* object = unity::Alive(button) ? button->gameObject() : nullptr;
    return object && object->activeInHierarchy();
  };
  const bool avatar = shows("_avatarEditButton");
  const bool title  = shows("_playerTitleEditButton");
  const bool own    = avatar;
  spdlog::info("[BattleStatsProbe] profile opened, {} (avatar edit button {}, title edit button {}): {}",
               own ? "own" : "another player's", avatar ? "shows" : "hidden", title ? "shows" : "hidden",
               BattleStatsProbeDump(view, 1));

  // The view's parents up to the canvas; the title bar is expected a few levels up, beside the view.
  auto*       transform = view->As<unity::Component>()->transform();
  std::string chain;
  for (int32_t depth = 0; transform && depth < 10; ++depth, transform = transform->parent()) {
    auto* object = transform->gameObject();
    chain += (chain.empty() ? "" : " < ") + (object ? object->Name() : std::string("?"));
  }
  spdlog::info("[BattleStatsProbe] profile parents: {}", chain);

  // Boxes in the profile's own space; the walk starts at its frame, one level up, where a title bar is expected.
  auto* own_transform = view->As<unity::Component>()->transform();
  auto* space         = own_transform ? own_transform->As<unity::RectTransform>() : nullptr;
  if (!space) {
    spdlog::info("[BattleStatsProbe] profile layout: the view has no RectTransform");
    return;
  }
  const auto screen = space->rect();
  auto*      root   = own_transform->parent() ? own_transform->parent() : own_transform;
  std::string layout;
  int32_t     lines = 0;
  BattleStatsProbeLayout(root, space, 0, own, layout, lines);
  spdlog::info("[BattleStatsProbe] profile layout below {} (screen {:.0f},{:.0f} size {:.0f}x{:.0f}):{}",
               root && root->gameObject() ? root->gameObject()->Name() : std::string("?"), screen.x, screen.y,
               screen.width, screen.height, layout.empty() ? std::string(" nothing") : layout);
}

void BattleStatsProbeFrame()
{
  const auto now = BattleStatsProbeClock::now();
  if (now - battle_stats_probe_profile_last >= std::chrono::seconds(1)) {
    battle_stats_probe_profile_last = now;
    BattleStatsProbeProfiles();
  }
  if (now - battle_stats_probe_reports_last >= std::chrono::seconds(2)) {
    battle_stats_probe_reports_last = now;
    BattleStatsProbeReports();
  }
  if (now - battle_stats_probe_last < std::chrono::seconds(10))
    return;
  battle_stats_probe_last = now;
  BattleStatsProbeBattles();
}

void BattleStatsProbeReset()
{
  battle_stats_probe_manager       = il2cpp::GcHandle{};
  battle_stats_probe_described     = false;
  battle_stats_probe_profile_open  = false;
  battle_stats_probe_searched      = {};
  battle_stats_probe_seen.clear();
  battle_stats_probe_reports.clear();
  battle_stats_probe_ids.clear();
}

bool InstallBattleStatsProbe()
{
  // Shown and hidden with the profile, so an instance is found only while a profile is open.
  unity::Track<BattleStatsProbeProfile>("AboutToShow", "AboutToHide");
  return true;
}
} // namespace

const Feature kBattleStatsProbe{"BattleStatsProbe", nullptr, InstallBattleStatsProbe, BattleStatsProbeFrame,
                                BattleStatsProbeReset};
