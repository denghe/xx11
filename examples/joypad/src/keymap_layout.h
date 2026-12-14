#pragma once

#include "pch.h"

namespace keymapColors {
    using namespace xx::literals;
    inline constexpr auto textPrimary = 0xEBF2F6_rgb;
    inline constexpr auto textSecondary = 0xAEC0CC_rgb;
    inline constexpr auto accent = 0x71DEC4_rgb;
    inline constexpr auto panel = 0x192735_rgb;
}

struct KeymapEntry {
    std::string id;
    std::u32string text;
    XY textPos{};
    XY anchor{ 0.5f };
    float fontSize{ 22 };
    xx::RGBA8 color = keymapColors::textPrimary;
    bool hasLine{};
    // Controller attachment, one bend, and text attachment: two segments.
    std::array<XY, 3> points{};

    bool HasText() const {
        return text.find_first_not_of(U" \t\r\n\f\v") != std::u32string::npos;
    }

    bool HasVisibleLine() const {
        return hasLine && HasText();
    }
};

struct KeymapLayout {
    std::vector<KeymapEntry> entries;
    float lineWidth{ 5.f };
    // Keep straight RGBA for the picker and layout file. Premultiply only when drawing.
    xx::RGBA8 lineColor = keymapColors::accent;
};

KeymapLayout MakeDefaultKeymapLayout();
KeymapLayout& GetKeymapLayout();
std::filesystem::path KeymapLayoutPath();
bool LoadKeymapLayout();
bool SaveKeymapLayout();

constexpr float KeymapMinimumFontSize = 22.f;
constexpr float KeymapMinimumLineWidth = 1.f;
constexpr float KeymapMaximumLineWidth = 12.f;
std::vector<std::u32string> GetKeymapTextLines(KeymapEntry const& entry);
float GetKeymapTextLineHeight(KeymapEntry const& entry);
XY GetKeymapTextSize(KeymapEntry const& entry);
// Refresh the endpoint after editing text or moving a bend.
void AttachKeymapConnector(KeymapEntry& entry);
void MoveKeymapText(KeymapEntry& entry, XY delta);

// Draws the shared controller, panel and all two-segment connectors.
// The editor calls this before drawing its labels and drag handles.
void DrawKeymapDecorations(bool showNodes = false);
