#include "pch.h"
#include "bugs_gpu.h"
#include "scene_bugs.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace bugs_gpu {
namespace {
#if XX_DX_VERSION == 11
    void Check(HRESULT hr, char const* operation) {
        if (FAILED(hr)) throw std::runtime_error(std::format("Bugs GPU {} failed: 0x{:08X}", operation, uint32_t(hr)));
    }

#endif
    // The shader below hard-codes these values; fail the build if the CPU scene moves.
    static_assert(bugs::Cfg::physNumRows == 1024);
    static_assert(bugs::Cfg::physNumCols == 1638);
    static_assert(bugs::Cfg::physCellSize == 32);
    static_assert(bugs::BugBody::cDistance == 10.f);
    static_assert(bugs::BugBody::cRadius == 16.f);

    constexpr std::string_view computeSource = R"(
struct Run { uint start; uint count; };
struct Body { float2 pos; float angle; float hasTarget; float2 target; float2 padding; };

StructuredBuffer<Run> runs : register(t0);
RWStructuredBuffer<Body> bodies : register(u0);
RWStructuredBuffer<uint> hits : register(u1);

cbuffer Params : register(b0) {
    uint runCount;
    uint tick;
    uint hitEnabled;
    uint rowStride;
    float2 mouse;
    float hitRadius;
    float pad1;
};

#define MAX_HITS 100000

static const float PI = 3.14159265358979323846;
static const float TAU = 6.28318530717958647692;
static const float SPEED = 5.0;                    // 300 px/s at the fixed 60 Hz step
static const float DISTANCE = 10.0;                // chain spacing
static const float BUG_RADIUS = 16.0;
static const float TURN = 0.19634954084936207740;  // 2 * PI / 32 radians per step
static const float2 EDGE_MIN = float2(160.0, 160.0);      // Cfg::mapEdgeMin
static const float2 MAP_SIZE = float2(52416.0, 32768.0);  // 1638 x 1024 cells of 32
static const float2 EDGE_MAX = MAP_SIZE - EDGE_MIN;
static const float2 CENTER = MAP_SIZE * 0.5;
static const float SEARCH_RADIUS = 300.0;
static const float SAFE_RADIUS = 50.0;

uint Hash(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float Rnd(uint seed) {
    return float(Hash(seed) & 0x00ffffffu) * (1.0 / 16777216.0);
}

// Same distribution as BugBody::GenRndPos: uniform over the disc, rejected at
// the map border. Keyed by slot and step, so every head is independent and the
// whole run stays reproducible.
float2 PickTarget(uint slot, float2 pos, uint step) {
    float u = Rnd(slot * 2u + 1u + step * 7919u);
    float radius = sqrt(u * ((SEARCH_RADIUS - SAFE_RADIUS) / SEARCH_RADIUS) + SAFE_RADIUS / SEARCH_RADIUS) * SEARCH_RADIUS;
    float angle = Rnd(slot * 2u + 2u + step * 7919u) * TAU - PI;
    float2 target = pos + float2(cos(angle), sin(angle)) * radius;
    if (target.x < EDGE_MIN.x || target.x >= EDGE_MAX.x || target.y < EDGE_MIN.y || target.y >= EDGE_MAX.y)
        return CENTER;
    return target;
}

float AngleGap(float target, float current) {
    float gap = current - target;
    if (gap > PI) gap -= TAU;
    if (gap < -PI) gap += TAU;
    return gap;
}

// Same steering as xx::AngleStep, normalized to (-PI, PI]. The CPU helper keeps
// an equivalent 2 * PI shifted representation; direction and trig are identical.
float AngleStep(float target, float current, float step) {
    float gap = AngleGap(target, current);
    if (gap < 0) {
        if (gap >= -step) return target;
        float r = current + step;
        return r <= PI ? r : r - TAU;
    }
    if (gap <= step) return target;
    float r = current - step;
    return r >= -PI ? r : r + TAU;
}

void Collect(uint slot, float2 position) {
    if (!hitEnabled) return;
    float2 delta = position - mouse;
    float radius = hitRadius + BUG_RADIUS;
    if (dot(delta, delta) >= radius * radius) return;
    uint index;
    InterlockedAdd(hits[0], 1u, index);
    if (index < MAX_HITS) hits[index + 1u] = slot;
}

[numthreads(64,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint runIndex = id.x + id.y * rowStride;
    if (runIndex >= runCount) return;
    Run run = runs[runIndex];
    if (run.count == 0) return;

    // Head: pick a destination when idle, steer by a fixed turn, then move.
    uint start = run.start;
    Body head = bodies[start];
    if (head.hasTarget < 0.5) {
        head.target = PickTarget(start, head.pos, tick);
        head.hasTarget = 1.0;
    }
    float2 toTarget = head.target - head.pos;
    if (dot(toTarget, toTarget) > SPEED * SPEED) {
        head.angle = AngleStep(atan2(toTarget.y, toTarget.x), head.angle, TURN);
        head.pos += float2(cos(head.angle), sin(head.angle)) * SPEED;
    } else {
        head.pos = head.target;
        head.hasTarget = 0.0;
    }
    bodies[start] = head;
    Collect(start, head.pos);

    // Bodies: hold the configured spacing behind the predecessor. Reads of the
    // slot written a moment ago by this thread are ordered; chains never cross
    // threads, so no barrier is needed.
    Body previous = head;
    for (uint i = 1; i < run.count; ++i) {
        uint index = start + i;
        Body current = bodies[index];
        float2 delta = previous.pos - current.pos;
        float distance = length(delta);
        if (distance > 0.0) {
            float excess = distance - DISTANCE;
            if (excess > 0.0) current.pos += delta / distance * min(excess, SPEED);
        }
        bodies[index] = current;
        Collect(index, current.pos);
        previous = current;
    }
})";

    constexpr std::string_view vertexSource = R"(
struct Body { float2 pos; float angle; float hasTarget; float2 target; float2 padding; };

StructuredBuffer<Body> bodies : register(t1);
StructuredBuffer<uint> kinds : register(t2);
Texture2D atlas : register(t0);

cbuffer View : register(b0) {
    float4 rectangles[3];
    float4 anchors[3];
    float2 cxy;
    float2 origin;
    float worldScale;
    float atlasWidth;
    float atlasHeight;
    float pad0;
};

// One instance per sprite, so SV_InstanceID is also the draw order: writing it as
// depth lets the output merger drop the pixels an earlier sprite already covered,
// instead of shading every overlapping sprite again.
cbuffer DepthOrder : register(b1) {
    float depthScale;
    float depthOn;
};

static const float2 corners[6] = {
    float2(0,0), float2(0,1), float2(1,0), float2(1,0), float2(0,1), float2(1,1)
};

struct O { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };

O main(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    O o;
    o.position = float4(2, 2, 0, 1);   // clipped for dead or offscreen slots
    o.uv = 0;
    uint kind = kinds[instance];
    if (kind > 2) return o;
    Body body = bodies[instance];
    float4 rect = rectangles[kind];
    float2 size = rect.zw * worldScale;
    float sine, cosine;
    sincos(body.angle, sine, cosine);
    float2 axisX = float2(cosine, sine) * size.x;
    float2 axisY = float2(-sine, cosine) * size.y;

    // All six vertices test the same rotated bounds, even for an off-centre anchor.
    // Partially visible triangles need valid UVs at their offscreen corners too.
    float2 toCenter = 0.5 - anchors[kind].xy;
    float2 center = origin + body.pos * worldScale + toCenter.x * axisX + toCenter.y * axisY;
    float2 halfExtent = 0.5 * (abs(axisX) + abs(axisY));
    if (any(abs(center * cxy) > 1.0 + halfExtent * abs(cxy))) return o;

    float2 corner = corners[vertex % 6];
    float2 position = center + ((corner.x - 0.5) * axisX + (corner.y - 0.5) * axisY);
    o.position = float4(position * cxy, depthOn > .5 ? float(instance + 1) * depthScale : 0, 1);
    o.uv = float2(rect.x + corner.x * rect.z, rect.y + rect.w - corner.y * rect.w)
        / float2(atlasWidth, atlasHeight);
    return o;
})";

