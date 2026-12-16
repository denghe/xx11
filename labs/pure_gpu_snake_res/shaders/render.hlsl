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
static const float3 sdrGlowColor = float3(1.00, 0.16, 0.20);

float3 ToLinear(float3 color) {
    return select(color <= 0.04045, color / 12.92, pow((color + 0.055) / 1.055, 2.4));
}

float3 ToSrgb(float3 color) {
    return select(color <= 0.0031308, color * 12.92, 1.055 * pow(color, 1 / 2.4) - 0.055);
}

float4 OutputColor(float3 color, bool isRim = false, bool isFood = false) {
    const float percent = (100 + (isRim ? frame.rimBrightnessOffset : frame.brightnessOffset)) / 100.0;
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

float3 Apple(float2 p, float3 bg, bool onBoard, inout bool isFood) {
    if (any(abs(p) >= cellSize * 0.5)) return bg;
    uint row = onBoard && frame.timeMs % 3000 >= 2250 ? 8 : 7;
    uint2 pos = Tile(row, row == 8 ? Loop(12, 16) : Loop(12, 12), p);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return bg;
    isFood = onBoard;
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
    return other && samePath && abs(int(other & 255u) - int(age & 255u)) == 1;
}

uint BodyRow(uint cell, uint value, inout float2 local) {
    int2 xy = int2(cell % COLS, cell / COLS);
    bool right = Connected(xy + int2(1, 0), value);
    bool left = Connected(xy - int2(1, 0), value);
    bool down = Connected(xy + int2(0, 1), value);
    bool up = Connected(xy - int2(0, 1), value);
    bool skinEnd = (value & CELL_KIND_MASK) != 0 && uint(right) + uint(left) + uint(down) + uint(up) <= 1;
    if ((value & 255u) == 1 || skinEnd) {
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
        row = BodyRow(cell, age, local);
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

float3 Skin(uint cell, uint value, float2 local, float3 bg) {
    uint row = BodyRow(cell, value, local);
    uint2 pos = Tile(row, 0, local);
    float4 art = sprites.Load(int3(pos, 0));
    if (!art.a) return bg;
    bool rotten = (value & CELL_KIND_MASK) == ROTTEN_CELL;
    float4 mask = materials.Load(int3(pos, 0));
    float shade = dot(art.rgb, float3(0.25, 0.55, 0.20));
    float3 tint = rotten ? float3(0.58, 0.88, 0.22) : float3(0.92, 0.66, 0.34);
    float grain = frac(sin(dot(float2(pos), float2(12.9898, 78.233))) * 43758.5453);
    // A hollow amber shell blocks movement; green, broken flakes are edible.
    float coverage = rotten ? (grain > 0.28 ? 0.9 : 0.2) : lerp(0.3, 1.0, mask.r);
    float3 color = tint * lerp(0.4, 1.0, shade);
    return lerp(bg, Palette(color, rotten ? 300 : 360), art.a * coverage);
}

float3 Board(StructuredBuffer<Game> game, float2 p, float3 bg, float pulse, inout bool isRim, inout bool isFood) {
    uint2 xy = uint2(p / cellSize);
    uint cell = xy.y * COLS + xy.x;
    float2 local = p - (float2(xy) + 0.5) * cellSize;
    // Only nearby apples contribute a visible halo, regardless of apple count.
    float falloff = 0;
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            int2 other = int2(xy) + int2(dx, dy);
            if (any(other < 0) || any(other >= int2(COLS, ROWS))) continue;
            if (cells[other.y * COLS + other.x] != APPLE_CELL) continue;
            float2 toFood = p - (float2(other) + 0.5) * cellSize;
            falloff += exp2(-dot(toFood, toFood) / 960);
        }
    }
    if (frame.hdr == HDR_ON) bg += Palette(coral, 65 + 85 * pulse) * falloff;
    else bg += sdrGlowColor * ((0.9 + 0.4 * pulse) * falloff);
    uint value = cells[cell], kind = value & CELL_KIND_MASK;
    if (kind == APPLE_CELL) return Apple(local, bg, true, isFood);
    if (kind == SKIN_CELL || kind == ROTTEN_CELL) bg = Skin(cell, value, local, bg);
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
static const uint rimLabel[] = {'S','N','A','K','E',' ','R','I','M'};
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

float3 BrightnessSlider(float2 p, float3 bg, bool rim) {
    p -= float2(rim ? RIM_SLIDER_X : SCENE_SLIDER_X, SLIDER_Y);
    float3 accent = rim ? gold : mint;
    uint value = 100 + (rim ? frame.rimBrightnessOffset : frame.brightnessOffset);
    const uint percent[] = {value >= 1000 ? '1' : ' ', value >= 100 ? '0' + value / 100 % 10 : ' ',
                            '0' + value / 10 % 10, '0' + value % 10, '%'};
    float2 label = p + float2(SLIDER_HALF, 24);
    if (rim ? Text(label, 2, rimLabel) : Text(label, 2, sceneLabel)) return Ui(muted);
    if (Text(p + float2(58 - SLIDER_HALF, 24), 2, percent)) return Ui(accent, 300);

    return SliderTrack(p, bg, accent, SLIDER_HALF * log10(value / 100.0));
}

float3 Header(StructuredBuffer<Game> game, float2 p, float3 bg) {
    bool ignoredFood = false;
    if (p.y >= SLIDER_Y - 24) {
        if (abs(p.x - SCENE_SLIDER_X) < SLIDER_HALF + 10) return BrightnessSlider(p, bg, false);
        if (abs(p.x - RIM_SLIDER_X) < SLIDER_HALF + 10) return BrightnessSlider(p, bg, true);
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
    const uint lengthInfo[] = {'0' + length / 10, '0' + length % 10, '/', '2', '5'};
    const uint appleInfo[] = {'0' + apples / 100 % 10, '0' + apples / 10 % 10, '0' + apples % 10};
    const uint redInfo[] = {'0' + game[0].redEaten % 3, '/', '3'};
    if (Text(p - float2(396, 37), 3, lengthInfo)) return Ui(mint);
    if (Text(p - float2(556, 37), 3, appleInfo)) return Ui(coral);
    if (Text(p - float2(716, 37), 3, redInfo)) return Ui(gold);
    if (Text(p - float2(944, 9), 2, scoreLabel)) return Ui(muted);
    if (Text(p - float2(1160, 9), 2, bestLabel)) return Ui(muted);
    if (Number(p - float2(944, 31), game[0].score)) return Ui(cream, 250);
    if (Number(p - float2(1160, 31), game[0].best)) return Ui(gold, 380);

    return Apple(p - float2(908, 34), bg, false, ignoredFood);
}

static const uint keysLabel[] = {'W','A','S','D'};
static const uint moveLabel[] = {'M','O','V','E'};
static const uint spaceLabel[] = {'S','P','A','C','E'};
static const uint pauseLabel[] = {'P','A','U','S','E'};
static const uint resetKey[] = {'R'};
static const uint resetLabel[] = {'R','E','S','E','T'};
static const uint fullscreenKey[] = {'F'};
static const uint fullscreenLabel[] = {'F','U','L','L','S','C','R','E','E','N'};
static const uint windowLabel[] = {'W','I','N','D','O','W','E','D'};
static const uint vsyncKey[] = {'V'};
static const uint vsyncLabel[] = {'V','S','Y','N','C'};
static const uint hdrKey[] = {'H'};
static const uint hdrLabel[] = {'H','D','R'};
static const uint unavailableLabel[] = {'N','/','A'};
static const uint onLabel[] = {'O','N'};
static const uint offLabel[] = {'O','F','F'};
static const uint escLabel[] = {'E','S','C'};
static const uint exitLabel[] = {'E','X','I','T'};
static const uint fpsLabel[] = {'F','P','S'};
static const uint copiedLabel[] = {'C','O','P','I','E','D'};
static const uint failedLabel[] = {'C','O','P','Y',' ','F','A','I','L','E','D'};
static const uint jxrSavedLabel[] = {'J','X','R',' ','S','A','V','E','D'};
static const uint pngSavedLabel[] = {'P','N','G',' ','S','A','V','E','D'};
static const uint saveFailedLabel[] = {'S','A','V','E',' ','F','A','I','L','E','D'};
static const uint skinRuleLabel[] = {'S','K','I','N',':',' ','A','M','B','E','R',' ','B','L','O','C','K','S',',',' ',
                                   'G','R','E','E','N',' ','F','E','E','D','S'};

float3 Footer(float2 p, float3 bg) {
    if (Text(p - float2(46, 722), 2, skinRuleLabel)) return Ui(gold);
    const uint soundLabel[] = {'M',' ','S','O','U','N','D',' ', 'O',
                               frame.soundOff ? 'F' : 'N', frame.soundOff ? 'F' : ' '};
    if (Text(p - float2(960, 722), 2, soundLabel)) return Ui(frame.soundOff ? muted : mint);
    if (frame.fps && p.x >= 1128) {
        if (Text(p - float2(1128, 722), 2, fpsLabel)) return Ui(muted);
        uint fps = min(frame.fps, 99999u);
        const uint digits[] = {'0' + fps / 10000, '0' + fps / 1000 % 10, '0' + fps / 100 % 10,
                               '0' + fps / 10 % 10, '0' + fps % 10};
        uint skip = fps < 10 ? 4 : fps < 100 ? 3 : fps < 1000 ? 2 : fps < 10000 ? 1 : 0;
        if (p.x >= 1174 && Text(p - float2(1174 - 12 * skip, 722), 2, digits)) return Ui(mint, 260);
    }
    if ((frame.captureStatus & COPY_OK) && Text(p - float2(740, 722), 2, copiedLabel)) return Ui(mint);
    if ((frame.captureStatus & COPY_FAILED) && Text(p - float2(710, 722), 2, failedLabel)) return Ui(coral);
    if ((frame.captureStatus & JXR_SAVED) && Text(p - float2(540, 722), 2, jxrSavedLabel)) return Ui(mint);
    if ((frame.captureStatus & PNG_SAVED) && Text(p - float2(540, 722), 2, pngSavedLabel)) return Ui(mint);
    if ((frame.captureStatus & SAVE_FAILED) && Text(p - float2(528, 722), 2, saveFailedLabel)) return Ui(coral);
    p.y -= 766;
    if (Text(p + float2(-49, 7), 2, keysLabel) || Text(p + float2(-279, 7), 2, spaceLabel) ||
        Text(p + float2(-469, 7), 2, resetKey) || Text(p + float2(-611, 7), 2, fullscreenKey) ||
        Text(p + float2(-801, 7), 2, vsyncKey) || Text(p + float2(-985, 7), 2, hdrKey) ||
        Text(p + float2(-1143, 7), 2, escLabel)) return Ui(cream);
    if (Text(p - float2(176, -7), 2, moveLabel) || Text(p - float2(354, -7), 2, pauseLabel) ||
        Text(p - float2(496, -7), 2, resetLabel) || Text(p - float2(828, -7), 2, vsyncLabel) ||
        Text(p - float2(1012, -7), 2, hdrLabel) || Text(p - float2(1194, -7), 2, exitLabel))
        return Ui(muted);
    float2 mode = p - float2(638, -7);
    if (frame.fullscreenWidth ? Text(mode, 2, windowLabel) : Text(mode, 2, fullscreenLabel))
        return Ui(muted);
    float2 status = p - float2(894, -7);
    if (frame.vsyncOff ? Text(status, 2, offLabel) : Text(status, 2, onLabel))
        return Ui(frame.vsyncOff ? gold : mint, 260);
    status = p - float2(1054, -7);
    if (frame.hdr == HDR_UNAVAILABLE) {
        if (Text(status, 2, unavailableLabel)) return Ui(muted);
    } else if (frame.hdr == HDR_ON ? Text(status, 2, onLabel) : Text(status, 2, offLabel)) {
        return Ui(frame.hdr == HDR_ON ? mint : gold, 300);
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
        return board * (frame.hdr == HDR_ON ? 0.32 : 0.72);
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
        if (mode != PLAYING) color = Overlay(center, mode, game[0].head, pulse, color, isRim, isFood);
    } else {
        color = Ui(art);
        if (p.y < origin.y) color = Header(game, p, color);
        else if (p.y >= origin.y + boardSize.y) color = Footer(p, color);
    }
    return OutputColor(color, isRim, isFood);
}
