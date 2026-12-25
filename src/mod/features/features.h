#pragma once

// The mod's features: the descriptors mod.cc installs, and the few calls one feature makes into another, mostly
// from the shortcut dispatch in hotkeys.cc. Grouped by the file that defines them.

#include "config.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct ButtonAndTextOptionWidget;
struct ChatMessage;
namespace territory_schedule
{
struct Entry;
}
namespace announcements
{
struct Announcement;
}
namespace update_check
{
struct Release;
}
namespace battle_summary
{
struct Summary;
}
struct NavigationZoom;
enum class NodeDepth : int32_t;

// What mod.cc installs. Only the [patches] groups decide what is installed, so a clash with another mod or a game
// update can be switched off; feature settings are read inside the hooks, so features switch on and off at runtime.
struct Feature {
  // Names the feature in the install log, and tags its own log lines: "[Name] ...".
  const char* name;
  // The [patches] group that installs it; null for the few that always install.
  bool Config::Patches::* group;
  // Installs its hooks; false when they did not go in, after the library or the feature has said why. Null for frame
  // work that needs no hooks.
  bool (*install)();
  // Runs every frame from the frame tick once installed, in every hotkey mode, before the shortcuts. Never runs for a
  // feature that failed to install. Returns at once when its feature is off.
  void (*frame)() = nullptr;
  // Drops session-owned state before the game tears down its managers. Must not call into game objects.
  void (*reset)() = nullptr;
};

// Frame work that only needs to run every so often, such as a scan of the UI. Game thread only.
class Throttle
{
public:
  explicit Throttle(std::chrono::steady_clock::duration interval)
      : interval_(interval)
  {
  }
  // True on the first call, then at most once per interval.
  bool Due()
  {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_)
      return false;
    next_ = now + interval_;
    return true;
  }

private:
  std::chrono::steady_clock::duration   interval_;
  std::chrono::steady_clock::time_point next_{};
};

// action_queue.cc
extern const Feature kActionQueueRecovery;
extern const Feature kThinQueueProtection;
extern const Feature kQueueAddressGuard;

// alliance_store.cc
extern const Feature kAllianceGamesStore;
// Installs the hook on a store's regeneration that the store search shares, which then calls StoreSearchRegenerated.
bool InstallStoreSearchRegenerate();

// anomaly_timer.cc
extern const Feature kAnomalyTimer;
extern const Feature kFleetBar;
// When toggle_fleet_bar hid the mod's overlays, in Unix seconds; 0 while they show.
int64_t ModOverlaysHiddenAt();

// audio.cc
extern const Feature kAudio;

// buffs.cc
extern const Feature kOutOfDockPower;
extern const Feature kBuffCrashGuard;

// camera.cc
extern const Feature kZoom;
extern const Feature kPan;
extern const Feature kInteriorZoom;

// cargo.cc. The instant counter is Windows only.
extern const Feature kCargoFormat;
#if _WIN32
extern const Feature kInstantCargo;
#endif

// chat.cc
extern const Feature kChat;

// battle_summary.cc
extern const Feature kBattleSummary;

// announcements.cc
extern const Feature kAnnouncements;
// Takes up a leadership "!NGO" command from alliance chat, and says whether the message is one.
bool ConsiderAnnouncement(ChatMessage* message);
// The current announcement as a loading screen tip, with rich text or without.
std::optional<std::string> AnnouncementTip(bool rich);
// The announcement shown now, if any.
std::optional<announcements::Announcement> ShownAnnouncement();
// The player is the admiral or a commodore; nothing while the alliance is not loaded yet.
std::optional<bool> LocalAnnouncementLeader();
// Puts `text` into the alliance chat input to be sent; false when chat is not up.
bool PostAnnouncementCommand(const std::string& text);
// Sends a posted announcement once a chat view holds it. True when sent, false when it stayed in the input after a
// few seconds, nothing while waiting or with none posted. Call every frame.
std::optional<bool> PollAnnouncementPost();

// settings_panel.cc
extern const Feature kSettingsPanel;
// Whether the NGO settings (ALT-E) are open.
bool SettingsPanelOpen();

