// [ngo] refinery_all: a button "Alle Reiter raffinieren" next to the game's own bulk refine button in the refinery.
// One click refines every refinery tab in turn, exactly as the player's own click on each tab's bulk refine button
// would: per tab one purchase of the player's selected bundles that are ready, through the game's own
// BulkClaimSelectionByCategory. Before the next tab it waits for the game's answer to the purchase, or for the tab's
// ready count to drop, so the server gets no more requests than by hand. A second click stops it, and so does
// leaving the refinery; the game's own display of what was refined only pauses it, for up to 10 s. A tab that still
// reports as many ready bundles after a confirmed purchase is left out for the rest of the session, so its bundles are
// never refined twice by the button. Which bundles a tab counts as ready is logged, with whether the shop offers
// each of them now. The button sits left of the game's controls that show, with a shorter text or none where room is
// short. The faction shop, which uses the same header at its bottom, gets no button yet, only a read test.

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
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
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

// The button and its label, a sibling of the game's bulk refine button. Never destroyed: Unity destroys them with the
// header.
auto& refinery_all_button = *new il2cpp::GcHandle;
auto& refinery_all_image  = *new il2cpp::GcHandle;
auto& refinery_all_label  = *new il2cpp::GcHandle;
// The game's button the mod's one was placed next to.
auto&       refinery_all_anchor = *new il2cpp::GcHandle;
std::string refinery_all_text;
int32_t     refinery_all_color = -1;
// Where the button was placed last, and which of the header's controls showed then.
unity::Rect refinery_all_placed{};
std::string refinery_all_layout;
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
std::string                  refinery_all_result_brief;
RefineryAllClock::time_point refinery_all_result_until{};
// Since when a run has not seen the refinery; the game's display of what was refined covers it for a moment.
RefineryAllClock::time_point refinery_all_hidden_since{};
std::string                  refinery_all_hidden_why;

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
// The least time between two purchases after the game's answer, and after only the ready count dropped.
constexpr auto kRefineryAllAnswerGap = std::chrono::milliseconds(700);
constexpr auto kRefineryAllDropGap   = std::chrono::milliseconds(1500);
// Purchases of one tab in a row, while each leaves bundles that are still ready.
constexpr int32_t kRefineryAllMaxAttempts = 5;

// How much text the room next to the game's controls takes.
enum RefineryAllRoom : int32_t {
  kRefineryAllNoRoom,
  kRefineryAllBrief,
  kRefineryAllFull,
};
RefineryAllRoom refinery_all_room = kRefineryAllFull;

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
  label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
  label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-12, 0}, {0, 0});
  text.Get<unity::GameObject>()->SetActive(true);

  refinery_all_button = il2cpp::GcHandle::Strong(button_rect);
  refinery_all_image  = image ? il2cpp::GcHandle::Strong(image) : il2cpp::GcHandle();
  refinery_all_label  = il2cpp::GcHandle::Strong(label);
  refinery_all_anchor = il2cpp::GcHandle::Strong(anchor);
  refinery_all_text.clear();
  refinery_all_color = -1;
  refinery_all_placed = {};
  refinery_all_layout.clear();
  spdlog::info("[RefineryAll] button added next to the game's bulk refine button");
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

