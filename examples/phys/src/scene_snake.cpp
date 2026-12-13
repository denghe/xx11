#include "pch.h"
#include "game.h"
#include "scene_snake.h"
#include "scene_menu.h"
#include "snake_backend_badge.h"
#include "snake_ui_smoke.h"
#include "snake_gpu_smoke.h"
#include "snake_gpu_render_smoke.h"
#include <numbers>

namespace {
    constexpr xx::RGBA8 accent{179, 233, 140, 255}, muted{151, 171, 187, 255};
    constexpr xx::RGBA8 blue{96, 165, 255, 255}, red{255, 114, 127, 255};
    constexpr XY stageCenter{152, -8};
    constexpr XY stageMin{-304, -300}, stageMax{620, 284};

    void Line(XY from, XY to, xx::RGBA8 color) {
        // One screen-pixel wide; share the sprite/UI atlas and keep painter order.
        auto delta = to - from;
        auto& dot = gg.tp_base.ui_dot;
        gg.Quad().Draw(dot, dot.uvRect, from, {0, .5f},
            XY{std::hypot(delta.x, delta.y), 1} / dot.Size(),
            std::atan2(delta.y, delta.x), 1, color);
    }

    void Circle(XY center, float radius, xx::RGBA8 color) {
        constexpr int steps = 16;
        auto previous = center + XY{radius, 0};
        for (int i = 1; i <= steps; ++i) {
            auto angle = i * (2.f * std::numbers::pi_v<float> / steps);
            auto point = center + XY{std::cos(angle), std::sin(angle)} * radius;
            Line(previous, point, color);
            previous = point;
        }
    }

    void Rect(XY topLeft, XY size, xx::RGBA8 color) {
        auto& dot = gg.tp_base.ui_dot;
        gg.Quad().Draw(dot, dot.uvRect, topLeft * gg.scale, gg.a7,
            size * gg.scale / dot.Size(), 0, 1, color);
    }

    bool ParseDegrees(std::string const& text, double& value) {
        auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return false;
        auto last = text.find_last_not_of(" \t\r\n") + 1;
        auto [end, error] = std::from_chars(text.data() + first, text.data() + last, value);
        return error == std::errc{} && end == text.data() + last
            && std::isfinite(value) && value >= 0 && value <= 360;
    }
}

