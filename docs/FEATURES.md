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
| Transition time | Cut the blur fade when you change between system, galaxy and station to `transition_time` seconds, from 0.02 to 1.0; 0 keeps the game's fade. Installed with `transitionscreenhooks`. |
| Borderless full screen | Press F11 on Windows to switch between the window and borderless full screen on its monitor; F11 again gives the window back as it was. With `[ngo] remember_window`, the game starts borderless again. `borderless_fullscreen` in `[graphics]`, on by default; the key is `toggle_borderless`. |
| Window memory | Reopen the game window on Windows where you left it, with the same size and maximized state. `remember_window` in `[ngo]`; on by default, windowed mode only. |
| Save changes to TOML | In **Settings → Mod Settings**, turn this on to save future edits to the active profile. The switch is off by default and saves its own position. Earlier temporary changes last for the session. Editing the timer key in TOML takes precedence on reload. |
| Mirror space timer | Show the earliest remaining ship countdown in the viewed Mirror system, below Help All, Engage and Claim. Switch **Mirror Space timer** on in **Settings → Mod Settings**, or set `mirror_space_timer = true` in `[graphics]`. The timer is off by default. In-game changes last for the session unless **Save changes to TOML** is on. |
| Anomaly timer | Show the remaining time in a Galactic Anomaly system. Disabled by default. |
| Fleet bar | List the ships 1 to 8 with status, remaining repair, warp or mining time, and cargo while mining, at the side of the system and galaxy views; idle ships stand out. A click on a line selects the ship like its number key, a second click flies the camera to it, and the line under the mouse lights up. `fleet_bar`, `fleet_bar_side`, `fleet_bar_compact` and `fleet_bar_scale` in `[ngo]`; on by default. ALT-T hides and shows it. German text. |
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
- Sum up an opened battle report in a panel next to it: result, rounds, hits, crits, damage dealt and taken (with the hull repaired during the battle), hull afterwards, bridge crew and loot; an armada for all players together. On Windows, a button copies it to the clipboard as an image, to paste into Discord. `[ngo] battle_summary`, on by default, drawn at `fleet_bar_scale`. Always installed.
- Change the NGO settings in game: ALT-E (`[shortcuts] toggle_settings`) opens a panel in the galaxy and system views. Its first tab switches and steps the `[ngo]` settings, and on Windows opens the settings file in Notepad for the texts; its second edits the weekly territory defenses and, for the admiral and a commodore, posts "!NGO <text>" or "!NGO-ENDE" to alliance chat, once per click: the text goes into the alliance chat input and is sent from there once the chat view holds exactly that text, else the player sends it with Enter. Its third tab takes the next.spocks.club sync token in a password field and writes it into the player's existing next.spocks.club target, or `[sync.targets.nextspocksclub]`; the token is never shown again or logged. Each change rewrites only its own line, keeping comments and the other sections, and applies at once. German text. Always installed.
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
- Send Windows notifications when a ship of the fleet bar finishes a repair, arrives, fills its cargo hold, stops mining or is destroyed, and when a station building, a research or a ship construction finishes, as chosen in `[ngo] fleet_notifications`. The finished jobs use the game's own job banners to tell when; their text is general, without the job's name.
- With `[ngo] notify_only_in_background`, on by default, banner and fleet notifications only arrive while the game window is not in front.
- Play optional victory, defeat, and Armada sounds on Windows and macOS.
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
