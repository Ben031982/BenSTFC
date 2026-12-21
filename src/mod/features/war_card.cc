// The NGO War Edition's shield time on the card of a player's station (the game's PreScanTargetWidget), while the war
// mode is on. Where the game only says "GESCHÜTZT", the card says until when and how long still; on a station without
// a shield, a strip above the buttons says "SCHILD AUS", and since when when that is known. The time comes from the
// card's own data (the station's StarbaseData.ShieldData, of whatever class and time type it turns out to have) or
// else from the raid list's scan, found by the owner's user id (StarbaseData.UserData.UserId); with neither, "erst
// scannen". Each card's first showing logs what its own data holds, to see whether the game knows the shield without
// a scan. Reads only; nothing is sent to the server.
// Beside the card of an enemy alliance's station, a small window "Aktueller Stand" says what the war mode knows of
// that player (war_status.h): the fights with them, the loot and their station. Its "–" folds it into a tab beside
// the card and the tab opens it again; [ngo] war_status_shown keeps that.

#include "config.h"
#include "features/features.h"
#include "features/raid_list.h"
#include "features/war_mode.h"
#include "features/war_status.h"
#include "game/app.h"
#include "game/fleet.h"
#include "game/ui.h"
#include "game/viewers.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/input.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace
{
struct WarCardShield {
  int64_t from  = 0;
  int64_t until = 0;
};

// The overlay: one at a time, as the game shows one card at a time.
auto&       war_card_root   = *new il2cpp::GcHandle;
auto&       war_card_top    = *new il2cpp::GcHandle;
auto&       war_card_bottom = *new il2cpp::GcHandle;
auto&       war_card_back   = *new il2cpp::GcHandle;
auto&       war_card_parent = *new il2cpp::GcHandle;
auto&       war_card_shown  = *new std::string;
auto&       war_card_logged = *new std::set<std::string>;
std::chrono::steady_clock::time_point war_card_ticked{};

constexpr unity::Color kWarCardOn{0.06f, 0.16f, 0.29f, 1};
constexpr unity::Color kWarCardOff{0.36f, 0.07f, 0.05f, 0.95f};
constexpr unity::Color kWarCardUnknown{0.09f, 0.16f, 0.23f, 1};
constexpr unity::Color kWarCardBlue{0.56f, 0.76f, 1, 1};
constexpr unity::Color kWarCardRed{1, 0.45f, 0.41f, 1};
constexpr unity::Color kWarCardLight{0.79f, 0.83f, 0.87f, 1};
constexpr unity::Color kWarCardSmall{0.72f, 0.78f, 0.84f, 1};

int64_t WarCardNow()
{
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string WarCardClock(int64_t at)
{
  const std::time_t time = static_cast<std::time_t>(at);
  std::tm           local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  char buffer[16];
  std::strftime(buffer, sizeof buffer, "%H:%M", &local);
  return buffer;
}

// "18:27" today, "06.12. 20:05" on another day.
std::string WarCardWhen(int64_t at)
{
  const auto day = [](int64_t seconds) {
    const std::time_t time = static_cast<std::time_t>(seconds);
    std::tm           local{};
#if _WIN32
    localtime_s(&local, &time);
#else
    localtime_r(&time, &local);
#endif
    return local;
  };
  const auto then  = day(at);
  const auto today = day(WarCardNow());
  if (then.tm_year == today.tm_year && then.tm_yday == today.tm_yday)
    return WarCardClock(at);
  char buffer[16];
  std::strftime(buffer, sizeof buffer, "%d.%m. ", &then);
  return buffer + WarCardClock(at);
}

// A property's getter on `object`'s own class or a base; null when it has none.
const MethodInfo* WarCardGetter(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (const auto* property = il2cpp_class_get_property_from_name(klass, name))
      if (const auto* getter = il2cpp_property_get_get_method(const_cast<PropertyInfo*>(property)))
        return getter;
  return nullptr;
}

// A property that holds an object; null when there is no such property or it holds a value.
il2cpp::Object* WarCardObject(il2cpp::Object* object, const char* name)
{
  const auto* getter = WarCardGetter(object, name);
  auto*       klass  = getter ? il2cpp_class_from_type(getter->return_type) : nullptr;
  if (!klass || il2cpp_class_is_valuetype(klass))
    return nullptr;
  return static_cast<il2cpp::Object*>(il2cpp::detail::InvokeBoxed(getter, object, nullptr));
}

// Unix seconds from a time property: a protobuf Timestamp, a DateTime, or a number of seconds, milliseconds or ticks.
// `kind` gets the property's type, for the log; 0 when there is none.
int64_t WarCardTime(il2cpp::Object* object, const char* name, std::string& kind)
{
  const auto* getter = WarCardGetter(object, name);
  auto*       klass  = getter ? il2cpp_class_from_type(getter->return_type) : nullptr;
  kind               = klass ? il2cpp::ClassName(klass) : std::string("none");
  if (!klass)
    return 0;
  auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
  if (!result)
    return 0;
  if (!il2cpp_class_is_valuetype(klass))
    return kind == "Google.Protobuf.WellKnownTypes.Timestamp"
               ? static_cast<il2cpp::Object*>(result)->Get<"Seconds", int64_t>()
               : 0;
  const auto type = getter->return_type->type;
  if (type != IL2CPP_TYPE_I8 && type != IL2CPP_TYPE_U8 && kind != "System.DateTime")
    return 0;
  int64_t value = 0;
  std::memcpy(&value, il2cpp_object_unbox(result), sizeof(value));
  // A DateTime keeps its kind in the top two bits; its ticks count from the year 1.
  if (kind == "System.DateTime" || value > 100'000'000'000'000'000)
    return ((value & 0x3FFF'FFFF'FFFF'FFFF) - 621'355'968'000'000'000) / 10'000'000;
  return value > 100'000'000'000 ? value / 1000 : value;
}

// The seconds a StarbaseShieldData has left by its GetRemainingTimespan(); 0 when it has no such method or none left.
int64_t WarCardRemaining(il2cpp::Object* shield)
{
  for (auto* klass = shield ? shield->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto* method = il2cpp_class_get_method_from_name(klass, "GetRemainingTimespan", 0);
    if (!method)
      continue;
    auto* type = il2cpp_class_from_type(method->return_type);
    if (!type || il2cpp::ClassName(type) != "System.TimeSpan")
      return 0;
    auto* result = il2cpp::detail::InvokeBoxed(method, shield, nullptr);
    if (!result)
      return 0;
    int64_t ticks = 0;
    std::memcpy(&ticks, il2cpp_object_unbox(result), sizeof(ticks));
    return ticks > 0 ? ticks / 10'000'000 : 0;
  }
  return 0;
}

// The peace shield in the card's own data (StarbaseData.ShieldData); none when it has none. `what` describes it for
// the log.
std::optional<WarCardShield> WarCardGameShield(il2cpp::Object* starbase, std::string& what)
{
  auto* shield = WarCardObject(starbase, "ShieldData");
  if (!shield) {
    what = "no shield data";
    return std::nullopt;
  }
  std::string   start_kind, end_kind;
  WarCardShield found;
  found.from = WarCardTime(shield, "ShieldStart", start_kind);
  if (start_kind == "none")
    found.from = WarCardTime(shield, "TriggeredOn", start_kind);
  found.until = WarCardTime(shield, "ExpiryTime", end_kind);
  // A StarbaseShieldData has no times, only the time left.
  const auto left = found.until > 0 ? 0 : WarCardRemaining(shield);
  if (left > 0)
    found.until = WarCardNow() + left;
  what = "shield data " + il2cpp::ClassName(shield->klass) + ", start " + start_kind + " "
         + std::to_string(found.from) + ", end " + end_kind + " " + std::to_string(found.until) + ", time left "
         + std::to_string(left) + " s";
  return found.until > 0 ? std::optional(found) : std::nullopt;
}

// The station owner's user id: StarbaseData.UserData, else the target's user.
std::string WarCardUser(il2cpp::Object* starbase, BattleTargetData* target)
{
  for (auto* profile : {WarCardObject(starbase, "UserData"), WarCardObject(target, "TargetUser")}) {
    const auto* getter = WarCardGetter(profile, "UserId");
    if (getter && getter->return_type->type == IL2CPP_TYPE_STRING)
      if (auto* id = il2cpp::detail::InvokeBoxed(getter, profile, nullptr))
        return il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(id));
  }
  return {};
}

unity::Transform* WarCardTransform(il2cpp::Object* object)
{
  if (auto* game_object = object ? object->As<unity::GameObject>() : nullptr)
    return game_object->transform();
  if (auto* component = object ? object->As<unity::Component>() : nullptr)
    return component->transform();
  return nullptr;
}

bool WarCardActive(il2cpp::Object* object)
{
  if (auto* game_object = object ? object->As<unity::GameObject>() : nullptr)
    return game_object->activeInHierarchy();
  auto* component = object ? object->As<unity::Component>() : nullptr;
  auto* owner     = component ? component->gameObject() : nullptr;
  return owner && owner->activeInHierarchy();
}

void WarCardDestroy()
{
  if (auto* object = war_card_root.Get<unity::GameObject>(); unity::Alive(object))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);
  war_card_root   = il2cpp::GcHandle();
  war_card_top    = il2cpp::GcHandle();
  war_card_bottom = il2cpp::GcHandle();
  war_card_back   = il2cpp::GcHandle();
  war_card_parent = il2cpp::GcHandle();
  war_card_shown.clear();
}

void WarCardHide()
{
  if (auto* object = war_card_root.Get<unity::GameObject>(); unity::Alive(object) && object->activeSelf())
    object->SetActive(false);
  war_card_shown.clear();
}

unity::TMP_Text* WarCardLabel(unity::Transform* parent, il2cpp::Object* font, float top, float height, float size)
{
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject("NgoWarCardText", parent, handle);
  auto*            text = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!text)
    return nullptr;
  rect->Place({0, 1}, {1, 1}, {0, 1}, {-14, height}, {12, -top});
  text->SetFont(font);
  text->SetFontSize(size);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  rect->gameObject()->SetActive(true);
  return text;
}

// The overlay on `parent`: filling it when `fill`, else as a strip on its top edge. Null when Unity is not up for it.
unity::GameObject* WarCardBuild(unity::Transform* parent, il2cpp::Object* font, bool fill)
{
  WarCardDestroy();
  il2cpp::GcHandle root;
  auto*            rect = unity::CreateUiObject("NgoWarCard", parent, root);
  if (!rect)
    return nullptr;
  if (fill)
    rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  else
    rect->Place({0, 1}, {1, 1}, {0.5f, 0}, {0, 38}, {0, 4});
  auto* image = rect->gameObject()->AddComponent<unity::Image>();
  if (image)
    image->SetRaycastTarget(false);
  auto* top    = WarCardLabel(rect, font, fill ? 8 : 2, 20, 16);
  auto* bottom = WarCardLabel(rect, font, fill ? 30 : 21, 16, 12);
  war_card_root   = std::move(root);
  war_card_parent = il2cpp::GcHandle::Weak(parent);
  war_card_back   = image ? il2cpp::GcHandle::Strong(image) : il2cpp::GcHandle();
  war_card_top    = top ? il2cpp::GcHandle::Strong(top) : il2cpp::GcHandle();
  war_card_bottom = bottom ? il2cpp::GcHandle::Strong(bottom) : il2cpp::GcHandle();
  return war_card_root.Get<unity::GameObject>();
}

// What the card of `user` should say, and where.
struct WarCardText {
  bool         shown = false;
  bool         fill  = true;
  std::string  top;
  std::string  bottom;
  unity::Color back{};
  unity::Color color{};
};

WarCardText WarCardDecide(bool shielded, const std::optional<WarCardShield>& game, const raid_list::Entry* scan)
{
  const auto now   = WarCardNow();
  int64_t    until = game && game->until > 0 ? game->until : 0;
  if (until == 0 && scan)
    until = scan->shield_until;
  WarCardText text;
  if (shielded) {
    text.shown = true;
    if (until > now) {
      text.top    = "<b>SCHILD BIS " + WarCardClock(until) + "</b>";
      text.bottom = "noch " + raid_list::Span(until - now);
      text.back   = kWarCardOn;
      text.color  = kWarCardBlue;
    } else {
      text.top    = "<b>SCHILDZEIT</b>";
      text.bottom = "erst scannen";
      text.back   = kWarCardUnknown;
      text.color  = kWarCardLight;
    }
    return text;
  }
  // No shield: since when, when that is known.
  text.shown  = true;
  text.fill   = false;
  text.top    = until > 0 ? "<b>SCHILD AUS</b> seit " + WarCardWhen(until) : std::string("<b>SCHILD AUS</b>");
  text.bottom = until > 0 ? "seit " + raid_list::Span(now - until) : std::string("seit wann: unbekannt");
  text.back   = kWarCardOff;
  text.color  = kWarCardRed;
  return text;
}

// --- Aktueller Stand ---

// The window beside the card, one at a time; built anew when it opens or folds.
auto&               war_status_root   = *new il2cpp::GcHandle;
auto&               war_status_title  = *new il2cpp::GcHandle;
auto&               war_status_body   = *new il2cpp::GcHandle;
auto&               war_status_toggle = *new il2cpp::GcHandle;
auto&               war_status_parent = *new il2cpp::GcHandle;
auto&               war_status_shown  = *new std::string;
std::optional<bool> war_status_open;
bool                war_status_mouse_down = false;

constexpr float kWarStatusWidth    = 310;
constexpr float kWarStatusHeight   = 172;
constexpr float kWarStatusTabWidth = 200;
constexpr float kWarStatusTab      = 34;
constexpr float kWarStatusGap      = 12;

bool WarStatusOpen()
{
  if (!war_status_open)
    war_status_open = Config::Get().ui.war_status_shown;
  return *war_status_open;
}

void WarStatusDestroy()
{
  if (auto* object = war_status_root.Get<unity::GameObject>(); unity::Alive(object))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);
  war_status_root   = il2cpp::GcHandle();
  war_status_title  = il2cpp::GcHandle();
  war_status_body   = il2cpp::GcHandle();
  war_status_toggle = il2cpp::GcHandle();
  war_status_parent = il2cpp::GcHandle();
  war_status_shown.clear();
}

