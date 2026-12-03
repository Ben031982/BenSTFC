// Temporary read tests for Release 2 candidates, log only and without hooks. Once a minute, and only when something
// changed, they log:
//   [BuffProbe]      the active buffs with an end time: id, level, name guesses with the value filled in, the
//                    spec's values and codes, activator, time left
//   [ShieldProbe]    the station's peace shield: time left and shield item
//   [TerritoryProbe] the alliance's zone territories: tier, fixed takeover periods and the next takeover
// Game fields are read through their metadata (name, type, offset), so a guessed type cannot misread them. Remove
// before Release 2.

#include "features/features.h"

#include "game/fleet.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <format>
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

// The numbers in a protobuf RepeatedField of float or double, with the element type; empty for anything else.
std::pair<std::string, std::vector<double>> ReadProbeNumbers(il2cpp::Object* repeated)
{
  std::vector<double> values;
  auto*      array = ReadProbeRef(repeated, "array");
  const auto type  = ReadProbeType(array);
  const auto count = static_cast<size_t>(std::max<int64_t>(ReadProbeInt(repeated, "count").value_or(0), 0));
  if (type == "System.Single[]") {
    auto* floats = reinterpret_cast<il2cpp::Array<float>*>(array);
    for (size_t index = 0; index < count && index < floats->size(); ++index)
      values.push_back(floats->data()[index]);
  } else if (type == "System.Double[]") {
    auto* doubles = reinterpret_cast<il2cpp::Array<double>*>(array);
    for (size_t index = 0; index < count && index < doubles->size(); ++index)
      values.push_back(doubles->data()[index]);
  }
  return {type, values};
}

// "0.25" for a number, without trailing zeros.
std::string ReadProbeDecimal(double value)
{
  auto text = std::format("{:.4f}", value);
  text.erase(text.find_last_not_of('0') + 1);
  if (text.ends_with('.'))
    text.pop_back();
  return text;
}

// The name with its "{0}" placeholders filled from the buff's value as the game formats them: "{0:P0}" as a percent
// ("100 %" for 1.0), any other as the plain number.
std::string ReadProbeFillName(std::string name, double value)
{
  for (auto start = name.find("{0"); start != std::string::npos; start = name.find("{0", start)) {
    const auto end = name.find('}', start);
    if (end == std::string::npos)
      break;
    const auto format = name.substr(start, end - start + 1);
    const auto text   = format.starts_with("{0:P") ? std::format("{} %", std::lround(value * 100))
                                                   : ReadProbeDecimal(value);
    name.replace(start, end - start + 1, text);
    start += text.size();
  }
  return name;
}

