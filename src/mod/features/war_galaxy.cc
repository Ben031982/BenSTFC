// The NGO War Edition's galaxy badges, while the war mode is on: on the galaxy map, a system where scans saw stations
// of the enemy alliances (war_systems.h) gets a red pennant with crossed swords beside its name, visible at every
// zoom, and under the name how many stations of which alliance ("3 MAD · 1 SONS"), shown with the name. A system whose
// newest sighting is older than 24 hours is faded and says how old. The systems are the game's own star widgets
// (NavigationOverlay_Canvas/GalaxyView/StarWidgetV2(Clone)), matched by the name their NameAndResources/SystemLabel
// shows. Each badge logs when it goes and why, and how its widget looks as the zoom changes, to find where a
// pennant must hang to stay at every zoom. Reads only; nothing is sent to the server.

#include "config.h"
#include "features/features.h"
#include "features/raid_list.h"
#include "features/war_mode.h"
#include "features/war_systems.h"
#include "game/app.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <format>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr unity::Color kWarGalaxyRed{0.86f, 0.1f, 0.1f, 1};
constexpr unity::Color kWarGalaxyText{1, 0.36f, 0.32f, 1};
constexpr unity::Color kWarGalaxyBack{0.04f, 0.04f, 0.07f, 0.85f};
constexpr unity::Color kWarGalaxyWhite{1, 1, 1, 1};
constexpr float        kWarGalaxyFaded   = 0.45f;
constexpr float        kWarGalaxyPennant = 38;
constexpr int          kWarGalaxyLogLines = 80;

// What a system's badge shows, by its name in lower case.
struct WarGalaxyLook {
  std::string text;
  bool        fresh = true;
};

// A badge on one star widget.
struct WarGalaxyBadge {
  il2cpp::GcHandle widget;
  il2cpp::GcHandle label;
  il2cpp::GcHandle pennant;
  il2cpp::GcHandle count;
  il2cpp::GcHandle text;
  std::string      system;
  std::string      shown;
  std::string      state;
  std::string      why;
  bool             seen = false;
};

auto&    war_galaxy_badges = *new std::vector<WarGalaxyBadge>;
auto&    war_galaxy_looks  = *new std::map<std::string, WarGalaxyLook>;
auto&    war_galaxy_logged = *new std::set<std::string>;
int      war_galaxy_lines   = 0;
int32_t  war_galaxy_widgets = -1;
uint64_t war_galaxy_version = 0;
int64_t  war_galaxy_looked  = 0;
std::chrono::steady_clock::time_point war_galaxy_scanned{};
std::chrono::steady_clock::time_point war_galaxy_ticked{};

std::string WarGalaxyKey(std::string_view name)
{
  std::string key(name);
  std::ranges::transform(key, key.begin(), war_systems::SystemLower);
  return key;
}

// A diagnostic line, at most kWarGalaxyLogLines per session.
template <typename... A> void WarGalaxyLog(std::format_string<A...> format, A&&... args)
{
  if (war_galaxy_lines >= kWarGalaxyLogLines)
    return;
  if (++war_galaxy_lines == kWarGalaxyLogLines)
    spdlog::info("[WarGalaxy] the last diagnostic line of this session:");
  spdlog::info("[WarGalaxy] {}", std::format(format, std::forward<A>(args)...));
}

void WarGalaxyDestroy(WarGalaxyBadge& badge)
{
  for (auto* handle : {&badge.pennant, &badge.count})
    if (auto* object = handle->Get<unity::Component>(); unity::Alive(object))
      if (auto* owner = object->gameObject(); unity::Alive(owner))
        unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(owner);
}

void WarGalaxyClear()
{
  for (auto& badge : war_galaxy_badges)
    WarGalaxyDestroy(badge);
  war_galaxy_badges.clear();
}

