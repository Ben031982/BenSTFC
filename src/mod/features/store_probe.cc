// Store read test for the STFC Planner export, built with the read tests only (-Dread-tests) and never part of a
// release: writes what the game received for the store's offers to community_patch_store_probe.json (bundle ids,
// cost per pull, contents with ids, pity, validity) and the card names the store shows for each bundle id. It reads
// only what the game receives anyway when a store tab opens, asks the server for nothing and never buys or clicks.
// It also writes community_patch_resource_probe.json: for every resource id in the store's offers, a few ids asked
// about by name, and every id of the resource list the server sends at login (when it sends one), what the game's own
// resource data says (internal name, German name, subtype, grade, rarity, what a token holds), and the OPS level.
// And community_patch_names_probe.json: the card name of every offer whose type a store tab has shown, the texts the
// store's group and bucket keys localize to, and the officer and planetary base building data the server sends at
// login, with the German names the game's locale gives them.

#include "features/features.h"
#include "file.h"

#include "game/battle.h"
#include "game/inventory.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimePlatform.Content.pb.h>
#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <ctime>
#include <deque>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
namespace content = Digit::PrimePlatform::Content;
namespace models  = Digit::PrimeServer::Models;
using json        = nlohmann::ordered_json;

constexpr std::string_view kStoreProbeFile         = "community_patch_store_probe.json";
constexpr std::string_view kStoreProbeResourcesFile = "community_patch_resource_probe.json";
constexpr std::string_view kStoreProbeNamesFile     = "community_patch_names_probe.json";
// Ids asked about by name that no store offer may hold.
constexpr std::array<int64_t, 6> kStoreProbeAskedIds{156323681, 970475396, 1970361654, 3175891366, 743985951,
                                                     4272690020};
// How many resource ids are looked up per frame.
constexpr size_t kStoreProbeLookupsPerFrame = 200;

// Store groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct StoreProbeBlob {
  PlatformEntityGroup::Kind kind;
  std::vector<uint8_t>      bytes;
  // A game server group (resource, officer or planetary base specs); `kind` is then unused.
  bool              server      = false;
  EntityGroup::Kind server_kind = EntityGroup::Kind::ResourceSpecs;
};
std::mutex                  store_probe_mutex;
std::vector<StoreProbeBlob> store_probe_pending;

// What was read this session. Game thread only.
json store_probe_bundles = json::object(); // bundle id -> bundle
json store_probe_groups  = json::object(); // store group id -> group
json store_probe_names   = json::object(); // bundle id -> card name
json store_probe_screens = json::array();  // the cards each store screen showed, in order
int  store_probe_responses = 0;
bool store_probe_dirty     = false;

// Resource ids to look up, those looked up, and what was found. Game thread only.
std::set<int64_t> store_probe_wanted{kStoreProbeAskedIds.begin(), kStoreProbeAskedIds.end()};
std::set<int64_t> store_probe_looked_up;
json              store_probe_resources       = json::object(); // id -> resource
size_t            store_probe_spec_list_ids   = 0;              // ids in the server's resource list, if it sent one
bool              store_probe_resources_dirty = false;

// Names. Game thread only.
// Bundle type (as the offers name it) -> the store's name text for that type, learned from the cards a tab shows.
std::map<std::string, std::pair<std::string, std::string>> store_probe_name_contexts;
json store_probe_all_names  = json::object(); // bundle id -> card name, for every offer of a learned type
json store_probe_key_names  = json::object(); // store group or bucket key -> localized text
json store_probe_officers   = json::object(); // officer id -> officer
json store_probe_buildings  = json::object(); // planetary base building id -> building
// Officers and buildings whose name is still to be looked up: {true for a building, id}.
std::deque<std::pair<bool, int64_t>> store_probe_name_queue;
std::string                          store_probe_buildings_form; // which message the building specs parsed as
bool                                 store_probe_names_dirty = false;

