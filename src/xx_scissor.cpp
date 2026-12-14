#include "xx_scissor.h"
#include "xx_gamebase.h"

namespace xx {
namespace {
    constexpr D3D12_RECT IntersectScissorRects(D3D12_RECT a, D3D12_RECT b) {
        auto left = std::max(a.left, b.left);
        auto top = std::max(a.top, b.top);
        return { left, top, std::max(left, std::min(a.right, b.right)),
            std::max(top, std::min(a.bottom, b.bottom)) };
    }

    static_assert([] {
        auto overlap = IntersectScissorRects({ 10, 20, 110, 120 }, { 60, 0, 160, 90 });
        auto inside = IntersectScissorRects({ 10, 20, 110, 120 }, { 30, 40, 70, 80 });
        auto outside = IntersectScissorRects({ 10, 20, 110, 120 }, { 150, 160, 200, 210 });
        return overlap.left == 60 && overlap.top == 20 && overlap.right == 110 && overlap.bottom == 90
            && inside.left == 30 && inside.top == 40 && inside.right == 70 && inside.bottom == 80
            && outside.left == outside.right && outside.top == outside.bottom;
    }());
}

void Scissor::Begin(float x, float y, float w, float h, bool offset) {
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    SavedState saved;
    saved.windowSize = g.windowSize;
    saved.blend = g.blend;
    saved.offset = offset;
    saved.enabled = DX12GetScissor(saved.rect, saved.viewport);
    savedStates.push_back(saved);
    auto sx = static_cast<int>(saved.viewport.TopLeftX + g.worldMaxXY.x + x);
    auto sy = static_cast<int>(saved.viewport.TopLeftY + g.worldMaxXY.y - y - h);
    D3D12_RECT rect{ sx, sy, sx + std::max(0, static_cast<int>(w)), sy + std::max(0, static_cast<int>(h)) };
    if (saved.enabled) rect = IntersectScissorRects(saved.rect, rect);
    if (offset) {
        g.SetWindowSize({ w, h });
        DX12Viewport(static_cast<int>(w), static_cast<int>(h), sx, sy);
    }
    g.GLBlendFunc(g.blendDefault);
    DX12SetScissorRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
    DX12SetScissorEnabled(true);
}

void Scissor::End() {
    assert(!savedStates.empty());
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    auto saved = savedStates.back();
    savedStates.pop_back();
    if (saved.offset) g.SetWindowSize(saved.windowSize);
    if (saved.offset) DX12Viewport(saved.viewport);
    DX12SetScissorRect(saved.rect.left, saved.rect.top, saved.rect.right - saved.rect.left, saved.rect.bottom - saved.rect.top);
    DX12SetScissorEnabled(saved.enabled);
    g.GLBlendFunc(saved.blend);
}

void Scissor::DirectBegin(float x, float y, float w, float h) { Begin(x, y, w, h, false); }
void Scissor::DirectEnd() { End(); }
void Scissor::OffsetBegin(float x, float y, float w, float h) { Begin(x, y, w, h, true); }
void Scissor::OffsetEnd() { End(); }
}
