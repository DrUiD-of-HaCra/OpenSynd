# OpenSynd

**Version 0.9.6** · A FreeSynd 0.9 continuation developed by **DrUiD / HaCra**

[About](#about) · [Original game data](#original-game-data) · [Build and run](#build-and-run-on-windows) · [Credits](#license-and-credits)

<p align="center">
  <a href="https://druid-of-hacra.github.io/devlog/whos-driving/">
    <img src="https://druid-of-hacra.github.io/assets/images/stage7/four-seats.gif" alt="Four agents board a car and drive down a rain-soaked street in Central Europe.">
  </a><br>
  <em>Central Europe at midnight · 1.5× zoom · Rain preview, real-time playback.</em>
</p>

## Contents

- [About](#about)
- [Motivation](#motivation)
- [Current stage](#current-stage)
- [Recording a bug](#recording-a-bug)
- [Watching a recording](#watching-a-recording)
- [Inspecting the scene](#inspecting-the-scene)
- [Controls](#controls)
- [Original game data](#original-game-data)
- [Authorship and AI assistance](#authorship-and-ai-assistance)
- [Download and run on Windows](#download-and-run-on-windows)
- [Build and run on Windows](#build-and-run-on-windows)
- [Version numbering](#version-numbering)
- [License and credits](#license-and-credits)

## About

OpenSynd is a free, open-source reimagining of the classic Bullfrog game
Syndicate, built on FreeSynd 0.9 and developed by DrUiD / HaCra.

The goal is to preserve the character of Syndicate while making it more
comfortable and immersive to play: modern controls, clearer feedback,
richer lighting and a more responsive world. The immediate focus is the
existing 2D game. Isometric 3D is a longer-term direction.

## Motivation

I still remember reading a preview of Syndicate Wars in the Polish gaming
magazine Secret Service. The promise of dynamic lighting made me dream
of one day playing the original Syndicate with that same kind of lighting.

That idea stayed with me. Around twenty years ago, I was already exploring
grid-based lighting and writing my own algorithms, looking for ways to
bring that vision to life.

With OpenSynd, the time has finally come to put those ideas and algorithms
into practice, and to breathe new life into what I consider one of the
greatest games of all time.

## Current stage

OpenSynd 0.9.6 is the local Stage 8 Windows x64 test build. I started
work on OpenSynd in September and am sharing it in stages.

### Stage 8 testing and replays

- Record a campaign mission from its first simulation tick, even if you
  only decide to save it after something unusual happens.
- Replay the orders with the original timing. Move the camera, zoom,
  pause, step forward or loop a scene to inspect it from another angle.
- Inspect agents, traffic routes, lighting and frame times in the console.
  The Windows package includes `light_capture.exe` for inspecting a captured frame.
- Use `Shift + F1–F8` for all eight inventory slots. The four direct
  shortcuts from Stage 7 still work.
- Window animation timing uses a separate random stream. It no longer
  changes the sequence of random decisions in combat or street traffic.
  Start a fresh recording with this build. Older recordings lack window
  timing information and may stop with a mismatch.
- P126 is resolved in the tests. A calm gangster keeps a collected gun
  holstered, draws it when threatened and puts it away two seconds after
  the threat disappears. A gunshot can trigger an armed response.
  This matches the existing behaviour in 0.9.5.

### Recording a bug

1. Start a campaign mission. Press the key below Esc (grave accent on a US
   keyboard), type `debug.record` and press Enter. Close the console to play.
2. Run `debug.record stop` to finish. Use `debug.record status` to check the
   folder. In the portable Windows build it is `user/console/sessions/session-N/`.
3. Zip just that session folder. It includes your starting campaign save.
   Check it before sharing. Leave out original game files and your full profile.
4. Include the build, mission, game data edition, what you expected, what
   happened and when. Add a screenshot for display issues. If a replay
   stops with `DESYNC`, include the complete message and tick number.

### Watching a recording

- From a campaign mission, enter `debug.replay session-1` with the actual
  folder name, or `debug.replay "C:/Games/Reports/session-1"`. Close the console.
- Use Space or P to pause. Run `debug.replay step` and close the console
  to advance one tick. Use `debug.replay.speed 4` for 4× playback (0.1–16).
- `debug.replay status` shows progress. `debug.replay again` restarts.
  `debug.replay loop` toggles repetition after successful playback.
- Esc or `debug.replay stop` exits playback. You return to the preparation
  state from before the live mission. Its interrupted progress is lost.
  Replay results do not advance the campaign.
- Use the same build and game data. Each tick is checked. An older Iraq
  recording diverges at tick 1831 on the old simulation (P122). Later
  changes to driving can invalidate it even earlier. Cheats invalidate a
  recording. Test levels and campaign menus are outside the recorder.

### Inspecting the scene

- Run `help` for the console command list. Try `debug.id on`,
  `debug.agent slot:1` or `debug.pathfinding vehicle:13` using an ID from
  the scene. Turn a view off with `off` in place of its argument.
- Toggle `stat game`, `stat world`, `stat lights` or `stat weather`.
  Run `render.profile 300` for a 300-frame CSV.
- Run `debug.capture` and close the console to capture the next lit frame.
  In the portable build, inspect it with
  `light_capture.exe user/console/captures/capture-1` using the reported number.
  A replay covers simulation. A capture preserves the lighting of one frame.
- Set `slomo 0.5` for half-speed live simulation or `slomo 1` for normal
  speed. Use `video.max_fps 60` to change the frame limit for this session.
- For a separate test scene, start `opensynd.exe --ini . --user user --test-level`
  from the extracted folder. Try `test.ai on`, `test.move ID X Y` or
  `test.shoot shooterID targetID` with visible IDs. Use `test.reset` to
  restart the scene and `test.save` or `test.load` for a test layout.

### Stage 7 living city

<p align="center">
  <a href="https://druid-of-hacra.github.io/devlog/whos-driving/">
    <img src="https://druid-of-hacra.github.io/assets/images/stage7/four-seats.gif" alt="Four agents board a car and drive down a rain-soaked street in Central Europe.">
  </a><br>
  <em>Central Europe at midnight · 1.5× zoom · Rain preview, real-time playback.</em>
</p>

- A pedestrian can turn away from an armed agent without breaking into a run.
  Nearby shots and impacts can send civilians running, even if the shooter
  is down the street. Gangsters can pick up items along their route.
- People remember bodies they have seen. Civilians flee, gangsters pause
  to look and police investigate the surrounding area.
- An enemy agent can pursue a distant attacker or look for better equipment
  after a fight. A new threat interrupts the search.
- Cars accelerate, brake for bends and follow lanes. A click off the road
  sends the driver to a reachable street. Ordinary traffic waits for
  pedestrians, other cars and traffic lights. Some mission targets can
  ignore lights and pedestrians. Impacts can knock people back.
- Cars have four seats. A nearby agent with a clear view can see who is
  inside. Eyes upgrades extend the inspection range. The top left square
  shows the driver. White means civilian, grey gangster, blue police and
  red enemy agent. Numbers identify your squad members.
- Joining a car as a passenger leaves the driver in control. Taking the
  wheel is a separate order. Mission targets and critical scripts are
  protected. A displaced driver may run away or fight back.
- Car and train headlights light the road ahead after dark. Use T to
  preview midnight and W to try rain while a mission is running.

Optional settings in user/user.conf take effect after restarting the game.
The switches civilian_stress, criminal_survival, corpse_reactions and
agent_loot default to true. Set npc_flee_speed to a percentage from 100
to 500. The default is 250.

[Watch the squad board a car, pedestrians scatter and traffic pass at midnight](https://druid-of-hacra.github.io/devlog/whos-driving/).

### Stage 6 lighting and weather

<p align="center">
  <a href="https://druid-of-hacra.github.io/devlog/the-same-street-after-dark/">
    <img src="https://druid-of-hacra.github.io/assets/media/stage6/day-to-night.gif" alt="The same paused scene in Far East at noon, dusk and midnight.">
  </a><br>
  <em>0.9.4 · Far East at noon, 19:00 and midnight.</em>
</p>

- The campaign clock drives dawn, daylight, dusk and night. Agent lights fade in from 18:00 to 20:00. Their range follows perception. Roofs, walls and stairs affect the grid shadows and the shading of tile faces.
- Lamps, windows and signs can emit light. Fire flickers, and bullets, laser bolts and Flamer shots briefly illuminate nearby surfaces. The pistol retains its quarter-tile trail.
- The 50 base-game regions select mission weather using climate and season. The renderer grades the original game palettes and draws rain, snow or fog according to the profile. WEATHER in Settings controls these effects independently of the clock.
- REVEAL AGENTS opens a dithered area in intervening scenery around squad members on foot. The squad panel and minimap keep their original colours.
- In a mission, T cycles through noon, dusk (19:00), midnight and campaign time. W cycles through clear, rain and regional weather when WEATHER is on. Both are visual previews. Weather transitions advance while the mission is running. Starting a mission restores the campaign clock and regional selection.

[Watch daylight fade in Far East and see the rain at midnight](https://druid-of-hacra.github.io/devlog/the-same-street-after-dark/).

### Stage 5 mission and equipment changes

<p align="center">
  <a href="https://druid-of-hacra.github.io/devlog/when-a-shot-lands/">
    <img src="https://druid-of-hacra.github.io/assets/media/stage5/pistol-trail.gif" alt="A pistol round crosses the walkway in Far East.">
  </a><br>
  <em>0.9.3 · Pistol demonstration at 8 tiles/s with a one-tile trail.</em>
</p>

- Read all eight objective records and check scenario links. Imported scripts
  can order a passenger to leave a vehicle, test a rectangular trigger or end
  a mission in success or failure. Protection goals wait for the mission
  script. Evacuation checks the destination and who carries the required item.
- The Mini-Gun uses range 2816 in a mission and 2304 in the equipment screen.
  The Flamer costs 1500 and has range 512. The Persuadertron has range 256.
- Full-inventory transfers keep items with their current owner. Turning research funding off saves zero.
- Firing and walking animations follow the agent's action through a shot,
  interruption and recovery. Energy shield protection is checked on impact.

### OpenSynd combat options

- IPA MODEL (on) connects perception, aim and reaction time to stimulants and
  implants. Higher intelligence can let idle agents defend themselves. Clicking
  or dragging an IPA bar on a selected agent adjusts the entire selection.
- CHEST MODEL (on) gives Chest V1/V2/V3 10/25/40 percent bullet protection.
  V3 regenerates health. Ctrl+D orders the active leader to self-destruct
  when equipped with Chest V2 or V3. Nearby agents can be caught in the blast.
- FRIENDLY FIRE (off) lets team bullets and lasers pass through your agents
  and persuaded allies. Enabling it allows friendly hits. Secondary blasts
  retain their origin for the damage check.
- FLYING BULLETS (on) makes bullets and red laser bolts travel before impact.
  Walls and intervening targets can stop them. Disable it for instant hits.
  Uzi and Mini-Gun shots have individual spread in either mode.
- AIM CURSOR (on) keeps the crosshair after a fire order until a movement
  or approach order. COOLDOWN RING (on) shows the leader's firing cycle and
  fades when ready. Pausing freezes the flight, cooldown and fade.
- These six switches are in Settings and are saved independently. The combat
  models and tuning above are OpenSynd design choices. To tune individual
  projectiles, edit bullet.<weapon>.speed (tiles/s, 1–240), .length (percent
  of a tile, 0–400) or .intensity (percent, 0–100) in user/user.conf and
  restart. Weapon names are pistol, shotgun, uzi, minigun, longrange and laser.

[Watch the Stage 5 comparison and pistol flight demonstration](https://druid-of-hacra.github.io/devlog/when-a-shot-lands/).

### Stage 4 camera and squad controls

<p align="center">
  <a href="https://druid-of-hacra.github.io/devlog/camera-and-squad-controls/">
    <img src="https://druid-of-hacra.github.io/assets/media/stage4/camera.gif" alt="The same Far East street at several zoom levels.">
  </a><br>
  <em>0.9.2 · Zooming in and out on the Far East walkway.</em>
</p>

- Use the mouse wheel over the map to zoom from 0.5x to 2x around the pointer.
  Home returns to 1x. The squad panel and minimap keep their size.
- Press F to center the view on the selected agents.
- Space pauses without an overlay. P pauses with the pause panel. Camera zoom,
  centering and drag selection work while paused. Resume to give movement orders.
- Drag with the left mouse button to select agents. Ctrl-drag adds to the selection.
- Minimap orders use the position within the clicked tile and center the squad's
  formation around that point. On open ground each agent follows a separate offset
  along the route. Agents can make short moves within their current tile. Narrow passages and stairs use the pathfinder's waypoints.

[Watch both demonstrations in the devlog](https://druid-of-hacra.github.io/devlog/camera-and-squad-controls/).

### Stage 3 campaign and settings

<p align="center">
  <a href="https://druid-of-hacra.github.io/devlog/campaign-and-settings-preview/">
    <img src="https://druid-of-hacra.github.io/assets/media/stage3/campaign.gif" alt="OpenSynd campaign menus, settings, world map, squad preparation and mission.">
  </a><br>
  <em>0.9.1 · Menu, settings and campaign screens from the first OpenSynd Windows release.</em>
</p>

1. **Main menu:** New Game and Continue Game provide direct campaign entry points.
2. **Campaign checkpoints:** automatic saves before a mission and after its debriefing;
   post-mission checkpoints return to the world map.
3. **Three rotating autosave slots:** Continue selects the latest valid saved checkpoint.
4. **Pre-mission preparation:** Continue opens squad preparation for pre-mission saves;
   Accept saves the updated equipment before loading the mission.
5. **Return to the world map:** WORLD MAP and Escape leave squad preparation
   and return directly to the campaign map.
6. **Save and mission-result fixes:** restore the campaign date and incomplete agent
   rosters correctly, validate saves, and prevent duplicate mission debriefing.
7. **Settings menu:** fullscreen, window scale 1–4×, music and sound volume.
   Selections are saved when changed; audio levels apply immediately.
8. **INTEGER / SCALE TO FIT:** whole-number or fractional scaling, both preserving
   aspect ratio. The saved window multiplier applies only to INTEGER mode.
9. **Live APPLY:** apply display settings without restarting the game.
10. **OpenSynd V0.9.1:** a shared version number in the window title and startup banner,
    continuing the FreeSynd 0.9 version line.

These saves preserve campaign checkpoints, not the state of a running mission.
Support for original Syndicate data from GOG Syndicate Plus was already
established in stage 2 (startup and audio checked); it is not a new stage 3 feature.


## Controls

### Mission camera and time

| Input | Action |
| --- | --- |
| Mouse wheel over the map | Zoom around the pointer in seven steps from 0.5× to 2×. The squad panel and minimap keep their size. |
| T / W | Preview noon, dusk, midnight or campaign time / preview clear, rain or regional weather. |
| Home / F | Reset zoom to 1× / center the camera on the selected agents. Both work during a pause. |
| Arrow keys / pointer at the screen edge | Pan the map. Edge scrolling also works while paused. |
| Space / P | Pause or resume. Space keeps the street visible. P displays the pause panel. After mission success or failure, Space continues to the results. |
| Esc during a running, unpaused mission | Abort the mission and leave the map. |

### Squad and orders

| Input | Action |
| --- | --- |
| Left-drag / Ctrl + left-drag | Select agents on foot inside the box / add them to the selection. Works while paused. Resume play to issue orders. |
| 1–4 / Ctrl + 1–4 | Select that agent / toggle their place in the selection. Clicking a portrait supports the same modifier. |
| 0 or the group button | Switch between all available agents and the leader alone. |
| Left-click on the map | Move to the point, follow a person, pick up a weapon or use a vehicle, depending on the target. Hold Ctrl to queue a move, pickup or vehicle order. |
| Left-click a car | Board or leave it. Only the driver can give driving orders on the map or minimap. |
| Right-click an occupied car | Holster the leader’s weapon first to order a takeover. With a firearm drawn, right-click still fires. |
| Left-click on the minimap | Move to the clicked position within a tile. The squad forms around the destination. Agents can also reposition within their current tile. On open ground they keep separate paths through a tile. At doors and stairs they follow the available route. |
| Hold / release the right mouse button on the map | Fire with the selected agents / cease fire. |
| Left-click an inventory slot or press F5–F8 | Select or holster equipment. F5–F8 access slots 1–4. Shift + F1–F8 covers slots 1–8. Ctrl also applies a selected medikit or shield to equipped squadmates. |
| Right-click an inventory slot | Drop the leader’s item. Hold Ctrl to queue the action. |
| Click or drag an IPA bar | Adjust the agent’s stimulant level. Clicking or dragging a selected agent’s bar applies the level to the selection. |
| Both mouse buttons together | Panic fire with the selected agents at the pointer. |
| F1 / F2 in a mission | Toggle sound effects / music. |
| Ctrl + D | Self-destruct the active leader with Chest V2 or V3. |

### Menus and audio

| Input | Action |
| --- | --- |
| F1 / F2 / F3 / F4 / F5 in the main menu | New Game / Continue Game / Load and Save / Settings / Quit. Continue requires a valid checkpoint. |
| Esc / highlighted menu letter | Return to the parent screen / activate the labelled option. Esc from squad preparation returns to the world map. |
| Left / Right in a briefing or on the world map | Read the previous or next briefing page / select the previous or next available region. |
| Up / Down on the world map | Raise or lower tax in a controlled region by one point. Ctrl + Up/Down or Page Up/Page Down changes it by ten points. |
| Up / Down in research | Increase or decrease funding when those controls are available. |
| Enter / Esc in the name and logo panels | Accept the edit / return without applying it. In text fields use Left, Right, Home, End, Backspace and Delete to edit. |
| Any key during a skippable sequence | Skip the current sequence or advance past a wait-for-key screen. |
| F9 / F10 | Toggle music / sound effects when the screen accepts audio shortcuts. |
| Numeric keypad + / − | Raise or lower sound volume. Hold Shift to change music volume. |

## Original game data

You need your own original Syndicate game data. The GOG edition of
Syndicate Plus is supported as a source of the base game's data.
Original game assets are not included in this repository.

Use the SYNDICAT/DATA directory from your installation. This stage has
been checked for startup and audio with GOG data; the full campaign and
American Revolt are not yet verified.

## Authorship and AI assistance

OpenSynd is created and led by **DrUiD / HaCra**. Its creative
direction, scope and development decisions are mine.

The project is developed with AI assistance for programming, analysis
and other development tasks. AI is a supporting tool: I retain full
control and decision-making authority over the project, including what
is implemented and accepted. Responsibility for its direction and
published changes remains with me.

OpenSynd builds on the work of the FreeSynd team and its contributors.
Their authorship and copyright notices are preserved in [AUTHORS](AUTHORS)
and the source headers.

## Download and run on Windows

- The [public Windows release](https://github.com/DrUiD-of-HaCra/OpenSynd/releases/tag/v0.9.5)
  is still 0.9.5. For Stage 8, use the local review ZIP or build from source.
- Extract the whole ZIP to a writable folder, for example `C:\Games\OpenSynd-0.9.6`.
- Requires Windows 10/11 x64 and the latest
  [Microsoft Visual C++ x64 Redistributable](https://aka.ms/vc14/vc_redist.x64.exe).
- Edit `freesynd.ini` in the extracted folder. Set `data_dir` to the full path of
  your original game's `SYNDICAT\DATA` directory, without quotation marks.
  For example: `data_dir = C:\Games\Syndicate Plus\SYNDICAT\DATA`.
- Leave `freesynd_data_dir` empty, then run **Start-OpenSynd.cmd**.
- Settings stay in `user/user.conf`; campaign checkpoints stay in `user/save/`.
  Keep that folder when upgrading. Do not extract updates over your existing profile.
- The supplied profile skips the inherited checksum check for compatibility with GOG
  data. Original game files are still required and are not included.

The ZIP contains the Release executable, runtime libraries, engine assets and
licenses. No compiler is needed. This is an early development release for testing;
Linux, macOS, the full campaign and American Revolt have not been fully verified.

## Build and run on Windows

Requirements: Visual Studio with Desktop development with C++, a Windows
SDK, the CMake tools for Windows component, and Python 3 on PATH.
The build script installs Conan into a local environment and downloads
the required dependencies. An Internet connection is needed on first build.

```powershell
.\build.ps1
.\run.ps1 -GameData "C:\Games\Syndicate Plus\SYNDICAT\DATA" -SkipDataCheck
```

Replace the example path with your installation. `-SkipDataCheck` bypasses
the inherited data checksum check, which can reject GOG files. It does
not remove the requirement for original game data or verify every mission.

The executable is `build/windows-x64-release/game/opensynd.exe`.
Settings and saves for the default review profile are kept in
`build/playtest-profiles/review/`. Use `-Profile another_name` with run.ps1
to start a separate test profile without deleting existing saves.
The existing `freesynd.ini` and user/save configuration names are retained.
For a Debug build, pass `-Configuration Debug` to both scripts.
To build and run the automated tests, use `.\build.ps1 -Test`.
Linux and macOS have not been tested for this snapshot.

## Version numbering

OpenSynd starts at **0.9.1**, continuing from the FreeSynd **0.9** base.
Subsequent OpenSynd versions will be **0.9.2**, **0.9.3**, and so on.
The version is set in the root `CMakeLists.txt`; the window title and
startup banner use that value.

## License and credits

OpenSynd retains the FreeSynd GPL license; see [COPYING](COPYING) and the
individual source headers for the applicable terms. Third-party components
retain their own licenses and notices.

Additional inherited credits include Tomasz Lis for preliminary level-file
work, Paul Chavent for libsyndicate, and Richard J. Wagner for ConfigFile.
The FreeSynd base also uses UTF8-CPP, EventManager, CRC++, CLI11, SDL2,
SDL2_image, SDL2_mixer, libpng and libADLMIDI.

The unchanged FreeSynd 0.9 baseline is preserved under the Git tag
`upstream/freesynd-0.9`. Syndicate and its original assets belong to their
respective rights holders; OpenSynd is an independent fan project.
