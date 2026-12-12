#pragma once
#include "snake_gpu.h"
#include "snake_motion.h"
#include <stdexcept>

// Readback is confined to this explicitly requested correctness test. Production
// updates and drawing never depend on the results of these validation copies.
namespace snake {
namespace gpu_smoke_detail {
    struct Checks {
        std::size_t count{};
        double maximumGap{}, maximumHeadError{}, maximumBodyError{}, maximumSourcePixelError{};

        void Require(bool condition, std::string const& detail) {
            ++count;
            if (!condition) throw std::runtime_error("Snake GPU smoke: " + detail);
        }

        void Validate(std::span<GpuHead const> states, std::span<Motion const> references,
            std::string_view scenario, bool compareBodies = true) {
            double bodyError{};
            std::size_t worstSnake{}, worstPart{};
            Require(states.size() == references.size() * GpuSolver::MaxParts,
                std::format("{}: readback size", scenario));
            for (std::size_t snake = 0; snake < references.size(); ++snake) {
                auto const& reference = references[snake];
                auto parts = std::size_t(reference.bodyCount + 2);
                auto lo = (reference.minDegrees - 180) * Pi / 180;
                auto hi = (reference.maxDegrees - 180) * Pi / 180;
                for (std::size_t part = 0; part < parts; ++part) {
                    auto const& actual = states[snake * GpuSolver::MaxParts + part];
                    Require(std::isfinite(actual.x) && std::isfinite(actual.y) && std::isfinite(actual.angle),
                        std::format("{}: finite pose snake={} part={}", scenario, snake, part));
                    Vec2 local{actual.x, actual.y};
                    if (compareBodies || part == 0) {
                        auto expected = reference.segments[part].position - reference.track.center;
                        auto error = std::hypot(local.x - expected.x, local.y - expected.y);
                        if (part == 0) maximumHeadError = std::max(maximumHeadError, error);
                        else {
                            maximumBodyError = std::max(maximumBodyError, error);
                            maximumSourcePixelError = std::max(maximumSourcePixelError, error / reference.scale);
                            if (error > bodyError) { bodyError = error; worstSnake = snake; worstPart = part; }
                        }
                        // Each source sprite is 192x128 pixels. Bound accumulated
                        // float/trigonometric drift to one source pixel, scaled
                        // into world units, regardless of camera magnification.
                        Require(error <= (part == 0 ? .001 : reference.scale),
                            std::format("{}: CPU agreement snake={} part={} error={:.6f}", scenario, snake, part, error));
                    }
                    if (!part) continue;
                    auto const& parent = states[snake * GpuSolver::MaxParts + part - 1];
                    auto socket = Vec2{parent.x, parent.y} - Forward(parent.angle) * (AnchorOffset * reference.scale);
                    auto plug = local + Forward(actual.angle) * (AnchorOffset * reference.scale);
                    auto gap = std::hypot(socket.x - plug.x, socket.y - plug.y);
                    maximumGap = std::max(maximumGap, gap);
                    Require(gap <= .005,
                        std::format("{}: attached anchors snake={} part={} gap={:.6f}", scenario, snake, part, gap));
                    auto relative = WrapAngle(double(actual.angle) - parent.angle);
                    bool constrained = (relative >= lo - .0002 && relative <= hi + .0002)
                        || std::abs(WrapAngle(relative - lo)) <= .0002
                        || std::abs(WrapAngle(relative - hi)) <= .0002;
                    Require(constrained,
                        std::format("{}: angle limits snake={} part={} relative={:.6f}", scenario, snake, part, relative));
                }
            }
            if (compareBodies) {
                xx::GameBase::instance->CoutN(std::format("Snake GPU comparison: {} max_body_error={:.6f} snake={} part={}",
                    scenario, bodyError, worstSnake, worstPart));
                xx::CoutFlush();
            }
        }
    };

    inline GpuHead Head(Segment const& segment, Vec2 center = {}) {
        auto local = segment.position - center;
        return {float(local.x), float(local.y), float(WrapAngle(segment.angle)), 0};
    }

    inline GpuInput Input(Motion const& motion) {
        GpuInput result{};
        result.partCount = uint32_t(motion.bodyCount + 2);
        result.scale = float(motion.scale);
        result.minRadians = float((motion.minDegrees - 180) * Pi / 180);
        result.maxRadians = float((motion.maxDegrees - 180) * Pi / 180);
        result.centerX = float(motion.track.center.x);
        result.centerY = float(motion.track.center.y);
        return result;
    }

    inline std::vector<GpuHead> Pack(std::span<Motion const> motions) {
        std::vector<GpuHead> result(motions.size() * GpuSolver::MaxParts);
        for (std::size_t snake = 0; snake < motions.size(); ++snake)
            for (std::size_t part = 0; part < motions[snake].segments.size(); ++part)
                result[snake * GpuSolver::MaxParts + part] = Head(motions[snake].segments[part], motions[snake].track.center);
        return result;
    }

