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
| Haven winter theme | Cover the Haven in snow, with frozen water, Christmas trees, falling snowflakes and a snowstorm over locked ground. Set `graphics.use_haven_winter_theme = true`; only you see it. The mod paints the snow on buildings and roads itself while the Haven loads, which can keep the loading screen a few seconds longer. |
| Fleet labels | Choose native, expanded, compact, or zoom-threshold detail separately for player and non-player fleets. Show the shortcut for selecting each of your ships in place of its dock letter in System View. |
| Orbit menus | Replace the buttons in a bottom corner with one that opens a ring. The mod logo on the left opens shortcuts, including Alliance, Inbox and instant warp auto-confirm. The button on the right opens the System, Galaxy, Exterior, Interior and Haven views. Click anywhere else to close it. On by default; turn off **Left orbit menu** or **Right orbit menu** in **Settings → Mod Settings** to get the game's buttons back. |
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
| Swap Ship | See each ship's equipped Forbidden Tech on the left and Chaos Tech on the right. Turn on **Technology indicator backgrounds** for more contrast. |
| Forbidden Tech | The selected item shows the ship it is equipped on, including ships without a dock. |
| Confirmations | Skip the confirmation for Forbidden Tech upgrades, the Alliance contribution max-level warning, and the U.S.S. Excelsior's Decloaking Deflector. Each is off by default. |

## Rewards and interface

- Skip chest reveals, open bulk gift claims, and leave the section after the supported gift-collection flow.
- Extend Alliance donations and supported tagged chest-purchase sliders.
- Limit Daily Goals **Claim All** to selected Federation, Klingon, or Romulan goals. Its toggle can start enabled each session.
  `ui.daily_bulk_claim_factions` lists the factions; blank means all three, and `none` by itself excludes all of them. Other dailies stay eligible.
- Show the alliance leadership's announcements: "!NGO <text>" in alliance chat from the admiral or a commodore becomes a banner below the chat preview and stands out in chat, until "!NGO-ENDE" or `[ngo] announcement_max_days`. `[ngo] announcements`, on by default; ALT-T hides the banner until the next one. The announcement is also the first loading screen's tip and joins the loading tips. Installed with `chatpatches`.
- Sum up an opened battle report in a panel between the ships: what decided the battle in one line (at the round limit,
  how much damage was missing), hull and shield left on both sides (the hull against
  the undamaged one, with what this battle took in red), the damage by type with the share the defenses took
  off and what arrived, the bridge, officers below deck and tech with what they did and how often, own ships lost, the
  hull repaired, and loot; an armada for all players together, with every player's ship the battle log reports
  destroyed. Damage of a type the mod does not know is listed as "Sonstiger". On Windows, a button copies it to the
  clipboard as an image, to paste into Discord. The battle's time is shown in the computer's time zone.
  `[ngo] battle_summary`, on by default, drawn at `fleet_bar_scale`. Always installed. Every
  report opens without the officers, the tech and the loot; the button "Details" shows and hides them, in the panel and
  the copied image alike.
