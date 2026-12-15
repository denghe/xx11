#include "game.h"
#include "font.hlsli"

// Three vertices with clip-space positions (-1,1), (3,1), (-1,-3).
// Clipping the oversized triangle fills the viewport without a diagonal seam.
float4 Fullscreen(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}

static const float2 origin = float2(72, 128);
static const float cellSize = 36;
static const float2 boardSize = float2(COLS, ROWS) * cellSize;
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

// Each material gets a white level. Scale all channels together in linear
// light to preserve the palette's hues and the shading within each sprite.
float3 Palette(float3 color, float whiteNits = paperWhite) {
    if (frame.hdr != HDR_ON) return color;
    float3 rgb = select(color <= 0.04045, color / 12.92, pow((color + 0.055) / 1.055, 2.4));
    return rgb * (whiteNits / scRGBUnit);
}

bool Box(float2 p, float2 halfSize, float bevel) {
    float2 d = abs(p) - halfSize;
    return max(d.x, d.y) < 0 && d.x + d.y < -bevel;
}

float3 Apple(float2 p, float3 bg, bool onBoard) {
    // Work in two-pixel steps to match the type and the square board.
    p = floor(p / 2) * 2 + 1;
    if (Box(p - float2(5, -12), float2(5, 3), 2)) return Palette(mint, onBoard ? 480 : 260);
    if (abs(p.x) < 2 && p.y < -5 && p.y > -16) return Palette(gold, onBoard ? 540 : 300);
    if (!Box(p - float2(0, 3), float2(14, 12), 6)) return bg;
    if (abs(p.x) < 3 && (p.y < -6 || p.y > 12)) return bg;
    if (Box(p + float2(6, 2), float2(2, 3), 0))
        return frame.hdr == HDR_ON && onBoard ? peakNits / scRGBUnit : Palette(cream, 450);
    if (p.y > 8 || p.x > 9) return Palette(float3(0.83, 0.15, 0.31), onBoard ? 580 : 300);
    return Palette(coral, onBoard ? 960 : 480);
}

float3 Segment(StructuredBuffer<Game> game, uint cell, uint age, float2 p, float3 bg) {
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
        uint other = game[0].cells[neighbor.y * COLS + neighbor.x];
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
    if (p.y < -11 && abs(p.x) < 9)
        return Palette(lerp(color, cream, 0.35), head ? 940 : lerp(680, 800, t));
    return Palette(color, whiteNits);
}

float3 Board(StructuredBuffer<Game> game, float2 p, float pulse) {
    // SV_Position gives the center of a screen pixel. Integer division picks
    // one record in the compute grid, and the fractional part draws that cell.
    uint2 xy = uint2(p / cellSize);
    uint cell = xy.y * COLS + xy.x;
    float2 local = p - (float2(xy) + 0.5) * cellSize;
    float2 uv = p / boardSize - 0.5;
    float3 bg = float3(0.064, 0.116, 0.164) * (1 - 0.72 * dot(uv, uv));
    if ((xy.x + xy.y) & 1) bg += float3(0.006, 0.011, 0.014);
    if (all(abs(local) >= 17)) bg += 0.080;

    uint food = game[0].food;
    float2 toFood = p - (float2(food % COLS, food / COLS) + 0.5) * cellSize;
    bg = Palette(bg, 160);
    if (food < CELL_COUNT) {
        float falloff = exp2(-dot(toFood, toFood) / 960);
        if (frame.hdr == HDR_ON)
            bg += Palette(coral, 65 + 85 * pulse) * falloff;
        else
            bg += coral * (0.12 + 0.08 * pulse) * falloff;
    }
    if (cell == food) return Apple(local, bg, true);
    uint age = game[0].cells[cell];
    if (age) return Segment(game, cell, age, local, bg);
    return bg;
}

static const uint gpuLabel[] = {'G','P','U'};
static const uint titleLabel[] = {'S','N','A','K','E'};
static const uint scoreLabel[] = {'S','C','O','R','E'};
static const uint bestLabel[] = {'B','E','S','T'};
static const uint lowLabel[] = {'2','0','0'};
static const uint midLabel[] = {'4','0','0'};
static const uint peakLabel[] = {'1','0','0','0'};
static const uint sdrLabel[] = {'S','D','R'};

// Compare neutral patches in the same capture, outside the board's pause overlay.
float3 WhiteLevels(float2 p, float3 bg) {
    if (frame.hdr != HDR_ON) {
        if (all(abs(p) < float2(28, 21))) return 1;
        return Text(p - float2(-17, 28), 2, sdrLabel) ? Palette(cream) : bg;
    }
    if (abs(p.y) < 21) {
        if (abs(p.x + 75) < 28) return 200 / scRGBUnit;
        if (abs(p.x) < 28) return 400 / scRGBUnit;
        if (abs(p.x - 75) < 28) return peakNits / scRGBUnit;
    }
    if (Text(p - float2(-92, 28), 2, lowLabel) || Text(p - float2(-17, 28), 2, midLabel) ||
        Text(p - float2(52, 28), 2, peakLabel)) return Palette(cream);
    return bg;
}