// update_check.cc
extern const Feature kUpdateCheck;
// The newer NGO release GitHub lists, if any, while [ngo] update_check is on.
std::optional<update_check::Release> AvailableUpdate();
// The newer release as a loading screen tip, with rich text or without.
std::optional<std::string> UpdateTip(bool rich);

// chat_highlight.cc
extern const Feature kChatHighlight;
extern const Feature kChatTitles;
extern const Feature kPrivateMessageAudio;
// Opens chat, or focuses side chat's input. Never swallows the key.
void OpenChatShortcut();
// In chat, the channel shortcuts. True when the key was used.
bool ChatChannelShortcuts();

// confirmations.cc
extern const Feature kForbiddenTechConfirm;
extern const Feature kRevealConfirm;

// cosmetics.cc
extern const Feature kNewCosmeticsFirst;

// dock.cc
extern const Feature kPinnedShips;
extern const Feature kPinnedShipClick;
extern const Feature kDoubleClickAssign;
extern const Feature kAssignOnEnter;
extern const Feature kDockSelection;
// Select a fleet bar slot in ship management. True when the management screen consumes the shortcut.
bool SelectManagedDock(int32_t index);

// fleet_actions.cc
extern const Feature kQueueSwitch;
extern const Feature kAbilityButtons;
extern const Feature kOccupiedNodeInspection;
// The pre-scan cargo hooks; installed with the hotkeys.
void InstallFleetActions();
// A target or object viewer card is open in space.
bool TargetViewerShown();
// The number keys. True when the key was used.
bool SelectShipShortcuts();
// Selects fleet bar slot `index` (0 to 7) as its number key does; the same slot again within [control] select_timer
// flies the camera to the ship. False without a fleet bar.
bool SelectFleetBarShip(int32_t index);

// Drop expired retry state even when another shortcut consumes this frame.
void RetireFleetReplay();
// Discards deferred fleet actions and selection double taps at the reload boundary.
void ResetFleetShortcuts();
// Select current and the queue switch. True when the key was used.
bool FleetShortcuts();
// The actions on the selected fleet and the open viewer. True when the key must not reach the game.
bool FleetActionShortcuts();

// fleet_labels.cc
extern const Feature kFleetLabels;
// Fed by camera.cc's zoom hooks: the camera's depth on each update and system entry, then its zoom after the
// game's own update.
void FleetLabelsFollowDepth(NavigationZoom* zoom, NodeDepth depth);
void FleetLabelsAfterZoom(NavigationZoom* zoom);

// opc_indicators.cc
extern const Feature kOpcIndicators;

// forbidden_tech_ship_name.cc
extern const Feature kForbiddenTechShipName;

// game_config.cc
extern const Feature kGameConfigOverrides;

// haven.cc
extern const Feature kHavenZoom;
extern const Feature kHavenHistory;
extern const Feature kHavenBuildingName;
namespace unity
{
struct GameObject;
} // namespace unity
// Keeps the roads under `root`, which holds the Haven's visuals, drawn above the ground from the first frame on. The
// zoom's own check comes too late for that.
void PrepareHavenRoads(unity::GameObject* root);

// haven_theme.cc
extern const Feature kHavenTheme;
extern const Feature kHavenThemeLoading;

// hotkeys.cc
extern const Feature kHotkeys;
extern const Feature kKeyboardConfirm;
// Arms the tutorial-input override before the Settings section transition begins.
void PrepareSettingsInput();
// The shortcut dispatch for one frame, run by the frame tick. True when the game's own ScreenManager.Update must
// not run, so it does not handle the key as well. False until kHotkeys is installed.
bool HandleShortcuts();

// instant_warp.cc
extern const Feature kInstantWarp;
// Steps auto_confirm_instant_warp through none, warp and jump, for this session.
void CycleInstantWarpConfirmation();

// keybind_badges.cc, installed with the hotkeys.
void InstallKeybindBadges();
// Toggles the game's keybind badges. False when the badges are not the mod's, so the key is not used.
bool ToggleKeybindBadges();
void HideKeybindBadges();

// loading_screens.cc
extern const Feature kLoginScreen;
extern const Feature kTransitionScreen;
extern const Feature kLoadingTips;
extern const Feature kTransitionTime;

