#include "pch.h"
#include "game.h"
#include "scene_meshing.h"

namespace {
    namespace colors {
        using namespace xx::literals;
        constexpr auto textPrimary = 0xFFFFFF_rgb;
        constexpr auto textSecondary = 0xB5C7D7_rgb;
        constexpr auto accent = 0xFFCF75_rgb;
        constexpr auto panel = 0x0A1017EB_rgba;
    }

    int HeightAt(int x, int z) {
        return 8 + static_cast<int>((std::sin(z / 18.f) + 1.f) * 11.f)
                 + static_cast<int>((std::sin(x / 14.f) + 1.f) * 11.f);
    }

    meshing::Float3 Forward(float yaw, float pitch) {
        auto c = std::cos(pitch);
        return {c * std::sin(yaw), std::sin(pitch), c * std::cos(yaw)};
    }
}

void SceneMeshing::Init() {
    std::array<int, WorldWidth> heightsX, heightsZ;
    for (int x = 0; x < WorldWidth; ++x)
        heightsX[x] = static_cast<int>((std::sin(x / 14.f) + 1.f) * 11.f);
    for (int z = 0; z < WorldWidth; ++z)
        heightsZ[z] = 8 + static_cast<int>((std::sin(z / 18.f) + 1.f) * 11.f);
    std::vector<int> heights(static_cast<std::size_t>(WorldWidth) * WorldWidth);
    for (int z = 0; z < WorldWidth; ++z) {
        for (int x = 0; x < WorldWidth; ++x) {
            heights[x + static_cast<std::size_t>(z) * WorldWidth] = heightsX[x] + heightsZ[z];
        }
    }
    world.InitializeHeightmap(heights);
    wireframe = gg.startWireframe;
    ResetCamera();
    ui.Emplace()->InitRoot(gg.scale);
    auto label = [&](float fontSize, xx::RGBA8 color = colors::textPrimary) {
        auto p = ui->Make<xx::Label>();
        p->Init(1, {}, gg.a7, fontSize, color);
        return p;
    };
    title = label(28.f);
    title->SetText("VOXEL TERRAIN");
    subtitle = label(17.f, colors::textSecondary);
    subtitle->SetText(std::format("{} x {} x {}  /  {}-cube chunks  /  enkiTS meshing",
        WorldWidth, WorldHeight, WorldWidth, meshing::Chunk::Size));
    counts = label(17.f);
    workStats = label(17.f, colors::accent);
    timings = label(16.f, colors::textSecondary);
    autoEditButton = ui->Make<xx::LabelButton>();
    autoEditButton->Init(3, {}, gg.a7, 18.f, "Auto edit: OFF [F]");
    autoEditButton->onClicked = [this] { ToggleAutoEdit(); };
    movementHelp = label(16.f);
    movementHelp->SetText("WASD move   Q / E down / up   Shift sprint");
    cameraHelp = label(16.f);
    cameraHelp->SetText("Right-drag / arrows look   Wheel speed   R reset view");
    actionsHelp = label(16.f);
    actionsHelp->SetText("F auto edit   T center tower   Space wireframe   Esc menu");
    if (gg.startAutoEdit) ToggleAutoEdit();
    LayoutUI();
}

void SceneMeshing::ResetCamera() {
    float const scale = WorldWidth / 256.f;
    camera.position = {368.f * scale, 250.f * scale, 368.f * scale};
    camera.nearPlane = 0.1f * scale;
    camera.farPlane = 2000.f * scale;
    yaw = -2.35619449f;
    pitch = -0.58f;
    moveSpeed = 96.f * scale;
    looking = false;
    nextStatsTime = 0.f;
}

void SceneMeshing::ToggleTower() {
    tower = !tower;
    // Keep the center tower independent of the automatic row editor.
    for (int z = WorldWidth / 2 - 4; z < WorldWidth / 2 + 4; ++z) {
        for (int x = WorldWidth / 2 - 4; x < WorldWidth / 2 + 4; ++x) {
            for (int y = HeightAt(x, z); y < 88; ++y) {
                world.SetVoxel(x, y, z, tower ? 2 : 0);
            }
        }
    }
    nextStatsTime = 0.f;
}

