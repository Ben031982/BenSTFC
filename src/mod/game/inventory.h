#pragma once

// The inventory, its use and purchase popups, and the shop and gift screens.

#include "server.h"
#include "ui.h"

#include <il2cpp/il2cpp.h>
#include <unity/core.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct InterstitialViewController : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Interstitial", "InterstitialViewController">;
};

// The context of a use, purchase or donation popup.
struct InventoryForPopup : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventoryForPopup">;

  int64_t MaxItemsToUse()
  { return Get<"MaxItemsToUse", int64_t>(); }
  void SetMaxItemsToUse(int64_t value)
  { Set<"MaxItemsToUse">(value); }
  bool IsDonationUse()
  { return Get<"IsDonationUse", bool>(); }
  int64_t AmountOwned()
  { return Get<"AmountOwned", int64_t>(); }
  bool IsChestPurchase()
  { return Get<"IsChestPurchase", bool>(); }
};

struct InventoryUseRowWidget : Widget<InventoryForPopup> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventoryUseRowWidget">;
};

struct InventoryUsePopupContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventoryUsePopupContext">;

  // The job a speedup popup is for; null for other uses.
  Job* ActionableJob()
  { return Get<"ActionableJob", Job*>(); }
};

// The use popup, which also exchanges artifact shards.
struct InventoryUsePopupViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventoryUsePopupViewController">;

  InventoryUsePopupContext* CanvasContext()
  { return Get<"CanvasContext", InventoryUsePopupContext*>(); }
  GenericButtonWidget* oneClickSpeedupButton()
  { return Field<"_oneClickSpeedupButton", GenericButtonWidget*>(); }

  // Only artifact bulk conversion uses this button, not the inventory entry button or single exchanges.
  unity::Component* convertAllButton()
  { return Field<"_convertAllButton", unity::Component*>(); }
};

// An inventory-style list's items. Sort builds the shown list from the sorted copy, through the list's filter, then
// groups it and tells the list to regenerate.
struct InventorySectionContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventorySectionContext">;

  // The items Sort filters and sorts into the shown list. The client's field names for the two lists do not say
  // which is which, so the properties are used.
  il2cpp::List<InventoryItem*>* UnsortedInventoryItemList()
  { return Get<"UnsortedInventoryItemList", il2cpp::List<InventoryItem*>*>(); }
  void Sort()
  { Call<"Sort">(); }
};

// Also the base of the officer roster and the other inventory-style lists.
struct InventoryListViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventoryListViewController">;

  InputFieldWidget* inputField()
  { return Field<"_inputField", InputFieldWidget*>(); }
  // Controls that can sit left of the search box: the Officers screen's total officer level, and the store button.
  unity::Behaviour* totalOfficerLevelWidget()
  { return Field<"_totalOfficerLevelWidget", unity::Behaviour*>(); }
  unity::Behaviour* storeButton()
  { return Field<"_storeButon", unity::Behaviour*>(); }
  InventorySectionContext* CanvasContext()
  { return Get<"CanvasContext", InventorySectionContext*>(); }
};

// The Officers screen's items. Its Sort applies the funnel filter, then sorts as the base does.
struct OfficerInventorySectionContext : InventorySectionContext {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Officers", "OfficerInventorySectionContext">;
};

// The Officers screen's list of officers.
struct OfficerRosterViewController : InventoryListViewController {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "OfficerRosterViewController">;
};

// The ship construction screen's list of hulls.
struct ShipConstructionInventoryListViewController : InventoryListViewController {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Ships", "ShipConstructionInventoryListViewController">;
};

struct Bundle : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.PrimePlatform.Content", "Bundle">;

  int64_t BundleId()
  { return Get<"BundleId", int64_t>(); }
  // Digit.Prime.Shop.BundleType, a struct wrapping the type's number, which picks the name's locale text. Only passed
  // back to the game.
  struct Type {
    int32_t value;
  };
  Type BundleType()
  { return Get<"BundleType", Type>(); }
};

