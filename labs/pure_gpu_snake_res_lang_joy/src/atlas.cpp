#include <windows.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
#include "labels.h"

namespace snake {
using Microsoft::WRL::ComPtr;
namespace {
struct MissingGlyph {};

void checkFont(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error("DirectWrite glyph generation failed");
}

ComPtr<IDWriteFontFace> selectFace(IDWriteFontCollection* fonts, const wchar_t* familyName, DWRITE_FONT_WEIGHT weight) {
    UINT32 index;
    BOOL found;
    checkFont(fonts->FindFamilyName(familyName, &index, &found));
    if (!found) return {};
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteFont> font;
    ComPtr<IDWriteFontFace> face;
    checkFont(fonts->GetFontFamily(index, &family));
    checkFont(family->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font));
    checkFont(font->CreateFontFace(&face));
    return face;
}

unsigned rasterize(IDWriteFactory* factory, IDWriteFontFace* face, UINT16 glyph, bool latin, BYTE* tile) {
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
    const float y = std::round(TILE_PX * 0.5f + scale * (latin ? metrics.capHeight * 0.5f : inkTop - inkHeight * 0.5f));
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
            const auto* c = coverage + (row * TILE_PX + col) * 3;
            tile[row * ATLAS_WIDTH + col] = BYTE((c[0] + c[1] + c[2] + 1) / 3);
        }
    return std::clamp(unsigned(std::lround(advance)), 1u, TILE_UNITS);
}
} // namespace

void buildAtlas(BYTE* pixels, unsigned pitch) {
    ComPtr<IDWriteFactory> factory;
    checkFont(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                  reinterpret_cast<IUnknown**>(factory.GetAddressOf())));
    ComPtr<IDWriteFontCollection> fonts;
    checkFont(factory->GetSystemFontCollection(&fonts));
    std::vector<ComPtr<IDWriteFontFace>> faces;
    const auto numbers = selectFace(fonts.Get(), L"Consolas", DWRITE_FONT_WEIGHT_BOLD);
    if (auto latin = selectFace(fonts.Get(), L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD))
        faces.push_back(latin);
    for (auto name : {L"Microsoft YaHei UI", L"Microsoft YaHei", L"DengXian",
                      L"SimSun", L"Microsoft JhengHei", L"Yu Gothic UI", L"Malgun Gothic"}) {
        auto face = selectFace(fonts.Get(), name, DWRITE_FONT_WEIGHT_NORMAL);
        if (face) faces.push_back(face);
    }
    std::vector<BYTE> atlas(ATLAS_WIDTH * ATLAS_HEIGHT);
    std::wstring glyphs;
    unsigned advances[ATLAS_COLS * 16]{};
    auto slot = [&](wchar_t ch) -> BYTE {
        auto index = glyphs.find(ch);
        if (index != std::wstring::npos) return BYTE(index);
        index = glyphs.size();
        if (index >= ATLAS_COLS * 16) throw std::runtime_error("Glyph atlas capacity exceeded");
        const UINT32 code = ch;
        auto draw = [&](IDWriteFontFace* face) {
            UINT16 glyph;
            checkFont(face->GetGlyphIndices(&code, 1, &glyph));
            if (!glyph) return false;
            auto* tile = atlas.data() + (index / ATLAS_COLS * ATLAS_WIDTH + index % ATLAS_COLS) * TILE_PX;
            advances[index] = rasterize(factory.Get(), face, glyph, ch < 128, tile);
            glyphs.push_back(ch);
            return true;
        };
        if (numbers && std::wstring_view(L"0123456789+./%").find(ch) != std::wstring_view::npos &&
            draw(numbers.Get())) return BYTE(index);
        for (auto& face : faces)
            if (draw(face.Get())) return BYTE(index);

        // A custom Windows installation may only have third-party CJK fonts.
        for (UINT32 i = 0; i < fonts->GetFontFamilyCount(); ++i) {
            ComPtr<IDWriteFontFamily> family;
            ComPtr<IDWriteFont> font;
            ComPtr<IDWriteFontFace> face;
            BOOL supported = FALSE;
            if (FAILED(fonts->GetFontFamily(i, &family)) ||
                FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                     DWRITE_FONT_STYLE_NORMAL, &font)) ||
                FAILED(font->HasCharacter(code, &supported)) || !supported ||
                FAILED(font->CreateFontFace(&face)) || !draw(face.Get())) continue;
            faces.push_back(face);
            return BYTE(index);
        }
        if (ch < 128) throw std::runtime_error("No installed font covers the English UI");
        throw MissingGlyph{};
    };
    for (unsigned i = 0; i < std::size(labels); ++i) {
        const auto& label = labels[i];
        if (label.id != i || LOOKUP_Y + i * 2 + 1 >= ASCII_ROW)
            throw std::runtime_error("Invalid localization table");
        for (unsigned lang = 0; lang < 2; ++lang) {
            auto* row = atlas.data() + (LOOKUP_Y + i * 2 + lang) * ATLAS_WIDTH;
            // Store the run width followed by a glyph ID and half-unit offset per column.
            auto layout = [&](std::wstring_view text) {
                unsigned x = 0;
                for (auto ch : text) {
                    const BYTE id = slot(ch);
                    const unsigned advance = advances[id];
                    if (2 + 2 * (x + advance) > ATLAS_WIDTH) throw std::runtime_error("Label too long");
                    for (unsigned j = 0; j < advance; ++j, ++x) {
                        row[2 + x * 2] = id;
                        row[3 + x * 2] = BYTE(TILE_UNITS - advance + 2 * j);
                    }
                }
                row[0] = BYTE(x);
                row[1] = BYTE(x >> 8);
            };
            if (!lang) layout(label.english);
            else {
                try { layout(label.chinese); }
                catch (const MissingGlyph&) {
                    std::fprintf(stderr, "Chinese label %u unavailable, using English\n", i);
                    layout(label.english);
                }
            }
        }
    }
    // Dynamic text shares glyphs with the localized labels.
    for (auto ch : std::wstring_view(L" AWSDCMPRFVHBXYx0123456789+./%"))
        atlas[ASCII_ROW * ATLAS_WIDTH + ch] = slot(ch);
    for (unsigned y = 0; y < ATLAS_HEIGHT; ++y)
        std::copy_n(atlas.data() + y * ATLAS_WIDTH, ATLAS_WIDTH, pixels + y * pitch);
    std::printf("DirectWrite atlas: %zu glyphs, %zu labels, %zu bytes\n", glyphs.size(), std::size(labels), atlas.size());
}
} // namespace snake
