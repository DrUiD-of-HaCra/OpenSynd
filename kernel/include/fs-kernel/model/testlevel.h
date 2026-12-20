#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>
#include "fs-kernel/model/position.h"

namespace fs_knl
{
class Mission;
struct TestLevelWeapon
{
    int type = 1;
    int ammo = -1;
    bool selected = false;
    WorldPoint position{ };
};
struct TestLevelPed
{
    int id = 0;
    int slot = -1;
    int health = 16;
    int maxHealth = 16;
    int direction = 128;
    int owner = -1; // Persuasion owner ID, or -1.
    WorldPoint position{ };
    std::array<int, 9> ipa{ 50, 50, 50, 50, 50, 50, 50, 50, 50 };
    std::array<int, 6> mods{ -1, -1, -1, -1, -1, -1 };
    std::vector<TestLevelWeapon> weapons;
};
// A scenario snapshot, deliberately separate from campaign saves and runtime actions.
struct TestLevelScene
{
    int width = 96;
    int height = 96;
    int depth = 4;
    int palette = 1;
    bool ai = false;
    bool resetZone = true;
    std::vector<uint8_t> tiles; // ((y * width + x) * depth + z)
    std::vector<TestLevelPed> peds;
    std::vector<TestLevelWeapon> groundWeapons;

    // Construct the default test scenario.
    static TestLevelScene defaults( uint8_t groundTile );

    // Collect mission objects and equipment into a test scenario.
    static TestLevelScene capture( Mission& mission );

    // Check scenario dimensions, positions and equipment before use.
    void validate( ) const;

    // Encode the scenario tiles in the mission map layout.
    std::vector<uint8_t> mapData( ) const;

    // Read a test scenario from disk.
    static TestLevelScene load( const std::filesystem::path& path );

    // Serialize the scenario for a subsequent test run.
    void save( const std::filesystem::path& path ) const;
};
}
