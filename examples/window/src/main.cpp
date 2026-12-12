#include "pch.h"
#include "game.h"
#include "render_smoke.h"
#include "ui_input_smoke.h"

#if defined(_WIN32)
#include <windows.h>
#endif

// Windowed build: no console window is created. Output goes to the in-game console (press Ctrl+Shift+Tab)
// and to inherited stdout / stderr handles when the process was started with them.
static int32_t RunApp(int argc, char** argv) {
	for (int i = 1; i < argc; ++i) {
		if (std::string_view(argv[i]) == "--triangle") return RunRenderSmoke(argc, argv);
		if (std::string_view(argv[i]) == "--ui-input-smoke") return ui_input_smoke::Run(gg);
	}
	for (int i = 1; i < argc; ++i) {
		auto arg = std::string_view(argv[i]);
		if (arg == "--sdr") gg.outputConfig.mode = xx::DX11OutputMode::SDR;
		else if (arg == "--hdr") gg.outputConfig.mode = xx::DX11OutputMode::HDR;
		else if (arg == "--auto") gg.outputConfig.mode = xx::DX11OutputMode::Auto;
		else if (arg == "--vsync") gg.outputConfig.vsync = true;
		else if (arg == "--test") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithHDR = true;
			gg.startWithUI = false;
			gg.startWithColorPicker = false;
			gg.startWithFrames = false;
			gg.startWithGpuFrames = false;
			gg.startWithModelViewer = false;
		}
		else if (arg == "--colorpicker") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithColorPicker = true;
			gg.startWithUI = false;
			gg.startWithHDR = false;
			gg.startWithFrames = false;
			gg.startWithGpuFrames = false;
			gg.startWithModelViewer = false;
		}
		else if (arg == "--ui") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithUI = true;
			gg.startWithHDR = false;
			gg.startWithFrames = false;
			gg.startWithGpuFrames = false;
			gg.startWithModelViewer = false;
		}
		else if (arg == "--frames") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithFrames = true;
			gg.startWithUI = false;
			gg.startWithHDR = false;
			gg.startWithGpuFrames = false;
			gg.startWithModelViewer = false;
		}
		else if (arg == "--gpu-frames") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithGpuFrames = true;
			gg.startWithFrames = false;
			gg.startWithUI = false;
			gg.startWithHDR = false;
			gg.startWithModelViewer = false;
		}
		else if (arg == "--model-viewer") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithModelViewer = true;
			gg.startWithGpuFrames = false;
			gg.startWithFrames = false;
			gg.startWithUI = false;
			gg.startWithHDR = false;
		}
		else if (arg == "--spreadsheet") {
			gg.startWithUIWindow = false;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = true;
			gg.startWithModelViewer = false;
			gg.startWithGpuFrames = false;
			gg.startWithFrames = false;
			gg.startWithUI = false;
			gg.startWithHDR = false;
		}
		else if (arg == "--chat") {
			gg.startWithUIWindow = false;
			gg.startWithChat = true;
			gg.startWithSpreadsheet = false;
			gg.startWithModelViewer = false;
			gg.startWithGpuFrames = false;
			gg.startWithFrames = false;
			gg.startWithUI = false;
			gg.startWithHDR = false;
		}
		else if (arg == "--ui-window") {
			gg.startWithUIWindow = true;
			gg.startWithChat = false;
			gg.startWithSpreadsheet = false;
			gg.startWithModelViewer = false;
			gg.startWithGpuFrames = false;
			gg.startWithFrames = false;
			gg.startWithUI = false;
			gg.startWithColorPicker = false;
			gg.startWithHDR = false;
		}
		else if (arg == "--seconds") {
			if (++i >= argc) {
				gg.CoutN("--seconds requires a positive duration in seconds");
				return 1;
			}
			auto duration = std::string_view(argv[i]);
			auto start = duration.find_first_not_of(" \t\n\r\f\v");
			if (start != std::string_view::npos) duration.remove_prefix(start);
			if (duration.starts_with('+')) duration.remove_prefix(1);
			auto numberFormat = std::chars_format::general;
			if (duration.starts_with("0x") || duration.starts_with("0X")) {
				duration.remove_prefix(2);
				numberFormat = std::chars_format::hex;
			}
			auto [end, error] = std::from_chars(duration.data(), duration.data() + duration.size(), gg.runSeconds, numberFormat);
			if (error != std::errc{} || end != duration.data() + duration.size()
				|| !std::isfinite(gg.runSeconds) || gg.runSeconds <= 0) {
				gg.CoutN(std::format("Invalid --seconds value: {}", argv[i]));
				return 1;
			}
		}
		else if (arg == "--help") {
			gg.CoutN("examples_window [--auto|--sdr|--hdr] [--vsync] [--test|--ui|--ui-window|--colorpicker|--frames|--gpu-frames|--model-viewer|--spreadsheet|--chat] [--seconds N]\n"
				"Defaults: Auto, VSync off, paper white 203 nits, main menu.\n"
				"--test opens the HDR scene with steady sample-only patches.\n"
				"--ui opens UI controls; --colorpicker opens the ColorPicker test scene; --frames opens the CPU FBX demo; --gpu-frames opens the D3D11 FBX demo; --model-viewer opens the mage model stand.\n"
				"--ui-window opens overlapping windows with a TaskBar that docks to any edge, embedded test scenes and a modal option.\n"
				"--spreadsheet opens an Excel-style dense spreadsheet.\n"
				"--chat opens a chat demo with timestamped messages and automatic text wrapping.\n"
				"The last --test/--ui/--ui-window/--colorpicker/--frames/--gpu-frames/--model-viewer/--spreadsheet/--chat option wins.\n"
				"Esc closes an open UI popup or cancels cell editing, otherwise returns to the main menu; Esc in the menu exits.\n"
				"Ctrl+Shift+Tab shows or hides the in-game console.\n"
				"--triangle forwards all arguments to RunRenderSmoke.\n"
				"--ui-input-smoke checks UI hover priority and capture without creating a window.");
			return 0;
		}
		else {
			gg.CoutN(std::format("Unknown option: {} (use --help)", argv[i]));
			return 1;
		}
	}
	gg.CoutN(std::format("Output request={} vsync={} white={:.0f} nits start={} seconds={:.2f}",
		xx::DX11OutputModeName(gg.outputConfig.mode), gg.outputConfig.vsync ? "on" : "off",
		gg.outputConfig.paperWhiteNits, gg.startWithUIWindow ? "Window" : gg.startWithChat ? "chat" : gg.startWithSpreadsheet ? "spreadsheet" : gg.startWithModelViewer ? "model viewer" : gg.startWithGpuFrames ? "GPU FBX frames" : gg.startWithFrames ? "FBX frames" : gg.startWithUI ? "UI" : gg.startWithColorPicker ? "colorpicker" : gg.startWithHDR ? "HDR" : "menu", gg.runSeconds));
	return gg.Run();
}

#if defined(_WIN32)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return xx::WinMainUtf8(RunApp); }
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return xx::WinMainUtf8(RunApp); }
#else
int32_t main(int argc, char** argv) { return RunApp(argc, argv); }
#endif
