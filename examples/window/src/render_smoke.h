#pragma once

inline float HDRHalfToFloat(uint16_t half) {
    uint32_t sign = static_cast<uint32_t>(half & 0x8000u) << 16;
    uint32_t exponent = (half >> 10) & 0x1fu;
    uint32_t mantissa = half & 0x03ffu;
    uint32_t bits{};
    if (!exponent) {
        if (!mantissa) bits = sign;
        else {
            int e = -14;
            while ((mantissa & 0x0400u) == 0) { mantissa <<= 1; --e; }
            mantissa &= 0x03ffu;
            bits = sign | (static_cast<uint32_t>(e + 127) << 23) | (mantissa << 13);
        }
    }
    else if (exponent == 31) bits = sign | 0x7f800000u | (mantissa << 13);
    else bits = sign | ((exponent + 112u) << 23) | (mantissa << 13);
    return std::bit_cast<float>(bits);
}

#if XX_DX_VERSION == 11
inline std::array<float, 4> ReadOutputPixel(int x, int y) {
    using Microsoft::WRL::ComPtr;
    auto texture = xx::DXGetOutputTexture();
    if (!texture) XX_THROW("No output texture for readback");
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    auto hr = xx::DXGetDevice()->CreateTexture2D(&desc, nullptr, &staging);
    if (FAILED(hr)) XX_THROW("Output staging texture creation failed");
    auto context = xx::DX11GetContext();
    context->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) XX_THROW("Output texture readback failed");
    x = (std::clamp)(x, 0, static_cast<int>(desc.Width) - 1);
    y = (std::clamp)(y, 0, static_cast<int>(desc.Height) - 1);
    auto pixel = static_cast<uint8_t const*>(mapped.pData) + size_t(y) * mapped.RowPitch;
    std::array<float, 4> rgba{};
    if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        auto samples = reinterpret_cast<uint16_t const*>(pixel) + x * 4;
        for (size_t i = 0; i < 4; ++i) rgba[i] = HDRHalfToFloat(samples[i]);
    }
    else {
        auto samples = pixel + size_t(x) * 4;
        for (size_t i = 0; i < 4; ++i) rgba[i] = samples[i] / 255.f;
    }
    context->Unmap(staging.Get(), 0);
    return rgba;
}
#else
inline std::array<float, 4> ReadSmokePixel(xx::DX12Texture const& texture, int x, int y) {
    if (!texture) XX_THROW("No texture for readback");
    auto desc = texture.GetDesc();
    x = (std::clamp)(x, 0, static_cast<int>(desc.Width) - 1);
    y = (std::clamp)(y, 0, static_cast<int>(desc.Height) - 1);
    std::array<float, 4> rgba{};
    if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        uint16_t samples[4];
        texture.Read(samples, sizeof(samples), x, y, 1, 1);
        for (size_t i = 0; i < 4; ++i) rgba[i] = HDRHalfToFloat(samples[i]);
    }
    else {
        uint8_t samples[4];
        texture.Read(samples, sizeof(samples), x, y, 1, 1);
        for (size_t i = 0; i < 4; ++i) rgba[i] = samples[i] / 255.f;
    }
    return rgba;
}

inline std::array<float, 4> ReadOutputPixel(int x, int y) {
    return ReadSmokePixel(xx::DXGetOutputTexture(), x, y);
}

