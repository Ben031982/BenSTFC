// [ngo] battle_stats: counts every battle from the battle report headers the game keeps (the newest 300, without
// fetching anything) into daily totals in community_patch_battle_stats.toml, as the game forgets older battles within
// about an hour of hostile fighting. A game day starts at [ngo] battle_stats_reset_hour local time, a week on Monday
// at that hour. A "Kampf-Statistik" button in the own profile's title bar, between the title and the close button,
// opens a panel with today's and this week's battles, wins and losses by kind, raids, attacks on the own station and
// own ships lost. German text. Test build: no loot (it is only in the full report), no Discord image yet.

#include "config.h"
#include "features/battle_stats.h"
#include "features/features.h"
#include "file.h"

#include "game/battle.h"
#include "game/fleet.h"
#include "game/profile.h"
#include "game/server.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <toml++/toml.h>
#include <unity/core.h>
#include <unity/input.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
using BattleStatsClock = std::chrono::steady_clock;

constexpr std::string_view kBattleStatsFile = "community_patch_battle_stats.toml";

// The counting.
auto&                        battle_stats_store = *new battle_stats::Store;
bool                         battle_stats_loaded = false;
bool                         battle_stats_dirty  = false;
BattleStatsClock::time_point battle_stats_counted{};
BattleStatsClock::time_point battle_stats_saved{};
BattleStatsClock::time_point battle_stats_logged{};
std::string                  battle_stats_logged_line;
bool                         battle_stats_first_count = true;

// The button and the panel, both on the profile's canvas.
auto&                        battle_stats_button = *new il2cpp::GcHandle;
auto&                        battle_stats_panel  = *new il2cpp::GcHandle;
auto&                        battle_stats_view   = *new il2cpp::GcHandle;
bool                         battle_stats_mouse_down = false;
bool                         battle_stats_open       = false;
bool                         battle_stats_week       = false;
float                        battle_stats_unit       = 1;
std::string                  battle_stats_place_log;
BattleStatsClock::time_point battle_stats_placed{};
BattleStatsClock::time_point battle_stats_built{};

// The panel's clickable boxes and what they do.
enum class BattleStatsAction : int32_t {
  kToday,
  kWeek,
  kClose,
};
struct BattleStatsControl {
  il2cpp::GcHandle  rect;
  BattleStatsAction action;
};
auto& battle_stats_controls = *new std::vector<BattleStatsControl>;

// --- Time ---

// A Unix time as a local date and time, counted like Unix seconds.
int64_t BattleStatsLocal(int64_t unix_seconds)
{
  const auto time = static_cast<std::time_t>(unix_seconds);
  std::tm    local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  return battle_stats::DaysFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * 86400
         + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

int64_t BattleStatsToday()
{
  return battle_stats::GameDay(BattleStatsLocal(std::time(nullptr)), Config::Get().ui.battle_stats_reset_hour);
}

// --- The file ---

void LoadBattleStats()
{
  battle_stats_loaded = true;
  const auto path     = File::Path(kBattleStatsFile);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return;
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name    = path.u8string();
    battle_stats_store = battle_stats::Store::FromToml(
        toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size())));
    spdlog::info("[BattleStats] read {} days from {}", battle_stats_store.Days().size(), kBattleStatsFile);
  } catch (const std::exception& exception) {
    spdlog::warn("[BattleStats] could not read {}: {}; starting anew", kBattleStatsFile, exception.what());
  }
}