void SceneSnake::Init() {
    if (gg.snakeGpuSmoke) {
        snake::RunGpuSmoke();
        snake::RunGpuRenderSmoke(gg, *this);
    }
    bool fallback{};
    useGpu = gg.snakeBackend == "gpu" && !gg.snakeSmoke;
    auto initTracks = [this] {
        tracks.headOnly = useGpu;
        tracks.motions.assign(1, {});
        auto& first = tracks.motions.front();
        first.headOnly = useGpu;
        first.bodyCount = gg.snakeBodies;
        first.speed = gg.snakeSpeed;
        first.scale = gg.snakeScale;
        first.Reset();
        tracks.SetCount(gg.snakeTrackCount);
    };
    if (useGpu) {
        try {
            gpu.Init();
            initTracks();
            // Include the first allocation in the interactive fallback. Only
            // benchmarks drain all work before starting their fixed-step loop.
            bool ready = PrepareGpu();
            while (gg.snakeBenchmarkFrames && !ready) ready = PrepareGpu();
        }
        catch (std::exception const& error) {
            if (gg.snakeBenchmarkFrames || gg.snakeGpuSmoke) throw;
            gg.CoutN(std::format("Snake compute unavailable, using CPU: {}", error.what()));
            useGpu = false;
            fallback = true;
        }
        catch (std::string const& error) {
            if (gg.snakeBenchmarkFrames || gg.snakeGpuSmoke) throw;
            gg.CoutN(std::format("Snake compute unavailable, using CPU: {}", error));
            useGpu = false;
            fallback = true;
        }
    }
    if (!useGpu) initTracks();
    showAttachments = gg.snakeMarkers;
    if (gg.snakeBenchmarkFrames) benchmark.Configure(gg.snakeBenchmarkFrames);
    gg.CoutN(std::format("Snake backend: {} (CPU double lap, {} snakes, {} bodies)",
        useGpu ? "compute" : "CPU reference", tracks.motions.size(), tracks.motions.front().bodyCount));
    CancelViewDrag();
    FitView();

    ui.Emplace()->InitRoot(gg.scale);
    snake::MakeBackendBadge(*ui, gg.tp_base.ui_dot, useGpu ? "GPU" : "CPU",
        useGpu ? std::string_view("compute solver + instanced draw")
            : fallback ? std::string_view("compute unavailable: CPU fallback")
            : gg.snakeBackend == "gpu" ? std::string_view("reference solver (smoke test)")
            : std::string_view("reference solver (forced)"),
        useGpu ? snake::GpuBadgeColor : snake::CpuBadgeColor);
    panel = ui->Make<xx::Node>();
    panel->Init(100, {-620, 380});
    panel->Make<xx::Image>()->Init(100, {}, gg.a7, gg.tp_base.ui_dot, {284, 760},
        false, xx::ImageRadians::Zero, {25, 38, 49, 255});
    auto label = [&](XY position, std::string_view text, float size = 18.f,
                     xx::RGBA8 color = muted) {
        auto result = panel->Make<xx::Label>();
        result->Init(101, position, gg.a7, size, color).SetText(text);
        return result;
    };
    label({20, -15}, "SNAKE TRACKS", 27, accent);
    label({20, -54}, "Dense loops / one snake per track", 14);
    label({20, -90}, "Movement speed", 19, xx::RGBA8_White);
    label({20, -174}, "Snake scale", 19, xx::RGBA8_White);
    label({20, -258}, "Body segments  /  0 - 100", 19, xx::RGBA8_White);

    auto skin = xx::MakeShared<xx::Skin>(*gg.defaultSkin);
    skin->slider.normal.paddings = {8, 0, 8, 0};
    skin->slider.normal.background.color = {25, 38, 49, 255};
    skin->slider.normal.bar.color = accent;
    skin->slider.normal.textColor = xx::RGBA8_White;
    skin->slider.highlight = skin->slider.dark = skin->slider.normal;
    skin->textInput.normal.paddings = skin->textInput.highlight.paddings
        = skin->textInput.dark.paddings = {8, 12, 8, 12};
    skin->labelButton.normal.paddings = skin->labelButton.highlight.paddings
        = skin->labelButton.dark.paddings = {8, 20, 8, 20};
    skin->checkBox.normal.paddings = skin->checkBox.highlight.paddings
        = skin->checkBox.dark.paddings = {8, 20, 8, 20};

    auto slider = [&](float y, double value, std::function<std::string(double)> format,
                      std::function<void(double)> changed, bool live = true) {
        auto control = panel->Make<xx::Slider>();
        control->SetSkin(skin);
        control->valueToString = std::move(format);
        control->Init(102, {20, y}, gg.a7, 36, 0, 178, 66, value)("");
        control->callbackWhenBlockMoving = live;
        control->onChanged = std::move(changed);
    };
    auto const& initial = tracks.motions.front();
    slider(-119, initial.speed / 600.,
        [](double v) { return std::format("{:.0f}", v * 600); },
        [this](double v) { for (auto& motion : tracks.motions) motion.speed = v * 600; });
    label({20, -157}, "0 = pause               pixels / sec", 13);
    slider(-203, (initial.scale - .15) / 1.35,
        [](double v) { return std::format("{:.2f}x", .15 + v * 1.35); },
        [this](double v) {
            for (auto& motion : tracks.motions) { motion.scale = .15 + v * 1.35; motion.Repose(); }
            InvalidateGpu(Change::Repose);
        });
    label({20, -241}, "0.15x - 1.50x   /   all snakes", 13);
    slider(-287, initial.bodyCount / 100.,
        [](double v) { return std::format("{}", int(std::lround(v * 100))); },
        [this](double v) {
            auto count = int(std::lround(v * 100));
            if (count == tracks.motions.front().bodyCount) return;
            for (auto& motion : tracks.motions) motion.ResizeBody(count);
            InvalidateGpu(Change::Reset);
        }, false);
    label({20, -325}, "Release to apply body count", 13);

    label({20, -350}, std::format("Tracks  /  {} - {}",
        snake::TrackSet::MinTracks, snake::TrackSet::MaxTracks), 19, xx::RGBA8_White);
    slider(-379, snake::TrackSet::SliderValue(int(tracks.motions.size())),
        [](double v) { return std::format("{}", snake::TrackSet::SliderCount(v)); },
        [this](double v) { SetTrackCount(snake::TrackSet::SliderCount(v)); }, false);
    label({20, -417}, "Release to apply track count", 13);

    auto button = [&](XY position, XY size, std::string_view text, std::function<void()> clicked) {
        auto control = panel->Make<xx::LabelButton>();
        control->SetSkin(skin);
        control->Init(102, position, gg.a7, 0, size).SetTextFTR(text);
        control->onClicked = std::move(clicked);
    };

    label({20, -445}, "Joint angle / degrees", 19, xx::RGBA8_White);
    label({20, -475}, "Minimum", 15);
    label({148, -475}, "Maximum", 15);
    auto input = [&](XY position, std::string_view text) {
        auto control = panel->Make<xx::TextInput>();
        control->SetSkin(skin);
        control->Init(102, position, gg.a7, {116, 42}, 21);
        control->SetMaxLength(12).SetText(text);
        control->onChanged = [this](std::string const&) {
            angleStatus->SetText("Click OK to apply angles");
            angleStatus->color = muted;
            angleStatus->FillTrans();
        };
        control->onSubmit = [this](std::string const&) { ApplyAngles(); };
        return control;
    };
    minimumInput = input({20, -499}, "150");
    maximumInput = input({148, -499}, "210");
    button({20, -549}, {244, 30}, "OK", [this] { ApplyAngles(); });
    angleStatus = label({20, -589}, "Applied: 150 - 210 deg", 15, accent);
    label({20, -612}, "Local +X = 0 deg; rear = 180 deg", 13);

    auto markers = panel->Make<xx::CheckBox>();
    markers->SetSkin(skin);
    markers->Init(102, {20, -637}, gg.a7, {244, 30}, showAttachments).SetText("Show attachments");
    markers->onValueChanged = [this](int32_t value) { showAttachments = value != 0; };

    button({20, -679}, {116, 32}, "Restart", [this] {
        tracks.Reset();
        InvalidateGpu(Change::Reset);
    });
    button({148, -679}, {116, 32}, "Fit view", [this] { FitView(); });
    button({20, -721}, {116, 30}, "Menu", [] { gg.SwitchScene<SceneMenu>(); });
    label({148, -728}, "Esc: menu", 14);

    trackStatus = ui->Make<xx::Label>();
    trackStatus->Init(10, {-294, 352}, gg.a7, 26, accent);
    UpdateTrackStatus();
    ui->Make<xx::Label>()->Init(10, {-294, 315}, gg.a7, 16, muted)
        .SetText("Right-drag: pan with inertia  |  Wheel: zoom");
    ui->Make<xx::Label>()->Init(10, {-272, -338}, gg.a7, 15, blue).SetText("Blue: parent socket");
    ui->Make<xx::Label>()->Init(10, {-30, -338}, gg.a7, 15, red).SetText("Red: child attachment");
    ui->Make<xx::Label>()->Init(10, {-294, -369}, gg.a7, 14, muted)
        .SetText("Red joins blue. The angle arc is relative to the parent sprite.");
    if (gg.snakeSmoke) snake_ui_smoke::Run(gg, *this);
    if (gg.snakeGpuSmoke) {
        RunGpuControlsSmoke();
        gg.running = false;
    }
}