inline void CheckBufferGrowth() {
    struct Instance { float x, y, r, g, b; };
    xx::DXPipeline pipeline;
    pipeline.Init(R"(
struct Output { float4 position : SV_POSITION; float3 color : COLOR; };
Output main(float2 vertex : POSITION, float2 offset : TEXCOORD, float3 color : COLOR) {
    Output o;
    o.position = float4(vertex + offset, 0.5, 1);
    o.color = color;
    return o;
})", R"(
float4 main(float4 position : SV_POSITION, float3 color : COLOR) : SV_TARGET {
    return float4(color, 1);
})", {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0, true },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, offsetof(Instance, r), true }
    }, sizeof(xx::XY), sizeof(Instance));
    xx::DXBindBackBuffer();
    xx::DXClear(0x000000_rgb);
    pipeline.Bind();
    std::array<xx::XY, 129> vertices{};
    std::array<uint16_t, 129> indices{};
    std::array<Instance, 129> instances{};
    // The second draw uses the ends of all three grown buffers. Leave the
    // earlier entries degenerate or offscreen so stale bindings cannot pass.
    for (UINT count : { 3u, 129u }) {
        vertices.fill({});
        indices.fill(0);
        instances.fill({ 3, 3, 0, 0, 0 });
        vertices[count - 3] = { 0, .3f };
        vertices[count - 2] = { .3f, -.3f };
        vertices[count - 1] = { -.3f, -.3f };
        for (UINT i = count - 3; i < count; ++i) indices[i] = static_cast<uint16_t>(i);
        if (count == 3) {
            instances[0] = { -.5f, .5f, 1, 0, 0 };
            instances[1] = {  .5f, .5f, 0, 1, 0 };
        }
        else {
            instances[count - 2] = { -.5f, -.5f, 0, 0, 1 };
            instances[count - 1] = {  .5f, -.5f, 1, 1, 0 };
        }
        pipeline.UpdateVertices(vertices.data(), count);
        pipeline.UpdateInstances(instances.data(), count);
        pipeline.UpdateIndices(indices.data(), count);
        pipeline.DrawIndexed(3, count, count - 3);
    }
    // Overwrite every input again before the first read submits the list.
    vertices.fill({});
    instances.fill({});
    indices.fill(0);
    pipeline.UpdateVertices(vertices.data(), 129);
    pipeline.UpdateInstances(instances.data(), 129);
    pipeline.UpdateIndices(indices.data(), 129);
    auto target = xx::DX12GetRenderTarget();
    if (!target) XX_THROW("Missing growth test render target");
    auto desc = target.GetDesc();
    auto check = [&](int x, int y, float r, float g, float b) {
        auto pixel = ReadSmokePixel(target, int(desc.Width * x / 4), int(desc.Height * y / 4));
        if (!(std::abs(pixel[0] - r) < .01f && std::abs(pixel[1] - g) < .01f && std::abs(pixel[2] - b) < .01f))
            XX_THROW(std::format("Dynamic buffer binding regression at ({}/4, {}/4): RGB = {}, {}, {}",
                x, y, pixel[0], pixel[1], pixel[2]));
    };
    check(1, 1, 1, 0, 0);
    check(3, 1, 0, 1, 0);
    check(1, 3, 0, 0, 1);
    check(3, 3, 1, 1, 0);
    std::println(std::cout, "buffer binding: first allocation and growth passed (vertex/instance/index)");
}
#endif

