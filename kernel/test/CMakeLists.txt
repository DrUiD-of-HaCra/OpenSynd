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

add_executable(test-kernel
    testleveltest.cpp
    testcase.cpp
    importtest.cpp
    mapobjecttest.cpp
    weaponholdertest.cpp
    squadtest.cpp
    vehicletest.cpp
    objectivedesctest.cpp
    pedtest.cpp
    pedactiontest.cpp
    researchtest.cpp
    squadcontroltest.cpp
    "${PROJECT_SOURCE_DIR}/game/menus/squadselection.cpp"
    combatmodeltest.cpp
    combattest.cpp
    missiontest.cpp
    timetest.cpp)

target_link_libraries(test-kernel PRIVATE Catch2::Catch2WithMain Freesynd::Kernel Freesynd::Utils Freesynd::Engine)
target_include_directories( test-kernel PRIVATE "${PROJECT_SOURCE_DIR}/game" )
target_compile_definitions( test-kernel PRIVATE
    FS_TEST_WEAPONS="${CMAKE_SOURCE_DIR}/data/ref/weapons.dat"
    FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts" )

# catch_discover_tests(test-kernel)
add_test(test-kernel test-kernel)
