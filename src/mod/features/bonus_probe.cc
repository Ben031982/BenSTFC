// Bonus read test for the planned Holodeck, built with the read tests only (-Dread-tests) and never part of a release:
// writes the player's own bonuses to community_patch_bonus_probe.json, from research, the active buffs (station,
// alliance, consumables) and forbidden tech, summed up per stat, and the buffs each of the player's fleets carries in
// space. For the planned research advice it also writes every research that is not at its highest level to
// community_patch_research_probe.json: what the next level gives, costs and requires, with what the player has of it.
// For the battle advisor's advice on tech and fleet commanders, community_patch_tech_probe.json gets every forbidden
// and chaos tech with the game's description, what it does and on which of the player's ships it is fitted, and the
// commanders' skills with their levels.
// Everything is read from the data of whoever plays, nothing belongs to one account. It reads only what the
// server sends anyway, asks the server for nothing and never clicks.

#include "features/features.h"
#include "file.h"

#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <stfc.sync.pb.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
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
#include <utility>
#include <vector>

namespace
{
namespace models = Digit::PrimeServer::Models;
using json       = nlohmann::ordered_json;
using BuffSpecs  = std::map<int64_t, models::BuffSpec>;

using BonusProbeConditions =
    il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.PrimeServer.Models", "BuffCondition">;

constexpr std::string_view kBonusProbeFile    = "community_patch_bonus_probe.json";
constexpr std::string_view kResearchProbeFile = "community_patch_research_probe.json";
constexpr std::string_view kTechProbeFile     = "community_patch_tech_probe.json";
// How many texts are looked up per frame.
constexpr size_t kBonusProbeLookupsPerFrame = 50;

constexpr std::array<EntityGroup::Kind, 17> kBonusProbeKinds{
    EntityGroup::Kind::ResearchSpecs,           EntityGroup::Kind::ResearchTreesState,
    EntityGroup::Kind::StarbaseBuffs,           EntityGroup::Kind::GlobalActiveBuffs,
    EntityGroup::Kind::ConsumableBuffs,         EntityGroup::Kind::ForbiddenTechSpecs,
    EntityGroup::Kind::ForbiddenTechs,          EntityGroup::Kind::ForbiddenTechBuffs,
    EntityGroup::Kind::CommanderSkillSpecs,     EntityGroup::Kind::OfficerAbilityBuffSpecs,
    EntityGroup::Kind::ShipBonusBuffSpecs,      EntityGroup::Kind::MyDeployedFleets,
    EntityGroup::Kind::StarbaseModules,         EntityGroup::Kind::Resources,
    EntityGroup::Kind::ResourcesDelta,          EntityGroup::Kind::EntitySlots,
    EntityGroup::Kind::EntitySlotsData};

// Groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct BonusProbeBlob {
  EntityGroup::Kind    kind;
  std::vector<uint8_t> bytes;
};
std::mutex                  bonus_probe_mutex;
std::vector<BonusProbeBlob> bonus_probe_pending;

// What was read this session. Game thread only; never freed, so nothing is torn down while the game exits.
struct BonusProbeState {
  std::map<int64_t, models::ResearchProjectSpec> projects;
  std::map<int64_t, int32_t>                     levels; // research project -> the player's level
  std::map<std::string, BuffSpecs, std::less<>>  specs;  // where a buff comes from -> its specs
  std::vector<models::GlobalActiveBuff>          active;
  std::map<int64_t, models::ForbiddenTechSpec>   techs;
  std::map<int64_t, models::ForbiddenTech>       own_techs;
  std::map<int64_t, int32_t>                     commander_groups; // research project -> its fleet commander
  std::map<int64_t, ::CommanderSkillSpec> skills;
  std::map<int64_t, models::ResearchTreeSpec>    trees;
  // The slots of the ships' tech and the fleets' commanders, by the slot's id.
  std::map<int64_t, models::EntitySlot>          slots;
  std::map<int64_t, models::DeployedFleet>       fleets;
  std::map<int64_t, int64_t>                     modules; // building -> its level
  std::map<int64_t, int64_t>                     stock;   // resource id -> the player's amount
  std::map<int64_t, std::string>                 names; // research project -> name
  std::deque<int64_t>                            queue; // research projects still to name
  std::map<std::string, std::string>             texts; // text id -> the game's text
  std::deque<std::pair<std::string, const char*>> text_queue; // text ids still to look up, with their category
  std::map<std::string, size_t>                  received;
  bool                                           dirty = false;
};
auto& bonus_probe = *new BonusProbeState;

// --- Decoding ---