inline int RunRenderSmoke(char const* readbackPath, unsigned frameLimit,
    xx::DXOutputMode outputMode = xx::DXOutputMode::Auto, bool vsync = false, bool hdrPattern = false) {
    xx::SystemWindow window;
    xx::SystemWindowDesc desc;
    desc.width = 960;
    desc.height = 600;
    desc.title = "examples_window - Direct3D triangle";
    if (!window.Create(desc)) return 1;
    if (!xx::DXInit(window.NativeHandle(), desc.width, desc.height)) return 2;
    if (!xx::DXSetOutputMode(outputMode)) XX_THROW("Cannot set requested output mode");
    xx::DXSetVSync(vsync);
    xx::DXRefreshOutput();
    auto outputInfo = xx::DXGetOutputInfo();
    std::println(std::cout, "output: requested={} effective={} format={} colorspace={} hdrDisplay={:d} vsync={:d} tearing={:d}",
        static_cast<unsigned>(outputInfo.requested), outputInfo.status,
        static_cast<unsigned>(outputInfo.format), static_cast<unsigned>(outputInfo.colorSpace),
        outputInfo.hdrAvailable, outputInfo.vsync, outputInfo.tearingSupported);
    struct Cleanup {
        ~Cleanup() { xx::DXShutdown(); }
    } cleanup;
    xx::DXPipeline pipeline;
    pipeline.Init(R"(
struct Output { float4 position : SV_POSITION; float3 color : COLOR; };
Output main(uint id : SV_VertexID) {
    float2 positions[3] = { float2(0, 0.7), float2(0.7, -0.7), float2(-0.7, -0.7) };
    float3 colors[3] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1) };
    Output o;
    o.position = float4(positions[id], 0.5, 1);
    o.color = colors[id];
    return o;
})", R"(
float4 main(float4 position : SV_POSITION, float3 color : COLOR) : SV_TARGET {
    return float4(color, 1);
})", {}, sizeof(xx::XY), sizeof(xx::XY));
    xx::DXPipeline patternPipeline;
    if (hdrPattern) {
        patternPipeline.Init(R"(
struct Output { float4 position : SV_POSITION; };
Output main(uint id : SV_VertexID) {
    float2 positions[3] = { float2(-1, -1), float2(-1, 3), float2(3, -1) };
    Output o; o.position = float4(positions[id], 0, 1); return o;
})", R"(
cbuffer PatternConfig : register(b0) { float outputWidth; float3 padding; };
float EncodeExtendedSRGB(float linearValue) {
    return linearValue <= 0.0031308 ? linearValue * 12.92
        : 1.055 * pow(linearValue, 1.0 / 2.4) - 0.055;
}
float4 main(float4 position : SV_POSITION) : SV_TARGET {
    uint column = min((uint)(position.x * 7.0 / outputWidth), 6u);
    float levels[7] = { 0.005, 0.18, 0.5, 1.0, 2.0, 4.0, 8.0 };
    float value = EncodeExtendedSRGB(levels[column]);
    return float4(value.xxx, 1.0);
})", {}, sizeof(xx::XY), sizeof(xx::XY));
    }
    std::println(std::cout, "instance layout: Quad.rect={}, QuadEx.rect={}, QuadEx.tiling={}",
        offsetof(xx::Shader_QuadData, texRect), offsetof(xx::Shader_QuadExData, texRect),
        offsetof(xx::Shader_QuadExData, tiling));
#if XX_DX_VERSION == 11
    // Check both first allocation and growth after Bind, as used by Commit.
    std::array<xx::XY, 129> bufferData{};
    std::array<uint16_t, 129> indexData{};
    pipeline.Bind();
    for (UINT count : { 1u, 129u }) {
        pipeline.UpdateVertices(bufferData.data(), count);
        pipeline.UpdateInstances(bufferData.data(), count);
        pipeline.UpdateIndices(indexData.data(), count);
        Microsoft::WRL::ComPtr<ID3D11Buffer> vertex, instance, index;
        UINT vertexStride{}, instanceStride{}, vertexOffset{}, instanceOffset{}, indexOffset{};
        DXGI_FORMAT indexFormat{};
        auto context = xx::DX11GetContext();
        context->IAGetVertexBuffers(0, 1, &vertex, &vertexStride, &vertexOffset);
        context->IAGetVertexBuffers(1, 1, &instance, &instanceStride, &instanceOffset);
        context->IAGetIndexBuffer(&index, &indexFormat, &indexOffset);
        if (vertex.Get() != pipeline.vertexBuffer.Get() || instance.Get() != pipeline.instanceBuffer.Get()
            || index.Get() != pipeline.indexBuffer.Get() || vertexStride != sizeof(xx::XY)
            || instanceStride != sizeof(xx::XY) || vertexOffset || instanceOffset || indexOffset
            || indexFormat != DXGI_FORMAT_R16_UINT) XX_THROW("Dynamic buffer binding regression");
    }
    std::println(std::cout, "buffer binding: first allocation and growth passed (vertex/instance/index)");
