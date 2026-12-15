#include "xx_dx11.h"
#include "xx_prims.h"

namespace xx {
namespace {

    using Microsoft::WRL::ComPtr;

    struct DX11State {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        ComPtr<IDXGIFactory2> factory;
        ComPtr<IDXGISwapChain1> swapChain;
        ComPtr<IDXGISwapChain3> swapChain3;
        ComPtr<ID3D11Texture2D> outputTexture;
        ComPtr<ID3D11RenderTargetView> backBuffer;
        ComPtr<ID3D11Texture2D> sceneBuffer;
        ComPtr<ID3D11RenderTargetView> sceneTarget;
        ComPtr<ID3D11ShaderResourceView> sceneSRV;
        ComPtr<ID3D11ShaderResourceView> sceneSRVLinear;
        ComPtr<ID3D11BlendState> blendState;
        ComPtr<ID3D11RasterizerState> rasterizerNoScissor;
        ComPtr<ID3D11RasterizerState> rasterizerScissor;
        ComPtr<ID3D11SamplerState> compositorSampler;
        DX11Pipeline compositor;
        ID3D11RenderTargetView* currentTarget{};
        // Depth pass state, created lazily by the first DX11DepthTestBegin.
        ComPtr<ID3D11Texture2D> depthBuffer;
        ComPtr<ID3D11DepthStencilView> depthView;
        ComPtr<ID3D11DepthStencilState> depthTestState;
        ComPtr<ID3D11DepthStencilState> depthRestoreState;
        DXGI_FORMAT depthFormat{ DXGI_FORMAT_UNKNOWN };
        int depthWidth{};
        int depthHeight{};
        HWND hwnd{};
        int backBufferWidth{};
        int backBufferHeight{};
        int targetWidth{};
        int targetHeight{};
        bool scissorEnabled{};
        bool hdrActive{};
        bool hdrAvailable{};
        bool vsync{};
        bool tearingSupported{};
        bool outputDirty{};
        ULONGLONG nextOutputCheck{};
        HMONITOR currentMonitor{};
        float paperWhiteNits{ 203.f };
        DX11OutputMode requestedMode{ DX11OutputMode::Auto };
        DXGI_FORMAT format{ DXGI_FORMAT_UNKNOWN };
        DXGI_COLOR_SPACE_TYPE colorSpace{ DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 };
        std::string outputStatus{ "SDR" };
        std::array<uint32_t, 3> blendArgs{ UINT32_MAX, UINT32_MAX, UINT32_MAX };
    } g;

    [[noreturn]] void ThrowHr(char const* what, HRESULT hr) {
        auto message = std::format("{} failed (HRESULT 0x{:08x})", what, static_cast<unsigned long>(hr));
        XX_THROW(std::move(message));
    }

    D3D11_BLEND ToBlendFactor(uint32_t value) {
        switch (value) {
        case 0: return D3D11_BLEND_ZERO;
        case 1: return D3D11_BLEND_ONE;
        case 0x0302: return D3D11_BLEND_SRC_ALPHA;
        case 0x0303: return D3D11_BLEND_INV_SRC_ALPHA;
        case 0x0304: return D3D11_BLEND_DEST_ALPHA;
        case 0x0305: return D3D11_BLEND_INV_DEST_ALPHA;
        case 0x0306: return D3D11_BLEND_DEST_COLOR;
        case 0x0307: return D3D11_BLEND_INV_DEST_COLOR;
        case 0x0300: return D3D11_BLEND_SRC_COLOR;
        case 0x0301: return D3D11_BLEND_INV_SRC_COLOR;
        case 0x0308: return D3D11_BLEND_SRC_ALPHA_SAT;
        default: XX_THROW(std::format("Unsupported legacy blend factor: {}", value));
        }
    }

    D3D11_BLEND_OP ToBlendOp(uint32_t value) {
        switch (value) {
        case 0x8006: return D3D11_BLEND_OP_ADD;
        case 0x800A: return D3D11_BLEND_OP_SUBTRACT;
        case 0x800B: return D3D11_BLEND_OP_REV_SUBTRACT;
        case 0x8007: return D3D11_BLEND_OP_MIN;
        case 0x8008: return D3D11_BLEND_OP_MAX;
        default: XX_THROW(std::format("Unsupported legacy blend operation: {}", value));
        }
    }

    void MakeBackBuffer() {
        ComPtr<ID3D11Texture2D> texture;
        auto hr = g.swapChain->GetBuffer(0, IID_PPV_ARGS(&texture));
        if (FAILED(hr)) ThrowHr("IDXGISwapChain::GetBuffer", hr);
        hr = g.device->CreateRenderTargetView(texture.Get(), nullptr, &g.backBuffer);
        if (FAILED(hr)) ThrowHr("ID3D11Device::CreateRenderTargetView", hr);
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        g.outputTexture = texture;
        g.backBufferWidth = static_cast<int>(desc.Width);
        g.backBufferHeight = static_cast<int>(desc.Height);
    }

