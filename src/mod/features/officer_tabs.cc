// [ngo] officer_tabs: own tabs on the officer presets screen (Offizier-Voreinstellungen), stage 1.
//   - Above the list: "Alle", the own tabs and "Ohne Reiter" with their counts, "+" and "Reiter bearbeiten".
//   - At each preset, right of its pencil, a tag naming its tab; a click opens a small list to put it into a tab.
//   - "Reiter bearbeiten" opens a window to rename, move (< >) and delete the tabs and to add one.
// The game's list stays as it is: the scroller gets a copy with the rows of the chosen tab, when the game fills it
// (SmartScrollerBase.ClearAndGenerateContents) and when a tab is chosen. A refresh of one row by its index in the
// game's list is mapped to the copy. The tabs are kept per preset slot in community_patch_officer_presets.toml, on
// this PC only; nothing is sent to the server.

#include "config.h"
#include "features/features.h"
#include "features/officer_tabs.h"
#include "file.h"
#include "game/officers.h"
#include "game/ui.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using PresetList = il2cpp::List<OfficerPresetItemContext*>;

constexpr std::string_view kOfficerTabsFile = "community_patch_officer_presets.toml";

// Sizes in the screen's canvas units, where a preset's row is about 1290 wide and 160 high.
constexpr float kOfficerTabsBar     = 60;
constexpr float kOfficerTabsGap     = 8;
constexpr float kOfficerTabsFont    = 26;
constexpr float kOfficerTabsSmall   = 20;
constexpr float kOfficerTabsChip    = 26;
constexpr float kOfficerTabsTag     = 17;
constexpr float kOfficerTabsRow     = 52;
constexpr float kOfficerTabsDialogW = 820;

constexpr unity::Color kOfficerTabsWhite{0.89f, 0.93f, 0.96f, 1};
constexpr unity::Color kOfficerTabsGrey{0.56f, 0.64f, 0.72f, 1};
constexpr unity::Color kOfficerTabsBlue{0.42f, 0.66f, 1, 1};
constexpr unity::Color kOfficerTabsYellow{1, 0.84f, 0.29f, 1};
constexpr unity::Color kOfficerTabsRed{1, 0.54f, 0.54f, 1};
constexpr unity::Color kOfficerTabsOn{0.16f, 0.39f, 0.72f, 1};
constexpr unity::Color kOfficerTabsOff{0.08f, 0.14f, 0.23f, 0.95f};
constexpr unity::Color kOfficerTabsButton{0.12f, 0.25f, 0.42f, 1};
constexpr unity::Color kOfficerTabsGreen{0.12f, 0.6f, 0.23f, 1};
constexpr unity::Color kOfficerTabsRedBox{0.29f, 0.14f, 0.16f, 1};
constexpr unity::Color kOfficerTabsPanel{0.05f, 0.09f, 0.15f, 0.98f};
constexpr unity::Color kOfficerTabsShade{0, 0, 0, 0.55f};
constexpr unity::Color kOfficerTabsInput{0.07f, 0.12f, 0.2f, 1};
constexpr unity::Color kOfficerTabsChipOn{0.23f, 0.18f, 0.06f, 0.95f};
constexpr unity::Color kOfficerTabsChipOff{0.11f, 0.16f, 0.24f, 0.95f};
constexpr unity::Color kOfficerTabsWarn{0.17f, 0.12f, 0.06f, 1};

enum class OfficerTabsAction : uint8_t {
  kSelect,
  kAdd,
  kEdit,
  kAssign,
  kMoveLeft,
  kMoveRight,
  kDelete,
  kConfirmDelete,
  kCancelDelete,
  kAddInDialog,
  kDone,
};

struct OfficerTabsControl {
  il2cpp::GcHandle  rect;
  OfficerTabsAction action;
  int64_t           value;
};

struct OfficerTabsChip {
  il2cpp::GcHandle rect;
  il2cpp::GcHandle label;
  std::string      text;
  int64_t          slot = officer_tabs::kNoSlot;
};

officer_tabs::State officer_tabs_state;
bool                officer_tabs_loaded = false;
// The screen, its scroller and the game's list, from the last time the game filled it; the copy the scroller shows.
auto& officer_tabs_view     = *new il2cpp::GcHandle;
auto& officer_tabs_scroller = *new il2cpp::GcHandle;
auto& officer_tabs_full     = *new il2cpp::GcHandle;
auto& officer_tabs_shown    = *new il2cpp::GcHandle;
// The mod's own UI: the bar above the list, the list of tabs at a tag, the window to edit the tabs.
auto& officer_tabs_font   = *new il2cpp::GcHandle;
auto& officer_tabs_bar    = *new il2cpp::GcHandle;
auto& officer_tabs_popup  = *new il2cpp::GcHandle;
auto& officer_tabs_dialog = *new il2cpp::GcHandle;
// The game's scroll area, made lower by the bar's height once; its top edge before.
auto&          officer_tabs_scroll = *new il2cpp::GcHandle;
unity::Vector2 officer_tabs_scroll_top{};
// Where the scroll area was, in its parent's space, when the bar was placed above it.
unity::Rect officer_tabs_bar_box{};

