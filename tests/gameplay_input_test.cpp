#include "sdl/system_sdl.h"
#include "menus/gameplaymenu.h"
#include "core/gamecontroller.h"
#include "fs-engine/appcontext.h"
#include "fs-engine/sound/soundmanager.h"
#include "fs-utils/debug/debug.h"
#include "fs-kernel/model/ped.h"
#include "fs-kernel/model/static.h"
#include "fs-engine/gfx/foreground.h"
#include <cstdlib>
#include <stdexcept>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
#undef main

// Verify minimap input behavior.
void runMinimapInputChecks( );

namespace
{

// Reject a failed precondition with the supplied diagnostic.
void require( bool ok, const char* message )
{
    if ( !ok )
    {
        throw std::runtime_error( message );
    }
}
class InputSystem : public fs_eng::SystemSDL
{
public:

    // Prepare the per-pixel lighting buffers for the frame.
    bool beginFlatLighting( ) override
    {
        return false;
    }
    Point2D mouse{ 384, 200 };
    bool red = false;
    bool targetCursor = false;
    bool ctrl = false;
    bool focused = true;
    bool mouseFocused = true;

    // Return the simulated modifier state for the input fixture.
    bool isKeyModStatePressed( int mod ) override
    {
        return mod == fs_eng::KMD_CTRL && ctrl;
    }

    // Supply the fixture's current mouse coordinates.
    uint32_t getMousePos( Point2D& point ) override
    {
        point = mouse;
        return 0;
    }

    // Check whether the current input state allows camera movement.
    bool acceptsCameraInput( ) override
    {
        return focused;
    }

    // Check whether this window receives pointer events.
    bool hasMouseFocus( ) override
    {
        return mouseFocused;
    }

    // Return the requested horizontal and vertical camera motion.
    Point2D cameraPanDirection( ) override
    {
        return { 0, 0 };
    }

    // Record selection of the hostile target cursor.
    void useTargetRedCursor( ) override
    {
        red = true;
        targetCursor = true;
    }

    // Record selection of the target cursor.
    void useTargetCursor( ) override
    {
        red = false;
        targetCursor = true;
    }

    // Record selection of the pointer cursor.
    void usePointerCursor( ) override
    {
        red = false;
        targetCursor = false;
    }

    // Record selection of the yellow pointer cursor.
    void usePointerYellowCursor( ) override
    {
        red = false;
        targetCursor = false;
    }

    // Expose cursor readiness for the input assertions.
    double readiness( ) const
    {
        return targetReadiness_;
    }
};
class InputMap : public fs_knl::Map
{
public:

    // Build the map for pointer and selection tests.
    explicit InputMap( fs_eng::TileManager* tiles ) : Map( tiles, 1 )
    {
        max_x_ = max_y_ = 96;
        max_z_ = 3;
        map_width_ = 6144;
        map_height_ = 3200;
        a_tiles_ = new fs_eng::Tile*[96 * 96 * 3];
        std::fill_n( a_tiles_, 96 * 96 * 3, &empty_ );
    }

private:
    fs_eng::Tile empty_{ 0, false, fs_eng::Tile::kNone, Point2D{ } };
};
class InputPed : public fs_knl::PedInstance
{
public:
    using PedInstance::PedInstance;

protected:

    // Accept the selection callback in the input fixture.
    void handleWeaponSelected( fs_knl::WeaponInstance*, fs_knl::WeaponInstance* ) override
    {
    }

    // Accept the deselection callback in the input fixture.
    void handleWeaponDeselected( fs_knl::WeaponInstance* ) override
    {
    }
};
class OrderPed : public InputPed
{
public:

    // Create a pedestrian that records its position in the draw order.
    OrderPed( uint16_t id, fs_knl::Map* map, std::vector<int>& order )
        : InputPed( id, map, fs_knl::PedInstance::kPedTypeAgent, true, 128 ), order_( order )
    {
        setStartHealth( 100, true );
    }

