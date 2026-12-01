# PMSD3ds

An unofficial Pokemon Showdown client for the Nintendo 3DS. Play online on the official
servers (tested on real hardware), or offline against the CPU with Showdown's own battle engine (new).

Online battles run on the official servers, so they need Wi-Fi the whole time;
offline battles against the CPU need none.

![Screens](docs/preview.png)

## Install
Needs a 3DS with custom firmware. There are two builds on the [Releases](../../releases) page:
`showdown3ds.cia` installs PMSD3ds on the HOME Menu like any other title, and `showdown3ds.3dsx`
runs from the Homebrew Launcher. Use either one; both keep their settings, teams and login in
`/3ds/showdown3ds/` on the SD card, so switching between them loses nothing.

**HOME Menu (.cia)**
1. Copy `showdown3ds.cia` anywhere on the SD card (for example `/cias/`).
2. Install it with FBI: *SD* → the folder → `showdown3ds.cia` → *Install CIA*.
   To update, install the new `.cia` over the old one.
3. Start "PMSD3ds" from the HOME Menu. On a New 3DS it gets extra memory (124 MB mode).

**Homebrew Launcher (.3dsx)**
1. Copy `showdown3ds.3dsx` into `/3ds/` on the SD card (replace the old one).
2. Start "PMSD3ds" from the Homebrew Launcher.

Either way:
- Check the 3DS date and time are correct, and turn Wi-Fi on for online play.
- For sound, the 3DS needs `/3ds/dspfirm.cdc`. Most hacked consoles have it;
  if the app says "No sound", run the DSP1 homebrew once to create it.

The app opens straight to the lobby: it connects, logs in with the saved
session, and picks the last format you played with the team you last used for it.

## Controls
- Touch the bottom screen, or D-pad / Circle Pad / C-stick + A. Holding a
  direction repeats.
- B: back / undo. L or R: battle log in a battle, page through lists elsewhere.
- Hold Y in a battle: details like the website's tooltips. With the cursor on a
  move you see its description and how it hits each foe; on a Pokemon to switch in,
  its stats, item, ability and moves. While holding Y, L / R step through every
  Pokemon on the field: for a foe, its revealed item and ability (or the possible
  abilities), its speed range, the moves it has used and its weaknesses.
- START: quit (asks first).

## Battle screen
- The website's battle backgrounds: pixel arenas for older generations, modern
  scenes for newer ones. Settings > Background picks one or leaves it Random.
- Animated pixel sprites (the website's gen 5 animated set); Pokemon without an
  animation use a still pixel sprite.
- The website's own move animations, for every move: the same effect images moving the
  same way, the Pokemon lunging and recoiling, background flashes and Earthquake's shake.
  Switch-ins come out of a Poke Ball, fainted Pokemon drop away, and burn, poison,
  confusion, Leech Seed and healing have their animations too.
- The field is laid out like the website's battle, so the animations line up: weather
  and terrain as the website's layers, Stealth Rock, Spikes, Toxic Spikes and Sticky Web
  where it puts them, screens as tinted panels, and a Pokemon behind its Substitute doll.
- Stat changes are shown as chips; each side's revealed team is shown as icons.
- The battle log is colored like the website's.

## Battle the CPU (offline)
![Offline battles](docs/offline.png)

Lobby > vs CPU, or "Battle the CPU (offline)" when you're not connected. No Wi-Fi needed.
- Showdown's own battle engine runs on the 3DS (in QuickJS), so every move, ability and
  item works exactly as it does online, in generations 1 to 9 (singles).
- Pick the generation, your team and the CPU's team: a random team, or any team from the
  teambuilder. With your own team the battle uses the rules of the format it was built for.
- Difficulty: Easy picks moves at random; Normal picks its strongest move against your
  Pokemon; Hard also switches out of bad matchups and saves Tera and Dynamax for a strong hit.
- After an online singles battle, your opponent's team is saved as "vs <name>" (the last 20,
  in `teams/opponents.txt`). Press "Rematch offline" on the battle-over screen, or pick it as
  the CPU's team later. Moves they never used are filled in from that generation's
  random-battle sets.
