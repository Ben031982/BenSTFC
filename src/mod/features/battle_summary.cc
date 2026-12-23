// [ngo] battle_summary: when a battle report is opened, the game's own export of it is summed up in a panel at the
// bottom of the report, between the two ships, and once in the log ("[BattleSummary] ..."). It steps aside while the
// game's detailed log is open, and closes with the report. Unity work runs on the frame tick; the detours only note
// which report was asked for. On Windows, its button copies the summary as an image to the clipboard, to paste into
// Discord; the image is drawn with GDI and never saved. [ngo] battle_rating adds how clearly a battle between two
// players' ships was decided, from the same export; raids, stations, armadas and hostiles get no rating. For a battle
// against a hostile, a second button opens the battle advisor's window above the panel, with its diagnosis,
// what other ranks and ships would do, and the holodeck, where the player tries another crew; that is calculated from
// what the game has loaded, asks the server nothing and changes no crew. Every report opens without the crew, the tech
// and the loot; the button "Details" shows and hides them.

#include "config.h"
#include "features/battle_advisor.h"
#include "features/battle_crew.h"
#include "features/battle_holodeck.h"
#include "features/battle_fittings.h"
#include "features/battle_research.h"
#include "features/battle_stats.h"
#include "features/battle_summary.h"
#include "features/features.h"
#include "features/player_roster.h"
#include "features/search_box.h"

#include "game/battle.h"
#include "game/server.h"
#include "game/ui.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if _WIN32
#include <cstring>

#include <Windows.h>
#endif

