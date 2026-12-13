#include "pch.h"
#include "game.h"
#include "scene_bugs.h"
#include "scene_menu.h"

namespace {
    constexpr xx::RGBA8 accent{179, 233, 140, 255}, muted{151, 171, 187, 255};
}

namespace bugs {
    XY BugBody::GenRndPos(xx::Rnd& rnd, float radius, float safeRadius) const {
        float len = radius - safeRadius;
        float radius_1 = 1 / radius;
        auto r = std::sqrt(rnd.Next<float>() * (len * radius_1) + safeRadius * radius_1) * radius;
        auto a = rnd.Next<float>(xx::gNPI, xx::gPI);
        auto p = pos + XY{ std::cos(a) * r, std::sin(a) * r };
        // map edge limit
        if (p.x < Cfg::mapEdgeMin.x || p.x >= Cfg::mapEdgeMax.x
            || p.y < Cfg::mapEdgeMin.y || p.y >= Cfg::mapEdgeMax.y) {
            return Cfg::mapSize_2;
        }
        return p;
    }

    void BugBody::Update(xx::Rnd& rnd, xx::Grid2dCircle<BugBody*>& grid) {
        if (prev) {
            // is body: follow prev
            auto& p = *prev.TryGetPointer();
            auto v = p.pos - pos;
            auto distance = std::sqrt(v.x * v.x + v.y * v.y);
            if (auto d = distance - cDistance; d > 0) {
                auto inc = v / distance * std::min(d, cSpeed);
                pos += inc;
                grid.Update(nodeIndex, this);
            }
            return;
        }
        // is head: select random pos & gogogo
        if (!hasTarget) {
            tarPos = GenRndPos(rnd, 300, 50);
            hasTarget = true;
        }
        auto v = tarPos - pos;
        auto r = std::atan2(v.y, v.x);
        xx::AngleStep(radians, r, cMinRadians);
        if (v.x * v.x + v.y * v.y > cSpeed * cSpeed) {
            pos += XY{ std::cos(radians), std::sin(radians) } * cSpeed;
        } else {
            pos = tarPos;
            hasTarget = false;
        }
        grid.Update(nodeIndex, this);
    }
}

XY SceneBugs::ToScreen(XY logicPos) const {
    return (logicPos - camOriginal) * (viewScale * gg.scale);
}

XY SceneBugs::ToLogic(XY screenPos) const {
    return screenPos / (viewScale * gg.scale) + camOriginal;
}

