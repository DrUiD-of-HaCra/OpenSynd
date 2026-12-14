#pragma once
#include "fs-engine/enginecommon.h"
#include "fs-utils/environment.h"
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace fs_eng
{
using PaletteShades = std::array<std::array<uint32_t, 33>, 256>;

// Read the installed base-game HPAL files; never store original asset bytes here.
class WeatherPaletteBank
{
public:

    // Construct a palette from its original encoded colors.
    static bool decode( std::span<const uint8_t> bytes, Palette& result );

    // Load the mission palettes used to derive weather variants.
    void loadOriginals( );

    // Store the palette for the specified slot.
    void set( int id, const Palette& palette );

    // Check whether both base palettes for weather shading are present.
    bool available( ) const
    {
        return palettes_[4].has_value( ) && palettes_[5].has_value( );
    }

    // Return the palette revision used by cached shading.
    uint64_t revision( ) const
    {
        return revision_;
    }

    // Select the palette for the requested weather profile.
    Palette profile( fs_utl::Weather weather, const Palette& mission ) const;

private:
    std::array<std::optional<Palette>, 6> palettes_;
    bool attempted_ = false;
    uint64_t revision_ = 0;
};

// Shade each authored material using the selected palette BEFORE blending.
// Small per-profile ramps are cached; palette transitions never rebuild the
// 32K inverse-color map or nearest-color searches for every frame.
class WeatherPaletteLighting
{
public:

    // Prepare the colors used to shade this weather transition.
    void prepare( const Palette& source, const PaletteShades& authored, const WeatherPaletteBank& bank,
                  const fs_utl::EnvironmentView& view, int tint = -1 );

    // Look up the shaded palette color for the current weather.
    uint32_t color( uint8_t source, int shade, uint8_t emission, bool ground ) const;

private:
    Palette source_{ };
    const PaletteShades* authored_ = nullptr;
    std::array<std::unique_ptr<PaletteShades>, 11> ramps_;
    std::vector<uint32_t> displayed_;
    fs_utl::EnvironmentView previous_;
    uint64_t bankRevision_ = 0;
    int tint_ = -2;
    bool initialized_ = false;
};
}