void SaveBattleStats()
{
  if (!battle_stats_dirty)
    return;
  battle_stats_dirty = false;
  battle_stats_saved = BattleStatsClock::now();
  std::ostringstream text;
  text << "# Kampf-Statistik der NGO-Mod: Summen pro Spieltag (Kämpfe, Siege, Niederlagen) und eigene Verluste.\n"
       << "# Die Mod schreibt diese Datei selbst; recent sind die zuletzt gezählten Kämpfe.\n\n"
       << battle_stats_store.ToToml() << '\n';
  const auto path      = File::Path(kBattleStatsFile);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << text.str();
    if (!file) {
      spdlog::warn("[BattleStats] could not write {}", kBattleStatsFile);
      return;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[BattleStats] could not replace {}: {}", kBattleStatsFile, error.message());
}

// --- Counting ---

// The name of the own ship that flies `fleet_id`, as the fleet list shows it; empty when that fleet is not found.
std::string BattleStatsShipName(int64_t fleet_id)
{
  auto* bar     = unity::Newest<FleetBarViewController>();
  auto* context = bar ? bar->CanvasContext() : nullptr;
  if (!context)
    return {};
  for (auto* fleet : il2cpp::Items(context->FleetData()))
    if (fleet && fleet->Id() == fleet_id)
      return fleet->DisplayName();
  return {};
}

// The name of the own ship's hull in the battle, as the game shows it; empty when the hull is not known.
std::string BattleStatsHullName(BattleResultHeader* header)
{
  auto* specs = header->specService();
  auto* hull  = specs ? specs->GetHull(header->PlayerShipHullId()) : nullptr;
  auto* ids   = hull ? hull->idRefs() : nullptr;
  return ids ? LocalizedShipName(ids->locaId()) : std::string();
}

battle_stats::Battle BattleStatsBattle(BattleResultHeader* header)
{
  battle_stats::Battle battle;
  battle.id    = header->Id();
  battle.local = BattleStatsLocal(header->StartTime().UnixSeconds().value_or(std::time(nullptr)));
  battle.kind  = battle_stats::KindOf(static_cast<int32_t>(header->Type()), header->IsPlayerStarbase(),
                                      header->IsEnemyStarbase(), header->IsArmadaBattle(),
                                      header->IsPlayerVersusPlayer());
  battle.won   = header->IsPlayerWinner();
  // A destroyed own ship ends with 0 hull points. On the own station the station is the player's side.
  if (battle.kind != battle_stats::Kind::kStation)
    if (auto* summary = header->playerFleetSummary()) {
      const auto points = summary->FinalHullPoints();
      if (!points.empty() && std::ranges::all_of(points, [](int64_t value) { return value <= 0; })) {
        // The fleet bar may no longer list a destroyed ship's fleet; the hull in the report names it then.
        auto name = BattleStatsShipName(header->PlayerFleetId());
        if (name.empty()) {
          name = BattleStatsHullName(header);
          spdlog::info("[BattleStats] fleet {} of battle {} is not in the fleet bar; named by its hull: \"{}\"",
                       header->PlayerFleetId(), header->Id(), name);
        }
        battle.lost.push_back(name);
      }
    }
  return battle;
}

void CountBattleStats()
{
  auto* manager = BattleResultsManager::Instance();
  auto* service = manager ? manager->service() : nullptr;
  auto* list    = service ? service->Headers() : nullptr;
  if (!list)
    return;
  const int32_t reset   = Config::Get().ui.battle_stats_reset_hour;
  int32_t       counted = 0;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list))) {
    if (!header || battle_stats_store.Seen(header->Id()))
      continue;
    const auto battle = BattleStatsBattle(header);
    if (battle_stats_store.Add(battle, battle_stats::GameDay(battle.local, reset)))
      ++counted;
  }
  if (counted == 0)
    return;
  battle_stats_dirty = true;
  battle_stats_store.Prune(BattleStatsToday());
  if (battle_stats_first_count)
    spdlog::info("[BattleStats] counted {} battles from the game's list on start", counted);
  battle_stats_first_count = false;
}

// Every 10 minutes when today's totals changed.
void LogBattleStats()
{
  if (BattleStatsClock::now() - battle_stats_logged < std::chrono::minutes(10))
    return;
  battle_stats_logged = BattleStatsClock::now();
  const auto today    = BattleStatsToday();
  const auto line     = battle_stats::Summary(battle_stats_store.Sum(today, today));
  if (line == battle_stats_logged_line)
    return;
  battle_stats_logged_line = line;
  spdlog::info("[BattleStats] heute ({}): {}", battle_stats::DayKey(today), line);
}