void SceneSnake::ApplyAngles() {
    if (!minimumInput || !maximumInput) return;
    double minimum{}, maximum{};
    bool valid = ParseDegrees(minimumInput->GetText(), minimum)
        && ParseDegrees(maximumInput->GetText(), maximum) && minimum <= maximum;
    if (valid) {
        for (auto& motion : tracks.motions) {
            motion.minDegrees = minimum;
            motion.maxDegrees = maximum;
            motion.Repose();
        }
        InvalidateGpu(Change::Repose);
        angleStatus->SetText(std::format("Applied: {:g} - {:g} deg", minimum, maximum));
        angleStatus->color = accent;
    } else {
        angleStatus->SetText("Use 0 <= min <= max <= 360");
        angleStatus->color = red;
    }
    angleStatus->FillTrans();
}

void SceneSnake::SetTrackCount(int count) {
    if (count == int(tracks.motions.size())) return;
    tracks.SetCount(count);
    gg.snakeTrackCount = int(tracks.motions.size());
    InvalidateGpu(Change::Layout);
    if (!useGpu) UpdateTrackStatus();
    FitView();
}

void SceneSnake::UpdateTrackStatus() {
    if (!trackStatus) return;
    auto count = tracks.motions.size();
    if (useGpu && gpuReadyCount < count)
        trackStatus->SetText(std::format("Preparing {} snakes...", count));
    else trackStatus->SetText(std::format("{} tracks / {} snakes", count, count));
}

