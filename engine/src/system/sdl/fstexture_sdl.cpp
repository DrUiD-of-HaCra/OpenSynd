/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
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

#include "fstexture_sdl.h"
#include "fs-engine/gfx/gridshadow.h"
#include "fs-engine/gfx/emissive.h"
#include "fs-engine/gfx/foreground.h"

#include <format>

#include "fs-utils/log/log.h"

namespace fs_eng {

// Return the CPU-side texture used for pixel sampling.
SDL_Texture* FSTextureSDL::cpuTexture( )
{
    const auto& frame = CpuMapFrame::active;
    if ( cpuOwner_.lock( ) != frame )
    {
        if ( cpuTexture_ && !cpuOwner_.expired( ) )
        {
            SDL_DestroyTexture( cpuTexture_ );
        }
        cpuTexture_ = nullptr;
        cpuOwner_ = frame;
    }
    if ( !cpuTexture_ )
    {
        if ( !pSurface_ )
        {
            throw InitializationFailedException( "CPU map requires a retained source surface" );
        }
        cpuTexture_ = SDL_CreateTextureFromSurface( frame->renderer, pSurface_ );
        if ( !cpuTexture_ )
        {
            throw InitializationFailedException( SDL_GetError( ) );
        }
    }
    Uint8 r;
    Uint8 g;
    Uint8 b;
    Uint8 alpha;
    SDL_BlendMode blend;
    SDL_GetTextureColorMod( pTexture_, &r, &g, &b );
    SDL_GetTextureAlphaMod( pTexture_, &alpha );
    SDL_GetTextureBlendMode( pTexture_, &blend );
    SDL_SetTextureColorMod( cpuTexture_, r, g, b );
    SDL_SetTextureAlphaMod( cpuTexture_, alpha );
    SDL_SetTextureBlendMode( cpuTexture_, blend );
    return cpuTexture_;
}

// Draw the texture with foreground cutouts applied.
bool FSTextureSDL::renderForeground( Point2D src, Point2D dst, int width, int height, int ratio,
                                     bool flipped )
{
    auto* frame = ForegroundFrame::active;
    if ( !frame || !frame->scenery || !pSurface_ || pSurface_->format->BytesPerPixel != 1 || ratio <= 0 )
    {
        return false;
    }
    const int w = width * ratio;
    const int h = height * ratio;
    bool overlaps = false;
    for ( const auto& a : frame->agents )
    {
        if ( frame->eligible( a ) && dst.x < a.x + 48 && dst.x + w > a.x - 48 && dst.y < a.y + 32 &&
             dst.y + h > a.y - 32 )
        {
            overlaps = true;
        }
    }
    if ( !overlaps )
    {
        return false;
    }
    Uint32 key;
    const bool keyed = SDL_GetColorKey( pSurface_, &key ) == 0;
    foregroundPixels_.assign( size_t( w ) * h, 0 );
    bool removed = false;
    for ( int y = 0; y < h; ++y )
    {
        for ( int x = 0; x < w; ++x )
        {
            const int sx = src.x + (flipped ? width - 1 - x / ratio : x / ratio);
            const int sy = src.y + y / ratio;
            if ( sx < 0 || sy < 0 || sx >= pSurface_->w || sy >= pSurface_->h )
            {
                continue;
            }
            const auto pixel = static_cast<const uint8_t*>( pSurface_->pixels )[sy * pSurface_->pitch + sx];
            if ( keyed && pixel == key )
            {
                continue;
            }
            frame->observe( dst.x + x, dst.y + y );
            if ( frame->removes( dst.x + x, dst.y + y ) )
            {
                removed = true;
                continue;
            }
            const auto c = pSurface_->format->palette->colors[pixel];
            foregroundPixels_[size_t( y ) * w + x] =
                0xff000000u | (Uint32( c.r ) << 16) | (Uint32( c.g ) << 8) | c.b;
        }
    }
    if ( !removed )
    {
        return false;
    }
    if ( const auto& cpu = CpuMapFrame::active )
    {
        auto* surface = SDL_CreateRGBSurfaceWithFormatFrom( foregroundPixels_.data( ), w, h, 32, w * 4,
                                                            SDL_PIXELFORMAT_ARGB8888 );
        auto* texture = surface ? SDL_CreateTextureFromSurface( cpu->renderer, surface ) : nullptr;
        if ( !texture )
        {
            if ( surface )
            {
                SDL_FreeSurface( surface );
            }
            throw InitializationFailedException( SDL_GetError( ) );
        }
        Uint8 r;
        Uint8 g;
        Uint8 b;
        Uint8 alpha;
        SDL_GetTextureColorMod( pTexture_, &r, &g, &b );
        SDL_GetTextureAlphaMod( pTexture_, &alpha );
        SDL_SetTextureBlendMode( texture, SDL_BLENDMODE_BLEND );
        SDL_SetTextureColorMod( texture, r, g, b );
        SDL_SetTextureAlphaMod( texture, alpha );
        const SDL_Rect destination{ dst.x, dst.y, w, h };
        const int status = SDL_RenderCopy( cpu->renderer, texture, nullptr, &destination );
        SDL_DestroyTexture( texture );
        SDL_FreeSurface( surface );
        if ( status != 0 )
        {
            throw InitializationFailedException( SDL_GetError( ) );
        }
        if ( !cpu->verify )
        {
            return true;
        }
    }
    if ( !foregroundTexture_ || foregroundWidth_ < w || foregroundHeight_ < h )
    {
        if ( foregroundTexture_ )
        {
            SDL_DestroyTexture( foregroundTexture_ );
        }
        foregroundWidth_ = w;
        foregroundHeight_ = h;
        foregroundTexture_ =
            SDL_CreateTexture( pRenderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h );
        if ( !foregroundTexture_ )
        {
            frame->scenery = false;
            return false;
        }
        SDL_SetTextureBlendMode( foregroundTexture_, SDL_BLENDMODE_BLEND );
    }
    const SDL_Rect source{ 0, 0, w, h };
    const SDL_Rect destination{ dst.x, dst.y, w, h };
    if ( SDL_UpdateTexture( foregroundTexture_, &source, foregroundPixels_.data( ), w * sizeof(Uint32) ) !=
         0 )
    {
        frame->scenery = false;
        return false;
    }
    Uint8 r;
    Uint8 g;
    Uint8 b;
    Uint8 alpha;
    SDL_GetTextureColorMod( pTexture_, &r, &g, &b );
    SDL_GetTextureAlphaMod( pTexture_, &alpha );
    SDL_SetTextureColorMod( foregroundTexture_, r, g, b );
    SDL_SetTextureAlphaMod( foregroundTexture_, alpha );
    if ( SDL_RenderCopy( pRenderer_, foregroundTexture_, &source, &destination ) == 0 )
    {
        return true;
    }
    frame->scenery = false;
    return false;
}

// Mark the texture's opaque pixels with the current light receiver.
void FSTextureSDL::stampObjectReceiver( Point2D src, Point2D dst, int width, int height, int ratio,
                                        bool flipped )
{
    auto* scope = FlatObjectReceiverScope::active;
    auto* emission = EmissionFrame::active;
    auto* tile = FlatTileReceiverScope::active;
    if ( (!scope && !emission && (!tile || !tile->pixels)) || !pSurface_ ||
         pSurface_->format->BytesPerPixel != 1 || ratio <= 0 )
    {
        return;
    }
    Uint32 key;
    const bool keyed = SDL_GetColorKey( pSurface_, &key ) == 0;
    const auto sampling = tile ? tile->sampling : scope ? scope->sampling : emission->sampling;
    const int left = sampling.firstX( (std::max)( 129, dst.x ) );
    const int top = sampling.firstY( (std::max)( 0, dst.y ) );
    const int targetWidth = tile ? tile->width : scope ? scope->width : emission->width;
    const int targetHeight = tile ? tile->height : scope ? scope->height : emission->height;
    const int right = (std::min)( 129 + (targetWidth-129) * sampling.step, dst.x + width * ratio );
    const int bottom = (std::min)( targetHeight * sampling.step, dst.y + height * ratio );
    // Sampling may hide a one-pixel lamp, but its local light must remain
    // stable while the camera pans. Observe skipped emissive texels only for
    // fixtures that contribute a local source; ownership/masks stay reduced.
    auto* draw = EmissionDrawScope::active;
    if ( sampling.step > 1 && emission && emission->local && draw && draw->rule && draw->rule->radius > 0 )
    {
        for ( int y = (std::max)( 0, dst.y ); y < bottom; ++y )
        {
            for ( int x = (std::max)( 129, dst.x ); x < right; ++x )
            {
                if ( sampling.firstX( x ) == x && sampling.firstY( y ) == y )
                {
                    continue;
                }
                const int sx =
                    src.x + (flipped ? width - 1 - (x-dst.x) / ratio : (x-dst.x) / ratio);
                const int sy = src.y + (y-dst.y) / ratio;
                if ( sx < 0 || sy < 0 || sx >= pSurface_->w || sy >= pSurface_->h )
                {
                    continue;
                }
                const auto pixel =
                    static_cast<const uint8_t*>( pSurface_->pixels )[sy * pSurface_->pitch + sx];
                if ( (!keyed || pixel != key) &&
                     (!ForegroundFrame::active || !ForegroundFrame::active->removes( x, y )) )
                {
                    draw->stamp( x, y, pixel, sx - src.x, sy - src.y );
                }
            }
        }
    }
    if ( tile && ratio == 1 && !flipped && width == 64 && height == 48 )
    {
        auto* foreground = ForegroundFrame::active;
        bool cutout = false;
        if ( foreground )
        {
            for ( const auto& a : foreground->agents )
            {
                if ( a.strength > 0 && foreground->eligible( a ) && dst.x < a.x + 48 &&
                     dst.x + 64 > a.x - 48 && dst.y < a.y + 32 && dst.y + 48 > a.y - 32 )
                {
                    cutout = true;
                }
            }
        }
        const auto* source = static_cast<const uint8_t*>( pSurface_->pixels );
        for ( int y = top, ry = sampling.targetY( top ); y < bottom; y += sampling.step, ++ry )
        {
            const int ly = y - dst.y;
            const auto opaque = tile->tile->opaqueRow( ly );
            const auto* sourceRow = source + (src.y+ly) * pSurface_->pitch + src.x;
            auto* receiverRow = tile->pixels ? tile->pixels->data( ) + size_t( ry ) * targetWidth : nullptr;
            auto* emissionRow = emission ? emission->mask.data( ) + size_t( ry ) * targetWidth : nullptr;
            for ( int x = left, rx = sampling.targetX( left ); x < right; x += sampling.step, ++rx )
            {
                const int lx = x - dst.x;
                const bool owns = receiverRow && ((opaque >> lx) & 1);
                const auto color = sourceRow[lx];
                const bool draws = emissionRow && (!keyed || color != key);
                if ( (!owns && !draws) || (cutout && foreground->removes( x, y )) )
                {
                    continue;
                }
                if ( owns )
                {
                    receiverRow[rx] =
                        cachedTileLightReceiver( tile->x, tile->y, tile->z, lx, ly, tile->kind );
                }
                if ( draws )
                {
                    emissionRow[rx] = draw && draw->rule ? draw->stamp( x, y, color, lx, ly ) : 0;
                    // A displayed replacement may cover a pixel outside the
                    // original tile's ownership mask; it still replaces its glow kind.
                    if ( receiverRow )
                    {
                        receiverRow[rx].projectile = false;
                    }
                }
            }
        }
        return;
    }
    for ( int y = top, ry = sampling.targetY( top ); y < bottom; y += sampling.step, ++ry )
    {
        const size_t row = size_t( ry ) * targetWidth;
        for ( int x = left, rx = sampling.targetX( left ); x < right; x += sampling.step, ++rx )
        {
            const int sx = src.x + (flipped ? width - 1 - (x-dst.x) / ratio : (x-dst.x) / ratio);
            const int sy = src.y + (y-dst.y) / ratio;
            if ( sx < 0 || sy < 0 || sx >= pSurface_->w || sy >= pSurface_->h )
            {
                continue;
            }
            const auto pixel = static_cast<const uint8_t*>( pSurface_->pixels )[sy * pSurface_->pitch + sx];
            if ( !keyed || pixel != key )
            {
                if ( ForegroundFrame::active && ForegroundFrame::active->removes( x, y ) )
                {
                    continue;
                }
                const size_t index = row + rx;
                if ( scope )
                {
                    (*scope->pixels)[index] = scope->receiver;
                }
                else if ( tile && tile->pixels )
                {
                    (*tile->pixels)[index].projectile = false;
                }
                if ( emission )
                {
                    emission->mask[index] =
                        EmissionDrawScope::active
                            ? EmissionDrawScope::active->stamp( x, y, pixel, sx - src.x, sy - src.y )
                            : 0;
                }
            }
        }
    }
}

/*!
 * @brief 
 * @param pRenderer 
 */
FSTextureSDL::FSTextureSDL(SDL_Renderer *pRenderer) {
    pRenderer_ = pRenderer;
    pSurface_ = nullptr;
    pTexture_ = nullptr;
    pFormat_ = nullptr; 
    width_ = 0;
    height_ = 0;
}

/*!
 * @brief 
 */
FSTextureSDL::~FSTextureSDL() {
    if ( foregroundTexture_ )
    {
        SDL_DestroyTexture( foregroundTexture_ );
    }
    freeSurface();
    freeTexture();
    pRenderer_ = nullptr;
}

/*!
 * @brief 
 */
void FSTextureSDL::freeSurface() {
    if( pSurface_ != NULL ) {
        SDL_FreeSurface(pSurface_);
        pSurface_ = NULL;
        width_ = 0;
        height_ = 0;
    }
}

/*!
 * @brief 
 */
void FSTextureSDL::freeTexture() {
    if ( cpuTexture_ && !cpuOwner_.expired( ) )
    {
        SDL_DestroyTexture( cpuTexture_ );
    }
    cpuTexture_ = nullptr;
    cpuOwner_.reset( );
    if( pTexture_ != NULL ) {
        SDL_DestroyTexture( pTexture_ );
        pTexture_ = NULL;
    }

    if (pFormat_ != nullptr) {
        SDL_FreeFormat(pFormat_);
        pFormat_ = nullptr;
    }
}

/*!
 * @brief 
 * @param src 
 * @param dst 
 * @param width 
 * @param height 
 */
void FSTextureSDL::render(Point2D src, Point2D dst, int width, int height) {
    const bool foreground = renderForeground( src, dst, width, height, 1, false );
    stampObjectReceiver( src, dst, width, height, 1, false );
    if ( foreground )
    {
        return;
    }
    //Set rendering space and render to screen
    SDL_Rect renderQuad = { dst.x, dst.y, width, height };
    SDL_Rect tileQuad = { src.x, src.y, width, height };
    if ( const auto& cpu = CpuMapFrame::active )
    {
        if ( SDL_RenderCopy( cpu->renderer, cpuTexture( ), &tileQuad, &renderQuad ) != 0 )
        {
            throw InitializationFailedException( SDL_GetError( ) );
        }
        if ( !cpu->verify )
        {
            return;
        }
    }
    if (!SDL_RenderCopy( pRenderer_, pTexture_, &tileQuad, &renderQuad )) {
        //printf("Failed to copy: %s\n", SDL_GetError());
    }
}

void FSTextureSDL::renderStretch(Point2D src, Point2D dst, int width, int height, int ratio) {
    const bool foreground = renderForeground( src, dst, width, height, ratio, false );
    stampObjectReceiver( src, dst, width, height, ratio, false );
    if ( foreground )
    {
        return;
    }
    //Set rendering space and render to screen
    SDL_Rect renderQuad = { dst.x, dst.y, width*ratio, height*ratio };
    SDL_Rect tileQuad = { src.x, src.y, width, height};
    if ( const auto& cpu = CpuMapFrame::active )
    {
        if ( SDL_RenderCopy( cpu->renderer, cpuTexture( ), &tileQuad, &renderQuad ) != 0 )
        {
            throw InitializationFailedException( SDL_GetError( ) );
        }
        if ( !cpu->verify )
        {
            return;
        }
    }
    if (!SDL_RenderCopy( pRenderer_, pTexture_, &tileQuad, &renderQuad )) {
        //printf("Failed to copy: %s\n", SDL_GetError());
    }
}

/*!
 * Render a texture clip to a destination rect and position with possible ratio and horizontal flip.
 * @param src Origin of the clip in source texture
 * @param dst Position on the screen to copy the texture
 * @param destWidth Width of destination
 * @param destHeight Height of destination
 * @param ratio A multiplication factor that change the size of destination rect
 * @param flipped True means to flip the texture in horizontal
 */
void FSTextureSDL::renderExtended(Point2D src, Point2D dst, int width, int height, int ratio, bool flipped) {
    const bool foreground = renderForeground( src, dst, width, height, ratio, flipped );
    stampObjectReceiver( src, dst, width, height, ratio, flipped );
    if ( foreground )
    {
        return;
    }
    //Set rendering space and render to screen
    SDL_Rect renderQuad = { dst.x, dst.y, width*ratio, height*ratio };
    SDL_Rect tileQuad = { src.x, src.y, width, height};
    SDL_RendererFlip flip = flipped ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE;
    if ( const auto& cpu = CpuMapFrame::active )
    {
        if ( SDL_RenderCopyEx( cpu->renderer, cpuTexture( ), &tileQuad, &renderQuad, 0, nullptr, flip ) != 0 )
        {
            throw InitializationFailedException( SDL_GetError( ) );
        }
        if ( !cpu->verify )
        {
            return;
        }
    }
    if (!SDL_RenderCopyEx( pRenderer_, pTexture_, &tileQuad, &renderQuad, 0, NULL, flip )) {
        //printf("Failed to copy: %s\n", SDL_GetError());
    }
}

/*!
 * Render this texture as a whole to the target at position (0,0) and with the given size.
 * @param destWidth Width of destination
 * @param destHeight Height of destination
 */
void FSTextureSDL::renderFullTextureStrech(int destWidth, int destHeight) {
    //Set rendering space and render to screen
    SDL_Rect renderQuad = { 0, 0, destWidth, destHeight };
    SDL_Rect tileQuad = { 0, 0, width_, height_};
    if (!SDL_RenderCopy( pRenderer_, pTexture_, &tileQuad, &renderQuad )) {
        //printf("Failed to copy: %s\n", SDL_GetError());
    }
}

/*!
 * Create a texture with pixel format of RGBA8888 for a stream access.
 * The resulting format of the texture is kept in pFormat_ member.
 * @param width Width of the new texture
 * @param height Height of the new texture
 * @return true if creation is ok
 */
bool FSTextureSDL::createStreamingTexture(int width, int height) {
    freeTexture();
    
    pTexture_ = SDL_CreateTexture(pRenderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STREAMING, width, height);
    if (pTexture_ == nullptr) {
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "createStreamingTexture", ("Critical error, Could create texture! SDL Error : %s", SDL_GetError()))
    }

