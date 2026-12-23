// [ngo] chest_reminder and buff_reminder: Windows notifications before the daily reset while a reached daily chest is
// not claimed, and before a buff the game shows by name ends. Once a minute it reads the daily chest row (the
// TournamentManager's Dailymilestone event: points, last claimed chest, whether one can be claimed, the time to the
// reset) and the active buffs with an end time (BuffService; the name from the buff's localisation id, its value
// filled in). While the daily goals screen shows its chests, it remembers their points, so the reminder can say how
// many are waiting. The "7-Tage-Serie" and the buffs without a name of their own get no reminder. Confirmed against
// the game in the read tests of 03.12. and 04.12.; game fields are read through their metadata.

#include "config.h"
#include "features/bridge.h"
#include "features/briefing.h"
#include "features/daily_reminders.h"
#include "features/features.h"

#include "game/fleet.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/tracker.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
struct DailyRemindersManager : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Tournaments", "TournamentManager">;
};
// One chest of the daily goals screen, while it is bound to its data.
struct DailyRemindersChestWidget : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Missions", "MissionDailyMilestoneWidget">;
};
struct DailyRemindersStarbaseManager {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Starbase", "StarbaseManager">;
};
// A CachedService<T> field: the service it holds, or the one its Service getter looks up.
struct DailyRemindersCachedService {
  il2cpp::Object* service;
};

using DailyRemindersClock = std::chrono::steady_clock;

// The game answers the daily lookups only once the player is loaded; asked earlier, it throws.
constexpr auto kDailyRemindersStartDelay = std::chrono::seconds(90);
// The EventCategories value of the daily chest row, Dailymilestone (read test 03.12.).
constexpr int64_t kDailyRemindersMilestone = 2;

DailyRemindersClock::time_point daily_reminders_first{};
// The reset the last chest reminder was for.
std::time_t daily_reminders_chest_sent = 0;
// The chests' points as the daily goals screen last showed them, lowest first.
auto& daily_reminders_thresholds = *new std::vector<int64_t>;
// Per buff name, the end its last reminder was for.
auto& daily_reminders_buffs_sent = *new std::map<std::string, std::time_t>;
// Per buff and level, the name it is shown with; empty for one that gets no reminder.
auto& daily_reminders_names = *new std::map<int64_t, std::string>;

// --- Reading game objects through their field metadata ---

FieldInfo* DailyRemindersField(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (auto* field = il2cpp_class_get_field_from_name(klass, name))
      return field;
  return nullptr;
}

// An integer, enum or bool field of up to 8 bytes, sign-extended; nullopt when the field is missing.
std::optional<int64_t> DailyRemindersInt(il2cpp::Object* object, const char* name)
{
  auto* field = DailyRemindersField(object, name);
  if (!field || !field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
    return std::nullopt;
  uint32_t   alignment = 0;
  auto*      klass     = il2cpp_class_from_type(field->type);
  const auto size      = klass && il2cpp_class_is_valuetype(klass) ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return std::nullopt;
  int64_t value = 0;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, static_cast<size_t>(size));
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return value;
}

