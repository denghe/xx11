#include "pch.h"
#include "game.h"
#include "snake_motion.h"

#if defined(_WIN32)
#include <windows.h>
#endif

// Windowed build: no console window is created. Output goes to the in-game console (press Ctrl+Shift+Tab)
// and to inherited stdout / stderr handles when the process was started with them.
static int32_t RunApp(int argc, char** argv) {
    try {
#if defined(_WIN32)
        // The silent launcher supplies this only to its child. Check before gg.Run creates a window.
        wchar_t expectedDesktop[256]{}, actualDesktop[256]{};
        auto expectedLength = GetEnvironmentVariableW(L"XX11_SILENT_DESKTOP", expectedDesktop, 256);
        if (expectedLength) {
            DWORD needed{};
            if (expectedLength >= 256 || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),
                    UOI_NAME, actualDesktop, sizeof(actualDesktop), &needed)
                || std::wstring_view{actualDesktop} != std::wstring_view{expectedDesktop, expectedLength}) {
                throw std::runtime_error("Silent desktop verification failed before window creation");
            }
            std::string desktopName(expectedLength * 4, '\0');
            auto nameLength = WideCharToMultiByte(CP_UTF8, 0, actualDesktop, int(expectedLength),
                desktopName.data(), int(desktopName.size()), nullptr, nullptr);
            if (!nameLength) throw std::runtime_error("Cannot encode silent desktop name");
            desktopName.resize(nameLength);
            gg.CoutN(std::format("Silent desktop verified before window creation: PID={} TID={} desktop={}",
                GetCurrentProcessId(), GetCurrentThreadId(), desktopName));
            xx::CoutFlush();
        }
#endif
        for (int i = 1; i < argc; ++i) {
            auto arg = std::string_view(argv[i]);
            if (arg == "--sdr") gg.outputConfig.mode = xx::DX11OutputMode::SDR;
            else if (arg == "--hdr") gg.outputConfig.mode = xx::DX11OutputMode::HDR;
            else if (arg == "--auto") gg.outputConfig.mode = xx::DX11OutputMode::Auto;
            else if (arg == "--vsync") gg.outputConfig.vsync = true;
            else if (arg == "--snake") gg.startWithSnake = true;
            else if (arg == "--snake-smoke") gg.startWithSnake = gg.snakeSmoke = true;
            else if (arg == "--tracks") {
                auto message = std::format("--tracks requires an integer from {} to {}",
                    snake::TrackSet::MinTracks, snake::TrackSet::MaxTracks);
                if (++i == argc) throw std::invalid_argument(message);
                auto value = std::string_view(argv[i]);
                auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), gg.snakeTrackCount);
                if (error != std::errc{} || end != value.data() + value.size()
                    || gg.snakeTrackCount < snake::TrackSet::MinTracks
                    || gg.snakeTrackCount > snake::TrackSet::MaxTracks) {
                    throw std::invalid_argument(message);
                }
                gg.startWithSnake = true;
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
                gg.CoutN(std::format("examples_phys [--auto|--sdr|--hdr] [--vsync] [--snake] [--tracks N] [--snake-smoke] [--seconds N]\n"
                    "--snake opens the multi-track snake scene. Esc: menu / exit from menu.\n"
                    "--tracks N opens the scene with {} to {} overlapping tracks (default: {}), one snake each.\n"
                    "--snake-smoke checks snake UI bindings internally, then exits.\n"
                    "Ctrl+Shift+Tab shows or hides the in-game console.",
                    snake::TrackSet::MinTracks, snake::TrackSet::MaxTracks, snake::TrackSet::DefaultTracks));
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
                throw std::runtime_error("Resources are missing; rebuild examples_phys to copy res beside the executable");
            }
            std::filesystem::current_path(directory);
        }
        return gg.Run();
    } catch (std::exception const& error) {
        gg.CoutN(std::format("examples_phys: {}", error.what()));
    } catch (std::string const& error) {
        gg.CoutN(std::format("examples_phys: {}", error));
    } catch (...) {
        gg.CoutN("examples_phys: unknown failure");
    }
    return 1;
}

#if defined(_WIN32)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return xx::WinMainUtf8(RunApp); }
#else
int32_t main(int argc, char** argv) { return RunApp(argc, argv); }
#endif
