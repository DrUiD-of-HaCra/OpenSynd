#include "fs-kernel/model/testlevel.h"
#include "fs-kernel/model/mission.h"
#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/squad.h"
#include "fs-utils/io/file.h"
#include <algorithm>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>

namespace fs_knl
{
namespace
{

// Reject an invalid test scenario field.
void require( bool ok, const char* message )
{
    if ( !ok )
    {
        throw std::runtime_error( message );
    }
}

// Write the scenario's 32-bit field in little-endian order.
void write32( uint8_t* bytes, uint32_t value )
{
    for ( int i = 0; i < 4; ++i )
    {
        bytes[i] = static_cast<uint8_t>( value >> (i*8) );
    }
}

// Transfer the three coordinates of a world point through the scenario stream.
void point( std::ostream& out, const WorldPoint& p )
{
    out << p.x << ' ' << p.y << ' ' << p.z << ' ';
}

// Transfer the three coordinates of a world point through the scenario stream.
void point( std::istream& in, WorldPoint& p )
{
    in >> p.x >> p.y >> p.z;
}

// Transfer a weapon record through the scenario stream.
void weapon( std::ostream& out, const TestLevelWeapon& w )
{
    out << w.type << ' ' << w.ammo << ' ' << w.selected << ' ';
    point( out, w.position );
    out << '\n';
}

// Transfer a weapon record through the scenario stream.
void weapon( std::istream& in, TestLevelWeapon& w )
{
    in >> w.type >> w.ammo >> w.selected;
    point( in, w.position );
}

// Record the weapon type and ammunition for the test scenario.
TestLevelWeapon captureWeapon( WeaponInstance* w )
{
    TestLevelWeapon result;
    result.type = w->getClass( )->getType( );
    result.ammo = w->ammoRemaining( );
    result.position = WorldPoint( w->position( ) );
    return result;
}
}

// Construct the default test scenario.
TestLevelScene TestLevelScene::defaults( uint8_t groundTile )
{
    TestLevelScene scene;
    scene.tiles.resize( scene.width * scene.height * scene.depth, 0 );
    auto tile = [&]( int x, int y, int z, int id )
    {
        scene.tiles[(y * scene.width + x) * scene.depth + z] = static_cast<uint8_t>( id );
    };
    for ( int y = 0; y < scene.height; ++y )
    {
        for ( int x = 0; x < scene.width; ++x )
        {
            tile( x, y, 0, groundTile );
        }
    }
    // Four spacious galleries, 64 IDs each, around the central plaza.
    for ( int id = 0; id < 256; ++id )
    {
        const int column = (id%64) % 16;
        const int row = (id%64) / 16;
        switch ( id / 64 )
        {
            case 0:
                tile( 4 + 3 * column, 4 + 3 * row, 1, id );
                break;
            case 1:
                tile( 80 + 3 * row, 4 + 3 * column, 1, id );
                break;
            case 2:
                tile( 32 + 3 * column, 80 + 3 * row, 1, id );
                break;
            case 3:
                tile( 4 + 3 * row, 32 + 3 * column, 1, id );
                break;
        }
    }
    for ( int id = 0; id < 12; ++id )
    {
        TestLevelPed ped;
        ped.id = id < 4 ? id : id + 4;
        ped.slot = id < 4 ? id : -1;
        ped.position.x = (id < 4 ? 44 + id % 2 * 2 : 48 + (id-4) % 4 * 2) * 256 + 128;
        ped.position.y = (id < 4 ? 46 + id / 2 * 2 : 44 + (id-4) / 4 * 4) * 256 + 128;
        ped.position.z = 128;
        // Keep the starting load below unmodified agents' carrying capacity.
        // Heavy weapons remain available on the separate rack.
        const std::vector<int> arsenal = id < 4 ? std::vector<int>{ 1, 3 } : std::vector<int>{ 1 };
        for ( int type : arsenal )
        {
            ped.weapons.push_back( { type, -1, type == 1, { } } );
        }
        scene.peds.push_back( ped );
    }
    // A separate rack makes every weapon available without changing the campaign.
    for ( int type = 1; type <= 14; ++type )
    {
        TestLevelWeapon w;
        w.type = type;
        w.position.x = (35+type) * 256 + 128;
        w.position.y = 56 * 256 + 128;
        w.position.z = 128;
        scene.groundWeapons.push_back( w );
    }
    return scene;
}

// Check scenario dimensions, positions and equipment before use.
void TestLevelScene::validate( ) const
{
    require( width >= 64 && width <= 128 && height >= 64 && height <= 128 && depth >= 3 && depth <= 8,
             "Invalid test-level dimensions" );
    require( palette >= 1 && palette <= 5, "Invalid test-level palette" );
    require( tiles.size( ) == static_cast<size_t>( width * height * depth ), "Invalid tile count" );
    require( peds.size( ) >= 4 && peds.size( ) <= 128 && groundWeapons.size( ) <= 1024,
             "Invalid entity count" );
    auto validPoint = [&]( const WorldPoint& p )
    {
        return p.x >= 0 && p.x < width * 256 && p.y >= 0 && p.y < height * 256 && p.z >= 0 &&
               p.z < depth * 128;
    };
    auto validWeapon = []( const TestLevelWeapon& w )
    {
        return w.type >= 1 && w.type <= 14 && w.ammo >= -1 && w.ammo <= 100000;
    };
    std::set<int> ids;
    std::set<int> slots;
    int livingAgents = 0;
    for ( size_t i = 0; i < peds.size( ); ++i )
    {
        require( i < 4 ? peds[i].slot == static_cast<int>( i ) && peds[i].id == static_cast<int>( i )
                       : peds[i].slot == -1,
                 "Squad must occupy the first four records with IDs 0..3" );
    }
    for ( const auto& p : peds )
    {
        require( p.id >= 0 && p.id <= 65535 && ids.insert( p.id ).second, "Invalid or duplicate ped ID" );
        require( p.slot >= -1 && p.slot <= 3 && (p.slot < 0 || slots.insert( p.slot ).second),
                 "Invalid or duplicate squad slot" );
        require( p.maxHealth > 0 && p.maxHealth <= 10000 && p.health >= -1 && p.health <= p.maxHealth &&
                     validPoint( p.position ),
                 "Invalid ped health or position" );
        require( p.direction >= 0 && p.direction <= 255 && p.weapons.size( ) <= 8,
                 "Invalid direction or inventory" );
        int selected = 0;
        for ( const auto& w : p.weapons )
        {
            require( validWeapon( w ), "Invalid inventory weapon" );
            selected += w.selected;
        }
        require( selected <= 1, "Multiple selected weapons" );
        for ( int value : p.ipa )
        {
            require( value >= 0 && value <= 100, "Invalid IPA value" );
        }
        for ( int value : p.mods )
        {
            require( value >= -1 && value <= 2, "Invalid mod version" );
        }
        if ( p.slot >= 0 && p.health > 0 )
        {
            ++livingAgents;
        }
    }
    require( slots.size( ) == 4 && livingAgents > 0,
             "Test scene requires four squad slots and a living agent" );
    for ( const auto& p : peds )
    {
        if ( p.owner >= 0 )
        {
            require( p.slot < 0 && p.owner != p.id, "Invalid persuasion owner" );
            require( std::any_of( peds.begin( ), peds.end( ),
                                  [&]( const auto& q )
                                  {
                                      return q.id == p.owner && q.slot >= 0 && q.health > 0;
                                  } ),
                     "Missing persuasion owner" );
        }
    }
    for ( const auto& w : groundWeapons )
    {
        require( validWeapon( w ) && validPoint( w.position ) && !w.selected, "Invalid ground weapon" );
    }
}

// Encode the scenario tiles in the mission map layout.
std::vector<uint8_t> TestLevelScene::mapData( ) const
{
    validate( );
    const size_t columns = width * height;
    std::vector<uint8_t> bytes( 12 + columns * 4 + tiles.size( ) );
    write32( bytes.data( ), width );
    write32( bytes.data( ) + 4, height );
    write32( bytes.data( ) + 8, depth );
    for ( size_t i = 0; i < columns; ++i )
    {
        write32( bytes.data( ) + 12 + i * 4, static_cast<uint32_t>( columns * 4 + i * depth ) );
    }
    std::copy( tiles.begin( ), tiles.end( ), bytes.begin( ) + 12 + columns * 4 );
    return bytes;
}

// Read a test scenario from disk.
TestLevelScene TestLevelScene::load( const std::filesystem::path& path )
{
    require( std::filesystem::file_size( path ) <= 4 * 1024 * 1024, "Test-level file is too large" );
    std::ifstream in( path );
    require( in.good( ), "Cannot open test-level save" );
    std::string magic;
    int version = 0;
    TestLevelScene scene;
    in >> magic >> version;
    require( magic == "FREESYND_TEST_LEVEL" && version == 1, "Unsupported test-level save" );
    in >> scene.width >> scene.height >> scene.depth >> scene.palette >> scene.ai >> scene.resetZone;
    require( scene.width >= 64 && scene.width <= 128 && scene.height >= 64 && scene.height <= 128 &&
                 scene.depth >= 3 && scene.depth <= 8,
             "Invalid test-level dimensions" );
    scene.tiles.resize( scene.width * scene.height * scene.depth );
    for ( auto& tile : scene.tiles )
    {
        int id = -1;
        in >> id;
        require( in.good( ) && id >= 0 && id < 256, "Invalid or missing tile" );
        tile = static_cast<uint8_t>( id );
    }
    size_t count = 0;
    in >> count;
    require( in.good( ) && count >= 4 && count <= 128, "Invalid ped count" );
    scene.peds.resize( count );
    for ( auto& p : scene.peds )
    {
        in >> p.id >> p.slot >> p.health >> p.maxHealth >> p.direction >> p.owner;
        point( in, p.position );
        for ( int& value : p.ipa )
        {
            in >> value;
        }
        for ( int& value : p.mods )
        {
            in >> value;
        }
        size_t weapons = 0;
        in >> weapons;
        require( in.good( ) && weapons <= 8, "Invalid inventory count" );
        p.weapons.resize( weapons );
        for ( auto& w : p.weapons )
        {
            weapon( in, w );
        }
    }
    in >> count;
    require( in.good( ) && count <= 1024, "Invalid ground weapon count" );
    scene.groundWeapons.resize( count );
    for ( auto& w : scene.groundWeapons )
    {
        weapon( in, w );
    }
    require( !in.fail( ), "Truncated test-level save" );
    in >> std::ws;
    require( in.eof( ), "Unexpected data after test-level save" );
    scene.validate( );
    return scene;
}

// Serialize the scenario for a subsequent test run.
void TestLevelScene::save( const std::filesystem::path& path ) const
{
    validate( );
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream out( temporary, std::ios::trunc );
    require( out.good( ), "Cannot create test-level save" );
    out << "FREESYND_TEST_LEVEL 1\n"
        << width << ' ' << height << ' ' << depth << ' ' << palette << ' ' << ai << ' ' << resetZone << '\n';
    for ( size_t i = 0; i < tiles.size( ); ++i )
    {
        out << static_cast<int>( tiles[i] ) << ((i+1) % 32 ? ' ' : '\n');
    }
    out << '\n' << peds.size( ) << '\n';
    for ( const auto& p : peds )
    {
        out << p.id << ' ' << p.slot << ' ' << p.health << ' ' << p.maxHealth << ' ' << p.direction << ' '
            << p.owner << ' ';
        point( out, p.position );
        for ( int value : p.ipa )
        {
            out << value << ' ';
        }
        for ( int value : p.mods )
        {
            out << value << ' ';
        }
        out << p.weapons.size( ) << '\n';
        for ( const auto& w : p.weapons )
        {
            weapon( out, w );
        }
    }
    out << groundWeapons.size( ) << '\n';
    for ( const auto& w : groundWeapons )
    {
        weapon( out, w );
    }
    out.flush( );
    require( out.good( ), "Cannot write test-level save" );
    out.close( );
    require( !out.fail( ), "Cannot close test-level save" );
    require( fs_utl::File::replaceFile( temporary.string( ), path.string( ) ),
             "Cannot replace test-level save" );
}

// Collect mission objects and equipment into a test scenario.
TestLevelScene TestLevelScene::capture( Mission& mission )
{
    require( mission.isTestLevel( ), "Not a test-level mission" );
    TestLevelScene scene;
    auto* map = mission.get_map( );
    scene.width = map->maxX( );
    scene.height = map->maxY( );
    scene.depth = map->maxZ( ) - 1;
    scene.palette = mission.sourcePaletteId( );
    scene.resetZone = mission.testResetZone;
    for ( int y = 0; y < scene.height; ++y )
    {
        for ( int x = 0; x < scene.width; ++x )
        {
            for ( int z = 0; z < scene.depth; ++z )
            {
                scene.tiles.push_back( static_cast<uint8_t>( map->tileAt( x, y, z ) ) );
            }
        }
    }
    for ( size_t i = 0; i < mission.numPeds( ); ++i )
    {
        auto* ped = mission.ped( i );
        TestLevelPed p;
        p.id = ped->id( );
        p.position = WorldPoint( ped->position( ) );
        p.health = ped->health( );
        p.maxHealth = ped->startHealth( );
        p.direction = ped->direction( );
        if ( ped->owner( ) )
        {
            p.owner = ped->owner( )->id( );
        }
        for ( int slot = 0; slot < 4; ++slot )
        {
            if ( mission.getSquad( )->member( slot ) == ped )
            {
                p.slot = slot;
            }
        }
        if ( p.slot < 0 && ped->behaviour( ).isEnabled( ) )
        {
            scene.ai = true;
        }
        IPAStim* stims[] = { &ped->intelligence( ), &ped->perception( ), &ped->adrenaline( ) };
        for ( int s = 0; s < 3; ++s )
        {
            p.ipa[s * 3] = stims[s]->amount( );
            p.ipa[s * 3 + 1] = stims[s]->dependency( );
            p.ipa[s * 3 + 2] = stims[s]->effect( );
        }
        for ( int slot = 0; slot < 6; ++slot )
        {
            if ( auto* mod = ped->slot( slot ) )
            {
                p.mods[slot] = mod->getVersion( );
            }
        }
        for ( size_t w = 0; w < ped->numWeapons( ); ++w )
        {
            auto item = captureWeapon( ped->weapon( w ) );
            item.selected = ped->selectedWeapon( ) == ped->weapon( w );
            p.weapons.push_back( item );
        }
        scene.peds.push_back( p );
    }
    for ( size_t i = 0; i < mission.numWeaponsOnGround( ); ++i )
    {
        scene.groundWeapons.push_back( captureWeapon( mission.weaponOnGround( i ) ) );
    }
    scene.validate( );
    return scene;
}
}
