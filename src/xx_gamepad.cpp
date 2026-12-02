//========================================================================
// GLFW 3.6 Win32 - www.glfw.org
//------------------------------------------------------------------------
// Copyright (c) 2002-2006 Marcus Geelnard
// Copyright (c) 2006-2019 Camilla Löwy <elmindreda@glfw.org>
//
// This software is provided 'as-is', without any express or implied
// warranty. In no event will the authors be held liable for any damages
// arising from the use of this software.
//
// Permission is granted to anyone to use this software for any purpose,
// including commercial applications, and to alter it and redistribute it
// freely, subject to the following restrictions:
//
// 1. The origin of this software must not be misrepresented; you must not
//    claim that you wrote the original software. If you use this software
//    in a product, an acknowledgment in the product documentation would
//    be appreciated but is not required.
//
// 2. Altered source versions must be plainly marked as such, and must not
//    be misrepresented as being the original software.
//
// 3. This notice may not be removed or altered from any source
//    distribution.
//
//========================================================================
// Altered source, 2026: standalone xx gamepad implementation, derived from
// glfw/src/win32_joystick.c, input.c (mapping portions), win32_init.c and
// win32_platform.h at local GLFW commit 82403e14c20d583ac1a7d59c030f52dd4b6cdc6f.
// Replaces GLFW allocation, globals, callbacks, windowing and DLL helpers with
// an owned device/mapping context.  No GLFW headers, symbols or library links.
// Adds strict mapping validation, bounded DIJOYSTATE objects, cached polling,
// deferred hotplug enumeration, system-directory DLL loading and diagnostics.

#include "xx_gamepad.h"
#include "../deps/xx_gamepad_mappings.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32) && !defined(XX_GAMEPAD_NO_WIN32)
#define XX_GAMEPAD_WINDOWS 1
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <dinput.h>
#include <xinput.h>
#include <dbt.h>
#ifndef DIDFT_OPTIONAL
#define DIDFT_OPTIONAL 0x80000000
#endif
#ifndef XINPUT_CAPS_WIRELESS
#define XINPUT_CAPS_WIRELESS 0x0002
#endif
#else
#define XX_GAMEPAD_WINDOWS 0
#endif

namespace xx {
namespace gamepad_detail {

constexpr int SlotCount = 16;
constexpr int ButtonCount = 15;
constexpr int AxisCount = 6;
constexpr size_t MaxMappingLine = 4096;

enum class ElementType { None, Axis, Button, Hat };
struct Element {
    ElementType type{};
    unsigned index{};
    unsigned mask{};
    int scale{1};
    int offset{};
};
struct Mapping {
    std::string guid;
    std::string name;
    std::array<Element, ButtonCount> buttons{};
    std::array<Element, AxisCount> axes{};
};
struct RawState {
    std::vector<float> axes;
    std::vector<uint8_t> buttons;
    std::vector<uint8_t> hats;
};

enum class ParseResult { Ok, Invalid, OutputModifier, Platform, UnknownField };

char const* ParseReason(ParseResult result) {
    switch (result) {
    case ParseResult::Ok: return "accepted";
    case ParseResult::OutputModifier: return "output half-axis modifiers are unsupported";
    case ParseResult::Platform: return "platform is not Windows";
    case ParseResult::UnknownField: return "unsupported SDL field";
    default: return "invalid mapping syntax";
    }
}

bool Number(std::string_view text, unsigned& value, unsigned limit) {
    if (text.empty()) return false;
    value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        unsigned digit = unsigned(c - '0');
        if (digit > limit || value > (limit - digit) / 10) return false;
        value = value * 10 + digit;
    }
    return true;
}

bool Hex(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
               (c >= 'A' && c <= 'F');
    });
}

std::string NormalizeGuid(std::string_view text) {
    std::string guid(text);
    for (char& c : guid) if (c >= 'A' && c <= 'F') c += 'a' - 'A';
    // Retain GLFW's compatibility conversion for older Windows SDL GUIDs.
    if (guid.size() == 32 && guid.compare(20, 12, "504944564944") == 0)
        guid = "03000000" + guid.substr(0, 4) + "0000" + guid.substr(4, 4) + "000000000000";
    return guid;
}

