#include "pch.h"
#include "game.h"
#include "scene_bugs.h"
#include "scene_menu.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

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
    viewScale = 1.f;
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
    button({-540, -330}, "Menu", [] { gg.SwitchScene<SceneMenu>(); });

    ui->Make<xx::Label>()->Init(1, {0, 365}, gg.a5, 16, muted)
        .SetText("zoom: mouse wheel / Z / X   resize hit area: A / D   move map: mouse right button   hit bug: mouse left button");
    countLabel = ui->Make<xx::Label>();
    countLabel->Init(1, {0, -370}, gg.a5, 16, xx::RGBA8_Green).SetText("total item count = 0");

    if (gg.bugsSmoke) {
        RunSmoke();
        gg.running = false;
    }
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
        auto mp = ToLogic(gg.mousePos);
        if (lastRightDown != rightDown) {
            lastRightDown = rightDown;
            if (rightDown) {           // mouse down
                mouseOffset = mp - camOriginal;
                lastMousePos = gg.mousePos;
            } else {                   // mouse up
                dragging = false;
            }
        }
        if (rightDown) {              // mouse down + moved == dragging
            auto d = lastMousePos - gg.mousePos;
            if (d.x * d.x + d.y * d.y > 16) dragging = true;
        }
        if (dragging) camOriginal = mp - mouseOffset;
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

// In-process validation for --bugs-smoke. No desktop input is used.
void SceneBugs::RunSmoke() {
    int checks{};
    auto check = [&](bool condition, char const* message) {
        ++checks;
        if (!condition) throw std::runtime_error(std::format("Bugs smoke: {}", message));
    };
    auto heads = [&] {
        int32_t n{};
        for (auto& bug : bugs) n += !bug->prev;
        return n;
    };

    rnd.SetSeed(20241213);              // keep the layout reproducible from run to run
    for (int32_t i = 0; i < 100; ++i) CreateBug(bugs::Cfg::mapSize_2, 20);
    check(int32_t(bugs.size()) == 100 * 22 && grid.Count() == 100 * 22,
        "creation stores every head, body and tail in the grid");
    check(heads() == 100, "every chain starts with exactly one head");

    for (int32_t i = 0; i < 600; ++i) FixedUpdate();

    // A body is pulled to exactly cDistance, but positions live at map scale
    // (x up to 52416, ulp ~ 0.002 there), so pos += inc quantizes by a few ulps.
    constexpr float cGapTolerance{ .05f };
    bool finite = true, inside = true, attached = true, indexed = true;
    float maxGap{};
    for (auto& bug : bugs) {
        finite &= std::isfinite(bug->pos.x) && std::isfinite(bug->pos.y) && std::isfinite(bug->radians);
        inside &= bug->pos.x >= 0 && bug->pos.x < bugs::Cfg::mapSize.x
            && bug->pos.y >= 0 && bug->pos.y < bugs::Cfg::mapSize.y;
        indexed &= grid.ValueAt(bug->nodeIndex) == bug.pointer;
        if (auto* p = bug->prev.TryGetPointer()) {
            auto d = p->pos - bug->pos;
            auto gap = std::hypot(d.x, d.y);
            maxGap = std::max(maxGap, gap);
            attached &= gap <= bugs::BugBody::cDistance + cGapTolerance;
        }
    }
    check(finite, "all transforms stay finite");
    check(inside, "every body stays inside the map");
    check(attached, "bodies keep the fixed distance to their parent");
    check(indexed, "every body still occupies its own grid node");

    auto moved = bugs.front()->pos - bugs::Cfg::mapSize_2;
    check(std::hypot(moved.x, moved.y) > 1, "heads actually walk");

    // Cut a freshly created straight chain, far away from the wandering crowd, so the
    // outcome does not depend on where the random chains happen to be after 600 steps.
    CreateBug(XY{ 2000, 2000 }, 20);                      // head + 20 bodies + tail
    auto const first = int32_t(bugs.size()) - 22;
    auto target = bugs[first + 10].pointer;               // middle body: has prev and successors

    // (body, prev) pairs before the hit, to check the cut semantics afterwards
    std::vector<std::pair<bugs::BugBody*, bugs::BugBody*>> links;
    links.reserve(bugs.size());
    for (auto& bug : bugs) links.emplace_back(bug.pointer, bug->prev.TryGetPointer());

    auto headsBefore = heads();
    auto countBefore = int32_t(bugs.size());
    mouseHitRange = bugs::Cfg::mouseHitRadius.from;
    gg.mousePos = ToScreen(target->pos);
    MouseHit();
    auto removed = countBefore - int32_t(bugs.size());
    check(removed > 0, "a hit removes the bodies inside the range");
    check(grid.Count() == int32_t(bugs.size()), "grid and container stay in sync after removal");

    std::unordered_set<bugs::BugBody*> alive;
    alive.reserve(bugs.size());
    for (auto& bug : bugs) alive.insert(bug.pointer);
    bool linksOk = true;
    int32_t newHeads{}, removedHeads{};
    for (auto& [body, prev] : links) {
        auto prevAlive = prev && alive.contains(prev);
        if (!alive.contains(body)) {
            removedHeads += !prev;
            continue;
        }
        linksOk &= bool(body->prev) == prevAlive;
        newHeads += prev && !prevAlive;       // parent was removed -> this body is a head now
    }
    check(linksOk, "a body keeps its parent link exactly while that parent is alive");
    check(newHeads > 0, "cutting a chain in the middle leaves the back part as a new chain");
    check(heads() == headsBefore - removedHeads + newHeads, "head count follows the cuts");

    bool stillIndexed = true;
    for (auto& bug : bugs) stillIndexed &= grid.ValueAt(bug->nodeIndex) == bug.pointer;
    check(stillIndexed, "surviving bodies keep valid grid nodes");

    // wheel zoom: keeps the logic point under the pointer, ignores empty offsets, clamps
    gg.mousePos = XY{ 123, -45 };
    auto const logicBefore = ToLogic(gg.mousePos);
    auto const scaleBefore = viewScale;
    OnMouseWheel(0, 1);
    check(viewScale > scaleBefore, "wheel up zooms in");
    auto const logicAfter = ToLogic(gg.mousePos);
    check(std::hypot(logicAfter.x - logicBefore.x, logicAfter.y - logicBefore.y) < .1f,
        "wheel zoom keeps the logic point under the pointer");
    auto const scaleAfter = viewScale;
    OnMouseWheel(0, 0);
    OnMouseWheel(0, std::numeric_limits<double>::quiet_NaN());
    check(viewScale == scaleAfter, "empty wheel offsets are ignored");
    for (int32_t i = 0; i < 200; ++i) OnMouseWheel(0, 1);
    check(viewScale == bugs::Cfg::viewScale.to, "wheel zoom in stops at the maximum scale");
    for (int32_t i = 0; i < 400; ++i) OnMouseWheel(0, -1);
    check(viewScale == bugs::Cfg::viewScale.from, "wheel zoom out stops at the minimum scale");

    Draw();
    gg.ShaderEnd();
    gg.CoutN(std::format("Bugs smoke: {} checks passed; maxGap={} removed={} newHeads={} remaining={} heads={}",
        checks, maxGap, removed, newHeads, bugs.size(), heads()));
    xx::CoutFlush();
}
