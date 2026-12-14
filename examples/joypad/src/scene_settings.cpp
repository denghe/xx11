#include "pch.h"
#include "game.h"
#include "scene_settings.h"
#include "scene_keymap.h"
#include "scene_menu.h"
#include "slider_row.h"
#include <tp_base_font0_chars.h>

namespace {
	using Text = std::u32string_view;
	namespace colors {
		using namespace xx::literals;
		constexpr auto textPrimary = 0xFFF8EA_rgb;
		constexpr auto textSecondary = 0xDDD5EE_rgb;
		constexpr auto textOutline = 0x0E2431_rgb;
		constexpr auto accent = 0xFFC973_rgb;
		constexpr auto inactiveDot = 0x4A3F7A_rgb;
		constexpr auto divider = 0x6A5E9E_rgb;
		constexpr auto checkboxHighlight = 0x372D5D_rgb;
		constexpr auto focusOverlay = 0xFFC3552A_rgba;
		constexpr auto dialogOverlay = 0x0000009B_rgba;
	}

	constexpr float left = 27, right = 333, columnWidth = 288;
	constexpr int textLayer = 10;

	// Layout coordinates are pixel offsets from the top left of the 648 x 480 panel.
	XY At(float x, float y) { return { x - 324, 240 - y }; }

	float PanelScale() {
		return std::min(gg.windowSize.x / 720.f, gg.windowSize.y / 540.f);
	}

	// A separate sampler keeps small strokes visible at fractional scales without
	// changing the nearest-neighbor sampler used by the other scenes and icons.
	xx::Shared<xx::BMFont> PanelFont() {
		auto const& source = gg.tp_base.font0_.front().tex;
		auto view = xx::MakeShared<xx::GLTexture>();
		view->texture = source->texture;
		view->size = source->size;
#if XX_DX_VERSION == 11
		view->srv = source->srv;
#endif
		view->SetParm(xx::GL_LINEAR);
		std::vector<xx::Frame> glyphs(gg.tp_base.font0_.begin(), gg.tp_base.font0_.end());
		for (auto& glyph : glyphs) glyph.tex = view;
		auto font = xx::MakeShared<xx::BMFont>();
		font->Init(glyphs.data(), int(glyphs.size()), tp_base_font0_chars);
		return font;
	}

	struct PanelLabel : xx::Label {
		void Draw() override {
			auto& q = gg.Quad();
			auto scale = worldScale * txt.baseScale;
			auto draw = [&](XY offset, xx::RGBA8 tint) {
				for (auto& ch : txt.chars) {
					q.Draw(ch.texId, ch.uvRect, worldMinXY + ch.offset * worldScale + offset,
						0, scale, 0, 1, tint);
				}
			};
			bool heading = txt.fontSize >= 16;
			auto stroke = scale.y * (heading ? .55f : .4f);
			if (heading) {
				for (auto d : { XY{-1, 0}, XY{0, 1}, XY{2, 0}, XY{0, -2}, XY{1, -2} }) {
					draw(d * stroke, colors::textOutline);
				}
			}
			else draw({ 0, -worldScale.y }, colors::textOutline);
			draw({ stroke, 0 }, txt.color);
			draw({ 0, -stroke }, txt.color);
			draw({}, txt.color);
		}
	};

	void Label(xx::Node& root, xx::Shared<xx::BMFont> const& font, XY pos, Text text,
		float size = 11, XY anchor = gg.a4, xx::RGBA8 color = colors::textSecondary) {
		root.Make<PanelLabel>()->Init(textLayer, pos, anchor, size, color, 1, font).SetText(text);
	}

	struct Action : xx::Button {
		void Draw() override {
			if (!focused) return;
			gg.Quad().DrawFrame(gg.tp_base.ui_dot, (worldMinXY + worldMaxXY) * .5f, worldSize,
				0, 1, colors::focusOverlay);
		}
	};

	enum class Face { Normal, Clear, Back };

	xx::S9Cfg ButtonFace(Face face) {
		auto const& p = gg.tp_skin1;
		if (face == Face::Back) return { p.pics_settings_button_back, 1, p._scale9_pics_settings_button_back };
		if (face == Face::Clear) return { p.pics_settings_button_clear, 1, p._scale9_pics_settings_button_clear };
		return { p.pics_settings_button, 1, p._scale9_pics_settings_button };
	}