// The buff's localisation ids from its spec (BuffSpec.idRefs_), and its name in the player's language when one of a
// few identifier patterns translates, with its value filled in. Also the spec's value list and codes, to tell the
// buffs without a name apart. Cached per buff and level.
std::string ReadProbeBuffName(il2cpp::Object* service, int64_t buff_id, int64_t level)
{
  const auto cache = buff_id * 1000 + level;
  if (auto found = read_probe_names.find(cache); found != read_probe_names.end())
    return found->second;
  auto* data = service->HasMethod<il2cpp::Object*(int64_t)>("GetBuffDataById")
                   ? service->Call<"GetBuffDataById", il2cpp::Object*(int64_t)>(buff_id)
                   : nullptr;
  auto*      spec   = ReadProbeRef(data, "_spec");
  auto*      refs   = ReadProbeRef(spec, "idRefs_");
  const auto loca   = ReadProbeInt(refs, "locaId_");
  auto*      text_id = ReadProbeRef(refs, "_locaStringId");
  std::string name  = "data " + ReadProbeType(data) + ", loca " + (loca ? std::to_string(*loca) : std::string("?"))
                     + ", loca string \"" + (text_id ? il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(text_id)) : "")
                     + "\"";
  std::string found_name;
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
        found_name = text;
        break;
      }
    }
  }
  // The value at the buff's level: the spec's ranked values hold one per level, the first for level 1.
  const auto [type, values] = ReadProbeNumbers(ReadProbeRef(spec, "rankedValues_"));
  const auto index = values.empty() ? 0 : static_cast<size_t>(std::clamp<int64_t>(level - 1, 0,
                                                                                    std::ssize(values) - 1));
  std::string list;
  for (size_t at = 0; at < values.size(); ++at)
    if (at < 3 || at + 3 >= values.size() || at == index)
      list += (list.empty() ? "" : ", ") + std::string(at == index ? "*" : "") + ReadProbeDecimal(values[at]);
  name += ", values " + type + " (" + std::to_string(values.size()) + ": " + list + "), show percentage "
          + ReadProbeNumber(spec, "showPercentage_") + ", value type " + ReadProbeNumber(spec, "rankedValueType_")
          + ", op " + ReadProbeNumber(spec, "op_") + ", modifier " + ReadProbeNumber(spec, "modifierCode_")
          + ", target " + ReadProbeNumber(spec, "targetCode_") + ", trigger " + ReadProbeNumber(spec, "triggerCode_")
          + ", art " + ReadProbeNumber(refs, "artId_") + ", ranked buff values "
          + ReadProbeNumber(ReadProbeRef(spec, "rankedBuffValues_"), "count");
  if (!found_name.empty() && !values.empty())
    name += ", shown as \"" + ReadProbeFillName(found_name, values[index]) + "\"";
  read_probe_names[cache] = name;
  return name;
}

// The game's StarbaseService, through the StarbaseManager's service cache.
il2cpp::Object* ReadProbeStarbaseService()
{
  auto* manager = ReadProbeInstance<ReadProbeStarbaseManager>();
  if (!manager)
    return nullptr;
  auto* service = manager->Field<"_starbaseServiceCache", ReadProbeCachedService>().service;
  return service ? service
                 : manager->CallOnField<"_starbaseServiceCache", ReadProbeCachedService, "get_Service",
                                        il2cpp::Object*>();
}

il2cpp::Object* ReadProbeTerritoryContainer()
{
  auto* manager = ReadProbeInstance<ReadProbeTerritoryManager>();
  if (!manager)
    return nullptr;
  auto* service = manager->Field<"_territoryCaptureServiceCache", ReadProbeCachedService>().service;
  if (!service)
    service = manager->CallOnField<"_territoryCaptureServiceCache", ReadProbeCachedService, "get_Service",
                                   il2cpp::Object*>();
  return ReadProbeRef(service, "_dataContainer");
}

// The game's BuffService: the StarbaseService's field (a plain reference there, not a CachedService), or else the one
// the territory data holds.
il2cpp::Object* ReadProbeBuffService()
{
  if (auto* service = ReadProbeRef(ReadProbeStarbaseService(), "_buffServiceCache"))
    return service;
  return ReadProbeRef(ReadProbeTerritoryContainer(), "_buffService");
}

// "Type (N items)" for a collection field, the count from the usual .NET and protobuf count fields.
std::string ReadProbeCollection(il2cpp::Object* collection)
{
  if (!collection)
    return "null";
  for (const char* name : {"_count", "count", "_size"})
    if (const auto count = ReadProbeInt(collection, name))
      return ReadProbeType(collection) + " (" + std::to_string(*count) + " items)";
  return ReadProbeType(collection);
}