    void MakeSceneBuffer(int width, int height) {
        g.sceneBuffer.Reset();
        g.sceneTarget.Reset();
        g.sceneSRV.Reset();
        g.sceneSRVLinear.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = g.hdrActive ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        auto hr = g.device->CreateTexture2D(&desc, nullptr, &g.sceneBuffer);
        if (FAILED(hr)) ThrowHr("Create scene texture", hr);
        hr = g.device->CreateRenderTargetView(g.sceneBuffer.Get(), nullptr, &g.sceneTarget);
        if (FAILED(hr)) ThrowHr("Create scene RTV", hr);
        hr = g.device->CreateShaderResourceView(g.sceneBuffer.Get(), nullptr, &g.sceneSRV);
        if (FAILED(hr)) ThrowHr("Create scene SRV", hr);
        constexpr float clearColor[4]{};
        g.context->ClearRenderTargetView(g.sceneTarget.Get(), clearColor);
    }

    void BindBackBufferView() {
        if (!g.context || !g.sceneTarget) return;
        auto target = g.sceneTarget.Get();
        g.context->OMSetRenderTargets(1, &target, nullptr);
        g.currentTarget = target;
        g.targetWidth = g.backBufferWidth;
        g.targetHeight = g.backBufferHeight;
        DX11SetScissorEnabled(false);
        DX11Viewport(g.targetWidth, g.targetHeight);
    }

    void BindOutputBuffer() {
        if (!g.context || !g.backBuffer) return;
        auto target = g.backBuffer.Get();
        g.context->OMSetRenderTargets(1, &target, nullptr);
        g.currentTarget = target;
        DX11SetScissorEnabled(false);
        DX11Viewport(g.backBufferWidth, g.backBufferHeight);
    }

    bool MonitorSupportsHDR() {
        if (!g.factory || !g.hwnd) return false;
        auto monitor = MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST);
        for (UINT adapterIndex = 0;; ++adapterIndex) {
            ComPtr<IDXGIAdapter1> adapter;
            auto hr = g.factory->EnumAdapters1(adapterIndex, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(hr)) continue;
            for (UINT outputIndex = 0;; ++outputIndex) {
                ComPtr<IDXGIOutput> output;
                hr = adapter->EnumOutputs(outputIndex, &output);
                if (hr == DXGI_ERROR_NOT_FOUND) break;
                if (FAILED(hr)) continue;
                DXGI_OUTPUT_DESC outputDesc{};
                if (FAILED(output->GetDesc(&outputDesc)) || outputDesc.Monitor != monitor) continue;
                ComPtr<IDXGIOutput6> output6;
                if (FAILED(output.As(&output6))) return false;
                DXGI_OUTPUT_DESC1 desc1{};
                if (FAILED(output6->GetDesc1(&desc1))) return false;
                return desc1.BitsPerColor >= 10
                    && (desc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020
                        || desc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709);
            }
        }
        return false;
    }

