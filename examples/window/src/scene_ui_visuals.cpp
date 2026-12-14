#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

using namespace scene_ui;

void SceneUI::InitLabel(xx::Node& page) {
	auto nativeSize = float(gg.font0->fontSize);
	auto sizes = Card(page, 0, "Type scale", "Native bitmap size and two larger text sizes.");
	Text(*sizes, { 20, -86 }, std::format("Native / {:.0f} px / 1:1", nativeSize), nativeSize, xx::RGBA8_White);
	Text(*sizes, { 20, -126 }, "Body / 24 px", 24, xx::RGBA8_White);
	Text(*sizes, { 20, -176 }, "Display / 32 px", 32, xx::RGBA8_White);

	auto fonts = Card(page, 1, "Fonts / text encoding", "Each font at native size; UTF-8 and UTF-32.");
	fonts->Make<xx::Label>()->Init(10, { 20, -86 }, gg.a7, nativeSize)
		.SetText(std::u8string_view{ u8"Font 0 / UTF-8 text" });
	fonts->Make<xx::Label>()->Init(10, { 20, -130 }, gg.a7, float(gg.font2->fontSize), colors[1], 1, gg.font2)
		.SetText("Font 2 / alternate face");
	fonts->Make<xx::Label>()->Init(10, { 20, -176 }, gg.a7, 24, accent)
		.SetText(std::u32string_view{ U"UTF-32 / \u4e2d\u6587" });

	auto states = Card(page, 2, "Color / disabled state", "Color and enabled state belong to each label.");
	Text(*states, { 20, -86 }, "Normal text", 24, xx::RGBA8_White);
	Text(*states, { 20, -130 }, "Accent text", 24, accent);
	auto disabled = Text(*states, { 20, -174 }, "Disabled text", 24, xx::RGBA8_White);
	disabled->SetEnabledRecursive(false);

	auto dynamic = Card(page, 3, "Live text", "Change the text, font and color, or clear it.");
	auto label = Text(*dynamic, { 20, -88 }, "Ready to edit",
		std::max(26.f, float(gg.font2->fontSize)), accent);
	Text(*dynamic, { 20, -134 }, "Each change refreshes the label's size.", 16);
	auto weak = xx::WeakFromThis(label.pointer);
	Action(*dynamic, { 20, -176 }, "Change", [this, weak, step = 0]() mutable {
		++step;
		weak->SetFont(step % 2 ? gg.font2 : gg.font0)
			.SetColor(colors[step % colors.size()])
			.SetText(std::format("Updated text #{}", step));
		SetStatus("Label: updated text, font, color and measured size.");
	});
	Action(*dynamic, { 158, -176 }, "Clear", [this, weak] {
		weak->Clear();
		SetStatus("Label: cleared; Change or Restore brings the text back.");
	});
	Action(*dynamic, { 278, -176 }, "Restore", [this, weak] {
		weak->SetFont(gg.font0).SetColor(accent).SetText("Ready to edit");
		SetStatus("Label: restored the original text, font and color.");
	});
}

void SceneUI::InitImage(xx::Node& page) {
	auto sizes = Card(page, 0, "Image sizes", "One frame at 40, 64 and 96 pixels.");
	constexpr std::array<float, 3> widths{ 40, 64, 96 };
	constexpr std::array<float, 3> positions{ 36, 160, 304 };
	for (size_t i = 0; i < widths.size(); ++i) {
		sizes->Make<xx::Image>()->Init(10, { positions[i], -90 }, gg.a7,
			gg.tp_base.ui_heart, xx::XY{ widths[i] });
		Text(*sizes, { positions[i], -204 }, std::format("{:.0f} px", widths[i]), 16);
	}

	auto aspect = Card(page, 1, "Aspect / stretch", "Both frames use the same 150 x 72 box.");
	aspect->Make<xx::Image>()->Init(10, { 28, -102 }, gg.a7,
		gg.tp_base.ui_heart, { 150, 72 }, true);
	aspect->Make<xx::Image>()->Init(10, { 250, -102 }, gg.a7,
		gg.tp_base.ui_heart, { 150, 72 }, false);
	Text(*aspect, { 28, -198 }, "Keep aspect", 17);
	Text(*aspect, { 250, -198 }, "Stretch to fit", 17);

	auto rotations = Card(page, 2, "Quarter turns", "Rotation is applied around the image origin.");
	constexpr std::array<xx::ImageRadians, 4> angles{
		xx::ImageRadians::Zero, xx::ImageRadians::PiDiv2,
		xx::ImageRadians::Pi, xx::ImageRadians::NegPiDiv2
	};
	constexpr std::array<xx::XY, 4> offsets{
		xx::XY{ -28, -28 }, xx::XY{ 28, -28 },
		xx::XY{ 28, 28 }, xx::XY{ -28, 28 }
	};
	constexpr std::array<char const*, 4> captions{ "0 deg", "90 deg", "180 deg", "-90 deg" };
	for (size_t i = 0; i < angles.size(); ++i) {
		auto x = 66.f + i * 108.f;
		rotations->Make<xx::Image>()->Init(10, xx::XY{ x, -140 } + offsets[i], 0,
			gg.tp_base.ui_heart, { 56, 56 }, true, angles[i]);
		Text(*rotations, { x - 34, -194 }, captions[i], 16);
	}

	auto states = Card(page, 3, "Tint / opacity / disabled", "Four independent appearances of the same frame.");
	constexpr std::array<char const*, 4> stateNames{ "Original", "Tint", "40% alpha", "Disabled" };
	for (int32_t i = 0; i < 4; ++i) {
		auto x = 24.f + i * 108.f;
		auto image = states->Make<xx::Image>();
		image->Init(10, { x, -100 }, gg.a7, gg.tp_base.ui_heart, { 64, 64 }, true,
			xx::ImageRadians::Zero, i == 1 ? colors[1] : xx::RGBA8_White);
		if (i == 2) image->SetAlphaRecursive(0.4f);
		if (i == 3) image->SetEnabledRecursive(false);
		Text(*states, { x - 4, -194 }, stateNames[i], 16);
	}
}

