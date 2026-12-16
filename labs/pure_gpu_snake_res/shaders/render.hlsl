#include "game.h"
#include "font.hlsli"

// The root descriptor table binds the header as t0 and the grid as t1.
StructuredBuffer<Game> game : register(t0);
StructuredBuffer<uint> cells : register(t1);
Texture2D<float4> sprites : register(t2);
Texture2D<float4> materials : register(t3);
Texture2D<float4> canvasArt : register(t4);
Texture2D<float4> controls : register(t5);

// Three vertices with clip-space positions (-1,1), (3,1), (-1,-3).
// Clipping the oversized triangle fills the viewport without a diagonal seam.
float4 Fullscreen(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}

static const float cellSize = CELL_SIZE;
static const float2 boardSize = float2(COLS, ROWS) * cellSize;
static const float2 origin = float2((CANVAS_W - boardSize.x) * 0.5, 128);
static const float3 mint = float3(0.39, 1.00, 0.76);
static const float3 lime = float3(0.81, 1.00, 0.36);
static const float3 cream = float3(0.94, 0.98, 0.91);
static const float3 gold = float3(1.00, 0.78, 0.32);
static const float3 coral = float3(1.00, 0.35, 0.40);
static const float3 muted = float3(0.56, 0.67, 0.73);
static const float3 ink = float3(0.035, 0.061, 0.103);

static const float peakNits = 1000;
static const float paperWhite = 203;
static const float scRGBUnit = 80;
static const float hdrSceneScale = 0.10;
static const float snakeRimScale = 3.00;
// The header and footer use their own gain on top of the scene scale.
static const float uiGain = 2.00;
// SDR follows the HDR reference's display-referred contrast: the scene sits
// lower, while the snake rim keeps its highlight separation.
static const float sdrSceneGain = 0.32;
static const float sdrSceneGamma = 1.08;
static const float sdrRimGain = 0.80;
static const float sdrFoodGain = 0.54;
static const float edibleSkinGain = 0.80;
static const float3 appleColors[6] = {
    float3(1, 1, 1), float3(0.40, 1, 0.16), float3(0.19, 0.61, 1),
    float3(0.76, 0.33, 1), float3(1, 0.56, 0.09), float3(1, 0.16, 0.22)
};

float3 ToLinear(float3 color) {
    return select(color <= 0.04045, color / 12.92, pow((color + 0.055) / 1.055, 2.4));
}

float3 ToSrgb(float3 color) {
    return select(color <= 0.0031308, color * 12.92, 1.055 * pow(color, 1 / 2.4) - 0.055);
}

float4 OutputColor(float3 color, bool isRim = false, bool isFood = false) {
    const float percent = isRim ? 1.0 : (100 + frame.brightnessOffset) / 100.0;
    // HDR colors are pre-scaled by hdrSceneScale, so their calibrated base gain
    // restores the reference white level. SDR uses a separate display-referred
    // calibration to match the HDR reference without its extra headroom.
    if (frame.hdr == HDR_ON) {
        const int base = isRim ? BASE_RIM_PERCENT : BASE_SCENE_PERCENT;
        return float4(color * (percent * base / 100.0), 1);
    }
    float3 linearColor = ToLinear(color);
    if (!isRim && !isFood) linearColor = pow(linearColor, sdrSceneGamma);
    const float gain = isRim ? sdrRimGain : isFood ? sdrFoodGain : sdrSceneGain;
    return float4(ToSrgb(saturate(linearColor * percent * gain)), 1);
}

// Each material gets a white level. Scale all channels together in linear
// light to preserve the palette's hues and the shading within each sprite.
float3 PaletteAtWhite(float3 color, float whiteNits) {
    if (frame.hdr != HDR_ON) return color;
    return ToLinear(color) * (whiteNits / scRGBUnit);
}

// Gain scales linear light in both modes, so a gain of two doubles luminance
// instead of merely lifting the encoded values. The board keeps a gain of one.
float3 Palette(float3 color, float whiteNits = paperWhite, float gain = 1.0) {
    if (frame.hdr != HDR_ON)
        return gain == 1.0 ? color : ToSrgb(saturate(ToLinear(color) * gain));
    return ToLinear(color) * (whiteNits * gain * hdrSceneScale / scRGBUnit);
}

// Chrome materials share one gain. Use this instead of repeating uiGain at
// every header and footer call site.
float ChromeGain() {
    // SDR already uses the full 0..1 range. A linear 2x gain would clip the
    // chrome to white, so the extra brightness only applies where HDR has headroom.
    return frame.hdr == HDR_ON ? uiGain : 1.0;
}

float3 Ui(float3 color, float whiteNits = paperWhite) {
    return Palette(color, whiteNits, ChromeGain());
}