namespace
{
// Reports summed up this session, by id; a report whose export did not parse is only in battle_summary_done.
auto& battle_summary_cache = *new std::unordered_map<int64_t, battle_summary::Summary>;
auto& battle_summary_done  = *new std::unordered_set<int64_t>;
// The report opened last, and its summary once it is fetched.
int64_t battle_summary_pending = 0;
// Whether the player won that report's battle, when it was one between two players' ships.
std::optional<bool> battle_summary_pvp_won;
// The enemy ship's hull; the export leaves it out.
int64_t battle_summary_enemy_hull = 0;
// It was a battle against a hostile, which the battle advisor can judge.
bool battle_summary_hostile = false;
auto&   battle_summary_current = *new std::optional<battle_summary::Summary>;
// The report screen was on screen at the last tick: when it closes, the summary goes with it.
bool battle_summary_view_shown = false;

// A view on the report's canvas: its box, the layers for boxes and texts, which keep the texts in front, and the boxes
// and texts themselves, used again for the next report. Never destroyed: Unity destroys them with the canvas.
struct BattleSummarySheet {
  il2cpp::GcHandle              root;
  il2cpp::GcHandle              back;
  il2cpp::GcHandle              front;
  std::vector<il2cpp::GcHandle> boxes;
  std::vector<il2cpp::GcHandle> labels;
  // What it shows, and how large.
  std::optional<battle_summary::View> drawn;
  float                               scale = 0;
};
auto& battle_summary_sheet = *new BattleSummarySheet;
auto& battle_advisor_sheet = *new BattleSummarySheet;
// The font the texts take over from the report.
auto& battle_summary_font = *new il2cpp::GcHandle;
// The buttons that open and close the advisor's window, and whether the player has it open.
auto& battle_advisor_button = *new il2cpp::GcHandle;
auto& battle_advisor_close  = *new il2cpp::GcHandle;
bool  battle_advisor_open   = false;
// The player opened all there is below the crew; closed again with every report.
bool  battle_advisor_analysis = false;
auto  battle_advisor_tab    = battle_advisor::Tab::kDiagnosis;
// The report the player unfolded the details of; 0 for none.
int64_t battle_details_report = 0;
// The button that shows and hides them, and what its label says.
auto&       battle_details_button       = *new il2cpp::GcHandle;
auto&       battle_details_button_label = *new il2cpp::GcHandle;
const char* battle_details_button_text  = "";
// The crew of the report number `report`, judged with the officers of `version`.
struct BattleAdvisorCrew {
  int64_t           report  = 0;
  int32_t           version = 0;
  battle_crew::Crew crew;
};
auto& battle_advisor_crew = *new std::optional<BattleAdvisorCrew>;
// What the player set up on the holodeck for the report number `report`, and what came of it with the officers of
// `version`; nothing before the tab is first open.
struct BattleHolodeck {
  int64_t                               report  = 0;
  int32_t                               version = 0;
  battle_holodeck::Program              program;
  std::optional<battle_holodeck::Stage> stage;
};
auto& battle_holodeck_now = *new std::optional<BattleHolodeck>;
// The field for an officer's name, a child of the advisor's window, and the scale its text was set for.
auto& battle_holodeck_search       = *new il2cpp::GcHandle;
float battle_holodeck_search_scale = 0;
bool  battle_holodeck_no_search    = false;
// The left mouse button was down at the last frame: a click is the frame it goes down.
bool battle_summary_mouse_down = false;
// The panel is on screen.
bool battle_summary_visible = false;

#if _WIN32
// The copy button and its label, children of the panel.
auto& battle_summary_button       = *new il2cpp::GcHandle;
auto& battle_summary_button_label = *new il2cpp::GcHandle;
// After a copy, the button says how it went until then.
std::chrono::steady_clock::time_point battle_summary_copied_until;
std::string                           battle_summary_button_text;

constexpr const char* kBattleSummaryCopyText = "In Zwischenablage kopieren";
constexpr float       kBattleSummaryButtonWidth = 300;
#else
constexpr float kBattleSummaryButtonWidth = 0;
#endif

// The sizes at [ngo] fleet_bar_scale 1; the scale multiplies them all.
constexpr float kBattleSummaryFontSize = 20;
// The buttons, from the panel's right and bottom edge.
constexpr float kBattleSummaryButtonHeight = 36;
constexpr float kBattleSummaryButtonRight  = 30;
constexpr float kBattleSummaryButtonBottom = 18;
constexpr float kBattleAdvisorButtonWidth  = 170;
constexpr float kBattleDetailsButtonWidth  = 110;
// Between two texts in one row.
constexpr float kBattleSummaryTextGap = 14;
// Centred between the two ships, this far above the screen's bottom edge: above the report's reward bar.
constexpr float kBattleSummaryBottom = 160;
// The advisor's window, this far above the panel; on a small screen it covers the panel's top instead of leaving it.
constexpr float kBattleAdvisorGap = 16;

// The player unfolded the crew, the tech and the loot of the open report.
bool BattleSummaryDetails()
{ return battle_details_report != 0 && battle_details_report == battle_summary_pending; }

// What the export leaves out, from the report itself: the player's officers, and the undamaged hull of both ships. That
// only for one ship a side, and only where the hull at the start is the export's, so that the sides are not mixed up.
void BattleSummaryFromReport(int64_t id, il2cpp::Object* report, battle_summary::Summary& summary)
{
  auto* data = report->As<BattleResultData>();
  if (!data)
    return;
  // Everyone aboard, which the export leaves out as well: it names only those whose abilities fired.
  if (auto* fleet = summary.armada_players == 0 ? data->PlayerFleet() : nullptr) {
    summary.aboard = fleet->Officers();
    spdlog::info("[BattleSummary] report {}: {} officers aboard", id, summary.aboard.size());
  }
  for (auto* fleet : {data->PlayerFleet(), data->TargetFleet()}) {
    const auto start = fleet ? fleet->InitialHullPoints() : std::vector<int64_t>{};
    const auto full  = fleet ? fleet->MaxHullPoints() : std::vector<int64_t>{};
    if (start.size() != 1 || full.size() != 1) {
      spdlog::info("[BattleSummary] report {}: {} hulls at the start and {} undamaged ones on a side", id, start.size(),
                   full.size());
      continue;
    }
    const auto side = std::ranges::find_if(summary.sides, [&](const battle_summary::Side& of) {
      return of.hull > 0 && of.hull_full <= 0 && std::abs(static_cast<double>(start[0]) / of.hull - 1) < 1e-4;
    });
    spdlog::info("[BattleSummary] report {}: hull {} at the start, {} undamaged, {}", id, start[0], full[0],
                 side != summary.sides.end() ? side->ship : "of no side in the export");
    if (side != summary.sides.end() && full[0] > 0)
      side->hull_full = static_cast<double>(full[0]);
  }
}

// The summary of a fetched report, made once; null while it is not fetched or when its export does not parse.
const battle_summary::Summary* BattleSummaryOf(BattleResultsManager* manager, int64_t id)
{
  if (const auto found = battle_summary_cache.find(id); found != battle_summary_cache.end())
    return &found->second;
  if (!manager || battle_summary_done.contains(id))
    return nullptr;
  auto* report = manager->Report(id);
  if (!report)
    return nullptr;
  battle_summary_done.insert(id);
  auto*      target      = manager->TargetData(report);
  auto*      export_text = target ? manager->ExportText(target) : nullptr;
  const auto text        = export_text ? il2cpp::ToUtf8(export_text) : std::string();
  if (text.empty()) {
    spdlog::info("[BattleSummary] report {}: the export is empty (target data {})", id, target ? "found" : "missing");
    return nullptr;
  }
#ifdef NGO_ALPHA
  // Also one that does not parse: that is an error to look into.
  AlphaKeepBattle(id, text);
#endif
  auto summary = battle_summary::Parse(text);
  if (!summary) {
    spdlog::info("[BattleSummary] report {}: the export does not parse; it starts with: {}", id, text.substr(0, 200));
    return nullptr;
  }
  BattleSummaryFromReport(id, report, *summary);
  // Both hooks know it before they ask for the report.
  summary->enemy_hull = battle_summary_enemy_hull;
#ifdef NGO_READ_TESTS
  if (battle_summary_hostile)
    BattleProbeSave(id, text, *summary);
#endif
  // The export is in UTC.
  summary->time = battle_summary::LocalTime(summary->time);
  spdlog::info("[BattleSummary] report {}: {}", id, battle_summary::Describe(*summary));
  spdlog::info("[BattleSummary] report {}: {}", id, battle_summary::DescribeDamage(*summary));
  for (const auto& section : summary->unread)
    spdlog::info("[BattleSummary] report {}: a section not read yet: {}", id, section);
  return &battle_summary_cache.emplace(id, std::move(*summary)).first->second;
}

void BattleResultsManager_ShowBattleReport_Hook(auto original, BattleResultsManager* _this, il2cpp::Object* header)
{
  original(_this, header);
  if (!header || !Config::Get().ui.battle_summary)
    return;
  battle_summary_pending = header->Get<"ID", int64_t>();
  battle_summary_current.reset();
  battle_summary_pvp_won.reset();
  battle_summary_enemy_hull = 0;
  battle_summary_hostile = false;
  battle_advisor_open    = false;
  battle_advisor_tab     = battle_advisor::Tab::kDiagnosis;
  battle_advisor_analysis = false;
  battle_holodeck_now.reset();
  if (auto* battle = header->As<BattleResultHeader>()) {
    const auto kind = battle_stats::KindOf(static_cast<int32_t>(battle->Type()), battle->IsPlayerStarbase(),
                                           battle->IsEnemyStarbase(), battle->IsArmadaBattle(),
                                           battle->IsPlayerVersusPlayer());
    if (kind == battle_stats::Kind::kPlayer)
      battle_summary_pvp_won = battle->IsPlayerWinner();
    battle_summary_hostile    = kind == battle_stats::Kind::kHostile;
    battle_summary_enemy_hull = battle_summary_hostile ? battle->EnemyShipHullId() : 0;
  }
  if (const auto* summary = BattleSummaryOf(_this, battle_summary_pending))
    battle_summary_current = *summary;
}

void BattleResultsManager_OnSuccessFetchBattleReport_Hook(auto original, BattleResultsManager* _this, int64_t id)
{
  original(_this, id);
  if (id != battle_summary_pending || !Config::Get().ui.battle_summary)
    return;
  if (const auto* summary = BattleSummaryOf(_this, id))
    battle_summary_current = *summary;
}

bool InstallBattleSummary()
{
  unity::Track<BattleReportViewController>();
  il2cpp::HookSet hooks("BattleSummary");
  IL2CPP_STAGE(hooks, BattleResultsManager::Class::Method("ShowBattleReport", 1),
               BattleResultsManager_ShowBattleReport_Hook);
  IL2CPP_STAGE(hooks, BattleResultsManager::Class::Method("OnSuccessFetchBattleReport", 1),
               BattleResultsManager_OnSuccessFetchBattleReport_Hook);
  return hooks.Commit();
}

// A box on the report's canvas for a view, still empty and hidden. `solid` keeps clicks on it from the game.
unity::RectTransform* CreateBattleSummarySheet(BattleSummarySheet& sheet, const char* name, unity::Transform* parent,
                                               float alpha, bool solid)
{
  sheet = {};
  il2cpp::GcHandle root, back, front;
  auto*            root_rect = unity::CreateUiObject(name, parent, root);
  if (!root_rect)
    return nullptr;
  if (auto* image = root.Get<unity::GameObject>()->AddComponent<unity::Image>()) {
    image->SetColor({0.04f, 0.07f, 0.12f, alpha});
    image->SetRaycastTarget(solid);
  }
  auto* back_rect  = unity::CreateUiObject("BattleSummaryBoxes", root_rect, back);
  auto* front_rect = unity::CreateUiObject("BattleSummaryTexts", root_rect, front);
  if (!back_rect || !front_rect)
    return nullptr;
  for (auto* layer : {back_rect, front_rect})
    layer->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  back.Get<unity::GameObject>()->SetActive(true);
  front.Get<unity::GameObject>()->SetActive(true);
  sheet.root  = il2cpp::GcHandle::Strong(root_rect);
  sheet.back  = il2cpp::GcHandle::Strong(back_rect);
  sheet.front = il2cpp::GcHandle::Strong(front_rect);
  return root_rect;
}

// A button: a box that takes the click from the game's UI, with a label. Null when it could not be built.
unity::TMP_Text* CreateBattleSummaryButton(unity::RectTransform* parent, const char* text, unity::Color color,
                                           il2cpp::GcHandle& button)
{
  il2cpp::GcHandle object, label_object;
  auto*            rect  = unity::CreateUiObject("BattleSummaryButton", parent, object);
  auto*            image = rect ? object.Get<unity::GameObject>()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return nullptr;
  image->SetColor(color);
  image->SetRaycastTarget(true);
  auto* label_rect = unity::CreateUiObject("BattleSummaryButtonText", rect, label_object);
  auto* label = label_rect ? label_object.Get<unity::GameObject>()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!label)
    return nullptr;
  label->SetFont(battle_summary_font.Get<il2cpp::Object>());
  label->SetAlignment(unity::TMP_Text::Alignment::Center);
  label->SetColor({0.89f, 0.93f, 0.96f, 1});
  label->SetRaycastTarget(false);
  label->SetEnableWordWrapping(false);
  label->SetText(text);
  label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  label_object.Get<unity::GameObject>()->SetActive(true);
  object.Get<unity::GameObject>()->SetActive(true);
  button = il2cpp::GcHandle::Strong(rect);
  return label;
}