// --- The panel ---

constexpr unity::Color kBattleStatsBackground{0.05f, 0.08f, 0.12f, 0.97f};
constexpr unity::Color kBattleStatsCard{0.10f, 0.15f, 0.21f, 1};
constexpr unity::Color kBattleStatsTab{0.14f, 0.20f, 0.28f, 1};
constexpr unity::Color kBattleStatsTabOn{0.16f, 0.42f, 0.62f, 1};
constexpr unity::Color kBattleStatsWhite{0.92f, 0.95f, 0.97f, 1};
constexpr unity::Color kBattleStatsMuted{0.60f, 0.68f, 0.76f, 1};
constexpr unity::Color kBattleStatsGreen{0.45f, 0.85f, 0.55f, 1};
constexpr unity::Color kBattleStatsRed{0.95f, 0.45f, 0.42f, 1};
constexpr float        kBattleStatsWidth = 720;

// Builds in base units from the panel's top left; `unit` scales them to the profile canvas.
struct BattleStatsBuilder {
  unity::Transform* parent;
  il2cpp::Object*   font;
  float             unit;

  unity::RectTransform* Rect(const char* name, float x, float y, float w, float h, unity::Transform* in = nullptr)
  {
    il2cpp::GcHandle root;
    auto*            rect = unity::CreateUiObject(name, in ? in : parent, root);
    if (!rect)
      return nullptr;
    rect->Place({0, 1}, {0, 1}, {0, 1}, {w * unit, h * unit}, {x * unit, -y * unit});
    rect->gameObject()->SetActive(true);
    return rect;
  }

  unity::RectTransform* Box(float x, float y, float w, float h, unity::Color color, unity::Transform* in = nullptr)
  {
    auto* rect = Rect("NgoBattleStatsBox", x, y, w, h, in);
    if (auto* image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr) {
      image->SetColor(color);
      image->SetRaycastTarget(true);
    }
    return rect;
  }

  void Text(float x, float y, float w, float h, std::string_view text, float size, unity::Color color,
            unity::TMP_Text::Alignment alignment = unity::TMP_Text::Alignment::Left, unity::Transform* in = nullptr)
  {
    auto* rect  = Rect("NgoBattleStatsText", x, y, w, h, in);
    auto* label = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label)
      return;
    label->SetFont(font);
    label->SetFontSize(size * unit);
    label->SetColor(color);
    label->SetAlignment(alignment);
    label->SetRaycastTarget(false);
    label->SetEnableWordWrapping(false);
    label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
    label->SetText(text);
  }

  void Button(float x, float y, float w, float h, std::string_view label, unity::Color color,
              BattleStatsAction action)
  {
    auto* rect = Box(x, y, w, h, color);
    if (!rect)
      return;
    Text(0, 0, w, h, label, 22, kBattleStatsWhite, unity::TMP_Text::Alignment::Center, rect);
    battle_stats_controls.push_back({il2cpp::GcHandle::Strong(rect), action});
  }
};

