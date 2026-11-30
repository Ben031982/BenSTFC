#pragma once

// [ui] fleet_notifications research, building and ship_built: what a finished job says. job_notifications.cc watches
// for them.

#include "config.h"

namespace job_notifications
{
// The jobs that send a notification when they finish.
enum class Done {
  kBuilding,
  kResearch,
  kShipBuilt,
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
  }
  return "";
}
} // namespace job_notifications