il2cpp::Object* DailyRemindersRef(il2cpp::Object* object, const char* name)
{
  auto* field = DailyRemindersField(object, name);
  if (!field || !field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
    return nullptr;
  il2cpp::Object* value = nullptr;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
  return value;
}

// The references in a protobuf RepeatedField (array, count).
std::vector<il2cpp::Object*> DailyRemindersRepeated(il2cpp::Object* repeated)
{
  std::vector<il2cpp::Object*> items;
  auto*      array = reinterpret_cast<il2cpp::Array<il2cpp::Object*>*>(DailyRemindersRef(repeated, "array"));
  const auto count = DailyRemindersInt(repeated, "count").value_or(0);
  for (int64_t index = 0; array && index < count && std::cmp_less(index, array->size()); ++index)
    if (auto* item = (*array)[static_cast<size_t>(index)])
      items.push_back(item);
  return items;
}

// The floats in a protobuf RepeatedField<float>; empty for any other element type.
std::vector<float> DailyRemindersFloats(il2cpp::Object* repeated)
{
  std::vector<float> values;
  auto* array = DailyRemindersRef(repeated, "array");
  if (!array || il2cpp::ClassName(array->klass) != "System.Single[]")
    return values;
  auto*      floats = reinterpret_cast<il2cpp::Array<float>*>(array);
  const auto count  = DailyRemindersInt(repeated, "count").value_or(0);
  for (int64_t index = 0; index < count && std::cmp_less(index, floats->size()); ++index)
    values.push_back(floats->data()[static_cast<size_t>(index)]);
  return values;
}

// A singleton's instance: the MonoSingleton field, or an Instance auto-property. Missing members read as null.
template <typename T> il2cpp::Object* DailyRemindersInstance()
{
  auto* klass = T::Class::Raw();
  if (!klass)
    return nullptr;
  for (const char* name : {"s_instance", "<Instance>k__BackingField"}) {
    FieldInfo* field = nullptr;
    for (auto* base = klass; !field && base; base = il2cpp_class_get_parent(base))
      field = il2cpp_class_get_field_from_name(base, name);
    il2cpp::Object* value = nullptr;
    if (field && (field->type->attrs & FIELD_ATTRIBUTE_STATIC)) {
      il2cpp_field_static_get_value(field, &value);
      if (value)
        return value;
    }
  }
  return nullptr;
}

void DailyRemindersNotify(std::string_view what, const std::string& title, const std::string& body)
{
#if _WIN32
  const bool quiet = Config::Get().ui.notify_only_in_background && GameWindowActive();
  spdlog::info("[DailyReminders] {}: {} - {}{}", what, title, body, quiet ? " (game in front, no notification)" : "");
  if (!quiet)
    ShowDesktopNotification(title.c_str(), body);
#else
  spdlog::info("[DailyReminders] {}: {} - {}", what, title, body);
#endif
}

// --- Daily chests ---

// The chests' points while the daily goals screen shows them, every 5 s.
void DailyRemindersThresholds()
{
  static Throttle throttle(std::chrono::seconds(5));
  if (!throttle.Due())
    return;
  std::vector<int64_t> seen;
  for (auto* widget : unity::Instances<DailyRemindersChestWidget>()) {
    if (!unity::Alive(widget))
      continue;
    // The screen binds one more chest without points than it shows.
    if (auto* reward = widget->Get<"Context", il2cpp::Object*>())
      if (const auto points = reward->Get<"HighScore", int64_t>(); points > 0)
        seen.push_back(points);
  }
  if (seen.empty())
    return;
  std::ranges::sort(seen);
  seen.erase(std::ranges::unique(seen).begin(), seen.end());
  if (seen == daily_reminders_thresholds)
    return;
  daily_reminders_thresholds = seen;
  std::string text;
  for (const auto points : seen)
    text += (text.empty() ? "" : ", ") + std::to_string(points);
  spdlog::info("[DailyReminders] the daily chests open at {} points", text);
}

// The daily chest row: TryGetTournaments(EventCategories[] { Dailymilestone }, out List<ITournament>), the item that
// is the daily milestone. Nullopt while the game does not have it.
std::optional<daily_reminders::ChestRow> DailyRemindersChestRow(std::time_t now)
{
  auto* manager = DailyRemindersManager::Class::Field<"s_instance", DailyRemindersManager*>();
  static const il2cpp::Method method = DailyRemindersManager::Class::Method("TryGetTournaments", 2);
  const auto*                 info   = method.Info();
  if (!manager || !info || info->parameters_count != 2)
    return std::nullopt;
  auto*      array_class = il2cpp_class_from_type(info->parameters[0]);
  auto*      element     = array_class ? array_class->element_class : nullptr;
  uint32_t   alignment   = 0;
  const auto size        = element ? il2cpp_class_value_size(element, &alignment) : 0;
  if (!element || il2cpp::ClassName(element) != "Digit.PrimePlatform.Models.EventCategories" || size <= 0 || size > 8)
    return std::nullopt;
  auto* categories = il2cpp::Array<uint8_t>::New(element, 1);
  if (!categories)
    return std::nullopt;
  std::memcpy(categories->data(), &kDailyRemindersMilestone, static_cast<size_t>(size));

  il2cpp::Object* list   = nullptr;
  void*           args[] = {categories, &list};
  auto*           result = il2cpp::detail::InvokeBoxed(info, manager, args);
  if (!result || !*static_cast<bool*>(il2cpp_object_unbox(result)) || !list)
    return std::nullopt;
  for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::List<il2cpp::Object*>*>(list))) {
    if (!item || !item->Get<"IsDailyMilestone", bool>())
      continue;
    auto* timer = item->Get<"Timer", il2cpp::Object*>();
    if (!timer)
      return std::nullopt;
    const auto left = timer->Get<"RemainingTime", unity::TimeSpan>().ticks / 10'000'000;
    return daily_reminders::ChestRow{
        .points       = item->Get<"PointsAccumulated", int32_t>(),
        .last_claimed = item->Get<"LastClaimedRewardIndex", int32_t>(),
        .claimable    = item->Get<"CanClaim", bool>() || item->Get<"IsRewardClaimable", bool>(),
        .reset        = now + static_cast<std::time_t>(left),
    };
  }
  return std::nullopt;
}

