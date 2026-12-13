#pragma once
#include "game.h"
#include "scene_snake.h"
#include "snake_gpu.h"
#include <cstring>
#include <numbers>

namespace snake {
    // Offscreen CPU/GPU image parity also verifies UV/anchor handling, marker
    // geometry, painter order, and the native pipeline's scissor preservation.
    inline void RunGpuRenderSmoke(Game& game, SceneSnake&) {
        GpuSolver solver;
        solver.Init();
        std::vector<Motion> motions(3);
        std::array<int, 3> counts{0, 5, 100};
        for (size_t i = 0; i < motions.size(); ++i) {
            auto& motion = motions[i];
            motion.bodyCount = counts[i];
            motion.scale = i == 2 ? .15 : .55;
            motion.track.center = {double(i - 1.) * 190., double(i) * 20.};
            motion.startFraction = .13 + i * .23;
            motion.Reset();
        }
        std::vector<GpuInput> inputs(motions.size());
        std::vector<GpuHead> upload(motions.size() * GpuSolver::MaxParts);
        for (size_t s = 0; s < motions.size(); ++s) {
            auto const& motion = motions[s];
            auto& input = inputs[s];
            input.partCount = uint32_t(motion.segments.size());
            input.operation = 2;
            input.scale = float(motion.scale);
            input.minRadians = float((motion.minDegrees - 180) * Pi / 180);
            input.maxRadians = float((motion.maxDegrees - 180) * Pi / 180);
            input.centerX = float(motion.track.center.x); input.centerY = float(motion.track.center.y);
            for (size_t p = 0; p < motion.segments.size(); ++p) {
                auto const& part = motion.segments[p];
                upload[s * GpuSolver::MaxParts + p] = {
                    float(part.position.x - motion.track.center.x), float(part.position.y - motion.track.center.y), float(part.angle), 0};
            }
        }
        solver.UploadState(upload);
        xx::GLTexture target;
        target.Make(game.windowSize);
        auto framebuffer = xx::MakeGLFrameBuffer();
        struct Restore {
            Game& game;
            ~Restore() {
                game.ShaderEnd();
                xx::DX11SetScissorEnabled(false);
                xx::UnbindGLFrameBuffer();
            }
        } restore{game};
        auto origin = XY{};
        float worldScale = .9f;
        auto screen = [&](XY point, GpuInput const& input) {
            return origin + (point + XY{input.centerX, input.centerY}) * worldScale;
        };
        auto line = [&](XY from, XY to, xx::RGBA8 color) {
            auto delta = to - from;
            auto& dot = game.tp_base.ui_dot;
            game.Quad().Draw(dot, dot.uvRect, from, {0, .5f},
                XY{std::hypot(delta.x, delta.y), 1} / dot.Size(), std::atan2(delta.y, delta.x), 1, color);
        };
        auto forward = [](float angle) { return XY{std::cos(angle), std::sin(angle)}; };
        constexpr xx::RGBA8 blue{96,165,255,255}, red{255,114,127,255};
        auto cpu = [&](bool markers, bool outlines = false) {
            if (outlines) {
                auto& dot = game.tp_base.ui_dot;
                for (size_t s = 0; s < inputs.size(); ++s) {
                    auto const& input = inputs[s];
                    auto center = origin + XY{input.centerX, input.centerY} * worldScale;
                    for (auto const& edge : Track::DrawPath().points) {
                        game.Quad().Draw(dot, dot.uvRect, center + edge.pos * worldScale, {0, .5f},
                            XY{edge.distance * worldScale, 1} / dot.Size(), edge.radians, 1, TrackColor(s));
                    }
                }
            }
            for (size_t s = 0; s < inputs.size(); ++s) {
                auto const& input = inputs[s];
                for (uint32_t p = input.partCount; p-- > 0;) {
                    auto const& pose = upload[s * GpuSolver::MaxParts + p];
                    auto& frame = p == 0 ? game.snakeHead : p + 1 == input.partCount ? game.snakeTail : game.snakeBody;
                    game.Quad().DrawFrame(frame, screen({pose.x, pose.y}, input), input.scale * worldScale, pose.angle);
                }
            }
            if (!markers) return;
            for (size_t s = 0; s < inputs.size(); ++s) {
                auto const& input = inputs[s];
                for (uint32_t p = 0; p + 1 < input.partCount; ++p) {
                    auto const& pose = upload[s * GpuSolver::MaxParts + p];
                    auto socket = screen(XY{pose.x, pose.y} - forward(pose.angle) * (56 * input.scale), input);
                    auto previous = socket + XY{5.5f * worldScale, 0};
                    for (int edge = 1; edge <= 16; ++edge) {
                        auto point = socket + forward(edge * (2.f * std::numbers::pi_v<float> / 16)) * (5.5f * worldScale);
                        line(previous, point, blue); previous = point;
                    }
                    auto& dot = game.tp_base.ui_dot;
                    game.Quad().Draw(dot, dot.uvRect, socket, {.5f,.5f}, XY{4,4} * worldScale / dot.Size(), 0, 1, red);
                    if (p != 0) continue;
                    auto minimum = input.minRadians + std::numbers::pi_v<float>;
                    auto maximum = input.maxRadians + std::numbers::pi_v<float>;
                    auto radius = 48 * input.scale * worldScale;
                    previous = socket + forward(pose.angle + minimum) * radius;
                    for (int edge = 1; edge <= 32; ++edge) {
                        auto point = socket + forward(pose.angle + minimum + (maximum - minimum) * (edge / 32.f)) * radius;
                        line(previous, point, blue); previous = point;
                    }
                    line(socket, socket + forward(pose.angle + minimum) * radius, blue);
                    line(socket, socket + forward(pose.angle + maximum) * radius, blue);
                }
            }
        };
        for (bool markers : {false, true}) {
            auto render = [&](bool gpu) {
                game.ShaderEnd();
                xx::BindGLFrameBufferTexture(framebuffer, target);
                float clear[4]{};
                xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                xx::DX11SetScissorEnabled(true);
                xx::DX11SetScissorRect(31, 47, int(game.windowSize.x) - 62, int(game.windowSize.y) - 94);
                if (gpu) solver.Draw(inputs, game.snakeHead, game.snakeBody, game.snakeTail,
                    game.tp_base.ui_dot, origin, worldScale, markers);
                else cpu(markers);
                game.ShaderEnd();
                xx::Data image;
                xx::GLFrameBufferSaveTo(image, target, 0, 0, int(game.windowSize.x), int(game.windowSize.y));
                return image;
            };
            auto reference = render(false), actual = render(true);
            uint64_t error{}, different{}, covered{};
            for (size_t p = 0; p < reference.len; p += 4) {
                int maximum{};
                for (size_t c = 0; c < 4; ++c) {
                    auto delta = std::abs(int(reference.buf[p+c]) - int(actual.buf[p+c]));
                    error += delta; maximum = std::max(maximum, delta);
                }
                different += maximum > 4;
                covered += reference.buf[p+3] != 0;
            }
            auto mean = double(error) / reference.len;
            game.CoutN(std::format("Snake GPU render smoke: markers={} covered={} differentPixels={} meanChannelError={:.6f}",
                markers, covered, different, mean));
            if (covered < 1000 || different > 100 || mean > .04)
                throw std::runtime_error("Snake GPU offscreen rendering differs from CPU reference");
        }

        // Exercise the marker mesh against the original line-based reference:
        // mixed body counts, source scales, angle seams and degenerate/full arcs.
        // Projected lane positions stay visible even at the smallest camera zoom.
        constexpr float pi = std::numbers::pi_v<float>;
        constexpr std::array<int, 6> markerBodies{0, 5, 100, 100, 5, 0};
        constexpr std::array<float, 6> markerScales{.15f, .55f, 1.5f, .15f, .55f, 1.5f};
        constexpr std::array<std::array<float, 2>, 6> markerLimits{{
            {-pi / 6, pi / 6}, {0, 0}, {-pi, pi}, {-pi, -pi}, {pi, pi}, {-pi, 0}
        }};
        struct MarkerCase { float scale; XY origin; };
        for (auto const& test : std::array<MarkerCase, 4>{{
                 {.05f, {-23, 17}}, {.15f, {41, -31}}, {.9f, {-53, 29}}, {4.f, {19, -47}}}}) {
            worldScale = test.scale;
            origin = test.origin;
            inputs.assign(markerBodies.size(), {});
            upload.assign(markerBodies.size() * GpuSolver::MaxParts, {});
            for (size_t s = 0; s < inputs.size(); ++s) {
                auto& input = inputs[s];
                input.partCount = uint32_t(markerBodies[s] + 2);
                input.operation = 2;
                input.scale = markerScales[s];
                input.minRadians = markerLimits[s][0];
                input.maxRadians = markerLimits[s][1];
                input.centerX = (-570.f + float(s) * 228.f) / worldScale;
                input.centerY = (s % 2 ? 166.f : -166.f) / worldScale;
                for (uint32_t p = 0; p < input.partCount; ++p) {
                    auto phase = float(p) * .43f;
                    // Near-coincident sockets also expose circle/dot painter order.
                    upload[s * GpuSolver::MaxParts + p] = {
                        37.f * std::cos(phase) / worldScale,
                        29.f * std::sin(phase) / worldScale,
                        (s % 2 ? -pi + .00001f : pi - .00001f) + (p % 3 ? .17f : 0.f), 0};
                }
            }
            solver.UploadState(upload);
            auto render = [&](bool gpu) {
                game.ShaderEnd();
                xx::BindGLFrameBufferTexture(framebuffer, target);
                float clear[4]{};
                xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                xx::DX11SetScissorEnabled(true);
                xx::DX11SetScissorRect(31, 47, int(game.windowSize.x) - 62, int(game.windowSize.y) - 94);
                auto before = game.drawCall;
                if (gpu) solver.Draw(inputs, game.snakeHead, game.snakeBody, game.snakeTail,
                    game.tp_base.ui_dot, origin, worldScale, true);
                else cpu(true);
                game.ShaderEnd();
                if (gpu && game.drawCall - before != 2)
                    throw std::runtime_error("Snake GPU markers must retain one marker draw for all joints");
                xx::Data image;
                xx::GLFrameBufferSaveTo(image, target, 0, 0, int(game.windowSize.x), int(game.windowSize.y));
                return image;
            };
            auto reference = render(false), actual = render(true);
            uint64_t error{}, different{}, covered{}, outside{};
            for (size_t p = 0; p < reference.len; p += 4) {
                int maximum{};
                for (size_t c = 0; c < 4; ++c) {
                    auto delta = std::abs(int(reference.buf[p+c]) - int(actual.buf[p+c]));
                    error += delta; maximum = std::max(maximum, delta);
                }
                different += maximum > 4;
                covered += reference.buf[p+3] != 0;
                auto x = int((p / 4) % size_t(game.windowSize.x));
                auto y = int((p / 4) / size_t(game.windowSize.x));
                if (x < 31 || x >= int(game.windowSize.x) - 31
                    || y < 47 || y >= int(game.windowSize.y) - 47)
                    outside += actual.buf[p+3] != 0;
            }
            auto mean = double(error) / reference.len;
            game.CoutN(std::format("Snake GPU marker smoke: zoom={} covered={} differentPixels={} meanChannelError={:.6f} outsideScissor={}",
                worldScale, covered, different, mean, outside));
            if (covered < 100 || different > 100 || mean > .04 || outside)
                throw std::runtime_error("Snake GPU attachment markers differ from CPU reference");
        }

        // Include every cached edge, including the closing edge, and the palette
        // wrap in an independent Quad reference. Reuse the GPU solver while the
        // instance count grows, shrinks and grows again, with camera-only edits.
        struct OutlineCase { int count; float scale; XY origin; };
        for (auto const& test : std::array<OutlineCase, 8>{{
                 {1, .9f, {17, -13}}, {9, .9f, {47, -23}}, {10, .05f, {-71, 39}}, {10, 4.f, {113, -67}},
                 {1000, .05f, {37, -11}}, {1031, .9f, {}}, {2, .9f, {-89, 53}}, {1000, .05f, {-43, 29}}}}) {
            TrackSet layout(test.count, true);
            inputs.assign(size_t(test.count), {});
            upload.assign(size_t(test.count) * GpuSolver::MaxParts, {});
            for (size_t s = 0; s < inputs.size(); ++s) {
                auto& input = inputs[s];
                input.partCount = 2;
                input.operation = 2;
                input.scale = .15f;
                input.minRadians = -std::numbers::pi_v<float> / 6;
                input.maxRadians = std::numbers::pi_v<float> / 6;
                input.centerX = float(layout.motions[s].track.center.x);
                input.centerY = float(layout.motions[s].track.center.y);
                upload[s * GpuSolver::MaxParts] = {70, 30, 0, 0};
                upload[s * GpuSolver::MaxParts + 1] = {53.2f, 30, 0, 0};
            }
            // Put the highest lane in view after growing past the former fixed
            // stride. Its distinctive tail catches incorrect VS row addressing.
            if (test.count == 1031) {
                auto& last = inputs.back();
                last.centerX = last.centerY = 0;
                last.scale = 1.5f;
                upload[(inputs.size() - 1) * GpuSolver::MaxParts + 1] = {-98, 30, 0, 0};
            }
            solver.UploadState(upload);
            solver.Dispatch(inputs, {});
            worldScale = test.scale;
            origin = test.origin;
            for (bool markers : {false, true}) {
                auto render = [&](bool gpu, bool prepared = true) {
                    game.ShaderEnd();
                    xx::BindGLFrameBufferTexture(framebuffer, target);
                    float clear[4]{};
                    xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                    xx::DX11SetScissorEnabled(true);
                    xx::DX11SetScissorRect(31, 47, int(game.windowSize.x) - 62, int(game.windowSize.y) - 94);
                    auto before = game.drawCall;
                    if (gpu && prepared) solver.DrawPrepared(game.snakeHead, game.snakeBody, game.snakeTail,
                        game.tp_base.ui_dot, origin, worldScale, markers, true);
                    else if (gpu) solver.Draw(inputs, game.snakeHead, game.snakeBody, game.snakeTail,
                        game.tp_base.ui_dot, origin, worldScale, markers, true);
                    else cpu(markers, true);
                    game.ShaderEnd();
                    if (gpu && game.drawCall - before != (markers ? 3 : 2))
                        throw std::runtime_error("Snake GPU outlines must use one draw call for all tracks");
                    xx::Data image;
                    xx::GLFrameBufferSaveTo(image, target, 0, 0, int(game.windowSize.x), int(game.windowSize.y));
                    return image;
                };
                auto reference = render(false), actual = render(true);
                if (test.count == 1031) {
                    auto uploaded = render(true, false);
                    if (uploaded.len != actual.len || std::memcmp(uploaded.buf, actual.buf, actual.len))
                        throw std::runtime_error("Reused GPU descriptors changed offscreen rendering");
                }
                uint64_t error{}, different{}, covered{}, outside{};
                for (size_t p = 0; p < reference.len; p += 4) {
                    int maximum{};
                    for (size_t c = 0; c < 4; ++c) {
                        auto delta = std::abs(int(reference.buf[p+c]) - int(actual.buf[p+c]));
                        error += delta; maximum = std::max(maximum, delta);
                    }
                    different += maximum > 4;
                    covered += reference.buf[p+3] != 0;
                    auto x = int((p / 4) % size_t(game.windowSize.x));
                    auto y = int((p / 4) / size_t(game.windowSize.x));
                    if (x < 31 || x >= int(game.windowSize.x) - 31
                        || y < 47 || y >= int(game.windowSize.y) - 47)
                        outside += actual.buf[p+3] != 0;
                }
                auto mean = double(error) / reference.len;
                game.CoutN(std::format("Snake GPU outline smoke: tracks={} zoom={} markers={} covered={} differentPixels={} meanChannelError={:.6f} outsideScissor={}",
                    test.count, worldScale, markers, covered, different, mean, outside));
                if (covered < 100 || different > 100 || mean > .04 || outside)
                    throw std::runtime_error("Snake GPU instanced outlines differ from CPU reference");
            }
        }
    }
}