    // Record the object's draw order in the fixture.
    void draw( const Point2D& ) override
    {
        order_.push_back( id( ) );
    }

private:
    std::vector<int>& order_;
};
class OrderWindow : public fs_knl::Static
{
public:

    // Create the window object used in the draw-order check.
    OrderWindow( fs_knl::Map* map, std::vector<int>& order, StaticType type )
        : Static( 90, map, type ), order_( order )
    {
    }
    Point2D anchor{ };
    bool agentAlreadyDrawn = false;

    // Record the object's draw order in the fixture.
    void draw( const Point2D& point ) override
    {
        order_.push_back( id( ) );
        anchor = point;
        if ( auto* frame = fs_eng::ForegroundFrame::active )
        {
            agentAlreadyDrawn = frame->agents[0].drawn;
        }
    }

private:
    std::vector<int>& order_;
};

// Verify depth ordering between windows and pedestrians.
void windowOrderChecks( fs_eng::AppContext& context, bool breakable )
{
    fs_eng::TileManager tiles;
    InputMap map( &tiles );
    LevelData::MapInfos bounds{ };
    fs_knl::Mission mission( bounds, &map );
    mission.stats( )->init( 1 );
    std::vector<int> order;
    auto* front = new OrderPed( 1, &map, order );
    auto* back = new OrderPed( 2, &map, order );
    const int x = breakable ? 38 : 44;
    const int y = breakable ? 54 : 46;
    const int z = breakable ? 3 : 2;
    back->setPosition( x - 1, y, z - 1, 128, 128, 0 );
    mission.addPed( front );
    mission.addPed( back );
    mission.getSquad( )->setMember( 0, front );
    auto window = std::make_unique<OrderWindow>(
        &map, order, breakable ? fs_knl::Static::smt_Window : fs_knl::Static::smt_AnimatedWindow );
    auto* recorded = window.get( );
    // MAP02 WindowObj #68 uses (38.3125,54.125,3), beside the agent at Z2.
    window->setPosition( x, y, z, breakable ? 80 : 128, breakable ? 32 : 128, 0 );
    mission.addStatic( std::move( window ) );
    MapRenderer renderer;
    const Point2D viewport{ 32 * (map.maxX( ) + x - y) - 128, 16 * (map.maxZ( ) + x + y) - 200 };
    // Same XY below the window, then the two neighbouring front cells.
    for ( const Point2D cell : { Point2D{ x, y }, Point2D{ x + 1, y }, Point2D{ x, y + 1 } } )
    {
        for ( bool cutout : { false, true } )
        {
            for ( int zoomSteps : { -2, 0, 4 } )
            {
                context.setForegroundCutout( cutout );
                front->setPosition( cell.x, cell.y, z - 1, 128, 128, 0 );
                fs_eng::CameraZoom zoom;
                Point2D zoomOrigin{ };
                zoom.change( zoomSteps, { 129, 0 }, zoomOrigin );
                renderer.init( &mission, nullptr );
                order.clear( );
                renderer.render( viewport, zoom, { -1, -1 } );
                if ( order != std::vector<int>( { 2, 90, 1 } ) )
                {
                    std::fprintf( stderr, "window order at %d,%d cutout=%d zoom=%d:", cell.x, cell.y,
                                  int( cutout ), zoomSteps );
                    for ( int id : order )
                    {
                        std::fprintf( stderr, " %d", id );
                    }
                    std::fprintf( stderr, "\n" );
                }
                require( order == std::vector<int>( { 2, 90, 1 } ),
                         "facade window draws after rear actor and before front actor" );
                require( recorded->anchor.x == 129 + 32 * (map.maxX( ) + x - y) + 32 - viewport.x &&
                             recorded->anchor.y == 16 * (map.maxZ( ) + x + y - z + 2) - viewport.y,
                         "moving window into facade pass preserves its screen anchor" );
                require( recorded->tileZ( ) == z,
                         "window sorting does not change world height or collision position" );
                require( !cutout || !recorded->agentAlreadyDrawn,
                         "front agent does not trigger window cutout behind it" );
                order.clear( );
                renderer.render( viewport, zoom, { -1, -1 } );
                require( order == std::vector<int>( { 2, 90, 1 } ),
                         "window draw queue is rebuilt on the next frame" );
            }
        }
    }
    context.setForegroundCutout( true );
}
class InputMenu : public GameplayMenu
{
public:

    // Construct the mission menu used by input tests.
    explicit InputMenu( fs_knl::Mission* mission ) : GameplayMenu( nullptr )
    {
        mission_ = mission;
        selection_.setSquad( mission->getSquad( ) );
        paused_ = true;
        isPlayerShooting_ = false;
        displayOriginPt_ = { 2800, 1300 };
    }
    using GameplayMenu::handleMouseDown;
    using GameplayMenu::handleMouseUp;
    using GameplayMenu::handleMouseMotion;
    using GameplayMenu::handleClickOnMap;
    using GameplayMenu::handleUnMappedKey;

    // Set the fixture mission's pause state.
    void pause( bool value )
    {
        paused_ = value;
    }

    // Set the simulated player shooting state.
    void attack( bool value )
    {
        isPlayerShooting_ = value;
    }

    // Read the persistent aim state for assertions.
    bool aimLatched( ) const
    {
        return aimCursorLatched_;
    }

    // Issue a movement order from the fixture minimap.
    void moveFromMinimap( )
    {
        mm_renderer_.setScannerEnabled( false );
        handleClickOnMinimap( kMiniMapScreenPos.add( 64, 64 ) );
    }

    // Advance the pending click beyond the gesture delay.
    void matureClick( )
    {
        if ( panicGesture_.tick( 150 ) == PanicGesture::Click )
        {
            dispatchPendingClick( );
        }
    }

    // Read whether a selection rectangle is active.
    bool boxActive( ) const
    {
        return selectionBoxActive_;
    }

    // Check whether the specified squad slot is selected.
    bool selected( size_t slot )
    {
        return selection_.isAgentSelected( slot );
    }

    // Select a fixture squad member.
    void choose( size_t slot )
    {
        selection_.selectAgent( slot, false );
    }

    // Simulate a map zoom gesture.
    void zoom( int steps )
    {
        mouseWheelEvent( { 384, 200 }, steps );
    }

    // Return the fixture camera origin.
    Point2D origin( ) const
    {
        return displayOriginPt_;
    }

    // Set the fixture camera origin.
    void setOrigin( Point2D point )
    {
        displayOriginPt_ = point;
    }

    // Return the visible map width for the fixture.
    int viewWidth( ) const
    {
        return cameraZoom_.width( );
    }

    // Return the visible map height for the fixture.
    int viewHeight( ) const
    {
        return cameraZoom_.height( );
    }

    // Read the current mission pointer target.
    fs_knl::ShootableMapObject* target( ) const
    {
        return target_;
    }

    // Center the fixture view on the supplied pedestrian.
    void centerOn( fs_knl::PedInstance* ped )
    {
        Point2D point;
        mission_->get_map( )->tileToScreenPoint( ped->position( ), &point );
        displayOriginPt_ = { point.x - cameraZoom_.width( ) / 2,
                             point.y - (1 + ped->tileZ( )) * fs_eng::Tile::kTileHeight / 3 + 16 -
                                 cameraZoom_.height( ) / 2 };
    }

    // Project the pedestrian into the fixture's screen coordinates.
    Point2D targetScreen( fs_knl::PedInstance* ped )
    {
        Point2D point;
        mission_->get_map( )->tileToScreenPoint( ped->position( ), &point );
        point.y -= (1 + ped->tileZ( )) * fs_eng::Tile::kTileHeight / 3;
        point.y += 16 - (ped->offZ( ) * fs_eng::Tile::kTileHeight / 3) / 128;
        const auto shown = cameraZoom_.renderOrigin( displayOriginPt_ );
        return { int( 129 + (point.x-shown.x) * cameraZoom_.scale( ) ),
                 int( (point.y-shown.y) * cameraZoom_.scale( ) ) };
    }
};
}

