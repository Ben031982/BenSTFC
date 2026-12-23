// [ui] fleet_bar: a compact list of the fleet bar's ships, with status and remaining time, at the side of the system,
// galaxy and station views. A click on a line selects that ship as its number key does, a second click flies the
// camera to it, and the line under the mouse lights up. On the left it starts below the game's job column when that
// reaches down to it, at any resolution and scale, or goes right of it when there is no room below. [shortcuts]
// toggle_fleet_bar hides and shows it. [ui] fleet_notifications sends a Windows notification when one of those ships
// finishes a repair, arrives, fills its cargo hold, stops mining or is destroyed. It only reads what the fleet bar
// already holds; all Unity work runs on the frame tick, and there are no detours of its own.

#include "config.h"
#include "features/briefing.h"
#include "features/features.h"
#include "features/fleet_bar.h"
#include "features/medals.h"
#include "features/overlay_host.h"
#include "shortcuts.h"

#include "game/app.h"
#include "game/fleet.h"
#include "game/hud.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <format>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
// The panel and its label, under the HUD's canvas, so they follow its scale and visibility. Unity destroys them with
// the HUD; they are then built again. Never destroyed: freeing a GC handle in a static destructor can run after the
// runtime has shut down.
auto&       fleet_bar_label = *new il2cpp::GcHandle;
auto&       fleet_bar_text  = *new il2cpp::GcHandle;
auto&       fleet_bar_panel = *new il2cpp::GcHandle;
std::string fleet_bar_shown_text;
// The layout last placed: line count, compact, right side, scale, shift. -1 lines forces the first placement.
int32_t        fleet_bar_placed_lines   = -1;
bool           fleet_bar_placed_compact = false;
bool           fleet_bar_placed_right   = false;
float          fleet_bar_placed_scale   = 0;
unity::Vector2 fleet_bar_placed_shift{};
// The game's job column on the left, looked for at most every 5 s; how the list last made way for it, for the log.
auto&                                 fleet_bar_jobs = *new il2cpp::GcHandle;
std::chrono::steady_clock::time_point fleet_bar_jobs_searched{};
std::string                           fleet_bar_jobs_logged;
// Hidden with toggle_fleet_bar until it is pressed again or the game restarts, with the announcement banner; when it
// was hidden, in Unix seconds.
bool    fleet_bar_hidden    = false;
int64_t fleet_bar_hidden_at = 0;
// Ship names by localisation id: each lookup allocates a managed object.
auto& fleet_bar_names = *new std::unordered_map<int64_t, std::string>;
// The protection marker in a glyph the HUD's font has, looked up once per font.
std::string     fleet_bar_marker = "\u25CF";
il2cpp::Object* fleet_bar_marker_font = nullptr;
// The mining fleets whose cargo and protected cargo the log has, until they stop mining.
auto& fleet_bar_cargo_logged = *new std::unordered_set<int64_t>;
// Each fleet's row at the last tick, by fleet id, to see what changed.
auto& fleet_bar_previous = *new std::unordered_map<int64_t, fleet_bar::Row>;

// The sizes at [ui] fleet_bar_scale 1; the scale multiplies them all.
constexpr std::size_t kFleetBarShips       = 8;
constexpr float       kFleetBarFontSize    = 20;
constexpr float       kFleetBarLineHeight  = 28;
constexpr float       kFleetBarPadding     = 16;
constexpr float       kFleetBarWidth       = 480;
constexpr float       kFleetBarCompactWide = 160;
// From the screen's side, and the top edge at this fraction of its height from the bottom.
constexpr float kFleetBarMargin = 32;
constexpr float kFleetBarTop    = 0.62f;
// Below the game's job column on the left, this far; the list's bottom stays above this fraction of the height, where
// the alliance and mail buttons are, else it goes right of the column.
constexpr float kFleetBarJobsGap   = 16;
constexpr float kFleetBarJobsFloor = 0.13f;

