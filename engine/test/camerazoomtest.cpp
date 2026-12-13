#include <catch2/catch_test_macros.hpp>
#include "fs-engine/camera_zoom.h"
#include "../../game/menus/mapviewbounds.h"

TEST_CASE( "Map zoom preserves cursor world point and supports reset and limits", "[camera]" )
{
    for ( Point2D cursor : { Point2D{ 129, 0 }, Point2D{ 384, 200 }, Point2D{ 639, 399 } } )
    {
        fs_eng::CameraZoom zoom;
        Point2D origin{ 1300, 700 };
        const Point2D world{ origin.x + cursor.x - 129, origin.y + cursor.y };
        for ( int steps : { -1, -1, -100, 1, 1, 1, 1, 1, 1, 100, -1, -1 } )
        {
            zoom.change( steps, cursor, origin );
            const auto point = zoom.mapPoint( cursor );
            REQUIRE( origin.x + point.x - 129 == world.x );
            REQUIRE( origin.y + point.y == world.y );
            REQUIRE( zoom.scale( ) >= 0.5 );
            REQUIRE( zoom.scale( ) <= 2.0 );
        }
        zoom.change( 0, cursor, origin, true );
        REQUIRE( zoom.scale( ) == 1.0 );
        REQUIRE( origin.x == 1300 );
        REQUIRE( origin.y == 700 );
        zoom.change( -100, cursor, origin );
        REQUIRE( zoom.width( ) == 1022 );
        REQUIRE( zoom.height( ) == 800 );
        const auto far = zoom.mapPoint( { 639, 399 } );
        REQUIRE( far.x == 1149 );
        REQUIRE( far.y == 798 );
    }
}

TEST_CASE( "Half zoom locks camera sampling without losing requested motion or mouse alignment", "[camera]" )
{
    fs_eng::CameraZoom zoom;
    Point2D dummy{ };
    zoom.change( -2, { 129, 0 }, dummy );
    for ( int value = -17; value < 18; ++value )
    {
        const Point2D requested{ value, value + 3 };
        const auto shown = zoom.renderOrigin( requested );
        REQUIRE( shown.x % 2 == 0 );
        REQUIRE( shown.y % 2 == 0 );
        REQUIRE( requested.x - shown.x >= 0 );
        REQUIRE( requested.x - shown.x < 2 );
        const auto next = zoom.renderOrigin( { value + 1, value + 4 } );
        REQUIRE( next.x - shown.x >= 0 );
        REQUIRE( next.x - shown.x <= 2 );
        for ( Point2D cursor : { Point2D{ 129, 0 }, Point2D{ 384, 200 }, Point2D{ 639, 399 } } )
        {
            const auto mapped = zoom.mapPoint( cursor, requested );
            const auto raw = zoom.mapPoint( cursor );
            REQUIRE( requested.x + mapped.x == shown.x + raw.x );
            REQUIRE( requested.y + mapped.y == shown.y + raw.y );
            REQUIRE( zoom.mapPoint( cursor, requested, false ).x == raw.x );
        }
    }
    zoom.change( 0, { 129, 0 }, dummy, true );
    REQUIRE( zoom.renderOrigin( { 101, 203 } ).x == 101 );
    REQUIRE( zoom.renderOrigin( { 101, 203 } ).y == 203 );
}

TEST_CASE( "Zoom tile bounds cover every overlapping tile on all levels", "[camera]" )
{
    fs_eng::CameraZoom zoom;
    Point2D anchor{ 384, 200 };
    Point2D origin{ };
    zoom.change( -6, anchor, origin );
    for ( int level = 0; level < 7; ++level )
    {
        int visible = 0;
        for ( Point2D requested : { Point2D{ 0, 0 }, Point2D{ 2801, 1301 }, Point2D{ 4000, 500 },
                                    Point2D{ 1600, 2200 }, Point2D{ -180, -90 } } )
        {
            const auto view = zoom.renderOrigin( requested );
            const auto bounds = MapViewBounds::visible( view, zoom.width( ), zoom.height( ), 96, 96, 8 );
            for ( int z = 0; z <= 9; ++z )
            {
                for ( int y = 0; y < 96; ++y )
                {
                    for ( int x = 0; x < 96; ++x )
                    {
                        const int px = (96 + x - y) * 32;
                        const int py = (8 + x + y - z + 1) * 16;
                        if ( px + 128 < view.x || px - 128 >= view.x + zoom.width( ) || py + 128 < view.y ||
                             py - 128 >= view.y + zoom.height( ) )
                        {
                            continue;
                        }
                        ++visible;
                        REQUIRE( x >= bounds.minX );
                        REQUIRE( x <= bounds.maxX );
                        REQUIRE( y >= bounds.minY );
                        REQUIRE( y <= bounds.maxY );
                    }
                }
            }
        }
        REQUIRE( visible > 0 );
        zoom.change( 1, anchor, origin );
    }
}
