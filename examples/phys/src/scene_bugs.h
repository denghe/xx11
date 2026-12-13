#pragma once
#include "pch.h"
#include <xx_grid2d_circle.h>
#include <vector>

// Ported from C:/Codes/xx_examples/_1_bugs (2024 xx2d API).
//  - old xx::SpaceGrid<BugBody>            -> xx::Grid2dCircle<BugBody*> (node index kept in BugBody)
//  - old xx::SpaceGridWeak<BugBody>        -> xx::Weak<BugBody>
//  - old xx::RotateControl::Step           -> xx::AngleStep
//  - old coroutine / COR_ state machine    -> plain per-step branch (same behaviour)
//  - old xx::Camera                        -> explicit logic <-> screen transform (the current
//                                             xx::Camera flips Y, the quad shader is y-up)
namespace bugs {
    struct Cfg {
        static constexpr float fps{ 60 };
        static constexpr float cDelta{ 1.f / fps };
        static constexpr float cMaxDelta{ .1f };
        static constexpr float maxItemSize{ 32 };

        static constexpr int32_t physCellSize{ 32 };             // need >= max item size
        static constexpr int32_t physNumRows{ 1024 };
        static constexpr int32_t physNumCols{ int32_t(physNumRows * 1.6f) };   // design 1280 x 800

        static constexpr XY mapSize{ float(physNumCols * physCellSize), float(physNumRows * physCellSize) };
        static constexpr XY mapSize_2{ mapSize.x / 2, mapSize.y / 2 };
        static constexpr XY mapEdgeMin{ maxItemSize * 5, maxItemSize * 5 };
        static constexpr XY mapEdgeMax{ mapSize - mapEdgeMin };

        static constexpr xx::FromTo<float> mouseHitRadius{ 20, 500 };
        static constexpr xx::FromTo<float> viewScale{ .1f, 5.f };
        static constexpr float viewScaleStep{ 1.15f };     // per wheel notch
    };

    struct BugBody {
        static constexpr float cScale{ 1 };
        static constexpr float cRadius{ 16 };
        static constexpr float cSpeed{ 300.f / Cfg::fps };
        static constexpr float cDistance{ 10.f };
        static constexpr float cMinRadians{ xx::g2PI / 32.f };

        XY pos{}, tarPos{};
        bool isTail{};
        bool hasTarget{};            // replaces the coroutine's "pick a target" state
        float radians{};
        int32_t nodeIndex{ -1 };     // grid node
        int32_t index{ -1 };         // slot in SceneBugs::bugs
        xx::Weak<BugBody> head, prev;

        XY GenRndPos(xx::Rnd& rnd, float radius, float safeRadius) const;
        void Update(xx::Rnd& rnd, xx::Grid2dCircle<BugBody*>& grid);
    };
}

struct SceneBugs : xx::SceneBase {
    xx::Shared<xx::Node> ui;
    xx::Shared<xx::Label> countLabel;
    xx::Rnd rnd;
    xx::Grid2dCircle<bugs::BugBody*> grid;
    xx::SpaceGridRingDiffuseData rdd;      // for grid.ForeachByRange
    std::vector<xx::Shared<bugs::BugBody>> bugs;
    std::vector<bugs::BugBody*> hits;

    XY camOriginal{ bugs::Cfg::mapSize_2 };
    float viewScale{ 1.f };
    float mouseHitRange{ 50 };

    float timePool{};
    bool dragging{}, lastRightDown{};
    XY dragCamStart{}, dragMouseStart{};   // press-time anchors for the right-button map drag
    int32_t lastCount{ -1 };

    void Init();
    void Update() override;
    void Draw() override;
    void OnResize(bool modeChanged_) override;
    void OnFocus(bool focused_) override;
    void OnMouseWheel(double xoffset, double yoffset) override;

    void CreateBug(XY const& headPos, int32_t len);
    void ClearBugs();
    void MouseHit();
    void FixedUpdate();
    XY ToScreen(XY logicPos) const;
    XY ToLogic(XY screenPos) const;
};
