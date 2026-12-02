// [ngo] refinery_all: a button "Alle Reiter raffinieren" next to the game's own bulk refine button in the refinery.
// One click refines every refinery tab in turn, exactly as the player's own click on each tab's bulk refine button
// would: per tab one purchase of the player's selected bundles that are ready, through the game's own
// BulkClaimSelectionByCategory. Before the next tab it waits for the game's answer to the purchase, or for the tab's
// ready count to drop, so the server gets no more requests than by hand. A second click stops it, and so does
// leaving the refinery. The faction claims screen, which uses the same header, gets no button.

#include "config.h"
#include "features/features.h"

#include "game/inventory.h"
#include "game/ui.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace
{
using RefineryAllClock = std::chrono::steady_clock;

// The button and its label, a sibling of the game's bulk refine button. Never destroyed: Unity destroys them with the
// header.
auto& refinery_all_button = *new il2cpp::GcHandle;
auto& refinery_all_image  = *new il2cpp::GcHandle;
auto& refinery_all_label  = *new il2cpp::GcHandle;
// The game's button the mod's one was placed next to, and where it was then.
auto&          refinery_all_anchor = *new il2cpp::GcHandle;
unity::Vector2 refinery_all_anchor_min{}, refinery_all_anchor_max{};
std::string    refinery_all_text;
int32_t        refinery_all_color = -1;
// The button is on screen; the left mouse button was down at the last frame.
bool refinery_all_visible    = false;
bool refinery_all_mouse_down = false;

// What is ready, read once a second while the button shows and no run is going.
RefineryAllClock::time_point refinery_all_counted{};
int32_t                      refinery_all_ready_tabs    = 0;
int32_t                      refinery_all_ready_bundles = 0;

// A run over the tabs.
bool                         refinery_all_running = false;
std::vector<int64_t>         refinery_all_queue;
size_t                       refinery_all_index    = 0;
int32_t                      refinery_all_attempts = 0;
bool                         refinery_all_waiting  = false;
bool                         refinery_all_answered = false;
int32_t                      refinery_all_sent     = 0;
int32_t                      refinery_all_timeouts = 0;
RefineryAllClock::time_point refinery_all_claimed_at{};
int32_t                      refinery_all_tabs_done    = 0;
int32_t                      refinery_all_bundles_done = 0;
// After a run, what it did, until then.
std::string                  refinery_all_result;
RefineryAllClock::time_point refinery_all_result_until{};

constexpr float kRefineryAllWidth    = 430;
constexpr float kRefineryAllGap      = 16;
constexpr float kRefineryAllFontSize = 22;
// A purchase the game has not answered by then counts as lost; two in a row stop the run.
constexpr auto kRefineryAllTimeout = std::chrono::seconds(8);
// The least time between two purchases after the game's answer, and after only the ready count dropped.
constexpr auto kRefineryAllAnswerGap = std::chrono::milliseconds(700);
constexpr auto kRefineryAllDropGap   = std::chrono::milliseconds(1500);
// Purchases of one tab in a row, while each leaves bundles that are still ready.
constexpr int32_t kRefineryAllMaxAttempts = 5;

enum RefineryAllColor : int32_t {
  kRefineryAllReady,
  kRefineryAllNothing,
  kRefineryAllBusy,
};

// The game's shop manager: the MonoSingleton's instance, or else the scene's one, looked for at most every 2 s.
ShopSceneManager* RefineryAllManager()
{
  if (auto* manager = ShopSceneManager::Existing())
    return manager;
  static auto&                        found = *new il2cpp::GcHandle;
  static RefineryAllClock::time_point searched{};
  if (auto* manager = found.Get<ShopSceneManager>(); unity::Alive(manager))
    return manager;
  if (RefineryAllClock::now() - searched < std::chrono::seconds(2))
    return nullptr;
  searched = RefineryAllClock::now();
  auto* manager = unity::FindObject<ShopSceneManager>();
  if (manager)
    found = il2cpp::GcHandle::Strong(manager);
  return manager;
}

// --- The answer to a purchase ---

void ShopSceneManager_OnPurchaseMultipleSuccess_Hook(auto original, ShopSceneManager* _this, il2cpp::Object* bundles)
{
  original(_this, bundles);
  if (refinery_all_running && refinery_all_waiting)
    refinery_all_answered = true;
}

// --- The button ---

void SetRefineryAllLook(const std::string& text, int32_t color)
{
  if (auto* label = refinery_all_label.Get<unity::TMP_Text>(); unity::Alive(label) && text != refinery_all_text) {
    refinery_all_text = text;
    label->SetText(text);
  }
  if (auto* image = refinery_all_image.Get<unity::Image>(); unity::Alive(image) && color != refinery_all_color) {
    refinery_all_color = color;
    if (color == kRefineryAllReady)
      image->SetColor({0.10f, 0.36f, 0.22f, 1});
    else if (color == kRefineryAllBusy)
      image->SetColor({0.50f, 0.36f, 0.08f, 1});
    else
      image->SetColor({0.18f, 0.22f, 0.28f, 1});
  }
}

void HideRefineryAll()
{
  if (auto* button = refinery_all_button.Get<unity::RectTransform>(); unity::Alive(button))
    if (auto* object = button->gameObject())
      object->SetActive(false);
  refinery_all_visible = false;
}

// Builds the button next to `anchor`, the game's bulk refine button, in the header's own font. Null while the header
// has no text up yet; the next tick tries again.
unity::RectTransform* CreateRefineryAllButton(SelectionHeaderWidget* header, unity::RectTransform* anchor)
{
  auto* component = header->As<unity::Component>();
  auto* object    = component ? component->gameObject() : nullptr;
  auto* source    = object ? object->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
  auto* font      = source ? source->font() : nullptr;
  auto* parent    = anchor->parent();
  if (!font || !parent)
    return nullptr;

  il2cpp::GcHandle button, text;
  auto*            button_rect = unity::CreateUiObject("CommunityMod_RefineryAll", parent, button);
  if (!button_rect)
    return nullptr;
  auto* button_object = button.Get<unity::GameObject>();
  // A layout group on the game's row must not move it.
  if (auto* layout = button_object->AddComponent<unity::LayoutElement>())
    layout->SetIgnoreLayout(true);
  // The box takes the click from the game's UI; the frame tick reads it.
  auto* image = button_object->AddComponent<unity::Image>();
  if (image)
    image->SetRaycastTarget(true);

  auto* label_rect = unity::CreateUiObject("RefineryAllText", button_rect, text);
  auto* label      = label_rect ? text.Get<unity::GameObject>()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!label)
    return nullptr;
  label->SetFont(font);
  label->SetFontSize(kRefineryAllFontSize);
  label->SetAlignment(unity::TMP_Text::Alignment::Center);
  label->SetColor({0.92f, 0.95f, 0.97f, 1});
  label->SetRaycastTarget(false);
  label->SetEnableWordWrapping(false);
  label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-12, 0}, {0, 0});
  text.Get<unity::GameObject>()->SetActive(true);

  refinery_all_button = il2cpp::GcHandle::Strong(button_rect);
  refinery_all_image  = image ? il2cpp::GcHandle::Strong(image) : il2cpp::GcHandle();
  refinery_all_label  = il2cpp::GcHandle::Strong(label);
  refinery_all_anchor = il2cpp::GcHandle::Strong(anchor);
  refinery_all_text.clear();
  refinery_all_color = -1;
  refinery_all_anchor_min = {-1, -1};
  spdlog::info("[RefineryAll] button added next to the game's bulk refine button");
  return button_rect;
}