bool ParseElement(std::string_view value, Element& element) {
    element = {};
    int minimum = -1, maximum = 1;
    bool half = false;
    if (!value.empty() && (value.front() == '+' || value.front() == '-')) {
        half = true;
        if (value.front() == '+') minimum = 0;
        else maximum = 0;
        value.remove_prefix(1);
    }
    if (value.size() < 2) return false;
    char type = value.front();
    value.remove_prefix(1);
    if (type == 'a') {
        bool inverted = !value.empty() && value.back() == '~';
        if (inverted) value.remove_suffix(1);
        if (!Number(value, element.index, 255)) return false;
        element.type = ElementType::Axis;
        element.scale = 2 / (maximum - minimum);
        element.offset = -(maximum + minimum);
        if (inverted) {
            element.scale = -element.scale;
            element.offset = -element.offset;
        }
        return true;
    }
    if (half) return false;
    if (type == 'b') {
        element.type = ElementType::Button;
        return Number(value, element.index, 255);
    }
    if (type == 'h') {
        size_t dot = value.find('.');
        if (dot == std::string_view::npos ||
            !Number(value.substr(0, dot), element.index, 15) ||
            !Number(value.substr(dot + 1), element.mask, 15) || !element.mask)
            return false;
        element.type = ElementType::Hat;
        return true;
    }
    return false;
}

ParseResult ParseMapping(std::string_view line, Mapping& output) {
    if (line.size() > MaxMappingLine) return ParseResult::Invalid;
    for (unsigned char c : line) if (c < 32 || c == 127) return ParseResult::Invalid;
    size_t first = line.find(',');
    size_t second = first == std::string_view::npos ? first : line.find(',', first + 1);
    if (first != 32 || second == std::string_view::npos || !Hex(line.substr(0, first)))
        return ParseResult::Invalid;
    auto name = line.substr(first + 1, second - first - 1);
    if (name.empty() || name.size() >= 128) return ParseResult::Invalid;

    Mapping mapping;
    mapping.guid = NormalizeGuid(line.substr(0, first));
    mapping.name = std::string(name);
    constexpr char const* buttonNames[] = {
        "a", "b", "x", "y", "leftshoulder", "rightshoulder", "back", "start",
        "guide", "leftstick", "rightstick", "dpup", "dpright", "dpdown", "dpleft"
    };
    constexpr char const* axisNames[] = {
        "leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger"
    };
    constexpr char const* extraNames[] = {
        "paddle1", "paddle2", "paddle3", "paddle4", "touchpad",
        "misc1", "misc2", "misc3", "misc4", "misc5", "misc6"
    };
    std::vector<std::string_view> seen;
    bool anyInput = false;
    for (size_t begin = second + 1; begin < line.size();) {
        size_t end = line.find(',', begin);
        if (end == std::string_view::npos) end = line.size();
        auto field = line.substr(begin, end - begin);
        begin = end + 1;
        if (field.empty()) continue;
        if (field.front() == '+' || field.front() == '-') return ParseResult::OutputModifier;
        size_t colon = field.find(':');
        if (colon == std::string_view::npos) return ParseResult::Invalid;
        auto key = field.substr(0, colon);
        auto value = field.substr(colon + 1);
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) return ParseResult::Invalid;
        seen.push_back(key);
        if (key == "platform") {
            if (value != "Windows") return ParseResult::Platform;
            continue;
        }
        // This metadata has no effect on the 32-character GLFW GUID lookup.
        if (key == "crc") {
            if (value.size() != 4 || !Hex(value)) return ParseResult::Invalid;
            continue;
        }
        Element* target = nullptr;
        for (int i = 0; i < ButtonCount; ++i) if (key == buttonNames[i]) target = &mapping.buttons[i];
        for (int i = 0; i < AxisCount; ++i) if (key == axisNames[i]) target = &mapping.axes[i];
        Element extra;
        if (!target) {
            for (auto extraName : extraNames) if (key == extraName) target = &extra;
        }
        if (!target) return ParseResult::UnknownField;
        if (!ParseElement(value, *target)) return ParseResult::Invalid;
        if (target != &extra) anyInput = true;
    }
    if (!anyInput) return ParseResult::Invalid;
    output = std::move(mapping);
    return ParseResult::Ok;
}

bool ValidElement(Element const& element, RawState const& raw) {
    switch (element.type) {
    case ElementType::Axis: return element.index < raw.axes.size();
    case ElementType::Button: return element.index < raw.buttons.size();
    case ElementType::Hat: return element.index < raw.hats.size();
    default: return true;
    }
}

bool ValidMapping(Mapping const& mapping, RawState const& raw) {
    for (auto const& e : mapping.buttons) if (!ValidElement(e, raw)) return false;
    for (auto const& e : mapping.axes) if (!ValidElement(e, raw)) return false;
    return true;
}

