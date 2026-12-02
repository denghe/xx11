#pragma once
#include "xx_frame.h"
#include "xx_shader.h"

namespace xx {
    struct Shader_TiledData {
        XY pos{}, scale{};
        XY tileSize{}, mapSize{};
        void Fill(XY pos_, XY scale_ = 1.f, XY tileSize_ = 32, XY mapSize_ = {});
    };
    struct Shader_Tiled : Shader {
        static constexpr int32_t bufLen{ 10000 };
        TextureHandle lastTexture{};
        GLTiledTexture* lastTiledTexture{};
        std::unique_ptr<Shader_TiledData[]> data = std::make_unique_for_overwrite<Shader_TiledData[]>(bufLen);
        int32_t count{};
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_TiledData* Alloc(TextureHandle sampleTexture, GLTiledTexture* tiledData);
        Shader_TiledData* Alloc(Shared<GLTexture> const& sampleTexture, Shared<GLTiledTexture> const& tiledData);
    };
}