void SceneSnake::FitView() {
    CancelViewDrag();
    fitPending = useGpu && !gg.snakeBenchmarkFrames
        && (gpuDirty || !gpuWarmCursors.empty() || tracks.motions.front().speed > 0);
    ApplyFit();
}

void SceneSnake::ApplyFit() {
    // Benchmarks use exactly the same camera for both backends.
    auto bounds = tracks.GetBounds(!gg.snakeBenchmarkFrames);
    // Preview the layout immediately. Only reduce settled poses, once, even
    // if several edits or fit requests arrive during the same warm-up.
    if (useGpu && !fitPending && !gg.snakeBenchmarkFrames) {
        auto bodies = gpu.ReadBounds();
        bounds.min.x = std::min(bounds.min.x, bodies.min.x);
        bounds.min.y = std::min(bounds.min.y, bodies.min.y);
        bounds.max.x = std::max(bounds.max.x, bodies.max.x);
        bounds.max.y = std::max(bounds.max.y, bodies.max.y);
    }
    auto extent = bounds.max - bounds.min;
    // Reserve a margin for the sprites at the outer edge of the track group.
    auto available = stageMax - stageMin - XY{48, 48};
    viewZoom = float(std::min({4., available.x / std::max(1., extent.x),
        available.y / std::max(1., extent.y)}));
    minViewZoom = std::min(.05f, viewZoom);
    auto center = (bounds.min + bounds.max) * .5;
    viewOffset = (stageMin + stageMax) * .5f - stageCenter
        - XY{float(center.x), float(center.y)} * viewZoom;
}

XY SceneSnake::ToScreen(snake::Vec2 point) const {
    return (stageCenter + viewOffset + XY{float(point.x), float(point.y)} * viewZoom) * gg.scale;
}

void SceneSnake::OnMouseWheel(double, double yoffset) {
    if (!std::isfinite(yoffset) || yoffset == 0) return;
    auto cursor = gg.mousePos / gg.scale;
    if (cursor.x < stageMin.x || cursor.x > stageMax.x
        || cursor.y < stageMin.y || cursor.y > stageMax.y) return;
    auto zoom = float(std::clamp(viewZoom * std::pow(1.15, yoffset), double(minViewZoom), 4.));
    if (zoom == viewZoom) return;
    fitPending = false;
    StopViewInertia();
    viewMouseLast = gg.mousePos;
    // Keep the world point under the pointer fixed while changing magnification.
    viewOffset = cursor - stageCenter - (cursor - stageCenter - viewOffset) * (zoom / viewZoom);
    viewZoom = zoom;
}

