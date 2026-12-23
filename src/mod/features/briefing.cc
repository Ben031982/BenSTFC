// [ngo] briefing: the card "Lagebericht" in the station, system and galaxy views once the player was away for half an
// hour or more: attacks on the station and ships lost meanwhile, what can be done now, and what ends soon
// (briefing.h). It fills in what the game knows later, such as events and daily chests, drops what is done, and stays
// until its X is clicked. "Zeigen" selects a ship and flies the camera to it, as two clicks in the fleet bar do. It
// only reads what other features read anyway; when the player was last here is kept in community_patch_briefing.toml.
// The NGO settings open it at any time. German text.

#include "features/briefing.h"

#include "config.h"
#include "features/features.h"
#include "features/overlay_host.h"
#include "file.h"

#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <toml++/toml.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
using BriefingClock = std::chrono::steady_clock;

constexpr std::string_view kBriefingFile = "community_patch_briefing.toml";
// After the view is up: the first look, then how often, also with the card open, how much later the game answers for
// events, daily chests and buffs, and how long there may be nothing to say before the card is given up.
constexpr auto kBriefingFirst  = std::chrono::seconds(8);
constexpr auto kBriefingPeriod = std::chrono::seconds(5);
constexpr auto kBriefingOpen   = std::chrono::seconds(15);
constexpr auto kBriefingLate   = std::chrono::seconds(30);
constexpr auto kBriefingGiveUp = std::chrono::minutes(3);
constexpr auto kBriefingLocate = std::chrono::milliseconds(150);

// When the player was last here, as the file and then the running game know it.
bool        briefing_loaded = false;
std::time_t briefing_seen   = 0;
std::time_t briefing_saved  = 0;
// The absence the card tells of.
std::time_t briefing_since = 0;
std::time_t briefing_back  = 0;

// Waiting for something to say; open; opened by hand, so shown without anything to say too.
bool                      briefing_waiting = false;
bool                      briefing_open    = false;
bool                      briefing_asked   = false;
BriefingClock::time_point briefing_view_since{};
BriefingClock::time_point briefing_read{};
bool                      briefing_mouse = false;
// The ship to fly to once its selection went through.
int32_t                   briefing_locate = 0;
BriefingClock::time_point briefing_locate_at{};

std::vector<briefing::Part> briefing_parts;

struct BriefingControl {
  il2cpp::GcHandle rect;
  // A ship's number in the fleet bar, or 0 to close.
  int32_t ship = 0;
};
// Never destroyed: freeing a GC handle in a static destructor can run after the runtime has shut down.
auto& briefing_panel    = *new il2cpp::GcHandle;
auto& briefing_controls = *new std::vector<BriefingControl>;

constexpr float kBriefingWidth  = 600;
constexpr float kBriefingEdge   = 22;
constexpr float kBriefingRow    = 34;
constexpr float kBriefingText   = 18;
constexpr float kBriefingButton = 84;
// At the right side, level with the fleet bar's list; left of that when it is on the right too.
constexpr float kBriefingTop    = 0.62f;
constexpr float kBriefingMargin = 32;
constexpr float kBriefingGap    = 16;

constexpr unity::Color kBriefingBack{0.04f, 0.07f, 0.12f, 0.96f};
constexpr unity::Color kBriefingWhite{0.89f, 0.93f, 0.96f, 1};
constexpr unity::Color kBriefingGrey{0.56f, 0.64f, 0.72f, 1};
constexpr unity::Color kBriefingAmber{1, 0.78f, 0.34f, 1};
constexpr unity::Color kBriefingRed{1, 0.42f, 0.42f, 1};
constexpr unity::Color kBriefingBlue{0.42f, 0.66f, 1, 1};
constexpr unity::Color kBriefingLine{0.11f, 0.17f, 0.26f, 1};
constexpr unity::Color kBriefingPress{0.12f, 0.25f, 0.42f, 1};

// --- When the player was last here ---

void BriefingLoad()
{
  briefing_loaded      = true;
  const auto      path = File::Path(kBriefingFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return;
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name = path.u8string();
    const auto file = toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
    briefing_seen   = static_cast<std::time_t>(file["last_seen"].value_or(int64_t{0}));
  } catch (const std::exception& exception) {
    spdlog::warn("[Briefing] could not read {}: {}", kBriefingFile, exception.what());
  }
}