// Keeps the button left of the game's button, as tall as it, on the same anchors.
void PlaceRefineryAll(unity::RectTransform* button, unity::RectTransform* anchor)
{
  const auto offset_min = anchor->offsetMin();
  const auto offset_max = anchor->offsetMax();
  if (offset_min.x == refinery_all_anchor_min.x && offset_min.y == refinery_all_anchor_min.y
      && offset_max.x == refinery_all_anchor_max.x && offset_max.y == refinery_all_anchor_max.y)
    return;
  const auto first = refinery_all_anchor_min.x == -1 && refinery_all_anchor_min.y == -1;
  refinery_all_anchor_min = offset_min;
  refinery_all_anchor_max = offset_max;
  const auto anchor_min   = anchor->anchorMin();
  const auto anchor_max   = anchor->anchorMax();
  // Both horizontal anchors on the game's button's left one, so the offsets measure from the same point.
  button->SetAnchorMin({anchor_min.x, anchor_min.y});
  button->SetAnchorMax({anchor_min.x, anchor_max.y});
  button->SetPivot({1, 0.5f});
  const float right = offset_min.x - kRefineryAllGap;
  button->SetOffsetMin({right - kRefineryAllWidth, offset_min.y});
  button->SetOffsetMax({right, offset_max.y});
  if (first)
    spdlog::info("[RefineryAll] the game's button sits at anchors ({}, {})-({}, {}), offsets ({}, {})-({}, {})",
                 anchor_min.x, anchor_min.y, anchor_max.x, anchor_max.y, offset_min.x, offset_min.y, offset_max.x,
                 offset_max.y);
}