void WarStatusHide()
{
  if (auto* object = war_status_root.Get<unity::GameObject>(); unity::Alive(object) && object->activeSelf())
    object->SetActive(false);
  war_status_shown.clear();
}

unity::TMP_Text* WarStatusText(unity::Transform* parent, il2cpp::Object* font, float size,
                               unity::TMP_Text::Alignment alignment, unity::RectTransform*& rect_out)
{
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject("NgoWarStatusText", parent, handle);
  auto*            text = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!text)
    return nullptr;
  text->SetFont(font);
  text->SetFontSize(size);
  text->SetAlignment(alignment);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  rect->gameObject()->SetActive(true);
  rect_out = rect;
  return text;
}

// The window on the card's right, open or folded into a tab. Null when Unity is not up for it.
unity::GameObject* WarStatusBuild(unity::Transform* card, il2cpp::Object* font, bool open)
{
  WarStatusDestroy();
  il2cpp::GcHandle root;
  auto*            rect = unity::CreateUiObject("NgoWarStatus", card, root);
  if (!rect)
    return nullptr;
  const float width  = open ? kWarStatusWidth : kWarStatusTabWidth;
  const float height = open ? kWarStatusHeight : kWarStatusTab;
  rect->Place({1, 0.5f}, {1, 0.5f}, {0, 0.5f}, {width, height}, {kWarStatusGap, 0});
  // The red edge, taking the clicks on the window so they do not reach the map behind it.
  if (auto* edge = rect->gameObject()->AddComponent<unity::Image>()) {
    edge->SetColor({1, 0.23f, 0.19f, 0.95f});
    edge->SetRaycastTarget(true);
  }
  il2cpp::GcHandle fill_handle;
  if (auto* fill_rect = unity::CreateUiObject("NgoWarStatusFill", rect, fill_handle)) {
    fill_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-4, -4}, {0, 0});
    if (auto* fill = fill_rect->gameObject()->AddComponent<unity::Image>()) {
      fill->SetColor({0.10f, 0.06f, 0.07f, 0.97f});
      fill->SetRaycastTarget(false);
    }
    fill_rect->gameObject()->SetActive(true);
  }
  unity::RectTransform* title_rect = nullptr;
  auto* title = WarStatusText(rect, font, 15, unity::TMP_Text::Alignment::Left, title_rect);
  if (!title)
    return nullptr;
  title->SetColor({1, 0.23f, 0.19f, 1});
  if (open) {
    title_rect->Place({0, 1}, {1, 1}, {0, 1}, {-56, 26}, {12, -6});
    unity::RectTransform* toggle_rect = nullptr;
    auto* toggle = WarStatusText(rect, font, 22, unity::TMP_Text::Alignment::Center, toggle_rect);
    unity::RectTransform* body_rect = nullptr;
    auto* body = WarStatusText(rect, font, 14, unity::TMP_Text::Alignment::TopLeft, body_rect);
    if (!toggle || !body)
      return nullptr;
    toggle_rect->Place({1, 1}, {1, 1}, {1, 1}, {34, 30}, {-6, -2});
    toggle->SetColor({1, 0.86f, 0.84f, 1});
    toggle->SetText("–");
    body_rect->Place({0, 0}, {1, 1}, {0, 1}, {-24, -40}, {12, -34});
    body->SetColor({1, 0.88f, 0.86f, 1});
    war_status_toggle = il2cpp::GcHandle::Strong(toggle_rect);
    war_status_body   = il2cpp::GcHandle::Strong(body);
  } else {
    // Folded, the whole tab opens it.
    title_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-20, 0}, {0, 0});
    war_status_toggle = il2cpp::GcHandle::Strong(rect);
  }
  war_status_root   = std::move(root);
  war_status_title  = il2cpp::GcHandle::Strong(title);
  war_status_parent = il2cpp::GcHandle::Weak(card);
  return war_status_root.Get<unity::GameObject>();
}

