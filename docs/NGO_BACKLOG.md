# NGO Community Mod – Backlog

Planung für den NGO-Fork (New Galaxy Order, Server 139). Gebaut wird auf dem Branch `spielwiese`.

**Grundsätze**
- Nur Komfort, kein Bot: Die Mod spielt nie selbst und sendet nur auf Klick des Spielers.
- Vor jedem Bau gibt es einen Vorschlag mit Aufwand und, wo sinnvoll, ein Mockup. Gebaut wird erst nach Freigabe.
- In Tests, Beispielen und Bildern stehen keine echten Spielernamen.

Stand: 16.12.2026

---

## Release 1 – veröffentlicht 30.11.2026 als v1.1.11.1-ngo.2 (nur Windows; Mac-CI rot bzw. ohne Rechner)

### Test im Spiel (Build 139)
- [x] Allianz-Ankündigung wird automatisch abgeschickt, Senden und Beenden (Testfälle D3/D4) – getestet 30.11., funktioniert
- [x] Einstellungs-Panel, Reiter „Sync“: Der vorhandene next.spocks.club-Token wird als „eingetragen“ erkannt – getestet 30.11.
- [ ] NGO-Startprofil: Ohne Einstellungsdatei legt die Mod beim ersten Start die NGO-Vorlage an – nicht im Spiel getestet, durch die automatischen Tests abgedeckt; beim ersten neuen Spieler beobachten

### Noch umzusetzen
- [x] **Flottenleiste Stufe 2:** gebaut 30.11., wartet auf Test – Klick auf eine Zeile wählt das Schiff aus wie die Zahlentaste, zweiter Klick springt hin, die Zeile unter der Maus leuchtet auf
- [x] **Fehlermeldungen im Log:** behoben 30.11. – GetComponent-Fehler (Spielertitel im Chat auf einer schon gelöschten Chat-Zeile) und fehlende Armada-Stufe (Feld vom Spiel entfernt, jetzt aus dem Ziel-Profil). Armada-Stufe am 01.12. im Spiel bestätigt (Kampf-Kurzfassung einer Armada mit 3 Spielern zeigt „(75)“)
- [x] **Update-Hinweis:** gebaut 30.11., wartet auf Test – Gibt es auf GitHub eine neuere NGO-Version, zeigt die Mod das im Ladebildschirm und im Panel an (nur Hinweis, kein Download)
- [x] **Bau, Forschung und Schiffsbau fertig:** gebaut 30.11., wartet auf Test – Windows-Meldung beim Abschluss, drei Schalter unter „Benachrichtigungen“; allgemeiner Text ohne Namen
- [x] **Discord-Material:** Release-Bild, Ausblick-Bild für Release 2, Spieler-Guide Release 1.0 mit Installation (liegt im Release und im ZIP)
- [x] **Test Release-Kandidat (Build 141):** Flottenleiste anklicken und Meldung „Bau fertig“ getestet 30.11., funktioniert

### Wartet auf Zuarbeit
- [ ] Armada-Auswertung: braucht eine Armada-CSV aus dem Spiel
- [ ] Echte Screenshots vom Einstellungs-Panel (ALT-E) statt der nachgestellten Bilder im Guide
- [ ] Mac-arm64-Build: GitHub teilt seit 30.11. keinen `macos-26`-Rechner zu; „Re-run failed jobs“, sonst Mac-Typ umstellen

### Zum Schluss
- [x] **Installationsanleitung:** steht im Spieler-Guide (Kapitel „Installation“) und im Release-Text

### Fertig (Auszug)
- Ladebildschirm-Tipps mit Verteidigungen und Countdown, Fenster merken, randloses Vollbild (F11), Übergangszeit
- Flottenleiste Stufe 1 mit Windows-Meldungen
- Galaxie-Zoom, Chat-Hervorhebung, Allianz-Ankündigungen (`!NGO` / `!NGO-ENDE`)
- Kampf-Kurzfassung mit „als Bild kopieren“
- Einstellungs-Panel (ALT-E) mit den Reitern Allgemein, Allianz und Sync
- NGO-Startprofil: eingebaute Einstellungsvorlage; im CI-Download liegt sie als `community_patch_settings.toml` neben der `version.dll`

---

## Release 2.0 – Umsetzungsplan

Ziel: Veröffentlichung **Mo 21.12.2026**, Puffer Di 22.12. Version `…-ngo.3`, gebaut auf `spielwiese`.

