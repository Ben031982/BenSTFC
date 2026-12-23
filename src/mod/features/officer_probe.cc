// Officer read test for the planned battle advisor, built with the read tests only (-Dread-tests) and never part of a
// release: writes every officer the game knows to community_patch_officer_probe.json, with the player's level, rank
// and shards, the value of each ability at every rank, and what the next rank needs and the player has of it. It reads
// only what the server sends anyway, asks the server for nothing and never clicks.

#include "features/features.h"
#include "file.h"

#include "game/battle.h"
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
#include <exception>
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

constexpr std::string_view kOfficerProbeFile = "community_patch_officer_probe.json";
// How many texts are looked up per frame.
constexpr size_t kOfficerProbeLookupsPerFrame = 50;

constexpr std::array<EntityGroup::Kind, 10> kOfficerProbeKinds{
    EntityGroup::Kind::OfficerSpecs,          EntityGroup::Kind::OfficerAbilityBuffSpecs,
    EntityGroup::Kind::OfficerCoreStatSpecs,  EntityGroup::Kind::OfficerIntelRequirementSpecs,
    EntityGroup::Kind::OfficerPromotionSpecs, EntityGroup::Kind::OfficerSynergyFactorSpecs,
    EntityGroup::Kind::Officers,              EntityGroup::Kind::Resources,
    EntityGroup::Kind::ResourcesDelta,        EntityGroup::Kind::OfficerCoreStatThresholdsSpecs};

// Groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct OfficerProbeBlob {
  EntityGroup::Kind    kind;
  std::vector<uint8_t> bytes;
};
std::mutex                    officer_probe_mutex;
std::vector<OfficerProbeBlob> officer_probe_pending;

// An ability's texts in the game's language, null where the game has none.
struct OfficerProbeAbilityText {
  json name;
  json text;
  json short_text;
};

// What was read this session. Game thread only; never freed, so nothing is torn down while the game exits.
struct OfficerProbeState {
  std::map<int64_t, models::OfficerSpec>                 specs;
  std::map<int64_t, models::BuffSpec>                    abilities;
  std::map<int32_t, models::OfficerCoreStatSpec>         core_stats;
  std::map<int32_t, models::OfficerIntelRequirementSpec> level_costs;
  std::map<int32_t, models::OfficerPromotionSpec>        promotions;
  std::map<int32_t, models::OfficerSynergyFactorSpec>    synergies;
  std::map<int32_t, models::OfficerCoreStatThresholdsSpec> thresholds; // officer bonus tiers, as the server keys them
  std::map<int64_t, models::Officer>                     owned;
  std::map<int64_t, int64_t>                             stock;         // resource id -> the player's amount
  std::map<int64_t, std::string>                         names;         // officer id -> name
  std::map<int64_t, OfficerProbeAbilityText>             ability_texts; // ability id -> texts
  std::map<int64_t, std::string>                         resources;     // resource id -> name
  // Texts still to look up: {true for an ability, id}.
  std::deque<std::pair<bool, int64_t>> queue;
  std::string                          ability_category; // the text category the abilities were found in
  bool                                 dirty = false;
};
auto& officer_probe = *new OfficerProbeState;

// --- Decoding ---

// Parses a sync response; false, with a log line, when the bytes are something else.
template <typename Response> bool OfficerProbeParse(Response& response, const OfficerProbeBlob& blob)
{
  if (response.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size())))
    return true;
  spdlog::warn("[OfficerProbe] server data of kind {} does not parse ({} bytes)", static_cast<int32_t>(blob.kind),
               blob.bytes.size());
  return false;
}

template <typename Target, typename Source> void OfficerProbeKeep(Target& target, const Source& source)
{
  for (const auto& [id, value] : source)
    target.insert_or_assign(id, value);
}

// The player's amount of a resource. Only a change in what promotions cost is worth writing the file again.
void OfficerProbeStock(int64_t id, int64_t amount)
{
  auto& stored = officer_probe.stock[id];
  if (std::exchange(stored, amount) != amount && officer_probe.resources.contains(id))
    officer_probe.dirty = true;
}

