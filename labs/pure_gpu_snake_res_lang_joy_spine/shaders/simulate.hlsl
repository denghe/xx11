#include "game.h"

// The root descriptor table binds the header as u0 and the grid as u1.
RWStructuredBuffer<Game> game : register(u0);
RWStructuredBuffer<uint> cells : register(u1);

// Dispatch(1, 1, 1) covers the entire board. A group barrier can synchronize
// all cells here. A larger board split across groups would need separate
// dispatches and resource barriers between phases.
groupshared uint oldAge[CELL_COUNT];
groupshared float3 radiance[CELL_COUNT];
groupshared uint treeCenter, dropFruit, upgraded;
groupshared uint treePicks[TREE_MAX], treeTarget;
groupshared uint operation, newHead, newLength, discarded;
groupshared uint foodSeed, winner, spawnNeeded, skinId, skinSoundCell;
static const uint HOLD = 0, RESET = 1, MOVE = 2, GROW = 3, SHED = 4;

static const int2 offsets[4] = {int2(1, 0), int2(0, 1), int2(-1, 0), int2(0, -1)};

// Chebyshev distance in cells; the orchard keeps trunks and fruit rings apart.
uint TreeDistance(uint cell, uint center) {
    int2 d = abs(int2(cell % COLS, cell / COLS) - int2(center % COLS, center / COLS));
    return max(d.x, d.y);
}

// Capture the emitter column for each event.
void EmitSound(uint events, uint cell) {
    game[0].soundEvents |= events;
    for (uint i = 0; i < SOUND_COUNT; ++i)
        if (events & (1u << i)) game[0].soundColumns[SoundColumn(i)] = cell % COLS;
}

// The initial path bends twice. Each cell can derive its own position along
// the path without a CPU upload or a list of segment coordinates. The bottom
// run shrinks or grows with the starting length, so the head age always equals
// INITIAL_LENGTH.
uint InitialAge(uint cell) {
    uint x = cell % COLS, y = cell / COLS;
    uint bend = START_X - 2;
    uint run = INITIAL_LENGTH - 4;
    if (y == 9 && x + run >= bend && x <= bend) return x + run - bend;
    if (y == 8 && x == bend) return run + 1;
    if (y == 7 && x >= bend && x <= START_X) return x + run + 2 - bend;
    return 0;
}