    width_ = width;
    height_ = height;
    pFormat_ = SDL_AllocFormat(SDL_PIXELFORMAT_RGBA8888);

    return pTexture_ != nullptr;
}

/*!
 * Update the whole texture with the given pixels.
 * Pixels are expected to be index in the given color palette.
 * @param pixels 
 * @param colorPalette_ 
 * @return 
 */
bool FSTextureSDL::updateStreamingTexture(const uint8_t *pixels, const fs_eng::Palette &colorPalette) {
    int pitch;
    Uint32 *destPixels;
    if (SDL_LockTexture(pTexture_, nullptr, (void **)&destPixels, &pitch)) {
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "updateStreamingTexture", ("Critical error, Could not lock texture! SDL Error : %s", SDL_GetError()))
        return false;
    }

    const uint8_t *srcPixels = pixels;

    for (int i = 0; i < width_ * height_; i++) {
        uint8_t index = srcPixels[i];
        fs_eng::FSColor color = colorPalette[index];

        destPixels[i] = SDL_MapRGBA(pFormat_, color.r, color.g, color.b, color.a);
    }

    SDL_UnlockTexture(pTexture_);

    return true;
}

/*!
 * @brief 
 * @param width 
 * @param height 
 * @return 
 */
void FSTextureSDL::createRenderTargetTexture(int width, int height) {
    freeTexture();

    pTexture_ = SDL_CreateTexture(pRenderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, width, height);
    if (pTexture_ == nullptr) {
        throw InitializationFailedException(std::format("Critical error, Could not create texture! SDL Error : %s", SDL_GetError()));
    }

    width_ = width;
    height_ = height;
    pFormat_ = SDL_AllocFormat(SDL_PIXELFORMAT_RGBA8888);
}

