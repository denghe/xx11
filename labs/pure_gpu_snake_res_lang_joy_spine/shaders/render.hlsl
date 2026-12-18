#include "game.h"
#include "font.hlsli"

// The root descriptor table binds the header as t0 and the grid as t1.
StructuredBuffer<Game> game : register(t0);
StructuredBuffer<uint> cells : register(t1);
Texture2D<float4> sprites : register(t2);
Texture2D<float4> materials : register(t3);
Texture2D<float4> canvasArt : register(t4);
Texture2D<float4> controls : register(t5);
Texture2D<float> fields : register(t8);
Texture2D<float4> grassLayer : register(t9);
Texture2D<float> grassDepth : register(t10);
SamplerState glyphSampler : register(s0);

// Three vertices with clip-space positions (-1,1), (3,1), (-1,-3).
// Clipping the oversized triangle fills the viewport without a diagonal seam.
float4 Fullscreen(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}

static const float cellSize = CELL_SIZE;
static const float2 boardSize = float2(COLS, ROWS) * cellSize;
static const float2 origin = float2(BOARD_X, BOARD_Y);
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
static const float edibleSkinGain = 1.0;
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

// Premultiplied color and coverage, composited over a background with Over().
float4 ApplePaint(float2 p, bool onBoard, inout bool isFood, uint level = RED) {
    if (any(abs(p) >= cellSize * 0.5)) return 0;
    uint fruit = onBoard ? AppleFrame() : Loop(12, 12);
    uint2 pos = Tile(7 + fruit / 12, fruit % 12, p);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return 0;
    isFood = onBoard;
    // Keep the original stem, leaf and glint on all six varieties.
    if (level != RED && art.r > art.g && art.b > art.g * 0.75) {
        float shade = art.r * 0.76 + art.g * 0.24;
        art.rgb = lerp(appleColors[level] * shade, 1.0, saturate(art.g - 0.32));
    }
    float specular = materials.Load(int3(pos, 0)).b;
    float fruitGain = frame.hdr == HDR_ON ? 1.6 : 1.0;
    float3 color = onBoard ? Palette(art.rgb, lerp(880, peakNits, specular), fruitGain) : Ui(art.rgb, 480);
    return float4(color * art.a, art.a);
}

float3 Over(float3 base, float4 paint) {
    return base * (1 - paint.a) + paint.rgb;
}