json StoreProbeItems(const content::ContentItemList& list)
{
  auto items = json::array();
  for (const auto& item : list.items())
    items.push_back({{"id", item.id()},
                     {"type", item.type()},
                     {"quantity", item.quantity()},
                     {"level", item.level()},
                     {"reward_index", item.rewardidx()}});
  return items;
}

json StoreProbeResources(const google::protobuf::RepeatedPtrField<content::Resource>& resources)
{
  auto list = json::array();
  for (const auto& resource : resources)
    list.push_back({{"id", resource.id()},
                    {"type", resource.type()},
                    {"amount", resource.amount()},
                    {"amount_old", resource.amountold()},
                    {"amount_ulong", resource.amountulong()},
                    {"unavailable_display_mode", resource.unavailabledisplaymode()}});
  return list;
}

json StoreProbeTime(bool has, int64_t seconds)
{ return has && seconds > 0 ? json(seconds) : json(nullptr); }

json StoreProbeBundle(const content::Bundle& bundle)
{
  auto cost = json::array();
  for (const auto& entry : bundle.cost())
    cost.push_back({{"quantity", entry.quantity()}, {"resources", StoreProbeResources(entry.cost_())}});

  const auto& content = bundle.content();
  auto        dynamic = json::array();
  for (const auto& list : content.dynamic())
    dynamic.push_back(StoreProbeItems(list));
  auto customized = json::array();
  for (const auto& set : content.customized())
    customized.push_back({{"set_index", set.setidx()}, {"items", StoreProbeItems(set.contents())}});

  const auto& metadata = bundle.metadata();
  const auto& bucket   = metadata.bucket();
  const auto& details  = bundle.offerdetails();
  auto        groups   = json::array();
  for (const auto id : bundle.storegroupids())
    groups.push_back(id);

  return {{"bundle_id", bundle.bundleid()},
          {"type", bundle.bundletypestring()},
          {"category", bundle.category()},
          {"store_group_ids", std::move(groups)},
          {"priority", bundle.priority()},
          {"sort_order", bundle.sortorder()},
          {"special", bundle.isspecial()},
          {"chained_offer", bundle.ischainedoffer()},
          {"player_lifecycle", bundle.isplayerlifecycle()},
          {"custom_quantity", bundle.allowcustomquantity()},
          {"pity_cap", bundle.pitycap()},
          {"pity_count", bundle.pitycount()},
          {"external_id", bundle.externalid()},
          {"cost", std::move(cost)},
          {"requirements", StoreProbeResources(bundle.requirements())},
          {"content",
           {{"dynamic", std::move(dynamic)},
            {"static", StoreProbeItems(content.static_())},
            {"gifts", StoreProbeItems(content.gifts())},
            {"showcase", StoreProbeItems(content.showcase())},
            {"multiplied", StoreProbeItems(content.multiplied())},
            {"inviter", StoreProbeItems(content.inviter())},
            {"customized", std::move(customized)}}},
          {"offer",
           {{"bonus_label", details.bonuslabel()},
            {"bonus_value", details.bonusvalue()},
            {"uses_left", details.validcount()},
            {"same_left", details.sameremainingcount()},
            {"same_left_visible", details.sameremainingcountvisible()},
            {"cooldown", details.cooldownconfigured()},
            {"valid_from", StoreProbeTime(details.has_validfromtimestamp(), details.validfromtimestamp().seconds())},
            {"valid_until",
             StoreProbeTime(details.has_validuntiltimestamp(), details.validuntiltimestamp().seconds())}}},
          {"metadata",
           {{"bucket", {{"id", bucket.id()}, {"trans_id", bucket.transid()}, {"art_id", bucket.artid()}}},
            {"bundle_multiplier", metadata.bundlemultiplier()},
            {"secondary_bundle_id", metadata.secondarybundleid()},
            {"value_label", metadata.valuelabel()},
            {"asset_id", metadata.assetid()},
            {"color", metadata.color()}}}};
}

