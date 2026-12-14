#pragma once
#include <array>
#include <istream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include "fs-engine/gfx/tile.h"

namespace fs_eng
{
enum class TileShadowKind : uint8_t
{
    None,
    Box,
    Floor,
    Roof,
    Rail,
    StairSN,
    StairNS,
    StairEW,
    StairWE,
    Auto
};

// Return the configuration name of a shadow shape.
inline const char* tileShadowName( TileShadowKind kind )
{
    constexpr const char* names[] = { "none",     "box",      "floor",    "roof",     "rail",
                                      "stair_sn", "stair_ns", "stair_ew", "stair_we", "auto" };
    return names[static_cast<int>( kind )];
}

// Decode a shadow shape from its configuration name.
inline TileShadowKind parseTileShadowKind( std::string_view name )
{
    for ( int i = 0; i <= static_cast<int>( TileShadowKind::Auto ); ++i )
    {
        if ( name == tileShadowName( static_cast<TileShadowKind>( i ) ) )
        {
            return static_cast<TileShadowKind>( i );
        }
    }
    throw std::invalid_argument(
        "Expected auto|none|box|floor|roof|rail|stair_sn|stair_ns|stair_ew|stair_we" );
}

// Test whether the shadow geometry describes a staircase.
inline bool shadowStair( TileShadowKind kind )
{
    return kind >= TileShadowKind::StairSN && kind <= TileShadowKind::StairWE;
}

// Sample the stair height at the given tile coordinates.
inline double shadowStairHeight( TileShadowKind kind, double x, double y )
{
    switch ( kind )
    {
        case TileShadowKind::StairSN:
            return 1 - y;
        case TileShadowKind::StairNS:
            return y;
        case TileShadowKind::StairEW:
            return x;
        case TileShadowKind::StairWE:
            return 1 - x;
        default:
            return 1;
    }
}

// Local presentation data, deliberately independent of COL01 gameplay types.
class TileShadowRules
{
public:

    // Initialize the tile shadow assignments.
    TileShadowRules( )
    {
        kinds_.fill( TileShadowKind::Auto );
    }

    // Look up the shadow shape assigned to this tile.
    TileShadowKind kind( int id, bool visible, Tile::EType type = Tile::kWall ) const
    {
        if ( !visible || id < 0 || id >= 256 )
        {
            return TileShadowKind::None;
        }
        if ( kinds_[id] != TileShadowKind::Auto )
        {
            return kinds_[id];
        }
        switch ( type )
        {
            case Tile::kSlopeSN:
                return TileShadowKind::StairSN;
            case Tile::kSlopeNS:
                return TileShadowKind::StairNS;
            case Tile::kSlopeEW:
                return TileShadowKind::StairEW;
            case Tile::kSlopeWE:
                return TileShadowKind::StairWE;
            case Tile::kRoof:
                return TileShadowKind::Roof;
            case Tile::kHandrailLight:
                return TileShadowKind::Rail;
            case Tile::kGround:
            case Tile::kRoadSideEW:
            case Tile::kRoadSideWE:
            case Tile::kRoadSideSN:
            case Tile::kRoadSideNS:
            case Tile::kRoadCurve:
            case Tile::kRoadPedCross:
            case Tile::kRoadMark:
                return TileShadowKind::Floor;
            default:
                return TileShadowKind::Box;
        }
    }

    // Assign a shadow geometry to the tile ID.
    void set( int id, TileShadowKind kind )
    {
        if ( id < 0 || id > 255 )
        {
            throw std::invalid_argument( "Tile ID must be 0..255" );
        }
        kinds_[id] = kind;
    }

    // Apply overrides atomically; malformed input never changes existing rules.
    void read( std::istream& input )
    {
        auto next = *this;
        std::array<bool, 256> seen{ };
        std::string line;
        int number = 0;
        while ( std::getline( input, line ) )
        {
            ++number;
            if ( number == 1 && line.starts_with( "\xEF\xBB\xBF" ) )
            {
                line.erase( 0, 3 );
            }
            line = line.substr( 0, line.find( '#' ) );
            std::istringstream row( line );
            row >> std::ws;
            if ( row.eof( ) )
            {
                continue;
            }
            int id;
            std::string kind;
            std::string extra;
            if ( !(row >> id >> kind) || (row >> extra) || id < 0 || id > 255 || seen[id] )
            {
                throw std::invalid_argument( "Invalid tile shadow rule at line " + std::to_string( number ) +
                                             ": expected unique ID(0..255) and shape" );
            }
            seen[id] = true;
            next.set( id, parseTileShadowKind( kind ) );
        }
        if ( input.bad( ) )
        {
            throw std::runtime_error( "Cannot read tile shadow rules" );
        }
        *this = next;
    }

private:
    std::array<TileShadowKind, 256> kinds_;
};
}
