#include "pch.h"
#include "game.h"
#include "scene_bugs_gpu.h"
#include "scene_menu.h"
#include "scene_bugs.h"
#include "bugs_gpu_smoke.h"
#include <algorithm>

namespace {
    constexpr auto accent = 0xB3E98C_rgb, muted = 0x97ABBB_rgb;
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
    solver.opaqueDraw = gg.bugsNoBlend;
    solver.depthCull = gg.bugsDepth;
    camOriginal = bugs::Cfg::mapSize_2;
    viewScale = std::clamp(float(gg.bugsZoom), bugs::Cfg::viewScale.from, bugs::Cfg::viewScale.to);
    mouseHitRange = 50;
    lastCount = -1;
    kinds.reserve(1 << 16);
    runs.reserve(1024);
    gg.CoutN(std::format("Bugs GPU scene: compute solver, {} body slots, {} chains, one instanced draw call",
        bugs_gpu::MaxBodies, bugs_gpu::InitialRuns));

    ui.Emplace()->InitRoot(gg.scale);
    ui->Make<xx::Label>()->Init(1, {-540, 350}, gg.a5, 27, accent).SetText("BUGS (GPU)");
    auto button = [&](XY position, std::string_view text, std::function<void()> clicked) {
        auto control = ui->Make<xx::LabelButton>();
        control->Init(2, position, gg.a5, 22, text);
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
    button({-540, 100}, "+10000", [this] {
        for (int32_t i = 0; i < 10000; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
    });
    // Depth rejection is a look-and-speed trade, so it gets a checkbox next to the
    // spawn buttons: overlapping sprites are shaded once, and the sprite drawn
    // first wins where two of them cover the same pixel.
    // The checkbox row derives its text size from the box height minus the default padding, so
    // the height has to carry that padding on top of the wanted font size.
    auto checkPadding = gg.uiDefaults.labelButton.paddings.TopBottom();
    auto depth = ui->Make<PhysCheckBox>();
    depth->InitRow(2, {-500, 40}, gg.a5, {200, 22 + checkPadding}, solver.depthCull, "depth cull", gg.uiDefaults.labelButton);
    depthCheck = depth;
    depthCheck->onValueChanged = [this](bool value) { SetDepthCull(value); };
    SetDepthCull(solver.depthCull);

    button({-540, -330}, "Menu", [] { gg.SwitchScene<SceneMenu>(); });

    ui->Make<xx::Label>()->Init(1, {0, 365}, gg.a5, 16, muted)
        .SetText("zoom: mouse wheel / Z / X   resize hit area: A / D   move map: mouse right button   hit bug: mouse left button");
    countLabel = ui->Make<xx::Label>();
    countLabel->Init(1, {0, -370}, gg.a5, 16, 0x00FF00_rgb).SetText("total item count = 0");

    // Optional headless budget: --bugs-chains fills the solver before the first frame.
    for (int i = 0; i < gg.bugsChains; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
    FlushStructure();
}

void SceneBugsGpu::SetDepthCull(bool enabled) {
    auto supported = xx::DX12DepthTestSupported();
    solver.depthCull = enabled && supported;
    if (!supported) {
        // The widget is created checked or unchecked once, so leave it visibly off
        // and disabled instead of pretending it can be switched.
        depthCheck->SetValue(false);
        depthCheck->enabled = false;
        depthCheck->At<xx::Label>(1).SetText("depth cull (unavailable)");
        depthCheck->FillTransRecursive();
        gg.CoutN("Bugs GPU scene: no usable depth format on this device, depth culling unavailable");
    }
    else gg.CoutN(solver.depthCull ? "Bugs GPU scene: depth culling on, each pixel is shaded once"
        : "Bugs GPU scene: depth culling off, sprites blend in draw order");
}

bool SceneBugsGpu::CreateBug(XY const& headPos, int32_t len) {
    auto count = uint32_t(std::max(len, 0) + 2);
    if (bodyCount + count > bugs_gpu::MaxBodies) {
        // Cut bodies leave their slots behind, so a long session fills the buffer
        // while only a fraction of it is alive. Pull the alive chains down once per
        // frame and retry before declaring the scene full.
        constexpr uint32_t cMinReclaim = 1u << 16;
        if (!reclaimTried && bodyCount - aliveBodies >= cMinReclaim && aliveBodies + count <= bugs_gpu::MaxBodies) {
            reclaimTried = true;
            CompactSlots();
        }
        if (bodyCount + count > bugs_gpu::MaxBodies) {
            capacityReached = true;
            return false;
        }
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

// Compaction reads the whole used state range back in chunks and re-uploads only
// the alive bodies, so bodyCount follows the live count again. Called at most once
// per frame, and only when it frees a meaningful number of slots.
void SceneBugsGpu::CompactSlots() {
    if (!bodyCount || aliveBodies >= bodyCount) return;
    FlushStructure();                       // pending creates must reach the GPU first
    auto compacted = solver.Compact(runs, kinds);
    runs = std::move(compacted.runs);
    kinds = std::move(compacted.kinds);
    bodyCount = compacted.bodyCount;
    pending.clear();
    pendingStart = bodyCount;
    bodiesDirty = structureDirty = false;
    capacityReached = capacityLogged = lastCapacity = false;
    gg.CoutN(std::format("Bugs GPU scene: compacted slots down to {} live bodies", bodyCount));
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
//
// A readback can carry up to MaxHits cuts, so the batch is applied in one sweep:
// every chain is split by the (sorted, unique) cuts that fall inside it. Doing an
// insert per hit would cost O(runs) each and stall the frame on dense clusters.
void SceneBugsGpu::ApplyCuts(std::vector<uint32_t> const& slots) {
    if (slots.empty() || runs.empty()) return;
    // A hit readback is one fixed step old, so the same slot can appear twice.
    std::vector<uint32_t> cuts = slots;
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    std::vector<bugs_gpu::Run> merged;
    merged.reserve(runs.size() + cuts.size());
    size_t next = 0;
    bool changed{};
    for (auto const& run : runs) {
        auto end = run.start + run.count;
        while (next < cuts.size() && cuts[next] < run.start) ++next;
        auto firstCut = next;
        while (next < cuts.size() && cuts[next] < end) ++next;
        if (firstCut == next) {                 // chain untouched
            merged.push_back(run);
            continue;
        }
        changed = true;
        auto segmentStart = run.start;
        for (auto i = firstCut; i < next; ++i) {
            auto cut = cuts[i];
            kinds[cut] = 3;
            --aliveBodies;
            if (cut > segmentStart) {
                merged.push_back({segmentStart, cut - segmentStart});
                // A one-body piece stays a head when it sits behind a cut; only a
                // piece that starts at the chain start keeps the tail sprite.
                if (cut - segmentStart > 1 || segmentStart == run.start) kinds[cut - 1] = 2;
            }
            segmentStart = cut + 1;
            if (segmentStart < end) kinds[segmentStart] = 0;
        }
        if (segmentStart < end) merged.push_back({segmentStart, end - segmentStart});
    }
    if (!changed) return;
    runs = std::move(merged);
    structureDirty = true;
}

void SceneBugsGpu::Update() {
    if (!ui) return;
    reclaimTried = false;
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

    gg.Line().DrawCircle(gg.mousePos, mouseHitRange * scale, {}, 100, 0xFFFFFF_rgb);

    auto count = int32_t(aliveBodies);
    if (count != lastCount || capacityReached != lastCapacity) {
        lastCount = count;
        lastCapacity = capacityReached;
        countLabel->SetText(capacityReached
            ? std::format("total item count = {} / {} (capacity reached)", count, bugs_gpu::MaxBodies)
            : std::format("total item count = {}", count));
        if (capacityReached && !capacityLogged) {
            capacityLogged = true;
            gg.CoutN(std::format("Bugs GPU scene: body capacity reached ({} slots); "
                "compaction could not free enough, clear the scene to keep adding", bugs_gpu::MaxBodies));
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
