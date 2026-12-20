// [ngo] refinery_all: a button "Alle Reiter raffinieren" next to the game's own bulk refine button in the refinery.
// One click refines every refinery tab in turn, exactly as the player's own click on each tab's bulk refine button
// would: per tab one purchase of the player's selected bundles that are ready, through the game's own
// BulkClaimSelectionByCategory. Before the next tab it waits for the game's answer to the purchase, or for the tab's
// ready count to drop, so the server gets no more requests than by hand. A second click stops it, and so does
// leaving the refinery; the game's own display of what was refined only pauses it, for up to 10 s. A tab that still
// reports as many ready bundles after a confirmed purchase is left out for the rest of the session, so its bundles are
// never refined twice by the button; the territory capture tab, after whose purchase the game at times closes the
// refinery, comes last. Which bundles a tab counts as ready is logged, with whether the shop offers
// each of them now. The button sits left of the game's controls that show, with a shorter text or none where room is
// short. The faction shop, which uses the same header at its bottom, gets a button "Alle Fraktionen einfordern"
// right of its claim button: one click opens each faction tab in turn and claims what the player selected there and
// is ready, the same way; the game's display of what was claimed pauses it for as long as the shop is there.

#include "config.h"
#include "features/features.h"

#include "game/inventory.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using RefineryAllClock = std::chrono::steady_clock;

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
int32_t                      refinery_all_sent     = 0;
int32_t                      refinery_all_timeouts = 0;
RefineryAllClock::time_point refinery_all_claimed_at{};
int32_t                      refinery_all_tabs_done    = 0;
int32_t                      refinery_all_bundles_done = 0;
// After a run, what it did, until then.
std::string                  refinery_all_result;
std::string                  refinery_all_result_brief;
RefineryAllClock::time_point refinery_all_result_until{};
// Since when a run has not seen the refinery; the game's display of what was refined covers it for a moment.
RefineryAllClock::time_point refinery_all_hidden_since{};
std::string                  refinery_all_hidden_why;
bool                         refinery_all_cover_logged = false;

// The last purchase the game confirmed per tab, until the tab's ready count drops below it.
struct RefineryAllClaim {
  int32_t                      sent = 0;
  RefineryAllClock::time_point at;
};
auto& refinery_all_claims = *new std::unordered_map<int64_t, RefineryAllClaim>;
// Tabs whose ready count stayed after a confirmed purchase: left out for the rest of the session.
auto& refinery_all_stuck = *new std::unordered_set<int64_t>;
// The ready count each tab's bundles were last logged at.
auto& refinery_all_logged = *new std::unordered_map<int64_t, int32_t>;

// A run pauses this long while the refinery is covered, then stops.
constexpr auto kRefineryAllPause = std::chrono::seconds(10);
// A confirmed purchase whose tab still reports as many ready bundles this long after counts as not taken.
constexpr auto kRefineryAllSettle = std::chrono::seconds(3);

constexpr float kRefineryAllWidth    = 430;
constexpr float kRefineryAllGap      = 16;
constexpr float kRefineryAllFontSize = 22;
// Below this much room the button has the short text, below the least none at all.
constexpr float kRefineryAllFullRoom  = 380;
constexpr float kRefineryAllBriefWide = 260;
constexpr float kRefineryAllLeast     = 160;
// A purchase the game has not answered by then counts as lost; two in a row stop the run.
constexpr auto kRefineryAllTimeout = std::chrono::seconds(8);
// The least time between the game's display of a purchase closing and the next purchase.
constexpr auto kRefineryAllAnswerGap = std::chrono::milliseconds(700);
// Purchases of one tab in a row, while each leaves bundles that are still ready.
constexpr int32_t kRefineryAllMaxAttempts = 5;

// The game's display of what was refined or claimed, which a run waits for after each purchase and closes itself.
struct RefineryAllDisplay {
  // It came up since the run's last purchase; it shows now; since when, and since when it closed.
  bool                         seen  = false;
  bool                         shows = false;
  RefineryAllClock::time_point opened{};
  RefineryAllClock::time_point closed{};
  // How often the run pressed its button, and when last; it gave up and leaves it to the player.
  int32_t                      presses = 0;
  RefineryAllClock::time_point pressed{};
  bool                         given_up = false;
};
auto& refinery_all_display = *new RefineryAllDisplay;
// The display shows this long before the run closes it, and a press that did not close it is followed by the other
// way of pressing after this long; after both, the player closes it.
constexpr auto kRefineryAllDisplayTime = std::chrono::seconds(2);
// A purchase whose ready count dropped without the display coming up goes on after this long.
constexpr auto kRefineryAllNoDisplay = std::chrono::seconds(4);
// The game closed the shop after a purchase when it stays away this long with no display: its error message.
constexpr auto kRefineryAllErrorTime = std::chrono::milliseconds(1500);

// How much text the room next to the game's controls takes.
enum RefineryAllRoom : int32_t {
  kRefineryAllNoRoom,
  kRefineryAllBrief,
  kRefineryAllFull,
};

enum RefineryAllColor : int32_t {
  kRefineryAllReady,
  kRefineryAllNothing,
  kRefineryAllBusy,
};

// One button: the refinery's, left of the game's controls, or the faction shop's, right of them. Never destroyed:
// Unity destroys it with the header.
struct RefineryAllUi {
  il2cpp::GcHandle button;
  il2cpp::GcHandle image;
  il2cpp::GcHandle label;
  // The game's button it was placed next to.
  il2cpp::GcHandle anchor;
  std::string      text;
  int32_t          color = -1;
  // Where it was placed last, and which of the header's controls showed then.
  unity::Rect     placed{};
  std::string     layout;
  RefineryAllRoom room = kRefineryAllFull;
  // It is on screen; the left mouse button was down at the last frame.
  bool visible    = false;
  bool mouse_down = false;
};
auto& refinery_all_ui = *new RefineryAllUi;
auto& faction_all_ui  = *new RefineryAllUi;

// A run over the faction shop's factions: open a faction's tab, let it settle, claim, wait for the answer.
enum FactionAllPhase : int32_t {
  kFactionAllSwitch,
  kFactionAllSettle,
  kFactionAllAnswer,
};
bool                         faction_all_running = false;
FactionAllPhase              faction_all_phase   = kFactionAllSwitch;
int32_t                      faction_all_count   = 0;
int32_t                      faction_all_index   = 0;
// The faction tab on screen when the run started, opened again at its end.
int32_t                      faction_all_return        = -1;
int32_t                      faction_all_attempts      = 0;
int32_t                      faction_all_timeouts      = 0;
int32_t                      faction_all_sent          = 0;
int32_t                      faction_all_factions_done = 0;
int32_t                      faction_all_bundles_done  = 0;
RefineryAllClock::time_point faction_all_since{};
RefineryAllClock::time_point faction_all_hidden_since{};
std::string                  faction_all_hidden_why;
bool                         faction_all_cover_logged = false;
// The faction shop's title at the last claim, for a faction left out after it.
std::string                  faction_all_title;
std::string                  faction_all_result;
std::string                  faction_all_result_brief;
RefineryAllClock::time_point faction_all_result_until{};
// Factions, by tab and the shop's title, whose ready count stayed after a confirmed claim: left out for the session.
auto& faction_all_stuck = *new std::unordered_set<std::string>;

// A faction's bundles show this long after its tab is selected; a tab that is not selected by then is skipped.
constexpr auto kFactionAllSettleTime  = std::chrono::milliseconds(1000);
constexpr auto kFactionAllOpenTimeout = std::chrono::seconds(5);
// A run waits this long for the faction shop to show again, as long as the shop is there.
constexpr auto kFactionAllAway = std::chrono::minutes(2);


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

// --- The buttons ---

void SetRefineryAllLook(RefineryAllUi& ui, const std::string& text, int32_t color)
{
  if (auto* label = ui.label.Get<unity::TMP_Text>(); unity::Alive(label) && text != ui.text) {
    ui.text = text;
    label->SetText(text);
  }
  if (auto* image = ui.image.Get<unity::Image>(); unity::Alive(image) && color != ui.color) {
    ui.color = color;
    if (color == kRefineryAllReady)
      image->SetColor({0.10f, 0.36f, 0.22f, 1});
    else if (color == kRefineryAllBusy)
      image->SetColor({0.50f, 0.36f, 0.08f, 1});
    else
      image->SetColor({0.18f, 0.22f, 0.28f, 1});
  }
}

