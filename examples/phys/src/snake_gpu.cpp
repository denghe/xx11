#include "pch.h"
#include "snake_gpu.h"
#include "snake_motion.h"
#include <algorithm>
#include <bit>
#if XX_DX_VERSION == 11
#include <cstring>
#endif
#include <stdexcept>

namespace snake {
static_assert(sizeof(GpuHead) == 16);
static_assert(sizeof(GpuInput) == 48);
namespace {
#if XX_DX_VERSION == 11
    // D3D11's minimum per-resource size guarantee. Bound the element count
    // before narrowing spans to UINT or rounding capacities up.
    constexpr UINT bufferBytes = D3D11_REQ_RESOURCE_SIZE_IN_MEGABYTES_EXPRESSION_A_TERM * 1024u * 1024u;
#else
    // Keep the 128 MiB per-buffer budget before narrowing spans or rounding capacities up.
    constexpr UINT bufferBytes = 128u * 1024u * 1024u;
#endif
    constexpr UINT poseCapacityLimit = bufferBytes / (GpuSolver::MaxParts * sizeof(GpuHead));
#if XX_DX_VERSION == 11
    static_assert(poseCapacityLimit <= D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION * 64u);

    void Check(HRESULT hr, char const* operation) {
        if (FAILED(hr)) throw std::runtime_error(std::format("Snake GPU {} failed: 0x{:08X}", operation, uint32_t(hr)));
    }
#else
    static_assert(poseCapacityLimit <= D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION * 64u);
#endif

    constexpr std::string_view computeSource = R"(
struct Input {
    uint headOffset, headCount, partCount, operation;
    float scale, minimum, maximum, pad;
    float2 center; float2 padding;
};
StructuredBuffer<Input> inputs : register(t0);
StructuredBuffer<float4> heads : register(t1);
// Part-major storage coalesces neighboring snake threads' body accesses.
RWStructuredBuffer<float4> poses : register(u0);
cbuffer DispatchInfo : register(b0) { uint snakeCount, stateStride; uint2 dispatchPadding; };
static const float pi = 3.14159265358979323846;
static const float tau = 6.28318530717958647692;
float wrap(float a) { return a - tau * floor((a + pi) / tau); }
float constrained(float a, float minimum, float maximum) {
    a = wrap(a);
    if (a >= minimum && a <= maximum) return a;
    return abs(wrap(a - minimum)) <= abs(wrap(a - maximum)) ? minimum : maximum;
}
float2 forward(float angle) {
    float s,c; sincos(angle,s,c); return float2(c,s);
}
void poseChildren(uint snake, Input input) {
    float offset = 56.0 * input.scale;
    float4 parent = poses[snake];
    for (uint part = 1; part < input.partCount; ++part) {
        uint index = part * stateStride + snake;
        float4 child = poses[index];
        float2 socket = parent.xy - forward(parent.z) * offset;
        float2 rear = child.xy - forward(child.z) * offset;
        float2 delta = socket - rear;
        float desired = dot(delta,delta) > 1.0e-24 ? atan2(delta.y,delta.x) : child.z;
        child.z = wrap(parent.z + constrained(desired - parent.z, input.minimum, input.maximum));
        child.xy = socket - forward(child.z) * offset;
        poses[index] = child;
        parent = child;
    }
}
[numthreads(64,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint snake = id.x;
    if (snake >= snakeCount) return;
    Input input = inputs[snake];
    if (input.operation == 2) return;
    uint first = 0;
    if (input.operation == 1) {
        float4 parent = heads[input.headOffset];
        parent.z = wrap(parent.z);
        poses[snake] = parent;
        float offset = 56.0 * input.scale;
        for (uint part = 1; part < input.partCount; ++part) {
            float4 child = 0;
            child.z = wrap(parent.z + constrained(0, input.minimum, input.maximum));
            child.xy = parent.xy - (forward(parent.z) + forward(child.z)) * offset;
            poses[part * stateStride + snake] = child;
            parent = child;
        }
        first = 1;
    }
    if (input.headCount == 0) poseChildren(snake, input);
    for (uint sample = first; sample < input.headCount; ++sample) {
        float4 head = heads[input.headOffset + sample];
        head.z = wrap(head.z);
        poses[snake] = head;
        poseChildren(snake, input);
    }
})";

