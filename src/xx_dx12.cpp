#include "xx_dx12.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <format>
#include <vector>
#include <d3d12shader.h>
#include <d3d12sdklayers.h>

namespace xx {
    struct DX12Resource {
        Microsoft::WRL::ComPtr<ID3D12Resource> object;
        D3D12_RESOURCE_DESC desc{};
        D3D12_RESOURCE_STATES state{};
        UINT64 submission{};
        UINT64 descriptorPage{};
        DXGI_FORMAT viewFormat{};
        D3D12_GPU_DESCRIPTOR_HANDLE srv{};
    };

namespace {
    using Microsoft::WRL::ComPtr;
    constexpr UINT frameCount = 3;
    constexpr UINT textureCount = 16;
    constexpr UINT constantCount = 14;

    void CheckDX(HRESULT hr, char const* operation) {
        if (FAILED(hr)) XX_THROW(std::format("{} failed (HRESULT 0x{:08x})", operation, UINT(hr)));
    }

    struct UploadPage {
        ComPtr<ID3D12Resource> buffer;
        uint8_t* mapped{};
        UINT64 capacity{}, used{}, submission{};
    };
    struct Slice {
        std::shared_ptr<UploadPage> page;
        UINT64 offset{};
        UINT size{};
        uint8_t* Data() const { return page->mapped + offset; }
        D3D12_GPU_VIRTUAL_ADDRESS Address() const { return page->buffer->GetGPUVirtualAddress() + offset; }
    };

    struct DescriptorPage {
        static constexpr UINT capacity = 8192;
        ComPtr<ID3D12DescriptorHeap> views, samplers;
        UINT used{};
        UINT64 id{};
        std::vector<D3D12_SAMPLER_DESC> samplerCache;
    };

    struct FrameSlot {
        ComPtr<ID3D12CommandAllocator> allocator;
        UINT64 fence{};
        std::vector<ComPtr<IUnknown>> keep;
        std::vector<std::shared_ptr<UploadPage>> pages, borrowed;
        std::vector<DescriptorPage> descriptors;
        size_t activeHeap{};
    };

    struct TextureBinding {
        DX12Texture texture;
        D3D12_SAMPLER_DESC sampler{};
        DXGI_FORMAT format{};
    };

    struct GraphicsState {
        D3D12_RENDER_TARGET_BLEND_DESC blend{};
        D3D12_CULL_MODE cull{ D3D12_CULL_MODE_NONE };
        bool frontCCW{}, multisample{}, depth{}, depthWrite{};
        D3D12_COMPARISON_FUNC comparison{ D3D12_COMPARISON_FUNC_LESS };
        DXGI_FORMAT format{}, depthFormat{};
        UINT samples{};
        D3D12_PRIMITIVE_TOPOLOGY_TYPE type{};

        bool operator==(GraphicsState const& other) const {
            return !memcmp(&blend, &other.blend, sizeof(blend)) && cull == other.cull
                && frontCCW == other.frontCCW && multisample == other.multisample && depth == other.depth
                && depthWrite == other.depthWrite && comparison == other.comparison && format == other.format
                && depthFormat == other.depthFormat && samples == other.samples && type == other.type;
        }
    };

    struct DX12State {
        ComPtr<ID3D12Device> device;
        ComPtr<ID3D12InfoQueue> diagnostics;
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter1> adapter;
        D3D_FEATURE_LEVEL level{};
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12Fence> fence;
        HANDLE event{};
        UINT64 serial{ 1 }, heapId{};
        FrameSlot slots[frameCount];
        FrameSlot* slot{};
        UINT viewStep{}, samplerStep{};
        ComPtr<ID3D12DescriptorHeap> rtv, dsv;
        ComPtr<ID3D12RootSignature> computeRoot;
        ComPtr<ID3D12CommandSignature> dispatchSignature;
        ComPtr<IDXGISwapChain1> swapChain;
        ComPtr<IDXGISwapChain3> swapChain3;
        DX12Texture output[frameCount], scene, target, depth;
        DX12Pipeline compositor;
        D3D12_SAMPLER_DESC compositorSampler{};
        std::array<TextureBinding, textureCount> textures;
        GraphicsState graphics;
        D3D12_RECT rect{};
        D3D12_VIEWPORT viewport{};
        bool scissorEnabled{}, targetDirty{ true };
        HWND hwnd{};
        int backBufferWidth{}, backBufferHeight{};
        bool hdrActive{}, hdrAvailable{}, vsync{}, tearingSupported{}, outputDirty{};
        ULONGLONG nextOutputCheck{};
        HMONITOR currentMonitor{};
        float paperWhiteNits{ 203.f };
        RGBA8 clearColor{};
        DX12OutputMode requestedMode{};
        DXGI_FORMAT format{};
        DXGI_COLOR_SPACE_TYPE colorSpace{};
        std::string outputStatus{ "SDR" };

        ~DX12State() { if (event) CloseHandle(event); }
    };
    // GameBase may be a global in another translation unit. Its destructor owns shutdown.
    DX12State* dx{};

    UINT64 Completed() {
        auto done = dx->fence->GetCompletedValue();
        if (done == UINT64_MAX) CheckDX(dx->device->GetDeviceRemovedReason(), "DX12 device removed");
        return done;
    }

    void CheckDiagnostics() {
        if (!dx->diagnostics) return;
        auto queue = dx->diagnostics.Get();
        bool failed{};
        for (UINT64 i = 0; i < queue->GetNumStoredMessages(); ++i) {
            SIZE_T size{};
            queue->GetMessage(i, nullptr, &size);
            std::vector<uint8_t> data(size);
            auto message = reinterpret_cast<D3D12_MESSAGE*>(data.data());
            if (SUCCEEDED(queue->GetMessage(i, message, &size)) && message->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
                std::fprintf(stderr, "DX12 [%u] %s\n", UINT(message->ID), message->pDescription);
                failed |= message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR;
            }
        }
        queue->ClearStoredMessages();
        if (failed) XX_THROW("DX12 validation failed");
    }

    void WaitFor(UINT64 value) {
        if (Completed() >= value) return;
        CheckDX(dx->fence->SetEventOnCompletion(value, dx->event), "SetEventOnCompletion");
        if (WaitForSingleObject(dx->event, INFINITE) != WAIT_OBJECT_0 || Completed() < value)
            XX_THROW("DX12 fence wait failed");
    }

    // Start lazily: don't block the CPU on a busy slot until it needs to record work.
    ID3D12GraphicsCommandList* Commands() {
        if (!dx->slot) {
            auto& slot = dx->slots[(dx->serial - 1) % frameCount];
            WaitFor(slot.fence);
            slot.keep.clear();
            slot.borrowed.clear();
            // Bindings can survive a submission (e.g. the four quad corners). Never
            // overwrite such a page, even after this slot's original fence retired.
            // Reclaim peak allocations after a scene change, not every quiet frame.
            std::erase_if(slot.pages, [](auto const& page) {
                return page.use_count() != 1 || dx->serial - page->submission > 60;
            });
            for (auto& page : slot.pages) page->used = 0;
            for (auto& heap : slot.descriptors) heap.id = 0;
            slot.activeHeap = 0;
            CheckDX(slot.allocator->Reset(), "Reset command allocator");
            CheckDX(dx->list->Reset(slot.allocator.Get(), nullptr), "Reset command list");
            dx->slot = &slot;
            dx->targetDirty = true;
        }
        return dx->list.Get();
    }

    std::array<float, 4> ClearValues(RGBA8 c) {
        return { c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f };
    }

