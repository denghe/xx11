#pragma once

namespace shader {
constexpr char buildActive[] = R"(
StructuredBuffer<uint> changed : register(t0);
RWStructuredBuffer<uint> activeList : register(u0);
RWStructuredBuffer<uint> args : register(u1);
#ifdef ADAPTIVE
RWStructuredBuffer<uint> fullArgs : register(u2);
#endif
cbuffer Params : register(b0) { uint cols, rows, phase, forceAll; };
[numthreads(64,1,1)]
void main(uint id : SV_DispatchThreadID) {
    if (id >= cols*rows) return;
#ifdef ADAPTIVE
    // Skip compaction during the dense interval. Four tracked passes rebuild history.
    if (fullArgs[3] > 4) return;
    bool refresh = forceAll != 0 || fullArgs[3] != 0;
#else
    bool refresh = forceAll != 0;
#endif
    uint x = id % cols, y = id / cols;
    // The packed seam connects the last column to the first.
    uint left = x == 0 ? cols-1 : x-1, right = x+1 == cols ? 0 : x+1;
    uint latest = 0;
    for (uint row = max(y,1u)-1; row <= min(y+1,rows-1); ++row) {
        [unroll] for (uint halfRow = 0; halfRow < 2; ++halfRow) {
            uint base = (row*2+halfRow)*cols;
#ifdef HEAT_LIST
            base += rows*2*cols;
#endif
            latest = max(latest, max(changed[base+left], max(changed[base+x], changed[base+right])));
        }
    }
    if (refresh || phase-latest < 4) {
        uint slot;
        InterlockedAdd(args[0], 1, slot);
        activeList[slot] = (y << 16) | x;
    }
}
)";

// Exactly one dispatch has a nonzero X dimension. The dense kernel does
// not maintain timestamps, so always refresh before trusting the list again.
constexpr char selectSchedule[] = R"(
RWStructuredBuffer<uint> args : register(u0);
RWStructuredBuffer<uint> fullArgs : register(u1);
cbuffer Params : register(b0) { uint cols, rows, phase, height; };
[numthreads(1,1,1)]
void main() {
    uint remaining = fullArgs[3];
#ifdef BY_TYPE
    if (!remaining && phase >= 4 && args[0] == cols*rows)
#else
    if (!remaining && phase >= 4 && args[0]*100 >= cols*rows*85)
#endif
        remaining = 64;
    bool dense = remaining > 4;
    fullArgs[0] = dense ? cols : 0;
    fullArgs[1] = height;
    fullArgs[2] = 1;
    fullArgs[3] = remaining ? remaining-1 : 0;
    if (dense) args[0] = 0;
}
)";

// One list segment per kernel. All kernels use the same block phase.
constexpr char classify[] = R"(
StructuredBuffer<uint> stamps : register(t0);
StructuredBuffer<uint> dense : register(t1);
RWStructuredBuffer<uint> tiles : register(u0);
RWStructuredBuffer<uint> motion : register(u1);
RWStructuredBuffer<uint> heat : register(u2);
RWStructuredBuffer<uint> both : register(u3);
cbuffer Params : register(b0) { uint cols, rows, phase, forceAll; };
[numthreads(64,1,1)]
void main(uint id : SV_DispatchThreadID) {
    uint count = cols*rows;
    if (id >= count || dense[3] > 4) return;
    uint x = id%cols, y = id/cols;
    uint left = x ? x-1 : cols-1, right = x+1 == cols ? 0 : x+1;
    uint movement = 0, thermal = 0;
    for (uint row = max(y,1u)-1; row <= min(y+1,rows-1); ++row) {
        [unroll] for (uint h = 0; h < 2; ++h) {
            uint base = (row*2+h)*cols;
            movement = max(movement,max(stamps[base+left],max(stamps[base+x],stamps[base+right])));
            base += 2*count;
            thermal = max(thermal,max(stamps[base+left],max(stamps[base+x],stamps[base+right])));
        }
    }
    bool moving = phase-movement < 4;
    bool hot = thermal != 0 && phase-thermal < 32;
    uint slot;
    if (forceAll || dense[3] || (moving && hot)) {
        InterlockedAdd(both[0],1,slot);
        slot += 2*count;
    } else if (moving) {
        InterlockedAdd(motion[0],1,slot);
    } else if (hot && (phase&7) == (((phase>>3)+3)&3)) {
        // Rotate the slow tick through all four phases in 32 material steps.
        InterlockedAdd(heat[0],1,slot);
        slot += count;
    } else return;
    tiles[slot] = (y<<16)|x;
}
)";