	void Footer(xx::Node& root, xx::Shared<xx::BMFont> const& font, float x, float y, float width,
		Text text, Face face, std::function<void()> click) {
		auto pos = At(x, y);
		root.Make<xx::Scale9>()->Init(3, pos, gg.a7, { width, 37 }, ButtonFace(face));
		auto button = root.Make<Action>();
		button->Init(6, pos, gg.a7, { width, 34 }).onClicked = std::move(click);
		Label(root, font, pos + XY{ width / 2, -15 }, text, 16, gg.a5, colors::textPrimary);
	}

	struct Choice : xx::Node {
		std::vector<Text> options;
		int current{};

		void Select(int index) {
			int count = int(options.size());
			current = (index + count) % count;
			At<xx::Label>(0).SetText(options[current]);
			for (int i = 0; i < count; ++i) {
				At<xx::Image>(i + 1).color = i == current ? colors::accent : colors::inactiveDot;
			}
		}
	};

	enum class SliderType { Volume, Shake, Brightness };
}

void SceneSettings::Init() {
	gg.SetUIKeyboardHandler({});
	background = gg.LoadTexture("res/settings_bg.png");
	font = PanelFont();
	ui.Emplace()->InitRoot(PanelScale());
	BuildPanel();
}

void SceneSettings::BuildPanel() {
	// All preview values live in the controls. Rebuild only this tree on reset.
	ui->Clear();
	auto const& p = gg.tp_skin1;
	ui->Make<xx::Scale9>()->Init(1, At(0, 0), gg.a7, { 648, 484 },
		p.pics_settings_panel, p._scale9_pics_settings_panel);
	Label(*ui, font, At(29, 28), U"设置", 23, gg.a4, colors::textPrimary);
	for (auto y : { 49, 51 }) {
		ui->Make<xx::Image>()->Init(3, At(18, y), gg.a7, gg.tp_base.ui_dot,
			{ 612, 1 }, false, {}, colors::divider);
	}
	auto group = [&](float x, float y, float height, Text text) {
		ui->Make<xx::Scale9>()->Init(2, At(x, y), gg.a7, { columnWidth, height },
			p.pics_settings_group, p._scale9_pics_settings_group);
		Label(*ui, font, At(x + 11, y + 15), text, 16, gg.a4, colors::textPrimary);
	};
	auto check = [&](float x, float y, Text text, bool value) {
		Label(*ui, font, At(x + 11, y), text);
		auto box = ui->Make<xx::CheckBox>();
		box->BeginInit(4, At(x + 6, y), gg.a4, { columnWidth - 12, 20 }, value);
		box->icon0 = p.pics_settings_checkbox_off;
		box->icon1 = p.pics_settings_checkbox_on;
		auto& mark = box->RefCheckMark();
		mark.z = box->z + 2;
		mark.anchor = { 1, 0 };
		mark.position = { box->size.x - 2, 0 };
		mark.size = box->size.y;
		box->Make<xx::Scale9>()->Init(box->z, 0, 0, box->size,
			p.pics_s9w, p._scale9_pics_s9w, .25f, colors::checkboxHighlight);
		box->onStateChanged = [](xx::CheckBox& b, xx::UIState state) {
			b.At<xx::Scale9>(1).visible = state == xx::UIState::Highlight;
			b.RefCheckMark().colorplus = state == xx::UIState::Disabled ? .5f : 1.f;
		};
		box->Commit();
		return box;
	};
	auto slider = [&](float x, float y, Text text, double value, SliderType type) {
		Label(*ui, font, At(x + 11, y), text);
		auto s = ui->Make<example_ui::ValueSlider>();
		s->BeginInit(4, At(x + 135, y), gg.a4, { 142, 20 }, value);
		s->insetLeft = 5;
		s->insetRight = 45;
		auto& track = s->RefBackground();
		track.Set(p.pics_settings_slider_track, p._scale9_pics_settings_slider_track);
		track.anchor = gg.a4;
		track.position = { s->insetLeft - 4, s->size.y / 2 };
		track.size = { s->size.x - s->insetLeft - s->insetRight + 8, 8 };
		auto& fill = s->RefFill();
		fill.Set(p.pics_settings_slider_fill, p._scale9_pics_settings_slider_fill);
		fill.position.x = s->insetLeft - 2;
		fill.size.y = 4;
		auto& thumb = s->RefThumb();
		thumb.Set(p.pics_settings_slider_thumb, p._scale9_pics_settings_slider_thumb);
		thumb.size = 12;
		s->Make<xx::Label>()->Init(textLayer, { s->size.x, s->size.y / 2 }, { 1, .5f }, 12, colors::textPrimary, 1, font);
		s->onStateChanged = [](xx::Slider& slider, xx::UIState state) {
			auto highlight = state == xx::UIState::Highlight;
			auto disabled = state == xx::UIState::Disabled;
			slider.SetColorplus(disabled ? .5f : 1.f);
			auto& text = slider.At<xx::Label>(3).txt;
			text.color = highlight ? colors::accent : colors::textPrimary;
			text.colorplus = disabled ? .5f : 1.15f;
			if (highlight) slider.RefFill().s9.colorplus = 1.25f;
		};
		s->callbackWhenBlockMoving = true;
		s->format = [type](double v) {
			auto percent = std::lround(v * 100);
			return type == SliderType::Brightness && percent == 50 ? std::string("默认") : std::format("{}%", percent);
		};
		s->Commit();
		s->onChanged = [](double) {};
		if (type != SliderType::Volume) return;

		auto speaker = ui->Make<Action>();
		speaker->Init(4, At(x + 123, y), gg.a5, 20);
		auto icon = speaker->Make<xx::Image>();
		icon->Init(5, 10, gg.a5, p.pics_settings_speaker_on);
		s->onChanged = [icon, &p](double v) {
			icon->frame = v > 0 ? p.pics_settings_speaker_on : p.pics_settings_speaker_off;
		};
		speaker->onClicked = [s, previous = value]() mutable {
			if (s->value > 0) {
				previous = s->value;
				s->SetValueEx(0);
			}
			else s->SetValueEx(previous);
		};
	};
	auto arrow = [&](xx::Node& parent, XY pos, int direction) {
		parent.Make<xx::Image>()->Init(7, pos, gg.a5,
			direction > 0 ? p.pics_settings_arrow_right : p.pics_settings_arrow_left);
	};
	auto choice = [&](float y, Text text, std::vector<Text> options, int index) {
		Label(*ui, font, At(right + 11, y), text);
		auto c = ui->Make<Choice>();
		c->Init(4, At(right + 231, y));
		c->options = std::move(options);
		c->Make<PanelLabel>()->Init(textLayer, { 0, 2 }, gg.a5, 11.5f, colors::textPrimary, 1, font);
		int count = int(c->options.size());
		for (int i = 0; i < count; ++i) {
			c->Make<xx::Image>()->Init(8, { 4 * i - 2 * (count - 1), -7 }, gg.a5, gg.tp_base.ui_dot, 2);
		}
		for (int dir : { -1, 1 }) {
			auto button = c->Make<Action>();
			button->Init(5, { dir * 41, 0 }, gg.a5, 22).onClicked = [item = c.pointer, dir] {
				item->Select(item->current + dir);
			};
			arrow(*button, 11, dir);
		}
		c->Select(index);
	};
	auto view = [&](float y, Text text, std::function<void()> click) {
		Label(*ui, font, At(left + 11, y), text);
		auto button = ui->Make<Action>();
		button->Init(5, At(left + 6, y), gg.a4, { columnWidth - 12, 20 }).onClicked = std::move(click);
		Label(*ui, font, At(left + 265, y), U"查看", 11, gg.a6, colors::textPrimary);
		arrow(*ui, At(left + 273, y), 1);
	};

	group(left, 57, 120, U"声音");
	slider(left, 94, U"总音量", 1, SliderType::Volume);
	slider(left, 116, U"音乐", .7, SliderType::Volume);
	slider(left, 138, U"音效", 1, SliderType::Volume);
	check(left, 160, U"后台静音", true);

	group(left, 187, 76, U"无障碍");
	slider(left, 224, U"屏震", 1, SliderType::Shake);
	check(left, 246, U"伤害数字", true);

	group(left, 273, 142, U"操作");
	view(310, U"按键说明", [this] {
		ShowDialog(U"按键说明", U"拖动滑条调整数值，点击箭头切换选项，Esc 返回");
	});
	view(332, U"手柄设置", [] { gg.SwitchScene<SceneKeymap>(); });
	check(left, 354, U"自动速射时左键也开副武器", true);
	check(left, 376, U"自动开启狂热", false);
	check(left, 398, U"战场按键提示", true);

	group(right, 57, 236, U"画面");
	slider(right, 96, U"画面亮度", .5, SliderType::Brightness);
	choice(121, U"显示模式", { U"窗口", U"全屏" }, 0);
	choice(146, U"窗口尺寸", { U"1280x720", U"1366x768", U"1600x900", U"1920x1080", U"2560x1440", U"3840x2160" }, 3);
	check(right, 171, U"垂直同步", true);
	choice(196, U"帧率上限", { U"30", U"60", U"120", U"144", U"不限" }, 2);
	fps = ui->Make<PanelLabel>();
	fps->Init(textLayer, {}, gg.a7, 11, colors::textPrimary, 1, font).SetText("120 FPS");
	check(right, 221, U"显示帧率", true)->onValueChanged = [this](bool v) { fps->visible = v; };
	choice(246, U"图形接口", { U"自动", U"DirectX 11", U"Vulkan" }, 0);
	check(right, 271, U"失去焦点自动暂停", true);

	group(right, 303, 112, U"复古外观");
	choice(342, U"CRT 滤镜", { U"关", U"弱", U"强" }, 0);
	check(right, 367, U"显示器边框", false);
	check(right, 392, U"画面网点", false);

	Footer(*ui, font, 27, 428, 106, U"恢复默认", Face::Normal, [this] { BuildPanel(); });
	Footer(*ui, font, 147, 428, 138, U"清空进度", Face::Clear, [this] {
		ShowDialog(U"清空进度", U"这是设置界面演示，没有需要清空的进度");
	});
	Footer(*ui, font, 299, 428, 106, U"制作名单", Face::Normal, [this] {
		ShowDialog(U"制作名单", U"xx11   /   examples_joypad");
	});
	Footer(*ui, font, 523, 428, 98, U"返回", Face::Back, [] { gg.SwitchScene<SceneMenu>(); });
	OnResize(false);
}

