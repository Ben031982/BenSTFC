# NGO Community Mod – Release 2.0 mit Community Mod 2.0.0

Der NGO Community Mod für die Allianz **New Galaxy Order** (Server 139). Er baut auf dem
[STFC Community Mod](https://github.com/STFC-Mod/mod) auf; dieses Release übernimmt
dessen Version 2.0.0 vom 25.12.2026.

**Kein Bot – nur Komfort.** Der Mod zeigt mehr an und erinnert an Termine. Er spielt nicht selbst, klickt nichts von
allein und schreibt nie von selbst in den Chat. Er liest nur, was das Spiel ohnehin vom Server bekommt, und stellt
keine eigenen Anfragen.

## Neu vom Community Mod 2.0.0

Diese Funktionen sind **ab Werk eingeschaltet**. Ausschalten kannst du sie in den Spieleinstellungen unter
**Mod Settings**.

- **Orbit-Menüs:** In den unteren Ecken sitzt je ein Knopf, der einen Ring mit den bisherigen Schaltflächen öffnet.
  Zurück zur alten Anzeige: „Left orbit menu“ und „Right orbit menu“ ausschalten.
- **Winterlandschaft im Haven:** Schnee, Eis und Weihnachtsbäume, nur für dich sichtbar. Das Laden des Haven kann ein
  paar Sekunden länger dauern.
- **Mehr Suchfelder und Filter:** für Offizier-Voreinstellungen, Kampflog und Einstellungen, dazu „Hide max“ bei den
  Offizieren.
- **Mehr Hinweise in der Ansicht:** Dock-Buchstaben an der Station und Schiffstasten an den Flotten im System.
- **Texte des Mods in der Sprache des Spiels**, soweit übersetzt.

## Neu in 2.0

### Statistik
- **Statistik im Spielerprofil:** Der Knopf „Statistik“ im eigenen Profil öffnet ein Fenster mit den Reitern
  **Sitzung**, **Heute** und **Woche**: Kämpfe nach Gegnergruppe (Spiegeluniversum, Polaron, Gruppierungen, Borg,
  PvP, Armadas, Stationen …), eigene Verluste mit Schiffsnamen, Beute erhalten und ausgegeben, Ruf je Fraktion,
  Raids, Kisten, Spielzeit und deine laufenden Event-Bestenlisten mit Platz. Als Bild für Discord kopierbar, ohne
  fremde Spielernamen. Die Tage speichert der Mod 14 Tage lang auf deinem PC.

### Erinnerungen (Windows-Meldungen)
- **Friedensschild läuft ab:** rechtzeitig vor dem Ende deines Schilds.
- **Tagestruhen nicht abgeholt:** vor dem Tagesreset, wenn eine erreichte Tagesziele-Truhe noch nicht abgeholt ist.
- **Buff läuft ab:** kurz bevor ein aktiver Buff endet.
- **Neuer Reiter „Benachrichtigungen“** im NGO-Fenster (`ALT-E`): alle Meldungen und Erinnerungen an einer Stelle,
  jeweils mit Vorlauf.

### Allianz
- **Gebietsverteidigung aus dem Spiel:** Zeiten, Stufen und Namen der Allianzgebiete liest der Mod jetzt selbst aus
  dem Spiel; sie stimmen also immer, auch wenn sich Gebiete ändern. Eigene Termine kannst du weiter dazu eintragen.

### Komfort
- **Alle Reiter raffinieren:** Ein Knopf in der Raffinerie (und bei den Fraktionsabholungen) holt deine gespeicherte
  Auswahl in allen Reitern nacheinander ab, genau so, als würdest du jeden Reiter selbst anklicken.
- **Offizier-Voreinstellungen mit Reitern:** eigene Reiter wie PvE, PvP, Armada, Spezialcrews zum Einsortieren und
  eine eigene Reihenfolge mit ▲ ▼. Gespeichert nur auf deinem PC.
- **`ALT-E` und `ALT-T` auch in der Station**, innen und außen.

### Flottenleiste
- **Geschützte Fracht:** beim Abbau ein farbiger Punkt, wie voll die geschützte Fracht ist (Gelb/Rot einstellbar),
  auf Wunsch mit Windows-Meldung.
- **Restzeit bei „Jagd“** und kein falsches „zerstört“ mehr nach einer beschleunigten Reparatur.

### Behoben
- **`version.dll` im falschen Ordner:** Statt eines Systemfehlers, der sich nicht wegklicken ließ, sagt jetzt ein
  Hinweisfenster, in welchen Ordner die Datei gehört.

## Vom Community Mod übernommen (Stand 16.12.2026)

- **Seite „Mod Settings“ in den Spieleinstellungen** mit Tasten-Editor. Unsere Tasten `F11`, `ALT-T` und `ALT-E`
  stehen dort unter „Interface Shortcuts“. Das NGO-Fenster bleibt unter `ALT-E`.
- **Leertaste und Enter im Chat** bestätigen keine Fenster mehr.
- **Kampfbericht:** keine Unterdeck-Zeile mehr bei Feinden.
- **Neu und standardmäßig aus:** Streamer-Modus, Ton bei privaten Nachrichten, Sofortsprung ab einer Warpdauer.
- **Reparieren mit Beschleunigern** bleibt bei NGO aus (`repair_speedups = false` unter `[control]`).

**Update:** Spiel beenden, die `version.dll` ersetzen, fertig. Deine Einstellungen bleiben. Die neuen Funktionen
schaltest du im NGO-Fenster (`ALT-E`) ein und aus.

## Installation (Windows)

1. `stfc-community-mod.zip` unten herunterladen.
2. Das Spiel beenden.
3. Die `version.dll` aus dem ZIP in den Spielordner kopieren, dorthin, wo die `prime.exe` liegt – meist der
   Unterordner `default\game`, z. B. `…\Star Trek Fleet Command\default\game`. **Nicht** in den Ordner des
   Launchers (dort liegt die `launcher.exe`): Dort wirkt die Mod nicht, der Launcher meldet das dann. Sicher findest
   du den Ordner so: Spiel starten, Task-Manager → Rechtsklick auf „prime.exe“ → „Dateipfad öffnen“.
4. Spiel starten. Beim ersten Start legt der Mod die NGO-Einstellungen an; `ALT-E` öffnet das Einstellungs-Panel.

Eine Einstellungsdatei liegt bewusst nicht im ZIP: Fehlt `community_patch_settings.toml` im Spielordner, schreibt der
Mod beim ersten Start die NGO-Vorlage selbst hinein. So überschreibt das Entpacken nie deine eigenen Einstellungen.

Ausführlich, mit Bildern: **NGO-Mod-Spieler-Guide.pdf** (unten zum Download und im ZIP).
Hattest du schon den Community Mod, ersetze nur die `version.dll`; deine Einstellungsdatei bleibt.

## Was NGO-spezifisch dabei ist

### Allianz
- **Mining-Abkommen beim Laden:** die Regeln als kurze Tipps auf dem Ladebildschirm.
- **Allianz-Ankündigungen:** Admiral und Kommodore schreiben `!NGO <Text>` (oder senden über `ALT-E` → Allianz),
  alle Mod-Nutzer sehen es als Banner; `!NGO-ENDE` beendet es.
- **Gebietsverteidigung:** die nächste Verteidigung mit Countdown, beim Laden und im HUD – Zeiten direkt aus dem
  Spiel.
- **Erinnerung:** Windows-Meldung vor jeder Verteidigung.

### Überblick
- **Flottenleiste:** Schiffe 1–8 mit Status, Restzeit und geschützter Fracht am Bildschirmrand. Klick wählt das Schiff
  aus, ein zweiter Klick fliegt hin. `ALT-T` blendet sie aus und ein.
- **Benachrichtigungen (Windows):** Reparatur fertig, angekommen, Frachtraum voll, Abbau fertig, Schiff zerstört,
  Gebäude, Forschung und Schiffsbau fertig; Erinnerungen für Friedensschild, Tagestruhen und Buffs.
- **Statistik:** Sitzung, Heute und Woche im Spielerprofil.
- **Chat-Hervorhebung:** eigene Stichwörter in Farbe.
- **Kampf-Kurzfassung:** Ergebnis, Schaden, Crew und Beute unter dem Kampfbericht, auch für Armadas; als Bild für
  Discord kopierbar.
- **Galaxie-Zoom:** weiter herauszoomen und schneller zoomen.

### Komfort
- **Einstellungen im Spiel (`ALT-E`):** Reiter Allgemein, Benachrichtigungen, Allianz und Sync – alles per Klick,
  ohne Datei.
- **Alle Reiter raffinieren** und **Offizier-Reiter** (siehe oben).
- **NGO-Startprofil:** Mining-Abkommen-Tipps und Grundwerte sind beim ersten Start schon eingestellt.
- **Sync im Spiel:** den next.spocks.club-Token direkt im Panel eintragen.
- **Update-Hinweis:** meldet im Ladebildschirm und im Panel, wenn es eine neue NGO-Version gibt (lädt nichts selbst).
- **Fenster und Vollbild:** Größe und Position bleiben; `F11` schaltet randlos um.

**Wichtig:** Die Einstellungsdatei nie komplett posten – im Abschnitt `[sync]` steht dein Token. Fehler bitte im
NGO-Discord melden, am besten mit Screenshot und `community_patch.log`.