void HideRefineryAll(RefineryAllUi& ui)
{
  if (auto* button = ui.button.Get<unity::RectTransform>(); unity::Alive(button))
    if (auto* object = button->gameObject())
      object->SetActive(false);
  ui.visible = false;
}

// Builds a button next to `anchor`, the game's bulk refine or claim button, in the header's own font. Null while the
// header has no text up yet; the next tick tries again.
unity::RectTransform* CreateRefineryAllButton(RefineryAllUi& ui, SelectionHeaderWidget* header,
                                              unity::RectTransform* anchor, const char* name)
{
  auto* component = header->As<unity::Component>();
  auto* object    = component ? component->gameObject() : nullptr;
  auto* source    = object ? object->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
  auto* font      = source ? source->font() : nullptr;
  auto* parent    = anchor->parent();
  if (!font || !parent)
    return nullptr;

  il2cpp::GcHandle button, text;
  auto*            button_rect = unity::CreateUiObject(name, parent, button);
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
  label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
  label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-12, 0}, {0, 0});
  text.Get<unity::GameObject>()->SetActive(true);

  ui.button = il2cpp::GcHandle::Strong(button_rect);
  ui.image  = image ? il2cpp::GcHandle::Strong(image) : il2cpp::GcHandle();
  ui.label  = il2cpp::GcHandle::Strong(label);
  ui.anchor = il2cpp::GcHandle::Strong(anchor);
  ui.text.clear();
  ui.color  = -1;
  ui.placed = {};
  ui.layout.clear();
  spdlog::info("[RefineryAll] button {} added next to the game's button", name);
  return button_rect;
}

// A control's box in `space` while it shows.
std::optional<unity::Rect> RefineryAllBox(unity::Component* control, unity::Transform* space)
{
  if (!unity::Alive(control))
    return std::nullopt;
  auto* object    = control->gameObject();
  auto* transform = control->transform();
  auto* rect      = transform ? transform->As<unity::RectTransform>() : nullptr;
  if (!object || !rect || !object->activeInHierarchy())
    return std::nullopt;
  const auto box = rect->RectIn(space);
  if (box.width <= 1 || box.height <= 1)
    return std::nullopt;
  return box;
}

// Where the header's "ready x/y" text ends in `space`: its words, not its box. Else the header's own left edge.
float RefineryAllTextEnd(SelectionHeaderWidget* header, unity::RectTransform* space)
{
  float limit = -std::numeric_limits<float>::max();
  auto* self  = header->As<unity::Component>();
  auto* own   = self ? self->transform() : nullptr;
  if (auto* rect = own ? own->As<unity::RectTransform>() : nullptr)
    limit = rect->RectIn(space).x;
  auto* localizer = header->selectedText();
  auto* object    = unity::Alive(localizer) ? localizer->gameObject() : nullptr;
  auto* text      = object && object->activeInHierarchy() ? object->GetComponent<unity::TMP_Text>() : nullptr;
  auto* transform = text ? object->transform() : nullptr;
  if (auto* rect = transform ? transform->As<unity::RectTransform>() : nullptr) {
    const auto box = rect->rect();
    const auto end = space->InverseTransformPoint(rect->TransformPoint({box.x + text->preferredWidth(), 0, 0}));
    limit          = std::max(limit, end.x);
  }
  return limit;
}

// The header's right edge in `space`, where the faction shop's free room ends.
float RefineryAllHeaderEnd(SelectionHeaderWidget* header, unity::RectTransform* space)
{
  auto* self = header->As<unity::Component>();
  auto* own  = self ? self->transform() : nullptr;
  auto* rect = own ? own->As<unity::RectTransform>() : nullptr;
  if (!rect)
    return -std::numeric_limits<float>::max();
  const auto box = rect->RectIn(space);
  return box.x + box.width;
}

// Places the button as tall as the tallest of the header's controls that show. In the refinery it goes left of the
// leftmost of them and right of where the header's "ready x/y" text ends; in the faction shop, whose header sits in
// the middle at the bottom, right of the rightmost of them and left of the header's right edge. Measured anew every
// tick, so it holds at any resolution and while the game's controls come and go. Returns how much text fits; with no
// room the button hides.
RefineryAllRoom PlaceRefineryAll(RefineryAllUi& ui, SelectionHeaderWidget* header, unity::RectTransform* button,
                                 unity::RectTransform* anchor, bool right_side)
{
  auto* parent = anchor->parent();
  auto* space  = parent ? parent->As<unity::RectTransform>() : nullptr;
  if (!space)
    return kRefineryAllNoRoom;
  float       left = 0, right_end = 0, bottom = 0, top = 0;
  bool        found = false;
  std::string names, layout;
  for (const auto& [name, control] : header->Controls()) {
    const auto box = RefineryAllBox(control, space);
    if (!box)
      continue;
    if (!found || box->x < left)
      left = box->x;
    if (!found || box->x + box->width > right_end)
      right_end = box->x + box->width;
    if (!found || box->height > top - bottom) {
      bottom = box->y;
      top    = box->y + box->height;
    }
    found = true;
    names += name;
    layout += std::format("{} {:.0f} to {:.0f}, ", name, box->x, box->x + box->width);
  }
  if (!found)
    return kRefineryAllNoRoom;

  const float limit = right_side ? RefineryAllHeaderEnd(header, space) : RefineryAllTextEnd(header, space);
  const float from  = right_side ? right_end + kRefineryAllGap : limit + kRefineryAllGap;
  const float to    = right_side ? limit - kRefineryAllGap : left - kRefineryAllGap;
  const float room  = to - from;
  const auto  fits  = room >= kRefineryAllFullRoom ? kRefineryAllFull
                      : room >= kRefineryAllLeast  ? kRefineryAllBrief
                                                   : kRefineryAllNoRoom;
  // Logged when the controls that show change, not while they move.
  if (names + std::to_string(fits) != ui.layout) {
    ui.layout = names + std::to_string(fits);
    spdlog::info("[RefineryAll] {}the header's controls in the button's space: {}{} at {:.0f}: {}",
                 right_side ? "faction shop: " : "", layout, right_side ? "header ends" : "text ends", limit,
                 fits == kRefineryAllFull    ? "full text"
                 : fits == kRefineryAllBrief ? "short text"
                                             : "no room, hidden");
  }
  if (fits == kRefineryAllNoRoom)
    return fits;

  const float       width  = std::min(room, fits == kRefineryAllFull ? kRefineryAllWidth : kRefineryAllBriefWide);
  const float       middle = right_side ? from + width / 2 : to - width / 2;
  const auto        own    = space->rect();
  const unity::Rect place{middle - (own.x + own.width / 2), (bottom + top) / 2 - (own.y + own.height / 2), width,
                          top - bottom};
  if (place.x != ui.placed.x || place.y != ui.placed.y || place.width != ui.placed.width
      || place.height != ui.placed.height) {
    ui.placed = place;
    button->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {place.width, place.height}, {place.x, place.y});
  }
  return fits;
}

// --- Logging a tab's ready bundles ---

// The ShopCategory field names by value (Refining_Territory_Capture, ...), read once from the struct's static fields.
const std::unordered_map<int64_t, std::string>& RefineryAllCategoryNames()
{
  static auto& names = *new std::unordered_map<int64_t, std::string>;
  static bool  read  = false;
  if (!read) {
    read        = true;
    auto* klass = ShopCategoryClass::Raw();
    void* iter  = nullptr;
    while (auto* field = klass ? il2cpp_class_get_fields(klass, &iter) : nullptr) {
      if (!field->type || !(field->type->attrs & FIELD_ATTRIBUTE_STATIC)
          || il2cpp_class_from_type(field->type) != klass)
        continue;
      int64_t value = 0;
      uint8_t buffer[16]{};
      il2cpp_field_static_get_value(field, buffer);
      std::memcpy(&value, buffer, ShopSceneManager::CategorySize());
      if (ShopSceneManager::CategorySize() == 4)
        value = static_cast<int32_t>(value);
      names.try_emplace(value, field->name);
    }
  }
  return names;
}

const std::string& RefineryAllCategoryName(int64_t category)
{
  static const std::string unknown = "?";
  const auto&              names   = RefineryAllCategoryNames();
  const auto               found   = names.find(category);
  return found != names.end() ? found->second : unknown;
}