#else
    CheckBufferGrowth();
#endif
    unsigned frame{};
    int width = desc.width, height = desc.height;
    while (!window.ShouldClose() && (!frameLimit || frame < frameLimit)) {
        window.PollEvents();
        if (window.ShouldClose()) break;
        auto size = window.ClientSize();
        if (size.width <= 0 || size.height <= 0 || window.Minimized()) {
            Sleep(10);
            continue;
        }
        if (size.width != width || size.height != height) {
            width = size.width;
            height = size.height;
            xx::DXResize(width, height);
        }
        xx::DXBindBackBuffer();
        xx::DXClear(0x182040_rgb);
        pipeline.Bind();
        pipeline.Draw(3);
        if (hdrPattern) {
            struct PatternConstants { float width, padding[3]; } constants{ static_cast<float>(width), {} };
            patternPipeline.Bind();
            patternPipeline.SetConstants(0, &constants, sizeof(constants));
            patternPipeline.Draw(3);
        }
        if (frame == 2 && readbackPath && *readbackPath) {
#if XX_DX_VERSION == 11
            using Microsoft::WRL::ComPtr;
            auto context = xx::DX11GetContext();
            ComPtr<ID3D11RenderTargetView> target;
            context->OMGetRenderTargets(1, &target, nullptr);
            ComPtr<ID3D11Resource> resource;
            target->GetResource(&resource);
            ComPtr<ID3D11Texture2D> texture;
            auto hr = resource.As(&texture);
            if (FAILED(hr)) XX_THROW("Triangle back buffer is not a texture");
            D3D11_TEXTURE2D_DESC stagingDesc{};
            texture->GetDesc(&stagingDesc);
            stagingDesc.Usage = D3D11_USAGE_STAGING;
            stagingDesc.BindFlags = 0;
            stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            stagingDesc.MiscFlags = 0;
            ComPtr<ID3D11Texture2D> staging;
            hr = xx::DXGetDevice()->CreateTexture2D(&stagingDesc, nullptr, &staging);
            if (FAILED(hr)) XX_THROW("Triangle staging texture creation failed");
            context->CopyResource(staging.Get(), texture.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
            if (FAILED(hr)) XX_THROW("Triangle back buffer readback failed");
            auto rowPitch = mapped.RowPitch;
            auto half = stagingDesc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
            auto data = static_cast<uint8_t const*>(mapped.pData);
#else
            auto texture = xx::DX12GetRenderTarget();
            if (!texture) XX_THROW("Missing triangle render target");
            auto half = texture.GetDesc().Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
            UINT rowPitch = width * (half ? 8u : 4u);
            std::vector<uint16_t> pixels(size_t(rowPitch) * height / sizeof(uint16_t));
            texture.Read(pixels.data(), rowPitch, 0, 0, width, height);
            auto data = reinterpret_cast<uint8_t const*>(pixels.data());
#endif
            unsigned colored{};
            {
#if XX_DX_VERSION == 11
                struct UnmapReadback {
                    ID3D11DeviceContext* context;
                    ID3D11Texture2D* texture;
                    ~UnmapReadback() { context->Unmap(texture, 0); }
                } unmap{ context, staging.Get() };
#endif
                std::ofstream file(readbackPath, std::ios::binary);
                if (!file) XX_THROW("Cannot open triangle readback output");
                file << std::format("P6\n{} {}\n255\n", width, height);
                for (int y = 0; y < height; ++y) {
                    auto row = data + size_t(y) * rowPitch;
                    for (int x = 0; x < width; ++x) {
                        std::array<uint8_t, 3> rgb{};
                        if (half) {
                            auto pixel = reinterpret_cast<uint16_t const*>(row) + size_t(x) * 4;
                            for (int channel = 0; channel < 3; ++channel) {
                                auto value = (std::clamp)(HDRHalfToFloat(pixel[channel]), 0.f, 1.f);
                                rgb[channel] = static_cast<uint8_t>(value * 255.f + 0.5f);
                            }
                        }
                        else {
                            auto pixel = row + size_t(x) * 4;
                            std::copy_n(pixel, rgb.size(), rgb.begin());
                        }
                        file.write(reinterpret_cast<char const*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
                        colored += rgb[0] != 24 || rgb[1] != 32 || rgb[2] != 64;
                    }
                }
                file.close();
                if (!file) XX_THROW("Cannot write triangle readback output");
            }
            std::println(std::cout, "triangle readback: {}x{}, RowPitch={}, coloredPixels={}", width, height, rowPitch, colored);
            std::cout.flush();
            if (colored < unsigned(width * height / 10)) XX_THROW("Triangle did not reach the back buffer");
            xx::DXCompose();
            auto outputPixel = ReadOutputPixel(width / 2, height / 2);
            outputInfo = xx::DXGetOutputInfo();
            std::println(std::cout, "composited center: {:.4f} {:.4f} {:.4f} {:.4f} format={} hdr={:d} paperWhite={:.0f} nits",
                outputPixel[0], outputPixel[1], outputPixel[2], outputPixel[3],
                static_cast<unsigned>(outputInfo.format), outputInfo.hdrActive, outputInfo.paperWhiteNits);
            if (hdrPattern) {
                for (unsigned column = 3; column < 7; ++column) {
                    auto sample = ReadOutputPixel(static_cast<int>((column + 0.5f) * width / 7.f), height / 2);
                    std::println(std::cout, "HDR patch {}x: {:.4f} {:.4f} {:.4f}", 1u << (column - 3), sample[0], sample[1], sample[2]);
                    if (outputInfo.hdrActive && column == 5 && sample[0] <= 1.f)
                        XX_THROW("HDR 4x patch did not exceed SDR white in output buffer");
                }
            }
        }
        xx::DXPresent();
        ++frame;
    }
    std::println(std::cout, "triangle finished: frames={}, client={}x{}", frame, width, height);
    return 0;
}

inline int RunRenderSmoke(int argc, char** argv) {
    auto mode = xx::DXOutputMode::Auto;
    bool vsync{};
    bool hdrPattern{};
    char const* readbackPath{};
    unsigned frameLimit{};
    bool haveFrameLimit{};
    auto parseFrameLimit = [&](std::string_view value) {
        auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), frameLimit);
        if (error != std::errc{} || end != value.data() + value.size()) {
            std::println(std::cout, "Invalid render smoke frame limit: {}", value);
            return false;
        }
        return true;
    };
    for (int i = 2; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--auto") mode = xx::DXOutputMode::Auto;
        else if (arg == "--sdr") mode = xx::DXOutputMode::SDR;
        else if (arg == "--hdr") mode = xx::DXOutputMode::HDR;
        else if (arg == "--vsync") vsync = true;
        else if (arg == "--no-vsync") vsync = false;
        else if (arg == "--hdr-pattern") hdrPattern = true;
        else if (arg == "--frames") {
            if (++i >= argc) {
                std::println(std::cout, "--frames requires an unsigned frame count");
                return 1;
            }
            if (!parseFrameLimit(argv[i])) return 1;
            haveFrameLimit = true;
        }
        else if (arg == "--readback") {
            if (++i >= argc || !*argv[i] || std::string_view(argv[i]).starts_with("--")) {
                std::println(std::cout, "--readback requires an output path");
                return 1;
            }
            readbackPath = argv[i];
        }
        else if (!arg.starts_with("--") && !readbackPath) readbackPath = argv[i];
        else if (!arg.starts_with("--") && !haveFrameLimit) {
            if (!parseFrameLimit(arg)) return 1;
            haveFrameLimit = true;
        }
        else {
            std::println(std::cout, "Unknown render smoke argument: {}", arg);
            return 1;
        }
    }
    return RunRenderSmoke(readbackPath, frameLimit, mode, vsync, hdrPattern);
}
