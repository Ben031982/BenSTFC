// Temporary store read test, on its own branch only and never part of a release: writes what the game received for
// the store's offers to community_patch_store_probe.json, for a one-time look at the store tabs (bundle ids, cost
// per pull, contents with ids, pity, validity) and the card names the store shows for each bundle id. It reads only
// what the game receives anyway when a store tab opens, asks the server for nothing and never buys or clicks.

#include "features/features.h"
#include "file.h"

#include "game/inventory.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimePlatform.Content.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <cstdint>
#include <ctime>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
namespace content = Digit::PrimePlatform::Content;
using json        = nlohmann::ordered_json;

constexpr std::string_view kStoreProbeFile = "community_patch_store_probe.json";

// Store groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct StoreProbeBlob {
  PlatformEntityGroup::Kind kind;
  std::vector<uint8_t>      bytes;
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

void StoreProbeDecode(const StoreProbeBlob& blob)
{
  ++store_probe_responses;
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
    }
    std::string summary;
    for (const auto& [category, count] : categories)
      summary += std::format("{}{} {}", summary.empty() ? "" : ", ", category.empty() ? "(none)" : category, count);
    spdlog::info("[StoreProbe] {} offers: {}", bundles.bundles__size(), summary);
  }
  store_probe_dirty = true;
}

// The store's card name for a bundle: the name text for its type, with the bundle id as the parameter.
std::string StoreProbeCardName(Bundle* bundle)
{
  auto* settings = BundleDataLocaleSettings::SharedSettings();
  auto* context  = settings ? settings->GetNameContext(bundle->BundleType()) : nullptr;
  if (!context)
    return {};
  auto* id = il2cpp::NewString(std::to_string(bundle->BundleId()));
  return LocaleUtilities::Localize(context->Identifier(), context->Category(), reinterpret_cast<Il2CppObject*>(id));
}

void StoreProbeWrite()
{
  json file = {{"note", "Store read test: what the game received for the store tabs opened in this session."},
               {"written", static_cast<int64_t>(std::time(nullptr))},
               {"responses", store_probe_responses},
               {"store_groups", store_probe_groups},
               {"screens", store_probe_screens},
               {"card_names", store_probe_names},
               {"bundles", store_probe_bundles}};
  const auto path      = File::Path(kStoreProbeFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << file.dump(2);
    if (!out) {
      spdlog::warn("[StoreProbe] could not write {}", kStoreProbeFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[StoreProbe] could not write {}: {}", kStoreProbeFile, error.message());
}

void StoreProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                           ServiceResponse* service_response, MethodInfo* method)
{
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
