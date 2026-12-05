# NGO Community Mod – Backlog

Planung für den NGO-Fork (New Galaxy Order, Server 139). Gebaut wird auf dem Branch `spielwiese`.

**Grundsätze**
- Nur Komfort, kein Bot: Die Mod spielt nie selbst und sendet nur auf Klick des Spielers.
- Vor jedem Bau gibt es einen Vorschlag mit Aufwand und, wo sinnvoll, ein Mockup. Gebaut wird erst nach Freigabe.
- In Tests, Beispielen und Bildern stehen keine echten Spielernamen.

Stand: 04.12.2026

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
- [ ] **Buff läuft ab** (Aufwand M) – *gebaut 04.12., Test im Spiel steht aus*: Windows-Meldung kurz bevor ein aktiver Buff endet (Abbau, Kampf, Armada). Mockup: Text und Schalter
  Stand 04.12.: Lesetest bestätigt (Screenshot ExoComp-Plätze): Name und Wert stimmen („+75 %“), die 3 namenlosen Buffs gehören zur „7-Tage-Serie“. Mockup v2 (`NGO/bilder/mockup_tagesziele_buff_v2.png`) freigegeben, „7-Tage-Serie“ ausgenommen. Gebaut: `[ngo] buff_reminder` (5/10/15/30 Min., Standard 10, 0 = aus), eine Meldung pro Buff mit Namen, wieder bei verlängertem Buff. Im Spiel am 04.12. (Build `2efd927`): Die Erinnerung kam, aber dreifach, weil das Spiel „Überhitzter Strahlenverstärker“ unter drei Kennungen mit gleichem Ende führt. Behoben (freigegeben): eine Meldung pro Name und Ende.
  Stand 03.12.: Lesetest (Runde 3) liest die zeitlich begrenzten Buffs mit passenden Restzeiten (am 02.12. gegen den ExoComp-Bildschirm geprüft). Vor dem Bau zu beheben: Platzhalter `{0:P0}` im Namen statt des Werts (z. B. „+100 %“), falscher Name beim Infusions-Buff; 3 Buffs ohne Namen. Lesetest-Runde 4 am 03.12. gebaut (freigegeben): füllt den Platzhalter mit dem Wert des Buffs (z. B. „+100 %“) und schreibt je Buff Werteliste, Prozent-Anzeige, Art und Bild-Nummer ins Log, um Infusions-Buff und die 4 namenlosen Buffs (gleiches Ende wie die „7-Tage-Serie“) zuzuordnen. Vom Admiral gebraucht: Screenshot der aktiven Buffs im Spiel.
- [ ] **Tagesziele-Erinnerung** (S–M) – *gebaut 04.12., Test im Spiel steht aus*: Meldung zum Beispiel 1 Stunde vor dem Tagesreset, wenn noch Tagesziele zum Abholen offen sind. Mockup: Text und Schalter
  Stand 04.12.: Lesetest bestätigt: Tagesneustart 05:00 Uhr (aus dem Spiel), „kann abholen“ genau dann ja, wenn eine erreichte Truhe nicht abgeholt ist. Mockup v2 freigegeben. Gebaut: `[ngo] chest_reminder` (30/60/120/180 Min., Standard 60, 0 = aus), höchstens eine Meldung pro Tag; die Zahl der Truhen nennt sie, sobald die Tagesziele einmal offen waren (sonst „mindestens eine“). Im NGO-Fenster (ALT-E) rechts unter Friedensschild; „Fenster“ und „Mod-Updates“ dafür nach links (freigegeben). CI-Test zu `1b00268` rot: die Meldung endete mit doppeltem Punkt („noch 1 Std..“), am 04.12. behoben.
  Stand 03.12.: Die 47 einzelnen Tagesaufgaben liest die Mod (Punkte, erledigt, abholbar). Die Truhenleiste ist gefunden: Das Spiel führt sie als eigenen Eintrag „Tages-Meilenstein“ (Punkte 270, letzte abgeholte Truhe Nr. 6, abholbar ja/nein), ohne dass der Bildschirm offen sein muss; Schwellen 50/90/140/190/260/270 aus dem Tagesziele-Bildschirm. Lesetest-Runde 5 am 03.12. gebaut (freigegeben): eine Zeile zur Truhenleiste mit Restzeit bis zum Tagesreset, bei jeder Änderung und stündlich. Vom Admiral gebraucht: einmal eine erreichte Truhe ein paar Minuten liegen lassen, dann abholen, und das Log schicken.