// The player's alliance tag is one of the enemies'.
bool WarStatusEnemy(const std::string& user, const raid_list::Entry* scan)
{
  auto tag = WarUserAlliance(user).value_or(std::string());
  if (tag.empty() && scan)
    tag = scan->tag;
  if (tag.empty())
    return false;
  const auto enemies = war_mode::ParseList(Config::Get().ui.war_alliances, true);
  return std::ranges::any_of(enemies, [&](const std::string& name) { return war_mode::SameEntry(name, tag); });
}

// Each tick while a station's card shows: the window for its owner, or none.
void WarStatusUpdate(PreScanTargetWidget* card, const std::string& user, const raid_list::Entry* scan)
{
  const auto status = user.empty() || !WarStatusEnemy(user, scan)
                          ? std::nullopt
                          : war_status::Of(WarBalance(), scan, user, WarCardNow());
  auto*      parent = status ? WarCardTransform(card) : nullptr;
  if (!parent) {
    WarStatusHide();
    return;
  }
  auto name = scan && !scan->name.empty() ? scan->name : WarUserName(user);
  const bool open = WarStatusOpen();
  const auto key  = std::to_string(reinterpret_cast<uintptr_t>(parent)) + (open ? "1" : "0") + name
                   + status->fights + status->loot + status->station;
  if (key == war_status_shown)
    return;
  auto* root = war_status_root.Get<unity::GameObject>();
  if (!unity::Alive(root) || war_status_parent.Get<unity::Transform>() != parent
      || war_status_shown.empty() || (war_status_body.Get() != nullptr) != open) {
    auto* owner  = card->As<unity::Component>() ? card->As<unity::Component>()->gameObject() : nullptr;
    auto* sample = owner ? owner->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
    auto* font   = sample ? sample->font() : nullptr;
    root         = font ? WarStatusBuild(parent, font, open) : nullptr;
    if (!root)
      return;
  }
  if (auto* title = war_status_title.Get<unity::TMP_Text>())
    title->SetText(open ? "<b>AKTUELLER STAND</b>" + (name.empty() ? std::string() : " · " + name)
                        : std::string("<b>AKTUELLER STAND</b>  ▸"));
  if (auto* body = war_status_body.Get<unity::TMP_Text>())
    body->SetText("<color=#B39A98>Kämpfe</color>\n" + status->fights + "\n<color=#B39A98>Beute</color>\n" + status->loot
                  + "\n<color=#B39A98>Station</color>\n" + status->station);
  root->SetActive(true);
  war_status_shown = key;
}

