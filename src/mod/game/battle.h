#pragma once

// Battle reports: the Inbox that lists them, the battle a report shows, each side's fleet, and the battle's log; the
// manager that fetches and keeps reports, and the game's own export of one as tab-separated text.

#include "server.h"
#include "ui.h"

#include <il2cpp/il2cpp.h>
#include <unity/core.h>

#include <cstdint>
#include <functional>

// The ships of one side's fleet in a battle report.
struct BattleFleet : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.PrimeServer.Models", "BattleFleet">;

  il2cpp::List<int64_t>* shipLayout()
  { return Field<"_shipLayout", il2cpp::List<int64_t>*>(); }
};

// A forbidden or chaos tech taking effect in a battle, from a battle report's log.
struct ForbiddenTechEvent : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.PrimeServer.Events", "ForbiddenTechEvent">;

  int64_t ShipId()
  { return Get<"ShipId", int64_t>(); }
  // The tech's spec.
  int64_t AbilityOwnerId()
  { return Get<"AbilityOwnerId", int64_t>(); }
};

// One entry of a battle report's log: a boxed BattleAction struct, read through its fields.
struct BattleAction : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.PrimeServer.Models", "BattleAction">;

  il2cpp::Object* actionData()
  { return Field<"ActionData", il2cpp::Object*>(); }
  bool isPlayerAction()
  { return Field<"IsPlayerAction", bool>(); }
};

// One battle as its report shows it.
struct BattleResultData : il2cpp::Object {
  using Class = il2cpp::Class<"Digit.Client.PrimeLib.Runtime", "Digit.PrimeServer.Models", "BattleResultData">;

  SpecService* specService()
  { return Field<"_specService", SpecService*>(); }
  // The BattleType property; named Type so it does not hide the enum.
  ::BattleType Type()
  { return Get<"BattleType", ::BattleType>(); }
  // A List<IBattleLogEntry>: boxed BattleAction structs, as BattleAction reads them.
  il2cpp::List<il2cpp::Object*>* BattleLogEntries()
  { return Get<"BattleLogEntries", il2cpp::List<il2cpp::Object*>*>(); }
  // The player's side and the other one.
  JournalFleetData* PlayerFleet()
  { return static_cast<JournalFleetData*>(Field<"_playerFleet", il2cpp::Object*>()); }
  JournalFleetData* TargetFleet()
  { return static_cast<JournalFleetData*>(Field<"_targetFleet", il2cpp::Object*>()); }
};

// The battle report screen.
struct BattleReportViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Combat", "BattleReportViewController">;

  // The detailed battle log is open over the report.
  bool logShowing()
  { return Field<"_logShowing", bool>(); }
};

// Digit.PrimeServer.Services.BattleResultService: the battle report headers the game keeps, the newest 300. Read on
// its runtime class.
struct BattleResultService : il2cpp::Object {
  // A List<BattleResultHeader>, newest first.
  il2cpp::Object* Headers()
  { return Call<"GetBattleReportHeaders", il2cpp::Object*>(); }
};

// Digit.Client.UI.CachedService<T>: a struct that holds the service once looked up.
struct BattleResultsCachedService {
  il2cpp::Object* service;
};

struct BattleResultsManager : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.BattleResults", "BattleResultsManager">;

  // The game's one manager; null before the game made it. A missing field reads as null and is logged once.
  static BattleResultsManager* Instance()
  { return Class::Field<"s_instance", BattleResultsManager*>(); }
  // _cachedService is a CachedService<BattleResultService> struct: the service it holds, or the one its Service
  // getter looks up while it holds none yet.
  BattleResultService* service()
  {
    auto* held = Field<"_cachedService", BattleResultsCachedService>().service;
    if (!held)
      held = CallOnField<"_cachedService", BattleResultsCachedService, "get_Service", il2cpp::Object*>();
    return static_cast<BattleResultService*>(held);
  }

  // The fetched report (BattleResultData), or null while it is not fetched.
  il2cpp::Object* Report(int64_t id)
  {
    il2cpp::Object* report = nullptr;
    return Call<"TryGetBattleReport", bool>(id, std::ref(report)) ? report : nullptr;
  }
  // What the export reads (BattleTargetData).
  il2cpp::Object* TargetData(il2cpp::Object* report)
  { return Call<"RetrieveBattleTargetDataFromBattleResult", il2cpp::Object*>(report); }
  // The report's export as tab-separated text, in the game's language, as the export button saves it.
  Il2CppString* ExportText(il2cpp::Object* target_data)
  {
    auto* utility = Field<"_exportUtility", il2cpp::Object*>();
    return utility ? utility->Call<"ExportToCSV", Il2CppString*>(target_data) : nullptr;
  }
};

// The Inbox's Battle Reports tab: the report list, and the buttons and capacity under it.
struct InboxCombatReportsViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Inbox", "InboxCombatReportsViewController">;

  MultiSelectableList* selectableList()
  { return Field<"_selectableList", MultiSelectableList*>(); }
  unity::Component* capacityWidget()
  { return Field<"_capacityWidget", unity::Component*>(); }
  GenericButtonWidget* markAsReadButton()
  { return Field<"_markAsReadButton", GenericButtonWidget*>(); }
  GenericButtonWidget* exportButton()
  { return Field<"_exportButton", GenericButtonWidget*>(); }

  // Fills the list from the Inbox's battle report headers.
  void PopulateBattleReportList()
  { Call<"PopulateBattleReportList">(); }
};
