#pragma once
#include "pch.h"
#include "snake_motion.h"
#include <deque>

struct SceneSnake : xx::SceneBase {
    snake::TrackSet tracks;
    xx::Shared<xx::Node> ui, panel;
    xx::Shared<xx::TextInput> minimumInput, maximumInput;
    xx::Shared<xx::Label> angleStatus, trackStatus;
    bool showAttachments{true};
    float viewZoom{1.f};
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