    constexpr std::string_view pixelSource = R"(
Texture2D atlas : register(t0);
SamplerState sampler0 : register(s0);

// Must mirror DrawConstants: only the trailing flag is used here.
cbuffer View : register(b0) {
    float4 rectangles[3];
    float4 anchors[3];
    float2 cxy;
    float2 origin;
    float worldScale;
    float atlasWidth;
    float atlasHeight;
    float opaque;
}

cbuffer DepthOrder : register(b1) {
    float depthScale;
    float depthOn;
};

struct I { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
float4 main(I i) : SV_TARGET {
    float4 color = atlas.Sample(sampler0, i.uv);
    // Opaque mode replaces the blend unit entirely. Depth mode needs the same cut:
    // a transparent texel would otherwise claim the pixel's depth and hide the
    // sprite drawn after it.
    if (depthOn > 0.5 || opaque > 0.5) clip(color.a - 0.5);
    if (opaque > 0.5) return float4(color.rgb + 0.00001, 1.0);
    return float4(color.rgb + 0.00001, color.a);
})";

    struct StepParams {
        uint32_t runCount, tick, hitEnabled, rowStride;
        float mouse[2], hitRadius, pad1;
    };
    static_assert(sizeof(StepParams) == 32);

    struct DrawConstants {
        float rectangles[3][4];
        float anchors[3][4];
        float cxy[2], origin[2];
        float worldScale, atlasWidth, atlasHeight, pad0;
    };
    static_assert(sizeof(DrawConstants) == 128);

