#include "game.h"

// The root descriptor table binds the header as u0 and the grid as u1.
RWStructuredBuffer<Game> game : register(u0);
RWStructuredBuffer<uint> cells : register(u1);

// Dispatch(1, 1, 1) covers the entire board. A group barrier can synchronize
// all cells here. A larger board split across groups would need separate
// dispatches and resource barriers between phases.
groupshared uint oldAge[CELL_COUNT];
groupshared uint operation, newHead, newLength;
groupshared uint foodSeed, winner, spawnNeeded, skinId, skinSoundCell, anotherStep;
static const uint HOLD = 0, RESET = 1, MOVE = 2, GROW = 3, SHED = 4;

// Capture the emitter now, before a later substep moves the head again.
void EmitSound(uint events, uint cell) {
    game[0].soundEvents |= events;
    for (uint i = 0; i < SOUND_COUNT; ++i)
        if (events & (1u << i)) game[0].soundColumns[i] = cell % COLS;
}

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
void Decide(RWStructuredBuffer<Game> game, bool firstPass) {
    operation = HOLD;
    spawnNeeded = 0;
    skinSoundCell = CELL_COUNT;
    anotherStep = 0;
    if (firstPass) game[0].soundEvents = 0;
    bool init = firstPass && (frame.actions & ACTION_INIT) != 0;
    bool reset = firstPass && (frame.actions & ACTION_RESET) != 0;
    bool space = firstPass && (frame.actions & ACTION_SPACE) != 0;
    bool blur = firstPass && (frame.actions & ACTION_BLUR) != 0;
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
        game[0].length = INITIAL_LENGTH;
        game[0].appleCount = 1;
        game[0].score = 0;
        game[0].elapsedUnits = 0;
        game[0].turn1 = NONE;
        game[0].turn2 = NONE;
        game[0].eatenCell = CELL_COUNT;
        game[0].eatenMs = 0;
        game[0].lostMs = 0;
        game[0].redEaten = 0;
        game[0].shedCount = 0;
        EmitSound(retry && !reset ? SOUND_START : reset ? SOUND_RESET : 0, game[0].head);
        operation = RESET;
        return;
    }

    if (blur) {
        if (mode == PLAYING) {
            game[0].mode = PAUSED;
            EmitSound(SOUND_PAUSE, game[0].head);
        }
        return;
    }
    if (mode == PLAYING && space) {
        mode = PAUSED;
        EmitSound(SOUND_PAUSE, game[0].head);
    } else if (mode == PAUSED && space) {
        mode = PLAYING;
        EmitSound(SOUND_RESUME, game[0].head);
    } else if (mode == READY && firstPass && (space || frame.direction != NONE)) {
        mode = PLAYING;
        EmitSound(SOUND_START, game[0].head);
    }
    game[0].mode = mode;
    if (mode != PLAYING) return;

    // Buffer two quick corners between ticks. Even directions are horizontal
    // and odd ones are vertical. Testing the most recent queued direction
    // rejects both repeats and 180-degree reversals before they reach a tick.
    uint direction = game[0].direction;
    uint first = game[0].turn1, second = game[0].turn2;
    uint previous = first == NONE ? direction : first;
    if (firstPass && frame.direction != NONE && second == NONE && ((previous ^ frame.direction) & 1u)) {
        if (first == NONE) first = frame.direction;
        else second = frame.direction;
    }

    // Fixed-point time preserves 0.1x increments even with 1 ms frames.
    // A capped 50 ms frame at 3x can need up to three movement passes.
    uint period = (150 - min(game[0].score, 20u) * 4) * 100;
    uint speed = uint(clamp(100 + frame.speedOffset, SPEED_MIN, SPEED_MAX));
    uint elapsed = game[0].elapsedUnits + (firstPass ? min(frame.deltaMs, 50u) * speed : 0);
    bool tick = elapsed >= period;
    game[0].elapsedUnits = tick ? elapsed - period : elapsed;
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
        game[0].soundEvents = 0;
        EmitSound(SOUND_LOST, head);
        return;
    }
    newHead = next.y * COLS + next.x;
    uint destination = oldAge[newHead];
    uint kind = destination & CELL_KIND_MASK;
    uint remaining = (destination >> 8) & 255u;
    // Apply the coming movement's decay before collision, so the first rotten
    // segment is edible on the same step that its countdown expires.
    bool solidSkin = kind == SKIN_CELL && remaining > 1;
    bool liveBody = kind == 0 && destination > 1;
    if (liveBody || solidSkin) {
        game[0].mode = LOST;
        game[0].lostMs = frame.timeMs;
        game[0].soundEvents = 0;
        EmitSound(SOUND_LOST, newHead);
        return;
    }

    bool redApple = kind == APPLE_CELL;
    bool eat = redApple || kind == ROTTEN_CELL || (kind == SKIN_CELL && remaining <= 1);
    EmitSound(eat ? (redApple ? SOUND_APPLE : SOUND_EAT_SKIN) :
        direction != game[0].direction ? SOUND_TURN : SOUND_MOVE, newHead);
    operation = eat ? GROW : MOVE;
    newLength = game[0].length + uint(eat);
    if (newLength >= SHED_LENGTH) {
        operation = SHED;
        newLength = INITIAL_LENGTH;
        game[0].shedCount += 1;
        skinId = (game[0].shedCount << 16) & SKIN_ID_MASK;
        EmitSound(SOUND_SHED, newHead);
    }
    game[0].head = newHead;
    game[0].direction = direction;
    game[0].length = newLength;
    if (eat) {
        game[0].eatenCell = newHead;
        game[0].eatenMs = frame.timeMs;
        uint score = game[0].score + 1;
        game[0].score = score;
        game[0].best = max(score, game[0].best);
        if (redApple) {
            game[0].redEaten += 1;
            game[0].appleCount -= 1;
            if (game[0].redEaten % 3 == 0) EmitSound(SOUND_BONUS, newHead);
        }
    }
    uint target = min(1 + game[0].redEaten / 3, CELL_COUNT);
    spawnNeeded = target - game[0].appleCount;
    if (spawnNeeded) {
        foodSeed = game[0].seed * 1664525u + 1013904223u;
        game[0].seed = foodSeed;
        winner = 0xffffffffu;
    }
    anotherStep = game[0].elapsedUnits >= (150 - min(game[0].score, 20u) * 4) * 100;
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

