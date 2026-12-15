#include "capture.h"

#include <d3d11.h>
#include <dwmapi.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <DirectXPackedVector.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <optional>

namespace snake {
using winrt::check_hresult;
using winrt::com_ptr;

namespace {

// ST 2084 maps absolute light to a full-range code. One scRGB unit is 80 nits.
UINT16 pq(double linear) {
    const double y = std::pow(std::clamp(linear / 125.0, 0.0, 1.0), 2610.0 / 16384);
    const double code = std::pow((3424 + 2413 * 32 * y) / (4096 + 2392 * 32 * y), 2523.0 / 32);
    return static_cast<UINT16>(code * 65535 + 0.5);
}

void hdrRow(const UINT16* src, UINT16* dst, UINT width) {
    using DirectX::PackedVector::XMConvertHalfToFloat;
    for (UINT x = 0; x < width; ++x, src += 4, dst += 3) {
        // Convert linear BT.709 primaries to BT.2020 before applying PQ.
        const double r = XMConvertHalfToFloat(src[0]);
        const double g = XMConvertHalfToFloat(src[1]);
        const double b = XMConvertHalfToFloat(src[2]);
        dst[0] = pq(0.627404 * r + 0.329283 * g + 0.043313 * b);
        dst[1] = pq(0.069097 * r + 0.919540 * g + 0.011363 * b);
        dst[2] = pq(0.016391 * r + 0.088013 * g + 0.895596 * b);
    }
}

// Capture only this HWND. Let Windows composite the actual pointer into the
// floating-point image so the game never assigns a brightness to the cursor.
Screenshot grab(HWND window, bool hdr) {
    using namespace winrt::Windows::Graphics::Capture;
    using namespace winrt::Windows::Graphics::DirectX;
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
    com_ptr<IInspectable> interop;
    check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), interop.put()));
    auto factory = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    GraphicsCaptureItem item{nullptr};
    check_hresult(factory->CreateForWindow(window, winrt::guid_of<GraphicsCaptureItem>(), winrt::put_abi(item)));
    const auto size = item.Size();
    if (size.Width <= 0 || size.Height <= 0) return {};
    auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(interop.as<Direct3D11::IDirect3DDevice>(),
        hdr ? DirectXPixelFormat::R16G16B16A16Float : DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
    auto session = pool.CreateCaptureSession(item);
    session.IsCursorCaptureEnabled(true);
    session.StartCapture();
    Direct3D11CaptureFrame frame{nullptr};
    const auto start = GetTickCount64();
    while (!frame && GetTickCount64() - start < 2000) {
        Sleep(5);
        frame = pool.TryGetNextFrame();
    }
    session.Close();
    if (!frame || frame.ContentSize() != size) return {};

    // Window capture includes the title bar. DWM excludes the invisible resize border.
    RECT bounds{}, client{};
    POINT origin{};
    check_hresult(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds)));
    if (!GetClientRect(window, &client) || !ClientToScreen(window, &origin)) return {};
    const LONG left = origin.x - bounds.left, top = origin.y - bounds.top;
    if (left < 0 || top < 0 || client.right <= 0 || client.bottom <= 0 ||
        left + client.right > size.Width || top + client.bottom > size.Height) return {};

    auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    com_ptr<ID3D11Texture2D> texture, staging;
    check_hresult(access->GetInterface(IID_PPV_ARGS(texture.put())));
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.Width = client.right;
    desc.Height = client.bottom;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
    D3D11_BOX box{UINT(left), UINT(top), 0, UINT(left + client.right), UINT(top + client.bottom), 1};
    context->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, texture.get(), 0, &box);
    frame.Close();
    pool.Close();

    D3D11_MAPPED_SUBRESOURCE map{};
    check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &map));
    struct Unmap {
        ID3D11DeviceContext* context;
        ID3D11Texture2D* staging;
        ~Unmap() { context->Unmap(staging, 0); }
    } unmap{context.get(), staging.get()};
    return encodeScreenshot(map.pData, desc.Width, desc.Height, map.RowPitch, hdr, true);
}