auto& officer_tabs_bar_controls    = *new std::vector<OfficerTabsControl>;
auto& officer_tabs_popup_controls  = *new std::vector<OfficerTabsControl>;
auto& officer_tabs_dialog_controls = *new std::vector<OfficerTabsControl>;
auto& officer_tabs_chips           = *new std::map<Il2CppObject*, OfficerTabsChip>;
// Per tab in the window, its name field.
auto& officer_tabs_fields = *new std::vector<std::pair<int64_t, il2cpp::GcHandle>>;

std::vector<int64_t> officer_tabs_slots;
int64_t              officer_tabs_popup_slot = officer_tabs::kNoSlot;
int64_t              officer_tabs_deleting   = 0;
int64_t              officer_tabs_focus      = 0;
bool                 officer_tabs_bar_dirty  = true;
bool                 officer_tabs_mouse      = false;
bool                 officer_tabs_active     = false;

void OfficerTabsDestroy(il2cpp::GcHandle& handle)
{
  if (auto* rect = handle.Get<unity::RectTransform>(); unity::Alive(rect))
    if (auto* object = rect->gameObject())
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);
  handle = il2cpp::GcHandle();
}

// --- The file ---

void OfficerTabsLoad()
{
  officer_tabs_loaded = true;
  const auto      path = File::Path(kOfficerTabsFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    officer_tabs_state = officer_tabs::Defaults();
    spdlog::info("[OfficerTabs] no {} yet; starting with PvE, PvP, Basisraid and Armada", kOfficerTabsFile);
    return;
  }
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name    = path.u8string();
    officer_tabs_state = officer_tabs::FromToml(
        toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())));
    spdlog::info("[OfficerTabs] read {} tabs and {} presets in them from {}", officer_tabs_state.tabs.size(),
                 officer_tabs_state.assigned.size(), kOfficerTabsFile);
  } catch (const std::exception& exception) {
    officer_tabs_state = officer_tabs::Defaults();
    spdlog::warn("[OfficerTabs] could not read {}: {}; starting with the four tabs", kOfficerTabsFile,
                 exception.what());
  }
}

