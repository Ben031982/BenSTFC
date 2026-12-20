// The NGO War Edition's shield time on the card of a player's station (the game's PreScanTargetWidget), while the war
// mode is on. Where the game only says "GESCHÜTZT", the card says until when and how long still; on a station without
// a shield, a strip above the buttons says "SCHILD AUS", and since when when that is known. The time comes from the
// card's own data (the station's StarbaseData.ShieldData, of whatever class and time type it turns out to have) or
// else from the raid list's scan, found by the owner's user id (StarbaseData.UserData.UserId); with neither, "erst
// scannen". Each card's first showing logs what its own data holds, to see whether the game knows the shield without
// a scan. Reads only; nothing is sent to the server.

#include "config.h"
#include "features/features.h"
#include "features/raid_list.h"
#include "game/app.h"
#include "game/fleet.h"
#include "game/ui.h"
#include "game/viewers.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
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
    return;
  }
  const auto tick = std::chrono::steady_clock::now();
  if (tick - war_card_ticked < std::chrono::milliseconds(250))
    return;
  war_card_ticked = tick;

  auto* card     = WarCardShownCard();
  auto* target   = card ? card->Field<"_battleTargetData", BattleTargetData*>() : nullptr;
  auto* starbase = target ? target->Field<"TargetStarbaseData", il2cpp::Object*>() : nullptr;
  if (!starbase || target->Get<"IsOwnStation", bool>()) {
    WarCardHide();
    return;
  }
  const auto  user = WarCardUser(starbase, target);
  std::string what;
  const auto  game = WarCardGameShield(starbase, what);
  const auto* scan = user.empty() ? nullptr : RaidList().Find(user);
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
  war_card_root   = il2cpp::GcHandle();
  war_card_top    = il2cpp::GcHandle();
  war_card_bottom = il2cpp::GcHandle();
  war_card_back   = il2cpp::GcHandle();
  war_card_parent = il2cpp::GcHandle();
  war_card_shown.clear();
}
} // namespace

const Feature kWarCard{"WarCard", nullptr, nullptr, WarCardFrame, ResetWarCard};
