#include <xx.h>

// stb_image's implementation is compiled once, in xx_stbimage.cpp. Only the
// declarations are needed here, so the macros must not leak into this file.
#include <stb_image.h>

namespace xx {
namespace {

#if XX_DX_VERSION == 11
    using Microsoft::WRL::ComPtr;

    D3D11_FILTER ToFilter(uint32_t filter) {
        switch (filter) {
        case GL_NEAREST: return D3D11_FILTER_MIN_MAG_MIP_POINT;
        case GL_LINEAR: return D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        default: throw std::format("Unsupported texture filter: {}", filter);
        }
    }

    D3D11_TEXTURE_ADDRESS_MODE ToAddress(uint32_t mode) {
        switch (mode) {
        case GL_REPEAT: return D3D11_TEXTURE_ADDRESS_WRAP;
        case GL_CLAMP_TO_EDGE: return D3D11_TEXTURE_ADDRESS_CLAMP;
        default: throw std::format("Unsupported texture address mode: {}", mode);
        }
    }

    void CreateSampler(GLTexture& texture, uint32_t minFilter, uint32_t magFilter, uint32_t sWrap, uint32_t tWrap) {
        auto device = DX11GetDevice();
        if (!device) throw std::string("Texture creation requires DX11Init");
        D3D11_SAMPLER_DESC desc{};
        desc.Filter = (minFilter == magFilter) ? ToFilter(minFilter) :
            (minFilter == GL_NEAREST ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR);
        desc.AddressU = ToAddress(sWrap);
        desc.AddressV = ToAddress(tWrap);
        desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        desc.MipLODBias = 0;
        desc.MaxAnisotropy = 1;
        desc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
        desc.MinLOD = 0;
        desc.MaxLOD = D3D11_FLOAT32_MAX;
        auto hr = device->CreateSamplerState(&desc, &texture.sampler);
        if (FAILED(hr)) throw std::string("CreateSamplerState failed");
    }
#else
    D3D12_FILTER ToFilter(uint32_t filter) {
        switch (filter) {
        case GL_NEAREST: return D3D12_FILTER_MIN_MAG_MIP_POINT;
        case GL_LINEAR: return D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        default: throw std::format("Unsupported texture filter: {}", filter);
        }
    }

    D3D12_TEXTURE_ADDRESS_MODE ToAddress(uint32_t mode) {
        switch (mode) {
        case GL_REPEAT: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        case GL_CLAMP_TO_EDGE: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        default: throw std::format("Unsupported texture address mode: {}", mode);
        }
    }

    void CreateSampler(GLTexture& texture, uint32_t minFilter, uint32_t magFilter, uint32_t sWrap, uint32_t tWrap) {
        auto& desc = texture.sampler;
        desc.Filter = ToFilter(minFilter);
        if (magFilter != minFilter) {
            ToFilter(magFilter);
            desc.Filter = minFilter == GL_NEAREST ? D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT
                                                  : D3D12_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR;
        }
        desc.AddressU = ToAddress(sWrap);
        desc.AddressV = ToAddress(tWrap);
        desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        desc.MipLODBias = 0;
        desc.MaxAnisotropy = 1;
        desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        desc.MinLOD = 0;
        desc.MaxLOD = D3D12_FLOAT32_MAX;
    }
#endif

