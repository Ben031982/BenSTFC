// [ngo] bridge: keeps "Die Brücke" up to date, a page beside the game for the browser (bridge.h, assets/bridge.html).
// The page is a file next to the game and loads a second file with the data every few seconds; nothing listens on a
// port and nothing leaves the computer. Both are only written once the page was opened from the NGO settings. The jobs
// and the names of what they work on come from what the server sends the game anyway; the rest is what other features
// read. It asks the server for nothing and never writes tokens, chat or names of other players. What happened last is
// kept in community_patch_bridge.toml, so that it is there again after a restart.

#include "features/bridge.h"

#include "config.h"
#include "features/features.h"
#include "features/overlay_host.h"
#include "file.h"

#include "game/fleet.h"
#include "game/server.h"

#include "embedded_bridge_page.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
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
namespace models  = Digit::PrimeServer::Models;
using BridgeClock = std::chrono::steady_clock;

constexpr std::string_view kBridgePage = "NGO-Bruecke.html";
constexpr std::string_view kBridgeData = "NGO-Bruecke-Daten.js";
constexpr std::string_view kBridgeKept = "community_patch_bridge.toml";
// How often the data is written; the page takes the game for closed when it is older than five times that. Events,
// chests and buffs are read less often, and not before the game has them.
constexpr auto kBridgePeriod = std::chrono::seconds(5);
constexpr auto kBridgeSlow   = std::chrono::seconds(20);
constexpr auto kBridgeLate   = std::chrono::seconds(30);

constexpr std::array<EntityGroup::Kind, 5> kBridgeKinds{EntityGroup::Kind::Jobs, EntityGroup::Kind::Ships,
                                                        EntityGroup::Kind::HullSpecs, EntityGroup::Kind::ResearchSpecs,
                                                        EntityGroup::Kind::BlueprintSpecs};

// Groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct BridgeBlob {
  EntityGroup::Kind    kind;
  std::vector<uint8_t> bytes;
};
std::mutex              bridge_mutex;
std::vector<BridgeBlob> bridge_pending;

// A job as the server sent it.
struct BridgeJob {
  bridge::JobKind kind = bridge::JobKind::kResearch;
  // What it works on: a research project, a station module, a hull or blueprint, a ship.
  int64_t     id    = 0;
  int64_t     level = 0;
  // How many more projects a bulk research holds.
  int32_t     more  = 0;
  std::time_t start = 0;
  std::time_t end   = 0;
};

// What the server sent. Game thread only; never freed, so nothing is torn down while the game exits.
struct BridgeState {
  std::vector<BridgeBlob>                                 decode;
  std::vector<BridgeJob>                                  jobs;
  std::map<int64_t, int64_t>                              ships;      // ship id -> hull id
  std::map<int64_t, int64_t>                              hulls;      // hull id -> the name's localization id
  std::map<int64_t, int64_t>                              research;   // project id -> the name's localization id
  std::map<int64_t, int64_t>                              blueprints; // blueprint id -> hull id
  std::map<std::pair<bridge::JobKind, int64_t>, std::string> names;
  bool                                                    jobs_changed = false;
  // The jobs last written to the log.
  std::string                                             jobs_logged;
  // What is read less often.
  briefing::Chests                   chests;
  std::vector<daily_reminders::Buff> buffs;
  std::vector<bridge::Event>         events;
  size_t                             free_chests = 0;
  BridgeClock::time_point            slow_read{};
  BridgeClock::time_point            view_since{};
  // The last look at the game, what happened since, and whose it is; no look yet without `looked`.
  bool                           looked = false;
  bridge::Look                   look;
  std::vector<bridge::Happening> happened;
  std::optional<int64_t>         account;
  bridge::Today                  today;
  // What the file holds.
  bridge::Data written;
};
auto& bridge_state = *new BridgeState;

// The page was opened, now or in an earlier session: keep its data up to date.
bool bridge_page_known   = false;
bool bridge_page_checked = false;

// --- The files ---