std::string BattleStatsWeekday(int64_t day)
{
  constexpr std::array<std::string_view, 7> names{"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
  const auto date = battle_stats::CivilFromDays(day);
  return std::format("{} {:02}.{:02}.", names[static_cast<size_t>(day - battle_stats::WeekStart(day))], date.day,
                     date.month);
}

// The panel's content: the totals, a row per kind, the stations and the own ships lost.
float BuildBattleStats(BattleStatsBuilder& b)
{
  const auto today  = BattleStatsToday();
  const auto first  = battle_stats_week ? battle_stats::WeekStart(today) : today;
  const auto totals = battle_stats_store.Sum(first, today);
  const auto fights = totals.Fights();
  const auto reset  = Config::Get().ui.battle_stats_reset_hour;
  constexpr float w = kBattleStatsWidth;

  b.Text(28, 22, 380, 44, "Kampf-Statistik", 34, kBattleStatsWhite);
  b.Button(w - 330, 22, 110, 44, "Heute", battle_stats_week ? kBattleStatsTab : kBattleStatsTabOn,
           BattleStatsAction::kToday);
  b.Button(w - 210, 22, 110, 44, "Woche", battle_stats_week ? kBattleStatsTabOn : kBattleStatsTab,
           BattleStatsAction::kWeek);
  b.Button(w - 72, 22, 44, 44, "X", kBattleStatsTab, BattleStatsAction::kClose);
  b.Text(28, 74, w - 56, 30,
         std::format("Seit {} {:02}:00 · {} Kämpfe", BattleStatsWeekday(first), reset,
                     battle_stats::Number(fights.battles)),
         20, kBattleStatsMuted);

  // The three totals.
  float       y     = 116;
  const float card  = (w - 56 - 2 * 16) / 3;
  const std::array<std::tuple<const char*, int32_t, unity::Color>, 3> cards{{
      {"Kämpfe", fights.battles, kBattleStatsWhite},
      {"Siege", fights.wins, kBattleStatsGreen},
      {"Niederlagen", fights.losses, kBattleStatsRed},
  }};
  for (size_t i = 0; i < cards.size(); ++i) {
    const auto& [label, value, color] = cards[i];
    const float x                     = 28 + static_cast<float>(i) * (card + 16);
    if (auto* box = b.Box(x, y, card, 96, kBattleStatsCard)) {
      b.Text(14, 10, card - 28, 26, label, 19, kBattleStatsMuted, unity::TMP_Text::Alignment::Left, box);
      b.Text(14, 40, card - 28, 46, battle_stats::Number(value), 36, color, unity::TMP_Text::Alignment::Left, box);
    }
  }
  y += 96 + 22;

  // A row per kind.
  const float columns[] = {340, 460, 580};
  b.Text(28, y, 280, 30, "Gegnertyp", 19, kBattleStatsMuted);
  const char* heads[] = {"Kämpfe", "Siege", "Niederl."};
  for (size_t i = 0; i < 3; ++i)
    b.Text(columns[i] - 110, y, 110, 30, heads[i], 19, kBattleStatsMuted, unity::TMP_Text::Alignment::Right);
  y += 34;
  const std::array<std::pair<const char*, battle_stats::Kind>, 3> rows{{
      {"Feinde", battle_stats::Kind::kHostile},
      {"Spieler", battle_stats::Kind::kPlayer},
      {"Armadas", battle_stats::Kind::kArmada},
  }};
  for (const auto& [label, kind] : rows) {
    b.Box(28, y, w - 56, 1, kBattleStatsTab);
    const auto& tally = totals[kind];
    b.Text(28, y + 4, 280, 32, label, 22, kBattleStatsWhite);
    const int32_t values[] = {tally.battles, tally.wins, tally.losses};
    for (size_t i = 0; i < 3; ++i)
      b.Text(columns[i] - 110, y + 4, 110, 32, battle_stats::Number(values[i]), 22, kBattleStatsWhite,
             unity::TMP_Text::Alignment::Right);
    y += 38;
  }
  y += 16;

  // The stations.
  b.Text(28, y, w - 56, 32, "Stationen", 24, kBattleStatsWhite);
  y += 36;
  const auto& raids   = totals[battle_stats::Kind::kRaid];
  const auto& station = totals[battle_stats::Kind::kStation];
  b.Text(28, y, 420, 30, "Raids", 21, kBattleStatsWhite);
  b.Text(w - 328, y, 300, 30, std::format("{} ({} gewonnen)", battle_stats::Number(raids.battles),
                                          battle_stats::Number(raids.wins)),
         21, kBattleStatsWhite, unity::TMP_Text::Alignment::Right);
  y += 32;
  b.Text(28, y, 420, 30, "Angriffe auf deine Station", 21, kBattleStatsWhite);
  b.Text(w - 328, y, 300, 30, std::format("{} ({} abgewehrt)", battle_stats::Number(station.battles),
                                          battle_stats::Number(station.wins)),
         21, kBattleStatsWhite, unity::TMP_Text::Alignment::Right);
  y += 46;

  // The own ships lost, most first.
  b.Text(28, y, w - 56, 32, "Eigene Verluste", 24, kBattleStatsWhite);
  y += 36;
  std::vector<std::pair<std::string, int32_t>> lost(totals.lost.begin(), totals.lost.end());
  std::ranges::sort(lost, [](const auto& a, const auto& c) { return a.second > c.second; });
  if (lost.empty()) {
    b.Text(28, y, w - 56, 30, "keine", 21, kBattleStatsMuted);
    y += 32;
  }
  for (size_t i = 0; i < lost.size() && i < 6; ++i) {
    b.Text(28, y, 480, 30, lost[i].first, 21, kBattleStatsWhite);
    b.Text(w - 188, y, 160, 30, std::format("{}×", battle_stats::Number(lost[i].second)), 21, kBattleStatsWhite,
           unity::TMP_Text::Alignment::Right);
    y += 32;
  }
  if (lost.size() > 6) {
    b.Text(28, y, w - 56, 30, std::format("und {} weitere", lost.size() - 6), 19, kBattleStatsMuted);
    y += 32;
  }
  return y + 20;
}

void CloseBattleStats()
{
  if (auto* panel = battle_stats_panel.Get<unity::GameObject>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel);
  battle_stats_panel = il2cpp::GcHandle();
  battle_stats_controls.clear();
  battle_stats_open = false;
}

// Builds the panel anew in the middle of the profile's canvas, over the profile.
void ShowBattleStats(unity::RectTransform* space, il2cpp::Object* font)
{
  if (auto* panel = battle_stats_panel.Get<unity::GameObject>(); unity::Alive(panel))
    unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(panel);
  battle_stats_controls.clear();
  battle_stats_built = BattleStatsClock::now();

  il2cpp::GcHandle root;
  auto*            rect = unity::CreateUiObject("CommunityMod_BattleStats", space, root);
  if (!rect)
    return;
  auto* object = rect->gameObject();
  if (auto* image = object->AddComponent<unity::Image>()) {
    image->SetColor(kBattleStatsBackground);
    image->SetRaycastTarget(true);
  }
  BattleStatsBuilder builder{rect, font, battle_stats_unit};
  const float        height = BuildBattleStats(builder);
  rect->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f},
              {kBattleStatsWidth * battle_stats_unit, height * battle_stats_unit}, {0, 0});
  rect->SetAsLastSibling();
  object->SetActive(true);
  battle_stats_panel = il2cpp::GcHandle::Strong(object);
  battle_stats_open  = true;
}

