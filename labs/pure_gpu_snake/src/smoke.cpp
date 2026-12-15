#include "gpu.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace snake {

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static void checkImage(const Snapshot& shot, const char* path, bool capture) {
    require(shot.rgba.size() == CANVAS_W * CANVAS_H, "Unexpected back buffer size");

    // Look for contrast in the playfield itself. A working HUD could hide a blank board.
    uint darkest = 765, brightest = 0;
    for (uint y = CANVAS_H / 4; y < CANVAS_H * 3 / 4; ++y) {
        for (uint x = CANVAS_W / 8; x < CANVAS_W * 7 / 8; ++x) {
            const uint p = shot.rgba[y * CANVAS_W + x];
            const uint rgb = (p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255);
            darkest = std::min(darkest, rgb);
            brightest = std::max(brightest, rgb);
        }
    }
    require(brightest - darkest > 50, "Playfield appears blank");
    if (!capture) return;

    // P6 stores RGB triples in row order. Drop alpha from each RGBA8 pixel.
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << CANVAS_W << ' ' << CANVAS_H << "\n255\n";
    char row[CANVAS_W * 3];
    for (uint y = 0; y < CANVAS_H; ++y) {
        for (uint x = 0; x < CANVAS_W; ++x) {
            const uint p = shot.rgba[y * CANVAS_W + x];
            row[3 * x] = static_cast<char>(p);
            row[3 * x + 1] = static_cast<char>(p >> 8);
            row[3 * x + 2] = static_cast<char>(p >> 16);
        }
        file.write(row, sizeof(row));
    }
    file.close();
    require(file.good(), "Could not save frame capture");
}

void smokeTest(Gpu& gpu, bool capture) {
    Snapshot shot{};
    const Game& game = shot.game;
    uint timeMs = 0;
    // Send one input edge, then let the shader run with a deterministic clock.
    // Read back only the last frame of each sequence to avoid extra fence waits.
    auto advance = [&](uint frames, uint direction = NONE, uint actions = 0) {
        for (uint i = 0; i < frames; ++i) {
            timeMs += 50;
            Frame input{50, i ? NONE : direction, i ? 0u : actions, 1234, timeMs};
            gpu.submit(input, i + 1 == frames ? &shot : nullptr);
        }
    };
    auto cell = [](uint x, uint y) { return y * COLS + x; };

    advance(1, NONE, ACTION_INIT);
    require(game.mode == READY && game.head == cell(13, 7) && game.length == 10 &&
            game.cells[cell(6, 9)] == 1 && game.food == cell(18, 7), "Initial state");
    checkImage(shot, "ready.ppm", capture);

    advance(1, NONE, ACTION_SPACE);
    advance(2, LEFT);
    require(game.mode == PLAYING && game.head == cell(14, 7) && game.cells[cell(6, 9)] == 0,
            "First tick or reverse rejection");
    advance(12);
    require(game.head == cell(18, 7) && game.length == 11 && game.score == 1 && game.best == 1,
            "Eating and scoring");
    require(game.food < CELL_COUNT && !game.cells[game.food], "Food must respawn on a free cell");
    checkImage(shot, "playing.ppm", capture);

    advance(5, NONE, ACTION_SPACE);
    require(game.mode == PAUSED && game.head == cell(18, 7), "Pause did not freeze movement");
    checkImage(shot, "paused.ppm", capture);
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING, "Resume");
    advance(4, NONE, ACTION_BLUR);
    require(game.mode == PAUSED && game.head == cell(18, 7), "Focus loss");
    advance(1, NONE, ACTION_RESET);
    require(game.mode == READY && game.score == 0 && game.best == 1, "Reset and high score");

    // Both turns arrive before the first 150 ms tick. They must execute in order.
    advance(1, UP);
    advance(2, LEFT);
    require(game.head == cell(13, 6), "First queued turn");
    advance(3);
    require(game.head == cell(12, 6), "Second queued turn");
    advance(3, DOWN);
    require(game.mode == LOST, "Self collision");
    checkImage(shot, "lost.ppm", capture);
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING && game.head == cell(13, 7), "Restart after loss");
    advance(24, UP);
    require(game.mode == LOST, "Wall collision");

    // Approach the initial bend from above just as the tail vacates that cell.
    advance(1, NONE, ACTION_RESET);
    advance(3, UP);
    advance(12, LEFT);
    require(game.cells[cell(9, 7)] == 1, "Expected tail at the bend");
    advance(3, DOWN);
    require(game.mode == PLAYING && game.head == cell(9, 7), "Entering the departing tail");
    std::puts("GPU smoke passed (rendering, movement, growth, pause, restart, collisions).");
}

} // namespace snake