// missions.cc
extern const Feature kMissionHud;
extern const Feature kDailyClaimFilter;

// officers.cc
extern const Feature kOfficerSort;
extern const Feature kLowerDecks;
extern const Feature kOfficerReset;
extern const Feature kOfficerUnavailable;

// orbit_menus.cc
extern const Feature kOrbitMenus;

// proto_schemas.cc
extern const Feature kProtoSchemas;

// screens.cc: shortcut helpers only, so no descriptor.
// Presses a button a screen shortcut opened a screen for, once the screen is up. True when one was pressed.
bool PressAwaitedButton();
// The shortcuts that open, step through, or search game screens. True when the key must not reach the game.
bool ScreenShortcuts();
void ResetScreenShortcuts();
// Opens the screen that a show_* shortcut opens, whether or not hotkeys are on.
enum class Action : uint8_t;
void OpenScreen(Action shortcut);

// search_boxes.cc
extern const Feature kArtifactSearch;
extern const Feature kBattleLogSearch;
extern const Feature kOfficerPresetSearch;
extern const Feature kExocompSearch;
extern const Feature kStoreSearch;
extern const Feature kCanBuildFilter;
extern const Feature kOfficerHideMax;
extern const Feature kTechSearch;
// Filters a store's cards by the store search once it has regenerated them.
struct ShopListScrollerViewController;
void StoreSearchRegenerated(ShopListScrollerViewController* store);
// Focuses a search box the mod added, when its screen is on screen. True
// when it did.
bool FocusModSearchBox();

// settings.cc
// Focuses the Mod Settings page's filter box, when it is on screen. True when it did.
bool                 FocusModSettingsSearch();
extern const Feature kModSettings;
extern const Feature kShortcutsEntry;

// ship_tech_indicators.cc
extern const Feature kShipTechIndicators;

// shop.cc
extern const Feature kGiftsAutoOpen;
extern const Feature kShopLimits;
extern const Feature kSkipRevealSequence;
extern const Feature kArtifactExchange;
// The primary action presses the speedup popup's one-click button. True when the key must not reach the game.
bool SpeedupShortcuts();
// The id of the job the shown speedup popup is for, when it has its one-click button.
std::optional<int32_t> SpeedupPopupJob();
// Presses the speedup popup's one-click button, which spends the speedups the game picks. True when pressed.
bool PressOneClickSpeedup();

// job_notifications.cc
extern const Feature kJobNotifications;

// game_defenses.cc
extern const Feature kGameDefenses;
// The territory defenses the timer, reminders and loading tip use: [graphics] loader_defenses, and with [ngo]
// defenses_from_game the alliance's zone territories from the game, named by own defenses on the same day and time.
std::vector<LoaderDefense> ActiveDefenses();
// The same for the settings panel, saying which came from the game.
std::vector<territory_schedule::Entry> DefenseEntries();
// When the game's territories were last read; 0 before the first read or with defenses_from_game off.
std::time_t GameTerritoriesReadAt();

// session_stats.cc
extern const Feature kSessionStats;

#ifdef NGO_READ_TESTS
// battle_stats_probe.cc (temporary read test, spielwiese only)
extern const Feature kBattleStatsProbe;
#endif

// daily_reminders.cc
extern const Feature kDailyReminders;

// free_chests.cc
extern const Feature kFreeChests;

// briefing.cc: the card after the player was away (briefing.h).
extern const Feature kBriefing;

// bridge.cc: the page "Die Brücke" beside the game (bridge.h).
extern const Feature kBridge;
// Opens the page in the browser and keeps it up to date from then on; false when that failed.
bool OpenBridge();

#ifdef NGO_ALPHA
// alpha_intro.cc: the tour at the alpha's first start (alpha_intro.h).
extern const Feature kAlphaIntro;
bool AlphaIntroOpen();
// alpha_report_window.cc: where the tester writes what happened, before the error report is made.
extern const Feature kAlphaReportWindow;
void AlphaOpenReport();
bool AlphaReportOpen();
// alpha_report.cc: what the alpha logs on top, and the error report (alpha_report.h).
extern const Feature kAlphaReport;
// A feature's frame work took this long; logged when it held the frame up.
void AlphaFrameTook(const char* name, std::chrono::steady_clock::duration took);
// Keeps the report of the battle opened last, as the game exports it, for the error report.
void AlphaKeepBattle(int64_t id, const std::string& text);
// Writes the error report with what the tester wrote; the ZIP file's name, or empty when it could not be written.
std::string AlphaCreateReport(const std::string& description);
// Shows the error report `name` in the Explorer.
void AlphaShowReport(const std::string& name);
#endif