constexpr char edit[] = R"(
#ifdef THERMAL
RWStructuredBuffer<uint> heat : register(u2);
#endif
RWStructuredBuffer<uint> grid : register(u0);
#ifdef SOA
RWStructuredBuffer<uint> states : register(u1);
#endif
#ifdef INDIRECT
#ifdef THERMAL
RWStructuredBuffer<uint> changed : register(u3);
#else
RWStructuredBuffer<uint> changed : register(u2);
#endif
#endif
cbuffer Params : register(b0) {
    uint n, mode, radius, material;
    int2 center;
    uint seed, wakePhase, heatBrush, heatPhase;
};
uint hash(uint v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    return v ^ (v >> 16);
}
uint cellId(int2 p) {
    uint i = p.y * n + p.x;
    uint grain = 2 + (hash(i + seed) % 252);
    uint value = 0;
    if (mode == 0) value = material == 2 ? grain : material;
    if (mode == 1) {
        float2 uv = (p + 0.5) / n;
        float x = abs(uv.x - 0.5);
        float y = uv.y;
        if (x < 0.41 && y > 0.055 + 0.013*sin(uv.x*24) && y < 0.46 - x*0.48)
            value = grain;
        if (x > 0.036 && abs(y - (0.465 - x*0.48)) < 0.009 ||
            x < 0.24 && abs(y - (0.61 + x*0.5)) < 0.009 ||
            x > 0.16 && abs(y - (0.93 - x*0.34)) < 0.009)
            value = 1;
    }
    if (mode == 4) {
        float2 uv = (p + 0.5) / n;
        if (uv.y > 0.64 || (uv.x < 0.26 && uv.y > 0.22)) value = 255;
        if (abs(uv.x - 0.62) < 0.16 && uv.y > 0.09 && uv.y < 0.39) value = grain;
        if (abs(uv.y - (0.52 - 0.48*abs(uv.x-0.62))) < 0.008 &&
            abs(uv.x-0.62) > 0.04 && abs(uv.x-0.62) < 0.22) value = 1;
    }
    if (mode == 6) {
        float2 uv = (p + 0.5) / n;
        // Start with the lightest fluid at the bottom to show the inversion.
        if (uv.y > 0.68) value = 254;
        else if (uv.y > 0.39 && uv.x > 0.16 && uv.x < 0.84) value = 255;
        else if (uv.y > 0.09 && uv.y < 0.31 && abs(uv.x-0.5) < 0.18) value = grain;
    }
    if (mode == 2 || mode == 5 || mode == 7 || mode == 9 || mode == 11) {
        // Mirrored pairs have complementary occupancy, exactly half full.
        uint key = p.y * n + min(uint(p.x), n - 1 - uint(p.x));
        if ((hash(key + seed) & 1) == uint(p.x < int(n/2))) value = grain;
        // Assign opposite materials to vertically mirrored pairs of occupied slots.
        uint pairKey = min(uint(p.y), n-1-uint(p.y))*n + key%n;
        if (mode != 2 && value && (hash(pairKey ^ seed ^ 521u) & 1) == uint(p.y < int(n/2)))
            value = 255;
        // Each interior mirrored quartet has one fluid cell. Replace half with oil.
        uint halfSide = n/2-1;
        uint slot = (min(uint(p.y), n-1-uint(p.y))-1)*halfSide + (key%n)-1;
        if (mode == 7 && value == 255 && (slot & 1)) value = 254;
    }
#ifdef DENSITY
    // Translate the existing scene generator so both kernels see identical layouts.
#ifdef MATERIAL_IDS
    if (any(p == 0) || any(p == int(n)-1)) return 255;
    if (mode == 0) return material;
    if (mode == 18) return p.y >= int(n/2) ? 252 : 0;
    if (mode == 14) {
        float2 uv = (p+0.5)/n;
        if (abs(uv.x-0.5)<0.004 && uv.y>0.35) return 255;
        if (uv.x<0.49 && uv.y>0.78) return 248;
        if (abs(uv.x-0.25)<0.15 && uv.y>0.32 && uv.y<0.52) return 229;
        if (uv.x>0.52 && uv.y>0.75) return 40;
        if (uv.x>0.56 && uv.x<0.92 && uv.y>0.70 && uv.y<=0.75) return 249;
        if (abs(uv.x-0.74)<0.03 && uv.y>0.68 && uv.y<=0.70) return 250;
        return 0;
    }
    if (mode == 15 || mode == 16) {
        if (uint(p.x) % (n/4) >= material) return p.y >= int(n/2) ? 204 : 0;
        if ((p.y+seed)&1) return 0;
        uint r = hash(i+seed) % 16;
        if (mode == 16) {
            if (r == 0) return 248;
            if (r == 1) return 249;
            if (r == 2) return 250;
        }
        return r < 6 ? 229 : r < 10 ? 40 : 204;
    }
    if (mode == 10) return (p.y*16u/n)*16 + p.x*16u/n;
    // A central 1/16-width band moves. The rest is a level bed of sand.
    // Both regions are exactly half occupied inside the fixed boundary.
    if (mode == 12) {
        if (abs(p.x-int(n/2)) < int(n/32))
            return ((p.y+seed) & 1) ? 1 + hash(i + seed + 73u) % 254 : 0;
        return p.y >= int(n/2) ? ((153u*73u)%255u) : 0;
    }
    // Repeat the moving band in all four strips to control packed tile coverage.
    if (mode == 13) {
        uint span = n/4;
        if (uint(p.x) % span < material)
            return ((p.y+seed) & 1) ? 1 + hash(i + seed + 73u) % 254 : 0;
        return p.y >= int(n/2) ? ((153u*73u)%255u) : 0;
    }
    if (mode == 11) return value ? 1 + hash(i + seed + 73u) % 254 : 0;
#else
    if (any(p == 0) || any(p == int(n)-1)) return 0xf0;
#endif
    uint rank = value == 0 ? 0 : value == 1 ? 15 : value == 254 ? 2 : value == 255 ? 5 : 10;
    if (mode == 0) rank = material;
    if (mode == 8) rank = (p.y * 14u / n) + 1;
    if (mode == 9 && value) rank = 1 + hash(i + seed + 73u) % 14;
    uint shade = hash(i + seed) & 15;
#ifdef MATERIAL_IDS
    // Permute IDs to prevent accidental dependence on their numeric order.
    if (!rank || rank == 15) return rank == 15 ? 255 : 0;
    return ((1 + (rank-1)*16 + shade)*73) % 255;
#else
    return (rank << 4) | (rank > 0 && rank < 15 ? shade : 0);
#endif
#else
    return any(p == 0) || any(p == int(n)-1) ? 1 : value;
#endif
}
uint cellValue(int2 p, uint old) {
    // Preserve complete cells outside the circular brush.
    if (mode == 0) {
        float2 delta = float2(p - center);
        if (dot(delta, delta) > radius * radius) return old;
    }
    uint v = cellId(p);
#if defined(CELL_STATE) || defined(SOA)
    uint state = hash((p.y*n + p.x) ^ seed ^ 0x4b1d793du) >> 24;
#ifdef CHEM_TABLE
    if (v == 250) state = 64;
#endif
    return v == 0 || v == 255 ? v : v | (state << 8);
#else
    return v;
#endif
}
[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID) {
    int2 origin = mode == 0 ? center - int(radius) : int2(0,0);
    int2 p = origin + int2(id.xy);
    if (p.y < 0 || p.y >= int(n)) return;
#ifdef PACKED
    uint span = n / LANES;
    if (id.x >= span) return;
    uint x = (max(origin.x, 0) + id.x) % span;
    uint index = p.y * span + x;
    uint old = mode == 0 ? grid[index] : 0;
#ifdef SOA
    uint oldState = mode == 0 ? states[index] : 0;
    uint newState = 0;
#endif
#ifdef THERMAL
    uint oldHeat = mode == 0 ? heat[index] : 0;
    uint nextHeat = 0;
#endif
    uint word = 0;
    [unroll] for (uint k = 0; k < LANES; ++k) {
        uint shift = CELL_BITS*k;
        uint previous = (old >> shift) & CELL_MASK;
#ifdef SOA
        previous |= ((oldState >> shift) & 255u) << 8;
#endif
        uint v = cellValue(int2(x + k*span, p.y), previous);
#ifdef THERMAL
        int2 pos = int2(x+k*span,p.y);
        float2 dist = float2(pos-center);
        uint t = (oldHeat >> shift) & 255;
        if (!mode && heatBrush) v = previous;
        if (mode || dot(dist,dist) <= radius*radius) {
            uint idValue = v & 255;
            t = idValue == 250 ? 255 : idValue == 248 ? 240 : idValue == 251 ? 120 : 24;
            if (mode == 18 && idValue == 252 && x < material && ((p.y/16)&1)) t = 160;
            if (!mode && heatBrush && idValue != 255) t = heatBrush == 1 ? 240 : 0;
        }
        nextHeat |= t << shift;
#endif
        word |= (v & CELL_MASK) << shift;
#ifdef SOA
        newState |= (v >> 8) << shift;
#endif
    }
#ifdef SOA
    states[index] = newState;
#endif
    grid[index] = word;
#ifdef THERMAL
    heat[index] = nextHeat;
#endif
#else
    if (p.x < 0 || p.x >= int(n)) return;
    uint i = p.y * n + p.x;
    grid[i] = cellValue(p, mode == 0 ? grid[i] : 0);
#endif
#ifdef INDIRECT
    // x is the physical word column after wrapping across packed strips.
    bool edited = word != old;
#ifdef THERMAL
#ifdef SPLIT_HEAT
    if (!mode && (edited || nextHeat != oldHeat)) {
        uint cols = (span+31)/32;
        uint stamp = (((n+63)/64)*2 + uint(p.y)/32)*cols + x/32;
        InterlockedMax(changed[stamp], heatPhase);
    }
#else
    edited = edited || nextHeat != oldHeat;
#endif
#endif
    if (!mode && edited) {
        uint stamp = (uint(p.y)/32)*((span+31)/32) + x/32;
        InterlockedMax(changed[stamp], wakePhase);
    }
#endif
}
)";

