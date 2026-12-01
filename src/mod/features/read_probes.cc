// Temporary read tests for Release 2 candidates, log only and without hooks. Once a minute, and only when something
// changed, they log:
//   [BuffProbe]      the active buffs with an end time: id, level, name guesses, activator, time left
//   [ShieldProbe]    the station's peace shield: time left and shield item
//   [TerritoryProbe] the alliance's territories: owner, tier and the fixed takeover periods
// Game fields are read through their metadata (name, type, offset), so a guessed type cannot misread them. Remove
// before Release 2.

#include "features/features.h"

#include "game/fleet.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
using ReadProbeClock = std::chrono::steady_clock;

ReadProbeClock::time_point read_probe_last{};
std::string                read_probe_buffs, read_probe_shield, read_probe_territory;
auto&                      read_probe_names = *new std::map<int64_t, std::string>;

// --- Reading game objects through their field metadata ---

FieldInfo* ReadProbeField(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (auto* field = il2cpp_class_get_field_from_name(klass, name))
      return field;
  return nullptr;
}

// An integer, enum or bool field of up to 8 bytes, sign-extended; nullopt when the field is missing.
std::optional<int64_t> ReadProbeInt(il2cpp::Object* object, const char* name)
{
  auto* field = ReadProbeField(object, name);
  if (!field || !field->type)
    return std::nullopt;
  uint32_t   alignment = 0;
  auto*      klass     = il2cpp_class_from_type(field->type);
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size == 0 || size > 8)
    return std::nullopt;
  int64_t value = 0;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, size);
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return value;
}

il2cpp::Object* ReadProbeRef(il2cpp::Object* object, const char* name)
{
  auto* field = ReadProbeField(object, name);
  if (!field)
    return nullptr;
  il2cpp::Object* value = nullptr;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
  return value;
}

std::string ReadProbeNumber(il2cpp::Object* object, const char* name)
{
  const auto value = ReadProbeInt(object, name);
  return value ? std::to_string(*value) : std::string("?");
}

// The references in a protobuf RepeatedField (array, count).
std::vector<il2cpp::Object*> ReadProbeRepeated(il2cpp::Object* repeated)
{
  std::vector<il2cpp::Object*> items;
  auto*      array = reinterpret_cast<il2cpp::Array<il2cpp::Object*>*>(ReadProbeRef(repeated, "array"));
  const auto count = ReadProbeInt(repeated, "count").value_or(0);
  for (int64_t index = 0; array && index < count && std::cmp_less(index, array->size()); ++index)
    if (auto* item = (*array)[static_cast<size_t>(index)])
      items.push_back(item);
  return items;
}

// The values of a Dictionary<K, V> with a reference V and a key of at most 8 bytes: each entry is
// {int hash; int next; key; value}, 24 bytes with the value at 16. Freed entries hold a null value.
std::vector<il2cpp::Object*> ReadProbeValues(il2cpp::Object* dictionary)
{
  std::vector<il2cpp::Object*> values;
  auto* raw   = ReadProbeRef(dictionary, "_entries");
  auto  count = ReadProbeInt(dictionary, "_count");
  if (!raw) {
    raw   = ReadProbeRef(dictionary, "entries");
    count = ReadProbeInt(dictionary, "count");
  }
  auto* entries = reinterpret_cast<il2cpp::Array<uint8_t>*>(raw);
  for (int64_t index = 0; entries && index < count.value_or(0); ++index) {
    const auto offset = static_cast<size_t>(index) * 24 + 16;
    if (offset + sizeof(void*) > entries->size() * 24)
      break;
    il2cpp::Object* value = nullptr;
    std::memcpy(&value, entries->data() + offset, sizeof(value));
    if (value)
      values.push_back(value);
  }
  return values;
}

std::string ReadProbeType(il2cpp::Object* object)
{ return object ? il2cpp::ClassName(object->klass) : std::string("null"); }

// "2 d 3 h 15 min" for seconds left.
std::string ReadProbeLeft(int64_t seconds)
{
  if (seconds <= 0)
    return "over";
  return std::to_string(seconds / 86400) + " d " + std::to_string(seconds / 3600 % 24) + " h "
         + std::to_string(seconds / 60 % 60) + " min";
}

// A singleton's instance: the MonoSingleton field, or an Instance auto-property. Missing members read as null.
template <typename T> il2cpp::Object* ReadProbeInstance()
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

