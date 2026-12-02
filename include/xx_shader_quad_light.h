#pragma once
#include "xx_shader_quad.h"

namespace xx {

    struct Shader_QuadLight : Shader {
        static constexpr int32_t maxNums{ 20000 };
        TextureHandle lastTexture{}, lastLightTexture{};
        std::unique_ptr<Shader_QuadData[]> data = std::make_unique_for_overwrite<Shader_QuadData[]>(maxNums);
        int32_t count{};
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_QuadData* Alloc(TextureHandle texture, TextureHandle lightTexture, int32_t num_);
        void Draw(Shared<GLTexture> tex, Shared<GLTexture> lightTex, RGBA8 color = RGBA8_White, float colorplus = 1.f);
    };

}
