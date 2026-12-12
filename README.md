# OpenSynd

**Version 0.9.1** · A FreeSynd 0.9 continuation by **hacra**

[About](#about) · [Original game data](#original-game-data) · [Build and run](#build-and-run-on-windows) · [Credits](#license-and-credits)

## Contents

- [About](#about)
- [Motivation](#motivation)
- [Current stage](#current-stage)
- [Original game data](#original-game-data)
- [Authorship and AI assistance](#authorship-and-ai-assistance)
- [Build and run on Windows](#build-and-run-on-windows)
- [Version numbering](#version-numbering)
- [License and credits](#license-and-credits)

## About

OpenSynd is a free, open-source reimagining of the classic Bullfrog game
Syndicate, built on FreeSynd 0.9 and developed by DrUiD-of-HaCra / hacra.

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

Development is being published in stages. This snapshot establishes
campaign checkpoints, New Game / Continue Game, three autosave slots,
and basic display/audio settings. It is a local review candidate for stage 3.
Continue returns a pre-mission save to squad preparation; Accept saves your
new equipment before loading the mission. Post-mission saves return to the
world map. These saves preserve campaign checkpoints, not live mission state.
Use APPLY in Settings to apply display changes without restarting the game.
Selections are saved when changed; audio levels apply immediately.
Settings offers INTEGER or SCALE TO FIT scaling. Both preserve aspect ratio;
SCALE TO FIT also allows fractional scaling to fill the available area.
The saved window multiplier applies only to INTEGER mode.
Further gameplay and visual changes will follow in later imports.
This is an early development snapshot, not a finished release.

## Original game data

You need your own original Syndicate game data. The GOG edition of
Syndicate Plus is supported as a source of the base game's data.
Original game assets are not included in this repository.

Use the SYNDICAT/DATA directory from your installation. This stage has
been checked for startup and audio with GOG data; the full campaign and
American Revolt are not yet verified.

## Authorship and AI assistance

OpenSynd is created and led by **DrUiD-of-HaCra / hacra**. Its creative
direction, scope and development decisions are mine.

The project is developed with AI assistance for programming, analysis
and other development tasks. AI is a supporting tool: I retain full
control and decision-making authority over the project, including what
is implemented and accepted. Responsibility for its direction and
published changes remains with me.

OpenSynd builds on the work of the FreeSynd team and its contributors.
Their authorship and copyright notices are preserved in [AUTHORS](AUTHORS)
and the source headers.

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
