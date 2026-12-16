// ASCII cells are 6 by 8 pixels, including the spacing column and row.
Texture2D<float4> font : register(t6);

bool Glyph(uint ascii, uint2 p) {
    uint2 origin = uint2(ascii % 16, ascii / 16) * uint2(6, 8);
    return font.Load(int3(origin + p, 0)).r > 0.5;
}

template<int N>
bool Text(float2 p, float scale, const uint letters[N]) {
    p /= scale;
    if (any(p < 0) || p.x >= N * 6 || p.y >= 7) return false;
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