    HRESULT CreateSwapChain(bool useHDR) {
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(g.backBufferWidth);
        desc.Height = static_cast<UINT>(g.backBufferHeight);
        desc.Format = useHDR ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc.Flags = g.tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        auto hr = g.factory->CreateSwapChainForHwnd(g.device.Get(), g.hwnd, &desc, nullptr, nullptr, &g.swapChain);
        if (FAILED(hr) && desc.Flags) {
            g.tearingSupported = false;
            desc.Flags = 0;
            hr = g.factory->CreateSwapChainForHwnd(g.device.Get(), g.hwnd, &desc, nullptr, nullptr, &g.swapChain);
        }
        if (FAILED(hr)) return hr;

        // SystemWindow handles Alt+Enter itself; keep DXGI from also entering exclusive fullscreen.
        hr = g.factory->MakeWindowAssociation(g.hwnd, DXGI_MWA_NO_ALT_ENTER);
        if (FAILED(hr)) return hr;

        if (FAILED(g.swapChain.As(&g.swapChain3))) return E_NOINTERFACE;
        auto colorSpace = useHDR ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709
            : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
        UINT support{};
        hr = g.swapChain3->CheckColorSpaceSupport(colorSpace, &support);
        if (FAILED(hr) || !(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) return E_INVALIDARG;
        hr = g.swapChain3->SetColorSpace1(colorSpace);
        if (FAILED(hr)) return hr;
        g.format = desc.Format;
        g.colorSpace = colorSpace;
        return S_OK;
    }

    void ReleaseOutputBuffers() {
        if (g.context) {
            DX11UnbindShaderResources();
            g.context->OMSetRenderTargets(0, nullptr, nullptr);
        }
        g.currentTarget = nullptr;
        g.backBuffer.Reset();
    g.outputTexture.Reset();
        g.sceneTarget.Reset();
        g.sceneSRV.Reset();
        g.sceneSRVLinear.Reset();
        g.sceneBuffer.Reset();
        g.swapChain3.Reset();
        g.swapChain.Reset();
    }

    bool RecreateSwapChain() {
        auto hadOldOutput = static_cast<bool>(g.swapChain);
        auto oldHDR = g.hdrActive;
        auto oldStatus = g.outputStatus;
        ReleaseOutputBuffers();
        g.currentMonitor = MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST);
        g.hdrAvailable = MonitorSupportsHDR();
        auto requestHDR = g.requestedMode == DX11OutputMode::HDR
            || (g.requestedMode == DX11OutputMode::Auto && g.hdrAvailable);
        auto hr = requestHDR && g.hdrAvailable ? CreateSwapChain(true) : E_FAIL;
        if (SUCCEEDED(hr)) {
            g.hdrActive = true;
            g.outputStatus = "HDR scRGB";
        }
        else {
            ReleaseOutputBuffers();
            g.hdrActive = false;
            hr = CreateSwapChain(false);
            if (FAILED(hr)) {
                ReleaseOutputBuffers();
                if (hadOldOutput) {
                    g.hdrActive = oldHDR;
                    auto rollbackHr = CreateSwapChain(oldHDR);
                    if (SUCCEEDED(rollbackHr)) {
                        try {
                            MakeBackBuffer();
                            MakeSceneBuffer(g.backBufferWidth, g.backBufferHeight);
                            BindBackBufferView();
                            g.outputStatus = std::format("{}; requested output failed, retained previous mode", oldStatus);
                            g.outputDirty = false;
                            return true;
                        }
                        catch (...) {
                            ReleaseOutputBuffers();
                        }
                    }
                }
                g.outputStatus = "Swapchain creation failed";
                g.outputDirty = hadOldOutput;
                return false;
            }
            if (g.requestedMode == DX11OutputMode::HDR) {
                g.outputStatus = g.hdrAvailable ? "HDR setup failed; using SDR" : "HDR unavailable; using SDR";
            }
            else if (g.requestedMode == DX11OutputMode::Auto && !g.hdrAvailable) {
                g.outputStatus = "HDR display inactive; using SDR";
            }
            else {
                g.outputStatus = "SDR";
            }
        }
        try {
            MakeBackBuffer();
            MakeSceneBuffer(g.backBufferWidth, g.backBufferHeight);
            BindBackBufferView();
        }
        catch (...) {
            ReleaseOutputBuffers();
            g.outputStatus = "Output buffers unavailable";
            g.outputDirty = hadOldOutput;
            return false;
        }
        g.outputDirty = false;
        g.nextOutputCheck = GetTickCount64() + 1000;
        return true;
    }

    std::string NumberedSource(std::string_view source) {
        std::string result;
        result.reserve(source.size() + 32);
        size_t line = 1;
        size_t begin = 0;
        for (;;) {
            auto end = source.find('\n', begin);
            result += std::to_string(line++);
            result += ": ";
            if (end == std::string_view::npos) {
                result.append(source.data() + begin, source.size() - begin);
                break;
            }
            result.append(source.data() + begin, end - begin);
            result += '\n';
            begin = end + 1;
        }
        return result;
    }

    ComPtr<ID3DBlob> Compile(std::string_view source, char const* target) {
        UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
        flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
        ComPtr<ID3DBlob> code;
        ComPtr<ID3DBlob> errors;
        auto hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target,
            flags, 0, &code, &errors);
        if (FAILED(hr)) {
            std::string diagnostics = errors
                ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize())
                : "no compiler diagnostics";
            auto message = std::format("D3DCompile {} failed: {}", target, diagnostics);
            auto logMessage = std::format("{}\nshader source:\n{}", message, NumberedSource(source));
            XX_LOG_ERROR(logMessage);
            throw std::move(message);
        }
        return code;
    }

}

char const* DX11OutputModeName(DX11OutputMode mode) {
    switch (mode) {
    case DX11OutputMode::SDR: return "SDR";
    case DX11OutputMode::HDR: return "HDR";
    default: return "Auto";
    }
}

