#pragma once

#include "fs-engine/io/keys.h"

// Keep the four original OpenSynd shortcuts alongside the eight shifted slots.
inline int missionInventorySlot( fs_eng::FS_KeyCode key, bool shift )
{
    if ( !shift && key >= fs_eng::kKeyCode_F5 && key <= fs_eng::kKeyCode_F8 )
    {
        return static_cast<int>( key ) - static_cast<int>( fs_eng::kKeyCode_F5 );
    }
    return shift && key >= fs_eng::kKeyCode_F1 && key <= fs_eng::kKeyCode_F8
               ? static_cast<int>( key ) - static_cast<int>( fs_eng::kKeyCode_F1 )
               : -1;
}
