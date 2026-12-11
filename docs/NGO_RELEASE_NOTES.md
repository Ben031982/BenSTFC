# NGO Community Mod – Release 1.1.1

Der NGO Community Mod für die Allianz **New Galaxy Order** (Server 139). Er baut auf dem
[STFC Community Mod](https://github.com/STFC-Mod/mod) auf; Release 1.1 übernimmt dessen neuen Stand.

**Kein Bot – nur Komfort.** Der Mod zeigt mehr an und erinnert an Termine. Er spielt nicht selbst, klickt nichts von
allein und schreibt nie von selbst in den Chat.

## Behoben in 1.1.1

- **Unterdeck-Crew im Schiffsbildschirm:** Die Reihe flackert nicht mehr und verschwindet nicht mehr, während ein Schiff
  repariert wird.

## Neu in 1.1

- **Unterdeck-Crew sichtbar:** im Schiffsbildschirm, beim Scannen und im Kampfbericht. Der Kampfbericht zeigt auch die
  verbotene und die Chaos-Technologie beider Seiten.
- **Suchfelder und Filter:** Suche für Läden, Artefakte, Exocomps sowie verbotene und Chaos-Technologie. Bei den
  Artefakten blendet „Hide max“ die fertigen aus, im Schiffsbau zeigt „Can build“ nur Schiffe mit allen Blaupausen.
- **Besetzte Minen:** `V` zeigt nacheinander Fracht und Stärke des fremden Schiffs und die Mine selbst.
- **Systemzoom:** Dein gespeicherter Zoom gilt jetzt sofort beim Betreten eines Systems.
- **Schwenken:** eigene Geschwindigkeiten für System und Galaxie (`system_pan_speed`, `galaxy_pan_speed`).
- **Beschleunigen per Rechtsklick:** Im Beschleuniger-Fenster, auch bei Armadas, löst Rechtsklick oder die Leertaste
  den Ein-Klick-Knopf aus.
- **Reparieren mit Beschleunigern – standardmäßig aus:** Mit `repair_speedups = true` unter `[control]` verbraucht die
  Reparatur-Taste auch Beschleuniger, bis der Rest gratis ist.
- **Seite „Mod Settings“ in den Spieleinstellungen:** bisher nur für den Spiegelraum-Timer. Alles andere bleibt unter
  `ALT-E`.

**Update:** Spiel beenden, die `version.dll` ersetzen, fertig. Deine Einstellungen bleiben.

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
- **Gebietsverteidigung:** die nächste Verteidigung mit Countdown, beim Laden und im HUD.
- **Erinnerung:** Windows-Meldung vor jeder Verteidigung.

### Überblick
- **Flottenleiste:** Schiffe 1–8 mit Status und Restzeit am Bildschirmrand. Klick wählt das Schiff aus, ein zweiter
  Klick fliegt hin. `ALT-T` blendet sie aus und ein.
- **Benachrichtigungen (Windows):** Reparatur fertig, angekommen, Frachtraum voll, Abbau fertig, Schiff zerstört –
  und wenn ein Gebäude, eine Forschung oder ein Schiffsbau fertig ist.
- **Chat-Hervorhebung:** eigene Stichwörter in Farbe.
- **Kampf-Kurzfassung:** Ergebnis, Schaden, Crew und Beute unter dem Kampfbericht, auch für Armadas; als Bild für
  Discord kopierbar.
- **Galaxie-Zoom:** weiter herauszoomen und schneller zoomen.

### Komfort
- **Einstellungen im Spiel (`ALT-E`):** Reiter Allgemein, Allianz und Sync – alles per Klick, ohne Datei.
- **NGO-Startprofil:** Verteidigungstermine, Mining-Abkommen-Tipps und Grundwerte sind beim ersten Start schon
  eingestellt.
- **Sync im Spiel:** den next.spocks.club-Token direkt im Panel eintragen.
- **Update-Hinweis:** meldet im Ladebildschirm und im Panel, wenn es eine neue NGO-Version gibt (lädt nichts selbst).
- **Fenster und Vollbild:** Größe und Position bleiben; `F11` schaltet randlos um.

## Als Nächstes (Release 2)
Auftrags-Restzeiten unter der Flottenleiste, Buff-Erinnerung, Tagesziele-Erinnerung und Kampf-Statistik. Geprüft
werden außerdem ein Mining-Abkommen-Hinweis an der Mine, eine Freund-/Feind-Liste und eine Feierabend-Bilanz.

**Wichtig:** Die Einstellungsdatei nie komplett posten – im Abschnitt `[sync]` steht dein Token. Fehler bitte im
NGO-Discord melden, am besten mit Screenshot und `community_patch.log`.