// A CachedService<T> field: the service it holds, or the one its Service getter looks up.
struct ReadProbeCachedService {
  il2cpp::Object* service;
};

struct ReadProbeTerritoryManager {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.TerritoryCapture", "TerritoryCaptureManager">;
};
struct ReadProbeStarbaseManager {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Starbase", "StarbaseManager">;
};

// --- Buffs ---

// The buff's localisation ids from its spec (BuffSpec.idRefs_), and its name in the player's language when one of a
// few identifier patterns translates. Cached per buff.
std::string ReadProbeBuffName(il2cpp::Object* service, int64_t buff_id)
{
  if (auto found = read_probe_names.find(buff_id); found != read_probe_names.end())
    return found->second;
  auto* data = service->HasMethod<il2cpp::Object*(int64_t)>("GetBuffDataById")
                   ? service->Call<"GetBuffDataById", il2cpp::Object*(int64_t)>(buff_id)
                   : nullptr;
  auto*      refs   = ReadProbeRef(ReadProbeRef(data, "_spec"), "idRefs_");
  const auto loca   = ReadProbeInt(refs, "locaId_");
  auto*      text_id = ReadProbeRef(refs, "_locaStringId");
  std::string name  = "data " + ReadProbeType(data) + ", loca " + (loca ? std::to_string(*loca) : std::string("?"))
                     + ", loca string \"" + (text_id ? il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(text_id)) : "")
                     + "\"";
  if (loca) {
    const auto id = std::to_string(*loca);
    const std::pair<std::string, const char*> tries[] = {
        {"buff_name_" + id, "buffs"},
        {"consumable_name_" + id, "consumables"},
        {"consumable_buff_name_" + id, "consumables"},
        {"buff_" + id + "_name", "buffs"},
    };
    for (const auto& [identifier, category] : tries) {
      auto* context = il2cpp::New<LocaleTextContext>(il2cpp::NewString(identifier), il2cpp::NewString(category));
      auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
      if (!text.empty() && text != identifier) {
        name += ", name \"" + text + "\" (" + identifier + ")";
        break;
      }
    }
  }
  read_probe_names[buff_id] = name;
  return name;
}

void ReadProbeBuffs()
{
  auto* manager = ForbiddenTechManager::Existing();
  if (!unity::Alive(manager))
    return;
  auto* service = manager->Field<"_buffServiceCache", ReadProbeCachedService>().service;
  if (!service)
    service = manager->CallOnField<"_buffServiceCache", ReadProbeCachedService, "get_Service", il2cpp::Object*>();
  auto* response = ReadProbeRef(ReadProbeRef(service, "_dataContainer"), "_globalActiveBuffsResponse");
  const auto buffs = ReadProbeRepeated(ReadProbeRef(response, "globalActiveBuffs_"));
  const auto now   = static_cast<int64_t>(std::time(nullptr));

  // Only buffs with an end time; the permanent ones (research, buildings) are counted.
  std::string key, lines;
  int32_t     permanent = 0;
  for (auto* buff : buffs) {
    auto*      active = ReadProbeRef(buff, "activeBuff_");
    const auto expiry = ReadProbeInt(ReadProbeRef(active, "expiryTime_"), "seconds_").value_or(0);
    if (expiry <= 0) {
      ++permanent;
      continue;
    }
    const auto id = ReadProbeInt(buff, "buffId_").value_or(0);
    key += std::to_string(id) + "@" + std::to_string(expiry) + ";";
    lines += "\n  buff " + std::to_string(id) + " level " + ReadProbeNumber(buff, "level_") + ", "
             + ReadProbeBuffName(service, id) + ", activator " + ReadProbeNumber(active, "activatorId_")
             + ", left " + ReadProbeLeft(expiry - now);
  }
  key += std::to_string(buffs.size());
  if (key == read_probe_buffs)
    return;
  read_probe_buffs = key;
  spdlog::info("[BuffProbe] service {}, {} active buffs, {} without end time; with an end time:{}",
               ReadProbeType(service), buffs.size(), permanent, lines.empty() ? std::string(" none") : lines);
}

// --- Peace shield ---