std::string RefineryAllTypeName(const Il2CppType* type)
{
  char*       name = type ? il2cpp_type_get_name(type) : nullptr;
  std::string text = name ? name : "?";
  if (name)
    il2cpp_free(name);
  return text;
}

// A number, flag, enum or string: what RefineryAllSimple reads.
bool RefineryAllIsSimple(const Il2CppType* type)
{
  if (!type || type->byref)
    return false;
  auto*      klass = il2cpp_class_from_type(type);
  const auto kind  = type->type;
  return kind == IL2CPP_TYPE_STRING || kind == IL2CPP_TYPE_BOOLEAN || (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
         || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
}

// A number, flag, enum or string of `type` held at `data` (a string as its reference) as text; empty for any other
// type.
std::string RefineryAllSimple(const Il2CppType* type, const void* data)
{
  if (!RefineryAllIsSimple(type) || !data)
    return {};
  if (type->type == IL2CPP_TYPE_STRING) {
    Il2CppString* text = nullptr;
    std::memcpy(&text, data, sizeof(text));
    return text ? "\"" + il2cpp::ToUtf8(text) + "\"" : "null";
  }
  if (type->type == IL2CPP_TYPE_BOOLEAN)
    return *static_cast<const bool*>(data) ? "yes" : "no";
  auto*      klass     = il2cpp_class_from_type(type);
  uint32_t   alignment = 0;
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return "?";
  int64_t value = 0;
  std::memcpy(&value, data, static_cast<size_t>(size));
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return std::to_string(value);
}

// An object's class and every property that is a number, flag, enum or string, read through its getters; `id` gets
// the value of Id or BundleId when there is one.
std::string RefineryAllDescribe(il2cpp::Object* object, std::optional<int64_t>& id)
{
  if (!object)
    return "null";
  std::string           text = il2cpp::ClassName(object->klass);
  std::set<std::string> seen;
  for (auto* base = object->klass; base; base = il2cpp_class_get_parent(base)) {
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(base, &iter)) {
      // An abstract getter has no code to call; the class's own override comes first.
      if (method->parameters_count != 0 || (method->flags & (METHOD_ATTRIBUTE_STATIC | METHOD_ATTRIBUTE_ABSTRACT))
          || !method->methodPointer || std::strncmp(method->name, "get_", 4) != 0
          || !RefineryAllIsSimple(method->return_type) || !seen.insert(method->name).second)
        continue;
      const auto kind = method->return_type->type;
      // A getter that throws is logged once by the library and reads as null. A string comes back as itself.
      auto*       result = il2cpp::detail::InvokeBoxed(method, object, nullptr);
      const void* data   = kind == IL2CPP_TYPE_STRING ? static_cast<const void*>(&result)
                           : result                   ? il2cpp_object_unbox(result)
                                                      : nullptr;
      std::string value  = result ? RefineryAllSimple(method->return_type, data) : "null";
      const std::string_view name   = method->name + 4;
      int64_t                number = 0;
      if ((name == "Id" || name == "BundleId") && !id && kind != IL2CPP_TYPE_STRING && kind != IL2CPP_TYPE_BOOLEAN
          && std::from_chars(value.data(), value.data() + value.size(), number).ec == std::errc())
        id = number;
      text += std::format(", {}={}", name, value);
    }
  }
  return text;
}

// The key or the value of one Dictionary entry as text: a reference described through its properties.
std::string RefineryAllEntryPart(const FieldInfo* field, const uint8_t* entry, std::optional<int64_t>& id)
{
  // Field offsets of a value type count the object header it would have boxed.
  const auto offset = field->offset - static_cast<int32_t>(sizeof(Il2CppObject));
  if (offset < 0)
    return "?";
  if (RefineryAllIsSimple(field->type)) {
    auto text = RefineryAllSimple(field->type, entry + offset);
    int64_t number = 0;
    if (!id && field->type->type == IL2CPP_TYPE_I8
        && std::from_chars(text.data(), text.data() + text.size(), number).ec == std::errc())
      id = number;
    return text;
  }
  auto* klass = il2cpp_class_from_type(field->type);
  if (klass && !il2cpp_class_is_valuetype(klass)) {
    il2cpp::Object* object = nullptr;
    std::memcpy(&object, entry + offset, sizeof(object));
    return RefineryAllDescribe(object, id);
  }
  return "(" + RefineryAllTypeName(field->type) + ")";
}

// The entries of a Dictionary<K, V> as lines, read through its entry struct's field metadata; `ids` gets each
// entry's bundle id, -1 when none was found. Empty when the collection is no Dictionary this reads.
std::vector<std::string> RefineryAllDictionary(il2cpp::Object* dictionary, std::vector<int64_t>& ids)
{
  std::vector<std::string> lines;
  FieldInfo*               entries_field = nullptr;
  FieldInfo*               count_field   = nullptr;
  for (auto* klass = dictionary ? dictionary->klass : nullptr; klass && !entries_field;
       klass       = il2cpp_class_get_parent(klass)) {
    entries_field = il2cpp_class_get_field_from_name(klass, "_entries");
    count_field   = il2cpp_class_get_field_from_name(klass, "_count");
    if (!entries_field) {
      entries_field = il2cpp_class_get_field_from_name(klass, "entries");
      count_field   = il2cpp_class_get_field_from_name(klass, "count");
    }
  }
  if (!entries_field || !count_field)
    return lines;
  il2cpp::Object* raw   = nullptr;
  int32_t         count = 0;
  std::memcpy(&raw, reinterpret_cast<const char*>(dictionary) + entries_field->offset, sizeof(raw));
  std::memcpy(&count, reinterpret_cast<const char*>(dictionary) + count_field->offset, sizeof(count));
  auto*      element   = raw ? raw->klass->element_class : nullptr;
  uint32_t   alignment = 0;
  const auto stride    = element ? il2cpp_class_value_size(element, &alignment) : 0;
  auto*      key       = element ? il2cpp_class_get_field_from_name(element, "key") : nullptr;
  auto*      value     = element ? il2cpp_class_get_field_from_name(element, "value") : nullptr;
  auto*      next      = element ? il2cpp_class_get_field_from_name(element, "next") : nullptr;
  auto*      hash      = element ? il2cpp_class_get_field_from_name(element, "hashCode") : nullptr;
  if (stride <= 0 || !key || !value)
    return lines;
  auto*      entries = reinterpret_cast<il2cpp::Array<uint8_t>*>(raw);
  const auto header  = static_cast<int32_t>(sizeof(Il2CppObject));
  for (int32_t index = 0; index < count && static_cast<size_t>(index) < entries->size(); ++index) {
    const auto* entry = entries->data() + static_cast<size_t>(index) * static_cast<size_t>(stride);
    // A freed entry: next below -1 in the newer runtime, a negative signed hash code in the older one.
    int32_t link = -1, code = 0;
    if (next && next->offset >= header)
      std::memcpy(&link, entry + (next->offset - header), sizeof(link));
    if (hash && hash->offset >= header && hash->type->type == IL2CPP_TYPE_I4)
      std::memcpy(&code, entry + (hash->offset - header), sizeof(code));
    if (link < -1 || code < 0)
      continue;
    std::optional<int64_t> id;
    auto line = "key " + RefineryAllEntryPart(key, entry, id) + "; value " + RefineryAllEntryPart(value, entry, id);
    if (line.size() > 1500)
      line = line.substr(0, 1500) + " ...";
    lines.push_back(std::move(line));
    ids.push_back(id.value_or(-1));
  }
  return lines;
}

// Logs which bundles the game counts as ready in `category`, and whether the shop offers each of them now. `why`
// says what led to it.
void LogRefineryAllBundles(ShopSceneManager* manager, int64_t category, int32_t ready, const std::string& why)
{
  auto*                    collection = manager->ReadyBundleList(category, 20);
  const auto               type = collection ? RefineryAllTypeName(il2cpp_class_get_type(collection->klass)) : "none";
  std::vector<int64_t>     ids;
  std::vector<std::string> lines = RefineryAllDictionary(collection, ids);
  std::string              text;
  for (size_t index = 0; index < lines.size(); ++index) {
    std::string offered = "unknown";
    if (ids[index] >= 0)
      if (const auto available = manager->BundleAvailable(ids[index]))
        offered = *available ? "yes" : "no";
    text += std::format("\n  {}; offered by the shop now: {}", lines[index], offered);
  }
  if (lines.empty())
    text = " not read";
  spdlog::info("[RefineryAll] tab {} ({}): {} selected, {} ready; {}. The ready bundles ({}):{}", category,
               RefineryAllCategoryName(category), manager->SelectedBundles(category), ready, why, type, text);
}

