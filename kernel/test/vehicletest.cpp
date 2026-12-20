/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2013, 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cstdlib>
#include "fs-utils/io/file.h"

#include "fs-kernel/model/vehicle.h"
#include "fs-kernel/model/train.h"
#include "menus/squadselection.h"

TEST_CASE( "Vehicle", "[kernel][vehicle]" ) {
    fs_knl::GenericCar cut(1, fs_knl::Vehicle::kVehicleTypeRegularCar, nullptr, 100);

    SECTION( "Should set animations with right offset") {
        // Test is not complete
        cut.setAnimations(2);
        REQUIRE( cut.regularAnimation() == 0 );
        REQUIRE( cut.burntAnimation() == 2 );
    }
}
TEST_CASE( "Train direct destinations are recorded without route changes", "[kernel][path-debug]" )
{
    fs_knl::TrainHead train( 12, fs_knl::Vehicle::kVehicleTypeTrainHead, nullptr, 100, true, 256 );
    fs_knl::TilePoint destination( 4, 5, 1 );
    REQUIRE( train.initMovementToDestination( nullptr, destination ) );
    REQUIRE( train.pathDebug( ).result == fs_knl::ShootableMovableMapObject::PathDebug::Result::Direct );
    REQUIRE( train.pathDebug( ).requests == 1 );
    REQUIRE( train.debugRoute( ).size( ) == 1 );
    REQUIRE( train.debugRoute( ).back( ).tx == 4 );
    train.clearDestination( );
    REQUIRE( train.debugRoute( ).empty( ) );
    REQUIRE( train.pathDebug( ).requests == 1 ); // Reading and clearing a route do not invent searches.
}

namespace
{

// Return the tile manager shared by the vehicle fixtures.
fs_eng::TileManager& drivingTiles( )
{
    static fs_eng::TileManager manager;
    return manager;
}
class DrivingMap : public fs_knl::Map
{
public:
    fs_eng::Tile ground{ 5, false, fs_eng::Tile::kGround, Point2D{ } };
    fs_eng::Tile road{ 1, false, fs_eng::Tile::kRoadCurve, Point2D{ } };
    fs_eng::Tile oneWay{ 110, false, fs_eng::Tile::kRoadCurve, Point2D{ } };
    fs_eng::Tile northRoad{ 107, false, fs_eng::Tile::kRoadSideNS, Point2D{ } };

    // Build a test map that can be populated with road tiles.
    DrivingMap( int width = 64, int height = 20 ) : Map( &drivingTiles( ), 1 )
    {
        max_x_ = width;
        max_y_ = height;
        max_z_ = 3;
        map_width_ = map_height_ = 4096;
        a_tiles_ = new fs_eng::Tile*[width * height * max_z_];
        std::fill_n( a_tiles_, width * height * max_z_, &ground );
    }

    // Place a road tile at the specified test coordinates.
    void street( int x, int y, bool directed = false, int z = 0 )
    {
        a_tiles_[(y * max_x_ + x) * max_z_ + z] = directed ? &oneWay : &road;
    }

    // Lay a continuous row of road tiles.
    void line( int from, int to, int y, bool directed = false )
    {
        for ( int x = from; x <= to; ++x )
        {
            street( x, y, directed );
        }
    }

    // Place a northbound road tile in the fixture.
    void northStreet( int x, int y )
    {
        a_tiles_[(y * max_x_ + x) * max_z_] = &northRoad;
    }
};

// Set the vehicle health, starting position and initial heading.
void prepareCar( fs_knl::GenericCar& car, int x = 2, int y = 3 )
{
    car.setStartHealth( 100, true );
    car.setPosition( x, y, 1, 128, 128, 0 );
    car.setDirection( 64 ); // East, no initial reverse.
}
class DrivingOrder : public fs_knl::DriveVehicleAction
{
public:
    using DriveVehicleAction::DriveVehicleAction;