/*!
 * Set this texture to be the target
 * @return true if operation succeeded
 */
// Save target pixels before a display change can invalidate GPU target contents.
bool FSTextureSDL::backupRenderTarget( )
{
    if ( !pTexture_ || width_ <= 0 || height_ <= 0 )
    {
        return false;
    }
    targetBackup_.resize( static_cast<size_t>( width_ ) * height_ );
    SDL_Texture* previous = SDL_GetRenderTarget( pRenderer_ );
    if ( !pTexture_ || SDL_SetRenderTarget( pRenderer_, pTexture_ ) != 0 )
    {
        return false;
    }
    const bool saved = SDL_RenderReadPixels( pRenderer_, nullptr, SDL_PIXELFORMAT_ARGB8888,
                                             targetBackup_.data( ), width_ * sizeof( Uint32 ) ) == 0;
    const bool restored = SDL_SetRenderTarget( pRenderer_, previous ) == 0;
    return saved && restored;
}

// Restore cached pixels through a static texture after resizing or fullscreen changes.
bool FSTextureSDL::restoreRenderTarget( )
{
    if ( targetBackup_.empty( ) )
    {
        return false;
    }
    SDL_Texture* copy = SDL_CreateTexture( pRenderer_, SDL_PIXELFORMAT_ARGB8888,
                                           SDL_TEXTUREACCESS_STATIC, width_, height_ );
    if ( !copy )
    {
        return false;
    }
    SDL_Texture* previous = SDL_GetRenderTarget( pRenderer_ );
    bool restored = SDL_UpdateTexture( copy, nullptr, targetBackup_.data( ), width_ * sizeof( Uint32 ) ) == 0;
    restored = restored && SDL_SetTextureBlendMode( copy, SDL_BLENDMODE_NONE ) == 0;
    restored = restored && SDL_SetRenderTarget( pRenderer_, pTexture_ ) == 0;
    if ( restored )
    {
        restored = SDL_RenderSetScale( pRenderer_, 1, 1 ) == 0 &&
                   SDL_RenderSetViewport( pRenderer_, nullptr ) == 0 &&
                   SDL_RenderSetClipRect( pRenderer_, nullptr ) == 0 &&
                   SDL_RenderCopy( pRenderer_, copy, nullptr, nullptr ) == 0;
    }
    const bool targetRestored = SDL_SetRenderTarget( pRenderer_, previous ) == 0;
    SDL_DestroyTexture( copy );
    return restored && targetRestored;
}