// --- Tabs whose bundles stay ready ---

// The tab's ready bundles for the button: 0 for a tab left out. A tab that still reports at least as many as the
// game confirmed a purchase of, a few seconds after, is left out from then on; one whose count dropped is fine.
int32_t RefineryAllReady(ShopSceneManager* manager, int64_t category)
{
  if (refinery_all_stuck.contains(category))
    return 0;
  const auto ready = manager->ReadyBundles(category);
  const auto claim = refinery_all_claims.find(category);
  if (claim == refinery_all_claims.end())
    return ready;
  if (ready < claim->second.sent) {
    refinery_all_claims.erase(claim);
    return ready;
  }
  if (RefineryAllClock::now() - claim->second.at < kRefineryAllSettle)
    return ready;
  refinery_all_stuck.insert(category);
  LogRefineryAllBundles(manager, category, ready,
                        std::format("still as many after the game confirmed a purchase of {}, so the button leaves "
                                    "the tab out for this session",
                                    claim->second.sent));
  refinery_all_claims.erase(claim);
  return 0;
}

// The canvases on screen, with their names.
std::vector<std::pair<CanvasController*, std::string>> RefineryAllVisibleCanvases()
{
  std::vector<std::pair<CanvasController*, std::string>> visible;
  for (auto* canvas : il2cpp::Items(unity::FindObjectsOfType<CanvasController>()))
    if (unity::Alive(canvas) && canvas->Visible())
      if (auto* object = canvas->gameObject())
        visible.emplace_back(canvas, object->Name());
  return visible;
}

#ifdef NGO_READ_TESTS
// --- Read test: what covers the shop while a run waits. Built only with NGO_READ_TESTS, never in a release. ---
// A run that waits for the game's display of what was refined or claimed logs which canvases came up since its last
// purchase and their buttons, to find how that display closes.

// The names of the canvases on screen, taken at each purchase of a run.
auto& refinery_all_canvases = *new std::set<std::string>;

void RefineryAllCanvasSnapshot()
{
  refinery_all_canvases.clear();
  for (const auto& [canvas, name] : RefineryAllVisibleCanvases())
    refinery_all_canvases.insert(name);
}

// The buttons that show on a canvas, with the text on each, at most 15.
std::string RefineryAllButtons(unity::GameObject* object)
{
  std::string text;
  auto*       buttons = object->GetComponentsInChildren<unity::Selectable>(false);
  for (size_t i = 0, shown = 0; buttons && i < buttons->size() && shown < 15; ++i) {
    auto* button = (*buttons)[i];
    auto* owner  = unity::Alive(button) ? button->gameObject() : nullptr;
    if (!owner)
      continue;
    auto* label = owner->GetComponentInChildren<unity::TMP_Text>();
    text += std::format("\n    button {} \"{}\"", owner->Name(), label ? label->text() : std::string());
    ++shown;
  }
  return text.empty() ? " no buttons" : text;
}

// Once per wait, after it lasted a moment: the canvases that came up since the run's last purchase.
void RefineryAllCoverProbe(const char* run, RefineryAllClock::duration hidden, bool& logged)
{
  if (logged || hidden < std::chrono::milliseconds(600))
    return;
  logged = true;
  std::string added, all;
  for (const auto& [canvas, name] : RefineryAllVisibleCanvases()) {
    all += (all.empty() ? "" : ", ") + name;
    if (refinery_all_canvases.contains(name))
      continue;
    auto* context = canvas->Context();
    added += std::format("\n  {} (context {}):{}", name, context ? il2cpp::ClassName(context->klass) : "none",
                         RefineryAllButtons(canvas->gameObject()));
  }
  spdlog::info("[RefineryAll] cover read test ({} run): canvases up since the last purchase:{}\n  all visible: {}", run,
               added.empty() ? " none" : added, all);
}
#endif

// --- The display of what was refined or claimed ---
// After each purchase of a run the game shows what it gave in ChestSummary_Canvas, over the shop, with the button
// "FERTIG" (MiddleButton) that closes it. A run waits for it, leaves it up for a moment, then presses that button as
// the player's click would; outside a run it is left alone.

constexpr std::string_view kRefineryAllDisplayCanvas = "ChestSummary_Canvas";
constexpr std::string_view kRefineryAllDisplayButton = "MiddleButton";

// The display's canvas while it shows.
unity::GameObject* RefineryAllDisplayObject()
{
  for (const auto& [canvas, name] : RefineryAllVisibleCanvases())
    if (name == kRefineryAllDisplayCanvas)
      return canvas->gameObject();
  return nullptr;
}

// Presses the display's close button: the first time through UnityEngine.UI.Button's own press, which checks that the
// button is active and interactable and calls its listeners; the second time as a pointer click on the control. Says
// which way it took, or why it could not.
std::string PressRefineryAllDisplay(unity::GameObject* display, int32_t attempt)
{
  auto* controls = display->GetComponentsInChildren<unity::Selectable>(false);
  for (size_t i = 0; controls && i < controls->size(); ++i) {
    auto* control = (*controls)[i];
    auto* owner   = unity::Alive(control) ? control->gameObject() : nullptr;
    if (!owner || owner->Name() != kRefineryAllDisplayButton)
      continue;
    const auto kind = il2cpp::ClassName(control->klass);
    if (attempt == 0) {
      if (auto* button = owner->GetComponent<unity::Button>(); unity::Alive(button)) {
        button->Press();
        return std::format("pressed {} ({}) as a button", kRefineryAllDisplayButton, kind);
      }
    }
    if (control->HasMethod<void(il2cpp::Object*)>("OnPointerClick")) {
      if (auto* event = il2cpp::New<unity::PointerEventData>(unity::EventSystem::current())) {
        control->Call<"OnPointerClick">(event);
        return std::format("clicked {} ({}) as a pointer would", kRefineryAllDisplayButton, kind);
      }
      return std::format("{} ({}) found, but no pointer event could be made", kRefineryAllDisplayButton, kind);
    }
    return std::format("{} ({}) found, but it is no button and takes no pointer click", kRefineryAllDisplayButton,
                       kind);
  }
  return std::format("no {} on the display", kRefineryAllDisplayButton);
}

// Every tick while a run waits for the answer to a purchase: notes the display, and closes it once it showed long
// enough. `run` names the run for the log.
void WatchRefineryAllDisplay(const char* run)
{
  auto&      display = refinery_all_display;
  const auto now     = RefineryAllClock::now();
  auto*      object  = RefineryAllDisplayObject();
  if (!object) {
    if (display.shows) {
      display.shows  = false;
      display.closed = now;
      spdlog::info("[RefineryAll] {} run: the display of what the game gave closed after {} ms", run,
                   std::chrono::duration_cast<std::chrono::milliseconds>(now - display.opened).count());
    }
    return;
  }
  if (!display.shows) {
    display.shows  = true;
    display.opened = now;
    if (!display.seen)
      spdlog::info("[RefineryAll] {} run: the display of what the game gave came up", run);
    display.seen = true;
  }
  if (display.given_up || now - display.opened < kRefineryAllDisplayTime
      || (display.presses > 0 && now - display.pressed < kRefineryAllDisplayTime))
    return;
  if (display.presses >= 2) {
    display.given_up = true;
    spdlog::info("[RefineryAll] {} run: the display stays up after both ways of pressing {}; the run waits for the "
                 "player to close it",
                 run, kRefineryAllDisplayButton);
    return;
  }
  const auto how  = PressRefineryAllDisplay(object, display.presses);
  display.pressed = now;
  ++display.presses;
  spdlog::info("[RefineryAll] {} run: closing the display after {} ms: {}", run,
               std::chrono::duration_cast<std::chrono::milliseconds>(now - display.opened).count(), how);
}

// At each purchase of a run: the display has not come up for it yet.
void ResetRefineryAllDisplay()
{
  refinery_all_display = {};
}

