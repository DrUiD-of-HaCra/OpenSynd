#include <catch2/catch_test_macros.hpp>
#include "fs-kernel/model/map.h"
#include "fs-kernel/mgr/mapmanager.h"
#include "fs-engine/gfx/tilemanager.h"
#include <vector>
#include "fs-kernel/model/mission.h"
#include "fs-kernel/mgr/missionmanager.h"
#include "fs-utils/io/file.h"
#include <filesystem>
#include <fstream>
#include <cstddef>

TEST_CASE( "DOS objective layout preserves eight preceding dword states", "[kernel][P81]" )
{
    REQUIRE( sizeof( LevelData::MapInfos ) == 10 );
    REQUIRE( sizeof( LevelData::Objectives ) == 14 );
    REQUIRE( offsetof( LevelData::Objectives, type ) == 4 );
    REQUIRE( offsetof( LevelData::LevelDataAll, objectives ) == 113970 );
    REQUIRE( offsetof( LevelData::LevelDataAll, u11 ) == 114082 );
    REQUIRE( sizeof( LevelData::LevelDataAll ) == 116010 );
    LevelData::LevelDataAll data{ };
    data.objectives[7].status[3] = 0x12;
    data.objectives[7].type[0] = 3;
    const auto* raw = reinterpret_cast<const uint8_t*>( &data );
    REQUIRE( raw[114071] == 0x12 );
    REQUIRE( raw[114072] == 3 );
}

class InvalidNavigationMission : public fs_knl::Mission
{
public:

    // Set up a mission with invalid navigation data.
    InvalidNavigationMission( ) : Mission( LevelData::MapInfos{ }, nullptr )
    {
        mmax_x_ = 0;
        mmax_y_ = 1;
        mmax_z_ = 1;
    }
};
TEST_CASE( "Navigation refuses invalid dimensions without publishing buffers", "[C06]" )
{
    InvalidNavigationMission mission;
    REQUIRE_FALSE( mission.setSurfaces( ) );
    REQUIRE( mission.mtsurfaces_ == nullptr );
    REQUIRE( mission.mdpoints_ == nullptr );
    REQUIRE( mission.mdpoints_cp_ == nullptr );
}

TEST_CASE( "Mission import rejects truncation before each fixed data block", "[C02]" )
{
    const auto folder = std::filesystem::path( FS_TEST_ARTIFACTS ) / "mission-input";
    std::filesystem::create_directories( folder );
    fs_utl::File::setOriginalDataFolder( folder.string( ) );
    fs_eng::TileManager tiles;
    fs_knl::MissionManager missions( &tiles );
    for ( size_t size : { 0u, 5u, 32773u, 32775u, 56327u, 59015u, 71015u, 89447u, 97127u, 113511u, 113959u,
                          113973u, 114057u, 116009u } )
    {
        std::ofstream file( folder / "game01.dat", std::ios::binary | std::ios::trunc );
        const std::string bytes( size, '\0' );
        file.write( bytes.data( ), static_cast<std::streamsize>( bytes.size( ) ) );
        file.close( );
        REQUIRE( missions.loadMission( 1, 1 ) == nullptr );
        REQUIRE( missions.mission( ) == nullptr );
    }
}

TEST_CASE( "Map importer validates dimensions, lookup and column extent", "[C02]" )
{
    fs_eng::TileManager tiles;
    fs_knl::Map map( &tiles, 1 );
    std::vector<uint8_t> data( 17, 0 );
    data[0] = data[4] = data[8] = 1;
    data[12] = 4;
    for ( size_t size = 0; size < data.size( ); ++size )
    {
        REQUIRE_FALSE( map.loadMap( data.data( ), size ) );
    }
    REQUIRE( map.loadMap( data.data( ), data.size( ) ) );
    REQUIRE( map.maxX( ) == 1 );
    REQUIRE( map.maxZ( ) == 2 );
    data[12] = 255;
    REQUIRE_FALSE( map.loadMap( data.data( ), data.size( ) ) );
    data[0] = 0;
    REQUIRE_FALSE( map.loadMap( data.data( ), data.size( ) ) );
}

class SparseMaps : public fs_knl::MapManager
{
public:

    // Set up the sparse map fixture.
    SparseMaps( fs_eng::TileManager* tiles ) : MapManager( tiles )
    {
        maps_.emplace( -1, new fs_knl::Map( tiles, 39 ) );
        maps_.emplace( 1000000000, new fs_knl::Map( tiles, 91 ) );
    }
};
TEST_CASE( "Sparse map cache destruction visits actual keys", "[C11]" )
{
    fs_eng::TileManager tiles;
    SparseMaps maps( &tiles );
}
