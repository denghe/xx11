#include "xx_gamebase.h"
#include "xx_shader_quad_hlsl.h"

namespace xx {
namespace {
    constexpr XY quadCorners[4] = { { 0,0 }, { 0,1 }, { 1,0 }, { 1,1 } };
}

void Shader_QuadData::Fill(UVRect rect_, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    pos = pos_; anchor = anchor_; scale = scale_; radians = radians_; colorplus = colorplus_; color = color_; texRect = rect_;
}

void Shader_Quad::Init() {
    pipeline.Init(quadHlsl::vs, quadHlsl::ps, {
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,false,0},
        {"POSANCHOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,offsetof(Shader_QuadData, pos),true,1},
        {"SCALE",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,offsetof(Shader_QuadData, scale),true,1},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,1,offsetof(Shader_QuadData, color),true,1},
        {"RECT",0,DXGI_FORMAT_R16G16B16A16_UINT,1,offsetof(Shader_QuadData, texRect),true,1}
    }, sizeof(XY), sizeof(Shader_QuadData));
    pipeline.UpdateVertices(quadCorners, 4);
}

void Shader_Quad::Begin() {
    assert(!GameBase::instance->shader && !lastTexture && count == 0);
    pipeline.Bind(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    SetCxy(GameBase::instance->windowSize, GameBase::instance->flipY);
}
void Shader_Quad::End() { assert(GameBase::instance->shader == this); if (count) Commit(); }
void Shader_Quad::Commit() {
    if (!count) return;
    pipeline.UpdateInstances(data.get(), static_cast<UINT>(count));
    BindTexture(0, lastTexture);
    pipeline.Draw(4, static_cast<UINT>(count));
    GameBase::instance->drawVerts += count * 6;
    ++GameBase::instance->drawCall;
    lastTexture = nullptr; count = 0;
}
Shader_QuadData* Shader_Quad::Alloc(TextureHandle texture, int32_t num_) {
    assert(GameBase::instance->shader == this && texture && num_ > 0 && num_ <= maxNums);
    if (count + num_ > maxNums || (lastTexture && lastTexture != texture)) Commit();
    lastTexture = texture;
    auto out = &data[count]; count += num_; return out;
}
void Shader_Quad::Draw(TextureHandle texture, UVRect rect_, XY pos_, XY anchor_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    Alloc(texture, 1)->Fill(rect_, pos_, anchor_, scale_, radians_, colorplus_, color_);
}
void Shader_Quad::DrawFrame(Frame& frame, XY pos_, XY scale_, float radians_, float colorplus_, RGBA8 color_) {
    Alloc(frame.tex.pointer, 1)->Fill(frame, pos_, frame.anchor, scale_, radians_, colorplus_, color_);
}

}
