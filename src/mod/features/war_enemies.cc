// The NGO War Edition's enemy ships in a system, while the war mode is on: in the system view, a strip at the top of
// the screen, right of the chat preview, says how many ships of the enemy alliances are there ("FEIND IM SYSTEM ·
// 2 MAD-Schiffe"), mining ones left out. It hangs on a layer of its own in the HUD's canvas. The count is live: each
// second, the fleets the game's fleet widgets show in the system view (arriving ships come at once, docked or
// departed ones go); until the view shows any, the fleet list the game receives on entering (war_fleets.h, by way of
// war_mode.cc). Once the enemy ships left, the strip stays a minute with when they were seen last. The players
// looked for (the war mode tab's list) are named by their ships there and their stations. Reads only; nothing is
// sent to the server.

#include "config.h"
#include "features/features.h"
#include "features/war_fleets.h"
#include "features/war_mode.h"
#include "features/war_systems.h"
#include "game/app.h"
#include "game/hud.h"
#include "game/navigation.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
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
constexpr unity::Color kWarEnemiesGlow{1, 0.23f, 0.19f, 0.28f};
constexpr float        kWarEnemiesHeight = 104;
constexpr float        kWarEnemiesIcon   = 88;
// The strip's left edge right of the screen's centre and its top under the screen's top edge, in the HUD canvas's
// units: the chat preview sits in the middle, its button ending about 140 pixels right of the centre; the strip
// keeps about 40 pixels from it. At three quarters, the strip is about a fifth taller than the chat preview.
constexpr float        kWarEnemiesLeft   = 300;
constexpr float        kWarEnemiesTop    = 12;
constexpr float        kWarEnemiesScale  = 0.75f;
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
// The systems' names by id, learnt in the system view, for where a player looked for was seen.
auto& war_enemies_names = *new std::map<uint64_t, std::string>;
auto& war_enemies_found = *new std::string;
int      war_enemies_lines  = 0;
int64_t  war_enemies_system = 0;
std::chrono::steady_clock::time_point war_enemies_ticked{};
// The enemy ships shown last, kept for `kGraceSeconds` after they left: the system, the text and when.
auto&    war_enemies_last_ships  = *new std::string;
uint64_t war_enemies_last_system = 0;
int64_t  war_enemies_last_at     = 0;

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
  if (auto* layer = war_enemies_root.Get<unity::GameObject>(); unity::Alive(layer))
    unity::Destroy(layer);
  war_enemies_root.Reset();
  war_enemies_top.Reset();
  war_enemies_low.Reset();
  war_enemies_label.Reset();
  war_enemies_shown.clear();
}

void WarEnemiesHide()
{
  if (auto* layer = war_enemies_root.Get<unity::GameObject>(); unity::Alive(layer))
    layer->SetActive(false);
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
  rect->Place({0, 1}, {1, 1}, {0, 1}, {-(kWarEnemiesIcon + 40), height}, {kWarEnemiesIcon + 22, -top});
  text->SetFont(font);
  text->SetFontSize(size);
  text->SetAlignment(unity::TMP_Text::Alignment::Left);
  text->SetRaycastTarget(false);
  text->SetEnableWordWrapping(false);
  text->SetRichText(true);
  rect->gameObject()->SetActive(true);
  return text;
}

// The HUD's own canvas, the nearest above the system name label: the outer canvas is drawn under the HUD and the
// view of the system.
unity::RectTransform* WarEnemiesCanvas(unity::Component* label)
{
  auto* canvas = label->transform()->FindInParents<unity::Canvas>();
  return canvas ? canvas->transform()->As<unity::RectTransform>() : nullptr;
}

