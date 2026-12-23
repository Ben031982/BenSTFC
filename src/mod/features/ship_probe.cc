// Ship upgrade read test for the planned battle advisor, built with the read tests only (-Dread-tests) and never part
// of a release: writes the player's ships to community_patch_ship_probe.json, each with its components, what every
// further upgrade of them adds and costs, what the next ship tiers cost and what the ship's levels add. It reads only
// what the server sends anyway, asks the server for nothing and never clicks.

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
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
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

constexpr std::string_view kShipProbeFile = "community_patch_ship_probe.json";
// More upgrades than any component has; ends a chain that leads back to itself.
constexpr size_t kShipProbeMaxUpgrades = 40;

constexpr std::array<EntityGroup::Kind, 10> kShipProbeKinds{
    EntityGroup::Kind::HullSpecs,         EntityGroup::Kind::ComponentSpecs,
    EntityGroup::Kind::BlueprintSpecs,    EntityGroup::Kind::ShipXpConfig,
    EntityGroup::Kind::BaseShipTierSpecs, EntityGroup::Kind::ShipTierSpecs,
    EntityGroup::Kind::Resources,         EntityGroup::Kind::ShipLevelUpBonusBuffsSpecs,
    EntityGroup::Kind::Ships,             EntityGroup::Kind::ResourcesDelta};

// Groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct ShipProbeBlob {
  EntityGroup::Kind    kind;
  std::vector<uint8_t> bytes;
};
std::mutex                 ship_probe_mutex;
std::vector<ShipProbeBlob> ship_probe_pending;

// What was read this session. Game thread only; never freed, so nothing is torn down while the game exits.
struct ShipProbeState {
  std::map<int64_t, models::PlayerShipData>           ships;
  std::map<int64_t, models::HullSpec>                 hulls;
  std::map<int64_t, models::ComponentSpec>            components;
  std::map<int64_t, models::BlueprintSpec>            blueprints;
  std::map<int64_t, int64_t>                          blueprint_of; // what a blueprint makes -> the blueprint
  std::map<int32_t, models::BaseShipTierSpec>         base_tiers;
  std::map<int64_t, models::ShipTierSpec>             hull_tiers;    // hull id -> its tiers
  std::map<int64_t, models::ShipLevelUpBonusBuffSpec> level_bonuses; // as the server keys them
  std::map<int32_t, std::map<int32_t, int64_t>>       level_xp;      // as the server keys them -> level -> xp
  std::map<int64_t, int64_t>                          stock;         // resource id -> the player's amount
  bool                                                dirty = false;
};
auto& ship_probe = *new ShipProbeState;

// --- Decoding ---

// Parses a sync response; false, with a log line, when the bytes are something else.
template <typename Response> bool ShipProbeParse(Response& response, const ShipProbeBlob& blob)
{
  if (response.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size())))
    return true;
  spdlog::warn("[ShipProbe] server data of kind {} does not parse ({} bytes)", static_cast<int32_t>(blob.kind),
               blob.bytes.size());
  return false;
}

template <typename Target, typename Source> void ShipProbeKeep(Target& target, const Source& source)
{
  for (const auto& [id, value] : source)
    target.insert_or_assign(id, value);
}