void SceneSnake::StopViewInertia() {
    viewVelocity = {};
    viewDragSamples.clear();
    viewDragDuration = 0.;
}

void SceneSnake::CancelViewDrag() {
    StopViewInertia();
    viewDragging = false;
    rightMouseWasDown = bool(gg.mouse[GLFW_MOUSE_BUTTON_RIGHT]);
    viewMouseLast = gg.mousePos;
}

void SceneSnake::RecordViewDragSample(XY movement, float duration) {
    // Match ScrollView's trailing time window, including stationary samples.
    viewDragSamples.push_back({movement, duration});
    viewDragDuration += duration;
    while (viewDragDuration > xx::ScrollView::cDragSampleWindow && !viewDragSamples.empty()) {
        auto excess = viewDragDuration - xx::ScrollView::cDragSampleWindow;
        auto& oldest = viewDragSamples.front();
        if (oldest.duration <= excess) {
            viewDragDuration -= oldest.duration;
            viewDragSamples.pop_front();
        } else {
            oldest.movement *= float((oldest.duration - excess) / oldest.duration);
            oldest.duration -= excess;
            viewDragDuration = xx::ScrollView::cDragSampleWindow;
        }
    }
}

void SceneSnake::UpdateView() {
    using Inertia = xx::ScrollView;
    auto rightDown = bool(gg.mouse[GLFW_MOUSE_BUTTON_RIGHT]);
    auto rightPressed = rightDown && !rightMouseWasDown;
    rightMouseWasDown = rightDown;
    if (!gg.focused || (gg.console && gg.console->visible)) {
        CancelViewDrag();
        return;
    }

    auto dt = gg.delta;
    auto validDelta = std::isfinite(dt) && dt > 0.f && dt <= Inertia::cMaxInertiaFrameDelta;
    if (!validDelta) StopViewInertia();
    if (rightPressed) {
        auto cursor = gg.mousePos / gg.scale;
        if (cursor.x >= stageMin.x && cursor.x <= stageMax.x
            && cursor.y >= stageMin.y && cursor.y <= stageMax.y
            && !gg.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
            StopViewInertia();
            fitPending = false;
            viewDragging = true;
            viewMouseLast = gg.mousePos;
            return;
        }
    }

    if (viewDragging) {
        auto movement = (gg.mousePos - viewMouseLast) / gg.scale;
        viewMouseLast = gg.mousePos;
        viewOffset += movement;
        if (validDelta) RecordViewDragSample(movement, dt);
        if (rightDown) return;

        viewDragging = false;
        if (validDelta && viewDragDuration > 0.) {
            XY total{};
            for (auto const& sample : viewDragSamples) total += sample.movement;
            auto average = total / float(viewDragDuration);
            viewVelocity = {std::clamp(average.x, -Inertia::cMaxInertiaSpeed, Inertia::cMaxInertiaSpeed),
                std::clamp(average.y, -Inertia::cMaxInertiaSpeed, Inertia::cMaxInertiaSpeed)};
        }
        viewDragSamples.clear();
        viewDragDuration = 0.;
    }

    if (!validDelta) return;
    if (std::abs(viewVelocity.x) < Inertia::cMinInertiaSpeed) viewVelocity.x = 0.f;
    if (std::abs(viewVelocity.y) < Inertia::cMinInertiaSpeed) viewVelocity.y = 0.f;
    if (!viewVelocity.IsZeroSimple()) {
        auto decay = std::exp(-Inertia::cInertiaDecay * dt);
        viewOffset += viewVelocity * ((1.f - decay) / Inertia::cInertiaDecay);
        viewVelocity *= decay;
    }
}

