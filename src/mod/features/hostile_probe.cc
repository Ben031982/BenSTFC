// Hostile read test for the planned battle advisor, built with the read tests only (-Dread-tests) and never part of a
// release: writes every hull the server names at the start, with its components (hull, shield, weapons) and its ship
// abilities, to community_patch_hostile_probe.json. It is to show whether the game already holds what an enemy can do
// before the player has met it. It reads only what the server sends anyway, asks the server for nothing and never
// clicks.

#include "features/features.h"
#include "file.h"

#include "game/fleet.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
namespace models = Digit::PrimeServer::Models;
using json       = nlohmann::ordered_json;

constexpr std::string_view kHostileProbeFile = "community_patch_hostile_probe.json";
// How many names or abilities are looked up per frame.
constexpr size_t kHostileProbeLookupsPerFrame = 50;

constexpr std::array<EntityGroup::Kind, 4> kHostileProbeKinds{
    EntityGroup::Kind::HullSpecs, EntityGroup::Kind::ComponentSpecs, EntityGroup::Kind::ShipBonusBuffSpecs,
    EntityGroup::Kind::MarauderInfo};

// Groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct HostileProbeBlob {
  EntityGroup::Kind    kind;
  std::vector<uint8_t> bytes;
};
std::mutex                    hostile_probe_mutex;
std::vector<HostileProbeBlob> hostile_probe_pending;

// What was read this session. Game thread only; never freed, so nothing is torn down while the game exits.
struct HostileProbeState {
  std::map<int64_t, models::HullSpec>      hulls;
  std::map<int64_t, models::ComponentSpec> components;
  std::map<int64_t, models::BuffSpec>      abilities;
  std::map<int64_t, models::MarauderInfo>  marauders;
  std::map<int64_t, json>                  names;         // a hull's localization id -> its names
  std::map<int64_t, json>                  ability_texts; // an ability's localization id -> its texts
  // Texts still to look up: {true for an ability, localization id}.
  std::deque<std::pair<bool, int64_t>> queue;
  std::string                          ability_category; // the text category the abilities were found in
  bool                                 dirty = false;
};
auto& hostile_probe = *new HostileProbeState;

// --- Decoding ---

// Parses a sync response; false, with a log line, when the bytes are something else.
template <typename Response> bool HostileProbeParse(Response& response, const HostileProbeBlob& blob)
{
  if (response.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size())))
    return true;
  spdlog::warn("[HostileProbe] server data of kind {} does not parse ({} bytes)", static_cast<int32_t>(blob.kind),
               blob.bytes.size());
  return false;
}

template <typename Target, typename Source> void HostileProbeKeep(Target& target, const Source& source)
{
  for (const auto& [id, value] : source)
    target.insert_or_assign(id, value);
}

// Queues each localization id once: many hulls share a name, and many levels of an enemy an ability text.
void HostileProbeQueue(bool ability, int64_t loca)
{
  auto& texts = ability ? hostile_probe.ability_texts : hostile_probe.names;
  if (loca > 0 && texts.try_emplace(loca, nullptr).second)
    hostile_probe.queue.emplace_back(ability, loca);
}

void HostileProbeDecode(const HostileProbeBlob& blob)
{
  auto&  state = hostile_probe;
  size_t count = 0;
  switch (blob.kind) {
    case EntityGroup::Kind::HullSpecs: {
      models::StaticSyncHullSpecsResponse response;
      if (!HostileProbeParse(response, blob))
        return;
      for (const auto& [id, spec] : response.hullspecs())
        HostileProbeQueue(false, spec.idrefs().locaid());
      HostileProbeKeep(state.hulls, response.hullspecs());
      count = response.hullspecs_size();
      break;
    }
    case EntityGroup::Kind::ComponentSpecs: {
      models::ComponentSpecResponse response;
      if (!HostileProbeParse(response, blob))
        return;
      HostileProbeKeep(state.components, response.componentspecs());
      count = response.componentspecs_size();
      break;
    }
    case EntityGroup::Kind::ShipBonusBuffSpecs: {
      models::StaticSyncShipBonusSpecsResponse response;
      if (!HostileProbeParse(response, blob))
        return;
      for (const auto& [id, spec] : response.shipbonusspecs())
        HostileProbeQueue(true, spec.idrefs().locaid());
      HostileProbeKeep(state.abilities, response.shipbonusspecs());
      count = response.shipbonusspecs_size();
      break;
    }
    case EntityGroup::Kind::MarauderInfo: {
      models::StaticSyncMarauderInfoResponse response;
      if (!HostileProbeParse(response, blob))
        return;
      HostileProbeKeep(state.marauders, response.marauderinfo());
      count = response.marauderinfo_size();
      break;
    }
    default:
      return;
  }
  state.dirty = true;
  spdlog::info("[HostileProbe] server data of kind {}: {} entries", static_cast<int32_t>(blob.kind), count);
}

