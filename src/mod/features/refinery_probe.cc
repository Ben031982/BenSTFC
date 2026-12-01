// Refinery read test (temporary, spielwiese only): logs how the game's per-tab bulk refine works, to plan a later
// "refine all tabs" button. It only watches. Every hook calls the original first and then writes what it saw to the
// log: which refinery tabs exist, how many bundles the player has selected in each, how many are ready, when the
// player presses the game's own bulk refine button, when the claim goes to the server and how long the button stays
// locked afterwards. It never triggers a claim or a purchase. Remove before release 2.

#include "features/features.h"

#include "game/inventory.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <string>
#include <unordered_map>

namespace
{
// Digit.Prime.Shop.ShopCategory. The underlying type is checked by the typed hooks below; a mismatch is reported
// with the real signature.
enum class ProbeCategory : int32_t {};

using ProbeCategoryClass = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop", "ShopCategory">;
// Digit.Prime.Shop.RefineSelection.SelectionHeaderWidget: the header with the game's bulk refine button.
using ProbeSelectionHeader =
    il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop.RefineSelection", "SelectionHeaderWidget">;

using ProbeClock = std::chrono::steady_clock;

// The category's enum name and number, or only the number when the enum class is missing.
std::string ProbeCategoryName(ProbeCategory category)
{
  const auto value = static_cast<int32_t>(category);
  if (auto* klass = ProbeCategoryClass::Raw()) {
    int64_t raw = value; // Room for a wider enum; the box reads only the enum's own size.
    if (auto* boxed = il2cpp_value_box(klass, &raw))
      if (auto name = il2cpp::ToUtf8(il2cpp::ToString(static_cast<il2cpp::Object*>(boxed))); !name.empty())
        return name + "(" + std::to_string(value) + ")";
  }
  return std::to_string(value);
}

long long ProbeMilliseconds(ProbeClock::time_point since)
{ return std::chrono::duration_cast<std::chrono::milliseconds>(ProbeClock::now() - since).count(); }

// Last logged values per category, so the getters, which the game calls often, log only changes.
auto& probe_selected = *new std::unordered_map<int32_t, int32_t>;
auto& probe_ready    = *new std::unordered_map<int32_t, int32_t>;

ProbeClock::time_point probe_last_scan{};
ProbeClock::time_point probe_last_click{};
ProbeClock::time_point probe_lock_start{};
bool                   probe_clicked = false;
bool                   probe_locked  = false;

// --- What the player selected and what is ready ---

int32_t ShopSceneManager_GetBulkSelectionBundlesInCategoryCount_Probe(auto original, il2cpp::Object* _this,
                                                                      ProbeCategory category)
{
  const auto count = original(_this, category);
  auto [entry, added] = probe_selected.try_emplace(static_cast<int32_t>(category), count);
  if (added || entry->second != count) {
    entry->second = count;
    spdlog::info("[RefineryProbe] {}: {} bundles selected", ProbeCategoryName(category), count);
  }
  return count;
}

int32_t ShopSceneManager_GetBulkSelectionPurchasableBundlesInCategoryCount_Probe(auto original, il2cpp::Object* _this,
                                                                                 ProbeCategory   category,
                                                                                 il2cpp::Object* reasons)
{
  const auto count = original(_this, category, reasons);
  auto [entry, added] = probe_ready.try_emplace(static_cast<int32_t>(category), count);
  if (added || entry->second != count) {
    entry->second = count;
    spdlog::info("[RefineryProbe] {}: {} selected bundles ready to refine", ProbeCategoryName(category), count);
  }
  return count;
}

// --- Which refinery tabs exist, also the ones not opened yet ---

// Reads the selection of every refinery tab once a minute at most, while the refinery is open. The counts come
// through the getter hook above, so unopened tabs show whether the game already knows their selection.
void ProbeScanCategories(il2cpp::Object* manager, il2cpp::Object* categories)
{
  if (!categories || ProbeClock::now() - probe_last_scan < std::chrono::minutes(1))
    return;
  probe_last_scan = ProbeClock::now();

  const auto type = il2cpp::ClassName(categories->klass);
  std::string names;
  int32_t     count = 0;
  auto        visit = [&](int32_t value) {
    const auto category = static_cast<ProbeCategory>(value);
    names += (count++ ? ", " : "") + ProbeCategoryName(category);
    // The hook on this getter logs the count; forget the last value so every tab is logged on each scan.
    probe_selected.erase(value);
    manager->Call<"GetBulkSelectionBundlesInCategoryCount", int32_t(ProbeCategory)>(category);
  };
  if (type.ends_with("[]"))
    for (auto value : il2cpp::Items(reinterpret_cast<il2cpp::Array<int32_t>*>(categories)))
      visit(value);
  else if (categories->HasMethod<int32_t()>("get_Count") && categories->HasMethod<int32_t(int32_t)>("get_Item"))
    for (auto value : il2cpp::Items(static_cast<il2cpp::List<int32_t>*>(categories)))
      visit(value);
  spdlog::info("[RefineryProbe] refinery tabs ({}, {}): {}", type, count, names);
}

il2cpp::Object* ShopSceneManager_get_RefineryShopCategories_Probe(auto original, il2cpp::Object* _this)
{
  auto* categories = original(_this);
  ProbeScanCategories(_this, categories);
  return categories;
}

// --- The game's own bulk refine: button, claim, server call, lock ---

void SelectionHeaderWidget_OnRefineBundlesButtonClicked_Probe(auto original, il2cpp::Object* _this)
{
  probe_last_click = ProbeClock::now();
  probe_clicked    = true;
  spdlog::info("[RefineryProbe] the player pressed the game's bulk refine button");
  original(_this);
}

void ShopSceneManager_BulkClaimSelectionByCategory_Probe(auto original, il2cpp::Object* _this, ProbeCategory category)
{
  if (probe_clicked)
    spdlog::info("[RefineryProbe] claim for {} starts {} ms after the button", ProbeCategoryName(category),
                 ProbeMilliseconds(probe_last_click));
  else
    spdlog::info("[RefineryProbe] claim for {} starts without a button press", ProbeCategoryName(category));
  probe_clicked = false;
  const auto start = ProbeClock::now();
  original(_this, category);
  spdlog::info("[RefineryProbe] claim for {} returned after {} ms", ProbeCategoryName(category),
               ProbeMilliseconds(start));
}

bool ShopSceneManager_TryPurchaseMultipleBundles_Probe(auto original, il2cpp::Object* _this, il2cpp::Object* bundles,
                                                       il2cpp::Object* quantities)
{
  const auto sent = original(_this, bundles, quantities);
  int32_t    count = -1;
  if (bundles && bundles->HasMethod<int32_t()>("get_Count"))
    count = static_cast<il2cpp::List<il2cpp::Object*>*>(bundles)->Count();
  spdlog::info("[RefineryProbe] purchase of {} bundles sent to the server: {}", count, sent ? "yes" : "no");
  return sent;
}

void SelectionHeaderWidget_SetupClaimButtonCooldown_Probe(auto original, il2cpp::Object* _this, bool locked)
{
  original(_this, locked);
  if (locked && !probe_locked)
    probe_lock_start = ProbeClock::now();
  if (locked != probe_locked)
    spdlog::info("[RefineryProbe] bulk refine button {}", locked ? "locked" : "unlocked");
  probe_locked = locked;
}

void SelectionHeaderWidget_ReleaseClaimButtonCooldown_Probe(auto original, il2cpp::Object* _this)
{
  original(_this);
  if (probe_locked)
    spdlog::info("[RefineryProbe] bulk refine button released after {} ms", ProbeMilliseconds(probe_lock_start));
  probe_locked = false;
}

// Each hook goes in its own set: a signature the game changed only drops that one hook, and the report names the real
// signature.
void ProbeCommit(il2cpp::HookSet& hooks, const char* what)
{
  if (!hooks.Commit())
    spdlog::warn("[RefineryProbe] could not watch the {}", what);
}

bool InstallRefineryProbe()
{
  {
    il2cpp::HookSet hooks("RefineryProbe selection count");
    IL2CPP_STAGE(hooks, ShopSceneManager::Method<int32_t(ProbeCategory)>("GetBulkSelectionBundlesInCategoryCount"),
                 ShopSceneManager_GetBulkSelectionBundlesInCategoryCount_Probe);
    ProbeCommit(hooks, "selection count");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe ready count");
    IL2CPP_STAGE(hooks,
                 ShopSceneManager::Method<int32_t(ProbeCategory, il2cpp::Object*)>(
                     "GetBulkSelectionPurchasableBundlesInCategoryCount"),
                 ShopSceneManager_GetBulkSelectionPurchasableBundlesInCategoryCount_Probe);
    ProbeCommit(hooks, "ready count");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe tabs");
    IL2CPP_STAGE(hooks, ShopSceneManager::Method<il2cpp::Object*()>("get_RefineryShopCategories"),
                 ShopSceneManager_get_RefineryShopCategories_Probe);
    ProbeCommit(hooks, "refinery tabs");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe button");
    IL2CPP_STAGE(hooks, ProbeSelectionHeader::Method<void()>("OnRefineBundlesButtonClicked"),
                 SelectionHeaderWidget_OnRefineBundlesButtonClicked_Probe);
    ProbeCommit(hooks, "bulk refine button");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe claim");
    IL2CPP_STAGE(hooks, ShopSceneManager::Method<void(ProbeCategory)>("BulkClaimSelectionByCategory"),
                 ShopSceneManager_BulkClaimSelectionByCategory_Probe);
    ProbeCommit(hooks, "claim");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe purchase");
    IL2CPP_STAGE(hooks,
                 ShopSceneManager::Method<bool(il2cpp::Object*, il2cpp::Object*)>("TryPurchaseMultipleBundles"),
                 ShopSceneManager_TryPurchaseMultipleBundles_Probe);
    ProbeCommit(hooks, "purchase");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe button lock");
    IL2CPP_STAGE(hooks, ProbeSelectionHeader::Method<void(bool)>("SetupClaimButtonCooldown"),
                 SelectionHeaderWidget_SetupClaimButtonCooldown_Probe);
    IL2CPP_STAGE(hooks, ProbeSelectionHeader::Method<void()>("ReleaseClaimButtonCooldown"),
                 SelectionHeaderWidget_ReleaseClaimButtonCooldown_Probe);
    ProbeCommit(hooks, "button lock");
  }
  // Whatever could be watched is enough for a read test.
  return true;
}
} // namespace

const Feature kRefineryProbe{"RefineryProbe", nullptr, InstallRefineryProbe};
