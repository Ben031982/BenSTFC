// The NGO War Edition's galaxy banners, while the war mode is on: on the galaxy map, a system where the war mode saw
// stations of the enemy alliances (war_systems.h) gets a banner over its star: a red target reticle with two crossed
// swords and, under it, the strongest enemy alliance's stations ("82 MAD"). A system whose newest sighting is older
// than 24 hours is faded and says how old. The banners hang on a layer of their own on the galaxy view, not on the
// game's star widgets: the game has 100 of those and passes them between systems as the zoom changes. Instead each
// banner is placed every frame where the main camera shows its star, so it stays at every zoom and moves with the
// map. A star off the screen gets a small banner with an arrow at the screen's edge. At the nearest zoom the banner
// is half as large again, shrinking back over the next two zoom steps (the main camera's height says the zoom).
// Where a star lies is learnt from the game's star widgets while their system's name shows (and the widget names the
// same system), and kept with the stations (war_mode.cc). A system never seen near enough for its name has no banner
// yet. Reads only; nothing is sent to the server.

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
#include <cstring>
#include <ctime>
#include <format>
#include <map>
#include <numbers>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Generated into the Zig build cache from assets/.
#include "embedded_war_arrow_image.h"
#include "embedded_war_target_image.h"

namespace
{
constexpr unity::Color kWarGalaxyRed{1, 0.23f, 0.19f, 1};
constexpr unity::Color kWarGalaxyBack{0.04f, 0.04f, 0.06f, 0.92f};
constexpr unity::Color kWarGalaxyWhite{1, 1, 1, 1};
constexpr float        kWarGalaxyFaded    = 0.45f;
constexpr float        kWarGalaxyTarget   = 100;
constexpr float        kWarGalaxyLine     = 14;
constexpr float        kWarGalaxyBoxH     = 32;
constexpr float        kWarGalaxyEdge     = 0.6f;
constexpr float        kWarGalaxyMargin   = 70;
constexpr float        kWarGalaxyNear     = 1.5f;
constexpr float        kWarGalaxyNearY    = 140;
constexpr float        kWarGalaxyNormalY  = 370;
constexpr int          kWarGalaxyLogLines = 80;
constexpr const char*  kWarGalaxyWidget   = "Digit.Prime.Navigation.NavigationStarEntityWidget";

struct WarGalaxyTransform : unity::Transform {
  unity::Vector3 Position()
  { return Get<"position", unity::Vector3>(); }
};

struct WarGalaxyCamera : unity::Component {
  using Class = il2cpp::Class<"UnityEngine.CoreModule", "UnityEngine", "Camera">;

  static WarGalaxyCamera* Main()
  { return Class::Get<"main", WarGalaxyCamera*>(); }
  static il2cpp::Array<WarGalaxyCamera*>* All()
  { return Class::Get<"allCameras", il2cpp::Array<WarGalaxyCamera*>*>(); }
  unity::Vector3 ToScreen(unity::Vector3 position)
  { return Call<"WorldToScreenPoint", unity::Vector3(unity::Vector3)>(position); }
  unity::Vector3 ToWorld(unity::Vector3 position)
  { return Call<"ScreenToWorldPoint", unity::Vector3(unity::Vector3)>(position); }
  unity::Vector3 Position()
  { return static_cast<WarGalaxyTransform*>(transform())->Position(); }
};

// What a system's banner shows, by its name in lower case.
struct WarGalaxyLook {
  std::string system;
  std::string text;
  bool        fresh = true;
};

// One system's banner on the layer.
struct WarGalaxyBanner {
  il2cpp::GcHandle root;
  il2cpp::GcHandle line;
  il2cpp::GcHandle border;
  il2cpp::GcHandle box;
  il2cpp::GcHandle text;
  il2cpp::GcHandle target;
  il2cpp::GcHandle arrow;
  std::string      system;
  std::string      shown;
  float            x    = 0;
  float            z    = 0;
  int              edge = -1;
};

auto& war_galaxy_banners = *new std::map<std::string, WarGalaxyBanner>;
auto& war_galaxy_looks   = *new std::map<std::string, WarGalaxyLook>;
auto& war_galaxy_unknown = *new std::set<std::string>;
auto& war_galaxy_widgets = *new std::map<unity::Transform*, il2cpp::GcHandle>;
auto& war_galaxy_target  = *new unity::ImageAsset;
auto& war_galaxy_arrow   = *new unity::ImageAsset;
auto& war_galaxy_layer   = *new il2cpp::GcHandle;
auto& war_galaxy_font    = *new il2cpp::GcHandle;
auto& war_galaxy_ui      = *new il2cpp::GcHandle;
int      war_galaxy_lines   = 0;
uint64_t war_galaxy_version = 0;
int64_t  war_galaxy_looked  = 0;
int32_t  war_galaxy_name_at = -1;
bool     war_galaxy_sized   = false;
unity::Vector3 war_galaxy_camera{};
unity::Vector3 war_galaxy_logged_camera{};
std::chrono::steady_clock::time_point war_galaxy_scanned{};
std::chrono::steady_clock::time_point war_galaxy_compared{};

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

void WarGalaxyClear()
{
  if (auto* layer = war_galaxy_layer.Get<unity::RectTransform>(); unity::Alive(layer))
    unity::Destroy(layer->gameObject());
  war_galaxy_layer.Reset();
  war_galaxy_banners.clear();
}

// The banners' texts from the stations per system, again when the list changed or a minute went by (for the ages).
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
    war_galaxy_looks[WarGalaxyKey(system)] = {system, war_systems::BannerText(badge, now), badge.Fresh(now)};
}