- The first offline battle takes a few seconds to load the engine (longer on an original 3DS);
  later ones start quickly.

## Friends, messages and watching
Lobby > Friends opens three tabs:
- Friends: who is online, friend requests (Accept / Decline), Add by username.
- Messages: conversations, readable any time, even mid-battle (bottom row).
  A conversation has quick replies (gg, glhf, wp...), Write, Challenge, Their battles
  and Add / Remove friend. A new message shows a banner and plays a chime.
- Watch: live battles in the selected format, highest rated first; tap the format
  to switch to all formats; Find a user shows the battles someone is in now.
  Chat works while watching, and Leave goes back to the lobby.
Friends and messages need a registered account. Showdown also only lets
accounts that have played a little ("autoconfirmed") send messages.

## Logging in
After you log in with a password, the app keeps the login server's session
(not your password) in `/3ds/showdown3ds/settings.txt` and logs in by itself
at startup. Showdown keeps a session for about two weeks; after that you type
the password again. Settings > Log out forgets it.

## Teambuilder
Lobby > Teambuilder. New makes a team; tap a team to edit it.
- Name the team and pick its format (format needs a connection).
- Tap "+ Add" or a Pokemon to edit: species, nickname, item, ability, moves,
  nature, Tera type, EVs/IVs, level, gender, shiny. Lists can be searched;
  moves are limited to what the Pokemon learns ("Show all" lifts that).
- EVs screen shows final stats. Champions formats use Stat Points
  (32 per stat, 66 total) and the screen switches to those rules.
- Check asks the server whether the team is legal for its format.
- Share uploads it to pokepast.es and shows the link. Import downloads one.
- Save writes the team to `/3ds/showdown3ds/teams/` in Showdown's own
  export format, so the files also work on the website. Leaving with unsaved
  changes asks first.

## Sound
- Battle music: the same tracks the website plays, downloaded once each.
- Lobby music: an original tune made by the app.
- Cries when Pokemon are sent out or faint, and button sounds.
Each can be switched off in Settings, with separate music and sound volumes.