void SceneSnake::InvalidateGpu(Change change) {
    if (!useGpu) return;
    gpuDirty = true;
    gpuReadyCount = change == Change::Reset ? 0 : std::min(gpuReadyCount, tracks.motions.size());
    gpuRepose |= change == Change::Repose;
    // Discard unfinished cursors. A second layout/size edit may replace lanes
    // before the first edit completes, even when the final count is unchanged.
    gpuWarmCursors.clear();
    if (change != Change::Repose) UpdateTrackStatus();
}

bool SceneSnake::PrepareGpu() {
    if (!gpuDirty && gpuWarmCursors.empty()) return true;
    auto count = tracks.motions.size();
    auto append = [this](snake::Segment head) {
        gpuHeads.push_back({float(head.position.x), float(head.position.y), float(snake::WrapAngle(head.angle)), 0});
    };
    bool initial = gpuDirty;
    if (initial) {
        gpuInputs.resize(count);
        gpuWarmCursors.resize(count - gpuReadyCount);
        for (size_t i = 0; i < count; ++i) {
            auto const& motion = tracks.motions[i];
            gpuInputs[i] = {0, 0, uint32_t(motion.bodyCount + 2), 2,
                float(motion.scale), float((motion.minDegrees - 180) * snake::Pi / 180),
                float((motion.maxDegrees - 180) * snake::Pi / 180), 0,
                float(motion.track.center.x), float(motion.track.center.y), 0, 0};
            if (i >= gpuReadyCount) gpuWarmCursors[i - gpuReadyCount] = motion.BeginWarmup();
        }
        gpuDirty = false;
    }

    if (!gpuWarmCursors.empty()) {
        // Keep both per-thread work and the CPU sample stream bounded. All
        // snakes share scale and body count, hence the same number of steps.
        constexpr int samplesPerFrame = 131072; // 2 MiB of movement samples
        auto limit = tracks.motions.front().bodyCount <= 10 ? 512 : 128;
        int budget = std::clamp(samplesPerFrame / int(gpuWarmCursors.size()), 1, limit);
        // Repose the visible prefix once, before rendering the new scale or limits.
        for (size_t i = 0; i < gpuReadyCount; ++i) {
            auto& input = gpuInputs[i];
            input.headOffset = input.headCount = 0;
            input.operation = gpuRepose ? 0 : 2;
        }
        while (budget > 0 && gpuWarmCursors.front().remaining) {
            int steps = std::min({32, budget, gpuWarmCursors.front().remaining});
            gpuHeads.clear();
            for (size_t i = gpuReadyCount; i < count; ++i) {
                auto& input = gpuInputs[i];
                auto& cursor = gpuWarmCursors[i - gpuReadyCount];
                input.headOffset = uint32_t(gpuHeads.size());
                input.operation = initial ? 1 : 0;
                if (initial) append(snake::Motion::WarmHead(cursor));
                for (int step = 0; step < steps; ++step) append(snake::Motion::NextWarmHead(cursor));
                input.headCount = uint32_t(gpuHeads.size()) - input.headOffset;
            }
            gpu.Dispatch(gpuInputs, gpuHeads);
            if (gpuRepose) {
                for (size_t i = 0; i < gpuReadyCount; ++i) gpuInputs[i].operation = 2;
                gpuRepose = false;
            }
            initial = false;
            budget -= steps;
        }
        if (gpuWarmCursors.front().remaining) return false;
    }

    // Correct the final sample to the authoritative CPU head. Repose retained
    // lanes only for scale/angle edits so layout changes preserve them exactly.
    gpuHeads.clear();
    for (size_t i = 0; i < count; ++i) {
        if (i < gpuReadyCount && !gpuRepose) continue;
        auto& input = gpuInputs[i];
        input.headOffset = uint32_t(gpuHeads.size());
        input.headCount = 1;
        input.operation = 0;
        auto const& motion = tracks.motions[i];
        auto head = motion.segments.front();
        head.position = head.position - motion.track.center;
        append(head);
    }
    // Even a pure shrink needs to publish the new count and translated centers.
    gpu.Dispatch(gpuInputs, gpuHeads);
    gpuWarmCursors.clear();
    bool becameReady = gpuReadyCount != count;
    gpuReadyCount = count;
    gpuRepose = false;
    if (becameReady) UpdateTrackStatus();
    return true;
}

