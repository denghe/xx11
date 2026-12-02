#include <xx.h>

#define STBI_NO_GIF
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_HDR
#define STBI_NO_TGA
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <limits>

namespace xx {
namespace {

    using Microsoft::WRL::ComPtr;

    D3D11_FILTER ToFilter(uint32_t filter) {
        switch (filter) {
        case GL_NEAREST: return D3D11_FILTER_MIN_MAG_MIP_POINT;
        case GL_LINEAR: return D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        default: throw std::string("Unsupported texture filter: ") + std::to_string(filter);
        }
    }

    D3D11_TEXTURE_ADDRESS_MODE ToAddress(uint32_t mode) {
        switch (mode) {
        case GL_REPEAT: return D3D11_TEXTURE_ADDRESS_WRAP;
        case GL_CLAMP_TO_EDGE: return D3D11_TEXTURE_ADDRESS_CLAMP;
        default: throw std::string("Unsupported texture address mode: ") + std::to_string(mode);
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

    void CreateTexture(GLTexture& out, int width, int height, DXGI_FORMAT format,
        void const* data, UINT rowPitch, bool renderTarget, bool generateMips = false,
        UINT mipCount = 1, D3D11_SUBRESOURCE_DATA const* subresources = nullptr) {
        if (width <= 0 || height <= 0) throw std::string("Invalid texture dimensions");
        auto device = DX11GetDevice();
        if (!device) throw std::string("Texture creation requires DX11Init");
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = mipCount;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (renderTarget ? D3D11_BIND_RENDER_TARGET : 0);
        if (generateMips) desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        D3D11_SUBRESOURCE_DATA initial{};
        if (data) {
            initial.pSysMem = data;
            initial.SysMemPitch = rowPitch;
        }
        auto hr = device->CreateTexture2D(&desc, subresources ? subresources : (data ? &initial : nullptr), &out.texture);
        if (FAILED(hr)) throw std::string("CreateTexture2D failed (format ") + std::to_string(format) + ")";

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = mipCount;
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
        out.size = { static_cast<float>(width), static_cast<float>(height) };
        CreateSampler(out, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    }

    uint32_t ReadU32(uint8_t const* data) {
        return uint32_t(data[0]) | (uint32_t(data[1]) << 8) | (uint32_t(data[2]) << 16) | (uint32_t(data[3]) << 24);
    }

    struct PvrMip {
        uint32_t width{}, height{};
        size_t offset{}, size{};
    };

    std::vector<PvrMip> ParsePvrEtc2Rgba(std::string_view bytes) {
        constexpr size_t headerSize = 52;
        if (bytes.size() < headerSize || std::memcmp(bytes.data(), "PVR\x03", 4)) throw std::string("Invalid PVR v3 header");
        auto p = reinterpret_cast<uint8_t const*>(bytes.data());
        uint64_t format = uint64_t(ReadU32(p + 8)) | (uint64_t(ReadU32(p + 12)) << 32);
        uint32_t height = ReadU32(p + 24), width = ReadU32(p + 28);
        uint32_t depth = ReadU32(p + 32), surfaces = ReadU32(p + 36), faces = ReadU32(p + 40);
        uint32_t mipCount = ReadU32(p + 44), metadataSize = ReadU32(p + 48);
        if (format != 23 || !width || !height || depth != 1 || surfaces != 1 || faces != 1 || !mipCount) {
            throw std::string("Only single-surface PVR3 ETC2_RGBA8 textures are supported");
        }
        size_t offset = headerSize + metadataSize;
        if (offset > bytes.size()) throw std::string("PVR metadata exceeds file length");
        std::vector<PvrMip> mips;
        mips.reserve(mipCount);
        for (uint32_t level = 0; level < mipCount; ++level) {
            uint32_t w = std::max(width >> level, 1u), h = std::max(height >> level, 1u);
            size_t blocksX = (w + 3u) / 4u, blocksY = (h + 3u) / 4u;
            if (blocksX > SIZE_MAX / blocksY / 16u) throw std::string("PVR mip dimensions overflow");
            size_t mipSize = blocksX * blocksY * 16u;
            if (offset > bytes.size() || mipSize > bytes.size() - offset) throw std::string("Truncated PVR ETC2 mip data");
            mips.push_back({ w, h, offset, mipSize });
            offset += mipSize;
        }
        return mips;
    }

    // ETC2/EAC software decoding follows the Khronos ETC2/EAC block format.
    // Compressed data are 4x4 blocks, with an 8-byte EAC alpha plane followed by ETC2 RGB.
    uint8_t ClampByte(int value) { return static_cast<uint8_t>(std::clamp(value, 0, 255)); }

    constexpr int etcModifiers[8][4] = {
        { 2, 8, -2, -8 }, { 5, 17, -5, -17 }, { 9, 29, -9, -29 }, { 13, 42, -13, -42 },
        { 18, 60, -18, -60 }, { 24, 80, -24, -80 }, { 33, 106, -33, -106 }, { 47, 183, -47, -183 }
    };
    constexpr int eacModifiers[16][8] = {
        { -3,-6,-9,-15,2,5,8,14 }, { -3,-7,-10,-13,2,6,9,12 }, { -2,-5,-8,-13,1,4,7,12 }, { -2,-4,-6,-13,1,3,5,12 },
        { -3,-6,-8,-12,2,5,7,11 }, { -3,-7,-9,-11,2,6,8,10 }, { -4,-7,-8,-11,3,6,7,10 }, { -3,-5,-8,-11,2,4,7,10 },
        { -2,-6,-8,-10,1,5,7,9 }, { -2,-5,-8,-10,1,4,7,9 }, { -2,-4,-8,-10,1,3,7,9 }, { -2,-5,-7,-10,1,4,6,9 },
        { -3,-4,-7,-10,2,3,6,9 }, { -1,-2,-3,-10,0,1,2,9 }, { -4,-6,-8,-9,3,5,7,8 }, { -3,-5,-7,-9,2,4,6,8 }
    };

    int SignExtend3(int v) { return (v & 4) ? v - 8 : v; }
    int Expand4(int v) { return (v << 4) | v; }
    int Expand5(int v) { return (v << 3) | (v >> 2); }
    int Expand6(int v) { return (v << 2) | (v >> 4); }

    uint64_t ReadBE64(uint8_t const* p) {
        uint64_t v{};
        for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
        return v;
    }

    void PutPixel(uint8_t* out, int imageWidth, int imageHeight, int x, int y, int r, int g, int b, int a) {
        if (x < imageWidth && y < imageHeight) {
            auto p = out + (size_t(y) * imageWidth + x) * 4;
            p[0] = ClampByte(r); p[1] = ClampByte(g); p[2] = ClampByte(b); p[3] = ClampByte(a);
        }
    }

    void DecodeEtcIndividualDifferential(uint64_t block, uint8_t* rgba, int width, int height, int blockX, int blockY) {
        bool diff = (block >> 33) & 1;
        bool flip = (block >> 32) & 1;
        int table[2] = { int((block >> 37) & 7), int((block >> 34) & 7) };
        int base[2][3]{};
        if (!diff) {
            base[0][0] = Expand4((block >> 60) & 15); base[1][0] = Expand4((block >> 56) & 15);
            base[0][1] = Expand4((block >> 52) & 15); base[1][1] = Expand4((block >> 48) & 15);
            base[0][2] = Expand4((block >> 44) & 15); base[1][2] = Expand4((block >> 40) & 15);
        } else {
            int r = (block >> 59) & 31, g = (block >> 51) & 31, b = (block >> 43) & 31;
            int r2 = r + SignExtend3((block >> 56) & 7), g2 = g + SignExtend3((block >> 48) & 7), b2 = b + SignExtend3((block >> 40) & 7);
            base[0][0] = Expand5(r); base[1][0] = Expand5(r2);
            base[0][1] = Expand5(g); base[1][1] = Expand5(g2);
            base[0][2] = Expand5(b); base[1][2] = Expand5(b2);
        }
        uint32_t low = static_cast<uint32_t>(block);
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
            int sub = flip ? (y >= 2) : (x >= 2);
            int bit = x * 4 + y;
            int selector = ((low >> bit) & 1) | (((low >> (bit + 16)) & 1) << 1);
            int mod = etcModifiers[table[sub]][selector];
            PutPixel(rgba, width, height, blockX + x, blockY + y,
                base[sub][0] + mod, base[sub][1] + mod, base[sub][2] + mod, 255);
        }
    }

    // ETC2 T/H/planar and differential modes use the Khronos block byte layout.
    void DecodeEtc2ColorBlock(uint8_t const* data, uint8_t* rgba, int width, int height, int blockX, int blockY) {
        constexpr uint8_t writeOrder[16] = { 0,4,8,12,1,5,9,13,2,6,10,14,3,7,11,15 };
        constexpr uint8_t subblock[2][16] = {
            {0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1},
            {0,0,1,1,0,0,1,1,0,0,1,1,0,0,1,1}
        };
        constexpr int distance[8] = { 3,6,11,16,23,32,41,64 };
        auto emit = [&](int i, int r, int g, int b) {
            auto pixel = writeOrder[i];
            PutPixel(rgba, width, height, blockX + pixel % 4, blockY + pixel / 4, r, g, b, 255);
        };
        auto apply = [](int const* c, int m, int channel) { return c[channel] + m; };
        int j = (data[6] << 8) | data[7];
        int k = (data[4] << 8) | data[5];
        int c[3][3]{};
        if (data[3] & 2) {
            int r = data[0] & 0xf8, dr = (data[0] << 3 & 0x18) - (data[0] << 3 & 0x20);
            int g = data[1] & 0xf8, dg = (data[1] << 3 & 0x18) - (data[1] << 3 & 0x20);
            int b = data[2] & 0xf8, db = (data[2] << 3 & 0x18) - (data[2] << 3 & 0x20);
            if (r + dr < 0 || r + dr > 255) {
                c[0][0]=(data[0]<<3&0xc0)|(data[0]<<4&0x30)|(data[0]>>1&0xc)|(data[0]&3);
                c[0][1]=(data[1]&0xf0)|(data[1]>>4); c[0][2]=(data[1]&0x0f)|(data[1]<<4);
                c[1][0]=(data[2]&0xf0)|(data[2]>>4); c[1][1]=(data[2]&0x0f)|(data[2]<<4); c[1][2]=(data[3]&0xf0)|(data[3]>>4);
                int d=distance[(data[3]>>1&6)|(data[3]&1)]; k<<=1;
                for(int i=0;i<16;++i, j>>=1,k>>=1){int set=(k&2)|(j&1);int m=set==0?0:set==1?d:set==2?0:-d;emit(i,apply(c[set?1:0],m,0),apply(c[set?1:0],m,1),apply(c[set?1:0],m,2));}
            } else if (g + dg < 0 || g + dg > 255) {
                c[0][0]=(data[0]<<1&0xf0)|(data[0]>>3&0xf); c[0][1]=(data[0]<<5&0xe0)|(data[1]&0x10); c[0][1]|=c[0][1]>>4; c[0][2]=(data[1]&8)|(data[1]<<1&6)|(data[2]>>7); c[0][2]|=c[0][2]<<4;
                c[1][0]=(data[2]<<1&0xf0)|(data[2]>>3&0xf); c[1][1]=(data[2]<<5&0xe0)|(data[3]>>3&0x10); c[1][1]|=c[1][1]>>4; c[1][2]=(data[3]<<1&0xf0)|(data[3]>>3&0xf);
                int di=(data[3]&4)|(data[3]<<1&2);if(c[0][0]>c[1][0]||(c[0][0]==c[1][0]&&(c[0][1]>c[1][1]||(c[0][1]==c[1][1]&&c[0][2]>=c[1][2]))))++di;int d=distance[di];k<<=1;
                for(int i=0;i<16;++i,j>>=1,k>>=1){int set=(k&2)|(j&1);int base=set<2?0:1;int m=(set&1)?-d:d;emit(i,c[base][0]+m,c[base][1]+m,c[base][2]+m);}
            } else if (b + db < 0 || b + db > 255) {
                c[0][0]=(data[0]<<1&0xfc)|(data[0]>>5&3);c[0][1]=(data[0]<<7&0x80)|(data[1]&0x7e)|(data[0]&1);c[0][2]=(data[1]<<7&0x80)|(data[2]<<2&0x60)|(data[2]<<3&0x18)|(data[3]>>5&4);c[0][2]|=c[0][2]>>6;
                c[1][0]=(data[3]<<1&0xf8)|(data[3]<<2&4)|(data[3]>>5&3);c[1][1]=(data[4]&0xfe)|(data[4]>>7);c[1][2]=(data[4]<<7&0x80)|(data[5]>>1&0x7c);c[1][2]|=c[1][2]>>6;
                c[2][0]=(data[5]<<5&0xe0)|(data[6]>>3&0x1c)|(data[5]>>1&3);c[2][1]=(data[6]<<3&0xf8)|(data[7]>>5&6)|(data[6]>>4&1);c[2][2]=(data[7]<<2)|(data[7]>>4&3);
                for(int y=0,i=0;y<4;++y)for(int x=0;x<4;++x,++i){emit(i,(x*(c[1][0]-c[0][0])+y*(c[2][0]-c[0][0])+4*c[0][0]+2)>>2,(x*(c[1][1]-c[0][1])+y*(c[2][1]-c[0][1])+4*c[0][1]+2)>>2,(x*(c[1][2]-c[0][2])+y*(c[2][2]-c[0][2])+4*c[0][2]+2)>>2);}
            } else {
                int code[2]={data[3]>>5,data[3]>>2&7}; c[0][0]=r|r>>5;c[0][1]=g|g>>5;c[0][2]=b|b>>5;c[1][0]=r+dr;c[1][1]=g+dg;c[1][2]=b+db;c[1][0]|=c[1][0]>>5;c[1][1]|=c[1][1]>>5;c[1][2]|=c[1][2]>>5;
                for(int i=0;i<16;++i,j>>=1,k>>=1){int s=subblock[data[3]&1][i];int m=etcModifiers[code[s]][j&1];if(k&1)m=-m;emit(i,c[s][0]+m,c[s][1]+m,c[s][2]+m);}
            }
        } else {
            int code[2]={data[3]>>5,data[3]>>2&7};c[0][0]=(data[0]&0xf0)|(data[0]>>4);c[1][0]=(data[0]&0x0f)|(data[0]<<4);c[0][1]=(data[1]&0xf0)|(data[1]>>4);c[1][1]=(data[1]&0x0f)|(data[1]<<4);c[0][2]=(data[2]&0xf0)|(data[2]>>4);c[1][2]=(data[2]&0x0f)|(data[2]<<4);
            for(int i=0;i<16;++i,j>>=1,k>>=1){int s=subblock[data[3]&1][i];int m=etcModifiers[code[s]][j&1];if(k&1)m=-m;emit(i,c[s][0]+m,c[s][1]+m,c[s][2]+m);}
        }
        (void)apply;
    }

    void DecodeEacAlpha(uint8_t const* src, uint8_t* rgba, int width, int height, int blockX, int blockY) {
        constexpr uint8_t writeOrderRev[16] = { 15,11,7,3,14,10,6,2,13,9,5,1,12,8,4,0 };
        int base = src[0], multiplier = src[1] >> 4, table = src[1] & 15;
        if (!multiplier) {
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
                if (x + blockX < width && y + blockY < height)
                    rgba[(size_t(blockY + y) * width + blockX + x) * 4 + 3] = static_cast<uint8_t>(base);
            }
            return;
        }
        uint64_t selectors = ReadBE64(src);
        for (int i = 0; i < 16; ++i, selectors >>= 3) {
            int pixel = writeOrderRev[i];
            int x = pixel % 4, y = pixel / 4;
            if (x + blockX < width && y + blockY < height) {
                int selector = static_cast<int>(selectors & 7);
                int alpha = base + eacModifiers[table][selector] * multiplier;
                rgba[(size_t(blockY + y) * width + blockX + x) * 4 + 3] = ClampByte(alpha);
            }
        }
    }

    std::vector<uint8_t> DecodePvrEtc2Rgba8(std::string_view bytes, std::vector<PvrMip> const& mips) {
        auto const* src = reinterpret_cast<uint8_t const*>(bytes.data());
        auto const& top = mips.front();
        std::vector<uint8_t> rgba(size_t(top.width) * top.height * 4);
        auto const& mip = top;
        size_t offset = mip.offset;
        for (uint32_t by = 0; by < mip.height; by += 4) for (uint32_t bx = 0; bx < mip.width; bx += 4) {
            auto block = src + offset;
            DecodeEtc2ColorBlock(block + 8, rgba.data(), mip.width, mip.height, bx, by);
            DecodeEacAlpha(block, rgba.data(), mip.width, mip.height, bx, by);
            offset += 16;
        }
        return rgba;
    }

    void UploadPvrMips(GLTexture& texture, std::string_view bytes, std::vector<PvrMip> const& mips) {
        auto device = DX11GetDevice();
        if (!device) throw std::string("Texture creation requires DX11Init");
        auto const* src = reinterpret_cast<uint8_t const*>(bytes.data());
        std::vector<std::vector<uint8_t>> decoded;
        std::vector<D3D11_SUBRESOURCE_DATA> initial(mips.size());
        decoded.reserve(mips.size());
        for (auto const& mip : mips) {
            std::vector<uint8_t> rgba(size_t(mip.width) * mip.height * 4);
            size_t offset = mip.offset;
            for (uint32_t by = 0; by < mip.height; by += 4) for (uint32_t bx = 0; bx < mip.width; bx += 4) {
                auto block = src + offset;
                DecodeEtc2ColorBlock(block + 8, rgba.data(), mip.width, mip.height, bx, by);
                DecodeEacAlpha(block, rgba.data(), mip.width, mip.height, bx, by);
                offset += 16;
            }
            decoded.emplace_back(std::move(rgba));
        }
        for (size_t i = 0; i < mips.size(); ++i) {
            initial[i].pSysMem = decoded[i].data();
            initial[i].SysMemPitch = mips[i].width * 4;
        }
        CreateTexture(texture, mips[0].width, mips[0].height, DXGI_FORMAT_R8G8B8A8_UNORM,
            nullptr, 0, false, false, static_cast<UINT>(mips.size()), initial.data());
        texture.size = { static_cast<float>(mips[0].width), static_cast<float>(mips[0].height) };
    }

}

void GLTexture::Make(XY size_, bool hasAlpha_) {
    assert(!texture);
    CreateTexture(*this, static_cast<int>(size_.x), static_cast<int>(size_.y),
        hasAlpha_ ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM,
        nullptr, 0, true);
    size = size_;
}

void GLTexture::SetParm(uint32_t minFilter, uint32_t magFilter, uint32_t sWrap, uint32_t tWrap) {
    CreateSampler(*this, minFilter, magFilter, sWrap, tWrap);
}

void GLTexture::SetParm(uint32_t minmagFilter, uint32_t stWrap) {
    SetParm(minmagFilter, minmagFilter, stWrap, stWrap);
}

void GLTexture::TryGenerateMipmap() {
    if (size.x == size.y && std::has_single_bit(static_cast<size_t>(size.x)) && srv) {
        DX11GenerateMips(srv.Get());
    }
}

GLTexture LoadGLTexture(void* data, int width, int height, uint32_t colorFormat) {
    GLTexture texture;
    auto format = colorFormat == GL_RGB ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    if (!data) {
        texture.Make({ static_cast<float>(width), static_cast<float>(height) }, true);
        return texture;
    }
    std::vector<uint8_t> rgba(size_t(width) * height * 4);
    auto src = static_cast<uint8_t const*>(data);
    if (colorFormat == GL_RGB) {
        for (int i = 0; i < width * height; ++i) {
            rgba[i * 4 + 0] = src[i * 3 + 0];
            rgba[i * 4 + 1] = src[i * 3 + 1];
            rgba[i * 4 + 2] = src[i * 3 + 2];
            rgba[i * 4 + 3] = 255;
        }
    } else if (colorFormat == GL_RGBA) {
        std::memcpy(rgba.data(), src, rgba.size());
    } else {
        throw std::string("Unsupported pixel source format");
    }
    CreateTexture(texture, width, height, format, rgba.data(), width * 4, false);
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
        if (!image) throw std::string("stb_image decode failed: ") + (stbi_failure_reason() ? stbi_failure_reason() : "unknown error");
        std::vector<uint8_t> rgba(size_t(width) * height * 4);
        std::memcpy(rgba.data(), image, rgba.size());
        stbi_image_free(image);
        if (isPng && pngAutoPremultiplyAlpha_) {
            for (size_t i = 0; i < rgba.size(); i += 4) {
                auto alpha = rgba[i + 3];
                rgba[i + 0] = static_cast<uint8_t>(rgba[i + 0] * alpha / 255u);
                rgba[i + 1] = static_cast<uint8_t>(rgba[i + 1] * alpha / 255u);
                rgba[i + 2] = static_cast<uint8_t>(rgba[i + 2] * alpha / 255u);
            }
        }
        GLTexture texture;
        CreateTexture(texture, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, rgba.data(), width * 4, false);
        return texture;
    }

