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
static const uint MAX_STEPS = 8192;

// The initial path is a horizontal body around the center of the board.
uint InitialAge(uint cell) {
    uint x = cell % COLS, y = cell / COLS;
    if (y == START_Y && x >= START_X - 9 && x <= START_X)
        return x - (START_X - 9) + 1;
    return 0;
}

// A Hamiltonian cycle for an even number of rows. Row zero spans left to
// right. Odd rows run right to left and end at x=1; even rows run left to
// right. The first column is a return lane from the bottom to the start.
uint2 NextCycle(uint2 c) {
    if (c.x == 0 && c.y > 0)
        return c.y == 1 ? uint2(0, 0) : uint2(0, c.y - 1);
    if (c.y == 0)
        return c.x < COLS - 1 ? uint2(c.x + 1, 0) : uint2(COLS - 1, 1);
    if (c.y & 1) {
        if (c.x > 1) return uint2(c.x - 1, c.y);
        if (c.y == ROWS - 1) return uint2(0, c.y);
        return uint2(1, c.y + 1);
    }
    return c.x < COLS - 1 ? uint2(c.x + 1, c.y) : uint2(COLS - 1, c.y + 1);
}

uint2 PrevCycle(uint2 c) {
    if (c.x == 0) {
        if (c.y == 0) return uint2(0, 1);
        if (c.y == 1) return uint2(0, 2);
        if (c.y < ROWS - 1) return uint2(0, c.y + 1);
        return uint2(1, ROWS - 1);
    }
    if (c.y == 0) return uint2(c.x - 1, 0);
    if (c.y & 1) {
        if (c.x < COLS - 1) return uint2(c.x + 1, c.y);
        return uint2(COLS - 1, c.y - 1);
    }
    if (c.x > 1) return uint2(c.x - 1, c.y);
    return uint2(1, c.y - 1);
}

uint DirectionFrom(uint2 from, uint2 to) {
    if (to.x > from.x) return RIGHT;
    if (to.x < from.x) return LEFT;
    return to.y > from.y ? DOWN : UP;
}

bool IsAligned(uint head, uint length, RWStructuredBuffer<uint> cells) {
    uint cell = head;
    for (uint i = 0; i < length; ++i) {
        if (cells[cell] != length - i) return false;
        uint2 p = PrevCycle(uint2(cell % COLS, cell / COLS));
        cell = p.y * COLS + p.x;
    }
    return true;
}

// Cycle index grows in the direction of NextCycle. Row zero is the first
// span; each later row omits the return column and alternates direction.
uint CycleIndex(uint2 c) {
    if (c.x == 0)
        return c.y == 0 ? 0 : COLS + (ROWS - 1) * (COLS - 1) + (ROWS - 1 - c.y);
    uint base = COLS + (c.y - 1) * (COLS - 1);
    return (c.y & 1) ? base + (COLS - 1 - c.x) : base + (c.x - 1);
}

uint ForwardDistance(uint from, uint to) {
    return (to + CELL_COUNT - from) % CELL_COUNT;
}

// The body is kept inside the cycle arc from tail to head. Any free cell in
// the complementary head-to-tail arc is safe to enter, so auto can take a
// geometric shortcut there instead of following every cell of the cycle.
uint2 AutoNext(uint2 head, uint food, uint tail, RWStructuredBuffer<uint> cells) {
    uint headIndex = CycleIndex(head);
    uint tailIndex = CycleIndex(uint2(tail % COLS, tail / COLS));
    uint foodIndex = CycleIndex(uint2(food % COLS, food / COLS));
    uint tailGap = ForwardDistance(headIndex, tailIndex);
    uint foodGap = ForwardDistance(headIndex, foodIndex);
    if (tailGap <= 1 || foodGap == 0 || foodGap >= tailGap) return NextCycle(head);

    static const int2 offsets[4] = {int2(1, 0), int2(0, 1), int2(-1, 0), int2(0, -1)};
    uint bestOffset = 0;
    uint2 best = head;
    for (uint i = 0; i < 4; ++i) {
        int2 n = int2(head) + offsets[i];
        if (any(n < 0) || any(n >= int2(COLS, ROWS))) continue;
        uint index = CycleIndex(n);
        uint offset = ForwardDistance(headIndex, index);
        if (offset == 0 || offset >= tailGap || offset > foodGap) continue;
        if (cells[n.y * COLS + n.x] != 0) continue;
        if (offset > bestOffset) {
            bestOffset = offset;
            best = n;
        }
    }
    return bestOffset ? best : NextCycle(head);
}

uint NextTail(uint tail, RWStructuredBuffer<uint> cells) {
    static const int2 offsets[4] = {int2(1, 0), int2(0, 1), int2(-1, 0), int2(0, -1)};
    uint2 p = uint2(tail % COLS, tail / COLS);
    for (uint i = 0; i < 4; ++i) {
        int2 n = int2(p) + offsets[i];
        if (any(n < 0) || any(n >= int2(COLS, ROWS))) continue;
        uint cell = n.y * COLS + n.x;
        if (cells[cell] == 2) return cell;
    }
    return tail;
}