bool Convert(Mapping const& mapping, RawState const& raw, GamepadState& state) {
    state = {};
    if (!ValidMapping(mapping, raw)) return false;
    for (int i = 0; i < ButtonCount; ++i) {
        auto const& e = mapping.buttons[i];
        if (e.type == ElementType::Axis) {
            float value = raw.axes[e.index] * float(e.scale) + float(e.offset);
            // Preserve GLFW's full-axis and signed half-axis button threshold.
            state.buttons[i] = uint8_t((e.offset < 0 || (!e.offset && e.scale > 0)) ?
                                       value >= 0.f : value <= 0.f);
        } else if (e.type == ElementType::Hat) {
            state.buttons[i] = uint8_t((raw.hats[e.index] & e.mask) != 0);
        } else if (e.type == ElementType::Button) {
            state.buttons[i] = raw.buttons[e.index] ? 1 : 0;
        }
    }
    for (int i = 0; i < AxisCount; ++i) {
        auto const& e = mapping.axes[i];
        if (e.type == ElementType::Axis) {
            float value = raw.axes[e.index] * float(e.scale) + float(e.offset);
            state.axes[i] = std::max(-1.f, std::min(value, 1.f));
        } else if (e.type == ElementType::Hat) {
            state.axes[i] = (raw.hats[e.index] & e.mask) ? 1.f : -1.f;
        } else if (e.type == ElementType::Button) {
            state.axes[i] = raw.buttons[e.index] ? 1.f : -1.f;
        }
    }
    return true;
}

float NormalizeAxis(int32_t value) {
    return std::max(-1.f, std::min((float(value) + .5f) / 32767.5f, 1.f));
}

uint8_t HatFromPov(uint32_t value) {
    constexpr uint8_t states[] = {1, 3, 2, 6, 4, 12, 8, 9, 0};
    unsigned index = (value & 0xffffu) / 4500u;
    return states[index > 8 ? 8 : index];
}

void DecodeXInput(uint16_t buttons, int16_t lx, int16_t ly, int16_t rx,
                  int16_t ry, uint8_t lt, uint8_t rt, RawState& raw) {
    raw.axes = {NormalizeAxis(lx), -NormalizeAxis(ly), NormalizeAxis(rx),
                -NormalizeAxis(ry), float(lt) / 127.5f - 1.f, float(rt) / 127.5f - 1.f};
    constexpr uint16_t masks[] = {0x1000, 0x2000, 0x4000, 0x8000, 0x0100,
                                0x0200, 0x0020, 0x0010, 0x0040, 0x0080};
    raw.buttons.resize(10);
    for (unsigned i = 0; i < 10; ++i) raw.buttons[i] = uint8_t((buttons & masks[i]) != 0);
    uint8_t hat = uint8_t(((buttons & 1) ? 1 : 0) | ((buttons & 8) ? 2 : 0) |
                          ((buttons & 2) ? 4 : 0) | ((buttons & 4) ? 8 : 0));
    if ((hat & 10) == 10) hat = uint8_t(hat & 5u);
    if ((hat & 5) == 5) hat = uint8_t(hat & 10u);
    raw.hats.assign(1, hat);
}

std::string DInputGuid(uint32_t product, bool pidvid, std::string const& name) {
    char guid[33];
    if (pidvid) {
        std::snprintf(guid, sizeof(guid), "03000000%02x%02x0000%02x%02x000000000000",
                      unsigned(product & 255), unsigned((product >> 8) & 255),
                      unsigned((product >> 16) & 255), unsigned((product >> 24) & 255));
    } else {
        unsigned char bytes[11]{};
        std::memcpy(bytes, name.data(), std::min(name.size(), sizeof(bytes)));
        // Zero padding and unsigned bytes also handle short and UTF-8 names safely.
        std::snprintf(guid, sizeof(guid), "05000000%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x00",
                      unsigned(bytes[0]), unsigned(bytes[1]), unsigned(bytes[2]), unsigned(bytes[3]),
                      unsigned(bytes[4]), unsigned(bytes[5]), unsigned(bytes[6]), unsigned(bytes[7]),
                      unsigned(bytes[8]), unsigned(bytes[9]), unsigned(bytes[10]));
    }
    return guid;
}

std::string XInputGuid(unsigned subtype) {
    char guid[33];
    std::snprintf(guid, sizeof(guid), "78696e707574%02x000000000000000000", subtype & 255);
    return guid;
}

enum class ObjectType { Axis, Slider, Button, Pov };
struct Object { ObjectType type{}; unsigned offset{}; };
bool ObjectLess(Object const& first, Object const& second) {
    if (first.type != second.type) return first.type < second.type;
    return first.offset < second.offset;
}

struct Device {
    bool connected{};
    bool sampled{};
    bool seen{};
    std::string name;
    std::string guid;
    int mapping{-1};
    RawState raw;
#if XX_GAMEPAD_WINDOWS
    IDirectInputDevice8W* dinput{};
    GUID instance{};
    DWORD xindex{};
    std::vector<Object> objects;
#endif
};

