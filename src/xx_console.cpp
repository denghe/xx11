#include "xx_console.h"
#include "xx_gamebase.h"
#include "xx_string.h"
#include "xx_ui_label.h"      // Layouter::Text defaults to Label

#include <atomic>
#include <ctime>

namespace xx {

    namespace {
        constexpr float cMargin{ 16.f };          // distance from the top-left window corner
        constexpr float cPadding{ 12.f };         // inside the panel
        constexpr float cInputHeight{ 52.f };
        constexpr float cCopyWidth{ 100.f };
        constexpr float cMaxWidth{ 1600.f };
        constexpr float cMinHeight{ 180.f };
        constexpr float cMaxHeight{ 560.f };
        constexpr float cHeightRatio{ 0.45f };    // panel height relative to the design height
        constexpr int32_t cZ{ 1000000 };          // above every scene node
        constexpr size_t cMaxHistory{ 100 };

        constexpr RGBA8 cPanelColor{ 10, 14, 20, 235 };
        constexpr RGBA8 cLogColor{ 16, 21, 30, 255 };
        constexpr RGBA8 cInputColor{ 30, 38, 52, 255 };
        constexpr RGBA8 cTrackColor{ 40, 48, 62, 255 };
        constexpr RGBA8 cThumbColor{ 120, 140, 170, 255 };
        constexpr RGBA8 cTimeColor{ 104, 118, 138, 255 };
        constexpr RGBA8 cLevelColors[]{
            { 232, 236, 242, 255 },      // Info
            { 130, 220, 255, 255 },      // Command
            { 255, 128, 128, 255 },      // Error
            { 166, 181, 200, 255 }       // System
        };

        // Number of live Console objects. Lets ConsoleWrite skip GameBase entirely
        // when no console exists (startup, shutdown, tests without a GameBase).
        std::atomic<int32_t> g_consoleCount{};

        std::string TimeText() {
            auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm local{};
#if defined(_WIN32)
            localtime_s(&local, &now);
#else
            localtime_r(&now, &local);
#endif
            return std::format("[{:02}:{:02}:{:02}] ", local.tm_hour, local.tm_min, local.tm_sec);
        }
    }

    Console::Console() {
        g_consoleCount.fetch_add(1, std::memory_order_release);
    }

    Console::~Console() {
        g_consoleCount.fetch_sub(1, std::memory_order_release);
        // Release the nodes while GameBase (uiGrid, handlers) is still alive.
        root.Reset();
    }

    void Console::Emit(std::string text_, Level level_) {
        Line line;
        line.time = TimeText();
        line.level = level_;
        line.text.reserve(text_.size());
        for (auto c : text_) {
            if (c == '\t') line.text.append("    ");
            else if (static_cast<uint8_t>(c) >= 0x20) line.text.push_back(c);
        }
        pending.push_back(std::move(line));
        while (static_cast<int32_t>(pending.size()) > std::max(1, maxLines)) pending.pop_front();
    }

