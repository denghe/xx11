#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "xx_log.h"
#include "xx_prims.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <memory>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

namespace xx {

    enum class DX12OutputMode : uint8_t { Auto, SDR, HDR };

    char const* DX12OutputModeName(DX12OutputMode mode);

    struct DX12OutputConfig {
        DX12OutputMode mode{ DX12OutputMode::Auto };
        bool vsync{};
        float paperWhiteNits{ 203.f };
        RGBA8 clearColor{};
    };

    struct DX12OutputInfo {
        DX12OutputMode requested{ DX12OutputMode::Auto };
        DXGI_FORMAT format{ DXGI_FORMAT_UNKNOWN };
        DXGI_COLOR_SPACE_TYPE colorSpace{ DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 };
        bool hdrActive{};
        bool hdrAvailable{};
        bool vsync{};
        bool tearingSupported{};
        float paperWhiteNits{ 203.f };
        std::string status;
    };

    bool DX12Init(void* hwnd, int width, int height, DX12OutputConfig const& config = {});
    void DX12Resize(int width, int height);
    // Apply queued output changes before drawing, including monitor/HDR changes.
    void DX12RefreshOutput();
    bool DX12SetOutputMode(DX12OutputMode mode);
    DX12OutputInfo DX12GetOutputInfo();
    void DX12SetVSync(bool enabled);
    void DX12SetPaperWhite(float nits);
    // Compose into the real swapchain buffer without presenting (also for readback).
    void DX12Compose();
    void DX12Clear(RGBA8 color);
    void DX12Viewport(int width, int height, int x = 0, int y = 0);
    void DX12Present();
    void DX12Shutdown();
    void DX12SetBlend(std::array<uint32_t, 3> const& args);

    void DX12BindBackBuffer();
    void DX12GetRenderTargetSize(int& width, int& height);
    void DX12SetScissorEnabled(bool enabled);
    void DX12SetScissorRect(int x, int y, int width, int height);

    // Optional depth-stencil pass: buffers and states are created on the first
    // Begin, so a frame that never asks for depth pays nothing. Supported() reports
    // whether the device offers a usable depth format.
    bool DX12DepthTestSupported();
    // Bind a depth buffer sized like the active render target, clear it to
    // clearDepth and enable the LESS test with depth writes.
    bool DX12DepthTestBegin(float clearDepth = 1.f);
    // Restore the active render target without depth and disable the test.
    void DX12DepthTestEnd();
    struct DX12InputElement {
        char const* semanticName;
        UINT semanticIndex;
        DXGI_FORMAT format;
        UINT inputSlot;
        UINT byteOffset;
        bool perInstance;
        UINT instanceStepRate{ 1 };
    };

    ID3D12Device* DX12GetDevice();
    IDXGIAdapter1* DX12GetAdapter();
    D3D_FEATURE_LEVEL DX12GetFeatureLevel();
    // Present submits automatically. Offscreen loops submit once per frame.
    void DX12Submit();
    void DX12WaitIdle();
    void DX12Viewport(D3D12_VIEWPORT const& viewport);
    bool DX12GetScissor(D3D12_RECT& rect, D3D12_VIEWPORT& viewport);
    void DX12SetDepth(bool enabled, bool write, D3D12_COMPARISON_FUNC func = D3D12_COMPARISON_FUNC_LESS);
    void DX12SetBlendDesc(D3D12_RENDER_TARGET_BLEND_DESC const& desc);
    void DX12SetRasterizer(D3D12_CULL_MODE cull = D3D12_CULL_MODE_NONE, bool frontCCW = false, bool multisample = false);