// Every frame, as a click is shorter than the tick: the "–" folds the window, the tab opens it, and it is kept.
void WarStatusClick()
{
  auto*      root  = war_status_root.Get<unity::GameObject>();
  const bool shown = unity::Alive(root) && root->activeInHierarchy();
  const bool down  = shown && unity::Input::GetMouseButton(0);
  const bool click = down && !war_status_mouse_down;
  war_status_mouse_down = down;
  auto* toggle = click ? war_status_toggle.Get<unity::RectTransform>() : nullptr;
  if (!unity::Alive(toggle) || !MouseOver(toggle))
    return;
  const bool open  = !WarStatusOpen();
  war_status_open  = open;
  war_status_shown.clear();
  spdlog::info("[WarCard] the status window {}", open ? "opens" : "folds");
  SettingsWriteNgo("war_status_shown", open ? "true" : "false",
                   open ? "Aktueller Stand aufgeklappt" : "Aktueller Stand zugeklappt");
}

PreScanTargetWidget* WarCardShownCard()
{
  for (auto* card : unity::Instances<PreScanTargetWidget>()) {
    auto* visibility = card ? card->visibilityController() : nullptr;
    if (visibility && visibility->IsShown())
      return card;
  }
  return nullptr;
}

void WarCardFrame()
{
  if (!Config::Get().ui.war_mode || !Hub::IsInSystemOrGalaxyOrStarbase()) {
    if (war_card_root.Get())
      WarCardDestroy();
    if (war_status_root.Get())
      WarStatusDestroy();
    return;
  }
  WarStatusClick();
  const auto tick = std::chrono::steady_clock::now();
  if (tick - war_card_ticked < std::chrono::milliseconds(250))
    return;
  war_card_ticked = tick;

  auto* card     = WarCardShownCard();
  auto* target   = card ? card->Field<"_battleTargetData", BattleTargetData*>() : nullptr;
  auto* starbase = target ? target->Field<"TargetStarbaseData", il2cpp::Object*>() : nullptr;
  if (!starbase || target->Get<"IsOwnStation", bool>()) {
    WarCardHide();
    WarStatusHide();
    return;
  }
  const auto  user = WarCardUser(starbase, target);
  std::string what;
  const auto  game = WarCardGameShield(starbase, what);
  const auto* scan = user.empty() ? nullptr : RaidList().Find(user);
  WarStatusUpdate(card, user, scan);
  if (war_card_logged.insert(user).second)
    spdlog::info("[WarCard] card of {}: its own data has {}; the raid list has {}",
                 scan && !scan->name.empty() ? scan->name
                 : user.empty()              ? std::string("an unknown user")
                                             : "user " + user,
                 what,
                 scan ? "a scan with the shield " + std::to_string(scan->shield_from) + " to "
                            + std::to_string(scan->shield_until)
                      : std::string("no scan"));

  auto* buttons = card->scanEngageButtonsWidget();
  auto* display = buttons ? buttons->Field<"_shieldedDisplay", il2cpp::Object*>() : nullptr;
  const bool shielded = WarCardActive(display);
  const auto text     = WarCardDecide(shielded, game, scan);
  auto*      parent   = shielded ? WarCardTransform(display) : WarCardTransform(buttons);
  if (!text.shown || !parent) {
    WarCardHide();
    return;
  }
  const auto key = std::to_string(reinterpret_cast<uintptr_t>(parent)) + text.top + text.bottom;
  if (key == war_card_shown)
    return;
  auto* root = war_card_root.Get<unity::GameObject>();
  if (!unity::Alive(root) || war_card_parent.Get<unity::Transform>() != parent) {
    auto* source = buttons->As<unity::Component>();
    auto* owner  = source ? source->gameObject() : nullptr;
    auto* sample = owner ? owner->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
    auto* font   = sample ? sample->font() : nullptr;
    root         = font ? WarCardBuild(parent, font, text.fill) : nullptr;
    if (!root)
      return;
  }
  if (auto* back = war_card_back.Get<unity::Image>())
    back->SetColor(text.back);
  if (auto* top = war_card_top.Get<unity::TMP_Text>()) {
    top->SetColor(text.color);
    top->SetText(text.top);
  }
  if (auto* bottom = war_card_bottom.Get<unity::TMP_Text>()) {
    bottom->SetColor(kWarCardSmall);
    bottom->SetText(text.bottom);
  }
  root->SetActive(true);
  war_card_shown = key;
}

void ResetWarCard()
{
  war_status_root   = il2cpp::GcHandle();
  war_status_title  = il2cpp::GcHandle();
  war_status_body   = il2cpp::GcHandle();
  war_status_toggle = il2cpp::GcHandle();
  war_status_parent = il2cpp::GcHandle();
  war_status_shown.clear();
  war_card_root   = il2cpp::GcHandle();
  war_card_top    = il2cpp::GcHandle();
  war_card_bottom = il2cpp::GcHandle();
  war_card_back   = il2cpp::GcHandle();
  war_card_parent = il2cpp::GcHandle();
  war_card_shown.clear();
}
} // namespace

const Feature kWarCard{"WarCard", nullptr, nullptr, WarCardFrame, ResetWarCard};