// --- Texts ---

// The game's text for `identifier`; empty when it has none, as an unknown identifier localizes to itself.
std::string HostileProbeText(const std::string& identifier, std::string_view category)
{
  auto* context = LocaleTextContext::New(identifier, category);
  auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
  return text == identifier ? std::string() : text;
}

json HostileProbeOrNull(std::string text)
{ return text.empty() ? json(nullptr) : json(std::move(text)); }

// A hull's name as an enemy and as a ship: the game keeps the two apart.
json HostileProbeNames(int64_t loca)
{
  const auto id = std::to_string(loca);
  return {{"enemy", HostileProbeOrNull(HostileProbeText("marauder_name_only_" + id, "navigation"))},
          {"ship", HostileProbeOrNull(HostileProbeText("ship_name_" + id, "ships"))}};
}

json HostileProbeAbilityTexts(int64_t loca)
{
  auto&      category = hostile_probe.ability_category;
  const auto id       = std::to_string(loca);
  // Which category holds the ship ability texts is not known: the first one that has a name or a text is kept.
  if (category.empty())
    for (const char* candidate : {"ship_buffs", "ships", "buffs", "ship_abilities", "ship_ability"}) {
      if (HostileProbeText("ship_ability_name_" + id, candidate).empty()
          && HostileProbeText("ship_ability_desc_" + id, candidate).empty())
        continue;
      category = candidate;
      spdlog::info("[HostileProbe] ship ability texts are in the category {}", category);
      break;
    }
  if (category.empty())
    return nullptr;
  return {{"name", HostileProbeOrNull(HostileProbeText("ship_ability_name_" + id, category))},
          {"text", HostileProbeOrNull(HostileProbeText("ship_ability_desc_" + id, category))},
          {"short_text", HostileProbeOrNull(HostileProbeText("ship_ability_shortdesc_" + id, category))}};
}

// Looks up a bounded number of the hulls' and abilities' texts.
void HostileProbeLookUpTexts()
{
  auto& state = hostile_probe;
  for (size_t budget = kHostileProbeLookupsPerFrame; budget > 0 && !state.queue.empty(); --budget) {
    const auto [ability, loca] = state.queue.front();
    state.queue.pop_front();
    if (ability)
      state.ability_texts[loca] = HostileProbeAbilityTexts(loca);
    else
      state.names[loca] = HostileProbeNames(loca);
    state.dirty = true;
  }
}

// --- The file ---

// A float as the shortest number that reads back as it: 0.1, not 0.10000000149.
template <typename Value> json HostileProbeNumber(Value value)
{
  if constexpr (std::is_same_v<Value, float>)
    return std::stod(std::format("{}", value));
  else
    return value;
}

template <typename Values> json HostileProbeNumbers(const Values& values)
{
  auto list = json::array();
  for (const auto value : values)
    list.push_back(HostileProbeNumber(value));
  return list;
}

// An ability's values, one per level: mostly one number many times over, which is written once with its count.
template <typename Values> json HostileProbeRanked(const Values& values)
{
  if (values.size() > 1 && std::ranges::all_of(values, [&](auto value) { return value == values.Get(0); }))
    return {{"always", HostileProbeNumber(values.Get(0))}, {"count", values.size()}};
  return HostileProbeNumbers(values);
}

