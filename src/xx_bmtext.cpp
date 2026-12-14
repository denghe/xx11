#include "xx_bmtext.h"
#include "xx_gamebase.h"

namespace xx {

	BMText& BMText::SetFont(Shared<BMFont> bmf_) {
		assert(bmf_);
		bmf = std::move(bmf_);
		Update();
		return *this;
	}

	BMText& BMText::SetFontSize(float fontSize_) {
		assert(fontSize_ > 0);
		fontSize = fontSize_;
		Update();
		return *this;
	}

	void BMText::Clear() {
		text.clear();
		Update();
	}

	void BMText::AssignText(void const* txt_, size_t len_, size_t charLen_) {
		if (!len_) text.clear();
		else if (charLen_ == 1) {
			text.clear();
			StringU8ToU32(text, { static_cast<char const*>(txt_), len_ });
		} else if (charLen_ == sizeof(char32_t)) {
			text.assign(static_cast<char32_t const*>(txt_), len_);
		} else {
			assert(false);
		}
	}

	void BMText::Update() {
		chars.Clear();
		size = glyphMin = glyphMax = {};
		baseScale = bmf && bmf->fontSize > 0 ? fontSize / bmf->fontSize : 0.f;
		if (text.empty()) return;
		assert(bmf && bmf->fontSize > 0);
		if (!bmf || bmf->fontSize <= 0) return;

		chars.Reserve((int32_t)text.size());
		float x{};
		for (auto ch : text) {
			if (ch == '\r' || ch == '\n') continue;
			auto g = bmf->Get(ch);
			if (!g) {
				x += fontSize;
				continue;
			}
			auto& c = chars.Emplace();
			c.texId = g->texId;
			c.uvRect = { g->x, g->y, g->width, g->height };
			c.offset = { x + g->xoffset * baseScale, -g->yoffset * baseScale };
			auto topRight = c.offset + XY{ g->width, g->height } * baseScale;
			if (chars.len == 1) {
				glyphMin = c.offset;
				glyphMax = topRight;
			} else {
				glyphMin.x = std::min(glyphMin.x, c.offset.x);
				glyphMin.y = std::min(glyphMin.y, c.offset.y);
				glyphMax.x = std::max(glyphMax.x, topRight.x);
				glyphMax.y = std::max(glyphMax.y, topRight.y);
			}
			x += g->xadvance * baseScale;
		}
		size = { std::max(0.f, x), bmf->lineHeight * baseScale };
	}

	void BMText::Draw(float alpha_) const {
		if (chars.Empty()) return;
		auto& q = GameBase::instance->Quad();
		auto tint = color;
		tint.a = (uint8_t)(color.a * std::clamp(alpha_, 0.f, 1.f));
		auto s = scale * baseScale;
		auto origin = anchor * size;
		if (!radians) {
			auto p = pos - origin * scale;
			for (auto const& c : chars) {
				q.Draw(c.texId, c.uvRect, p + c.offset * scale, 0, s, 0, colorplus, tint);
			}
			return;
		}
		auto cs = std::cos(radians), sn = std::sin(radians);
		for (auto const& c : chars) {
			auto d = (c.offset - origin) * scale;
			auto p = pos + XY{ d.x * cs - d.y * sn, d.x * sn + d.y * cs };
			q.Draw(c.texId, c.uvRect, p, 0, s, radians, colorplus, tint);
		}
	}

	template<typename C>
	BMText::CalcResult BMText::Calc(float fontSize_, float maxWidth_, C const* txt_, size_t len_, BMFont const& bmf_) {
		assert(bmf_.fontSize > 0);
		auto scale = fontSize_ / bmf_.fontSize;
		float x{};
		size_t i{};
		while (i < len_) {
			char32_t ch;
			size_t count = 1;
			if constexpr (sizeof(C) == 1) {
				count = ReadUtf8Char({ reinterpret_cast<char const*>(txt_ + i), len_ - i }, ch);
				if (!count) break;
			} else {
				ch = txt_[i];
			}
			if (ch == '\n') return { x, i + count, true };
			if (ch != '\r') {
				auto g = bmf_.Get(ch);
				auto advance = g ? g->xadvance * scale : fontSize_;
				if (maxWidth_ > 0 && x + advance > maxWidth_) return { x, i, true };
				x += advance;
			}
			i += count;
		}
		return { x, i, false };
	}

	template BMText::CalcResult BMText::Calc<char>(float, float, char const*, size_t, BMFont const&);
	template BMText::CalcResult BMText::Calc<char8_t>(float, float, char8_t const*, size_t, BMFont const&);
	template BMText::CalcResult BMText::Calc<char32_t>(float, float, char32_t const*, size_t, BMFont const&);
}