// --- A run over the tabs ---

void CountRefineryAll(ShopSceneManager* manager)
{
  refinery_all_counted       = RefineryAllClock::now();
  refinery_all_ready_tabs    = 0;
  refinery_all_ready_bundles = 0;
  for (const auto category : manager->RefineryCategories())
    if (const auto ready = RefineryAllReady(manager, category); ready > 0) {
      ++refinery_all_ready_tabs;
      refinery_all_ready_bundles += ready;
      // Which bundles they are, once per tab and ready count.
      if (auto [logged, added] = refinery_all_logged.try_emplace(category, ready); added || logged->second != ready) {
        logged->second = ready;
        LogRefineryAllBundles(manager, category, ready, "counted for the button");
      }
    }
}

// Ends a run; `brief` is the short text for a narrow button.
void FinishRefineryAll(std::string result, std::string brief)
{
  spdlog::info("[RefineryAll] {} ({} tabs, {} bundles)", result, refinery_all_tabs_done, refinery_all_bundles_done);
  refinery_all_running      = false;
  refinery_all_waiting      = false;
  refinery_all_result       = std::move(result);
  refinery_all_result_brief = std::move(brief);
  refinery_all_result_until = RefineryAllClock::now() + std::chrono::seconds(5);
  refinery_all_counted      = {};
}

// The territory capture tab: after its purchase the game at times closes the refinery without refining (06.12.),
// which ends the run, so it comes last.
constexpr std::string_view kRefineryAllLastTab = "Refining_Territory_Capture";

bool RefineryAllLast(int64_t category)
{
  const auto& names = RefineryAllCategoryNames();
  const auto  found = names.find(category);
  return found != names.end() && found->second == kRefineryAllLastTab;
}

void StartRefineryAll(ShopSceneManager* manager)
{
  refinery_all_queue.clear();
  for (const auto category : manager->RefineryCategories())
    if (RefineryAllReady(manager, category) > 0)
      refinery_all_queue.push_back(category);
  if (refinery_all_queue.empty())
    return;
  std::ranges::stable_partition(refinery_all_queue, [](int64_t category) { return !RefineryAllLast(category); });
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

// The purchase the run waits for refined nothing: the tab is left out for the rest of the session, as one the game
// reports ready but does not refine (tab 18 on 03.12.), and not counted as refined. The run goes on with the next tab.
void LeaveOutRefineryAll(const std::string& why)
{
  const auto category = refinery_all_queue[refinery_all_index];
  refinery_all_stuck.insert(category);
  if (refinery_all_attempts == 1)
    --refinery_all_tabs_done;
  refinery_all_bundles_done -= refinery_all_sent;
  spdlog::info("[RefineryAll] tab {} ({}): {} after a purchase of {}; the button leaves the tab out for this session",
               category, RefineryAllCategoryName(category), why, refinery_all_sent);
  refinery_all_waiting = false;
  ++refinery_all_index;
  refinery_all_attempts = 0;
}

// One step of a run, every tick: waits for the answer to the last purchase, else sends the next one.
void StepRefineryAll(ShopSceneManager* manager)
{
  const auto now = RefineryAllClock::now();
  if (refinery_all_waiting) {
    // The game's answer is its display of what was refined, closed again, or else a ready count that dropped and no
    // display for a while. The game's purchase confirmation comes far too often to tell.
    const auto& display = refinery_all_display;
    if (display.shows)
      return;
    const auto category = refinery_all_queue[refinery_all_index];
    const auto ready    = manager->ReadyBundles(category);
    const auto elapsed  = now - refinery_all_claimed_at;
    const bool closed   = display.seen && now - display.closed >= kRefineryAllAnswerGap;
    const bool dropped  = !display.seen && ready < refinery_all_sent && elapsed >= kRefineryAllNoDisplay;
    if (closed || dropped) {
      refinery_all_waiting  = false;
      refinery_all_timeouts = 0;
      // Answered: RefineryAllReady checks a few seconds later whether the tab's count dropped.
      if (closed)
        refinery_all_claims[category] = {refinery_all_sent, now};
      // Bundles left that are still ready, fewer than before: the same tab once more.
      if (ready <= 0 || ready >= refinery_all_sent || refinery_all_attempts >= kRefineryAllMaxAttempts) {
        ++refinery_all_index;
        refinery_all_attempts = 0;
      }
    } else if (!display.seen && elapsed > kRefineryAllTimeout) {
      // No display and no drop: nothing was refined.
      LeaveOutRefineryAll(std::format("no display and still {} ready {} s", ready,
                                      std::chrono::duration_cast<std::chrono::seconds>(kRefineryAllTimeout).count()));
      if (++refinery_all_timeouts >= 2) {
        FinishRefineryAll("Keine Antwort vom Spiel, angehalten", "Keine Antwort");
        return;
      }
    } else {
      return;
    }
  }
  while (refinery_all_index < refinery_all_queue.size()) {
    const auto category = refinery_all_queue[refinery_all_index];
    const auto ready    = RefineryAllReady(manager, category);
    if (ready <= 0) {
      ++refinery_all_index;
      refinery_all_attempts = 0;
      continue;
    }
    if (refinery_all_attempts++ == 0)
      ++refinery_all_tabs_done;
    refinery_all_bundles_done += ready;
    refinery_all_sent       = ready;
    refinery_all_waiting    = true;
    refinery_all_claimed_at = now;
    spdlog::info("[RefineryAll] tab {}: refining {} bundles", category, ready);
#ifdef NGO_READ_TESTS
    RefineryAllCanvasSnapshot();
#endif
    ResetRefineryAllDisplay();
    manager->BulkClaim(category);
    return;
  }
  FinishRefineryAll(std::format("{} Reiter raffiniert, {} Pakete", refinery_all_tabs_done, refinery_all_bundles_done),
                    std::format("{} Pakete raffiniert", refinery_all_bundles_done));
}

void StopRefineryAll(const char* why, const char* brief)
{
  if (refinery_all_running)
    FinishRefineryAll(why, brief);
}

// --- The faction shop's category ---

// The value of the ShopCategory called `name`, or `fallback`.
int64_t RefineryAllCategoryValue(std::string_view name, int64_t fallback)
{
  for (const auto& [value, known] : RefineryAllCategoryNames())
    if (known == name)
      return value;
  return fallback;
}

#ifdef NGO_READ_TESTS
// --- Read test: the faction shop. Built only with NGO_READ_TESTS (spielwiese), never in a release. ---
// The faction shop has the same selection header, at its bottom, for one category (Factions) and one faction tab at
// a time. Nothing is claimed or switched here: it logs what the faction button sees.

// An object's instance fields: numbers, flags, enums and strings with their values, other references by class.
std::string RefineryAllFields(il2cpp::Object* object)
{
  if (!object)
    return "null";
  std::string text = il2cpp::ClassName(object->klass) + ":";
  for (auto* klass = object->klass; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto name = il2cpp::ClassName(klass);
    if (name.starts_with("UnityEngine.") || name == "System.Object")
      break;
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
      if (!field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
        continue;
      const auto* data  = reinterpret_cast<const char*>(object) + field->offset;
      auto        value = RefineryAllSimple(field->type, data);
      if (value.empty()) {
        auto* type_class = il2cpp_class_from_type(field->type);
        if (type_class && !il2cpp_class_is_valuetype(type_class)) {
          il2cpp::Object* reference = nullptr;
          std::memcpy(&reference, data, sizeof(reference));
          value = reference ? "(" + il2cpp::ClassName(reference->klass) + ")" : "null";
        } else {
          value = "(" + RefineryAllTypeName(field->type) + ")";
        }
      }
      text += std::format(" {}={}", field->name, value.size() > 80 ? value.substr(0, 80) + "..." : value);
    }
  }
  return text.size() > 3000 ? text.substr(0, 3000) + " ..." : text;
}

// The methods of an object's class and its bases up to Unity's whose names hold one of `words`, with their
// parameters' types.
std::string RefineryAllMethods(il2cpp::Object* object, std::initializer_list<std::string_view> words)
{
  std::string text;
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto name = il2cpp::ClassName(klass);
    if (name.starts_with("UnityEngine.") || name == "System.Object")
      break;
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(klass, &iter)) {
      const std::string_view method_name = method->name;
      const auto named = [&](std::string_view word) { return method_name.find(word) != std::string_view::npos; };
      if (std::ranges::none_of(words, named))
        continue;
      std::string params;
      for (uint8_t index = 0; index < method->parameters_count; ++index)
        params += (index ? ", " : "") + RefineryAllTypeName(method->parameters[index]);
      text += std::format("\n  {}.{}({})", name, method_name, params);
    }
  }
  return text.empty() ? " none" : text;
}

