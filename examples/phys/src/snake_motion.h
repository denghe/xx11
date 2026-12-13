#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>
#include "xx_curvemovepath.h"

// The renderer and the motion model share source-pixel anchors: blue is (-56, 0),
// red is (+56, 0), in a centered 192 x 128 sprite whose forward direction is +X.
namespace snake {
    inline constexpr double Pi = std::numbers::pi_v<double>;
    inline constexpr double Tau = 2 * Pi;
    inline constexpr double AnchorOffset = 56;

    struct Vec2 {
        double x{}, y{};
        Vec2 operator+(Vec2 b) const { return { x + b.x, y + b.y }; }
        Vec2 operator-(Vec2 b) const { return { x - b.x, y - b.y }; }
        Vec2 operator*(double value) const { return { x * value, y * value }; }
    };

    struct Segment {
        Vec2 position;
        double angle{};
    };

    inline Vec2 Forward(double angle) { return { std::cos(angle), std::sin(angle) }; }
    inline double WrapAngle(double angle) { return std::remainder(angle, Tau); }

    // Drawing and movement use the same curve. Centers may overlap freely.
    struct Track {
        static constexpr double HalfWidth = 300, HalfHeight = 120;
        static constexpr float CacheStep = .25f;
        static constexpr std::size_t DrawSteps = 240;
        Vec2 center;

        Vec2 Point(double phase) const {
            return center + Vec2{ HalfWidth * std::sin(phase), HalfHeight * std::sin(2 * phase) };
        }

        Vec2 Tangent(double phase) const {
            return { HalfWidth * std::cos(phase), 2 * HalfHeight * std::cos(2 * phase) };
        }

        // Every translated track shares one local path and its arc-distance cache.
        static xx::MovePathCache& PathCache() {
            static auto cache = [] {
                constexpr std::size_t samples = 8192;
                std::array<xx::XY, samples> positions;
                for (std::size_t i = 0; i < samples; ++i) {
                    auto point = Track{}.Point(Tau * i / samples);
                    positions[i] = { float(point.x), float(point.y) };
                }
                xx::MovePath path;
                path.Fill(positions.data(), positions.size(), true);
                // Avoid summation drift at the closing interval of the float path.
                double length = 0;
                for (auto const& point : path.points) length += point.distance;
                path.totalDistance = float(length);
                xx::MovePathCache result;
                result.Init(path, CacheStep);
                return result;
            }();
            return cache;
        }

        // Interpolate inside a lap so even travel smaller than CacheStep stays smooth.
        static Segment Sample(double distance, xx::MovePathCachePoint const* point = nullptr) {
            auto& cache = PathCache();
            assert(distance >= 0.f && distance < cache.totalDistance);
            if (!point) {
                auto index = static_cast<std::size_t>(distance / cache.stepDistance);
                point = &cache.points[std::min(index, cache.points.size() - 1)];
            }
            auto index = static_cast<std::size_t>(point - cache.points.data());
            auto const& next = index + 1 < cache.points.size() ? cache.points[index + 1] : cache.points.front();
            auto start = double(index) * cache.stepDistance;
            auto span = index + 1 < cache.points.size() ? double(cache.stepDistance) : cache.totalDistance - start;
            auto fraction = std::clamp((distance - start) / span, 0.0, 1.0);
            auto turn = double(next.radians) - point->radians;
            if (turn > Pi) turn -= Tau;
            else if (turn < -Pi) turn += Tau;
            return { { point->pos.x + (double(next.pos.x) - point->pos.x) * fraction,
                       point->pos.y + (double(next.pos.y) - point->pos.y) * fraction },
                     point->radians + turn * fraction };
        }

        // Cache the outline's positions, lengths and rotations once, including its closing edge.
        static xx::MovePath const& DrawPath() {
            static auto path = [] {
                std::array<xx::XY, DrawSteps> positions;
                auto length = PathCache().totalDistance;
                for (std::size_t i = 0; i < DrawSteps; ++i) {
                    auto point = Sample(double(length) * i / DrawSteps).position;
                    positions[i] = { float(point.x), float(point.y) };
                }
                xx::MovePath result;
                result.Fill(positions.data(), positions.size(), true);
                return result;
            }();
            return path;
        }
    };

