// Temporary read test for the NGO War Edition (2.5). Log only, nothing is sent to the server: it reads what the game
// receives or shows anyway. Built only with NGO_READ_TESTS (spielwiese), never in a release. Logged with the prefix
// [WarProbe]:
//   - server data of the kinds that may carry war data: alliance diplomacy (the game's own enemy markings), stations
//     and systems as they load (owner, alliance, level, position), player and alliance profiles, territory owners
//     and takeovers, battle headers and reports (station raids, mining attacks, stolen territory resources). Each
//     kind's first few arrivals are written as raw protobuf fields ("field:value", nested messages in braces, like
//     protoc --decode_raw); the field names come from the .proto files afterwards. Every 10 minutes how many of
//     each kind arrived;
//   - every kind of server data the first time it arrives, so an attack on a station or territory shows up by kind;
//   - the toast banners the game queues (incoming attack, station battle, diplomacy, takeover), with their state,
//     data type and text parameters;
//   - in the galaxy and system views, a few snapshots of the visible texts: text, object path, world and screen
//     position, to find where the system names sit and how they move with the zoom.
// Round 2 (20.12.):
//   - station scans read through the game's own message: owner with name, level and alliance tag, the peace shield
//     from and until (local time) with the time left, shield and hull points, platforms, drydocks, and every resource
//     the scan shows as loot (resource id and amount; the scan already leaves out what is protected);
//   - battle reports read through the game's own message: time, type, who attacked whom with name and alliance tag,
//     who won, the system, the resources dropped and transferred, both sides' cargo before and after, the chests;
//   - player and alliance profiles kept by id for those lookups; a profile that arrives after the scan or report
//     that needed it is logged then;
//   - the view texts again, now on every camera change (zoom or move, at most every 4 s, up to 25 per view): the
//     cameras first, then per kind of text object at most 2 examples, with enabled, alpha, its root canvas, render
//     mode and camera, and the screen position from that camera; plus how many of each kind. Unity UI texts and
//     3D TextMeshes are counted too, in case the system names are no TextMeshPro.
// Round 3 (20.12.), for the galaxy badges: whether entering a system shows its stations without a scan. Systems
// (kind 242) are kept by id with their name; each station that arrives (kind 241) is logged with its owner (name,
// level, alliance tag), the system it is in by name and its node; each player list (kind 244) with its node, the
// system that node belongs to, and its players by name and alliance. At most 60 lines each per session.
// Round 3b: each player list also with the system the HUD names, and 5 seconds later how many of its players have a
// profile by then, by alliance tag: whether the galaxy badges can count a system's stations without scans.
// Round 4 (20.12.), for galaxy badges at every zoom: once, the components of the galaxy view and of two star widgets
// with their fields (which system a widget shows, how it follows its star); then, as the zoom changes, how many star
// widgets are on and for which systems, with the main camera's position. At most 40 lines of each.
// Round 4b: the data a star widget holds for its system (its context and cached name), and at each zoom change for a
// few shown systems where their star lies: the widget's screen point cast from the main camera onto the planes z=0
// and y=0. The plane on which a system keeps its place at every zoom is the galaxy's.
// Round 7 (21.12.), for a live count of the enemy ships: the game's fleet widgets in the system view, each second:
// which player fleets appear and go (docking, warping away, arriving), with owner, state and mining flag; every 10 s
// how many there are. At most 150 lines.
// Round 5 (21.12.), for the enemy ships in a system: the fleet lists the game receives (DeployedFleets): per list the
// fleets by kind, and each player fleet with its owner, kind, state, system, hulls (with the hull type where the
// game's specs are known) and its small numbers (to find the mining flag); 5 s later the players by alliance. At most
// 60 fleet lines.
// Round 8 (21.12.), for the war balance's territories and the attack targets: the territory data the game receives at
// start, decoded (TerritoriesStaticData, AllTerritoryOwners, AllTerritoryTakeovers): once all three came and 20 s
// later (for the alliance tags), a table of every territory with its name (the game's "title_{id}"), tier, owner
// alliance, systems, weekly takeover plan (weekday, hour, minutes, region, type) with the next window worked out from
// it (weekday 0 = Sunday, hour in UTC, a guess to check against the game's "Allianzgebiet" screen), and the last
// takeover the server lists. Logged again when the lists come anew, at most 3 times. Live, each takeover update
// (TerritoryTakeover: window and score by alliance) and each owner change (TerritoryOwner: from and to). At most 120
// live lines.

