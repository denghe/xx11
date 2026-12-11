#pragma once
#include "game.h"
#include "scene_snake.h"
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
        auto& motion = scene.motion;
        auto chain = [&] {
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
        };

        std::vector<xx::Slider*> sliders;
        std::vector<xx::TextInput*> inputs;
        xx::LabelButton* restart{};
        xx::CheckBox* attachments{};
        auto visit = [&](auto&& self, xx::Node& node) -> void {
            if (node.typeId == xx::Slider::cTypeId) sliders.push_back(static_cast<xx::Slider*>(&node));
            if (node.typeId == xx::TextInput::cTypeId) inputs.push_back(static_cast<xx::TextInput*>(&node));
            if (node.typeId == xx::CheckBox::cTypeId) attachments = static_cast<xx::CheckBox*>(&node);
            if (node.typeId == xx::LabelButton::cTypeId) {
                auto* button = static_cast<xx::LabelButton*>(&node);
                if (button->RefText().text == U"Restart") restart = button;
            }
            for (auto& child : node.children) self(self, *child);
        };
        visit(visit, *scene.ui);
        check(sliders.size() == 3, "speed, scale and body sliders exist");
        check(inputs.size() == 2 && scene.minimumInput && scene.maximumInput && scene.angleStatus,
            "the two degree inputs and validation label exist");
        check(restart && attachments, "restart and attachment visibility controls exist");
        check(motion.bodyCount == 5 && closeEnough(motion.speed, 160) && closeEnough(motion.scale, .55)
            && closeEnough(motion.minDegrees, 150) && closeEnough(motion.maxDegrees, 210), "initial model defaults");
        check(scene.minimumInput->GetText() == "150" && scene.maximumInput->GetText() == "210",
            "angle inputs show the initial model values");
        chain();

        auto& speed = *sliders[0];
        auto& scale = *sliders[1];
        auto& bodies = *sliders[2];
        auto draw = [&] {
            game.ShaderEnd();
            auto before = game.drawCall;
            scene.Draw();
            game.ShaderEnd();
            auto calls = game.drawCall - before;
            check(calls > 0 && calls <= 3, "snake, markers and UI fit within three draw calls");
            game.CoutN(std::format("Snake batch smoke: bodies={} scale={:.2f} markers={} drawCall={}",
                motion.bodyCount, motion.scale, scene.showAttachments, calls));
        };
        check(closeEnough(speed.value, motion.speed / 600) && closeEnough(scale.value, (motion.scale - .15) / 1.35)
            && closeEnough(bodies.value, .05), "slider values match the initial model");

        speed.SetValueEx(0);
        check(motion.speed == 0, "speed slider pauses movement at its lower endpoint");
        auto frozen = motion.segments;
        motion.Update(.75);
        for (std::size_t i = 0; i < frozen.size(); ++i) {
            check(gap(frozen[i].position, motion.segments[i].position) == 0
                && frozen[i].angle == motion.segments[i].angle, "zero speed freezes every segment");
        }
        speed.SetValueEx(1);
        check(closeEnough(motion.speed, 600), "speed slider reaches its upper endpoint");
        auto previous = motion.segments.front().position;
        motion.Update(1. / 60);
        check(gap(previous, motion.segments.front().position) > 1, "speed slider resumes head movement");
        chain();
        speed.SetValueEx(160. / 600);

        for (int count : {0, 100, 5}) {
            auto head = motion.segments.front();
            bodies.SetValueEx(count / 100.);
            check(motion.bodyCount == count, "body slider callback updates section count");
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
            check(gap(head, motion.segments.front().position) < 1e-8, "scale edits preserve head position");
            chain();
            draw();
        }

        auto limits = [&](double minimum, double maximum) {
            check(closeEnough(motion.minDegrees, minimum) && closeEnough(motion.maxDegrees, maximum),
                "angle text callbacks apply only a valid interval");
        };
        auto invalid = [&](xx::TextInput& input, std::string_view text) {
            auto minimum = motion.minDegrees, maximum = motion.maxDegrees;
            input.SetTextEx(text);
            limits(minimum, maximum);
            check(scene.angleStatus->text == U"Use 0 <= min <= max <= 360",
                "invalid angle text presents the validation message");
            chain();
        };
        for (auto text : {"abc", "nan", "", "-1", "361", "211"}) invalid(*scene.minimumInput, text);
        scene.minimumInput->SetTextEx("150");
        limits(150, 210);
        for (auto text : {"abc", "nan", "149", "-1", "361"}) invalid(*scene.maximumInput, text);
        scene.maximumInput->SetTextEx("210");
        limits(150, 210);
        check(scene.angleStatus->text.starts_with(U"Applied:"), "corrected input clears the validation error");

        scene.minimumInput->SetTextEx("180");
        scene.maximumInput->SetTextEx("180");
        limits(180, 180);
        chain();
        for (int i = 0; i < 30; ++i) motion.Update(1. / 60);
        chain();
        scene.minimumInput->SetTextEx("0");
        scene.maximumInput->SetTextEx("360");
        limits(0, 360);
        chain();
        scene.minimumInput->SetTextEx(" 150.5 ");
        scene.maximumInput->SetTextEx("209.5");
        limits(150.5, 209.5);
        chain();
        scene.minimumInput->SetTextEx("150");
        scene.maximumInput->SetTextEx("210");
        limits(150, 210);

        attachments->onValueChanged(0);
        check(!scene.showAttachments, "attachment visibility callback turns markers off");
        draw();
        attachments->onValueChanged(1);
        check(scene.showAttachments, "attachment visibility callback turns markers on");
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
        check(gap(motion.segments.front().position, {}) < 1e-8 && motion.bodyCount == 5,
            "restart resets the head phase while preserving selected settings");
        chain();
        game.CoutN(std::format("Snake UI smoke: {} checks passed", checks));
        xx::CoutFlush();
        game.running = false;
    }
}
