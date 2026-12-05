#pragma once

// The officer roster, officer assignment and officer presets screens, and the sort options their lists offer.

#include "inventory.h"
#include "ui.h"

#include <il2cpp/il2cpp.h>

struct OfficerAssignmentViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.OfficerAssignment", "OfficerAssignmentViewController">;

  InputFieldWidget* inputField()
  { return Field<"_inputField", InputFieldWidget*>(); }
  GenericButtonWidget* officerPresetsButton()
  { return Field<"_officerPresetsButton", GenericButtonWidget*>(); }
};

// The static comparers the officer lists sort with. Only looked up, for their methods.
using SortingPredicates = il2cpp::Class<"Assembly-CSharp", "Digit.Client.Core", "SortingPredicates">;

struct SortFunction : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.Client.Core", "SortFunction">;

  // Func<object, object, int> delegates.
  il2cpp::Object* ascending()
  { return Field<"_ascending", il2cpp::Object*>(); }
  void SetAscending(Il2CppObject* value)
  { SetField<"_ascending">(value); }
  void SetDescending(Il2CppObject* value)
  { SetField<"_descending">(value); }
  void SetDisplayKey(Il2CppString* value)
  { SetField<"_displayKey">(value); }
};

// One entry in a list's sort menu.
struct ProcessingOption : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Client.Sorting", "SortComparer/ProcessingOption">;

  Il2CppString* displayKey()
  { return Field<"_displayKey", Il2CppString*>(); }
  void SetDisplayKey(Il2CppString* value)
  { SetField<"_displayKey">(value); }
  SortFunction* sortingOption()
  { return Field<"_sortingOption", SortFunction*>(); }
  void SetSortingOption(SortFunction* value)
  { SetField<"_sortingOption">(value); }
};

// Builds the sort menus of the officer roster and the officer assignment screen.
struct OfficerSortGenerators : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Officers", "OfficerSortGenerators">;

  il2cpp::List<SortFunction*>* rosterSorters()
  { return Field<"_rosterSorters", il2cpp::List<SortFunction*>*>(); }
  il2cpp::List<ProcessingOption*>* rosterOptions()
  { return Field<"_rosterOptions", il2cpp::List<ProcessingOption*>*>(); }
  il2cpp::List<ProcessingOption*>* assignmentOptions()
  { return Field<"_assignmentOptions", il2cpp::List<ProcessingOption*>*>(); }
};

// One row of the officer presets screen: a preset slot, or the row to unlock more slots (slot -1).
struct OfficerPresetItemContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.OfficerPresets", "OfficerPresetItemContext">;

  int64_t SlotId()
  { return Field<"SlotId", int64_t>(); }
};

struct OfficerPresetsViewContext : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.OfficerPresets", "OfficerPresetsViewContext">;

  // Every row in the game's order (read test 05.12.: 34 slots, then the row to unlock more).
  il2cpp::List<OfficerPresetItemContext*>* PresetsItemsContext()
  { return Field<"PresetsItemsContext", il2cpp::List<OfficerPresetItemContext*>*>(); }
};

// A row's card; the scroller binds it to a row as the list scrolls.
struct OfficerPresetItemWidget : Widget<OfficerPresetItemContext> {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.OfficerPresets", "OfficerPresetItemWidget">;

  // The pencil right of the preset's name.
  unity::Component* editButton()
  { return Field<"_editButton", unity::Component*>(); }
};

// The officer presets screen (Offizier-Voreinstellungen).
struct OfficerPresetsViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.OfficerPresets", "OfficerPresetsViewController">;

  OfficerPresetsViewContext* Context()
  { return Field<"m_context", OfficerPresetsViewContext*>(); }
  SmartScrollerBase* smartScroller()
  { return Field<"_smartScroller", SmartScrollerBase*>(); }
};
