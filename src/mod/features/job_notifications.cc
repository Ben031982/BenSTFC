// [ui] fleet_notifications building, research, ship_built, ship_tier_up and away_team: a Windows notification when a
// station building, a research, a ship construction, a ship's tier-up or an away team's assignment finishes. The
// game's own job banner observer decides when one finished; the mod hooks its handlers, lets them run, and only reads
// the job's state. German text.

#include "config.h"
#include "features/features.h"
#include "features/job_notifications.h"

#include "game/hud.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <optional>
#include <unordered_map>

namespace
{
using job_notifications::Done;

// Digit.PrimeServer.Models.Job, read on its runtime class.
struct FinishedJob : il2cpp::Object {
  // Digit.PrimeServer.Models.JobState.
  enum class State : int32_t {
    Unknown   = 0,
    Inactive  = 1,
    Active    = 2,
    Complete  = 3,
    Collected = 4,
  };

  State JobState()
  { return Get<"State", State>(); }
  bool IsDue()
  { return Get<"IsDue", bool>(); }
};

// When each job was last reported: the game can hand the same job over again when its state changes once more.
auto& job_notified_at = *new std::unordered_map<const void*, std::chrono::steady_clock::time_point>;
// When the last away team notification was sent.
std::optional<std::chrono::steady_clock::time_point> away_team_notified_at;

void NotifyFinishedJob(Done done, il2cpp::Object* job)
{
#if _WIN32
  const auto& ui = Config::Get().ui;
  if (!job || !job_notifications::Wanted(ui.fleet_notifications, done))
    return;
  // Only a job that is over: a running one is not reported.
  auto*      finished = static_cast<FinishedJob*>(job);
  const auto state    = finished->JobState();
  if (state != FinishedJob::State::Complete && state != FinishedJob::State::Collected && !finished->IsDue()) {
    spdlog::info("[JobNotifications] {}: the job is not over yet (state {})", job_notifications::Title(done),
                 static_cast<int32_t>(state));
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  std::erase_if(job_notified_at, [&](const auto& entry) { return now - entry.second > std::chrono::minutes(1); });
  if (!job_notified_at.try_emplace(job, now).second)
    return;

  const bool quiet   = ui.notify_only_in_background && GameWindowActive();
  const bool covered = away_team_notified_at && job_notifications::Covered(done, now - *away_team_notified_at);
  spdlog::info("[JobNotifications] {}{}", job_notifications::Title(done),
               quiet     ? " (game in front, no notification)"
               : covered ? " (just reported, no second notification)"
                         : "");
  if (quiet || covered)
    return;
  if (done == Done::kAwayTeam)
    away_team_notified_at = now;
  ShowDesktopNotification(job_notifications::Title(done), job_notifications::Body(done));
#else
  (void)done;
  (void)job;
#endif
}

void ToastJobsObserver_HandleResearchJob_Hook(auto original, il2cpp::Object* _this, il2cpp::Object* job)
{
  original(_this, job);
  NotifyFinishedJob(Done::kResearch, job);
}

void ToastJobsObserver_HandleStarbaseConstructionJob_Hook(auto original, il2cpp::Object* _this, il2cpp::Object* job)
{
  original(_this, job);
  NotifyFinishedJob(Done::kBuilding, job);
}

void ToastJobsObserver_HandleShipConstructionCompleteJob_Hook(auto original, il2cpp::Object* _this,
                                                              il2cpp::Object* job)
{
  original(_this, job);
  NotifyFinishedJob(Done::kShipBuilt, job);
}

void ToastJobsObserver_HandleTierUpCompleteJob_Hook(auto original, il2cpp::Object* _this, il2cpp::Object* job)
{
  original(_this, job);
  NotifyFinishedJob(Done::kShipTierUp, job);
}

void ToastJobsObserver_HandleAssignmentCompleteJob_Hook(auto original, il2cpp::Object* _this, il2cpp::Object* job)
{
  original(_this, job);
  NotifyFinishedJob(Done::kAwayTeam, job);
}

bool InstallJobNotifications()
{
  il2cpp::HookSet hooks("JobNotifications");
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleResearchJob"), ToastJobsObserver_HandleResearchJob_Hook);
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleStarbaseConstructionJob"),
               ToastJobsObserver_HandleStarbaseConstructionJob_Hook);
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleShipConstructionCompleteJob"),
               ToastJobsObserver_HandleShipConstructionCompleteJob_Hook);
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleTierUpCompleteJob"),
               ToastJobsObserver_HandleTierUpCompleteJob_Hook);
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleAssignmentCompleteJob"),
               ToastJobsObserver_HandleAssignmentCompleteJob_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kJobNotifications{"JobNotifications", nullptr, InstallJobNotifications};
