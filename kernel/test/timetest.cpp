/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2025  Benoit Blancard <benblan@users.sourceforge.net>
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

#include "fs-kernel/model/time.h"
#include "fs-utils/debug/debug.h"
namespace
{
struct LegacyDay
{
    int previous = fs_utl::DebugConsole::instance( ).environment.daySeconds;

    // Switch the fixture to the legacy campaign day length.
    LegacyDay( )
    {
        fs_utl::DebugConsole::instance( ).environment.daySeconds = 96;
    }

    // Restore the previous campaign clock configuration.
    ~LegacyDay( )
    {
        fs_utl::DebugConsole::instance( ).environment.daySeconds = previous;
    }
};
}

TEST_CASE( "GameTime", "[kernel][gametime]" ) {
    LegacyDay rate;
    fs_knl::GameTime cut;

    SECTION( "Should initialize with right value") {
        REQUIRE( cut.currentHour() == 0 );
        REQUIRE( cut.currentDay() == 1 );
        REQUIRE( cut.currentYear() == 85 );
    }

    SECTION( "Should get the good string format of time") {
        std::string timeAsString;

        cut.getTimeAsStr(timeAsString);
        REQUIRE( timeAsString.compare("00:1:85NC") == 0 );
    }

    SECTION( "Should update time with default hour duration") {
        REQUIRE( cut.updateTime(2000) == 0 );

        REQUIRE( cut.updateTime(3500) == 1 ); // remains 1500
        REQUIRE( cut.currentHour() == 1 );
        REQUIRE( cut.currentDay() == 1 );
        REQUIRE( cut.currentYear() == 85 );

        REQUIRE( cut.updateTime(2500) == 1 ); // remains 0
        REQUIRE( cut.currentHour() == 2 );
        REQUIRE( cut.currentDay() == 1 );
        REQUIRE( cut.currentYear() == 85 );

        REQUIRE( cut.updateTime(87000) == 21 ); // remains 3000
        REQUIRE( cut.currentHour() == 23 );
        REQUIRE( cut.currentDay() == 1 );
        REQUIRE( cut.currentYear() == 85 );

        REQUIRE( cut.updateTime(1500) == 1 ); // remains 500
        REQUIRE( cut.currentHour() == 0 );
        REQUIRE( cut.currentDay() == 2 );
        REQUIRE( cut.currentYear() == 85 );
    }

    SECTION( "Should update time with accelerated hour duration") {
        cut.cheatAccelerateTime();
        REQUIRE( cut.updateTime(8808000) == 8808 );
        REQUIRE( cut.currentHour() == 0 );
        REQUIRE( cut.currentDay() == 3 );
        REQUIRE( cut.currentYear() == 86 );

        cut.reset();
        REQUIRE( cut.currentDay() == 1 );
        REQUIRE( cut.currentHour() == 0 );
        REQUIRE( cut.currentYear() == 85 );
    }

    SECTION( "Should return the number of days and hours for elapsed") {
        uint32_t days, hours;
        cut.getDayHourFromPeriod(308000, days, hours);
        REQUIRE( days == 3 );
        REQUIRE( hours == 5 );
    }

    SECTION( "diffInDays()") {
        fs_knl::GameTime previousTime;
        SECTION( "Should return 0 when same time") {
            REQUIRE( cut.diffInDays(previousTime) == 0 );
        }

        SECTION( "Should return zero when same day and year") {
            cut.setTime(85, 1, 2);
            REQUIRE( cut.diffInDays(previousTime) == 0 );
        }

        SECTION( "Should return zero when other time is smaller") {
            previousTime.setTime(86, 10, 2);
            REQUIRE( cut.diffInDays(previousTime) == 0 );
        }

        SECTION( "Should return non zero when same year") {
            cut.setTime(85, 3, 3);
            REQUIRE( cut.diffInDays(previousTime) == 2 );
        }

        SECTION( "Should return non zero when year are different") {
            cut.setTime(86, 8, 10);
            REQUIRE( cut.diffInDays(previousTime) == 372 );
        }
    }
}

TEST_CASE( "Mission clock projects the campaign calendar without advancing settlement", "[kernel][gametime]" )
{
    LegacyDay rate;
    fs_knl::GameTime campaign;
    campaign.setTime( 85, 10, 23 );
    campaign.updateTime( 2000 );
    const auto preview = campaign.projected( 4000 );
    REQUIRE( preview.hudText( ) == "00:11:85NC" );
    REQUIRE( preview.fractionalHour( ) == 0.5 );
    REQUIRE( campaign.hudText( ) == "23:10:85NC" );
    REQUIRE( campaign.projected( 4000 ).hudText( ) == preview.hudText( ) ); // paused rendering
    campaign.updateTime( 4000 ); // existing once-only mission settlement
    REQUIRE( campaign.hudText( ) == preview.hudText( ) );
    campaign.cheatAccelerateTime( );
    campaign.reset( );
    REQUIRE( campaign.projected( 500 ).fractionalHour( ) == 0.5 );
}

TEST_CASE( "Console day length drives the campaign and retains the hour fraction", "[kernel][gametime]" )
{
    auto& console = fs_utl::DebugConsole::instance( );
    const auto saved = console.environment;
    console.environment = fs_utl::EnvironmentSettings{ };
    REQUIRE( console.environment.daySeconds == 240 );
    REQUIRE( console.environment.sync == 1 );
    fs_knl::GameTime time;
    REQUIRE( time.updateTime( 240000 ) == 24 );
    REQUIRE( time.currentDay( ) == 2 );
    REQUIRE( time.hudText( ) == "00:2:85NC" );
    std::string menu;
    time.getTimeAsStr( menu );
    REQUIRE( time.hudText( ) == menu );
    time.updateTime( 3000 ); // 0.3 hours at ten seconds per hour
    const auto before = time.fractionalHour( );
    console.execute( "env.day_seconds 20" );
    REQUIRE( console.environment.sync == 1 );
    REQUIRE( time.fractionalHour( ) == before );
    REQUIRE( time.updateTime( 20000 ) == 24 );
    REQUIRE( time.currentDay( ) == 3 );
    console.execute( "env.hour_seconds 10" );
    REQUIRE( console.environment.daySeconds == 240 );
    REQUIRE( console.environment.sync == 1 );
    console.environment = saved;
}
