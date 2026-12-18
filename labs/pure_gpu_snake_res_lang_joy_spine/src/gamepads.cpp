#include "pch.h"
#include "gamepads.h"
#include "resource.h"

namespace snake {
namespace {
using Microsoft::WRL::ComPtr;
using View = std::string_view;

struct Raw {
    bool buttons[128]{};
    float axes[8]{};
    unsigned hats[4]{};
};

unsigned hat(DWORD angle) {
    if (LOWORD(angle) == 0xffff) return 0;
    constexpr unsigned masks[]{1, 3, 2, 6, 4, 12, 8, 9};
    return masks[((angle + 2250) / 4500) % 8];
}

struct Binding {
    char kind{};
    unsigned index{}, mask{};
    int half{};
    bool invert{};

    float read(const Raw& raw) const {
        if (kind == 'b') return raw.buttons[index] ? 1.f : 0.f;
        if (kind == 'h') return (raw.hats[index] & mask) ? 1.f : 0.f;
        if (kind != 'a') return 0;
        float v = raw.axes[index];
        if (half) v = std::max(0.f, half * v);
        return !invert ? v : half ? 1.f - v : -v;
    }
};

Binding parse(View text) {
    Binding b;
    if (text.starts_with('+') || text.starts_with('-')) {
        b.half = text.front() == '+' ? 1 : -1;
        text.remove_prefix(1);
    }
    if (text.ends_with('~')) {
        b.invert = true;
        text.remove_suffix(1);
    }
    if (text.size() < 2) return {};
    b.kind = text.front();
    const auto end = text.data() + text.size();
    auto [p, error] = std::from_chars(text.data() + 1, end, b.index);
    if (error != std::errc{}) return {};
    if (b.kind == 'h' && b.index < 4 && p != end && *p == '.') {
        auto [q, ec] = std::from_chars(p + 1, end, b.mask);
        if (ec == std::errc{} && q == end && b.mask <= 15) return b;
    }
    if (p == end && ((b.kind == 'b' && b.index < 128) || (b.kind == 'a' && b.index < 8))) return b;
    return {};
}

enum Control { East, South, West, North, LX, LY, PX, NX, PY, NY, A, B, X, Y, Start, Select, LB, RB, Count };
constexpr View keys[]{"dpright","dpdown","dpleft","dpup","leftx","lefty",
                      "+leftx","-leftx","+lefty","-lefty","a","b","x","y","start","back","leftshoulder","rightshoulder"};
static_assert(std::size(keys) == Count);
using Mapping = std::array<Binding, Count>;
using Database = std::unordered_map<std::string, Mapping>;

View take(View& text, char delimiter) {
    auto field = text.substr(0, text.find(delimiter));
    text.remove_prefix(std::min(field.size() + 1, text.size()));
    return field;
}

Database loadDatabase() {
    auto module = GetModuleHandleW(nullptr);
    auto entry = FindResourceW(module, MAKEINTRESOURCEW(IDR_GAMEPADS), RT_RCDATA);
    auto data = entry ? LoadResource(module, entry) : nullptr;
    auto bytes = data ? LockResource(data) : nullptr;
    if (!bytes) throw std::runtime_error("Missing embedded gamepad mappings");
    auto size = SizeofResource(module, entry);
    auto length = ZSTD_getFrameContentSize(bytes, size);
    if (!length || length > 4 * 1024 * 1024) throw std::runtime_error("Invalid gamepad database size");
    std::string text(size_t(length), '\0');
    if (ZSTD_decompress(text.data(), text.size(), bytes, size) != length)
        throw std::runtime_error("Gamepad database decompression failed");

    Database db;
    View lines = text;
    while (!lines.empty()) {
        View line = take(lines, '\n');
        if (line.empty() || line.front() == '#') continue;
        auto guid = take(line, ',');
        take(line, ',');
        Mapping mapping{};
        while (!line.empty()) {
            auto field = take(line, ',');
            auto key = take(field, ':');
            auto it = std::find(std::begin(keys), std::end(keys), key);
            if (it != std::end(keys)) mapping[it - keys] = parse(field);
        }
        db.insert_or_assign(std::string(guid), mapping);
    }
    if (!db.contains("78696e70757401000000000000000000"))
        throw std::runtime_error("Missing GLFW XInput gamepad mapping");
    return db;
}

Raw xbox(const XINPUT_GAMEPAD& pad) {
    Raw raw;
    // GLFW's XInput rows use A/B/X/Y as buttons 0..3 and a single POV hat.
    for (unsigned i = 0; i < 4; ++i)
        raw.buttons[i] = (pad.wButtons & (XINPUT_GAMEPAD_A << i)) != 0;
    raw.buttons[4] = (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
    raw.buttons[5] = (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
    raw.buttons[6] = (pad.wButtons & XINPUT_GAMEPAD_BACK) != 0;
    raw.buttons[8] = (pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
    raw.buttons[9] = (pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
    raw.buttons[7] = (pad.wButtons & XINPUT_GAMEPAD_START) != 0;
    raw.hats[0] = (pad.wButtons & XINPUT_GAMEPAD_DPAD_UP ? 1 : 0)
                | (pad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT ? 2 : 0)
                | (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN ? 4 : 0)
                | (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT ? 8 : 0);
    raw.axes[0] = pad.sThumbLX / 32768.f;
    raw.axes[1] = pad.sThumbLY / -32768.f;
    raw.axes[2] = pad.sThumbRX / 32768.f;
    raw.axes[3] = pad.sThumbRY / -32768.f;
    raw.axes[4] = pad.bLeftTrigger / 255.f;
    raw.axes[5] = pad.bRightTrigger / 255.f;
    return raw;
}

struct Tracker {
    // Track intent independently of gameplay, including unbound controls.
    std::bitset<128> held;
    int axisSide[8]{};
    bool sampled{}, armed{};

    bool activity(const Raw& raw) {
        bool changed = false;
        for (unsigned i = 0; i < 128; ++i) {
            changed |= raw.buttons[i] && !held[i];
            held[i] = raw.buttons[i];
        }
        for (unsigned i = 0; i < 8; ++i) {
            float v = raw.axes[i];
            int side = v >= .55f ? 1 : v <= -.55f ? -1 : std::abs(v) < .35f ? 0 : axisSide[i];
            changed |= side && side != axisSide[i];
            axisSide[i] = side;
        }
        bool result = sampled && changed;
        sampled = true;
        return result;
    }
    unsigned previous{}, digital{};
    uint direction = NONE;

    PadInput step(const Mapping& map, const Raw& raw) {
        auto read = [&](Control c) { return map[c].read(raw); };
        unsigned d = 0;
        for (unsigned i = 0; i < 4; ++i)
            if (map[i].read(raw) > .5f) d |= 1u << i;
        float x = read(LX) + read(PX) - read(NX);
        float y = read(LY) + read(PY) - read(NY);
        float strength[]{x, y, -x, -y};
        uint next = NONE;
        if (d) {
            // Prefer the new direction when rolling across a D-pad diagonal.
            unsigned pressed = d & ~digital;
            if (!pressed && (d & (1u << direction))) next = direction;
            else for (uint i = 0; i < 4; ++i)
                if ((pressed ? pressed : d) & (1u << i)) { next = i; break; }
        } else {
            auto best = std::max_element(strength, strength + 4);
            if (direction < NONE && strength[direction] >= .35f &&
                *best < strength[direction] + .14f) next = direction;
            else if (*best >= .55f) next = uint(best - strength);
        }
        unsigned buttons = (read(A) > .5f ? 1u : 0u) | (read(Start) > .5f ? 16u : 0u)
                         | (read(B) > .5f ? 2u : 0u) | (read(X) > .5f ? 4u : 0u) | (read(Y) > .5f ? 8u : 0u)
                         | (read(Select) > .5f ? 32u : 0u)
                         | (read(LB) > .5f ? 64u : 0u) | (read(RB) > .5f ? 128u : 0u);
        // Devices must return to neutral on attachment or focus regain.
        bool active = activity(raw);
        if (!armed) {
            armed = !buttons && next == NONE;
            return {};
        }
        auto edges = buttons & ~previous;
        PadInput out;
        out.direction = next;
        out.turn = next != NONE && next != direction;
        out.pause = (edges & 2) != 0;
        out.freeze = (edges & 4) != 0;
        out.fullscreen = (edges & 8) != 0;
        out.start = (edges & 16) != 0;
        out.undo = (edges & 1) != 0;
        out.undoHeld = (buttons & 1) != 0;
        out.select = (edges & 32) != 0;
        out.leftShoulder = (edges & 64) != 0;
        out.rightShoulder = (edges & 128) != 0;
        out.activity = active || edges || (d & ~digital) || (!d && !digital && out.turn);
        previous = buttons;
        direction = next;
        digital = d;
        return out;
    }
};

// DirectInput exposes XInput controllers too. Identify their HID interfaces
// once per device change so a single press cannot reach both backends.
std::vector<DWORD> xboxProducts() {
    UINT count = 0;
    std::vector<DWORD> products;
    GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST));
    std::vector<RAWINPUTDEVICELIST> devices(count);
    if (GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST)) == UINT(-1))
        return products;
    for (auto device : devices) {
        if (device.dwType != RIM_TYPEHID) continue;
        wchar_t name[1024]{};
        UINT n = DWORD(std::size(name));
        if (GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICENAME, name, &n) == UINT(-1) ||
            !wcsstr(name, L"IG_")) continue;
        RID_DEVICE_INFO info{sizeof(RID_DEVICE_INFO)};
        n = sizeof(info);
        if (GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICEINFO, &info, &n) != UINT(-1))
            products.push_back(MAKELONG(info.hid.dwVendorId, info.hid.dwProductId));
    }
    return products;
}

