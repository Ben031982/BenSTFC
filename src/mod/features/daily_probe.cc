// Temporary read test for the daily goal chests (the milestone row above the daily goals), for a later reminder
// before the daily reset. Log only. Round 4: round 3 asked for EventCategories value 1, which is Dailygoals, the
// single daily tasks; the chests are expected under Dailymilestone. Once a minute it asks the game's
// TournamentManager and logs:
//   - once: the EventCategories values by name, and the signatures of the daily lookups;
//   - Dailygoals: only how many tasks the game returns;
//   - Dailymilestone (TryGetTournaments and TryGetDailies): per item every number, flag, enum and text property, when
//     one changed apart from time values, and how many milestones of the item are claimable;
//   - every 5 s while the daily goals screen shows its chests (MissionDailyMilestoneWidget): each chest's bound data;
//   - round 5: the chest row in one line (points, last claimed chest, claimable flags) with the time values of its
//     timers, for the time to the daily reset, when one of them changes and at least once an hour.
// The lookups start 90 s after the game does, when the TournamentManager no longer throws. Remove before Release 2.

#include "features/features.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/tracker.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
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
// One chest of the daily goals milestone row, while it is bound to its data.
struct DailyProbeChestWidget : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Missions", "MissionDailyMilestoneWidget">;
};

using DailyProbeClock = std::chrono::steady_clock;

// The game's TournamentManager throws right after the start; the lookups wait as long as daily_reminders.cc does.
constexpr auto              kDailyProbeStartDelay = std::chrono::seconds(90);
DailyProbeClock::time_point daily_probe_first{};
DailyProbeClock::time_point daily_probe_last{};
DailyProbeClock::time_point daily_probe_chests_last{};
bool                        daily_probe_described = false;
std::string                 daily_probe_found;
auto&                       daily_probe_outcomes = *new std::map<std::string, std::string>;
auto&                       daily_probe_logged   = *new std::map<std::string, std::string>;
auto&                       daily_probe_classes  = *new std::set<Il2CppClass*>;
auto& daily_probe_getters = *new std::map<Il2CppClass*, std::vector<const MethodInfo*>>;
auto& daily_probe_rows    = *new std::map<std::string, std::string>;
DailyProbeClock::time_point daily_probe_rows_logged{};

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

// --- EventCategories ---

// The EventCategories value type, as TryGetDailies takes it; null when the method is missing or changed.
Il2CppClass* DailyProbeCategoryClass()
{
  static const il2cpp::Method method = DailyProbeManager::Class::Method("TryGetDailies", 3);
  const auto*                 info   = method.Info();
  if (!info || info->parameters_count != 3
      || DailyProbeTypeName(info->parameters[0]) != "Digit.PrimePlatform.Models.EventCategories")
    return nullptr;
  return il2cpp_class_from_type(info->parameters[0]);
}

// The value of the EventCategories static field `name` (Standard, Dailygoals, Dailymilestone, ...), read from the
// game; `fallback` while the class or the field is missing. All values are logged once.
int64_t DailyProbeCategory(std::string_view name, int64_t fallback)
{
  static auto& values = *new std::map<std::string, int64_t, std::less<>>;
  if (values.empty()) {
    auto* klass = DailyProbeCategoryClass();
    if (!klass)
      return fallback;
    uint32_t    alignment = 0;
    const auto  size      = il2cpp_class_value_size(klass, &alignment);
    std::string text;
    void*       iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
      if (!field->type || !(field->type->attrs & FIELD_ATTRIBUTE_STATIC) || il2cpp_class_from_type(field->type) != klass
          || size <= 0 || size > 8)
        continue;
      uint8_t buffer[16]{};
      il2cpp_field_static_get_value(field, buffer);
      int64_t value = 0;
      std::memcpy(&value, buffer, static_cast<size_t>(size));
      values[field->name] = value;
      text += (text.empty() ? "" : ", ") + std::string(field->name) + "=" + std::to_string(value);
    }
    spdlog::info("[DailyProbe] event categories (value size {}): {}", size, text.empty() ? "none" : text);
    // Read once, also when nothing was found.
    if (values.empty())
      values[""] = 0;
  }
  const auto found = values.find(name);
  return found != values.end() ? found->second : fallback;
}

// The number property `name` of `object` (get_<name>), or nullopt.
std::optional<int64_t> DailyProbeNumber(il2cpp::Object* object, std::string_view name)
{
  for (const auto* getter : DailyProbeGetters(object->klass)) {
    if (name != getter->name + 4)
      continue;
    const auto value = DailyProbeValue(object, getter);
    if (value.empty() || value == "null" || value == "?" || value == "yes" || value == "no" || value[0] == '"')
      return std::nullopt;
    return std::stoll(value);
  }
  return std::nullopt;
}

