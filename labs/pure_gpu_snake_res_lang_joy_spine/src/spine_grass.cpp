#include "pch.h"
#include "spine_grass.h"
#include "binary.h"
#include "resource.h"
#include "game.h"
#include <random>

namespace snake {
using gpu38::require;

GrassData::GrassData(unsigned seed) {
    // This fork requires an allocator before the first Spine string or atlas.
    static spine::DefaultSpineExtension extension;
    spine::SpineExtension::setInstance(&extension);
    struct Rig {
        unsigned first, count;
        float duration, x, y, width, height;
        std::vector<unsigned> mesh;
    } rigs[species]{};
    for (unsigned layer = 0; layer < species; ++layer) {
        auto text = gpu38::resource(IDR_GRASS_1_ATLAS + 3 * layer, "Missing plant atlas");
        auto bytes = gpu38::resource(IDR_GRASS_1_SKEL + 3 * layer, "Missing plant skeleton");
        spine::Atlas atlas(text.data(), int(text.size()), "", nullptr, false);
        gpu38::BinaryTracks tracks;
        auto data = tracks.parse(atlas, bytes);
        spine::Skeleton skeleton(data.get());
        auto* idle = data->findAnimation("idle");
        require(idle && idle->getDuration() > 0, "Missing plant idle clip");
        auto& rig = rigs[layer];
        rig.first = unsigned(bones.size());
        rig.count = unsigned(skeleton.getBones().size());
        rig.duration = idle->getDuration();
        require(skeleton.getUpdateCacheList().size() == rig.count, "Unexpected plant constraints");
        tracks.append(skeleton, *idle, bones, keys);
        // Use the setup mesh only for fitting each species to a cell.
        skeleton.updateWorldTransform();
        spine::Vector<float> scratch;
        skeleton.getBounds(rig.x, rig.y, rig.width, rig.height, scratch);
        require(rig.width > 0 && rig.height > 0, "Invalid plant bounds");
        auto& slots = skeleton.getDrawOrder();
        for (size_t si = 0; si < slots.size(); ++si) {
            auto* slot = slots[si];
            auto* attachment = slot->getAttachment();
            if (!attachment) continue;
            require(attachment->getRTTI().isExactly(spine::MeshAttachment::rtti), "Expected plant mesh");
            auto* mesh = static_cast<spine::MeshAttachment*>(attachment);
            auto& uv = mesh->getUVs();
            auto& ids = mesh->getBones();
            auto& xy = mesh->getVertices();
            auto& tri = mesh->getTriangles();
            const unsigned base = unsigned(vertices.size());
            for (size_t ti = 0; ti < tri.size(); ++ti) {
                require(tri[ti] < uv.size() / 2, "Invalid plant triangle");
                rig.mesh.push_back(base + tri[ti]);
            }
            size_t bi = 0, vi = 0;
            const bool weighted = ids.size() != 0;
            for (size_t v = 0; v < uv.size(); v += 2) {
                require(v + 1 < uv.size() && (!weighted || bi < ids.size()), "Invalid plant vertex");
                unsigned n = weighted ? unsigned(ids[bi++]) : 1u;
                require(n && n <= 5 && (!weighted || bi + n <= ids.size()) &&
                        vi + n * (weighted ? 3 : 2) <= xy.size(), "Invalid plant weights");
                vertices.push_back({uv[v], uv[v + 1], unsigned(weights.size()), n});
                for (unsigned j = 0; j < n; ++j) {
                    auto bone = weighted ? unsigned(ids[bi++]) : unsigned(slot->getBone().getData().getIndex());
                    require(bone < rig.count, "Invalid plant bone");
                    weights.push_back({xy[vi], xy[vi + 1], weighted ? xy[vi + 2] : 1.f, bone});
                    vi += weighted ? 3 : 2;
                }
            }
            require(vi == xy.size() && bi == ids.size(), "Unexpected mesh layout");
        }
        require(!rig.mesh.empty() && vertices.size() <= 65536, "Invalid plant mesh size");
    }

    std::mt19937 rng(seed);
    auto unit = [&] { return float(rng() >> 8) / 16777216.f; };
    // Each batch has seven of each grass and two of each flower. The mesh is
    // shared, but every plant has its own placement, playback clock and bones.
    unsigned layers[batch];
    for (unsigned i = 0; i < batch; ++i) layers[i] = i < 28 ? i % 4 : 4 + i % 2;
    std::shuffle(std::begin(layers), std::end(layers), rng);
    for (unsigned i = 0; i < batch; ++i) {
        for (auto index : rigs[layers[i]].mesh) indices.push_back((i << 16) | index);
        prefix[i + 1] = unsigned(indices.size());
    }
    instances.reserve(MAX_GRASS);
    for (unsigned i = 0; i < MAX_GRASS; ++i) {
        const unsigned layer = layers[i % batch];
        const auto& r = rigs[layer];
        // Scatter over the virtual field, which adds a one-cell apron on every
        // side of the board. The board crops it, so roots in the bottom apron
        // sit below the bottom edge and sort in front of the bottom row.
        const unsigned cell = rng() % (GRASS_COLS * GRASS_ROWS);
        // Each plant gets a random 0.5 to 1 size multiplier on top of the
        // species bounds fit, so foliage varies more in height and footprint.
        const float sizeJitter = .5f + .5f * unit();
        const float size = CELL_SIZE * (.06f + .05f * unit()) * sizeJitter / std::max(r.width, r.height);
        const float flip = unit() < .5f ? -1.f : 1.f;
        // Allow each plant to cross its cell borders so foliage covers the seams.
        const float plantW = r.width * size, plantH = r.height * size;
        const float spill = CELL_SIZE * .5f;
        auto place = [&](float cellOrigin, float plantSpan, float fieldSpan) {
            const float lo = cellOrigin - spill;
            const float hi = cellOrigin + CELL_SIZE + spill - plantSpan;
            return std::clamp(lo + unit() * (hi - lo), 0.f, fieldSpan - plantSpan);
        };
        const float x = place(float((cell % GRASS_COLS) * CELL_SIZE), plantW, float(GRASS_W));
        const float y = place(float((cell / GRASS_COLS) * CELL_SIZE), plantH, float(GRASS_H));
        const float baseX = x + (flip < 0 ? plantW : 0.f) - r.x * size * flip;
        const float baseY = y + (r.y + r.height) * size;
        // Each plant gets a random size, phase, speed and ±20% brightness; the
        // random phase also seeds a ±20% hue shift in the grass shader.
        instances.push_back({baseX, baseY, size, unit(), .65f + .55f * unit(), .8f + .4f * unit(),
                             r.first, r.count, poseCount, layer, r.duration, flip});
        poseCount += r.count;
    }
    require(!keys.empty() && !instances.empty(), "Empty plant batch");
    std::printf("Spine: %u rigs, %zu keys, %zu mesh vertices, capacity %zu plants, %u bones\n",
                species, keys.size(), vertices.size(), instances.size(), poseCount);
}

void GrassData::verify(const std::vector<gpu38::World>& poses, float elapsed) const {
    float basis = 0, position = 0;
    unsigned checked = 0;
    for (unsigned layer = 0; layer < species; ++layer) {
        auto text = gpu38::resource(IDR_GRASS_1_ATLAS + 3 * layer, "Missing plant atlas");
        auto bytes = gpu38::resource(IDR_GRASS_1_SKEL + 3 * layer, "Missing plant skeleton");
        spine::Atlas atlas(text.data(), int(text.size()), "", nullptr, false);
        spine::SkeletonBinary reader(&atlas);
        std::unique_ptr<spine::SkeletonData> data(reader.readSkeletonData(
            reinterpret_cast<const unsigned char*>(bytes.data()), int(bytes.size())));
        require(data != nullptr, "Invalid reference skeleton");
        spine::Skeleton skeleton(data.get());
        auto* idle = data->findAnimation("idle");
        unsigned count = 0;
        for (const auto& plant : instances) {
            if (plant.pose >= poses.size()) break;
            if (plant.layer != layer) continue;
            ++count;
            const float phase = plant.phase + elapsed * plant.speed / plant.duration;
            const float time = (phase - std::floor(phase)) * plant.duration;
            skeleton.setToSetupPose();
            idle->apply(skeleton, 0, time, false, nullptr, 1, spine::MixBlend_Replace, spine::MixDirection_In);
            skeleton.updateWorldTransform();
            for (unsigned i = 0; i < plant.n; ++i) {
                auto* bone = skeleton.getBones()[i];
                const auto& w = poses.at(plant.pose + i);
                const float diff[] = {w.a - bone->getA(), w.c - bone->getC(), w.b - bone->getB(),
                                      w.d - bone->getD(), w.x - bone->getWorldX(), w.y - bone->getWorldY()};
                for (unsigned j = 0; j < 6; ++j) {
                    require(std::isfinite(diff[j]), "Invalid GPU plant transform");
                    float& peak = j < 4 ? basis : position;
                    peak = std::max(peak, std::abs(diff[j]));
                }
                ++checked;
            }
        }
        require(count > 0, "Missing plant species in test batch");
    }
    std::printf("Spine CPU/GPU t=%.3f: %u bones, max basis %.8f, position %.6f\n",
                elapsed, checked, basis, position);
    require(checked == poses.size() && basis < .0005f && position < .05f, "Spine GPU pose mismatch");
}
} // namespace snake
