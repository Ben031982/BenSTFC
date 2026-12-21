# Features

<p align="center">
  <img src="https://repository-images.githubusercontent.com/693298224/6a87716f-3dbb-48a5-80e0-709e0a1ad133" alt="STFC Community Mod">
</p>

The mod adds controls and display options to the desktop game.
Change them in `community_patch_settings.toml`; the
[English example](configuration/example_community_patch_settings_en.toml) lists the settings and defaults.
See [installation](INSTALL.md#change-settings) for file locations and [keyboard shortcuts](KEYMAPPING.md) for controls.

Features depend on the game client. A client update can break a hook until the mod is updated.

## Display and camera

| Area | Controls |
| --- | --- |
| UI scale | Adjust the main interface, object viewers, and system-view ship models separately. |
| System zoom | Set the maximum range, entry zoom, keyboard speed, and five presets. Save a preset or the current zoom as the default. |
| Galaxy zoom | Zoom further out in the galaxy view with `ngo.galaxy_zoom`, and faster with `ngo.galaxy_zoom_speed`, both multiples of the game's own; `1.0` keeps it. Installed with `zoomhooks`. |
| Camera movement | Pan with configurable keys and set momentum falloff. Keyboard panning can be disabled. The camera can also stop following a selected target, so you can pan away from it. |
| Station interior | Zoom further out inside the station. `graphics.interior_zoom_scale` multiplies the native distance; `1.0` keeps it. |
| Haven | Extend camera range while keeping road surfaces above the ground. `graphics.haven_zoom = 0.0` uses the native range. |
| Fleet labels | Choose native, expanded, compact, or zoom-threshold detail separately for player and non-player fleets. |
| Window and cursor | Resize the game window freely on Windows and control whether the game replaces the system cursor. |
| Mod version | In **Settings → General**, copy the version with **Copy**. The mod logo beside it opens a popup about the mod, with links to Discord and GitHub, the Discord helpers and the contributors. |
| Transition time | Cut the blur fade when you change between system, galaxy and station to `transition_time` seconds, from 0.02 to 1.0; 0 keeps the game's fade. Installed with `transitionscreenhooks`. |
| Borderless full screen | Press F11 on Windows to switch between the window and borderless full screen on its monitor; F11 again gives the window back as it was. With `[ngo] remember_window`, the game starts borderless again. `borderless_fullscreen` in `[graphics]`, on by default; the key is `toggle_borderless`. |
| Window memory | Reopen the game window on Windows where you left it, with the same size and maximized state. `remember_window` in `[ngo]`; on by default, windowed mode only. |
| Save changes to TOML | In **Settings → Mod Settings**, turn this on to save future edits to the active profile. The switch is off by default and saves its own position. Earlier temporary changes last for the session. Editing the timer key in TOML takes precedence on reload. |
| Mirror space timer | Show the earliest remaining ship countdown in the viewed Mirror system, below Help All, Engage and Claim. Switch **Mirror Space timer** on in **Settings → Mod Settings**, or set `mirror_space_timer = true` in `[graphics]`. The timer is off by default. In-game changes last for the session unless **Save changes to TOML** is on. |
| Anomaly timer | Show the remaining time in a Galactic Anomaly system. Disabled by default. |
| Fleet bar | List the ships 1 to 8 with status, remaining repair, warp, mining or auto hunt time, and cargo while mining ("<1%" below a whole percent) with a marker against the protected cargo (green, amber from 90 %, red from 100 % of it by default; both limits and the marker itself are settings), at the side of the system and galaxy views; idle ships stand out. A click on a line selects the ship like its number key, a second click flies the camera to it, and the line under the mouse lights up. On the left it starts below the game's job column when that reaches down to it, at any resolution and scale, or goes right of it when there is no room below. `fleet_bar`, `fleet_bar_side`, `fleet_bar_compact` and `fleet_bar_scale` in `[ngo]`; on by default. ALT-T hides and shows it. German text. |
| Defense timer | Show the next territory defense from `loader_defenses` with its countdown, below the HUD timers. `defense_timer` in `[ngo]`; on by default, empty until defenses are set; `defense_timer_scale` sets its size. German text. |

`fr_scale` scales system-view backdrop renderables.
The code reads `system_pan_momentum`, but does not currently apply it.

## Keyboard controls

- Choose mod hotkeys or the game's native hotkeys. Remap actions, including alternatives for the same action.
- Open screens, select chat tabs, and focus a search field by shortcut.
- Select ships 1 through 8. Configure the double-tap interval that locates a selected ship.
- Use context-sensitive attack, warp, recall, repair, cancel, and cargo actions. The primary action also joins a wave
  defense from its course or viewer card.
- With `[control] repair_speedups`, off by default in the NGO mod, the repair action also takes a repair's free speedup
  and spends speedups down to the free time.
- Clear text focus with Escape and control whether Escape opens the exit prompt, including an optional double press.

Extended shortcuts add controls such as cargo toggles and zoom-preset saving.
Experimental shortcuts require both extended and experimental controls to be enabled.
The [shortcut reference](KEYMAPPING.md) lists the defaults.

## Combat, cargo, and fleets

| Area | Behavior |
| --- | --- |
| Kir'Shara queue | Start with queuing enabled, add targets, clear the queue, or toggle it. Requires ownership of the artifact. |
| Kir'Shara fixes | Keep a queue moving when its target vanishes mid-course or the watchdog prunes it, and keep it from being cleared when moving another ship briefly misreports the fleet's position. `control.kirshara_fixes = false` turns all three off. |
| Instant warp | Show the confirmation, use regular warp, or jump automatically. Ship-name filters can override the choice. |
| Target previews | Show cargo by target type, toggle cargo view, and close viewers with Escape. Locate and recall can remain enabled while previews are open. |
| Cargo numbers | Choose decimal places for abbreviated totals. Supported Windows clients can skip the count-up animation. |
| Mining protection | Highlight your deployed ships when their cargo exceeds protected capacity. The mining HUD shows an estimate, `SAFE` when the remaining node fits, or `OPC` after exceeding protection. Configure highlighting and estimates separately under `[ui]`. |
| Ship assignment | Select adjacent ships with arrow keys, double-click to assign, and pin named ships while preserving sort order. Shift+click a ship tile to pin or unpin it; only the `pinned_ships` line of the settings file changes. |
| Officer sorting | Restore **Below Deck Ability** in roster and assignment screens. |
| Ship power | Show out-of-dock power while a ship is docked. |
| Forbidden Tech | The selected item shows the ship it is equipped on, including ships without a dock. |
| Confirmations | Skip the confirmation for Forbidden Tech upgrades, the Alliance contribution max-level warning, and the U.S.S. Excelsior's Decloaking Deflector. Each is off by default. |

## Rewards and interface

- Skip chest reveals, open bulk gift claims, and leave the section after the supported gift-collection flow.
- Extend Alliance donations and supported tagged chest-purchase sliders.
- Limit Daily Goals **Claim All** to selected Federation, Klingon, or Romulan goals. Its toggle can start enabled each session.
  `ui.daily_bulk_claim_factions` lists the factions; blank means all three, and `none` by itself excludes all of them. Other dailies stay eligible.
- Show the alliance leadership's announcements: "!NGO <text>" in alliance chat from the admiral or a commodore becomes a banner below the chat preview and stands out in chat, until "!NGO-ENDE" or `[ngo] announcement_max_days`. `[ngo] announcements`, on by default; ALT-T hides the banner until the next one. The announcement is also the first loading screen's tip and joins the loading tips. Installed with `chatpatches`.
- Sum up an opened battle report in a panel next to it: result, rounds, hits, crits, damage dealt and taken (with the hull repaired during the battle), hull afterwards, own ships lost, bridge crew and loot; an armada for all players together, with every player's ship the battle log reports destroyed. On Windows, a button copies it to the clipboard as an image, to paste into Discord. `[ngo] battle_summary`, on by default, drawn at `fleet_bar_scale`. Always installed.
- Statistics of the session, today and this week: `[ngo] session_stats`, on by default. Battles from the battle report
  headers the game keeps (the newest 300), counted once each by id, split by enemy group from the enemy hull's internal
  name (mirror universe, polaron prototypes, faction hostiles, augments, Borg, Swarm, other hostiles), players, raids,
  and armadas and the own station, with own ships destroyed; loot gained and spent and the three factions' reputation
  from the full resource lists the server sends anyway (the first list is the start), Sigma resources apart; what came
  in is put to its source, as the server does not say: with opened chests to "Kisten"; when Warchest keys go out (the
  war room's chest), or, without a fleet's cargo, when daily points come in (a daily goal; the game keeps a claimed goal
  in its list until the screen closes) or within 10 s of an event's reward counter going up (the daily goals' chest row
  too), to "Events"; when raw resources go out and refined ones of them come in, or a raw material goes out, or up to 15
  s after the game's bulk claim in a refinery tab or the faction shop (also by the mod's buttons) without a fleet's
  cargo, to "Raffinerie"; only parsteel, tritanium and dilithium (Sigma ones too) with nothing spent to "Raids" when an
  own raid started up to 30 min before with a fleet's cargo in the answer, up to 90 s before without (the server often
  leaves the raider out of the answer, and another fleet's battle would win; parsteel mined while raiding counts as raid
  loot too); other cargo of an own fleet (the fleets whose ships changed) to the kind of that fleet's last battle
  ("PvP", "PvE"); else to the battle that started last up to 90 s before; the rest to "Sonstiges". Other loot never goes
  to a raid, as a raid on a station brings nothing else. Clear cases go at once, the others after 45 s ("N Lieferungen
  werden zugeordnet"). Switches on the loot card show one source, the day book keeps the sources too (older days only
  under "Alle"), and the log tells where each list went and why; chests opened; the running leaderboards in which the
  player or the alliance has a place, with place and points and the change since first seen (milestone events are left
  out), with the event's picture once the game's event screen showed it (a 256×256 copy, kept as PNG in
  `community_patch_event_pictures` while the event runs, so it is there after a restart). A day book keeps per game day
  (from `[ngo] battle_stats_reset_hour` local time, 5 by default; a week from Monday) the battles, losses, resources,
  chests, time played, sessions and battles and reputation per hour in `community_patch_session_history.toml`, 14 days;
  battles fought between sessions are counted from the game's list on the next start, and the days of the earlier battle
  statistics (`community_patch_battle_stats.toml`) are taken over once, by kind only. Nothing is asked from the server.
  A "Statistik" button in the own profile's title bar opens a large panel with the tabs "Sitzung", "Heute" and "Woche"
  (the leaderboards scroll with the mouse wheel); on Windows "Für Discord kopieren" puts the open tab on the clipboard
  as an image. Generic symbols stand in for the groups and factions, and resource and event names come from internal
  names. Test build.