// Places a button by the bottom right corner of its parent.
void PlaceBattleSummaryButton(const il2cpp::GcHandle& button, float right, float width, float scale, bool on)
{
  auto* rect = button.Get<unity::RectTransform>();
  if (!unity::Alive(rect))
    return;
  rect->Place({1, 0}, {1, 0}, {1, 0}, {width * scale, kBattleSummaryButtonHeight * scale},
              {-right * scale, kBattleSummaryButtonBottom * scale});
  if (auto* object = rect->gameObject())
    object->SetActive(on);
  if (auto* label = on ? rect->gameObject()->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr)
    label->SetFontSize(kBattleSummaryFontSize * 0.85f * scale);
}

// Builds the panel and the advisor's window, still empty, in the report's own font. Null while the report has no text
// up yet; the next tick tries again.
unity::RectTransform* CreateBattleSummaryPanel(BattleReportViewController* view, unity::Transform* parent)
{
  auto* view_object = view->gameObject();
  auto* source      = view_object ? view_object->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
  auto* font        = source ? source->font() : nullptr;
  if (!font)
    return nullptr;
  battle_summary_font = il2cpp::GcHandle::Strong(font);
  auto* panel = CreateBattleSummarySheet(battle_summary_sheet, "CommunityMod_BattleSummary", parent, 0.93f, false);
  if (!panel)
    return nullptr;
#if _WIN32
  auto* copy = CreateBattleSummaryButton(panel, kBattleSummaryCopyText, {0.12f, 0.25f, 0.42f, 1},
                                         battle_summary_button);
  battle_summary_button_label = il2cpp::GcHandle::Strong(copy);
  battle_summary_button_text  = kBattleSummaryCopyText;
#endif
  CreateBattleSummaryButton(panel, "Kampfberater", {0.18f, 0.42f, 0.77f, 1}, battle_advisor_button);
  battle_details_button_text  = "";
  battle_details_button_label = il2cpp::GcHandle::Strong(
      CreateBattleSummaryButton(panel, battle_details_button_text, {0.12f, 0.25f, 0.42f, 1}, battle_details_button));
  if (auto* window = CreateBattleSummarySheet(battle_advisor_sheet, "CommunityMod_BattleAdvisor", parent, 0.98f, true))
    CreateBattleSummaryButton(window, "X", {0.12f, 0.25f, 0.42f, 1}, battle_advisor_close);
  return panel;
}

