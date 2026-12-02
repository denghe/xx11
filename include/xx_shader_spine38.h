#pragma once
#include "xx_shader.h"

namespace xx {

    struct Shader_SpineData { XY pos, uv; RGBA8 color; };

    struct Shader_Spine : Shader {
        static constexpr int32_t maxNums{ maxVertNums * 4 };
        TextureHandle lastTexture{};
        int32_t count{};
        std::unique_ptr<Shader_SpineData[]> data = std::make_unique<Shader_SpineData[]>(maxNums);
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_SpineData* Alloc(TextureHandle texture, int32_t num_);
    };

}