void OfficerProbeDecode(const OfficerProbeBlob& blob)
{
  auto&  state = officer_probe;
  size_t count = 0;
  switch (blob.kind) {
    case EntityGroup::Kind::OfficerSpecs: {
      models::StaticSyncOfficerSpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      for (const auto& [id, spec] : response.officerspecs())
        if (!state.specs.contains(id))
          state.queue.emplace_back(false, id);
      OfficerProbeKeep(state.specs, response.officerspecs());
      count = response.officerspecs_size();
      break;
    }
    case EntityGroup::Kind::OfficerAbilityBuffSpecs: {
      models::StaticSyncOfficerAbilitySpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      for (const auto& [id, spec] : response.officerabilityspecs())
        if (!state.abilities.contains(id))
          state.queue.emplace_back(true, id);
      OfficerProbeKeep(state.abilities, response.officerabilityspecs());
      count = response.officerabilityspecs_size();
      break;
    }
    case EntityGroup::Kind::OfficerCoreStatSpecs: {
      models::StaticSyncOfficerCoreStatSpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      OfficerProbeKeep(state.core_stats, response.officercorestatspecs());
      count = response.officercorestatspecs_size();
      break;
    }
    case EntityGroup::Kind::OfficerIntelRequirementSpecs: {
      models::StaticSyncOfficerIntelRequirementSpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      OfficerProbeKeep(state.level_costs, response.officerintelrequirementspecs());
      count = response.officerintelrequirementspecs_size();
      break;
    }
    case EntityGroup::Kind::OfficerPromotionSpecs: {
      models::StaticSyncOfficerPromotionSpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      OfficerProbeKeep(state.promotions, response.officerpromotionspec());
      count = response.officerpromotionspec_size();
      break;
    }
    case EntityGroup::Kind::OfficerSynergyFactorSpecs: {
      models::StaticSyncOfficerSynergyFactorSpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      OfficerProbeKeep(state.synergies, response.officersynergyfactorspecs());
      count = response.officersynergyfactorspecs_size();
      break;
    }
    case EntityGroup::Kind::OfficerCoreStatThresholdsSpecs: {
      models::StaticSyncOfficerCoreStatThresholdsSpecsResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      OfficerProbeKeep(state.thresholds, response.officercorestatthresholds());
      count = response.officercorestatthresholds_size();
      break;
    }
    // The player's resources come in full now and then, and as changes all the time: neither is logged.
    case EntityGroup::Kind::Resources: {
      models::ResourcesResponse response;
      if (OfficerProbeParse(response, blob))
        for (const auto& resource : response.resources())
          OfficerProbeStock(resource.id(), resource.currentamount());
      return;
    }
    case EntityGroup::Kind::ResourcesDelta: {
      models::ResourcesDeltaResponse response;
      if (OfficerProbeParse(response, blob))
        for (const auto& resource : response.resources())
          OfficerProbeStock(resource.id(), resource.amount());
      return;
    }
    case EntityGroup::Kind::Officers: {
      models::OfficersResponse response;
      if (!OfficerProbeParse(response, blob))
        return;
      // A later response may hold only the officers that changed.
      for (const auto& officer : response.officers())
        state.owned.insert_or_assign(officer.id(), officer);
      count = response.officers_size();
      break;
    }
    default:
      return;
  }
  state.dirty = true;
  spdlog::info("[OfficerProbe] server data of kind {}: {} entries", static_cast<int32_t>(blob.kind), count);
}

// --- Texts ---

// The game's text for `identifier`; empty when it has none, as an unknown identifier localizes to itself.
std::string OfficerProbeText(const std::string& identifier, std::string_view category)
{
  auto* context = LocaleTextContext::New(identifier, category);
  auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
  return text == identifier ? std::string() : text;
}

json OfficerProbeOrNull(std::string text)
{ return text.empty() ? json(nullptr) : json(std::move(text)); }