// A platform id as a number; 0 for ids that are not plain numbers.
int64_t StoreProbeNumber(const std::string& id)
{
  int64_t value = 0;
  for (const char c : id) {
    if (c < '0' || c > '9' || value > (INT64_MAX - 9) / 10)
      return 0;
    value = value * 10 + (c - '0');
  }
  return value;
}

void StoreProbeWant(const std::string& id)
{
  if (const auto value = StoreProbeNumber(id); value > 0)
    store_probe_wanted.insert(value);
}

// Every resource id an offer names: its contents, its cost and its requirements.
void StoreProbeWantBundle(const content::Bundle& bundle)
{
  const auto want_items = [](const content::ContentItemList& list) {
    for (const auto& item : list.items())
      if (item.type() == "resource")
        StoreProbeWant(item.id());
  };
  const auto& content = bundle.content();
  for (const auto& list : content.dynamic())
    want_items(list);
  for (const auto& set : content.customized())
    want_items(set.contents());
  want_items(content.static_());
  want_items(content.gifts());
  want_items(content.showcase());
  want_items(content.multiplied());
  want_items(content.inviter());
  for (const auto& entry : bundle.cost())
    for (const auto& resource : entry.cost_())
      StoreProbeWant(resource.id());
  for (const auto& resource : bundle.requirements())
    if (resource.type() == "resource")
      StoreProbeWant(resource.id());
}

constexpr std::array<const char*, 6> kStoreProbeRarities{"base", "common", "uncommon", "rare", "epic", "legendary"};

template <size_t N> json StoreProbeEnum(const std::array<const char*, N>& names, int32_t value)
{ return value >= 0 && static_cast<size_t>(value) < N ? json(names[value]) : json(value); }

void StoreProbeDecodeOfficers(const std::vector<uint8_t>& bytes)
{
  models::StaticSyncOfficerSpecsResponse specs;
  if (!specs.ParseFromArray(bytes.data(), static_cast<int>(bytes.size()))) {
    spdlog::warn("[StoreProbe] the officer specs do not parse ({} bytes)", bytes.size());
    return;
  }
  for (const auto& [id, spec] : specs.officerspecs()) {
    const auto key = std::to_string(id);
    if (store_probe_officers.contains(key))
      continue;
    store_probe_officers[key] = {{"id", id},
                                 {"spec_id", spec.id()},
                                 {"loca_id", spec.idrefs().locaid()},
                                 {"rarity", StoreProbeEnum(kStoreProbeRarities, static_cast<int32_t>(spec.rarity()))},
                                 {"faction", static_cast<int32_t>(spec.faction())},
                                 {"faction_id", spec.factionid()},
                                 {"class", static_cast<int32_t>(spec.officerclasstype())},
                                 {"officer_type", static_cast<int32_t>(spec.officertype())},
                                 {"shards_to_unlock", spec.shardstounlock()},
                                 {"name_de", nullptr},
                                 {"name_source", nullptr}};
    store_probe_name_queue.emplace_back(false, id);
  }
  store_probe_names_dirty = true;
  spdlog::info("[StoreProbe] officer specs from the server: {} officers", specs.officerspecs_size());
}

// How many of `specs` look like real buildings: an id and a name.
int StoreProbePlausibleBuildings(const models::PlanetaryStaticSpecs& specs)
{
  int count = 0;
  for (const auto& spec : specs.planetarybasespecs())
    count += spec.id() > 0 && !spec.buildingname().empty();
  return count;
}