- [ ] **Kampf-Statistik** (M): Knopf „Kampf-Statistik“ in der Kopfzeile des eigenen Spielerprofils (zwischen Titel „Spielerprofil“ und X, an den echten Elementen ausgerichtet; das eigene Profil erkennt die Mod am sichtbaren Knopf zum Ändern des Avatars), öffnet ein Popup mit Reitern „Heute“ (ab Tagesreset) und „Woche“ (ab Wochenreset). Inhalt: Kämpfe, Siege, Niederlagen nach Gegnertyp (Feinde, Spieler, Armadas, Stationen), Zahl der Raids, Angriffe auf die eigene Station, eigene Verluste mit Schiffsnamen; als Bild für Discord kopierbar, ohne fremde Spielernamen. Quelle sind nur die Kampf-Kurzfassungen, die das Spiel ohnehin hat: keine zusätzlichen Serveranfragen, deshalb ohne Beute, Schaden und verlorene Fracht (stehen nur im vollständigen Bericht). Das Spiel behält nur die letzten 300 Kämpfe (bei viel Feindkampf rund 1 Stunde), daher speichert die Mod Summen pro Tag in einer eigenen Datei im Spielordner, ohne Doppelzählung über die Kampf-Nummer; nach dem Spielstart gleicht sie mit den geladenen 300 Kämpfen ab. Raid-Beute offen: Der Admiral liefert am Wochenende einen Raid-Bericht nach, dann Entscheidung, ob nur Raid-Berichte abgerufen werden. Mockup am 02.12. freigegeben, Konzept am 02.12. angepasst. Lesetest (`battle_stats_probe.cc`, vor Release 2 entfernen; am 04.12. auf den geöffneten Bericht und LastRaidedInfo verkleinert, bleibt bis zur Raid-Beute-Entscheidung), Runde 2 am 02.12.: eigenes Profil erkannt, Titel und X vermessen, Beute im geöffneten Bericht lesbar (Rohstoff und Menge). Testbuild am 02.12. gebaut (`battle_stats.cc`, `[ngo] battle_stats`): ohne Raid-Beute und noch ohne Discord-Bild; Spieltag ab 05:00 Ortszeit (`battle_stats_reset_hour`), Woche Montag bis Montag; Summen pro Tag in `community_patch_battle_stats.toml` (14 Tage), das Log schreibt alle 10 Minuten die Tagessumme zur Kontrolle. Am 03.12. geprüft: Tageswechsel um 05:00 und Neustart klappen; ein Verlust (Serene Squall) blieb ohne Namen, weil die Flotte nicht mehr in der Flottenleiste stand, daher Ersatz über den Rumpfnamen aus dem Kampfbericht (gebaut 03.12., `20926e1`, Test beim nächsten solchen Verlust). Offen: Raid-Beute (Raid-Bericht am Wochenende), Discord-Bild, Schalter in den Einstellungen.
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
- [ ] **Guide 2.0, Release-Text, Discord-Bilder** (M): dabei „Auftrags-Restzeiten“ aus Ausblick-Bild, discord.png, Feature-Bild, Guide und „Als Nächstes“ im Release-Text entfernen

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
- [ ] **Offizier-Voreinstellungen: Reiter und eigene Reihenfolge** (M–L, Wunsch vom Admiral 05.12.) – *für Release 2 entschieden 05.12. (Favorit)*; *Mockup v2 `NGO/bilder/mockup_offizier_reiter_v2.png` freigegeben 05.12., Stufe 1 gebaut*: Reiter über der Liste („Alle“, eigene Reiter, „Ohne Reiter“), im Spiel hinzufügen, umbenennen, verschieben und löschen; Reiter-Schild an jedem Namen zum Einsortieren, ▲ ▼ an jeder Zeile für die Reihenfolge. Nur Anzeige: gespeichert in einer eigenen Datei der Mod nach Slot-Nummer, nur auf diesem PC, keine Anfrage an den Server (das Spiel könnte die Reihenfolge zwar auf dem Server speichern, das bleibt aber aus). Lesetest (`officer_preset_probe.cc`, Build c5614cd) ausgewertet 05.12.: 34 Voreinstellungen plus die Zeile zum Freischalten, je eine feste Slot-Nummer, die Liste läuft über den SmartScroller des Spiels. **Stufe 1 gebaut 05.12. (lokal, noch nicht gepusht):** `[ngo] officer_tabs` (`officer_tabs.cc`/`.h`) – Reiterleiste mit Zählern, „+“, „Reiter bearbeiten“ (umbenennen, < > verschieben, löschen mit Rückfrage, hinzufügen), Reiter-Schild an jeder Voreinstellung mit Auswahlliste; Datei `community_patch_officer_presets.toml`; Tests in `mod_logic.cc`. Erster Blick im Spiel 05.12. (Build 4b1c4c8): Reiter lagen übereinander (Breite gemessen, solange die Leiste unsichtbar war), Leiste blieb beim Zoomen an alter Stelle, Schild verdeckte bei langen Namen das erste Porträt – behoben: Leiste vor dem Messen sichtbar, folgt der Liste, Schild als Karteireiter an der Oberkante der Zeile. Im Spiel bestätigt 05.12. (c61add3): Einsortieren, Reiterwechsel, Umbenennen, Verschieben, Löschen, Zoomen. Mockup v3 freigegeben 05.12. und gebaut: Reiter als Spalte links neben der Liste, höchstens 15, hellere Farben, kein Reiter „Ohne Reiter“ mehr („Aus Reiter nehmen“ am Schild). Prüfauftrag Slot leeren (05.12.): das Spiel kennt nur Speichern (`officer_presets/assign_preset`, SaveOfficerPresetRequest) und Anwenden, kein Löschen; offen, ob SPEICHERN mit leerer aktueller Crew einen Slot leert (Test vom Admiral). Im Spiel bestätigt 05.12. (0926419): Spalte links (bei sehr großem Zoom zu eng, akzeptiert), Farben, „Aus Reiter nehmen“, hoch/runter, Grenze 15. Noch zu beobachten: SPEICHERN in einem gefilterten Reiter. **Stufe 2 freigegeben und gebaut 05.12.:** Startreiter PvE, PvP, Armada, Spezialcrews; eigene Reihenfolge mit ▲ ▼ an der Oberkante jeder Zeile (links vor dem Schild; tauscht im gewählten Reiter mit dem Nachbarn, die Liste bleibt an ihrer Stelle; gespeichert als `order` in der Datei); Lesetest `officer_preset_probe.cc` entfernt. Schalter im Einstellungs-Panel (ALT-E, „Offizier-Voreinstellungen“) nachgetragen 05.12. **Später (Admiral 05.12., Build d4e986c):** ▲ ▼ verschieben richtig, die neue Reihenfolge zeigt sich aber erst, wenn der Reiter neu geöffnet wird; erwartet: sofort sichtbar. Vermutung: RefreshItemWithContextIndex frischt die Karte nur auf, ohne die neue Crew zu binden; Abhilfe z. B. Liste neu aufbauen und die Scrollstelle wiederherstellen. Im Spiel zu prüfen: ▲ ▼ in „Alle“ und in einem Reiter, Schalter im Panel
- [ ] **Sitzungsstatistik** (früher Feierabend-Bilanz; L, Zusatz) – *für Release 2 nach den Offizier-Reitern, wenn Zeit (entschieden 05.12.)*: Gegenvorschlag vom Admiral 05.12.: vollständige Statistik der laufenden Sitzung im Profil – Dauer, Kämpfe und Niederlagen PvE/PvP, Raids; Beute (Rufpunkte bei den Fraktionen, Belohnungskisten mit Inhalt, Mining-Mengen, Event-Belohnungen, Raid-Mengen); aktuelle Plätze in Event-Bestenlisten (Spieler/Allianz). Kampf-Statistik soll darin aufgehen (Reiter „Diese Sitzung“, „Heute“, „Woche“). Mockup danach „richtig cool, mit Grafiken“. Machbarkeit 05.12.: alles aus Daten, die das Spiel ohnehin bekommt (Rohstoffänderungen, geöffnete Kisten, geöffnete Kampfberichte, TournamentManager), keine eigenen Anfragen; Quelle einer Rohstoffänderung liefert der Server nicht mit. Lesetest `session_probe.cc` gebaut 05.12. (lokal): Arten der Serverdaten, Rohstoffänderungen mit Namen, Echtzeit-Meldungen, geöffnete Kisten, Kampfberichte mit Beute, Event-Ränge; braucht Logs vom Admiral (mehrere Sitzungen)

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

## Geparkt – vielleicht später
- Countdown in der Ankündigung: `!NGO Armada 20:00` zeigt „Armada in 1:25 h“ und erinnert per Windows-Meldung
- Allianz-Termine: die Verteidigungsliste auch für Armadas, Events und Treffen
- Windows-Meldung bei Chat-Erwähnung (eigener Name oder Hervorhebungs-Wörter)
- Automatische Sicherung der Einstellungsdatei vor jedem Schreiben (die letzten 5)

## Verworfen
- Restzeit der Aufträge unter der Flottenleiste – doppelt: das Auftrags-Panel des Spiels zeigt Restzeit und freie Plätze schon (verworfen 30.11.)
- Chat-Zeitstempel in Ortszeit – unnötig
- Chat-Nachricht kopieren – braucht es nicht
- Hintergrund-FPS-Begrenzung – gebaut und wieder entfernt: unzuverlässig, das Spiel begrenzt sich selbst auf 30 fps
- Maustasten 4/5 unter Windows – das Spiel belegt sie schon
- Schwung beim Verschieben der Systemansicht – unnötig