struct ClipboardBlock {
    UINT format;
    HGLOBAL memory;

    ClipboardBlock(UINT id, const void* data, size_t size)
        : format(id), memory(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size)) {
        if (void* bytes = GlobalLock(memory)) {
            std::memcpy(bytes, data, size);
            GlobalUnlock(memory);
        } else {
            format = 0;
        }
    }
    ~ClipboardBlock() { if (memory) GlobalFree(memory); }
    bool publish() {
        if (!SetClipboardData(format, memory)) return false;
        memory = nullptr;
        return true;
    }
};

BYTE srgb(float linear) {
    linear = std::clamp(linear, 0.0f, 1.0f);
    const float code = linear <= 0.0031308f ? 12.92f * linear : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
    return static_cast<BYTE>(code * 255 + 0.5f);
}

// CF_DIB uses a packed header and bottom-up BGR rows aligned to four bytes.
std::vector<BYTE> encodeDib(const void* pixels, UINT width, UINT height, UINT pitch, bool hdr) {
    using DirectX::PackedVector::XMConvertHalfToFloat;
    const UINT stride = (width * 3 + 3) & ~3u;
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = width;
    header.biHeight = height;
    header.biPlanes = 1;
    header.biBitCount = 24;
    header.biCompression = BI_RGB;
    header.biSizeImage = stride * height;
    std::vector<BYTE> dib(sizeof(header) + header.biSizeImage);
    std::memcpy(dib.data(), &header, sizeof(header));
    for (UINT y = 0; y < height; ++y) {
        const auto* src = static_cast<const BYTE*>(pixels) + y * pitch;
        auto* dst = dib.data() + sizeof(header) + (height - 1 - y) * stride;
        for (UINT x = 0; x < width; ++x, dst += 3) {
            if (!hdr) {
                std::memcpy(dst, src + x * 4, 3);
                continue;
            }
            // Apply one extended Reinhard scale to all channels to preserve hue.
            constexpr float white = 203.0f / 80, peak = 1000.0f / 203;
            const auto* rgb = reinterpret_cast<const UINT16*>(src) + x * 4;
            const float r = XMConvertHalfToFloat(rgb[0]) / white;
            const float g = XMConvertHalfToFloat(rgb[1]) / white;
            const float b = XMConvertHalfToFloat(rgb[2]) / white;
            const float v = std::max({r, g, b, 0.0f});
            const float scale = (1 + v / (peak * peak)) / (1 + v);
            dst[0] = srgb(b * scale);
            dst[1] = srgb(g * scale);
            dst[2] = srgb(r * scale);
        }
    }
    return dib;
}