// Once a second while the faction shop shows: its tab state, the counts and ready bundles when they change, and once
// per header where the header's controls sit.
void RefineryAllFactionProbe(SelectionHeaderWidget* header, ShopSceneManager* manager)
{
  static RefineryAllClock::time_point last{};
  if (RefineryAllClock::now() - last < std::chrono::seconds(1))
    return;
  last = RefineryAllClock::now();

  static auto& store_handle = *new il2cpp::GcHandle;
  static auto  searched     = RefineryAllClock::time_point{};
  auto*        store        = store_handle.Get<FactionsStoreViewController>();
  if (!unity::Alive(store) && RefineryAllClock::now() - searched >= std::chrono::seconds(2)) {
    searched = RefineryAllClock::now();
    if ((store = unity::FindObject<FactionsStoreViewController>()))
      store_handle = il2cpp::GcHandle::Strong(store);
  }
  if (!unity::Alive(store) || store->header() != header)
    return;

  auto*        tabs = store->tabs();
  static bool  described = false;
  if (!described) {
    described = true;
    spdlog::info("[RefineryAll] faction shop read test: tab controller {}; its switch methods:{}",
                 RefineryAllFields(tabs), RefineryAllMethods(tabs, {"Select", "Tab", "Index"}));
    // How the shop claims and purchases, to see whether the faction shop's claim button takes another way.
    spdlog::info("[RefineryAll] faction shop read test: the shop manager's claim and purchase methods:{}",
                 RefineryAllMethods(manager, {"Claim", "Purchase"}));
  }

  // Where the bottom header's controls sit, in the header's own space, once per header.
  static auto& described_header = *new il2cpp::GcHandle;
  if (described_header.Get<SelectionHeaderWidget>() != header) {
    described_header = il2cpp::GcHandle::Strong(header);
    auto*       self = header->As<unity::Component>();
    auto*       own  = self ? self->transform() : nullptr;
    auto*       rect = own ? own->As<unity::RectTransform>() : nullptr;
    std::string layout;
    if (rect) {
      const auto box = rect->rect();
      layout += std::format("header {:.0f} to {:.0f} wide, {:.0f} high; ", box.x, box.x + box.width, box.height);
      for (const auto& [name, control] : header->Controls())
        if (const auto place = RefineryAllBox(control, rect))
          layout += std::format("{} {:.0f} to {:.0f}, ", name, place->x, place->x + place->width);
      layout += std::format("text ends at {:.0f}", RefineryAllTextEnd(header, rect));
    }
    spdlog::info("[RefineryAll] faction shop header: {}", layout.empty() ? "no box" : layout);
  }

  static const int64_t category = RefineryAllCategoryValue("Factions", 5);
  const auto           ready    = manager->ReadyBundles(category);
  const auto           selected = manager->SelectedBundles(category);
  const auto           title    = store->title();
  const auto           state    = std::format("{} {} {} {}", title, RefineryAllFields(tabs), ready, selected);
  static auto&         logged   = *new std::string;
  if (state == logged)
    return;
  logged = state;
  spdlog::info("[RefineryAll] faction shop \"{}\": tab controller {}", title, RefineryAllFields(tabs));
  if (ready > 0)
    LogRefineryAllBundles(manager, category, ready, "faction shop, the tab on screen");
  else
    spdlog::info("[RefineryAll] tab {} ({}): {} selected, 0 ready; faction shop, the tab on screen", category,
                 RefineryAllCategoryName(category), selected);
}
#endif

// --- A run over the factions ---
// The faction shop shows one faction at a time; its selection and ready bundles are those of the faction on screen,
// all in the one category Factions. A run opens each faction tab in turn through the game's own tab bar, as the
// player's click on the tab would, and claims there what the player selected and is ready, through the game's own
// claim, as the player's click on its claim button would. The game's display of what was claimed covers the shop: the
// run waits for it, closes it after a moment and goes on. In the end it opens the faction it started from again.

// The faction shop, looked for at most every 2 s.
FactionsStoreViewController* FactionAllStore()
{
  static auto&                        held     = *new il2cpp::GcHandle;
  static RefineryAllClock::time_point searched = {};
  if (auto* store = held.Get<FactionsStoreViewController>(); unity::Alive(store))
    return store;
  if (RefineryAllClock::now() - searched < std::chrono::seconds(2))
    return nullptr;
  searched = RefineryAllClock::now();
  auto* store = unity::FindObject<FactionsStoreViewController>();
  if (store)
    held = il2cpp::GcHandle::Strong(store);
  return store;
}

TabBar* FactionAllBar(FactionsStoreViewController* store)
{
  auto* tabs = static_cast<TabBarViewController*>(store->tabs());
  return tabs ? tabs->tabBar() : nullptr;
}

int64_t FactionAllCategory()
{
  static const int64_t category = RefineryAllCategoryValue("Factions", 5);
  return category;
}

void FinishFactionAll(std::string result, std::string brief)
{
  spdlog::info("[RefineryAll] faction run: {} ({} factions, {} bundles)", result, faction_all_factions_done,
               faction_all_bundles_done);
  faction_all_running      = false;
  faction_all_result       = std::move(result);
  faction_all_result_brief = std::move(brief);
  faction_all_result_until = RefineryAllClock::now() + std::chrono::seconds(5);
  faction_all_hidden_why.clear();
}

// Opens the faction the run started from again.
void ReturnFactionAll(TabBar* bar)
{
  if (bar && faction_all_return >= 0 && faction_all_return < bar->Count() && bar->SelectedIndex() != faction_all_return)
    bar->RequestSelect(faction_all_return);
}

void StartFactionAll(FactionsStoreViewController* store)
{
  auto* bar = FactionAllBar(store);
  faction_all_count = bar ? bar->Count() : 0;
  if (faction_all_count <= 0) {
    spdlog::info("[RefineryAll] faction run: no faction tabs found");
    faction_all_result       = "Keine Fraktionen gefunden";
    faction_all_result_brief = "Keine Fraktionen";
    faction_all_result_until = RefineryAllClock::now() + std::chrono::seconds(5);
    return;
  }
  faction_all_running       = true;
  faction_all_return        = bar->SelectedIndex();
  faction_all_index         = 0;
  faction_all_attempts      = 0;
  faction_all_timeouts      = 0;
  faction_all_factions_done = 0;
  faction_all_bundles_done  = 0;
  faction_all_phase         = kFactionAllSwitch;
  faction_all_hidden_why.clear();
  faction_all_result.clear();
  spdlog::info("[RefineryAll] the player started a faction run over {} factions, from tab {}", faction_all_count,
               faction_all_return);
}

void NextFactionAll()
{
  ++faction_all_index;
  faction_all_attempts = 0;
  faction_all_phase    = kFactionAllSwitch;
}

// As LeaveOutRefineryAll, for the faction the run waits for: left out for the session, not counted as claimed.
void LeaveOutFactionAll(const std::string& why)
{
  faction_all_stuck.insert(std::format("{}|{}", faction_all_index, faction_all_title));
  if (faction_all_attempts == 1)
    --faction_all_factions_done;
  faction_all_bundles_done -= faction_all_sent;
  spdlog::info("[RefineryAll] faction tab {} (\"{}\"): {} after a claim of {}; the button leaves it out for this "
               "session",
               faction_all_index, faction_all_title, why, faction_all_sent);
  NextFactionAll();
}

