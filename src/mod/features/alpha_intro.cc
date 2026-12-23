// [ngo] alpha intro (-Dalpha only): the tour that comes over the station, system or galaxy view at an alpha's first
// start. It greets the player by name, says what changed since the last alpha, lists the features and where they are,
// shows the new ones page by page and says how to report an error (alpha_intro.h). community_patch_alpha_intro.toml
// keeps it from coming again; the file is written as soon as the tour is up. The pictures are assets/alpha/*.png, with
// made-up names and numbers.

#include "features/alpha_intro.h"

#include "config.h"
#include "features/alpha_window.h"
#include "features/announcements.h"
#include "features/features.h"
#include "features/overlay_host.h"
#include "file.h"

#include "game/server.h"
#include "game/ui.h"

// Generated into the Zig build cache from assets/alpha.
#include "embedded_alpha_advisor_image.h"
#include "embedded_alpha_bridge_image.h"
#include "embedded_alpha_briefing_image.h"
#include "embedded_alpha_crew_image.h"
#include "embedded_alpha_holodeck_image.h"
#include "embedded_alpha_logbook_image.h"
#include "embedded_alpha_logo_image.h"
#include "embedded_alpha_summary_image.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using namespace alpha_window;

using AlphaClock = std::chrono::steady_clock;

constexpr std::string_view kAlphaIntroFile = "community_patch_alpha_intro.toml";
// After the view is up: before the tour comes, and how long it waits for the player's name.
constexpr auto kAlphaIntroFirst = std::chrono::seconds(4);
constexpr auto kAlphaIntroName  = std::chrono::seconds(12);

struct AlphaControl {
  il2cpp::GcHandle rect;
  // Pages to turn; 0 closes.
  int32_t turn = 0;
};

bool                   alpha_intro_checked = false;
bool                   alpha_intro_due     = false;
bool                   alpha_intro_open    = false;
bool                   alpha_intro_mouse   = false;
int32_t                alpha_intro_page    = 0;
AlphaClock::time_point alpha_intro_since{};
// Never destroyed: freeing a GC handle in a static destructor can run after the runtime has shut down.
auto& alpha_intro_player   = *new std::string;
auto& alpha_intro_panel    = *new il2cpp::GcHandle;
auto& alpha_intro_controls = *new std::vector<AlphaControl>;

constexpr float kAlphaWidth  = 1360;
constexpr float kAlphaHeight = 760;
constexpr float kAlphaEdge   = 40;
constexpr float kAlphaInner  = kAlphaWidth - 2 * kAlphaEdge;
// --- Shown once ---