// All sprite rows face right. Rotate local coordinates before sampling so
// reversed axes select matching texel centers even at fullscreen scales.
uint2 Tile(uint row, uint index, float2 local) {
    uint2 texel = min(uint2(saturate(local / cellSize + 0.5) * 64), 63u);
    return uint2(index, row) * 64 + texel;
}

uint Loop(uint count, uint fps) {
    return (frame.timeMs % (count * 1000)) * fps / 1000 % count;
}

float3 Apple(float2 p, float3 bg, bool onBoard, inout bool isFood, uint level = RED) {
    if (any(abs(p) >= cellSize * 0.5)) return bg;
    uint row = onBoard && frame.timeMs % 3000 >= 2250 ? 8 : 7;
    uint2 pos = Tile(row, row == 8 ? Loop(12, 16) : Loop(12, 12), p);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return bg;
    isFood = onBoard;
    // Keep the original stem, leaf and glint on all six varieties.
    if (level != RED && art.r > art.g && art.b > art.g * 0.75) {
        float shade = art.r * 0.76 + art.g * 0.24;
        art.rgb = lerp(appleColors[level] * shade, 1.0, saturate(art.g - 0.32));
    }
    float specular = materials.Load(int3(pos, 0)).b;
    float3 color = onBoard ? Palette(art.rgb, lerp(880, peakNits, specular)) : Ui(art.rgb, 480);
    return lerp(bg, color, art.a);
}

bool Connected(int2 xy, uint age) {
    if (any(xy < 0) || any(xy >= int2(COLS, ROWS))) return false;
    uint other = cells[xy.y * COLS + xy.x];
    uint kind = age & CELL_KIND_MASK, otherKind = other & CELL_KIND_MASK;
    bool samePath = kind == 0 ? otherKind == 0 :
        (otherKind == SKIN_CELL || otherKind == ROTTEN_CELL) &&
        (other & SKIN_ID_MASK) == (age & SKIN_ID_MASK);
    uint mask = kind == 0 ? 0xffffffffu : SKIN_AGE_MASK;
    return other && samePath && abs(int(other & mask) - int(age & mask)) == 1;
}

uint CurrentLinks(uint cell, uint value) {
    int2 xy = int2(cell % COLS, cell / COLS);
    return (uint(Connected(xy + int2(1, 0), value)) << RIGHT) |
           (uint(Connected(xy + int2(0, 1), value)) << DOWN) |
           (uint(Connected(xy - int2(1, 0), value)) << LEFT) |
           (uint(Connected(xy - int2(0, 1), value)) << UP);
}

uint BodyRow(uint links, bool tail, inout float2 local) {
    bool right = (links & (1u << RIGHT)) != 0;
    bool left = (links & (1u << LEFT)) != 0;
    bool down = (links & (1u << DOWN)) != 0;
    if (tail) {
        if (!left && !right) local = local.yx;
        if (!right && !down) local.x = -local.x;
        return 6;
    }
    if (left == right) {
        if (!left) local = local.yx;
        return 4;
    }
    // Prelit turns keep the rim above the snake across mirrors.
    return down ? (left ? 10 : 5) : (left ? 12 : 11);
}

float3 Segment(StructuredBuffer<Game> game, uint cell, uint age, float2 local, float3 bg, inout bool isRim) {
    bool head = cell == game[0].head;
    uint row, index;
    if (head) {
        uint dir = game[0].direction;
        if (dir & 1) local = local.yx;
        if (dir >= LEFT) local.x = -local.x;
        uint sinceEat = frame.timeMs - game[0].eatenMs;
        if (game[0].mode == LOST) {
            row = 3;
            index = min(frame.timeMs - game[0].lostMs, 999u) * 16 / 1000;
        } else if (game[0].eatenCell < CELL_COUNT && sinceEat < 400) {
            row = 2;
            index = sinceEat / 50;
        } else {
            row = game[0].mode == READY ? 0 : 1;
            index = Loop(8, row == 0 ? 8 : 12);
        }
    } else {
        // Only consecutive ages touch, including at a tight U-turn.
        index = (Loop(8, 12) + game[0].length - age) % 8;
        row = BodyRow(CurrentLinks(cell, age), age == 1, local);
    }
    uint2 pos = Tile(row, index, local);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return bg;
    float4 mask = materials.Load(int3(pos, 0));
    float t = float(age) / game[0].length;
    float3 tint = lerp(float3(0.15, 0.87, 1.55), float3(1, 1, 1), t);
    float3 color = saturate(art.rgb * lerp(1.0, tint, mask.a));
    if (mask.r > 0) {
        isRim = true;
        float white = head ? 940 : lerp(680, 800, t);
        return lerp(bg, PaletteAtWhite(color, white * snakeRimScale * mask.r), art.a);
    }
    float white = head ? 500 : lerp(300, 410, t);
    return lerp(bg, Palette(color, lerp(white, 700, max(mask.g, mask.b))), art.a);
}

