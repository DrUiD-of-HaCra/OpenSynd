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

# Keep attribution with installed builds; the game installs its plain-text README.
install( FILES "${CMAKE_SOURCE_DIR}/AUTHORS"
    "${CMAKE_SOURCE_DIR}/COPYING" DESTINATION . )

if ( APPLE )
    set( MACOS_ASSETS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/icon/sword.icns" PARENT_SCOPE )
elseif ( WIN32 )
    install( FILES windows/Start-OpenSynd.cmd DESTINATION . )
    install( FILES windows/user.conf DESTINATION user )
    install( DIRECTORY licenses/ DESTINATION licenses )
    foreach ( dependency sdl2 SDL2_image SDL2_mixer )
        install( DIRECTORY "${CMAKE_SOURCE_DIR}/extern/${dependency}/lib/${FREESYND_ARCH}/"
            DESTINATION . FILES_MATCHING PATTERN "*.dll" )
    endforeach ( )
    install( FILES "${CMAKE_SOURCE_DIR}/extern/SDL2_image/LICENSE.txt"
        DESTINATION licenses RENAME SDL2_image-LICENSE.txt )
    install( FILES "${CMAKE_SOURCE_DIR}/extern/SDL2_mixer/LICENSE.txt"
        DESTINATION licenses RENAME SDL2_mixer-LICENSE.txt )
    install( FILES "${CMAKE_SOURCE_DIR}/extern/SDL2_mixer/lib/x86/LICENSE.ogg-vorbis.txt"
        DESTINATION licenses )
endif ( )