struct Context {
    bool initialized{};
    std::atomic<bool> pending{false};
    std::string diagnostics;
    std::vector<Mapping> mappings;
    std::array<Device, SlotCount> devices{};
#if XX_GAMEPAD_WINDOWS
    HWND window{};
    HDEVNOTIFY notification{};
    HMODULE xinputLibrary{}, dinputLibrary{};
    DWORD (WINAPI* getCapabilities)(DWORD, DWORD, XINPUT_CAPABILITIES*){};
    DWORD (WINAPI* getState)(DWORD, XINPUT_STATE*){};
    IDirectInput8W* dinput{};
#endif
};
Context context;

void Diagnose(std::string const& message) {
    // Bounded and de-duplicated; diagnostics remain useful after a failed Init.
    if (context.diagnostics.size() < 8192 && context.diagnostics.find(message) == std::string::npos) {
        context.diagnostics += message + '\n';
#if XX_GAMEPAD_WINDOWS
        OutputDebugStringA(("xx gamepad: " + message + '\n').c_str());
#endif
    }
}

int FindMapping(Device const& device) {
    for (size_t i = 0; i < context.mappings.size(); ++i) {
        auto const& mapping = context.mappings[i];
        if (mapping.guid == device.guid)
            return ValidMapping(mapping, device.raw) ? int(i) : -1;
    }
    return -1;
}

void StoreMapping(Mapping mapping) {
    for (auto& old : context.mappings) {
        if (old.guid == mapping.guid) {
            old = std::move(mapping);
            return;
        }
    }
    context.mappings.push_back(std::move(mapping));
}

void RefreshMappings() {
    for (auto& device : context.devices)
        if (device.connected) device.mapping = FindMapping(device);
}

void LoadMappings() {
    context.mappings.clear();
    int accepted = 0, rejected = 0;
    for (char const* line : gamepad_mappings::lines) {
        Mapping mapping;
        if (ParseMapping(line, mapping) == ParseResult::Ok) {
            StoreMapping(std::move(mapping));
            ++accepted;
        } else ++rejected;
    }
    if (rejected) {
        Diagnose("Built-in mappings: accepted " + std::to_string(accepted) +
                 ", rejected " + std::to_string(rejected) +
                 " (unsupported output modifiers or invalid syntax; snapshot is unchanged)");
    }
}

void CloseDevice(Device& device) {
#if XX_GAMEPAD_WINDOWS
    if (device.dinput) {
        device.dinput->Unacquire();
        device.dinput->Release();
    }
#endif
    device = Device{};
}

Device* FreeSlot() {
    for (auto& device : context.devices) if (!device.connected) return &device;
    return nullptr;
}

#if XX_GAMEPAD_WINDOWS