// Run the gameplay input regression checks.
int main( )
{
#ifdef _MSC_VER
    _CrtSetReportMode( _CRT_ASSERT, _CRTDBG_MODE_FILE );
    _CrtSetReportFile( _CRT_ASSERT, _CRTDBG_FILE_STDERR );
#endif
    try
    {
        InputSystem system;
        fs_eng::AppContext context;
        fs_eng::SoundManager sounds;
        GameController controller;
        fs_eng::TileManager tiles;
        InputMap map( &tiles );
        // A mission may occupy only part of the rendered map. Camera access
        // must cover the rest too, without altering these gameplay limits.
        LevelData::MapInfos bounds{ };
        bounds.min_x[0] = bounds.min_y[0] = 40;
        bounds.max_x[0] = bounds.max_y[0] = 150;
        fs_knl::Mission mission( bounds, &map );
        mission.mmax_m_xy = 96 * 96;
        mission.mtsurfaces_ = static_cast<uint8_t*>( std::calloc( 96 * 96 * 3, 1 ) );
        mission.mdpoints_ = static_cast<fs_knl::floodPointDesc*>(
            std::calloc( 96 * 96 * 3, sizeof( fs_knl::floodPointDesc ) ) );
        mission.mdpoints_cp_ = static_cast<fs_knl::floodPointDesc*>(
            std::calloc( 96 * 96 * 3, sizeof( fs_knl::floodPointDesc ) ) );
        for ( int y = 1; y < 95; ++y )
        {
            for ( int x = 1; x < 95; ++x )
            {
                auto& node = mission.mdpoints_[x + y * 96 + 96 * 96];
                node.bfNodeDesc = fs_knl::m_fdWalkable | fs_knl::m_fdSafeWalk;
                node.dirm = 255;
            }
        }
        auto* shooter = new InputPed( 0, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
        auto* target = new InputPed( 8, &map, fs_knl::PedInstance::kPedTypeAgent, false, 128 );
        shooter->setStartHealth( 100, true );
        target->setStartHealth( 100, true );
        shooter->setSize( 32, 32, 96 );
        target->setSize( 32, 32, 96 );
        shooter->setPosition( 44, 46, 1, 128, 128, 0 );
        target->setPosition( 48, 44, 1, 128, 128, 0 );
        mission.addPed( shooter );
        mission.addPed( target );
        mission.getSquad( )->setMember( 0, shooter );
        ConfigFile config( FS_TEST_WEAPONS );
        fs_knl::Weapon pistol( fs_knl::Weapon::Pistol, config );
        fs_knl::WeaponInstance weapon( &pistol, 1, nullptr, 10 );
        shooter->addWeapon( &weapon );
        shooter->selectWeapon( &weapon );
        InputMenu menu( &mission );
        MapRenderer clockRenderer;
        mission.stats( )->init( 1 ); // normal missions initialize statistics in start()
        // Enter the mission at 07:30 on the global campaign clock.
        g_Session.addElapsedTime( 75000 );
        clockRenderer.init( &mission, nullptr );
        const auto campaignBefore = g_Session.currentTime( );
        system.setPresentationTime( 0, 1.0 / 30 );
        system.setCampaignHour( clockRenderer.campaignTime( ).fractionalHour( ) );
        require( system.sampleEnvironment( ).hour == campaignBefore.fractionalHour( ) &&
                     system.sampleEnvironment( ).artificialLights( ),
                 "mission starts at global campaign hour with night lights before 08:00" );
        mission.stats( )->incrMissionDuration( 5000 );
        require( clockRenderer.campaignTime( ).hudText( ) == campaignBefore.projected( 5000 ).hudText( ),
                 "HUD clock uses mission duration added to the campaign snapshot" );
        system.setPresentationTime( 5, 1.0 / 30 );
        system.setCampaignHour( clockRenderer.campaignTime( ).fractionalHour( ) );
        require( system.sampleEnvironment( ).hour == 8 && !system.sampleEnvironment( ).artificialLights( ),
                 "mission duration reaches 08:00 in HUD/environment/light schedule together" );
        menu.handleTick( 1000 ); // paused
        require( clockRenderer.campaignTime( ).hudText( ) == campaignBefore.projected( 5000 ).hudText( ),
                 "paused mission leaves HUD date and hour unchanged" );
        require( g_Session.currentTime( ).hudText( ) == campaignBefore.hudText( ),
                 "clock rendering never advances the persistent campaign or settlement" );
        require( system.sampleEnvironment( ).hour == 8, "pause keeps environment at the same campaign hour" );
        g_Session.addElapsedTime( 120000 ); // Global 19:30, new mission snapshot.
        mission.stats( )->init( 1 );
        clockRenderer.init( &mission, nullptr );
        system.setPresentationTime( 0, 1.0 / 30 );
        system.setCampaignHour( clockRenderer.campaignTime( ).fractionalHour( ) );
        require( system.sampleEnvironment( ).hour == 19.5 &&
                     system.sampleEnvironment( ).artificialLightStrength( ) == 0.84375,
                 "new mission starts at global evening hour without resetting the day cycle" );
        mission.stats( )->incrMissionDuration( 5000 );
        system.setPresentationTime( 5, 1.0 / 30 );
        system.setCampaignHour( clockRenderer.campaignTime( ).fractionalHour( ) );
        require( system.sampleEnvironment( ).hour == 20 && system.sampleEnvironment( ).artificialLights( ),
                 "lights reach full dusk strength at 20:00 on the same mission/campaign time" );
        context.setAimCursor( false ); // Legacy hover/range regression remains independently selectable.
        for ( int steps : { 0, -2, 6 } )
        {
            menu.zoom( steps );
            menu.centerOn( target );
            system.mouse = menu.targetScreen( target );
            require( system.mouse.x >= 129 && system.mouse.x < 640 && system.mouse.y >= 0 &&
                         system.mouse.y < 400,
                     "hover test target is visible in the viewport" );
            menu.handleTick( 34 );
            require( menu.target( ) == target, "stationary hover selects the zoomed target on pause" );
            require( system.red, "clear target in range has a red cursor at every zoom" );
            target->setPosition( 75, 44, 1, 128, 128, 0 );
            menu.centerOn( target );
            system.mouse = menu.targetScreen( target );
            menu.handleTick( 34 );
            require( menu.target( ) == target && !system.red,
                     "out of range target is selected without a red cursor" );
            target->setPosition( 48, 44, 1, 128, 128, 0 );
            menu.centerOn( target );
            for ( int y = 40; y <= 50; ++y )
            {
                mission.mtsurfaces_[46 + y * 96 + 96 * 96] = 0x0F;
            }
            system.mouse = menu.targetScreen( target );
            menu.handleTick( 34 );
            require( menu.target( ) == target && !system.red,
                     "wall blocks the red range cursor at every zoom" );
            for ( int y = 40; y <= 50; ++y )
            {
                mission.mtsurfaces_[46 + y * 96 + 96 * 96] = 0;
            }
            context.setAimCursor( true );
            system.mouse = { 600, 100 };
            menu.attack( true );
            menu.handleMouseMotion( system.mouse, 0 );
            require( menu.target( ) == nullptr && system.targetCursor,
                     "active attack keeps target cursor over empty map at every zoom" );
            require( system.readiness( ) == 1.0, "ready cooldown remains enabled over empty map" );
            menu.attack( false );
            menu.handleMouseMotion( system.mouse, 0 );
            require( !system.targetCursor && system.readiness( ) == 1.0,
                     "ordinary gameplay pointer retains cooldown ring" );
            menu.handleClickOnMap( system.mouse, 3 );
            menu.attack( false );
            menu.handleMouseMotion( system.mouse, 0 );
            require( menu.aimLatched( ) && system.targetCursor,
                     "aim cursor survives releasing attack over empty map" );
            context.setCooldownRing( false );
            menu.handleMouseMotion( system.mouse, 0 );
            require( system.targetCursor && system.readiness( ) < 0,
                     "ring can be disabled independently of aim cursor" );
            context.setCooldownRing( true );
            menu.handleClickOnMap( system.mouse, 1 );
            menu.handleMouseMotion( system.mouse, 0 );
            require( !menu.aimLatched( ) && !system.targetCursor,
                     "main map movement order restores ordinary pointer" );
            menu.handleClickOnMap( system.mouse, 3 );
            menu.attack( false );
            menu.moveFromMinimap( );
            menu.handleMouseMotion( system.mouse, 0 );
            require( !menu.aimLatched( ) && !system.targetCursor,
                     "minimap movement order restores ordinary pointer" );
            context.setAimCursor( false );
            for ( auto edge :
                  { Point2D{ 638, 200 }, Point2D{ 2, 200 }, Point2D{ 384, 398 }, Point2D{ 384, 2 } } )
            {
                system.mouse = edge;
                const auto before = menu.origin( );
                menu.handleTick( 100 );
                const auto after = menu.origin( );
                require( before.x != after.x || before.y != after.y,
                         "each screen edge scrolls the zoomed camera on pause" );
            }
            // Logical coordinates remain outside 640x400 in presentation bars.
            // Test the first pixel beyond each edge and deep inside each bar.
            for ( int margin : { 1, 80 } )
            {
                for ( Point2D direction :
                      { Point2D{ -1, 0 }, Point2D{ 1, 0 }, Point2D{ 0, -1 }, Point2D{ 0, 1 },
                        Point2D{ -1, -1 }, Point2D{ 1, -1 }, Point2D{ -1, 1 }, Point2D{ 1, 1 } } )
                {
                    menu.setOrigin( { 2800, 1300 } );
                    system.mouse = { direction.x < 0   ? -margin
                                     : direction.x > 0 ? 639 + margin
                                                       : 384,
                                     direction.y < 0   ? -margin
                                     : direction.y > 0 ? 399 + margin
                                                       : 200 };
                    const auto before = menu.origin( );
                    menu.handleTick( 100 );
                    const auto after = menu.origin( );
                    require( direction.x ? (after.x-before.x) * direction.x > 0 : after.x == before.x,
                             "bars preserve horizontal edge direction at every zoom on pause" );
                    require( direction.y ? (after.y-before.y) * direction.y > 0 : after.y == before.y,
                             "bars preserve vertical edge direction at every zoom on pause" );
                    require( menu.target( ) == nullptr, "presentation bars do not acquire map targets" );
                }
            }
        }
        system.mouse = { 720, 480 };
        const auto beforeBlocked = menu.origin( );
        system.mouseFocused = false;
        menu.handleTick( 100 );
        system.mouseFocused = true;
        require( menu.origin( ).x == beforeBlocked.x && menu.origin( ).y == beforeBlocked.y,
                 "leaving window stops mouse edge scrolling" );
        system.focused = false;
        menu.handleTick( 100 );
        system.focused = true;
        require( menu.origin( ).x == beforeBlocked.x && menu.origin( ).y == beforeBlocked.y,
                 "losing keyboard focus stops mouse edge scrolling" );
        fs_utl::DebugConsole::instance( ).open = true;
        menu.handleTick( 100 );
        fs_utl::DebugConsole::instance( ).open = false;
        require( menu.origin( ).x == beforeBlocked.x && menu.origin( ).y == beforeBlocked.y,
                 "console blocks edge scrolling from bars" );
        // Reach the presentation edges AND corners, including the lower-right
        // corner excluded by the former mission-diamond constraint.
        for ( int steps : { -6, 2, 6 } )
        {
            menu.zoom( steps );
            for ( Point2D direction :
                  { Point2D{ 1, 0 }, Point2D{ -1, 0 }, Point2D{ 0, 1 }, Point2D{ 0, -1 }, Point2D{ 1, 1 },
                    Point2D{ 1, -1 }, Point2D{ -1, 1 }, Point2D{ -1, -1 } } )
            {
                menu.setOrigin( { 2800, 1300 } );
                system.mouse = { direction.x > 0   ? 638
                                 : direction.x < 0 ? 2
                                                   : 384,
                                 direction.y > 0   ? 398
                                 : direction.y < 0 ? 2
                                                   : 200 };
                for ( int i = 0; i < 450; ++i )
                {
                    menu.handleTick( 250 );
                }
                const auto at = menu.origin( );
                const Point2D center{ at.x + menu.viewWidth( ) / 2, at.y + menu.viewHeight( ) / 2 };
                if ( direction.x > 0 )
                {
                    require( center.x == map.width( ), "right presentation edge reachable at every zoom" );
                }
                if ( direction.x < 0 )
                {
                    require( center.x == 0, "left presentation edge reachable at every zoom" );
                }
                if ( direction.y > 0 )
                {
                    require( center.y == map.height( ), "bottom presentation edge reachable at every zoom" );
                }
                if ( direction.y < 0 )
                {
                    require( center.y == 0, "top presentation edge reachable at every zoom" );
                }
                if ( direction.x > 0 && direction.y > 0 )
                {
                    // A point visible at 0.5x must also be reachable at 2x.
                    const auto beyond = map.screenToTilePoint( center.x, center.y );
                    require( beyond.tx > mission.maxX( ),
                             "lower-right view is not clipped to mission bounds" );
                }
                system.mouse = { direction.x > 0   ? 2
                                 : direction.x < 0 ? 638
                                                   : 384,
                                 direction.y > 0   ? 2
                                 : direction.y < 0 ? 398
                                                   : 200 };
                menu.handleTick( 250 );
                require( menu.origin( ).x != at.x || menu.origin( ).y != at.y,
                         "camera can leave every clamped extreme" );
            }
        }
        menu.setOrigin( { 2800, 1300 } );
        system.mouse = { 638, 200 };
        const auto before = menu.origin( );
        for ( int i = 0; i < 10; ++i )
        {
            menu.zoom( -1 );
            menu.handleTick( 1 );
            menu.zoom( 1 );
            menu.handleTick( 1 );
        }
        require( menu.origin( ).x > before.x, "continuous wheel events preserve fractional edge scrolling" );
        auto* ally = new InputPed( 1, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
        ally->setStartHealth( 100, true );
        ally->setPosition( 45, 46, 1, 128, 128, 64 );
        mission.addPed( ally );
        mission.getSquad( )->setMember( 1, ally );
        auto drag = [&]( Point2D a, Point2D b )
        {
            menu.handleMouseDown( a, 1 );
            menu.handleMouseMotion( b, 1 );
            menu.handleMouseUp( b, 1 );
        };
        for ( int steps : { -6, 2, 6 } )
        {
            menu.zoom( steps );
            menu.centerOn( ally );
            menu.choose( 0 );
            auto p = menu.targetScreen( ally );
            drag( { p.x - 8, p.y - 8 }, { p.x + 8, p.y + 8 } );
            require( menu.selected( 1 ) && !menu.selected( 0 ),
                     "box replaces selection at each zoom, including oz height and pause" );
            menu.choose( 0 );
            system.ctrl = true;
            drag( { p.x + 8, p.y + 8 }, { p.x - 8, p.y - 8 } );
            system.ctrl = false;
            require( menu.selected( 0 ) && menu.selected( 1 ),
                     "reverse Ctrl box adds without toggling selected members" );
            drag( { p.x + 8, p.y + 8 }, { p.x - 8, p.y - 8 } );
            require( menu.selected( 1 ) && !menu.selected( 0 ), "reverse box replaces selection" );
            menu.choose( 0 );
            ally->setDrawable( false );
            drag( { p.x - 8, p.y - 8 }, { p.x + 8, p.y + 8 } );
            require( menu.selected( 0 ) && !menu.selected( 1 ),
                     "hidden squad members are excluded and empty box preserves selection" );
            ally->setDrawable( true );
            ally->setHealth( 0 );
            drag( { p.x - 8, p.y - 8 }, { p.x + 8, p.y + 8 } );
            require( menu.selected( 0 ), "dead squad members are excluded" );
            ally->setHealth( 100 );
            menu.centerOn( target );
            p = menu.targetScreen( target );
            drag( { p.x - 8, p.y - 8 }, { p.x + 8, p.y + 8 } );
            require( menu.selected( 0 ) && !menu.selected( 1 ), "enemy cannot be selected by rectangle" );
        }
        menu.centerOn( ally );
        auto p = menu.targetScreen( ally );
        menu.pause( false );
        menu.choose( 0 );
        menu.handleMouseDown( { p.x - 8, p.y - 8 }, 1 );
        menu.matureClick( );
        menu.handleMouseMotion( { p.x + 8, p.y + 8 }, 1 );
        menu.handleMouseUp( { p.x + 8, p.y + 8 }, 1 );
        require( menu.selected( 1 ) && !menu.selected( 0 ),
                 "holding LMB beyond panic grace never issues a map order before box selection" );
        menu.choose( 0 );
        menu.handleMouseDown( { p.x - 8, p.y - 8 }, 1 );
        menu.handleMouseDown( { p.x + 8, p.y + 8 }, 3 );
        require( !menu.boxActive( ), "panic chord cancels rectangle" );
        menu.handleMouseUp( { p.x + 8, p.y + 8 }, 1 );
        menu.handleMouseUp( { p.x + 8, p.y + 8 }, 3 );
        require( menu.selected( 0 ) && !menu.selected( 1 ),
                 "panic chord does not apply rectangle selection" );
        menu.pause( true );
        menu.choose( 0 );
        menu.handleMouseDown( p, 1 );
        menu.handleMouseUp( p, 1 );
        require( menu.selected( 0 ), "short click on pause does not select a rectangle" );
        menu.handleMouseDown( { p.x - 8, p.y - 8 }, 1 );
        menu.handleMouseMotion( { p.x + 8, p.y + 8 }, 1 );
        fs_eng::FS_Key escape{ };
        escape.keyCode = fs_eng::kKeyCode_Escape;
        menu.handleUnMappedKey( escape );
        menu.handleMouseUp( { p.x + 8, p.y + 8 }, 1 );
        require( menu.selected( 0 ) && !menu.boxActive( ),
                 "Escape cancels rectangle without changing selection" );
        menu.handleMouseDown( { p.x - 8, p.y - 8 }, 1 );
        menu.handleMouseMotion( { p.x + 8, p.y + 8 }, 1 );
        system.focused = false;
        menu.handleTick( 1 );
        system.focused = true;
        menu.handleMouseUp( { p.x + 8, p.y + 8 }, 1 );
        require( menu.selected( 0 ) && !menu.boxActive( ), "focus loss cancels selection gesture" );
        context.setRtsSelection( false );
        drag( { p.x - 8, p.y - 8 }, { p.x + 8, p.y + 8 } );
        require( menu.selected( 0 ) && !menu.boxActive( ),
                 "disabled RTS option preserves original paused input" );
        context.setRtsSelection( true );
        runMinimapInputChecks( );
        windowOrderChecks( context, false );
        windowOrderChecks( context, true );
        return 0;
    }
    catch ( const std::exception& e )
    {
        std::fprintf( stderr, "FAIL: %s\n", e.what( ) );
        return 1;
    }
}