// Only lane zero writes the game header. It publishes a tiny shared command
// so the other lanes never have to read its in-flight UAV writes.
void Decide(RWStructuredBuffer<Game> game, RWStructuredBuffer<uint> cells, uint actions, uint deltaUs) {
    operation = HOLD;
    bool init = (actions & ACTION_INIT) != 0;
    bool reset = (actions & ACTION_RESET) != 0;
    bool space = (actions & ACTION_SPACE) != 0;
    bool blur = (actions & ACTION_BLUR) != 0;
    bool autoToggle = (actions & ACTION_TOGGLE_AUTO) != 0;
    uint mode = init ? READY : game[0].mode;
    bool retry = (mode == WON || mode == LOST) && space && !blur;
    if (init || reset || retry) {
        if (init) {
            game[0].best = 0;
            game[0].seed = frame.seed;
            game[0].autoMode = 0;
        } else if (game[0].autoMode == 2) {
            // A reset clears the blocked report; the player can press G again.
            game[0].autoMode = 0;
        }
        game[0].mode = retry && !reset ? PLAYING : READY;
        game[0].head = START_Y * COLS + START_X;
        game[0].tail = game[0].head - 9;
        game[0].direction = RIGHT;
        game[0].length = 10;
        game[0].food = game[0].head + 5;
        game[0].score = 0;
        game[0].elapsedUs = 0;
        game[0].turn1 = NONE;
        game[0].turn2 = NONE;
        operation = RESET;
        return;
    }

    // Toggling auto checks that the body is an exact contiguous arc of the
    // cycle. A bent body is reported as blocked instead of risking a collision.
    if (autoToggle) {
        if (game[0].autoMode == 0)
            game[0].autoMode = IsAligned(game[0].head, game[0].length, cells) ? 1 : 2;
        else
            game[0].autoMode = 0;
    }
    bool autoOn = game[0].autoMode == 1;

    if (blur) {
        if (mode == PLAYING) game[0].mode = PAUSED;
        return;
    }
    if (mode == PLAYING && space) mode = PAUSED;
    else if (mode == PAUSED && space) mode = PLAYING;
    else if (mode == READY && (space || frame.direction != NONE || autoOn)) mode = PLAYING;
    game[0].mode = mode;
    if (mode != PLAYING) return;

    // Buffer two quick corners between ticks. Even directions are horizontal
    // and odd ones are vertical. Testing the most recent queued direction
    // rejects both repeats and 180-degree reversals before they reach a tick.
    uint direction = game[0].direction;
    uint first = game[0].turn1, second = game[0].turn2;
    if (!autoOn) {
        uint previous = first == NONE ? direction : first;
        if (frame.direction != NONE && second == NONE && ((previous ^ frame.direction) & 1u)) {
            if (first == NONE) first = frame.direction;
            else second = frame.direction;
        }
    } else {
        first = second = NONE;
    }

    // The host caps frame time at 50 ms. One submit may run many ticks when
    // the speed control is above 1x; elapsedUs is kept in microseconds so
    // 0.2x still advances at high refresh rates.
    uint period = 150 - min(game[0].score, 20u) * 4;
    uint periodUs = period * 1000;
    uint elapsed = game[0].elapsedUs + deltaUs;
    bool tick = elapsed >= periodUs;
    game[0].elapsedUs = tick ? elapsed - periodUs : elapsed;
    if (!tick) {
        game[0].turn1 = first;
        game[0].turn2 = second;
        return;
    }

    if (autoOn) {
        uint2 head = uint2(game[0].head % COLS, game[0].head / COLS);
        direction = DirectionFrom(head, AutoNext(head, game[0].food, game[0].tail, cells));
        first = second = NONE;
    } else if (first != NONE) {
        direction = first;
        first = second;
        second = NONE;
    }
    game[0].turn1 = first;
    game[0].turn2 = second;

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
    } else {
        game[0].tail = NextTail(game[0].tail, cells);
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
    float speed = frame.speed > 0 ? frame.speed : 1.0f;
    uint deltaUs = uint(max(0.0f, float(frame.deltaMs) * 1000.0f * speed));
    uint actions = frame.actions;

    // One dispatch can run several ticks for the speed control. The first
    // tick consumes the real frame delta and actions; later ticks consume
    // only time left in elapsedUs.
    [loop]
    for (uint step = 0; step < MAX_STEPS; ++step) {
        if (tid == 0) Decide(game, cells, actions, deltaUs);
        GroupMemoryBarrierWithGroupSync();

        if (operation == HOLD) break;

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
        GroupMemoryBarrierWithGroupSync();

        actions = 0;
        deltaUs = 0;
    }
}