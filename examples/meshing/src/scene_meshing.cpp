#include "pch.h"
#include "game.h"
#include "scene_meshing.h"

namespace {
    int HeightAt(int x, int z) {
        return 1 + static_cast<int>((std::sin(z / 8.f) + 1.f) * 4.f)
                 + static_cast<int>((std::sin(x / 4.f) + 1.f) * 4.f);
    }

    meshing::Float3 Forward(float yaw, float pitch) {
        auto c = std::cos(pitch);
        return {c * std::sin(yaw), std::sin(pitch), c * std::cos(yaw)};
    }
}

void SceneMeshing::Init() {
    for (int z = 0; z < 64; ++z) {
        for (int x = 0; x < 64; ++x) {
            for (int y = 0, height = HeightAt(x, z); y < height; ++y) {
                world.SetVoxel(x, y, z, 1);
            }
        }
    }
    wireframe = gg.startWireframe;
    ResetCamera();
    ui.Emplace()->InitRoot(gg.scale);
    auto label = [&](float fontSize, xx::RGBA8 color = xx::RGBA8_White) {
        auto p = ui->Make<xx::Label>();
        p->Init(1, {}, gg.a7, fontSize, color);
        return p;
    };
    title = label(28.f);
    title->SetText("VOXEL TERRAIN");
    subtitle = label(17.f, {181, 199, 215, 255});
    subtitle->SetText("64 x 64 x 64  /  32-cube chunks  /  greedy meshing");
    counts = label(17.f);
    timings = label(16.f, {181, 199, 215, 255});
    movementHelp = label(16.f);
    movementHelp->SetText("WASD move   Q / E down / up   Shift sprint");
    cameraHelp = label(16.f);
    cameraHelp->SetText("Right-drag / arrows look   Wheel speed   R reset view");
    actionsHelp = label(16.f);
    actionsHelp->SetText("Space wireframe   T toggle seam tower   Esc menu");
    LayoutUI();
}

void SceneMeshing::ResetCamera() {
    camera.position = {92.f, 65.f, 92.f};
    yaw = -2.35619449f;
    pitch = -0.599f;
    moveSpeed = 24.f;
    looking = false;
    nextStatsTime = 0.f;
}

void SceneMeshing::ToggleTower() {
    tower = !tower;
    // Cross all three chunk boundaries at 32. Removing it restores the terrain.
    for (int z = 30; z < 34; ++z) {
        for (int x = 30; x < 34; ++x) {
            for (int y = HeightAt(x, z); y < 44; ++y) {
                world.SetVoxel(x, y, z, tower ? 2 : 0);
            }
        }
    }
    nextStatsTime = 0.f;
}

void SceneMeshing::Update() {
    auto d = std::clamp(gg.delta, 0.f, 0.05f);
    if (gg.focused) {
        if (gg.keyboard[GLFW_KEY_SPACE].Once()) {
            wireframe = !wireframe;
            nextStatsTime = 0.f;
        }
        if (gg.keyboard[GLFW_KEY_R].Once()) ResetCamera();
        if (gg.keyboard[GLFW_KEY_T].Once()) ToggleTower();
        auto rightMouse = bool(gg.mouse[GLFW_MOUSE_BUTTON_RIGHT]);
        if (rightMouse && looking) {
            auto diff = gg.mousePos - lastMouse;
            yaw -= diff.x * 0.004f;
            pitch += diff.y * 0.004f;
        }
        looking = rightMouse;
        yaw += (float(bool(gg.keyboard[GLFW_KEY_LEFT])) - float(bool(gg.keyboard[GLFW_KEY_RIGHT]))) * d * 1.3f;
        pitch += (float(bool(gg.keyboard[GLFW_KEY_UP])) - float(bool(gg.keyboard[GLFW_KEY_DOWN]))) * d * 1.3f;
        pitch = std::clamp(pitch, -1.5f, 1.5f);
        auto forward = Forward(yaw, pitch);
        // A right-handed LookAt camera's screen-right is cross(forward, up).
        meshing::Float3 right{-std::cos(yaw), 0.f, std::sin(yaw)};
        auto f = float(bool(gg.keyboard[GLFW_KEY_W])) - float(bool(gg.keyboard[GLFW_KEY_S]));
        auto r = float(bool(gg.keyboard[GLFW_KEY_D])) - float(bool(gg.keyboard[GLFW_KEY_A]));
        auto u = float(bool(gg.keyboard[GLFW_KEY_E])) - float(bool(gg.keyboard[GLFW_KEY_Q]));
        meshing::Float3 motion{forward.x * f + right.x * r, forward.y * f + u, forward.z * f + right.z * r};
        auto length = std::sqrt(motion.x * motion.x + motion.y * motion.y + motion.z * motion.z);
        auto speed = moveSpeed * d * (gg.keyboard[GLFW_KEY_LEFT_SHIFT] || gg.keyboard[GLFW_KEY_RIGHT_SHIFT] ? 3.f : 1.f);
        if (length > 0.f) {
            camera.position.x += motion.x * speed / length;
            camera.position.y += motion.y * speed / length;
            camera.position.z += motion.z * speed / length;
        }
    } else {
        looking = false;
    }
    lastMouse = gg.mousePos;
    auto forward = Forward(yaw, pitch);
    camera.target = {camera.position.x + forward.x, camera.position.y + forward.y, camera.position.z + forward.z};
}

