#pragma once
#include "xx_gl.h"

namespace xx {

    // DX12 shader base. Built-in renderers use b0 for the view-scale constants.
    struct Shader {
        static constexpr size_t maxVertNums{ 65535 };
        static constexpr size_t maxIndexNums{ 65535 };

        DX12Pipeline pipeline;

        Shader() = default;
        Shader(Shader const&) = delete;
        Shader& operator=(Shader const&) = delete;
        virtual ~Shader() = default;
        virtual void Begin() = 0;
        virtual void End() = 0;

        void SetCxy(XY windowSize, float flipY) {
            float cxy[2] = { 2.f / windowSize.x, 2.f / windowSize.y * flipY };
            pipeline.SetConstants(0, cxy, sizeof(cxy));
        }
        void BindTexture(UINT slot, TextureHandle texture) {
            if (!texture) throw std::string("Cannot bind a null texture handle");
            DX12BindTexture(slot, *texture);
        }

        template<typename T, typename GB>
        T& Use() {
            auto& self = *(T*)this;
            auto g = GB::instance;
            if (g->shader != &self) {
                if (g->shader) {
                    g->shader->End();
                    g->shader = {};
                }
                self.Begin();
                g->shader = &self;
            }
            return self;
        }
    };

}