WarGalaxyCamera* WarGalaxyUiCamera()
{
  if (auto* camera = war_galaxy_ui.Get<WarGalaxyCamera>(); unity::Alive(camera))
    return camera;
  auto* cameras = WarGalaxyCamera::All();
  if (!cameras)
    return nullptr;
  for (auto* camera : il2cpp::Items(cameras)) {
    auto* object = camera ? camera->gameObject() : nullptr;
    if (object && object->NameIs("UICamera")) {
      war_galaxy_ui = il2cpp::GcHandle::Weak(camera);
      return camera;
    }
  }
  return nullptr;
}

// The system a star widget names in its own data (its cached name), or empty when it cannot be read.
std::string WarGalaxyWidgetName(unity::Transform* widget)
{
  auto& handle    = war_galaxy_widgets[widget];
  auto* component = handle.Get<unity::Component>();
  if (!unity::Alive(component)) {
    component      = nullptr;
    auto* object   = widget->gameObject();
    auto* children = object ? object->GetComponentsInChildren<unity::Component>(true) : nullptr;
    if (!children)
      return {};
    for (auto* candidate : il2cpp::Items(children))
      if (candidate && candidate->transform() == widget && il2cpp::ClassName(candidate->klass) == kWarGalaxyWidget) {
        component = candidate;
        break;
      }
    if (!component)
      return {};
    handle = il2cpp::GcHandle::Weak(component);
  }
  if (war_galaxy_name_at < 0) {
    auto* field = il2cpp_class_get_field_from_name(component->klass, "_cachedStarName");
    if (!field) {
      WarGalaxyLog("the star widgets have no cached name; star places are not learnt");
      war_galaxy_name_at = 0;
      return {};
    }
    war_galaxy_name_at = static_cast<int32_t>(field->offset);
  }
  if (war_galaxy_name_at == 0)
    return {};
  Il2CppString* name = nullptr;
  std::memcpy(&name, reinterpret_cast<const char*>(component) + war_galaxy_name_at, sizeof(name));
  return name ? il2cpp::ToUtf8(name) : std::string();
}

// Where a star widget's star lies on the map's plane y=0: its point on the screen, cast from the main camera.
bool WarGalaxyPlaceOf(unity::Transform* widget, WarGalaxyCamera* main, WarGalaxyCamera* ui, war_systems::Place& place)
{
  const auto screen    = ui->ToScreen(static_cast<WarGalaxyTransform*>(widget)->Position());
  const auto near      = main->ToWorld({screen.x, screen.y, 10});
  const auto far       = main->ToWorld({screen.x, screen.y, 1000});
  const auto direction = far.y - near.y;
  if (std::fabs(direction) < 1e-4f)
    return false;
  const auto t = -near.y / direction;
  place.x      = near.x + t * (far.x - near.x);
  place.z      = near.z + t * (far.z - near.z);
  return std::isfinite(place.x) && std::isfinite(place.z);
}