    ComPtr<ID3D12Resource> Allocate(D3D12_RESOURCE_DESC const& desc, D3D12_HEAP_TYPE type,
        D3D12_RESOURCE_STATES initial, RGBA8 clearColor = {}) {
        D3D12_HEAP_PROPERTIES props{};
        props.Type = type;
        props.CreationNodeMask = props.VisibleNodeMask = 1;
        ComPtr<ID3D12Resource> result;
        D3D12_CLEAR_VALUE clear{ desc.Format };
        if (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) clear.DepthStencil.Depth = 1.f;
        if (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) std::ranges::copy(ClearValues(clearColor), clear.Color);
        bool clearable = desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        CheckDX(dx->device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, initial,
            clearable ? &clear : nullptr, IID_PPV_ARGS(&result)), "CreateCommittedResource");
        return result;
    }

    D3D12_RESOURCE_DESC BufferDesc(UINT64 bytes) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes;
        d.Height = d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return d;
    }

    Slice ReserveUpload(UINT bytes, UINT alignment = 16) {
        Commands();
        auto& pages = dx->slot->pages;
        for (auto& page : pages) {
            auto offset = (page->used + alignment - 1) & ~UINT64(alignment - 1);
            if (offset + bytes > page->capacity) continue;
            page->used = offset + bytes;
            page->submission = dx->serial;
            return { page, offset, bytes };
        }
        auto page = std::make_shared<UploadPage>();
        page->capacity = std::max<UINT64>(1024 * 1024, (UINT64(bytes) + 65535) & ~UINT64(65535));
        page->buffer = Allocate(BufferDesc(page->capacity), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        D3D12_RANGE noRead{};
        CheckDX(page->buffer->Map(0, &noRead, reinterpret_cast<void**>(&page->mapped)), "Map upload page");
        page->used = bytes;
        page->submission = dx->serial;
        pages.push_back(page);
        return { page, 0, bytes };
    }

    D3D12_GPU_VIRTUAL_ADDRESS UseSlice(Slice const& slice) {
        if (slice.page->submission != dx->serial) {
            dx->slot->borrowed.push_back(slice.page);
            slice.page->submission = dx->serial;
        }
        return slice.Address();
    }

    ID3D12Resource* UseResource(DX12Resource& resource, D3D12_RESOURCE_STATES state) {
        auto list = Commands();
        auto object = resource.object.Get();
        if (resource.submission != dx->serial) {
            // Buffers decay to COMMON at ExecuteCommandLists boundaries. Textures
            // use explicit transitions and retain their state across submissions.
            if (resource.desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
                resource.state = D3D12_RESOURCE_STATE_COMMON;
            dx->slot->keep.emplace_back(object);
            resource.submission = dx->serial;
        }
        D3D12_RESOURCE_BARRIER barrier{};
        if (resource.state != state) {
            // D3D12 implicitly promotes buffers from COMMON on vertex fetch.
            // Track the promoted state for later writes in this submission.
            // In particular, COPY_DEST -> vertex still needs a real barrier.
            if (resource.desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER
                && resource.state == D3D12_RESOURCE_STATE_COMMON
                && state == D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER) {
                resource.state = state;
                return object;
            }
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition = { object, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, resource.state, state };
            resource.state = state;
        } else if (state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            barrier.UAV.pResource = object;
        } else return object;
        list->ResourceBarrier(1, &barrier);
        return object;
    }

    ComPtr<ID3D12DescriptorHeap> MakeHeap(D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool visible) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{ type, count, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
            : D3D12_DESCRIPTOR_HEAP_FLAG_NONE };
        ComPtr<ID3D12DescriptorHeap> heap;
        CheckDX(dx->device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
        return heap;
    }

    void Execute() {
        CheckDX(dx->list->Close(), "Close command list");
        ID3D12CommandList* lists[]{ dx->list.Get() };
        dx->queue->ExecuteCommandLists(1, lists);
    }

    void Retire() {
        CheckDX(dx->queue->Signal(dx->fence.Get(), dx->serial), "Signal frame fence");
        dx->slot->fence = dx->serial++;
        dx->slot = nullptr;
        CheckDiagnostics();
    }
}

void DX12Submit() {
    if (!dx || !dx->slot) return;
    Execute();
    Retire();
}

void DX12WaitIdle() {
    if (!dx || !dx->fence) return;
    DX12Submit();
    WaitFor(dx->serial - 1);
    CheckDiagnostics();
}

namespace {
    D3D12_BLEND ToBlendFactor(uint32_t value) {
        switch (value) {
        case 0: return D3D12_BLEND_ZERO;
        case 1: return D3D12_BLEND_ONE;
        case 0x0302: return D3D12_BLEND_SRC_ALPHA;
        case 0x0303: return D3D12_BLEND_INV_SRC_ALPHA;
        case 0x0304: return D3D12_BLEND_DEST_ALPHA;
        case 0x0305: return D3D12_BLEND_INV_DEST_ALPHA;
        case 0x0306: return D3D12_BLEND_DEST_COLOR;
        case 0x0307: return D3D12_BLEND_INV_DEST_COLOR;
        case 0x0300: return D3D12_BLEND_SRC_COLOR;
        case 0x0301: return D3D12_BLEND_INV_SRC_COLOR;
        case 0x0308: return D3D12_BLEND_SRC_ALPHA_SAT;
        default: XX_THROW(std::format("Unsupported legacy blend factor: {}", value));
        }
    }

    D3D12_BLEND_OP ToBlendOp(uint32_t value) {
        switch (value) {
        case 0x8006: return D3D12_BLEND_OP_ADD;
        case 0x800A: return D3D12_BLEND_OP_SUBTRACT;
        case 0x800B: return D3D12_BLEND_OP_REV_SUBTRACT;
        case 0x8007: return D3D12_BLEND_OP_MIN;
        case 0x8008: return D3D12_BLEND_OP_MAX;
        default: XX_THROW(std::format("Unsupported legacy blend operation: {}", value));
        }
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

    void ReadRows(ID3D12Resource* buffer, void* dst, UINT pitch, UINT srcPitch, UINT bytes, UINT rows) {
        D3D12_RANGE range{ 0, size_t(rows - 1) * srcPitch + bytes };
        void* mapped{};
        CheckDX(buffer->Map(0, &range, &mapped), "Map readback");
        for (UINT i = 0; i < rows; ++i)
            memcpy(static_cast<uint8_t*>(dst) + size_t(i) * pitch,
                static_cast<uint8_t*>(mapped) + size_t(i) * srcPitch, bytes);
        D3D12_RANGE noWrite{};
        buffer->Unmap(0, &noWrite);
    }

    D3D12_TEXTURE_COPY_LOCATION TextureFootprint(D3D12_RESOURCE_DESC desc, UINT pitch, UINT& bytes) {
        D3D12_TEXTURE_COPY_LOCATION location{};
        location.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        UINT64 rowSize{}, size{};
        dx->device->GetCopyableFootprints(&desc, 0, 1, 0, &location.PlacedFootprint, nullptr, &rowSize, &size);
        if (desc.SampleDesc.Count != 1 || pitch < rowSize || !rowSize || size > UINT_MAX)
            XX_THROW("Invalid DX12 texture copy layout");
        bytes = UINT(rowSize);
        return location;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE TargetView(DX12Texture const& texture) {
        if (!texture || !(texture.resource->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
            XX_THROW("Missing render target");
        auto target = UseResource(*texture.resource, D3D12_RESOURCE_STATE_RENDER_TARGET);
        // RTV/DSV descriptors are copied by the command list at record time.
        auto view = dx->rtv->GetCPUDescriptorHandleForHeapStart();
        dx->device->CreateRenderTargetView(target, nullptr, view);
        return view;
    }

    void BindTarget() {
        auto list = Commands();
        if (!dx->targetDirty && dx->target.resource->state == D3D12_RESOURCE_STATE_RENDER_TARGET) return;
        auto rtv = TargetView(dx->target);
        auto dsv = dx->dsv->GetCPUDescriptorHandleForHeapStart();
        if (dx->graphics.depth) UseResource(*dx->depth.resource, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        list->OMSetRenderTargets(1, &rtv, FALSE, dx->graphics.depth ? &dsv : nullptr);
        list->RSSetViewports(1, &dx->viewport);
        auto& d = dx->target.resource->desc;
        D3D12_RECT full{ 0, 0, LONG(d.Width), LONG(d.Height) };
        list->RSSetScissorRects(1, dx->scissorEnabled ? &dx->rect : &full);
        dx->targetDirty = false;
    }

    void CheckBuffer(DX12Buffer const& buffer, UINT bytes, UINT offset) {
        if (!buffer || !bytes || UINT64(offset) + bytes > buffer.resource->desc.Width)
            XX_THROW("Invalid DX12 buffer range");
    }
}

void DX12Texture::Init(UINT width, UINT height, DXGI_FORMAT format, bool renderTarget, UINT samples, RGBA8 clearColor) {
    if (!DX12GetDevice() || !width || !height || !samples) XX_THROW("Invalid DX12 texture creation");
    auto next = std::make_shared<DX12Resource>();
    auto& d = next->desc;
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = width;
    d.Height = height;
    d.MipLevels = d.DepthOrArraySize = 1;
    d.Format = format;
    d.SampleDesc.Count = samples;
    if (format == DXGI_FORMAT_D32_FLOAT || format == DXGI_FORMAT_D24_UNORM_S8_UINT) {
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        next->state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    } else if (renderTarget) {
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        next->state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    } else next->state = D3D12_RESOURCE_STATE_COPY_DEST;
    next->object = Allocate(d, D3D12_HEAP_TYPE_DEFAULT, next->state, clearColor);
    resource = std::move(next);
}

D3D12_RESOURCE_DESC DX12Texture::GetDesc() const { return resource ? resource->desc : D3D12_RESOURCE_DESC{}; }

void DX12Texture::Upload(void const* data, UINT pitch) {
    if (!resource || !data) XX_THROW("Invalid texture upload");
    UINT bytes{};
    auto src = TextureFootprint(resource->desc, pitch, bytes);
    auto stride = src.PlacedFootprint.Footprint.RowPitch;
    auto rows = resource->desc.Height;
    auto slice = ReserveUpload(stride * (rows - 1) + bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    for (UINT i = 0; i < rows; ++i)
        memcpy(slice.Data() + size_t(i) * stride, static_cast<uint8_t const*>(data) + size_t(i) * pitch, bytes);
    src.pResource = slice.page->buffer.Get();
    src.PlacedFootprint.Offset = slice.offset;
    D3D12_TEXTURE_COPY_LOCATION dst{ UseResource(*resource, D3D12_RESOURCE_STATE_COPY_DEST) };
    Commands()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
}

void DX12Texture::Read(void* data, UINT pitch, UINT x, UINT y, UINT width, UINT height) const {
    auto desc = GetDesc();
    if (!data || !width || !height || UINT64(x) + width > desc.Width || UINT64(y) + height > desc.Height)
        XX_THROW("Invalid texture readback bounds");
    desc.Width = width;
    desc.Height = height;
    UINT bytes{};
    auto dst = TextureFootprint(desc, pitch, bytes);
    auto stride = dst.PlacedFootprint.Footprint.RowPitch;
    auto read = Allocate(BufferDesc(UINT64(stride) * height), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    dst.pResource = read.Get();
    auto previous = resource->state;
    D3D12_TEXTURE_COPY_LOCATION src{ UseResource(*resource, D3D12_RESOURCE_STATE_COPY_SOURCE) };
    D3D12_BOX box{ x, y, 0, x + width, y + height, 1 };
    Commands()->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
    UseResource(*resource, previous);
    DX12WaitIdle();
    ReadRows(read.Get(), data, pitch, stride, bytes, height);
}

void DX12Resolve(DX12Texture const& dst, DX12Texture const& src) {
    auto d = dst.GetDesc(), s = src.GetDesc();
    if (!dst || !src || d.SampleDesc.Count != 1 || s.SampleDesc.Count <= 1 || d.Format != s.Format
        || d.Width != s.Width || d.Height != s.Height) XX_THROW("Incompatible MSAA resolve");
    auto from = UseResource(*src.resource, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    auto to = UseResource(*dst.resource, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    Commands()->ResolveSubresource(to, 0, from, 0, d.Format);
}

void DX12Buffer::Init(UINT bytes, bool allowUAV) {
    if (!DX12GetDevice() || !bytes) XX_THROW("Invalid DX12 buffer creation");
    auto next = std::make_shared<DX12Resource>();
    next->desc = BufferDesc(bytes);
    if (allowUAV) next->desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    next->object = Allocate(next->desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
    resource = std::move(next);
}

void DX12Buffer::Upload(void const* data, UINT bytes, UINT offset) {
    CheckBuffer(*this, bytes, offset);
    if (!data) XX_THROW("Missing buffer data");
    auto slice = ReserveUpload(bytes);
    memcpy(slice.Data(), data, bytes);
    auto dst = UseResource(*resource, D3D12_RESOURCE_STATE_COPY_DEST);
    Commands()->CopyBufferRegion(dst, offset, slice.page->buffer.Get(), slice.offset, bytes);
}

void DX12Buffer::Read(void* data, UINT bytes, UINT offset) const {
    CheckBuffer(*this, bytes, offset);
    if (!data) XX_THROW("Missing readback destination");
    auto read = Allocate(BufferDesc(bytes), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    auto src = UseResource(*resource, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Commands()->CopyBufferRegion(read.Get(), 0, src, offset, bytes);
    DX12WaitIdle();
    ReadRows(read.Get(), data, bytes, bytes, bytes, 1);
}

void DX12Buffer::CopyFrom(DX12Buffer const& src, UINT bytes, UINT dstOffset, UINT srcOffset) {
    CheckBuffer(*this, bytes, dstOffset);
    CheckBuffer(src, bytes, srcOffset);
    if (src.resource == resource) XX_THROW("Cannot copy a buffer into itself");
    auto from = UseResource(*src.resource, D3D12_RESOURCE_STATE_COPY_SOURCE);
    auto to = UseResource(*resource, D3D12_RESOURCE_STATE_COPY_DEST);
    Commands()->CopyBufferRegion(to, dstOffset, from, srcOffset, bytes);
}

void DX12Viewport(D3D12_VIEWPORT const& viewport) {
    if (!dx) return;
    dx->viewport = viewport;
    dx->targetDirty = true;
}

void DX12Viewport(int width, int height, int x, int y) {
    if (width > 0 && height > 0) DX12Viewport({ float(x), float(y), float(width), float(height), 0, 1 });
}

void DX12SetScissorEnabled(bool enabled) {
    if (!dx) return;
    dx->scissorEnabled = enabled;
    dx->targetDirty = true;
}

bool DX12GetScissor(D3D12_RECT& rect, D3D12_VIEWPORT& viewport) {
    if (!dx) return false;
    rect = dx->rect;
    viewport = dx->viewport;
    return dx->scissorEnabled;
}

void DX12SetScissorRect(int x, int y, int width, int height) {
    if (!dx) return;
    dx->rect = { x, y, x + std::max(width, 0), y + std::max(height, 0) };
    dx->targetDirty = true;
}

void DX12ClearTarget(DX12Texture const& target, float const* color) {
    auto view = TargetView(target);
    Commands()->ClearRenderTargetView(view, color, 0, nullptr);
}

void DX12Clear(RGBA8 color) {
    if (!dx || !dx->target) return;
    DX12ClearTarget(dx->target, ClearValues(color).data());
}

void DX12BindRenderTarget(DX12Texture const& target) {
    auto d = target.GetDesc();
    if (!(d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) XX_THROW("Texture has no render target");
    DX12UnbindShaderResources();
    dx->target = target;
    dx->graphics.format = d.Format;
    dx->graphics.samples = d.SampleDesc.Count;
    DX12DepthTestEnd();
    DX12SetScissorEnabled(false);
    DX12Viewport(int(d.Width), int(d.Height));
}

void DX12BindBackBuffer() { if (dx && dx->scene) DX12BindRenderTarget(dx->scene); }
DX12Texture DX12GetRenderTarget() { return dx ? dx->target : DX12Texture{}; }
DX12Texture DX12GetOutputTexture() {
    if (!dx || !dx->swapChain3) return {};
    return dx->output[dx->swapChain3->GetCurrentBackBufferIndex()];
}

void DX12GetRenderTargetSize(int& width, int& height) {
    auto d = DX12GetRenderTarget().GetDesc();
    width = int(d.Width);
    height = int(d.Height);
}

void DX12BindTexture(UINT slot, DX12Texture const& texture, D3D12_SAMPLER_DESC const& sampler, DXGI_FORMAT format) {
    if (!texture || slot >= textureCount || texture.resource == dx->target.resource)
        XX_THROW("Invalid texture binding or sampling from active target");
    dx->textures[slot] = { texture, sampler, format == DXGI_FORMAT_UNKNOWN ? texture.resource->desc.Format : format };
}

void DX12UnbindShaderResources() { dx->textures = {}; }

void DX12SetRasterizer(D3D12_CULL_MODE cull, bool frontCCW, bool multisample) {
    dx->graphics.cull = cull;
    dx->graphics.frontCCW = frontCCW;
    dx->graphics.multisample = multisample;
}

void DX12SetBlendDesc(D3D12_RENDER_TARGET_BLEND_DESC const& desc) { dx->graphics.blend = desc; }

void DX12SetBlend(std::array<uint32_t, 3> const& args) {
    if (!dx) return;
    auto alpha = [](D3D12_BLEND factor) {
        switch (factor) {
        case D3D12_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
        case D3D12_BLEND_INV_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
        case D3D12_BLEND_DEST_COLOR: return D3D12_BLEND_DEST_ALPHA;
        case D3D12_BLEND_INV_DEST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
        default: return factor;
        }
    };
    D3D12_RENDER_TARGET_BLEND_DESC desc{};
    desc.SrcBlend = ToBlendFactor(args[0]);
    desc.DestBlend = ToBlendFactor(args[1]);
    desc.BlendOp = ToBlendOp(args[2]);
    desc.BlendEnable = !(desc.SrcBlend == D3D12_BLEND_ONE && desc.DestBlend == D3D12_BLEND_ZERO
        && desc.BlendOp == D3D12_BLEND_OP_ADD);
    desc.SrcBlendAlpha = alpha(desc.SrcBlend);
    desc.DestBlendAlpha = alpha(desc.DestBlend);
    desc.BlendOpAlpha = desc.BlendOp;
    desc.LogicOp = D3D12_LOGIC_OP_NOOP;
    desc.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    DX12SetBlendDesc(desc);
}

bool DX12DepthTestSupported() {
    if (!DX12GetDevice()) return false;
    auto& format = dx->graphics.depthFormat;
    if (format != DXGI_FORMAT_UNKNOWN) return true;
    for (auto candidate : { DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D24_UNORM_S8_UINT }) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{ candidate };
        if (SUCCEEDED(dx->device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))
            && (support.Support1 & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL)) {
            format = candidate;
            return true;
        }
    }
    return false;
}

bool DX12DepthTestBegin(float clearDepth) {
    if (!DX12DepthTestSupported() || !dx->target) return false;
    auto target = dx->target.GetDesc(), depth = dx->depth.GetDesc();
    auto dsv = dx->dsv->GetCPUDescriptorHandleForHeapStart();
    if (depth.Width != target.Width || depth.Height != target.Height || depth.SampleDesc.Count != target.SampleDesc.Count) {
        dx->depth.Init(UINT(target.Width), target.Height, dx->graphics.depthFormat, false, target.SampleDesc.Count);
        dx->device->CreateDepthStencilView(dx->depth.resource->object.Get(), nullptr, dsv);
    }
    UseResource(*dx->depth.resource, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    Commands()->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, std::clamp(clearDepth, 0.f, 1.f), 0, 0, nullptr);
    DX12SetDepth(true, true);
    return true;
}

void DX12SetDepth(bool enabled, bool write, D3D12_COMPARISON_FUNC func) {
    dx->graphics.depth = enabled;
    dx->graphics.depthWrite = write;
    dx->graphics.comparison = func;
    dx->targetDirty = true;
}

void DX12DepthTestEnd() { DX12SetDepth(false, false); }

namespace {
    ComPtr<ID3D12RootSignature> RootSignature(std::vector<D3D12_ROOT_PARAMETER> const& params, bool graphics,
        D3D12_ROOT_SIGNATURE_FLAGS flags = D3D12_ROOT_SIGNATURE_FLAG_NONE) {
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = UINT(params.size());
        desc.pParameters = params.data();
        desc.Flags = flags;
        if (graphics) desc.Flags |= D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> code, errors;
        auto hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &code, &errors);
        if (FAILED(hr) && errors) XX_THROW(static_cast<char const*>(errors->GetBufferPointer()));
        CheckDX(hr, "Serialize root signature");
        ComPtr<ID3D12RootSignature> root;
        CheckDX(dx->device->CreateRootSignature(0, code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&root)),
            "CreateRootSignature");
        return root;
    }

    DescriptorPage& BindHeaps(UINT reserve = textureCount) {
        auto& slot = *dx->slot;
        auto& heaps = slot.descriptors;
        if (slot.activeHeap < heaps.size()) {
            auto& page = heaps[slot.activeHeap];
            if (page.id) {
                if (page.used + reserve <= page.capacity && page.samplerCache.size() + reserve <= 2048)
                    return page;
                ++slot.activeHeap;
            }
        }
        if (slot.activeHeap == heaps.size()) {
            DescriptorPage page;
            page.views = MakeHeap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, page.capacity, true);
            page.samplers = MakeHeap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 2048, true);
            heaps.push_back(std::move(page));
        }
        auto& page = heaps[slot.activeHeap];
        page.id = ++dx->heapId;
        page.used = 0;
        page.samplerCache.clear();
        ID3D12DescriptorHeap* pair[]{ page.views.Get(), page.samplers.Get() };
        Commands()->SetDescriptorHeaps(2, pair);
        // Null SRV and a valid fallback sampler for optional material maps.
        D3D12_SHADER_RESOURCE_VIEW_DESC nullView{};
        nullView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullView.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        nullView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullView.Texture2D.MipLevels = 1;
        dx->device->CreateShaderResourceView(nullptr, &nullView, page.views->GetCPUDescriptorHandleForHeapStart());
        ++page.used;
        return page;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE TextureView(DescriptorPage& page, TextureBinding const& binding) {
        if (!binding.texture) return page.views->GetGPUDescriptorHandleForHeapStart();
        auto& resource = *binding.texture.resource;
        auto obj = UseResource(resource, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        if (resource.descriptorPage != page.id || resource.viewFormat != binding.format) {
            D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
            desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            desc.Format = binding.format;
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Texture2D.MipLevels = 1;
            auto offset = page.used++ * dx->viewStep;
            auto handle = page.views->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += offset;
            dx->device->CreateShaderResourceView(obj, &desc, handle);
            resource.srv = page.views->GetGPUDescriptorHandleForHeapStart();
            resource.srv.ptr += offset;
            resource.descriptorPage = page.id;
            resource.viewFormat = binding.format;
        }
        return resource.srv;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE SamplerView(DescriptorPage& page, TextureBinding const& binding) {
        auto& sampler = binding.texture ? binding.sampler : dx->compositorSampler;
        auto& cache = page.samplerCache;
        UINT i{};
        while (i < cache.size() && memcmp(&cache[i], &sampler, sizeof(sampler))) ++i;
        if (i == cache.size()) {
            auto cpu = page.samplers->GetCPUDescriptorHandleForHeapStart();
            cpu.ptr += i * dx->samplerStep;
            dx->device->CreateSampler(&sampler, cpu);
            cache.push_back(sampler);
        }
        auto gpu = page.samplers->GetGPUDescriptorHandleForHeapStart();
        gpu.ptr += i * dx->samplerStep;
        return gpu;
    }

    Slice UploadConstants(void const* data, UINT bytes) {
        if (!data || !bytes || bytes > 65536) XX_THROW("Invalid DX12 constants");
        auto slice = ReserveUpload((bytes + 255) & ~255u, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        memcpy(slice.Data(), data, bytes);
        memset(slice.Data() + bytes, 0, slice.size - bytes);
        return slice;
    }

    struct Stream {
        Slice slice;
        DX12Buffer fixed;
        UINT stride{};
        UINT offset{};

        void Update(void const* data, UINT count) {
            if (!count) return;
            if (!stride || !data || count > UINT_MAX / stride) XX_THROW("Invalid DX12 stream upload");
            fixed = {};
            offset = 0;
            slice = ReserveUpload(count * stride);
            memcpy(slice.Data(), data, slice.size);
        }

        D3D12_VERTEX_BUFFER_VIEW View(D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER) const {
            if (fixed) {
                auto obj = UseResource(*fixed.resource, state);
                return { obj->GetGPUVirtualAddress() + offset, UINT(fixed.resource->desc.Width) - offset, stride };
            }
            if (slice.page) return { UseSlice(slice), slice.size, stride };
            return {};
        }
    };

    struct Binding {
        D3D_SHADER_INPUT_TYPE type;
        UINT slot;
        D3D12_SHADER_VISIBILITY visibility;
    };
}

struct DX12Pipeline::Impl {
    ComPtr<ID3DBlob> vs, ps;
    ComPtr<ID3D12RootSignature> root;
    std::vector<D3D12_INPUT_ELEMENT_DESC> layout;
    std::vector<std::string> semantics;
    std::vector<Binding> bindings;
    bool usesHeap{};
    D3D_PRIMITIVE_TOPOLOGY topology{ D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST };
    struct Variant { GraphicsState state; ComPtr<ID3D12PipelineState> pso; UINT64 submission{}; };
    std::vector<Variant> variants;
    Stream vertices, instances, indices{ {}, {}, 2 };
    std::array<Slice, constantCount> vertexConstants, pixelConstants;
    std::array<DX12Buffer, textureCount> buffers;

    void Reflect(ID3DBlob* shader, D3D12_SHADER_VISIBILITY stage) {
        ComPtr<ID3D12ShaderReflection> reflection;
        CheckDX(D3DReflect(shader->GetBufferPointer(), shader->GetBufferSize(), IID_PPV_ARGS(&reflection)), "D3DReflect");
        D3D12_SHADER_DESC desc{};
        CheckDX(reflection->GetDesc(&desc), "Get shader description");
        for (UINT i = 0; i < desc.BoundResources; ++i) {
            D3D12_SHADER_INPUT_BIND_DESC input{};
            CheckDX(reflection->GetResourceBindingDesc(i, &input), "Reflect binding");
            if (input.BindCount != 1 || input.Space || input.BindPoint >= (input.Type == D3D_SIT_CBUFFER ? constantCount : textureCount))
                XX_THROW("Unsupported shader register, space or descriptor array");
            bindings.push_back({ input.Type, input.BindPoint, stage });
        }
    }

    void MakeRoot() {
        Reflect(vs.Get(), D3D12_SHADER_VISIBILITY_VERTEX);
        Reflect(ps.Get(), D3D12_SHADER_VISIBILITY_PIXEL);
        std::vector<D3D12_ROOT_PARAMETER> params(bindings.size());
        std::vector<D3D12_DESCRIPTOR_RANGE> ranges(bindings.size());
        for (size_t i = 0; i < bindings.size(); ++i) {
            auto [type, slot, stage] = bindings[i];
            auto& param = params[i];
            param.ShaderVisibility = stage;
            if (type == D3D_SIT_CBUFFER || type == D3D_SIT_STRUCTURED) {
                param.ParameterType = type == D3D_SIT_CBUFFER ? D3D12_ROOT_PARAMETER_TYPE_CBV : D3D12_ROOT_PARAMETER_TYPE_SRV;
                param.Descriptor.ShaderRegister = slot;
            } else if (type == D3D_SIT_TEXTURE || type == D3D_SIT_SAMPLER) {
                usesHeap = true;
                ranges[i] = { type == D3D_SIT_TEXTURE ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV : D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, slot };
                param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                param.DescriptorTable = { 1, &ranges[i] };
            } else XX_THROW("Unsupported graphics shader resource");
        }
        root = RootSignature(params, true);
    }

    Variant& GetVariant() {
        auto state = dx->graphics;
        switch (topology) {
        case D3D_PRIMITIVE_TOPOLOGY_POINTLIST: state.type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT; break;
        case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP:
        case D3D_PRIMITIVE_TOPOLOGY_LINELIST: state.type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE; break;
        default: state.type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        }
        if (!state.depth) state.depthFormat = DXGI_FORMAT_UNKNOWN;
        for (auto& v : variants) if (v.state == state) return v;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
        desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
        desc.InputLayout = { layout.data(), UINT(layout.size()) };
        desc.BlendState.RenderTarget[0] = state.blend;
        desc.SampleMask = UINT_MAX;
        desc.SampleDesc.Count = state.samples;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = state.cull;
        desc.RasterizerState.FrontCounterClockwise = state.frontCCW;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = state.multisample;
        desc.DepthStencilState.DepthEnable = state.depth;
        desc.DepthStencilState.DepthWriteMask = state.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = state.comparison;
        desc.DSVFormat = state.depthFormat;
        desc.PrimitiveTopologyType = state.type;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = state.format;
        Variant variant{ state };
        CheckDX(dx->device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&variant.pso)), "CreateGraphicsPipelineState");
        return variants.emplace_back(std::move(variant));
    }

    void Prepare(bool indexed) {
        BindTarget();
        auto list = Commands();
        auto& variant = GetVariant();
        if (variant.submission != dx->serial) {
            dx->slot->keep.emplace_back(variant.pso.Get());
            dx->slot->keep.emplace_back(root.Get());
            variant.submission = dx->serial;
        }
        list->SetPipelineState(variant.pso.Get());
        list->SetGraphicsRootSignature(root.Get());
        auto page = usesHeap ? &BindHeaps() : nullptr;
        for (UINT i = 0; i < bindings.size(); ++i) {
            auto [type, slot, stage] = bindings[i];
            if (type == D3D_SIT_CBUFFER) {
                auto& slice = (stage == D3D12_SHADER_VISIBILITY_VERTEX ? vertexConstants : pixelConstants)[slot];
                if (!slice.page) XX_THROW("Unbound graphics constants");
                list->SetGraphicsRootConstantBufferView(i, UseSlice(slice));
            } else if (type == D3D_SIT_STRUCTURED) {
                if (!buffers[slot]) XX_THROW("Unbound structured buffer");
                auto buffer = UseResource(*buffers[slot].resource, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
                list->SetGraphicsRootShaderResourceView(i, buffer->GetGPUVirtualAddress());
            } else {
                auto& binding = dx->textures[slot];
                list->SetGraphicsRootDescriptorTable(i, type == D3D_SIT_TEXTURE
                    ? TextureView(*page, binding) : SamplerView(*page, binding));
            }
        }
        list->IASetPrimitiveTopology(topology);
        if (!layout.empty()) {
            D3D12_VERTEX_BUFFER_VIEW views[]{ vertices.View(), instances.View() };
            list->IASetVertexBuffers(0, 2, views);
        }
        if (indexed) {
            auto buffer = indices.View(D3D12_RESOURCE_STATE_INDEX_BUFFER);
            if (!buffer.BufferLocation) XX_THROW("Missing index buffer");
            D3D12_INDEX_BUFFER_VIEW view{ buffer.BufferLocation, buffer.SizeInBytes,
                indices.stride == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT };
            list->IASetIndexBuffer(&view);
        }
    }
};

DX12Pipeline::DX12Pipeline() = default;
DX12Pipeline::~DX12Pipeline() = default;
DX12Pipeline::DX12Pipeline(DX12Pipeline&&) noexcept = default;
DX12Pipeline& DX12Pipeline::operator=(DX12Pipeline&&) noexcept = default;
void DX12Pipeline::Reset() { impl.reset(); }

void DX12Pipeline::Init(std::string_view vertexHlsl, std::string_view pixelHlsl,
    std::initializer_list<DX12InputElement> elements, UINT vertexStride, UINT instanceStride) {
    if (!DX12GetDevice()) XX_THROW("DX12Pipeline requires DX12Init");
    auto p = std::make_unique<Impl>();
    p->vs = Compile(vertexHlsl, "vs_5_0");
    p->ps = Compile(pixelHlsl, "ps_5_0");
    p->MakeRoot();
    p->semantics.reserve(elements.size());
    for (auto& e : elements) {
        auto& name = p->semantics.emplace_back(e.semanticName);
        p->layout.push_back({ name.c_str(), e.semanticIndex, e.format, e.inputSlot, e.byteOffset,
            e.perInstance ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
            e.perInstance ? e.instanceStepRate : 0 });
    }
    p->vertices.stride = vertexStride;
    p->instances.stride = instanceStride;
    impl = std::move(p);
}

void DX12Pipeline::UpdateVertices(void const* data, UINT count) { impl->vertices.Update(data, count); }
void DX12Pipeline::UpdateInstances(void const* data, UINT count) { impl->instances.Update(data, count); }
void DX12Pipeline::UpdateIndices(uint16_t const* data, UINT count) {
    impl->indices.stride = 2;
    impl->indices.Update(data, count);
}
void DX12Pipeline::ShareVertices(DX12Pipeline const& other) { impl->vertices = other.impl->vertices; }
void DX12Pipeline::SetVertexBuffer(DX12Buffer const& buffer, UINT stride) { impl->vertices = { {}, buffer, stride }; }
void DX12Pipeline::SetInstanceBuffer(DX12Buffer const& buffer, UINT firstInstance) {
    auto stride = impl->instances.stride;
    if (!buffer || !stride || firstInstance >= buffer.resource->desc.Width / stride) XX_THROW("Invalid instance buffer");
    impl->instances = { {}, buffer, stride, firstInstance * stride };
}
void DX12Pipeline::SetIndexBuffer(DX12Buffer const& buffer, DXGI_FORMAT format) {
    if (format != DXGI_FORMAT_R16_UINT && format != DXGI_FORMAT_R32_UINT) XX_THROW("Invalid index format");
    impl->indices = { {}, buffer, format == DXGI_FORMAT_R16_UINT ? 2u : 4u };
}
void DX12Pipeline::SetBuffer(UINT slot, DX12Buffer const& buffer) { impl->buffers.at(slot) = buffer; }
void DX12Pipeline::SetConstants(UINT slot, void const* data, UINT bytes, bool setVertex, bool setPixel) {
    auto slice = UploadConstants(data, bytes);
    if (setVertex) impl->vertexConstants.at(slot) = slice;
    if (setPixel) impl->pixelConstants.at(slot) = slice;
}
void DX12Pipeline::Bind(D3D_PRIMITIVE_TOPOLOGY topology) { impl->topology = topology; }
void DX12Pipeline::Draw(UINT count, UINT instances, UINT firstVertex) {
    impl->Prepare(false);
    Commands()->DrawInstanced(count, instances, firstVertex, 0);
}
void DX12Pipeline::DrawIndexed(UINT count, UINT instances, UINT start) {
    impl->Prepare(true);
    Commands()->DrawIndexedInstanced(count, instances, start, 0, 0);
}

void DX12Compute::Init(std::string_view source) {
    if (!dx->computeRoot) {
        std::vector<D3D12_ROOT_PARAMETER> params(7);
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        for (UINT i = 0; i < 6; ++i) {
            params[i + 1].ParameterType = i < 2 ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
            params[i + 1].Descriptor.ShaderRegister = i < 2 ? i : i - 2;
        }
        dx->computeRoot = RootSignature(params, false);
    }
    auto code = Compile(source, "cs_5_0");
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = dx->computeRoot.Get();
    desc.CS = { code->GetBufferPointer(), code->GetBufferSize() };
    CheckDX(dx->device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)), "CreateComputePipelineState");
}

void DX12Compute::Dispatch(UINT x, UINT y, std::initializer_list<DX12Buffer> srvs,
    std::initializer_list<DX12Buffer> uavs, void const* constants, UINT bytes) {
    BindCompute(srvs, uavs, constants, bytes);
    Commands()->Dispatch(x, y, 1);
}

void DX12Compute::DispatchIndirect(DX12Buffer const& arguments,
    std::initializer_list<DX12Buffer> srvs, std::initializer_list<DX12Buffer> uavs,
    void const* constants, UINT bytes) {
    CheckBuffer(arguments, sizeof(D3D12_DISPATCH_ARGUMENTS), 0);
    BindCompute(srvs, uavs, constants, bytes);
    if (!dx->dispatchSignature) {
        D3D12_COMMAND_SIGNATURE_DESC desc{};
        D3D12_INDIRECT_ARGUMENT_DESC arg{};
        arg.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
        desc.ByteStride = sizeof(D3D12_DISPATCH_ARGUMENTS);
        desc.NumArgumentDescs = 1;
        desc.pArgumentDescs = &arg;
        CheckDX(dx->device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&dx->dispatchSignature)), "CreateCommandSignature");
    }
    auto object = UseResource(*arguments.resource, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    Commands()->ExecuteIndirect(dx->dispatchSignature.Get(), 1, object, 0, nullptr, 0);
}

void DX12Compute::BindCompute(std::initializer_list<DX12Buffer> srvs,
    std::initializer_list<DX12Buffer> uavs, void const* constants, UINT bytes) {
    if (!pso || srvs.size() > 2 || uavs.size() > 4) XX_THROW("Invalid compute pipeline bindings");
    auto list = Commands();
    dx->slot->keep.emplace_back(pso.Get());
    list->SetPipelineState(pso.Get());
    list->SetComputeRootSignature(dx->computeRoot.Get());
    if (bytes) list->SetComputeRootConstantBufferView(0, UploadConstants(constants, bytes).Address());
    UINT index = 1;
    for (auto& srv : srvs) {
        if (!srv) XX_THROW("Missing compute input");
        auto object = UseResource(*srv.resource, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->SetComputeRootShaderResourceView(index++, object->GetGPUVirtualAddress());
    }
    index = 3;
    for (auto& uav : uavs) {
        if (!uav || !(uav.resource->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
            XX_THROW("Missing compute output");
        auto object = UseResource(*uav.resource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetComputeRootUnorderedAccessView(index++, object->GetGPUVirtualAddress());
    }
}

void DX12Timestamps::Init(UINT n) {
    if (!n || n > UINT_MAX / 8) XX_THROW("Invalid timestamp count");
    D3D12_QUERY_HEAP_DESC desc{ D3D12_QUERY_HEAP_TYPE_TIMESTAMP, n };
    CheckDX(dx->device->CreateQueryHeap(&desc, IID_PPV_ARGS(&heap)), "CreateQueryHeap");
    readback = Allocate(BufferDesc(n * 8), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    count = n;
    pending = 0;
}
void DX12Timestamps::Write(UINT index) {
    if (index >= count) XX_THROW("Timestamp index out of bounds");
    Commands()->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index);
    dx->slot->keep.emplace_back(heap.Get());
}
void DX12Timestamps::Resolve() {
    Commands()->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, count, readback.Get(), 0);
    dx->slot->keep.emplace_back(heap.Get());
    dx->slot->keep.emplace_back(readback.Get());
    pending = dx->serial;
}
bool DX12Timestamps::TryRead(UINT64* ticks) const {
    if (!pending || Completed() < pending) return false;
    ReadRows(readback.Get(), ticks, 0, 0, count * 8, 1);
    return true;
}
UINT64 DX12Timestamps::Frequency() const {
    UINT64 frequency{};
    CheckDX(dx->queue->GetTimestampFrequency(&frequency), "GetTimestampFrequency");
    return frequency;
}

ID3D12Device* DX12GetDevice() { return dx ? dx->device.Get() : nullptr; }
IDXGIAdapter1* DX12GetAdapter() { return dx ? dx->adapter.Get() : nullptr; }
D3D_FEATURE_LEVEL DX12GetFeatureLevel() { return dx ? dx->level : D3D_FEATURE_LEVEL{}; }

namespace {
    void MakeBackBuffer() {
        for (UINT i = 0; i < frameCount; ++i) {
            auto& r = dx->output[i].resource;
            r = std::make_shared<DX12Resource>();
            CheckDX(dx->swapChain->GetBuffer(i, IID_PPV_ARGS(&r->object)), "Get swapchain buffer");
            r->desc = r->object->GetDesc();
            r->state = D3D12_RESOURCE_STATE_PRESENT;
        }
        dx->scene.Init(dx->backBufferWidth, dx->backBufferHeight, dx->format, true, 1, dx->clearColor);
        DX12BindBackBuffer();
        DX12Clear(dx->clearColor);
    }

    void ReleaseTargets() {
        DX12WaitIdle();
        DX12UnbindShaderResources();
        for (auto& slot : dx->slots) slot.keep.clear();
        dx->target = dx->scene = dx->depth = {};
        for (auto& output : dx->output) output = {};
    }

    void ReleaseOutputBuffers() {
        ReleaseTargets();
        dx->swapChain3.Reset();
        dx->swapChain.Reset();
    }

    bool MonitorSupportsHDR() {
        if (!dx->factory || !dx->hwnd) return false;
        auto monitor = MonitorFromWindow(dx->hwnd, MONITOR_DEFAULTTONEAREST);
        for (UINT adapterIndex = 0;; ++adapterIndex) {
            ComPtr<IDXGIAdapter1> adapter;
            auto hr = dx->factory->EnumAdapters1(adapterIndex, &adapter);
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
        desc.Width = static_cast<UINT>(dx->backBufferWidth);
        desc.Height = static_cast<UINT>(dx->backBufferHeight);
        desc.Format = useHDR ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = frameCount;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc.Flags = dx->tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        auto hr = dx->factory->CreateSwapChainForHwnd(dx->queue.Get(), dx->hwnd, &desc, nullptr, nullptr, &dx->swapChain);
        if (FAILED(hr) && desc.Flags) {
            dx->tearingSupported = false;
            desc.Flags = 0;
            hr = dx->factory->CreateSwapChainForHwnd(dx->queue.Get(), dx->hwnd, &desc, nullptr, nullptr, &dx->swapChain);
        }
        if (FAILED(hr)) return hr;

        // SystemWindow handles Alt+Enter itself; keep DXGI from also entering exclusive fullscreen.
        hr = dx->factory->MakeWindowAssociation(dx->hwnd, DXGI_MWA_NO_ALT_ENTER);
        if (FAILED(hr)) return hr;

        if (FAILED(dx->swapChain.As(&dx->swapChain3))) return E_NOINTERFACE;
        auto colorSpace = useHDR ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709
            : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
        UINT support{};
        hr = dx->swapChain3->CheckColorSpaceSupport(colorSpace, &support);
        if (FAILED(hr) || !(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) return E_INVALIDARG;
        hr = dx->swapChain3->SetColorSpace1(colorSpace);
        if (FAILED(hr)) return hr;
        dx->format = desc.Format;
        dx->colorSpace = colorSpace;
        return S_OK;
    }

    bool RecreateSwapChain() {
        auto hadOldOutput = static_cast<bool>(dx->swapChain);
        auto oldHDR = dx->hdrActive;
        auto oldStatus = dx->outputStatus;
        ReleaseOutputBuffers();
        dx->currentMonitor = MonitorFromWindow(dx->hwnd, MONITOR_DEFAULTTONEAREST);
        dx->hdrAvailable = MonitorSupportsHDR();
        auto requestHDR = dx->requestedMode == DX12OutputMode::HDR
            || (dx->requestedMode == DX12OutputMode::Auto && dx->hdrAvailable);
        auto hr = requestHDR && dx->hdrAvailable ? CreateSwapChain(true) : E_FAIL;
        if (SUCCEEDED(hr)) {
            dx->hdrActive = true;
            dx->outputStatus = "HDR scRGB";
        }
        else {
            ReleaseOutputBuffers();
            dx->hdrActive = false;
            hr = CreateSwapChain(false);
            if (FAILED(hr)) {
                ReleaseOutputBuffers();
                if (hadOldOutput) {
                    dx->hdrActive = oldHDR;
                    auto rollbackHr = CreateSwapChain(oldHDR);
                    if (SUCCEEDED(rollbackHr)) {
                        try {
                            MakeBackBuffer();
                            dx->outputStatus = std::format("{}; requested output failed, retained previous mode", oldStatus);
                            dx->outputDirty = false;
                            return true;
                        }
                        catch (...) {
                            ReleaseOutputBuffers();
                        }
                    }
                }
                dx->outputStatus = "Swapchain creation failed";
                dx->outputDirty = hadOldOutput;
                return false;
            }
            if (dx->requestedMode == DX12OutputMode::HDR) {
                dx->outputStatus = dx->hdrAvailable ? "HDR setup failed; using SDR" : "HDR unavailable; using SDR";
            }
            else if (dx->requestedMode == DX12OutputMode::Auto && !dx->hdrAvailable) {
                dx->outputStatus = "HDR display inactive; using SDR";
            }
            else {
                dx->outputStatus = "SDR";
            }
        }
        try {
            MakeBackBuffer();
        }
        catch (...) {
            ReleaseOutputBuffers();
            dx->outputStatus = "Output buffers unavailable";
            dx->outputDirty = hadOldOutput;
            return false;
        }
        dx->outputDirty = false;
        dx->nextOutputCheck = GetTickCount64() + 1000;
        return true;
    }

}

char const* DX12OutputModeName(DX12OutputMode mode) {
    switch (mode) {
    case DX12OutputMode::SDR: return "SDR";
    case DX12OutputMode::HDR: return "HDR";
    default: return "Auto";
    }
}

bool DX12Init(void* hwnd, int width, int height, DX12OutputConfig const& config) {
    if (!hwnd || width <= 0 || height <= 0) return false;
    DX12Shutdown();
    dx = new DX12State;
    dx->hwnd = static_cast<HWND>(hwnd);
    dx->backBufferWidth = width;
    dx->backBufferHeight = height;
    dx->requestedMode = config.mode;
    dx->vsync = config.vsync;
    dx->clearColor = config.clearColor;
    dx->paperWhiteNits = std::clamp(config.paperWhiteNits, 80.f, 1000.f);

    try {
        bool debugLayer = GetEnvironmentVariableW(L"XX12_DEBUG", nullptr, 0) != 0;
        if (debugLayer) {
            ComPtr<ID3D12Debug> debug;
            CheckDX(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "DX12 debug layer");
            debug->EnableDebugLayer();
        }
        CheckDX(CreateDXGIFactory2(0, IID_PPV_ARGS(&dx->factory)), "CreateDXGIFactory2");
        for (UINT i = 0;; ++i) {
            auto hr = dx->factory->EnumAdapters1(i, &dx->adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            CheckDX(hr, "EnumAdapters1");
            DXGI_ADAPTER_DESC1 adapter{};
            CheckDX(dx->adapter->GetDesc1(&adapter), "Get adapter description");
            if (adapter.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            if (SUCCEEDED(D3D12CreateDevice(dx->adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dx->device)))) break;
        }
        if (!dx->device) {
            DX12Shutdown();
            return false;
        }
        if (debugLayer) CheckDX(dx->device.As(&dx->diagnostics), "DX12 validation queue");
        D3D_FEATURE_LEVEL levels[]{ D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0,
            D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        D3D12_FEATURE_DATA_FEATURE_LEVELS info{ UINT(std::size(levels)), levels };
        CheckDX(dx->device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &info, sizeof(info)), "Feature level");
        dx->level = info.MaxSupportedFeatureLevel;
        D3D12_COMMAND_QUEUE_DESC queue{};
        CheckDX(dx->device->CreateCommandQueue(&queue, IID_PPV_ARGS(&dx->queue)), "CreateCommandQueue");
        dx->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!dx->event) XX_THROW("Cannot create DX12 event");
        CheckDX(dx->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&dx->fence)), "CreateFence");
        for (auto& slot : dx->slots)
            CheckDX(dx->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator)), "CreateCommandAllocator");
        CheckDX(dx->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, dx->slots[0].allocator.Get(),
            nullptr, IID_PPV_ARGS(&dx->list)), "CreateCommandList");
        CheckDX(dx->list->Close(), "Close initial command list");
        dx->viewStep = dx->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        dx->samplerStep = dx->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
        dx->rtv = MakeHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, false);
        dx->dsv = MakeHeap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false);
        ComPtr<IDXGIFactory5> factory5;
        if (SUCCEEDED(dx->factory.As(&factory5))) {
            BOOL tearing{};
            if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                &tearing, sizeof(tearing)))) {
                dx->tearingSupported = tearing != FALSE;
            }
        }

        if (!RecreateSwapChain()) {
            DX12Shutdown();
            return false;
        }

        auto& sampler = dx->compositorSampler;
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        dx->compositor.Init(R"(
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
})");
        DX12SetBlend({ 1, 0x0303, 0x8006 });
    }
    catch (...) {
        DX12Shutdown();
        throw;
    }
    return true;
}

void DX12Resize(int width, int height) {
    if (!dx || !dx->swapChain || width <= 0 || height <= 0) return;
    ReleaseTargets();
    auto flags = dx->tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    CheckDX(dx->swapChain->ResizeBuffers(0, UINT(width), UINT(height), dx->format, flags), "ResizeBuffers");
    dx->backBufferWidth = width;
    dx->backBufferHeight = height;
    MakeBackBuffer();
}

bool DX12SetOutputMode(DX12OutputMode mode) {
    if (!dx || !dx->swapChain) return false;
    if (mode != dx->requestedMode) {
        dx->requestedMode = mode;
        dx->outputDirty = true;
    }
    return true;
}

void DX12RefreshOutput() {
    if (!dx || !dx->swapChain || !dx->hwnd) return;
    auto now = GetTickCount64();
    if (now >= dx->nextOutputCheck) {
        auto monitor = MonitorFromWindow(dx->hwnd, MONITOR_DEFAULTTONEAREST);
        auto hdrAvailable = MonitorSupportsHDR();
        if (monitor != dx->currentMonitor || hdrAvailable != dx->hdrAvailable) {
            dx->currentMonitor = monitor;
            dx->hdrAvailable = hdrAvailable;
            dx->outputDirty = true;
        }
        dx->nextOutputCheck = now + 1000;
    }
    if (dx->outputDirty && !RecreateSwapChain()) {
        dx->outputStatus = "Output change failed";
        XX_LOG_ERROR(dx->outputStatus);
    }
}

DX12OutputInfo DX12GetOutputInfo() {
    if (!dx) return {};
    return { dx->requestedMode, dx->format, dx->colorSpace, dx->hdrActive, dx->hdrAvailable,
        dx->vsync, dx->tearingSupported, dx->paperWhiteNits, dx->outputStatus };
}

void DX12SetVSync(bool enabled) { dx->vsync = enabled; }
void DX12SetPaperWhite(float nits) { dx->paperWhiteNits = std::clamp(nits, 80.f, 1000.f); }


void DX12Compose() {
    auto output = DX12GetOutputTexture();
    if (!output) return;
    auto blend = dx->graphics.blend;
    DX12BindRenderTarget(output);
    DX12SetBlend({ 1, 0, 0x8006 });
    dx->compositor.Bind();
    float constants[]{ dx->paperWhiteNits / 80.f, dx->hdrActive ? 1.f : 0.f, 0, 0 };
    dx->compositor.SetConstants(0, constants, sizeof(constants));
    DX12BindTexture(0, dx->scene, dx->compositorSampler);
    dx->compositor.Draw(3);
    UseResource(*output.resource, D3D12_RESOURCE_STATE_PRESENT);
    DX12BindBackBuffer();
    DX12SetBlendDesc(blend);
}

void DX12Present() {
    if (!dx || !dx->swapChain) return;
    DX12Compose();
    Execute();
    auto flags = !dx->vsync && dx->tearingSupported ? DXGI_PRESENT_ALLOW_TEARING : 0;
    auto hr = dx->swapChain->Present(dx->vsync ? 1 : 0, flags);
    // Include presentation in the fence used by shutdown and ResizeBuffers.
    Retire();
    CheckDX(hr, "Present");
}

void DX12Shutdown() {
    if (!dx) return;
    try { DX12WaitIdle(); }
    catch (...) { XX_LOG_ERROR("DX12 shutdown failed to drain queue"); }
    delete dx;
    dx = nullptr;
}
}

#if defined(XX_ENABLE_MODERN_QUAD)
#include "xx_modern_quad.inl"
#endif