    class Motion {
    public:
        Track track;
        double startFraction{};   // Initial arc-distance fraction, retained on restart.
        double speed = 160;       // Scene pixels per second, independent of sprite scale.
        double scale = .55;
        double minDegrees = 150, maxDegrees = 210;
        int bodyCount = 5;
        // GPU scenes retain only the authoritative CPU head and double lap cursor.
        bool headOnly{};
        std::vector<Segment> segments; // GPU: head only. CPU: head, bodies, tail.

        std::size_t StoredParts() const { return headOnly ? 1 : std::size_t(bodyCount + 2); }

        Vec2 Blue(Segment const& part) const {
            return part.position - Forward(part.angle) * (AnchorOffset * scale);
        }

        Vec2 Red(Segment const& part) const {
            return part.position + Forward(part.angle) * (AnchorOffset * scale);
        }

        void Reset() {
            Sanitize();
            distance = WrapDistance(startFraction * Track::PathCache().totalDistance);
            WarmUp();
        }

        // Reflow a track without changing its snake's phase or settled joint poses.
        void MoveTrack(Vec2 center) {
            auto movement = center - track.center;
            track.center = center;
            for (auto& segment : segments) segment.position = segment.position + movement;
        }

        void ResizeBody(int count) {
            bodyCount = std::clamp(count, 0, 100);
            Sanitize();
            if (segments.size() == StoredParts()) return;
            auto head = segments.empty() ? Segment{} : segments.front();
            bool hadHead = !segments.empty();
            WarmUp();
            if (hadHead) {
                segments.front() = head;
                if (!headOnly) PoseChildren();
            }
        }

        // Call after editing scale or limits. The head retains its position and phase.
        void Repose() {
            Sanitize();
            if (segments.size() != StoredParts()) ResizeBody(bodyCount);
            else if (!headOnly) PoseChildren();
        }

        void Update(double seconds) {
            AdvanceHeads(seconds, [](Segment const&) {});
        }

        // Emit every substep, rather than replacing a curved move with one large jump.
        template<typename Emit>
        void AdvanceHeads(double seconds, Emit&& emit) {
            Sanitize();
            if (segments.size() != StoredParts()) ResizeBody(bodyCount);
            if (!std::isfinite(seconds) || seconds <= 0 || speed <= 0) return;

            // A debugger pause must not replay minutes of simulation in one frame.
            double travel = speed * std::min(seconds, 1.0);
            auto step = MaximumStep();
            travel = std::min(travel, step * 16384);
            if (!std::isfinite(travel) || travel <= 0) return;
            int count = std::max(1, static_cast<int>(std::ceil(travel / step)));
            auto increment = travel / count;
            auto& cache = Track::PathCache();
            for (int i = 0; i < count; ++i) {
                auto const* point = cache.MoveForward(distance, increment);
                SetHead(distance, point);
                if (!headOnly) PoseChildren();
                emit(segments.front());
            }
        }

        double LapDistance() const { return distance; }

        struct WarmCursor { double distance{}, increment{}; int remaining{}; };
        WarmCursor BeginWarmup() const {
            auto warmDistance = AnchorOffset * 2 * scale * (bodyCount + 1) * 2 + Track::PathCache().totalDistance;
            auto count = std::max(1, static_cast<int>(std::ceil(warmDistance / MaximumStep())));
            return {WrapDistance(distance - warmDistance), warmDistance / count, count};
        }
        static Segment WarmHead(WarmCursor const& cursor) { return Track::Sample(cursor.distance); }
        static Segment NextWarmHead(WarmCursor& cursor) {
            auto point = Track::PathCache().MoveForward(cursor.distance, cursor.increment);
            --cursor.remaining;
            return Track::Sample(cursor.distance, point);
        }

    private:
        double distance{}; // Per-snake distance inside the shared cache's physical lap.

        static double WrapDistance(double value) {
            auto length = Track::PathCache().totalDistance;
            value = std::fmod(value, length);
            if (value < 0) value += length;
            return value;
        }

