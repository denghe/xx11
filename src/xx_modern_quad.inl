// Included by xx_dx12.cpp so both paths share its frame fences, resource state
// tracking, descriptor pages and upload allocator.
#include "xx_gamebase.h"
#include "xx_modern_quad.h"

namespace xx::quadDXIL {
#include "tinyMS.h"
#include "tinyPS.h"
#include "spriteMS.h"
#include "spritePS.h"
#include "clearCS.h"
#include "binCS.h"
#include "resolveVS.h"
#include "resolvePS1.h"
#include "resolvePS2.h"
#include "resolvePS3.h"
#include "resolvePS4.h"
#include "backgroundPS.h"
#include "sourcePS.h"

    template<size_t N>
    constexpr D3D12_SHADER_BYTECODE Code(unsigned char const (&bytes)[N]) { return { bytes, N }; }

    template<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type, class T>
    struct alignas(void*) Part {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type{ Type };
        T value{};
    };

    struct MeshPipeline {
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, ID3D12RootSignature*> root;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS, D3D12_SHADER_BYTECODE> ms;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, D3D12_SHADER_BYTECODE> ps;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, D3D12_BLEND_DESC> blend;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, D3D12_RASTERIZER_DESC> raster;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL, D3D12_DEPTH_STENCIL_DESC> depth;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, DXGI_FORMAT> depthFormat;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, D3D12_RT_FORMAT_ARRAY> targets;
        Part<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC, DXGI_SAMPLE_DESC> samples;
    };

    struct Material {
        XY anchor, scale;
        float radians, colorplus;
        UVRect rect;
        XY size;
        UINT view, sampler;
    };
    static_assert(sizeof(Material) == 48 && offsetof(Material, rect) == 24);
}

namespace xx {
struct ModernQuad::Impl {
    ComPtr<ID3D12Device2> device;
    ComPtr<ID3D12GraphicsCommandList6> list;
    ID3D12GraphicsCommandList* originalList{};
    ComPtr<ID3D12RootSignature> meshRoot, binRoot;
    ComPtr<ID3D12PipelineState> clear, bin, resolvePSOs[4];
    ComPtr<ID3D12CommandSignature> dispatchMesh;
    DX12Buffer lists;
    DX12Texture blendTable;
    struct Variant {
        GraphicsState state;
        bool textured;
        ComPtr<ID3D12PipelineState> pso;
    };
    std::vector<Variant> variants;