// Replaces the file in one step, so the browser never reads half of it. While the browser has the old one open that
// can fail; the next write a few seconds later makes up for it.
bool BridgeWrite(std::string_view name, std::string_view text)
{
  const auto path      = File::Path(name);
  auto       temporary = path;
  temporary += ".tmp";
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file) {
      spdlog::warn("[Bridge] could not write {}", name);
      return false;
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error)
    spdlog::debug("[Bridge] could not replace {}: {}", name, error.message());
  return !error;
}

// Puts this build's page there unless it already is.
bool BridgeWritePage()
{
  const std::string_view page(reinterpret_cast<const char*>(g_embeddedBridgePage), g_embeddedBridgePage_SIZE);
  {
    std::ifstream file(File::Path(kBridgePage), std::ios::binary);
    if (file && std::string(std::istreambuf_iterator<char>(file), {}) == page)
      return true;
  }
  if (!BridgeWrite(kBridgePage, page))
    return false;
  spdlog::info("[Bridge] wrote {} ({} bytes)", kBridgePage, page.size());
  return true;
}

// --- What the server sent ---

template <typename Response> bool BridgeParse(Response& response, const BridgeBlob& blob)
{
  if (response.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size())))
    return true;
  spdlog::warn("[Bridge] server data of kind {} does not parse ({} bytes)", static_cast<int32_t>(blob.kind),
               blob.bytes.size());
  return false;
}

// The jobs the page lists. Repairs of ships show with the ship, and the rest is no job of the player's.
std::optional<BridgeJob> BridgeReadJob(const models::Job& source)
{
  using bridge::JobKind;
  BridgeJob job{.start = static_cast<std::time_t>(source.starttime().seconds())};
  job.end = bridge::JobEnd(job.start, source.duration(), source.reductioninseconds());
  switch (source.type()) {
  case models::JOBTYPE_RESEARCH: {
    const auto& research = source.researchparams();
    job.kind             = JobKind::kResearch;
    job.id               = research.projectid();
    job.level            = research.level();
    if (research.projectids_size() > 0) {
      if (job.id == 0)
        job.id = research.projectids(0);
      job.more = research.projectids_size() - 1;
    }
    return job;
  }
  case models::JOBTYPE_STARBASECONSTRUCTION:
    job.kind  = JobKind::kBuilding;
    job.id    = source.starbaseconstructionparams().moduleid();
    job.level = source.starbaseconstructionparams().level();
    return job;
  case models::JOBTYPE_SHIPCONSTRUCTION:
    job.kind = JobKind::kShip;
    job.id   = source.shipconstructionparams().referenceid();
    return job;
  case models::JOBTYPE_SHIPTIERUP:
    job.kind  = JobKind::kTierUp;
    job.id    = source.tierupshipparams().shipid();
    job.level = source.tierupshipparams().newtier();
    return job;
  case models::JOBTYPE_SHIPSCRAP:
    job.kind = JobKind::kScrap;
    job.id   = source.scrapyardparams().hullid();
    return job;
  case models::JOBTYPE_AWAYASSIGNMENT:
    job.kind = JobKind::kAwayTeam;
    return job;
  case models::JOBTYPE_STARBASEREPAIR:
    job.kind = JobKind::kStationRepair;
    return job;
  case models::JOBTYPE_REFINEMENT:
    job.kind = JobKind::kRefinement;
    return job;
  default:
    return std::nullopt;
  }
}