    void Console::Write(std::string_view text_, Level level_) noexcept {
        try {
            std::lock_guard lock(mutex);
            size_t begin{};
            for (;;) {
                auto end = text_.find('\n', begin);
                auto chunk = text_.substr(begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
                if (!chunk.empty() && chunk.back() == '\r') chunk.remove_suffix(1);
                if (!partial.empty() && partialLevel != level_) {
                    // A level change starts a new line instead of recoloring the pending one.
                    Emit(partial, partialLevel);
                    partial.clear();
                }
                partialLevel = level_;
                partial.append(chunk);
                if (end == std::string_view::npos) break;
                Emit(partial, partialLevel);
                partial.clear();
                begin = end + 1;
            }
        }
        catch (...) {
            // Console output must never break the caller.
        }
    }

    void Console::Clear() {
        {
            std::lock_guard lock(mutex);
            pending.clear();
            partial.clear();
        }
        lines.clear();
        if (logs) {
            logs->ClearLogs();
            logs->Refresh();
        }
    }

    void Console::Show() {
        visible = true;
        focusPending = true;
        if (root) {
            root->SetVisibleRecursive(true);
            layoutDirty = true;       // re-measure the retained lines for the current width
        }
    }

    void Console::Hide() {
        if (!visible) return;
        visible = false;
        focusPending = false;
        if (!root) return;
        root->SetVisibleRecursive(false);
        auto& g = *GameBase::instance;
        if (auto handler = g.uiHandler.Lock(); handler && root->Owns(handler.pointer)) {
            handler->SetToUIHandler(false);
        }
        g.GetUIKeyboardHandler();     // drops keyboard focus held by a console node
    }

    void Console::Frame() {
        std::deque<Line> fresh;
        {
            std::lock_guard lock(mutex);
            fresh.swap(pending);
        }
        auto count = fresh.size();
        for (auto& line : fresh) lines.push_back(std::move(line));
        while (static_cast<int32_t>(lines.size()) > std::max(1, maxLines)) lines.pop_front();

        if (!visible) return;
        auto& g = *GameBase::instance;
        if (!root && !Build()) return;       // skin font / textures are not ready yet; retry next frame
        if (layoutDirty) {
            Layout();
        }
        else if (count) {
            auto atEnd = logs->AtEnd();
            for (size_t i = lines.size() - count; i < lines.size(); ++i) AppendToView(lines[i]);
            if (atEnd) logs->ScrollToEnd();
            logs->Refresh();
        }
        g.DrawNode(root.pointer);
        if (focusPending) {
            focusPending = false;
            if (input) input->SetFocus();
        }
    }

    bool Console::Build() {
        auto& g = *GameBase::instance;
        if (!g.defaultSkin || !g.defaultSkin->font || !g.uiTextInputRect.tex) return false;
        auto const& frame = g.uiTextInputRect;

        // Flat colors from the engine's 1x1 texture keep the console independent of the app skin art.
        auto flat = [&](S9Cfg& cfg, RGBA8 color) {
            cfg.frame = frame;
            cfg.center = { 0, 0, 1, 1 };
            cfg.textureScale = 1;
            cfg.color = color;
        };

        skin = MakeShared<Skin>(*g.defaultSkin);

        auto& sv = skin->scrollView.normal;
        flat(sv.background, cLogColor);
        sv.backgroundPaddings = {};
        sv.scrollBarWidth = 12.f;
        sv.scrollBarHeight = 12.f;
        sv.scrollBarHorizontalAlpha = 1.f;
        sv.scrollBarVerticalAlpha = 1.f;
        flat(sv.scrollBarTrack, cTrackColor);
        flat(sv.scrollBarThumb, cThumbColor);
        sv.scrollBarColorplus = 1.f;
        skin->scrollView.highlight = skin->scrollView.dark = sv;

        auto& ti = skin->textInput.normal;
        flat(ti.background, cInputColor);
        ti.paddings = { 8, 14, 8, 14 };
        ti.font = g.defaultSkin->font;
        ti.textColor = RGBA8_White;
        ti.placeholderColor = { 130, 140, 155, 255 };
        ti.caretColor = RGBA8_White;
        ti.selectionColor = { 45, 100, 180, 180 };
        ti.colorplus = 1.f;
        skin->textInput.highlight = skin->textInput.dark = ti;

        auto& button = skin->labelButton.normal;
        flat(button.background, cInputColor);
        button.paddings = {};
        button.font = g.defaultSkin->font;
        button.colorplus = 1.f;
        skin->labelButton.highlight = skin->labelButton.dark = button;
        flat(skin->labelButton.highlight.background, cTrackColor);

        root.Emplace()->InitRoot(g.scale);
        backdrop = root->Make<Image>();
        panel = root->Make<ConsolePanel>();
        logs = root->Make<LogView>();
        logs->SetSkin(skin);
        logs->SetFont(g.defaultSkin->font);
        input = root->Make<ConsoleInput>();
        input->SetSkin(skin);
        input->console = this;
        input->SetPlaceholder(U"输入命令 / Type a command...");
        input->onSubmit = [this](std::string const& text) { Submit(text); };
        copyButton = root->Make<LabelButton>();
        copyButton->SetSkin(skin);
        copyButton->Init(cZ + 3, 0, { 1, 0 }, fontSize).SetTextFTR("Copy");
        copyButton->onClicked = [this] { CopyToClipboard(); };
        layoutDirty = true;
        return true;
    }

    void Console::Layout() {
        layoutDirty = false;
        auto& g = *GameBase::instance;
        // Build() only sets the initial scale; follow window resizes like Scene::OnResize does.
        root->Resize(g.scale);
        auto width = std::min(std::max(g.size.x - cMargin * 2, 64.f), cMaxWidth);
        auto height = std::min(std::clamp(g.size.y * cHeightRatio, cMinHeight, cMaxHeight),
            std::max(64.f, g.size.y - cMargin * 2));
        auto inner = XY{ std::max(1.f, width - cPadding * 2), std::max(1.f, height - cPadding * 3 - cInputHeight) };
        auto panelSize = XY{ width, height };

        root->size = panelSize;
        root->anchor = { 0, 1 };
        // A root node's position is in world (physical) units; only its size and children
        // are design units scaled by root->scale. p7 is a design corner, so it would drift
        // away from the window corner as soon as scale != 1.
        root->position = { g.worldMinXY.x + cMargin * g.scale, g.worldMaxXY.y - cMargin * g.scale };
        backdrop->Init(cZ, { 0, 0 }, { 0, 0 }, g.uiTextInputRect, panelSize, false, ImageRadians::Zero, cPanelColor);
        panel->InitDerived<ConsolePanel>(cZ + 1, { 0, 0 }, { 0, 0 }, 1, panelSize);
        logs->Init(cZ + 2, { cPadding, height - cPadding }, { 0, 1 }, 1, inner, std::max(1, maxLines));
        auto copyWidth = std::min(cCopyWidth, inner.x * 0.5f);
        auto inputWidth = std::max(1.f, inner.x - copyWidth - cPadding);
        input->Init(cZ + 3, { cPadding, cPadding }, { 0, 0 }, { inputWidth, cInputHeight }, fontSize);
        copyButton->position = { width - cPadding, cPadding };
        copyButton->fixedSize = { copyWidth, cInputHeight };
        copyButton->fontSize = fontSize * (copyWidth / cCopyWidth);
        copyButton->FillTransRecursive();
        auto& copyText = copyButton->RefText();
        copyText.position = (copyButton->size - copyText.GetScaledSize()) * 0.5f;
        root->FillTransRecursive();
        Rebuild();
    }

    void Console::Rebuild() {
        if (!logs) return;
        logs->ClearLogs();
        for (auto const& line : lines) AppendToView(line);
        logs->ScrollToEnd();
        logs->Refresh();
    }

    void Console::AppendToView(Line const& line_) {
        // The layouter measures Unicode code points; malformed UTF-8 stops at the first bad byte.
        std::u32string text;
        StringU8ToU32(text, line_.text);
        auto const& color = cLevelColors[static_cast<size_t>(line_.level)];
        auto const lineHeight = fontSize * 1.4f;
        logs->Append([&](Layouter& layout) {
            layout.width -= 8.f;      // keep wrapped text clear of the scrollbar
            layout.LineHeight(lineHeight);
            layout.Text(line_.time, fontSize * 0.75f, lineHeight, cTimeColor)
                .Text(text, fontSize, lineHeight, color).EndLine();
        });
    }

    void Console::CopyToClipboard() {
        auto& g = *GameBase::instance;
        if (!g.wnd) return;
        std::string text;
        auto append = [&](std::deque<Line> const& entries) {
            for (auto const& line : entries) {
                text.append(line.time).append(line.text).push_back('\n');
            }
        };
        append(lines);
        {
            // Include output that has not reached Frame(), without consuming it.
            std::lock_guard lock(mutex);
            append(pending);
            text.append(partial);
        }
        g.wnd->SetClipboardText(text);
        if (input) input->SetFocus();
    }

    void Console::Submit(std::string const& text_) {
        auto self = SharedFromThis(this);      // onCommand may hide or replace the console
        auto begin = text_.find_first_not_of(" \t\r\n");
        if (begin == std::string::npos) {
            if (input) input->SetFocus();
            return;
        }
        auto end = text_.find_last_not_of(" \t\r\n");
        auto command = text_.substr(begin, end - begin + 1);
        if (history.empty() || history.back() != command) {
            history.push_back(command);
            if (history.size() > cMaxHistory) history.erase(history.begin());
        }
        historyIndex = -1;
        Write("> " + command + "\n", Level::Command);
        if (input) input->SetTextEx("");
        if (command == "clear") Clear();
        else if (onCommand) onCommand(command);
        if (input) input->SetFocus();
    }

    void Console::HistoryStep(int32_t dir_) {
        if (!input || history.empty()) return;
        auto last = static_cast<int32_t>(history.size());
        if (dir_ < 0) {
            if (historyIndex < 0) historyIndex = last;
            if (historyIndex > 0) --historyIndex;
        }
        else {
            if (historyIndex < 0) return;
            if (++historyIndex >= last) {
                historyIndex = -1;
                input->SetText("");
                return;
            }
        }
        input->SetText(history[historyIndex]);
    }

    int32_t ConsoleInput::OnKey(int32_t key_, int32_t action_, int32_t mods_) {
        if (console && action_ != GLFW_RELEASE) {
            if (key_ == GLFW_KEY_C && (mods_ & GLFW_MOD_CONTROL) && GetText32().empty()) {
                console->CopyToClipboard();
                return 1;
            }
            if (key_ == GLFW_KEY_UP || key_ == GLFW_KEY_DOWN) {
                console->HistoryStep(key_ == GLFW_KEY_UP ? -1 : 1);
                return 1;
            }
            if (key_ == GLFW_KEY_ESCAPE && action_ == GLFW_PRESS) {
                console->Hide();
                return 1;
            }
        }
        return TextInput::OnKey(key_, action_, mods_);
    }

    void ConsoleWrite(std::string_view text_) noexcept {
        try {
            std::string s(text_);
            for (auto& c : s) {
                if (!c) c = '^';
            }
            printf("%s", s.c_str());
            if (g_consoleCount.load(std::memory_order_acquire) > 0) {
                if (auto g = GameBase::instance; g && g->console) g->console->Write(s);
            }
        }
        catch (...) {
            // Diagnostics must never break the caller.
        }
    }

    void ConsoleWriteError(std::string_view text_) noexcept {
        try {
            if (g_consoleCount.load(std::memory_order_acquire) > 0) {
                if (auto g = GameBase::instance; g && g->console) g->console->Write(text_, Console::Level::Error);
            }
        }
        catch (...) {
            // Error reporting must never replace the original exception.
        }
    }

}
