# Recomp Hub

One launcher for all seven recomps:

| Game | Recomp |
|---|---|
| Wii Sports | [SportsRecomp](https://github.com/Hottuck71/SportsRecomp) |
| Wii Sports Resort | [ResortRecomp](https://github.com/Hottuck71/ResortRecomp) |
| Wii Play | [PlayRecomp](https://github.com/Hottuck71/PlayRecomp) |
| Wii Music | [MusicRecomp](https://github.com/Hottuck71/MusicRecomp) |
| Wii Party | [PartyRecomp](https://github.com/Hottuck71/PartyRecomp) |
| Mario Party 9 | [Party9Recomp](https://github.com/Hottuck71/Party9Recomp) |
| Go Vacation | [VacationRecomp](https://github.com/Hottuck71/VacationRecomp) |

Recomp Hub contains no game code or data, and it downloads none: each recomp's release contains none either, and
the game is built on your PC from your own disc.

**Download:** [RecompHub.exe](https://github.com/Hottuck71/RecompHub/releases/latest/download/RecompHub.exe) from the
[latest release](https://github.com/Hottuck71/RecompHub/releases/latest). It is one file; nothing to install.

## Using it

Put `RecompHub.exe` in a folder with plenty of free space (about 20 GB per game) and open it.

1. **Pick a game** on the home screen. It looks like the Wii Menu: each game is a channel in a grid of twelve,
   then *Play online*, with the time and date in the bar below. Click a channel, or use the arrow keys and Enter.
   The round button on the left opens **Options** (the look, updates, music, tile pictures); the one on the right
   switches the menu music on and off. Options can switch to the **Classic** look, which shows three games a page: Wii Sports,
   Wii Sports Resort and Wii Play; Wii Music, Wii Party and Mario Party 9; then Go Vacation. The round arrows at the sides, the dots under the tiles, the mouse wheel,
   Page Up and Down, or the arrow keys past the last tile turn the page. The tiles drop in when the hub opens; the one you point at grows, glows and catches a sweep of
   light, and zooms with a little chime as it opens. *Back* (or Esc) returns.
   **Full screen:** press F11 or Alt+Enter, the round button with four corners, the title bar's maximize button, or
   tick it in Options. Everything grows to fit the screen and stays sharp. F11 again, or Esc on the home screen, goes
   back to the window; the X button beside it closes the hub. It opens the way you left it.
2. **Get the game files.** *Download & install* fetches that recomp's newest release from GitHub (about 160 MB)
   into `Games\<recomp>` next to the hub. If you already unpacked a recomp, use *Use a folder I already have*
   instead. *Update to newest* later keeps your settings, save and build.
   **Updates come by themselves:** when a recomp puts out a new release on GitHub, the hub sees it (when it opens,
   and every six hours while open), downloads and installs it, then builds the game again from the disc you built
   it from, so the new version is the one you play. Your settings and save are kept. A game that's open waits until
   you close it. Untick *Keep games up to date* (in Options) to update only when you press *Update to …*. A game in
   a folder you picked yourself (*Use a folder I already have*) is never changed by itself: the hub only shows that
   an update is out.
3. **Build.** Pick your disc image (.iso, .wbfs, .rvz...). DolphinTool (from Dolphin) unpacks it, and the hub
   finds it by itself when it can. Press *Build*. The first build takes 30 minutes or more. A wrong disc is
   reported straight away.
4. **Play** opens that game's own launcher: graphics, controllers, Mii Maker, save data and online rooms.
5. **Mods** (under the game's tile, once it's installed): mods made for Dolphin, for each game. *Add a mod* takes
   a .zip (or a codes .ini, .txt or .gct), *Add a folder* an unpacked one; tick each one on or off. The list says
   what each holds (texture pack, Riivolution disc mod, disc files, cheat codes) and where it plays:
   - **Recomp**: the game reads it itself (Wii Sports 0.2.0, Wii Sports Resort 1.2.0, Wii Party and Mario Party 9 0.3.0 and later, and
     Wii Play, Wii Music and Go Vacation from their first release: texture packs, Riivolution and disc files,
     Gecko and Action Replay codes that write memory).
   - **Dolphin**: what a recomp can't run, since its program is already translated: assembly codes (C2), code
     patches, new REL modules, and every mod for a recomp that doesn't read mods yet. Tick *Play this game in Dolphin* and *Play*
     starts Dolphin instead, in a folder of its own beside the hub (`Dolphin\<recomp>`, so your own Dolphin's
     games and settings aren't changed): your Dolphin settings and controllers are copied in, texture packs are
     linked under `Load\Textures`, codes go into its `GameSettings`, Riivolution mods start through a game mod
     descriptor, and the recomp's save goes in. It needs the game's disc image (set on the game's page). When Dolphin closes the save comes back to the recomp (the one
     from before is kept in `save-backups`).
6. **Uninstall** (next to *Update to newest*) deletes a game the hub installed: its files, the built game and its
   save. Export your Miis and records first with *Save data* in the game's launcher if you want to keep them. For a
   folder you picked with *Use a folder I already have*, it only removes it from the hub and deletes nothing. Your
   disc image is never touched.

## Tile pictures

The hub makes a `Tile art` folder next to itself. Put a picture for each game in it (.jpg, .png, .bmp or .gif), named
after the game: `Wii Sports Resort.jpg` or `resort.jpg`, `Wii Party.jpg` or `party.jpg`, `Mario Party 9.jpg` or
`marioparty9.jpg`, `Wii Sports.jpg` or `sports.jpg`, `Wii Play.jpg` or `play.jpg`, `Wii Music.jpg` or
`music.jpg`, `Go Vacation.jpg` or `govacation.jpg` (the recomp's name works too). The picture fills that game's tile, cropped to fit; wide pictures
(about 4:3) fit best. New pictures show up when you come back to the hub.

A game without a picture of yours shows its box art instead: the hub downloads it once from
[GameTDB](https://www.gametdb.com/) (the cover site Dolphin uses), by the disc ID of the USA release each recomp is
built from, into `Tile art\Covers`. A tall cover is shown whole in the middle of the tile over a dimmed blur of
itself. Without the internet (or for a recomp the hub doesn't know), the game gets a drawn tile. No pictures come
with the hub.

## Menu music

The hub makes a `Music` folder next to itself. Put songs in it (.mp3, .wav or .wma) and they play on the home
screen, in turn by name. The music button at the bottom right turns it on and off, and *Open the Music folder* opens
it. The music pauses when *Play* opens a game and carries on when you come back to the hub. No music comes with the
hub.

## Online

One relay server works for all seven games.

- **Set up my server for me** runs the relay hidden on this PC, adds a Windows Firewall rule (Windows asks first),
  asks your router to forward TCP port 51020 (UPnP), shows your addresses, and points every installed game at the
  server. *Copy address for friends* copies the internet address to send to friends. If your router has UPnP
  turned off, the hub tells you to forward the port yourself. People on your own Wi-Fi can play without that.
- **Start my server automatically when I sign in to Windows** runs `RecompHub.exe --server` at sign-in.
- **Uninstall server** undoes all of that: stops the server, turns off starting at sign-in, closes the router port
  if the hub opened it, removes the firewall rule (Windows asks), sets games that used it back, and deletes `Server\`.
- **Join a friend's server**: type the address they sent and press *Use this server*. Every installed game then
  uses it. Then, in a game: Online, Join, and the host's room code.

## Building it

Needs MinGW-w64 gcc. The toolchain in any recomp's `builder\toolchain` works:

```powershell
.\build.ps1 -Toolchain "D:\Mario Party 9 PC\builder\toolchain" -Test
```

`-Test` also runs `tests\hub_test.c`: settings files, GitHub release lookups, unpack layouts, running programs,
and finding DolphinTool. The output is `dist\RecompHub.exe`, a single file with no DLLs.

## Adding another recomp

The games are one table near the top of `src/hub.c`:

```c
static const Game GAMES[] = {
    {L"Wii Sports", L"SportsRecomp", L"Hottuck71/SportsRecomp", L"Tennis, baseball, bowling, ..."},
    ...
};
#define NGAMES 7
```

Add a line (title, folder name, GitHub `owner/repo`, one-line description), raise `NGAMES`, and build. The table's
order is the home screen's, `PER_PAGE` (3) tiles to a page, with as many pages as it takes (a new recomp gets a plain
blue tile; `game_art` in `src/look.c` picks each picture). The recomp must work the way these do: a GitHub release with a `.zip` holding
`Launcher.exe`, that launcher accepting `--test-build <disc>`, and the built game named `<folder name>-Game.exe`.

## How it works

- The home screen, tiles and buttons are drawn by `src/look.c`, pixel by pixel into a bitmap (smooth edges without
  GDI+), with ordinary Windows controls on the white card of each game's page. Pictures are read with Windows' own
  decoders (WIC). Animation runs on a timer only while something moves (about 60 frames a second; 30 for a picked
  tile's glow) and stops when nothing does.
- Building runs `Launcher.exe --test-build <disc>` in the game's folder: that recomp's own headless setup. While it
  runs, the hub shows the newest line of the game's `build-log.txt`.
- Updates: the installed version is the game's `builder\version.txt`; the newest is the tag of the recomp's latest
  GitHub release (`v1.1.0` is `1.1.0`, compared number by number). After an update, the game counts as needing a
  build while its `game-build.txt` (written by the game's launcher) names an older version; it is built again from
  the game's unpacked disc (`game\`), or else the disc image picked before. To ship an update to every hub, publish
  a GitHub release with a newer tag and the `.zip`, and raise `builder\version.txt` to match.
- The hub's settings are in `RecompHub.ini` next to it. It changes only two keys in each game's `launcher.ini`:
  `dolphin_tool` and `relay`.
- The relay is `wsr_relay.exe` from an installed recomp, copied to `Server\`. Its log is `Server\relay-log.txt`.