void DailyRemindersChest(std::time_t now)
{
  const auto lead = Config::Get().ui.chest_reminder;
  const auto row  = DailyRemindersChestRow(now);
  if (!row || !daily_reminders::ChestDue(*row, lead, now, daily_reminders_chest_sent))
    return;
  daily_reminders_chest_sent = row->reset;
  // Points that reach no unclaimed chest by the remembered thresholds, though the game says one is waiting: the
  // thresholds are stale, so the text does not count.
  auto unclaimed = daily_reminders::Unclaimed(daily_reminders_thresholds, row->points, row->last_claimed);
  if (unclaimed == 0)
    unclaimed = -1;
  DailyRemindersNotify("chests", daily_reminders::ChestTitle(),
                       daily_reminders::ChestBody(unclaimed, row->points, row->reset, now));
}

// --- Buffs ---

// The name the game shows for the buff at `level`, its value filled in; empty for the "7-Tage-Serie" and for a buff
// without a name of its own. Cached per buff and level.
const std::string& DailyRemindersBuffName(il2cpp::Object* service, int64_t id, int64_t level)
{
  const auto key = id * 1000 + level;
  if (auto found = daily_reminders_names.find(key); found != daily_reminders_names.end())
    return found->second;
  auto*       data = service->Call<"GetBuffDataById", il2cpp::Object*(int64_t)>(id);
  auto*       spec = DailyRemindersRef(data, "_spec");
  const auto  loca = DailyRemindersInt(DailyRemindersRef(spec, "idRefs_"), "locaId_");
  std::string name;
  if (loca && *loca != daily_reminders::kStreakLoca) {
    const auto                                number  = std::to_string(*loca);
    const std::pair<std::string, const char*> tries[] = {
        {"buff_name_" + number, "buffs"},
        {"consumable_name_" + number, "consumables"},
    };
    for (const auto& [identifier, category] : tries) {
      auto* context = il2cpp::New<LocaleTextContext>(il2cpp::NewString(identifier), il2cpp::NewString(category));
      auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
      if (!text.empty() && text != identifier) {
        name = text;
        break;
      }
    }
  }
  // The spec holds one value per level, the first for level 1.
  const auto values = DailyRemindersFloats(DailyRemindersRef(spec, "rankedValues_"));
  if (!name.empty() && !values.empty()) {
    const auto index = std::clamp<int64_t>(level - 1, 0, static_cast<int64_t>(values.size()) - 1);
    name             = daily_reminders::FillName(name, values[static_cast<size_t>(index)]);
  }
  return daily_reminders_names[key] = name;
}

