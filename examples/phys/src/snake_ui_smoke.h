#pragma once
#include "game.h"
#include "scene_snake.h"
#include <limits>
#include <stdexcept>
#include <vector>

// Exercise the real controls and their callbacks without any desktop input.
namespace snake_ui_smoke {
    inline void Run(Game& game, SceneSnake& scene) {
        int checks{};
        auto check = [&](bool condition, char const* message) {
            ++checks;
            if (!condition) throw std::runtime_error(std::format("Snake UI smoke: {}", message));
        };
        auto closeEnough = [](double a, double b) { return std::abs(a - b) < 1e-9; };
        auto gap = [](snake::Vec2 a, snake::Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); };
        auto& motion = scene.tracks.motions.front();
        auto initialHead = motion.segments.front().position;
        auto initialCount = scene.tracks.motions.size();
        auto chain = [&] {
            for (auto const& motion : scene.tracks.motions) {
                check(motion.segments.size() == static_cast<std::size_t>(motion.bodyCount + 2),
                    "actual head/body/tail count matches the slider");
                auto lo = (motion.minDegrees - 180) * snake::Pi / 180;
                auto hi = (motion.maxDegrees - 180) * snake::Pi / 180;
                bool finite = true, attached = true, constrained = true;
                for (std::size_t i = 0; i < motion.segments.size(); ++i) {
                    auto const& part = motion.segments[i];
                    finite &= std::isfinite(part.position.x) && std::isfinite(part.position.y) && std::isfinite(part.angle);
                    if (!i) continue;
                    auto const& parent = motion.segments[i - 1];
                    attached &= gap(motion.Red(part), motion.Blue(parent)) < 1e-8;
                    auto relative = snake::WrapAngle(part.angle - parent.angle);
                    bool inside = relative >= lo - 1e-9 && relative <= hi + 1e-9;
                    inside |= std::abs(snake::WrapAngle(relative - lo)) < 1e-9;
                    inside |= std::abs(snake::WrapAngle(relative - hi)) < 1e-9;
                    constrained &= inside;
                }
                check(finite, "all segment transforms remain finite");
                check(attached, "each child's red anchor coincides with its parent's blue anchor");
                check(constrained, "every child observes its parent's configured angle range");
            }
        };

        std::vector<xx::Slider*> sliders;
        std::vector<xx::TextInput*> inputs;
        xx::LabelButton* restart{}, *confirmAngles{}, *fitView{};
        xx::CheckBox* attachments{};
        auto visit = [&](auto&& self, xx::Node& node) -> void {
            if (node.typeId == xx::Slider::cTypeId) sliders.push_back(static_cast<xx::Slider*>(&node));
            if (node.typeId == xx::TextInput::cTypeId) inputs.push_back(static_cast<xx::TextInput*>(&node));
            if (node.typeId == xx::CheckBox::cTypeId) attachments = static_cast<xx::CheckBox*>(&node);
            if (node.typeId == xx::LabelButton::cTypeId) {
                auto* button = static_cast<xx::LabelButton*>(&node);
                if (button->RefText().txt.text == U"Restart") restart = button;
                if (button->RefText().txt.text == U"OK") confirmAngles = button;
                if (button->RefText().txt.text == U"Fit view") fitView = button;
            }
            for (auto& child : node.children) self(self, *child);
        };
        visit(visit, *scene.ui);
        check(sliders.size() == 4, "speed, scale, body and track-count sliders exist");
        check(inputs.size() == 2 && scene.minimumInput && scene.maximumInput && scene.angleStatus,
            "the two degree inputs and validation label exist");
        check(restart && attachments && confirmAngles && fitView,
            "restart, OK, fit view and attachment visibility controls exist");
        check(initialCount == static_cast<std::size_t>(game.snakeTrackCount),
            "scene creates one snake for every requested track");
        check(motion.bodyCount == 5 && closeEnough(motion.speed, 160) && closeEnough(motion.scale, .55)
            && closeEnough(motion.minDegrees, 150) && closeEnough(motion.maxDegrees, 210), "initial model defaults");
        check(scene.minimumInput->GetText() == "150" && scene.maximumInput->GetText() == "210",
            "angle inputs show the initial model values");
        chain();

