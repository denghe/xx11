#pragma once

#include "pch.h"

struct KeymapEntry {
    std::string id;
    std::u32string text;
    XY textPos{};
    XY anchor{ 0.5f };
    float fontSize{ 22 };
    xx::RGBA8 color{ 235, 242, 246, 255 };
    bool hasLine{};
    // Controller attachment, two bends, and text attachment: three segments.
    std::array<XY, 4> points{};
};

struct KeymapLayout {
    std::vector<KeymapEntry> entries;
};

KeymapLayout MakeDefaultKeymapLayout();
KeymapLayout& GetKeymapLayout();
std::filesystem::path KeymapLayoutPath();
bool LoadKeymapLayout();
bool SaveKeymapLayout();

constexpr float KeymapMinimumFontSize = 22.f;
std::vector<std::u32string> GetKeymapTextLines(KeymapEntry const& entry);
float GetKeymapTextLineHeight(KeymapEntry const& entry);
XY GetKeymapTextSize(KeymapEntry const& entry);
// Refresh the endpoint after editing text or moving a bend.
void AttachKeymapConnector(KeymapEntry& entry);
void MoveKeymapText(KeymapEntry& entry, XY delta);

// Draws the shared controller, panel and all three-segment connectors.
// The editor calls this before drawing its labels and drag handles.
void DrawKeymapDecorations(bool showNodes = false);
