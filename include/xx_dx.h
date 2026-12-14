#pragma once

// CMake exports this setting to all consumers of xx. Standalone builds default to DX12.
#ifndef XX_DX_VERSION
#define XX_DX_VERSION 12
#endif

#if XX_DX_VERSION == 11
#include "xx_dx11.h"
#define XX_DX_API(name) DX11##name
#elif XX_DX_VERSION == 12
#include "xx_dx12.h"
#define XX_DX_API(name) DX12##name
#else
#error XX_DX_VERSION must be 11 or 12
#endif
#include "xx_prims.h"

namespace xx {
    // Shared entry points only. Native resources stay in the selected backend's API.
    using DXOutputMode = XX_DX_API(OutputMode);
    using DXOutputConfig = XX_DX_API(OutputConfig);
    using DXOutputInfo = XX_DX_API(OutputInfo);
    using DXInputElement = XX_DX_API(InputElement);
    using DXPipeline = XX_DX_API(Pipeline);
    inline constexpr char const* DXName = XX_DX_VERSION == 11 ? "D3D11" : "D3D12";

    inline char const* DXOutputModeName(DXOutputMode mode) { return XX_DX_API(OutputModeName)(mode); }
    inline bool DXInit(void* hwnd, int width, int height, DXOutputConfig const& config = {}) {
        return XX_DX_API(Init)(hwnd, width, height, config);
    }
    inline void DXResize(int width, int height) { XX_DX_API(Resize)(width, height); }
    inline void DXRefreshOutput() { XX_DX_API(RefreshOutput)(); }
    inline bool DXSetOutputMode(DXOutputMode mode) { return XX_DX_API(SetOutputMode)(mode); }
    inline DXOutputInfo DXGetOutputInfo() { return XX_DX_API(GetOutputInfo)(); }
    inline void DXSetVSync(bool enabled) { XX_DX_API(SetVSync)(enabled); }
    inline void DXSetPaperWhite(float nits) { XX_DX_API(SetPaperWhite)(nits); }
    inline void DXCompose() { XX_DX_API(Compose)(); }
    inline auto DXGetOutputTexture() { return XX_DX_API(GetOutputTexture)(); }
    inline void DXClear(RGBA8 color) { XX_DX_API(Clear)(color); }
    inline void DXViewport(int width, int height, int x = 0, int y = 0) {
        XX_DX_API(Viewport)(width, height, x, y);
    }
    inline void DXPresent() { XX_DX_API(Present)(); }
    inline void DXShutdown() { XX_DX_API(Shutdown)(); }
    inline auto DXGetDevice() { return XX_DX_API(GetDevice)(); }
    inline void DXSetBlend(std::array<uint32_t, 3> const& args) { XX_DX_API(SetBlend)(args); }
    inline void DXBindBackBuffer() { XX_DX_API(BindBackBuffer)(); }
    inline void DXGetRenderTargetSize(int& width, int& height) { XX_DX_API(GetRenderTargetSize)(width, height); }
    inline void DXSetScissorEnabled(bool enabled) { XX_DX_API(SetScissorEnabled)(enabled); }
    inline void DXSetScissorRect(int x, int y, int width, int height) {
        XX_DX_API(SetScissorRect)(x, y, width, height);
    }
    inline bool DXDepthTestSupported() { return XX_DX_API(DepthTestSupported)(); }
    inline bool DXDepthTestBegin(float clearDepth = 1.f) { return XX_DX_API(DepthTestBegin)(clearDepth); }
    inline void DXDepthTestEnd() { XX_DX_API(DepthTestEnd)(); }
    inline void DXUnbindShaderResources() { XX_DX_API(UnbindShaderResources)(); }
}

#undef XX_DX_API