void SceneMeshing::Draw() {
    auto const& result = renderer.Render(world, camera,
        static_cast<int>(gg.windowSize.x), static_cast<int>(gg.windowSize.y), wireframe);
    // DrawFrame accepts a mutable Frame for historical reasons; the copy shares the texture.
    auto frame = result;
    gg.Quad().DrawFrame(frame);
    auto const& stats = renderer.Stats();
    if (stats.meshedChunkCount) {
        lastMeshMilliseconds = stats.meshMilliseconds;
        lastUploadMilliseconds = stats.uploadMilliseconds;
    }
    if (gg.time >= nextStatsTime) {
        counts->SetText(std::format("Chunks: {}   Quads: {}   Vertices: {}",
            stats.drawnChunkCount, stats.quadCount, stats.vertexCount));
        timings->SetText(std::format("Mesh {:.2f} ms   Upload {:.2f} ms   FPS {}   Wire {}   Tower {}",
            lastMeshMilliseconds, lastUploadMilliseconds, gg.fps, wireframe ? "ON" : "OFF", tower ? "ON" : "OFF"));
        nextStatsTime = gg.time + 0.25f;
    }

    auto panel = [&](XY position, XY size) {
        gg.Quad().Draw(gg.uiTextInputRect, gg.uiTextInputRect.uvRect, position,
            gg.a7, size / gg.uiTextInputRect.Size(), 0.f, 1.f, {9, 14, 21, 235});
    };
    panel({-gg.windowSize.x * 0.5f + 12.f * gg.scale, gg.windowSize.y * 0.5f - 12.f * gg.scale}, {660.f * gg.scale, 126.f * gg.scale});
    panel({-gg.windowSize.x * 0.5f + 12.f * gg.scale, -gg.windowSize.y * 0.5f + 95.f * gg.scale}, {660.f * gg.scale, 83.f * gg.scale});
    gg.DrawNode(ui);
}

void SceneMeshing::LayoutUI() {
    title->Resize(gg.p7 + XY{24.f, -22.f}, 1.f);
    subtitle->Resize(gg.p7 + XY{24.f, -57.f}, 1.f);
    counts->Resize(gg.p7 + XY{24.f, -83.f}, 1.f);
    timings->Resize(gg.p7 + XY{24.f, -109.f}, 1.f);
    movementHelp->Resize(gg.p1 + XY{24.f, 84.f}, 1.f);
    cameraHelp->Resize(gg.p1 + XY{24.f, 60.f}, 1.f);
    actionsHelp->Resize(gg.p1 + XY{24.f, 36.f}, 1.f);
}

void SceneMeshing::OnResize(bool) {
    ui->Resize(gg.scale);
    LayoutUI();
    looking = false;
}

void SceneMeshing::OnFocus(bool) {
    looking = false;
}

void SceneMeshing::OnMouseWheel(double, double yoffset) {
    moveSpeed = std::clamp(moveSpeed * std::pow(1.2f, static_cast<float>(yoffset)), 2.f, 180.f);
}