// Parses a sync response; false, with a log line, when the bytes are something else.
template <typename Response> bool BonusProbeParse(Response& response, const BonusProbeBlob& blob)
{
  if (response.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size())))
    return true;
  spdlog::warn("[BonusProbe] server data of kind {} does not parse ({} bytes)", static_cast<int32_t>(blob.kind),
               blob.bytes.size());
  return false;
}

template <typename Target, typename Source> size_t BonusProbeKeep(Target& target, const Source& source)
{
  for (const auto& [id, value] : source)
    target.insert_or_assign(id, value);
  return source.size();
}

// Whether two reports of a fleet carry the same buffs. Fleets are sent all the time; only this is worth a new file.
bool BonusProbeSameBuffs(const models::DeployedFleet& a, const models::DeployedFleet& b)
{
  return std::ranges::equal(a.activebuffs(), b.activebuffs(), [](const auto& left, const auto& right) {
    return left.buffid() == right.buffid() && std::ranges::equal(left.ranks(), right.ranks());
  });
}

void BonusProbeFleets(const models::MyDeployedFleetsResponse& response)
{
  auto& fleets = bonus_probe.fleets;
  for (const auto& [id, fleet] : response.fleets()) {
    const auto known = fleets.find(id);
    if (known == fleets.end() || !BonusProbeSameBuffs(known->second, fleet))
      bonus_probe.dirty = true;
    // A change may come without the buffs: the fuller report stays.
    if (known == fleets.end() || fleet.activebuffs_size() > 0)
      fleets.insert_or_assign(id, fleet);
  }
}

// Keeps the slots of tech and commanders. Slots are sent with every change of a crew, too: only these are worth a
// file.
void BonusProbeSlots(const google::protobuf::RepeatedPtrField<models::EntitySlot>& slots)
{
  for (const auto& slot : slots) {
    if (slot.slottype() != models::SLOTTYPE_FORBIDDENTECH && slot.slottype() != models::SLOTTYPE_FLEETCOMMANDER)
      continue;
    const auto known = bonus_probe.slots.find(slot.id());
    bonus_probe.dirty |= known == bonus_probe.slots.end()
                         || known->second.slotitemid().value() != slot.slotitemid().value()
                         || known->second.forbiddentechslotparams().ownerid() != slot.forbiddentechslotparams().ownerid();
    bonus_probe.slots.insert_or_assign(slot.id(), slot);
  }
}

