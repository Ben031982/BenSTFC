// Temporary read test for the battle statistics (Kampf-Statistik), log only, kept for the raid loot decision.
// Round 3: rounds 1 and 2 found what the headers and the profile hold, so the line per battle and the profile
// layout are gone. It logs:
//   - every 2 s, the report the game has fetched (the last one opened in the inbox), once: its fields three levels
//     deep, then its transferred resources, destroyed units and extrapolated resources on their own;
//   - the service's LastRaidedInfo when it changes.
// Every 10 s it reads the battle report headers' IDs to find the reports. Nothing is fetched, sent or changed.
// Remove with the Kampf-Statistik's raid loot, before Release 2.

#include "features/features.h"

#include "game/battle.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>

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
using BattleStatsProbeClock = std::chrono::steady_clock;

BattleStatsProbeClock::time_point battle_stats_probe_last{};
BattleStatsProbeClock::time_point battle_stats_probe_searched{};
BattleStatsProbeClock::time_point battle_stats_probe_reports_last{};
auto&       battle_stats_probe_manager = *new il2cpp::GcHandle;
std::string battle_stats_probe_found, battle_stats_probe_raided;
auto&       battle_stats_probe_reports = *new std::set<std::string>;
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

// The service's LastRaidedInfo when it changes, and the IDs of the headers the game keeps.
void BattleStatsProbeBattles()
{
  auto* manager = BattleStatsProbeManager();
  auto* service = manager ? BattleStatsProbeRef(manager, "_cachedService") : nullptr;
  if (!service)
    return;

  // The last raid on the own station, or by the player: the property's type is not known, so it is read boxed.
  if (const auto* getter = il2cpp_class_get_method_from_name(service->klass, "get_LastRaidedInfo", 0)) {
    auto* boxed  = static_cast<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(getter, service, nullptr));
    auto  raided = BattleStatsProbeTypeName(getter->return_type) + " " + BattleStatsProbeDump(boxed, 2);
    if (raided != battle_stats_probe_raided) {
      battle_stats_probe_raided = raided;
      spdlog::info("[BattleStatsProbe] LastRaidedInfo: {}", raided);
    }
  }

  battle_stats_probe_ids.clear();
  for (auto* header : BattleStatsProbeItems(service->Call<"GetBattleReportHeaders", il2cpp::Object*>()))
    battle_stats_probe_ids.push_back(BattleStatsProbeId(header));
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

void BattleStatsProbeFrame()
{
  const auto now = BattleStatsProbeClock::now();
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
  battle_stats_probe_searched      = {};
  battle_stats_probe_reports.clear();
  battle_stats_probe_ids.clear();
}

} // namespace

const Feature kBattleStatsProbe{"BattleStatsProbe", nullptr, nullptr, BattleStatsProbeFrame, BattleStatsProbeReset};
