#pragma once
#include "pch.h"

// GPU port of the bug-chain simulation in scene_bugs.cpp.
//
// The CPU scene walks every chain once per fixed step (head steering plus a
// distance constraint towards the previous body). Both loops are sequential
// along a chain, so one compute thread owns one chain and the whole chain is
// solved in registers: no readback, no per-frame CPU work. Sprite drawing reads
// the same state buffer directly through instancing, so a chain of 200 bugs
// costs one quad per body instead of one Quad() call from the CPU.
//
// Slot layout: a chain created by the scene occupies a contiguous range of
// slots and slots are never reused. Cutting a chain therefore only splits one
// range into two; positions stay valid without copying. A body that loses its
// predecessor keeps hasTarget == 0, so the shader starts it as a new head,
// exactly like the CPU scene where the expired Weak<BugBody> prev demotes the
// body to a head.
namespace bugs_gpu {

inline constexpr uint32_t MaxBodies = 10485760;
inline constexpr uint32_t MaxRuns = 163840;
inline constexpr uint32_t MaxHits = 2048;

struct Run {
    uint32_t start{}, count{};
};

// Mirrors the compute-shader Body layout: 32 bytes.
struct Body {
    float x{}, y{}, angle{}, hasTarget{};
    float targetX{}, targetY{}, pad0{}, pad1{};
};
static_assert(sizeof(Body) == 32);

class Solver {
public:
    void Init();

    // Copies the [first, first + bodies.size()) slice of the persistent state.
    void UploadBodies(uint32_t first, std::span<Body const> bodies);
    // Chain ranges, sorted by start and non-overlapping.
    void SetRuns(std::span<Run const> runs);
    // Per-slot sprite kind: 0 head, 1 body, 2 tail, 3 dead. Only the first
    // run covering the slot matters; dead slots are never dispatched.
    void SetKinds(std::span<uint32_t const> kinds);

    // One fixed 1/60 s step. hitRadius > 0 also appends the slots inside the
    // mouse circle to the hit list read by TakeHits().
    void Step(XY mouse, float hitRadius);

    // Blocks until the GPU finishes, then returns and clears the hit list.
    std::vector<uint32_t> TakeHits();

    void Draw(uint32_t bodyCount, xx::Frame const& head, xx::Frame const& body, xx::Frame const& tail,
        XY screenOrigin, float worldScale);

    // Smoke test only: blocks until the GPU finishes and copies `count` states back.
    std::vector<Body> Readback(uint32_t count);

private:
    template<typename T> using ComPtr = Microsoft::WRL::ComPtr<T>;

    ComPtr<ID3D11ComputeShader> solver;
    ComPtr<ID3D11Buffer> state, runs, kinds, hits, hitStaging, params;
    ComPtr<ID3D11Buffer> readback;
    ComPtr<ID3D11ShaderResourceView> stateView, runsView, kindsView;
    ComPtr<ID3D11UnorderedAccessView> stateWrite, hitsWrite;
    xx::DX11Pipeline drawing;
    uint32_t readbackBytes{};
    uint32_t runCount{};
    uint32_t tick{};
    bool hitPending{};
};

}
