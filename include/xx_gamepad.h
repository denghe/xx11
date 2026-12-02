#pragma once
#include <cstdint>

namespace xx {

// Fixed GLFW-compatible order, without a dependency on GLFW headers:
// buttons: A, B, X, Y, left/right bumper, back, start, guide,
//          left/right thumb, dpad up/right/down/left.
// axes: left X/Y, right X/Y, left/right trigger.  All axes use [-1, 1];
//       negative Y is up and a released trigger is -1.  No dead zone is applied.
struct GamepadState {
    uint8_t buttons[15]{};
    float axes[6]{};
};

// All calls except DeviceChanged belong to the window/event thread.
// nativeHwnd must be a live HWND.  Registers HID notifications with that window,
// loads the available XInput/DirectInput backends, enumerates and samples devices.
// Missing one backend is nonfatal; missing both or notification failure is fatal.
// Repeating Init with the same HWND succeeds; terminate before changing HWND.
// Link this module only against the usual Win32 user32/kernel32 libraries;
// XInput, DirectInput and their GUIDs do not require import libraries.
bool GamepadInit(void* nativeHwnd);
void GamepadTerminate();

// Poll samples connected devices and handles pending device enumeration.
// Query functions read this cache; Init makes existing devices immediately visible.
void GamepadPoll();

// Safe in WM_DEVICECHANGE: only sets an atomic flag, with no COM calls or enumeration.
void GamepadDeviceChanged();

// jid is a logical slot in [0, 15].  Present includes unmapped devices.
// Name returns the mapping name, or nullptr for absent/unmapped devices.
// Its pointer remains valid until terminate, disconnection or a mapping update.
bool GamepadPresent(int jid);
char const* GamepadName(int jid);

// Returns false for an absent/unmapped device or failed sample; clears state on failure.
bool GamepadGetState(int jid, GamepadState& state);

// Optional explicit, offline mapping update after Init.  Accepted lines are applied
// independently; a rejected replacement leaves the previous GUID entry intact.
// Returns true iff no lines were rejected.  Comments and empty lines are skipped.
// Supports bN/aN/hH.mask, input +/- half axes and axis inversion (~).
// Output +/- modifiers and unknown fields are rejected.  SDL's extra buttons
// (paddle1..4, touchpad, misc1..6) are syntax-checked but omitted from the fixed ABI.
// No claim is made to support the complete SDL mapping language.
bool GamepadUpdateMappingsFromText(char const* text, int* accepted = nullptr,
                                  int* rejected = nullptr);

// Accumulated diagnostics for unavailable DLLs/symbols, notification failures and
// rejected mappings.  Does not require a debugger or a logging dependency.
// Pointer remains valid until the next operation that changes diagnostics.
char const* GamepadDiagnostics();

}