void ShipProbeDecode(const ShipProbeBlob& blob)
{
  auto&  state = ship_probe;
  size_t count = 0;
  switch (blob.kind) {
    case EntityGroup::Kind::HullSpecs: {
      models::StaticSyncHullSpecsResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      ShipProbeKeep(state.hulls, response.hullspecs());
      count = response.hullspecs_size();
      break;
    }
    case EntityGroup::Kind::ComponentSpecs: {
      models::ComponentSpecResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      ShipProbeKeep(state.components, response.componentspecs());
      count = response.componentspecs_size();
      break;
    }
    case EntityGroup::Kind::BlueprintSpecs: {
      models::StaticSyncBlueprintSpecsResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      ShipProbeKeep(state.blueprints, response.blueprintspecs());
      ShipProbeKeep(state.blueprint_of, response.outputreferencetoid());
      count = response.blueprintspecs_size();
      break;
    }
    case EntityGroup::Kind::ShipXpConfig: {
      models::StaticSyncShipXpConfResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      for (const auto& [key, config] : response.shipxpconfig().xpconfig())
        state.level_xp[key] = {config.xprequired().begin(), config.xprequired().end()};
      count = response.shipxpconfig().xpconfig_size();
      break;
    }
    case EntityGroup::Kind::BaseShipTierSpecs: {
      models::StaticSyncBaseShipTierSpecsResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      ShipProbeKeep(state.base_tiers, response.baseshiptierspecs());
      count = response.baseshiptierspecs_size();
      break;
    }
    case EntityGroup::Kind::ShipTierSpecs: {
      models::StaticSyncShipTierSpecsResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      for (const auto& [id, spec] : response.shiptierspecs())
        state.hull_tiers.insert_or_assign(spec.hullid() ? spec.hullid() : id, spec);
      count = response.shiptierspecs_size();
      break;
    }
    case EntityGroup::Kind::ShipLevelUpBonusBuffsSpecs: {
      models::StaticSyncShipLevelUpBonusBuffSpecResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      ShipProbeKeep(state.level_bonuses, response.shiplevelupbonusbuffspecs());
      count = response.shiplevelupbonusbuffspecs_size();
      break;
    }
    case EntityGroup::Kind::Ships: {
      models::PlayerShipsResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      // A later response may hold only the ships that changed.
      ShipProbeKeep(state.ships, response.ships());
      count = response.ships_size();
      break;
    }
    // The player's resources change all the time: they are neither logged nor, after the first time, worth writing the
    // file again.
    case EntityGroup::Kind::Resources: {
      models::ResourcesResponse response;
      if (!ShipProbeParse(response, blob))
        return;
      state.dirty |= state.stock.empty();
      for (const auto& resource : response.resources())
        state.stock[resource.id()] = resource.currentamount();
      return;
    }
    case EntityGroup::Kind::ResourcesDelta: {
      models::ResourcesDeltaResponse response;
      if (ShipProbeParse(response, blob))
        for (const auto& resource : response.resources())
          state.stock[resource.id()] = resource.amount();
      return;
    }
    default:
      return;
  }
  state.dirty = true;
  spdlog::info("[ShipProbe] server data of kind {}: {} entries", static_cast<int32_t>(blob.kind), count);
}

// --- The file ---

// A float as the shortest number that reads back as it: 0.1, not 0.10000000149.
template <typename Value> json ShipProbeNumber(Value value)
{
  if constexpr (std::is_same_v<Value, float>)
    return std::stod(std::format("{}", value));
  else
    return value;
}

template <typename Values> json ShipProbeNumbers(const Values& values)
{
  auto list = json::array();
  for (const auto value : values)
    list.push_back(ShipProbeNumber(value));
  return list;
}

// Costs with what the player has of each; `have` is null while the server has sent no resources. The names are in the
// resource read test's file.
template <typename Costs> json ShipProbeCosts(const Costs& costs)
{
  auto list = json::array();
  for (const auto& [id, amount] : std::map<int64_t, int64_t>(costs.begin(), costs.end())) {
    const auto have = ship_probe.stock.find(id);
    json       held = nullptr;
    if (!ship_probe.stock.empty())
      held = have != ship_probe.stock.end() ? have->second : int64_t{0};
    list.push_back({{"id", id}, {"amount", amount}, {"have", std::move(held)}});
  }
  return list;
}

// What a component adds to a fight. The type and subtype stay numbers, so a new kind of weapon is still told apart.
json ShipProbeComponent(int64_t id)
{
  const auto found = ship_probe.components.find(id);
  if (found == ship_probe.components.end())
    return {{"id", id}, {"missing", true}};
  const auto& spec = found->second;
  json        out  = {{"id", id},
                      {"name", spec.name()},
                      {"type", static_cast<int32_t>(spec.type())},
                      {"subtype", static_cast<int32_t>(spec.subtype())},
                      {"tier", spec.tier()}};
  if (spec.has_armorspec())
    out["armor"] = {{"hp", ShipProbeNumber(spec.armorspec().hp())},
                    {"plating", ShipProbeNumber(spec.armorspec().plating())}};
  if (spec.has_shieldspec())
    out["shield"] = {{"hp", ShipProbeNumber(spec.shieldspec().hp())},
                     {"absorption", ShipProbeNumber(spec.shieldspec().absorption())}};
  if (spec.has_impulsespec())
    out["dodge"] = ShipProbeNumber(spec.impulsespec().dodge());
  if (spec.has_specialspec()) {
    auto& stats = out["special"] = json::array();
    for (const auto& stat : spec.specialspec().stats())
      stats.push_back({{"stat", stat.statid()}, {"value", ShipProbeNumber(stat.value())}});
  }
  if (spec.has_weaponspec()) {
    const auto& attack = spec.weaponspec().attack();
    out["weapon"]      = {{"shots", attack.shots()},
                          {"warm_up", attack.warmup()},
                          {"cool_down", attack.cooldown()},
                          {"min_damage", attack.minimumdamage()},
                          {"max_damage", attack.maximumdamage()},
                          {"accuracy", attack.accuracy()},
                          {"penetration", attack.penetration()},
                          {"modulation", ShipProbeNumber(attack.modulation())},
                          {"crit_chance", ShipProbeNumber(attack.critchance())},
                          {"crit_modifier", ShipProbeNumber(attack.critmodifier())}};
  }
  return out;
}

