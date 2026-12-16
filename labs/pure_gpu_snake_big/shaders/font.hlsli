// A tiny 5x7 font. Each decimal number encodes one row, leftmost pixel in
// bit 4. For example 14 = 01110. Two uints store all seven rows of a glyph.
#define GLYPH(a,b,c,d,e,f,g) uint2((a)|(b)<<5|(c)<<10|(d)<<15, (e)|(f)<<5|(g)<<10)
static const uint2 glyphs[] = {
    GLYPH(14,17,19,21,25,17,14), // 0
    GLYPH(4,12,4,4,4,4,14),
    GLYPH(14,17,1,2,4,8,31),
    GLYPH(30,1,1,14,1,1,30),
    GLYPH(2,6,10,18,31,2,2),
    GLYPH(31,16,16,30,1,1,30),
    GLYPH(14,16,16,30,17,17,14),
    GLYPH(31,1,2,4,8,8,8),
    GLYPH(14,17,17,14,17,17,14),
    GLYPH(14,17,17,15,1,1,14),
    GLYPH(14,17,17,31,17,17,17), // A
    GLYPH(30,17,17,30,17,17,30),
    GLYPH(15,16,16,16,16,16,15),
    GLYPH(30,17,17,17,17,17,30),
    GLYPH(31,16,16,30,16,16,31),
    GLYPH(31,16,16,30,16,16,16),
    GLYPH(15,16,16,23,17,17,15),
    GLYPH(17,17,17,31,17,17,17),
    GLYPH(14,4,4,4,4,4,14),
    GLYPH(7,2,2,2,2,18,12),
    GLYPH(17,18,20,24,20,18,17),
    GLYPH(16,16,16,16,16,16,31),
    GLYPH(17,27,21,21,17,17,17),
    GLYPH(17,25,25,21,19,19,17),
    GLYPH(14,17,17,17,17,17,14),
    GLYPH(30,17,17,30,16,16,16),
    GLYPH(14,17,17,17,21,18,13),
    GLYPH(30,17,17,30,20,18,17),
    GLYPH(15,16,16,14,1,1,30),
    GLYPH(31,4,4,4,4,4,4),
    GLYPH(17,17,17,17,17,17,14),
    GLYPH(17,17,17,17,17,10,4),
    GLYPH(17,17,17,21,21,27,17),
    GLYPH(17,17,10,4,10,17,17),
    GLYPH(17,17,10,4,4,4,4),
    GLYPH(31,1,2,4,8,16,31) // Z
};
#undef GLYPH

bool Glyph(uint ascii, uint2 p) {
    if (ascii == 32 || p.x == 5) return false;
    if (ascii == '.') return p.x == 2 && p.y >= 5;
    if (ascii == '%' && ((p.x < 2 && p.y < 2) || (p.x > 2 && p.y > 4))) return true;
    if (ascii == '/' || ascii == '%') return p.x == 4 - (p.y * 4 + 3) / 6;
    // ASCII digits start at 48 and uppercase letters at 65.
    uint2 bits = glyphs[ascii < 65 ? ascii - 48 : ascii - 65 + 10];
    uint rows = p.y < 4 ? bits.x : bits.y;
    return (rows >> (5 * (p.y % 4) + 4 - p.x)) & 1;
}

// HLSL 2021 deduces N at compile time. A pixel needs only one glyph lookup,
// independent of label length. The sixth column is a one-pixel gap.
template<int N>
bool Text(float2 p, float scale, const uint letters[N]) {
    p /= scale;
    if (any(p < 0) || p.x >= N * 6 || p.y >= 7) return false;
    uint2 pixel = uint2(p);
    return Glyph(letters[pixel.x / 6], uint2(pixel.x % 6, pixel.y));
}

// Fixed-size helper for a runtime-formatted speed readout.
bool Text6(float2 p, float scale, uint letters[6]) {
    p /= scale;
    if (any(p < 0) || p.x >= 36 || p.y >= 7) return false;
    uint2 pixel = uint2(p);
    return Glyph(letters[pixel.x / 6], uint2(pixel.x % 6, pixel.y));
}

bool Number(float2 p, uint value) {
    p /= 4;
    if (any(p < 0) || p.x >= 18 || p.y >= 7) return false;
    uint2 pixel = uint2(p);
    uint divisor = pixel.x < 6 ? 100 : (pixel.x < 12 ? 10 : 1);
    return Glyph(48 + (value / divisor) % 10, uint2(pixel.x % 6, pixel.y));
}