    constexpr std::string_view vertexSource = R"(
struct Input {
    uint headOffset, headCount, partCount, operation;
    float scale, minimum, maximum, pad;
    float2 center; float2 padding;
};
StructuredBuffer<float4> poses : register(t1);
StructuredBuffer<Input> inputs : register(t2);
// Immutable local edges (position, length, angle), including the closing edge.
StructuredBuffer<float4> outlineEdges : register(t3);
// Circle/dot corners: world-scaled offset followed by screen-pixel offset.
StructuredBuffer<float4> markerCorners : register(t4);
cbuffer View : register(b0) {
    float2 cxy, origin;
    float worldScale; uint stateStride, maxParts, drawPass;
    float4 rectangles[4];
    float4 anchors[4];
    float4 trackColors[8];
};
Texture2D atlas : register(t0);
static const float pi = 3.14159265358979323846;
static const float2 corners[6] = {
    float2(0,0),float2(0,1),float2(1,0),float2(1,0),float2(0,1),float2(1,1)
};
static const float2 indexedCorners[4] = {
    float2(0,0),float2(0,1),float2(1,0),float2(1,1)
};
struct O { float4 position : SV_POSITION; float2 uv : TEXCOORD0; nointerpolation float4 color : COLOR0; };
float2 forward(float a) { float s,c; sincos(a,s,c); return float2(c,s); }
float2 screen(float2 local, Input input) { return origin + (input.center + local) * worldScale; }
O main(uint vertex : SV_VertexID, uint snake : SV_InstanceID) {
    O o;
    o.position = float4(2,2,0,1); o.uv = 0; o.color = 0;
    Input input = inputs[snake];
    uint quad = drawPass == 1 ? vertex / 4 : vertex / 6;
    uint cornerIndex = vertex % 4;
    float2 corner = drawPass == 1 ? indexedCorners[cornerIndex] : corners[vertex % 6];
    float2 position, size, anchor;
    float angle;
    uint kind;
    o.color = 1;
    if (drawPass == 2) {
        float4 edge = outlineEdges[quad];
        kind = 3;
        position = screen(0, input) + edge.xy * worldScale;
        size = float2(edge.z * worldScale, 1);
        anchor = float2(0,.5);
        angle = edge.w;
        o.color = trackColors[snake % 8];
    } else if (drawPass == 0) {
        if (quad >= input.partCount) return o;
        uint part = input.partCount - 1 - quad;
        float4 pose = poses[part * stateStride + snake];
        kind = part == 0 ? 0 : part + 1 == input.partCount ? 2 : 1;
        position = screen(pose.xy, input);
        size = rectangles[kind].zw * (input.scale * worldScale);
        angle = pose.z;
        anchor = anchors[kind].xy;
    } else {
        if (quad >= 17 * (input.partCount - 1) + 34) return o;
        uint part, edge;
        bool arc = quad >= 17 && quad < 51;
        if (quad < 17) { part = 0; edge = quad; }
        else if (arc) { part = 0; edge = quad - 17; }
        else { part = 1 + (quad - 51) / 17; edge = (quad - 51) % 17; }
        float4 pose = poses[part * stateStride + snake];
        float2 socket = screen(pose.xy - forward(pose.z) * (56 * input.scale), input);
        kind = 3;
        o.color = float4(96,165,255,255) / 255.0;
        if (!arc) {
            // Identical 16-edge circles and centered red squares, without
            // per-vertex endpoint trig, length, atan2 and rotation trig.
            float4 geometry = markerCorners[edge * 4 + cornerIndex];
            float2 p = socket + geometry.xy * worldScale + geometry.zw;
            o.position = float4(p * cxy,0,1);
            if (edge == 16) o.color = float4(255,114,127,255) / 255.0;
            uint w,h; atlas.GetDimensions(w,h);
            float4 rect = rectangles[kind];
            o.uv = float2(rect.x+corner.x*rect.z,rect.y+rect.w-corner.y*rect.w)/float2(w,h);
            return o;
        } else {
            float2 from, to;
            float minimum = input.minimum + pi, maximum = input.maximum + pi;
            float radius = 48 * input.scale * worldScale;
            if (edge < 32) {
                from = socket + forward(pose.z + minimum + (maximum-minimum) * (edge / 32.0)) * radius;
                to = socket + forward(pose.z + minimum + (maximum-minimum) * ((edge+1) / 32.0)) * radius;
            } else {
                from = socket;
                to = socket + forward(pose.z + (edge == 32 ? minimum : maximum)) * radius;
            }
            float2 delta = to - from;
            position = from; size = float2(length(delta),1);
            anchor = float2(0,.5); angle = atan2(delta.y,delta.x);
        }
    }
    float2 delta = (corner - anchor) * size;
    float s,c; sincos(angle,s,c);
    float2 p = position + float2(delta.x*c-delta.y*s, delta.x*s+delta.y*c);
    o.position = float4(p * cxy,0,1);
    uint w,h; atlas.GetDimensions(w,h);
    float4 rect = rectangles[kind];
    o.uv = float2(rect.x+corner.x*rect.z,rect.y+rect.w-corner.y*rect.w)/float2(w,h);
    return o;
})";

