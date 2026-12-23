// The NGO settings panel: ALT-E ([shortcuts] toggle_settings) opens it over the HUD in the galaxy, system and station
// views.
// Its first tab switches and steps the [ngo] settings for what the mod shows, its second the Windows notifications and
// reminders, its third edits the territory defenses and, for the admiral and a commodore, posts the alliance
// announcement, its fourth takes the next.spocks.club sync token. Built with the War Edition (NGO_WAR), its fifth is
// the war mode: the switch, the enemy alliances and the players looked for; while the war mode is on, a sixth tab
// shows the raid list of the stations scanned. Every change rewrites only its own setting in the settings file,
// keeping the rest as the player wrote it, and applies it at once. The panel reads its own clicks each frame; Unity
// work runs on the frame tick.

#include "config.h"
#include "config_save.h"
#include "features/announcements.h"
#include "features/briefing.h"
#include "features/daily_reminders.h"
#include "features/features.h"
#include "features/ngo_settings.h"
#include "features/overlay_host.h"
#include "features/territory_schedule.h"
#include "features/update_check.h"
#ifdef NGO_WAR
#include "features/raid_list.h"
#include "features/war_mode.h"
#endif
#include "file.h"
#include "shortcuts.h"
#include "text.h"
#include "version.h"

#include "game/app.h"
#include "game/hud.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if _WIN32
#include <Windows.h>
#include <shellapi.h>
#endif

