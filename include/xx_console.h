#pragma once
#include <mutex>
#include "xx_ui_logview.h"
#include "xx_ui_textinput.h"
#include "xx_ui_image.h"
#include "xx_ui_labelbutton.h"

namespace xx {

    struct Console;

    // Console command line. Up / Down browse the submitted history; Esc hides the console.
    struct ConsoleInput : TextInput {
        Console* console{};
        int32_t OnKey(int32_t key_, int32_t action_, int32_t mods_) override;
    };

    // Mouse blocker covering the console panel, so clicks do not reach the scene below.
    struct ConsolePanel : MouseEventHandlerNode {
        static constexpr uint32_t cTypeId{ 0x00000911 };
        int32_t OnMouseDown(int32_t) override { return 1; }
        int32_t OnMouseMove() override { return 1; }
    };

    // In-game console overlay. The instance lives in GameBase::console and is drawn
    // on top of the current scene; GameBase toggles it with Ctrl+Shift+Tab (consoleToggleKey / consoleToggleMods).
    // SetDefaults optionally snapshots the three console controls before first use.
    //
    // Output: GameBase::Cout / CoutN / CoutFormat / CoutNFormat, the global xx::Cout
    // family and xx::LogError all end up here through Console::Write.
    // Input: the bottom line submits a command to onCommand ("clear" empties the log).
    //
    // Must be owned by a Shared<Console> (GameBase does that). All members except
    // Write belong to the UI thread.
    struct Console {
        enum class Level : uint8_t {
            Info,       // ordinary output
            Command,    // echoed command line
            Error,      // xx::LogError
            System      // console's own notices
        };

        // ---- settings: assign before the console is first shown ----
        int32_t maxLines{ 1000 };                                  // retained lines, also the LogView capacity
        float fontSize{ 22.f };                                    // design units
        std::function<void(std::string const&)> onCommand;          // called after a non-empty line is submitted

        // ---- state ----
        bool visible{};

        Console();
        ~Console();

        // Append text from any thread. Lines are split on '\n'; a trailing partial
        // line is kept until the next write. Never throws.
        void Write(std::string_view text_, Level level_ = Level::Info) noexcept;

        void SetDefaults(UIDefaults const& cfg);
        void Clear();
        void Show();
        void Hide();
        void Toggle() { if (visible) Hide(); else Show(); }

        // Called after the user's Update(), including frames without drawing.
        void Update();
        // Submit the prepared console without changing layout or input state.
        void Draw();
        // Compatibility helper for callers that still perform both phases together.
        void Frame();
        // Called by GameBase after the window size changed; applied on the next Update().
        void OnResize() { layoutDirty = true; }

    private:
        friend struct ConsoleInput;

        struct Line {
            std::string time;       // "[HH:MM:SS] "
            std::string text;       // UTF-8, control characters removed
            Level level{ Level::Info };
        };

        std::mutex mutex;                           // guards pending, partial and partialLevel
        std::string partial;
        Level partialLevel{ Level::Info };
        std::deque<Line> pending;                   // finished lines waiting for the UI thread
        std::deque<Line> lines;                     // UI history, oldest first
        std::vector<std::string> history;           // submitted commands, oldest first
        int32_t historyIndex{ -1 };                 // -1: not browsing
        Shared<BMFont> font;
        LabelButtonDefaults copyDefaults;
        TextInputDefaults inputDefaults;
        ScrollViewDefaults logDefaults;
        Shared<Node> root;
        Shared<Image> backdrop;
        Shared<ConsolePanel> panel;
        Shared<LogView> logs;
        Shared<ConsoleInput> input;
        Shared<LabelButton> copyButton;
        bool layoutDirty{}, focusPending{};

        void Emit(std::string text_, Level level_);
        bool Build();
        void Layout();
        void Rebuild();
        void AppendToView(Line const& line_);
        void CopyToClipboard();
        void Submit(std::string const& text_);
        void HistoryStep(int32_t dir_);
    };

}