// "#RRGGBB" as red, green and blue from 0 to 255; nothing when empty or malformed.
std::optional<std::array<int32_t, 3>> BattleSummaryRgb(const std::string& hex)
{
  uint32_t rgb = 0;
  if (hex.size() != 7 || hex[0] != '#'
      || std::from_chars(hex.data() + 1, hex.data() + hex.size(), rgb, 16).ptr != hex.data() + hex.size())
    return std::nullopt;
  return std::array{static_cast<int32_t>(rgb >> 16 & 0xFF), static_cast<int32_t>(rgb >> 8 & 0xFF),
                    static_cast<int32_t>(rgb & 0xFF)};
}

// The sheet's text number `index`, made when there is none yet.
unity::TMP_Text* BattleSummaryLabel(BattleSummarySheet& sheet, size_t index)
{
  if (index < sheet.labels.size())
    return sheet.labels[index].Get<unity::TMP_Text>();
  il2cpp::GcHandle object;
  auto*            rect  = unity::CreateUiObject("BattleSummaryText", sheet.front.Get<unity::Transform>(), object);
  auto*            label = rect ? object.Get<unity::GameObject>()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (label) {
    label->SetFont(battle_summary_font.Get<il2cpp::Object>());
    label->SetColor({0.89f, 0.93f, 0.96f, 1});
    label->SetRaycastTarget(false);
    label->SetOverflowMode(unity::TMP_Text::Overflow::Ellipsis);
    label->SetRichText(true);
  }
  sheet.labels.push_back(il2cpp::GcHandle::Strong(label));
  return label;
}

unity::Image* BattleSummaryBox(BattleSummarySheet& sheet, size_t index)
{
  if (index < sheet.boxes.size())
    return sheet.boxes[index].Get<unity::Image>();
  il2cpp::GcHandle object;
  auto*            rect  = unity::CreateUiObject("BattleSummaryBox", sheet.back.Get<unity::Transform>(), object);
  auto*            image = rect ? object.Get<unity::GameObject>()->AddComponent<unity::Image>() : nullptr;
  if (image)
    image->SetRaycastTarget(false);
  sheet.boxes.push_back(il2cpp::GcHandle::Strong(image));
  return image;
}

// Puts the view on its sheet, which must be active for its texts to be measured.
void DrawBattleSummary(BattleSummarySheet& sheet, const battle_summary::View& view, float scale)
{
  const auto place = [&](unity::Component* component, float x, float y, float width, float height) {
    if (auto* rect = component->transform()->As<unity::RectTransform>())
      rect->Place({0, 1}, {0, 1}, {0, 1}, {width * scale, height * scale}, {x * scale, -y * scale});
  };
  const auto show = [](unity::Component* component, bool on) {
    if (auto* object = component->gameObject())
      object->SetActive(on);
  };
  using Alignment = unity::TMP_Text::Alignment;
  for (size_t i = 0; i < std::max(view.texts.size(), sheet.labels.size()); ++i) {
    auto* label = BattleSummaryLabel(sheet, i);
    if (!unity::Alive(label))
      continue;
    show(label, i < view.texts.size());
    if (i >= view.texts.size())
      continue;
    const auto& text = view.texts[i];
    label->SetAlignment(text.wrap     ? Alignment::TopLeft
                        : text.right  ? Alignment::Right
                        : text.centre ? Alignment::Center
                                      : Alignment::Left);
    label->SetEnableWordWrapping(text.wrap);
    label->SetFontSize(kBattleSummaryFontSize * scale);
    label->SetText(battle_summary::RichText(text));
  }
  // Placed once all are set: a text can make room for a later one. Where each begins and how wide it is drawn.
  const auto width_of = [&](int32_t index) {
    auto* label = BattleSummaryLabel(sheet, static_cast<size_t>(index));
    return unity::Alive(label) ? label->preferredWidth() / scale : 0.0f;
  };
  std::vector<float> begins(view.texts.size());
  for (size_t i = 0; i < view.texts.size(); ++i) {
    const auto& text  = view.texts[i];
    auto        width = text.width;
    if (text.beside >= 0)
      width = std::max(40.0f, width - width_of(text.beside) - kBattleSummaryTextGap);
    begins[i] = text.right ? text.x + text.width - width : text.x;
    if (text.after >= 0 && static_cast<size_t>(text.after) < i)
      begins[i] = begins[static_cast<size_t>(text.after)] + width_of(text.after) + kBattleSummaryTextGap + 6;
    if (auto* label = BattleSummaryLabel(sheet, i); unity::Alive(label))
      place(label, begins[i], text.y, width, text.height);
  }
  for (size_t i = 0; i < std::max(view.boxes.size(), sheet.boxes.size()); ++i) {
    auto* image = BattleSummaryBox(sheet, i);
    if (!unity::Alive(image))
      continue;
    show(image, i < view.boxes.size());
    if (i >= view.boxes.size())
      continue;
    const auto& box = view.boxes[i];
    const auto  rgb = BattleSummaryRgb(box.color).value_or(std::array{255, 255, 255});
    image->SetColor({static_cast<float>(rgb[0]) / 255, static_cast<float>(rgb[1]) / 255,
                     static_cast<float>(rgb[2]) / 255, 1});
    if (box.behind >= 0)
      place(image, begins[static_cast<size_t>(box.behind)] - 8, box.y, width_of(box.behind) + 16, box.height);
    else
      place(image, box.x, box.y, box.width, box.height);
  }
}

