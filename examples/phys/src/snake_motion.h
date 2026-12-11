#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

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

    class Motion {
    public:
        double speed = 160;       // Scene pixels per second, independent of sprite scale.
        double scale = .55;
        double minDegrees = 150, maxDegrees = 210;
        int bodyCount = 5;
        std::vector<Segment> segments; // Head, bodyCount bodies, tail.

        Vec2 Blue(Segment const& part) const {
            return part.position - Forward(part.angle) * (AnchorOffset * scale);
        }

        Vec2 Red(Segment const& part) const {
            return part.position + Forward(part.angle) * (AnchorOffset * scale);
        }

        void Reset() {
            Sanitize();
            distance = 0;
            WarmUp();
        }

        void ResizeBody(int count) {
            bodyCount = std::clamp(count, 0, 100);
            Sanitize();
            if (segments.size() == static_cast<std::size_t>(bodyCount + 2)) return;
            auto head = segments.empty() ? Segment{} : segments.front();
            bool hadHead = !segments.empty();
            WarmUp();
            if (hadHead) {
                segments.front() = head;
                PoseChildren();
            }
        }

        // Call after editing scale or limits. The head retains its position and phase.
        void Repose() {
            Sanitize();
            if (segments.size() != static_cast<std::size_t>(bodyCount + 2)) {
                ResizeBody(bodyCount);
            } else {
                PoseChildren();
            }
        }

        void Update(double seconds) {
            Sanitize();
            if (segments.size() != static_cast<std::size_t>(bodyCount + 2)) ResizeBody(bodyCount);
            if (!std::isfinite(seconds) || seconds <= 0 || speed <= 0) return;

            // A debugger pause must not replay minutes of simulation in one frame.
            double travel = speed * std::min(seconds, 1.0);
            auto step = MaximumStep();
            travel = std::min(travel, step * 16384);
            if (!std::isfinite(travel) || travel <= 0) return;
            int count = std::max(1, static_cast<int>(std::ceil(travel / step)));
            auto increment = travel / count;
            for (int i = 0; i < count; ++i) {
                distance = WrapDistance(distance + increment);
                SetHead(distance);
                PoseChildren();
            }
        }

    private:
        static constexpr std::size_t PathSamples = 8192;
        struct PathTable {
            std::array<double, PathSamples + 1> distances{};
            PathTable() {
                Vec2 previous = Point(0);
                for (std::size_t i = 1; i <= PathSamples; ++i) {
                    auto point = Point(Tau * i / PathSamples);
                    distances[i] = distances[i - 1] + std::hypot(point.x - previous.x, point.y - previous.y);
                    previous = point;
                }
            }
        };

        double distance{};

        static Vec2 Point(double phase) {
            return { 300 * std::sin(phase), 180 * std::sin(2 * phase) };
        }

        static PathTable const& Path() {
            static PathTable const path;
            return path;
        }

        static double WrapDistance(double value) {
            auto length = Path().distances.back();
            value = std::fmod(value, length);
            return value < 0 ? value + length : value;
        }

        static double Phase(double pathDistance) {
            auto const& samples = Path().distances;
            auto found = std::lower_bound(samples.begin() + 1, samples.end(), WrapDistance(pathDistance));
            auto index = static_cast<std::size_t>(found - samples.begin());
            auto fraction = (WrapDistance(pathDistance) - samples[index - 1]) / (samples[index] - samples[index - 1]);
            return Tau * (index - 1 + fraction) / PathSamples;
        }

        void Sanitize() {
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

        void SetHead(double pathDistance) {
            auto phase = Phase(pathDistance);
            auto& head = segments.front();
            head.position = Point(phase);
            auto tangent = std::atan2(360 * std::cos(2 * phase), 300 * std::cos(phase));
            head.angle += WrapAngle(tangent - head.angle);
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
            segments.assign(static_cast<std::size_t>(bodyCount + 2), {});
            // Start before the current phase and let each red anchor follow its blue
            // socket. Long snakes therefore start with a settled trail instead of a
            // straight line stretching off screen; no head teleport occurs on resize.
            auto warmDistance = AnchorOffset * 2 * scale * (bodyCount + 1) * 2 + Path().distances.back();
            auto start = distance - warmDistance;
            SetHead(start);
            for (std::size_t i = 1; i < segments.size(); ++i) {
                auto const& parent = segments[i - 1];
                auto& child = segments[i];
                child.angle = parent.angle + ConstrainedAngle(0);
                child.position = Blue(parent) - Forward(child.angle) * (AnchorOffset * scale);
            }
            auto step = MaximumStep();
            auto count = std::max(1, static_cast<int>(std::ceil(warmDistance / step)));
            for (int i = 1; i <= count; ++i) {
                SetHead(start + warmDistance * i / count);
                PoseChildren();
            }
            SetHead(distance);
            PoseChildren();
        }
    };
}
