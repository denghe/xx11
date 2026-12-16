#include "game.h"

// The root descriptor table binds the header as u0 and the grid as u1.
RWStructuredBuffer<Game> game : register(u0);
RWStructuredBuffer<uint> cells : register(u1);

// Dispatch(1, 1, 1) covers the entire board. A group barrier can synchronize
// all cells here. A larger board split across groups would need separate
// dispatches and resource barriers between phases.
groupshared uint oldAge[CELL_COUNT];
groupshared uint operation, newHead, newLength;
groupshared uint foodSeed, winner;
static const uint HOLD = 0, RESET = 1, MOVE = 2, GROW = 3;

// The initial path bends twice. Each cell can derive its own position along
// the path without a CPU upload or a list of segment coordinates.
uint InitialAge(uint cell) {
    uint x = cell % COLS, y = cell / COLS;
    uint bend = START_X - 4;
    if (y == 9 && x >= bend - 3 && x <= bend) return x + 4 - bend;
    if (y == 8 && x == bend) return 5;
    if (y == 7 && x >= bend && x <= START_X) return x + 6 - bend;
    return 0;
}

// Only lane zero writes the game header. It publishes a tiny shared command
// so the other lanes never have to read its in-flight UAV writes.
void Decide(RWStructuredBuffer<Game> game) {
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
        game[0].head = 7 * COLS + START_X;
        game[0].direction = RIGHT;
        game[0].length = 10;
        game[0].food = 7 * COLS + START_X + 5;
        game[0].score = 0;
        game[0].elapsedMs = 0;
        game[0].turn1 = NONE;
        game[0].turn2 = NONE;
        game[0].eatenCell = CELL_COUNT;
        game[0].eatenMs = 0;
        game[0].lostMs = 0;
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
        game[0].lostMs = frame.timeMs;
        return;
    }
    newHead = next.y * COLS + next.x;
    // The tail (age 1) vacates its cell on a normal move. Food only occupies
    // empty cells, so moving into the tail can never coincide with growth.
    if (oldAge[newHead] > 1) {
        game[0].mode = LOST;
        game[0].lostMs = frame.timeMs;
        return;
    }

    bool eat = newHead == game[0].food;
    operation = eat ? GROW : MOVE;
    newLength = game[0].length + uint(eat);
    game[0].head = newHead;
    game[0].direction = direction;
    game[0].length = newLength;
    if (eat) {
        game[0].eatenCell = newHead;
        game[0].eatenMs = frame.timeMs;
        uint score = game[0].score + 1;
        game[0].score = score;
        game[0].best = max(score, game[0].best);
        foodSeed = game[0].seed * 1664525u + 1013904223u;
        game[0].seed = foodSeed;
        winner = 0xffffffffu;
    }
}

// Mix nearby cell IDs into distant priorities. Reserve the low ten bits for
// the winning cell index, enough for the D3D12 limit of 1024 threads per group.
uint FoodKey(uint cell) {
    uint hash = foodSeed ^ cell;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;
    return (hash << 10) | cell;
}

[numthreads(CELL_COUNT, 1, 1)]
void Simulate(uint cell : SV_GroupIndex) {
    if ((frame.actions & ACTION_INIT) == 0) oldAge[cell] = cells[cell];
    GroupMemoryBarrierWithGroupSync();

    // All lanes must reach each barrier, including on paused frames.
    if (cell == 0) Decide(game);
    GroupMemoryBarrierWithGroupSync();

    if (operation == RESET) {
        cells[cell] = InitialAge(cell);
    } else if (operation == MOVE || operation == GROW) {
        // On a normal tick each age counts down, erasing the tail. Keeping
        // every age unchanged for one tick adds a segment without shifting.
        uint age = oldAge[cell];
        if (operation == MOVE && age > 0) --age;
        if (cell == newHead) age = newLength;
        cells[cell] = age;
        if (operation == GROW && age == 0) InterlockedMin(winner, FoodKey(cell));
    }

    // The atomic resolves contention, the barrier waits for all candidates.
    // Even the last free cell wins in one pass. No candidate means a full board.
    GroupMemoryBarrierWithGroupSync();
    if (cell == 0 && operation == GROW) {
        bool full = winner == 0xffffffffu;
        game[0].food = full ? CELL_COUNT : (winner & 1023u);
        if (full) game[0].mode = WON;
    }
}