// Whether one of the alpha's windows is on screen; the mod's cards wait under it.
inline bool AlphaWindowOpen()
{
#ifdef NGO_ALPHA
  return AlphaIntroOpen() || AlphaReportOpen();
#else
  return false;
#endif
}

// medals.cc: the "NGO-Orden" from the statistics (medals.h).
extern const Feature kMedalsFeature;

// player_roster.cc: the player's officers and ships for the battle advisor (player_roster.h).
extern const Feature kPlayerRoster;

#ifdef NGO_READ_TESTS
// daily_probe.cc (temporary read test, spielwiese only)
extern const Feature kDailyProbe;
#endif

#ifdef NGO_READ_TESTS
// session_probe.cc (temporary read test, spielwiese only)
extern const Feature kSessionProbe;
// store_probe.cc (store read test for the STFC Planner export, read tests only)
extern const Feature kStoreProbe;
// officer_probe.cc (officer read test for the planned battle advisor, read tests only)
extern const Feature kOfficerProbe;
// hostile_probe.cc (hostile read test for the planned battle advisor, read tests only)
extern const Feature kHostileProbe;
// ship_probe.cc (ship upgrade read test for the planned battle advisor, read tests only)
extern const Feature kShipProbe;
// battle_probe.cc (battle read test for the planned Holodeck, read tests only)
extern const Feature kBattleProbe;
// bonus_probe.cc (bonus read test for the planned Holodeck, read tests only)
extern const Feature kBonusProbe;
// Keeps the opened report of a battle against a hostile: the game's own export of it, and what was read from it.
void BattleProbeSave(int64_t id, const std::string& text, const battle_summary::Summary& summary);
#endif

// settings_panel.cc: writes `key` = `value` (TOML) into [ngo] of the settings file and reloads it; `what` is said in
// the panel's status line. False when it could not be written.
bool SettingsWriteNgo(std::string_view key, std::string_view value, std::string_view what);

// The NGO War Edition: built only with -Dwar (NGO_WAR), so no release carries it.
#ifdef NGO_WAR
#ifdef NGO_READ_TESTS
// war_probe.cc (temporary read test, spielwiese only)
extern const Feature kWarProbe;
#endif

// war_mode.cc
namespace raid_list
{
struct State;
}
namespace war_balance
{
struct State;
}
namespace war_systems
{
struct Place;
struct State;
}
extern const Feature kWarMode;
// An alliance the game's diplomacy marks; tag and name stay empty until the game loaded its profile.
struct WarAlliance {
  int64_t     id = 0;
  std::string tag;
  std::string name;
  // war_mode::Diplomacy.
  int32_t status = 0;
};
// Whether the alliance's diplomacy came yet; the game loads it with the alliance screens.
bool WarDiplomacyLoaded();
std::vector<WarAlliance> WarDiplomacy();
// From the alliance profiles the game loaded: the name of the alliance with this tag, empty when none came, and its
// diplomacy status, none when it is not marked or unknown.
std::string            WarAllianceName(std::string_view tag);
std::optional<int32_t> WarDiplomacyStatus(std::string_view tag);
// The alliance tag of the player with this name, from the player profiles the game loaded; empty when unknown.
std::string WarPlayerAlliance(std::string_view name);
// The alliance tag of the player with this user id: empty without an alliance, none while the profile is not there.
std::optional<std::string> WarUserAlliance(std::string_view user);
// The name of the player with this user id, from the profiles the game loaded; empty while it is not there.
std::string WarUserName(std::string_view user);
// The raid list (raid_list.h) of the scans made while the war mode is on; game thread only. The version changes
// with every change, for the panel to show it again.
const raid_list::State& RaidList();
uint64_t                RaidListVersion();
void                    RaidListRemove(std::string_view user);
void                    RaidListClear();
// The war balance (war_balance.h) of the fights against the enemy alliances since the war began; game thread only.
// The version changes with every change. A new war starts it empty from now.
const war_balance::State& WarBalance();
uint64_t                  WarBalanceVersion();
void                      WarBalanceNewWar();
// Raided resources came into the station at `at` (Unix seconds) after the own raid `battle`, as the statistics put
// them: their share goes to the war balance's raids that have no battle report.
void WarBalanceCargo(int64_t battle, const std::vector<std::pair<int64_t, int64_t>>& gains, int64_t at);
// The scanned stations per system (war_systems.h) for the galaxy badges; game thread only. The version changes with
// every change.
const war_systems::State& WarSystems();
uint64_t                  WarSystemsVersion();
// Where the galaxy map shows these systems' stars; saved with the stations when one is new or moved.
void WarSystemsPlaces(const std::vector<war_systems::Place>& places);
// The system the HUD names, without its number; empty outside the system view.
std::string WarModeCurrentSystem();
// The next takeover window of a territory of the enemy alliances, for the HUD panel under the own defense: its two
// lines and whether it runs now. Nothing while the war mode is off or no enemy holds a territory; game thread only.
struct WarEnemyDefense {
  std::string text;
  bool        running = false;
};
std::optional<WarEnemyDefense> WarEnemyDefenseNext();