void SceneMeshing::EditAutoRow(bool final) {
    int const seamZ = (nextAutoRow + 1) * meshing::Chunk::Size;
    // A narrow intermediate footprint and the full footprint touch the same
    // seam chunks. The second frame invalidates submitted work through actual
    // geometry changes, then a quiet interval lets the current mesh appear.
    int const radius = final ? 4 : 2;
    for (int column = 1; column <= AutoRows; ++column) {
        int const seamX = column * meshing::Chunk::Size;
        if (seamX == WorldWidth / 2 && seamZ == WorldWidth / 2) continue;
        for (int z = seamZ - radius; z < seamZ + radius; ++z)
            for (int x = seamX - radius; x < seamX + radius; ++x)
                for (int y = HeightAt(x, z); y < 88; ++y)
                    world.SetVoxel(x, y, z, autoRowRaised[nextAutoRow] ? 3 : 0);
    }
}

void SceneMeshing::ToggleAutoEdit() {
    // Finishing an interrupted pair leaves a deliberate final footprint.
    if (autoEditFinishing) {
        EditAutoRow(true);
        autoEditFinishing = false;
        nextAutoRow = (nextAutoRow + 1) % AutoRows;
    }
    autoEditing = !autoEditing;
    autoEditElapsed = 0.2;
    autoEditButton->SetTextFTR(autoEditing ? "Auto edit: ON  [F]" : "Auto edit: OFF [F]");
    nextStatsTime = 0.f;
}

void SceneMeshing::UpdateAutoEdit(float delta) {
    if (!autoEditing) return;
    if (autoEditFinishing) {
        EditAutoRow(true);
        autoEditFinishing = false;
        nextAutoRow = (nextAutoRow + 1) % AutoRows;
        return;
    }
    autoEditElapsed += delta;
    if (autoEditElapsed < 0.2) return;
    autoEditElapsed = 0.0; // No catch-up bursts after a slow frame or pause.
    autoRowRaised[nextAutoRow] = !autoRowRaised[nextAutoRow];
    EditAutoRow(false);
    autoEditFinishing = true;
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
        if (gg.keyboard[GLFW_KEY_F].Once()) ToggleAutoEdit();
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
    UpdateAutoEdit(d);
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
    if (stats.meshedChunkCount || stats.discardedChunkCount) {
        lastMeshMilliseconds = stats.meshMilliseconds;
        lastUploadMilliseconds = stats.uploadMilliseconds;
    }
    if (gg.time >= nextStatsTime) {
        counts->SetText(std::format("Chunks: {} / {}   Culled: {}   Vertices: {} / {}",
            stats.drawnChunkCount, stats.chunkCount, stats.culledChunkCount, stats.drawnVertexCount, stats.vertexCount));
        workStats->SetText(std::format("Tasks: {} / {}   Pending chunks: {}   Discarded (total): {}   Auto: {}",
            stats.pendingTaskCount, stats.taskCapacity, stats.pendingChunkCount, stats.discardedChunkTotal, autoEditing ? "ON" : "OFF"));
        timings->SetText(std::format("Mesh {:.2f} ms   Upload {:.2f} ms   FPS {}   Wire {}   Tower {}",
            lastMeshMilliseconds, lastUploadMilliseconds, gg.fps, wireframe ? "ON" : "OFF", tower ? "ON" : "OFF"));
        nextStatsTime = gg.time + 0.1f;
    }

    auto panel = [&](XY position, XY size) {
        gg.Quad().Draw(gg.uiTextInputRect, gg.uiTextInputRect.uvRect, position,
            gg.a7, size / gg.uiTextInputRect.Size(), 0.f, 1.f, colors::panel);
    };
    panel({-gg.windowSize.x * 0.5f + 12.f * gg.scale, gg.windowSize.y * 0.5f - 12.f * gg.scale}, {930.f * gg.scale, 150.f * gg.scale});
    panel({-gg.windowSize.x * 0.5f + 12.f * gg.scale, -gg.windowSize.y * 0.5f + 95.f * gg.scale}, {790.f * gg.scale, 83.f * gg.scale});
    gg.DrawNode(ui);
}

void SceneMeshing::LayoutUI() {
    title->Resize(gg.p7 + XY{24.f, -22.f}, 1.f);
    subtitle->Resize(gg.p7 + XY{24.f, -57.f}, 1.f);
    counts->Resize(gg.p7 + XY{24.f, -83.f}, 1.f);
    workStats->Resize(gg.p7 + XY{24.f, -107.f}, 1.f);
    timings->Resize(gg.p7 + XY{24.f, -133.f}, 1.f);
    autoEditButton->Resize(gg.p7 + XY{680.f, -22.f}, 1.f);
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
    moveSpeed = std::clamp(moveSpeed * std::pow(1.2f, static_cast<float>(yoffset)), 2.f, WorldWidth * 2.f);
}