// Draws the view when it or the scale changed. True when it did.
bool ShowBattleSummarySheet(BattleSummarySheet& sheet, battle_summary::View view, float scale)
{
  auto* root = sheet.root.Get<unity::RectTransform>();
  if (!unity::Alive(root))
    return false;
  if (auto* object = root->gameObject())
    object->SetActive(true);
  if (view == sheet.drawn && scale == sheet.scale)
    return false;
  DrawBattleSummary(sheet, view, scale);
  sheet.drawn = std::move(view);
  sheet.scale = scale;
  return true;
}

void HideBattleSummarySheet(const BattleSummarySheet& sheet)
{
  if (auto* root = sheet.root.Get<unity::RectTransform>(); unity::Alive(root))
    if (auto* object = root->gameObject())
      object->SetActive(false);
}

#if _WIN32
std::wstring BattleSummaryWide(std::string_view text)
{
  if (text.empty())
    return {};
  const int    size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}

// Draws the summary as the panel lays it out, with `details` including all of the loot, on a dark background, and puts
// it on the clipboard as a bitmap (CF_DIB), which Discord and other programs paste as an image. Nothing is written to
// disk.
bool CopyBattleSummaryImage(const battle_summary::Summary& summary, bool details)
{
  const auto view   = battle_summary::Layout(summary, false, details);
  const int  width  = static_cast<int>(view.width);
  const int  height = static_cast<int>(std::ceil(view.height));

  BITMAPINFO info{};
  info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth       = width;
  info.bmiHeader.biHeight      = height;
  info.bmiHeader.biPlanes      = 1;
  info.bmiHeader.biBitCount    = 24;
  info.bmiHeader.biCompression = BI_RGB;
  void*   bits                 = nullptr;
  HDC     dc                   = CreateCompatibleDC(nullptr);
  HBITMAP bitmap               = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (bitmap)
      DeleteObject(bitmap);
    if (dc)
      DeleteDC(dc);
    return false;
  }
  const auto font_of = [](int size, int weight) {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
  };
  HFONT text_font     = font_of(20, FW_NORMAL);
  HFONT headline_font = font_of(28, FW_BOLD);
  HFONT footer_font   = font_of(14, FW_NORMAL);
  auto* old_bitmap    = SelectObject(dc, bitmap);
  auto* old_font      = SelectObject(dc, text_font);

  RECT   all{0, 0, width, height};
  HBRUSH background = CreateSolidBrush(RGB(10, 18, 31));
  FillRect(dc, &all, background);
  DeleteObject(background);
  SetBkMode(dc, TRANSPARENT);

  const auto color_of = [](const std::string& hex) {
    const auto rgb = BattleSummaryRgb(hex).value_or(std::array{227, 237, 245});
    return RGB(rgb[0], rgb[1], rgb[2]);
  };
  for (const auto& box : view.boxes) {
    RECT   area{static_cast<LONG>(box.x), static_cast<LONG>(box.y), static_cast<LONG>(box.x + box.width),
              static_cast<LONG>(std::max(box.y + box.height, box.y + 1))};
    HBRUSH brush = CreateSolidBrush(color_of(box.color));
    FillRect(dc, &area, brush);
    DeleteObject(brush);
  }
  const auto measure = [&](const std::wstring& wide) {
    SIZE extent{};
    GetTextExtentPoint32W(dc, wide.c_str(), static_cast<int>(wide.size()), &extent);
    return extent;
  };
  const auto width_of = [&](const battle_summary::Text& text) {
    int total = 0;
    for (const auto& run : text.runs) {
      SelectObject(dc, run.headline ? headline_font : text_font);
      total += measure(BattleSummaryWide(run.text)).cx;
    }
    return total;
  };
  for (const auto& text : view.texts) {
    auto room = static_cast<int>(text.width);
    if (text.beside >= 0)
      room -= width_of(view.texts[static_cast<size_t>(text.beside)]) + static_cast<int>(kBattleSummaryTextGap);
    const int needed = width_of(text);
    const int start  = static_cast<int>(text.x);
    int       x      = text.right ? start + static_cast<int>(text.width) - std::min(needed, room) : start;
    const int end    = x + room;
    for (const auto& run : text.runs) {
      SelectObject(dc, run.headline ? headline_font : text_font);
      auto wide = BattleSummaryWide(run.text);
      // Too long for its place: cut, with an ellipsis.
      const bool cut = needed > room && x + measure(wide).cx > end;
      while (cut && !wide.empty() && x + measure(wide + L"\u2026").cx > end)
        wide.pop_back();
      if (cut)
        wide += L"\u2026";
      const auto extent = measure(wide);
      SetTextColor(dc, color_of(run.color));
      TextOutW(dc, x, static_cast<int>(text.y + text.height / 2) - extent.cy / 2, wide.c_str(),
               static_cast<int>(wide.size()));
      x += extent.cx;
      if (cut)
        break;
    }
  }
  SelectObject(dc, footer_font);
  SetTextColor(dc, RGB(0x8F, 0xA3, 0xB8));
  const std::wstring footer = L"NGO Community Mod";
  SIZE               footer_extent{};
  GetTextExtentPoint32W(dc, footer.c_str(), static_cast<int>(footer.size()), &footer_extent);
  TextOutW(dc, width - 30 - footer_extent.cx, height - 14 - footer_extent.cy, footer.c_str(),
           static_cast<int>(footer.size()));
  GdiFlush();

  // CF_DIB: the header, then the rows bottom-up, each padded to four bytes, as the DIB section holds them.
  const size_t stride = (static_cast<size_t>(width) * 3 + 3) & ~static_cast<size_t>(3);
  const size_t bytes  = stride * static_cast<size_t>(height);
  bool         copied = false;
  if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + bytes)) {
    if (auto* target = static_cast<unsigned char*>(GlobalLock(memory))) {
      auto header        = info.bmiHeader;
      header.biSizeImage = static_cast<DWORD>(bytes);
      std::memcpy(target, &header, sizeof header);
      std::memcpy(target + sizeof header, bits, bytes);
      GlobalUnlock(memory);
      HWND owner = GetActiveWindow();
      if (!owner)
        owner = GetForegroundWindow();
      if (OpenClipboard(owner)) {
        EmptyClipboard();
        copied = SetClipboardData(CF_DIB, memory) != nullptr;
        CloseClipboard();
      }
    }
    if (!copied)
      GlobalFree(memory);
  }

  SelectObject(dc, old_font);
  SelectObject(dc, old_bitmap);
  DeleteObject(text_font);
  DeleteObject(headline_font);
  DeleteObject(footer_font);
  DeleteObject(bitmap);
  DeleteDC(dc);
  return copied;
}