constexpr unity::Color kFleetBarRowIdle{1, 1, 1, 0};
constexpr unity::Color kFleetBarRowHover{0.55f, 0.75f, 1, 0.16f};

// One line per ship behind the text: where a click lands, and what lights up under the mouse. They also keep clicks
// on the panel away from the space view behind it.
struct FleetBarRowHandles {
  il2cpp::GcHandle rect;
  il2cpp::GcHandle image;
};
auto& fleet_bar_rows      = *new il2cpp::GcHandle;
auto& fleet_bar_row_parts = *new std::array<FleetBarRowHandles, kFleetBarShips>;
// The select key of each line shown, top to bottom; the panel shows at all; the line under the mouse, or -1; the left
// button was down at the last frame.
std::vector<int32_t> fleet_bar_row_keys;
bool                 fleet_bar_visible = false;
int32_t              fleet_bar_hovered = -1;
bool                 fleet_bar_mouse   = false;

fleet_bar::Status FleetBarStatus(FleetState state)
{
  using fleet_bar::Status;
  switch (state) {
  case FleetState::IdleInSpace:
    return Status::kIdle;
  case FleetState::Docked:
    return Status::kDocked;
  case FleetState::Mining:
    return Status::kMining;
  case FleetState::Destroyed:
    return Status::kDestroyed;
  case FleetState::Repairing:
    return Status::kRepairing;
  case FleetState::Battling:
    return Status::kBattling;
  case FleetState::WarpCharging:
    return Status::kWarpCharging;
  case FleetState::Warping:
    return Status::kWarping;
  case FleetState::Impulsing:
    return Status::kImpulsing;
  case FleetState::Capturing:
    return Status::kCapturing;
  case FleetState::AutoHunting:
    return Status::kAutoHunting;
  case FleetState::TieringUp:
    return Status::kTieringUp;
  case FleetState::Outposting:
    return Status::kOutposting;
  default:
    return Status::kUnknown;
  }
}

// An auto hunt runs on a status effect, not on the fleet's timer: the hunt's own, else one from an item.
std::optional<int64_t> FleetBarHuntRemaining(FleetPlayerData* fleet)
{
  for (const auto type : {StatusEffectType::AutoHuntingActivated, StatusEffectType::TempAutoHuntingActivated}) {
    StatusEffect* effect = nullptr;
    if (fleet->TryGetStatusEffectData(type, effect) && effect && effect->IsStatusActive())
      return std::max<int64_t>(effect->GetRemainingTimespan().ticks / 10'000'000, 0);
  }
  return std::nullopt;
}

// The timer the state runs on, as fleet sync reads it: the mining slot's while mining, the fleet's own while it
// repairs or travels, the auto hunt's status effect while it hunts. Empty without one.
std::optional<int64_t> FleetBarRemaining(FleetPlayerData* fleet, FleetState state, int64_t now)
{
  if (state == FleetState::AutoHunting)
    return FleetBarHuntRemaining(fleet);
  ITimerData* timer = nullptr;
  if (state == FleetState::Mining)
    timer = fleet->miningSlotTimer();
  else if (state == FleetState::Repairing || state == FleetState::WarpCharging || state == FleetState::Warping
           || state == FleetState::Impulsing)
    timer = fleet->Timer();
  const auto due = timer ? timer->DueTime().UnixSeconds() : std::nullopt;
  if (!due)
    return std::nullopt;
  return std::max<int64_t>(*due - now, 0);
}

// The cargo and the protected cargo of a mining fleet, logged once per mining to compare with the ship's screen.
void FleetBarProtectedCargo(FleetPlayerData* fleet, int32_t key, fleet_bar::Row& row)
{
  auto* hold       = fleet->CargoHoldData();
  auto* current    = hold ? hold->CurrentCargo() : nullptr;
  auto* protected_ = hold ? hold->ProtectedCargoProgress() : nullptr;
  row.cargo           = current ? current->CurrentValue() : 0;
  row.protected_cargo = protected_ ? protected_->MaxValue() : 0;
  if (!fleet_bar_cargo_logged.insert(row.fleet_id).second)
    return;
  spdlog::info("[FleetBar] {} {}: cargo {:.0f} of {:.0f}, protected {:.0f} of {:.0f}", key, row.name, row.cargo,
               current ? current->MaxValue() : 0, protected_ ? protected_->CurrentValue() : 0, row.protected_cargo);
}

