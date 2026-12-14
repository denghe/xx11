#pragma once
#include "xx_ui_label.h"

namespace xx {

	Label& Label::Init(int64_t z_, XY position_, XY anchor_, float fontSize_, RGBA8 color_, float colorplus_, Shared<BMFont> bmf_) {
		assert(typeId == cTypeId);
		if (!bmf_) bmf_ = bmf ? bmf : GameBase::instance->uiDefaults.font;
		assert(bmf_);
		bmf = std::move(bmf_);
		z = z_;
		position = position_;
		anchor = anchor_;
		color = color_;
		colorplus = colorplus_;
		fontSize = fontSize_;
		Refresh();
		return *this;
	}

	Label& Label::SetColor(RGBA8 color_) {
		color = color_;
		return *this;
	}

	Label& Label::SetFont(Shared<BMFont> bmf_) {
		assert(bmf_);
		bmf = std::move(bmf_);
		Refresh();
		return *this;
	}

	void Label::Clear() {
		text.clear();
		chars.Clear();
		size = {};
	}

	void Label::AssignText(void const* txt_, size_t len_, size_t charLen_) {
		if (!len_) text.clear();
		else if (charLen_ == 1) {	// char, char8_t
			text.assign((char*)txt_, (char*)txt_ + len_);
		} else if (charLen_ == 4) {	// char32_t
			text.assign((char32_t*)txt_, (char32_t*)txt_ + len_);
		} else {
			assert(false);
		}
	}

	Label& Label::SetText(void const* txt_, size_t len_, size_t charLen_) {
		AssignText(txt_, len_, charLen_);
		Refresh();
		return *this;
	}

	void Label::Refresh() {
		RebuildGlyphs();
		FillTrans();
	}

	void Label::RebuildGlyphs() {
		if (bmf) baseScale = fontSize / bmf->fontSize;
		chars.Clear();
		if (text.empty()) {
			size = {};
			return;
		}
		assert(bmf);
		float px{}, py{}, maxpx{}, lineHeight = bmf->lineHeight * baseScale
			, fontDefaultWidth = bmf->fontSize * baseScale;
		for (auto t : text) {
			if (t == '\r' || t == '\n') continue;
			if (auto r = bmf->Get(t); r) {
				auto cw = r->xadvance * baseScale;
				auto& c = chars.Emplace();
				c.offset.x = px + r->xoffset * baseScale;
				c.offset.y = py - r->yoffset * baseScale;
				c.uvRect.x = r->x;
				c.uvRect.y = r->y;
				c.uvRect.w = r->width;
				c.uvRect.h = r->height;
				c.texId = r->texId;

				px += cw;
			}
			else {
				px += fontDefaultWidth;
			}
		}
		size = { std::max(px, maxpx), -py + lineHeight };
	}

	void Label::Draw() {
		if (chars.Empty()) return;
		auto& q = GameBase::instance->Quad();
		RGBA8 c = { color.r, color.g, color.b, (uint8_t)(color.a * alpha) };
		auto s = worldScale * baseScale;
		for (auto& f : chars) {
			q.Draw(f.texId, f.uvRect, worldMinXY + f.offset * worldScale, 0, s, 0, colorplus, c);
		}
	}



	template<typename C>
	Label::CalcResult Label::Calc(float fontSize_, float maxWidth_
		, C const* txt_, size_t txtLen_, Shared<BMFont> const& bmf_) {
		assert(txtLen_ > 0);
		auto baseScale = fontSize_ / bmf_->fontSize;
		float px{};
		size_t i{};
		for (; i < txtLen_; ++i) {
			auto t = txt_[i];
			if (t == '\r') continue;
			else if (t == '\n') {
				return { px, i + 1, true };
			}
			auto r = bmf_->Get(t);
			float cw;
			if (r) cw = r->xadvance * baseScale;
			else cw = fontSize_;
			if (maxWidth_ > 0 && px + cw > maxWidth_) {
				return { px, i, true };
			}
			px += cw;
		}
		return { px, i, false };
	}

	template Label::CalcResult Label::Calc<char>(float, float, char const*, size_t, Shared<BMFont> const&);
	template Label::CalcResult Label::Calc<char8_t>(float, float, char8_t const*, size_t, Shared<BMFont> const&);
	template Label::CalcResult Label::Calc<char32_t>(float, float, char32_t const*, size_t, Shared<BMFont> const&);
}