// --- A run over the tabs ---

void CountRefineryAll(ShopSceneManager* manager)
{
  refinery_all_counted       = RefineryAllClock::now();
  refinery_all_ready_tabs    = 0;
  refinery_all_ready_bundles = 0;
  for (const auto category : manager->RefineryCategories())
    if (const auto ready = manager->ReadyBundles(category); ready > 0) {
      ++refinery_all_ready_tabs;
      refinery_all_ready_bundles += ready;
    }
}

void FinishRefineryAll(std::string result)
{
  spdlog::info("[RefineryAll] {} ({} tabs, {} bundles)", result, refinery_all_tabs_done, refinery_all_bundles_done);
  refinery_all_running      = false;
  refinery_all_waiting      = false;
  refinery_all_result       = std::move(result);
  refinery_all_result_until = RefineryAllClock::now() + std::chrono::seconds(5);
  refinery_all_counted      = {};
}

void StartRefineryAll(ShopSceneManager* manager)
{
  refinery_all_queue.clear();
  for (const auto category : manager->RefineryCategories())
    if (manager->ReadyBundles(category) > 0)
      refinery_all_queue.push_back(category);
  if (refinery_all_queue.empty())
    return;
  refinery_all_running      = true;
  refinery_all_index        = 0;
  refinery_all_attempts     = 0;
  refinery_all_waiting      = false;
  refinery_all_timeouts     = 0;
  refinery_all_tabs_done    = 0;
  refinery_all_bundles_done = 0;
  refinery_all_result.clear();
  spdlog::info("[RefineryAll] the player started a run over {} tabs", refinery_all_queue.size());
}

// One step of a run, every tick: waits for the answer to the last purchase, else sends the next one.
void StepRefineryAll(ShopSceneManager* manager)
{
  const auto now = RefineryAllClock::now();
  if (refinery_all_waiting) {
    const auto category = refinery_all_queue[refinery_all_index];
    const auto ready    = manager->ReadyBundles(category);
    const auto elapsed  = now - refinery_all_claimed_at;
    const bool answered = refinery_all_answered && elapsed >= kRefineryAllAnswerGap;
    const bool dropped  = ready < refinery_all_sent && elapsed >= kRefineryAllDropGap;
    if (answered || dropped) {
      refinery_all_waiting  = false;
      refinery_all_timeouts = 0;
      // Bundles left that are still ready, fewer than before: the same tab once more.
      if (ready <= 0 || ready >= refinery_all_sent || refinery_all_attempts >= kRefineryAllMaxAttempts) {
        ++refinery_all_index;
        refinery_all_attempts = 0;
      }
    } else if (elapsed > kRefineryAllTimeout) {
      spdlog::info("[RefineryAll] tab {}: no answer to the purchase after {} s", category,
                   std::chrono::duration_cast<std::chrono::seconds>(kRefineryAllTimeout).count());
      refinery_all_waiting = false;
      ++refinery_all_index;
      refinery_all_attempts = 0;
      if (++refinery_all_timeouts >= 2) {
        FinishRefineryAll("Keine Antwort vom Spiel, angehalten");
        return;
      }
    } else {
      return;
    }
  }
  while (refinery_all_index < refinery_all_queue.size()) {
    const auto category = refinery_all_queue[refinery_all_index];
    const auto ready    = manager->ReadyBundles(category);
    if (ready <= 0) {
      ++refinery_all_index;
      refinery_all_attempts = 0;
      continue;
    }
    if (refinery_all_attempts++ == 0)
      ++refinery_all_tabs_done;
    refinery_all_bundles_done += ready;
    refinery_all_sent       = ready;
    refinery_all_answered   = false;
    refinery_all_waiting    = true;
    refinery_all_claimed_at = now;
    spdlog::info("[RefineryAll] tab {}: refining {} bundles", category, ready);
    manager->BulkClaim(category);
    return;
  }
  FinishRefineryAll(std::format("{} Reiter raffiniert, {} Pakete", refinery_all_tabs_done, refinery_all_bundles_done));
}

