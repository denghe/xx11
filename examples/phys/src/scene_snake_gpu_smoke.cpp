#include "pch.h"
#include "game.h"
#include "scene_snake.h"
#include <stdexcept>

// Called only after --snake-gpu-smoke has initialized the real GPU scene and UI.
// Controls are invoked in process; no mouse/keyboard input reaches any desktop.
void SceneSnake::RunGpuControlsSmoke() {
    std::size_t checks{};
    double maximumGap{}, maximumHeadError{};
    auto require = [&](bool condition, std::string const& detail) {
        ++checks;
        if (!condition) throw std::runtime_error("Snake GPU controls smoke: " + detail);
    };
    require(useGpu && tracks.headOnly && !gg.snakeBenchmarkFrames,
        "test uses the real GPU scene without benchmark timing");
    require(bool(ui) && bool(minimumInput) && bool(maximumInput), "scene controls are initialized");
    std::vector<xx::Slider*> sliders;
    xx::LabelButton* restart{}, *confirmAngles{}, *fit{};
    xx::CheckBox* markers{};
    auto visit = [&](auto&& self, xx::Node& node) -> void {
        if (node.typeId == xx::Slider::cTypeId) sliders.push_back(static_cast<xx::Slider*>(&node));
        if (node.typeId == xx::CheckBox::cTypeId) markers = static_cast<xx::CheckBox*>(&node);
        if (node.typeId == xx::LabelButton::cTypeId) {
            auto button = static_cast<xx::LabelButton*>(&node);
            if (button->RefText().txt.text == U"Restart") restart = button;
            if (button->RefText().txt.text == U"OK") confirmAngles = button;
            if (button->RefText().txt.text == U"Fit view") fit = button;
        }
        for (auto& child : node.children) self(self, *child);
    };
    visit(visit, *ui);
    require(sliders.size() == 4 && restart && confirmAngles && fit && markers,
        "speed/scale/body/count sliders and scene buttons exist");
    auto& speed = *sliders[0];
    auto& scale = *sliders[1];
    auto& bodies = *sliders[2];
    auto& count = *sliders[3];
    require(!bodies.callbackWhenBlockMoving && !count.callbackWhenBlockMoving
        && speed.callbackWhenBlockMoving && scale.callbackWhenBlockMoving, "only cheap edits stream during dragging");
    auto settle = [&] {
        int frames{};
        while (gpuDirty || !gpuWarmCursors.empty() || fitPending) {
            require(++frames <= 1024, "warm-up converges within the frame budget");
            UpdateGpu(0);
        }
        require(gpuReadyCount == tracks.motions.size() && !fitPending, "all lanes and camera ready");
        return frames;
    };
    auto setCount = [&](int value) {
        count.blockMoving = true;
        count.value = snake::TrackSet::SliderValue(value);
        count.DragEnd();
        require(tracks.motions.size() == std::size_t(value), "track slider applies the exact count");
        return settle();
    };
    auto setScale = [&](double value) { scale.SetValueEx((value - .15) / 1.35); };
    auto setAngles = [&](std::string_view minimum, std::string_view maximum) {
        minimumInput->SetTextEx(minimum);
        maximumInput->SetTextEx(maximum);
        confirmAngles->onClicked();
    };
    auto validate = [&](std::string_view action) {
        auto poses = gpu.Readback();
        require(poses.size() == tracks.motions.size() * snake::GpuSolver::MaxParts,
            std::format("{}: GPU pose count", action));
        require(gpuInputs.size() == tracks.motions.size(), std::format("{}: descriptors resized", action));
        for (std::size_t s = 0; s < tracks.motions.size(); ++s) {
            auto const& motion = tracks.motions[s];
            auto const& input = gpuInputs[s];
            require(motion.headOnly && motion.segments.size() == 1 && input.partCount == std::uint32_t(motion.bodyCount + 2),
                std::format("{}: body count and backend snake={}", action, s));
            require(std::abs(double(input.scale) - motion.scale) < 1e-6
                && std::abs(double(input.centerX) - motion.track.center.x) < .001
                && std::abs(double(input.centerY) - motion.track.center.y) < .001,
                std::format("{}: shared settings and translated center snake={}", action, s));
            require(motion.LapDistance() >= 0 && motion.LapDistance() < snake::Track::PathCache().totalDistance,
                std::format("{}: bounded CPU double lap snake={}", action, s));
            auto lo = (motion.minDegrees - 180) * snake::Pi / 180;
            auto hi = (motion.maxDegrees - 180) * snake::Pi / 180;
            require(std::abs(double(input.minRadians) - lo) < .000001
                && std::abs(double(input.maxRadians) - hi) < .000001,
                std::format("{}: uploaded angle limits snake={}", action, s));
            for (std::size_t p = 0; p < std::size_t(motion.bodyCount + 2); ++p) {
                auto const& pose = poses[s * snake::GpuSolver::MaxParts + p];
                require(std::isfinite(pose.x) && std::isfinite(pose.y) && std::isfinite(pose.angle),
                    std::format("{}: finite transform snake={} part={}", action, s, p));
                if (p == 0) {
                    auto local = motion.segments.front().position - motion.track.center;
                    auto error = std::hypot(local.x - pose.x, local.y - pose.y);
                    maximumHeadError = std::max(maximumHeadError, error);
                    require(error <= .001 && std::abs(snake::WrapAngle(double(pose.angle)
                        - motion.segments.front().angle)) < .00001,
                        std::format("{}: GPU head matches CPU authority snake={}", action, s));
                    continue;
                }
                auto const& parent = poses[s * snake::GpuSolver::MaxParts + p - 1];
                auto socket = snake::Vec2{parent.x, parent.y}
                    - snake::Forward(parent.angle) * (snake::AnchorOffset * motion.scale);
                auto plug = snake::Vec2{pose.x, pose.y}
                    + snake::Forward(pose.angle) * (snake::AnchorOffset * motion.scale);
                auto gap = std::hypot(socket.x - plug.x, socket.y - plug.y);
                maximumGap = std::max(maximumGap, gap);
                require(gap < .005, std::format("{}: attached anchors snake={} part={}", action, s, p));
                auto angle = snake::WrapAngle(double(pose.angle) - parent.angle);
                require((angle >= lo - .0002 && angle <= hi + .0002)
                    || std::abs(snake::WrapAngle(angle - lo)) < .0002
                    || std::abs(snake::WrapAngle(angle - hi)) < .0002,
                    std::format("{}: constrained joint snake={} part={}", action, s, p));
            }
        }
        return poses;
    };
    auto cpuHeads = [&] {
        std::vector<snake::Segment> result;
        for (auto const& motion : tracks.motions) result.push_back(motion.segments.front());
        return result;
    };
    auto unchangedHeads = [&](std::span<snake::Segment const> previous, std::string_view action) {
        require(previous.size() == tracks.motions.size(), std::format("{}: CPU head count", action));
        for (std::size_t s = 0; s < previous.size(); ++s) {
            auto const& actual = tracks.motions[s].segments.front();
            require(previous[s].position.x == actual.position.x && previous[s].position.y == actual.position.y
                && previous[s].angle == actual.angle, std::format("{}: head transform preserved snake={}", action, s));
        }
    };
    auto exactPoses = [&](std::span<snake::GpuHead const> before, std::span<snake::GpuHead const> after,
        std::size_t retained, std::string_view action) {
        for (std::size_t s = 0; s < retained; ++s)
            for (std::size_t p = 0; p < std::size_t(tracks.motions[s].bodyCount + 2); ++p) {
                auto i = s * snake::GpuSolver::MaxParts + p;
                require(before[i].x == after[i].x && before[i].y == after[i].y && before[i].angle == after[i].angle,
                    std::format("{}: local pose preserved snake={} part={}", action, s, p));
            }
    };

    // Start from a small count regardless of CLI defaults and move before editing.
    setCount(3);
    bodies.SetValueEx(.05);
    setScale(.55);
    setAngles("150", "210");
    speed.SetValueEx(1);
    settle();
    auto beforeMove = cpuHeads();
    for (int frame = 0; frame < 12; ++frame) UpdateGpu(1. / 60);
    for (std::size_t s = 0; s < beforeMove.size(); ++s) {
        auto movement = tracks.motions[s].segments.front().position - beforeMove[s].position;
        require(std::hypot(movement.x, movement.y) > 1, "speed callback advances every GPU snake");
    }
    // Seed an independent double solver with the current GPU pose. A config edit
    // while moving must repose in place before processing this frame's samples.
    for (bool editScale : {true, false}) {
        auto seed = gpu.Readback();
        auto references = tracks.motions;
        for (std::size_t s = 0; s < references.size(); ++s) {
            auto& reference = references[s];
            reference.headOnly = false;
            reference.segments.resize(reference.StoredParts());
            for (std::size_t p = 0; p < reference.segments.size(); ++p) {
                auto const& pose = seed[s * snake::GpuSolver::MaxParts + p];
                reference.segments[p] = {reference.track.center + snake::Vec2{pose.x, pose.y}, pose.angle};
            }
            if (editScale) reference.scale = .15;
            else { reference.minDegrees = 170; reference.maxDegrees = 190; }
            reference.Repose();
            reference.Update(1. / 60);
        }
        if (editScale) setScale(.15);
        else setAngles("170", "190");
        UpdateGpu(1. / 60);
        auto edited = validate("moving configuration edit");
        for (std::size_t s = 0; s < references.size(); ++s)
            for (std::size_t p = 0; p < references[s].segments.size(); ++p) {
                auto const& pose = edited[s * snake::GpuSolver::MaxParts + p];
                auto expected = references[s].segments[p].position - references[s].track.center;
                require(std::hypot(pose.x - expected.x, pose.y - expected.y) < .01,
                    "moving scale/angle edits match the independent repose-then-move CPU result");
            }
    }
    setScale(.55);
    UpdateGpu(0);
    setAngles("150", "210");
    UpdateGpu(0);
    auto moved = validate("moving scene");
    speed.SetValueEx(0);
    auto pausedHeads = cpuHeads();
    std::vector<double> pausedDistances;
    for (auto const& motion : tracks.motions) pausedDistances.push_back(motion.LapDistance());
    UpdateGpu(.5);
    exactPoses(moved, validate("pause after motion"), tracks.motions.size(), "pause");
    unchangedHeads(pausedHeads, "pause");
    for (std::size_t s = 0; s < pausedDistances.size(); ++s)
        require(tracks.motions[s].LapDistance() == pausedDistances[s], "pause retains CPU double lap exactly");

    for (double value : {.15, 1.5, .55}) {
        auto before = cpuHeads();
        setScale(value);
        UpdateGpu(0);
        for (auto const& motion : tracks.motions)
            require(std::abs(motion.scale - value) < 1e-12, "scale callback applies to every snake");
        unchangedHeads(before, "scale edit");
        validate("scale edit while paused");
    }
    for (auto range : {std::array{180, 180}, std::array{0, 10}, std::array{350, 360}, std::array{150, 210}}) {
        auto before = cpuHeads();
        setAngles(std::to_string(range[0]), std::to_string(range[1]));
        UpdateGpu(0);
        for (auto const& motion : tracks.motions)
            require(motion.minDegrees == range[0] && motion.maxDegrees == range[1], "OK applies shared angles");
        unchangedHeads(before, "angle edit");
        validate("confirmed angle callback");
    }
    auto validAngles = gpu.Readback();
    setAngles("211", "210");
    UpdateGpu(0);
    require(angleStatus->txt.text == U"Use 0 <= min <= max <= 360", "invalid angle callback reports validation");
    exactPoses(validAngles, validate("invalid angle confirmation"), tracks.motions.size(), "invalid angle edit");
    setAngles("150", "210");

    // Resize after movement, including both body-count endpoints. Warm-up must
    // preserve the current CPU head rather than restarting the snake's phase.
    speed.SetValueEx(1);
    for (int value : {0, 100, 5, 100}) {
        UpdateGpu(1. / 60);
        auto before = cpuHeads();
        bodies.blockMoving = true;
        bodies.value = value / 100.;
        bodies.DragEnd();
        auto frames = settle();
        if (value == 100) require(frames > 1, "long-chain warm-up spans multiple updates");
        for (auto const& motion : tracks.motions) require(motion.bodyCount == value, "body slider applies endpoint");
        unchangedHeads(before, "body resize");
        validate("body resize after motion");
    }
    restart->onClicked();
    settle();
    validate("restart after motion and resizing");
    for (auto const& motion : tracks.motions) {
        auto distance = std::fmod(motion.startFraction * snake::Track::PathCache().totalDistance,
            snake::Track::PathCache().totalDistance);
        auto expected = snake::Track::Sample(distance).position + motion.track.center;
        require(motion.LapDistance() == distance
            && std::hypot(expected.x - motion.segments.front().position.x, expected.y - motion.segments.front().position.y) < 1e-8,
            "Restart callback restores each staggered double phase");
        require(motion.speed == 600 && motion.bodyCount == 100, "Restart retains shared settings");
    }

    // Lock a long chain straight so it extends far outside its track. This makes
    // the fit assertion depend on GPU bodies rather than merely track bounds.
    speed.SetValueEx(0);
    setCount(1);
    setAngles("180", "180");
    restart->onClicked();
    settle();
    auto longChain = validate("straight long chain for Fit view");
    viewZoom = 4;
    viewOffset = {1000, -1000};
    fit->onClicked();
    bool outsideTrack{};
    auto const& only = tracks.motions.front();
    auto margin = std::hypot(96., 64.) * only.scale;
    for (int p = 0; p < only.bodyCount + 2; ++p) {
        auto const& pose = longChain[std::size_t(p)];
        auto center = only.track.center + snake::Vec2{pose.x, pose.y};
        outsideTrack |= std::abs(pose.x) > snake::Track::HalfWidth || std::abs(pose.y) > snake::Track::HalfHeight;
        auto low = ToScreen(center - snake::Vec2{margin, margin}) / gg.scale;
        auto high = ToScreen(center + snake::Vec2{margin, margin}) / gg.scale;
        require(low.x >= -304 - .01 && low.y >= -300 - .01 && high.x <= 620 + .01 && high.y <= 284 + .01,
            "Fit view includes every GPU body's full sprite bounds");
    }
    require(outsideTrack, "Fit view case actually extends beyond track geometry");

    // Supersede unfinished work, including a shrink then regrowth before the
    // next update. No partially initialized poses may enter the fitted bounds.
    count.SetValueEx(snake::TrackSet::SliderValue(79));
    UpdateGpu(0);
    require(gpuReadyCount == 1 && !gpuWarmCursors.empty() && fitPending, "new lanes are initially hidden");
    setScale(1.5);
    UpdateGpu(0);
    auto reposed = gpu.Readback();
    require(std::abs(std::hypot(reposed[0].x - reposed[1].x, reposed[0].y - reposed[1].y) - 168.) < .005,
        "retained chain uses the new scale immediately during warm-up");
    auto retainedLap = tracks.motions[0].LapDistance();
    auto pendingLap = tracks.motions[1].LapDistance();
    speed.SetValueEx(1);
    UpdateGpu(1. / 60);
    require(tracks.motions[0].LapDistance() != retainedLap && tracks.motions[1].LapDistance() == pendingLap,
        "only visible snakes move while new lanes settle");
    speed.SetValueEx(0);
    auto savedMouse = gg.mousePos;
    gg.mousePos = XY{152, -8} * gg.scale;
    OnMouseWheel(0, 1);
    gg.mousePos = savedMouse;
    require(!fitPending, "manual zoom cancels the pending camera adjustment");
    count.SetValueEx(snake::TrackSet::SliderValue(2));
    count.SetValueEx(snake::TrackSet::SliderValue(3));
    restart->onClicked();
    UpdateGpu(0);
    fit->onClicked();
    require(fitPending && !gpuWarmCursors.empty(), "Fit defers readback during warm-up");
    auto lockedHeads = cpuHeads();
    auto frames = settle();
    unchangedHeads(lockedHeads, "warm-up never advances the real lap cursor");
    auto locked = validate("fit tall straight chains after interrupted warm-up");
    require(viewZoom < .05f && minViewZoom == viewZoom, "long chains can fit below the usual wheel limit");
    for (size_t s = 0; s < tracks.motions.size(); ++s) {
        for (size_t p = 0; p < snake::GpuSolver::MaxParts; ++p) {
            auto& pose = locked[s * snake::GpuSolver::MaxParts + p];
            auto world = tracks.motions[s].track.center + snake::Vec2{pose.x, pose.y};
            auto screen = ToScreen(world) / gg.scale;
            auto radius = std::hypot(96., 64.) * 1.5 * viewZoom;
            require(screen.x - radius >= -304 && screen.x + radius <= 620
                && screen.y - radius >= -300 && screen.y + radius <= 284, "deferred Fit contains every locked joint");
        }
    }
    gg.CoutN(std::format("Snake GPU interrupted warm-up: {} more frames, fit zoom={:.5f}", frames, viewZoom));
    speed.SetValueEx(1);
    fit->onClicked();
    UpdateGpu(1. / 60);
    auto movedBounds = gpu.ReadBounds();
    auto trackBounds = tracks.GetBounds(false);
    movedBounds.min.x = std::min(movedBounds.min.x, trackBounds.min.x);
    movedBounds.min.y = std::min(movedBounds.min.y, trackBounds.min.y);
    movedBounds.max.x = std::max(movedBounds.max.x, trackBounds.max.x);
    movedBounds.max.y = std::max(movedBounds.max.y, trackBounds.max.y);
    auto movedCenter = ToScreen((movedBounds.min + movedBounds.max) * .5) / gg.scale;
    require(!fitPending && std::abs(movedCenter.x - 158.f) < .01f && std::abs(movedCenter.y + 8.f) < .01f,
        "Fit centers the post-motion poses of long locked chains");
    speed.SetValueEx(0);
    setCount(1);
    setAngles("150", "210");
    setScale(.15);
    UpdateGpu(0);
    // Preserve settled local poses and double cursors while layout translates;
    // newly appended lanes must initialize even after an earlier shrink.
    for (int value : {3, 1000, 2, 1000}) {
        auto oldPoses = gpu.Readback();
        auto oldCount = tracks.motions.size();
        std::vector<double> distances;
        for (auto const& motion : tracks.motions) distances.push_back(motion.LapDistance());
        auto warmFrames = setCount(value);
        if (value == 1000) {
            require(warmFrames > 1, "stress layout growth spreads work across frames");
            gg.CoutN(std::format("Snake GPU warm-up: tracks={} bodies=100 frames={} stride={}",
                value, warmFrames, gpu.Capacity()));
        }
        auto current = validate("track count reflow");
        auto retained = std::min(oldCount, tracks.motions.size());
        exactPoses(oldPoses, current, retained, "track reflow");
        for (std::size_t s = 0; s < retained; ++s)
            require(tracks.motions[s].LapDistance() == distances[s], "reflow retains each CPU lap distance");
        for (auto const& motion : tracks.motions)
            require(motion.speed == 0 && motion.bodyCount == 100 && std::abs(motion.scale - .15) < 1e-12
                && motion.minDegrees == 150 && motion.maxDegrees == 210, "new lanes inherit current controls");
        speed.SetValueEx(1);
        for (int frame = 0; frame < 3; ++frame) UpdateGpu(1. / 60);
        validate("new and retained lanes move after reflow");
        speed.SetValueEx(0);
    }

    // Draw the actual scene stage at the minimum camera zoom into an offscreen
    // target. The enclosing invisible desktop remains the launcher's concern.
    xx::GLTexture target;
    target.Make(gg.windowSize);
    auto framebuffer = xx::MakeGLFrameBuffer();
    struct RestoreTarget {
        ~RestoreTarget() {
            gg.ShaderEnd();
            xx::DX12SetScissorEnabled(false);
            xx::UnbindGLFrameBuffer();
        }
    } restoreTarget;
    viewZoom = .05f;
    viewOffset = {};
    for (bool enabled : {false, true}) {
        markers->SetValueEx(enabled);
        require(markers->value == enabled && showAttachments == enabled, "attachment checkbox updates GPU marker pass");
        gg.ShaderEnd();
        xx::BindGLFrameBufferTexture(framebuffer, target);
        xx::DX12Clear(0x00000000_rgba);
        auto before = gg.drawCall;
        xx::Scissor{}.DirectDrawTo(XY{-304, -300} * gg.scale, XY{924, 584} * gg.scale, [this] { DrawStage(); });
        gg.ShaderEnd();
        require(gg.drawCall > before + (enabled ? 1 : 0), "minimum zoom submits GPU sprites and optional markers");
        xx::Data image;
        xx::GLFrameBufferSaveTo(image, target, 0, 0, int(gg.windowSize.x), int(gg.windowSize.y));
        std::size_t covered{};
        for (std::size_t p = 3; p < image.len; p += 4) covered += image.buf[p] != 0;
        require(covered > 100, "minimum camera zoom produces nonempty offscreen stage rendering");
        require(image.len >= 4 && image.buf[3] == 0, "stage drawing preserves the outer scissor region");
    }
    gg.CoutN(std::format("Snake GPU controls smoke: {} checks passed; max_anchor_gap={:.6f} max_head_error={:.6f} world_pixels",
        checks, maximumGap, maximumHeadError));
    xx::CoutFlush();
}
