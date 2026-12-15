// Each sprite contributes to just one bin, indexed by its bottom-left corner.
// Pad the left and bottom by three pixels for partially clipped 4x4 sprites.
cbuffer Grid : register(b0) {
    int2 size;
    int2 offset;
    uint count;
    uint nodes;
    uint bytes;
    uint groupsX;
};
ByteAddressBuffer input : register(t0);
RWByteAddressBuffer lists : register(u0);

[numthreads(256, 1, 1)]
void Clear(uint3 id : SV_DispatchThreadID) {
    uint i = id.x + id.y * groupsX * 256;
    if (i < bytes / 16) lists.Store4(i * 16, 0);
}

// Word zero doubles as ExecuteIndirect's command count. The heads are followed
// by one count per 4x4 block of origins, then the per-instance nodes.
uint Head(uint2 p) { return (1 + p.y * (size.x + 3) + p.x) * 4; }
uint Node(uint key) { return nodes + (key - 1) * 8; }

[numthreads(256, 1, 1)]
void Bin(uint3 id : SV_DispatchThreadID) {
    uint i = id.x + id.y * groupsX * 256;
    if (i >= count) return;
    int2 p = int2(input.Load<int16_t2>(i * 8)) + offset;
    int2 cell = size / 2 + int2(p.x + 3, -p.y - 1);
    if (any(cell < 0) || any(cell >= size + 3)) return;

    // Bound both insertion and pixel traversal even if all sprites coincide.
    // Overflow switches the whole draw to hardware blending on the GPU.
    uint block = (cell.y / 4) * ((size.x + 6) / 4) + cell.x / 4;
    uint occupancy;
    lists.InterlockedAdd(Head(uint2(0, size.y + 3)) + block * 4, 1, occupancy);
    if (occupancy >= 64) {
        if (occupancy == 64) lists.InterlockedOr(0, 1);
        return;
    }

    // Earlier sprites have larger keys. Each atomic keeps the earlier of two
    // keys and pushes the loser into its successor slot. Zero terminates a list.
    // Each index has its own node, even when inserts arrive out of order.
    uint key = count - i;
    lists.Store(Node(key) + 4, input.Load(i * 8 + 4));
    uint slot = Head(cell);
    for (;;) {
        uint previous;
        lists.InterlockedMax(slot, key, previous);
        if (!previous) break;
        slot = Node(max(key, previous));
        key = min(key, previous);
    }
}

float4 Fullscreen(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, 0, 1);
}

// The UNORM render backend rounds inputs and results. Ask that same backend
// once for all byte combinations, including its shader export precision.
// 4096x2048, two source values per texel (R and G) plus the alpha result.
float4 Background(float4 pos : SV_Position) : SV_Target {
    return (uint(pos.x) & 255) / 255.0;
}
float4 Source(float4 pos : SV_Position) : SV_Target {
    uint index = uint(pos.x) + uint(pos.y) * 4096;
    uint s = (index >> 8) & 127;
    return float4(s, s + 128, 0, index >> 15) / 255.0 + float4(.00001, .00001, .00001, 0);
}

Texture2D<float4> blendTable : register(t1);
uint Over(uint src, uint dst, uint alpha) {
    uint index = (alpha << 15) | ((src & 127) << 8) | dst;
    float2 rg = blendTable.Load(int3(index & 4095, index >> 12, 0)).rg;
    return uint(round((src < 128 ? rg.x : rg.y) * 255));
}

#ifdef SIDE
float4 Resolve(float4 pos : SV_Position) : SV_Target {
    if (input.Load(0)) return 0; // Transparent background for the indirect draw.
    // Merge the SIDE x SIDE possible origins in input order. Unroll just the
    // fixed neighborhood so a pixel never needs a dynamically indexed array.
    uint2 p = uint2(pos.xy) + uint2(4 - SIDE, 0);
    uint4 keys[SIDE];
    [unroll] for (uint row = 0; row < SIDE; ++row) {
        uint addr = Head(p + uint2(0, row));
#if SIDE == 1
        keys[row] = uint4(input.Load(addr), 0, 0, 0);
#elif SIDE == 2
        keys[row] = uint4(input.Load2(addr), 0, 0);
#elif SIDE == 3
        keys[row] = uint4(input.Load3(addr), 0);
#else
        keys[row] = input.Load4(addr);
#endif
    }
    uint4 dst = 0;
    bool first = true;
    for (;;) {
        uint4 m = keys[0];
        [unroll] for (uint j = 1; j < SIDE; ++j) m = max(m, keys[j]);
        uint key = max(max(m.x, m.y), max(m.z, m.w));
        if (!key) break;
        uint2 node = input.Load2(Node(key));
        [unroll] for (uint k = 0; k < SIDE; ++k) keys[k] = select(keys[k] == key, node.xxxx, keys[k]);
        uint4 src = (node.y >> uint4(0, 8, 16, 24)) & 255;
        if (first) {
            dst = src;
            first = false;
        } else {
            dst.rgb = uint3(Over(src.r, dst.r, src.a), Over(src.g, dst.g, src.a), Over(src.b, dst.b, src.a));
            dst.a = uint(round(blendTable.Load(int3(dst.a, src.a * 8, 0)).a * 255));
        }
    }
    return dst / 255.0;
}
#endif