// A store card's data: the offer, and the bucket it came from.
struct BundleContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop", "BundleContext">;

  // A property in current clients; older ones had a readonly field.
  ::Bundle* Bundle()
  { return Get<"Bundle", ::Bundle*>(); }
};

// Item texts. GetNameContext gives the context of any item's name.
struct InventoryItemLocaleSettings : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "", "InventoryItemLocaleSettings">;

  static InventoryItemLocaleSettings* SharedSettings()
  { return Class::Get<"SharedSettings", InventoryItemLocaleSettings*>(); }
  // `context`, when given, is filled instead of a new one.
  LocaleTextContext* GetNameContext(InventoryItem* item, bool short_version, LocaleTextContext* context = nullptr)
  { return Call<"GetNameContext", LocaleTextContext*>(item, short_version, context); }
};

// Digit.Client.Sorting.SelectableListData<InventoryItem>, a struct held inline: the techs as given, and the copy that
// the dropdown filters and sorts and the grid shows.
struct ForbiddenTechListData {
  il2cpp::List<InventoryItem*>* rawList;
  il2cpp::List<InventoryItem*>* sortedList;
  Il2CppObject*                 readonlyList;
  int32_t                       currentIndex;
  int32_t                       lastMovementDirection;
  Il2CppObject*                 comparer;
  unity::DateTime               expiryTime;
};

// The Forbidden Tech screen's data. Sort fills the grid's list from the techs the dropdown keeps.
struct ForbiddenTechManagementContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.ForbiddenTechs", "ForbiddenTechManagementContext">;

  ForbiddenTechListData forbiddenTechList()
  { return Field<"_forbiddenTechList", ForbiddenTechListData>(); }
  void SetCurrentIndex(int32_t index)
  { Call<"SetCurrentIndex">(index); }
};

// The Forbidden Tech screen's texts. A tech's name takes its loca id as the parameter.
struct ForbiddenTechLocaleSettings : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "", "ForbiddenTechLocaleSettings">;

  LocaleTextContext* forbiddenTechNameContext()
  { return Field<"_forbiddenTechNameContext", LocaleTextContext*>(); }
};

// The Forbidden Tech and Chaos Tech screen: the owned techs, sorted by the dropdown at the top right.
struct ForbiddenTechManagementViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.ForbiddenTechs", "ForbiddenTechManagementViewController">;

  ForbiddenTechLocaleSettings* localeSettings()
  { return Field<"_localeSettings", ForbiddenTechLocaleSettings*>(); }
  // The tech grid; its data are InventoryItems.
  BaseListContainer* forbiddenTechList()
  { return Field<"_forbiddenTechList", BaseListContainer*>(); }
  SortWidgetReborn* sortWidget()
  { return Field<"_sortWidget", SortWidgetReborn*>(); }
  // Sorts the techs and regenerates the grid.
  void SortAndRegenerateList()
  { Call<"SortAndRegenerateList">(); }
};

// The store's texts. A card's name is the name context for its bundle's type, with the bundle id as its parameter.
struct BundleDataLocaleSettings : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "", "BundleDataLocaleSettings">;

  static BundleDataLocaleSettings* SharedSettings()
  { return Class::Get<"SharedSettings", BundleDataLocaleSettings*>(); }
  LocaleTextContext* GetNameContext(Bundle::Type bundle_type)
  { return Call<"GetNameContext", LocaleTextContext*>(bundle_type); }
};

// Digit.Client.Serialization.OverridableBool: the serialized flag and the runtime override.
struct OverridableBool {
  bool serialized, current, modified;
};