bool DX11Init(void* hwnd, int width, int height, DX11OutputConfig const& config) {
    if (!hwnd || width <= 0 || height <= 0) return false;
    DX11Shutdown();
    g.hwnd = static_cast<HWND>(hwnd);
    g.backBufferWidth = width;
    g.backBufferHeight = height;
    g.requestedMode = config.mode;
    g.vsync = config.vsync;
    g.paperWhiteNits = std::clamp(config.paperWhiteNits, 80.f, 1000.f);

    constexpr D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0
    };
    D3D_FEATURE_LEVEL level{};
    auto flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
        &g.device, &level, &g.context);
    if (hr == E_INVALIDARG) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
            levels + 1, static_cast<UINT>(std::size(levels) - 1), D3D11_SDK_VERSION,
            &g.device, &level, &g.context);
    }
    if (FAILED(hr)) {
        DX11Shutdown();
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(g.device.As(&dxgiDevice)) || FAILED(dxgiDevice->GetAdapter(&adapter))
        || FAILED(adapter->GetParent(IID_PPV_ARGS(&g.factory)))) {
        DX11Shutdown();
        return false;
    }
    ComPtr<IDXGIFactory5> factory5;
    if (SUCCEEDED(g.factory.As(&factory5))) {
        BOOL tearing{};
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
            &tearing, sizeof(tearing)))) {
            g.tearingSupported = tearing != FALSE;
        }
    }

    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    raster.ScissorEnable = FALSE;
    hr = g.device->CreateRasterizerState(&raster, &g.rasterizerNoScissor);
    if (FAILED(hr)) ThrowHr("CreateRasterizerState", hr);
    raster.ScissorEnable = TRUE;
    hr = g.device->CreateRasterizerState(&raster, &g.rasterizerScissor);
    if (FAILED(hr)) ThrowHr("CreateRasterizerState", hr);
    g.context->RSSetState(g.rasterizerNoScissor.Get());

    if (!RecreateSwapChain()) {
        DX11Shutdown();
        return false;
    }

    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    hr = g.device->CreateSamplerState(&sampler, &g.compositorSampler);
    if (FAILED(hr)) ThrowHr("Create HDR compositor sampler", hr);

    try {
        g.compositor.Init(R"(
struct Output { float4 position : SV_POSITION; float2 uv : TEXCOORD; };
Output main(uint id : SV_VertexID) {
    float2 positions[3] = { float2(-1, -1), float2(-1, 3), float2(3, -1) };
    Output o;
    o.position = float4(positions[id], 0, 1);
    o.uv = positions[id] * float2(0.5, -0.5) + 0.5;
    return o;
})", R"(
Texture2D<float4> Scene : register(t0);
SamplerState SceneSampler : register(s0);
cbuffer OutputConfig : register(b0) {
    float paperScale;
    float hdrEnabled;
    float2 padding;
};
float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD) : SV_TARGET {
    float3 color = Scene.Sample(SceneSampler, uv).rgb;
    if (hdrEnabled > 0.5) {
        float3 low = color / 12.92;
        float3 high = pow(max((color + 0.055) / 1.055, 0.0), 2.4);
        color = lerp(low, high, step(0.04045, color)) * paperScale;
    }
    return float4(color, 1.0);
})", {}, sizeof(XY), sizeof(XY));
        DX11SetBlend({ 1, 0x0303, 0x8006 });
    }
    catch (...) {
        DX11Shutdown();
        throw;
    }
    return true;
}

void DX11Resize(int width, int height) {
    if (!g.swapChain || width <= 0 || height <= 0) return;
    DX11UnbindShaderResources();
    g.context->OMSetRenderTargets(0, nullptr, nullptr);
    g.currentTarget = nullptr;
    g.backBuffer.Reset();
    g.outputTexture.Reset();
    g.sceneTarget.Reset();
    g.sceneSRV.Reset();
    g.sceneSRVLinear.Reset();
    g.sceneBuffer.Reset();
    auto flags = g.tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    auto hr = g.swapChain->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), g.format, flags);
    if (FAILED(hr)) ThrowHr("IDXGISwapChain::ResizeBuffers", hr);
    g.backBufferWidth = width;
    g.backBufferHeight = height;
    MakeBackBuffer();
    MakeSceneBuffer(width, height);
    BindBackBufferView();
}

bool DX11SetOutputMode(DX11OutputMode mode) {
    if (!g.swapChain) return false;
    if (mode != g.requestedMode) {
        g.requestedMode = mode;
        g.outputDirty = true;
    }
    return true;
}

void DX11RefreshOutput() {
    if (!g.swapChain || !g.hwnd) return;
    auto now = GetTickCount64();
    if (now >= g.nextOutputCheck) {
        auto monitor = MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST);
        auto hdrAvailable = MonitorSupportsHDR();
        if (monitor != g.currentMonitor || hdrAvailable != g.hdrAvailable) {
            g.currentMonitor = monitor;
            g.hdrAvailable = hdrAvailable;
            g.outputDirty = true;
        }
        g.nextOutputCheck = now + 1000;
    }
    if (g.outputDirty && !RecreateSwapChain()) {
        g.outputStatus = "Output change failed";
        XX_LOG_ERROR(g.outputStatus);
    }
}

DX11OutputInfo DX11GetOutputInfo() {
    return { g.requestedMode, g.format, g.colorSpace, g.hdrActive, g.hdrAvailable,
        g.vsync, g.tearingSupported, g.paperWhiteNits, g.outputStatus };
}

