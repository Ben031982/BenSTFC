// The "NGO-Orden" (medals.h): watches the player's ships for mining tours, takes in what the statistics count, keeps
// the best values in community_patch_medals.toml, and shows a card for a few seconds when a medal or level is new
// ([ngo] medal_notice). It runs with the statistics ([ngo] session_stats), whose panel has the tab "Orden". It only
// reads what the game has anyway. German text.

#include "features/medals.h"

#include "config.h"
#include "features/briefing.h"
#include "features/features.h"
#include "features/medal_texture.h"
#include "features/overlay_host.h"
#include "features/session_stats.h"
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
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
using MedalClock = std::chrono::steady_clock;

constexpr std::string_view kMedalFile = "community_patch_medals.toml";
// After the view is up: the first look, once the game has listed its battles and resources; then how often.
constexpr auto kMedalFirst = std::chrono::seconds(45);
constexpr auto kMedalSave  = std::chrono::minutes(1);
// How long the card stays, counted only while it can be seen.
constexpr auto kMedalShown = std::chrono::seconds(14);
// Textures stay over scene changes (HideFlags.DontUnloadUnusedAsset).
constexpr int32_t kMedalKeepLoaded  = 32;
constexpr int32_t kMedalTextureSize = 160;

struct MedalRawImage : il2cpp::Object {
  using Class = il2cpp::Class<"UnityEngine.UI", "UnityEngine.UI", "RawImage">;
};

auto& medal_board = *new medals::Board;
bool  medal_loaded = false;
bool  medal_dirty  = false;
// The file is there but could not be set aside: it is not written over.
bool                   medal_locked = false;
MedalClock::time_point medal_saved{};
MedalClock::time_point medal_view_since{};

// Never destroyed: freeing a GC handle in a static destructor can run after the runtime has shut down.
auto& medal_textures = *new std::map<std::tuple<medals::Icon, int32_t, bool>, il2cpp::GcHandle>;
auto& medal_panel    = *new il2cpp::GcHandle;
auto& medal_close    = *new il2cpp::GcHandle;

// The card: what it says, empty for none, and how long it can still be seen.
medals::News              medal_news;
MedalClock::duration      medal_left{};
MedalClock::time_point    medal_frame{};
bool                      medal_mouse = false;

// --- The file ---

void MedalLoad()
{
  medal_loaded         = true;
  const auto      path = File::Path(kMedalFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return;
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name = path.u8string();
    if (auto board = medals::Board::FromToml(
            toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())))) {
      medal_board = std::move(*board);
      return;
    }
    spdlog::warn("[Medals] {} is not a medal file", kMedalFile);
  } catch (const std::exception& exception) {
    spdlog::warn("[Medals] could not read {}: {}", kMedalFile, exception.what());
  }
  const auto aside = session_stats::SetAside(path, static_cast<int64_t>(std::time(nullptr)));
  medal_locked     = !aside;
  spdlog::warn("[Medals] {}", aside ? "kept it under another name and started anew" : "left it alone; nothing is kept");
}