    // cbuffer DepthOrder : register(b1)
    struct DepthOrder {
        float scale, on;
    };
    static_assert(sizeof(DepthOrder) == 8);
}

void Solver::Init() {
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    if (!device || device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
#else
    auto device = xx::DX12GetDevice();
    if (!device || xx::DX12GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0)
#endif
        throw std::runtime_error("Bugs GPU requires Direct3D feature level 11.0");

#if XX_DX_VERSION == 11
    Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
    auto hr = D3DCompile(computeSource.data(), computeSource.size(), "bugs_compute", nullptr, nullptr,
        "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        auto detail = errors
            ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize())
            : std::string("no diagnostics");
        throw std::runtime_error("Bugs GPU compile: " + detail);
    }
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &solver),
        "create compute shader");

    D3D11_BUFFER_DESC description{};
    description.ByteWidth = MaxBodies * sizeof(Body);
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(Body);
    Check(device->CreateBuffer(&description, nullptr, &state), "create state buffer");
    Check(device->CreateShaderResourceView(state.Get(), nullptr, &stateView), "create state view");
    Check(device->CreateUnorderedAccessView(state.Get(), nullptr, &stateWrite), "create state write view");

    description = {};
    description.ByteWidth = InitialRuns * sizeof(Run);
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(Run);
    Check(device->CreateBuffer(&description, nullptr, &runs), "create run buffer");
    Check(device->CreateShaderResourceView(runs.Get(), nullptr, &runsView), "create run view");
#else
    solver.Init(computeSource);
    state.Init(MaxBodies * sizeof(Body), true);
    runs.Init(InitialRuns * sizeof(Run));
#endif
    runCapacity = InitialRuns;
#if XX_DX_VERSION == 11

    description.StructureByteStride = sizeof(uint32_t);
    description.ByteWidth = MaxBodies * sizeof(uint32_t);
    Check(device->CreateBuffer(&description, nullptr, &kinds), "create kind buffer");
    Check(device->CreateShaderResourceView(kinds.Get(), nullptr, &kindsView), "create kind view");

    description = {};
    description.ByteWidth = (MaxHits + 1) * sizeof(uint32_t);
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(uint32_t);
    Check(device->CreateBuffer(&description, nullptr, &hits), "create hit buffer");
    Check(device->CreateUnorderedAccessView(hits.Get(), nullptr, &hitsWrite), "create hit write view");

    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Check(device->CreateBuffer(&description, nullptr, &hitStaging), "create hit staging buffer");

    description = {};
    description.ByteWidth = sizeof(StepParams);
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    Check(device->CreateBuffer(&description, nullptr, &params), "create step constants");

#else
    kinds.Init(MaxBodies * sizeof(uint32_t));
    hits.Init((MaxHits + 1) * sizeof(uint32_t), true);
#endif
    drawing.Init(vertexSource, pixelSource);
}

void Solver::UploadBodies(uint32_t first, std::span<Body const> bodies) {
    if (bodies.empty()) return;
    if (first > MaxBodies || bodies.size() > MaxBodies - first)
        throw std::out_of_range("Bugs GPU body upload exceeds storage");
    xx::GameBase::instance->ShaderEnd();
#if XX_DX_VERSION == 11
    D3D11_BOX box{};
    box.left = first * uint32_t(sizeof(Body));
    box.right = box.left + uint32_t(bodies.size() * sizeof(Body));
    box.top = 0; box.bottom = 1; box.front = 0; box.back = 1;
    xx::DX11GetContext()->UpdateSubresource(state.Get(), 0, &box, bodies.data(), 0, 0);
#else
    state.Upload(bodies.data(), UINT(bodies.size_bytes()), first * UINT(sizeof(Body)));
#endif
}

