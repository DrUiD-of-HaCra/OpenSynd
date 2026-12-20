/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2024-2025  Benoit Blancard <benblan@users.sourceforge.net>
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

#include "fs-engine/gfx/animationloader.h"
#include <fstream>
#include <sstream>
#include <charconv>
#include <vector>

#include "fs-utils/log/log.h"
#include "fs-utils/io/file.h"
#include "fs-engine/enginecommon.h"
#include "fs-engine/gfx/animationmanager.h"

namespace fs_eng {

void OriginalFilesAnimationLoader::loadAnimations(AnimationManager &pAnimMgr) {
    size_t size;
    uint8_t *data;
    const int8_t kNbOf8bitsblockInElementStruct = 10;
    const int8_t kNbOf8bitsblockInFrameStruct = 8;
    const int8_t kNbOf8bitsblockInIndexStruct = 2;

    // Load Sprite Frame Element
    data = fs_utl::File::loadOriginalFile("HELE-0.ANI", size);
    if (data == nullptr || size % kNbOf8bitsblockInElementStruct != 0) {
        throw InitializationFailedException("Error in reading file HELE-0.ANI");
    }
    for (unsigned int i = 0; i < size / kNbOf8bitsblockInElementStruct; i++) {
        GameSpriteFrameElement e;
        uint8_t *elementStart = data + i * kNbOf8bitsblockInElementStruct;
        e.sprite = fs_utl::READ_LE_UINT16(elementStart);
        assert(e.sprite % 6 == 0);
        e.sprite /= 6;
        e.off_x = fs_utl::READ_LE_INT16(elementStart + 2);
        e.off_y = fs_utl::READ_LE_INT16(elementStart + 4);
        e.flipped =
            (fs_utl::READ_LE_UINT16(elementStart + 6)) != 0 ? true : false;
        e.nextElement = fs_utl::READ_LE_UINT16(elementStart + 8);
        assert(e.nextElement < size / kNbOf8bitsblockInElementStruct);
        pAnimMgr.addFrameElement(e);
    }
    delete[] data;

    // Load sprite frame
    data = fs_utl::File::loadOriginalFile("HFRA-0.ANI", size);
    if (data == nullptr || size % 8 != 0) {
        throw InitializationFailedException("Error in reading file HFRA-0.ANI");
    }
    for (size_t i = 0; i < size / kNbOf8bitsblockInFrameStruct; i++) {
        uint8_t *elementStart = data + i * kNbOf8bitsblockInFrameStruct;
        GameSpriteFrame frame;
        frame.firstElement = fs_utl::READ_LE_UINT16(elementStart);
        frame.width = *(elementStart + 2);
        frame.height = *(elementStart + 3);
        frame.flags = fs_utl::READ_LE_UINT16(elementStart + 4);
        frame.nextFrame = fs_utl::READ_LE_UINT16(elementStart + 6);
        assert(frame.nextFrame < size / kNbOf8bitsblockInFrameStruct);
        pAnimMgr.addFrame(frame);
    }
    delete[] data;

    // Load index
    data = fs_utl::File::loadOriginalFile("HSTA-0.ANI", size);
    if (data == nullptr || size % 2 != 0) {
        throw InitializationFailedException("Error in reading file HSTA-0.ANI");
    }
    for (size_t i = 0; i < size / kNbOf8bitsblockInIndexStruct; i++) {
        pAnimMgr.addFramesAnimation(fs_utl::READ_LE_UINT16(data + i*kNbOf8bitsblockInIndexStruct));
    }
    delete[] data;
}
    
/*!
 * Custom files must be in the same directory as original files.
 * @param pAnimMgr 
 */
namespace
{

// Read a numeric field from the animation definition.
template <class T> void readNumber( std::istringstream& row, T& value )
{
    std::string token;
    if ( !(row >> token) )
    {
        throw InitializationFailedException( "Missing animation field" );
    }
    const auto result = std::from_chars( token.data( ), token.data( ) + token.size( ), value );
    if ( result.ec != std::errc{ } || result.ptr != token.data( ) + token.size( ) )
    {
        throw InitializationFailedException( "Invalid animation number: " + token );
    }
}

// Read frame descriptions from the animation input.
template <class Consumer> void readAnimationRows( const char* name, Consumer consume )
{
    std::ifstream input( fs_utl::File::getOriginalDataFullPath( name, false ) );
    if ( !input )
    {
        throw InitializationFailedException( std::string( "Cannot read " ) + name );
    }
    std::string line;
    size_t lineNumber = 0;
    while ( std::getline( input, line ) )
    {
        ++lineNumber;
        std::istringstream row( line );
        row >> std::ws;
        if ( row.eof( ) || row.peek( ) == '#' )
        {
            continue;
        }
        try
        {
            consume( row );
            row >> std::ws;
            if ( !row.eof( ) && row.peek( ) != '#' )
            {
                throw InitializationFailedException( "Unexpected animation fields" );
            }
        }
        catch ( const InitializationFailedException& error )
        {
            throw InitializationFailedException( std::string( name ) + ":" + std::to_string( lineNumber ) +
                                                 ": " + error.what( ) );
        }
    }
    if ( input.bad( ) )
    {
        throw InitializationFailedException( std::string( "Read failed: " ) + name );
    }
}
}

// Load the custom animation definitions.
void CustomFilesAnimationLoader::loadAnimations( AnimationManager& pAnimMgr )
{
    std::vector<GameSpriteFrameElement> elements;
    std::vector<GameSpriteFrame> frames;
    std::vector<uint16_t> indices;
    readAnimationRows( "HELE-0.TXT",
                       [&]( std::istringstream& row )
                       {
                           GameSpriteFrameElement element;
                           readNumber( row, element.sprite );
                           readNumber( row, element.off_x );
                           readNumber( row, element.off_y );
                           std::string flipped;
                           if ( !(row >> flipped) || flipped.size( ) != 1 )
                           {
                               throw InitializationFailedException( "Invalid flip field" );
                           }
                           element.flipped = flipped == "f";
                           readNumber( row, element.nextElement );
                           elements.push_back( element );
                       } );
    readAnimationRows( "HFRA-0.TXT",
                       [&]( std::istringstream& row )
                       {
                           GameSpriteFrame frame;
                           readNumber( row, frame.firstElement );
                           readNumber( row, frame.width );
                           readNumber( row, frame.height );
                           readNumber( row, frame.flags );
                           readNumber( row, frame.nextFrame );
                           frames.push_back( frame );
                       } );
    readAnimationRows( "HSTA-0.TXT",
                       [&]( std::istringstream& row )
                       {
                           uint16_t index = 0;
                           readNumber( row, index );
                           indices.push_back( index );
                       } );
    for ( const auto& element : elements )
    {
        if ( element.sprite < 0 || element.nextElement >= elements.size( ) )
        {
            throw InitializationFailedException( "Animation element reference out of range" );
        }
    }
    for ( const auto& frame : frames )
    {
        if ( frame.firstElement >= elements.size( ) || frame.nextFrame >= frames.size( ) || frame.width < 0 ||
             frame.height < 0 )
        {
            throw InitializationFailedException( "Animation frame reference out of range" );
        }
    }
    for ( const auto index : indices )
    {
        if ( index >= frames.size( ) )
        {
            throw InitializationFailedException( "Animation index out of range" );
        }
    }
    for ( const auto& element : elements )
    {
        pAnimMgr.addFrameElement( element );
    }
    for ( const auto& frame : frames )
    {
        pAnimMgr.addFrame( frame );
    }
    for ( const auto index : indices )
    {
        pAnimMgr.addFramesAnimation( index );
    }
}

}