void SceneSnake::UpdateGpu(double seconds) {
    auto ready = PrepareGpu();
    if (gpuReadyCount && (gg.snakeBenchmarkFrames || (seconds > 0 && tracks.motions.front().speed > 0)))
        AdvanceGpu(seconds);
    // Fit the poses that will actually be drawn, including this frame's motion.
    if (ready && fitPending) {
        fitPending = false;
        ApplyFit();
    }
}

void SceneSnake::AdvanceGpu(double seconds) {
    gpuHeads.clear();
    for (size_t i = 0; i < gpuReadyCount; ++i) {
        auto& motion = tracks.motions[i];
        auto& input = gpuInputs[i];
        input.headOffset = uint32_t(gpuHeads.size());
        motion.AdvanceHeads(seconds, [&](snake::Segment const& head) {
            auto local = head.position - motion.track.center;
            gpuHeads.push_back({float(local.x), float(local.y), float(snake::WrapAngle(head.angle)), 0});
        });
        input.headCount = uint32_t(gpuHeads.size()) - input.headOffset;
        input.operation = input.headCount ? 0 : 2;
    }
    // Existing snakes keep moving while new lanes settle offscreen.
    for (size_t i = gpuReadyCount; i < gpuInputs.size(); ++i) {
        auto& input = gpuInputs[i];
        input.headOffset = input.headCount = 0;
        input.operation = 2;
    }
    gpu.Dispatch(gpuInputs, gpuHeads, [this] {
        if (gg.snakeBenchmarkFrames) benchmark.SolveGpuBegin();
    });
}

void SceneSnake::Update() {
    if (gg.snakeGpuSmoke) return;
    UpdateView();
    if (gg.snakeBenchmarkFrames) benchmark.BeginFrame(useGpu);
    auto seconds = gg.snakeBenchmarkFrames ? 1. / 60 : double(gg.delta);
    if (useGpu) UpdateGpu(seconds);
    else tracks.Update(seconds);
    if (gg.snakeBenchmarkFrames) benchmark.SolveSubmitted();
}

void SceneSnake::Draw() {
    if (gg.snakeGpuSmoke) return;
    xx::Scissor{}.DirectDrawTo(stageMin * gg.scale, (stageMax - stageMin) * gg.scale,
        [this] { DrawStage(); });
    if (showAttachments) {
        Circle(XY{-288, -347} * gg.scale, 5.5f * gg.scale, blue);
        Rect({-46, -343}, {6, 6}, red);
    }
    gg.DrawNode(ui);
    if (gg.snakeBenchmarkFrames) {
        gg.ShaderEnd();
        benchmark.EndFrame();
        if (benchmark.Complete()) {
            benchmark.Finish();
            auto const& motion = tracks.motions.front();
            benchmark.Print(useGpu ? "gpu" : "cpu", int(tracks.motions.size()), motion.bodyCount,
                motion.speed, motion.scale, showAttachments);
            gg.running = false;
        }
    }
}