constexpr char step[] = R"(
RWStructuredBuffer<uint> grid : register(u0);
#ifdef SOA
RWStructuredBuffer<uint> states : register(u1);
#endif
cbuffer Params : register(b0) { uint n, phase; };
[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint2 p = id.xy * 2 + uint2((phase ^ (phase >> 1)) & 1, phase & 1);
    if (any(p + 1 >= n)) return;
    uint i = p.y * n + p.x;
    uint a = grid[i], b = grid[i+1], c = grid[i+n], d = grid[i+n+1];
    // Vertical moves take priority. Never move through a blocked corner.
    bool left = a > 1 && c == 0;
    bool right = b > 1 && d == 0;
    bool slideR = a > 1 && b == 0 && c != 0 && d == 0;
    bool slideL = b > 1 && a == 0 && d != 0 && c == 0;
    grid[i] = left || slideR ? 0 : a;
    grid[i+1] = right || slideL ? 0 : b;
    grid[i+n] = left ? a : slideL ? b : c;
    grid[i+n+1] = right ? b : slideR ? a : d;
}
)";

// Each packed cell belongs to a separate vertical strip. All strips
// share the same block phase, so every word has exactly one writer.
constexpr char packedStep[] = R"(
RWStructuredBuffer<uint> grid : register(u0);
#ifdef SOA
RWStructuredBuffer<uint> states : register(u1);
#endif
cbuffer Params : register(b0) { uint n, phase, otherPhase, heatOffset; };