#include "features/features.h"
#include "game/app.h"
#include "game/fleet.h"
#include "game/navigation.h"
#include "game/server.h"
#include "game/ui.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/tracker.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace
{
namespace war_pb    = Digit::PrimeServer::Models;
using WarProbeClock = std::chrono::steady_clock;

constexpr auto   kWarProbeCountPeriod  = std::chrono::minutes(10);
constexpr auto   kWarProbeTextPeriod   = std::chrono::seconds(4);
constexpr auto   kWarProbeCameraCheck  = std::chrono::seconds(1);
constexpr int    kWarProbeTextShots    = 25;
constexpr size_t kWarProbeTextsPerShot = 90;
constexpr int    kWarProbeTextsPerKind = 2;
constexpr float  kWarProbeCameraChange = 0.03F;
constexpr int    kWarProbeToasts       = 60;
constexpr int    kWarProbeDepth        = 8;

// The kinds worth a raw dump: number, how many arrivals to write, and the longest dump in characters.
struct WarProbeKind {
  int32_t     kind;
  int         dumps;
  size_t      limit;
  const char* name;
};
constexpr WarProbeKind kWarProbeKinds[] = {
    {0, 2, 3000, "UserProfiles"},
    {57, 2, 6000, "StarbaseDetailedScan"},
    {63, 5, 6000, "AllianceMembersStarbasesLocations"},
    {71, 2, 3000, "AllianceProfiles"},
    {89, 6, 2000, "SetAllianceDiplomacy"},
    {96, 1, 20000, "TerritoryStaticData"},
    {97, 4, 12000, "TerritoryAllOwners"},
    {98, 6, 3000, "TerritoryOwner"},
    {99, 4, 12000, "TerritoryAllTakeovers"},
    {100, 6, 3000, "TerritoryTakeover"},
    {204, 4, 6000, "VisitedSystems"},
    {219, 6, 6000, "BattleResultHeaders"},
    {221, 3, 8000, "BattleReport"},
    {225, 2, 4000, "AllianceDetails"},
    {228, 3, 4000, "AllianceDiplomacy"},
    {241, 5, 6000, "Starbase"},
    {242, 6, 14000, "NodeSystem"},
    {244, 6, 14000, "PlayerContainer"},
    {246, 6, 8000, "AllianceContainer"},
    {248, 3, 8000, "DeployedFleets"},
};

WarProbeClock::time_point war_probe_counted{};
WarProbeClock::time_point war_probe_texts_at{};
WarProbeClock::time_point war_probe_camera_at{};
float                     war_probe_camera_sum = 0;
int                       war_probe_toasts = 0;
SectionID                 war_probe_section{};
auto& war_probe_kinds_seen = *new std::set<int32_t>;
auto& war_probe_counts     = *new std::map<int32_t, int32_t>;
auto& war_probe_dumped     = *new std::map<int32_t, int>;
auto& war_probe_shots      = *new std::map<int32_t, int>;

// Profiles by id for the scan and report lookups, and the users a scan or report named before their profile came.
struct WarProbePlayer {
  std::string name;
  int32_t     level    = 0;
  int64_t     alliance = 0;
};
auto& war_probe_players   = *new std::unordered_map<std::string, WarProbePlayer>;
auto& war_probe_alliances = *new std::unordered_map<int64_t, std::string>;
auto& war_probe_wanted    = *new std::set<std::string>;

// --- Raw protobuf ---

bool WarProbeVarint(std::span<const uint8_t> data, size_t& at, uint64_t& value)
{
  value = 0;
  for (int shift = 0; shift < 64 && at < data.size(); shift += 7) {
    const auto byte = data[at++];
    value |= static_cast<uint64_t>(byte & 0x7F) << shift;
    if ((byte & 0x80) == 0)
      return true;
  }
  return false;
}

// Printable UTF-8 text, which is read as a string rather than as a nested message.
bool WarProbeIsText(std::span<const uint8_t> data)
{
  if (data.empty())
    return false;
  for (size_t i = 0; i < data.size();) {
    const auto byte = data[i];
    if (byte < 0x80) {
      if (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r')
        return false;
      ++i;
      continue;
    }
    const int more = (byte & 0xE0) == 0xC0 ? 1 : (byte & 0xF0) == 0xE0 ? 2 : (byte & 0xF8) == 0xF0 ? 3 : -1;
    if (more < 0 || i + static_cast<size_t>(more) >= data.size())
      return false;
    for (int k = 1; k <= more; ++k)
      if ((data[i + k] & 0xC0) != 0x80)
        return false;
    i += static_cast<size_t>(more) + 1;
  }
  return true;
}

// Writes the fields of one message; false when the bytes are no message, and then `out` is left as it was.
bool WarProbeRaw(std::span<const uint8_t> data, int depth, std::string& out, size_t limit)
{
  const auto start = out.size();
  size_t     at    = 0;
  bool       first = true;
  while (at < data.size()) {
    uint64_t tag = 0;
    if (!WarProbeVarint(data, at, tag) || tag >> 3 == 0 || tag >> 3 > 536870911) {
      out.resize(start);
      return false;
    }
    if (out.size() > limit) {
      out += " …";
      return true;
    }
    if (!first)
      out += ' ';
    first             = false;
    const auto number = tag >> 3;
    switch (tag & 7) {
    case 0: {
      uint64_t value = 0;
      if (!WarProbeVarint(data, at, value)) {
        out.resize(start);
        return false;
      }
      out += std::format("{}:{}", number, static_cast<int64_t>(value));
      break;
    }
    case 1: {
      if (at + 8 > data.size()) {
        out.resize(start);
        return false;
      }
      int64_t value = 0;
      std::memcpy(&value, data.data() + at, 8);
      at += 8;
      out += std::format("{}:i64 {}", number, value);
      break;
    }
    case 5: {
      if (at + 4 > data.size()) {
        out.resize(start);
        return false;
      }
      int32_t value = 0;
      float   real  = 0;
      std::memcpy(&value, data.data() + at, 4);
      std::memcpy(&real, data.data() + at, 4);
      at += 4;
      out += std::format("{}:i32 {} f {:g}", number, value, real);
      break;
    }
    case 2: {
      uint64_t size = 0;
      if (!WarProbeVarint(data, at, size) || size > data.size() - at) {
        out.resize(start);
        return false;
      }
      const auto part = data.subspan(at, static_cast<size_t>(size));
      at += static_cast<size_t>(size);
      if (WarProbeIsText(part)) {
        std::string text(reinterpret_cast<const char*>(part.data()), std::min<size_t>(part.size(), 80));
        for (auto& c : text)
          if (c == '\n' || c == '\r' || c == '"')
            c = ' ';
        out += std::format("{}:\"{}{}\"", number, text, part.size() > 80 ? "…" : "");
        break;
      }
      out += std::format("{}{{", number);
      if (depth >= kWarProbeDepth || !WarProbeRaw(part, depth + 1, out, limit))
        out += std::format("<{} bytes>", part.size());
      out += '}';
      break;
    }
    default:
      out.resize(start);
      return false;
    }
  }
  return true;
}

// --- Decoded server data ---

template <typename Message> bool WarProbeParse(std::span<const uint8_t> span, Message& message)
{ return message.ParseFromArray(span.data(), static_cast<int>(span.size())); }

// "20.12. 14:12:39" in local time for unix seconds, "none" for an unset time.
std::string WarProbeLocal(int64_t unix_seconds)
{
  if (unix_seconds <= 0)
    return "none";
  const auto time = static_cast<std::time_t>(unix_seconds);
  std::tm    local{};
#ifdef _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  char text[32]{};
  std::strftime(text, sizeof(text), "%d.%m. %H:%M:%S", &local);
  return text;
}

int64_t WarProbeNow()
{
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// "Name [TAG] 67", or the id while the profile is unknown; an unknown id is remembered for when its profile comes.
std::string WarProbeWho(const std::string& user_id)
{
  if (user_id.empty())
    return "none";
  const auto found = war_probe_players.find(user_id);
  if (found == war_probe_players.end()) {
    war_probe_wanted.insert(user_id);
    return "user " + user_id;
  }
  const auto& player = found->second;
  const auto  tag    = war_probe_alliances.find(player.alliance);
  return std::format("{} [{}] {}", player.name,
                     tag != war_probe_alliances.end() ? tag->second
                     : player.alliance != 0         ? std::to_string(player.alliance)
                                                    : "-",
                     player.level);
}

std::string WarProbeResources(const google::protobuf::Map<int64_t, int64_t>& resources)
{
  std::string text;
  for (const auto& [id, amount] : resources)
    text += std::format(" {}={}", id, amount);
  return text.empty() ? " none" : text;
}

void WarProbeProfiles(std::span<const uint8_t> span)
{
  war_pb::UserProfilesResponse message;
  if (!WarProbeParse(span, message))
    return;
  for (const auto& profile : message.userprofiles()) {
    war_probe_players[profile.userid()] = {profile.name(), profile.level(), profile.allianceid()};
    if (war_probe_wanted.erase(profile.userid()))
      spdlog::info("[WarProbe] profile {} came later: {}", profile.userid(), WarProbeWho(profile.userid()));
  }
}

void WarProbeTerritoryTags(const war_pb::GetAllianceProfilesResponse& message);

void WarProbeAlliances(std::span<const uint8_t> span)
{
  war_pb::GetAllianceProfilesResponse message;
  if (!WarProbeParse(span, message))
    return;
  for (const auto& alliance : message.allianceprofiles())
    war_probe_alliances[alliance.id()] = alliance.tag();
  WarProbeTerritoryTags(message);
}

void WarProbeScan(std::span<const uint8_t> span)
{
  war_pb::StarbaseDetailedScanResponse message;
  if (!WarProbeParse(span, message) || !message.has_starbasedetailedscan()) {
    spdlog::info("[WarProbe] scan: could not be read");
    return;
  }
  const auto& scan = message.starbasedetailedscan();
  const auto  now  = WarProbeNow();
  std::string shield = "none";
  if (scan.has_playershield()) {
    const auto from  = scan.playershield().triggeredon().seconds();
    const auto until = scan.playershield().expirytime().seconds();
    const auto left  = until - now;
    shield = std::format("{} until {} ({}), target {}, resource {}", WarProbeLocal(from), WarProbeLocal(until),
                         left > 0 ? std::format("{}h{:02}m left", left / 3600, left % 3600 / 60) : "over",
                         scan.playershield().target(), scan.playershield().peaceshieldresourceid());
  }
  spdlog::info("[WarProbe] scan of {} (owner id {}): shield {}; shield points {:.0f}/{:.0f}, hull {:.0f}/{:.0f}, "
               "regeneration {:.0f}, platforms {}, drydocks {}, fleets {}, alliance station level {}, ceasefire "
               "broken {}, updated {}",
               WarProbeWho(scan.owneruserid()), scan.ownerid(), shield, scan.currentshieldhp(), scan.maxshieldhp(),
               scan.currenthp(), scan.maxhp(), scan.shieldregenerationduration(), scan.numdefenceplatforms(),
               scan.numdrydocks(), scan.defensivefleets_size(), scan.alliancestarbaselevel(),
               WarProbeLocal(scan.ceasefirebrokenat().seconds()), WarProbeLocal(scan.lastupdatetime().seconds()));
  spdlog::info("[WarProbe]   loot:{}", WarProbeResources(scan.resources()));
}

void WarProbeCargo(const war_pb::JournalFleetData& fleet, const char* side)
{
  spdlog::info("[WarProbe]   {}: data type {}, drydocks {}, cargo max {}, ships {}, cargo before:{}", side,
               fleet.battledatatype(), fleet.numdrydocks(), fleet.cargomax(), fleet.hullids_size(),
               WarProbeResources(fleet.initialcargo().resources()));
  spdlog::info("[WarProbe]   {} cargo after:{}", side, WarProbeResources(fleet.finalcargo().resources()));
}

void WarProbeReport(std::span<const uint8_t> span)
{
  war_pb::JournalResponse message;
  if (!WarProbeParse(span, message)) {
    spdlog::info("[WarProbe] report: could not be read");
    return;
  }
  spdlog::info("[WarProbe] report {} at {}: type {}, {} attacked {}, {} won, system {}, chests gained {}, context "
               "flags {}",
               message.id(), WarProbeLocal(message.battletime().seconds()), message.battletype(),
               WarProbeWho(message.initiatorid()), WarProbeWho(message.targetid()),
               message.initiatorwins() ? "attacker" : "target", message.systemid(),
               message.chestdrop().chestsgained_size(), message.battlecontextdata().contextdatamapping().flags());
  spdlog::info("[WarProbe]   dropped:{}", WarProbeResources(message.resourcesdropped()));
  spdlog::info("[WarProbe]   transferred:{}", WarProbeResources(message.resourcestransferred()));
  if (message.has_initiatorfleetdata())
    WarProbeCargo(message.initiatorfleetdata(), "attacker");
  if (message.has_targetfleetdata())
    WarProbeCargo(message.targetfleetdata(), "target");
}

// --- Stations seen in a system (round 3) ---

constexpr int kWarProbeSeenLines = 60;
int           war_probe_station_lines = 0;
int           war_probe_container_lines = 0;
// Systems by id: the name, and the raw message to look a node id up in.
struct WarProbeSystem {
  std::string          name;
  std::vector<uint8_t> raw;
};
auto& war_probe_systems = *new std::map<int64_t, WarProbeSystem>;

// The HUD's system name, kept by the frame for the server answers, which may come on another thread.
auto& war_probe_hud_mutex = *new std::mutex;
auto& war_probe_hud       = *new std::string;
WarProbeClock::time_point war_probe_hud_at{};

std::string WarProbeHud()
{
  std::scoped_lock lock(war_probe_hud_mutex);
  return war_probe_hud;
}

// Player lists waiting 5 seconds for their profiles; with the server answers only.
struct WarProbePending {
  uint64_t                  node = 0;
  std::string               what;
  std::string               hud;
  std::vector<std::string>  players;
  WarProbeClock::time_point at;
};
auto& war_probe_pending = *new std::vector<WarProbePending>;

// The player lists whose 5 seconds are over: their players by alliance, as far as the profiles came.
void WarProbePendingCheck()
{
  const auto now = WarProbeClock::now();
  std::erase_if(war_probe_pending, [&](const WarProbePending& pending) {
    if (now - pending.at < std::chrono::seconds(5))
      return false;
    std::map<std::string, int> tags;
    int                        missing = 0;
    for (const auto& user : pending.players) {
      const auto found = war_probe_players.find(user);
      if (found == war_probe_players.end()) {
        ++missing;
        continue;
      }
      const auto tag = war_probe_alliances.find(found->second.alliance);
      ++tags[tag != war_probe_alliances.end() ? tag->second : found->second.alliance != 0 ? "?" : "-"];
    }
    std::string line;
    for (const auto& [tag, count] : tags)
      line += std::format("{}{} {}", line.empty() ? "" : ", ", count, tag);
    spdlog::info("[WarProbe] 5 s later, {} (HUD then '{}', now '{}'): {} players, by alliance: {}; {} without "
                 "a profile",
                 pending.what.empty() ? std::format("node {}", pending.node) : pending.what, pending.hud,
                 WarProbeHud(), pending.players.size(), line.empty() ? "none" : line, missing);
    return true;
  });
}

struct WarProbeField {
  uint32_t                 number = 0;
  uint32_t                 wire   = 0;
  uint64_t                 value  = 0;
  std::span<const uint8_t> bytes;
};

// The top-level fields of a message; stops at the first that cannot be read.
std::vector<WarProbeField> WarProbeFields(std::span<const uint8_t> data)
{
  std::vector<WarProbeField> fields;
  size_t                     at = 0;
  while (at < data.size()) {
    uint64_t tag = 0;
    if (!WarProbeVarint(data, at, tag))
      break;
    WarProbeField field{static_cast<uint32_t>(tag >> 3), static_cast<uint32_t>(tag & 7), 0, {}};
    if (field.wire == 0) {
      if (!WarProbeVarint(data, at, field.value))
        break;
    } else if (field.wire == 2) {
      uint64_t size = 0;
      if (!WarProbeVarint(data, at, size) || size > data.size() - at)
        break;
      field.bytes = data.subspan(at, static_cast<size_t>(size));
      at += static_cast<size_t>(size);
    } else if (field.wire == 1 && data.size() - at >= 8) {
      at += 8;
    } else if (field.wire == 5 && data.size() - at >= 4) {
      at += 4;
    } else {
      break;
    }
    fields.push_back(field);
  }
  return fields;
}

std::string WarProbeText(std::span<const uint8_t> bytes)
{ return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()); }

// --- Territories (round 8) ---

struct WarProbeTerritory {
  int32_t                                tier = 0;
  std::vector<int64_t>                   systems;
  std::vector<war_pb::TerritoryTakeoverPeriod> periods;
};
struct WarProbeTakeover {
  int64_t                             start = 0;
  int64_t                             end   = 0;
  std::vector<std::pair<int64_t, int32_t>> scores;
};
struct WarProbeTerritoryEvent {
  int64_t          territory = 0;
  bool             owner     = false;
  int64_t          from      = 0;
  int64_t          to        = 0;
  WarProbeTakeover takeover;
};
// Filled by the server answers, logged by the frame (the names need the game thread).
auto& war_probe_territory_mutex = *new std::mutex;
auto& war_probe_territories     = *new std::map<int64_t, WarProbeTerritory>;
auto& war_probe_owners          = *new std::map<int64_t, int64_t>;
auto& war_probe_takeovers       = *new std::map<int64_t, WarProbeTakeover>;
auto& war_probe_owner_tags      = *new std::map<int64_t, std::string>;
auto& war_probe_territory_events = *new std::vector<WarProbeTerritoryEvent>;
bool  war_probe_territory_fresh  = false;
WarProbeClock::time_point war_probe_territory_ready{};
int   war_probe_territory_tables = 0;
int   war_probe_territory_lines  = 0;

void WarProbeTerritoryTags(const war_pb::GetAllianceProfilesResponse& message)
{
  std::scoped_lock lock(war_probe_territory_mutex);
  for (const auto& alliance : message.allianceprofiles())
    if (!alliance.tag().empty())
      war_probe_owner_tags[alliance.id()] = alliance.tag();
}

WarProbeTakeover WarProbeTakeoverOf(const war_pb::TerritoryTakeover& takeover)
{
  WarProbeTakeover result{takeover.starttime().seconds(), takeover.endtime().seconds(), {}};
  for (const auto& [alliance, score] : takeover.scores())
    result.scores.emplace_back(alliance, score);
  std::ranges::sort(result.scores, [](const auto& a, const auto& b) { return a.second > b.second; });
  return result;
}

// A TerritoryOwner's territory (1) and owning alliance (2); 0 for none.
std::pair<int64_t, int64_t> WarProbeOwnerOf(std::span<const uint8_t> bytes)
{
  std::pair<int64_t, int64_t> result{};
  for (const auto& field : WarProbeFields(bytes)) {
    if (field.number == 1 && field.wire == 0)
      result.first = static_cast<int64_t>(field.value);
    if (field.number == 2 && field.wire == 0)
      result.second = static_cast<int64_t>(field.value);
  }
  return result;
}

// The territory kinds 96 to 100.
void WarProbeTerritoryData(int32_t kind, std::span<const uint8_t> span)
{
  std::scoped_lock lock(war_probe_territory_mutex);
  if (kind == 96) {
    war_pb::TerritoriesStaticDataResponse message;
    if (!WarProbeParse(span, message))
      return;
    for (const auto& [id, territory] : message.territories()) {
      auto& entry = war_probe_territories[id];
      entry.tier  = territory.tier();
      entry.systems.assign(territory.nodeids().begin(), territory.nodeids().end());
      entry.periods.assign(territory.takeoverperiods().begin(), territory.takeoverperiods().end());
    }
  } else if (kind == 97) {
    // AllTerritoryOwnersResponse, not among the generated messages: field 1 per territory, its owner (2) with the
    // territory (1) and the owning alliance (2).
    for (const auto& entry : WarProbeFields(span)) {
      if (entry.number != 1 || entry.wire != 2)
        continue;
      for (const auto& value : WarProbeFields(entry.bytes))
        if (value.number == 2 && value.wire == 2) {
          const auto [territory, owner] = WarProbeOwnerOf(value.bytes);
          if (territory != 0)
            war_probe_owners[territory] = owner;
        }
    }
  } else if (kind == 99) {
    war_pb::AllTerritoryTakeoversResponse message;
    if (!WarProbeParse(span, message))
      return;
    for (const auto& [id, takeover] : message.territorytakeovers())
      war_probe_takeovers[id] = WarProbeTakeoverOf(takeover);
  } else if (kind == 98) {
    // TerritoryOwnerResponse, not generated either: the owner (1) with the territory (1) and the alliance (2).
    for (const auto& entry : WarProbeFields(span)) {
      if (entry.number != 1 || entry.wire != 2)
        continue;
      const auto [territory, owner] = WarProbeOwnerOf(entry.bytes);
      if (territory == 0)
        continue;
      auto& known = war_probe_owners[territory];
      war_probe_territory_events.push_back({territory, true, known, owner, {}});
      known = owner;
    }
    return;
  } else if (kind == 100) {
    war_pb::TerritoryTakeoverResponse message;
    if (!WarProbeParse(span, message) || !message.has_territorytakeover())
      return;
    const auto& takeover = message.territorytakeover();
    war_probe_territory_events.push_back(
        {takeover.territoryid(), false, 0, 0, WarProbeTakeoverOf(takeover)});
    war_probe_takeovers[takeover.territoryid()] = WarProbeTakeoverOf(takeover);
    return;
  } else {
    return;
  }
  war_probe_territory_fresh = true;
  war_probe_territory_ready = WarProbeClock::now();
}

std::string WarProbeTerritoryName(int64_t id)
{
  const auto identifier = "title_" + std::to_string(id);
  auto*      context    = LocaleTextContext::New(identifier, "entity");
  auto       name       = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
  return name.empty() || name == identifier ? std::to_string(id) : name;
}

// "[MAD]", the id while the tag is unknown, "none" for no owner; under the lock.
std::string WarProbeOwnerTag(int64_t alliance)
{
  if (alliance == 0)
    return "none";
  const auto found = war_probe_owner_tags.find(alliance);
  return found != war_probe_owner_tags.end() ? "[" + found->second + "]" : "alliance " + std::to_string(alliance);
}

// "in 5 h 20 min" / "13 h 5 min ago".
std::string WarProbeFromNow(int64_t at, int64_t now)
{
  const auto span = at >= now ? at - now : now - at;
  const auto text = span >= 86400 ? std::format("{} d {} h", span / 86400, span % 86400 / 3600)
                                  : std::format("{} h {} min", span / 3600, span % 3600 / 60);
  return at >= now ? "in " + text : text + " ago";
}

// The next window of a weekly plan: weekday 0 = Sunday, hour in UTC (a guess), until its end has passed.
int64_t WarProbeNextWindow(const war_pb::TerritoryTakeoverPeriod& period, int64_t now)
{
  const int64_t today = now / 86400;
  for (int64_t day = today - 1; day <= today + 7; ++day) {
    const int64_t start = day * 86400 + static_cast<int64_t>(period.starthour()) * 3600;
    if ((day + 4) % 7 == period.weekday() && start + static_cast<int64_t>(period.duration()) * 60 > now)
      return start;
  }
  return 0;
}

std::string WarProbeScores(const WarProbeTakeover& takeover)
{
  std::string text;
  for (const auto& [alliance, score] : takeover.scores)
    text += std::format(" {}={}", WarProbeOwnerTag(alliance), score);
  return text.empty() ? " none" : text;
}

constexpr const char* kWarProbeWeekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// Each frame: the table once the lists are 20 s old, and the live updates.
void WarProbeTerritoryFrame(WarProbeClock::time_point now)
{
  std::scoped_lock lock(war_probe_territory_mutex);
  const auto       unix_now = WarProbeNow();
  for (const auto& event : war_probe_territory_events) {
    if (war_probe_territory_lines >= 120)
      break;
    ++war_probe_territory_lines;
    const auto name = WarProbeTerritoryName(event.territory);
    if (event.owner)
      spdlog::info("[WarProbe] territory '{}' ({}) changes owner: from {} to {}", name, event.territory,
                   WarProbeOwnerTag(event.from), WarProbeOwnerTag(event.to));
    else
      spdlog::info("[WarProbe] territory '{}' ({}) takeover {} to {} ({}), score:{}", name, event.territory,
                   WarProbeLocal(event.takeover.start), WarProbeLocal(event.takeover.end),
                   WarProbeFromNow(event.takeover.start, unix_now), WarProbeScores(event.takeover));
  }
  war_probe_territory_events.clear();
  if (!war_probe_territory_fresh || war_probe_territory_tables >= 3 || war_probe_territories.empty()
      || war_probe_owners.empty() || war_probe_takeovers.empty()
      || now - war_probe_territory_ready < std::chrono::seconds(20))
    return;
  war_probe_territory_fresh = false;
  ++war_probe_territory_tables;
  std::vector<std::pair<int64_t, std::string>> order;
  for (const auto& [id, territory] : war_probe_territories)
    order.emplace_back(id, WarProbeTerritoryName(id));
  std::ranges::sort(order, [&](const auto& a, const auto& b) {
    const auto ta = war_probe_territories[a.first].tier, tb = war_probe_territories[b.first].tier;
    return ta != tb ? ta < tb : a.second < b.second;
  });
  int unknown = 0;
  for (const auto& [id, owner] : war_probe_owners)
    unknown += owner != 0 && !war_probe_owner_tags.contains(owner) ? 1 : 0;
  spdlog::info("[WarProbe] territories, table {}: {} territories, {} owners ({} without a known tag), {} takeovers",
               war_probe_territory_tables, war_probe_territories.size(), war_probe_owners.size(), unknown,
               war_probe_takeovers.size());
  for (const auto& [id, name] : order) {
    const auto& territory = war_probe_territories[id];
    std::string systems;
    for (const auto system : territory.systems)
      systems += (systems.empty() ? "" : ",") + std::to_string(system);
    std::string plan;
    int64_t     next = 0;
    for (const auto& period : territory.periods) {
      plan += std::format("{}{} {:02}:00 UTC {} min (region {}, type {})", plan.empty() ? "" : "; ",
                          period.weekday() >= 0 && period.weekday() < 7 ? kWarProbeWeekdays[period.weekday()] : "?",
                          period.starthour(), period.duration(), period.region(), period.type());
      if (const auto window = WarProbeNextWindow(period, unix_now); window && (!next || window < next))
        next = window;
    }
    const auto  owner    = war_probe_owners.find(id);
    const auto  takeover = war_probe_takeovers.find(id);
    spdlog::info("[WarProbe]   '{}' ({}) tier {}, owner {}, systems {}; plan {}; next {} ({}); last listed {}",
                 name, id, territory.tier, WarProbeOwnerTag(owner != war_probe_owners.end() ? owner->second : 0),
                 systems.empty() ? "none" : systems, plan.empty() ? "none" : plan, WarProbeLocal(next),
                 next ? WarProbeFromNow(next, unix_now) : "-",
                 takeover != war_probe_takeovers.end()
                     ? WarProbeLocal(takeover->second.start) + " to " + WarProbeLocal(takeover->second.end)
                           + " score" + WarProbeScores(takeover->second)
                     : std::string("none"));
  }
}

// The name of the system whose message holds `node` as a number; the system id itself when that is one.
std::string WarProbeSystemOf(uint64_t node)
{
  if (const auto found = war_probe_systems.find(static_cast<int64_t>(node)); found != war_probe_systems.end())
    return "'" + found->second.name + "'";
  std::vector<uint8_t> encoded;
  for (auto value = node; ; value >>= 7) {
    encoded.push_back(static_cast<uint8_t>((value & 0x7F) | (value > 0x7F ? 0x80 : 0)));
    if (value <= 0x7F)
      break;
  }
  for (const auto& [id, system] : war_probe_systems)
    if (!std::ranges::search(system.raw, encoded).empty())
      return "'" + system.name + "' (by its node)";
  return "unknown";
}

// Systems: field 1 per system, with its id (1) and properties (5) of key (1) and value (2).
void WarProbeSystems(std::span<const uint8_t> span)
{
  for (const auto& entry : WarProbeFields(span)) {
    if (entry.number != 1 || entry.wire != 2)
      continue;
    WarProbeSystem system;
    int64_t        id = 0;
    for (const auto& field : WarProbeFields(entry.bytes)) {
      if (field.number == 1 && field.wire == 0)
        id = static_cast<int64_t>(field.value);
      if (field.number == 5 && field.wire == 2) {
        std::string key, value;
        for (const auto& part : WarProbeFields(field.bytes))
          (part.number == 1 ? key : value) = part.wire == 2 ? WarProbeText(part.bytes) : std::string();
        if (key == "name")
          system.name = value;
      }
    }
    if (id != 0 && war_probe_systems.size() < 400) {
      system.raw.assign(entry.bytes.begin(), entry.bytes.end());
      war_probe_systems[id] = std::move(system);
    }
  }
}

// Stations: field 1 per station, its address (3: system 2, node 3, server 4) and owner (10).
void WarProbeStations(std::span<const uint8_t> span)
{
  for (const auto& entry : WarProbeFields(span)) {
    if (entry.number != 1 || entry.wire != 2 || war_probe_station_lines >= kWarProbeSeenLines)
      continue;
    uint64_t    system = 0, node = 0;
    std::string owner;
    for (const auto& field : WarProbeFields(entry.bytes)) {
      if (field.number == 3 && field.wire == 2)
        for (const auto& part : WarProbeFields(field.bytes)) {
          if (part.number == 2)
            system = part.value;
          if (part.number == 3)
            node = part.value;
        }
      if (field.number == 10 && field.wire == 2)
        owner = WarProbeText(field.bytes);
    }
    if (owner.empty() && system == 0)
      continue;
    ++war_probe_station_lines;
    spdlog::info("[WarProbe] station seen: {} in system {} ({}), node {}", WarProbeWho(owner), system,
                 WarProbeSystemOf(system), node);
  }
}

// Player lists: field 1 per node, its id (1) and the players (2, field 1 each; "None" for an empty place).
void WarProbeContainers(std::span<const uint8_t> span)
{
  for (const auto& entry : WarProbeFields(span)) {
    if (entry.number != 1 || entry.wire != 2 || war_probe_container_lines >= kWarProbeSeenLines)
      continue;
    uint64_t                 node = 0;
    std::vector<std::string> players;
    int                      empty = 0;
    for (const auto& field : WarProbeFields(entry.bytes)) {
      if (field.number == 1 && field.wire == 0)
        node = field.value;
      if (field.number == 2 && field.wire == 2)
        for (const auto& part : WarProbeFields(field.bytes))
          if (part.number == 1 && part.wire == 2) {
            auto user = WarProbeText(part.bytes);
            if (user == "None" || user.empty())
              ++empty;
            else
              players.push_back(std::move(user));
          }
    }
    if (players.empty())
      continue;
    ++war_probe_container_lines;
    std::string who;
    for (const auto& player : players)
      who += (who.empty() ? "" : ", ") + WarProbeWho(player);
    const auto hud = WarProbeHud();
    spdlog::info("[WarProbe] players at node {} (system {}, HUD '{}'): {} of {} places: {}", node,
                 WarProbeSystemOf(node), hud, players.size(), players.size() + empty, who);
    if (war_probe_pending.size() < 40)
      war_probe_pending.push_back({node, {}, hud, std::move(players), WarProbeClock::now()});
  }
}

// --- Fleets in a system (round 5) ---

constexpr int kWarProbeFleetLines = 60;
int           war_probe_fleet_lines = 0;
int           war_probe_fleet_lists = 0;
WarProbeClock::time_point war_probe_hulls_at{};

// The hull types by hull id, filled on the game thread from the own fleets' specs as far as they are known.
auto& war_probe_hull_mutex = *new std::mutex;
auto& war_probe_hull_types = *new std::map<int64_t, int32_t>;

std::string WarProbeHullOf(int64_t hull)
{
  static constexpr const char* kTypes[] = {"interceptor", "survey", "explorer", "battleship", "defense", "armada"};
  std::scoped_lock lock(war_probe_hull_mutex);
  const auto       found = war_probe_hull_types.find(hull);
  if (found == war_probe_hull_types.end() || found->second < 0 || found->second > 5)
    return std::to_string(hull);
  return std::format("{} {}", hull, kTypes[found->second]);
}

// A fleet list: the fleets by kind, and each player fleet with what it holds.
void WarProbeFleets(std::span<const uint8_t> span)
{
  std::map<uint64_t, int>  kinds;
  std::vector<std::string> players;
  int                      total = 0;
  const auto               hud   = WarProbeHud();
  for (const auto& entry : WarProbeFields(span)) {
    if (entry.number != 1 || entry.wire != 2)
      continue;
    for (const auto& value : WarProbeFields(entry.bytes)) {
      if (value.number != 2 || value.wire != 2)
        continue;
      ++total;
      std::string           user;
      uint64_t              kind = 0, state = 0, system = 0;
      std::vector<uint64_t> hulls;
      std::string           numbers;
      for (const auto& field : WarProbeFields(value.bytes)) {
        if (field.number == 1 && field.wire == 2)
          user = WarProbeText(field.bytes);
        else if (field.number == 2 && field.wire == 0)
          state = field.value;
        else if (field.number == 6 && field.wire == 0)
          kind = field.value;
        else if (field.number == 5 && field.wire == 2) {
          for (const auto& part : WarProbeFields(field.bytes))
            if (part.number == 2 && part.wire == 0)
              system = part.value;
        } else if (field.number == 12 && field.wire == 2) {
          size_t at = 0;
          for (uint64_t hull = 0; at < field.bytes.size() && WarProbeVarint(field.bytes, at, hull);)
            hulls.push_back(hull);
        } else if (field.wire == 0 && field.value < 100000 && field.number != 2 && field.number != 6) {
          numbers += std::format(" {}:{}", field.number, field.value);
        }
      }
      ++kinds[kind];
      // Players' fleets carry their owner's user id; the game's own (hostiles, marauders) a short key.
      const bool player = user.size() >= 30 && user.find('_') == std::string::npos;
      if (!player)
        continue;
      players.push_back(user);
      if (war_probe_fleet_lines >= kWarProbeFleetLines)
        continue;
      ++war_probe_fleet_lines;
      std::string hull_text;
      for (const auto hull : hulls)
        hull_text += (hull_text.empty() ? "" : ", ") + WarProbeHullOf(static_cast<int64_t>(hull));
      spdlog::info("[WarProbe]   fleet of {}: kind {}, state {}, system {}, hulls [{}], numbers{}", WarProbeWho(user),
                   kind, state, system, hull_text, numbers);
    }
  }
  std::string by_kind;
  for (const auto& [kind, count] : kinds)
    by_kind += std::format(" {}:{}", kind, count);
  if (war_probe_fleet_lists++ < 30)
    spdlog::info("[WarProbe] fleet list ({} bytes, HUD '{}'): {} fleets, by kind{}; {} of players", span.size(), hud,
                 total, by_kind, players.size());
  if (!players.empty() && war_probe_pending.size() < 40)
    war_probe_pending.push_back({0, std::format("fleet list of {} player fleets", players.size()), hud,
                                 std::move(players), WarProbeClock::now()});
}

// The own fleets' hull types, so the fleet lines can name the type of hulls the player has too.
void WarProbeOwnHulls()
{
  auto* manager = FleetsManager::Existing();
  if (!manager || !manager->HasFleetService())
    return;
  std::map<int64_t, int32_t> found;
  for (int32_t index = 0; index < 10; ++index) {
    auto* fleet = manager->GetFleetPlayerData(index);
    auto* hull  = fleet ? fleet->Hull() : nullptr;
    if (hull)
      found[hull->id()] = static_cast<int32_t>(hull->Type());
  }
  std::scoped_lock lock(war_probe_hull_mutex);
  war_probe_hull_types.insert(found.begin(), found.end());
}

// --- Server data ---

const WarProbeKind* WarProbeFind(int32_t kind)
{
  for (const auto& entry : kWarProbeKinds)
    if (entry.kind == kind)
      return &entry;
  return nullptr;
}

void WarProbeGroup(EntityGroup* entity_group)
{
  auto* bytes = entity_group ? entity_group->Group() : nullptr;
  if (!bytes)
    return;
  const auto number = static_cast<int32_t>(entity_group->Type());
  const auto span   = bytes->Span();
  ++war_probe_counts[number];
  WarProbePendingCheck();
  if (war_probe_kinds_seen.insert(number).second)
    spdlog::info("[WarProbe] first server data of kind {} ({} bytes, section {})", number, span.size(),
                 static_cast<int32_t>(Hub::CurrentSection()));
  switch (number) {
  case 0:
    WarProbeProfiles(span);
    break;
  case 57:
    WarProbeScan(span);
    break;
  case 71:
    WarProbeAlliances(span);
    break;
  case 221:
    WarProbeReport(span);
    break;
  case 241:
    WarProbeStations(span);
    break;
  case 242:
    WarProbeSystems(span);
    break;
  case 244:
    WarProbeContainers(span);
    break;
  case 248:
    WarProbeFleets(span);
    break;
  case 96:
  case 97:
  case 98:
  case 99:
  case 100:
    WarProbeTerritoryData(number, span);
    break;
  default:
    break;
  }
  const auto* kind = WarProbeFind(number);
  if (!kind || war_probe_dumped[number] >= kind->dumps)
    return;
  const auto  count = ++war_probe_dumped[number];
  std::string text;
  if (!WarProbeRaw(span, 0, text, kind->limit))
    text = "<no message>";
  spdlog::info("[WarProbe] {} ({}) #{}, {} bytes, section {}: {}", kind->name, number, count, span.size(),
               static_cast<int32_t>(Hub::CurrentSection()), text);
}

void WarProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                         ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups()))
      WarProbeGroup(group);
  return original(_this, parsing_context, service_response, method);
}