- Refine every refinery tab with one click: `[ngo] refinery_all`, on by default, puts a button "Alle Reiter
  raffinieren" next to the refinery's bulk refine button, with how many tabs and bundles are ready. It sends, tab by
  tab, the purchase the tab's own button would send for the selected bundles that are ready, and waits for the
  game's answer before the next: its display of what was refined, which the run leaves up for 2 s and then closes
  with the display's own "FERTIG" button, as a click would. Where that does not close it, the run waits for the
  player to close it and logs why. A second click or leaving the refinery stops it. A tab that still reports as many
  ready bundles after the display showed, that shows no display and keeps its count for 8 s, or after whose purchase
  the game closes the refinery without a display (its error message, tab 18 on 03.12.), is left out for the rest of
  the session and not counted as refined; each game start tries it once more. Where the refinery shows again within
  10 s, the run goes on with the next tab. The territory capture tab comes last, as the game at times closes the
  refinery after its purchase. The faction run does the same per faction. The button sits left of
  whichever of the game's header controls show, measured on screen, with a shorter text or none where the room is
  short. The faction shop, which shows one faction at a time, gets a
  button "Alle Fraktionen einfordern" right of its claim button: it opens each faction tab in turn through the
  game's own tab bar and claims there the selected bundles that are ready, the same way, then opens the faction it
  started from again. The game's display of what was claimed is closed the same way. Outside a run the display is
  left alone. German text.