// A high guard bit prevents borrow between lanes. Expand nonzero to 0xff.
uint occupied(uint v) {
    uint high = (((v | 0x80808080u) - 0x01010101u) | v) & 0x80808080u;
    return (high >> 7) * 255u;
}
#ifdef DENSITY
// Each byte holds a rank in 0..127. 127 + x - y stays within 0..254,
// so its high bit tests x > y without carry or borrow across lanes.
uint heavier(uint x, uint y) {
    uint high = (0x7f7f7f7fu + x - y) & 0x80808080u;
    return high | (high - (high >> 7));
}
#endif
#ifdef MATERIAL_IDS
StructuredBuffer<uint> materials : register(t0);
uint properties(uint ids) {
    uint packed = 0;
    [unroll] for (uint k = 0; k < LANES; ++k) {
        uint entry = materials[(ids >> (CELL_BITS*k)) & 255u];
        // Replicate the property byte so each exchange mask covers both ID and state.
#ifdef CELL_STATE
        packed |= ((entry & 255u) * 257u) << (CELL_BITS*k);
#else
        packed |= (entry & 255u) << (CELL_BITS*k);
#endif
    }
    return packed;
}
#endif
#ifdef REACTIONS
// Each mask covers four independent byte lanes. Evaluate both axes from
// the original IDs so new flames propagate at most one cell per pass.
uint matches(uint ids, uint id) {
    return ~occupied(ids ^ (id * 0x01010101u));
}
#ifdef THERMAL
RWStructuredBuffer<uint> heat : register(u2);
uint4 unpackHeat(uint t) {
    return (t >> uint4(0,8,16,24)) & 255;
}
uint packHeat(uint4 t) {
    return t.x | (t.y<<8) | (t.z<<16) | (t.w<<24);
}
// Exchange a quarter of the difference, rounding toward zero. Each
// edge conserves heat and stops changing once the difference is below four.
void conduct(inout uint4 a, inout uint4 b, uint ia, uint ib) {
    int4 delta = (int4(a)-int4(b))/4;
    delta *= int4((unpackHeat(ia) != 255) & (unpackHeat(ib) != 255));
    a = uint4(int4(a)-delta);
    b = uint4(int4(b)+delta);
}
uint transform(inout uint ids, inout uint4 t, uint contact) {
    uint4 v = unpackHeat(ids);
    // Contact products survive this pass. Cool steam can condense later.
    uint4 next = (v == 229 && t >= 100) ? 251 : (v == 251 && t <= 80) ? 229 :
                 (v == 252 && t >= 200) ? 248 : (v == 248 && t <= 180) ? 252 :
                 ((v == 40 && t >= 135) || (v == 249 && t >= 155)) ? 250 : v;
    next = unpackHeat(contact) != 0 ? v : next;
    t = next == 250 ? 255 : t;
    uint old = ids;
    ids = packHeat(next);
    return occupied(old ^ ids);
}
#endif
#ifdef RULE_TABLE
#ifdef CLASS_RULES
uint classes(uint ids) {
    uint result = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
        result |= (materials[(ids >> (8*k)) & 255] >> 24) << (8*k);
    return result;
}
void classEdge(uint first, uint second, uint x, uint y, out uint left, out uint right) {
    left = right = 0;
    [unroll] for (uint k = 0; k < 4; ++k) {
        uint shift = 8*k;
        uint index = ((x >> shift) & 31)*32 + ((y >> shift) & 31);
        uint rule = materials[256 + index];
        uint pairIds = ((first >> shift) & 255) | (((second >> shift) & 255) << 8);
        uint delta = (pairIds ^ rule) & (rule >> 16);
        left |= (delta & 255) << shift;
        right |= (delta >> 8) << shift;
    }
}
#else
// The low and high bytes encode XOR changes for the two endpoints.
// Zero is the identity for any input pair, including ID zero.
void edge(uint first, uint second, out uint left, out uint right) {
    left = right = 0;
    [unroll] for (uint k = 0; k < 4; ++k) {
        uint shift = 8*k;
        uint pairId = ((first >> shift) & 255) * 256 + ((second >> shift) & 255);
        uint rule = materials[256 + pairId];
        left |= (rule & 255) << shift;
        right |= (rule >> 8) << shift;
    }
}
#endif
uint applyRule(inout uint ids, uint horizontal, uint vertical) {
    uint delta = horizontal | (vertical & ~occupied(horizontal));
    ids ^= delta;
    return occupied(delta);
}
#else
uint react(inout uint ids, uint neighborsFire, uint neighborsWater, uint neighborsLava) {
    uint ignite = (matches(ids,40) | matches(ids,249)) & neighborsFire;
    uint steam = matches(ids,229) & neighborsLava;
    uint rock = matches(ids,248) & neighborsWater;
    ids = (ids & ~(ignite | steam | rock)) | (ignite & 0xfafafafau)
        | (steam & 0xfbfbfbfbu) | (rock & 0xfcfcfcfcu);
    return ignite | steam | rock;
}
#endif
void age(inout uint ids, inout uint state, uint changedMask) {
    uint fire = matches(ids,250);
    state = (state & ~changedMask) | (changedMask & fire & 0x40404040u);
    // Subtract only from positive counters to avoid borrowing across bytes.
    state -= fire & occupied(state) & 0x01010101u;
    ids &= ~(fire & ~occupied(state));
}
#endif
#ifdef SPLIT_HEAT
groupshared uint heatDirty;
#ifndef INDIRECT
RWStructuredBuffer<uint> changed : register(u3);
#endif
#endif
#ifdef INDIRECT
StructuredBuffer<uint> activeList : register(t1);
#ifdef THERMAL
RWStructuredBuffer<uint> changed : register(u3);
#else
RWStructuredBuffer<uint> changed : register(u2);
#endif
groupshared uint moved;
[numthreads(16,16,1)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint lane : SV_GroupIndex) {
#ifdef BY_TYPE
    uint tile = activeList[group.x + LIST_SEGMENT*(heatOffset/2)];
#else
    uint tile = activeList[group.x];
#endif
    uint2 origin = uint2(tile & 65535, tile >> 16);
    uint2 id = origin * uint2(16,32) + local.xy + uint2(0,16*group.y);
    uint stamp = (origin.y*2 + group.y)*((n/4+31)/32) + origin.x;
    if (!lane) moved = 0;
    GroupMemoryBarrierWithGroupSync();
#elif defined(SPLIT_HEAT)
[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint stamp = group.y*((n/4+31)/32)+group.x;
#else
[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID) {
#endif
#ifdef SPLIT_HEAT
    if (!lane) heatDirty = 0;
    GroupMemoryBarrierWithGroupSync();
#endif
    uint span = n / LANES;
    uint x = id.x * 2 + ((phase ^ (phase >> 1)) & 1);
    uint y = id.y * 2 + (phase & 1);
#if defined(INDIRECT) || defined(SPLIT_HEAT)
    if (x < span && y + 1 < n) {
#else
    if (x >= span || y + 1 >= n) return;
#endif
    bool seam = x + 1 == span;
    uint i = y * span + x;
    uint j = y * span + (seam ? 0 : x + 1);
    uint a = grid[i], b = grid[j], c = grid[i+span], d = grid[j+span];
    // Match each strip's last column to the next strip's first column.
    // The outermost pair consists of two permanent wall cells.
    if (seam) {
        b = (b >> CELL_BITS) | (b << (32-CELL_BITS));
        d = (d >> CELL_BITS) | (d << (32-CELL_BITS));
    }
#ifdef HEAT_ONLY
    uint ta = heat[i], tb = heat[j], tc = heat[i+span], td = heat[j+span];
    if (seam) {
        tb = (tb >> 8) | (tb << 24);
        td = (td >> 8) | (td << 24);
    }
    uint4 qa = unpackHeat(ta), qb = unpackHeat(tb), qc = unpackHeat(tc), qd = unpackHeat(td);
    conduct(qa,qb,a,b);
    conduct(qc,qd,c,d);
    conduct(qa,qc,a,c);
    conduct(qb,qd,b,d);
    uint ma = transform(a,qa,0), mb = transform(b,qb,0);
    uint mc = transform(c,qc,0), md = transform(d,qd,0);
    uint ha = packHeat(qa), hb = packHeat(qb), hc = packHeat(qc), hd = packHeat(qd);
    uint converted = ma | mb | mc | md;
    if ((ta^ha) | (tb^hb) | (tc^hc) | (td^hd) | converted) {
        InterlockedOr(heatDirty, 1);
        heat[i] = ha;
        heat[j] = seam ? (hb << 8) | (hb >> 24) : hb;
        heat[i+span] = hc;
        heat[j+span] = seam ? (hd << 8) | (hd >> 24) : hd;
    }
    [branch] if (converted) {
#ifdef INDIRECT
        InterlockedOr(moved, 1);
#endif
        uint sa = ma & matches(a,250) & 0x40404040u;
        uint sb = mb & matches(b,250) & 0x40404040u;
        uint sc = mc & matches(c,250) & 0x40404040u;
        uint sd = md & matches(d,250) & 0x40404040u;
        if (seam) {
            mb = (mb << 8) | (mb >> 24);
            md = (md << 8) | (md >> 24);
            sb = (sb << 8) | (sb >> 24);
            sd = (sd << 8) | (sd >> 24);
        }
        states[i] = (states[i]&~ma) | sa;
        states[j] = (states[j]&~mb) | sb;
        states[i+span] = (states[i+span]&~mc) | sc;
        states[j+span] = (states[j+span]&~md) | sd;
#else
#ifdef WATER
#ifdef DENSITY
#ifdef MATERIAL_IDS
#ifdef REACTIONS
    uint ma = 0, mb = 0, mc = 0, md = 0;
#ifdef RULE_TABLE
    uint ha,hb,hc,hd,va,vb,vc,vd;
#ifdef CLASS_RULES
    uint ca = classes(a), cb = classes(b), cc = classes(c), cd = classes(d);
    classEdge(a,b,ca,cb,ha,hb);
    classEdge(c,d,cc,cd,hc,hd);
    classEdge(a,c,ca,cc,va,vc);
    classEdge(b,d,cb,cd,vb,vd);
#else
    edge(a,b,ha,hb);
    edge(c,d,hc,hd);
    edge(a,c,va,vc);
    edge(b,d,vb,vd);
#endif
    ma = applyRule(a,ha,va);
    mb = applyRule(b,hb,vb);
    mc = applyRule(c,hc,vc);
    md = applyRule(d,hd,vd);
    uint reacting = ma | mb | mc | md | matches(a,250) | matches(b,250) | matches(c,250) | matches(d,250);
#else
    uint special = ~(occupied((a & 0xf8f8f8f8u)^0xf8f8f8f8u)
                   & occupied((b & 0xf8f8f8f8u)^0xf8f8f8f8u)
                   & occupied((c & 0xf8f8f8f8u)^0xf8f8f8f8u)
                   & occupied((d & 0xf8f8f8f8u)^0xf8f8f8f8u));
    uint reacting = 0;
    [branch] if (special) {
        uint fa = matches(a,250) | matches(d,250), fb = matches(b,250) | matches(c,250);
        uint wa = matches(a,229) | matches(d,229), wb = matches(b,229) | matches(c,229);
        uint la = matches(a,248) | matches(d,248), lb = matches(b,248) | matches(c,248);
        ma = react(a,fb,wb,lb);
        mb = react(b,fa,wa,la);
        mc = react(c,fa,wa,la);
        md = react(d,fb,wb,lb);
        reacting = ma | mb | mc | md | fa | fb;
    }
#endif
#endif
#if defined(THERMAL) && (!defined(SPLIT_HEAT) || defined(COMBINED))
    uint ta = heat[i], tb = heat[j], tc = heat[i+span], td = heat[j+span];
    if (seam) {
        tb = (tb >> 8) | (tb << 24);
        td = (td >> 8) | (td << 24);
    }
    uint4 qa = unpackHeat(ta), qb = unpackHeat(tb), qc = unpackHeat(tc), qd = unpackHeat(td);
    conduct(qa,qb,a,b);
    conduct(qc,qd,c,d);
    conduct(qa,qc,a,c);
    conduct(qb,qd,b,d);
    ma |= transform(a,qa,ma);
    mb |= transform(b,qb,mb);
    mc |= transform(c,qc,mc);
    md |= transform(d,qd,md);
    reacting |= ma | mb | mc | md;
    uint ha0 = packHeat(qa), hb0 = packHeat(qb), hc0 = packHeat(qc), hd0 = packHeat(qd);
    uint heatChanged = (ta^ha0) | (tb^hb0) | (tc^hc0) | (td^hd0);
#ifdef INDIRECT
#ifdef COMBINED
    if (heatChanged) InterlockedOr(heatDirty, 1);
#else
    if (heatChanged) InterlockedOr(moved, 1);
#endif
#endif
#endif
    uint pa = properties(a), pb = properties(b);
    uint ra = pa & 0x7f7f7f7fu, rb = pb & 0x7f7f7f7fu;
    uint rc = properties(c) & 0x7f7f7f7fu, rd = properties(d) & 0x7f7f7f7fu;
    uint wall = 0x7f7f7f7fu;
    uint high = pa & pb & 0x80808080u;
    uint liquidOrAir = high | (high - (high >> 7));
#else
    uint ra = (a >> 4) & 0x0f0f0f0fu, rb = (b >> 4) & 0x0f0f0f0fu;
    uint rc = (c >> 4) & 0x0f0f0f0fu, rd = (d >> 4) & 0x0f0f0f0fu;
    uint wall = 0x0f0f0f0fu;
    uint liquidOrAir = heavier(0x08080808u, ra | rb);
#endif
    // Walls keep their full rank as destinations and cannot fall.
    uint srcA = ra & heavier(wall, ra);
    uint srcB = rb & heavier(wall, rb);
    uint downA = heavier(srcA, rc), downB = heavier(srcB, rd);
#ifdef REACTIONS
    // Steam is fixed for normal gravity. Exchange it with air above.
    downA |= matches(a,0) & matches(c,251);
    downB |= matches(b,0) & matches(d,251);
#endif
    uint idle = ~(downA | downB);
    // Cross a corner only if both the side and destination are lighter.
    uint diagA = idle & heavier(srcA, rb) & heavier(srcA, rd);
    uint diagB = idle & heavier(srcB, ra) & heavier(srcB, rc);
    // Only liquids spread over a support. Swap the whole cell.
    uint flow = idle & ~(diagA | diagB) & liquidOrAir & (heavier(ra, 0) ^ heavier(rb, 0));
#ifdef SOA
    // Each thread owns both planes for its blocks. Reuse the exact ID masks,
    // including the lateral exchange, before any state bytes change.
#ifdef SKIP_IDLE
    uint update = downA | downB | diagA | diagB | flow;
#ifdef REACTIONS
    update |= reacting;
#endif
#ifdef THERMAL
#if defined(SPLIT_HEAT) && !defined(COMBINED)
    [branch] if (update) {
        uint ha0 = heat[i], hb0 = heat[j], hc0 = heat[i+span], hd0 = heat[j+span];
        if (seam) {
            hb0 = (hb0 >> 8) | (hb0 << 24);
            hd0 = (hd0 >> 8) | (hd0 << 24);
        }
        ha0 |= matches(a,250);
        hb0 |= matches(b,250);
        hc0 |= matches(c,250);
        hd0 |= matches(d,250);
#else
    [branch] if (heatChanged | update) {
#endif
        uint tac = (ha0^hc0)&downA, tbd = (hb0^hd0)&downB;
        uint tad = (ha0^hd0)&diagA, tbc = (hb0^hc0)&diagB;
        uint horizontal = (ha0^hb0)&flow;
#ifdef SPLIT_HEAT
        if (reacting | tac | tbd | tad | tbc | horizontal) InterlockedOr(heatDirty, 1);
#endif
        ha0 ^= tac^tad^horizontal;
        hb0 ^= tbd^tbc^horizontal;
        hc0 ^= tac^tbc;
        hd0 ^= tbd^tad;
        if (seam) {
            hb0 = (hb0 << 8) | (hb0 >> 24);
            hd0 = (hd0 << 8) | (hd0 >> 24);
        }
        heat[i] = ha0;
        heat[j] = hb0;
        heat[i+span] = hc0;
        heat[j+span] = hd0;
    }
#endif
    [branch] if (update)
#endif
    {
#ifdef INDIRECT
        InterlockedOr(moved, 1);
#endif
        uint sa = states[i], sb = states[j], sc = states[i+span], sd = states[j+span];
        if (seam) {
            sb = (sb >> 8) | (sb << 24);
            sd = (sd >> 8) | (sd << 24);
        }
#ifdef REACTIONS
        [branch] if (reacting) {
            age(a,sa,ma);
            age(b,sb,mb);
            age(c,sc,mc);
            age(d,sd,md);
        }
#endif
        uint sac = (sa ^ sc) & downA, sbd = (sb ^ sd) & downB;
        uint sad = (sa ^ sd) & diagA, sbc = (sb ^ sc) & diagB;
        uint side = (sa ^ sb) & flow;
        sa ^= sac ^ sad ^ side;
        sb ^= sbd ^ sbc ^ side;
        sc ^= sac ^ sbc;
        sd ^= sbd ^ sad;
        if (seam) {
            sb = (sb << 8) | (sb >> 24);
            sd = (sd << 8) | (sd >> 24);
        }
        states[i] = sa;
        states[j] = sb;
        states[i+span] = sc;
        states[j+span] = sd;
    }
#endif
    uint sideways = (a ^ b) & flow;
#else
#ifdef OIL
    // 254 and 255 share their high seven bits. Air and wall are immobile sources.
    uint la = ~occupied(~a & 0xfefefefeu), lb = ~occupied(~b & 0xfefefefeu);
    uint lc = ~occupied(~c & 0xfefefefeu), ld = ~occupied(~d & 0xfefefefeu);
    uint wa = la & ((a & 0x01010101u)*255u), wb = lb & ((b & 0x01010101u)*255u);
    uint oc = lc & ~((c & 0x01010101u)*255u), od = ld & ~((d & 0x01010101u)*255u);
#else
    // Full-byte masks. Air = 0, wall = 1, sand = 2..253, water = 255.
    uint wa = ~occupied(~a), wb = ~occupied(~b);
    uint wc = ~occupied(~c), wd = ~occupied(~d);
#endif
    uint ma = occupied(a & 0xfefefefeu), mb = occupied(b & 0xfefefefeu);

    uint ea = ~occupied(a), eb = ~occupied(b);
    uint ec = ~occupied(c), ed = ~occupied(d);

#ifdef OIL
    uint sa = ma & ~la, sb = mb & ~lb;
    uint downA = (ma & ec) | (sa & lc) | (wa & oc);
    uint downB = (mb & ed) | (sb & ld) | (wb & od);
    // Both columns must be stationary before crossing. Otherwise a grain
    // sliding into oil could compete with water falling into the same cell.
    uint free = ~(downA | downB);
    uint diagA = free & ((ma & eb & ed) | (sa & (eb | lb) & ld) | (wa & (eb | (lb & ~wb)) & od));
    uint diagB = free & ((mb & ea & ec) | (sb & (ea | la) & lc) | (wb & (ea | (la & ~wa)) & oc));
    uint flow = free & ~(diagA | diagB) & ((la & eb) | (lb & ea));
    uint sideways = (a ^ b) & flow;
#else
    uint sa = ma & ~wa, sb = mb & ~wb;
    // Prefer falling straight. Sand swaps with water, including underwater slides.
    uint downA = (ma & ec) | (sa & wc);
    uint downB = (mb & ed) | (sb & wd);
    uint diagA = ~downA & ((ma & eb & ed) | (sa & (eb | wb) & wd));
    uint diagB = ~downB & ((mb & ea & ec) | (sb & (ea | wa) & wc));
    // Only supported water can spread sideways. All swaps are disjoint per lane.
    uint sideways = (wa & eb | wb & ea) & ~ec & ~ed;
#endif
#endif
    uint ac = (a ^ c) & downA, bd = (b ^ d) & downB;
    uint ad = (a ^ d) & diagA, bc = (b ^ c) & diagB;
    a ^= ac ^ ad ^ sideways;
    b ^= bd ^ bc ^ sideways;
    c ^= ac ^ bc;
    d ^= bd ^ ad;
#else
    uint sandA = occupied(a & 0xfefefefeu);
    uint sandB = occupied(b & 0xfefefefeu);
    uint blockC = occupied(c), blockD = occupied(d);
    uint left = sandA & ~blockC, right = sandB & ~blockD;
    uint slideR = sandA & ~occupied(b) & blockC & ~blockD;
    uint slideL = sandB & ~occupied(a) & blockD & ~blockC;
    c |= (a & left) | (b & slideL);
    d |= (b & right) | (a & slideR);
    a &= ~(left | slideR);
    b &= ~(right | slideL);
#endif
#endif
    if (seam) {
        b = (b << CELL_BITS) | (b >> (32-CELL_BITS));
        d = (d << CELL_BITS) | (d >> (32-CELL_BITS));
    }
    grid[i] = a;
    grid[j] = b;
    grid[i+span] = c;
    grid[j+span] = d;
#ifdef HEAT_ONLY
    }
#endif
#if defined(INDIRECT) || defined(SPLIT_HEAT)
    }
    GroupMemoryBarrierWithGroupSync();
#ifdef SPLIT_HEAT
#ifdef HEAT_ONLY
    if (!lane && heatDirty) changed[heatOffset+stamp] = phase+1;
#ifdef INDIRECT
    if (!lane && moved) changed[stamp] = otherPhase;
#endif
#else
    if (!lane && heatDirty) changed[heatOffset+stamp] = otherPhase;
#ifdef INDIRECT
    if (!lane && moved) changed[stamp] = phase+1;
#endif
#endif
#else
    if (!lane && (moved || !phase)) changed[stamp] = moved ? phase+1 : 0;
#endif
#endif
}
)";

constexpr char vertex[] = R"(
float4 main(uint id : SV_VertexID) : SV_POSITION {
    return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);
}
)";