    // Start the driving order for the fixture pedestrian.
    void begin( fs_knl::PedInstance* ped )
    {
        doStart( nullptr, ped );
    }

    // Advance the driving order by one test interval.
    void tick( fs_knl::PedInstance* ped )
    {
        doExecute( 20, nullptr, ped );
    }
};
}

TEST_CASE( "Scripted use of an occupied car preserves its lane heading", "[kernel][vehicle][P121]" )
{
    DrivingMap map;
    for ( int y = 1; y <= 15; ++y )
    {
        map.northStreet( 3, y );
    }
    fs_knl::GenericCar car( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car, 3, 10 );
    car.setPosition( 3, 10, 1, 64, 168 );
    car.setDirection( 128 );
    fs_knl::PedInstance driver( 140, &map, fs_knl::PedInstance::kPedTypeCivilian, false, 128 );
    driver.setStartHealth( 16, true );
    car.addPassenger( &driver );
    const auto initial = car.position( );
    DrivingOrder use( &car, initial );
    use.setSource( fs_knl::Action::kActionDefault );
    use.begin( &driver );
    REQUIRE( use.isFinished( ) );
    REQUIRE( car.position( ).equals( initial ) );
    REQUIRE( car.direction( ) == 128 );
    REQUIRE_FALSE( car.hasDestination( ) );
    REQUIRE( car.pathDebug( ).requests == 0 );
    DrivingOrder north( &car, fs_knl::TilePoint( 3, 2, 1 ) );
    north.setSource( fs_knl::Action::kActionDefault );
    north.begin( &driver );
    REQUIRE( car.driveDestination( ).ty == 2 );
    for ( int i = 0; i < 1000 && car.hasDestination( ); ++i )
    {
        car.doMove( 20, nullptr );
    }
    north.tick( &driver );
    REQUIRE( north.isFinished( ) );
    REQUIRE( car.position( ).ty == 2 );
    REQUIRE( car.getDiscreteDirection( 4 ) == 2 );
    car.dropPassenger( &driver );
}