std::optional<int32_t> FleetBarCargo(FleetPlayerData* fleet)
{
  auto* hold    = fleet->CargoHoldData();
  auto* current = hold ? hold->CurrentCargo() : nullptr;
  if (!current || current->MaxValue() <= 0)
    return std::nullopt;
  return static_cast<int32_t>(std::clamp(current->CurrentValue() / current->MaxValue(), 0.0, 1.0) * 100);
}

const std::string& FleetBarName(FleetPlayerData* fleet)
{
  const int64_t loca = fleet->Hull() ? fleet->GetLocaId() : 0;
  auto [entry, added] = fleet_bar_names.try_emplace(loca);
  if (added)
    entry->second = LocalizedShipName(loca);
  return entry->second;
}

// The ships in the order of the fleet bar, which is the order of the select-ship keys.
std::vector<fleet_bar::Row> FleetBarRows()
{
  const auto& ui = Config::Get().ui;
  const fleet_bar::ProtectionLimits limits{ui.fleet_bar_protected_yellow, ui.fleet_bar_protected_red};
  auto* bar     = unity::Newest<FleetBarViewController>();
  auto* context = bar ? bar->CanvasContext() : nullptr;
  if (!context)
    return {};
  const int64_t               now = std::time(nullptr);
  std::vector<fleet_bar::Row> rows;
  int32_t                     key = 0;
  for (auto* fleet : il2cpp::Items(context->FleetData())) {
    if (++key > static_cast<int32_t>(kFleetBarShips))
      break;
    if (!fleet || !fleet->HasShip())
      continue;
    const auto state = fleet->CurrentState();
    rows.push_back({
        .key           = key,
        .name          = FleetBarName(fleet),
        .status        = FleetBarStatus(state),
        .remaining     = FleetBarRemaining(fleet, state, now),
        .cargo_percent = state == FleetState::Mining ? FleetBarCargo(fleet) : std::nullopt,
        .fleet_id      = fleet->Id(),
    });
    if (state == FleetState::Mining) {
      auto& row = rows.back();
      FleetBarProtectedCargo(fleet, key, row);
      if (ui.fleet_bar_protected_cargo)
        row.protection = fleet_bar::ProtectionOf(row, limits);
    } else {
      fleet_bar_cargo_logged.erase(fleet->Id());
    }
  }
  return rows;
}

// The rounded key-hint background of the HUD, as the anomaly panel uses it; null leaves a plain rectangle.
unity::Sprite* FleetBarSprite(HudNavigationViewController* nav)
{
  auto* button     = nav->galacticAnomaliesButtonWidget();
  auto* transform  = button ? button->transform() : nullptr;
  auto* parent     = transform ? transform->parent() : nullptr;
  auto* background = parent ? parent->Find("ShortcutKeybindHint/Background") : nullptr;
  auto* object     = background ? background->gameObject() : nullptr;
  auto* image      = object ? object->GetComponent<unity::Image>() : nullptr;
  if (!image)
    return nullptr;
  auto* sprite = image->overrideSprite();
  return sprite ? sprite : image->sprite();
}

// The rounded background from the navigation HUD, remembered for the station views, which have none. Null leaves a
// plain rectangle.
unity::Sprite* FleetBarBackground(HudNavigationViewController* nav)
{
  static auto& remembered = *new il2cpp::GcHandle;
  if (auto* sprite = nav ? FleetBarSprite(nav) : nullptr) {
    if (remembered.Get<unity::Sprite>() != sprite)
      remembered = il2cpp::GcHandle::Strong(sprite);
    return sprite;
  }
  auto* sprite = remembered.Get<unity::Sprite>();
  return unity::Alive(sprite) ? sprite : nullptr;
}