    Impl() {
        if (!dx) XX_THROW("Initialize DX12 before ModernQuad");
        D3D12_FEATURE_DATA_SHADER_MODEL model{ D3D_SHADER_MODEL_6_6 };
        D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS1 wave{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS4 native{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS7 mesh{};
        auto check = [](D3D12_FEATURE feature, auto& caps) {
            CheckDX(dx->device->CheckFeatureSupport(feature, &caps, sizeof(caps)), "ModernQuad feature check");
        };
        check(D3D12_FEATURE_SHADER_MODEL, model);
        check(D3D12_FEATURE_D3D12_OPTIONS, options);
        check(D3D12_FEATURE_D3D12_OPTIONS1, wave);
        check(D3D12_FEATURE_D3D12_OPTIONS4, native);
        check(D3D12_FEATURE_D3D12_OPTIONS7, mesh);
        if (model.HighestShaderModel < D3D_SHADER_MODEL_6_6 || !wave.WaveOps || wave.WaveLaneCountMin < 32
            || !native.Native16BitShaderOpsSupported || mesh.MeshShaderTier < D3D12_MESH_SHADER_TIER_1
            || options.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_3)
            XX_THROW("ModernQuad needs SM 6.6, waves >= 32, native 16-bit, mesh tier 1 and resource binding tier 3");
        CheckDX(dx->device.As(&device), "ModernQuad ID3D12Device2");
        CheckDX(dx->list.As(&list), "ModernQuad ID3D12GraphicsCommandList6");
        originalList = dx->list.Get();
        std::vector<D3D12_ROOT_PARAMETER> params(3);
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 8;
        params[1].ParameterType = params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[2].Descriptor.ShaderRegister = 1;
        meshRoot = RootSignature(params, false, D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED
            | D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED);
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[2].Descriptor.ShaderRegister = 0;
        D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1 };
        D3D12_ROOT_PARAMETER table{};
        table.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        table.DescriptorTable = { 1, &range };
        params.push_back(table);
        binRoot = RootSignature(params, false);
    }

    ID3D12PipelineState* MeshState(bool textured) {
        auto state = dx->graphics;
        if (!state.depth) state.depthFormat = DXGI_FORMAT_UNKNOWN;
        for (auto& v : variants)
            if (v.textured == textured && v.state == state) return v.pso.Get();
        quadDXIL::MeshPipeline p;
        p.root.value = meshRoot.Get();
        p.ms.value = textured ? quadDXIL::Code(quadDXIL::spriteMS) : quadDXIL::Code(quadDXIL::tinyMS);
        p.ps.value = textured ? quadDXIL::Code(quadDXIL::spritePS) : quadDXIL::Code(quadDXIL::tinyPS);
        p.blend.value.RenderTarget[0] = state.blend;
        p.raster.value.FillMode = D3D12_FILL_MODE_SOLID;
        p.raster.value.CullMode = state.cull;
        p.raster.value.FrontCounterClockwise = state.frontCCW;
        p.raster.value.DepthClipEnable = TRUE;
        p.raster.value.MultisampleEnable = state.multisample;
        p.depth.value.DepthEnable = state.depth;
        p.depth.value.DepthWriteMask = state.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        p.depth.value.DepthFunc = state.comparison;
        p.depthFormat.value = state.depthFormat;
        p.samples.value = { state.samples, 0 };
        p.targets.value.NumRenderTargets = 1;
        p.targets.value.RTFormats[0] = state.format;
        D3D12_PIPELINE_STATE_STREAM_DESC stream{ sizeof(p), &p };
        Variant v{ state, textured };
        CheckDX(device->CreatePipelineState(&stream, IID_PPV_ARGS(&v.pso)), "ModernQuad mesh PSO");
        return variants.emplace_back(std::move(v)).pso.Get();
    }

    D3D12_GPU_VIRTUAL_ADDRESS Materials(std::span<QuadMaterial const> materials) {
        // Reserve enough room before writing any indices. Changing heaps in
        // the middle would invalidate the earlier entries of the same table.
        auto& page = BindHeaps(UINT(materials.size()));
        if (materials.empty()) return 0;
        auto table = ReserveUpload(UINT(materials.size() * sizeof(quadDXIL::Material)));
        auto dst = table.Data();
        for (auto& m : materials) {
            if (!m.texture || !m.texture->texture || m.texture->texture.resource == dx->target.resource)
                XX_THROW("Missing Quad texture or sampling from the active target");
            auto desc = m.texture->texture.GetDesc();
            if (desc.SampleDesc.Count != 1) XX_THROW("Resolve MSAA textures before sampling");
            TextureBinding binding{ m.texture->texture, m.texture->sampler, desc.Format };
            auto view = TextureView(page, binding).ptr - page.views->GetGPUDescriptorHandleForHeapStart().ptr;
            auto sampler = SamplerView(page, binding).ptr - page.samplers->GetGPUDescriptorHandleForHeapStart().ptr;
            quadDXIL::Material item{ m.anchor, m.scale, m.radians, m.colorplus, m.rect,
                { float(desc.Width), float(desc.Height) }, UINT(view / dx->viewStep), UINT(sampler / dx->samplerStep) };
            memcpy(dst, &item, sizeof(item));
            dst += sizeof(item);
        }
        return table.Address();
    }

    void Mesh(D3D12_GPU_VIRTUAL_ADDRESS input, UINT count, XY offset, std::span<QuadMaterial const> materials = {},
              UINT side = 2, ID3D12Resource* indirectCount = nullptr) {
        BindTarget();
        auto table = Materials(materials);
        auto pso = MeshState(!materials.empty());
        dx->slot->keep.emplace_back(pso);
        dx->slot->keep.emplace_back(meshRoot.Get());
        list->SetPipelineState(pso);
        list->SetGraphicsRootSignature(meshRoot.Get());
        list->SetGraphicsRootShaderResourceView(1, input);
        if (table) list->SetGraphicsRootShaderResourceView(2, table);
        auto& g = *GameBase::instance;
        struct View { XY cxy, offset; UINT count, first, materials, side; };
        View view{ { 2.f / g.windowSize.x, 2.f / g.windowSize.y * g.flipY }, offset, count, 0, UINT(materials.size()), side };
        constexpr UINT groupSize = 32, chunk = 65535 * groupSize;
        for (; view.first < count; view.first += chunk) {
            list->SetGraphicsRoot32BitConstants(0, 8, &view, 0);
            UINT groups = (std::min(count - view.first, chunk) + groupSize - 1) / groupSize;
            if (indirectCount) {
                D3D12_DISPATCH_MESH_ARGUMENTS args{ groups, 1, 1 };
                auto slice = ReserveUpload(sizeof(args));
                memcpy(slice.Data(), &args, sizeof(args));
                list->ExecuteIndirect(dispatchMesh.Get(), 1, slice.page->buffer.Get(), slice.offset, indirectCount, 0);
                continue;
            }
            list->DispatchMesh(groups, 1, 1);
            ++g.drawCall;
        }
        if (!indirectCount) g.drawVerts += count * 6;
    }

    void InitBins() {
        D3D12_INDIRECT_ARGUMENT_DESC arg{ D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH };
        D3D12_COMMAND_SIGNATURE_DESC signature{ sizeof(D3D12_DISPATCH_MESH_ARGUMENTS), 1, &arg };
        CheckDX(device->CreateCommandSignature(&signature, nullptr, IID_PPV_ARGS(&dispatchMesh)), "Conditional mesh dispatch");
        D3D12_COMPUTE_PIPELINE_STATE_DESC cs{};
        cs.pRootSignature = binRoot.Get();
        cs.CS = quadDXIL::Code(quadDXIL::clearCS);
        CheckDX(device->CreateComputePipelineState(&cs, IID_PPV_ARGS(&clear)), "Clear Quad lists");
        cs.CS = quadDXIL::Code(quadDXIL::binCS);
        CheckDX(device->CreateComputePipelineState(&cs, IID_PPV_ARGS(&bin)), "Bin Quad lists");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = binRoot.Get();
        desc.VS = quadDXIL::Code(quadDXIL::resolveVS);
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.SampleDesc.Count = 1;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        constexpr D3D12_SHADER_BYTECODE shaders[]{
            quadDXIL::Code(quadDXIL::resolvePS1), quadDXIL::Code(quadDXIL::resolvePS2),
            quadDXIL::Code(quadDXIL::resolvePS3), quadDXIL::Code(quadDXIL::resolvePS4)
        };
        for (UINT i = 0; i < std::size(shaders); ++i) {
            desc.PS = shaders[i];
            CheckDX(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&resolvePSOs[i])), "Resolve Quad lists");
        }