void SceneUI::InitScale9(xx::Node& page) {
	xx::UVRect center;
	center = gg.tp_base._scale9_ui_s9;
	auto const& frame = gg.tp_base.ui_s9;

	auto sizes = Card(page, 0, "Panel proportions", "100 x 122 and 260 x 66, with preserved corners.");
	sizes->Make<xx::Scale9>()->Init(10, { 28, -88 }, gg.a7, { 100, 122 }, frame, center);
	sizes->Make<xx::Scale9>()->Init(10, { 170, -104 }, gg.a7, { 260, 66 }, frame, center);
	Text(*sizes, { 170, -194 }, "Wide panel", 17);

	auto borders = Card(page, 1, "Texture scale", "Identical panel sizes, three border scales.");
	for (int32_t i = 0; i < 3; ++i) {
		auto x = 20.f + i * 150.f;
		borders->Make<xx::Scale9>()->Init(10, { x, -88 }, gg.a7, { 120, 94 }, frame,
			center, xx::XY{ float(i + 1) });
		Text(*borders, { x, -198 }, std::format("{}x border", i + 1), 16);
	}

	auto states = Card(page, 2, "Color / opacity / disabled", "Local appearance stays independent of UI defaults.");
	constexpr std::array<char const*, 3> stateNames{ "Tint", "45% alpha", "Disabled" };
	for (int32_t i = 0; i < 3; ++i) {
		auto x = 20.f + i * 150.f;
		auto panel = states->Make<xx::Scale9>();
		panel->Init(10, { x, -88 }, gg.a7, { 120, 94 }, frame, center, { 3, 3 },
			i == 0 ? colors[0] : xx::RGBA8_White);
		if (i == 1) {
			panel->SetAlphaRecursive(0.45f);
			panel->FillTrans();
		}
		if (i == 2) panel->SetEnabledRecursive(false);
		Text(*states, { x, -198 }, stateNames[i], 16);
	}

	auto live = Card(page, 3, "Live appearance", "Cycle the texture, border scale and tint.");
	auto panel = live->Make<xx::Scale9>();
	xx::S9Cfg appearance{};
	appearance.frame = gg.tp_base.ui_panel;
	appearance.center = gg.tp_base._scale9_ui_panel;
	appearance.textureScale = { 3, 3 };
	appearance.color = xx::RGBA8_White;
	panel->Init(10, { 20, -86 }, gg.a7, { 420, 66 },
		appearance.frame, appearance.center, appearance.textureScale, appearance.color);
	auto weak = xx::WeakFromThis(panel.pointer);
	Action(*live, { 20, -176 }, "Cycle style", [this, weak, appearance, step = 0]() mutable {
		++step;
		xx::UVRect center;
		center = gg.tp_base._scale9_ui_s9;
		if (step % 2) center = appearance.center;
		weak->Set(step % 2 ? appearance.frame : gg.tp_base.ui_s9, center,
			xx::XY{ float(step % 3 + 1) }, colors[step % colors.size()]);
		weak->FillTrans();
		SetStatus(std::format("Scale9: changed texture, tint and border scale ({}x).", step % 3 + 1));
	});
	Action(*live, { 240, -176 }, "Reset", [this, weak, appearance] {
		weak->Set(appearance.frame, appearance.center, appearance.textureScale, appearance.color);
		weak->FillTrans();
		SetStatus("Scale9: restored this panel's initial appearance.");
	});
}