// war_galaxy.cc
extern const Feature kWarGalaxy;

// war_bases.cc
// Copies the systems with enemy stations to the clipboard as an image for Discord; the panel's status text.
std::string WarCopyBaseList();

// war_card.cc
extern const Feature kWarCard;

// war_enemies.cc
extern const Feature kWarEnemies;
// A fleet list the server sent (DeployedFleets), for the enemy ships in the system view; from any thread.
void WarFleetsReceived(std::span<const uint8_t> data);
// Where the player looked for with this name was seen: "Schiff in Axo'Tae, vor 12 Min · Station in Littledove";
// empty when nowhere yet. Game thread only.
std::string WarWatchedSeen(std::string_view name);
#endif // NGO_WAR

// refinery_all.cc
extern const Feature kRefineryAll;

// officer_tabs.cc
extern const Feature kOfficerTabs;

// toasts.cc
extern const Feature kToasts;
#if _WIN32
// A Windows notification from the game thread, sent the way notify_banner_types sends banners.
void ShowDesktopNotification(const char* title, const std::string& body);
#endif

// A battle's names as its toast shows them: an NPC or marauder's name from its localization id, and a hull's name.
// Empty for an id of 0.
struct BattleResultHeader;
std::string BattleEnemyName(int64_t loca_id);
std::string BattleHullName(BattleResultHeader* header, int64_t hull_id);

// station.cc
extern const Feature kDockLetters;

// streamer.cc
extern const Feature kStreamerMode;
// Called around settings.cc's drawing of a General page row: before, to give back a label it masked; after, to mask
// the player id.
void StreamerReleaseSettingsValue(ButtonAndTextOptionWidget* widget);
void StreamerMaskSettingsValue(ButtonAndTextOptionWidget* widget);

// tracked_objects.cc
extern const Feature kObjectTracker;

// ui_scale.cc
extern const Feature kUiScale;
// Steps the interface, ship or viewer scale by ui_scale_step (the viewer by a quarter of it), for this
// session.
void AdjustUiScale(bool up);
void AdjustUiShipScale(bool up);
void AdjustUiViewerScale(bool up);

// window.cc. Resizing and the cursor are Windows only.
#if _WIN32
extern const Feature kFreeResize;
extern const Feature kCursor;
extern const Feature kWindowMemory;
extern const Feature kBorderless;
// Whether the game window is the one in front.
bool GameWindowActive();
#endif
// The monitor's physical-to-logical pixel ratio on Windows; 1 elsewhere. Cached until `refresh`.
float WindowDpiScale(bool refresh = false);

// sync/sync.cc
extern const Feature kSync;

#if __APPLE__
// mouse_navigation_mac.mm
extern const Feature kMacNavigationMouse;
#endif