bool AlphaIntroShown()
{
  std::ifstream     file(File::Path(kAlphaIntroFile), std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  return text.contains("\"" + std::string(alpha_intro::kRelease) + "\"");
}

void AlphaIntroKeep()
{
  std::ofstream file(File::Path(kAlphaIntroFile), std::ios::binary | std::ios::trunc);
  file << alpha_intro::ShownFile();
  file.close();
  if (!file)
    spdlog::warn("[AlphaIntro] could not write {}; the tour comes again at the next start", kAlphaIntroFile);
}

// --- The window ---

struct AlphaBuilder : AlphaPainter {
  void Button(float x, float y, float w, float h, std::string_view text, unity::Color color, int32_t turn)
  {
    auto* rect = Box(x, y, w, h, color, true);
    if (!rect)
      return;
    Text(0, 0, w, h, text, kAlphaText, kAlphaWhite, AlphaAlign::Center, false, rect);
    alpha_intro_controls.push_back({il2cpp::GcHandle::Strong(rect), turn});
  }

  // Rows of two columns of `width`, `split` to the left; returns where the longer one ends.
  float Rows(float y, std::span<const alpha_intro::Row> rows, size_t split, unity::Color side)
  {
    constexpr float kWidth = (kAlphaInner - 46) / 2;
    constexpr float kRow   = 42;
    for (size_t i = 0; i < rows.size(); ++i) {
      const bool  left = i < split;
      const float x    = left ? kAlphaEdge : kAlphaEdge + kWidth + 46;
      const float top  = y + kRow * static_cast<float>(left ? i : i - split);
      Box(x, top, kWidth, 1, kAlphaLine);
      Text(x, top, kWidth, kRow, rows[i].what, kAlphaText, kAlphaWhite);
      if (rows[i].beta) {
        Box(x + 156, top + 10, 56, 22, kAlphaBeta);
        Text(x + 156, top + 10, 56, 22, "Beta", 14, kAlphaAmber, AlphaAlign::Center);
      }
      Text(x, top, kWidth, kRow, rows[i].where, 17, side, AlphaAlign::Right);
    }
    return y + kRow * static_cast<float>(std::max(split, rows.size() - split));
  }
};

unity::Sprite* AlphaPicture(alpha_intro::Picture picture)
{
  // Never destroyed, as above; each is decoded when its page first shows.
  static auto& images = *new std::array<unity::ImageAsset, 7>;
  const auto   load   = [](unity::ImageAsset& image, const unsigned char* data, size_t size) {
    return image.Load(data, size, true) ? image.Sprite() : nullptr;
  };
  switch (picture) {
  case alpha_intro::Picture::kSummary:
    return load(images[0], g_embeddedAlphaSummaryImage, g_embeddedAlphaSummaryImage_SIZE);
  case alpha_intro::Picture::kAdvisor:
    return load(images[1], g_embeddedAlphaAdvisorImage, g_embeddedAlphaAdvisorImage_SIZE);
  case alpha_intro::Picture::kHolodeck:
    return load(images[2], g_embeddedAlphaHolodeckImage, g_embeddedAlphaHolodeckImage_SIZE);
  case alpha_intro::Picture::kBriefing:
    return load(images[3], g_embeddedAlphaBriefingImage, g_embeddedAlphaBriefingImage_SIZE);
  case alpha_intro::Picture::kLogbook:
    return load(images[4], g_embeddedAlphaLogbookImage, g_embeddedAlphaLogbookImage_SIZE);
  case alpha_intro::Picture::kCrew:
    return load(images[5], g_embeddedAlphaCrewImage, g_embeddedAlphaCrewImage_SIZE);
  case alpha_intro::Picture::kBridge:
    return load(images[6], g_embeddedAlphaBridgeImage, g_embeddedAlphaBridgeImage_SIZE);
  case alpha_intro::Picture::kNone:
    break;
  }
  return nullptr;
}

unity::Sprite* AlphaLogo()
{
  static auto& logo = *new unity::ImageAsset;
  return logo.Load(g_embeddedAlphaLogoImage, g_embeddedAlphaLogoImage_SIZE, true) ? logo.Sprite() : nullptr;
}

void AlphaWelcome(AlphaBuilder& b)
{
  b.Picture((kAlphaWidth - 420) / 2, 46, 420, 280, AlphaLogo());
  const auto name = alpha_intro_player.empty()
                        ? std::string()
                        : " <color=#FFC75A>" + announcements::detail::NoParse(alpha_intro_player) + "</color>";
  b.Text(kAlphaEdge, 350, kAlphaInner, 56, "<b>Willkommen an Bord, Kommandant" + name + "!</b>", 40, kAlphaWhite,
         AlphaAlign::Center);
  b.Text(kAlphaEdge, 412, kAlphaInner, 36, "NGO Community Mod · " + std::string(alpha_intro::kName), 24, kAlphaWhite,
         AlphaAlign::Center);
  b.Text(kAlphaEdge, 474, kAlphaInner, 110, alpha_intro::kThanks, 21, kAlphaGrey, AlphaAlign::Center);
}

void AlphaTitle(AlphaBuilder& b, std::string_view title, std::string_view text)
{
  b.Text(kAlphaEdge, 24, kAlphaInner - 60, 46, "<b>" + std::string(title) + "</b>", 34, kAlphaWhite);
  b.Text(kAlphaEdge, 72, kAlphaInner, 28, text, kAlphaText, kAlphaGrey);
}

void AlphaChanges(AlphaBuilder& b)
{
  AlphaTitle(b, "Neu in diesem Update", "Das hat sich seit der ersten Alpha geändert");
  constexpr float kHigh = 136;
  float           y     = 126;
  for (const auto& change : alpha_intro::kChanges) {
    b.Box(kAlphaEdge, y, kAlphaInner, kHigh, kAlphaField);
    b.Box(kAlphaEdge, y, 5, kHigh, change.fresh ? kAlphaGreen : kAlphaAmber);
    b.Text(kAlphaEdge + 26, y, 300, kHigh, "<b>" + std::string(change.what) + "</b>", 24, kAlphaWhite);
    b.Text(kAlphaEdge + 330, y, 150, kHigh, change.fresh ? "Neu" : "Verbessert", 21,
           change.fresh ? kAlphaGreen : kAlphaAmber);
    b.Text(kAlphaEdge + 490, y, kAlphaInner - 490 - 26, kHigh, change.text, 20, kAlphaWhite, AlphaAlign::Left, true);
    y += kHigh + 16;
  }
  b.Text(kAlphaEdge, y + 8, kAlphaInner, 30, alpha_intro::kChangesTest, 20, kAlphaGrey);
}

void AlphaOverview(AlphaBuilder& b)
{
  AlphaTitle(b, "Das steckt drin", "Funktion und wo du sie findest");
  b.Text(kAlphaEdge, 118, kAlphaInner, 30, "Neu in Release 3", 21, kAlphaAmber);
  const float end = b.Rows(154, alpha_intro::kNew, (alpha_intro::kNew.size() + 1) / 2, kAlphaGrey);
  b.Text(kAlphaEdge, end + 22, kAlphaInner, 30, "Schon länger dabei", 21, kAlphaAmber);
  b.Rows(end + 58, alpha_intro::kKnown, alpha_intro::kKnown.size() / 2, kAlphaGrey);
}

void AlphaFeature(AlphaBuilder& b, const alpha_intro::Page& page)
{
  AlphaTitle(b, page.title, page.text);
  b.Picture(kAlphaEdge, 122, 880, 500, AlphaPicture(page.picture));
  constexpr float kSide = kAlphaEdge + 880 + 30;
  constexpr float kWide = kAlphaWidth - kAlphaEdge - kSide;
  b.Text(kSide, 122, kWide, 30, "Hier findest du es", 21, kAlphaAmber);
  b.Text(kSide, 160, kWide, 230, page.find, kAlphaText, kAlphaWhite, AlphaAlign::TopLeft, true);
  b.Text(kSide, 408, kWide, 30, "Bitte teste", 21, kAlphaAmber);
  b.Text(kSide, 446, kWide, 176, page.test, kAlphaText, kAlphaGrey, AlphaAlign::TopLeft, true);
}

void AlphaErrors(AlphaBuilder& b)
{
  AlphaTitle(b, "Fehler gefunden?", "So hilfst du uns am meisten.");
  b.Text(kAlphaEdge, 118, kAlphaInner, 30, "In drei Schritten", 21, kAlphaAmber);
  float y = 156;
  for (const auto step : alpha_intro::kSteps) {
    b.Text(kAlphaEdge, y, kAlphaInner, 36, step, 22, kAlphaWhite);
    y += 40;
  }
  b.Text(kAlphaEdge, y + 20, kAlphaInner, 30, "Was im Fehlerbericht steckt", 21, kAlphaAmber);
  const float inside = b.Rows(y + 58, alpha_intro::kInside, alpha_intro::kInside.size(), kAlphaAmber);
  std::vector<alpha_intro::Row> outside(alpha_intro::kOutside.begin(), alpha_intro::kOutside.end());
  b.Rows(y + 58, outside, 0, kAlphaGreen);
  b.Text(kAlphaEdge, inside + 20, kAlphaInner, 30,
         "Dieser Rundgang erscheint nur einmal; zum Nachlesen gibt es ihn als PDF. Viel Spaß beim Testen!", kAlphaText,
         kAlphaGrey);
}

void AlphaIntroDestroy()
{
  Remove(alpha_intro_panel);
  alpha_intro_controls.clear();
}

// Builds the open page. False while the HUD's font is not up yet.
bool AlphaIntroBuild(const overlay_host::Host& host)
{
  auto* font = overlay_host::Font(host);
  auto* area = host.parent->As<unity::RectTransform>();
  if (!font || !area)
    return false;
  const auto  space = area->rect();
  const float scale = std::min({1.2f, space.width * 0.94f / kAlphaWidth, space.height * 0.92f / kAlphaHeight});
  if (scale <= 0)
    return false;
  AlphaIntroDestroy();
  il2cpp::GcHandle root;
  auto*            panel = unity::CreateUiObject("CommunityMod_AlphaIntro", host.parent, root);
  auto*            image = panel ? panel->gameObject()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return false;
  image->SetColor(kAlphaBorder);
  // Takes the clicks, so the view under the tour does not.
  image->SetRaycastTarget(true);
  alpha_intro_panel = il2cpp::GcHandle::Strong(panel);

  AlphaBuilder b{{panel, font, scale}};
  b.Box(2, 2, kAlphaWidth - 4, kAlphaHeight - 4, kAlphaBack);
  const bool first = alpha_intro_page == 0;
  const bool last  = alpha_intro_page == alpha_intro::kCount - 1;
  if (first)
    AlphaWelcome(b);
  else if (alpha_intro_page == alpha_intro::kChangesPage)
    AlphaChanges(b);
  else if (alpha_intro_page == alpha_intro::kOverviewPage)
    AlphaOverview(b);
  else if (const auto* page = alpha_intro::FeatureOn(alpha_intro_page))
    AlphaFeature(b, *page);
  else
    AlphaErrors(b);

  constexpr float kFoot = kAlphaHeight - 24 - 46;
  if (first)
    b.Button(kAlphaEdge, kFoot, 172, 46, "Überspringen", kAlphaPress, 0);
  else
    b.Button(kAlphaEdge, kFoot, 172, 46, "Zurück", kAlphaPress, -1);
  b.Button(kAlphaWidth - kAlphaEdge - 172, kFoot, 172, 46, last ? "Los geht's" : "Weiter",
           last ? kAlphaDone : kAlphaPress, last ? 0 : 1);
  if (!first)
    b.Button(kAlphaWidth - kAlphaEdge - 36, 24, 36, 36, "X", kAlphaPress, 0);
  constexpr float kStep = 24;
  float           x     = (kAlphaWidth - kStep * static_cast<float>(alpha_intro::kCount) + kStep - 12) / 2;
  for (int32_t page = 0; page < alpha_intro::kCount; ++page) {
    b.Box(x, kFoot + 17, 12, 12, page == alpha_intro_page ? kAlphaDotOn : kAlphaDot);
    x += kStep;
  }
  panel->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {kAlphaWidth * scale, kAlphaHeight * scale}, {0, 0});
  panel->gameObject()->SetActive(true);
  panel->SetAsLastSibling();
  return true;
}