// Every star widget whose system name shows, and whose own data names the same system: where its star lies. Only
// while the camera stands, so the widgets are where the camera shows them.
void WarGalaxyLearn(unity::Transform* root)
{
  auto* main = WarGalaxyCamera::Main();
  auto* ui   = WarGalaxyUiCamera();
  if (!main || !ui)
    return;
  const auto camera = main->Position();
  const bool still  = std::fabs(camera.x - war_galaxy_camera.x) < 0.01f
                     && std::fabs(camera.y - war_galaxy_camera.y) < 0.01f
                     && std::fabs(camera.z - war_galaxy_camera.z) < 0.01f;
  war_galaxy_camera = camera;
  if (!still)
    return;
  std::vector<war_systems::Place> places;
  for (auto* widget : root->Children()) {
    auto* object = widget ? widget->gameObject() : nullptr;
    if (!object || !object->activeSelf() || !object->NameIs("StarWidgetV2(Clone)"))
      continue;
    auto* label_at = widget->Find("NameAndResources/SystemLabel");
    auto* owner    = label_at ? label_at->gameObject() : nullptr;
    auto* label    = owner ? owner->GetComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label || !label->enabled())
      continue;
    if (!unity::Alive(war_galaxy_font.Get()))
      war_galaxy_font = il2cpp::GcHandle::Strong(label->font());
    const auto name = raid_list::SystemName(label->text());
    if (name.empty() || !war_systems::SameSystem(name, WarGalaxyWidgetName(widget)))
      continue;
    war_systems::Place place{name};
    if (WarGalaxyPlaceOf(widget, main, ui, place))
      places.push_back(std::move(place));
  }
  if (!places.empty())
    WarSystemsPlaces(places);
}

// The layer for the banners: the whole galaxy view, above its star widgets.
unity::RectTransform* WarGalaxyLayer(unity::Transform* galaxy)
{
  if (auto* layer = war_galaxy_layer.Get<unity::RectTransform>(); unity::Alive(layer))
    return layer;
  war_galaxy_banners.clear();
  il2cpp::GcHandle handle;
  auto*            layer = unity::CreateUiObject("NgoWarBanners", galaxy, handle);
  if (!layer)
    return nullptr;
  layer->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  layer->SetAsLastSibling();
  layer->gameObject()->SetActive(true);
  war_galaxy_layer = il2cpp::GcHandle::Weak(layer);
  war_galaxy_sized = false;
  return layer;
}

unity::Image* WarGalaxyImage(const char* name, unity::Transform* parent, unity::Color color, unity::Sprite* sprite)
{
  il2cpp::GcHandle handle;
  auto*            rect  = unity::CreateUiObject(name, parent, handle);
  auto*            image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return nullptr;
  if (sprite) {
    image->SetSprite(sprite);
    image->SetType(unity::Image::Type::Simple);
    image->SetPreserveAspect(true);
  }
  image->SetRaycastTarget(false);
  image->SetColor(color);
  rect->gameObject()->SetActive(true);
  return image;
}

unity::RectTransform* WarGalaxyRect(const il2cpp::GcHandle& handle)
{
  auto* component = handle.Get<unity::Component>();
  return unity::Alive(component) ? component->transform()->As<unity::RectTransform>() : nullptr;
}

