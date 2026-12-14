#include "xx_s9b.h"
#include "xx_gamebase.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

// Link-only tripwires: geometry tests must never access a graphics device.
namespace xx {
Shader_QuadData* Shader_Quad::Alloc(TextureHandle, int32_t) {
	throw std::runtime_error("geometry test unexpectedly attempted drawing");
}
void GameBase::ShaderEnd() {
	throw std::runtime_error("geometry test unexpectedly changed the active shader");
}
}

namespace {

void Check(bool condition, char const* message) {
	if (!condition) throw std::runtime_error(message);
}

void Near(float actual, float expected, char const* message) {
	if (!std::isfinite(actual) || std::abs(actual - expected) > .003f) {
		throw std::runtime_error(message);
	}
}

void Near(xx::XY actual, xx::XY expected, char const* message) {
	Near(actual.x, expected.x, message);
	Near(actual.y, expected.y, message);
}

void SameQuad(xx::Shader_QuadData const& actual, xx::Shader_QuadData const& expected) {
	Near(actual.pos, expected.pos, "quad position differs from S9 reference");
	Near(actual.anchor, expected.anchor, "quad anchor differs from S9 reference");
	Near(actual.scale, expected.scale, "quad scale differs from S9 reference");
	Near(actual.radians, expected.radians, "quad rotation differs from S9 reference");
	Near(actual.colorplus, expected.colorplus, "quad brightness differs from S9 reference");
	Check(actual.color == expected.color, "quad tint differs from S9 reference");
	Check(actual.texRect.x == expected.texRect.x && actual.texRect.y == expected.texRect.y
		&& actual.texRect.w == expected.texRect.w && actual.texRect.h == expected.texRect.h,
		"quad UV differs from S9 reference");
}

xx::S9B MakeSprite() {
	xx::S9B s;
	// Cached geometry needs only a non-null texture, not a graphics device.
	s.frame.tex = xx::MakeShared<xx::GLTexture>();
	s.frame.uvRect = { 88, 1, 32, 32 };
	s.center = { 15, 15, 2, 2 };
	s.borderFrame.tex = xx::MakeShared<xx::GLTexture>();
	s.borderFrame.uvRect = { 1, 1, 84, 84 };
	s.size = { 192, 120 };
	s.color = { 245, 170, 60, 255 };
	s.borderColor = { 255, 225, 155, 255 };
	return s;
}

// Recover unscaled local coordinates from cached world-space quad data. This
// makes the bounds checks independent of S9B's choice of border anchor/position.
struct Rect { float x, y, w, h; };

Rect LocalRect(xx::S9B const& s, xx::Shader_QuadData const& q) {
	auto offset = q.pos - s.pos;
	auto cs = std::cos(s.radians), sn = std::sin(s.radians);
	return {
		(offset.x * cs + offset.y * sn) / s.scale.x,
		(-offset.x * sn + offset.y * cs) / s.scale.y,
		q.texRect.w * q.scale.x / s.scale.x,
		q.texRect.h * q.scale.y / s.scale.y
	};
}

void CheckBody(xx::S9B const& s) {
	auto reference = static_cast<xx::S9 const&>(s);
	reference.Update();
	Check(s.cacheValid == reference.cacheValid, "body validity differs from S9");
	if (s.cacheValid) {
		for (size_t i = 0; i < s.cachedQuads.size(); ++i) {
			SameQuad(s.cachedQuads[i], reference.cachedQuads[i]);
		}
	}
}

void CheckBorderBounds(xx::S9B const& s, xx::XY leftBottom, xx::XY rightTop) {
	Check(s.cacheValid && s.borderCacheValid, "expected valid body and border caches");
	CheckBody(s);
	auto width = s.size.x ? s.size.x : (float)s.frame.uvRect.w;
	auto height = s.size.y ? s.size.y : (float)s.frame.uvRect.h;
	auto bottomLeft = LocalRect(s, s.cachedBorderQuads[6]);
	auto bottomRight = LocalRect(s, s.cachedBorderQuads[8]);
	auto topLeft = LocalRect(s, s.cachedBorderQuads[0]);
	Near(bottomLeft.x, -s.anchor.x * width - leftBottom.x, "left border extent");
	Near(bottomRight.x + bottomRight.w, (1 - s.anchor.x) * width + rightTop.x,
		"right border extent");
	Near(bottomLeft.y, -s.anchor.y * height - leftBottom.y, "bottom border extent");
	Near(topLeft.y + topLeft.h, (1 - s.anchor.y) * height + rightTop.y,
		"top border extent");
	// Frame-derived padding must preserve the body's central stretch rectangle.
	auto inner = LocalRect(s, s.cachedQuads[4]);
	auto outer = LocalRect(s, s.cachedBorderQuads[4]);
	Near(outer.x, inner.x, "border and body central stretch x");
	Near(outer.y, inner.y, "border and body central stretch y");
	Near(outer.w, inner.w, "border and body central stretch width");
	Near(outer.h, inner.h, "border and body central stretch height");
	for (auto const& q : s.cachedBorderQuads) {
		Near(q.radians, s.radians, "border rotation");
		Near(q.colorplus, s.colorplus, "border brightness");
		Check(q.color == s.borderColor, "border tint");
	}
}

void CheckBorderBounds(xx::S9B const& s, xx::XY symmetricExpansion) {
	CheckBorderBounds(s, symmetricExpansion, symmetricExpansion);
}

void ReferenceScene() {
	constexpr xx::XY sizes[]{ {32,32}, {112,72}, {300,48}, {76,136}, {192,120},
		{320,88}, {160,64}, {240,120}, {288,136}, {8,5} };
	for (auto size : sizes) {
		for (float texScale : { .1f, 1.f, 2.f }) {
			auto s = MakeSprite();
			s.size = size;
			s.texScale = texScale;
			s.pos = { 410, -250 };
			s.scale = { .8f, .8f };
			s.Update();
			CheckBody(s);
			Check(s.borderCacheValid, "reference border must be valid");
			auto effective = xx::XY{ std::min(texScale, size.x / 30),
				std::min(texScale, size.y / 30) };
			xx::S9 reference = static_cast<xx::S9 const&>(s);
			reference.frame = s.borderFrame;
			reference.center = { 41, 41, 2, 2 };
			reference.size = size + effective * 52;
			reference.color = s.borderColor;
			reference.Update();
			for (size_t i = 0; i < s.cachedBorderQuads.size(); ++i) {
				SameQuad(s.cachedBorderQuads[i], reference.cachedQuads[i]);
			}
		}
	}
}

void FramePaddingAndTransforms() {
	for (auto borderSize : { xx::XY{32,32}, xx::XY{136,136}, xx::XY{46,110} }) {
		auto expansion = (borderSize - xx::XY{32,32}) * .5f;
		for (auto anchor : { xx::XY{0,0}, xx::XY{1,1}, xx::XY{.2f,.8f} }) {
			auto s = MakeSprite();
			s.borderFrame.uvRect.w = (uint16_t)borderSize.x;
			s.borderFrame.uvRect.h = (uint16_t)borderSize.y;
			s.anchor = anchor;
			s.pos = { 101, -37 };
			s.scale = { -1.7f, .6f };
			s.radians = .71f;
			s.texScale = { .7f, 1.4f };
			s.Update();
			CheckBorderBounds(s, expansion * xx::XY{.7f,1.4f});
			// Collapse both stretch axes by requesting less than the fixed bands.
			s.size = { 12, 7 };
			s.texScale = { 2, 3 };
			s.Update();
			CheckBorderBounds(s, expansion * xx::XY{.4f,7.f/30});
			// Zero dimensions retain S9's per-axis frame-size fallback.
			s.size = {};
			s.texScale = 1;
			s.Update();
			CheckBorderBounds(s, expansion);
		}
	}

	auto s = MakeSprite();
	s.center = { 3, 7, 5, 9 }; // Unequal left/right and top/bottom fixed bands.
	s.borderFrame.uvRect = { 5, 11, 85, 87 }; // Odd surplus goes right/bottom.
	s.anchor = { .13f, .91f };
	s.radians = -1.2f;
	s.scale = { .4f, -2 };
	s.Update();
	CheckBorderBounds(s, {26,28}, {27,27});
	Check(s.cachedBorderQuads[4].texRect.x == 34
		&& s.cachedBorderQuads[4].texRect.y == 45
		&& s.cachedBorderQuads[4].texRect.w == 5
		&& s.cachedBorderQuads[4].texRect.h == 9, "inferred asymmetric source center");

	// A body with no fixed bands must not divide by zero when finding the clamp.
	s = MakeSprite();
	s.center = { 0, 0, 32, 32 };
	s.texScale = { 2, .5f };
	s.Update();
	CheckBorderBounds(s, { 52, 13 });
	s.texScale = {};
	s.Update();
	CheckBorderBounds(s, {});
}

void OptionalAndInvalidInputs() {
	auto configured = MakeSprite();
	xx::S9B s;
	static_cast<xx::S9&>(s) = configured;
	s.borderColor = configured.borderColor;
	s.Update();
	Check(s.cacheValid && !s.borderCacheValid, "default-empty border must retain valid body");
	CheckBody(s);
	auto bodyQuads = s.cachedQuads;
	s.borderFrame = configured.borderFrame;
	s.Update();
	Check(s.borderCacheValid, "assigning border frame must enable border");
	auto borderQuads = s.cachedBorderQuads;
	for (int clearMode = 0; clearMode < 3; ++clearMode) {
		if (clearMode == 0) s.borderFrame.Clear();
		else if (clearMode == 1) s.borderFrame = xx::Frame{};
		else s.borderFrame.tex.Reset();
		s.Update();
		Check(s.cacheValid && !s.borderCacheValid, "clearing border must invalidate its stale cache");
		CheckBody(s);
		for (size_t i = 0; i < bodyQuads.size(); ++i) {
			SameQuad(s.cachedQuads[i], bodyQuads[i]);
		}
		s.borderFrame = configured.borderFrame;
		s.Update();
		Check(s.cacheValid && s.borderCacheValid, "restoring border frame must re-enable border");
		for (size_t i = 0; i < borderQuads.size(); ++i) {
			SameQuad(s.cachedQuads[i], bodyQuads[i]);
			SameQuad(s.cachedBorderQuads[i], borderQuads[i]);
		}
	}

	s = MakeSprite();
	s.borderFrame.uvRect.w = 31;
	s.Update();
	Check(s.cacheValid && !s.borderCacheValid, "smaller border source must be rejected");
	s = MakeSprite();
	s.borderFrame.uvRect.h = 0;
	s.Update();
	Check(s.cacheValid && !s.borderCacheValid, "empty border source must retain body");
	s = MakeSprite();
	s.frame.tex.Reset();
	s.Update();
	Check(!s.cacheValid && !s.borderCacheValid, "missing body disables both layers");
	s = MakeSprite();
	s.center = { 31, 15, 2, 2 };
	s.Update();
	Check(!s.cacheValid && !s.borderCacheValid, "out-of-bounds body center disables both layers");
	s = MakeSprite();
	s.texScale.x = -1;
	s.Update();
	Check(!s.cacheValid && !s.borderCacheValid, "negative texture scale disables both layers");
}

void CachedColors() {
	using namespace xx::literals;
	constexpr auto bodyColor = 0xFFF8EA_rgb;
	constexpr auto borderColor = 0xFFC3552A_rgba;
	static_assert(bodyColor == xx::RGBA8{ 255, 248, 234, 255 });
	static_assert(borderColor == xx::RGBA8{ 42, 32, 14, 42 });
	static_assert(0xFFF8EAFF_rgba == bodyColor);
	static_assert(0xFFF8EA00_rgba == xx::RGBA8_Zero);
	static_assert(0xFF804180_rgba == xx::RGBA8{ 128, 64, 32, 128 });

	auto s = MakeSprite();
	s.Update();
	Check(&s.SetColor(bodyColor) == &s, "SetColor must support S9B chaining");
	Check(&s.SetBorderColor(borderColor) == &s, "SetBorderColor must support chaining");
	Check(&s.SetColorplus(.25f) == &s, "SetColorplus must support S9B chaining");
	Check(s.color == bodyColor && s.borderColor == borderColor, "stored layer colors");
	for (auto const& q : s.cachedQuads) {
		Check(q.color == bodyColor, "body cached color update");
		Near(q.colorplus, .25f, "body cached brightness update");
	}
	for (auto const& q : s.cachedBorderQuads) {
		Check(q.color == borderColor, "border cached color update");
		Near(q.colorplus, .25f, "border cached brightness update");
	}
	s.Update();
	CheckBorderBounds(s, {26,26});
}

}

int main() {
	try {
		ReferenceScene();
		FramePaddingAndTransforms();
		OptionalAndInvalidInputs();
		CachedColors();
		std::cout << "PASS: S9B reference geometry, frame padding, transforms, clamps, validity and colors\n";
		return 0;
	} catch (std::exception const& error) {
		std::cerr << "FAIL: " << error.what() << '\n';
		return 1;
	}
}