    constexpr std::string_view pixelSource = R"(
Texture2D atlas : register(t0);
SamplerState sampler0 : register(s0);
struct I { float4 position : SV_POSITION; float2 uv : TEXCOORD0; nointerpolation float4 color : COLOR0; };
float4 main(I i) : SV_TARGET {
    float4 color = i.color * atlas.Sample(sampler0,i.uv);
    return float4(color.rgb + 0.00001,color.a);
})";
}

void GpuSolver::Upload::Set(void const* data, size_t count, UINT elementStride) {
    if (!count) return;
    auto limit = bufferBytes / elementStride;
    if (count > limit) throw std::length_error("Snake GPU upload exceeds buffer size");
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    auto context = xx::DX11GetContext();
#endif
    if (!buffer || count > capacity || elementStride != stride) {
        auto nextCapacity = std::min(limit, std::max(UINT(count), capacity ? capacity * 2 : 64u));
#if XX_DX_VERSION == 11
        ComPtr<ID3D11Buffer> nextBuffer;
        ComPtr<ID3D11ShaderResourceView> nextView;
        D3D11_BUFFER_DESC description{};
        description.ByteWidth = nextCapacity * elementStride;
        description.Usage = D3D11_USAGE_DYNAMIC;
        description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        description.StructureByteStride = elementStride;
        Check(device->CreateBuffer(&description, nullptr, &nextBuffer), "create upload buffer");
        D3D11_SHADER_RESOURCE_VIEW_DESC resource{};
        resource.Format = DXGI_FORMAT_UNKNOWN;
        resource.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        resource.Buffer.NumElements = nextCapacity;
        Check(device->CreateShaderResourceView(nextBuffer.Get(), &resource, &nextView), "create upload view");
        buffer = std::move(nextBuffer);
        view = std::move(nextView);
#else
        buffer.Init(nextCapacity * elementStride);
#endif
        capacity = nextCapacity;
        stride = elementStride;
    }
#if XX_DX_VERSION == 11
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "map upload");
    std::memcpy(mapped.pData, data, count * stride);
    context->Unmap(buffer.Get(), 0);
#else
    buffer.Upload(data, UINT(count) * stride);
#endif
}