        auto& speed = *sliders[0];
        auto& scale = *sliders[1];
        auto& bodies = *sliders[2];
        auto& trackCount = *sliders[3];
        check(speed.callbackWhenBlockMoving && scale.callbackWhenBlockMoving
            && !bodies.callbackWhenBlockMoving && !trackCount.callbackWhenBlockMoving,
            "only speed and scale apply continuously during dragging");
        auto draw = [&] {
            game.ShaderEnd();
            auto before = game.drawCall;
            scene.Draw();
            game.ShaderEnd();
            auto calls = game.drawCall - before;
            // Scissored world quads share the atlas and flush only when the GPU
            // instance buffer fills. The fixed UI uses at most two more batches.
            std::size_t worldQuads = static_cast<std::size_t>(
                std::ceil(924. / (64 * scene.viewZoom)) + std::ceil(584. / (64 * scene.viewZoom))) + 4;
            for (auto const& other : scene.tracks.motions) {
                worldQuads += 240 + other.segments.size();
                if (scene.showAttachments) worldQuads += 17 * (other.segments.size() - 1) + 34;
            }
            auto worldBatches = (worldQuads + xx::Shader_Quad::maxNums - 1) / xx::Shader_Quad::maxNums;
            check(calls > 0 && calls <= worldBatches + 2,
                "track rendering stays batched within the quad buffer capacity");
            auto const& first = scene.tracks.motions.front();
            game.CoutN(std::format("Snake batch smoke: tracks={} bodies={} scale={:.2f} zoom={:.2f} markers={} drawCall={}",
                scene.tracks.motions.size(), first.bodyCount, first.scale, scene.viewZoom, scene.showAttachments, calls));
        };
        check(closeEnough(speed.value, motion.speed / 600) && closeEnough(scale.value, (motion.scale - .15) / 1.35)
            && closeEnough(bodies.value, .05), "slider values match the initial model");
        check(closeEnough(trackCount.value, snake::TrackSet::SliderValue(int(initialCount))),
            "track slider matches the configured initial count");
        auto sharedSettings = [&] {
            for (auto const& other : scene.tracks.motions) {
                check(closeEnough(other.speed, motion.speed) && closeEnough(other.scale, motion.scale)
                    && other.bodyCount == motion.bodyCount && closeEnough(other.minDegrees, motion.minDegrees)
                    && closeEnough(other.maxDegrees, motion.maxDegrees), "shared controls update every snake");
            }
        };

        speed.SetValueEx(0);
        check(motion.speed == 0, "speed slider pauses movement at its lower endpoint");
        sharedSettings();
        auto frozen = motion.segments;
        motion.Update(.75);
        for (std::size_t i = 0; i < frozen.size(); ++i) {
            check(gap(frozen[i].position, motion.segments[i].position) == 0
                && frozen[i].angle == motion.segments[i].angle, "zero speed freezes every segment");
        }
        speed.SetValueEx(1);
        check(closeEnough(motion.speed, 600), "speed slider reaches its upper endpoint");
        sharedSettings();
        auto previous = motion.segments.front().position;
        motion.Update(1. / 60);
        check(gap(previous, motion.segments.front().position) > 1, "speed slider resumes head movement");
        chain();
        speed.SetValueEx(160. / 600);

        for (int count : {0, 100, 5}) {
            auto head = motion.segments.front();
            bodies.blockMoving = true;
            bodies.value = count / 100.;
            bodies.DragEnd();
            check(motion.bodyCount == count, "body slider callback updates section count");
            sharedSettings();
            check(gap(head.position, motion.segments.front().position) < 1e-8
                && std::abs(snake::WrapAngle(head.angle - motion.segments.front().angle)) < 1e-9,
                "body slider preserves the head transform");
            chain();
            for (int i = 0; i < 12; ++i) motion.Update(1. / 60);
            chain();
            draw();
        }

        for (double value : {0., 1., (.55 - .15) / 1.35}) {
            auto head = motion.segments.front().position;
            scale.SetValueEx(value);
            check(closeEnough(motion.scale, .15 + value * 1.35), "scale slider maps both endpoints and the default");
            sharedSettings();
            check(gap(head, motion.segments.front().position) < 1e-8, "scale edits preserve head position");
            chain();
            draw();
        }