void DX11SetVSync(bool enabled) { g.vsync = enabled; }
void DX11SetPaperWhite(float nits) { g.paperWhiteNits = std::clamp(nits, 80.f, 1000.f); }


void DX11Clear(RGBA8 color) {
    if (!g.context || !g.currentTarget) return;
    float rgba[] = { color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f };
    g.context->ClearRenderTargetView(g.currentTarget, rgba);
}

void DX11Viewport(int width, int height, int x, int y) {
    if (!g.context || width <= 0 || height <= 0) return;
    D3D11_VIEWPORT viewport{};
    viewport.TopLeftX = static_cast<float>(x);
    viewport.TopLeftY = static_cast<float>(y);
    viewport.Width = static_cast<float>(width);
    viewport.Height = static_cast<float>(height);
    viewport.MinDepth = 0.f;
    viewport.MaxDepth = 1.f;
    g.context->RSSetViewports(1, &viewport);
}

void DX11Compose() {
    if (!g.swapChain || !g.backBuffer || !g.sceneSRV) return;
    DX11UnbindShaderResources();
    BindOutputBuffer();
    g.context->RSSetState(g.rasterizerNoScissor.Get());
    g.context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    g.compositor.Bind(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    struct OutputConstants {
        float paperScale, hdrEnabled, padding[2];
    } constants{ g.paperWhiteNits / 80.f, g.hdrActive ? 1.f : 0.f, {} };
    g.compositor.SetConstants(0, &constants, sizeof(constants));
    DX11BindShaderResource(0, g.sceneSRV.Get(), g.compositorSampler.Get());
    g.compositor.Draw(3);
    DX11UnbindShaderResources();
    BindBackBufferView();
    auto blendArgs = g.blendArgs;
    g.blendArgs = { UINT32_MAX, UINT32_MAX, UINT32_MAX };
    DX11SetBlend(blendArgs);
}

ID3D11Texture2D* DX11GetOutputTexture() { return g.outputTexture.Get(); }

void DX11Present() {
    if (!g.swapChain) return;
    static unsigned presentCount{};
    if (presentCount < 3) {
        XX_LOG_ERROR_TRACE(std::format("TRACE DX11Present #{} target={}x{} hdr={} vsync={}",
            presentCount + 1, g.targetWidth, g.targetHeight, g.hdrActive ? 1 : 0, g.vsync ? 1 : 0));
        ++presentCount;
    }
    DX11Compose();
    auto flags = !g.vsync && g.tearingSupported ? DXGI_PRESENT_ALLOW_TEARING : 0;
    auto hr = g.swapChain->Present(g.vsync ? 1 : 0, flags);
    if (FAILED(hr)) {
        BOOL fullscreen{};
        auto stateHr = g.swapChain->GetFullscreenState(&fullscreen, nullptr);
        std::string fullscreenText = SUCCEEDED(stateHr) ? std::format("{}", fullscreen) : "unknown";
        auto operation = std::format("IDXGISwapChain::Present [syncInterval={} flags={} fullscreen={}]",
            g.vsync ? 1 : 0, flags, fullscreenText);
        ThrowHr(operation.c_str(), hr);
    }
}

void DX11Shutdown() {
    if (g.context) {
        DX11UnbindShaderResources();
        g.context->ClearState();
        g.context->Flush();
    }
    g.currentTarget = nullptr;
    g.backBuffer.Reset();
    g.outputTexture.Reset();
    g.sceneTarget.Reset();
    g.sceneSRV.Reset();
    g.sceneSRVLinear.Reset();
    g.sceneBuffer.Reset();
    g.depthView.Reset();
    g.depthBuffer.Reset();
    g.depthTestState.Reset();
    g.depthRestoreState.Reset();
    g.depthFormat = DXGI_FORMAT_UNKNOWN;
    g.depthWidth = g.depthHeight = 0;
    g.compositorSampler.Reset();
    g.compositor.Reset();
    g.blendState.Reset();
    g.rasterizerScissor.Reset();
    g.rasterizerNoScissor.Reset();
    g.swapChain3.Reset();
    g.swapChain.Reset();
    g.factory.Reset();
    g.context.Reset();
    g.device.Reset();
    g.hwnd = nullptr;
    g.backBufferWidth = g.backBufferHeight = 0;
    g.targetWidth = g.targetHeight = 0;
    g.scissorEnabled = false;
    g.hdrActive = g.hdrAvailable = g.tearingSupported = false;
    g.vsync = false;
    g.outputDirty = false;
    g.nextOutputCheck = 0;
    g.currentMonitor = nullptr;
    g.format = DXGI_FORMAT_UNKNOWN;
    g.colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    g.outputStatus = "SDR";
    g.blendArgs = { UINT32_MAX, UINT32_MAX, UINT32_MAX };
}


ID3D11Device* DX11GetDevice() {
    return g.device.Get();
}

ID3D11DeviceContext* DX11GetContext() {
    return g.context.Get();
}

void DX11SetBlend(std::array<uint32_t, 3> const& args) {
    if (!g.device || !g.context) return;
    if (g.blendArgs != args) {
        D3D11_BLEND_DESC desc{};
        auto& rt = desc.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = ToBlendFactor(args[0]);
        rt.DestBlend = ToBlendFactor(args[1]);
        rt.BlendOp = ToBlendOp(args[2]);
        rt.SrcBlendAlpha = rt.SrcBlend;
        rt.DestBlendAlpha = rt.DestBlend;
        rt.BlendOpAlpha = rt.BlendOp;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        auto hr = g.device->CreateBlendState(&desc, &g.blendState);
        if (FAILED(hr)) ThrowHr("CreateBlendState", hr);
        g.blendArgs = args;
    }
    constexpr float blendFactor[4] = { 1, 1, 1, 1 };
    g.context->OMSetBlendState(g.blendState.Get(), blendFactor, 0xffffffff);
}

void DX11BindRenderTarget(ID3D11RenderTargetView* target, int width, int height) {
    if (!g.context || !target || width <= 0 || height <= 0) return;
    DX11UnbindShaderResources();
    g.context->OMSetRenderTargets(0, nullptr, nullptr);
    g.context->OMSetRenderTargets(1, &target, nullptr);
    g.currentTarget = target;
    g.targetWidth = width;
    g.targetHeight = height;
    DX11SetScissorEnabled(false);
    DX11Viewport(width, height);
}

void DX11BindBackBuffer() {
    if (!g.context || !g.backBuffer) return;
    DX11UnbindShaderResources();
    BindBackBufferView();
}

void DX11GetRenderTargetSize(int& width, int& height) {
    width = g.targetWidth;
    height = g.targetHeight;
}

void DX11SetScissorEnabled(bool enabled) {
    if (!g.context || g.scissorEnabled == enabled) return;
    g.scissorEnabled = enabled;
    auto state = enabled ? g.rasterizerScissor.Get() : g.rasterizerNoScissor.Get();
    g.context->RSSetState(state);
}

void DX11SetScissorRect(int x, int y, int width, int height) {
    if (!g.context) return;
    D3D11_RECT rect{};
    rect.left = x;
    rect.top = y;
    rect.right = x + std::max(width, 0);
    rect.bottom = y + std::max(height, 0);
    g.context->RSSetScissorRects(1, &rect);
}

namespace {

    // D32_FLOAT keeps the per-sprite depth order exact at millions of slots;
    // D24_UNORM_S8_UINT is the fallback when the device rejects it.
    DXGI_FORMAT PickDepthFormat() {
        constexpr DXGI_FORMAT candidates[]{ DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D24_UNORM_S8_UINT };
        for (auto format : candidates) {
            UINT support{};
            if (SUCCEEDED(g.device->CheckFormatSupport(format, &support))
                && (support & D3D11_FORMAT_SUPPORT_DEPTH_STENCIL)) return format;
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    void EnsureDepthTarget() {
        if (!g.device || !g.context || g.targetWidth <= 0 || g.targetHeight <= 0) return;
        if (g.depthView && g.depthWidth == g.targetWidth && g.depthHeight == g.targetHeight) return;
        g.depthBuffer.Reset();
        g.depthView.Reset();
        if (g.depthFormat == DXGI_FORMAT_UNKNOWN) g.depthFormat = PickDepthFormat();
        if (g.depthFormat == DXGI_FORMAT_UNKNOWN) return;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(g.targetWidth);
        desc.Height = static_cast<UINT>(g.targetHeight);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = g.depthFormat;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        auto hr = g.device->CreateTexture2D(&desc, nullptr, &g.depthBuffer);
        if (FAILED(hr)) return;
        hr = g.device->CreateDepthStencilView(g.depthBuffer.Get(), nullptr, &g.depthView);
        if (FAILED(hr)) {
            g.depthBuffer.Reset();
            return;
        }
        g.depthWidth = g.targetWidth;
        g.depthHeight = g.targetHeight;
    }

    void EnsureDepthStates() {
        if (g.depthTestState) return;
        D3D11_DEPTH_STENCIL_DESC desc{};
        desc.DepthEnable = TRUE;
        desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        desc.DepthFunc = D3D11_COMPARISON_LESS;
        desc.StencilEnable = FALSE;
        if (FAILED(g.device->CreateDepthStencilState(&desc, &g.depthTestState))) {
            g.depthTestState.Reset();
            return;
        }
        desc.DepthEnable = FALSE;
        desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        if (FAILED(g.device->CreateDepthStencilState(&desc, &g.depthRestoreState))) g.depthRestoreState.Reset();
    }

}

bool DX11DepthTestSupported() {
    if (!g.device) return false;
    if (g.depthFormat == DXGI_FORMAT_UNKNOWN) g.depthFormat = PickDepthFormat();
    return g.depthFormat != DXGI_FORMAT_UNKNOWN;
}

bool DX11DepthTestBegin(float clearDepth) {
    if (!g.context || !g.currentTarget) return false;
    EnsureDepthStates();
    EnsureDepthTarget();
    if (!g.depthView || !g.depthTestState) return false;
    auto target = g.currentTarget;
    g.context->OMSetRenderTargets(1, &target, g.depthView.Get());
    g.context->ClearDepthStencilView(g.depthView.Get(), D3D11_CLEAR_DEPTH, std::clamp(clearDepth, 0.f, 1.f), 0);
    g.context->OMSetDepthStencilState(g.depthTestState.Get(), 0);
    return true;
}

void DX11DepthTestEnd() {
    if (!g.context) return;
    g.context->OMSetDepthStencilState(g.depthRestoreState ? g.depthRestoreState.Get() : nullptr, 0);
    if (g.currentTarget) {
        auto target = g.currentTarget;
        g.context->OMSetRenderTargets(1, &target, nullptr);
    }
    else g.context->OMSetRenderTargets(0, nullptr, nullptr);
}

void DX11BindShaderResource(UINT slot, ID3D11ShaderResourceView* resource, ID3D11SamplerState* sampler) {
    if (!g.context || slot >= D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT) return;
    if (resource && g.currentTarget) {
        ComPtr<ID3D11Resource> sampledResource;
        ComPtr<ID3D11Resource> renderResource;
        resource->GetResource(&sampledResource);
        g.currentTarget->GetResource(&renderResource);
        if (sampledResource.Get() == renderResource.Get()) {
            assert(false && "Cannot sample from the active render target");
            resource = nullptr;
        }
    }
    g.context->VSSetShaderResources(slot, 1, &resource);
    g.context->PSSetShaderResources(slot, 1, &resource);
    g.context->VSSetSamplers(slot, 1, &sampler);
    g.context->PSSetSamplers(slot, 1, &sampler);
}

void DX11UnbindShaderResources() {
    if (!g.context) return;
    ID3D11ShaderResourceView* resources[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]{};
    g.context->VSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, resources);
    g.context->PSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, resources);
}

void DX11GenerateMips(ID3D11ShaderResourceView* resource) {
    if (!g.context || !resource) return;
    if (g.currentTarget) {
        ComPtr<ID3D11Resource> sampledResource;
        ComPtr<ID3D11Resource> renderResource;
        resource->GetResource(&sampledResource);
        g.currentTarget->GetResource(&renderResource);
        assert(sampledResource.Get() != renderResource.Get());
    }
    DX11UnbindShaderResources();
    g.context->GenerateMips(resource);
}

void DX11Pipeline::Init(std::string_view vertexHlsl, std::string_view pixelHlsl,
    std::initializer_list<DX11InputElement> elements, UINT vertexStride_, UINT instanceStride_) {
    Reset();
    auto device = DX11GetDevice();
    if (!device) XX_THROW("DX11Pipeline::Init called before DX11Init");

    auto vsCode = Compile(vertexHlsl, "vs_5_0");
    auto psCode = Compile(pixelHlsl, "ps_5_0");
    auto hr = device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vertexShader);
    if (FAILED(hr)) ThrowHr("CreateVertexShader", hr);
    hr = device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &pixelShader);
    if (FAILED(hr)) ThrowHr("CreatePixelShader", hr);

    if (elements.size()) {
        std::vector<D3D11_INPUT_ELEMENT_DESC> desc;
        desc.reserve(elements.size());
        for (auto const& element : elements) {
            desc.push_back({ element.semanticName, element.semanticIndex, element.format, element.inputSlot,
                element.byteOffset, element.perInstance ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA,
                element.perInstance ? element.instanceStepRate : 0 });
        }
        hr = device->CreateInputLayout(desc.data(), static_cast<UINT>(desc.size()),
            vsCode->GetBufferPointer(), vsCode->GetBufferSize(), &inputLayout);
        if (FAILED(hr)) ThrowHr("CreateInputLayout", hr);
    }
    vertexStride = vertexStride_;
    instanceStride = instanceStride_;
}