struct TooltipTrigger : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.Tooltip", "TooltipTrigger">;

  // Every appearance field, so a trigger added beside this one looks and loads the same.
  void CopyAppearance(TooltipTrigger* source)
  {
    SetField<"_showHeader">(source->Field<"_showHeader", OverridableBool>());
    SetField<"_header">(source->Field<"_header", LocaleTextContext*>());
    SetField<"_showDescription">(source->Field<"_showDescription", OverridableBool>());
    SetField<"_description">(source->Field<"_description", LocaleTextContext*>());
    SetField<"_overrideLocale">(source->Field<"_overrideLocale", bool>());
    SetField<"_anchorOverride">(source->Field<"_anchorOverride", int32_t>()); // TooltipAnchor
    SetField<"_sizeOverride">(source->Field<"_sizeOverride", unity::Vector2>());
    SetField<"_positionOverrideTarget">(source->Field<"_positionOverrideTarget", unity::Transform*>());
    SetField<"_positionOverrideOffset">(source->Field<"_positionOverrideOffset", unity::Vector2>());
    SetField<"_isInteractable">(source->Field<"_isInteractable", bool>());
    SetField<"<DescriptionOverrideText>k__BackingField">(
        source->Field<"<DescriptionOverrideText>k__BackingField", Il2CppString*>());
    SetField<"_loader">(source->Field<"_loader", il2cpp::Object*>());
  }
};

// A tooltip trigger with action buttons, such as VIEW RESEARCH.
struct TooltipActionTrigger : TooltipTrigger {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.Tooltip", "TooltipActionTrigger">;
};

// The tooltip on an inventory or shop item. Refresh writes the item into `_tooltipTrigger` and sets up the actions on
// `_tooltipActionTrigger`, labelled from its action locale assets, when it has one.
struct InventoryTooltipTriggerWidget : unity::Component {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inventories", "InventoryTooltipTriggerWidget">;

  TooltipTrigger* tooltipTrigger()
  { return Field<"_tooltipTrigger", TooltipTrigger*>(); }
  TooltipActionTrigger* tooltipActionTrigger()
  { return Field<"_tooltipActionTrigger", TooltipActionTrigger*>(); }
  il2cpp::Object* searchActionLocaleSetting()
  { return Field<"_searchActionLocaleSetting", il2cpp::Object*>(); }
  // Shows the tooltip through `action`, with the action locale assets of `source`.
  void UseActionTrigger(TooltipActionTrigger* action, InventoryTooltipTriggerWidget* source)
  {
    SetField<"_tooltipTrigger">(action);
    SetField<"_tooltipActionTrigger">(action);
    SetField<"_actionLocaleSetting">(source->Field<"_actionLocaleSetting", il2cpp::Object*>());
    SetField<"_searchActionLocaleSetting">(source->searchActionLocaleSetting());
    SetField<"_settings">(source->Field<"_settings", il2cpp::Object*>());
  }
  // Private, and only its own methods can reach it, so the widget's bind path sets up the actions; which of its
  // methods calls it is not visible in the metadata.
  void SetupActionTooltipTrigger()
  { Call<"SetupActionTooltipTrigger">(); }
  void Refresh()
  { Call<"Refresh">(); }
};

// A shop offer.
struct BundleDataWidget : Widget<Bundle> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop", "BundleDataWidget">;

  // ItemState flags; only the one the mod reads is named.
  static constexpr int32_t kCooldownTimerOn = 16384;

  int32_t currentState()
  { return Field<"_currentState", int32_t>(); }
  InventoryTooltipTriggerWidget* invTooltip()
  { return Field<"_invTooltip", InventoryTooltipTriggerWidget*>(); }
  // The list showing the card. OnDidBindContext sets it after the card's tooltip is bound.
  il2cpp::Object* scrollerController()
  { return Field<"_scrollerController", il2cpp::Object*>(); }

  void AuxViewButtonPressedHandler()
  { Call<"AuxViewButtonPressedHandler">(); }
};

struct DrawerContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Prime.SharedFeatures.Scripts.UI.Widgets", "DrawerContext">;

  bool Enabled()
  { return Field<"Enabled", bool>(); }
};

struct DrawerWidget : Widget<DrawerContext> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Prime.SharedFeatures.Scripts.UI.Widgets", "DrawerWidget">;

  void OnOpenButtonClicked()
  { Call<"OnOpenButtonClicked">(); }
};