OfficerProbeAbilityText OfficerProbeLookUpAbility(int64_t id)
{
  auto&      category = officer_probe.ability_category;
  const auto loca     = std::to_string(officer_probe.abilities[id].idrefs().locaid());
  const auto key      = "officer_ability_name_" + loca;
  auto       name     = category.empty() ? std::string() : OfficerProbeText(key, category);
  // Which category holds the ability texts is not known: the first one that has a name is kept.
  if (category.empty())
    for (const char* candidate : {"officer_buffs", "officer_ability", "officer_abilities", "officers", "officer_names",
                                  "buffs", "abilities"}) {
      name = OfficerProbeText(key, candidate);
      if (name.empty())
        continue;
      category = candidate;
      spdlog::info("[OfficerProbe] ability texts are in the category {}", category);
      break;
    }
  if (category.empty())
    return {};
  return {OfficerProbeOrNull(std::move(name)),
          OfficerProbeOrNull(OfficerProbeText("officer_ability_desc_" + loca, category)),
          OfficerProbeOrNull(OfficerProbeText("officer_ability_short_desc_" + loca, category))};
}

// Looks up a bounded number of the officers' and abilities' texts.
void OfficerProbeLookUpTexts()
{
  auto& state = officer_probe;
  for (size_t budget = kOfficerProbeLookupsPerFrame; budget > 0 && !state.queue.empty(); --budget) {
    const auto [ability, id] = state.queue.front();
    state.queue.pop_front();
    if (ability)
      state.ability_texts[id] = OfficerProbeLookUpAbility(id);
    else
      state.names[id] =
          OfficerProbeText("officer_name_" + std::to_string(state.specs[id].idrefs().locaid()), "officer_names");
    state.dirty = true;
  }
}

// The game's SpecService, taken from a battle report header; null while the game keeps none.
SpecService* OfficerProbeSpecs()
{
  auto* manager = BattleResultsManager::Instance();
  auto* service = manager ? manager->service() : nullptr;
  auto* list    = service ? service->Headers() : nullptr;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list)))
    if (auto* specs = header ? header->specService() : nullptr)
      return specs;
  return nullptr;
}

// Names the resources the promotions cost, once the game's SpecService is there.
void OfficerProbeNameResources()
{
  auto& state = officer_probe;
  // Every resource is wanted once, and the officers' specs come in one go.
  static size_t named_specs = 0;
  if (named_specs == state.specs.size())
    return;
  auto* specs = OfficerProbeSpecs();
  if (!specs)
    return;
  named_specs = state.specs.size();
  for (const auto& [officer_id, spec] : state.specs) {
    std::vector<int64_t> ids{spec.promotionmaterial1id(), spec.promotionmaterial2id()};
    for (const auto& rank : spec.ranks())
      for (const auto& cost : rank.costs())
        ids.push_back(cost.resourceid());
    for (const auto id : ids) {
      if (id <= 0 || state.resources.contains(id))
        continue;
      auto*      resource = specs->Call<"GetResourceSpec", il2cpp::Object*>(id);
      auto*      refs     = resource ? resource->Field<"idRefs_", IdRefs*>() : nullptr;
      const auto loca     = refs ? refs->locaId() : 0;
      auto       name     = std::string();
      if (loca > 0)
        name = OfficerProbeText("resource_name_" + std::to_string(loca), "materials");
      if (name.empty() && resource)
        name = il2cpp::ToUtf8(resource->Field<"resourceId_", Il2CppString*>());
      state.resources[id] = std::move(name);
    }
  }
  state.dirty = true;
  spdlog::info("[OfficerProbe] {} promotion resources named", state.resources.size());
}

// --- The file ---

// A float as the shortest number that reads back as it: 0.1, not 0.10000000149.
double OfficerProbeNumber(float value)
{ return std::stod(std::format("{}", value)); }

template <typename Values> json OfficerProbeNumbers(const Values& values)
{
  auto list = json::array();
  for (const auto value : values)
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, float>)
      list.push_back(OfficerProbeNumber(value));
    else
      list.push_back(value);
  return list;
}

json OfficerProbeAt(const json& values, int position)
{ return position >= 0 && static_cast<size_t>(position) < values.size() ? values[position] : json(nullptr); }