void BonusProbeDecode(const BonusProbeBlob& blob)
{
  auto&       state = bonus_probe;
  size_t      count = 0;
  const char* what  = "";
  switch (blob.kind) {
    case EntityGroup::Kind::ResearchSpecs: {
      models::StaticSyncResearchTreeSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      for (const auto& [id, project] : response.researchprojects())
        if (!state.projects.contains(id))
          state.queue.push_back(id);
      BonusProbeKeep(state.projects, response.researchprojects());
      for (const auto& tree : response.researchtrees())
        if (state.trees.insert_or_assign(tree.id(), tree).second)
          state.text_queue.emplace_back("research_tree_name_" + std::to_string(tree.idrefs().locaid()), "research");
      count = BonusProbeKeep(state.specs["research"], response.researcheffects());
      what  = "research_effects";
      break;
    }
    case EntityGroup::Kind::ResearchTreesState: {
      models::ResearchTreesState response;
      if (!BonusProbeParse(response, blob))
        return;
      count = BonusProbeKeep(state.levels, response.researchprojectlevels());
      what  = "research_levels";
      break;
    }
    case EntityGroup::Kind::StarbaseBuffs: {
      models::StaticSyncStarbaseBuffsSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      count = BonusProbeKeep(state.specs["starbase"], response.starbasebuffsspecs());
      what  = "starbase_buffs";
      break;
    }
    case EntityGroup::Kind::ConsumableBuffs: {
      models::StaticSyncConsumableBuffsSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      count = BonusProbeKeep(state.specs["consumable"], response.consumablebuffsspecs());
      what  = "consumable_buffs";
      break;
    }
    case EntityGroup::Kind::ForbiddenTechBuffs: {
      models::StaticSyncForbiddenTechBuffsSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      count = BonusProbeKeep(state.specs["tech"], response.forbiddentechbuffsspecs());
      what  = "tech_buffs";
      break;
    }
    case EntityGroup::Kind::OfficerAbilityBuffSpecs: {
      models::StaticSyncOfficerAbilitySpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      count = BonusProbeKeep(state.specs["officer"], response.officerabilityspecs());
      what  = "officer_abilities";
      break;
    }
    case EntityGroup::Kind::ShipBonusBuffSpecs: {
      models::StaticSyncShipBonusSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      count = BonusProbeKeep(state.specs["ship"], response.shipbonusspecs());
      what  = "ship_abilities";
      break;
    }
    case EntityGroup::Kind::GlobalActiveBuffs: {
      models::GlobalActiveBuffsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      state.active = {response.globalactivebuffs().begin(), response.globalactivebuffs().end()};
      count        = state.active.size();
      what         = "active_buffs";
      break;
    }
    case EntityGroup::Kind::ForbiddenTechSpecs: {
      models::StaticSyncForbiddenTechSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      for (const auto& spec : response.forbiddentechspecs())
        if (state.techs.insert_or_assign(spec.id(), spec).second)
          for (const auto* text : {"name_", "short_desc_", "description_"})
            state.text_queue.emplace_back("forbidden_tech_" + (text + std::to_string(spec.idrefs().locaid())),
                                          "forbidden_tech");
      count = static_cast<size_t>(response.forbiddentechspecs_size());
      what  = "techs";
      break;
    }
    case EntityGroup::Kind::ForbiddenTechs: {
      models::ForbiddenTechsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      for (const auto& tech : response.forbiddentechs())
        state.own_techs.insert_or_assign(tech.id(), tech);
      count = static_cast<size_t>(response.forbiddentechs_size());
      what  = "own_techs";
      break;
    }
    case EntityGroup::Kind::CommanderSkillSpecs: {
      models::StaticSyncCommanderSkillSpecsResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      for (const auto& [id, skill] : response.spec())
        state.commander_groups[skill.researchid()] = skill.groupid();
      BonusProbeKeep(state.skills, response.spec());
      count = response.spec().size();
      what  = "commander_skills";
      break;
    }
    case EntityGroup::Kind::StarbaseModules: {
      models::StarbaseModulesResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      for (const auto& module : response.modulestates())
        state.modules[module.id()] = module.level();
      count = static_cast<size_t>(response.modulestates_size());
      what  = "buildings";
      break;
    }
    // The player's resources change all the time: after the first time they are not worth writing the file again.
    case EntityGroup::Kind::Resources: {
      models::ResourcesResponse response;
      if (!BonusProbeParse(response, blob))
        return;
      state.dirty |= state.stock.empty();
      for (const auto& resource : response.resources())
        state.stock[resource.id()] = resource.currentamount();
      return;
    }
    case EntityGroup::Kind::ResourcesDelta: {
      models::ResourcesDeltaResponse response;
      if (BonusProbeParse(response, blob))
        for (const auto& resource : response.resources())
          state.stock[resource.id()] = resource.amount();
      return;
    }
    case EntityGroup::Kind::MyDeployedFleets: {
      models::MyDeployedFleetsResponse response;
      if (BonusProbeParse(response, blob))
        BonusProbeFleets(response);
      return;
    }
    case EntityGroup::Kind::EntitySlots: {
      models::EntitySlots response;
      if (BonusProbeParse(response, blob))
        BonusProbeSlots(response.entityslots_());
      return;
    }
    case EntityGroup::Kind::EntitySlotsData: {
      models::EntitySlotsData response;
      if (BonusProbeParse(response, blob))
        for (const auto& entity : response.entityslots())
          BonusProbeSlots(entity.slots());
      return;
    }
    default:
      return;
  }
  state.received[what] = count;
  state.dirty          = true;
  spdlog::info("[BonusProbe] {}: {} entries", what, count);
}

// --- Texts ---

// Looks up the names of a bounded number of research projects.
void BonusProbeLookUpNames()
{
  auto& state = bonus_probe;
  for (size_t budget = kBonusProbeLookupsPerFrame; budget > 0 && !state.queue.empty(); --budget) {
    const auto id = state.queue.front();
    state.queue.pop_front();
    const auto project = state.projects.find(id);
    if (project == state.projects.end())
      continue;
    const auto identifier = "research_project_name_" + std::to_string(project->second.idrefs().locaid());
    auto*      context    = LocaleTextContext::New(identifier, "research");
    auto       text       = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
    if (text != identifier)
      state.names[id] = std::move(text);
    state.dirty = true;
  }
}

// Looks up a bounded number of the tech's and research trees' texts. One the game has no text for stays out.
void BonusProbeLookUpTexts()
{
  auto& state = bonus_probe;
  for (size_t budget = kBonusProbeLookupsPerFrame; budget > 0 && !state.text_queue.empty(); --budget) {
    const auto [identifier, category] = std::move(state.text_queue.front());
    state.text_queue.pop_front();
    auto* context = LocaleTextContext::New(identifier, category);
    auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
    if (!text.empty() && text != identifier)
      state.texts[identifier] = std::move(text);
    state.dirty = true;
  }
}

