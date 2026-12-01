// Refinery read test (temporary, spielwiese only): logs how the game's per-tab bulk refine works, to plan a later
// "refine all tabs" button. It only watches. Every hook calls the original and then writes what it saw to the log:
// which refinery tabs exist, how many bundles the player has selected in each, how many are ready, when the player
// presses the game's own bulk refine button, when the claim goes to the server and how long the button stays locked
// afterwards. It never triggers a claim or a purchase. Remove before release 2.
//
// The client folds methods with identical machine code into one, so a hook can also run for unrelated methods.
// Every hook therefore checks that its receiver is the class it watches and otherwise only passes the call through.
// Tiny property getters are never hooked: the tab list is read by calling the getter instead.

#include "features/features.h"

#include "game/inventory.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <string>
#include <unordered_map>
#include <utility>

namespace
{
// Digit.Prime.Shop.ShopCategory, only for its names in the log.
using ProbeCategoryClass = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop", "ShopCategory">;
// Digit.Prime.Shop.RefineSelection.SelectionHeaderWidget: the header with the game's bulk refine button.
using ProbeSelectionHeader =
    il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop.RefineSelection", "SelectionHeaderWidget">;

using ProbeClock = std::chrono::steady_clock;

// Whether `object` is an instance of `expected`, so a hook on folded code acts only for its own class.
bool ProbeIs(Il2CppClass* expected, il2cpp::Object* object)
{ return expected && object && il2cpp_class_is_assignable_from(expected, object->klass); }

// The category's enum name and number, or only the number when the enum class is missing.
std::string ProbeCategoryName(int32_t value)
{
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
bool                   probe_scanning = false;
bool                   probe_clicked  = false;
bool                   probe_locked   = false;

// --- Which refinery tabs exist, also the ones not opened yet ---

// Reads the refinery tab list from the game's shop manager once a minute at most and asks it for every tab's
// selection. The counts come through the hook below, so unopened tabs show whether the game already knows them.
void ProbeScanCategories(il2cpp::Object* manager)
{
  if (probe_scanning || ProbeClock::now() - probe_last_scan < std::chrono::minutes(1))
    return;
  probe_last_scan = ProbeClock::now();
  probe_scanning  = true;

  // The count getter is called the way generated code calls it, through its hooked native entry: the typed Call
  // rejects the ShopCategory enum.
  static const il2cpp::Method count_method = ShopSceneManager::Method("GetBulkSelectionBundlesInCategoryCount", 1);
  using CountFn = int32_t (*)(il2cpp::Object*, int32_t, const MethodInfo*);
  auto* count_fn = reinterpret_cast<CountFn>(count_method.Pointer());

  auto*       categories = manager->Call<"get_RefineryShopCategories", il2cpp::Object*()>();
  const auto  type       = categories ? il2cpp::ClassName(categories->klass) : std::string("null");
  std::string names;
  int32_t     count = 0;
  auto        visit = [&](int32_t value) {
    names += (count++ ? ", " : "") + ProbeCategoryName(value);
    // Forget the last value so every tab is logged on each scan.
    probe_selected.erase(value);
    if (count_fn)
      count_fn(manager, value, count_method.Info());
  };
  // A ShopCategory[] is read directly; a List<ShopCategory> through its backing array and size, since the typed
  // get_Item rejects the enum too. Anything else is only named in the log.
  auto read_array = [&](il2cpp::Object* array, int32_t size) {
    if (!array || !il2cpp::ClassName(array->klass).ends_with("ShopCategory[]"))
      return;
    auto* values = reinterpret_cast<il2cpp::Array<int32_t>*>(array);
    for (int32_t index = 0; index < size && std::cmp_less(index, values->size()); ++index)
      visit((*values)[static_cast<size_t>(index)]);
  };
  if (categories && type.ends_with("ShopCategory[]"))
    read_array(categories, static_cast<int32_t>(reinterpret_cast<il2cpp::Array<int32_t>*>(categories)->size()));
  else if (categories && type.find("List") != std::string::npos)
    read_array(categories->Field<"_items", il2cpp::Object*>(), categories->Field<"_size", int32_t>());
  spdlog::info("[RefineryProbe] refinery tabs ({}, {}): {}", type, count, names);
  probe_scanning = false;
}

// --- What the player selected and what is ready ---

int32_t ShopSceneManager_GetBulkSelectionBundlesInCategoryCount_Probe(auto original, il2cpp::Object* _this,
                                                                      int32_t category)
{
  const auto count = original(_this, category);
  if (!ProbeIs(ShopSceneManager::Raw(), _this))
    return count;
  auto [entry, added] = probe_selected.try_emplace(category, count);
  if (added || entry->second != count) {
    entry->second = count;
    spdlog::info("[RefineryProbe] {}: {} bundles selected", ProbeCategoryName(category), count);
  }
  ProbeScanCategories(_this);
  return count;
}

int32_t ShopSceneManager_GetBulkSelectionPurchasableBundlesInCategoryCount_Probe(auto original, il2cpp::Object* _this,
                                                                                 int32_t          category,
                                                                                 il2cpp::Object** reasons)
{
  const auto count = original(_this, category, reasons);
  if (!ProbeIs(ShopSceneManager::Raw(), _this))
    return count;
  auto [entry, added] = probe_ready.try_emplace(category, count);
  if (added || entry->second != count) {
    entry->second = count;
    spdlog::info("[RefineryProbe] {}: {} selected bundles ready to refine", ProbeCategoryName(category), count);
  }
  return count;
}

// --- The game's own bulk refine: button, claim, server call, lock ---

void SelectionHeaderWidget_OnRefineBundlesButtonClicked_Probe(auto original, il2cpp::Object* _this)
{
  if (ProbeIs(ProbeSelectionHeader::Raw(), _this)) {
    probe_last_click = ProbeClock::now();
    probe_clicked    = true;
    spdlog::info("[RefineryProbe] the player pressed the game's bulk refine button");
  }
  original(_this);
}

void ShopSceneManager_BulkClaimSelectionByCategory_Probe(auto original, il2cpp::Object* _this, int32_t category)
{
  if (!ProbeIs(ShopSceneManager::Raw(), _this)) {
    original(_this, category);
    return;
  }
  if (probe_clicked)
    spdlog::info("[RefineryProbe] claim for {} starts {} ms after the button", ProbeCategoryName(category),
                 ProbeMilliseconds(probe_last_click));
  else
    spdlog::info("[RefineryProbe] claim for {} starts without a button press", ProbeCategoryName(category));
  probe_clicked    = false;
  const auto start = ProbeClock::now();
  original(_this, category);
  spdlog::info("[RefineryProbe] claim for {} returned after {} ms", ProbeCategoryName(category),
               ProbeMilliseconds(start));
}

bool ShopSceneManager_TryPurchaseMultipleBundles_Probe(auto original, il2cpp::Object* _this, il2cpp::Object* bundles,
                                                       il2cpp::Object* quantities)
{
  const auto sent = original(_this, bundles, quantities);
  if (!ProbeIs(ShopSceneManager::Raw(), _this))
    return sent;
  int32_t count = -1;
  if (bundles && bundles->HasMethod<int32_t()>("get_Count"))
    count = static_cast<il2cpp::List<il2cpp::Object*>*>(bundles)->Count();
  spdlog::info("[RefineryProbe] purchase of {} bundles ({}) sent to the server: {}", count,
               bundles ? il2cpp::ClassName(bundles->klass) : std::string("null"), sent ? "yes" : "no");
  return sent;
}

void SelectionHeaderWidget_SetupClaimButtonCooldown_Probe(auto original, il2cpp::Object* _this, bool locked)
{
  original(_this, locked);
  if (!ProbeIs(ProbeSelectionHeader::Raw(), _this))
    return;
  if (locked && !probe_locked)
    probe_lock_start = ProbeClock::now();
  if (locked != probe_locked)
    spdlog::info("[RefineryProbe] bulk refine button {}", locked ? "locked" : "unlocked");
  probe_locked = locked;
}

void SelectionHeaderWidget_ReleaseClaimButtonCooldown_Probe(auto original, il2cpp::Object* _this)
{
  original(_this);
  if (!ProbeIs(ProbeSelectionHeader::Raw(), _this))
    return;
  if (probe_locked)
    spdlog::info("[RefineryProbe] bulk refine button released after {} ms", ProbeMilliseconds(probe_lock_start));
  probe_locked = false;
}

// Each hook goes in its own set: a method the game changed only drops that one hook.
void ProbeCommit(il2cpp::HookSet& hooks, const char* what)
{
  if (!hooks.Commit())
    spdlog::warn("[RefineryProbe] could not watch the {}", what);
}

bool InstallRefineryProbe()
{
  // The ShopCategory methods are looked up by name and parameter count: the typed check rejects that enum.
  {
    il2cpp::HookSet hooks("RefineryProbe selection count");
    IL2CPP_STAGE(hooks, ShopSceneManager::Method("GetBulkSelectionBundlesInCategoryCount", 1),
                 ShopSceneManager_GetBulkSelectionBundlesInCategoryCount_Probe);
    ProbeCommit(hooks, "selection count");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe ready count");
    IL2CPP_STAGE(hooks, ShopSceneManager::Method("GetBulkSelectionPurchasableBundlesInCategoryCount", 2),
                 ShopSceneManager_GetBulkSelectionPurchasableBundlesInCategoryCount_Probe);
    ProbeCommit(hooks, "ready count");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe button");
    IL2CPP_STAGE(hooks, ProbeSelectionHeader::Method<void()>("OnRefineBundlesButtonClicked"),
                 SelectionHeaderWidget_OnRefineBundlesButtonClicked_Probe);
    ProbeCommit(hooks, "bulk refine button");
  }
  {
    il2cpp::HookSet hooks("RefineryProbe claim");
    IL2CPP_STAGE(hooks, ShopSceneManager::Method("BulkClaimSelectionByCategory", 1),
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