// The badges' texts from the stations per system, again when the list changed or a minute went by (for the ages).
void WarGalaxyLooks()
{
  const auto now = static_cast<int64_t>(std::time(nullptr));
  if (war_galaxy_version == WarSystemsVersion() && now - war_galaxy_looked < 60)
    return;
  war_galaxy_version = WarSystemsVersion();
  war_galaxy_looked  = now;
  war_galaxy_looks.clear();
  const auto enemies = war_mode::ParseList(Config::Get().ui.war_alliances, true);
  const auto enemy   = [&](const std::string& tag) {
    return std::ranges::any_of(enemies, [&](const std::string& name) { return war_mode::SameEntry(name, tag); });
  };
  for (const auto& [system, badge] : war_systems::Badges(WarSystems(), enemy))
    war_galaxy_looks[WarGalaxyKey(system)] = {war_systems::BadgeText(badge, now), badge.Fresh(now)};
}

unity::RectTransform* WarGalaxyBox(const char* name, unity::Transform* parent, unity::Color color)
{
  il2cpp::GcHandle handle;
  auto*            rect  = unity::CreateUiObject(name, parent, handle);
  auto*            image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return nullptr;
  image->SetRaycastTarget(false);
  image->SetColor(color);
  rect->gameObject()->SetActive(true);
  return rect;
}

// The pennant: a red square with two white bars crossed like swords, on the widget so it shows at every zoom.
unity::Image* WarGalaxyPennant(unity::Transform* widget)
{
  auto* rect = WarGalaxyBox("NgoWarPennant", widget, kWarGalaxyRed);
  if (!rect)
    return nullptr;
  rect->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {1, 0.5f}, {kWarGalaxyPennant, kWarGalaxyPennant}, {0, 0});
  for (const float angle : {45.0f, -45.0f}) {
    if (auto* bar = WarGalaxyBox("NgoWarSword", rect, kWarGalaxyWhite)) {
      const unity::Vector2 size{kWarGalaxyPennant * 0.14f, kWarGalaxyPennant * 1.1f};
      bar->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, size, {0, 0});
      bar->SetLocalEulerAngles({0, 0, angle});
    }
  }
  return rect->gameObject()->GetComponent<unity::Image>();
}

// The count under the system's name, on a dark box on its label so it moves and shows with it.
unity::TMP_Text* WarGalaxyText(unity::TMP_Text* label, unity::Image*& box)
{
  auto* back = WarGalaxyBox("NgoWarCount", label->transform(), kWarGalaxyBack);
  if (!back)
    return nullptr;
  back->Place({0.5f, 0}, {0.5f, 0}, {0.5f, 1}, {80, 24}, {0, -2});
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject("NgoWarCountText", back, handle);
  auto*            text = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!text)
    return nullptr;
  rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  text->SetFont(label->font());
  text->SetFontSize(std::max(label->fontSize() * 1.1f, 14.0f));
  text->SetAlignment(unity::TMP_Text::Alignment::Center);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  rect->gameObject()->SetActive(true);
  box = back->gameObject()->GetComponent<unity::Image>();
  return box ? text : nullptr;
}

// Beside the name: the pennant's right edge 4 units left of the label's text, at its middle. The position counts
// from the widget's centre, where the pennant is anchored.
void WarGalaxyPlace(unity::Image* pennant, unity::TMP_Text* label, unity::Transform* widget)
{
  auto* rect  = pennant->transform()->As<unity::RectTransform>();
  auto* box   = label->transform()->As<unity::RectTransform>();
  auto* whole = widget->As<unity::RectTransform>();
  if (!rect || !box || !whole)
    return;
  const auto     bounds = label->textBounds();
  unity::Vector3 left{};
  if (bounds.extents.x > 0) {
    left = widget->InverseTransformPoint(
        label->transform()->TransformPoint({bounds.center.x - bounds.extents.x, bounds.center.y, 0}));
  } else {
    const auto area = box->RectIn(widget);
    left            = {area.x, area.y + area.height / 2, 0};
  }
  const auto area = whole->rect();
  rect->SetAnchoredPosition({left.x - 4 - (area.x + area.width / 2), left.y - (area.y + area.height / 2)});
}