void OfficerTabsSave()
{
  std::ostringstream text;
  text << "# Reiter der Offizier-Voreinstellungen (NGO-Mod), nur auf diesem PC. Die Mod schreibt diese Datei selbst.\n"
       << "# assigned: Slot-Nummer der Voreinstellung = Nummer ihres Reiters.\n\n"
       << officer_tabs::ToToml(officer_tabs_state) << '\n';
  const auto path      = File::Path(kOfficerTabsFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text.str();
    if (!file) {
      spdlog::warn("[OfficerTabs] could not write {}", kOfficerTabsFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[OfficerTabs] could not replace {}: {}", kOfficerTabsFile, error.message());
}

// --- The list ---

std::vector<int64_t> OfficerTabsSlots(PresetList* full)
{
  std::vector<int64_t> slots;
  for (auto* item : il2cpp::Items(full))
    slots.push_back(item ? item->SlotId() : officer_tabs::kNoSlot);
  return slots;
}

// The copy with the rows of the chosen tab, in the game's order; null when it cannot be made.
PresetList* OfficerTabsFill(PresetList* full)
{
  auto* shown = officer_tabs_shown.Get<PresetList>();
  if (!shown || shown->klass != full->klass) {
    shown              = full->GetRange(0, 0);
    officer_tabs_shown = il2cpp::GcHandle::Strong(shown);
  }
  if (!shown)
    return nullptr;
  shown->Clear();
  officer_tabs_slots = OfficerTabsSlots(full);
  for (const auto row : officer_tabs::Shown(officer_tabs_state, officer_tabs_slots, officer_tabs_state.Selected()))
    shown->Add(il2cpp::At(full, row));
  return shown;
}

// What the scroller gets to show: the copy when the game fills the presets screen's scroller with its whole list.
il2cpp::Object* OfficerTabsList(SmartScrollerBase* scroller, il2cpp::Object* provider, il2cpp::Object* list)
{
  if (!list || !provider || !Config::Get().ui.officer_tabs)
    return list;
  auto* view = provider->As<OfficerPresetsViewController>();
  if (!view)
    return list;
  auto* context = view->Context();
  auto* full    = context ? context->PresetsItemsContext() : nullptr;
  if (!full || static_cast<il2cpp::Object*>(full) != list)
    return list;
  if (!officer_tabs_loaded)
    OfficerTabsLoad();
  officer_tabs_view      = il2cpp::GcHandle::Weak(view);
  officer_tabs_scroller  = il2cpp::GcHandle::Weak(scroller);
  officer_tabs_full      = il2cpp::GcHandle::Weak(full);
  officer_tabs_bar_dirty = true;
  auto* shown            = OfficerTabsFill(full);
  return shown ? static_cast<il2cpp::Object*>(shown) : list;
}

void SmartScrollerBase_ClearAndGenerateContents_Hook(auto original, SmartScrollerBase* _this, il2cpp::Object* provider,
                                                     il2cpp::Object* list)
{
  original(_this, provider, OfficerTabsList(_this, provider, list));
}

// A row's index in the game's list as an index in the copy the scroller shows: -1 when the tab does not show it.
// Nothing for any other scroller.
std::optional<int32_t> OfficerTabsIndex(SmartScrollerBase* scroller, int32_t index)
{
  auto* shown = officer_tabs_shown.Get<PresetList>();
  if (!shown || scroller->data() != static_cast<il2cpp::Object*>(shown))
    return std::nullopt;
  auto*   item     = il2cpp::At(officer_tabs_full.Get<PresetList>(), index);
  int32_t position = 0;
  for (auto* row : il2cpp::Items(shown)) {
    if (item && row == item)
      return position;
    ++position;
  }
  return -1;
}

void SmartScroller_RefreshItemWithContextIndex_Hook(auto original, SmartScroller* _this, int32_t index)
{
  if (const auto mapped = OfficerTabsIndex(_this, index)) {
    if (*mapped >= 0)
      original(_this, *mapped);
    return;
  }
  original(_this, index);
}

// Shows the chosen tab: the scroller fills itself again from the game's list, and the hook puts in the copy.
void OfficerTabsShow()
{
  auto* view     = officer_tabs_view.Get<OfficerPresetsViewController>();
  auto* scroller = officer_tabs_scroller.Get<SmartScrollerBase>();
  auto* full     = officer_tabs_full.Get<PresetList>();
  if (unity::Alive(view) && scroller && full)
    scroller->ClearAndGenerateContents(view, full);
  officer_tabs_bar_dirty = true;
}

// --- Building UI ---

// Builds from the top left of `parent`, in the screen's canvas units.
struct OfficerTabsBuilder {
  unity::Transform*                parent;
  il2cpp::Object*                  font;
  std::vector<OfficerTabsControl>* controls;

  unity::RectTransform* Rect(const char* name, float x, float y, float w, float h, unity::Transform* in = nullptr)
  {
    il2cpp::GcHandle root;
    auto*            rect = unity::CreateUiObject(name, in ? in : parent, root);
    if (rect)
      rect->Place({0, 1}, {0, 1}, {0, 1}, {w, h}, {x, -y});
    return rect;
  }

  static void Show(unity::RectTransform* rect)
  {
    if (auto* object = rect ? rect->gameObject() : nullptr)
      object->SetActive(true);
  }

  unity::TMP_Text* Text(float x, float y, float w, float h, std::string_view text, float size, unity::Color color,
                        bool center = false, unity::Transform* in = nullptr)
  {
    auto* rect  = Rect("NgoText", x, y, w, h, in);
    auto* label = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label)
      return nullptr;
    label->SetFont(font);
    label->SetFontSize(size);
    label->SetColor(color);
    label->SetAlignment(center ? unity::TMP_Text::Alignment::Center : unity::TMP_Text::Alignment::Left);
    label->SetRaycastTarget(false);
    label->SetEnableWordWrapping(false);
    label->SetRichText(true);
    label->SetText(text);
    Show(rect);
    return label;
  }

  unity::RectTransform* Box(float x, float y, float w, float h, unity::Color color, bool raycast = false)
  {
    auto* rect = Rect("NgoBox", x, y, w, h);
    if (auto* image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr) {
      image->SetColor(color);
      image->SetRaycastTarget(raycast);
    }
    Show(rect);
    return rect;
  }

  void Button(float x, float y, float w, float h, std::string_view label, unity::Color background,
              unity::Color color, OfficerTabsAction action, int64_t value = 0, float size = kOfficerTabsSmall)
  {
    auto* rect = Box(x, y, w, h, background, true);
    if (!rect)
      return;
    Text(0, 0, w, h, label, size, color, true, rect);
    controls->push_back({il2cpp::GcHandle::Strong(rect), action, value});
  }

  // The width `text` takes at `size`.
  float Width(std::string_view text, float size)
  {
    auto* label = Text(0, 0, 10, 10, text, size, kOfficerTabsWhite);
    if (!label)
      return 0;
    const float width = label->preferredWidth();
    if (auto* object = label->gameObject())
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);
    return width;
  }

  unity::TMP_InputField* Input(float x, float y, float w, float h, const std::string& text)
  {
    auto* rect   = Rect("NgoInput", x, y, w, h);
    auto* object = rect ? rect->gameObject() : nullptr;
    auto* image  = object ? object->AddComponent<unity::Image>() : nullptr;
    if (!image)
      return nullptr;
    image->SetColor(kOfficerTabsInput);
    image->SetRaycastTarget(true);
    il2cpp::GcHandle area_root;
    auto*            area = unity::CreateUiObject("Text Area", rect, area_root);
    if (!area)
      return nullptr;
    area->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-20, -4}, {0, 0});
    area->gameObject()->AddComponent<unity::RectMask2D>();
    auto* label = Text(0, 0, 0, 0, "", kOfficerTabsFont, kOfficerTabsWhite, false, area);
    if (!label)
      return nullptr;
    if (auto* label_rect = label->gameObject()->GetComponent<unity::RectTransform>())
      label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
    label->SetRichText(false);
    Show(area);
    auto* field = object->AddComponent<unity::TMP_InputField>();
    if (!field)
      return nullptr;
    field->Set<"textViewport">(static_cast<il2cpp::Object*>(area));
    field->Set<"textComponent">(static_cast<il2cpp::Object*>(label));
    field->Set<"targetGraphic">(static_cast<il2cpp::Object*>(image));
    field->Set<"characterLimit">(static_cast<int32_t>(officer_tabs::kNameLength));
    field->Set<"customCaretColor">(true);
    field->Set<"caretColor">(kOfficerTabsWhite);
    field->Set<"caretWidth">(2);
    field->Set<"selectionColor">(unity::Color{0.36f, 0.56f, 0.84f, 0.5f});
    field->Set<"text">(il2cpp::NewString(text));
    Show(rect);
    return field;
  }
};