### Fest eingeplant
- [ ] **netniV-Stand vom 09.12. übernommen** (M) – *dev 10.12. (9d7b7fa), in spielwiese gemergt 10.12., Test im Spiel steht aus*: Der automatische Sync war an Konflikten gescheitert. Im Spiel prüfen: Systemzoom beim Betreten und Galaxie-Zoom, Kampfbericht (netniVs Unterdeck-Sitze neben unserer Zusammenfassung), Offizier-Reiter, Suchfelder, Seite „Mod Settings“ in den Spieleinstellungen neben unserem Panel. netniV v1.1.10.1 steht auf der Sperrliste des Workflows (Codebasis vor Zig). Veröffentlicht als 1.1 (v1.1.11.1-ngo.3, 10.12.) und 1.1.1 (v1.1.11.1-ngo.4, 11.12.: netniVs Fix für die flackernde Unterdeck-Reihe, auch in spielwiese).
- [x] **netniV-Stand vom 16.12. übernommen** (M) – *in spielwiese gemergt 16.12. (a5d1756), CI-Build grün (668032b); im Spiel bestätigt 20.12.: „Mod Settings“ wieder da, Reparatur-Taste ohne Fehler, Fracht-Markierung neben der Flottenleiste; Leertaste/Enter im Chat nach Eindruck in Ordnung, nicht gezielt geprüft; dev folgt mit Release 2*: Der tägliche Sync auf dev scheitert seit 12.12. an Konflikten. Neu von netniV: Seiten „Mod Settings“ im Spiel mit Tasten-Editor (unsere Tasten F11, ALT-T und ALT-E stehen unter „Interface Shortcuts“), Streamer-Modus (aus), Ton bei privaten Nachrichten (aus), Sofortsprung ab einer Warpdauer (aus), Event-Sync (aus), Markierung für Schiffe und Abbau über der geschützten Fracht (an). Im Spiel prüfen: „Mod Settings“ erscheint wieder (fehlt seit dem Spiel-Update vom 10.12.), Reparatur-Taste ohne Fehlerfenster und ohne Beschleuniger, Leertaste/Enter im Chat bestätigen keine Fenster mehr, keine Unterdeck-Zeile bei Gegnern, Fracht-Markierung des Spiels neben unserer Flottenleiste.
- [x] **Beschleuniger beim Reparieren** (S) – *gebaut 10.12. (593e64b), veröffentlicht in 1.1, in spielwiese seit 11.12., im Spiel bestätigt 20.12.*: netniVs `[control] repair_speedups` ist bei NGO standardmäßig aus, weil die Reparatur-Taste sonst Beschleuniger bis zur Gratis-Zeit verbraucht.
- [ ] **Lesetests nur auf der Spielwiese** (S) – *gebaut 20.12. (freigegeben), CI-Prüfung steht aus*: Build-Schalter `-Dread-tests` (Zig) bzw. `NGO_READ_TESTS` (Code). Die CI schaltet ihn nur auf `spielwiese` (und `lesetest-shop`) ein; `dev` und damit jedes Release baut ohne Lesetests. Betroffen: alle `features/*_probe.cc` (fallen ohne Schalter aus dem Build) und die Lesetest-Abschnitte in `game_defenses.cc` und `refinery_all.cc`. Neue Lesetests: Datei `<name>_probe.cc` nennen bzw. Code in `#ifdef NGO_READ_TESTS`, Eintrag in `mod.cc`/`features.h` ebenso. Prüfen: Spielwiese-Log mit `Probe]`-Zeilen, Release-Log ohne.
- [x] **Flottenleiste: geschützte Fracht** (S–M) – *gebaut 09.12., im Spiel bestätigt 09.12. (Punkt, Schwellen, „<1%“, Panel); die Windows-Meldung bei Gelb/Rot ist noch nicht gesehen*: Rückmeldung des Beta-Testers (MOW'GA „Mining 0%“ – stimmt, 132.719 von 139 Mio Frachtraum). Beim Abbau ein Punkt vor der Prozentzahl: grün, gelb ab 90 %, rot ab 100 % der geschützten Fracht; unter einem vollen Prozent „<1%“. Schwellen und Punkt sind Einstellungen (`fleet_bar_protected_yellow`/`_red` 0.5–2, `fleet_bar_protected_cargo`, Panel: Allgemein → Flottenleiste). Windows-Meldungen einmal pro Abbau: „geschützte Fracht zu 90 % voll“ (Gelb) und „geschützte Fracht überschritten“ (Rot), Schalter `protected_cargo` in `fleet_notifications`, in der NGO-Vorlage an. Geschützt = Höchstwert von `ProtectedCargoProgress`; die Werte stehen beim ersten Abbau je Schiff im Log („cargo … of …, protected … of …“) zum Abgleich mit dem Schiffsfenster.
- [x] **Flottenleiste: Restzeit bei „Jagd“** (S) – *gebaut 08.12. (`a7a8588`), im Spiel bestätigt 08.12.*: Rückmeldung des Beta-Spielers (Dauntless): „Jagd“ steht ohne Zeit da. Lesetest schreibt pro jagendem Schiff einmal pro Minute „[FleetBar] hunt read test“ ins Log: Zeitgeber der Flotte und die Effekte AutoHuntingActivated / TempAutoHuntingActivated (aktiv, Restzeit). Danach Anzeige wie beim Abbau, Lesetest raus. Gebraucht: ein Log mit einer laufenden Auto-Jagd (Restzeit im Spiel notieren). Lesetest 08.12. (Build 4274e0e, Dauntless): Zeitgeber der Flotte leer, AutoHuntingActivated aktiv mit 1799 s (30-min-Jagd, vom Admiral bestätigt), Temp-Effekt nicht da. **Gebaut:** „Jagd“ zeigt die Restzeit aus AutoHuntingActivated, sonst TempAutoHuntingActivated; Lesetest entfernt.
- [ ] **Schiffswechsel: Befehl landet beim alten Schiff** (Prüfung) – Rückmeldung des Beta-Spielers 07.12. („Packetloss“). Die Mod wählt über die Auswahl des Spiels (`RequestSelect`, wie die Original-Mod) und stellt keine eigenen Serveranfragen. Offen beim Spieler: Wechsel per 1–8, Flottenleiste oder Schiffsleiste des Spiels? Auch ohne `version.dll`? Log eines betroffenen Abends.
- [x] **Falscher Ordner: Hinweis statt Systemfehler** (S) – *gebaut 07.12. (freigegeben), im Spiel bestätigt 20.12.*: Rückmeldung eines Spielers (Build auf dev): `version.dll` im Launcher-Ordner → Systemfehler „GameAssembly.dll nicht gefunden“ aus `QtWebEngineProcess.exe`, nicht wegzuklicken, Mod lief nicht. Ursache: die DLL war fest mit GameAssembly.dll verknüpft. Gebaut: die IL2CPP-Funktionen holt die DLL auch unter Windows erst zur Laufzeit (`GetProcAddress`, wie auf dem Mac `dlsym`), `GameAssembly.lib` entfernt; in der `launcher.exe` ein Hinweisfenster „Die version.dll liegt im Ordner des Launchers …“ mit dem Unterordner `default\game` und, wenn dort eine `prime.exe` liegt, „Bei dir ist das: …“. Release-Hinweise und INSTALL.md nennen den Ordner. Zu testen: Mod startet normal; DLL-Kopie neben der `launcher.exe` → einmal der Hinweis, kein Systemfehler.
- [x] **Buff läuft ab** (Aufwand M) – *gebaut 04.12., im Spiel bestätigt 20.12.*: Windows-Meldung kurz bevor ein aktiver Buff endet (Abbau, Kampf, Armada). Mockup: Text und Schalter
  Stand 04.12.: Lesetest bestätigt (Screenshot ExoComp-Plätze): Name und Wert stimmen („+75 %“), die 3 namenlosen Buffs gehören zur „7-Tage-Serie“. Mockup v2 (`NGO/bilder/mockup_tagesziele_buff_v2.png`) freigegeben, „7-Tage-Serie“ ausgenommen. Gebaut: `[ngo] buff_reminder` (5/10/15/30 Min., Standard 10, 0 = aus), eine Meldung pro Buff mit Namen, wieder bei verlängertem Buff. Im Spiel am 04.12. (Build `2efd927`): Die Erinnerung kam, aber dreifach, weil das Spiel „Überhitzter Strahlenverstärker“ unter drei Kennungen mit gleichem Ende führt. Behoben (freigegeben): eine Meldung pro Name und Ende.
  Stand 03.12.: Lesetest (Runde 3) liest die zeitlich begrenzten Buffs mit passenden Restzeiten (am 02.12. gegen den ExoComp-Bildschirm geprüft). Vor dem Bau zu beheben: Platzhalter `{0:P0}` im Namen statt des Werts (z. B. „+100 %“), falscher Name beim Infusions-Buff; 3 Buffs ohne Namen. Lesetest-Runde 4 am 03.12. gebaut (freigegeben): füllt den Platzhalter mit dem Wert des Buffs (z. B. „+100 %“) und schreibt je Buff Werteliste, Prozent-Anzeige, Art und Bild-Nummer ins Log, um Infusions-Buff und die 4 namenlosen Buffs (gleiches Ende wie die „7-Tage-Serie“) zuzuordnen. Vom Admiral gebraucht: Screenshot der aktiven Buffs im Spiel.
- [x] **Tagesziele-Erinnerung** (S–M) – *gebaut 04.12., im Spiel bestätigt 20.12.*: Meldung zum Beispiel 1 Stunde vor dem Tagesreset, wenn noch Tagesziele zum Abholen offen sind. Mockup: Text und Schalter
  Stand 04.12.: Lesetest bestätigt: Tagesneustart 05:00 Uhr (aus dem Spiel), „kann abholen“ genau dann ja, wenn eine erreichte Truhe nicht abgeholt ist. Mockup v2 freigegeben. Gebaut: `[ngo] chest_reminder` (30/60/120/180 Min., Standard 60, 0 = aus), höchstens eine Meldung pro Tag; die Zahl der Truhen nennt sie, sobald die Tagesziele einmal offen waren (sonst „mindestens eine“). Im NGO-Fenster (ALT-E) rechts unter Friedensschild; „Fenster“ und „Mod-Updates“ dafür nach links (freigegeben). CI-Test zu `1b00268` rot: die Meldung endete mit doppeltem Punkt („noch 1 Std..“), am 04.12. behoben.
  Stand 03.12.: Die 47 einzelnen Tagesaufgaben liest die Mod (Punkte, erledigt, abholbar). Die Truhenleiste ist gefunden: Das Spiel führt sie als eigenen Eintrag „Tages-Meilenstein“ (Punkte 270, letzte abgeholte Truhe Nr. 6, abholbar ja/nein), ohne dass der Bildschirm offen sein muss; Schwellen 50/90/140/190/260/270 aus dem Tagesziele-Bildschirm. Lesetest-Runde 5 am 03.12. gebaut (freigegeben): eine Zeile zur Truhenleiste mit Restzeit bis zum Tagesreset, bei jeder Änderung und stündlich. Vom Admiral gebraucht: einmal eine erreichte Truhe ein paar Minuten liegen lassen, dann abholen, und das Log schicken.
- [x] **Kampf-Statistik** – *05.12. in der Statistik aufgegangen (Reiter Heute/Woche), eigenes Fenster entfernt* (M): Knopf „Kampf-Statistik“ in der Kopfzeile des eigenen Spielerprofils (zwischen Titel „Spielerprofil“ und X, an den echten Elementen ausgerichtet; das eigene Profil erkennt die Mod am sichtbaren Knopf zum Ändern des Avatars), öffnet ein Popup mit Reitern „Heute“ (ab Tagesreset) und „Woche“ (ab Wochenreset). Inhalt: Kämpfe, Siege, Niederlagen nach Gegnertyp (Feinde, Spieler, Armadas, Stationen), Zahl der Raids, Angriffe auf die eigene Station, eigene Verluste mit Schiffsnamen; als Bild für Discord kopierbar, ohne fremde Spielernamen. Quelle sind nur die Kampf-Kurzfassungen, die das Spiel ohnehin hat: keine zusätzlichen Serveranfragen, deshalb ohne Beute, Schaden und verlorene Fracht (stehen nur im vollständigen Bericht). Das Spiel behält nur die letzten 300 Kämpfe (bei viel Feindkampf rund 1 Stunde), daher speichert die Mod Summen pro Tag in einer eigenen Datei im Spielordner, ohne Doppelzählung über die Kampf-Nummer; nach dem Spielstart gleicht sie mit den geladenen 300 Kämpfen ab. Raid-Beute offen: Der Admiral liefert am Wochenende einen Raid-Bericht nach, dann Entscheidung, ob nur Raid-Berichte abgerufen werden. Mockup am 02.12. freigegeben, Konzept am 02.12. angepasst. Lesetest (`battle_stats_probe.cc`, vor Release 2 entfernen; am 04.12. auf den geöffneten Bericht und LastRaidedInfo verkleinert, bleibt bis zur Raid-Beute-Entscheidung), Runde 2 am 02.12.: eigenes Profil erkannt, Titel und X vermessen, Beute im geöffneten Bericht lesbar (Rohstoff und Menge). Testbuild am 02.12. gebaut (`battle_stats.cc`, `[ngo] battle_stats`): ohne Raid-Beute und noch ohne Discord-Bild; Spieltag ab 05:00 Ortszeit (`battle_stats_reset_hour`), Woche Montag bis Montag; Summen pro Tag in `community_patch_battle_stats.toml` (14 Tage), das Log schreibt alle 10 Minuten die Tagessumme zur Kontrolle. Am 03.12. geprüft: Tageswechsel um 05:00 und Neustart klappen; ein Verlust (Serene Squall) blieb ohne Namen, weil die Flotte nicht mehr in der Flottenleiste stand, daher Ersatz über den Rumpfnamen aus dem Kampfbericht (gebaut 03.12., `20926e1`, Test beim nächsten solchen Verlust). Offen: Raid-Beute (Raid-Bericht am Wochenende), Discord-Bild, Schalter in den Einstellungen.
  Stand 04.12.: Discord-Bild gestrichen (Admiral). Datei geprüft: 14 Tage Tagessummen plus die letzten 2000 Kampf-Nummern, höchstens etwa 45 KB. Raid-Beute: geöffneter Bericht enthält die Beute mit Menge (V'ger-Kampf geprüft, Zahlen stimmen); echter Raid-Bericht steht noch aus, danach Entscheidung Weg A (nur geöffnete Berichte, keine Anfragen) oder B (jeden Raid-Bericht holen). Schalter „Kampf-Statistik (Knopf im Profil)“ gebaut (Mockup `NGO/bilder/mockup_einstellungen_reiter.png` freigegeben), in der neuen Gruppe „Kampf“ im Reiter Allgemein.
- [ ] **Eigene Verluste in der Kampf-Kurzfassung** (S): Zerstörte eigene Schiffe stehen mit Name in der Kurzfassung (z. B. „Verluste: 1 – KOS'KARII“), wie der Totenkopf im Spiel; zählt auch für die Kampf-Statistik. Wunsch vom Admiral am 01.12. nach einer Armada mit 3 Spielern.
  Stand 04.12.: Mockup (`NGO/bilder/mockup_verluste.png`) freigegeben und gebaut: rote Zeile „Verluste“ in der linken Spalte (auch im kopierten Bild und in der Log-Zeile), nur wenn es Verluste gab. Normaler Kampf: das eigene Schiff, wenn seine Hülle bei 0 endet. Armada: jedes Schiff der Spielerseite, das der Kampfverlauf als „Kämpfer vernichtet“ meldet, nur mit Schiffsname (nur deutsche Spielsprache). Die Kampf-Statistik zählt Verluste weiter selbst über die Kampf-Kurzfassungen des Spiels. Test im Spiel steht aus, bei der Armada beim ersten Verlust die Log-Zeile `[BattleSummary]` prüfen
- [x] **NGO-Vorlage aufräumen** (S) – *gebaut 04.12., wie unten freigegeben; dazu (freigegeben 04.12.) `loader_defenses = []`, weil Zeiten, Stufen und Namen der Allianzgebiete aus dem Spiel kommen; die Vorlage erklärt, dass dort nur eigene Termine hingehören*: Der Vorlage fehlen 8 Schlüssel aus der englischen Vorlage (`control.macos_navigation_mouse`, `graphics.mirror_space_timer`, `patches.alliancegamesstorehooks`, `shortcuts.reload_settings`, `shortcuts.toggle_borderless`, `shortcuts.toggle_fleet_bar`, `shortcuts.toggle_settings`, `sync.fleets`); `ui.disable_first_popup` liest der Code nicht mehr. Vom Admiral am 01.12. so freigegeben:
  - Rein, mit deutscher Erklärung: `toggle_settings` = ALT-E, `toggle_fleet_bar` = ALT-T, `reload_settings` = Strg+Umschalt+F6 (selten nötig), `toggle_borderless` = F11 (passt zu `borderless_fullscreen = true`)
  - Rein mit Standardwert: `mirror_space_timer = false` (wie `galactic_anomaly_timer`), `alliancegamesstorehooks = true` (Reparatur, wirkt nach Neustart), `macos_navigation_mouse = false` (nur Mac)
  - `sync.fleets = false`: rein, bleibt aus, solange der Admiral nichts anderes entscheidet (Datenschutz, Flottenstatus live an den Sync-Server)
  - Raus: `ui.disable_first_popup` (wirkungslos, steht als „EXPERIMENTELL“ in der Vorlage)
  - Nebenbei: in der englischen Vorlage bei `toggle_settings` „galaxy and system views“ um die Station ergänzen
- [ ] **Eigene Einstellungsdatei aufräumen** (S, nur lokal beim Admiral, nicht im Repo): veraltete Einträge entfernen, `spocksclub-next` auf den Standardnamen umstellen
- [x] **Verteidigungszeiten in der NGO-Vorlage korrigieren** (S) – *erledigt mit `5b04686`, am 03.12. gegen das Spiel geprüft*: Die Zeiten in Release 1 sind vertippt. Wer schon installiert hat, korrigiert selbst per ALT-E (Reiter Allianz); die Vorlage bekommt die richtigen Zeiten vom Admiral für neue Spieler
- [x] **ALT-E und ALT-T auch in der Stationsansicht** (S–M): Erledigt am 01.12. (acb7c8d, Build 149, im Spiel geprüft). Panel und Flottenleiste erscheinen jetzt auch in der Station, innen und außen, am Allianz-Bereich; ein Hinweistext ist nicht nötig. Rückmeldung eines Members am 01.12.
- [x] **Guide 2.0, Release-Text, Discord-Bilder** (M) – *erledigt 20.12.: Release-Text 2.0 ohne „Als Nächstes“ (auf Wunsch), Guide 2.0 (11 Seiten, echte Screenshots außer Reiter Benachrichtigungen) in `docs/ngo`, Feature- und Discord-Bild in `NGO/` (`ngo-community-mod-release-2.0.png`, `discord_release2.png`); kein Ausblick-Bild*: dabei „Auftrags-Restzeiten“ aus Ausblick-Bild, discord.png, Feature-Bild, Guide und „Als Nächstes“ im Release-Text entfernen

- [x] **Lesetests aufräumen** (S, Bedingung für die Beta) – *gebaut 04.12.*: Raffinerie-Lesetest (`refinery_probe.cc`) und die Lesetests für Buff, Schild und Gebiete (`read_probes.cc`) entfernt. Der Kampf-Statistik-Lesetest schreibt nur noch geöffnete Berichte und LastRaidedInfo (vorher rund die Hälfte des Logs). Der Tagesziele-Lesetest (`daily_probe.cc`) bleibt bis zur bestätigten Truhen-Erinnerung und fragt erst 90 s nach dem Start, damit die beiden Startfehler von TryGetTournaments/TryGetDailies wegfallen. Beim nächsten Log prüfen, ob auch der GetComponent-Fehler beim Start weg ist. Log vom 04.12.: Die Startfehler von TryGetTournaments/TryGetDailies sind weg, der GetComponent-Fehler kommt weiter (etwa 90 s nach dem Start), also nicht vom Kampf-Statistik-Lesetest; Ursache offen

- [x] **NGO-Fenster: Reiter „Benachrichtigungen“** (S–M) – *gebaut 04.12., Mockup `NGO/bilder/mockup_einstellungen_reiter.png` freigegeben*: Alle Windows-Meldungen (Flotte, Station) und die Erinnerungen mit Vorlauf (Friedensschild, Tagestruhen, Buff) stehen im eigenen Reiter zwischen „Allgemein“ und „Allianz“, die Erinnerungen der Gebietsverteidigung dort als Info aus der Datei. „Allgemein“ hat links Flottenleiste, Verteidigungs-Timer, Galaxie-Zoom, „Fenster und Updates“, rechts Kampf, Raffinerie, Ankündigungen, Ladebildschirm. Schlüssel in der Datei unverändert. Test im Spiel steht aus. Danach (freigegeben 04.12.): Alle Reiter haben die Höhe des längsten, damit Titel und Reiterleiste beim Wechsel nicht mehr springen; die Fußzeile steht an der Unterkante
- [x] **Flottenleiste: falsches „zerstört“ nach beschleunigter Reparatur** (S) – *gebaut 05.12. (freigegeben), nicht gepusht*: Beim Beschleunigen springt das Spiel kurz von „Reparatur“ zurück auf „zerstört“ (Log 05.12., SNAKEHEAD, 0 Niederlagen). Aus Reparatur oder Dock gibt es jetzt kein „zerstört“ mehr; von „zerstört“ nach „angedockt“ meldet die Mod „Reparatur fertig“. Test im Spiel steht aus

### Kandidaten – Entscheidung Mo 07.12.
Realistisch passen zwei, höchstens drei davon in Release 2; der Rest geht in Release 3.

**Entschieden am 05.12. (Admiral, vorgezogen):** Alles raffinieren, Gebietsverteidigung automatisch und Friedensschild sind im Spiel bestätigt. Neu gebaut wird zuerst „Offizier-Voreinstellungen: Reiter“ (Favorit), danach die Feierabend-Bilanz, wenn bis 16.12. Zeit bleibt. Freund-/Feind-Liste und Mining-Abkommen-Hinweis gehen in Release 3.

- [x] **Alles raffinieren** (M–L) – *im Spiel bestätigt 05.12.*
  Ein Knopf „Alle Reiter“ neben „Massenraffin.“ holt in Raffinerie (und Fraktionen) nacheinander jeden Reiter mit gespeicherter Auswahl ab, mit einigen Sekunden Pause zwischen den Reitern. Nur die Auswahl des Spielers, nur auf Klick.
  Zu klären: Bestätigungsdialog je Reiter? Sperrzeit nach dem Abholen? Kennt das Spiel ungeöffnete Reiter? Der Lese-Test schreibt nur ins Log (Reiter, gespeicherte Auswahl, Sperre) und schaut beim Abholen von Hand zu; er kommt nicht in den Release.
  Stand 03.12.: Raffinerie-Knopf im Spiel (5 Reiter, 21 Pakete in einem Durchgang); Reiter 18 (Gebiet) bleibt ungeklärt und wird nach einem Versuch weggelassen. Fraktionsshop: Knopf „Alle Fraktionen einfordern“ rechts neben „EINFORDERUNG“ am 03.12. gebaut (Mockup freigegeben): öffnet jede Fraktion über die Reiterleiste des Spiels, fordert dort die Auswahl ein, wartet bei der Ergebnis-Anzeige ohne Zeitgrenze, solange der Shop da ist, und kehrt am Ende zur Start-Fraktion zurück. Vorab zählen kann er nicht, weil das Spiel nur die Fraktion auf dem Schirm kennt. Erster Test 03.12.: 11 Fraktionen sauber durchgeschaltet, keine hatte bereite Pakete; zweiter Test 03.12.: ATE SHOP mit 2 Paketen eingefordert, Ergebnis-Anzeige abgewartet, danach weiter. Wunsch: Ergebnis-Anzeige nicht mehr von Hand wegklicken; dafür Lesetest (welches Fenster verdeckt, welche Knöpfe) am 03.12. gebaut. Lesetest ergab: `ChestSummary_Canvas` mit Knopf „FERTIG“ (`MiddleButton`); die Kauf-Bestätigung des Spiels kommt tausendfach pro Sekunde und taugt nicht als Antwort (daher lief die Raffinerie zu schnell weiter und die Anzeigen stapelten sich). Am 03.12. gebaut (freigegeben): beide Durchgänge warten nach jedem Einfordern auf diese Anzeige (oder sinkende Paketzahl ohne Anzeige nach 4 s), lassen sie 2 s stehen und drücken dann selbst „FERTIG“; klappt das nicht, wartet der Durchgang auf den Spieler und schreibt den Grund ins Log. Außerhalb eines Durchgangs bleibt die Anzeige unberührt (`f129a56`). Test im Spiel steht aus; dabei prüfen, ob Reiter 18 an der falschen Kauf-Bestätigung lag. Test 03.12. (f49c24e): nur Reiter 18 bereit (4 Pakete), keine Anzeige, Zahl blieb – der Lauf wartete 8 s und meldete fälschlich „1 Reiter raffiniert“. Am 03.12. gebaut (freigegeben): Reiter oder Fraktion ohne Anzeige und ohne sinkende Zahl nach 8 s wird für die Sitzung ausgelassen und nicht mitgezählt; der Hook auf die Kauf-Bestätigung (bis 3,6 Mio. Aufrufe pro Minute, entschied nichts mehr) ist entfernt. Test 03.12. (488842c): Reiter 18 bringt eine Fehlermeldung des Spiels, das Spiel schließt die Raffinerie nach etwa 7 s ohne Anzeige, der Lauf hielt deshalb an, statt den Reiter auszulassen. Am 03.12. gebaut (freigegeben, Reiter 18 bleibt drin): schließt das Spiel Raffinerie oder Fraktionsshop nach einem Kauf ohne Ergebnis-Anzeige (1,5 s lang weg), wird der Reiter bzw. die Fraktion sofort für die Sitzung ausgelassen und nicht mitgezählt; ist man binnen 10 s wieder in der Raffinerie, geht es mit dem nächsten Reiter weiter. Jeder Spielstart versucht ihn einmal. Test im Spiel steht aus.
  Test 06.12. (Build b7fdc9b): Lauf über 15, 18, 35 – Reiter 15 sauber, nach dem Kauf in Reiter 18 (dieselben 4 Pakete wie um 17:23, laut Spiel angeboten) schloss das Spiel die Raffinerie ohne Anzeige, der Lauf hielt nach 10 s an, Reiter 35 (Sigma) blieb liegen. **Gebaut (lokal, freigegeben):** Reiter 18 (Refining_Territory_Capture) kommt im Lauf immer als letzter dran. Test 07.12. (Build 62206fc): alle 8 Reiter erledigt, Reiter 18 zuletzt; dessen zweiter Durchgang (4 Pakete) hängt weiter und wird dann für die Sitzung ausgelassen, es geht nichts mehr verloren.
- [x] **Gebietsverteidigung automatisch** (M–L) – *gebaut 01.12. (`824e053`), stündlich seit `5b04686`, im Spiel bestätigt*
  Countdown und Erinnerungen nehmen die Übernahme-Termine direkt aus dem Spiel statt aus `loader_defenses` (`[ngo] defenses_from_game`); der Reiter Allianz im Panel zeigt sie mit Quelle und lässt unbenannte Gebiete benennen.
  Offen: Gebietsnamen statt IDs aus dem Spiel. Am 03.12. bestätigt: Zeiten und Stufen aus dem Spiel stimmen mit dem Allianzgebiet-Bildschirm überein; die eigenen Einträge in `loader_defenses` liefern nur noch die Namen (das Gebiet selbst hat im Spiel keinen Namen). Lesetest am 03.12. gebaut (freigegeben): A – Systeme je Gebiet (`TryGetSystemIdsInTerritory`); B – beim Öffnen von Allianzgebiet → Übernahmeplan je Kachel Gebiets-Nummer, Namens-Übersetzung (Schlüssel, Kategorie, Werte) und Texte. Klappt es, kommen die Namen aus dem Spiel und `loader_defenses` kann aus Vorlage und Einstellungen raus. Ergebnis 03.12. (f49c24e): alle 56 Kacheln gelesen, unsere 5 Gebiete eindeutig zugeordnet (Qoda, Brellan, Ber'Tho, Duportas, Nujord); das Spiel schlägt jeden Namen als `title_{0}` in `entity` mit der Gebiets-Nummer nach. Am 03.12. gebaut (freigegeben): die Mod schlägt die Namen so selbst nach, ohne Seite; ein eigener Eintrag zur selben Zeit benennt nur noch Gebiete ohne Namen im Spiel. Test im Spiel steht aus, danach Entscheidung, `loader_defenses` aus Vorlage und Einstellungen zu nehmen. Am 04.12. vom Admiral bestätigt (alle Namen da); `loader_defenses` ist in der NGO-Vorlage jetzt leer, die eigene Einstellungsdatei bleibt unberührt.
  Die NGO-Vorlage hat die richtigen Zeiten schon seit `5b04686` (Punkt „Verteidigungszeiten korrigieren“ damit erledigt).
- [x] **Friedensschild läuft ab** (M) – *gebaut 01.12. (`824e053`), im Spiel bestätigt 05.12.*
  Windows-Meldung vor Ablauf (`[ngo] shield_reminders`, Standard 30 und 5 Minuten), Schalter und Stufen im Reiter Allgemein (am 02.12. im Panel geprüft). Test: Schild bis 21:34, Meldungen um 21:04 und 21:29.
- [ ] **Mining-Abkommen-Hinweis an der Mine** (L) – *Release 3 (entschieden 05.12.)*
  Beim Anklicken einer Mine zusätzlich „Geschützt laut MA“ oder „Nicht geschützt“, dazu wer dort abbaut und wann sein Frachtraum voll ist.
  Zu klären: Welche Daten liefert die Minen-Ansicht (`MiningObjectViewerWidget`)? System, Rohstoff, Grad, abbauender Spieler und Allianz, Füllstand? Wie lassen sich die MA-Regeln (S139-DS-Systeme, G3–G7, Token-Raum, OC/0-Knoten) als Daten fassen?
- [ ] **Freund-/Feind-Liste** (M–L) – *Release 3 (entschieden 05.12.)*
  Markierte Spieler und Allianzen bekommen in der Schiffsansicht und im Chat eine Farbe. Die Liste steht in den NGO-Einstellungen, auf Wunsch auch in der Vorlage.
  Zu klären: Sind Spieler- und Allianzname in der Schiffsansicht erreichbar? Wie pflegt man die Liste bequem (Panel)?
- [ ] **Offizier-Voreinstellungen: Reiter und eigene Reihenfolge** (M–L, Wunsch vom Admiral 05.12.) – *für Release 2 entschieden 05.12. (Favorit)*; *Mockup v2 `NGO/bilder/mockup_offizier_reiter_v2.png` freigegeben 05.12., Stufe 1 gebaut*: Reiter über der Liste („Alle“, eigene Reiter, „Ohne Reiter“), im Spiel hinzufügen, umbenennen, verschieben und löschen; Reiter-Schild an jedem Namen zum Einsortieren, ▲ ▼ an jeder Zeile für die Reihenfolge. Nur Anzeige: gespeichert in einer eigenen Datei der Mod nach Slot-Nummer, nur auf diesem PC, keine Anfrage an den Server (das Spiel könnte die Reihenfolge zwar auf dem Server speichern, das bleibt aber aus). Lesetest (`officer_preset_probe.cc`, Build c5614cd) ausgewertet 05.12.: 34 Voreinstellungen plus die Zeile zum Freischalten, je eine feste Slot-Nummer, die Liste läuft über den SmartScroller des Spiels. **Stufe 1 gebaut 05.12. (lokal, noch nicht gepusht):** `[ngo] officer_tabs` (`officer_tabs.cc`/`.h`) – Reiterleiste mit Zählern, „+“, „Reiter bearbeiten“ (umbenennen, < > verschieben, löschen mit Rückfrage, hinzufügen), Reiter-Schild an jeder Voreinstellung mit Auswahlliste; Datei `community_patch_officer_presets.toml`; Tests in `mod_logic.cc`. Erster Blick im Spiel 05.12. (Build 4b1c4c8): Reiter lagen übereinander (Breite gemessen, solange die Leiste unsichtbar war), Leiste blieb beim Zoomen an alter Stelle, Schild verdeckte bei langen Namen das erste Porträt – behoben: Leiste vor dem Messen sichtbar, folgt der Liste, Schild als Karteireiter an der Oberkante der Zeile. Im Spiel bestätigt 05.12. (c61add3): Einsortieren, Reiterwechsel, Umbenennen, Verschieben, Löschen, Zoomen. Mockup v3 freigegeben 05.12. und gebaut: Reiter als Spalte links neben der Liste, höchstens 15, hellere Farben, kein Reiter „Ohne Reiter“ mehr („Aus Reiter nehmen“ am Schild). Prüfauftrag Slot leeren (05.12.): das Spiel kennt nur Speichern (`officer_presets/assign_preset`, SaveOfficerPresetRequest) und Anwenden, kein Löschen; offen, ob SPEICHERN mit leerer aktueller Crew einen Slot leert (Test vom Admiral). Im Spiel bestätigt 05.12. (0926419): Spalte links (bei sehr großem Zoom zu eng, akzeptiert), Farben, „Aus Reiter nehmen“, hoch/runter, Grenze 15. Noch zu beobachten: SPEICHERN in einem gefilterten Reiter. **Stufe 2 freigegeben und gebaut 05.12.:** Startreiter PvE, PvP, Armada, Spezialcrews; eigene Reihenfolge mit ▲ ▼ an der Oberkante jeder Zeile (links vor dem Schild; tauscht im gewählten Reiter mit dem Nachbarn, die Liste bleibt an ihrer Stelle; gespeichert als `order` in der Datei); Lesetest `officer_preset_probe.cc` entfernt. Schalter im Einstellungs-Panel (ALT-E, „Offizier-Voreinstellungen“) nachgetragen 05.12. **Später (Admiral 05.12., Build d4e986c):** ▲ ▼ verschieben richtig, die neue Reihenfolge zeigt sich aber erst, wenn der Reiter neu geöffnet wird; erwartet: sofort sichtbar. Vermutung: RefreshItemWithContextIndex frischt die Karte nur auf, ohne die neue Crew zu binden; Abhilfe z. B. Liste neu aufbauen und die Scrollstelle wiederherstellen. Im Spiel zu prüfen: ▲ ▼ in „Alle“ und in einem Reiter, Schalter im Panel. **Admiral 05.12.:** der unterste „Neuer Reiter“ ließ sich erst nach mehreren Klicks löschen – die Rückfrage unten vergrößerte das mittige Fenster, die Zeilen rutschten nach oben und der nächste Klick traf daneben. **Gebaut (lokal, nicht gepusht):** leere Reiter löscht das X sofort, sonst „Löschen“/„Abbrechen“ in der Zeile des Reiters; das Fenster behält seine Größe.
- [ ] **Sitzungsstatistik** (früher Feierabend-Bilanz; L, Zusatz) – *für Release 2 nach den Offizier-Reitern, wenn Zeit (entschieden 05.12.)*: Gegenvorschlag vom Admiral 05.12.: vollständige Statistik der laufenden Sitzung im Profil – Dauer, Kämpfe und Niederlagen PvE/PvP, Raids; Beute (Rufpunkte bei den Fraktionen, Belohnungskisten mit Inhalt, Mining-Mengen, Event-Belohnungen, Raid-Mengen); aktuelle Plätze in Event-Bestenlisten (Spieler/Allianz). Kampf-Statistik soll darin aufgehen (Reiter „Diese Sitzung“, „Heute“, „Woche“). Mockup danach „richtig cool, mit Grafiken“. Machbarkeit 05.12.: alles aus Daten, die das Spiel ohnehin bekommt (Rohstoffänderungen, geöffnete Kisten, geöffnete Kampfberichte, TournamentManager), keine eigenen Anfragen; Quelle einer Rohstoffänderung liefert der Server nicht mit. Lesetest `session_probe.cc` gebaut 05.12. (lokal): Arten der Serverdaten, Rohstoffänderungen mit Namen, Echtzeit-Meldungen, geöffnete Kisten, Kampfberichte mit Beute, Event-Ränge; braucht Logs vom Admiral (mehrere Sitzungen). Mockup v2 05.12. (`NGO/mockup_sitzungsstatistik.html`): großes Fenster, 6 Kacheln, Verlauf, Kämpfe nach Gegnertyp mit Bildern, Beute, Ruf mit Fraktionslogos, Events getrennt nach Allianz/Solo (5–6 und mehr), „Für Discord kopieren“; erster Wurf vom Admiral für gut befunden. Lesetest Runde 2 freigegeben 05.12.: Bild-Kennungen der ImageSelector-Bausteine, Schiffs-Specs aus Kampfberichten (Typ, Bild-Nummer), Fraktionen mit Bild-Nummern, geladene Bild-Pakete (Cache oder Download), ein unsichtbarer Ladeversuch eines Fraktionslogos. Ziel: belegen, dass alles lokal bzw. aus ohnehin empfangenen Daten kommt und keine eigenen Serveranfragen nötig sind. Ergebnis Runde 2 (Log 05.12.): Bild-Kennungen gefunden – Fraktionslogos `Factions/BasicIcon_<ArtId>` (ArtId aus den Fraktionsdaten), Gegnertypen `ShipType/ship_<typ>`, Kisten `chests/lootchest_<n>`, Rohstoffe `resource/icon_<id>`, Events `Events/<VisualAsset>/LargeImage`; kein großes Stationsbild. Server schickt keine Rohstoff-Einzeländerungen, sondern die volle Liste (5.727 Einträge, 43× in 10 min); Spieldaten kommen beim Login ohnehin; keine eigenen Anfragen nötig. Admiral 05.12.: Ruf = Stand bei Sitzungsbeginn gegen aktuellen Stand (gilt für alle Rohstoffe), laufende Events am Timer erkennen, Gegnertyp nur wenn ohne Öffnen der Berichte möglich, sonst generisch zählen. Lesetest Runde 3 freigegeben 05.12.: Namen und Schiffstypen über den SpecService der Kampfliste, Rohstoff-Vergleich mit Summen „erhalten“/„ausgegeben“, neue Kämpfe aus der Kampfliste mit Gegnertyp (ohne Berichte öffnen), Event-Timer, Ladeversuch mit `Factions/BasicIcon_0`; Bild-Katalog und Paket-Liste wieder entfernt. Ergebnis Runde 3 (Log 05.12., 12:25–12:54): 223 neue Kämpfe aus der Kampfliste mit Gegnerschiff (interner Name enthält die Gruppe: Mirror_Universe, Polaron, AGG, WOK), Rohstoff-Vergleich klappt (Ruf Rom/Föd/Klg je +12–16 Mrd, Verluste durch Polaron-Kämpfe sichtbar), Event-Platz/Punkte/Restzeit live ohne Menü (Platz = EventRank.Position, Restzeit = Timer.RemainingTime, Startwerte passten exakt zu den Screenshots). Offen: deutsche Namen (resource_name_<locaId> greift nicht), Event-Titel, Ladeversuch eigener ImageSelector zweimal ohne Bild. Admiral 05.12.: Gegnergruppen sind das Wichtigste (Schiffsklassen egal, keine Einzelgegner), generisches Bild je Gruppe genügt; Event-Endungen EBL/SLB/EMS/XEBL solo, ABL/AMS/XABL Allianz, GMS Server. Mockup v3 mit Echtdaten: `NGO/mockup_sitzungsstatistik_v3.html` – vom Admiral abgenommen 05.12. **Gebaut 05.12. (lokal, noch nicht gepusht, noch nicht kompiliert):** `[ngo] session_stats` (`session_stats.cc`/`.h`, Tests in `mod_logic.cc`) – Knopf „Sitzung“ im eigenen Profil links neben „Kampf-Statistik“ (ohne Platz darunter), großes Fenster nach Mockup v3: 6 Kacheln, Verlauf (Kämpfe je 5 min, Ruf gesamt), Kämpfe nach Gegnergruppe (Spiegeluniversum, Polaron, Gruppierung, Augmente, Borg, Schwarm, Sonstige, PvP, Armadas/Raids/Station), Ruf je Fraktion, Beute erhalten/ausgegeben (Sorten zusammengefasst), Event-Karten mit Tag, Restzeit, Platz und Veränderung; „Für Discord kopieren“ als Bild (Windows); Log-Zeile alle 10 min. Ersatz bis zur Klärung: generische Symbole statt Spielbilder, Rohstoffnamen aus den internen Namen übersetzt, Event-Titel aus dem Bildnamen. Schalter im Einstellungs-Panel. **Lesetest Runde 4 gebaut 05.12. (lokal):** Schlüssel-Matrix für deutsche Rohstoff- und Event-Namen, Eigenschaften und Felder der Event-/Rohstoff-Klassen (wo steht der Titel?), Sprite-Namen im eigenen Profil, ImageSelector-Methoden und Ladeversuch innerhalb des Profil-Canvas. **Erster Blick im Spiel 05.12. (Build 840dbc2):** Fenster läuft; Gegnergruppe, Ruf, Verlauf, Beute und ★ ▲ ▼ passen. Keine Event-Bilder (erwartet, Runde 4 prüft das). 29 Events statt der wirklich laufenden, 9× #1 falsch: Meilenstein-Events melden einen bedeutungslosen Platz. Admiral 05.12.: nur Bestenlisten zeigen. **Gebaut (lokal, nicht gepusht – erst neue Logs):** Karten nur für laufende Bestenlisten (IsRankProgression) mit Platz, Punkte aus dem Ranglisten-Eintrag; „kein Verlust“, Gruppe „Armadas & Stationen“, „Resonanzladung“. **Ergebnis Runde 4 (Log 05.12., 14:25–15:22):** Schlüssel-Matrix ohne Treffer – die Kategorien „entity“/„event“ werden nachgeladen und liefern zunächst „Holt zurück …“; das Nachschlagen könnte Anfragen auslösen und entfällt. Eigener ImageSelector auch im Profil-Canvas ohne Bild; die Event-Bilder lädt das Spiel über einen ImageDownloader. **Lesetest Runde 5 gebaut 05.12. (lokal, freigegeben), rein passiv:** Schlüssel-Matrix, Ladeversuche und Profil-Test entfernt; bei offenem Event-Bildschirm liest er aus Karten und Detailansicht Titel, Event-Nummer und Bildname bzw. Download-Pfad, danach durchsucht er die geladenen Sprites und Texturen nach Event- und Fraktionsbildern. Eigene deutsche Namen für weitere Rohstoffe (Gebietseroberungs-Passpunkte, Konsulatskerne, Prismen, Akademie-Credits u. a.). Vom Admiral gebraucht: einmal den Event-Bildschirm öffnen, ein paar Karten und eine Detailansicht ansehen, dann das Log. **Vorgemerkt (Admiral 05.12.: „Sitzungsstatistik deutlich toller als die Kampfstatistik“), nach Test und Push der jetzigen Fassung:** Kampf-Statistik geht in der Sitzungsstatistik auf – ein Knopf „Statistik“ im Profil, großes Fenster mit Reitern Sitzung / Heute / Woche; Heute und Woche aus `community_patch_battle_stats.toml` im selben Look (Kampf-Kacheln, Kämpfe nach Art, eigene Verluste); Discord-Bild kopiert den offenen Reiter; kleines Kampf-Statistik-Fenster und sein Knopf entfallen, die Zählung bleibt. Offen: Gegnergruppe je Kampf künftig mit in die Tagesdatei schreiben (gilt erst ab dem Build).
  Stand 05.12. abends: Runde 5 bestätigt – die heruntergeladenen Event-Bilder liegen als Textur im Event-Bildschirm, die generischen `Event_*`-Bilder sind geladen; Titel nicht über die Textfelder lesbar. Mockup v4 (`NGO/mockup_statistik_v4.html`, Heute/Woche) freigegeben. **Gebaut (lokal, noch nicht gepusht):** ein Knopf „Statistik“ im eigenen Profil (links neben X), Fenster mit Reitern Sitzung / Heute / Woche. Tagesbuch je Spieltag ab `battle_stats_reset_hour` in `community_patch_session_history.toml` (14 Tage): Kämpfe nach Gruppe und Art, eigene Verluste, Beute erhalten/ausgegeben, Kisten, Spielzeit, Sitzungen, Kämpfe und Ruf je Stunde; Kämpfe zwischen Sitzungen aus der Liste des Spiels nachgezählt (ohne Doppelzählung); die Tage aus `community_patch_battle_stats.toml` einmal übernommen (nur nach Art, „ältere Tage“). Heute: Tagesverlauf mit Online-Zeiten, Sitzungen, eigene Verluste; Woche: Balken je Tag nach Gruppe, Ruf je Tag, Tagestabelle. Discord-Bild kopiert den offenen Reiter. Event-Karten zeigen das Bild des Spiels, sobald der Event-Bildschirm es einmal gezeigt hat (sonst das generische Bild, sonst Farbband). Kampf-Statistik (Fenster, Knopf, Schalter `battle_stats`) entfernt. Lesetest Runde 6: Texte unter den Event-Karten und der Detailansicht (Titel?), Bilder-Suche 3 min nach Start und nach dem ersten Öffnen des Event-Bildschirms. Vom Admiral gebraucht: Statistik öffnen (alle Reiter), Event-Bildschirm einmal öffnen, dann das Log.
  Test 05.12. (Build b13d80e): Fenster mit Reitern läuft; heute nur übernommene Kämpfe ohne Gruppe (alte Kampf-Statistik), ab jetzt alles mit Gruppe, Stunde, Ruf und Beute – kein Nachtrag gewünscht. „=“ neben dem Platz bleibt (unverändert seit Sitzungsbeginn). Event-Karten ohne Bild, obwohl die Mod 15 Event-Bilder fand: das Spiel wirft sie beim Schließen des Event-Bildschirms weg. **Gebaut (lokal, freigegeben):** die Mod kopiert jedes Event-Bild verkleinert (256×256) auf der Grafikkarte in ein eigenes Bild; Log je Karte, welches Bild sie zeigt (eigenes, generisches oder keins und warum), und welche generischen Bilder gefunden wurden; keine Log-Flut mehr durch Karte und Detailansicht.
  Test 05.12. (Build 120743e): Event-Bilder kommen – 5 von 7 Karten mit eigenem Bild, G7 Factionrep und Cotameta mit dem Ersatzbild Event_Eliminator (Fraktions-Reiter liefert keine Karten an die Mod). Runde 6 beantwortet: deutsche Event-Titel stehen auf der Karte (`MainTitle`, z. B. „Unendliche Einfälle“) und in der Detailansicht (`Title`, z. B. „Ausbruch-Frontlinien-Infusionskampf - EBL“) – Übernahme in die Karten wäre ein eigener Schritt. **Gebaut (lokal, freigegeben):** Bilder über den Neustart – die Kopien (256×256) als PNG in `community_patch_event_pictures` mit Liste `pictures.toml` (Event, Bilddatei, Ende), nur für laufende Bestenlisten; beim Start geladen, beendete Events und unbenutzte Dateien entfernt, höchstens 14 Tage; nur Dateinamen des Spiels (40 Hex-Zeichen + .png). Lesetest Runde 7 statt 6: welche Bausteine Event-Bilder zeigen und welche Event-Nummer in ihrem Kontext steht (für den Fraktions-Reiter).
  Test 05.12. (Build 27a94e9): Bilder auf allen Karten. Admiral: Bestenlisten scrollbar statt „+2 weitere Events“. **Gebaut (lokal, freigegeben):** im Spiel alle Events in Viererreihen, zwei Reihen sichtbar, der Rest mit Mausrad oder Ziehen (Unity-ScrollRect mit RectMask2D), schmale Bildlaufleiste, Position bleibt beim Neuaufbau alle 10 s; Discord-Bild weiter 7 Karten + „+N weitere“. Platzänderung als „+2“/„-2“ statt Dreiecken (die Schrift des Spiels zeichnete ▲ als anderes Zeichen).
  Test 05.12. (Build 120743e, beim Raiden): 11 Stationsangriffe erkannt, je Treffer rund +3 Bio. Parstahl, +88 Mrd Tritanium, +17 Mrd Dilithium 4–17 s nach dem Kampf. Admiral: Beute nach Herkunft trennen (Raids, Events, PvE/PvP), Parstahl und Sigma-Parstahl unterscheiden. **Gebaut (lokal, freigegeben):** Zuordnung über die Zeit (der Server nennt keine Quelle) – mit geöffneten Kisten in derselben Serverantwort → Kisten (exakt), bis 90 s nach Kampfbeginn → Raids/PvP/PvE nach Kampfart (der jüngste Kampf zählt), sonst Sonstiges (Event-Belohnungen, Missionen, Abbau); eine Liste wartet 20 s auf ihren Kampf. Schalter „Alle · Raids · PvP · PvE · Kisten · Sonstiges“ im Beute-Kasten, Kachel BEUTE mit „davon Raids …“; Tagesbuch speichert die Quellen (ältere Tage nur unter Alle). Log je Liste: Quelle, Kampf, Abstand und die Teile der Serverantwort (für eine spätere eigene Event-Spalte). `_T2` heißt jetzt Sigma-Parstahl/-Tritanium/-Dilithium; Tritanium-Marken nicht mehr als Tritanium. Eigene Gegnergruppe „Raids“ (ältere Tage behalten Raids unter „Armadas & Stationen“).
  Test 05.12. (Build e237f4f, beim Raiden): Sigma getrennt und Kisten exakt, aber 2 von 4 Raid-Lieferungen bei PvE – die Beute kommt erst, wenn das Raid-Schiff „angekommen“ meldet (Amalgam: Parstahl/Tritanium/Dilithium, Ra'ul-Reaver: Sigma), in derselben Antwort wie Flotten- und Schiffsdaten; dazwischen begann ein Feindkampf. Observatoriums-Schaltbilder +21/+31 sind Meilenstein-Belohnungen von „Mythen der Augment – EMS“ (x21, x31; Screenshot vom Admiral), landeten aber bei Raids. **Gebaut (lokal, freigegeben):** Reihenfolge Kisten → Flotte (Antwort liefert Ladung: letzter Kampf genau dieser Flotte, ohne Kampf Sonstiges) → Events (Belohnungszähler `LastClaimedRewardIndex` eines Events springt ±10 s, alle 5 s aus dem Speicher gelesen, auch Meilenstein-Events) → Zeitfenster (nur Kämpfe davor) → Sonstiges; Wartezeit 45 s; neuer Schalter „Events“; Log je Lieferung mit Regel, Flotte, Kampf bzw. Event, Log-Zeile je ausgezahlter Event-Belohnung. Offen: ob abgeholte Belohnungen (Klick) den Zähler genauso hochzählen.
  Test 05.12. (Build b474ab9): Event-Zähler greift (Augment Belohnung 3: +105 Schaltbilder; Battlelines Weekly Meta Belohnung 2: Parstahl, Erze), aber erst nach 45 s sichtbar. Kriegsraum-Truhe (zweimal geöffnet, Warchest Key −5) lief als Sonstiges; „Alle Reiter raffinieren“ (Raw −, R1/R2/R3 +) lief als Raids; Raid-Beute wieder 2× bei PvE, weil die Antwort mehrere Flotten enthält. **Gebaut (lokal, freigegeben):** Reihenfolge Kisten → Kriegsraum (Warchest-Schlüssel verbraucht) → Raffinerie (eigener Schalter; Roh-Rohstoff raus, verfeinerte Sorte rein) → Event-Zähler (nur ohne Ladung, je Belohnung eine Lieferung) → Flotte (nur Flotten, deren Schiffe in der Antwort als geändert stehen) → Zeitfenster → Sonstiges; eindeutige Fälle sofort (alle 2 s geprüft), sonst nach 45 s; Hinweis „N Lieferungen werden zugeordnet“ im Beute-Kasten.
  Test 05.12. (Build 19b4267): Sigma-Raid-Beute des RA'UL-REAVER landet nie bei Raids (2× Sonstiges, 1× PvE), normale Raid-Beute 1× bei PvE. Ursache: Die Flotte des RA'UL fehlt meist in der Antwort (dann nur eine Flotte ohne Kämpfe → Sonstiges), und ist sie dabei, gewinnt ein späterer Augment-Kampf einer anderen Flotte; die Schiffs-Einschränkung aus 19b4267 verschärft das. Schon im Log von b474ab9 nur gut 40 % der Raid-Beute bei Raids. Vorschlag „Raid-Vorrang“ (nur Parstahl/Tritanium/Dilithium, auch Sigma, plus eigener Raid kurz davor → Raids; ohne Kampf der Flotten Rückgriff aufs Zeitfenster) zurückgestellt. **Lesetest Runde 8 gebaut (lokal, freigegeben):** Teil „Fleets“ (250) jeder Antwort mit Rohstoffliste Feld für Feld (erste 40, dazu 10 ohne), daneben eingesetzte Flotten (249: Zustand, Schiffe, Kampfbeginn) und geänderte Schiffe (251), alle 10 s die Flottenplätze mit Flotten-Nummer. Ziel: erkennen, welche Flotte ihre Ladung abgegeben hat. Vom Admiral gebraucht: ein paar Raids mit AMALGAM und RA'UL, gern mit einem Augment-Kampf nebenher, dann das Log.
  Test 05.12. (Build cbcba25, Runde 8): Teil 250 ist nur die Aufstellung aller 8 Flotten (Schiff, Offiziere), bei jeder Lieferung gleich, ohne Ladung – taugt nicht. Die Augment-Flotte (Platz 0) und Platz 1 stehen in jeder Antwort; weil die Augment-Flotte ständig kämpft, gingen 6 von 7 Raid-Lieferungen zu PvE. Aus 249 erkennbar: normale Ware liefert Flotte …3700 (Platz 5), Sigma Flotte …1915 (Platz 4). **Gebaut (lokal, freigegeben):** Raid-Vorrang – Ladung nur aus Parstahl/Tritanium/Dilithium (auch Sigma), nichts ausgegeben, eigener Raid bis 30 min davor → Raids (Regel „Raid“); findet die Regel „Flotte“ keinen Kampf, gilt das Zeitfenster statt Sonstiges. Bekannte Schwäche: Parstahl-Abbau während des Raidens zählt als Raid-Beute. Runde 8 wieder entfernt.
  Test 05.12. (Build 4c5181b, 20:08–20:28): 9 von 10 Raid-Lieferungen bei Raids („Raid“, auch Sigma und während die Augment-Flotte kämpft), die USS VENGEANCE (Platz 1) raidet jetzt mit; Event-Belohnungen (Kvk Offense All Out, Fraktions-Event Romulaner) bei Events. Fehler: eine Raid-Lieferung ohne Teil 250 lief als PvE (Zeit, Augment-Kampf), eine Augment-Beute als Raids (nur die AMALGAM-Flotte in der Antwort). **Gebaut (lokal, freigegeben):** reine Parstahl/Tritanium/Dilithium-Ware ohne Ladung geht zu einem eigenen Raid bis 90 s davor; alle andere Beute nie zu einem Raid (Flotte und Zeitfenster lassen Raids dann aus).
  Test 06.12. (Build 3f7d81a, 08:42–09:26, ohne Raids – Raid-Feinschliffe noch ungeprüft): Tageswechsel und Tagesbuch stimmen (neuer Spieltag, 5 Tage); Event-Meilensteine (Borg, Winter-Adventskalender, Login-Kalender) und Raffinerie richtig; eingelöste Belohnungen am Morgen unter Sonstiges. Fehler: rund 15 abgeholte Tagesziele liefen als PvE (Zeitfenster). Neuer Fehler `get_name` einmal (vermutlich Lesetest Runde 7). **Gebaut (lokal, freigegeben):** abgeholte Tagesziele verschwinden aus der Liste des Spiels (47 → 32 → 29); jede verschwundene Aufgabe zählt wie eine Event-Belohnung, die Lieferung binnen 10 s geht zu Events (Regel „Tagesziel“); kommen neue Aufgaben (Neustart um 05:00) oder ist die Liste leer, zählt nichts.
  Test 06.12. (Build e187209, 17:21–18:17, ohne Raids und ohne Tagesziele): Event-Belohnungen (Daily Agg 1–3, Ship Aphelion, Spend Rc, 8ya Hostile) richtig, Tagesbuch stimmt; Belohnungen in den ersten 90 s nach dem Start unter Sonstiges (bekannte Grenze: der erste Blick auf die Zähler lernt nur). Fehler (Admiral): „Alle Reiter raffinieren“ (Gebietseroberung, Gruppierung, Akademie) lief als Sonstiges – dort geht TC-Rohmaterial, Akademie-Beute oder gar nichts Sichtbares raus. **Gebaut (lokal, freigegeben):** Hook auf die Sammel-Raffination des Spiels (`BulkClaimSelectionByCategory`, eigene Hook-Gruppe); in einem Raffinerie-Reiter merkt sich die Mod den Kauf, Lieferungen ohne Flottenladung bis 15 s danach gehen zur Raffinerie (Fraktionsshop ausgenommen); dazu zählt ein ausgegebener Rohstoff mit „_Raw_“ im Namen als Raffinerie.
  Test 07.12. (Build 62206fc, 05:09–05:33, ohne Raids): Raffinerie-Lauf über 8 Reiter, alle Lieferungen bei Raffinerie; Event-Belohnungen (Polaron, Winter-Adventskalender, Login-Kalender) bei Events. Fehler: alle 14 abgeholten Tagesziele (05:29–05:32, 245 Punkte) liefen als PvE (Zeit, V'ger-Kampf) – das Spiel lässt abgeholte Aufgaben in seiner Liste, bis der Tagesziele-Bildschirm zugeht, die Mod merkte es erst 3 min später; die eine „Tagesziel“-Lieferung war die Belohnungsleiste der Herausforderungen. Eine Augment-Einforderung im Fraktionsshop lief als PvE. **Gebaut (lokal, freigegeben):** Tagesziel am Inhalt – Tagespunkte (`Resource_Daily_Meta1`) ohne Flottenladung → Events (Regel „Tagesziel“), Listenvergleich entfernt; die Truhenleiste (Tages-Meilenstein) zählt wie ein Event-Zähler, je abgeholter Truhe eine Lieferung (Regel „Tagesziel-Kiste“), außer das Spiel liefert sie als Kiste; Einforderungen im Fraktionsshop zählen wie ein Raffinerie-Kauf (Raffinerie, Entscheidung Admiral).

### Zeitplan
| Zeitraum | Was passiert | Vom Admiral gebraucht |
|---|---|---|
| Di 01.12. | Lese-Test Raffinerie bauen, CI-Build | Freigabe, dann `version.dll` einsetzen |
| 01.–04.12. | Mockups für Buff, Tagesziele, Kampf-Statistik; Prüfung der Kandidaten (nur Spieldaten lesen) | Raffinerie öffnen, Reiter anklicken, Log-Zeilen schicken; Mockups freigeben; die 8 Vorlagen-Schlüssel prüfen |
| Mo 07.12. | Entscheidung über die Kandidaten (vorgezogen auf 05.12.: Offizier-Reiter, dann Feierabend-Bilanz) | Log der Offizier-Voreinstellungen |
| 07.–11.12. | Bau von Buff, Tagesziele, Vorlage; Beginn der freigegebenen Kandidaten | Tests im Spiel |
| 14.–16.12. | Kampf-Statistik und restliche Kandidaten | Tests im Spiel |
| Mi 16.12. | Feature-Stopp auf `spielwiese` | – |
| Do 17.12. | Release-Kandidat: mit netniV zusammenführen, CI-Build | – |
| 17.–19.12. | Gesamttest; Guide 2.0, Release-Text, Discord-Bilder | Gesamttest, echte Panel-Screenshots |
| Mo 21.12. | `spielwiese` → `dev`, Tag, Veröffentlichung | ausdrückliches Go |
| Di 22.12. | Puffer | – |

### Risiken
- Spiel-Update von Scopely kurz vor Weihnachten: deshalb Release-Kandidat schon am 17.12.
- netniV-Sync mit Konflikten in unseren Dateien: beim Release-Kandidaten von Hand zusammenführen.
- Testzeit: Was bis 16.12. nicht im Spiel getestet ist, rutscht in Release 3.
- „Alles raffinieren“ löst echte Käufe mit Rohstoffen aus: nur die gespeicherte Auswahl, Pausen zwischen den Reitern, ausführlicher Test.

---

## Release 2.5 – NGO War Edition (Planung ab 20.12.) – im Giftschrank seit 21.12.

**Entscheidung 21.12.:** Die War Edition kommt in kein Release, auch nicht die Schildzeit auf der Stationskarte. Sie
bleibt hinter dem Bauschalter `-Dwar` (aus in jedem Release, lokal `bauen.ps1 -Krieg`) und wird auf `spielwiese` bei
jedem Build mitgeprüft, damit sie sich jederzeit wieder einschalten lässt, auch für ein eigenes War-Release auf
späterem Stand. Alles Weitere: `docs/NGO_WAR_EDITION.md`. Discord-Übersicht: `NGO/ngo-war-edition-2.5-funktionen.png`.
Die offenen Punkte unten ruhen bis dahin.

Release 2.0 veröffentlicht 20.12.2026 als `v1.1.11.2-ngo.1`. Für 2.5 besprochen am 20.12. (Admiral): Krieg mit anderen
Allianzen – PvP der Kampfschiffe, Mining-Überfälle, Stationsangriffe, Gebiete und gestohlene TCs. Nur Anzeige aus dem,
was der Client ohnehin bekommt; keine eigenen Anfragen, nichts automatisch. Discord-Bild `NGO/ngo-war-edition-2.5.png`.

Reihenfolge der offenen Punkte (festgelegt 20.12., bereinigt 21.12.: Schildzeit und Zielliste waren schon gebaut;
Feind im System und Spieler-Suche erledigt 21.12.):
3. **Basenkarte: Liste für Discord** – klein, Abschluss der Basenkarte.
4. **Kriegsbilanz: Gebiete und TCs** und 5. **Angriffsziele** – zusammen, beide brauchen die Gebietsdaten
   (Lesetest dazu).
6. **Gegner-Steckbrief** (Extra), wenn Zeit bleibt.
7. Vor dem Release: Diagnosezeilen `[WarGalaxy]` und `[WarEnemies]` kürzen, Lesetest-Runden 5 und 7 (Flottenliste,
   Live-Liste) herausnehmen, Lesetest-Schalter in der CI prüfen, Gesamttest, Release.

- [ ] **Lesetest Krieg** (S) – *gebaut 20.12. (freigegeben), nur Spielwiese*: `war_probe.cc`, Präfix `[WarProbe]`. Rohe
  Serverdaten der Arten Diplomatie, Station, System, Spieler-/Allianzprofil, Gebiete, Kampfberichte; Toasts (Angriff,
  Stationskampf, Diplomatie, Übernahme); Texte in Galaxie- und Systemansicht mit Bildschirmposition.
  Ergebnis Runde 1: Feind-Markierungen, Allianz-Tags, Spielerprofile (Name, Stufe, Allianz), Gebiete und Live-Meldungen
  lesbar. Stations-Scan liefert Schild von–bis (sekundengenau) und die Beute (Schutz schon abgezogen, Zahlen stimmen
  mit der Anzeige). Runde 2 (gepusht 20.12., `435b9d4`): Scan und Kampfbericht vollständig, Systemnamen beim Zoomen.
  Runde 3 (Schritt 4, 20.12.): ob beim Betreten eines Systems dessen Stationen ohne Scan ankommen (Station mit
  Besitzer und System, Spielerliste je Knoten), höchstens 60 Zeilen je Art.
- [x] **Kriegsmodus an/aus** (M) – *entschieden 20.12., im Spiel getestet 20.12. (auch „Aus Diplomatie übernehmen“)*: eigener Reiter „Kriegsmodus“ in den NGO-Einstellungen
  (ALT-E). Schalter, Standard aus; aus = verhält sich wie 2.0, die Listen bleiben gespeichert. Gegner-Allianzen (Tag)
  und gesuchte Spieler (Name) per Eingabefeld hinzufügen/entfernen, gespeichert in der `.toml` (`war_alliances`,
  `war_watch_players`) – gleiches Prinzip wie das Sync-Token-Feld. Knopf „Aus Diplomatie übernehmen“ (Feind-Markierungen
  des Spiels). Bei „an“ ein Kriegs-Ladebild statt des NGO-Ladebilds (wirkt ab dem nächsten Start; gebaut mit
  Schritt 4, `assets/loadingscreen_war.png`).
- [x] **Zielliste / Beute-Rangliste** (M) – *gebaut als Reiter „Raidliste“ (Schritt 2)*: jeder Scan wird gemerkt (Spieler, Allianz, System,
  Schild aus seit … / läuft noch …, Beute, Alter des Scans); oben ohne Schild nach Beute, darunter mit Schild und
  Countdown. Darstellung noch offen; dazu eine kurze Anzeige an der Station in der Systemansicht (nach Auswertung
  Runde 2).
- [x] **Schildzeit auf der Spielerkarte** (M) – *Idee Admiral 20.12., gebaut in Schritt 2 (`war_card.cc`)*: im Kriegsmodus statt „GESCHÜTZT“ auf der
  Karte einer fremden Station „Schild bis 18:27 · noch 2 h 53 min“ bzw. „Schild aus seit 14:15 · seit 1 h 19 min“;
  ohne bekannte Zeit „Schildzeit: erst scannen“. Kriegsmodus aus = Karte wie im Spiel. Schildende laut Runde 2 aus
  dem Scan sekundengenau (gegengeprüft bei Solray). Im Spiel getestet 21.12.: Das Schildende kommt auch ohne Scan
  aus den Daten der Karte (sekundengenau); bei einer Station ohne Schild kennt das Spiel das Ende des letzten Schilds
  und ist damit aktueller als ein alter Scan (in der ersten Sekunde steht kurz noch der Wert aus dem Scan).
- [x] **Kriegsliste** – aufgegangen im Reiter „Kriegsmodus“.
- [ ] **Basenkarte** (L) – *Schritt 4 gebaut 20.12., Banner (Variante C, Fadenkreuz mit Schwertern) freigegeben
  20.12.*: jede gesehene Station 7 Tage je System gemerkt (`community_patch_war_systems.toml`), gescannt oder aus
  der Spielerliste beim Betreten des Systems (Littledove: 82 MAD). In der Galaxiekarte ein Banner auf eigener Ebene
  über dem Stern, bei jedem Zoom und beim Verschieben; außerhalb des Bildes klein mit Pfeil am Rand. Zahl nur der
  stärksten Allianz („82 MAD“), nach 24 h verblasst mit „vor 2 Tg“. Sternpositionen gelernt, sobald der Name auf der
  Karte stand, in derselben Datei. Bild: `assets/war_banner_target.png` (`tools/draw_war_banner.py`). Im Spiel
  getestet 20.12.: Zoom, Verschieben und Randpfeil passen (Banner auf 1 Pixel beim Stern-Symbol). Danach ganz nah
  gezoomt 1,5-fach, über zwei Stufen zurück (Test steht aus). Liste für Discord gebaut 21.12. (als Bild, entschieden
  21.12.): Knopf „Basenliste für Discord kopieren“ im Reiter „Kriegsmodus“, je System eine Zeile (höchstens 25),
  Test im Spiel steht aus.
- [x] **Spieler-Suche** (S) – *gebaut und im Spiel getestet 21.12.*: gesuchte Spieler (Liste im Reiter „Kriegsmodus“)
  im Streifen der Systemansicht („Gesucht: Binser17 (Station)“, ohne Feindschiffe „GESUCHT · …“), Schiffe live, und im
  Reiter unter jedem Namen „zuletzt: Schiff in …, vor 12 Min · Station in …“ bzw. „noch nirgends gesehen“.
- [x] **Feind im System** (M) – *gebaut und im Spiel getestet 21.12.*: Streifen oben rechts neben dem Chatfenster
  („FEIND IM SYSTEM · 2 MAD-Schiffe“, bei mehreren Allianzen die zwei stärksten und „+N weitere“), ohne Mining-Schiffe.
  Live aus den Flotten-Widgets der Systemansicht (Lesetest Runde 7: Ankommen/Andocken in unter 1 s, auch außerhalb des
  Bildausschnitts); bis die Ansicht Flotten zeigt, die Flottenliste beim Betreten (Runde 5). Nach dem letzten
  Feindschiff bleibt der Streifen 1 Minute mit „zuletzt gesehen vor … s“ (noch nicht im Spiel gesehen). Windows-Meldung
  bei Angriff vermutlich unnötig (das Spiel warnt selbst); Lesetest Runde 6 schreibt die Angriffs-Banner mit.
- [ ] **Kriegsbilanz** (M): Reiter in der Statistik, nur markierte Allianzen: PvP, Mining-Überfälle, Stationsangriffe,
  TCs, je Allianz; dazu die tatsächlich erbeuteten Rohstoffe aus den Kampfberichten (entschieden 20.12.). Schritt 3
  gebaut und getestet 20.12. (`07b4969`); Schritt 4: Beginn ab Spieltag-Beginn, Beute ohne Kampfbericht aus der
  Fracht beim nächsten Andocken („(Fracht)“). Offen: Gebiete/TCs.
- Zurückgestellt (20.12.): Erinnerung bei Schildende eines gescannten Ziels.
- Gestrichen (20.12.): Rohstoff-Filter für die Zielliste (meist Parstahl), Vergleich Beute gegen eigene Fracht.
- [ ] **Angriffsziele** (M) – *entschieden und gebaut 21.12., Test im Spiel steht aus*: kein eigener Reiter, keine
  Erinnerung (wir greifen deren Verteidigungen derzeit nicht an): ein rotes Panel unter dem eigenen
  Verteidigungs-Panel mit der nächsten Verteidigung der Gegner-Allianzen aus dem Kriegsmodus („Gegner [MAD]: Abilakk
  (Stufe 2)“, „Di 12:00 Uhr, in 1 T 3 Std“; läuft das Fenster: „läuft gerade, noch 23 Min“). Lesetest Runde 8
  (21.12.): Plan (Wochentag ab Sonntag, Stunde UTC, Dauer), Stufe und Besitzer aller 56 Gebiete kommen beim Start;
  das errechnete nächste Fenster stimmte minutengenau mit dem Bildschirm „Allianzgebiet“. Tags mit kyrillischen
  Buchstaben („GОLD“) zählen wie lateinische. Offen: Tag einer Allianz ohne geladenes Profil (REKS) fehlt.
- [ ] **Gegner-Steckbrief** (S, Extra) – *entschieden und gebaut 21.12. als „Aktueller Stand“, Test im Spiel steht
  aus*: kleines rotes Fenster rechts neben der Karte einer Station der Gegner-Allianzen (Variante B; nur
  Gegner-Allianzen, ohne Kämpfe und Scan nichts): Kämpfe (beide Richtungen, gewonnen/verloren, zuletzt), Beute (die
  zwei größten von Parstahl, Tritanium, Dilithium), Station (System, gescannt vor …). „–“ klappt es zu einem Reiter
  „AKTUELLER STAND ▸“ zusammen, gemerkt in `[ngo] war_status_shown`. Offen: Karte eines fremden Schiffs.

## Fahrplan ab Januar 2027 (festgelegt 23.12.2026)

Vom Admiral festgelegt, Pause bis Januar. In dieser Reihenfolge:

1. **Rückmeldungen der Alphatester auswerten**: Fehler und Berichte, was sie anders erwartet hätten. Danach je Punkt
   entscheiden, was behoben oder geändert wird.
2. **Prüfen, was für Release 3.0 noch offen ist** (Liste unten).
3. **Release 3.0 veröffentlichen**, wenn alles fertig ist.
4. **Release 3.5**: die Überarbeitung der Oberfläche als eigenes Release (Abschnitt „Release 3.5“).

**Offen für 3.0, Stand 23.12.2026**
- Im Spiel noch zu sehen:
  - Meldungen: Schiffsaufstieg, Außeneinsatz, Bau, Forschung und Schiffsbau fertig.
  - Kampfwertung nach einem PvP-Kampf, auch Niederlage und Unentschieden.
  - Kampfberater: Schlacht- und Forschungsschiffe, eine Zahl für Moral, die Tabellen der „Erweiterten Analyse“.
  - Lagebericht nach Angriffen auf die Station und nach Verlusten. NGO-Orden: Meldung bei einem neuen Orden.
- Bekannte Lücken im Kampfberater: Pelia und das Captain-Manöver von M'Benga ohne Zahl, Armadas nicht ausgewertet.
- Zu entscheiden: `SavePinnedShips` (`dock.cc`) kann eine nicht lesbare Einstellungsdatei überschreiben.
- Fürs Veröffentlichen: 3.0-Bild ohne Computerstimme, dafür mit der Brücke, Spieler-Guide 3.0, Release-Text und
  Discord-Text. Rundgang und Fehlerbericht sind bisher nur in der Alpha: mitnehmen oder nicht?
- Der Stand vom 23.12. liegt auf GitHub im Branch `spielwiese`.

## Release 3 – Reihenfolge (festgelegt 22.12.2026)

Vom Admiral am 22.12. bestätigt. Die Reihenfolge ist keine Freigabe zum Bau: Jeder Punkt bekommt vorher einen Vorschlag
und, wo etwas zu sehen ist, ein Mockup. Einzelheiten stehen in den beiden Abschnitten darunter.

| Etappe | Reihenfolge | Grund |
|---|---|---|
| 1 – Kleine Helfer | 1. Sicherung der Einstellungsdatei, 2. Weitere Auftragsmeldungen, 3. Gratis-Truhen bereit | Wenig Aufwand; die Sicherung zuerst, weil danach viele neue Einstellungen dazukommen |
| 2 – Besser kämpfen | 4. Kampfwertung für PvP, 5. Kampfberater mit Crew-Vergleich (früher 6. Crew-Labor) | Beide werten Kämpfe aus; die Lesetests für den Kampfberater sind bestanden |
| 3 – Bordcomputer | 8. Lagebericht, 9. Logbuch des Captains, 10. NGO-Orden (7. Computerstimme verworfen) | Der Lagebericht nutzt die Meldungen aus Etappe 1, Logbuch und Orden die Statistik |
| 4 – Alles im Blick | 13. Die Brücke (11. Galaxie-Finder und 12. Minen-Übersicht am 23.12. geparkt) | Die Systemkarte des Spiels zeigt schon, was es in einem System gibt; die Brücke zeigt, was das Spiel so nicht kann |

- Ausnahme: Das dauerhafte Zählen für die NGO-Orden schon in Etappe 1 starten, weil das Tagesbuch nur 14 Tage reicht.
  *Gebaut 22.12., Tageswechsel am 23.12. im Spiel bestätigt*: Jeder Tag, der aus dem Tagesbuch fällt, bleibt als kurze Zeile in
  `community_patch_lifetime.toml` (Kämpfe je Gruppe, Verluste, Kisten, Spielzeit, Ruf), Rohstoffe als Gesamtsumme. Beim
  ersten Start kommen Tage aus der alten Kampfstatistik dazu. Ist die Datei nicht lesbar, bleibt sie unberührt und das
  Tagesbuch behält seine Tage. Ein unlesbares Tagesbuch benennt die Mod um (`…_unlesbar_<Datum>_<Uhrzeit>.toml`) und
  beginnt ein neues, statt es zu überschreiben (freigegeben 22.12.). Gesamtstand = diese Datei plus die Tage im Tagesbuch.
  Test 23.12.: Der erste Tag ist aus dem Tagesbuch vollständig übernommen, kein Tag zählt doppelt.
- Nicht eingeplant: Missionssuche (geparkt) und War Edition (Giftschrank).

## Release 3 – Alpha für zwei Tester (freigegeben 22.12.2026)

*Gebaut und im Spiel getestet am 22.12., auf GitHub als Branch `alpha-release-3`. Offen: Rückmeldungen der Tester.*

- [x] **Update 1** (freigegeben 23.12.) – *hochgeladen 23.12.*: bringt den Testern die Brücke und die
  Verbesserungen an Holodeck und „Crew & Ausbau“. Neue Seiten „Neu in diesem Update“ und „Die Brücke“ im Rundgang, der
  dafür noch einmal kommt; Guide und Discord-Text angepasst.
- [x] **Branch `alpha-release-3`**: GitHub baut daraus nur die Windows-DLL mit `-Dalpha`, ohne Lesetests und ohne War
  Edition. Kein Release, andere Spieler bekommen keinen Hinweis. Lokal: `bauen.ps1 -Alpha`.
- [x] **Rundgang beim allerersten Start**: neun Seiten mit Begrüßung (Ingame-Name), Überblick, neuen Funktionen und
  „Fehler gefunden?“. Danach nie wieder; zum Nachlesen gibt es dieselben Texte als PDF.
- [x] **Fehlerbericht** (ALT-E, „Fehlerbericht erstellen“): Fenster mit Textfeld für die Beschreibung, daraus
  wird ein ZIP mit Beschreibung, Protokollen, Schaltern, Version und zuletzt geöffnetem Kampfbericht, ohne Token und
  Chat. Die Tester posten ihn auf Discord in Gametalk, #ngo-mod.
- [x] **Bausystem**: Änderungen nur in Header-Dateien lösen jetzt einen neuen Bau aus (`trackHeaders` in `zig/ctx.zig`).

## Release 3 – Paket 1 (vorgemerkt 22.12.2026)

Vom Admiral am 22.12. als Backlog aufgenommen, noch nicht ausgearbeitet: kein Mockup, keine Freigabe zum Bau. Grundsatz
für alle Punkte: nur Daten, die der Client ohnehin bekommt, keine eigenen Serveranfragen.

- [x] **Gratis-Truhen bereit** (S–M) – *gebaut und im Spiel getestet 22.12.*: Windows-Meldung, wenn kostenlose Truhen im
  Shop abholbar sind (`[ngo] free_chests`, Standard an, ALT-E → Benachrichtigungen → Shop). Der Lesetest vom 22.12. hat
  die offenen Fragen beantwortet: Die Angebote kommen nach dem Start von selbst, gratis heißt Kategorie „chests“ mit
  Kosten 0, Echtgeld-Pakete stehen in einer eigenen Kategorie ohne Kosten, und je gesperrter Truhe steht die Uhrzeit
  dabei, ab der sie wieder frei ist. Entscheidung Admiral: 10-Minuten-Truhen nie melden. Die Länge der Sperrzeit
  liefert das Spiel nicht, deshalb zählen nur Truhen, die schon einmal länger als 30 Minuten gesperrt waren (gemerkt
  in `community_patch_free_chests.toml`). Eine gesammelte Meldung, höchstens alle 30 Minuten, je Truhe einmal pro Spielstart; ist das
  Spiel vorne, kommt sie beim Wechsel zu einem anderen Fenster. Geprüft am 22.12.: Meldung für zwei Truhen
  gesehen, neue Sperrzeit gleich nach dem Abholen erkannt, übrige offene Truhe ohne lange Sperre nicht gemeldet.
  Restprüfung nebenbei: Dieselben Truhen melden sich nach der neuen Wartezeit wieder (Log `[FreeChests]`). Nicht
  dabei: Gratis-Angebote in Raffinerie, Fraktionsshops und Museum.
- [ ] **Weitere Auftragsmeldungen** (S) – *gebaut 22.12., wartet auf Test*: „Schiffsaufstieg fertig“ (`ship_tier_up`)
  und „Außeneinsatz fertig“ (`away_team`) neben Bau, Forschung und Schiffsbau, zwei Schalter unter „Station“
  (`NGO/bilder/mockup_auftragsmeldungen.png`). Außenteams, die innerhalb von 10 Sekunden zurückkommen, ergeben eine
  Meldung. Wer schon eine Einstellungsdatei hat, schaltet beide einmal ein; neue Spieler bekommen sie mit der Vorlage.
  - Im Test mitprüfen: Bau, Forschung und Schiffsbau fertig (seit Release 1 „wartet auf Test“).
- [x] **Sicherung der Einstellungsdatei** (S) – *gebaut und im Spiel getestet 22.12.*: die letzten 5 unterschiedlichen
  Stände in `community_patch_backups` im Spielordner, mit Datum und Uhrzeit im Namen. Die Sicherungen enthalten Sync-Tokens
  wie die Datei selbst.
  - Gesichert wird beim Spielstart und vor dem Speichern über eine Änderung von Hand, nicht bei jedem Klick (sonst
    wären nach fünf Klicks alle älteren Stände weg). Kaputte oder leere Dateien werden nicht gesichert.
  - Dazu behoben: Konnte das ALT-E-Panel die Datei nicht lesen, hätte es sie mit nur einer Einstellung überschrieben.
    Jetzt bleibt sie unverändert und es erscheint „Speichern hat nicht geklappt“.
  - Offen: dieselbe Schwachstelle beim Anheften im Dock (`SavePinnedShips` in `dock.cc`, aus dem Original-Mod).
  - Später: Knopf zum Zurückholen im Panel, vorher Mockup.
- **Geparkt (Admiral, 23.12.): Lesetest Galaxie und Minen** (S–M, nur Spielwiese), Grundlage für zwei größere Ideen.
  Grund: Ein Klick auf ein System zeigt Fraktion, Stufe, Gegner und Rohstoffe schon. Neu wäre nur die umgekehrte Suche
  („Wo gibt es diesen Rohstoff?“), falls Spieler danach fragen, dann als kleine Suche.
  - Galaxie-Finder: Systemliste beim Start (`OptimisedGalaxy`: Stufe, Minen, Gegner, Verbindungen je System).
  - Minen-Übersicht im System: freie und belegte Minen, Restmenge, Zeit bis leer (`MiningSlotData`), dazu der
    Mining-Abkommen-Hinweis. Prüfen, dass das Lesen keine Anfrage des Spiels auslöst.

## Release 3 – Große Ideen (vorgemerkt 22.12.2026)

Vom Admiral am 22.12. ausgewählt, noch nicht ausgearbeitet: kein Konzept, kein Mockup, keine Freigabe zum Bau. Auch hier
gilt: nur Daten, die der Client ohnehin bekommt, keine eigenen Serveranfragen. Reihenfolge siehe oben.

- [x] **Die Brücke (Zweitbildschirm)** (L, Favorit) – *gebaut und geprüft 23.12.* (`bridge.h`, `bridge.cc`,
  `assets/bridge.html`; Entwurf A „Bordcomputer“ mit der Zeitachse aus Entwurf B vom Admiral freigegeben): Seite im
  Browser außerhalb des Spiels mit Flotte, Feld „Als Nächstes“, Zeitachse (lässt leere Strecken weg, wächst nach Bedarf
  in die Höhe; zweite Fassung vom 23.12. nach dem ersten Test am breiten Bildschirm), allen laufenden Aufträgen (auch mehrere
  Forschungen und Bauten), Fristen, Events, Truhen und Meldungen. Schalter `[ngo] bridge` und Knopf „Öffnen“ unter
  ALT-E → Allgemein. Log: `[Bridge]`.
  - Umsetzung ohne Webserver, Firewall und Port: Die Mod legt `NGO-Bruecke.html` in den Spielordner und schreibt alle
    fünf Sekunden `NGO-Bruecke-Daten.js` daneben, aber erst, nachdem die Seite einmal geöffnet wurde. Nur auf dem eigenen
    PC, keine Sync-Tokens, kein Chat, keine Namen anderer Spieler.
  - Ergänzt am 23.12. (Entwurf `NGO/bilder/bruecke_a4_breit.png` freigegeben): „Zuletzt passiert“ (Auftrag fertig,
    Schiff repariert, zerstört, voll oder mit dem Abbau fertig, Truhen, Friedensschild; nur, während das Spiel läuft,
    einen Tag lang gemerkt in `community_patch_bridge.toml`), „Heute“ in der unteren Leiste (Kämpfe, Siege,
    Niederlagen, Rufpunkte, Tagesziele) und die nächste Restzeit im Browser-Tab. Die Punkte der letzten Tagestruhe
    kennt die Mod erst, wenn die Tagesziele im Spiel einmal offen waren.
  - Am 23.12. im Spiel geprüft: Seite am breiten Bildschirm und in halber Breite, fünf Aufträge gleichzeitig mit Name
    und Restzeit, eine beschleunigte Reparatur steht nach wenigen Sekunden unter „Zuletzt passiert“, „Heute“ füllt sich.
  - Noch nicht gesehen: die übrigen Meldungen (Auftrag fertig, Schiff voll oder zerstört, Truhe, Friedensschild).
    Restzeiten, Stufen und „Heute“ sind noch nicht mit dem Spiel verglichen. Außeneinsätze haben noch keinen Namen.
  - Später: Statistik, Logbuch und Orden als zweite Seite; Zugriff vom Tablet nur nach ausdrücklicher Freigabe.
- [ ] **Lagebericht** (M) – *gebaut 22.12., wartet auf Test* (`briefing.h`, `briefing.cc`; Mockup
  `NGO/bilder/mockup_lagebericht.png` freigegeben, Vorgabe vom Admiral: in den Einstellungen ausschaltbar): Karte nach
  mindestens 30 Minuten Abwesenheit mit „Während du weg warst“, „Das kannst du jetzt tun“ und „Läuft bald ab“, höchstens
  drei Zeilen je Gruppe. Schalter `[ngo] briefing` und Knopf „Öffnen“ unter ALT-E → Allgemein → Lagebericht. Nur
  Hinweise, keine Anfragen, keine Namen von Angreifern. Log: `[Briefing]`.
  - Nach dem ersten Test am 22.12. geändert: Die Karte steht am rechten Rand auf Höhe der Flottenleiste (vorher mitten
    im Bild), und Schiffe im Dock allein sind kein Anlass mehr.
  - Am 22.12. im Spiel geprüft: Öffnen über ALT-E, Karte am rechten Rand, Events mit Restzeit. Die Regel „erst nach 30
    Minuten Pause von allein“ hat der Admiral bestätigt, ab Werk ist die Karte an.
  - Am 22.12. abends geprüft: Nach 64 Minuten Pause kam die Karte von allein (Friedensschild, Schiffe im Dock) und trug
    45 Sekunden später ein wartendes Schiff nach.
  - Noch zu prüfen: Angriffe und Verluste aus der Abwesenheit, Nachtragen von Events, Buffs und Tagestruhen in die von
    allein geöffnete Karte, „Zeigen“.
  - Bekannt: Bei langen Event-Namen wird der Platz am Zeilenende abgeschnitten.
  - Offen: Raffinerie bereit. Ob die Zahlen ohne geöffnete Raffinerie stimmen, müsste ein Lesetest zeigen.
- [x] **Logbuch des Captains** (M) – *gebaut und geprüft 22.12.* (`logbook.h`, `session_stats.cc`): kurzer
  Text aus der eigenen Statistik („Computerlogbuch, 214 Kämpfe, …“), dazu ein Wochenrückblick als Discord-Bild. Ohne
  fremde Spielernamen.
  - Mockup `NGO/bilder/mockup_logbuch.png` freigegeben am 22.12.
  - Reiter „Logbuch“ im Fenster „Statistik“, ein Eintrag je Tag (14 Tage) sowie „Diese Woche“ und „Letzte
    Woche“, nur Sätze zu dem, was passiert ist, mehrere Varianten je Satz (ein vergangener Tag behält seinen Text). „Für
    Discord kopieren“ nimmt den offenen Eintrag als Bild, ohne den eigenen Namen. Kein Schalter, keine Anfragen.
  - Genannt werden nur Rohstoffe, für die die Mod einen deutschen Namen hat; an manchen Tagen sind nur Kämpfe bekannt.
  - Am 22.12. im Spiel geprüft: Reiter, Klick auf Wochen, Fettdruck, Vergleich mit der Vorwoche (nachgerechnet),
    „Für Discord kopieren“, fünf Reiter in der Kriegsedition.
- [ ] **NGO-Orden** (M) – *gebaut 22.12., wartet auf Test* (`medals.h`, `medals.cc`, `session_stats.cc`): eigene
  Auszeichnungen aus der Statistik mit Bild zum Teilen.
  - Mockup `NGO/bilder/mockup_orden.png` freigegeben am 22.12.
  - Reiter „Orden“ im Fenster „Statistik“: 15 Orden in fünf Stufen (Bronze, Silber, Gold, Platin, Latinum = 1, 3, 6, 10,
    15 Punkte), vier Sonderorden zu je 3 Punkten, zehn Ränge von Kadett bis Flottenadmiral. Fraktionsruf in den Stufen
    der fünf Ruf-Sperren des Spiels.
  - Meldung bei einem neuen Orden (`medal_notice`, ab Werk an, ALT-E, Gruppe „Kampf“); beim ersten Start eine einzige
    Meldung für alles schon Verdiente.
  - „Für Discord kopieren“ nimmt Rang, die sechs besten Orden und die Sonderorden, ohne den eigenen Namen.
  - Verdientes bleibt: beste Werte und Mining-Touren in `community_patch_medals.toml`, nur auf diesem PC.
  - Mining-Tour: Ein Schiff hat gemined und dockt wieder an. Gezählt ab dem ersten Start mit dieser Version; die Menge
    ist der Zuwachs der Ladung beim Minen, ohne Kampfbeute.
  - „Kobayashi Maru“ verlangt 5 verlorene Schiffe und 50 Siege am selben Tag.
  - Prüfen: Sammelmeldung beim ersten Start, Reiter und Bild, Schalter, eine Mining-Tour (Log `[Medals] mining tour`),
    sechs Reiter in der Kriegsedition. Stufen des Prospektors nach einigen Wochen nachmessen (geschätzt).
- [ ] **Kampfberater „Warum verloren?“** (Idee vom Admiral 22.12.; Stufe 1 M, Stufe 2 L, Stufe 3 sehr groß): nach einem
  verlorenen oder am Rundenlimit gescheiterten PvE-Kampf (Beispiel: Polaron-Gegner, 9 Runden) im geöffneten
  Kampfbericht zeigen, woran es lag und was am schnellsten hilft. Der Bericht kommt, wenn der Spieler ihn öffnet.
  - **Stufe 1, Reiter „Diagnose“: gebaut 22.12., wartet auf Test.** Knopf „Kampfberater“ in der Kampfzusammenfassung,
    nur ein Schiff gegen einen NPC, auch nach Siegen (`battle_advisor.h`: `Diagnose`, `Window`). Was entschieden hat,
    welcher Schaden die Hülle erreicht, Hebel (Infusion berechnet, sonst geschätzt), Hülle des Gegners je Runde.
    „Brennen u. a.“ ist dort gleichmäßig auf die Runden verteilt, daher „geschätzt“. Log: `[BattleAdvisor]`.
    Am 22.12. im Spiel geprüft: Sieg und Niederlage gegen die 75er.
  - **Reiter „Crew & Ausbau“, Offiziere: gebaut und im Spiel geprüft 22.12.** (`battle_crew.h`: `Assess`;
    `player_roster.cc` liest die Offiziere). Urteil je Offizier, Ränge und Wechsel mit Kosten, Hinweis in der Diagnose.
    - Eine Fähigkeit gilt als passend, wenn das Kampflog ihre Bedingungen belegt; keine Regel nennt Gegner oder
      Offizier. Ausnahme: die drei Bedingungscodes für „nur gegen Geschwader“ (97005, 69001, 97001).
    - „reicht meist“ ab dem nötigen Wert, „reicht“ ab dem 1,14-Fachen (Streuung aus vier Berichten).
    - Weicht die gemessene Infusion von der errechneten ab, steht „geschätzt“ statt „berechnet“.
    - **„Eigene Offiziere, die hier helfen können“: umgebaut am 22.12., wartet auf Test** (Frage und Freigabe vom
      Admiral; `battle_holodeck.h`: `Help`). Vorher stand dort „noch nicht berechenbar“, und je Effektart zählte der
      höchste Prozentwert. Jetzt rechnet die Tabelle wie das Holodeck: Nutzen in diesem Kampf als Zahl, die besten fünf
      oben, je Wirkung nur der beste Offizier, auf der Brücke mit „statt …“ und dem, was dadurch wegfällt. Unter Deck
      ist nicht abgezogen, wer Platz macht. Ohne Zahl steht dort, was der Offizier tut.
    - Offen: Captain-Manöver bei einem Wechsel neu berechnen; Berichte in anderer Sprache finden die Offiziere nicht.
  - **Reiter „Crew & Ausbau“, Schiff: gebaut 22.12., wartet auf Test** (`battle_ship.h`; `player_roster.cc` liest jetzt
    Offiziere und Schiffe). Je Stufe des Schiffs (alle Teile): mehr Schaden, mehr Schutz, ob das mit der heutigen Crew
    reicht, und welche Offiziersränge es sicher machen.
    - Ergänzt am 22.12. nach Hinweis vom Admiral, im Spiel noch zu prüfen: Mit der Stufe steigen auch Hülle, Schild,
      Panzerung, Ablenkung, Ausweichen und Durchschlag (SNAKEHEAD Stufe 5 auf 6: je +9 %, Waffenschaden +7 %). Vorher
      zählte nur der Waffenschaden. Der Anteil aus dem Schiffslevel an Hülle und Schild wächst nicht mit. Gilt auch für
      die Zeile „Alle Teile auf Stufe n“ nach Siegen und für die Schiffsstufe im Holodeck.
    - Mehr Schild zählt nur, wenn der Schild im Kampf leer war. Hat das Rundenlimit entschieden, zählt nur der Schaden.
    - Eine erste Fassung mit Kosten, einzelnen Waffen und Mischungen war dem Spieler nicht brauchbar: Kosten sieht er
      selbst nach, er will wissen, ob eine Stufe mit seiner Crew reicht. Beim Schiff heißt es „Stufe“ und „Level“.
    - Schaden einer Waffe = Grundschaden × Schüsse × wie oft sie in den gekämpften Runden feuert. Geprüft an drei
      Berichten: Die Zahl der Schüsse stimmt, und Waffen mit doppeltem Grundschaden treffen etwa doppelt so hart
      (Schnitt je Waffe 1,7 bis 2,3). Bleibt „geschätzt“, bis ein Kampf nach einem Ausbau es bestätigt.
    - Neues Urteil „knapp, nur mit Glück“ unter 8 % Reserve, auch bei Offizieren: Derselbe Aufbau streut von Kampf zu
      Kampf um bis zu 15 %, und ein Bericht kann ein guter oder schlechter gewesen sein. Genauer erst mit mehreren
      Berichten je Aufbau.
    - Offen: Ein Ausbau zwischen Kampf und Ansehen wird nicht erkannt, gerechnet wird vom heutigen Stand.
  - „Stufenvergleich“ (mehrere Stufen desselben Gegners nebeneinander) gestrichen am 22.12.: Das war eine Frage zu drei
    bestimmten Gegnern, keine Funktion für alle Spieler.
  - **„Holodeck“** (Name vom Admiral 22.12., vorher „Crew-Probe“; von ihm als sehr interessant gewählt; Skizze
    `NGO/bilder/mockup_holodeck.png`): dritter Reiter im Kampfberater. Offiziere der Brücke tauschen, Ränge und die
    Stufe des Schiffs ändern und sofort sehen, ob es in genau diesem Kampf gereicht hätte. Ein Tausch ändert auch die
    Grundwerte der Crew und das Captain-Manöver, deshalb höchstens „geschätzt“.
    - **Erste Fassung gebaut am 22.12.** (`battle_holodeck.h`, im Spiel noch zu prüfen): Infusion, Ränge und Kosten,
      Schiffsstufe, Namenssuche, Vorschläge, was man aufgibt. Rechnete nur mit verlorenen Kämpfen.
    - **Zweite Fassung gebaut am 22.12.** (`battle_effects.h`, Boni in `player_roster.cc`, im Spiel noch zu prüfen):
      rechnet für alle Gegner mit Waffenschaden, kritischen Treffern, Schüssen, Durchbruch, Isolytik, Apex, Brand,
      Hüllenbruch, Schild, Hülle, Reparatur und Captain-Manöver samt Gruppe. Neuer Balken „Dein Schutz“. Statt „nicht
      berechenbar“ steht da, was der Offizier tut oder warum er hier nichts bringt. Die Boni kommen live vom Konto, das
      gerade spielt, und werden beim Neuladen des Spiels verworfen. Zeitlich begrenzte Boni zählen nicht mit.
    - **Auch nach Siegen gebaut am 22.12.** (Idee und Freigabe vom Admiral, „Geht es noch besser?“; Skizze
      `NGO/bilder/mockup_berater_sieg.png`; im Spiel noch zu prüfen): „Crew & Ausbau“ zeigt Hüllenverlust, Kämpfe je
      Hülle und Dauer, was jeder Offizier dazu beiträgt und welche einzelne Änderung mehr brächte. Das Holodeck öffnet
      auch nach Siegen, mit drittem Balken „Hüllenverlust“ und dem Urteil „Besser“, „Gleich gut“ oder „Schlechter“. Die
      volle Hülle kommt aus den Flottendaten, die das Spiel ohnehin bekommt.
      - **Schild und kritischer Schaden berichtigt am 23.12.** (Fund und Freigabe vom Admiral, am 23.12. im Spiel bestätigt):
        Das Holodeck empfahl, Seska gegen Picard zu tauschen, und ließ den Schild außer Acht, den nur Seska oben hielt.
        Jetzt spielt es die Treffer des Gegners einzeln nach und nennt die Runde, in der der Schild bricht. Der Schild im
        Bericht enthält alles, was im Kampf wiederhergestellt wurde, das wird herausgerechnet. Zusätzlicher kritischer
        Schaden wird zum vorhandenen addiert. „Besser“ in Grün steht nur, wenn es sicher ist, sonst „Könnte besser
        sein“. Geprüft an 18 gewonnenen Kämpfen, der Tausch in beide Richtungen trifft auf rund 5 %. Ohne einzelne
        Treffer, bei Zerfall oder wenn der Bericht nicht aufgeht, bleibt die alte Rechnung mit einem Hinweis.
      - **Fünf weitere Lücken bearbeitet am 23.12.** (Frage und Freigabe vom Admiral; gilt auch für „Crew & Ausbau“, im
        Spiel noch zu prüfen):
        - Grundwerte der Offiziere (Angriff, Verteidigung, Gesundheit) fehlten in der Rechnung: erst mit Hinweis und
          höchstens „Könnte besser sein“, seit dem 23.12. genau gerechnet (nächster Punkt).
        - Was mit jedem Treffer wächst (Decius, Byr Ch'Kelrer, Azetbur, Annorax), zählt einmal und heißt „wächst im
          Kampf“. Geht so ein Offizier, gibt es kein „Besser“. Der genaue Zuwachs ist offen, bis ein Bericht mit so einem
          Offizier vorliegt.
        - Was nur in den ersten Runden wirkt, zählt nur für diese. Was erst ohne Schild wirkt, zählt nur, wenn der Schild
          im Kampf wirklich brach.
        - Auch nach einer Niederlage werden die Treffer einzeln nachgespielt (ab zwei Runden).
        - Fällt ein Zustand wie Moral oder Brand mit dem Offizier weg, der ihn brachte, wird abgezogen, was Offiziere
          unter Deck, Forschung und Technologie davon hatten.
        - Geprüft an 24 Berichten: 22 Siege ergeben unverändert dasselbe, die Niederlage gegen einen 78er geht jetzt auf.
      - **Grundwerte der Offiziere genau gerechnet** (gebaut und im Spiel geprüft am 23.12.; gilt auch für
        „Crew & Ausbau“, `battle_core_stats.h`):
        - Je Wert zählt die Summe über alle Offiziere an Bord, auch die unter Deck, mal (1 + Offiziersboosts des
          Spielers). Die Summe erreicht eine von zehn Stufen, Schwelle und Höhe hängen am Schiff.
        - Wirkung einer Stufe: Gesundheit auf Hülle und Schild, Verteidigung auf die Hauptabwehr des Schiffstyps, beides
          genau. Angriff auf den Schaden, als Höchstwert. Belegt ist die Hauptabwehr nur beim Abfangjäger (Ausweichen);
          Panzerung beim Schlachtschiff und Schildablenkung beim Forschungsschiff sind angenommen, beim
          Vermessungsschiff bleibt sie offen.
        - Die Crew kommt aus dem Kampfbericht im Spiel (`fleetsOfficers_`), auch wer unter Deck nicht ausgelöst hat.
          Werte, Stufen und Boosts kommen vom gerade spielenden Konto. Keine Anfragen an den Server.
        - Selbstprüfung: Ergibt die Rechnung nicht die drei Boni aus dem Bericht, bleibt es beim Hinweis und bei „Könnte
          besser sein“.
        - An 21 Berichten geprüft, alle Boni getroffen; die Besatzung unter Deck war dabei von Hand ergänzt. Im Spiel an
          zwei Kämpfen bestätigt, mit einem Abfangjäger und einem Vermessungsschiff: Crew ausgelesen (Log: „officers
          aboard“, „own values counted“), Boni getroffen. Tausche mit sinkender und mit steigender Stufe richtig
          benannt. Noch nicht im Spiel gesehen: Schlacht- und Forschungsschiffe.
      - **Lesetest Bonusstufen** bestanden am 23.12.: Das Spiel schickt Stufen, Schwellen je Schiff und Boosts. Die Flotten
        im All nennen dagegen nur den höchsten möglichen Bonus, nicht den erreichten.
      - An elf Berichten geprüft: Jede Runde wird ein fester Anteil des Hüllenschadens der Vorrunde repariert, die
        letzte Runde nie. Damit zählen Schutz, Reparatur und kürzere Kämpfe.
      - Probe mit getauschtem Captain gegen denselben Gegner: Runden und Kämpfe je Hülle in der einen Richtung genau
        getroffen, in der anderen drei Runden zu vorsichtig.
      - **Schaden in den Schild, Moral und Captain-Manöver** (gebaut und im Spiel geprüft am 23.12.: Janeway mit zwei
        Zeilen, Carol Marcus mit Zahl, Harry Kim, B'Elanna Torres und Neelix mit dem neuen Urteil. Noch nicht im Spiel
        gesehen: eine Zahl für Moral, dafür war der Gegner zu stark gepanzert):
        - Schildabmilderung hat jetzt eine Zahl (Janeway, Carol Marcus, SNW-Pike, Einer von Elf). Der Bericht nennt je
          Treffer den Anteil an der Hülle: ohne Zutun 20 %, davon geht der Wert der Fähigkeit ab. „Bei Hüllenschaden“
          zählt nach jeder Waffe, die die Hülle erreicht, bis zum Ende der Runde. Passt zu allen 16 Berichten mit Carol
          Marcus und dreien mit Pike (genau 14 Punkte weniger). Janeways 6 Punkte einzeln sind nicht belegt: Neben Carol
          Marcus ging der Rest schon ganz in den Schild.
        - Selbstprüfung: Passt ein Treffer nicht dazu, bleibt es bei „schützt, wie viel ist offen“.
        - Moral sind 10 % mehr Durchschlag (stfc-toolbox), gerechnet als Höchstwert. An eigenen Berichten nicht belegt:
          In den drei Kämpfen mit Neelix war der Gegner dafür viel zu stark gepanzert.
        - Captain-Manöver und Brückenfähigkeit stehen in „Deine Crew in diesem Kampf“ als zwei Zeilen mit eigenem Urteil,
          wenn beide im Kampf wirken.
        - Behoben am 23.12.: Harry Kim und B'Elanna Torres unter Deck bekamen „bringt hier nichts: Gegner brennt schon“
          bzw. „Hülle ist schon offen“, obwohl sie den Zustand selbst auslösen. Jetzt zählt der Kampf ohne sie, auch mit
          dem, was andere aus dem Zustand ziehen. Bringt ihn ein anderer Offizier oder die Technologie auch, bleibt es
          dabei. In den sieben Berichten war der Kampf nach ein bis zwei Runden vorbei: „ändert hier kaum etwas“.
      - Andere Offiziere unter Deck schlägt er noch nicht vor.
    - **Noch offen:** Werte wie Waffenschaden sind Höchstwerte („höchstens +5 %“), das Urteil damit nie besser als
      „könnte reichen“. Der Grund: Im Kampf wirkt noch ein Faktor von 2 bis 4, den die bekannten Boni nicht erklären.
      Suchen, sobald Berichte vorliegen, in denen nur ein Offizier anders war. Ohne Zahl bleiben Zuschläge nach
      Offizierswerten und gesenkter Gegnerschaden.
    - **Formeln gefunden am 22.12.** (stfc.phd, stfc-toolbox): Boni auf Waffenschaden addieren sich, kritischer Schaden
      multipliziert den Treffer, Isolytik `(1 + Bonus) × (1 + Kaskade)`, danach Apex und Schildanteil. Die Reihenfolge der
      Abzüge stimmt bei allen geprüften Treffern aus fünf Berichten. Weil Boni sich addieren, braucht die Rechnung die Boni,
      die der Spieler schon hat.
    - **Lesetest `bonus_probe.cc`** („Meine Boni“, freigegeben und gebaut 22.12., nur mit Lesetests, **bestanden am
      22.12.**: aus den gelesenen Boni ergeben sich genau die Startwerte im Bericht): schreibt
      `community_patch_bonus_probe.json` mit den Boni aus Forschung, aktiven Buffs und verbotener Technologie, je Wert
      zusammengezählt, und den Buffs der eigenen Flotten im All. Keine Anfragen.
    - **Lesetest Forschung** (im selben `bonus_probe.cc`, freigegeben und gebaut 22.12., **bestanden am 22.12.**): schreibt
      `community_patch_research_probe.json` mit jeder Forschung, die noch nicht auf der Höchststufe ist, auch nicht
      begonnene: Wert heute und auf der nächsten Stufe, Kosten mit Bestand, Dauer und Voraussetzungen. Keine Anfragen.
      Grundlage für die Top 3 der Forschungen je Gegner. Abgeglichen mit stfc.space und stfc.phd: Stufen und Kosten gleich.
    - **Lesetest Technologie und Flottenkommandanten** (im selben `bonus_probe.cc`, freigegeben und gebaut am 22.12.,
      **bestanden am 22.12.**; Hinweis vom Admiral, dass beide im Kampf mitzählen): schreibt `community_patch_tech_probe.json` mit
      jeder verbotenen und Chaostechnologie (Beschreibung aus dem Spiel, Wirkung mit Chance je Level, eigener Stand, auf
      welchem Schiff) und den Fähigkeiten der Kommandanten mit Stand. Keine Anfragen.
      - Aktive Fähigkeiten der Kommandanten zählen als Bonus mit.
    - **Technologie des Schiffs in der Rechnung, Reiter „Crew & Ausbau“ als Beta: gebaut am 22.12., wartet auf Test**
      (Freigabe vom Admiral; `battle_effects.h`: `AddTech`, Daten live in `player_roster.cc`): gilt für Offiziere,
      Forschung und Holodeck. Unter den Reitern steht, welche Technologie eingerechnet ist.
      - Hüllenbruch und Brand zählen nur in den Runden, in denen der Bericht die Technologie auslösen lässt. Ein Offizier
        mit derselben Wirkung bekommt nur noch die Runden ohne sie, und wer einen Hüllenbruch braucht, zählt jetzt mit.
      - Das erklärt einen Teil des unbekannten Faktors: Mit Hüllenbruch trifft jeder kritische Treffer rund 1,5-mal so
        stark. Offen bleibt etwa 1,9.
      - Zeigt der Bericht andere Technologie als heute am Schiff, gilt die aus dem Bericht. Boni ohne eigene Zeile im
        Bericht kommen vom heutigen Stand.
      - Bedingung 246 (bei Apex-Barriere und Brand) gilt als erfüllt: Kein Text nennt sie, und Berichte zeigen sie
        wirkend. Dadurch schlägt der Berater jetzt auch Offiziere mit Brand unter Deck vor.
    - **Tabellen „Technologie deines Schiffs“ und „Deine Kommandanten“: gebaut am 22.12., wartet auf Test** (Skizze
      `NGO/bilder/mockup_technologie_v2.png` vom Admiral freigegeben; `battle_fittings.h`, Daten live in
      `player_roster.cc`): je Platz am Schiff die beste andere eigene Technologie, dazu bis zu drei Kommandanten mit Namen.
      - Wunsch vom Admiral: Alle eigenen Kommandanten zählen, auch die nicht eingesetzten. Geprüft werden Tausch,
        Auslösen vor dem Kampf, andere Fähigkeit derselben Reihe und Steigern. Was wegfällt, ist abgezogen.
      - Wirkungen für wenige Runden zählen nur in diesen Runden, nach dem Schaden je Runde aus dem Bericht.
      - Ein Wechsel der Technologie wird erst ab 2 % empfohlen, darunter ist die Schätzung zu ungenau.
      - Grenzen: Ob eine auslösbare Fähigkeit im Kampf lief, steht nicht in den Daten, ebenso wenig ihre Dauer. Kosten
        und Voraussetzungen fürs Steigern fehlen. Boni, die nur mit dem wegfallenden Zustand wirken, sind nicht abgezogen.
      - Im Test prüfen: Namen, „eingesetzt“, Stufen und das Schiff, auf dem die Technologie liegt.
    - **„+ Erweiterte Analyse“ im Reiter „Crew & Ausbau“: gebaut am 22.12., wartet auf Test** (Wunsch vom Admiral, weil der
      Reiter mit allen Tabellen zu hoch wurde; `NGO/bilder/vorschau_erweiterte_analyse.png`): Immer zu sehen ist nur „Deine
      Crew in diesem Kampf“. Ein Klick öffnet die große Version mit allem, ein zweiter schließt sie. Bei jedem neuen
      Bericht ist sie wieder zu.
    - **„Forschung: Top 3 gegen diesen Gegner“: gebaut am 22.12., wartet auf Test** (Idee und Freigabe vom Admiral;
      Skizze `NGO/bilder/mockup_forschung_v2.png`; `battle_research.h`, Daten live in `player_roster.cc`): in „Crew &
      Ausbau“ unter dem Schiff, auch nach Siegen. Zweig, nächste Stufe, „Jetzt möglich“ (bis eine andere Forschung oder
      ein höheres Gebäude fehlt), Material mit Bestand. Sortiert nach „Jetzt möglich“.
      - Keine Forschung ist fest eingebaut: Es zählt, was ihre Boni tun, neue kommen von selbst dazu. Artefakte, Skins und
        Kommandanten-Fähigkeiten (Zweige ohne Forschungszeit) sind nicht dabei.
      - Hat das Rundenlimit entschieden, zählt nur Schaden. Forschung ohne Zahl wird unter der Tabelle mitgezählt.
      - Nicht eingerechnet: Kostenrabatte und eine gerade laufende Forschung. Stärkere, noch gesperrte Forschung nennt sie
        nicht. Fraktionsruf als Voraussetzung liest sie nicht, solche Forschung zählt als „ohne Zahl“.
      - Ein Fenster, das höher als der Bildschirm wäre, wird jetzt verkleinert.
    - **Rechenfehler behoben am 22.12.** (auch für Offiziere und Holodeck): Apex-Schredder und Durchschlag, Panzerung,
      Ablenkung und Ausweichen addieren sich zu dem, was der Spieler schon hat, und von neuer Apex-Barriere nimmt der
      Schredder des Gegners denselben Anteil wie von der alten. Vorher waren diese Werte zu hoch.
      - Bedingungen „Schiffsgrad 4 bis 7“ (123, 176, 251, 83003) heißen „ab Grad“: Der Server führt bei einem Schiff mit
        Grad 7 auch die Boni für Grad 4, 5 und 6 als aktiv. Fraktion und Schiffstyp des Gegners kommen jetzt aus den
        Spieldaten, Boni nur für Energie- oder kinetische Waffen zählen nach deren Anteil am Waffenschaden.
    - **Vorgabe vom Admiral 22.12.: muss bei jedem Spieler stimmen, nicht nur bei ihm.** Boni immer live aus den Daten
      dessen lesen, der gerade spielt, nichts fest einbauen und nichts von einem Konto auf ein anderes übertragen (auch
      nach einem Kontowechsel). Fehlt ein Wert, sagt das Holodeck es und rechnet nicht mit fremden Zahlen.
    - Vorgabe vom Admiral 22.12.: für alle Gegner, nicht auf Polaron und Infusion zugeschnitten. Einheit ist der Schaden
      an der Hülle und der eigene Schutz, je im Verhältnis zum Kampf.
    - Offiziere über eine Namenssuche wählen (Wunsch vom Admiral 22.12.), ohne Suche nur die besten Vorschläge.
    - Abwehrformel geprüft an den Treffern des Gegners in vier Berichten (SNAKEHEAD, Abfangjäger): Anteil aus Panzerung,
      Schildablenkung und Ausweichen gegen die Durchbruchswerte, `1/(1+4^(1,1-x))`, Gewichte 0,2/0,2/0,55. Mit einem
      Faktor von 3,5 bis 3,7 auf die eigenen Abwehrwerte (Wirkung im Kampf) trifft sie alle vier. Für den eigenen
      Schaden an normalen Gegnern noch ungeprüft, dafür fehlen Berichte.
    - **Lesetest `battle_probe.cc`** (Auftrag vom Admiral 22.12., gebaut 22.12., nur mit Lesetests, nie im Release):
      Ordner `community_patch_battle_probe` im Spielordner. Jeder PvE-Kampf kommt mit seiner Kurzfassung in
      `battles.tsv`. Der volle Bericht (`<Kampf>.csv`) und Stufe und Ränge dazu (`<Kampf>.json`) kommen, sobald der
      Spieler den Bericht öffnet: Von selbst bekommt das Spiel nur die Kurzfassung. Ohne PvP und Armadas, keine
      Anfragen. Die Dateien enthalten den eigenen Spielernamen und gehören nicht ins Repo.
    - Behoben am 22.12.: Wirkungsart 2 ist Waffenschaden und galt in „Crew & Ausbau“ als „wirkt nicht im Kampf“. Nur
      ohne Werte heißt sie „kein Manöver“. Ein Tausch steht dort jetzt als „geschätzt“.
  - **Crewberater** (freie Simulation von Crew, Schiff und Gegner): bleibt vorgemerkt, vielleicht für den zweiten
    Bildschirm („Die Brücke“). Offen: Panzerung, Durchbruch und Zufallseffekte lassen sich noch nicht sicher berechnen.
  - **Reiter „Crew-Vergleich“** (früher eigener Punkt „Crew-Labor“, auf Wunsch vom Admiral am 22.12. hier
    aufgenommen; L, Lesetest nötig): misst je Crew, Schiff und Gegner den Hüllenverlust und rechnet hoch, wie viele
    Kämpfe bis zur Reparatur möglich sind. Dieselben Messungen prüfen die Vorhersagen des Beraters. Zu klären: Der
    volle Kampfbericht (Crews, Hülle vorher/nachher) kommt womöglich nur beim Öffnen; sonst Hülle und Crew aus den
    eigenen Flottendaten vor und nach dem Kampf lesen. Lesetest nach „Crew & Ausbau“ vorschlagen, damit das Sammeln
    früh beginnt.
  - **Grundsatz (Vorgabe vom Admiral 22.12.): allgemein rechnen, nicht je Gegner oder Crew.** Niemand muss Berichte
    sammeln; der Bericht der gerade geöffneten Niederlage reicht als Ausgangspunkt:
    - Der Bericht misst den Gegner: welche Schadensart zur Hülle durchkommt, was abgewehrt wird, wie viel fehlt. Keine
      fest eingebauten Regeln für einzelne Gegner.
    - Regeln je Wirkung einer Fähigkeit statt je Offizier: 601 wirksame Fähigkeiten haben 76 Wirkungsarten
      (`modifier`) und 65 Bedingungscodes (gezählt 22.12.); Abbau, Fracht und Ähnliches fallen für den Kampf weg.
    - Vom gemessenen Kampf aus Crews und Beförderungen durchrechnen, sortiert nach „reicht zum Sieg“ und Kosten.
    - Genau rechnen, wo die Regel bekannt ist (Infusion); sonst als Schätzung kennzeichnen (Panzerung, Durchbruch),
      Zufallseffekte als Spanne.
    - Berichte, die der Spieler ohnehin öffnet, vergleichen Vorhersage und Ergebnis: ein Bonus, keine Voraussetzung.
    - Künftige Gegner und Waffenarten ohne Mod-Update: Gegner, Waffen und Fähigkeiten aus den Spieldaten lesen, Schaden
      und abgewehrten Anteil je Schadensart aus den Spalten des Berichts. Eine unbekannte Wirkung mit dem Text des
      Spiels zeigen und als „noch nicht berechenbar“ kennzeichnen, nie raten.
    - Keine fremden Seiten abfragen; stfc.space dient nur uns zum Gegenprüfen.
  - **Regeln für jede Aussage (vom Admiral bestätigt 22.12.):**
    1. Diagnose für alle PvE-Kämpfe, auch gegen unbekannte Gegner.
    2. Konkreter Rat nur mit bekannter Rechenregel. Jede Aussage trägt ein Etikett: „berechnet“, „geschätzt“ oder „noch
       nicht berechenbar“.
    3. Keine Siegchance in Prozent, solange sie geraten wäre.
    4. Neue Berichte vergleichen Vorhersage und Ergebnis und melden Abweichungen.
  - **Crew-Hinweis (Wunsch vom Admiral 22.12.):** anzeigen, wenn ein Offizier in diesem Kampf eher nutzlos ist oder es
    unter den eigenen Offizieren etwas Besseres gibt.
    - Nutzlos heißt belegbar: Bedingung passt nicht zum Gegner oder Schiff, die Wirkung betrifft den Kampf nicht (Abbau,
      Fracht), sie steigert eine Schadensart, die der Gegner ganz abwehrt, oder sie löste laut Kampflog nie aus. Offiziere
      auf der Brücke stehen im Bericht, unter Deck nur die, die ausgelöst haben.
    - Besser heißt: gleiche Wirkung mit höherem Wert beim jetzigen Rang und passender Bedingung („berechnet“). Beim
      Tausch verschiedener Wirkungen (Schutz gegen Schaden) beide Folgen nennen, ohne Urteil. Captain-Manöver und
      Gruppenbonus mitrechnen.
    - Geprüft an den Polaron-Berichten: Una, M'Benga und Ush'Yn (Planetenlandung) bringen Infusion, aber nur gegen
      FKR-Geschwader, hier also nutzlos. Uhura passt: statt Ortegas 56,4 % statt 55 % Infusion, dafür ohne dessen
      Polaron-Schutz; für Stufe 75 (nötig 58,6 %) reicht das nicht.
    - Offen: Bedeutung der Bedingungscodes (Zahlen ohne Namen im Schema, über die Fähigkeitstexte zuordnen).
  - Grenzen (geprüft 22.12.): 200 von 200 Treffern ohne Infusion aus vier Berichten lassen sich aus den Spalten genau
    nachrechnen. 63 von 76 Wirkungsarten haben im Schema einen Namen, die Infusion (94005, 94006) nicht. Eine neue
    Schadensart wird erkannt und gemessen, die Rechenregel braucht ein Mod-Update; oft nennt sie der Fähigkeitstext
    („Jeder 1.000. Infusionskondensator wandelt 1 % …“). Spalten nach der Überschrift lesen, nicht nach der Position.
    Nicht möglich: beste Crew für beliebige Gegner, Vorhersage für PvP und Armadas.
  - Stufe 1, Diagnose: Rundenlimit oder zerstört, Resthülle des Gegners, wie viel mal mehr Schaden nötig ist, Schaden
    nach Art und abgewehrter Anteil. Quelle: Bericht-Export wie in `battle_summary.h`, dazu dessen Werte-Abschnitt
    („Flottentyp“: Durchbruch, Treffsicherheit, kritische Treffer), den die Kurzfassung noch nicht auswertet.
  - Stufe 2, Vorschläge: vorhandene Offiziere einsetzen, Offizier leveln oder befördern, Schiff ausbauen; sortiert nach
    „sofort möglich“ und Kosten. Level steigert die Grundwerte (`OfficerCoreStatSpec`), die Fähigkeitswerte sind nach
    Rang gestaffelt (`BuffSpec.rankedBuffValues`); `rankedValueType` vor dem Bau prüfen.
  - Stufenvergleich (gestrichen am 22.12.; die Rechnung bleibt als Beispiel stehen): mehrere Stufen desselben Gegners nebeneinander, je Stufe was dafür
    gelevelt sein muss. Vor dem Bau ein Mockup.
    - Je Stufe: Hülle, nötiger und vorhandener Wert (hier Infusion), nötiger Rang und Level je Offizier, Kosten und
      fehlende Splitter ab heute, erwartete Siegrunde; „sicher“ oder „meist“ je nach Glück.
    - Der günstigste Weg zählt über alle Stufen: Ausgaben für die kleinere Stufe zählen für die größere mit.
    - Ein Bericht gegen irgendeine Stufe misst den eigenen Schaden, die Hülle der anderen Stufen kommt aus den
      Spieldaten. So geht der Vergleich vor dem ersten Kampf gegen eine neue Stufe.
    - Jede Stufe gibt es als Schlachtschiff, Abfangjäger und Forschungsschiff, teils mit anderer Hülle: als Spanne zeigen.
    - Beispiel Polaron-Prototyp (Planetenlandung Kirk und Scotty, 8 Schussrunden, Schaden aus vier Berichten; über 55 %
      hochgerechnet, nicht gemessen):

      | Stufe | Hülle | nötige Infusion | reicht mit | ergibt |
      |---|---|---|---|---|
      | 75 | 40,3 Bio | 59–67 % | Kirk Rang 3, Scotty Rang 3 (meist) | 65 % |
      | 76 | 105–109 Bio | 152–182 % | Kirk Rang 5, Scotty Rang 3 | 195 % |
      | 77 | 156–160 Bio | 227–268 % | Kirk Rang 5, Scotty Rang 5 | 300 % |

    - Offiziere und Schiff zusammen rechnen (Vorgabe vom Admiral 22.12.): Sie verbrauchen verschiedene Ressourcen, also
      mehrere Mischungen nebeneinander zeigen und nicht in eine gemeinsame Währung umrechnen. Beispiel SNAKEHEAD mit
      Waffen Stufe 5, Stufe 77: Kirk Rang 5 und Scotty Rang 4 reichen mit allen Waffen auf Stufe 6 meist und auf Stufe 8
      sicher; mit Scotty Rang 5 reichen die Waffen wie sie sind.
    - Anteil einer Waffe am Schaden: mittlerer Schaden × Schüsse × Zahl der Salven in den verfügbaren Runden (aus
      `warmUp` und `coolDown`). Danach die Waffen einzeln nach Zuwachs und Kosten ordnen.
  - Stufe 3, Prognose in Prozent: Vorhersage mit dem nächsten Kampf abgleichen, zusammen mit dem Crew-Vergleich. Bis auf
    die Infusionsregel (unten) ist die Kampfformel nicht bekannt, Schätzungen als solche kennzeichnen.
  - Ausgewertet 22.12.: zwei exportierte Polaron-Berichte, Sieg (Stufe 74) und Niederlage (Stufe 75, 5,6 % Resthülle).
    Stufe 1 lässt sich daraus berechnen: Es fehlten rund 6,4 % Waffenschaden.
    - Die Hülle trifft nur Infusionsschaden; normaler Schaden wird zu 100 %, isolytischer zu 98 % abgewehrt.
    - Rundenlimit: „Hyperthermischer Zerfall“ (im Bericht 100 %, Stabilisator 0 %) zerstört das Schiff zu Beginn von
      Runde 9, es zählen also 8 Schussrunden. Als eigene Todesursache anzeigen.
    - Infusionsregel, vom Admiral bestätigt: Infusionsanteil am Gesamtschaden = Kondensatoren × (1 + Verstärkung) ÷
      100.000. Beispiel: Planetenlandung Kirk 50.000 und Scotty 10 % ergeben 55 %, wie in beiden Berichten.
    - Beispiel Stufe 2 für diesen Kampf (nötig: 58,6 %): Scotty Rang 2 (15 %) ergibt 57,5 % und reicht knapp nicht,
      Rang 3 (30 %) ergibt 65 % und reicht; Kirk Rang 4 (90.000) ergibt 99 %, Sieg in etwa 5 Runden. Also immer mehrere
      Ränge voraus rechnen, nicht nur den nächsten.
    - Pro Runde verliert der Gegner zusätzlich 1 % Hülle, die bei keinem Treffer steht (vermutlich Brennen); mitrechnen.
  - Lesetest Offiziere (`officer_probe.cc`, nur mit `-Dread-tests`) – *bestanden 22.12.*, schreibt
    `community_patch_officer_probe.json`. Alles kommt beim Spielstart ohnehin an, keine eigene Serveranfrage:
    - Alle 309 Offiziere mit Namen, Level, Rang, Splittern, Fähigkeitstexten und Werten für jeden Rang; Kosten und
      Bestand (Offizierslorbeeren, Abzeichen, EP), dazu ob Splitter, Material und Level für den nächsten Rang reichen.
      Mit den Anzeigen im Spiel verglichen: Planetenlandung Kirk und Scotty.
    - Splitter zählen gesamt, nicht je Rang: „170/300“ im Spiel sind 570 von 700.
    - Captain-Manöver hängen nicht am Rang, sondern an der Crew: Grundwert plus Anteil je Partner derselben Gruppe, mit
      anderer Klasse mehr (Kirk 20 % + 2 × 40 % = 100 %, wie im Bericht; an weiteren Kämpfen noch zu prüfen).
    - Wofür eine Fähigkeit gilt, steht im Text und in den Bedingungscodes; „FKR-Feinde“ und „FKR-Geschwader“ sind
      verschieden (M'Benga und Una wirken laut Text nur gegen Geschwader).
  - Lesetest Gegner (`hostile_probe.cc`, nur mit `-Dread-tests`) – *bestanden 22.12.*, schreibt
    `community_patch_hostile_probe.json`. Alles kommt beim Spielstart ohnehin an, keine eigene Serveranfrage:
    - 6.865 Rümpfe (`HullSpecs`, Spielerschiffe und Gegner), 37.407 Bauteile (`ComponentSpecs`), 1.401
      Schiffsfähigkeiten (`ShipBonusBuffSpecs`), 1.243 davon mit Text (Kategorie `ship_buffs`, `ship_ability_desc_…`).
    - Verglichen am Polaron-Prototyp: Hülle wie bei stfc.space (Stufe 51, 60, 74–77) und wie in vier Kampfberichten.
    - Die Stufe steht nur im Schlüssel des Rumpfs (`Hull_L75_Explorer_Fed_Polaron_S1E1_G…`). stfc.space nutzt andere
      Nummern für Gegner, also über Schlüssel und Namen zuordnen. Bauteil -1 ist ein leerer Platz.
    - Neue Waffenarten sind erkennbar: Polaron ist `ComponentSubType` 6 und fehlt in unserem Schema.
    - Der Fähigkeitstext nennt die Regeln des Gegners (Standardschaden wirkungslos, Zerfall nach Runde 8).
    - Die Datei ist rund 14,5 MB groß; im fertigen Feature nur den gerade gebrauchten Gegner aufbereiten.
  - Lesetest Schiffsausbau (`ship_probe.cc`, nur mit `-Dread-tests`) – *bestanden 22.12.*, schreibt
    `community_patch_ship_probe.json`. Alles kommt beim Spielstart ohnehin an, keine eigene Serveranfrage:
    - Alle Schiffe des Spielers mit Stufe, Level und Bauteilen (`Ships`). Der weitere Ausbau eines Bauteils folgt
      `ComponentSpec.upgradeIds`, mit eigenen Werten je Stufe; SNAKEHEAD-Waffen: rund 6–9 % mehr Grundschaden je Stufe.
    - Kosten stehen in `BlueprintSpecs` (`craftCosts`; vom Bauteil über `outputReferenceToId` zur Blaupause), der
      Bestand in `Resources`.
    - Schussmuster aus den Waffendaten (4-2-2-4-2-2-4-2 Schüsse in Runde 1–8) wie in den Kampfberichten.
    - Schiffslevel (`ShipLevelUpBonusBuffsSpecs`, geprüft an der SNAKEHEAD) haben nur die Wirkungen 60 und 61,
      vermutlich Hülle und Schild, also keinen Waffenschaden.
    - Noch zu prüfen: Kosten gegen die Anzeige im Spiel (Rabatte aus der Forschung fehlen in den Grundkosten) und ob
      mehr Grundschaden eins zu eins im Kampf ankommt (Kampf nach einem Waffenausbau).
  - Noch nicht ausgelesen: verbotene Technologie als weiterer Weg zu mehr Schaden oder Infusion.
- [ ] **Kampfzusammenfassung überarbeitet** (Wunsch vom Admiral 22.12.; M) – *gebaut 22.12., Mockup
  `NGO/bilder/mockup_kampfzusammenfassung_v5.png` freigegeben. Sieg gegen NPC im Spiel geprüft, offen:
  Niederlage, Armada, Discord-Bild*: ein Satz, was entschieden hat (am
  Rundenlimit: wie viel Schaden fehlte), Hülle und Schild beider Seiten als Balken, Schaden je Art mit „erzeugt“,
  „abgewehrt“ und „kam durch“, Brücke, Unter Deck und Tech mit Wirkung und Anzahl. Links alles vom Spieler, rechts der
  Gegner und die Beute. Dieselbe Vorlage (`battle_summary::Layout`) zeichnet Spielfeld und Discord-Bild.
  - „Brennen u. a.“ steht nicht im Bericht: verlorene Hülle des Gegners minus Treffer, nur solange er überlebt.
  - „Sonstiger“: angekommener Schaden, den die bekannten Arten nicht erklären (neue Waffenart).
  - Bei Fähigkeiten steht der Wert nur, wenn er eindeutig ist: Bruchteile als Prozent, ab 1.000 als Zahl.
  - Mehr als die Höhe bis zum „VS.“ belegt das Feld nicht: ab fünf Offizieren unter Deck zwei je Zeile, lange Beute
    gekürzt („+ N weitere“); das Discord-Bild zeigt alles.
  - Die Uhrzeit des Kampfes steht in Ortszeit; der Bericht liefert UTC.
  - Behoben am 22.12. nach Hinweis vom Admiral, im Spiel noch zu prüfen: 100 % ist die unbeschädigte Hülle wie im Spiel,
    nicht die zu Kampfbeginn. Der Balken zeigt den Verlust dieses Kampfes rot; bei einem schon beschädigten Schiff nennt
    ihn auch der Text („dir blieben 80 % Hülle, 4,2 % verloren“). Die unbeschädigte Hülle kommt aus dem geöffneten
    Bericht (`BattleResultData`, `maxShipHps_`), ersatzweise beim eigenen Schiff aus den Flottendaten; fehlt sie, steht
    „von der Hülle zu Beginn“ dabei. Das PvP-Urteil richtet sich weiter nach der Hülle zu Kampfbeginn.
- [ ] **Kampfzusammenfassung: Offiziere, Tech und Beute einklappbar** (Rückmeldung von Spielern 22.12.: „zu
  überladen“; S) – *gebaut 22.12.; Ein- und Ausklappen im Spiel benutzt, „immer eingeklappt“ wartet auf Test*: ein
  Knopf „Details“ direkt im Kampfbericht (Entscheidung vom Admiral: kein Schalter in ALT-E, ein Knopf statt drei).
  Jeder Bericht öffnet eingeklappt, der Knopf gilt nur für den offenen Bericht und wird nicht gespeichert. Das
  kopierte Bild zeigt dasselbe wie das Feld.
- [ ] **Kampfwertung für PvP** (Idee vom Admiral 22.12.; S–M) – *gebaut 22.12., Mockup
  `NGO/bilder/mockup_kampfwertung.png` freigegeben, wartet auf Test*: Urteil oben in der Kampfzusammenfassung nach der
  Resthülle des Siegers: über 70 % „Vernichtender Sieg“ / „Haushohe Niederlage“, 30–70 % „Klarer Sieg“ / „Klare
  Niederlage“, 10 bis unter 30 % „Knapper Sieg“ / „Knappe Niederlage“, darunter „um Haaresbreite“; überleben beide,
  „Unentschieden“. Dazu „Überraschungssieg“ / „Unerwartete Niederlage“ ab 20 % Unterschied der Schiffsstärke (steht im
  Bericht) und bei Niederlagen „Was hat gefehlt?“ (grob: Runden bei gleichem Hüllenschaden). Nur Schiff gegen Schiff,
  keine Raids, Stationen, Armadas, NPCs. `[ngo] battle_rating` (Standard an, ALT-E → Allgemein → Kampf), Grenzen in
  `battle_rating_limits`. Im Test prüfen: Aufbau eines PvP-Berichts, eigene Seite richtig erkannt (Log
  `[BattleSummary] … rated`), Niederlage, Unentschieden. Später auch in Statistik, Logbuch und Orden.

## Release 3.5 – Oberfläche überarbeiten (eigenes Release nach 3.0, festgelegt 23.12.2026)

Ergebnis der Durchsicht aller NGO-Fenster am 23.12., optisch und inhaltlich. Alle Mockups sind freigegeben, gebaut ist
noch nichts. Reihenfolge beim Bauen: erst 1 und 2 zusammen, weil beide dieselben kurzen Wirkungstexte brauchen, dann
Einstellungen, Statistik mit Orden und einheitlichem Look, zuletzt Allianz-Banner und Termine (unter „Geparkt“).

- [ ] **1. Crew & Ausbau mit „Erweiterte Analyse“** (L) – *Mockup
  `NGO/bilder/mockup_crew_ausbau_1.png` und `_2.png` freigegeben 23.12., noch nicht gebaut*
  - Optisch: Aufgeklappt stehen bis zu fünf Tabellen untereinander. Passt das nicht auf den Schirm, wird das ganze
    Fenster verkleinert, bei 1080p bis auf rund 9 Pixel Schrifthöhe.
  - Inhaltlich: Das Fazit fehlt. Auch bei aussichtslosen Kämpfen folgen viele Vorschläge, und nach einer Niederlage
    haben oft alle Offiziere dasselbe Urteil.
  - Aufbau: oben ein Satz als Ergebnis, darunter die drei besten Schritte, höchstens einer je Bereich. Was sicher
    reicht, steht vorn, mit „sofort möglich“ oder „Material nötig“.
  - Crew in einer Zeile je Fähigkeit: kurze Wirkung, Balken, nach Nutzen sortiert. Die Kurztexte kommen aus den
    Spieldaten, sonst bleibt der gekürzte Spieltext.
  - Schiff, Forschung, Technologie, Kommandanten und andere Offiziere als Knöpfe mit dem Wichtigsten darauf. Immer nur
    ein Bereich ist offen.
  - Aussichtslose Kämpfe: Die Mod sagt es klar und schlägt nichts vor, Nachsehen geht trotzdem.
  - Dafür nötig: auch Forschung, Technologie und Kommandanten in Kämpfe je Hülle umrechnen.
- [ ] **2. Holodeck** (M) – *Mockup `NGO/bilder/mockup_ui_holodeck.png` freigegeben 23.12., noch nicht gebaut*:
  Wirkungen der Offiziere sind meist abgeschnitten, „im Kampf 100 % · nötig 3 % · jetzt 20,7 %“
  ist schwer zu lesen. Idee: kurze eigene Wirkungstexte und ein klares Vorher/Nachher.
- [ ] **3. Statistik „Heute“ und „Woche“** (S–M) – *Mockup `NGO/bilder/mockup_ui_statistik.png` freigegeben 23.12., noch nicht gebaut*:
  Ruf-Punkte liegen auf den Zahlen, Uhrzeiten ragen am Rand aus der
  Karte, Werte sind abgeschnitten. Die Kachel „Beute“ zählt nur den größten Rohstoff, liest sich aber wie die Summe.
- [ ] **4. Einstellungen (ALT-E)** (M) – *Mockup `NGO/bilder/mockup_ui_einstellungen.png` freigegeben 23.12., noch nicht gebaut*:
  „Allgemein“ hat 26 Zeilen, Brücke und Lagebericht öffnet man zwischen Schaltern,
  und „Größe“ der Flottenleiste gilt unbemerkt auch für Kampfbericht und Kampfberater. Idee: nach Themen ordnen, Knöpfe
  zum Öffnen nach oben, eigene Größe für die Kampffenster.
- [ ] **5. Einheitlicher Look** (S) – *zum größten Teil im Mockup der Statistik*: Farben, Knöpfe und Überschriften der Statistik an die übrigen Fenster angleichen, eine
  Beschriftung fürs Kopieren, eine Schreibweise für Einheiten („Bio“ oder „Bio.“).
- [ ] **Orden: Balken bei den Fraktionen** (S) – *im Mockup der Statistik*: Er wirkt leer, obwohl Platin erreicht ist, weil Latinum so weit weg liegt.

So lassen: Brücke, Lagebericht und die eingeklappte Kampfzusammenfassung.

## Geparkt – vielleicht später
- **Missionssuche** (M–L, Kandidat Release 3; Skizze `NGO/bilder/mockup_ui_missionssuche.png` freigegeben 23.12., vor dem Bau erst Lesetest): Wunsch des Beta-Spielers 07.12. – Suche im Missionsbildschirm; ein Klick auf eine Meilenstein-Aufgabe springt direkt zur Mission.
- Countdown in der Ankündigung (Mockup `NGO/bilder/mockup_ui_allianz.png` freigegeben 23.12., noch nicht gebaut; offen: andere Zeitzonen): `!NGO Armada 20:00` zeigt „Armada in 1:25 h“ und erinnert per Windows-Meldung
- Allianz-Termine (im selben Mockup freigegeben): die Verteidigungsliste auch für Armadas, Events und Treffen
- Windows-Meldung bei Chat-Erwähnung (eigener Name oder Hervorhebungs-Wörter)

## Verworfen
- **Computerstimme** (22.12.): Meldungen mit der Windows-Stimme vorlesen. Die Hörproben (Stefan, Katja, Hedda) haben dem
  Admiral nicht gefallen.
- NGO-Netz (Mod-Nutzer teilen ihre Sichtungen über einen eigenen Server) – vom Admiral gestrichen 22.12. (bräuchte einen eigenen Server und Absprachen zum Datenschutz)
- Restzeit der Aufträge unter der Flottenleiste – doppelt: das Auftrags-Panel des Spiels zeigt Restzeit und freie Plätze schon (verworfen 30.11.)
- Chat-Zeitstempel in Ortszeit – unnötig
- Chat-Nachricht kopieren – braucht es nicht
- Hintergrund-FPS-Begrenzung – gebaut und wieder entfernt: unzuverlässig, das Spiel begrenzt sich selbst auf 30 fps
- Maustasten 4/5 unter Windows – das Spiel belegt sie schon
- Schwung beim Verschieben der Systemansicht – unnötig
