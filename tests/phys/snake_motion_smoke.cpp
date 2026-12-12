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

    void CheckHeadOnTrack(snake::Motion const& motion) {
        auto local = motion.segments.front().position - motion.track.center;
        auto x = local.x / snake::Track::HalfWidth;
        auto y = local.y / snake::Track::HalfHeight;
        Check(std::abs(x) <= 1 + 1e-9 && std::abs(y) <= 1 + 1e-9, "head stays in its assigned track bounds");
        Check(std::abs(y * y - 4 * x * x * (1 - x * x)) < 1e-9,
            "head follows the same figure-eight curve used for drawing");
    }

    void CheckTrackSet() {
        snake::TrackSet tracks;
        Check(tracks.motions.size() == snake::TrackSet::DefaultTracks, "default number of tracks");
        for (auto const& motion : tracks.motions) {
            CheckChain(motion);
            CheckHeadOnTrack(motion);
        }
        auto before = tracks.motions.front().segments.front().position;
        tracks.Update(.25);
        Check(Gap(before, tracks.motions.front().segments.front().position) > 1, "all-track update advances snakes");
        for (auto const& motion : tracks.motions) CheckHeadOnTrack(motion);

        // Reflow translates whole settled chains, preserving progress and all joints.
        auto old = tracks.motions;
        tracks.SetCount(17);
        Check(tracks.motions.size() == 17, "adding tracks creates exactly one snake per track");
        for (std::size_t i = 0; i < old.size(); ++i) {
            auto const& motion = tracks.motions[i];
            auto movement = motion.track.center - old[i].track.center;
            for (std::size_t j = 0; j < motion.segments.size(); ++j) {
                Check(Gap(motion.segments[j].position, old[i].segments[j].position + movement) < 1e-8,
                    "reflow preserves every segment's location relative to its track");
                Check(motion.segments[j].angle == old[i].segments[j].angle, "reflow preserves every segment's heading");
            }
        }
        for (auto const& motion : tracks.motions) {
            CheckHeadOnTrack(motion);
            CheckChain(motion);
        }

        auto& first = tracks.motions.front();
        first.speed = 275;
        first.scale = .35;
        first.ResizeBody(9);
        first.minDegrees = 140;
        first.maxDegrees = 220;
        tracks.SetCount(18);
        auto const& added = tracks.motions.back();
        Check(added.speed == 275 && added.scale == .35 && added.bodyCount == 9
            && added.minDegrees == 140 && added.maxDegrees == 220, "new snakes inherit current control settings");
        CheckChain(added);
        CheckHeadOnTrack(added);
        auto initial = added.segments.front();
        tracks.Update(.3);
        tracks.Reset();
        Check(Gap(initial.position, tracks.motions.back().segments.front().position) < 1e-8,
            "restart preserves each track's configured initial phase");
        Check(tracks.motions.back().speed == 275 && tracks.motions.back().bodyCount == 9,
            "restart preserves current motion settings");

        for (int count : { -4, 1, 2, 8, 25, 100, 1000, 1001 }) {
            tracks.SetCount(count);
            auto expected = std::clamp(count, snake::TrackSet::MinTracks, snake::TrackSet::MaxTracks);
            Check(tracks.motions.size() == static_cast<std::size_t>(expected), "track count clamps to supported range");
            auto bounds = tracks.GetBounds();
            auto width = bounds.max.x - bounds.min.x, height = bounds.max.y - bounds.min.y;
            Check(width > 0 && height > 0, "layout bounds have positive area");
            if (expected >= 3) Check(width / height > .8 && width / height < 2.5, "layout wraps into compact rows");
            for (std::size_t i = 0; i < tracks.motions.size(); ++i) {
                auto const& motion = tracks.motions[i];
                for (int sample = 0; sample < 64; ++sample) {
                    auto point = motion.track.Point(snake::Tau * sample / 64);
                    Check(point.x >= bounds.min.x && point.x <= bounds.max.x
                        && point.y >= bounds.min.y && point.y <= bounds.max.y, "fit bounds contain every drawn track");
                }
                for (std::size_t j = 0; j < i; ++j) {
                    Check(Gap(motion.track.center, tracks.motions[j].track.center) > 1,
                        "overlapping tracks retain distinct centers");
                    Check(std::abs(motion.startFraction - tracks.motions[j].startFraction) > 1e-8,
                        "each snake starts at a distinct arc phase");
                }
                CheckHeadOnTrack(motion);
                CheckChain(motion);
            }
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
        CheckTrackSet();
        std::cout << "Snake motion: " << checks << " checks passed\n";
        return EXIT_SUCCESS;
    } catch (std::exception const& error) {
        std::cerr << "Snake motion failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