void SceneBugs::Init() {
    grid.Init(bugs::Cfg::physCellSize, bugs::Cfg::physNumRows, bugs::Cfg::physNumCols, 1024);
    rdd.Init(128, bugs::Cfg::physCellSize);
    camOriginal = bugs::Cfg::mapSize_2;
    viewScale = std::clamp(float(gg.bugsZoom), bugs::Cfg::viewScale.from, bugs::Cfg::viewScale.to);
    mouseHitRange = 50;
    lastCount = -1;
    gg.CoutN(std::format("Bugs scene: map {} x {}, grid {} x {} cells of {}",
        bugs::Cfg::mapSize.x, bugs::Cfg::mapSize.y, bugs::Cfg::physNumCols, bugs::Cfg::physNumRows,
        bugs::Cfg::physCellSize));

    ui.Emplace()->InitRoot(gg.scale);
    ui->Make<xx::Label>()->Init(1, {-540, 350}, gg.a5, 27, accent).SetText("BUGS");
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
    button({-540, 100}, "+10000", [this] {
        for (int32_t i = 0; i < 10000; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
    });
    button({-540, -330}, "Menu", [] { gg.SwitchScene<SceneMenu>(); });

    ui->Make<xx::Label>()->Init(1, {0, 365}, gg.a5, 16, muted)
        .SetText("zoom: mouse wheel / Z / X   resize hit area: A / D   move map: mouse right button   hit bug: mouse left button");
    countLabel = ui->Make<xx::Label>();
    countLabel->Init(1, {0, -370}, gg.a5, 16, xx::RGBA8_Green).SetText("total item count = 0");

    // Same headless budget as the compute scene, so both can be compared directly.
    for (int i = 0; i < gg.bugsChains; ++i) CreateBug(bugs::Cfg::mapSize_2, rnd.Next<int32_t>(10, 200));
}

void SceneBugs::CreateBug(XY const& headPos, int32_t len) {
    auto add = [this](xx::Shared<bugs::BugBody> const& o) {
        o->index = int32_t(bugs.size());
        bugs.push_back(o);
        grid.Add(o->nodeIndex, o.pointer);
    };
    auto head = xx::MakeShared<bugs::BugBody>();
    head->pos = headPos;
    head->radians = -xx::gPI * 0.5f;
    add(head);
    xx::Shared<bugs::BugBody> prev = head;
    for (int32_t i = 0; i < len; ++i) {
        auto o = xx::MakeShared<bugs::BugBody>();
        o->pos = prev->pos + XY{ 0, bugs::BugBody::cDistance };
        o->head = head;
        o->prev = prev;
        add(o);
        prev = o;
    }
    auto tail = xx::MakeShared<bugs::BugBody>();
    tail->pos = prev->pos + XY{ 0, bugs::BugBody::cDistance };
    tail->head = head;
    tail->prev = prev;
    tail->isTail = true;
    add(tail);
}

void SceneBugs::ClearBugs() {
    grid.Clear();
    bugs.clear();
}

void SceneBugs::MouseHit() {
    auto p = ToLogic(gg.mousePos);
    auto cri = grid.PosToCRIndex(p);
    hits.clear();
    grid.ForeachByRange(cri.y, cri.x, int32_t(mouseHitRange), rdd, [this, &p](auto& node, float) {
        auto* o = node.value;
        auto d = o->pos - p;
        auto r = mouseHitRange + bugs::BugBody::cRadius;
        if (d.x * d.x + d.y * d.y < r * r) hits.push_back(o);
    });
    for (auto* o : hits) {
        // Cutting a chain: the front part gets a new tail, the rest keeps walking
        // on its own because its prev reference expires with this body.
        if (o->prev) o->prev->isTail = true;
        grid.Remove(o->nodeIndex, o);
        auto last = bugs.back();
        bugs[o->index] = last;
        last->index = o->index;
        bugs.pop_back();
    }
    hits.clear();
}

void SceneBugs::FixedUpdate() {
    if (!gg.uiHandler && bool(gg.mouse[GLFW_MOUSE_BUTTON_LEFT])) MouseHit();
    for (auto& bug : bugs) bug->Update(rnd, grid);
}

void SceneBugs::Update() {
    // scale control
    if (gg.keyboard[GLFW_KEY_Z](0.02f)) {
        viewScale = std::min(viewScale + .1f, bugs::Cfg::viewScale.to);
    } else if (gg.keyboard[GLFW_KEY_X](0.02f)) {
        viewScale = std::max(viewScale - .1f, bugs::Cfg::viewScale.from);
    }

    // resize mouse hit area size
    if (gg.keyboard[GLFW_KEY_D](0.01f)) {
        if (mouseHitRange > bugs::Cfg::mouseHitRadius.from) mouseHitRange -= 5;
    } else if (gg.keyboard[GLFW_KEY_A](0.01f)) {
        if (mouseHitRange < bugs::Cfg::mouseHitRadius.to) mouseHitRange += 5;
    }

    // move control
    if (!gg.uiHandler) {              // not in ui
        auto rightDown = bool(gg.mouse[GLFW_MOUSE_BUTTON_RIGHT]);
        if (lastRightDown != rightDown) {
            lastRightDown = rightDown;
            if (rightDown) {           // mouse down
                // Anchor both the camera and the pointer at press time. Using the live
                // camera here would re-apply the whole offset on every frame and make
                // the map run away from the pointer.
                dragCamStart = camOriginal;
                dragMouseStart = gg.mousePos;
            } else {                   // mouse up
                dragging = false;
            }
        }
        if (rightDown) {              // mouse down + moved == dragging
            auto d = gg.mousePos - dragMouseStart;
            if (d.x * d.x + d.y * d.y > 16) dragging = true;
        }
        // 1:1 with the pointer: the logic point grabbed at press stays under the cursor.
        // The camera moves against the pointer, so the map itself follows it.
        if (dragging) camOriginal = dragCamStart - (gg.mousePos - dragMouseStart) / (viewScale * gg.scale);
    }

    timePool += std::min(gg.delta, bugs::Cfg::cMaxDelta);
    while (timePool >= bugs::Cfg::cDelta) {
        timePool -= bugs::Cfg::cDelta;
        FixedUpdate();
    }
}

void SceneBugs::Draw() {
    auto scale = viewScale * gg.scale;
    for (auto& bug : bugs) {
        auto& frame = bug->prev ? (bug->isTail ? gg.bugTail : gg.bugBody) : gg.bugHead;
        gg.Quad().DrawFrame(frame, ToScreen(bug->pos), scale * bugs::BugBody::cScale, bug->radians);
    }

    // draw mouse hit area
    gg.Line().DrawCircle(gg.mousePos, mouseHitRange * scale, {}, 100, xx::RGBA8_White);

    auto count = int32_t(bugs.size());
    if (count != lastCount) {
        lastCount = count;
        countLabel->SetText(std::format("total item count = {}", count));
    }
    gg.DrawNode(ui);
}

void SceneBugs::OnResize(bool modeChanged_) {
    if (ui) ui->Resize(gg.scale);
}

void SceneBugs::OnFocus(bool focused_) {
    dragging = false;
}

// Zoom around the pointer: the logic point under the mouse stays where it is.
void SceneBugs::OnMouseWheel(double, double yoffset) {
    if (!std::isfinite(yoffset) || yoffset == 0) return;
    auto zoom = std::clamp(viewScale * float(std::pow(bugs::Cfg::viewScaleStep, yoffset)),
        bugs::Cfg::viewScale.from, bugs::Cfg::viewScale.to);
    if (zoom == viewScale) return;
    camOriginal += gg.mousePos / gg.scale * (1.f / viewScale - 1.f / zoom);
    viewScale = zoom;
}
