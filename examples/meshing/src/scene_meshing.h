#pragma once
#include "pch.h"
#include "voxel_renderer.h"

struct SceneMeshing : xx::SceneBase {
    meshing::Map world{64, 64, 64};
    meshing::VoxelRenderer renderer;
    meshing::Camera camera;
    xx::Shared<xx::Node> ui;
    xx::Shared<xx::Label> title, subtitle, counts, timings;
    xx::Shared<xx::Label> movementHelp, cameraHelp, actionsHelp;
    float yaw{}, pitch{}, moveSpeed{24.f}, nextStatsTime{};
    double lastMeshMilliseconds{}, lastUploadMilliseconds{};
    XY lastMouse{};
    bool looking{}, wireframe{}, tower{};

    void Init();
    void Update() override;
    void Draw() override;
    void OnResize(bool modeChanged_) override;
    void OnFocus(bool focused_) override;
    void OnMouseWheel(double xoffset, double yoffset) override;
    void ResetCamera();
    void ToggleTower();
    void LayoutUI();
};