// The active buffs with an end time and a name, read from the StarbaseService's BuffService.
std::vector<daily_reminders::Buff> DailyRemindersActiveBuffs(std::time_t now)
{
  auto* manager = DailyRemindersInstance<DailyRemindersStarbaseManager>();
  if (!manager)
    return {};
  auto* starbase = manager->Field<"_starbaseServiceCache", DailyRemindersCachedService>().service;
  if (!starbase)
    starbase = manager->CallOnField<"_starbaseServiceCache", DailyRemindersCachedService, "get_Service",
                                    il2cpp::Object*>();
  auto* service = DailyRemindersRef(starbase, "_buffServiceCache");
  if (!service)
    return {};
  // The field is the RepeatedField of active buffs itself (read test 02.12.).
  auto* active = DailyRemindersRef(DailyRemindersRef(service, "_dataContainer"), "_globalActiveBuffsResponse");
  std::vector<daily_reminders::Buff> buffs;
  for (auto* buff : DailyRemindersRepeated(active)) {
    auto*      state = DailyRemindersField(buff, "activeBuff_") ? DailyRemindersRef(buff, "activeBuff_") : buff;
    const auto end   = DailyRemindersInt(DailyRemindersRef(state, "expiryTime_"), "seconds_").value_or(0);
    if (end <= now)
      continue;
    const auto  id   = DailyRemindersInt(buff, "buffId_").value_or(0);
    const auto& name = DailyRemindersBuffName(service, id, DailyRemindersInt(buff, "level_").value_or(0));
    if (!name.empty())
      buffs.push_back({.id = id, .end = static_cast<std::time_t>(end), .name = name});
  }
  return buffs;
}

void DailyRemindersBuffs(std::time_t now)
{
  const auto lead = Config::Get().ui.buff_reminder;
  for (const auto& buff : daily_reminders::DueBuffs(DailyRemindersActiveBuffs(now), lead, now,
                                                    daily_reminders_buffs_sent))
    DailyRemindersNotify("buff", daily_reminders::BuffTitle(buff.end - now),
                         daily_reminders::BuffBody(buff.name, buff.end));
}

void DailyRemindersFrame()
{
  const auto& ui = Config::Get().ui;
  if (ui.chest_reminder <= 0 && ui.buff_reminder <= 0)
    return;
  const auto clock = DailyRemindersClock::now();
  if (daily_reminders_first == DailyRemindersClock::time_point{})
    daily_reminders_first = clock;
  if (clock - daily_reminders_first < kDailyRemindersStartDelay)
    return;
  if (ui.chest_reminder > 0)
    DailyRemindersThresholds();
  static Throttle throttle(std::chrono::minutes(1));
  if (!throttle.Due())
    return;
  const auto now = std::time(nullptr);
  if (ui.chest_reminder > 0)
    DailyRemindersChest(now);
  if (ui.buff_reminder > 0)
    DailyRemindersBuffs(now);
}

bool InstallDailyReminders()
{
  // Bound and released with their data, so only the chests on screen are found.
  unity::Track<DailyRemindersChestWidget>("OnDidBindContext", "OnAboutToReleaseContext");
  return true;
}
} // namespace

const Feature kDailyReminders{"DailyReminders", nullptr, InstallDailyReminders, DailyRemindersFrame};

briefing::Chests BriefingChests(std::time_t now)
{
  const auto row = DailyRemindersChestRow(now);
  if (!row || !row->claimable)
    return {};
  // As for the reminder: 0 by the remembered thresholds means they are stale.
  const auto waiting = daily_reminders::Unclaimed(daily_reminders_thresholds, row->points, row->last_claimed);
  return {.waiting = waiting > 0 ? waiting : -1, .reset = row->reset};
}

void BridgePointsToday(bridge::Today& today, std::time_t now)
{
  const auto row = DailyRemindersChestRow(now);
  if (!row)
    return;
  today.points = row->points;
  today.most   = daily_reminders_thresholds.empty() ? 0 : daily_reminders_thresholds.back();
}

std::vector<daily_reminders::Buff> BriefingBuffs(std::time_t now)
{ return DailyRemindersActiveBuffs(now); }