void DX11Pipeline::UpdateBuffer(ComPtrBuffer& buffer, UINT& capacity, UINT stride, void const* data, UINT count, UINT bindFlags) {
    if (!count) return;
    auto context = DX11GetContext();
    auto device = DX11GetDevice();
    if (!context || !device || !stride || !data) XX_THROW("Invalid DX11 dynamic buffer upload");
    if (count > UINT_MAX / stride) XX_THROW("DX11 dynamic buffer size overflow");

    if (!buffer || count > capacity) {
        capacity = std::max(count, capacity ? capacity * 2 : UINT{ 64 });
        if (capacity > UINT_MAX / stride) capacity = count;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = capacity * stride;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = bindFlags;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        auto hr = device->CreateBuffer(&desc, nullptr, &buffer);
        if (FAILED(hr)) ThrowHr("CreateBuffer", hr);
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    auto hr = context->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(hr)) ThrowHr("Map dynamic buffer", hr);
    memcpy(mapped.pData, data, static_cast<size_t>(stride) * count);
    context->Unmap(buffer.Get(), 0);
}

void DX11Pipeline::UpdateVertices(void const* data, UINT count) {
    if (!count) return;
    UpdateBuffer(vertexBuffer, vertexCapacity, vertexStride, data, count, D3D11_BIND_VERTEX_BUFFER);
    auto buffer = vertexBuffer.Get();
    UINT offset{};
    DX11GetContext()->IASetVertexBuffers(0, 1, &buffer, &vertexStride, &offset);
}

