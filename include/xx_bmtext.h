#pragma once
#include "xx_bmfont.h"

namespace xx {

	struct BMTextChar {
		TextureHandle texId;
		UVRect uvRect;
		XY offset;
	};

	// Standalone single-line bitmap text. Set the font explicitly before laying out text.
	struct BMText {
		Shared<BMFont> bmf;
		float fontSize{ 32.f };
		std::u32string text;

		// Draw-time inputs. The anchor is relative to the layout box, from its bottom left.
		XY pos{};
		XY scale{ 1.f };
		XY anchor{ 0.5f };
		float radians{};
		float colorplus{ 1.f };
		RGBA8 color{ RGBA8_White };

		// Local layout. size uses advances and line height. Bounds enclose the glyph quads.
		XY size{}, glyphMin{}, glyphMax{};
		float baseScale{};
		List<BMTextChar> chars;

		// Stage UTF-8 or UTF-32 input without rebuilding the layout.
		void AssignText(void const* txt_, size_t len_, size_t charLen_);
		template<typename S>
		void AssignText(S const& txt_) {
			AssignText(StrPtr(txt_), StrLen(txt_), sizeof(txt_[0]));
		}

		template<typename S>
		BMText& SetText(S const& txt_) {
			AssignText(txt_);
			Update();
			return *this;
		}

		BMText& SetFont(Shared<BMFont> bmf_);
		BMText& SetFontSize(float fontSize_);
		BMText& SetColor(RGBA8 color_) { color = color_; return *this; }
		BMText& SetColorplus(float colorplus_) { colorplus = colorplus_; return *this; }
		void Clear();

		// Call after AssignText or direct changes to text, bmf or fontSize.
		void Update();
		void Draw(float alpha_ = 1.f) const;

		struct CalcResult {
			float width;
			size_t len;      // Consumed UTF-8 bytes or UTF-32 code units, including a final newline.
			bool lineEnd;    // Newline or width limit reached.
		};

		// Measure one line. Non-positive maxWidth means unlimited. Invalid UTF-8 ends the input.
		template<typename C>
		static CalcResult Calc(float fontSize_, float maxWidth_, C const* txt_, size_t len_, BMFont const& bmf_);

		template<typename S>
		static CalcResult Calc(float fontSize_, float maxWidth_, S const& txt_, BMFont const& bmf_) {
			return Calc(fontSize_, maxWidth_, StrPtr(txt_), StrLen(txt_), bmf_);
		}
	};

}
