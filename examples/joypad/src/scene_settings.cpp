#include "pch.h"
#include "game.h"
#include "scene_settings.h"
#include "scene_keymap.h"
#include "scene_menu.h"
#include <tp_base_font0_chars.h>

namespace {
	using Text = std::u32string_view;
	constexpr xx::RGBA8 cream{ 255, 248, 234, 255 }, lavender{ 221, 213, 238, 255 };
	constexpr xx::RGBA8 ink{ 14, 36, 49, 255 }, gold{ 255, 201, 115, 255 };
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
		view->srv = source->srv;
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
			auto scale = worldScale * baseScale;
			auto draw = [&](XY offset, xx::RGBA8 tint) {
				for (auto& ch : chars) {
					q.Draw(ch.texId, ch.uvRect, worldMinXY + ch.offset * worldScale + offset,
						0, scale, 0, 1, tint);
				}
			};
			bool heading = fontSize >= 16;
			auto stroke = scale.y * (heading ? .55f : .4f);
			if (heading) {
				for (auto d : { XY{-1, 0}, XY{0, 1}, XY{2, 0}, XY{0, -2}, XY{1, -2} }) {
					draw(d * stroke, ink);
				}
			}
			else draw({ 0, -worldScale.y }, ink);
			draw({ stroke, 0 }, color);
			draw({ 0, -stroke }, color);
			draw({}, color);
		}
	};

	void Label(xx::Node& root, XY pos, Text text, float size = 11, XY anchor = gg.a4, xx::RGBA8 color = lavender) {
		root.Make<PanelLabel>()->Init(textLayer, pos, anchor, size, color, 1, root.skin->font).SetText(text);
	}

	struct Action : xx::Button {
		void Draw() override {
			if (!focused) return;
			gg.Quad().DrawFrame(gg.tp_base.ui_dot, (worldMinXY + worldMaxXY) * .5f, worldSize,
				0, 1, { 42, 32, 14, 42 });
		}
	};

	enum class Face { Normal, Clear, Back };

	xx::S9Cfg ButtonFace(Face face) {
		auto const& p = gg.tp_skin1;
		if (face == Face::Back) return { p.pics_settings_button_back, 1, p._scale9_pics_settings_button_back };
		if (face == Face::Clear) return { p.pics_settings_button_clear, 1, p._scale9_pics_settings_button_clear };
		return { p.pics_settings_button, 1, p._scale9_pics_settings_button };
	}

	void Footer(xx::Node& root, float x, float y, float width, Text text, Face face, std::function<void()> click) {
		auto pos = At(x, y);
		root.Make<xx::Scale9>()->Init(3, pos, gg.a7, { width, 37 }, ButtonFace(face));
		auto button = root.Make<Action>();
		button->Init(6, pos, gg.a7, { width, 34 }).onClicked = std::move(click);
		Label(root, pos + XY{ width / 2, -15 }, text, 16, gg.a5, cream);
	}

	struct SettingsSkin : xx::Skin {
		SettingsSkin() : Skin(*gg.defaultSkin) {
			auto const& p = gg.tp_skin1;
			font = PanelFont();
			auto& box = checkBox.normal;
			box.background = {};
			box.paddings = { 0, 2, 0, 0 };
			box.icon0 = p.pics_settings_checkbox_off;
			box.icon1 = p.pics_settings_checkbox_on;
			checkBox.highlight = box;
			checkBox.highlight.background = { p.pics_s9w, .25f, p._scale9_pics_s9w, { 55, 45, 93, 255 } };

			auto& cfg = slider.normal;
			cfg.paddings = { 4, 0, 4, 0 };
			cfg.background = { p.pics_settings_slider_track, 1, p._scale9_pics_settings_slider_track };
			cfg.bar = { p.pics_settings_slider_fill, 1, p._scale9_pics_settings_slider_fill };
			cfg.block = { p.pics_settings_slider_thumb, 1, p._scale9_pics_settings_slider_thumb };
			slider.highlight = slider.dark = cfg;
			slider.highlight.colorplus = 1.25f;
		}

		void SkinUpdate(xx::Slider* s) override {
			if (s->children.len < 5) return;
			auto const& cfg = slider.Get(s);
			auto x = s->widthTxtLeft;
			auto y = s->height / 2;
			auto width = float(s->value) * s->widthBar;
			s->RefBackground().Init(s->z, { x - 4, y }, gg.a4, { s->widthBar + 8, 8 }, cfg.background);
			s->RefFill().Init(s->z + 1, { x - 2, y }, gg.a4, { width + 2, 4 }, cfg.bar, cfg.colorplus);
			s->RefThumb().Init(s->z + 2, { x + width, y }, gg.a5, 12, cfg.block);
			auto& label = s->RefValueText();
			label.Init(textLayer, { s->size.x, y }, gg.a6, 12, s->focused ? gold : cream, 1.15f, font);
			label.SetText(xx::StringU8ToU32(s->valueToString(s->value)));
		}
	};

	struct Choice : xx::Node {
		std::vector<Text> options;
		int current{};

		void Select(int index) {
			int count = int(options.size());
			current = (index + count) % count;
			At<xx::Label>(0).SetText(options[current]);
			for (int i = 0; i < count; ++i) {
				At<xx::Image>(i + 1).color = i == current ? gold : xx::RGBA8{ 74, 63, 122, 255 };
			}
		}
	};

	enum class SliderType { Volume, Shake, Brightness };
}

