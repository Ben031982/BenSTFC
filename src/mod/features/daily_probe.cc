// Temporary read test for the daily goal chests (the milestone row above the daily goals), for a later reminder
// before the daily reset. Log only, no hooks. Once a minute it asks the game's TournamentManager for its events
// (TryGetTournaments) and its daily missions (TryGetDailies, both values of the flag) and logs:
//   - once per class: every instance property's name and type, so the chest row's fields can be found by name;
//   - per item: every number, flag, enum and text property, when one changed apart from time values.
// The first pass also logs how the manager is reached and the signatures of its daily lookups.
// Remove before Release 2.

#include "features/features.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
struct DailyProbeManager : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Tournaments", "TournamentManager">;
};

using DailyProbeClock = std::chrono::steady_clock;

DailyProbeClock::time_point daily_probe_last{};
bool                        daily_probe_described = false;
std::string                 daily_probe_found;
auto&                       daily_probe_outcomes = *new std::map<std::string, std::string>;
auto&                       daily_probe_logged   = *new std::map<std::string, std::string>;
auto&                       daily_probe_classes  = *new std::set<Il2CppClass*>;
auto& daily_probe_getters = *new std::map<Il2CppClass*, std::vector<const MethodInfo*>>;

// "A : B : C", the class and its parents.
std::string DailyProbeParents(Il2CppClass* klass)
{
  std::string chain;
  for (int depth = 0; klass && depth < 8; ++depth, klass = il2cpp_class_get_parent(klass))
    chain += (chain.empty() ? "" : " : ") + il2cpp::ClassName(klass);
  return chain;
}

std::string DailyProbeTypeName(const Il2CppType* type)
{
  char*       name = type ? il2cpp_type_get_name(type) : nullptr;
  std::string text = name ? name : "?";
  if (name)
    il2cpp_free(name);
  return text;
}

// "bool TryGetDailies(A, B, C)" from the method's metadata.
std::string DailyProbeSignature(const il2cpp::Method& method)
{
  const auto* info = method.Info();
  if (!info)
    return "missing";
  std::string params;
  for (uint8_t index = 0; index < info->parameters_count; ++index)
    params += (index ? ", " : "") + DailyProbeTypeName(info->parameters[index]);
  return DailyProbeTypeName(info->return_type) + " " + info->name + "(" + params + ")";
}

void DailyProbeDescribe()
{
  daily_probe_described = true;
  spdlog::info("[DailyProbe] manager class: {}", DailyProbeParents(DailyProbeManager::Class::Raw()));
  spdlog::info("[DailyProbe] {}", DailyProbeSignature(DailyProbeManager::Class::Method("TryGetDailies", 3)));
  spdlog::info("[DailyProbe] {}", DailyProbeSignature(DailyProbeManager::Class::Method("TryGetTournaments", 2)));
  spdlog::info("[DailyProbe] {}",
               DailyProbeSignature(DailyProbeManager::Class::Method("GetClaimableMilestonesCategoryByIdCount", 1)));
}

// The game's TournamentManager: the MonoSingleton's instance, or else the scene's one.
DailyProbeManager* DailyProbeFind()
{
  std::string how = "not found";
  DailyProbeManager* manager = nullptr;
  // A missing static field reads as null; the library logs it once.
  if ((manager = DailyProbeManager::Class::Field<"s_instance", DailyProbeManager*>()))
    how = "MonoSingleton s_instance";
  using UnityObjectClass = il2cpp::Class<"UnityEngine.CoreModule", "UnityEngine", "Object">;
  if (!manager && DailyProbeManager::Class::Raw() && UnityObjectClass::Raw()
      && il2cpp_class_is_assignable_from(UnityObjectClass::Raw(), DailyProbeManager::Class::Raw())) {
    manager = unity::FindObject<DailyProbeManager>();
    how     = manager ? "FindObjectOfType" : "FindObjectOfType (none)";
  }
  if (how != daily_probe_found) {
    daily_probe_found = how;
    spdlog::info("[DailyProbe] manager: {}", how);
  }
  return manager;
}

// --- Reading any game object through its property getters ---

// The instance getters (get_X without parameters) of the class and its parents, nearest first, an overridden one
// only once. Cached per class.
const std::vector<const MethodInfo*>& DailyProbeGetters(Il2CppClass* klass)
{
  if (auto found = daily_probe_getters.find(klass); found != daily_probe_getters.end())
    return found->second;
  std::vector<const MethodInfo*> getters;
  std::set<std::string>          seen;
  for (auto* base = klass; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(base, &iter)) {
      // An abstract getter has no code to call; the class's own override comes first.
      if (method->parameters_count != 0 || (method->flags & (METHOD_ATTRIBUTE_STATIC | METHOD_ATTRIBUTE_ABSTRACT))
          || !method->methodPointer || std::strncmp(method->name, "get_", 4) != 0)
        continue;
      if (seen.insert(method->name).second)
        getters.push_back(method);
    }
  }
  return daily_probe_getters[klass] = std::move(getters);
}

// Logs every property's name and type once per class.
void DailyProbeDescribeClass(Il2CppClass* klass)
{
  if (!klass || !daily_probe_classes.insert(klass).second)
    return;
  std::string text;
  for (const auto* getter : DailyProbeGetters(klass))
    text += "\n  " + std::string(getter->name + 4) + ": " + DailyProbeTypeName(getter->return_type);
  spdlog::info("[DailyProbe] properties of {}:{}", DailyProbeParents(klass), text.empty() ? std::string(" none") : text);
}