// Local GUIDs avoid dxguid.lib and any symbol exported by GLFW.
GUID const DirectInput8WId = {0xbf798031,0x483a,0x4da2,{0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0x00}};
GUID const XAxis = {0xa36d02e0,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const YAxis = {0xa36d02e1,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const ZAxis = {0xa36d02e2,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const RxAxis = {0xa36d02f4,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const RyAxis = {0xa36d02f5,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const RzAxis = {0xa36d02e3,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const Slider = {0xa36d02e4,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const Pov = {0xa36d02f2,0xc9f3,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0x00,0x00}};
GUID const HidInterface = {0x4d1e55b2,0xf16f,0x11cf,{0x88,0xcb,0x00,0x11,0x11,0x00,0x00,0x30}};

bool SameGuid(GUID const& first, GUID const& second) {
    return std::memcmp(&first, &second, sizeof(GUID)) == 0;
}

// Local clone of c_dfDIJoystick, following GLFW's generated data format.
struct DInputFormat {
    std::array<DIOBJECTDATAFORMAT, 44> objects{};
    DIDATAFORMAT format{};
    DInputFormat() {
        GUID const* axes[] = {&XAxis, &YAxis, &ZAxis, &RxAxis, &RyAxis, &RzAxis, &Slider, &Slider};
        DWORD offsets[] = {DIJOFS_X, DIJOFS_Y, DIJOFS_Z, DIJOFS_RX, DIJOFS_RY,
                           DIJOFS_RZ, DIJOFS_SLIDER(0), DIJOFS_SLIDER(1)};
        size_t i = 0;
        for (; i < 8; ++i)
            objects[i] = {axes[i], offsets[i], DIDFT_AXIS | DIDFT_OPTIONAL | DIDFT_ANYINSTANCE,
                          DIDOI_ASPECTPOSITION};
        for (unsigned hat = 0; hat < 4; ++hat, ++i)
            objects[i] = {&Pov, DWORD(DIJOFS_POV(hat)), DIDFT_POV | DIDFT_OPTIONAL | DIDFT_ANYINSTANCE, 0};
        for (unsigned button = 0; button < 32; ++button, ++i)
            objects[i] = {nullptr, DWORD(DIJOFS_BUTTON(button)),
                          DIDFT_BUTTON | DIDFT_OPTIONAL | DIDFT_ANYINSTANCE, 0};
        format = {sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), DIDFT_ABSAXIS,
                  sizeof(DIJOYSTATE), DWORD(objects.size()), objects.data()};
    }
};
DInputFormat dinputFormat;

HMODULE LoadSystemLibrary(wchar_t const* name) {
    wchar_t directory[MAX_PATH];
    UINT length = GetSystemDirectoryW(directory, MAX_PATH);
    if (!length || length >= MAX_PATH) return nullptr;
    std::wstring path(directory, length);
    path += L'\\';
    path += name;
    return LoadLibraryW(path.c_str());
}

void LoadBackends() {
    wchar_t const* names[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll",
                             L"xinput1_2.dll", L"xinput1_1.dll"};
    for (auto name : names) {
        HMODULE library = LoadSystemLibrary(name);
        if (!library) continue;
        auto capabilities = reinterpret_cast<decltype(context.getCapabilities)>(GetProcAddress(library, "XInputGetCapabilities"));
        auto state = reinterpret_cast<decltype(context.getState)>(GetProcAddress(library, "XInputGetState"));
        if (capabilities && state) {
            context.xinputLibrary = library;
            context.getCapabilities = capabilities;
            context.getState = state;
            break;
        }
        FreeLibrary(library);
    }
    if (!context.xinputLibrary)
        Diagnose("XInput backend unavailable: no system XInput DLL with GetState and GetCapabilities");

    context.dinputLibrary = LoadSystemLibrary(L"dinput8.dll");
    if (context.dinputLibrary) {
        using Create = HRESULT (WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
        auto create = reinterpret_cast<Create>(GetProcAddress(context.dinputLibrary, "DirectInput8Create"));
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&context), &module);
        if (!create || !module || FAILED(create(module, DIRECTINPUT_VERSION, DirectInput8WId,
                                                reinterpret_cast<void**>(&context.dinput), nullptr))) {
            Diagnose("DirectInput backend unavailable: DirectInput8Create missing or interface creation failed");
            FreeLibrary(context.dinputLibrary);
            context.dinputLibrary = nullptr;
            context.dinput = nullptr;
        }
    } else Diagnose("DirectInput backend unavailable: system dinput8.dll could not be loaded");
}

bool SupportsXInput(GUID const& product) {
    // GLFW/ZDoom IG_ detection: match HID vendor/product first, then the device path.
    if (!context.getState) return false; // Keep the DI fallback if XInput is unavailable.
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || !count)
        return false;
    std::vector<RAWINPUTDEVICELIST> list(count);
    UINT result = GetRawInputDeviceList(list.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (result == UINT(-1)) return false;
    for (UINT i = 0; i < result; ++i) {
        if (list[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info{};
        info.cbSize = sizeof(info);
        UINT size = sizeof(info);
        if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICEINFO, &info, &size) == UINT(-1)) continue;
        if (DWORD(MAKELONG(info.hid.dwVendorId, info.hid.dwProductId)) != product.Data1) continue;
        size = 0;
        if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICENAME, nullptr, &size) == UINT(-1) || !size)
            continue;
        std::vector<wchar_t> name(size + 1, 0);
        if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICENAME, name.data(), &size) != UINT(-1) &&
            std::wcsstr(name.data(), L"IG_")) return true;
    }
    return false;
}

struct ObjectEnumeration {
    IDirectInputDevice8W* device{};
    std::vector<Object> objects;
    unsigned axes{}, sliders{}, buttons{}, povs{};
};