void StopRefineryAll(const char* why)
{
  if (refinery_all_running)
    FinishRefineryAll(why);
}

// --- Frame ---

// Every frame while the button shows, as a click is shorter than the tick: the frame the left button goes down
// over it.
bool RefineryAllClicked()
{
  if (!refinery_all_visible) {
    refinery_all_mouse_down = false;
    return false;
  }
  const bool down         = unity::Input::GetMouseButton(0);
  const bool click        = down && !refinery_all_mouse_down;
  refinery_all_mouse_down = down;
  auto* button            = click ? refinery_all_button.Get<unity::RectTransform>() : nullptr;
  return unity::Alive(button) && MouseOver(button);
}

void RefineryAllFrame()
{
  const bool clicked = RefineryAllClicked();
  static Throttle throttle(std::chrono::milliseconds(100));
  if (!clicked && !throttle.Due())
    return;

  auto* header  = Config::Get().ui.refinery_all ? unity::Newest<SelectionHeaderWidget>() : nullptr;
  auto* manager = header && unity::Alive(header) ? RefineryAllManager() : nullptr;
  auto* anchor_component = manager ? header->claimButton() : nullptr;
  auto* anchor = unity::Alive(anchor_component) ? anchor_component->transform()->As<unity::RectTransform>() : nullptr;
  const bool shown = anchor && unity::ActiveAndEnabled(header) && CanvasController::Shows(header)
                     && manager->IsRefiningCategory() && !manager->IsBulkClaimFeatureDisabled();
  if (!shown) {
    StopRefineryAll("Raffinerie verlassen, angehalten");
    HideRefineryAll();
    return;
  }

  auto* button = refinery_all_button.Get<unity::RectTransform>();
  if (!unity::Alive(button) || refinery_all_anchor.Get<unity::RectTransform>() != anchor)
    button = CreateRefineryAllButton(header, anchor);
  if (!button)
    return;
  PlaceRefineryAll(button, anchor);
  if (auto* object = button->gameObject())
    object->SetActive(true);
  refinery_all_visible = true;

  if (clicked) {
    if (refinery_all_running) {
      spdlog::info("[RefineryAll] the player stopped the run");
      FinishRefineryAll(std::format("Abgebrochen nach {} Reitern", refinery_all_tabs_done));
    } else {
      StartRefineryAll(manager);
    }
  }

  if (refinery_all_running) {
    StepRefineryAll(manager);
  }
  if (refinery_all_running) {
    const auto shown_tab = std::min(refinery_all_index + 1, refinery_all_queue.size());
    SetRefineryAllLook(std::format("Raffiniere Reiter {} von {} … abbrechen", shown_tab, refinery_all_queue.size()),
                       kRefineryAllBusy);
    return;
  }
  if (!refinery_all_result.empty() && RefineryAllClock::now() < refinery_all_result_until) {
    SetRefineryAllLook(refinery_all_result, kRefineryAllNothing);
    return;
  }
  if (RefineryAllClock::now() - refinery_all_counted >= std::chrono::seconds(1))
    CountRefineryAll(manager);
  if (refinery_all_ready_tabs == 0)
    SetRefineryAllLook("Alle Reiter raffinieren · nichts bereit", kRefineryAllNothing);
  else
    SetRefineryAllLook(std::format("Alle Reiter raffinieren · {} Reiter, {} Pakete", refinery_all_ready_tabs,
                                   refinery_all_ready_bundles),
                       kRefineryAllReady);
}

void ResetRefineryAll()
{
  refinery_all_running    = false;
  refinery_all_waiting    = false;
  refinery_all_visible    = false;
  refinery_all_mouse_down = false;
  refinery_all_result.clear();
  refinery_all_counted = {};
}

bool InstallRefineryAll()
{
  // Bound and released with its data, so only a header on screen is found.
  unity::Track<SelectionHeaderWidget>("OnDidBindContext", "OnAboutToReleaseContext");
  il2cpp::HookSet hooks("RefineryAll");
  IL2CPP_STAGE(hooks, ShopSceneManager::Class::Method<void(il2cpp::Object*)>("OnPurchaseMultipleSuccess"),
               ShopSceneManager_OnPurchaseMultipleSuccess_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kRefineryAll{"RefineryAll", nullptr, InstallRefineryAll, RefineryAllFrame, ResetRefineryAll};
