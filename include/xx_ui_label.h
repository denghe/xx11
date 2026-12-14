#pragma once
#include "xx_node.h"
#include "xx_bmfont.h"
#include "xx_gamebase.h"

namespace xx {

	struct LabelChar {
		TextureHandle texId;
		UVRect uvRect;
		XY offset;
	};

	struct Label : Node {
		static constexpr uint32_t cTypeId{ 0x00000021 };

		List<LabelChar> chars;
		// Retain the source so a font or size change can rebuild cached glyphs.
		std::u32string text;
		// Resolve the default font on first Init; explicit fonts stay local.
		Shared<BMFont> bmf;
		float fontSize{ 32 };
		float baseScale{};	// = fontSize / bmf->fontSize;
		float colorplus{ 1.f };
		RGBA8 color{};

		Label& Init(int64_t z_, XY position_, XY anchor_ = 0, float fontSize_ = 32, RGBA8 color_ = RGBA8_White, float colorplus_ = 1, Shared<BMFont> bmf_ = {});

		Label& SetColor(RGBA8 color_);

		Label& SetFont(Shared<BMFont> bmf_);

		// Stage text for a composite control. Its Commit rebuilds glyphs before laying out the children.
		void AssignText(void const* txt_, size_t len_, size_t charLen_);

		template<typename S>
		void AssignText(S const& txt_) {
			AssignText(StrPtr(txt_), StrLen(txt_), sizeof(txt_[0]));
		}

		Label& SetText(void const* txt_, size_t len_, size_t charLen_);

		template<typename S>	// S: a string literal, UTF-8 or UTF-32 string, or string view.
		Label& SetText(S const& txt_ = {}) {
			return SetText(StrPtr(txt_), StrLen(txt_), sizeof(txt_[0]));
		}

		void Clear();	// text = ""

		void RebuildGlyphs();	// Local data only, for a pending parent layout pass.
		void Refresh();

		virtual void Draw() override;

		// For rich text labels.
		struct CalcResult {
			float width;
			size_t len;
			bool lineEnd;
		};

		// For rich text labels.
		// Return the pixel width, the number of input code units consumed, and whether the line ends.
		// C: char / char8_t / char32_t
		template<typename C>
		static CalcResult Calc(float fontSize_, float maxWidth_
			, C const* txt_, size_t txtLen_, Shared<BMFont> const& bmf_ = GameBase::instance->uiDefaults.font);

		template<typename S>
		static CalcResult Calc(float fontSize_, float maxWidth_, S&& txt_
			, Shared<BMFont> const& bmf_ = GameBase::instance->uiDefaults.font
		) {
			return Calc(fontSize_, maxWidth_, StrPtr(txt_), StrLen(txt_), bmf_);
		}
	};

}