// The group may hold the planetary specs bare or wrapped in their sync response; whichever parses into more
// plausible buildings is taken, and the file says which.
void StoreProbeDecodeBuildings(const std::vector<uint8_t>& bytes)
{
  models::StaticSyncPlanetarySpecsResponse wrapped;
  models::PlanetaryStaticSpecs             bare;
  const int  size        = static_cast<int>(bytes.size());
  const int  as_wrapped  = wrapped.ParseFromArray(bytes.data(), size)
                               ? StoreProbePlausibleBuildings(wrapped.planetarystaticspecs())
                               : -1;
  const int  as_bare     = bare.ParseFromArray(bytes.data(), size) ? StoreProbePlausibleBuildings(bare) : -1;
  const bool use_wrapped = as_wrapped >= as_bare;
  spdlog::info("[StoreProbe] planetary specs ({} bytes): {} buildings wrapped, {} bare", bytes.size(), as_wrapped,
               as_bare);
  if (std::max(as_wrapped, as_bare) <= 0)
    return;
  store_probe_buildings_form = use_wrapped ? "StaticSyncPlanetarySpecsResponse" : "PlanetaryStaticSpecs";
  const auto& specs          = use_wrapped ? wrapped.planetarystaticspecs() : bare;
  for (const auto& spec : specs.planetarybasespecs()) {
    const auto key = std::to_string(spec.id());
    if (spec.id() <= 0 || store_probe_buildings.contains(key))
      continue;
    store_probe_buildings[key] = {{"id", spec.id()},
                                  {"building_name", spec.buildingname()},
                                  {"ref", spec.ref()},
                                  {"loca_id", spec.idrefs().locaid()},
                                  {"art_file", spec.idrefs().artfilereference()},
                                  {"building_type", spec.buildingtype()},
                                  {"category", spec.category()},
                                  {"rarity", spec.rarity()},
                                  {"has_pieces", spec.haspieces()},
                                  {"name_de", nullptr},
                                  {"name_source", nullptr}};
    store_probe_name_queue.emplace_back(true, spec.id());
  }
  store_probe_names_dirty = true;
}

void StoreProbeDecode(const StoreProbeBlob& blob)
{
  ++store_probe_responses;
  if (blob.server && blob.server_kind == EntityGroup::Kind::OfficerSpecs) {
    StoreProbeDecodeOfficers(blob.bytes);
    return;
  }
  if (blob.server && blob.server_kind == EntityGroup::Kind::PlanetaryStaticSpecs) {
    StoreProbeDecodeBuildings(blob.bytes);
    return;
  }
  if (blob.server) {
    models::StaticSyncResourceSpecsResponse specs;
    if (!specs.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size()))) {
      spdlog::warn("[StoreProbe] the resource list does not parse ({} bytes)", blob.bytes.size());
      return;
    }
    for (const auto& [id, spec] : specs.resourcespecs())
      if (id > 0)
        store_probe_wanted.insert(id);
    store_probe_spec_list_ids += specs.resourcespecs_size();
    spdlog::info("[StoreProbe] resource list from the server: {} ids", specs.resourcespecs_size());
    return;
  }
  if (blob.kind == PlatformEntityGroup::Kind::StoreGroups) {
    content::StoreGroups groups;
    if (!groups.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size()))) {
      spdlog::warn("[StoreProbe] store groups do not parse ({} bytes)", blob.bytes.size());
      return;
    }
    for (const auto& group : groups.storegroups_())
      store_probe_groups[std::to_string(group.id())] = {{"id", group.id()},
                                                        {"name", group.name()},
                                                        {"trans_id", group.transid()},
                                                        {"sort_order", group.sortorder()}};
    spdlog::info("[StoreProbe] {} store groups", groups.storegroups__size());
  } else {
    content::Bundles bundles;
    if (!bundles.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size()))) {
      spdlog::warn("[StoreProbe] store offers do not parse ({} bytes)", blob.bytes.size());
      return;
    }
    std::map<std::string, int> categories;
    for (const auto& bundle : bundles.bundles_()) {
      store_probe_bundles[std::to_string(bundle.bundleid())] = StoreProbeBundle(bundle);
      ++categories[bundle.category()];
      StoreProbeWantBundle(bundle);
    }
    std::string summary;
    for (const auto& [category, count] : categories)
      summary += std::format("{}{} {}", summary.empty() ? "" : ", ", category.empty() ? "(none)" : category, count);
    spdlog::info("[StoreProbe] {} offers: {}", bundles.bundles__size(), summary);
  }
  store_probe_dirty = true;
}