- Sort the officer presets into own tabs: `[ngo] officer_tabs`, on by default, puts a column left of the officer
  presets list with "Alle" and the own tabs (at most 15), each with its count, then "+ Reiter" and "Reiter
  bearbeiten". A new file starts with PvE, PvP, Armada and Spezialcrews. Each preset gets a small tag on its row's top
  edge, above the name, naming its tab or "ohne"; a click opens a list to put it into a tab or take it out ("Aus
  Reiter nehmen"). Two arrows left of the tag move a preset up or down: it changes places with its neighbour in the
  chosen tab, the presets other tabs show in between keep theirs, and the list stays where it is scrolled. The own
  order applies in every tab. The column follows the list when the window or the UI scale changes and is narrower where there
  is little room. "Reiter bearbeiten" opens a window to rename tabs (click the name), move them up or down, delete
  them (after a confirmation; its presets stay under "Alle") and add one. The game's
  list stays as it is: the scroller shows a copy with the chosen tab's rows, also after the game builds the list
  again. Kept per preset slot in `community_patch_officer_presets.toml`, on this PC only; nothing goes to the
  server. Test build; the presets' own order is a later stage. German text. Always installed.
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
- Change the NGO settings in game: ALT-E (`[shortcuts] toggle_settings`) opens a panel in the galaxy, system and station views. Its first tab switches and steps the `[ngo]` settings for what the mod shows (including `battle_stats` and `officer_tabs`), and on Windows opens the settings file in Notepad for the texts; its second, "Benachrichtigungen", switches the Windows notifications and the reminders with their lead times; its third edits the weekly territory defenses and, for the admiral and a commodore, posts "!NGO <text>" or "!NGO-ENDE" to alliance chat, once per click: the text goes into the alliance chat input and is sent from there once the chat view holds exactly that text, else the player sends it with Enter. Its fourth tab takes the next.spocks.club sync token in a password field and writes it into the player's existing next.spocks.club target, or `[sync.targets.nextspocksclub]`; the token is never shown again or logged. Each change rewrites only its own line, keeping comments and the other sections, and applies at once. German text. Always installed.
- Start a new NGO player from the alliance's settings: when there is no settings file yet, the mod writes `docs/configuration/example_community_patch_settings_de-x-ngo.toml`, built in, before it first reads the settings. That is the German example with an `[ngo]` block on top: the current territory defenses, the mining-agreement tips and the recommended defaults, which each player then changes in game (ALT-E). An existing file is never touched.
- Hear of a newer NGO release: with `[ngo] update_check`, on by default, the mod asks GitHub at game start and every 6 hours for the fork's latest release and whether it has commits the running build lacks. A newer one shows in the settings panel (ALT-E), with a button that opens its download page, and on the first loading screen and among the tips. Nothing of the player's is sent and nothing is downloaded; local builds never check. German text.
- Highlight chat messages that contain one of the words in `[ngo] chat_highlight_words`, in `chat_highlight_color`, in full-screen chat, side chat and the chat preview. Installed with `chatpatches`.
- Hide Galaxy or Veil Chat, and player titles under chat names. Set supported HUD buttons to automatic, always shown, or always hidden.
- Open alliance side chat once per login, once the station and chat have finished loading, and set side chat's
  starting width. Both are off by default.
- Hide **Exchange All** in the artifact-shards popup while retaining single exchanges.
- List avatars, frames, and player titles marked new first on the avatar selection screen. This is off by default.
- Restore the native **Research** actions on Alliance Games Store items, and refresh the store's currencies and
  visible offers after it reloads them.

The supported HUD buttons are Field Training, Missions, Outposts, and Q Trials.
Other options show the newest Haven help-history entries first, limit ads to the first popup each session, and confirm Discovery prompts.

## Banners and audio

- Hide selected banner types or use the experimental global banner switch.
- Send desktop notifications for selected banners on Windows.
- Send Windows reminders before territory defenses, at the minutes listed in `[ngo] defense_reminders`.
- With `[ngo] defenses_from_game`, on by default, the defense timer, reminders and loading tip also take the alliance's zone territories and their takeover times from the game, with the territory's name as the game's zones screens show it; an own defense on the same weekday and time names a territory the game has no name for and is not listed twice.
- Send a Windows notification before the station's peace shield ends, at the minutes listed in `[ngo] shield_reminders` (30 and 5 by default).
- Send a Windows notification before the daily reset while a reached daily goals chest is not claimed
  (`[ngo] chest_reminder`, 60 minutes before by default; 30, 60, 120 or 180, 0 for none), at most once a day. The
  reset time comes from the game. Once the daily goals screen has shown the chests' points, the notification says
  how many are waiting.
- Send a Windows notification before a buff the game shows by name ends (`[ngo] buff_reminder`, 10 minutes before by
  default; 5, 10, 15 or 30, 0 for none), with its value filled in as the game shows it ("+75 %"). The daily
  "7-Tage-Serie" streak and the buffs without a name of their own get none. Both follow `notify_only_in_background`.
- Send Windows notifications when a ship of the fleet bar finishes a repair, arrives, fills its cargo hold, nears or goes beyond its protected cargo while mining, stops mining or is destroyed, and when a station building, a research or a ship construction finishes, as chosen in `[ngo] fleet_notifications`. The finished jobs use the game's own job banners to tell when; their text is general, without the job's name.
- With `[ngo] notify_only_in_background`, on by default, banner and fleet notifications only arrive while the game window is not in front.
- Play optional victory, defeat, and Armada sounds on Windows and macOS.
- Play an optional sound for new private messages from unmuted senders. Set `[audio].alert_private_message` to a cue such as `ping`.
- Suppress named audio events, or use `All` to block named events that start or resume audio.
- Log audio event names to help build a suppression list.

If a notification's text binding is unavailable, unresolved placeholders remain visible and the mod logs a warning.
The log retains five previous sessions as `.log.1` through `.log.5`.

## Loading screens

Replace the login background with the embedded artwork or a custom image.
Adjust logo scale and show rotating mod tips. Add your own tips, or let them replace the built-in ones, and
choose how often the game keeps its own tip. Territory defenses from `loader_defenses` appear with a countdown;
the next one replaces the welcome line on the first loading screen.
Transitions can reuse the artwork or use a black background with logos.

## Data sync

Sync selected data to STFC Data, Spock's Club, Next Spock's Club, or custom endpoints.
Each target has its own options and access token.

| Category | Data |
| --- | --- |
| Progress | Research, buffs, traits, jobs, and missions |
| Assets | Buildings, inventory, resources, officers, ships, Forbidden Tech, and slots |
| Haven | Owned building pieces and map buildings, with status and position. Maps identified as another player's are ignored. |
| Battles | Up to 300 recent battle journals per session |
| Fleets | Live fleet state: each state change with cargo, mining and timers, and the server's view of deployed fleets. Every change is sent, not just the latest; up to 300 per session. Off unless a target sets `fleets`. |
| Store | Faction store offers: favor level prices, requirements and remaining purchases. Off unless a target sets `store_offers`. |
| Store bundles | Sync store bundles for the refining and alliance tournament store categories: costs, requirements, contents, remaining purchases and validity times. Off unless a target sets `store_bundles`. |
| Store orders | Sync the results of refining store purchases (`refining_materials` and `refining_ship_parts`), one record per order, including each order of a bulk purchase: the bundle, what was paid and what each chest granted. Up to 300 recent orders per session; orders not yet delivered when a new session starts are dropped. A request that got no answer is retried, so a record can arrive more than once. It carries no order id: a repeat is identical, and `bid` and `at` together recognise it. An order is only recorded when the store's bundles were received in the same session. Off unless a target sets `store_orders`. |
| Alliance | Sync the player's own alliance league and level (two numbers; no alliance id, name or members). Off unless a target sets `alliance`. |
| Territories | Territories your own alliance holds or is taking over: the systems they cover, tier, weekly takeover windows and the last takeover window the game reported. Nothing about other alliances, and no scores. A territory your alliance no longer holds is reported as lost, and so is every territory when you leave or change alliance (a profile that lists no alliance at login removes nothing). Read from the responses of the Territory Capture screens, so it fills in as the game sends them. Off unless a target sets `territories`. |
| Events | The live events the game lists (schedule, category, Events-screen folder, unlock cost, milestone or rank rewards) and your own progress in each: score, registration, claimable and claimed milestones, and your own rank in ranked events. For alliance and server events the score is the group's total. No other players' ranks. Progress is sent at most once a minute. Also each event's texts (name, label, description, scoring tables and folder name) and the contents of the reward chests the events name. The texts are what the game itself has loaded, in the client's language. Off unless a target sets `events`. |
| Profile | Your own level, XP, Power and Haven unlock. Other players' records are never sent. Off unless a target sets `profile`. |
| Mission requirements | Acceptance requirements of the mission specs the client receives (login, active missions, and systems you enter). Off unless a target sets `mission_requirements`. |

Failed uploads retry with the latest observed values.
Target changes apply on reload and trigger a fresh snapshot.
Battle journals replay after a restart or login only to targets that have not acknowledged them; each target's last 600 acknowledged journals are kept in `community_patch_battlelogs.json`, and deleting it replays everything at the next login. A target whose token changes but whose URL stays the same keeps its record.
Proxy, certificate verification, name-cache, and diagnostic options are in the settings example.

## Compatibility switches

During an in-process game restart, including one initiated by the server, the mod pauses its frame work and
shortcuts while the game continues updating. Pending UI actions and session-owned UI references are cleared.
Mod frame work resumes after the game has left login and section changes have settled for three seconds.
The log records these steps under `[Reload]`, warns once if readiness takes over a minute, and records the first
system or galaxy view reached afterward. These guards reduce interference during reload; they do not repair a
failed game connection or asset download.

`[patches]` keys disable hook groups in every build. Changes require a restart.
Use them to isolate a broken hook or a conflict with another mod.
Normal feature settings remain separate and can change during play.