// The game's names of the condition codes, code -> name; empty while the game has no such enum.
const std::map<int64_t, std::string>& BonusProbeConditionNames()
{
  static auto& names = *new std::map<int64_t, std::string>;
  static bool  read  = false;
  if (std::exchange(read, true))
    return names;
  auto*      klass     = BonusProbeConditions::Raw();
  uint32_t   alignment = 0;
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  void*      iter      = nullptr;
  while (auto* field = size == 4 ? il2cpp_class_get_fields(klass, &iter) : nullptr) {
    if (!field->type || !(field->type->attrs & FIELD_ATTRIBUTE_STATIC) || il2cpp_class_from_type(field->type) != klass)
      continue;
    uint8_t buffer[16]{};
    il2cpp_field_static_get_value(field, buffer);
    int32_t value = 0;
    std::memcpy(&value, buffer, sizeof(value));
    names.try_emplace(value, field->name);
  }
  spdlog::info("[BonusProbe] {} condition names", names.size());
  return names;
}

// --- The file ---

// A float as the shortest number that reads back as it: 0.1, not 0.10000000149.
double BonusProbeNumber(float value)
{ return std::stod(std::format("{}", value)); }

// The buff's value at `position` of its list; null outside of it.
json BonusProbeValue(const models::BuffSpec& spec, int64_t position)
{
  const bool    exact = spec.rankedbuffvalues_size() > 0;
  const int64_t size  = exact ? spec.rankedbuffvalues_size() : spec.rankedvalues_size();
  if (position < 0 || position >= size)
    return nullptr;
  const auto index = static_cast<int>(position);
  return exact ? spec.rankedbuffvalues(index) : BonusProbeNumber(spec.rankedvalues(index));
}

// Whether the buff works in every fight, as far as its spec says.
bool BonusProbeAlways(const models::BuffSpec& spec)
{ return spec.conditioncodes().empty() && spec.attributes().battletypes().empty(); }

// The buff's spec and where it comes from; {"", null} for one the game's data does not name.
std::pair<std::string_view, const models::BuffSpec*> BonusProbeFind(int64_t id)
{
  for (const auto& [source, specs] : bonus_probe.specs)
    if (const auto found = specs.find(id); found != specs.end())
      return {source, &found->second};
  return {"", nullptr};
}

// One bonus: what it changes, how, by how much and when.
json BonusProbeEffect(int64_t id, const models::BuffSpec& spec, json value)
{
  constexpr std::string_view kPrefix = "CLIENTMODIFIERTYPE_MOD";
  std::string                name;
  if (models::ClientModifierType_IsValid(static_cast<int>(spec.modifiercode())))
    name = models::ClientModifierType_Name(static_cast<models::ClientModifierType>(spec.modifiercode()));
  if (name.starts_with(kPrefix))
    name.erase(0, kPrefix.size());
  const auto& attributes = spec.attributes();
  json        out        = {{"buff", id},
                            {"modifier", spec.modifiercode()},
                            {"stat", name},
                            {"operation", static_cast<int32_t>(spec.op())},
                            {"value", std::move(value)},
                            {"target", spec.targetcode()},
                            {"trigger", spec.triggercode()}};
  if (!spec.conditioncodes().empty())
    out["conditions"] = std::vector<int64_t>(spec.conditioncodes().begin(), spec.conditioncodes().end());
  if (!attributes.battletypes().empty())
    out["battle_types"] = std::vector<int32_t>(attributes.battletypes().begin(), attributes.battletypes().end());
  if (attributes.grade() != 0)
    out["grade"] = attributes.grade();
  if (attributes.factionid() != 0)
    out["faction"] = attributes.factionid();
  if (static_cast<int32_t>(attributes.officerstat()) != 0)
    out["officer_stat"] = static_cast<int32_t>(attributes.officerstat());
  if (attributes.numrounds() != 0)
    out["rounds"] = attributes.numrounds();
  return out;
}

// The sums per stat and operation, apart by where the bonuses come from: the same one may arrive on two ways.
struct BonusProbeSum {
  std::string stat;
  // {operation, source} -> {sum of those that always work, sum of the others, how many}
  std::map<std::pair<int32_t, std::string>, std::array<double, 3>> parts;
};
using BonusProbeSums = std::map<int64_t, BonusProbeSum>;

void BonusProbeAdd(BonusProbeSums& sums, const json& effect, const models::BuffSpec& spec, const std::string& source)
{
  if (!effect["value"].is_number())
    return;
  auto& sum  = sums[spec.modifiercode()];
  sum.stat   = effect["stat"];
  auto& part = sum.parts[{static_cast<int32_t>(spec.op()), source}];
  part[BonusProbeAlways(spec) ? 0 : 1] += effect["value"].get<double>();
  part[2] += 1;
}

