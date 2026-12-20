#pragma once
#include <bit>
#include <cmath>
#include <set>
#include <string_view>
#include <stdexcept>
#include "fs-utils/io/portablefile.h"

// Validate the complete immutable campaign snapshot before any live state changes.
// This checks the supported 1.0--1.4 layout, including all variable-length lists.
inline bool validateCampaignSave( const std::string& bytes )
{
    try
    {
        fs_utl::PortableFile in;
        in.open_to_read_bytes( bytes );
        auto require = []( bool value )
        {
            if ( !value )
            {
                throw std::runtime_error( "Invalid save" );
            }
        };
        auto u32 = [&]( )
        {
            const auto value = in.read32( );
            require( bool( in ) );
            return value;
        };
        auto u16 = [&]( )
        {
            const auto value = in.read16( );
            require( bool( in ) );
            return value;
        };
        auto u8 = [&]( )
        {
            const auto value = in.read8( );
            require( bool( in ) );
            return value;
        };
        auto text = [&]( int length )
        {
            in.read_string( length, false );
            require( bool( in ) );
        };
        const auto major = u8( );
        const auto minor = u8( );
        require( major == 1 && minor <= 4 );
        if ( minor == 0 )
        {
            in.set_system_endian( );
        }
        text( minor == 0 ? 25 : 31 ); // slot name
        text( minor == 0 ? 17 : 16 );
        text( minor == 0 ? 17 : 16 );
        u32( );
        const auto colour = u32( );
        require( minor < 3 || colour < 8 );
        u32( );
        u32( );
        require( u32( ) < 366 );
        require( u32( ) < 24 );
        for ( int country = 0; country < 50; ++country )
        {
            u32( );
            require( u32( ) <= 100 );
            require( u32( ) <= 5 );
            u32( );
            u32( );
            require( u32( ) <= 3 );
            const auto owner = u8( );
            require( minor < 2 || owner < 7 );
            u8( );
            u8( );
        }
        auto weapon = [&]( )
        {
            const auto type = u32( );
            require( type >= 1 && type <= 14 );
        };
        auto mod = [&]( )
        {
            require( u32( ) < 6 );
            require( u32( ) < 3 );
        };
        auto count = [&]( uint32_t maximum )
        {
            const auto value = u32( );
            require( value <= maximum );
            return value;
        };
        for ( auto n = count( 14 ); n; --n )
        {
            weapon( );
        }
        for ( auto n = count( 18 ); n; --n )
        {
            mod( );
        }
        u32( ); // next recruit name
        std::set<uint32_t> agents;
        for ( int slot = 0; slot < 18; ++slot )
        {
            const auto present = u8( );
            require( present <= 1 );
            if ( !present )
            {
                continue;
            }
            const auto id = u32( );
            require( id > 0 && id < 0x7fffffff && agents.insert( id ).second );
            text( minor == 0 ? 15 : 13 );
            require( u8( ) <= 1 );
            require( u8( ) <= 1 );
            u32( );
            for ( auto n = count( 6 ); n; --n )
            {
                mod( );
            }
            for ( auto n = count( 8 ); n; --n )
            {
                weapon( );
                u32( );
            }
        }
        for ( int slot = 0; slot < 4; ++slot )
        {
            const auto id = u32( );
            require( !id || agents.contains( id ) );
        }
        std::set<uint32_t> research;
        auto readResearch = [&]( )
        {
            const auto id = u32( );
            require( id > 0 && research.insert( id ).second );
            text( 15 );
            require( u32( ) <= 0x7fffffff );
            require( u32( ) <= 3 );
            const auto coeff = u16( );
            require( coeff == 65535 || coeff < 10 );
            const auto points = count( 100000 );
            require( coeff == 65535 || points > 0 );
            for ( uint32_t i = 0; i < points; ++i )
            {
                const auto percentage = in.read_float( );
                require( in && std::isfinite( percentage ) && percentage >= 0 && percentage <= 100 );
                require( u16( ) <= 32767 );
                const auto pointCoeff = u16( );
                require( pointCoeff == 65535 || pointCoeff < 10 );
            }
        };
        for ( auto n = count( 18 ); n; --n )
        {
            mod( );
            readResearch( );
        }
        for ( auto n = count( 14 ); n; --n )
        {
            weapon( );
            readResearch( );
        }
        const auto current = u32( );
        require( !current || research.contains( current ) );
        if ( minor >= 4 )
        {
            require( u8( ) < 50 );
            require( u8( ) <= 1 );
        }
        return static_cast<size_t>( in.offset( ) ) == bytes.size( );
    }
    catch ( const std::exception& )
    {
        return false;
    }
}
