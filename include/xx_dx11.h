#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "xx_log.h"

#include <d3d11.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

namespace xx {

    enum class DX11OutputMode : uint8_t { Auto, SDR, HDR };

    char const* DX11OutputModeName(DX11OutputMode mode);

    struct DX11OutputConfig {
        DX11OutputMode mode{ DX11OutputMode::Auto };
        bool vsync{};
        float paperWhiteNits{ 203.f };
    };

    struct DX11OutputInfo {
        DX11OutputMode requested{ DX11OutputMode::Auto };
        DXGI_FORMAT format{ DXGI_FORMAT_UNKNOWN };
        DXGI_COLOR_SPACE_TYPE colorSpace{ DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 };
        bool hdrActive{};
        bool hdrAvailable{};
        bool vsync{};
        bool tearingSupported{};
        float paperWhiteNits{ 203.f };
        std::string status;
    };

    bool DX11Init(void* hwnd, int width, int height, DX11OutputConfig const& config = {});
    void DX11Resize(int width, int height);
    // Apply queued output changes before drawing, including monitor/HDR changes.
    void DX11RefreshOutput();
    bool DX11SetOutputMode(DX11OutputMode mode);
    DX11OutputInfo DX11GetOutputInfo();
    void DX11SetVSync(bool enabled);
    void DX11SetPaperWhite(float nits);
    // Compose into the real swapchain buffer without presenting (also for readback).
    void DX11Compose();
    ID3D11Texture2D* DX11GetOutputTexture();
    void DX11Clear(struct RGBA8 color);
    void DX11Viewport(int width, int height, int x = 0, int y = 0);
    void DX11Present();
    void DX11Shutdown();
    ID3D11Device* DX11GetDevice();
    ID3D11DeviceContext* DX11GetContext();
    void DX11SetBlend(std::array<uint32_t, 3> const& args);

    void DX11BindRenderTarget(ID3D11RenderTargetView* target, int width, int height);
    void DX11BindBackBuffer();
    void DX11GetRenderTargetSize(int& width, int& height);
    void DX11SetScissorEnabled(bool enabled);
    void DX11SetScissorRect(int x, int y, int width, int height);

    // Optional depth-stencil pass: buffers and states are created on the first
    // Begin, so a frame that never asks for depth pays nothing. Supported() reports
    // whether the device offers a usable depth format.
    bool DX11DepthTestSupported();
    // Bind a depth buffer sized like the active render target, clear it to
    // clearDepth and enable the LESS test with depth writes.
    bool DX11DepthTestBegin(float clearDepth = 1.f);
    // Restore the active render target without depth and disable the test.
    void DX11DepthTestEnd();
    void DX11BindShaderResource(UINT slot, ID3D11ShaderResourceView* resource, ID3D11SamplerState* sampler = nullptr);
    void DX11UnbindShaderResources();
    void DX11GenerateMips(ID3D11ShaderResourceView* resource);

    struct DX11InputElement {
        char const* semanticName;
        UINT semanticIndex;
        DXGI_FORMAT format;
        UINT inputSlot;
        UINT byteOffset;
        bool perInstance;
        UINT instanceStepRate{ 1 };
    };

    // Small reusable HLSL pipeline for built-in and application shaders.
    struct DX11Pipeline {
        using ComPtrVS = Microsoft::WRL::ComPtr<ID3D11VertexShader>;
        using ComPtrPS = Microsoft::WRL::ComPtr<ID3D11PixelShader>;
        using ComPtrLayout = Microsoft::WRL::ComPtr<ID3D11InputLayout>;
        using ComPtrBuffer = Microsoft::WRL::ComPtr<ID3D11Buffer>;

        ComPtrVS vertexShader;
        ComPtrPS pixelShader;
        ComPtrLayout inputLayout;
        ComPtrBuffer vertexBuffer;
        ComPtrBuffer instanceBuffer;
        ComPtrBuffer indexBuffer;
        std::array<ComPtrBuffer, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constantBuffers;
        std::array<UINT, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constantBufferSizes{};
        UINT vertexStride{};
        UINT instanceStride{};
        UINT vertexCapacity{};
        UINT instanceCapacity{};
        UINT indexCapacity{};

        DX11Pipeline() = default;
        DX11Pipeline(DX11Pipeline const&) = delete;
        DX11Pipeline& operator=(DX11Pipeline const&) = delete;
        DX11Pipeline(DX11Pipeline&&) noexcept = default;
        DX11Pipeline& operator=(DX11Pipeline&&) noexcept = default;

        void Init(std::string_view vertexHlsl, std::string_view pixelHlsl,
            std::initializer_list<DX11InputElement> elements = {},
            UINT vertexStride_ = 0, UINT instanceStride_ = 0);
        void UpdateVertices(void const* data, UINT count);
        void UpdateInstances(void const* data, UINT count);
        void UpdateIndices(uint16_t const* data, UINT count);
        void SetConstants(UINT slot, void const* data, UINT byteSize, bool setVertex = true, bool setPixel = true);
        void Bind(D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        void Draw(UINT vertexCount, UINT instanceCount = 1, UINT firstVertex = 0);
        void DrawIndexed(UINT indexCount, UINT instanceCount = 1, UINT startIndex = 0);
        void Reset();

    private:
        void UpdateBuffer(ComPtrBuffer& buffer, UINT& capacity, UINT stride, void const* data, UINT count, UINT bindFlags);
    };

}