void SceneSnake::DrawStage() {
    // A faint grid and the same curve used by each head show the overlapping tracks.
    auto viewMin = (stageMin - stageCenter - viewOffset) / viewZoom;
    auto viewMax = (stageMax - stageCenter - viewOffset) / viewZoom;
    constexpr XY gridOrigin{-440, -284};
    for (double x = std::ceil((viewMin.x - gridOrigin.x) / 64.) * 64 + gridOrigin.x;
         x <= viewMax.x; x += 64)
        Line(ToScreen({x, viewMin.y}), ToScreen({x, viewMax.y}), {28, 42, 54, 255});
    for (double y = std::ceil((viewMin.y - gridOrigin.y) / 64.) * 64 + gridOrigin.y;
         y <= viewMax.y; y += 64)
        Line(ToScreen({viewMin.x, y}), ToScreen({viewMax.x, y}), {28, 42, 54, 255});
    if (useGpu) {
        gpu.DrawPrepared(gg.snakeHead, gg.snakeBody, gg.snakeTail, gg.tp_base.ui_dot,
            (stageCenter + viewOffset) * gg.scale, viewZoom * gg.scale, showAttachments, true, uint32_t(gpuReadyCount));
        return;
    }

    auto const& outline = snake::Track::DrawPath().points;
    auto& dot = gg.tp_base.ui_dot;
    auto trackScale = viewZoom * gg.scale;
    for (size_t trackIndex = 0; trackIndex < tracks.motions.size(); ++trackIndex) {
        auto const& track = tracks.motions[trackIndex].track;
        auto color = snake::TrackColor(trackIndex);
        auto origin = ToScreen(track.center);
        for (auto const& edge : outline) {
            gg.Quad().Draw(dot, dot.uvRect, origin + edge.pos * trackScale, {0, .5f},
                XY{edge.distance * trackScale, 1} / dot.Size(), edge.radians, 1, color);
        }
    }

    // Draw from tail to head so each parent covers the overlapping neck of its child.
    for (auto const& motion : tracks.motions) {
        for (size_t i = motion.segments.size(); i-- > 0;) {
            auto const& segment = motion.segments[i];
            auto& frame = i == 0 ? gg.snakeHead
                : i + 1 == motion.segments.size() ? gg.snakeTail : gg.snakeBody;
            gg.Quad().DrawFrame(frame, ToScreen(segment.position), float(motion.scale) * viewZoom * gg.scale,
                float(segment.angle));
        }
    }

    if (showAttachments) {
        for (auto const& motion : tracks.motions) {
            for (size_t i = 0; i + 1 < motion.segments.size(); ++i) {
                auto const& segment = motion.segments[i];
                auto socket = ToScreen(motion.Blue(segment));
                Circle(socket, 5.5f * viewZoom * gg.scale, blue);
                auto& dot = gg.tp_base.ui_dot;
                gg.Quad().Draw(dot, dot.uvRect, socket, gg.a5, XY{4, 4} * viewZoom * gg.scale / dot.Size(),
                    0, 1, red);

                // A short arc at the head illustrates the same limit applied to every joint.
                if (i == 0) {
                    constexpr int arcSteps = 32;
                    XY previous{};
                    float radius = float(48 * motion.scale) * viewZoom * gg.scale;
                    for (int j = 0; j <= arcSteps; ++j) {
                        auto a = segment.angle + (motion.minDegrees
                            + (motion.maxDegrees - motion.minDegrees) * j / arcSteps) * std::numbers::pi / 180;
                        XY p = socket + XY{float(std::cos(a)), float(std::sin(a))} * radius;
                        if (j) Line(previous, p, blue);
                        previous = p;
                    }
                    for (double degrees : {motion.minDegrees, motion.maxDegrees}) {
                        auto a = segment.angle + degrees * std::numbers::pi / 180;
                        Line(socket, socket + XY{float(std::cos(a)), float(std::sin(a))} * radius, blue);
                    }
                }
            }
        }
    }
}

void SceneSnake::OnResize(bool modeChanged_) {
    CancelViewDrag();
    if (ui) ui->Resize(gg.scale);
}

void SceneSnake::OnFocus(bool focused_) { CancelViewDrag(); }