// A system's banner: the line down to its star, the count's red-edged box, the reticle above, and the edge arrow.
bool WarGalaxyBuild(WarGalaxyBanner& banner, unity::RectTransform* layer)
{
  auto* font   = war_galaxy_font.Get<il2cpp::Object>();
  auto* target = war_galaxy_target.Load(g_embeddedWarTargetImage, g_embeddedWarTargetImage_SIZE, true)
                     ? war_galaxy_target.Sprite()
                     : nullptr;
  auto* arrow  = war_galaxy_arrow.Load(g_embeddedWarArrowImage, g_embeddedWarArrowImage_SIZE, true)
                     ? war_galaxy_arrow.Sprite()
                     : nullptr;
  if (!unity::Alive(font) || !target || !arrow)
    return false;
  il2cpp::GcHandle handle;
  auto*            root = unity::CreateUiObject("NgoWarBanner", layer, handle);
  if (!root)
    return false;
  root->Place({0, 0}, {0, 0}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  auto* line   = WarGalaxyImage("NgoWarLine", root, kWarGalaxyRed, nullptr);
  auto* border = WarGalaxyImage("NgoWarCount", root, kWarGalaxyRed, nullptr);
  auto* box    = border ? WarGalaxyImage("NgoWarCountBack", border->transform(), kWarGalaxyBack, nullptr) : nullptr;
  auto* image  = WarGalaxyImage("NgoWarTarget", root, kWarGalaxyWhite, target);
  auto* point  = WarGalaxyImage("NgoWarArrow", root, kWarGalaxyWhite, arrow);
  il2cpp::GcHandle text_handle;
  auto* text_rect = box ? unity::CreateUiObject("NgoWarCountText", box->transform(), text_handle) : nullptr;
  auto* text      = text_rect ? text_rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!line || !image || !point || !text) {
    unity::Destroy(root->gameObject());
    return false;
  }
  box->transform()->As<unity::RectTransform>()->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-4, -4}, {0, 0});
  text_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  text->SetFont(font);
  text->SetFontSize(20);
  text->SetAlignment(unity::TMP_Text::Alignment::Center);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  text_rect->gameObject()->SetActive(true);
  root->gameObject()->SetActive(true);
  banner.root   = il2cpp::GcHandle::Weak(root);
  banner.line   = il2cpp::GcHandle::Weak(line);
  banner.border = il2cpp::GcHandle::Weak(border);
  banner.box    = il2cpp::GcHandle::Weak(box);
  banner.text   = il2cpp::GcHandle::Weak(text);
  banner.target = il2cpp::GcHandle::Weak(image);
  banner.arrow  = il2cpp::GcHandle::Weak(point);
  return true;
}

// The banner's look: its text, and faded when its newest sighting is older than 24 hours.
void WarGalaxyLookOf(WarGalaxyBanner& banner, const WarGalaxyLook& look)
{
  const auto key    = look.text + (look.fresh ? "" : "~");
  auto*      text   = banner.text.Get<unity::TMP_Text>();
  auto*      border = banner.border.Get<unity::Image>();
  auto*      box    = banner.box.Get<unity::Image>();
  auto*      target = banner.target.Get<unity::Image>();
  auto*      line   = banner.line.Get<unity::Image>();
  auto*      arrow  = banner.arrow.Get<unity::Image>();
  if (banner.shown == key || !unity::Alive(text) || !unity::Alive(border) || !unity::Alive(box)
      || !unity::Alive(target) || !unity::Alive(line) || !unity::Alive(arrow))
    return;
  banner.shown     = key;
  const auto alpha = look.fresh ? 1.0f : kWarGalaxyFaded;
  const unity::Color red{kWarGalaxyRed.r, kWarGalaxyRed.g, kWarGalaxyRed.b, alpha};
  text->SetColor({1, 1, 1, alpha});
  text->SetText("<b><color=#FF3B30>»</color> " + look.text + " <color=#FF3B30>«</color></b>");
  border->SetColor(red);
  line->SetColor({red.r, red.g, red.b, 0.8f * alpha});
  arrow->SetColor({1, 1, 1, alpha});
  target->SetColor({1, 1, 1, alpha});
  box->SetColor({kWarGalaxyBack.r, kWarGalaxyBack.g, kWarGalaxyBack.b, kWarGalaxyBack.a * alpha});
  if (auto* rect = border->transform()->As<unity::RectTransform>())
    rect->SetSizeDelta({text->preferredWidth() + 22, kWarGalaxyBoxH});
}