TEST_CASE( "Cars reject a fifth occupant without creating a phantom driver", "[kernel][vehicle][P123]" )
{
    DrivingMap map;
    fs_knl::GenericCar car( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    std::vector<std::unique_ptr<fs_knl::PedInstance>> people;
    for ( uint16_t i = 0; i < 5; ++i )
    {
        people.push_back( std::make_unique<fs_knl::PedInstance>(
            i, &map, fs_knl::PedInstance::kPedTypeCivilian, false, 128 ) );
        people.back( )->setStartHealth( 16, true );
        car.addPassenger( people.back( ).get( ) );
    }
    REQUIRE( car.passengers( ).size( ) == 4 );
    REQUIRE_FALSE( car.hasFreeSeat( ) );
    REQUIRE( people[4]->inVehicle( ) == nullptr );
    car.setDriver( people[4].get( ), true );
    REQUIRE( car.getDriver( ) == people[0].get( ) );
    REQUIRE( people[4]->inVehicle( ) == nullptr );
    fs_knl::EnterVehicleAction entry( &car );
    entry.execute( 20, nullptr, people[4].get( ) );
    REQUIRE( entry.isFinished( ) );
    car.dropPassenger( people[0].get( ) );
    REQUIRE( car.hasFreeSeat( ) );
    car.addPassenger( people[4].get( ) );
    REQUIRE( car.passengers( ).size( ) == 4 );
    REQUIRE( people[4]->inVehicle( ) == &car );
    for ( auto& ped : people )
    {
        if ( ped->inVehicle( ) )
        {
            car.dropPassenger( ped.get( ) );
        }
    }
}

TEST_CASE( "Drive misclick resolves to the nearest reachable street and stops there",
           "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    map.line( 1, 12, 3 );
    map.street( 10, 5 ); // Disconnected island.
    fs_knl::GenericCar car( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    const int mode = GENERATE( 0, 1, 2 );
    const fs_knl::TilePoint target( 10, mode == 0 ? 4 : mode == 1 ? 5 : 3, 0 );
    REQUIRE( car.initMovementToDestination( nullptr, target ) );
    const auto endpoint = car.driveDestination( );
    REQUIRE( endpoint.tx == 10 );
    REQUIRE( endpoint.ty == 3 );
    REQUIRE( endpoint.tz == 1 );
    REQUIRE( car.pathDebug( ).result ==
             (mode == 2 ? fs_knl::ShootableMovableMapObject::PathDebug::Result::Found
                         : fs_knl::ShootableMovableMapObject::PathDebug::Result::Partial) );
    const auto requests = car.pathDebug( ).requests;
    for ( int i = 0; i < 1000 && car.hasDestination( ); ++i )
    {
        car.doMove( 20, nullptr );
    }
    REQUIRE_FALSE( car.hasDestination( ) );
    REQUIRE( car.speed( ) == 0 );
    REQUIRE( car.position( ).equals( endpoint ) );
    car.doMove( 5000, nullptr );
    REQUIRE( car.position( ).equals( endpoint ) );
    REQUIRE( car.pathDebug( ).requests == requests );
}

TEST_CASE( "Road search respects lane directions and can finish routes over the old watchdog",
           "[kernel][vehicle][P115]" )
{
    SECTION( "one way lane cannot be driven backwards to a nearer click" )
    {
        DrivingMap map;
        map.line( 1, 12, 3, true );
        fs_knl::GenericCar car( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
        prepareCar( car, 8 );
        car.setPosition( 8, 3, 1, 200, 32 );
        REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 2, 3, 0 ) ) );
        REQUIRE( car.driveDestination( ).tx == 8 );
        REQUIRE( car.debugRoute( ).size( ) == 1 );
        car.doMove( 16, nullptr );
        REQUIRE_FALSE( car.hasDestination( ) );
        REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 12, 3, 0 ) ) );
        REQUIRE( car.driveDestination( ).tx == 12 );
        for ( const auto& node : car.debugRoute( ) )
        {
            REQUIRE( node.ox == 200 );
            REQUIRE( node.oy == 32 );
        }
    }
    SECTION( "long serpentine has a complete finite route" )
    {
        DrivingMap map( 72, 52 );
        for ( int row = 0; row < 24; ++row )
        {
            const int y = 2 + row * 2;
            map.line( 1, 70, y );
            if ( row < 23 )
            {
                map.street( row % 2 == 0 ? 70 : 1, y + 1 );
            }
        }
        fs_knl::GenericCar car( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
        prepareCar( car, 1, 2 );
        REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 1, 48, 0 ) ) );
        REQUIRE( car.driveDestination( ).tx == 1 );
        REQUIRE( car.driveDestination( ).ty == 48 );
        REQUIRE( car.debugRoute( ).size( ) > 1000 );
        REQUIRE( car.pathDebug( ).result == fs_knl::ShootableMovableMapObject::PathDebug::Result::Found );
        REQUIRE( car.debugRoute( ).size( ) < 2000 );
    }
}

TEST_CASE( "Car accelerates on a straight, brakes before bends and stops exactly", "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    map.line( 1, 25, 3 );
    for ( int y = 4; y <= 16; ++y )
    {
        map.street( 25, y );
    }
    fs_knl::GenericCar car( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 25, 16, 0 ) ) );
    const auto start = car.position( );
    car.doMove( 0, nullptr );
    REQUIRE( car.position( ).equals( start ) );
    REQUIRE( car.speed( ) == 0 );
    car.doMove( 100, nullptr );
    REQUIRE( car.speed( ) > 0 );
    REQUIRE( car.speed( ) < 200 );
    int peak = 0;
    int corner = 0;
    int nearStop = 0;
    const int bendX = 25 * 256 + 128;
    const int endY = 16 * 256 + 128;
    for ( int i = 0; i < 1500 && car.hasDestination( ); ++i )
    {
        car.doMove( 20, nullptr );
        const fs_knl::WorldPoint pos( car.position( ) );
        peak = std::max( peak, car.speed( ) );
        if ( pos.x >= bendX - 48 && pos.y < 3 * 256 + 128 + 48 )
        {
            corner = std::max( corner, car.speed( ) );
        }
        if ( pos.y > endY - 64 && car.hasDestination( ) )
        {
            nearStop = std::max( nearStop, car.speed( ) );
        }
    }
    REQUIRE( peak > 1450 );
    REQUIRE( peak <= 1536 );
    REQUIRE( corner > 0 );
    REQUIRE( corner < 700 );
    REQUIRE( nearStop > 0 );
    REQUIRE( nearStop < 500 );
    REQUIRE_FALSE( car.hasDestination( ) );
    REQUIRE( car.speed( ) == 0 );
    REQUIRE( car.position( ).equals( car.driveDestination( ) ) );
}

