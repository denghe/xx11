#include "../../examples/phys/src/snake_motion.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
    int checks{};

    void Check(bool condition, char const* message) {
        ++checks;
        if (!condition) throw std::runtime_error(message);
    }

    double Gap(snake::Vec2 a, snake::Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

    void CheckChain(snake::Motion const& motion) {
        Check(motion.segments.size() == static_cast<std::size_t>(motion.bodyCount + 2), "head/body/tail count");
        auto lo = (motion.minDegrees - 180) * snake::Pi / 180;
        auto hi = (motion.maxDegrees - 180) * snake::Pi / 180;
        for (std::size_t i = 0; i < motion.segments.size(); ++i) {
            auto const& part = motion.segments[i];
            Check(std::isfinite(part.position.x) && std::isfinite(part.position.y) && std::isfinite(part.angle), "finite transform");
            if (!i) continue;
            auto const& parent = motion.segments[i - 1];
            Check(Gap(motion.Red(part), motion.Blue(parent)) < 1e-8, "red/blue anchors must coincide");
            auto relative = snake::WrapAngle(part.angle - parent.angle);
            bool inside = relative >= lo - 1e-9 && relative <= hi + 1e-9;
            // +pi and -pi represent the same direction at the range endpoints.
            inside |= std::abs(snake::WrapAngle(relative - lo)) < 1e-9;
            inside |= std::abs(snake::WrapAngle(relative - hi)) < 1e-9;
            Check(inside, "child angle inside parent socket limits");
        }
    }
}

int main() {
    try {
        snake::Motion motion;
        motion.Reset();
        Check(Gap(motion.segments.front().position, {}) < 1e-8, "head starts at figure-eight center");
        Check(motion.bodyCount == 5, "five initial body sections");
        for (int count : { 0, 5, 100 }) {
            auto before = motion.segments.front();
            motion.ResizeBody(count);
            Check(Gap(before.position, motion.segments.front().position) < 1e-8, "resize preserves head location");
            Check(std::abs(snake::WrapAngle(before.angle - motion.segments.front().angle)) < 1e-9, "resize preserves head heading");
            for (auto range : { std::array{150., 210.}, std::array{150., 180.}, std::array{180., 180.},
                                std::array{0., 360.}, std::array{0., 10.}, std::array{350., 360.},
                                std::array{0., 0.}, std::array{360., 360.} }) {
                motion.minDegrees = range[0];
                motion.maxDegrees = range[1];
                motion.Repose();
                CheckChain(motion);
                for (int frame = 0; frame < 120; ++frame) {
                    motion.Update(1. / 30);
                    CheckChain(motion);
                }
            }
        }

        motion.minDegrees = 150;
        motion.maxDegrees = 210;
        for (double scale : { .05, .2, .55, 2.0 }) {
            motion.scale = scale;
            motion.Repose();
            motion.speed = 600;
            motion.Update(.75);
            CheckChain(motion);
        }
        motion.speed = 0;
        auto frozen = motion.segments;
        motion.Update(20);
        for (std::size_t i = 0; i < frozen.size(); ++i) {
            Check(Gap(frozen[i].position, motion.segments[i].position) == 0 && frozen[i].angle == motion.segments[i].angle,
                "zero speed freezes every segment");
        }
        motion.speed = 160;
        for (double delta : { 0., -.1, std::numeric_limits<double>::quiet_NaN(), 3., 1e9 }) {
            motion.Update(delta);
            CheckChain(motion);
        }

        // Summed small head displacements measure arc speed through both loops.
        snake::Motion travel;
        travel.bodyCount = 0;
        travel.Reset();
        auto previous = travel.segments.front().position;
        double length{};
        for (int i = 0; i < 2400; ++i) {
            travel.Update(1. / 240);
            auto point = travel.segments.front().position;
            auto increment = Gap(point, previous);
            Check(std::abs(increment - travel.speed / 240) < .001, "roughly constant local arc speed");
            length += increment;
            previous = point;
        }
        Check(std::abs(length - travel.speed * 10) < .1, "roughly constant overall arc speed");
        auto headBeforeClamp = motion.segments.front();
        motion.ResizeBody(-20);
        Check(motion.bodyCount == 0, "negative body count clamps to zero");
        motion.ResizeBody(1000);
        Check(motion.bodyCount == 100, "body count clamps to one hundred");
        Check(Gap(headBeforeClamp.position, motion.segments.front().position) < 1e-8, "clamped resize preserves head");
        CheckChain(motion);
        std::cout << "Snake motion: " << checks << " checks passed\n";
        return EXIT_SUCCESS;
    } catch (std::exception const& error) {
        std::cerr << "Snake motion failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