bool FSTextureSDL::setAsRenderTarget() {
    if (SDL_SetRenderTarget( pRenderer_, pTexture_ )) {
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "setAsRenderTarget", ("Critical error, Could not set target texture! SDL Error : %s", SDL_GetError()))
        return false;
    }

    return true;
}

/*!
 * Copy an array of pixel in the surface stored inside this class.
 * The surface is an 8 bits pixel so an empty palette is created.
 * @param srcPixels Array of pixel. Must be the same size as width and height
 * @param width Width of the surface
 * @param height Height of the surface
 * @param colorKey The index in the palette of the color key to use
 * @return True if import is ok
 */
bool FSTextureSDL::create8bitsSurfaceFromData(const uint8_t *srcPixels, int width, int height, uint8_t colorKey) {
    LOG(Log::k_FLG_GFX, "FSTextureSDL", "importSurface", ("Importing pixels in surface..."))
    bool res = true;
    // Initialize an indexed surface
    freeSurface();
    pSurface_ = SDL_CreateRGBSurface(0, width, height, 8, 0, 0, 0, 0);
    if (pSurface_ == nullptr) {
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "importSurface", ("Critical error, Tileset surface could not be created! SDL Error : %s", SDL_GetError()))
        return false;
    }
    width_ = width;
    height_ = height;

    if (SDL_MUSTLOCK(pSurface_) && !SDL_LockSurface(pSurface_)) {
        res = false;
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "importSurface", ("Critical error, Could not lock surface! SDL Error : %s", SDL_GetError()))
    }

    if (res) {
        Uint8 *dstPixels = (Uint8 *) (pSurface_->pixels);
        for (int i = 0; i < width * height; i++) {
            dstPixels[i] = srcPixels[i];
        }

        if (SDL_MUSTLOCK(pSurface_)) {
            SDL_UnlockSurface(pSurface_);
        }
    }
    // Set the color at given index in the palette as a transparent color
    SDL_SetColorKey(pSurface_, SDL_TRUE, colorKey);
    
    return res;
}

