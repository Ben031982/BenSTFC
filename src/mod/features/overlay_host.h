#pragma once

// Where the mod's own panels (the fleet bar, the NGO settings) go. In the system and galaxy views that is the
// navigation HUD's canvas. The station views have no navigation HUD; there the panels go on the canvas of the alliance
// drawer, which the station shows too. The panels use the navigation HUD's system-name font: the station reuses the
// last one seen in the system or galaxy view, or else the drawer's own text font.

#include "game/app.h"
#include "game/hud.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/ui.h>

#include <optional>

namespace overlay_host
{
struct Host {
  // The canvas the panels go under; null outside these views or while their HUD is not up.
  unity::Transform* parent = nullptr;
  // Only in the system and galaxy views.
  HudNavigationViewController* nav = nullptr;
};

inline bool IsStation(SectionID section)
{ return section == SectionID::Starbase_Exterior || section == SectionID::Starbase_Interior; }

// Logs once per station visit whether the panels found a canvas there, for the station's first test.
inline void LogStation(SectionID section, bool found)
{
  static std::optional<bool> logged;
  if (!IsStation(section)) {
    logged.reset();
    return;
  }
  if (logged == found)
    return;
  logged = found;
  if (found)
    spdlog::info("[Overlay] station view: the mod's panels go on the alliance drawer's canvas");
  else
    spdlog::info("[Overlay] station view: no canvas for the mod's panels yet");
}

// The canvas for the mod's panels in the current view.
inline Host Find()
{
  const auto section = Hub::CurrentSection();
  Host       host;
  if (section == SectionID::Navigation_System || section == SectionID::Navigation_Galaxy) {
    host.nav    = ScreenManager::View<HudNavigationViewController>();
    host.parent = host.nav ? unity::CanvasRoot(host.nav->transform()) : nullptr;
  } else if (IsStation(section)) {
    auto* drawer = ScreenManager::View<HudAllianceAndNewsViewController>();
    host.parent  = drawer ? unity::CanvasRoot(drawer->transform()) : nullptr;
  }
  LogStation(section, host.parent != nullptr);
  return host;
}

// The font (a TMP_FontAsset) for a panel built on `host`; null while none is up yet, so the caller tries again on a
// later tick. Never freed: freeing a GC handle in a static destructor can run after the runtime has shut down.
inline il2cpp::Object* Font(const Host& host)
{
  static auto& remembered = *new il2cpp::GcHandle;
  if (host.nav) {
    auto* helper = host.nav->factionInformationHelper();
    auto* name   = il2cpp::At(helper ? helper->systemName() : nullptr, 0);
    auto* object = unity::Alive(name) ? name->gameObject() : nullptr;
    auto* source = object ? object->GetComponent<unity::TextMeshProUGUI>() : nullptr;
    auto* font   = source ? source->font() : nullptr;
    if (font && remembered.Get<il2cpp::Object>() != font)
      remembered = il2cpp::GcHandle::Strong(font);
    return font;
  }
  if (auto* font = remembered.Get<il2cpp::Object>(); unity::Alive(font))
    return font;
  auto* object = host.parent ? host.parent->gameObject() : nullptr;
  auto* text   = object ? object->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
  return text ? text->font() : nullptr;
}
} // namespace overlay_host