        void Sanitize() {
            if (!std::isfinite(startFraction)) startFraction = 0;
            startFraction -= std::floor(startFraction);
            bodyCount = std::clamp(bodyCount, 0, 100);
            if (!std::isfinite(speed)) speed = 0;
            speed = std::max(0.0, speed);
            if (!std::isfinite(scale)) scale = .55;
            scale = std::clamp(scale, .01, 1000.0);
            if (!std::isfinite(minDegrees)) minDegrees = 150;
            if (!std::isfinite(maxDegrees)) maxDegrees = 210;
            minDegrees = std::clamp(minDegrees, 0.0, 360.0);
            maxDegrees = std::clamp(maxDegrees, 0.0, 360.0);
            if (minDegrees > maxDegrees) std::swap(minDegrees, maxDegrees);
        }

        double MaximumStep() const { return std::min(6.0, AnchorOffset * 2 * scale * .12); }

        double ConstrainedAngle(double relative) const {
            auto lo = (minDegrees - 180) * Pi / 180;
            auto hi = (maxDegrees - 180) * Pi / 180;
            relative = WrapAngle(relative);
            if (relative >= lo && relative <= hi) return relative;
            // At the +/-pi seam, choose the nearest allowed endpoint on the circle.
            return std::abs(WrapAngle(relative - lo)) <= std::abs(WrapAngle(relative - hi)) ? lo : hi;
        }

        void SetHead(double pathDistance, xx::MovePathCachePoint const* point = nullptr) {
            auto sample = Track::Sample(pathDistance, point);
            auto& head = segments.front();
            head.position = track.center + sample.position;
            head.angle += WrapAngle(sample.angle - head.angle);
        }

        void PoseChildren() {
            for (std::size_t i = 1; i < segments.size(); ++i) {
                auto const& parent = segments[i - 1];
                auto& child = segments[i];
                auto socket = Blue(parent);
                auto previousRear = Blue(child);
                auto towardSocket = socket - previousRear;
                auto desired = std::hypot(towardSocket.x, towardSocket.y) > 1e-12
                    ? std::atan2(towardSocket.y, towardSocket.x) : child.angle;
                child.angle = parent.angle + ConstrainedAngle(desired - parent.angle);
                child.position = socket - Forward(child.angle) * (AnchorOffset * scale);
            }
        }

        void WarmUp() {
            segments.assign(StoredParts(), {});
            if (headOnly) { SetHead(distance); return; }
            // Start before the current phase and let each red anchor follow its blue
            // socket. Long snakes therefore start with a settled trail instead of a
            // straight line stretching off screen; no head teleport occurs on resize.
            auto& cache = Track::PathCache();
            auto warmDistance = AnchorOffset * 2 * scale * (bodyCount + 1) * 2 + cache.totalDistance;
            auto warmCursor = WrapDistance(distance - warmDistance);
            SetHead(warmCursor);
            for (std::size_t i = 1; i < segments.size(); ++i) {
                auto const& parent = segments[i - 1];
                auto& child = segments[i];
                child.angle = parent.angle + ConstrainedAngle(0);
                child.position = Blue(parent) - Forward(child.angle) * (AnchorOffset * scale);
            }
            auto step = MaximumStep();
            auto count = std::max(1, static_cast<int>(std::ceil(warmDistance / step)));
            auto increment = warmDistance / count;
            for (int i = 0; i < count; ++i) {
                auto const* point = cache.MoveForward(warmCursor, increment);
                SetHead(warmCursor, point);
                PoseChildren();
            }
            SetHead(distance);
            PoseChildren();
        }
    };

    struct TrackBounds {
        Vec2 min, max;
    };

    class TrackSet {
    public:
        static constexpr int MinTracks = 1, MaxTracks = 16384, DefaultTracks = 8;
        std::vector<Motion> motions;
        bool headOnly{};

        explicit TrackSet(int count = DefaultTracks, bool headOnly_ = false) : headOnly(headOnly_) { SetCount(count); }

        // Each doubling occupies the same slider distance, keeping small counts selectable.
        static double SliderValue(int count) {
            if (count <= MinTracks) return 0.;
            if (count >= MaxTracks) return 1.;
            return std::log2(double(count)) / std::log2(double(MaxTracks));
        }

