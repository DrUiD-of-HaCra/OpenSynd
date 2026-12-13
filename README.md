# OpenSynd

**Version 0.9.2** · A FreeSynd 0.9 continuation developed by **DrUiD / HaCra**

[About](#about) · [Original game data](#original-game-data) · [Build and run](#build-and-run-on-windows) · [Credits](#license-and-credits)

## Contents

- [About](#about)
- [Motivation](#motivation)
- [Current stage](#current-stage)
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

Stage 4 (0.9.2) is a local review build. Work on OpenSynd began in September.
These stages reveal changes already developed for the project.

- Use the mouse wheel over the map to zoom from 0.5x to 2x around the pointer.
  Home returns to 1x. The squad panel and minimap keep their size.
- Press F to center the view on the selected agents.
- Space pauses without an overlay. P pauses with the pause panel. Camera zoom,
  centering and drag selection work while paused. Resume to give movement orders.
- Drag with the left mouse button to select agents. Ctrl-drag adds to the selection.
- Minimap orders use the position within the clicked tile and center the squad's
  formation around that point. On open ground each agent follows a separate offset
  along the route. Narrow passages and stairs use the pathfinder's waypoints.

The public Windows download below is stage 3 (0.9.1). Build the review branch
from source to try stage 4.

Stage 3 changes included in this build:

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
Further gameplay and visual changes will follow in later imports.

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

- Download **OpenSynd-0.9.1-Windows-x64.zip** from the
  [0.9.1 release](https://github.com/DrUiD-of-HaCra/OpenSynd/releases/tag/v0.9.1).
- Extract the whole ZIP to a writable folder, for example `C:\Games\OpenSynd-0.9.1`.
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