std::vector<BYTE> encodePng(const void* pixels, UINT width, UINT height, UINT pitch, bool hdr) {
    com_ptr<IWICImagingFactory> factory;
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(factory.put())));
    com_ptr<IStream> stream;
    check_hresult(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
    com_ptr<IWICBitmapEncoder> encoder;
    check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    com_ptr<IWICBitmapFrameEncode> frame;
    check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    check_hresult(frame->Initialize(nullptr));
    check_hresult(frame->SetSize(width, height));
    const auto wanted = hdr ? GUID_WICPixelFormat48bppRGB : GUID_WICPixelFormat24bppBGR;
    auto format = wanted;
    check_hresult(frame->SetPixelFormat(&format));
    if (format != wanted) return {};
    std::vector<UINT16> row(width * 3);
    // HDR comes from the top-down capture. Both SDR formats share the
    // bottom-up bitmap so paste targets see exactly the same colors.
    for (UINT y = 0; y < height; ++y) {
        const auto* src = static_cast<const BYTE*>(pixels) + (hdr ? y : height - 1 - y) * pitch;
        if (hdr) {
            hdrRow(reinterpret_cast<const UINT16*>(src), row.data(), width);
            check_hresult(frame->WritePixels(1, width * 6, width * 6, reinterpret_cast<BYTE*>(row.data())));
        } else {
            check_hresult(frame->WritePixels(1, pitch, pitch, const_cast<BYTE*>(src)));
        }
    }
    check_hresult(frame->Commit());
    check_hresult(encoder->Commit());
    STATSTG stat{};
    check_hresult(stream->Stat(&stat, STATFLAG_NONAME));
    check_hresult(stream->Seek({}, STREAM_SEEK_SET, nullptr));
    std::vector<BYTE> png(stat.cbSize.LowPart);
    ULONG read = 0;
    check_hresult(stream->Read(png.data(), static_cast<ULONG>(png.size()), &read));
    if (read != png.size() || read < 33) return {};
    if (hdr) {
        // WIC adds sRGB and gAMA by default. Replace the metadata between
        // IHDR and IDAT so the PQ samples never carry conflicting SDR tags.
        size_t offset = 33;
        while (offset + 12 <= png.size() && std::memcmp(png.data() + offset + 4, "IDAT", 4)) {
            UINT32 length;
            std::memcpy(&length, png.data() + offset, sizeof(length));
            offset += 12ull + std::byteswap(length);
        }
        if (offset + 12 > png.size()) return {};
        png.erase(png.begin() + 33, png.begin() + offset);
        // PNG cICP with BT.2020, PQ, RGB, full range, then CRC-32.
        constexpr BYTE cicp[] = {0,0,0,4, 'c','I','C','P', 9,16,0,1, 0x4d,0x23,0x23,0xfe};
        png.insert(png.begin() + 33, std::begin(cicp), std::end(cicp));
    }
    return png;
}

void writeJxr(IStream* stream, const void* pixels, UINT width, UINT height, UINT pitch) {
    com_ptr<IWICImagingFactory> factory;
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(factory.put())));
    com_ptr<IWICBitmapEncoder> encoder;
    check_hresult(factory->CreateEncoder(GUID_ContainerFormatWmp, nullptr, encoder.put()));
    check_hresult(encoder->Initialize(stream, WICBitmapEncoderNoCache));
    com_ptr<IWICBitmapFrameEncode> frame;
    com_ptr<IPropertyBag2> options;
    check_hresult(encoder->CreateNewFrame(frame.put(), options.put()));
    PROPBAG2 property{};
    wchar_t name[] = L"Lossless";
    property.pstrName = name;
    VARIANT value{};
    value.vt = VT_BOOL;
    value.boolVal = VARIANT_TRUE;
    check_hresult(options->Write(1, &property, &value));
    check_hresult(frame->Initialize(options.get()));
    check_hresult(frame->SetSize(width, height));
    auto format = GUID_WICPixelFormat64bppRGBAHalf;
    check_hresult(frame->SetPixelFormat(&format));
    if (format != GUID_WICPixelFormat64bppRGBAHalf) throw std::runtime_error("JXR requires FP16");
    check_hresult(frame->WritePixels(height, pitch, pitch * height,
                                     const_cast<BYTE*>(static_cast<const BYTE*>(pixels))));
    check_hresult(frame->Commit());
    check_hresult(encoder->Commit());
}