void ReadProbeBuffs()
{
  auto* service   = ReadProbeBuffService();
  auto* container = ReadProbeRef(service, "_dataContainer");
  auto* response  = ReadProbeRef(container, "_globalActiveBuffsResponse");
  // Round 2 found the field to be the RepeatedField itself; a response message holding it is read as well.
  const auto buffs = ReadProbeType(response).find("RepeatedField") != std::string::npos
                         ? ReadProbeRepeated(response)
                         : ReadProbeRepeated(ReadProbeRef(response, "globalActiveBuffs_"));
  const auto now   = static_cast<int64_t>(std::time(nullptr));

  // Only buffs with an end time; the permanent ones (research, buildings) are counted. An item without activeBuff_
  // is read as the active buff itself.
  std::string key, lines;
  int32_t     permanent = 0;
  for (auto* buff : buffs) {
    auto*      active = ReadProbeField(buff, "activeBuff_") ? ReadProbeRef(buff, "activeBuff_") : buff;
    const auto expiry = ReadProbeInt(ReadProbeRef(active, "expiryTime_"), "seconds_").value_or(0);
    if (expiry <= 0) {
      ++permanent;
      continue;
    }
    const auto id = ReadProbeInt(buff, "buffId_").value_or(0);
    key += std::to_string(id) + "@" + std::to_string(expiry) + ";";
    const auto level = ReadProbeInt(buff, "level_").value_or(0);
    lines += "\n  buff " + std::to_string(id) + " level " + std::to_string(level) + ", "
             + ReadProbeBuffName(service, id, level) + ", activator " + ReadProbeNumber(active, "activatorId_")
             + ", left " + ReadProbeLeft(expiry - now);
  }
  const auto item_type = buffs.empty() ? std::string("none") : ReadProbeType(buffs.front());
  const auto others    = "current " + ReadProbeCollection(ReadProbeRef(service, "_currentActiveBuffData"))
                      + ", expiring " + ReadProbeCollection(ReadProbeRef(service, "_expiringBuffs"));
  key += ReadProbeType(service) + ReadProbeCollection(response) + item_type + others;
  if (key == read_probe_buffs)
    return;
  read_probe_buffs = key;
  spdlog::info("[BuffProbe] service {}, response {}, items {}, {}; {} active buffs, {} without end time; with an end "
               "time:{}",
               ReadProbeType(service), ReadProbeCollection(response), item_type, others, buffs.size(), permanent,
               lines.empty() ? std::string(" none") : lines);
}

// --- Peace shield ---

void ReadProbeShield()
{
  auto* service = ReadProbeStarbaseService();
  if (!service)
    return;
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

std::string ReadProbeTypeName(const Il2CppType* type)
{
  char*       name = type ? il2cpp_type_get_name(type) : nullptr;
  std::string text = name ? name : "?";
  if (name)
    il2cpp_free(name);
  return text;
}

// "TryGetTerritory(System.Int64, Digit.PrimeServer.Models.Territory&)" and the like.
std::string ReadProbeSignature(const MethodInfo* method)
{
  std::string params;
  for (uint8_t index = 0; index < method->parameters_count; ++index)
    params += (index ? ", " : "") + ReadProbeTypeName(method->parameters[index]);
  return std::string(method->name) + "(" + params + ")";
}

// The method `name` of `klass` whose parameter types are exactly `params`. When there is none, every overload of the
// name is logged once, so the next read test can use the real signature.
const MethodInfo* ReadProbeMethod(Il2CppClass* klass, const char* name, const std::vector<std::string>& params)
{
  std::string found;
  void*       iter = nullptr;
  while (const auto* method = klass ? il2cpp_class_get_methods(klass, &iter) : nullptr) {
    if (std::strcmp(method->name, name) != 0)
      continue;
    bool match = method->parameters_count == params.size();
    for (uint8_t index = 0; match && index < method->parameters_count; ++index)
      match = ReadProbeTypeName(method->parameters[index]) == params[index];
    if (match)
      return method;
    found += "\n  " + ReadProbeSignature(method);
  }
  spdlog::info("[TerritoryProbe] no {} with the expected parameters; found:{}", name,
               found.empty() ? std::string(" none") : found);
  return nullptr;
}

std::string ReadProbePeriods(il2cpp::Object* territory)
{
  std::string periods;
  for (auto* period : ReadProbeRepeated(ReadProbeRef(territory, "takeoverPeriods_")))
    periods += "\n      weekday " + ReadProbeNumber(period, "weekday_") + ", start hour "
               + ReadProbeNumber(period, "startHour_") + ", duration " + ReadProbeNumber(period, "duration_")
               + ", region " + ReadProbeNumber(period, "region_") + ", type " + ReadProbeNumber(period, "type_");
  return periods.empty() ? std::string(" none") : periods;
}

// "2026-12-06 18:00 (kind 1)" for a System.DateTime as stored: kind 1 is UTC, 2 local time, 0 unspecified.
std::string ReadProbeDateTime(uint64_t date_data)
{
  const auto seconds = unity::DateTime{date_data}.UnixSeconds();
  if (!seconds)
    return "unset";
  const auto value = static_cast<std::time_t>(*seconds);
  std::tm    parts{};
#if _WIN32
  gmtime_s(&parts, &value);
#else
  gmtime_r(&value, &parts);
#endif
  char text[32] = {};
  std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &parts);
  return std::string(text) + " (kind " + std::to_string(date_data >> 62) + ")";
}

