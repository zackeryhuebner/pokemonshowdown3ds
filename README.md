# Pokemon Showdown 3DS (unofficial)

A native 3DS client for Pokemon Showdown. Battles run on the official servers,
so the 3DS needs Wi-Fi the whole time.

![Screens](docs/preview.png)

## Install
Needs a 3DS with custom firmware and the Homebrew Launcher.
Download `showdown3ds.3dsx` from the [Releases](../../releases) page.

1. Copy `showdown3ds.3dsx` into `/3ds/` on the SD card (replace the old one).
2. Check the 3DS date and time are correct.
3. Turn Wi-Fi on and start "Showdown 3DS" from the Homebrew Launcher.
4. For sound, the 3DS needs `/3ds/dspfirm.cdc`. Most hacked consoles have it;
   if the app says "No sound", run the DSP1 homebrew once to create it.

The app opens straight to the lobby: it connects, logs in with the saved
session, and picks the last format you played with the team you last used for it.

### Installing as a CIA (HOME menu icon)
The `.3dsx` shows its icon in the Homebrew Launcher. To get a HOME menu icon,
build a `.cia` yourself. It needs two community tools that are not part of devkitPro:
`bannertool` and `makerom` (both on GitHub; download their release binaries and put
them on your PATH). Then run `make cia` and install `showdown3ds.cia` with FBI.
The icon, banner and banner jingle are in `meta/` (`tools/make-icon.py` draws them).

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
- Move effects like the website's: bursts, beams, orbs, bolts, falling rocks,
  shaking for Ground moves, sparkles for status moves, a flash on critical and
  super-effective hits.
- Stat changes, Substitute, weather, terrain, Trick Room, hazards and screens are
  drawn on the field; each side's revealed team is shown as icons.
- The battle log is colored like the website's.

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

## Not included
4-player multi battles by challenge, best-of-3 series screens, replays and chat rooms.

## Build
devkitPro with `3ds-dev 3ds-curl 3ds-mbedtls 3ds-jansson 3ds-libpng 3ds-libjpeg-turbo 3ds-giflib 3ds-mpg123`,
then `make` (`.3dsx`) or `make cia` (see above).
`source/dexdata.h` is generated: `node tools/gen-dex.js <built Pokemon-Showdown> > source/dexdata.h`.

PC tests (need a local Showdown server on port 8000 with `noguestsecurity`):
- `test/host.c`: builds a team through the teambuilder's buttons, checks it with the
  server, runs the friends / messages / challenge-from-a-conversation / watching flow
  with three players, then plays battles in 12 formats by pressing the menu buttons
  (`hosttest <rounds> [shots] [seed] [animation %]`). Friends and messages need the
  test logins treated as registered accounts and `usesqlitefriends` on the local server.
- `test/login_test.c` with `test/mock_login.py`: saved-login flow.
- `test/team_diff.js`: team import/export/pack against Showdown's own code.
- `test/audio_test.c`: mixes music, cries and sounds to WAV and checks loops.

## License
MIT (see LICENSE). Move, Pokemon and type data comes from Pokemon Showdown
(MIT, see LICENSE-pokemon-showdown). Sprites, backgrounds, music and cries are
not included: the app downloads them from play.pokemonshowdown.com when needed.

Not affiliated with Smogon, Nintendo or The Pokemon Company.