        static int SliderCount(double value) {
            if (!(value > 0.)) return MinTracks;
            if (value >= 1.) return MaxTracks;
            return int(std::lround(std::exp2(value * std::log2(double(MaxTracks)))));
        }

        void SetCount(int count) {
            count = std::clamp(count, MinTracks, MaxTracks);
            auto previousCount = motions.size();
            if (previousCount == static_cast<std::size_t>(count)) return;

            // Newly added snakes inherit the current controls, but each has its own
            // start phase. Existing snakes keep their progress when the rows reflow.
            Motion settings;
            settings.headOnly = headOnly;
            if (!motions.empty()) {
                settings.speed = motions.front().speed;
                settings.scale = motions.front().scale;
                settings.bodyCount = motions.front().bodyCount;
                settings.minDegrees = motions.front().minDegrees;
                settings.maxDegrees = motions.front().maxDegrees;
            }
            motions.resize(static_cast<std::size_t>(count));
            for (std::size_t i = previousCount; i < motions.size(); ++i) {
                motions[i] = settings;
                // An irrational increment avoids repeated phases for any count.
                motions[i].startFraction = std::fmod(i * .3819660112501051, 1.0);
            }

            int columns = ChooseColumns(count);
            int rows = (count + columns - 1) / columns;
            auto width = Track::HalfWidth * 2 + (columns - 1) * ColumnStep;
            auto height = Track::HalfHeight * 2 + (columns - 1) * ColumnDrop + (rows - 1) * RowStep;
            // Partial last rows remain centered rather than stretching the bounds.
            for (int i = 0; i < count; ++i) {
                int row = i / columns, column = i % columns;
                int rowCount = std::min(columns, count - row * columns);
                double rowInset = (columns - rowCount) * ColumnStep * .5;
                Vec2 center{ Track::HalfWidth + column * ColumnStep + rowInset - width * .5,
                    height * .5 - Track::HalfHeight - column * ColumnDrop - row * RowStep };
                motions[static_cast<std::size_t>(i)].MoveTrack(center);
            }
            for (std::size_t i = previousCount; i < motions.size(); ++i) motions[i].Reset();
        }

        void Reset() {
            for (auto& motion : motions) motion.Reset();
        }

        void Update(double seconds) {
            for (auto& motion : motions) motion.Update(seconds);
        }

        TrackBounds GetBounds(bool includeBodies = true) const {
            if (motions.empty()) return {};
            TrackBounds result{ motions.front().track.center, motions.front().track.center };
            for (auto const& motion : motions) {
                // A source sprite fits in a circle of radius hypot(96,64).
                auto margin = std::hypot(96., 64.) * motion.scale;
                auto include = [&](Vec2 point) {
                    result.min.x = std::min(result.min.x, point.x - margin);
                    result.min.y = std::min(result.min.y, point.y - margin);
                    result.max.x = std::max(result.max.x, point.x + margin);
                    result.max.y = std::max(result.max.y, point.y + margin);
                };
                include(motion.track.center - Vec2{ Track::HalfWidth, Track::HalfHeight });
                include(motion.track.center + Vec2{ Track::HalfWidth, Track::HalfHeight });
                if (includeBodies && !motion.headOnly) for (auto const& segment : motion.segments) include(segment.position);
            }
            return result;
        }

    private:
        static constexpr double ColumnStep = 150, ColumnDrop = 32, RowStep = 170;

        static int ChooseColumns(int count) {
            if (count == 1) return 1;
            int best = 2;
            double bestScore = 1e30;
            for (int columns = 2; columns <= count; ++columns) {
                int rows = (count + columns - 1) / columns;
                auto width = Track::HalfWidth * 2 + (columns - 1) * ColumnStep;
                auto height = Track::HalfHeight * 2 + (columns - 1) * ColumnDrop + (rows - 1) * RowStep;
                auto score = std::abs(std::log(width / height / 1.6));
                if (score < bestScore) {
                    bestScore = score;
                    best = columns;
                }
            }
            return best;
        }
    };
}
