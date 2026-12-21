// The NGO War Edition's enemy ships in a system, while the war mode is on: in the system view, a strip under the
// system's name says how many ships of the enemy alliances are there ("FEIND IM SYSTEM · 2 MAD-Schiffe"), mining ones
// left out, and how old that is. The count comes from the fleet lists the game receives on entering a system
// (war_fleets.h, by way of war_mode.cc); without enemy ships there is no strip. Ships arriving or leaving after the
// list are not seen, so the strip says when the list came. Reads only; nothing is sent to the server.

#include "config.h"
#include "features/features.h"
#include "features/war_fleets.h"
#include "features/war_mode.h"
#include "game/app.h"
#include "game/hud.h"
#include "game/navigation.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <iterator>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// Generated into the Zig build cache from assets/.
#include "embedded_war_target_image.h"

namespace
{
constexpr unity::Color kWarEnemiesRed{1, 0.23f, 0.19f, 1};
constexpr unity::Color kWarEnemiesBack{0.04f, 0.04f, 0.06f, 0.92f};
constexpr unity::Color kWarEnemiesSmall{0.72f, 0.78f, 0.84f, 1};
constexpr float        kWarEnemiesHeight = 46;
constexpr float        kWarEnemiesIcon   = 38;
constexpr int          kWarEnemiesLines  = 60;

auto& war_enemies_mutex = *new std::mutex;
auto& war_enemies_new   = *new std::vector<std::vector<war_fleets::Fleet>>;
auto& war_enemies_state = *new war_fleets::State;
auto& war_enemies_icon  = *new unity::ImageAsset;
auto& war_enemies_root  = *new il2cpp::GcHandle;
auto& war_enemies_top   = *new il2cpp::GcHandle;
auto& war_enemies_low   = *new il2cpp::GcHandle;
auto& war_enemies_label = *new il2cpp::GcHandle;
auto& war_enemies_shown = *new std::string;
auto& war_enemies_said  = *new std::string;
int      war_enemies_lines  = 0;
int64_t  war_enemies_system = 0;
std::chrono::steady_clock::time_point war_enemies_ticked{};

int64_t WarEnemiesNow()
{
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

template <typename... A> void WarEnemiesLog(std::format_string<A...> format, A&&... args)
{
  if (war_enemies_lines >= kWarEnemiesLines)
    return;
  ++war_enemies_lines;
  spdlog::info("[WarEnemies] {}", std::format(format, std::forward<A>(args)...));
}

// The HUD's system name label, as war_mode.cc reads it.
unity::Component* WarEnemiesLabel()
{
  auto* nav    = ScreenManager::View<HudNavigationViewController>();
  auto* helper = nav ? nav->factionInformationHelper() : nullptr;
  auto* label  = il2cpp::At(helper ? helper->systemName() : nullptr, 0);
  return unity::Alive(label) ? label : nullptr;
}

// The system the view shows: the navigation's solar system node, 0 when none.
int64_t WarEnemiesSystem()
{
  auto* section    = NavigationSectionManager::Instance();
  auto* navigation = unity::Alive(section) ? section->NavigationManager() : nullptr;
  return navigation ? navigation->Field<"_solarSystemNodeId", int64_t>() : 0;
}

void WarEnemiesDestroy()
{
  if (auto* root = war_enemies_root.Get<unity::GameObject>(); unity::Alive(root))
    unity::Destroy(root);
  war_enemies_root.Reset();
  war_enemies_top.Reset();
  war_enemies_low.Reset();
  war_enemies_label.Reset();
  war_enemies_shown.clear();
}

void WarEnemiesHide()
{
  if (auto* root = war_enemies_root.Get<unity::GameObject>(); unity::Alive(root))
    root->SetActive(false);
  war_enemies_shown.clear();
}

unity::Image* WarEnemiesImage(const char* name, unity::Transform* parent, unity::Color color, unity::Sprite* sprite)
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

unity::TMP_Text* WarEnemiesText(const char* name, unity::Transform* parent, il2cpp::Object* font, float top,
                                float height, float size)
{
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject(name, parent, handle);
  auto*            text = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!text)
    return nullptr;
  rect->Place({0, 1}, {1, 1}, {0, 1}, {-(kWarEnemiesIcon + 18), height}, {kWarEnemiesIcon + 10, -top});
  text->SetFont(font);
  text->SetFontSize(size);
  text->SetAlignment(unity::TMP_Text::Alignment::Left);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  rect->gameObject()->SetActive(true);
  return text;
}

// The strip under the system name label: a red edge, a dark box, the target reticle and two lines.
bool WarEnemiesBuild(unity::Component* label)
{
  WarEnemiesDestroy();
  auto* name = label->gameObject()->GetComponent<unity::TextMeshProUGUI>();
  auto* font = name ? name->font() : nullptr;
  auto* icon = war_enemies_icon.Load(g_embeddedWarTargetImage, g_embeddedWarTargetImage_SIZE, true)
                   ? war_enemies_icon.Sprite()
                   : nullptr;
  if (!font || !icon)
    return false;
  il2cpp::GcHandle root;
  auto*            rect = unity::CreateUiObject("NgoWarEnemies", label->transform(), root);
  if (!rect)
    return false;
  rect->Place({0, 0}, {0, 0}, {0, 1}, {300, kWarEnemiesHeight}, {0, -6});
  auto* edge = rect->gameObject()->AddComponent<unity::Image>();
  auto* back = WarEnemiesImage("NgoWarEnemiesBack", rect, kWarEnemiesBack, nullptr);
  auto* mark = WarEnemiesImage("NgoWarEnemiesIcon", rect, {1, 1, 1, 1}, icon);
  auto* top  = WarEnemiesText("NgoWarEnemiesTop", rect, font, 3, 22, 18);
  auto* low  = WarEnemiesText("NgoWarEnemiesLow", rect, font, 25, 17, 13);
  if (!edge || !back || !mark || !top || !low) {
    unity::Destroy(rect->gameObject());
    return false;
  }
  edge->SetRaycastTarget(false);
  edge->SetColor(kWarEnemiesRed);
  back->transform()->As<unity::RectTransform>()->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-4, -4}, {0, 0});
  mark->transform()->As<unity::RectTransform>()->Place({0, 0.5f}, {0, 0.5f}, {0, 0.5f},
                                                       {kWarEnemiesIcon, kWarEnemiesIcon}, {5, 0});
  low->SetColor(kWarEnemiesSmall);
  rect->gameObject()->SetActive(true);
  war_enemies_root  = std::move(root);
  war_enemies_top   = il2cpp::GcHandle::Strong(top);
  war_enemies_low   = il2cpp::GcHandle::Strong(low);
  war_enemies_label = il2cpp::GcHandle::Weak(label);
  if (auto* area = label->transform()->As<unity::RectTransform>()) {
    const auto size = area->sizeDelta();
    WarEnemiesLog("strip built under the system name (label size {:.0f} x {:.0f})", size.x, size.y);
  }
  return true;
}

