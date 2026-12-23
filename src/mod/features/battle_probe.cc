// Battle read test for the planned Holodeck, built with the read tests only (-Dread-tests) and never part of a release.
// It collects the player's battles against hostiles in the folder community_patch_battle_probe:
//   - battles.tsv, one line for every battle, from the summary the server sends anyway: when, which ships, the result;
//   - <battle>.csv, the full report as the game's own export has it, once the player opens the report;
//   - <battle>.json beside it, the ship's tier and the crew's ranks at that time, which the report does not say.
// Battles with other players are left out. It asks the server for nothing, opens nothing and never clicks.

#include "features/battle_crew.h"
#include "features/battle_ship.h"
#include "features/battle_stats.h"
#include "features/battle_summary.h"
#include "features/features.h"
#include "features/player_roster.h"
#include "file.h"

#include "game/battle.h"
#include "game/server.h"

#include <il2cpp/il2cpp.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
using json = nlohmann::ordered_json;

constexpr std::string_view kBattleProbeFolder = "community_patch_battle_probe";
constexpr std::string_view kBattleProbeList   = "battles.tsv";

// A saved report whose crew and ship are still to be written, as the first look at them takes the roster a second.
struct BattleProbeCrew {
  int64_t                 id = 0;
  battle_summary::Summary summary;
};

// Game thread only; never freed, so nothing is torn down while the game exits.
struct BattleProbeState {
  // The battles looked at already; those in the list are read back from it at the start.
  std::set<int64_t>            listed;
  bool                         read = false;
  std::vector<BattleProbeCrew> crews;
};
auto& battle_probe = *new BattleProbeState;

// The folder, made when it is missing; empty when that fails.
std::filesystem::path BattleProbePath()
{
  const auto      path = File::Path(kBattleProbeFolder);
  std::error_code error;
  std::filesystem::create_directories(path, error);
  if (!error)
    return path;
  spdlog::warn("[BattleProbe] could not make the folder {}: {}", kBattleProbeFolder, error.message());
  return {};
}

// Writes a whole file in one step, so a crash leaves no half report behind.
bool BattleProbeWrite(const std::string& name, std::string_view text)
{
  const auto folder = BattleProbePath();
  if (folder.empty())
    return false;
  const auto path      = folder / name;
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
      spdlog::warn("[BattleProbe] could not write {}", name);
      return false;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::warn("[BattleProbe] could not write {}: {}", name, error.message());
  return !error;
}

bool BattleProbeHostile(BattleResultHeader* header)
{
  return battle_stats::KindOf(static_cast<int32_t>(header->Type()), header->IsPlayerStarbase(),
                              header->IsEnemyStarbase(), header->IsArmadaBattle(), header->IsPlayerVersusPlayer())
         == battle_stats::Kind::kHostile;
}

std::string BattleProbeHull(BattleResultHeader* header, int64_t id)
{
  auto* specs = header->specService();
  auto* hull  = specs ? specs->GetHull(id) : nullptr;
  return hull ? il2cpp::ToUtf8(hull->name()) : std::string();
}

