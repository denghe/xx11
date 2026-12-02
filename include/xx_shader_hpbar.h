#pragma once
#include "xx_frame.h"
#include "xx_shader.h"

namespace xx {
    struct Shader_HPBarData {
        XY pos{}, size{ 50, 8 };
        RGBA8 colorBorder{ 111,111,111,111 };
        RGBA8 colorBackground{ 22,22,22,22 };
        RGBA8 colorForeground{ 255,0,0,255 };
        float value{};
        void Fill(XY pos_, XY size_, RGBA8 colorBorder_, RGBA8 colorBackground_, RGBA8 colorForeground_, float value_);
    };
    struct Shader_HPBar : Shader {
        static constexpr int32_t maxNums{ 20000 };
        std::unique_ptr<Shader_HPBarData[]> data = std::make_unique_for_overwrite<Shader_HPBarData[]>(maxNums);
        int32_t count{};
        void Init();
        void Begin() override;
        void End() override;
        void Commit();
        Shader_HPBarData* Alloc();
    };
}