void SceneSettings::ShowDialog(Text title, Text message) {
	dialog.Emplace()->InitRoot(PanelScale());
	auto const& p = gg.tp_skin1;
	dialog->Make<xx::Scale9>()->Init(1, {}, gg.a5, { 360, 152 },
		p.pics_settings_panel, p._scale9_pics_settings_panel);
	Label(*dialog, font, { 0, 43 }, title, 18, gg.a5, colors::textPrimary);
	Label(*dialog, font, { 0, 6 }, message, 12, gg.a5, colors::textPrimary);
	Footer(*dialog, font, 275, 262, 98, U"返回", Face::Back, [this] { CloseDialog(); });
	gg.PushUIModal(dialog);
}

void SceneSettings::CloseDialog() {
	gg.RemoveUIModal(dialog);
	dialog.Reset();
}

void SceneSettings::Update() {
	if (auto handler = gg.uiHandler.TryGetPointer(); handler && (dialog ? dialog : ui)->Owns(handler)) {
		gg.uiCursor = gg.uiCursor_hand;
	}
}

void SceneSettings::Draw() {
	auto scale = gg.windowSize / background.Size();
	gg.Quad().DrawFrame(background, {}, std::max(scale.x, scale.y));
	gg.DrawNode(ui);
	if (dialog) {
		gg.Quad().DrawFrame(gg.tp_base.ui_dot, {}, gg.windowSize, 0, 1, colors::dialogOverlay);
		gg.DrawNode(dialog);
	}
}

void SceneSettings::OnResize(bool) {
	auto scale = PanelScale();
	fps->position = gg.windowSize / scale * XY{ -.5f, .5f } + XY{ 14, -10 };
	ui->Resize(scale);
	if (dialog) dialog->Resize(scale);
}