// --- Toasts ---

std::string WarProbeFieldsOf(il2cpp::Object* object, int depth);

// Round 6 (21.12.), for a notification when the player is attacked: every attack banner (incoming attack, faction
// attack, fleet battle, station battle, armada attack) as it comes, with its data's fields; at most 40, the other
// banners as before.
constexpr int kWarProbeAttackToasts = 40;
int           war_probe_attack_toasts = 0;

bool WarProbeAttackToast(ToastState state)
{
  return state == ToastState::IncomingAttack || state == ToastState::IncomingAttackFaction
         || state == ToastState::FleetBattle || state == ToastState::StationBattle
         || state == ToastState::ArmadaIncomingAttack;
}

void WarProbe_EnqueueToast_Hook(auto original, ToastObserver* _this, Toast* toast)
{
  const bool attack = toast && WarProbeAttackToast(toast->State());
  if (attack && war_probe_attack_toasts < kWarProbeAttackToasts) {
    ++war_probe_attack_toasts;
    std::string line = std::format("[WarProbe] attack banner, state {} at {}, section {}:",
                                   static_cast<int32_t>(toast->State()), WarProbeLocal(WarProbeNow()),
                                   static_cast<int32_t>(Hub::CurrentSection()));
    if (auto* parameters = toast->TextParameters())
      for (auto* parameter : il2cpp::Items(parameters))
        if (parameter && il2cpp::ClassName(parameter->klass).ends_with("String"))
          line += " \"" + il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(parameter)) + "\"";
    spdlog::info("{}", line);
    auto* data = toast->Data();
    spdlog::info("[WarProbe]   its data {}: {}", data ? il2cpp::ClassName(data->klass) : std::string("none"),
                 WarProbeFieldsOf(data, 2));
  } else if (toast && !attack && war_probe_toasts < kWarProbeToasts) {
    ++war_probe_toasts;
    auto*       data = toast->Data();
    std::string line = std::format("[WarProbe] toast state {}, data {}", static_cast<int32_t>(toast->State()),
                                   data ? il2cpp::ClassName(data->klass) : std::string("none"));
    if (auto* parameters = toast->TextParameters())
      for (auto* parameter : il2cpp::Items(parameters)) {
        if (!parameter)
          continue;
        const auto type = il2cpp::ClassName(parameter->klass);
        line += type.ends_with("String") ? " \"" + il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(parameter)) + "\""
                                         : " <" + type + ">";
      }
    spdlog::info("{}", line);
  }
  return original(_this, toast);
}