// Shows `top` and `low` in the strip, sized to the longer line.
void WarEnemiesShow(unity::Component* label, const std::string& top, const std::string& low)
{
  if (war_enemies_label.Get<unity::Component>() != label || !war_enemies_root.Get<unity::GameObject>()
      || !unity::Alive(war_enemies_root.Get<unity::GameObject>()))
    if (!WarEnemiesBuild(label))
      return;
  auto* root      = war_enemies_root.Get<unity::GameObject>();
  auto* top_text  = war_enemies_top.Get<unity::TMP_Text>();
  auto* low_text  = war_enemies_low.Get<unity::TMP_Text>();
  const auto shown = top + "\n" + low;
  if (!unity::Alive(top_text) || !unity::Alive(low_text))
    return;
  root->SetActive(true);
  if (war_enemies_shown == shown)
    return;
  war_enemies_shown = shown;
  top_text->SetText(top);
  low_text->SetText(low);
  const auto width = std::max(top_text->preferredWidth(), low_text->preferredWidth());
  if (auto* rect = root->transform()->As<unity::RectTransform>())
    rect->SetSizeDelta({width + kWarEnemiesIcon + 26, kWarEnemiesHeight});
}

// The fleet lists that came, into the known fleets; the lists' systems replace what was known there.
void WarEnemiesTake()
{
  std::vector<std::vector<war_fleets::Fleet>> lists;
  {
    std::scoped_lock lock(war_enemies_mutex);
    lists.swap(war_enemies_new);
  }
  for (const auto& list : lists) {
    war_fleets::Apply(war_enemies_state, list);
    std::string systems;
    for (const auto& fleet : list)
      if (systems.find(std::to_string(fleet.system)) == std::string::npos)
        systems += (systems.empty() ? "" : ", ") + std::to_string(fleet.system);
    WarEnemiesLog("fleet list: {} player fleets in system {}", list.size(), systems);
  }
  war_fleets::Expire(war_enemies_state, WarEnemiesNow());
}

