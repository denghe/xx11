#pragma once

#include "pch.h"

// Grayscale TrueType glyphs replace the 16px bitmap font in the keymap UI.
xx::Shared<xx::BMFont> MakeKeymapFont();

// Add glyphs before assigning edited or loaded text to a Label/TextInput.
// Existing atlas coordinates stay stable, so other controls need no rebuild.
void EnsureKeymapFontText(xx::Shared<xx::BMFont> const& font, std::u32string_view text);
