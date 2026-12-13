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

    // Fit the independent analytic curve to both coordinates. asin(x) supplies
    // both branches, while tangent projection also works at an x extremum.
    double CurveGap(snake::Vec2 local) {
        snake::Track analytic;
        auto phase = std::asin(std::clamp(local.x / snake::Track::HalfWidth, -1., 1.));
        double result = 1e30;
        for (double candidate : {phase, snake::Pi - phase}) {
            for (int i = 0; i < 8; ++i) {
                auto difference = analytic.Point(candidate) - local;
                auto tangent = analytic.Tangent(candidate);
                candidate -= (difference.x * tangent.x + difference.y * tangent.y)
                    / (tangent.x * tangent.x + tangent.y * tangent.y);
            }
            result = std::min(result, Gap(analytic.Point(candidate), local));
        }
        return result;
    }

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
        Check(CurveGap(local) <= .001,
            "head follows the same figure-eight curve used for drawing");
    }

    void CheckCacheGeometry() {
        auto& cache = snake::Track::PathCache();
        Check(cache.loop && cache.totalDistance > 0 && cache.stepDistance > 0,
            "track shares a valid closed path cache");
        double maximumError = 0;
        for (int i = 0; i < 8192; ++i) {
            auto distance = static_cast<float>(double(cache.totalDistance) * i / 8192);
            auto sample = snake::Track::Sample(distance);
            maximumError = std::max(maximumError, CurveGap(sample.position));
            Check(std::isfinite(sample.angle), "cached track headings remain finite");
        }
        Check(maximumError <= .001, "complete cached lap stays within one thousandth of a pixel of analytic track");

        auto end = snake::Track::Sample(std::nextafter(cache.totalDistance, 0.f));
        auto begin = snake::Track::Sample(0.f);
        Check(Gap(end.position, begin.position) <= .001,
            "last partial cache interval joins the origin continuously");
        Check(std::abs(snake::WrapAngle(end.angle - begin.angle)) < .002,
            "heading remains continuous over the physical lap seam");
        auto lastDistance = static_cast<float>(double(cache.points.size() - 1) * cache.stepDistance);
        auto middleDistance = lastDistance + (cache.totalDistance - lastDistance) * .5f;
        auto middle = snake::Track::Sample(middleDistance);
        Check(CurveGap(middle.position) <= .001, "partial last cache interval stays on analytic track");
        Check(Gap(middle.position, begin.position) < cache.stepDistance,
            "partial last cache interval uses its physical remaining length");

        bool angleSeam = false;
        for (std::size_t i = 1; i < cache.points.size(); ++i) {
            auto const& before = cache.points[i - 1];
            auto const& after = cache.points[i];
            if (std::abs(double(after.radians) - before.radians) <= snake::Pi) continue;
            angleSeam = true;
            auto distance = static_cast<float>((double(i) - .5) * cache.stepDistance);
            auto sample = snake::Track::Sample(distance);
            Check(std::abs(snake::WrapAngle(sample.angle - before.radians)) < .01
                && std::abs(snake::WrapAngle(sample.angle - after.radians)) < .01,
                "heading interpolation takes the short direction across plus/minus pi");
        }
        Check(angleSeam, "figure-eight exercises a cached heading seam");

        auto const& draw = snake::Track::DrawPath();
        Check(draw.loop && !draw.points.empty(), "drawing uses a shared closed local path");
        for (auto const& point : draw.points) {
            Check(CurveGap({point.pos.x, point.pos.y}) <= .001,
                "drawn track samples follow the same analytic curve");
        }
        std::cout << "Track cache maximum geometric error: " << maximumError << " pixels\n";
    }

    void CheckCachedMotion() {
        // Each frame travels much less than one cache interval. Interpolation
        // must still move every frame, including at the smallest sprite scale.
        for (double fraction : {0., .37, .9999}) {
            snake::Motion slow;
            slow.bodyCount = 0;
            slow.scale = .01;
            slow.speed = .5;
            slow.startFraction = fraction;
            slow.Reset();
            auto previous = slow.segments.front().position;
            for (int i = 0; i < 480; ++i) {
                slow.Update(1. / 240);
                auto point = slow.segments.front().position;
                auto increment = Gap(point, previous);
                Check(increment > 0 && std::abs(increment - slow.speed / 240) < .001,
                    "sub-sample movement remains smooth at small scale and nonzero phases");
                CheckHeadOnTrack(slow);
                CheckChain(slow);
                previous = point;
            }
        }

        // A float cursor would lose these increments near the middle of a lap.
        // Double progress must reach interpolation before positions are rendered.
        for (double fraction : {.37, .49}) {
            snake::Motion slow;
            slow.bodyCount = 0;
            slow.speed = .001;
            slow.startFraction = fraction;
            slow.Reset();
            auto initial = slow.segments.front().position;
            auto previous = initial;
            double traveled = 0;
            for (int i = 0; i < 2400; ++i) {
                slow.Update(1. / 240);
                auto point = slow.segments.front().position;
                auto increment = Gap(point, previous);
                Check(increment > 0 && increment < .00001,
                    "very slow movement retains positive sub-float increments every frame");
                traveled += increment;
                previous = point;
            }
            Check(std::abs(traveled - .01) <= .0001,
                "very slow motion preserves its configured ten-second travel distance");
            Check(std::abs(Gap(previous, initial) - .01) <= .0001,
                "very slow motion advances continuously instead of accumulating a delayed jump");
            CheckHeadOnTrack(slow);
            CheckChain(slow);
        }

        snake::Motion first;
        first.startFraction = .37;
        first.Reset();
        auto second = first;
        auto initialSecond = second.segments.front();
        first.Update(.125);
        Check(Gap(second.segments.front().position, initialSecond.position) == 0
            && second.segments.front().angle == initialSecond.angle,
            "moving one snake never changes another snake sharing the path cache");
        second.Update(.125);
        Check(Gap(first.segments.front().position, second.segments.front().position) < 1e-8
            && std::abs(snake::WrapAngle(first.segments.front().angle - second.segments.front().angle)) < 1e-9,
            "independent cursors reproduce the same phase under equal movement");
        for (int i = 0; i < 120; ++i) {
            first.Update(1. / 240);
            second.Update(1. / 240);
        }
        Check(Gap(first.segments.front().position, second.segments.front().position) < 1e-8,
            "interleaved updates preserve independent but equal phases");

        for (double fraction : {0., .125, .37, .999999}) {
            snake::Motion restart;
            restart.startFraction = fraction;
            restart.bodyCount = 100;
            restart.Reset();
            auto initial = restart.segments.front();
            restart.Update(.125);
            restart.Reset();
            Check(Gap(restart.segments.front().position, initial.position) < 1e-8
                && std::abs(snake::WrapAngle(restart.segments.front().angle - initial.angle)) < 1e-9,
                "long-snake warmup and restart restore each configured cached phase");
            CheckHeadOnTrack(restart);
            CheckChain(restart);
        }

        auto head = first.segments.front();
        first.ResizeBody(100);
        Check(Gap(first.segments.front().position, head.position) < 1e-8,
            "large resize preserves the current cached head location");
        first.Update(1. / 240);
        Check(std::abs(Gap(first.segments.front().position, head.position) - first.speed / 240) < .001,
            "update after long warmup continues from preserved phase");
        CheckChain(first);

        auto translated = second;
        snake::Vec2 shift{2500, -1500};
        translated.MoveTrack(second.track.center + shift);
        second.Update(1. / 240);
        translated.Update(1. / 240);
        Check(Gap(translated.segments.front().position, second.segments.front().position + shift) < 1e-8,
            "reflow preserves the cached phase on the next movement update");
        CheckChain(translated);

        snake::Motion laps;
        laps.bodyCount = 0;
        laps.speed = 160;
        laps.Reset();
        auto previous = laps.segments.front().position;
        double length = 0;
        for (int i = 0; i < 8192; ++i) {
            laps.Update(1. / 240);
            auto point = laps.segments.front().position;
            auto increment = Gap(point, previous);
            Check(std::abs(increment - laps.speed / 240) < .001,
                "repeated laps keep local arc speed through both cache seams");
            length += increment;
            CheckHeadOnTrack(laps);
            previous = point;
        }
        Check(std::abs(length - laps.speed * 8192 / 240) < .1,
            "repeated laps preserve total traveled arc distance");
    }

    void CheckTrackSet() {
        using snake::TrackSet;
        Check(TrackSet::SliderValue(TrackSet::MinTracks) == 0. && TrackSet::SliderValue(TrackSet::MaxTracks) == 1.,
            "track slider spans the full supported range");
        double previousValue = -1.;
        for (int i = TrackSet::MinTracks; i <= TrackSet::MaxTracks; ++i) {
            auto value = TrackSet::SliderValue(i);
            Check(value > previousValue && TrackSet::SliderCount(value) == i,
                "logarithmic slider mapping is monotonic and reversible");
            previousValue = value;
        }
        // Check the largest layout without the pairwise overlap checks below.
        TrackSet large(TrackSet::MaxTracks + 1, true);
        Check(large.motions.size() == TrackSet::MaxTracks, "track count clamps above maximum");
        auto extent = large.GetBounds(false);
        for (auto const& motion : large.motions) {
            auto pos = motion.segments.front().position;
            Check(motion.headOnly && motion.segments.size() == 1 && pos.x >= extent.min.x && pos.x <= extent.max.x
                && pos.y >= extent.min.y && pos.y <= extent.max.y, "maximum layout contains every head");
        }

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
        CheckCacheGeometry();
        CheckCachedMotion();
        std::cout << "Snake motion: " << checks << " checks passed\n";
        return EXIT_SUCCESS;
    } catch (std::exception const& error) {
        std::cerr << "Snake motion failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