// Adds the battles that are new in the game's list of the newest 300.
void BattleProbeListBattles()
{
  auto* manager = BattleResultsManager::Instance();
  auto* service = manager ? manager->service() : nullptr;
  auto* list    = service ? service->Headers() : nullptr;
  if (!list)
    return;
  auto& state = battle_probe;
  if (!state.read) {
    state.read = true;
    std::ifstream in(File::Path(kBattleProbeFolder) / kBattleProbeList, std::ios::binary);
    for (std::string line; std::getline(in, line);)
      state.listed.insert(std::strtoll(line.c_str(), nullptr, 10));
  }
  std::string added;
  size_t      count = 0;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list))) {
    if (!header || !state.listed.insert(header->Id()).second || !BattleProbeHostile(header))
      continue;
    auto*       enemy   = header->EnemyUserProfile();
    auto*       fleet   = header->playerFleetSummary();
    std::string hull_points;
    if (fleet)
      for (const auto points : fleet->FinalHullPoints())
        hull_points += (hull_points.empty() ? "" : ",") + std::to_string(points);
    added += std::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", header->Id(),
                         header->StartTime().UnixSeconds().value_or(0), static_cast<int32_t>(header->Type()),
                         header->IsPlayerWinner() ? "won" : "lost", header->PlayerFleetId(),
                         header->PlayerShipHullId(), BattleProbeHull(header, header->PlayerShipHullId()), hull_points,
                         header->EnemyShipHullId(), BattleProbeHull(header, header->EnemyShipHullId()),
                         enemy ? enemy->Level() : 0);
    ++count;
  }
  if (added.empty())
    return;
  const auto folder = BattleProbePath();
  if (folder.empty())
    return;
  const auto      path = folder / kBattleProbeList;
  std::error_code error;
  const bool      fresh = !std::filesystem::exists(path, error);
  std::ofstream   out(path, std::ios::binary | std::ios::app);
  if (fresh)
    out << "id\tstart\ttype\tresult\tfleet\thull\thull_name\thull_points_left\tenemy_hull\tenemy_hull_name"
           "\tenemy_level\n";
  out << added;
  out.flush();
  if (out)
    spdlog::info("[BattleProbe] {} battles added to the list", count);
  else
    spdlog::warn("[BattleProbe] could not write {}", kBattleProbeList);
}

// An officer of the crew with the rank and level the player has them at now.
json BattleProbeOfficer(const std::string& name, const battle_crew::Roster& roster)
{
  const auto* officer = battle_crew::detail::Find(roster, name);
  json        out     = {{"name", battle_crew::detail::Plain(name)}, {"found", officer != nullptr}};
  if (officer) {
    out["rank"]  = officer->rank + 1;
    out["level"] = officer->level;
  }
  return out;
}

void BattleProbeWriteCrews()
{
  auto& state = battle_probe;
  if (state.crews.empty())
    return;
  int32_t     version = 0;
  const auto* player  = PlayerRoster(version);
  if (!player)
    return;
  for (const auto& [id, summary] : std::exchange(state.crews, {})) {
    const auto& side = summary.sides[0];
    const auto* ship = battle_crew::detail::FindShip(player->ships, side.ship, side.ship_level);
    json        out  = {{"id", id}, {"ship", side.ship}, {"ship_level", side.ship_level}};
    out["ship_tier"] = ship ? json(ship->tier) : json(nullptr);
    out["bridge"]    = json::array();
    for (const auto& seat : summary.bridge)
      if (!seat.officer.empty())
        out["bridge"].push_back(BattleProbeOfficer(seat.officer, player->officers));
    // Only those that fired: the report names no others.
    out["below_deck"] = json::array();
    for (const auto& name : summary.below_deck)
      out["below_deck"].push_back(BattleProbeOfficer(name, player->officers));
    BattleProbeWrite(std::to_string(id) + ".json",
                     out.dump(2, ' ', false, json::error_handler_t::replace));
  }
}

void BattleProbeFrame()
{
  static Throttle throttle(std::chrono::seconds(3));
  if (!throttle.Due())
    return;
  BattleProbeListBattles();
  BattleProbeWriteCrews();
}

void BattleProbeReset()
{ battle_probe.crews.clear(); }
} // namespace

void BattleProbeSave(int64_t id, const std::string& text, const battle_summary::Summary& summary)
{
  const auto      name = std::to_string(id) + ".csv";
  std::error_code error;
  // Opened again later, the crew's ranks may be others than in the battle: the first look counts.
  if (std::filesystem::exists(File::Path(kBattleProbeFolder) / name, error) || !BattleProbeWrite(name, text))
    return;
  battle_probe.crews.push_back({id, summary});
  spdlog::info("[BattleProbe] report {} saved ({} bytes)", id, text.size());
}

const Feature kBattleProbe{"BattleProbe", nullptr, nullptr, BattleProbeFrame, BattleProbeReset};
