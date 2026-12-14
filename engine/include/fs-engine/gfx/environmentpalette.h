#pragma once
#include "fs-engine/enginecommon.h"
#include "fs-utils/environment.h"
#include <vector>

namespace fs_eng
{
// The input of grading is a palette entry, including after glow. Cache exact
// results lazily for all 256 emission strengths and both receiving surfaces.
class EnvironmentPalette
{
    Palette palette_{ };
    fs_utl::EnvironmentView view_;
    bool initialized_ = false;
    std::vector<uint32_t> colors_;

public:

    // Invalidate cached colors when the palette or environment changes.
    void prepare( const Palette& palette, const fs_utl::EnvironmentView& view )
    {
        bool changed = !initialized_ || view.enabled != view_.enabled || view.tint != view_.tint ||
                       view.fog != view_.fog || view.fogAmount != view_.fogAmount ||
                       view.snowCover != view_.snowCover || view.flash != view_.flash ||
                       (std::max)( 1.0, view.ambient ) != (std::max)( 1.0, view_.ambient );
        for ( int i = 0; i < 256 && !changed; ++i )
        {
            const auto a = palette[i];
            const auto b = palette_[i];
            changed = a.r != b.r || a.g != b.g || a.b != b.b;
        }
        if ( changed )
        {
            palette_ = palette;
            view_ = view;
            colors_.assign( 256 * 256 * 2, 0 );
            initialized_ = true;
        }
    }

    // Look up the graded color for this palette entry and emission level.
    uint32_t color( uint8_t index, uint8_t emission, bool ground )
    {
        auto& result = colors_[(size_t( ground ) * 256 + emission) * 256 + index];
        if ( !result )
        {
            const auto c = palette_[index];
            const auto rgb = view_.color( c.r, c.g, c.b, emission / 255.0, ground );
            result = 0xff000000u | (uint32_t( rgb[0] ) << 16) | (uint32_t( rgb[1] ) << 8) | rgb[2];
        }
        return result;
    }
};
}
