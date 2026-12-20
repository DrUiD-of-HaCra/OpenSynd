#
#  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
#
#   Copyright (C) 2023-2025  Benoit Blancard <benblan@users.sourceforge.net>
#
#   This program is free software: you can redistribute it and/or
#  modify it under the terms of the GNU General Public License as 
#  published by the Free Software Foundation, either version 3 of the
#  License, or (at your option) any later version.
#
#   This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of 
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
#  See the GNU General Public License for more details.
#
#   You should have received a copy of the GNU General Public License
#  along with this program. If not, see <https://www.gnu.org/licenses/>. 
# 

# Note that headers are optional, and do not affect add_library, but they will not
# show up in IDEs unless they are listed in add_library.

set(HEADER_LIST
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/enginecommon.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/base_app.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/frame_limiter.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/appcontext.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/config.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/system/system.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/cp437.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/dirtylist.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/font.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/fontmanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/logomanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/sprite.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/spritemanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/animationloader.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/animationmanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/tile.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/tilemanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/fstexture.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/gfx/animationplayer.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/sound/audio.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/sound/musicmanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/sound/sound.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/sound/soundmanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/io/keys.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/io/resources.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/menus/menu.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/menus/menumanager.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/menus/widget.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/menus/fliplayer.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/menus/flimenu.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/menus/logoutmenu.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/events/event.h"
    "${PROJECT_SOURCE_DIR}/engine/include/fs-engine/events/default_events.h"
    )

set(SOURCE_LIST
    "${PROJECT_SOURCE_DIR}/engine/src/base_app.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/appcontext.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/system/system.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/dirtylist.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/font.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/fontmanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/sprite.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/spritemanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/animationloader.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/animationmanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/animationplayer.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/logomanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/tile.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/tilemanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/gfx/weatherpalettes.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/sound/audio.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/sound/musicmanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/sound/soundmanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/menus/menu.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/menus/menumanager.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/menus/widget.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/menus/fliplayer.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/menus/flimenu.cpp"
    "${PROJECT_SOURCE_DIR}/engine/src/menus/logoutmenu.cpp"
    )


find_package (PNG REQUIRED)
find_package (CLI11 REQUIRED)
find_package (utf8cpp REQUIRED)

# This is the main library for this directory
add_library( fs_engine ${SOURCE_LIST} ${HEADER_LIST} src/sound/voc.cpp )
add_library(Freesynd::Engine ALIAS fs_engine)

# We need this directory, and users of our library will need it too
target_include_directories(fs_engine PUBLIC include)

target_link_libraries(fs_engine PRIVATE freesynd_warnings Freesynd::Utils PNG::PNG CLI11::CLI11 utf8cpp)
target_link_libraries(fs_engine INTERFACE CLI11::CLI11 utf8cpp)

# The USE_SYSTEM_SDL option enables the creation of the fs_engine_sdl
# library. If not on, there will be an error as there is not other implementation
option(USE_SYSTEM_SDL "Use SDL Library" ON)

if (USE_SYSTEM_SDL)
    target_compile_definitions(fs_engine PRIVATE "SYSTEM_SDL")

    # Find the SDL2 library
    find_package (SDL2 REQUIRED)
    if (NOT SDL2_FOUND)
        message (FATAL_ERROR "Unable to locate SDL2 Library")
    endif ()

    find_package (SDL2_image)
    if (NOT SDL2_IMAGE_FOUND)
        message (FATAL_ERROR "Unable to locate SDL2_image")
    endif ()

    add_library(fs_engine_sdl STATIC
        "${PROJECT_SOURCE_DIR}/engine/src/system/sdl/system_sdl.cpp"
        "${PROJECT_SOURCE_DIR}/engine/src/system/sdl/debug_overlay.cpp"
        "${PROJECT_SOURCE_DIR}/engine/src/system/sdl/fstexture_sdl.cpp"

        "${PROJECT_SOURCE_DIR}/engine/src/system/sdl/system_sdl.h"
        "${PROJECT_SOURCE_DIR}/engine/src/system/sdl/debug_overlay.h"
        "${PROJECT_SOURCE_DIR}/engine/src/system/sdl/fstexture_sdl.h"
                )
    add_library(Freesynd::Engine::Sdl ALIAS fs_engine_sdl)

    target_include_directories(fs_engine_sdl PUBLIC src/system)
    target_include_directories( fs_engine_sdl PRIVATE include "${CMAKE_BINARY_DIR}/generated" )

    target_link_libraries(fs_engine_sdl PUBLIC SDL2::Main SDL2::Image Freesynd::Utils)
    target_link_libraries(fs_engine_sdl PRIVATE freesynd_warnings utf8cpp)

    target_link_libraries(fs_engine PRIVATE Freesynd::Engine::Sdl)
endif()

# The USE_SDL_MIXER option enables the creation of the fs_engine_sdlmixer
# library. If not on, there will be the default Audio implementation
option(USE_SDL_MIXER "Use SDL Mixer library" ON)

if (USE_SDL_MIXER)

    find_package (SDL2_mixer REQUIRED)

    add_subdirectory(extern)

    add_library(fs_engine_sdlmixer STATIC
        "${PROJECT_SOURCE_DIR}/engine/src/sound/mixer/sdlmixeraudio.cpp"
        "${PROJECT_SOURCE_DIR}/engine/src/sound/mixer/sdlmixersound.cpp"

        "${PROJECT_SOURCE_DIR}/engine/src/sound/mixer/sdlmixeraudio.h"
        "${PROJECT_SOURCE_DIR}/engine/src/sound/mixer/sdlmixersound.h"
                )
    add_library(Freesynd::Engine::SdlMixer ALIAS fs_engine_sdlmixer)

    target_include_directories(fs_engine_sdlmixer PUBLIC src/sound)
    target_include_directories(fs_engine_sdlmixer PRIVATE include)
    target_link_libraries(fs_engine_sdlmixer PRIVATE freesynd_warnings Freesynd::Utils SDL2::Main SDL2::Mixer ADLMIDI)

    target_compile_definitions(fs_engine_sdl PRIVATE "HAVE_SDL_MIXER")

    target_link_libraries(fs_engine_sdl PUBLIC Freesynd::Engine::SdlMixer)
endif()


# IDEs should put the headers in a nice place
source_group(
  TREE "${PROJECT_SOURCE_DIR}/engine/include"
  FILES ${HEADER_LIST})

if(BUILD_TESTING)
  add_subdirectory(test)
endif()