void GpuSolver::EnsureState(uint32_t count, bool preserve) {
    if (count <= stateStride) return;
    auto nextStride = std::min(poseCapacityLimit, std::bit_ceil(std::max(64u, count)));
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    ComPtr<ID3D11Buffer> nextState;
    ComPtr<ID3D11ShaderResourceView> nextView;
    ComPtr<ID3D11UnorderedAccessView> nextWrite;
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = nextStride * MaxParts * sizeof(GpuHead);
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(GpuHead);
    Check(device->CreateBuffer(&description, nullptr, &nextState), "create pose buffer");
    Check(device->CreateShaderResourceView(nextState.Get(), nullptr, &nextView), "create pose read view");
    Check(device->CreateUnorderedAccessView(nextState.Get(), nullptr, &nextWrite), "create pose write view");
#else
    xx::DX12Buffer nextState;
    nextState.Init(nextStride * MaxParts * UINT(sizeof(GpuHead)), true);
#endif

    // Each part occupies one row. A stride change moves the start of every
    // row, so preserve its active prefix with byte-addressed GPU copies.
    if (preserve && activeCount) {
#if XX_DX_VERSION == 11
        auto context = xx::DX11GetContext();
#endif
        constexpr UINT bytes = sizeof(GpuHead);
        for (UINT part = 0; part < MaxParts; ++part) {
            auto start = part * stateStride * bytes;
#if XX_DX_VERSION == 11
            D3D11_BOX source{start, 0, 0, start + activeCount * bytes, 1, 1};
            context->CopySubresourceRegion(nextState.Get(), 0, part * nextStride * bytes, 0, 0,
                state.Get(), 0, &source);
#else
            nextState.CopyFrom(state, activeCount * bytes, part * nextStride * bytes, start);
#endif
        }
    }
    state = std::move(nextState);
#if XX_DX_VERSION == 11
    stateView = std::move(nextView);
    stateWrite = std::move(nextWrite);
#endif
    stateStride = nextStride;
}

void GpuSolver::Init() {
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    if (!device || device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
#else
    auto device = xx::DX12GetDevice();
    if (!device || xx::DX12GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
#endif
        throw std::runtime_error("Snake GPU requires Direct3D feature level 11.0");
#if XX_DX_VERSION == 11
    Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
    auto hr = D3DCompile(computeSource.data(), computeSource.size(), "snake_compute", nullptr, nullptr,
        "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        auto detail = errors ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()) : "no diagnostics";
        throw std::runtime_error("Snake GPU compile: " + detail);
    }
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &solver), "create compute shader");
#else
    solver.Init(computeSource);
#endif
    InitBounds();
#if XX_DX_VERSION == 11
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = 16;
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    Check(device->CreateBuffer(&description, nullptr, &dispatchConstants), "create dispatch constants");
#endif
    drawing.Init(vertexSource, pixelSource);
    // Every track is a translation of the same path. Upload its 240 edges once;
    // camera changes and track reflow only change view/instance data.
    std::vector<GpuHead> edges;
    for (auto const& edge : Track::DrawPath().points)
        edges.push_back({edge.pos.x, edge.pos.y, edge.distance, edge.radians});
    outlineEdgeCount = UINT(edges.size());
#if XX_DX_VERSION == 11
    description = {};
    description.ByteWidth = outlineEdgeCount * sizeof(GpuHead);
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(GpuHead);
    D3D11_SUBRESOURCE_DATA initial{edges.data()};
    Check(device->CreateBuffer(&description, &initial, &outlineEdges), "create immutable outline edges");
    Check(device->CreateShaderResourceView(outlineEdges.Get(), nullptr, &outlineView), "create outline view");
#else
    auto edgeBytes = outlineEdgeCount * UINT(sizeof(GpuHead));
    outlineEdges.Init(edgeBytes);
    outlineEdges.Upload(edges.data(), edgeBytes);
#endif

    std::array<GpuHead, 17 * 4> markerGeometry{};
    constexpr xx::XY corners[4]{{0,0}, {0,1}, {1,0}, {1,1}};
    for (size_t edge = 0; edge < 16; ++edge) {
        auto from = xx::XY{std::cos(float(Tau) * (float(edge) / 16)), std::sin(float(Tau) * (float(edge) / 16))} * 5.5f;
        auto to = xx::XY{std::cos(float(Tau) * (float(edge + 1) / 16)), std::sin(float(Tau) * (float(edge + 1) / 16))} * 5.5f;
        auto delta = to - from;
        auto angle = std::atan2(delta.y, delta.x);
        auto sine = std::sin(angle), cosine = std::cos(angle);
        for (size_t corner = 0; corner < 4; ++corner) {
            auto c = corners[corner];
            auto offset = from + delta * c.x;
            auto normal = xx::XY{-sine,cosine} * (c.y - .5f);
            markerGeometry[edge * 4 + corner] = {offset.x, offset.y, normal.x, normal.y};
        }
    }
    for (size_t corner = 0; corner < 4; ++corner) {
        auto offset = (corners[corner] - xx::XY{.5f,.5f}) * 4;
        markerGeometry[16 * 4 + corner] = {offset.x, offset.y, 0, 0};
    }
#if XX_DX_VERSION == 11
    description.ByteWidth = sizeof(markerGeometry);
    initial.pSysMem = markerGeometry.data();
    Check(device->CreateBuffer(&description, &initial, &markerCorners), "create immutable marker corners");
    Check(device->CreateShaderResourceView(markerCorners.Get(), nullptr, &markerCornerView), "create marker corner view");
#else
    markerCorners.Init(sizeof(markerGeometry));
    markerCorners.Upload(markerGeometry.data(), sizeof(markerGeometry));
#endif
    // Indexed quads share their diagonal corners; at most 7004 vertices/snake.
    constexpr uint16_t maxMarkerQuads = 17 * (MaxParts - 1) + 34;
    static_assert(maxMarkerQuads * 4 <= UINT16_MAX);
    std::vector<uint16_t> indices;
    indices.reserve(maxMarkerQuads * 6);
    for (uint16_t quad = 0; quad < maxMarkerQuads; ++quad)
        for (uint16_t corner : {0, 1, 2, 2, 1, 3}) indices.push_back(quad * 4 + corner);
    drawing.UpdateIndices(indices.data(), UINT(indices.size()));
}

