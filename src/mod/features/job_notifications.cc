// [ui] fleet_notifications research, building and ship_built: a Windows notification when a research, a station
// building or a ship construction finishes. The game's own job banner observer decides when one finished; the mod
// hooks its three handlers, lets them run, and only reads the job's state. German text.

#include "config.h"
#include "features/features.h"
#include "features/job_notifications.h"

#include "game/hud.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <chrono>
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
    spdlog::debug("[JobNotifications] {}: the job is not over yet (state {})", job_notifications::Title(done),
                  static_cast<int32_t>(state));
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  std::erase_if(job_notified_at, [&](const auto& entry) { return now - entry.second > std::chrono::minutes(1); });
  if (!job_notified_at.try_emplace(job, now).second)
    return;

  const bool quiet = ui.notify_only_in_background && GameWindowActive();
  spdlog::info("[JobNotifications] {}{}", job_notifications::Title(done),
               quiet ? " (game in front, no notification)" : "");
  if (!quiet)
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

bool InstallJobNotifications()
{
  il2cpp::HookSet hooks("JobNotifications");
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleResearchJob"), ToastJobsObserver_HandleResearchJob_Hook);
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleStarbaseConstructionJob"),
               ToastJobsObserver_HandleStarbaseConstructionJob_Hook);
  IL2CPP_STAGE(hooks, ToastJobsObserver::Method("HandleShipConstructionCompleteJob"),
               ToastJobsObserver_HandleShipConstructionCompleteJob_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kJobNotifications{"JobNotifications", nullptr, InstallJobNotifications};
