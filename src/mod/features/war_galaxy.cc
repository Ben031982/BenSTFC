// The NGO War Edition's galaxy badges, while the war mode is on: on the galaxy map, a system where scans saw stations
// of the enemy alliances (war_systems.h) gets a red pennant with crossed swords beside its name, visible at every
// zoom, and under the name how many stations of which alliance ("3 MAD · 1 SONS"), shown with the name. A system whose
// newest sighting is older than 24 hours is faded and says how old. The systems are the game's own star widgets
// (NavigationOverlay_Canvas/GalaxyView/StarWidgetV2(Clone)), matched by the name their NameAndResources/SystemLabel
// shows. Reads only; nothing is sent to the server.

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
#include <cstdint>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr unity::Color kWarGalaxyRed{0.86f, 0.1f, 0.1f, 1};
constexpr unity::Color kWarGalaxyText{1, 0.25f, 0.22f, 1};
constexpr unity::Color kWarGalaxyWhite{1, 1, 1, 1};
constexpr float        kWarGalaxyFaded   = 0.45f;
constexpr float        kWarGalaxyPennant = 20;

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
  il2cpp::GcHandle text;
  std::string      shown;
  bool             seen = false;
};

auto&    war_galaxy_badges = *new std::vector<WarGalaxyBadge>;
auto&    war_galaxy_looks  = *new std::map<std::string, WarGalaxyLook>;
auto&    war_galaxy_logged = *new std::set<std::string>;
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

void WarGalaxyDestroy(WarGalaxyBadge& badge)
{
  for (auto* handle : {&badge.pennant, &badge.text})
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
      bar->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {3, kWarGalaxyPennant * 1.1f}, {0, 0});
      bar->SetLocalEulerAngles({0, 0, angle});
    }
  }
  return rect->gameObject()->GetComponent<unity::Image>();
}

// The count under the system's name, on its label so it moves with it.
unity::TMP_Text* WarGalaxyText(unity::TMP_Text* label)
{
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject("NgoWarCount", label->transform(), handle);
  auto*            text = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!text)
    return nullptr;
  rect->Place({0.5f, 0}, {0.5f, 0}, {0.5f, 1}, {320, 24}, {0, -1});
  text->SetFont(label->font());
  text->SetFontSize(std::max(label->fontSize() * 0.85f, 12.0f));
  text->SetAlignment(unity::TMP_Text::Alignment::Top);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  rect->gameObject()->SetActive(true);
  return text;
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
    auto* pennant = WarGalaxyPennant(widget);
    auto* text    = WarGalaxyText(label);
    if (!pennant || !text)
      return;
    war_galaxy_badges.push_back({il2cpp::GcHandle::Weak(widget), il2cpp::GcHandle::Weak(label),
                                 il2cpp::GcHandle::Strong(pennant), il2cpp::GcHandle::Strong(text), {}, false});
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
  auto* text    = badge->text.Get<unity::TMP_Text>();
  if (!unity::Alive(pennant) || !unity::Alive(text))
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
  for (auto& badge : war_galaxy_badges)
    badge.seen = false;
  for (auto* widget : root->Children()) {
    auto* object = widget ? widget->gameObject() : nullptr;
    if (!object || !object->activeSelf() || !object->NameIs("StarWidgetV2(Clone)"))
      continue;
    auto* label_at = widget->Find("NameAndResources/SystemLabel");
    auto* owner    = label_at ? label_at->gameObject() : nullptr;
    auto* label    = owner ? owner->GetComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label)
      continue;
    const auto name  = raid_list::SystemName(label->text());
    const auto found = name.empty() ? war_galaxy_looks.end() : war_galaxy_looks.find(WarGalaxyKey(name));
    if (found != war_galaxy_looks.end())
      WarGalaxyShow(widget, label, name, found->second);
  }
  // A widget the game gave to another system, or released, loses its badge.
  std::erase_if(war_galaxy_badges, [](WarGalaxyBadge& badge) {
    if (badge.seen && unity::Alive(badge.widget.Get<unity::Transform>()))
      return false;
    WarGalaxyDestroy(badge);
    return true;
  });
}

// The counts show only where the game shows the system's name; the pennants always.
void WarGalaxyFollow()
{
  for (auto& badge : war_galaxy_badges) {
    auto* label = badge.label.Get<unity::TMP_Text>();
    auto* text  = badge.text.Get<unity::TMP_Text>();
    auto* owner = unity::Alive(text) ? text->gameObject() : nullptr;
    if (!owner)
      continue;
    const bool shown = unity::Alive(label) && label->enabled();
    if (owner->activeSelf() != shown)
      owner->SetActive(shown);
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
  war_galaxy_version = 0;
}
} // namespace

const Feature kWarGalaxy{"WarGalaxy", nullptr, nullptr, WarGalaxyFrame, ResetWarGalaxy};