// --- Texts in the galaxy and system views ---

struct WarProbeTransform : unity::Transform {
  unity::Vector3 Position()
  { return Get<"position", unity::Vector3>(); }
};

struct WarProbeCamera : unity::Component {
  using Class = il2cpp::Class<"UnityEngine.CoreModule", "UnityEngine", "Camera">;

  static WarProbeCamera* Main()
  { return Class::Get<"main", WarProbeCamera*>(); }
  static il2cpp::Array<WarProbeCamera*>* All()
  { return Class::Get<"allCameras", il2cpp::Array<WarProbeCamera*>*>(); }
  unity::Vector3 ToScreen(unity::Vector3 position)
  { return Call<"WorldToScreenPoint", unity::Vector3(unity::Vector3)>(position); }
  unity::Vector3 ToWorld(unity::Vector3 position)
  { return Call<"ScreenToWorldPoint", unity::Vector3(unity::Vector3)>(position); }
  bool Orthographic()
  { return Get<"orthographic", bool>(); }
  float OrthographicSize()
  { return Get<"orthographicSize", float>(); }
  float FieldOfView()
  { return Get<"fieldOfView", float>(); }
};

struct WarProbeCanvas : unity::Canvas {
  enum class Mode : int32_t {
    Overlay = 0,
    Camera  = 1,
    World   = 2,
  };
  Mode RenderMode()
  { return Get<"renderMode", Mode>(); }
  WarProbeCanvas* Root()
  { return Get<"rootCanvas", WarProbeCanvas*>(); }
  WarProbeCamera* WorldCamera()
  { return Get<"worldCamera", WarProbeCamera*>(); }
};

