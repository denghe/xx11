#pragma once
#include "pch.h"
#include "bugs_gpu.h"
#include "scene_bugs.h"
#include "game.h"

// Headless correctness check for the compute solver, in the same spirit as
// snake_gpu_smoke.h: the shader is the only implementation being exercised, so
// every expectation below is an invariant of the CPU scene, not a copy of it.
namespace bugs {
    inline void RunGpuSmoke(xx::GameBase& game) {
        int checks{};
        auto check = [&](bool condition, std::string const& detail) {
            ++checks;
            if (!condition) throw std::runtime_error("Bugs GPU smoke: " + detail);
        };

        // Three chains of different lengths, laid out like SceneBugs::CreateBug.
        std::vector<bugs_gpu::Body> bodies;
        std::vector<bugs_gpu::Run> runs;
        std::vector<uint32_t> kinds;
        auto add = [&](XY position, int count) {
            auto start = uint32_t(bodies.size());
            for (int i = 0; i < count; ++i) {
                bugs_gpu::Body body{};
                body.x = position.x;
                body.y = position.y + i * BugBody::cDistance;
                body.angle = i == 0 ? -xx::gPI * .5f : 0.f;
                bodies.push_back(body);
            }
            kinds.resize(bodies.size(), 1);
            kinds[start] = 0;
            kinds[start + uint32_t(count) - 1] = 2;
            runs.push_back({start, uint32_t(count)});
        };
        add(Cfg::mapSize_2, 2);
        add(Cfg::mapSize_2 + XY{2000, 500}, 12);
        add(Cfg::mapSize_2 + XY{-3000, -1500}, 102);
        auto bodyCount = uint32_t(bodies.size());

        auto setup = [&](bugs_gpu::Solver& solver) {
            solver.Init();
            solver.UploadBodies(0, bodies);
            solver.SetRuns(runs);
            solver.SetKinds(kinds);
        };
        auto advance = [&](bugs_gpu::Solver& solver, int steps) {
            for (int i = 0; i < steps; ++i) solver.Step({}, 0.f);
            return solver.Readback(bodyCount);
        };

        auto wrap = [](double angle) { return std::remainder(angle, xx::g2PI); };

        // 1. Per-step physics: bounded head speed, bounded turn, rigid spacing.
        bugs_gpu::Solver solver;
        setup(solver);
        auto previous = solver.Readback(bodyCount);
        for (int step = 0; step < 60; ++step) {
            auto current = advance(solver, 1);
            for (auto const& body : current) {
                check(std::isfinite(body.x) && std::isfinite(body.y) && std::isfinite(body.angle),
                    "finite pose");
                check(body.x >= 0 && body.x <= Cfg::mapSize.x && body.y >= 0 && body.y <= Cfg::mapSize.y,
                    "body stays inside the map");
            }
            for (auto const& run : runs) {
                auto head = current[run.start];
                auto last = previous[run.start];
                auto moved = std::hypot(head.x - last.x, head.y - last.y);
                // Map coordinates are ~5e4, so a float position has ~1e-2 resolution.
                check(moved <= BugBody::cSpeed + 2e-2, std::format("head speed per step {}", moved));
                auto turned = std::abs(wrap(double(head.angle) - last.angle));
                check(turned <= double(BugBody::cMinRadians) + 1e-4,
                    std::format("head turn per step {}", turned));
                for (uint32_t i = run.start + 1; i < run.start + run.count; ++i) {
                    auto gap = std::hypot(current[i].x - current[i - 1].x, current[i].y - current[i - 1].y);
                    check(std::abs(gap - BugBody::cDistance) <= 5e-2,
                        std::format("chain spacing {} at slot {}", gap, i));
                }
            }
            previous = std::move(current);
        }

        // 2. Same seed, same steps: the hash-based head targets are reproducible.
        {
            bugs_gpu::Solver replay;
            setup(replay);
            auto first = advance(replay, 60);
            for (size_t i = 0; i < first.size(); ++i) {
                auto& a = previous[i];
                auto& b = first[i];
                check(a.x == b.x && a.y == b.y && a.angle == b.angle && a.hasTarget == b.hasTarget,
                    std::format("deterministic replay at slot {}", i));
            }
        }

        // 3. A hit at a known body is reported, and only bodies in the circle.
        auto& probeRun = runs.back();
        auto probe = probeRun.start + 40;
        auto beforeHit = solver.Readback(bodyCount);
        XY mouse{beforeHit[probe].x, beforeHit[probe].y};
        solver.Step(mouse, 1.f);
        auto hits = solver.TakeHits();
        check(!hits.empty(), "hit list is not empty");
        check(std::find(hits.begin(), hits.end(), probe) != hits.end(), "hit contains the probed body");
        auto afterHit = solver.Readback(bodyCount);
        for (auto slot : hits) {
            auto radius = double(BugBody::cRadius) + 1.0 + BugBody::cSpeed;
            auto distance = std::hypot(afterHit[slot].x - mouse.x, afterHit[slot].y - mouse.y);
            check(distance <= radius, "every reported slot lies inside the hit circle");
        }

        // 4. Long run keeps every chain rigid and finite.
        auto longRun = advance(solver, 240);
        for (auto const& run : runs) {
            for (uint32_t i = run.start + 1; i < run.start + run.count; ++i) {
                auto gap = std::hypot(longRun[i].x - longRun[i - 1].x, longRun[i].y - longRun[i - 1].y);
                check(std::abs(gap - BugBody::cDistance) <= 5e-2, "long-run chain spacing");
            }
            auto& head = longRun[run.start];
            check(std::isfinite(head.x) && std::isfinite(head.y), "long-run head finite");
        }

        // 5. The instanced path really rasterizes: draw the chains through the
        //    camera transform into an offscreen target and look at the pixels.
        {
            auto worldScale = .15f;
            // Center the scene: the draw now culls slots outside the view, so the
            // comparison has to place every chain inside it.
            auto origin = XY{game.windowSize.x * .5f, game.windowSize.y * .5f} - Cfg::mapSize_2 * worldScale;
            xx::GLTexture target;
            target.Make(game.windowSize);
            auto framebuffer = xx::MakeGLFrameBuffer();
            game.ShaderEnd();
            xx::BindGLFrameBufferTexture(framebuffer, target);
            float clear[4]{};
            xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
            solver.Draw(bodyCount, gg.bugHead, gg.bugBody, gg.bugTail, origin, worldScale);
            game.ShaderEnd();
            xx::Data image;
            xx::GLFrameBufferSaveTo(image, target, 0, 0, int(game.windowSize.x), int(game.windowSize.y));
            xx::UnbindGLFrameBuffer();
            auto width = int(game.windowSize.x), height = int(game.windowSize.y);
            int64_t covered{}, minX = width, maxX = -1, minY = height, maxY = -1;
            for (size_t pixel = 0; pixel + 3 < image.len; pixel += 4) {
                if (!image.buf[pixel + 3]) continue;
                ++covered;
                auto x = int((pixel / 4) % size_t(width));
                auto y = int((pixel / 4) / size_t(width));
                minX = std::min<int64_t>(minX, x); maxX = std::max<int64_t>(maxX, x);
                minY = std::min<int64_t>(minY, y); maxY = std::max<int64_t>(maxY, y);
            }
            check(covered > 500, std::format("instanced draw covers {} pixels", covered));

            // The sprite bounds must match the chain extent projected through the
            // same camera transform; a sign flip or a stale buffer would not.
            double lx0 = 1e30, lx1 = -1e30, ly0 = 1e30, ly1 = -1e30;
            for (uint32_t slot = 0; slot < bodyCount; ++slot) {
                lx0 = std::min<double>(lx0, longRun[slot].x); lx1 = std::max<double>(lx1, longRun[slot].x);
                ly0 = std::min<double>(ly0, longRun[slot].y); ly1 = std::max<double>(ly1, longRun[slot].y);
            }
            // Same chain, same camera, drawn through the ordinary quad pipeline:
            // the instanced path must reproduce those pixels.
            xx::BindGLFrameBufferTexture(framebuffer, target);
            xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
            for (uint32_t slot = 0; slot < bodyCount; ++slot) {
                auto kind = kinds[slot];
                auto& frame = kind == 0 ? gg.bugHead : kind == 2 ? gg.bugTail : gg.bugBody;
                XY position = origin + XY{longRun[slot].x, longRun[slot].y} * worldScale;
                gg.Quad().DrawFrame(frame, position, worldScale, longRun[slot].angle);
            }
            game.ShaderEnd();
            xx::Data reference;
            xx::GLFrameBufferSaveTo(reference, target, 0, 0, width, height);
            xx::UnbindGLFrameBuffer();
            uint64_t error{};
            int64_t different{};
            auto pixels = std::min(image.len, reference.len) / 4;
            for (size_t pixel = 0; pixel < pixels; ++pixel) {
                int maximum{};
                for (int channel = 0; channel < 4; ++channel) {
                    auto delta = std::abs(int(static_cast<unsigned char>(image.buf[pixel * 4 + channel]))
                        - int(static_cast<unsigned char>(reference.buf[pixel * 4 + channel])));
                    error += uint64_t(delta);
                    maximum = std::max(maximum, delta);
                }
                different += maximum > 8;
            }
            auto mean = double(error) / double(pixels * 4);
            check(mean < .05, std::format("instanced draw matches the quad renderer, mean {}", mean));
            check(different < covered / 20 + 8,
                std::format("{} pixels differ from the quad renderer", different));
            // The bug atlas stores 0 or 255 alpha only, and every texture is point
            // sampled, so on these sprites the alpha test and the alpha blend are
            // the same function: blended transparency matches pixel for pixel and
            // the sprites cannot show what the opaque flag does. Keeping that
            // equality is still a regression guard on the mode switch itself.
            {
                solver.opaqueDraw = true;
                game.ShaderEnd();
                xx::BindGLFrameBufferTexture(framebuffer, target);
                xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                solver.Draw(bodyCount, gg.bugHead, gg.bugBody, gg.bugTail, origin, worldScale);
                game.ShaderEnd();
                xx::Data opaqueImage;
                xx::GLFrameBufferSaveTo(opaqueImage, target, 0, 0, width, height);
                xx::UnbindGLFrameBuffer();
                solver.opaqueDraw = false;
                int64_t modeDiff{};
                auto modePixels = std::min(image.len, opaqueImage.len) / 4;
                for (size_t pixel = 0; pixel < modePixels; ++pixel)
                    for (int channel = 0; channel < 4; ++channel)
                        modeDiff += image.buf[pixel * 4 + channel] != opaqueImage.buf[pixel * 4 + channel];
                check(modeDiff == 0,
                    std::format("{} channel values differ between alpha test and alpha blend", modeDiff));
            }

            // Flag wiring, observed on art that has partial coverage: a quarter
            // opaque sprite still blends into the target, and the alpha test must
            // clip it, which only happens if the flag reaches the pixel shader.
            {
                std::array<uint8_t, 8 * 8 * 4> soft{};
                for (size_t texel = 0; texel < soft.size(); texel += 4) {
                    soft[texel + 0] = 200;
                    soft[texel + 1] = 60;
                    soft[texel + 2] = 20;
                    soft[texel + 3] = 64;
                }
                xx::Frame softFrame;
                softFrame.tex = xx::MakeShared<xx::GLTexture>(xx::LoadGLTexture(soft.data(), 8, 8, xx::GL_RGBA));
                softFrame.tex->SetParm(xx::GL_NEAREST, xx::GL_CLAMP_TO_EDGE);
                softFrame.uvRect = softFrame.tex->Rect();
                softFrame.anchor = { .5f, .5f };
                auto softScale = 6.f;
                auto softOrigin = XY{ game.windowSize.x * .5f, game.windowSize.y * .5f }
                    - XY{ longRun[0].x, longRun[0].y } * softScale;
                auto renderMode = [&](bool opaque) {
                    solver.opaqueDraw = opaque;
                    game.ShaderEnd();
                    xx::BindGLFrameBufferTexture(framebuffer, target);
                    xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                    solver.Draw(bodyCount, softFrame, softFrame, softFrame, softOrigin, softScale);
                    game.ShaderEnd();
                    xx::Data data;
                    xx::GLFrameBufferSaveTo(data, target, 0, 0, width, height);
                    xx::UnbindGLFrameBuffer();
                    solver.opaqueDraw = false;
                    return data;
                };
                auto blended = renderMode(false);
                auto tested = renderMode(true);
                int64_t blendedLit{}, testedLit{};
                for (size_t pixel = 0; pixel + 3 < blended.len; pixel += 4)
                    blendedLit += (blended.buf[pixel] || blended.buf[pixel + 1] || blended.buf[pixel + 2]) ? 1 : 0;
                for (size_t pixel = 0; pixel + 3 < tested.len; pixel += 4)
                    testedLit += (tested.buf[pixel] || tested.buf[pixel + 1] || tested.buf[pixel + 2]) ? 1 : 0;
                check(blendedLit > 0, "a quarter opaque sprite left nothing when blended");
                check(testedLit == 0, std::format("alpha test kept {} pixels of a quarter opaque sprite", testedLit));
                game.CoutN(std::format(
                    "Bugs GPU smoke opaque: quarter alpha sprite lights {} blended pixels, {} when alpha tested",
                    blendedLit, testedLit));
            }

            // Depth rejection keeps the first sprite at each pixel instead of the
            // last, so the set of covered pixels must not change: only the overlap
            // colours may differ. Without the opt-in depth pass the draw falls back
            // to blending, which this block reports instead of failing.
            if (xx::DX11DepthTestSupported()) {
                solver.depthCull = true;
                game.ShaderEnd();
                xx::BindGLFrameBufferTexture(framebuffer, target);
                xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                solver.Draw(bodyCount, gg.bugHead, gg.bugBody, gg.bugTail, origin, worldScale);
                game.ShaderEnd();
                xx::Data depthImage;
                xx::GLFrameBufferSaveTo(depthImage, target, 0, 0, width, height);
                xx::UnbindGLFrameBuffer();
                solver.depthCull = false;
                int64_t blendedLit{}, depthLit{}, depthDiff{};
                auto depthPixels = std::min(image.len, depthImage.len) / 4;
                for (size_t pixel = 0; pixel < depthPixels; ++pixel) {
                    blendedLit += image.buf[pixel * 4 + 3] ? 1 : 0;
                    depthLit += depthImage.buf[pixel * 4 + 3] ? 1 : 0;
                    for (int channel = 0; channel < 4; ++channel)
                        depthDiff += image.buf[pixel * 4 + channel] != depthImage.buf[pixel * 4 + channel];
                }
                check(blendedLit == depthLit,
                    std::format("depth rejection lit {} pixels instead of {}", depthLit, blendedLit));
                check(depthDiff > 0, "depth rejection changed nothing, so nothing overlapped");
                game.CoutN(std::format("Bugs GPU smoke depth: {} lit pixels, {} channel values differ from blending",
                    depthLit, depthDiff));
            }
            else game.CoutN("Bugs GPU smoke depth: skipped, this build has no depth pass");

            // View culling: a camera pointing away from the chains must rasterize
            // nothing, instead of drawing the whole scene off screen.
            game.ShaderEnd();
            xx::BindGLFrameBufferTexture(framebuffer, target);
            xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
            solver.Draw(bodyCount, gg.bugHead, gg.bugBody, gg.bugTail,
                origin + XY{float(width) * 2.f, 0.f}, worldScale);
            game.ShaderEnd();
            xx::Data away;
            xx::GLFrameBufferSaveTo(away, target, 0, 0, width, height);
            xx::UnbindGLFrameBuffer();
            int64_t awayCovered{};
            for (size_t pixel = 0; pixel + 3 < away.len; pixel += 4) if (away.buf[pixel + 3]) ++awayCovered;
            check(awayCovered == 0, std::format("culled draw still covered {} pixels", awayCovered));

            // Culling may only drop what the viewport would clip anyway.
            {
                auto render = [&](auto draw) {
                    game.ShaderEnd();
                    xx::BindGLFrameBufferTexture(framebuffer, target);
                    xx::DX11GetContext()->ClearRenderTargetView(framebuffer.view.Get(), clear);
                    draw();
                    game.ShaderEnd();
                    xx::Data data;
                    xx::GLFrameBufferSaveTo(data, target, 0, 0, width, height);
                    xx::UnbindGLFrameBuffer();
                    return data;
                };
                auto edgeOrigin = origin + XY{ -600.f, -200.f };
                auto instancedEdge = render([&] {
                    solver.Draw(bodyCount, gg.bugHead, gg.bugBody, gg.bugTail, edgeOrigin, worldScale);
                });
                auto quadEdge = render([&] {
                    for (uint32_t slot = 0; slot < bodyCount; ++slot) {
                        auto kind = kinds[slot];
                        auto& frame = kind == 0 ? gg.bugHead : kind == 2 ? gg.bugTail : gg.bugBody;
                        XY position = edgeOrigin + XY{longRun[slot].x, longRun[slot].y} * worldScale;
                        gg.Quad().DrawFrame(frame, position, worldScale, longRun[slot].angle);
                    }
                });
                int64_t differing{};
                auto edgePixels = std::min(instancedEdge.len, quadEdge.len) / 4;
                for (size_t pixel = 0; pixel < edgePixels; ++pixel)
                    for (int channel = 0; channel < 4; ++channel)
                        differing += instancedEdge.buf[pixel * 4 + channel] != quadEdge.buf[pixel * 4 + channel];
                check(differing == 0, std::format("culling dropped {} viewport channel values", differing));
                game.CoutN(std::format("Bugs GPU smoke culling: {} differing channel values with half the scene off screen",
                    differing));

                // The top-left anchor lies beyond the half-diagonal and the centre
                // is off screen, but the visible tip still interpolates that corner's UV.
                auto tilted = gg.bugHead;
                tilted.anchor = {0.f, 1.f};
                bugs_gpu::Body sprite{};
                sprite.angle = .5f;
                solver.UploadBodies(0, {&sprite, 1});
                XY anchorPos{-width * .5f - 48.f, 0.f};
                auto tip = render([&] { solver.Draw(1, tilted, tilted, tilted, anchorPos, 2.f); });
                auto expected = render([&] { gg.Quad().DrawFrame(tilted, anchorPos, 2.f, sprite.angle); });
                int visible{};
                for (size_t i = 3; i < expected.len; i += 4) visible += expected.buf[i] != 0;
                check(visible > 0, "rotated reference sprite must cross the left viewport edge");
                check(tip.len == expected.len && std::equal(expected.buf, expected.buf + expected.len, tip.buf),
                    "partially visible rotated sprite preserves all UVs");
                game.CoutN(std::format("Bugs GPU smoke culling: {} visible pixels match on the rotated sprite", visible));
            }

            game.CoutN(std::format("Bugs GPU smoke render: {} pixels, bounds {},{} - {},{} mean_error={:.5f}",
                covered, minX, minY, maxX, maxY, mean));
        }

        // 6. Hit budget: a dense cluster must report every body inside the circle.
        //    The old 2048 cap silently dropped the rest, so clicks looked partial.
        {
            std::vector<bugs_gpu::Body> crowd;
            std::vector<bugs_gpu::Run> crowdRuns;
            std::vector<uint32_t> crowdKinds;
            constexpr int crowdChains = 10000;
            for (int chain = 0; chain < crowdChains; ++chain) {
                auto start = uint32_t(crowd.size());
                for (int i = 0; i < 2; ++i) {
                    bugs_gpu::Body body{};
                    body.x = Cfg::mapSize_2.x + float(chain % 100) * .5f;
                    body.y = Cfg::mapSize_2.y + float(i) * BugBody::cDistance;
                    crowd.push_back(body);
                }
                crowdKinds.resize(crowd.size(), 1);
                crowdKinds[start] = 0;
                crowdKinds[start + 1] = 2;
                crowdRuns.push_back({start, 2});
            }
            solver.UploadBodies(0, crowd);
            solver.SetRuns(crowdRuns);
            solver.SetKinds(crowdKinds);
            solver.Step(Cfg::mapSize_2, 500.f);
            auto hits = solver.TakeHits();
            check(hits.size() == crowd.size(),
                std::format("hit readback kept {} of {} bodies (MaxHits = {})",
                    hits.size(), crowd.size(), bugs_gpu::MaxHits));
            game.CoutN(std::format("Bugs GPU smoke hits: {} of {} bodies in one readback",
                hits.size(), crowd.size()));
        }

        // 7. Run capacity grows on demand: heavy cutting makes more pieces than the
        //    initial run budget, which used to fail the upload outright.
        {
            std::vector<bugs_gpu::Body> many;
            std::vector<bugs_gpu::Run> manyRuns;
            std::vector<uint32_t> manyKinds;
            constexpr int pieces = 200000;                 // > InitialRuns
            for (int i = 0; i < pieces; ++i) {
                bugs_gpu::Body body{};
                body.x = Cfg::mapSize_2.x + float(i % 512) * .25f;
                body.y = Cfg::mapSize_2.y + float(i / 512) * .25f;
                many.push_back(body);
                manyKinds.push_back(0);
                manyRuns.push_back({uint32_t(i), 1});
            }
            solver.UploadBodies(0, many);
            solver.SetRuns(manyRuns);
            solver.SetKinds(manyKinds);
            solver.Step({}, 0.f);
            auto states = solver.Readback(uint32_t(pieces));
            for (auto const& body : states)
                check(std::isfinite(body.x) && std::isfinite(body.y), "single-body piece stays finite");
            game.CoutN(std::format("Bugs GPU smoke runs: {} single-body runs stored", pieces));
        }

        // 8. One, two and three dispatch rows. Every head starts facing its target
        //    so a skipped or repeated update is visible in its displacement.
        {
            constexpr uint32_t oneRow = 64u * D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
            constexpr uint32_t chunk = 1u << 20;
            std::vector<bugs_gpu::Run> singletons(bugs_gpu::MaxBodies);
            for (uint32_t i = 0; i < singletons.size(); ++i) singletons[i] = {i, 1};
            bugs_gpu::Body start{1024.f, 1024.f, 0.f, 1.f, 2048.f, 1024.f};
            std::vector<bugs_gpu::Body> initial(chunk, start);
            for (auto count : {oneRow, oneRow + 1, bugs_gpu::MaxBodies}) {
                for (uint32_t i = 0; i < count; i += chunk)
                    solver.UploadBodies(i, {initial.data(), std::min(chunk, count - i)});
                solver.SetRuns({singletons.data(), count});
                solver.Step({}, 0.f);
                for (uint32_t i = 0; i < count; i += chunk) {
                    auto states = solver.ReadbackRange(i, std::min(chunk, count - i));
                    auto bad = std::find_if(states.begin(), states.end(), [&](auto const& body) {
                        return body.x != start.x + BugBody::cSpeed || body.y != start.y;
                    });
                    check(bad == states.end(), std::format("run {} of {} did not advance once",
                        i + (bad - states.begin()), count));
                }
                game.CoutN(std::format("Bugs GPU smoke dispatch: {} runs advanced once", count));
            }
        }

        // 9. Compaction gives the slots of cut bodies back to the body budget.
        {
            std::vector<bugs_gpu::Body> layout;
            std::vector<uint32_t> layoutKinds;
            for (int i = 0; i < 10; ++i) {
                bugs_gpu::Body body{};
                body.x = Cfg::mapSize_2.x;
                body.y = Cfg::mapSize_2.y + float(i) * BugBody::cDistance;
                layout.push_back(body);
                layoutKinds.push_back(i == 0 || i == 5 ? 0u : i == 4 || i == 9 ? 2u : 1u);
            }
            solver.UploadBodies(0, layout);
            solver.SetRuns(std::vector<bugs_gpu::Run>{{0, 5}, {5, 5}});
            solver.SetKinds(layoutKinds);
            auto baseline = solver.Readback(10);
            // Cut slot 2 in the first chain and slot 7 in the second.
            layoutKinds[2] = layoutKinds[7] = 3;
            layoutKinds[1] = layoutKinds[6] = 2;
            layoutKinds[3] = layoutKinds[8] = 0;
            std::vector<bugs_gpu::Run> cutRuns{{0, 2}, {3, 2}, {5, 2}, {8, 2}};
            auto compacted = solver.Compact(cutRuns, layoutKinds);
            check(compacted.bodyCount == 8, std::format("compaction body count {}", compacted.bodyCount));
            check(compacted.runs.size() == 4, "compaction keeps the four pieces");
            uint32_t cursor{};
            for (auto const& run : compacted.runs) {
                check(run.start == cursor && run.count == 2, "compacted runs are packed from zero");
                cursor += run.count;
            }
            check(compacted.kinds.size() == 8 && compacted.kinds[0] == 0 && compacted.kinds[1] == 2,
                "compacted kinds keep head and tail");
            auto packed = solver.Readback(compacted.bodyCount);
            int const mapping[8] = {0, 1, 3, 4, 5, 6, 8, 9};
            for (int i = 0; i < 8; ++i) {
                check(packed[i].x == baseline[mapping[i]].x && packed[i].y == baseline[mapping[i]].y,
                    std::format("compaction moved body {} intact", i));
            }
            game.CoutN(std::format("Bugs GPU smoke compaction: {} bodies in {} runs",
                compacted.bodyCount, compacted.runs.size()));
        }

        game.CoutN(std::format("Bugs GPU smoke: {} checks passed; {} chains, {} bodies, 300 fixed steps",
            checks, runs.size(), bodyCount));
        xx::CoutFlush();
    }
}
