#pragma once
#include "xx_frame.h"
#include "xx_shader.h"

namespace xx {
    struct Shader_QuadOutlineData {
        XY pos{}, anchor{ 0.5, 0.5 };
        XY scale{ 1, 1 }; float radians{}, colorplus{ 1 };
        RGBA8 color{ 255, 255, 255, 255 };
        UVRect texRect{};
        RGBA8 outlineColor{};
        XY outlineThickness{};
        void Fill(UVRect rect_, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_, RGBA8 outlineColor_, XY outlineThickness_);
    };
    struct Shader_QuadOutline : Shader {
        static constexpr int32_t maxNums{ 20000 };
        TextureHandle lastTexture{};
        std::unique_ptr<Shader_QuadOutlineData[]> data = std::make_unique_for_overwrite<Shader_QuadOutlineData[]>(maxNums);
        int32_t count{};
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_QuadOutlineData* Alloc(TextureHandle texture, int32_t num_);
        Shader_QuadOutlineData* Alloc(TextureHandle texture, UVRect const& uvRect, float outlineThickness, RGBA8 outlineColor);
    };
}
