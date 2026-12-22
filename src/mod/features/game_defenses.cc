// Territory defenses and the peace shield from the game itself. Once an hour it reads the alliance's zone
// territories (TerritoryCaptureManager: the assigned territory ids, each territory's tier and the game's own next
// takeover and its name), for the defense list the timer, reminders and loading tip use when [ngo] defenses_from_game
// is on: at once when the switch goes on, then every minute until the game has them, then hourly. Every 30 seconds
// it reads the station's peace shield (StarbaseService's shield timer) and sends the [ngo]
// shield_reminders before it ends. Both were confirmed against the game's screens in the 01.12. read test. Game
// fields are read through their metadata (name, type, offset), so a guessed layout cannot misread them.

#include "config.h"
#include "features/defense_schedule.h"
#include "features/briefing.h"
#include "features/features.h"
#include "features/ngo_settings.h"
#include "features/territory_schedule.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace
{
// A CachedService<T> field: the service it holds, or the one its Service getter looks up.
struct GameDefensesCachedService {
  il2cpp::Object* service;
};

struct GameDefensesTerritoryManager {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.TerritoryCapture", "TerritoryCaptureManager">;
};
struct GameDefensesStarbaseManager {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Starbase", "StarbaseManager">;
};

auto&       game_territories      = *new std::vector<territory_schedule::GameTerritory>;
std::time_t game_territories_read = 0;
auto&       game_territories_logged = *new std::string;
// Territory ids whose data has been logged, for finding the territories' names.
auto&       game_territories_described = *new std::set<int64_t>;

std::time_t shield_reminder_end  = 0;
int32_t     shield_reminder_sent = std::numeric_limits<int32_t>::max();

// --- Reading game objects through their field metadata ---

FieldInfo* GameDefensesField(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (auto* field = il2cpp_class_get_field_from_name(klass, name))
      return field;
  return nullptr;
}

// An integer, enum or bool field of up to 8 bytes, sign-extended; nullopt when the field is missing.
std::optional<int64_t> GameDefensesInt(il2cpp::Object* object, FieldInfo* field)
{
  if (!object || !field || !field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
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

std::optional<int64_t> GameDefensesInt(il2cpp::Object* object, const char* name)
{ return GameDefensesInt(object, GameDefensesField(object, name)); }

il2cpp::Object* GameDefensesRef(il2cpp::Object* object, const char* name)
{
  auto* field = GameDefensesField(object, name);
  if (!field || !field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
    return nullptr;
  il2cpp::Object* value = nullptr;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
  return value;
}

// A singleton's instance: the MonoSingleton field, or an Instance auto-property. Missing members read as null.
template <typename T> il2cpp::Object* GameDefensesInstance()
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

std::string GameDefensesTypeName(const Il2CppType* type)
{
  char*       name = type ? il2cpp_type_get_name(type) : nullptr;
  std::string text = name ? name : "?";
  if (name)
    il2cpp_free(name);
  return text;
}

std::string GameDefensesSignature(const MethodInfo* method)
{
  std::string params;
  for (uint8_t index = 0; index < method->parameters_count; ++index)
    params += (index ? ", " : "") + GameDefensesTypeName(method->parameters[index]);
  return GameDefensesTypeName(method->return_type) + " " + method->name + "(" + params + ")";
}

// The method `name` of `klass` whose parameter types are exactly `params`. A miss logs every overload of the name.
const MethodInfo* GameDefensesMethod(Il2CppClass* klass, const char* name, const std::vector<std::string>& params)
{
  std::string found;
  void*       iter = nullptr;
  while (const auto* method = klass ? il2cpp_class_get_methods(klass, &iter) : nullptr) {
    if (std::strcmp(method->name, name) != 0)
      continue;
    bool match = method->parameters_count == params.size();
    for (uint8_t index = 0; match && index < method->parameters_count; ++index)
      match = GameDefensesTypeName(method->parameters[index]) == params[index];
    if (match)
      return method;
    found += "\n  " + GameDefensesSignature(method);
  }
  spdlog::warn("[GameDefenses] the game has no {} with the expected parameters; found:{}", name,
               found.empty() ? std::string(" none") : found);
  return nullptr;
}

// --- The names of the territories ---

// The game gives the territories by id. Until their names are known, the territory's own data and the manager's
// methods about names are logged once, to find where the zones screen takes the names from.
void GameDefensesDescribe(int64_t id, il2cpp::Object* territory)
{
  if (!territory || !game_territories_described.insert(id).second)
    return;
  std::string fields;
  for (auto* klass = territory->klass; klass; klass = il2cpp_class_get_parent(klass)) {
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
      if (!field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
        continue;
      fields += "\n  " + std::string(field->name) + ": " + GameDefensesTypeName(field->type);
      if (field->type->type == IL2CPP_TYPE_STRING) {
        il2cpp::Object* text = nullptr;
        std::memcpy(&text, reinterpret_cast<const char*>(territory) + field->offset, sizeof(text));
        fields += " = \"" + il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(text)) + "\"";
      } else if (const auto value = GameDefensesInt(territory, field)) {
        fields += " = " + std::to_string(*value);
      }
    }
  }
  spdlog::info("[GameDefenses] territory {} data ({}):{}", id, il2cpp::ClassName(territory->klass), fields);
}

void GameDefensesDescribeManager(Il2CppClass* klass)
{
  static bool described = false;
  if (described || !klass)
    return;
  described = true;
  std::string methods;
  void*       iter = nullptr;
  while (const auto* method = il2cpp_class_get_methods(klass, &iter)) {
    const std::string name = method->name;
    if (name.find("Name") != std::string::npos || name.find("System") != std::string::npos
        || name.find("Loca") != std::string::npos)
      methods += "\n  " + GameDefensesSignature(method);
  }
  spdlog::info("[GameDefenses] territory manager methods about names:{}", methods.empty() ? std::string(" none") : methods);
}

#ifdef NGO_READ_TESTS
// --- Read test: the territories' names. Built only with NGO_READ_TESTS (spielwiese), never in a release. ---
// Two ways to the names the zones screens show. A: the systems in each of the alliance's territories, by id, once per
// territory. B: while the alliance territory's takeover schedule shows, each territory tile once: its territory id,
// the localizer of its name (identifier, category, arguments, text) and the tile's texts.

// The ids of the systems in a territory, once per territory.
void GameDefensesSystemsOf(il2cpp::Object* manager, int64_t id)
{
  static auto& listed = *new std::set<int64_t>;
  if (!manager || !listed.insert(id).second)
    return;
  static const auto* systems_of = GameDefensesMethod(
      manager->klass, "TryGetSystemIdsInTerritory", {"System.Int64", "System.Collections.Generic.List<System.Int64>&"});
  if (!systems_of)
    return;
  il2cpp::Object* list   = nullptr;
  void*           args[] = {&id, &list};
  auto*           result = il2cpp::detail::InvokeBoxed(systems_of, manager, args);
  const bool      found  = result && *static_cast<bool*>(il2cpp_object_unbox(result));
  auto*      items = reinterpret_cast<il2cpp::Array<int64_t>*>(GameDefensesRef(list, "_items"));
  const auto size  = GameDefensesInt(list, "_size").value_or(0);
  std::string text;
  for (int64_t index = 0; items && index < size && static_cast<size_t>(index) < items->size(); ++index)
    text += (index ? ", " : "") + std::to_string((*items)[static_cast<size_t>(index)]);
  spdlog::info("[GameDefenses] names read test A: territory {}: {}, systems {}", id, found ? "found" : "not found",
               text.empty() ? std::string("none") : text);
}

struct GameDefensesScheduleTile : unity::Component {
  using Class =
      il2cpp::Class<"Assembly-CSharp", "Digit.Prime.TerritoryCapture", "TerritoryScheduleListItemWidget">;
};

std::string GameDefensesText(il2cpp::Object* value)
{
  if (!value)
    return "null";
  if (il2cpp::ClassName(value->klass) == "System.String")
    return "\"" + il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(value)) + "\"";
  if (il2cpp_class_is_valuetype(value->klass) && il2cpp::ClassName(value->klass) == "System.Int64")
    return std::to_string(*static_cast<int64_t*>(il2cpp_object_unbox(value)));
  return "(" + il2cpp::ClassName(value->klass) + ")";
}

// A name localizer of the tile's info widget: what it looks up and what it shows.
std::string GameDefensesLocalizer(il2cpp::Object* info, const char* name)
{
  auto* localizer = static_cast<TextLocalizer*>(GameDefensesRef(info, name));
  if (!unity::Alive(localizer))
    return std::string("\n    ") + name + ": none";
  auto*       target = localizer->Target();
  auto*       label  = target ? target->As<unity::TMP_Text>() : nullptr;
  std::string args;
  auto*       raw = GameDefensesRef(localizer, "m_args");
  if (raw && il2cpp::ClassName(raw->klass).ends_with("[]")) {
    auto* array = reinterpret_cast<il2cpp::Array<il2cpp::Object*>*>(raw);
    for (size_t index = 0; index < array->size() && index < 6; ++index)
      args += (index ? ", " : "") + GameDefensesText((*array)[index]);
  } else {
    args = GameDefensesText(raw);
  }
  return std::format("\n    {}: identifier \"{}\", category {}, args [{}], shows \"{}\"", name,
                     il2cpp::ToUtf8(localizer->identifier()), GameDefensesText(GameDefensesRef(localizer,
                                                                                             "m_categoryName")),
                     args, label ? label->text() : std::string());
}

// Every 2 s: the takeover schedule's tiles not logged yet.
void GameDefensesNamesFromScreen()
{
  static Throttle throttle(std::chrono::seconds(2));
  if (!throttle.Due())
    return;
  static auto& logged = *new std::set<int64_t>;
  std::string  text;
  int32_t      shown = 0;
  for (auto* tile : il2cpp::Items(unity::FindObjectsOfType<GameDefensesScheduleTile>())) {
    if (!unity::Alive(tile))
      continue;
    ++shown;
    auto* context = tile->Get<"Context", il2cpp::Object*>();
    if (!context)
      continue;
    const auto id = context->Get<"TerritoryId", int64_t>();
    if (!logged.insert(id).second)
      continue;
    auto*       info  = GameDefensesRef(tile, "_territoryInfoWidget");
    auto*       owner = tile->gameObject();
    auto*       texts = owner ? owner->GetComponentsInChildren<unity::TMP_Text>(false) : nullptr;
    std::string shows;
    for (size_t index = 0; texts && index < texts->size() && index < 8; ++index)
      if (auto* label = (*texts)[index]; unity::Alive(label))
        shows += (shows.empty() ? "" : " | ") + label->text();
    text += std::format("\n  territory {} (context {}): texts \"{}\"{}{}{}", id, il2cpp::ClassName(context->klass),
                        shows, GameDefensesLocalizer(info, "_nameLocalizer"),
                        GameDefensesLocalizer(info, "_customNameLocalizer"),
                        GameDefensesLocalizer(info, "_nameAndTierLocalizer"));
  }
  if (!text.empty())
    spdlog::info("[GameDefenses] names read test B: the takeover schedule shows {} tiles; new:{}", shown, text);
}
#endif

// --- Territories ---

// A territory's name as the zones screens show it: they look up "title_{0}" in the category "entity" with the
// territory's id (read test of 03.12.). Empty when the game has no text for it; an unknown identifier localizes to
// itself. Logged when a territory's name is first known or changes.
std::string GameDefensesName(int64_t id)
{
  const auto identifier = "title_" + std::to_string(id);
  auto*      context    = il2cpp::New<LocaleTextContext>(il2cpp::NewString(identifier), il2cpp::NewString("entity"));
  auto       name       = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
  if (name == identifier)
    name.clear();
  static auto& logged = *new std::map<int64_t, std::string>;
  if (auto [known, added] = logged.try_emplace(id, name); added || known->second != name) {
    known->second = name;
    if (name.empty())
      spdlog::info("[GameDefenses] territory {}: the game has no name for it ({} in entity)", id, identifier);
    else
      spdlog::info("[GameDefenses] territory {} is called \"{}\" in the game", id, name);
  }
  return name;
}

// The alliance's zone territories with tier and next takeover; empty before the game has them.
std::vector<territory_schedule::GameTerritory> GameDefensesTerritories()
{
  std::vector<territory_schedule::GameTerritory> territories;
  auto* manager = GameDefensesInstance<GameDefensesTerritoryManager>();
  auto* ids     = reinterpret_cast<il2cpp::Array<int64_t>*>(GameDefensesRef(manager, "_assignedTerritoryIds"));
  if (!ids)
    return territories;
  GameDefensesDescribeManager(manager->klass);
  static const auto* get_territory = GameDefensesMethod(manager->klass, "TryGetTerritory",
                                                        {"System.Int64", "Digit.PrimeServer.Models.Territory&"});
  static const auto* next_takeover =
      GameDefensesMethod(manager->klass, "TryGetNextTerritoryTakeoverPeriod",
                         {"System.Int64", "Digit.PrimeServer.Models.TerritoryTakeoverPeriod&", "System.DateTime&"});
  if (!next_takeover)
    return territories;
  for (int64_t id : il2cpp::Items(ids)) {
    if (id == 0)
      continue;
    territory_schedule::GameTerritory territory{.id = id, .name = GameDefensesName(id)};
    if (get_territory) {
      il2cpp::Object* data   = nullptr;
      void*           args[] = {&id, &data};
      il2cpp::detail::InvokeBoxed(get_territory, manager, args);
      territory.tier = static_cast<int32_t>(GameDefensesInt(data, "tier_").value_or(0));
      GameDefensesDescribe(id, data);
    }
#ifdef NGO_READ_TESTS
    GameDefensesSystemsOf(manager, id);
#endif
    il2cpp::Object* period = nullptr;
    uint64_t        when   = 0;
    void*           args[] = {&id, &period, &when};
    auto*           result = il2cpp::detail::InvokeBoxed(next_takeover, manager, args);
    // The game keeps the takeover in UTC (DateTime kind 1).
    if (result && *static_cast<bool*>(il2cpp_object_unbox(result)))
      territory.next_takeover = unity::DateTime{when}.UnixSeconds().value_or(0);
    territories.push_back(territory);
  }
  return territories;
}

void GameDefensesReadTerritories()
{
  static bool                                  territories_on = false;
  static std::chrono::steady_clock::time_point territories_next{};
  if (!Config::Get().ui.defenses_from_game) {
    game_territories.clear();
    game_territories_read = 0;
    territories_on        = false;
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  // Switched on, or the first frame: read at once.
  if (!territories_on) {
    territories_on   = true;
    territories_next = now;
  }
  if (now < territories_next)
    return;
  auto territories = GameDefensesTerritories();
  if (territories.empty()) {
    territories_next = now + std::chrono::minutes(1);
    return;
  }
  // Names come from the game's texts, which may load after the territories: read again in a minute until all have one.
  const bool named = std::ranges::all_of(territories, [](const auto& territory) { return !territory.name.empty(); });
  territories_next = now + (named ? std::chrono::minutes(60) : std::chrono::minutes(1));
  game_territories      = std::move(territories);
  game_territories_read = std::time(nullptr);

  // Logged when the territories or their weekly times change.
  std::string summary;
  for (const auto& entry : territory_schedule::Merge(game_territories, {}))
    summary += "\n  " + defense_schedule::DefenseName(entry.defense) + ", " + ngo_settings::DefenseTime(entry.defense);
  if (summary == game_territories_logged)
    return;
  game_territories_logged = summary;
  spdlog::info("[GameDefenses] {} zone territories from the game:{}", game_territories.size(), summary);
}

// --- Peace shield ---

// The seconds left on the station's peace shield; 0 without one, nullopt before the game has the station.
std::optional<int64_t> GameDefensesShieldLeft()
{
  auto* manager = GameDefensesInstance<GameDefensesStarbaseManager>();
  if (!manager)
    return std::nullopt;
  auto* service = manager->Field<"_starbaseServiceCache", GameDefensesCachedService>().service;
  if (!service)
    service = manager->CallOnField<"_starbaseServiceCache", GameDefensesCachedService, "get_Service",
                                   il2cpp::Object*>();
  auto* timer = GameDefensesRef(GameDefensesRef(service, "_shieldData"), "_timerDataContext");
  if (!timer)
    return service ? std::optional<int64_t>(0) : std::nullopt;
  if (!timer->HasMethod<unity::TimeSpan()>("get_RemainingTime"))
    return std::nullopt;
  return std::max<int64_t>(0, timer->Get<"RemainingTime", unity::TimeSpan>().ticks / 10'000'000);
}

void GameDefensesShield()
{
  static Throttle throttle(std::chrono::seconds(30));
  const auto&     ui = Config::Get().ui;
  if (ui.shield_reminders.empty() || !throttle.Due())
    return;
  const auto left = GameDefensesShieldLeft();
  if (!left)
    return;
  const auto now = std::time(nullptr);
  if (*left <= 0) {
    if (shield_reminder_end > now)
      spdlog::info("[GameDefenses] the peace shield ended early");
    shield_reminder_end = 0;
    return;
  }
  // A new shield, or one whose end moved: its reminders start over. The end read wobbles by a second or two.
  const auto end = now + static_cast<std::time_t>(*left);
  if (std::llabs(static_cast<long long>(end - shield_reminder_end)) > 300) {
    shield_reminder_end  = end;
    shield_reminder_sent = std::numeric_limits<int32_t>::max();
    spdlog::info("[GameDefenses] peace shield until {} {}", defense_schedule::Day(end), defense_schedule::Clock(end));
  }
  if (!defense_schedule::DueReminder(*left, ui.shield_reminders, shield_reminder_sent))
    return;
#if _WIN32
  const bool quiet = ui.notify_only_in_background && GameWindowActive();
  spdlog::info("[GameDefenses] peace shield reminder: ends {}{}", defense_schedule::Countdown(*left),
               quiet ? " (game in front, no notification)" : "");
  if (!quiet)
    ShowDesktopNotification(territory_schedule::ShieldTitle(*left).c_str(),
                            territory_schedule::ShieldBody(shield_reminder_end));
#endif
}

void GameDefensesFrame()
{
  GameDefensesShield();
  GameDefensesReadTerritories();
#ifdef NGO_READ_TESTS
  GameDefensesNamesFromScreen();
#endif
}
} // namespace

std::vector<territory_schedule::Entry> DefenseEntries()
{
  const auto& own = Config::Get().graphics.loader_defenses;
  if (!Config::Get().ui.defenses_from_game || game_territories.empty())
    return territory_schedule::Merge({}, own);
  return territory_schedule::Merge(game_territories, own);
}

std::vector<LoaderDefense> ActiveDefenses()
{
  if (!Config::Get().ui.defenses_from_game || game_territories.empty())
    return Config::Get().graphics.loader_defenses;
  return territory_schedule::Defenses(DefenseEntries());
}

std::time_t GameTerritoriesReadAt()
{ return Config::Get().ui.defenses_from_game ? game_territories_read : 0; }

const Feature kGameDefenses{"GameDefenses", nullptr, nullptr, GameDefensesFrame};

int64_t BriefingShield()
{ return GameDefensesShieldLeft().value_or(0); }