void ReadProbeShield()
{
  auto* manager = ReadProbeInstance<ReadProbeStarbaseManager>();
  if (!manager)
    return;
  auto* service = manager->Field<"_starbaseServiceCache", ReadProbeCachedService>().service;
  if (!service)
    service = manager->CallOnField<"_starbaseServiceCache", ReadProbeCachedService, "get_Service", il2cpp::Object*>();
  auto* shield = ReadProbeRef(service, "_shieldData");
  auto* timer  = ReadProbeRef(shield, "_timerDataContext");
  int64_t left = -1;
  if (timer && timer->HasMethod<unity::TimeSpan()>("get_RemainingTime"))
    left = timer->Get<"RemainingTime", unity::TimeSpan>().ticks / 10'000'000;
  // Logged when the shield comes or goes, or its end moves by more than two minutes.
  const auto end = left > 0 ? (static_cast<int64_t>(std::time(nullptr)) + left) / 120 : 0;
  const auto key = ReadProbeType(shield) + ReadProbeType(timer) + std::to_string(end);
  if (key == read_probe_shield)
    return;
  read_probe_shield = key;
  spdlog::info("[ShieldProbe] service {}, shield data {}, timer {}, left {}, shield item {}", ReadProbeType(service),
               ReadProbeType(shield), ReadProbeType(timer), left < 0 ? std::string("?") : ReadProbeLeft(left),
               ReadProbeNumber(shield, "<ShieldResourceID>k__BackingField"));
}

// --- Territories ---

std::string ReadProbePeriods(il2cpp::Object* territory)
{
  std::string periods;
  for (auto* period : ReadProbeRepeated(ReadProbeRef(territory, "takeoverPeriods_")))
    periods += "\n      weekday " + ReadProbeNumber(period, "weekday_") + ", start hour "
               + ReadProbeNumber(period, "startHour_") + ", duration " + ReadProbeNumber(period, "duration_")
               + ", region " + ReadProbeNumber(period, "region_") + ", type " + ReadProbeNumber(period, "type_");
  return periods.empty() ? std::string(" none") : periods;
}

void ReadProbeTerritories()
{
  auto* manager = ReadProbeInstance<ReadProbeTerritoryManager>();
  if (!manager)
    return;
  auto* service = manager->Field<"_territoryCaptureServiceCache", ReadProbeCachedService>().service;
  if (!service)
    service = manager->CallOnField<"_territoryCaptureServiceCache", ReadProbeCachedService, "get_Service",
                                   il2cpp::Object*>();
  auto* container   = ReadProbeRef(service, "_dataContainer");
  auto* territories = ReadProbeRef(container, "_territories");
  auto* owners      = ReadProbeRef(container, "_territoryOwners");
  auto* slots       = ReadProbeRef(container, "_allianceTerritorySlots");
  auto* assigned    = ReadProbeRef(manager, "_assignedTerritoryIds");

  // The alliance's slots name the alliance; its territories are the ones it owns.
  const auto alliance   = ReadProbeInt(slots, "allianceId_");
  const auto all        = ReadProbeValues(territories);
  const auto all_owners = ReadProbeValues(owners);
  std::string own;
  for (auto* owner : all_owners) {
    if (!alliance || ReadProbeInt(owner, "ownerId_") != alliance)
      continue;
    const auto id = ReadProbeInt(owner, "territoryId_");
    own += "\n  territory " + (id ? std::to_string(*id) : std::string("?"));
    for (auto* territory : all)
      if (ReadProbeInt(territory, "territoryId_") == id)
        own += ", tier " + ReadProbeNumber(territory, "tier_") + ", takeover periods:" + ReadProbePeriods(territory);
  }
  const auto summary = "container " + ReadProbeType(container) + ", territories " + ReadProbeType(territories) + " "
                       + std::to_string(all.size()) + ", owners " + std::to_string(all_owners.size())
                       + ", alliance slots " + ReadProbeType(slots) + " (slot size "
                       + ReadProbeNumber(slots, "slotSize_") + "), assigned ids " + ReadProbeType(assigned)
                       + ", owned by the alliance:" + (own.empty() ? std::string(" none") : own);
  if (summary == read_probe_territory)
    return;
  read_probe_territory = summary;
  spdlog::info("[TerritoryProbe] {}", summary);
}

void ReadProbesFrame()
{
  if (ReadProbeClock::now() - read_probe_last < std::chrono::minutes(1))
    return;
  read_probe_last = ReadProbeClock::now();
  ReadProbeBuffs();
  ReadProbeShield();
  ReadProbeTerritories();
}
} // namespace

const Feature kReadProbes{"ReadProbes", nullptr, nullptr, ReadProbesFrame};
