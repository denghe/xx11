#include "game.h"
#include "font.hlsli"

// The root descriptor table binds the header as t0 and the grid as t1.
StructuredBuffer<Game> game : register(t0);
StructuredBuffer<uint> cells : register(t1);

// Three vertices with clip-space positions (-1,1), (3,1), (-1,-3).
// Clipping the oversized triangle fills the viewport without a diagonal seam.
float4 Fullscreen(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}

static const float cellSize = CELL_SIZE;
static const float2 boardWorld = float2(COLS, ROWS) * cellSize;
static const float2 boardView = float2(BOARD_W, BOARD_H);
static const float2 boardOrigin = float2(BOARD_X, BOARD_Y);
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

bool Box(float2 p, float2 halfSize, float bevel) {
    float2 d = abs(p) - halfSize;
    return max(d.x, d.y) < 0 && d.x + d.y < -bevel;
}

float3 Apple(float2 p, float3 bg, bool onBoard, inout bool isFood, float gain = 1.0) {
    // Work in two-pixel steps to match the type and the square board.
    p = floor(p / 2) * 2 + 1;
    if (Box(p - float2(5, -12), float2(5, 3), 2)) {
        isFood = true;
        return Palette(mint, onBoard ? 480 : 260, gain);
    }
    if (abs(p.x) < 2 && p.y < -5 && p.y > -16) {
        isFood = true;
        return Palette(gold, onBoard ? 540 : 300, gain);
    }
    if (!Box(p - float2(0, 3), float2(14, 12), 6)) return bg;
    if (abs(p.x) < 3 && (p.y < -6 || p.y > 12)) return bg;
    if (Box(p + float2(6, 2), float2(2, 3), 0)) {
        isFood = true;
        return frame.hdr == HDR_ON && onBoard ? Palette(1, peakNits) : Palette(cream, 450, gain);
    }
    if (p.y > 8 || p.x > 9) {
        isFood = true;
        return Palette(float3(0.83, 0.15, 0.31), onBoard ? 580 : 300, gain);
    }
    isFood = true;
    return Palette(coral, onBoard ? 960 : 480, gain);
}

float3 Segment(StructuredBuffer<Game> game, uint cell, uint age, float2 p, float3 bg, inout bool isRim) {
    bool head = cell == game[0].head;
    float t = float(age) / game[0].length;
    float3 color = lerp(float3(0.10, 0.76, 0.72), lime, t);
    float whiteNits = head ? 500 : lerp(300, 410, t);

    // Draw a short bridge only between consecutive ages. Physically adjacent
    // sides of a U-turn must remain visually separate.
    if (!Box(p, head ? 17 : 15, 5)) {
        int2 step = abs(p.x) > abs(p.y) ? int2(sign(p.x), 0) : int2(0, sign(p.y));
        int2 neighbor = int2(cell % COLS, cell / COLS) + step;
        if (min(abs(p.x), abs(p.y)) > 10 || any(neighbor < 0) || any(neighbor >= int2(COLS, ROWS)))
            return bg;
        uint other = cells[neighbor.y * COLS + neighbor.x];
        return other && abs(int(other) - int(age)) == 1 ? Palette(color * 0.78, whiteNits) : bg;
    }
    if (head) {
        // Rotate just the face into a local coordinate system facing right.
        uint dir = game[0].direction;
        float2 face = dir & 1 ? p.yx : p;
        if (dir >= LEFT) face.x = -face.x;
        face.y = abs(face.y) - 8;
        if (Box(face - float2(5, 0), float2(5, 4), 1)) {
            if (Box(face - float2(7, 0), float2(3, 3), 0)) return Palette(ink);
            return Palette(cream, 660);
        }
        if (abs(face.x - 13) < 1.5 && abs(face.y + 4) < 1.5) return Palette(ink);
    } else if (age % 2 == 0 && Box(p, 4, 3)) {
        return Palette(color * 0.85, whiteNits);
    }
    if (p.y > (head ? 13 : 11)) color *= 0.74;
    // Control the rim independently of the dimmed scene.
    if (p.y < -11 && abs(p.x) < 9) {
        isRim = true;
        float rimWhite = head ? 940 : lerp(680, 800, t);
        return PaletteAtWhite(lerp(color, cream, 0.35), rimWhite * snakeRimScale);
    }
    return Palette(color, whiteNits);
}