WarGalaxyBadge* WarGalaxyFind(unity::Transform* widget)
{
  for (auto& badge : war_galaxy_badges)
    if (badge.widget.Get<unity::Transform>() == widget)
      return &badge;
  return nullptr;
}

// The look of one widget's badge, building it the first time.
void WarGalaxyShow(unity::Transform* widget, unity::TMP_Text* label, const std::string& name, const WarGalaxyLook& look)
{
  auto* badge = WarGalaxyFind(widget);
  if (!badge) {
    unity::Image* box     = nullptr;
    auto*         pennant = WarGalaxyPennant(widget);
    auto*         text    = WarGalaxyText(label, box);
    if (!pennant || !text)
      return;
    WarGalaxyBadge made;
    made.widget  = il2cpp::GcHandle::Weak(widget);
    made.label   = il2cpp::GcHandle::Weak(label);
    made.pennant = il2cpp::GcHandle::Strong(pennant);
    made.count   = il2cpp::GcHandle::Strong(box);
    made.text    = il2cpp::GcHandle::Strong(text);
    made.system  = name;
    war_galaxy_badges.push_back(std::move(made));
    badge = &war_galaxy_badges.back();
    if (war_galaxy_logged.insert(name).second) {
      auto*      rect  = widget->As<unity::RectTransform>();
      const auto area  = label->transform()->As<unity::RectTransform>()->RectIn(widget);
      const auto whole = rect ? rect->rect() : unity::Rect{};
      spdlog::info("[WarGalaxy] badge on {}: {}; widget box {:.0f},{:.0f} {:.0f}x{:.0f}, name box {:.0f},{:.0f} "
                   "{:.0f}x{:.0f}",
                   name, look.text, whole.x, whole.y, whole.width, whole.height, area.x, area.y, area.width,
                   area.height);
    }
  }
  badge->seen   = true;
  auto* pennant = badge->pennant.Get<unity::Image>();
  auto* box     = badge->count.Get<unity::Image>();
  auto* text    = badge->text.Get<unity::TMP_Text>();
  if (!unity::Alive(pennant) || !unity::Alive(box) || !unity::Alive(text))
    return;
  WarGalaxyPlace(pennant, label, widget);
  const auto key = look.text + (look.fresh ? "" : "~");
  if (badge->shown == key)
    return;
  badge->shown     = key;
  const auto alpha = look.fresh ? 1.0f : kWarGalaxyFaded;
  pennant->SetColor({kWarGalaxyRed.r, kWarGalaxyRed.g, kWarGalaxyRed.b, alpha});
  text->SetColor({kWarGalaxyText.r, kWarGalaxyText.g, kWarGalaxyText.b, alpha});
  text->SetText("<b>" + look.text + "</b>");
  box->SetColor({kWarGalaxyBack.r, kWarGalaxyBack.g, kWarGalaxyBack.b, kWarGalaxyBack.a * alpha});
  if (auto* rect = box->transform()->As<unity::RectTransform>())
    rect->SetSizeDelta({text->preferredWidth() + 14, text->fontSize() * 1.45f});
}