// One ability: its values at every rank, those at the player's rank and the next one, and the codes that say when and
// on what it works. `position` is the player's rank in the officer's rank list, -1 for an officer not unlocked.
json OfficerProbeAbility(int64_t id, int position)
{
  if (id <= 0)
    return nullptr;
  const auto found = officer_probe.abilities.find(id);
  if (found == officer_probe.abilities.end())
    return {{"id", id}, {"missing", true}};
  const auto& spec    = found->second;
  const auto  text    = officer_probe.ability_texts.find(id);
  const bool  texts   = text != officer_probe.ability_texts.end();
  auto        chances = OfficerProbeNumbers(spec.rankedchances());
  auto values = spec.rankedbuffvalues_size() > 0 ? OfficerProbeNumbers(spec.rankedbuffvalues())
                                                 : OfficerProbeNumbers(spec.rankedvalues());
  // What the game shows as the ability's number: its value, or its chance.
  const bool  by_chance  = static_cast<int32_t>(spec.rankedvaluetype()) == 1;
  const auto& shown      = by_chance ? chances : values;
  const auto& attributes = spec.attributes();
  json        out        = {{"id", id},
                            {"name", texts ? text->second.name : json(nullptr)},
                            {"text", texts ? text->second.text : json(nullptr)},
                            {"short_text", texts ? text->second.short_text : json(nullptr)},
                            {"percent", spec.showpercentage()},
                            {"shown_by", by_chance ? "chance" : "value"},
                            {"now", OfficerProbeAt(shown, position)},
                            {"next", position >= 0 ? OfficerProbeAt(shown, position + 1) : json(nullptr)}};
  out["values"]     = std::move(values);
  out["chances"]    = std::move(chances);
  out["operation"]  = static_cast<int32_t>(spec.op());
  out["modifier"]   = spec.modifiercode();
  out["target"]     = spec.targetcode();
  out["trigger"]    = spec.triggercode();
  out["conditions"] = OfficerProbeNumbers(spec.conditioncodes());
  auto states       = json::array();
  for (const auto unit_state : attributes.multistate())
    states.push_back(static_cast<int32_t>(unit_state));
  out["attributes"] = {{"required_round", attributes.requiredround()},
                       {"rounds", attributes.numrounds()},
                       {"state", static_cast<int32_t>(attributes.state())},
                       {"states", std::move(states)},
                       {"officer_stat", static_cast<int32_t>(attributes.officerstat())},
                       {"percentage", OfficerProbeNumber(attributes.percentage())},
                       {"count", attributes.count()},
                       {"faction_id", attributes.factionid()},
                       {"battle_types", OfficerProbeNumbers(attributes.battletypes())}};
  return out;
}

// A captain's maneuver does not grow with the rank: its value is a base plus a share for each of the two other bridge
// officers of the captain's group, larger for one of another class. In the values that is the first, second and third
// number (a report of 22.12. fits: 0.2 + 2 x 0.4 shown as 100 %); the last two are unused.
json OfficerProbeManeuver(int64_t id)
{
  auto out = OfficerProbeAbility(id, -1);
  if (!out.contains("values"))
    return out;
  const auto& shown = out[out["shown_by"] == "chance" ? "chances" : "values"];
  if (shown.size() < 3)
    return out;
  const double base = shown[0], same = shown[1], other = shown[2];
  out.erase("now");
  out.erase("next");
  out["by_crew"] = {{"base", base},
                    {"per_officer_of_same_class", same},
                    {"per_officer_of_other_class", other},
                    {"best_crew", base + 2 * other}};
  return out;
}

// The player's amount of a resource; null while the server has sent no resources.
json OfficerProbeHave(int64_t id)
{
  if (officer_probe.stock.empty())
    return nullptr;
  const auto found = officer_probe.stock.find(id);
  return found != officer_probe.stock.end() ? found->second : int64_t{0};
}

json OfficerProbeRank(const OfficerRank& rank)
{
  auto costs = json::array();
  for (const auto& cost : rank.costs()) {
    const auto name = officer_probe.resources.find(cost.resourceid());
    costs.push_back({{"id", cost.resourceid()},
                     {"name", name != officer_probe.resources.end() ? OfficerProbeOrNull(name->second) : json(nullptr)},
                     {"amount", cost.value()},
                     {"have", OfficerProbeHave(cost.resourceid())}});
  }
  return {{"rank", rank.rank()},
          {"max_level", rank.maxlevel()},
          {"shards_required", rank.shardsrequired()},
          {"rating_factor", rank.ratingfactor()},
          {"costs", std::move(costs)}};
}