// Builds the panel in the HUD's own font. Null while the HUD's font is not up yet; the next tick tries again.
unity::TMP_Text* CreateFleetBar(const overlay_host::Host& host)
{
  auto* parent = host.parent;
  auto* font   = overlay_host::Font(host);
  if (!font)
    return nullptr;

  il2cpp::GcHandle panel, text;
  auto*            panel_rect = unity::CreateUiObject("CommunityMod_FleetBar", parent, panel);
  if (!panel_rect)
    return nullptr;
  if (auto* image = panel.Get<unity::GameObject>()->AddComponent<unity::Image>()) {
    image->SetColor({0.04f, 0.07f, 0.12f, 0.78f});
    // A click on the panel's edge does not reach the space view either.
    image->SetRaycastTarget(true);
    if (auto* sprite = FleetBarBackground(host.nav); sprite && sprite->pixelsPerUnit() > 0) {
      image->SetSprite(sprite);
      image->SetType(unity::Image::Type::Sliced);
      image->SetPixelsPerUnitMultiplier(100 / sprite->pixelsPerUnit());
    }
  }

  // Before the text, so the lit line is drawn behind it.
  il2cpp::GcHandle rows;
  if (auto* rows_rect = unity::CreateUiObject("FleetBarRows", panel_rect, rows)) {
    for (auto& part : fleet_bar_row_parts) {
      il2cpp::GcHandle row;
      auto*            row_rect = unity::CreateUiObject("FleetBarRow", rows_rect, row);
      auto*            image    = row_rect ? row.Get<unity::GameObject>()->AddComponent<unity::Image>() : nullptr;
      if (!image)
        continue;
      image->SetColor(kFleetBarRowIdle);
      image->SetRaycastTarget(true);
      part.rect  = il2cpp::GcHandle::Strong(row_rect);
      part.image = il2cpp::GcHandle::Strong(image);
    }
    rows.Get<unity::GameObject>()->SetActive(true);
    fleet_bar_rows = il2cpp::GcHandle::Strong(rows_rect);
  }
  fleet_bar_hovered = -1;

  auto* text_rect = unity::CreateUiObject("FleetBarText", panel_rect, text);
  auto* label     = text_rect ? text.Get<unity::GameObject>()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
  if (!label)
    return nullptr;
  label->SetFont(font);
  if (font != fleet_bar_marker_font) {
    fleet_bar_marker_font = font;
    const auto has        = [&](int32_t codepoint) { return font->Call<"HasCharacter", bool>(codepoint); };
    fleet_bar_marker      = has(0x25CF) ? "\u25CF" : has(0x2022) ? "\u2022" : "*";
    spdlog::info("[FleetBar] the protected cargo marker is {}", fleet_bar_marker);
  }
  label->SetAlignment(unity::TMP_Text::Alignment::Left);
  label->SetColor({0.89f, 0.93f, 0.96f, 1});
  label->SetRaycastTarget(false);
  label->SetEnableWordWrapping(false);
  label->SetRichText(true);
  text.Get<unity::GameObject>()->SetActive(true);
  fleet_bar_label = il2cpp::GcHandle::Strong(label);
  fleet_bar_text  = il2cpp::GcHandle::Strong(text_rect);
  fleet_bar_panel = il2cpp::GcHandle::Strong(panel_rect);
  fleet_bar_shown_text.clear();
  fleet_bar_placed_lines = -1;
  return label;
}

// The panel's size for `lines` ships.
unity::Vector2 FleetBarSize(int32_t lines, bool compact, float scale)
{
  return {(compact ? kFleetBarCompactWide : kFleetBarWidth) * scale,
          static_cast<float>(lines) * kFleetBarLineHeight * scale + kFleetBarPadding * scale};
}

