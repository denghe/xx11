#include "xx_curvemovepath.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
    int checks{};

    void Check(bool condition, char const* message) {
        ++checks;
        if (!condition) throw std::runtime_error(message);
    }

    void Near(float actual, float expected, char const* message, float tolerance = 1e-4f) {
        Check(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
    }

    void At(xx::MovePathCachePoint const* point, float x, char const* message) {
        Check(point != nullptr, message);
        Near(point->pos.x, x, message);
        Near(point->pos.y, 0.f, message);
    }

    xx::MovePathCache LineCache(float end, bool loop, float step) {
        xx::MovePath path;
        xx::XY points[]{{0.f, 0.f}, {end, 0.f}};
        path.Fill(points, 2, loop);
        xx::MovePathCache cache;
        cache.Init(path, step);
        return cache;
    }

    void ExactPeriod() {
        auto cache = LineCache(10.f, true, 5.f);
        Near(cache.totalDistance, 20.f, "closed line length");
        Check(cache.points.size() == 4, "loop samples exclude the repeated endpoint");
        At(cache.Move(0.f), 0.f, "loop origin");
        At(cache.Move(5.f), 5.f, "loop outgoing sample");
        At(cache.Move(10.f), 10.f, "loop far endpoint");
        At(cache.Move(15.f), 5.f, "loop returning sample");
        At(cache.Move(20.f), 0.f, "one full lap reaches origin");
        At(cache.Move(25.f), 5.f, "period follows physical length rather than point count");
        At(cache.Move(30.f), 10.f, "second lap far endpoint");
        At(cache.Move(40.f), 0.f, "two full laps reach origin");
        At(cache.Move(1'000'007.f), 5.f, "absolute query supports many laps");
        At(cache.Move(17'179'869'184.f), 0.f, "absolute query avoids overflowing int indices");

        float distance = 0.f;
        At(cache.MoveForward(distance, 0.f), 0.f, "zero advance at origin");
        At(cache.MoveForward(distance, 15.f), 5.f, "increment reaches returning branch");
        At(cache.MoveForward(distance, 5.f), 0.f, "increment wraps exactly at origin");
        Near(distance, 0.f, "exact wrap normalizes per-object distance");
        At(cache.MoveForward(distance, 20.f), 0.f, "one-lap increment preserves position");
        Near(distance, 0.f, "one-lap increment leaves distance normalized");
        At(cache.MoveForward(distance, 85.f), 5.f, "multi-lap increment preserves remainder");
        Near(distance, 5.f, "multi-lap increment stores only distance inside lap");
        At(cache.MoveForward(distance, 0.f), 5.f, "zero advance preserves position");
        Near(distance, 5.f, "zero advance preserves cursor");
    }

    void PartialLastInterval() {
        auto cache = LineCache(10.f, true, 6.f);
        Check(cache.points.size() == 4, "nonintegral loop samples stop before physical endpoint");
        float const expected[]{0.f, 6.f, 8.f, 2.f};
        for (std::size_t i = 0; i < std::size(expected); ++i) {
            At(&cache.points[i], expected[i], "nonintegral loop sample geometry");
        }
        At(cache.Move(19.f), 2.f, "short final sampling interval uses previous sample");
        At(cache.Move(20.f), 0.f, "nonintegral length wraps at true endpoint");
        At(cache.Move(25.f), 0.f, "second lap retains the original sampling grid");
        At(cache.Move(26.f), 6.f, "second lap reaches outgoing sample at distance six");
        float distance = 0.f;
        At(cache.MoveForward(distance, 19.f), 2.f, "advance inside short final interval");
        At(cache.MoveForward(distance, 2.f), 0.f, "advance crosses short final interval");
        Near(distance, 1.f, "nonintegral sampling does not alter physical cursor");
        At(cache.MoveForward(distance, 5.f), 6.f, "advance follows original sampling grid after wrap");
        Near(distance, 6.f, "cursor records traveled distance rather than sample number");
        At(cache.MoveForward(distance, 20.f), 6.f, "full lap preserves nonzero phase");
        Near(distance, 6.f, "full lap keeps nonzero phase normalized");
    }

    void SharedCacheAndRepeatedLaps() {
        auto cache = LineCache(10.f, true, .5f);
        auto const before = cache.points;
        float first = 0.f, second = 0.f;
        At(cache.MoveForward(first, 5.f), 5.f, "first object advances");
        At(cache.MoveForward(second, 15.f), 5.f, "second object advances independently");
        Near(first, 5.f, "second object does not change first cursor");
        Near(second, 15.f, "objects retain different phases on shared cache");
        At(cache.MoveForward(first, 20.f), 5.f, "first object wraps independently");
        Near(second, 15.f, "first object does not change second cursor");

        float repeated = 0.f;
        for (int i = 1; i <= 8192; ++i) {
            auto const* point = cache.MoveForward(repeated, 1.25f);
            auto expectedDistance = static_cast<float>(i % 16) * 1.25f;
            Near(repeated, expectedDistance, "many laps retain bounded per-object distance");
            Check(repeated >= 0.f && repeated < 20.f, "cursor remains strictly inside physical lap");
            auto sampleDistance = std::floor(expectedDistance * 2.f) * .5f;
            auto expectedX = sampleDistance <= 10.f ? sampleDistance : 20.f - sampleDistance;
            At(point, expectedX, "many laps retain geometric phase and sample quantization");
        }
        Check(before.size() == cache.points.size(), "per-object motion does not resize shared samples");
        for (std::size_t i = 0; i < before.size(); ++i) {
            Near(cache.points[i].pos.x, before[i].pos.x, "per-object motion does not change shared sample positions");
            Near(cache.points[i].radians, before[i].radians, "per-object motion does not change shared sample directions");
        }
    }

    void OpenEndpoints() {
        auto cache = LineCache(10.f, false, 3.f);
        Check(cache.points.size() == 5, "open path includes exact final endpoint");
        float const expected[]{0.f, 3.f, 6.f, 9.f, 10.f};
        for (std::size_t i = 0; i < std::size(expected); ++i) {
            At(&cache.points[i], expected[i], "open sample geometry");
        }
        At(cache.Move(9.5f), 9.f, "open final interval uses preceding regular sample");
        At(cache.Move(10.f), 10.f, "open absolute query returns exact endpoint");
        Check(cache.Move(10.25f) == nullptr, "open absolute query stops beyond true endpoint");
        float distance = 0.f;
        At(cache.MoveForward(distance, 5.f), 3.f, "open increment uses sampled position");
        At(cache.MoveForward(distance, 5.f), 10.f, "open increment reaches exact endpoint");
        Near(distance, 10.f, "open cursor reaches physical endpoint");
        At(cache.MoveForward(distance, 0.f), 10.f, "zero advance at endpoint returns endpoint");
        Check(cache.MoveForward(distance, 1.f) == nullptr, "open increment crossing endpoint terminates");
        Near(distance, 10.f, "open cursor clamps at endpoint");
        Check(cache.MoveForward(distance, 1.f) == nullptr, "further positive movement remains terminated");
        distance = 0.f;
        Check(cache.MoveForward(distance, 25.f) == nullptr, "large open increment terminates");
        Near(distance, 10.f, "large open increment clamps cursor");

        auto divisible = LineCache(10.f, false, 5.f);
        Check(divisible.points.size() == 3, "divisible open length includes endpoint exactly once");
        At(divisible.Move(10.f), 10.f, "divisible open length returns exact endpoint");
    }

    void NonBinarySampling() {
        auto loop = LineCache(10.f, true, .1f);
        Check(loop.points.size() == 200, "nonbinary step produces the intended sample count");
        for (std::size_t i = 0; i < loop.points.size(); ++i) {
            auto sampleDistance = static_cast<float>(static_cast<double>(i) * static_cast<double>(.1f));
            auto expectedX = sampleDistance <= 10.f ? sampleDistance : 20.f - sampleDistance;
            At(&loop.points[i], expectedX, "nonbinary sampling follows absolute sample distances");
        }
        float distance = 0.f;
        for (int i = 0; i < 256; ++i) {
            At(loop.MoveForward(distance, 20.f), 0.f, "nonbinary sampling preserves exact full-lap increments");
            Near(distance, 0.f, "nonbinary sampling cursor is independent of sampling interval");
        }
        auto open = LineCache(10.f, false, .1f);
        Check(open.points.size() == 101, "nonbinary open step retains exact endpoint");
        At(&open.points.back(), 10.f, "nonbinary open endpoint position");
        At(open.Move(10.f), 10.f, "nonbinary open endpoint query");
    }

    void RoundedEndpoints() {
        // The remaining-distance subtraction rounds down, while the accepted sum
        // rounds beyond the endpoint. The stored state must still respect [0, L].
        constexpr float end = 1.5000001192092896f;
        auto open = LineCache(end, false, .5f);
        float distance = 1.7881393432617188e-7f;
        auto const* point = open.MoveForward(distance, 1.5f);
        Check(point == &open.points.back(), "rounded open advance returns the exact endpoint sample");
        Check(distance == end, "rounded open advance clamps cursor exactly to endpoint");
        Check(point->pos.x == end, "rounded open advance retains exact endpoint position");
        Check(open.MoveForward(distance, 0.f) == &open.points.back(),
            "zero advance remains valid after rounded endpoint arrival");
        Check(distance == end, "zero advance preserves clamped endpoint cursor");

        // Three steps are mathematically below L, but converting the product to
        // float rounds it to L. The last loop sample must remain before the end.
        auto loop = LineCache(10.f, true, 6.666666507720947f);
        Check(loop.points.size() == 4, "rounded final loop interval retains four samples");
        auto const& last = loop.points.back();
        Check(last.pos.x > 0.f && last.pos.x < 1e-4f,
            "rounded final loop sample lies before endpoint rather than duplicating origin");
        Near(last.pos.x, 20.f - std::nextafter(20.f, 0.f),
            "rounded final loop sample follows the closest interior distance", 1e-6f);
        Near(last.pos.y, 0.f, "rounded final loop sample remains on path");
        auto const* nearEnd = loop.Move(std::nextafter(20.f, 0.f));
        Check(nearEnd >= loop.points.data() && nearEnd < loop.points.data() + loop.points.size(),
            "query just before rounded loop endpoint returns a valid sample");
        Check(nearEnd->pos.x >= 0.f && nearEnd->pos.x <= 10.f,
            "query just before rounded loop endpoint remains on path");
        At(loop.Move(20.f), 0.f, "rounded loop endpoint still wraps exactly to origin");
    }

    void DoubleCursorProgress() {
        auto cache = LineCache(500.f, true, .25f);
        double first = 490., second = 750.;
        auto const secondBefore = second;
        constexpr double tinyStep = .001 / 240;
        for (int i = 0; i < 2400; ++i) {
            auto before = first;
            auto const* point = cache.MoveForward(first, tinyStep);
            Check(first > before, "double cursor preserves increments below float resolution");
            At(point, 490.f, "sub-sample double motion retains the correct cached segment");
        }
        Check(std::abs(first - 490.01) < 1e-9,
            "double cursor accumulates the physical ten-second distance accurately");
        Check(second == secondBefore, "double cursors sharing a cache advance independently");
        At(cache.MoveForward(second, 1000.), 250.f, "double full-lap increment preserves phase");
        Check(second == 750., "double full-lap increment preserves cursor exactly");
        At(cache.MoveForward(second, 4250.), 0.f, "double multi-lap increment preserves physical remainder");
        Check(second == 0., "double multi-lap increment wraps cursor to true origin");

        double seam = 999.999999;
        auto* beforeSeam = cache.MoveForward(seam, .0000005);
        At(beforeSeam, .25f, "double cursor just before seam retains last cached segment");
        Check(seam < 1000. && seam > 999.999999,
            "double movement near seam retains sub-float position");
        At(cache.MoveForward(seam, .000001), 0.f, "double cursor crossing physical seam reaches first sample");
        Check(std::abs(seam - .0000005) < 1e-10,
            "double seam crossing retains small positive remainder");
        auto zeroBefore = seam;
        At(cache.MoveForward(seam, 0.), 0.f, "double zero increment keeps current sample");
        Check(seam == zeroBefore, "double zero increment keeps cursor exactly");

        auto fractional = LineCache(10.f, true, 6.f);
        double distance = 19.;
        At(fractional.MoveForward(distance, 2.), 0.f,
            "double cursor uses physical length when last interval is short");
        Check(distance == 1., "double cursor ignores cache sample count when wrapping");
        At(fractional.MoveForward(distance, 85.), 6.f,
            "double multi-lap query preserves original nonintegral sampling grid");
        Check(distance == 6., "double multi-lap query retains correct physical phase");

        auto open = LineCache(10.f, false, 3.f);
        double endpoint = 9.999999;
        At(open.MoveForward(endpoint, .0000005), 9.f,
            "double open cursor below endpoint stays on last regular segment");
        Check(endpoint < 10., "double open cursor does not round early to float endpoint");
        At(open.MoveForward(endpoint, 10. - endpoint), 10.f,
            "double open cursor returns exact endpoint when reached");
        Check(endpoint == 10., "double open cursor stores endpoint exactly");
        Check(open.MoveForward(endpoint, .0000001) == nullptr,
            "double open cursor terminates on a sub-float overshoot");
        Check(endpoint == 10., "double open cursor clamps after sub-float overshoot");
    }
}

int main() {
    try {
        ExactPeriod();
        PartialLastInterval();
        SharedCacheAndRepeatedLaps();
        OpenEndpoints();
        NonBinarySampling();
        RoundedEndpoints();
        DoubleCursorProgress();
        std::printf("curvemovepath: %d checks passed\n", checks);
        return 0;
    } catch (std::exception const& e) {
        std::fprintf(stderr, "curvemovepath failed after %d checks: %s\n", checks, e.what());
        return 1;
    }
}