        auto limits = [&](double minimum, double maximum) {
            check(closeEnough(motion.minDegrees, minimum) && closeEnough(motion.maxDegrees, maximum),
                "only confirmed valid angles change the applied interval");
            sharedSettings();
        };
        auto edit = [&](xx::TextInput& input, std::string_view text) {
            auto minimum = motion.minDegrees, maximum = motion.maxDegrees;
            auto before = motion.segments;
            input.SetTextEx(text);
            limits(minimum, maximum);
            check(scene.angleStatus->txt.text == U"Click OK to apply angles", "angle edits request explicit confirmation");
            bool unchanged = before.size() == motion.segments.size();
            for (std::size_t i = 0; i < before.size(); ++i) {
                unchanged &= gap(before[i].position, motion.segments[i].position) == 0
                    && before[i].angle == motion.segments[i].angle;
            }
            check(unchanged, "editing angles does not re-pose the chain");
        };
        auto invalid = [&](xx::TextInput& input, std::string_view text) {
            auto minimum = motion.minDegrees, maximum = motion.maxDegrees;
            auto before = motion.segments;
            edit(input, text);
            confirmAngles->onClicked();
            limits(minimum, maximum);
            bool unchanged = before.size() == motion.segments.size();
            for (std::size_t i = 0; i < before.size(); ++i) {
                unchanged &= gap(before[i].position, motion.segments[i].position) == 0
                    && before[i].angle == motion.segments[i].angle;
            }
            check(unchanged, "invalid confirmation preserves all applied segment transforms");
            check(scene.angleStatus->txt.text == U"Use 0 <= min <= max <= 360",
                "confirming invalid angles presents the validation message");
            chain();
        };
        for (auto text : {"abc", "nan", "", "-1", "361", "211"}) invalid(*scene.minimumInput, text);
        edit(*scene.minimumInput, "150");
        confirmAngles->onClicked();
        limits(150, 210);
        for (auto text : {"abc", "nan", "149", "-1", "361"}) invalid(*scene.maximumInput, text);
        edit(*scene.maximumInput, "210");
        confirmAngles->onClicked();
        limits(150, 210);
        check(scene.angleStatus->txt.text.starts_with(U"Applied:"), "confirming corrected input clears the validation error");

        // The new minimum may temporarily exceed the previously applied maximum.
        edit(*scene.minimumInput, "220");
        edit(*scene.maximumInput, "240");
        limits(150, 210);
        confirmAngles->onClicked();
        limits(220, 240);
        chain();
        edit(*scene.minimumInput, "180");
        edit(*scene.maximumInput, "180");
        confirmAngles->onClicked();
        limits(180, 180);
        chain();
        for (int i = 0; i < 30; ++i) motion.Update(1. / 60);
        chain();
        edit(*scene.minimumInput, "0");
        edit(*scene.maximumInput, "360");
        scene.maximumInput->onSubmit(scene.maximumInput->GetText());
        limits(0, 360);
        chain();
        edit(*scene.minimumInput, " 150.5 ");
        edit(*scene.maximumInput, "209.5");
        confirmAngles->onClicked();
        limits(150.5, 209.5);
        chain();
        edit(*scene.minimumInput, "150");
        edit(*scene.maximumInput, "210");
        scene.minimumInput->onSubmit(scene.minimumInput->GetText());
        limits(150, 210);

        auto savedMouse = game.mousePos;
        auto savedZoom = scene.viewZoom;
        auto minimumZoom = std::min(.05f, savedZoom);
        auto savedOffset = scene.viewOffset;
        auto savedWindow = game.windowSize;
        auto fixedPanel = scene.panel->worldMinXY;
        auto fixedInput = scene.minimumInput->worldMinXY;
        auto modelBeforeZoom = motion.segments;
        auto modelScale = motion.scale, modelSpeed = motion.speed;
        auto pointGap = [](XY a, XY b) { return std::hypot(a.x - b.x, a.y - b.y); };
        auto anchoredWheel = [&](double amount) {
            auto cursor = game.mousePos / game.scale;
            auto point = (cursor - XY{152, -8} - scene.viewOffset) / scene.viewZoom;
            scene.OnMouseWheel(0, amount);
            check(pointGap(scene.ToScreen({point.x, point.y}), game.mousePos) < 1e-3f,
                "wheel zoom keeps the world point under the cursor stationary");
        };
        game.mousePos = XY{300, 100} * game.scale;
        anchoredWheel(1);
        check(std::abs(scene.viewZoom - savedZoom * 1.15f) < 1e-5f, "wheel up zooms in by one step");
        draw();
        anchoredWheel(-1);
        check(std::abs(scene.viewZoom - savedZoom) < 1e-5f, "wheel down reverses a zoom step");
        anchoredWheel(1000000);
        check(scene.viewZoom == 4.f, "large positive wheel input clamps scene zoom to 4x");
        draw();
        anchoredWheel(1);
        check(scene.viewZoom == 4.f, "wheel input at maximum zoom remains stable");
        anchoredWheel(-1000000);
        check(scene.viewZoom == minimumZoom, "large negative wheel input clamps scene zoom at the current lower limit");
        draw();
        anchoredWheel(-1);
        check(scene.viewZoom == minimumZoom, "wheel input at minimum zoom remains stable");