// The game's job column, while it shows.
JobQueuePanelViewController* FleetBarJobs()
{
  auto* jobs = fleet_bar_jobs.Get<JobQueuePanelViewController>();
  if (!unity::Alive(jobs)) {
    jobs = nullptr;
    if (std::chrono::steady_clock::now() - fleet_bar_jobs_searched >= std::chrono::seconds(5)) {
      fleet_bar_jobs_searched = std::chrono::steady_clock::now();
      if ((jobs = unity::FindObject<JobQueuePanelViewController>()))
        fleet_bar_jobs = il2cpp::GcHandle::Strong(jobs);
    }
  }
  auto* object = jobs ? jobs->gameObject() : nullptr;
  return object && object->activeInHierarchy() ? jobs : nullptr;
}

// The box around the job column's buttons that show, in `space`: the jobs and the locked slot below them. Walks a few
// levels below the column, skipping what is hidden.
std::optional<unity::Rect> FleetBarJobsBox(JobQueuePanelViewController* jobs, unity::Transform* space)
{
  float left = 0, bottom = 0, right = 0, top = 0;
  bool  found = false;
  auto  visit = [&](auto&& self, unity::Transform* transform, int32_t depth) -> void {
    auto* object = transform ? transform->gameObject() : nullptr;
    if (!object || !object->activeInHierarchy())
      return;
    auto* rect = transform->As<unity::RectTransform>();
    if (rect && object->GetComponent<unity::Selectable>()) {
      const auto box = rect->RectIn(space);
      if (box.width > 1 && box.height > 1) {
        left   = found ? std::min(left, box.x) : box.x;
        bottom = found ? std::min(bottom, box.y) : box.y;
        right  = found ? std::max(right, box.x + box.width) : box.x + box.width;
        top    = found ? std::max(top, box.y + box.height) : box.y + box.height;
        found  = true;
      }
    }
    if (depth < 6)
      for (auto* child : transform->Children())
        self(self, child, depth + 1);
  };
  visit(visit, jobs->transform(), 0);
  if (!found)
    return std::nullopt;
  return unity::Rect{left, bottom, right - left, top - bottom};
}

// How far the list on the left moves from its usual place to stay clear of the game's job column: down below it, or
// right of it when there is no room below. Nothing while the column does not show or lies elsewhere.
unity::Vector2 FleetBarShift(unity::Transform* parent, int32_t lines, bool compact, float scale)
{
  auto*          jobs  = FleetBarJobs();
  auto*          space = parent ? parent->As<unity::RectTransform>() : nullptr;
  const auto     box   = jobs && space ? FleetBarJobsBox(jobs, space) : std::nullopt;
  std::string    how   = "none";
  unity::Vector2 shift{};
  if (box) {
    const auto  own  = space->rect();
    const float top  = own.y + kFleetBarTop * own.height;
    const float left = own.x + kFleetBarMargin;
    const auto  size = FleetBarSize(lines, compact, scale);
    // Only a column whose lower end is on screen and that reaches down to the list's place on its side.
    const bool inside = box->y >= own.y && box->y <= own.y + own.height && box->x >= own.x;
    if (inside && box->y < top && box->x < left + size.x) {
      const float below = std::min(0.0f, box->y - kFleetBarJobsGap - top);
      if (top + below - size.y >= own.y + kFleetBarJobsFloor * own.height) {
        shift = {0, below};
        how   = "below";
      } else {
        shift = {box->x + box->width + kFleetBarJobsGap - left, 0};
        how   = "beside";
      }
    }
    how += std::format(" (job column {:.0f} to {:.0f} wide, {:.0f} to {:.0f} high, screen {:.0f} x {:.0f})", box->x,
                       box->x + box->width, box->y, box->y + box->height, own.width, own.height);
  }
  if (how.substr(0, how.find(' ')) != fleet_bar_jobs_logged) {
    fleet_bar_jobs_logged = how.substr(0, how.find(' '));
    spdlog::info("[FleetBar] the game's job column: list goes {}", how);
  }
  return shift;
}