json OfficerProbeOfficer(int64_t id, const models::OfficerSpec& spec)
{
  const auto  name     = officer_probe.names.find(id);
  const auto  owned    = officer_probe.owned.find(id);
  const bool  has      = owned != officer_probe.owned.end();
  int         position = -1;
  auto        ranks    = json::array();
  for (const auto& rank : spec.ranks()) {
    if (has && rank.rank() == owned->second.rankindex())
      position = static_cast<int>(ranks.size());
    ranks.push_back(OfficerProbeRank(rank));
  }
  json out = {{"id", id},
              {"name", name != officer_probe.names.end() ? OfficerProbeOrNull(name->second) : json(nullptr)},
              {"rarity", static_cast<int32_t>(spec.rarity())},
              {"class", static_cast<int32_t>(spec.officerclasstype())},
              {"faction_id", spec.factionid()},
              {"synergy_id", spec.synergyid()},
              {"base_stats", {{"attack", spec.attack()}, {"defense", spec.defense()}, {"health", spec.health()}}},
              {"player", nullptr}};
  if (has) {
    const auto next = OfficerProbeAt(ranks, position >= 0 ? position + 1 : -1);
    out["player"]   = {{"level", owned->second.level()},
                       {"rank_index", owned->second.rankindex()},
                       {"rank_position", position},
                       {"shards", owned->second.shardcount()},
                       {"fleet", owned->second.assignedfleetid()},
                       {"next_rank", next},
                       {"shards_missing", next.is_null()
                                              ? json(nullptr)
                                              : json(std::max(0, next.value("shards_required", 0)
                                                                     - owned->second.shardcount()))}};
    // What stands between the player and the next rank. The game wants the rank's top level first.
    if (!next.is_null()) {
      bool materials = !officer_probe.stock.empty();
      for (const auto& cost : next["costs"])
        materials = materials && cost["have"].is_number() && cost["have"] >= cost["amount"];
      out["player"]["next_rank_ready"] = {{"shards", owned->second.shardcount() >= next.value("shards_required", 0)},
                                          {"materials", materials},
                                          {"level", owned->second.level() >= ranks[position].value("max_level", 0)}};
    }
  }
  out["captain_maneuver"] = OfficerProbeManeuver(spec.captainmaneuverid());
  out["officer_ability"]  = OfficerProbeAbility(spec.officerabilityid(), position);
  out["below_decks"]      = OfficerProbeAbility(spec.belowdecksabilityid(), position);
  out["ranks"]            = std::move(ranks);
  return out;
}

