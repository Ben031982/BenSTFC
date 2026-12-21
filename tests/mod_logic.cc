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
#include "features/streamer_text.h"
#include "features/toast_text.h"
#include "features/announcements.h"
#include "features/battle_stats.h"
#include "features/battle_summary.h"
#include "features/chat_highlight.h"
#include "features/fleet_bar.h"
#include "features/job_notifications.h"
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

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/spdlog.h>
#include <toml++/toml.h>
#include <unity/input.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <ctime>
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
            && std::string_view(job_notifications::Body(Done::kResearch)) == "Eine Forschung ist abgeschlossen.",
        "a finished job's notification has German text");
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

  const auto panel = PanelText(*long_summary);
  Check(panel.starts_with("<size=130%><b><color=#5EE07A><noparse>SIEG</noparse></color></b></size>\n"),
        "the panel starts with the result, in green for a win");
  Check(panel.contains("<color=#8FA3B8>Repariert</color><pos=22%>22 Mrd Hülle")
            && panel.contains("<noparse>Planetfall Uhura</noparse>")
            && panel.contains("<pos=50%><noparse>Riesentruhe</noparse><pos=87%><noparse>1</noparse>"),
        "the panel shows the repair, the bridge and the loot");
  Check(panel.contains("\n<color=#8FA3B8>Unter Deck</color>") && panel.contains("\n<noparse>B'Elanna Torres</noparse>")
            && panel.contains("\n<noparse>STP Hugh</noparse>")
            && panel.ends_with("\n<color=#8FA3B8>Tech</color>\n<noparse>Tan Ru, Quanten-Windschattenantrieb</noparse>")
            && !panel.contains("<noparse>Planetfall Kirk</noparse>, "),
        "the officers below deck and the tech that fired, below the bridge");
  Check(PanelLines(panel) == 22, "the panel's lines: three over the whole width, a gap, then the longer column");

  Check(long_summary->dealt.isolytic == 158629469683712 && long_summary->dealt.isolytic_blocked == 155456880246784
            && long_summary->dealt.mitigated == 10548575076352 && long_summary->dealt.polaron == 0
            && long_summary->taken.polaron == 82927923200 && long_summary->taken.mitigated == 6933458304
            && long_summary->taken.apex == 1865388512 && long_summary->taken.isolytic == 0
            && long_summary->dealt.infusion == 3655081263104 && long_summary->taken.infusion == 0,
        "the damage by type, dealt and taken");
  Check(panel.contains("<pos=50%><color=#8FA3B8>Polaron</color><pos=72%><color=#5EE07A>0</color><pos=87%>"
                        "<color=#FF6B6B>83 Mrd</color>")
            && panel.contains("<pos=50%><color=#8FA3B8>Infusion</color><pos=72%><color=#5EE07A>3,7 Bio</color>")
            && !panel.contains("Krit-Abmilderung"),
        "the damage table: dealt in green, taken in red, without the types that are 0 both ways");
  Check(panel.contains("<pos=50%><color=#8FA3B8>Abgewehrt</color><pos=72%><color=#8FA3B8>vom Gegner</color>"
                       "<pos=87%><color=#8FA3B8>von dir</color>")
            && panel.contains("<pos=50%><color=#8FA3B8>Standard</color><pos=72%>11 Bio<pos=87%>6,9 Mrd")
            && panel.contains("<pos=50%><color=#8FA3B8>Apex-Barriere</color><pos=72%>0<pos=87%>1,9 Mrd"),
        "what the defenses took off, in a block of its own, in plain white");
  Check(!PanelText(*summary).contains("Repariert"), "no repair line without a repair");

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
  const auto loss_panel = PanelText(*loss);
  Check(loss_panel.starts_with("<size=130%><b><color=#FF6B6B>") && loss_panel.contains("<pos=50%><color=#8FA3B8>Beute</color>")
            && loss_panel.contains("<pos=50%>keine"),
        "the panel shows a loss in red, without loot");
  Check(loss->lost == std::vector<std::string>{"PRAEFORTIS"}
            && loss_panel.contains("<color=#8FA3B8>Verluste</color><pos=22%><color=#FF6B6B><noparse>1 – PRAEFORTIS"
                                   "</noparse></color>"),
        "the destroyed own ship is named as lost, in red");
  Check(summary->lost.empty() && !PanelText(*summary).contains("Verluste"), "no losses line without a loss");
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
  const auto armada_panel = PanelText(*armada);
  Check(armada_panel.starts_with("<size=130%><b><color=#5EE07A><noparse>SIEG</noparse></color></b></size>\n"
                                 "<noparse>3 Spieler</noparse> gegen <noparse>Ungewöhnliches klingonisches "
                                 "Garnison</noparse> (<noparse>71</noparse>)"),
        "the armada's panel: the players together against the armada");
  Check(armada->lost.empty() && !armada_panel.contains("Verluste"), "an armada without losses");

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
            && PanelText(*lost_armada).contains("<color=#FF6B6B><noparse>1 – USS VENGEANCE</noparse></color>"),
        "the armada's summary names the lost ship");
  Check(Lost({"KOS'KARII", "SNAKEHEAD"}) == "2 – KOS'KARII, SNAKEHEAD", "two lost ships are listed together");
  Check(armada_panel.contains("<color=#8FA3B8>Armada-Hülle</color><pos=22%>0 % übrig")
            && armada_panel.contains("<color=#8FA3B8>Armada-Schild</color><pos=22%>98 % übrig")
            && armada_panel.contains("<pos=87%><color=#8FA3B8>von euch</color>")
            && armada_panel.contains("<pos=87%><noparse>1.833</noparse>") && !armada_panel.contains("Brücke")
            && !armada_panel.contains("Hülle danach"),
        "what is left of the armada in place of the player's hull and bridge");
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
  DailyReminders();
  FleetBar();
  ChatHighlight();
  NgoSection();
  Announcements();
  BattleSummary();
  BattleStats();
  SessionStats();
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
  ChatStartupGate();
  ReloadGate();
  MouseNavigationGestures();
  InstantWarpChoices();
  RepairStages();
  StreamerText();
  ShortcutEditing();
  ModSettingsCatalog();
  if (failures)
    return EXIT_FAILURE;
  std::cout << "mod logic tests passed\n";
  return EXIT_SUCCESS;
}
