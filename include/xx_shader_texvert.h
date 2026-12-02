#pragma once
#include "xx_shader_spine.h"

namespace xx {

    struct Shader_TexVertElement { float x, y, u, v, r, g, b, a; };
    struct Shader_TexVertData { XY pos{}, scale{}; int32_t frameIndex{}; };

    struct Shader_TexVert : Shader {
        static constexpr int32_t vertCap{ 8192 };
        static constexpr int32_t maxNums{ 100000 };
        TextureHandle lastTexture{};
        GLVertTexture* lastVertTexture{};
        uint32_t numVerts{};
        std::unique_ptr<Shader_TexVertData[]> data = std::make_unique_for_overwrite<Shader_TexVertData[]>(maxNums);
        int32_t count{};
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_TexVertData* Alloc(Shared<GLTexture> tex_, Shared<GLVertTexture> const& vertTex_, int32_t num_);
    };

}
