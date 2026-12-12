#include "pch.h"
#include "game.h"
#include "meshing_smoke.h"

#if defined(_WIN32)
#include <windows.h>
#endif

// Windowed build: no console window is created. Output goes to the in-game console (press Ctrl+Shift+Tab)
// and to inherited stdout / stderr handles when the process was started with them.
static int32_t RunApp(int argc, char** argv) {
    try {
        for (int i = 1; i < argc; ++i) {
            auto arg = std::string_view(argv[i]);
            if (arg == "--smoke") {
                if (++i == argc) throw std::invalid_argument("--smoke requires an output directory");
                return RunMeshingSmoke(gg, std::filesystem::absolute(argv[i]));
            }
            if (arg == "--load-benchmark") {
                if (++i == argc) throw std::invalid_argument("--load-benchmark requires an output directory");
                return RunMeshingLoadBenchmark(gg, std::filesystem::absolute(argv[i]));
            }
            if (arg == "--sdr") gg.outputConfig.mode = xx::DX11OutputMode::SDR;
            else if (arg == "--hdr") gg.outputConfig.mode = xx::DX11OutputMode::HDR;
            else if (arg == "--auto") gg.outputConfig.mode = xx::DX11OutputMode::Auto;
            else if (arg == "--vsync") gg.outputConfig.vsync = true;
            else if (arg == "--wireframe") gg.startWireframe = true;
            else if (arg == "--auto-edit") gg.startAutoEdit = true;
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
                gg.CoutN("examples_meshing [--auto|--sdr|--hdr] [--vsync] [--wireframe] [--auto-edit] [--seconds N]\n"
                    "WASD move; Q/E down/up; Shift sprint; right-drag or arrows look.\n"
                    "Wheel changes speed; R resets view; Space toggles wireframe.\n"
                    "T toggles the center seam tower; F or the Auto edit button toggles continuous edits.\n"
                    "Terrain is 4096 x 512 x 4096; Tasks/Pending chunks/Discarded(total) show meshing progress.\n"
                    "Esc returns to menu/exits.\n"
                    "Ctrl+Shift+Tab shows or hides the in-game console.\n"
                    "--smoke DIRECTORY runs hidden GPU checks and saves readback images.\n"
                    "--load-benchmark DIRECTORY measures full-map initialization and meshing in a hidden window.");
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
                throw std::runtime_error("Resources are missing; rebuild examples_meshing to copy res beside the executable");
            }
            std::filesystem::current_path(directory);
        }
        return gg.Run();
    } catch (std::exception const& error) {
        gg.CoutN(std::format("examples_meshing: {}", error.what()));
    } catch (std::string const& error) {
        gg.CoutN(std::format("examples_meshing: {}", error));
    } catch (...) {
        gg.CoutN("examples_meshing: unknown failure");
    }
    return 1;
}

#if defined(_WIN32)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return xx::WinMainUtf8(RunApp); }
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return xx::WinMainUtf8(RunApp); }
#else
int32_t main(int argc, char** argv) { return RunApp(argc, argv); }
#endif
