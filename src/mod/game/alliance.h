#pragma once

// The player's own alliance: its profile, its admiral and its members' ranks.

#include "app.h"
#include "server.h"

#include <il2cpp/il2cpp.h>

#include <cstdint>
#include <functional>

struct AllianceManager : MonoSingleton<AllianceManager> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Alliances", "AllianceManager">;

  AllianceProfile* GetLocalAllianceProfile()
  { return Call<"GetLocalAllianceProfile", AllianceProfile*>(); }
};