// A recycling list. Scrolling calls OnValueChangedCallback, which binds the cards in view.
struct SmartScrollerBase : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.UI", "SmartScrollerBase">;

  // Regenerated content can spawn its cards over several frames.
  bool Spawning()
  {
    return Field<"_regeneratingContent", bool>() || Field<"_spawnerCoroutine", il2cpp::Object*>()
           || Field<"_dataHeldWhilstInitializing", il2cpp::Object*>();
  }
  // Binds the cards in view again, as a scroll to where the list already is would.
  void Rebind()
  { Call<"OnValueChangedCallback">(Get<"NormalizedPosition", unity::Vector2>()); }
  // The list the cards show, and the cards spawned for it (fewer than the list when it is long).
  il2cpp::Object* data()
  { return Field<"_data", il2cpp::Object*>(); }
  il2cpp::List<il2cpp::Object*>* instances()
  { return Field<"m_instances", il2cpp::List<il2cpp::Object*>*>(); }
  // The ScrollRect the cards scroll in.
  unity::Component* scrollView()
  { return Field<"_scrollView", unity::Component*>(); }
  int32_t Count()
  { return Get<"Count", int32_t>(); }
  float ScrollPosition()
  { return Get<"ScrollPosition", float>(); }
  void RestoreScrollPosition(float position)
  { Call<"RestoreScrollPosition">(position); }
  // Shows `list` from the top, cards bound through `provider`.
  void ClearAndGenerateContents(il2cpp::Object* provider, il2cpp::Object* list)
  { Call<"ClearAndGenerateContents", void(il2cpp::Object*, il2cpp::Object*)>(provider, list); }
};

// The SmartScrollerBase most lists use; it refreshes one card by its index in the list.
struct SmartScroller : SmartScrollerBase {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.UI", "SmartScroller">;

  // Binds the card showing item `index` of the list again, if one is spawned for it.
  void RefreshItemWithContextIndex(int32_t index)
  { Call<"RefreshItemWithContextIndex">(index); }
};

// The gifts screen; its selection drawer holds bulk claim.
struct ShopListScrollerViewController : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop", "ShopListScrollerViewController">;

  DrawerWidget* selectionDrawerWidget()
  { return Field<"_selectionDrawerWidget", DrawerWidget*>(); }
  SmartScrollerBase* smartScroller()
  { return Field<"_smartScroller", SmartScrollerBase*>(); }
  // The card grid; its data are BundleContexts.
  BaseListContainer* bundleScroller()
  { return Field<"_bundleScroller", BaseListContainer*>(); }
  // Sorts the store's offers again and regenerates the cards; `instant` skips their entry animation.
  void RegenerateSortedBundles(bool instant)
  { Call<"RegenerateSortedBundles">(instant); }
};

// The Alliance Games screen's context. It wraps the shop's context and keeps the store's currency list.
struct AllianceGamesSectionContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Alliances.Games", "AllianceGamesSectionContext">;

  bool HasBundles()
  { return !Get<"IsFetchingBundlesInProgress", bool>() && Get<"BundlesCount", int32_t>() > 0; }
  // Rebuilds the currency list from the store's bundles.
  void UpdateStoreCurrency()
  { Call<"UpdateStoreCurrency">(); }
};

// Its OnContextUpdatedEventCallback override is empty, so it does none of the regular store's context handling.
struct AllianceGamesStoreScrollerViewController : ShopListScrollerViewController {
  using Class =
      il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Alliances.Games", "AllianceGamesStoreScrollerViewController">;

  AllianceGamesSectionContext* AllianceGamesContext()
  { return Get<"AllianceGamesContext", AllianceGamesSectionContext*>(); }
};

// Digit.Prime.Shop.ShopCategory: a small struct with one _flagValue field, not an enum, so the typed lookups reject
// it. The methods that take one are found by name and parameter count and called through the runtime with the
// value's own bytes, which a little-endian int64_t holds in its first four or eight.
using ShopCategoryClass = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.Prime.Shop", "ShopCategory">;