struct WarProbeLegacyText : unity::Behaviour {
  using Class = il2cpp::Class<"UnityEngine.UI", "UnityEngine.UI", "Text">;
  std::string Value()
  { return il2cpp::ToUtf8(Get<"text", Il2CppString*>()); }
};

struct WarProbeTextMesh : unity::Component {
  using Class = il2cpp::Class<"UnityEngine.TextRenderingModule", "UnityEngine", "TextMesh">;
  std::string Value()
  { return il2cpp::ToUtf8(Get<"text", Il2CppString*>()); }
};

std::string WarProbeName(unity::Component* component)
{
  auto* object = component ? component->gameObject() : nullptr;
  return object ? object->Name() : std::string("?");
}

std::string WarProbePath(unity::Transform* transform)
{
  std::string path;
  for (int i = 0; transform && i < 4; ++i, transform = transform->parent()) {
    auto* object = transform->gameObject();
    path         = (object ? object->Name() : std::string("?")) + (path.empty() ? "" : "/" + path);
  }
  return path;
}

// The cameras' positions and sizes added up: a change of more than 3 % is a zoom or a move of the view.
float WarProbeCameraSum()
{
  auto* cameras = WarProbeCamera::All();
  if (!cameras)
    return 0;
  float sum = 0;
  for (auto* camera : il2cpp::Items(cameras)) {
    auto* transform = camera ? static_cast<WarProbeTransform*>(camera->transform()) : nullptr;
    if (!transform)
      continue;
    const auto position = transform->Position();
    sum += std::fabs(position.x) + std::fabs(position.y) + std::fabs(position.z) +
           (camera->Orthographic() ? camera->OrthographicSize() : camera->FieldOfView());
  }
  return sum;
}