// Anchors a child at its parent's pivot, so the child's position is in the parent's local space, the space
// RectIn measures in.
unity::Vector2 OfficerTabsOrigin(unity::RectTransform* parent)
{
  const auto area = parent->rect();
  return {area.width > 0 ? -area.x / area.width : 0.5f, area.height > 0 ? -area.y / area.height : 0.5f};
}

std::string OfficerTabsCount(std::string_view name, int32_t count)
{ return std::string(name) + "  <size=75%><color=#9FB6CF>" + std::to_string(count) + "</color></size>"; }

il2cpp::Object* OfficerTabsFont(OfficerPresetsViewController* view)
{
  if (auto* font = officer_tabs_font.Get<il2cpp::Object>(); unity::Alive(font))
    return font;
  auto* object = view->gameObject();
  auto* source = object ? object->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
  auto* font   = source ? source->font() : nullptr;
  officer_tabs_font = font ? il2cpp::GcHandle::Strong(font) : il2cpp::GcHandle();
  return font;
}

// The game's scroll area, made lower by the bar's height the first time.
unity::RectTransform* OfficerTabsScrollArea(SmartScrollerBase* scroller)
{
  auto* view_component = scroller->scrollView();
  auto* transform      = unity::Alive(view_component) ? view_component->transform() : nullptr;
  auto* scroll         = transform ? transform->As<unity::RectTransform>() : nullptr;
  if (!scroll)
    return nullptr;
  if (officer_tabs_scroll.Get<unity::RectTransform>() != scroll) {
    officer_tabs_scroll_top = scroll->offsetMax();
    const float lower = kOfficerTabsBar + 2 * kOfficerTabsGap;
    scroll->SetOffsetMax({officer_tabs_scroll_top.x, officer_tabs_scroll_top.y - lower});
    officer_tabs_scroll = il2cpp::GcHandle::Weak(scroll);
    // The scroller measured its area before; it measures again when it fills itself.
    OfficerTabsShow();
  }
  return scroll;
}

void OfficerTabsBuildBar(OfficerPresetsViewController* view, SmartScrollerBase* scroller)
{
  officer_tabs_bar_dirty = false;
  auto* font             = OfficerTabsFont(view);
  auto* scroll           = OfficerTabsScrollArea(scroller);
  auto* parent           = scroll ? scroll->parent() : nullptr;
  auto* parent_rect      = parent ? parent->As<unity::RectTransform>() : nullptr;
  if (!font || !parent_rect)
    return;
  OfficerTabsDestroy(officer_tabs_bar);
  officer_tabs_bar_controls.clear();
  il2cpp::GcHandle root;
  auto*            bar = unity::CreateUiObject("CommunityMod_OfficerTabs", parent, root);
  if (!bar)
    return;
  const auto box    = scroll->RectIn(parent);
  const auto origin = OfficerTabsOrigin(parent_rect);
  bar->Place(origin, origin, {0, 1}, {box.width, kOfficerTabsBar},
             {box.x, box.y + box.height + kOfficerTabsGap + kOfficerTabsBar});
  officer_tabs_bar     = il2cpp::GcHandle::Strong(bar);
  officer_tabs_bar_box = box;
  // Shown before the tabs go in: TextMeshPro measures a text only once it is active in the hierarchy.
  OfficerTabsBuilder::Show(bar);

  OfficerTabsBuilder b{bar, font, &officer_tabs_bar_controls};
  const auto&        state    = officer_tabs_state;
  const auto         selected = state.Selected();
  float              x        = 0;
  const auto         tab = [&](int64_t id, std::string_view name) {
    const auto  label = OfficerTabsCount(name, officer_tabs::Count(state, officer_tabs_slots, id));
    const float width = b.Width(label, kOfficerTabsFont) + 36;
    b.Button(x, 4, width, kOfficerTabsBar - 4, label, id == selected ? kOfficerTabsOn : kOfficerTabsOff,
             id == selected ? kOfficerTabsWhite : kOfficerTabsGrey, OfficerTabsAction::kSelect, id, kOfficerTabsFont);
    x += width + 6;
  };
  tab(officer_tabs::kAll, "Alle");
  for (const auto& own : state.tabs)
    tab(own.id, own.name);
  tab(officer_tabs::kNone, "Ohne Reiter");
  b.Button(x, 4, 52, kOfficerTabsBar - 4, "+", kOfficerTabsOff, kOfficerTabsYellow, OfficerTabsAction::kAdd, 0,
           kOfficerTabsFont + 6);
  const float edit = b.Width("Reiter bearbeiten", kOfficerTabsSmall) + 32;
  b.Button(box.width - edit, 10, edit, kOfficerTabsBar - 16, "Reiter bearbeiten", kOfficerTabsOff, kOfficerTabsBlue,
           OfficerTabsAction::kEdit);
}

// Whether the scroll area moved or changed size since the bar was placed, as when the window or the UI scale
// changes and the game lays its screen out again.
bool OfficerTabsBarMoved()
{
  auto* scroll = officer_tabs_scroll.Get<unity::RectTransform>();
  auto* parent = unity::Alive(scroll) ? scroll->parent() : nullptr;
  if (!parent)
    return false;
  const auto box  = scroll->RectIn(parent);
  const auto near = [](float a, float b) { return std::abs(a - b) < 0.5f; };
  const auto& old = officer_tabs_bar_box;
  return !near(box.x, old.x) || !near(box.y, old.y) || !near(box.width, old.width) || !near(box.height, old.height);
}

