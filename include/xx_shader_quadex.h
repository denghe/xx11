#pragma once
#include "xx_frame.h"
#include "xx_shader.h"

namespace xx {
    struct Shader_QuadExData {
        XY pos{}, anchor{ 0.5, 0.5 };
        XY scale{ 1, 1 }; float radians{}, colorplus{ 1 };
        RGBA8 color{ 255, 255, 255, 255 };
        UVRect texRect{};
        XY tiling{}, offset{};
        void Fill(UVRect rect_, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_, XY tiling_, XY offset_);
    };
    struct Shader_QuadEx : Shader {
        static constexpr int32_t maxNums{ 200000 };
        TextureHandle lastTexture{};
        std::unique_ptr<Shader_QuadExData[]> data = std::make_unique_for_overwrite<Shader_QuadExData[]>(maxNums);
        int32_t count{};
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_QuadExData* Alloc(TextureHandle texture, int32_t numQuads = 1);
        void Draw(TextureHandle texture, UVRect rect_, XY pos_ = {}, XY anchor_ = 0.5f, XY scale_ = 1.f, XY tiling_ = 1.f, XY offset_ = {}, float radians_ = 0.f, float colorplus_ = 1.f, RGBA8 color_ = RGBA8_White);
        void DrawTinyFrame(TinyFrame& tinyFrame_, XY pos_ = {}, XY anchor_ = 0.5f, XY scale_ = 1.f, XY tiling_ = 1.f, XY offset_ = {}, float radians_ = 0.f, float colorplus_ = 1.f, RGBA8 color_ = RGBA8_White);
        void DrawFrame(Frame& frame_, XY pos_ = {}, XY scale_ = 1.f, XY tiling_ = 1.f, XY offset_ = {}, float radians_ = 0.f, float colorplus_ = 1.f, RGBA8 color_ = RGBA8_White);
    };
}