    inline void Step(GpuSolver& gpu, std::span<Motion> references, std::span<Motion> heads,
        double seconds, Checks& checks) {
        std::vector<GpuInput> inputs(references.size());
        std::vector<GpuHead> samples;
        for (std::size_t snake = 0; snake < references.size(); ++snake) {
            auto& reference = references[snake];
            auto& head = heads[snake];
            inputs[snake] = Input(head);
            inputs[snake].headOffset = uint32_t(samples.size());
            head.AdvanceHeads(seconds, [&](Segment const& part) { samples.push_back(Head(part, head.track.center)); });
            inputs[snake].headCount = uint32_t(samples.size()) - inputs[snake].headOffset;
            inputs[snake].operation = inputs[snake].headCount == 0 ? 2 : 0;
            reference.Update(seconds);
            checks.Require(reference.LapDistance() == head.LapDistance(), "head-only advance retains exact CPU double lap");
            checks.Require(reference.segments.front().position.x == head.segments.front().position.x
                && reference.segments.front().position.y == head.segments.front().position.y,
                "head-only advance emits the same authoritative CPU head");
        }
        gpu.Dispatch(inputs, samples);
    }
}

inline void RunGpuSmoke() {
    using namespace gpu_smoke_detail;
    Checks checks;
    GpuSolver gpu;
    gpu.Init();

    struct Scenario { int bodies; double speed, scale, minimum, maximum; bool compare; };
    constexpr Scenario scenarios[]{
        {0, 160, .55, 150, 210, true},
        {5, 160, .55, 150, 210, true},
        {100, 160, .55, 150, 210, true},
        {100, 600, .55, 150, 210, true},
        {100, 600, .15, 150, 210, true},
        {100, 600, 1.5, 150, 210, true},
        {5, 600, .15, 180, 180, true},
        {5, 600, .55, 150, 180, true},
        {5, 600, .55, 0, 360, true},
        // Antipodal branch choices can amplify float rounding; these check the
        // circular constraints and attachment invariant rather than exact poses.
        {100, 600, .15, 0, 10, false},
        {100, 600, .15, 350, 360, false},
        {5, 600, .55, 0, 0, false},
        {5, 600, .55, 360, 360, false}
    };
    constexpr double fractions[]{0, .17, .37, .49, .73, .87, .9999, .999999};
    for (auto const& scenario : scenarios) {
        std::vector<Motion> references(std::size(fractions));
        for (std::size_t i = 0; i < references.size(); ++i) {
            auto& motion = references[i];
            motion.bodyCount = scenario.bodies;
            motion.speed = scenario.speed;
            motion.scale = scenario.scale;
            motion.minDegrees = scenario.minimum;
            motion.maxDegrees = scenario.maximum;
            motion.startFraction = fractions[i];
            // Huge translated centers exercise the local-coordinate solver.
            motion.track.center = i % 2 ? Vec2{1.0e9 + i * 150, -1.0e9} : Vec2{};
            motion.Reset();
        }
        auto heads = references;
        for (auto& motion : heads) motion.headOnly = true;
        auto packed = Pack(references);
        gpu.UploadState(packed);
        auto name = std::format("bodies={} speed={} scale={} limits={}-{}", scenario.bodies,
            scenario.speed, scenario.scale, scenario.minimum, scenario.maximum);
        for (int frame = 0; frame < 120; ++frame) {
            Step(gpu, references, heads, 1. / 60, checks);
            if (frame == 0 || frame == 39 || frame == 119)
                checks.Validate(gpu.Readback(), references, name, scenario.compare);
        }

        auto beforePause = gpu.Readback();
        for (auto& motion : references) motion.speed = 0;
        for (auto& motion : heads) motion.speed = 0;
        Step(gpu, references, heads, .5, checks);
        auto afterPause = gpu.Readback();
        for (std::size_t snake = 0; snake < references.size(); ++snake)
            for (std::size_t part = 0; part < std::size_t(scenario.bodies + 2); ++part) {
                auto i = snake * GpuSolver::MaxParts + part;
                checks.Require(beforePause[i].x == afterPause[i].x && beforePause[i].y == afterPause[i].y
                    && beforePause[i].angle == afterPause[i].angle, "pause retains GPU poses exactly");
            }
    }

    // Compare chunked reset warm-up against the original CPU settling process.
    for (int bodies : {0, 5, 100}) {
        Motion reference;
        reference.bodyCount = bodies;
        reference.scale = .15;
        reference.startFraction = .9999;
        reference.Reset();
        auto cursor = reference.BeginWarmup();
        auto input = Input(reference);
        std::vector<GpuHead> samples{Head(Motion::WarmHead(cursor))};
        input.operation = 1;
        int dispatches = 0;
        do {
            for (int i = 0; i < 64 && cursor.remaining; ++i)
                samples.push_back(Head(Motion::NextWarmHead(cursor)));
            input.headCount = uint32_t(samples.size());
            gpu.Dispatch(std::span{&input, 1}, samples);
            samples.clear();
            input.operation = 0;
            ++dispatches;
        } while (cursor.remaining);
        samples.push_back(Head(reference.segments.front(), reference.track.center));
        input.headCount = 1;
        gpu.Dispatch(std::span{&input, 1}, samples);
        checks.Require(dispatches > 1, "GPU warm-up is split across bounded dispatches");
        checks.Validate(gpu.Readback(), std::span{&reference, 1}, "chunked warm-up");
    }

    // Explicit zero-sample reposing updates existing poses after angle/scale edits.
    Motion repose;
    repose.Reset();
    std::vector<Motion> reposing{repose};
    gpu.UploadState(Pack(reposing));
    reposing.front().scale = .15;
    reposing.front().minDegrees = 160;
    reposing.front().maxDegrees = 190;
    reposing.front().Repose();
    auto reposeInput = Input(reposing.front());
    gpu.Dispatch(std::span{&reposeInput, 1}, {});
    checks.Validate(gpu.Readback(), reposing, "configuration repose");

    // Thousands of updates cross many laps and repeated cached angle seams.
    std::vector<Motion> longRun(1);
    longRun.front().bodyCount = 100;
    longRun.front().speed = 600;
    longRun.front().scale = .15;
    longRun.front().startFraction = .999999;
    longRun.front().Reset();
    auto longHeads = longRun;
    longHeads.front().headOnly = true;
    gpu.UploadState(Pack(longRun));
    for (int frame = 0; frame < 2400; ++frame) {
        Step(gpu, longRun, longHeads, 1. / 60, checks);
        if (frame == 1199 || frame == 2399)
            checks.Validate(gpu.Readback(), longRun, "long-run lap and angle seams");
    }

    // Seed 1000 independent chains from eight phases. Only eight CPU references
    // are needed to validate every lane, including the last partial threadgroup.
    std::vector<Motion> prototypes(8);
    for (std::size_t i = 0; i < prototypes.size(); ++i) {
        auto& motion = prototypes[i];
        motion.bodyCount = 100;
        motion.speed = 600;
        motion.scale = .15;
        motion.startFraction = fractions[i];
        motion.Reset();
    }
    auto prototypeHeads = prototypes;
    for (auto& motion : prototypeHeads) motion.headOnly = true;
    std::vector<Motion> stressHeads(GpuSolver::MaxSnakes);
    std::vector<GpuHead> stressState(std::size_t(GpuSolver::MaxSnakes) * GpuSolver::MaxParts);
    for (std::size_t i = 0; i < stressHeads.size(); ++i) {
        stressHeads[i] = prototypeHeads[i % prototypes.size()];
        for (std::size_t part = 0; part < GpuSolver::MaxParts; ++part)
            stressState[i * GpuSolver::MaxParts + part] = Head(prototypes[i % prototypes.size()].segments[part]);
    }
    gpu.UploadState(stressState);
    std::vector<GpuInput> stressInputs(stressHeads.size());
    std::vector<GpuHead> stressSamples;
    stressSamples.reserve(stressHeads.size() * 5);
    for (int frame = 0; frame < 120; ++frame) {
        stressSamples.clear();
        for (std::size_t i = 0; i < stressHeads.size(); ++i) {
            auto& motion = stressHeads[i];
            auto& input = stressInputs[i];
            input = Input(motion);
            input.headOffset = uint32_t(stressSamples.size());
            motion.AdvanceHeads(1. / 60, [&](Segment const& part) { stressSamples.push_back(Head(part)); });
            input.headCount = uint32_t(stressSamples.size()) - input.headOffset;
        }
        gpu.Dispatch(stressInputs, stressSamples);
        for (auto& motion : prototypes) motion.Update(1. / 60);
    }
    std::vector<Motion> stressReferences;
    stressReferences.reserve(stressHeads.size());
    for (std::size_t i = 0; i < stressHeads.size(); ++i) {
        stressReferences.push_back(prototypes[i % prototypes.size()]);
        checks.Require(stressHeads[i].LapDistance() == stressReferences.back().LapDistance(),
            "1000-snake stress retains independent double lap distance");
    }
    checks.Validate(gpu.Readback(), stressReferences, "1000 snakes / 100 bodies / speed 600 / scale .15");
    xx::GameBase::instance->CoutN(std::format(
        "Snake GPU smoke: {} checks passed; max_anchor_gap={:.6f} max_head_error={:.6f} max_body_error={:.6f} world_pixels max_body_source_pixel_error={:.6f}",
        checks.count, checks.maximumGap, checks.maximumHeadError, checks.maximumBodyError, checks.maximumSourcePixelError));
    xx::CoutFlush();
}
}
