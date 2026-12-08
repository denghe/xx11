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

		Label& Init(int32_t z_, XY position_, XY anchor_ = 0, float fontSize_ = 32, RGBA8 color_ = RGBA8_White, float colorplus_ = 1, Shared<BMFont> bmf_ = {});

		Label& SetColor(RGBA8 color_);

		Label& SetFont(Shared<BMFont> bmf_);

		Label& SetText(void const* txt_, size_t len_, size_t charLen_);

		template<typename S>	// S : literal string u8/32string [view]
		Label& SetText(S const& txt_ = {}) {
			return SetText(StrPtr(txt_), StrLen(txt_), sizeof(txt_[0]));
		}

		void Clear();	// text = ""

		void Refresh();

		virtual void Draw() override;

		// for rich label
		struct CalcResult {
			float width;
			int32_t len;
			bool lineEnd;
		};

		// for rich label
		// calc & return pixel width & used len & is line end
		// C: char / char8_t / char32_t
		template<typename C>
		static CalcResult Calc(float fontSize_, float maxWidth_
			, C const* txt_, int32_t txtLen_, Shared<BMFont> const& bmf_ = GameBase::instance->defaultSkin->font);

		template<typename S>
		static CalcResult Calc(float fontSize_, float maxWidth_, S&& txt_
			, Shared<BMFont> const& bmf_ = GameBase::instance->defaultSkin->font
		) {
			return Calc(fontSize_, maxWidth_, StrPtr(txt_), StrLen(txt_), bmf_);
		}
	};

}
