#pragma once
#include "game.h"
#include "scene_snake.h"
#include "snake_gpu.h"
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
        constexpr float worldScale = .9f;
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
        auto cpu = [&](bool markers) {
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
    }
}