void BriefingSave(std::time_t now)
{
  briefing_saved       = now;
  const auto path      = File::Path(kBriefingFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << "# Wann du zuletzt gespielt hast, für den Lagebericht (NGO-Mod), nur auf diesem PC.\n"
         << "# Die Mod schreibt diese Datei selbst.\nlast_seen = " << static_cast<int64_t>(now) << "\n";
    file.close();
    if (!file) {
      spdlog::warn("[Briefing] could not write {}", kBriefingFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[Briefing] could not replace {}: {}", kBriefingFile, error.message());
}

// Notes that the player is here, and starts a card when they were away. The computer asleep with the game open counts
// as away too: the frames stop. Also while switched off, so the time is right once it is switched on.
void BriefingSeen(std::time_t now)
{
  if (!briefing_loaded)
    BriefingLoad();
  if (briefing_back == 0 || briefing::Returned(briefing_seen, now)) {
    briefing_since   = briefing_seen;
    briefing_back    = now;
    briefing_waiting = Config::Get().ui.briefing && briefing::Returned(briefing_seen, now);
    const auto away = briefing_seen == 0 ? int64_t{-1} : static_cast<int64_t>(now - briefing_seen);
    spdlog::info("[Briefing] last here {} s ago{}", away, briefing_waiting ? ", a card is due" : "");
  }
  briefing_seen = now;
  if (now - briefing_saved >= 60 || now < briefing_saved)
    BriefingSave(now);
}

// --- What to say ---

briefing::Data BriefingRead(std::time_t now)
{
  briefing::Data data{.since = briefing_since, .back = briefing_back};
  if (briefing_since != 0)
    data.fights = BriefingFights(briefing_since);
  data.ships       = BriefingShips();
  data.shield      = BriefingShield();
  data.free_chests = BriefingFreeChests();
  if (BriefingClock::now() - briefing_view_since >= kBriefingLate) {
    data.chests = BriefingChests(now);
    data.buffs  = BriefingBuffs(now);
    data.events = BriefingEvents();
  }
  return data;
}

// --- The card ---

unity::RectTransform* BriefingBox(unity::Transform* parent, float x, float y, float w, float h, unity::Color color,
                                  bool raycast = false)
{
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject("NgoBriefingBox", parent, handle);
  if (!rect)
    return nullptr;
  rect->Place({0, 1}, {0, 1}, {0, 1}, {w, h}, {x, -y});
  if (auto* image = rect->gameObject()->AddComponent<unity::Image>()) {
    image->SetColor(color);
    image->SetRaycastTarget(raycast);
  }
  rect->gameObject()->SetActive(true);
  return rect;
}

void BriefingLabel(unity::Transform* parent, il2cpp::Object* font, float x, float y, float w, float h,
                   std::string_view text, float size, unity::Color color,
                   unity::TMP_Text::Alignment alignment = unity::TMP_Text::Alignment::Left)
{
  il2cpp::GcHandle handle;
  auto*            rect  = unity::CreateUiObject("NgoBriefingText", parent, handle);
  auto*            label = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!label)
    return;
  rect->Place({0, 1}, {0, 1}, {0, 1}, {w, h}, {x, -y});
  label->SetFont(font);
  label->SetFontSize(size);
  label->SetColor(color);
  label->SetAlignment(alignment);
  label->SetRaycastTarget(false);
  label->SetEnableWordWrapping(false);
  label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
  // Buff and event names are the game's; none of the card's own texts needs tags.
  label->SetRichText(false);
  label->SetText(text);
  rect->gameObject()->SetActive(true);
}

void BriefingButton(unity::Transform* parent, il2cpp::Object* font, float x, float y, float w, float h,
                    std::string_view text, int32_t ship)
{
  auto* rect = BriefingBox(parent, x, y, w, h, kBriefingPress, true);
  if (!rect)
    return;
  BriefingLabel(rect, font, 0, 0, w, h, text, kBriefingText * 0.85f, kBriefingWhite,
                unity::TMP_Text::Alignment::Center);
  briefing_controls.push_back({il2cpp::GcHandle::Strong(rect), ship});
}

void BriefingDestroy()
{
  if (auto* panel = briefing_panel.Get<unity::RectTransform>(); unity::Alive(panel))
    if (auto* object = panel->gameObject()) {
      object->SetActive(false);
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);
    }
  briefing_panel = il2cpp::GcHandle();
  briefing_controls.clear();
}

// Builds the card. False while the HUD's font is not up yet.
bool BriefingBuild(const overlay_host::Host& host, const briefing::Data& data)
{
  auto* font = overlay_host::Font(host);
  if (!font)
    return false;
  BriefingDestroy();
  il2cpp::GcHandle root;
  auto*            panel = unity::CreateUiObject("CommunityMod_Briefing", host.parent, root);
  auto*            image = panel ? panel->gameObject()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return false;
  image->SetColor(kBriefingBack);
  // Takes the clicks, so the view under the card does not.
  image->SetRaycastTarget(true);
  briefing_panel = il2cpp::GcHandle::Strong(panel);

  using Alignment   = unity::TMP_Text::Alignment;
  const float width = kBriefingWidth - 2 * kBriefingEdge;
  const float end   = kBriefingEdge + width;
  BriefingLabel(panel, font, kBriefingEdge, 16, width - 40, 30, "Lagebericht", 25, kBriefingWhite);
  BriefingButton(panel, font, end - 32, 14, 32, 32, "X", 0);
  BriefingLabel(panel, font, kBriefingEdge, 48, width, 22, briefing::Greeting(data), kBriefingText * 0.85f,
                kBriefingGrey);
  float y = 78;
  for (const auto& part : briefing_parts) {
    BriefingLabel(panel, font, kBriefingEdge, y, width, 26, part.title, kBriefingText * 0.95f, kBriefingAmber);
    y += 28;
    for (const auto& line : part.lines) {
      const auto  dot  = line.tone == briefing::Tone::kBad    ? kBriefingRed
                         : line.tone == briefing::Tone::kSoon ? kBriefingAmber
                                                              : kBriefingBlue;
      // "zuletzt Mo 21.12. 04:12 Uhr" is the longest, beside a short text.
      const float side = line.ship > 0            ? kBriefingButton
                         : line.side.empty()      ? 0.0f
                         : line.side.size() <= 20 ? 160.0f
                                                  : 230.0f;
      BriefingBox(panel, kBriefingEdge, y + kBriefingRow / 2 - 4, 8, 8, dot);
      BriefingLabel(panel, font, kBriefingEdge + 20, y, width - 30 - side, kBriefingRow, line.text, kBriefingText,
                    kBriefingWhite);
      if (line.ship > 0)
        BriefingButton(panel, font, end - side, y + 4, side, kBriefingRow - 8, "Zeigen", line.ship);
      else if (!line.side.empty())
        BriefingLabel(panel, font, end - side, y, side, kBriefingRow, line.side, kBriefingText * 0.9f,
                      line.urgent                              ? kBriefingRed
                      : line.tone == briefing::Tone::kSoon ? kBriefingAmber
                                                               : kBriefingGrey,
                      Alignment::Right);
      y += kBriefingRow;
      BriefingBox(panel, kBriefingEdge, y - 1, width, 1, kBriefingLine);
    }
    y += 10;
  }
  if (briefing_parts.empty()) {
    BriefingLabel(panel, font, kBriefingEdge, y, width, kBriefingRow, "Alles erledigt, nichts läuft bald ab.",
                  kBriefingText, kBriefingWhite);
    y += kBriefingRow + 10;
  }
  const float edge = std::max(BriefingRightEdge() + kBriefingGap, kBriefingMargin);
  panel->Place({1, kBriefingTop}, {1, kBriefingTop}, {1, 1}, {kBriefingWidth, y + 8}, {-edge, 0});
  panel->gameObject()->SetActive(true);
  return true;
}

void BriefingClose()
{
  BriefingDestroy();
  briefing_open    = false;
  briefing_asked   = false;
  briefing_waiting = false;
  briefing_parts.clear();
}

// Reads anew and builds the card when it says something else or the view changed.
void BriefingRefresh(const overlay_host::Host& host, bool moved)
{
  const auto now    = std::time(nullptr);
  const auto data   = BriefingRead(now);
  auto       parts  = briefing::Parts(data, now);
  const bool open   = briefing_asked || briefing::Worth(parts);
  const bool change = moved || !briefing_open || parts != briefing_parts;
  if (!briefing_open && !open) {
    if (BriefingClock::now() - briefing_view_since >= kBriefingGiveUp) {
      briefing_waiting = false;
      spdlog::info("[Briefing] nothing to say");
    }
    return;
  }
  if (!change)
    return;
  // Logged when it opens and when lines come or go, not for every minute less.
  const auto count = [](const std::vector<briefing::Part>& of) {
    size_t lines = 0;
    for (const auto& part : of)
      lines += part.lines.size();
    return lines;
  };
  const bool log = !briefing_open || count(parts) != count(briefing_parts);
  briefing_parts = std::move(parts);
  if (!BriefingBuild(host, data))
    return;
  if (log) {
    std::string text;
    for (const auto& part : briefing_parts)
      for (const auto& line : part.lines)
        text += "\n  " + line.text + (line.side.empty() ? "" : " | " + line.side);
    spdlog::info("[Briefing] card {}{}:{}", briefing_open ? "changed" : "shown", briefing_asked ? " by hand" : "",
                 text.empty() ? " nothing" : text);
  }
  briefing_open    = true;
  briefing_waiting = false;
}

void BriefingClicks()
{
  const bool down  = unity::Input::GetMouseButton(0);
  const bool click = down && !briefing_mouse;
  briefing_mouse   = down;
  if (!click || !briefing_open)
    return;
  auto* panel  = briefing_panel.Get<unity::RectTransform>();
  auto* object = unity::Alive(panel) ? panel->gameObject() : nullptr;
  if (!object || !object->activeInHierarchy())
    return;
  for (const auto& control : briefing_controls) {
    auto* rect = control.rect.Get<unity::RectTransform>();
    if (!unity::Alive(rect) || !MouseOver(rect))
      continue;
    if (control.ship == 0) {
      BriefingClose();
      spdlog::info("[Briefing] card closed");
    } else if (SelectFleetBarShip(control.ship - 1)) {
      briefing_locate    = control.ship;
      briefing_locate_at = BriefingClock::now() + kBriefingLocate;
    }
    return;
  }
}

void BriefingFrame()
{
  static Throttle seen(std::chrono::seconds(10));
  const auto      now = BriefingClock::now();
  if (seen.Due()) {
    BriefingSeen(std::time(nullptr));
    if (briefing_view_since == BriefingClock::time_point{} && overlay_host::Find().parent)
      briefing_view_since = now;
  }
  if (briefing_locate > 0 && now >= briefing_locate_at)
    SelectFleetBarShip(std::exchange(briefing_locate, 0) - 1);
  if (!briefing_waiting && !briefing_open && !briefing_asked)
    return;
  // Switched off while it was up; one opened by hand stays.
  if (!Config::Get().ui.briefing && !briefing_asked) {
    BriefingClose();
    return;
  }

  // The NGO settings lie over the card and take the clicks.
  auto*      panel   = briefing_panel.Get<unity::RectTransform>();
  auto*      object  = unity::Alive(panel) ? panel->gameObject() : nullptr;
  const bool covered = SettingsPanelOpen() || AlphaWindowOpen() || ModOverlaysHiddenAt() != 0;
  if (object && object->activeSelf() == covered)
    object->SetActive(!covered);
  if (covered) {
    briefing_mouse = unity::Input::GetMouseButton(0);
    return;
  }
  const auto host = overlay_host::Find();
  if (!host.parent) {
    briefing_mouse = unity::Input::GetMouseButton(0);
    return;
  }
  if (briefing_view_since == BriefingClock::time_point{})
    briefing_view_since = now;
  BriefingClicks();
  if (!briefing_waiting && !briefing_open && !briefing_asked)
    return;
  if (!briefing_asked && now - briefing_view_since < kBriefingFirst)
    return;
  const bool moved = briefing_open && (!object || panel->parent() != host.parent);
  if (!moved && now - briefing_read < (briefing_open ? kBriefingOpen : kBriefingPeriod))
    return;
  briefing_read = now;
  BriefingRefresh(host, moved);
}

// The game reloads, perhaps for another account: the card's numbers are the old one's. One not closed yet comes back
// with new ones, as the game also reloads when the computer wakes up.
void ResetBriefing()
{
  const bool again = briefing_waiting || (briefing_open && !briefing_asked);
  BriefingClose();
  briefing_waiting    = again;
  briefing_panel      = il2cpp::GcHandle();
  briefing_view_since = {};
  briefing_locate     = 0;
}
} // namespace

void OpenBriefing()
{
  briefing_asked = true;
  briefing_read  = {};
  if (briefing_open)
    BriefingDestroy();
  briefing_open = false;
}

const Feature kBriefing{"Briefing", nullptr, nullptr, BriefingFrame, ResetBriefing};
