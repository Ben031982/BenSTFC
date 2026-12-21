# NGO War Edition (Giftschrank)

Stand 21.12.2026: Die War Edition („Kenne deinen Feind“) ist fertig gebaut und im Spiel getestet, kommt aber **in kein
Release**. Ihr Code bleibt im Repository und wird bei jedem Build mitgeprüft, damit sie sich jederzeit wieder
einschalten lässt.

## Was dazugehört

- Reiter „Kriegsmodus“ im NGO-Fenster (ALT-E): Schalter, Gegner-Allianzen (auch aus der Diplomatie), gesuchte
  Spieler, „Basenliste für Discord kopieren“
- Reiter „Raidliste“: alle Scans, ohne Schild nach Beute, mit Schild nach Schildende
- Schildzeit auf der Stationskarte (auch ohne Scan) und daneben „Aktueller Stand“ bei Gegnern
- Reiter „Krieg“ in der Statistik (Kriegsbilanz)
- „Feind im System“: Streifen neben dem Chat mit den Gegner-Schiffen im System und den gesuchten Spielern
- Basenkarte: Banner über Systemen mit Gegner-Stationen auf der Galaxiekarte
- Gegner-Verteidigung: rotes Panel unter der eigenen Gebietsverteidigung
- Kriegs-Ladebild bei eingeschaltetem Kriegsmodus

Code: `src/mod/features/war_*` (nur mit dem Schalter übersetzt) und die Stellen unter `#ifdef NGO_WAR` in
`settings_panel.cc`, `session_stats.cc`, `anomaly_timer.cc`, `loading_screens.cc`, `features.h` und `mod.cc`; Bilder
`assets/loadingscreen_war.png`, `assets/war_banner_*.png`. Die Logik-Tests (`tests/mod_logic.cc`) laufen immer mit.

## Bauen

- Normal (Releases, GitHub-Downloads, `bauen.ps1`): **ohne** War Edition.
- Lokal mit War Edition: `bauen.ps1 -Krieg`
- Direkt mit Zig: `zig build ... -Dwar=true`
- GitHub baut auf `spielwiese` zusätzlich eine Variante mit `-Dwar=true`, nur zur Prüfung; sie wird nicht
  hochgeladen. Geht dabei etwas kaputt, schlägt der Build fehl.

Ein eigenes War-Release (z. B. auf Basis von 3.0) braucht noch einen eigenen Weg im Release-Workflow; der wird
eingerichtet, wenn es so weit ist.

## Einstellungen

Diese Einträge stehen nicht mehr in der NGO-Vorlage. Ohne War Edition liest der Mod sie zwar, sie wirken aber nicht.
Mit War Edition schreibt das NGO-Fenster sie selbst; die Vorgaben gelten, solange sie fehlen.

```toml
# --- Kriegsmodus (NGO War Edition) ---

# Kriegsmodus an oder aus; im Panel (ALT-E) im Reiter "Kriegsmodus". Aus verhält sich der Mod wie gewohnt, die
# Listen bleiben gespeichert.
war_mode = false

# Gegner-Allianzen nach Tag, mit Komma getrennt, z. B. "SONS, TNIT, MAD". Im Panel hinzufügen, entfernen oder die
# Feinde aus der Diplomatie des Spiels übernehmen.
war_alliances = ""

# Gesuchte Spieler nach Name, mit Komma getrennt, z. B. "Lumi".
war_watch_players = ""

# Raidliste (Reiter "Raidliste", nur bei Kriegsmodus an): nur Stationen der Gegner-Allianzen zeigen. Die Scans selbst
# liegen in community_patch_raid_list.toml, nur auf diesem PC.
war_raid_enemies_only = true

# "Aktueller Stand" neben der Karte einer Gegner-Station (nur bei Kriegsmodus an): aufgeklappt oder als kleiner
# Reiter. Der Knopf am Fenster stellt das selbst um.
war_status_shown = true
```

## Funktionen im Detail

Aus `docs/FEATURES.md` hierher verschoben (englisch, Stand des Giftschranks).

- Prepare for war: `[ngo] war_mode`, off by default, is switched on the settings panel's "Kriegsmodus" tab (ALT-E),
  which is red and dimmed while war mode is off. The tab keeps the enemy alliances by tag (`war_alliances`) and the
  players looked for by name (`war_watch_players`), both comma-separated, at most 12 each. "Aus Diplomatie
  übernehmen" adds the alliances the game's diplomacy marks as enemies; each alliance row shows its name and
  diplomacy status once the game has loaded them. Read from server answers the game receives anyway, with no extra
  requests. With war mode on, every tab shows "KRIEGSMODUS AKTIV" next to the title, and from the next start the
  loading screens show the War Edition's image instead of the NGO one (a `loader_image` of the player's own still
  comes first). Off, the mod behaves as before and the lists stay. German text. Always installed.