BOOL CALLBACK ObjectCallback(DIDEVICEOBJECTINSTANCEW const* instance, void* user) {
    auto& data = *static_cast<ObjectEnumeration*>(user);
    Object object;
    if (DIDFT_GETTYPE(instance->dwType) & DIDFT_AXIS) {
        bool slider = SameGuid(instance->guidType, Slider);
        if (slider) {
            if (data.sliders >= 2) return DIENUM_CONTINUE;
            object.offset = unsigned(DIJOFS_SLIDER(data.sliders));
        } else if (SameGuid(instance->guidType, XAxis)) object.offset = DIJOFS_X;
        else if (SameGuid(instance->guidType, YAxis)) object.offset = DIJOFS_Y;
        else if (SameGuid(instance->guidType, ZAxis)) object.offset = DIJOFS_Z;
        else if (SameGuid(instance->guidType, RxAxis)) object.offset = DIJOFS_RX;
        else if (SameGuid(instance->guidType, RyAxis)) object.offset = DIJOFS_RY;
        else if (SameGuid(instance->guidType, RzAxis)) object.offset = DIJOFS_RZ;
        else return DIENUM_CONTINUE;
        for (auto const& previous : data.objects)
            if (previous.offset == object.offset) return DIENUM_CONTINUE;
        DIPROPRANGE range{};
        range.diph.dwSize = sizeof(range);
        range.diph.dwHeaderSize = sizeof(range.diph);
        range.diph.dwObj = instance->dwType;
        range.diph.dwHow = DIPH_BYID;
        range.lMin = -32768;
        range.lMax = 32767;
        if (FAILED(data.device->SetProperty(DIPROP_RANGE, &range.diph))) return DIENUM_CONTINUE;
        object.type = slider ? ObjectType::Slider : ObjectType::Axis;
        if (slider) ++data.sliders;
        else ++data.axes;
    } else if (DIDFT_GETTYPE(instance->dwType) & DIDFT_BUTTON) {
        if (data.buttons >= 32) return DIENUM_CONTINUE;
        object.offset = unsigned(DIJOFS_BUTTON(data.buttons++));
        object.type = ObjectType::Button;
    } else if (DIDFT_GETTYPE(instance->dwType) & DIDFT_POV) {
        if (data.povs >= 4) return DIENUM_CONTINUE;
        object.offset = unsigned(DIJOFS_POV(data.povs++));
        object.type = ObjectType::Pov;
    } else return DIENUM_CONTINUE;
    data.objects.push_back(object);
    return DIENUM_CONTINUE;
}

BOOL CALLBACK DeviceCallback(DIDEVICEINSTANCEW const* instance, void* user) {
    for (auto& device : context.devices) {
        if (device.connected && device.dinput && SameGuid(device.instance, instance->guidInstance)) {
            device.seen = true;
            return DIENUM_CONTINUE;
        }
    }
    if (SupportsXInput(instance->guidProduct)) return DIENUM_CONTINUE;
    Device* slot = FreeSlot();
    if (!slot) {
        if (user) *static_cast<bool*>(user) = true;
        // Still visit every instance so existing slots are marked seen.
        return DIENUM_CONTINUE;
    }
    IDirectInputDevice8W* device = nullptr;
    HRESULT result = context.dinput->CreateDevice(instance->guidInstance, &device, nullptr);
    if (FAILED(result)) { Diagnose("DirectInput: failed to create device"); return DIENUM_CONTINUE; }
    if (FAILED(device->SetDataFormat(&dinputFormat.format)) ||
        FAILED(device->SetCooperativeLevel(context.window, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND))) {
        Diagnose("DirectInput: failed to set data format or cooperative level");
        device->Release();
        return DIENUM_CONTINUE;
    }
    DIPROPDWORD mode{};
    mode.diph.dwSize = sizeof(mode);
    mode.diph.dwHeaderSize = sizeof(mode.diph);
    mode.diph.dwHow = DIPH_DEVICE;
    mode.dwData = DIPROPAXISMODE_ABS;
    if (FAILED(device->SetProperty(DIPROP_AXISMODE, &mode.diph))) {
        Diagnose("DirectInput: failed to set absolute axis mode");
        device->Release();
        return DIENUM_CONTINUE;
    }
    ObjectEnumeration data;
    data.device = device;
    if (FAILED(device->EnumObjects(ObjectCallback, &data, DIDFT_AXIS | DIDFT_BUTTON | DIDFT_POV))) {
        Diagnose("DirectInput: failed to enumerate device objects");
        device->Release();
        return DIENUM_CONTINUE;
    }
    std::sort(data.objects.begin(), data.objects.end(), ObjectLess);
    int size = WideCharToMultiByte(CP_UTF8, 0, instance->tszInstanceName, -1, nullptr, 0, nullptr, nullptr);
    std::vector<char> name(size > 0 ? size : 1, 0);
    if (!size || !WideCharToMultiByte(CP_UTF8, 0, instance->tszInstanceName, -1,
                                     name.data(), size, nullptr, nullptr)) {
        Diagnose("DirectInput: failed to convert device name to UTF-8");
        device->Release();
        return DIENUM_CONTINUE;
    }
    slot->name = name.data();
    slot->guid = DInputGuid(instance->guidProduct.Data1,
                           std::memcmp(instance->guidProduct.Data4 + 2, "PIDVID", 6) == 0, slot->name);
    slot->dinput = device;
    slot->instance = instance->guidInstance;
    slot->objects = std::move(data.objects);
    slot->raw.axes.resize(data.axes + data.sliders);
    slot->raw.buttons.resize(data.buttons);
    slot->raw.hats.resize(data.povs);
    slot->connected = slot->seen = true;
    slot->mapping = FindMapping(*slot);
    return DIENUM_CONTINUE;
}