float3 Header(StructuredBuffer<Game> game, float2 p, float3 bg) {
    if (frame.showLevels && abs(p.x - 615) < 110) return WhiteLevels(p - float2(615, 51), bg);
    // An S-shaped pixel mascot at the left of the wordmark.
    float2 v = floor((p - float2(68, 31)) / 4) + 0.5;
    if (Box(v - float2(11, 3), float2(3, 3), 1)) {
        if (v.y < 3 && v.x > 11 && v.x < 13) return Palette(ink);
        return Palette(lime, 340);
    }
    if (Box(v - float2(15, 4.5), float2(1, 0.5), 0)) return Palette(coral, 480);
    if (Box(v - float2(6, 2.5), float2(4, 1.5), 1) ||
        Box(v - float2(3.5, 5), float2(1.5, 4), 1) ||
        Box(v - float2(7, 7.5), float2(5, 1.5), 1) ||
        Box(v - float2(10.5, 10.5), float2(1.5, 4.5), 1) ||
        Box(v - float2(6, 13.5), float2(6, 1.5), 1)) return Palette(lerp(lime, mint, v.y / 15), 300);

    if (Text(p - float2(154, 40), 6, gpuLabel)) return Palette(mint, 300);
    if (Text(p - float2(288, 40), 6, titleLabel)) return Palette(cream);
    if (Text(p - float2(800, 32), 2, scoreLabel)) return Palette(muted);
    if (Text(p - float2(1008, 32), 2, bestLabel)) return Palette(muted);
    if (Number(p - float2(800, 57), game[0].score)) return Palette(cream, 250);
    if (Number(p - float2(1008, 57), game[0].best)) return Palette(gold, 380);
    if (abs(p.x - 934) < 1 && abs(p.y - 60) < 24) return Palette(muted * 0.35);

    float2 crown = floor((p - float2(974, 62)) / 3) + 0.5;
    if (abs(crown.x) < 6 && crown.y < 4 &&
        (crown.y > 2 || (crown.y < 1 && crown.y + 5 > min(abs(crown.x), 6 - abs(crown.x)) * 1.4)))
        return Palette(gold, 560);
    return Apple(p - float2(765, 60), bg, false);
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
static const uint copiedLabel[] = {'C','O','P','I','E','D'};
static const uint failedLabel[] = {'C','O','P','Y',' ','F','A','I','L','E','D'};
static const uint jxrSavedLabel[] = {'J','X','R',' ','S','A','V','E','D'};
static const uint pngSavedLabel[] = {'P','N','G',' ','S','A','V','E','D'};
static const uint saveFailedLabel[] = {'S','A','V','E',' ','F','A','I','L','E','D'};

template<int N>
float3 Key(float2 p, const uint letters[N]) {
    float2 halfSize = float2(N * 6 + 8, 17);
    if (Text(p + float2(N * 6 - 1, 7), 2, letters)) return Palette(cream);
    return Palette(Box(p, halfSize - float2(2, 3), 3) ? muted * 0.23 : muted * 0.44);
}

float3 Footer(float2 p, float3 bg) {
    if ((frame.captureStatus & COPY_OK) && Text(p - float2(879, 778), 2, copiedLabel)) return Palette(mint);
    if ((frame.captureStatus & COPY_FAILED) && Text(p - float2(849, 778), 2, failedLabel)) return Palette(coral);
    if ((frame.captureStatus & JXR_SAVED) && Text(p - float2(701, 778), 2, jxrSavedLabel)) return Palette(mint);
    if ((frame.captureStatus & PNG_SAVED) && Text(p - float2(701, 778), 2, pngSavedLabel)) return Palette(mint);
    if ((frame.captureStatus & SAVE_FAILED) && Text(p - float2(689, 778), 2, saveFailedLabel)) return Palette(coral);
    p.y -= 755;
    if (Box(p - float2(92, 0), float2(32, 17), 5)) return Key(p - float2(92, 0), keysLabel);
    if (Box(p - float2(298, 0), float2(38, 17), 5)) return Key(p - float2(298, 0), spaceLabel);
    if (Box(p - float2(434, 0), float2(14, 17), 5)) return Key(p - float2(434, 0), resetKey);
    if (Box(p - float2(546, 0), float2(14, 17), 5)) return Key(p - float2(546, 0), fullscreenKey);
    if (Box(p - float2(718, 0), float2(14, 17), 5)) return Key(p - float2(718, 0), vsyncKey);
    if (Box(p - float2(872, 0), float2(14, 17), 5)) return Key(p - float2(872, 0), hdrKey);
    if (Box(p - float2(1012, 0), float2(26, 17), 5)) return Key(p - float2(1012, 0), escLabel);

    // Four direction arrows share a single shape rotated into each slot.
    float2 arrow = p - float2(160, 0);
    if (abs(arrow.x) < 30) {
        int i = int((arrow.x + 30) / 15);
        arrow.x -= i * 15 - 22.5;
        if (i == 1 || i == 2) arrow = arrow.yx;
        if (i < 2) arrow.x = -arrow.x;
        if ((abs(arrow.y) <= 1 && abs(arrow.x) < 6) ||
            (abs(arrow.x + abs(arrow.y) - 4) <= 1.5 && abs(arrow.y) < 6)) return Palette(muted);
    }
    if (Text(p - float2(196, -7), 2, moveLabel) || Text(p - float2(344, -7), 2, pauseLabel) ||
        Text(p - float2(456, -7), 2, resetLabel) || Text(p - float2(740, -7), 2, vsyncLabel) ||
        Text(p - float2(894, -7), 2, hdrLabel) || Text(p - float2(1046, -7), 2, exitLabel))
        return Palette(muted);
    float2 mode = p - float2(568, -7);
    if (frame.fullscreenWidth ? Text(mode, 2, windowLabel) : Text(mode, 2, fullscreenLabel))
        return Palette(muted);
    float2 status = p - float2(806, -7);
    if (frame.vsyncOff ? Text(status, 2, offLabel) : Text(status, 2, onLabel))
        return Palette(frame.vsyncOff ? gold : mint, 260);
    status = p - float2(936, -7);
    if (frame.hdr == HDR_UNAVAILABLE) {
        if (Text(status, 2, unavailableLabel)) return Palette(muted);
    } else if (frame.hdr == HDR_ON ? Text(status, 2, onLabel) : Text(status, 2, offLabel)) {
        return Palette(frame.hdr == HDR_ON ? mint : gold, 300);
    }
    return bg;
}

static const uint startLabel[] = {'S','P','A','C','E',' ','T','O',' ','S','T','A','R','T'};
static const uint pausedLabel[] = {'P','A','U','S','E','D'};
static const uint lostLabel[] = {'G','A','M','E',' ','O','V','E','R'};
static const uint wonLabel[] = {'Y','O','U',' ','W','I','N'};
static const uint resumeLabel[] = {'S','P','A','C','E',' ','T','O',' ','R','E','S','U','M','E'};
static const uint retryLabel[] = {'S','P','A','C','E',' ','T','O',' ','R','E','T','R','Y'};

float3 Overlay(float2 p, uint mode, uint head, float pulse, float3 board) {
    if (mode == READY) {
        p.y -= 155;
        if (Text(p + float2(110, 10), 3, startLabel)) return Palette(cream);
        // A pulsing play glyph marks the start prompt.
        float2 v = floor((p + float2(134, 0)) / 3);
        if (v.x >= -2 && v.x + abs(v.y) < 2) return Palette(lerp(mint, lime, pulse), 340 + 160 * pulse);
        return board;
    }

    // Put the status panel across the board from the head. A player can
    // still see the collision or plan the next turn while paused.
    p.y -= head / COLS < ROWS / 2 ? 153 : -153;
    float3 accent = mode == LOST ? coral : mode == WON ? gold : mint;
    if (!Box(p, float2(208, 86), 16)) return board * (frame.hdr == HDR_ON ? 0.32 : 0.72);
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
    // Slot 1 aliases the compute UAV as a read-only StructuredBuffer. The
    // transition in Gpu::submit guarantees that we see this frame's results.
    StructuredBuffer<Game> game = ResourceDescriptorHeap[STATE_SRV];
    float2 p = position.xy;
    if (frame.fullscreenWidth) {
        // Fit the logical canvas to the monitor without stretching the cells.
        float2 screen = float2(frame.fullscreenWidth, frame.fullscreenHeight);
        float2 canvas = float2(CANVAS_W, CANVAS_H);
        float scale = min(screen.x / canvas.x, screen.y / canvas.y);
        p = (p - screen * 0.5) / scale + canvas * 0.5;
        if (any(p < 0) || any(p >= canvas)) return float4(Palette(ink), 1);
    }
    float2 center = p - origin - boardSize * 0.5;
    float pulse = 0.5 + 0.5 * sin((frame.timeMs % 2000) * 0.003141593);
    float3 color = Palette(ink + float3(0.012, 0.025, 0.036) * saturate(1 - p.y / CANVAS_H));
    if (all(abs(center) < boardSize * 0.5)) {
        color = Board(game, p - origin, pulse);
        uint mode = game[0].mode;
        if (mode != PLAYING) color = Overlay(center, mode, game[0].head, pulse, color);
    } else if (Box(center, boardSize * 0.5 + 12, 10)) {
        float2 edge = abs(center) - boardSize * 0.5;
        float d = max(edge.x, edge.y);
        if (d <= 3) color = Palette(mint * 0.39, 260);
        else if (d > 9 || edge.x + edge.y > 10) color = Palette(muted * 0.36);
        if (min(edge.x, edge.y) > -17 && d >= 8) color = Palette(mint, 420);
    } else if (p.y < origin.y) {
        color = Header(game, p, color);
    } else if (p.y > origin.y + boardSize.y) {
        color = Footer(p, color);
    }
    return float4(color, 1);
}