std::string guidFor(DWORD product) {
    return std::format("03000000{:02x}{:02x}0000{:02x}{:02x}000000000000",
                       product & 255, (product >> 8) & 255, (product >> 16) & 255, product >> 24);
}

struct DirectPad {
    ComPtr<IDirectInputDevice8W> device;
    const Mapping* mapping{};
    Tracker tracker;
    std::vector<DWORD> axes;

    bool open(HWND window) {
        if (FAILED(device->SetDataFormat(&c_dfDIJoystick2)) ||
            FAILED(device->SetCooperativeLevel(window, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE))) return false;
        // SDL mapping axis numbers skip absent objects in DirectInput offset order.
        for (DWORD offset = DIJOFS_X; offset <= DIJOFS_SLIDER(1); offset += sizeof(LONG)) {
            DIDEVICEOBJECTINSTANCEW object{sizeof(DIDEVICEOBJECTINSTANCEW)};
            if (FAILED(device->GetObjectInfo(&object, offset, DIPH_BYOFFSET))) continue;
            DIPROPRANGE range{{sizeof(DIPROPRANGE), sizeof(DIPROPHEADER), offset, DIPH_BYOFFSET},
                              -32767, 32767};
            if (FAILED(device->SetProperty(DIPROP_RANGE, &range.diph))) return false;
            axes.push_back(offset);
        }
        return true;
    }