// Anchor the mottling to board pixels so it crosses joints without crawling.
float ShellNoise(uint2 p, uint seed) {
    uint h = p.x * 0x9e3779b9u ^ p.y * 0x85ebca6bu ^ seed;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    return (h & 255u) / 255.0;
}

// Distance inward from a torn edge. Opposing faces have different notches.
float TornEdge(float2 local, uint broken) {
    float depth = cellSize;
    for (uint dir = 0; dir < 4; ++dir) {
        if (!(broken & (1u << dir))) continue;
        float2 q = dir & 1 ? local.yx : local;
        if (dir >= LEFT) q.x = -q.x;
        uint band = uint((q.y + cellSize * 0.5) / 2);
        float notch = floor(ShellNoise(uint2(band, dir), 27u) * 4);
        depth = min(depth, cellSize * 0.5 - q.x - 3 - notch);
    }
    return depth;
}

float PauseScale() {
    return frame.hdr == HDR_ON ? 0.32 : 0.72;
}

float3 Skin(uint cell, uint value, float2 local, float3 bg, float skinScale) {
    float2 upright = local;
    uint original = (value & SKIN_LINK_MASK) >> LINK_SHIFT;
    uint broken = original & ~CurrentLinks(cell, value);
    uint row = BodyRow(original, countbits(original) == 1, local);
    float depth = broken ? TornEdge(upright, broken) : cellSize;
    if (depth < 0) return bg;
    uint2 pos = Tile(row, 0, local);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return bg;
    float shade = dot(art.rgb, float3(0.25, 0.55, 0.20));
    if ((value & CELL_KIND_MASK) == ROTTEN_CELL) {
        // Use scene exposure just as the pause overlay does.
        float grain = ShellNoise(pos / 4, cell);
        float pearl = saturate(0.22 + 0.76 * shade + 0.12 * (grain - 0.5));
        if (grain < 0.09) pearl *= 0.66;
        if (depth < 2) pearl = 1;
        else if (depth < 4) pearl *= 0.38;
        return Palette(appleColors[WHITE] * pearl, lerp(880, peakNits, step(0.95, pearl)), edibleSkinGain) * skinScale;
    }

    const float3 sulfur = float3(1.0, 0.94, 0.055);
    const float3 tar = float3(0.072, 0.066, 0.085);
    uint2 pixel = uint2((float2(cell % COLS, cell / COLS) + 0.5) * cellSize + upright);
    uint seed = value & SKIN_ID_MASK;
    float speck = ShellNoise(pixel / 2, seed);
    float patch = ShellNoise(pixel / 7, seed) * 0.6 + speck * 0.4;
    float3 color = patch > 0.70 ? sulfur : patch > 0.55 ? float3(0.59, 0.55, 0.12) :
                   patch > 0.32 ? float3(0.33, 0.32, 0.29) : tar;
    color *= 0.46 + 0.60 * shade;
    if (shade < 0.2) color = float3(0.54, 0.50, 0.18);
    if (materials.Load(int3(pos, 0)).r > 0) color = sulfur * (0.38 + 0.48 * speck);

    // Keep the skull upright even on vertical runs and bends.
    if ((value & SKIN_AGE_MASK) % 3 == 2 && row != 6) {
        static const uint skull[9] = {0x07c, 0x0fe, 0x1ff, 0x199, 0x199, 0x1ef, 0x0fe, 0x054, 0x054};
        int2 q = int2(floor(upright / 2 + 4.5));
        if (all(q >= -1) && all(q <= 9)) {
            color = tar;
            if (all(q >= 0) && all(q < 9))
                if (skull[q.y] & (1u << q.x)) color = sulfur;
        }
    }
    if (depth < 2) color = sulfur;
    else if (depth < 4) color = tar;
    return lerp(bg, Palette(color, 420), art.a);
}

// Extend the halo along intact edible links, stopping at bites and solid skin.
float SkinDistanceSquared(int2 xy, uint source, float2 delta) {
    float d2 = dot(delta, delta);
    uint links = (source & SKIN_LINK_MASK) >> LINK_SHIFT;
    for (uint axis = 0; axis < 2; ++axis) {
        uint dir = axis + (delta[axis] < 0 ? 2u : 0u);
        if (!(links & (1u << dir))) continue;
        int2 next = xy;
        next[axis] += delta[axis] < 0 ? -1 : 1;
        if (any(next < 0) || any(next >= int2(COLS, ROWS))) continue;
        uint neighbor = cells[next.y * COLS + next.x];
        if ((neighbor & (CELL_KIND_MASK | SKIN_ID_MASK)) != (source & (CELL_KIND_MASK | SKIN_ID_MASK)) ||
            abs(int(neighbor & SKIN_AGE_MASK) - int(source & SKIN_AGE_MASK)) != 1) continue;
        float2 offset = delta;
        offset[axis] = max(abs(delta[axis]) - cellSize * 0.5, 0);
        d2 = min(d2, dot(offset, offset));
    }
    return d2;
}

