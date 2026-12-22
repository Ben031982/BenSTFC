#pragma once

// The alpha's tour ("Rundgang"): what its pages say, and the note that it was shown. The window is alpha_intro.cc.
// Built with -Dalpha only.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace alpha_intro
{
// Kept in the file that says the tour was shown, so a later alpha can bring its own.
inline constexpr std::string_view kRelease = "alpha-release-3";
inline constexpr std::string_view kName    = "Alpha Release 3";

enum class Picture : uint8_t {
  kNone,
  kSummary,
  kAdvisor,
  kCrew,
  kHolodeck,
  kBriefing,
  kLogbook,
};

struct Row {
  std::string_view what;
  std::string_view where;
  bool             beta = false;
};

// A feature's page: the picture on the left, where it is found and what to test on the right.
struct Page {
  std::string_view title;
  std::string_view text;
  Picture          picture;
  std::string_view find;
  std::string_view test;
};

inline constexpr std::string_view kThanks =
    "Danke, dass du diese Alpha testest. Du siehst die neuen Funktionen vor allen anderen.\n"
    "Manches ist noch nicht fertig, und genau dabei hilfst du uns.\nDer Rundgang dauert etwa eine Minute.";

inline constexpr std::array kNew{
    Row{"Kampfzusammenfassung", "im Kampfbericht"},
    Row{"Kampfwertung für PvP", "oben in der Zusammenfassung"},
    Row{"Lagebericht", "nach 30 Minuten Abwesenheit"},
    Row{"Logbuch des Captains", "eigenes Profil, „Statistik“"},
    Row{"NGO-Orden", "eigenes Profil, „Statistik“"},
    Row{"Kampfberater", "Kampfbericht, „Kampfberater“"},
    Row{"Crew & Ausbau", "Kampfberater, zweiter Reiter", true},
    Row{"Holodeck", "Kampfberater, dritter Reiter"},
    Row{"Gratis-Truhen, Aufträge fertig", "Windows-Meldung"},
};
inline constexpr std::array kKnown{
    Row{"Flottenleiste", "am Bildschirmrand"},
    Row{"Alle Reiter raffinieren", "Raffinerie"},
    Row{"Gebietsverteidigung, Friedensschild", "Anzeige und Meldungen"},
    Row{"Sitzungsstatistik", "eigenes Profil, „Statistik“"},
    Row{"Eigene Offizier-Reiter", "Offizier-Voreinstellungen"},
    Row{"Alle Schalter der Mod", "ALT-E"},
};

inline constexpr std::array kPages{
    Page{"Kampfzusammenfassung", "Das Wichtigste aus dem Kampfbericht auf einen Blick, bei PvP mit einer Wertung.",
         Picture::kSummary,
         "1. Kampfbericht öffnen\n2. Die Zusammenfassung steht schon da\n3. „Details“ zeigt Offiziere, Technologie "
         "und Beute",
         "Stimmen die Werte mit dem Kampfbericht des Spiels überein? Passt die Wertung zu deinem Gefühl?"},
    Page{"Kampfberater", "Sagt nach einem Kampf gegen einen NPC, was entschieden hat und woran es lag.",
         Picture::kAdvisor,
         "1. Bericht eines Kampfes Schiff gegen NPC öffnen\n2. „Kampfberater“ anklicken\n3. Er öffnet sich mit "
         "dem Reiter „Diagnose“",
         "Passt die Diagnose zu dem, was du im Kampf gesehen hast?"},
    Page{"Crew & Ausbau (Beta)", "Zeigt, was deine Crew in diesem Kampf gebracht hat und was dich weiterbringt.",
         Picture::kCrew,
         "1. „Kampfberater“ öffnen\n2. Reiter „Crew & Ausbau“\n3. „+ Erweiterte Analyse“ zeigt den Rest: Schiff, "
         "Forschung, Technologie, Kommandanten und andere Offiziere",
         "Stimmen Ränge, Stufen und Materialien mit deinem Konto überein? Klingen die Vorschläge sinnvoll?"},
    Page{"Holodeck", "Spiel einen verlorenen Kampf mit anderer Crew, höheren Rängen oder ausgebautem Schiff noch "
                     "einmal durch.",
         Picture::kHolodeck,
         "1. Bericht eines verlorenen Kampfes gegen einen NPC öffnen\n2. „Kampfberater“ anklicken\n3. Reiter "
         "„Holodeck“",
         "Passen Offiziere, Ränge und Schiff zu dem, was du wirklich hast?"},
    Page{"Lagebericht", "Was war los, was kannst du jetzt tun und was läuft bald ab?", Picture::kBriefing,
         "Er kommt von selbst, wenn du mindestens 30 Minuten weg warst.\nJederzeit: ALT-E, Allgemein, „Jetzt "
         "ansehen“",
         "Stimmen die Angaben? Fehlt etwas, das du nach dem Einloggen wissen willst?"},
    Page{"Logbuch und NGO-Orden", "Dein Tag in ein paar Sätzen, dazu Orden und ein Rang für das, was du erreichst.",
         Picture::kLogbook,
         "1. Eigenes Profil öffnen\n2. „Statistik“ anklicken\n3. Reiter „Logbuch“ oder „Orden“",
         "Zählen Kämpfe, Kisten und Verluste richtig?"},
};

inline constexpr std::array kSteps{
    std::string_view{"1. ALT-E drücken und „Fehlerbericht erstellen“ anklicken"},
    std::string_view{"2. Beschreiben, was passiert ist, und „ZIP erstellen“ anklicken"},
    std::string_view{"3. Die ZIP-Datei auf Discord in Gametalk, #ngo-mod, posten"},
};
// What the report holds, and what it never does.
inline constexpr std::array kInside{
    Row{"Deine Beschreibung", "dabei"},
    Row{"Protokolle der letzten Starts", "dabei"},
    Row{"Deine Schalter und die Mod-Version", "dabei"},
    Row{"Der zuletzt geöffnete Kampfbericht", "dabei"},
    Row{"Spielernamen aus dem Bericht", "dabei"},
};
inline constexpr std::array kOutside{
    Row{"Zugangsschlüssel (Sync-Token)", "nie dabei"},
    Row{"Chat und Nachrichten", "nie dabei"},
    Row{"Automatischer Versand", "nein, du postest selbst"},
};

// The greeting, the overview, one page per feature, and how to report an error.
inline constexpr int32_t kCount = static_cast<int32_t>(kPages.size()) + 3;

// The feature on `page`, or null for the first two and the last.
inline const Page* FeatureOn(int32_t page)
{
  const auto index = page - 2;
  return index >= 0 && index < static_cast<int32_t>(kPages.size()) ? &kPages[static_cast<size_t>(index)] : nullptr;
}

inline int32_t Turn(int32_t page, int32_t by)
{
  const auto next = page + by;
  return next < 0 ? 0 : next >= kCount ? kCount - 1 : next;
}

// The file that keeps the tour from coming again.
inline std::string ShownFile()
{
  return "# Der Rundgang der NGO-Alpha kam schon (NGO-Mod), nur auf diesem PC. Ohne diese Datei kommt er noch einmal.\n"
         "shown = \""
         + std::string(kRelease) + "\"\n";
}
} // namespace alpha_intro