// A component as fitted, then every upgrade up to the last one, each with its cost.
json ShipProbeSlot(int64_t id)
{
  auto              path = json::array();
  std::set<int64_t> seen;
  while (id > 0 && path.size() < kShipProbeMaxUpgrades && seen.insert(id).second) {
    auto       step      = ShipProbeComponent(id);
    const auto blueprint = ship_probe.blueprint_of.find(id);
    const auto recipe    = blueprint != ship_probe.blueprint_of.end() ? ship_probe.blueprints.find(blueprint->second)
                                                                      : ship_probe.blueprints.end();
    if (recipe != ship_probe.blueprints.end())
      step["blueprint"] = {{"id", recipe->first},
                           {"output_type", static_cast<int32_t>(recipe->second.outputtype())},
                           {"level", recipe->second.craftlevel()},
                           {"seconds", recipe->second.crafttime()},
                           {"unlock_module", recipe->second.unlockmoduleid()},
                           {"unlock_level", recipe->second.unlockmodulelevel()},
                           {"requirements", recipe->second.requirements_size()},
                           {"costs", ShipProbeCosts(recipe->second.craftcosts())},
                           {"refit_costs", ShipProbeCosts(recipe->second.refitcosts())}};
    const auto spec = ship_probe.components.find(id);
    id              = 0;
    if (spec != ship_probe.components.end()) {
      const auto& upgrades = spec->second.upgradeids();
      step["upgrade_ids"]  = ShipProbeNumbers(upgrades);
      if (!upgrades.empty())
        id = upgrades.Get(0);
    }
    path.push_back(std::move(step));
  }
  return path;
}

json ShipProbeTiers(int64_t hull_id)
{
  const auto found = ship_probe.hull_tiers.find(hull_id);
  if (found == ship_probe.hull_tiers.end())
    return nullptr;
  const auto& spec  = found->second;
  auto        tiers = json::object();
  for (const auto& [tier, cost] : std::map<int32_t, models::TierCost>(spec.tiercosts().begin(), spec.tiercosts().end()))
    tiers[std::to_string(tier)]["costs"] = ShipProbeCosts(cost.costs());
  for (const auto& [tier, stats] :
       std::map<int32_t, models::TierStatModifier>(spec.tierstatmodifiers().begin(), spec.tierstatmodifiers().end())) {
    auto& modifiers = tiers[std::to_string(tier)]["stat_modifiers"] = json::object();
    for (const auto& [stat, value] :
         std::map<int32_t, float>(stats.statmodifiers().begin(), stats.statmodifiers().end()))
      modifiers[std::to_string(stat)] = ShipProbeNumber(value);
  }
  return {{"resource_factor", ShipProbeNumber(spec.costresourcefactor())},
          {"duration_factor", ShipProbeNumber(spec.costdurationfactor())},
          {"tiers", std::move(tiers)}};
}

json ShipProbeLevelBonuses(int64_t key)
{
  const auto found = ship_probe.level_bonuses.find(key);
  if (found == ship_probe.level_bonuses.end())
    return nullptr;
  auto list = json::array();
  for (const auto& buff : found->second.shiplevelupbonusbuffspecs())
    list.push_back({{"id", buff.buffid()},
                    {"modifier", buff.modifiercode()},
                    {"operation", static_cast<int32_t>(buff.op())},
                    {"target", buff.targetcode()},
                    {"trigger", buff.triggercode()},
                    {"conditions", ShipProbeNumbers(buff.conditioncodes())},
                    {"percent", buff.showpercentage()},
                    {"values", buff.rankedbuffvalues_size() > 0 ? ShipProbeNumbers(buff.rankedbuffvalues())
                                                                : ShipProbeNumbers(buff.rankedvalues())}});
  return list;
}

