#pragma once

// Battle reports: the battle a report shows, each side's fleet, and the battle's log; the manager that fetches and
// keeps reports, and the game's own export of one as tab-separated text.

#include "server.h"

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
  // A List<IBattleLogEntry>: boxed BattleAction structs, as BattleAction reads them.
  il2cpp::List<il2cpp::Object*>* BattleLogEntries()
  { return Get<"BattleLogEntries", il2cpp::List<il2cpp::Object*>*>(); }
};

// The battle report screen.
struct BattleReportViewController : unity::Behaviour {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.Combat", "BattleReportViewController">;

  // The detailed battle log is open over the report.
  bool logShowing()
  { return Field<"_logShowing", bool>(); }
};

struct BattleResultsManager : il2cpp::Object {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.BattleResults", "BattleResultsManager">;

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