float HaloFalloff(float d2) {
    return exp2(-d2 / 960) * (1 - smoothstep(6400, 8100, d2));
}

float3 Board(StructuredBuffer<Game> game, float2 p, float3 bg, float pulse, inout bool isRim, inout bool isFood) {
    uint2 xy = uint2(p / cellSize);
    uint cell = xy.y * COLS + xy.x;
    float2 local = p - (float2(xy) + 0.5) * cellSize;
    // The status overlay already dims the board in all other modes.
    uint mode = game[0].mode;
    float skinScale = mode == PLAYING || mode == READY ? PauseScale() : 1.0;
    // Scale the sampling area with the radius and taper before its boundary.
    float radius = (100 + frame.glowOffset) * 0.01;
    if (radius > 0) {
        float3 glow = 0;
        float nearestSkin = 8100;
        float haloNits = 65 + 85 * pulse;
        int reach = int(ceil(2.5 * radius - 0.5));
        float scale = 1.0 / (radius * radius);
        for (int dy = -reach; dy <= reach; ++dy) {
            for (int dx = -reach; dx <= reach; ++dx) {
                int2 other = int2(xy) + int2(dx, dy);
                if (any(other < 0) || any(other >= int2(COLS, ROWS))) continue;
                uint source = cells[other.y * COLS + other.x];
                uint kind = source & CELL_KIND_MASK;
                if (kind != APPLE_CELL && kind != ROTTEN_CELL) continue;
                float2 toFood = local - float2(dx, dy) * cellSize;
                // A whole shell contributes at most one white halo per pixel.
                if (kind == ROTTEN_CELL)
                    nearestSkin = min(nearestSkin, SkinDistanceSquared(other, source, toFood) * scale);
                else
                    glow += Palette(appleColors[source & 7u], haloNits) * HaloFalloff(dot(toFood, toFood) * scale);
            }
        }
        glow += Palette(appleColors[WHITE], haloNits, edibleSkinGain) * skinScale * HaloFalloff(nearestSkin);
        bg += glow * (frame.hdr == HDR_ON ? 1 : 0.9 + 0.4 * pulse);
    }
    uint value = cells[cell], kind = value & CELL_KIND_MASK;
    if (kind == TREE_CELL) {
        uint center = game[0].treeCenter;
        float2 offset = p - (float2(center % COLS, center / COLS) + 0.5) * cellSize;
        float4 art = sprites.Load(int3(Tile(13, Loop(16, 8), offset / 3), 0));
        return lerp(bg, Palette(art.rgb, 420), art.a);
    }
    if (kind == APPLE_CELL) return Apple(local, bg, true, isFood, value & 7u);
    if (kind == SKIN_CELL || kind == ROTTEN_CELL) bg = Skin(cell, value, local, bg, skinScale);
    else if (value) bg = Segment(game, cell, value, local, bg, isRim);
    uint sinceEat = frame.timeMs - game[0].eatenMs;
    if (cell == game[0].eatenCell && sinceEat < 500) {
        uint2 pos = Tile(9, sinceEat * 24 / 1000, local);
        float4 sparks = sprites.Load(int3(pos, 0));
        if (sparks.a) {
            isRim = false;
            bg = lerp(bg, Palette(sparks.rgb, peakNits), sparks.a);
        }
    }
    return bg;
}

// Coordinates outside a sprite rectangle are transparent.
float4 Control(float2 p, uint2 offset, uint2 size) {
    if (any(p < 0) || any(p >= size)) return 0;
    return controls.Load(int3(offset + uint2(p), 0));
}

static const uint gpuLabel[] = {'G','P','U'};
static const uint titleLabel[] = {'S','N','A','K','E'};
static const uint scoreLabel[] = {'S','C','O','R','E'};
static const uint bestLabel[] = {'B','E','S','T'};
static const uint sceneLabel[] = {'S','C','E','N','E'};
static const uint glowLabel[] = {'A','P','P','L','E',' ','G','L','O','W'};
static const uint volumeLabel[] = {'V','O','L','U','M','E'};
static const uint speedLabel[] = {'S','P','E','E','D'};
static const uint musicLabel[] = {'M','U','S','I','C'};