void OfficerProbeWrite()
{
  auto& state    = officer_probe;
  auto  officers = json::array();
  for (const auto& [id, spec] : state.specs)
    officers.push_back(OfficerProbeOfficer(id, spec));

  auto core_stats = json::object();
  for (const auto& [level, spec] : state.core_stats) {
    auto& entry = core_stats[std::to_string(level)] = json::object();
    for (const auto& [stat, value] : std::map<int32_t, float>(spec.stats().begin(), spec.stats().end()))
      entry[std::to_string(stat)] = OfficerProbeNumber(value);
  }
  auto level_costs = json::object();
  for (const auto& [level, spec] : state.level_costs) {
    auto& entry = level_costs[std::to_string(level)] = json::object();
    for (const auto& [rarity, amount] :
         std::map<int32_t, int64_t>(spec.requirements().begin(), spec.requirements().end()))
      entry[std::to_string(rarity)] = amount;
  }
  auto promotions = json::object();
  for (const auto& [rank, spec] : state.promotions) {
    auto costs = json::object();
    for (const auto& [rarity, cost] : spec.costs())
      costs[std::to_string(rarity)] = {{"shards", cost.shardsrequired()},
                                       {"intel", cost.intelcost()},
                                       {"material1", cost.material1cost()},
                                       {"material2", cost.material2cost()}};
    promotions[std::to_string(rank)] = {
        {"max_level", spec.maxlevel()}, {"rating_factor", spec.ratingfactor()}, {"costs", std::move(costs)}};
  }

  auto synergies = json::object();
  for (const auto& [stat, spec] : state.synergies) {
    auto& entry = synergies[std::to_string(stat)] = json::array();
    for (const auto& factor : spec.maneuverfactors())
      entry.push_back({{"factor", OfficerProbeNumber(factor.factor())}, {"total", factor.total()}});
  }
  auto thresholds = json::object();
  for (const auto& [key, spec] : state.thresholds) {
    auto& entry = thresholds[std::to_string(key)] = json::array();
    for (const auto& threshold : spec.thresholds())
      entry.push_back({{"total", threshold.stattotal()}, {"bonus", OfficerProbeNumber(threshold.statbonus())}});
  }
  auto stock = json::array();
  for (const auto& [id, name] : state.resources)
    stock.push_back({{"id", id}, {"name", OfficerProbeOrNull(name)}, {"amount", OfficerProbeHave(id)}});

  const json file = {{"note", "Officer read test: every officer, the player's own ones with rank and next rank."},
                     {"written", static_cast<int64_t>(std::time(nullptr))},
                     {"officers_owned", state.owned.size()},
                     {"ability_text_category", OfficerProbeOrNull(state.ability_category)},
                     {"officers", std::move(officers)},
                     {"stats_by_level", std::move(core_stats)},
                     {"level_costs", std::move(level_costs)},
                     {"promotions", std::move(promotions)},
                     {"synergy_factors", std::move(synergies)},
                     {"bonus_thresholds", std::move(thresholds)},
                     {"stock", std::move(stock)}};

  const auto path      = File::Path(kOfficerProbeFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << file.dump(2, ' ', false, json::error_handler_t::replace);
    if (!out) {
      spdlog::warn("[OfficerProbe] could not write {}", kOfficerProbeFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[OfficerProbe] could not write {}: {}", kOfficerProbeFile, error.message());
  else
    spdlog::info("[OfficerProbe] {} officers written, {} of them the player's, {} abilities", state.specs.size(),
                 state.owned.size(), state.abilities.size());
}

// --- Hook and frame ---

void OfficerProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                             ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      if (!group || std::ranges::find(kOfficerProbeKinds, group->Type()) == kOfficerProbeKinds.end())
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(officer_probe_mutex);
      officer_probe_pending.push_back({group->Type(), {span.begin(), span.end()}});
    }
  return original(_this, parsing_context, service_response, method);
}

// Whether the player is logged in: the game's texts are loaded by then.
bool OfficerProbeLoggedIn()
{
  auto* manager = UserProfileManager::Existing();
  auto* profile = manager ? manager->GetLocalUserProfile() : nullptr;
  return profile && profile->Level() > 0;
}

void OfficerProbeFrame()
{
  std::vector<OfficerProbeBlob> pending;
  {
    std::scoped_lock lock(officer_probe_mutex);
    pending.swap(officer_probe_pending);
  }
  for (const auto& blob : pending)
    OfficerProbeDecode(blob);
  if (officer_probe.specs.empty())
    return;

  if (!officer_probe.queue.empty()) {
    if (OfficerProbeLoggedIn())
      OfficerProbeLookUpTexts();
    return;
  }
  static Throttle throttle(std::chrono::seconds(5));
  if (!throttle.Due())
    return;
  OfficerProbeNameResources();
  if (std::exchange(officer_probe.dirty, false))
    OfficerProbeWrite();
}

bool InstallOfficerProbe()
{
  il2cpp::HookSet hooks("OfficerProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               OfficerProbe_ProcessResultInternal_Hook);
  if (!hooks.Commit())
    return false;
  spdlog::info("[OfficerProbe] read test on: the officers go to {}", kOfficerProbeFile);
  return true;
}
} // namespace

const Feature kOfficerProbe{"OfficerProbe", nullptr, InstallOfficerProbe, OfficerProbeFrame};