// A property's value as text when it is a number, flag, enum or string; empty for every other type, which is not
// called. A getter that throws is logged once by the library and reads as null.
std::string DailyProbeValue(il2cpp::Object* object, const MethodInfo* getter)
{
  const auto* type = getter->return_type;
  if (!type || type->byref)
    return {};
  auto*      klass  = il2cpp_class_from_type(type);
  const auto kind   = type->type;
  const bool text   = kind == IL2CPP_TYPE_STRING;
  const bool flag   = kind == IL2CPP_TYPE_BOOLEAN;
  const bool number = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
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

// Time values change every minute; they are logged but do not count as a change.
bool DailyProbeIsTime(std::string_view name)
{
  for (const char* part : {"Time", "Remaining", "Second", "Left", "Expir", "Duration", "Tick", "Date"})
    if (name.find(part) != std::string_view::npos)
      return true;
  return false;
}

// Logs each item's properties when one changed apart from time values. `label` names the source.
void DailyProbeLog(const std::string& label, const std::vector<il2cpp::Object*>& items)
{
  for (size_t index = 0; index < items.size(); ++index) {
    auto* item = items[index];
    DailyProbeDescribeClass(item->klass);
    std::string line = il2cpp::ClassName(item->klass), state;
    for (const auto* getter : DailyProbeGetters(item->klass)) {
      const auto value = DailyProbeValue(item, getter);
      if (value.empty())
        continue;
      const std::string name = getter->name + 4;
      line += ", " + name + " " + value;
      if (!DailyProbeIsTime(name))
        state += name + "=" + value + ";";
    }
    const auto key = label + " " + std::to_string(index);
    if (daily_probe_logged[key] == state)
      continue;
    daily_probe_logged[key] = state;
    spdlog::info("[DailyProbe] {}: {}", key, line);
  }
}

// The items of a returned List<T>, IList<T> or T[].
std::vector<il2cpp::Object*> DailyProbeItems(il2cpp::Object* collection)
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

void DailyProbeOutcome(const std::string& call, bool found, il2cpp::Object* collection, size_t count)
{
  const auto outcome = std::string(found ? "true" : "false") + ", "
                       + (collection ? il2cpp::ClassName(collection->klass) : std::string("null")) + ", "
                       + std::to_string(count) + " items";
  if (daily_probe_outcomes[call] == outcome)
    return;
  daily_probe_outcomes[call] = outcome;
  spdlog::info("[DailyProbe] {}: {}", call, outcome);
}

// TryGetTournaments(EventCategories[] { Dailymilestone }, out List<ITournament>), as round 2: EventCategories.
// Dailymilestone is 1. The parameters are checked before the call; a managed exception is logged and reads as false.
std::vector<il2cpp::Object*> DailyProbeTournaments(DailyProbeManager* manager)
{
  static const il2cpp::Method method = DailyProbeManager::Class::Method("TryGetTournaments", 2);
  const auto*                 info   = method.Info();
  if (!info || info->parameters_count != 2
      || DailyProbeTypeName(info->parameters[0]) != "Digit.PrimePlatform.Models.EventCategories[]")
    return {};
  auto*      array_class = il2cpp_class_from_type(info->parameters[0]);
  auto*      element     = array_class ? array_class->element_class : nullptr;
  uint32_t   alignment   = 0;
  const auto size        = element ? il2cpp_class_value_size(element, &alignment) : 0;
  auto*      array       = element ? il2cpp::Array<uint8_t>::New(element, 1) : nullptr;
  if (!array || size <= 0 || size > 8)
    return {};
  const int64_t milestone = 1;
  std::memcpy(array->data(), &milestone, static_cast<size_t>(size));

  il2cpp::Object* list   = nullptr;
  void*           args[] = {array, &list};
  auto*           result = il2cpp::detail::InvokeBoxed(info, manager, args);
  const bool      found  = result && *static_cast<bool*>(il2cpp_object_unbox(result));
  auto            items  = DailyProbeItems(list);
  DailyProbeOutcome("TryGetTournaments(Dailymilestone)", found, list, items.size());
  return items;
}

// TryGetDailies(EventCategories.Dailymilestone, out IList<IMission>, flag). The flag's meaning is not known, so both
// values are asked. The enum is passed by value; its first bytes hold 1 on a little-endian machine.
std::vector<il2cpp::Object*> DailyProbeDailies(DailyProbeManager* manager, bool flag)
{
  static const il2cpp::Method method = DailyProbeManager::Class::Method("TryGetDailies", 3);
  const auto*                 info   = method.Info();
  if (!info || info->parameters_count != 3
      || DailyProbeTypeName(info->parameters[0]) != "Digit.PrimePlatform.Models.EventCategories"
      || DailyProbeTypeName(info->parameters[2]) != "System.Boolean")
    return {};
  int64_t         category = 1;
  bool            argument = flag;
  il2cpp::Object* list     = nullptr;
  void*           args[]   = {&category, &list, &argument};
  auto*           result   = il2cpp::detail::InvokeBoxed(info, manager, args);
  const bool      found    = result && *static_cast<bool*>(il2cpp_object_unbox(result));
  auto            items    = DailyProbeItems(list);
  DailyProbeOutcome(std::string("TryGetDailies(Dailymilestone, ") + (flag ? "true" : "false") + ")", found, list,
                    items.size());
  return items;
}

void DailyProbeFrame()
{
  if (DailyProbeClock::now() - daily_probe_last < std::chrono::minutes(1))
    return;
  daily_probe_last = DailyProbeClock::now();
  if (!daily_probe_described)
    DailyProbeDescribe();

  auto* manager = DailyProbeFind();
  if (!manager)
    return;
  DailyProbeLog("tournament", DailyProbeTournaments(manager));
  DailyProbeLog("daily (false)", DailyProbeDailies(manager, false));
  DailyProbeLog("daily (true)", DailyProbeDailies(manager, true));
}
} // namespace

const Feature kDailyProbe{"DailyProbe", nullptr, nullptr, DailyProbeFrame};
