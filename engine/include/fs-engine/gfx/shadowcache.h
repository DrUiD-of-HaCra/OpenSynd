#pragma once
#include "fs-engine/gfx/gridshadow.h"
#include <chrono>
#include <optional>

namespace fs_eng
{
// Visibility belongs to a source cell, not to a render frame or screen pixel.
// Z is finer than XY so ascending stairs does not jump by a whole storey.
struct ShadowSourceCell
{
    int x = 0;
    int y = 0;
    int height = 0;
    int radius = 0;
    int maxZ = 0;
    int space = 0;

    // Compare all fields that identify the cached source cell.
    bool operator==( const ShadowSourceCell& ) const = default;

    // Quantize the source position for shadow cache lookup.
    static ShadowSourceCell at( double x, double y, double z, int radius, int maxZ, int space )
    {
        return {
            int( std::floor( x ) ), int( std::floor( y ) ), int( std::round( z * 8 ) ), radius, maxZ, space };
    }
};
class ShadowCellCache
{
    struct Field
    {
        ShadowSourceCell key;
        GridShadowVolume grid;
        std::vector<uint8_t> evaluated;
    };
    struct Slot
    {
        std::optional<Field> ready;
        std::optional<Field> work;
    };
    std::array<Slot, 4> slots_;
    size_t next_ = 0;

public:
    size_t pending = 0;
    size_t updated = 0;

    // Discard completed fields and pending shadow work.
    void clear( )
    {
        slots_ = { };
        next_ = 0;
        pending = updated = 0;
    }

    // Return the completed field for this source slot, if available.
    const GridShadowVolume* grid( size_t slot ) const
    {
        return slots_[slot].ready ? &slots_[slot].ready->grid : nullptr;
    }

    // Advance pending visibility calculations within the frame budget.
    template <class Shape>
    void update( const std::array<std::optional<ShadowSourceCell>, 4>& sources,
                 const std::vector<FlatLightReceiver>& targets, int milliseconds, Shape shape )
    {
        pending = updated = 0;
        for ( size_t i = 0; i < 4; ++i )
        {
            if ( !sources[i] )
            {
                slots_[i] = { };
            }
        }
        // Identical source cells can share a completed visibility field.
        for ( size_t i = 0; i < 4; ++i )
        {
            if ( sources[i] && !slots_[i].ready )
            {
                for ( size_t j = 0; j < 4; ++j )
                {
                    if ( slots_[j].ready && slots_[j].ready->key == *sources[i] )
                    {
                        slots_[i].ready = slots_[j].ready;
                        break;
                    }
                }
            }
        }
        using Clock = std::chrono::steady_clock;
        const auto deadline = Clock::now( ) + std::chrono::milliseconds( milliseconds );
        // Fair rotation. Only one source is worked on in this frame; its job
        // can span frames. Finish the captured position even during movement,
        // then catch up, avoiding starvation from continuously changing input.
        for ( size_t n = 0; n < 4; ++n )
        {
            const size_t i = (next_+n) % 4;
            if ( !sources[i] )
            {
                continue;
            }
            auto& slot = slots_[i];
            if ( !slot.work && (!slot.ready || !(slot.ready->key == *sources[i])) )
            {
                const auto k = *sources[i];
                Field f;
                f.key = k;
                f.grid = makeLayeredGridShadows( k.x + 0.5, k.y + 0.5, k.height / 8.0, k.radius, k.maxZ,
                                                 k.space, shape, false );
                f.evaluated.resize( f.grid.visible.size( ) );
                slot.work = std::move( f );
            }
            auto& field = slot.work ? *slot.work : *slot.ready;
            auto& g = field.grid;
            bool incomplete = false;
            for ( const auto r : targets )
            {
                const int index = g.index( r.x, r.y, r.z );
                if ( index < 0 || field.evaluated[index] )
                {
                    continue;
                }
                if ( updated && Clock::now( ) >= deadline )
                {
                    incomplete = true;
                    break;
                }
                castGridVolumeCell( g, r.x, r.y, r.z );
                field.evaluated[index] = 1;
                ++updated;
            }
            if ( !updated && !slot.work )
            {
                continue;
            }
            if ( !incomplete && slot.work )
            {
                slot.ready = std::move( slot.work );
                slot.work.reset( );
            }
            next_ = (i+1) % 4;
            break;
        }
        for ( size_t i = 0; i < 4; ++i )
        {
            if ( sources[i] )
            {
                const auto& slot = slots_[i];
                bool dirty = slot.work || !slot.ready || !(slot.ready->key == *sources[i]);
                if ( !dirty )
                {
                    for ( const auto r : targets )
                    {
                        const int index = slot.ready->grid.index( r.x, r.y, r.z );
                        if ( index >= 0 && !slot.ready->evaluated[index] )
                        {
                            dirty = true;
                            break;
                        }
                    }
                }
                pending += dirty;
            }
        }
    }
};
}