void BridgeDecode(const BridgeBlob& blob)
{
  auto& state = bridge_state;
  // Names not found so far may be found with what comes now.
  std::erase_if(state.names, [](const auto& entry) { return entry.second.empty(); });
  switch (blob.kind) {
  case EntityGroup::Kind::Jobs: {
    models::JobResponse response;
    if (!BridgeParse(response, blob))
      return;
    // Each response is the whole list.
    state.jobs.clear();
    for (const auto& source : response.jobs())
      if (const auto job = BridgeReadJob(source))
        state.jobs.push_back(*job);
    state.jobs_changed = true;
    break;
  }
  case EntityGroup::Kind::Ships: {
    models::PlayerShipsResponse response;
    if (!BridgeParse(response, blob))
      return;
    // A later response may hold only the ships that changed.
    for (const auto& [id, ship] : response.ships())
      state.ships[id] = ship.hullid();
    break;
  }
  case EntityGroup::Kind::HullSpecs: {
    models::StaticSyncHullSpecsResponse response;
    if (!BridgeParse(response, blob))
      return;
    for (const auto& [id, spec] : response.hullspecs())
      state.hulls[id] = spec.idrefs().locaid();
    break;
  }
  case EntityGroup::Kind::ResearchSpecs: {
    models::StaticSyncResearchTreeSpecsResponse response;
    if (!BridgeParse(response, blob))
      return;
    for (const auto& [id, project] : response.researchprojects())
      state.research[id] = project.idrefs().locaid();
    break;
  }
  case EntityGroup::Kind::BlueprintSpecs: {
    models::StaticSyncBlueprintSpecsResponse response;
    if (!BridgeParse(response, blob))
      return;
    for (const auto& [id, spec] : response.blueprintspecs())
      state.blueprints[id] = spec.outputreference();
    break;
  }
  default:
    break;
  }
}

// --- Names ---

int64_t BridgeFind(const std::map<int64_t, int64_t>& map, int64_t id)
{
  const auto found = map.find(id);
  return found == map.end() ? 0 : found->second;
}

// The game's text for `identifier`; empty when it has none, as an unknown identifier localizes to itself.
std::string BridgeText(const std::string& identifier, std::string_view category)
{
  auto* context = LocaleTextContext::New(identifier, category);
  auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
  return text == identifier ? std::string() : text;
}

std::string BridgeLookUp(const BridgeJob& job)
{
  const auto& state = bridge_state;
  switch (job.kind) {
  case bridge::JobKind::kResearch:
    if (const auto loca = BridgeFind(state.research, job.id))
      return BridgeText("research_project_name_" + std::to_string(loca), "research");
    return {};
  case bridge::JobKind::kBuilding:
    return BridgeText("starbase_module_" + std::to_string(job.id) + "_name", "starbase_modules");
  case bridge::JobKind::kShip: {
    // The reference is a blueprint's or the hull's own id.
    const auto blueprint = BridgeFind(state.blueprints, job.id);
    return LocalizedShipName(BridgeFind(state.hulls, blueprint ? blueprint : job.id));
  }
  case bridge::JobKind::kTierUp:
    return LocalizedShipName(BridgeFind(state.hulls, BridgeFind(state.ships, job.id)));
  case bridge::JobKind::kScrap:
    return LocalizedShipName(BridgeFind(state.hulls, job.id));
  default:
    return {};
  }
}

// What the job works on, with its level; each name is looked up once, and one the game does not have is logged.
std::string BridgeJobName(const BridgeJob& job)
{
  if (job.id == 0)
    return std::string(bridge::JobFallback(job.kind));
  auto [entry, added] = bridge_state.names.try_emplace({job.kind, job.id});
  if (added) {
    entry->second = BridgeLookUp(job);
    if (entry->second.empty())
      spdlog::info("[Bridge] no name for {} {}", bridge::JobKindText(job.kind), job.id);
  }
  if (entry->second.empty())
    return std::string(bridge::JobFallback(job.kind));
  auto name = entry->second;
  if (job.kind == bridge::JobKind::kTierUp)
    name += " Stufe";
  if (job.level > 0)
    name += " " + std::to_string(job.level);
  if (job.more > 0)
    name += std::format(" und {} weitere", job.more);
  return name;
}

// --- What the page shows ---

void BridgeReadSlow(std::time_t now)
{
  auto& state       = bridge_state;
  state.chests      = BriefingChests(now);
  state.buffs       = BriefingBuffs(now);
  state.events      = bridge::Events(BriefingEvents(), now);
  state.free_chests = BriefingFreeChests();
  BridgePointsToday(state.today, now);
}