// Cutting turns one chain into two pieces, so the run count grows with use. The
// buffer is recreated (rounded up to a power of two) instead of capping the scene.
void Solver::EnsureRunCapacity(uint32_t needed) {
    if (needed <= runCapacity) return;
    auto capacity = runCapacity ? runCapacity : InitialRuns;
    while (capacity < needed) capacity *= 2;

#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
#endif
    xx::GameBase::instance->ShaderEnd();
#if XX_DX_VERSION == 11
    ID3D11ShaderResourceView* none[1]{};
    xx::DX11GetContext()->CSSetShaderResources(0, 1, none);   // detach before the old buffer dies
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = capacity * sizeof(Run);
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    description.StructureByteStride = sizeof(Run);
    runs.Reset();
    runsView.Reset();
    Check(device->CreateBuffer(&description, nullptr, &runs), "grow run buffer");
    Check(device->CreateShaderResourceView(runs.Get(), nullptr, &runsView), "grow run view");
#else
    runs.Init(capacity * UINT(sizeof(Run)));
#endif
    runCapacity = capacity;
}

void Solver::SetRuns(std::span<Run const> newRuns) {
    for (size_t i = 1; i < newRuns.size(); ++i) {
        if (!newRuns[i].count) throw std::invalid_argument("Bugs GPU run must own at least one body");
        if (newRuns[i - 1].start + newRuns[i - 1].count > newRuns[i].start)
            throw std::invalid_argument("Bugs GPU runs must be sorted and disjoint");
    }
    if (!newRuns.empty() && newRuns.back().start + newRuns.back().count > MaxBodies)
        throw std::out_of_range("Bugs GPU run exceeds body storage");
    EnsureRunCapacity(uint32_t(newRuns.size()));
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(runs.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "map run buffer");
#endif
    runCount = uint32_t(newRuns.size());
#if XX_DX_VERSION == 11
    if (runCount) std::memcpy(mapped.pData, newRuns.data(), runCount * sizeof(Run));
    else std::memset(mapped.pData, 0, sizeof(Run));
    context->Unmap(runs.Get(), 0);
#else
    if (runCount) runs.Upload(newRuns.data(), UINT(newRuns.size_bytes()));
#endif
}

void Solver::SetKinds(std::span<uint32_t const> newKinds) {
    if (newKinds.size() > MaxBodies) throw std::out_of_range("Bugs GPU kind upload exceeds storage");
    if (newKinds.empty()) return;
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(kinds.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "map kind buffer");
    std::memcpy(mapped.pData, newKinds.data(), newKinds.size() * sizeof(uint32_t));
    context->Unmap(kinds.Get(), 0);
#else
    kinds.Upload(newKinds.data(), UINT(newKinds.size_bytes()));
#endif
}

void Solver::Step(XY mouse, float hitRadius) {
    ++tick;
    if (!runCount) return;
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
#endif
    xx::GameBase::instance->ShaderEnd();
#if XX_DX_VERSION == 11
    ID3D11ShaderResourceView* nullViews[2]{};
    context->CSSetShaderResources(0, 2, nullViews);
    ID3D11UnorderedAccessView* nullWrites[2]{};
    context->CSSetUnorderedAccessViews(0, 2, nullWrites, nullptr);

    uint32_t zeros[4]{};
#endif
    if (hitRadius > 0) {
#if XX_DX_VERSION == 11
        context->ClearUnorderedAccessViewUint(hitsWrite.Get(), zeros);
#else
        uint32_t zero{};
        hits.Upload(&zero, sizeof(zero));
#endif
        hitPending = true;
    } else hitPending = false;

    // Use the fewest rows allowed by Direct3D, then divide the groups evenly across them.
    constexpr uint32_t threadsPerGroup = 64;  // matches numthreads above
#if XX_DX_VERSION == 11
    constexpr uint32_t maxGroups = D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
#else
    constexpr uint32_t maxGroups = D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
#endif
    auto groups = (runCount + threadsPerGroup - 1) / threadsPerGroup;
    auto groupsY = (groups + maxGroups - 1) / maxGroups;
    auto groupsX = (groups + groupsY - 1) / groupsY;

    StepParams values{};
    values.runCount = runCount;
    values.tick = tick;
    values.hitEnabled = hitRadius > 0 ? 1u : 0u;
    values.rowStride = groupsX * threadsPerGroup;
    values.mouse[0] = mouse.x;
    values.mouse[1] = mouse.y;
    values.hitRadius = hitRadius;
#if XX_DX_VERSION == 11
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(params.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "map step constants");
    std::memcpy(mapped.pData, &values, sizeof(values));
    context->Unmap(params.Get(), 0);

    auto constantBuffer = params.Get();
    context->CSSetConstantBuffers(0, 1, &constantBuffer);
    auto views = runsView.Get();
    context->CSSetShaderResources(0, 1, &views);
    ID3D11UnorderedAccessView* writes[]{ stateWrite.Get(), hitsWrite.Get() };
    context->CSSetUnorderedAccessViews(0, 2, writes, nullptr);
    context->CSSetShader(solver.Get(), nullptr, 0);
    context->Dispatch(groupsX, groupsY, 1);
    context->CSSetUnorderedAccessViews(0, 2, nullWrites, nullptr);
    context->CSSetShaderResources(0, 2, nullViews);
    context->CSSetShader(nullptr, nullptr, 0);
#else
    solver.Dispatch(groupsX, groupsY, {runs}, {state, hits}, &values, sizeof(values));
#endif
}

