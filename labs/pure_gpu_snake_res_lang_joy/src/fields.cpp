#include "game.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace snake {
namespace {
constexpr int side = CELL_SIZE;

// Inverse of the shader's compressed coordinates. Keep native cell resolution
// around every edge, with three-pixel spacing only beyond the first 32 pixels.
float coordinate(int i) {
    float x = i + 0.5f - FIELD_TILE * 0.5f;
    return std::clamp(x, -32.f, 32.f) * -2.f + 3.f * x;
}

void bake(const unsigned char* sprites, unsigned char* pixels, uint pitch, uint slot,
          uint row, uint frame, uint direction = RIGHT, uint broken = 0) {
    bool mask[side][side]{};
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            int u = x, v = y;
            if (direction & 1) std::swap(u, v);
            if (direction >= LEFT) u = side - 1 - u;
            uint tx = frame * 64 + (2 * u + 1) * 32 / side;
            uint ty = row * 64 + (2 * v + 1) * 32 / side;
            bool inside = sprites[4 * (ty * 1024 + tx) + 3] != 0;
            for (uint dir = 0; dir < 4; ++dir) {
                if (!(broken & (1u << dir))) continue;
                int along = dir & 1 ? y : x;
                int band = (dir & 1 ? x : y) / 2;
                int notch = ShellHash(band, dir, 27) * 4 / 255;
                if ((dir >= LEFT ? along : side - 1 - along) < 3 + notch) inside = false;
            }
            mask[y][x] = inside;
        }
    }

    // Separable Euclidean distance to the opposite mask. Include the empty
    // border so a completely filled row still has a finite interior distance.
    float horizontal[2][side + 2][FIELD_TILE];
    for (int y = -1; y <= side; ++y) {
        for (uint i = 0; i < FIELD_TILE; ++i) {
            float x = coordinate(i) + (side - 1) * 0.5f;
            float best[2] = {1e6f, 1e6f};
            for (int j = -1; j <= side; ++j) {
                bool solid = y >= 0 && y < side && j >= 0 && j < side && mask[y][j];
                best[solid] = std::min(best[solid], (x - j) * (x - j));
            }
            for (int k = 0; k < 2; ++k) horizontal[k][y + 1][i] = best[k];
        }
    }
    for (uint j = 0; j < FIELD_TILE; ++j) {
        float y = coordinate(j) + (side - 1) * 0.5f;
        auto* dst = reinterpret_cast<std::uint16_t*>(pixels + (slot / FIELD_COLS * FIELD_TILE + j) * pitch)
                  + slot % FIELD_COLS * FIELD_TILE;
        float best[FIELD_TILE];
        std::fill_n(best, FIELD_TILE, 1e6f);
        for (int k = -1; k <= side; ++k) {
            float dy = (y - k) * (y - k);
            for (uint i = 0; i < FIELD_TILE; ++i)
                best[i] = std::min(best[i], horizontal[1][k + 1][i] + dy);
        }
        for (uint i = 0; i < FIELD_TILE; ++i) {
            float d = std::sqrt(best[i]) - 0.5f;
            if (best[i] == 0) {
                float outside = 1e6f;
                for (int k = -1; k <= side; ++k)
                    outside = std::min(outside, horizontal[0][k + 1][i] + (y - k) * (y - k));
                d = 0.5f - std::sqrt(outside);
            }
            dst[i] = static_cast<std::uint16_t>(std::clamp((d + 20) * 256, 0.f, 65535.f));
        }
    }
}
} // namespace

void buildFields(const unsigned char* sprites, unsigned char* pixels, uint pitch) {
    for (uint i = 0; i < FIELD_TAIL; ++i)
        bake(sprites, pixels, pitch, i, std::min(i / 8, 3u), i < 24 ? i % 8 : i - 24);
    for (uint i = 0; i < 8; ++i) bake(sprites, pixels, pitch, FIELD_TAIL + i, 6, i);
    constexpr uint rows[] = {4, 5, 10, 11, 12};
    for (uint i = 0; i < 5; ++i) bake(sprites, pixels, pitch, FIELD_BODY + i, rows[i], 0);
    for (uint i = 0; i < 24; ++i) bake(sprites, pixels, pitch, FIELD_APPLE + i, 7 + i / 12, i % 12);
    for (uint links = 0; links < 16; ++links) {
        if (std::popcount(links) > 2) continue;
        uint row = 4, dir = RIGHT;
        if (std::has_single_bit(links)) {
            row = 6;
            dir = std::countr_zero(links);
        } else if (links == 0 || links == 10) dir = DOWN;
        else if (links != 5) row = links == 3 ? 5 : links == 6 ? 10 : links == 9 ? 11 : 12;
        for (uint broken = 0; broken <= links; ++broken)
            if (!(broken & ~links)) bake(sprites, pixels, pitch, SkinField(links, broken), row, 0, dir, broken);
    }
}
} // namespace snake