void PlaceFleetBar(unity::RectTransform* panel, unity::TMP_Text* label, int32_t lines, bool compact, bool right,
                   float scale, unity::Vector2 shift)
{
  if (lines == fleet_bar_placed_lines && compact == fleet_bar_placed_compact && right == fleet_bar_placed_right
      && scale == fleet_bar_placed_scale && shift.x == fleet_bar_placed_shift.x && shift.y == fleet_bar_placed_shift.y)
    return;
  fleet_bar_placed_lines   = lines;
  fleet_bar_placed_compact = compact;
  fleet_bar_placed_right   = right;
  fleet_bar_placed_scale   = scale;
  fleet_bar_placed_shift   = shift;
  const float padding = kFleetBarPadding * scale;
  const auto  size    = FleetBarSize(lines, compact, scale);
  if (right)
    panel->Place({1, kFleetBarTop}, {1, kFleetBarTop}, {1, 1}, size, {-kFleetBarMargin, 0});
  else
    panel->Place({0, kFleetBarTop}, {0, kFleetBarTop}, {0, 1}, size, {kFleetBarMargin + shift.x, shift.y});
  // The text is stretched over the panel, inset by half the padding.
  if (auto* text = fleet_bar_text.Get<unity::RectTransform>(); unity::Alive(text))
    text->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-padding, -padding / 2}, {0, 0});
  // The lines share the text's height evenly and reach a little further to the sides.
  if (auto* rows = fleet_bar_rows.Get<unity::RectTransform>(); unity::Alive(rows))
    rows->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-padding / 2, -padding / 2}, {0, 0});
  for (int32_t i = 0; i < static_cast<int32_t>(kFleetBarShips); ++i) {
    auto* rect   = fleet_bar_row_parts[i].rect.Get<unity::RectTransform>();
    auto* object = unity::Alive(rect) ? rect->gameObject() : nullptr;
    if (!object)
      continue;
    object->SetActive(i < lines);
    if (i >= lines)
      continue;
    const float top    = 1 - static_cast<float>(i) / static_cast<float>(lines);
    const float bottom = 1 - static_cast<float>(i + 1) / static_cast<float>(lines);
    rect->Place({0, bottom}, {1, top}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  }
  label->SetFontSize(kFleetBarFontSize * scale);
}

#if _WIN32
bool FleetNotificationWanted(const FleetNotifications& wanted, fleet_bar::Event event)
{
  using fleet_bar::Event;
  switch (event) {
  case Event::kRepaired:
    return wanted.repaired;
  case Event::kArrived:
    return wanted.arrived;
  case Event::kCargoFull:
    return wanted.cargo_full;
  case Event::kMiningDone:
    return wanted.mining_done;
  case Event::kDestroyed:
    return wanted.destroyed;
  case Event::kProtectedNear:
  case Event::kProtectedExceeded:
    return wanted.protected_cargo;
  }
  return false;
}

// Compares each ship with the last tick. A ship seen for the first time only sets the baseline.
void FleetBarNotify(const std::vector<fleet_bar::Row>& rows)
{
  const auto& ui = Config::Get().ui;
  for (const auto& row : rows) {
    auto [entry, added] = fleet_bar_previous.try_emplace(row.fleet_id, row);
    if (added)
      continue;
    const auto event = fleet_bar::Change(entry->second, row);
    entry->second    = row;
    if (!event || !FleetNotificationWanted(ui.fleet_notifications, *event))
      continue;
    const auto title = fleet_bar::NotificationTitle(row);
    const auto near  = static_cast<int32_t>(std::lround(ui.fleet_bar_protected_yellow * 100));
    const auto text  = fleet_bar::EventText(*event, near);
    const bool quiet = ui.notify_only_in_background && GameWindowActive();
    spdlog::info("[FleetBar] {}: {}{}", title, text, quiet ? " (game in front, no notification)" : "");
    if (!quiet)
      ShowDesktopNotification(title.c_str(), text);
  }
}
#endif