// Every star widget on the galaxy map, matched to the badges by its name.
void WarGalaxyScan()
{
  auto* galaxy = unity::GameObject::Find("NavigationOverlay_Canvas/GalaxyView");
  auto* root   = galaxy ? galaxy->transform() : nullptr;
  if (!root) {
    WarGalaxyClear();
    return;
  }
  for (auto& badge : war_galaxy_badges) {
    badge.seen = false;
    badge.why  = "its widget is no longer on the galaxy map";
  }
  int32_t widgets = 0;
  for (auto* widget : root->Children()) {
    auto* object = widget ? widget->gameObject() : nullptr;
    if (!object || !object->NameIs("StarWidgetV2(Clone)"))
      continue;
    auto* badge = WarGalaxyFind(widget);
    if (!object->activeSelf()) {
      if (badge)
        badge->why = "the game switched its widget off";
      continue;
    }
    ++widgets;
    auto* label_at = widget->Find("NameAndResources/SystemLabel");
    auto* owner    = label_at ? label_at->gameObject() : nullptr;
    auto* label    = owner ? owner->GetComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label) {
      if (badge)
        badge->why = "its widget has no name label";
      continue;
    }
    const auto name  = raid_list::SystemName(label->text());
    const auto found = name.empty() ? war_galaxy_looks.end() : war_galaxy_looks.find(WarGalaxyKey(name));
    if (found != war_galaxy_looks.end())
      WarGalaxyShow(widget, label, name, found->second);
    else if (badge)
      badge->why = "its widget now shows '" + name + "'";
  }
  // How many star widgets the game shows, when that changes much: the zoom's effect on them.
  if (war_galaxy_widgets < 0 || std::abs(widgets - war_galaxy_widgets) * 4 > std::max(war_galaxy_widgets, 4)) {
    WarGalaxyLog("{} star widgets on (were {})", widgets, war_galaxy_widgets);
    war_galaxy_widgets = widgets;
  }
  // A widget the game gave to another system, or released, loses its badge.
  std::erase_if(war_galaxy_badges, [](WarGalaxyBadge& badge) {
    if (badge.seen && unity::Alive(badge.widget.Get<unity::Transform>()))
      return false;
    WarGalaxyLog("badge on {} removed: {}", badge.system, badge.why);
    WarGalaxyDestroy(badge);
    return true;
  });
}

// The counts show only where the game shows the system's name; the pennants always.
void WarGalaxyFollow()
{
  for (auto& badge : war_galaxy_badges) {
    auto* label = badge.label.Get<unity::TMP_Text>();
    auto* box   = badge.count.Get<unity::Image>();
    auto* owner = unity::Alive(box) ? box->gameObject() : nullptr;
    if (!owner)
      continue;
    const bool shown = unity::Alive(label) && label->enabled();
    if (owner->activeSelf() != shown)
      owner->SetActive(shown);
    // How the widget looks, when that changes.
    auto*       widget  = badge.widget.Get<unity::Transform>();
    auto*       pennant = badge.pennant.Get<unity::Image>();
    auto*       object  = unity::Alive(widget) ? widget->gameObject() : nullptr;
    auto*       flag    = unity::Alive(pennant) ? pennant->gameObject() : nullptr;
    const auto  scale   = object ? widget->localScale() : unity::Vector3{};
    const auto  state   = std::format("widget {}, scale {:.2f}, name {}, pennant {}",
                                      object && object->activeInHierarchy() ? "shown" : "hidden", scale.x,
                                      shown ? "shown" : "hidden",
                                      flag && flag->activeInHierarchy() ? "shown" : "hidden");
    if (state != badge.state) {
      badge.state = state;
      WarGalaxyLog("badge on {}: {}", badge.system, state);
    }
  }
}

void WarGalaxyFrame()
{
  if (!Config::Get().ui.war_mode || Hub::CurrentSection() != SectionID::Navigation_Galaxy) {
    if (!war_galaxy_badges.empty())
      WarGalaxyClear();
    return;
  }
  const auto tick = std::chrono::steady_clock::now();
  if (tick - war_galaxy_ticked < std::chrono::milliseconds(200))
    return;
  war_galaxy_ticked = tick;
  if (tick - war_galaxy_scanned >= std::chrono::seconds(1)) {
    war_galaxy_scanned = tick;
    WarGalaxyLooks();
    if (war_galaxy_looks.empty()) {
      WarGalaxyClear();
      return;
    }
    WarGalaxyScan();
  }
  WarGalaxyFollow();
}

void ResetWarGalaxy()
{
  war_galaxy_badges.clear();
  war_galaxy_widgets = -1;
  war_galaxy_version = 0;
}
} // namespace

const Feature kWarGalaxy{"WarGalaxy", nullptr, nullptr, WarGalaxyFrame, ResetWarGalaxy};