// A property's value as text (see DailyProbeValue), "?" when `object` has no such getter.
std::string DailyProbeText(il2cpp::Object* object, std::string_view name)
{
  for (const auto* getter : DailyProbeGetters(object->klass))
    if (name == getter->name + 4)
      return DailyProbeValue(object, getter);
  return "?";
}

// The reference property `name` of `object` (get_<name>), or null.
il2cpp::Object* DailyProbeObject(il2cpp::Object* object, std::string_view name)
{
  for (const auto* getter : DailyProbeGetters(object->klass)) {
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

// "5 h 12 min" for seconds, "over" for none left.
std::string DailyProbeSpan(int64_t seconds)
{
  if (seconds <= 0)
    return "over";
  return std::to_string(seconds / 3600) + " h " + std::to_string(seconds / 60 % 60) + " min";
}

// "04.12. 07:00" in local time for unix seconds, "none" for an unset date.
std::string DailyProbeLocal(int64_t unix_seconds)
{
  if (unix_seconds <= 0)
    return "none";
  const auto time = static_cast<std::time_t>(unix_seconds);
  std::tm    local{};
#ifdef _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  char text[32]{};
  std::strftime(text, sizeof(text), "%d.%m. %H:%M", &local);
  return text;
}

// A timer object's time values: each TimeSpan property as time left and each DateTime property in local time.
std::string DailyProbeTimes(il2cpp::Object* timer)
{
  if (!timer)
    return "null";
  std::string text = il2cpp::ClassName(timer->klass);
  for (const auto* getter : DailyProbeGetters(timer->klass)) {
    const auto* type = getter->return_type;
    if (!type || type->byref || type->type != IL2CPP_TYPE_VALUETYPE)
      continue;
    auto*      klass = il2cpp_class_from_type(type);
    const auto name  = klass ? il2cpp::ClassName(klass) : std::string();
    const bool span  = name == "System.TimeSpan";
    if (!span && name != "System.DateTime")
      continue;
    auto* result = il2cpp::detail::InvokeBoxed(getter, timer, nullptr);
    if (!result)
      continue;
    int64_t ticks = 0;
    std::memcpy(&ticks, il2cpp_object_unbox(result), sizeof(ticks));
    // A DateTime keeps its kind in the top two bits; its ticks count from the year 1.
    text += ", " + std::string(getter->name + 4) + " "
            + (span ? DailyProbeSpan(ticks / 10'000'000)
                    : DailyProbeLocal(((ticks & 0x3FFF'FFFF'FFFF'FFFF) - 621'355'968'000'000'000) / 10'000'000));
  }
  return text;
}

// The chest row in one line, with its timers: logged when its points, claims or claimable flags change, and at least
// once an hour for the time to the daily reset.
void DailyProbeChestRow(const std::vector<il2cpp::Object*>& items)
{
  const bool hourly = DailyProbeClock::now() - daily_probe_rows_logged >= std::chrono::hours(1);
  for (auto* item : items) {
    if (DailyProbeText(item, "IsDailyMilestone") != "yes")
      continue;
    const auto id    = DailyProbeText(item, "Id");
    const auto state = "points " + DailyProbeText(item, "PointsAccumulated") + ", last claimed chest index "
                       + DailyProbeText(item, "LastClaimedRewardIndex") + ", reward claimable "
                       + DailyProbeText(item, "IsRewardClaimable") + ", can claim "
                       + DailyProbeText(item, "CanClaim") + ", claimable " + DailyProbeText(item, "IsClaimable")
                       + ", reached " + DailyProbeText(item, "IsReachedMilestone") + ", next chest at "
                       + DailyProbeText(item, "NextRewardScorePosition") + ", last chest at "
                       + DailyProbeText(item, "HighestRewardHighScorePosition");
    if (!hourly && daily_probe_rows[id] == state)
      continue;
    daily_probe_rows[id]    = state;
    daily_probe_rows_logged = DailyProbeClock::now();
    spdlog::info("[DailyProbe] chest row {}: {}; Timer {}; ExpiryTimer {}", id, state,
                 DailyProbeTimes(DailyProbeObject(item, "Timer")),
                 DailyProbeTimes(DailyProbeObject(item, "ExpiryTimer")));
  }
}

// --- The manager's lookups ---

// TryGetTournaments(EventCategories[] { category }, out List<ITournament>). The parameters are checked before the
// call; a managed exception is logged and reads as false.
std::vector<il2cpp::Object*> DailyProbeTournaments(DailyProbeManager* manager, int64_t category,
                                                   const std::string& label)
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
  std::memcpy(array->data(), &category, static_cast<size_t>(size));

  il2cpp::Object* list   = nullptr;
  void*           args[] = {array, &list};
  auto*           result = il2cpp::detail::InvokeBoxed(info, manager, args);
  const bool      found  = result && *static_cast<bool*>(il2cpp_object_unbox(result));
  auto            items  = DailyProbeItems(list);
  DailyProbeOutcome("TryGetTournaments(" + label + " = " + std::to_string(category) + ")", found, list, items.size());
  return items;
}

// TryGetDailies(category, out IList<IMission>, excludeClosed = false). The value type is passed by value; its first
// bytes hold the value on a little-endian machine.
std::vector<il2cpp::Object*> DailyProbeDailies(DailyProbeManager* manager, int64_t category, const std::string& label)
{
  static const il2cpp::Method method = DailyProbeManager::Class::Method("TryGetDailies", 3);
  const auto*                 info   = method.Info();
  if (!info || info->parameters_count != 3 || !DailyProbeCategoryClass()
      || DailyProbeTypeName(info->parameters[2]) != "System.Boolean")
    return {};
  int64_t         value  = category;
  bool            closed = false;
  il2cpp::Object* list   = nullptr;
  void*           args[] = {&value, &list, &closed};
  auto*           result = il2cpp::detail::InvokeBoxed(info, manager, args);
  const bool      found  = result && *static_cast<bool*>(il2cpp_object_unbox(result));
  auto            items  = DailyProbeItems(list);
  DailyProbeOutcome("TryGetDailies(" + label + " = " + std::to_string(category) + ", false)", found, list,
                    items.size());
  return items;
}

// GetClaimableMilestonesCategoryByIdCount(id) for every item with an Id, logged when it changes.
void DailyProbeClaimable(DailyProbeManager* manager, const std::vector<il2cpp::Object*>& items)
{
  static const il2cpp::Method method = DailyProbeManager::Class::Method("GetClaimableMilestonesCategoryByIdCount", 1);
  const auto*                 info   = method.Info();
  if (!info || info->parameters_count != 1 || DailyProbeTypeName(info->parameters[0]) != "System.Int64")
    return;
  for (auto* item : items) {
    auto id = DailyProbeNumber(item, "Id");
    if (!id)
      id = DailyProbeNumber(item, "EventId");
    if (!id)
      continue;
    int64_t    argument = *id;
    void*      args[]   = {&argument};
    auto*      result   = il2cpp::detail::InvokeBoxed(info, manager, args);
    const auto count    = result ? *static_cast<int32_t*>(il2cpp_object_unbox(result)) : 0;
    DailyProbeOutcome("claimable milestones of " + std::to_string(*id), result != nullptr, nullptr,
                      static_cast<size_t>(count < 0 ? 0 : count));
  }
}

// --- The chests on the daily goals screen ---

// Every 5 s while chests are bound to their data: each chest's data, when it changed.
void DailyProbeChests()
{
  if (DailyProbeClock::now() - daily_probe_chests_last < std::chrono::seconds(5))
    return;
  daily_probe_chests_last = DailyProbeClock::now();
  std::vector<il2cpp::Object*> contexts;
  for (auto* widget : unity::Instances<DailyProbeChestWidget>()) {
    if (!unity::Alive(widget))
      continue;
    if (auto* context = widget->Get<"Context", il2cpp::Object*>())
      contexts.push_back(context);
  }
  if (!contexts.empty())
    DailyProbeLog("chest widget", contexts);
}

void DailyProbeFrame()
{
  DailyProbeChests();
  const auto now = DailyProbeClock::now();
  if (daily_probe_first == DailyProbeClock::time_point{})
    daily_probe_first = now;
  if (now - daily_probe_first < kDailyProbeStartDelay || now - daily_probe_last < std::chrono::minutes(1))
    return;
  daily_probe_last = now;
  if (!daily_probe_described)
    DailyProbeDescribe();

  auto* manager = DailyProbeFind();
  if (!manager)
    return;
  const auto goals     = DailyProbeCategory("Dailygoals", 1);
  const auto milestone = DailyProbeCategory("Dailymilestone", 2);
  DailyProbeTournaments(manager, goals, "Dailygoals");
  const auto tournaments = DailyProbeTournaments(manager, milestone, "Dailymilestone");
  DailyProbeLog("milestone", tournaments);
  DailyProbeChestRow(tournaments);
  DailyProbeClaimable(manager, tournaments);
  const auto dailies = DailyProbeDailies(manager, milestone, "Dailymilestone");
  DailyProbeLog("milestone daily", dailies);
  DailyProbeClaimable(manager, dailies);
}

bool InstallDailyProbe()
{
  // Bound and released with their data, so only the chests on screen are found.
  unity::Track<DailyProbeChestWidget>("OnDidBindContext", "OnAboutToReleaseContext");
  return true;
}
} // namespace

const Feature kDailyProbe{"DailyProbe", nullptr, InstallDailyProbe, DailyProbeFrame};
