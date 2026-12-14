#pragma once
#include "xx_data.h"
#include "xx_prims.h"
#include "xx_dx.h"

namespace xx {

    // Narrow compatibility constants for existing blend and texture setup calls.
    inline constexpr uint32_t GL_ZERO = 0;
    inline constexpr uint32_t GL_ONE = 1;
    inline constexpr uint32_t GL_SRC_COLOR = 0x0300;
    inline constexpr uint32_t GL_ONE_MINUS_SRC_COLOR = 0x0301;
    inline constexpr uint32_t GL_SRC_ALPHA = 0x0302;
    inline constexpr uint32_t GL_ONE_MINUS_SRC_ALPHA = 0x0303;
    inline constexpr uint32_t GL_DST_ALPHA = 0x0304;
    inline constexpr uint32_t GL_ONE_MINUS_DST_ALPHA = 0x0305;
    inline constexpr uint32_t GL_DST_COLOR = 0x0306;
    inline constexpr uint32_t GL_ONE_MINUS_DST_COLOR = 0x0307;
    inline constexpr uint32_t GL_SRC_ALPHA_SATURATE = 0x0308;
    inline constexpr uint32_t GL_FUNC_ADD = 0x8006;
    inline constexpr uint32_t GL_FUNC_SUBTRACT = 0x800A;
    inline constexpr uint32_t GL_FUNC_REVERSE_SUBTRACT = 0x800B;
    inline constexpr uint32_t GL_MIN = 0x8007;
    inline constexpr uint32_t GL_MAX = 0x8008;
    inline constexpr uint32_t GL_NEAREST = 0x2600;
    inline constexpr uint32_t GL_LINEAR = 0x2601;
    inline constexpr uint32_t GL_REPEAT = 0x2901;
    inline constexpr uint32_t GL_CLAMP_TO_EDGE = 0x812F;
    inline constexpr uint32_t GL_RGB = 0x1907;
    inline constexpr uint32_t GL_RGBA = 0x1908;

    struct GLTexture {
#if XX_DX_VERSION == 11
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
        Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
#else
        DX12Texture texture;
        D3D12_SAMPLER_DESC sampler{};
#endif
        XY size{};

        GLTexture() = default;
        GLTexture(GLTexture const&) = delete;
        GLTexture& operator=(GLTexture const&) = delete;
        GLTexture(GLTexture&&) noexcept = default;
        GLTexture& operator=(GLTexture&&) noexcept = default;

        UVRect Rect() const { return { 0, 0, static_cast<uint16_t>(size.x), static_cast<uint16_t>(size.y) }; }
        operator XY () const { return size; }
        operator XYu () const { return size; }
        operator UVRect () const { return Rect(); }
        operator GLTexture* () { return this; }
        operator GLTexture const* () const { return this; }

        void Make(XY size_, bool hasAlpha_ = true);
        void SetParm(uint32_t minFilter, uint32_t magFilter, uint32_t sWrap, uint32_t tWrap);
        void SetParm(uint32_t minmagFilter = GL_NEAREST, uint32_t stWrap = GL_CLAMP_TO_EDGE);
        void TryGenerateMipmap();
    };

#if XX_DX_VERSION == 12
    inline void DX12BindTexture(UINT slot, GLTexture const& texture) {
        DX12BindTexture(slot, texture.texture, texture.sampler);
    }
#endif

    inline void DXBindTexture(UINT slot, GLTexture const& texture) {
#if XX_DX_VERSION == 11
        DX11BindShaderResource(slot, texture.srv.Get(), texture.sampler.Get());
#else
        DX12BindTexture(slot, texture);
#endif
    }

    using TextureHandle = GLTexture*;

    struct GLVertTexture : GLTexture {
        int32_t numVerts{}, numFrames{};
        GLVertTexture() = default;
        GLVertTexture(GLVertTexture const&) = delete;
        GLVertTexture& operator=(GLVertTexture const&) = delete;
        GLVertTexture(GLVertTexture&&) noexcept = default;
        GLVertTexture& operator=(GLVertTexture&&) noexcept = default;
    };

    struct GLTiledTexture : GLTexture {
        XYi mapSize{};
        GLTiledTexture() = default;
        GLTiledTexture(GLTiledTexture const&) = delete;
        GLTiledTexture& operator=(GLTiledTexture const&) = delete;
        GLTiledTexture(GLTiledTexture&&) noexcept = default;
        GLTiledTexture& operator=(GLTiledTexture&&) noexcept = default;
    };

    struct GLFrameBuffer {
#if XX_DX_VERSION == 11
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> view;
#else
        DX12Texture view;
#endif
    };

    inline void DXClearTarget(decltype(GLFrameBuffer::view) const& view, float const* color) {
#if XX_DX_VERSION == 11
        DX11GetContext()->ClearRenderTargetView(view.Get(), color);
#else
        DX12ClearTarget(view, color);
#endif
    }

    GLTexture LoadGLTexture(void* data, int width, int height, uint32_t colorFormat);
    GLTexture LoadGLTexture(void* buf, size_t len, bool pngAutoPremultiplyAlpha = false);
    GLTexture LoadGLTexture(Span data, bool pngAutoPremultiplyAlpha = false);
    GLFrameBuffer MakeGLFrameBuffer();
    void BindGLFrameBufferTexture(GLFrameBuffer& framebuffer, GLTexture& texture);
    void UnbindGLFrameBuffer();
    // Read a top-left-origin RGBA8 rectangle into tightly packed, top-to-bottom rows.
    void GLFrameBufferSaveTo(Data& target, GLTexture& texture, int x, int y, int width, int height);

    GLVertTexture LoadGLVertTexture(void* data, int width, int height, int32_t numVerts, int32_t numFrames);
    GLTiledTexture LoadGLTiledTexture(std::array<uint8_t, 2>* data, int width, int height, XYi mapSize);

}
