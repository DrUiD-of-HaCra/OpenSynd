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
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/mod.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/modowner.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/position.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/path.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/pathsurfaces.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/leveldata.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/agent.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/ipastim.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/mapobject.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/missionbriefing.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/research.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/sfxobject.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/shot.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/static.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/damage.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/map.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/mission.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/objectivedesc.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/ped.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/train.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/vehicle.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/squad.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/time.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/weapon.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/model/weaponholder.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/ia/actions.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/ia/behaviour.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/agentmanager.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/pedmanager.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/mapmanager.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/modmanager.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/researchmanager.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/weaponmanager.h"
    "${PROJECT_SOURCE_DIR}/kernel/include/fs-kernel/mgr/missionmanager.h"
    )

set(SOURCE_LIST
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/testlevel.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/testlevel.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/agent.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/ipastim.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/mod.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/map.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/mapobject.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/missionbriefing.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/mission.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/objectivedesc.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/ped.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/pedactions.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/pedpathfinding.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/research.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/static.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/sfxobject.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/shot.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/squad.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/time.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/train.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/vehicle.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/weapon.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/model/weaponholder.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/ia/actions.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/ia/behaviour.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/agentmanager.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/pedmanager.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/mapmanager.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/modmanager.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/researchmanager.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/weaponmanager.cpp"
    "${PROJECT_SOURCE_DIR}/kernel/src/mgr/missionmanager.cpp"
    )

# Make an automatic library - will be static or dynamic based on user setting
add_library(fs_kernel ${SOURCE_LIST} ${HEADER_LIST})
add_library(Freesynd::Kernel ALIAS fs_kernel)

# We need this directory, and users of our library will need it too
target_include_directories(fs_kernel PUBLIC include)

target_link_libraries(fs_kernel PRIVATE freesynd_warnings Freesynd::Utils Freesynd::Engine )

# IDEs should put the headers in a nice place
source_group(
  TREE "${PROJECT_SOURCE_DIR}/kernel/include"
  FILES ${HEADER_LIST})

if(BUILD_TESTING)
    add_subdirectory(test)
endif()