        auto stableZoom = scene.viewZoom;
        auto stableOffset = scene.viewOffset;
        auto ignoredWheel = [&](double x, double y) {
            scene.OnMouseWheel(x, y);
            check(scene.viewZoom == stableZoom && pointGap(scene.viewOffset, stableOffset) == 0,
                "unrelated or invalid wheel events leave the view unchanged");
        };
        ignoredWheel(1, 0);
        ignoredWheel(0, 0);
        ignoredWheel(0, std::numeric_limits<double>::quiet_NaN());
        ignoredWheel(0, std::numeric_limits<double>::infinity());
        ignoredWheel(0, -std::numeric_limits<double>::infinity());
        game.mousePos = XY{-500, 100} * game.scale;
        ignoredWheel(0, 1);
        game.mousePos = XY{100, 320} * game.scale;
        ignoredWheel(0, -1);
        check(pointGap(scene.panel->worldMinXY, fixedPanel) == 0
            && pointGap(scene.minimumInput->worldMinXY, fixedInput) == 0,
            "scene zoom leaves the panel and angle controls fixed");
        bool unchanged = motion.scale == modelScale && motion.speed == modelSpeed
            && motion.segments.size() == modelBeforeZoom.size();
        for (std::size_t i = 0; i < modelBeforeZoom.size(); ++i) {
            unchanged &= gap(modelBeforeZoom[i].position, motion.segments[i].position) == 0
                && modelBeforeZoom[i].angle == motion.segments[i].angle;
        }
        check(unchanged, "view zoom does not change snake scale, speed or segment transforms");

        game.SetWindowSize(savedWindow * .5f);
        scene.OnResize(false);
        check(std::abs(speed.worldScale.x - game.scale) < 1e-6f, "resizing updates the fixed UI scale");
        game.mousePos = XY{300, 100} * game.scale;
        anchoredWheel(1);
        check(scene.viewZoom > minimumZoom, "wheel zoom responds in resized screen coordinates");
        auto resizedPanel = scene.panel->worldMinXY;
        anchoredWheel(-1);
        check(pointGap(scene.panel->worldMinXY, resizedPanel) == 0, "zoom after resize does not move the UI");
        game.SetWindowSize(savedWindow);
        scene.OnResize(false);
        scene.viewZoom = savedZoom;
        scene.viewOffset = savedOffset;
        game.mousePos = savedMouse;
        check(pointGap(scene.panel->worldMinXY, fixedPanel) == 0
            && pointGap(scene.minimumInput->worldMinXY, fixedInput) == 0,
            "restoring the window size restores fixed UI transforms");

