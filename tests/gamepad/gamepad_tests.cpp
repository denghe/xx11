// Standalone tests: this translation unit includes the implementation so pure
// mapping/device conversions can be exercised without a public test-only API.
// Build this file alone, never together with another xx_gamepad.cpp object.
// See run_tests.py; no project build or external test framework is involved.
#include "../../src/xx_gamepad.cpp"
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <type_traits>

namespace {
using namespace xx;
using namespace xx::gamepad_detail;
unsigned checks = 0;
void Check(bool condition, char const* expression, int line) {
    ++checks;
    if (!condition) {
        std::cerr << "FAILED line " << line << ": " << expression << '\n';
        std::exit(1);
    }
}
#define CHECK(expression) Check(bool(expression), #expression, __LINE__)

bool Near(float a, float b) { return std::fabs(a - b) < .0001f; }
bool Cleared(GamepadState const& state) {
    for (auto b : state.buttons) if (b) return false;
    for (auto a : state.axes) if (a != 0.f) return false;
    return true;
}
GamepadState Dirty() {
    GamepadState state;
    std::fill(std::begin(state.buttons), std::end(state.buttons), uint8_t(1));
    std::fill(std::begin(state.axes), std::end(state.axes), 1.f);
    return state;
}
char const* const Guid = "03000000010200000304000000000000";
std::string Row(std::string const& fields, std::string const& guid = Guid,
                std::string const& name = "fixture") {
    return guid + ',' + name + ',' + fields;
}
Mapping Parsed(std::string const& fields) {
    Mapping mapping;
    CHECK(ParseMapping(Row(fields), mapping) == ParseResult::Ok);
    return mapping;
}

void ParserTests() {
    static_assert(std::extent<decltype(GamepadState::buttons)>::value == 15, "button ABI");
    static_assert(std::extent<decltype(GamepadState::axes)>::value == 6, "axis ABI");
    static_assert(std::is_trivially_copyable<GamepadState>::value, "state ABI");
    static_assert(offsetof(GamepadState, axes) == 16 && sizeof(GamepadState) == 40, "state layout");
    Mapping mapping;
    CHECK(ParseMapping(Row("platform:Windows,a:b0,leftx:a0,dpup:h0.1,"), mapping) == ParseResult::Ok);
    CHECK(mapping.buttons[0].type == ElementType::Button);
    CHECK(mapping.axes[0].type == ElementType::Axis);
    CHECK(mapping.buttons[11].mask == 1);
    CHECK(ParseMapping(Row("a:b0,", "03000000ABCD0000EF01000000000000"), mapping) == ParseResult::Ok);
    CHECK(mapping.guid == "03000000abcd0000ef01000000000000");
    CHECK(NormalizeGuid("5e048e02000000000000504944564944") == "030000005e0400008e02000000000000");
    CHECK(ParseMapping(Row("a:b0,crc:abcd,"), mapping) == ParseResult::Ok);
    CHECK(ParseMapping(Row("a:b0,touchpad:b200,paddle1:h15.15,misc6:+a255~,"), mapping) == ParseResult::Ok);
    CHECK(ParseMapping(Row("a:b0,", Guid, "quote\" slash\\ UTF8 \xc3\xb6"), mapping) == ParseResult::Ok);
    for (auto const& bad : {
        "a:b256,", "a:b-1,", "a:b,", "a:b9999999999999999999999999999,",
        "a:a256,", "a:a0garbage,", "a:a0~~,", "a:++a0,", "a:+b0,", "a:b0~,",
        "a:h0,", "a:h0.0,", "a:h0.16,", "a:h16.1,", "a:h0.1~,", "a:+h0.1,",
        "a:b0,a:b1,", "a:b0,crc:xyz,", "a:b0,platform:Windows,platform:Windows,",
        "a:b0\t,", "a:b0\n,", "a:b0\r,", "a:b0,touchpad:bad,", "platform:Windows,"
    }) {
        auto oldGuid = mapping.guid;
        CHECK(ParseMapping(Row(bad), mapping) == ParseResult::Invalid);
        CHECK(mapping.guid == oldGuid); // Rejection never partially replaces an entry.
    }
    CHECK(ParseMapping(Row("a:b0,", "z3000000010200000304000000000000"), mapping) == ParseResult::Invalid);
    CHECK(ParseMapping(Row("a:b0,", "short"), mapping) == ParseResult::Invalid);
    CHECK(ParseMapping(Row("a:b0,", Guid, ""), mapping) == ParseResult::Invalid);
    CHECK(ParseMapping(Row("a:b0,", Guid, std::string(128, 'a')), mapping) == ParseResult::Invalid);
    CHECK(ParseMapping(Row("a:b0," + std::string(4096, ',')), mapping) == ParseResult::Invalid);
    CHECK(ParseMapping(Row("a:b0,platform:Linux,"), mapping) == ParseResult::Platform);
    CHECK(ParseMapping(Row("a:b0,platform:WindowsExtended,"), mapping) == ParseResult::Platform);
    CHECK(ParseMapping(Row("a:b0,unknown:b0,"), mapping) == ParseResult::UnknownField);
    CHECK(ParseMapping(Row("+leftx:b0,-leftx:b1,a:b0,"), mapping) == ParseResult::OutputModifier);
}

void ConversionTests() {
    RawState raw;
    raw.axes = {.25f, -.75f};
    raw.buttons = {1, 0};
    raw.hats = {3};
    Mapping mapping = Parsed("a:b0,b:b1,leftx:a0,lefty:a1~,dpup:h0.1,dpright:h0.2,lefttrigger:b1,righttrigger:h0.4,");
    GamepadState state = Dirty();
    CHECK(Convert(mapping, raw, state));
    CHECK(state.buttons[0] == 1 && state.buttons[1] == 0);
    CHECK(state.buttons[11] == 1 && state.buttons[12] == 1 && state.buttons[13] == 0);
    CHECK(Near(state.axes[0], .25f) && Near(state.axes[1], .75f));
    CHECK(state.axes[4] == -1.f && state.axes[5] == -1.f && state.axes[2] == 0.f);
    raw.buttons[1] = 1;
    raw.hats[0] = 4;
    CHECK(Convert(mapping, raw, state));
    CHECK(state.axes[4] == 1.f && state.axes[5] == 1.f);
    raw.axes.pop_back();
    state = Dirty();
    CHECK(!Convert(mapping, raw, state) && Cleared(state));
    mapping = Parsed("a:b2,");
    CHECK(!Convert(mapping, raw, state) && Cleared(state));
    mapping = Parsed("dpup:h1.1,");
    CHECK(!Convert(mapping, raw, state) && Cleared(state));

    mapping = Parsed("a:+a0,b:-a0,x:a0,y:a0~,lefttrigger:+a0,righttrigger:-a0,leftx:+a0~,rightx:-a0~,");
    for (float value : {-1.f, -.75f, -.5f, 0.f, .5f, .75f, 1.f}) {
        raw.axes[0] = value;
        CHECK(Convert(mapping, raw, state));
        CHECK(state.buttons[0] == uint8_t(value >= .5f));
        CHECK(state.buttons[1] == uint8_t(value <= -.5f));
        CHECK(state.buttons[2] == uint8_t(value >= 0.f));
        CHECK(state.buttons[3] == uint8_t(value >= 0.f)); // GLFW full-axis inversion threshold.
        float positive = std::max(-1.f, std::min(2.f * value - 1.f, 1.f));
        float negative = std::max(-1.f, std::min(2.f * value + 1.f, 1.f));
        CHECK(Near(state.axes[4], positive) && Near(state.axes[5], negative));
        CHECK(Near(state.axes[0], -positive) && Near(state.axes[2], -negative));
    }
    CHECK(NormalizeAxis(-32768) == -1.f && NormalizeAxis(32767) == 1.f);
    CHECK(Near(NormalizeAxis(0), 0.f));
    CHECK(DInputGuid(0x028e045e, true, "ignored") == "030000005e0400008e02000000000000");
    CHECK(DInputGuid(0, false, "A") == "05000000410000000000000000000000");
    CHECK(DInputGuid(0, false, "\xc3\xb6") == "05000000c3b600000000000000000000");
    CHECK(XInputGuid(1) == "78696e70757401000000000000000000");
    constexpr uint8_t expectedHats[] = {1, 3, 2, 6, 4, 12, 8, 9};
    for (unsigned i = 0; i < 8; ++i) CHECK(HatFromPov(i * 4500) == expectedHats[i]);
    CHECK(HatFromPov(0xffffffff) == 0 && HatFromPov(36000) == 0);
    std::vector<Object> objects = {{ObjectType::Pov, 4}, {ObjectType::Axis, 8},
                                    {ObjectType::Slider, 2}, {ObjectType::Axis, 0}, {ObjectType::Button, 1}};
    std::sort(objects.begin(), objects.end(), ObjectLess);
    CHECK(objects[0].offset == 0 && objects[1].offset == 8);
    CHECK(objects[2].type == ObjectType::Slider && objects[3].type == ObjectType::Button && objects[4].type == ObjectType::Pov);
}

void SnapshotTests() {
    unsigned accepted = 0, rejected = 0, seeds = 0;
    for (auto line : gamepad_mappings::lines) {
        Mapping mapping;
        auto result = ParseMapping(line, mapping);
        if (result == ParseResult::Ok) ++accepted;
        else { ++rejected; CHECK(result == ParseResult::OutputModifier); }
        if (std::string_view(line).substr(0, 12) == "78696e707574") {
            ++seeds;
            CHECK(result == ParseResult::Ok);
            RawState raw;
            DecodeXInput(0x1000 | 1 | 8, -32768, 32767, 32767, -32768, 0, 255, raw);
            GamepadState state;
            CHECK(Convert(mapping, raw, state));
            CHECK(state.buttons[0] == 1 && state.buttons[8] == 0);
            CHECK(state.buttons[11] == 1 && state.buttons[12] == 1 && state.buttons[13] == 0 && state.buttons[14] == 0);
            CHECK(state.axes[0] == -1.f && state.axes[1] == -1.f && state.axes[2] == 1.f && state.axes[3] == 1.f);
            CHECK(state.axes[4] == -1.f && state.axes[5] == 1.f);
            DecodeXInput(15, 0, 0, 0, 0, 0, 0, raw);
            CHECK(raw.hats[0] == 0);
        }
    }
    CHECK(accepted == gamepad_mappings::runtimeAccepted);
    CHECK(rejected == gamepad_mappings::runtimeRejected);
    CHECK(accepted + rejected == gamepad_mappings::snapshotRows && seeds == 7);
}

void PublicCacheTests() {
    GamepadTerminate();
    CHECK(!GamepadPresent(-1) && !GamepadPresent(0) && !GamepadPresent(16));
    GamepadState state = Dirty();
    CHECK(!GamepadGetState(std::numeric_limits<int>::min(), state) && Cleared(state));
    CHECK(GamepadName(0) == nullptr);
    int accepted = 9, rejected = 9;
    CHECK(!GamepadUpdateMappingsFromText("", &accepted, &rejected));
    CHECK(accepted == 0 && rejected == 0);
    LoadMappings();
    context.initialized = true;
    auto& device = context.devices[0];
    device.guid = Guid;
    device.connected = device.sampled = true;
    device.raw.axes = {.5f};
    device.raw.buttons = {1, 0};
    device.raw.hats = {1};
    CHECK(GamepadPresent(0) && GamepadName(0) == nullptr);
    state = Dirty();
    CHECK(!GamepadGetState(0, state) && Cleared(state));
    auto text = "# comment\r\n\r\n" + Row("a:b0,platform:Windows,") + '\n' + Row("+leftx:b0,");
    CHECK(!GamepadUpdateMappingsFromText(text.c_str(), &accepted, &rejected));
    CHECK(accepted == 1 && rejected == 1);
    CHECK(std::string(GamepadName(0)) == "fixture");
    CHECK(GamepadGetState(0, state) && state.buttons[0] == 1);
    CHECK(GamepadUpdateMappingsFromText(Row("a:b1,").c_str(), &accepted, &rejected));
    CHECK(accepted == 1 && rejected == 0);
    CHECK(GamepadGetState(0, state) && state.buttons[0] == 0);
    CHECK(GamepadUpdateMappingsFromText(Row("a:b99,").c_str()));
    CHECK(GamepadPresent(0) && GamepadName(0) == nullptr);
    CHECK(!GamepadGetState(0, state) && Cleared(state));
    CHECK(GamepadUpdateMappingsFromText(Row("a:b0,").c_str()));
    device.sampled = false;
    CHECK(!GamepadGetState(0, state) && Cleared(state));
    CHECK(!GamepadUpdateMappingsFromText(nullptr, &accepted, &rejected));
    CHECK(accepted == 0 && rejected == 0);
    GamepadDeviceChanged();
    CHECK(context.pending.load());
    GamepadTerminate();
    CHECK(!context.pending.load() && !GamepadPresent(0));
    for (auto& slot : context.devices) slot.connected = true;
    CHECK(FreeSlot() == nullptr);
    context.devices[15].connected = false;
    CHECK(FreeSlot() == &context.devices[15]);
    GamepadTerminate();
}

#if XX_GAMEPAD_WINDOWS
std::array<bool, 4> fakeConnected{};
unsigned capabilityCalls = 0, stateCalls = 0;
DWORD sampleResult = ERROR_SUCCESS;
DWORD WINAPI FakeCapabilities(DWORD index, DWORD, XINPUT_CAPABILITIES* capabilities) {
    ++capabilityCalls;
    if (!fakeConnected[index]) return ERROR_DEVICE_NOT_CONNECTED;
    *capabilities = {};
    capabilities->SubType = 1;
    return ERROR_SUCCESS;
}
DWORD WINAPI FakeState(DWORD index, XINPUT_STATE* state) {
    ++stateCalls;
    if (!fakeConnected[index]) return ERROR_DEVICE_NOT_CONNECTED;
    *state = {};
    state->Gamepad.wButtons = 0x1001;
    return sampleResult;
}

void DeferredHotplugTests() {
    LoadMappings();
    context.initialized = true;
    context.getCapabilities = FakeCapabilities;
    context.getState = FakeState;
    fakeConnected[1] = true;
    GamepadDeviceChanged();
    CHECK(capabilityCalls == 0 && stateCalls == 0 && !GamepadPresent(0));
    GamepadPoll();
    CHECK(capabilityCalls == 4 && stateCalls == 1 && GamepadPresent(0));
    CHECK(context.devices[0].xindex == 1 && GamepadName(0));
    GamepadState state;
    CHECK(GamepadGetState(0, state) && state.buttons[0] == 1 && state.buttons[11] == 1);
    CHECK(capabilityCalls == 4 && stateCalls == 1); // Reads are cached.
    sampleResult = ERROR_GEN_FAILURE;
    GamepadPoll();
    CHECK(GamepadPresent(0) && !GamepadGetState(0, state) && Cleared(state));
    sampleResult = ERROR_SUCCESS;
    GamepadPoll();
    CHECK(GamepadGetState(0, state));
    fakeConnected[1] = false;
    GamepadDeviceChanged();
    CHECK(GamepadPresent(0)); // No enumeration inside WM_DEVICECHANGE.
    GamepadPoll();
    CHECK(!GamepadPresent(0) && GamepadName(0) == nullptr);
    GamepadTerminate();

    // Full-slot DI enumeration must continue visiting existing devices.
    for (unsigned i = 0; i < 16; ++i) {
        auto& device = context.devices[i];
        device.connected = true;
        device.dinput = reinterpret_cast<IDirectInputDevice8W*>(uintptr_t(1));
        device.instance.Data1 = i + 1;
    }
    DIDEVICEINSTANCEW instance{};
    instance.guidInstance.Data1 = 99;
    bool full = false;
    CHECK(DeviceCallback(&instance, &full) == DIENUM_CONTINUE && full);
    instance.guidInstance.Data1 = 16;
    CHECK(DeviceCallback(&instance, &full) == DIENUM_CONTINUE && context.devices[15].seen);
    // Sentinels were never dereferenced and are removed before normal cleanup.
    for (auto& device : context.devices) device.dinput = nullptr;
    GamepadTerminate();
    CHECK(dinputFormat.objects.size() == 44);
    for (auto const& object : dinputFormat.objects) CHECK(object.dwOfs < sizeof(DIJOYSTATE));
}

void SystemSmokeTest() {
    CHECK(!GamepadInit(nullptr));
    CHECK(std::strstr(GamepadDiagnostics(), "HWND") != nullptr);
    HWND window = CreateWindowExW(0, L"STATIC", L"xx-gamepad-smoke", 0,
                                  0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(window != nullptr);
    CHECK(GamepadInit(window));
    CHECK(context.notification != nullptr && (context.getState || context.dinput));
    CHECK(GamepadInit(window));
    CHECK(!GamepadInit(nullptr));
    GamepadPoll();
    GamepadDeviceChanged();
    GamepadPoll();
    for (int i = 0; i < SlotCount; ++i) {
        GamepadState state = Dirty();
        if (!GamepadGetState(i, state)) CHECK(Cleared(state));
    }
    std::cout << "System DLL/HID smoke test passed (no controller required)\n";
    GamepadTerminate();
    CHECK(context.notification == nullptr && context.xinputLibrary == nullptr && context.dinputLibrary == nullptr);
    CHECK(DestroyWindow(window));
}
#endif
} // namespace

int main(int argc, char** argv) {
    ParserTests();
    ConversionTests();
    SnapshotTests();
    PublicCacheTests();
#if XX_GAMEPAD_WINDOWS
    DeferredHotplugTests();
    if (argc > 1 && std::string(argv[1]) == "--smoke") SystemSmokeTest();
#else
    (void) argc;
    (void) argv;
    CHECK(!GamepadInit(nullptr));
#endif
    std::cout << "gamepad tests passed: " << checks << " checks\n";
    return 0;
}