float3 Board(StructuredBuffer<Game> game, float2 p, float pulse, inout bool isRim, inout bool isFood) {
    // SV_Position gives the center of a screen pixel. Integer division picks
    // one record in the compute grid, and the fractional part draws that cell.
    uint2 xy = uint2(p / cellSize);
    uint cell = xy.y * COLS + xy.x;
    float2 local = p - (float2(xy) + 0.5) * cellSize;
    float2 uv = p / boardWorld - 0.5;
    float3 bg = float3(0.064, 0.116, 0.164) * (1 - 0.72 * dot(uv, uv));
    if ((xy.x + xy.y) & 1) bg += float3(0.018, 0.030, 0.040);
    // Full grid lines stay visible when the 300-row board is zoomed out.
    if (abs(local.x) >= 17 || abs(local.y) >= 17) bg += 0.060;

    uint food = game[0].food;
    float2 toFood = p - (float2(food % COLS, food / COLS) + 0.5) * cellSize;
    bg = Palette(bg, 160);
    if (food < CELL_COUNT) {
        float falloff = exp2(-dot(toFood, toFood) / 960);
        if (frame.hdr == HDR_ON)
            bg += Palette(coral, 65 + 85 * pulse) * falloff;
        else
            bg += sdrGlowColor * ((0.9 + 0.4 * pulse) * falloff);
    }
    if (cell == food) return Apple(local, bg, true, isFood);
    uint age = cells[cell];
    if (age) return Segment(game, cell, age, local, bg, isRim);
    return bg;
}

static const uint gpuLabel[] = {'G','P','U'};
static const uint titleLabel[] = {'S','N','A','K','E'};
static const uint scoreLabel[] = {'S','C','O','R','E'};
static const uint bestLabel[] = {'B','E','S','T'};
static const uint sceneLabel[] = {'S','C','E','N','E'};
static const uint rimLabel[] = {'S','N','A','K','E',' ','R','I','M'};

float3 BrightnessSlider(float2 p, float3 bg) {
    bool rim = p.y >= (SCENE_SLIDER_Y + RIM_SLIDER_Y) * 0.5 - 10;
    p -= float2(SLIDER_X, rim ? RIM_SLIDER_Y : SCENE_SLIDER_Y);
    float3 accent = rim ? gold : mint;
    uint value = 100 + (rim ? frame.rimBrightnessOffset : frame.brightnessOffset);
    const uint percent[] = {value >= 1000 ? '1' : ' ', value >= 100 ? '0' + value / 100 % 10 : ' ',
                            '0' + value / 10 % 10, '0' + value % 10, '%'};
    float2 label = p + float2(SLIDER_HALF, 28);
    if (rim ? Text(label, 2, rimLabel) : Text(label, 2, sceneLabel)) return Ui(muted);
    if (Text(p + float2(58 - SLIDER_HALF, 28), 2, percent)) return Ui(accent, 300);

    float thumb = round(SLIDER_HALF * log10(value / 100.0));
    float2 d = p - float2(thumb, 0);
    if (Box(d, float2(8, 10), 4)) {
        if (abs(d.x) < 2 && abs(d.y) < 5) return Palette(ink);
        return Ui(cream, 280);
    }
    if (abs(p.x) <= SLIDER_HALF && abs(p.y) < 3)
        return p.x < thumb ? Ui(accent, 260) : Ui(muted * 0.48);
    if (abs(p.x) < 2 && p.y >= 5 && p.y < 10) return Ui(muted);
    return bg;
}