- Open the battle advisor ("Kampfberater") from that summary after a battle of one ship against one hostile: what
  decided the battle, which damage reaches the enemy's hull, what would have changed the outcome, such as the infusion
  needed, and the enemy's hull after each round. A second tab says what each officer did in the battle and which of the
  player's officers would have won it: the ranks needed for enough infusion with their costs and what is missing, own
  officers to swap in, and those whose infusion does not work on this enemy. For the ship it says how much more damage
  it makes and how much more it withstands with all parts on the next tiers (weapons with their piercing, hull, shield,
  armor, deflection and dodge), whether that is enough with today's crew, and which ranks make it sure. More protection
  counts only where the ship was destroyed, not where the round limit decided. As damage varies between battles, a
  change with little to spare counts as close only. Of the player's other officers it names the five that would do most
  in this battle, one for each kind of effect, with how much more damage or protection that is and, on the bridge, whom
  they replace and what is lost with them. Below the ship, after wins as well, come the three research projects that
  would do most against this enemy, out of all the player can start now: where the game lists each, what its next stage
  gives, how far it goes before another research or a higher building is needed and what that gives, how far the
  materials last and what is missing. New research joins by itself; research whose worth here has no number is counted
  below. Two more tables follow: for each slot of the ship the best other Forbidden or Chaos Tech the player owns, and
  the fleet commanders by name, those not deployed included: whom to deploy instead of whom, which ability to set off,
  choose or raise. What is replaced is taken off, and what lasts only a few rounds counts for those. The tab opens
  with the crew alone; a button below it, "Erweiterte Analyse", opens and closes all the rest. A third tab, "Holodeck", plays a lost battle through with other officers on the bridge, chosen from suggestions
  or by name, higher ranks, and the whole ship on a higher tier: it shows the damage this makes and how much the ship
  withstands, each against the battle and what was needed, the verdict, what it costs and what is given up. It fights
  the enemy's hits again one by one, after a win as after the ship was destroyed, so that it knows how long the shield
  lasts without an officer who restores it. What lasts only the first rounds counts for those, what needs a shield that
  is gone counts only where it went, and with a state such as morale that nobody brings about any more goes what others
  below deck, research and tech drew from it. An effect that grows with every hit is counted once and marked "wächst im
  Kampf". Officers bring attack, defense and health of their own: added up over the whole crew they reach the steps of
  the ship's three officer bonuses. A swap that changes a step says so ("Angriffsbonus sinkt von 5.700 % auf 3.800 %")
  and is counted: the health bonus on hull and shield and the defense bonus on the ship's main defense exactly, the
  attack bonus on the damage as the most it can be. The crew comes from the report, the values and boosts from the
  account that plays. Where those do not make the bonuses the report shows, the window says that this is not counted,
  and a swap is never more than "Könnte besser sein"; "Besser" in green is only said when it is sure.
  Weapon damage, critical hits, piercing, isolytic damage, states and protection are weighed by the community's formulas
  (stfc.phd, stfc-toolbox) against the report and the player's own bonuses, those of the ship's Forbidden and Chaos
  Tech included: a hull breach or burning it brings about counts for the rounds the report shows. The second tab is
  marked as a beta and names that tech. How much of those worked in the battle is
  not fully known, so such numbers are the most the officer can add, and with them a change is at best possible, never
  enough. An officer who does nothing in this battle comes with the reason, and one whose effect has no number with what
  it does. After a won battle both tabs ask "Geht es noch besser?" instead: what the win cost in hull and rounds, for
  how many such battles a full hull lasts, what each officer added to that (a captain's maneuver and bridge ability each
  on their own; what turns damage from the hull to the shield is read from the hits), and which single change to the
  bridge, a rank or the ship would have made it cheaper or shorter. The repairs are taken from the report, where each round
  restores a share of the round before. It changes no crew. Every statement is marked as calculated, estimated, or not
  known. It uses the open report and the officer, ship, fleet and bonus data the server sends anyway, always those of
  the account that plays, and sends no request of its own. Part of `[ngo] battle_summary`.