void WarProbeCameras()
{
  auto* cameras = WarProbeCamera::All();
  auto* main    = WarProbeCamera::Main();
  if (!cameras)
    return;
  for (auto* camera : il2cpp::Items(cameras)) {
    auto* transform = camera ? static_cast<WarProbeTransform*>(camera->transform()) : nullptr;
    if (!transform)
      continue;
    const auto position = transform->Position();
    spdlog::info("[WarProbe]   camera \"{}\"{} at {:.1f} {:.1f} {:.1f}, {} {:.2f}", WarProbeName(camera),
                 camera == main ? " (main)" : "", position.x, position.y, position.z,
                 camera->Orthographic() ? "orthographic size" : "field of view",
                 camera->Orthographic() ? camera->OrthographicSize() : camera->FieldOfView());
  }
}

// The kind of a text object: its path without the clone marks, so equal widgets count as one kind.
std::string WarProbeKindOf(const std::string& path)
{
  std::string kind = path;
  for (auto at = kind.find("(Clone)"); at != std::string::npos; at = kind.find("(Clone)"))
    kind.erase(at, 7);
  return kind;
}

void WarProbeTexts(SectionID section)
{
  auto* texts = unity::FindObjectsOfType<unity::TMP_Text>();
  if (!texts)
    return;
  auto* main = WarProbeCamera::Main();
  spdlog::info("[WarProbe] texts in section {}, snapshot {}, {} text objects, screen {}x{}",
               static_cast<int32_t>(section), war_probe_shots[static_cast<int32_t>(section)],
               il2cpp::Items(texts).size(), unity::Screen::width(), unity::Screen::height());
  WarProbeCameras();
  std::map<std::string, int> kinds;
  size_t                     logged = 0;
  for (auto* text : il2cpp::Items(texts)) {
    if (!text)
      continue;
    auto* object = text->gameObject();
    if (!object || !object->activeInHierarchy())
      continue;
    auto value = text->text();
    if (value.empty())
      continue;
    auto*      transform = static_cast<WarProbeTransform*>(text->transform());
    const auto path      = WarProbePath(transform);
    const auto kind      = WarProbeKindOf(path);
    if (++kinds[kind] > kWarProbeTextsPerKind || logged >= kWarProbeTextsPerShot)
      continue;
    ++logged;
    if (value.size() > 50)
      value = value.substr(0, 50) + "…";
    auto* canvas = transform ? transform->FindInParents<WarProbeCanvas>() : nullptr;
    auto* root   = canvas ? canvas->Root() : nullptr;
    if (!root)
      root = canvas;
    const auto mode   = root ? root->RenderMode() : WarProbeCanvas::Mode::World;
    auto*      camera = root && mode != WarProbeCanvas::Mode::Overlay ? root->WorldCamera() : nullptr;
    if (!camera && mode != WarProbeCanvas::Mode::Overlay)
      camera = main;
    const auto world  = transform ? transform->Position() : unity::Vector3{};
    const auto screen = mode == WarProbeCanvas::Mode::Overlay ? world
                        : camera                              ? camera->ToScreen(world)
                                                              : unity::Vector3{};
    spdlog::info("[WarProbe]   \"{}\" {} {} enabled {} alpha {:.2f} canvas \"{}\" mode {} camera \"{}\" world {:.1f} "
                 "{:.1f} {:.1f} screen {:.0f} {:.0f} {:.1f}",
                 value, il2cpp::ClassName(text->klass), path, text->enabled() ? "yes" : "no",
                 text->Get<"alpha", float>(), root ? WarProbeName(root) : std::string("none"),
                 static_cast<int32_t>(mode), camera ? WarProbeName(camera) : std::string("none"), world.x, world.y,
                 world.z, screen.x, screen.y, screen.z);
  }
  std::string counts;
  for (const auto& [kind, count] : kinds)
    counts += std::format("\n    {} x {}", count, kind);
  spdlog::info("[WarProbe]   text kinds:{}", counts);
  int         legacy = 0;
  std::string legacy_examples;
  if (auto* others = unity::FindObjectsOfType<WarProbeLegacyText>())
    for (auto* other : il2cpp::Items(others))
      if (other && ++legacy <= 5)
        legacy_examples += std::format(" \"{}\" ({})", other->Value().substr(0, 40),
                                       WarProbePath(other->transform()));
  int         meshes = 0;
  std::string mesh_examples;
  if (auto* others = unity::FindObjectsOfType<WarProbeTextMesh>())
    for (auto* other : il2cpp::Items(others))
      if (other && ++meshes <= 5)
        mesh_examples += std::format(" \"{}\" ({})", other->Value().substr(0, 40), WarProbePath(other->transform()));
  spdlog::info("[WarProbe]   Unity UI texts {}:{}; text meshes {}:{}", legacy, legacy_examples, meshes,
               mesh_examples);
}