void DX11Pipeline::UpdateInstances(void const* data, UINT count) {
    if (!count) return;
    UpdateBuffer(instanceBuffer, instanceCapacity, instanceStride, data, count, D3D11_BIND_VERTEX_BUFFER);
    auto buffer = instanceBuffer.Get();
    UINT offset{};
    // Begin may precede the first allocation, and later uploads may grow the buffer.
    DX11GetContext()->IASetVertexBuffers(1, 1, &buffer, &instanceStride, &offset);
}

void DX11Pipeline::UpdateIndices(uint16_t const* data, UINT count) {
    if (!count) return;
    UpdateBuffer(indexBuffer, indexCapacity, sizeof(uint16_t), data, count, D3D11_BIND_INDEX_BUFFER);
    DX11GetContext()->IASetIndexBuffer(indexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);
}

void DX11Pipeline::SetConstants(UINT slot, void const* data, UINT byteSize, bool setVertex, bool setPixel) {
    auto context = DX11GetContext();
    auto device = DX11GetDevice();
    if (!context || !device || slot >= constantBuffers.size() || !data || !byteSize) return;
    UINT alignedSize = (byteSize + 15u) & ~15u;
    if (alignedSize > 65536u) XX_THROW("DX11 constant buffer exceeds 64 KB");
    if (!constantBuffers[slot] || constantBufferSizes[slot] != alignedSize) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = alignedSize;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        auto hr = device->CreateBuffer(&desc, nullptr, &constantBuffers[slot]);
        if (FAILED(hr)) ThrowHr("CreateBuffer constant", hr);
        constantBufferSizes[slot] = alignedSize;
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    auto hr = context->Map(constantBuffers[slot].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(hr)) ThrowHr("Map constant buffer", hr);
    memcpy(mapped.pData, data, byteSize);
    if (alignedSize > byteSize) memset(static_cast<uint8_t*>(mapped.pData) + byteSize, 0, alignedSize - byteSize);
    context->Unmap(constantBuffers[slot].Get(), 0);
    auto buffer = constantBuffers[slot].Get();
    if (setVertex) context->VSSetConstantBuffers(slot, 1, &buffer);
    if (setPixel) context->PSSetConstantBuffers(slot, 1, &buffer);
}