/*!
 * Sets a new palette. This texture must have been created with create8bitsSurfaceFromData().
 * @param palette A palette of color
 * @return True if everything is ok
 */
bool FSTextureSDL::setPalette(const fs_eng::Palette &palette) {
    SDL_Color sdlPalette[fs_eng::kPaletteMaxColor];
    size_t i = 0;

    for (const auto& color : palette) {
        sdlPalette[i].r = color.r;
        sdlPalette[i].g = color.g;
        sdlPalette[i].b = color.b;
        sdlPalette[i].a = 0xFF;
        i++;
    }

    if (SDL_SetPaletteColors(pSurface_->format->palette, sdlPalette, 0, fs_eng::kPaletteMaxColor)) {
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "setPalette", ("Could not set palette with %i colors! SDL Error : %s", fs_eng::kPaletteMaxColor, SDL_GetError()))
        return false;
    }
    return true;
}

void FSTextureSDL::setColorInPalette(int index, fs_eng::FSColor color) {
    SDL_Color newColor {color.r, color.g, color.b, color.a};

    if (SDL_SetPaletteColors(pSurface_->format->palette, &newColor, index, 1)) {
        FSERR(Log::k_FLG_GFX, "FSTextureSDL", "setPalette", ("Could not set color in palette! SDL Error : %s", SDL_GetError()))
    }
}