// For each territory the alliance has a zone slot for: the territory from the game's static data, with tier and
// takeover periods, and the game's own next takeover, as the zones screen shows it.
std::string ReadProbeAssigned(il2cpp::Object* manager)
{
  auto* ids = reinterpret_cast<il2cpp::Array<int64_t>*>(ReadProbeRef(manager, "_assignedTerritoryIds"));
  if (!ids)
    return " null";
  static const auto* get_territory =
      ReadProbeMethod(manager->klass, "TryGetTerritory", {"System.Int64", "Digit.PrimeServer.Models.Territory&"});
  static const auto* next_takeover =
      ReadProbeMethod(manager->klass, "TryGetNextTerritoryTakeoverPeriod",
                      {"System.Int64", "Digit.PrimeServer.Models.TerritoryTakeoverPeriod&", "System.DateTime&"});
  std::string lines;
  for (int64_t id : il2cpp::Items(ids)) {
    lines += "\n  territory " + std::to_string(id);
    if (id == 0)
      continue;
    if (get_territory) {
      il2cpp::Object* territory = nullptr;
      void*           args[]    = {&id, &territory};
      il2cpp::detail::InvokeBoxed(get_territory, manager, args);
      lines += territory ? ", tier " + ReadProbeNumber(territory, "tier_") + ", takeover periods:"
                               + ReadProbePeriods(territory)
                         : std::string(", no static data");
    }
    if (next_takeover) {
      il2cpp::Object* period = nullptr;
      uint64_t        when   = 0;
      void*           args[] = {&id, &period, &when};
      auto*           result = il2cpp::detail::InvokeBoxed(next_takeover, manager, args);
      const bool      found  = result && *static_cast<bool*>(il2cpp_object_unbox(result));
      lines += "\n    next takeover " + (found ? ReadProbeDateTime(when) : std::string("not known"));
      if (period)
        lines += ", weekday " + ReadProbeNumber(period, "weekday_") + ", start hour "
                 + ReadProbeNumber(period, "startHour_") + ", duration " + ReadProbeNumber(period, "duration_");
    }
  }
  return lines.empty() ? std::string(" none") : lines;
}

void ReadProbeTerritories()
{
  auto* manager = ReadProbeInstance<ReadProbeTerritoryManager>();
  if (!manager)
    return;
  auto* container = ReadProbeTerritoryContainer();
  auto* owners    = ReadProbeRef(container, "_territoryOwners");
  auto* slots     = ReadProbeRef(container, "_allianceTerritorySlots");

  // The alliance's slots name the alliance; the owner list says which territories it holds right now.
  const auto  alliance   = ReadProbeInt(slots, "allianceId_");
  const auto  all_owners = ReadProbeValues(owners);
  std::string own;
  for (auto* owner : all_owners)
    if (alliance && ReadProbeInt(owner, "ownerId_") == alliance)
      own += " " + ReadProbeNumber(owner, "territoryId_");
  const auto summary = "container " + ReadProbeType(container) + ", alliance slots " + ReadProbeType(slots)
                       + " (slot size " + ReadProbeNumber(slots, "slotSize_") + "), owners known "
                       + std::to_string(all_owners.size()) + ", owned by the alliance:"
                       + (own.empty() ? std::string(" none") : own) + "\nassigned territories:"
                       + ReadProbeAssigned(manager);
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