float3 SliderTrack(float2 p, float3 bg, float3 accent, float thumb) {
    float4 knob = Control(p - float2(round(thumb), 0) + float2(8, 10), uint2(300, 176), uint2(16, 20));
    if (knob.a) return knob.r < 0.5 ? Palette(knob.rgb) : Ui(cream, 280);
    float2 uv = float2((p.x + SLIDER_HALF) * 148 / SLIDER_HALF, p.y + 3);
    float4 track = Control(uv, uint2(0, 176), uint2(296, 13));
    if (track.a) return Ui(p.x < thumb && p.y < 3 ? accent : muted * 0.48, 260);
    return bg;
}

float3 PlaySlider(float2 p, float3 bg, uint kind) {
    bool speed = kind == 1, music = kind == 2;
    p -= float2(speed ? SPEED_SLIDER_X : music ? MUSIC_SLIDER_X : VOLUME_SLIDER_X, SLIDER_Y);
    uint value = music ? DEFAULT_MUSIC_VOLUME + frame.musicOffset : 100 + (speed ? frame.speedOffset : frame.volumeOffset);
    float3 accent = speed ? gold : music ? coral : mint;
    const uint percent[] = {value >= 100 ? '1' : ' ', value >= 10 ? '0' + value / 10 % 10 : ' ',
                            '0' + value % 10, '%'};
    const uint multiplier[] = {'0' + value / 100, '.', '0' + value / 10 % 10, '0' + value % 10, 'X'};
    float2 label = p + float2(SLIDER_HALF, 24);
    if (speed ? Text(label, 2, speedLabel) : music ? Text(label, 2, musicLabel) : Text(label, 2, volumeLabel)) return Ui(muted);
    if (speed ? Text(p - float2(SLIDER_HALF - 60, -24), 2, multiplier) :
                Text(p - float2(SLIDER_HALF - 48, -24), 2, percent)) return Ui(accent, 300);
    float minimum = speed ? SPEED_MIN : VOLUME_MIN, maximum = speed ? SPEED_MAX : VOLUME_MAX;
    float position = music ? MusicSliderPosition(float(value)) : (value - minimum) / (maximum - minimum);
    return SliderTrack(p, bg, accent, SLIDER_HALF * (2 * position - 1));
}

float3 DisplaySlider(float2 p, float3 bg, bool glow) {
    p -= float2(glow ? GLOW_SLIDER_X : SCENE_SLIDER_X, SLIDER_Y);
    float3 accent = glow ? gold : mint;
    uint value = 100 + (glow ? frame.glowOffset : frame.brightnessOffset);
    const uint percent[] = {value >= 1000 ? '1' : ' ', value >= 100 ? '0' + value / 100 % 10 : ' ',
                            value >= 10 ? '0' + value / 10 % 10 : ' ', '0' + value % 10, '%'};
    float2 label = p + float2(SLIDER_HALF, 24);
    if (glow ? Text(label, 2, glowLabel) : Text(label, 2, sceneLabel)) return Ui(muted);
    if (Text(p + float2(58 - SLIDER_HALF, 24), 2, percent)) return Ui(accent, 300);

    return SliderTrack(p, bg, accent, SLIDER_HALF * (glow ? (float(value) - 100) / 100 : log10(value / 100.0)));
}

float3 Header(StructuredBuffer<Game> game, float2 p, float3 bg) {
    bool ignoredFood = false;
    if (p.y >= SLIDER_Y - 24) {
        if (abs(p.x - SCENE_SLIDER_X) < SLIDER_HALF + 10) return DisplaySlider(p, bg, false);
        if (abs(p.x - GLOW_SLIDER_X) < SLIDER_HALF + 10) return DisplaySlider(p, bg, true);
        if (abs(p.x - VOLUME_SLIDER_X) < SLIDER_HALF + 10) return PlaySlider(p, bg, 0);
        if (abs(p.x - MUSIC_SLIDER_X) < SLIDER_HALF + 10) return PlaySlider(p, bg, 2);
        if (abs(p.x - SPEED_SLIDER_X) < SLIDER_HALF + 10) return PlaySlider(p, bg, 1);
        return bg;
    }
    if (Text(p - float2(108, 21), 4, gpuLabel)) return Ui(mint, 300);
    if (Text(p - float2(190, 21), 4, titleLabel)) return Ui(cream);
    const uint lengthLabel[] = {'L','E','N','G','T','H'};
    const uint applesLabel[] = {'A','P','P','L','E','S'};
    const uint bonusLabel[] = {'B','O','N','U','S'};
    if (Text(p - float2(396, 15), 2, lengthLabel) || Text(p - float2(556, 15), 2, applesLabel) ||
        Text(p - float2(716, 15), 2, bonusLabel)) return Ui(muted);
    uint length = game[0].length, apples = game[0].appleCount;
    uint goal = ShedLength(game[0].shedCount);
    const uint lengthInfo[] = {'0' + length / 10 % 10,
        '0' + length % 10, '/', '0' + goal / 10 % 10, '0' + goal % 10};
    const uint longInfo[] = {length >= 100 ? '0' + length / 100 : ' ', '0' + length / 10 % 10,
        '0' + length % 10, '/', '0' + goal / 100, '0' + goal / 10 % 10, '0' + goal % 10};
    const uint appleInfo[] = {'0' + apples / 100 % 10, '0' + apples / 10 % 10, '0' + apples % 10};
    const uint bonusInfo[] = {'0' + game[0].whiteEaten % 3, '/', '3'};
    if (goal >= 100 ? Text(p - float2(396, 37), 3, longInfo) : Text(p - float2(396, 37), 3, lengthInfo)) return Ui(mint);
    if (Text(p - float2(556, 37), 3, appleInfo)) return Ui(coral);
    if (Text(p - float2(716, 37), 3, bonusInfo)) return Ui(gold);
    if (Text(p - float2(944, 9), 2, scoreLabel)) return Ui(muted);
    if (Text(p - float2(1160, 9), 2, bestLabel)) return Ui(muted);
    if (Number(p - float2(944, 31), game[0].score)) return Ui(cream, 250);
    if (Number(p - float2(1160, 31), game[0].best)) return Ui(gold, 380);

    return Apple(p - float2(908, 34), bg, false, ignoredFood);
}