char const* XInputDescription(XINPUT_CAPABILITIES const& capabilities) {
    switch (capabilities.SubType) {
    case 0x01: return (capabilities.Flags & XINPUT_CAPS_WIRELESS) ? "Wireless Xbox Controller" : "Xbox Controller";
    case 0x02: return "XInput Wheel";
    case 0x03: return "XInput Arcade Stick";
    case 0x04: return "XInput Flight Stick";
    case 0x05: return "XInput Dance Pad";
    case 0x06: return "XInput Guitar";
    case 0x08: return "XInput Drum Kit";
    default: return "Unknown XInput Device";
    }
}

void DetectDevices() {
    bool capacityReached = false, removed = false;
    if (context.getCapabilities) {
        for (DWORD index = 0; index < 4; ++index) {
            Device* existing = nullptr;
            for (auto& device : context.devices)
                if (device.connected && !device.dinput && device.xindex == index) existing = &device;
            XINPUT_CAPABILITIES capabilities{};
            DWORD result = context.getCapabilities(index, 0, &capabilities);
            if (result != ERROR_SUCCESS) {
                if (existing && result == ERROR_DEVICE_NOT_CONNECTED) {
                    CloseDevice(*existing);
                    removed = true;
                }
                continue;
            }
            if (existing) continue;
            Device* slot = FreeSlot();
            if (!slot) { capacityReached = true; continue; }
            slot->name = XInputDescription(capabilities);
            slot->guid = XInputGuid(capabilities.SubType);
            slot->xindex = index;
            slot->raw.axes.resize(6);
            slot->raw.buttons.resize(10);
            slot->raw.hats.resize(1);
            slot->connected = true;
            slot->mapping = FindMapping(*slot);
        }
    }
    if (context.dinput) {
        for (auto& device : context.devices) if (device.dinput) device.seen = false;
        HRESULT result = context.dinput->EnumDevices(DI8DEVCLASS_GAMECTRL, DeviceCallback,
                                                      &capacityReached, DIEDFL_ATTACHEDONLY);
        if (FAILED(result)) Diagnose("DirectInput: failed to enumerate attached devices");
        else for (auto& device : context.devices) {
            if (device.dinput && !device.seen) {
                CloseDevice(device);
                removed = true;
            }
        }
    }
    // A removed slot may have blocked an earlier newcomer during enumeration.
    if (removed && capacityReached) context.pending.store(true, std::memory_order_release);
}

bool PollDevice(Device& device) {
    device.sampled = false;
    if (device.dinput) {
        DIJOYSTATE state{};
        device.dinput->Poll();
        HRESULT result = device.dinput->GetDeviceState(sizeof(state), &state);
        if (result == DIERR_NOTACQUIRED || result == DIERR_INPUTLOST) {
            device.dinput->Acquire();
            device.dinput->Poll();
            result = device.dinput->GetDeviceState(sizeof(state), &state);
        }
        if (FAILED(result)) {
            // Focus/acquisition failure is transient; do not churn logical slots.
            if (result != DIERR_NOTACQUIRED && result != DIERR_INPUTLOST && result != DIERR_OTHERAPPHASPRIO) {
                CloseDevice(device);
                context.pending.store(true, std::memory_order_release);
            }
            return false;
        }
        size_t ai = 0, bi = 0, pi = 0;
        for (auto const& object : device.objects) {
            char const* value = reinterpret_cast<char const*>(&state) + object.offset;
            switch (object.type) {
            case ObjectType::Axis:
            case ObjectType::Slider: {
                LONG axis;
                std::memcpy(&axis, value, sizeof(axis));
                device.raw.axes[ai++] = NormalizeAxis(axis);
                break;
            }
            case ObjectType::Button:
                device.raw.buttons[bi++] = uint8_t((*reinterpret_cast<BYTE const*>(value) & 0x80) != 0);
                break;
            case ObjectType::Pov: {
                DWORD pov;
                std::memcpy(&pov, value, sizeof(pov));
                device.raw.hats[pi++] = HatFromPov(pov);
                break;
            }
            }
        }
    } else {
        XINPUT_STATE state{};
        DWORD result = context.getState(device.xindex, &state);
        if (result != ERROR_SUCCESS) {
            if (result == ERROR_DEVICE_NOT_CONNECTED) {
                CloseDevice(device);
                context.pending.store(true, std::memory_order_release);
            }
            return false;
        }
        auto const& input = state.Gamepad;
        DecodeXInput(input.wButtons, input.sThumbLX, input.sThumbLY, input.sThumbRX,
                     input.sThumbRY, input.bLeftTrigger, input.bRightTrigger, device.raw);
    }
    device.sampled = true;
    return true;
}
#endif
} // namespace gamepad_detail