void SetBattleSummaryButtonText(const char* text)
{
  auto* label = battle_summary_button_label.Get<unity::TMP_Text>();
  if (!unity::Alive(label) || battle_summary_button_text == text)
    return;
  battle_summary_button_text = text;
  label->SetText(text);
}

void BattleSummaryCopy()
{
  const bool copied = CopyBattleSummaryImage(*battle_summary_current, BattleSummaryDetails());
  spdlog::info("[BattleSummary] {}", copied ? "copied the summary to the clipboard as an image"
                                            : "could not copy the summary to the clipboard");
  SetBattleSummaryButtonText(copied ? "Kopiert: in Discord mit Strg+V einfügen" : "Kopieren fehlgeschlagen");
  battle_summary_copied_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
}
#endif

// The advisor judges one ship against one hostile.
bool BattleAdvisorKnows()
{ return battle_summary_hostile && battle_summary_current && battle_summary_current->sides.size() == 2; }

unity::TMP_InputField* BattleHolodeckSearch()
{
  auto* box = battle_holodeck_search.Get<unity::TMP_InputField>();
  return unity::Alive(box) ? box : nullptr;
}

// Does what the clicked box of the holodeck says.
void BattleHolodeckClick(int32_t action)
{
  int32_t     version = 0;
  const auto* player  = PlayerRoster(version);
  if (!player || !battle_holodeck_now || !battle_holodeck_now->stage)
    return;
  auto* box = BattleHolodeckSearch();
  if (action == battle_holodeck::kSearchBox) {
    if (box && !box->isFocused())
      ActivateModSearchBox(box);
    return;
  }
  auto& now = *battle_holodeck_now;
  battle_holodeck::Click(*battle_summary_current, *player, now.stage->offers, action, now.program);
  if (box && now.program.search.empty())
    box->SetText("");
}

// The number of the action under the mouse in the advisor's window; 0 for none. Later boxes lie over earlier ones.
int32_t BattleAdvisorActionAtMouse()
{
  const auto& view = battle_advisor_sheet.drawn;
  for (size_t i = view ? std::min(view->boxes.size(), battle_advisor_sheet.boxes.size()) : 0; i-- > 0;) {
    if (view->boxes[i].action == 0)
      continue;
    auto* box = battle_advisor_sheet.boxes[i].Get<unity::Image>();
    if (unity::Alive(box) && MouseOver(box->transform()->As<unity::RectTransform>()))
      return view->boxes[i].action;
  }
  return 0;
}

// Every frame while the panel shows, as a click is shorter than the panel's tick: acts on the frame the left button
// goes down over one of the buttons.
void BattleSummaryClick()
{
  if (!battle_summary_visible || !battle_summary_current) {
    battle_summary_mouse_down = false;
    return;
  }
  const bool down           = unity::Input::GetMouseButton(0);
  const bool click          = down && !battle_summary_mouse_down;
  battle_summary_mouse_down = down;
  if (!click)
    return;
  const auto over = [](const il2cpp::GcHandle& handle) {
    auto* rect = handle.Get<unity::RectTransform>();
    return unity::Alive(rect) && MouseOver(rect);
  };
  if (battle_advisor_open && over(battle_advisor_close)) {
    battle_advisor_open = false;
    return;
  }
  // The first boxes of the window are its tabs.
  if (battle_advisor_open)
    for (size_t i = 0; i < battle_advisor::kTabs.size() && i < battle_advisor_sheet.boxes.size(); ++i) {
      auto* box = battle_advisor_sheet.boxes[i].Get<unity::Image>();
      if (!unity::Alive(box) || !MouseOver(box->transform()->As<unity::RectTransform>()))
        continue;
      battle_advisor_tab = static_cast<battle_advisor::Tab>(i);
      return;
    }
  // The window lies over the panel where they meet.
  if (battle_advisor_open && over(battle_advisor_sheet.root)) {
    if (const auto action = BattleAdvisorActionAtMouse(); action == battle_advisor::kAnalysis)
      battle_advisor_analysis = !battle_advisor_analysis;
    else if (action != 0)
      BattleHolodeckClick(action);
    return;
  }
  if (BattleAdvisorKnows() && over(battle_advisor_button)) {
    battle_advisor_open = !battle_advisor_open;
    return;
  }
  if (over(battle_details_button)) {
    battle_details_report = BattleSummaryDetails() ? 0 : battle_summary_pending;
    return;
  }
#if _WIN32
  if (over(battle_summary_button))
    BattleSummaryCopy();
#endif
}