void SetFleetBarRowColor(int32_t row, unity::Color color)
{
  if (row < 0 || row >= static_cast<int32_t>(kFleetBarShips))
    return;
  if (auto* image = fleet_bar_row_parts[row].image.Get<unity::Image>(); unity::Alive(image))
    image->SetColor(color);
}

// Every frame, as a click is shorter than the panel's tick: lights up the line under the mouse and selects its ship
// on the frame the left button goes down.
void FleetBarMouse()
{
  const bool down    = unity::Input::GetMouseButton(0);
  const bool pressed = down && !fleet_bar_mouse;
  fleet_bar_mouse    = down;

  int32_t hovered = -1;
  auto*   rows    = fleet_bar_visible && !AlphaWindowOpen() ? fleet_bar_rows.Get<unity::RectTransform>() : nullptr;
  if (unity::Alive(rows) && MouseOver(rows)) {
    const auto shown = std::min(fleet_bar_row_keys.size(), kFleetBarShips);
    for (std::size_t i = 0; i < shown; ++i) {
      auto* rect = fleet_bar_row_parts[i].rect.Get<unity::RectTransform>();
      if (unity::Alive(rect) && MouseOver(rect)) {
        hovered = static_cast<int32_t>(i);
        break;
      }
    }
  }
  if (hovered != fleet_bar_hovered) {
    SetFleetBarRowColor(fleet_bar_hovered, kFleetBarRowIdle);
    SetFleetBarRowColor(hovered, kFleetBarRowHover);
    fleet_bar_hovered = hovered;
  }
  if (pressed && hovered >= 0)
    SelectFleetBarShip(fleet_bar_row_keys[hovered] - 1);
}

void FleetBarFrame()
{
  const auto& config = Config::Get();
  unity::Key::Poll();
  FleetBarMouse();
  if ((config.ui.fleet_bar || config.ui.announcements) && config.control.hotkeys_enabled
      && !unity::Key::IsInputFocused() && Shortcut::IsDown(Action::kToggleFleetBar)) {
    fleet_bar_hidden    = !fleet_bar_hidden;
    fleet_bar_hidden_at = fleet_bar_hidden ? std::time(nullptr) : 0;
    spdlog::info("[FleetBar] overlays {}", fleet_bar_hidden ? "hidden" : "shown");
  }

  static Throttle throttle(std::chrono::milliseconds(500));
  if (!throttle.Due())
    return;
  const auto host   = config.ui.fleet_bar && !fleet_bar_hidden ? overlay_host::Find() : overlay_host::Host{};
  auto*      parent = host.parent;
#if _WIN32
  const bool notify = config.ui.fleet_notifications.AnyShip();
#else
  const bool notify = false;
#endif
  auto rows = parent || notify ? FleetBarRows() : std::vector<fleet_bar::Row>{};
  fleet_bar_visible = false;
#if _WIN32
  if (notify)
    FleetBarNotify(rows);
#endif
  if (!parent)
    rows.clear();

  auto* label = fleet_bar_label.Get<unity::TMP_Text>();
  auto* panel = fleet_bar_panel.Get<unity::RectTransform>();
  if (!unity::Alive(label) || !unity::Alive(panel))
    label = nullptr;
  // Hidden without ships or a HUD, and left behind when the HUD builds a new canvas.
  if (label && (rows.empty() || panel->parent() != parent)) {
    if (auto* object = label->ParentObject())
      object->SetActive(false);
    if (parent && panel->parent() != parent)
      label = nullptr;
  }
  if (rows.empty())
    return;
  if (!label && !(label = CreateFleetBar(host)))
    return;
  panel = fleet_bar_panel.Get<unity::RectTransform>();

  const bool compact = config.ui.fleet_bar_compact;
  if (auto text = fleet_bar::Text(rows, compact, fleet_bar_marker); text != fleet_bar_shown_text) {
    fleet_bar_shown_text = std::move(text);
    label->SetText(fleet_bar_shown_text);
  }
  fleet_bar_row_keys.clear();
  for (const auto& row : rows)
    fleet_bar_row_keys.push_back(row.key);
  const bool right = config.ui.fleet_bar_side == FleetBarSide::kRight;
  const auto lines = static_cast<int32_t>(rows.size());
  // On the left it makes way for the game's job column; on the right nothing is in its way.
  const auto shift = right ? unity::Vector2{} : FleetBarShift(parent, lines, compact, config.ui.fleet_bar_scale);
  PlaceFleetBar(panel, label, lines, compact, right, config.ui.fleet_bar_scale, shift);
  if (auto* object = label->ParentObject())
    object->SetActive(true);
  fleet_bar_visible = true;
}
} // namespace