TEST_CASE( "Driving carries small steps, preserves speed on reorders and obeys traffic holds",
           "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    map.line( 1, 60, 3 );
    fs_knl::GenericCar car( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 50, 3, 0 ) ) );
    for ( int i = 0; i < 2500; ++i )
    {
        car.doMove( 1, nullptr );
    }
    REQUIRE( car.speed( ) > 1450 );
    const int previous = car.speed( );
    REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 55, 3, 0 ) ) );
    REQUIRE( car.speed( ) == previous );
    const auto position = car.position( );
    car.hold_on_.wayFree = 1;
    car.doMove( 1000, nullptr );
    REQUIRE( car.position( ).equals( position ) );
    REQUIRE( car.speed( ) == 0 );
    REQUIRE( car.hasDestination( ) );
    car.hold_on_.wayFree = 0;
    car.doMove( 100, nullptr );
    REQUIRE( car.speed( ) > 0 );
    REQUIRE( car.speed( ) < 200 );
    car.hold_on_.wayFree = 2;
    car.doMove( 100, nullptr );
    REQUIRE_FALSE( car.hasDestination( ) );
    REQUIRE( car.speed( ) == 0 );
}

TEST_CASE( "Drive action completes at the resolved endpoint, after final approach",
           "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    map.line( 1, 12, 3 );
    fs_knl::PedInstance driver( 1, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    fs_knl::GenericCar car( 2, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    car.setDriver( &driver );
    DrivingOrder order( &car, fs_knl::TilePoint( 10, 4, 0 ) );
    order.begin( &driver );
    REQUIRE_FALSE( order.isFinished( ) );
    bool enteredTargetTile = false;
    for ( int i = 0; i < 1000 && car.hasDestination( ); ++i )
    {
        car.doMove( 10, nullptr );
        order.tick( &driver );
        if ( driver.sameTile( car.driveDestination( ) ) && car.hasDestination( ) )
        {
            enteredTargetTile = true;
            REQUIRE_FALSE( order.isFinished( ) );
        }
    }
    REQUIRE( enteredTargetTile );
    REQUIRE( order.isFinished( ) );
    REQUIRE( car.position( ).equals( car.driveDestination( ) ) );
    car.dropPassenger( &driver );
}

TEST_CASE( "Car movement stays consistent across tiny and large simulation frames",
           "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    map.line( 1, 25, 3 );
    for ( int y = 4; y <= 16; ++y )
    {
        map.street( 25, y );
    }
    fs_knl::GenericCar fine( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    fs_knl::GenericCar normal( 2, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    fs_knl::GenericCar slow( 3, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    const auto run = [&]( fs_knl::GenericCar& car, uint32_t frame )
    {
        prepareCar( car );
        REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 25, 16, 0 ) ) );
        for ( uint32_t elapsed = 0; elapsed < 6000; )
        {
            const auto step = std::min( frame, 6000 - elapsed );
            car.doMove( step, nullptr );
            elapsed += step;
        }
    };
    run( fine, 1 );
    run( normal, 33 );
    run( slow, 1000 );
    const fs_knl::WorldPoint reference( fine.position( ) );
    const fs_knl::WorldPoint regular( normal.position( ) );
    const fs_knl::WorldPoint large( slow.position( ) );
    REQUIRE( std::abs( reference.x - regular.x ) <= 4 );
    REQUIRE( std::abs( reference.y - regular.y ) <= 4 );
    REQUIRE( std::abs( reference.x - large.x ) <= 4 );
    REQUIRE( std::abs( reference.y - large.y ) <= 4 );
    REQUIRE( std::abs( fine.speed( ) - normal.speed( ) ) <= 5 );
    REQUIRE( std::abs( fine.speed( ) - slow.speed( ) ) <= 5 );
    slow.doMove( 100000, nullptr );
    REQUIRE( slow.position( ).equals( slow.driveDestination( ) ) );
    REQUIRE( slow.speed( ) == 0 );
}

TEST_CASE( "A car with no reachable street fails without inventing a driving route",
           "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    fs_knl::GenericCar car( 1, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    REQUIRE_FALSE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 10, 4, 0 ) ) );
    REQUIRE_FALSE( car.hasDestination( ) );
    REQUIRE( car.speed( ) == 0 );
    const auto before = car.position( );
    car.doMove( 1000, nullptr );
    REQUIRE( car.position( ).equals( before ) );
}

TEST_CASE( "Driver-only misclick preserves foot orders and minimap world coordinates",
           "[kernel][vehicle][P115]" )
{
    DrivingMap map;
    for ( int x = 1; x <= 15; ++x )
    {
        map.street( x, 3, false, 1 );
    }
    fs_knl::PedInstance driver( 1, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    fs_knl::PedInstance foot( 2, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    driver.setStartHealth( 16, true );
    foot.setStartHealth( 16, true );
    fs_knl::GenericCar car( 3, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    car.setPosition( 2, 3, 2, 128, 128 );
    car.setDriver( &driver );
    fs_knl::Squad squad;
    squad.setMember( 0, &driver );
    squad.setMember( 1, &foot );
    SquadSelection selection;
    selection.setSquad( &squad );
    selection.selectAgent( 1, true );
    auto* existing = new fs_knl::WalkToDirectionAction( );
    foot.addMovementAction( existing, false );
    const bool minimap = GENERATE( false, true );
    const fs_knl::TilePoint click( 10, 4, 0, 220, 20 );
    REQUIRE( selection.moveVehiclesTo( click, false, minimap ) );
    REQUIRE( foot.currentAction( ) == existing );
    REQUIRE( driver.currentAction( ) != nullptr );
    driver.currentAction( )->execute( 0, nullptr, &driver );
    REQUIRE( car.pathDebug( ).target.tx == (minimap ? 10 : 11) );
    REQUIRE( car.pathDebug( ).target.ox == (minimap ? 220 : 92) );
    REQUIRE( car.driveDestination( ).tx == (minimap ? 10 : 11) );
    REQUIRE( car.driveDestination( ).ty == 3 );
    REQUIRE( car.driveDestination( ).tz == 2 );
    car.dropPassenger( &driver );
}

TEST_CASE( "Entering an NPC driven car preserves its driver and script route", "[kernel][vehicle][P116]" )
{
    DrivingMap map;
    map.line( 1, 60, 3 );
    fs_knl::PedInstance civilian( 140, &map, fs_knl::PedInstance::kPedTypeCivilian, false, 128 );
    fs_knl::PedInstance agent( 0, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    civilian.setStartHealth( 16, true );
    agent.setStartHealth( 16, true );
    fs_knl::GenericCar car( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    car.addPassenger( &civilian );
    const bool alreadyDriving = GENERATE( false, true );
    DrivingOrder script( &car, fs_knl::TilePoint( 45, 3, 0 ) );
    if ( alreadyDriving )
    {
        script.begin( &civilian );
    }
    const auto requests = car.pathDebug( ).requests;
    car.addPassenger( &agent );
    REQUIRE( car.getDriver( ) == &civilian );
    REQUIRE( car.containsPed( &agent ) );
    REQUIRE( car.hasDestination( ) == alreadyDriving );
    REQUIRE( car.pathDebug( ).requests == requests );
    if ( !alreadyDriving )
    {
        script.begin( &civilian );
    }
    fs_knl::Squad squad;
    squad.setMember( 0, &agent );
    SquadSelection selection;
    selection.setSquad( &squad );
    REQUIRE_FALSE( selection.moveVehiclesTo( fs_knl::TilePoint( 55, 3, 0 ), false, true ) );
    REQUIRE( agent.currentAction( ) == nullptr );
    DrivingOrder passengerOrder( &car, fs_knl::TilePoint( 55, 3, 0 ) );
    passengerOrder.begin( &agent );
    passengerOrder.tick( &agent );
    REQUIRE_FALSE( passengerOrder.isFinished( ) );
    REQUIRE( car.driveDestination( ).tx == 45 );
    SECTION( "Getting out at speed leaves the civilian's route intact" )
    {
        car.doMove( 100, nullptr );
        REQUIRE( car.speed( ) > 0 );
        selection.enterOrLeaveVehicle( &car, false );
        REQUIRE_FALSE( car.containsPed( &agent ) );
        REQUIRE( car.getDriver( ) == &civilian );
        REQUIRE( car.hasDestination( ) );
        REQUIRE( car.driveDestination( ).tx == 45 );
        car.dropPassenger( &civilian );
        return;
    }
    SECTION( "Staying aboard until the driver gets out" )
    {
        for ( int i = 0; i < 1000 && car.hasDestination( ); ++i )
        {
            passengerOrder.tick( &agent );
            car.doMove( 20, nullptr );
        }
        REQUIRE( car.position( ).tx == 45 );
        REQUIRE_FALSE( car.hasDestination( ) );
        script.tick( &civilian );
        REQUIRE( script.isFinished( ) );
        car.dropPassenger( &civilian );
        REQUIRE( car.getDriver( ) == &agent );
        passengerOrder.tick( &agent );
        REQUIRE( car.driveDestination( ).tx == 55 );
        car.dropPassenger( &agent );
    }
}

TEST_CASE( "A squad driver keeps control while other occupants board", "[kernel][vehicle][P116]" )
{
    DrivingMap map;
    map.line( 1, 12, 3 );
    fs_knl::PedInstance civilian( 140, &map, fs_knl::PedInstance::kPedTypeCivilian, false, 128 );
    fs_knl::PedInstance first( 0, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    fs_knl::PedInstance second( 1, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    for ( auto* ped : { &civilian, &first, &second } )
    {
        ped->setStartHealth( 16, true );
    }
    fs_knl::GenericCar car( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    prepareCar( car );
    car.addPassenger( &first );
    car.addPassenger( &civilian );
    REQUIRE( car.getDriver( ) == &first );
    REQUIRE( car.initMovementToDestination( nullptr, fs_knl::TilePoint( 10, 3, 0 ) ) );
    car.addPassenger( &second );
    REQUIRE( car.getDriver( ) == &first );
    REQUIRE( car.hasDestination( ) );
    DrivingOrder passengerOrder( &car, fs_knl::TilePoint( 11, 3, 0 ) );
    passengerOrder.begin( &second );
    passengerOrder.tick( &second );
    REQUIRE( car.driveDestination( ).tx == 10 );
    car.dropPassenger( &first );
    REQUIRE( car.getDriver( ) == &second );
    REQUIRE_FALSE( car.hasDestination( ) );
    passengerOrder.tick( &second );
    REQUIRE( car.driveDestination( ).tx == 11 );
    car.dropPassenger( &second );
    REQUIRE( car.getDriver( ) == &civilian );
    car.dropPassenger( &civilian );
}

// Explicit opt-in: reads the user's installed base-game map, never bundles assets.
TEST_CASE( "Iraq source map car 13 retains its civilian driver and route when an agent boards",
           "[.][P116-source]" )
{
    const char* data = std::getenv( "FREESYND_ORIGINAL_DATA" );
    if ( !data )
    {
        SKIP( "Set FREESYND_ORIGINAL_DATA to the base Syndicate DATA directory" );
    }
    struct RestoreDataPath
    {
        std::string previous = fs_utl::File::getOriginalDataFullPath( "", false );

        // Restore the data path that preceded the test.
        ~RestoreDataPath( )
        {
            fs_utl::File::setOriginalDataFolder( previous );
        }
    } restore;
    fs_utl::File::setOriginalDataFolder( data );
    size_t size = 0;
    std::unique_ptr<uint8_t[]> types( fs_utl::File::loadOriginalFile( "col01.dat", size ) );
    REQUIRE( types );
    REQUIRE( size >= 256 );
    class RoadTypes : public fs_eng::TileManager
    {
    public:

        // Set up the road tile types used by the fixture.
        explicit RoadTypes( const uint8_t* types )
        {
            for ( int i = 0; i < 256; ++i )
            {
                tiles_[i] = new fs_eng::Tile( i, false, toTileType( types[i] ), Point2D{ } );
            }
        }
    } tiles( types.get( ) );
    std::unique_ptr<uint8_t[]> bytes( fs_utl::File::loadOriginalFile( "map06.dat", size ) );
    REQUIRE( bytes );
    fs_knl::Map map( &tiles, 6 );
    REQUIRE( map.loadMap( bytes.get( ), size ) );
    fs_knl::GenericCar car( 13, fs_knl::Vehicle::kVehicleTypeRegularCar, &map, 1024 );
    car.setStartHealth( 30, true );
    car.setPosition( 67, 16, 6, 64, 168, 0 );
    car.setDirection( 128 );
    REQUIRE( map.tileAt( 67, 16, 5 ) == 107 );
    fs_knl::PedInstance civilian( 140, &map, fs_knl::PedInstance::kPedTypeCivilian, false, 128 );
    fs_knl::PedInstance agent( 0, &map, fs_knl::PedInstance::kPedTypeAgent, true, 128 );
    civilian.setStartHealth( 16, true );
    agent.setStartHealth( 16, true );
    car.addPassenger( &civilian );
    const auto scriptStart = car.position( );
    DrivingOrder use( &car, scriptStart );
    use.setSource( fs_knl::Action::kActionDefault );
    use.begin( &civilian );
    REQUIRE( use.isFinished( ) );
    REQUIRE( car.position( ).equals( scriptStart ) );
    REQUIRE( car.direction( ) == 128 );
    REQUIRE_FALSE( car.hasDestination( ) );
    DrivingOrder order( &car, fs_knl::TilePoint( 67, 10, 6 ) );
    order.begin( &civilian );
    car.addPassenger( &agent );
    REQUIRE( car.getDriver( ) == &civilian );
    fs_knl::Squad squad;
    squad.setMember( 0, &agent );
    SquadSelection selection;
    selection.setSquad( &squad );
    REQUIRE_FALSE( selection.moveVehiclesTo( fs_knl::TilePoint( 67, 12, 6 ), false, true ) );
    REQUIRE( car.hasDestination( ) );
    REQUIRE( car.driveDestination( ).tx == 67 );
    REQUIRE( car.driveDestination( ).ty == 10 );
    const auto initial = car.position( );
    for ( int i = 0; i < 2000 && car.hasDestination( ); ++i )
    {
        car.doMove( 20, nullptr );
    }
    REQUIRE_FALSE( car.position( ).equals( initial ) );
    REQUIRE_FALSE( car.hasDestination( ) );
    REQUIRE( car.position( ).equals( car.driveDestination( ) ) );
    REQUIRE( car.speed( ) == 0 );
    car.dropPassenger( &agent );
    car.dropPassenger( &civilian );
}