// --- The button ---

// The profile's title text and close button: the "Title" text, and the button right of it on the same row.
struct BattleStatsTitleBar {
  unity::Rect      title;
  float            title_end = 0;
  unity::Rect      close;
  il2cpp::Object*  font = nullptr;
};

std::optional<BattleStatsTitleBar> BattleStatsFindTitleBar(unity::Transform* view, unity::RectTransform* space)
{
  auto* title_transform = view->FindNamed("Title");
  auto* title_object    = title_transform ? title_transform->gameObject() : nullptr;
  auto* title_text      = title_object && title_object->activeInHierarchy()
                              ? title_object->GetComponent<unity::TMP_Text>()
                              : nullptr;
  auto* title_rect      = title_text ? title_transform->As<unity::RectTransform>() : nullptr;
  if (!title_rect)
    return std::nullopt;
  BattleStatsTitleBar bar;
  bar.title     = title_rect->RectIn(space);
  bar.font      = title_text->font();
  // The text itself is shorter than its box; its width is in the text's own units.
  const float scale = title_rect->rect().width > 0 ? bar.title.width / title_rect->rect().width : 1;
  bar.title_end = bar.title.x + std::min(bar.title.width, title_text->preferredWidth() * scale);

  // The close button: the right-most button whose middle lies within the title's height, right of the title text.
  bool  found   = false;
  auto* object  = view->gameObject();
  auto* buttons = object ? object->GetComponentsInChildren<unity::Selectable>(false) : nullptr;
  for (size_t i = 0; buttons && i < buttons->size(); ++i) {
    auto* button = (*buttons)[i];
    auto* rect   = button ? button->transform()->As<unity::RectTransform>() : nullptr;
    if (!rect)
      continue;
    const auto  box    = rect->RectIn(space);
    const float middle = box.y + box.height / 2;
    if (middle < bar.title.y || middle > bar.title.y + bar.title.height || box.x < bar.title_end)
      continue;
    if (!found || box.x > bar.close.x) {
      bar.close = box;
      found     = true;
    }
  }
  if (!found)
    return std::nullopt;
  return bar;
}