// The store's card name for a bundle: the name text for its type, with the bundle id as the parameter.
// The text for the bundle's type is remembered for the offers' type name, so that every offer of that type can be
// named, its tab open or not.
std::string StoreProbeCardName(Bundle* bundle)
{
  auto* settings = BundleDataLocaleSettings::SharedSettings();
  auto* context  = settings ? settings->GetNameContext(bundle->BundleType()) : nullptr;
  if (!context)
    return {};
  const auto key = std::to_string(bundle->BundleId());
  const auto found = store_probe_bundles.find(key);
  const auto type  = found != store_probe_bundles.end() ? found->value("type", std::string()) : std::string();
  if (!type.empty() && !store_probe_name_contexts.contains(type)) {
    store_probe_name_contexts[type] = {context->Identifier(), context->Category()};
    spdlog::info("[StoreProbe] name text for {} offers: {}/{}", type, context->Category(), context->Identifier());
  }
  auto* id = il2cpp::NewString(key);
  return LocaleUtilities::Localize(context->Identifier(), context->Category(), reinterpret_cast<Il2CppObject*>(id));
}

// The first identifier and category the game's locale has a text for, as {text, "category/identifier"}; empty when
// none has one. An unknown identifier localizes to itself.
std::pair<std::string, std::string> StoreProbeLocalize(const std::vector<std::string>& identifiers,
                                                      const std::vector<std::string>& categories)
{
  for (const auto& identifier : identifiers) {
    if (identifier.empty())
      continue;
    for (const auto& category : categories) {
      auto* context = LocaleTextContext::New(identifier, category);
      auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
      if (!text.empty() && text != identifier)
        return {std::move(text), category + "/" + identifier};
    }
  }
  return {};
}

// Categories to try for the store's group and bucket keys: the store's own name text categories first.
std::vector<std::string> StoreProbeStoreCategories()
{
  std::vector<std::string> categories;
  for (const auto& [type, context] : store_probe_name_contexts)
    if (std::find(categories.begin(), categories.end(), context.second) == categories.end())
      categories.push_back(context.second);
  for (const char* category : {"store", "shop", "bundles", "bundle", "offers", "store_groups"})
    if (std::find(categories.begin(), categories.end(), category) == categories.end())
      categories.emplace_back(category);
  return categories;
}

