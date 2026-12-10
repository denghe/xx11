#include "xx_s9b.h"
#include "xx_gamebase.h"

namespace xx {

	void S9B::Update() {
		// Always refresh the body, including when the optional border is empty.
		S9::Update();
		borderCacheValid = false;
		auto const& rect = borderFrame.uvRect;
		if (!cacheValid || !borderFrame.tex || !rect.w || !rect.h) return;

		// Locate the same stretch region in the surrounding border artwork.
		// An odd extra source pixel belongs to the right/bottom side.
		auto paddingX = (int32_t)rect.w - frame.uvRect.w;
		auto paddingY = (int32_t)rect.h - frame.uvRect.h;
		if (paddingX < 0 || paddingY < 0) return;
		XY paddingLeftTop{ (float)(paddingX / 2), (float)(paddingY / 2) };
		XY paddingRightBottom{ paddingX - paddingLeftTop.x, paddingY - paddingLeftTop.y };
		float srcW[3] = { center.x + paddingLeftTop.x, (float)center.w, 0.f };
		float srcH[3] = { center.y + paddingLeftTop.y, (float)center.h, 0.f };
		srcW[2] = rect.w - srcW[0] - srcW[1];
		srcH[2] = rect.h - srcH[0] - srcH[1];

		auto width = size.x == 0.f ? (float)frame.uvRect.w : size.x;
		auto height = size.y == 0.f ? (float)frame.uvRect.h : size.y;
		auto fixedWidth = (float)(frame.uvRect.w - center.w);
		auto fixedHeight = (float)(frame.uvRect.h - center.h);
		XY borderScale{
			fixedWidth > 0.f ? std::min(texScale.x, width / fixedWidth) : texScale.x,
			fixedHeight > 0.f ? std::min(texScale.y, height / fixedHeight) : texScale.y
		};
		auto extentLeftTop = paddingLeftTop * borderScale;
		auto extentRightBottom = paddingRightBottom * borderScale;

		float srcX[3] = { (float)rect.x, rect.x + srcW[0], rect.x + srcW[0] + srcW[1] };
		float srcY[3] = { (float)rect.y, rect.y + srcH[0], rect.y + srcH[0] + srcH[1] };
		auto cs = std::cos(radians);
		auto sn = std::sin(radians);
		for (int32_t row = 0; row < 3; ++row) {
			for (int32_t col = 0; col < 3; ++col) {
				auto& q = cachedBorderQuads[row * 3 + col];
				q = cachedQuads[row * 3 + col];
				// Expand only outer edges of the cached body cells. Their shared
				// stretch boundaries retain the body's exact transformed positions.
				XY extent{ col == 0 ? extentLeftTop.x : col == 2 ? extentRightBottom.x : 0.f,
					row == 0 ? extentLeftTop.y : row == 2 ? extentRightBottom.y : 0.f };
				XY offset{ col == 0 ? -extent.x * scale.x : 0.f,
					row == 2 ? -extent.y * scale.y : 0.f };
				q.pos += XY{ offset.x * cs - offset.y * sn, offset.x * sn + offset.y * cs };
				q.scale = {
					srcW[col] ? (q.texRect.w * q.scale.x + extent.x * scale.x) / srcW[col] : 0.f,
					srcH[row] ? (q.texRect.h * q.scale.y + extent.y * scale.y) / srcH[row] : 0.f
				};
				q.texRect = { (uint16_t)srcX[col], (uint16_t)srcY[row],
					(uint16_t)srcW[col], (uint16_t)srcH[row] };
				q.color = borderColor;
			}
		}
		borderCacheValid = true;
	}

	void S9B::Draw() const {
		if (cacheValid && borderCacheValid && borderFrame.tex) {
			auto qs = GameBase::instance->Quad().Alloc(*borderFrame.tex, (int32_t)cachedBorderQuads.size());
			std::copy(cachedBorderQuads.begin(), cachedBorderQuads.end(), qs);
		}
		S9::Draw();
	}

	S9B& S9B::SetColorplus(float colorplus_) {
		S9::SetColorplus(colorplus_);
		for (auto& q : cachedBorderQuads) q.colorplus = colorplus_;
		return *this;
	}

	S9B& S9B::SetColor(RGBA8 color_) {
		S9::SetColor(color_);
		return *this;
	}

	S9B& S9B::SetBorderColor(RGBA8 color_) {
		borderColor = color_;
		for (auto& q : cachedBorderQuads) q.color = color_;
		return *this;
	}

}
