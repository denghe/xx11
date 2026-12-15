#include "game.h"

// The root descriptor table binds the header as u0 and the grid as u1.
RWStructuredBuffer<Game> game : register(u0);
RWStructuredBuffer<uint> cells : register(u1);

// One fixed group walks the whole board. This keeps the board size independent
// from the thread-group limit and avoids a grid-wide synchronization problem.
groupshared uint operation, newHead, newLength;
groupshared uint foodSeed;
groupshared uint candidateHash[1024];
groupshared uint candidateCell[1024];
static const uint HOLD = 0, RESET = 1, MOVE = 2, GROW = 3;
static const uint GROUP_SIZE = 1024;

// The initial path is a horizontal body around the center of the board.
uint InitialAge(uint cell) {
    uint x = cell % COLS, y = cell / COLS;
    if (y == START_Y && x >= START_X - 9 && x <= START_X)
        return x - (START_X - 9) + 1;
    return 0;
}

// Only lane zero writes the game header. It publishes a tiny shared command
// so the other lanes never have to read its in-flight UAV writes.
void Decide(RWStructuredBuffer<Game> game, RWStructuredBuffer<uint> cells) {
    operation = HOLD;
    bool init = (frame.actions & ACTION_INIT) != 0;
    bool reset = (frame.actions & ACTION_RESET) != 0;
    bool space = (frame.actions & ACTION_SPACE) != 0;
    bool blur = (frame.actions & ACTION_BLUR) != 0;
    uint mode = init ? READY : game[0].mode;
    bool retry = (mode == WON || mode == LOST) && space && !blur;
    if (init || reset || retry) {
        if (init) {
            game[0].best = 0;
            game[0].seed = frame.seed;
        }
        game[0].mode = retry && !reset ? PLAYING : READY;
        game[0].head = START_Y * COLS + START_X;
        game[0].direction = RIGHT;
        game[0].length = 10;
        game[0].food = game[0].head + 5;
        game[0].score = 0;
        game[0].elapsedMs = 0;
        game[0].turn1 = NONE;
        game[0].turn2 = NONE;
        operation = RESET;
        return;
    }

    if (blur) {
        if (mode == PLAYING) game[0].mode = PAUSED;
        return;
    }
    if (mode == PLAYING && space) mode = PAUSED;
    else if (mode == PAUSED && space) mode = PLAYING;
    else if (mode == READY && (space || frame.direction != NONE)) mode = PLAYING;
    game[0].mode = mode;
    if (mode != PLAYING) return;

    // Buffer two quick corners between ticks. Even directions are horizontal
    // and odd ones are vertical. Testing the most recent queued direction
    // rejects both repeats and 180-degree reversals before they reach a tick.
    uint direction = game[0].direction;
    uint first = game[0].turn1, second = game[0].turn2;
    uint previous = first == NONE ? direction : first;
    if (frame.direction != NONE && second == NONE && ((previous ^ frame.direction) & 1u)) {
        if (first == NONE) first = frame.direction;
        else second = frame.direction;
    }

    // The host caps frame time at 50 ms, below even the fastest 70 ms tick.
    // Carry the remainder forward so rendering cadence does not set speed.
    uint period = 150 - min(game[0].score, 20u) * 4;
    uint elapsed = game[0].elapsedMs + frame.deltaMs;
    bool tick = elapsed >= period;
    game[0].elapsedMs = tick ? elapsed - period : elapsed;
    if (tick && first != NONE) {
        direction = first;
        first = second;
        second = NONE;
    }
    game[0].turn1 = first;
    game[0].turn2 = second;
    if (!tick) return;

    static const int2 offsets[4] = {int2(1, 0), int2(0, 1), int2(-1, 0), int2(0, -1)};
    uint head = game[0].head;
    int2 next = int2(head % COLS, head / COLS) + offsets[direction];
    if (any(next < 0) || any(next >= int2(COLS, ROWS))) {
        game[0].mode = LOST;
        return;
    }
    newHead = next.y * COLS + next.x;
    // The tail (age 1) vacates its cell on a normal move. Food only occupies
    // empty cells, so moving into the tail can never coincide with growth.
    if (cells[newHead] > 1) {
        game[0].mode = LOST;
        return;
    }

    bool eat = newHead == game[0].food;
    operation = eat ? GROW : MOVE;
    newLength = game[0].length + uint(eat);
    game[0].head = newHead;
    game[0].direction = direction;
    game[0].length = newLength;
    if (eat) {
        uint score = game[0].score + 1;
        game[0].score = score;
        game[0].best = max(score, game[0].best);
        foodSeed = game[0].seed * 1664525u + 1013904223u;
        game[0].seed = foodSeed;
    }
}

uint FoodHash(uint cell) {
    uint hash = foodSeed ^ cell;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;
    return hash;
}

[numthreads(GROUP_SIZE, 1, 1)]
void Simulate(uint tid : SV_GroupThreadID) {
    if (tid == 0) Decide(game, cells);
    GroupMemoryBarrierWithGroupSync();

    if (operation == RESET) {
        for (uint cell = tid; cell < CELL_COUNT; cell += GROUP_SIZE)
            cells[cell] = InitialAge(cell);
    } else if (operation == MOVE || operation == GROW) {
        // On a normal tick each age counts down, erasing the tail. Keeping
        // every age unchanged for one tick adds a segment without shifting.
        for (uint cell = tid; cell < CELL_COUNT; cell += GROUP_SIZE) {
            uint age = cells[cell];
            if (operation == MOVE && age > 0) --age;
            if (cell == newHead) age = newLength;
            cells[cell] = age;
        }
    }

    // Make every cell update visible before any lane scans for free cells.
    GroupMemoryBarrierWithGroupSync();

    if (operation == GROW) {
        uint bestHash = 0xffffffffu;
        uint bestCell = 0xffffffffu;
        for (uint cell = tid; cell < CELL_COUNT; cell += GROUP_SIZE) {
            if (cells[cell] == 0) {
                uint hash = FoodHash(cell);
                if (hash < bestHash || (hash == bestHash && cell < bestCell)) {
                    bestHash = hash;
                    bestCell = cell;
                }
            }
        }
        candidateHash[tid] = bestHash;
        candidateCell[tid] = bestCell;
    }
    GroupMemoryBarrierWithGroupSync();

    if (tid == 0 && operation == GROW) {
        uint bestHash = 0xffffffffu;
        uint bestCell = 0xffffffffu;
        for (uint i = 0; i < GROUP_SIZE; ++i) {
            uint hash = candidateHash[i];
            uint cell = candidateCell[i];
            if (cell < CELL_COUNT && (hash < bestHash || (hash == bestHash && cell < bestCell))) {
                bestHash = hash;
                bestCell = cell;
            }
        }
        bool full = bestCell == 0xffffffffu;
        game[0].food = full ? CELL_COUNT : bestCell;
        if (full) game[0].mode = WON;
    }
}