// Names a bounded number of offers, store keys, officers and buildings not named yet.
void StoreProbeName()
{
  size_t budget = kStoreProbeLookupsPerFrame;
  for (const auto& [key, bundle] : store_probe_bundles.items()) {
    if (budget == 0)
      return;
    if (store_probe_all_names.contains(key))
      continue;
    const auto found = store_probe_name_contexts.find(bundle.value("type", std::string()));
    if (found == store_probe_name_contexts.end())
      continue;
    --budget;
    store_probe_all_names[key] = LocaleUtilities::Localize(found->second.first, found->second.second,
                                                           reinterpret_cast<Il2CppObject*>(il2cpp::NewString(key)));
    store_probe_names_dirty    = true;
  }

  std::vector<std::string> keys;
  for (const auto& [id, group] : store_probe_groups.items())
    keys.push_back(group.value("trans_id", std::string()));
  for (const auto& [id, bundle] : store_probe_bundles.items())
    keys.push_back(bundle["metadata"]["bucket"].value("trans_id", std::string()));
  // Store keys are tried again once a tab has taught the store's own categories.
  const auto categories = StoreProbeStoreCategories();
  const auto tried      = std::to_string(categories.size());
  for (const auto& key : keys) {
    if (key.empty() || budget == 0)
      continue;
    if (auto found = store_probe_key_names.find(key);
        found != store_probe_key_names.end() && (!(*found)["text"].is_null() || (*found)["tried"] == tried))
      continue;
    budget -= std::min<size_t>(budget, categories.size());
    auto [text, source]        = StoreProbeLocalize({key}, categories);
    store_probe_key_names[key] = {{"text", text.empty() ? json(nullptr) : json(text)},
                                  {"source", source.empty() ? json(nullptr) : json(source)},
                                  {"tried", tried}};
    store_probe_names_dirty    = true;
  }

  for (; budget > 0 && !store_probe_name_queue.empty(); --budget) {
    const auto [building, id] = store_probe_name_queue.front();
    store_probe_name_queue.pop_front();
    auto&      entry = (building ? store_probe_buildings : store_probe_officers)[std::to_string(id)];
    const auto loca  = std::to_string(entry.value("loca_id", int64_t{0}));
    std::pair<std::string, std::string> found;
    if (building)
      found = StoreProbeLocalize({entry.value("building_name", std::string()), entry.value("ref", std::string()),
                                  "building_name_" + loca, "planetary_base_building_name_" + loca,
                                  "planetary_building_name_" + loca},
                                 {"planetary_base", "planetary", "planetarybase", "haven", "buildings"});
    else
      found = StoreProbeLocalize({"officer_name_" + loca, "officer_short_name_" + loca, "officer_name_" +
                                  std::to_string(id)},
                                 {"officers", "officer", "officer_names"});
    if (!found.first.empty()) {
      entry["name_de"]     = found.first;
      entry["name_source"] = found.second;
    }
    store_probe_names_dirty = true;
  }
}

// The player's OPS level; 0 while the profile is not there.
int32_t StoreProbeOpsLevel()
{
  auto* manager = UserProfileManager::Existing();
  auto* profile = manager ? manager->GetLocalUserProfile() : nullptr;
  return profile ? profile->Level() : 0;
}

// The game's SpecService, taken from a battle report header; null while the game keeps none.
SpecService* StoreProbeSpecs()
{
  auto* manager = BattleResultsManager::Instance();
  auto* service = manager ? manager->service() : nullptr;
  auto* list    = service ? service->Headers() : nullptr;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list)))
    if (auto* specs = header ? header->specService() : nullptr)
      return specs;
  return nullptr;
}

constexpr std::array<const char*, 18> kStoreProbeSubtypes{
    "none",  "soft",     "hard",        "raw_material",     "refined_material",  "token",
    "intel", "faction_point", "speedup_token", "resource_batch", "daily", "material",
    "peace_shield_token", "peace_shield", "scrapped_material", "territory_capture", "cosmetics_shard", "rating"};
// What the game's resource data says about `id`; null when the game has no such resource.
json StoreProbeResource(SpecService* specs, int64_t id)
{
  auto* spec = specs->Call<"GetResourceSpec", il2cpp::Object*>(id);
  if (!spec)
    return nullptr;
  auto*         refs = spec->Field<"idRefs_", IdRefs*>();
  const int64_t loca = refs ? refs->locaId() : 0;

  // The name the game shows: the resource name text for its localization id, as the mining card reads it.
  std::string name, source;
  for (const int64_t key : {loca, id}) {
    if (key <= 0 || !name.empty())
      continue;
    const auto identifier = "resource_name_" + std::to_string(key);
    for (const char* category : {"materials", "resources", "resource"}) {
      auto* context = LocaleTextContext::New(identifier, category);
      auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
      // An unknown identifier localizes to itself.
      if (!text.empty() && text != identifier) {
        name   = std::move(text);
        source = std::string(category) + "/" + identifier;
        break;
      }
    }
  }

  // A token's contents: the resource batch parameters, oneof case 14.
  json       token      = nullptr;
  const auto params_case = spec->Field<"paramsCase_", int32_t>();
  if (auto* params = params_case == 14 ? spec->Field<"params_", il2cpp::Object*>() : nullptr)
    token = {{"resource_id", params->Field<"resourceId_", int64_t>()},
             {"amount", params->Field<"resourceAmount_", int64_t>()}};

  return {{"id", id},
          {"resource_id", il2cpp::ToUtf8(spec->Field<"resourceId_", Il2CppString*>())},
          {"name_internal", il2cpp::ToUtf8(spec->Field<"name_", Il2CppString*>())},
          {"name_de", name},
          {"name_source", source},
          {"loca_id", loca},
          {"subtype", StoreProbeEnum(kStoreProbeSubtypes, spec->Field<"subtype_", int32_t>())},
          {"grade", spec->Field<"grade_", int32_t>()},
          {"rarity", StoreProbeEnum(kStoreProbeRarities, spec->Field<"rarity_", int32_t>())},
          {"params_case", params_case},
          {"token", std::move(token)}};
}