        // Drive the same per-frame input path as a real drag, without desktop input.
        auto panChecks = checks;
        auto savedDelta = game.delta;
        auto savedFocus = game.focused;
        auto savedRight = game.mouse[GLFW_MOUSE_BUTTON_RIGHT];
        auto savedLeft = game.mouse[GLFW_MOUSE_BUTTON_LEFT];
        auto savedConsoleVisible = game.console && game.console->visible;
        game.focused = true;
        if (game.console) game.console->visible = false;
        auto panFrame = [&](XY cursor, bool rightDown, float dt = 1.f / 60) {
            game.mousePos = cursor * game.scale;
            if (rightDown) game.mouse[GLFW_MOUSE_BUTTON_RIGHT].Press();
            else game.mouse[GLFW_MOUSE_BUTTON_RIGHT].Release();
            game.delta = dt;
            scene.UpdateView();
        };
        auto resetPan = [&](float zoom = 1.f) {
            game.mouse[GLFW_MOUSE_BUTTON_RIGHT].Release();
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
            scene.OnFocus(false);
            scene.OnFocus(true);
            scene.viewOffset = {};
            scene.viewZoom = zoom;
            panFrame({100, 0}, false);
        };
        auto fling = [&] {
            resetPan();
            panFrame({100, 0}, true);
            for (int i = 1; i <= 3; ++i) panFrame({100.f + 30 * i, 0}, true);
            panFrame({190, 0}, false);
        };
        auto cancelFling = [&](auto cancel, char const* message) {
            fling();
            auto offset = scene.viewOffset;
            cancel();
            panFrame({190, 0}, false);
            check(pointGap(scene.viewOffset, offset) == 0, message);
        };
        for (float zoom : {.05f, 4.f}) {
            resetPan(zoom);
            auto before = scene.ToScreen({40, 20});
            panFrame({100, 0}, true);
            panFrame({160, -30}, true);
            check(pointGap(scene.viewOffset, {60, -30}) < 1e-4f
                && pointGap(scene.ToScreen({40, 20}) - before, XY{60, -30} * game.scale) < 1e-3f,
                "right drag follows the pointer at either zoom limit");
            panFrame({700, -400}, true);
            check(pointGap(scene.viewOffset, {600, -400}) < 1e-3f,
                "a drag begun inside the scene continues beyond its bounds");
            check(pointGap(scene.panel->worldMinXY, fixedPanel) == 0
                && pointGap(scene.minimumInput->worldMinXY, fixedInput) == 0,
                "panning leaves the configuration panel fixed");
            draw();
        }
        fling();
        auto releaseOffset = scene.viewOffset;
        panFrame({190, 0}, false);
        auto firstStep = scene.viewOffset.x - releaseOffset.x;
        auto beforeSecond = scene.viewOffset;
        panFrame({190, 0}, false);
        auto secondStep = scene.viewOffset.x - beforeSecond.x;
        check(firstStep > 0 && secondStep > 0 && secondStep < firstStep && scene.viewOffset.y == 0,
            "release keeps moving in the drag direction with decreasing speed");
        for (int i = 0; i < 240; ++i) panFrame({190, 0}, false);
        auto stoppedOffset = scene.viewOffset;
        for (int i = 0; i < 10; ++i) panFrame({190, 0}, false);
        check(pointGap(scene.viewOffset, stoppedOffset) == 0, "inertia eventually comes to rest");

        fling();
        auto regrabOffset = scene.viewOffset;
        panFrame({100, 0}, true);
        panFrame({100, 0}, true);
        panFrame({100, 0}, false);
        panFrame({100, 0}, false);
        check(pointGap(scene.viewOffset, regrabOffset) == 0, "a new right press immediately stops inertia");
        resetPan();
        panFrame({100, 0}, true);
        panFrame({160, 0}, true);
        for (int i = 0; i < 30; ++i) panFrame({160, 0}, true);
        auto heldOffset = scene.viewOffset;
        panFrame({160, 0}, false);
        panFrame({160, 0}, false);
        check(pointGap(scene.viewOffset, heldOffset) == 0,
            "holding still longer than the sample window releases without stale inertia");

        for (XY outside : {XY{-500, 0}, XY{100, 320}}) {
            resetPan();
            panFrame(outside, true);
            panFrame({100, 0}, true);
            panFrame({160, 40}, true);
            panFrame({160, 40}, false);
            check(scene.viewOffset.IsZeroSimple(), "a right press outside the scene cannot begin a drag by entering it");
        }
        resetPan();
        game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
        panFrame({100, 0}, false);
        panFrame({160, 40}, false);
        check(scene.viewOffset.IsZeroSimple(), "left-button input does not pan the scene");
        panFrame({100, 0}, true);
        panFrame({160, 40}, true);
        check(scene.viewOffset.IsZeroSimple(), "a simultaneous left-button drag prevents starting a right drag");

