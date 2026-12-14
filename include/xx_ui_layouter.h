#pragma once
#include "xx_node.h"
#include "xx_ui_image.h"
#include "xx_ui_label.h"

namespace xx {

	struct Layouter {
		Shared<Node> target;
		Shared<BMFont> bmf;								// default font for Text; set explicitly
		XY xy{};											// content cursor

		float width{};										// total

		float lineHeight{};									// Current line height.
		int32_t lineItemsCount{};							//
		HAligns halign{ HAligns::Left };					//

		float defaultLineHeight{};							// defaults
		float leftMargin{};									//

		// step 1
		Layouter& InitBegin(Shared<Node> target_, int64_t z_, XY position_, XY anchor_, float width_);
		// Step 2: Append content.
		// step 3
		Layouter& InitEnd();

		Layouter& SetFont(Shared<BMFont> bmf_);
		Layouter& EndLine(bool changeY_ = true, float newX_ = 0, float newLineHeight_ = 0, int32_t skip_ = 0);
		Layouter& EndLine(HAligns tmpHAlign_, bool changeY = true, float newX_ = 0);
		Layouter& HAlign(HAligns halign_ = HAligns::Left);
		Layouter& LineSpace(float h_);
		Layouter& LineHeight(float h_ = 0.f);
		Layouter& Offset(XY p_);
		Layouter& LeftMargin(float v_);
		Layouter& DefaultLineHeight(float v_);

		// o: Make<????>().Init(L.z, L.xy, {0,1}, ..... )
		template<typename T> requires std::derived_from<T, Node>
		T& Append(T& o, VAligns valign_ = VAligns::Center) {
			assert(o.size.x <= width);
			auto lineHeight_ = std::max(defaultLineHeight, o.size.y);
			if (width - xy.x < o.size.x + leftMargin) {
				EndLine(true, 0, lineHeight_, 1);
			}
			else {
				xy.x += leftMargin;
			}
			lineHeight = std::max(lineHeight, lineHeight_);
			o.position = xy;
			o.anchor = { 0, 1 };
			o.valign = valign_;
			xy.x += o.size.x;
			++lineItemsCount;
			return o;
		}

		// Append labels with automatic text wrapping.
		// Character mode: children.len is the starting index.
		template<typename T = Label, bool charMode = false, typename S>
		Layouter& Text(S const& txt_
			, float fontSize_
			, float lineHeight_ = 0
			, RGBA8 color_ = RGBA8_White
			, float colorplus_ = 1
			, VAligns valign_ = VAligns::Center
			, float newX_ = 0
			, Shared<BMFont> bmf_ = {}
		) {
			if (lineHeight_ == 0) lineHeight_ = fontSize_;
			auto txt = StrPtr(txt_);
			auto len = StrLen(txt_);
			if (!len) return *this;
			if (!bmf_) bmf_ = bmf;
			assert(bmf_);
			assert(width > 0);
			auto textLineHeight = std::max({ defaultLineHeight, lineHeight_, bmf_->lineHeight * fontSize_ / bmf_->fontSize });
			while (len > 0) {
				// Calc treats a non-positive width as unlimited.
				auto widthLimit = std::max(std::numeric_limits<float>::min(), width - xy.x);
				// Both character mode and oversized glyphs must consume a whole code point.
				size_t firstLen = 1;
				if constexpr (sizeof(txt[0]) == 1) {
					char32_t first;
					firstLen = ReadUtf8Char({ reinterpret_cast<char const*>(txt), len }, first);
					if (!firstLen) break;
				}
				auto r = T::Calc(fontSize_, widthLimit, txt, charMode ? firstLen : len, bmf_);
				if (r.len == 0) {
					if (lineItemsCount > 0) {
						EndLine(true, newX_);
						continue;
					}
					r = T::Calc(fontSize_, 0, txt, firstLen, bmf_);
				}
				lineHeight = std::max(lineHeight, textLineHeight);
				if (r.width > 0) {
					auto& L = target->Make<T>()->Init(target->z, xy, { 0, 1 }, fontSize_, color_, colorplus_, bmf_).SetText(txt, r.len, sizeof(txt[0]));
					assert(L.size.x == r.width);
					L.valign = valign_;
					lineHeight = std::max(lineHeight, L.size.y);
					// Treat an oversized glyph as occupying the full remaining line.
					xy.x = std::min(width, xy.x + r.width);
					++lineItemsCount;
				}
				if (r.lineEnd) {
					EndLine(true, newX_);
				}
				len -= r.len;
				txt += r.len;
			}
			return *this;
		}

		// append Image
		Layouter& Image(Frame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
			, ImageRadians radians_ = ImageRadians::Zero
			, RGBA8 color_ = RGBA8_White
			, float colorplus_ = 1
			, VAligns valign_ = VAligns::Center);

		// ...
	};

}
