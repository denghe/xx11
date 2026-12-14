#include "xx_scissor.h"
#include "xx_gamebase.h"

namespace xx {
namespace {
    constexpr RECT IntersectScissorRects(RECT a, RECT b) {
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
#if XX_DX_VERSION == 11
    if (auto context = DX11GetContext()) {
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizer;
        context->RSGetState(rasterizer.GetAddressOf());
        if (rasterizer) {
            D3D11_RASTERIZER_DESC desc;
            rasterizer->GetDesc(&desc);
            saved.enabled = desc.ScissorEnable != FALSE;
        }
        saved.rectCount = saved.viewportCount = 1;
        context->RSGetScissorRects(&saved.rectCount, &saved.rect);
        context->RSGetViewports(&saved.viewportCount, &saved.viewport);
        saved.rectCount = std::min(saved.rectCount, UINT{ 1 });
        saved.viewportCount = std::min(saved.viewportCount, UINT{ 1 });
    }
#else
    saved.enabled = DX12GetScissor(saved.rect, saved.viewport);
#endif
    savedStates.push_back(saved);
    auto sx = static_cast<int>(saved.viewport.TopLeftX + g.worldMaxXY.x + x);
    auto sy = static_cast<int>(saved.viewport.TopLeftY + g.worldMaxXY.y - y - h);
    RECT rect{ sx, sy, sx + std::max(0, static_cast<int>(w)), sy + std::max(0, static_cast<int>(h)) };
#if XX_DX_VERSION == 11
    if (saved.enabled && saved.rectCount) rect = IntersectScissorRects(saved.rect, rect);
#else
    if (saved.enabled) rect = IntersectScissorRects(saved.rect, rect);
#endif
    if (offset) {
        g.SetWindowSize({ w, h });
        DXViewport(static_cast<int>(w), static_cast<int>(h), sx, sy);
    }
    g.GLBlendFunc(g.blendDefault);
    DXSetScissorRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
    DXSetScissorEnabled(true);
}

void Scissor::End() {
    assert(!savedStates.empty());
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    auto saved = savedStates.back();
    savedStates.pop_back();
    if (saved.offset) g.SetWindowSize(saved.windowSize);
#if XX_DX_VERSION == 11
    if (auto context = DX11GetContext()) {
        if (saved.offset) context->RSSetViewports(saved.viewportCount, &saved.viewport);
        context->RSSetScissorRects(saved.rectCount, &saved.rect);
    }
#else
    if (saved.offset) DX12Viewport(saved.viewport);
    DXSetScissorRect(saved.rect.left, saved.rect.top, saved.rect.right - saved.rect.left, saved.rect.bottom - saved.rect.top);
#endif
    DXSetScissorEnabled(saved.enabled);
    g.GLBlendFunc(saved.blend);
}

void Scissor::DirectBegin(float x, float y, float w, float h) { Begin(x, y, w, h, false); }
void Scissor::DirectEnd() { End(); }
void Scissor::OffsetBegin(float x, float y, float w, float h) { Begin(x, y, w, h, true); }
void Scissor::OffsetEnd() { End(); }
}
