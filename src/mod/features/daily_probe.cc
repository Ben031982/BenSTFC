// Temporary read test for the daily goal chests (the milestone row above the daily goals), for a later reminder
// before the daily reset. Log only, no hooks: once a minute it looks for the game's TournamentManager, reads its
// event cache, and logs every daily milestone event's points, reached and claimed chest and time left, only when
// something changed. The first pass also logs how the manager is reached and the signatures of its daily lookups.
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
std::vector<il2cpp::Object*> DailyProbeEvents(DailyProbeManager* manager)
{
  std::vector<il2cpp::Object*> events;
  auto*      cache = manager->Field<"_eventsCache", il2cpp::Object*>();
  const auto type  = cache ? il2cpp::ClassName(cache->klass) : std::string("null");
  if (type != daily_probe_cache) {
    daily_probe_cache = type;
    spdlog::info("[DailyProbe] _eventsCache: {}", cache ? DailyProbeParents(cache->klass) : type);
  }
  if (!cache)
    return events;
  if (type.find("List") != std::string::npos) {
    for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::List<il2cpp::Object*>*>(cache)))
      if (item)
        events.push_back(item);
  } else if (type.find("Dictionary") != std::string::npos) {
    // .NET names the fields _entries and _count, older Mono class libraries entries and count.
    auto* raw   = cache->Field<"_entries", il2cpp::Object*>();
    auto  count = cache->Field<"_count", int32_t>();
    if (!raw) {
      raw   = cache->Field<"entries", il2cpp::Object*>();
      count = cache->Field<"count", int32_t>();
    }
    auto*            entries = reinterpret_cast<il2cpp::Array<uint8_t>*>(raw);
    constexpr size_t kStride = 24, kValue = 16;
    for (int32_t index = 0; entries && index < count; ++index) {
      const auto offset = static_cast<size_t>(index) * kStride + kValue;
      if (offset + sizeof(void*) > entries->size() * kStride)
        break;
      il2cpp::Object* value = nullptr;
      std::memcpy(&value, entries->data() + offset, sizeof(value));
      if (value)
        events.push_back(value);
    }
  }
  return events;
}

std::string DailyProbeLine(il2cpp::Object* event)
{
  const auto flag = [&](bool value) { return value ? "yes" : "no"; };
  std::string line = il2cpp::ClassName(event->klass);
  line += " points " + std::to_string(event->Get<"PointsAccumulated", int64_t>());
  line += ", chest reached " + std::to_string(event->Get<"MilestoneIndex", int32_t>());
  line += " of " + std::to_string(event->Get<"MaxMilestoneIndex", int32_t>());
  line += ", last claimed " + std::to_string(event->Get<"LastClaimedRewardIndex", int32_t>());
  line += std::string(", reward claimable ") + flag(event->Get<"IsRewardClaimable", bool>());
  line += std::string(", can claim ") + flag(event->Get<"CanClaim", bool>());
  line += std::string(", complete ") + flag(event->Get<"IsComplete", bool>());
  auto* timer = event->Get<"Timer", il2cpp::Object*>();
  if (timer && timer->HasMethod<unity::TimeSpan()>("get_RemainingTime")) {
    const auto seconds = timer->Get<"RemainingTime", unity::TimeSpan>().ticks / 10'000'000;
    line += ", reset in " + std::to_string(seconds / 3600) + " h " + std::to_string(seconds / 60 % 60) + " min";
  } else {
    line += ", timer " + (timer ? il2cpp::ClassName(timer->klass) : std::string("null"));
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
  const auto events    = DailyProbeEvents(manager);
  int32_t    dailies   = 0;
  std::string milestones;
  for (auto* event : events) {
    if (event->Get<"IsDailyGoalsEvent", bool>())
      ++dailies;
    if (event->Get<"IsDailyMilestone", bool>())
      milestones += "\n  " + DailyProbeLine(event);
  }
  auto summary = std::to_string(events.size()) + " events, " + std::to_string(dailies) + " daily goals, daily milestone:"
                 + (milestones.empty() ? std::string(" none") : milestones);
  if (summary == daily_probe_logged)
    return;
  daily_probe_logged = summary;
  spdlog::info("[DailyProbe] {}", summary);
}
} // namespace

const Feature kDailyProbe{"DailyProbe", nullptr, nullptr, DailyProbeFrame};