json HostileProbeHull(const models::HullSpec& spec)
{
  const auto loca = spec.idrefs().locaid();
  const auto name = hostile_probe.names.find(loca);
  // Bytes this schema has no field for: the game knows more than the mod reads.
  return {{"key", spec.idstr()},
          {"names", name != hostile_probe.names.end() ? name->second : json(nullptr)},
          {"loca_id", loca},
          {"hull_type", static_cast<int32_t>(spec.type())},
          {"faction_id", spec.factionid()},
          {"grade", spec.grade()},
          {"rarity", static_cast<int32_t>(spec.rarity())},
          {"category", static_cast<int32_t>(spec.category())},
          {"tier_max", spec.tiermax()},
          {"officer_slots", spec.numofficerslots()},
          {"xp", spec.xpamount()},
          {"hull_hp", spec.hullhp()},
          {"rating_max", spec.ratingmax()},
          {"components", HostileProbeNumbers(spec.componentdefaults())},
          {"abilities", HostileProbeNumbers(spec.shipbonuses())},
          {"unknown_bytes", spec.unknown_fields().size()}};
}

json HostileProbeWeapon(const models::WeaponSpec& spec)
{
  const auto& attack = spec.attack();
  return {{"shots", attack.shots()},
          {"warm_up", attack.warmup()},
          {"cool_down", attack.cooldown()},
          {"min_damage", attack.minimumdamage()},
          {"max_damage", attack.maximumdamage()},
          {"accuracy", attack.accuracy()},
          {"penetration", attack.penetration()},
          {"modulation", HostileProbeNumber(attack.modulation())},
          {"crit_chance", HostileProbeNumber(attack.critchance())},
          {"crit_modifier", HostileProbeNumber(attack.critmodifier())},
          {"damage_over_time", attack.damageovertime()},
          {"damage_over_time_rounds", attack.damageovertimerounds()},
          {"unknown_bytes", spec.unknown_fields().size() + attack.unknown_fields().size()}};
}

// The type and subtype stay numbers: a kind of weapon newer than this schema is then still told apart.
json HostileProbeComponent(const models::ComponentSpec& spec)
{
  json out = {{"name", spec.name()},
              {"type", static_cast<int32_t>(spec.type())},
              {"subtype", static_cast<int32_t>(spec.subtype())},
              {"tier", spec.tier()},
              {"grade", spec.grade()}};
  if (spec.has_armorspec())
    out["armor"] = {{"hp", HostileProbeNumber(spec.armorspec().hp())},
                    {"plating", HostileProbeNumber(spec.armorspec().plating())}};
  if (spec.has_shieldspec())
    out["shield"] = {{"hp", HostileProbeNumber(spec.shieldspec().hp())},
                     {"absorption", HostileProbeNumber(spec.shieldspec().absorption())},
                     {"mitigation", HostileProbeNumber(spec.shieldspec().mitigation())}};
  if (spec.has_impulsespec())
    out["impulse"] = {{"dodge", HostileProbeNumber(spec.impulsespec().dodge())},
                      {"impulse", HostileProbeNumber(spec.impulsespec().impulse())}};
  if (spec.has_deflectorspec())
    out["deflection"] = spec.deflectorspec().deflection();
  if (spec.has_sensorspec())
    out["sensor"] = spec.sensorspec().sensorrating();
  if (spec.has_specialspec()) {
    auto& stats = out["special"] = json::array();
    for (const auto& stat : spec.specialspec().stats())
      stats.push_back({{"stat", stat.statid()}, {"value", HostileProbeNumber(stat.value())}});
  }
  if (spec.has_weaponspec())
    out["weapon"] = HostileProbeWeapon(spec.weaponspec());
  out["unknown_bytes"] = spec.unknown_fields().size();
  return out;
}

json HostileProbeAbility(const models::BuffSpec& spec)
{
  const auto  loca       = spec.idrefs().locaid();
  const auto  text       = hostile_probe.ability_texts.find(loca);
  const auto& attributes = spec.attributes();
  auto        states     = json::array();
  for (const auto unit_state : attributes.multistate())
    states.push_back(static_cast<int32_t>(unit_state));
  return {{"loca_id", loca},
          {"texts", text != hostile_probe.ability_texts.end() ? text->second : json(nullptr)},
          {"percent", spec.showpercentage()},
          {"shown_by", static_cast<int32_t>(spec.rankedvaluetype()) == 1 ? "chance" : "value"},
          {"values", spec.rankedbuffvalues_size() > 0 ? HostileProbeRanked(spec.rankedbuffvalues())
                                                      : HostileProbeRanked(spec.rankedvalues())},
          {"chances", HostileProbeRanked(spec.rankedchances())},
          {"operation", static_cast<int32_t>(spec.op())},
          {"modifier", spec.modifiercode()},
          {"target", spec.targetcode()},
          {"trigger", spec.triggercode()},
          {"conditions", HostileProbeNumbers(spec.conditioncodes())},
          {"attributes",
           {{"required_round", attributes.requiredround()},
            {"rounds", attributes.numrounds()},
            {"state", static_cast<int32_t>(attributes.state())},
            {"states", std::move(states)},
            {"percentage", HostileProbeNumber(attributes.percentage())},
            {"count", attributes.count()},
            {"faction_id", attributes.factionid()},
            {"battle_types", HostileProbeNumbers(attributes.battletypes())}}},
          {"unknown_bytes", spec.unknown_fields().size()}};
}