void HideBattleStatsButton()
{
  if (auto* button = battle_stats_button.Get<unity::GameObject>(); unity::Alive(button))
    button->SetActive(false);
}

// Places the button between the title text and the close button, as tall as the close button; hidden when there is
// too little room.
void PlaceBattleStats(PlayerProfileViewController* view)
{
  auto* transform = view->transform();
  auto* space     = transform ? transform->As<unity::RectTransform>() : nullptr;
  const auto bar  = space ? BattleStatsFindTitleBar(transform, space) : std::nullopt;
  std::string how;
  if (!bar) {
    how = "no title bar found";
  } else {
    const float gap    = bar->close.height * 0.3f;
    const float right  = bar->close.x - gap;
    const float left   = bar->title_end + gap;
    const float width  = std::min(right - left, bar->close.height * 6.5f);
    battle_stats_unit  = bar->close.height / 54;
    if (width < bar->close.height * 3) {
      how = std::format("no room ({:.0f} between title and close button)", right - left);
    } else {
      auto* button = battle_stats_button.Get<unity::GameObject>();
      if (!unity::Alive(button) || button->transform()->parent() != transform) {
        il2cpp::GcHandle root, text;
        auto*            rect = unity::CreateUiObject("CommunityMod_BattleStatsButton", transform, root);
        auto*            object = rect ? rect->gameObject() : nullptr;
        if (auto* image = object ? object->AddComponent<unity::Image>() : nullptr) {
          image->SetColor(kBattleStatsTab);
          image->SetRaycastTarget(true);
          auto* label_rect = unity::CreateUiObject("Label", rect, text);
          auto* label = label_rect ? text.Get<unity::GameObject>()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
          if (label) {
            label->SetFont(bar->font);
            label->SetFontSize(bar->close.height * 0.42f);
            label->SetAlignment(unity::TMP_Text::Alignment::Center);
            label->SetColor(kBattleStatsWhite);
            label->SetRaycastTarget(false);
            label->SetEnableWordWrapping(false);
            label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
            label->SetText("Kampf-Statistik");
            label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-bar->close.height * 0.3f, 0}, {0, 0});
            text.Get<unity::GameObject>()->SetActive(true);
          }
          battle_stats_button = il2cpp::GcHandle::Strong(object);
          button              = object;
        }
      }
      if (unity::Alive(button)) {
        auto*      rect = button->transform()->As<unity::RectTransform>();
        const auto own  = space->rect();
        rect->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {width, bar->close.height},
                    {right - width / 2 - (own.x + own.width / 2),
                     bar->close.y + bar->close.height / 2 - (own.y + own.height / 2)});
        button->SetActive(true);
        how = std::format("between title (ends {:.0f}) and close button ({:.0f} to {:.0f}), {:.0f} wide",
                          bar->title_end, bar->close.x, bar->close.x + bar->close.width, width);
      }
    }
  }
  if (how.empty() || !how.starts_with("between"))
    HideBattleStatsButton();
  if (how != battle_stats_place_log) {
    battle_stats_place_log = how;
    spdlog::info("[BattleStats] profile button: {}", how);
  }
}

// True on the frame the left mouse button goes down.
bool BattleStatsPressed()
{
  const bool down         = unity::Input::GetMouseButton(0);
  const bool press        = down && !battle_stats_mouse_down;
  battle_stats_mouse_down = down;
  return press;
}