static const uint onLabel[] = {'O','N'};
static const uint offLabel[] = {'O','F','F'};
static const uint unavailableLabel[] = {'N','/','A'};

float3 Footer(float2 p, float3 bg) {
    // Paint over the original fixed keycaps on the canvas.
    if (p.y < 710) return bg;
    bg = Ui(float3(0.026, 0.049, 0.077));
    uint hit = FooterHit(int(p.x), int(p.y));
    if (!hit) {
        const uint fpsLabel[] = {'F','P','S'};
        if (Text(p - float2(1140, 724), 2, fpsLabel)) return Ui(muted);
        uint fps = min(frame.fps, 9999u);
        const uint digits[] = {fps >= 1000 ? '0' + fps / 1000 : ' ', fps >= 100 ? '0' + fps / 100 % 10 : ' ',
                               fps >= 10 ? '0' + fps / 10 % 10 : ' ', '0' + fps % 10};
        if (Text(p - float2(1190, 724), 2, digits)) return Ui(mint);
        float2 status = p - float2(888, 766);
        const uint saveError[] = {'S','A','V','E',' ','F','A','I','L','E','D'};
        const uint copied[] = {'C','O','P','I','E','D'};
        const uint failed[] = {'C','O','P','Y',' ','F','A','I','L','E','D'};
        const uint png[] = {'P','N','G',' ','S','A','V','E','D'};
        const uint jxr[] = {'J','X','R',' ','S','A','V','E','D'};
        if (frame.saveError || (frame.captureStatus & SAVE_FAILED)) {
            if (Text(status, 2, saveError)) return Ui(coral);
        } else if (frame.captureStatus) {
            if ((frame.captureStatus & COPY_FAILED) && Text(status, 2, failed)) return Ui(coral);
            if ((frame.captureStatus & COPY_OK) && Text(status, 2, copied)) return Ui(mint);
            if (!(frame.captureStatus & COPY_FAILED) && (frame.captureStatus & PNG_SAVED) && Text(status - float2(94, 0), 2, png)) return Ui(mint);
            if (!(frame.captureStatus & COPY_FAILED) && (frame.captureStatus & JXR_SAVED) && Text(status - float2(94, 0), 2, jxr)) return Ui(mint);
        }
        return bg;
    }
    uint i = hit - 1;
    float2 q = p - float2(KEY_X[i], FooterTop(i));
    bool hot = frame.hover == hit;
    float width = i == 5 ? 122 : i == 8 ? 74 : i == 13 ? 50 : 28;
    if (hot) bg = Ui(float3(0.07, 0.27, 0.29), 280);
    if (q.x < width && q.y >= 2 && q.y < 32) {
        float edge = min(min(q.x, width - q.x), min(q.y - 2, 32 - q.y));
        if (edge < 1.5) return Ui(hot ? mint : muted * 0.76);
        bg = Ui(hot ? float3(0.12, 0.43, 0.40) : float3(0.08, 0.14, 0.19));
        const uint letters[] = {'A','W','S','D','C',' ','M','P',' ','R','F','V','H',' '};
        const uint back[] = {'B','A','C','K','S','P','A','C','E'};
        const uint space[] = {'S','P','A','C','E'};
        const uint esc[] = {'E','S','C'};
        float2 k = q - float2(8, 10);
        if (i == 5 ? Text(k, 2, back) : i == 8 ? Text(k, 2, space) : i == 13 ? Text(k, 2, esc) :
            (all(k >= 0) && k.x < 12 && k.y < 14 && Glyph(letters[i], uint2(k / 2)))) return Ui(cream);
        return bg;
    }
    float2 label = q - float2(width + 8, 10);
    if (i < 4) {
        float2 d = label - float2(9, 7);
        if (i == 1 || i == 2) d = d.yx;
        if (i == 0 || i == 1) d.x = -d.x;
        if ((abs(d.y) < 1.5 && abs(d.x) < 8) ||
            (d.x >= 0 && abs(abs(d.y) + d.x - 7) < 2)) return Ui(hot ? cream : mint);
        return bg;
    }
    const uint safe[] = {'S','A','F','E'};
    const uint undo[] = {'U','N','D','O'};
    const uint sound[] = {'S','O','U','N','D'};
    const uint shot[] = {'S','H','O','T'};
    const uint pause[] = {'P','A','U','S','E'};
    const uint start[] = {'S','T','A','R','T'};
    const uint retry[] = {'R','E','T','R','Y'};
    const uint resume[] = {'R','E','S','U','M','E'};
    const uint reset[] = {'R','E','S','E','T'};
    const uint full[] = {'F','U','L','L','S','C','R','E','E','N'};
    const uint window[] = {'W','I','N','D','O','W','E','D'};
    const uint vsync[] = {'V','S','Y','N','C'};
    const uint hdr[] = {'H','D','R'};
    const uint exitLabel[] = {'E','X','I','T'};
    uint mode = game[0].mode;
    bool visible = i == 4 ? Text(label, 2, safe) : i == 5 ? Text(label, 2, undo) :
        i == 6 ? Text(label, 2, sound) : i == 7 ? Text(label, 2, shot) :
        i == 8 ? (mode == PLAYING ? Text(label, 2, pause) : mode == READY ? Text(label, 2, start) :
                  mode == PAUSED ? Text(label, 2, resume) : Text(label, 2, retry)) :
        i == 9 ? Text(label, 2, reset) : i == 10 ? (frame.fullscreenWidth ? Text(label, 2, window) : Text(label, 2, full)) :
        i == 11 ? Text(label, 2, vsync) : i == 12 ? Text(label, 2, hdr) : Text(label, 2, exitLabel);
    if (visible) return Ui(hot ? cream : muted);
    if (i == 5) {
        uint n = game[0].undoCount;
        const uint count[] = {'0' + n / 1000, '0' + n / 100 % 10, '0' + n / 10 % 10, '0' + n % 10};
        if (Text(label - float2(64, 0), 2, count)) return Ui(n ? mint : muted);
    }
    if (i == 4 || i == 6 || i == 11 || i == 12) {
        bool enabled = i == 4 ? game[0].safety != 0 : i == 6 ? !frame.soundOff :
                       i == 11 ? !frame.vsyncOff : frame.hdr == HDR_ON;
        label.x -= i == 4 ? 60 : i == 12 ? 48 : 72;
        if (i == 12 && frame.hdr == HDR_UNAVAILABLE) {
            if (Text(label, 2, unavailableLabel)) return Ui(muted);
        } else if (enabled ? Text(label, 2, onLabel) : Text(label, 2, offLabel)) return Ui(enabled ? mint : gold);
    }
    return bg;
}