std::vector<uint32_t> Solver::TakeHits() {
    if (!hitPending) return {};
    hitPending = false;
#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    context->CopyResource(hitStaging.Get(), hits.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(hitStaging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map hits");
    auto source = static_cast<uint32_t const*>(mapped.pData);
    auto count = std::min(source[0], MaxHits);
    std::vector<uint32_t> result(source + 1, source + 1 + count);
    context->Unmap(hitStaging.Get(), 0);
#else
    std::vector<uint32_t> result(MaxHits + 1);
    hits.Read(result.data(), UINT(result.size() * sizeof(uint32_t)));
    result.resize(1 + std::min(result.front(), MaxHits));
    result.erase(result.begin());
#endif
    return result;
}

Solver::Compacted Solver::Compact(std::span<Run const> current, std::span<uint32_t const> kinds) {
    Compacted result;
    result.runs.reserve(current.size());
    std::vector<uint32_t> offsets(current.size());
    uint32_t total{};
    for (size_t i = 0; i < current.size(); ++i) {
        offsets[i] = total;
        result.runs.push_back({total, current[i].count});
        total += current[i].count;
    }
    result.bodyCount = total;
    result.kinds.resize(total);
    if (!total) {
        SetRuns(result.runs);
        return result;
    }

    std::vector<Body> compacted(total);
    constexpr uint32_t chunk = 1u << 20;          // 32 MB of state per readback
    auto used = current.back().start + current.back().count;
    for (uint32_t first = 0; first < used; first += chunk) {
        auto count = std::min(chunk, used - first);
        auto last = first + count;
        auto states = ReadbackRange(first, count);
        auto index = size_t(std::upper_bound(current.begin(), current.end(), first,
            [](uint32_t value, Run const& run) { return value < run.start; }) - current.begin());
        if (index) --index;                        // the run straddling this chunk start
        for (; index < current.size() && current[index].start < last; ++index) {
            auto const& run = current[index];
            auto lo = std::max(run.start, first);
            auto hi = std::min(run.start + run.count, last);
            if (lo >= hi) continue;
            auto destination = offsets[index] + (lo - run.start);
            std::memcpy(compacted.data() + destination, states.data() + (lo - first),
                size_t(hi - lo) * sizeof(Body));
            std::memcpy(result.kinds.data() + destination, kinds.data() + lo,
                size_t(hi - lo) * sizeof(uint32_t));
        }
    }
    UploadBodies(0, compacted);
    SetRuns(result.runs);
    SetKinds(result.kinds);
    return result;
}