// The report's crew and ship and what else the player has for it, judged again when any of it changed; null while the
// officers and ships are not all read.
const battle_crew::Crew* BattleAdvisorCrewOf(const battle_summary::Summary& summary)
{
  int32_t     version = 0;
  const auto* player  = PlayerRoster(version);
  if (!player)
    return nullptr;
  if (!battle_advisor_crew || battle_advisor_crew->report != battle_summary_pending
      || battle_advisor_crew->version != version) {
    battle_advisor_crew = {battle_summary_pending, version,
                           battle_crew::Assess(summary, player->officers, player->ships)};
    battle_holodeck::Improve(summary, *player, battle_advisor_crew->crew);
    battle_holodeck::Help(summary, *player, battle_advisor_crew->crew);
    battle_advisor_crew->crew.studies = battle_research::Find(summary, *player);
    battle_advisor_crew->crew.fittings = battle_fittings::Find(summary, *player);
    if (summary.sides.size() > 1)
      battle_advisor_crew->crew.tech = battle_effects::TechText(battle_effects::Read(summary, *player));
    // Resources come in all the time: only what they change is worth a line.
    static std::string logged;
    if (auto text = std::format("report {}: {}", battle_summary_pending,
                                battle_advisor::Describe(battle_advisor_crew->crew));
        text != logged) {
      logged = std::move(text);
      spdlog::info("[BattleAdvisor] {}", logged);
    }
  }
  return &battle_advisor_crew->crew;
}

// The holodeck as the player set it up, calculated again when that or the officers changed; null while they are not
// all read.
const battle_holodeck::Stage* BattleHolodeckOf(const battle_summary::Summary& summary)
{
  int32_t     version = 0;
  const auto* player  = PlayerRoster(version);
  if (!player)
    return nullptr;
  auto* box = BattleHolodeckSearch();
  if (!battle_holodeck_now || battle_holodeck_now->report != battle_summary_pending) {
    battle_holodeck_now = {.report  = battle_summary_pending,
                           .version = version,
                           .program = battle_holodeck::Begin(summary, *player),
                           .stage   = std::nullopt};
    if (box)
      box->SetText("");
  }
  auto& now = *battle_holodeck_now;
  if (box)
    now.program.search = std::string(StripAsciiWhitespace(box->text()));
  if (now.stage && now.version == version && now.stage->program == now.program)
    return &*now.stage;
  const bool tried = !now.stage || now.stage->program.seats != now.program.seats
                     || now.stage->program.tier != now.program.tier;
  now.version      = version;
  now.stage        = battle_holodeck::Prepare(summary, *player, now.program);
  if (tried)
    spdlog::info("[Holodeck] report {}: {}", battle_summary_pending, battle_holodeck::Describe(*now.stage));
  return &*now.stage;
}

// Puts the field for the name over its box in the window, and hides it while that is not shown. Built when the
// holodeck is first open, as it takes its font from the window's texts.
void PlaceBattleHolodeckSearch(const battle_summary::View& view, float scale)
{
  const auto place = std::ranges::find(view.boxes, battle_holodeck::kSearchBox, &battle_summary::Box::action);
  auto*      box   = BattleHolodeckSearch();
  if (!box && place != view.boxes.end() && !battle_holodeck_no_search) {
    const char* failure = nullptr;
    box = CreateSearchBox(battle_advisor_sheet.root.Get<unity::RectTransform>(), failure);
    if (!box) {
      battle_holodeck_no_search = true;
      spdlog::warn("[Holodeck] no search field: {}", failure);
      return;
    }
    battle_holodeck_search       = il2cpp::GcHandle::Weak(box);
    battle_holodeck_search_scale = 0;
    if (auto* hint = box->Get<"placeholder", il2cpp::Object*>())
      if (auto* text = hint->As<unity::TMP_Text>())
        text->SetText("Name suchen");
  }
  auto* rect = box ? SearchRectOf(box) : nullptr;
  if (!rect)
    return;
  box->gameObject()->SetActive(place != view.boxes.end());
  if (place == view.boxes.end())
    return;
  rect->Place({0, 1}, {0, 1}, {0, 1}, {place->width * scale, place->height * scale},
              {place->x * scale, -place->y * scale});
  if (battle_holodeck_search_scale != scale) {
    battle_holodeck_search_scale = scale;
    box->SetPointSize(kBattleSummaryFontSize * scale);
  }
}

// The advisor's window above the panel, while the player has it open.
void ShowBattleAdvisor(unity::Transform* parent, float panel_height, float scale)
{
  if (!battle_advisor_open || !BattleAdvisorKnows()) {
    HideBattleSummarySheet(battle_advisor_sheet);
    return;
  }
  const auto* crew      = BattleAdvisorCrewOf(*battle_summary_current);
  const auto  diagnosis = battle_advisor::Diagnose(*battle_summary_current, crew);
  const auto* stage     = battle_advisor_tab == battle_advisor::Tab::kHolodeck
                              ? BattleHolodeckOf(*battle_summary_current)
                              : nullptr;
  const auto  view      = battle_advisor::Window(*battle_summary_current, diagnosis, crew, battle_advisor_tab, stage,
                                                battle_advisor_analysis);
  auto*       root      = battle_advisor_sheet.root.Get<unity::RectTransform>();
  if (!unity::Alive(root))
    return;
  // Above the panel, but never out of the screen.
  auto*      screen = parent->As<unity::RectTransform>();
  // A page taller than the screen shrinks, so that nothing of it is cut off.
  if (screen && view.height > 0)
    scale = std::min(scale, (screen->rect().height - 48) / view.height);
  const auto top    = screen ? screen->rect().height - 24 - view.height * scale : 1e6f;
  const auto bottom = std::max(24.0f, std::min(kBattleSummaryBottom + panel_height + kBattleAdvisorGap * scale, top));
  root->Place({0.5f, 0}, {0.5f, 0}, {0.5f, 0}, {view.width * scale, view.height * scale}, {0, bottom});
  if (auto* close = battle_advisor_close.Get<unity::RectTransform>(); unity::Alive(close)) {
    close->Place({1, 1}, {1, 1}, {1, 1}, {42 * scale, 42 * scale}, {-20 * scale, -18 * scale});
    if (auto* label = close->gameObject()->GetComponentInChildren<unity::TextMeshProUGUI>())
      label->SetFontSize(kBattleSummaryFontSize * scale);
  }
  root->SetAsLastSibling();
  if (ShowBattleSummarySheet(battle_advisor_sheet, view, scale))
    if (battle_advisor_tab == battle_advisor::Tab::kDiagnosis)
      spdlog::info("[BattleAdvisor] report {}: {}", battle_summary_pending, battle_advisor::Describe(diagnosis));
  PlaceBattleHolodeckSearch(view, scale);
}