// The layer over the HUD's canvas and, at its top centre, the strip: a red glow and edge, a dark box, the target
// reticle and two lines.
bool WarEnemiesBuild(unity::Component* label)
{
  WarEnemiesDestroy();
  auto* name   = label->gameObject()->GetComponent<unity::TextMeshProUGUI>();
  auto* font   = name ? name->font() : nullptr;
  auto* canvas = WarEnemiesCanvas(label);
  auto* icon   = war_enemies_icon.Load(g_embeddedWarTargetImage, g_embeddedWarTargetImage_SIZE, true)
                     ? war_enemies_icon.Sprite()
                     : nullptr;
  if (!font || !icon || !canvas)
    return false;
  il2cpp::GcHandle root;
  auto*            layer = unity::CreateUiObject("NgoWarEnemiesLayer", canvas, root);
  if (!layer)
    return false;
  layer->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  layer->SetAsLastSibling();
  auto* glow = WarEnemiesImage("NgoWarEnemies", layer, kWarEnemiesGlow, nullptr);
  auto* edge = glow ? WarEnemiesImage("NgoWarEnemiesEdge", glow->transform(), kWarEnemiesRed, nullptr) : nullptr;
  auto* back = edge ? WarEnemiesImage("NgoWarEnemiesBack", edge->transform(), kWarEnemiesBack, nullptr) : nullptr;
  auto* mark = edge ? WarEnemiesImage("NgoWarEnemiesIcon", edge->transform(), {1, 1, 1, 1}, icon) : nullptr;
  auto* top  = edge ? WarEnemiesText("NgoWarEnemiesTop", edge->transform(), font, 10, 52, 46) : nullptr;
  auto* low  = edge ? WarEnemiesText("NgoWarEnemiesLow", edge->transform(), font, 62, 32, 26) : nullptr;
  if (!glow || !edge || !back || !mark || !top || !low) {
    unity::Destroy(layer->gameObject());
    return false;
  }
  auto* strip = glow->transform()->As<unity::RectTransform>();
  strip->Place({0.5f, 1}, {0.5f, 1}, {0, 1}, {600, kWarEnemiesHeight + 16}, {kWarEnemiesLeft, -kWarEnemiesTop});
  strip->SetLocalScale({kWarEnemiesScale, kWarEnemiesScale, 1});
  edge->transform()->As<unity::RectTransform>()->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-16, -16}, {0, 0});
  back->transform()->As<unity::RectTransform>()->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-6, -6}, {0, 0});
  mark->transform()->As<unity::RectTransform>()->Place({0, 0.5f}, {0, 0.5f}, {0, 0.5f},
                                                       {kWarEnemiesIcon, kWarEnemiesIcon}, {10, 0});
  low->SetColor(kWarEnemiesSmall);
  layer->gameObject()->SetActive(true);
  war_enemies_root  = std::move(root);
  war_enemies_top   = il2cpp::GcHandle::Strong(top);
  war_enemies_low   = il2cpp::GcHandle::Strong(low);
  war_enemies_label = il2cpp::GcHandle::Weak(label);
  const auto area = layer->rect();
  WarEnemiesLog("strip built at the top of the HUD canvas '{}' (layer {:.0f} x {:.0f})", canvas->gameObject()->Name(),
                area.width, area.height);
  return true;
}