        cancelFling([&] { scene.OnFocus(false); }, "losing focus cancels inertia");
        cancelFling([&] { game.focused = false; }, "unfocused input cannot advance inertia");
        game.focused = true;
        resetPan();
        panFrame({100, 0}, true);
        panFrame({160, 0}, true);
        scene.OnFocus(false);
        scene.OnFocus(true);
        panFrame({200, 0}, true);
        panFrame({200, 0}, false);
        check(pointGap(scene.viewOffset, {60, 0}) < 1e-4f,
            "focus changes cancel a held drag until the button is released");

        cancelFling([&] { scene.OnResize(false); }, "resizing cancels inertia");
        resetPan(4.f);
        panFrame({100, 0}, true);
        panFrame({160, 0}, true);
        game.SetWindowSize(savedWindow * .5f);
        scene.OnResize(false);
        panFrame({200, 0}, true);
        check(pointGap(scene.viewOffset, {60, 0}) < 1e-4f, "resize during a held drag does not jump the scene");
        panFrame({100, 0}, false);
        panFrame({100, 0}, true);
        panFrame({160, -30}, true);
        check(pointGap(scene.viewOffset, {120, -30}) < 1e-3f,
            "right drag follows screen distance after resizing at non-default zoom");
        game.SetWindowSize(savedWindow);
        scene.OnResize(false);

        for (float dt : {0.f, -.01f, .2f, std::numeric_limits<float>::quiet_NaN(),
                         std::numeric_limits<float>::infinity()}) {
            cancelFling([&] { panFrame({190, 0}, false, dt); },
                "invalid or stalled frame deltas cancel inertia without moving the view");
        }
        resetPan();
        panFrame({100, 0}, true);
        panFrame({140, -20}, false);
        check(scene.viewOffset.x >= 40 && scene.viewOffset.y <= -20,
            "the release frame includes the pointer's final movement");
        auto finalMotion = scene.viewOffset;
        panFrame({140, -20}, false);
        check(scene.viewOffset.x > finalMotion.x && scene.viewOffset.y < finalMotion.y,
            "final release movement contributes to inertia");
        resetPan();
        panFrame({100, 0}, true);
        panFrame({100100, 0}, true);
        auto fastOffset = scene.viewOffset;
        panFrame({100100, 0}, false);
        check(std::isfinite(scene.viewOffset.x) && scene.viewOffset.x > fastOffset.x
            && scene.viewOffset.x - fastOffset.x <= 6000.f / 60 + .02f,
            "extreme pointer movement produces finite, speed-limited inertia");

        fling();
        game.mousePos = XY{190, 0} * game.scale;
        anchoredWheel(1);
        auto wheelOffset = scene.viewOffset;
        panFrame({190, 0}, false);
        check(pointGap(scene.viewOffset, wheelOffset) == 0, "wheel zoom stops existing inertia");
        resetPan();
        panFrame({100, 0}, true);
        panFrame({140, 0}, true);
        anchoredWheel(1);
        wheelOffset = scene.viewOffset;
        panFrame({140, 0}, true);
        check(pointGap(scene.viewOffset, wheelOffset) == 0, "zoom during a drag keeps the pointer baseline stable");
        panFrame({160, 10}, true);
        check(pointGap(scene.viewOffset - wheelOffset, {20, 10}) < 1e-4f,
            "dragging continues normally after a wheel zoom");
        if (game.console) {
            cancelFling([&] { game.console->visible = true; }, "opening the console cancels scene inertia");
            game.console->visible = false;
        }
        scene.OnFocus(false);
        game.mouse[GLFW_MOUSE_BUTTON_RIGHT] = savedRight;
        game.mouse[GLFW_MOUSE_BUTTON_LEFT] = savedLeft;
        game.focused = savedFocus;
        scene.OnFocus(savedFocus);
        game.delta = savedDelta;
        if (game.console) game.console->visible = savedConsoleVisible;
        scene.viewZoom = savedZoom;
        scene.viewOffset = savedOffset;
        game.mousePos = savedMouse;
        game.CoutN(std::format("Snake pan smoke: {} checks passed", checks - panChecks));