namespace
{
// A setting the first tab changes, in the order shown: the left column, then the right.
enum class SettingKind : uint8_t {
  kBool,
  kNumber,
  kSide,
  kNotification,
  // The peace shield reminder: on or off, and which lead times.
  kShieldSwitch,
  kShieldChoice,
  // A reminder with one lead time from `choices`, 0 for off: on or off, and which lead time.
  kLeadSwitch,
  kLeadChoice,
  // No setting: a button that opens the briefing's card.
  kBriefing,
  // A switch with a button beside it that opens the page beside the game.
  kBridge,
};

// Where a setting stands: the tab (general or notifications) and the column.
enum class SettingSpot : uint8_t {
  kGeneralLeft,
  kGeneralRight,
  kNotifyLeft,
  kNotifyRight,
};

struct SettingItem {
  SettingSpot spot;
  const char* group;
  const char* label;
  // The key in [ngo].
  const char* key;
  SettingKind kind;
  // A number's step, limits, and decimals in the file; shown in percent of 1.
  double  step     = 0;
  double  min      = 0;
  double  max      = 0;
  int32_t decimals = 0;
  bool    percent  = false;
  // The value: 0 or 1 for a switch, 1 for the right side.
  double (*get)(const Config&) = nullptr;
  // For a notification: which one.
  bool FleetNotifications::* notification = nullptr;
  // For a reminder's lead time: the ones to step through, and the one it starts from when switched on.
  std::span<const int32_t> choices{};
  int32_t                  fallback = 0;
};

const SettingItem kSettingItems[] = {
    // General, left: what the mod draws over the game.
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Anzeigen", "fleet_bar", SettingKind::kBool, 0, 0, 0, 0, false,
     [](const Config& c) { return c.ui.fleet_bar ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Seite", "fleet_bar_side", SettingKind::kSide, 0, 0, 0, 0, false,
     [](const Config& c) { return c.ui.fleet_bar_side == FleetBarSide::kRight ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Kompakt", "fleet_bar_compact", SettingKind::kBool, 0, 0, 0, 0, false,
     [](const Config& c) { return c.ui.fleet_bar_compact ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Größe", "fleet_bar_scale", SettingKind::kNumber, 0.1, 0.5, 2.5, 1,
     false, [](const Config& c) { return static_cast<double>(c.ui.fleet_bar_scale); }},
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Geschützte Fracht markieren", "fleet_bar_protected_cargo",
     SettingKind::kBool, 0, 0, 0, 0, false, [](const Config& c) { return c.ui.fleet_bar_protected_cargo ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Gelb ab (geschützte Fracht)", "fleet_bar_protected_yellow",
     SettingKind::kNumber, 0.05, 0.5, 2, 2, true,
     [](const Config& c) { return static_cast<double>(c.ui.fleet_bar_protected_yellow); }},
    {SettingSpot::kGeneralLeft, "Flottenleiste", "Rot ab (geschützte Fracht)", "fleet_bar_protected_red",
     SettingKind::kNumber, 0.05, 0.5, 2, 2, true,
     [](const Config& c) { return static_cast<double>(c.ui.fleet_bar_protected_red); }},
    {SettingSpot::kGeneralLeft, "Verteidigungs-Timer", "Anzeigen", "defense_timer", SettingKind::kBool, 0, 0, 0, 0,
     false, [](const Config& c) { return c.graphics.defense_timer ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Verteidigungs-Timer", "Größe", "defense_timer_scale", SettingKind::kNumber, 0.1, 0.5,
     3.0, 1, false, [](const Config& c) { return static_cast<double>(c.graphics.defense_timer_scale); }},
    {SettingSpot::kGeneralLeft, "Galaxie-Zoom", "Weite", "galaxy_zoom", SettingKind::kNumber, 0.5, 1, 10, 1, false,
     [](const Config& c) { return static_cast<double>(c.graphics.galaxy_zoom); }},
    {SettingSpot::kGeneralLeft, "Galaxie-Zoom", "Tempo", "galaxy_zoom_speed", SettingKind::kNumber, 0.5, 0.5, 10, 1,
     false, [](const Config& c) { return static_cast<double>(c.graphics.galaxy_zoom_speed); }},
    {SettingSpot::kGeneralLeft, "Fenster und Updates", "Position und Größe merken", "remember_window",
     SettingKind::kBool, 0, 0, 0, 0, false, [](const Config& c) { return c.graphics.remember_window ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Fenster und Updates", "Auf neue NGO-Version prüfen", "update_check",
     SettingKind::kBool, 0, 0, 0, 0, false, [](const Config& c) { return c.ui.update_check ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Lagebericht", "Nach dem Einloggen zeigen", "briefing", SettingKind::kBool, 0, 0, 0, 0,
     false, [](const Config& c) { return c.ui.briefing ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralLeft, "Lagebericht", "Jetzt ansehen", "briefing", SettingKind::kBriefing, 0, 0, 0, 0, false,
     [](const Config&) { return 0.0; }},
    // General, right: buttons and panels the mod adds to the game's screens.
    {SettingSpot::kGeneralRight, "Kampf", "Kampfzusammenfassung", "battle_summary", SettingKind::kBool, 0, 0, 0, 0,
     false, [](const Config& c) { return c.ui.battle_summary ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Kampf", "Kampfwertung bei PvP", "battle_rating", SettingKind::kBool, 0, 0, 0, 0,
     false, [](const Config& c) { return c.ui.battle_rating ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Kampf", "Statistik (Knopf im Profil)", "session_stats", SettingKind::kBool, 0,
     0, 0, 0, false, [](const Config& c) { return c.ui.session_stats ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Kampf", "Neue NGO-Orden melden", "medal_notice", SettingKind::kBool, 0, 0, 0, 0,
     false, [](const Config& c) { return c.ui.medal_notice ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Raffinerie", "Alle Reiter raffinieren", "refinery_all", SettingKind::kBool, 0, 0, 0,
     0, false, [](const Config& c) { return c.ui.refinery_all ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Offizier-Voreinstellungen", "Eigene Reiter und Reihenfolge", "officer_tabs",
     SettingKind::kBool, 0, 0, 0, 0, false, [](const Config& c) { return c.ui.officer_tabs ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Ankündigungen", "Anzeigen", "announcements", SettingKind::kBool, 0, 0, 0, 0, false,
     [](const Config& c) { return c.ui.announcements ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Ankündigungen", "Höchstens Tage", "announcement_max_days", SettingKind::kNumber, 1, 1,
     365, 0, false, [](const Config& c) { return static_cast<double>(c.ui.announcement_max_days); }},
    {SettingSpot::kGeneralRight, "Ladebildschirm", "Eigene Tipps ersetzen die Spiel-Tipps", "loader_tips_replace",
     SettingKind::kBool, 0, 0, 0, 0, false, [](const Config& c) { return c.graphics.loader_tips_replace ? 1.0 : 0.0; }},
    {SettingSpot::kGeneralRight, "Ladebildschirm", "Anteil der Spiel-Tipps", "loader_tips_game_share",
     SettingKind::kNumber, 0.1, 0, 1, 1, true,
     [](const Config& c) { return static_cast<double>(c.graphics.loader_tips_game_share); }},
    {SettingSpot::kGeneralRight, "Die Brücke (Seite im Browser)", "Aktuell halten", "bridge", SettingKind::kBridge, 0,
     0, 0, 0, false, [](const Config& c) { return c.ui.bridge ? 1.0 : 0.0; }},
    // Notifications, left: the ones sent when something happens.
    {SettingSpot::kNotifyLeft, "Allgemein", "Nur wenn das Spiel im Hintergrund ist", "notify_only_in_background",
     SettingKind::kBool, 0, 0, 0, 0, false, [](const Config& c) { return c.ui.notify_only_in_background ? 1.0 : 0.0; }},
    {SettingSpot::kNotifyLeft, "Flotte", "Reparatur fertig", "fleet_notifications", SettingKind::kNotification, 0, 0, 0,
     0, false, nullptr, &FleetNotifications::repaired},
    {SettingSpot::kNotifyLeft, "Flotte", "Angekommen", "fleet_notifications", SettingKind::kNotification, 0, 0, 0, 0,
     false, nullptr, &FleetNotifications::arrived},
    {SettingSpot::kNotifyLeft, "Flotte", "Frachtraum voll", "fleet_notifications", SettingKind::kNotification, 0, 0, 0,
     0, false, nullptr, &FleetNotifications::cargo_full},
    {SettingSpot::kNotifyLeft, "Flotte", "Geschützte Fracht gelb/rot", "fleet_notifications",
     SettingKind::kNotification, 0, 0, 0, 0, false, nullptr, &FleetNotifications::protected_cargo},
    {SettingSpot::kNotifyLeft, "Flotte", "Abbau fertig", "fleet_notifications", SettingKind::kNotification, 0, 0, 0, 0,
     false, nullptr, &FleetNotifications::mining_done},
    {SettingSpot::kNotifyLeft, "Flotte", "Schiff zerstört", "fleet_notifications", SettingKind::kNotification, 0, 0, 0,
     0, false, nullptr, &FleetNotifications::destroyed},
    {SettingSpot::kNotifyLeft, "Station", "Bau fertig", "fleet_notifications", SettingKind::kNotification, 0, 0, 0, 0,
     false, nullptr, &FleetNotifications::building},
    {SettingSpot::kNotifyLeft, "Station", "Forschung fertig", "fleet_notifications", SettingKind::kNotification, 0, 0,
     0, 0, false, nullptr, &FleetNotifications::research},
    {SettingSpot::kNotifyLeft, "Station", "Schiffsbau fertig", "fleet_notifications", SettingKind::kNotification, 0, 0,
     0, 0, false, nullptr, &FleetNotifications::ship_built},
    {SettingSpot::kNotifyLeft, "Station", "Schiffsaufstieg fertig", "fleet_notifications", SettingKind::kNotification,
     0, 0, 0, 0, false, nullptr, &FleetNotifications::ship_tier_up},
    {SettingSpot::kNotifyLeft, "Station", "Außeneinsatz fertig", "fleet_notifications", SettingKind::kNotification, 0,
     0, 0, 0, false, nullptr, &FleetNotifications::away_team},
    // Notifications, right: the reminders with a lead time, each followed by its lead time.
    {SettingSpot::kNotifyRight, "Erinnerungen", "Friedensschild läuft ab", "shield_reminders",
     SettingKind::kShieldSwitch, 0, 0, 0, 0, false,
     [](const Config& c) { return c.ui.shield_reminders.empty() ? 0.0 : 1.0; }},
    {SettingSpot::kNotifyRight, "Erinnerungen", "Erinnern", "shield_reminders", SettingKind::kShieldChoice, 0, 0, 0, 0,
     false,
     [](const Config& c) { return static_cast<double>(territory_schedule::ShieldChoice(c.ui.shield_reminders)); }},
    {SettingSpot::kNotifyRight, "Erinnerungen", "Tagestruhen nicht abgeholt", "chest_reminder",
     SettingKind::kLeadSwitch, 0, 0, 0, 0, false,
     [](const Config& c) { return static_cast<double>(c.ui.chest_reminder); }, nullptr, daily_reminders::kChestChoices,
     daily_reminders::kChestDefault},
    {SettingSpot::kNotifyRight, "Erinnerungen", "Vorlauf", "chest_reminder", SettingKind::kLeadChoice, 0, 0, 0, 0,
     false, [](const Config& c) { return static_cast<double>(c.ui.chest_reminder); }, nullptr,
     daily_reminders::kChestChoices, daily_reminders::kChestDefault},
    {SettingSpot::kNotifyRight, "Erinnerungen", "Buff läuft ab", "buff_reminder", SettingKind::kLeadSwitch, 0, 0, 0, 0,
     false, [](const Config& c) { return static_cast<double>(c.ui.buff_reminder); }, nullptr,
     daily_reminders::kBuffChoices, daily_reminders::kBuffDefault},
    {SettingSpot::kNotifyRight, "Erinnerungen", "Vorlauf", "buff_reminder", SettingKind::kLeadChoice, 0, 0, 0, 0, false,
     [](const Config& c) { return static_cast<double>(c.ui.buff_reminder); }, nullptr, daily_reminders::kBuffChoices,
     daily_reminders::kBuffDefault},
    {SettingSpot::kNotifyRight, "Shop", "Gratis-Truhen bereit", "free_chests", SettingKind::kBool, 0, 0, 0, 0, false,
     [](const Config& c) { return c.ui.free_chests ? 1.0 : 0.0; }},
};

double SettingValue(const SettingItem& item, const Config& config)
{
  if (item.kind == SettingKind::kNotification)
    return config.ui.fleet_notifications.*item.notification ? 1.0 : 0.0;
  return item.get(config);
}

// What a click on a control does.
enum class SettingsAction : uint8_t {
  kClose,
  kTab,
  kToggle,
  kStep,
  kSide,
  kOpenFile,
  kDay,
  kTime,
  kDelete,
  kAdd,
  kSend,
  kEnd,
  kSaveToken,
  kRemoveToken,
  kOpenRelease,
  kGameDefenses,
  kNameGame,
  kWarSwitch,
  kWarAddAlliance,
  kWarRemoveAlliance,
  kWarFromDiplomacy,
  kWarCopyBases,
  kWarAddPlayer,
  kWarRemovePlayer,
  kRaidEnemiesOnly,
  kRaidRemove,
  kRaidClear,
  kBriefing,
  kBridge,
  kErrorReport,
};

struct SettingsControl {
  il2cpp::GcHandle rect;
  SettingsAction   action;
  // The setting, the defense or the tab.
  int32_t index = 0;
  // -1 or 1 for a step; the side for kSide.
  int32_t direction = 0;
};

// The panel stays on the HUD's canvas while open; its content is built anew after every change.
bool     settings_open    = false;
bool     settings_rebuild = true;
int32_t  settings_tab     = 0;
bool     settings_mouse   = false;
auto&    settings_panel   = *new il2cpp::GcHandle;
auto&    settings_content = *new il2cpp::GcHandle;
auto&    settings_font    = *new il2cpp::GcHandle;
auto&    settings_controls = *new std::vector<SettingsControl>;
// The defenses' system name fields, by row, and the row whose field had focus at the last frame.
auto&    settings_names       = *new std::vector<il2cpp::GcHandle>;
int32_t  settings_name_focus  = -1;
auto&    settings_announce    = *new il2cpp::GcHandle;
// The announcement typed but not sent, kept while the panel is built again.
auto&    settings_draft       = *new std::optional<std::string>;
// The sync token field. What is typed there is never kept or shown again.
auto&    settings_token       = *new il2cpp::GcHandle;
// The war mode tab's fields for a new enemy alliance and a new player.
auto&    settings_war_alliance = *new il2cpp::GcHandle;
auto&    settings_war_player   = *new il2cpp::GcHandle;
// The raid list tab: the players its rows remove, the list and minute it was built from, and until when a second
// click on "Liste leeren" clears it.
auto&                                 settings_raid_users   = *new std::vector<std::string>;
uint64_t                              settings_raid_version = 0;
int64_t                               settings_raid_minute  = 0;
std::chrono::steady_clock::time_point settings_raid_clear_until{};
// The panel is on screen.
bool     settings_visible     = false;
// The settings the panel shows; a reload, also after an edit in the file, builds it again.
const Config* settings_built_from = nullptr;
// The last change, shown at the bottom for a few seconds.
auto&    settings_status = *new std::string;
std::chrono::steady_clock::time_point settings_status_until;
// After a post, the alliance tab is built again once chat has taken it up.
std::chrono::steady_clock::time_point settings_refresh_at;
// The announcement command waiting to be sent, for the status line.
std::string settings_posting;

// The sizes at scale 1.
constexpr float kSettingsWidth   = 1040;
constexpr float kSettingsPadding = 28;
constexpr float kSettingsRow     = 34;
constexpr float kSettingsHeader  = 40;
constexpr float kSettingsText    = 18;
constexpr float kSettingsColumn  = (kSettingsWidth - 2 * kSettingsPadding - 44) / 2;
constexpr float kSettingsTop     = 140;

constexpr unity::Color kSettingsBackground{0.04f, 0.07f, 0.12f, 0.96f};
constexpr unity::Color kSettingsWhite{0.89f, 0.93f, 0.96f, 1};
constexpr unity::Color kSettingsGrey{0.56f, 0.64f, 0.72f, 1};
constexpr unity::Color kSettingsGreen{0.37f, 0.88f, 0.48f, 1};
constexpr unity::Color kSettingsOn{0.11f, 0.35f, 0.21f, 1};
constexpr unity::Color kSettingsOff{0.16f, 0.2f, 0.26f, 1};
constexpr unity::Color kSettingsButton{0.12f, 0.25f, 0.42f, 1};
constexpr unity::Color kSettingsTabOff{0.09f, 0.14f, 0.23f, 1};
constexpr unity::Color kSettingsLine{0.13f, 0.2f, 0.29f, 1};
constexpr unity::Color kSettingsRedBox{0.29f, 0.14f, 0.16f, 1};
constexpr unity::Color kSettingsRed{1, 0.54f, 0.54f, 1};
constexpr unity::Color kSettingsInput{0.07f, 0.11f, 0.17f, 1};
constexpr unity::Color kSettingsNotice{0.23f, 0.19f, 0.08f, 1};
constexpr unity::Color kSettingsNoticeEdge{1, 0.78f, 0.34f, 1};
constexpr unity::Color kSettingsNoticeText{1, 0.9f, 0.66f, 1};
constexpr unity::Color kSettingsNoticeButton{0.42f, 0.33f, 0.09f, 1};
// The war mode's red: only its tab is red, dimmed while the war mode is off.
constexpr unity::Color kWarRed{0.70f, 0.14f, 0.10f, 1};
constexpr unity::Color kWarDim{0.29f, 0.10f, 0.09f, 1};
constexpr unity::Color kWarTab{0.23f, 0.08f, 0.07f, 1};
constexpr unity::Color kWarHeader{0.36f, 0.07f, 0.05f, 1};
constexpr unity::Color kWarHeaderOff{0.18f, 0.08f, 0.07f, 1};
constexpr unity::Color kWarStripe{1, 0.23f, 0.18f, 1};
constexpr unity::Color kWarText{1, 0.42f, 0.37f, 1};
constexpr unity::Color kWarSoft{0.85f, 0.64f, 0.61f, 1};
constexpr unity::Color kWarLight{1, 0.85f, 0.83f, 1};
constexpr unity::Color kWarRemoveText{1, 0.70f, 0.67f, 1};
constexpr unity::Color kWarGold{1, 0.84f, 0.29f, 1};
constexpr unity::Color kWarGoldOld{0.66f, 0.57f, 0.31f, 1};
constexpr unity::Color kWarBlue{0.50f, 0.71f, 1, 1};
constexpr unity::Color kWarOld{0.49f, 0.54f, 0.59f, 1};

// The update notice above the tabs moves everything below it down by this much.
constexpr float kSettingsNoticeHeight = 46;

unity::Color SettingsFaded(unity::Color color, bool enabled)
{
  if (!enabled)
    color.a *= 0.35f;
  return color;
}

// TMP_InputField.ContentType: Password shows asterisks and keeps the text from being copied out.
enum class SettingsContentType : int32_t {
  kStandard = 0,
  kPassword = 7,
};

// UnityEngine.UI.RectMask2D: clips an input field's text to its box.
struct SettingsRectMask : unity::Behaviour {
  using Class = il2cpp::Class<"UnityEngine.UI", "UnityEngine.UI", "RectMask2D">;
};

// The panel's building blocks, placed from the top left of `parent` at the panel's scale.
struct SettingsBuilder {
  unity::Transform* parent;
  il2cpp::Object*   font;
  float             scale;
  // Added to y for what goes straight onto the panel, so the update notice can push the rest down.
  float shift = 0;
  // Lays a tab out for its height only and creates nothing.
  bool measure = false;

  unity::RectTransform* Rect(const char* name, float x, float y, float w, float h, unity::Transform* in = nullptr)
  {
    if (measure)
      return nullptr;
    il2cpp::GcHandle root;
    auto*            rect = unity::CreateUiObject(name, in ? in : parent, root);
    if (!rect)
      return nullptr;
    const float top = in ? y : y + shift;
    rect->Place({0, 1}, {0, 1}, {0, 1}, {w * scale, h * scale}, {x * scale, -top * scale});
    return rect;
  }

  static void Show(unity::RectTransform* rect)
  {
    if (auto* object = rect ? rect->gameObject() : nullptr)
      object->SetActive(true);
  }

  unity::TMP_Text* Text(float x, float y, float w, float h, std::string_view text, float size, unity::Color color,
                        bool center = false, unity::Transform* in = nullptr)
  {
    auto* rect  = Rect("NgoText", x, y, w, h, in);
    auto* label = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label)
      return nullptr;
    label->SetFont(font);
    label->SetFontSize(size * scale);
    label->SetColor(color);
    label->SetAlignment(center ? unity::TMP_Text::Alignment::Center : unity::TMP_Text::Alignment::Left);
    label->SetRaycastTarget(false);
    label->SetEnableWordWrapping(false);
    label->SetRichText(true);
    label->SetText(text);
    Show(rect);
    return label;
  }

  unity::RectTransform* Box(float x, float y, float w, float h, unity::Color color, bool raycast = false)
  {
    auto* rect = Rect("NgoBox", x, y, w, h);
    if (auto* image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr) {
      image->SetColor(color);
      image->SetRaycastTarget(raycast);
    }
    Show(rect);
    return rect;
  }

  // A box with a centred label that does `action` when clicked, unless disabled.
  void Button(float x, float y, float w, float h, std::string_view label, unity::Color background,
              unity::Color color, SettingsAction action, int32_t index = 0, int32_t direction = 0,
              bool enabled = true)
  {
    auto* rect = Box(x, y, w, h, SettingsFaded(background, enabled), true);
    if (!rect)
      return;
    Text(0, 0, w, h, label, kSettingsText * 0.85f, SettingsFaded(color, enabled), true, rect);
    if (enabled)
      settings_controls.push_back({il2cpp::GcHandle::Strong(rect), action, index, direction});
  }

  // A one-line text field the game's UI types into.
  unity::TMP_InputField* Input(float x, float y, float w, float h, const std::string& text, int32_t limit,
                               bool enabled, bool password = false)
  {
    auto* rect   = Rect("NgoInput", x, y, w, h);
    auto* object = rect ? rect->gameObject() : nullptr;
    auto* image  = object ? object->AddComponent<unity::Image>() : nullptr;
    if (!image)
      return nullptr;
    image->SetColor(SettingsFaded(kSettingsInput, enabled));
    image->SetRaycastTarget(true);
    il2cpp::GcHandle area_root;
    auto*            area = unity::CreateUiObject("Text Area", rect, area_root);
    if (!area)
      return nullptr;
    area->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-20 * scale, -4 * scale}, {0, 0});
    area->gameObject()->AddComponent<SettingsRectMask>();
    auto* label = Text(0, 0, 0, 0, "", kSettingsText, SettingsFaded(kSettingsWhite, enabled), false, area);
    if (!label)
      return nullptr;
    if (auto* label_rect = label->gameObject()->GetComponent<unity::RectTransform>())
      label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
    label->SetRichText(false);
    Show(area);

    auto* field = object->AddComponent<unity::TMP_InputField>();
    if (!field)
      return nullptr;
    field->Set<"textViewport">(static_cast<il2cpp::Object*>(area));
    field->Set<"textComponent">(static_cast<il2cpp::Object*>(label));
    field->Set<"targetGraphic">(static_cast<il2cpp::Object*>(image));
    if (password)
      field->Set<"contentType">(SettingsContentType::kPassword);
    field->Set<"characterLimit">(limit);
    field->Set<"customCaretColor">(true);
    field->Set<"caretColor">(kSettingsWhite);
    field->Set<"caretWidth">(2);
    field->Set<"selectionColor">(unity::Color{0.36f, 0.56f, 0.84f, 0.5f});
    field->Set<"text">(il2cpp::NewString(text));
    field->Set<"interactable">(enabled);
    Show(rect);
    return field;
  }
};

std::string SettingsFieldText(unity::TMP_InputField* field)
{ return field ? il2cpp::ToUtf8(field->Get<"text", Il2CppString*>()) : std::string(); }

void SetSettingsStatus(std::string text, std::chrono::seconds shown = std::chrono::seconds(5))
{
  settings_status       = std::move(text);
  settings_status_until = std::chrono::steady_clock::now() + shown;
  settings_rebuild      = true;
}

// The settings file as it is on disk. Nothing when it cannot be read, which is not the same as an empty file: saving
// over that would drop every other setting.
std::optional<std::string> ReadSettingsText()
{
  try {
    return ReadConfigText(File::Path(File::Config()));
  } catch (const std::exception& error) {
    spdlog::warn("[Settings] could not read {}: {}", File::Config(), error.what());
    return std::nullopt;
  }
}

// Replaces `original`, the settings file as it was read, with `written` in one step. The file stays as it is when it
// has changed since or anything fails.
bool ReplaceSettingsFile(const std::string& written, const std::string& original)
{
  try {
    if (written == original || ReplaceConfigText(File::Path(File::Config()), written, original))
      return true;
    spdlog::warn("[Settings] {} changed while saving", File::Config());
  } catch (const std::exception& error) {
    spdlog::warn("[Settings] could not replace {}: {}", File::Config(), error.what());
  }
  return false;
}

// Writes `key = value` into [ngo] of the settings file and applies it.
bool WriteSetting(std::string_view key, std::string_view value, std::string_view what)
{
  const auto text = ReadSettingsText();
  if (!text || !ReplaceSettingsFile(ngo_settings::SetValue(*text, "ngo", key, value), *text)) {
    spdlog::warn("[Settings] could not write {} to {}", key, File::Config());
    SetSettingsStatus("Speichern hat nicht geklappt");
    return false;
  }
  spdlog::info("[Settings] [ngo] {} = {}", key, value);
  Config::ReloadWritten();
  SetSettingsStatus("Gespeichert: " + std::string(what));
  return true;
}

} // namespace

bool SettingsWriteNgo(std::string_view key, std::string_view value, std::string_view what)
{ return WriteSetting(key, value, what); }

namespace
{
// The next.spocks.club target in the settings file; the built-in name when the file cannot be read.
ngo_settings::SpocksTarget SettingsSpocksTarget(const std::string& text)
{
  try {
    return ngo_settings::FindSpocksTarget(toml::parse(text));
  } catch (const std::exception&) {
    return {};
  }
}

// Writes the next.spocks.club token, or removes it with an empty `token`, and applies it: the sync starts or stops.
// The token is never logged. The new file is checked before it is written, so a layout the panel cannot edit stays
// as it is.
void WriteSyncToken(const std::string& token)
{
  const auto read = ReadSettingsText();
  if (!read) {
    SetSettingsStatus("Speichern hat nicht geklappt");
    return;
  }
  const auto& text    = *read;
  const auto  target  = SettingsSpocksTarget(text);
  const auto  section = "sync.targets." + target.name;
  auto        written = ngo_settings::SetValue(text, section, "token", ngo_settings::Quoted(token));
  if (!target.has_url)
    written = ngo_settings::SetValue(written, section, "url",
                                     ngo_settings::Quoted(ngo_settings::SpocksTarget::kSpocksUrl));

  bool fits = false;
  try {
    const auto parsed = toml::parse(written);
    fits              = parsed["sync"]["targets"][target.name]["token"].value<std::string>() == token;
  } catch (const std::exception&) {
  }
  if (!fits) {
    const auto problem = ngo_settings::DiagnoseToken(text, written, section);
    spdlog::warn("[Settings] could not place the sync token in [{}]: {}; leaving the settings file as it is", section,
                 problem.log);
    spdlog::info("[Settings] sync layout: {}", ngo_settings::SyncLayout(text));
    SetSettingsStatus(problem.status, std::chrono::seconds(10));
    return;
  }
  if (!ReplaceSettingsFile(written, text)) {
    spdlog::warn("[Settings] could not write the sync token to {}", File::Config());
    SetSettingsStatus("Speichern hat nicht geklappt");
    return;
  }
  spdlog::info("[Settings] [{}] token {}", section, token.empty() ? "removed" : "saved");
  Config::ReloadWritten();
  SetSettingsStatus(token.empty() ? "Token entfernt – kein Sync mehr zu next.spocks.club"
                                  : "Token gespeichert – Sync zu next.spocks.club startet");
}

void ChangeSetting(int32_t index, SettingsAction action, int32_t direction)
{
  const auto& item   = kSettingItems[index];
  const auto& config = Config::Get();
  const auto  what   = std::string(item.group) + " " + item.label;
  switch (item.kind) {
  case SettingKind::kBool:
  case SettingKind::kBridge:
    WriteSetting(item.key, SettingValue(item, config) != 0 ? "false" : "true", what);
    break;
  case SettingKind::kBriefing:
    break;
  case SettingKind::kSide:
    WriteSetting(item.key, direction > 0 ? "\"right\"" : "\"left\"", what);
    break;
  case SettingKind::kNotification: {
    auto wanted                = config.ui.fleet_notifications;
    wanted.*item.notification  = !(wanted.*item.notification);
    WriteSetting(item.key, ngo_settings::Quoted(ngo_settings::NotificationList(wanted)), what);
    break;
  }
  case SettingKind::kNumber: {
    if (action != SettingsAction::kStep)
      break;
    const auto value = ngo_settings::Step(SettingValue(item, config), item.step, item.min, item.max, direction);
    WriteSetting(item.key, ngo_settings::TomlNumber(value, item.decimals), what);
    break;
  }
  case SettingKind::kShieldSwitch: {
    // Off keeps an empty list; on starts from 30 and 5 minutes.
    const auto minutes = config.ui.shield_reminders.empty() ? territory_schedule::ShieldChoices()[2]
                                                            : std::vector<int32_t>{};
    WriteSetting(item.key, ngo_settings::Quoted(territory_schedule::ReminderSetting(minutes)),
                 what + (minutes.empty() ? " aus" : " an"));
    break;
  }
  case SettingKind::kShieldChoice: {
    if (action != SettingsAction::kStep || config.ui.shield_reminders.empty())
      break;
    const auto minutes = territory_schedule::StepShieldChoice(config.ui.shield_reminders, direction);
    // The row above names the reminder: "Friedensschild läuft ab 30 und 5 Min."
    WriteSetting(item.key, ngo_settings::Quoted(territory_schedule::ReminderSetting(minutes)),
                 std::string(kSettingItems[index - 1].label) + " " + territory_schedule::ShieldLeadText(minutes));
    break;
  }
  case SettingKind::kLeadSwitch: {
    // Off is 0; on starts from the default lead time.
    const auto minutes = SettingValue(item, config) != 0 ? 0 : item.fallback;
    WriteSetting(item.key, std::to_string(minutes), what + (minutes == 0 ? " aus" : " an"));
    break;
  }
  case SettingKind::kLeadChoice: {
    const auto current = static_cast<int32_t>(SettingValue(item, config));
    if (action != SettingsAction::kStep || current == 0)
      break;
    const auto minutes = daily_reminders::StepLead(item.choices, current, item.fallback, direction);
    // The row above names the reminder: "Tagestruhen nicht abgeholt 2 Std."
    WriteSetting(item.key, std::to_string(minutes),
                 std::string(kSettingItems[index - 1].label) + " " + daily_reminders::LeadText(minutes));
    break;
  }
  }
}

void WriteDefenses(const std::vector<LoaderDefense>& defenses, std::string_view what)
{ WriteSetting("loader_defenses", ngo_settings::DefenseList(defenses), what); }

void OpenSettingsFile()
{
#if _WIN32
  const auto           path    = File::Path(File::Config()).wstring();
  std::wstring         command = L"notepad.exe \"" + path + L"\"";
  STARTUPINFOW         startup{.cb = sizeof(STARTUPINFOW)};
  PROCESS_INFORMATION  process{};
  if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    SetSettingsStatus("Datei im Editor geöffnet; Änderungen gelten nach dem Speichern");
  } else {
    spdlog::warn("[Settings] could not open the settings file in Notepad (error {})", GetLastError());
    SetSettingsStatus("Die Datei ließ sich nicht öffnen");
  }
#endif
}

// The newer release's page in the browser. Only a page of the fork's releases is opened.
void OpenReleasePage()
{
  const auto release = AvailableUpdate();
  if (!release)
    return;
#if _WIN32
  const auto page = update_check::ReleasePage(release->url);
  const auto wide = std::wstring(page.begin(), page.end());
  const auto result =
      reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  if (result > 32) {
    SetSettingsStatus("Download-Seite im Browser geöffnet");
  } else {
    spdlog::warn("[Settings] could not open the release page (error {})", result);
    SetSettingsStatus("Die Seite ließ sich nicht öffnen: " + page, std::chrono::seconds(15));
  }
#else
  SetSettingsStatus("Download: " + update_check::ReleasePage(release->url), std::chrono::seconds(15));
#endif
}

#ifdef NGO_WAR
// A war mode list, written back as comma-separated text.
void WriteWarList(std::string_view key, const std::vector<std::string>& list, std::string_view what)
{ WriteSetting(key, ngo_settings::Quoted(war_mode::JoinList(list)), what); }

// Adds what the field holds to the enemy alliances (`tag`) or the players looked for.
void AddWarEntry(bool tag)
{
  auto*       field = (tag ? settings_war_alliance : settings_war_player).Get<unity::TMP_InputField>();
  const auto  typed = SettingsFieldText(unity::Alive(field) ? field : nullptr);
  const auto& ui    = Config::Get().ui;
  auto        list  = war_mode::ParseList(tag ? ui.war_alliances : ui.war_watch_players, tag);
  switch (war_mode::Add(list, typed, tag)) {
  case war_mode::Added::kAdded:
    WriteWarList(tag ? "war_alliances" : "war_watch_players", list,
                 (tag ? "Gegner [" : "Spieler ") + list.back() + (tag ? "] hinzugefügt" : " hinzugefügt"));
    break;
  case war_mode::Added::kEmpty:
    SetSettingsStatus(tag ? "Erst einen Allianz-Tag eingeben" : "Erst einen Spielernamen eingeben");
    break;
  case war_mode::Added::kKnown:
    SetSettingsStatus("Steht schon in der Liste");
    break;
  case war_mode::Added::kFull:
    SetSettingsStatus("Die Liste ist voll (" + std::to_string(war_mode::kMaxEntries) + ")");
    break;
  }
}

void RemoveWarEntry(bool tag, int32_t index)
{
  const auto& ui   = Config::Get().ui;
  auto        list = war_mode::ParseList(tag ? ui.war_alliances : ui.war_watch_players, tag);
  if (index < 0 || static_cast<size_t>(index) >= list.size())
    return;
  const auto name = list[static_cast<size_t>(index)];
  war_mode::Remove(list, static_cast<size_t>(index));
  WriteWarList(tag ? "war_alliances" : "war_watch_players", list,
               (tag ? "[" + name + "]" : name) + " entfernt");
}

// The game's enemies, as its diplomacy marks them, into the enemy alliances.
void WarFromDiplomacy()
{
  if (!WarDiplomacyLoaded()) {
    SetSettingsStatus("Diplomatie noch nicht geladen – einmal Allianz › Diplomatie öffnen",
                      std::chrono::seconds(10));
    return;
  }
  auto    list     = war_mode::ParseList(Config::Get().ui.war_alliances, true);
  int32_t added   = 0;
  int32_t unnamed = 0;
  bool    full    = false;
  for (const auto& alliance : WarDiplomacy()) {
    if (alliance.status != static_cast<int32_t>(war_mode::Diplomacy::kEnemy))
      continue;
    if (alliance.tag.empty()) {
      ++unnamed;
      continue;
    }
    const auto result = war_mode::Add(list, alliance.tag, true);
    added += result == war_mode::Added::kAdded ? 1 : 0;
    full |= result == war_mode::Added::kFull;
  }
  if (added > 0) {
    WriteWarList("war_alliances", list,
                 std::to_string(added) + (added == 1 ? " Feind" : " Feinde") + " aus der Diplomatie übernommen");
    return;
  }
  SetSettingsStatus(full      ? "Die Liste ist voll (" + std::to_string(war_mode::kMaxEntries) + ")"
                    : unnamed ? std::string("Allianz-Namen fehlen noch – Allianz › Diplomatie einmal öffnen")
                              : std::string("Alle Feinde aus der Diplomatie stehen schon drin"),
                    std::chrono::seconds(8));
}
#endif // NGO_WAR

// The command waits in the alliance input until PollAnnouncementPost sends it; ShowAnnouncementPost reports how.
void PostAnnouncement(std::string command)
{
  if (!PostAnnouncementCommand(command)) {
    SetSettingsStatus("Senden hat nicht geklappt");
    return;
  }
  settings_posting = std::move(command);
  SetSettingsStatus("Wird gesendet: " + settings_posting);
}

void ShowAnnouncementPost()
{
  const auto sent = PollAnnouncementPost();
  if (!sent)
    return;
  if (*sent) {
    SetSettingsStatus("Gesendet: " + settings_posting);
    settings_refresh_at = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  } else {
    SetSettingsStatus("Text liegt im Allianz-Chat – bitte mit Enter absenden", std::chrono::seconds(10));
  }
  settings_posting.clear();
}

void RunSettingsAction(const SettingsControl& control)
{
  auto defenses = Config::Get().graphics.loader_defenses;
  const auto row = static_cast<size_t>(control.index);
  switch (control.action) {
  case SettingsAction::kClose:
    settings_open = false;
    break;
  case SettingsAction::kTab:
    settings_tab     = control.index;
    settings_rebuild = true;
    break;
  case SettingsAction::kToggle:
  case SettingsAction::kStep:
  case SettingsAction::kSide:
    ChangeSetting(control.index, control.action, control.direction);
    break;
  case SettingsAction::kOpenFile:
    OpenSettingsFile();
    break;
  case SettingsAction::kBriefing:
    // The card is under the panel.
    settings_open = false;
    OpenBriefing();
    break;
  case SettingsAction::kBridge:
    if (!OpenBridge())
      SetSettingsStatus("Die Brücke ließ sich nicht öffnen", std::chrono::seconds(15));
    else if (Config::Get().ui.bridge)
      SetSettingsStatus("Die Brücke ist im Browser geöffnet");
    else
      SetSettingsStatus("Die Brücke ist offen, wird aber nicht aktualisiert (Schalter aus)", std::chrono::seconds(15));
    break;
  case SettingsAction::kErrorReport:
#ifdef NGO_ALPHA
    // Its window comes in the panel's place.
    settings_open = false;
    AlphaOpenReport();
#endif
    break;
  case SettingsAction::kDay:
    if (row < defenses.size()) {
      ngo_settings::ShiftDay(defenses[row], control.direction);
      WriteDefenses(defenses, defenses[row].system + " " + ngo_settings::DefenseTime(defenses[row]));
    }
    break;
  case SettingsAction::kTime:
    if (row < defenses.size()) {
      ngo_settings::ShiftTime(defenses[row], 30 * control.direction);
      WriteDefenses(defenses, defenses[row].system + " " + ngo_settings::DefenseTime(defenses[row]));
    }
    break;
  case SettingsAction::kDelete:
    if (row < defenses.size()) {
      const auto name = defenses[row].system;
      defenses.erase(defenses.begin() + static_cast<std::ptrdiff_t>(row));
      WriteDefenses(defenses, name + " gelöscht");
    }
    break;
  case SettingsAction::kAdd:
    defenses.push_back({.system = "Neues System", .hour = 20, .minute = 0, .weekday = 1});
    WriteDefenses(defenses, "neue Verteidigung, Namen bitte anpassen");
    break;
  case SettingsAction::kSend: {
    auto* field = settings_announce.Get<unity::TMP_InputField>();
    auto  text  = std::string(StripAsciiWhitespace(SettingsFieldText(unity::Alive(field) ? field : nullptr)));
    if (text.empty())
      SetSettingsStatus("Erst einen Text eingeben");
    else {
      settings_draft.reset();
      PostAnnouncement("!NGO " + text);
    }
    break;
  }
  case SettingsAction::kEnd:
    settings_draft.reset();
    PostAnnouncement("!NGO-ENDE");
    break;
  case SettingsAction::kSaveToken: {
    auto*      field = settings_token.Get<unity::TMP_InputField>();
    const auto token = std::string(StripAsciiWhitespace(SettingsFieldText(unity::Alive(field) ? field : nullptr)));
    if (token.empty())
      SetSettingsStatus("Erst den Token einfügen (Strg+V)");
    else if (!ngo_settings::PlausibleToken(token))
      SetSettingsStatus("Das sieht nicht nach einem Token aus");
    else
      WriteSyncToken(token);
    break;
  }
  case SettingsAction::kRemoveToken:
    WriteSyncToken("");
    break;
  case SettingsAction::kOpenRelease:
    OpenReleasePage();
    break;
  case SettingsAction::kGameDefenses:
    WriteSetting("defenses_from_game", Config::Get().ui.defenses_from_game ? "false" : "true",
                 Config::Get().ui.defenses_from_game ? "Zeiten aus dem Spiel aus" : "Zeiten aus dem Spiel an");
    break;
#ifdef NGO_WAR
  case SettingsAction::kWarSwitch:
    if (Config::Get().ui.war_mode != (control.index == 1))
      WriteSetting("war_mode", control.index == 1 ? "true" : "false",
                   control.index == 1 ? "Kriegsmodus an" : "Kriegsmodus aus");
    break;
  case SettingsAction::kWarAddAlliance:
  case SettingsAction::kWarAddPlayer:
    AddWarEntry(control.action == SettingsAction::kWarAddAlliance);
    break;
  case SettingsAction::kWarRemoveAlliance:
  case SettingsAction::kWarRemovePlayer:
    RemoveWarEntry(control.action == SettingsAction::kWarRemoveAlliance, control.index);
    break;
  case SettingsAction::kWarFromDiplomacy:
    WarFromDiplomacy();
    break;
  case SettingsAction::kWarCopyBases:
    SetSettingsStatus(WarCopyBaseList(), std::chrono::seconds(8));
    break;
  case SettingsAction::kRaidEnemiesOnly:
    if (Config::Get().ui.war_raid_enemies_only != (control.index == 1))
      WriteSetting("war_raid_enemies_only", control.index == 1 ? "true" : "false",
                   control.index == 1 ? "Raidliste: nur Gegner-Allianzen" : "Raidliste: alle Scans");
    break;
  case SettingsAction::kRaidRemove:
    if (control.index >= 0 && static_cast<size_t>(control.index) < settings_raid_users.size()) {
      RaidListRemove(settings_raid_users[static_cast<size_t>(control.index)]);
      SetSettingsStatus("Aus der Raidliste entfernt");
    }
    break;
  case SettingsAction::kRaidClear:
    if (std::chrono::steady_clock::now() < settings_raid_clear_until) {
      settings_raid_clear_until = {};
      RaidListClear();
      SetSettingsStatus("Raidliste geleert");
    } else {
      settings_raid_clear_until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      SetSettingsStatus("Zum Leeren nochmal klicken");
      settings_rebuild = true;
    }
    break;
#endif // NGO_WAR
  case SettingsAction::kNameGame: {
    // A game territory without a name gets an own defense on its day and time, whose name the player then types.
    const auto entries = DefenseEntries();
    if (row < entries.size() && entries[row].from_game && entries[row].own_row < 0) {
      const auto& game = entries[row].defense;
      defenses.push_back(
          {.system = "Neues System", .hour = game.hour, .minute = game.minute, .weekday = game.weekday});
      WriteDefenses(defenses, "Namen für das Gebiet am " + ngo_settings::DefenseTime(game) + " bitte eintragen");
    }
    break;
  }
  }
}

// A defense's new system name, once its field loses focus. A blank name keeps the old one.
void CommitDefenseName(int32_t row)
{
  auto  defenses = Config::Get().graphics.loader_defenses;
  auto* field    = static_cast<size_t>(row) < settings_names.size()
                       ? settings_names[static_cast<size_t>(row)].Get<unity::TMP_InputField>()
                       : nullptr;
  if (!unity::Alive(field) || static_cast<size_t>(row) >= defenses.size())
    return;
  const auto name = std::string(StripAsciiWhitespace(SettingsFieldText(field)));
  auto&      defense = defenses[static_cast<size_t>(row)];
  if (name.empty()) {
    field->Set<"text">(il2cpp::NewString(defense.system));
    return;
  }
  if (name == defense.system)
    return;
  const auto old = defense.system;
  defense.system = name;
  WriteDefenses(defenses, old + " heißt jetzt " + name);
}

// Text in the panel's grey, for a label inside a line.
std::string SettingsGreyText(std::string_view text)
{ return "<color=#8FA3B8>" + std::string(text) + "</color>"; }

// The first two tabs: the settings of `notify`'s tab in two columns, then what only the file holds.
float BuildSettingItems(SettingsBuilder& b, const Config& config, bool notify)
{
  float       bottom = kSettingsTop;
  const float columns[] = {kSettingsPadding, kSettingsPadding + kSettingsColumn + 44};
  for (const bool right : {false, true}) {
    const float x     = columns[right ? 1 : 0];
    const float end   = x + kSettingsColumn;
    float       y     = kSettingsTop;
    const char* group = nullptr;
    const auto  spot  = notify ? (right ? SettingSpot::kNotifyRight : SettingSpot::kNotifyLeft)
                               : (right ? SettingSpot::kGeneralRight : SettingSpot::kGeneralLeft);
    for (int32_t index = 0; index < static_cast<int32_t>(std::size(kSettingItems)); ++index) {
      const auto& item = kSettingItems[index];
      if (item.spot != spot)
        continue;
      if (!group || std::string_view(group) != item.group) {
        if (group)
          y += 10;
        group = item.group;
        b.Text(x, y, kSettingsColumn, 28, item.group, kSettingsText, kSettingsGrey);
        b.Box(x, y + 30, kSettingsColumn, 1, kSettingsLine);
        y += kSettingsHeader;
      }
      // A reminder's lead time is indented below its switch.
      const bool  lead   = item.kind == SettingKind::kShieldChoice || item.kind == SettingKind::kLeadChoice;
      const float indent = lead ? 16.0f : 0.0f;
      b.Text(x + indent, y, kSettingsColumn - 150 - indent, kSettingsRow - 4, item.label, kSettingsText,
             kSettingsWhite);
      const double value = SettingValue(item, config);
      const float  top   = y + 2;
      switch (item.kind) {
      case SettingKind::kShieldChoice: {
        const bool on = !config.ui.shield_reminders.empty();
        b.Button(end - 186, top, 28, 26, "<", kSettingsButton, kSettingsWhite, SettingsAction::kStep, index, -1, on);
        b.Text(end - 158, top, 130, 26, territory_schedule::ShieldLeadText(config.ui.shield_reminders), kSettingsText,
               SettingsFaded(kSettingsWhite, on), true);
        b.Button(end - 28, top, 28, 26, ">", kSettingsButton, kSettingsWhite, SettingsAction::kStep, index, 1, on);
        break;
      }
      case SettingKind::kLeadChoice: {
        const bool on = value != 0;
        b.Button(end - 186, top, 28, 26, "<", kSettingsButton, kSettingsWhite, SettingsAction::kStep, index, -1, on);
        b.Text(end - 158, top, 130, 26, daily_reminders::LeadText(static_cast<int32_t>(value)), kSettingsText,
               SettingsFaded(kSettingsWhite, on), true);
        b.Button(end - 28, top, 28, 26, ">", kSettingsButton, kSettingsWhite, SettingsAction::kStep, index, 1, on);
        break;
      }
      case SettingKind::kBridge:
        b.Button(end - 70 - 8 - 90, top, 90, 26, "Öffnen", kSettingsButton, kSettingsWhite, SettingsAction::kBridge);
        [[fallthrough]];
      case SettingKind::kBool:
      case SettingKind::kNotification:
      case SettingKind::kShieldSwitch:
      case SettingKind::kLeadSwitch:
        b.Button(end - 70, top, 70, 26, value != 0 ? "An" : "Aus", value != 0 ? kSettingsOn : kSettingsOff,
                 value != 0 ? kSettingsGreen : kSettingsGrey, SettingsAction::kToggle, index);
        break;
      case SettingKind::kBriefing:
        b.Button(end - 90, top, 90, 26, "Öffnen", kSettingsButton, kSettingsWhite, SettingsAction::kBriefing);
        break;
      case SettingKind::kSide:
        b.Button(end - 140, top, 70, 26, "Links", value == 0 ? kSettingsButton : kSettingsOff,
                 value == 0 ? kSettingsWhite : kSettingsGrey, SettingsAction::kSide, index, -1);
        b.Button(end - 70, top, 70, 26, "Rechts", value != 0 ? kSettingsButton : kSettingsOff,
                 value != 0 ? kSettingsWhite : kSettingsGrey, SettingsAction::kSide, index, 1);
        break;
      case SettingKind::kNumber: {
        const auto shown = item.percent ? ngo_settings::ShownNumber(value * 100, 0) + " %"
                                        : ngo_settings::ShownNumber(value, item.decimals);
        b.Button(end - 128, top, 28, 26, "-", kSettingsButton, kSettingsWhite, SettingsAction::kStep, index, -1);
        b.Text(end - 98, top, 68, 26, shown, kSettingsText, kSettingsWhite, true);
        b.Button(end - 28, top, 28, 26, "+", kSettingsButton, kSettingsWhite, SettingsAction::kStep, index, 1);
        break;
      }
      }
      y += kSettingsRow;
    }
    if (right && !notify) {
      y += 10;
      b.Text(x, y, kSettingsColumn, 28, "In der Datei (Texte)", kSettingsText, kSettingsGrey);
      b.Box(x, y + 30, kSettingsColumn, 1, kSettingsLine);
      y += kSettingsHeader;
      int32_t words = 0;
      for (const auto& word : StrSplit(config.ui.chat_highlight_words, ','))
        words += StripAsciiWhitespace(word).empty() ? 0 : 1;
      b.Text(x, y, kSettingsColumn, 24,
             SettingsGreyText("Eigene Tipps: ") + std::to_string(config.graphics.loader_tips.size()) + " · "
                 + SettingsGreyText("Chat-Wörter: ") + std::to_string(words) + " · " + SettingsGreyText("Farbe: ")
                 + "<color=" + config.ui.chat_highlight_color + ">" + config.ui.chat_highlight_color + "</color>",
             kSettingsText, kSettingsWhite);
      y += 32;
#if _WIN32
      b.Button(x, y, 130, 32, "Datei öffnen", kSettingsButton, kSettingsWhite, SettingsAction::kOpenFile);
      y += 40;
#endif
    }
    if (right && notify) {
      // The territory defenses' reminders are a list only the file holds.
      y += 10;
      b.Text(x, y, kSettingsColumn, 28, "Gebietsverteidigung (in der Datei)", kSettingsText, kSettingsGrey);
      b.Box(x, y + 30, kSettingsColumn, 1, kSettingsLine);
      y += kSettingsHeader;
      b.Text(x, y, kSettingsColumn, 24,
             SettingsGreyText("Erinnerungen: ") + ngo_settings::ReminderText(config.ui.defense_reminders),
             kSettingsText, kSettingsWhite);
      y += 32;
#if _WIN32
      b.Button(x, y, 130, 32, "Datei öffnen", kSettingsButton, kSettingsWhite, SettingsAction::kOpenFile);
      y += 40;
#endif
    }
    bottom = std::max(bottom, y);
  }
  return bottom;
}

std::string SettingsClock(int64_t posted)
{
  const std::time_t time  = static_cast<std::time_t>(posted);
  std::tm           local{};
#if _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  char buffer[32];
  std::strftime(buffer, sizeof buffer, "%d.%m. %H:%M", &local);
  return buffer;
}

// The second tab: the announcement, then the defenses.
float BuildAlliance(SettingsBuilder& b, const Config& config)
{
  const float x     = kSettingsPadding;
  const float width = kSettingsWidth - 2 * kSettingsPadding;
  float       y     = kSettingsTop;

  b.Text(x, y, width, 28, "Allianz-Ankündigung", kSettingsText, kSettingsGrey);
  b.Box(x, y + 30, width, 1, kSettingsLine);
  y += kSettingsHeader;
  const auto shown  = ShownAnnouncement();
  const auto leader = LocalAnnouncementLeader();
  const bool may    = leader.value_or(false);
  if (shown) {
    b.Text(x, y, width, 26,
           "Aktuell: <color=#FFC857>" + announcements::detail::NoParse(shown->text) + "</color>", kSettingsText,
           kSettingsWhite);
    const auto days = ngo_settings::DaysLeft(shown->posted, std::time(nullptr), config.ui.announcement_max_days);
    b.Text(x, y + 26, width, 22,
           "von " + announcements::detail::NoParse(shown->sender) + " · " + SettingsClock(shown->posted)
               + " · wird noch " + std::to_string(days) + (days == 1 ? " Tag" : " Tage") + " gezeigt",
           kSettingsText * 0.85f, kSettingsGrey);
    y += 54;
  } else {
    b.Text(x, y, width, 26, "Aktuell: keine", kSettingsText, kSettingsWhite);
    y += 32;
  }
  auto* field = b.Input(x, y, width - 230, 30, settings_draft.value_or(shown ? shown->text : std::string()), 200, may);
  settings_announce = il2cpp::GcHandle::Strong(field);
  b.Button(x + width - 216, y, 100, 30, "Senden", kSettingsButton, kSettingsWhite, SettingsAction::kSend, 0, 0, may);
  b.Button(x + width - 104, y, 104, 30, "Beenden", kSettingsRedBox, kSettingsRed, SettingsAction::kEnd, 0, 0, may);
  y += 36;
  const char* note = may       ? "Senden schreibt einmal „!NGO <noparse><Text></noparse>“ in den Allianz-Chat, Beenden „!NGO-ENDE“"
                     : leader ? "Ändern können nur Admiral und Kommodore"
                              : "Die Allianz wird noch geladen; Ändern können nur Admiral und Kommodore";
  b.Text(x, y, width, 22, note, kSettingsText * 0.8f, kSettingsGrey);
  y += 36;

  b.Text(x, y, width, 28, "Gebietsverteidigungen (jede Woche)", kSettingsText, kSettingsGrey);
  b.Box(x, y + 30, width, 1, kSettingsLine);
  y += kSettingsHeader;

  // The territories from the game: on or off, and when they were read.
  const bool from_game = config.ui.defenses_from_game;
  b.Text(x, y, width - 100, kSettingsRow - 4, "Zeiten aus dem Spiel übernehmen", kSettingsText, kSettingsWhite);
  b.Button(x + width - 70, y + 2, 70, 26, from_game ? "An" : "Aus", from_game ? kSettingsOn : kSettingsOff,
           from_game ? kSettingsGreen : kSettingsGrey, SettingsAction::kGameDefenses);
  y += kSettingsRow;
  const auto entries = DefenseEntries();
  if (from_game) {
    const auto read  = GameTerritoriesReadAt();
    const auto zones = std::ranges::count_if(entries, [](const auto& entry) { return entry.from_game; });
    b.Text(x, y, width, 22,
           read ? "Stand: " + SettingsClock(static_cast<int64_t>(read)) + " aus dem Spiel gelesen · "
                      + std::to_string(zones) + (zones == 1 ? " Zone" : " Zonen")
                : std::string("Wird nach dem Einloggen aus dem Spiel gelesen, danach stündlich"),
           kSettingsText * 0.8f, kSettingsGrey);
    y += 30;
  }

  const float day_x  = x + width - 400;
  const float time_x = x + width - 220;
  const float name_w = day_x - x - 40;
  b.Text(x, y, 200, 22, "System", kSettingsText * 0.85f, kSettingsGrey);
  b.Text(day_x, y, 120, 22, "Tag", kSettingsText * 0.85f, kSettingsGrey);
  b.Text(time_x, y, 120, 22, "Uhrzeit", kSettingsText * 0.85f, kSettingsGrey);
  y += 26;
  const auto& defenses = config.graphics.loader_defenses;
  settings_names.clear();
  settings_names.resize(defenses.size());
  const auto now = std::time(nullptr);
  for (size_t index = 0; index < entries.size(); ++index) {
    const auto& entry = entries[index];
    if (!entry.from_game)
      continue;
    // A game territory: its name from the game, else from an own defense on the same day and time, which stays
    // editable here; its day and time come from the game.
    const auto& game = entry.defense;
    if (entry.named_by_game) {
      b.Text(x, y + 1, 250, 26, game.system, kSettingsText, kSettingsWhite);
    } else if (entry.own_row >= 0) {
      auto* name = b.Input(x, y, 250, 28, game.system, 40, true);
      settings_names[static_cast<size_t>(entry.own_row)] = il2cpp::GcHandle::Strong(name);
    } else {
      b.Text(x, y + 1, 130, 26, std::string(territory_schedule::kUnnamed), kSettingsText, kSettingsGrey);
      b.Button(x + 130, y + 1, 120, 26, "Name geben", kSettingsButton, kSettingsWhite, SettingsAction::kNameGame,
               static_cast<int32_t>(index));
    }
    const auto start = defense_schedule::DefenseStart(game, now);
    b.Text(x + 262, y + 1, name_w - 262, 26,
           "Stufe " + std::to_string(game.level) + " · "
               + (start <= now ? std::string("läuft gerade") : defense_schedule::Countdown(start - now)),
           kSettingsText * 0.85f, kSettingsGrey);
    b.Text(day_x + 28, y + 1, 70, 26, ngo_settings::DefenseDay(game), kSettingsText, kSettingsWhite, true);
    b.Text(time_x + 28, y + 1, 70, 26, ngo_settings::TwoDigits(game.hour) + ":" + ngo_settings::TwoDigits(game.minute),
           kSettingsText, kSettingsWhite, true);
    b.Box(x + width - 90, y + 4, 90, 20, kSettingsOn);
    b.Text(x + width - 90, y + 4, 90, 20, "aus dem Spiel", kSettingsText * 0.7f, kSettingsGreen, true);
    y += 36;
  }
  for (const auto& entry : entries) {
    if (entry.from_game)
      continue;
    const int32_t row     = entry.own_row;
    const auto&   defense = defenses[static_cast<size_t>(row)];
    auto*         name    = b.Input(x, y, name_w, 28, defense.system, 40, true);
    settings_names[static_cast<size_t>(row)] = il2cpp::GcHandle::Strong(name);
    const bool weekly = defense.weekday >= 0;
    b.Button(day_x, y + 1, 28, 26, "<", kSettingsButton, kSettingsWhite, SettingsAction::kDay, row, -1, weekly);
    b.Text(day_x + 28, y + 1, 70, 26, ngo_settings::DefenseDay(defense), kSettingsText, kSettingsWhite, true);
    b.Button(day_x + 98, y + 1, 28, 26, ">", kSettingsButton, kSettingsWhite, SettingsAction::kDay, row, 1, weekly);
    b.Button(time_x, y + 1, 28, 26, "-", kSettingsButton, kSettingsWhite, SettingsAction::kTime, row, -1);
    b.Text(time_x + 28, y + 1, 70, 26, ngo_settings::TwoDigits(defense.hour) + ":" + ngo_settings::TwoDigits(defense.minute),
           kSettingsText, kSettingsWhite, true);
    b.Button(time_x + 98, y + 1, 28, 26, "+", kSettingsButton, kSettingsWhite, SettingsAction::kTime, row, 1);
    b.Button(x + width - 28, y + 1, 28, 26, "X", kSettingsRedBox, kSettingsRed, SettingsAction::kDelete, row);
    y += 36;
  }
  if (entries.empty()) {
    b.Text(x, y, width, 26, "Noch keine eingetragen", kSettingsText, kSettingsGrey);
    y += 32;
  }
  y += 4;
  b.Button(x, y, 230, 32, "+ Verteidigung hinzufügen", kSettingsButton, kSettingsWhite, SettingsAction::kAdd);
  b.Text(x + 246, y, width - 246, 32,
         "Namen anklicken zum Ändern · Uhrzeit in 30-Minuten-Schritten · gilt sofort für Timer, Erinnerungen und "
         "Ladebildschirm",
         kSettingsText * 0.75f, kSettingsGrey);
  if (from_game) {
    y += 34;
    b.Text(x, y, width, 22,
           "Gebiete aus dem Spiel kommen und gehen von selbst · ihr Name gilt über Tag und Uhrzeit · eigene Einträge "
           "bleiben wie bisher",
           kSettingsText * 0.75f, kSettingsGrey);
  }
  return y + 40;
}

// The third tab: the next.spocks.club sync token.
float BuildSync(SettingsBuilder& b)
{
  const float x     = kSettingsPadding;
  const float width = kSettingsWidth - 2 * kSettingsPadding;
  float       y     = kSettingsTop;

  b.Text(x, y, width, 28, "Sync mit next.spocks.club", kSettingsText, kSettingsGrey);
  b.Box(x, y + 30, width, 1, kSettingsLine);
  y += kSettingsHeader;
  const auto target  = SettingsSpocksTarget(ReadSettingsText().value_or(std::string()));
  const auto active  = Config::Sync::Get();
  const bool syncing = active && active->targets.contains(target.name);
  b.Text(x, y, width, 26,
         target.has_token ? std::string("Token: <color=#5EE07A>eingetragen</color>")
                                + (syncing ? " · Sync läuft" : " · Sync startet nach dem Speichern")
                          : std::string("Token: <color=#8FA3B8>noch keiner eingetragen</color>"),
         kSettingsText, kSettingsWhite);
  y += 34;
  auto* field    = b.Input(x, y, width - 230, 30, "", 256, true, true);
  settings_token = il2cpp::GcHandle::Strong(field);
  b.Button(x + width - 216, y, 100, 30, "Speichern", kSettingsButton, kSettingsWhite, SettingsAction::kSaveToken);
  b.Button(x + width - 104, y, 104, 30, "Entfernen", kSettingsRedBox, kSettingsRed, SettingsAction::kRemoveToken, 0,
           0, target.has_token);
  y += 38;
  b.Text(x, y, width, 22,
         "Den Token bekommst du auf next.spocks.club. Ins Feld klicken, mit Strg+V einfügen, Speichern.",
         kSettingsText * 0.8f, kSettingsGrey);
  y += 24;
  b.Text(x, y, width, 22,
         "Er steht danach nur in deiner Einstellungsdatei und wird hier nie wieder angezeigt. Nicht weitergeben.",
         kSettingsText * 0.8f, kSettingsGrey);
  y += 24;
  b.Text(x, y, width, 22,
         "Was übertragen wird, steht in der Datei unter [sync], z. B. Schiffe, Offiziere und Forschung.",
         kSettingsText * 0.8f, kSettingsGrey);
  return y + 36;
}

#ifdef NGO_WAR
// A section head in the war mode's tab.
float WarSection(SettingsBuilder& b, float x, float y, float width, std::string_view title)
{
  b.Text(x, y, width, 28, title, kSettingsText, kSettingsGrey);
  b.Box(x, y + 30, width, 1, kSettingsLine);
  return y + kSettingsHeader;
}

// The red head of the war tabs with its hazard stripe, dimmed while the war mode is off; the y below it.
float WarHead(SettingsBuilder& b, std::string_view title, bool on)
{
  const float y = kSettingsTop;
  b.Box(0, y - 8, kSettingsWidth, 36, on ? kWarHeader : kWarHeaderOff);
  b.Text(kSettingsPadding, y - 8, kSettingsWidth - 2 * kSettingsPadding, 36, "<b>" + std::string(title) + "</b>",
         kSettingsText, on ? kWarLight : kWarSoft);
  for (float stripe = 0; stripe < kSettingsWidth; stripe += 28)
    b.Box(stripe, y + 28, 14, 5, SettingsFaded(kWarStripe, on));
  return y + 44;
}

// The fifth tab: the war mode's switch, the enemy alliances and the players looked for.
float BuildWar(SettingsBuilder& b, const Config& config)
{
  const float x     = kSettingsPadding;
  const float width = kSettingsWidth - 2 * kSettingsPadding;
  const bool  on    = config.ui.war_mode;
  float       y     = WarHead(b, on ? "KRIEGSMODUS · KENNE DEINEN FEIND" : "KRIEGSMODUS", on);

  b.Text(x, y, width - 140, kSettingsRow - 4, "Kriegsmodus", kSettingsText, kSettingsWhite);
  b.Button(x + width - 112, y + 2, 56, 26, "Aus", on ? kSettingsOff : kSettingsButton,
           on ? kSettingsGrey : kSettingsWhite, SettingsAction::kWarSwitch, 0);
  b.Button(x + width - 56, y + 2, 56, 26, "An", on ? kWarRed : kSettingsOff, on ? kSettingsWhite : kSettingsGrey,
           SettingsAction::kWarSwitch, 1);
  y += kSettingsRow;
  b.Text(x, y, width, 22,
         on ? "An: der Kriegsmodus ist aktiv. Zielliste, Schildzeit und Kriegsbilanz folgen in den nächsten Schritten."
            : "Aus: der Mod verhält sich wie gewohnt. Deine Listen bleiben gespeichert für den nächsten Krieg.",
         kSettingsText * 0.8f, kSettingsGrey);
  y += 34;

  // Side by side, so the tab stays as tall as the others: the enemy alliances, typed by tag or taken from the
  // game's diplomacy, and the players looked for, by name.
  const float left   = width - 400;
  const float right  = x + left + 30;
  const float column = width - left - 30;
  const float lists  = y;

  y = WarSection(b, x, y, left, "Gegner-Allianzen");
  auto* alliance_field  = b.Input(x, y, left - 460, 30, "", static_cast<int32_t>(war_mode::kTagLength) + 2, true);
  settings_war_alliance = il2cpp::GcHandle::Strong(alliance_field);
  b.Button(x + left - 450, y, 130, 30, "Hinzufügen", kWarRed, kSettingsWhite, SettingsAction::kWarAddAlliance);
  b.Button(x + left - 310, y, 310, 30, "Aus Diplomatie übernehmen", kWarTab, kWarRemoveText,
           SettingsAction::kWarFromDiplomacy);
  y += 34;
  b.Text(x, y, left, 22, "Allianz-Tag eintippen, z. B. MAD, dann Hinzufügen", kSettingsText * 0.75f, kSettingsGrey);
  y += 28;
  const auto alliances = war_mode::ParseList(config.ui.war_alliances, true);
  for (size_t index = 0; index < alliances.size(); ++index) {
    const auto& tag    = alliances[index];
    const auto  status = WarDiplomacyStatus(tag);
    b.Text(x, y, 90, 26, "[" + announcements::detail::NoParse(tag) + "]", kSettingsText, on ? kWarText : kWarSoft);
    b.Text(x + 90, y, left - 390, 26, announcements::detail::NoParse(WarAllianceName(tag)), kSettingsText * 0.9f,
           kSettingsWhite);
    b.Text(x + left - 290, y, 180, 26,
           status ? std::string("Diplomatie: <color=#FF8A80>") + war_mode::DiplomacyText(*status) + "</color>"
                  : std::string("selbst eingetragen"),
           kSettingsText * 0.75f, kSettingsGrey);
    b.Button(x + left - 100, y + 2, 100, 24, "Entfernen", kWarDim, kWarRemoveText, SettingsAction::kWarRemoveAlliance,
             static_cast<int32_t>(index));
    y += 30;
  }
  if (alliances.empty()) {
    b.Text(x, y, left, 26, "Noch keine Gegner eingetragen", kSettingsText, kSettingsGrey);
    y += 30;
  }
  y += 6;
  b.Button(x, y, 360, 30, "Basenliste für Discord kopieren", kWarTab, kWarRemoveText, SettingsAction::kWarCopyBases);
  y += 34;
  b.Text(x, y, left, 22, "Systeme mit Gegner-Stationen als Bild, in Discord mit Strg+V einfügen",
         kSettingsText * 0.75f, kSettingsGrey);
  y += 28;
  const float left_bottom = y;

  y = WarSection(b, right, lists, column, "Gesuchte Spieler");
  auto* player_field  = b.Input(right, y, column - 140, 30, "", static_cast<int32_t>(war_mode::kNameLength), true);
  settings_war_player = il2cpp::GcHandle::Strong(player_field);
  b.Button(right + column - 130, y, 130, 30, "Hinzufügen", kWarRed, kSettingsWhite, SettingsAction::kWarAddPlayer);
  y += 34;
  b.Text(right, y, column, 22, "Spielername, z. B. Lumi", kSettingsText * 0.75f, kSettingsGrey);
  y += 28;
  const auto players = war_mode::ParseList(config.ui.war_watch_players, false);
  for (size_t index = 0; index < players.size(); ++index) {
    const auto& name     = players[index];
    const auto  alliance = WarPlayerAlliance(name);
    b.Text(right, y, column - 190, 26, announcements::detail::NoParse(name), kSettingsText * 0.9f, kSettingsWhite);
    if (!alliance.empty())
      b.Text(right + column - 185, y, 80, 26, "[" + announcements::detail::NoParse(alliance) + "]",
             kSettingsText * 0.85f, on ? kWarText : kWarSoft);
    b.Button(right + column - 100, y + 2, 100, 24, "Entfernen", kWarDim, kWarRemoveText,
             SettingsAction::kWarRemovePlayer, static_cast<int32_t>(index));
    y += 30;
    // Where the war mode saw them: their ship in a system entered, their station.
    const auto seen = WarWatchedSeen(name);
    b.Text(right + 12, y - 4, column - 12, 22,
           seen.empty() ? "noch nirgends gesehen" : "zuletzt: " + announcements::detail::NoParse(seen),
           kSettingsText * 0.72f, kSettingsGrey);
    y += 22;
  }
  if (players.empty()) {
    b.Text(right, y, column, 26, "Noch keine Spieler eingetragen", kSettingsText, kSettingsGrey);
    y += 30;
  }
  y = std::max(y, left_bottom);
  return y + 16;
}

// "18:27", or "21.12. 18:27" when it is not today.
std::string RaidClock(int64_t at, int64_t now)
{
  const auto local = [](int64_t seconds) {
    const std::time_t time = static_cast<std::time_t>(seconds);
    std::tm           tm{};
#if _WIN32
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    return tm;
  };
  const auto then  = local(at);
  const auto today = local(now);
  char       buffer[32];
  std::strftime(buffer, sizeof buffer, then.tm_yday == today.tm_yday && then.tm_year == today.tm_year ? "%H:%M"
                                                                                                    : "%d.%m. %H:%M",
                &then);
  return buffer;
}

// One row of the raid list, at y; `index` is the row's place in settings_raid_users.
void RaidRow(SettingsBuilder& b, float y, const raid_list::Entry& entry, int64_t now, int32_t index)
{
  using announcements::detail::NoParse;
  const float x    = kSettingsPadding;
  const bool  old  = now - entry.scanned >= raid_list::kOldSeconds;
  const float size = kSettingsText * 0.85f;
  b.Text(x, y, 176, 26,
         entry.name.empty() ? std::string("<color=#8FA3B8>Spieler unbekannt</color>")
                            : NoParse(entry.name) + " <size=75%><color=#8FA3B8>" + std::to_string(entry.level)
                                  + "</color></size>",
         size, kSettingsWhite);
  if (!entry.tag.empty())
    b.Text(x + 178, y, 70, 26, "[" + NoParse(entry.tag) + "]", size, kWarText);
  b.Text(x + 248, y, 126, 26, entry.system.empty() ? std::string("–") : NoParse(entry.system), size * 0.92f,
         kSettingsGrey);
  std::string shield;
  if (entry.Shielded(now))
    shield = "bis " + RaidClock(entry.shield_until, now) + " · noch " + raid_list::Span(entry.shield_until - now);
  else if (entry.shield_until > 0)
    shield = "aus seit " + RaidClock(entry.shield_until, now) + " · " + raid_list::Span(now - entry.shield_until);
  else
    shield = "aus";
  b.Text(x + 376, y, 196, 26, shield, size * 0.92f, entry.Shielded(now) ? kWarBlue : kWarText);
  const auto amount = [&](float at, int64_t value, bool main) {
    b.Text(at, y, 92, 26, "<align=right>" + raid_list::Amount(value) + "</align>", size,
           main ? (old ? kWarGoldOld : kWarGold) : (old ? kWarOld : kSettingsWhite));
  };
  amount(x + 572, entry.parsteel, true);
  amount(x + 668, entry.tritanium, false);
  amount(x + 764, entry.dilithium, false);
  b.Text(x + 870, y, 92, 26, "vor " + raid_list::Span(now - entry.scanned) + (old ? " · alt" : ""),
         kSettingsText * 0.7f, old ? kWarOld : kSettingsGrey);
  b.Button(x + 958, y + 3, 26, 22, "x", kWarDim, kWarRemoveText, SettingsAction::kRaidRemove, index);
}

// The column heads of the raid list.
void RaidColumns(SettingsBuilder& b, float y)
{
  const float x    = kSettingsPadding;
  const float size = kSettingsText * 0.7f;
  b.Text(x, y, 176, 20, "Spieler", size, kSettingsGrey);
  b.Text(x + 178, y, 70, 20, "Allianz", size, kSettingsGrey);
  b.Text(x + 248, y, 126, 20, "System", size, kSettingsGrey);
  b.Text(x + 376, y, 196, 20, "Schild", size, kSettingsGrey);
  b.Text(x + 572, y, 92, 20, "<align=right>Parstahl</align>", size, kSettingsGrey);
  b.Text(x + 668, y, 92, 20, "<align=right>Tritanium</align>", size, kSettingsGrey);
  b.Text(x + 764, y, 92, 20, "<align=right>Dilithium</align>", size, kSettingsGrey);
  b.Text(x + 870, y, 92, 20, "Scan", size, kSettingsGrey);
}

// The sixth tab, while the war mode is on: the stations scanned, without a shield by loot, with one by its end.
float BuildRaid(SettingsBuilder& b, const Config& config)
{
  const float x     = kSettingsPadding;
  const float width = kSettingsWidth - 2 * kSettingsPadding;
  const auto  now   = std::chrono::duration_cast<std::chrono::seconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  const bool  enemies = config.ui.war_raid_enemies_only;
  const auto  tags    = war_mode::ParseList(config.ui.war_alliances, true);
  const auto& list    = RaidList();
  const auto  layout  = raid_list::Arrange(list, now, [&](const raid_list::Entry& entry) {
    // A player whose profile has not come yet may still be an enemy; one known without an alliance is not.
    return !enemies || entry.name.empty()
           || std::ranges::any_of(tags, [&](const std::string& tag) { return war_mode::SameEntry(tag, entry.tag); });
  });
  if (!b.measure) {
    settings_raid_users.clear();
    settings_raid_version = RaidListVersion();
    settings_raid_minute  = now / 60;
  }
  float y = WarHead(b, "RAIDLISTE · AUS DEINEN SCANS", true);

  const auto count = list.entries.size();
  b.Text(x, y, width - 430, 26,
         (enemies && layout.total != count ? std::to_string(layout.total) + " von " : std::string())
             + std::to_string(count) + (count == 1 ? " Station" : " Stationen")
             + " gescannt · ein neuer Scan ersetzt den alten · nach 24 Std fällt ein Eintrag raus",
         kSettingsText * 0.75f, kSettingsGrey);
  b.Text(x + width - 420, y, 180, 26, "<align=right>Nur Gegner-Allianzen</align>", kSettingsText * 0.75f,
         kSettingsGrey);
  b.Button(x + width - 232, y, 50, 24, "Aus", enemies ? kSettingsOff : kSettingsButton,
           enemies ? kSettingsGrey : kSettingsWhite, SettingsAction::kRaidEnemiesOnly, 0);
  b.Button(x + width - 182, y, 50, 24, "An", enemies ? kWarRed : kSettingsOff, enemies ? kSettingsWhite : kSettingsGrey,
           SettingsAction::kRaidEnemiesOnly, 1);
  const bool clearing = std::chrono::steady_clock::now() < settings_raid_clear_until;
  b.Button(x + width - 120, y, 120, 24, clearing ? "Wirklich leeren" : "Liste leeren", clearing ? kWarRed : kWarDim,
           kWarRemoveText, SettingsAction::kRaidClear, 0, 0, count > 0);
  y += 34;

  const auto section = [&](std::string_view title, std::string_view note, unity::Color color) {
    b.Text(x, y, 400, 26, title, kSettingsText, color);
    b.Text(x + 400, y, width - 400, 26, "<align=right>" + std::string(note) + "</align>", kSettingsText * 0.7f,
           kSettingsGrey);
    b.Box(x, y + 28, width, 1, kSettingsLine);
    y += 32;
    RaidColumns(b, y);
    y += 22;
  };
  const auto rows = [&](const std::vector<const raid_list::Entry*>& entries) {
    for (const auto* entry : entries) {
      RaidRow(b, y, *entry, now, static_cast<int32_t>(settings_raid_users.size()));
      if (!b.measure)
        settings_raid_users.push_back(entry->user);
      y += 28;
    }
  };

  section("Schild aus · nach Beute", "Beute = was der Scan als erbeutbar zeigt (Schutz schon abgezogen)", kWarText);
  rows(layout.down);
  if (layout.down.empty()) {
    b.Text(x, y, width, 26, count == 0 ? "Noch keine Scans. Scanne eine Station, solange der Kriegsmodus an ist."
                                       : "Keine Station ohne Schild",
           kSettingsText * 0.85f, kSettingsGrey);
    y += 28;
  }
  if (layout.more_down > 0) {
    b.Text(x, y, width, 24,
           "<b>+ " + std::to_string(layout.more_down) + " weitere ohne Schild</b> · die Liste zeigt höchstens "
               + std::to_string(raid_list::kShownDown) + ", die nächste rückt nach",
           kSettingsText * 0.75f, kSettingsGrey);
    y += 26;
  }
  y += 8;

  section("Schild an · nach Schildende", "der Countdown läuft, auch wenn der Scan alt ist", kSettingsWhite);
  rows(layout.up);
  if (layout.up.empty()) {
    b.Text(x, y, width, 26, "Keine Station mit Schild", kSettingsText * 0.85f, kSettingsGrey);
    y += 28;
  }
  if (layout.more_up > 0) {
    b.Text(x, y, width, 24,
           "<b>+ " + std::to_string(layout.more_up) + " weitere mit Schild</b> · nächster frei um "
               + RaidClock(layout.next_free, now) + " · die Liste zeigt höchstens "
               + std::to_string(raid_list::kShownUp),
           kSettingsText * 0.75f, kSettingsGrey);
    y += 26;
  }
  return y + 12;
}
#endif // NGO_WAR

// Whether the War Edition's war mode is on; always off when it is not built in.
bool SettingsWarOn(const Config& config)
{
#ifdef NGO_WAR
  return config.ui.war_mode;
#else
  (void)config;
  return false;
#endif
}

// The war mode's tab (4) or the raid list's (5); never asked for without the War Edition.
float BuildWarTab(SettingsBuilder& b, const Config& config, int32_t tab)
{
#ifdef NGO_WAR
  return tab == 4 ? BuildWar(b, config) : BuildRaid(b, config);
#else
  (void)b, (void)config, (void)tab;
  return 0;
#endif
}

void BuildSettings(unity::RectTransform* panel, il2cpp::Object* font)
{
  // What is typed into the announcement stays; after a post it starts from what was posted.
  if (auto* field = settings_announce.Get<unity::TMP_InputField>(); unity::Alive(field)) {
    auto draft = SettingsFieldText(field);
    const auto shown = ShownAnnouncement();
    if (draft != (shown ? shown->text : std::string()))
      settings_draft = std::move(draft);
  }
  if (auto* old = settings_content.Get<unity::RectTransform>(); unity::Alive(old))
    if (auto* object = old->gameObject())
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);
  settings_controls.clear();
  settings_names.clear();
  settings_name_focus = -1;
  settings_announce     = il2cpp::GcHandle();
  settings_token        = il2cpp::GcHandle();
  settings_war_alliance = il2cpp::GcHandle();
  settings_war_player   = il2cpp::GcHandle();

  il2cpp::GcHandle root;
  auto*            content = unity::CreateUiObject("NgoSettingsContent", panel, root);
  if (!content)
    return;
  const float scale = 1.0f;
  content->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
  settings_content = il2cpp::GcHandle::Strong(content);

  SettingsBuilder b{content, font, scale};
  const auto&     config = Config::Get();
  settings_built_from    = &config;
  // The war mode's tab is there only with the War Edition built in, the raid list's only while the war mode is on.
  constexpr int32_t kRaidTabIndex = 5;
#ifdef NGO_WAR
  constexpr bool kWarBuilt = true;
#else
  constexpr bool kWarBuilt = false;
#endif
  const bool war_on = SettingsWarOn(config);
  if (settings_tab >= 4 && !kWarBuilt)
    settings_tab = 0;
  if (settings_tab == kRaidTabIndex && !war_on)
    settings_tab = 4;
  b.Text(kSettingsPadding, 22, 600, 34, "<b>NGO-Einstellungen</b>", 26, kSettingsWhite);
  // While the war mode is on, every tab says so next to the title.
  if (war_on) {
    b.Box(kSettingsPadding + 290, 27, 220, 26, kWarRed);
    b.Text(kSettingsPadding + 290, 27, 220, 26, "<b>KRIEGSMODUS AKTIV</b>", kSettingsText * 0.8f, kSettingsWhite,
           true);
  }
  b.Text(kSettingsPadding, 58, 800, 22, "Klick ändert sofort und speichert in deine Einstellungsdatei · ALT-E schließt",
         kSettingsText * 0.85f, kSettingsGrey);
  b.Button(kSettingsWidth - kSettingsPadding - 34, 24, 34, 34, "X", kSettingsButton, kSettingsWhite,
           SettingsAction::kClose);
#ifdef NGO_ALPHA
  b.Button(kSettingsWidth - kSettingsPadding - 34 - 12 - 230, 24, 230, 34, "Fehlerbericht erstellen",
           kSettingsNoticeButton, kSettingsNoticeText, SettingsAction::kErrorReport);
#endif
  if (const auto update = AvailableUpdate()) {
    const float width = kSettingsWidth - 2 * kSettingsPadding;
    b.Box(kSettingsPadding, 88, width, 38, kSettingsNotice);
    b.Box(kSettingsPadding, 88, 4, 38, kSettingsNoticeEdge);
    b.Text(kSettingsPadding + 16, 88, width - 260, 38,
           "<b>Neue NGO-Version verfügbar:</b> " + update->tag + "  <color=#C9B47A><size=85%>(du hast "
               VER_FILE_VERSION_STR ")</size></color>",
           kSettingsText, kSettingsNoticeText);
    b.Button(kSettingsPadding + width - 196, 93, 186, 28, "Download-Seite öffnen", kSettingsNoticeButton,
             kSettingsNoticeText, SettingsAction::kOpenRelease);
    b.shift = kSettingsNoticeHeight;
  }
  // The tabs, by index: 0 general, 1 notifications, 2 alliance, 3 sync, 4 war mode. The war mode's tab is always
  // red, full while the war mode is on.
  constexpr int32_t kWarTabIndex = 4;
  const std::array tabs{std::pair<const char*, float>{"Allgemein", 120},
                        std::pair<const char*, float>{"Benachrichtigungen", 200},
                        std::pair<const char*, float>{"Allianz", 120},
                        std::pair<const char*, float>{"Sync", 120},
#ifdef NGO_WAR
                        std::pair<const char*, float>{"Kriegsmodus", 150},
                        std::pair<const char*, float>{"Raidliste", 130},
#endif
  };
  const int32_t tab_count = !kWarBuilt ? 4 : war_on ? 6 : 5;
  float         tab_x     = kSettingsPadding;
  for (int32_t tab = 0; tab < tab_count; ++tab) {
    const auto [name, width] = tabs[static_cast<size_t>(tab)];
    const bool chosen        = settings_tab == tab;
    if (tab >= kWarTabIndex) {
      const bool on = war_on;
      b.Button(tab_x, 92, width, 36, name, chosen ? (on ? kWarRed : kWarDim) : kWarTab,
               chosen ? kSettingsWhite : (on ? kWarText : kWarSoft), SettingsAction::kTab, tab);
    } else {
      b.Button(tab_x, 92, width, 36, name, chosen ? kSettingsButton : kSettingsTabOff,
               chosen ? kSettingsWhite : kSettingsGrey, SettingsAction::kTab, tab);
    }
    tab_x += width + 4;
  }
  b.Box(kSettingsPadding, 128, kSettingsWidth - 2 * kSettingsPadding, 1, kSettingsLine);

  // Every tab gets the height of the tallest, so the panel and its tabs keep their place when the tab changes. The
  // other tabs are only measured; the sync tab is the shortest and is left out.
  float tallest = 0;
  {
    SettingsBuilder measure{content, font, scale, b.shift, true};
    for (const int32_t tab : {0, 1, 2, kWarTabIndex, kRaidTabIndex})
      if (tab != settings_tab && tab < tab_count)
        tallest = std::max(tallest, tab <= 1   ? BuildSettingItems(measure, config, tab == 1)
                                    : tab == 2 ? BuildAlliance(measure, config)
                                               : BuildWarTab(measure, config, tab));
  }
  // Measuring the alliance and war tabs touched their fields' handles; the tab built below sets its own.
  settings_names.clear();
  settings_announce     = il2cpp::GcHandle();
  settings_war_alliance = il2cpp::GcHandle();
  settings_war_player   = il2cpp::GcHandle();

  float bottom = settings_tab <= 1   ? BuildSettingItems(b, config, settings_tab == 1)
                 : settings_tab == 2 ? BuildAlliance(b, config)
                 : settings_tab == 3 ? BuildSync(b)
                                     : BuildWarTab(b, config, settings_tab);
  bottom = std::max(bottom, tallest) + 8;
  b.Text(kSettingsPadding, bottom, 500, 22,
         File::Config() + (settings_tab == 3 ? " · Abschnitt [sync]" : " · Abschnitt [ngo]"), kSettingsText * 0.75f,
         kSettingsGrey);
  if (std::chrono::steady_clock::now() < settings_status_until)
    b.Text(kSettingsWidth / 2, bottom, kSettingsWidth / 2 - kSettingsPadding, 22,
           "<align=right>" + announcements::detail::NoParse(settings_status) + "</align>", kSettingsText * 0.75f,
           kSettingsGreen);
  const float height = bottom + b.shift + 22 + kSettingsPadding / 2;
  panel->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {kSettingsWidth * scale, height * scale}, {0, 0});
  SettingsBuilder::Show(content);
}

// The panel on the HUD's canvas, in the HUD's font; null while the HUD's font is not up yet.
unity::RectTransform* SettingsPanel(const overlay_host::Host& host)
{
  auto* parent = host.parent;
  auto* panel  = settings_panel.Get<unity::RectTransform>();
  if (unity::Alive(panel) && panel->parent() == parent)
    return panel;
  if (unity::Alive(panel))
    if (auto* object = panel->gameObject())
      unity::UnityObject::Class::Call<"Destroy", void(il2cpp::Object*)>(object);

  auto* font = overlay_host::Font(host);
  if (!font)
    return nullptr;
  settings_font = il2cpp::GcHandle::Strong(font);

  il2cpp::GcHandle root;
  panel = unity::CreateUiObject("CommunityMod_NgoSettings", parent, root);
  if (!panel)
    return nullptr;
  if (auto* image = panel->gameObject()->AddComponent<unity::Image>()) {
    image->SetColor(kSettingsBackground);
    // Takes the clicks, so the HUD under the panel does not.
    image->SetRaycastTarget(true);
  }
  settings_panel   = il2cpp::GcHandle::Strong(panel);
  settings_content = il2cpp::GcHandle();
  settings_visible = false;
  settings_rebuild = true;
  return panel;
}

void HideSettings()
{
  if (!std::exchange(settings_visible, false))
    return;
  if (auto* panel = settings_panel.Get<unity::RectTransform>(); unity::Alive(panel))
    if (auto* object = panel->gameObject())
      object->SetActive(false);
}

// Saves a defense name still being typed, before the panel closes or is built again.
void CommitFocusedName()
{
  if (settings_name_focus >= 0)
    CommitDefenseName(std::exchange(settings_name_focus, -1));
}

void SettingsPanelFrame()
{
  // Also while the panel is closed: opening the chat may leave the galaxy view.
  ShowAnnouncementPost();
  const auto& config = Config::Get();
  unity::Key::Poll();
  if (config.control.hotkeys_enabled && !unity::Key::IsInputFocused()
      && Shortcut::IsDown(Action::kToggleSettings)) {
    settings_open    = !settings_open;
    settings_rebuild = true;
    spdlog::info("[Settings] panel {}", settings_open ? "opened" : "closed");
  }
  if (!settings_open) {
    CommitFocusedName();
    HideSettings();
    settings_mouse = false;
    return;
  }

  const auto host = overlay_host::Find();
  if (!host.parent) {
    spdlog::info("[Settings] the panel opens in the galaxy, system and station views only");
    settings_open = false;
    CommitFocusedName();
    HideSettings();
    return;
  }
  auto* panel = SettingsPanel(host);
  if (!panel)
    return;

  // A defense name is saved when its field loses focus.
  int32_t focused = -1;
  for (size_t row = 0; row < settings_names.size(); ++row) {
    auto* field = settings_names[row].Get<unity::TMP_InputField>();
    if (unity::Alive(field) && field->isFocused())
      focused = static_cast<int32_t>(row);
  }
  if (settings_name_focus >= 0 && focused != settings_name_focus)
    CommitDefenseName(settings_name_focus);
  settings_name_focus = focused;
  auto*      announce = settings_announce.Get<unity::TMP_InputField>();
  auto*      token    = settings_token.Get<unity::TMP_InputField>();
  auto*      war_tag  = settings_war_alliance.Get<unity::TMP_InputField>();
  auto*      war_name = settings_war_player.Get<unity::TMP_InputField>();
  const bool typing   = focused >= 0 || (unity::Alive(announce) && announce->isFocused())
                      || (unity::Alive(token) && token->isFocused()) || (unity::Alive(war_tag) && war_tag->isFocused())
                      || (unity::Alive(war_name) && war_name->isFocused());

  const auto now = std::chrono::steady_clock::now();
  if (settings_refresh_at.time_since_epoch().count() != 0 && now >= settings_refresh_at && !typing) {
    settings_refresh_at = {};
    settings_rebuild    = true;
  }
  if (settings_status_until.time_since_epoch().count() != 0 && now >= settings_status_until && !typing) {
    settings_status_until = {};
    settings_rebuild      = true;
  }

  const bool down  = unity::Input::GetMouseButton(0);
  const bool click = down && !settings_mouse;
  settings_mouse   = down;
  if (click) {
    for (const auto& control : settings_controls) {
      auto* rect = control.rect.Get<unity::RectTransform>();
      if (unity::Alive(rect) && MouseOver(rect)) {
        const SettingsControl chosen{il2cpp::GcHandle(), control.action, control.index, control.direction};
        RunSettingsAction(chosen);
        break;
      }
    }
  }
  if (!settings_open) {
    CommitFocusedName();
    HideSettings();
    spdlog::info("[Settings] panel closed");
    return;
  }

  // A click may have reloaded the settings, so `config` is not read past this point.
  if (&Config::Get() != settings_built_from)
    settings_rebuild = true;
  // The raid list shows new scans at once and its countdowns by the minute.
#ifdef NGO_WAR
  if (settings_tab == 5 && !settings_rebuild) {
    const auto minute = std::chrono::duration_cast<std::chrono::minutes>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    if (RaidListVersion() != settings_raid_version || minute != settings_raid_minute)
      settings_rebuild = true;
  }
#endif
  if (settings_rebuild && !typing) {
    settings_rebuild = false;
    if (auto* font = settings_font.Get<il2cpp::Object>(); unity::Alive(font))
      BuildSettings(panel, font);
  }
  if (!settings_visible) {
    if (auto* object = panel->gameObject())
      object->SetActive(true);
    // Over the HUD's other panels.
    panel->Call<"SetAsLastSibling">();
    settings_visible = true;
  }
}

void ResetSettingsPanel()
{
  settings_open       = false;
  settings_rebuild    = true;
  settings_mouse      = false;
  settings_name_focus = -1;
  settings_visible    = false;
  settings_built_from = nullptr;
  settings_controls.clear();
  settings_names.clear();
  settings_draft.reset();
}
} // namespace

const Feature kSettingsPanel{"SettingsPanel", nullptr, nullptr, SettingsPanelFrame, ResetSettingsPanel};

bool SettingsPanelOpen()
{ return settings_open; }
