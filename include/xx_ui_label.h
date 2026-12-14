#pragma once
#include "xx_node.h"
#include "xx_bmtext.h"
#include "xx_gamebase.h"

namespace xx {

	struct Label : Node {
		static constexpr uint32_t cTypeId{ 0x00000021 };

		// Refresh after editing txt.text, txt.fontSize or txt.bmf directly.
		BMText txt;

		Label& Init(int64_t z_, XY position_, XY anchor_ = 0, float fontSize_ = 32, RGBA8 color_ = RGBA8_White, float colorplus_ = 1, Shared<BMFont> bmf_ = {});

		Label& SetColor(RGBA8 color_) { txt.color = color_; return *this; }
		Label& SetFont(Shared<BMFont> bmf_);
		Label& SetFontSize(float fontSize_);

		// Stage text for a composite control. Its Commit rebuilds glyphs before laying out the children.
		void AssignText(void const* txt_, size_t len_, size_t charLen_) {
			txt.AssignText(txt_, len_, charLen_);
		}

		template<typename S>
		void AssignText(S const& txt_) {
			txt.AssignText(txt_);
		}

		Label& SetText(void const* txt_, size_t len_, size_t charLen_);

		template<typename S>	// S: a string literal, UTF-8 or UTF-32 string, or string view.
		Label& SetText(S const& txt_) {
			return SetText(StrPtr(txt_), StrLen(txt_), sizeof(txt_[0]));
		}

		void Clear();

		void RebuildGlyphs();	// Local data only, for a pending parent layout pass.
		void Refresh();

		virtual void TransUpdate() override;
		virtual void Draw() override;

		// Retain the UI default font for callers without an explicit font.
		using CalcResult = BMText::CalcResult;
		template<typename C>
		static CalcResult Calc(float fontSize_, float maxWidth_
			, C const* txt_, size_t txtLen_, Shared<BMFont> const& bmf_ = GameBase::instance->uiDefaults.font) {
			if (!txtLen_) return {};
			assert(bmf_);
			return BMText::Calc(fontSize_, maxWidth_, txt_, txtLen_, *bmf_);
		}

		template<typename S>
		static CalcResult Calc(float fontSize_, float maxWidth_, S&& txt_
			, Shared<BMFont> const& bmf_ = GameBase::instance->uiDefaults.font
		) {
			return Calc(fontSize_, maxWidth_, StrPtr(txt_), StrLen(txt_), bmf_);
		}
	};

}