json ShipProbeShip(const models::PlayerShipData& ship)
{
  json       out  = {{"id", ship.id()},
                     {"hull_id", ship.hullid()},
                     {"tier", ship.tier()},
                     {"level", ship.level()},
                     {"level_percentage", ShipProbeNumber(ship.levelpercentage())}};
  const auto hull = ship_probe.hulls.find(ship.hullid());
  if (hull != ship_probe.hulls.end()) {
    const auto& spec = hull->second;
    auto        name = LocalizedShipName(spec.idrefs().locaid());
    out["name"]      = name.empty() ? json(nullptr) : json(std::move(name));
    out["key"]       = spec.idstr();
    out["hull_type"] = static_cast<int32_t>(spec.type());
    out["grade"]     = spec.grade();
    out["rarity"]    = static_cast<int32_t>(spec.rarity());
    out["tier_max"]  = spec.tiermax();
    out["abilities"] = ShipProbeNumbers(spec.shipbonuses());
    // How much attack (1), defense (2) or health (3) of the officers aboard makes how much of a bonus.
    auto& tiers = out["officer_bonus"] = json::array();
    for (const auto& tier : spec.corestatmodifiers())
      tiers.push_back({{"stat", static_cast<int32_t>(tier.type())},
                       {"threshold", ShipProbeNumber(tier.threshold())},
                       {"bonus", ShipProbeNumber(tier.bonus())}});
  }
  auto& slots = out["slots"] = json::array();
  for (const auto component : ship.components())
    slots.push_back(ShipProbeSlot(component));
  out["tier_ups"]      = ShipProbeTiers(ship.hullid());
  out["level_bonuses"] = ShipProbeLevelBonuses(ship.hullid());
  return out;
}

void ShipProbeWrite()
{
  const auto& state = ship_probe;
  auto        ships = json::array();
  for (const auto& [id, ship] : state.ships)
    ships.push_back(ShipProbeShip(ship));

  auto base_tiers = json::object();
  for (const auto& [key, spec] : state.base_tiers)
    base_tiers[std::to_string(key)] = {{"tier", spec.tier()},
                                       {"rarity", static_cast<int32_t>(spec.rarity())},
                                       {"max_ship_level", spec.maxshiplevel()},
                                       {"seconds", spec.duration()},
                                       {"costs", ShipProbeCosts(spec.basecosts())}};
  auto level_xp = json::object();
  for (const auto& [key, levels] : state.level_xp)
    for (const auto& [level, xp] : levels)
      level_xp[std::to_string(key)][std::to_string(level)] = xp;
  // How the level bonuses are keyed is not known: the keys tell, should a ship above have none.
  auto bonus_keys = json::array();
  for (const auto& [key, spec] : state.level_bonuses)
    bonus_keys.push_back(key);

  const json file = {{"note", "Ship upgrade read test: the player's ships with every further upgrade and its cost."},
                     {"written", static_cast<int64_t>(std::time(nullptr))},
                     {"ships", std::move(ships)},
                     {"base_tiers", std::move(base_tiers)},
                     {"level_xp", std::move(level_xp)},
                     {"level_bonus_keys", std::move(bonus_keys)}};

  const auto path      = File::Path(kShipProbeFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << file.dump(1, ' ', false, json::error_handler_t::replace);
    if (!out) {
      spdlog::warn("[ShipProbe] could not write {}", kShipProbeFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[ShipProbe] could not write {}: {}", kShipProbeFile, error.message());
  else
    spdlog::info("[ShipProbe] {} ships written, from {} components and {} blueprints", state.ships.size(),
                 state.components.size(), state.blueprints.size());
}

// --- Hook and frame ---

void ShipProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                          ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      if (!group || std::ranges::find(kShipProbeKinds, group->Type()) == kShipProbeKinds.end())
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(ship_probe_mutex);
      ship_probe_pending.push_back({group->Type(), {span.begin(), span.end()}});
    }
  return original(_this, parsing_context, service_response, method);
}

// Whether the player is logged in: the game's texts are loaded by then.
bool ShipProbeLoggedIn()
{
  auto* manager = UserProfileManager::Existing();
  auto* profile = manager ? manager->GetLocalUserProfile() : nullptr;
  return profile && profile->Level() > 0;
}

void ShipProbeFrame()
{
  std::vector<ShipProbeBlob> pending;
  {
    std::scoped_lock lock(ship_probe_mutex);
    pending.swap(ship_probe_pending);
  }
  for (const auto& blob : pending)
    ShipProbeDecode(blob);
  if (ship_probe.ships.empty() || ship_probe.components.empty() || !ShipProbeLoggedIn())
    return;
  static Throttle throttle(std::chrono::seconds(5));
  if (throttle.Due() && std::exchange(ship_probe.dirty, false))
    ShipProbeWrite();
}

bool InstallShipProbe()
{
  il2cpp::HookSet hooks("ShipProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), ShipProbe_ProcessResultInternal_Hook);
  if (!hooks.Commit())
    return false;
  spdlog::info("[ShipProbe] read test on: the ships go to {}", kShipProbeFile);
  return true;
}
} // namespace

const Feature kShipProbe{"ShipProbe", nullptr, InstallShipProbe, ShipProbeFrame};
