// Settings parsing and shortcut matching, run against production code with Unity input replaced by a fake.
#include "config.h"
#include "features/chat_startup.h"
#include "features/daily_reminders.h"
#include "features/defense_schedule.h"
#include "features/instant_warp_choice.h"
#include "features/mouse_navigation.h"
#include "features/notification_audio.h"
#include "features/private_message_audio.h"
#include "features/repair_stage.h"
#include "features/session_stats.h"
#include "features/territory_schedule.h"
#include "features/ship_shortcut_hint.h"
#include "features/station_attack.h"
#include "features/streamer_text.h"
#include "features/toast_text.h"
#include "features/alpha_intro.h"
#include "features/alpha_report.h"
#include "features/announcements.h"
#include "features/battle_advisor.h"
#include "features/battle_crew.h"
#include "features/battle_holodeck.h"
#include "features/battle_fittings.h"
#include "features/battle_research.h"
#include "features/battle_stats.h"
#include "features/battle_summary.h"
#include "features/bridge.h"
#include "features/briefing.h"
#include "features/chat_highlight.h"
#include "features/fleet_bar.h"
#include "features/free_chests.h"
#include "features/job_notifications.h"
#include "features/lifetime_stats.h"
#include "features/logbook.h"
#include "features/medals.h"
#include "features/ngo_settings.h"
#include "features/officer_tabs.h"
#include "features/raid_list.h"
#include "features/war_balance.h"
#include "features/war_fleets.h"
#include "features/war_systems.h"
#include "features/war_status.h"
#include "features/war_territories.h"
#include "features/war_mode.h"
#include "features/update_check.h"
#include "features/window_placement.h"
#include "reload.h"
#include "settings/catalog.h"
#include "settings/shortcut_editing.h"
#include "shortcuts.h"
#include "text.h"
#include "translations.h"

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/spdlog.h>
#include <toml++/toml.h>
#include <unity/input.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <source_location>
#include <sstream>
#include <utility>

namespace
{
std::array<bool, std::to_underlying(unity::KeyCode::Max)> held{};
int                                                       failures = 0;

void Check(bool condition, const char* what, std::source_location where = std::source_location::current())
{
  if (!condition) {
    std::cerr << where.file_name() << ":" << where.line() << ": " << what << '\n';
    ++failures;
  }
}

void Hold(std::initializer_list<unity::KeyCode> keys)
{
  held.fill(false);
  for (auto key : keys)
    held[std::to_underlying(key)] = true;
}

toml::table Load(std::string_view settings, bool extended = true, bool experimental = false)
{
  toml::table parsed;
  Shortcut::Set(Shortcut::Parse(toml::parse(settings), parsed, extended, experimental));
  return parsed;
}

std::string Value(const toml::table& parsed, std::string_view section, std::string_view key)
{ return parsed[section][key].value_or(std::string("<missing>")); }

void ShipHints()
{
  // A locked dock F leaves native G at the sixth selectable position (the reported 1,2,3,4,5,7 layout).
  const std::array gapped_fleets{0, 1, 2, 3, 4, 6};
  auto             ship_hint = [&](Action action) {
    return ShipShortcutHintAction(action, gapped_fleets.size(), [&](std::size_t i) { return gapped_fleets[i]; });
  };
  Check(ship_hint(Action::kSelectShip7) == Action::kSelectShip6,
        "Native ship G must advertise the sixth mod shortcut when dock F is locked");
  Check(ship_hint(Action::kSelectShip5) == Action::kSelectShip5, "Earlier ship hints must stay unchanged");
  Check(ship_hint(Action::kSelectShip6) == Action::kCount, "Missing dock must not advertise a shortcut");
  const std::array reordered_fleets{7, 0, 2, -1, 6, 4, 1, 3, 5};
  auto             reordered_hint = [&](Action action) {
    return ShipShortcutHintAction(action, reordered_fleets.size(), [&](std::size_t i) { return reordered_fleets[i]; });
  };
  Check(reordered_hint(Action::kSelectShip8) == Action::kSelectShip1, "Ship hints must follow bar order");
  Check(reordered_hint(Action::kSelectShip7) == Action::kSelectShip5,
        "Null fleet entries must preserve the positions passed to RequestSelect");
  Check(reordered_hint(Action::kSelectShip6) == Action::kCount,
        "Fleet beyond the eight supported mod shortcuts must not advertise a shortcut");
  Shortcut::Bindings custom{};
  custom[std::to_underlying(Action::kSelectShip6)].push_back(KeyChord::Parse("CTRL-F8"));
  Shortcut::Set(std::move(custom));
  Check(Shortcut::Hint(ship_hint(Action::kSelectShip7)) == "^F8",
        "Gapped ship hint must use the actual custom binding, not a hardcoded number");

  // System labels know the fleet ID. Two fleet IDs can share the same low 32 bits.
  const std::array<int64_t, 9> ids{42, 0, 7, 8, 9, 0x10000002a, 10, 11, 12};
  auto                         system_hint = [&](int64_t id) { return SystemFleetShortcut(id, ids); };
  Check(system_hint(0x10000002a) == "^F8", "System labels match the full fleet ID across empty slots");
  Check(system_hint(42).empty() && system_hint(0).empty(), "Unbound and missing fleets keep their dock letters");
  Check(system_hint(12).empty() && system_hint(13).empty(),
        "Fleets outside the selectable bar keep their native label");
}

void StringHelpers()
{
  Check(StrSplit(" a, ,b ,", ',') == std::vector<std::string>{"a", "b"}, "StrSplit trims and drops empty tokens");
  Check(StrSplit("", ',').empty(), "StrSplit of nothing");
  // A view into a longer string must not pick up the text after it.
  constexpr std::string_view padded = " warp  ";
  Check(AsciiStrToUpper(StripAsciiWhitespace(padded)) == "WARP", "upper-casing a trimmed view");
  Check(AsciiStrToLower("FeDeRaTiOn") == "federation", "lower-casing");
}

void Timestamps()
{
  Check(ParseUtcTimestamp("1970-01-01T00:00:00") == 0, "epoch");
  Check(ParseUtcTimestamp("2024-05-01T12:34:56Z") == 1714566896, "UTC with zone suffix");
  Check(ParseUtcTimestamp("2024-05-01T12:34:56.789Z") == 1714566896, "fraction ignored");
  Check(ParseUtcTimestamp("2024-02-30T00:00:00") == std::nullopt, "invalid date");
  Check(ParseUtcTimestamp("2024-05-01 12:34:56") == std::nullopt, "wrong separator");
  Check(ParseUtcTimestamp("") == std::nullopt, "empty");
}

void ToastText()
{
  using namespace toast_text;
  const std::vector<std::string> values{"Kirk", "7", ""};
  Check(FormatPlaceholders("{0} scored {1}", values) == "Kirk scored 7", "plain placeholders");
  Check(FormatPlaceholders("Lv.{1:000}", values) == "Lv.007", "zero-padded placeholder");
  Check(FormatPlaceholders("{0}{0}", values) == "KirkKirk", "repeated placeholder");
  Check(FormatPlaceholders("{10} and {1}", values) == "{10} and 7", "{1} does not match {10}");
  Check(FormatPlaceholders("{2} stays", values) == "{2} stays", "empty values are left alone");
  Check(FormatPlaceholders("{1:x2}", values) == "7", "other formats are filled unpadded");
  const std::vector<std::string> literal_values{"{1}", "Enterprise"};
  Check(FormatPlaceholders("{0} vs {1}", literal_values) == "{1} vs Enterprise",
        "replacement text stays literal instead of being interpreted as another placeholder");
  Check(FormatPlaceholders("{00} {+1} {99999999999999999999999999} {0", values)
            == "{00} {+1} {99999999999999999999999999} {0",
        "malformed, overflowing and unclosed placeholders remain unchanged");
  Check(StripRichText("<color=#FF0000>Red</color> <b>bold</b>") == "Red bold", "rich text tags removed");
  Check(StripRichText("a < b") == "a < b", "an unclosed '<' is text");
  Check(TitleCase("USS ENTERPRISE-D") == "Uss Enterprise-D", "title case");
  Check(HullKeyName("Hull_L30_Destroyer_Klingon_LIVE") == "Lv.30 Destroyer Klingon", "hull key with level");
  Check(HullKeyName("Hull_BORG_CUBE") == "BORG CUBE", "hull key without level");
}

void ShipNames()
{
  Check(NormalizeShipName("  U.S.S. Enterprise-D ") == "ENTERPRISE D", "ship names drop USS and punctuation");
  Check(NormalizeShipName("d'deridex__b") == "DDERIDEX B", "ship names collapse separators");
  const auto academy = ShipNameWords("Academy Athena");
  Check(ShipNameMatches(academy, ShipNameWords("athena")), "a ship name matches its last word");
  Check(ShipNameMatches(academy, ShipNameWords("ACADEMY ATHENA")), "a ship name matches all its words");
  Check(!ShipNameMatches(academy, ShipNameWords("academy")), "a ship name does not match its first word");
  Check(!ShipNameMatches(academy, ShipNameWords("")), "an empty pattern matches nothing");
  Check(!ShipNameMatches(ShipNameWords("Thena"), ShipNameWords("Athena")), "words match whole");
}

void SearchText()
{
  Check(SearchMatches("Temporal Shard", "temporal"), "search ignores case");
  Check(SearchMatches("Temporal Shard", "shard temp"), "search words match anywhere, in any order");
  Check(SearchMatches("Temporal Shard", "  "), "an empty search matches everything");
  Check(!SearchMatches("Temporal Shard", "temporal mastery"), "every search word must match");
  Check(SearchMatches("K'T'INGA SCALE REPLICA", "ktinga"), "search ignores symbols in the name");
  Check(SearchMatches("Ktinga Scale", "k't'inga"), "search ignores symbols in the search");
  Check(SearchMatches("U.S.S. Discovery Scale Replica", "uss disc"), "dotted names match without dots");
  Check(SearchMatches("Temporal Shard", "'"), "a search of only symbols matches everything");
}

void Chords()
{
  const auto chord = KeyChord::Parse("ctrl-shift-f1");
  Check(chord.key == unity::KeyCode::F1, "chord key");
  Check(chord.modifiers.size() == 2, "chord modifiers");
  Check(chord.Text() == "CTRL-SHIFT-F1", "chord text");
  Check(chord.Hint() == "^+F1", "chord badge");
  Check(KeyChord::Parse("SHIFT-+").Hint() == "+PLS", "plus key as the primary key");
  Check(KeyChord::Parse("CTRL").key == unity::KeyCode::None, "modifier alone has no key");
  Check(KeyChord::Parse("NONSENSE").key == unity::KeyCode::None, "unknown key");
  Check(KeyChord::Parse("CTRL-A-B").key == unity::KeyCode::B && KeyChord::Parse("CTRL-A-B").Text() == "CTRL-B",
        "with two keys the last counts, and the text shows it");
  Check(KeyChord::Parse("pgup-lshift").Hint() == "<+PU", "modifiers come first in the badge");
}

void KeyRanges()
{
  for (const auto [name, key] : {std::pair{"A", unity::KeyCode::A},
                                 {"Z", unity::KeyCode::Z},
                                 {"0", unity::KeyCode::Alpha0},
                                 {"9", unity::KeyCode::Alpha9},
                                 {"F1", unity::KeyCode::F1},
                                 {"F9", unity::KeyCode::F9},
                                 {"F10", unity::KeyCode::F10},
                                 {"F15", unity::KeyCode::F15},
                                 {"KEY0", unity::KeyCode::Keypad0},
                                 {"KEY9", unity::KeyCode::Keypad9}}) {
    const auto chord = KeyChord::Parse(name);
    Check(chord.key == key && chord.Text() == name && chord.Hint() == name, "key range and display compatibility");
  }
  for (const auto name : {"F0", "F16", "F01", "F1X", "KEY00", "KEY10", "KEY", "KEY1X", "F999999999999"})
    Check(KeyChord::Parse(name).key == unity::KeyCode::None, "out-of-range and noncanonical names stay invalid");
}

void DefaultBindings()
{
  const auto fixture = toml::parse_file(STFC_SHORTCUT_DEFAULTS);
  for (const auto [extended, experimental] : {std::pair{false, false}, {false, true}, {true, false}, {true, true}}) {
    const auto parsed = Load("", extended, experimental);
    for (const auto& [tier, entries] : fixture) {
      const bool enabled = tier == "always" || (extended && (tier == "extended" || experimental));
      for (const auto& [key, expected] : *entries.as_table()) {
        if (enabled) {
          Check(Value(parsed, "shortcuts", key.str()) == expected.value_or(std::string{}),
                "default chord compatibility");
          Check(Value(parsed, "shortcuts_source", key.str()) == "default", "default binding source compatibility");
        } else
          Check(!parsed["shortcuts"][key.str()], "optional shortcut gates stay unchanged");
      }
    }
    // Every shortcut's default is pinned here, so the parser never meets a default without a valid chord.
    for (const auto& [key, value] : *parsed["shortcuts"].as_table())
      Check(fixture["always"][key] || fixture["extended"][key] || fixture["experimental"][key],
            "every shortcut has a default in shortcut_defaults.toml");
  }
}

void Loading()
{
  auto parsed = Load(R"(
    [shortcuts]
    show_galaxy = "CTRL-G | F8"
    show_system = ""
    show_events = "BOGUS"
    quit = 42
    set_hotkeys_disble = "F3"
  )");
  Check(Shortcut::Describe(Action::kShowGalaxy) == "CTRL-G | F8", "both alternatives bound");
  Check(Shortcut::Hint(Action::kShowGalaxy) == "^G", "badge shows the first alternative");
  Check(Value(parsed, "shortcuts", "show_galaxy") == "CTRL-G | F8", "vars records the bindings");
  Check(Value(parsed, "shortcuts_source", "show_galaxy") == "config", "source is the settings file");

  Check(Shortcut::Describe(Action::kShowSystem).empty(), "an empty string disables the binding");
  Check(Value(parsed, "shortcuts", "show_system") == "NONE", "disabled binding recorded as NONE");

  Check(Shortcut::Describe(Action::kShowEvents) == std::string("SHIFT-E"),
        "a binding with no valid key falls back to the default");
  Check(Value(parsed, "shortcuts_source", "show_events") == "default", "fallback recorded as default");
  Check(Shortcut::Describe(Action::kQuit) == std::string("F10"), "a non-string falls back too");

  Check(Shortcut::Describe(Action::kDisableHotKeys) == "F3", "deprecated alias still binds");
  Check(Value(parsed, "shortcuts_source", "set_hotkeys_disabled") == "alias:set_hotkeys_disble", "alias source");

  Check(!Shortcut::Describe(Action::kShowBookmarks).empty(), "extended shortcuts load when extended");
  parsed = Load("");
  Check(Shortcut::Describe(Action::kQuit) == "F10", "loading again replaces earlier bindings");
  Check(Shortcut::Describe(Action::kShowLookup).empty(), "experimental shortcuts need experimental");
  parsed = Load("", false);
  Check(Shortcut::Describe(Action::kShowBookmarks).empty(), "extended shortcuts are skipped otherwise");
  Check(Value(parsed, "shortcuts", "show_bookmarks") == "<missing>", "skipped shortcuts are not recorded");
}

void MiningPreviewSettings()
{
  auto parsed = Load("[shortcuts]\naction_view = 'CTRL-F8|MOUSE4'\n");
  Check(Shortcut::Describe(Action::kCycleMiningPreview) == "CTRL-F8 | MOUSE4", "mining inherits the custom View keys");
  Check(Value(parsed, "shortcuts_source", "cycle_mining_preview") == "inherited:action_view",
        "the effective mining shortcut records inheritance");
  Load("[shortcuts]\naction_view = 'NONE'\n");
  Check(Shortcut::Describe(Action::kCycleMiningPreview).empty(), "mining inherits an unbound View shortcut");
  Load("[shortcuts]\naction_view = 'V'\ncycle_mining_preview = ''\n");
  Check(Shortcut::Describe(Action::kCycleMiningPreview).empty() && Shortcut::Describe(Action::kActionView) == "V",
        "an explicit empty mining shortcut leaves View bound");
  Load("[shortcuts]\naction_view = 'V'\ncycle_mining_preview = 'F8'\n");
  Check(Shortcut::Describe(Action::kCycleMiningPreview) == "F8" && Shortcut::Describe(Action::kActionView) == "V",
        "mining can use a dedicated shortcut");

  toml::table defaults;
  const auto  default_config = Config::Parse({}, defaults, false);
  Check(default_config->ui.mining_preview_auto_open && default_config->ui.mining_preview_cargo_first,
        "occupied mining previews retain the upstream automatic cargo-first default");
  toml::table effective;
  const auto  config = Config::Parse(
      toml::parse("[ui]\nmining_preview_auto_open = false\nmining_preview_cargo_first = false\n"), effective, false);
  Check(!config->ui.mining_preview_auto_open && !config->ui.mining_preview_cargo_first,
        "shortcut-only and ship-first can be selected");
}

// The English example documents every setting. Each key it sets must be one the mod reads, and none may be
// rejected: otherwise the example and the reader have drifted apart.
void ExampleSettings()
{
  // TODO(alex): auto_confirm_discovery is documented but has never been read by any release; drop it from the
  // examples, or implement it.
  static const std::set<std::string> kDocumentedButUnread{"ui.auto_confirm_discovery"};

  std::vector<std::string> rejected;
  auto                     logger = std::make_shared<spdlog::logger>(
      "settings", std::make_shared<spdlog::sinks::callback_sink_mt>([&](const spdlog::details::log_msg& message) {
        if (message.level >= spdlog::level::warn)
          rejected.emplace_back(message.payload.data(), message.payload.size());
      }));
  const auto previous = spdlog::default_logger();
  spdlog::set_default_logger(logger);

  auto example = toml::parse_file(STFC_EXAMPLE_SETTINGS);
  // Experimental settings and shortcuts are only read with this on.
  example["control"].as_table()->insert_or_assign("enable_experimental", true);
  toml::table effective;
  const auto  config = Config::Parse(example, effective, false);
  spdlog::set_default_logger(previous);

  for (const auto& message : rejected)
    std::cerr << "rejected: " << message << '\n';
  Check(rejected.empty(), "the example parses without warnings");

  // Every value the example sets appears among the values the mod used.
  const std::function<void(const toml::table&, const toml::table*, const std::string&)> compare =
      [&](const toml::table& documented, const toml::table* used, const std::string& path) {
        for (const auto& [key, node] : documented) {
          const auto  name = path.empty() ? std::string(key.str()) : path + "." + std::string(key.str());
          const auto* next = used ? used->get(key) : nullptr;
          if (const auto* table = node.as_table()) {
            compare(*table, next ? next->as_table() : nullptr, name);
          } else if (!next && !kDocumentedButUnread.contains(name)) {
            std::cerr << "unread setting: " << name << '\n';
            Check(false, "every example setting is read");
          }
        }
      };
  compare(example, &effective, "");

  Check(config->graphics.ui_scale > 0.0f, "example values are applied");
  Check(config->ui.hud_q_trials == MissionHudVisibility::kAuto
            && config->ui.hud_field_training == MissionHudVisibility::kAuto
            && config->ui.hud_outposts == MissionHudVisibility::kAuto
            && config->ui.hud_missions == MissionHudVisibility::kAuto,
        "example HUD settings use native visibility");
  Check(effective["sync"]["fleets"].value<bool>() == false, "the example documents fleet sync, off by default");
}

void NotificationAudio()
{
  struct Fixture {
    NotificationSound sound;
    std::string_view  name;
    size_t            bytes;
  };
  constexpr Fixture fixtures[] = {
      {NotificationSound::kNone, "none", 0},           {NotificationSound::kDefault, "default", 17240},
      {NotificationSound::kInfo, "info", 18918},       {NotificationSound::kSuccess, "success", 26148},
      {NotificationSound::kWarning, "warning", 31264}, {NotificationSound::kAlarm, "alarm", 37440},
      {NotificationSound::kArrival, "arrival", 26146}, {NotificationSound::kSoft, "soft", 19976},
      {NotificationSound::kPing, "ping", 8422},        {NotificationSound::kRepair, "repair", 27912},
  };
  for (const auto& fixture : fixtures) {
    toml::table effective;
    const auto  config =
        Config::Parse(toml::parse(std::string("[audio]\nalert_victory = \"") + AsciiStrToUpper(fixture.name) + "\""),
                      effective, false);
    Check(NotificationSoundName(fixture.sound) == fixture.name && config->audio.alert_victory == fixture.sound,
          "cue names round-trip");
    const auto data = NotificationSoundBytes(fixture.sound);
    Check(data.size() == fixture.bytes, "cue length matches the independent pre-refactor fixture");
    Check(NotificationSoundBytes(fixture.sound).data() == data.data(), "cue data stays cached");
    if (data.empty())
      continue;
    const auto word = [&](size_t at) {
      return uint32_t(data[at]) | uint32_t(data[at + 1]) << 8 | uint32_t(data[at + 2]) << 16
             | uint32_t(data[at + 3]) << 24;
    };
    Check(std::string_view(reinterpret_cast<const char*>(data.data()), 4) == "RIFF"
              && std::string_view(reinterpret_cast<const char*>(data.data() + 8), 8) == "WAVEfmt ",
          "WAV signature");
    Check(word(4) == data.size() - 8 && word(40) == data.size() - 44, "WAV chunk lengths");
    Check(word(24) == 44100 && word(28) == 88200 && data[20] == 1 && data[22] == 1 && data[34] == 16,
          "cue data is 44.1kHz mono 16-bit PCM");
  }
  // Settings parsing trims and lower-cases, so " none " is a valid name there.
  for (const auto& [name, expected] :
       std::initializer_list<std::pair<std::string_view, NotificationSound>>{{"off", NotificationSound::kNone},
                                                                             {"silent", NotificationSound::kNone},
                                                                             {"victory", NotificationSound::kSuccess},
                                                                             {"warn", NotificationSound::kWarning},
                                                                             {"attack", NotificationSound::kAlarm},
                                                                             {"arrive", NotificationSound::kArrival},
                                                                             {"quiet", NotificationSound::kSoft},
                                                                             {"repaired", NotificationSound::kRepair},
                                                                             {"unknown", NotificationSound::kNone}}) {
    toml::table effective;
    const auto config = Config::Parse(toml::parse(std::string("[audio]\nalert_defeat = \"") + std::string(name) + "\""),
                                      effective, false);
    Check(config->audio.alert_defeat == expected, "legacy cue aliases remain valid, unknown names fall back to none");
  }
}

void PrivateMessageAudio()
{
  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->audio.alert_private_message == NotificationSound::kNone, "private message sound is opt-in");
  const auto configured = Config::Parse(toml::parse("[audio]\nalert_private_message = 'PiNg'"), effective, false);
  Check(configured->audio.alert_private_message == NotificationSound::kPing
            && Value(effective, "audio", "alert_private_message") == "ping",
        "private message sound uses the same cue choices as existing alerts");

  private_message_audio::Gate gate;
  Check(gate.Observe({"incoming", "friend", "local"}, "local", true), "a new incoming private message can play");
  Check(!gate.Observe({"incoming", "friend", "local"}, "local", true), "a repeated message stays silent");
  Check(!gate.Observe({"self", "local", "local"}, "local", true), "our own message stays silent");
  Check(!gate.Observe({"muted", "friend", "local", true}, "local", true), "a muted sender stays silent");
  Check(!gate.Observe({"muted", "friend", "local"}, "local", true), "unmuting does not replay an old message");
  Check(!gate.Observe({"disabled", "friend", "local"}, "local", false), "disabled audio stays silent");
  Check(!gate.Observe({"disabled", "friend", "local"}, "local", true), "enabling audio does not replay an old message");
  Check(!gate.Observe({"", "friend", "local"}, "local", true)
            && !gate.Observe({"unknown-sender", "", "local"}, "local", true)
            && !gate.Observe({"unknown-local", "friend", "local"}, "", true)
            && !gate.Observe({"unknown-receiver", "friend", ""}, "local", true),
        "unobserved message or account identities stay silent");

  private_message_audio::Inbox inbox;
  const auto                   before_reload = inbox.Epoch();
  inbox.Push(before_reload, {"queued", "friend", "local"});
  inbox.Reset();
  inbox.Push(before_reload, {"in-flight", "friend", "local"});
  Check(inbox.Take().empty(), "reload drops pending messages and old callbacks");
  inbox.Push(inbox.Epoch(), {"incoming", "friend", "local"});
  const auto resumed = inbox.Take();
  Check(resumed.size() == 1 && !gate.Observe(resumed.front(), "local", true), "a duplicate stays silent after reload");
  Check(inbox.Take().empty(), "the frame consumes each handoff once");
  inbox.Push(inbox.Epoch(), {"new-after-reload", "local", "local"});
  const auto previous_account = inbox.Take();
  Check(previous_account.size() == 1 && !gate.Observe(previous_account.front(), "other-account", true),
        "a callback from the old account cannot sound for the new account after reload");
  Check(gate.Observe({"incoming", "friend", "other-account"}, "other-account", true),
        "a different account uses a fresh ID cache");
}

void DailyFactionSettings()
{
  const std::vector<std::string> all{"federation", "klingon", "romulan"};
  toml::table                    effective;
  for (const auto text : {"", "[ui]\ndaily_bulk_claim_factions = \"\"", "[ui]\ndaily_bulk_claim_factions = \"   \""}) {
    const auto config = Config::Parse(toml::parse(text), effective, false);
    Check(config->ui.daily_bulk_claim_factions == all, "missing and blank faction filters select all main factions");
    Check(effective["ui"]["daily_bulk_claim_factions"].value<std::string>() == "federation,klingon,romulan",
          "effective settings materialize the explicit daily faction default");
    Check(!config->ui.auto_confirm_alliance_contribution, "alliance contribution confirmation is opt-in");
  }
  for (const auto filter : {"none", "NONE,federation"}) {
    const auto config = Config::Parse(toml::parse(std::string("[ui]\ndaily_bulk_claim_factions = \"") + filter + "\""),
                                      effective, false);
    Check(config->ui.daily_bulk_claim_factions == std::vector<std::string>{"none"}, "none overrides named factions");
  }
  const auto config = Config::Parse(
      toml::parse(
          "[ui]\ndaily_bulk_claim_factions = \"Federation,romulan\"\nauto_confirm_alliance_contribution = true"),
      effective, false);
  Check(config->ui.daily_bulk_claim_factions == std::vector<std::string>{"federation", "romulan"},
        "named faction filters remain case-insensitive");
  Check(config->ui.auto_confirm_alliance_contribution, "alliance contribution setting survives parsing");
}

void DefenseSchedule()
{
  using namespace defense_schedule;
  LoaderDefense parsed;
  Check(ParseDefenseTime("27.11. 13:00", parsed) && parsed.year == 0 && parsed.month == 11 && parsed.day == 27
            && parsed.hour == 13 && parsed.minute == 0,
        "a defense time without a year");
  Check(ParseDefenseTime(" 1.2.2027  9:05 ", parsed) && parsed.year == 2027 && parsed.month == 2 && parsed.day == 1
            && parsed.hour == 9 && parsed.minute == 5,
        "single digits, a year and extra spaces");
  Check(ParseDefenseTime("2026-11-28 14:00", parsed) && parsed.year == 2026 && parsed.month == 11 && parsed.day == 28,
        "an ISO defense date");
  Check(ParseDefenseTime("Fr 13:00", parsed) && parsed.weekday == 5 && parsed.month == 0 && parsed.hour == 13,
        "a weekly defense");
  Check(ParseDefenseTime("sonntag 9:30", parsed) && parsed.weekday == 0 && ParseDefenseTime("Sat. 18:00", parsed)
            && parsed.weekday == 6,
        "weekdays in German or English, long or short");
  Check(ParseDefenseTime("27.11. 13:00", parsed) && parsed.weekday == -1, "a date is no weekly defense");
  for (const auto* bad : {"", "27.11.", "Fx 13:00", "Fr 25:00", "Fr", "27.11. 24:00",
                          "32.11. 13:00", "27.13. 13:00", "27.11. 13",
                          "27.11. 13:00x", "-1.11. 13:00", "27.11.26 13:00"}) {
    LoaderDefense untouched;
    Check(!ParseDefenseTime(bad, untouched) && untouched.month == 0, "a malformed defense time is rejected");
  }

  Check(Countdown(30) == "in 1 Min", "a countdown never shows less than a minute");
  Check(Countdown(20 * 60) == "in 20 Min", "minutes");
  Check(Countdown(2 * 3600 + 20 * 60) == "in 2 Std 20 Min", "hours and minutes");
  Check(Countdown(26 * 3600) == "in 1 T 2 Std", "days and hours");

  const auto at = [](const char* text) {
    LoaderDefense defense;
    ParseDefenseTime(text, defense);
    return DefenseStart(defense, 0);
  };
  std::vector<LoaderDefense> defenses(3);
  ParseDefenseTime("27.11.2026 18:00", defenses[0]);
  ParseDefenseTime("27.11.2026 13:00", defenses[1]);
  ParseDefenseTime("20.11.2026 13:00", defenses[2]);
  defenses[0].system = "Tazolka";
  defenses[0].level  = 1;
  defenses[1].system = "Aylus";
  defenses[1].level  = 1;
  defenses[2].system = "Vorbei";
  Check(DefenseTip(defenses, at("27.11.2026 10:40"))
            == "Gebietsverteidigung: Aylus (Stufe 1) am Fr 27.11. um 13:00 Uhr, in 2 Std 20 Min. Danach: Tazolka "
               "(Stufe 1) am Fr 27.11. um 18:00 Uhr.",
        "the next defense with its countdown, then the one after it");
  Check(DefenseTip(defenses, at("27.11.2026 13:30"))
            == "Gebietsverteidigung: Aylus (Stufe 1) läuft gerade (seit 13:00 Uhr). Danach: Tazolka (Stufe 1) am Fr "
               "27.11. um 18:00 Uhr.",
        "a running defense");
  Check(DefenseTip(defenses, at("27.11.2026 18:30"))
            == "Gebietsverteidigung: Tazolka (Stufe 1) läuft gerade (seit 18:00 Uhr).",
        "the last running defense");
  Check(!DefenseTip(defenses, at("27.11.2026 19:00")), "no tip once every defense has ended");
  defenses[1].level = 0;
  Check(DefenseTip(defenses, at("27.11.2026 13:30"))->starts_with("Gebietsverteidigung: Aylus läuft gerade"),
        "a defense without a level");

  // 27.11.2026 is a Friday.
  LoaderDefense weekly;
  ParseDefenseTime("Fr 13:00", weekly);
  Check(DefenseStart(weekly, at("25.11.2026 20:00")) == at("27.11.2026 13:00"), "a weekly defense later this week");
  Check(DefenseStart(weekly, at("27.11.2026 13:30")) == at("27.11.2026 13:00"), "a weekly defense still running");
  Check(DefenseStart(weekly, at("27.11.2026 14:00")) == at("04.12.2026 13:00"), "then the one a week later");
  ParseDefenseTime("Do 23:30", weekly);
  Check(DefenseStart(weekly, at("27.11.2026 00:10")) == at("26.11.2026 23:30"),
        "a weekly defense running past midnight");
  std::vector<LoaderDefense> week(2);
  ParseDefenseTime("Sa 14:00", week[0]);
  ParseDefenseTime("Fr 18:00", week[1]);
  week[0].system = "Duportas";
  week[1].system = "Tazolka";
  Check(DefensePanelText(week, at("28.11.2026 15:30")) == "Verteidigung: Tazolka\nFr 18:00 Uhr, in 6 T 2 Std",
        "after the last one of the week, the first one of the next");

  LoaderDefense new_year;
  ParseDefenseTime("02.01. 13:00", new_year);
  Check(DefenseStart(new_year, at("31.12.2026 20:00")) == at("02.01.2027 13:00"),
        "a date without a year is the one closest to now");

  toml::table effective;
  const auto  config = Config::Parse(toml::parse(R"([graphics]
loader_tips = ["Erste Regel", "   ", 7, "Zweite Regel"]
loader_tips_game_share = 1.5
loader_defenses = [
  { system = "Aylus", level = 1, time = "27.11. 13:00" },
  { system = "Ohne Stufe", time = "2026-11-28 14:00" },
  { system = "Kaputt", level = 1, time = "Fx 13:00" },
  { level = 2, time = "27.11. 13:00" },
])"),
                                    effective, false);
  Check(config->graphics.loader_tips == std::vector<std::string>{"Erste Regel", "Zweite Regel"},
        "blank and non-string tips are skipped");
  Check(config->graphics.loader_tips_game_share == 0.5f, "a game share outside 0 to 1 keeps the default");
  Check(config->graphics.loader_defenses.size() == 2 && config->graphics.loader_defenses[0].system == "Aylus"
            && config->graphics.loader_defenses[1].level == 0,
        "valid defenses are kept and the level is optional");
  const auto* recorded = effective["ngo"]["loader_defenses"].as_array();
  Check(recorded && recorded->size() == 2, "the vars file lists the defenses used");
  Check(config->graphics.defense_timer, "the defense panel is on by default");
  {
    toml::table effective_scale;
    Check(Config::Parse(toml::table{}, effective_scale, false)->graphics.defense_timer_scale == 1.5f,
          "the defense panel is drawn larger by default");
    Check(Config::Parse(toml::parse("[graphics]\ndefense_timer_scale = 2.0"), effective_scale, false)
                  ->graphics.defense_timer_scale
              == 2.0f,
          "the defense panel takes its size");
    Check(Config::Parse(toml::parse("[graphics]\ndefense_timer_scale = 9"), effective_scale, false)
                  ->graphics.defense_timer_scale
              == 1.5f,
          "a defense panel size out of range keeps the default");
  }

  defenses[1].level = 1;
  Check(DefensePanelText(defenses, at("27.11.2026 10:40"))
            == "Verteidigung: Aylus (Stufe 1)\nFr 13:00 Uhr, in 2 Std 20 Min",
        "the panel shows the next defense and its countdown");
  Check(DefensePanelText(defenses, at("27.11.2026 13:05")) == "Verteidigung: Aylus (Stufe 1)\nläuft gerade",
        "the panel shows a running defense");
  Check(!DefensePanelText(defenses, at("27.11.2026 19:00")), "no panel once every defense has ended");

  const std::vector<int32_t> leads{30, 10};
  int32_t                    sent = std::numeric_limits<int32_t>::max();
  Check(!DueReminder(31 * 60, leads, sent), "no reminder before the first lead");
  Check(DueReminder(30 * 60, leads, sent) == 30, "the first lead is sent");
  Check(!DueReminder(25 * 60, leads, sent), "a lead is sent once");
  Check(DueReminder(9 * 60, leads, sent) == 10, "the next lead follows");
  Check(!DueReminder(60, leads, sent) && !DueReminder(0, leads, sent), "nothing after the last lead or the start");
  sent = std::numeric_limits<int32_t>::max();
  Check(DueReminder(5 * 60, leads, sent) == 10 && !DueReminder(4 * 60, leads, sent),
        "a late start sends only the closest lead");

  const auto reminders = Config::Parse(toml::parse("[ui]\ndefense_reminders = \"10, 30, x, 0, 30, 2000\""),
                                       effective, false);
  Check(reminders->ui.defense_reminders == std::vector<int32_t>{30, 10}, "reminder minutes are sorted and checked");
  Check(effective["ngo"]["defense_reminders"].value<std::string>() == "30, 10", "the vars file lists the reminders");
  Check(Config::Parse(toml::table{}, effective, false)->ui.defense_reminders.empty(), "reminders are off by default");
}

// [ngo] defenses_from_game and shield_reminders: the game's territories merged with the own defenses, and the peace
// shield reminder choices.
void TerritorySchedule()
{
  using territory_schedule::GameTerritory;
  // Takeovers from local times, so the checks hold in any time zone. 04.12.2026 is a Friday, 06.12. a Sunday.
  const auto at = [](int32_t day, int32_t hour) {
    std::tm local{};
    local.tm_year  = 2026 - 1900;
    local.tm_mon   = 11;
    local.tm_mday  = day;
    local.tm_hour  = hour;
    local.tm_isdst = -1;
    return static_cast<int64_t>(std::mktime(&local));
  };
  const std::vector<GameTerritory> game{
      {.id = 1, .tier = 4, .next_takeover = at(6, 19)},
      {.id = 2, .tier = 1, .next_takeover = at(4, 15)},
      {.id = 3, .tier = 2, .next_takeover = 0},
  };
  const std::vector<LoaderDefense> own{
      {.system = "Tazolka", .hour = 18, .minute = 0, .weekday = 5},
      {.system = "Qoda", .hour = 19, .minute = 0, .weekday = 0},
      {.system = "Armada", .hour = 20, .minute = 0, .weekday = 3},
  };
  const auto merged = territory_schedule::Merge(game, own);
  Check(merged.size() == 4, "game territories with a takeover come first, then the own defenses that name none");
  Check(merged.size() == 4 && merged[0].from_game && merged[0].defense.system == "Gebiet"
            && merged[0].defense.weekday == 5 && merged[0].defense.hour == 15 && merged[0].defense.level == 1
            && merged[0].own_row == -1,
        "an unnamed territory is listed weekly at its local takeover time, with its tier");
  Check(merged.size() == 4 && merged[1].from_game && merged[1].defense.system == "Qoda"
            && merged[1].defense.weekday == 0 && merged[1].defense.level == 4 && merged[1].own_row == 1,
        "an own defense on the same day and time names the territory");
  Check(merged.size() == 4 && !merged[2].from_game && merged[2].defense.system == "Tazolka" && merged[2].own_row == 0
            && !merged[3].from_game && merged[3].own_row == 2,
        "own defenses that name no territory stay, with their rows");
  Check(territory_schedule::Defenses(merged).size() == 4, "the merged list feeds the timer and reminders");
  const std::vector<GameTerritory> named{
      {.id = 1, .tier = 4, .next_takeover = at(6, 19), .name = "Qoda"},
      {.id = 2, .tier = 1, .next_takeover = at(4, 15), .name = "Nujord"},
  };
  const auto by_game = territory_schedule::Merge(named, own);
  Check(by_game.size() == 4 && by_game[0].defense.system == "Nujord" && by_game[0].named_by_game
            && by_game[0].own_row == -1,
        "a territory the game names has the game's name");
  Check(by_game.size() == 4 && by_game[1].defense.system == "Qoda" && by_game[1].named_by_game
            && by_game[1].own_row == 1 && !by_game[2].from_game && by_game[2].defense.system == "Tazolka",
        "the game's name wins over an own defense on the same day and time, which is not listed again");
  Check(!merged[1].named_by_game && merged[1].defense.system == "Qoda", "without the game's name the own one stays");
  const auto own_only = territory_schedule::Merge({}, own);
  Check(own_only.size() == 3 && !own_only[0].from_game && own_only[1].own_row == 1,
        "without game territories the own defenses stay as they are");

  using territory_schedule::StepShieldChoice;
  Check(territory_schedule::ShieldChoice({30, 5}) == 2 && territory_schedule::ShieldChoice({15}) == -1,
        "the shield reminder choices are found");
  Check(StepShieldChoice({30, 5}, 1) == std::vector<int32_t>{60, 10} && StepShieldChoice({60, 10}, 1)
            == std::vector<int32_t>{5} && StepShieldChoice({5}, -1) == std::vector<int32_t>{60, 10},
        "the arrows step through the choices and wrap around");
  Check(StepShieldChoice({15}, 1) == std::vector<int32_t>{30, 5}, "a hand-written list steps to the default");
  Check(territory_schedule::ShieldLeadText({30, 5}) == "30 und 5 Min." && territory_schedule::ShieldLeadText({}) == "aus",
        "the panel names the choice");
  Check(territory_schedule::ReminderSetting({30, 5}) == "30, 5", "the setting is written as a comma list");
  Check(territory_schedule::ShieldTitle(30 * 60) == "Friedensschild endet in 30 Min", "the notification counts down");

  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->ui.defenses_from_game && defaults->ui.shield_reminders == std::vector<int32_t>{30, 5},
        "game defenses and the shield reminder are on by default");
  Check(effective["ngo"]["shield_reminders"].value<std::string>() == "30, 5"
            && effective["ngo"]["defenses_from_game"].value<bool>() == true,
        "the vars file records them under [ngo]");
  const auto off = Config::Parse(toml::parse("[ngo]\nshield_reminders = \"\"\ndefenses_from_game = false"), effective,
                                 false);
  Check(off->ui.shield_reminders.empty() && !off->ui.defenses_from_game, "both can be switched off");
}

// [ngo] chest_reminder and buff_reminder: when they are due, what they say, and the settings.
void DailyReminders()
{
  using namespace daily_reminders;
  Check(StepLead(kChestChoices, 60, kChestDefault, 1) == 120 && StepLead(kChestChoices, 180, kChestDefault, 1) == 30
            && StepLead(kChestChoices, 30, kChestDefault, -1) == 180
            && StepLead(kBuffChoices, 7, kBuffDefault, 1) == 10,
        "the lead times step through the choices, wrap around, and start over from the default");
  Check(LeadText(30) == "30 Min." && LeadText(60) == "1 Std." && LeadText(180) == "3 Std." && LeadText(0) == "aus",
        "the panel names the lead time");
  Check(Left(3600) == "1 Std." && Left(3601) == "1 Std. 1 Min." && Left(45 * 60) == "45 Min." && Left(1) == "1 Min.",
        "time left rounds up to whole minutes");

  // The thresholds of 04.12.: 50, 90, 140, 190, 260 and 270 points.
  const std::vector<int64_t> thresholds{50, 90, 140, 190, 260, 270};
  Check(Unclaimed(thresholds, 200, -1) == 4 && Unclaimed(thresholds, 200, 3) == 0 && Unclaimed(thresholds, 270, 3) == 2
            && Unclaimed({}, 200, -1) == -1,
        "the waiting chests are counted from the thresholds, unknown without them");

  const std::time_t reset = 1'796'000'000;
  const ChestRow    row{.points = 200, .last_claimed = 1, .claimable = true, .reset = reset};
  Check(!ChestDue(row, 60, reset - 61 * 60, 0) && ChestDue(row, 60, reset - 60 * 60, 0)
            && ChestDue(row, 60, reset - 10 * 60, 0),
        "the chest reminder is due within the lead time, also when the game starts late");
  Check(!ChestDue(row, 60, reset - 30 * 60, reset + 1) && ChestDue(row, 60, reset - 30 * 60, reset - 86'400),
        "once per reset; the time left wobbling by a second does not send it twice");
  auto claimed      = row;
  claimed.claimable = false;
  Check(!ChestDue(claimed, 60, reset - 30 * 60, 0) && !ChestDue(row, 0, reset - 30 * 60, 0)
            && !ChestDue(row, 60, reset + 1, 0),
        "no reminder when all chests are claimed, when it is off, or after the reset");
  const auto ends = defense_schedule::Clock(reset);
  Check(ChestTitle() == "Tagestruhen nicht abgeholt"
            && ChestBody(2, 200, reset, reset - 3600)
                   == "2 Truhen sind erreicht, aber noch nicht abgeholt (200 Punkte). Neustart um " + ends
                          + ", noch 1 Std."
            && ChestBody(1, 50, reset, reset - 1800).starts_with("1 Truhe ist erreicht,")
            && ChestBody(1, 50, reset, reset - 1800).ends_with(", noch 30 Min.")
            && !ChestBody(1, 50, reset, reset - 1800).contains("..")
            && ChestBody(-1, 200, reset, reset - 3600).starts_with("Mindestens eine Truhe ist erreicht,"),
        "the chest notification says how many wait, or at least one");

  Check(!BuffDue(reset, 10, reset - 11 * 60, 0) && BuffDue(reset, 10, reset - 10 * 60, 0)
            && !BuffDue(reset, 10, reset - 5 * 60, reset) && BuffDue(reset + 3600, 10, reset + 3000, reset)
            && !BuffDue(reset, 0, reset - 60, 0) && !BuffDue(reset, 10, reset, 0),
        "a buff reminder is due once per end, again for a renewed buff");
  {
    std::map<std::string, std::time_t> sent;
    const std::vector<Buff> same{{.id = 1, .end = reset, .name = "Verstärker"},
                                 {.id = 2, .end = reset, .name = "Verstärker"},
                                 {.id = 3, .end = reset, .name = "Verstärker"},
                                 {.id = 4, .end = reset, .name = "Frachtraum"}};
    const auto first = DueBuffs(same, 10, reset - 5 * 60, sent);
    Check(first.size() == 2 && first[0].name == "Verstärker" && first[1].name == "Frachtraum"
              && DueBuffs(same, 10, reset - 4 * 60, sent).empty(),
          "one buff the game lists under several ids gets one reminder");
  }
  Check(BuffTitle(10 * 60) == "Buff läuft in 10 Min. ab"
            && BuffBody("Abbaugeschwindigkeit +50 %", reset) == "Abbaugeschwindigkeit +50 % endet um " + ends + ".",
        "the buff notification names the buff and its end");
  Check(FillName("7 Tage lang +{0:P0} erhöhter isolytischer Schaden", 0.75f)
                == "7 Tage lang +75 % erhöhter isolytischer Schaden"
            && FillName("+{0} Frachtraum", 2.5) == "+2.5 Frachtraum" && FillName("7-Tage-Serie", 1) == "7-Tage-Serie",
        "a buff's name gets its value as the game shows it");

  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->ui.chest_reminder == 60 && defaults->ui.buff_reminder == 10
            && effective["ngo"]["chest_reminder"].value<int64_t>() == 60
            && effective["ngo"]["buff_reminder"].value<int64_t>() == 10,
        "both reminders are on by default and recorded under [ngo]");
  const auto set = Config::Parse(toml::parse("[ngo]\nchest_reminder = 0\nbuff_reminder = 30"), effective, false);
  Check(set->ui.chest_reminder == 0 && set->ui.buff_reminder == 30, "they can be switched off and set");
  const auto odd = Config::Parse(toml::parse("[ngo]\nchest_reminder = 45\nbuff_reminder = 7"), effective, false);
  Check(odd->ui.chest_reminder == 60 && odd->ui.buff_reminder == 10, "other lead times fall back to the default");
}

// [ngo] free_chests: which free chests are worth a notification, and when.
void FreeChests()
{
  using namespace free_chests;
  constexpr std::time_t kNow = 1'800'000'000, kDay = 24 * 3600;
  const auto ids = [](const std::vector<Chest>& chests) {
    std::vector<int64_t> list;
    for (const auto& chest : chests)
      list.push_back(chest.id);
    return list;
  };
  using Ids = std::vector<int64_t>;

  Check(Free({.id = 1, .uses = 1}, kNow) && Free({.id = 1, .uses = -1}, kNow) && !Free({.id = 1}, kNow)
            && !Free({.id = 1, .from = kNow + 1}, kNow) && Free({.id = 1, .from = kNow}, kNow)
            && !Free({.id = 1, .uses = 1, .until = kNow}, kNow),
        "a chest is free with uses left or once its lock ends, and never after the offer ended");
  Check(Body(1) == "Eine kostenlose Truhe liegt im Shop bereit."
            && Body(31) == "31 kostenlose Truhen liegen im Shop bereit.",
        "the notification counts the chests");

  // 1 and 2 are daily chests claimed six seconds apart, 3 is a ten minute chest, 4 has never been seen locked.
  Watch      watch;
  const auto locked = std::vector<Chest>{{.id = 1, .from = kNow + kDay},
                                         {.id = 2, .from = kNow + kDay + 6},
                                         {.id = 3, .from = kNow + 600},
                                         {.id = 4, .uses = 1}};
  Check(watch.Take(locked, kNow) && watch.long_locked == std::set<int64_t>{1, 2} && !watch.Take(locked, kNow),
        "only a lock of more than 30 minutes is learned, and only once");
  Check(watch.Ready(kNow).empty() && watch.Ready(kNow + 700).empty(), "short and unknown chests are not reported");
  auto now = kNow + kDay;
  Check(ids(watch.Ready(now)) == Ids{1} && !watch.Due(watch.Ready(now), now),
        "the first waits for the one right behind");
  now += 6 + kSettle;
  Check(ids(watch.Ready(now)) == Ids{1, 2} && watch.Due(watch.Ready(now), now), "then both are due together");
  watch.Told(watch.Ready(now), now);
  Check(!watch.Due(watch.Ready(now), now) && !watch.Due(watch.Ready(now + kDay), now + kDay),
        "the same chests are told of once");

  // 1 is collected; the answer lists only this chest.
  watch.Take({{.id = 1, .from = now + 3600}}, now);
  Check(watch.Known() == 4 && ids(watch.Ready(now)) == Ids{2}, "an answer with one chest keeps the others");
  now += 3600 + kSettle;
  Check(ids(watch.Ready(now)) == Ids{1, 2} && watch.Due(watch.Ready(now), now), "a collected chest is news again");
  watch.Told(watch.Ready(now), now);
  watch.Take({{.id = 2, .from = now + kShortLock + 1}, {.id = 3, .uses = 1}}, now);
  Check(watch.Known() == 2 && watch.Ready(now).empty(), "a whole new list drops the chests no longer in it");

  // At most one notification in half an hour.
  Watch paced;
  paced.long_locked = {5, 6};
  paced.Take({{.id = 5, .uses = 1}, {.id = 6, .from = kNow + 600}}, kNow);
  Check(paced.Due(paced.Ready(kNow), kNow), "a chest learned earlier is due at game start");
  paced.Told(paced.Ready(kNow), kNow);
  Check(!paced.Due(paced.Ready(kNow + 900), kNow + 900) && paced.Due(paced.Ready(kNow + kPause), kNow + kPause),
        "a chest that comes free soon after waits for the pause to end");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.free_chests
            && effective["ngo"]["free_chests"].value<bool>() == true
            && !Config::Parse(toml::parse("[ngo]\nfree_chests = false"), effective, false)->ui.free_chests,
        "it is on by default, recorded under [ngo], and can be switched off");
}

// The statistics' tab "Logbuch": days and weeks told in sentences.
void Logbook()
{
  using namespace logbook;
  using session_stats::Source;
  const auto day_of = [](int32_t year, int32_t month, int32_t day) {
    return battle_stats::DaysFromCivil(year, month, day);
  };
  const auto kTuesday = day_of(2026, 12, 22);
  const auto all      = [](const Entry& entry) {
    std::string text;
    for (const auto& line : entry.lines)
      text += line + "\n";
    return text;
  };
  const auto has = [&](const Entry& entry, std::string_view part) { return all(entry).find(part) != std::string::npos; };

  Check(Stardate(kTuesday) == "2026.356" && Stardate(day_of(2028, 12, 31)) == "2028.366"
            && Stardate(day_of(2027, 1, 1)) == "2027.001",
        "the stardate is the year and its day");
  Check(Dates(day_of(2026, 12, 14), day_of(2026, 12, 20)) == "14. bis 20. Dezember 2026"
            && Dates(day_of(2026, 11, 30), day_of(2026, 12, 6)) == "30. November bis 6. Dezember 2026"
            && Dates(day_of(2026, 12, 28), day_of(2027, 1, 3)) == "28. Dezember 2026 bis 3. Januar 2027",
        "a week's dates");
  Check(Times(1) == "einmal" && Times(12) == "zwölfmal" && Times(1118) == "1.118-mal", "how often");
  Check(OnDuty(3 * 3600 + 600) == " · 3 Std. 10 Min. im Dienst" && OnDuty(7200) == " · 2 Std. im Dienst"
            && OnDuty(59).empty(),
        "time on duty");

  Day day;
  Check(all(DayEntry(kTuesday, day, {}, 5, true)) == "Noch gibt es nichts zu berichten.\n"
            && all(DayEntry(kTuesday, day, {}, 5, false)) == "Keine Einträge an diesem Tag.\n"
            && DayEntry(kTuesday, day, {}, 5, false).closing.empty(),
        "a day without anything");

  const auto group = [](Day& of, Group kind) -> session_stats::Tally& {
    return of.counts.groups[static_cast<size_t>(kind)];
  };
  day.counts.total                     = {214, 206, 8};
  group(day, Group::kPolaron)          = {118, 117, 1};
  group(day, Group::kRaid)             = {80, 80, 0};
  day.counts.kinds[static_cast<size_t>(battle_stats::Kind::kRaid)]    = {80, 80, 0};
  day.counts.kinds[static_cast<size_t>(battle_stats::Kind::kStation)] = {1, 0, 1};
  day.hours[13] = 64;
  day.lost      = {{"SNAKEHEAD", 2}};
  day.seconds   = 3 * 3600 + 600;
  day.chests    = 96;
  day.gained    = {{1, 700}, {2, 900}, {3, 5000}, {4, 300}, {970475396, 50}};
  day.sources[static_cast<size_t>(Source::kRaid)] = {{1, 600}, {2, 900}};
  const auto label = [](int64_t id) {
    using session_stats::Label;
    return id == 3             ? Label{"x", "Internal thing", false, false}
           : id == 970475396   ? Label{"rep:Federation", "Ruf Föderation", true}
           : id == 4 || id == 1 ? Label{"parsteel", "Parstahl"}
                               : Label{"ore", "Erz"};
  };
  auto loot = BestLoot(day, label);
  Check(loot.text == "Parstahl" && loot.amount == 1000 && loot.source == Source::kRaid,
        "the most by name, without internal names and reputation");
  day.sources[static_cast<size_t>(Source::kRaid)][1] = 500;
  Check(!BestLoot(day, label).source, "half of it is not most of it");
  Check(BestLoot({}, label).amount == 0, "no loot");

  const auto entry = DayEntry(kTuesday, day, loot, 5, false);
  Check(entry.sub == "Sternzeit 2026.356 · Dienstag, 22. Dezember · 3 Std. 10 Min. im Dienst" && entry.tiles.empty(),
        "a day's heading");
  Check(has(entry, "214 Gefechte") && has(entry, "206") && has(entry, "Polaron-Prototypen, 118-mal."), "the fights");
  Check(has(entry, "wischen 18 und 19 Uhr") && has(entry, "64 Gefechte"), "the busiest hour counts from the reset");
  Check(has(entry, "*80 Raids*") && has(entry, "*SNAKEHEAD* wurde zweimal zerstört. Unsere Station wurde einmal angegriffen."),
        "raids, losses and the station");
  Check(has(entry, "*1.000 Parstahl*, das meiste davon aus Raids. Wir haben 96 Kisten geöffnet."
                   " Bei den Fraktionen haben wir 50 Rufpunkte dazugewonnen."),
        "loot, chests and reputation");
  Check(all(entry) == all(DayEntry(kTuesday, day, loot, 5, false)), "a past day keeps its words");
  Check(!entry.closing.empty() && DayEntry(kTuesday, day, loot, 5, true).closing.starts_with("Der Tag ist noch nicht"),
        "today goes on");
  // Whatever the variants are, no place is left open, and the stars come in pairs.
  for (int64_t i = 0; i < 60; ++i) {
    const auto text = all(DayEntry(kTuesday + i, day, loot, 5, false));
    Check(text.find('{') == std::string::npos && std::ranges::count(text, '*') % 2 == 0, "every variant is complete");
  }

  Day midnight = day;
  midnight.hours.fill(0);
  midnight.hours[18] = 20;
  Check(has(DayEntry(kTuesday, midnight, {}, 5, false), "wischen 23 und 24 Uhr"), "the hour before midnight");

  Day counted;
  counted.counts.total = {2, 0, 2};
  Check(has(DayEntry(kTuesday, counted, {}, 5, false), "*2 Gefechte* geführt und keines davon gewonnen.")
            && has(DayEntry(kTuesday, counted, {}, 5, false), "deshalb sind nur die Kämpfe bekannt"),
        "a day the mod did not run on");

  Day ships;
  ships.lost = {{"A", 1}, {"B", 3}, {"C", 1}, {"D", 1}, {"Unbekanntes Schiff", 1}};
  Check(LostText(ships) == "Zerstört wurden *B* (dreimal), *A*, *C* und 2 weitere.", "several ships lost");
  ships.lost = {{"A", 1}, {"B", 1}};
  Check(LostText(ships) == "Zerstört wurden *A* und *B*.", "two ships lost");
  ships.lost = {{"Unbekanntes Schiff", 1}};
  Check(LostText(ships) == "Ein eigenes Schiff wurde zerstört." && LostText({}).empty(), "a ship without its name");

  // The week.
  const auto       monday = day_of(2026, 12, 14);
  std::vector<Day> days(7);
  days[0] = day;
  days[5].counts.total       = {341, 341, 0};
  days[5].seconds            = 3600;
  const auto week = WeekEntry(monday, days, loot, 500, false);
  Check(week.title == "Logbuch: Letzte Woche"
            && week.sub == "14. bis 20. Dezember 2026 · Sternzeit 2026.348 bis 2026.354 · 4 Std. 10 Min. im Dienst",
        "a week's heading");
  Check(week.tiles.size() == 4 && week.tiles[0].value == "555" && week.tiles[1].value == "98 %"
            && week.tiles[2].value == "80" && week.tiles[3].value == "2",
        "a week's numbers, the wins rounded down");
  Check(has(week, "2 Tage im Einsatz, *555 Gefechte*, 547 Siege. Das sind *11 % mehr Gefechte* als in der Woche davor.")
            && has(week, "*Stärkster Tag:* Samstag mit 341 Gefechten.")
            && has(week, "*Lieblingsgegner:* Polaron-Prototypen, 118-mal getroffen.")
            && has(week, "*Sorgenkind:* *SNAKEHEAD* wurde zweimal zerstört.") && has(week, "*Station:* einmal angegriffen."),
        "a week's lines");
  Check(!has(WeekEntry(monday, days, loot, 0, false), "Woche davor") && !has(WeekEntry(monday, days, loot, 500, true), "davor"),
        "no comparison without the week before, or while the week runs");
  Check(Change(50, 100) == "Das sind *50 % weniger Gefechte* als in der Woche davor."
            && Change(1000, 1001) == "Das sind etwa so viele wie in der Woche davor.",
        "the change");
  Check(all(WeekEntry(monday, std::vector<Day>(7), {}, 0, false)) == "Keine Einträge in dieser Woche.\n"
            && WeekEntry(monday, std::vector<Day>(7), {}, 0, false).tiles.empty(),
        "a week without anything");

  session_stats::Book book;
  const auto          noon = [](int64_t index) { return index * 86400 + 12 * 3600; };
  book.Played(1, noon(kTuesday - 1), noon(kTuesday - 1) + 60, 5);
  book.Played(2, noon(kTuesday - 4), noon(kTuesday - 4) + 60, 5);
  const auto items = DayItems(book, kTuesday);
  Check(items.size() == 3 && items[0].key == kToday && items[0].label == "Heute" && items[1].label == "Gestern"
            && items[2].label == "Freitag" && items[2].side == "Fr 18.12." && items[2].key == kTuesday - 4,
        "today and the days with something to tell");
  const auto weeks = WeekItems(book, kTuesday);
  Check(weeks.size() == 2 && weeks[0].side == "1 Tag" && weeks[1].side == "1 Tag" && weeks[1].key == kLastWeek,
        "the weeks");

  // The week before last: a day the book still has, and one only the lifetime file has.
  session_stats::Book old;
  const auto          before = monday - 7;
  old.AddBattle(1, noon(before), 5, Group::kBorg, battle_stats::Kind::kHostile, true, false, {}, 0);
  old.AddBattle(2, noon(before + 6), 5, Group::kBorg, battle_stats::Kind::kHostile, true, false, {}, 0);
  lifetime_stats::Archive archive;
  archive.KeepExpired(old, before + session_stats::Book::kKeptDays);
  Check(WeekBattles(book, &archive, before) == 1 && WeekBattles(old, &archive, before) == 2
            && WeekBattles(old, nullptr, before) == 2,
        "the week before, each day once");
  Check(WeekBattles(book, &archive, before - 7) == 0 && WeekBattles(old, nullptr, before - 1) == 0
            && WeekBattles({}, nullptr, before) == 0,
        "a week the mod saw only a part of is not compared with");

  Check(Pieces("a *b* c") == std::vector<std::pair<std::string, bool>>{{"a ", false}, {"b", true}, {" c", false}}
            && Pieces("*b*").size() == 1 && Pieces("").empty(),
        "the pieces of a line");
  Check(Rich("*b* c") == "<b><color=#FFFFFF>b</color></b> c", "rich text");
}

// [ngo] medals: what counts, the levels, the ranks, the mining tours, what the player is told, and the badges.
// The alpha's tour and what its error report may hold. The tokens here are made up.
void AlphaParts()
{
  using namespace alpha_intro;
  Check(FeatureOn(0) == nullptr && FeatureOn(kChangesPage) == nullptr && FeatureOn(kOverviewPage) == nullptr
            && FeatureOn(kCount - 1) == nullptr,
        "the greeting, the changes, the overview and the last page show no feature");
  for (int32_t page = kOverviewPage + 1; page < kCount - 1; ++page)
    Check(FeatureOn(page) && FeatureOn(page)->picture != Picture::kNone && !FeatureOn(page)->find.empty(),
          "each page between shows one");
  Check(Turn(0, -1) == 0 && Turn(0, 1) == 1 && Turn(kCount - 1, 1) == kCount - 1, "the tour ends at both ends");
  Check(ShownFile().contains("\"" + std::string(kRelease) + "\"") && !ShownFile().contains("\"alpha-release-3\""), "the file says which tour was shown, not the one before");

  constexpr std::string_view settings = "[ngo]\nfleet_bar = true\nmy_token = \"geheim-0815-geheim\"\n"
                                        "[sync]\nurl = \"https://eins.example\"\ntoken = \"aaaa-bbbb-cccc-dddd\"\n"
                                        "[sync.targets.zwei]\nurl = \"https://zwei.example\"\n"
                                        "token = \"eeee-ffff-0000-1111\"\nproxy = \"\"\n[ui]\nshow = 3\n";
  const auto clean = alpha_report::CleanSettings(settings);
  Check(clean && clean->contains("fleet_bar = true") && clean->contains("show = 3"), "the switches stay");
  Check(clean && !clean->contains("aaaa") && !clean->contains("eeee") && !clean->contains("geheim-0815")
            && !clean->contains("example"),
        "no token and no address leaves the PC");
  Check(!alpha_report::CleanSettings("[sync\ntoken = \"aaaa-bbbb-cccc-dddd\""), "unreadable settings stay out");

  const auto secrets = alpha_report::Secrets(settings);
  Check(secrets.size() == 4, "the sync section's texts are known");
  const auto log = alpha_report::CleanLog("[2026-12-22 10:00:00.000] [default] [info] eins\n"
                                          "[2026-12-22 10:00:01.000] [default] [debug] config sync.url = x, token abc\n"
                                          "[2026-12-22 10:00:02.000] [default] [info] [Announcements] from A: Hallo\n"
                                          "zweite Zeile aus dem Chat\n"
                                          "[2026-12-22 10:00:03.000] [default] [info] C:\\Users\\muster\\a.txt\n"
                                          "weiter zu https://zwei.example/x mit eeee-ffff-0000-1111\n",
                                          secrets, "C:\\Users\\muster");
  Check(log
            == "[2026-12-22 10:00:00.000] [default] [info] eins\n"
               "[2026-12-22 10:00:03.000] [default] [info] %USERPROFILE%\\a.txt\n"
               "weiter zu [entfernt]/x mit [entfernt]\n",
        "the log loses tokens, chat and the user's folder, and keeps the rest");
  Check(alpha_report::Description(" \n\t\r\n").empty() && alpha_report::Description("").empty(),
        "blanks are no description");
  Check(alpha_report::Description("\nKnopf tut nichts\r\nStufe\v6\r\x01ä \n") == "Knopf tut nichts\nStufe\n6\nä",
        "a description keeps its lines and letters");
  Check(alpha_report::Redact("mit aaaa-bbbb-cccc-dddd in C:\\Users\\muster", secrets, "C:\\Users\\muster")
            == "mit [entfernt] in %USERPROFILE%",
        "a typed token stays on the PC");
  Check(alpha_report::Tail("eins\nzwei\ndrei\n", 7) == "drei\n" && alpha_report::Tail("kurz\n", 9) == "kurz\n",
        "a long log keeps its end");
  Check(alpha_report::Label("<b>Weiter</b>\n>") == "Weiter >" && alpha_report::Label("aäb", 2) == "a",
        "a label is one plain line, never cut inside a letter");

  std::tm time{};
  time.tm_year = 126;
  time.tm_mon  = 11;
  time.tm_mday = 22;
  std::string long_text;
  for (int i = 0; i < 5000; ++i)
    long_text += "Zeile " + std::to_string(i % 7) + "\n";
  const auto zip = alpha_report::Zip({{"info.txt", "Hallo"}, {"leer.txt", ""}, {"protokoll.log", long_text}}, time);
  Check(zip.starts_with("PK\x03\x04") && zip.size() < long_text.size() / 4, "the report is packed");
  if (const char* out = std::getenv("NGO_ALPHA_ZIP"))
    std::ofstream(out, std::ios::binary) << zip;
}

void Medals()
{
  using namespace medals;
  using session_stats::Group;
  Check(Level(kAll[kHunter], 2499) == -1 && Level(kAll[kHunter], 2500) == 0 && Level(kAll[kHunter], 499999) == 3
            && Level(kAll[kHunter], 500000) == 4,
        "a level starts at its step");
  for (const auto& medal : kAll)
    Check(std::ranges::is_sorted(medal.steps) && medal.steps[0] > 0 && !medal.key.empty(), "the steps rise");
  Check(RankOf(0) == 0 && kRanks[RankOf(52)].name == "Commander" && kRanks[RankOf(1000)].name == "Flottenadmiral",
        "the rank goes by the points");
  int32_t most = kSpecialPoints * static_cast<int32_t>(kSpecials);
  most += Points(4) * static_cast<int32_t>(kMedals);
  Check(most >= kRanks.back().points, "the highest rank can be reached");
  Check(Amount(kHunter, 9191) == "9.191" && Amount(kFederation, 503'000'000'000) == "503 Mrd", "how amounts show");

  // Days the day book dropped: three without a loss, one with, two without; then today with a loss.
  constexpr int64_t       kToday = 20000;
  lifetime_stats::Archive archive;
  const auto              keep = [&](int64_t index, int32_t battles, int32_t losses, int32_t lost) {
    session_stats::Day day;
    day.counts.total                                                    = {battles, battles - losses, losses};
    day.counts.kinds[static_cast<size_t>(battle_stats::Kind::kHostile)] = {battles, battles - losses, losses};
    day.counts.groups[static_cast<size_t>(Group::kMirror)]              = {battles, battles - losses, losses};
    if (lost > 0)
      day.lost = {{"Ship", lost}};
    day.seconds = 1800;
    day.chests  = 10;
    archive.Keep(index, day);
  };
  keep(kToday - 9, 600, 0, 0);
  keep(kToday - 8, 10, 0, 0);
  // Not played in between.
  keep(kToday - 6, 10, 0, 0);
  keep(kToday - 5, 100, 6, 5);
  keep(kToday - 4, 10, 0, 0);
  keep(kToday - 3, 10, 0, 0);
  session_stats::Book book;
  auto                facts = FromDays(&archive, book, kToday);
  Check(facts.values[kHunter] == 734 && facts.values[kMirror] == 734 && facts.values[kPolaron] == 0
            && facts.values[kChests] == 60 && facts.values[kDays] == 6 && facts.values[kHours] == 3
            && facts.values[kRecord] == 600,
        "the days add up");
  Check(facts.values[kUnharmed] == 3, "the longest row of days without a ship lost");
  Check(facts.earned[kFlawless] && facts.earned[kKobayashi] && !facts.earned[kBarrage] && !facts.earned[kAllFoes],
        "the special medals from the days");
  Check(FromDays(nullptr, book, kToday).values == Values{}, "nothing without days");
  // The flawless day may still end otherwise while it runs.
  Check(!FromDays(&archive, book, kToday - 9).earned[kFlawless]
            && FromDays(&archive, book, kToday - 9).values[kUnharmed] == 0,
        "a running day is not without a loss yet");
  int64_t id = 1;
  for (int32_t i = 0; i < kBarrageBattles; ++i)
    book.AddBattle(id++, kToday * 86400 + 12 * 3600 + i, 5, Group::kHostile, battle_stats::Kind::kHostile, true, false,
                   {}, 0);
  Check(FromDays(&archive, book, kToday).earned[kBarrage], "300 battles within an hour");
  for (const auto group : {Group::kMirror, Group::kPolaron, Group::kFaction, Group::kAugment, Group::kBorg})
    book.AddBattle(id++, kToday * 86400 + 15 * 3600, 5, group, battle_stats::Kind::kHostile, true, false, {}, 0);
  Check(!FromDays(nullptr, book, kToday).earned[kAllFoes], "one kind of enemy is missing");
  book.AddBattle(id++, kToday * 86400 + 15 * 3600, 5, Group::kSwarm, battle_stats::Kind::kHostile, true, false, {}, 0);
  Check(FromDays(nullptr, book, kToday).earned[kAllFoes], "every kind of enemy in one week");

  Mining mining;
  Check(mining.See(7, FleetMode::kDocked, 0) == 0 && mining.See(7, FleetMode::kOther, 50) == 0, "on its way");
  mining.See(7, FleetMode::kMining, 50);
  mining.See(7, FleetMode::kMining, 400);
  mining.See(7, FleetMode::kOther, 500);
  // Loot from a battle on the way back.
  mining.See(7, FleetMode::kOther, 900);
  Check(mining.See(7, FleetMode::kDocked, 900) == 450 && mining.Tours() == 1 && mining.Amount() == 450,
        "a tour brings what its cargo grew by while mining");
  Check(mining.See(7, FleetMode::kDocked, 0) == 0 && mining.Tours() == 1, "it counts once");
  mining.See(8, FleetMode::kMining, 300);
  Check(mining.See(8, FleetMode::kLost, 0) == 0 && mining.See(8, FleetMode::kDocked, 0) == 0 && mining.Tours() == 1,
        "a destroyed ship brings nothing");
  mining.See(9, FleetMode::kOther, 70);
  Check(mining.See(9, FleetMode::kDocked, 70) == 0 && mining.Tours() == 1, "loot alone is no tour");
  mining.See(10, FleetMode::kMining, 120);

  Board board;
  board.mining                 = mining;
  facts                        = {};
  facts.values[kHunter]        = 16000;
  facts.values[kFederation]    = 503'000'000'000;
  facts.earned[kBarrage]       = true;
  Check(board.Update(facts) && !board.Update(facts) && board.Total() == 3 + 10 + 3, "what the player holds");
  auto news = board.Tell();
  Check(news.title == "Dein Rang: Leutnant" && news.text == "2 Orden, 1 Sonderorden und 16 Punkte schon verdient"
            && board.Tell().title.empty(),
        "the first time sums up, once");
  facts.values[kHunter]     = 100;
  facts.values[kFederation] = 5;
  Check(!board.Update(facts) && board.LevelOf(kHunter) == 1 && board.LevelOf(kFederation) == 3,
        "what is earned stays");
  facts.values[kHunter] = 50000;
  board.Update(facts);
  news = board.Tell();
  Check(news.title == "Neuer Orden: Jäger, Gold" && news.text == "50.000 Feinde besiegt · +3 Punkte"
            && news.rank.empty() && news.level == 2,
        "a new level");
  std::ostringstream text;
  text << board.ToToml();
  const auto stored = Board::FromToml(toml::parse(text.str()));
  Check(stored && stored->Best() == board.Best() && stored->Special() == board.Special()
            && stored->mining.Amount() == 450 && stored->mining.Fleets().at(10).mined == 120
            && Board(*stored).Tell().title.empty(),
        "the file keeps it all");
  Check(!Board::FromToml(toml::table{}), "another file is none");
  facts.values[kDuelist] = 10;
  facts.values[kKlingon] = 1'000'000'000;
  facts.values[kDays]    = 30;
  facts.values[kHours]   = 10;
  board.Update(facts);
  news = board.Tell();
  Check(news.title == "4 neue Orden"
            && news.text == "Duellant (Bronze), Klingonen (Silber), Dienstzeit (Bronze) und 1 weitere"
            && news.rank.empty(),
        "several at once");
  facts.values[kRomulan] = 15'000'000'000;
  board.Update(facts);
  Check(board.Tell().rank == "Neuer Rang: Lieutenant Commander", "a new rank");

  const auto picture = Paint(Icon::kAtom, 2, false, 32);
  const auto at      = [&](int32_t x, int32_t y) { return picture.pixels[static_cast<size_t>((y * 32 + x) * 4 + 3)]; };
  Check(picture.pixels.size() == 32 * 32 * 4 && at(0, 0) == 0 && at(16, 16) == 255, "a badge fills its middle only");
  const auto png = Png(picture);
  Check(png.size() == 8 + 25 + 12 + 2 + 5 + (32 * 4 + 1) * 32 + 4 + 12 && png[1] == 'P' && png.back() == 0x82,
        "the badge as a PNG file");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.medal_notice
            && effective["ngo"]["medal_notice"].value<bool>() == true
            && !Config::Parse(toml::parse("[ngo]\nmedal_notice = false"), effective, false)->ui.medal_notice,
        "the notice is on by default and can be switched off");
}

// [ngo] briefing: what the card says after the player was away.
void Briefing()
{
  using namespace briefing;
  constexpr std::time_t kNow = 1'800'000'000, kHour = 3600;
  Check(Returned(0, kNow) && Returned(kNow - kAway, kNow) && !Returned(kNow - kAway + 1, kNow),
        "a card after half an hour away, and when the mod never saw the player before");
  Check(AwayText(7 * kHour + 40 * 60) == "7 Std. 40 Min." && AwayText(25 * kHour) == "1 Tag 1 Std."
            && AwayText(48 * kHour) == "2 Tage",
        "how long the player was away");
  Check(Places({3}) == "Platz 3" && Places({1, 3}) == "Platz 1 und 3" && Places({1, 3, 4}) == "Platz 1, 3 und 4",
        "the ships' places");

  Data data{.since = kNow - 8 * kHour, .back = kNow};
  Check(Parts(data, kNow).empty() && Greeting(data) == "Willkommen zurück, Captain. Du warst 8 Std. weg.",
        "nothing to say, no parts");
  Check(Greeting({.back = kNow}) == "Willkommen, Captain." && Greeting({.since = kNow - 60, .back = kNow})
            == "Willkommen, Captain.",
        "no absence that is not known or was short");

  // One before the absence and one after it do not count.
  data.fights = {{kNow - 9 * kHour, true, {}}, {kNow - 3 * kHour, true, {}}, {kNow - 5 * kHour, true, {}},
                 {kNow - 2 * kHour, false, {"SNAKEHEAD"}}, {kNow - kHour, false, {"SNAKEHEAD"}},
                 {kNow - kHour, false, {}}, {kNow + 5, true, {}}, {kNow + 5, false, {"MAYFLOWER"}}};
  data.ships  = {{1, "SNAKEHEAD", ShipState::kDocked}, {2, "MAYFLOWER", ShipState::kBusy},
                 {3, "ENTERPRISE", ShipState::kDocked}};
  auto parts  = Parts(data, kNow);
  Check(parts.size() == 2 && parts[0].title == "Während du weg warst" && parts[0].lines.size() == 2
            && parts[0].lines[0].text == "2 Angriffe auf deine Station"
            && parts[0].lines[0].side.starts_with("zuletzt ") && parts[0].lines[0].side.ends_with(" Uhr")
            && parts[0].lines[1] == Line{Tone::kBad, "SNAKEHEAD wurde zerstört", "", false, 1},
        "attacks and lost ships of the absence, each ship once");
  Check(parts[1].lines
                == std::vector<Line>{{Tone::kTodo, "2 Schiffe ohne Aufgabe im Dock", "Platz 1 und 3", false, 0, true}}
            && Worth(parts) && !Worth({parts[1]}) && !Worth({}),
        "docked ships are told of, but are no reason for a card");
  data.fights = {{kNow - kHour, true, {"A"}}, {kNow - kHour, false, {"B"}}, {kNow - kHour, false, {"C"}}};
  parts       = Parts(data, kNow);
  Check(parts[0].lines.size() == 2 && parts[0].lines[0].text == "Ein Angriff auf deine Station"
            && !parts[0].lines[0].side.starts_with("zuletzt") && parts[0].lines[1].text == "3 Schiffe wurden zerstört",
        "many lost ships in one line");
  data.since = 0;
  Check(Parts(data, kNow).front().title == "Das kannst du jetzt tun", "no absence known, nothing told of it");

  // At most three lines, the most useful first.
  data.ships       = {{1, "SNAKEHEAD", ShipState::kDocked}, {2, "MAYFLOWER", ShipState::kCargoFull},
                      {3, "ENTERPRISE", ShipState::kIdleInSpace}};
  data.free_chests = 2;
  data.chests      = {.waiting = 1, .reset = kNow + kHour};
  parts            = Parts(data, kNow);
  Check(parts.size() == 1 && parts[0].lines.size() == kLines
            && parts[0].lines[0] == Line{Tone::kTodo, "MAYFLOWER: Frachtraum voll", "", false, 2}
            && parts[0].lines[1].text == "Eine Tagestruhe nicht abgeholt" && parts[0].lines[1].side.starts_with("Reset ")
            && parts[0].lines[2].text == "2 Gratis-Truhen im Shop",
        "what can be done now");
  data.chests.waiting = -1;
  data.free_chests    = 0;
  parts               = Parts(data, kNow);
  Check(parts[0].lines[1].text == "Tagestruhen nicht abgeholt"
            && parts[0].lines[2] == Line{Tone::kTodo, "ENTERPRISE wartet im All", "", false, 3},
        "chests the game does not count, and an idle ship");

  // What ends soon, the first first; what has longer to go is left out.
  Data ending{.since = kNow - kHour, .back = kNow, .shield = 25 * 60};
  ending.buffs  = {{.id = 1, .end = kNow + 40 * 60, .name = "+75 % Abbau"}, {.id = 2, .end = kNow + 41 * 60,
                                                                            .name = "+75 % Abbau"},
                   {.id = 3, .end = kNow + 2 * kHour, .name = "+10 % Angriff"}};
  ending.events = {{"Borg", 4, 59 * 60}, {"Later", 1, kEventSoon + 1}};
  parts         = Parts(ending, kNow);
  Check(parts.size() == 1 && parts[0].title == "Läuft bald ab"
            && parts[0].lines
                   == std::vector<Line>{{Tone::kSoon, "Friedensschild", "noch 25 Min.", true},
                                        {Tone::kSoon, "Buff „+75 % Abbau“", "noch 40 Min."},
                                        {Tone::kSoon, "Event „Borg“, Platz 4", "noch 59 Min."}},
        "shield, buffs and events that end soon");
  ending.shield = kShieldSoon + 1;
  Check(Parts(ending, kNow)[0].lines.size() == 2, "a shield with hours left is no news");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.briefing
            && effective["ngo"]["briefing"].value<bool>() == true
            && !Config::Parse(toml::parse("[ngo]\nbriefing = false"), effective, false)->ui.briefing,
        "it is on by default, recorded under [ngo], and can be switched off");
}

// [ngo] bridge: the rows of the page beside the game, and the file it loads.
void Bridge()
{
  using namespace bridge;
  using fleet_bar::Protection;
  using fleet_bar::Status;
  constexpr std::time_t kNow = 1'800'000'000, kHour = 3600;

  Check(JobEnd(1000, 600, 0) == 1600 && JobEnd(1000, 600, 250) == 1350 && JobEnd(1000, 600, 900) == 1000,
        "a job ends after its duration, less what sped it up");
  const auto jobs = Running({{JobKind::kResearch, "C", kNow - 9, kNow + 30}, {JobKind::kBuilding, "A", kNow - 9, kNow},
                             {JobKind::kResearch, "B", kNow - 9, kNow + 20}, {JobKind::kTierUp, "D", kNow, kNow + 30}},
                            kNow);
  Check(jobs.size() == 3 && jobs[0].name == "B" && jobs[1].name == "C" && jobs[2].name == "D",
        "every running job, also several of a kind, the next to end first");
  for (const auto kind : {JobKind::kResearch, JobKind::kBuilding, JobKind::kShip, JobKind::kTierUp, JobKind::kAwayTeam,
                          JobKind::kScrap, JobKind::kStationRepair, JobKind::kRefinement})
    Check(!JobKindText(kind).empty() && !JobFallback(kind).empty(), "each kind of job has a text without a name");

  // The ships.
  const fleet_bar::Row mining{.key = 1, .name = "APHELION", .status = Status::kMining, .remaining = 600,
                              .cargo_percent = 72};
  Check(MakeShip(mining, false, kNow)
            == Ship{.key = 1, .name = "APHELION", .status = "Mining", .tone = Tone::kGood, .cargo = 72,
                    .end = kNow + 600},
        "a mining ship with its cargo and when it is done");
  Check(MakeShip(mining, true, kNow)
            == Ship{.key = 1, .name = "APHELION", .status = "Frachtraum voll", .tone = Tone::kWarn, .cargo = 100},
        "a full hold has no time left");
  auto over = mining;
  over.protection = Protection::kOver;
  auto near = mining;
  near.protection = Protection::kNear;
  Check(MakeShip(over, false, kNow).tone == Tone::kBad && MakeShip(near, false, kNow).tone == Tone::kWarn,
        "the bar in the color of the protected cargo");
  const auto with = [&](Status status) { return MakeShip({.key = 2, .name = "NEWGRANGE", .status = status}, false, kNow); };
  Check(with(Status::kDocked).free && with(Status::kIdle).free && !with(Status::kWarping).free
            && with(Status::kWarping).tone == Tone::kFlight && with(Status::kDocked).tone == Tone::kCalm
            && with(Status::kDestroyed).note == "Reparatur nötig" && with(Status::kDocked).end == 0,
        "ships ready for something to do, and those under way");

  // The alerts.
  const std::vector ships{MakeShip(mining, false, kNow), MakeShip(mining, true, kNow), MakeShip(over, false, kNow),
                          with(Status::kDestroyed), with(Status::kBattling)};
  Check(Alerts(ships, kNow + 20 * 60, kNow)
            == std::vector<Alert>{{"NEWGRANGE", "zerstört", 0, true}, {"Friedensschild", "endet in", kNow + 20 * 60},
                                  {"APHELION", "Frachtraum voll"}, {"APHELION", "Fracht nicht mehr geschützt"}},
        "what needs the player now, the worst first");
  Check(Alerts({ships[0]}, kNow + 31 * 60, kNow).empty() && Alerts({}, 0, kNow).empty(),
        "nothing to say, no alert");

  // The deadlines: of the defenses the next three.
  std::vector<LoaderDefense> defenses;
  for (const int32_t hours : {5, 2, 30, 50}) {
    auto defense  = territory_schedule::WeeklyAt(kNow + hours * kHour);
    defense.system = "S" + std::to_string(hours);
    defenses.push_back(defense);
  }
  const auto minute    = [](std::time_t time) { return time - time % 60; };
  const auto deadlines = Deadlines(kNow + 3 * kHour, {{.id = 1, .end = kNow + kHour, .name = "+75 % Abbau"},
                                                      {.id = 2, .end = kNow - 1, .name = "alt"}},
                                   defenses, {.waiting = -1, .reset = kNow + 4 * kHour}, kNow);
  Check(deadlines
            == std::vector<Deadline>{{"Buff „+75 % Abbau“", kNow + kHour}, {"Gebiet S2", minute(kNow + 2 * kHour)},
                                     {"Friedensschild", kNow + 3 * kHour},
                                     {"Tagestruhen abholen", kNow + 4 * kHour}, {"Gebiet S5", minute(kNow + 5 * kHour)},
                                     {"Gebiet S30", minute(kNow + 30 * kHour)}},
        "what ends, the next first");
  auto running   = territory_schedule::WeeklyAt(kNow - 20 * 60);
  running.system = "Aylus";
  Check(Deadlines(0, {}, {running}, {}, kNow)
            == std::vector<Deadline>{{"Gebiet Aylus läuft, noch", minute(kNow - 20 * 60) + kHour}},
        "a defense that has begun, until it ends");
  const auto events = Events({{"Later", 9, 700}, {"Over", 1, 0}, {"Soon", 4, 60}}, kNow);
  Check(events == std::vector<Event>{{"Soon", {4, 0, 0}, kNow + 60}, {"Later", {9, 0, 0}, kNow + 700}},
        "the running events, the next to end first");
  using Side = briefing::Event::Side;
  Check(Events({{"Armada", 38, 9000, Side::kAlliance}, {"Armada", 2, 9001}, {"Armada", 5, 90'000}, {"Armada", 7, 9002},
                {"Borg", 3, 8000, Side::kServer}},
               kNow)
            == std::vector<Event>{{"Borg", {0, 0, 3}, kNow + 8000}, {"Armada", {2, 38, 0}, kNow + 9000},
                                  {"Armada", {7, 0, 0}, kNow + 9002}, {"Armada", {5, 0, 0}, kNow + 90'000}},
        "one row for the same event of player and alliance, and none lost");

  // The names.
  Check(Plain("<color=#fac710>Vorhut</color>-Basisfracht 5") == "Vorhut-Basisfracht 5"
            && Plain("7⇵ Seltenes-Erz 5") == "Seltenes-Erz 5" && Plain("⇵ Erz") == "Erz" && Plain("7⇵").empty(),
        "no markup and no sorting mark of the game");
  Check(Plain("100 Tage") == "100 Tage" && Plain("a < b > c") == "a < b > c" && Plain("<>") == "<>" && Plain("x <b") == "x <b"
            && Plain("").empty(),
        "any other name as it is");

  // What happened between two looks.
  const auto seen = [](Status status, bool full = false, int64_t fleet = 11) {
    return Look::ShipSeen{{.key = 1, .name = "APHELION", .status = status, .fleet_id = fleet}, full};
  };
  const auto ship_change = [&](Look::ShipSeen before, Look::ShipSeen after) {
    return Happened({.ships = {std::move(before)}}, {.ships = {std::move(after)}}, kNow);
  };
  const auto one = [&](std::string tag, std::string name, Tone tone) {
    return std::vector<Happening>{{kNow, std::move(tag), std::move(name), tone}};
  };
  Check(ship_change(seen(Status::kRepairing), seen(Status::kDocked)) == one("Repariert", "APHELION", Tone::kGood)
            && ship_change(seen(Status::kBattling), seen(Status::kDestroyed)) == one("Zerstört", "APHELION", Tone::kBad)
            && ship_change(seen(Status::kMining), seen(Status::kIdle)) == one("Abgebaut", "APHELION", Tone::kGood)
            && ship_change(seen(Status::kMining), seen(Status::kIdle, true)) == one("Voll", "APHELION", Tone::kWarn),
        "a ship repaired, lost, done mining or full");
  Check(ship_change(seen(Status::kMining), seen(Status::kWarping)).empty()
            && ship_change(seen(Status::kWarping), seen(Status::kIdle)).empty()
            && ship_change(seen(Status::kIdle, true), seen(Status::kIdle, true)).empty()
            && ship_change(seen(Status::kRepairing), seen(Status::kDocked, false, 12)).empty(),
        "no word of a ship called back, an arrival, what was so before, or another ship in the slot");
  const Job research{JobKind::kResearch, "Warpspulen 5", kNow - 900, kNow};
  Check(Happened({.jobs = {research}}, {}, kNow) == one("Fertig", "Forschung Warpspulen 5", Tone::kGood)
            && Happened({.jobs = {{JobKind::kBuilding, "Gebäude im Ausbau", 5, kNow + 200}}}, {}, kNow)
                   == one("Fertig", "Bau", Tone::kGood)
            && FinishedName({JobKind::kAwayTeam, "Außeneinsatz"}) == "Außeneinsatz",
        "a finished job by kind and name, also one finished early for free");
  auto named = research;
  named.name = "Forschung läuft";
  auto cancelled = research;
  cancelled.end  = kNow + 3 * kHour;
  Check(Happened({.jobs = {named}}, {.jobs = {research}}, kNow).empty()
            && Happened({.jobs = {cancelled}}, {}, kNow).empty(),
        "a job that only got its name, or was cancelled, did not finish");
  Check(Happened({.shield_end = kNow - 1}, {}, kNow) == one("Abgelaufen", "Friedensschild", Tone::kBad)
            && Happened({.shield_end = kNow + 900}, {}, kNow).empty(),
        "a shield that ran out, not one the game does not tell for a moment");
  const auto chests = [&](int32_t before, int32_t after) {
    return Happened({.ready = true, .daily_chests = before}, {.ready = true, .daily_chests = after}, kNow);
  };
  Check(chests(0, 1) == one("Truhe", "Tagestruhe bereit", Tone::kWarn) && chests(0, -1).size() == 1
            && chests(1, 2).size() == 1 && chests(2, 1).empty() && chests(-1, 1).empty() && chests(1, -1).empty()
            && chests(1, 0).empty(),
        "one more daily chest, also while their number is unknown");
  Check(Happened({.ready = true}, {.ready = true, .free_chests = 1}, kNow)
                == one("Truhe", "Gratis-Truhe bereit", Tone::kWarn)
            && Happened({}, {.ready = true, .daily_chests = 1, .free_chests = 1}, kNow).empty(),
        "a free chest, but not those that already waited when the game started");

  // What is kept.
  std::vector<Happening> kept{{kNow - 300, "Voll", "A", Tone::kWarn}, {kNow - 1200, "Voll", "B", Tone::kWarn},
                              {kNow - kHappenedFor - 1, "Fertig", "Alt", Tone::kGood}};
  Keep(kept, {{kNow, "Voll", "A", Tone::kWarn}, {kNow, "Voll", "B", Tone::kWarn}}, kNow);
  Check(kept
            == std::vector<Happening>{{kNow, "Voll", "B", Tone::kWarn}, {kNow, "Voll", "A", Tone::kWarn},
                                      {kNow - 1200, "Voll", "B", Tone::kWarn}},
        "the newest first, the same again within 10 minutes once, none older than a day");
  Check(FromToml(toml::parse((std::ostringstream() << ToToml(kept, 11)).str()), {9, 11}, kNow) == kept
            && FromToml(ToToml(kept, 11), {12, 0}, kNow).empty() && FromToml({}, {0}, kNow).empty()
            && FromToml(ToToml(kept, 11), {11}, kNow + 2 * kHappenedFor).empty(),
        "the file gives them back, to the same account and for a day");
  for (int i = 0; i < 20; ++i)
    Keep(kept, {{kNow, "Fertig", std::to_string(i), Tone::kGood}}, kNow);
  Check(kept.size() == kMostHappened && kept.front().name == "19", "only the last few are kept");

  // The file.
  Check(Quoted("a\"b\\c\n\x01 Größe") == "\"a\\\"b\\\\c\\u000a\\u0001 Größe\"", "texts cannot leave their quotes");
  Data data{.now = 100, .ready = true};
  data.ships       = {{.key = 3, .name = "X", .status = "Mining", .tone = Tone::kGood, .cargo = 50, .end = 160},
                      {.key = 4, .name = "Y", .status = "Angedockt", .note = "ohne Aufgabe", .free = true}};
  data.jobs        = {{JobKind::kBuilding, "Dock 5", 10, 200}, {JobKind::kResearch, "R 2", 20, 300}};
  data.deadlines   = {{"Friedensschild", 400}};
  data.events      = {{"<b>Borg</b>", {4, 12, 0}, 500}};
  data.alerts      = {{"X", "Frachtraum voll"}, {"Y", "zerstört", 0, true}};
  data.free_chests = 2;
  data.happened    = {{90, "Fertig", "Bau Dock 4", Tone::kGood}};
  data.today       = {.battles = 34, .wins = 32, .losses = 2, .reputation = "+12,4 Mio", .points = 190, .most = 270};
  Check(Script(data) == R"js(bruecke({"zeit":100,"an":true,"bereit":true,
"schiffe":[[3,"X","Mining","gut","",50,160],
 [4,"Y","Angedockt","ruhe","ohne Aufgabe",null,0]],
"auftraege":[["Bau","Dock 5",10,200],
 ["Forschung","R 2",20,300]],
"fristen":[["Friedensschild",400]],
"events":[["Borg",4,12,0,500]],
"alarme":[["X","Frachtraum voll",0,0],
 ["Y","zerstört",0,1]],
"zuletzt":[[90,"Fertig","Bau Dock 4","gut"]],
"heute":[34,32,2,"+12,4 Mio",190,270],
"gratis":2,"truhen":0,"frei":1});
)js",
        "the file as the page reads it");
  Check(Script({.on = false}).starts_with("bruecke({\"zeit\":0,\"an\":false,\"bereit\":false,\n\"schiffe\":[],"),
        "empty lists, and a page that is switched off");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.bridge && effective["ngo"]["bridge"].value<bool>() == true
            && !Config::Parse(toml::parse("[ngo]\nbridge = false"), effective, false)->ui.bridge,
        "it is on by default, recorded under [ngo], and can be switched off");
}

void FleetBar()
{
  using namespace fleet_bar;
  Check(Timer(48) == "0:48" && Timer(252) == "4:12" && Timer(5825) == "1:37:05" && Timer(-3) == "0:00",
        "fleet timers read as m:ss or h:mm:ss");
  Check(ShortName("Jäger", 14) == "Jäger", "a short name stays whole");
  Check(ShortName("Schlachtkreuzer", 14) == "Schlachtkreuz.", "a long name is cut to 14 characters with a dot");
  Check(ShortName("Größenwahnsinn!", 14) == "Größenwahnsin.", "umlauts count as one character");
  Check(ShortName("Größenwahnsinn", 14) == "Größenwahnsinn", "a name of exactly 14 characters stays whole");

  const Row repairing{1, "Schlachtkreuzer", Status::kRepairing, 252, std::nullopt};
  const auto line = Line(repairing, false);
  Check(line.find(">1</color>") != std::string::npos
            && line.find("<noparse>Schlachtkreuz.</noparse>") != std::string::npos
            && line.find("Reparatur") != std::string::npos && line.find("4:12") != std::string::npos,
        "a fleet line has key, name, status and time");
  const Row mining{3, "Bergbau", Status::kMining, 5825, 42};
  Check(Line(mining, false).find("Mining 42%") != std::string::npos, "mining shows how full the cargo is");
  // The protected cargo: a marker in green, amber from 90 % of it, red from 100 %; none when the game gives none.
  const auto protection = [](double cargo, std::optional<int32_t> percent = 40, ProtectionLimits limits = {}) {
    return ProtectionOf(Row{3, "B", Status::kMining, 1, percent, 9, cargo, 500'000}, limits);
  };
  Check(protection(440'000) == Protection::kWithin && protection(450'000) == Protection::kNear
            && protection(499'000) == Protection::kNear && protection(500'000) == Protection::kOver
            && protection(600'000, std::nullopt) == Protection::kNone && ProtectionOf(mining, {}) == Protection::kNone,
        "amber from 90 % of the protected cargo, red from 100 %; none without mining or protected cargo");
  const ProtectionLimits own{0.8, 1.2};
  Check(protection(440'000, 40, own) == Protection::kNear && protection(590'000, 40, own) == Protection::kNear
            && protection(600'000, 40, own) == Protection::kOver,
        "the player's own limits move amber and red");
  Row guarded{3, "Bergbau", Status::kMining, 5825, 42, 9, 420'000, 500'000};
  guarded.protection = ProtectionOf(guarded, {});
  Check(Line(guarded, false, "*").find("Mining <color=#6BD38A>*</color> 42%") != std::string::npos
            && Line(guarded, true, "*").find("<color=#6BD38A>*</color> ") != std::string::npos,
        "a green marker while the cargo is protected");
  const Row large{6, "Mow'ga", Status::kMining, 3350, 0, 9, 132'719, 0};
  Check(Line(large, false).find("Mining <noparse><1%</noparse>") != std::string::npos,
        "a little cargo in a large hold shows as <1%");
  const Row idle{6, "Frachter", Status::kIdle, std::nullopt, std::nullopt};
  Check(Line(idle, false).find("<color=#F0C26B><noparse>Frachter") != std::string::npos
            && Line(idle, false).find("<pos=77%>") == std::string::npos,
        "an idle ship's name stands out, and no timer column is drawn without a timer");
  Check(Line(repairing, true) == "<color=#8EA3BD>1</color> <color=#F29C50>4:12</color>"
            && Line(idle, true) == "<color=#8EA3BD>6</color> <color=#F0C26B>Leerlauf</color>",
        "the compact line has the key and the time, or the status");
  const Row rows[] = {repairing, idle};
  Check(Text(rows, true) == Line(repairing, true) + "\n" + Line(idle, true), "one line per ship");

  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->ui.fleet_bar && defaults->ui.fleet_bar_side == FleetBarSide::kLeft && !defaults->ui.fleet_bar_compact,
        "the fleet bar is on, on the left and full by default");
  Check(Config::Parse(toml::parse("[ui]\nfleet_bar_side = \"Right\""), effective, false)->ui.fleet_bar_side
            == FleetBarSide::kRight,
        "the fleet bar moves to the right");
  Check(defaults->ui.fleet_bar_scale == 1.0f, "the fleet bar is drawn at its own size by default");
  Check(Config::Parse(toml::parse("[ui]\nfleet_bar_scale = 1.5"), effective, false)->ui.fleet_bar_scale == 1.5f,
        "the fleet bar grows by the scale");
  for (const auto* text : {"[ui]\nfleet_bar_scale = 0.2", "[ui]\nfleet_bar_scale = 3.0"})
    Check(Config::Parse(toml::parse(text), effective, false)->ui.fleet_bar_scale == 1.0f,
          "a fleet bar scale outside 0.5 to 2.5 keeps the default");

  const auto ship = [](Status status, std::optional<int32_t> cargo = std::nullopt) {
    return Row{4, "U.S.S. Dauntless", status, std::nullopt, cargo, 77};
  };
  Check(Change(ship(Status::kRepairing), ship(Status::kDocked)) == Event::kRepaired, "a finished repair is reported");
  Check(Change(ship(Status::kWarping), ship(Status::kIdle)) == Event::kArrived
            && Change(ship(Status::kImpulsing), ship(Status::kMining)) == Event::kArrived,
        "an end of warp or impulse is an arrival");
  Check(!Change(ship(Status::kWarpCharging), ship(Status::kWarping)), "charging into warp is no arrival");
  Check(Change(ship(Status::kMining, 95), ship(Status::kMining, 100)) == Event::kCargoFull
            && !Change(ship(Status::kMining, 100), ship(Status::kMining, 100))
            && !Change(ship(Status::kMining, 40), ship(Status::kMining, 41)),
        "a full cargo hold is reported once");
  Check(Change(ship(Status::kMining, 100), ship(Status::kIdle)) == Event::kMiningDone, "the end of mining is reported");
  const auto hold = [](double cargo) {
    Row row{4, "U.S.S. Dauntless", Status::kMining, 60, 40, 77, cargo, 1000};
    row.protection = ProtectionOf(row, {});
    return row;
  };
  Check(Change(hold(800), hold(920)) == Event::kProtectedNear && !Change(hold(920), hold(950))
            && Change(hold(950), hold(1010)) == Event::kProtectedExceeded
            && Change(hold(800), hold(1200)) == Event::kProtectedExceeded && !Change(hold(1010), hold(1200))
            && !Change(hold(500), hold(800)),
        "nearing and going beyond the protected cargo are each reported once");
  const auto off = [](double cargo) { return Row{4, "D", Status::kMining, 60, 40, 77, cargo, 1000}; };
  Check(!Change(off(800), off(1200)),
        "nothing is reported with the marker off");
  Check(EventText(Event::kProtectedNear, 85) == "geschützte Fracht zu 85 % voll",
        "the amber notification names the player's limit");
  Check(Change(ship(Status::kMining), ship(Status::kDestroyed)) == Event::kDestroyed
            && Change(ship(Status::kWarping), ship(Status::kDestroyed)) == Event::kDestroyed,
        "a destroyed ship is reported");
  Check(!Change(ship(Status::kRepairing), ship(Status::kDestroyed))
            && !Change(ship(Status::kDocked), ship(Status::kDestroyed))
            && Change(ship(Status::kDestroyed), ship(Status::kDocked)) == Event::kRepaired
            && Change(ship(Status::kIdle), ship(Status::kDestroyed)) == Event::kDestroyed,
        "a sped-up repair is reported as finished, not as a loss");
  Check(!Change(ship(Status::kMining), ship(Status::kBattling)) && !Change(ship(Status::kIdle), ship(Status::kIdle))
            && !Change(ship(Status::kIdle), ship(Status::kUnknown))
            && !Change(ship(Status::kDocked), ship(Status::kIdle)),
        "fights, unchanged and unknown states and leaving the dock report nothing");
  Check(EventText(Event::kRepaired) == "Reparatur fertig"
            && NotificationTitle(ship(Status::kIdle)) == "4 U.S.S. Dauntless",
        "a notification has the key and whole name, and German text");

  const auto quiet = defaults->ui.fleet_notifications;
  Check(!quiet.Any() && defaults->ui.notify_only_in_background,
        "no fleet notifications by default, and notifications only in the background");
  const auto chosen = Config::Parse(toml::parse("[ui]\nfleet_notifications = \"Repair, cargo_full, bogus\""), effective,
                                    false)
                          ->ui.fleet_notifications;
  Check(chosen.repaired && chosen.cargo_full && !chosen.arrived && !chosen.mining_done && !chosen.destroyed
            && !chosen.protected_cargo,
        "fleet notifications are chosen by name, and unknown names are left out");
  const auto guard = Config::Parse(toml::parse("[ui]\nfleet_notifications = \"Protected_Cargo\""), effective, false)
                         ->ui.fleet_notifications;
  Check(guard.protected_cargo && guard.AnyShip(), "the protected cargo notification is chosen by name");
  Check(defaults->ui.fleet_bar_protected_cargo && defaults->ui.fleet_bar_protected_yellow == 0.9f
            && defaults->ui.fleet_bar_protected_red == 1.0f,
        "the protected cargo marker is on, amber from 90 % and red from 100 % by default");
  const auto limits = Config::Parse(toml::parse("[ngo]\nfleet_bar_protected_yellow = 1.2\nfleet_bar_protected_red = 0.8"
                                                "\nfleet_bar_protected_cargo = false"),
                                    effective, false);
  Check(!limits->ui.fleet_bar_protected_cargo && limits->ui.fleet_bar_protected_yellow == 1.2f
            && limits->ui.fleet_bar_protected_red == 1.2f,
        "the marker can be switched off, and red below amber is raised to amber");
  Check(Config::Parse(toml::parse("[ngo]\nfleet_bar_protected_yellow = 0.2"), effective, false)
                ->ui.fleet_bar_protected_yellow
            == 0.9f,
        "a limit outside 50 to 200 % keeps the default");
  const auto jobs = Config::Parse(toml::parse("[ui]\nfleet_notifications = \"research, Ship_Built\""), effective, false)
                        ->ui.fleet_notifications;
  Check(jobs.research && jobs.ship_built && !jobs.building && jobs.Any() && !jobs.AnyShip(),
        "finished jobs are chosen by name, and do not wake the fleet bar's ship watch");
  using job_notifications::Done;
  Check(job_notifications::Wanted(jobs, Done::kResearch) && !job_notifications::Wanted(jobs, Done::kBuilding)
            && std::string_view(job_notifications::Title(Done::kBuilding)) == "Bau fertig"
            && std::string_view(job_notifications::Title(Done::kShipBuilt)) == "Schiffsbau fertig"
            && std::string_view(job_notifications::Body(Done::kResearch)) == "Eine Forschung ist abgeschlossen."
            && std::string_view(job_notifications::Title(Done::kShipTierUp)) == "Schiffsaufstieg fertig"
            && std::string_view(job_notifications::Title(Done::kAwayTeam)) == "Außeneinsatz fertig",
        "a finished job's notification has German text");
  const auto more = Config::Parse(toml::parse("[ngo]\nfleet_notifications = \"ship_tier_up, Away_Team\""), effective,
                                  false)
                        ->ui.fleet_notifications;
  Check(more.ship_tier_up && more.away_team && !more.ship_built && more.Any() && !more.AnyShip()
            && job_notifications::Wanted(more, Done::kShipTierUp) && job_notifications::Wanted(more, Done::kAwayTeam)
            && !job_notifications::Wanted(jobs, Done::kShipTierUp) && !job_notifications::Wanted(jobs, Done::kAwayTeam),
        "tier-ups and away teams are chosen by name, and stay off in a list without them");
  using std::chrono::seconds;
  Check(job_notifications::Covered(Done::kAwayTeam, seconds(9)) && !job_notifications::Covered(Done::kAwayTeam, seconds(10))
            && !job_notifications::Covered(Done::kResearch, seconds(1)),
        "away teams back together send one notification, other jobs one each");
}

void ChatHighlight()
{
  using namespace chat_highlight;
  const auto words = Words(" Ben, NGO ,, Armada ");
  Check(words == std::vector<std::string>{"Ben", "NGO", "Armada"}, "highlight words are trimmed, blanks left out");

  Check(!Mark("Hallo zusammen", words, "#FFD54A", false), "a message without a word stays as it is");
  Check(!Mark("Benjamin und Armadas", words, "#FFD54A", false), "only whole words count");
  Check(Mark("armada um 20 Uhr, ben?", words, "#FFD54A", false)
            == "<mark=#FFD54A33><b><color=#FFD54A>armada</color></b> um 20 Uhr, <b><color=#FFD54A>ben</color></b>?"
               "</mark>",
        "words are found in any case and marked with the message");
  Check(Mark("<color=#ff0000>NGO</color> <link=\"Ben\">x</link>", words, "#FFD54A", false)
            == "<mark=#FFD54A33><color=#ff0000><b><color=#FFD54A>NGO</color></b></color> <link=\"Ben\">x</link></mark>",
        "tags are kept and not searched");
  Check(Mark("<b>NGO</b>", words, "#FFD54A", true)
            == "<mark=#FFD54A33><noparse><b></noparse><b><color=#FFD54A><noparse>NGO</noparse></color></b>"
               "<noparse><​/b></noparse></mark>",
        "a plain-text label shows the message as typed");
  Check(!Mark("<mark=#FFD54A33>NGO</mark>", words, "#FFD54A", false), "a marked message is not marked again");
  const std::vector<std::string> umlauts{"Größe"};
  Check(Mark("Für Größe: Ben!", umlauts, "#FFD54A", false).has_value(),
        "words with umlauts are found");

  Check(ValidColor("#FFD54A") && ValidColor("#00ff7f") && !ValidColor("FFD54A") && !ValidColor("#FFD54")
            && !ValidColor("#GGGGGG"),
        "colors are #RRGGBB");
  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.chat_highlight_words.empty()
            && Config::Parse(toml::table{}, effective, false)->ui.chat_highlight_color == "#FFD54A",
        "chat highlighting is off by default, in amber");
  Check(Config::Parse(toml::parse("[ui]\nchat_highlight_color = \"red\""), effective, false)->ui.chat_highlight_color
            == "#FFD54A",
        "an invalid highlight color keeps the default");
}

void NgoSection()
{
  toml::table effective;
  const auto  ngo = Config::Parse(toml::parse("[ngo]\nfleet_bar_scale = 1.5\ngalaxy_zoom = 3.0"), effective, false);
  Check(ngo->ui.fleet_bar_scale == 1.5f && ngo->graphics.galaxy_zoom == 3.0f, "[ngo] sets the NGO settings");
  Check(effective["ngo"]["fleet_bar_scale"].value<float>() == 1.5f && !effective["ui"]["fleet_bar_scale"],
        "the vars file records them under [ngo]");
  const auto old = Config::Parse(toml::parse("[ui]\nfleet_bar_scale = 1.2\n[graphics]\ngalaxy_zoom = 2.0"), effective,
                                 false);
  Check(old->ui.fleet_bar_scale == 1.2f && old->graphics.galaxy_zoom == 2.0f, "their first sections still work");
  const auto both = Config::Parse(toml::parse("[ui]\nfleet_bar_scale = 1.2\n[ngo]\nfleet_bar_scale = 2.0"), effective,
                                  false);
  Check(both->ui.fleet_bar_scale == 2.0f, "[ngo] wins over the first section");
  Check(Config::Parse(toml::parse("[ngo]\nui_scale = 0.5"), effective, false)->graphics.ui_scale != 0.5f,
        "other settings are not read from [ngo]");
}

void Announcements()
{
  using namespace announcements;
  const auto set = Parse("!NGO Armada um 20 Uhr");
  Check(set.command == Command::kSet && set.text == "Armada um 20 Uhr", "!NGO sets an announcement");
  Check(Parse("  !ngo:  Treffpunkt Vulcan ").text == "Treffpunkt Vulcan", "case, a colon and spaces do not matter");
  Check(Parse("!NGO-ENDE").command == Command::kEnd && Parse("!ngo-ende danke").command == Command::kEnd,
        "!NGO-ENDE ends it");
  Check(Parse("!NGO").command == Command::kNone && Parse("!NGOX hallo").command == Command::kNone
            && Parse("Hallo !NGO test").command == Command::kNone && Parse("!NGO-ENDEN").command == Command::kNone,
        "anything else is no command");

  State state;
  Check(Apply(state, Parse("!NGO Erste"), "Ben", 1000) && state.current->text == "Erste", "a command sets it");
  Check(!Apply(state, Parse("!NGO Ältere"), "Motarr", 900) && state.current->text == "Erste",
        "an older announcement does not replace a newer one");
  Check(Apply(state, Parse("!NGO Zweite"), "Motarr", 1100) && state.current->sender == "Motarr",
        "a newer one replaces it");
  Check(Apply(state, Parse("!NGO-ENDE"), "Ben", 1200) && !state.current && state.ended == 1200, "the end clears it");
  Check(!Apply(state, Parse("!NGO Zweite"), "Motarr", 1100) && !state.current,
        "history read again does not bring an ended announcement back");
  Check(!Apply(state, Parse("Hallo"), "Ben", 1300), "plain chat changes nothing");

  Apply(state, Parse("!NGO Dritte\tmit Tab"), "Ben", 2000);
  const auto reloaded = announcements::Load(Save(state));
  Check(reloaded.ended == 1200 && reloaded.current && reloaded.current->posted == 2000
            && reloaded.current->sender == "Ben" && reloaded.current->text == "Dritte mit Tab",
        "the announcement survives a restart");
  Check(!announcements::Load("ended\t3000\n2000\tBen\tAlt\n").current,
        "an announcement older than the end is not loaded");
  Check(!announcements::Load("kaputt\nnoch\tkaputter\n").current, "a broken file loads as nothing");

  Check(Shown(state, 2000 + 7 * 24 * 3600, 7).has_value() && !Shown(state, 2001 + 7 * 24 * 3600, 7),
        "an announcement disappears after the configured days");
  Check(UnixSeconds(1763830000.5) == 1763830000 && UnixSeconds(1763830000500.0) == 1763830000 && UnixSeconds(0) == 0,
        "chat timestamps in seconds or milliseconds");
  Check(BannerText({1, "Ben", "<b>Hi</b>"}).find("<noparse><b>Hi<​/b></noparse>") != std::string::npos,
        "the banner shows the text as typed");
  Check(TipText({1, "Ben", "<b>Hi</b>"}, true).find("von <noparse>Ben</noparse>: <noparse><b>Hi<​/b></noparse>")
                != std::string::npos
            && TipText({1, "Ben", "Armada\num 20"}, false) == "NGO-Ankündigung von Ben: Armada um 20",
        "the loading tip shows the announcement as typed");
  Check(LeaderRank(3, 4) && LeaderRank(1, 0) && !LeaderRank(2, 4) && !LeaderRank(0, 4),
        "the rank next to the admiral's may announce");
  Check(!LeaderRank(4, 4) && !LeaderRank(0, 0), "the admiral's own rank does not, the admiral is known by id");

  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->ui.announcements && defaults->ui.announcement_max_days == 7, "announcements are on, for 7 days");
  Check(Config::Parse(toml::parse("[ui]\nannouncement_max_days = 0"), effective, false)->ui.announcement_max_days == 7,
        "an invalid number of days keeps the default");
}

// The view as plain text: a line for each height, its texts from left to right.
std::string ViewText(const battle_summary::View& view)
{
  std::map<float, std::vector<std::pair<float, std::string>>> rows;
  for (const auto& text : view.texts) {
    std::string plain;
    for (const auto& run : text.runs)
      plain += run.text;
    rows[text.y].emplace_back(text.right ? text.x + text.width : text.x, plain);
  }
  std::string all;
  for (auto& [y, cells] : rows) {
    std::sort(cells.begin(), cells.end());
    for (size_t i = 0; i < cells.size(); ++i)
      all += (i ? " | " : "") + cells[i].second;
    all += "\n";
  }
  return all;
}

// The run of the view that shows `text`, or an empty one.
battle_summary::Run RunOf(const battle_summary::View& view, std::string_view text)
{
  for (const auto& shown : view.texts)
    for (const auto& run : shown.runs)
      if (run.text == text)
        return run;
  return {};
}

void BattleSummary()
{
  using namespace battle_summary;
  // A report as the game exports it (German client), with the player and alliance renamed.
  constexpr std::string_view kReport = R"csv(Spielername	Spielerlevel	Ergebnis	Schiffsname	Schiffslevel	Schiffsstärke	Schiff-EP	Offizier Eins	Offizier Zwei	Offizier Drei	Hüllen-TP	Verbleibende Hüllen-TP	Schild-TP	Verbleibende Schild-TP	Standort	Zeitstempel
Spieler	75	SIEG	U.S.S. DAUNTLESS	75	2118563072	0	Rachel Garrett	Phellun	SNW Black Ops Chapel	1444904344	1441984018	1625185219	1611417972	Mirror Romulus	22.11.2026 10:36:20
Abbauer der Romulanischen Republik	70	NIEDERLAGE	Abbauer der Romulanischen Republik	70	85754028032	0	Commander der Romulanischen Republik	--	--	97264487838	0	64842991892	0	Mirror Romulus	22.11.2026 10:36:20

Belohnungsname	Anzahl
Riesentruhe	1

Flottentyp	Angreifen	Verteidigung	Gesundheit	Schiffsfähigkeit	MANÖVER DES CAPTAINS	Offizier-Eins-Fähigkeit	Offizier-Zwei-Fähigkeit	Offizier-Drei-Fähigkeit	Offiziersangriffsbonus	Schaden pro Runde	Panzerungsdurchbruch	Schilddurchbruch	Treffsicherheit	Kritische Trefferchance	Kritischer Schaden	Offiziersverteidigungsbonus	Panzerung	Schildablenkung	Ausweichen	Offiziersgesundheitsbonus	Schild-TP	Hüllen-TP	Impulsgeschwin­digkeit	Warpreichweite	Warpgeschwindigkeit	Frachtkapazität	Geschützte Fracht	Abbaubonus	Debuff angewendet	Buff angewendet
Spielerflotte 1	228673838	58299405	1831589888	Aktive Aufklärung---Heckausbau---Gruppierungs-Plünderung---Aktive Apex-Barriere	Befehlskette	Glorreiche Zukunft	Ruf einen Fachmann	Wir schaffen das	5	221620897	8444880	683775	669546	0,22	5,33	5	534192	499942	10625747	5	1625185219	2037994488	297	2128	2280,47	62207400	0	1	NEIN	NEIN
Feindliche Flotte 1	1988350080	2711939760	81053739008	Demontage---Zwickmühle---Fotophobie	--	--	--	--	0	980311559	336012832	336012832	336012832	0,1	1,5	0	180795984	180795984	180795984	0	64842993664	97264484352	50	2	2	0	0	1	NEIN	NEIN

Runde	Kampf-Ereignis	Typ	Angreifername	Angreiferallianz	Angreiferschiff	Angreifer - Ist Armada?	Zielname	Zielallianz	Zielschiff	Ziel - Ist Armada?	Hyperthermischer Zerfall %	Hyperthermischer Stabilisator %	Kritischer Treffer?	Hüllenschaden	Schildschaden	Abgemilderter Schaden	Abgemilderter Isolytischer Schaden	Abgemilderte Apex-Barriere	Gesamtschaden	Isolytischer Totalschaden	Abgemilderter kritischer Schaden	Polaronschaden	Gemilderter Polaronschaden	Infusionsschaden	Gemilderter Infusionsschaden	Fähigkeitstyp	Fähigkeitswert	Fähigkeitsbezeichnung	Name der Figur mit der Fähigkeit	Ziel besiegt	Ziel zerstört	Waffen laden %
1	1	Offizierfähigkeit	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	--	--	U.S.S. DAUNTLESS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	8	Eine Kampfchance	ZdK-Leonard-McCoy	--	--	--
1	2	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	--	--	U.S.S. DAUNTLESS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	30	--	Agoniestand	--	--	--
1	3	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	--	--	U.S.S. DAUNTLESS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	2000	--	Agoniestand	--	--	--
1	4	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	--	--	U.S.S. DAUNTLESS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	100	--	Gedankenmacher	--	--	--
1	5	Angreifen	Abbauer der Romulanischen Republik	--	Abbauer der Romulanischen Republik	NEIN	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	--	--	NEIN	1457796	6872465	130685112	17696926	51264396	189069723	18906972	0	0	0	0	0	--	--	--	--	--	--	--
1	6	Angreifen	Abbauer der Romulanischen Republik	--	Abbauer der Romulanischen Republik	NEIN	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	--	--	NEIN	1462530	6894782	131109488	17754394	51430872	189683696	18968370	0	0	0	0	0	--	--	--	--	--	--	--
1	7	Angreifen	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	Abbauer der Romulanischen Republik	--	Abbauer der Romulanischen Republik	NEIN	--	--	NEIN	6115108352	21063151616	1639228416	0	0	2495019520	26322468864	0	0	0	0	0	--	--	--	--	--	--	--
1	8	Angreifen	Spieler	Allianz	U.S.S. DAUNTLESS	NEIN	Abbauer der Romulanischen Republik	--	Abbauer der Romulanischen Republik	NEIN	--	--	JA	118263963648	407353655296	31702077440	0	0	48252792832	509066903552	0	0	0	0	0	--	--	--	--	--	--	--
1	9	Schild erschöpft	Abbauer der Romulanischen Republik	--	Abbauer der Romulanischen Republik	NEIN	Spieler	Allianz	Abbauer der Romulanischen Republik	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	JA	--	--
1	10	Kämpfer vernichtet	Abbauer der Romulanischen Republik	--	Abbauer der Romulanischen Republik	NEIN	Spieler	Allianz	Abbauer der Romulanischen Republik	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	JA	--
)csv";
  const auto summary = Parse(kReport);
  Check(summary && summary->sides.size() == 2, "both sides of the report");
  const auto& player = summary->sides[0];
  const auto& enemy  = summary->sides[1];
  Check(player.name == "Spieler" && player.result == "SIEG" && player.ship == "U.S.S. DAUNTLESS"
            && enemy.name == "Abbauer der Romulanischen Republik" && enemy.level == "70",
        "the player's side first, then the enemy");
  Check(player.officers == std::vector<std::string>{"Rachel Garrett", "Phellun", "SNW Black Ops Chapel"}
            && enemy.officers.size() == 1,
        "the bridge officers, without empty seats");
  Check(player.hull == 1444904344 && player.hull_left == 1441984018 && enemy.shield_left == 0,
        "hull and shield before and after");
  Check(summary->location == "Mirror Romulus" && summary->time == "22.11.2026 10:36:20", "where and when");
  Check(summary->rewards.size() == 1 && summary->rewards[0].first == "Riesentruhe" && summary->rewards[0].second == "1",
        "the rewards");
  Check(summary->rounds == 1 && summary->hits_out == 2 && summary->hits_in == 2 && summary->crits_out == 1
            && summary->crits_in == 0,
        "rounds, hits and crits from the battle log");
  Check(summary->unread.empty(), "every section of this report is read");
  Check(Describe(*summary)
            == "SIEG: U.S.S. DAUNTLESS gegen Abbauer der Romulanischen Republik (70) in Mirror Romulus, 22.11.2026 "
               "10:36:20; Runden 1; Treffer 2 raus / 2 rein; Crits 1 raus / 0 rein; Schaden raus 97 Mrd Hülle + 65 "
               "Mrd Schild; Schaden rein 2,9 Mio Hülle + 14 Mio Schild; Hülle danach 99 %; Brücke: Rachel Garrett, "
               "Phellun, SNW Black Ops Chapel; Unter Deck: ZdK-Leonard-McCoy; Tech: Agoniestand, Gedankenmacher; "
               "Beute: Riesentruhe 1",
        "the summary line");

  double hits_hull = 0, hits_shield = 0;
  for (const auto& hit : summary->hits_taken) {
    hits_hull += hit.hull;
    hits_shield += hit.shield;
  }
  Check(hits_hull == 2920326 && hits_shield == 13767247 && summary->hits_taken.back().round <= summary->rounds,
        "every hit the player's ship took");
  Check(summary->hull_in == 2920326 && summary->shield_in == 13767247 && Repaired(*summary) == 0,
        "the damage taken, hit by hit, matches what the hull and shield lost");

  // Three rounds, a repairing officer below deck, numbers in exponent notation and the anomalies' buffs.
  constexpr std::string_view kLongReport = R"csv(Spielername	Spielerlevel	Ergebnis	Schiffsname	Schiffslevel	Schiffsstärke	Schiff-EP	Offizier Eins	Offizier Zwei	Offizier Drei	Hüllen-TP	Verbleibende Hüllen-TP	Schild-TP	Verbleibende Schild-TP	Standort	Zeitstempel
Spieler	75	SIEG	PRAEFORTIS	35	1052866904064	0	Planetfall Kirk	Planetfall Scotty	Planetfall Uhura	871670906939	857523109286	1166328469779	1165548863795	Xerionis ∃	22.11.2026 17:14:43
Föderations-Polaron-Prototyp-∃	72	NIEDERLAGE	Föderations-Polaron-Prototyp-∃	72	2157803339776	0	Captain der Sternenflotte	--	--	3637222589290	0	1,50000000000001E+16	1,49968274105638E+16	Xerionis ∃	22.11.2026 17:14:43

Belohnungsname	Anzahl
Romulanisches Lob 7⇵	308
Polaronionen 7⇵	154
Riesentruhe	1

[PH] Galactic Anomalies Name	[PH] Buff Value
Verlorener Sohn	0,15
Unendlich Weiter	0,15
Kirks Kühnheit	10000
Rücksichtsloses Vorgehen	0,15

Flottentyp	Angreifen	Verteidigung	Gesundheit	Schiffsfähigkeit	MANÖVER DES CAPTAINS	Offizier-Eins-Fähigkeit	Offizier-Zwei-Fähigkeit	Offizier-Drei-Fähigkeit	Offiziersangriffsbonus	Schaden pro Runde	Panzerungsdurchbruch	Schilddurchbruch	Treffsicherheit	Kritische Trefferchance	Kritischer Schaden	Offiziersverteidigungsbonus	Panzerung	Schildablenkung	Ausweichen	Offiziersgesundheitsbonus	Schild-TP	Hüllen-TP	Impulsgeschwin­digkeit	Warpreichweite	Warpgeschwindigkeit	Frachtkapazität	Geschützte Fracht	Abbaubonus	Debuff angewendet	Buff angewendet
Spielerflotte 1	163797528080	109239350400	779830034432	Durch den Schleier---Isolytischer Schild	Defensiver Fokus	Zerstörungskraft	Infusionskondensatorverstärkung	Zahlreiche Kondensatoren	56	160859121293	461170695	455286540	1307385805	0,42	6,83	56	1924118880	18167330168	1756420327	56	789637589944	770022538806	205	3803	2712,56	1668520	0	1	NEIN	NEIN
Feindliche Flotte 1	25360216512	7777445360	2124665618432	Polaronwaffen­technologie ∃---Experimentelles Verteidigungssys.	--	--	--	--	0	21061931868	402801792	446980064	1299360640	0,1	1,5	0	173987488	1201305728	180195856	0	612108664832	3637222572032	80	2	2	0	0	1	NEIN	NEIN

Runde	Kampf-Ereignis	Typ	Angreifername	Angreiferallianz	Angreiferschiff	Angreifer - Ist Armada?	Zielname	Zielallianz	Zielschiff	Ziel - Ist Armada?	Hyperthermischer Zerfall %	Hyperthermischer Stabilisator %	Kritischer Treffer?	Hüllenschaden	Schildschaden	Abgemilderter Schaden	Abgemilderter Isolytischer Schaden	Abgemilderte Apex-Barriere	Gesamtschaden	Isolytischer Totalschaden	Abgemilderter kritischer Schaden	Polaronschaden	Gemilderter Polaronschaden	Infusionsschaden	Gemilderter Infusionsschaden	Fähigkeitstyp	Fähigkeitswert	Fähigkeitsbezeichnung	Name der Figur mit der Fähigkeit	Ziel besiegt	Ziel zerstört	Waffen laden %
1	1	Hyperthermischer Stabilisator	--	--	VERTEIDIGUNGSPLATTFORM A	NEIN	--	--	VERTEIDIGUNGSPLATTFORM A	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--
1	2	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	20000	Zerstörungskraft	Planetfall Kirk	--	--	--
1	3	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	0,1	Infusionskondensatorverstärkung	Planetfall Scotty	--	--	--
1	4	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1250	Zahlreiche Kondensatoren	Planetfall Uhura	--	--	--
1	5	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Defensiver Fokus	Planetfall Kirk	--	--	--
1	6	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Umgehauen	B'Elanna Torres	--	--	--
1	7	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Leitender Moraloffizier	Neelix	--	--	--
1	8	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	50	--	Tan Ru	--	--	--
1	9	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	5	--	Tan Ru	--	--	--
1	10	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	0,25	--	Quanten-Windschattenantrieb	--	--	--
1	11	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3552677888	0	0	0	0	0	0	0	3552677888	0	0	0	--	--	--	--	--	--	--
1	12	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	JA	5245763072	0	0	0	0	0	0	0	52457631744	0	0	0	--	--	--	--	--	--	--
1	13	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	357120606208	309978628096	1030651117568	15188952612864	0	-3,57106811339515E+16	15498931240960	0	0	0	3,57120603607532E+16	-8544922112	--	--	--	--	--	--	--
1	14	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	386973368320	335890644992	1116806184960	16458641833984	0	-3,86958251849047E+16	16794532478976	0	0	0	3,86973375093801E+16	8544922112	--	--	--	--	--	--	--
1	15	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3319058688	0	0	0	0	0	0	0	3319058688	0	0	0	--	--	--	--	--	--	--
1	16	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3315980544	0	0	0	0	0	0	0	3315980544	0	0	0	--	--	--	--	--	--	--
1	17	Waffen laden	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	100
1	18	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	27582484	130031704	1156442368	0	311131072	1625187628	0	0	0	0	0	0	--	--	--	--	--	--	--
1	19	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	27237918	128407328	1141995904	0	307244384	1604885534	0	0	0	0	0	0	--	--	--	--	--	--	--
1	20	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	27501666	129650712	1153053952	0	310219456	1620425786	0	0	0	0	0	0	--	--	--	--	--	--	--
1	21	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	357612060672	310405201920	1032069447680	15209855975424	0	-3,57469324384666E+15	15520261177344	0	0	0	3,57612076715213E+15	37841797120	--	--	--	--	--	--	--
1	22	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	371883245568	322792521728	1073256136704	15816832581632	0	-3,71871194174587E+16	16139625103360	0	0	0	3,71883265197343E+16	-238037106688	--	--	--	--	--	--	--
1	23	Waffen laden	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	100
1	24	Waffen laden	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	100
2	26	Hyperthermischer Stabilisator	--	--	VERTEIDIGUNGSPLATTFORM A	NEIN	--	--	VERTEIDIGUNGSPLATTFORM A	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--
2	27	battle_action_type_{0}	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	11636850000	--	--	--	--
2	28	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Umgehauen	B'Elanna Torres	--	--	--
2	29	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Leitender Moraloffizier	Neelix	--	--	--
2	30	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	0,35	Leben zurückerobern	STP Hugh	--	--	--
2	31	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	0,25	--	Quanten-Windschattenantrieb	--	--	--
2	32	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3291800576	0	0	0	0	0	0	0	3291800576	0	0	0	--	--	--	--	--	--	--
2	33	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3343749888	0	0	0	0	0	0	0	3343749888	0	0	0	--	--	--	--	--	--	--
2	34	Waffen laden	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	100
2	35	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3333193472	0	0	0	0	0	0	0	3333193472	0	0	0	--	--	--	--	--	--	--
2	36	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3410575360	0	0	0	0	0	0	0	3410575360	0	0	0	--	--	--	--	--	--	--
2	37	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	331161042944	287445876736	955731738624	14084847173632	0	-3,31148181689985E+16	14372293050368	0	0	0	3,31161048176394E+16	-244140624	--	--	--	--	--	--	--
2	38	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	399646556160	346890895360	1153381040128	16997653938176	0	-3,99499177642394E+15	17344544833536	0	0	0	3,99646545831526E+15	-79345704960	--	--	--	--	--	--	--
2	39	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	27908292	131567664	1170102528	0	314806208	1644384692	0	0	0	0	0	0	--	--	--	--	--	--	--
2	40	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	28316942	133494160	1187235840	0	319415808	1668462750	0	0	0	0	0	0	--	--	--	--	--	--	--
2	41	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	26823664	126454424	1124627712	0	302571584	1580477384	0	0	0	0	0	0	--	--	--	--	--	--	--
2	42	Waffen laden	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	100
2	43	Waffen laden	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	100
2	44	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	359782318080	312289001472	1038332854272	15302160023552	0	-3,59642536586709E+15	15614449025024	0	0	0	3,59782323689882E+15	-244140624	--	--	--	--	--	--	--
2	45	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	378040614912	328137048064	1091026288640	16078715486208	0	-3,77897238823322E+15	16406852534272	0	0	0	3,78040605474816E+15	-35400388608	--	--	--	--	--	--	--
3	47	Hyperthermischer Stabilisator	--	--	VERTEIDIGUNGSPLATTFORM A	NEIN	--	--	VERTEIDIGUNGSPLATTFORM A	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--
3	48	battle_action_type_{0}	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	10096780000	--	--	--	--
3	49	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Umgehauen	B'Elanna Torres	--	--	--
3	50	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Leitender Moraloffizier	Neelix	--	--	--
3	51	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	0,35	Leben zurückerobern	STP Hugh	--	--	--
3	52	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	0,25	--	Quanten-Windschattenantrieb	--	--	--
3	53	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3347119104	0	0	0	0	0	0	0	3347119104	0	0	0	--	--	--	--	--	--	--
3	54	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	3556135936	0	0	0	0	0	0	0	3556135936	0	0	0	--	--	--	--	--	--	--
3	55	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	323282862080	280607653888	932995268608	13749774712832	0	-322026591093497	14030382366720	0	0	0	323282859458560	-9765625	--	--	--	--	--	--	--
3	56	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	389578588160	338151964672	1124324999168	16569445908480	0	-388024412119040	16907597873152	0	0	0	389578598907904	40283201536	--	--	--	--	--	--	--
3	57	Kämpfer vernichtet	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	Föderations-Polaron-Prototyp-∃	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	JA	--)csv";
  const auto long_summary = Parse(kLongReport);
  Check(long_summary && long_summary->sides.size() == 2, "both sides of the long report");
  Check(long_summary->sides[1].shield == 15000000000000100 && long_summary->sides[1].shield_left == 14996827410563800,
        "a shield in exponent notation");
  Check(long_summary->rewards.size() == 3 && long_summary->rewards[2].first == "Riesentruhe"
            && long_summary->buffs.size() == 4 && long_summary->buffs[2].first == "Kirks Kühnheit",
        "the buffs are no loot");
  Check(long_summary->rounds == 3 && long_summary->hits_out == 10 && long_summary->hits_in == 16
            && long_summary->crits_out == 10 && long_summary->crits_in == 1,
        "three rounds of hits and crits");
  Check(long_summary->hull_in == 35881425494 && long_summary->shield_in == 779605992
            && Repaired(*long_summary) == 21733627841,
        "the damage taken and the hull repaired in between");
  Check(long_summary->hits_taken[0].weapon == long_summary->hits_taken[1].weapon
            && long_summary->hits_taken[2].weapon == long_summary->hits_taken[3].weapon
            && long_summary->hits_taken[1].weapon < long_summary->hits_taken[2].weapon
            && long_summary->hits_taken[3].weapon < long_summary->hits_taken[4].weapon,
        "which hits are of the same weapon");
  Check(long_summary->unread.empty(), "every section of the long report is read");
  Check(Describe(*long_summary)
            == "SIEG: PRAEFORTIS gegen Föderations-Polaron-Prototyp-∃ (72) in Xerionis ∃, 22.11.2026 17:14:43; "
               "Runden 3; Treffer 10 raus / 16 rein; Crits 10 raus / 1 rein; Schaden raus 3,6 Bio Hülle + 3,2 Bio "
               "Schild; Schaden rein 36 Mrd Hülle (22 Mrd repariert) + 780 Mio Schild; Hülle danach 98 %; Brücke: "
               "Planetfall Kirk, Planetfall Scotty, Planetfall Uhura; Unter Deck: B'Elanna Torres, Neelix, STP Hugh; "
               "Tech: Tan Ru, Quanten-Windschattenantrieb; Beute: Romulanisches Lob 7⇵ 308, Polaronionen "
               "7⇵ 154, Riesentruhe 1; Buffs: Verlorener Sohn 0,15, Unendlich Weiter 0,15, Kirks Kühnheit 10000, "
               "Rücksichtsloses Vorgehen 0,15",
        "the long summary line");

  std::string missed(kLongReport);
  missed += "\n3\t66\tAngreifen\tGegner\t--\tGegner\tNEIN\tSpieler\tAllianz\tPRAEFORTIS\tNEIN\t--\t--\tJA";
  for (int cell = 14; cell <= 25; ++cell)
    missed += "\t0";
  for (int cell = 26; cell <= 32; ++cell)
    missed += "\t--";
  const auto with_miss = Parse(missed);
  Check(with_miss && with_miss->hits_in == 16 && with_miss->crits_in == 1,
        "a shot without any damage is no hit, also when it is marked critical");

  const auto view  = Layout(*long_summary, true);
  const auto panel = ViewText(view);
  Check(panel.starts_with("SIEG   PRAEFORTIS gegen Föderations-Polaron-Prototyp-∃ (72)\n"
                          "Gegner in Runde 3 zerstört · dir blieben 98 % Hülle\n"
                          "Du nach dem Kampf (von der Hülle zu Beginn) | Gegner nach dem Kampf\n"
                          "Hülle | 98 % | Hülle | 0 %\n"
                          "Schild | 99 % | Schild | 99 %\n"
                          "3 Runden · 10 Treffer raus (10 kritisch) · 16 Treffer rein (1 kritisch) · 22 Mrd repariert "
                          "· Xerionis ∃, 22.11.2026 17:14\n"),
        "the panel starts with the result, what decided it, what is left of both sides and the battle in a line");
  Check(RunOf(view, "SIEG").color == kGreen && RunOf(view, "SIEG").headline && RunOf(view, "SIEG").game
            && RichText(view.texts.front()).starts_with("<size=130%><b><color=#5EE07A><noparse>SIEG</noparse></color>"
                                                        "</b></size>   <noparse>PRAEFORTIS</noparse> gegen "),
        "a win in green, larger; names are not read as tags");
  Check(panel.contains("\nDeine Brücke | Beute\n"
                       "Planetfall Kirk | Zerstörungskraft 20.000 | Romulanisches Lob 7⇵ | 308\n"
                       "   als Captain | Defensiver Fokus | Polaronionen 7⇵ | 154\n"
                       "Planetfall Scotty | Infusionskondensatorverstärkung 10 % | Riesentruhe | 1\n"
                       "Planetfall Uhura | Zahlreiche Kondensatoren 1.250\n"),
        "the bridge with what it did on the left, the loot on the right");
  Check(panel.ends_with("\nUnter Deck (ausgelöst)\nB'Elanna Torres | Umgehauen · 3×\n"
                        "Neelix | Leitender Moraloffizier · 3×\nSTP Hugh | Leben zurückerobern 35 % · 2×\n"
                        "Tech (ausgelöst)\nTan Ru | 2×\nQuanten-Windschattenantrieb | 3×\n"),
        "the officers below deck and the tech that fired, below the bridge");
  Check(long_summary->dealt.isolytic == 158629469683712 && long_summary->dealt.isolytic_blocked == 155456880246784
            && long_summary->dealt.mitigated == 10548575076352 && long_summary->dealt.polaron == 0
            && long_summary->taken.polaron == 82927923200 && long_summary->taken.mitigated == 6933458304
            && long_summary->taken.apex == 1865388512 && long_summary->taken.isolytic == 0
            && long_summary->dealt.infusion == 3655081263104 && long_summary->taken.infusion == 0,
        "the damage by type, dealt and taken");
  Check(panel.contains("\nDein Schaden | Schaden vom Gegner\n"
                       "Art | erzeugt | abgewehrt | kam durch | Art | erzeugt | abgewehrt | kam durch\n"
                       "Standard | 11 Bio | 100 % | 0 | Standard | 9,7 Mrd | 90 % | 945 Mio\n"
                       "Isolytisch | 159 Bio | 97 % | 3,2 Bio (Schild) | Polaron | 83 Mrd | 56 % | 36 Mrd (Hülle)\n"
                       "Infusion | 3,7 Bio | 0 % | 3,7 Bio (Hülle)\n"),
        "both damage tables: made, blocked and arrived, without the types that did nothing");
  Check(RunOf(view, "3,2 Bio (Schild)").color == kGreen && RunOf(view, "36 Mrd (Hülle)").color == kRed,
        "dealt in green, taken in red");
  const auto& in = long_summary->table_taken;
  Check(std::abs(in.standard.Through() + in.isolytic.Through() + in.polaron.Through() + in.other.Through()
                 - long_summary->hull_in - long_summary->shield_in)
            < 1000,
        "what arrived by type adds up to the damage taken");
  Check(view.height <= kPanelHeight && view.width == kViewWidth, "the panel stays below the VS.");
  Check(!ViewText(Layout(*summary, true)).contains("repariert"), "no repair without a repair");
  Check(ViewText(Layout(*summary, true)).contains("\n1 Runde · ")
            && ViewText(Layout(*summary, true)).contains("Rachel Garrett | Glorreiche Zukunft")
            && ViewText(Layout(*summary, true)).contains("   als Captain | Befehlskette"),
        "a seat's ability from the fleet section when the log does not have it");
  // A loss: the ship destroyed by its last hit, the shield untouched, and the loot section only a header.
  constexpr std::string_view kLossReport = R"csv(Spielername	Spielerlevel	Ergebnis	Schiffsname	Schiffslevel	Schiffsstärke	Schiff-EP	Offizier Eins	Offizier Zwei	Offizier Drei	Hüllen-TP	Verbleibende Hüllen-TP	Schild-TP	Verbleibende Schild-TP	Standort	Zeitstempel
Spieler	75	NIEDERLAGE	PRAEFORTIS	35	1042625200128	0	Planetfall Kirk	Planetfall Scotty	Planetfall Uhura	1335244765	0	964361509610	964361509610	Xerionis ∃	22.11.2026 17:54:38
Föderations-Polaron-Prototyp-∃	70	SIEG	Föderations-Polaron-Prototyp-∃	70	402140463104	0	Captain der Sternenflotte	--	--	481857608283	123791898300	1,5E+16	1,49995446433703E+16	Xerionis ∃	22.11.2026 17:54:38

Belohnungsname	Anzahl

Flottentyp	Angreifen	Verteidigung	Gesundheit	Schiffsfähigkeit	MANÖVER DES CAPTAINS	Offizier-Eins-Fähigkeit	Offizier-Zwei-Fähigkeit	Offizier-Drei-Fähigkeit	Offiziersangriffsbonus	Schaden pro Runde	Panzerungsdurchbruch	Schilddurchbruch	Treffsicherheit	Kritische Trefferchance	Kritischer Schaden	Offiziersverteidigungsbonus	Panzerung	Schildablenkung	Ausweichen	Offiziersgesundheitsbonus	Schild-TP	Hüllen-TP	Impulsgeschwin­digkeit	Warpreichweite	Warpgeschwindigkeit	Frachtkapazität	Geschützte Fracht	Abbaubonus	Debuff angewendet	Buff angewendet
Spielerflotte 1	163797528080	109239350400	769588330496	Durch den Schleier---Isolytischer Schild	Defensiver Fokus	Zerstörungskraft	Infusionskondensatorverstärkung	Zahlreiche Kondensatoren	56	160859121293	461170695	455286540	1307385805	0,42	6,83	56	1924118880	18167330168	1756420327	56	769154124576	770022538806	235	3803	2712,56	1668520	0	1	NEIN	NEIN
Feindliche Flotte 1	6230625376	849675650	395060166656	Polaronwaffen­technologie ∃---Experimentelles Verteidigungssys.	--	--	--	--	0	3511663264	113290080	113290080	1132900864	0,1	1,5	0	14161261	141612608	14161261	0	308262731776	481857601536	80	2	2	0	0	1	NEIN	NEIN

Runde	Kampf-Ereignis	Typ	Angreifername	Angreiferallianz	Angreiferschiff	Angreifer - Ist Armada?	Zielname	Zielallianz	Zielschiff	Ziel - Ist Armada?	Hyperthermischer Zerfall %	Hyperthermischer Stabilisator %	Kritischer Treffer?	Hüllenschaden	Schildschaden	Abgemilderter Schaden	Abgemilderter Isolytischer Schaden	Abgemilderte Apex-Barriere	Gesamtschaden	Isolytischer Totalschaden	Abgemilderter kritischer Schaden	Polaronschaden	Gemilderter Polaronschaden	Infusionsschaden	Gemilderter Infusionsschaden	Fähigkeitstyp	Fähigkeitswert	Fähigkeitsbezeichnung	Name der Figur mit der Fähigkeit	Ziel besiegt	Ziel zerstört	Waffen laden %
1	1	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	20000	Zerstörungskraft	Planetfall Kirk	--	--	--
1	2	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	0,1	Infusionskondensatorverstärkung	Planetfall Scotty	--	--	--
1	3	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1250	Zahlreiche Kondensatoren	Planetfall Uhura	--	--	--
1	4	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Defensiver Fokus	Planetfall Kirk	--	--	--
1	5	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Umgehauen	B'Elanna Torres	--	--	--
1	6	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	Officer	1	Leitender Moraloffizier	Neelix	--	--	--
1	7	Verbotene-Technologie-Fähigkeit	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	ForbiddenTechAbility	0,25	--	Quanten-Windschattenantrieb	--	--	--
1	8	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	581923520	0	0	0	0	0	0	0	581923520	0	0	0	--	--	--	--	--	--	--
1	9	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	NEIN	594580096	0	0	0	0	0	0	0	594580096	0	0	0	--	--	--	--	--	--	--
1	10	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	189777084416	241341890560	802440085504	11825752047616	0	-1,89807747551396E+16	12067093938176	0	0	0	1,89777081343672E+16	-4058837942272	--	--	--	--	--	--	--
1	11	Angreifen	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	--	--	JA	168288616448	214014738432	711579795456	10486722592768	0	-1,68238011314012E+16	10700737331200	0	0	0	1,68288619079926E+16	4180908179456	--	--	--	--	--	--	--
1	12	Angreifen	Föderations-Polaron-Prototyp-∃	--	Föderations-Polaron-Prototyp-∃	NEIN	Spieler	Allianz	PRAEFORTIS	NEIN	--	--	JA	845575872	0	0	0	0	0	0	0	8455758848	0	0	0	--	--	--	--	--	--	--
1	13	Kämpfer vernichtet	Spieler	Allianz	PRAEFORTIS	NEIN	Föderations-Polaron-Prototyp-∃	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--	--)csv";
  const auto loss = Parse(kLossReport);
  Check(loss && loss->sides[0].result == "NIEDERLAGE" && loss->sides[1].shield == 15000000000000000,
        "the loss report");
  Check(loss->rewards.empty() && loss->buffs.empty() && loss->unread.empty(), "a loss without loot");
  Check(loss->rounds == 1 && loss->hits_out == 2 && loss->hits_in == 3 && loss->crits_out == 2 && loss->crits_in == 1,
        "the loss's hits and crits");
  Check(loss->hull_in == 1335244765 && loss->shield_in == 0 && Repaired(*loss) == 0,
        "a destroyed ship took the hull it had, not the last hit's overkill");
  Check(Describe(*loss)
            == "NIEDERLAGE: PRAEFORTIS gegen Föderations-Polaron-Prototyp-∃ (70) in Xerionis ∃, 22.11.2026 17:54:38; "
               "Runden 1; Treffer 2 raus / 3 rein; Crits 2 raus / 1 rein; Schaden raus 358 Mrd Hülle + 455 Mrd Schild; "
               "Schaden rein 1,3 Mrd Hülle + 0 Schild; Hülle danach 0 %; Verluste 1 – PRAEFORTIS; Brücke: Planetfall "
               "Kirk, Planetfall Scotty, "
               "Planetfall Uhura; Unter Deck: B'Elanna Torres, Neelix; Tech: Quanten-Windschattenantrieb; Beute: "
               "keine",
        "the loss's summary line");
  const auto loss_view  = Layout(*loss, true);
  const auto loss_panel = ViewText(loss_view);
  Check(RunOf(loss_view, "NIEDERLAGE").color == kRed && loss_panel.contains("Deine Brücke | Beute\n")
            && loss_panel.contains(" | keine\n"),
        "the panel shows a loss in red, without loot");
  Check(loss_panel.contains("\nDein Schiff wurde in Runde 1 zerstört · dem Gegner blieben "), "how it was lost");
  Check(loss->lost == std::vector<std::string>{"PRAEFORTIS"} && loss_panel.contains(" · Verlust: PRAEFORTIS · "),
        "the destroyed own ship is named as lost");
  Check(summary->lost.empty() && !ViewText(Layout(*summary, true)).contains("Verlust"), "no loss named without a loss");
  // The round limit: the decay destroys the ship. It is no weapon's damage.
  std::string decayed(kLossReport);
  decayed += "\n9\t14\tHyperthermischer Zerfall\tGegner\t--\tGegner\tNEIN\tSpieler\tAllianz\tPRAEFORTIS\tNEIN\t100\t0"
             "\t--\t1335000000\t--\t0\t--\t--\t1335000000";
  for (int cell = 20; cell <= 32; ++cell)
    decayed += "\t--";
  const auto decay = Parse(decayed);
  Check(decay && decay->table_taken.decays == 1 && decay->table_taken.decay_round == 9
            && decay->table_taken.decay.hull == 1335000000
            && decay->table_taken.standard.raw == loss->table_taken.standard.raw,
        "the decay is told from the hits");
  Check(ViewText(Layout(*decay, true)).contains("\nRundenlimit: Zerfall in Runde 9 · dem Gegner blieben ")
            && ViewText(Layout(*decay, true)).contains("Zerfall Runde 9 | 1,3 Mrd | 0 % | 1,3 Mrd (Hülle)"),
        "the round limit decided the battle");
  Check(DescribeDamage(*loss)
            == "Schaden nach Art, raus / rein: Isolytisch 23 Bio / 0; Infusion 358 Mrd / 0; Polaron 0 / 9,6 Mrd; "
               "Abgemildert 1,5 Bio / 0; "
               "Isolytisch abgewehrt 22 Bio / 0; Apex abgemildert 0 / 0; Krit abgewehrt 0 / 0",
        "the damage by type for the log");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.battle_summary, "the battle summary is on by default");
  Check(!Config::Parse(toml::parse("[ngo]\nbattle_summary = false"), effective, false)->ui.battle_summary,
        "[ngo] battle_summary turns it off");
  Check(Config::Parse(toml::table{}, effective, false)->ui.refinery_all, "the refinery button is on by default");
  Check(!Config::Parse(toml::parse("[ngo]\nrefinery_all = false"), effective, false)->ui.refinery_all,
        "[ngo] refinery_all turns it off");

  Check(!Parse("") && !Parse("kaputt\n\nnoch kaputter\n"), "anything else is no report");
  Check(Short(950) == "950" && Short(12'400) == "12 Tsd" && Short(2'920'326) == "2,9 Mio"
            && Short(1'240'000'000) == "1,2 Mrd" && Short(97'264'487'838) == "97 Mrd"
            && Short(3'637'222'589'290) == "3,6 Bio",
        "short numbers");
  using detail::Number;
  Check(Number("1,49968274105638E+16") == 14996827410563800 && Number("-3,5E+3") == -3500 && Number("2,5") == 3
            && Number("1.5e2") == 150 && Number("42") == 42,
        "numbers in exponent notation");
  Check(!Number("") && !Number("--") && !Number("1,5E") && !Number("E+16") && !Number("1,2,3") && !Number("9E+30"),
        "anything else is no number");
  using detail::Real;
  Check(Real("1,50000000000001E+16") == 15000000000000100.0 && Real("1,5E+20") == 1.5e20 && Real("0,25") == 0.25
            && Real("10000000000000000000000") == 1e22 && Real("-2,5") == -2.5,
        "numbers of any size");
  Check(!Real("") && !Real("--") && !Real("1,5E") && !Real("1,2,3") && !Real("9E+300000") && !Real("9999999999E+300"),
        "anything else is no number, nor one too large to hold");
  Check(Short(9.68e15) == "9,7 Brd" && Short(1.754245e18) == "1,8 Trd" && Short(1.77011e21) == "1770 Trd",
        "the V'ger's numbers");
  Check(Grouped("8268261") == "8.268.261" && Grouped("1000") == "1.000" && Grouped("999") == "999"
            && Grouped("1") == "1" && Grouped("") == "",
        "loot counts with dots between the thousands");
  Check(Grouped("0,15") == "0,15" && Grouped("7⇵ 154") == "7⇵ 154" && Grouped("--") == "--",
        "anything but a whole number stays as it is");

  // An armada (an older export, without the polaron and infusion columns), the players renamed and the log cut to
  // a few rows: the armada has the only row on top, the players are in the log.
  constexpr std::string_view kArmadaReport = R"csv(Spielername	Spielerlevel	Ergebnis	Schiffsname	Schiffslevel	Schiffsstärke	Schiff-EP	Offizier Eins	Offizier Zwei	Offizier Drei	Hüllen-TP	Verbleibende Hüllen-TP	Schild-TP	Verbleibende Schild-TP	Standort	Zeitstempel
Ungewöhnliches klingonisches Garnison	71	NIEDERLAGE	Ungewöhnliches klingonisches Garnison	71	588740896489472	0	Klingonischer General	--	--	587083258670560	0	587083258670560	579443049494016	Gadyk	10.10.2026 12:22:58

Belohnungsname	Anzahl
Ungewöhnliche Offene-Armada-Fragmente	1833
Riesentruhe	1

Flottentyp	Angreifen	Verteidigung	Gesundheit	Schiffsfähigkeit	MANÖVER DES CAPTAINS	Offizier-Eins-Fähigkeit	Offizier-Zwei-Fähigkeit	Offizier-Drei-Fähigkeit	Offiziersangriffsbonus	Schaden pro Runde	Panzerungsdurchbruch	Schilddurchbruch	Treffsicherheit	Kritische Trefferchance	Kritischer Schaden	Offiziersverteidigungsbonus	Panzerung	Schildablenkung	Ausweichen	Offiziersgesundheitsbonus	Schild-TP	Hüllen-TP	Impulsgeschwin­digkeit	Warpreichweite	Warpgeschwindigkeit	Frachtkapazität	Geschützte Fracht	Abbaubonus	Debuff applied	Buff applied
Spielerflotte 1	137540365584	109239350400	768377946112	Durch den Schleier---Isolytischer Schild	Plexurus der Borg	Durch Raum und Zeit	Das Recht auf Protest	Lass uns rocken!	56	134749065436	431749917	425865762	1233833861	0,42	6,38	56	1924118880	18167330168	1756420327	56	750142908281	786613001313	205	3803	3794,54	1668520	0	1	NEIN	NEIN
Spielerflotte 2	62688540696	71458386560	542905958400	Durch den Schleier---Isolytischer Schild	Plexurus der Borg	Durch Raum und Zeit	Das Recht auf Protest	Lass uns rocken!	42	61240519708	1049522574	361421132	361421132	0,22	5,08	28	1379729607	1397386110	11514561714	42	511509006576	574302879753	204	3099	3557,21	1205400	0	1	NEIN	NEIN
Spielerflotte 3	46228076656	31794608000	172335341568	Eine unzivilisierte Bedrohung---Ausgefuchste Sabotage	Plexurus der Borg	Durch Raum und Zeit	Das Recht auf Protest	Lass uns rocken!	52	45587211130	441284837	148890476	148890476	0,42	4,63	52	469598905	469598905	5419723637	45,5	180903945749	163766730042	220	2945	3295,09	2741200	0	1	NEIN	NEIN
Feindliche Flotte 1	109415132160	1548223447040	587083240439808	Isolytische Explosionssprengköpfe---Kaskadenauslöschung---ship_ability_name_{0}	--	--	--	--	0	60658741366	5417377280	5417377280	5417377280	0,1	1,5	0	95275286528	95275286528	119094116352	0	587083240439808	587083240439808	90	2	2	0	0	1	NEIN	NEIN

Runde	Kampf-Ereignis	Typ	Angreifername	Angreiferallianz	Angreiferschiff	Angreifer - Ist Armada?	Zielname	Zielallianz	Zielschiff	Ziel - Ist Armada?	Hyperthermischer Zerfall %	Hyperthermischer Stabilisator %	Kritischer Treffer?	Hüllenschaden	Schildschaden	Abgemilderter Schaden	Abgemilderter Isolytischer Schaden	Abgemilderte Apex-Barriere	Gesamtschaden	Isolytischer Totalschaden	Abgemilderter kritischer Schaden	Fähigkeitstyp	Fähigkeitswert	Fähigkeitsbezeichnung	Name der Figur mit der Fähigkeit	Ziel besiegt	Ziel zerstört	Waffen laden %
1	1	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	JA	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	Officer	1,4	Lass uns rocken!	Zefram Cochrane	--	--	--
1	2	Offizierfähigkeit	Spieler	Allianz	PRAEFORTIS	JA	--	--	PRAEFORTIS	NEIN	--	--	--	--	--	--	--	--	--	--	--	Officer	2	Das Recht auf Protest	Mara Dalen	--	--	--
1	3	Offizierfähigkeit	Mitspieler B	Allianz	U.S.S. SOCRATES	JA	--	--	U.S.S. SOCRATES	NEIN	--	--	--	--	--	--	--	--	--	--	--	Officer	1,4	Lass uns rocken!	Zefram Cochrane	--	--	--
1	22	Angreifen	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	Spieler	Allianz	PRAEFORTIS	JA	--	--	NEIN	9566960640	10574009344	5051990016	331583029248	0	8474488832	348301500416	0	--	--	--	--	--	--	--
1	23	Angreifen	Spieler	Allianz	PRAEFORTIS	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	991530123264	287863570432	285661822976	16810347855872	0	434797281280	17940606091264	0	--	--	--	--	--	--	--
1	24	Angreifen	Spieler	Allianz	PRAEFORTIS	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	1072155131904	311270834176	308890042368	18177259995136	0	470152314880	19399423688704	0	--	--	--	--	--	--	--
1	25	Angreifen	Spieler	Allianz	PRAEFORTIS	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	1163592859648	337817272320	335233449984	19727491530752	0	510248812544	21053886300160	0	--	--	--	--	--	--	--
1	30	Angreifen	Mitspieler A	Allianz	USS VENGEANCE	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	38074855424	11053990912	22379493376	556922830848	0	34063154176	594368016384	0	--	--	--	--	--	--	--
1	31	Angreifen	Mitspieler A	Allianz	USS VENGEANCE	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	38603227136	11207389184	22690058240	564651360256	0	34535854080	602616180736	0	--	--	--	--	--	--	--
1	32	Angreifen	Mitspieler A	Allianz	USS VENGEANCE	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	39918075904	11589117952	23462893568	583883685888	0	35712167936	623141605376	0	--	--	--	--	--	--	--
1	43	Angreifen	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	Mitspieler A	Allianz	USS VENGEANCE	JA	--	--	NEIN	4127009024	19455899648	2931088128	320208764928	0	8235695104	338487066624	0	--	--	--	--	--	--	--
1	48	Angreifen	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	Mitspieler B	Allianz	U.S.S. SOCRATES	JA	--	--	NEIN	3240821504	15278157824	4994923008	336647258112	925948032	8576890240	352510218240	0	--	--	--	--	--	--	--
1	55	Angreifen	Mitspieler B	Allianz	U.S.S. SOCRATES	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	1253701320704	363977801728	322056028160	21559081172992	0	490191814656	23008624508928	0	--	--	--	--	--	--	--
1	56	Angreifen	Mitspieler B	Allianz	U.S.S. SOCRATES	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	1227671076864	356420616192	315369259008	21111454564352	0	480014106624	22530901409792	0	--	--	--	--	--	--	--
1	57	Angreifen	Mitspieler B	Allianz	U.S.S. SOCRATES	JA	Ungewöhnliches klingonisches Garnison	--	Ungewöhnliches klingonisches Garnison	NEIN	--	--	JA	1390365638656	403654541312	357162942464	23909208424448	0	543626985472	25516764561408	0	--	--	--	--	--	--	--)csv";
  const auto armada = Parse(kArmadaReport);
  Check(armada && armada->armada_players == 3 && armada->sides.size() == 2 && armada->sides[0].result == "SIEG"
            && armada->sides[0].ship == "3 Spieler" && armada->sides[1].result == "NIEDERLAGE",
        "an armada: the players together against it, the result turned to their side");
  Check(armada->hits_out == 9 && armada->crits_out == 9 && armada->hits_in == 3 && armada->crits_in == 0
            && armada->hull_in == 16934791168 && armada->shield_in == 45308066816,
        "every player's hits are dealt, the armada's taken");
  Check(armada->dealt.isolytic == 131270332362752 && armada->dealt.isolytic_blocked == 123000301420544
            && armada->taken.isolytic == 1039298785280 && armada->taken.apex == 925948032
            && armada->dealt.polaron == 0 && armada->dealt.infusion == 0,
        "the armada's damage by type, from the older export's columns");
  Check(Describe(*armada)
            == "SIEG: 3 Spieler gegen Ungewöhnliches klingonisches Garnison (71) in Gadyk, 10.10.2026 12:22:58; "
               "Runden 1; Treffer 9 raus / 3 rein; Crits 9 raus / 0 rein; Schaden raus 587 Bio Hülle + 7,6 Bio "
               "Schild; Schaden rein 17 Mrd Hülle + 45 Mrd Schild; Armada-Hülle danach 0 %; Beute: Ungewöhnliche "
               "Offene-Armada-Fragmente 1833, Riesentruhe 1",
        "the armada's summary line");
  const auto armada_panel = ViewText(Layout(*armada, true));
  Check(armada_panel.starts_with("SIEG   3 Spieler gegen Ungewöhnliches klingonisches Garnison (71)\n"
                                 "Armada in Runde 1 zerstört\n"
                                 "Eure Verluste | Armada nach dem Kampf\n"
                                 "keine | Hülle | 0 %\nSchild | 98 %\n"),
        "the armada's panel: the players together against the armada, and what is left of it");
  Check(armada->lost.empty() && !armada_panel.contains("Verlust:"), "an armada without losses");

  // The same armada with one player's ship destroyed, reported twice, and the armada's own end, which is no loss.
  const auto destroyed = [](std::string_view name, std::string_view ship, std::string_view in_armada) {
    std::string row = std::string("\n1\t58\tKämpfer vernichtet\t") + std::string(name) + "\tAllianz\t"
                      + std::string(ship) + "\t" + std::string(in_armada) + "\tSpieler\tAllianz\t" + std::string(ship)
                      + "\tNEIN";
    for (int cell = 0; cell < 18; ++cell)
      row += "\t--";
    return row;
  };
  const auto lost_armada = Parse(std::string(kArmadaReport) + destroyed("Mitspieler A", "USS VENGEANCE", "JA")
                                 + destroyed("Mitspieler A", "USS VENGEANCE", "JA")
                                 + destroyed("Ungewöhnliches klingonisches Garnison",
                                             "Ungewöhnliches klingonisches Garnison", "NEIN"));
  Check(lost_armada && lost_armada->lost == std::vector<std::string>{"USS VENGEANCE"}
            && lost_armada->hits_out == armada->hits_out && lost_armada->hits_in == armada->hits_in,
        "an armada's lost ships come from the battle log, each once, without the armada's own end");
  Check(Describe(*lost_armada).contains("; Armada-Hülle danach 0 %; Verluste 1 – USS VENGEANCE; Beute:")
            && RunOf(Layout(*lost_armada, true), "1 – USS VENGEANCE").color == kRed,
        "the armada's summary names the lost ship");
  Check(Lost({"KOS'KARII", "SNAKEHEAD"}) == "2 – KOS'KARII, SNAKEHEAD", "two lost ships are listed together");
  Check(armada_panel.contains("\nEuer Schaden | Schaden vom Gegner\n") && armada_panel.contains(" | 1.833\n")
            && !armada_panel.contains("Brücke") && !armada_panel.contains("Du nach dem Kampf"),
        "an armada has no crew to show");
  const auto armada_only = kArmadaReport.substr(0, kArmadaReport.find("\n\n"));
  Check(!Parse(armada_only), "a single row without a battle log is no report");
}

void NgoSettingsFile()
{
  using namespace ngo_settings;
  constexpr std::string_view kFile = "# Kopf\n"
                                     "[ngo]\n"
                                     "# Flottenleiste\n"
                                     "fleet_bar = true # an\n"
                                     "fleet_bar_scale = 1.2\n"
                                     "loader_defenses = [\n"
                                     "  { system = \"Aylus\", time = \"Fr 13:00\" }, # [graphics]\n"
                                     "]\n"
                                     "loader_tips = [\"Tipp [1]\", \"x = y\"]\n"
                                     "\n"
                                     "[sync]\n"
                                     "token = \"geheim\"\n";
  Check(SetValue(kFile, "ngo", "fleet_bar_scale", "1.3")
            == "# Kopf\n[ngo]\n# Flottenleiste\nfleet_bar = true # an\nfleet_bar_scale = 1.3\nloader_defenses = [\n"
               "  { system = \"Aylus\", time = \"Fr 13:00\" }, # [graphics]\n]\nloader_tips = [\"Tipp [1]\", "
               "\"x = y\"]\n\n[sync]\ntoken = \"geheim\"\n",
        "a setting's line is replaced, everything else stays");
  Check(SetValue(kFile, "ngo", "fleet_bar", "false").contains("\nfleet_bar = false  # an\nfleet_bar_scale = 1.2\n"),
        "a comment after the value stays, and a longer key with the same start is not the setting");

  LoaderDefense tazolka{.system = "Tazolka", .level = 30, .hour = 18, .minute = 30, .weekday = 5};
  LoaderDefense dated{.system = "Brellan \"B\"", .year = 2026, .month = 12, .day = 4, .hour = 9, .minute = 0};
  const auto    defenses = SetValue(kFile, "ngo", "loader_defenses", DefenseList({tazolka, dated}));
  Check(defenses.contains("fleet_bar_scale = 1.2\nloader_defenses = [\n  { system = \"Tazolka\", level = 30, time = "
                          "\"Fr 18:30\" },\n  { system = \"Brellan \\\"B\\\"\", time = \"2026-12-04 09:00\" },\n]\n"
                          "loader_tips = [")
            && !defenses.contains("Aylus"),
        "a list over several lines is replaced whole");
  const auto parsed = toml::parse(defenses);
  Check(parsed["ngo"]["loader_defenses"][1]["system"].value<std::string>() == "Brellan \"B\""
            && parsed["ngo"]["loader_tips"][1].value<std::string>() == "x = y"
            && parsed["sync"]["token"].value<std::string>() == "geheim",
        "the file still parses, with its other settings");
  Check(SetValue(kFile, "ngo", "loader_defenses", DefenseList({})).contains("\nloader_defenses = []\nloader_tips"),
        "no defenses left");

  Check(SetValue(kFile, "ngo", "battle_summary", "false")
            .contains("loader_tips = [\"Tipp [1]\", \"x = y\"]\nbattle_summary = false\n\n[sync]"),
        "a setting the file lacks goes after the section's last one");
  Check(SetValue("[ui]\nfleet_bar = true\n[ngo]\n", "ngo", "fleet_bar", "false")
            == "[ui]\nfleet_bar = true\n[ngo]\nfleet_bar = false\n",
        "the same key in another section is left alone");
  Check(SetValue("[ui]\nfoo = 1\n", "ngo", "fleet_bar", "false") == "[ui]\nfoo = 1\n\n[ngo]\nfleet_bar = false\n"
            && SetValue("", "ngo", "fleet_bar", "false") == "[ngo]\nfleet_bar = false\n",
        "a missing section is added at the end");
  Check(SetValue("[ngo]\r\nfleet_bar = true\r\nx = 1", "ngo", "fleet_bar", "false")
            == "[ngo]\r\nfleet_bar = false\r\nx = 1\r\n",
        "Windows line breaks stay");
  Check(SetValue("[ngo]\ntip = \"\"\"\n[sync]\nfleet_bar = 1\n\"\"\"\n[sync]\n", "ngo", "fleet_bar", "false")
            == "[ngo]\ntip = \"\"\"\n[sync]\nfleet_bar = 1\n\"\"\"\nfleet_bar = false\n[sync]\n",
        "a multi-line string is no header and no setting");

  Check(std::abs(Step(1.2, 0.1, 0.5, 2.5, 1) - 1.3) < 1e-9 && Step(2.5, 0.1, 0.5, 2.5, 1) == 2.5
            && Step(0.25, 0.5, 0.25, 10, -1) == 0.25 && Step(7, 1, 1, 365, -1) == 6,
        "numbers step on their grid within their limits");
  Check(TomlNumber(1.3, 1) == "1.3" && TomlNumber(5, 1) == "5.0" && TomlNumber(0.25, 2) == "0.25"
            && TomlNumber(7, 0) == "7" && ShownNumber(1.3, 1) == "1,3" && ShownNumber(5, 1) == "5,0",
        "numbers for the file and for the panel");

  LoaderDefense aylus{.system = "Aylus", .hour = 13, .minute = 0, .weekday = 5};
  Check(DefenseTime(aylus) == "Fr 13:00" && DefenseDay(aylus) == "Fr" && DefenseDay(dated) == "04.12.",
        "a weekly defense and one on a date");
  ShiftDay(aylus, 1);
  ShiftDay(aylus, 1);
  Check(aylus.weekday == 0, "Saturday is followed by Sunday");
  ShiftDay(aylus, -1);
  ShiftTime(aylus, 30);
  Check(DefenseTime(aylus) == "Sa 13:30", "the time steps by half an hour");
  aylus.hour   = 23;
  aylus.minute = 50;
  ShiftTime(aylus, 30);
  Check(DefenseTime(aylus) == "Sa 00:00", "past midnight it stays on its day");
  aylus.minute = 10;
  aylus.hour   = 13;
  ShiftTime(aylus, -30);
  Check(DefenseTime(aylus) == "Sa 13:00", "an odd time steps onto the grid");
  ShiftDay(dated, 1);
  Check(DefenseDay(dated) == "04.12.", "a defense on a date keeps its date");

  Check(NotificationList({.repaired = true, .mining_done = true, .destroyed = true}) == "repair, mining_done, destroyed"
            && NotificationList({.arrived = true, .research = true, .ship_built = true})
                   == "arrived, research, ship_built"
            && NotificationList({.ship_built = true, .ship_tier_up = true, .away_team = true})
                   == "ship_built, ship_tier_up, away_team"
            && NotificationList({}).empty(),
        "the notifications in the file's order");
  Check(ReminderText({30, 10}) == "30 und 10 Min vorher" && ReminderText({60, 30, 10}) == "60, 30 und 10 Min vorher"
            && ReminderText({15}) == "15 Min vorher" && ReminderText({}) == "keine",
        "the reminders as the panel lists them");
  Check(DaysLeft(0, 3600, 7) == 7 && DaysLeft(0, 6 * 24 * 3600 + 1, 7) == 1 && DaysLeft(0, 7 * 24 * 3600, 7) == 0,
        "the days an announcement is still shown");
}

// The panel's sync tab: where the next.spocks.club token goes, and what passes for a token. The tokens are made up.
void SyncTokenSettings()
{
  using namespace ngo_settings;
  const auto target = [](std::string_view text) { return FindSpocksTarget(toml::parse(text)); };

  auto none = target("[ngo]\nfleet_bar = true\n");
  Check(none.name == "nextspocksclub" && !none.has_url && !none.has_token, "without targets the built-in name");
  auto empty = target("[sync.targets.nextspocksclub]\ntoken = \"\"\nurl = \"https://next.spocks.club/sync/ingress/\"\n");
  Check(empty.name == "nextspocksclub" && empty.has_url && !empty.has_token, "the example's empty target");
  auto own = target("[sync.targets.nextspocksclub]\ntoken = \"\"\nurl = \"https://next.spocks.club/sync/ingress/\"\n"
                    "[sync.targets.spocksclub-next]\ntoken = \"made-up-token-1234\"\n"
                    "url = \"https://next.spocks.club/sync/ingress/\"\n");
  Check(own.name == "spocksclub-next" && own.has_url && own.has_token,
        "a player's own target with a token comes first, so nothing syncs twice");
  auto other = target("[sync.targets.spocksclub]\ntoken = \"made-up-token-1234\"\nurl = \"https://spocks.club/sync/ingress/\"\n");
  Check(other.name == "nextspocksclub" && !other.has_url, "a target for another server is left alone");
  auto quoted = target("[sync.targets.\"next club\"]\ntoken = \"\"\nurl = \"https://next.spocks.club/sync/ingress/\"\n");
  Check(quoted.name == "nextspocksclub", "a quoted table name is not written into");

  // Written as the panel does: the token, and the url when the target is new.
  std::string file = "[ngo]\nfleet_bar = true\n";
  file = SetValue(file, "sync.targets.nextspocksclub", "token", Quoted("made-up-token-1234"));
  file = SetValue(file, "sync.targets.nextspocksclub", "url", Quoted(SpocksTarget::kSpocksUrl));
  const auto parsed = toml::parse(file);
  Check(parsed["sync"]["targets"]["nextspocksclub"]["token"].value<std::string>() == "made-up-token-1234"
            && parsed["sync"]["targets"]["nextspocksclub"]["url"].value<std::string>() == SpocksTarget::kSpocksUrl
            && parsed["ngo"]["fleet_bar"].value<bool>() == true,
        "a new target gets its token and url, the rest stays");

  Check(PlausibleToken("made-up-token-1234") && !PlausibleToken("short") && !PlausibleToken("two words here")
            && !PlausibleToken("quote\"inside-token") && !PlausibleToken(std::string(300, 'a')),
        "only pasted text that can be a token is saved");

  // Why a token could not be placed, for the log and the panel; never with the token.
  const std::string section = "sync.targets.nextspocksclub";
  const auto        place   = [&](std::string_view before) {
    return SetValue(before, section, "token", Quoted("made-up-token-1234"));
  };
  const auto clean = [](const TokenProblem& problem) {
    return problem.log.find("made-up") == std::string::npos && problem.status.find("made-up") == std::string::npos;
  };
  const std::string broken     = "[ngo]\nfleet_bar = tru\n";
  const auto        broken_why = DiagnoseToken(broken, place(broken), section);
  Check(broken_why.log.starts_with("the settings file does not parse at line 2,")
            && broken_why.status.starts_with("Einstellungsdatei hat einen Fehler in Zeile 2 ") && clean(broken_why),
        "a file that does not parse before the edit names its line");
  const std::string inline_targets = "[sync]\ntargets = { other = { url = \"https://example.com/\" } }\n";
  const auto        inline_why     = DiagnoseToken(inline_targets, place(inline_targets), section);
  Check(inline_why.log.starts_with("the edit would break the file at line ")
            && inline_why.status.starts_with("[sync] ist anders aufgebaut") && clean(inline_why),
        "inline targets the panel cannot add a section to are named");
  const auto elsewhere = DiagnoseToken("[ngo]\n", "[ngo]\n", section);
  Check(elsewhere.log == "the token did not land in [sync.targets.nextspocksclub]" && clean(elsewhere),
        "a token that ends up elsewhere is named");

  Check(SyncLayout(inline_targets) == "[sync] 1, [sync.targets] 0, target sections: none; targets as keys: yes",
        "the layout shows inline targets");
  const auto layout = SyncLayout("[sync.targets.nextspocksclub]\ntoken = \"made-up-token-1234\"\n"
                                 "[sync.targets.spocksclub-next] # own\ntoken = \"\"\n[ngo]\nfleet_bar = true\n");
  Check(layout == "[sync] 0, [sync.targets] 0, target sections: nextspocksclub, spocksclub-next; targets as keys: no",
        "the layout names the target sections");
  Check(layout.find("made-up") == std::string::npos, "the layout holds no token");
}

// The settings file a new NGO player starts from: read without warnings, with the alliance's defaults.
void NgoSettingsTemplate()
{
  std::vector<std::string> rejected;
  auto                     logger = std::make_shared<spdlog::logger>(
      "ngo-template", std::make_shared<spdlog::sinks::callback_sink_mt>([&](const spdlog::details::log_msg& message) {
        if (message.level >= spdlog::level::warn)
          rejected.emplace_back(message.payload.data(), message.payload.size());
      }));
  const auto previous = spdlog::default_logger();
  spdlog::set_default_logger(logger);
  const auto  file = toml::parse_file(STFC_NGO_SETTINGS);
  toml::table effective;
  const auto  config = Config::Parse(file, effective, false);
  spdlog::set_default_logger(previous);

  for (const auto& message : rejected)
    std::cerr << "rejected: " << message << '\n';
  Check(rejected.empty(), "the NGO settings parse without warnings");
  Check(config->graphics.loader_defenses.empty() && config->ui.defenses_from_game
            && config->graphics.loader_tips_replace && !config->graphics.loader_tips.empty() && config->ui.fleet_bar && config->ui.announcements,
        "the NGO settings read the defenses from the game and carry the tips and defaults");
  Check(file["shortcuts"]["toggle_settings"].value<std::string>() == "ALT-E"
            && file["shortcuts"]["toggle_fleet_bar"].value<std::string>() == "ALT-T"
            && file["sync"]["fleets"].value<bool>() == false && !file["ui"]["disable_first_popup"],
        "the NGO settings name the NGO shortcuts, keep fleet sync off and leave out the unread popup setting");
  const auto target = ngo_settings::FindSpocksTarget(file);
  Check(target.name == "nextspocksclub" && target.has_url && !target.has_token,
        "the NGO settings hold an empty next.spocks.club target for the panel");
}

// [ngo] update_check: only a release with commits this build lacks is offered, and only a page of the fork opens.
void UpdateCheckLogic()
{
  using namespace update_check;
  Check(ReleaseIsNewer("ahead") && !ReleaseIsNewer("identical") && !ReleaseIsNewer("behind")
            && !ReleaseIsNewer("diverged") && !ReleaseIsNewer(""),
        "only a release ahead of this build is newer");
  Check(StampedCommit("3e33bd6e") && !StampedCommit("") && !StampedCommit("3e33") && !StampedCommit("3E33BD6E")
            && !StampedCommit("3e33bd6g"),
        "only a stamped commit is compared");
  Check(PlainTag("v1.1.12.0-ngo.1") && !PlainTag("") && !PlainTag("v1/../x") && !PlainTag("v1 2"),
        "only a plain tag goes into a request");
  Check(ReleasePage("https://github.com/Ben031982/BenSTFC/releases/tag/v1.1.12.0-ngo.1")
                == "https://github.com/Ben031982/BenSTFC/releases/tag/v1.1.12.0-ngo.1"
            && ReleasePage("https://example.com/x") == kReleasesUrl
            && ReleasePage("https://github.com/Ben031982/BenSTFC/releases/tag/x\" y") == kReleasesUrl,
        "only a page of the fork's releases is opened");
  const Release release{"v1.1.12.0-ngo.1", std::string(kReleasesUrl)};
  Check(TipText(release, false) == "NGO-Mod: Neue Version v1.1.12.0-ngo.1 verfügbar. Download über ALT-E oder auf GitHub."
            && TipText(release, true).starts_with("<color=#FFC857>"),
        "the loading screen tip names the release");
}


void WindowPlacement()
{
  using namespace window_placement;
  const Placement placement{-1600, 80, -100, 1000, true};
  Check(Format(placement) == "-1600 80 -100 1000 1 0", "a placement is one line");
  Check(Parse(Format(placement)) == placement, "a placement reads back, also on a monitor left of the main one");
  Check(Parse(" 100 80 1700 1000 0\r") == Placement{100, 80, 1700, 1000, false}, "spaces and a CR are fine");
  Check(Parse("100 80 1700 1000 0") == Placement{100, 80, 1700, 1000, false, false},
        "a file from before the borderless flag reads as windowed");
  const Placement borderless{100, 80, 1700, 1000, false, true};
  Check(Format(borderless) == "100 80 1700 1000 0 1" && Parse(Format(borderless)) == borderless,
        "the borderless flag reads back");
  for (const auto* bad : {"", "100 80 1700 1000", "100 80 1700 1000 2", "100 80 1700 1000 0 7", "a b c d e",
                          "100 80 300 1000 0", "100 80 1700 200 0", "100 80 1700 1000 0 1 0", "100 80 1700 1000 0 x"})
    Check(!Parse(bad), "a malformed or tiny placement is ignored");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->graphics.remember_window, "window memory is on by default");
  Check(Config::Parse(toml::table{}, effective, false)->graphics.borderless_fullscreen, "F11 is on by default");
  Check(Config::Parse(toml::table{}, effective, false)->graphics.transition_time == 0.01f, "transition time default");
  for (const auto* text : {"[graphics]\ntransition_time = -1.0", "[graphics]\ntransition_time = nan"})
    Check(Config::Parse(toml::parse(text), effective, false)->graphics.transition_time == 0.01f,
          "a negative or invalid transition time keeps the default");
  Check(Config::Parse(toml::parse("[graphics]\ntransition_time = 0"), effective, false)->graphics.transition_time
            == 0.0f,
        "0 keeps the game's fade");
  {
    const auto galaxy = Config::Parse(toml::table{}, effective, false);
    Check(galaxy->graphics.galaxy_zoom == 1.0f && galaxy->graphics.galaxy_zoom_speed == 1.0f,
          "the galaxy zoom is the game's by default");
    const auto wider = Config::Parse(toml::parse("[graphics]\ngalaxy_zoom = 2.5\ngalaxy_zoom_speed = 0.5"), effective,
                                     false);
    Check(wider->graphics.galaxy_zoom == 2.5f && wider->graphics.galaxy_zoom_speed == 0.5f,
          "the galaxy zoom and its speed are read");
    const auto bad = Config::Parse(toml::parse("[graphics]\ngalaxy_zoom = 0.5\ngalaxy_zoom_speed = 20.0"), effective,
                                   false);
    Check(bad->graphics.galaxy_zoom == 1.0f && bad->graphics.galaxy_zoom_speed == 1.0f,
          "a galaxy zoom below 1, or a speed outside 0.25 to 10, keeps the game's");
  }
}

void UpstreamSettings()
{
  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->graphics.haven_zoom == 4000.0f && defaults->ui.reverse_haven_history,
        "Haven defaults match upstream");
  Check(!defaults->ui.only_show_first_popup && defaults->audio.alert_victory == NotificationSound::kNone,
        "popup suppression and audio cues stay opt-in");
  for (const auto value : {"0.5", "inf", "nan"}) {
    const auto invalid_zoom =
        Config::Parse(toml::parse(std::string("[graphics]\ninterior_zoom_scale = ") + value), effective, false);
    Check(invalid_zoom->graphics.interior_zoom_scale == 2.0f,
          "invalid interior zoom scales fall back to the upstream default");
    Check(effective["graphics"]["interior_zoom_scale"].value<float>() == 2.0f,
          "effective settings report the interior zoom fallback");
  }
  const auto configured = Config::Parse(toml::parse(R"(
    [audio]
    disabled_events = " engine, aLl, music "
    alert_victory = "Victory"
    alert_defeat = "alarm"
    alert_armada_created = "ping"
    alert_armada_battle_won = "success"
    alert_armada_battle_lost = "not-a-sound"
    [graphics]
    haven_zoom = -1.0
    [ui]
    reverse_haven_history = false
    only_show_first_popup = true
    hud_q_trials = "always"
    hud_field_training = "never"
    hud_outposts = "ALWAYS"
    hud_missions = " auto "
  )"),
                                        effective, false);
  Check(configured->audio.disable_all_events
            && configured->audio.disabled_events == std::vector<std::string>{"engine", "music"},
        "All is a case-insensitive wildcard, other event names retain their spelling");
  Check(configured->audio.alert_victory == NotificationSound::kSuccess
            && configured->audio.alert_defeat == NotificationSound::kAlarm
            && configured->audio.alert_armada_created == NotificationSound::kPing
            && configured->audio.alert_armada_battle_won == NotificationSound::kSuccess
            && configured->audio.alert_armada_battle_lost == NotificationSound::kNone,
        "notification sound names, aliases and invalid fallback");
  Check(configured->ui.hud_q_trials == MissionHudVisibility::kAlways
            && configured->ui.hud_field_training == MissionHudVisibility::kNever
            && configured->ui.hud_outposts == MissionHudVisibility::kAlways
            && configured->ui.hud_missions == MissionHudVisibility::kAuto,
        "each HUD setting binds its own visibility");
  Check(Value(effective, "audio", "alert_victory") == "success"
            && Value(effective, "audio", "alert_armada_battle_lost") == "none",
        "effective sound settings use canonical names");
  Check(configured->graphics.haven_zoom == 4000.0f && !configured->ui.reverse_haven_history
            && configured->ui.only_show_first_popup,
        "Haven validation and new UI settings");
}

// Settings that were renamed still read their old names, and the new name wins when both are set.
void RenamedSettings()
{
  toml::table effective;
  const auto  old_names = Config::Parse(toml::parse(R"(
    [graphics]
    ui_scale_adjust = 0.1
    [ui]
    cargo_format = false
    hide_artifact_exchange_all = true
    [sync]
    officer = true
  )"),
                                        effective, false);
  Check(old_names->graphics.ui_scale_step == 0.1f, "ui_scale_adjust still sets the UI scale step");
  Check(!old_names->ui.format_cargo_values, "cargo_format still sets format_cargo_values");
  Check(old_names->ui.disable_exchange_all, "hide_artifact_exchange_all still sets disable_exchange_all");
  Check(effective["ui"]["disable_exchange_all"].value_or(false), "the vars file records the new name");
  Check(!effective["ui"]["hide_artifact_exchange_all"], "the vars file drops the old name");

  const auto both = Config::Parse(toml::parse(R"(
    [graphics]
    ui_scale_step = 0.2
    ui_scale_adjust = 0.1
  )"),
                                  effective, false);
  Check(both->graphics.ui_scale_step == 0.2f, "the new name wins over the old one");
}

void PanControls()
{
  {
    toml::table effective;
    const auto  parsed = Config::Parse(toml::parse(R"(
      [control]
      enable_experimental = false
      [graphics]
      system_pan_momentum = 0.25
    )"),
                                       effective, false);
    Check(!parsed->control.enable_experimental && parsed->graphics.system_pan_momentum == 0.25f,
          "legacy pan momentum remains readable without experimental mode");
    Check(effective["graphics"]["system_pan_momentum"].value<double>() == 0.25,
          "runtime vars retain the legacy pan momentum value");
  }
  for (const auto* text : {"", "[graphics]\nsystem_pan_speed=0.5", "[graphics]\ngalaxy_pan_speed=2.5",
                           "[graphics]\nsystem_pan_speed=0.5\ngalaxy_pan_speed=2.5"}) {
    toml::table effective;
    const auto  input  = toml::parse(text);
    const auto  parsed = Config::Parse(input, effective, false);
    Check(parsed->graphics.system_pan_speed == (input["graphics"]["system_pan_speed"] ? 0.5f : 1.0f),
          "System pan speed keeps its own default and saved value");
    Check(parsed->graphics.galaxy_pan_speed == (input["graphics"]["galaxy_pan_speed"] ? 2.5f : 1.0f),
          "Galaxy pan speed keeps its own default and saved value");
  }
  struct Case {
    const char* text;
    float       expected;
  };
  for (const auto& item : std::array{Case{"0", 0}, Case{"0.8", 0.8f}, Case{"0.99", 0.99f}, Case{"1", 0.99f},
                                     Case{"1.5", 0.99f}, Case{"-0.1", 0}, Case{"nan", 0.8f}, Case{"inf", 0.8f},
                                     Case{"-inf", 0.8f}, Case{"\"bad\"", 0.8f}, Case{"[]", 0.8f}}) {
    toml::table effective;
    const auto  parsed = Config::Parse(
        toml::parse(std::string("[graphics]\nsystem_pan_momentum_falloff = ") + item.text), effective, false);
    Check(parsed->graphics.system_pan_momentum_falloff == item.expected,
          "pan glide saturates finite values below one and defaults unreadable or nonfinite values");
    Check(effective["graphics"]["system_pan_momentum_falloff"].value<double>() == double(item.expected),
          "runtime vars record the bounded pan glide actually used");
  }
  for (const auto* key : {"system_pan_speed", "galaxy_pan_speed"})
    for (const auto& item : std::array{Case{"0.1", 0.1f}, Case{"0.5", 0.5f}, Case{"1", 1}, Case{"10", 10}, Case{"0", 1},
                                       Case{"0.05", 1}, Case{"1e-40", 1}, Case{"-1", 1}, Case{"10.1", 1},
                                       Case{"nan", 1}, Case{"inf", 1}, Case{"\"bad\"", 1}}) {
      toml::table effective;
      const auto  parsed =
          Config::Parse(toml::parse(std::string("[graphics]\n") + key + " = " + item.text), effective, false);
      const float value = std::string_view(key) == "system_pan_speed" ? parsed->graphics.system_pan_speed
                                                                      : parsed->graphics.galaxy_pan_speed;
      Check(value == item.expected, "pan speed accepts only finite values in [0.1, 10]");
    }
}

void ParseDoesNotActivateSettings()
{
  Load("[shortcuts]\nquit = \"F1\"");
  toml::table effective;
  const auto  candidate = Config::Parse(toml::parse("[shortcuts]\nquit = \"F2\""), effective, false);
  Check(Shortcut::Describe(Action::kQuit) == "F1", "parsing settings leaves the live bindings alone");
  Check(Value(effective, "shortcuts", "quit") == "F2", "the candidate records its own bindings");
}

void Matching()
{
  Load(""); // defaults: move_down = "S|DOWN", toggle_shortcut_hints = "HOME"

  Hold({unity::KeyCode::DownArrow});
  Check(Shortcut::IsPressed(Action::kMoveDown), "default movement key");
  for (auto modifier : {unity::KeyCode::LeftControl, unity::KeyCode::RightShift, unity::KeyCode::LeftAlt,
                        unity::KeyCode::LeftCommand}) {
    Hold({unity::KeyCode::DownArrow, modifier});
    Check(!Shortcut::IsPressed(Action::kMoveDown), "a modified chord must not trigger the plain binding");
  }
  Hold({});
  Check(!Shortcut::IsPressed(Action::kMoveDown), "released key");

  // Releasing the modifier first must not turn a held CTRL-PGUP into PGUP.
  Load(""); // ui_scaleup = "PGUP", ui_scaleshipup = "CTRL-PGUP"
  Hold({unity::KeyCode::LeftControl, unity::KeyCode::PageUp});
  Check(Shortcut::IsPressed(Action::kUiShipScaleUp), "modified chord");
  Check(!Shortcut::IsPressed(Action::kUiScaleUp), "plain chord blocked while modified");
  Hold({unity::KeyCode::PageUp});
  Check(!Shortcut::IsPressed(Action::kUiScaleUp), "plain chord waits for the key's release");
  Hold({});
  Check(!Shortcut::IsPressed(Action::kUiScaleUp), "released key");
  Hold({unity::KeyCode::PageUp});
  Check(Shortcut::IsPressed(Action::kUiScaleUp), "plain chord after a release");

  // Keyboard panning reads only the move bindings. A modified move binding pans while held, even after the screen
  // shortcuts matched it earlier in the frame.
  Load("[shortcuts]\nmove_left = \"CTRL-LEFT\"");
  Hold({unity::KeyCode::LeftControl, unity::KeyCode::LeftArrow});
  Check(Shortcut::IsDown(Action::kMoveLeft), "modified movement chord");
  Check(Shortcut::IsPressed(Action::kMoveLeft), "a modified movement chord keeps panning once matched");

  // An arrow held for another CTRL-arrow chord does not pan, even after CTRL is released; W/A/S/D still do.
  Load("[shortcuts]\nui_scaleup = \"CTRL-LEFT\""); // move_left = "A|LEFT"
  Hold({unity::KeyCode::LeftControl, unity::KeyCode::LeftArrow});
  Check(Shortcut::IsPressed(Action::kUiScaleUp) && !Shortcut::IsPressed(Action::kMoveLeft),
        "a CTRL-arrow chord does not pan");
  Hold({unity::KeyCode::LeftArrow});
  Check(!Shortcut::IsPressed(Action::kMoveLeft), "its arrow pans only after a release");
  Hold({unity::KeyCode::LeftArrow, unity::KeyCode::A});
  Check(Shortcut::IsPressed(Action::kMoveLeft), "other movement keys still pan");
  held.fill(false);
}
} // namespace

// The fake Unity input that the shortcut code reads.
namespace unity::Key
{
bool Pressed(unity::KeyCode key)
{ return held[std::to_underlying(key)]; }
bool Down(unity::KeyCode key)
{ return Pressed(key); }
bool AnyPressed()
{ return std::ranges::contains(held, true); }
bool IsModified()
{
  return std::ranges::any_of(std::array{unity::KeyCode::LeftControl, unity::KeyCode::RightControl,
                                        unity::KeyCode::LeftShift, unity::KeyCode::RightShift, unity::KeyCode::LeftAlt,
                                        unity::KeyCode::RightAlt, unity::KeyCode::LeftCommand,
                                        unity::KeyCode::RightCommand},
                             Pressed);
}
} // namespace unity::Key

void StationAttacks()
{
  Load("");
  const StationCard station{.valid         = true,
                            .foreign       = true,
                            .without_add   = true,
                            .selected      = true,
                            .owner         = "player",
                            .selected_user = "player"};
  for (auto key : {unity::KeyCode::Space, unity::KeyCode::Mouse1}) {
    Hold({key});
    const auto retry = ChooseFleetRetry(Shortcut::IsDown(Action::kActionPrimary),
                                        Shortcut::IsDown(Action::kActionQueue), 123, 0, station);
    Check(retry && retry->primary && !retry->queue && retry->station_user == "player",
          "Space and right-click can engage a selected station without a queueable ID");
    Hold({});
  }

  const auto shared = [](const StationCard& card) { return ChooseFleetRetry(true, true, 123, 42, card); };
  const auto saved  = shared(station);
  Check(saved && saved->primary && !saved->queue && saved == shared(station), "same station can retry Engage");
  Check(saved != ChooseFleetRetry(true, true, 124, 42, station), "changed battle target cancels Engage");
  Check(saved != ChooseFleetRetry(true, true, 123, 43, station), "changed map target cancels Engage");
  Check(saved != ChooseFleetRetry(true, true, 123, 42, std::nullopt), "a ship cannot inherit a station press");
  auto changed  = station;
  changed.owner = changed.selected_user = "other";
  Check(saved != shared(changed), "reusing the same card for another player cancels Engage");
  changed             = station;
  changed.without_add = false;
  const auto add      = shared(changed);
  Check(add && add->queue && !add->primary && saved != add, "Add takes priority on a fresh press and cancels a retry");
  for (auto field : {&StationCard::valid, &StationCard::foreign, &StationCard::selected}) {
    changed             = station;
    changed.*field      = false;
    const auto rejected = shared(changed);
    Check(rejected && !rejected->primary && saved != rejected, "invalid, own and stale station cards cannot engage");
  }
  changed               = station;
  changed.selected_user = "other";
  Check(!ChooseFleetRetry(true, true, 123, 0, changed), "buttons and map must identify the same player");
  changed.owner = changed.selected_user = "";
  Check(!ChooseFleetRetry(true, true, 123, 0, changed), "missing player IDs cannot confirm a station");
  const auto queue = ChooseFleetRetry(false, true, 123, 42, station);
  Check(queue && queue->queue && !queue->primary, "Queue alone or queue protection cannot attack a station");
  Check(!ChooseFleetRetry(false, true, 123, 0, station), "Queue alone still needs a queueable ID");
  Check(!ChooseFleetRetry(true, true, 123, 0, std::nullopt), "a loading ship needs its original queue target");
  const auto ship = ChooseFleetRetry(true, true, 123, 42, std::nullopt);
  Check(ship && ship->queue && ship->station_user.empty(), "an unresolved ship keeps its queue press");
  Check(!ChooseFleetRetry(true, true, -1, 0, station), "an unbound battle target cannot engage");
  const auto primary = ChooseFleetRetry(true, false, 123, 0, std::nullopt);
  Check(primary && primary->primary && !primary->queue, "Primary alone still uses the battle target");
}

void ChatStartupGate()
{
  ChatStartup::Gate gate;
  // A slow initial load never opens, whatever the elapsed wall time.
  Check(!gate.Tick(false, false, 0) && !gate.Tick(false, false, 100), "chat gate waits while not ready");
  Check(!gate.Tick(true, false, 101) && !gate.Tick(true, false, 103.99), "chat gate waits three seconds");
  // A transition or lost readiness restarts the full settling period.
  Check(!gate.Tick(false, false, 104) && !gate.Tick(true, false, 110) && !gate.Tick(true, false, 112.99),
        "lost readiness restarts the chat gate");
  Check(gate.Tick(true, false, 113), "chat gate opens after three ready seconds");
  Check(!gate.Tick(true, false, 200), "chat gate opens once; a closed chat is not reopened");
  gate = {}; // Login or reload permits one new open.
  Check(!gate.Tick(true, false, 201) && gate.Tick(true, false, 204), "a reset chat gate opens again");
  gate = {};
  Check(!gate.Tick(false, true, 205) && !gate.Tick(true, false, 300) && !gate.Tick(true, false, 303),
        "chat already open consumes the gate, even before readiness");
}

void ReloadGate()
{
  reload::Gate gate;
  Check(!gate.suspended && !gate.Tick(false, 0), "normal startup is not suspended");
  gate.Begin();
  Check(gate.suspended && !gate.Tick(false, 10), "reload stays suspended without managers");
  Check(!gate.Tick(true, 20) && !gate.Tick(true, 22.9), "readiness must settle before mod work resumes");
  Check(!gate.Tick(false, 23) && !gate.Tick(true, 24), "a transition restarts the settling period");
  Check(!gate.Tick(true, 26.9) && gate.Tick(true, 27) && !gate.suspended, "stable readiness resumes work");
  Check(!gate.Tick(true, 30), "completion is emitted only once");
  gate.Begin();
  Check(!gate.Tick(true, 40), "a later reload suspends again");
  gate.Begin();
  Check(!gate.Tick(true, 43) && !gate.Tick(true, 45.9) && gate.Tick(true, 46),
        "nested teardown notifications restart the settling period");
}
void MouseNavigationGestures()
{
  {
    using namespace MouseNavigation;
    Check(Button(1, 0) == 3 && Button(-1, 0) == 4, "macOS Back and Forward map to Mouse3 and Mouse4");
    Check(Button(0, 1) == -1 && Button(0.1, 1) == -1 && Button(0, 0) == -1,
          "vertical gestures are not mouse navigation");
    Swipe swipe;
    Check(swipe.Observe(3, Phase::kDiscrete) == 3, "discrete Back gesture");
    Check(swipe.Observe(4, Phase::kBegan) == -1 && swipe.Observe(4, Phase::kChanged) == -1,
          "phased gesture waits for completion");
    Check(swipe.Observe(-1, Phase::kEnded) == 4 && swipe.Observe(-1, Phase::kEnded) == -1,
          "completed gesture emits once even when its final delta is zero");
    swipe.Observe(3, Phase::kBegan);
    Check(swipe.Observe(-1, Phase::kCancelled) == -1 && swipe.Observe(-1, Phase::kEnded) == -1,
          "cancelled gesture does not become a command");
  }
}
// [ngo] battle_stats: the kind of a battle, its game day and week, and the daily totals in their own file.
void BattleStats()
{
  using namespace battle_stats;
  Check(KindOf(2, false, false, false, false) == Kind::kHostile, "a hostile is a hostile");
  Check(KindOf(0, false, false, false, true) == Kind::kPlayer, "a fleet battle against a player");
  Check(KindOf(8, false, false, true, false) == Kind::kArmada, "an armada");
  Check(KindOf(1, false, false, false, true) == Kind::kRaid, "a battle type Base is a raid");
  Check(KindOf(0, false, true, false, true) == Kind::kRaid, "an enemy station is a raid");
  Check(KindOf(1, true, false, false, true) == Kind::kStation, "the own station comes first");

  const int64_t dec2 = DaysFromCivil(2026, 12, 2);
  Check(DayKey(dec2) == "2026-12-02" && DayFromKey("2026-12-02") == dec2, "a day and its key");
  Check(!DayFromKey("2026-13-02") && !DayFromKey("02.12.2026"), "a broken key is no day");
  Check(GameDay(dec2 * 86400 + 4 * 3600 + 59 * 60, 5) == dec2 - 1, "04:59 still counts to the day before");
  Check(GameDay(dec2 * 86400 + 5 * 3600, 5) == dec2, "05:00 starts the day");
  Check(WeekStart(dec2) == DaysFromCivil(2026, 11, 30), "the week of Wednesday 02.12. starts on Monday 30.11.");
  Check(WeekStart(DaysFromCivil(2026, 11, 30)) == DaysFromCivil(2026, 11, 30), "a Monday starts its own week");
  Check(WeekStart(DaysFromCivil(2026, 12, 6)) == DaysFromCivil(2026, 11, 30), "Sunday is still the same week");
  Check(Number(0) == "0" && Number(999) == "999" && Number(1240) == "1.240" && Number(1234567) == "1.234.567",
        "German thousands");

  Store store;
  Check(store.Add({.id = 1, .kind = Kind::kHostile, .won = true}, dec2), "a new battle counts");
  Check(!store.Add({.id = 1, .kind = Kind::kHostile, .won = true}, dec2), "the same battle counts once");
  store.Add({.id = 2, .kind = Kind::kPlayer, .won = false, .lost = {"U.S.S. Dauntless"}}, dec2);
  store.Add({.id = 3, .kind = Kind::kRaid, .won = true}, dec2);
  store.Add({.id = 4, .kind = Kind::kHostile, .won = true}, dec2 - 1);
  store.Add({.id = 5, .kind = Kind::kArmada, .won = true, .lost = {""}}, dec2 - 20);
  const auto today = store.Sum(dec2, dec2);
  Check(today.Fights().battles == 2 && today.Fights().wins == 1 && today.Fights().losses == 1,
        "the totals on top leave the stations out");
  Check(today[Kind::kRaid].battles == 1 && today.lost.at("U.S.S. Dauntless") == 1, "raids and own losses");
  Check(store.Sum(dec2 - 1, dec2).Fights().battles == 3, "a week sums its days");
  store.Prune(dec2);
  Check(!store.Days().contains(dec2 - 20) && store.Days().contains(dec2 - 1), "old days go, recent ones stay");
  Check(store.Seen(5), "a pruned day's battles are still known");

  std::ostringstream text;
  text << store.ToToml();
  const auto read  = Store::FromToml(toml::parse(text.str()));
  const auto again = read.Sum(dec2, dec2);
  Check(read.Seen(1) && read.Seen(5) && !read.Seen(6), "the file keeps the counted battles");
  Check(again.Fights().battles == 2 && again.lost.at("U.S.S. Dauntless") == 1 && again[Kind::kRaid].wins == 1,
        "the file keeps the totals and the ship names");
  Check(Summary(today).starts_with("2 Kämpfe (1 Siege, 1 Niederlagen); Feinde 1 (0 verloren)"), "the log line");

  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->ui.battle_stats_reset_hour == 5, "the statistics' day from 05:00 by default");
  const auto set =
      Config::Parse(toml::parse("[ngo]\nbattle_stats = false\nbattle_stats_reset_hour = 7"), effective, false);
  Check(set->ui.battle_stats_reset_hour == 7, "[ngo] battle_stats_reset_hour; the old battle_stats key is ignored");
}

// [ngo] session_stats: enemy groups, the resource ledger, German resource names, event tags and the texts.
void SessionStats()
{
  using namespace session_stats;
  using battle_stats::Kind;
  Check(GroupOf(Kind::kHostile, "Hull_L70_Survey_Mirror_Universe_Romulan_Empire_Uncommon") == Group::kMirror,
        "a mirror universe hostile");
  Check(GroupOf(Kind::kHostile, "Hull_L68_Destroyer_Klg_Polaron_S1E1_G6") == Group::kPolaron, "a polaron prototype");
  Check(GroupOf(Kind::kHostile, "Hull_L60_Battleship_AGG_Boss") == Group::kFaction, "a faction hostile");
  Check(GroupOf(Kind::kHostile, "Hull_L50_Explorer_WOK_D3") == Group::kAugment, "an augment");
  Check(GroupOf(Kind::kHostile, "Hull_L30_Destroyer_Klingon_LIVE") == Group::kHostile, "any other hostile");
  Check(GroupOf(Kind::kPlayer, "Hull_L68_Destroyer_Klg_Polaron_S1E1_G6") == Group::kPlayer, "a player by kind");
  Check(GroupOf(Kind::kRaid, "") == Group::kRaid, "raids on their own");
  Check(GroupOf(Kind::kArmada, "Polaron") == Group::kOther && GroupOf(Kind::kStation, "") == Group::kOther,
        "armadas and the own station together");

  Battles battles(1000);
  Check(battles.Add(1, 1000, Group::kMirror, Kind::kHostile, true, true), "a battle at the start counts");
  Check(!battles.Add(1, 1000, Group::kMirror, Kind::kHostile, true, true), "the same battle counts once");
  Check(!battles.Add(2, 999, Group::kMirror, Kind::kHostile, true, true), "a battle before the session does not");
  battles.Add(3, 1310, Group::kPolaron, Kind::kHostile, false, false);
  battles.Add(4, 1320, Group::kRaid, Kind::kRaid, true, true);
  Check(battles.Total().battles == 3 && battles.Total().losses == 1 && battles.Rewarded() == 2, "the totals");
  Check(battles[Group::kPolaron].losses == 1 && battles[Kind::kRaid].wins == 1, "by group and by kind");
  Check(battles.Buckets().at(0) == 1 && battles.Buckets().at(1) == 2, "per 5 minutes since the start");
  Check(BucketsPerBar(12, 24) == 1 && BucketsPerBar(30, 24) == 2 && BucketsPerBar(100, 24) == 6,
        "the timeline sums buckets to fit");

  Ledger ledger;
  ledger.Update({{1, 100}, {2, 50}});
  ledger.Update({{1, 130}, {2, 40}, {3, 5}});
  ledger.Update({{1, 120}, {2, 45}, {3, 5}});
  Check(ledger.Start(1) == 100 && ledger.Now(1) == 120 && ledger.Gained(1) == 30 && ledger.Spent(1) == 10,
        "gained and spent apart");
  Check(ledger.Net(2) == -5 && ledger.Gained(2) == 5 && ledger.Spent(2) == 10, "the net change");
  Check(ledger.Start(3) == 0 && ledger.Gained(3) == 5, "a resource first seen later starts at 0");
  Check(ledger.Moved().size() == 3 && ledger.Lists() == 3, "what moved");
  Check(ledger.Update({{1, 150}, {2, 40}, {3, 9}}) == std::vector<std::pair<int64_t, int64_t>>{{1, 30}, {3, 4}},
        "a list returns what came in since the one before");
  Check(Ledger().Update({{1, 100}}).empty(), "the first list brings nothing in");

  // What came in, put to its source: chests, the war room's chest, the refinery, an event's reward, a fleet's cargo,
  // the battle just before, the rest.
  const NameOf name = [](int64_t id) -> std::string {
    switch (id) {
    case 10:
      return "Resource_Warchest_Keys";
    case 11:
      return "Resource_G7_Ore_Raw";
    case 12:
      return "Resource_G7_Ore_R1";
    case 13:
      return "Resource_Parsteel_T2_Raw";
    case 14:
      return "Resource_Parsteel_T2";
    case 1:
      return "Resource_Parsteel";
    case 15:
      return "Resource_Tritanium";
    case 16:
      return "Resource_Dilithium_T2";
    case 17:
      return "Resource_TC_Resource_Raw_R1";
    case 18:
      return "Resource_Daily_Meta1";
    default:
      return "Resource_Hazard_Particle";
    }
  };
  Check(OpensWarchest({{10, 5}}, name) && !OpensWarchest({{1, 5}}, name), "the war room's chest by its keys");
  Check(Refines({{14, 3}}, {{13, 50}}, name) && Refines({{12, 40}}, {{11, 1000}}, name)
            && !Refines({{12, 40}}, {{13, 50}}, name) && !Refines({{1, 40}}, {}, name)
            && Refines({{14, 70}, {6, 5}}, {{17, 250}}, name) && !Refines({}, {{17, 250}}, name),
        "the refinery: a raw resource out, a refined one of it in");
  Attribution attribution;
  attribution.AddBattle(100, 1000, Kind::kRaid, 7);
  attribution.AddBattle(101, 1200, Kind::kHostile, 8);
  attribution.AddBattle(102, 1230, Kind::kPlayer, 9);
  attribution.AddGains(1012, false, {}, "234", {{1, 500}});
  Check(attribution.Settle(1056, name).empty() && attribution.Pending() == 1, "a list without a sign waits 45 s");
  attribution.AddGains(1015, true, {8}, "234 237", {{2, 6}});
  attribution.AddGains(1016, false, {}, "47 234", {{1, 900}}, {{10, 5}});
  attribution.AddGains(1017, false, {}, "234", {{12, 40}, {14, 3}}, {{11, 1000}, {13, 50}});
  const auto early = attribution.Settle(1020, name);
  Check(early.size() == 3 && early[0].source == Source::kChest && early[1].source == Source::kEvent
            && early[1].rule == "Kriegsraum" && early[2].source == Source::kRefinery,
        "chests, the war room's chest and the refinery at once");
  Check(attribution.Settle(1057, name).size() == 1 && attribution.Gained()[0].at(1) == 500,
        "after the wait to the battle just before: a raid");
  attribution.AddClaim(1305, 55);
  attribution.AddGains(1302, false, {}, "234 249", {{6, 21}});
  attribution.AddGains(1303, false, {}, "234 249", {{6, 5}});
  const auto rewarded = attribution.Settle(1306, name);
  Check(rewarded.size() == 1 && rewarded[0].source == Source::kEvent && rewarded[0].event == 55,
        "an event's reward at once, to one list");
  attribution.AddGains(1235, false, {8}, "234 249 250", {{3, 70}});
  attribution.AddGains(1220, false, {}, "234", {{3, 9}});
  attribution.AddGains(1225, false, {5}, "234 249 250", {{4, 2}});
  attribution.AddGains(1300, false, {9}, "234 249 250", {{5, 1}});
  attribution.AddGains(1400, false, {}, "234", {{1, 1}});
  const auto settled = attribution.Settle(1500, name);
  Check(settled.size() == 6 && settled[0].source != Source::kEvent, "a reward goes to one list only");
  Check(settled[1].source == Source::kPve && settled[1].rule == "Flotte" && settled[1].battle == 101
            && settled[1].fleet == 8,
        "a fleet's cargo to that fleet's last battle, not to the later battle of another fleet");
  Check(settled[2].source == Source::kPve && settled[2].battle == 101 && settled[2].rule == "Zeit",
        "without cargo to the battle that started last before, not to one that starts after");
  Check(settled[3].source == Source::kPve && settled[3].rule == "Zeit" && settled[3].battle == 101,
        "the cargo of a fleet without battle to the battle just before");
  Check(settled[4].source == Source::kPvp && settled[4].rule == "Flotte", "the cargo of the player's fleet");
  Check(settled[5].source == Source::kOther && settled[5].rule == "Rest", "else Sonstiges");
  Check(attribution.Gained()[static_cast<size_t>(Source::kRaid)].at(1) == 500
            && attribution.Gained()[static_cast<size_t>(Source::kPve)].at(3) == 79
            && attribution.Gained()[static_cast<size_t>(Source::kEvent)].at(6) == 21
            && attribution.Gained()[static_cast<size_t>(Source::kEvent)].at(1) == 900
            && attribution.Settle(9999, name).empty() && attribution.Pending() == 0,
        "the amounts by source; each list once");
  // Raid loot while another fleet fights: the answer leaves the raider out, the other fleet's battle is later.
  Check(RaidCargo({{1, 5}, {14, 2}, {15, 3}, {16, 1}}, name) && !RaidCargo({{1, 5}, {2, 1}}, name)
            && !RaidCargo({}, name) && !RaidCargo({{13, 1}}, name),
        "raid cargo: only parsteel, tritanium and dilithium, Sigma ones too");
  Attribution raids;
  raids.AddBattle(200, 5000, Kind::kRaid, 21);
  raids.AddBattle(201, 5030, Kind::kHostile, 22);
  raids.AddBattle(202, 5150, Kind::kHostile, 22);
  raids.AddGains(5040, false, {22, 23}, "234 249 250", {{1, 900}, {15, 80}});
  raids.AddGains(5041, false, {22}, "234 249 250", {{14, 4}, {16, 2}});
  raids.AddGains(5042, false, {22}, "234 249 250", {{1, 5}}, {{2, 1}});
  raids.AddGains(5043, false, {22}, "234 249 250", {{1, 5}, {6, 1}});
  raids.AddGains(5044, false, {}, "234", {{1, 7}});
  raids.AddGains(5160, false, {21}, "234 249 250", {{6, 3}});
  raids.AddGains(5200, false, {}, "234", {{1, 7}});
  raids.AddGains(6900, false, {23}, "234 249 250", {{1, 8}});
  const auto raided = raids.Settle(7000, name);
  Check(raided.size() == 8 && raided[0].source == Source::kRaid && raided[0].rule == "Raid" && raided[0].battle == 200
            && raided[1].source == Source::kRaid && raided[1].rule == "Raid",
        "raid cargo to the raid, not to another fleet's later battle");
  Check(raided[2].source == Source::kPve && raided[2].rule == "Flotte" && raided[3].source == Source::kPve
            && raided[3].rule == "Flotte",
        "not when something went out or other resources came in");
  Check(raided[4].source == Source::kRaid && raided[4].rule == "Raid" && raided[4].battle == 200,
        "without cargo to a raid up to 90 s before");
  Check(raided[5].source == Source::kPve && raided[5].rule == "Zeit" && raided[5].battle == 202,
        "other loot never to a raid, not even the raider's own");
  Check(raided[6].source == Source::kPve && raided[6].rule == "Zeit", "without cargo not to a raid 200 s before");
  Check(raided[7].source == Source::kOther && raided[7].rule == "Rest", "not after 30 minutes");

  // Daily goals by their daily points; a chest of their chest row by its reward counter.
  Check(DailyPoints({{6, 85}, {18, 10}}, name) && !DailyPoints({{6, 85}}, name) && !DailyPoints({}, name),
        "a daily goal by its daily points");
  Attribution daily;
  daily.AddBattle(300, 8000, Kind::kHostile, 31);
  daily.AddClaim(8011, 3, true);
  daily.AddGains(8005, false, {}, "56 213 249 234 42", {{6, 40}, {18, 10}});
  daily.AddGains(8006, false, {31}, "56 213 249 250 234 42", {{6, 40}, {18, 10}});
  daily.AddGains(8012, false, {}, "56 213 249 234 42", {{6, 70}});
  daily.AddGains(8013, false, {}, "56 213 249 234 42", {{6, 20}});
  const auto claimed = daily.Settle(8014, name);
  Check(claimed.size() == 2 && claimed[0].source == Source::kEvent && claimed[0].rule == "Tagesziel"
            && claimed[1].source == Source::kEvent && claimed[1].rule == "Tagesziel-Kiste" && claimed[1].event == 3
            && daily.Pending() == 2,
        "daily points to the events at once, not with a fleet's cargo; a chest of the row to one list");

  // The refinery by its purchase: what comes in shortly after, without a fleet's cargo, whatever went out.
  Attribution refined;
  refined.AddBattle(400, 9000, Kind::kHostile, 41);
  refined.AddRefining(9010);
  refined.AddGains(9012, false, {}, "47 56 213 249 234 42", {{6, 400}});
  refined.AddGains(9024, false, {}, "47 56 213 249 234 42", {{2, 1200}}, {{3, 1890}});
  refined.AddGains(9013, false, {41}, "56 213 249 250 251 234 42", {{3, 9}});
  refined.AddGains(9030, false, {}, "56 213 249 234 42", {{6, 1}});
  const auto refinery = refined.Settle(9031, name);
  Check(refinery.size() == 2 && refinery[0].source == Source::kRefinery && refinery[1].source == Source::kRefinery
            && refined.Pending() == 2,
        "up to 15 s after a refinery purchase to the refinery, but not a fleet's cargo or later");

  RewardCounters counters;
  Check(!counters.See(55, 2) && !counters.See(55, 2) && counters.See(55, 3) == 1 && counters.See(55, 6) == 3
            && !counters.See(55, -1) && !counters.See(56, 0),
        "a reward counter going up by n is n rewards paid; the first look only learns it, a new day pays none");
  Check(SourceOf(Kind::kStation) == Source::kPvp && SourceOf(Kind::kArmada) == Source::kPve, "sources by kind");

  Check(LabelOf("Resource_FactionPoint_Romulan", "").reputation, "the reputation is no loot");
  Check(LabelOf("Resource_Parts_Battleship_G6_Raw", "", "*").text == "Kampfschiff-Teile *6 (roh)", "parts");
  Check(LabelOf("Resource_Parts_Survey_G6_R2", "").text == "Miner-Teile ★6 (ungewöhnlich)", "refined parts");
  Check(LabelOf("Resource_G7_Hydrocarbon_Raw", "").text == "Kohlenwasserstoff ★7 (roh)", "a material");
  Check(LabelOf("Resource_Tritanium_T2_Raw", "").text == "Sigma-Tritanium (roh)", "raw sigma tritanium");
  Check(LabelOf("Resource_Parsteel", "").text == "Parstahl"
            && LabelOf("Resource_Parsteel_T2", "").text == "Sigma-Parstahl",
        "parsteel and sigma parsteel apart");
  Check(LabelOf("Resource_Tritanium_T2Token_10k", "Resource_Tritanium_T2Token_10k").text == "Tritanium T2Token 10k",
        "a tritanium token is no tritanium");
  Check(LabelOf("Resource_ResonanceCharge", "ResonanceCharge").text == "Resonanzladung", "a named resource");
  Check(LabelOf("Resource_M59_TCBP_Points", "Territory Capture Pass Points").text == "Gebietseroberungs-Passpunkte",
        "a resource named by its English name");
  Check(LabelOf("Resource_ROM_Polaron_Loot_G6_Raw", "ROM Crystals G6").key == "polaron_loot", "polaron loot");
  Check(LabelOf("Resource_Token_CrescendoWarpUnc", "Crescendo Uncommon Warp Token").text
            == "Crescendo Uncommon Warp Token",
        "the spec's plain name when there is no German one");
  Check(LabelOf("Resource_Gacha2", "Resource_GachaPrem").text == "Gacha2", "the id when the name is only an id");

  const auto rows = LootRows({
      {LabelOf("Resource_Agg_Loot_Raw_R1", ""), 100, 0},
      {LabelOf("Resource_Agg_Loot_Raw_R2", ""), 50, 0},
      {LabelOf("Resource_Tritanium_T2_Raw", ""), 1000, 0},
      {LabelOf("Resource_FactionPoint_Klingon", ""), 5000, 10},
      {LabelOf("Resource_MU_Travel_Voucher", ""), 0, 300},
  });
  Check(rows.size() == 3 && rows[0].text == "Sigma-Tritanium (roh)" && rows[1].text == "Gruppierungsbeute (2 Sorten)"
            && rows[1].gained == 150 && rows[2].spent == 300,
        "the loot rows sum by label, leave the reputation out and put what only went out last");

  Check(Short(9999) == "9.999" && Short(23456) == "23 Tsd." && Short(1250000) == "1,25 Mio"
            && Short(13111543) == "13,1 Mio" && Short(309000000) == "309 Mio" && Short(40100000000) == "40,1 Mrd",
        "short German numbers");
  Check(Signed(13111543) == "+13,1 Mio" && Signed(-300) == "-300" && Signed(0) == "0", "signed numbers");
  Check(TimeLeft(45 * 60) == "45 min" && TimeLeft(5 * 3600 + 7 * 60) == "5 h 07"
            && TimeLeft(2 * 86400 + 5 * 3600 + 59) == "2 T 5 h" && TimeLeft(0) == "vorbei",
        "the time left");
  Check(Duration(29 * 60 + 5) == "0:29 h" && Clock(86400 * 3 + 12 * 3600 + 25 * 60) == "12:25", "duration, clock");

  Event solo{.id = 1, .scope = Scope::kSolo, .ranked = true, .rank = 5, .score = 100, .remaining = 600};
  Event ally{.id = 2, .scope = Scope::kAlliance, .ranked = false, .remaining = 60};
  Event cross{.id = 3, .scope = Scope::kAlliance, .cross = true, .ranked = true, .rank = 1, .remaining = 30};
  Event server{.id = 4, .scope = Scope::kServer, .remaining = 10};
  Check(Tag(solo) == "SOLO · EBL" && Code(ally) == "AMS" && Code(cross) == "XABL" && Code(server) == "GMS",
        "the event tags");
  Check(TitleFromAsset("m96_polaron_war_strongholds_sms_visual_asset_filename") == "Polaron War Strongholds"
            && TitleFromAsset("postbug_borg_visual_asset_filename") == "Borg"
            && TitleFromAsset("m89_borgsphere_sms_yellow_visual_asset_filename") == "Borgsphere",
        "a title from the art name");
  EventLog log;
  log.See(solo);
  auto later  = solo;
  later.rank  = 3;
  later.score = 250;
  log.See(later);
  Check(log.RankChange(later) == 2 && log.ScoreChange(later) == 150, "the change since first seen");
  const auto running = Running({server, ally, solo, Event{.id = 5, .remaining = 0}, cross});
  Check(running.size() == 4 && running[0].id == 1 && running[1].id == 3 && running[2].id == 2 && running[3].id == 4,
        "running events: solo, alliance, server, the one ending soonest first");
  const auto best = BestRank(running);
  Check(best.rank == 1 && best.count == 1, "the best place");

  // The day book: game days from 05:00, sessions by their start (Unix seconds), times in local seconds.
  const int64_t dec5 = battle_stats::DaysFromCivil(2026, 12, 5);
  Check(Weekday(dec5) == "Sa" && Weekday(dec5 + 2) == "Mo" && DayLabel(dec5) == "Sa 05.12.", "weekday and label");
  const int64_t session = 1'800'000'000;
  const int64_t noon    = dec5 * 86400 + 12 * 3600;
  Book          book;
  Check(book.AddBattle(10, noon, 5, Group::kMirror, Kind::kHostile, true, true, {}, session), "a battle in the book");
  Check(!book.AddBattle(10, noon, 5, Group::kMirror, Kind::kHostile, true, true, {}, session), "once by its id");
  book.AddBattle(11, noon + 60, 5, Group::kPlayer, Kind::kPlayer, false, false, {"U.S.S. Dauntless"}, session);
  book.AddBattle(12, dec5 * 86400 + 3 * 3600, 5, Group::kBorg, Kind::kHostile, true, false, {}, 0);
  const auto day = book.Of(dec5);
  Check(day.counts.total.battles == 2 && day.counts[Group::kMirror].battles == 1 && day.counts.rewarded == 1
            && day.Lost() == 1 && day.hours[7] == 2,
        "the day's battles by group, the ships lost and the hour since 05:00");
  Check(day.sessions.at(session).battles == 2 && day.sessions.at(session).losses == 1, "the session's battles");
  Check(book.Of(dec5 - 1).counts[Group::kBorg].battles == 1 && book.Of(dec5 - 1).hours[22] == 1
            && book.Of(dec5 - 1).sessions.empty(),
        "03:00 counts to the day before, a battle between sessions to no session");
  book.Played(session, dec5 * 86400 + 4 * 3600, dec5 * 86400 + 6 * 3600, 5);
  Check(book.Of(dec5 - 1).seconds == 3600 && book.Of(dec5).seconds == 3600
            && book.Of(dec5).sessions.at(session).start == dec5 * 86400 + 5 * 3600
            && book.Of(dec5).sessions.at(session).end == noon + 60,
        "the time played split at 05:00");
  SourceAmounts by_source;
  by_source[static_cast<size_t>(Source::kRaid)][1] = 80;
  book.Moved(session, noon, 5, {{1, 100}, {kFactions[0].reputation, 500}}, {{kFactions[1].reputation, 200}}, 3, 300,
             by_source);
  Check(book.Of(dec5).Reputation() == 300 && book.Of(dec5).chests == 3 && book.Of(dec5).reputation[7] == 300
            && book.Of(dec5).sessions.at(session).chests == 3 && book.Of(dec5).Detailed(),
        "resources, chests and reputation");
  Check(book.Of(dec5).sources[static_cast<size_t>(Source::kRaid)].at(1) == 80 && book.Of(dec5).sources[1].empty(),
        "what came in by source");
  const auto sum = book.Sum(dec5 - 1, dec5);
  Check(sum.counts.total.battles == 3 && sum.seconds == 7200 && sum.sessions.size() == 1, "days summed");
  Check(sum.counts.Ungrouped() == 0, "the book's own days know their groups");

  battle_stats::Store old;
  old.Add({.id = 20, .kind = Kind::kHostile, .won = true}, dec5 - 3);
  old.Add({.id = 21, .kind = Kind::kRaid, .won = false, .lost = {"Kirk"}}, dec5 - 3);
  old.Add({.id = 22, .kind = Kind::kHostile, .won = true}, dec5);
  std::ostringstream old_text;
  old_text << old.ToToml();
  book.Import(toml::parse(old_text.str()));
  const auto taken = book.Of(dec5 - 3);
  Check(taken.counts.total.battles == 2 && taken.counts.Ungrouped() == 2 && taken.lost.at("Kirk") == 1
            && !taken.Detailed(),
        "the battle statistics' days taken over, by kind only");
  Check(book.Of(dec5).counts.total.battles == 2 && book.Seen(22), "a day the book has stays, the ids come along");

  std::ostringstream book_text;
  book_text << book.ToToml();
  auto back = Book::FromToml(toml::parse(book_text.str()));
  Check(back.Seen(10) && back.Of(dec5).sessions.at(session).battles == 2 && back.Of(dec5).Reputation() == 300
            && back.Of(dec5).hours[7] == 2 && back.Of(dec5).lost.at("U.S.S. Dauntless") == 1
            && back.Of(dec5).counts[Group::kPlayer].losses == 1 && back.Of(dec5 - 3).counts.Ungrouped() == 2
            && back.Of(dec5 - 1).seconds == 3600
            && back.Of(dec5).sources[static_cast<size_t>(Source::kRaid)].at(1) == 80
            && back.Of(dec5 - 1).sources[0].empty(),
        "the day book's file keeps everything");
  back.Prune(dec5 + 12);
  Check(!back.Days().contains(dec5 - 3) && back.Days().contains(dec5 - 1), "the book keeps 14 days");

  // The kept event pictures: the game's file names only, until the event ends, at most 14 days.
  const std::string a_png = "83351cfb4090cbd3401da391769282d423963da4.png";
  const std::string b_png = "3f85202a116bd43601cd63888ccad344f797bbdc.png";
  Check(PictureIndex::ValidName(a_png) && !PictureIndex::ValidName("../community_patch_settings.toml")
            && !PictureIndex::ValidName("83351CFB4090CBD3401DA391769282D423963DA4.png")
            && !PictureIndex::ValidName("83351cfb4090cbd3401da391769282d423963da4.jpg"),
        "only the game's picture names");
  PictureIndex pictures;
  const int64_t now = 1'800'000'000;
  Check(pictures.Set(1, a_png, now + 3600, now) && !pictures.Set(1, a_png, now + 3600, now), "set once");
  Check(!pictures.Set(2, "evil/../x.png", now + 60, now), "a bad name is refused");
  pictures.Set(2, a_png, now + 60, now);
  pictures.Set(3, b_png, now + 100 * 86400, now);
  Check(pictures.Of(3)->until == now + PictureIndex::kMaxSeconds && pictures.Pictures().size() == 2,
        "at most 14 days, shared files counted once");
  std::ostringstream pictures_text;
  pictures_text << pictures.ToToml();
  auto read_pictures = PictureIndex::FromToml(toml::parse(pictures_text.str()));
  Check(read_pictures.Entries().size() == 3 && read_pictures.Of(1)->picture == a_png
            && read_pictures.Of(2)->until == now + 60,
        "the list's file keeps the events");
  Check(read_pictures.Expire(now + 61) && !read_pictures.Of(2) && read_pictures.Of(1)
            && !read_pictures.Expire(now + 61),
        "ended events go");
  const auto tampered = PictureIndex::FromToml(
      toml::parse("[events]\n\"5\" = { picture = \"../../x.png\", until = 1 }\nx = { picture = \"" + a_png + "\" }"));
  Check(tampered.Entries().empty(), "a changed list cannot point elsewhere");

  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.session_stats, "on by default");
  Check(!Config::Parse(toml::parse("[ngo]\nsession_stats = false"), effective, false)->ui.session_stats,
        "[ngo] session_stats");
}

void OfficerTabs()
{
  using namespace officer_tabs;
  auto state = Defaults();
  Check(state.tabs.size() == 4 && state.tabs[0].name == "PvE" && state.tabs[3].name == "Spezialcrews"
            && state.Selected() == kAll,
        "four tabs to start with, Alle selected");
  const std::vector<int64_t> slots{101, 102, 103, kNoSlot};
  Assign(state, 101, 1);
  Assign(state, 103, 1);
  Assign(state, 102, 2);
  Check(Shown(state, slots, kAll) == std::vector<size_t>{0, 1, 2, 3}
            && Shown(state, slots, 1) == std::vector<size_t>{0, 2} && Shown(state, slots, 3).empty(),
        "a tab shows its presets in the game's order, Alle every row");
  Check(Count(state, slots, kAll) == 3 && Count(state, slots, 1) == 2 && Count(state, slots, kNone) == 0,
        "the counts leave out the row to unlock more");
  Assign(state, 102, kNone);
  Check(Shown(state, slots, kNone) == std::vector<size_t>{1} && Count(state, slots, 2) == 0,
        "taken out of its tab, a preset is in Ohne Reiter");
  state.selected = 1;
  DeleteTab(state, 1);
  Check(state.tabs.size() == 3 && state.Selected() == kAll && Count(state, slots, kNone) == 3,
        "deleting a tab takes its presets out of every tab and selects Alle");
  state.selected = kNone;
  Check(state.Selected() == kAll, "Ohne Reiter, selected in an older file, opens Alle");
  const auto added = AddTab(state, "  Gebiet  ");
  MoveTab(state, added, -1);
  Check(added == 5 && state.tabs[2].name == "Gebiet" && state.tabs[3].name == "Spezialcrews",
        "a new tab gets a new id and moves left");
  MoveTab(state, state.tabs[0].id, -1);
  Check(state.tabs[0].name == "PvP", "the first tab does not move further left");
  RenameTab(state, added, "");
  Check(state.Find(added)->name == "Reiter"
            && CleanName("Dauntless Gruppier Spezial lang") == "Dauntless Gruppier Spezi"
            && CleanName("Überhitzter Strahlenverstärker").size() <= kNameLength,
        "names are trimmed, cut and never empty");
  Assign(state, 103, added);
  state.selected = added;
  std::ostringstream text;
  text << ToToml(state);
  const auto back = FromToml(toml::parse(text.str()));
  Check(back.tabs.size() == state.tabs.size() && back.tabs[2].name == "Reiter" && back.TabOf(103) == added
            && back.Selected() == added && back.next_id == state.next_id,
        "the file keeps the tabs, their order, the presets in them and the selected tab");
  const auto odd = FromToml(toml::parse("selected = 9\n[[tabs]]\nid = 2\nname = \"PvP\"\n[[tabs]]\nname = \"x\"\n"
                                        "[assigned]\n\"abc\" = 2\n\"55\" = 7\n\"56\" = 2\n"));
  Check(odd.tabs.size() == 1 && odd.assigned.size() == 1 && odd.TabOf(56) == 2 && odd.Selected() == kAll
            && odd.next_id == 3,
        "a damaged file keeps what is valid");
  auto full = Defaults();
  while (CanAdd(full))
    AddTab(full, "x");
  Check(full.tabs.size() == kMaxTabs && AddTab(full, "y") == 0 && full.tabs.size() == kMaxTabs,
        "at most 15 own tabs");
  auto sorted = Defaults();
  const std::vector<int64_t> rows{11, 12, 13, 14, 15, kNoSlot};
  Assign(sorted, 12, 1);
  Assign(sorted, 14, 1);
  Check(MoveRow(sorted, rows, kAll, 13, -1) && Shown(sorted, rows, kAll) == std::vector<size_t>{0, 2, 1, 3, 4, 5},
        "moving up in Alle swaps a preset with the one above it");
  Check(!MoveRow(sorted, rows, kAll, 11, -1) && !MoveRow(sorted, rows, kAll, 15, 1)
            && !MoveRow(sorted, rows, kAll, kNoSlot, -1),
        "the first does not move up, the last not down, the row to unlock more not at all");
  Check(MoveRow(sorted, rows, 1, 14, -1) && Shown(sorted, rows, 1) == std::vector<size_t>{3, 1}
            && Shown(sorted, rows, kAll) == std::vector<size_t>{0, 2, 3, 1, 4, 5},
        "moving in a tab swaps with the tab's neighbour; the presets in between keep their places");
  sorted.order.push_back(99);
  std::ostringstream sorted_text;
  sorted_text << ToToml(sorted);
  const auto sorted_back = FromToml(toml::parse(sorted_text.str() + "\n"));
  Check(sorted_back.order == sorted.order && Shown(sorted_back, std::vector<int64_t>{15, 14, 16, 11, 12, 13}, kAll)
                                                 == std::vector<size_t>{3, 5, 1, 4, 0, 2},
        "the file keeps the own order; presets not in it follow in the game's order");
  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.officer_tabs
            && !Config::Parse(toml::parse("[ngo]\nofficer_tabs = false"), effective, false)->ui.officer_tabs,
        "[ngo] officer_tabs, on by default");
}

// [ngo] war_mode: the war lists are cleaned, kept once each and written back as they read.
void WarModeLists()
{
  using namespace war_mode;
  Check(Clean(" [MAD] ", true) == "MAD" && Clean("a,b\"c\\d", false) == "abcd" && Clean("   ", false).empty()
            && Clean("[x]", false) == "[x]",
        "war entries drop commas, quotes and a tag's brackets");
  Check(Clean("ÄÄÄÄÄ", true) == "ÄÄÄÄ" && Clean("ABCDEFGHIJ", true) == "ABCDEFGH",
        "war entries are cut on a character boundary");
  Check(ParseList("SONS, tnit,, sons ,[MAD]", true) == std::vector<std::string>{"SONS", "tnit", "MAD"}
            && ParseList("", false).empty(),
        "a war list keeps each entry once, ignoring case");
  Check(JoinList(ParseList(" SONS ,TNIT", true)) == "SONS, TNIT", "a war list is written back comma-separated");
  Check(SameEntry("GOLD", "G\xD0\x9ELD") && SameEntry("gold", "G\xD0\x9ELD") && !SameEntry("GOLD", "GOLF")
            && SameEntry("Ännä", "Ännä") && !SameEntry("Ä", "ä"),
        "a tag with a Cyrillic letter that looks Latin is the same tag");
  std::vector<std::string> list{"SONS"};
  Check(Add(list, "sons", true) == Added::kKnown && Add(list, " ", true) == Added::kEmpty
            && Add(list, "[TNIT]", true) == Added::kAdded && list.back() == "TNIT",
        "adding to a war list refuses doubles and empty entries");
  for (int i = 0; list.size() < kMaxEntries; ++i)
    Add(list, "T" + std::to_string(i), true);
  Check(Add(list, "FULL", true) == Added::kFull && list.size() == kMaxEntries, "a war list has a limit");
  Check(Remove(list, 0) && list.front() == "TNIT" && !Remove(list, 99), "removing from a war list");
  Check(std::string_view(DiplomacyText(1)) == "Feind" && std::string_view(DiplomacyText(5)) == "Vorsicht"
            && std::string_view(DiplomacyText(42)) == "Neutral",
        "the game's diplomacy words");
  toml::table effective;
  const auto  off = Config::Parse(toml::table{}, effective, false);
  const auto  on  = Config::Parse(
      toml::parse("[ngo]\nwar_mode = true\nwar_alliances = \"SONS, TNIT\"\nwar_watch_players = \"Lumi\""), effective,
      false);
  Check(!off->ui.war_mode && off->ui.war_alliances.empty() && on->ui.war_mode && on->ui.war_alliances == "SONS, TNIT"
            && on->ui.war_watch_players == "Lumi",
        "[ngo] war_mode, off by default, and its lists");
}

// The War Edition's raid list: one scan per player, sorted and cut to its limits, kept 24 h, read back as written.
void RaidList()
{
  using namespace raid_list;
  const int64_t now = 1'000'000;
  State         state;
  for (int i = 0; i < 12; ++i) {
    Entry entry;
    entry.user     = "down" + std::to_string(i);
    entry.scanned  = now - 60;
    entry.parsteel = 1000 * (i + 1);
    Upsert(state, entry);
  }
  for (int i = 0; i < 7; ++i) {
    Entry entry;
    entry.user         = "up" + std::to_string(i);
    entry.scanned      = now - 60;
    entry.shield_from  = now - 3600;
    entry.shield_until = now + 600 * (7 - i);
    Upsert(state, entry);
  }
  const auto layout = Arrange(state, now, nullptr);
  Check(layout.down.size() == kShownDown && layout.more_down == 4 && layout.down.front()->user == "down11"
            && layout.down.back()->user == "down4",
        "the raid list shows the most loot first, at most 8 without a shield");
  Check(layout.up.size() == kShownUp && layout.more_up == 2 && layout.up.front()->user == "up6"
            && layout.next_free == now + 600 * 6 && layout.total == 19,
        "the raid list shows the soonest shield end first, at most 5, and when the next hidden one is free");
  const auto only = Arrange(state, now, [](const Entry& entry) { return entry.user.starts_with("up"); });
  Check(only.down.empty() && only.total == 7, "the raid list's filter");

  Entry named;
  named.user   = "down0";
  named.name   = "Loadstone";
  named.system = "Vulcan";
  Upsert(state, named);
  Entry rescan;
  rescan.user     = "down0";
  rescan.scanned  = now;
  rescan.parsteel = 5;
  Upsert(state, rescan);
  const auto* kept = state.Find("down0");
  Check(state.entries.size() == 19 && kept && kept->name == "Loadstone" && kept->system == "Vulcan"
            && kept->parsteel == 5,
        "a new scan replaces the old one and keeps the name and system");
  Check(Remove(state, "down1") && !state.Find("down1") && !Remove(state, "nobody"), "removing from the raid list");
  for (auto& entry : state.entries)
    if (entry.user == "down2")
      entry.scanned = now - kKeepSeconds - 1;
  Check(Expire(state, now) && state.entries.size() == 17 && !Expire(state, now), "scans go after 24 h");

  std::ostringstream text;
  text << ToToml(state);
  const auto back = FromToml(toml::parse(text.str()));
  Check(back.entries.size() == state.entries.size() && back.Find("down0")->system == "Vulcan"
            && back.Find("up3")->shield_until == state.Find("up3")->shield_until,
        "the raid list file reads back as written");

  Check(Amount(950) == "950" && Amount(12'500) == "12,5 Tsd." && Amount(3'000'000) == "3 Mio."
            && Amount(125'600'000'000) == "126 Mrd." && Amount(12'560'000'000) == "12,6 Mrd."
            && Amount(717'000'000'000'000) == "717 Bio.",
        "raid list amounts the German way");
  Check(Span(30) == "1 Min" && Span(12 * 60) == "12 Min" && Span(79 * 60) == "1 Std 19 Min"
            && Span(51 * 3600) == "2 Tg 3 Std",
        "raid list spans");
  toml::table effective;
  Check(Config::Parse(toml::table{}, effective, false)->ui.war_raid_enemies_only
            && !Config::Parse(toml::parse("[ngo]\nwar_raid_enemies_only = false"), effective, false)
                    ->ui.war_raid_enemies_only,
        "[ngo] war_raid_enemies_only, on by default");
  Check(Config::Parse(toml::table{}, effective, false)->ui.war_status_shown
            && !Config::Parse(toml::parse("[ngo]\nwar_status_shown = false"), effective, false)->ui.war_status_shown,
        "[ngo] war_status_shown, open by default");
}

void ShortcutEditing()
{
  using namespace mod_settings;
  const auto same     = [](const char* a, const char* b) { return KeyChord::Parse(a).SameAs(KeyChord::Parse(b)); };
  const auto overlaps = [](const char* a, const char* b) {
    const auto one = KeyChord::Parse(a), two = KeyChord::Parse(b);
    Check(one.Overlaps(two) == two.Overlaps(one), "overlapping goes both ways");
    return one.Overlaps(two);
  };
  Check(same("CTRL-SHIFT-F1", "SHIFT-CTRL-F1") && same("CMD-F1", "APPLE-F1") && !same("CTRL-F1", "LCTRL-F1")
            && !same("F1", "CTRL-F1") && !same("F1", "F2"),
        "the same keys are the same chord");
  Check(overlaps("F1", "F1") && overlaps("CTRL-F1", "CTRL-SHIFT-F1") && overlaps("CTRL-F1", "LCTRL-F1"),
        "a chord overlaps one that holds its modifiers");
  Check(!overlaps("F1", "CTRL-F1") && !overlaps("CTRL-F1", "ALT-F1") && !overlaps("LCTRL-F1", "RCTRL-F1")
            && !overlaps("F1", "F2"),
        "a plain key and other modifiers do not overlap");

  // Every key that can be bound has a name that reads back as that key.
  for (int code = 1; code < std::to_underlying(unity::KeyCode::Max); ++code) {
    const auto key  = static_cast<unity::KeyCode>(code);
    const auto name = KeyChord::NameOf(key);
    Check(name.empty() || KeyChord::Parse(name).key == key, "a key's name reads back as the key");
  }
  Check(KeyChord::NameOf(unity::KeyCode::A) == "A" && KeyChord::NameOf(unity::KeyCode::Alpha0) == "0"
            && KeyChord::NameOf(unity::KeyCode::F12) == "F12" && KeyChord::NameOf(unity::KeyCode::Keypad3) == "KEY3"
            && KeyChord::NameOf(unity::KeyCode::Minus) == "MINUS",
        "keys are named as in the settings file");
  Check(KeyChord::NameOf(unity::KeyCode::LeftControl).empty() && KeyChord::NameOf(unity::KeyCode::None).empty(),
        "a modifier is not a key of its own");
  Check(Shortcut::ParseChords("none").empty() && Shortcut::ParseChords(" ctrl-g |F8|BOGUS").size() == 2
            && Shortcut::ChordsText(Shortcut::ParseChords("ctrl-g|F8")) == "CTRL-G | F8",
        "chord lists read and write as in the settings file");
  for (const auto& label : ShortcutLabels())
    Check(Shortcut::SettingOf(label.action).action == label.action && !label.label.empty() && !label.help.empty(),
          "every shortcut has its setting, a name and help");

  // Conflicts.
  Load("", true, true);
  const auto conflicts = [](Action action, const char* chord) {
    return ShortcutConflicts(action, KeyChord::Parse(chord));
  };
  for (const auto& label : ShortcutLabels())
    Check(ShortcutConflictText(label.action, Shortcut::ChordsOf(label.action)).empty(),
          "the defaults do not conflict with each other");
  Check(conflicts(Action::kQuit, "G") == std::vector{Action::kShowGalaxy}, "another action's key is a conflict");
  Check(conflicts(Action::kShowGalaxy, "G").empty(), "an action does not conflict with itself");
  Check(conflicts(Action::kActionRepair, "R").empty() && conflicts(Action::kQuit, "R").size() == 2,
        "actions that share a default key are not conflicts of each other");
  Check(ShortcutConflictText(Action::kQuit, Shortcut::ParseChords("G | F10 | H"))
            == "G is also used by View galaxy.\nH is also used by View system.",
        "conflicts are named for each chord");
  Load("[shortcuts]\nshow_galaxy = 'NONE'\n");
  Check(conflicts(Action::kQuit, "G").empty(), "a shortcut without keys conflicts with none");

  // The draft.
  ShortcutDraft draft(Shortcut::ParseChords("G | F8"));
  const auto    text = [&draft] { return Shortcut::ChordsText(draft.chords()); };
  Check(!draft.Changed() && !draft.CanUndo(), "a draft starts unchanged");
  Check(!draft.Add(KeyChord::Parse("F8")) && !draft.CanUndo(), "a chord is added once");
  Check(draft.Add(KeyChord::Parse("CTRL-H")) && text() == "G | F8 | CTRL-H" && draft.Changed(),
        "a chord is added last");
  draft.Remove(0);
  draft.Remove(9);
  Check(text() == "F8 | CTRL-H", "a chord is removed");
  draft.Replace(Shortcut::ParseChords("W"));
  draft.Replace(Shortcut::ParseChords("W"));
  Check(text() == "W", "a list is replaced");
  draft.Undo();
  Check(text() == "F8 | CTRL-H", "undo takes back one change, and no-ops are not changes");
  draft.Undo();
  draft.Undo();
  Check(text() == "G | F8" && !draft.Changed() && !draft.CanUndo(), "undo goes back to the start");
  draft.Undo();
  for (const auto* chord : {"1", "2", "3", "4"})
    Check(draft.Add(KeyChord::Parse(chord)), "a draft has room for six chords");
  Check(!draft.HasRoom() && !draft.Add(KeyChord::Parse("5")), "and no more");

  // Recording.
  using unity::KeyCode;
  ChordCapture capture;
  Hold({KeyCode::G});
  Check(!capture.Frame() && !capture.active(), "nothing is recorded until it starts");
  const auto start = [&capture] {
    capture.Start();
    Hold({});
    capture.Frame();
  };
  capture.Start();
  Check(!capture.Frame() && capture.active(), "a key held from before is not recorded");
  Hold({});
  Check(!capture.Frame(), "recording waits for a key");
  Hold({KeyCode::LeftControl, KeyCode::RightShift});
  Check(!capture.Frame() && capture.active(), "modifiers alone are not a chord");
  Hold({KeyCode::LeftControl, KeyCode::RightShift, KeyCode::G});
  auto chord = capture.Frame();
  Check(chord && chord->Text() == "CTRL-SHIFT-G" && !capture.active(), "the first key ends the recording");
  start();
  Hold({KeyCode::Escape});
  Check(!capture.Frame() && !capture.active(), "Escape stops recording");
  start();
  Hold({KeyCode::Mouse0});
  Check(!capture.Frame() && capture.active(), "the left mouse button still works the panel");
  Hold({KeyCode::Mouse3});
  chord = capture.Frame();
  Check(chord && chord->Text() == "MOUSE3", "other mouse buttons are recorded");
  start();
  Hold({KeyCode::A, KeyCode::B});
  Check(!capture.Frame() && capture.active() && capture.ambiguous(), "two keys at once are not taken");
  Hold({KeyCode::B});
  Check(!capture.Frame(), "nor the one released last");
  Hold({});
  capture.Frame();
  Hold({KeyCode::LeftCommand, KeyCode::LeftWindows, KeyCode::PageUp});
  chord = capture.Frame();
  Check(chord && chord->Text() == "CMD-PGUP", "Command is not also recorded as Windows");
  Hold({});
}

// Every in-game Mod Settings row names a setting the reader knows, and a value the row writes reads back as that value.
void ModSettingsCatalog()
{
  using namespace mod_settings;
  toml::table defaults;
  Config::Parse({}, defaults, false);
  const auto accepts = [](const Number& number, std::string_view text, double value) {
    const auto parsed = ParseNumber(number, text);
    return parsed.error.empty() && parsed.value == value;
  };
  std::set<std::string> ids;
  for (const auto& row : Rows()) {
    Check(ids.insert(row.Id()).second, "Mod Settings rows are unique");
    Check(std::ranges::any_of(Pages(), [&](const Page& page) { return page.title == row.page; }),
          "every Mod Settings row is on a page");
    if (std::holds_alternative<Info>(row.control)) {
      Check(row.section.empty(), "Info rows name no setting");
      continue;
    }
    if (const auto* keys = std::get_if<Keys>(&row.control)) {
      Check(row.key == Shortcut::SettingOf(keys->action).key, "a shortcut row names its own setting");
      continue;
    }
    Check(defaults[row.section][row.key].node() != nullptr, "every Mod Settings row is a setting the reader knows");
    const auto read_back = [&](const toml::node& value) {
      toml::table file, effective;
      file.insert(row.section, toml::table{});
      file[row.section].as_table()->insert(row.key, value);
      return Config::Parse(file, effective, false);
    };
    if (const auto* toggle = std::get_if<Toggle>(&row.control)) {
      for (const bool value : {true, false})
        Check(toggle->field(*read_back(toml::value<bool>(value))) == value, "a toggle changes its own setting");
    } else if (const auto* number = std::get_if<Number>(&row.control)) {
      Check(number->slider_min < number->slider_max && number->step > 0, "a slider has a range and a step");
      for (const double value : {double(number->slider_min), double(number->slider_max)}) {
        const auto snapped = Snap(*number, value);
        const auto config  = number->whole ? read_back(toml::value<int64_t>(std::llround(snapped)))
                                           : read_back(toml::value<double>(snapped));
        Check(std::abs(number->read(*config) - snapped) < 1e-4, "a number reads back as written");
        const auto text = NumberText(*number, snapped);
        Check(accepts(*number, text, snapped), "the text box accepts the value it starts with");
      }
      for (const auto text : {"0", "0.0001", "0.1", "1", "9.5", "10", "100", "160", "1000000"}) {
        const auto parsed = ParseNumber(*number, text);
        if (!parsed.error.empty())
          continue;
        const auto config = number->whole ? read_back(toml::value<int64_t>(std::llround(parsed.value)))
                                          : read_back(toml::value<double>(parsed.value));
        Check(std::abs(number->read(*config) - parsed.value) < 1e-4, "the reader keeps every typed value");
      }
    } else if (const auto* choice = std::get_if<Choice>(&row.control)) {
      Check(choice->labels.size() == choice->values.size(), "each choice has a label");
      for (int i = 0; i < static_cast<int>(choice->values.size()); ++i)
        Check(choice->read(*read_back(toml::value<std::string>(choice->values[i]))) == i,
              "a choice reads back as written");
    } else if (const auto* text = std::get_if<Text>(&row.control)) {
      Check(text->refuse("").empty(), "a text setting can be cleared");
      if (text->image) {
        auto copied = Config::Parse({}, defaults, false);
        text->copy(*copied, *read_back(toml::value<std::string>("image.png")));
        Check(copied->graphics.loader_image == "image.png", "the loading image copies its own setting");
        Check(!text->refuse("/no/such/image.png").empty() && !text->refuse(STFC_EXAMPLE_SETTINGS).empty(),
              "the loading image must be an image file");
        continue;
      }
      const auto config = read_back(toml::value<std::string>("U.S.S. Enterprise, Botany Bay"));
      auto       copied = Config::Parse({}, defaults, false);
      text->copy(*copied, *config);
      const auto& ui = copied->ui;
      Check(ui.instant_warp_auto_jump.names.size() + ui.instant_warp_auto_warp.names.size()
                    + ui.instant_warp_always_ask.names.size() + ui.pinned_ships.size()
                == 2,
            "a text setting copies its own list");
      Check(text->refuse("U.S.S. Enterprise, Botany Bay").empty(), "a text setting takes ship names");
      Check(!text->refuse("Botany Bay, *").empty(), "every ship is not one ship of a list");
      Check(!text->refuse("Botany Bay, --").empty() && !text->refuse("Botany\nBay").empty(),
            "unusable names are refused");
    } else if (const auto* item = std::get_if<ListItem>(&row.control)) {
      for (const bool on : {true, false, true}) {
        const bool factions = row.key == "daily_bulk_claim_factions";
        const auto before   = read_back(toml::value<std::string>(factions ? "klingon" : "Victory, Defeat"));
        const auto after    = read_back(toml::value<std::string>(item->with(*before, item->name, on)));
        Check(item->has(*after, item->name) == on, "a list row changes its own name");
        for (const auto& other : Rows())
          if (const auto* name = std::get_if<ListItem>(&other.control);
              name && other.key == row.key && name->name != item->name)
            Check(name->has(*after, name->name) == name->has(*before, name->name),
                  "a list row leaves the other names alone");
      }
    }
  }
  const auto finds = [](std::string_view query, std::string_view key) {
    return std::ranges::any_of(SearchRows(query), [key](const Row* row) { return row->key == key; });
  };
  Load("", true, true);
  for (const auto& row : Rows())
    Check(row.section.empty() || (finds(row.label, row.key) && finds(row.key, row.key)),
          "a setting is found by its name and its TOML name");
#if _WIN32 || __APPLE__
  Check(std::ranges::count(Rows(), "notify_banner_types", &Row::key) == std::ssize(BannerTypes()),
        "every banner has a desktop notification switch");
#endif
  Check(finds("ZOOM preset", "system_zoom_preset_1") && finds("graphics.ui_scale", "ui_scale"),
        "search takes any case and the full TOML name");
  Check(SearchRows("  ").empty() && SearchRows("-").empty() && SearchRows("zoom zzz").empty(),
        "a search needs words, and all of them");
  Check(std::ranges::is_sorted(SearchRows("zoom")), "found settings stay in display order");

  // Every row starts at its default and its help names the setting.
  for (const auto& row : Rows()) {
    Check(IsDefault(row), "a row without a setting in the file has its default");
    const auto details = RowDetails(row);
    Check(details.starts_with(row.help) && (row.section.empty() || details.contains("Default: ")),
          "help says what a setting does and its default");
  }
  for (const auto& page : Pages())
    Check(page.title == kRootTitle
              || std::ranges::any_of(Rows(), [&](const Row& row) { return row.page == page.title; })
              || std::ranges::any_of(Pages(), [&](const Page& below) { return below.parent == page.title; }),
          "every Mod Settings page has rows or pages");
  Check(finds("recall ship", "action_recall") && finds("pgup", "ui_scaleup"),
        "a shortcut is found by its name and its keys");
  const Number scale{nullptr, nullptr, 0.2f, 2.0f, 0.05f, false, "x", 1e-300, HUGE_VAL};
  Check(Snap(scale, 0.61) == 0.6 && FormatNumber(scale, 0.6) == "0.6x", "sliders snap to their step");
  const Number timer{nullptr, nullptr, 100.0f, 1500.0f, 50.0f, true, "ms", 0, 2000};
  Check(Snap(timer, 512) == 500 && FormatNumber(timer, 500) == "500 ms", "whole numbers format without decimals");
  const auto& jump = std::get<Number>(FindRow("mod.ui.instant_warp_jump_after")->control);
  Check(FormatNumber(jump, 0) == "Off" && FormatNumber(jump, 90) == "90 s" && NumberText(jump, 0) == "0",
        "a slider can name its zero");

  // A typed value keeps its exact digits and can lie outside the slider.
  Check(accepts(scale, " 0.613 ", 0.613) && accepts(scale, "0.613x", 0.613) && accepts(scale, "12", 12),
        "typed numbers are not snapped or held to the slider");
  Check(accepts(timer, "512", 512) && accepts(timer, "512 ms", 512) && accepts(timer, "0", 0),
        "typed whole numbers take their unit");
  for (const auto text : {"", "x", "abc", "1.2.3", "0x10", "inf", "nan", "1e99", "-1", "0", "1e-60", "1,5"})
    Check(!ParseNumber(scale, text).error.empty(), "unusable text is refused");
  for (const auto text : {"1.5", "-1", "2001", "99999999999"})
    Check(!ParseNumber(timer, text).error.empty(), "whole numbers refuse fractions and values out of range");
  Check(NumberText(scale, 0.613f) == "0.613" && NumberText(scale, 1000000) == "1000000" && NumberText(timer, 5) == "5",
        "the text box starts with the exact value");
  Check(NumberLimits(scale) == "Any number above 0." && NumberLimits(timer) == "From 0 to 2000.",
        "limits read as a sentence");
}

void InstantWarpChoices()
{
  using enum InstantWarpConfirmation;
  const auto choose = [](std::optional<InstantWarpConfirmation> rule, float seconds, int after, bool can_jump,
                         InstantWarpConfirmation fallback) {
    return ChooseInstantWarp(rule, WarpSeconds(seconds), after, can_jump, fallback);
  };
  for (const auto fallback : {kNone, kWarp, kJump}) {
    Check(choose({}, 500.0f, 0, true, fallback) == fallback, "zero never jumps for a long warp");
    Check(choose({}, 89.0f, 90, true, fallback) == fallback, "a shorter warp keeps the default");
    Check(choose({}, 90.0f, 90, true, fallback) == kJump, "a warp of the set length jumps");
    Check(choose({}, 500.0f, 90, false, fallback) == fallback, "a ship that cannot jump keeps the default");
    for (const float unusable : {0.0f, -1.0f, HUGE_VALF, std::numeric_limits<float>::quiet_NaN()})
      Check(choose({}, unusable, 90, true, fallback) == fallback, "an unusable warp time keeps the default");
    for (const auto rule : {kNone, kWarp, kJump})
      Check(choose(rule, 500.0f, 90, true, fallback) == rule, "the ship lists win over the length of the warp");
  }
}

void RepairStages()
{
  using enum RepairStage;
  Check(NextRepairStage({.speedups = true}) == kNone, "a ship in space has nothing to repair");
  RepairProgress repair{.can_start = true, .speedups = true};
  Check(NextRepairStage(repair) == kStart, "the first press only starts the repair");
  repair = {.repairing = true, .help_open = true, .speedups = true};
  Check(NextRepairStage(repair) == kAskHelp, "help comes before speedups");
  repair.help_open = false;
  Check(NextRepairStage(repair) == kOpenSpeedups, "a repair past the free time opens the speedups");
  repair.popup = true;
  Check(NextRepairStage(repair) == kSpendSpeedups, "an open popup spends its speedups");
  repair.free = true;
  Check(NextRepairStage(repair) == kFinish, "a repair in the free time never spends speedups");
  repair.popup = false;
  Check(NextRepairStage(repair) == kFinish, "help alone can reach the free time");
  repair = {.repairing = true, .help_open = true};
  Check(NextRepairStage(repair) == kAskHelp, "help does not need the speedup setting");
  repair = {.repairing = true, .free = true, .popup = true};
  Check(NextRepairStage(repair) == kNone, "without the setting, a press never speeds a repair up");

  using namespace std::chrono_literals;
  Check(RepairWait(kStart, kStart) >= 3s, "a second press waits for the server to start the repair");
  Check(RepairWait(kSpendSpeedups, kOpenSpeedups) >= 3s, "speedups on their way are not asked for again");
  Check(RepairWait(kFinish, kFinish) >= 3s && RepairWait(kFinish, kStart) >= 3s, "a finish is asked for once");
  Check(RepairWait(kOpenSpeedups, kOpenSpeedups) < 2s, "a closed popup can be opened again");
  Check(RepairWait(kStart, kAskHelp) == 0s && RepairWait(kOpenSpeedups, kSpendSpeedups) == 0s
            && RepairWait(kSpendSpeedups, kFinish) == 0s,
        "the next stage never waits");
}

void StreamerText()
{
  Check(MaskId("0123456789abcdef") == "0123********cdef", "an id keeps its first and last four characters");
  Check(MaskId("12345678") == "********" && MaskId("").empty(), "a short id is all stars");
  Check(FirstLetter("Dlith") == "D" && FirstLetter("") == "", "a name shortens to its first letter");
  Check(FirstLetter("\xC3\x89tat") == "\xC3\x89", "a first letter of two bytes stays whole");
  Check(ReplaceAll("Dlith [Dlith]", "Dlith", "D") == "D [D]", "every copy of the name is replaced");
  Check(ReplaceAll("text", "", "x") == "text", "an empty name changes nothing");
}

void RaidSystemNames()
{
  using raid_list::SystemName;
  Check(SystemName("6 Littledove") == "Littledove", "the HUD's number in front of a system name goes");
  Check(SystemName("Littledove (6)") == "Littledove", "the galaxy map's level behind a system name goes");
  Check(SystemName("Kepler-018 (20)") == "Kepler-018" && SystemName("Tenzen-1029") == "Tenzen-1029",
        "digits inside a system name stay");
  Check(SystemName(" 12  Beta Penthe ") == "Beta Penthe" && SystemName("T4_2 - A") == "T4_2 - A",
        "spaces around a system name go");
  Check(SystemName("1983") == "1983" && SystemName("Alpha (b)") == "Alpha (b)", "other names stay as they are");
}

void WarSystems()
{
  using namespace war_systems;
  const int64_t now = 10'000'000;
  State         state;
  const auto    station = [](std::string system, std::string user, std::string tag, int64_t seen) {
    auto name = "Name " + user;
    return Station{std::move(system), std::move(user), std::move(name), std::move(tag), seen};
  };
  Check(See(state, station("Littledove", "a", "MAD", now - 60)), "a scanned station is kept by its system");
  See(state, station("Littledove", "b", "MAD", now - 120));
  See(state, station("littledove", "c", "SONS", now - 30));
  See(state, station("Littledove", "d", "", now - 30));
  See(state, station("Eeli", "e", "MAD", now - 2 * 86400 - 60));
  See(state, station("Eeli", "f", "NGO", now - 60));
  Check(!See(state, station("", "g", "MAD", now)) && !See(state, station("Eeli", "", "MAD", now)),
        "a station without system or player is not kept");
  See(state, station("Beta Penthe", "b", "MAD", now - 10));
  Check(state.stations.size() == 6, "a player's station moves to the system it was seen in last");
  Check(!Merge(state, station("Eeli", "b", "MAD", now - 500)) && Merge(state, station("Gamma", "x", "MAD", now - 500)),
        "a raid list scan is taken unless the player was seen later");
  std::erase_if(state.stations, [](const Station& old) { return old.user == "x"; });

  const auto badges = Badges(state, [](const std::string& tag) { return tag == "MAD" || tag == "SONS"; });
  Check(badges.size() == 3, "only systems with enemy stations get a badge");
  const auto& little = badges[0].second;
  Check(badges[0].first == "Littledove" && little.total == 2 && little.tags[0].first == "MAD"
            && little.newest == now - 30 && little.Fresh(now),
        "a badge counts the enemy stations of a system by alliance, names in any case");
  Check(BadgeText(little, now) == "1 MAD · 1 SONS", "the badge names each alliance with its stations");
  Check(BadgeText(badges[1].second, now) == "1 MAD · vor 2 Tg" && !badges[1].second.Fresh(now),
        "a badge older than 24 hours says how old");
  Badge hours;
  hours.tags   = {{"MAD", 3}};
  hours.newest = now - 30 * 3600;
  Check(BadgeText(hours, now) == "3 MAD · vor 30 Std", "a badge a day old says its hours");

  Check(Expire(state, now + 5 * 86400) && state.stations.size() == 5,
        "a station seen more than 7 days ago goes");
  const auto again = FromToml(ToToml(state));
  Check(again.stations.size() == 5 && again.stations[0].system == "Littledove" && again.stations[0].tag == "MAD",
        "the stations file reads back what it holds");

  Badge strong;
  strong.tags   = {{"MAD", 82}, {"FDM", 1}};
  strong.newest = now - 60;
  Check(BannerText(strong, now) == "82 MAD" && BannerText(Badge{}, now).empty(),
        "the banner counts the strongest enemy alliance only");
  strong.newest = now - 30 * 3600;
  Check(BannerText(strong, now) == "82 MAD · vor 30 Std", "an old banner says how old");

  Check(SetPlace(state, {"Littledove", -305.0F, -1412.0F}) && SetPlace(state, {"Rua", -197.0F, -1306.0F}),
        "a star's place is kept by its system");
  Check(!SetPlace(state, {"littledove", -305.4F, -1411.6F}) && !SetPlace(state, {"", 1.0F, 2.0F}),
        "the same place again, or one without a system, changes nothing");
  Check(SetPlace(state, {"Littledove", -300.0F, -1412.0F}) && FindPlace(state, "LITTLEDOVE")->x == -300.0F,
        "a star seen elsewhere moves its place");
  Check(FindPlace(state, "Eeli") == nullptr, "a system never seen has no place");
  const auto placed = FromToml(ToToml(state));
  Check(placed.places.size() == 2 && placed.places[1].system == "Rua" && placed.places[1].z == -1306.0F,
        "the stations file reads back the places");
}

// A protobuf message for the player list tests: varints and length-delimited fields.
std::string WarListVarint(uint64_t value)
{
  std::string bytes;
  for (; value > 0x7F; value >>= 7)
    bytes += static_cast<char>((value & 0x7F) | 0x80);
  return bytes + static_cast<char>(value);
}

std::string WarListField(uint32_t number, const std::string& bytes)
{ return WarListVarint(number << 3 | 2) + WarListVarint(bytes.size()) + bytes; }

std::string WarListNode(uint64_t id, const std::vector<std::string>& users)
{
  std::string places;
  for (const auto& user : users)
    places += WarListField(1, user);
  return WarListField(1, WarListVarint(1 << 3) + WarListVarint(id) + WarListField(2, places));
}

void WarStatus()
{
  using namespace war_status;
  war_balance::State balance;
  const auto fight = [&](std::string user, int64_t time, bool won, std::map<int64_t, int64_t> loot) {
    war_balance::Fight entry;
    entry.id   = static_cast<int64_t>(balance.fights.size()) + 1;
    entry.time = time;
    entry.won  = won;
    entry.user = std::move(user);
    entry.loot = std::move(loot);
    balance.fights.push_back(std::move(entry));
  };
  const int64_t day = 1798000000;
  fight("lumi", day, true,
        {{raid_list::kParsteel, 1200000}, {raid_list::kTritanium, 300000}, {raid_list::kDilithium, 5}});
  fight("lumi", day + 3600, false, {{raid_list::kParsteel, 900000}});
  fight("lumi", day + 7200, true, {{raid_list::kDilithium, 1000}});
  fight("anna", day + 9000, true, {{raid_list::kParsteel, 5}});
  raid_list::Entry scan;
  scan.user    = "lumi";
  scan.system  = "Littledove";
  scan.scanned = day + 7200;
  const auto status = Of(balance, &scan, "lumi", day + 14400);
  Check(status && status->fights == "3 · 2 gewonnen · 1 verloren · zuletzt " + LocalDay(day + 7200),
        "the status counts the fights with the player either way, won and lost");
  Check(status && status->loot == "1,2 Mio. Parstahl · 300 Tsd. Tritanium",
        "the status sums the loot of the won fights, the two largest");
  Check(status && status->station == "Littledove · gescannt vor 2 Std 0 Min", "the status says where the station was");
  const auto unscanned = Of(balance, nullptr, "anna", day + 14400);
  Check(unscanned && unscanned->station == "noch nicht gescannt" && unscanned->loot == "5 Parstahl",
        "without a scan the station says so");
  const auto no_fights = Of(war_balance::State{}, &scan, "lumi", day + 14400);
  Check(no_fights && no_fights->fights == "noch keine" && no_fights->loot == "noch keine",
        "a scanned player without fights has none");
  Check(!Of(balance, nullptr, "nobody", day) && !Of(balance, nullptr, "", day), "no fights and no scan, no status");
}

void WarTerritories()
{
  using namespace war_territories;
  // Monday 28.12.2026 08:29 UTC; Abilakk: Tuesday 11:00 UTC for 45 minutes (read test of 21.12.).
  const int64_t now = 1798446540;
  Check(NextStart({2, 11, 45}, now) == 1798542000, "the next window is the plan's weekday and UTC hour");
  Check(NextStart({1, 8, 30}, now) == 1798444800, "a window that has begun but not ended is the next one");
  Check(NextStart({1, 7, 30}, now) == 1798444800 - 3600 + 7 * 86400, "an ended window comes again a week later");
  Check(NextStart({7, 8, 30}, now) == 0 && NextStart({1, 8, 0}, now) == 0, "an impossible plan has no window");
  const std::map<int64_t, Territory> territories{{1, {2, {{2, 11, 45}}}}, {2, {1, {{1, 9, 30}}}},
                                                  {3, {3, {{0, 17, 60}}}}};
  const std::map<int64_t, int64_t> owners{{1, 50}, {2, 60}, {3, 50}, {4, 50}};
  const auto enemy = [](int64_t alliance) { return alliance == 50; };
  const auto next  = NextEnemy(territories, owners, enemy, now);
  Check(next && next->territory == 1 && next->alliance == 50 && next->tier == 2 && next->end == 1798542000 + 2700,
        "the next enemy defense is the enemy territory whose window comes first, others left out");
  Check(!NextEnemy(territories, owners, [](int64_t) { return false; }, now), "no enemy territory, no panel");
  Check(PanelText(*next, "MAD", "Abilakk", 1798542000 + 1320)
            == "Gegner [MAD]: Abilakk (Stufe 2)\nläuft gerade, noch 23 Min",
        "a running window says how long it still runs");
  const auto text = PanelText(*next, "MAD", "", now);
  Check(text.starts_with("Gegner [MAD]: 1 (Stufe 2)\nDi ") && text.ends_with(", in 1 T 2 Std"),
        "the panel names the day, the time and the countdown");
}

void WarBaseList()
{
  using namespace war_systems;
  State state;
  for (int i = 0; i < 3; ++i)
    state.stations.push_back({"Axo'Tae", "a" + std::to_string(i), "", i < 2 ? "MAD" : "KLG", 1000});
  for (int i = 0; i < 4; ++i)
    state.stations.push_back({"Littledove", "b" + std::to_string(i), "", "MAD", 1000});
  state.stations.push_back({"Thosz Beta", "c", "", "MAD", 1000 - 3 * 86400});
  state.stations.push_back({"Thosz Beta", "d", "", "SONS", 1000});
  state.stations.push_back({"Eeli", "e", "", "NGO", 1000});
  const auto enemy = [](const std::string& tag) { return tag != "NGO"; };
  const auto list  = Bases(state, enemy, 1000 + 3600);
  Check(list.systems == 3 && list.stations == 9 && list.rows.size() == 3 && list.rows[0].system == "Littledove"
            && list.rows[0].total == 4 && list.rows[1].tags == "2 MAD · 1 KLG" && list.rows[2].system == "Thosz Beta"
            && list.rows[2].age.empty(),
        "the base list has a row per system with enemy stations, the most first, other alliances left out");
  Check(Bases(state, enemy, 1000 + 2 * 86400).rows[0].age == "vor 2 Tg", "an old row says how old");
}

void WarSystemLists()
{
  using namespace war_systems;
  const auto message = WarListNode(1939601784, {"a", "None", "b"}) + WarListNode(7, {"None"})
                       + WarListNode(313765345, {"c"});
  const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(message.data()), message.size());
  const auto                     nodes = ContainerNodes(bytes);
  Check(nodes.size() == 2 && nodes[0].id == 1939601784 && nodes[0].users == std::vector<std::string>{"a", "b"}
            && nodes[1].id == 313765345 && nodes[1].users.size() == 1,
        "a player list gives each node with its players, empty places and empty nodes left out");
  Check(ContainerNodes(bytes.first(bytes.size() - 2)).size() == 1, "a cut player list gives what it can read");

  std::map<std::string, std::pair<std::string, std::string>> profiles{{"a", {"Anna", "MAD"}}, {"b", {"Bert", "MAD"}}};
  const auto who = [&](const std::string& user) -> std::optional<std::pair<std::string, std::string>> {
    const auto found = profiles.find(user);
    return found == profiles.end() ? std::nullopt : std::optional(found->second);
  };
  Lists lists;
  lists.waiting.push_back({nodes, 1000, {}});
  Check(Settle(lists, "", 1001, who).empty() && Settle(lists, "Littledove", 1002, who).empty()
            && lists.waiting[0].system.empty(),
        "a player list waits a few seconds for the HUD's system");
  Check(Settle(lists, "Littledove", 1003, who).empty() && lists.waiting[0].system == "Littledove",
        "a player list takes the system the HUD names after a few seconds, then waits for the profiles");
  profiles["c"] = {"Carl", "SONS"};
  const auto seen = Settle(lists, "", 1004, who);
  Check(seen.size() == 3 && seen[0].system == "Littledove" && seen[0].name == "Anna" && seen[2].tag == "SONS"
            && seen[2].seen == 1004 && lists.waiting.empty() && lists.nodes.at(313765345) == "Littledove",
        "with every profile there, a player list's players are stations of its system");

  lists.waiting.push_back({{{313765345, {"d"}}}, 2000, {}});
  const auto known = Settle(lists, "Eeli", 2000 + kGiveUpSeconds, who);
  Check(known.size() == 1 && known[0].system == "Littledove" && known[0].name.empty(),
        "a node found before keeps its system; a missing profile stops waiting after a while");
  lists.waiting.push_back({{{55, {"e"}}}, 3000, {}});
  Check(Settle(lists, "", 3000 + kGiveUpSeconds, who).empty() && lists.waiting.empty(),
        "a player list without a system goes after a while");
}

std::string WarFleetEntry(uint64_t id, const std::string& user, uint64_t system, uint64_t kind, uint64_t state,
                          bool mining)
{
  auto fleet = WarListField(1, user) + WarListVarint(2 << 3) + WarListVarint(state)
               + WarListField(5, WarListVarint(2 << 3) + WarListVarint(system)) + WarListVarint(6 << 3)
               + WarListVarint(kind);
  if (mining)
    fleet += WarListVarint(42 << 3) + WarListVarint(1);
  return WarListField(1, WarListVarint(1 << 3) + WarListVarint(id) + WarListField(2, fleet));
}

void WarFleets()
{
  using namespace war_fleets;
  constexpr uint64_t kAxo     = 925162490;
  const auto         message = WarFleetEntry(11, "a", kAxo, 1, 0, false) + WarFleetEntry(12, "mar_6", kAxo, 2, 0, false)
                       + WarFleetEntry(13, "b", kAxo, 1, 0, true) + WarFleetEntry(14, "c", kAxo, 1, 5, false)
                       + WarFleetEntry(15, "d", kAxo, 1, 0, false);
  const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(message.data()), message.size());
  const auto                     list = DecodeFleets(bytes, 1000);
  Check(list.size() == 4 && list[0].id == 11 && list[0].user == "a" && list[0].system == kAxo
            && !list[0].mining && list[1].mining && list[2].mining && list[3].seen == 1000,
        "a fleet list gives the players' fleets with system and mining flag; the game's own fleets left out");
  Check(DecodeFleets(bytes.first(bytes.size() - 2), 1000).size() == 3, "a cut fleet list gives what it can read");

  const auto enemy = [](const std::string& user) -> std::optional<std::string> {
    if (user == "a" || user == "b" || user == "c")
      return "MAD";
    if (user == "e")
      return "KLG";
    return std::nullopt;
  };
  State state;
  Apply(state, list);
  auto count = CountIn(state, kAxo, enemy);
  Check(count.tags.size() == 1 && count.tags.at("MAD") == 1 && count.seen == 1000,
        "the enemy ships of a system leave out mining fleets and other alliances");
  Check(ShipsText(count) == "1 MAD-Schiff", "one enemy ship is named in the singular");

  Apply(state, {{15, "d", 7, false, 1100}, {16, "e", kAxo, false, 1100}, {17, "e", kAxo, false, 1100}});
  count = CountIn(state, kAxo, enemy);
  Check(count.tags.size() == 1 && count.tags.at("KLG") == 2 && state.fleets.at(15).system == 7,
        "a new list of a system replaces its fleets known before; a fleet seen elsewhere moved");
  Apply(state, {{11, "a", kAxo, false, 1200}});
  count = CountIn(state, kAxo, enemy);
  Check(ShipsText(count) == "1 MAD-Schiff" && count.seen == 1200, "the newest list of a system counts");
  Apply(state, {{16, "e", kAxo, false, 1300}, {17, "e", kAxo, false, 1300}, {11, "a", kAxo, false, 1300}});
  Check(ShipsText(CountIn(state, kAxo, enemy)) == "2 KLG · 1 MAD", "the alliance with the most ships comes first");
  Check(ShipsText({{{"A", 1}, {"B", 4}, {"C", 2}, {"D", 1}}, 0}) == "4 B · 2 C · +2 weitere"
            && ShipsText({{{"MAD", 3}}, 0}) == "3 MAD-Schiffe",
        "more than two alliances: the two strongest, the others' ships together");
  Check(Expire(state, 1300 + kKeepSeconds) && state.fleets.size() == 3 && Expire(state, 1301 + kKeepSeconds)
            && state.fleets.empty(),
        "fleets unseen for half an hour go");
  Check(state.last.at("e").system == kAxo && state.last.at("e").seen == 1300 && state.last.at("d").system == 7,
        "where each player's ship was seen last stays after the fleets went");
  Check(WatchedText({{"Lumi", 1, false, 0}}) == "Lumi (Schiff)"
            && WatchedText({{"Anna", 2, true, 0}, {"Lumi", 0, true, 0}, {"Bert", 1, false, 0}})
                   == "Anna (2 Schiffe, Station) · Lumi (Station) · +1 weitere",
        "the players looked for in a system, at most two by name");
  State live;
  Apply(live, {{21, "a", kAxo, false, 2000}, {22, "b", kAxo, false, 2000}, {23, "c", 9, false, 2000}});
  Live(live, kAxo, {{22, "b", kAxo, false, 2010}, {24, "e", kAxo, false, 2010}});
  Check(live.fleets.size() == 3 && !live.fleets.contains(21) && live.fleets.at(24).seen == 2010
            && live.fleets.contains(23) && live.last.at("e").system == kAxo,
        "the fleets the system view shows replace that system's fleets, other systems stay");
  Live(live, kAxo, {});
  Check(live.fleets.size() == 1 && GoneText(2010, 2050) == "zuletzt gesehen vor 40 s",
        "a system view without fleets empties that system");
  Check(AgeText(1000, 1059) == "gerade eben" && AgeText(1000, 1180) == "vor 3 Min"
            && AgeText(1000, 8300) == "vor 2 Std",
        "the age of the count");
}

void WarBalance()
{
  using namespace war_balance;
  State state;
  NewWar(state, 1000);
  const auto fight = [](int64_t id, int64_t time, Kind kind, bool ours, bool won, std::string tag) {
    Fight f;
    f.id   = id;
    f.time = time;
    f.kind = kind;
    f.ours = ours;
    f.won  = won;
    f.user = "user" + std::to_string(id);
    f.name = "Name" + std::to_string(id);
    f.tag  = std::move(tag);
    return f;
  };
  Check(!Add(state, fight(1, 900, Kind::kStation, true, true, "MAD")), "a fight before the war began is not counted");
  Check(Add(state, fight(2, 1100, Kind::kStation, true, true, "MAD")), "a station attack after the war began counts");
  Check(!Add(state, fight(2, 1100, Kind::kStation, true, true, "MAD")), "a fight is counted once");
  Check(Add(state, fight(3, 1200, Kind::kStation, false, false, "SONS")), "an attack on our station counts");
  Check(Add(state, fight(4, 1300, Kind::kPvp, true, true, "MAD")), "a fight between ships counts");
  Check(Add(state, fight(5, 1250, Kind::kPvp, false, false, "MAD")), "a fight we were attacked in counts");
  Check(state.fights[2].id == 5, "the fights stay in time order");

  Check(Report(*state.Find(2), {{kParsteel, 718'000'000'000}, {743985951, 38'000'000}}),
        "the station attack's report is read");
  Check(!Report(*state.Find(2), {{kParsteel, 1}}), "a report is read once");
  Report(*state.Find(3), {{kParsteel, 8'100'000'000}});
  Report(*state.Find(4), {{2614028847, 4'500'000}});
  Report(*state.Find(5), {});
  Check(state.Find(2)->loot.at(kParsteel) == 718'000'000'000 && state.Find(2)->lost.empty(),
        "what a won fight moved is loot");
  Check(state.Find(3)->lost.at(kParsteel) == 8'100'000'000 && state.Find(3)->loot.empty(),
        "what a lost fight moved is lost");
  Check(state.Find(4)->kind == Kind::kMining, "a fight between ships that moved cargo is a mining raid");
  Check(state.Find(5)->kind == Kind::kPvp && state.Find(5)->report, "a fight between ships without cargo stays PvP");

  const auto summary = Summarize(state, 3);
  Check(summary.fights == 4 && summary.won == 2 && summary.lost == 2, "the summary counts won and lost fights");
  Check(summary.station_ours == 1 && summary.station_theirs == 1, "the summary counts station attacks both ways");
  Check(summary.looted_stations == 1 && summary.robbed == 1 && summary.reports == 4,
        "the summary counts looted stations, robberies and reports");
  Check(summary.ships.won == 1 && summary.ships.lost == 1, "the summary counts fights between ships with raids");
  Check(summary.sides.size() == 2 && summary.sides[0].tag == "MAD" && summary.sides[0].fights == 3
            && summary.sides[0].loot == 718'000'000'000 && summary.sides[0].last == 1300
            && summary.sides[0].kinds[static_cast<size_t>(Kind::kMining)].won == 1
            && summary.sides[1].lost == 8'100'000'000,
        "the summary sums each alliance, the most fights first");
  Check(summary.recent.size() == 3 && summary.recent[0]->id == 4 && summary.recent[2]->id == 3,
        "the summary lists the newest fights first");
  const auto order = ResourceOrder(summary);
  Check(order.size() == 3 && order[0] == kParsteel && order[2] == 2614028847,
        "the resources are ordered by how much moved");

  const auto again = FromToml(ToToml(state));
  Check(again.started == 1000 && again.fights.size() == 4 && again.fights[0].id == 2
            && again.fights[0].loot.at(kParsteel) == 718'000'000'000 && again.fights[0].tag == "MAD"
            && again.fights[2].kind == Kind::kPvp && again.fights[3].kind == Kind::kMining && again.fights[3].report,
        "the war balance file reads back what it holds");

  // The cargo of a docking goes to the won raids on enemies since the last docking that have no report.
  State cargo;
  NewWar(cargo, 100);
  Add(cargo, fight(31, 200, Kind::kStation, true, true, "MAD"));
  Add(cargo, fight(32, 300, Kind::kStation, true, true, "MAD"));
  Add(cargo, fight(33, 350, Kind::kStation, true, false, "MAD"));
  Add(cargo, fight(34, 380, Kind::kPvp, true, true, "MAD"));
  Report(*cargo.Find(32), {{kParsteel, 50}});
  Check(!Cargo(cargo, 99, {{kParsteel, 1000}}, 390) && cargo.docked == 390 && !cargo.Find(31)->cargo,
        "a docking after a raid on someone else books nothing but counts as a docking");
  Add(cargo, fight(35, 400, Kind::kStation, true, true, "MAD"));
  Add(cargo, fight(36, 410, Kind::kStation, true, true, "SONS"));
  Check(Cargo(cargo, 36, {{kParsteel, 1001}, {743985951, 10}}, 500), "a docking after a raid on an enemy books");
  Check(cargo.Find(35)->cargo && cargo.Find(35)->loot.at(kParsteel) == 501
            && cargo.Find(36)->loot.at(kParsteel) == 500 && cargo.Find(36)->loot.at(743985951) == 5
            && !cargo.Find(31)->cargo && !cargo.Find(33)->cargo
            && cargo.Find(32)->loot.at(kParsteel) == 50,
        "the cargo is shared among the raids since the last docking without a report");
  Report(*cargo.Find(35), {{kParsteel, 700}});
  Check(!cargo.Find(35)->cargo && cargo.Find(35)->loot.at(kParsteel) == 700 && cargo.Find(35)->loot.size() == 1,
        "a report that comes later replaces the cargo's share");
  const auto docked = FromToml(ToToml(cargo));
  Check(docked.docked == 500 && docked.Find(36)->cargo, "the docking and the cargo shares are kept in the file");

  // The game day begins at the reset hour, the day before when it is earlier.
  Check(DayStart(1'000'000 + 3600 * 20, 86400 * 10 + 3600 * 20, 5) == 1'000'000 + 3600 * 5,
        "the war begins at today's reset hour");
  Check(DayStart(1'000'000 + 3600 * 3, 86400 * 10 + 3600 * 3, 5) == 1'000'000 + 3600 * 3 - 3600 * 22,
        "before the reset hour, the war begins at yesterday's");

  NewWar(state, 5000);
  Check(state.started == 5000 && state.fights.empty(), "a new war starts empty");
  for (int64_t i = 0; i < static_cast<int64_t>(kMaxFights) + 5; ++i)
    Add(state, fight(10 + i, 5000 + i, Kind::kPvp, true, true, "MAD"));
  Check(state.fights.size() == kMaxFights && state.fights.front().id == 15, "the oldest fights go past the limit");
}

// The summary's layout for what the exported reports above do not have.
void BattleSummaryLayout()
{
  using namespace battle_summary;
  Check(AbilityText({"A", "Leben", "0,35", 7}) == "Leben 35 % · 7×"
            && AbilityText({"A", "Kraft", "50000", 1}) == "Kraft 50.000"
            && AbilityText({"A", "Chance", "8", 1}) == "Chance" && AbilityText({"A", "", "0,85", 1}) == "1×"
            && AbilityText({"A", "Mal", "1,125", 1}) == "Mal 112,5 %" && AbilityText({"A", "Mal", "", 2}) == "Mal · 2×",
        "an ability with its value, when that is clear, and how often it fired");
  Check(PercentLeft(5566, 100000) == "5,6 %" && PercentLeft(999, 10000) == "10 %" && PercentLeft(9996, 10000) == "99 %"
            && PercentLeft(1, 1e9) == "unter 0,1 %" && PercentLeft(0, 5) == "0 %" && PercentLeft(5, 100) == "5 %",
        "percent with a decimal only below 10");

  // One hit at a time: polaron past the shield, infusion on top, the barrier shared, and a type not known yet.
  DamageTable hit;
  detail::AddHit(hit, 20, 0, 0, 0, 0, 0, 0, 100, 80, 0);
  Check(hit.polaron.raw == 100 && hit.polaron.hull == 20 && hit.other.raw == 0, "polaron");
  hit = {};
  detail::AddHit(hit, 50, 10, 90, 90, 500, 490, 0, 0, 0, 50);
  Check(hit.infusion.hull == 50 && hit.isolytic.shield == 10 && hit.isolytic.hull == 0 && hit.standard.Through() == 0,
        "infusion into the hull, the rest into the shield");
  hit = {};
  detail::AddHit(hit, 25, 25, 100, 50, 100, 50, 50, 0, 0, 0);
  Check(hit.standard.Through() == 25 && hit.isolytic.Through() == 25 && hit.standard.hull == 12.5,
        "the barrier takes the same share of both");
  hit = {};
  detail::AddHit(hit, 100, 0, 40, 0, 0, 0, 0, 0, 0, 0);
  Check(hit.standard.hull == 40 && hit.other.raw == 60 && hit.other.hull == 60,
        "damage of a type the mod does not know");

  Summary battle;
  battle.sides                   = {Side{.name = "A", .result = "NIEDERLAGE", .ship = "S", .hull = 100},
                                    Side{.name = "B", .level = "75", .ship = "T", .hull = 1000, .hull_left = 56}};
  battle.rounds                  = 9;
  battle.table_taken.decays      = 1;
  battle.table_taken.decay_round = 9;
  battle.hull_out                = 875;
  battle.time                    = "22.12.2026 07:43:42";
  battle.table_dealt.infusion    = {875, 875, 0};
  auto shown                     = ViewText(Layout(battle, true));
  Check(shown.contains("Rundenlimit: Zerfall in Runde 9 · dem Gegner blieben 5,6 % Hülle, es fehlten 6,4 % Schaden\n")
            && shown.contains("Brennen u. a. | 69 | 0 % | 69 (Hülle)\n") && shown.contains(" · 22.12.2026 07:43\n"),
        "the damage missing at the round limit, and what the hull lost beyond the hits");
  battle.hull_out           = 200;
  battle.sides[1].hull_left = 750;
  Check(ViewText(Layout(battle, true)).contains("dem Gegner blieben 75 % Hülle, nötig wäre das 4,8-Fache an Schaden\n"),
        "far too little damage as a multiple");

  // Many officers and much loot: two officers in a row, and loot cut short on the panel only.
  for (int i = 1; i <= 7; ++i) {
    battle.below_deck.push_back("Offizier " + std::to_string(i));
    battle.fired.push_back({battle.below_deck.back(), "Fähigkeit", "1", i});
  }
  for (int i = 1; i <= 40; ++i)
    battle.rewards.emplace_back("Beute " + std::to_string(i), "1000");
  // Folded up: the battle itself, without the crew, the tech and the loot, in the panel and the image alike.
  for (const bool on_panel : {true, false}) {
    auto whole        = battle;
    whole.bridge      = {{"Kapitän", "Kraft", "Fokus"}};
    whole.below_deck  = {"Bergmann"};
    whole.tech        = {"Leitung"};
    whole.rewards     = {{"Metall", "5"}};
    const auto all    = Layout(whole, on_panel);
    const auto folded = Layout(whole, on_panel, false);
    for (const auto* text :
         {"Deine Brücke", "Kapitän", "Unter Deck", "Bergmann", "Tech (", "Leitung", "Beute", "Metall"})
      Check(ViewText(all).contains(text) && !ViewText(folded).contains(text), text);
    Check(folded.height < all.height && ViewText(folded).contains("Schaden vom Gegner"), "the battle itself stays");
    for (const auto& text : folded.texts)
      Check(text.y + text.height <= folded.height - 48, "room for the buttons or the footer");
  }

  const auto panel = Layout(battle, true);
  shown            = ViewText(panel);
  Check(shown.contains("\nOffizier 1 1× | Offizier 2 2×") && shown.contains("\nOffizier 7 7×")
            && shown.contains(" weitere\n") && !shown.contains("Beute 40") && panel.height <= kPanelHeight,
        "the panel stays below its height");
  const auto image = Layout(battle, false);
  Check(ViewText(image).contains("Beute 40 | 1.000\n") && !ViewText(image).contains("weitere")
            && image.height > panel.height,
        "the image has all of the loot");
  for (const auto& view : {panel, image})
    for (const auto& text : view.texts)
      Check(text.x >= 0 && text.x + text.width <= view.width && text.y + text.height <= view.height,
            "every text is on the panel");
}

// The report's time in the computer's time zone, whichever that is.
void BattleSummaryTime()
{
  using battle_summary::LocalTime;
  constexpr std::time_t kTime = 1798027202; // 23.12.2026 12:00:02 UTC
  std::tm               local{};
#if _WIN32
  localtime_s(&local, &kTime);
#else
  localtime_r(&kTime, &local);
#endif
  char expected[32];
  std::strftime(expected, sizeof expected, "%d.%m.%Y %H:%M:%S", &local);
  Check(LocalTime("23.12.2026 12:00:02") == expected, "the report's time in the own time zone");
  for (const char* other : {"", "12/23/2026 12:00 PM", "31.02.2026 12:00:02", "23.12.2026 12:00:02 UTC"})
    Check(LocalTime(other) == other, "a time in another format stays");
}

// The battle advisor's diagnosis and its window.
void BattleAdvisor()
{
  using namespace battle_advisor;
  using battle_summary::Side;
  const auto battle = [](double mine, double theirs, int32_t rounds) {
    Summary summary;
    summary.sides  = {Side{.name = "A", .result = theirs > 0 ? "NIEDERLAGE" : "SIEG", .ship = "S", .shield = 100,
                           .shield_left = 50, .hull = 1000, .hull_left = mine},
                      Side{.name = "B", .level = "75", .ship = "T", .hull = 1000, .hull_left = theirs}};
    summary.rounds = rounds;
    summary.time   = "22.12.2026 08:43:42";
    return summary;
  };
  const auto inside = [](const Summary& summary) {
    const auto view = Window(summary, Diagnose(summary));
    for (const auto& text : view.texts)
      Check(text.y + text.height <= view.height && (text.after >= 0 || text.x + text.width <= view.width),
            "every text is in the window");
    for (const auto& box : view.boxes)
      Check(box.y >= 0 && box.y + box.height <= view.height && box.x + box.width <= view.width
                && box.behind < static_cast<int32_t>(view.texts.size()),
            "every box is in the window");
    return ViewText(view);
  };

  // The round limit: infusion alone reaches the hull, 55 % of the standard damage, and 6.4 % of the hits are missing.
  auto limit                      = battle(0, 56, 9);
  limit.hull_out                  = 875;
  limit.hull_by_round             = {109, 109, 109, 109, 109, 110, 110, 110};
  limit.table_dealt.standard      = {1591, 0, 0};
  limit.table_dealt.isolytic      = {1000, 0, 20};
  limit.table_dealt.infusion      = {875, 875, 0};
  limit.table_taken.polaron       = {100, 29, 0};
  limit.table_taken.decays        = 1;
  limit.table_taken.decay_round   = 9;
  auto found                      = Diagnose(limit);
  Check(!found.won && found.headline == "Es fehlten 6,4 % Schaden." && found.findings.size() == 3,
        "the damage missing at the round limit");
  Check(found.findings[0].detail
            == "Zerfall in Runde 9. Nur 8 Runden zählen, bis dahin hattest du erst 2,9 % Hüllenschaden.",
        "the round limit, not the enemy, destroyed the ship");
  Check(found.findings[1].title == "Nur Infusion trifft hier die Hülle."
            && found.findings[1].detail
                   == "Standardschaden wird zu 100 % abgewehrt, isolytischer Schaden wird zu 98 % abgewehrt und "
                      "trifft nur den Schild. Brennen u. a. nahm ihm weitere 6,9 % der Hülle.",
        "what happens to each damage type");
  Check(found.findings[2].certainty == Certainty::kCalculated
            && found.findings[2].detail
                   == "Deine Infusion beträgt 55 % deines Standardschadens, nötig sind 58,6 %. Mehr Schutz oder "
                      "Reparatur hilft hier nicht.",
        "the infusion needed");
  Check(found.hull_after.size() == 8 && std::abs(found.hull_after.back() - 5.6) < 0.01 && found.decay_round == 9,
        "the enemy's hull ends at what the report says");
  const auto window = inside(limit);
  Check(window.contains("Zerfall") && window.contains("berechnet") && window.contains("geschätzt"),
        "the window marks how sure each statement is");

  // Without infusion the lever is estimated: how much of another type gets through may change with it.
  limit.table_dealt.standard = {2000, 875, 0};
  limit.table_dealt.infusion = {};
  found                      = Diagnose(limit);
  Check(found.findings[2].certainty == Certainty::kEstimated
            && found.findings[2].detail.starts_with("Nötig wäre in denselben Runden etwa das 1,1-Fache."),
        "more damage of other types is estimated");

  // Destroyed before the round limit.
  auto lost                 = battle(0, 400, 3);
  lost.hull_out             = 600;
  lost.hull_by_round        = {200, 200, 200};
  lost.table_dealt.standard = {900, 600, 0};
  lost.table_taken.polaron  = {5000, 1000, 0};
  found                     = Diagnose(lost);
  Check(found.headline == "Dein Schiff hielt nicht lange genug durch." && found.findings.size() == 4
            && found.findings[1].title == "Am meisten schadet dir Polaronschaden (100 %)."
            && found.findings[1].detail == "Davon wehrst du 80 % ab."
            && found.findings[3].title == "Zum Sieg fehlten etwa 2 Runden."
            && found.findings[3].certainty == Certainty::kEstimated,
        "destroyed by the enemy");
  inside(lost);

  // Won, and a type the mod does not know.
  auto won              = battle(990, 0, 40);
  won.hull_out          = 1100;
  won.table_dealt.other = {1100, 1100, 0};
  won.hull_by_round.assign(40, 27.5);
  found                 = Diagnose(won);
  Check(found.won && found.headline == "Gewonnen in Runde 40." && found.hull_after.back() == 0
            && found.findings[0].title == "Nur unbekannter Schaden trifft hier die Hülle."
            && found.findings[1].title == "Dein Schiff war nicht in Gefahr."
            && found.findings.back().certainty == Certainty::kUnknown,
        "a win, with a damage type not known yet");
  inside(won);

  // Nobody destroyed and an empty report: no cause is made up.
  found = Diagnose(battle(500, 500, 2));
  Check(found.headline == "Kein Schiff wurde zerstört." && found.findings.back().certainty == Certainty::kUnknown
            && found.hull_after.empty(),
        "an end the report does not explain");
  inside(battle(500, 500, 2));
  Summary empty;
  empty.sides = {Side{}, Side{}};
  inside(empty);
}

// What the crew did in a battle the round limit ended, and which ranks would have won it. The officers are made up;
// their numbers are of the kind the game has.
void BattleCrew()
{
  using namespace battle_crew;
  using battle_summary::Side;
  const auto ranks = [] {
    return std::vector<Rank>{{100, 5, {}},
                             {200, 10, {{"Lorbeeren", 1000, 450}, {"EP", 10, 5000}}},
                             {400, 15, {{"Lorbeeren", 2000, 450}}},
                             {700, 20, {{"Lorbeeren", 6000, 450}}},
                             {1500, 30, {{"Lorbeeren", 16000, 450}}}};
  };
  const std::vector<double> sure(5, 1.0);
  Roster                    roster{
      {.name = "Kapi\xC2\xADtän", .rank = 2, .level = 15, .shards = 572,
                          .maneuver = {.name = "Fokus", .text = "+{0:#,# %} Schutz.", .modifier = 94006, .operation = 3,
                                       .target = 1, .conditions = {17, 97008}, .values = {0.2}, .chances = sure},
                          .bridge = {.name = "Kraft", .text = "<color=#fff>+{0:#}</color> Kondensatoren gegen Feinde.",
                                     .modifier = 94005, .operation = 1, .target = 1, .conditions = {17, 97008},
                                     .values = {2000, 20000, 50000, 90000, 150000}, .chances = sure},
                          .ranks = ranks()},
      {.name = "Ingenieur", .rank = 0, .level = 5, .shards = 496,
                          .bridge = {.name = "Impuls", .text = "+{0:#,# %} Impuls gegen Feinde.", .modifier = 94005,
                                     .operation = 3, .target = 1, .conditions = {17, 97008},
                                     .values = {0.1, 0.15, 0.3, 0.5, 1}, .chances = sure},
                          .ranks = ranks()},
      {.name = "Pilotin", .rank = 2, .level = 15, .shards = 500,
                          .bridge = {.name = "Ziel", .text = "+{0:#} Schutz.", .modifier = 94006, .operation = 1,
                                     .target = 1, .conditions = {17, 97008},
                                     .values = {5000, 15000, 100000}, .chances = sure},
                          .ranks = ranks()},
      {.name = "Funkerin", .rank = 2,
                          .bridge = {.name = "Zellen", .text = "+{0:#} Kondensatoren.", .modifier = 94005,
                                     .operation = 1, .target = 1, .conditions = {17, 97008},
                                     .values = {750, 1000, 1250}, .chances = sure},
                          .ranks = ranks()},
      {.name = "Staffelführer", .rank = 0,
                          .bridge = {.name = "Wild", .text = "+{0:#} Kondensatoren gegen Geschwader.",
                                     .modifier = 94005, .operation = 1, .target = 1, .conditions = {17, 97005},
                                     .values = {35000},
                                     .chances = sure},
                          .ranks = ranks()},
      {.name = "Bergmann", .rank = 0,
                          .bridge = {.name = "Abbau", .text = "+{0:#,# %} Abbau.", .modifier = 105, .operation = 3,
                                     .target = 1, .values = {0.5}, .chances = sure},
                          .below = {.name = "Glut", .text = "{1:#,# %}-Chance auf Brennen.", .modifier = 18,
                                    .operation = 3, .target = 6, .conditions = {27}, .values = {1}, .chances = {0.3}},
                          .ranks = ranks()},
  };
  battle_summary::Summary battle;
  battle.sides  = {Side{.name = "A", .result = "NIEDERLAGE", .ship = "S", .hull = 1000},
                   Side{.name = "B", .level = "75", .ship = "T", .hull = 1000, .hull_left = 56}};
  battle.rounds = 9;
  battle.time   = "22.12.2026 08:43:42";
  battle.hull_out                = 880;
  battle.hull_by_round           = {110, 110, 110, 110, 110, 110, 110, 110};
  battle.table_dealt.standard    = {1600, 0, 0};
  battle.table_dealt.infusion    = {880, 880, 0};
  battle.table_taken.polaron     = {100, 29, 0};
  battle.table_taken.decays      = 1;
  battle.table_taken.decay_round = 9;
  battle.bridge                  = {{"Kapitän", "Kraft", "Fokus"}, {"Ingenieur", "Impuls", ""},
                                    {"Pilotin", "Ziel", ""}};
  battle.below_deck              = {"Bergmann"};
  battle.fired                   = {{"Kapitän", "Kraft", "50000", 1}, {"Ingenieur", "Impuls", "0,1", 1},
                                    {"Kapitän", "Fokus", "1", 1}, {"Pilotin", "Ziel", "100000", 1},
                                    {"Bergmann", "Glut", "1", 8}};

  const auto crew = Assess(battle, roster);
  // The captain's maneuver and bridge ability both fight: each has a line of its own.
  Check(crew.members.size() == 5 && crew.members[0].name == "Kapitän (Captain-Manöver)"
            && crew.members[0].effect == "+100 % Schutz"
            && crew.members[0].verdict == "Schutz war nicht knapp: 2,9 % Hüllenschaden"
            && crew.members[1].name == "Kapitän (Brücke)"
            && crew.members[1].effect == "+50.000 Kondensatoren"
            && crew.members[1].verdict == "entscheidend, Rang 3 von 5"
            && crew.members[2].verdict == "verstärkt die Infusion, Rang 1 von 5"
            && crew.members[3].verdict == "Schutz war nicht knapp: 2,9 % Hüllenschaden"
            && crew.members[4].name == "Bergmann (unter Deck)" && crew.members[4].effect == "30 %-Chance auf Brennen"
            && crew.members[4].verdict == "hilft: rund 6,4 % der Gegnerhülle"
            && crew.members[4].certainty == Certainty::kEstimated,
        "what each officer did");
  const auto plan = [&](const Crew& of, std::string_view change) {
    const auto found = std::ranges::find(of.plans, change, &Plan::change);
    return found != of.plans.end() ? *found : Plan{};
  };
  Check(std::abs(crew.infusion - 55) < 0.01 && std::abs(crew.needed - 58.5) < 0.01, "the infusion now and needed");
  const auto third = plan(crew, "Ingenieur auf Rang 3");
  Check(&crew.plans.front() == Best(crew) && crew.plans.front().change == third.change
            && std::abs(third.infusion - 65) < 0.01 && third.outcome == Outcome::kMostly
            && third.certainty == Certainty::kCalculated && third.verdict == "reicht meist, Sieg etwa in Runde 8"
            && third.cost == "Splitter vorhanden · 3.000 Lorbeeren, es fehlen\xC2\xA0" "2.550",
        "the cheapest rank that wins comes first, with the costs of both ranks");
  const auto fourth = plan(crew, "Kapitän auf Rang 4");
  Check(std::abs(fourth.infusion - 99) < 0.01 && fourth.outcome == Outcome::kEnough && fourth.shards == 128
            && fourth.cost.starts_with("128 Splitter fehlen · "),
        "another officer's rank with the shards missing");
  Check(plan(crew, "Ingenieur auf Rang 2").outcome == Outcome::kNotEnough
            && plan(crew, "Ingenieur auf Rang 2").verdict == "reicht nicht",
        "a rank that does not win says so");
  const auto swap = plan(crew, "Funkerin statt Pilotin");
  Check(std::abs(swap.infusion - 56.375) < 0.01 && swap.cost == "sofort möglich, Polaron-Schutz entfällt",
        "an own officer who works on this enemy");
  Check(crew.notes.size() == 1 && crew.notes[0].starts_with("Nicht einwechseln: Staffelführer."),
        "an officer whose infusion does not work on this enemy");

  // A far stronger enemy takes both.
  auto strong               = battle;
  strong.hull_out           = 200;
  strong.sides[1].hull_left = 750;
  for (auto& hull : strong.hull_by_round)
    hull = 25;
  const auto both = Assess(strong, roster);
  Check(both.plans.front().change == "Kapitän auf Rang 5 + Ingenieur auf Rang 5"
            && std::abs(both.plans.front().infusion - 300) < 0.01 && both.plans.front().shards == 928 + 1004,
        "two officers' ranks together");

  // Something else adds to the infusion: the plans go by the share measured and are estimated.
  auto more                      = battle;
  more.table_dealt.infusion.raw  = 960;
  const auto estimated           = Assess(more, roster);
  Check(estimated.plans.front().certainty == Certainty::kEstimated
            && std::abs(plan(estimated, "Ingenieur auf Rang 3").infusion - 60.0 * 65 / 55) < 0.01,
        "infusion the crew does not explain");

  // Promoted since the battle, nothing known of the crew, and won.
  auto promoted    = roster;
  promoted[1].rank = 2;
  const auto now   = Assess(battle, promoted);
  Check(std::abs(now.infusion - 65) < 0.01 && now.notes[0].starts_with("Seit diesem Kampf hast du befördert"),
        "ranks gained since the battle");
  const auto unknown = Assess(battle, {});
  Check(!unknown.known && unknown.plans.empty() && !Best(unknown)
            && unknown.members[0].verdict == "nicht in deinen Offiziersdaten gefunden",
        "officers not among the player's");
  auto won               = battle;
  won.sides[0].hull_left = 900;
  won.sides[1].hull_left = 0;
  Check(Assess(won, roster).plans.empty() && Assess(won, roster).notes.empty(), "a win needs no change");

  // Destroyed by polaron damage without infusion: protection against that damage, never armor.
  auto lost                        = battle;
  lost.table_taken.decays          = 0;
  lost.table_dealt                 = {};
  lost.table_dealt.standard        = {1600, 880, 0};
  lost.table_taken.polaron         = {5000, 1000, 0};
  auto helpers                     = roster;
  helpers.push_back({.name = "Panzer", .rank = 0, .bridge = {.name = "P", .text = "P", .modifier = 12, .target = 1,
                                                              .values = {5}, .chances = sure}});
  helpers.push_back({.name = "Arzt", .rank = 0, .below = {.name = "H", .text = "+{0:#,# %} Hülle.", .modifier = 61,
                                                          .operation = 3, .target = 1, .values = {0.5}, .chances = sure}});
  helpers.push_back({.name = "Fremde", .rank = 0, .bridge = {.name = "F", .text = "F", .modifier = 10, .target = 1,
                                                              .conditions = {28}, .values = {9}, .chances = sure}});
  helpers.push_back({.name = "Kanonier", .rank = 0, .bridge = {.name = "K", .text = "+{0:#,# %} Krit.", .modifier = 10,
                                                                .target = 1, .conditions = {27}, .values = {0.2},
                                                                .chances = sure}});
  auto help = Assess(lost, helpers);
  battle_holodeck::Help(lost, {.officers = helpers}, help);
  Check(help.needed == 0 && help.candidates.size() == 1 && help.candidates[0].name == "Arzt (unter Deck)"
            && help.candidates[0].effect == "+50 % Hülle" && help.candidates[0].verdict == "bis zu +50 % Schutz"
            && help.candidates[0].certainty == Certainty::kEstimated,
        "own officers against what hurt: no infusion where none arrived, no critical hits, no armor");

  // The window: the tabs come first among its boxes, and everything has room.
  for (const auto& [summary, of] : {std::pair(battle, crew), std::pair(strong, both), std::pair(lost, help)})
    for (const auto tab : {battle_advisor::Tab::kDiagnosis, battle_advisor::Tab::kCrew}) {
      const auto view = battle_advisor::Window(summary, battle_advisor::Diagnose(summary, &of), &of, tab, nullptr, true);
      Check(view.boxes.size() > 2 && view.boxes[0].width == 200 && view.boxes[1].width == 200
                && view.boxes[static_cast<size_t>(tab)].color == "#21457A",
            "the tabs");
      for (const auto& text : view.texts)
        Check(text.y + text.height <= view.height && (text.after >= 0 || text.x + text.width <= view.width + 0.01f),
              "every text is in the window");
    }
  // The holodeck: the same battle with another crew, other ranks or a better ship.
  namespace holodeck = battle_holodeck;
  battle.sides[0].ship       = "S";
  battle.sides[0].ship_level = 25;
  Player owner{roster, {{.name = "S", .level = 25, .tier = 5,
                         .weapons = {{.warm_up = 1, .cool_down = 1, .steps = {{5, 100}, {6, 110}, {7, 120}}}}}}};
  owner.officers.push_back({.name = "Schütze", .rank = 1,
                            .bridge = {.name = "Feuer", .text = "+{0:#,# %} Waffenschaden.", .modifier = 2,
                                       .operation = 3, .target = 1, .values = {0.1, 0.2}, .chances = sure},
                            .ranks = ranks()});
  owner.officers.push_back({.name = "Fähnrich", .shards = 40,
                            .bridge = {.name = "Laser", .text = "+{0:#,# %} Waffenschaden.", .modifier = 2,
                                       .operation = 3, .target = 1, .values = {0.1}, .chances = sure},
                            .ranks = ranks()});
  const auto begun = holodeck::Begin(battle, owner);
  const auto start = holodeck::Prepare(battle, owner, begun);
  Check(start.closed.empty() && start.seats[0].name == "Kapitän" && start.seats[1].step == "Rang 1"
            && !start.seats[1].lower && start.seats[1].higher && start.ship.step == "Stufe 5" && !start.ship.lower
            && std::abs(start.result.damage - 1) < 1e-9 && start.result.outcome == Outcome::kNotEnough
            && start.result.price.empty() && start.result.given_up.empty()
            && start.result.certainty == Certainty::kCalculated,
        "the holodeck begins with the battle's crew");
  Check(start.offers.officers.size() == 3 && start.offers.officers[0].name == "Funkerin"
            && start.offers.officers[0].damage == "102,5 %" && start.offers.officers[1].name == "Pilotin"
            && start.offers.officers[1].aboard && start.offers.officers[2].name == "Schütze"
            && start.offers.officers[2].damage == "höchstens +20 %"
            && start.offers.officers[2].outcome == Outcome::kClose,
        "without a search, those who help: the sure ones first");
  const auto press = [&](holodeck::Program& program, int32_t action) {
    holodeck::Click(battle, owner, holodeck::Suggest(battle, owner, program), action, program);
    return holodeck::Simulate(battle, owner, program);
  };
  auto tried = begun;
  press(tried, holodeck::kRankUp + 1);
  auto result = press(tried, holodeck::kRankUp + 1);
  Check(tried.seats[1].rank == 2 && std::abs(result.damage - 65.0 / 55) < 1e-9 && result.outcome == Outcome::kMostly
            && result.certainty == Certainty::kCalculated
            && result.price == "Ingenieur auf Rang 3: Splitter vorhanden · 3.000 Lorbeeren, es fehlen\xC2\xA0" "2.550",
        "higher ranks, the same as the plan's");
  result = press(tried, holodeck::kTake);
  Check(tried.seats[2].officer == "Funkerin" && std::abs(result.damage - 51.25 * 1.3 / 55) < 1e-9
            && result.certainty == Certainty::kEstimated && result.given_up == "+100.000 Schutz (Pilotin)"
            && result.verdict.starts_with("reicht meist"),
        "another officer is an estimate, and names what goes");
  result = press(tried, holodeck::kTierUp);
  Check(tried.tier == 6 && std::abs(result.damage - 51.25 * 1.3 / 55 * 1.1) < 1e-9
            && result.price.starts_with("alle Teile auf Stufe 6 · "),
        "a further upgraded ship");
  press(tried, holodeck::kTierUp);
  press(tried, holodeck::kTierUp);
  Check(tried.tier == 7, "no tier above the last");
  press(tried, holodeck::kTierDown);
  press(tried, holodeck::kTierDown);
  Check(tried.tier == 0 && (press(tried, holodeck::kTierDown), tried.tier == 0), "back to the ship as it is");
  press(tried, holodeck::kReset);
  Check(tried == begun, "the program ends");
  press(tried, holodeck::kRankDown + 1);
  Check(tried == begun, "no rank below the player's");

  // The search, and officers it cannot calculate or who are elsewhere.
  tried.search      = "schütze";
  auto found        = holodeck::Suggest(battle, owner, tried);
  Check(found.officers.size() == 1 && found.officers[0].damage == "höchstens +20 %", "an officer by name");
  result = press(tried, holodeck::kTake);
  Check(result.outcome == Outcome::kClose && result.verdict == "könnte reichen" && result.damage_at_most
            && std::abs(result.damage - 1.2) < 1e-9 && result.certainty == Certainty::kEstimated
            && result.counted.starts_with("+20 % Waffenschaden (Schütze): höchstens +20 %") && !result.note.empty(),
        "what is only possible is never enough, and says so while the bonuses are not there");
  tried.search = "ing";
  found        = holodeck::Suggest(battle, owner, tried);
  Check(found.officers.size() == 1 && found.officers[0].dim && found.officers[0].damage == "auf Platz 2",
        "an officer on the bridge already");
  Check((press(tried, holodeck::kTake), tried.seats[2].officer == "Schütze"), "nobody sits on two seats");
  tried.search = "staffel";
  Check(holodeck::Suggest(battle, owner, tried).officers[0].damage == "nur gegen Geschwader", "useless here");
  tried.search = "bergmann";
  Check(holodeck::Suggest(battle, owner, tried).officers[0].damage == "wirkt nicht im Kampf", "no use in battle");
  tried.search = "nrich";
  Check(holodeck::Suggest(battle, owner, tried).officers[0].locked, "an officer the player does not have");
  result = press(tried, holodeck::kTake);
  Check(result.price == "Fähnrich auf Rang 1: 60 Splitter fehlen · Material vorhanden", "and what they cost");
  press(tried, holodeck::kClear);
  Check(tried.search.empty(), "the search is cleared");

  // The player's own bonuses make an officer's share smaller; only those that surely worked count.
  auto strong_owner          = owner;
  strong_owner.bonuses_known = true;
  strong_owner.bonuses       = {{.modifier = 2, .operation = 3, .target = 1, .trigger = 24, .value = 7},
                                {.modifier = 2, .operation = 3, .target = 1, .trigger = 25, .conditions = {27},
                                 .value = 2},
                                {.modifier = 2, .operation = 3, .target = 1, .trigger = 25, .conditions = {28},
                                 .value = 90},
                                {.modifier = 2, .operation = 3, .target = 1, .trigger = 25, .battle_types = {0, 4},
                                 .value = 90}};
  auto shooter               = begun;
  shooter.seats[2]           = {"Schütze", 1};
  result                     = holodeck::Simulate(battle, strong_owner, shooter);
  Check(std::abs(result.damage - 1.02) < 1e-9 && result.verdict == "reicht nicht"
            && result.note.starts_with("Nicht eingerechnet: ") && !result.note.contains("Boni")
            && result.counted.ends_with("du hast schon mindestens +900 % Waffenschaden"),
        "weapon damage adds to the bonuses there are");
  auto reported                       = battle;
  reported.sides[0].stats.damage      = 100 * 20 * (1 + 0.5 * 2);
  reported.sides[0].stats.crit_chance = 0.5;
  reported.sides[0].stats.crit_damage = 2;
  result                              = holodeck::Simulate(reported, strong_owner, shooter);
  Check(std::abs(result.damage - (1 + 0.2 / 22)) < 1e-9, "the report's damage tells the bonuses at the launch");

  // Protection that was tight: what is lost of it in numbers, and no promise without it otherwise. Won battles have
  // nothing to try.
  auto tight                = battle;
  tight.table_taken.decays  = 0;
  tight.table_taken.polaron = {5000, 900, 0};
  auto risky                = begun;
  risky.seats[1].rank       = 4;
  risky.seats[2]            = {"Funkerin", 2};
  result                    = holodeck::Simulate(tight, owner, risky);
  // 0.18 of the damage got through: 227,778 of mitigation, of which the officer's 100,000 raised by 20 % go.
  Check(std::abs(result.protection - 0.18 * (1 + (227777.78 - 120000) / 50000)) < 1e-4
            && std::abs(result.protection_needed - result.needed / result.damage) < 1e-9
            && result.outcome == Outcome::kNotEnough
            && result.verdict == "reicht nicht, weil dein Schutz zu stark sinkt",
        "giving up protection that was needed");
  auto shy                 = owner;
  shy.officers[2].bridge.modifier  = 2;
  shy.officers[2].bridge.operation = 4;
  shy.officers[2].bridge.target    = 6;
  result                   = holodeck::Simulate(tight, shy, risky);
  Check(result.outcome == Outcome::kClose && result.verdict.ends_with(", wenn dein Schutz hält"),
        "giving up protection without a number");
  auto plain_hits           = battle;
  plain_hits.table_dealt    = {};
  plain_hits.table_dealt.standard = {1600, 880, 0};
  auto other                = begun;
  other.tier                = 7;
  Check(std::abs(holodeck::Simulate(plain_hits, owner, other).damage - 1.2) < 1e-9, "the ship counts in every battle");
  other.seats[2] = {"Schütze", 1};
  Check(std::abs(holodeck::Simulate(plain_hits, owner, other).damage - 1.44) < 1e-9, "and so does the crew");

  // A battle that was won: ten rounds of the same damage, in which every round repaired most of the round before.
  auto victory                    = plain_hits;
  victory.rounds                  = 10;
  victory.hull_by_round           = std::vector<double>(10, 100);
  victory.hull_out                = 1000;
  victory.hull_in                 = 500;
  victory.table_taken             = {};
  victory.table_taken.standard    = {1000, 500, 0};
  victory.sides[0].hull           = 1000;
  victory.sides[0].hull_left      = 900;
  victory.sides[1].hull           = 1000;
  victory.sides[1].hull_left      = 0;
  auto winner                     = owner;
  winner.ships[0].full_hull       = 2000;
  winner.officers.push_back({.name = "Mechaniker", .rank = 0,
                             .bridge = {.name = "Flicken", .text = "Repariert {0:#,# %}.", .modifier = 225,
                                        .operation = 3, .target = 1, .values = {0.1}, .chances = sure},
                             .ranks = ranks()});
  const auto as_won = holodeck::Simulate(victory, winner, begun);
  Check(holodeck::Prepare(victory, winner, begun).closed.empty() && as_won.won && as_won.loss == 100
            && as_won.rounds == 10 && as_won.outcome == Outcome::kClose
            && as_won.verdict == "Gleich gut: 20 Kämpfe je Hülle in 10 Runden",
        "a won battle as it was: how often a full hull lasts");
  auto cheaper     = begun;
  cheaper.seats[2] = {"Mechaniker", 0};
  result           = holodeck::Simulate(victory, winner, cheaper);
  // Of 50 a round 8/9 were repaired, then 0.1 more: 50 * (10 - 9 * 0.98889) is lost.
  Check(std::abs(result.loss - 55) < 1e-6 && result.rounds == 10 && result.outcome == Outcome::kClose
            && result.verdict == "Könnte besser sein: bis zu 36 statt 20 Kämpfe je Hülle"
            && result.certainty == Certainty::kEstimated && result.note.starts_with("Nicht eingerechnet: "),
        "more repairs make it cheaper, but another officer brings other values of their own");
  auto vacant              = victory;
  vacant.bridge[2].officer = "";
  auto joined              = holodeck::Begin(vacant, winner);
  joined.seats[2]          = {"Mechaniker", 0};
  result                   = holodeck::Simulate(vacant, winner, joined);
  Check(result.outcome == Outcome::kEnough && result.verdict == "Besser: bis zu 36 statt 20 Kämpfe je Hülle"
            && !result.note.contains("Nicht eingerechnet"),
        "one more on a free seat takes nothing away");
  cheaper.seats[2] = {"Schütze", 1};
  result           = holodeck::Simulate(victory, winner, cheaper);
  Check(result.rounds == 9 && std::abs(result.loss - 850.0 / 9) < 1e-6
            && result.verdict == "Könnte besser sein: bis zu 21 statt 20 Kämpfe je Hülle, in 9 statt 10 Runden"
            && result.outcome == Outcome::kClose,
        "a shorter battle costs less, but only if all of it comes true");
  // The next tier: the same ten rounds for 1.05 times the damage, on a hull a quarter larger.
  auto dockyard              = winner;
  dockyard.ships[0].weapons[0].steps[1].damage = 105;
  dockyard.ships[0].parts    = {{.steps = {{.tier = 5, .hull = 400}, {.tier = 6, .hull = 500}}}};
  auto larger                = begun;
  larger.tier                = 6;
  result                     = holodeck::Simulate(victory, dockyard, larger);
  Check(result.loss == 100 && result.protection == 1.25
            && result.verdict == "Besser: 25 statt 20 Kämpfe je Hülle",
        "a larger hull lasts for more battles");
  Crew docked;
  holodeck::Improve(victory, dockyard, docked);
  Check(std::ranges::any_of(docked.win->better, [](const auto& row) {
          return row.change == "Alle Teile auf Stufe 6" && row.effect == "+5 % Schaden, +25 % Schutz"
                 && std::abs(row.fights - 25) < 1e-9;
        }),
        "and is named for a won battle");
  auto repaired               = victory;
  repaired.bridge[2].officer  = "Mechaniker";
  const auto with_mechanic    = holodeck::Begin(repaired, winner);
  auto       without_mechanic = with_mechanic;
  without_mechanic.seats[2]   = {};
  result                      = holodeck::Simulate(repaired, winner, without_mechanic);
  Check(result.outcome == Outcome::kNotEnough && result.verdict == "Schlechter: nur 13 statt 20 Kämpfe je Hülle",
        "fewer repairs");
  const auto offered = holodeck::Suggest(victory, winner, begun).officers;
  Check(offered[1].name == "Mechaniker" && offered[1].damage == "bis zu 36 Kämpfe",
        "after the one on the seat the best officer first");
  // The officers' own attack, defense and health: together 210 of each, doubled by the player's boosts, reach the second
  // step on this ship.
  auto valued             = winner;
  valued.ships[0].hull    = 1;
  valued.ships[0].core    = {{{10, 10}, {10, 10}, {10, 10}}};
  valued.ships[0].parts   = {{.steps = {{.tier = 5, .hull = 100, .shield = 100, .dodge = 10}}}};
  valued.core_least       = {1, 1, 1};
  valued.core_most        = {1, 1, 1};
  valued.core_steps.fill({{20, 0.1}, {40, 0.2}, {60, 0.3}});
  for (size_t i = 0; i < valued.officers.size(); ++i) {
    valued.officers[i].id     = static_cast<int64_t>(i) + 1;
    valued.officers[i].values = {50, 50, 50};
  }
  auto& newcomer                    = *std::ranges::find(valued.officers, "Mechaniker", &Officer::name);
  auto& below                       = *std::ranges::find(valued.officers, "Schütze", &Officer::name);
  below.values                      = {60, 60, 60};
  auto counted                      = victory;
  counted.sides[0].stats.hull       = 1000;
  counted.sides[0].stats.shield     = 1000;
  counted.sides[0].stats.dodge      = 100;
  counted.sides[0].stats.officers   = {2, 2, 2};
  counted.aboard                    = {below.id};
  for (const auto& seat : counted.bridge)
    counted.aboard.push_back(battle_crew::detail::Find(valued.officers, seat.officer)->id);
  const auto with_values = [&](battle_crew::CoreStats values) {
    newcomer.values = values;
    auto program    = holodeck::Begin(counted, valued);
    program.seats[2] = {"Mechaniker", 0};
    return holodeck::Simulate(counted, valued, program);
  };
  result = with_values({50, 50, 50});
  Check(result.outcome == Outcome::kEnough && result.verdict == "Besser: bis zu 36 statt 20 Kämpfe je Hülle"
            && !result.note.contains("Nicht eingerechnet") && !result.given_up.contains("bonus"),
        "officers whose own values reach the same bonuses");
  result = with_values({30, 30, 30});
  Check(result.given_up.contains("Angriffsbonus sinkt von 200 % auf 100 %: höchstens -33,4 % Schaden")
            && result.given_up.contains("Verteidigungsbonus sinkt von 200 % auf 100 %: -10 % Ausweichen")
            && result.given_up.contains("Gesundheitsbonus sinkt von 200 % auf 100 %: -10 % Hülle, -10 % Schild")
            && std::abs(result.damage - 2.0 / 3) < 1e-9 && result.rounds == 15,
        "officers whose own values reach less");
  result = with_values({200, 50, 200});
  Check(result.counted.starts_with("Angriffsbonus steigt von 200 % auf 300 %: höchstens +33,3 % Schaden · "
                                   "Gesundheitsbonus steigt von 200 % auf 300 %: +10 % Hülle, +10 % Schild · ")
            && std::abs(result.damage - 4.0 / 3) < 1e-9 && result.damage_at_most && result.outcome == Outcome::kEnough,
        "officers whose own values reach more");
  // Someone from below deck takes the seat: their values were there already, and those of the officer they replace go.
  auto raised     = holodeck::Begin(counted, valued);
  raised.seats[2] = {"Schütze", 1};
  Check(holodeck::Simulate(counted, valued, raised).given_up.contains("Gesundheitsbonus sinkt von 200 % auf 100 %"),
        "an officer from below deck does not count twice");
  // One who does nothing in a battle helps by their values alone.
  const auto healed = newcomer.bridge;
  newcomer.bridge   = {.name = "Abbau", .text = "+{0:#,# %} Abbau.", .modifier = 23, .target = 1, .values = {1}};
  Crew by_values;
  holodeck::Improve(counted, valued, by_values);
  Check(by_values.win->values && std::ranges::any_of(by_values.win->better, [](const auto& row) {
          return row.change.starts_with("Mechaniker statt ") && row.sure
                 && row.effect.starts_with("Angriffsbonus steigt von 200 % auf 300 %");
        }),
        "an officer of no use in battle, but with better values");
  raised        = holodeck::Begin(counted, valued);
  raised.chosen = 2;
  raised.search = "mechaniker";
  Check(holodeck::Suggest(counted, valued, raised).officers[0].calculated, "and the holodeck has a number for them");
  newcomer.bridge = healed;
  // What the officers of today do not explain stays open: another bonus in the report, someone who is not known, or
  // boosts that may have run out.
  counted.sides[0].stats.officers[0] = 1;
  result                             = with_values({50, 50, 50});
  Check(result.outcome == Outcome::kClose && result.note.starts_with("Nicht eingerechnet: "),
        "a bonus the officers of today do not explain");
  counted.sides[0].stats.officers[0] = 2;
  counted.aboard.push_back(999);
  Check(with_values({50, 50, 50}).note.starts_with("Nicht eingerechnet: "), "someone aboard who is not known");
  counted.aboard.pop_back();
  valued.core_most = {2, 1, 1};
  Check(with_values({50, 50, 50}).note.starts_with("Nicht eingerechnet: "), "boosts that may have run out");

  auto unhurt               = victory;
  unhurt.hull_in            = 0;
  unhurt.sides[0].hull_left = 1000;
  unhurt.table_taken        = {};
  Check(holodeck::Simulate(unhurt, winner, begun).verdict == "Gleich gut: über 1.000 Kämpfe je Hülle in 10 Runden"
            && holodeck::Simulate(unhurt, winner, cheaper).verdict
                   == "Könnte besser sein: gleich viele Kämpfe je Hülle, vielleicht in 9 statt 10 Runden",
        "without a scratch only the rounds count");

  // Two reports of the same battle, their numbers made neutral: with an officer who restores 30 % of the shield every
  // round the shield held, and with another on the seat it broke in the seventh round.
  using Taken         = std::vector<std::vector<std::pair<double, double>>>;
  const auto recorded = [&](double hull, double hull_left, double shield, double shield_left, std::vector<double> dealt,
                            const Taken& taken) {
    Summary of;
    of.sides  = {{.result = "SIEG", .ship = "ALPHA", .hull = hull, .hull_left = hull_left, .hull_full = 1050,
                  .shield = shield, .shield_left = shield_left, .ship_level = 25, .stats = {.crit_damage = 18.68}},
                 {.result = "NIEDERLAGE", .ship = "Kreuzer", .hull = 1000}};
    of.rounds = static_cast<int32_t>(taken.size());
    of.bridge = {{"Captain", ""}, {"Zweiter", ""}, {}};
    for (const auto damage : dealt)
      of.hull_out += damage;
    of.hull_by_round        = std::move(dealt);
    of.table_dealt.standard = {of.hull_out, of.hull_out, 0};
    of.hits_out = of.crits_out = 46;
    for (size_t i = 0; i < taken.size(); ++i)
      for (const auto& [on_hull, on_shield] : taken[i]) {
        of.hits_taken.push_back({static_cast<int32_t>(i) + 1, on_hull, on_shield});
        of.hull_in += on_hull;
        of.shield_in += on_shield;
        ++of.hits_in;
      }
    of.table_taken.isolytic = {of.hull_in + of.shield_in, of.hull_in, of.shield_in};
    return of;
  };
  // clang-format off
  auto held_up = recorded(489.35, 475.64, 6100, 3576.51,
      {32.83, 45.49, 69.55, 61.12, 56.01, 65.97, 61.99, 62.83, 59.66, 61.46, 61.34, 67.14, 59.06, 60.38,
       58.47, 63.86, 60.54},
      {{{1.79, 8.44}, {1.76, 8.28}, {1.73, 8.14}, {1.7, 8.02}, {0, 8.79}, {0, 9.54}, {0, 10.19}, {0, 9.45}, {0,
       9.87}, {0, 10.01}, {0, 10.21}, {0, 10.11}}, {{1.64, 7.73}, {1.58, 7.45}, {1.66, 7.83}, {1.54, 7.26}, {0,
       10.11}, {0, 8.81}, {0, 10}, {0, 9.67}, {0, 8.95}, {0, 9.9}, {0, 9.77}, {0, 9.09}, {0, 47.56}, {0,
       51.64}}, {{1.8, 7.18}, {1.79, 7.15}, {1.96, 7.86}, {1.78, 7.1}, {0, 9.56}, {0, 10.17}, {0, 8.94}, {0,
       9.87}, {0, 10.09}, {0, 9.7}, {0, 8.85}, {0, 9.21}}, {{2.01, 8.03}, {1.78, 7.13}, {1.86, 7.44}, {1.89,
       7.57}, {0, 9.46}, {0, 8.94}, {0, 10.09}, {0, 10.01}, {0, 9.45}, {0, 9.82}, {0, 9.22}, {0, 9.19}, {0,
       50.88}, {0, 45.18}}, {{1.77, 7.08}, {2, 8.01}, {1.97, 7.87}, {1.78, 7.1}, {0, 9.13}, {0, 9.64}, {0,
       9.91}, {0, 9.15}, {0, 8.84}, {0, 9.74}, {0, 10.01}, {0, 9.93}}, {{1.85, 7.41}, {1.91, 7.65}, {1.96,
       7.86}, {1.81, 7.23}, {0, 8.87}, {0, 9.14}, {0, 9.01}, {0, 8.86}, {0, 10.1}, {0, 9.78}, {0, 9.32}, {0,
       10.26}, {0, 45.58}, {0, 48.95}}, {{1.83, 7.34}, {1.97, 7.87}, {2.02, 8.08}, {1.84, 7.36}, {0, 9.62}, {0,
       9.74}, {0, 9.29}, {0, 9.64}, {0, 9.31}, {0, 8.79}, {0, 9.74}, {0, 10.24}}, {{1.8, 7.19}, {1.84, 7.36},
       {1.84, 7.35}, {2.03, 8.13}, {0, 9.59}, {0, 9.85}, {0, 10.22}, {0, 9}, {0, 10}, {0, 9.63}, {0, 10.03}, {0,
       9.83}, {0, 50.11}, {0, 50.23}}, {{1.88, 7.53}, {2.04, 8.15}, {1.8, 7.2}, {1.96, 7.86}, {0, 10.25}, {0,
       9.4}, {0, 9.94}, {0, 10.14}, {0, 9.41}, {0, 9.14}, {0, 9.37}, {0, 9.58}}, {{2.01, 8.06}, {2.05, 8.18},
       {1.89, 7.56}, {1.89, 7.56}, {0, 9.56}, {0, 9.7}, {0, 9.19}, {0, 9.34}, {0, 9.62}, {0, 8.85}, {0, 10.01},
       {0, 9.62}, {0, 45.16}, {0, 52.71}}, {{1.76, 7.03}, {1.79, 7.17}, {1.8, 7.19}, {1.95, 7.81}, {0, 9.62},
       {0, 9.81}, {0, 10.03}, {0, 9.6}, {0, 9.64}, {0, 9.61}, {0, 10.08}, {0, 9.56}}, {{1.94, 7.78}, {1.78,
       7.1}, {1.93, 7.73}, {1.96, 7.85}, {0, 9.68}, {0, 10.22}, {0, 9.26}, {0, 9.3}, {0, 8.9}, {0, 9.63}, {0,
       9.45}, {0, 8.95}, {0, 46.45}, {0, 52.44}}, {{2.06, 8.23}, {1.9, 7.6}, {1.78, 7.12}, {1.92, 7.69}, {0,
       9.48}, {0, 9.25}, {0, 9.92}, {0, 9.9}, {0, 9.91}, {0, 8.89}, {0, 9.91}, {0, 9.29}}, {{1.96, 7.84}, {1.97,
       7.87}, {2.06, 8.23}, {1.9, 7.59}, {0, 9.41}, {0, 10.21}, {0, 9.3}, {0, 9}, {0, 9.83}, {0, 9.72}, {0,
       8.88}, {0, 8.92}, {0, 46.1}, {0, 45.56}}, {{1.97, 7.87}, {2.03, 8.1}, {1.96, 7.84}, {1.77, 7.07}, {0,
       9.13}, {0, 9.38}, {0, 9.64}, {0, 10.27}, {0, 9.98}, {0, 9.25}, {0, 10.01}, {0, 9.22}}, {{1.82, 7.27},
       {1.79, 7.16}, {2.02, 8.07}, {1.82, 7.27}, {0, 9.77}, {0, 8.79}, {0, 9.93}, {0, 9.39}, {0, 9.12}, {0,
       10.15}, {0, 10.26}, {0, 8.93}, {0, 49.44}, {0, 51.78}}, {{1.93, 7.73}, {1.94, 7.75}, {1.99, 7.96}, {1.86,
       7.45}}});
  auto broke = recorded(1050.07, 932.61, 1000, 0,
      {33.38, 50.2, 67.93, 63.38, 67.53, 62.42, 59.6, 60.59, 58.85, 65.85, 60.41, 59.44, 62.12, 61.6, 64.88,
       60.78, 56.93},
      {{{1.68, 7.94}, {1.75, 8.26}, {1.62, 7.62}, {1.75, 8.26}, {0, 9.6}, {0, 9.26}, {0, 9.67}, {0, 10.1}, {0,
       8.82}, {0, 10.11}, {0, 8.81}, {0, 10.02}}, {{1.7, 8.02}, {1.57, 7.39}, {1.65, 7.77}, {1.68, 7.93}, {0,
       9.04}, {0, 8.78}, {0, 9.31}, {0, 10.05}, {0, 9}, {0, 10.14}, {0, 9.28}, {0, 9.12}, {0, 49.57}, {0,
       51.41}}, {{1.94, 7.74}, {2, 8.01}, {1.97, 7.88}, {1.79, 7.17}, {0, 10.18}, {0, 9.82}, {0, 9.27}, {0,
       9.46}, {0, 10.25}, {0, 10.18}, {0, 9.43}, {0, 9.09}}, {{1.88, 7.51}, {1.97, 7.88}, {1.97, 7.89}, {1.87,
       7.49}, {0, 9.02}, {0, 10.18}, {0, 9.47}, {0, 9.84}, {0, 9.05}, {0, 8.77}, {0, 10.18}, {0, 9.78}, {0,
       47.75}, {0, 47.48}}, {{2.01, 8.03}, {2, 8.02}, {1.84, 7.35}, {2, 7.99}, {0, 9.27}, {0, 10.14}, {0, 10},
       {0, 9.68}, {0, 9}, {0, 8.92}, {0, 8.82}, {0, 9.99}}, {{1.98, 7.91}, {1.8, 7.21}, {1.87, 7.49}, {1.99,
       7.96}, {0, 8.97}, {0, 10.23}, {0, 10.16}, {0, 9.1}, {0, 9.98}, {0, 10.03}, {0, 9.27}, {0, 9.57}, {0,
       50.34}, {0, 49.06}}, {{2.04, 8.15}, {1.76, 7.03}, {1.95, 7.8}, {1.89, 7.57}, {0, 10.16}, {0, 10.14}, {0,
       9.2}, {9.99, 0}, {9.1, 0}, {9.11, 0}, {9.84, 0}, {8.94, 0}}, {{9.14, 0}, {10.24, 0}, {8.99, 0}, {9.88,
       0}, {9.78, 0}, {9.66, 0}, {10.2, 0}, {8.84, 0}, {10.18, 0}, {9.6, 0}, {10.14, 0}, {9.62, 0}, {50.09, 0},
       {48.85, 0}}, {{9.51, 0}, {8.78, 0}, {9.09, 0}, {10.05, 0}, {10.18, 0}, {8.92, 0}, {9.39, 0}, {10.16, 0},
       {9.5, 0}, {9.53, 0}, {9.16, 0}, {10.14, 0}}, {{10.09, 0}, {9.44, 0}, {8.93, 0}, {9.87, 0}, {9.79, 0},
       {9.14, 0}, {9.76, 0}, {9.95, 0}, {8.94, 0}, {9.95, 0}, {9.63, 0}, {9.21, 0}, {50.48, 0}, {45.76, 0}},
       {{8.92, 0}, {9.08, 0}, {10.22, 0}, {9.06, 0}, {9.31, 0}, {8.99, 0}, {8.77, 0}, {9.5, 0}, {8.95, 0},
       {9.69, 0}, {8.96, 0}, {9.53, 0}}, {{9.03, 0}, {10.15, 0}, {9.55, 0}, {9.82, 0}, {10.11, 0}, {9.57, 0},
       {9.13, 0}, {9.53, 0}, {9.8, 0}, {9.5, 0}, {9.37, 0}, {9.05, 0}, {47.3, 0}, {45.47, 0}}, {{10.25, 0},
       {8.98, 0}, {9.25, 0}, {9.99, 0}, {10.22, 0}, {8.92, 0}, {9.4, 0}, {9.79, 0}, {8.81, 0}, {9.27, 0}, {9.28,
       0}, {9.7, 0}}, {{9.53, 0}, {10.17, 0}, {9.43, 0}, {9.62, 0}, {9.93, 0}, {9.64, 0}, {9.99, 0}, {9.32, 0},
       {8.88, 0}, {8.79, 0}, {8.82, 0}, {9.82, 0}, {52.27, 0}, {47.09, 0}}, {{8.82, 0}, {9.08, 0}, {9.55, 0},
       {10.01, 0}, {9.06, 0}, {10.14, 0}, {9.7, 0}, {9.29, 0}, {10.23, 0}, {9.6, 0}, {8.78, 0}, {10.07, 0}},
       {{9.1, 0}, {8.86, 0}, {10.22, 0}, {9.57, 0}, {9.2, 0}, {9.67, 0}, {9.1, 0}, {10.25, 0}, {9.18, 0}, {9.64,
       0}, {10.04, 0}, {8.84, 0}, {52.18, 0}, {46.84, 0}}, {{9.27, 0}, {9.41, 0}, {9.06, 0}, {9.12, 0}}});
  // clang-format on
  Player shield_owner;
  shield_owner.bonuses_known = true;
  shield_owner.officers      = {
      {.name = "Captain", .rank = 0, .ranks = ranks()},
      {.name = "Zweiter", .rank = 0, .ranks = ranks()},
      {.name = "Schildflicker", .rank = 0,
       .bridge = {.name = "Schild", .text = "Stellt {0:#,# %} der Schild-TP wieder her.", .modifier = 16, .operation = 3,
                  .target = 1, .trigger = 18, .values = {0.3}, .chances = sure},
       .ranks = ranks()},
      {.name = "Kritiker", .rank = 0,
       .bridge = {.name = "Krit", .text = "+{0:#,# %} kritischer Schaden.", .modifier = 10, .operation = 3,
                  .target = 1, .trigger = 25, .values = {0.25}, .chances = sure},
       .ranks = ranks()}};
  held_up.bridge[2].officer = "Schildflicker";
  held_up.fired             = {{"Schildflicker", "Schild", "0,3", 17, {}}};
  for (int32_t round = 1; round <= 17; ++round)
    held_up.fired[0].rounds.push_back(round);
  broke.bridge[2].officer = "Kritiker";
  broke.fired             = {{"Kritiker", "Krit", "0,25", 1, {1}}};

  const auto shield_read = holodeck::detail::Read(held_up, shield_owner);
  Check(std::abs(shield_read.own_shield - 1000) < 0.1 && std::abs(shield_read.restored - 0.3) < 1e-9
            && shield_read.hits.size() == 17 && std::abs(shield_read.repair - 0.95) < 0.002
            && std::abs(holodeck::detail::Read(broke, shield_owner).own_shield - 1000) < 0.1,
        "the ship's own shield, whatever was restored of it");
  auto swapped     = holodeck::Begin(held_up, shield_owner);
  Check(holodeck::Simulate(held_up, shield_owner, swapped).verdict == "Gleich gut: 76 Kämpfe je Hülle in 17 Runden",
        "the battle as it was, fought again");
  swapped.seats[2] = {"Kritiker", 0};
  const auto without_shield = holodeck::Simulate(held_up, shield_owner, swapped);
  // The other report: 117.45 lost, 8.9 battles, broken in the seventh round, 17 rounds.
  Check(std::abs(without_shield.loss / (broke.sides[0].hull - broke.sides[0].hull_left) - 1) < 0.03
            && without_shield.rounds == 17 && without_shield.outcome == Outcome::kNotEnough
            && without_shield.verdict
                   == "Schlechter: nur 8,8 statt 76 Kämpfe je Hülle, dein Schild bricht in Runde 7",
        "without who restores the shield it breaks as it did");
  Check(without_shield.damage > 1.012 && without_shield.damage < 1.014,
        "critical damage adds to the critical damage there is");
  swapped                   = holodeck::Begin(broke, shield_owner);
  swapped.seats[2]          = {"Schildflicker", 0};
  const auto with_shield    = holodeck::Simulate(broke, shield_owner, swapped);
  Check(std::abs(with_shield.loss / (held_up.sides[0].hull - held_up.sides[0].hull_left) - 1) < 0.06
            && with_shield.outcome == Outcome::kClose
            && with_shield.verdict.starts_with("Könnte besser sein: bis zu ")
            && with_shield.verdict.ends_with(" statt 8,9 Kämpfe je Hülle, dein Schild hält"),
        "and with them it holds");
  swapped                = holodeck::Begin(held_up, shield_owner);
  swapped.chosen         = 2;
  const auto shield_list = holodeck::Suggest(held_up, shield_owner, swapped).officers;
  Check(!shield_list.empty() && shield_list[0].name == "Schildflicker" && shield_list[0].damage == "76 Kämpfe"
            && !shield_list[0].dim
            && std::ranges::none_of(shield_list, [](const auto& offer) { return offer.outcome == Outcome::kEnough; }),
        "nobody is offered as better who lets the shield break");
  auto shield_crew = Assess(held_up, shield_owner.officers, shield_owner.ships);
  holodeck::Improve(held_up, shield_owner, shield_crew);
  Check(shield_crew.win->better.empty() && shield_crew.members[2].verdict.starts_with("bringt 6")
            && shield_crew.members[2].verdict.ends_with(" Kämpfe je Hülle, hält deinen Schild oben"),
        "and the crew's page says what the officer was worth");
  // Hits that do not explain what the hull lost are not fought again.
  auto unexplained               = held_up;
  unexplained.sides[0].hull_left = 100;
  Check(holodeck::detail::Read(unexplained, shield_owner).hits.empty()
            && holodeck::Simulate(unexplained, shield_owner, [&] {
                 auto other     = holodeck::Begin(unexplained, shield_owner);
                 other.seats[2] = {"Kritiker", 0};
                 return other;
               }()).verdict.ends_with(", wenn der Schutz nicht fehlt"),
        "then what is lost is said without a number");

  // Hits turned to the shield: after the first of two weapons, 25 % by an officer below deck and 6 % by the captain's
  // maneuver. 20 % of a hit goes past the shield without them, so that nothing of the second weapon does.
  Player turner;
  turner.bonuses_known = true;
  turner.officers      = {
      {.name = "Lenker", .rank = 0,
       .maneuver = {.name = "Schilde hoch", .text = "+{0:#,# %} Schildabmilderung.", .modifier = 76, .operation = 1,
                    .target = 1, .trigger = 6, .values = {0.06}, .chances = sure, .rounds = 1},
       .bridge = {.name = "Salve", .text = "+{0:#,# %} Schaden.", .modifier = 2, .operation = 3, .target = 1,
                  .trigger = 25, .values = {0.5}, .chances = sure},
       .ranks = ranks()},
      {.name = "Umleiter", .rank = 0,
       .below = {.name = "Umleitung", .text = "+{0:#,# %} Schildabmilderung, kumulativ.", .modifier = 76,
                 .operation = 1, .target = 1, .trigger = 6, .values = {0.25}, .chances = sure, .rounds = 1},
       .ranks = ranks()},
      {.name = "Wall", .rank = 0,
       .maneuver = {.name = "Wall", .text = "+{0:#,# %} Schildabmilderung.", .modifier = 76, .operation = 1,
                    .target = 1, .trigger = 25, .values = {0.1}, .chances = sure},
       .ranks = ranks()}};
  auto turned = recorded(1000, 880, 5000, 3920, {100, 100, 800},
                         {{{20, 80}, {20, 80}, {0, 100}, {0, 100}}, {{20, 80}, {20, 80}, {0, 100}, {0, 100}},
                          {{20, 80}, {20, 80}, {0, 100}, {0, 100}}});
  for (size_t i = 0; i < turned.hits_taken.size(); ++i)
    turned.hits_taken[i].weapon = static_cast<int32_t>(i / 2);
  turned.sides[0].hull_full = 1000;
  turned.bridge             = {{"Lenker", "Salve", "Schilde hoch"}, {}, {}};
  turned.below_deck         = {"Umleiter"};
  turned.fired              = {{"Lenker", "Salve", "0,5", 1, {1}}, {"Lenker", "Schilde hoch", "0,06", 3, {1, 2, 3}},
                               {"Umleiter", "Umleitung", "0,25", 3, {1, 2, 3}}};
  const auto turned_read    = holodeck::detail::Read(turned, turner);
  Check(turned_read.turns_known && std::abs(turned_read.turned - 0.31) < 1e-9 && turned_read.hits.size() == 3,
        "what turned the hits to the shield");
  const auto turned_loss = [&](double more, double always) {
    return holodeck::detail::CostWith(turned_read, 1, 1, {.turned = more, .always = always}).loss;
  };
  Check(std::abs(turned_loss(0, 0) - 120) < 1e-6 && std::abs(turned_loss(-0.06, 0) - 120) < 1e-6
            && std::abs(turned_loss(-0.25, 0) - 204) < 1e-6 && std::abs(turned_loss(-0.31, 0) - 240) < 1e-6
            && std::abs(turned_loss(0, 0.1) - 60) < 1e-6,
        "the hits once more with other shares turned");
  auto turned_crew = Assess(turned, turner.officers, turner.ships);
  holodeck::Improve(turned, turner, turned_crew);
  Check(turned_crew.members.size() == 5 && turned_crew.members[0].name == "Lenker (Captain-Manöver)"
            && turned_crew.members[0].verdict == "bringt hier nichts: schon alles im Schild"
            && turned_crew.members[1].name == "Lenker (Brücke)"
            && turned_crew.members[1].verdict != turned_crew.members[0].verdict
            && turned_crew.members[4].verdict == "bringt 4 Kämpfe je Hülle",
        "each ability has a verdict of its own");
  auto walled     = holodeck::Begin(turned, turner);
  walled.seats[0] = {"Wall", 0};
  Check(holodeck::Simulate(turned, turner, walled).counted.contains("Wall als Captain): Schutz rund +100 %"),
        "a maneuver that always turns more");
  // One hit that does not fit: then it stays open.
  auto odd                = turned;
  odd.hits_taken[2]       = {.round = 1, .hull = 5, .shield = 95, .weapon = 1};
  odd.hull_in            += 5;
  odd.shield_in          -= 5;
  odd.sides[0].hull_left -= 5;
  odd.sides[0].shield_left += 5;
  auto odd_crew           = Assess(odd, turner.officers, turner.ships);
  holodeck::Improve(odd, turner, odd_crew);
  Check(!holodeck::detail::Read(odd, turner).turns_known
            && odd_crew.members[4].verdict == "schützt, wie viel ist offen",
        "hits that do not fit leave it open");

  // An officer below deck who burns the enemy is weighed against the battle without them.
  Player arsonist;
  arsonist.bonuses_known = true;
  const auto fire        = [&](const char* name) {
    return Officer{.name = name, .rank = 0,
                   .below = {.name = "Feuer", .text = "{1:#,# %}-Chance auf Brennen.", .modifier = 18, .operation = 3,
                             .target = 6, .trigger = 18, .state = 2, .values = {1}, .chances = {1}, .rounds = 1},
                   .ranks = ranks()};
  };
  arsonist.officers = {fire("Zünder"), fire("Fackel"),
                       {.name = "Glutsauger", .rank = 0,
                        .below = {.name = "Glutsog", .text = "+{0:#,# %} Schaden bei Brand.", .modifier = 2,
                                  .operation = 3, .target = 1, .trigger = 18, .conditions = {38}, .values = {0.5},
                                  .chances = {1}, .rounds = 1},
                        .ranks = ranks()}};
  auto ablaze               = recorded(1000, 900, 0, 0, std::vector<double>(10, 100), Taken(10, {{10, 0}}));
  ablaze.sides[0].hull_full = 1000;
  ablaze.sides[1].hull      = 1100;
  ablaze.bridge             = {{}, {}, {}};
  const auto burnt          = [&](std::vector<std::string> crew) {
    ablaze.below_deck = crew;
    ablaze.fired.clear();
    for (const auto& name : crew)
      ablaze.fired.push_back({name, name == "Glutsauger" ? "Glutsog" : "Feuer", "1", 10, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}});
    auto of = Assess(ablaze, arsonist.officers, arsonist.ships);
    holodeck::Improve(ablaze, arsonist, of);
    return of.members[3].verdict;
  };
  Check(burnt({"Zünder"}) == "bringt bis zu 2 Kämpfe je Hülle, spart 2 Runden", "burning by the officer themselves");
  Check(burnt({"Zünder", "Fackel"}) == "bringt hier nichts: Gegner brennt schon", "burning by another as well");
  Check(burnt({"Zünder", "Glutsauger"}) == "bringt bis zu 6 Kämpfe je Hülle, spart 13 Runden",
        "with the state goes what others drew from it");

  // The same report, had the ship been destroyed: what decides is for how long it stands.
  auto sunk = broke;
  {
    auto& own            = sunk.sides[0];
    own.result           = "NIEDERLAGE";
    own.hull             = 400;
    own.hull_left        = 0;
    sunk.sides[1].hull   = 2000;
    sunk.sides[1].hull_left = 800;
    // Five rounds and a part of the sixth after the shield was gone, as nothing was repaired.
    double gone = 0;
    size_t hits = 0;
    while (gone < own.hull)
      gone += sunk.hits_taken[hits++].hull;
    sunk.hits_taken.resize(hits);
    sunk.rounds = sunk.hits_taken.back().round;
    // The report's sum goes no further than the hull.
    sunk.hull_in = own.hull;
    sunk.hits_in = static_cast<int32_t>(hits);
    sunk.hull_by_round.resize(static_cast<size_t>(sunk.rounds));
    sunk.table_taken.isolytic = {gone + 1000, gone, 1000};
    sunk.fired[0].rounds      = {1};
  }
  const auto sunk_read = holodeck::detail::Read(sunk, shield_owner);
  Check(sunk_read.hits.size() == static_cast<size_t>(sunk.rounds) && sunk_read.stood > sunk.rounds - 1
            && sunk_read.stood <= sunk.rounds && sunk_read.repair < 0.05,
        "a ship that was destroyed is gone with the last hit when it is fought again");
  swapped          = holodeck::Begin(sunk, shield_owner);
  const auto same_end = holodeck::Simulate(sunk, shield_owner, swapped);
  Check(std::abs(same_end.protection - 1) < 1e-9 && same_end.verdict == "reicht nicht", "as it was: it is not enough");
  swapped.seats[2] = {"Schildflicker", 0};
  const auto saved = holodeck::Simulate(sunk, shield_owner, swapped);
  Check(saved.protection > 5 && saved.protection_at_most
            && saved.verdict == "könnte reichen, weil du länger durchhältst",
        "with the shield restored every round the ship stands far longer");
  auto short_lived               = sunk;
  short_lived.hits_taken.resize(5);
  short_lived.rounds = 1;
  Check(holodeck::detail::Read(short_lived, shield_owner).stood == 0, "one round alone is not fought again");

  // What works in the first rounds only, too late, more with every hit, or only with a state others bring about.
  auto timed          = victory;
  timed.hits_out      = 20;
  timed.crits_out     = 5;
  timed.hits_in       = 40;
  timed.sides[0].shield = timed.sides[0].shield_left = 100;
  timed.sides[1].shield                              = 100;
  auto keeper         = winner;
  const auto recruit  = [&](const char* name, Ability ability) {
    ability.name   = name;
    ability.target = ability.target == 0 ? 1 : ability.target;
    ability.chances.resize(5, 1);
    keeper.officers.push_back({.name = name, .rank = 0, .bridge = std::move(ability), .ranks = ranks()});
  };
  recruit("Kurz", {.text = "+{0:#,# %} kritische Chance.", .modifier = 9, .operation = 1, .trigger = 25,
                   .values = {0.5}, .rounds = 1});
  recruit("Lang", {.text = "+{0:#,# %} kritische Chance.", .modifier = 9, .operation = 1, .trigger = 25,
                   .values = {0.5}});
  recruit("Spät", {.text = "+{0:#,# %} Schaden ohne Schild.", .modifier = 2, .operation = 3, .trigger = 3,
                   .values = {0.5}});
  recruit("Wachsend", {.text = "+{0:#,# %} Schaden je Treffer.", .modifier = 2, .operation = 3, .trigger = 13,
                       .values = {0.1}});
  recruit("Moral", {.text = "Moral", .modifier = 18, .operation = 1, .trigger = 18, .state = 8, .values = {1},
                    .rounds = 1});
  const auto with = [&](const Summary& of, const char* name) {
    auto program     = holodeck::Begin(of, keeper);
    program.seats[2] = {name, 0};
    return holodeck::Simulate(of, keeper, program);
  };
  // A quarter of the hits were critical, each half as much again: half of them more in one round of ten.
  Check(std::abs(with(timed, "Kurz").damage - (1 + (0.05 * 0.5) / 1.125)) < 1e-9
            && std::abs(with(timed, "Lang").damage - (1 + (0.5 * 0.5) / 1.125)) < 1e-9,
        "what lasts one round counts for one round");
  Check(with(timed, "Spät").damage == 1 && with(timed, "Spät").useless.ends_with("erst wenn dein Schild bricht"),
        "what waits for a shield that held does nothing");
  auto open_shield                 = timed;
  open_shield.sides[0].shield_left = 0;
  Check(with(open_shield, "Spät").damage > 1.4, "once the shield is gone it works");
  Check(with(timed, "Wachsend").damage > 1.09
            && with(timed, "Wachsend").counted.ends_with(", wächst im Kampf, gerechnet ist nur ein Mal"),
        "what grows is counted once, and says so");
  auto missed                 = timed;
  missed.sides[0].result      = "NIEDERLAGE";
  missed.sides[1].hull_left   = missed.sides[1].hull * 0.05;
  const auto enough           = with(missed, "Lang");
  Check(enough.outcome == Outcome::kClose && enough.verdict.starts_with("reicht")
            && enough.verdict.ends_with(", soweit berechenbar"),
        "for a lost battle another officer is no safe win either");
  auto grown                  = timed;
  grown.bridge[2].officer     = "Wachsend";
  const auto without_growth   = with(grown, "Mechaniker");
  Check(without_growth.outcome == Outcome::kClose && without_growth.verdict.ends_with(", wenn der Schaden nicht fehlt"),
        "taking them off loses more than the number says");
  auto far_off                = timed;
  far_off.sides[0].result     = "NIEDERLAGE";
  far_off.sides[1].hull_left  = far_off.sides[1].hull * 0.8;
  Check(with(far_off, "Wachsend").verdict == "reicht nicht, soweit berechenbar"
            && with(far_off, "Lang").verdict == "reicht nicht",
        "and what grows is never sure to be too little");
  auto growing_list   = holodeck::Begin(timed, keeper);
  growing_list.search = "wachsend";
  const auto growing  = holodeck::Suggest(timed, keeper, growing_list).officers;
  Check(growing.size() == 1 && growing[0].damage == "wächst im Kampf" && !growing[0].dim, "the list says it as well");

  auto encouraged              = timed;
  encouraged.bridge[2].officer = "Moral";
  encouraged.below_deck        = {"Heizer"};
  encouraged.fired.push_back({"Heizer", "Eifer", "0,5", 10, {}});
  keeper.officers.push_back({.name = "Heizer", .rank = 0,
                             .below = {.name = "Eifer", .text = "+{0:#,# %} Schaden, wenn du Moral hast.", .modifier = 2,
                                       .operation = 3, .target = 1, .trigger = 18, .conditions = {33}, .values = {0.5},
                                       .chances = sure},
                             .ranks = ranks()});
  keeper.bonuses             = {{.modifier = 9, .operation = 1, .target = 1, .trigger = 25, .conditions = {33},
                                 .value = 0.1}};
  const auto discouraged     = with(encouraged, "Mechaniker");
  Check(std::abs(discouraged.damage - 0.5 * (1 - 0.1 * 0.5 / 1.125)) < 1e-9
            && discouraged.given_up.contains("(Heizer unter Deck, nur mit Moral)")
            && discouraged.given_up.contains("Boni aus Forschung und Technologie, die nur mit Moral wirken"),
        "without morale those who need it are lost as well");
  Check(with(encouraged, "Moral").damage == 1 && with(encouraged, "Moral").given_up.empty(), "with it nothing is");
  battle_effects::Battle ten{.summary = &timed, .rounds = 10};
  Check(std::abs(battle_effects::detail::Holds(ten, {.trigger = 25, .rounds = 3}, 0.8) - 0.24) < 1e-9
            && std::abs(battle_effects::detail::Holds(ten, {.trigger = 18, .rounds = 2}, 0.8) - 0.96) < 1e-9
            && std::abs(battle_effects::detail::Holds(ten, {.trigger = 13, .rounds = 1}, 0.5) - 0.9375) < 1e-9,
        "how much of a battle a state holds");

  // A hull breach is there or not, however many officers bring it about.
  auto breached      = victory;
  breached.hits_out  = 10;
  breached.crits_out = 10;
  auto breakers      = winner;
  for (const auto* name : {"Brecher", "Rammer"})
    breakers.officers.push_back({.name = name, .rank = 0,
                                 .bridge = {.name = "Bruch", .text = "Hüllenbruch", .modifier = 18,
                                            .operation = name[0] == 'B' ? 1 : 3, .target = 6, .state = 4,
                                            .values = {1}, .chances = sure},
                                 .ranks = ranks()});
  auto breach     = begun;
  breach.seats[2] = {"Brecher", 0};
  const auto once = holodeck::Simulate(breached, breakers, breach).damage;
  breach.seats[1] = {"Rammer", 0};
  Check(std::abs(once - 1.5) < 1e-9
            && std::abs(holodeck::Simulate(breached, breakers, breach).damage - once) < 1e-9,
        "two officers who breach the hull are worth no more than one");

  auto won_crew = Assess(victory, winner.officers, winner.ships);
  holodeck::Improve(victory, winner, won_crew);
  Check(won_crew.win && won_crew.win->fights == 20 && won_crew.win->full && won_crew.win->rounds == 10
            && std::abs(won_crew.win->repair - 8.0 / 9) < 1e-9 && won_crew.win->better.size() == 2
            && won_crew.win->better[0].change.starts_with("Mechaniker statt ")
            && won_crew.win->better[1].change.starts_with("Schütze statt ") && won_crew.win->better[1].rounds == 9,
        "what would have done better in a won battle, the best first");
  auto lost_crew = Assess(battle, winner.officers, winner.ships);
  holodeck::Improve(battle, winner, lost_crew);
  Check(!lost_crew.win, "a lost battle has no such page");
  winner.ships[0].full_hull = 0;
  holodeck::Improve(victory, winner, won_crew);
  Check(!won_crew.win->full && won_crew.win->hull == 1000 && won_crew.win->fights == 10,
        "without the full hull, by the one the battle began with");
  for (const auto tab : {battle_advisor::Tab::kCrew, battle_advisor::Tab::kHolodeck}) {
    const auto stage = holodeck::Prepare(victory, winner, cheaper);
    const auto view  = battle_advisor::Window(victory, battle_advisor::Diagnose(victory, &won_crew), &won_crew, tab,
                                              &stage, true);
    Check(ViewText(view).contains("Geht es noch besser?"), "the question for a won battle");
    for (const auto& text : view.texts)
      Check(text.y + text.height <= view.height && (text.after >= 0 || text.x + text.width <= view.width + 0.01f),
            "every text is in the window for a won battle");
  }

  // What effects of each kind are worth, or why they are worth nothing.
  const auto worth = [&](const battle_summary::Summary& of, const Ability& ability, double value) {
    return battle_effects::Worth(battle_effects::Read(of, owner), ability, 0, value);
  };
  auto hits                 = plain_hits;
  hits.hits_out             = 10;
  hits.crits_out            = 10;
  hits.sides[0].stats       = {.damage = 0, .armor_piercing = 100, .shield_piercing = 100, .accuracy = 100,
                               .crit_damage = 5, .armor = 100, .deflection = 100, .dodge = 100};
  hits.sides[1].stats       = hits.sides[0].stats;
  Check(worth(hits, {.modifier = 9, .operation = 1, .target = 1}, 0.3).brief == "triffst immer kritisch",
        "a higher chance when every hit was critical");
  Check(std::abs(worth(hits, {.modifier = 10, .operation = 1, .target = 1}, 1).damage - 1.2) < 1e-9
            && worth(hits, {.modifier = 10, .operation = 1, .target = 1}, 1).at_most,
        "critical damage adds up");
  hits.crits_out = 5;
  Check(std::abs(worth(hits, {.modifier = 9, .operation = 1, .target = 1}, 0.1).damage - 3.4 / 3) < 1e-9,
        "a higher chance when half of them were");
  Check(std::abs(worth(hits, {.modifier = 18, .operation = 3, .target = 6, .state = 2}, 1).damage
                 - (1 + 8 * 0.01 * 1000 / 880)) < 1e-9,
        "burning takes 1 % of the hull a round");
  // Armor as strong as the piercing takes off 1 / (1 + 4^0.1) of its weight.
  hits.dealt.mitigated = 1600 * battle_effects::detail::Mitigation({1, 1, 1}, {0.3, 0.3, 0.3});
  const auto pierced   = worth(hits, {.modifier = 74, .operation = 3, .target = 1}, 1);
  Check(pierced.damage > 1.1 && pierced.damage < 1.5 && pierced.at_most, "piercing against defenses it can beat");
  const Ability morale{.modifier = 18, .operation = 3, .target = 1, .trigger = 18, .state = 8,
                       .chances = {1}, .rounds = 1};
  const auto encouraged_by = worth(hits, morale, 1.0 / 3);
  Check(std::abs(encouraged_by.damage - worth(hits, {.modifier = 74, .operation = 3, .target = 1}, 0.1).damage) < 1e-9
            && encouraged_by.damage > 1.01 && encouraged_by.at_most,
        "morale is a tenth more piercing");
  const auto daunted = battle_effects::Worth(battle_effects::Read(hits, owner), morale, 1.0 / 3, 0);
  Check(daunted.damage < 0.99 && daunted.damage > 0.9 && worth(hits, morale, 1.0 / 6).damage < encouraged_by.damage,
        "without it there is less, and half of the time does half");
  hits.dealt.mitigated = 1600 * 0.712;
  Check(worth(hits, {.modifier = 74, .operation = 3, .target = 1}, 1).brief == "Gegner zu stark gepanzert",
        "piercing against defenses it cannot");
  Check(worth(hits, morale, 1.0 / 3).brief == "Gegner zu stark gepanzert"
            && worth(battle, morale, 1.0 / 3).brief == "Infusion umgeht Schutz",
        "nor does morale help there");
  Check(worth(battle, {.modifier = 74, .operation = 3, .target = 1}, 1).brief == "Infusion umgeht Schutz",
        "piercing beside infusion");
  hits.table_dealt.isolytic = {3200, 440, 0};
  hits.table_dealt.standard = {1600, 440, 0};
  Check(std::abs(worth(hits, {.modifier = 707, .operation = 3, .target = 1}, 0.5).damage - 1.375) < 1e-9,
        "half of the damage is isolytic and grows with its cascade");
  hits.table_taken                = {};
  hits.table_taken.isolytic       = {1000, 200, 300};
  hits.taken.isolytic_blocked     = 500;
  Check(std::abs(worth(hits, {.modifier = 808, .operation = 1, .target = 1}, 2).protection - 2) < 1e-9,
        "isolytic defense");
  Check(worth(hits, {.modifier = 67001, .operation = 1, .target = 1}, 10000).protection == 2, "an Apex Barrier");
  Check(std::abs(worth(hits, {.modifier = 61, .operation = 3, .target = 1}, 0.5).protection - 1.5) < 1e-9, "hull");
  Check(worth(hits, {.modifier = 2, .operation = 4, .target = 6}, 0.3).more_protection
            && worth(hits, {.modifier = 2, .operation = 5, .target = 1}, 3).brief == "fester Zuschlag",
        "what works without a number says what it does");

  // Shares of one kind add up: what the player has already makes each further one count for less.
  auto       fitted   = owner;
  const auto worth_to = [&](const battle_summary::Summary& of, const Ability& ability, double value) {
    return battle_effects::Worth(battle_effects::Read(of, fitted), ability, 0, value);
  };
  auto shielded                  = hits;
  shielded.dealt.apex            = 880;
  const Ability shredder{.modifier = 76001, .operation = 1, .target = 6};
  Check(std::abs(worth_to(shielded, shredder, 1).damage - 2 / 1.5) < 1e-9, "an Apex Shredder where there was none");
  const battle_crew::Bonus shred{.modifier = 76001, .operation = 1, .target = 6, .conditions = {27, 131}, .value = 1};
  fitted.bonuses               = {shred, shred};
  fitted.bonuses[1].conditions = {28};
  Check(std::abs(worth_to(shielded, shredder, 1).damage - 2 / (1 + 1 / 1.5)) < 1e-9
            && worth_to(shielded, shredder, 1).at_most,
        "beside one that works on hostiles already");
  // Half of what is left of the barrier is the enemy's doing: so is half of what is added.
  shielded.taken.apex = 500;
  const Ability barrier{.modifier = 67001, .operation = 1, .target = 1};
  Check(std::abs(worth_to(shielded, barrier, 10000).protection - 1.5) < 1e-9, "a barrier the enemy leaves alone");
  fitted.bonuses = {{.modifier = 67001, .operation = 1, .target = 1, .trigger = 25, .value = 20000}};
  Check(std::abs(worth_to(shielded, barrier, 10000).protection - 1.25) < 1e-9,
        "a barrier the enemy's shredder takes half of");
  hits.dealt.mitigated = 1600 * battle_effects::detail::Mitigation({1, 1, 1}, {0.3, 0.3, 0.3});
  const auto alone     = worth_to(hits, {.modifier = 74, .operation = 3, .target = 1}, 1).damage;
  fitted.bonuses       = {{.modifier = 74, .operation = 3, .target = 1, .trigger = 24, .value = 9}};
  Check(worth_to(hits, {.modifier = 74, .operation = 3, .target = 1}, 1).damage < alone
            && worth_to(hits, {.modifier = 74, .operation = 3, .target = 1}, 10).damage
                   == worth(hits, {.modifier = 74, .operation = 3, .target = 1}, 1).damage,
        "piercing beside what the player has");

  Check(battle_effects::detail::Share(1.24777) == "+24,7 %" && holodeck::detail::Percent(1.24777) == "124,7 %"
            && battle_effects::detail::Share(1.2) == "+20 %" && battle_effects::detail::Share(0.8766) == "-12,4 %"
            && holodeck::detail::Percent(0.8766) == "87,6 %",
        "a gain and its total are rounded alike");

  // Conditions: whom, on which ship and in which state it works, and a captain's group.
  const auto     read = battle_effects::Read(battle, owner);
  const auto     why  = [&](std::set<int32_t> conditions, battle_effects::States states = {}) {
    const auto* text = battle_effects::detail::Blocked(conditions, 0, nullptr, read, states);
    return std::string(text ? text : "");
  };
  Check(why({27, 131, 170}).empty() && why({28}) == "nur gegen Spieler" && why({17}) == "nur bestimmte Gegner"
            && why({17, 97005}) == "nur gegen Geschwader" && why({37}) == "nur bei Hüllenbruch"
            && why({37}, {.enemy = 4}).empty() && why({247}, {.enemy = 2}).empty()
            && why({178}) == "nur unter Bedingung",
        "why an ability does not work here");
  // Those on the player's and the enemy's ship.
  battle_crew::Ship cruiser{.hull = 1, .faction = 669838839, .grade = 6};
  cruiser.weapons = {{.kind = 1, .steps = {{.damage = 30}}}, {.kind = 2, .steps = {{.damage = 10}}}};
  auto known          = read;
  known.ship          = &cruiser;
  known.enemy_faction = 77;
  known.enemy_type    = 2;
  const auto fits     = [&](std::set<int32_t> conditions, int64_t faction = 0) {
    return !battle_effects::detail::Blocked(conditions, faction, nullptr, known, {});
  };
  Check(fits({137, 131, 69002, 251}) && fits({176}) && !fits({83003}), "a ship's grade or a higher one");
  Check(fits({240}) && fits({125}) && !fits({124}) && fits({1, 6}) && !fits({0}) && !fits({4}), "ship and enemy");
  Check(fits({17, 27}, 77) && !fits({17, 27}, 78) && !fits({17, 28}, 77), "the enemy's faction");
  Check(fits({39}) && battle_effects::detail::WeaponShare(known, {39}) == 0.75
            && battle_effects::detail::WeaponShare(known, {40}) == 0.25
            && battle_effects::detail::WeaponShare(known, {27}) == 1,
        "bonuses for one kind of weapon");
  const Officer          first{.name = "A", .group = 7, .kind = 1}, second{.name = "B", .group = 7, .kind = 1},
      third_one{.name = "C", .group = 7, .kind = 2}, stranger{.name = "D", .group = 8, .kind = 2};
  const std::vector<double> steps{0.2, 0.1, 0.4, 0, 0};
  const auto synergy = [&](const battle_effects::Bridge& bridge)
  { return battle_effects::detail::WithSynergy(bridge, steps); };
  Check(std::abs(synergy({{{&first, 0}, {&second, 0}, {&third_one, 0}}}) - 0.7) < 1e-9
            && std::abs(synergy({{{&first, 0}, {&stranger, 0}, {}}}) - 0.2) < 1e-9,
        "a captain's maneuver grows with their group");
  // The rule for weapon damage: only without values is it no maneuver.
  Check(battle_crew::detail::EffectOf({.modifier = 2}) == battle_crew::detail::Effect::kNone
            && battle_crew::detail::EffectOf({.modifier = 2, .target = 1, .values = {0.05}})
                   == battle_crew::detail::Effect::kDamage
            && battle_crew::detail::EffectOf({.modifier = 2, .target = 6, .values = {0.05}})
                   == battle_crew::detail::Effect::kProtection,
        "weapon damage");
  // Everything has room, and the clickable boxes do different things.
  for (const auto& program : {begun, tried, other, risky}) {
    const auto stage = holodeck::Prepare(battle, owner, program);
    const auto view  = battle_advisor::Window(battle, battle_advisor::Diagnose(battle, &crew), &crew,
                                              battle_advisor::Tab::kHolodeck, &stage);
    for (const auto& text : view.texts)
      Check(text.y + text.height <= view.height && (text.after >= 0 || text.x + text.width <= view.width + 0.01f),
            "every text of the holodeck is in the window");
    std::set<int32_t> actions;
    for (const auto& box : view.boxes)
      Check(box.action == 0 || actions.insert(box.action).second, "each action once");
    Check(actions.contains(holodeck::kSeat) && actions.contains(holodeck::kSearchBox)
              && actions.contains(holodeck::kReset),
          "the holodeck can be used");
  }
  Check(ViewText(battle_advisor::Window(battle, battle_advisor::Diagnose(battle), nullptr,
                                        battle_advisor::Tab::kHolodeck))
            .contains("noch nicht geladen"),
        "the holodeck without the officers' data");

  const auto hint = battle_advisor::Diagnose(battle, &crew).findings.back();
  Check(hint.title == "So schaffst du es am ehesten:"
            && hint.detail.starts_with("Ingenieur auf Rang 3 ergibt 65 %, reicht meist, Sieg etwa in Runde 8."),
        "the diagnosis names the change that helps");
  Check(ViewText(battle_advisor::Window(battle, battle_advisor::Diagnose(battle), nullptr, battle_advisor::Tab::kCrew))
            .contains("noch nicht geladen"),
        "without the officers' data");
}

// The player's officers who would have done most in a battle that was lost. Made up.
void BattleHelpers()
{
  using battle_crew::Ability;
  using battle_crew::Certainty;
  const auto ability = [](int32_t modifier, int32_t target, double value, std::set<int32_t> conditions = {}) {
    return Ability{.name = "F", .text = "+{0:#,# %}", .modifier = modifier, .operation = 3, .target = target,
                   .conditions = std::move(conditions), .values = {value}, .chances = {1}};
  };
  battle_summary::Summary battle;
  battle.sides                = {{.ship = "TESTSCHIFF", .hull = 1000, .hull_left = 0},
                                 {.name = "Gegner", .hull = 2000, .hull_left = 1000}};
  battle.rounds               = 5;
  battle.hull_out             = 1000;
  battle.hull_in              = 1000;
  battle.table_dealt.standard = {1000, 1000, 0};
  battle.table_taken.standard = {1000, 1000, 0};
  battle.bridge               = {{"Kapitän", "", ""}, {"Sanitäter", "F", ""}, {"Koch", "", ""}};
  battle.below_deck           = {"Heizer"};
  battle.fired                = {{"Sanitäter", "F", "1", 1}};
  battle_crew::Player player{.bonuses_known = true};
  const auto add = [&](const char* name, Ability bridge, Ability below = {}, int32_t rank = 0) {
    player.officers.push_back({.name = name, .rank = rank, .bridge = std::move(bridge), .below = std::move(below),
                               .ranks = {{}}});
  };
  add("Kapitän", {});
  add("Sanitäter", ability(61, 1, 1));
  add("Koch", {});
  add("Heizer", {}, ability(2, 1, 9));
  add("Schütze", ability(2, 1, 0.5));
  add("Schützin", ability(2, 1, 0.4));
  add("Lader", {}, ability(2, 1, 0.3));
  add("Arzt", {}, ability(61, 1, 0.5));
  add("Jäger", ability(2, 1, 9, {28}));
  add("Fremder", ability(2, 1, 9), {}, -1);
  add("Bergmann", ability(66, 1, 9));
  const auto helpers = [&](const battle_summary::Summary& of) {
    battle_crew::Crew crew;
    battle_holodeck::Help(of, player, crew);
    return crew.candidates;
  };
  const auto found = helpers(battle);
  Check(found.size() == 2 && found[0].name == "Schütze statt Koch" && found[0].verdict == "bis zu +50 % Schaden"
            && found[0].certainty == Certainty::kEstimated && found[1].name == "Arzt (unter Deck)"
            && found[1].verdict == "bis zu +50 % Schutz",
        "the best of each kind, on the seat where nothing is lost");

  // Where every seat costs something: 1 + 20 with the player's own, less what the cook did.
  player.officers[2].bridge = ability(2, 1, 3);
  battle.fired.push_back({"Koch", "F", "3", 1});
  player.officers[0].bridge = ability(2, 1, 3);
  battle.fired.push_back({"Kapitän", "F", "3", 1});
  add("Kanone", ability(2, 1, 20));
  const auto costly = helpers(battle);
  Check(!costly.empty() && costly[0].name == "Kanone statt Koch" && costly[0].verdict == "bis zu +1.700 % Schaden",
        "against what the one replaced did");
  player.officers.back().bridge = ability(2, 1, 9);
  battle.bridge[0].officer.clear();
  Check(helpers(battle)[0].name == "Kanone auf den freien Platz als Captain", "a free seat");
  battle.bridge[0].officer = "Kapitän";

  // At the round limit only damage counts, and a win asks for nothing.
  auto late                    = battle;
  late.table_taken.decays      = 1;
  late.table_taken.decay_round = 5;
  Check(std::ranges::none_of(helpers(late), [](const auto& one) { return one.name.starts_with("Arzt"); }),
        "no protection where the round limit decided");
  auto won               = battle;
  won.sides[0].hull_left = 500;
  won.sides[1].hull_left = 0;
  Check(helpers(won).empty(), "not after a win");

  // Those without a number say what they do, last and without a tag.
  battle.sides[0].shield = 100;
  add("Redner", {}, {.name = "F", .text = "Moral", .modifier = 18, .operation = 3, .target = 1, .state = 8,
                     .values = {1}, .chances = {1}});
  battle_crew::Crew crew;
  battle_holodeck::Help(battle, player, crew);
  const auto& last = crew.candidates.back();
  Check(last.name == "Redner (unter Deck)" && last.certainty == Certainty::kUnknown && last.verdict.contains("Moral"),
        "an officer without a number");
  const auto view = battle_advisor::Window(battle, battle_advisor::Diagnose(battle), &crew,
                                           battle_advisor::Tab::kCrew, nullptr, true);
  Check(!ViewText(view).contains("noch nicht berechenbar") && ViewText(view).contains("Nutzen in diesem Kampf"),
        "says it in the window as well");
}

// What the ship's tech changes about the calculation. Made up.
void BattleTech()
{
  using battle_crew::Ability;
  using battle_crew::Tech;
  const auto breach = Ability{.modifier = 18, .target = 6, .trigger = 18, .state = 4, .conditions = {27},
                              .values = {0, 0}, .chances = {0.1, 0.85}};
  const auto bonus  = [](int32_t modifier, int32_t operation, double value, std::set<int32_t> conditions = {}) {
    return Ability{.modifier = modifier, .operation = operation, .target = 1, .trigger = 25,
                   .conditions = std::move(conditions), .values = {0, value}, .chances = {1, 1}};
  };
  battle_summary::Summary battle;
  battle.sides                = {{.ship = "TESTSCHIFF", .hull = 1000, .hull_left = 0},
                                 {.name = "Gegner", .hull = 2000, .hull_left = 1000}};
  battle.sides[0].ship_level  = 25;
  battle.rounds               = 5;
  battle.hits_out             = 10;
  battle.crits_out            = 10;
  battle.hull_out             = 1000;
  battle.hull_in              = 1000;
  battle.table_dealt.standard = {1000, 1000, 0};
  battle.table_taken.standard = {1000, 1000, 0};
  battle.hull_by_round        = {100, 225, 225, 225, 225};
  battle.tech                 = {"Rohr\u00ADleitung"};
  battle.fired                = {{"Rohr\u00ADleitung", "", "", 2, {2, 4}}};
  battle_crew::Player player{.ships = {{.name = "TESTSCHIFF", .id = 7, .level = 25}}, .bonuses_known = true};
  player.bonuses = {{.modifier = 2, .operation = 3, .target = 1, .trigger = 25, .value = 1}};
  player.tech    = {{.name = "Rohrleitung", .level = 2, .slot = 1, .ship = 9, .effects = {{breach, {}, 2}}},
                    {.name = "Verlegt", .level = 2, .slot = 1, .ship = 7, .effects = {{bonus(2, 3, 50)}}},
                    {.name = "Antrieb", .level = 2, .slot = 2, .ship = 7,
                     .effects = {{bonus(2, 3, 3)}, {bonus(60, 3, 40)}, {bonus(2, 3, 9, {28})}, {bonus(2, 3, 9), {}, 3},
                                 {bonus(67001, 1, 10000, {27, 131, 246})}}},
                    {.name = "Anderswo", .level = 2, .slot = 2, .ship = 8, .effects = {{bonus(2, 3, 70)}}}};
  const auto read = battle_effects::Read(battle, player);
  Check(read.tech.size() == 2 && read.weapons == 5 && read.shield == 41 && read.barrier == 1,
        "the tech on the ship, but for what the report has in its slot, and only what works here");
  Check(read.breached.by == "Rohrleitung" && read.breached.rounds == 4 && read.breached.open_rounds == 1
            && std::abs(read.breached.open_damage - 0.1) < 1e-9 && (read.states.enemy & battle_effects::kBreached)
            && read.burning.by.empty(),
        "the rounds it held, by when it fired");
  Check(battle_effects::TechText(read)
            == "Die Technologie deines Schiffs ist eingerechnet: Rohrleitung (Hüllenbruch in 4 von 5 Runden), Antrieb.",
        "said in a sentence");

  // Another breach only helps in the round without one; what needs one works in the others.
  const auto again = Ability{.modifier = 18, .target = 6, .state = 4};
  const auto gain  = battle_effects::Worth(read, again, 0, 1);
  Check(std::abs(gain.damage - 1.05) < 1e-9 && gain.reason.contains("4 von 5"), "only what is left of it");
  Check(battle_effects::detail::Blocked({37}, 0, nullptr, read, read.states) == nullptr
            && std::abs(battle_effects::detail::WorkShare(read, {37}) - 0.9) < 1e-9
            && std::abs(battle_effects::detail::WorkShare(read, {247}) - 0.9) < 1e-9
            && battle_effects::detail::WorkShare(read, {27}) == 1,
        "what needs a breach works while it holds");
  // Burning that needs the breach: 1 % of the enemy's hull in four rounds.
  const auto burn = Ability{.modifier = 18, .target = 6, .state = 2, .conditions = {37}};
  Check(std::abs(battle_effects::Worth(read, burn, 0, 1).damage - 1.08) < 1e-9, "a state no longer than the one it needs");
  battle.fired[0].rounds = {1, 3, 5};
  const auto always = battle_effects::Worth(battle_effects::Read(battle, player), again, 0, 1);
  Check(always.Nothing() && always.reason.contains("Rohrleitung"), "nothing is left of it");

  // Without the report naming it, a state is not taken for granted.
  battle.tech.clear();
  battle.fired.clear();
  player.tech[0].ship = 7;
  player.tech[1].ship = 0;
  const auto silent = battle_effects::Read(battle, player);
  Check(silent.tech.size() == 2 && silent.breached.by.empty() && silent.states.enemy == 0
            && std::abs(battle_effects::Worth(silent, again, 0, 1).damage - 1.5) < 1e-9,
        "no breach the report does not show");

  // The window says so, and that it is a beta.
  battle_crew::Crew crew{.tech = battle_effects::TechText(read)};
  const auto text = ViewText(battle_advisor::Window(battle, battle_advisor::Diagnose(battle), &crew,
                                                    battle_advisor::Tab::kCrew));
  Check(text.contains("BETA") && text.contains("noch nachgeschärft") && text.contains("Rohrleitung"), "in the window");
}

// Other tech for the ship and what the commanders could do. Made up.
void BattleFittings()
{
  using battle_crew::Ability;
  const auto bonus = [](int32_t modifier, double value, std::set<int32_t> conditions = {}) {
    return Ability{.modifier = modifier, .operation = modifier == 9 ? 1 : 3, .target = 1, .trigger = 25,
                   .conditions = std::move(conditions), .values = {value}, .chances = {1}};
  };
  battle_summary::Summary battle;
  battle.sides                = {{.ship = "TESTSCHIFF", .hull = 1000, .hull_left = 400},
                                 {.name = "Gegner", .hull = 20000, .hull_left = 19000}};
  battle.sides[0].ship_level  = 25;
  battle.rounds               = 4;
  battle.hits_out             = 10;
  battle.crits_out            = 10;
  battle.hull_out             = 1000;
  battle.hull_in              = 600;
  battle.table_dealt.standard = {1000, 1000, 0};
  battle.table_taken.standard = {600, 600, 0};
  battle.hull_by_round        = {400, 200, 200, 200};
  battle.tech                 = {"Rohrleitung"};
  battle.fired                = {{"Rohrleitung", "", "", 1, {1}}};
  const auto state = [](int32_t which, double chance) {
    return Ability{.modifier = 18, .target = 6, .trigger = 18, .state = which, .values = {0}, .chances = {chance}};
  };
  battle_crew::Player player{.ships = {{.name = "TESTSCHIFF", .id = 7, .level = 25, .slots = {953301906, 3502081615}},
                                       {.name = "ANDERES", .id = 8}},
                             .bonuses_known = true};
  // The weapons do 10 times as much as without any bonus.
  player.bonuses = {{.modifier = 2, .operation = 3, .target = 1, .trigger = 25, .value = 9}};
  player.tech    = {{.name = "Rohrleitung", .tier = 2, .level = 1, .slot = 953301906, .ship = 7,
                     .effects = {{state(4, 1), {}, 1}}},
                    {.name = "Henkerposten", .tier = 1, .level = 1, .slot = 953301906,
                     .effects = {{state(2, 0.5), {}, 2}}},
                    {.name = "Nichts", .tier = 1, .level = 1, .slot = 953301906, .effects = {{bonus(2, 90, {28})}}},
                    {.name = "Kurz", .tier = 3, .level = 1, .slot = 3502081615, .ship = 8,
                     .effects = {{bonus(2, 5), {}, 1}}}};
  const auto skill = [](const char* name, int32_t kind, int64_t row, int32_t level, bool active, Ability does) {
    does.values.resize(2, does.values[0]);
    does.chances.resize(2, 1);
    return battle_crew::Skill{name, kind, row, level, 2, active, {{std::move(does)}}};
  };
  player.commanders = {
      {"Eingesetzt", true, {skill("Faust", 4, 0, 2, false, bonus(2, 3)), skill("Dienst", 2, 1, 2, true, bonus(2, 1)),
                            skill("Gewählt", 3, 2, 2, true, bonus(2, 1)), skill("Ungewählt", 3, 2, 2, false, bonus(2, 2))}},
      {"Wertvoll", true, {skill("Stark", 2, 1, 2, true, bonus(2, 5))}},
      {"Wartend", false, {skill("Neu", 2, 1, 2, false, bonus(2, 4)), skill("Andere", 3, 2, 1, false, bonus(2, 1)),
                          skill("Bessere", 3, 2, 1, false, bonus(2, 2)),
                          skill("Spieler", 2, 1, 2, false, bonus(2, 90, {28}))}}};
  const auto found = battle_fittings::Find(battle, player);
  Check(found && found->tech.size() == 2 && found->known, "a row for each slot of the ship");
  // 1 % of 20,000 in four rounds, each with three chances in four, for the breach in the first round.
  Check(found->tech[1].place == "Chaos" && found->tech[1].change && found->tech[1].other == "Henkerposten"
            && found->tech[1].verdict == "Wechseln: bis zu +38,6 % Schaden"
            && found->tech[1].where == "liegt auf keinem Schiff"
            && found->tech[1].reason == "mehr Brand, aber weniger Hüllenbruch",
        "what goes with the old tech is taken off");
  // Half as much again, in the round with 40 % of the damage.
  Check(found->tech[0].place == "Verboten" && found->tech[0].now == "leer"
            && found->tech[0].verdict == "Einsetzen: bis zu +20 % Schaden" && found->tech[0].where == "liegt auf ANDERES",
        "for the rounds it lasts, in a free slot");
  // 6 more for the 2 of the weaker one: +40 %.
  Check(found->commanders.size() == 2 && found->commanders[0].name == "Wartend" && !found->commanders[0].deployed
            && found->commanders[0].action == "statt Eingesetzt einsetzen"
            && found->commanders[0].verdict == "bis zu +40 % Schaden"
            && found->commanders[0].detail == "vor allem „Neu“, Stufe 2 von 2",
        "for the one worth least, with one skill of a row");
  Check(found->commanders[1].action == "„Faust“ vor dem Kampf auslösen"
            && found->commanders[1].verdict == "bis zu +30 % Schaden",
        "one that is set off");
  Check(found->verdict.contains("20-Fache"), "why it is not enough");

  auto       free  = player;
  free.free_commander_slot = true;
  Check(battle_fittings::Find(battle, free)->commanders[0].action == "auf den freien Platz einsetzen"
            && battle_fittings::Find(battle, free)->commanders[0].verdict == "bis zu +60 % Schaden",
        "nobody has to go for a free place");
  auto row = player;
  row.commanders.pop_back();
  row.commanders[0].skills.erase(row.commanders[0].skills.begin());
  Check(battle_fittings::Find(battle, row)->commanders[0].action == "„Ungewählt“ statt „Gewählt“ wählen"
            && battle_fittings::Find(battle, row)->commanders[0].verdict == "bis zu +10 % Schaden",
        "another one of the row");
  // Raised from the first stage to the last.
  row.commanders[0].skills = {skill("Wächst", 2, 1, 1, true, bonus(2, 1))};
  row.commanders[0].skills[0].effects[0].ability.values = {1, 3};
  Check(battle_fittings::Find(battle, row)->commanders[0].action == "„Wächst“ bis Stufe 2 steigern"
            && battle_fittings::Find(battle, row)->commanders[0].verdict == "bis zu +20 % Schaden",
        "one that can be raised");
  // The one not deployed is told of even when it does not pay.
  auto weak = player;
  weak.commanders[2].skills = {skill("Schwach", 2, 1, 2, false, bonus(2, 0.5))};
  const auto told = battle_fittings::Find(battle, weak)->commanders;
  Check(told.size() == 2 && told[1].name == "Wartend" && !told[1].good
            && told[1].verdict == "Lohnt nicht: bis zu -15 % Schaden",
        "why not to deploy one");
  player.bonuses_known = false;
  Check(!battle_fittings::Find(battle, player), "nothing without the player's bonuses");

  battle_crew::Crew crew{.fittings = found};
  const auto        text = ViewText(battle_advisor::Window(battle, battle_advisor::Diagnose(battle), &crew,
                                                           battle_advisor::Tab::kCrew, nullptr, true));
  Check(text.contains("Deine Kommandanten") && text.contains("nicht eingesetzt") && text.contains("Henkerposten"),
        "in the window");

  // Below the crew stands only the button, until it is clicked.
  for (const bool open : {false, true}) {
    const auto view   = battle_advisor::Window(battle, battle_advisor::Diagnose(battle), &crew,
                                               battle_advisor::Tab::kCrew, nullptr, open);
    const auto button = std::ranges::find(view.boxes, battle_advisor::kAnalysis, &battle_summary::Box::action);
    const auto shown  = ViewText(view);
    Check(button != view.boxes.end() && button->y + button->height <= view.height, "a button to click");
    Check(shown.contains("Deine Crew in diesem Kampf") && shown.contains(open ? "–  Erweiterte" : "+  Erweiterte")
              && shown.contains("Deine Kommandanten") == open,
          "the crew always, the rest when it is open");
  }
}

// The research that helps most against the enemy of a battle. Made up.
void BattleResearch()
{
  namespace research = battle_research;
  using battle_crew::Ability;
  // How far one goes: the building stops the third stage, another research the second.
  const std::vector<std::vector<research::Need>> stages{{{1, 25, 60}}, {{1, 25, 70}, {2, 5, 3}}, {{1, 25, 80}}};
  const auto reach = [&](int64_t building, std::optional<int64_t> other) {
    return research::ReachOf(4, stages, [&](const research::Need& need) -> std::optional<int64_t> {
      return need.kind == 1 ? std::optional(building) : other;
    });
  };
  Check(reach(75, 3).possible == 6 && reach(75, 2).possible == 5 && reach(50, 3).possible == 4
            && !reach(50, 3).unknown && reach(75, std::nullopt).possible == 5 && !reach(75, std::nullopt).unknown,
        "as far as the buildings and the other research go");
  const auto untold = research::ReachOf(0, {{{3, 1, 9}}}, [](const auto&) { return std::optional<int64_t>(); });
  Check(untold.possible == 0 && untold.unknown, "what the server does not tell");

  // 1,000 of 2,000 hull points in ten rounds, all of it standard damage.
  battle_summary::Summary battle;
  battle.sides                = {{.ship = "TESTSCHIFF", .hull = 1000, .hull_left = 0},
                                 {.name = "Gegner", .hull = 2000, .hull_left = 1000}};
  battle.rounds               = 10;
  battle.hull_out             = 1000;
  battle.hull_in              = 1000;
  battle.table_dealt.standard = {1000, 1000, 0};
  battle.table_taken.standard = {1000, 1000, 0};
  battle.enemy_hull           = 8;
  battle_crew::Player player{.bonuses_known = true, .research_known = true};
  player.hulls[8] = {.faction = 77, .type = 1};
  const auto add  = [&](const char* name, Ability ability, int32_t possible, std::vector<battle_crew::Cost> cost) {
    battle_crew::Research one{.name = name, .tree = "Kampf", .highest = 10, .building = 60, .possible = possible};
    one.costs.assign(static_cast<size_t>(possible), std::move(cost));
    one.effects.push_back({.ability = std::move(ability)});
    player.research.push_back(std::move(one));
  };
  const auto damage = [](std::vector<double> values, std::set<int32_t> conditions = {}, int64_t faction = 0) {
    return Ability{.modifier = 2, .operation = 3, .target = 1, .faction = faction,
                   .conditions = std::move(conditions), .values = std::move(values)};
  };
  add("Gleich", damage({0.1, 0.2, 0.3}), 1, {{"Erz", 10, 100}});
  add("Weit", damage({0.05, 0.1, 0.5}), 3, {{"Erz", 40, 100}, {"Gas", 10, 5}});
  add("Gruppe", damage({0.2, 0.3}, {17, 27}, 77), 2, {{"Erz", 60, 100}});
  add("Fremd", damage({9, 9}, {17, 27}, 78), 2, {});
  add("Spieler", damage({9, 9}, {28}), 2, {});
  add("Unklar", damage({9, 9}, {178}), 2, {});
  add("Fracht", {.modifier = 66, .operation = 3, .target = 1, .values = {9, 9}}, 2, {});
  add("Klein", damage({0.02, 0.03}), 2, {});
  const auto found = research::Find(battle, player);
  Check(found && found->top.size() == 3 && found->top[0].name == "Weit" && found->top[1].name == "Gruppe"
            && found->top[2].name == "Gleich" && found->open == 1,
        "the three that help most, by what is possible now");
  Check(found->top[0].next == "bis zu +5 % Schaden" && found->top[0].most == "bis zu +50 % Schaden"
            && found->top[0].affordable == 0 && found->top[0].missing_next == "5 Gas"
            && found->top[0].missing_most == "20 Erz",
        "what is missing for the next stage, and what else for all");
  Check(found->top[1].affordable == 1 && found->top[1].missing_next.empty() && found->top[1].missing_most == "20 Erz"
            && found->top[2].affordable == 1 && found->top[2].missing_most.empty(),
        "as far as the materials last");
  Check(found->verdict.empty(), "1.5 x 1.3 x 1.1 is as much damage as was missing");
  battle.sides[1].hull_left = 1999;
  Check(research::Find(battle, player)->verdict.contains("Dir fehlt das 3-Fache an Schaden."), "far too little");
  battle.sides[1].hull_left = 1000;

  // Protection helps a ship that was destroyed, not one that ran out of rounds.
  add("Hülle", {.modifier = 61, .operation = 3, .target = 1, .values = {1, 2}}, 2, {});
  Check(research::Find(battle, player)->top[0].most == "bis zu +200 % Schutz", "a larger hull");
  auto late                    = battle;
  late.table_taken.decays      = 1;
  late.table_taken.decay_round = 10;
  Check(research::Find(late, player)->top[0].name == "Weit", "at the round limit only damage counts");

  battle_crew::Crew crew{.studies = found};
  const auto        view = battle_advisor::Window(battle, battle_advisor::Diagnose(battle), &crew,
                                                  battle_advisor::Tab::kCrew, nullptr, true);
  const auto        text = ViewText(view);
  for (const auto* part : {"Forschung: Top 3 gegen diesen Gegner", "Zweig Kampf", "ab Level 60", "Stufe 1 von 10",
                           "bis Stufe 3", "Für Stufe 1 fehlen 5 Gas", "Bis Stufe 3 fehlen auch 20 Erz",
                           "Reicht bis Stufe 1", "Für Stufe 2 fehlen 20 Erz", "Eine weitere Kampfforschung"})
    Check(text.contains(part), part);
  for (const auto& line : view.texts)
    Check(line.y + line.height <= view.height && (line.after >= 0 || line.x + line.width <= view.width + 0.01f),
          "every text of the research is in the window");
  player.research.clear();
  crew.studies = research::Find(battle, player);
  Check(ViewText(battle_advisor::Window(battle, battle_advisor::Diagnose(battle), &crew, battle_advisor::Tab::kCrew,
                                        nullptr, true))
            .contains("Keine Forschung, die du jetzt starten kannst"),
        "none to start");
  player.research_known = false;
  Check(!research::Find(battle, player), "without the player's research");
}

// The ship of a battle on higher tiers, with today's crew and with better ranks. Made up as well.
void BattleShip()
{
  using namespace battle_crew;
  using battle_summary::Side;
  // Weapons that fire in the rounds 2, 5, 8 and 1, 4, 7 of eight; each tier adds a tenth.
  const auto weapon = [](int32_t warm_up, double damage) {
    return Weapon{.warm_up   = warm_up,
                  .cool_down = 3,
                  .steps     = {
                      {5, damage}, {6, damage * 1.1}, {7, damage * 1.2}, {8, damage * 1.3}, {9, damage * 1.4}}};
  };
  const Ship armed{.name = "S", .level = 25, .tier = 5, .weapons = {weapon(2, 300), weapon(1, 100)}};
  Check(detail::Fires(armed.weapons[0], 8) == 3 && detail::Fires(armed.weapons[0], 1) == 0
            && detail::Fires(armed.weapons[1], 1) == 1,
        "how often a weapon fires");
  const auto upgrades = detail::Upgrades(armed, 8);
  Check(upgrades.size() == 4 && upgrades[0].tier == 6 && std::abs(upgrades[0].damage - 1.1) < 1e-9
            && upgrades[3].tier == 9 && std::abs(upgrades[3].damage - 1.4) < 1e-9,
        "the tiers the weapons can reach");
  // One weapon is a tier ahead, and one does not go as far.
  auto uneven = armed;
  uneven.weapons[0].steps.erase(uneven.weapons[0].steps.begin());
  uneven.weapons[1].steps.resize(2);
  const auto mixed = detail::Upgrades(uneven, 8);
  Check(mixed.size() == 4 && mixed[0].tier == 6 && std::abs(mixed[0].damage - 440.0 / 430) < 1e-9
            && std::abs(mixed[1].damage - 470.0 / 430) < 1e-9,
        "weapons on different tiers");
  Check(detail::Upgrades({.name = "S"}, 8).empty() && detail::Upgrades(armed, 0).empty(), "a ship without weapons");
  // Armor, shield and engine grow as well, but not what the level adds; piercing by what each weapon does today.
  auto built         = armed;
  built.level_hull   = 100;
  built.level_shield = 60;
  built.parts        = {{.steps = {{.tier = 5, .hull = 900, .armor = 10}, {.tier = 6, .hull = 1000, .armor = 12}}},
                        {.steps = {{.tier = 5, .shield = 540, .deflection = 20},
                                   {.tier = 7, .shield = 600, .deflection = 30}}},
                        {.steps = {{.tier = 5, .dodge = 8}, {.tier = 10, .dodge = 16}}}};
  built.weapons[0].steps[0].armor_piercing = built.weapons[1].steps[0].armor_piercing = 100;
  built.weapons[0].steps[1].armor_piercing = 120;
  built.weapons[1].steps[1].armor_piercing = 100;
  const auto whole = detail::Upgrades(built, 9);
  Check(whole.size() == 5 && whole[0].hull == 1.1 && whole[0].shield == 1 && whole[0].defenses[0] == 1.2
            && whole[0].defenses[1] == 1 && std::abs(whole[1].shield - 1.1) < 1e-9 && whole[1].defenses[1] == 1.5
            && whole[3].defenses[2] == 1 && whole[4].tier == 10 && whole[4].defenses[2] == 2
            && std::abs(whole[0].piercing[0] - 1.15) < 1e-9 && whole[0].piercing[1] == 1,
        "every part of the ship on a higher tier");

  auto low = armed, high = armed;
  low.level = 20;
  low.tier  = 9;
  high.tier = 6;
  const Ships fleet{low, armed, high};
  Check(detail::FindShip(fleet, "S", 25) == &fleet[2] && detail::FindShip(fleet, "S", 1) == &fleet[0]
            && !detail::FindShip(fleet, "T", 25) && !detail::FindShip({{.name = ""}}, "", 0),
        "the battle's ship among the player's");

  battle_summary::Summary battle;
  battle.sides  = {Side{.name = "A", .result = "NIEDERLAGE", .ship = "S", .hull = 1000, .ship_level = 25},
                   Side{.name = "B", .level = "75", .ship = "T", .hull = 1000, .hull_left = 56}};
  battle.rounds = 9;
  battle.time   = "22.12.2026 08:43:42";
  battle.hull_out                = 944;
  battle.hull_by_round           = {118, 118, 118, 118, 118, 118, 118, 118};
  battle.table_dealt.standard    = {1600, 944, 0};
  battle.table_taken.standard    = {100, 29, 0};
  battle.table_taken.decays      = 1;
  battle.table_taken.decay_round = 9;
  // Without infusion every hit counts, and no rank is named.
  const auto plain = Assess(battle, {}, {armed});
  Check(plain.damage && plain.plans.empty() && plain.ship == "S, Stufe 5, Level 25" && plain.tiers.size() == 3
            && plain.tiers[0].tier == 6 && std::abs(plain.tiers[0].more - 10) < 0.01
            && plain.tiers[0].outcome == Outcome::kClose && plain.tiers[0].verdict == "knapp, nur mit Glück"
            && plain.tiers[0].sure.empty() && plain.tiers[1].outcome == Outcome::kMostly
            && plain.tiers[2].outcome == Outcome::kEnough,
        "tiers up to the first that is enough");
  Check(battle_advisor::Diagnose(battle, &plain).findings.back().detail.starts_with("Alle Teile auf Stufe 7: reicht"),
        "the diagnosis names the tier");

  // A ship that was destroyed also wins by lasting longer: its hull and the shield it had lost. The round limit does
  // not wait for it.
  auto sturdy  = armed;
  sturdy.parts = {{.steps = {{.tier = 5, .hull = 100, .shield = 100}, {.tier = 6, .hull = 110, .shield = 110}}}};
  auto shot                       = battle;
  shot.sides[0].shield            = 500;
  shot.sides[1].hull_left         = 160;
  shot.hull_out                   = 840;
  shot.table_taken                = {};
  shot.table_taken.standard       = {2000, 1000, 0};
  const auto longer = Assess(shot, {}, {sturdy});
  // 1.1 the damage for (1100 of hull + 50 of shield) / 1000 of the time.
  Check(std::abs(longer.tiers[0].more - 10) < 0.01 && std::abs(longer.tiers[0].safer - 15) < 0.01
            && longer.tiers[0].outcome == Outcome::kClose
            && longer.tiers[1].outcome == Outcome::kEnough
            && longer.tiers[1].verdict.starts_with("reicht"),
        "a ship that lasts longer");
  auto weak               = shot;
  weak.sides[1].hull_left = 150;
  weak.hull_out           = 750;
  const auto barely = Assess(weak, {}, {sturdy});
  Check(barely.tiers[0].outcome == Outcome::kClose && barely.tiers[1].outcome == Outcome::kEnough
            && barely.tiers[1].verdict.starts_with("reicht, "),
        "the ship's protection counts as surely as its damage");
  weak.sides[0].shield_left = 1;
  Check(std::abs(Assess(weak, {}, {sturdy}).tiers[0].safer - 10) < 0.01, "a shield that held needs no more");
  const auto limited = Assess(battle, {}, {sturdy});
  Check(limited.tiers[0].outcome == plain.tiers[0].outcome && std::abs(limited.tiers[0].more - 10) < 0.01
            && limited.tiers[0].safer > 9.9
            && std::ranges::any_of(limited.notes, [](const auto& note) { return note.contains("Rundenlimit"); }),
        "against the round limit only damage helps");

  // With infusion, what the crew needs besides the ship. The second rank makes 60 % of 50 %.
  const Roster roster{{.name = "Kapitän", .rank = 0, .level = 5, .shards = 100,
                       .bridge = {.name = "Kraft", .text = "+{0:#} Kondensatoren.", .modifier = 94005, .operation = 1,
                                  .target = 1, .values = {50000, 60000}, .chances = {1, 1}},
                       .ranks = {{100, 5, {}}, {200, 10, {{"Metall", 100, 500}}}}}};
  auto infused                 = battle;
  infused.sides[1].hull_left   = 240;
  infused.hull_out             = 760;
  infused.hull_by_round        = std::vector<double>(8, 95);
  infused.table_dealt          = {};
  infused.table_dealt.standard = {1520, 0, 0};
  infused.table_dealt.infusion = {760, 760, 0};
  infused.bridge               = {{"Kapitän", "Kraft", ""}};
  infused.fired                = {{"Kapitän", "Kraft", "50000", 1}};
  const auto both = Assess(infused, roster, {armed});
  Check(!both.damage && std::abs(both.needed - 65.79) < 0.01 && both.plans.size() == 1
            && both.plans[0].outcome == Outcome::kNotEnough && both.tiers.size() == 3
            && both.tiers[0].outcome == Outcome::kNotEnough
            && both.tiers[0].sure == "auch nicht mit höchsten Rängen" && both.tiers[2].tier == 8
            && both.tiers[2].sure == "Kapitän auf Rang 2",
        "the ranks that make a tier sure");
  Check(std::ranges::find(both.notes, "Mit der heutigen Crew reicht das Schiff allein auch auf Stufe 9 nicht sicher.")
            != both.notes.end(),
        "a ship that does not do it alone");
  // The first tier that is enough is named, however far it is.
  auto near                = infused;
  near.sides[1].hull_left  = 160;
  near.hull_out            = 840;
  const auto far = Assess(near, {}, {armed});
  Check(!far.known && far.tiers.size() == 4 && far.tiers[3].tier == 9 && far.tiers[3].outcome == Outcome::kEnough
            && far.tiers[3].sure.empty(),
        "the tier that is enough");
  for (const auto& [summary, of] : {std::pair(battle, plain), std::pair(infused, both), std::pair(near, far)}) {
    const auto view = battle_advisor::Window(summary, battle_advisor::Diagnose(summary, &of), &of,
                                             battle_advisor::Tab::kCrew, nullptr, true);
    Check(ViewText(view).contains("Dein Schiff: S, Stufe 5, Level 25"), "the ship's part of the window");
    for (const auto& text : view.texts)
      Check(text.y + text.height <= view.height && (text.after >= 0 || text.x + text.width <= view.width + 0.01f),
            "every text is in the window");
  }
}

// [ngo] battle_rating: how clearly a battle between two players' ships was decided.
void BattleRating()
{
  using namespace battle_summary;
  constexpr std::array<int32_t, 3> kLimits{70, 30, 10};
  const auto battle = [](double mine, double theirs, double my_strength = 0, double their_strength = 0,
                         int32_t rounds = 10) {
    Summary summary;
    summary.sides  = {Side{.name = "A", .result = mine > 0 ? "SIEG" : "NIEDERLAGE", .ship = "S",
                           .strength = my_strength, .hull = 1000, .hull_left = mine},
                      Side{.name = "B", .ship = "T", .strength = their_strength, .hull = 1000, .hull_left = theirs}};
    summary.rounds = rounds;
    return summary;
  };
  const auto verdict = [&](double mine, double theirs) {
    return Rate(battle(mine, theirs), mine > 0, kLimits)->verdict;
  };
  Check(verdict(1000, 0) == "Vernichtender Sieg" && verdict(710, 0) == "Vernichtender Sieg"
            && verdict(709, 0) == "Klarer Sieg" && verdict(300, 0) == "Klarer Sieg"
            && verdict(299, 0) == "Knapper Sieg" && verdict(100, 0) == "Knapper Sieg"
            && verdict(99, 0) == "Sieg um Haaresbreite",
        "a win by the hull left, in the whole percent shown");
  Check(verdict(0, 800) == "Haushohe Niederlage" && verdict(0, 500) == "Klare Niederlage"
            && verdict(0, 220) == "Knappe Niederlage" && verdict(0, 5) == "Niederlage um Haaresbreite",
        "a loss by the enemy's hull left");
  Check(Rate(battle(180, 0), true, kLimits)->reason == "dir blieben 18 % Hülle"
            && Rate(battle(0, 220), false, kLimits)->reason == "dem Gegner blieben 22 % Hülle"
            && Rate(battle(4, 0), true, kLimits)->reason == "dir blieben unter 1 % Hülle",
        "the hull behind the verdict");
  Check(Rate(battle(500, 0), true, {90, 60, 20})->verdict == "Knapper Sieg", "own limits");

  // A ship that was damaged when the battle began: the hull left counts from the undamaged one, as in the game, and the
  // verdict from what it began with.
  auto damaged               = battle(950, 0);
  damaged.sides[0].hull_full = 1250;
  damaged.sides[1].hull_full = 1000;
  Check(Rate(damaged, true, kLimits)->verdict == "Vernichtender Sieg"
            && Rate(damaged, true, kLimits)->reason == "dir blieben 76 % Hülle, 4 % verloren",
        "the undamaged hull in the rating");
  const auto healthy = Layout(damaged, true);
  Check(ViewText(healthy).contains("Gegner in Runde 10 zerstört · dir blieben 76 % Hülle, 4 % verloren\n")
            && ViewText(healthy).contains("Hülle | 76 % | Hülle | 0 %\n")
            && !ViewText(healthy).contains("von der Hülle zu Beginn"),
        "the undamaged hull in the summary");
  const auto lost = std::ranges::find(healthy.boxes, std::string(kRed), &Box::color);
  Check(lost != healthy.boxes.end() && lost + 1 != healthy.boxes.end() && (lost + 1)->color == kGreen
            && std::abs(lost->width / (lost - 1)->width - 0.8f) < 0.001f
            && std::abs((lost + 1)->width / (lost - 1)->width - 0.76f) < 0.001f,
        "what the battle took behind what is left");
  Check(battle_advisor::Diagnose(damaged).findings[1].detail == "Dir blieben 76 % Hülle (4 % verloren).",
        "the undamaged hull in the diagnosis");
  auto fresh               = damaged;
  fresh.sides[0].hull_full = 1000;
  Check(ViewText(Layout(fresh, true)).contains("dir blieben 95 % Hülle\n"), "a ship that began undamaged");
  fresh.sides[0].hull_full = 0;
  Check(ViewText(Layout(fresh, true)).contains("Du nach dem Kampf (von der Hülle zu Beginn)"),
        "an undamaged hull that is not known");

  const auto draw = Rate(battle(410, 550), true, kLimits);
  Check(draw->verdict == "Unentschieden" && draw->reason == "dir blieben 41 %, dem Gegner 55 % Hülle"
            && draw->outcome == Rating::Outcome::kDraw && draw->notes.empty()
            && Rate(battle(0, 0), false, kLimits)->reason == "beide Schiffe wurden zerstört",
        "both surviving or both destroyed is a draw");

  using Notes = std::vector<std::string>;
  Check(Rate(battle(180, 0, 2.1e9, 3e9), true, kLimits)->notes
            == Notes{"Überraschungssieg: Der Gegner war 42 % stärker (3 Mrd zu 2,1 Mrd)"},
        "a win against a stronger ship is a surprise");
  Check(Rate(battle(180, 0, 100, 119), true, kLimits)->notes.empty()
            && Rate(battle(180, 0, 300, 100), true, kLimits)->notes.empty()
            && Rate(battle(180, 0, 0, 100), true, kLimits)->notes.empty(),
        "no surprise when about equal, when stronger, or without the strengths");
  Check(Rate(battle(0, 220, 4e9, 3e9), false, kLimits)->notes
            == Notes{"Unerwartete Niederlage: Der Gegner war 25 % schwächer (3 Mrd zu 4 Mrd)",
                     "Was hat gefehlt? Etwa 3 Runden mehr bei gleichem Schaden"},
        "a loss against a weaker ship, and the rounds missing");
  const auto missing = [&](double theirs) { return Rate(battle(0, theirs), false, kLimits)->notes.at(0); };
  Check(missing(50) == "Was hat gefehlt? Etwa eine Runde mehr bei gleichem Schaden"
            && missing(900) == "Was hat gefehlt? Weit mehr als 20 Runden bei gleichem Schaden"
            && missing(1000) == "Was hat gefehlt? Die Hülle des Gegners blieb unversehrt"
            && Rate(battle(0, 500, 0, 0, 0), false, kLimits)->notes.empty(),
        "the guess of the rounds missing");

  // The report lists the other side first: the game's word on who won tells the player's side.
  const auto swapped = Rate(battle(220, 0), false, kLimits);
  Check(swapped->verdict == "Knappe Niederlage" && swapped->reason == "dem Gegner blieben 22 % Hülle",
        "the player's side is the one that lost");
  Summary armada        = battle(180, 0);
  armada.armada_players = 3;
  Check(!Rate(armada, true, kLimits) && !Rate(Summary{}, true, kLimits), "no rating for an armada or without sides");

  auto shown = battle(180, 0, 2.1e9, 3e9);
  Check(!ViewText(Layout(shown, true)).contains("Knapper Sieg"), "no rating unless it is set");
  shown.rating = Rate(shown, true, kLimits);
  const auto rated = Layout(shown, true);
  Check(ViewText(rated).starts_with("SIEG   S gegen B ()\nKnapper Sieg – dir blieben 18 % Hülle\nÜberraschungssieg: ")
            && RunOf(rated, "Knapper Sieg – dir blieben 18 % Hülle").color == kGreen,
        "the rating right below the result");

  toml::table effective;
  const auto  defaults = Config::Parse(toml::table{}, effective, false);
  Check(defaults->ui.battle_rating && defaults->ui.battle_rating_limits == kLimits
            && effective["ngo"]["battle_rating_limits"].value<std::string>() == "70, 30, 10",
        "on by default, recorded under [ngo]");
  const auto limits = [&](std::string_view text) {
    return Config::Parse(toml::parse("[ngo]\nbattle_rating_limits = \"" + std::string(text) + "\""), effective, false)
        ->ui.battle_rating_limits;
  };
  Check(limits("80,50, 5") == std::array<int32_t, 3>{80, 50, 5} && limits("30, 70, 10") == kLimits
            && limits("70, 30") == kLimits && limits("70, 30, 10, 5") == kLimits && limits("70, 30, x") == kLimits
            && limits("100, 30, 10") == kLimits && limits("") == kLimits,
        "own limits only when they step down");
}

// The statistics kept for good: each day the day book drops, once, with its resources in a running total.
void LifetimeStats()
{
  using namespace session_stats;
  using battle_stats::Kind;
  using lifetime_stats::Archive;
  const auto     day   = battle_stats::DayFromKey("2026-12-09").value();
  constexpr auto kNoon = int64_t{12} * 3600;

  Book book;
  book.AddBattle(1, day * 86400 + kNoon, 5, Group::kRaid, Kind::kRaid, true, true, {}, 0);
  book.AddBattle(2, day * 86400 + kNoon, 5, Group::kPlayer, Kind::kPlayer, false, false, {"Kirk"}, 0);
  book.Played(900, day * 86400 + kNoon, day * 86400 + kNoon + 60, 5);
  book.Moved(900, day * 86400 + kNoon, 5, {{7, 100}, {kFactions[0].reputation, 50}}, {{8, 30}}, 3, 50);
  book.AddBattle(3, (day + 1) * 86400 + kNoon, 5, Group::kRaid, Kind::kRaid, true, true, {}, 0);
  book.Moved(0, (day + 1) * 86400 + kNoon, 5, {{7, 11}}, {}, 1, 0);

  Archive archive;
  Check(archive.KeepExpired(book, day + 13) == 0 && archive.Lines().empty(), "a day the book keeps is not taken in");
  Check(archive.KeepExpired(book, day + 14) == 1 && archive.KeepExpired(book, day + 14) == 0
            && archive.Gained().at(7) == 100,
        "a day the book drops is taken in once, also when the book still has it after a crash");
  book.Prune(day + 14);
  Check(!book.Days().contains(day) && book.Days().contains(day + 1), "the book drops just the day taken in");
  Check(archive.KeepExpired(book, day + 15) == 1 && archive.Gained().at(7) == 111 && archive.Spent().at(8) == 30,
        "the resources add up over the days");

  // The battle statistics' old file: only days the book does not have.
  battle_stats::Store old;
  old.Add({.id = 20, .kind = Kind::kRaid, .won = false, .lost = {"Spock"}}, day - 5);
  old.Add({.id = 21, .kind = Kind::kHostile, .won = true}, day + 1);
  std::ostringstream old_text;
  old_text << old.ToToml();
  Check(archive.Import(toml::parse(old_text.str()), book) == 1, "a day of the old statistics is taken over");

  std::ostringstream text;
  text << archive.ToToml();
  const auto back = Archive::FromToml(toml::parse(text.str()));
  Check(back.has_value() && back->Lines().size() == 3 && back->Gained() == archive.Gained()
            && back->Spent() == archive.Spent(),
        "the file keeps the days and the totals");
  const auto& line = back->Lines().at(day);
  Check(line.counts.total.battles == 2 && line.counts[Group::kRaid].wins == 1 && line.counts[Group::kPlayer].losses == 1
            && line.counts[Kind::kRaid].battles == 1 && line.counts.rewarded == 1 && line.lost.at("Kirk") == 1
            && line.chests == 3 && line.seconds == 60 && line.reputation == 50,
        "a day's line keeps battles, losses, chests, time and reputation");
  Check(back->Lines().at(day - 5).lost.at("Spock") == 1 && back->Lines().at(day - 5).counts.Ungrouped() == 1,
        "an old day knows its battles by kind only");
  Check(!Archive::FromToml(toml::table{}) && !Archive::FromToml(toml::parse("version = 2\n[days]"))
            && !Archive::FromToml(toml::parse("version = 1\n[days]\nmorgen = {}")),
        "a file that is not understood is not taken for an empty one");

  // A day book that cannot be read is renamed, not written over.
  Check(Book::Readable(Book{}.ToToml()) && !Book::Readable(toml::table{}) && !Book::Readable(toml::parse("days = 1")),
        "an empty day book is readable, another file is not");
  const auto folder = std::filesystem::temp_directory_path() / "stfc_lifetime_stats_test";
  std::filesystem::remove_all(folder);
  std::filesystem::create_directories(folder);
  const auto file = folder / "book.toml";
  const auto time = day * 86400 + kNoon + 61;
  std::ofstream(file, std::ios::binary) << "[days";
  const auto aside = SetAside(file, time);
  Check(aside && aside->filename() == "book_unlesbar_2026-12-09_120101.toml" && !std::filesystem::exists(file)
            && std::filesystem::file_size(*aside) == 5,
        "an unreadable file is kept under a new name");
  std::ofstream(file, std::ios::binary) << "x";
  Check(!SetAside(file, time) && std::filesystem::file_size(*aside) == 5 && std::filesystem::exists(file),
        "a file set aside earlier is never replaced");
  Check(!SetAside(folder / "missing.toml", time), "nothing to set aside");
  std::filesystem::remove_all(folder);
}


void Translations()
{
  using namespace mod_settings;
  using translations::Has;
  const auto listed = [](std::string_view english, std::string_view where) {
    if (!english.empty() && !Has(english))
      std::cerr << "not in assets/translations/en.json: " << english << '\n';
    Check(english.empty() || Has(english), where.data());
  };
  Check(translations::Fill("{{a}} and {{b}}, {{a}}", {{"a", "{{b}}"}, {"b", "2"}}) == "{{b}} and 2, {{b}}",
        "placeholders are filled once, and a value stays as it is");
  Check(translations::Fill("open {{a", {{"a", "1"}}) == "open {{a", "a placeholder left open is text");
  for (const auto& page : Pages())
    listed(page.title, "every page title can be translated");
  for (const auto& row : Rows()) {
    listed(row.label, "every setting's name can be translated");
    listed(row.help, "every setting's help can be translated");
    if (const auto* choice = std::get_if<Choice>(&row.control))
      for (const auto label : choice->labels)
        listed(label, "every choice can be translated");
    if (const auto* number = std::get_if<Number>(&row.control))
      listed(number->zero, "every name for zero can be translated");
    if (const auto* text = std::get_if<Text>(&row.control))
      listed(text->blank, "every name for a blank setting can be translated");
  }
  for (size_t language = 0; language < translations::kLanguages.size(); ++language) {
    translations::Use(language);
    std::set<std::string_view> titles;
    for (const auto& page : Pages())
      Check(titles.insert(Translate(page.title)).second, "page titles are unique in every language");
    for (const auto& row : Rows()) {
      const auto details = RowDetails(row);
      Check(!row.DisplayLabel().empty() && !details.contains("{{"), "every row shows filled-in text");
      if (row.section.empty())
        continue;
      Check(RowMatches(row, Translate(row.label)), "a setting is found by its name in every language");
      Check(RowMatches(row, row.label), "a setting is found by its English name in every language");
    }
  }
  translations::Use(5);
  Check(Translate("Camera") == "Камера", "texts show in the language in use");
  Check(Translate("Version {{version}}", {{"version", "1.2"}}) == "Версия 1.2", "translated placeholders are filled");
  Check(Translate("Not a text of the mod") == "Not a text of the mod", "a text without a translation stays English");
  Check(SearchMatches("Камера ЁЛКА", "камера ёлка"), "search ignores case in Cyrillic");
  Check(SearchMatches("Élan Übersicht", "élan übersicht"), "search ignores case in accented letters");
  translations::Use(translations::kLanguages.size());
  Check(Translate("Camera") == "Camera", "an unknown language is English");
  translations::Use(0);
}

int main()
{
  ShipHints();
  StringHelpers();
  Timestamps();
  ToastText();
  ShipNames();
  SearchText();
  Chords();
  KeyRanges();
  DefaultBindings();
  Loading();
  MiningPreviewSettings();
  ExampleSettings();
  NotificationAudio();
  PrivateMessageAudio();
  DailyFactionSettings();
  DefenseSchedule();
  TerritorySchedule();
  BattleRating();
  LifetimeStats();
  DailyReminders();
  FreeChests();
  Briefing();
  Bridge();
  FleetBar();
  ChatHighlight();
  NgoSection();
  Announcements();
  BattleSummary();
  BattleSummaryLayout();
  BattleSummaryTime();
  BattleAdvisor();
  BattleCrew();
  BattleShip();
  BattleHelpers();
  BattleTech();
  BattleFittings();
  BattleResearch();
  BattleStats();
  SessionStats();
  Logbook();
  AlphaParts();
  Medals();
  OfficerTabs();
  WarModeLists();
  RaidList();
  RaidSystemNames();
  WarBalance();
  WarSystems();
  WarSystemLists();
  WarBaseList();
  WarTerritories();
  WarStatus();
  WarFleets();
  NgoSettingsFile();
  SyncTokenSettings();
  NgoSettingsTemplate();
  UpdateCheckLogic();
  WindowPlacement();
  UpstreamSettings();
  RenamedSettings();
  PanControls();
  ParseDoesNotActivateSettings();
  Matching();
  StationAttacks();
  ChatStartupGate();
  ReloadGate();
  MouseNavigationGestures();
  InstantWarpChoices();
  RepairStages();
  StreamerText();
  ShortcutEditing();
  ModSettingsCatalog();
  Translations();
  if (failures)
    return EXIT_FAILURE;
  std::cout << "mod logic tests passed\n";
  return EXIT_SUCCESS;
}
