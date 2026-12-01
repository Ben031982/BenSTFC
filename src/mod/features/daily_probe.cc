// Temporary read test for the daily goal chests (the milestone row above the daily goals), for a later reminder
// before the daily reset. Log only, no hooks: once a minute it asks the game's TournamentManager for the daily
// milestone event and logs its points, reached and claimed chest and time left, only when the chest state changed. The first pass also logs how the manager is reached and the signatures of its daily lookups.
// Remove before Release 2.

#include "features/features.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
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
std::string                 daily_probe_cache;
std::string                 daily_probe_logged;

// "A : B : C", the class and its parents.
std::string DailyProbeParents(Il2CppClass* klass)
{
  std::string chain;
  for (int depth = 0; klass && depth < 8; ++depth, klass = il2cpp_class_get_parent(klass))
    chain += (chain.empty() ? "" : " : ") + il2cpp::ClassName(klass);
  return chain;
}

// "bool TryGetDailies(A, B, C)" from the method's metadata.
std::string DailyProbeSignature(const il2cpp::Method& method)
{
  const auto* info = method.Info();
  if (!info)
    return "missing";
  const auto type_name = [](const Il2CppType* type) {
    char* name = type ? il2cpp_type_get_name(type) : nullptr;
    std::string text = name ? name : "?";
    if (name)
      il2cpp_free(name);
    return text;
  };
  std::string params;
  for (uint8_t index = 0; index < info->parameters_count; ++index)
    params += (index ? ", " : "") + type_name(info->parameters[index]);
  return type_name(info->return_type) + " " + info->name + "(" + params + ")";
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

// The events in the manager's cache: a list read through its indexer, a dictionary through its entries. A dictionary
// entry with a reference value and a key of at most 8 bytes is {int hash; int next; key; value}: 24 bytes, the value
// at 16. Freed entries hold a null value.
// Asks the game itself for the daily milestone event, as the missions screen does:
// TryGetTournaments(EventCategories[] { Dailymilestone }, out List<ITournament>). EventCategories.Dailymilestone is 1
// (the enum's second value). The parameters are checked before the call; a managed exception is logged and returns
// null. The call's outcome is logged when it changes.
std::vector<il2cpp::Object*> DailyProbeMilestones(DailyProbeManager* manager)
{
  std::vector<il2cpp::Object*> events;
  static const il2cpp::Method method = DailyProbeManager::Class::Method("TryGetTournaments", 2);
  const auto*                 info   = method.Info();
  const auto type_name = [](const Il2CppType* type) {
    char*       name = type ? il2cpp_type_get_name(type) : nullptr;
    std::string text = name ? name : "?";
    if (name)
      il2cpp_free(name);
    return text;
  };
  if (!info || info->parameters_count != 2
      || type_name(info->parameters[0]) != "Digit.PrimePlatform.Models.EventCategories[]")
    return events;
  auto*    array_class = il2cpp_class_from_type(info->parameters[0]);
  auto*    element     = array_class ? array_class->element_class : nullptr;
  uint32_t alignment   = 0;
  const auto size      = element ? il2cpp_class_value_size(element, &alignment) : 0;
  auto*      array     = element ? il2cpp::Array<uint8_t>::New(element, 1) : nullptr;
  if (!array || size == 0 || size > 8)
    return events;
  const int64_t milestone = 1;
  std::memcpy(array->data(), &milestone, size);

  Il2CppObject* list   = nullptr;
  void*         args[] = {array, &list};
  auto*         result = il2cpp::detail::InvokeBoxed(info, manager, args);
  const bool    found  = result && *static_cast<bool*>(il2cpp_object_unbox(result));
  for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::List<il2cpp::Object*>*>(list)))
    if (item)
      events.push_back(item);
  const auto outcome = std::string(found ? "true" : "false") + ", list "
                       + (list ? il2cpp::ClassName(list->klass) : std::string("null")) + ", "
                       + std::to_string(events.size()) + " events";
  if (outcome != daily_probe_cache) {
    daily_probe_cache = outcome;
    spdlog::info("[DailyProbe] TryGetTournaments(Dailymilestone): {}", outcome);
  }
  return events;
}

// A getter's value as text, whichever of 64-bit, 32-bit or bool it returns; "?" when it has none of them.
template <il2cpp::Name N> std::string DailyProbeGet(il2cpp::Object* event)
{
  const auto getter = "get_" + std::string(N.View());
  if (event->HasMethod<int64_t()>(getter))
    return std::to_string(event->Get<N, int64_t>());
  if (event->HasMethod<int32_t()>(getter))
    return std::to_string(event->Get<N, int32_t>());
  if (event->HasMethod<bool()>(getter))
    return event->Get<N, bool>() ? "yes" : "no";
  return "?";
}

// The event's chest state; `timer` gets the time to the reset, kept out of the state so it does not log every minute.
std::string DailyProbeLine(il2cpp::Object* event, std::string& timer_text)
{
  std::string line = il2cpp::ClassName(event->klass);
  line += " points " + DailyProbeGet<"PointsAccumulated">(event);
  line += ", chest reached " + DailyProbeGet<"MilestoneIndex">(event);
  line += " of " + DailyProbeGet<"MaxMilestoneIndex">(event);
  line += ", last claimed " + DailyProbeGet<"LastClaimedRewardIndex">(event);
  line += ", reward claimable " + DailyProbeGet<"IsRewardClaimable">(event);
  line += ", can claim " + DailyProbeGet<"CanClaim">(event);
  line += ", claimable " + DailyProbeGet<"IsClaimable">(event);
  line += ", complete " + DailyProbeGet<"IsComplete">(event);
  line += ", daily milestone " + DailyProbeGet<"IsDailyMilestone">(event);
  auto* timer = event->HasMethod<il2cpp::Object*()>("get_Timer") ? event->Get<"Timer", il2cpp::Object*>() : nullptr;
  if (timer && timer->HasMethod<unity::TimeSpan()>("get_RemainingTime")) {
    const auto seconds = timer->Get<"RemainingTime", unity::TimeSpan>().ticks / 10'000'000;
    timer_text += " reset in " + std::to_string(seconds / 3600) + " h " + std::to_string(seconds / 60 % 60) + " min;";
  } else {
    timer_text += " timer " + (timer ? il2cpp::ClassName(timer->klass) : std::string("null")) + ";";
  }
  return line;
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
  std::string state, timers;
  for (auto* event : DailyProbeMilestones(manager))
    state += "\n  " + DailyProbeLine(event, timers);
  if (state.empty() || state == daily_probe_logged)
    return;
  daily_probe_logged = state;
  spdlog::info("[DailyProbe] daily milestone (time to reset:{}){}", timers, state);
}
} // namespace

const Feature kDailyProbe{"DailyProbe", nullptr, nullptr, DailyProbeFrame};
