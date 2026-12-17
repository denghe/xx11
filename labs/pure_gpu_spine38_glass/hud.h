#pragma once
#include <dwrite.h>

// DirectWrite coverage tiles follow pure_gpu_snake_res_lang_joy/src/atlas.cpp.
namespace meadow {
constexpr U GLYPH_SCALE = 2, TILE_UNITS = 40, TILE_PX = 80, ATLAS_WIDTH = 16 * TILE_PX;
void checkFont(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("DirectWrite glyph generation failed");
}

ComPtr<IDWriteFontFace> selectFace(IDWriteFontCollection *fonts, const wchar_t *familyName,
                                   DWRITE_FONT_WEIGHT weight) {
    UINT32 index;
    BOOL found;
    checkFont(fonts->FindFamilyName(familyName, &index, &found));
    if (!found)
        return {};
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteFont> font;
    ComPtr<IDWriteFontFace> face;
    checkFont(fonts->GetFontFamily(index, &family));
    checkFont(
        family->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font));
    checkFont(font->CreateFontFace(&face));
    return face;
}

unsigned rasterize(IDWriteFactory *factory, IDWriteFontFace *face, UINT16 glyph, bool latin, BYTE *tile) {
    DWRITE_FONT_METRICS metrics;
    face->GetMetrics(&metrics);
    DWRITE_GLYPH_METRICS bounds;
    checkFont(face->GetDesignGlyphMetrics(&glyph, 1, &bounds));
    constexpr float em = 32 * GLYPH_SCALE;
    const float scale = em / metrics.designUnitsPerEm;
    const float x = (TILE_PX - bounds.advanceWidth * scale) / 2;
    const float advance = bounds.advanceWidth * scale / GLYPH_SCALE;
    // Center ideographs by their ink bounds. Keep a shared baseline for Latin runs.
    const float inkTop = float(bounds.verticalOriginY - bounds.topSideBearing);
    const float inkHeight = float(bounds.advanceHeight) - bounds.topSideBearing - bounds.bottomSideBearing;
    const float y =
        std::round(TILE_PX * 0.5f + scale * (latin ? metrics.capHeight * 0.5f : inkTop - inkHeight * 0.5f));
    DWRITE_GLYPH_RUN run{face, em, 1, &glyph, nullptr, nullptr, FALSE, 0};
    ComPtr<IDWriteGlyphRunAnalysis> analysis;
    checkFont(factory->CreateGlyphRunAnalysis(&run, 1, nullptr, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
                                              DWRITE_MEASURING_MODE_NATURAL, x, y, &analysis));
    RECT area{0, 0, TILE_PX, TILE_PX};
    BYTE coverage[TILE_PX * TILE_PX * 3]{};
    checkFont(analysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &area, coverage, sizeof coverage));
    // Collapse subpixel coverage to grayscale before scaling or tinting.
    for (unsigned row = 0; row < TILE_PX; ++row)
        for (unsigned col = 0; col < TILE_PX; ++col) {
            const auto *c = coverage + (row * TILE_PX + col) * 3;
            tile[row * ATLAS_WIDTH + col] = BYTE((c[0] + c[1] + c[2] + 1) / 3);
        }
    return std::clamp(unsigned(std::lround(advance)), 1u, TILE_UNITS);
}

struct Quad {
    float x, y, w, h;
    U rgb, glyph;
    float radius, opacity;
};
struct Hud {
    std::wstring glyphs = L" ";
    U advances[256]{};
    bool chinese = false;
    std::vector<Quad> items;
    std::vector<BYTE> build() {
        ComPtr<IDWriteFactory> factory;
        checkFont(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown **>(factory.GetAddressOf())));
        ComPtr<IDWriteFontCollection> fonts;
        checkFont(factory->GetSystemFontCollection(&fonts));
        auto latin = selectFace(fonts.Get(), L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD);
        auto face = selectFace(fonts.Get(), L"Microsoft YaHei UI", DWRITE_FONT_WEIGHT_BOLD);
        if (!face)
            face = selectFace(fonts.Get(), L"Microsoft YaHei", DWRITE_FONT_WEIGHT_NORMAL);
        chinese = bool(face);
        require(latin != nullptr, "Segoe UI unavailable");
        std::vector<BYTE> pixels(ATLAS_WIDTH * ATLAS_WIDTH);
        advances[0] = 10;
        auto add = [&](wchar_t ch) {
            if (glyphs.find(ch) != std::wstring::npos)
                return;
            auto f = ch < 256 ? latin.Get() : face.Get();
            UINT32 cp = ch;
            UINT16 glyph;
            checkFont(f->GetGlyphIndices(&cp, 1, &glyph));
            require(glyph != 0 && glyphs.size() < 256, "Unknown HUD glyph");
            U id = U(glyphs.size());
            glyphs += ch;
            advances[id] = rasterize(factory.Get(), f, glyph, ch < 256,
                                     pixels.data() + (id / 16 * ATLAS_WIDTH + id % 16) * TILE_PX);
        };
        for (wchar_t ch = 33; ch < 127; ch++)
            add(ch);
        add(183);
        if (chinese)
            for (auto ch : std::wstring_view(L"丛停入全出动单叶地复夏嫩密度恢摆摇放日暂株根格滚生甸画种穗空类纯"
                                             L"细继续缩花芽草菊菜认轮进退速部阔雏骨骼麦默"))
                add(ch);
        return pixels;
    }
    void box(float x, float y, float w, float h, U color, float radius, float opacity = 1) {
        items.push_back({x, y, w, h, color, 0, radius, opacity});
    }
    void text(float x, float cy, float size, std::wstring_view value, U rgb = 0xf1fae5, bool center = false) {
        float k = size / 32, edge = TILE_UNITS * k;
        auto index = [&](wchar_t ch) {
            auto i = glyphs.find(ch);
            require(i != std::wstring::npos, "Missing glyph");
            return U(i);
        };
        if (center)
            for (auto ch : value)
                x -= advances[index(ch)] * k * .5f;
        for (auto ch : value) {
            U id = index(ch);
            float w = advances[id] * k;
            if (id)
                items.push_back({x + (w - edge) * .5f, cy - edge * .5f, edge, edge, rgb, id, 0, 1});
            x += w;
        }
    }
};
} // namespace meadow