void BattleStatsProfileFrame()
{
  PlayerProfileViewController* view = nullptr;
  for (auto* instance : unity::Instances<PlayerProfileViewController>())
    if (unity::Alive(instance))
      view = instance;
  if (!view) {
    battle_stats_mouse_down = unity::Input::GetMouseButton(0);
    if (battle_stats_open)
      CloseBattleStats();
    battle_stats_view = il2cpp::GcHandle();
    return;
  }
  // A new opening of the profile starts closed.
  if (battle_stats_view.Get<PlayerProfileViewController>() != view) {
    battle_stats_view = il2cpp::GcHandle::Strong(view);
    CloseBattleStats();
    battle_stats_placed = {};
  }
  const bool press = BattleStatsPressed();
  if (BattleStatsClock::now() - battle_stats_placed >= std::chrono::milliseconds(250)) {
    battle_stats_placed = BattleStatsClock::now();
    if (view->IsOwn())
      PlaceBattleStats(view);
    else {
      HideBattleStatsButton();
      if (battle_stats_open)
        CloseBattleStats();
    }
  }

  auto* space = view->transform() ? view->transform()->As<unity::RectTransform>() : nullptr;
  auto* font  = space ? view->transform()->FindNamed("Title") : nullptr;
  auto* text  = font && font->gameObject() ? font->gameObject()->GetComponent<unity::TMP_Text>() : nullptr;
  if (press && space && text) {
    if (battle_stats_open) {
      for (const auto& control : battle_stats_controls) {
        auto* rect = control.rect.Get<unity::RectTransform>();
        if (!unity::Alive(rect) || !MouseOver(rect))
          continue;
        if (control.action == BattleStatsAction::kClose) {
          CloseBattleStats();
          return;
        }
        battle_stats_week = control.action == BattleStatsAction::kWeek;
        ShowBattleStats(space, text->font());
        return;
      }
    }
    auto* button = battle_stats_button.Get<unity::GameObject>();
    auto* rect   = unity::Alive(button) && button->activeInHierarchy()
                       ? button->transform()->As<unity::RectTransform>()
                       : nullptr;
    if (rect && MouseOver(rect)) {
      if (battle_stats_open)
        CloseBattleStats();
      else
        ShowBattleStats(space, text->font());
      return;
    }
  }
  // While open, the numbers follow the battles.
  if (battle_stats_open && space && text && BattleStatsClock::now() - battle_stats_built >= std::chrono::seconds(10))
    ShowBattleStats(space, text->font());
}

// --- Frame ---

void BattleStatsFrame()
{
  if (!Config::Get().ui.battle_stats) {
    if (battle_stats_open)
      CloseBattleStats();
    HideBattleStatsButton();
    return;
  }
  BattleStatsProfileFrame();
  if (BattleStatsClock::now() - battle_stats_counted < std::chrono::seconds(10))
    return;
  battle_stats_counted = BattleStatsClock::now();
  if (!battle_stats_loaded)
    LoadBattleStats();
  CountBattleStats();
  LogBattleStats();
  if (BattleStatsClock::now() - battle_stats_saved >= std::chrono::seconds(60))
    SaveBattleStats();
}

void ResetBattleStats()
{
  // The file keeps what was counted; the game's objects are gone.
  SaveBattleStats();
  battle_stats_button = il2cpp::GcHandle();
  battle_stats_panel  = il2cpp::GcHandle();
  battle_stats_view   = il2cpp::GcHandle();
  battle_stats_controls.clear();
  battle_stats_open        = false;
  battle_stats_first_count = true;
}

bool InstallBattleStats()
{
  // Shown and hidden with the profile, so an instance is found only while a profile is open.
  unity::Track<PlayerProfileViewController>("AboutToShow", "AboutToHide");
  return true;
}
} // namespace

const Feature kBattleStats{"BattleStats", nullptr, InstallBattleStats, BattleStatsFrame, ResetBattleStats};
