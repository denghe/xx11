#include "xx_framebuffer.h"
#include "xx_gamebase.h"

namespace xx {

FrameBuffer& FrameBuffer::Init() {
    fb = MakeGLFrameBuffer();
    return *this;
}

void FrameBuffer::Begin(Shared<GLTexture>& t, std::optional<RGBA8> const& c) {
    assert(t);
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    bakWndSiz = g.windowSize;
    bakBlend = g.blend;
    bakTexSiz = t->size;
    target = t.pointer;
    g.SetWindowSize(t->size);
    // D3D render targets and sampled textures share the top-left origin.
    g.flipY = 1;
    BindGLFrameBufferTexture(fb, *t);
    g.GLViewport();
    if (c) g.GLClear(*c);
    g.GLBlendFunc(g.blendDefault);
}

void FrameBuffer::End(Data* store) {
    auto& g = *GameBase::instance;
    g.ShaderEnd();
    if (store && target) {
        GLFrameBufferSaveTo(*store, *target, 0, 0, static_cast<int>(bakTexSiz.x), static_cast<int>(bakTexSiz.y));
    }
    UnbindGLFrameBuffer();
    g.SetWindowSize(bakWndSiz);
    g.flipY = 1;
    g.GLViewport();
    g.GLBlendFunc(bakBlend);
}

}