static const uint startLabel[] = {'S','P','A','C','E',' ','T','O',' ','S','T','A','R','T'};
static const uint pausedLabel[] = {'P','A','U','S','E','D'};
static const uint lostLabel[] = {'G','A','M','E',' ','O','V','E','R'};
static const uint wonLabel[] = {'Y','O','U',' ','W','I','N'};
static const uint resumeLabel[] = {'S','P','A','C','E',' ','T','O',' ','R','E','S','U','M','E'};
static const uint retryLabel[] = {'S','P','A','C','E',' ','T','O',' ','R','E','T','R','Y'};

float3 Overlay(float2 p, uint mode, uint head, float pulse, float3 board, inout bool isRim, inout bool isFood) {
    if (mode == READY) {
        p.y -= 155;
        if (Text(p + float2(110, 10), 3, startLabel)) {
            isRim = false;
            isFood = false;
            return Palette(cream);
        }
        // A pulsing play glyph marks the start prompt.
        if (Control(p + float2(140, 12), uint2(320, 176), uint2(18, 24)).a) {
            isRim = false;
            isFood = false;
            return Palette(lerp(mint, lime, pulse), 340 + 160 * pulse);
        }
        return board;
    }

    // Put the status panel across the board from the head. A player can
    // still see the collision or plan the next turn while paused.
    p.y -= head / COLS < ROWS / 2 ? 153 : -153;
    float3 accent = mode == LOST ? coral : mode == WON ? gold : mint;
    float4 panel = Control(p + float2(208, 86), 0, uint2(416, 172));
    if (!panel.a) {
        isRim = false;
        isFood = false;
        return board * PauseScale();
    }
    isRim = false;
    isFood = false;
    float whiteNits = mode == LOST ? 700 : mode == WON ? 500 : 320;
    if (panel.r > 0.5) return Palette(accent * 0.8, whiteNits);
    if (mode == PAUSED && Text(p + float2(105, 48), 6, pausedLabel)) return Palette(accent, whiteNits);
    if (mode == LOST && Text(p + float2(159, 48), 6, lostLabel)) return Palette(accent, whiteNits);
    if (mode == WON && Text(p + float2(123, 48), 6, wonLabel)) return Palette(accent, whiteNits);
    if (mode == PAUSED ? Text(p - float2(-89, 27), 2, resumeLabel)
                       : Text(p - float2(-83, 27), 2, retryLabel)) return Palette(cream);
    return Palette(panel.rgb);
}