void UpdateCell(uint cell) {
    if (operation == RESET) {
        cells[cell] = cell == 7 * COLS + START_X + 5 ? APPLE_CELL : InitialAge(cell);
    } else if (operation == MOVE || operation == GROW || operation == SHED) {
        // On a normal tick each age counts down, erasing the tail. Keeping
        // every age unchanged for one tick adds a segment without shifting.
        uint age = oldAge[cell];
        uint kind = age & CELL_KIND_MASK;
        if (kind == SKIN_CELL) {
            uint remaining = (age >> 8) & 255u;
            if (remaining == 1 && (age & 255u) == 1) InterlockedMin(skinSoundCell, cell);
            age = remaining > 1 ? age - 256u : ROTTEN_CELL | (age & (SKIN_ID_MASK | 255u));
        } else if (kind == 0 && age > 0) {
            if (operation == MOVE) --age;
            else if (operation == SHED) {
                uint discarded = SHED_LENGTH - INITIAL_LENGTH;
                age = age <= discarded ? SKIN_CELL | skinId | ((SKIN_DELAY + age) << 8) | age
                                       : age - discarded;
            }
        }
        if (cell == newHead) age = newLength;
        cells[cell] = age;
        oldAge[cell] = age;
    }

    // Refill eaten apples and add one permanent slot per three red apples.
    // A crowded board can defer a slot until a later movement frees a cell.
    GroupMemoryBarrierWithGroupSync();
    while (spawnNeeded > 0) {
        if (oldAge[cell] == 0) InterlockedMin(winner, FoodKey(cell));
        GroupMemoryBarrierWithGroupSync();
        bool found = winner != 0xffffffffu;
        if (found && cell == (winner & 1023u)) {
            cells[cell] = APPLE_CELL;
            oldAge[cell] = APPLE_CELL;
        }
        GroupMemoryBarrierWithGroupSync();
        if (cell == 0) {
            if (found) {
                game[0].appleCount += 1;
                --spawnNeeded;
                foodSeed = foodSeed * 1664525u + 1013904223u;
                game[0].seed = foodSeed;
                winner = 0xffffffffu;
            } else spawnNeeded = 0;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (cell == 0 && skinSoundCell < CELL_COUNT) EmitSound(SOUND_RIPEN, skinSoundCell);
}

[numthreads(CELL_COUNT, 1, 1)]
void Simulate(uint cell : SV_GroupIndex) {
    if ((frame.actions & ACTION_INIT) == 0) oldAge[cell] = cells[cell];
    GroupMemoryBarrierWithGroupSync();
    for (uint pass = 0; pass < 3; ++pass) {
        // Shared commands keep loop exits uniform across the entire group.
        if (cell == 0) Decide(game, pass == 0);
        GroupMemoryBarrierWithGroupSync();
        UpdateCell(cell);
        GroupMemoryBarrierWithGroupSync();
        if (!anotherStep) break;
    }
}