// Shows the shop's reveal sequences and offer popups, and runs the refinery's bulk refine.
struct ShopSceneManager : MonoSingleton<ShopSceneManager> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop", "ShopSceneManager">;

  // The size of a ShopCategory value: 4 or 8 bytes, 4 when the class is missing.
  static uint32_t CategorySize()
  {
    static const uint32_t size = [] {
      uint32_t   alignment = 0;
      auto*      klass     = ShopCategoryClass::Raw();
      const auto value     = klass ? il2cpp_class_value_size(klass, &alignment) : 4;
      return value == 8 ? 8u : 4u;
    }();
    return size;
  }

  // The shop section on screen is a refinery tab.
  bool IsRefiningCategory()
  { return Get<"IsRefiningCategory", bool>(); }
  bool IsBulkClaimFeatureDisabled()
  { return Call<"IsBulkClaimFeatureDisabled", bool>(); }

  // The refinery tabs as ShopCategory values, also the ones not opened yet. RefineryShopCategories is a
  // ShopCategory[] or a List<ShopCategory>; the list is read through its backing array and size.
  std::vector<int64_t> RefineryCategories()
  {
    std::vector<int64_t> categories;
    auto*                collection = Call<"get_RefineryShopCategories", il2cpp::Object*()>();
    if (!collection)
      return categories;
    il2cpp::Object* array = collection;
    int64_t         size  = -1;
    if (il2cpp::ClassName(collection->klass).find("List") != std::string::npos) {
      array = collection->Field<"_items", il2cpp::Object*>();
      size  = collection->Field<"_size", int32_t>();
    }
    if (!array || !il2cpp::ClassName(array->klass).ends_with("ShopCategory[]"))
      return categories;
    auto*      bytes  = reinterpret_cast<il2cpp::Array<uint8_t>*>(array);
    const auto stride = CategorySize();
    const auto count  = size < 0 ? bytes->size() : static_cast<size_t>(size);
    for (size_t index = 0; index < count && index < bytes->size(); ++index) {
      int64_t category = 0;
      std::memcpy(&category, bytes->data() + index * stride, stride);
      categories.push_back(stride == 4 ? static_cast<int64_t>(static_cast<int32_t>(category)) : category);
    }
    return categories;
  }

  // How many of the player's selected bundles in `category` can be refined now.
  int32_t ReadyBundles(int64_t category)
  {
    static const il2cpp::Method method = Class::Method("GetBulkSelectionPurchasableBundlesInCategoryCount", 2);
    if (!method)
      return 0;
    Il2CppObject* reasons = nullptr;
    void*         args[]  = {&category, &reasons, nullptr};
    return il2cpp::detail::FromBoxed<int32_t>(il2cpp::detail::InvokeBoxed(method.Info(), this, args));
  }

  // The player's selected bundles in `category` that can be refined now, at most `limit`: the collection the game
  // returns, or null when the method or its limit parameter changed.
  il2cpp::Object* ReadyBundleList(int64_t category, int32_t limit)
  {
    static const il2cpp::Method method = Class::Method("GetBulkSelectionPurchasableBundlesInCategory", 3);
    const auto*                 info   = method.Info();
    if (!info || info->parameters_count != 3
        || (info->parameters[2]->type != IL2CPP_TYPE_I4 && info->parameters[2]->type != IL2CPP_TYPE_I8))
      return nullptr;
    Il2CppObject* reasons = nullptr;
    int64_t       most    = limit;
    void*         args[]  = {&category, &reasons, &most, nullptr};
    return il2cpp::detail::FromBoxed<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(info, this, args));
  }

  // How many bundles the player has selected in `category`, ready or not, as the header's "x/y" counts them.
  int32_t SelectedBundles(int64_t category)
  {
    static const il2cpp::Method method = Class::Method("GetBulkSelectionBundlesInCategoryCount", 1);
    if (!method)
      return 0;
    void* args[] = {&category, nullptr};
    return il2cpp::detail::FromBoxed<int32_t>(il2cpp::detail::InvokeBoxed(method.Info(), this, args));
  }

  // The shop offers the bundle with this id now; nullopt when the method or its parameter changed.
  std::optional<bool> BundleAvailable(int64_t bundle_id)
  {
    static const il2cpp::Method method = Class::Method("IsBundleAvailable", 1);
    const auto*                 info   = method.Info();
    if (!info || info->parameters_count != 1
        || (info->parameters[0]->type != IL2CPP_TYPE_I8 && info->parameters[0]->type != IL2CPP_TYPE_I4))
      return std::nullopt;
    void* args[] = {&bundle_id, nullptr};
    auto* result = il2cpp::detail::InvokeBoxed(info, this, args);
    if (!result)
      return std::nullopt;
    return *static_cast<bool*>(il2cpp_object_unbox(result));
  }

  // The game's own bulk refine of `category`: one purchase of the player's selected bundles that are ready.
  void BulkClaim(int64_t category)
  {
    static const il2cpp::Method method = Class::Method("BulkClaimSelectionByCategory", 1);
    if (!method)
      return;
    void* args[] = {&category, nullptr};
    il2cpp::detail::InvokeBoxed(method.Info(), this, args);
  }
};

