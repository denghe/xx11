#include "pch.h"
#include "game.h"

#if defined(_WIN32)
#include <windows.h>
#endif

// Windowed build: no console window is created. Output goes to the in-game console (press Ctrl+Shift+Tab)
// and to inherited stdout / stderr handles when the process was started with them.
static int32_t RunApp(int argc, char** argv) {
    try {
        for (int i = 1; i < argc; ++i) {
            auto arg = std::string_view(argv[i]);
            if (arg == "--sdr") gg.outputConfig.mode = xx::DX11OutputMode::SDR;
            else if (arg == "--hdr") gg.outputConfig.mode = xx::DX11OutputMode::HDR;
            else if (arg == "--auto") gg.outputConfig.mode = xx::DX11OutputMode::Auto;
            else if (arg == "--vsync") gg.outputConfig.vsync = true;
            else if (arg == "--scene") {
                if (++i == argc) throw std::invalid_argument("--scene requires keymap, keymap_editor, joyanim, border_s9_test, s9b_test, settings or menu");
                auto name = std::string_view(argv[i]);
                if (name != "keymap" && name != "keymap_editor" && name != "joyanim" && name != "border_s9_test"
                    && name != "s9b_test" && name != "settings" && name != "menu") throw std::invalid_argument("Unknown scene");
                gg.startInKeymap = name == "keymap";
                gg.startInKeymapEditor = name == "keymap_editor";
                gg.startInJoyAnim = name == "joyanim";
                gg.startInBorderS9Test = name == "border_s9_test";
                gg.startInS9BTest = name == "s9b_test";
                gg.startInSettings = name == "settings";
            }
            else if (arg == "--keymap-layout") {
                if (++i == argc) throw std::invalid_argument("--keymap-layout requires a path");
                auto path = std::string_view(argv[i]);
                gg.keymapLayoutFile = std::filesystem::absolute(std::filesystem::path(
                    std::u8string_view(reinterpret_cast<char8_t const*>(path.data()), path.size())));
            }
            else if (arg == "--seconds") {
                if (++i == argc) throw std::invalid_argument("--seconds requires a positive number");
                auto value = std::string_view(argv[i]);
                auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), gg.runSeconds);
                if (error != std::errc{} || end != value.data() + value.size()
                    || !std::isfinite(gg.runSeconds) || gg.runSeconds <= 0) {
                    throw std::invalid_argument("--seconds requires a positive finite number");
                }
            }
            else if (arg == "--help") {
                gg.CoutN("examples_joypad [--auto|--sdr|--hdr] [--vsync] [--seconds N]\n"
                    "  [--scene keymap|keymap_editor|joyanim|border_s9_test|s9b_test|settings|menu] [--keymap-layout FILE]\n"
                    "Starts at the menu unless --scene is given. Esc returns to the menu, Esc in the menu exits.\n"
                    "Editor: drag labels/connector points, edit text, Ctrl+S saves, Esc returns.\n"
                    "Keymap changes save automatically. Settings are a temporary UI preview.\n"
                    "Ctrl+Shift+Tab shows or hides the in-game console.");
                return 0;
            }
            else throw std::invalid_argument(std::format("Unknown option: {} (use --help)", arg));
        }
        // Prefer the caller's resource directory, then the copy beside the executable.
        if (!std::filesystem::is_regular_file("res/tp_base.png")) {
            std::wstring executable(32768, L'\0');
            auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
            if (!length || length >= executable.size()) throw std::runtime_error("Cannot resolve executable directory");
            executable.resize(length);
            auto directory = std::filesystem::path(executable).parent_path();
            if (!std::filesystem::is_regular_file(directory / "res/tp_base.png")) {
                throw std::runtime_error("Resources are missing; rebuild examples_joypad to copy res beside the executable");
            }
            std::filesystem::current_path(directory);
        }
        return gg.Run();
    } catch (std::exception const& error) {
        gg.CoutN(std::format("examples_joypad: {}", error.what()));
    } catch (std::string const& error) {
        gg.CoutN(std::format("examples_joypad: {}", error));
    } catch (...) {
        gg.CoutN("examples_joypad: unknown failure");
    }
    return 1;
}

#if defined(_WIN32)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return xx::WinMainUtf8(RunApp); }
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return xx::WinMainUtf8(RunApp); }
#else
int32_t main(int argc, char** argv) { return RunApp(argc, argv); }
#endif