// Shows `top` and `low` in the strip, sized to the longer line.
void WarEnemiesShow(unity::Component* label, const std::string& top, const std::string& low)
{
  auto* layer = war_enemies_root.Get<unity::GameObject>();
  if (war_enemies_label.Get<unity::Component>() != label || !unity::Alive(layer)) {
    if (!WarEnemiesBuild(label))
      return;
    layer = war_enemies_root.Get<unity::GameObject>();
  }
  auto*      top_text = war_enemies_top.Get<unity::TMP_Text>();
  auto*      low_text = war_enemies_low.Get<unity::TMP_Text>();
  const auto shown    = top + "\n" + low;
  if (!unity::Alive(layer) || !unity::Alive(top_text) || !unity::Alive(low_text))
    return;
  if (war_enemies_shown == shown)
    return;
  // Over what the game added to its HUD since.
  layer->SetActive(true);
  if (auto* rect = layer->transform()->As<unity::RectTransform>())
    rect->SetAsLastSibling();
  war_enemies_shown = shown;
  top_text->SetText(top);
  low_text->SetText(low);
  const auto width = std::max(top_text->preferredWidth(), low_text->preferredWidth());
  auto*      glow  = top_text->transform()->parent()->parent();
  if (auto* rect = glow ? glow->As<unity::RectTransform>() : nullptr)
    rect->SetSizeDelta({width + kWarEnemiesIcon + 64, kWarEnemiesHeight + 16});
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

// The players looked for who are in `system` (named `name`): their ships there and their stations, as far as the
// profiles came.
std::vector<war_fleets::Watched> WarEnemiesWatched(uint64_t system, const std::string& name)
{
  std::vector<war_fleets::Watched> found;
  const auto                       wanted = war_mode::ParseList(Config::Get().ui.war_watch_players, false);
  if (wanted.empty())
    return found;
  const auto entry = [&](const std::string& player) -> war_fleets::Watched* {
    const auto same = [&](const auto& want) { return war_mode::SameEntry(want, player); };
    if (player.empty() || !std::ranges::any_of(wanted, same))
      return nullptr;
    const auto at = std::ranges::find_if(found, [&](const auto& watched) { return watched.name == player; });
    return at != found.end() ? &*at : &found.emplace_back(war_fleets::Watched{player});
  };
  for (const auto& [id, fleet] : war_enemies_state.fleets)
    if (fleet.system == system)
      if (auto* watched = entry(WarUserName(fleet.user))) {
        ++watched->ships;
        watched->seen = std::max(watched->seen, fleet.seen);
      }
  for (const auto& station : WarSystems().stations)
    if (station.system == name)
      if (auto* watched = entry(station.name)) {
        watched->station = true;
        watched->seen    = std::max(watched->seen, station.seen);
      }
  return found;
}

// The player fleets the system view shows now, from the game's fleet widgets; none when it shows no fleet at all
// (the view is still loading, or the system is empty: then the fleet list counts).
std::optional<std::vector<war_fleets::Fleet>> WarEnemiesLive(uint64_t system, int64_t now)
{
  std::vector<war_fleets::Fleet> live;
  int                            widgets = 0;
  for (auto* widget : unity::Instances<NavigationFleetWidget>()) {
    if (!unity::Alive(widget) || !widget->isActiveAndEnabled())
      continue;
    auto* fleet = widget->Context();
    if (!fleet)
      continue;
    ++widgets;
    if (fleet->FleetType() != DeployedFleetType::Player)
      continue;
    const auto user = il2cpp::ToUtf8(fleet->UserId());
    if (user.empty())
      continue;
    const bool mining = fleet->IsMining() || static_cast<uint64_t>(fleet->CurrentState()) == war_fleets::kMiningState;
    live.push_back({static_cast<uint64_t>(fleet->Id()), user, system, mining, now});
  }
  if (widgets == 0)
    return std::nullopt;
  return live;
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
  const auto hud    = WarModeCurrentSystem();
  if (system != war_enemies_system && system != 0)
    WarEnemiesLog("system view of '{}': system {}", hud, system);
  if (system != 0 && !hud.empty() && war_enemies_names.size() < 2000)
    war_enemies_names[static_cast<uint64_t>(system)] = hud;
  war_enemies_system = system;
  if (!label || system == 0) {
    WarEnemiesHide();
    return;
  }
  const auto now  = WarEnemiesNow();
  const auto live = WarEnemiesLive(static_cast<uint64_t>(system), now);
  if (live)
    war_fleets::Live(war_enemies_state, static_cast<uint64_t>(system), *live);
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
  const auto watched = WarEnemiesWatched(static_cast<uint64_t>(system), hud);
  const auto found   = war_fleets::WatchedText(watched);
  if (found != war_enemies_found) {
    war_enemies_found = found;
    if (!found.empty())
      WarEnemiesLog("players looked for in '{}': {}", hud, found);
  }
  // Once the enemy ships left, the strip stays a minute with when they were seen last.
  const bool grace = count.tags.empty() && war_enemies_last_system == static_cast<uint64_t>(system)
                     && !war_enemies_last_ships.empty() && now - war_enemies_last_at < war_fleets::kGraceSeconds;
  if (count.tags.empty() && !war_enemies_said.empty())
    WarEnemiesLog("no enemy ships in '{}' now", hud);
  if (count.tags.empty())
    war_enemies_said.clear();
  if (count.tags.empty() && watched.empty() && !grace) {
    WarEnemiesHide();
    return;
  }
  int64_t seen = count.seen;
  for (const auto& player : watched)
    seen = std::max(seen, player.seen);
  const auto  age  = live ? std::string("live") : war_fleets::AgeText(seen, now);
  const auto  with = [&](const std::string& tail) {
    return found.empty() ? tail : "Gesucht: " + found + "  ·  " + tail;
  };
  std::string top;
  std::string low;
  if (!count.tags.empty()) {
    const auto ships = war_fleets::ShipsText(count);
    war_enemies_last_ships  = ships;
    war_enemies_last_system = static_cast<uint64_t>(system);
    war_enemies_last_at     = now;
    top                     = "<b><color=#FF3B30>FEIND IM SYSTEM</color>  ·  " + ships + "</b>";
    low                     = with(age);
    if (war_enemies_said != ships) {
      war_enemies_said = ships;
      WarEnemiesLog("'{}': {} ({})", hud, ships, age);
    }
  } else if (grace) {
    top = "<b><color=#FF3B30>FEIND IM SYSTEM</color>  ·  " + war_enemies_last_ships + "</b>";
    low = with(war_fleets::GoneText(war_enemies_last_at, now));
  } else {
    top = "<b><color=#FF3B30>GESUCHT</color>  ·  " + found + "</b>";
    low = age;
  }
  WarEnemiesShow(label, top, low);
}

void ResetWarEnemies()
{
  WarEnemiesDestroy();
  war_enemies_system = 0;
  war_enemies_last_ships.clear();
}

bool InstallWarEnemies()
{
  // The fleet widgets of the system view, for the live count.
  unity::Track<NavigationFleetWidget>();
  return true;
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

const Feature kWarEnemies{"WarEnemies", nullptr, InstallWarEnemies, WarEnemiesFrame, ResetWarEnemies};

std::string WarWatchedSeen(std::string_view name)
{
  std::string ship;
  int64_t     newest = 0;
  for (const auto& [user, sighting] : war_enemies_state.last)
    if (sighting.seen > newest && war_mode::SameEntry(WarUserName(user), name)) {
      newest           = sighting.seen;
      const auto at    = war_enemies_names.find(sighting.system);
      const auto where = at != war_enemies_names.end() ? at->second : std::string("unbekanntem System");
      ship = std::format("Schiff in {}, {}", where, war_fleets::AgeText(sighting.seen, WarEnemiesNow()));
    }
  std::string station;
  for (const auto& entry : WarSystems().stations)
    if (!entry.name.empty() && war_mode::SameEntry(entry.name, name))
      station = "Station in " + entry.system;
  if (ship.empty() || station.empty())
    return ship + station;
  return ship + "  ·  " + station;
}
