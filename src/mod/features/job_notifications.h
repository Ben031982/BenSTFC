#pragma once

// [ui] fleet_notifications building, research, ship_built, ship_tier_up and away_team: what a finished job says.
// job_notifications.cc watches for them.

#include "config.h"

#include <chrono>

namespace job_notifications
{
// The jobs that send a notification when they finish.
enum class Done {
  kBuilding,
  kResearch,
  kShipBuilt,
  kShipTierUp,
  kAwayTeam,
};

inline bool Wanted(const FleetNotifications& wanted, Done done)
{
  switch (done) {
  case Done::kBuilding:
    return wanted.building;
  case Done::kResearch:
    return wanted.research;
  case Done::kShipBuilt:
    return wanted.ship_built;
  case Done::kShipTierUp:
    return wanted.ship_tier_up;
  case Done::kAwayTeam:
    return wanted.away_team;
  }
  return false;
}

// The notification's title. German text.
inline const char* Title(Done done)
{
  switch (done) {
  case Done::kBuilding:
    return "Bau fertig";
  case Done::kResearch:
    return "Forschung fertig";
  case Done::kShipBuilt:
    return "Schiffsbau fertig";
  case Done::kShipTierUp:
    return "Schiffsaufstieg fertig";
  case Done::kAwayTeam:
    return "Außeneinsatz fertig";
  }
  return "";
}

// The notification's text. The job the game hands over carries no readable name, so it stays general.
inline const char* Body(Done done)
{
  switch (done) {
  case Done::kBuilding:
    return "Ein Gebäude deiner Station ist fertig ausgebaut.";
  case Done::kResearch:
    return "Eine Forschung ist abgeschlossen.";
  case Done::kShipBuilt:
    return "Ein Schiff ist fertig gebaut.";
  case Done::kShipTierUp:
    return "Ein Schiff hat die nächste Stufe erreicht.";
  case Done::kAwayTeam:
    return "Ein Außenteam ist zurück. Die Belohnung liegt bereit.";
  }
  return "";
}

// Away teams often come back together: one notification covers those within ten seconds of it.
inline bool Covered(Done done, std::chrono::steady_clock::duration since_last)
{ return done == Done::kAwayTeam && since_last < std::chrono::seconds(10); }
} // namespace job_notifications
