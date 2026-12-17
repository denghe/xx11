#pragma once
#include "runtime.h"

namespace snake {
struct GrassVertex { float u, v; unsigned first, count; };
struct GrassWeight { float x, y, factor; unsigned bone; };
static_assert(sizeof(GrassVertex) == 16 && sizeof(GrassWeight) == 16);

struct GrassData {
    static constexpr unsigned species = 6;
    // Repeat one mixed mesh batch and draw its prefix for the final partial batch.
    static constexpr unsigned batch = 32;
    unsigned prefix[batch + 1]{};
    std::vector<gpu38::Bone> bones;
    std::vector<gpu38::Key> keys;
    std::vector<GrassVertex> vertices;
    std::vector<GrassWeight> weights;
    std::vector<unsigned> indices;
    std::vector<gpu38::Instance> instances;
    unsigned poseCount = 0;
    explicit GrassData(unsigned seed);
    void verify(const std::vector<gpu38::World>& poses, float elapsed) const;
};
} // namespace snake