// One step of a faction run, every tick while the shop shows.
void StepFactionAll(FactionsStoreViewController* store, ShopSceneManager* manager)
{
  auto* bar = FactionAllBar(store);
  if (!bar) {
    FinishFactionAll("Fraktionsleiste nicht gefunden, angehalten", "Angehalten");
    return;
  }
  const auto now      = RefineryAllClock::now();
  const auto elapsed  = now - faction_all_since;
  const auto category = FactionAllCategory();
  switch (faction_all_phase) {
  case kFactionAllSwitch:
    if (faction_all_index >= faction_all_count) {
      ReturnFactionAll(bar);
      FinishFactionAll(std::format("{} Fraktionen eingefordert, {} Pakete", faction_all_factions_done,
                                   faction_all_bundles_done),
                       std::format("{} Pakete eingefordert", faction_all_bundles_done));
      return;
    }
    if (bar->SelectedIndex() != faction_all_index)
      bar->RequestSelect(faction_all_index);
    faction_all_phase = kFactionAllSettle;
    faction_all_since = now;
    return;

  case kFactionAllSettle: {
    if (bar->SelectedIndex() != faction_all_index) {
      if (elapsed > kFactionAllOpenTimeout) {
        spdlog::info("[RefineryAll] faction tab {} did not open; the run goes on", faction_all_index);
        NextFactionAll();
      }
      return;
    }
    // The shop shows the faction's bundles a moment after its tab is selected.
    if (elapsed < kFactionAllSettleTime)
      return;
    const auto title = store->title();
    if (faction_all_stuck.contains(std::format("{}|{}", faction_all_index, title))) {
      NextFactionAll();
      return;
    }
    const auto ready = manager->ReadyBundles(category);
    if (ready <= 0) {
      spdlog::info("[RefineryAll] faction tab {} (\"{}\"): {} selected, 0 ready", faction_all_index, title,
                   manager->SelectedBundles(category));
      NextFactionAll();
      return;
    }
    LogRefineryAllBundles(manager, category, ready, std::format("faction tab {} (\"{}\"), claimed now",
                                                                faction_all_index, title));
    if (faction_all_attempts++ == 0)
      ++faction_all_factions_done;
    faction_all_bundles_done += ready;
    faction_all_sent     = ready;
    faction_all_title    = title;
    faction_all_phase    = kFactionAllAnswer;
    faction_all_since    = now;
    spdlog::info("[RefineryAll] faction tab {} (\"{}\"): claiming {} bundles", faction_all_index, title, ready);
#ifdef NGO_READ_TESTS
    RefineryAllCanvasSnapshot();
#endif
    ResetRefineryAllDisplay();
    manager->BulkClaim(category);
    return;
  }

  case kFactionAllAnswer: {
    // As in the refinery: the game's display of what was claimed, closed again, or a ready count that dropped and no
    // display for a while.
    const auto& display = refinery_all_display;
    if (display.shows)
      return;
    const auto ready   = manager->ReadyBundles(category);
    const bool closed  = display.seen && now - display.closed >= kRefineryAllAnswerGap;
    const bool dropped = !display.seen && elapsed >= kRefineryAllNoDisplay;
    if (ready < faction_all_sent && (closed || dropped)) {
      faction_all_timeouts = 0;
      // Bundles left that are still ready, fewer than before: the same faction once more.
      if (ready > 0 && faction_all_attempts < kRefineryAllMaxAttempts) {
        faction_all_phase = kFactionAllSettle;
        faction_all_since = now;
      } else {
        NextFactionAll();
      }
      return;
    }
    // Answered, yet as many still ready a few seconds after: the faction is left out for this session.
    if (display.seen) {
      faction_all_timeouts = 0;
      if (now - display.closed >= kRefineryAllSettle) {
        const auto title = store->title();
        faction_all_stuck.insert(std::format("{}|{}", faction_all_index, title));
        LogRefineryAllBundles(manager, category, ready,
                              std::format("faction \"{}\" still has as many after the game showed what a claim of {} "
                                          "gave, so the button leaves it out for this session",
                                          title, faction_all_sent));
        NextFactionAll();
      }
      return;
    }
    if (elapsed > kRefineryAllTimeout) {
      // As in the refinery: nothing was claimed.
      LeaveOutFactionAll(std::format("no display and still {} ready {} s", ready,
                                     std::chrono::duration_cast<std::chrono::seconds>(kRefineryAllTimeout).count()));
      if (++faction_all_timeouts >= 2) {
        ReturnFactionAll(bar);
        FinishFactionAll("Keine Antwort vom Spiel, angehalten", "Keine Antwort");
      }
    }
    return;
  }
  }
}

// The faction shop's part of the frame: its button and a run. True while it takes the frame, so the refinery's part
// leaves the shop alone.
bool FactionAllFrame(SelectionHeaderWidget* header, ShopSceneManager* manager, unity::RectTransform* anchor,
                     bool clicked)
{
  auto*      store = Config::Get().ui.refinery_all ? FactionAllStore() : nullptr;
  const bool open  = store && unity::ActiveAndEnabled(store);
  const bool shows = open && header && manager && anchor && store->header() == header
                     && unity::ActiveAndEnabled(header) && CanvasController::Shows(header)
                     && !manager->IsRefiningCategory() && !manager->IsBulkClaimFeatureDisabled();
  if (faction_all_running) {
    const auto now = RefineryAllClock::now();
    if (faction_all_phase == kFactionAllAnswer)
      WatchRefineryAllDisplay("faction");
    // The game closed the shop after a claim without showing what it gave: its error message.
    const bool error = faction_all_phase == kFactionAllAnswer && !refinery_all_display.seen;
    if (!store) {
      if (error && now - faction_all_since >= kRefineryAllErrorTime)
        LeaveOutFactionAll("the game closed the faction shop without showing what it gave");
      FinishFactionAll("Fraktionsshop verlassen, angehalten", "Angehalten");
    } else if (!shows) {
      // The game's display of what was claimed covers the shop: the run waits while the shop is there, and stops
      // only when it is gone or stays away for long.
      HideRefineryAll(faction_all_ui);
      if (faction_all_hidden_why.empty()) {
        faction_all_hidden_since = now;
        faction_all_hidden_why   = !open     ? "shop hidden"
                                   : !header ? "no header"
                                   : !anchor ? "no claim button"
                                             : "covered";
        faction_all_cover_logged = false;
        spdlog::info("[RefineryAll] the faction shop does not show ({}); the run waits", faction_all_hidden_why);
      }
#ifdef NGO_READ_TESTS
      RefineryAllCoverProbe("faction", now - faction_all_hidden_since, faction_all_cover_logged);
#endif
      if (error && now - faction_all_hidden_since >= kRefineryAllErrorTime)
        LeaveOutFactionAll("the game closed the faction shop without showing what it gave");
      if (now - faction_all_hidden_since <= kFactionAllAway)
        return true;
      FinishFactionAll("Fraktionsshop verlassen, angehalten", "Angehalten");
    } else if (!faction_all_hidden_why.empty()) {
      spdlog::info("[RefineryAll] the faction shop shows again after {} ms; the run goes on",
                   std::chrono::duration_cast<std::chrono::milliseconds>(RefineryAllClock::now()
                                                                          - faction_all_hidden_since)
                       .count());
      faction_all_hidden_why.clear();
    }
  }
  if (!shows) {
    HideRefineryAll(faction_all_ui);
    return false;
  }
#ifdef NGO_READ_TESTS
  RefineryAllFactionProbe(header, manager);
#endif

  auto* button = faction_all_ui.button.Get<unity::RectTransform>();
  if (!unity::Alive(button) || faction_all_ui.anchor.Get<unity::RectTransform>() != anchor)
    button = CreateRefineryAllButton(faction_all_ui, header, anchor, "CommunityMod_FactionAll");
  if (!button)
    return true;
  faction_all_ui.room = PlaceRefineryAll(faction_all_ui, header, button, anchor, true);
  if (auto* object = button->gameObject())
    object->SetActive(faction_all_ui.room != kRefineryAllNoRoom);
  faction_all_ui.visible = faction_all_ui.room != kRefineryAllNoRoom;

  if (clicked) {
    if (faction_all_running) {
      spdlog::info("[RefineryAll] the player stopped the faction run");
      ReturnFactionAll(FactionAllBar(store));
      FinishFactionAll(std::format("Abgebrochen nach {} Fraktionen", faction_all_factions_done), "Abgebrochen");
    } else {
      StartFactionAll(store);
    }
  }
  if (faction_all_running)
    StepFactionAll(store, manager);

  const bool brief = faction_all_ui.room == kRefineryAllBrief;
  if (faction_all_running) {
    const auto shown = std::min(faction_all_index + 1, faction_all_count);
    SetRefineryAllLook(faction_all_ui,
                       brief ? std::format("Fraktion {}/{} … abbrechen", shown, faction_all_count)
                             : std::format("Fordere Fraktion {} von {} ein … abbrechen", shown, faction_all_count),
                       kRefineryAllBusy);
    return true;
  }
  if (!faction_all_result.empty() && RefineryAllClock::now() < faction_all_result_until) {
    SetRefineryAllLook(faction_all_ui, brief ? faction_all_result_brief : faction_all_result, kRefineryAllNothing);
    return true;
  }
  // Only the faction on screen tells what is ready; the others show it when their tab opens.
  auto*      bar   = FactionAllBar(store);
  const auto count = bar ? bar->Count() : 0;
  SetRefineryAllLook(faction_all_ui,
                     brief ? std::string("Alle einfordern")
                           : std::format("Alle Fraktionen einfordern · {} Fraktionen", count),
                     count > 0 ? kRefineryAllReady : kRefineryAllNothing);
  return true;
}