// --- The tag at each preset ---

void OfficerTabsUpdateChips(SmartScrollerBase* scroller, il2cpp::Object* font)
{
  std::erase_if(officer_tabs_chips,
                [](auto& entry) { return !unity::Alive(entry.second.rect.Get<unity::RectTransform>()); });
  for (auto* instance : il2cpp::Items(scroller->instances())) {
    if (!unity::Alive(instance) || !instance->Is<OfficerPresetItemWidget>())
      continue;
    auto* widget    = static_cast<OfficerPresetItemWidget*>(instance);
    auto* component = widget->As<unity::Component>();
    auto* row       = component ? component->transform() : nullptr;
    auto* row_rect  = row ? row->As<unity::RectTransform>() : nullptr;
    auto* item      = widget->Context();
    const int64_t slot = item ? item->SlotId() : officer_tabs::kNoSlot;
    auto& chip         = officer_tabs_chips[instance];
    auto* chip_rect    = chip.rect.Get<unity::RectTransform>();
    if (!row_rect || slot == officer_tabs::kNoSlot) {
      if (unity::Alive(chip_rect))
        chip_rect->gameObject()->SetActive(false);
      continue;
    }
    if (!unity::Alive(chip_rect)) {
      il2cpp::GcHandle root, text_root;
      chip_rect = unity::CreateUiObject("CommunityMod_OfficerTab", row, root);
      if (!chip_rect)
        continue;
      auto* image = chip_rect->gameObject()->AddComponent<unity::Image>();
      if (image)
        image->SetRaycastTarget(true);
      auto* label_rect = unity::CreateUiObject("NgoText", chip_rect, text_root);
      auto* label = label_rect ? label_rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
      if (!label)
        continue;
      label->SetFont(font);
      label->SetFontSize(kOfficerTabsTag);
      label->SetAlignment(unity::TMP_Text::Alignment::Center);
      label->SetRaycastTarget(false);
      label->SetEnableWordWrapping(false);
      label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
      label_rect->gameObject()->SetActive(true);
      chip.rect  = il2cpp::GcHandle::Strong(chip_rect);
      chip.label = il2cpp::GcHandle::Strong(label);
      chip.text.clear();
    }
    chip.slot        = slot;
    const auto tab   = officer_tabs_state.TabOf(slot);
    const auto* own  = officer_tabs_state.Find(tab);
    const auto  text = own ? own->name : std::string("ohne");
    auto*       label = chip.label.Get<unity::TMP_Text>();
    if (text != chip.text && unity::Alive(label)) {
      chip.text = text;
      label->SetText(text);
      label->SetColor(own ? kOfficerTabsYellow : kOfficerTabsGrey);
      if (auto* image = chip_rect->gameObject()->GetComponent<unity::Image>())
        image->SetColor(own ? kOfficerTabsChipOn : kOfficerTabsChipOff);
    }
    // A small tab on the row's top edge, above the name, where it covers nothing however long the name is.
    const float width = (unity::Alive(label) ? label->preferredWidth() : 60) + 20;
    chip_rect->Place({0, 1}, {0, 1}, {0, 0.5f}, {width, kOfficerTabsChip}, {16, -4});
    chip_rect->gameObject()->SetActive(true);
  }
}

// --- The list of tabs at a tag ---

void OfficerTabsClosePopup()
{
  OfficerTabsDestroy(officer_tabs_popup);
  officer_tabs_popup_controls.clear();
  officer_tabs_popup_slot = officer_tabs::kNoSlot;
}

void OfficerTabsOpenPopup(OfficerPresetsViewController* view, unity::RectTransform* chip, int64_t slot)
{
  OfficerTabsClosePopup();
  auto* font      = OfficerTabsFont(view);
  auto* parent    = view->transform();
  auto* root_rect = parent ? parent->As<unity::RectTransform>() : nullptr;
  if (!font || !root_rect)
    return;
  il2cpp::GcHandle root;
  auto*            popup = unity::CreateUiObject("CommunityMod_OfficerTabList", parent, root);
  if (!popup)
    return;
  const auto& state  = officer_tabs_state;
  const float width  = 300;
  const float height = 48 + 44 * static_cast<float>(state.tabs.size() + 1) + 8;
  const auto  box    = chip->RectIn(parent);
  const auto  origin = OfficerTabsOrigin(root_rect);
  popup->Place(origin, origin, {0, 1}, {width, height}, {box.x, box.y - 4});
  if (auto* image = popup->gameObject()->AddComponent<unity::Image>()) {
    image->SetColor(kOfficerTabsPanel);
    image->SetRaycastTarget(true);
  }
  officer_tabs_popup      = il2cpp::GcHandle::Strong(popup);
  officer_tabs_popup_slot = slot;

  OfficerTabsBuilder b{popup, font, &officer_tabs_popup_controls};
  b.Text(14, 8, width - 28, 34, "Reiter für diese Crew", kOfficerTabsSmall, kOfficerTabsGrey);
  const auto current = state.TabOf(slot);
  float      y       = 48;
  for (const auto& tab : state.tabs) {
    b.Button(8, y, width - 16, 40, tab.name, tab.id == current ? kOfficerTabsOn : kOfficerTabsOff, kOfficerTabsWhite,
             OfficerTabsAction::kAssign, tab.id);
    y += 44;
  }
  b.Button(8, y, width - 16, 40, "Ohne Reiter", current == officer_tabs::kNone ? kOfficerTabsOn : kOfficerTabsOff,
           kOfficerTabsGrey, OfficerTabsAction::kAssign, officer_tabs::kNone);
  popup->Call<"SetAsLastSibling">();
  OfficerTabsBuilder::Show(popup);
}