// Looks up a bounded number of the ids not looked up yet.
void StoreProbeLookUp()
{
  if (store_probe_looked_up.size() >= store_probe_wanted.size())
    return;
  auto* specs = StoreProbeSpecs();
  if (!specs)
    return;
  size_t done = 0;
  for (const auto id : store_probe_wanted) {
    if (done >= kStoreProbeLookupsPerFrame)
      break;
    if (!store_probe_looked_up.insert(id).second)
      continue;
    ++done;
    try {
      store_probe_resources[std::to_string(id)] = StoreProbeResource(specs, id);
    } catch (const std::exception& e) {
      store_probe_resources[std::to_string(id)] = {{"id", id}, {"error", e.what()}};
    }
  }
  store_probe_resources_dirty = true;
  if (store_probe_looked_up.size() >= store_probe_wanted.size())
    spdlog::info("[StoreProbe] {} resource ids looked up", store_probe_looked_up.size());
}

void StoreProbeWriteFile(std::string_view name, const json& file)
{
  const auto path      = File::Path(name);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << file.dump(2);
    if (!out) {
      spdlog::warn("[StoreProbe] could not write {}", name);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[StoreProbe] could not write {}: {}", name, error.message());
}

void StoreProbeWriteResources()
{
  StoreProbeWriteFile(kStoreProbeResourcesFile,
                      {{"note", "Resource read test: the game's own resource data for the ids in the store's offers."},
                       {"written", static_cast<int64_t>(std::time(nullptr))},
                       {"ops_level", StoreProbeOpsLevel()},
                       {"server_resource_list_ids", store_probe_spec_list_ids},
                       {"looked_up", store_probe_looked_up.size()},
                       {"resources", store_probe_resources}});
}

void StoreProbeWriteNames()
{
  auto contexts = json::object();
  for (const auto& [type, context] : store_probe_name_contexts)
    contexts[type] = {{"category", context.second}, {"identifier", context.first}};
  StoreProbeWriteFile(kStoreProbeNamesFile,
                      {{"note", "Names read test: card names, store key texts, officers and planetary buildings."},
                       {"written", static_cast<int64_t>(std::time(nullptr))},
                       {"ops_level", StoreProbeOpsLevel()},
                       {"card_name_texts", std::move(contexts)},
                       {"card_names", store_probe_all_names},
                       {"store_key_names", store_probe_key_names},
                       {"officers", store_probe_officers},
                       {"buildings_form", store_probe_buildings_form},
                       {"buildings", store_probe_buildings}});
}

void StoreProbeWrite()
{
  json file = {{"note", "Store read test: what the game received for the store tabs opened in this session."},
               {"written", static_cast<int64_t>(std::time(nullptr))},
               {"ops_level", StoreProbeOpsLevel()},
               {"responses", store_probe_responses},
               {"store_groups", store_probe_groups},
               {"screens", store_probe_screens},
               {"card_names", store_probe_names},
               {"bundles", store_probe_bundles}};
  StoreProbeWriteFile(kStoreProbeFile, file);
}

void StoreProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                           ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      const auto kind = group ? group->Type() : EntityGroup::Kind::ResourceSpecs;
      if (!group || (kind != EntityGroup::Kind::ResourceSpecs && kind != EntityGroup::Kind::OfficerSpecs &&
                     kind != EntityGroup::Kind::PlanetaryStaticSpecs))
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(store_probe_mutex);
      store_probe_pending.push_back({PlatformEntityGroup::Kind::Json, {span.begin(), span.end()}, true, kind});
    }
  if (service_response && !service_response->Is<ServiceResponse>())
    if (auto* platform = service_response->As<PlatformServiceResponse>())
      for (auto* group : il2cpp::Items(platform->EntityGroups())) {
        const auto kind = group ? group->Type() : PlatformEntityGroup::Kind::Json;
        if (kind != PlatformEntityGroup::Kind::StoreOffers && kind != PlatformEntityGroup::Kind::StoreGroups)
          continue;
        auto* bytes = group->Group();
        if (!bytes)
          continue;
        const auto       span = bytes->Span();
        std::scoped_lock lock(store_probe_mutex);
        store_probe_pending.push_back({kind, {span.begin(), span.end()}});
      }
  return original(_this, parsing_context, service_response, method);
}