void DX11Pipeline::Bind(D3D11_PRIMITIVE_TOPOLOGY topology) {
    auto context = DX11GetContext();
    if (!context) return;
    context->IASetInputLayout(inputLayout.Get());
    ID3D11Buffer* buffers[] = { vertexBuffer.Get(), instanceBuffer.Get() };
    UINT strides[] = { vertexStride, instanceStride };
    UINT offsets[] = { 0, 0 };
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetIndexBuffer(indexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(topology);
    context->VSSetShader(vertexShader.Get(), nullptr, 0);
    context->PSSetShader(pixelShader.Get(), nullptr, 0);
}

void DX11Pipeline::Draw(UINT vertexCount, UINT instanceCount, UINT firstVertex) {
    if (auto context = DX11GetContext()) context->DrawInstanced(vertexCount, instanceCount, firstVertex, 0);
}

void DX11Pipeline::DrawIndexed(UINT indexCount, UINT instanceCount, UINT startIndex) {
    if (auto context = DX11GetContext()) {
        if (instanceCount == 1) context->DrawIndexed(indexCount, startIndex, 0);
        else context->DrawIndexedInstanced(indexCount, instanceCount, startIndex, 0, 0);
    }
}

void DX11Pipeline::Reset() {
    vertexShader.Reset();
    pixelShader.Reset();
    inputLayout.Reset();
    vertexBuffer.Reset();
    instanceBuffer.Reset();
    indexBuffer.Reset();
    for (auto& buffer : constantBuffers) buffer.Reset();
    constantBufferSizes.fill(0);
    vertexStride = instanceStride = 0;
    vertexCapacity = instanceCapacity = indexCapacity = 0;
}

}