constexpr char pixel[] = R"(
#ifdef THERMAL
StructuredBuffer<uint> heatView : register(t3);
#endif
#ifdef MATERIAL_IDS
StructuredBuffer<uint> palette : register(t1);
#endif
#ifdef SOA
StructuredBuffer<uint> stateGrid : register(t2);
#endif
StructuredBuffer<uint> grid : register(t0);
cbuffer View : register(b0) { uint n; float width; float2 cursor; float radius; };
float4 main(float4 pos : SV_POSITION) : SV_TARGET {
    float2 uv = pos.xy / width;
    uint2 p = min(uint2(uv * n), n-1);
#ifdef PACKED
    uint span = n / LANES;
    uint cell = grid[p.y*span + p.x%span] >> (CELL_BITS*(p.x/span));
    uint v = cell & 255;
#ifdef SOA
    uint state = (stateGrid[p.y*span + p.x%span] >> (8*(p.x/span))) & 255;
#else
    uint state = (cell >> 8) & 255;
#endif
#else
    uint v = grid[p.y*n+p.x];
#endif
    float3 color = lerp(float3(0.035,0.055,0.10), float3(0.09,0.16,0.20), uv.y);
#ifdef DENSITY
#ifdef MATERIAL_IDS
#ifdef CHEM_TABLE
    uint rawId = v;
#endif
    v = (palette[v] >> 8) & 65535;
#endif
    uint rank = v >> 4;
    float shade = (v & 15) / 15.0;
    if (rank == 15) color = float3(0.33,0.56,0.61);
    else if (rank == 10) color = lerp(float3(0.9,0.39,0.12),float3(1,0.9,0.52),shade);
    else if (rank == 5) color = float3(0.08,0.64,0.98) * (0.87+0.13*shade);
    else if (rank == 2) color = float3(0.82,0.91,0.11) * (0.87+0.13*shade);
    else if (rank) {
        float3 hue = abs(frac(rank/14.0 + float3(0,0.6667,0.3333))*6-3);
        color = (0.2+0.8*saturate(hue-1)) * (0.78+0.22*shade);
    }
#else
    if (v == 1) color = float3(0.33,0.56,0.61);
    if (v > 1) color = lerp(float3(0.9,0.39,0.12),float3(1,0.9,0.52), (v-2)/251.0);
#ifdef WATER
    if (v == 255) color = lerp(float3(0.12,0.81,0.96), float3(0.02,0.29,0.78), uv.y);
#endif
#ifdef OIL
    if (v == 254) color = lerp(float3(0.86,0.90,0.15), float3(0.36,0.56,0.04), uv.y);
#endif
#endif
#if defined(CELL_STATE) || defined(SOA)
    if (rank && rank != 15) color *= 0.80 + 0.20 * state / 255.0;
#endif
#ifdef CHEM_TABLE
    if (rawId == 248) color = float3(1,0.18+0.25*state/255.0,0.015);
    if (rawId == 249) color = float3(0.51,0.27,0.10);
    if (rawId == 250) color = float3(1,0.26+0.72*state/64.0,0.04);
    if (rawId == 251) color = float3(0.83,0.94,1);
    if (rawId == 252) color = float3(0.38,0.37,0.41);
#endif
#ifdef THERMAL
    uint t = (heatView[p.y*span+p.x%span] >> (8*(p.x/span))) & 255;
    color = lerp(color,float3(1,0.13,0.01),0.58*saturate((float(t)-24)/200));
    color = lerp(color,float3(0.15,0.67,1),0.5*saturate((24-float(t))/24));
#endif
    if (radius > 0 && abs(distance(pos.xy, cursor)-radius) < 0.9) color = 1;
    return float4(color,1);
}
)";
}