// --- The window to edit the tabs ---

std::string OfficerTabsFieldText(unity::TMP_InputField* field)
{ return field ? il2cpp::ToUtf8(field->Get<"text", Il2CppString*>()) : std::string(); }

// Takes over the names typed into the window.
void OfficerTabsTakeNames()
{
  bool changed = false;
  for (auto& [id, handle] : officer_tabs_fields) {
    auto* field = handle.Get<unity::TMP_InputField>();
    if (!unity::Alive(field))
      continue;
    const auto* tab  = officer_tabs_state.Find(id);
    const auto  name = officer_tabs::CleanName(OfficerTabsFieldText(field));
    if (tab && tab->name != name) {
      officer_tabs::RenameTab(officer_tabs_state, id, name);
      changed = true;
    }
  }
  if (changed)
    OfficerTabsSave();
}

void OfficerTabsCloseDialog()
{
  OfficerTabsDestroy(officer_tabs_dialog);
  officer_tabs_dialog_controls.clear();
  officer_tabs_fields.clear();
  officer_tabs_deleting = 0;
  officer_tabs_focus    = 0;
}

void OfficerTabsBuildDialog(OfficerPresetsViewController* view)
{
  auto* font   = OfficerTabsFont(view);
  auto* parent = view->transform();
  if (!font || !parent)
    return;
  OfficerTabsDestroy(officer_tabs_dialog);
  officer_tabs_dialog_controls.clear();
  officer_tabs_fields.clear();
  il2cpp::GcHandle root, panel_root;
  // A shade over the screen takes the clicks while the window is open.
  auto* shade = unity::CreateUiObject("CommunityMod_OfficerTabEditor", parent, root);
  if (!shade)
    return;
  shade->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  if (auto* image = shade->gameObject()->AddComponent<unity::Image>()) {
    image->SetColor(kOfficerTabsShade);
    image->SetRaycastTarget(true);
  }
  officer_tabs_dialog = il2cpp::GcHandle::Strong(shade);

  const auto& state   = officer_tabs_state;
  const float width   = kOfficerTabsDialogW;
  const float deleting = officer_tabs_deleting ? 110.0f : 0.0f;
  const float height  = 130 + kOfficerTabsRow * static_cast<float>(state.tabs.size() + 2) + 70 + deleting + 20;
  auto*       panel   = unity::CreateUiObject("NgoPanel", shade, panel_root);
  if (!panel)
    return;
  panel->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {width, height}, {0, 0});
  if (auto* image = panel->gameObject()->AddComponent<unity::Image>()) {
    image->SetColor(kOfficerTabsPanel);
    image->SetRaycastTarget(true);
  }

  OfficerTabsBuilder b{panel, font, &officer_tabs_dialog_controls};
  const float        x = 28;
  b.Text(x, 20, width - 56, 40, "<b>Reiter bearbeiten</b>", kOfficerTabsFont + 4, kOfficerTabsWhite);
  b.Text(x, 66, width - 56, 30, "Namen anklicken zum Umbenennen · < > verschiebt den Reiter · X löscht",
         kOfficerTabsSmall, kOfficerTabsGrey);
  float      y     = 110;
  const auto fixed = [&](std::string_view name) {
    b.Text(x + 104, y + 8, 400, 36, name, kOfficerTabsFont, kOfficerTabsGrey);
    b.Text(width - 230, y + 8, 140, 36, "fest", kOfficerTabsSmall, kOfficerTabsGrey);
    y += kOfficerTabsRow;
  };
  fixed("Alle");
  for (size_t index = 0; index < state.tabs.size(); ++index) {
    const auto& tab = state.tabs[index];
    b.Button(x, y + 4, 44, 40, "<", index > 0 ? kOfficerTabsButton : kOfficerTabsOff,
             index > 0 ? kOfficerTabsWhite : kOfficerTabsGrey, OfficerTabsAction::kMoveLeft, tab.id, kOfficerTabsFont);
    b.Button(x + 50, y + 4, 44, 40, ">", index + 1 < state.tabs.size() ? kOfficerTabsButton : kOfficerTabsOff,
             index + 1 < state.tabs.size() ? kOfficerTabsWhite : kOfficerTabsGrey, OfficerTabsAction::kMoveRight,
             tab.id, kOfficerTabsFont);
    if (auto* field = b.Input(x + 104, y + 4, 420, 42, tab.name)) {
      officer_tabs_fields.emplace_back(tab.id, il2cpp::GcHandle::Strong(field));
      if (tab.id == officer_tabs_focus)
        field->ActivateInputField();
    }
    const auto count = officer_tabs::Count(state, officer_tabs_slots, tab.id);
    b.Text(width - 230, y + 8, 140, 36, std::to_string(count) + (count == 1 ? " Crew" : " Crews"), kOfficerTabsSmall,
           kOfficerTabsGrey);
    b.Button(width - 28 - 44, y + 4, 44, 40, "X", kOfficerTabsRedBox, kOfficerTabsRed, OfficerTabsAction::kDelete,
             tab.id, kOfficerTabsFont);
    y += kOfficerTabsRow;
  }
  fixed("Ohne Reiter");
  y += 14;
  b.Button(x, y, 280, 48, "+ Reiter hinzufügen", kOfficerTabsButton, kOfficerTabsWhite,
           OfficerTabsAction::kAddInDialog);
  b.Button(width - 28 - 180, y, 180, 48, "FERTIG", kOfficerTabsGreen, kOfficerTabsWhite, OfficerTabsAction::kDone, 0,
           kOfficerTabsFont);
  y += 66;
  if (const auto* tab = state.Find(officer_tabs_deleting)) {
    const auto count = officer_tabs::Count(state, officer_tabs_slots, tab->id);
    b.Box(x, y, width - 56, 100, kOfficerTabsWarn);
    b.Text(x + 14, y + 8, width - 84, 36,
           "Reiter <b>„" + tab->name + "“</b> löschen? " + std::to_string(count)
               + (count == 1 ? " Crew landet" : " Crews landen") + " unter „Ohne Reiter“.",
           kOfficerTabsSmall, kOfficerTabsWhite);
    b.Button(x + 14, y + 50, 150, 40, "Löschen", kOfficerTabsRedBox, kOfficerTabsRed,
             OfficerTabsAction::kConfirmDelete, tab->id);
    b.Button(x + 176, y + 50, 150, 40, "Abbrechen", kOfficerTabsButton, kOfficerTabsWhite,
             OfficerTabsAction::kCancelDelete);
  }
  OfficerTabsBuilder::Show(panel);
  shade->Call<"SetAsLastSibling">();
  OfficerTabsBuilder::Show(shade);
}

