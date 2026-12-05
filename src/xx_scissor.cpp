#include "xx_scissor.h"
#include "xx_gamebase.h"

namespace xx {

void Scissor::DirectBegin(float x, float y, float w, float h) {
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    bakBlend = g.blend;
    g.GLBlendFunc(g.blendDefault);
    int sx = static_cast<int>(g.worldMaxXY.x + x);
    int sy = static_cast<int>(g.worldMaxXY.y - y - h);
    DX11SetScissorRect(sx, sy, static_cast<int>(w), static_cast<int>(h));
    DX11SetScissorEnabled(true);
}

void Scissor::DirectEnd() {
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    DX11SetScissorEnabled(false);
    g.GLBlendFunc(bakBlend);
}

void Scissor::OffsetBegin(float x, float y, float w, float h) {
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    bakWndSiz = g.windowSize;
    bakBlend = g.blend;
    int sx = static_cast<int>(g.worldMaxXY.x + x);
    int sy = static_cast<int>(g.worldMaxXY.y - y - h);
    g.SetWindowSize({ w, h });
    g.GLBlendFunc(g.blendDefault);
    DX11Viewport(static_cast<int>(w), static_cast<int>(h), sx, sy);
    DX11SetScissorRect(sx, sy, static_cast<int>(w), static_cast<int>(h));
    DX11SetScissorEnabled(true);
}

void Scissor::OffsetEnd() {
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    DX11SetScissorEnabled(false);
    g.SetWindowSize(bakWndSiz);
    g.GLViewport();
    g.GLBlendFunc(bakBlend);
}

}