float3 Apple(float2 p, float3 bg, bool onBoard, inout bool isFood, uint level = RED) {
    return Over(bg, ApplePaint(p, onBoard, isFood, level));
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

// Every meal after a shed adds one segment and one score popup. The triggering
// popup stays in the ring for longer than the sweep even at maximum speed.
uint EvolutionAge() {
    uint growth = game[0].length - INITIAL_LENGTH;
    uint cursor = game[0].popupCursor;
    if (!game[0].shedCount || growth >= POPUP_COUNT || cursor <= growth) return EVOLUTION_MS;
    return min(frame.timeMs - game[0].popups[(cursor - growth - 1) % POPUP_COUNT].timeMs, EVOLUTION_MS);
}

float3 LevelInk(uint level, float x) {
    return level >= 10 ? Prism(PrismPhase(game[0].length) + x / 114) : appleColors[min(level - 1, RED)];
}

float3 CrystalPaint(uint level, float3 art, bool head, bool rim, float phase, float t) {
    float3 spectrum = Prism(phase);
    float3 silver = float3(0.89, 0.96, 1);
    float3 ruby = float3(1, 0.095, 0.21) * lerp(0.80, 1.0, t);
    float band = smoothstep(0.10, 0.82, cos(6.2831853 * (2 * phase - float(frame.flowPhase) / FLOW_PERIOD)));
    float blend = level >= 10 ? 1 : level == 9 ? 0.82 * band : 0;
    float3 base = lerp(ruby, spectrum, blend);
    if (rim) return lerp(silver, base, level >= 9 ? 0.28 : 0.12);
    if (head && level >= 10) base = lerp(spectrum, silver, 0.72);
    if (!head && art.r > 0.80) {
        float3 facet = level == 7 ? silver : lerp(Prism(phase + 0.18), silver, 0.24);
        return lerp(facet, silver, 0.30 * band);
    }
    if (!head && art.r > 0.34 && art.g < 0.75) {
        // Silver bevel below the upper facet of the diamond.
        return lerp(base, silver, 0.58);
    }
    float3 paint = base * art.g;
    if (art.g > 0.99) paint = lerp(paint, silver, 0.22);
    return paint;
}

float3 SnakePaint(uint level, float3 art, bool head, bool rim, float t, float path, float phase) {
    if (level >= 7) return CrystalPaint(level, art, head, rim, phase, t);
    uint tier = min(level - 1, RED);
    float3 base = appleColors[tier];
    float3 accent = lerp(base, 1, 0.56);
    if (tier == WHITE) {
        base = lerp(float3(0.53, 0.87, 0.95), float3(1, 1, 1), t);
        accent = float3(0.86, 1, 1);
    } else if (tier == GREEN) {
        base = lerp(float3(0.05, 0.69, 0.48), base, t);
    } else if (tier == BLUE) {
        accent = float3(0.48, 0.96, 1);
    } else if (tier == PURPLE) {
        accent = float3(1, 0.57, 0.97);
    } else if (tier == ORANGE) {
        base = lerp(float3(0.94, 0.26, 0.05), base, t);
        accent = gold;
    } else {
        base *= lerp(0.78, 1, t);
        accent = float3(1, 0.40, 0.46);
    }
    if (rim) return lerp(accent, 1, 0.52);

    // The atlas uses distinct green shades for the raised diamond and its bevel.
    float shade = art.g;
    bool scale = !head && art.r > 0.80;
    float3 paint = scale ? accent : base;
    if (level >= 5) {
        float wave = pow(saturate(0.5 + 0.5 * cos(6.2831853 * (path / 8 - (frame.timeMs % 1600) / 1600.0))), 4);
        paint = lerp(paint, accent, wave * (level == 5 ? 0.26 : 0.36));
    }
    return saturate(paint * shade);
}

// Interpolate age along the path, including the two perpendicular arms of a turn.
float PathPosition(uint cell, uint age, float2 local) {
    int2 xy = int2(cell % COLS, cell / COLS);
    float position = age;
    for (uint axis = 0; axis < 2; ++axis) {
        int2 neighbor = xy;
        neighbor[axis] += local[axis] < 0 ? -1 : 1;
        if (any(neighbor < 0) || any(neighbor >= int2(COLS, ROWS))) continue;
        uint other = cells[neighbor.y * COLS + neighbor.x];
        if (other && other <= CELL_COUNT && abs(int(other) - int(age)) == 1)
            position += (int(other) - int(age)) * abs(local[axis]) / cellSize;
    }
    return position;
}

float4 SegmentPaint(StructuredBuffer<Game> game, uint cell, uint age, float2 local, inout bool isRim, float3 foodLight) {
    uint count = game[0].length;
    float2 upright = local;
    bool head = cell == game[0].head;
    uint row, index;
    if (head) {
        uint dir = game[0].direction;
        if (dir & 1) local = local.yx;
        if (dir >= LEFT) local.x = -local.x;
        uint headFrame = HeadFrame(game[0].mode, game[0].eatenCell, game[0].eatenMs, game[0].lostMs);
        row = min(headFrame / 8, 3u);
        index = headFrame - 8 * row;
    } else {
        // Only consecutive ages touch, including at a tight U-turn.
        index = (Loop(8, 12) + count - age) % 8;
        row = BodyRow(CurrentLinks(cell, age), age == 1, local);
    }
    uint2 pos = Tile(row, index, local);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return 0;
    float4 mask = materials.Load(int3(pos, 0));
    float t = float(age) / count;
    // The stage, not the level, selects the skin, so a new stage is a new look.
    uint level = PaintLevel(game[0].stage);
    uint elapsed = EvolutionAge();
    float path = level >= 5 || elapsed < EVOLUTION_MS ? PathPosition(cell, age, upright) : age;
    float phase = PrismPhase(path);
    float3 color = art.rgb;
    float flash = 0;
    if (mask.a > 0 || mask.r > 0) {
        color = SnakePaint(level, art.rgb, head, mask.r > 0, t, path, phase);
        if (elapsed < EVOLUTION_MS) {
            float front = 1.24 * elapsed / EVOLUTION_MS - 0.12;
            float distance = front - (path - 1.0) / (count - 1.0);
            float3 prior = SnakePaint(level - 1, art.rgb, head, mask.r > 0, t, path, phase);
            color = lerp(prior, color, smoothstep(-0.06, 0.06, distance));
            flash = 1 - smoothstep(0, 0.12, abs(distance));
            color = lerp(color, cream, flash * 0.88);
        }
    }
    if (level >= 7) {
        float reveal = elapsed == EVOLUTION_MS ? 1 : smoothstep(0, 0.12,
            1.24 * elapsed / EVOLUTION_MS - (path - 1) / (count - 1.0));
        if (head && level >= 10) {
            // Local coordinates already follow the head through every turn.
            float2 gem = local + float2(5, 0);
            float d = abs(gem.x) + 1.2 * abs(gem.y);
            if (d < 5) {
                float3 jewel = d > 3.6 ? cream : Prism(phase + gem.x * 0.05);
                color = lerp(color, gem.y < 0 ? lerp(jewel, 1, 0.28) : jewel, reveal);
                flash = max(flash, reveal);
            }
        } else if (!head && age > 1) {
            float2 facet = row == 4 ? float2(16, 16) :
                float2(row == 10 || row == 12 ? 11 : 20, row == 11 || row == 12 ? 11 : 20);
            float2 d = abs(float2(pos % 64) / 2 - facet + float2(0, 2));
            float gleam = pow(saturate(cos(6.2831853 * PrismPhase(age))), 32) * reveal;
            if (min(d.x, d.y) < 0.8 && max(d.x, d.y) < 5 * gleam) {
                color = lerp(color, 1, gleam);
                flash = max(flash, gleam);
            }
        }
    }
    if (mask.r > 0) {
        isRim = true;
        float white = head ? 850 : lerp(580, 690, t);
        return float4(PaletteAtWhite(color, white * snakeRimScale * mask.r) * art.a, art.a);
    }
    float white = head ? 430 : lerp(300, 410, t);
    white = lerp(white, 960, flash);
    float3 body = Palette(color, lerp(white, 700, max(mask.g, mask.b)));
    // Preserve eyes, glints, the calibrated rim and the evolution sweep.
    if (mask.a > 0) {
        float3 headroom = frame.hdr == HDR_ON ? 0.36 : 0.56 * saturate(1 - 0.60 * body);
        body += foodLight * headroom * (1 - flash);
    }
    return float4(body * art.a, art.a);
}

// Anchor the mottling to board pixels so it crosses joints without crawling.
float ShellNoise(uint2 p, uint seed) {
    return ShellHash(p.x, p.y, seed) / 255.0;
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
    return frame.hdr == HDR_ON ? 0.12 : 0.45;
}

float ResultScale() {
    return frame.hdr == HDR_ON ? 0.32 : 0.72;
}

float4 SkinPaint(uint cell, uint value, float2 local, float skinScale, float3 light) {
    float2 upright = local;
    uint original = (value & SKIN_LINK_MASK) >> LINK_SHIFT;
    uint broken = original & ~CurrentLinks(cell, value);
    uint row = BodyRow(original, countbits(original) == 1, local);
    float depth = broken ? TornEdge(upright, broken) : cellSize;
    if (depth < 0) return 0;
    uint2 pos = Tile(row, 0, local);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return 0;
    float shade = dot(art.rgb, float3(0.25, 0.55, 0.20));
    if ((value & CELL_KIND_MASK) == ROTTEN_CELL) {
        // Use scene exposure just as the pause overlay does.
        float grain = ShellNoise(pos / 4, cell);
        float pearl = saturate(0.22 + 0.76 * shade + 0.12 * (grain - 0.5));
        if (grain < 0.09) pearl *= 0.66;
        if (depth < 2) pearl = 1;
        else if (depth < 4) pearl *= 0.38;
        float3 white = Palette(appleColors[WHITE] * pearl, lerp(880, peakNits, step(0.95, pearl)), edibleSkinGain);
        // Keep the grain visible and reserve the brightest pearl highlights.
        float reflectance = pearl * (1 - pearl) * 4;
        white += light * reflectance * (frame.hdr == HDR_ON ? 0.43 : 0.32);
        return float4(white * skinScale, 1);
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
    return float4(Palette(color, 420) * art.a, art.a);
}

// A tile stores signed canvas-pixel distances in R16_UNORM. Bilinear
// filtering stays within the padded tile even at maximum spread.
float FieldDistance(uint slot, float2 delta) {
    float2 axis = clamp(delta, -32, 32);
    float2 coord = axis + (delta - axis) / 3;
    float2 tile = float2(slot % FIELD_COLS, slot / FIELD_COLS);
    float2 uv = (tile + 0.5) * FIELD_TILE + clamp(coord, -79.5, 79.5);
    return fields.SampleLevel(glyphSampler, uv / FIELD_SIZE, 0) * (65535.0 / 256) - 20;
}

// Smooth union of bounded distances. Shrinking the blend near the limit
// gives a sample entering or leaving a tile list exactly zero influence.
float SmoothContour(float a, float b, float limit, float softness) {
    b = clamp(b, 0, limit);
    float k = min(softness, 0.5 * (2 * limit - a - b));
    float overlap = max(0, k - abs(a - b));
    return max(0, min(a, b) - 0.25 * overlap * overlap / max(k, 1e-5));
}

struct PrismField {
    float distance;
    float3 color;
    float weight;
};

void AddPrism(inout PrismField field, float d, float width, float path) {
    float f = saturate(1 - d / width);
    float w = f * f;
    // Blend colors, not phase angles, across the wrap and between nearby coils.
    field.color += Prism(PrismPhase(path)) * w;
    field.weight += w;
    field.distance = SmoothContour(field.distance, d, width, min(14, width * 0.45));
}

float3 PrismGlow(PrismField field, float width, float pulse, uint gain) {
    float u = saturate(field.distance / width);
    float a = 0.70 * (1 - smoothstep(0, 1, u)) + 0.30 * exp2(-6 * u) * (1 - u);
    float strength = (100 + frame.auraOffset) * 0.01 * float(gain) * 0.01;
    float3 tint = field.color / max(field.weight, 1e-8);
    return Palette(tint, 135) * a * strength * (0.17 + 0.04 * pulse);
}

// Mix scRGB contributions in linear light to keep dissimilar hues from
// making a dark stripe. Convert the six constants outside the emitter loop.
static const float3 linearAppleColors[] = {
    ToLinear(appleColors[0]), ToLinear(appleColors[1]), ToLinear(appleColors[2]),
    ToLinear(appleColors[3]), ToLinear(appleColors[4]), ToLinear(appleColors[5])
};

// Edge, inner light and soft skirt share one radius control. Tier accents
// stay near the contour and do not enlarge the outer footprint.
float FoodLight(float d, uint tier) {
    float edge = 1 - smoothstep(0, 2, d);
    float inner = 1 - smoothstep(0, 12, d);
    float outer = exp2(-d * d / 760) * (1 - smoothstep(36, 72, d));
    float accent = 1 + 0.06 * tier;
    if (tier == RED) accent += 0.09 * (1 + sin((frame.timeMs % 4000) * 0.0015707963));
    return 0.56 * outer + (0.22 * inner + 0.33 * edge) * accent;
}

// Normalize each hue to a rising luminance so blue and red still advance
// past green and orange. The neutral component limits channel peaks.
float3 AppleLamp(uint tier) {
    float3 hue = appleColors[tier];
    hue = 0.18 + 0.82 * hue * hue;
    return hue * ((0.07 + 0.055 * tier) / dot(hue, float3(0.2126, 0.7152, 0.0722)));
}

float LampFalloff(float distance) {
    float f = saturate(1 - distance * distance / (72 * 72));
    return f * f;
}

float3 BoardGlow(uint cell, float2 local, float pulse, out float3 fruitLight, out float shellLight) {
    fruitLight = 0;
    shellLight = 0;
    uint base = CELL_COUNT + cell * FIELD_STRIDE;
    uint count = cells[base] & 255;
    if (!count) return 0;
    uint level = SnakeLevel(game[0].shedCount);
    uint stage = game[0].stage;
    float width = HaloWidth(stage, level) * cellSize;
    PrismField prism = {width, float3(0, 0, 0), 0};
    float skin = 72;
    float scale = 100.0 / max(1, 100 + frame.glowOffset);
    float3 colors = 0;
    float energy = 0;
    float lampWeight = 0, transmission = 1;
    for (uint i = 1; i <= count; ++i) {
        uint item = cells[base + i];
        uint slot = (item >> 8) & 255;
        int2 offset = int2(item & 15, (item >> 4) & 15) - 8;
        float2 delta = local - float2(offset) * cellSize;
        uint payload = item >> 18;
        if (slot < FIELD_APPLE) {
            uint dir = (item >> 16) & 3;
            float2 q = dir & 1 ? delta.yx : delta;
            if (dir >= LEFT) q.x = -q.x;
            float d = FieldDistance(slot, q);
            if (d < width) {
                int other = int(cell) + offset.y * int(COLS) + offset.x;
                float path = PathPosition(other, payload, clamp(delta, -cellSize * 0.5, cellSize * 0.5));
                AddPrism(prism, d, width, path);
            }
        } else {
            float d = max(0, FieldDistance(slot, delta)) * scale;
            if (slot >= FIELD_SKIN) {
                skin = SmoothContour(skin, d, 72, 5);
            } else {
                // A broader falloff lights nearby surfaces beyond the bright edge.
                float falloff = LampFalloff(d);
                float influence = falloff * falloff * (1 + payload);
                fruitLight += AppleLamp(payload) * influence;
                lampWeight += influence;
                transmission *= 1 - falloff;
                float light = FoodLight(d, payload);
                colors += (frame.hdr == HDR_ON ? linearAppleColors[payload] : appleColors[payload]) * light;
                energy += light;
            }
        }
    }
    // Coverage approaches one continuously. Shells share the unused portion.
    float foodGain = (100 + frame.glowPowerOffset) * 0.01;
    float breath = (0.84 + 0.16 * pulse) * foodGain;
    fruitLight *= (1 - transmission) * breath / max(1e-8, lampWeight);
    shellLight = LampFalloff(skin) * breath * transmission;
    float white = FoodLight(skin, WHITE);
    colors += white;
    energy += white;

    // Sum first, then compress once. Preserve the light mixture as the
    // cluster brightens, with separate shoulders for scRGB and SDR.
    float gain = frame.hdr == HDR_ON ?
        ((65 + 85 * pulse) * hdrSceneScale / scRGBUnit) / (1 + 1.38 * energy) :
        (0.34 + 0.08 * pulse) / (1 + 1.65 * energy);
    float3 glow = colors * (gain * foodGain);
    if (prism.weight > 0) glow += PrismGlow(prism, width, pulse, HaloGain(stage, level));
    return glow;
}

// The high bytes of each emitter count hold the incident RGB at the cell center.
float3 LightSample(uint cell) {
    uint packed = cells[CELL_COUNT + cell * FIELD_STRIDE];
    return float3((packed >> 8) & 255, (packed >> 16) & 255, packed >> 24);
}

float3 IncidentLight(uint cell, uint2 xy, float2 local) {
    if (!EndlessStage(game[0].stage) || frame.auraOffset <= -100) return 0;
    int2 neighbor = clamp(int2(xy) + int2(sign(local)), int2(0, 0), int2(COLS - 1, ROWS - 1));
    int dx = neighbor.x - int(xy.x), dy = (neighbor.y - int(xy.y)) * int(COLS);
    float2 f = abs(local) / cellSize;
    float3 top = lerp(LightSample(cell), LightSample(cell + dx), f.x);
    float3 bottom = lerp(LightSample(cell + dy), LightSample(cell + dx + dy), f.x);
    return lerp(top, bottom, f.y) * ((100 + frame.auraOffset) / 25500.0);
}

// Trunks are spaced at least a full footprint apart, so a cell belongs to one tree.
uint TreeCellCenter(uint cell) {
    int2 xy = int2(cell % COLS, cell / COLS);
    for (uint i = 0; i < TREE_MAX && i < game[0].treeCount; ++i) {
        uint center = game[0].trees[i];
        int2 d = abs(xy - int2(center % COLS, center / COLS));
        if (max(d.x, d.y) <= TREE_RADIUS) return center;
    }
    return 0;
}

float3 Board(StructuredBuffer<Game> game, float2 p, float3 bg, float pulse, inout bool isRim, inout bool isFood) {
    uint2 xy = uint2(p / cellSize);
    uint cell = xy.y * COLS + xy.x;
    float2 local = p - (float2(xy) + 0.5) * cellSize;
    // Apply pause dimming to the complete board, including edible skin.
    uint mode = game[0].mode;
    float skinScale = mode == PLAYING || mode == READY || MenuOpen(mode) || mode == FROZEN ? ResultScale() : 1.0;
    float3 fruitLight;
    float shellLight;
    float3 halo = BoardGlow(cell, local, pulse, fruitLight, shellLight);
    float3 light = IncidentLight(cell, xy, local);
    // Roll off combined prism and apple reflections where both are strong.
    light += fruitLight * saturate(1 - 0.60 * light);
    // Match white apple illumination on tiles. Rough foliage and scales
    // catch more of the pearl reflection. The shell never lights itself.
    float3 pearl = shellLight * saturate(1 - 0.60 * light);
    // Sample the premultiplied foliage layer for every cell, including occupied ones.
    float4 grass = grassLayer.SampleLevel(glyphSampler, p / boardSize, 0);
    // Modulate the existing tile texture instead of washing out the grid.
    float3 bounce = frame.hdr == HDR_ON ? 0.064 + 1.4 * bg : 0.095 + 0.58 * bg;
    bg += (light + pearl * 0.07) * bounce + halo;
    // Build the occupant as premultiplied paint so it can be composited either
    // below or above the foliage. Its pivot sits at the bottom edge: the cell
    // bottom for apples and snake pieces, the 3x3 block bottom for the tree.
    uint value = cells[cell], kind = value & CELL_KIND_MASK;
    float4 paint = 0;
    float pivot = 0;
    if (kind == TREE_CELL) {
        uint center = TreeCellCenter(cell);
        float2 offset = p - (float2(center % COLS, center / COLS) + 0.5) * cellSize;
        float4 art = sprites.Load(int3(Tile(13, Loop(16, 8), offset / 3), 0));
        // Lift midtones while keeping the painted glints and leaf shadows.
        float3 tree = frame.hdr == HDR_ON ? Palette(art.rgb, 600) :
                      art.rgb + 0.40 * art.rgb * (1 - art.rgb);
        float leaf = saturate(art.g * 1.6 - art.r * 0.8);
        float rim = smoothstep(22, 48, length(offset));
        float reflection = (0.18 + 0.82 * leaf) * (0.60 + 0.40 * rim);
        tree += (light + 0.20 * pearl) * reflection * (frame.hdr == HDR_ON ? 0.32 : 0.48);
        paint = float4(tree * art.a, art.a);
        pivot = float((center / COLS) + 2) * cellSize;
    } else if (kind == APPLE_CELL) {
        paint = ApplePaint(local, true, isFood, value & 7u);
        pivot = float(xy.y + 1) * cellSize;
    } else if (kind == SKIN_CELL || kind == ROTTEN_CELL) {
        paint = SkinPaint(cell, value, local, skinScale, light);
        pivot = float(xy.y + 1) * cellSize;
    } else if (value) {
        paint = SegmentPaint(game, cell, value, local, isRim, fruitLight + 0.16 * shellLight);
        // A vertical run sorts by its lowest contiguous cell, so side grass
        // stays behind the whole column; horizontal rows sort per cell and
        // still take front grass below their lower edge.
        uint bottomRow = xy.y;
        for (uint next = xy.y + 1; next < ROWS; ++next) {
            uint below = cells[next * COLS + xy.x];
            if (below == 0 || (below & CELL_KIND_MASK) != 0) break;
            bottomRow = next;
        }
        pivot = float(bottomRow + 1) * cellSize;
    }
    // Y-sort each plant by its root-bone Y against the occupant's bottom pivot.
    // A root lower on screen (larger Y) belongs in front of the occupant. The
    // foliage field adds a one-cell apron on every side; the depth layer stores
    // root Y over the field height, so roots in the bottom apron sit below the
    // board edge, sort in front of the bottom row and are clipped off the board.
    if (grass.a > 0) {
        float3 blade = Palette(saturate(grass.rgb / grass.a), 255);
        float3 bladeBounce = frame.hdr == HDR_ON ? 0.064 + 1.4 * blade : 0.095 + 0.58 * blade;
        blade += (light + pearl * 0.07) * bladeBounce + halo;
        float grassA = grass.a * .92;
        float grassY = grassDepth.SampleLevel(glyphSampler, p / boardSize, 0) * (boardSize.y + 2 * cellSize) - cellSize;
        bool front = grassY > pivot;
        bg = front ? lerp(Over(bg, paint), blade, grassA) : Over(lerp(bg, blade, grassA), paint);
    } else {
        bg = Over(bg, paint);
    }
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
#include "locale.hlsli"

// Match the wordmark's paper white while retaining color cues on values.
float3 ValueText(float3 tint) {
    const float3 weights = float3(0.2126, 0.7152, 0.0722);
    float3 light = ToLinear(lerp(tint, cream, 0.58));
    float gain = dot(ToLinear(cream), weights) / dot(light, weights);
    if (frame.hdr == HDR_ON) return light * (gain * paperWhite * hdrSceneScale * ChromeGain() / scRGBUnit);
    return ToSrgb(light * gain);
}

float3 SliderTrack(float2 p, float3 bg, float3 accent, float thumb, float mark) {
    p.y += 1;
    // Keep the default marker visible even when the thumb is on top of it.
    float dx = abs(p.x - round(mark));
    if (p.y >= 7 && p.y < 10 && dx <= p.y - 6)
        return Ui(round(thumb) == round(mark) ? cream : accent, 280);
    float4 knob = Control(p - float2(round(thumb), 0) + float2(8, 10), uint2(300, 176), uint2(16, 20));
    if (knob.a) return knob.r < 0.5 ? Palette(knob.rgb) : Ui(cream, 280);
    float2 uv = float2((p.x + SLIDER_HALF) * 148 / SLIDER_HALF, p.y + 3);
    float4 track = Control(uv, uint2(0, 176), uint2(296, 6));
    if (track.a) return Ui(p.x < thumb && p.y < 3 ? accent : muted * 0.48, 260);
    return bg;
}

static const float menuTextSize = 22;

template<int N>
float SliderValue(float2 p, const uint text[N]) {
    float width = N * 18 * menuTextSize / 32;
    return DynamicText(p - float2(SLIDER_HALF - width, -22), menuTextSize, text);
}

float3 PlaySlider(float2 p, float3 bg, uint kind) {
    bool speed = kind == 1, music = kind == 2;
    p -= float2(SLIDER_X, speed ? SPEED_Y : music ? MUSIC_Y : VOLUME_Y);
    uint value = music ? DEFAULT_MUSIC_VOLUME + frame.musicOffset :
                 100 + (speed ? frame.speedOffset : frame.volumeOffset);
    float3 accent = speed ? gold : music ? coral : mint;
    const uint percent[] = {value >= 100 ? '0' + value / 100 : ' ', value >= 10 ? '0' + value / 10 % 10 : ' ',
                            '0' + value % 10, '%'};
    const uint multiplier[] = {'0' + value / 100, '.', '0' + value / 10 % 10, '0' + value % 10, 'x'};
    float2 label = p + float2(SLIDER_HALF, 22);
    float alpha = Caption(label, speed ? TXT_SPEED : music ? TXT_MUSIC : TXT_VOLUME, menuTextSize, 210);
    if (alpha > 0) return lerp(bg, Ui(cream), alpha);
    float a = speed ? SliderValue(p, multiplier) : SliderValue(p, percent);
    if (a > 0) return lerp(bg, ValueText(accent), a);
    float position = music ? 2 * MusicSliderPosition(float(value)) - 1 :
        speed ? CenteredPosition(value, SPEED_MIN, DEFAULT_SPEED, SPEED_MAX) :
        CenteredPosition(value, 0, 100, EFFECTS_VOLUME_MAX);
    // The diamond marks the pace the stage and level add to the slider setting.
    // The pace can pass the slider's own range, so the mark pins to the track end.
    int pace = (100 + frame.speedOffset) * int(frame.pacePercent ? frame.pacePercent : 100u) / 100;
    pace = pace < SPEED_MIN ? SPEED_MIN : pace > PACE_MAX ? PACE_MAX : pace;
    float reach = min(CenteredPosition(float(pace), SPEED_MIN, DEFAULT_SPEED, SPEED_MAX), 1.0);
    float mark = music ? SLIDER_HALF * (2 * MusicSliderPosition(DEFAULT_MUSIC_VOLUME) - 1) :
        speed ? SLIDER_HALF * reach : 0;
    return SliderTrack(p, bg, accent, SLIDER_HALF * position, mark);
}

float3 DisplaySlider(float2 p, float3 bg) {
    p -= float2(SLIDER_X, SCENE_Y);
    uint value = 100 + frame.brightnessOffset;
    float3 accent = mint;
    const uint percent[] = {value >= 1000 ? '1' : ' ', value >= 100 ? '0' + value / 100 % 10 : ' ',
                            value >= 10 ? '0' + value / 10 % 10 : ' ', '0' + value % 10, '%'};
    float2 label = p + float2(SLIDER_HALF, 22);
    float alpha = Caption(label, TXT_SCENE, menuTextSize, 210);
    if (alpha > 0) return lerp(bg, Ui(cream), alpha);
    float a = SliderValue(p, percent);
    if (a > 0) return lerp(bg, ValueText(accent), a);

    float position = log10(value / 100.0);
    return SliderTrack(p, bg, accent, SLIDER_HALF * position, 0);
}

// One to three digits cover every reachable shedding threshold on this board.
float LevelText(float2 p, uint level, float em) {
    float a = Caption(p, TXT_LV, em, em * 1.4);
    p.x -= em * 1.3;
    const uint one[] = {'0' + level % 10};
    const uint two[] = {'0' + level / 10 % 10, one[0]};
    const uint three[] = {'0' + level / 100 % 10, two[0], two[1]};
    return max(a, level < 10 ? DynamicText(p, em, one) :
                  level < 100 ? DynamicText(p, em, two) : DynamicText(p, em, three));
}

float CompactNumber(float2 p, float em, uint value) {
    uint n = min(value, 9999u);
    const uint digits[] = {n >= 1000 ? '0' + n / 1000 : ' ', n >= 100 ? '0' + n / 100 % 10 : ' ',
                           n >= 10 ? '0' + n / 10 % 10 : ' ', '0' + n % 10};
    float blanks = n >= 1000 ? 0 : n >= 100 ? 1 : n >= 10 ? 2 : 3;
    p.x += blanks * (18 * em / 32);
    return DynamicText(p, em, digits);
}

float3 Header(StructuredBuffer<Game> game, float2 p, float3 bg) {
    if (p.x < 80 && p.y < 38) {
        return lerp(bg, ValueText(mint), CompactNumber(p - float2(12, 18), 18, frame.fps));
    }
    bool ignoredFood = false;
    uint flag = FlagHit(int(p.x), int(p.y));
    if (flag) return Flag(p, flag, bg);
    p.y -= 17;
    if (LogoText(p - float2(108, 21), 4, gpuLabel)) return Ui(mint, 300);
    if (LogoText(p - float2(190, 21), 4, titleLabel)) return Ui(cream);
    if (p.x >= 340 && p.x < 480) {
        uint stage = clamp(game[0].stage, 1u, STAGE_COUNT);
        const uint count[] = {'0' + stage, '/', '0' + STAGE_COUNT};
        float label = Caption(p - float2(354, 15), TXT_STAGE, 21, 62);
        float value = DynamicText(p - float2(422, 15), 22, count);
        for (uint i = 0; i < STAGE_COUNT; ++i) {
            float2 q = abs(p - float2(361 + i * 16, 51));
            if (q.x + q.y < 6) return Ui(i < stage ? gold : muted * .48);
        }
        return lerp(lerp(bg, Ui(cream), label), ValueText(gold), value);
    }
    float alpha = Caption(p - float2(492, 15), TXT_LEVEL, 22, 110)
                + Caption(p - float2(606, 15), TXT_LENGTH, 22, 152)
                + Caption(p - float2(826, 15), TXT_SCORE, 22, 110)
                + Caption(p - float2(984, 15), TXT_BEST, 22, 110);
    if (alpha > 0) return lerp(bg, Ui(cream), alpha);
    if (p.x >= 492 && p.x < 596) {
        uint level = SnakeLevel(game[0].shedCount);
        float a = LevelText(p - float2(492, 51), level, 32);
        return lerp(bg, Ui(lerp(LevelInk(PaintLevel(game[0].stage), p.x - 492), cream, 0.16), 340), a);
    }
    uint length = game[0].length;
    uint goal = ShedLength(game[0].shedCount);
    const uint lengthInfo[] = {'0' + length / 10 % 10,
        '0' + length % 10, '/', '0' + goal / 10 % 10, '0' + goal % 10};
    const uint longInfo[] = {length >= 100 ? '0' + length / 100 : ' ', '0' + length / 10 % 10,
        '0' + length % 10, '/', '0' + goal / 100, '0' + goal / 10 % 10, '0' + goal % 10};
    float2 pos = p - float2(606, 51);
    float a = goal >= 100 ? DynamicText(pos, 32, longInfo) : DynamicText(pos, 32, lengthInfo);
    if (a > 0) return lerp(bg, ValueText(mint), a);
    if (p.x >= 984) return lerp(bg, ValueText(gold), Number(p - float2(984, 51), game[0].best));
    if (p.x >= 826) return lerp(bg, Ui(cream), Number(p - float2(826, 51), game[0].score));

    return Apple(p - float2(794, 34), bg, false, ignoredFood);
}

// Controller icons use the same canvas coordinates and hit regions as the keys.
float3 PadButton(float2 p, uint letter, float3 bg) {
    float r = length(p);
    if (r > 15) return bg;
    float3 tint = letter == 'A' ? mint : letter == 'B' ? coral :
                  letter == 'X' ? float3(0.30, 0.66, 1.0) : gold;
    float2 local = p * 1.6 + TILE_UNITS * 0.5;
    float a = all(local >= 0) && all(local < TILE_UNITS) ?
              TileAlpha(Lookup(letter, ASCII_ROW), local, 1.6) : 0;
    float3 face = lerp(tint, tint * 0.55, saturate(r - 12.5));
    return lerp(bg, Ui(lerp(face, ink, a)), saturate(15 - r));
}

float3 PadCross(float2 p, uint hit, float3 bg) {
    float2 d = abs(p);
    float along = max(d.x, d.y), across = min(d.x, d.y);
    float edge = max(max(along - PAD_RADIUS, across - PAD_ARM),
                     (along + across - (PAD_RADIUS + PAD_ARM - 3)) * .7071);
    if (edge > 0) return bg;
    bool hot = hit && frame.hover == hit;
    float3 face = hot ? mint : float3(.11, .19, .25);
    if (edge > -1.6) return Ui(hot ? mint : muted * .88);
    if (abs(along - 19) < 1.5 && across < 4) return Ui(hot ? ink : mint);
    if (length(p) < 5) return Ui(ink);
    return Ui(face);
}

float3 PadStartPrompt(float2 p, float3 bg) {
    float x = frame.language == LANG_ZH ? -18 : -30;
    bg = PadCross((p - float2(x - 36, 0)) * (PAD_RADIUS / 14.0), 0, bg);
    bg = PadButton(p - float2(x, 0), 'B', bg);
    return lerp(bg, Ui(cream), Caption(p - float2(x + 24, 0), TXT_START, 23, 110));
}

float3 ResultActions(float2 p, uint action, float3 bg) {
    if (abs(p.y) > 24) return bg;
    bool canUndo = game[0].undoCount != 0;
    float retryKey = frame.padHints ? 46 : ceil(CaptionWidth(TXT_SPACE, 28)) + 20;
    float retryWidth = retryKey + 10 + CaptionWidth(action, 32);
    float undoWidth = 46 + 10 + CaptionWidth(TXT_UNDO, 32);
    const float gap = 36;
    p.x += round((retryWidth + (canUndo ? gap + undoWidth : 0)) * 0.5);
    bool undo = canUndo && p.x >= retryWidth + gap * 0.5;
    if (undo) p.x -= retryWidth + gap;
    float width = undo ? 46 : retryKey;
    float2 key = p - float2(width * 0.5, 0);
    if (frame.padHints) {
        bg = PadButton(key * (30.0 / 46), undo ? 'A' : 'B', bg);
    } else {
        float edge = min(width * 0.5 - abs(key.x), 22 - abs(key.y));
        if (edge >= 0) {
            if (edge < 2) return Ui(muted);
            return lerp(Ui(float3(0.08, 0.14, 0.19)), Ui(cream),
                        Caption(key, undo ? TXT_Q_KEY : TXT_SPACE, 28, width - 8, true));
        }
    }
    return lerp(bg, Ui(cream), Caption(p - float2(width + 10, 0), undo ? TXT_UNDO : action, 32, 160));
}

// Five diamonds report campaign progress; centered so no glyph culling applies.
float3 StagePips(float2 p, uint stage, float3 bg, float3 fill, float3 empty) {
    for (uint i = 0; i < STAGE_COUNT; ++i) {
        float2 q = abs(p - float2((float(i) - (STAGE_COUNT - 1) * .5) * 26, 0));
        float edge = q.x + q.y;
        if (edge >= 7) continue;
        bool done = i < stage;
        if (edge > 5) return lerp(bg, done ? fill : empty, done ? 1 : .6);
        return lerp(bg, done ? fill : empty, done ? 1 : .35);
    }
    return bg;
}

// A stage clear reports the finished stage over the live board. Continue
// clears the board, regrows the snake from its original length and adds a tree.
float3 StageResult(float2 p, uint mode, float3 board, inout bool isRim, inout bool isFood) {
    isRim = isFood = false;
    float panelX = p.x - clamp(p.x, -32, 32);
    float4 panel = Control(float2(panelX + 208, p.y + 86), 0, uint2(416, 172));
    if (!panel.a) return board * ResultScale();
    if (panel.r > 0.5) return Palette(mint * 0.8, 620);
    float ink = Caption(p + float2(0, 14), TXT_CLEARED, 50, 380, true);
    float3 color = lerp(Palette(panel.rgb), Palette(mint, 620), saturate(ink));
    uint stage = game[0].stage ? min(game[0].stage, STAGE_COUNT) : 1;
    color = StagePips(p + float2(0, 60), stage, color, Palette(mint, 620), Palette(mint * .5, 260));
    return ResultActions(p - float2(0, 52), TXT_RESUME, color);
}

float3 KeyControl(float2 p, uint hit, float3 bg) {
    bool freeze = hit == FREEZE_HIT, fullscreen = hit == FULLSCREEN_HIT;
    uint i = (freeze || fullscreen ? PRIMARY_HIT : hit) - 1;
    uint mode = game[0].mode;
    float left = KEY_X[i], span = KEY_WIDTH[i];
    if (hit == PRIMARY_HIT && !ShowFreeze(mode)) span = FullscreenLeft(mode) - MENU_LEFT;
    if (freeze || fullscreen) {
        left = freeze ? FREEZE_LEFT : FullscreenLeft(mode);
        span = (freeze ? FULLSCREEN_LEFT : ShotLeft(mode)) - left;
    } else if (hit == SHOT_HIT) {
        left = ShotLeft(mode);
        span = REWIND_LEFT - left;
    }
    float2 q = p - float2(left, KEY_Y[i]);
    bool hot = frame.hover == hit;
    if (i < 4) {
        // Draw shared edges once so the four cells form a single inverted T.
        float2 key = q - MOVE_SIZE * .5;
        bool outer = (q.x < 1 && i < 2) || (q.x >= MOVE_SIZE - 1 && (i == 1 || i == 3)) ||
                     (q.y < 1 && i != 2) || (q.y >= MOVE_SIZE - 1 && i != 1);
        if (outer) return Ui(muted * .85);
        if (q.x < 1 || q.y < 1) return Ui(muted * .48);
        float3 face = Ui(hot ? float3(.12, .43, .40) : float3(.08, .14, .19));
        const uint letters[] = {'A', 'W', 'S', 'D'};
        float2 local = key * 2 + TILE_UNITS * .5;
        float a = all(local >= 0) && all(local < TILE_UNITS) ?
            TileAlpha(Lookup(letters[i], ASCII_ROW), local, 2) : 0;
        return lerp(face, Ui(hot ? mint : cream), a);
    }
    bool selectKey = frame.padHints && i == 7;
    bool pad = frame.padHints && !selectKey;
    bool startKey = freeze || (hit == PRIMARY_HIT && UsesSpaceKey(mode));
    const float undoWidth = 2 * 28 + 6;
    float width = fullscreen ? 28 : selectKey ? 68 : pad ? 30 : i == 5 ? undoWidth : startKey ? 68 : i == 8 ? 50 : 28;
    if (hot) bg = Ui(float3(0.07, 0.27, 0.29), 280);
    uint primaryId = fullscreen ? (frame.fullscreenWidth ? TXT_WINDOW : TXT_FULL) : freeze ? (mode == FROZEN ? TXT_RESUME : TXT_FREEZE) :
                   ShowFreeze(mode) ? TXT_MENU : mode == READY ? TXT_START : mode == WON ? TXT_RESUME :
                   mode == ENDING ? TXT_REPLAY : MenuOpen(mode) ? TXT_CLOSE_MENU : TXT_RETRY;
    const uint ids[] = {TXT_SAFETY, TXT_UNDO, TXT_SOUND, TXT_SHOT, primaryId, TXT_RESET,
                        TXT_FULL, TXT_SYNC, TXT_HDR};
    if (KEY_Y[i] < FOOTER_Y) {
        float2 row = q - float2(0, 17);
        bool enabled = i == 4 ? game[0].safety != 0 : i == 6 ? !frame.soundOff :
                       i == 10 ? frame.fullscreenWidth != 0 : i == 11 ? !frame.vsyncOff : frame.hdr == HDR_ON;
        bool unavailable = i == 12 && frame.hdr == HDR_UNAVAILABLE;
        uint state = unavailable ? TXT_NA : enabled ? TXT_ON : TXT_OFF;
        float right = span - 74;
        float2 badge = row - float2(span - 37, 0);
        if (length(float2(max(abs(badge.x) - 21, 0), badge.y)) <= 16)
            bg = Ui((unavailable ? muted : enabled ? mint : gold) * .25);
        float name = Caption(row, ids[i - 4], menuTextSize, right - 12);
        float value = Caption(badge, state, 20, 66, true);
        return lerp(lerp(bg, Ui(cream), name), ValueText(unavailable ? cream : enabled ? mint : gold), value);
    }
    float countX = 0;
    float em = freeze || fullscreen || hit == PRIMARY_HIT || hit == SHOT_HIT ? 20 : 22;
    if (selectKey) em = 19;
    if (FooterShortcut(hit) || hit == PRIMARY_HIT || freeze || fullscreen) {
        // Reserve the same label width so the Space key stays fixed on resume.
        float captionWidth = freeze ? max(CaptionWidth(TXT_FREEZE, em), CaptionWidth(TXT_RESUME, em)) :
                            CaptionWidth(ids[i - 4], em);
        float content = width + 12 + min(captionWidth, span - width - 12);
        if (hit == UNDO_HIT) {
            countX = content + 14;
            content = countX + CaptionWidth(TXT_UNDO_COUNT, 20) + 10 + 48;
        }
        q.x -= (span - content) * 0.5;
        if (q.x < 0) return bg;
    }
    if (q.x < width && q.y >= 2 && q.y < 32) {
        if (selectKey) {
            float2 local = q - float2(34, 17);
            float edge = length(float2(max(abs(local.x) - 20, 0), local.y));
            if (edge > 14) return bg;
            if (edge > 12.5) return Ui(muted);
            return lerp(Ui(ink), Ui(cream), Caption(local, TXT_SELECT, 17, 56, true));
        }
        if (pad) {
            if (fullscreen) return PadButton(q - float2(15, 17), 'Y', bg);
            float2 center = q - float2(15, 17);
            uint letter = freeze ? 'X' : i == 8 ? 'B' : 'A';
            return PadButton(center, letter, bg);
        }
        // Each undo shortcut has its own keycap within one shared click target.
        uint shortcut = 0;
        if (hit == UNDO_HIT) {
            shortcut = q.x < 28 ? 'E' : 'Q';
            if (q.x >= 28 && q.x < 34) return bg;
            if (q.x >= 34) q.x -= 34;
            width = 28;
        }
        float edge = min(min(q.x, width - q.x), min(q.y - 2, 32 - q.y));
        if (edge < 1.5) return Ui(hot ? mint : muted * 0.76);
        bg = Ui(hot ? float3(0.12, 0.43, 0.40) : float3(0.08, 0.14, 0.19));
        float2 k = q - float2(width * 0.5, 17);
        float a;
        if (i == 8 && !fullscreen) {
            uint id = startKey ? TXT_SPACE : TXT_ESC;
            a = Caption(k, id, 20, width - 8, true);
        } else {
            // A single key may be wider than the fixed digit cell.
            float scale = 32.0 / 20;
            float2 local = k * scale + TILE_UNITS * 0.5;
            a = all(local >= 0) && all(local < TILE_UNITS) ?
                TileAlpha(Lookup(fullscreen ? 'F' : shortcut ? shortcut : 'P', ASCII_ROW), local, scale) : 0;
        }
        return lerp(bg, Ui(cream), a);
    }
    float2 label = q - float2(width + 12, 10);
    float available = span - width - 12;
    float alpha = Caption(label - float2(0, 7), ids[i - 4], em, available);
    if (alpha > 0) return lerp(bg, Ui(freeze ? (mode == FROZEN ? gold : mint) : cream), alpha);
    if (i == 5) {
        float2 counter = q - float2(countX, 17);
        float caption = Caption(counter, TXT_UNDO_COUNT, 20, 120);
        if (caption > 0) return lerp(bg, Ui(muted), caption);
        counter.x -= CaptionWidth(TXT_UNDO_COUNT, 20) + 10;
        uint n = game[0].undoCount;
        return lerp(bg, ValueText(n ? mint : cream), CompactNumber(counter, 21, n));
    }
    return bg;
}

float3 Footer(float2 p, float3 bg) {
    if (p.y < FOOTER_Y) return bg;
    bg = Ui(float3(0.026, 0.049, 0.077));
    if (frame.dialogAction) {
        if (frame.padHints) {
            bg = PadButton(p - float2(510, FOOTER_CENTER), 'A', bg);
            bg = PadButton(p - float2(700, FOOTER_CENTER), 'B', bg);
        } else {
            bg = lerp(bg, Ui(mint), Caption(p - float2(500, FOOTER_CENTER), TXT_ENTER, 21, 60, true));
            bg = lerp(bg, Ui(mint), Caption(p - float2(700, FOOTER_CENTER), TXT_ESC, 21, 48, true));
        }
        bg = lerp(bg, Ui(cream), Caption(p - float2(542, FOOTER_CENTER), TXT_CONFIRM, 22, 135));
        return lerp(bg, Ui(cream), Caption(p - float2(732, FOOTER_CENTER), TXT_CANCEL, 22, 135));
    }
    if (frame.padHints && p.x < MENU_LEFT)
        return PadCross(p - float2(PAD_X, FOOTER_CENTER), PadHit(int(p.x), int(p.y)), bg);
    uint hit = FooterHit(int(p.x), int(p.y), game[0].mode);
    if (!hit) hit = KeyHit(int(p.x), int(p.y), false);
    if (hit) return KeyControl(p, hit, bg);
    float2 status = p - float2(523, 790);
    if (frame.saveError || (frame.captureStatus & SAVE_FAILED))
        return lerp(bg, ValueText(coral), Caption(status, TXT_SAVE_FAILED, 16, 230));
    if (frame.captureStatus & COPY_FAILED)
        return lerp(bg, ValueText(coral), Caption(status, TXT_COPY_FAILED, 16, 230));
    if (frame.captureStatus) {
        float a = (frame.captureStatus & COPY_OK) ? Caption(status, TXT_COPIED, 16, 92) : 0;
        if (frame.captureStatus & (PNG_SAVED | JXR_SAVED))
            a += Caption(status - float2(94, 0), (frame.captureStatus & PNG_SAVED) ? TXT_PNG : TXT_JXR, 16, 140);
        return lerp(bg, ValueText(mint), a);
    }
    return bg;
}

float3 ConfirmationDialog(float2 p, float3 bg) {
    float2 d = abs(p - float2(640, 416)) - float2(326, 118);
    float edge = length(max(d, 0)) + min(max(d.x, d.y), 0) - 14;
    if (edge > 0) return bg * 0.25;
    if (edge > -2) return Ui(muted);
    bg = Ui(float3(0.055, 0.11, 0.17));
    bool reset = frame.dialogAction == RESET_HIT;
    bool defaults = frame.dialogAction == DEFAULTS_HIT;
    bool saveError = frame.dialogAction == EXIT_HIT && frame.saveError;
    uint acceptLabel = defaults ? TXT_RESTORE : reset ? TXT_RESET : TXT_YES_EXIT;
    uint question = defaults ? TXT_DEFAULTS_QUESTION : reset ? TXT_RESET_QUESTION : TXT_EXIT_QUESTION;
    uint message = defaults ? TXT_DEFAULTS_NOTE : reset ? TXT_RESET_NOTE : saveError ? TXT_SAVE_FAILED : TXT_EXIT_NOTE;
    uint hit = DialogHit(int(p.x), int(p.y));
    if (hit != 0) {
        bool accept = hit == ACCEPT_HIT;
        bool selected = hit == frame.menuFocus;
        float2 q = p - float2(accept ? ACCEPT_X : CANCEL_X, CHOICE_Y);
        float3 tint = accept ? coral : mint;
        if (abs(q.x) > CHOICE_HALF_W - 2 || abs(q.y) > CHOICE_HALF_H - 2)
            return Ui(selected ? tint : muted * 0.72);
        float3 fill = selected ? tint : frame.hover == hit ? tint * 0.36 : ink;
        return lerp(Ui(fill), Ui(selected ? ink : cream),
                    Caption(q, accept ? acceptLabel : TXT_CANCEL, 26, 208, true));
    }
    float title = Caption(p - float2(640, 340), question, 34, 624, true);
    float note = Caption(p - float2(640, 404), message, 28, 624, true);
    return lerp(lerp(bg, Ui(cream), title), Ui(saveError ? coral : gold), note);
}

float3 PausePanel(float2 p, float3 board, inout bool isRim, inout bool isFood) {
    float2 d = abs(p - float2(640, 400)) - float2(364, 212);
    float edge = length(max(d, 0)) + min(max(d.x, d.y), 0) - 16;
    if (edge > 0 && frame.pauseView == PAUSE_BRIGHTNESS) return board;
    isRim = false;
    isFood = false;
    if (edge > 0) return board * PauseScale();
    if (edge > -2) return Ui(mint * 0.65);
    float3 bg = Ui(float3(0.07, 0.115, 0.17));
    if (p.y >= 244 && p.x >= 660) bg = Ui(float3(0.10, 0.17, 0.22));
    // Keep controller focus distinct from the mouse hover and clear of the text.
    uint focusId = frame.menuFocus;
    if (frame.dialogAction) return ConfirmationDialog(p, bg);
    if (focusId != 0) {
        bool slider = focusId > EXIT_HIT;
        float2 center = float2(SLIDER_X, float(focusId) - 11);
        float2 halfSize = float2(SLIDER_HALF + 24, 27);
        if (!slider) {
            if (focusId == DEFAULTS_HIT) center = float2(DEFAULTS_X, DEFAULTS_Y);
            else if (focusId == EXIT_HIT) center = float2(EXIT_X, EXIT_Y);
            else center = float2(KEY_X[focusId - 1] + KEY_WIDTH[focusId - 1] * .5, KEY_Y[focusId - 1] + 17);
            halfSize = float2(focusId == RESET_HIT || focusId == 5 ? 172 : 152, 25);
        }
        float2 local = p - center;
        float2 border = abs(local) - halfSize + 5;
        float distance = length(max(border, 0)) + min(max(border.x, border.y), 0) - 5;
        if (distance <= 0) {
            if (distance > -2.2 || local.x < 6 - halfSize.x) return Ui(mint, 310);
            bg = Ui(float3(0.045, 0.24, 0.27));
            if (slider) {
                float2 arrow = float2(abs(local.x) - (SLIDER_HALF + 14), local.y);
                if (abs(arrow.y) <= 5 && abs(arrow.x + abs(arrow.y) - 2) < 1.6) return Ui(cream);
            }
        }
    }
    if (p.y < 244) {
        if (p.x >= 300 && p.x < 326 && abs(p.y - 208) < 15)
            if (p.x < 309 || p.x >= 317) return Ui(mint);
        float a = Caption(p - float2(344, 208), TXT_PAUSED, 34, 220);
        uint headerHit = PauseHeaderHit(int(p.x), int(p.y), frame.padHints);
        if (headerHit && frame.hover == headerHit) bg = Ui(float3(0.07, 0.27, 0.29), 280);
        if (frame.padHints) {
            bg = lerp(bg, Ui(mint), a);
            bg = PadButton(p - float2(748, 208), 'A', bg);
            bg = PadButton(p - float2(892, 208), 'B', bg);
            bg = lerp(bg, Ui(cream), Caption(p - float2(772, 208), TXT_CONFIRM, 22, 92));
            return lerp(bg, Ui(cream), Caption(p - float2(916, 208), TXT_CLOSE_MENU, 22, 78));
        }
        bg = lerp(bg, Ui(mint), a);
        if (!headerHit) return bg;
        bool confirm = headerHit == CONFIRM_HIT;
        bool enter = confirm && p.x < 681;
        float2 local = p - float2(enter ? 645 : confirm ? 720 : 899, 208);
        float halfWidth = enter ? 31 : confirm ? 36 : 23;
        uint key = enter ? TXT_ENTER : confirm ? TXT_SPACE_KEY : TXT_ESC;
        float edge = max(abs(local.x) - halfWidth, abs(local.y) - 15);
        if (edge < 0) return edge > -1.5 ? Ui(muted) :
            lerp(Ui(ink), Ui(cream), Caption(local, key, 18, halfWidth * 2 - 6, true));
        return lerp(bg, Ui(cream), Caption(p - float2(confirm ? 768 : 930, 208),
                    confirm ? TXT_CONFIRM : TXT_CLOSE_MENU, 21, confirm ? 92 : 64));
    }
    if (p.y < 246 || (abs(p.x - 660) < 1 && p.y < 612))
        return Ui(float3(0.18, 0.33, 0.37));
    if (p.x < 660 && p.y >= SCENE_Y - 36 && p.y < MUSIC_Y + 15) {
        if (p.y < SCENE_Y + 15) return DisplaySlider(p, bg);
        if (p.y < SPEED_Y + 15) return PlaySlider(p, bg, 1);
        return PlaySlider(p, bg, p.y < VOLUME_Y + 15 ? 0 : 2);
    }
    uint hit = KeyHit(int(p.x), int(p.y), true);
    if (hit == DEFAULTS_HIT || hit == EXIT_HIT || hit == RESET_HIT) {
        bool quit = hit == EXIT_HIT;
        bool restart = hit == RESET_HIT;
        float2 q = p - (restart ? float2(SLIDER_X, MENU_TOP) :
                        float2(EXIT_X, quit ? EXIT_Y : DEFAULTS_Y));
        bool focus = frame.hover == hit || focusId == hit;
        float3 tint = quit ? coral : restart && !focus ? gold : mint;
        float2 corner = abs(q) - float2(restart ? 152 : 132, restart ? 9 : 13);
        float dist = length(max(corner, 0));
        if (dist > 8) return bg;
        if (dist > 6.5) return Ui(tint * (focus ? 1 : 0.68));
        float3 fill = Ui(focus ? tint * 0.27 : float3(0.055, 0.14, 0.18));
        return lerp(fill, Ui(focus || restart ? cream : tint), Caption(q, restart ? TXT_RESET : quit ? TXT_EXIT_GAME : TXT_DEFAULTS, 21, 280, true));
    }
    return hit ? KeyControl(p, hit, bg) : bg;
}

float3 Overlay(float2 p, uint mode, uint head, float pulse, float3 board, inout bool isRim, inout bool isFood) {
    if (mode == READY) {
        // Keep the entire tree visible even when a reset places it under the prompt.
        float textWidth = min(380.0, CaptionWidth(TXT_PROMPT, 32));
        float halfWidth = frame.padHints ? 104 : ceil(textWidth * 0.5) + 35;
        float2 clearance = float2(halfWidth, 30) + 1.5 * cellSize + 8;
        bool blocked = false;
        for (uint i = 0; i < TREE_MAX && i < game[0].treeCount; ++i) {
            float2 treePos = (float2(game[0].trees[i] % COLS, game[0].trees[i] / COLS) + 0.5) * cellSize -
                             boardSize * 0.5;
            blocked = blocked || all(abs(treePos - float2(0, 155)) < clearance);
        }
        p.y -= blocked ? -155 : 155;
        float2 d = abs(p) - float2(halfWidth, 30);
        if (any(d >= 0)) return board;
        float edge = max(max(d.x, d.y), d.x + d.y + 7);
        if (edge >= 0) return board;
        isRim = isFood = false;
        if (edge >= -2) return Ui(mint * 0.52);
        float3 fill = Ui(float3(0.045, 0.105, 0.14));
        if (frame.padHints) return PadStartPrompt(p, fill);
        if (Control(p + float2(halfWidth - 20, 12), uint2(320, 176), uint2(18, 24)).a)
            return Palette(lerp(mint, lime, pulse), 340 + 160 * pulse);
        return lerp(fill, Ui(cream), Caption(p - float2(15, 0), TXT_PROMPT, 32, 380, true));
    }

    if (MenuOpen(mode)) {
        if (frame.pauseView == PAUSE_REWIND) return board;
        return PausePanel(p + origin + boardSize * 0.5, board, isRim, isFood);
    }

    // Keep the result panel across the board from the head.
    p.y -= head / COLS < ROWS / 2 ? 153 : -153;
    if (mode == WON || mode == ENDING) return StageResult(p, mode, board, isRim, isFood);
    float3 accent = coral;
    // Extend the flat center for the longer rewind label without stretching the corners.
    float panelX = p.x - clamp(p.x, -32, 32);
    float4 panel = Control(float2(panelX + 208, p.y + 86), 0, uint2(416, 172));
    if (!panel.a) {
        isRim = false;
        isFood = false;
        return board * ResultScale();
    }
    isRim = false;
    isFood = false;
    float whiteNits = 700;
    if (panel.r > 0.5) return Palette(accent * 0.8, whiteNits);
    float a = Caption(p + float2(0, 32), TXT_LOST, 54, 370, true);
    return ResultActions(p - float2(0, 36), TXT_RETRY, lerp(Palette(panel.rgb), Palette(accent, whiteNits), a));
}

float ScoreText(float2 p, uint points) {
    const uint shortScore[] = {'+', '0' + points};
    const uint longScore[] = {'+', '0' + points / 10, '0' + points % 10};
    p.y -= 11;
    return points < 10 ? DynamicText(p, 32, shortScore) : DynamicText(p, 32, longScore);
}

float4 EvolutionPopup(float2 p, uint elapsed, float4 bg) {
    uint level = SnakeLevel(game[0].shedCount);
    float t = float(elapsed) / EVOLUTION_MS;
    float2 head = (float2(game[0].head % COLS, game[0].head / COLS) + 0.5) * cellSize;
    float width = level < 10 ? 84 : level < 100 ? 100 : 116;
    float2 center = float2(clamp(head.x, width * 0.5 + 2, boardSize.x - width * 0.5 - 2),
                           head.y + (head.y < 146 ? 1 : -1) * (54 + 60 * t * (2 - t)));
    float2 q = p - round(center);
    if (abs(q.x) > width * 0.5 || abs(q.y) > 18) return bg;
    float3 accent = LevelInk(level, q.x + width * 0.5);
    float2 arrow = q - float2(width * 0.5 - 15, 0);
    float arrowInk = (abs(arrow.x) < 1.6 && abs(arrow.y) < 9) ||
                     (abs(arrow.x) < 8 && abs(arrow.y + 8 - abs(arrow.x)) < 2) ? 1 : 0;
    float a = max(arrowInk, LevelText(q + float2(width * 0.5 - 7, 0), level, 26));
    float3 color = lerp(Palette(ink, 40), Palette(accent, 960), a);
    float fade = 1 - smoothstep(0.58, 1, t);
    float edge = min(width * 0.5 - abs(q.x), 18 - abs(q.y));
    return lerp(bg, OutputColor(color, false, true), fade * saturate(edge) * lerp(0.82, 1, a));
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
        float width = points < 10 ? 36 : 54;
        float2 start = float2(clamp(center.x - width * 0.5, 2, boardSize.x - width - 2),
                              max(center.y - 23, 13));
        start.y -= min(60, start.y - 2) * t * (2 - t);
        float2 q = p - round(start);
        if (any(q < float2(-2, -6)) || any(q >= float2(width + 2, 28))) continue;
        float fill = ScoreText(q, points);
        float border = max(max(ScoreText(q + float2(2, 0), points), ScoreText(q - float2(2, 0), points)),
                           max(ScoreText(q + float2(0, 2), points), ScoreText(q - float2(0, 2), points)));
        if (fill > 0 || border > 0) {
            float alpha = max(fill, border) * (1 - smoothstep(0.18, 1.0, t));
            float3 inkColor = lerp(Palette(ink, 40), Palette(appleColors[pop.level], 960), fill);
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
    // Reuse the mascot and move the baked crown beside the best score.
    float2 artPos = p;
    if (p.y < BOARD_Y - BOARD_BORDER) {
        artPos.y = max(0, p.y - 17);
        if (p.x >= 330) artPos.x = abs(p.x - 950) < 22 ? p.x + 168 : 340;
    }
    float3 art = canvasArt.Load(int3(uint2(artPos), 0)).rgb;
    float3 color;
    if (all(abs(center) < boardSize * 0.5)) {
        color = Board(game, p - origin, Palette(art, 160), pulse, isRim, isFood);
        uint mode = game[0].mode;
        if (mode == FROZEN) mode = PLAYING;
        if (mode == PLAYING && game[0].popupCursor) {
            float4 result = ScoreEffects(p - origin, color, isRim, isFood);
            uint elapsed = EvolutionAge();
            if (elapsed < EVOLUTION_MS) result = EvolutionPopup(p - origin, elapsed, result);
            return result;
        }
        if (mode != PLAYING) color = Overlay(center, mode, game[0].head, pulse, color, isRim, isFood);
    } else {
        color = Ui(art);
        if (p.y < origin.y) color = Header(game, p, color);
        else if (p.y >= origin.y + boardSize.y) color = Footer(p, color);
        if (MenuOpen(game[0].mode) && frame.pauseView == PAUSE_NORMAL) color *= PauseScale();
    }
    return OutputColor(color, isRim, isFood);
}
