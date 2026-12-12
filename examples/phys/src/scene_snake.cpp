#include "pch.h"
#include "game.h"
#include "scene_snake.h"
#include "scene_menu.h"
#include "snake_ui_smoke.h"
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
    motion.Reset();
    CancelViewDrag();

    ui.Emplace()->InitRoot(gg.scale);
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
    label({20, -20}, "SNAKE", 34, accent);
    label({20, -67}, "Figure-eight / linked sprites", 16);
    label({20, -120}, "Movement speed", 19, xx::RGBA8_White);
    label({20, -211}, "Snake scale", 19, xx::RGBA8_White);
    label({20, -302}, "Body segments  /  0 - 100", 19, xx::RGBA8_White);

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
                      std::function<void(double)> changed) {
        auto control = panel->Make<xx::Slider>();
        control->SetSkin(skin);
        control->valueToString = std::move(format);
        control->Init(102, {20, y}, gg.a7, 36, 0, 178, 66, value)("");
        control->callbackWhenBlockMoving = true;
        control->onChanged = std::move(changed);
    };
    slider(-153, motion.speed / 600.,
        [](double v) { return std::format("{:.0f}", v * 600); },
        [this](double v) { motion.speed = v * 600; });
    label({20, -191}, "0 = pause               pixels / sec", 13);
    slider(-244, (motion.scale - .15) / 1.35,
        [](double v) { return std::format("{:.2f}x", .15 + v * 1.35); },
        [this](double v) { motion.scale = .15 + v * 1.35; motion.Repose(); });
    label({20, -282}, "0.15x - 1.50x", 13);
    slider(-335, motion.bodyCount / 100.,
        [](double v) { return std::format("{}", int(std::lround(v * 100))); },
        [this](double v) { motion.ResizeBody(int(std::lround(v * 100))); });
    label({20, -373}, "Head and tail are always attached", 13);

    auto button = [&](XY position, XY size, std::string_view text, std::function<void()> clicked) {
        auto control = panel->Make<xx::LabelButton>();
        control->SetSkin(skin);
        control->Init(102, position, gg.a7, 0, size).SetTextFTR(text);
        control->onClicked = std::move(clicked);
    };

    label({20, -416}, "Joint angle / degrees", 19, xx::RGBA8_White);
    label({20, -451}, "Minimum", 15);
    label({148, -451}, "Maximum", 15);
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
    minimumInput = input({20, -475}, "150");
    maximumInput = input({148, -475}, "210");
    button({20, -527}, {244, 32}, "OK", [this] { ApplyAngles(); });
    angleStatus = label({20, -571}, "Applied: 150 - 210 deg", 15, accent);
    label({20, -594}, "Local +X = 0 deg; rear = 180 deg", 13);

    auto markers = panel->Make<xx::CheckBox>();
    markers->SetSkin(skin);
    markers->Init(102, {20, -622}, gg.a7, {244, 32}, true).SetText("Show attachments");
    markers->onValueChanged = [this](int32_t value) { showAttachments = value != 0; };

    button({20, -675}, {116, 38}, "Restart", [this] { motion.Reset(); });
    button({148, -675}, {116, 38}, "Menu", [] { gg.SwitchScene<SceneMenu>(); });
    label({20, -731}, "Esc: menu   |   Ctrl+Shift+Tab: console", 14);

    ui->Make<xx::Label>()->Init(10, {-294, 352}, gg.a7, 26, accent).SetText("snake");
    ui->Make<xx::Label>()->Init(10, {-294, 315}, gg.a7, 16, muted)
        .SetText("Right-drag: pan with inertia  |  Wheel: zoom (0.25x - 4x)");
    ui->Make<xx::Label>()->Init(10, {-272, -338}, gg.a7, 15, blue).SetText("Blue: parent socket");
    ui->Make<xx::Label>()->Init(10, {-30, -338}, gg.a7, 15, red).SetText("Red: child attachment");
    ui->Make<xx::Label>()->Init(10, {-294, -369}, gg.a7, 14, muted)
        .SetText("Red joins blue. The angle arc is relative to the parent sprite.");
    if (gg.snakeSmoke) snake_ui_smoke::Run(gg, *this);
}