void GpuSolver::DrawInfo::Add(uint32_t parts) {
    if (parts < 2 || parts > MaxParts) throw std::invalid_argument("Invalid snake GPU part count");
    ++count;
    maxParts = std::max(maxParts, parts);
}

void GpuSolver::Dispatch(std::span<GpuInput const> inputs, std::span<GpuHead const> heads,
    std::function<void()> const& beforeDispatch) {
    if (inputs.empty()) {
        activeCount = 0;
        prepared = false;
        return;
    }
    if (inputs.size() > poseCapacityLimit) throw std::length_error("Snake GPU pose buffer exceeds size limit");
    DrawInfo info;
    for (auto const& input : inputs) {
        info.Add(input.partCount);
        if (input.operation > 2
            || input.headOffset > heads.size() || input.headCount > heads.size() - input.headOffset
            || (input.operation == 1 && input.headCount == 0))
            throw std::invalid_argument("Invalid snake GPU dispatch descriptor");
    }
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
#endif
    xx::GameBase::instance->ShaderEnd();
#if XX_DX_VERSION == 11
    ID3D11ShaderResourceView* nullViews[3]{};
    context->VSSetShaderResources(0, 3, nullViews);
    context->PSSetShaderResources(0, 3, nullViews);
    context->CSSetShaderResources(0, 2, nullViews);
#endif
    prepared = false;
    EnsureState(info.count, true);
    descriptors.Set(inputs.data(), inputs.size(), sizeof(GpuInput));
    if (heads.empty()) {
        // A valid binding also supports the repose/pause dispatch with no samples.
        GpuHead zero{};
        samples.Set(&zero, 1, sizeof(GpuHead));
    } else samples.Set(heads.data(), heads.size(), sizeof(GpuHead));
    uint32_t constants[4]{info.count, stateStride};
#if XX_DX_VERSION == 11
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(dispatchConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "map dispatch constants");
    std::memcpy(mapped.pData, constants, sizeof(constants));
    context->Unmap(dispatchConstants.Get(), 0);
    auto constantBuffer = dispatchConstants.Get();
    context->CSSetConstantBuffers(0, 1, &constantBuffer);
    ID3D11ShaderResourceView* views[]{descriptors.view.Get(), samples.view.Get()};
    context->CSSetShaderResources(0, 2, views);
    auto output = stateWrite.Get();
    context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
    context->CSSetShader(solver.Get(), nullptr, 0);
#endif
    if (beforeDispatch) beforeDispatch();
#if XX_DX_VERSION == 11
    context->Dispatch((info.count + 63) / 64, 1, 1);
    output = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
    context->CSSetShaderResources(0, 2, nullViews);
    context->CSSetShader(nullptr, nullptr, 0);
#else
    solver.Dispatch((info.count + 63) / 64, 1, {descriptors.buffer, samples.buffer}, {state},
        constants, sizeof(constants));
#endif
    activeCount = info.count;
    preparedDraw = info;
    prepared = true;
}