std::string AlphaPlayerName()
{
  auto* manager = UserProfileManager::Existing();
  auto* profile = manager ? manager->GetLocalUserProfile() : nullptr;
  return profile ? il2cpp::ToUtf8(profile->name()) : std::string();
}

void AlphaIntroClicks(const overlay_host::Host& host)
{
  const bool down   = unity::Input::GetMouseButton(0);
  const bool click  = down && !alpha_intro_mouse;
  alpha_intro_mouse = down;
  if (!click)
    return;
  for (const auto& control : alpha_intro_controls) {
    auto* rect = control.rect.Get<unity::RectTransform>();
    if (!unity::Alive(rect) || !MouseOver(rect))
      continue;
    // Building the next page drops the controls, so nothing of this one is used after it.
    const auto turn = control.turn;
    if (turn == 0) {
      spdlog::info("[AlphaIntro] closed on page {}", alpha_intro_page + 1);
      alpha_intro_open = false;
      AlphaIntroDestroy();
      return;
    }
    alpha_intro_page = alpha_intro::Turn(alpha_intro_page, turn);
    AlphaIntroBuild(host);
    return;
  }
}

void AlphaIntroFrame()
{
  if (!alpha_intro_checked) {
    alpha_intro_checked = true;
    alpha_intro_due     = !AlphaIntroShown();
    spdlog::info("[AlphaIntro] {}", alpha_intro_due ? "first start, the tour is due" : "shown before");
  }
  if (!alpha_intro_due && !alpha_intro_open)
    return;

  // The NGO settings and the error report's window lie over the tour and take the clicks.
  auto*      panel   = alpha_intro_panel.Get<unity::RectTransform>();
  auto*      object  = unity::Alive(panel) ? panel->gameObject() : nullptr;
  const bool covered = SettingsPanelOpen() || AlphaReportOpen();
  if (object && object->activeSelf() == covered)
    object->SetActive(!covered);
  const auto host = covered ? overlay_host::Host{} : overlay_host::Find();
  if (!host.parent) {
    alpha_intro_mouse = unity::Input::GetMouseButton(0);
    return;
  }

  if (alpha_intro_open) {
    // The view changed and took the window with it.
    if (!object || panel->parent() != host.parent)
      AlphaIntroBuild(host);
    else
      AlphaIntroClicks(host);
    return;
  }
  const auto now = AlphaClock::now();
  if (alpha_intro_since == AlphaClock::time_point{})
    alpha_intro_since = now;
  if (now - alpha_intro_since < kAlphaIntroFirst)
    return;
  if (alpha_intro_player.empty() && !Config::Get().ui.streamer_mode) {
    alpha_intro_player = AlphaPlayerName();
    if (alpha_intro_player.empty() && now - alpha_intro_since < kAlphaIntroName)
      return;
  }
  alpha_intro_mouse = unity::Input::GetMouseButton(0);
  if (!AlphaIntroBuild(host))
    return;
  alpha_intro_open = true;
  alpha_intro_due  = false;
  AlphaIntroKeep();
  spdlog::info("[AlphaIntro] shown, {} the player's name", alpha_intro_player.empty() ? "without" : "with");
}

// The game reloads: one still open comes back on its page once the view is up again.
void ResetAlphaIntro()
{
  AlphaIntroDestroy();
  alpha_intro_since = {};
  alpha_intro_player.clear();
  if (alpha_intro_open) {
    alpha_intro_open = false;
    alpha_intro_due  = true;
  }
}
} // namespace

const Feature kAlphaIntro{"AlphaIntro", nullptr, nullptr, AlphaIntroFrame, ResetAlphaIntro};

bool AlphaIntroOpen()
{ return alpha_intro_open; }