// --- The galaxy's star widgets (round 4) ---

constexpr int kWarProbeGalaxyLines = 40;
int           war_probe_galaxy_lines   = 0;
int           war_probe_widget_dumps   = 0;
bool          war_probe_galaxy_dumped  = false;
auto&         war_probe_galaxy_shown   = *new std::string;
WarProbeClock::time_point war_probe_galaxy_at{};

// A simple field's value as text, empty for other types.
std::string WarProbeSimple(const Il2CppType* type, const char* data)
{
  if (!type || type->byref)
    return {};
  auto*      klass = il2cpp_class_from_type(type);
  const auto kind  = type->type;
  if (kind == IL2CPP_TYPE_STRING) {
    Il2CppString* text = nullptr;
    std::memcpy(&text, data, sizeof(text));
    return text ? "\"" + il2cpp::ToUtf8(text) + "\"" : "null";
  }
  if (kind == IL2CPP_TYPE_BOOLEAN)
    return *reinterpret_cast<const bool*>(data) ? "yes" : "no";
  if (kind == IL2CPP_TYPE_R4)
    return std::format("{:g}", *reinterpret_cast<const float*>(data));
  if (kind == IL2CPP_TYPE_R8)
    return std::format("{:g}", *reinterpret_cast<const double*>(data));
  const auto name = klass ? il2cpp::ClassName(klass) : std::string();
  if (kind == IL2CPP_TYPE_VALUETYPE && (name == "UnityEngine.Vector3" || name == "UnityEngine.Vector2")) {
    float xyz[3]{};
    std::memcpy(xyz, data, name.back() == '3' ? 12 : 8);
    return std::format("({:g} {:g}{})", xyz[0], xyz[1], name.back() == '3' ? std::format(" {:g}", xyz[2]) : "");
  }
  const bool number = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
                      || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
  if (!number)
    return {};
  uint32_t   alignment = 0;
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return "?";
  int64_t value = 0;
  std::memcpy(&value, data, static_cast<size_t>(size));
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return std::to_string(value);
}

// An object's instance fields: simple values, references by class (and name for Unity objects); references whose
// class sounds like data followed `depth` levels.
std::string WarProbeFieldsOf(il2cpp::Object* object, int depth)
{
  if (!object)
    return "null";
  const auto class_name = il2cpp::ClassName(object->klass);
  std::string text      = class_name + " {";
  bool        first     = true;
  for (auto* klass = object->klass; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto name = il2cpp::ClassName(klass);
    if (name.starts_with("UnityEngine.") || name == "System.Object")
      break;
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
      if (!field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
        continue;
      const auto* data  = reinterpret_cast<const char*>(object) + field->offset;
      auto        value = WarProbeSimple(field->type, data);
      if (value.empty()) {
        auto* type_class = il2cpp_class_from_type(field->type);
        if (type_class && !il2cpp_class_is_valuetype(type_class)) {
          il2cpp::Object* reference = nullptr;
          std::memcpy(&reference, data, sizeof(reference));
          const auto kind = reference ? il2cpp::ClassName(reference->klass) : std::string();
          if (!reference) {
            value = "null";
          } else if (auto* component = reference->As<unity::Component>(); component && unity::Alive(reference)) {
            auto* owner = component->gameObject();
            value       = std::format("({} on '{}')", kind, owner ? owner->Name() : std::string("?"));
          } else if (auto* game_object = reference->As<unity::GameObject>(); game_object && unity::Alive(reference)) {
            value = std::format("(GameObject '{}')", game_object->Name());
          } else if (depth > 0
                     && (kind.find("Data") != std::string::npos || kind.find("Context") != std::string::npos
                         || kind.find("Node") != std::string::npos || kind.find("System") != std::string::npos
                         || kind.find("Star") != std::string::npos)
                     && !kind.starts_with("System.")) {
            value = WarProbeFieldsOf(reference, depth - 1);
          } else {
            value = "(" + kind + ")";
          }
        } else {
          value = "(" + (type_class ? il2cpp::ClassName(type_class) : std::string("?")) + ")";
        }
      }
      text += std::format("{}{}={}", first ? "" : ", ", field->name, value);
      first = false;
      if (text.size() > 5000)
        return text + " ...}";
    }
  }
  return text + "}";
}

// The components on `object` itself, each with its fields.
void WarProbeComponents(unity::GameObject* object, const std::string& what)
{
  auto* components = object ? object->GetComponentsInChildren<unity::Component>(true) : nullptr;
  if (!components)
    return;
  auto* own = object->transform();
  for (auto* component : il2cpp::Items(components)) {
    if (!component || component->transform() != own)
      continue;
    spdlog::info("[WarProbe] {}: {}", what, WarProbeFieldsOf(component, 2));
  }
}

int war_probe_context_dumps = 0;

// A field's object, found by name up the class chain; null when there is none.
il2cpp::Object* WarProbeFieldObject(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (auto* field = il2cpp_class_get_field_from_name(klass, name)) {
      il2cpp::Object* value = nullptr;
      std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
      return value;
    }
  return nullptr;
}

// What a star widget holds for its system: its context and cached name.
void WarProbeWidgetData(unity::GameObject* object, const std::string& label)
{
  auto* components = object->GetComponentsInChildren<unity::Component>(true);
  if (!components)
    return;
  for (auto* component : il2cpp::Items(components)) {
    if (!component || component->transform() != object->transform()
        || il2cpp::ClassName(component->klass) != "Digit.Prime.Navigation.NavigationStarEntityWidget")
      continue;
    for (const char* name : {"m_context", "m_untypedContext", "_territoryContext"})
      spdlog::info("[WarProbe] star widget '{}' {}: {}", label, name,
                   WarProbeFieldsOf(WarProbeFieldObject(component, name), 3));
    auto* cached = reinterpret_cast<Il2CppString*>(WarProbeFieldObject(component, "_cachedStarName"));
    spdlog::info("[WarProbe] star widget '{}' _cachedStarName: {}", label,
                 cached ? "\"" + il2cpp::ToUtf8(cached) + "\"" : std::string("null"));
  }
}

WarProbeCamera* WarProbeNamedCamera(std::string_view name)
{
  auto* cameras = WarProbeCamera::All();
  if (!cameras)
    return nullptr;
  for (auto* camera : il2cpp::Items(cameras))
    if (camera && WarProbeName(camera) == name)
      return camera;
  return nullptr;
}

// Where a shown star widget's star lies: its screen point, cast from the main camera onto z=0 and y=0.
std::string WarProbeStarPlace(unity::Transform* widget)
{
  auto* main = WarProbeCamera::Main();
  auto* ui   = WarProbeNamedCamera("UICamera");
  if (!main || !ui)
    return "no camera";
  const auto screen = ui->ToScreen(static_cast<WarProbeTransform*>(widget)->Position());
  const auto near   = main->ToWorld({screen.x, screen.y, 10});
  const auto far    = main->ToWorld({screen.x, screen.y, 1000});
  const unity::Vector3 direction{far.x - near.x, far.y - near.y, far.z - near.z};
  std::string text = std::format("screen {:.0f} {:.0f}", screen.x, screen.y);
  if (std::fabs(direction.z) > 1e-4F) {
    const auto t = -near.z / direction.z;
    text += std::format(", on z=0 at {:.1f} {:.1f}", near.x + t * direction.x, near.y + t * direction.y);
  }
  if (std::fabs(direction.y) > 1e-4F) {
    const auto t = -near.y / direction.y;
    text += std::format(", on y=0 at {:.1f} {:.1f}", near.x + t * direction.x, near.z + t * direction.z);
  }
  return text;
}

