#include "pch.h"
#include "game.h"
#include "scene_bugs_gpu.h"
#include "scene_menu.h"
#include "scene_bugs.h"
#include "bugs_gpu_smoke.h"
#include <algorithm>

namespace {
    constexpr xx::RGBA8 accent{179, 233, 140, 255}, muted{151, 171, 187, 255};
}

XY SceneBugsGpu::ToScreen(XY logicPos) const {
    return (logicPos - camOriginal) * (viewScale * gg.scale);
}

XY SceneBugsGpu::ToLogic(XY screenPos) const {
    return screenPos / (viewScale * gg.scale) + camOriginal;
}

void SceneBugsGpu::Init() {
    if (gg.bugsGpuSmoke) {
        bugs::RunGpuSmoke(gg);
        gg.running = false;
        return;
    }
    solver.Init();
    camOriginal = bugs::Cfg::mapSize_2;
    viewScale = 1.f;
    mouseHitRange = 50;
    lastCount = -1;
    kinds.reserve(1 << 16);
    runs.reserve(1024);
    gg.CoutN(std::format("Bugs GPU scene: compute solver, {} body slots, {} chains, one instanced draw call",
        bugs_gpu::MaxBodies, bugs_gpu::MaxRuns));

    ui.Emplace()->InitRoot(gg.scale);
    ui->Make<xx::Label>()->Init(1, {-540, 350}, gg.a5, 27, accent).SetText("BUGS (GPU)");
    auto button = [&](XY position, std::string_view text, std::function<void()> clicked) {
        auto control = ui->Make<xx::LabelButton>();
        control->Init(2, position, gg.a5, 22).SetTextFTR(text);
        control->onClicked = std::move(clicked);
    };
    button({-540, 300}, "clear", [this] { ClearBugs(); });
    button({-540, 250}, "+1", [this] { CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200)); });
    button({-540, 200}, "+100", [this] {
        for (int32_t i = 0; i < 100; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
    });
    button({-540, 150}, "+1000", [this] {
        for (int32_t i = 0; i < 1000; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
    });
    button({-540, -330}, "Menu", [] { gg.SwitchScene<SceneMenu>(); });

    ui->Make<xx::Label>()->Init(1, {0, 365}, gg.a5, 16, muted)
        .SetText("zoom: mouse wheel / Z / X   resize hit area: A / D   move map: mouse right button   hit bug: mouse left button");
    countLabel = ui->Make<xx::Label>();
    countLabel->Init(1, {0, -370}, gg.a5, 16, xx::RGBA8_Green).SetText("total item count = 0");

    // Optional headless budget: --bugs-chains fills the solver before the first frame.
    for (int i = 0; i < gg.bugsChains; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
    FlushStructure();
}

bool SceneBugsGpu::CreateBug(XY const& headPos, int32_t len) {
    auto count = uint32_t(std::max(len, 0) + 2);
    if (bodyCount + count > bugs_gpu::MaxBodies || runs.size() + 1 > bugs_gpu::MaxRuns) {
        capacityReached = true;
        return false;
    }
    auto start = bodyCount;
    auto first = pending.size();
    pending.resize(first + count);
    auto* out = pending.data() + first;
    out[0] = {float(headPos.x), float(headPos.y), -xx::gPI * .5f, 0.f, 0, 0, 0, 0};
    for (uint32_t i = 1; i < count; ++i)
        out[i] = {out[i - 1].x, out[i - 1].y + bugs::BugBody::cDistance, 0.f, 0.f, 0, 0, 0, 0};

    kinds.resize(bodyCount + count, 1);
    kinds[start] = 0;
    kinds[start + count - 1] = 2;
    runs.push_back({start, count});
    bodyCount += count;
    aliveBodies += count;
    bodiesDirty = structureDirty = true;
    return true;
}

void SceneBugsGpu::ClearBugs() {
    runs.clear();
    kinds.clear();
    pending.clear();
    bodyCount = pendingStart = aliveBodies = 0;
    capacityReached = capacityLogged = lastCapacity = false;
    bodiesDirty = false;
    structureDirty = true;
    FlushStructure();
}

void SceneBugsGpu::FlushStructure() {
    if (bodiesDirty) {
        solver.UploadBodies(pendingStart, pending);
        pendingStart += uint32_t(pending.size());
        pending.clear();
        bodiesDirty = false;
    }
    if (structureDirty) {
        solver.SetRuns(runs);
        solver.SetKinds(std::span(kinds.data(), kinds.size()));
        structureDirty = false;
    }
}

// Mirrors SceneBugs::MouseHit: the hit body disappears, its predecessor becomes
// a tail and its successor loses prev, so it starts wandering as a new head.
void SceneBugsGpu::ApplyCuts(std::vector<uint32_t> const& slots) {
    if (runs.size() >= bugs_gpu::MaxRuns) return;
    bool changed{};
    for (auto slot : slots) {
        auto it = std::upper_bound(runs.begin(), runs.end(), slot,
            [](uint32_t value, bugs_gpu::Run const& run) { return value < run.start; });
        if (it == runs.begin()) continue;
        auto index = size_t(it - runs.begin() - 1);
        auto& run = runs[index];
        if (slot < run.start || slot >= run.start + run.count) continue;
        if (kinds[slot] == 3) continue;
        auto front = slot - run.start;
        auto back = run.count - front - 1;
        kinds[slot] = 3;
        --aliveBodies;
        if (!front && !back) {
            runs.erase(runs.begin() + index);
        } else if (!front) {
            run.start = slot + 1;
            run.count = back;
            kinds[run.start] = 0;
        } else if (!back) {
            run.count = front;
            kinds[slot - 1] = 2;
        } else {
            run.count = front;
            kinds[slot - 1] = 2;
            runs.insert(runs.begin() + index + 1, {slot + 1, back});
            kinds[slot + 1] = 0;
        }
        changed = true;
    }
    if (changed) structureDirty = true;
}

void SceneBugsGpu::Update() {
    if (!ui) return;
    if (gg.keyboard[GLFW_KEY_Z](0.02f)) {
        viewScale = std::min(viewScale + .1f, bugs::Cfg::viewScale.to);
    } else if (gg.keyboard[GLFW_KEY_X](0.02f)) {
        viewScale = std::max(viewScale - .1f, bugs::Cfg::viewScale.from);
    }

    if (gg.keyboard[GLFW_KEY_D](0.01f)) {
        if (mouseHitRange > bugs::Cfg::mouseHitRadius.from) mouseHitRange -= 5;
    } else if (gg.keyboard[GLFW_KEY_A](0.01f)) {
        if (mouseHitRange < bugs::Cfg::mouseHitRadius.to) mouseHitRange += 5;
    }

    if (!gg.uiHandler) {
        auto rightDown = bool(gg.mouse[GLFW_MOUSE_BUTTON_RIGHT]);
        if (lastRightDown != rightDown) {
            lastRightDown = rightDown;
            if (rightDown) {
                // Anchor both the camera and the pointer at press time. Using the live
                // camera here would re-apply the whole offset on every frame and make
                // the map run away from the pointer.
                dragCamStart = camOriginal;
                dragMouseStart = gg.mousePos;
            } else {
                dragging = false;
            }
        }
        if (rightDown) {
            auto d = gg.mousePos - dragMouseStart;
            if (d.x * d.x + d.y * d.y > 16) dragging = true;
        }
        // 1:1 with the pointer: the logic point grabbed at press stays under the cursor.
        // The camera moves against the pointer, so the map itself follows it.
        if (dragging) camOriginal = dragCamStart - (gg.mousePos - dragMouseStart) / (viewScale * gg.scale);
    }

    // One hit test per rendered frame, not per fixed step: every readback waits
    // for the GPU, so batching the click keeps the solve pipeline busy.
    bool hitQueued = !gg.uiHandler && bool(gg.mouse[GLFW_MOUSE_BUTTON_LEFT]);
    auto mouse = ToLogic(gg.mousePos);

    FlushStructure();
    timePool += std::min(gg.delta, bugs::Cfg::cMaxDelta);
    while (timePool >= bugs::Cfg::cDelta) {
        timePool -= bugs::Cfg::cDelta;
        bool hitThisStep = hitQueued;
        hitQueued = false;
        solver.Step(mouse, hitThisStep ? mouseHitRange : 0.f);
        if (hitThisStep) {
            auto hits = solver.TakeHits();
            if (!hits.empty()) {
                ApplyCuts(hits);
                FlushStructure();
            }
        }
    }
}

void SceneBugsGpu::Draw() {
    if (!ui) return;
    // A UI button can append or cut chains after Update ran; upload before drawing
    // so the instanced pass never reads slots that were just created.
    FlushStructure();
    auto scale = viewScale * gg.scale;
    solver.Draw(bodyCount, gg.bugHead, gg.bugBody, gg.bugTail, XY{} - camOriginal * scale, scale);

    gg.Line().DrawCircle(gg.mousePos, mouseHitRange * scale, {}, 100, xx::RGBA8_White);

    auto count = int32_t(aliveBodies);
    if (count != lastCount || capacityReached != lastCapacity) {
        lastCount = count;
        lastCapacity = capacityReached;
        countLabel->SetText(capacityReached
            ? std::format("total item count = {} / {} (capacity reached)", count, bugs_gpu::MaxBodies)
            : std::format("total item count = {}", count));
        if (capacityReached && !capacityLogged) {
            capacityLogged = true;
            gg.CoutN(std::format("Bugs GPU scene: body capacity reached ({} slots, {} chains); "
                "clear the scene to keep adding", bugs_gpu::MaxBodies, bugs_gpu::MaxRuns));
        }
    }
    gg.DrawNode(ui);
}

void SceneBugsGpu::OnResize(bool modeChanged_) {
    if (ui) ui->Resize(gg.scale);
}

void SceneBugsGpu::OnFocus(bool focused_) {
    dragging = false;
}

void SceneBugsGpu::OnMouseWheel(double, double yoffset) {
    if (!std::isfinite(yoffset) || yoffset == 0) return;
    auto zoom = std::clamp(viewScale * float(std::pow(bugs::Cfg::viewScaleStep, yoffset)),
        bugs::Cfg::viewScale.from, bugs::Cfg::viewScale.to);
    if (zoom == viewScale) return;
    camOriginal += gg.mousePos / gg.scale * (1.f / viewScale - 1.f / zoom);
    viewScale = zoom;
}