/*!
 * @brief 
 * @return 
 */
bool FSTextureSDL::loadTextureFromSurface() {
    freeTexture();
    if (pSurface_) {
        pTexture_ = SDL_CreateTextureFromSurface(pRenderer_, pSurface_);
        if (pTexture_ == nullptr) {
            FSERR(Log::k_FLG_GFX, "FSTextureSDL", "loadTextureFromSurface", ("Critical error, Could create texture from surface! SDL Error : %s", SDL_GetError()))
        }
    }
    return pTexture_ != nullptr;
}

/*!
 * Returns the color in the palette at the given index
 * @param index Index of the color in the palette
 * @param color Resulting color
 * @return True if color was found
 */
bool FSTextureSDL::getColorFromPalette(const int index, fs_eng::FSColor& color) {
    if (index < 0 || index > pSurface_->format->palette->ncolors) {
        return false;
    }

    SDL_Color sdlColor = pSurface_->format->palette->colors[index];
    color.r = sdlColor.r;
    color.g = sdlColor.g;
    color.b = sdlColor.b;
    color.a = sdlColor.a;
    
    return true;
}

/*!
 * Set the color factor for color modulation
 * @param color The color factor
 */
void FSTextureSDL::setColorModulation( fs_eng::FSColor color ) {
    //Modulate texture
    SDL_SetTextureColorMod( pTexture_, color.r, color.g, color.b );
}

}
