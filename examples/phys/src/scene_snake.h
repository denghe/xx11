#pragma once
#include "pch.h"
#include "snake_motion.h"
#include "snake_gpu.h"
#include "snake_benchmark.h"
#include <deque>

struct SceneSnake : xx::SceneBase {
    snake::TrackSet tracks{1, true};
    xx::Shared<xx::Node> ui, panel;
    xx::Shared<xx::TextInput> minimumInput, maximumInput;
    xx::Shared<xx::Label> angleStatus, trackStatus;
    bool showAttachments{true};
    float viewZoom{1.f}, minViewZoom{.05f};
    XY viewOffset{};

    void Init();
    void Update() override;
    void UpdateView();
    void Draw() override;
    void DrawStage();
    void OnResize(bool modeChanged_) override;
    void OnFocus(bool focused_) override;
    void OnMouseWheel(double xoffset, double yoffset) override;
    void ApplyAngles();
    void SetTrackCount(int count);
    void FitView();
    XY ToScreen(snake::Vec2 point) const;

private:
    bool useGpu{};
    snake::GpuSolver gpu;
    snake::Benchmark benchmark;
    std::vector<snake::GpuInput> gpuInputs;
    std::vector<snake::GpuHead> gpuHeads;
    // Layout changes retain a prefix of settled snakes. Only new/reset lanes
    // need warm-up cursors, and these survive across frame boundaries.
    std::vector<snake::Motion::WarmCursor> gpuWarmCursors;
    size_t gpuReadyCount{};
    bool gpuDirty{true}, gpuRepose{}, fitPending{};
    enum class Change { Layout, Reset, Repose };
    void InvalidateGpu(Change change);
    bool PrepareGpu();
    void ApplyFit();
    void UpdateTrackStatus();
    void UpdateGpu(double seconds);
    void AdvanceGpu(double seconds);
    void RunGpuControlsSmoke();
    struct ViewDragSample {
        XY movement;
        double duration;
    };
    std::deque<ViewDragSample> viewDragSamples;
    double viewDragDuration{};
    XY viewVelocity{}, viewMouseLast{};
    bool viewDragging{}, rightMouseWasDown{};
    void StopViewInertia();
    void CancelViewDrag();
    void RecordViewDragSample(XY movement, float duration);
};