std::filesystem::path saveCapture(const wchar_t* extension, auto writeImage) {
    std::wstring module(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    if (!length || length >= module.size()) throw std::runtime_error("Cannot locate executable");
    module.resize(length);
    const std::filesystem::path executable(module);
    const auto directory = executable.parent_path();
    SYSTEMTIME now{};
    GetLocalTime(&now);
    const auto baseName = std::format(L"{}_{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}",
                                      executable.stem().native(), now.wYear, now.wMonth, now.wDay,
                                      now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    // Create exclusively so simultaneous captures and clock changes cannot overwrite files.
    com_ptr<IStream> stream;
    std::filesystem::path path;
    for (UINT i = 0; ; ++i) {
        path = directory / ((i ? std::format(L"{}-{}", baseName, i) : baseName) + extension);
        const HRESULT hr = SHCreateStreamOnFileEx(path.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE |
            STGM_FAILIFTHERE, FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, stream.put());
        if (hr == STG_E_FILEALREADYEXISTS || hr == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) ||
            hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) continue;
        check_hresult(hr);
        break;
    }
    try {
        writeImage(stream.get());
        check_hresult(stream->Commit(STGC_DEFAULT));
    } catch (...) {
        stream = nullptr;
        DeleteFileW(path.c_str());
        throw;
    }
    return path;
}

} // namespace

Screenshot encodeScreenshot(const void* pixels, UINT width, UINT height, UINT pitch, bool hdr, bool saveFile) {
    Screenshot shot;
    // Both outputs use the same captured frame. A failure in one must leave the other usable.
    try {
        shot.dib = encodeDib(pixels, width, height, pitch, hdr);
        shot.sdrPng = encodePng(shot.dib.data() + sizeof(BITMAPINFOHEADER), width, height,
                                (width * 3 + 3) & ~3u, false);
        if (hdr) shot.hdrPng = encodePng(pixels, width, height, pitch, true);
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "Clipboard encoding failed: 0x%08X %ls\n", unsigned(error.code()), error.message().c_str());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Clipboard encoding failed: %s\n", error.what());
    }
    if (saveFile && (hdr || !shot.sdrPng.empty())) {
        try {
            shot.savedFile = saveCapture(hdr ? L".jxr" : L".png", [&](IStream* stream) {
                if (hdr) {
                    writeJxr(stream, pixels, width, height, pitch);
                } else {
                    // Save the exact sRGB PNG offered to clipboard consumers.
                    ULONG written = 0;
                    check_hresult(stream->Write(shot.sdrPng.data(), static_cast<ULONG>(shot.sdrPng.size()), &written));
                    if (written != shot.sdrPng.size()) throw std::runtime_error("Incomplete PNG write");
                }
            });
        } catch (const winrt::hresult_error& error) {
            std::fprintf(stderr, "Screenshot save failed: 0x%08X %ls\n", unsigned(error.code()), error.message().c_str());
        } catch (const std::exception& error) {
            std::fprintf(stderr, "Screenshot save failed: %s\n", error.what());
        }
    }
    return shot;
}

Screenshot captureWindow(HWND window, bool hdr) {
    try {
        winrt::init_apartment();
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        return grab(window, hdr);
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "Capture failed: 0x%08X %ls\n", unsigned(error.code()), error.message().c_str());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Capture failed: %s\n", error.what());
    }
    return {};
}

bool copyScreenshot(HWND window, const Screenshot& shot) {
    if (shot.sdrPng.empty() || shot.dib.empty()) return false;
    ClipboardBlock bitmap(CF_DIB, shot.dib.data(), shot.dib.size());
    ClipboardBlock png(RegisterClipboardFormatW(L"PNG"), shot.sdrPng.data(), shot.sdrPng.size());
    // Rider prefers PNG over CF_DIB and strips cICP when creating attachments.
    // Keep PQ data away from consumers expecting an ordinary sRGB image.
    std::optional<ClipboardBlock> hdr;
    if (!shot.hdrPng.empty())
        hdr.emplace(RegisterClipboardFormatW(L"Pure GPU Snake HDR PNG"), shot.hdrPng.data(), shot.hdrPng.size());
    if (!bitmap.format || !png.format || (hdr && !hdr->format)) return false;
    for (int retry = 0; !OpenClipboard(window); ++retry) {
        if (retry >= 10) return false;
        Sleep(5);
    }
    const bool copied = EmptyClipboard() && bitmap.publish() && png.publish() && (!hdr || hdr->publish());
    CloseClipboard();
    return copied;
}

} // namespace snake