// Records the cards a store screen shows, in order, with their names. Runs whenever a store tab sorts its offers.
void StoreProbe_RegenerateSortedBundles_Hook(auto original, ShopListScrollerViewController* _this, bool instant)
{
  original(_this, instant);
  try {
    auto* grid  = _this->bundleScroller();
    auto* shown = grid ? grid->data() : nullptr;
    auto  cards = json::array();
    for (auto* item : il2cpp::Items(shown)) {
      auto* card   = item ? item->As<BundleContext>() : nullptr;
      auto* bundle = card ? card->Bundle() : item ? item->As<Bundle>() : nullptr;
      if (!bundle)
        continue;
      const auto id   = bundle->BundleId();
      auto       name = StoreProbeCardName(bundle);
      store_probe_names[std::to_string(id)] = name;
      cards.push_back({{"bundle_id", id}, {"name", std::move(name)}});
    }
    const auto screen = il2cpp::ClassName(reinterpret_cast<Il2CppObject*>(_this)->klass);
    spdlog::info("[StoreProbe] {} shows {} cards", screen, cards.size());
    store_probe_screens.push_back({{"screen", screen}, {"cards", std::move(cards)}});
    store_probe_dirty = true;
  } catch (const std::exception& e) {
    spdlog::warn("[StoreProbe] reading the cards failed: {}", e.what());
  }
}

void StoreProbeFrame()
{
  std::vector<StoreProbeBlob> pending;
  {
    std::scoped_lock lock(store_probe_mutex);
    pending.swap(store_probe_pending);
  }
  for (const auto& blob : pending)
    StoreProbeDecode(blob);
  if (std::exchange(store_probe_dirty, false))
    StoreProbeWrite();
  StoreProbeName();
  if (std::exchange(store_probe_names_dirty, false))
    StoreProbeWriteNames();
  StoreProbeLookUp();
  // Written once every wanted id is looked up, and again when more come in.
  if (store_probe_resources_dirty && store_probe_looked_up.size() >= store_probe_wanted.size()) {
    store_probe_resources_dirty = false;
    StoreProbeWriteResources();
  }
}

bool InstallStoreProbe()
{
  il2cpp::HookSet hooks("StoreProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), StoreProbe_ProcessResultInternal_Hook);
  IL2CPP_STAGE(hooks, ShopListScrollerViewController::Class::Method<void(bool)>("RegenerateSortedBundles"),
               StoreProbe_RegenerateSortedBundles_Hook);
  if (!hooks.Commit())
    return false;
  spdlog::info("[StoreProbe] read test on: store tabs opened go to {}", kStoreProbeFile);
  return true;
}
} // namespace

const Feature kStoreProbe{"StoreProbe", nullptr, InstallStoreProbe, StoreProbeFrame};