    PadInput sample() {
        DIJOYSTATE2 state{};
        if (FAILED(device->Poll()) && SUCCEEDED(device->Acquire())) device->Poll();
        if (FAILED(device->GetDeviceState(sizeof(state), &state))) {
            tracker = {};
            return {};
        }
        Raw raw;
        for (size_t i = 0; i < axes.size(); ++i) {
            LONG value;
            std::memcpy(&value, reinterpret_cast<const char*>(&state) + axes[i], sizeof(value));
            raw.axes[i] = value / 32767.f;
        }
        for (unsigned i = 0; i < 128; ++i) raw.buttons[i] = (state.rgbButtons[i] & 128) != 0;
        for (unsigned i = 0; i < 4; ++i) raw.hats[i] = hat(state.rgdwPOV[i]);
        return tracker.step(*mapping, raw);
    }
};
} // namespace

struct Gamepads::Impl {
    HWND window;
    bool connected{};
    Database db = loadDatabase();
    const Mapping& standard = db.at("78696e70757401000000000000000000");
    ComPtr<IDirectInput8W> direct;
    std::vector<DirectPad> pads;
    std::vector<DWORD> excluded;
    struct Slot {
        Tracker tracker;
        ULONGLONG retry{};
    } slots[XUSER_MAX_COUNT]{};

    explicit Impl(HWND hwnd) : window(hwnd) {
        if (SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION,
                                        IID_IDirectInput8W, reinterpret_cast<void**>(direct.GetAddressOf()), nullptr)))
            scan();
    }

    static BOOL CALLBACK attach(const DIDEVICEINSTANCEW* info, void* context) {
        auto& self = *static_cast<Impl*>(context);
        auto product = info->guidProduct.Data1;
        if (std::find(self.excluded.begin(), self.excluded.end(), product) != self.excluded.end())
            return DIENUM_CONTINUE;
        auto it = self.db.find(guidFor(product));
        if (it == self.db.end()) return DIENUM_CONTINUE;
        DirectPad pad;
        pad.mapping = &it->second;
        if (SUCCEEDED(self.direct->CreateDevice(info->guidInstance, &pad.device, nullptr)) &&
            pad.open(self.window)) self.pads.push_back(std::move(pad));
        return DIENUM_CONTINUE;
    }

    void scan() {
        if (!direct) return;
        pads.clear();
        excluded = xboxProducts();
        direct->EnumDevices(DI8DEVCLASS_GAMECTRL, attach, this, DIEDFL_ATTACHEDONLY);
    }
};

Gamepads::Gamepads(HWND window) : impl(std::make_unique<Impl>(window)) {}
Gamepads::~Gamepads() = default;