    // Copies share both the allocation and its tracked state. Read is synchronous.
    struct DX12Resource;
    struct DX12Texture {
        std::shared_ptr<DX12Resource> resource;
        explicit operator bool() const { return !!resource; }
        void Init(UINT width, UINT height, DXGI_FORMAT format, bool renderTarget = false, UINT samples = 1,
            RGBA8 clearColor = {});
        D3D12_RESOURCE_DESC GetDesc() const;
        void Upload(void const* data, UINT rowPitch);
        void Read(void* dst, UINT rowPitch, UINT x, UINT y, UINT width, UINT height) const;
    };
    // Release copies of the swapchain texture before resize or output changes.
    DX12Texture DX12GetOutputTexture();
    DX12Texture DX12GetRenderTarget();
    void DX12BindRenderTarget(DX12Texture const& target);
    void DX12ClearTarget(DX12Texture const& target, float const* color);
    void DX12Resolve(DX12Texture const& dst, DX12Texture const& src);
    void DX12BindTexture(UINT slot, DX12Texture const& texture, D3D12_SAMPLER_DESC const& sampler,
        DXGI_FORMAT viewFormat = DXGI_FORMAT_UNKNOWN);
    void DX12UnbindShaderResources();

    struct DX12Buffer {
        std::shared_ptr<DX12Resource> resource;
        explicit operator bool() const { return !!resource; }
        void Init(UINT byteSize, bool allowUAV = false);
        void Upload(void const* data, UINT bytes, UINT dstOffset = 0);
        void Read(void* dst, UINT bytes, UINT srcOffset = 0) const;
        void CopyFrom(DX12Buffer const& src, UINT bytes, UINT dstOffset = 0, UINT srcOffset = 0);
    };

    struct DX12Pipeline {
        DX12Pipeline();
        ~DX12Pipeline();
        DX12Pipeline(DX12Pipeline&&) noexcept;
        DX12Pipeline& operator=(DX12Pipeline&&) noexcept;
        void Init(std::string_view vertexHlsl, std::string_view pixelHlsl,
            std::initializer_list<DX12InputElement> elements = {}, UINT vertexStride = 0, UINT instanceStride = 0);
        void UpdateVertices(void const* data, UINT count);
        void UpdateInstances(void const* data, UINT count);
        void UpdateIndices(uint16_t const* data, UINT count);
        void ShareVertices(DX12Pipeline const& other);
        void SetVertexBuffer(DX12Buffer const& buffer, UINT stride);
        // Reuse an uploaded batch until the next UpdateInstances or SetInstanceBuffer.
        void SetInstanceBuffer(DX12Buffer const& buffer, UINT firstInstance = 0);
        void SetIndexBuffer(DX12Buffer const& buffer, DXGI_FORMAT format);
        void SetBuffer(UINT slot, DX12Buffer const& buffer);
        void SetConstants(UINT slot, void const* data, UINT byteSize, bool setVertex = true, bool setPixel = true);
        void Bind(D3D_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        void Draw(UINT vertexCount, UINT instanceCount = 1, UINT firstVertex = 0);
        void DrawIndexed(UINT indexCount, UINT instanceCount = 1, UINT startIndex = 0);
        void Reset();
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    // Structured buffers at t0..t1 and u0..u3, optional b0.
    struct DX12Compute {
        void Init(std::string_view source);
        void Dispatch(UINT x, UINT y, std::initializer_list<DX12Buffer> srvs,
            std::initializer_list<DX12Buffer> uavs, void const* constants = nullptr, UINT bytes = 0);
        // Dispatch using a GPU-written D3D12_DISPATCH_ARGUMENTS buffer.
        void DispatchIndirect(DX12Buffer const& arguments,
            std::initializer_list<DX12Buffer> srvs, std::initializer_list<DX12Buffer> uavs,
            void const* constants = nullptr, UINT bytes = 0);
    private:
        void BindCompute(std::initializer_list<DX12Buffer> srvs, std::initializer_list<DX12Buffer> uavs,
            void const* constants, UINT bytes);
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
    };

    struct DX12Timestamps {
        void Init(UINT count);
        void Write(UINT index);
        void Resolve();
        bool TryRead(UINT64* ticks) const;
        UINT64 Frequency() const;
    private:
        Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback;
        UINT count{};
        UINT64 pending{};
    };
}