// Places the button left of the leftmost of the header's controls that show, as tall as the tallest of them, and
// right of where the header's "ready x/y" text ends. Measured anew every tick, so it holds at any resolution and
// while the game's controls come and go. Returns how much text fits; with no room the button hides.
RefineryAllRoom PlaceRefineryAll(SelectionHeaderWidget* header, unity::RectTransform* button,
                                 unity::RectTransform* anchor)
{
  auto* parent = anchor->parent();
  auto* space  = parent ? parent->As<unity::RectTransform>() : nullptr;
  if (!space)
    return kRefineryAllNoRoom;
  float       left = 0, bottom = 0, top = 0;
  bool        found = false;
  std::string names, layout;
  for (const auto& [name, control] : header->Controls()) {
    const auto box = RefineryAllBox(control, space);
    if (!box)
      continue;
    if (!found || box->x < left)
      left = box->x;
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

  const float limit = RefineryAllTextEnd(header, space);
  const float right = left - kRefineryAllGap;
  const float room  = right - (limit + kRefineryAllGap);
  const auto  fits  = room >= kRefineryAllFullRoom ? kRefineryAllFull
                      : room >= kRefineryAllLeast  ? kRefineryAllBrief
                                                   : kRefineryAllNoRoom;
  // Logged when the controls that show change, not while they move.
  if (names + std::to_string(fits) != refinery_all_layout) {
    refinery_all_layout = names + std::to_string(fits);
    spdlog::info("[RefineryAll] the header's controls in the button's space: {}text ends at {:.0f}: {}", layout,
                 limit,
                 fits == kRefineryAllFull    ? "full text"
                 : fits == kRefineryAllBrief ? "short text"
                                             : "no room, hidden");
  }
  if (fits == kRefineryAllNoRoom)
    return fits;

  const float       width = std::min(room, fits == kRefineryAllFull ? kRefineryAllWidth : kRefineryAllBriefWide);
  const auto        own   = space->rect();
  const unity::Rect place{right - width / 2 - (own.x + own.width / 2), (bottom + top) / 2 - (own.y + own.height / 2),
                          width, top - bottom};
  if (place.x != refinery_all_placed.x || place.y != refinery_all_placed.y
      || place.width != refinery_all_placed.width || place.height != refinery_all_placed.height) {
    refinery_all_placed = place;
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

void StartRefineryAll(ShopSceneManager* manager)
{
  refinery_all_queue.clear();
  for (const auto category : manager->RefineryCategories())
    if (RefineryAllReady(manager, category) > 0)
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
      // Confirmed: RefineryAllReady checks a few seconds later whether the tab's count dropped.
      if (refinery_all_answered)
        refinery_all_claims[category] = {refinery_all_sent, refinery_all_claimed_at};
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
    refinery_all_answered   = false;
    refinery_all_waiting    = true;
    refinery_all_claimed_at = now;
    spdlog::info("[RefineryAll] tab {}: refining {} bundles", category, ready);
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

// --- Read test: the faction shop. Removed with the other probes before release 2. ---
// The faction shop has the same selection header, at its bottom, for one category (Factions) and one faction tab at
// a time. Nothing is claimed or switched here: it logs what a button there would need.

// The value of the ShopCategory called `name`, or `fallback`.
int64_t RefineryAllCategoryValue(std::string_view name, int64_t fallback)
{
  for (const auto& [value, known] : RefineryAllCategoryNames())
    if (known == name)
      return value;
  return fallback;
}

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

// The methods of an object's class and its bases up to Unity's that select or switch something, with their
// parameters' types.
std::string RefineryAllSwitchMethods(il2cpp::Object* object)
{
  std::string text;
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto name = il2cpp::ClassName(klass);
    if (name.starts_with("UnityEngine.") || name == "System.Object")
      break;
    void* iter = nullptr;
    while (const auto* method = il2cpp_class_get_methods(klass, &iter)) {
      const std::string_view method_name = method->name;
      if (method_name.find("Select") == std::string_view::npos && method_name.find("Tab") == std::string_view::npos
          && method_name.find("Index") == std::string_view::npos)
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
                 RefineryAllFields(tabs), RefineryAllSwitchMethods(tabs));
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
  // Why the refinery does not show, for the log of a paused run; empty while it shows.
  const char* why = !header ? "no header"
                    : !manager ? "no shop manager"
                    : !anchor ? "no bulk refine button"
                    : !unity::ActiveAndEnabled(header) ? "header inactive"
                    : !CanvasController::Shows(header) ? "canvas hidden"
                    : !manager->IsRefiningCategory() ? "not a refinery tab"
                    : manager->IsBulkClaimFeatureDisabled() ? "bulk refine disabled"
                                                            : "";
  // The faction shop has the same header: read test only, no button there yet.
  if (header && manager && !manager->IsRefiningCategory() && unity::ActiveAndEnabled(header))
    RefineryAllFactionProbe(header, manager);
  if (*why) {
    HideRefineryAll();
    if (!refinery_all_running)
      return;
    // The game's display of what was refined covers the refinery for a moment: the run waits for it.
    const auto now = RefineryAllClock::now();
    if (refinery_all_hidden_why.empty()) {
      refinery_all_hidden_since = now;
      refinery_all_hidden_why   = why;
      spdlog::info("[RefineryAll] the refinery does not show ({}); the run waits", why);
    }
    if (now - refinery_all_hidden_since > kRefineryAllPause) {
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

  auto* button = refinery_all_button.Get<unity::RectTransform>();
  if (!unity::Alive(button) || refinery_all_anchor.Get<unity::RectTransform>() != anchor)
    button = CreateRefineryAllButton(header, anchor);
  if (!button)
    return;
  // Without room next to the game's controls the button hides; a run goes on.
  refinery_all_room = PlaceRefineryAll(header, button, anchor);
  if (auto* object = button->gameObject())
    object->SetActive(refinery_all_room != kRefineryAllNoRoom);
  refinery_all_visible = refinery_all_room != kRefineryAllNoRoom;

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
  const bool brief = refinery_all_room == kRefineryAllBrief;
  if (refinery_all_running) {
    const auto shown_tab = std::min(refinery_all_index + 1, refinery_all_queue.size());
    SetRefineryAllLook(brief ? std::format("Reiter {}/{} … abbrechen", shown_tab, refinery_all_queue.size())
                             : std::format("Raffiniere Reiter {} von {} … abbrechen", shown_tab,
                                           refinery_all_queue.size()),
                       kRefineryAllBusy);
    return;
  }
  if (!refinery_all_result.empty() && RefineryAllClock::now() < refinery_all_result_until) {
    SetRefineryAllLook(brief ? refinery_all_result_brief : refinery_all_result, kRefineryAllNothing);
    return;
  }
  if (RefineryAllClock::now() - refinery_all_counted >= std::chrono::seconds(1))
    CountRefineryAll(manager);
  if (refinery_all_ready_tabs == 0)
    SetRefineryAllLook(brief ? "Alle raffinieren · nichts" : "Alle Reiter raffinieren · nichts bereit",
                       kRefineryAllNothing);
  else
    SetRefineryAllLook(brief ? std::format("Alle raffinieren · {}", refinery_all_ready_bundles)
                             : std::format("Alle Reiter raffinieren · {} Reiter, {} Pakete", refinery_all_ready_tabs,
                                           refinery_all_ready_bundles),
                       kRefineryAllReady);
}

void ResetRefineryAll()
{
  refinery_all_hidden_why.clear();
  refinery_all_running    = false;
  refinery_all_waiting    = false;
  refinery_all_visible    = false;
  refinery_all_mouse_down = false;
  refinery_all_result.clear();
  refinery_all_result_brief.clear();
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