// The banner's parts laid out over the star (edge 0), or small around its reticle at the screen's edge (edge 1).
void WarGalaxyLayout(WarGalaxyBanner& banner, int edge)
{
  auto* root   = WarGalaxyRect(banner.root);
  auto* line   = WarGalaxyRect(banner.line);
  auto* border = WarGalaxyRect(banner.border);
  auto* target = WarGalaxyRect(banner.target);
  auto* arrow  = WarGalaxyRect(banner.arrow);
  if (!root || !line || !border || !target || !arrow || banner.edge == edge)
    return;
  banner.edge     = edge;
  const auto size = border->sizeDelta();
  if (edge == 0) {
    line->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0}, {2, kWarGalaxyLine}, {0, 0});
    border->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0}, size, {0, kWarGalaxyLine});
    target->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {kWarGalaxyTarget, kWarGalaxyTarget},
                  {0, kWarGalaxyLine + kWarGalaxyBoxH + kWarGalaxyTarget * 0.44f});
  } else {
    root->SetLocalScale({kWarGalaxyEdge, kWarGalaxyEdge, 1});
    border->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 1}, size, {0, -kWarGalaxyTarget * 0.44f});
    target->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {kWarGalaxyTarget, kWarGalaxyTarget}, {0, 0});
    arrow->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {40, 40}, {0, 0});
  }
  line->gameObject()->SetActive(edge == 0);
  arrow->gameObject()->SetActive(edge == 1);
}

// Every banner where the main camera shows its star now, in the layer's units; at the edge when off the screen.
void WarGalaxyFollow(unity::RectTransform* layer)
{
  auto*      main   = WarGalaxyCamera::Main();
  const auto area   = layer->rect();
  const auto width  = static_cast<float>(unity::Screen::width());
  const auto height = static_cast<float>(unity::Screen::height());
  if (!main || width <= 0 || height <= 0 || area.width <= 0 || area.height <= 0)
    return;
  // Half as large again at the nearest zoom, back to its size two zoom steps out.
  const auto height_y = main->Position().y;
  const auto near     = std::clamp((kWarGalaxyNormalY - height_y) / (kWarGalaxyNormalY - kWarGalaxyNearY), 0.0f, 1.0f);
  const auto scale    = 1 + (kWarGalaxyNear - 1) * near;
  for (auto& [key, banner] : war_galaxy_banners) {
    auto* root = WarGalaxyRect(banner.root);
    if (!root)
      continue;
    const auto screen = main->ToScreen({banner.x, 0, banner.z});
    float      x      = screen.x / width * area.width;
    float      y      = screen.y / height * area.height;
    if (screen.z < 0) {
      x = area.width - x;
      y = area.height - y;
    }
    const bool inside = screen.z > 0 && x >= 0 && x <= area.width && y >= 0 && y <= area.height;
    WarGalaxyLayout(banner, inside ? 0 : 1);
    if (inside) {
      root->SetAnchoredPosition({x, y});
      root->SetLocalScale({scale, scale, 1});
      continue;
    }
    // At the edge: the reticle inside the screen, the arrow from it toward the star.
    const auto cx = std::clamp(x, kWarGalaxyMargin, std::max(kWarGalaxyMargin, area.width - kWarGalaxyMargin));
    const auto cy = std::clamp(y, kWarGalaxyMargin, std::max(kWarGalaxyMargin, area.height - kWarGalaxyMargin));
    root->SetAnchoredPosition({cx, cy});
    if (auto* arrow = WarGalaxyRect(banner.arrow)) {
      const auto angle = std::atan2(y - cy, x - cx);
      arrow->SetAnchoredPosition(
          {std::cos(angle) * kWarGalaxyTarget * 0.62f, std::sin(angle) * kWarGalaxyTarget * 0.62f});
      arrow->SetLocalEulerAngles({0, 0, angle * 180 / std::numbers::pi_v<float>});
    }
  }
}

// The banners for the systems with a look and a known place; the others go.
void WarGalaxyBanners(unity::RectTransform* layer)
{
  const auto& state = WarSystems();
  for (const auto& [key, look] : war_galaxy_looks) {
    const auto* place = war_systems::FindPlace(state, look.system);
    if (!place) {
      if (war_galaxy_unknown.insert(key).second)
        WarGalaxyLog("{} has no star place yet: its banner shows once its name was seen on the map", look.system);
      continue;
    }
    auto found = war_galaxy_banners.find(key);
    if (found == war_galaxy_banners.end() || !WarGalaxyRect(found->second.root)) {
      WarGalaxyBanner made;
      made.system = look.system;
      if (!WarGalaxyBuild(made, layer))
        continue;
      WarGalaxyLog("banner on {} at {:.1f} {:.1f}: {}", look.system, place->x, place->z, look.text);
      found = war_galaxy_banners.insert_or_assign(key, std::move(made)).first;
    }
    found->second.x = place->x;
    found->second.z = place->z;
    WarGalaxyLookOf(found->second, look);
  }
  std::erase_if(war_galaxy_banners, [](auto& entry) {
    if (war_galaxy_looks.contains(entry.first))
      return false;
    if (auto* root = WarGalaxyRect(entry.second.root))
      unity::Destroy(root->gameObject());
    return true;
  });
}

