# OpenSynd

## Contents

- [About](#about)
- [Motivation](#motivation)
- [Changes in stage 2](#changes-in-stage-2)
- [Original game data](#original-game-data)
- [Authorship and AI assistance](#authorship-and-ai-assistance)
- [Build and run on Windows](#build-and-run-on-windows)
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

## Changes in stage 2

- OpenSynd name and project identity, continuing from FreeSynd 0.9.
- Windows x64 build and scripts for building and launching the game.
- Fixes for loading VOC audio.
- Support for original Syndicate data from the GOG edition of Syndicate Plus;
  startup and audio have been checked with that data.

This is an early development snapshot. Further gameplay and visual changes
will follow in later stages.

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
The existing `freesynd.ini` and user/save configuration names are retained.
For a Debug build, pass `-Configuration Debug` to both scripts.
To build and run the automated tests, use `.\build.ps1 -Test`.
Linux and macOS have not been tested for this snapshot.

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
