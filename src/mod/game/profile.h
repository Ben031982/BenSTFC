#pragma once

// A player's profile screen, the own one or another player's.

#include <il2cpp/il2cpp.h>
#include <unity/core.h>

// Digit.Prime.PlayerProfile.PlayerProfileViewController: the profile, shown and hidden with AboutToShow and
// AboutToHide. Its own canvas holds the title bar ("Spielerprofil" and the close button).
struct PlayerProfileViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.PlayerProfile", "PlayerProfileViewController">;

  // The avatar edit button shows only on the own profile.
  bool IsOwn()
  {
    auto* button = Field<"_avatarEditButton", unity::Component*>();
    auto* object = unity::Alive(button) ? button->gameObject() : nullptr;
    return object && object->activeInHierarchy();
  }
};