// When the camera moved: each banner beside its star widget, if the game shows one, to check that both agree.
void WarGalaxyCompare(unity::Transform* root, unity::RectTransform* layer)
{
  const auto tick = std::chrono::steady_clock::now();
  auto*      main = WarGalaxyCamera::Main();
  if (!main || war_galaxy_banners.empty() || tick - war_galaxy_compared < std::chrono::seconds(1))
    return;
  const auto camera = main->Position();
  const auto moved  = std::fabs(camera.x - war_galaxy_logged_camera.x)
                     + std::fabs(camera.y - war_galaxy_logged_camera.y)
                     + std::fabs(camera.z - war_galaxy_logged_camera.z);
  if (moved < 5)
    return;
  war_galaxy_compared      = tick;
  war_galaxy_logged_camera = camera;
  const auto area          = layer->rect();
  if (!war_galaxy_sized) {
    war_galaxy_sized = true;
    WarGalaxyLog("banner layer {:.0f}x{:.0f} on a {}x{} screen", area.width, area.height, unity::Screen::width(),
                 unity::Screen::height());
  }
  for (auto& [key, banner] : war_galaxy_banners) {
    auto* rect = WarGalaxyRect(banner.root);
    if (!rect)
      continue;
    const auto  at     = rect->anchoredPosition();
    std::string widget = "no star widget";
    for (auto* child : root->Children()) {
      auto* object   = child ? child->gameObject() : nullptr;
      auto* label_at = object && object->activeSelf() ? child->Find("NameAndResources/SystemLabel") : nullptr;
      auto* owner    = label_at ? label_at->gameObject() : nullptr;
      auto* label    = owner ? owner->GetComponent<unity::TextMeshProUGUI>() : nullptr;
      if (!label || !war_systems::SameSystem(raid_list::SystemName(label->text()), banner.system))
        continue;
      const auto local = layer->InverseTransformPoint(static_cast<WarGalaxyTransform*>(child)->Position());
      widget = std::format("star widget at {:.0f} {:.0f}", local.x + area.width / 2, local.y + area.height / 2);
      break;
    }
    WarGalaxyLog("camera at {:.0f} {:.0f} {:.0f}: banner on {} at {:.0f} {:.0f}{}, {}", camera.x, camera.y, camera.z,
                 banner.system, at.x, at.y, banner.edge == 1 ? " (edge)" : "", widget);
  }
}

void WarGalaxyFrame()
{
  if (!Config::Get().ui.war_mode || Hub::CurrentSection() != SectionID::Navigation_Galaxy) {
    if (war_galaxy_layer)
      WarGalaxyClear();
    return;
  }
  auto* galaxy = unity::GameObject::Find("NavigationOverlay_Canvas/GalaxyView");
  auto* root   = galaxy ? galaxy->transform() : nullptr;
  if (!root) {
    WarGalaxyClear();
    return;
  }
  const auto tick = std::chrono::steady_clock::now();
  if (tick - war_galaxy_scanned >= std::chrono::seconds(1)) {
    war_galaxy_scanned = tick;
    WarGalaxyLearn(root);
    WarGalaxyLooks();
    if (war_galaxy_looks.empty()) {
      WarGalaxyClear();
      return;
    }
    if (auto* layer = WarGalaxyLayer(root))
      WarGalaxyBanners(layer);
  }
  auto* layer = war_galaxy_layer.Get<unity::RectTransform>();
  if (!unity::Alive(layer))
    return;
  WarGalaxyFollow(layer);
  WarGalaxyCompare(root, layer);
}

void ResetWarGalaxy()
{
  war_galaxy_banners.clear();
  war_galaxy_widgets.clear();
  war_galaxy_layer.Reset();
  war_galaxy_ui.Reset();
  war_galaxy_version = 0;
}
} // namespace

const Feature kWarGalaxy{"WarGalaxy", nullptr, nullptr, WarGalaxyFrame, ResetWarGalaxy};