    void CreateTexture(GLTexture& out, int width, int height, DXGI_FORMAT format,
        void const* data, UINT rowPitch, bool renderTarget) {
        if (width <= 0 || height <= 0) throw std::string("Invalid texture dimensions");
#if XX_DX_VERSION == 11
        auto device = DX11GetDevice();
        if (!device) throw std::string("Texture creation requires DX11Init");
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (renderTarget ? D3D11_BIND_RENDER_TARGET : 0);
        D3D11_SUBRESOURCE_DATA initial{};
        if (data) {
            initial.pSysMem = data;
            initial.SysMemPitch = rowPitch;
        }
        auto hr = device->CreateTexture2D(&desc, data ? &initial : nullptr, &out.texture);
        if (FAILED(hr)) throw std::format("CreateTexture2D failed (format {})", static_cast<unsigned>(format));

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = 1;
        hr = device->CreateShaderResourceView(out.texture.Get(), &srvDesc, &out.srv);
        if (FAILED(hr)) throw std::string("CreateShaderResourceView failed");
        if (renderTarget) {
            D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
            rtvDesc.Format = format;
            rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            rtvDesc.Texture2D.MipSlice = 0;
            hr = device->CreateRenderTargetView(out.texture.Get(), &rtvDesc, &out.rtv);
            if (FAILED(hr)) throw std::string("CreateRenderTargetView failed");
        }
#else
        out.texture.Init(width, height, format, renderTarget);
        if (data) out.texture.Upload(data, rowPitch);
#endif
        out.size = { static_cast<float>(width), static_cast<float>(height) };
        CreateSampler(out, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    }

}

void GLTexture::Make(XY size_, bool /*hasAlpha*/) {
    assert(!texture);
    CreateTexture(*this, static_cast<int>(size_.x), static_cast<int>(size_.y),
        DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, true);
    size = size_;
}

void GLTexture::SetParm(uint32_t minFilter, uint32_t magFilter, uint32_t sWrap, uint32_t tWrap) {
    CreateSampler(*this, minFilter, magFilter, sWrap, tWrap);
}

void GLTexture::SetParm(uint32_t minmagFilter, uint32_t stWrap) {
    SetParm(minmagFilter, minmagFilter, stWrap, stWrap);
}

void GLTexture::TryGenerateMipmap() {
#if XX_DX_VERSION == 11
    if (size.x == size.y && std::has_single_bit(static_cast<size_t>(size.x)) && srv) {
        DX11GenerateMips(srv.Get());
    }
#endif
}

GLTexture LoadGLTexture(void* data, int width, int height, uint32_t colorFormat) {
#if XX_DX_VERSION == 11
    constexpr int maxDimension = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
#else
    constexpr int maxDimension = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
#endif
    if (width <= 0 || height <= 0 || width > maxDimension || height > maxDimension) throw std::string("Invalid texture dimensions");
    GLTexture texture;
    if (!data) {
        texture.Make({ static_cast<float>(width), static_cast<float>(height) }, true);
        return texture;
    }
    std::vector<uint8_t> rgba;
    auto src = static_cast<uint8_t const*>(data);
    if (colorFormat == GL_RGB) {
        rgba.resize(size_t(width) * height * 4);
        for (int i = 0; i < width * height; ++i) {
            rgba[i * 4 + 0] = src[i * 3 + 0];
            rgba[i * 4 + 1] = src[i * 3 + 1];
            rgba[i * 4 + 2] = src[i * 3 + 2];
            rgba[i * 4 + 3] = 255;
        }
        src = rgba.data();
    } else if (colorFormat != GL_RGBA) {
        throw std::string("Unsupported pixel source format");
    }
    CreateTexture(texture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, src, width * 4, false);
    return texture;
}

GLTexture LoadGLTexture(void* buf_, size_t len_, bool pngAutoPremultiplyAlpha_) {
    if (!buf_ || len_ < 4) throw std::string("Image data is too short");
    std::string_view buf(static_cast<char const*>(buf_), len_);

    bool isPng = buf.starts_with("\x89\x50\x4e\x47\x0d\x0a\x1a\x0a"sv);
    bool isJpg = buf.starts_with("\xFF\xD8"sv);
    if (isPng || isJpg) {
        int width{}, height{}, components{};
        auto image = stbi_load_from_memory(reinterpret_cast<stbi_uc const*>(buf.data()), static_cast<int>(buf.size()),
            &width, &height, &components, 4);
        if (!image) throw std::format("stb_image decode failed: {}", stbi_failure_reason() ? stbi_failure_reason() : "unknown error");
        auto cleanup = MakeScopeGuard([image] { stbi_image_free(image); });
        if (isPng && pngAutoPremultiplyAlpha_) {
            for (size_t i = 0; i < size_t(width) * height * 4; i += 4) {
                auto alpha = image[i + 3];
                image[i + 0] = static_cast<uint8_t>(image[i + 0] * alpha / 255u);
                image[i + 1] = static_cast<uint8_t>(image[i + 1] * alpha / 255u);
                image[i + 2] = static_cast<uint8_t>(image[i + 2] * alpha / 255u);
            }
        }
        GLTexture texture;
        CreateTexture(texture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, image, width * 4, false);
        return texture;
    }

    throw std::string("Unsupported image format");
}

GLTexture LoadGLTexture(Span data, bool pngAutoPremultiplyAlpha) {
    return LoadGLTexture(data.buf, data.len, pngAutoPremultiplyAlpha);
}

GLFrameBuffer MakeGLFrameBuffer() {
    return {};
}

void BindGLFrameBufferTexture(GLFrameBuffer& framebuffer, GLTexture& texture) {
#if XX_DX_VERSION == 11
    if (!texture.rtv) throw std::string("Framebuffer target texture has no RTV");
    framebuffer.view = texture.rtv;
    auto w = static_cast<int>(texture.size.x);
    auto h = static_cast<int>(texture.size.y);
    DX11BindRenderTarget(framebuffer.view.Get(), w, h);
#else
    framebuffer.view = texture.texture;
    DX12BindRenderTarget(framebuffer.view);
#endif
}

void UnbindGLFrameBuffer() {
    DXBindBackBuffer();
}

void GLFrameBufferSaveTo(Data& target, GLTexture& texture, int x, int y, int width, int height) {
    if (!texture.texture || width <= 0 || height <= 0) return;
#if XX_DX_VERSION == 11
    auto device = DX11GetDevice();
    auto context = DX11GetContext();
    if (!device || !context) return;
    D3D11_TEXTURE2D_DESC desc{};
    texture.texture->GetDesc(&desc);
    if (x < 0 || y < 0 || x + width > static_cast<int>(desc.Width) || y + height > static_cast<int>(desc.Height))
        throw std::string("Framebuffer readback rectangle is outside the texture");
    D3D11_TEXTURE2D_DESC stagingDesc = desc;
    stagingDesc.Width = static_cast<UINT>(width);
    stagingDesc.Height = static_cast<UINT>(height);
    stagingDesc.MipLevels = 1;
    stagingDesc.ArraySize = 1;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.MiscFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    auto hr = device->CreateTexture2D(&stagingDesc, nullptr, &staging);
    if (FAILED(hr)) throw std::string("CreateTexture2D staging failed");
    D3D11_BOX box{};
    box.left = static_cast<UINT>(x); box.top = static_cast<UINT>(y); box.front = 0;
    box.right = static_cast<UINT>(x + width); box.bottom = static_cast<UINT>(y + height); box.back = 1;
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.texture.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) throw std::string("Map framebuffer readback failed");
    target.Resize(static_cast<size_t>(width) * height * 4);
    auto dst = target.buf;
    auto rowBytes = static_cast<size_t>(width) * 4;
    for (int row = 0; row < height; ++row) {
        // Keep the same top-to-bottom row order as texture loading and sampling.
        auto sourceRow = static_cast<uint8_t const*>(mapped.pData) + static_cast<size_t>(row) * mapped.RowPitch;
        std::memcpy(dst + static_cast<size_t>(row) * rowBytes, sourceRow, rowBytes);
    }
    context->Unmap(staging.Get(), 0);
#else
    auto desc = texture.texture.GetDesc();
    if (desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM || x < 0 || y < 0 ||
        uint64_t(x) + width > desc.Width || uint64_t(y) + height > desc.Height)
        throw std::string("Invalid RGBA8 framebuffer readback");
    target.Resize(size_t(width) * height * 4);
    texture.texture.Read(target.buf, width * 4, x, y, width, height);
#endif
}

GLVertTexture LoadGLVertTexture(void* data, int width, int height, int32_t numVerts, int32_t numFrames) {
    GLVertTexture texture;
    CreateTexture(texture, width, height, DXGI_FORMAT_R32G32B32A32_FLOAT, data, width * 16, false);
    texture.numVerts = numVerts;
    texture.numFrames = numFrames;
    return texture;
}

GLTiledTexture LoadGLTiledTexture(std::array<uint8_t, 2>* data, int width, int height, XYi mapSize) {
    GLTiledTexture texture;
    CreateTexture(texture, width, height, DXGI_FORMAT_R8G8_UINT, data, width * 2, false);
    texture.mapSize = mapSize;
    return texture;
}

}