float3 Header(StructuredBuffer<Game> game, float2 p, float3 bg) {
    bool ignoredFood = false;
    if (abs(p.x - SLIDER_X) < SLIDER_HALF + 10)
        return BrightnessSlider(p, bg);
    // An S-shaped pixel mascot at the left of the wordmark.
    float2 v = floor((p - float2(40, 31)) / 4) + 0.5;
    if (Box(v - float2(11, 3), float2(3, 3), 1)) {
        if (v.y < 3 && v.x > 11 && v.x < 13) return Palette(ink);
        return Ui(lime, 340);
    }
    if (Box(v - float2(15, 4.5), float2(1, 0.5), 0)) return Ui(coral, 480);
    if (Box(v - float2(6, 2.5), float2(4, 1.5), 1) ||
        Box(v - float2(3.5, 5), float2(1.5, 4), 1) ||
        Box(v - float2(7, 7.5), float2(5, 1.5), 1) ||
        Box(v - float2(10.5, 10.5), float2(1.5, 4.5), 1) ||
        Box(v - float2(6, 13.5), float2(6, 1.5), 1)) return Ui(lerp(lime, mint, v.y / 15), 300);

    if (Text(p - float2(132, 40), 6, gpuLabel)) return Ui(mint, 300);
    if (Text(p - float2(266, 40), 6, titleLabel)) return Ui(cream);
    if (Text(p - float2(944, 32), 2, scoreLabel)) return Ui(muted);
    if (Text(p - float2(1160, 32), 2, bestLabel)) return Ui(muted);
    if (Number(p - float2(944, 57), game[0].score)) return Ui(cream, 250);
    if (Number(p - float2(1160, 57), game[0].best)) return Ui(gold, 380);
    if (abs(p.x - 1056) < 1 && abs(p.y - 60) < 24) return Ui(muted * 0.35);

    float2 crown = floor((p - float2(1118, 62)) / 3) + 0.5;
    if (abs(crown.x) < 6 && crown.y < 4 &&
        (crown.y > 2 || (crown.y < 1 && crown.y + 5 > min(abs(crown.x), 6 - abs(crown.x)) * 1.4)))
        return Ui(gold, 560);
    return Apple(p - float2(908, 60), bg, false, ignoredFood, ChromeGain());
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
static const uint speedLabel[] = {'S','P','E','E','D'};
static const uint autoKeyLabel[] = {'G'};
static const uint autoLabel[] = {'A','U','T','O'};
static const uint blockedLabel[] = {'B','L','O','C','K'};
static const uint copiedLabel[] = {'C','O','P','I','E','D'};
static const uint failedLabel[] = {'C','O','P','Y',' ','F','A','I','L','E','D'};
static const uint jxrSavedLabel[] = {'J','X','R',' ','S','A','V','E','D'};
static const uint pngSavedLabel[] = {'P','N','G',' ','S','A','V','E','D'};
static const uint saveFailedLabel[] = {'S','A','V','E',' ','F','A','I','L','E','D'};

template<int N>
float3 Key(float2 p, const uint letters[N]) {
    float2 halfSize = float2(N * 6 + 8, 17);
    if (Text(p + float2(N * 6 - 1, 7), 2, letters)) return Ui(cream);
    return Ui(Box(p, halfSize - float2(2, 3), 3) ? muted * 0.23 : muted * 0.44);
}

float SpeedFraction(float speed) {
    speed = clamp(speed, SPEED_MIN, SPEED_MAX);
    return speed >= 1 ? log10(speed) / log10(SPEED_MAX) : -log10(speed) / log10(SPEED_MIN);
}

float3 SpeedSlider(float2 p, float3 bg) {
    if (p.y < 704 || p.y >= 740 || p.x >= 512) return bg;
    if (Text(p - float2(SPEED_LABEL_X, 710), 2, speedLabel)) return Ui(muted);

    float speed = frame.speed > 0 ? frame.speed : 1.0f;
    speed = clamp(speed, SPEED_MIN, SPEED_MAX);
    uint chars[6] = {' ', ' ', ' ', ' ', ' ', ' '};
    if (speed < 10) {
        uint value = min(99u, uint(round(speed * 10)));
        chars[0] = '0' + value / 10;
        chars[1] = '.';
        chars[2] = '0' + value % 10;
        chars[3] = 'X';
    } else if (speed < 100) {
        uint value = uint(round(speed));
        chars[0] = '0' + value / 10;
        chars[1] = '0' + value % 10;
        chars[2] = 'X';
    } else if (speed < 1000) {
        uint value = uint(round(speed));
        chars[0] = '0' + value / 100;
        chars[1] = '0' + value / 10 % 10;
        chars[2] = '0' + value % 10;
        chars[3] = 'X';
    } else if (speed < 10000) {
        uint value = uint(round(speed));
        chars[0] = '0' + value / 1000;
        chars[1] = '0' + value / 100 % 10;
        chars[2] = '0' + value / 10 % 10;
        chars[3] = '0' + value % 10;
        chars[4] = 'X';
    } else {
        chars[0] = '1';
        chars[1] = '0';
        chars[2] = '0';
        chars[3] = '0';
        chars[4] = '0';
        chars[5] = 'X';
    }
    if (Text6(p - float2(SPEED_VALUE_X, 710), 2, chars)) return Ui(mint, 260);

    float2 q = p - float2(SPEED_X, SPEED_Y);
    if (abs(q.x) > SPEED_HALF + 10 || abs(q.y) > 14) return bg;
    float thumb = SPEED_HALF * SpeedFraction(speed);
    float2 d = q - float2(thumb, 0);
    if (Box(d, float2(8, 10), 4)) {
        if (abs(d.x) < 2 && abs(d.y) < 5) return Palette(ink);
        return Ui(cream, 280);
    }
    if (abs(q.x) <= SPEED_HALF && abs(q.y) < 3)
        return q.x < thumb ? Ui(mint, 260) : Ui(muted * 0.48);
    return bg;
}

float3 Footer(float2 p, float3 bg) {
    if (frame.fps && p.y >= 778 && p.x < 146) {
        if (Text(p - float2(40, 778), 2, fpsLabel)) return Ui(muted);
        uint fps = min(frame.fps, 99999u);
        const uint digits[] = {'0' + fps / 10000, '0' + fps / 1000 % 10, '0' + fps / 100 % 10,
                               '0' + fps / 10 % 10, '0' + fps % 10};
        uint skip = fps < 10 ? 4 : fps < 100 ? 3 : fps < 1000 ? 2 : fps < 10000 ? 1 : 0;
        if (p.x >= 86 && Text(p - float2(86 - 12 * skip, 778), 2, digits)) return Ui(mint, 260);
    }
    if ((frame.captureStatus & COPY_OK) && Text(p - float2(997, 778), 2, copiedLabel)) return Ui(mint);
    if ((frame.captureStatus & COPY_FAILED) && Text(p - float2(967, 778), 2, failedLabel)) return Ui(coral);
    if ((frame.captureStatus & JXR_SAVED) && Text(p - float2(789, 778), 2, jxrSavedLabel)) return Ui(mint);
    if ((frame.captureStatus & PNG_SAVED) && Text(p - float2(789, 778), 2, pngSavedLabel)) return Ui(mint);
    if ((frame.captureStatus & SAVE_FAILED) && Text(p - float2(777, 778), 2, saveFailedLabel)) return Ui(coral);

    // Speed and auto controls occupy the blank upper band of the footer.
    if (p.y >= 704 && p.y < 740) {
        float3 speed = SpeedSlider(p, bg);
        if (any(speed != bg)) return speed;
        if (Box(p - float2(SPEED_AUTO_X, SPEED_AUTO_Y), float2(14, 17), 5))
            return Key(p - float2(SPEED_AUTO_X, SPEED_AUTO_Y), autoKeyLabel);
        if (Text(p - float2(SPEED_AUTO_X + 26, 710), 2, autoLabel)) return Ui(muted);
        float2 autoStatus = p - float2(SPEED_AUTO_X + 80, 710);
        if (game[0].autoMode == 2) {
            if (Text(autoStatus, 2, blockedLabel)) return Ui(coral);
        } else if (game[0].autoMode) {
            if (Text(autoStatus, 2, onLabel)) return Ui(mint, 260);
        } else if (Text(autoStatus, 2, offLabel)) {
            return Ui(gold, 260);
        }
        return bg;
    }

    p.y -= 755;
    if (Box(p - float2(72, 0), float2(32, 17), 5)) return Key(p - float2(72, 0), keysLabel);
    if (Box(p - float2(308, 0), float2(38, 17), 5)) return Key(p - float2(308, 0), spaceLabel);
    if (Box(p - float2(474, 0), float2(14, 17), 5)) return Key(p - float2(474, 0), resetKey);
    if (Box(p - float2(616, 0), float2(14, 17), 5)) return Key(p - float2(616, 0), fullscreenKey);
    if (Box(p - float2(806, 0), float2(14, 17), 5)) return Key(p - float2(806, 0), vsyncKey);
    if (Box(p - float2(990, 0), float2(14, 17), 5)) return Key(p - float2(990, 0), hdrKey);
    if (Box(p - float2(1160, 0), float2(26, 17), 5)) return Key(p - float2(1160, 0), escLabel);

    // Four direction arrows share a single shape rotated into each slot.
    float2 arrow = p - float2(140, 0);
    if (abs(arrow.x) < 30) {
        int i = int((arrow.x + 30) / 15);
        arrow.x -= i * 15 - 22.5;
        if (i == 1 || i == 2) arrow = arrow.yx;
        if (i < 2) arrow.x = -arrow.x;
        if ((abs(arrow.y) <= 1 && abs(arrow.x) < 6) ||
            (abs(arrow.x + abs(arrow.y) - 4) <= 1.5 && abs(arrow.y) < 6)) return Ui(muted);
    }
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
        float2 v = floor((p + float2(134, 0)) / 3);
        if (v.x >= -2 && v.x + abs(v.y) < 2) {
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
    if (!Box(p, float2(208, 86), 16)) {
        isRim = false;
        isFood = false;
        return board * (frame.hdr == HDR_ON ? 0.32 : 0.72);
    }
    isRim = false;
    isFood = false;
    float whiteNits = mode == LOST ? 700 : mode == WON ? 500 : 320;
    if (!Box(p, float2(205, 83), 15)) return Palette(accent * 0.8, whiteNits);
    if (mode == PAUSED && Text(p + float2(105, 48), 6, pausedLabel)) return Palette(accent, whiteNits);
    if (mode == LOST && Text(p + float2(159, 48), 6, lostLabel)) return Palette(accent, whiteNits);
    if (mode == WON && Text(p + float2(123, 48), 6, wonLabel)) return Palette(accent, whiteNits);
    if (mode == PAUSED ? Text(p - float2(-89, 27), 2, resumeLabel)
                       : Text(p - float2(-83, 27), 2, retryLabel)) return Palette(cream);
    return Palette(ink);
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
    float pulse = 0.5 + 0.5 * sin((frame.timeMs % 2000) * 0.003141593);
    bool isRim = false;
    bool isFood = false;
    float3 color = Palette(ink + float3(0.012, 0.025, 0.036) * saturate(1 - p.y / CANVAS_H));
    if (p.y < boardOrigin.y) {
        color = Header(game, p, color);
    } else if (p.y > boardOrigin.y + boardView.y) {
        color = Footer(p, color);
    } else {
        // The camera follows the head. Near an edge it stops at the board
        // boundary so the playfield never shows empty space beyond that edge.
        float fitZoom = min(boardView.x / COLS, boardView.y / ROWS);
        float zoom = max(frame.zoom > 0 ? frame.zoom : fitZoom, fitZoom);
        float2 halfCells = boardView * 0.5 / zoom;
        float2 headCell = float2(game[0].head % COLS, game[0].head / COLS) + 0.5;
        float2 camera = headCell;
        camera.x = 2 * halfCells.x >= COLS ? COLS * 0.5 : clamp(headCell.x, halfCells.x, COLS - halfCells.x);
        camera.y = 2 * halfCells.y >= ROWS ? ROWS * 0.5 : clamp(headCell.y, halfCells.y, ROWS - halfCells.y);

        float2 local = p - boardOrigin;
        float2 cellF = (local - boardView * 0.5) / zoom + camera;
        if (all(cellF >= 0) && all(cellF < float2(COLS, ROWS))) {
            color = Board(game, cellF * cellSize, pulse, isRim, isFood);
            uint mode = game[0].mode;
            if (mode != PLAYING)
                color = Overlay(local - boardView * 0.5, mode, game[0].head, pulse, color, isRim, isFood);
        } else {
            color = Palette(ink + float3(0.012, 0.025, 0.036) * saturate(1 - p.y / CANVAS_H));
        }
    }
    return OutputColor(color, isRim, isFood);
}