void SceneSnake::ApplyAngles() {
    if (!minimumInput || !maximumInput) return;
    double minimum{}, maximum{};
    bool valid = ParseDegrees(minimumInput->GetText(), minimum)
        && ParseDegrees(maximumInput->GetText(), maximum) && minimum <= maximum;
    if (valid) {
        motion.minDegrees = minimum;
        motion.maxDegrees = maximum;
        motion.Repose();
        angleStatus->SetText(std::format("Applied: {:g} - {:g} deg", minimum, maximum));
        angleStatus->color = accent;
    } else {
        angleStatus->SetText("Use 0 <= min <= max <= 360");
        angleStatus->color = red;
    }
    angleStatus->FillTrans();
}

XY SceneSnake::ToScreen(snake::Vec2 point) const {
    return (stageCenter + viewOffset + XY{float(point.x), float(point.y)} * viewZoom) * gg.scale;
}

void SceneSnake::OnMouseWheel(double, double yoffset) {
    if (!std::isfinite(yoffset) || yoffset == 0) return;
    auto cursor = gg.mousePos / gg.scale;
    if (cursor.x < stageMin.x || cursor.x > stageMax.x
        || cursor.y < stageMin.y || cursor.y > stageMax.y) return;
    auto zoom = float(std::clamp(viewZoom * std::pow(1.15, yoffset), .25, 4.));
    if (zoom == viewZoom) return;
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

void SceneSnake::Update() {
    UpdateView();
    motion.Update(gg.delta);
}

void SceneSnake::Draw() {
    xx::Scissor{}.DirectDrawTo(stageMin * gg.scale, (stageMax - stageMin) * gg.scale,
        [this] { DrawStage(); });
    if (showAttachments) {
        Circle(XY{-288, -347} * gg.scale, 5.5f * gg.scale, blue);
        Rect({-46, -343}, {6, 6}, red);
    }
    gg.DrawNode(ui);
}

void SceneSnake::DrawStage() {
    // A faint grid and the actual head trajectory make the figure-eight easy to see.
    auto viewMin = (stageMin - stageCenter - viewOffset) / viewZoom;
    auto viewMax = (stageMax - stageCenter - viewOffset) / viewZoom;
    constexpr XY gridOrigin{-440, -284};
    for (double x = std::ceil((viewMin.x - gridOrigin.x) / 64.) * 64 + gridOrigin.x;
         x <= viewMax.x; x += 64)
        Line(ToScreen({x, viewMin.y}), ToScreen({x, viewMax.y}), {28, 42, 54, 255});
    for (double y = std::ceil((viewMin.y - gridOrigin.y) / 64.) * 64 + gridOrigin.y;
         y <= viewMax.y; y += 64)
        Line(ToScreen({viewMin.x, y}), ToScreen({viewMax.x, y}), {28, 42, 54, 255});
    constexpr int pathSteps = 240;
    auto previous = ToScreen({});
    for (int i = 1; i <= pathSteps; ++i) {
        auto t = i * (2. * std::numbers::pi / pathSteps);
        auto p = ToScreen({300 * std::sin(t), 180 * std::sin(t * 2)});
        Line(previous, p, {53, 79, 87, 255});
        previous = p;
    }

    // Draw from tail to head so each parent covers the overlapping neck of its child.
    for (size_t i = motion.segments.size(); i-- > 0;) {
        auto const& segment = motion.segments[i];
        auto& frame = i == 0 ? gg.snakeHead
            : i + 1 == motion.segments.size() ? gg.snakeTail : gg.snakeBody;
        gg.Quad().DrawFrame(frame, ToScreen(segment.position), float(motion.scale) * viewZoom * gg.scale,
            float(segment.angle));
    }

    if (showAttachments) {
        for (size_t i = 0; i + 1 < motion.segments.size(); ++i) {
            auto const& segment = motion.segments[i];
            auto offset = 56. * motion.scale;
            auto socket = ToScreen({segment.position.x - std::cos(segment.angle) * offset,
                segment.position.y - std::sin(segment.angle) * offset});
            Circle(socket, 5.5f * viewZoom * gg.scale, blue);
            auto& dot = gg.tp_base.ui_dot;
            gg.Quad().Draw(dot, dot.uvRect, socket, gg.a5, XY{4, 4} * viewZoom * gg.scale / dot.Size(),
                0, 1, red);

            // A short arc at the head illustrates the same limit applied to every joint.
            if (i == 0) {
                constexpr int arcSteps = 32;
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

void SceneSnake::OnResize(bool modeChanged_) {
    CancelViewDrag();
    ui->Resize(gg.scale);
}

void SceneSnake::OnFocus(bool focused_) { CancelViewDrag(); }