        attachments->SetValueEx(false);
        check(!attachments->value && !scene.showAttachments, "attachment checkbox turns markers off");
        draw();
        attachments->Click();
        check(attachments->value && scene.showAttachments, "clicking the attachment checkbox turns markers on");
        draw();
        scene.ui->Resize({.5f, .5f});
        check(std::abs(speed.worldScale.x - .5f) < 1e-6f && std::abs(speed.worldScale.y - .5f) < 1e-6f,
            "configuration controls inherit resized root transforms");
        draw();
        scene.OnResize(false);
        check(std::abs(speed.worldScale.x - game.scale) < 1e-6f
            && std::abs(speed.worldScale.y - game.scale) < 1e-6f,
            "scene resize restores the current window scale");
        draw();
        restart->onClicked();
        check(gap(motion.segments.front().position, initialHead) < 1e-8 && motion.bodyCount == 5,
            "restart resets the head phase while preserving selected settings");
        chain();

        // Count changes can reallocate the motions. Do not use the old motion reference
        // or its editing helpers below; exercise the same controls against fresh snakes.
        auto trackChecks = checks;
        speed.SetValueEx(.5);
        scale.SetValueEx((.35 - .15) / 1.35);
        bodies.SetValueEx(.07);
        scene.minimumInput->SetTextEx("140");
        scene.maximumInput->SetTextEx("220");
        confirmAngles->onClicked();
        for (int count : {snake::TrackSet::MinTracks, 100, snake::TrackSet::MaxTracks,
                         snake::TrackSet::DefaultTracks, static_cast<int>(initialCount)}) {
            auto previousCount = scene.tracks.motions.size();
            trackCount.blockMoving = true;
            trackCount.value = snake::TrackSet::SliderValue(count);
            trackCount.FillTransRecursive();
            auto* readout = trackCount.FindFirstType<xx::Label>();
            check(readout && readout->txt.text == xx::StringU8ToU32(std::to_string(count))
                && scene.tracks.motions.size() == previousCount,
                "track slider previews the exact pending count without applying it before release");
            trackCount.DragEnd();
            check(scene.tracks.motions.size() == static_cast<std::size_t>(count),
                "track slider creates exactly one snake per track at both count endpoints");
            for (auto const& other : scene.tracks.motions) {
                check(closeEnough(other.speed, 300) && closeEnough(other.scale, .35) && other.bodyCount == 7
                    && closeEnough(other.minDegrees, 140) && closeEnough(other.maxDegrees, 220),
                    "new and retained snakes inherit the selected shared settings");
            }
            chain();
            scene.viewZoom = 4.f;
            scene.viewOffset = {1000, -1000};
            fitView->onClicked();
            auto bounds = scene.tracks.GetBounds();
            auto low = scene.ToScreen(bounds.min) / game.scale;
            auto high = scene.ToScreen(bounds.max) / game.scale;
            check(low.x >= -304.f - 1e-3f && low.y >= -300.f - 1e-3f
                && high.x <= 620.f + 1e-3f && high.y <= 284.f + 1e-3f,
                "fit view keeps the full track and snake bounds inside the stage");
            auto fitZoom = scene.viewZoom;
            if (count == snake::TrackSet::MaxTracks)
                check(fitZoom < .05f, "the largest layout requires zoom below the ordinary wheel limit");
            game.mousePos = XY{152, -8} * game.scale;
            scene.OnMouseWheel(0, 1);
            scene.OnMouseWheel(0, -1000000);
            check(scene.viewZoom == std::min(.05f, fitZoom),
                "wheel lower limit follows the most recent fit across track count changes");
            game.mousePos = savedMouse;
            fitView->onClicked();

            restart->onClicked();
            std::vector<snake::Vec2> starts;
            for (auto const& other : scene.tracks.motions) starts.push_back(other.segments.front().position);
            auto advanceDelta = game.delta;
            game.delta = .1f;
            scene.Update();
            game.delta = advanceDelta;
            for (std::size_t i = 0; i < starts.size(); ++i) {
                check(gap(starts[i], scene.tracks.motions[i].segments.front().position) > 1,
                    "each track advances its own snake");
            }
            chain();
            restart->onClicked();
            for (std::size_t i = 0; i < starts.size(); ++i) {
                check(gap(starts[i], scene.tracks.motions[i].segments.front().position) < 1e-8,
                    "restart restores every snake's staggered starting position");
            }
            draw();
        }
        game.CoutN(std::format("Snake multi-track smoke: {} checks passed", checks - trackChecks));
        game.CoutN(std::format("Snake UI smoke: {} checks passed", checks));
        xx::CoutFlush();
        game.running = false;
    }
}