// What the file keeps from before this start, if it is this account's.
std::vector<bridge::Happening> BridgeKept(const std::vector<int64_t>& fleets, std::time_t now)
{
  const auto      path = File::Path(kBridgeKept);
  std::error_code error;
  if (!std::filesystem::exists(path, error))
    return {};
  try {
    // The toml++ library is built without its char8_t overloads, so the UTF-8 path goes in as chars.
    const auto name = path.u8string();
    const auto root = toml::parse_file(std::string_view(reinterpret_cast<const char*>(name.data()), name.size()));
    return bridge::FromToml(root, fleets, now);
  } catch (const std::exception& exception) {
    spdlog::warn("[Bridge] could not read {}: {}", kBridgeKept, exception.what());
  }
  return {};
}

// Compares with the last look what happened since, and keeps it.
void BridgeHappened(bridge::Look look, std::time_t now)
{
  auto&                state = bridge_state;
  std::vector<int64_t> fleets;
  for (const auto& ship : look.ships)
    if (ship.row.fleet_id != 0)
      fleets.push_back(ship.row.fleet_id);
  if (fleets.empty())
    return;
  if (!state.account) {
    state.account  = fleets.front();
    state.happened = BridgeKept(fleets, now);
  }
  std::vector<bridge::Happening> fresh;
  if (state.looked)
    fresh = bridge::Happened(state.look, look, now);
  state.looked = true;
  state.look   = std::move(look);
  bridge::Keep(state.happened, fresh, now);
  if (fresh.empty())
    return;
  for (const auto& one : fresh)
    spdlog::info("[Bridge] happened: {} {}", one.tag, one.name);
  std::ostringstream text;
  text << "# Die Brücke der NGO-Mod: was zuletzt passiert ist. Nur auf diesem PC; die Mod schreibt diese Datei selbst.\n\n"
       << bridge::ToToml(state.happened, *state.account) << '\n';
  BridgeWrite(kBridgeKept, text.str());
}

// False while the game has no ships yet, as while it loads: the page keeps the last state.
bool BridgeRead(bridge::Data& data)
{
  auto&      state = bridge_state;
  const auto rows  = BridgeShips();
  if (rows.empty())
    return false;
  const auto now   = std::time(nullptr);
  const auto clock = BridgeClock::now();
  if (state.view_since == BridgeClock::time_point{} && overlay_host::Find().parent)
    state.view_since = clock;
  data.now   = now;
  data.ready = state.view_since != BridgeClock::time_point{} && clock - state.view_since >= kBridgeLate;
  if (data.ready && clock - state.slow_read >= kBridgeSlow) {
    state.slow_read = clock;
    BridgeReadSlow(now);
  }

  bridge::Look look{.ready = data.ready};
  const auto   states = BriefingShips();
  for (const auto& row : rows) {
    const auto found = std::ranges::find(states, row.key, &briefing::Ship::key);
    const bool full  = found != states.end() && found->state == briefing::ShipState::kCargoFull;
    data.ships.push_back(bridge::MakeShip(row, full, now));
    look.ships.push_back({row, full});
  }
  for (const auto& job : state.jobs)
    if (job.end > now)
      data.jobs.push_back({.kind = job.kind, .name = BridgeJobName(job), .start = job.start, .end = job.end});
  data.jobs = bridge::Running(std::move(data.jobs), now);

  const auto left       = BriefingShield();
  const auto shield_end = left > 0 ? now + static_cast<std::time_t>(left) : 0;
  data.deadlines        = bridge::Deadlines(shield_end, state.buffs, ActiveDefenses(), state.chests, now);
  data.alerts           = bridge::Alerts(data.ships, shield_end, now);
  data.events           = state.events;
  std::erase_if(data.events, [&](const bridge::Event& event) { return event.end <= now; });
  data.free_chests  = state.free_chests;
  data.daily_chests = state.chests.waiting;

  look.jobs         = data.jobs;
  look.shield_end   = shield_end;
  look.daily_chests = data.daily_chests;
  look.free_chests  = data.free_chests;
  BridgeHappened(std::move(look), now);
  data.happened = state.happened;
  BridgeBattlesToday(state.today);
  data.today = state.today;
  return true;
}