bool GamepadInit(void* nativeHwnd) {
    using namespace gamepad_detail;
#if XX_GAMEPAD_WINDOWS
    if (context.initialized) {
        if (context.window == nativeHwnd) return true;
        Diagnose("GamepadInit: terminate before switching to another HWND");
        return false;
    }
    context.diagnostics.clear();
    if (!nativeHwnd || !IsWindow(static_cast<HWND>(nativeHwnd))) {
        Diagnose("GamepadInit: a live native HWND is required for HID notifications");
        return false;
    }
    context.window = static_cast<HWND>(nativeHwnd);
    LoadBackends();
    if (!context.getState && !context.dinput) {
        GamepadTerminate();
        return false;
    }
    DEV_BROADCAST_DEVICEINTERFACE_W filter{};
    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid = HidInterface;
    context.notification = RegisterDeviceNotificationW(context.window, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    if (!context.notification) {
        Diagnose("GamepadInit: HID notification registration failed (Win32 " + std::to_string(GetLastError()) + ")");
        GamepadTerminate();
        return false;
    }
    LoadMappings();
    context.initialized = true;
    context.pending.store(true, std::memory_order_release);
    GamepadPoll();
    return true;
#else
    (void) nativeHwnd;
    context.diagnostics = "GamepadInit: this module requires Windows XInput/DirectInput\n";
    return false;
#endif
}

void GamepadTerminate() {
    using namespace gamepad_detail;
    for (auto& device : context.devices) CloseDevice(device);
#if XX_GAMEPAD_WINDOWS
    if (context.notification) UnregisterDeviceNotification(context.notification);
    context.notification = nullptr;
    if (context.dinput) context.dinput->Release();
    context.dinput = nullptr;
    if (context.dinputLibrary) FreeLibrary(context.dinputLibrary);
    if (context.xinputLibrary) FreeLibrary(context.xinputLibrary);
    context.dinputLibrary = context.xinputLibrary = nullptr;
    context.getState = nullptr;
    context.getCapabilities = nullptr;
    context.window = nullptr;
#endif
    context.mappings.clear();
    context.initialized = false;
    context.pending.store(false, std::memory_order_release);
}

void GamepadPoll() {
    using namespace gamepad_detail;
    if (!context.initialized) return;
#if XX_GAMEPAD_WINDOWS
    if (context.pending.exchange(false, std::memory_order_acq_rel)) DetectDevices();
    for (auto& device : context.devices) if (device.connected) PollDevice(device);
#endif
}

void GamepadDeviceChanged() {
    gamepad_detail::context.pending.store(true, std::memory_order_release);
}

bool GamepadPresent(int jid) {
    using namespace gamepad_detail;
    return context.initialized && jid >= 0 && jid < SlotCount && context.devices[jid].connected;
}

char const* GamepadName(int jid) {
    using namespace gamepad_detail;
    if (!GamepadPresent(jid)) return nullptr;
    int index = context.devices[jid].mapping;
    return index >= 0 && size_t(index) < context.mappings.size() ? context.mappings[index].name.c_str() : nullptr;
}

bool GamepadGetState(int jid, GamepadState& state) {
    using namespace gamepad_detail;
    state = {};
    if (!GamepadPresent(jid)) return false;
    auto const& device = context.devices[jid];
    return device.sampled && device.mapping >= 0 && size_t(device.mapping) < context.mappings.size() &&
           Convert(context.mappings[device.mapping], device.raw, state);
}

bool GamepadUpdateMappingsFromText(char const* text, int* accepted, int* rejected) {
    using namespace gamepad_detail;
    if (accepted) *accepted = 0;
    if (rejected) *rejected = 0;
    if (!context.initialized || !text) {
        Diagnose("Mapping update requires initialized gamepads and a non-null text pointer");
        return false;
    }
    int good = 0, bad = 0;
    std::string_view remaining(text);
    while (!remaining.empty()) {
        size_t end = remaining.find_first_of("\r\n");
        if (end == std::string_view::npos) end = remaining.size();
        auto line = remaining.substr(0, end);
        remaining.remove_prefix(end);
        while (!remaining.empty() && (remaining.front() == '\r' || remaining.front() == '\n'))
            remaining.remove_prefix(1);
        if (line.empty() || line.front() == '#') continue;
        Mapping mapping;
        ParseResult result = ParseMapping(line, mapping);
        if (result == ParseResult::Ok) {
            StoreMapping(std::move(mapping));
            ++good;
        } else {
            ++bad;
            Diagnose(std::string("Mapping rejected: ") + ParseReason(result));
        }
    }
    RefreshMappings();
    if (accepted) *accepted = good;
    if (rejected) *rejected = bad;
    return !bad;
}

char const* GamepadDiagnostics() {
    return gamepad_detail::context.diagnostics.c_str();
}
} // namespace xx
