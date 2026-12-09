#include "pch.h"
#include "game.h"
#include "scene_chat.h"
#include "scene_menu.h"
#include <ctime>

namespace {
	constexpr xx::RGBA8 accent{ 130, 220, 255, 255 }, muted{ 166, 181, 200, 255 };
	constexpr std::u32string_view longSample = U"这是一条用于查看自动换行的长消息。输入框保持单行编辑，发送后，聊天记录会按照显示区域的宽度排版。"
		U"中文、English 和数字 1234567890 可以混合输入；即使是一整串没有空格的字符，也会继续换行显示。"
		U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789。"
		U"每条消息的时间戳独占一行，正文下方保留间距，方便连续阅读。";
}

void SceneChat::Init() {
	// Keep the layout width stable: LogView measures each entry when it is appended.
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Image>()->Init(-10, { -640, 400 }, gg.a7, gg.tp_base.ui_dot, { 1280, 800 }, false,
		xx::ImageRadians::Zero, { 15, 22, 33, 255 });
	ui->Make<xx::Label>()->Init(10, { -560, 360 }, gg.a7, 32, accent).SetText("Chat");
	ui->Make<xx::Label>()->Init(10, { -560, 308 }, gg.a7, 20, muted)
		.SetText("Type a message, then press Enter or Send. Long messages wrap automatically.");

	auto skin = xx::MakeShared<xx::Skin>(*gg.defaultSkin);
	skin->labelButton.normal.paddings = skin->labelButton.highlight.paddings
		= skin->labelButton.dark.paddings = { 10, 16, 10, 16 };
	skin->textInput.normal.paddings = skin->textInput.highlight.paddings
		= skin->textInput.dark.paddings = { 12, 16, 12, 16 };
	auto& logSkin = skin->scrollView.normal;
	logSkin.background.frame = gg.tp_base.ui_dot;
	logSkin.background.center = { 0, 0, 1, 1 };
	logSkin.background.textureScale = 1;
	logSkin.background.color = { 26, 35, 49, 255 };
	// Background padding extends outside the viewport; keep its right edge flush with the bar.
	logSkin.backgroundPaddings = { 12, 0, 12, 12 };
	skin->scrollView.highlight = skin->scrollView.dark = logSkin;

	auto button = [&](xx::XY position, xx::XY size, std::string_view text, std::function<void()> clicked) {
		auto control = ui->Make<xx::LabelButton>();
		auto buttonSkin = xx::MakeShared<xx::Skin>(*skin);
		auto padding = (size.y - 24.f) * 0.5f;
		buttonSkin->labelButton.normal.paddings = buttonSkin->labelButton.highlight.paddings
			= buttonSkin->labelButton.dark.paddings = { padding, 16, padding, 16 };
		control->SetSkin(buttonSkin);
		control->Init(20, position, gg.a7, 0, size).SetTextFTR(text).onClicked = std::move(clicked);
	};
	button({ 144, 360 }, { 184, 48 }, "Long sample", [this] {
		input->SetTextEx(longSample);
		input->SetFocus();
	});
	button({ 344, 360 }, { 100, 48 }, "Clear", [this] {
		messages->ClearLogs();
		input->SetFocus();
	});
	button({ 460, 360 }, { 100, 48 }, "Back", [] { gg.SwitchScene<SceneMenu>(); });

	messages = ui->Make<xx::LogView>();
	messages->SetSkin(skin);
	messages->Init(20, { -548, 256 }, gg.a7, 1, { 1108, 496 });
	messages->SetFont(gg.font0);

	input = ui->Make<xx::TextInput>();
	input->SetSkin(skin);
	input->Init(20, { -560, -276 }, gg.a7, { 992, 64 }, 24);
	input->SetPlaceholder(U"输入消息 / Type a message...");
	input->onSubmit = [this](std::string const&) { Send(); };
	button({ 448, -276 }, { 112, 64 }, "Send", [this] { Send(); });
	ui->Make<xx::Label>()->Init(10, { -560, -364 }, gg.a7, 18, muted)
		.SetText("Enter: send   |   Long sample: fill the draft   |   Wheel / drag: history   |   Esc: release focus / menu");

	Append("System", U"欢迎使用聊天示例。在下方输入文字，按 Enter 或点击 Send 发送。每条消息都会显示本地时间，长文本会自动换行。"
		U"点击 Long sample 可以填入一段中英文混合的长消息，再发送查看排版效果。");
	input->SetFocus();
}

void SceneChat::Append(std::string_view author, std::u32string_view text) {
	auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
	std::tm local{};
#if defined(_WIN32)
	localtime_s(&local, &now);
#else
	localtime_r(&now, &local);
#endif
	auto heading = std::format("[{:02}:{:02}:{:02}]  {}", local.tm_hour, local.tm_min, local.tm_sec, author);
	messages->Append([&](xx::Layouter& layout) {
		layout.width -= 12.f; // Keep text clear of the scrollbar, including wrapped lines.
		layout.Text(heading, 18, 28, accent).EndLine()
			.Text(text, 24, 34).EndLine().LineSpace(16);
	});
	messages->ScrollToEnd();
	messages->Refresh();
}

void SceneChat::Send() {
	// Layouter expects Unicode code points for non-ASCII text, rather than UTF-8 bytes.
	auto text = input->GetText32();
	if (text.find_first_not_of(U" \t\r\n\u3000") != std::u32string::npos) {
		Append("You", text);
		input->SetTextEx("");
	}
	input->SetFocus();
}

void SceneChat::Draw() { gg.DrawNode(ui); }

void SceneChat::OnResize(bool modeChanged_) { ui->Resize(gg.scale); }
