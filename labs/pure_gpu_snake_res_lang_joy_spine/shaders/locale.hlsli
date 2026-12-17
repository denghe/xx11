#include "labels.h"

Texture2D<float> atlas : register(t7);

uint Lookup(uint x, uint row) {
    return uint(round(atlas.Load(int3(x, row, 0)) * 255));
}



// Average a 4x4 grid over the output pixel. Keep glyph IDs and offsets unfiltered.
float TileAlpha(uint slot, float2 local, float unitsPerPixel) {
    float2 tile = float2(slot % ATLAS_COLS, slot / ATLAS_COLS) * TILE_PX;
    float canvasScale = frame.fullscreenWidth ?
        min(float(frame.fullscreenWidth) / CANVAS_W, float(frame.fullscreenHeight) / CANVAS_H) : 1;
    float spacing = unitsPerPixel * GLYPH_SCALE / (4 * canvasScale);
    float alpha = 0;
    [unroll] for (int y = 0; y < 4; ++y) {
        [unroll] for (int x = 0; x < 4; ++x) {
            float2 uv = local * GLYPH_SCALE + (float2(x, y) - 1.5) * spacing;
            uv = (tile + clamp(uv, 0.5, TILE_PX - 0.5)) / float2(ATLAS_WIDTH, ATLAS_HEIGHT);
            alpha += atlas.SampleLevel(glyphSampler, uv, 0);
        }
    }
    return alpha / 16;
}

float AsciiAlpha(uint ch, float2 local, float unitsPerPixel) {
    return TileAlpha(Lookup(ch, ASCII_ROW), local + float2(11, 20), unitsPerPixel);
}

template<int N>
float DynamicText(float2 p, float em, const uint letters[N]) {
    float2 pos = p * (32 / em);
    if (pos.x < 0 || pos.x >= N * 18 || abs(pos.y) >= 20) return 0;
    uint i = uint(pos.x / 18);
    return AsciiAlpha(letters[i], pos - float2(i * 18, 0), 32 / em);
}

float Number(float2 p, uint value) {
    if (p.x < 0 || p.x >= 80 || abs(p.y) >= 24) return 0;
    uint digits = 3, divisor = 100;
    while (value / divisor >= 10) {
        ++digits;
        divisor *= 10;
    }
    float scale = min(1.125, 80.0 / (digits * 18));
    float2 pos = p / scale;
    if (pos.x >= digits * 18 || abs(pos.y) >= 20) return 0;
    uint index = uint(pos.x / 18);
    for (uint i = 0; i < index; ++i) divisor /= 10;
    return AsciiAlpha('0' + value / divisor % 10, pos - float2(index * 18, 0), 1 / scale);
}

float CaptionWidth(uint id, float em) {
    uint row = LOOKUP_Y + 2 * id + frame.language;
    return (Lookup(0, row) + 256 * Lookup(1, row)) * (em / 32);
}

// The origin is the left edge or center of the line at its vertical midpoint.
float Caption(float2 p, uint id, float em, float maxWidth, bool centered = false) {
    if (abs(p.y) > em * 0.625 || abs(p.x) >= maxWidth || (!centered && p.x < 0)) return 0;
    uint row = LOOKUP_Y + 2 * id + frame.language;
    float width = Lookup(0, row) + 256 * Lookup(1, row);
    float scale = min(em / 32, maxWidth / width);
    float2 pos = p / scale + float2(centered ? width * 0.5 : 0, TILE_UNITS * 0.5);
    if (pos.x < 0 || pos.x >= width || pos.y < 1 || pos.y >= TILE_UNITS - 1) return 0;
    uint column = 2 + 2 * uint(pos.x);
    uint slot = Lookup(column, row);
    float x = 0.5 * Lookup(column + 1, row) + frac(pos.x);
    return TileAlpha(slot, float2(x, pos.y), 1 / scale);
}

float Star(float2 p, float angle, float radius) {
    float a = abs(frac((atan2(p.x, -p.y) - angle) * 0.795775 + 0.5) - 0.5) * 1.256637;
    return saturate(0.5 + radius * (0.309017 - length(p) * cos(1.256637 - a)));
}

float3 Flag(float2 p, uint hit, float3 bg) {
    bool cn = hit == FLAG_CN;
    float2 q = p - float2(cn ? CN_X : US_X, FLAG_Y);
    bool selected = frame.language == (cn ? LANG_ZH : LANG_EN);
    bool hover = frame.hover == hit;
    float2 size = float2(FLAG_HALF_W, FLAG_HALF_H);
    float edge = max(abs(q.x) - size.x, abs(q.y) - size.y);
    if (edge >= 0) {
        if (edge > 4 || (!selected && !hover)) return bg;
        if (edge < 2) return Ui(ink);
        return Ui(hover ? cream : mint);
    }
    float2 uv = (q + size) / (2 * size);
    float3 color;
    if (cn) {
        float2 xy = uv * float2(30, 20);
        float stars = Star((xy - float2(5, 5)) / 3, 0, 8);
        const float2 small[] = {float2(10, 2), float2(12, 4), float2(12, 7), float2(10, 9)};
        for (int i = 0; i < 4; ++i) {
            float2 d = float2(5, 5) - small[i];
            stars = max(stars, Star(xy - small[i], atan2(d.x, -d.y), 3));
        }
        color = lerp(float3(1, 0.12, 0.10), float3(1, 0.94, 0.10), stars);
    } else {
        color = (uint(uv.y * 13) & 1) ? 1 : float3(0.86, 0.14, 0.23);
        if (uv.x < 0.42 && uv.y < 7.0 / 13) {
            float2 grid = uv * float2(6 / 0.42, 9 * 13.0 / 7);
            if (uint(grid.y) & 1) grid.x += 0.5;
            float dotMask = grid.x < 6 ? saturate(1.4 - length(frac(grid) - 0.5) * 4.0) : 0;
            color = lerp(float3(0.12, 0.23, 0.55), 1, dotMask);
        }
    }
    return Ui(color * (hover ? 1.18 : selected ? 1 : 0.82), 310);
}