void Solver::Draw(uint32_t bodyCount, xx::Frame const& head, xx::Frame const& body, xx::Frame const& tail,
    XY screenOrigin, float worldScale) {
    if (!bodyCount) return;
    if (bodyCount > MaxBodies) throw std::out_of_range("Bugs GPU draw exceeds body storage");
    auto game = xx::GameBase::instance;
    game->ShaderEnd();
    if (head.tex.pointer != body.tex.pointer || head.tex.pointer != tail.tex.pointer)
        throw std::invalid_argument("Bugs GPU frames must share the packed atlas");

#if XX_DX_VERSION == 11
    auto context = xx::DX11GetContext();
    ID3D11ShaderResourceView* nullViews[3]{};
    context->VSSetShaderResources(0, 3, nullViews);

#endif
    DrawConstants constants{};
    constants.cxy[0] = 2.f / game->windowSize.x;
    constants.cxy[1] = 2.f / game->windowSize.y * game->flipY;
    constants.origin[0] = screenOrigin.x;
    constants.origin[1] = screenOrigin.y;
    constants.worldScale = worldScale;
    constants.atlasWidth = head.tex->size.x;
    constants.atlasHeight = head.tex->size.y;
    constants.pad0 = opaqueDraw ? 1.f : 0.f;
    xx::Frame const* frames[]{ &head, &body, &tail };
    for (int i = 0; i < 3; ++i) {
        auto& frame = *frames[i];
        constants.rectangles[i][0] = float(frame.uvRect.x);
        constants.rectangles[i][1] = float(frame.uvRect.y);
        constants.rectangles[i][2] = float(frame.uvRect.w);
        constants.rectangles[i][3] = float(frame.uvRect.h);
        constants.anchors[i][0] = frame.anchor.x;
        constants.anchors[i][1] = frame.anchor.y;
    }

    // The depth buffer has to be bound before the constants are pushed, because the
    // vertex shader only writes depth when this pass really started.
    DepthOrder order{ 1.f / float(bodyCount + 1), 0.f };
    if (depthCull && xx::DXDepthTestBegin(1.f)) order.on = 1.f;
    if (opaqueDraw) xx::DXSetBlend({ xx::GL_ONE, xx::GL_ZERO, xx::GL_FUNC_ADD });
    drawing.Bind(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    xx::DXBindTexture(0, *head.tex.pointer);
#if XX_DX_VERSION == 11
    ID3D11ShaderResourceView* views[]{ stateView.Get(), kindsView.Get() };
    context->VSSetShaderResources(1, 2, views);
#else
    drawing.SetBuffer(1, state);
    drawing.SetBuffer(2, kinds);
#endif
    drawing.SetConstants(0, &constants, sizeof(constants));
    drawing.SetConstants(1, &order, sizeof(order));
    drawing.Draw(6, bodyCount);
    if (order.on > 0.f) xx::DXDepthTestEnd();
    ++game->drawCall;
    game->drawVerts += int32_t(6 * bodyCount);

#if XX_DX_VERSION == 11
    context->VSSetShaderResources(0, 3, nullViews);
    context->PSSetShaderResources(0, 3, nullViews);
#endif
    if (opaqueDraw) xx::DXSetBlend(game->blend);
}

std::vector<Body> Solver::Readback(uint32_t count) {
    return ReadbackRange(0, count);
}

// Chunked variant: Compact pulls up to MaxBodies slots through this, so the
// staging buffer holds one chunk instead of the whole 320 MB state buffer.
std::vector<Body> Solver::ReadbackRange(uint32_t first, uint32_t count) {
    if (!count) return {};
    if (first > MaxBodies || count > MaxBodies - first)
        throw std::out_of_range("Bugs GPU readback exceeds body storage");
    auto bytes = count * uint32_t(sizeof(Body));
#if XX_DX_VERSION == 11
    auto device = xx::DX11GetDevice();
    if (!readback || readbackBytes < bytes) {
        readback.Reset();
        D3D11_BUFFER_DESC description{};
        description.ByteWidth = bytes;
        description.Usage = D3D11_USAGE_STAGING;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        description.StructureByteStride = sizeof(Body);
        Check(device->CreateBuffer(&description, nullptr, &readback), "create body readback buffer");
        readbackBytes = bytes;
    }
    auto context = xx::DX11GetContext();
    D3D11_BOX box{};
    box.left = first * uint32_t(sizeof(Body));
    box.right = box.left + bytes;
    box.top = 0; box.bottom = 1; box.front = 0; box.back = 1;
    context->CopySubresourceRegion(readback.Get(), 0, 0, 0, 0, state.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map body readback");
#endif
    std::vector<Body> result(count);
#if XX_DX_VERSION == 11
    std::memcpy(result.data(), mapped.pData, bytes);
    context->Unmap(readback.Get(), 0);
#else
    state.Read(result.data(), bytes, first * UINT(sizeof(Body)));
#endif
    return result;
}

}