// Digit.Prime.Shop.RefineSelection.SelectionHeaderWidget: the refinery's header with the game's bulk refine button.
// The faction claims screen uses it too.
struct SelectionHeaderWidget : Widget<il2cpp::Object> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Shop.RefineSelection", "SelectionHeaderWidget">;

  // The game's bulk refine button.
  unity::Component* claimButton()
  { return Field<"_claimBundlesButton", unity::Component*>(); }
  // The header's own controls, by what they are: the selection mode, confirm, close, claim and reset buttons and the
  // claim cooldown timer. Any can be null or hidden.
  std::vector<std::pair<const char*, unity::Component*>> Controls()
  {
    return {
        {"selection mode", Field<"_selectionModeButton", unity::Component*>()},
        {"confirm", Field<"_confirmSelectionButton", unity::Component*>()},
        {"close", Field<"_closeButton", unity::Component*>()},
        {"claim", Field<"_claimBundlesButton", unity::Component*>()},
        {"reset", Field<"_resetSelectionButton", unity::Component*>()},
        {"cooldown", Field<"_claimBundlesCooldownTimerWidget", unity::Component*>()},
    };
  }
  // The localizer on the "ready x/y" text.
  unity::Component* selectedText()
  { return Field<"_selectedBundlesTextLocalizer", unity::Component*>(); }
};

// Digit.Prime.Factions.FactionsStoreViewController: the faction shop, one faction tab at a time, with the selection
// header at its bottom.
struct FactionsStoreViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Factions", "FactionsStoreViewController">;

  // The faction tabs on the left.
  il2cpp::Object* tabs()
  { return Field<"_factionsTabController", il2cpp::Object*>(); }
  SelectionHeaderWidget* header()
  { return Field<"_selectionHeaderWidget", SelectionHeaderWidget*>(); }
  // The shop's title ("FOEDERATION SHOP"), naming the faction on screen; empty when it has no text.
  std::string title()
  {
    auto* text = Field<"_storeTitleText", il2cpp::Object*>();
    if (auto* tmp = text ? text->As<unity::TMP_Text>() : nullptr)
      if (auto title = tmp->text(); !title.empty())
        return title;
    // A localizer or another component on the title: the text drawn on its object.
    auto* component = text ? text->As<unity::Component>() : nullptr;
    auto* object    = component ? component->gameObject() : nullptr;
    auto* label     = object ? object->GetComponentInChildren<unity::TMP_Text>() : nullptr;
    return label ? label->text() : std::string();
  }
};

// The forbidden tech inventory tiles and the large selected-item panel.
struct ForbiddenTechInventoryItemWidget : Widget<InventoryItem> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.ForbiddenTechs", "ForbiddenTechInventoryItemWidget">;

  // ForbiddenTechInventoryItemWidget.WidgetType.
  enum class Type : int32_t {
    ScrollerEntry = 0,
    LargeShowcase = 1,
  };

  Type widgetType()
  { return Field<"_widgetType", Type>(); }
  // SmartScroller
  unity::Component* buffListScroller()
  { return Field<"_buffListScroller", unity::Component*>(); }
  TextLocalizer* name()
  { return Field<"_name", TextLocalizer*>(); }
};
