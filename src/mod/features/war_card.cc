// The NGO War Edition's shield time on the card of a player's station (the game's PreScanTargetWidget), while the war
// mode is on. Where the game only says "GESCHÜTZT", the card says until when and how long still; on a station without
// a shield, a strip above the buttons says since when it is off. The time comes from the card's own data (the
// station's peace shield, BattleTargetData.TargetStarbaseData.PeaceShield) or else from the raid list's scan; with
// neither, "erst scannen". Each card's first showing logs what its own data holds, to see whether the game knows the
// shield without a scan. Reads only; nothing is sent to the server.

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

int64_t WarCardSeconds(il2cpp::Object* timestamp)
{ return timestamp ? timestamp->Get<"Seconds", int64_t>() : 0; }

// The peace shield in the card's own data (a StarbaseInfo message); none when it has none.
std::optional<WarCardShield> WarCardGameShield(il2cpp::Object* starbase)
{
  auto* shield = starbase->Get<"PeaceShield", il2cpp::Object*>();
  if (!shield)
    return std::nullopt;
  return WarCardShield{WarCardSeconds(shield->Get<"TriggeredOn", il2cpp::Object*>()),
                       WarCardSeconds(shield->Get<"ExpiryTime", il2cpp::Object*>())};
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
  if (until > 0 && until <= now) {
    text.shown  = true;
    text.fill   = false;
    text.top    = "<b>SCHILD AUS</b> seit " + WarCardClock(until);
    text.bottom = "seit " + raid_list::Span(now - until);
    text.back   = kWarCardOff;
    text.color  = kWarCardRed;
  }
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
  const auto user = il2cpp::ToUtf8(starbase->Get<"UserId", Il2CppString*>());
  const auto game = WarCardGameShield(starbase);
  const auto* scan = RaidList().Find(user);
  if (!user.empty() && war_card_logged.insert(user).second)
    spdlog::info("[WarCard] card of {}: its own data has {}; the raid list has {}",
                 scan && !scan->name.empty() ? scan->name : "user " + user,
                 game ? "the shield " + std::to_string(game->from) + " to " + std::to_string(game->until)
                      : std::string("no shield"),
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
