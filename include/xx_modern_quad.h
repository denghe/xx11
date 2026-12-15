#pragma once
#include "xx_gl.h"
#include <functional>
#include <span>

#if defined(XX_ENABLE_MODERN_QUAD)
namespace xx {
    // Integer bottom-left corner in game coordinates, premultiplied RGBA.
    struct TinyQuad {
        int16_t x, y;
        RGBA8 color;
    };
    static_assert(sizeof(TinyQuad) == 8);

    // Sprite properties shared by any number of instances, in arbitrary draw order.
    struct QuadMaterial {
        TextureHandle texture;
        UVRect rect;
        XY anchor{ .5f, .5f };
        XY scale{ 1.f, 1.f };
        float radians{}, colorplus{ 1.f };
    };
    struct QuadSprite {
        XY pos;
        RGBA8 color;
        uint32_t material;
    };
    static_assert(sizeof(QuadSprite) == 16);

    enum class TinyPath {
        Mesh,
        // Replaces the entire RGBA8 target (zero instances clear it). For sparse quads
        // over transparent black, integer offset, 1:1 viewport, PMA, no MSAA.
        Compute
    };

    struct ModernQuad {
        ModernQuad();
        ~ModernQuad();
        void Init();
        // Draw flushes pending GameBase geometry, then records commands immediately.
        // Tiny quads are solid squares. All share one side length (1..4 pixels).
        void Draw(std::span<TinyQuad const> data, TinyPath path, XY offset = {}, UINT side = 2);
        void Draw(DX12Buffer const& data, UINT count, TinyPath path, XY offset = {}, UINT side = 2);
        // Write the entire span once. Do not read it, retain it or submit any
        // rendering work from the callback. Storage is the current UPLOAD page.
        void DrawGenerated(UINT count, TinyPath path, std::function<void(std::span<TinyQuad>)> const& fill,
            XY offset = {}, UINT side = 2);
        // Up to 2048 materials per call. Invalid material indices are culled.
        void Draw(std::span<QuadSprite const> data, std::span<QuadMaterial const> materials, XY offset = {});
        void Draw(DX12Buffer const& sprites, UINT count, std::span<QuadMaterial const> materials, XY offset = {});
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
}
#endif