const Feature kFleetBar{"FleetBar", nullptr, nullptr, FleetBarFrame};

int64_t ModOverlaysHiddenAt()
{ return fleet_bar_hidden_at; }

std::vector<fleet_bar::Row> BridgeShips()
{ return FleetBarRows(); }

std::vector<briefing::Ship> BriefingShips()
{
  using briefing::ShipState;
  auto* bar     = unity::Newest<FleetBarViewController>();
  auto* context = bar ? bar->CanvasContext() : nullptr;
  if (!context)
    return {};
  std::vector<briefing::Ship> ships;
  int32_t                     key = 0;
  for (auto* fleet : il2cpp::Items(context->FleetData())) {
    if (++key > static_cast<int32_t>(kFleetBarShips))
      break;
    if (!fleet || !fleet->HasShip())
      continue;
    const auto state = fleet->CurrentState();
    // A ship stops mining once its hold is full and waits at the node.
    const bool full = (state == FleetState::Mining || state == FleetState::IdleInSpace)
                      && FleetBarCargo(fleet).value_or(0) >= 100;
    ships.push_back({.key   = key,
                     .name  = FleetBarName(fleet),
                     .state = full                                ? ShipState::kCargoFull
                              : state == FleetState::IdleInSpace ? ShipState::kIdleInSpace
                              : state == FleetState::Docked      ? ShipState::kDocked
                              : state == FleetState::Destroyed   ? ShipState::kDestroyed
                                                                 : ShipState::kBusy});
  }
  return ships;
}

float BriefingRightEdge()
{
  const auto& ui = Config::Get().ui;
  if (!ui.fleet_bar || fleet_bar_hidden || ui.fleet_bar_side != FleetBarSide::kRight)
    return 0;
  return kFleetBarMargin + (ui.fleet_bar_compact ? kFleetBarCompactWide : kFleetBarWidth) * ui.fleet_bar_scale;
}

std::vector<medals::FleetCargo> MedalFleets()
{
  using medals::FleetMode;
  auto* bar     = unity::Newest<FleetBarViewController>();
  auto* context = bar ? bar->CanvasContext() : nullptr;
  if (!context)
    return {};
  std::vector<medals::FleetCargo> fleets;
  for (auto* fleet : il2cpp::Items(context->FleetData())) {
    if (fleets.size() >= kFleetBarShips)
      break;
    if (!fleet || !fleet->HasShip() || fleet->CurrentState() == FleetState::Unknown)
      continue;
    const auto state   = fleet->CurrentState();
    auto*      hold    = fleet->CargoHoldData();
    auto*      current = hold ? hold->CurrentCargo() : nullptr;
    fleets.push_back({.id    = fleet->Id(),
                      .mode  = state == FleetState::Mining                                         ? FleetMode::kMining
                               : state == FleetState::Docked || state == FleetState::TieringUp     ? FleetMode::kDocked
                               : state == FleetState::Destroyed || state == FleetState::Repairing ? FleetMode::kLost
                                                                                                   : FleetMode::kOther,
                      .cargo = current ? static_cast<int64_t>(current->CurrentValue()) : 0,
                      .name  = FleetBarName(fleet)});
  }
  return fleets;
}