void SceneSettings::Init() {
	gg.SetUIKeyboardHandler({});
	background = gg.LoadTexture("res/settings_bg.png");
	ui.Emplace()->InitRoot(PanelScale());
	ui->SetSkin(xx::MakeShared<SettingsSkin>());
	BuildPanel();
}

void SceneSettings::BuildPanel() {
	// All preview values live in the controls. Rebuild only this tree on reset.
	ui->Clear();
	auto& skin = ui->skin;
	auto const& p = gg.tp_skin1;
	ui->Make<xx::Scale9>()->Init(1, At(0, 0), gg.a7, { 648, 484 },
		p.pics_settings_panel, p._scale9_pics_settings_panel);
	Label(*ui, At(29, 28), U"设置", 23, gg.a4, cream);
	for (auto y : { 49, 51 }) {
		ui->Make<xx::Image>()->Init(3, At(18, y), gg.a7, gg.tp_base.ui_dot,
			{ 612, 1 }, false, {}, { 106, 94, 158, 255 });
	}
	auto group = [&](float x, float y, float height, Text text) {
		ui->Make<xx::Scale9>()->Init(2, At(x, y), gg.a7, { columnWidth, height },
			p.pics_settings_group, p._scale9_pics_settings_group);
		Label(*ui, At(x + 11, y + 15), text, 16, gg.a4, cream);
	};
	auto check = [&](float x, float y, Text text, bool value) {
		Label(*ui, At(x + 11, y), text);
		auto box = ui->Make<xx::CheckBox>();
		box->SetSkin(skin);
		box->Init(4, At(x + 6, y), gg.a4, { columnWidth - 12, 20 }, value);
		box->onValueChanged = [](int32_t) {};
		return box;
	};
	auto slider = [&](float x, float y, Text text, double value, SliderType type) {
		Label(*ui, At(x + 11, y), text);
		auto s = ui->Make<xx::Slider>();
		s->SetSkin(skin);
		s->callbackWhenBlockMoving = true;
		s->valueToString = [type](double v) {
			auto percent = std::lround(v * 100);
			return type == SliderType::Brightness && percent == 50 ? std::string("默认") : std::format("{}%", percent);
		};
		s->Init(4, At(x + 135, y), gg.a4, 20, 5, 92, 45, value);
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
		Label(*ui, At(right + 11, y), text);
		auto c = ui->Make<Choice>();
		c->Init(4, At(right + 231, y));
		c->options = std::move(options);
		c->Make<PanelLabel>()->Init(textLayer, { 0, 2 }, gg.a5, 11.5f, cream, 1, skin->font);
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
		Label(*ui, At(left + 11, y), text);
		auto button = ui->Make<Action>();
		button->Init(5, At(left + 6, y), gg.a4, { columnWidth - 12, 20 }).onClicked = std::move(click);
		Label(*ui, At(left + 265, y), U"查看", 11, gg.a6, cream);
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
	fps->Init(textLayer, {}, gg.a7, 11, cream, 1, skin->font).SetText("120 FPS");
	check(right, 221, U"显示帧率", true)->onValueChanged = [this](int32_t v) { fps->visible = v != 0; };
	choice(246, U"图形接口", { U"自动", U"DirectX 11", U"Vulkan" }, 0);
	check(right, 271, U"失去焦点自动暂停", true);

	group(right, 303, 112, U"复古外观");
	choice(342, U"CRT 滤镜", { U"关", U"弱", U"强" }, 0);
	check(right, 367, U"显示器边框", false);
	check(right, 392, U"画面网点", false);

	Footer(*ui, 27, 428, 106, U"恢复默认", Face::Normal, [this] { BuildPanel(); });
	Footer(*ui, 147, 428, 138, U"清空进度", Face::Clear, [this] {
		ShowDialog(U"清空进度", U"这是设置界面演示，没有需要清空的进度");
	});
	Footer(*ui, 299, 428, 106, U"制作名单", Face::Normal, [this] {
		ShowDialog(U"制作名单", U"xx11   /   examples_joypad");
	});
	Footer(*ui, 523, 428, 98, U"返回", Face::Back, [] { gg.SwitchScene<SceneMenu>(); });
	OnResize(false);
}

void SceneSettings::ShowDialog(Text title, Text message) {
	dialog.Emplace()->InitRoot(PanelScale());
	dialog->SetSkin(ui->skin);
	auto const& p = gg.tp_skin1;
	dialog->Make<xx::Scale9>()->Init(1, {}, gg.a5, { 360, 152 },
		p.pics_settings_panel, p._scale9_pics_settings_panel);
	Label(*dialog, { 0, 43 }, title, 18, gg.a5, cream);
	Label(*dialog, { 0, 6 }, message, 12, gg.a5, cream);
	Footer(*dialog, 275, 262, 98, U"返回", Face::Back, [this] { CloseDialog(); });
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
		gg.Quad().DrawFrame(gg.tp_base.ui_dot, {}, gg.windowSize, 0, 1, { 0, 0, 0, 155 });
		gg.DrawNode(dialog);
	}
}

void SceneSettings::OnResize(bool) {
	auto scale = PanelScale();
	fps->position = gg.windowSize / scale * XY{ -.5f, .5f } + XY{ 14, -10 };
	ui->Resize(scale);
	if (dialog) dialog->Resize(scale);
}