void MedalSave()
{
  medal_saved = MedalClock::now();
  if (!medal_dirty || medal_locked)
    return;
  const auto path      = File::Path(kMedalFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << "# Deine NGO-Orden (NGO-Mod), nur auf diesem PC: die besten Werte, die Mining-Touren und was dir schon\n"
         << "# gemeldet wurde. Die Mod schreibt diese Datei selbst.\n\n"
         << medal_board.ToToml() << '\n';
    file.close();
    if (!file) {
      spdlog::warn("[Medals] could not write {}", kMedalFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[Medals] could not replace {}: {}", kMedalFile, error.message());
  else
    medal_dirty = false;
}

// --- What counts ---

void MedalMining()
{
  for (const auto& fleet : MedalFleets()) {
    const auto& fleets = medal_board.mining.Fleets();
    const auto  found  = fleets.find(fleet.id);
    const auto  before = found != fleets.end() ? found->second.mined : 0;
    const auto  tour   = medal_board.mining.See(fleet.id, fleet.mode, fleet.cargo);
    const auto  after  = fleets.find(fleet.id);
    medal_dirty |= tour > 0 || (after != fleets.end() ? after->second.mined : 0) != before;
    if (tour > 0)
      spdlog::info("[Medals] mining tour of {}: {} mined; {} tours, {} in all", fleet.name, tour,
                   medal_board.mining.Tours(), medal_board.mining.Amount());
  }
}

void MedalCount()
{
  const auto facts = MedalFacts();
  if (!facts)
    return;
  medal_dirty |= medal_board.Update(*facts);
  auto news = medal_board.Tell();
  if (news.title.empty())
    return;
  medal_dirty = true;
  MedalSave();
  spdlog::info("[Medals] {} | {} | {} ({} points){}", news.title, news.text, news.rank, medal_board.Total(),
               Config::Get().ui.medal_notice ? "" : "; the notice is off");
  // A card still up gives way to the newer one.
  if (Config::Get().ui.medal_notice) {
    if (auto* panel = medal_panel.Get<unity::RectTransform>(); unity::Alive(panel))
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel->gameObject());
    medal_panel = il2cpp::GcHandle();
    medal_news  = std::move(news);
    medal_left  = kMedalShown;
  }
}

// --- The card ---

void MedalHide()
{
  if (auto* panel = medal_panel.Get<unity::RectTransform>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel->gameObject());
  medal_panel = il2cpp::GcHandle();
  medal_close = il2cpp::GcHandle();
  medal_news  = {};
  medal_left  = {};
}

unity::RectTransform* MedalBox(unity::Transform* parent, float x, float y, float w, float h, unity::Color color)
{
  il2cpp::GcHandle handle;
  auto*            rect = unity::CreateUiObject("NgoMedalBox", parent, handle);
  if (!rect)
    return nullptr;
  rect->Place({0, 1}, {0, 1}, {0, 1}, {w, h}, {x, -y});
  if (auto* image = rect->gameObject()->AddComponent<unity::Image>()) {
    image->SetColor(color);
    image->SetRaycastTarget(false);
  }
  rect->gameObject()->SetActive(true);
  return rect;
}

void MedalLabel(unity::Transform* parent, il2cpp::Object* font, float x, float y, float w, float h,
                std::string_view text, float size, unity::Color color,
                unity::TMP_Text::Alignment alignment = unity::TMP_Text::Alignment::Left)
{
  il2cpp::GcHandle handle;
  auto*            rect  = unity::CreateUiObject("NgoMedalText", parent, handle);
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
  label->SetText(text);
  rect->gameObject()->SetActive(true);
}

// At the right side above the briefing's card, or left of the fleet bar's list when that is on the right.
void MedalBuild(const overlay_host::Host& host)
{
  auto* font = overlay_host::Font(host);
  if (!font)
    return;
  constexpr float  kWidth = 600, kHeight = 124, kBadge = 92, kText = 128;
  il2cpp::GcHandle root;
  auto*            panel = unity::CreateUiObject("CommunityMod_Medal", host.parent, root);
  auto*            image = panel ? panel->gameObject()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return;
  image->SetColor({1, 0.84f, 0.29f, 1});
  image->SetRaycastTarget(true);
  medal_panel = il2cpp::GcHandle::Strong(panel);
  MedalBox(panel, 2, 2, kWidth - 4, kHeight - 4, {0.04f, 0.07f, 0.12f, 1});
  constexpr float  top = (kHeight - kBadge) / 2;
  il2cpp::GcHandle handle;
  if (auto* badge = unity::CreateUiObject("NgoMedalBadge", panel, handle)) {
    badge->Place({0, 1}, {0, 1}, {0, 1}, {kBadge, kBadge}, {18, -top});
    badge->gameObject()->SetActive(true);
    AddMedalPicture(badge, medal_news.icon, medal_news.level, medal_news.special);
    if (!medal_news.mark.empty())
      MedalLabel(badge, font, 0, 0, kBadge, kBadge, medal_news.mark, 25, {1, 1, 1, 1},
                 unity::TMP_Text::Alignment::Center);
  }
  const bool  rank = !medal_news.rank.empty();
  const float y    = rank ? 16 : 28;
  MedalLabel(panel, font, kText, y, kWidth - kText - 56, 34, medal_news.title, 25, {1, 0.84f, 0.29f, 1});
  MedalLabel(panel, font, kText, y + 36, kWidth - kText - 20, 26, medal_news.text, 17, {0.89f, 0.93f, 0.96f, 1});
  if (rank)
    MedalLabel(panel, font, kText, y + 64, kWidth - kText - 20, 26, medal_news.rank, 17, {0.62f, 0.71f, 0.81f, 1});
  if (auto* close = MedalBox(panel, kWidth - 44, 12, 32, 32, {0.12f, 0.25f, 0.42f, 1})) {
    MedalLabel(close, font, 0, 0, 32, 32, "X", 15, {0.89f, 0.93f, 0.96f, 1}, unity::TMP_Text::Alignment::Center);
    medal_close = il2cpp::GcHandle::Strong(close);
  }
  const float edge = std::max(BriefingRightEdge() + 16, 32.0f);
  panel->Place({1, 0.75f}, {1, 0.75f}, {1, 1}, {kWidth, kHeight}, {-edge, 0});
  panel->gameObject()->SetActive(true);
}

void MedalCard(const overlay_host::Host& host)
{
  const auto now     = MedalClock::now();
  const auto passed  = std::min<MedalClock::duration>(now - medal_frame, std::chrono::seconds(1));
  medal_frame        = now;
  const bool down    = unity::Input::GetMouseButton(0);
  const bool click   = down && !medal_mouse;
  medal_mouse        = down;
  if (medal_news.title.empty())
    return;
  if (!Config::Get().ui.medal_notice) {
    MedalHide();
    return;
  }
  auto*      panel   = medal_panel.Get<unity::RectTransform>();
  const bool alive   = unity::Alive(panel);
  // The NGO settings and hidden overlays only cover it; its time waits.
  const bool covered = SettingsPanelOpen() || AlphaWindowOpen() || ModOverlaysHiddenAt() != 0;
  if (alive && panel->gameObject()->activeSelf() == covered)
    panel->gameObject()->SetActive(!covered);
  if (covered || !host.parent)
    return;
  if (!alive || panel->parent() != host.parent) {
    if (alive)
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel->gameObject());
    medal_panel = il2cpp::GcHandle();
    MedalBuild(host);
    return;
  }
  medal_left -= passed;
  auto* close = medal_close.Get<unity::RectTransform>();
  if (medal_left <= MedalClock::duration::zero() || (click && unity::Alive(close) && MouseOver(close)))
    MedalHide();
}

void MedalFrame()
{
  if (!Config::Get().ui.session_stats) {
    if (!medal_news.title.empty())
      MedalHide();
    return;
  }
  if (!medal_loaded)
    MedalLoad();
  static Throttle mining(std::chrono::seconds(2));
  static Throttle counting(std::chrono::seconds(20));
  if (mining.Due()) {
    if (medal_view_since == MedalClock::time_point{} && overlay_host::Find().parent)
      medal_view_since = MedalClock::now();
    MedalMining();
  }
  const bool up = medal_view_since != MedalClock::time_point{};
  if (up && MedalClock::now() - medal_view_since >= kMedalFirst && counting.Due())
    MedalCount();
  if (medal_dirty && MedalClock::now() - medal_saved >= kMedalSave)
    MedalSave();
  if (medal_news.title.empty())
    medal_mouse = unity::Input::GetMouseButton(0), medal_frame = MedalClock::now();
  else
    MedalCard(overlay_host::Find());
}

// The game reloads: its objects are gone; a card not seen to its end comes back.
void ResetMedals()
{
  MedalSave();
  medal_panel      = il2cpp::GcHandle();
  medal_close      = il2cpp::GcHandle();
  medal_view_since = {};
}
} // namespace

const medals::Board& MedalBoard()
{ return medal_board; }

bool AddMedalPicture(unity::Transform* node, medals::Icon icon, int32_t level, bool star)
{
  auto& handle  = medal_textures[{icon, level, star}];
  auto* texture = handle.Get<unity::Texture2D>();
  if (!unity::Alive(texture)) {
    const auto png = medals::Png(medals::Paint(icon, level, star, kMedalTextureSize));
    // Shown at half its size and less.
    texture = unity::Texture2D::Decode(png.data(), png.size(), true);
    if (!texture) {
      static bool logged = false;
      if (!logged)
        spdlog::warn("[Medals] the game cannot make a texture of a badge");
      logged = true;
      return false;
    }
    texture->Set<"hideFlags">(kMedalKeepLoaded);
    handle = il2cpp::GcHandle::Strong(texture);
  }
  auto* raw = node ? node->gameObject()->AddComponent<MedalRawImage>() : nullptr;
  if (!raw)
    return false;
  raw->Set<"texture">(texture);
  raw->Set<"color">(unity::Color{1, 1, 1, 1});
  raw->Set<"raycastTarget">(false);
  return true;
}

const Feature kMedalsFeature{"Medals", nullptr, nullptr, MedalFrame, ResetMedals};