PadInput Gamepads::poll(bool focused, bool devicesChanged) {
    if (devicesChanged) impl->scan();
    if (!focused) {
        for (auto& slot : impl->slots) slot = {};
        for (auto& pad : impl->pads) pad.tracker = {};
        return {};
    }
    PadInput result;
    auto merge = [&](PadInput p) {
        if (p.turn || result.direction == NONE) result.direction = p.direction;
        result.activity |= p.activity;
        result.turn |= p.turn;
        result.pause |= p.pause;
        result.freeze |= p.freeze;
        result.fullscreen |= p.fullscreen;
        result.start |= p.start;
        result.select |= p.select;
        result.leftShoulder |= p.leftShoulder;
        result.rightShoulder |= p.rightShoulder;
        result.undo |= p.undo;
        result.undoHeld |= p.undoHeld;
    };
    bool connected = !impl->pads.empty();
    auto now = GetTickCount64();
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        auto& slot = impl->slots[i];
        if (!devicesChanged && now < slot.retry) continue;
        XINPUT_STATE state{};
        if (XInputGetState(i, &state) == ERROR_SUCCESS) {
            connected = true;
            merge(slot.tracker.step(impl->standard, xbox(state.Gamepad)));
        } else {
            slot.tracker = {};
            slot.retry = now + 1000;
        }
    }
    for (auto& pad : impl->pads) merge(pad.sample());
    result.disconnected = impl->connected && !connected;
    impl->connected = connected;
    return result;
}

void Gamepads::smoke() {
    poll(true, true);
    poll(false, false);
    auto check = [](bool ok) {
        if (!ok) throw std::runtime_error("Gamepad input self-test failed");
    };
    Tracker tracker;
    auto sample = [&](WORD buttons, SHORT x = 0, SHORT y = 0) {
        XINPUT_GAMEPAD pad{buttons, 0, 0, x, y};
        return tracker.step(impl->standard, xbox(pad));
    };
    check(!sample(XINPUT_GAMEPAD_A).activity);
    check(!sample(0).activity && !sample(0, 3000).activity);
    check(sample(XINPUT_GAMEPAD_BACK).select && !sample(XINPUT_GAMEPAD_BACK).select);
    check(sample(XINPUT_GAMEPAD_RIGHT_SHOULDER).rightShoulder);
    check(sample(XINPUT_GAMEPAD_LEFT_SHOULDER).leftShoulder);
    check(!sample(XINPUT_GAMEPAD_LEFT_SHOULDER).activity && !sample(0).activity);
    check(sample(XINPUT_GAMEPAD_DPAD_UP).activity);
    check(!sample(XINPUT_GAMEPAD_DPAD_UP).activity && !sample(0).activity);
    sample(0);
    check(sample(XINPUT_GAMEPAD_START).start && !sample(XINPUT_GAMEPAD_START).start);
    sample(0);
    check(sample(XINPUT_GAMEPAD_B).pause);
    auto first = sample(XINPUT_GAMEPAD_A);
    auto held = sample(XINPUT_GAMEPAD_A);
    check(first.undo && held.undoHeld && !held.undo && !sample(0).undoHeld);
    auto freeze = sample(XINPUT_GAMEPAD_X);
    check(freeze.activity && freeze.freeze && !freeze.pause && !freeze.undo && !freeze.start && !freeze.select);
    check(!sample(XINPUT_GAMEPAD_X).freeze && !sample(0).freeze && sample(XINPUT_GAMEPAD_X).freeze);
    auto fullscreen = sample(XINPUT_GAMEPAD_Y);
    check(fullscreen.activity && fullscreen.fullscreen && !fullscreen.freeze && !fullscreen.pause && !fullscreen.undo && !fullscreen.start && !fullscreen.select);
    check(!sample(XINPUT_GAMEPAD_Y).fullscreen && !sample(0).fullscreen);
    check(sample(XINPUT_GAMEPAD_DPAD_RIGHT).turn);
    check(sample(XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_DPAD_UP).direction == UP);
    check(!sample(XINPUT_GAMEPAD_DPAD_UP).turn);
    check(sample(0, 4000).direction == NONE && sample(0, -22000).direction == LEFT);
    check(sample(0, -14000).direction == LEFT && sample(0, -10000).direction == NONE);
    check(sample(0, 0, -25000).direction == DOWN);
    check(hat(0xffff) == 0 && hat(4500) == 3 && hat(27000) == 8);
    Raw raw;
    raw.axes[1] = -.75f;
    check(parse("-a1").read(raw) == .75f && parse("a1~").read(raw) == .75f);
    check(!parse("b128").kind && !parse("h4.1").kind && !parse("a8").kind);
    const auto& mapping = impl->db.at(guidFor(MAKELONG(0x0f30, 0x010a)));
    Tracker direct;
    raw = {};
    direct.step(mapping, raw);
    raw.hats[0] = hat(18000);
    raw.buttons[2] = true;
    auto press = direct.step(mapping, raw);
    check(press.direction == DOWN && press.undo);
    std::printf("Gamepad smoke passed: %zu embedded mappings, XInput, DirectInput, edges, dead zones.\n",
                impl->db.size());
}
} // namespace snake