bool ScoreText(float2 p, uint points) {
    // The embedded font has digits but no plus sign.
    if (p.x < 18) {
        float2 d = abs(p - float2(7.5, 10.5));
        return max(d.x, d.y) < 7.5 && min(d.x, d.y) < 1.5;
    }
    const uint digits[] = {'0' + points / 10, '0' + points % 10};
    return Text(p - float2(points < 10 ? 0 : 18, 0), 3, digits);
}

float4 ScoreEffects(float2 p, float3 bg, bool isRim, bool isFood) {
    uint cursor = game[0].popupCursor;
    [loop] for (uint i = 0; i < min(cursor, POPUP_COUNT); ++i) {
        ScorePopup pop = game[0].popups[(cursor - 1 - i) % POPUP_COUNT];
        uint age = frame.timeMs - pop.timeMs;
        if (age >= POPUP_MS) break;
        float t = float(age) / POPUP_MS;
        uint points = 1u << pop.level;
        float2 center = (float2(pop.cell % COLS, pop.cell / COLS) + 0.5) * cellSize;
        float width = points < 10 ? 33 : 51;
        float2 start = float2(clamp(center.x - width * 0.5, 2, boardSize.x - width - 2),
                              max(center.y - 23, 13));
        start.y -= min(60, start.y - 2) * t * (2 - t);
        float2 q = p - round(start);
        if (any(q < -2) || any(q >= float2(width + 2, 23))) continue;
        bool fill = ScoreText(q, points);
        bool border = ScoreText(q + float2(2, 0), points) || ScoreText(q - float2(2, 0), points) ||
                      ScoreText(q + float2(0, 2), points) || ScoreText(q - float2(0, 2), points);
        if (fill || border) {
            float alpha = 1 - smoothstep(0.18, 1.0, t);
            float3 inkColor = fill ? Palette(appleColors[pop.level], 960) : Palette(ink, 40);
            // Blend after exposure to avoid changing the underlying snake rim.
            return lerp(OutputColor(bg, isRim, isFood), OutputColor(inkColor, false, true), alpha);
        }
    }
    return OutputColor(bg, isRim, isFood);
}

float4 DrawGame(float4 position : SV_Position) : SV_Target {
    // The transition in Gpu::submit makes the header and grid writes visible.
    float2 p = position.xy;
    if (frame.fullscreenWidth) {
        // Fit the logical canvas to the monitor without stretching the cells.
        float2 screen = float2(frame.fullscreenWidth, frame.fullscreenHeight);
        float2 canvas = float2(CANVAS_W, CANVAS_H);
        float scale = min(screen.x / canvas.x, screen.y / canvas.y);
        p = (p - screen * 0.5) / scale + canvas * 0.5;
        if (any(p < 0) || any(p >= canvas)) return OutputColor(Palette(ink));
    }
    float2 center = p - origin - boardSize * 0.5;
    float pulse = 0.5 + 0.5 * sin((frame.timeMs % 2000) * 0.003141593);
    bool isRim = false;
    bool isFood = false;
    float3 art = canvasArt.Load(int3(uint2(p), 0)).rgb;
    float3 color;
    if (all(abs(center) < boardSize * 0.5)) {
        color = Board(game, p - origin, Palette(art, 160), pulse, isRim, isFood);
        uint mode = game[0].mode;
        if (mode == PLAYING && game[0].popupCursor)
            return ScoreEffects(p - origin, color, isRim, isFood);
        if (mode != PLAYING) color = Overlay(center, mode, game[0].head, pulse, color, isRim, isFood);
    } else {
        color = Ui(art);
        if (p.y < origin.y) color = Header(game, p, color);
        else if (p.y >= origin.y + boardSize.y) color = Footer(p, color);
    }
    return OutputColor(color, isRim, isFood);
}
