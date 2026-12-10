#include "pch.h"
#include "game.h"

int32_t main(int argc, char** argv) {
    try {
        for (int i = 1; i < argc; ++i) {
            auto arg = std::string_view(argv[i]);
            if (arg == "--sdr") gg.outputConfig.mode = xx::DX11OutputMode::SDR;
            else if (arg == "--hdr") gg.outputConfig.mode = xx::DX11OutputMode::HDR;
            else if (arg == "--auto") gg.outputConfig.mode = xx::DX11OutputMode::Auto;
            else if (arg == "--vsync") gg.outputConfig.vsync = true;
            else if (arg == "--scene") {
                if (++i == argc) throw std::invalid_argument("--scene requires keymap, keymap_editor or joyanim");
                auto name = std::string_view(argv[i]);
                if (name != "keymap" && name != "keymap_editor" && name != "joyanim") throw std::invalid_argument("Unknown scene");
                gg.startInKeymapEditor = name == "keymap_editor";
                gg.startInJoyAnim = name == "joyanim";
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
                std::println("examples_joypad [--auto|--sdr|--hdr] [--vsync] [--seconds N]\n"
                    "  [--scene keymap|keymap_editor|joyanim] [--keymap-layout FILE]\n"
                    "Editor: drag labels/connector points, edit text, Ctrl+S saves, Esc returns.\n"
                    "Changes save automatically. Esc exits keymap.");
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
        std::println(std::cerr, "examples_joypad: {}", error.what());
    } catch (std::string const& error) {
        std::println(std::cerr, "examples_joypad: {}", error);
    } catch (...) {
        std::println(std::cerr, "examples_joypad: unknown failure");
    }
    return 1;
}