void BattleSummaryRate(battle_summary::Summary& summary)
{
  const auto& ui = Config::Get().ui;
  summary.rating = ui.battle_rating && battle_summary_pvp_won
                       ? battle_summary::Rate(summary, *battle_summary_pvp_won, ui.battle_rating_limits)
                       : std::nullopt;
  static int64_t logged = 0;
  if (!summary.rating || logged == battle_summary_pending)
    return;
  logged = battle_summary_pending;
  std::string notes;
  for (const auto& note : summary.rating->notes)
    notes += "; " + note;
  spdlog::info("[BattleSummary] report {}: rated {} ({}){}; the game says {}, the first side is {}", logged,
               summary.rating->verdict, summary.rating->reason, notes, *battle_summary_pvp_won ? "won" : "lost",
               summary.sides[0].result);
}

void BattleSummaryFrame()
{
  BattleSummaryClick();
  static Throttle throttle(std::chrono::milliseconds(100));
  if (!throttle.Due())
    return;
  const auto& config = Config::Get();
  auto*       view   = config.ui.battle_summary ? unity::Newest<BattleReportViewController>() : nullptr;
  const bool  shown  = view && CanvasController::OnScreen(view);
  if (!shown && battle_summary_view_shown)
    battle_summary_current.reset();
  battle_summary_view_shown = shown;
  // The game's detailed log covers the report and says it all: the panel steps aside until it closes.
  const bool log_open = shown && view->logShowing();
  auto* parent = shown && !log_open && battle_summary_current ? unity::CanvasRoot(view->transform()) : nullptr;

  auto* panel = battle_summary_sheet.root.Get<unity::RectTransform>();
  if (!unity::Alive(panel))
    panel = nullptr;
  // Hidden without a report, and left behind when the report builds a new canvas.
  if (panel && (!parent || panel->parent() != parent)) {
    HideBattleSummarySheet(battle_summary_sheet);
    HideBattleSummarySheet(battle_advisor_sheet);
    battle_summary_visible = false;
    if (parent)
      panel = nullptr;
  }
  if (!shown) {
    battle_advisor_open   = false;
    battle_details_report = 0;
    battle_holodeck_now.reset();
  }
  if (!parent)
    return;
  if (!panel && !(panel = CreateBattleSummaryPanel(view, parent)))
    return;

  // Without the report's own, the player's undamaged hull as the server last had it.
  if (auto& sides = battle_summary_current->sides;
      sides.size() == 2 && battle_summary_current->armada_players == 0 && sides[0].hull > 0
      && sides[0].hull_full <= 0) {
    int32_t     version = 0;
    const auto* player  = PlayerRoster(version);
    const auto* ship    = player ? battle_crew::detail::FindShip(player->ships, sides[0].ship, sides[0].ship_level)
                                 : nullptr;
    if (ship && ship->level == sides[0].ship_level && ship->full_hull >= sides[0].hull)
      sides[0].hull_full = ship->full_hull;
  }
  // Rated here, so the switch in the settings works on an open report.
  BattleSummaryRate(*battle_summary_current);
  const auto scale  = config.ui.fleet_bar_scale;
  auto       layout = battle_summary::Layout(*battle_summary_current, true, BattleSummaryDetails());
  const auto height = layout.height * scale;
  panel->Place({0.5f, 0}, {0.5f, 0}, {0.5f, 0}, {layout.width * scale, height}, {0, kBattleSummaryBottom});
  ShowBattleSummarySheet(battle_summary_sheet, std::move(layout), scale);
#if _WIN32
  PlaceBattleSummaryButton(battle_summary_button, kBattleSummaryButtonRight, kBattleSummaryButtonWidth, scale, true);
#endif
  // Beside the copy button, where there is one.
  const auto right = kBattleSummaryButtonRight + (kBattleSummaryButtonWidth > 0 ? kBattleSummaryButtonWidth + 12 : 0);
  PlaceBattleSummaryButton(battle_advisor_button, right, kBattleAdvisorButtonWidth, scale, BattleAdvisorKnows());
  PlaceBattleSummaryButton(battle_details_button, right + (BattleAdvisorKnows() ? kBattleAdvisorButtonWidth + 12 : 0),
                           kBattleDetailsButtonWidth, scale, true);
  const char* details = BattleSummaryDetails() ? "– Details" : "+ Details";
  if (auto* label = battle_details_button_label.Get<unity::TMP_Text>();
      unity::Alive(label) && std::string_view(battle_details_button_text) != details) {
    battle_details_button_text = details;
    label->SetText(details);
  }
  ShowBattleAdvisor(parent, height, scale);
  battle_summary_visible = true;
#if _WIN32
  if (std::chrono::steady_clock::now() >= battle_summary_copied_until)
    SetBattleSummaryButtonText(kBattleSummaryCopyText);
#endif
}

void ResetBattleSummary()
{
  battle_summary_pending = 0;
  battle_summary_current.reset();
  battle_summary_view_shown = false;
  battle_summary_visible    = false;
  battle_advisor_open       = false;
  battle_details_report     = 0;
  battle_holodeck_now.reset();
}
} // namespace

const Feature kBattleSummary{"BattleSummary", nullptr, InstallBattleSummary, BattleSummaryFrame, ResetBattleSummary};