json HostileProbeMarauder(const models::MarauderInfo& info)
{
  return {{"min_level", info.minlevel()},
          {"max_level", info.maxlevel()},
          {"hull_type", static_cast<int32_t>(info.hulltype())},
          {"faction_id", info.factionid()}};
}

// Writes one section with an entry per line. The file is too large to be built in memory in one piece first.
template <typename Entries, typename Describe>
void HostileProbeSection(std::ofstream& out, std::string_view name, const Entries& entries, Describe describe)
{
  out << ",\n\"" << name << "\": {";
  const char* separator = "\n";
  for (const auto& [id, entry] : entries) {
    out << separator << '"' << id << "\": " << describe(entry).dump(-1, ' ', false, json::error_handler_t::replace);
    separator = ",\n";
  }
  out << "\n}";
}

void HostileProbeWrite()
{
  const auto& state     = hostile_probe;
  const auto  path      = File::Path(kHostileProbeFile);
  auto        temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << "{\n\"note\": \"Hostile read test: every hull with its components and ship abilities.\",\n\"written\": "
        << static_cast<int64_t>(std::time(nullptr))
        << ",\n\"ability_text_category\": " << HostileProbeOrNull(state.ability_category).dump();
    HostileProbeSection(out, "hulls", state.hulls, HostileProbeHull);
    HostileProbeSection(out, "components", state.components, HostileProbeComponent);
    HostileProbeSection(out, "abilities", state.abilities, HostileProbeAbility);
    HostileProbeSection(out, "marauder_info", state.marauders, HostileProbeMarauder);
    out << "\n}\n";
    if (!out) {
      spdlog::warn("[HostileProbe] could not write {}", kHostileProbeFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[HostileProbe] could not write {}: {}", kHostileProbeFile, error.message());
  else
    spdlog::info("[HostileProbe] {} hulls written, {} components, {} ship abilities, {} marauder entries",
                 state.hulls.size(), state.components.size(), state.abilities.size(), state.marauders.size());
}

// --- Hook and frame ---

void HostileProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                             ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      if (!group || std::ranges::find(kHostileProbeKinds, group->Type()) == kHostileProbeKinds.end())
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(hostile_probe_mutex);
      hostile_probe_pending.push_back({group->Type(), {span.begin(), span.end()}});
    }
  return original(_this, parsing_context, service_response, method);
}

// Whether the player is logged in: the game's texts are loaded by then.
bool HostileProbeLoggedIn()
{
  auto* manager = UserProfileManager::Existing();
  auto* profile = manager ? manager->GetLocalUserProfile() : nullptr;
  return profile && profile->Level() > 0;
}

void HostileProbeFrame()
{
  std::vector<HostileProbeBlob> pending;
  {
    std::scoped_lock lock(hostile_probe_mutex);
    pending.swap(hostile_probe_pending);
  }
  for (const auto& blob : pending)
    HostileProbeDecode(blob);
  if (hostile_probe.hulls.empty())
    return;

  if (!hostile_probe.queue.empty()) {
    if (HostileProbeLoggedIn())
      HostileProbeLookUpTexts();
    return;
  }
  static Throttle throttle(std::chrono::seconds(5));
  if (throttle.Due() && std::exchange(hostile_probe.dirty, false))
    HostileProbeWrite();
}

bool InstallHostileProbe()
{
  il2cpp::HookSet hooks("HostileProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               HostileProbe_ProcessResultInternal_Hook);
  if (!hooks.Commit())
    return false;
  spdlog::info("[HostileProbe] read test on: the enemies go to {}", kHostileProbeFile);
  return true;
}
} // namespace

const Feature kHostileProbe{"HostileProbe", nullptr, InstallHostileProbe, HostileProbeFrame};