// --- Frame ---

// Every frame while a button shows, as a click is shorter than the tick: the frame the left button goes down over it.
bool RefineryAllClicked(RefineryAllUi& ui)
{
  if (!ui.visible) {
    ui.mouse_down = false;
    return false;
  }
  const bool down = unity::Input::GetMouseButton(0);
  const bool click = down && !ui.mouse_down;
  ui.mouse_down    = down;
  auto* button     = click ? ui.button.Get<unity::RectTransform>() : nullptr;
  return unity::Alive(button) && MouseOver(button);
}

void RefineryAllFrame()
{
  const bool clicked         = RefineryAllClicked(refinery_all_ui);
  const bool faction_clicked = RefineryAllClicked(faction_all_ui);
  static Throttle throttle(std::chrono::milliseconds(100));
  if (!clicked && !faction_clicked && !throttle.Due())
    return;

  auto* header  = Config::Get().ui.refinery_all ? unity::Newest<SelectionHeaderWidget>() : nullptr;
  auto* manager = header && unity::Alive(header) ? RefineryAllManager() : nullptr;
  auto* anchor_component = manager ? header->claimButton() : nullptr;
  auto* anchor = unity::Alive(anchor_component) ? anchor_component->transform()->As<unity::RectTransform>() : nullptr;

  if (FactionAllFrame(header, manager, anchor, faction_clicked)) {
    HideRefineryAll(refinery_all_ui);
    StopRefineryAll("Raffinerie verlassen, angehalten", "Angehalten");
    return;
  }

  if (refinery_all_running && refinery_all_waiting)
    WatchRefineryAllDisplay("refinery");

  // Why the refinery does not show, for the log of a paused run; empty while it shows.
  const char* why = !header ? "no header"
                    : !manager ? "no shop manager"
                    : !anchor ? "no bulk refine button"
                    : !unity::ActiveAndEnabled(header) ? "header inactive"
                    : !CanvasController::Shows(header) ? "canvas hidden"
                    : !manager->IsRefiningCategory() ? "not a refinery tab"
                    : manager->IsBulkClaimFeatureDisabled() ? "bulk refine disabled"
                                                            : "";
  if (*why) {
    HideRefineryAll(refinery_all_ui);
    if (!refinery_all_running)
      return;
    // The game's display of what was refined covers the refinery for a moment: the run waits for it.
    const auto now = RefineryAllClock::now();
    if (refinery_all_hidden_why.empty()) {
      refinery_all_hidden_since = now;
      refinery_all_hidden_why   = why;
      refinery_all_cover_logged = false;
      spdlog::info("[RefineryAll] the refinery does not show ({}); the run waits", why);
    }
#ifdef NGO_READ_TESTS
    RefineryAllCoverProbe("refinery", now - refinery_all_hidden_since, refinery_all_cover_logged);
#endif
    // The game closed the refinery after a purchase without showing what it gave: its error message for a tab it
    // reports ready but cannot refine. The run goes on with the next tab if the refinery shows again in time.
    if (refinery_all_waiting && !refinery_all_display.seen && now - refinery_all_hidden_since >= kRefineryAllErrorTime)
      LeaveOutRefineryAll("the game closed the refinery without showing what it gave");
    // While the display shows, the run waits for it as long as for the faction shop.
    const auto pause = refinery_all_display.shows ? kFactionAllAway : kRefineryAllPause;
    if (now - refinery_all_hidden_since > pause) {
      refinery_all_hidden_why.clear();
      StopRefineryAll("Raffinerie verlassen, angehalten", "Angehalten");
    }
    return;
  }
  if (!refinery_all_hidden_why.empty()) {
    spdlog::info("[RefineryAll] the refinery shows again after {} ms; the run goes on",
                 std::chrono::duration_cast<std::chrono::milliseconds>(RefineryAllClock::now()
                                                                        - refinery_all_hidden_since)
                     .count());
    refinery_all_hidden_why.clear();
  }

  auto* button = refinery_all_ui.button.Get<unity::RectTransform>();
  if (!unity::Alive(button) || refinery_all_ui.anchor.Get<unity::RectTransform>() != anchor)
    button = CreateRefineryAllButton(refinery_all_ui, header, anchor, "CommunityMod_RefineryAll");
  if (!button)
    return;
  // Without room next to the game's controls the button hides; a run goes on.
  refinery_all_ui.room = PlaceRefineryAll(refinery_all_ui, header, button, anchor, false);
  if (auto* object = button->gameObject())
    object->SetActive(refinery_all_ui.room != kRefineryAllNoRoom);
  refinery_all_ui.visible = refinery_all_ui.room != kRefineryAllNoRoom;

  if (clicked) {
    if (refinery_all_running) {
      spdlog::info("[RefineryAll] the player stopped the run");
      FinishRefineryAll(std::format("Abgebrochen nach {} Reitern", refinery_all_tabs_done), "Abgebrochen");
    } else {
      StartRefineryAll(manager);
    }
  }

  if (refinery_all_running) {
    StepRefineryAll(manager);
  }
  const bool brief = refinery_all_ui.room == kRefineryAllBrief;
  if (refinery_all_running) {
    const auto shown_tab = std::min(refinery_all_index + 1, refinery_all_queue.size());
    SetRefineryAllLook(refinery_all_ui,
                       brief ? std::format("Reiter {}/{} … abbrechen", shown_tab, refinery_all_queue.size())
                             : std::format("Raffiniere Reiter {} von {} … abbrechen", shown_tab,
                                           refinery_all_queue.size()),
                       kRefineryAllBusy);
    return;
  }
  if (!refinery_all_result.empty() && RefineryAllClock::now() < refinery_all_result_until) {
    SetRefineryAllLook(refinery_all_ui, brief ? refinery_all_result_brief : refinery_all_result, kRefineryAllNothing);
    return;
  }
  if (RefineryAllClock::now() - refinery_all_counted >= std::chrono::seconds(1))
    CountRefineryAll(manager);
  if (refinery_all_ready_tabs == 0)
    SetRefineryAllLook(refinery_all_ui,
                       brief ? "Alle raffinieren · nichts" : "Alle Reiter raffinieren · nichts bereit",
                       kRefineryAllNothing);
  else
    SetRefineryAllLook(refinery_all_ui,
                       brief ? std::format("Alle raffinieren · {}", refinery_all_ready_bundles)
                             : std::format("Alle Reiter raffinieren · {} Reiter, {} Pakete", refinery_all_ready_tabs,
                                           refinery_all_ready_bundles),
                       kRefineryAllReady);
}

void ResetRefineryAll()
{
  refinery_all_hidden_why.clear();
  refinery_all_running = false;
  refinery_all_waiting = false;
  refinery_all_result.clear();
  refinery_all_result_brief.clear();
  refinery_all_counted = {};
  faction_all_running  = false;
  faction_all_hidden_why.clear();
  faction_all_result.clear();
  faction_all_result_brief.clear();
  for (auto* ui : {&refinery_all_ui, &faction_all_ui}) {
    ui->visible    = false;
    ui->mouse_down = false;
  }
}

bool InstallRefineryAll()
{
  // Bound and released with its data, so only a header on screen is found.
  unity::Track<SelectionHeaderWidget>("OnDidBindContext", "OnAboutToReleaseContext");
  return true;
}
} // namespace

const Feature kRefineryAll{"RefineryAll", nullptr, InstallRefineryAll, RefineryAllFrame, ResetRefineryAll};