        blendTable.Init(4096, 2048, desc.RTVFormats[0], true);
        auto rtv = TargetView(blendTable);
        dx->targetDirty = true;
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        D3D12_VIEWPORT viewport{ 0, 0, 4096, 2048, 0, 1 };
        D3D12_RECT rect{ 0, 0, 4096, 2048 };
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &rect);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->SetGraphicsRootSignature(binRoot.Get());
        auto draw = [&](D3D12_SHADER_BYTECODE pixel) {
            desc.PS = pixel;
            ComPtr<ID3D12PipelineState> pso;
            CheckDX(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)), "Quad blend table");
            dx->slot->keep.emplace_back(pso.Get());
            list->SetPipelineState(pso.Get());
            list->DrawInstanced(3, 1, 0, 0);
        };
        draw(quadDXIL::Code(quadDXIL::backgroundPS));
        desc.BlendState.RenderTarget[0] = dx->graphics.blend;
        draw(quadDXIL::Code(quadDXIL::sourcePS));
    }

    void Compute(D3D12_GPU_VIRTUAL_ADDRESS input, UINT count, XY offset, UINT side) {
        auto& g = *GameBase::instance;
        auto& v = dx->viewport;
        auto& s = dx->graphics;
        auto& b = s.blend;
        auto target = dx->target.GetDesc();
        UINT width = UINT(target.Width), height = target.Height;
        if (s.format != DXGI_FORMAT_R8G8B8A8_UNORM || s.samples != 1 || s.depth || dx->scissorEnabled
            || s.cull != D3D12_CULL_MODE_NONE || g.flipY != 1 || (width | height) % 2
            || v.TopLeftX || v.TopLeftY || v.Width != width || v.Height != height
            || g.windowSize.x != width || g.windowSize.y != height
            || !b.BlendEnable || b.SrcBlend != D3D12_BLEND_ONE || b.DestBlend != D3D12_BLEND_INV_SRC_ALPHA
            || b.BlendOp != D3D12_BLEND_OP_ADD || b.SrcBlendAlpha != b.SrcBlend || b.DestBlendAlpha != b.DestBlend
            || b.BlendOpAlpha != b.BlendOp || b.RenderTargetWriteMask != D3D12_COLOR_WRITE_ENABLE_ALL
            || std::abs(offset.x) > 65536 || std::abs(offset.y) > 65536
            || std::trunc(offset.x) != offset.x || std::trunc(offset.y) != offset.y)
            XX_THROW("Compute Quad requires even 1:1 RGBA8, PMA, integer offset, no scissor/depth/MSAA/culling");
        if (!count) {
            DX12Clear({});
            return;
        }
        UINT blocks = ((width + 6) / 4) * ((height + 6) / 4);
        UINT nodes = (1 + (width + 3) * (height + 3) + blocks) * 4;
        UINT64 required = (nodes + UINT64(count) * 8 + 15) & ~UINT64(15);
        if (required > UINT_MAX) XX_THROW("Quad lists exceed address space");
        if (!lists || lists.resource->desc.Width < required) lists.Init(UINT(required), true);
        if (!blendTable) InitBins();
        auto& resolve = resolvePSOs[side - 1];
        auto scratch = UseResource(*lists.resource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)->GetGPUVirtualAddress();
        dx->slot->keep.emplace_back(binRoot.Get());
        dx->slot->keep.emplace_back(dispatchMesh.Get());
        dx->slot->keep.emplace_back(clear.Get());
        dx->slot->keep.emplace_back(bin.Get());
        dx->slot->keep.emplace_back(resolve.Get());
        list->SetComputeRootSignature(binRoot.Get());
        list->SetComputeRootShaderResourceView(1, input);
        list->SetComputeRootUnorderedAccessView(2, scratch);
        struct Grid { UINT width, height; int x, y; UINT count, nodes, bytes, groupsX; };
        Grid grid{ width, height, int(offset.x), int(offset.y), count, nodes, UINT(required) };
        auto dispatch = [&](ID3D12PipelineState* pso, UINT threads) {
            UINT groups = (threads + 255) / 256;
            grid.groupsX = std::min(groups, 65535u);
            list->SetPipelineState(pso);
            list->SetComputeRoot32BitConstants(0, 8, &grid, 0);
            list->Dispatch(grid.groupsX, (groups + grid.groupsX - 1) / grid.groupsX, 1);
        };
        dispatch(clear.Get(), grid.bytes / 16);
        UseResource(*lists.resource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        dispatch(bin.Get(), count);
        auto indirect = UseResource(*lists.resource,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        BindTarget();
        auto table = TextureView(BindHeaps(1), {blendTable, {}, DXGI_FORMAT_R8G8B8A8_UNORM});
        list->SetPipelineState(resolve.Get());
        list->SetGraphicsRootSignature(binRoot.Get());
        list->SetGraphicsRoot32BitConstants(0, 8, &grid, 0);
        list->SetGraphicsRootShaderResourceView(1, scratch);
        list->SetGraphicsRootDescriptorTable(3, table);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        ++g.drawCall;
        g.drawVerts += 3;
        Mesh(input, count, offset, {}, side, indirect);
    }

    void Begin(UINT side = 2) const {
        if (!side || side > 4) XX_THROW("TinyQuad side must be in 1..4");
        if (!dx || dx->list.Get() != originalList || !GameBase::instance || !dx->target)
            XX_THROW("ModernQuad needs its original DX12 device and an active game target");
        GameBase::instance->ShaderEnd();
    }

    bool BeginTiny(size_t count, TinyPath path, XY offset, UINT side) {
        if (!count && path == TinyPath::Mesh) return false;
        Begin(side);
        if (count) return true;
        Compute(0, 0, offset, side);
        return false;
    }

    template<class T>
    D3D12_GPU_VIRTUAL_ADDRESS Upload(std::span<T const> data) {
        if (data.size_bytes() > UINT_MAX) XX_THROW("ModernQuad input exceeds 4 GB");
        auto slice = ReserveUpload(UINT(data.size_bytes()));
        memcpy(slice.Data(), data.data(), data.size_bytes());
        return slice.Address();
    }

    void Tiny(D3D12_GPU_VIRTUAL_ADDRESS input, UINT count, TinyPath path, XY offset, UINT side) {
        if (path == TinyPath::Compute) Compute(input, count, offset, side);
        else Mesh(input, count, offset, {}, side);
    }
};

ModernQuad::ModernQuad() = default;
ModernQuad::~ModernQuad() = default;
void ModernQuad::Init() { impl = std::make_unique<Impl>(); }

void ModernQuad::Draw(std::span<TinyQuad const> data, TinyPath path, XY offset, UINT side) {
    if (!impl) XX_THROW("Call ModernQuad::Init first");
    if (!impl->BeginTiny(data.size(), path, offset, side)) return;
    impl->Tiny(impl->Upload(data), UINT(data.size()), path, offset, side);
}

void ModernQuad::Draw(DX12Buffer const& data, UINT count, TinyPath path, XY offset, UINT side) {
    if (!impl || count > UINT_MAX / sizeof(TinyQuad)) XX_THROW("Invalid ModernQuad draw");
    if (!impl->BeginTiny(count, path, offset, side)) return;
    CheckBuffer(data, count * sizeof(TinyQuad), 0);
    auto buffer = UseResource(*data.resource, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    impl->Tiny(buffer->GetGPUVirtualAddress(), count, path, offset, side);
}

void ModernQuad::DrawGenerated(UINT count, TinyPath path,
                              std::function<void(std::span<TinyQuad>)> const& fill, XY offset, UINT side) {
    if (!impl || (count && !fill) || count > UINT_MAX / sizeof(TinyQuad)) XX_THROW("Invalid ModernQuad generator");
    if (!impl->BeginTiny(count, path, offset, side)) return;
    auto slice = ReserveUpload(count * sizeof(TinyQuad));
    fill({ reinterpret_cast<TinyQuad*>(slice.Data()), count });
    impl->Tiny(slice.Address(), count, path, offset, side);
}

void ModernQuad::Draw(std::span<QuadSprite const> data, std::span<QuadMaterial const> materials, XY offset) {
    if (data.empty()) return;
    if (!impl || materials.empty() || materials.size() > 2048) XX_THROW("Invalid ModernQuad material draw");
    impl->Begin();
    impl->Mesh(impl->Upload(data), UINT(data.size()), offset, materials);
}

void ModernQuad::Draw(DX12Buffer const& sprites, UINT count, std::span<QuadMaterial const> materials, XY offset) {
    if (!count) return;
    if (!impl || count > UINT_MAX / sizeof(QuadSprite) || materials.empty() || materials.size() > 2048)
        XX_THROW("Invalid ModernQuad material draw");
    CheckBuffer(sprites, count * sizeof(QuadSprite), 0);
    impl->Begin();
    auto buffer = UseResource(*sprites.resource, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    impl->Mesh(buffer->GetGPUVirtualAddress(), count, offset, materials);
}
}