void WarEnemiesFrame()
{
  if (!Config::Get().ui.war_mode) {
    if (war_enemies_root)
      WarEnemiesDestroy();
    return;
  }
  const auto tick = std::chrono::steady_clock::now();
  if (tick - war_enemies_ticked < std::chrono::seconds(1))
    return;
  war_enemies_ticked = tick;
  WarEnemiesTake();
  auto* label = Hub::CurrentSection() == SectionID::Navigation_System ? WarEnemiesLabel() : nullptr;
  const auto system = label ? WarEnemiesSystem() : 0;
  if (system != war_enemies_system && system != 0)
    WarEnemiesLog("system view of '{}': system {}", WarModeCurrentSystem(), system);
  war_enemies_system = system;
  if (!label || system == 0) {
    WarEnemiesHide();
    return;
  }
  const auto enemies = war_mode::ParseList(Config::Get().ui.war_alliances, true);
  const auto count   = war_fleets::CountIn(war_enemies_state, static_cast<uint64_t>(system),
                                         [&](const std::string& user) -> std::optional<std::string> {
                                           const auto tag = WarUserAlliance(user);
                                           if (!tag || tag->empty())
                                             return std::nullopt;
                                           const bool enemy = std::ranges::any_of(enemies, [&](const auto& name) {
                                             return war_mode::SameEntry(name, *tag);
                                           });
                                           return enemy ? tag : std::nullopt;
                                         });
  if (count.tags.empty()) {
    if (!war_enemies_said.empty())
      WarEnemiesLog("no enemy ships in '{}' now", WarModeCurrentSystem());
    war_enemies_said.clear();
    WarEnemiesHide();
    return;
  }
  const auto ships = war_fleets::ShipsText(count);
  const auto top   = "<b><color=#FF3B30>FEIND IM SYSTEM</color></b>  ·  " + ships;
  const auto low   = "beim Betreten gezählt, " + war_fleets::AgeText(count.seen, WarEnemiesNow());
  if (war_enemies_said != ships) {
    war_enemies_said = ships;
    WarEnemiesLog("'{}': {} ({})", WarModeCurrentSystem(), ships, low);
  }
  WarEnemiesShow(label, top, low);
}

void ResetWarEnemies()
{
  WarEnemiesDestroy();
  war_enemies_system = 0;
}
} // namespace

void WarFleetsReceived(std::span<const uint8_t> data)
{
  auto list = war_fleets::DecodeFleets(data, WarEnemiesNow());
  if (list.empty())
    return;
  std::scoped_lock lock(war_enemies_mutex);
  if (war_enemies_new.size() < 50)
    war_enemies_new.push_back(std::move(list));
}

const Feature kWarEnemies{"WarEnemies", nullptr, nullptr, WarEnemiesFrame, ResetWarEnemies};
