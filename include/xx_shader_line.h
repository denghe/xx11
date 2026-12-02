#pragma once
#include "xx_shader.h"

namespace xx {
    struct Shader_LineData : XY, RGBA8 {};
    struct Shader_Line : Shader {
        static const size_t index = 2;
        std::unique_ptr<Shader_LineData[]> points = std::make_unique_for_overwrite<Shader_LineData[]>(maxIndexNums);
        size_t pointsCount = 0;
        std::unique_ptr<uint16_t[]> indexs = std::make_unique_for_overwrite<uint16_t[]>(maxIndexNums);
        size_t indexsCount = 0;
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_LineData* Alloc(int32_t num_);
        void Fill(Shader_LineData const* buf_, int32_t num_);
        void DrawCircle(XY centerPos_, float radius_, std::optional<float> radians_ = {}, int32_t segments_ = 20, RGBA8 color_ = RGBA8_White);
        void DrawRect(XY bottomLeftPos_, XY size_, RGBA8 color_ = RGBA8_White);
    };
}