json BonusProbeResearch(BonusProbeSums& sums, json& unknown)
{
  auto& state = bonus_probe;
  auto  list  = json::array();
  for (const auto& [id, level] : state.levels) {
    const auto project = state.projects.find(id);
    if (level <= 0)
      continue;
    if (project == state.projects.end()) {
      unknown.push_back({{"research", id}, {"level", level}});
      continue;
    }
    const auto name      = state.names.find(id);
    const auto commander = state.commander_groups.find(id);
    for (const auto buff : project->second.buffeffectsids()) {
      const auto [source, spec] = BonusProbeFind(buff);
      if (!spec) {
        unknown.push_back({{"research", id}, {"buff", buff}});
        continue;
      }
      auto effect        = BonusProbeEffect(buff, *spec, BonusProbeValue(*spec, level - 1));
      effect["research"] = id;
      effect["name"]     = name != state.names.end() ? json(name->second) : json(nullptr);
      effect["level"]    = level;
      if (commander != state.commander_groups.end())
        effect["commander"] = commander->second;
      BonusProbeAdd(sums, effect, *spec, commander != state.commander_groups.end() ? "commander" : "research");
      list.push_back(std::move(effect));
    }
  }
  return list;
}

json BonusProbeActive(BonusProbeSums& sums, json& unknown)
{
  auto list = json::array();
  for (const auto& buff : bonus_probe.active) {
    const auto [source, spec] = BonusProbeFind(buff.buffid());
    if (!spec) {
      unknown.push_back({{"active_buff", buff.buffid()}, {"level", buff.level()}});
      continue;
    }
    auto effect      = BonusProbeEffect(buff.buffid(), *spec, BonusProbeValue(*spec, buff.level() - 1));
    effect["source"] = source;
    effect["level"]  = buff.level();
    if (buff.activebuff().has_expirytime())
      effect["until"] = buff.activebuff().expirytime().seconds();
    BonusProbeAdd(sums, effect, *spec, "active_" + std::string(source));
    list.push_back(std::move(effect));
  }
  return list;
}

// The player's forbidden and chaos tech. It works on the ships it is fitted to only, so it joins no sum.
json BonusProbeTech(json& unknown)
{
  auto& state = bonus_probe;
  auto  list  = json::array();
  for (const auto& [id, tech] : state.own_techs) {
    const auto spec = state.techs.find(id);
    if (spec == state.techs.end()) {
      unknown.push_back({{"tech", id}});
      continue;
    }
    for (const auto& tier : spec->second.tiers()) {
      if (tier.tier() != tech.tier())
        continue;
      for (const auto buff : tier.buffeffectsids()) {
        const auto [source, found] = BonusProbeFind(buff);
        if (!found) {
          unknown.push_back({{"tech", id}, {"buff", buff}});
          continue;
        }
        auto effect     = BonusProbeEffect(buff, *found, BonusProbeValue(*found, tech.level() - 1));
        effect["tech"]  = id;
        effect["tier"]  = tech.tier();
        effect["level"] = tech.level();
        list.push_back(std::move(effect));
      }
    }
  }
  return list;
}

template <typename Values> json BonusProbeStats(const Values& values)
{
  auto out = json::object();
  for (const auto& [stat, value] : std::map<int32_t, float>(values.begin(), values.end()))
    out[std::to_string(stat)] = BonusProbeNumber(value);
  return out;
}

// The player's fleets in space with their buffs. Whether a rank counts from 0 or from 1 is not known, so the value at
// the rank and the one before it are both written.
json BonusProbeFleetList()
{
  auto list = json::array();
  for (const auto& [id, fleet] : bonus_probe.fleets) {
    auto buffs = json::array();
    for (const auto& buff : fleet.activebuffs()) {
      const std::vector<int64_t> ranks(buff.ranks().begin(), buff.ranks().end());
      const auto [source, spec] = BonusProbeFind(buff.buffid());
      const auto rank           = ranks.empty() ? 0 : ranks.front();
      json effect = spec ? BonusProbeEffect(buff.buffid(), *spec, BonusProbeValue(*spec, rank))
                         : json{{"buff", buff.buffid()}, {"missing", true}};
      if (spec) {
        effect["value_before"] = BonusProbeValue(*spec, rank - 1);
        effect["source"]       = source;
      }
      effect["ranks"] = ranks;
      buffs.push_back(std::move(effect));
    }
    auto ship_stats = json::object();
    for (const auto& [ship, stats] : fleet.shipstats())
      ship_stats[std::to_string(ship)] = BonusProbeStats(stats.shipattributes_());
    auto techs = json::array();
    for (const auto& tech : fleet.forbiddentechs())
      techs.push_back({{"tech", tech.id()}, {"tier", tech.tier()}, {"level", tech.level()}});
    list.push_back({{"fleet", id},
                    {"ships", std::vector<int64_t>(fleet.shipids().begin(), fleet.shipids().end())},
                    {"hulls", std::vector<int64_t>(fleet.hullids().begin(), fleet.hullids().end())},
                    {"stats", BonusProbeStats(fleet.stats())},
                    {"attributes", BonusProbeStats(fleet.attributes())},
                    {"ship_stats", std::move(ship_stats)},
                    {"techs", std::move(techs)},
                    {"buffs", std::move(buffs)}});
  }
  return list;
}

