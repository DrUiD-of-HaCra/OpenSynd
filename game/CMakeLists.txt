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

# Add this folder to the include directories.
include_directories (${CMAKE_CURRENT_SOURCE_DIR})

add_executable( light_capture ../tools/inspect_light_capture.cpp )
target_link_libraries( light_capture PRIVATE Freesynd::Engine Freesynd::Utils )
install( TARGETS light_capture DESTINATION . )

set (SOURCES
    core/testlevel.cpp
    menus/sessionreplay.cpp
	app.cpp
	core/gamesession.cpp
	core/gamecontroller.cpp
	freesynd.cpp
	menus/agentselectorrenderer.cpp
	menus/maprenderer.cpp
	menus/minimaprenderer.cpp
	menus/briefmenu.cpp
	menus/confmenu.cpp
	menus/debriefmenu.cpp
	menus/gameplaymenu.cpp
	menus/loadingmenu.cpp
	menus/loadsavemenu.cpp
	menus/mainmenu.cpp
	menus/mapmenu.cpp
	menus/gamemenufactory.cpp
	menus/researchmenu.cpp
	menus/selectmenu.cpp
	menus/squadselection.cpp
)

if (APPLE AND "${SDL_INCLUDE_DIR}" MATCHES ".framework")
	# When using the official SDL 1.2 framework for Mac,
	# you must link in an implementation of SDLmain.
	add_executable( light_capture ../tools/inspect_light_capture.cpp )
target_link_libraries( light_capture PRIVATE Freesynd::Engine Freesynd::Utils )
install( TARGETS light_capture DESTINATION . )

set (SOURCES
    core/testlevel.cpp
    menus/sessionreplay.cpp ${SOURCES} SDLMain.m)
endif()

set(HEADERS
	"${CMAKE_BINARY_DIR}/generated/version.h"
	app.h
	core/gamesession.h
	core/gamecontroller.h
	menus/agentselectorrenderer.h
	menus/maprenderer.h
	menus/minimaprenderer.h
	menus/briefmenu.h
	menus/confmenu.h
	menus/debriefmenu.h
	menus/gameplaymenu.h
	menus/loadingmenu.h
	menus/loadsavemenu.h
	menus/mainmenu.h
	menus/mapmenu.h
	menus/gamemenufactory.h
	menus/gamemenuid.h
	menus/researchmenu.h
	menus/selectmenu.h
	menus/squadselection.h
)

source_group(Menus REGULAR_EXPRESSION menus/*)
source_group(Core REGULAR_EXPRESSION core/*)

# When building for Mac, it will build as a Bundle
add_executable (opensynd MACOSX_BUNDLE ${SOURCES} ${HEADERS})
add_dependencies( opensynd light_capture )
target_include_directories(opensynd PRIVATE "${CMAKE_BINARY_DIR}/generated")
if(WIN32)
  file(GLOB FREESYND_RUNTIME_DLLS "${CMAKE_SOURCE_DIR}/extern/*/lib/${FREESYND_ARCH}/*.dll")
  add_custom_command(TARGET opensynd POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FREESYND_RUNTIME_DLLS} "$<TARGET_FILE_DIR:opensynd>" VERBATIM)
endif()

target_link_libraries (opensynd PRIVATE freesynd_warnings Freesynd::Utils Freesynd::Engine Freesynd::Kernel)

# This option enables the calculation of the frame per second counter and
# display
option(FS_TRACK_FPS "Track FPS" OFF)

if (FS_TRACK_FPS)
    target_compile_definitions(opensynd PRIVATE "FS_TRACK_FPS")
endif()

# We only define an install target if we're doing a release build.
if (APPLE)
    install (TARGETS opensynd BUNDLE DESTINATION .)

	set(MACOS_ASSETS "${MACOS_ASSETS_ICON}")
	target_sources(opensynd PUBLIC ${MACOS_ASSETS})

	# I use this custom command to copy the data folder under the Resources directy
	# I can't make it work using MACOSX_PACKAGE_LOCATION source property
	add_custom_command(TARGET opensynd POST_BUILD
  						COMMAND ${CMAKE_COMMAND} -E copy_directory
						"${CMAKE_SOURCE_DIR}/data"
						"$<TARGET_FILE_DIR:opensynd>/../Resources") 

	# Remove files from what has been copied
	add_custom_command(TARGET opensynd POST_BUILD
						COMMAND ${CMAKE_COMMAND} -E rm
					  "$<TARGET_FILE_DIR:opensynd>/../Resources/CMakeLists.txt"
					  "$<TARGET_FILE_DIR:opensynd>/../Resources/Freesynd.ini")
		
	# Override certain properties to make the opensynd
	# executable into an application bundle for OS X.
	set_target_properties (opensynd PROPERTIES
		OUTPUT_NAME "OpenSynd"
	#	MACOSX_BUNDLE true
		MACOSX_BUNDLE_BUNDLE_NAME "OpenSynd"
		MACOSX_BUNDLE_ICON_FILE "sword.icns"
		MACOSX_BUNDLE_GUI_IDENTIFIER "com.hacra.OpenSynd"
		MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
		MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
		MACOSX_BUNDLE_COPYRIGHT "© 2024 FreeSynd Team; OpenSynd modifications by DrUiD / HaCra"
		RESOURCE "${MACOS_ASSETS}"
	)
	
elseif (WIN32)
    install (TARGETS opensynd DESTINATION .)
else ()
    # We use the default installation directory
    install (TARGETS opensynd DESTINATION ${CMAKE_INSTALL_FULL_BINDIR})
endif ()



# Include the classic text README in installed packages.
install( FILES "${CMAKE_CURRENT_SOURCE_DIR}/readme.txt" DESTINATION . )

# Preserve the inherited build target for existing build integrations.
add_custom_target( freesynd DEPENDS opensynd )