    if (buf.starts_with("PVR\x03"sv)) {
        auto mips = ParsePvrEtc2Rgba(buf);
        GLTexture texture;
        UploadPvrMips(texture, buf, mips);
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
    if (!texture.rtv) throw std::string("Framebuffer target texture has no RTV");
    framebuffer.view = texture.rtv;
    auto w = static_cast<int>(texture.size.x);
    auto h = static_cast<int>(texture.size.y);
    DX11BindRenderTarget(framebuffer.view.Get(), w, h);
}

void UnbindGLFrameBuffer() {
    DX11BindBackBuffer();
}

void GLFrameBufferSaveTo(Data& target, GLTexture& texture, int x, int y, int width, int height) {
    if (!texture.texture || width <= 0 || height <= 0) return;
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
        // D3D rows are top-to-bottom; the legacy GL readback exposed bottom-to-top.
        auto sourceRow = static_cast<uint8_t const*>(mapped.pData) + static_cast<size_t>(height - 1 - row) * mapped.RowPitch;
        std::memcpy(dst + static_cast<size_t>(row) * rowBytes, sourceRow, rowBytes);
    }
    context->Unmap(staging.Get(), 0);
}

GLVertTexture LoadGLVertTexture(void* data, int width, int height, int32_t numVerts, int32_t numFrames) {
    GLVertTexture texture;
    auto device = DX11GetDevice();
    if (!device) throw std::string("Texture creation requires DX11Init");
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initial{};
    initial.pSysMem = data;
    initial.SysMemPitch = width * sizeof(float) * 4;
    auto hr = device->CreateTexture2D(&desc, &initial, &texture.texture);
    if (FAILED(hr)) throw std::string("CreateTexture2D RGBA32F failed");
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    hr = device->CreateShaderResourceView(texture.texture.Get(), &srvDesc, &texture.srv);
    if (FAILED(hr)) throw std::string("CreateShaderResourceView RGBA32F failed");
    texture.size = { static_cast<float>(width), static_cast<float>(height) };
    texture.numVerts = numVerts;
    texture.numFrames = numFrames;
    CreateSampler(texture, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    return texture;
}

GLTiledTexture LoadGLTiledTexture(std::array<uint8_t, 2>* data, int width, int height, XYi mapSize) {
    GLTiledTexture texture;
    auto device = DX11GetDevice();
    if (!device) throw std::string("Texture creation requires DX11Init");
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8_UINT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initial{};
    initial.pSysMem = data;
    initial.SysMemPitch = width * sizeof(std::array<uint8_t, 2>);
    auto hr = device->CreateTexture2D(&desc, &initial, &texture.texture);
    if (FAILED(hr)) throw std::string("CreateTexture2D RG8_UINT failed");
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    hr = device->CreateShaderResourceView(texture.texture.Get(), &srvDesc, &texture.srv);
    if (FAILED(hr)) throw std::string("CreateShaderResourceView RG8_UINT failed");
    texture.size = { static_cast<float>(width), static_cast<float>(height) };
    texture.mapSize = mapSize;
    CreateSampler(texture, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    return texture;
}

}
