#include "game.h"

// u1 holds a grid of one-based slots followed by the inverse map from
// slots to cell indices. Only live slots are read from the second half.
RWStructuredBuffer<Game> game : register(u0);
RWStructuredBuffer<uint> cells : register(u1);

// Lane zero batches ordinary moves. Other lanes help only on reset and growth.
groupshared uint operation, foodSeed, minHash, foodCell;
static const uint HOLD = 0, RESET = 1, GROW = 2;
static const uint GROUP_SIZE = 1024;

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

bool IsAligned(uint head, uint length, uint tailSlot) {
    uint cell = head;
    for (uint i = 0; i < length; ++i) {
        if (CellAge(cells[cell], tailSlot) != length - i) return false;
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
uint2 AutoNext(uint2 head, uint food, uint tail) {
    uint headIndex = CycleIndex(head);
    uint tailIndex = CycleIndex(uint2(tail % COLS, tail / COLS));
    uint foodIndex = CycleIndex(uint2(food % COLS, food / COLS));
    uint tailGap = ForwardDistance(headIndex, tailIndex);
    uint foodGap = ForwardDistance(headIndex, foodIndex);
    if (tailGap <= 1 || foodGap == 0 || foodGap >= tailGap) return NextCycle(head);

    // Between row ends the horizontal offsets are 1 and CELL_COUNT - 1.
    // Going down skips the trip to the row end and back. The two vertical
    // distances to adjacent rows sum to twice the row width without column 0.
    if (head.x > 1 && head.x < COLS - 1 && head.y > 0 && head.y < ROWS - 1) {
        bool left = (head.y & 1) != 0;
        uint down = 2 * (left ? head.x : COLS - head.x) - 1;
        uint up = CELL_COUNT - (2 * (COLS - 1) - down);
        if (up <= foodGap) return uint2(head.x, head.y - 1);
        if (down <= foodGap) return uint2(head.x, head.y + 1);
        return uint2(left ? head.x - 1 : head.x + 1, head.y);
    }

    static const int2 offsets[4] = {int2(1, 0), int2(0, 1), int2(-1, 0), int2(0, -1)};
    uint bestOffset = 0;
    uint2 best = head;
    [unroll]
    for (uint i = 0; i < 4; ++i) {
        int2 n = int2(head) + offsets[i];
        if (any(n < 0) || any(n >= int2(COLS, ROWS))) continue;
        uint index = CycleIndex(n);
        uint offset = ForwardDistance(headIndex, index);
        if (offset > foodGap) continue;
        if (offset > bestOffset) {
            bestOffset = offset;
            best = n;
        }
    }
    return bestOffset ? best : NextCycle(head);
}

void BeginFrame(inout Game g) {
    uint actions = frame.actions;
    bool init = (actions & ACTION_INIT) != 0;
    bool reset = (actions & ACTION_RESET) != 0;
    bool space = (actions & ACTION_SPACE) != 0;
    bool blur = (actions & ACTION_BLUR) != 0;
    bool autoToggle = (actions & ACTION_TOGGLE_AUTO) != 0;
    uint mode = init ? READY : g.mode;
    bool retry = (mode == WON || mode == LOST) && space && !blur;
    if (init || reset || retry) {
        if (init) {
            g.best = 0;
            g.seed = frame.seed;
            g.autoMode = 0;
        } else if (g.autoMode == 2) {
            // A reset clears the blocked report; the player can press G again.
            g.autoMode = 0;
        }
        g.mode = retry && !reset ? PLAYING : READY;
        g.head = START_Y * COLS + START_X;
        g.tail = g.head - 9;
        g.direction = RIGHT;
        g.length = 10;
        g.tailSlot = 1;
        g.food = g.head + 5;
        g.score = 0;
        g.elapsedUs = 0;
        g.turn1 = NONE;
        g.turn2 = NONE;
        operation = RESET;
        return;
    }

    // Toggling auto checks that the body is an exact contiguous arc of the
    // cycle. A bent body is reported as blocked instead of risking a collision.
    if (autoToggle) {
        if (g.autoMode == 0)
            g.autoMode = IsAligned(g.head, g.length, g.tailSlot) ? 1 : 2;
        else
            g.autoMode = 0;
    }
    bool autoOn = g.autoMode == 1;

    if (blur) {
        if (mode == PLAYING) g.mode = PAUSED;
        return;
    }
    if (mode == PLAYING && space) mode = PAUSED;
    else if (mode == PAUSED && space) mode = PLAYING;
    else if (mode == READY && (space || frame.direction != NONE || autoOn)) mode = PLAYING;
    g.mode = mode;
    if (mode != PLAYING) return;

    // Buffer two quick corners between ticks. Even directions are horizontal
    // and odd ones are vertical. Testing the most recent queued direction
    // rejects both repeats and 180-degree reversals before they reach a tick.
    uint direction = g.direction;
    uint first = g.turn1, second = g.turn2;
    if (!autoOn) {
        uint previous = first == NONE ? direction : first;
        if (frame.direction != NONE && second == NONE && ((previous ^ frame.direction) & 1u)) {
            if (first == NONE) first = frame.direction;
            else second = frame.direction;
        }
    } else {
        first = second = NONE;
    }

    g.turn1 = first;
    g.turn2 = second;
}

// A 50 ms frame at 100000x spans five billion microseconds. Keep whole
// milliseconds local and carry only the sub-millisecond fraction in the header.
uint FrameTimeMs(inout Game g) {
    float speed = clamp(frame.speed > 0 ? frame.speed : 1.0f, SPEED_MIN, SPEED_MAX);
    uint delta = min(frame.deltaMs, MAX_FRAME_MS);
    g.elapsedUs += uint(delta * 1000 * frac(speed));
    uint ms = delta * uint(speed) + g.elapsedUs / 1000;
    g.elapsedUs %= 1000;
    return ms;
}

// Stop at the next apple so the group can choose a new one before continuing.
void Advance(inout Game g, inout uint remainingMs) {
    [loop]
    while (g.mode == PLAYING) {
        uint periodMs = 150 - min(g.score, 20u) * 4;
        if (remainingMs < periodMs) break;
        remainingMs -= periodMs;

        // Fetch the next tail while computing the head. Growth keeps the old tail.
        uint nextSlot = g.tailSlot == CELL_COUNT ? 1 : g.tailSlot + 1;
        uint nextTail = cells[CELL_COUNT + nextSlot - 1];
        uint2 head = uint2(g.head % COLS, g.head / COLS);
        uint direction = g.direction;
        int2 next;
        if (g.autoMode == 1) {
            next = AutoNext(head, g.food, g.tail);
            direction = DirectionFrom(head, next);
        } else {
            if (g.turn1 != NONE) {
                direction = g.turn1;
                g.turn1 = g.turn2;
                g.turn2 = NONE;
            }
            static const int2 offsets[4] = {int2(1, 0), int2(0, 1), int2(-1, 0), int2(0, -1)};
            next = int2(head) + offsets[direction];
            if (any(next < 0) || any(next >= int2(COLS, ROWS))) {
                g.mode = LOST;
                break;
            }
        }
        uint newHead = next.y * COLS + next.x;
        // AUTO stays inside the free arc or steps onto the departing tail.
        // Manual movement must also check for an occupied destination.
        if (g.autoMode != 1 && newHead != g.tail && cells[newHead] != 0) {
            g.mode = LOST;
            break;
        }
        bool eat = newHead == g.food;
        if (eat) {
            ++g.length;
            ++g.score;
            g.best = max(g.score, g.best);
            g.seed = g.seed * 1664525u + 1013904223u;
        } else {
            uint oldTail = g.tail;
            g.tailSlot = nextSlot;
            g.tail = nextTail;
            cells[oldTail] = 0;
        }
        g.head = newHead;
        g.direction = direction;
        uint slot = (g.tailSlot + g.length - 2) % CELL_COUNT;
        cells[newHead] = slot + 1;
        cells[CELL_COUNT + slot] = newHead;
        if (eat) {
            if (g.length == CELL_COUNT) {
                g.food = CELL_COUNT;
                g.mode = WON;
            } else {
                operation = GROW;
                foodSeed = g.seed;
                minHash = 0xffffffffu;
                foodCell = CELL_COUNT;
            }
            break;
        }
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
    Game g = (Game)0;
    uint remainingMs = 0;
    if (tid == 0) {
        if (!(frame.actions & ACTION_INIT)) g = game[0];
        operation = HOLD;
        BeginFrame(g);
        if (g.mode == PLAYING && operation != RESET) remainingMs = FrameTimeMs(g);
    }

    [loop]
    for (;;) {
        if (tid == 0 && operation != RESET) Advance(g, remainingMs);
        // Publish the updated grid before the group scans for free cells.
        AllMemoryBarrierWithGroupSync();
        if (operation == HOLD) break;
        if (operation == RESET) {
            for (uint cell = tid; cell < CELL_COUNT; cell += GROUP_SIZE) {
                uint slot = InitialAge(cell);
                cells[cell] = slot;
                if (slot) cells[CELL_COUNT + slot - 1] = cell;
            }
            break;
        }

        uint bestHash = 0xffffffffu;
        uint bestCell = CELL_COUNT;
        for (uint cell = tid; cell < CELL_COUNT; cell += GROUP_SIZE) {
            if (cells[cell] != 0) continue;
            uint hash = FoodHash(cell);
            if (hash < bestHash || (hash == bestHash && cell < bestCell)) {
                bestHash = hash;
                bestCell = cell;
            }
        }
        InterlockedMin(minHash, bestHash);
        AllMemoryBarrierWithGroupSync();
        if (bestHash == minHash) InterlockedMin(foodCell, bestCell);
        GroupMemoryBarrierWithGroupSync();
        if (tid == 0) {
            g.food = foodCell;
            operation = HOLD;
        }
    }
    if (tid == 0) {
        if (g.mode == PLAYING) g.elapsedUs += remainingMs * 1000;
        game[0] = g;
    }
}