// --- Clicks ---

void OfficerTabsRun(OfficerPresetsViewController* view, const OfficerTabsControl& control)
{
  auto& state = officer_tabs_state;
  switch (control.action) {
  case OfficerTabsAction::kSelect:
    if (state.Selected() != control.value) {
      state.selected = control.value;
      OfficerTabsSave();
      OfficerTabsShow();
    }
    return;
  case OfficerTabsAction::kAdd:
    officer_tabs_focus = officer_tabs::AddTab(state, "Neuer Reiter");
    OfficerTabsSave();
    officer_tabs_bar_dirty = true;
    OfficerTabsBuildDialog(view);
    return;
  case OfficerTabsAction::kEdit:
    OfficerTabsBuildDialog(view);
    return;
  case OfficerTabsAction::kAssign: {
    const auto slot = officer_tabs_popup_slot;
    OfficerTabsClosePopup();
    officer_tabs::Assign(state, slot, control.value);
    OfficerTabsSave();
    // The preset leaves the tab on screen unless that is "Alle" or its new tab.
    if (state.Selected() == officer_tabs::kAll || state.Selected() == control.value)
      officer_tabs_bar_dirty = true;
    else
      OfficerTabsShow();
    return;
  }
  case OfficerTabsAction::kMoveLeft:
  case OfficerTabsAction::kMoveRight:
    OfficerTabsTakeNames();
    officer_tabs::MoveTab(state, control.value, control.action == OfficerTabsAction::kMoveLeft ? -1 : 1);
    OfficerTabsSave();
    officer_tabs_focus = 0;
    OfficerTabsBuildDialog(view);
    return;
  case OfficerTabsAction::kDelete:
    OfficerTabsTakeNames();
    officer_tabs_deleting = control.value;
    officer_tabs_focus    = 0;
    OfficerTabsBuildDialog(view);
    return;
  case OfficerTabsAction::kConfirmDelete: {
    OfficerTabsTakeNames();
    const bool shown = state.Selected() == control.value;
    officer_tabs::DeleteTab(state, control.value);
    OfficerTabsSave();
    officer_tabs_deleting = 0;
    officer_tabs_focus    = 0;
    OfficerTabsBuildDialog(view);
    if (shown)
      OfficerTabsShow();
    return;
  }
  case OfficerTabsAction::kCancelDelete:
    OfficerTabsTakeNames();
    officer_tabs_deleting = 0;
    officer_tabs_focus    = 0;
    OfficerTabsBuildDialog(view);
    return;
  case OfficerTabsAction::kAddInDialog:
    OfficerTabsTakeNames();
    officer_tabs_focus = officer_tabs::AddTab(state, "Neuer Reiter");
    OfficerTabsSave();
    OfficerTabsBuildDialog(view);
    return;
  case OfficerTabsAction::kDone:
    OfficerTabsTakeNames();
    OfficerTabsCloseDialog();
    officer_tabs_bar_dirty = true;
    return;
  }
}

const OfficerTabsControl* OfficerTabsHit(const std::vector<OfficerTabsControl>& controls)
{
  for (const auto& control : controls) {
    auto* rect = control.rect.Get<unity::RectTransform>();
    if (unity::Alive(rect) && MouseOver(rect))
      return &control;
  }
  return nullptr;
}

