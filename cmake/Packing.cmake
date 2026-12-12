#
#  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
#
#   Copyright (C) 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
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

set( CPACK_PACKAGE_NAME "OpenSynd" )
set( CPACK_PACKAGE_VENDOR "DrUiD / HaCra" )
set( CPACK_PACKAGE_DESCRIPTION_SUMMARY "OpenSynd, based on FreeSynd 0.9" )
set( CPACK_PACKAGE_DESCRIPTION "Requires your own original Syndicate game data." )
set( CPACK_PACKAGE_CHECKSUM SHA256 )
set( CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/COPYING" )
set( CPACK_RESOURCE_FILE_README "${CMAKE_SOURCE_DIR}/game/readme.txt" )
set( CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/PackageOutput" )
set( CPACK_GENERATOR ZIP )
include( CPack )
