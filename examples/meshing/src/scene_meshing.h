#pragma once
#include "pch.h"
#include "voxel_renderer.h"

struct SceneMeshing : xx::SceneBase {
    static constexpr int WorldWidth = 256, WorldHeight = 128, AutoRows = WorldWidth / meshing::Chunk::Size - 1;
    meshing::Map world{WorldWidth, WorldHeight, WorldWidth};
    meshing::VoxelRenderer renderer;
    meshing::Camera camera;
    xx::Shared<xx::Node> ui;
    xx::Shared<xx::Label> title, subtitle, counts, workStats, timings;
    xx::Shared<xx::LabelButton> autoEditButton;
    xx::Shared<xx::Label> movementHelp, cameraHelp, actionsHelp;
    float yaw{}, pitch{}, moveSpeed{96.f}, nextStatsTime{};
    double lastMeshMilliseconds{}, lastUploadMilliseconds{};
    double autoEditElapsed{};
    std::array<bool, AutoRows> autoRowRaised{};
    int nextAutoRow{};
    XY lastMouse{};
    bool looking{}, wireframe{}, tower{}, autoEditing{}, autoEditFinishing{};

    void Init();
    void Update() override;
    void Draw() override;
    void OnResize(bool modeChanged_) override;
    void OnFocus(bool focused_) override;
    void OnMouseWheel(double xoffset, double yoffset) override;
    void ResetCamera();
    void ToggleTower();
    void ToggleAutoEdit();
    void UpdateAutoEdit(float delta);
    void EditAutoRow(bool final);
    void LayoutUI();
};