// The galaxy view's star widgets: their components once, then which systems have one as the zoom changes.
void WarProbeGalaxy(WarProbeClock::time_point now)
{
  if (war_probe_galaxy_lines >= kWarProbeGalaxyLines || now - war_probe_galaxy_at < std::chrono::seconds(2))
    return;
  war_probe_galaxy_at = now;
  auto* galaxy = unity::GameObject::Find("NavigationOverlay_Canvas/GalaxyView");
  auto* root   = galaxy ? galaxy->transform() : nullptr;
  if (!root)
    return;
  if (!war_probe_galaxy_dumped) {
    war_probe_galaxy_dumped = true;
    WarProbeComponents(galaxy, "galaxy view component");
    if (auto* parent = root->parent())
      WarProbeComponents(parent->gameObject(), "galaxy canvas component");
  }
  int32_t     on = 0;
  std::string names;
  int32_t     listed = 0;
  for (auto* widget : root->Children()) {
    auto* object = widget ? widget->gameObject() : nullptr;
    if (!object || !object->activeSelf() || !object->NameIs("StarWidgetV2(Clone)"))
      continue;
    ++on;
    auto* label_at = widget->Find("NameAndResources/SystemLabel");
    auto* owner    = label_at ? label_at->gameObject() : nullptr;
    auto* label    = owner ? owner->GetComponent<unity::TextMeshProUGUI>() : nullptr;
    const bool shown = label && label->enabled();
    if (label && shown && war_probe_widget_dumps < 2) {
      ++war_probe_widget_dumps;
      const auto what = std::format("star widget '{}' component", label->text());
      WarProbeComponents(object, what);
      if (auto* label_object = label->gameObject())
        if (auto* parent = label_object->transform()->parent())
          WarProbeComponents(parent->gameObject(), what + " NameAndResources");
    }
    if (label && shown && war_probe_context_dumps < 3) {
      ++war_probe_context_dumps;
      WarProbeWidgetData(object, label->text());
    }
    if (label && listed < 40) {
      ++listed;
      names += std::format("{}{}{}", names.empty() ? "" : ", ", label->text(), shown ? "" : " (hidden)");
    }
  }
  const auto shown = std::format("{} star widgets on: {}", on, names);
  if (shown == war_probe_galaxy_shown)
    return;
  war_probe_galaxy_shown = shown;
  ++war_probe_galaxy_lines;
  auto*      main      = WarProbeCamera::Main();
  auto*      transform = main ? static_cast<WarProbeTransform*>(main->transform()) : nullptr;
  const auto position  = transform ? transform->Position() : unity::Vector3{};
  const auto angles = transform ? transform->Get<"eulerAngles", unity::Vector3>() : unity::Vector3{};
  spdlog::info("[WarProbe] galaxy, main camera at {:.1f} {:.1f} {:.1f}, turned {:.1f} {:.1f} {:.1f}, field of view "
               "{:.1f}: {}",
               position.x, position.y, position.z, angles.x, angles.y, angles.z,
               main ? main->FieldOfView() : 0.0F, shown);
  // Where a few shown systems' stars lie: always Littledove, Iaswo and Rua when shown, else the first shown ones.
  int32_t placed = 0;
  for (auto* widget : root->Children()) {
    auto* object = widget ? widget->gameObject() : nullptr;
    if (!object || !object->activeSelf() || !object->NameIs("StarWidgetV2(Clone)"))
      continue;
    auto* label_at = widget->Find("NameAndResources/SystemLabel");
    auto* owner    = label_at ? label_at->gameObject() : nullptr;
    auto* label    = owner ? owner->GetComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label || !label->enabled())
      continue;
    const auto name   = label->text();
    const bool wanted = name.starts_with("Littledove") || name.starts_with("Iaswo") || name.starts_with("Rua");
    if (!wanted && placed >= 3)
      continue;
    ++placed;
    spdlog::info("[WarProbe]   star '{}': {}", name, WarProbeStarPlace(widget));
  }
}

// --- Fleets shown in the system view (round 7) ---

struct WarProbeShown {
  std::string user;
  int32_t     state  = 0;
  bool        mining = false;
};

constexpr int kWarProbeShownLines = 150;
int           war_probe_shown_lines = 0;
auto&         war_probe_shown       = *new std::map<int64_t, WarProbeShown>;
WarProbeClock::time_point war_probe_shown_at{};
WarProbeClock::time_point war_probe_shown_summary{};

template <typename... A> void WarProbeShownLog(std::format_string<A...> format, A&&... args)
{
  if (war_probe_shown_lines >= kWarProbeShownLines)
    return;
  ++war_probe_shown_lines;
  spdlog::info("[WarProbe] {}", std::format(format, std::forward<A>(args)...));
}

void WarProbeFleetsShown(WarProbeClock::time_point now, bool system)
{
  if (now - war_probe_shown_at < std::chrono::seconds(1))
    return;
  war_probe_shown_at = now;
  std::map<int64_t, WarProbeShown> shown;
  int                              widgets = 0;
  if (system)
    for (auto* widget : unity::Instances<NavigationFleetWidget>()) {
      if (!unity::Alive(widget) || !widget->isActiveAndEnabled())
        continue;
      auto* fleet = widget->Context();
      if (!fleet)
        continue;
      ++widgets;
      if (fleet->FleetType() != DeployedFleetType::Player)
        continue;
      shown[fleet->Id()] = {il2cpp::ToUtf8(fleet->Get<"UserId", Il2CppString*>()),
                            static_cast<int32_t>(fleet->CurrentState()), fleet->Get<"IsMining", bool>()};
    }
  const auto hud = WarProbeHud();
  for (const auto& [id, fleet] : shown) {
    const auto before = war_probe_shown.find(id);
    if (before == war_probe_shown.end())
      WarProbeShownLog("  shown in '{}': fleet {} of {}, state {}, mining {}", hud, id, WarProbeWho(fleet.user),
                       fleet.state, fleet.mining);
    else if (before->second.state != fleet.state || before->second.mining != fleet.mining)
      WarProbeShownLog("  changed in '{}': fleet {} of {}, state {} -> {}, mining {}", hud, id,
                       WarProbeWho(fleet.user), before->second.state, fleet.state, fleet.mining);
  }
  for (const auto& [id, fleet] : war_probe_shown)
    if (!shown.contains(id))
      WarProbeShownLog("  gone from '{}': fleet {} of {}, last state {}", hud, id, WarProbeWho(fleet.user),
                       fleet.state);
  war_probe_shown = std::move(shown);
  if (system && now - war_probe_shown_summary >= std::chrono::seconds(10)) {
    war_probe_shown_summary = now;
    WarProbeShownLog("fleet widgets in '{}': {} shown, {} of players", hud, widgets, war_probe_shown.size());
  }
}

void WarProbeFrame()
{
  const auto now = WarProbeClock::now();
  if (now - war_probe_hud_at >= std::chrono::seconds(1)) {
    war_probe_hud_at = now;
    auto             hud = WarModeCurrentSystem();
    std::scoped_lock lock(war_probe_hud_mutex);
    war_probe_hud = std::move(hud);
  }
  if (now - war_probe_hulls_at >= std::chrono::seconds(10)) {
    war_probe_hulls_at = now;
    WarProbeOwnHulls();
  }
  if (now - war_probe_counted >= kWarProbeCountPeriod) {
    if (war_probe_counted != WarProbeClock::time_point{} && !war_probe_counts.empty()) {
      std::string line;
      for (const auto& [kind, count] : war_probe_counts)
        line += std::format(" {}:{}", kind, count);
      spdlog::info("[WarProbe] server data in the last 10 minutes by kind:{}", line);
      war_probe_counts.clear();
    }
    war_probe_counted = now;
  }
  WarProbeTerritoryFrame(now);
  const auto section = Hub::CurrentSection();
  WarProbeFleetsShown(now, section == SectionID::Navigation_System);
  if (section == SectionID::Navigation_Galaxy)
    WarProbeGalaxy(now);
  if (section != SectionID::Navigation_Galaxy && section != SectionID::Navigation_System)
    return;
  auto& shots = war_probe_shots[static_cast<int32_t>(section)];
  if (shots >= kWarProbeTextShots || now - war_probe_camera_at < kWarProbeCameraCheck)
    return;
  war_probe_camera_at = now;
  // A new view gets its snapshot at once; the same view one when the camera moved or zoomed, at most every 4 s.
  const auto sum   = WarProbeCameraSum();
  const auto limit = kWarProbeCameraChange * std::max(1.0F, war_probe_camera_sum);
  const bool moved = std::fabs(sum - war_probe_camera_sum) > limit;
  if (section == war_probe_section && (!moved || now - war_probe_texts_at < kWarProbeTextPeriod))
    return;
  war_probe_section    = section;
  war_probe_texts_at   = now;
  war_probe_camera_sum = sum;
  ++shots;
  WarProbeTexts(section);
}

bool InstallWarProbe()
{
  unity::Track<NavigationFleetWidget>();
  il2cpp::HookSet hooks("WarProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), WarProbe_ProcessResultInternal_Hook);
  IL2CPP_STAGE(hooks, ToastObserver::Class::Method("EnqueueToast"), WarProbe_EnqueueToast_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kWarProbe{"WarProbe", nullptr, InstallWarProbe, WarProbeFrame};