void OfficerTabsClick(OfficerPresetsViewController* view)
{
  if (unity::Alive(officer_tabs_dialog.Get<unity::RectTransform>())) {
    // Copied: running the control builds the window again, which clears the list it is in.
    if (const auto* hit = OfficerTabsHit(officer_tabs_dialog_controls)) {
      const OfficerTabsControl control{il2cpp::GcHandle(), hit->action, hit->value};
      OfficerTabsRun(view, control);
    }
    return;
  }
  if (unity::Alive(officer_tabs_popup.Get<unity::RectTransform>())) {
    if (const auto* hit = OfficerTabsHit(officer_tabs_popup_controls)) {
      const OfficerTabsControl control{il2cpp::GcHandle(), hit->action, hit->value};
      OfficerTabsRun(view, control);
    } else {
      OfficerTabsClosePopup();
    }
    return;
  }
  if (const auto* hit = OfficerTabsHit(officer_tabs_bar_controls)) {
    const OfficerTabsControl control{il2cpp::GcHandle(), hit->action, hit->value};
    OfficerTabsRun(view, control);
    return;
  }
  for (const auto& [widget, chip] : officer_tabs_chips) {
    auto* rect = chip.rect.Get<unity::RectTransform>();
    if (unity::Alive(rect) && rect->gameObject()->activeInHierarchy() && MouseOver(rect)) {
      OfficerTabsOpenPopup(view, rect, chip.slot);
      return;
    }
  }
}

// --- Frame ---

// Back to the game's own screen: its whole list, its scroll area, no bar or tags.
void OfficerTabsOff()
{
  officer_tabs_active = false;
  OfficerTabsClosePopup();
  OfficerTabsCloseDialog();
  OfficerTabsDestroy(officer_tabs_bar);
  for (auto& [widget, chip] : officer_tabs_chips)
    OfficerTabsDestroy(chip.rect);
  officer_tabs_chips.clear();
  if (auto* scroll = officer_tabs_scroll.Get<unity::RectTransform>(); unity::Alive(scroll))
    scroll->SetOffsetMax(officer_tabs_scroll_top);
  officer_tabs_scroll = il2cpp::GcHandle();
  OfficerTabsShow();
  spdlog::info("[OfficerTabs] off; the officer presets screen shows the game's list");
}

void OfficerTabsFrame()
{
  if (!Config::Get().ui.officer_tabs) {
    if (officer_tabs_active)
      OfficerTabsOff();
    return;
  }
  auto* view     = officer_tabs_view.Get<OfficerPresetsViewController>();
  auto* scroller = officer_tabs_scroller.Get<SmartScrollerBase>();
  if (!unity::Alive(view) || !scroller || !unity::ActiveAndEnabled(view)) {
    officer_tabs_mouse = false;
    if (officer_tabs_popup_slot != officer_tabs::kNoSlot)
      OfficerTabsClosePopup();
    if (officer_tabs_dialog.Get())
      OfficerTabsCloseDialog();
    return;
  }
  if (!officer_tabs_active) {
    officer_tabs_active = true;
    spdlog::info("[OfficerTabs] the officer presets screen shows the tabs ({} rows in the game's list)",
                 officer_tabs_slots.size());
  }
  static Throttle layout(std::chrono::milliseconds(200));
  if (layout.Due() && OfficerTabsBarMoved())
    officer_tabs_bar_dirty = true;
  if (officer_tabs_bar_dirty || !unity::Alive(officer_tabs_bar.Get<unity::RectTransform>()))
    OfficerTabsBuildBar(view, scroller);

  const bool down  = unity::Input::GetMouseButton(0);
  const bool click = down && !officer_tabs_mouse;
  officer_tabs_mouse = down;
  if (click)
    OfficerTabsClick(view);

  static Throttle throttle(std::chrono::milliseconds(200));
  if (throttle.Due())
    if (auto* font = OfficerTabsFont(view))
      OfficerTabsUpdateChips(scroller, font);
}

void ResetOfficerTabs()
{
  officer_tabs_view     = il2cpp::GcHandle();
  officer_tabs_scroller = il2cpp::GcHandle();
  officer_tabs_full     = il2cpp::GcHandle();
  officer_tabs_shown    = il2cpp::GcHandle();
  officer_tabs_font     = il2cpp::GcHandle();
  officer_tabs_bar      = il2cpp::GcHandle();
  officer_tabs_popup    = il2cpp::GcHandle();
  officer_tabs_dialog   = il2cpp::GcHandle();
  officer_tabs_scroll   = il2cpp::GcHandle();
  officer_tabs_bar_controls.clear();
  officer_tabs_popup_controls.clear();
  officer_tabs_dialog_controls.clear();
  officer_tabs_chips.clear();
  officer_tabs_fields.clear();
  officer_tabs_popup_slot = officer_tabs::kNoSlot;
  officer_tabs_deleting   = 0;
  officer_tabs_focus      = 0;
  officer_tabs_bar_dirty  = true;
  officer_tabs_mouse      = false;
  officer_tabs_active     = false;
}

bool InstallOfficerTabs()
{
  il2cpp::HookSet hooks("OfficerTabs");
  IL2CPP_STAGE(hooks, SmartScrollerBase::Class::Method("ClearAndGenerateContents", 2),
               SmartScrollerBase_ClearAndGenerateContents_Hook);
  IL2CPP_STAGE(hooks, SmartScroller::Class::Method("RefreshItemWithContextIndex", 1),
               SmartScroller_RefreshItemWithContextIndex_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kOfficerTabs{"OfficerTabs", nullptr, InstallOfficerTabs, OfficerTabsFrame, ResetOfficerTabs};
