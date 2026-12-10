#pragma once
#include "xx_gl.h"
#include "xx_list.h"
#include "xx_ptr.h"

namespace xx {

    // Based on parseBinaryConfigFile in cocos2d-x 3.x CCFontFNT.cpp.
    // detail: http://www.angelcode.com/products/bmfont/doc/file_format.html
    // known issue: miss kerning support

    struct BMFontChar {
        uint16_t x, y, width, height;
        int16_t xoffset, yoffset, xadvance;
        uint8_t page, chnl;
        TextureHandle texId;
    };

    struct BMFont {
        std::array<BMFontChar, 256> charArray; // ASCII cache for charMap.
        std::unordered_map<uint32_t, BMFontChar> charMap; // key: char id
        std::unordered_map<uint64_t, int> kernings;	// key: char id pair
        List<Shared<GLTexture>> texs;
        List<std::string> texFNs;
        uint8_t paddingLeft{}, paddingTop{}, paddingRight{}, paddingBottom{};
        int16_t fontSize{};
        uint16_t lineHeight{};
        std::string fullPath;	// for display

        // Load a binary .fnt file and its PNG textures.
        // return 0: success
        int32_t Init(std::string_view fn_, bool autoLoadTexture_ = true);

        // Load font data from memory and optionally load its textures.
        // Set autoLoadTexture_ to false to use textures supplied in texs.
        // return 0: success
        int32_t Init(uint8_t const* buf_, size_t len_, std::string fullPath_, bool autoLoadTexture_ = true);

        // Initialize the font and its textures from frames.
        void Init(struct Frame const* frames_, int32_t frameCount_, int32_t const* charCodes_);

        // texture index: page
        BMFontChar const* Get(char32_t charId) const;

        // Scaled horizontal advance. Missing glyphs use fontSize_.
        float GlyphWidth(char32_t charId, float fontSize_) const;

        // Sum glyph advances in UTF-32 text.
        float TextWidth(std::u32string_view text, float fontSize_) const;
    };

}