void GpuSolver::DrawPrepared(xx::Frame& head, xx::Frame& body, xx::Frame& tail, xx::Frame& dot,
    xx::XY screenOrigin, float worldScale, bool attachments, bool outlines, uint32_t readyCount) {
    if (!activeCount) return;
    if (!prepared) throw std::logic_error("Snake GPU drawing needs a dispatch after UploadState");
    DrawBatch(preparedDraw, descriptors, head, body, tail, dot,
        screenOrigin, worldScale, attachments, outlines, std::min(readyCount, activeCount));
}

void GpuSolver::Draw(std::span<GpuInput const> inputs, xx::Frame& head, xx::Frame& body,
    xx::Frame& tail, xx::Frame& dot, xx::XY screenOrigin, float worldScale, bool attachments, bool outlines) {
    if (inputs.empty()) return;
    if (inputs.size() > activeCount) throw std::invalid_argument("Snake GPU draw exceeds active poses");
    DrawInfo info;
    for (auto const& input : inputs) info.Add(input.partCount);
    validationDescriptors.Set(inputs.data(), inputs.size(), sizeof(GpuInput));
    DrawBatch(info, validationDescriptors, head, body, tail, dot,
        screenOrigin, worldScale, attachments, outlines, info.count);
}

void GpuSolver::DrawBatch(DrawInfo const& info, Upload const& inputs,
    xx::Frame& head, xx::Frame& body, xx::Frame& tail, xx::Frame& dot,
    xx::XY screenOrigin, float worldScale, bool attachments, bool outlines, uint32_t readyCount) {
    auto game = xx::GameBase::instance;
    game->ShaderEnd();
    if (head.tex.pointer != body.tex.pointer || head.tex.pointer != tail.tex.pointer || head.tex.pointer != dot.tex.pointer)
        throw std::invalid_argument("Snake GPU frames must share the packed atlas");
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    ID3D11ShaderResourceView* nullViews[5]{};
#endif
    struct Constants {
        float cxy[2], origin[2], scale;
        uint32_t stride, maxParts, pass;
        float rectangles[4][4], anchors[4][4], trackColors[8][4];
    } constants{};
    constants.cxy[0] = 2.f / game->windowSize.x;
    constants.cxy[1] = 2.f / game->windowSize.y * game->flipY;
    constants.origin[0] = screenOrigin.x; constants.origin[1] = screenOrigin.y;
    constants.scale = worldScale;
    constants.stride = stateStride;
    constants.maxParts = info.maxParts;
    xx::Frame* frames[]{&head, &body, &tail, &dot};
    for (int i = 0; i < 4; ++i) {
        auto& frame = *frames[i];
        constants.rectangles[i][0] = float(frame.uvRect.x); constants.rectangles[i][1] = float(frame.uvRect.y);
        constants.rectangles[i][2] = float(frame.uvRect.w); constants.rectangles[i][3] = float(frame.uvRect.h);
        constants.anchors[i][0] = frame.anchor.x; constants.anchors[i][1] = frame.anchor.y;
    }
    for (size_t i = 0; i < 8; ++i) {
        auto color = TrackColor(i);
        constants.trackColors[i][0] = color.r / 255.f;
        constants.trackColors[i][1] = color.g / 255.f;
        constants.trackColors[i][2] = color.b / 255.f;
        constants.trackColors[i][3] = color.a / 255.f;
    }
    drawing.Bind(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    xx::DXBindTexture(0, *head.tex.pointer);
#if XX_DX_VERSION == 11
    ID3D11ShaderResourceView* views[]{stateView.Get(), inputs.view.Get(), outlineView.Get(), markerCornerView.Get()};
    context->VSSetShaderResources(1, 4, views);
#else
    drawing.SetBuffer(1, state);
    drawing.SetBuffer(2, inputs.buffer);
    drawing.SetBuffer(3, outlineEdges);
    drawing.SetBuffer(4, markerCorners);
#endif
    if (outlines) {
        constants.pass = 2;
        drawing.SetConstants(0, &constants, sizeof(constants));
        drawing.Draw(outlineEdgeCount * 6, info.count);
        ++game->drawCall;
        game->drawVerts += int32_t(outlineEdgeCount * 6 * info.count);
        constants.pass = 0;
    }
    if (readyCount) {
        drawing.SetConstants(0, &constants, sizeof(constants));
        drawing.Draw(info.maxParts * 6, readyCount);
        ++game->drawCall;
        game->drawVerts += int32_t(info.maxParts * readyCount * 6);
        if (attachments) {
            constants.pass = 1;
            drawing.SetConstants(0, &constants, sizeof(constants));
            auto indices = (17 * (info.maxParts - 1) + 34) * 6;
            drawing.DrawIndexed(indices, readyCount);
            ++game->drawCall;
            game->drawVerts += int32_t(indices * readyCount);
        }
    }
#if XX_DX_VERSION == 11
    context->VSSetShaderResources(0, 5, nullViews);
    context->PSSetShaderResources(0, 5, nullViews);
#endif
}

void GpuSolver::UploadState(std::span<GpuHead const> snakeMajorState) {
    if (snakeMajorState.empty() || snakeMajorState.size() % MaxParts != 0
        || snakeMajorState.size() > size_t(poseCapacityLimit) * MaxParts)
        throw std::invalid_argument("Snake GPU upload requires snake-major stride 102");
    auto count = UINT(snakeMajorState.size() / MaxParts);
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
#endif
    xx::GameBase::instance->ShaderEnd();
#if XX_DX_VERSION == 11
    ID3D11ShaderResourceView* nullViews[3]{};
    context->VSSetShaderResources(0, 3, nullViews);
    context->PSSetShaderResources(0, 3, nullViews);
#endif
    prepared = false;
    EnsureState(count, false);
    std::vector<GpuHead> transposed(size_t(stateStride) * MaxParts);
    for (uint32_t snake = 0; snake < count; ++snake)
        for (uint32_t part = 0; part < MaxParts; ++part)
            transposed[size_t(part) * stateStride + snake] = snakeMajorState[size_t(snake) * MaxParts + part];
#if XX_DX_VERSION == 11
    context->UpdateSubresource(state.Get(), 0, nullptr, transposed.data(), 0, 0);
#else
    state.Upload(transposed.data(), UINT(transposed.size() * sizeof(GpuHead)));
#endif
    activeCount = count;
}

std::vector<GpuHead> GpuSolver::Readback() {
    if (!state || !activeCount) return {};
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    auto context = xx::DX11GetContext();
    D3D11_BUFFER_DESC description{};
    state->GetDesc(&description);
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;
    description.StructureByteStride = 0;
    ComPtr<ID3D11Buffer> staging;
    Check(device->CreateBuffer(&description, nullptr, &staging), "create validation staging buffer");
    context->CopyResource(staging.Get(), state.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read validation poses");
    auto data = static_cast<GpuHead const*>(mapped.pData);
#else
    std::vector<GpuHead> data(size_t(stateStride) * MaxParts);
    state.Read(data.data(), UINT(data.size() * sizeof(GpuHead)));
#endif
    std::vector<GpuHead> result(size_t(activeCount) * MaxParts);
    for (uint32_t snake = 0; snake < activeCount; ++snake)
        for (uint32_t part = 0; part < MaxParts; ++part)
            result[size_t(snake) * MaxParts + part] = data[size_t(part) * stateStride + snake];
#if XX_DX_VERSION == 11
    context->Unmap(staging.Get(), 0);
#endif
    return result;
}
}