json BonusProbeSumList(const BonusProbeSums& sums)
{
  auto list = json::array();
  for (const auto& [modifier, sum] : sums) {
    auto parts = json::array();
    for (const auto& [key, part] : sum.parts)
      parts.push_back({{"operation", key.first},
                       {"source", key.second},
                       {"always", part[0]},
                       {"with_conditions", part[1]},
                       {"count", static_cast<int64_t>(part[2])}});
    list.push_back({{"modifier", modifier}, {"stat", sum.stat}, {"parts", std::move(parts)}});
  }
  return list;
}

void BonusProbeSave(std::string_view name, const json& file, const std::string& counts)
{
  const auto path      = File::Path(name);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << file.dump(1, ' ', false, json::error_handler_t::replace);
    if (!out) {
      spdlog::warn("[BonusProbe] could not write {}", name);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[BonusProbe] could not write {}: {}", name, error.message());
  else
    spdlog::info("[BonusProbe] {} written: {}", name, counts);
}

void BonusProbeWrite()
{
  auto&          state = bonus_probe;
  BonusProbeSums sums;
  auto           unknown  = json::array();
  auto           research = BonusProbeResearch(sums, unknown);
  auto           active   = BonusProbeActive(sums, unknown);
  auto           tech     = BonusProbeTech(unknown);
  auto           names    = json::object();
  for (const auto& [code, name] : BonusProbeConditionNames())
    names[std::to_string(code)] = name;
  const auto counts = std::format("{} research, {} active, {} tech bonuses, {} fleets, {} not known", research.size(),
                                  active.size(), tech.size(), state.fleets.size(), unknown.size());

  const json file = {{"note", "Bonus read test: the bonuses of whoever plays, by source, and the fleets' buffs."},
                     {"written", static_cast<int64_t>(std::time(nullptr))},
                     {"received", state.received},
                     {"sums", BonusProbeSumList(sums)},
                     {"fleets", BonusProbeFleetList()},
                     {"active", std::move(active)},
                     {"research", std::move(research)},
                     {"tech", std::move(tech)},
                     {"unknown", std::move(unknown)},
                     {"condition_names", std::move(names)}};

  BonusProbeSave(kBonusProbeFile, file, counts);
}

// What the next level requires, with what the player has of it: null where that is not read.
json BonusProbeRequirements(const models::ResearchProjectLevel& level)
{
  const auto& state = bonus_probe;
  auto        list  = json::array();
  for (const auto& requirement : level.requirements()) {
    json have = nullptr;
    if (requirement.type() == models::REQUIREMENTTYPE_RESEARCHLEVEL && !state.levels.empty()) {
      const auto found = state.levels.find(requirement.targetid());
      have             = found != state.levels.end() ? found->second : 0;
    } else if (requirement.type() == models::REQUIREMENTTYPE_MODULELEVEL && !state.modules.empty()) {
      const auto found = state.modules.find(requirement.targetid());
      have             = found != state.modules.end() ? found->second : int64_t{0};
    }
    list.push_back({{"type", static_cast<int32_t>(requirement.type())},
                    {"target", requirement.targetid()},
                    {"level", requirement.level()},
                    {"have", std::move(have)}});
  }
  return list;
}

// Every research that is not at its highest level, those not begun included.
void BonusProbeWriteResearch()
{
  auto&  state = bonus_probe;
  auto   list  = json::array();
  size_t full  = 0;
  for (const auto& [id, project] : state.projects) {
    const auto known = state.levels.find(id);
    const auto level = known != state.levels.end() ? std::max(0, known->second) : 0;
    if (level >= project.levels_size()) {
      ++full;
      continue;
    }
    const auto& next  = project.levels(level);
    const auto  name  = state.names.find(id);
    auto        costs = json::array();
    for (const auto& cost : next.costs()) {
      const auto have = state.stock.find(cost.resourceid());
      costs.push_back({{"resource", cost.resourceid()},
                       {"amount", cost.value()},
                       {"have", state.stock.empty() ? json(nullptr)
                                                    : json(have != state.stock.end() ? have->second : int64_t{0})}});
    }
    auto effects = json::array();
    for (const auto buff : project.buffeffectsids()) {
      const auto [source, spec] = BonusProbeFind(buff);
      if (!spec) {
        effects.push_back({{"buff", buff}, {"unknown", true}});
        continue;
      }
      auto effect    = BonusProbeEffect(buff, *spec, BonusProbeValue(*spec, level));
      effect["now"]  = level > 0 ? BonusProbeValue(*spec, level - 1) : json(0);
      effects.push_back(std::move(effect));
    }
    list.push_back({{"research", id},
                    {"name", name != state.names.end() ? json(name->second) : json(nullptr)},
                    {"tree", project.researchtreeid()},
                    {"view_level", project.viewlevel()},
                    {"level", level},
                    {"highest", project.levels_size()},
                    {"commander", state.commander_groups.contains(id)},
                    {"seconds", next.researchtimeinseconds()},
                    {"costs", std::move(costs)},
                    {"requires", BonusProbeRequirements(next)},
                    {"effects", std::move(effects)}});
  }
  const auto counts = std::format("{} research with a next level, {} at the highest, {} buildings", list.size(), full,
                                  state.modules.size());
  const json file   = {{"note", "Research read test: what the next level of each research gives, costs and requires."},
                       {"written", static_cast<int64_t>(std::time(nullptr))},
                       {"at_highest", full},
                       {"research", std::move(list)}};
  BonusProbeSave(kResearchProbeFile, file, counts);
}

// A text the game has shown to have; null for one it does not have.
json BonusProbeText(std::string_view prefix, int64_t loca)
{
  const auto found = bonus_probe.texts.find(std::string(prefix) + std::to_string(loca));
  return found != bonus_probe.texts.end() ? json(found->second) : json(nullptr);
}

// A buff with all its values and chances by level: what a level more or another tech would do.
json BonusProbeWhole(int64_t buff)
{
  const auto [source, spec] = BonusProbeFind(buff);
  if (!spec)
    return {{"buff", buff}, {"unknown", true}};
  auto values = json::array();
  for (int64_t i = 0; i < std::max(spec->rankedbuffvalues_size(), spec->rankedvalues_size()); ++i)
    values.push_back(BonusProbeValue(*spec, i));
  auto chances = json::array();
  for (const auto chance : spec->rankedchances())
    chances.push_back(BonusProbeNumber(chance));
  auto        effect     = BonusProbeEffect(buff, *spec, std::move(values));
  const auto& attributes = spec->attributes();
  effect["chances"]      = std::move(chances);
  effect["source"]       = source;
  effect["text"]         = spec->idrefs().locaid();
  if (attributes.requiredround() != 0)
    effect["from_round"] = attributes.requiredround();
  if (attributes.count() != 0)
    effect["count"] = attributes.count();
  if (attributes.charges() != 0)
    effect["charges"] = attributes.charges();
  if (static_cast<int32_t>(attributes.state()) != 0)
    effect["state"] = static_cast<int32_t>(attributes.state());
  if (attributes.percentage() != 0)
    effect["percentage"] = BonusProbeNumber(attributes.percentage());
  return effect;
}

// Every forbidden and chaos tech, those the player does not have included, and the commanders with their skills.
void BonusProbeWriteTech()
{
  auto& state = bonus_probe;
  // Tech -> the ship it is on, as the ship's slots say.
  std::map<int64_t, int64_t> fitted;
  auto                       slots = json::array();
  for (const auto& [id, slot] : state.slots) {
    const bool tech = slot.slottype() == models::SLOTTYPE_FORBIDDENTECH;
    const auto item = slot.has_slotitemid() ? slot.slotitemid().value() : 0;
    if (tech && item != 0)
      fitted[item] = slot.forbiddentechslotparams().ownerid();
    slots.push_back({{"slot", id},
                     {"kind", tech ? "tech" : "commander"},
                     {"spec", slot.slotspecid()},
                     {"item", item},
                     {"ship", slot.forbiddentechslotparams().ownerid()},
                     {"order", slot.fleetcommanderslotparams().order()}});
  }

  auto techs = json::array();
  for (const auto& [id, spec] : state.techs) {
    auto tiers = json::array();
    for (const auto& tier : spec.tiers()) {
      auto effects = json::array();
      for (const auto buff : tier.buffeffectsids())
        effects.push_back(BonusProbeWhole(buff));
      tiers.push_back({{"tier", tier.tier()}, {"effects", std::move(effects)}});
    }
    const auto own  = state.own_techs.find(id);
    const auto ship = fitted.find(id);
    const auto loca = spec.idrefs().locaid();
    techs.push_back({{"tech", id},
                     {"name", BonusProbeText("forbidden_tech_name_", loca)},
                     {"short", BonusProbeText("forbidden_tech_short_desc_", loca)},
                     {"description", BonusProbeText("forbidden_tech_description_", loca)},
                     {"type", static_cast<int32_t>(spec.type())},
                     {"subtype", static_cast<int32_t>(spec.subtype())},
                     {"rarity", static_cast<int32_t>(spec.rarity())},
                     {"slot", spec.requiredslotspecid()},
                     {"highest_tier", spec.tiermax()},
                     {"own", own == state.own_techs.end()
                                 ? json(nullptr)
                                 : json{{"tier", own->second.tier()},
                                        {"level", own->second.level()},
                                        {"shards", own->second.shardcount()}}},
                     {"ship", ship != fitted.end() ? json(ship->second) : json(nullptr)},
                     {"tiers", std::move(tiers)}});
  }

  std::map<int64_t, int32_t> active;
  for (const auto& buff : state.active)
    active[buff.buffid()] = buff.level();
  auto skills = json::array();
  for (const auto& [id, skill] : state.skills) {
    const auto project = state.projects.find(skill.researchid());
    if (project == state.projects.end())
      continue;
    const auto tree    = state.trees.find(project->second.researchtreeid());
    const auto name    = state.names.find(skill.researchid());
    const auto level   = state.levels.find(skill.researchid());
    auto       effects = json::array();
    for (const auto buff : project->second.buffeffectsids()) {
      auto       effect = BonusProbeWhole(buff);
      const auto works  = active.find(buff);
      effect["active"]  = works != active.end() ? json(works->second) : json(nullptr);
      effects.push_back(std::move(effect));
    }
    const bool known = tree != state.trees.end();
    skills.push_back({{"skill", id},
                      {"research", skill.researchid()},
                      {"name", name != state.names.end() ? json(name->second) : json(nullptr)},
                      {"group", skill.groupid()},
                      {"order", skill.sortorder()},
                      {"kind", static_cast<int32_t>(skill.skilltype())},
                      {"tree", project->second.researchtreeid()},
                      {"tree_name", known ? BonusProbeText("research_tree_name_", tree->second.idrefs().locaid())
                                          : json(nullptr)},
                      {"entity_type", known ? static_cast<int32_t>(tree->second.entitytype()) : 0},
                      {"entity", known ? tree->second.entityid() : 0},
                      {"level", level != state.levels.end() ? level->second : 0},
                      {"highest", project->second.levels_size()},
                      {"effects", std::move(effects)}});
  }
  const auto counts = std::format("{} techs, {} of them the player's, {} fitted, {} commander skills, {} texts",
                                  techs.size(), state.own_techs.size(), fitted.size(), skills.size(),
                                  state.texts.size());
  const json file   = {{"note", "Tech read test: what each forbidden and chaos tech and each commander's skill does."},
                       {"written", static_cast<int64_t>(std::time(nullptr))},
                       {"slots", std::move(slots)},
                       {"techs", std::move(techs)},
                       {"commander_skills", std::move(skills)}};
  BonusProbeSave(kTechProbeFile, file, counts);
}

// --- Hook and frame ---

void BonusProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                           ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      if (!group || std::ranges::find(kBonusProbeKinds, group->Type()) == kBonusProbeKinds.end())
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(bonus_probe_mutex);
      bonus_probe_pending.push_back({group->Type(), {span.begin(), span.end()}});
    }
  return original(_this, parsing_context, service_response, method);
}