## Build
devkitPro with `3ds-dev 3ds-curl 3ds-mbedtls 3ds-jansson 3ds-libpng 3ds-libjpeg-turbo 3ds-giflib 3ds-mpg123`,
then `make` (`.3dsx`) or `make cia` (HOME Menu `.cia`). `make cia` also needs `bannertool`
(e.g. [carstene1ns/3ds-bannertool](https://github.com/carstene1ns/3ds-bannertool)) and `makerom`
(from [3DSGuy/Project_CTR](https://github.com/3DSGuy/Project_CTR)) on your PATH. The title's
settings are in `meta/showdown3ds.rsf`; the HOME Menu banner is `meta/banner.png` with
`meta/jingle.wav`, and the icon is `meta/icon.png`; `python3 tools/make-icon.py meta` redraws the icon and banner.
`source/dexdata.h` is generated: `node tools/gen-dex.js <built Pokemon-Showdown> > source/dexdata.h`.

The offline battle engine in `romfs/sim/` is generated from a built Pokemon Showdown too:
`node tools/gen-sim.js <built Pokemon-Showdown> romfs/sim`, then precompile it to QuickJS
bytecode with `tools/simc.c` (build command at the top of the file) and `simc romfs/sim`.
QuickJS itself is in `source/quickjs/` (quickjs-ng, MIT; version in `VERSION`).

`romfs/anims.bin` holds the website's move animations, recorded from the Showdown client's
source: `node tools/gen-anims.js <pokemon-showdown-client> <Pokemon-Showdown> romfs/anims.bin`
(the second folder only lends its esbuild). `test/anim_shots.c` draws chosen moments of
chosen animations for checking them with `test/render.py`.

PC tests (need a local Showdown server on port 8000 with `noguestsecurity`):
- `test/host.c`: builds a team through the teambuilder's buttons, checks it with the
  server, runs the friends / messages / challenge-from-a-conversation / watching flow
  with three players, then plays battles in 12 formats by pressing the menu buttons
  (`hosttest <rounds> [shots] [seed] [animation %]`). Friends and messages need the
  test logins treated as registered accounts and `usesqlitefriends` on the local server.
  It ends with offline battles against the CPU, a rematch against a saved opponent's team,
  and a battle that loses Wi-Fi partway.
- `test/engine_test.c`: the offline engine on its own, every generation at each difficulty.
- `test/login_test.c` with `test/mock_login.py`: saved-login flow.
- `test/team_diff.js`: team import/export/pack against Showdown's own code.
- `test/audio_test.c`: mixes music, cries and sounds to WAV and checks loops.

## Development history
Photos from a real 3DS, from the first build to the current one.

### 1. Text client
The first working version: plain text on both screens, connected to the official servers. It could log in, find a battle, choose moves and follow the battle log.

<table><tr><td align="center" valign="top"><img src="docs/history/1-text-lobby.jpg" width="200"><br><sub>Lobby menu</sub></td><td align="center" valign="top"><img src="docs/history/1-text-move.jpg" width="200"><br><sub>Choosing a move</sub></td><td align="center" valign="top"><img src="docs/history/1-text-battle.jpg" width="200"><br><sub>Battle log, waiting for the opponent</sub></td></tr></table>

### 2. Graphical client
A full touch interface in the style of the website: home screen, team picker, team preview with sprites, and the battle screen.

<table><tr><td align="center" valign="top"><img src="docs/history/2-gui-home.jpg" width="200"><br><sub>Home screen</sub></td><td align="center" valign="top"><img src="docs/history/2-gui-teams.jpg" width="200"><br><sub>Team picker</sub></td><td align="center" valign="top"><img src="docs/history/2-gui-preview.jpg" width="200"><br><sub>Team preview</sub></td><td align="center" valign="top"><img src="docs/history/2-gui-battle.jpg" width="200"><br><sub>End of a battle</sub></td></tr></table>

### 3. Bringing up offline battles
Running Showdown's battle engine on the console took several rounds. The engine first ran out of memory, then crashed on exit. It then failed with reports that pointed at a single line of Showdown's random-number setup: on the 3DS, `Uint8Array.from` never saw the end of a 12-item array and grew until memory ran out. Each build added diagnostics until the report named the exact function and line; the fix replaces that call with a plain JavaScript version and checks the console's iteration before the engine loads.

<table><tr><td align="center" valign="top"><img src="docs/history/3-offline-first.jpg" width="200"><br><sub>First offline screen: not enough memory</sub></td><td align="center" valign="top"><img src="docs/history/3-offline-memory.jpg" width="200"><br><sub>Out-of-memory report</sub></td><td align="center" valign="top"><img src="docs/history/3-offline-crash.jpg" width="200"><br><sub>Crash on exit</sub></td><td align="center" valign="top"><img src="docs/history/3-offline-diagnostics.jpg" width="200"><br><sub>Diagnostics that found the cause</sub></td></tr></table>

### 4. Current: offline battles working
Showdown's own engine runs on the 3DS: no Wi-Fi, full move and switch menus, and a CPU opponent at three difficulty levels.

<table><tr><td align="center" valign="top"><img src="docs/history/4-offline-setup.jpg" width="200"><br><sub>Battle the CPU setup</sub></td><td align="center" valign="top"><img src="docs/history/4-offline-battle.jpg" width="200"><br><sub>Offline Random Battle, turn 13</sub></td></tr></table>

## License
MIT (see LICENSE). Move, Pokemon and type data and the offline battle engine come from
Pokemon Showdown (MIT, see LICENSE-pokemon-showdown); the move animations come from its
client's battle animation code (MIT). QuickJS is MIT (source/quickjs/LICENSE). Sprites, backgrounds, music and cries are
not included: the app downloads them from play.pokemonshowdown.com when needed.
The HOME Menu jingle (`meta/jingle.wav`) is a 3-second clip of the music from the
"Pokemon - Ho-Oh Gold" HOME Menu theme by TGMDeadSpace.

Not affiliated with Smogon, Nintendo or The Pokemon Company.