- In that summary, rate a battle between two players' ships by the hull the winner has left, from "Vernichtender Sieg"
  to "Niederlage um Haaresbreite" (`[ngo] battle_rating`, on by default; the steps are `battle_rating_limits`, 70, 30
  and 10 percent), or "Unentschieden" when both survive. It notes a win against a ship at least 20 percent stronger, a
  loss against one at least 20 percent weaker, and after a loss roughly how many more rounds were missing. Raids,
  stations, armadas and hostiles get no rating.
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
  statistics (`community_patch_battle_stats.toml`) are taken over once, by kind only. A day older than that stays for good as one short line in
  `community_patch_lifetime.toml` (battles, losses, chests, time played, reputation), its resources in a running total,
  for later features; the logbook compares last week with it. A day book that cannot be read is kept as
  `community_patch_session_history_unlesbar_<date>_<time>.toml`. Nothing is asked from the server.
  A "Statistik" button in the own profile's title bar opens a large panel with the tabs "Sitzung", "Heute" and "Woche"
  (the leaderboards scroll with the mouse wheel); on Windows "Für Discord kopieren" puts the open tab on the clipboard
  as an image. The tab "Logbuch" tells each of the last 14 game days, this week and last week in a few sentences:
  battles and wins, the enemies met most, the busiest hour, raids, own ships destroyed, attacks on the station, the
  largest loot (only resources the mod has a German name for), chests and reputation; last week is compared with the
  one before when the mod knows that one from its first day. Only what happened is told, a past day keeps its words, and
  the copied image shows the open entry alone, without any player's name.
  The tab "Orden" shows medals: 15 in five levels (Bronze, Silber, Gold, Platin, Latinum) for enemies, PvP battles,
  raids and armadas won, mirror universe and polaron enemies, mining tours, chests, the highest reputation with the
  three factions (its levels are the game's five reputation locks), hours and days played, days in a row without a ship
  lost and battles in one day; four special ones; and a rank from their points. A mining tour counts when a ship that
  mined docks again, from the first start with this version on. What is earned stays; `community_patch_medals.toml`
  keeps it on this PC, whichever account plays. A card tells of a new medal for some seconds (`[ngo] medal_notice`, on
  by default); the first start sums up what is earned already. The copied image shows the rank and the best medals,
  without the player's name. Generic symbols stand in for the groups and factions, and resource and event names come from internal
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
- Keep the last five different states of the settings file in `community_patch_backups` beside it, named by date and time (`community_patch_settings_2026-12-22_094312.toml`). A backup is made at game start and before the mod saves over a change made by hand; the mod's own saves in between, and a broken or empty file, never push out an older state. To go back, close the game and copy a backup over `community_patch_settings.toml`. The backups hold the same sync tokens as the settings file, so do not share them.
- Change the NGO settings in game: ALT-E (`[shortcuts] toggle_settings`) opens a panel in the galaxy, system and station views. Its first tab switches and steps the `[ngo]` settings for what the mod shows (including `battle_stats` and `officer_tabs`), and on Windows opens the settings file in Notepad for the texts; its second, "Benachrichtigungen", switches the Windows notifications and the reminders with their lead times; its third edits the weekly territory defenses and, for the admiral and a commodore, posts "!NGO <text>" or "!NGO-ENDE" to alliance chat, once per click: the text goes into the alliance chat input and is sent from there once the chat view holds exactly that text, else the player sends it with Enter. Its fourth tab takes the next.spocks.club sync token in a password field and writes it into the player's existing next.spocks.club target, or `[sync.targets.nextspocksclub]`; the token is never shown again or logged. Each change rewrites only its own line, keeping comments and the other sections, and applies at once. German text. Always installed.
- Start a new NGO player from the alliance's settings: when there is no settings file yet, the mod writes `docs/configuration/example_community_patch_settings_de-x-ngo.toml`, built in, before it first reads the settings. That is the German example with an `[ngo]` block on top: the current territory defenses, the mining-agreement tips and the recommended defaults, which each player then changes in game (ALT-E). An existing file is never touched.
- Hear of a newer NGO release: with `[ngo] update_check`, on by default, the mod asks GitHub at game start and every 6 hours for the fork's latest release and whether it has commits the running build lacks. A newer one shows in the settings panel (ALT-E), with a button that opens its download page, and on the first loading screen and among the tips. Nothing of the player's is sent and nothing is downloaded; local builds never check. German text.
- Highlight chat messages that contain one of the words in `[ngo] chat_highlight_words`, in `chat_highlight_color`, in full-screen chat, side chat and the chat preview. Installed with `chatpatches`.
- Hide Galaxy or Veil Chat, and player titles under chat names. Set supported HUD buttons to automatic, always shown, or always hidden.
- Open alliance side chat once per login, once the station and chat have finished loading, and set side chat's
  starting width. Both are off by default.
- Turn on streamer mode to hide the system name, most of your player ID and the names of bookmarks shared in chat, and
  to keep side chat closed on login. Each has its own `ui.streamer_` setting, on by default. Streamer mode itself is off
  until you turn it on or start the game with `-streamer`.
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
- Send a Windows notification when free chests can be collected in the shop (`[ngo] free_chests`, on by default), with
  how many, at most every 30 minutes and once per chest and game start. While the game is in front it waits until another window is.
  The times come from the shop offers the game receives anyway. Only chests the mod has seen locked for more than 30
  minutes count, so the ten minute chests never do and a new chest does after it was collected once;
  `community_patch_free_chests.toml` keeps their numbers.
- Show a card "Lagebericht" in the station, system and galaxy views once the player was away for half an hour or more
  (`[ngo] briefing`, on by default): attacks on the station and ships lost meanwhile, what can be done now (full cargo
  holds, ships to repair, daily and free chests, idle ships) and what ends soon (peace shield, buffs, events the player
  has a place in), at most three lines each. Without anything to say there is no card, and idle ships in the dock alone
  are no reason for one. It sits at the right side, level with the fleet bar's list, or left of that list when it is on
  the right, and stays until it is closed;
  "Zeigen" selects a ship and flies the camera to it, and the NGO settings open the card at any time. Events, buffs and
  daily chests are filled in about half a minute later. It reads only what the game receives anyway and names no
  attackers. `community_patch_briefing.toml` keeps when the player was last here.
- Show the page "Die Brücke" in the browser, beside the game (Windows): "Öffnen" in the NGO settings (ALT-E, Allgemein)
  writes `NGO-Bruecke.html` next to the game and opens it. The ships with status, cargo and time left, every running
  job with its progress (research, station, ships, away teams), a large countdown to what ends next, and all that ends
  on a time axis (peace shield, buffs, territory defenses, daily chests, events, jobs) that leaves out empty stretches
  and grows with the number of entries. The events with the places of player and alliance, and what needs attention now.
  "Zuletzt passiert" lists the last things that happened while the game ran (jobs done, ships repaired, lost, full or
  done mining, chests, the shield), kept for a day in `community_patch_bridge.toml`; the bottom bar has the game day's
  battles, reputation and daily goal points, and the browser's tab what is ready next. The page scales with the browser
  window. While `[ngo] bridge` is on, which it is by default, the mod writes `NGO-Bruecke-Daten.js` every five seconds
  from then on; before the page was opened once it writes nothing. With the game closed the page keeps the last state and says so. It
  only shows: no server, no open port, nothing from the internet, no request to the game's server, and no tokens, chat or
  names of other players in the files. Font and logo are inside the page (`assets/bridge.html`).
- Alpha builds only (`-Dalpha`, off in every release; CI turns it on for the branch `alpha-release-3`, without the read
  tests and the War Edition): at the first start a tour greets the player by name, or without it in streamer mode, and
  shows in eleven pages what changed since the last alpha, where each new feature is and what to test.
  `community_patch_alpha_intro.toml` keeps it from coming again until the next alpha. The log is detailed from the
  start and also names the game screens opened, the mod's buttons clicked, and features that hold up a frame for 50 ms or more. "Fehlerbericht erstellen" in the NGO settings (ALT-E)
  opens a window to describe what happened, then packs the description, the last six logs, the settings, the last
  opened battle report and the versions into a ZIP file in `community_patch_fehlerberichte`; "Ordner öffnen" shows it
  in the Explorer. The `[sync]` section, access keys and announcements from alliance chat stay out; the names of the
  players in a battle report are in it. Nothing is sent. The guide
  `docs/ngo/NGO-Mod-Alpha-Release-3-Guide.pdf` holds the same texts as the tour.
- Send Windows notifications when a ship of the fleet bar finishes a repair, arrives, fills its cargo hold, nears or goes beyond its protected cargo while mining, stops mining or is destroyed, and when a station building, a research, a ship construction, a ship's tier-up or an away team's assignment finishes, as chosen in `[ngo] fleet_notifications`. The finished jobs use the game's own job banners to tell when; their text is general, without the job's name. Away teams that come back within ten seconds of each other send one notification.
- With `[ngo] notify_only_in_background`, on by default, banner and fleet notifications only arrive while the game window is not in front.
- Choose which banners to send to your desktop under **Mod Settings → Notifications → Windows Notifications** or
  **Mac Notifications**. On Mac, allow notifications for the game when prompted and check for banners while the game
  is in the background.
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
