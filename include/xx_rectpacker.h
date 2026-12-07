#pragma once
#include "xx_list.h"
#include "xx_prims.h"
#include "xx_gl.h"
#include "xx_frame.h"
#include <stb_rect_pack.h>

namespace xx {
	
    // supports extrude
    struct RectPacker {
        List<Frame*> fs;		    // need fill by user
        List<stbrp_rect> rects;
        List<stbrp_node> nodes;

        // return 0: success
        int32_t Pack(XY texSize_, XY padding_ = 1);
        // try resize & auto generate mipmap
        int32_t AutoPack(int32_t minPackSize_ = 1024, XY padding_ = 1);
        // after pack, visit tex
        GLTexture& Tex();

        // TP: xxtp to code gen class
        template<typename TP>
        void AddFramePointsToFS(TP& tp) {
            auto p = (xx::Frame*)&tp;
            auto s = sizeof(TP) / sizeof(xx::Frame);
            for (size_t i = 0; i < s; ++i) {
                fs.Emplace(&p[i]);
            }
        }
    };

}