void BridgeLogJobs(const bridge::Data& data)
{
  if (!std::exchange(bridge_state.jobs_changed, false))
    return;
  std::string running;
  for (const auto& job : data.jobs)
    running += std::format("{} {}\n", job.name, job.end);
  if (running == bridge_state.jobs_logged)
    return;
  bridge_state.jobs_logged = std::move(running);
  spdlog::info("[Bridge] {} jobs of {} from the server run", data.jobs.size(), bridge_state.jobs.size());
  for (const auto& job : data.jobs)
    spdlog::info("[Bridge]   {}: {}, {} s left of {}", bridge::JobKindText(job.kind), job.name,
                 static_cast<int64_t>(job.end - data.now), static_cast<int64_t>(job.end - job.start));
}

void BridgeUpdate()
{
  bridge::Data data;
  if (!BridgeRead(data))
    return;
  BridgeLogJobs(data);
  if (BridgeWrite(kBridgeData, bridge::Script(data)))
    bridge_state.written = std::move(data);
}

// The page says so itself once it is no longer kept up to date.
void BridgeSwitchedOff()
{
  auto& written = bridge_state.written;
  if (written.now == 0 || !written.on)
    return;
  written.on = false;
  if (!BridgeWrite(kBridgeData, bridge::Script(written)))
    written.on = true;
}

void Bridge_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                       ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      if (!group || !std::ranges::contains(kBridgeKinds, group->Type()))
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(bridge_mutex);
      bridge_pending.push_back({group->Type(), {span.begin(), span.end()}});
    }
  return original(_this, parsing_context, service_response, method);
}

void BridgeFrame()
{
  auto& state = bridge_state;
  {
    std::scoped_lock lock(bridge_mutex);
    std::ranges::move(bridge_pending, std::back_inserter(state.decode));
    bridge_pending.clear();
  }
  // One per frame, also while the page is not used: they come once, while the game loads, and only little is kept.
  if (!state.decode.empty()) {
    BridgeDecode(state.decode.front());
    state.decode.erase(state.decode.begin());
    return;
  }
  static Throttle throttle(kBridgePeriod);
  if (!throttle.Due())
    return;
  if (!std::exchange(bridge_page_checked, true)) {
    std::error_code error;
    bridge_page_known = std::filesystem::exists(File::Path(kBridgePage), error);
    // An older build's page may not know this build's data.
    if (bridge_page_known)
      BridgeWritePage();
  }
  if (!bridge_page_known)
    return;
  if (Config::Get().ui.bridge)
    BridgeUpdate();
  else
    BridgeSwitchedOff();
}

// The game restarts, perhaps for another account: nothing of the one before may stay.
void ResetBridge()
{
  const auto own = [](const BridgeBlob& blob) {
    return blob.kind == EntityGroup::Kind::Jobs || blob.kind == EntityGroup::Kind::Ships;
  };
  {
    std::scoped_lock lock(bridge_mutex);
    std::erase_if(bridge_pending, own);
  }
  auto& state = bridge_state;
  std::erase_if(state.decode, own);
  state.jobs.clear();
  state.ships.clear();
  // A ship's name goes by its id, which is the account's.
  std::erase_if(state.names, [](const auto& entry) { return entry.first.first == bridge::JobKind::kTierUp; });
  state.chests      = {};
  state.free_chests = 0;
  state.buffs.clear();
  state.events.clear();
  state.slow_read  = {};
  state.view_since = {};
  state.looked     = false;
  state.look       = {};
  state.account.reset();
  state.happened.clear();
  state.today = {};
}

bool InstallBridge()
{
  il2cpp::HookSet hooks("Bridge");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), Bridge_ProcessResultInternal_Hook);
  return hooks.Commit();
}
} // namespace

bool OpenBridge()
{
  if (!BridgeWritePage())
    return false;
  bridge_page_known = bridge_page_checked = true;
  if (Config::Get().ui.bridge)
    BridgeUpdate();
#if _WIN32
  // The page's file, so the player's own browser opens it.
  const auto path   = std::filesystem::absolute(File::Path(kBridgePage)).wstring();
  const auto result = reinterpret_cast<intptr_t>(
      ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  if (result <= 32) {
    spdlog::warn("[Bridge] could not open the page (error {})", result);
    return false;
  }
#endif
  return true;
}

const Feature kBridge{"Bridge", nullptr, InstallBridge, BridgeFrame, ResetBridge};
