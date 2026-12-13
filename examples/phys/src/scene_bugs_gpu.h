#pragma once
#include "pch.h"
#include "bugs_gpu.h"

// Same controls and look as SceneBugs, but the chains are advanced by the
// compute solver in bugs_gpu.cpp and drawn from its state buffer in one
// instanced draw call. Structure (chain ranges and sprite kinds) stays on the
// CPU because it only changes when a chain is created or cut.
struct SceneBugsGpu : xx::SceneBase {
    xx::Shared<xx::Node> ui;
    xx::Shared<xx::Label> countLabel;
    xx::Shared<xx::CheckBox> depthCheck;
    bugs_gpu::Solver solver;
    xx::Rnd rnd;

    std::vector<bugs_gpu::Run> runs;
    std::vector<uint32_t> kinds;
    std::vector<bugs_gpu::Body> pending;
    uint32_t bodyCount{}, pendingStart{}, aliveBodies{};

    XY camOriginal{};
    float viewScale{1.f};
    float mouseHitRange{50};

    double timePool{};
    bool dragging{}, lastRightDown{};
    bool reclaimTried{};                      // at most one slot compaction per frame
    bool bodiesDirty{}, structureDirty{};
    bool capacityReached{}, capacityLogged{};
    XY dragCamStart{}, dragMouseStart{};   // press-time anchors for the right-button map drag
    int32_t lastCount{-1};
    bool lastCapacity{};

    void Init();
    void Update() override;
    void Draw() override;
    void OnResize(bool modeChanged_) override;
    void OnFocus(bool focused_) override;
    void OnMouseWheel(double xoffset, double yoffset) override;

    XY ToScreen(XY logicPos) const;
    XY ToLogic(XY screenPos) const;
    bool CreateBug(XY const& headPos, int32_t len);   // false when the slot budget is full
    void ClearBugs();
    void ApplyCuts(std::vector<uint32_t> const& slots);
    void FlushStructure();
    void CompactSlots();                      // hands the slots of cut bodies back
    void SetDepthCull(bool enabled);          // applied by the "depth cull" checkbox
};