// Whether the player is logged in: the game's texts are loaded by then.
bool BonusProbeLoggedIn()
{
  auto* manager = UserProfileManager::Existing();
  auto* profile = manager ? manager->GetLocalUserProfile() : nullptr;
  return profile && profile->Level() > 0;
}

void BonusProbeFrame()
{
  std::vector<BonusProbeBlob> pending;
  {
    std::scoped_lock lock(bonus_probe_mutex);
    pending.swap(bonus_probe_pending);
  }
  for (const auto& blob : pending)
    BonusProbeDecode(blob);
  if (bonus_probe.projects.empty() || bonus_probe.levels.empty() || !BonusProbeLoggedIn())
    return;
  if (!bonus_probe.queue.empty()) {
    BonusProbeLookUpNames();
    return;
  }
  if (!bonus_probe.text_queue.empty()) {
    BonusProbeLookUpTexts();
    return;
  }
  static Throttle throttle(std::chrono::seconds(20));
  if (throttle.Due() && std::exchange(bonus_probe.dirty, false)) {
    BonusProbeWrite();
    BonusProbeWriteResearch();
    BonusProbeWriteTech();
  }
}

bool InstallBonusProbe()
{
  il2cpp::HookSet hooks("BonusProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), BonusProbe_ProcessResultInternal_Hook);
  if (!hooks.Commit())
    return false;
  spdlog::info("[BonusProbe] read test on: the bonuses go to {}, the research to {}, the tech to {}", kBonusProbeFile,
               kResearchProbeFile, kTechProbeFile);
  return true;
}
} // namespace

const Feature kBonusProbe{"BonusProbe", nullptr, InstallBonusProbe, BonusProbeFrame};
