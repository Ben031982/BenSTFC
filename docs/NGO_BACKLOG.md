# NGO Community Mod – Backlog

Planung für den NGO-Fork (New Galaxy Order, Server 139). Gebaut wird auf dem Branch `spielwiese`.

**Grundsätze**
- Nur Komfort, kein Bot: Die Mod spielt nie selbst und sendet nur auf Klick des Spielers.
- Vor jedem Bau gibt es einen Vorschlag mit Aufwand und, wo sinnvoll, ein Mockup. Gebaut wird erst nach Freigabe.
- In Tests, Beispielen und Bildern stehen keine echten Spielernamen.

Stand: 30.11.2026

---

## Release 1 – veröffentlicht 30.11.2026 als v1.1.11.1-ngo.2 (nur Windows; Mac-CI rot bzw. ohne Rechner)

### Test im Spiel (Build 139)
- [x] Allianz-Ankündigung wird automatisch abgeschickt, Senden und Beenden (Testfälle D3/D4) – getestet 30.11., funktioniert
- [x] Einstellungs-Panel, Reiter „Sync“: Der vorhandene next.spocks.club-Token wird als „eingetragen“ erkannt – getestet 30.11.
- [ ] NGO-Startprofil: Ohne Einstellungsdatei legt die Mod beim ersten Start die NGO-Vorlage an – nicht im Spiel getestet, durch die automatischen Tests abgedeckt; beim ersten neuen Spieler beobachten

### Noch umzusetzen
- [x] **Flottenleiste Stufe 2:** gebaut 30.11., wartet auf Test – Klick auf eine Zeile wählt das Schiff aus wie die Zahlentaste, zweiter Klick springt hin, die Zeile unter der Maus leuchtet auf
- [x] **Fehlermeldungen im Log:** behoben 30.11., wartet auf Test – GetComponent-Fehler (Spielertitel im Chat auf einer schon gelöschten Chat-Zeile) und fehlende Armada-Stufe (Feld vom Spiel entfernt, jetzt aus dem Ziel-Profil)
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

## Release 2 – Backlog

- [ ] **Restzeit der Aufträge unter der Flottenleiste:** Bau, Forschung und Schiffsbau mit verbleibender Zeit
- [ ] **Eigene Einstellungsdatei aufräumen** (nur lokal beim Admiral, nicht im Repo): veraltete Einträge entfernen, `spocksclub-next` auf den Standardnamen umstellen

- [ ] **Mining-Abkommen-Hinweis an der Mine** – *erst klären, wie das geht*
  Beim Anklicken einer Mine zusätzlich „Geschützt laut MA“ oder „Nicht geschützt“, dazu wer dort abbaut und wann sein Frachtraum voll ist.
  Zu klären: Welche Daten liefert die Minen-Ansicht (`MiningObjectViewerWidget`)? System, Rohstoff, Grad, abbauender Spieler und Allianz, Füllstand? Wie lassen sich die MA-Regeln (S139-DS-Systeme, G3–G7, Token-Raum, OC/0-Knoten) als Daten fassen?
- [ ] **Freund-/Feind-Liste** – *erst klären, wie das geht*
  Markierte Spieler und Allianzen bekommen in der Schiffsansicht und im Chat eine Farbe. Die Liste steht in den NGO-Einstellungen, auf Wunsch auch in der Vorlage.
  Zu klären: Sind Spieler- und Allianzname in der Schiffsansicht erreichbar? Wie pflegt man die Liste bequem (Panel)?
- [ ] **Buff läuft ab:** Windows-Meldung kurz bevor ein aktiver Buff endet (Abbau, Kampf, Armada)
- [ ] **Tagesziele-Erinnerung:** Meldung zum Beispiel 1 Stunde vor dem Tagesreset, wenn noch Tagesziele zum Abholen offen sind
- [ ] **Kampf-Statistik:** Reiter „Heute / Diese Woche“ in der Kampf-Kurzfassung mit Siegen, Niederlagen, Schaden und Beute
- [ ] **Feierabend-Bilanz:** beim Beenden oder per Taste eine Übersicht der Sitzung (abgebaute Rohstoffe, Kämpfe, Ankünfte)

---

## Geparkt – vielleicht später
- Countdown in der Ankündigung: `!NGO Armada 20:00` zeigt „Armada in 1:25 h“ und erinnert per Windows-Meldung
- Allianz-Termine: die Verteidigungsliste auch für Armadas, Events und Treffen
- Windows-Meldung bei Chat-Erwähnung (eigener Name oder Hervorhebungs-Wörter)
- Automatische Sicherung der Einstellungsdatei vor jedem Schreiben (die letzten 5)

## Verworfen
- Chat-Zeitstempel in Ortszeit – unnötig
- Chat-Nachricht kopieren – braucht es nicht
- Hintergrund-FPS-Begrenzung – gebaut und wieder entfernt: unzuverlässig, das Spiel begrenzt sich selbst auf 30 fps
- Maustasten 4/5 unter Windows – das Spiel belegt sie schon
- Schwung beim Verschieben der Systemansicht – unnötig