// Only lane zero writes the game header. It publishes a tiny shared command
// so the other lanes never have to read its in-flight UAV writes.
void Decide(RWStructuredBuffer<Game> game) {
    operation = HOLD;
    spawnNeeded = 0;
    dropFruit = 0;
    treeCenter = 0;
    skinSoundCell = CELL_COUNT;
    game[0].soundEvents = 0;
    bool init = (frame.actions & ACTION_INIT) != 0;
    bool reset = (frame.actions & ACTION_RESET) != 0;
    bool space = (frame.actions & ACTION_SPACE) != 0;
    bool blur = (frame.actions & ACTION_BLUR) != 0;
    if (init) game[0].safety = 0;
    if (frame.actions & ACTION_SAFETY) {
        game[0].safety ^= 1;
        game[0].turnState = 0;
    }
    uint mode = init ? READY : game[0].mode;
    if (frame.actions & (UsesSpaceKey(mode) ? ACTION_START : ACTION_ESCAPE)) space = true;
    // A stage clear resumes the same run; a loss retries the same stage and a
    // reset or a fresh launch restarts the campaign.
    bool advance = mode == WON && space && !blur;
    bool retry = (mode == LOST || mode == ENDING) && space && !blur;
    if (init || reset || retry) {
        if (init) {
            game[0].best = 0;
            game[0].seed = frame.seed;
        }
        if (init || reset) game[0].stage = 1;
        game[0].mode = retry && !reset ? PLAYING : READY;
        game[0].head = 7 * COLS + START_X;
        game[0].direction = RIGHT;
        game[0].length = INITIAL_LENGTH;
        game[0].appleCount = 1;
        game[0].moving = 0;
        game[0].popupCursor = 0;
        game[0].treeSteps = 0;
        game[0].treeTurn = 0;
        game[0].treeCount = TreeCount(game[0].stage);
        foodSeed = game[0].seed * 1664525u + 1013904223u;
        game[0].seed = foodSeed;
        winner = 0xffffffffu;
        game[0].score = 0;
        game[0].elapsedUnits = 0;
        game[0].undoCount = 0;
        game[0].turnState = 0;
        game[0].eatenCell = CELL_COUNT;
        game[0].eatenMs = 0;
        game[0].lostMs = 0;
        game[0].whiteEaten = 0;
        game[0].shedCount = 0;
        EmitSound(retry && !reset ? SOUND_START : reset ? SOUND_RESET : 0, game[0].head);
        operation = RESET;
        return;
    }
    if (advance) {
        // Clear the board, regrow from the original length and add one tree.
        // The score, the best score and the seed carry over.
        game[0].stage = min(game[0].stage + 1, STAGE_COUNT);
        game[0].mode = PLAYING;
        game[0].head = 7 * COLS + START_X;
        game[0].direction = RIGHT;
        game[0].length = INITIAL_LENGTH;
        game[0].appleCount = 1;
        game[0].moving = 0;
        game[0].turnState = 0;
        game[0].elapsedUnits = 0;
        game[0].shedCount = 0;
        game[0].whiteEaten = 0;
        game[0].popupCursor = 0;
        game[0].treeSteps = 0;
        game[0].treeTurn = 0;
        game[0].treeCount = TreeCount(game[0].stage);
        game[0].eatenCell = CELL_COUNT;
        game[0].eatenMs = 0;
        foodSeed = game[0].seed * 1664525u + 1013904223u;
        game[0].seed = foodSeed;
        winner = 0xffffffffu;
        EmitSound(SOUND_START, game[0].head);
        operation = RESET;
        return;
    }

    bool freezeKey = (frame.actions & ACTION_START) != 0;
    if (!game[0].safety && (blur || space || freezeKey || (frame.actions & ACTION_UNDO))) game[0].turnState = 0;
    if (mode == FROZEN) {
        if (blur || space) {
            game[0].mode = FROZEN_MENU;
            return;
        }
        if (freezeKey) {
            game[0].mode = PLAYING;
            EmitSound(SOUND_RESUME, game[0].head);
            return;
        }
        // Direction keys dismiss the frozen frame without adding a new hint.
        if (frame.direction >= NONE) return;
        game[0].mode = PLAYING;
        EmitSound(SOUND_RESUME, game[0].head);
        mode = PLAYING;
        game[0].turnState = 0;
    }
    if (blur) {
        if (mode == PLAYING) {
            game[0].mode = PAUSED;
            EmitSound(SOUND_PAUSE, game[0].head);
        }
        return;
    }
    // A held key from before the pause cannot dismiss the panel.
    bool resumeMove = game[0].safety && frame.direction < NONE && frame.direction != (game[0].direction ^ 2u);
    if (mode == PLAYING && (space || freezeKey)) {
        mode = space ? PAUSED : FROZEN;
        EmitSound(SOUND_PAUSE, game[0].head);
    } else if (mode == FROZEN_MENU && space) {
        mode = FROZEN;
    } else if (mode == PAUSED && (space || resumeMove)) {
        mode = PLAYING;
        EmitSound(SOUND_RESUME, game[0].head);
    } else if (mode == READY && (space || frame.direction != NONE)) {
        mode = PLAYING;
        EmitSound(SOUND_START, game[0].head);
    }
    game[0].mode = mode;
    if (mode != PLAYING || (frame.actions & ACTION_UNDO)) return;

    uint held = frame.heldDirection;
    uint direction = game[0].direction;
    uint reverse = direction ^ 2u;
    if (game[0].safety) {
        // Each press starts a new step even if the key was already released
        // or the previous hold interval has not finished.
        if (frame.direction < NONE) {
            held = frame.direction + 1;
            game[0].moving = 0;
            game[0].turnState = 0;
        }
        if (held != game[0].turnState) game[0].turnState = 0;
        if (!held || held == game[0].turnState || held - 1 == reverse) {
            game[0].moving = 0;
            game[0].elapsedUnits = 0;
            return;
        }
        direction = held - 1;
    } else {
        uint turns = game[0].turnState >> 4;
        uint count = game[0].turnState & TURN_COUNT_MASK;
        uint last = count ? (turns >> (2 * (count - 1))) & 3u : direction;
        // Only perpendicular presses add a turn. A held key must not
        // reappear as a new turn after a later key has been released.
        if (frame.direction < NONE && ((frame.direction ^ last) & 1u) && count < TURN_CAPACITY) {
            turns |= frame.direction << (2 * count);
            game[0].turnState = (turns << 4) | (count + 1);
        }
        if (game[0].turnState) direction = turns & 3u;
        else if (!game[0].moving && frame.direction == NONE && held && held - 1 != reverse)
            direction = held - 1;
    }
    uint period = MOVE_PERIOD_UNITS;
    bool immediate = !game[0].moving && (held || game[0].turnState || frame.direction < NONE);
    if (!immediate && !frame.deltaMs) return;
    bool firstRepeat = game[0].safety && game[0].moving == 2;
    uint elapsed = immediate ? period : game[0].elapsedUnits +
        MovementUnits(frame.deltaMs, frame.speedOffset, firstRepeat, frame.pacePercent);
    bool tick = elapsed >= period;
    game[0].moving = game[0].safety && (immediate || (firstRepeat && !tick)) ? 2 : 1;
    game[0].elapsedUnits = tick ? elapsed - period : elapsed;
    if (!tick) return;
    if (!game[0].safety && game[0].turnState) {
        uint count = game[0].turnState & TURN_COUNT_MASK;
        game[0].turnState = ((game[0].turnState >> 6) << 4) | (count - 1);
    }

    uint head = game[0].head;
    int2 next = int2(head % COLS, head / COLS) + offsets[direction];
    bool wall = any(next < 0) || any(next >= int2(COLS, ROWS));
    newHead = wall ? head : next.y * COLS + next.x;
    uint destination = oldAge[newHead];
    uint kind = destination & CELL_KIND_MASK;
    uint remaining = Decay(destination);
    // Apply the coming movement's decay before collision, so the first rotten
    // segment is edible on the same step that its countdown expires.
    bool solidSkin = kind == SKIN_CELL && remaining > 1;
    bool liveBody = kind == 0 && destination > 1;
    if (wall || liveBody || solidSkin || kind == TREE_CELL) {
        if (game[0].safety) {
            // Latch until the player releases or changes the rejected direction.
            game[0].turnState = held;
            game[0].moving = 0;
            game[0].elapsedUnits = 0;
            game[0].soundEvents = 0;
            EmitSound(SOUND_BLOCK, newHead);
            return;
        }
        game[0].mode = LOST;
        game[0].lostMs = frame.timeMs;
        game[0].soundEvents = 0;
        EmitSound(SOUND_LOST, newHead);
        return;
    }

    game[0].undoCount = min(game[0].undoCount + 1, HISTORY_LIMIT);
    bool apple = kind == APPLE_CELL;
    uint level = apple ? destination & 7u : WHITE;
    bool eat = apple || kind == ROTTEN_CELL || (kind == SKIN_CELL && remaining <= 1);
    EmitSound(eat ? AppleSound(level) :
        direction != game[0].direction ? SOUND_TURN : SOUND_MOVE, newHead);
    operation = eat ? GROW : MOVE;
    newLength = game[0].length + uint(eat);
    if (newLength >= ShedLength(game[0].shedCount)) {
        operation = SHED;
        discarded = newLength - INITIAL_LENGTH;
        newLength = INITIAL_LENGTH;
        game[0].shedCount += 1;
        skinId = (game[0].shedCount << ID_SHIFT) & SKIN_ID_MASK;
        EmitSound(SOUND_SHED, newHead);
    }
    game[0].head = newHead;
    game[0].direction = direction;
    game[0].length = newLength;
    if (operation == SHED) {
        // Every fixed stage clears at level 20; the endless stage never clears.
        if (StageCleared(game[0].stage, SnakeLevel(game[0].shedCount))) {
            game[0].mode = WON;
            EmitSound(SOUND_BONUS, newHead);
        }
    }
    if (eat) {
        game[0].eatenCell = newHead;
        game[0].eatenMs = frame.timeMs;
        uint score = game[0].score + (1u << level);
        game[0].score = score;
        game[0].best = max(score, game[0].best);
        uint slot = game[0].popupCursor % POPUP_COUNT;
        game[0].popups[slot].cell = newHead;
        game[0].popups[slot].timeMs = frame.timeMs;
        game[0].popups[slot].level = level;
        game[0].popupCursor += 1;

        // Each meal grants one roll, even if it upgrades an existing apple.
        spawnNeeded = 1;
        if (apple) {
            game[0].appleCount -= 1;
            if (level == WHITE) {
                game[0].whiteEaten += 1;
                if (game[0].whiteEaten % 3 == 0) {
                    ++spawnNeeded;
                    EmitSound(SOUND_BONUS, newHead);
                }
            }
        }
    }
    // Every tree stocks its own fruit: a shared timer only decides when the
    // orchard is inspected, and each tree without a ripe apple nearby is
    // refilled. A tree that already holds a full apple sits the round out.
    uint trees = min(game[0].treeCount, TREE_MAX);
    if (trees && ++game[0].treeSteps == TREE_PERIOD) {
        game[0].treeSteps = 0;
        for (uint i = 0; i < trees; ++i) {
            bool stocked = false;
            for (uint cell = 0; cell < CELL_COUNT && !stocked; ++cell) {
                uint item = oldAge[cell];
                stocked = (item & CELL_KIND_MASK) == APPLE_CELL && (item & 7u) == RED &&
                    TreeDistance(cell, game[0].trees[i]) <= FRUIT_RADIUS;
            }
            if (!stocked) dropFruit |= 1u << i;
        }
    }
    if (spawnNeeded || dropFruit) {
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

// Salted variant for the per-round orchard draw. The salt goes into the hash
// input only, so the low ten bits still carry the cell index.
uint SaltedKey(uint cell, uint salt) {
    uint hash = foodSeed ^ cell ^ salt;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;
    return (hash << 10) | cell;
}

// Capture the original links before any lane replaces a live age with skin.
uint ShellLinks(uint cell, uint age) {
    uint links = 0;
    int2 xy = int2(cell % COLS, cell / COLS);
    for (uint dir = 0; dir < 4; ++dir) {
        int2 p = xy + offsets[dir];
        if (any(p < 0) || any(p >= int2(COLS, ROWS))) continue;
        uint other = oldAge[p.y * COLS + p.x];
        // Retain the link to the first live segment as the exposed cut face.
        if (other && other <= CELL_COUNT && abs(int(other) - int(age)) == 1)
            links |= 1u << dir;
    }
    return links << LINK_SHIFT;
}

void UpdateCell(uint cell) {
    bool freshSkin = false;
    if (operation == RESET) {
        // Keep the orchard clear of the starting snake and its straight
        // approach to the first apple. Trees also keep their distance from
        // one another so every trunk stays a separate 3x3 footprint.
        uint x = cell % COLS, y = cell / COLS;
        bool fits = x >= FRUIT_RADIUS && x < COLS - FRUIT_RADIUS &&
                    y >= FRUIT_RADIUS && y < ROWS - FRUIT_RADIUS;
        bool clear = x + FRUIT_RADIUS < START_X - 7 || x > START_X + 5 + FRUIT_RADIUS ||
                     y + FRUIT_RADIUS < 7 || y > 9 + FRUIT_RADIUS;
        uint count = min(game[0].treeCount, TREE_MAX);
        for (uint i = 0; i < count; ++i) {
            // Prefer a wide gap, then relax so a crowded board still places every
            // tree instead of leaving an unused slot.
            uint pick = 1023u;
            for (uint gap = TREE_SPACING; ; gap -= 1) {
                bool apart = true;
                for (uint j = 0; j < i; ++j)
                    apart = apart && TreeDistance(cell, treePicks[j]) > gap;
                if (fits && clear && apart)
                    InterlockedMin(winner, SaltedKey(cell, i * 0x9e3779b9u));
                GroupMemoryBarrierWithGroupSync();
                pick = winner & 1023u;
                treePicks[i] = pick;
                if (cell == 0) game[0].trees[i] = pick;
                GroupMemoryBarrierWithGroupSync();
                winner = 0xffffffffu;
                if (pick < CELL_COUNT || gap <= 2 * TREE_RADIUS) break;
            }
        }
        uint value = InitialAge(cell);
        for (uint i = 0; i < count; ++i)
            if (TreeDistance(cell, treePicks[i]) <= TREE_RADIUS) value = TREE_CELL;
        if (cell == 7 * COLS + START_X + 5) value = APPLE_CELL;
        cells[cell] = value;
    } else if (operation == MOVE || operation == GROW || operation == SHED) {
        // On a normal tick each age counts down, erasing the tail. Keeping
        // every age unchanged for one tick adds a segment without shifting.
        uint age = oldAge[cell];
        uint kind = age & CELL_KIND_MASK;
        if (kind == SKIN_CELL) {
            uint remaining = Decay(age);
            if (remaining == 1 && (age & SKIN_AGE_MASK) == 1) InterlockedMin(skinSoundCell, cell);
            age = remaining > 1 ? age - (1u << DECAY_SHIFT) : ROTTEN_CELL | (age & (SKIN_ID_MASK | SKIN_LINK_MASK | SKIN_AGE_MASK));
        } else if (kind == 0 && age > 0) {
            if (operation == MOVE) --age;
            else if (operation == SHED) {
                freshSkin = age <= discarded;
                age = freshSkin ? SKIN_CELL | skinId | ((SKIN_DELAY + age) << DECAY_SHIFT) | ShellLinks(cell, age) | age
                                       : age - discarded;
            }
        }
        if (cell == newHead) age = newLength;
        cells[cell] = age;
        if (operation == SHED) GroupMemoryBarrierWithGroupSync();
        oldAge[cell] = age;
    }

    // Resolve each roll against the preceding result. Protect the entire new
    // shell from tree drops, replacements and bonuses on the shedding tick.
    // Every pending tree is served in turn, then the global refills follow.
    GroupMemoryBarrierWithGroupSync();
    for (;;) {
        // Publish the previous round's counters before any lane reads them.
        GroupMemoryBarrierWithGroupSync();
        uint mask = dropFruit, need = spawnNeeded;
        if (!mask && !need) break;
        bool localFruit = mask != 0;
        uint center = localFruit ? game[0].trees[firstbitlow(mask)] : 0;
        if (cell == 0 && localFruit) dropFruit = mask & (mask - 1);
        uint value = oldAge[cell], kind = value & CELL_KIND_MASK;
        bool eligible = value == 0 || kind == APPLE_CELL || (kind == SKIN_CELL && !freshSkin);
        if (localFruit)
            eligible = (eligible || kind == ROTTEN_CELL) && TreeDistance(cell, center) <= FRUIT_RADIUS;
        if (eligible)
            InterlockedMin(winner, FoodKey(cell));
        GroupMemoryBarrierWithGroupSync();
        bool found = winner != 0xffffffffu;
        if (found && cell == (winner & 1023u)) {
            upgraded = uint(kind == APPLE_CELL);
            uint level = kind == APPLE_CELL ? min((value & 7u) + 1, RED) :
                         value == 0 ? WHITE : GREEN;
            uint apple = APPLE_CELL | level;
            cells[cell] = apple;
            oldAge[cell] = apple;
        }
        GroupMemoryBarrierWithGroupSync();
        if (cell == 0) {
            // A crowded tree ring expires without a fruit; other trees still fill.
            if (!localFruit) spawnNeeded = found ? need - 1 : 0;
            if (found) {
                if (!upgraded) game[0].appleCount += 1;
                foodSeed = foodSeed * 1664525u + 1013904223u;
                game[0].seed = foodSeed;
                winner = 0xffffffffu;
            }
        }
    }
    if (cell == 0 && skinSoundCell < CELL_COUNT) EmitSound(SOUND_RIPEN, skinSoundCell);
}

// Store one compact description per emitter. Local offsets occupy the low
// byte in each tile list, followed by field ID, orientation and age or tier.
uint Emitter(uint cell, uint value, bool halo) {
    uint kind = value & CELL_KIND_MASK;
    if (!value) return 0;
    if (kind == APPLE_CELL)
        return ((FIELD_APPLE + AppleFrame()) << 8) | ((value & 7) << 18);
    if (kind != ROTTEN_CELL && (kind != 0 || !halo)) return 0;
    if (cell == game[0].head) {
        uint slot = HeadFrame(game[0].mode, game[0].eatenCell, game[0].eatenMs, game[0].lostMs);
        return (slot << 8) | (game[0].direction << 16) | (value << 18);
    }
    uint links = 0;
    int2 xy = int2(cell % COLS, cell / COLS);
    for (uint dir = 0; dir < 4; ++dir) {
        int2 p = xy + offsets[dir];
        if (any(p < 0) || any(p >= int2(COLS, ROWS))) continue;
        uint other = oldAge[p.y * COLS + p.x];
        if (!other || (other & (CELL_KIND_MASK | SKIN_ID_MASK)) != (value & (CELL_KIND_MASK | SKIN_ID_MASK))) continue;
        if (abs(int(other & SKIN_AGE_MASK) - int(value & SKIN_AGE_MASK)) == 1) links |= 1u << dir;
    }
    if (kind == ROTTEN_CELL) {
        uint original = (value & SKIN_LINK_MASK) >> LINK_SHIFT;
        return SkinField(original, original & ~links) << 8;
    }
    uint slot = FIELD_BODY, dir = RIGHT;
    if (value == 1) {
        slot = FIELD_TAIL + (Loop(8, 12) + game[0].length - 1) % 8;
        dir = firstbitlow(links) & 3;
    } else if (links == 10) dir = DOWN;
    else if (links != 5) slot += links == 3 ? 1 : links == 6 ? 2 : links == 9 ? 3 : 4;
    return (slot << 8) | (dir << 16) | (value << 18);
}

// Build a bounded list per destination cell. The pixel shader only needs
// to sample fields whose padded rectangles actually reach that cell.
void BinFields(uint cell) {
    DeviceMemoryBarrierWithGroupSync();
    oldAge[cell] = cells[cell];
    GroupMemoryBarrierWithGroupSync();
    uint level = SnakeLevel(game[0].shedCount);
    uint stage = game[0].stage;
    bool halo = EndlessStage(stage) && frame.auraOffset > -100;
    uint value = oldAge[cell];
    uint emitter = Emitter(cell, value, halo);
    if (halo && value && value <= CELL_COUNT) {
        float3 tint = Prism(PrismPhase(value));
        radiance[cell] = tint * tint;
    }
    GroupMemoryBarrierWithGroupSync();
    oldAge[cell] = emitter;
    GroupMemoryBarrierWithGroupSync();
    int food = int(ceil(2.0 * (100 + frame.glowOffset) / 100));
    int live = halo ? int(ceil(HaloWidth(stage, level))) : 0;
    int reach = min(int(FIELD_REACH), max(food, live));
    if (halo) reach = max(reach, 2);
    float3 light = 0;
    float weight = 0;
    int2 xy = int2(cell % COLS, cell / COLS);
    uint base = CELL_COUNT + cell * FIELD_STRIDE;
    uint count = 0;
    for (int y = max(-reach, -xy.y); y <= min(reach, int(ROWS) - 1 - xy.y); ++y) {
        for (int x = max(-reach, -xy.x); x <= min(reach, int(COLS) - 1 - xy.x); ++x) {
            int source = int(cell) + y * int(COLS) + x;
            uint item = oldAge[source];
            if (!item) continue;
            bool snake = ((item >> 8) & 255) < FIELD_APPLE;
            // Gather broad reflected light separately from the narrow contour halo.
            if (halo && snake) {
                float w = saturate(1 - (x * x + y * y) / 8.0);
                weight += w * w;
                light += radiance[source] * (w * w);
            }
            int limit = snake ? live : food;
            if (!limit || max(abs(x), abs(y)) > limit) continue;
            ++count;
            cells[base + count] = item | uint(x + 8) | (uint(y + 8) << 4);
        }
    }
    // A bounded response keeps neighboring coils from blowing out the scene.
    uint3 rgb = uint3(round(light * (255 / (1.5 + weight))));
    cells[base] = count | (rgb.r << 8) | (rgb.g << 16) | (rgb.b << 24);
}

[numthreads(CELL_COUNT, 1, 1)]
void Simulate(uint cell : SV_GroupIndex) {
    if ((frame.actions & ACTION_INIT) == 0) oldAge[cell] = cells[cell];
    GroupMemoryBarrierWithGroupSync();
    if (cell == 0) Decide(game);
    GroupMemoryBarrierWithGroupSync();
    UpdateCell(cell);
    BinFields(cell);
}
