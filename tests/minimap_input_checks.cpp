#include "menus/minimaprenderer.h"
#include "menus/squadselection.h"
#include "fs-engine/appcontext.h"
#include "fs-engine/gfx/animationmanager.h"
#include "fs-kernel/model/ped.h"
#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace
{

// Report the regression failure when the condition is false.
void check( bool ok, const char* message )
{
    if ( !ok )
    {
        throw std::runtime_error( message );
    }
}
class MinimapProbe : public GamePlayMinimapRenderer
{
public:

    // Create a minimap with inspectable coordinate transforms.
    MinimapProbe( ) : GamePlayMinimapRenderer( { 0, 0 } )
    {
    }

    // Set the scanner state and origin for the minimap fixture.
    void configure( bool scanner, const fs_knl::TilePoint& origin )
    {
        setScannerEnabled( scanner );
        world_ = origin;
    }
    using GamePlayMinimapRenderer::mapToScreenPosition;
};
class MovementMap : public fs_knl::Map
{
public:

    // Create the map used by minimap movement checks.
    explicit MovementMap( fs_eng::TileManager* tiles ) : Map( tiles, 1 )
    {
        max_x_ = max_y_ = 8;
        max_z_ = 3;
        map_width_ = map_height_ = 512;
        a_tiles_ = new fs_eng::Tile*[8 * 8 * 3];
        std::fill_n( a_tiles_, 8 * 8 * 3, &empty_ );
    }

private:
    fs_eng::Tile empty_{ 0, false, fs_eng::Tile::kNone, Point2D{ } };
};
}

// Verify minimap input behavior.
void runMinimapInputChecks( )
{
    MinimapProbe minimap;
    for ( bool scanner : { false, true } )
    {
        for ( int offset : { 0, 1, 42, 127, 255 } )
        {
            minimap.configure( scanner, { 20, 30, 0, offset, 255 - offset } );
            const int scale = scanner ? 4 : 8;
            int previousX = -1;
            for ( int pixel = 0; pixel < 128; ++pixel )
            {
                const auto target = minimap.minimapToMapPoint( { pixel, 127 - pixel } );
                const auto screen = minimap.mapToScreenPosition( target );
                check( screen.x == pixel && screen.y == 127 - pixel,
                       "minimap click must match the rendered pixel at both scanner scales" );
                check( target.ox >= 0 && target.ox < 256 && target.oy >= 0 && target.oy < 256,
                       "minimap target must normalize tile offsets" );
                const int x = target.tx * 256 + target.ox;
                check( x > previousX, "adjacent minimap pixels must produce distinct movement targets" );
                check( x == 20 * 256 + ((pixel + offset * scale / 256) * 256 + scale - 1) / scale,
                       "minimap target must include the displayed scroll origin" );
                previousX = x;
            }
        }
    }

    fs_eng::AnimationManager animations;
    animations.addFrameElement( fs_eng::GameSpriteFrameElement{ } );
    fs_eng::GameSpriteFrame frame{ };
    animations.addFrame( frame );
    for ( int i = 0; i < 2000; ++i )
    {
        animations.addFramesAnimation( 0 );
    }
    const bool smoothing = g_Ctx.movementSmoothing( );
    g_Ctx.setMovementSmoothing( false );
    for ( int count = 1; count <= 4; ++count )
    {
        fs_eng::TileManager tiles;
        MovementMap map( &tiles );
        fs_knl::Mission mission( LevelData::MapInfos{ }, &map );
        mission.mmax_m_xy = 64;
        mission.mtsurfaces_ = static_cast<uint8_t*>( std::calloc( 192, 1 ) );
        mission.mdpoints_ =
            static_cast<fs_knl::floodPointDesc*>( std::calloc( 192, sizeof( fs_knl::floodPointDesc ) ) );
        mission.mdpoints_cp_ =
            static_cast<fs_knl::floodPointDesc*>( std::calloc( 192, sizeof( fs_knl::floodPointDesc ) ) );
        for ( int y = 1; y < 7; ++y )
        {
            for ( int x = 1; x < 7; ++x )
            {
                auto& node = mission.mdpoints_[x + y * 8 + 64];
                node.bfNodeDesc = fs_knl::m_fdWalkable | fs_knl::m_fdSafeWalk;
                constexpr int dx[] = { 0, 1, 1, 1, 0, -1, -1, -1 };
                constexpr int dy[] = { 1, 1, 0, -1, -1, -1, 0, 1 };
                for ( int d = 0; d < 8; ++d )
                {
                    if ( x + dx[d] > 0 && x + dx[d] < 7 && y + dy[d] > 0 && y + dy[d] < 7 )
                    {
                        node.dirm |= static_cast<uint8_t>( 1 << d );
                    }
                }
            }
        }
        for ( int i = 0; i < count; ++i )
        {
            auto* ped = new fs_knl::PedInstance( i, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
            ped->setStartHealth( 100, true );
            ped->setPosition( 2, 2, 1 );
            ped->setAnimations( 1 );
            mission.addPed( ped );
            mission.getSquad( )->setMember( i, ped );
        }
        SquadSelection selection;
        selection.setSquad( mission.getSquad( ) );
        selection.selectAllAgents( true );
        for ( int pixel : { 0, 1, 2 } )
        {
            // Includes a formation crossing tile boundaries and both axes
            // moving within a tile. Commands use the same path as minimap clicks.
            fs_knl::TilePoint goal( 4, 4, 1, 20 + pixel * 43, 30 + pixel * 43 );
            selection.moveTo( goal, false, true );
            for ( auto it = selection.begin( ); it != selection.end( ); ++it )
            {
                for ( int tick = 0; tick < 3000 && (*it)->currentAction( ); ++tick )
                {
                    (*it)->executeAction( 33, &mission );
                }
            }
            int sumX = 0;
            int sumY = 0;
            for ( auto it = selection.begin( ); it != selection.end( ); ++it )
            {
                const fs_knl::WorldPoint position( (*it)->position( ) );
                sumX += position.x;
                sumY += position.y;
            }
            check( std::abs( sumX / count - (4 * 256 + goal.ox) ) <= 1 &&
                       std::abs( sumY / count - (4 * 256 + goal.oy) ) <= 1,
                   "single agent or group center must reach the exact minimap destination" );
            if ( count > 1 )
            {
                selection.moveTo( goal, false, true );
                for ( auto it = selection.begin( ); it != selection.end( ); ++it )
                {
                    for ( int tick = 0; tick < 3000 && (*it)->currentAction( ); ++tick )
                    {
                        (*it)->executeAction( 33, &mission );
                    }
                }
                const fs_knl::WorldPoint first( mission.getSquad( )->member( 0 )->position( ) );
                const fs_knl::WorldPoint second( mission.getSquad( )->member( 1 )->position( ) );
                check( second.x - first.x == 256,
                       "repeated precise minimap click must retain P75 spreading across tile boundaries" );
            }
        }
    }
    g_Ctx.setMovementSmoothing( smoothing );
}