- Keep a raid list while war mode is on: every station scan is kept per player for 24 hours in
  `community_patch_raid_list.toml`, on this PC only, with the player, alliance, the system named in the HUD (its
  name only, without the number before it), the
  peace shield and the loot the scan shows (parsteel, tritanium, dilithium). The "Raidliste" tab, shown only in war
  mode, lists at most 8 stations without a shield by parsteel and 5 with one by the shield's end, and counts the
  rest; a newer scan replaces the old one, scans older than an hour are greyed. `[ngo] war_raid_enemies_only`, on by
  default, shows only the enemy alliances' stations and those whose profile has not come yet. A row's x removes it; "Liste leeren" clears the list after a
  second click. On a player station's card, war mode replaces the game's "GESCHÜTZT" with the shield's end and time
  left ("erst scannen" when unknown) and puts "SCHILD AUS" above the buttons of a station without a shield, with
  since when when that is known (with the date when not today).
  The time comes from the card's own data (the shield's time left) or from the scan. Beside the card of an enemy
  alliance's station, a small window "Aktueller Stand" says what war mode knows of that player: the fights with them
  either way (won, lost, the last), the loot taken from them (the two largest of parsteel, tritanium and dilithium)
  and their station (system and when scanned); nothing when it knows neither fights nor a scan. Its "–" folds it into
  a tab beside the card, and the tab opens it again; `[ngo] war_status_shown` keeps that. German text. Always
  installed.
- Keep a war balance while war mode is on: every fight against an enemy alliance since the war began (the start of
  the game day, at `battle_stats_reset_hour`, on which war mode was first switched on) is kept in
  `community_patch_war_balance.toml`, on this PC only: station attacks both ways, fights between ships and raids on
  cargo (a fight between ships in which cargo changed hands), won or lost, from the game's battle headers; what
  changed hands from the battle reports the game loads, or, for our station attacks without one, the raided
  resources that came into the station at the next docking, shared evenly between those attacks and marked
  "(Fracht)"; a report that comes later replaces that share. The statistics' "Krieg" tab,
  shown only in war mode, has tiles for fights, parsteel taken and lost and its balance, station attacks by and on
  us and fights between ships; a row per enemy alliance; loot and losses per resource; the newest 7 fights; and how
  many battle reports were read. "Neuer Krieg" starts it again from today's game day after a second click; "Für
  Discord kopieren" copies it as the other tabs. No extra requests. German text. Installed with the session
  statistics.
- Mark the enemy's systems on the galaxy map while war mode is on: every player station seen while war mode is on
  (scanned, or in the player list the game receives on entering a system) is kept by its system for 7 days in
  `community_patch_war_systems.toml`, on this PC only (a newer sighting elsewhere moves it). A system with stations of
  the enemy alliances gets a banner over its star: a red target reticle with crossed swords and, under it, the
  strongest enemy alliance's stations ("82 MAD"); after 24 hours it is faded and says how old. The banner stays at
  every zoom and moves with the map; a star off the screen gets a small banner with an arrow at the screen's edge.
  Where each star lies is learnt once its name was seen on the map, and kept in the same file. The war mode tab's
  button "Basenliste für Discord kopieren" puts these systems on the clipboard as an image to paste into Discord: a
  row per system, the most enemy stations first (at most 25), with the alliances; old rows faded with their age
  (Windows only). No extra requests. German text. Always installed.
- See the enemy's next territory defense while war mode is on: a red panel under the own defense panel (top right,
  under the Help All / Engage / Claim drawer) names the territory of an enemy alliance whose takeover window comes
  next, with its tier, day, time and countdown ("Gegner [MAD]: Abilakk (Stufe 2)", "Di 12:00 Uhr, in 1 T 3 Std");
  while the window runs it is brighter and says how long it still runs. From the territory plans and owners the game
  receives at start. Alliance tags written with Cyrillic letters that look Latin ("GОLD") count as the Latin tag.
  No extra requests. German text. Installed with `galacticanomalytimerhooks`.
- See enemy ships in a system while war mode is on: in the system view, a strip at the top of the screen, right of the
  chat preview, says how many ships of the enemy alliances are there ("FEIND IM SYSTEM · 2 MAD-Schiffe"), mining
  ships left out. The count is live, from the ships the system view shows (arriving ships count at once, docked or
  departed ones go); once the enemy ships left, the strip stays a minute with when they were seen last. A player on
  the war mode tab's list of players looked for whose ship or station is in the system is named in the strip too
  ("Gesucht: Lumi (Schiff)"), or alone ("GESUCHT · Lumi (Station)"); the tab says under each name where the war mode
  saw them last. Without either there is no strip. No extra requests. German text. Always installed.
