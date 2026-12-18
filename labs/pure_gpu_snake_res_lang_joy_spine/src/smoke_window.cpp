#include "pch.h"
#include "window.h"

namespace snake {

static void smokeSliders(HWND window) {
    RECT client{};
    if (!GetClientRect(window, &client)) throw std::runtime_error("Cannot query slider geometry");
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    auto mouse = [&](UINT message, int dx, int trackY, int trackX = SLIDER_X) {
        int x = std::lround(client.right * 0.5 + (trackX + dx - CANVAS_W * 0.5) * sx);
        int y = std::lround(client.bottom * 0.5 + (trackY - CANVAS_H * 0.5) * sy);
        windowProc(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
    };
    const auto checkDefaults = [](const Frame& frame) {
        const int expected[] = {100, 100, 100, 20, DEFAULT_GRASS, DEFAULT_GRASS_SCALE};
        for (size_t i = 0; i < sliders.size(); ++i)
            if (frame.*sliders[i].offset + sliders[i].origin != expected[i])
                throw std::runtime_error("Incorrect slider defaults");
    };
    checkDefaults(input);
    syncMode(window, PLAYING);
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    if (draggedOffset) throw std::runtime_error("Hidden slider accepted input");
    syncMode(window, PAUSED);
    auto saved = [](int scene, int glow) {
        Frame restored{};
        loadDisplaySettings(restored);
        return 100 + restored.brightnessOffset == scene && 100 + restored.glowOffset == glow;
    };
    const bool hadSettings = std::filesystem::exists(settingsPath);
    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, 150);
    if (draggedOffset || input.brightnessOffset || input.glowOffset != -29)
        throw std::runtime_error("Slider accepted a click on the board");
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    mouse(WM_LBUTTONUP, 0, SCENE_Y);
    if (std::filesystem::exists(settingsPath) != hadSettings || !saved(100, 71))
        throw std::runtime_error("Unchanged sliders created settings");
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    mouse(WM_MOUSEMOVE, SLIDER_HALF + 20, SPEED_Y);
    if (pauseView() != PAUSE_BRIGHTNESS || 100 + input.brightnessOffset != BRIGHTNESS_MAX ||
        input.glowOffset != -29 || !saved(100, 71))
        throw std::runtime_error("Scene drag crossed tracks or saved too early");
    mouse(WM_LBUTTONUP, SLIDER_HALF + 20, SPEED_Y);
    mouse(WM_MOUSEMOVE, 0, SCENE_Y);
    if (pauseView() != PAUSE_NORMAL || draggedOffset || GetCapture() == window || !saved(BRIGHTNESS_MAX, 71))
        throw std::runtime_error("Scene slider release failed");
    mouse(WM_LBUTTONDOWN, 0, SCENE_Y);
    ReleaseCapture();
    if (draggedOffset || !saved(100, 71))
        throw std::runtime_error("Scene slider capture loss failed");

    auto playSaved = [](uint index) {
        Frame restored{};
        loadPlaySettings(restored);
        return sliders[index].origin + restored.*sliders[index].offset;
    };
    for (uint i = 1; i < sliders.size(); ++i) {
        const auto& slider = sliders[i];
        const int baseline = slider.defaultValue;
        const int defaultOffset = baseline - slider.origin;
        const int defaultThumb = thumbPosition(slider, defaultOffset);
        mouse(WM_LBUTTONDOWN, defaultThumb, slider.y, slider.x);
        mouse(WM_LBUTTONUP, defaultThumb, slider.y, slider.x);
        if (input.*slider.offset != defaultOffset || playSaved(i) != baseline)
            throw std::runtime_error("Default slider value changed on a thumb click");
        mouse(WM_LBUTTONDOWN, -slider.half, slider.y, slider.x);
        mouse(WM_MOUSEMOVE, -slider.half - 40, SCENE_Y, slider.x);
        if (!draggedOffset || input.*slider.offset != slider.minimum - slider.origin || playSaved(i) != baseline ||
            input.brightnessOffset || input.glowOffset != DEFAULT_RADIUS - 100)
            throw std::runtime_error("Slider minimum, drag isolation or deferred save failed");
        mouse(WM_LBUTTONUP, -slider.half - 40, SCENE_Y, slider.x);
        if (playSaved(i) != slider.minimum || draggedOffset)
            throw std::runtime_error("Slider minimum was not saved");
        mouse(WM_LBUTTONDOWN, slider.half + 8, slider.y, slider.x);
        mouse(WM_LBUTTONUP, slider.half + 40, slider.y, slider.x);
        if (input.*slider.offset != slider.maximum - slider.origin || playSaved(i) != slider.maximum)
            throw std::runtime_error("Slider maximum was not clamped and saved");
        mouse(WM_LBUTTONDOWN, 0, slider.y, slider.x);
        ReleaseCapture();
        const int midpoint = slider.scale == SliderScale::Music ? 13 : baseline;
        if (draggedOffset || playSaved(i) != midpoint)
            throw std::runtime_error("Slider capture loss did not save");
        const int exact = i == 2 ? 137 : 37;
        saveSetting(slider.section, slider.key, exact);
        loadPlaySettings(input);
        const int thumb = thumbPosition(slider, input.*slider.offset);
        mouse(WM_LBUTTONDOWN, thumb + 3, slider.y, slider.x);
        mouse(WM_LBUTTONUP, thumb + 3, slider.y, slider.x);
        if (input.*slider.offset != exact - slider.origin || playSaved(i) != exact)
            throw std::runtime_error("Clicking a loaded slider thumb changed the exact value");
        mouse(WM_LBUTTONDOWN, thumb + 3, slider.y, slider.x);
        mouse(WM_MOUSEMOVE, defaultThumb + 3, slider.y, slider.x);
        mouse(WM_LBUTTONUP, defaultThumb + 3, slider.y, slider.x);
        if (input.*slider.offset != defaultOffset || playSaved(i) != baseline)
            throw std::runtime_error("Cannot restore the slider default");
    }

    // The meadow rows are gone from the panel, so a click in the space they used
    // to occupy must grab nothing and the plants keep their fixed size and count.
    for (int y : {int(SCENE_Y + 4 * SLIDER_STEP), int(SCENE_Y + 5 * SLIDER_STEP)}) {
        mouse(WM_LBUTTONDOWN, 0, y);
        mouse(WM_MOUSEMOVE, SLIDER_HALF, y);
        mouse(WM_LBUTTONUP, SLIDER_HALF, y);
        if (draggedOffset || pauseView() != PAUSE_NORMAL || input.grassOffset || input.grassScaleOffset)
            throw std::runtime_error("Removed meadow rows still respond to the mouse");
    }

    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, MUSIC_Y);
    mouse(WM_MOUSEMOVE, -SLIDER_HALF, VOLUME_Y);
    mouse(WM_LBUTTONUP, -SLIDER_HALF, VOLUME_Y);
    if (input.musicOffset != -DEFAULT_MUSIC_VOLUME || input.volumeOffset || playSaved(3) || playSaved(1) != 100)
        throw std::runtime_error("Dragging music across effects changed the wrong volume");
    const int musicDefault = thumbPosition(sliders[3], 0);
    mouse(WM_LBUTTONDOWN, musicDefault, MUSIC_Y);
    mouse(WM_LBUTTONUP, musicDefault, MUSIC_Y);
    if (playSaved(3) != DEFAULT_MUSIC_VOLUME) throw std::runtime_error("Music volume did not restore");

    // Exercise the actual drag path at pixel resolution in both window modes.
    // Every quiet percentage must be reachable before the 80% track boundary.
    std::array<bool, 21> quietValues{};
    int previous = 0;
    mouse(WM_LBUTTONDOWN, -SLIDER_HALF, MUSIC_Y);
    for (int dx = -SLIDER_HALF; dx <= SLIDER_HALF; ++dx) {
        mouse(WM_MOUSEMOVE, dx, MUSIC_Y);
        const int value = DEFAULT_MUSIC_VOLUME + input.musicOffset;
        if (value < previous || input.volumeOffset || playSaved(3) != DEFAULT_MUSIC_VOLUME)
            throw std::runtime_error("Music fine adjustment reversed, changed effects or saved before release");
        const float position = float(dx + SLIDER_HALF) / (2 * SLIDER_HALF);
        if (value <= 20 && position <= .805f) quietValues[value] = true;
        if (dx == 0 && value != 13)
            throw std::runtime_error("Music midpoint must select 13 percent");
        if (dx == SLIDER_HALF * 3 / 5 && value != 20)
            throw std::runtime_error("Music fine range must occupy 80 percent of the track");
        previous = value;
    }
    mouse(WM_LBUTTONUP, SLIDER_HALF, MUSIC_Y);
    if (playSaved(3) != 100 || !std::all_of(quietValues.begin(), quietValues.end(), [](bool seen) { return seen; }))
        throw std::runtime_error("Music fine adjustment skipped a quiet percentage or lost the maximum");
    for (int percent = 0; percent <= 100; ++percent) {
        saveSetting(L"Audio", L"MusicPercent", percent);
        loadPlaySettings(input);
        const int thumb = thumbPosition(sliders[3], input.musicOffset);
        mouse(WM_LBUTTONDOWN, thumb, MUSIC_Y);
        mouse(WM_LBUTTONUP, thumb, MUSIC_Y);
        if (playSaved(3) != percent || input.musicOffset != percent - DEFAULT_MUSIC_VOLUME)
            throw std::runtime_error("Clicking a nonlinear music thumb changed its saved percentage");
    }
    mouse(WM_LBUTTONDOWN, musicDefault, MUSIC_Y);
    mouse(WM_LBUTTONUP, musicDefault, MUSIC_Y);
    for (const auto& slider : sliders) {
        const int mark = thumbPosition(slider, slider.defaultValue - slider.origin);
        mouse(WM_LBUTTONDOWN, -slider.half, slider.y);
        mouse(WM_MOUSEMOVE, mark - 4, slider.y);
        if (input.*slider.offset + slider.origin != slider.defaultValue)
            throw std::runtime_error("Slider did not snap to the default tick");
        mouse(WM_MOUSEMOVE, mark - 30, slider.y);
        if (input.*slider.offset + slider.origin >= slider.defaultValue)
            throw std::runtime_error("Slider failed to leave the snap zone");
        mouse(WM_LBUTTONUP, mark + 4, slider.y);
        if (input.*slider.offset + slider.origin != slider.defaultValue)
            throw std::runtime_error("Slider lost its default on release");
    }
    lastPreviewMs = 0;
    previewPending = false;
    mouse(WM_LBUTTONDOWN, 0, VOLUME_Y);
    if (!takeVolumePreview(500)) throw std::runtime_error("Missing volume sample");
    mouse(WM_MOUSEMOVE, -50, VOLUME_Y);
    if (takeVolumePreview(550) || !takeVolumePreview(720) || takeVolumePreview(950))
        throw std::runtime_error("Incorrect volume sample throttling");
    mouse(WM_MOUSEMOVE, -SLIDER_HALF, VOLUME_Y);
    if (takeVolumePreview(1000)) throw std::runtime_error("Zero volume sample");
    input.soundOff = 1;
    mouse(WM_LBUTTONUP, 0, VOLUME_Y);
    if (takeVolumePreview(1300)) throw std::runtime_error("Muted volume sample");
    input.soundOff = 0;
    for (const auto& slider : sliders) {
        input.*slider.offset = slider.minimum - slider.origin;
        saveSetting(slider.section, slider.key, slider.minimum);
    }
    const auto actions = input.actions;
    mouse(WM_MOUSEMOVE, 0, DEFAULTS_Y, DEFAULTS_X);
    if (input.hover != DEFAULTS_HIT) throw std::runtime_error("Defaults hover failed");
    mouse(WM_LBUTTONDOWN, 0, DEFAULTS_Y, DEFAULTS_X);
    mouse(WM_LBUTTONUP, 0, DEFAULTS_Y, DEFAULTS_X);
    if (input.dialogAction != DEFAULTS_HIT || dialogChoice != CANCEL_HIT)
        throw std::runtime_error("Mouse defaults skipped confirmation");
    mouse(WM_LBUTTONDOWN, 0, CHOICE_Y, CANCEL_X);
    for (const auto& slider : sliders)
        if (input.*slider.offset + slider.origin != slider.minimum || readOffset(slider) + slider.origin != slider.minimum)
            throw std::runtime_error("Cancelling defaults changed a saved setting");
    mouse(WM_LBUTTONDOWN, 0, DEFAULTS_Y, DEFAULTS_X);
    mouse(WM_LBUTTONDOWN, 0, CHOICE_Y, ACCEPT_X);
    if (!panelOpen || input.actions != actions) throw std::runtime_error("Restoring sliders triggered a game action");
    checkDefaults(input);
    Frame restored{};
    loadDisplaySettings(restored);
    loadPlaySettings(restored);
    checkDefaults(restored);
}

static void smokeFooter(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    double sx = double(client.right) / CANVAS_W, sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    auto mouse = [&](UINT message, int x, int y) {
        int cx = std::lround(client.right * .5 + (x - CANVAS_W * .5) * sx);
        int cy = std::lround(client.bottom * .5 + (y - CANVAS_H * .5) * sy);
        windowProc(window, message, 0, MAKELPARAM(cx, cy));
    };
    for (uint mode : {PLAYING, FROZEN}) {
        syncMode(window, mode);
        for (int x : {MENU_LEFT + 20, FREEZE_LEFT + 110, FULLSCREEN_LEFT + 20, SHOT_LEFT + 20, REWIND_LEFT + 20}) {
            mouse(WM_MOUSEMOVE, x, FOOTER_CENTER);
            if (input.hover != FooterHit(x, FOOTER_CENTER, mode))
                throw std::runtime_error("Incorrect inline footer hit area");
        }
        mouse(WM_MOUSEMOVE, 150, 786);
        if (input.hover) throw std::runtime_error("Stale Space hit area");
        mouse(WM_LBUTTONDOWN, FREEZE_LEFT + 35, FOOTER_CENTER);
        mouse(WM_LBUTTONUP, FREEZE_LEFT + 35, FOOTER_CENTER);
        if (input.hover != FREEZE_HIT || input.actions != ACTION_START || panelOpen)
            throw std::runtime_error("Space footer click failed");
        input.actions = 0;
    }
    syncMode(window, READY);
    RECT oldBounds{}, newBounds{};
    if (!GetWindowRect(window, &oldBounds)) throw std::runtime_error("Cannot read fullscreen fixture");
    const uint fullscreen = input.fullscreenWidth;
    // Recompute the canvas transform after each fullscreen change.
    auto fullClick = [&] {
        GetClientRect(window, &client);
        sx = double(client.right) / CANVAS_W;
        sy = double(client.bottom) / CANVAS_H;
        if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
        mouse(WM_LBUTTONDOWN, FULLSCREEN_LEFT + 32, FOOTER_CENTER);
        mouse(WM_LBUTTONUP, FULLSCREEN_LEFT + 32, FOOTER_CENTER);
    };
    fullClick();
    if (bool(input.fullscreenWidth) == bool(fullscreen))
        throw std::runtime_error("Fullscreen footer did not toggle");
    fullClick();
    GetClientRect(window, &client);
    sx = double(client.right) / CANVAS_W;
    sy = double(client.bottom) / CANVAS_H;
    if (input.fullscreenWidth) sx = sy = std::min(sx, sy);
    if (input.fullscreenWidth != fullscreen || !GetWindowRect(window, &newBounds) || !EqualRect(&oldBounds, &newBounds))
        throw std::runtime_error("Fullscreen footer did not restore the window");
    input.actions &= ~ACTION_CHECK_DISPLAY;
    auto blocked = [&](int x, int y) {
        const auto language = input.language;
        const auto actions = input.actions;
        mouse(WM_MOUSEMOVE, x, y);
        if (input.hover) throw std::runtime_error("Dimmed UI accepted hover");
        mouse(WM_LBUTTONDOWN, x, y);
        if (input.hover || input.language != language || input.actions != actions ||
            captureRequested || mouseDirection || mouseUndoHeld || draggedOffset)
            throw std::runtime_error("Dimmed UI accepted click");
        mouse(WM_LBUTTONUP, x, y);
    };
    for (uint pad : {0u, 1u}) {
        panelOpen = true;
        input.padHints = pad;
        blocked(CN_X, FLAG_Y);
        blocked(US_X, FLAG_Y);
        for (uint i = 0; i < FOOTER_COUNT; ++i) {
            if (KEY_Y[i] >= FOOTER_Y) blocked(KEY_X[i] + 12, KEY_Y[i] + 17);
            else {
                mouse(WM_MOUSEMOVE, KEY_X[i] + 12, KEY_Y[i] + 17);
                if (input.hover != i + 1) throw std::runtime_error("Panel hover failed");
            }
        }
        panelOpen = false;
        mouse(WM_LBUTTONDOWN, KEY_X[PRIMARY_HIT - 1] + 12, FOOTER_CENTER);
        if (!(input.actions & ACTION_SPACE)) throw std::runtime_error("Pause footer click failed");
        input.actions &= ~ACTION_SPACE;
        mouse(WM_LBUTTONDOWN, KEY_X[SHOT_HIT - 1] + 12, FOOTER_CENTER);
        if (!captureRequested) throw std::runtime_error("Screenshot footer click failed");
        captureRequested = false;
    }
    constexpr uint directions[] = {LEFT, UP, DOWN, RIGHT};
    constexpr int padDx[] = {-18, 0, 0, 18}, padDy[] = {0, -18, 18, 0};
    for (uint i = 0; i < 4; ++i) {
        int x = PAD_X + padDx[i], y = FOOTER_CENTER + padDy[i];
        mouse(WM_MOUSEMOVE, x, y);
        if (input.hover != i + 1) throw std::runtime_error("D-pad hover failed");
        mouse(WM_LBUTTONDOWN, x, y);
        if (input.direction != directions[i] || mouseDirection != directions[i] + 1)
            throw std::runtime_error("D-pad direction failed");
        mouse(WM_LBUTTONUP, x, y);
        if (mouseDirection) throw std::runtime_error("D-pad release failed");
    }
    input.direction = NONE;
    for (int dx : {-20, 0, 20})
        for (int dy : {-20, 0, 20})
            if ((!dx) == (!dy)) blocked(PAD_X + dx, FOOTER_CENTER + dy);
    for (uint i = 4; i < FOOTER_COUNT; ++i) {
        if (KEY_Y[i] < FOOTER_Y) continue;
        for (uint dx : {8u, KEY_WIDTH[i] - 10}) {
            mouse(WM_MOUSEMOVE, KEY_X[i] + dx, KEY_Y[i] + 17);
            if (input.hover != i + 1) throw std::runtime_error("Footer hover or scaling failed");
        }
    }
    for (uint lang : {LANG_ZH, LANG_EN}) {
        const int x = lang == LANG_ZH ? CN_X : US_X;
        mouse(WM_MOUSEMOVE, x, FLAG_Y);
        if (input.hover != (lang == LANG_ZH ? FLAG_CN : FLAG_US))
            throw std::runtime_error("Language hover failed");
        mouse(WM_LBUTTONDOWN, x, FLAG_Y);
        mouse(WM_LBUTTONUP, x, FLAG_Y);
        if (input.language != lang || loadLanguage(lang == LANG_ZH ? 0x0409 : 0x0404) != lang)
            throw std::runtime_error("Language click or persistence failed");
    }
    if (!input.padHints) throw std::runtime_error("Mouse changed controller hints");
    windowProc(window, WM_KEYDOWN, 'G', 0);
    if (input.padHints) throw std::runtime_error("Keyboard did not restore key hints");
    panelOpen = true;
    mouse(WM_LBUTTONDOWN, 388, 345);
    mouse(WM_LBUTTONUP, 388, 345);
    if (!(input.actions & ACTION_SAFETY)) throw std::runtime_error("Safety label click failed");
    mouse(WM_LBUTTONDOWN, 310, 345);
    mouse(WM_LBUTTONUP, 310, 345);
    if (input.actions & ACTION_SAFETY) throw std::runtime_error("Safety row click failed");
    panelOpen = false;
    mouse(WM_LBUTTONDOWN, KEY_X[UNDO_HIT - 1] + 140, FOOTER_CENTER);
    if (pauseView() != PAUSE_REWIND || !undoDue(input)) throw std::runtime_error("Undo label click failed");
    input.actions &= ~ACTION_UNDO;
    Frame fast{50, NONE};
    fast.speedOffset = 200;
    if (undoDue(fast) || undoDue(fast)) throw std::runtime_error("Mouse undo repeated too early");
    fast.deltaMs = 49;
    if (undoDue(fast)) throw std::runtime_error("Mouse undo repeated before 150 ms");
    fast.deltaMs = 1;
    if (!undoDue(fast)) throw std::runtime_error("Mouse undo missed the first repeat");
    fast.deltaMs = 50;
    if (!undoDue(fast)) throw std::runtime_error("Held undo button failed at 3x");
    mouse(WM_LBUTTONUP, 310, 345);
    if (pauseView() != PAUSE_NORMAL || undoDue(fast)) throw std::runtime_error("Undo continued after releasing outside the button");
    panelOpen = true;
    mouse(WM_LBUTTONDOWN, KEY_X[RESET_HIT - 1] + 60, KEY_Y[RESET_HIT - 1] + 17);
    if (input.dialogAction != RESET_HIT || dialogChoice != CANCEL_HIT || input.actions)
        throw std::runtime_error("Mouse reset bypassed confirmation");
    mouse(WM_LBUTTONDOWN, CANCEL_X, CHOICE_Y);
    if (input.actions || dialogChoice) throw std::runtime_error("Mouse reset cancellation failed");
    mouse(WM_LBUTTONDOWN, EXIT_X, EXIT_Y);
    mouse(WM_LBUTTONUP, EXIT_X, EXIT_Y);
    mouse(WM_LBUTTONDOWN, 388, 345);
    if (dialogChoice != CANCEL_HIT || input.actions || draggedOffset)
        throw std::runtime_error("Exit dialog allowed a background click");
    mouse(WM_LBUTTONDOWN, CANCEL_X, CHOICE_Y);
    if (dialogChoice) throw std::runtime_error("Mouse cancel failed");
    gameFrame(window, {.activity = true});
    mouse(WM_LBUTTONDOWN, 772, 208);
    if (!confirmPending || input.actions) throw std::runtime_error("A prompt resumed the game");
    confirmPending = false;
    mouse(WM_LBUTTONDOWN, 920, 208);
    if (!(input.actions & ACTION_SPACE)) throw std::runtime_error("B prompt did not leave pause");
    input.actions &= ~ACTION_SPACE;
    windowProc(window, WM_KEYDOWN, 'C', 0);
    if (input.actions || input.padHints) throw std::runtime_error("C shortcut still active");
    for (int x : {645, 720, 780}) {
        mouse(WM_LBUTTONDOWN, x, 208);
        if (!confirmPending || input.actions) throw std::runtime_error("Confirm prompt click failed");
        confirmPending = false;
    }
    mouse(WM_LBUTTONDOWN, 899, 208);
    mouse(WM_LBUTTONUP, 899, 208);
    if (!(input.actions & ACTION_SPACE)) throw std::runtime_error("Resume prompt click failed");
    input.actions &= ~ACTION_SPACE;
    panelOpen = false;
    mouse(WM_LBUTTONDOWN, 388, 345);
    if (input.hover || (input.actions & ACTION_SAFETY)) throw std::runtime_error("Hidden panel accepted click");
    for (uint i = 0; i < 4; ++i) {
        mouse(WM_MOUSEMOVE, KEY_X[i] + 8, KEY_Y[i] + 12);
        if (input.hover != i + 1) throw std::runtime_error("WASD hover failed");
        const int x = KEY_X[i] + MOVE_SIZE / 2, y = KEY_Y[i] + MOVE_SIZE / 2;
        mouse(WM_LBUTTONDOWN, x, y);
        if (mouseDirection != directions[i] + 1 || input.direction != directions[i])
            throw std::runtime_error("Mouse direction failed");
        mouse(WM_LBUTTONUP, x, y);
        if (mouseDirection) throw std::runtime_error("Direction stuck on release");
    }
    if (KEY_X[1] != KEY_X[2] || KEY_Y[1] + MOVE_SIZE != KEY_Y[2] ||
        KEY_X[0] + MOVE_SIZE != KEY_X[2] || KEY_X[2] + MOVE_SIZE != KEY_X[3] ||
        KEY_Y[0] != KEY_Y[2] || KEY_Y[3] != KEY_Y[2] ||
        KeyHit(KEY_X[0] + 13, MOVE_TOP + 13, false) || KeyHit(KEY_X[3] + 13, MOVE_TOP + 13, false))
        throw std::runtime_error("Invalid WASD layout");
    input.direction = NONE;
    windowProc(window, WM_MOUSELEAVE, 0, 0);
    if (input.hover || mouseDirection) throw std::runtime_error("Stuck mouse control");
}

void smokeDisplay(HWND window, Gpu& gpu) {
    using namespace std::chrono;
    FrameRate rate{};
    const auto epoch = rate.start;
    for (int i = 1; i <= 36; ++i) rate.presented(epoch + microseconds(250000 * i / 36));
    if (rate.fps != 144) throw std::runtime_error("Incorrect frame rate");
    const auto start = rate.start;
    for (int i = 1; i <= 4; ++i) rate.presented(start + milliseconds(i * 100));
    if (rate.fps != 10) throw std::runtime_error("Incorrect frame rate after slow frames");
    if (!GetClassLongPtrW(window, GCLP_HICON) || !GetClassLongPtrW(window, GCLP_HICONSM))
        throw std::runtime_error("Missing window icon");
    // Exercise the actual callback without sending input to the desktop.
    Snapshot escape;
    gpu.submit({0, NONE, ACTION_INIT}, &escape);
    auto checkKey = [&](WPARAM key, uint expected) {
        windowProc(window, WM_KEYDOWN, key, 0);
        Frame frame = input;
        input.actions = 0;
        windowProc(window, WM_KEYDOWN, key, 1LL << 30);
        windowProc(window, WM_KEYUP, key, 0);
        MSG message{};
        if (frame.actions != (key == VK_SPACE ? ACTION_START : ACTION_ESCAPE) || input.actions ||
            PeekMessageW(&message, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE))
            throw std::runtime_error("Keyboard binding, key repeat or quit handling failed");
        gpu.submit(frame, &escape);
        if (escape.state.header.mode != expected) throw std::runtime_error("Keyboard transition failed");
    };
    auto pressX = [&](uint expected) {
        syncMode(window, escape.state.header.mode);
        auto frame = gameFrame(window, {.freeze = true, .activity = true});
        if (!frame.padHints || frame.actions != (ShowFreeze(escape.state.header.mode) ? ACTION_START : 0u))
            throw std::runtime_error("Unexpected gamepad X action");
        gpu.submit(frame, &escape);
        if (escape.state.header.mode != expected) throw std::runtime_error("Gamepad X transition failed");
    };
    pressX(READY);
    checkKey(VK_ESCAPE, READY);
    checkKey(VK_SPACE, PLAYING);
    pressX(FROZEN);
    pressX(PLAYING);
    checkKey(VK_SPACE, FROZEN);
    checkKey(VK_SPACE, PLAYING);
    checkKey(VK_SPACE, FROZEN);
    checkKey(VK_ESCAPE, FROZEN_MENU);
    pressX(FROZEN_MENU);
    checkKey(VK_ESCAPE, FROZEN);
    syncMode(window, FROZEN);
    checkKey(VK_SPACE, PLAYING);
    checkKey(VK_ESCAPE, PAUSED);
    syncMode(window, PAUSED);
    checkKey(VK_ESCAPE, FROZEN);
    pressX(PLAYING);
    syncMode(window, PLAYING);
    for (uint result : {LOST, WON}) {
        escape.state.header.mode = result;
        gpu.restoreState(escape.state);
        checkKey(VK_ESCAPE, result);
        checkKey(VK_SPACE, PLAYING);
        if (escape.state.header.soundEvents != SOUND_START)
            throw std::runtime_error("Space did not restart the round");
    }
    if (FooterHit(380, FOOTER_CENTER, READY) != PRIMARY_HIT || FooterHit(620, FOOTER_CENTER, READY) != FULLSCREEN_HIT || FooterHit(780, FOOTER_CENTER, READY) != SHOT_HIT)
        throw std::runtime_error("Unexpected footer action after Esc remap");
    std::puts("Space start, freeze, resume and retry, gamepad X freeze and resume, Esc menu from freeze passed.");
    windowProc(window, WM_KEYDOWN, 'G', 0);
    if (input.actions || input.direction != NONE) throw std::runtime_error("Unexpected G binding");
    for (WPARAM key : {'E', 'Q'}) {
        for (int percent : {10, 77, 100, 300}) {
            windowProc(window, WM_KEYDOWN, key, 0);
            if (pauseView() != PAUSE_REWIND || !undoDue(input)) throw std::runtime_error("Undo key did not undo immediately");
            input.actions = 0;
            Frame held{17, NONE};
            held.speedOffset = percent - 100;
            uint repeats = 0;
            for (uint ms = 17; ms <= 3400; ms += 17) {
                windowProc(window, WM_KEYDOWN, key, 1LL << 30);
                const uint initialMs = std::min(ms, 153u); // Nine 17 ms frames cross the 150 ms threshold.
                const uint units = initialMs * std::min(percent, 100) + (ms - initialMs) * percent;
                if (input.actions || (repeats += undoDue(held)) != units / MOVE_PERIOD_UNITS)
                    throw std::runtime_error("Undo key repeat diverged from the movement clock");
            }
            windowProc(window, WM_KEYUP, key, 0);
            held.speedOffset = 200;
            held.deltaMs = 50;
            if (pauseView() != PAUSE_NORMAL || undoDue(held)) throw std::runtime_error("Undo key release failed");
        }
    }
    windowProc(window, WM_KEYDOWN, 'Q', 0);
    windowProc(window, WM_KEYDOWN, 'E', 0);
    windowProc(window, WM_KEYUP, 'Q', 0);
    if (!undoHeld()) throw std::runtime_error("Releasing Q cancelled held E");
    windowProc(window, WM_KEYUP, 'E', 0);
    if (undoHeld()) throw std::runtime_error("Undo keys stuck after release");
    input.actions = 0;
    std::puts("E and Q passed (tap, hold, repeat speed, overlapping releases).");
    windowProc(window, WM_KEYDOWN, 'D', 0);
    windowProc(window, WM_KEYDOWN, VK_UP, 0);
    windowProc(window, WM_KEYUP, VK_UP, 0);
    if (input.heldDirection != RIGHT + 1) throw std::runtime_error("Held direction lost");
    windowProc(window, WM_KEYUP, 'D', 0);
    if (input.heldDirection) throw std::runtime_error("Held direction stuck");
    input.direction = NONE;
    if (HIMC context = ImmGetContext(window)) {
        ImmReleaseContext(window, context);
        throw std::runtime_error("Game window still accepts IME composition");
    }
    // Drive a safe path through the window callback and the movement shader.
    Snapshot controls;
    gpu.submit({0, NONE, ACTION_INIT}, &controls);
    gpu.submit({0, NONE, ACTION_SAFETY}, &controls);
    uint head = controls.state.header.head;
    auto tap = [&](WPARAM key, int offset) {
        windowProc(window, WM_KEYDOWN, key, 0);
        gpu.submit(input, &controls);
        head += offset;
        if (controls.state.header.head != head) throw std::runtime_error("WASD movement failed");
        input.direction = NONE;
        windowProc(window, WM_KEYUP, key, 0);
        gpu.submit(input, &controls);
        if (controls.state.header.moving || input.heldDirection) throw std::runtime_error("WASD release failed");
    };
    tap('W', -int(COLS));
    tap('D', 1);
    tap('S', COLS);
    tap('S', COLS);
    tap('A', -1);
    std::puts("WASD passed (window input, GPU movement, release, IME isolation).");
    gpu.submit({0, NONE, ACTION_INIT}, &controls);
    gpu.submit({0, NONE, ACTION_SAFETY}, &controls);
    head = controls.state.header.head;
    gpu.submit(gameFrame(window, {.direction = UP, .turn = true}), &controls);
    if (controls.state.header.head != head - COLS) throw std::runtime_error("Gamepad turn failed");
    gpu.submit(gameFrame(window, {}), &controls);
    if (controls.state.header.moving) throw std::runtime_error("Gamepad release failed");
    gpu.submit(gameFrame(window, {.pause = true}), &controls);
    if (controls.state.header.mode != PAUSED) throw std::runtime_error("Gamepad pause failed");
    if (gameFrame(window, {}).padHints) throw std::runtime_error("Idle controller changed keyboard hints");
    panelOpen = true;
    Snapshot padView;
    gpu.submit(gameFrame(window, {.activity = true}), &padView);
    auto changed = [&](uint x, uint y, uint width) {
        uint count = 0;
        for (uint row = y; row < y + 30; ++row) {
            for (uint col = x; col < x + width; ++col) {
                uint i = row * CANVAS_W + col;
                if (!controls.rgba.empty()) count += controls.rgba[i] != padView.rgba[i];
                else count += controls.rgba16f[4 * i] != padView.rgba16f[4 * i];
            }
        }
        return count > 50;
    };
    for (uint i : {0u, 1u, 2u, 3u, 5u, 7u})
        if (!changed(KEY_X[i], KEY_Y[i] + 2, KEY_WIDTH[i])) throw std::runtime_error("Controller icon missing");
    if (changed(KEY_X[4], KEY_Y[4] + 2, 30)) throw std::runtime_error("Unexpected safety shortcut");
    if (changed(KEY_X[6], KEY_Y[6] + 2, 30)) throw std::runtime_error("Unexpected sound shortcut");
    if (!changed(738, 193, 100) || !changed(875, 193, 100)) throw std::runtime_error("Controller header prompts missing");
    windowProc(window, WM_KEYDOWN, 'G', 1LL << 30);
    if (!gameFrame(window, {}).padHints) throw std::runtime_error("Key repeat changed controller hints");
    windowProc(window, WM_KEYDOWN, 'G', 0);
    if (gameFrame(window, {.direction = UP}).padHints) throw std::runtime_error("Held pad changed key hints");
    if (!gameFrame(window, {.activity = true}).padHints || gameFrame(window, {.disconnected = true}).padHints)
        throw std::runtime_error("Controller disconnect did not restore key hints");
    std::puts("Input hints passed (footer, pause panel, resume, held controls, disconnect).");
    const Frame beforeMenu = input;
    auto navigate = [&](uint direction) {
        Frame frame = gameFrame(window, {.direction = direction, .turn = true, .activity = true});
        if (frame.direction != NONE || frame.heldDirection || frame.actions)
            throw std::runtime_error("Pause navigation leaked into gameplay");
        return frame;
    };
    auto selected = gameFrame(window, {.activity = true});
    if (selected.menuFocus != RESET_HIT) throw std::runtime_error("Pause menu initial focus failed");
    gpu.submit(selected, &padView);
    if (!changed(288, MENU_TOP, 12)) throw std::runtime_error("Action highlight missing");
    if (navigate(DOWN).menuFocus != 5) throw std::runtime_error("Safety row missing");
    auto safety = gameFrame(window, {.undo = true, .undoHeld = true, .activity = true});
    if (safety.actions != ACTION_SAFETY) throw std::runtime_error("Action confirmation failed");
    input.actions = 0;
    selected = navigate(DOWN);
    if (selected.menuFocus != SCENE_Y) throw std::runtime_error("Brightness row missing");
    gpu.submit(selected, &padView);
    if (!changed(SLIDER_X - SLIDER_HALF - 24, SCENE_Y - 23, 16) || padView.state.header.mode != PAUSED)
        throw std::runtime_error("Slider focus missing or navigation resumed the game");
    int brightness = input.brightnessOffset;
    if (gameFrame(window, {.rightShoulder = true, .activity = true}).menuFocus != 12 ||
        navigate(LEFT).menuFocus != SCENE_Y)
        throw std::runtime_error("Horizontal navigation missed the brightness row");
    input.deltaMs = 900;
    if (gameFrame(window, {.direction = LEFT}).brightnessOffset != brightness)
        throw std::runtime_error("Held direction adjusted brightness after changing columns");
    input.deltaMs = 0;
    if (navigate(RIGHT).brightnessOffset != brightness + 1)
        throw std::runtime_error("Pause slider step failed");
    input.deltaMs = 900;
    if (gameFrame(window, {.direction = RIGHT}).brightnessOffset <= brightness + 2)
        throw std::runtime_error("Pause slider acceleration failed");
    input.deltaMs = 0;
    if (gameFrame(window, {.undo = true, .undoHeld = true, .activity = true}).menuFocus != SCENE_Y)
        throw std::runtime_error("Slider confirmation failed");
    auto keyMenu = [&](WPARAM key) {
        windowProc(window, WM_KEYDOWN, key, 0);
        auto frame = gameFrame(window, {});
        input.direction = NONE;
        input.actions = 0;
        windowProc(window, WM_KEYUP, key, 0);
        if (frame.direction != NONE || frame.heldDirection || frame.padHints)
            throw std::runtime_error("Keyboard menu input leaked into play");
        return frame;
    };
    keyMenu(VK_UP);
    keyMenu(VK_UP);
    for (size_t row = 0; row < rightRows; ++row) {
        if (keyMenu(VK_TAB).menuFocus != menuItems[row + rightColumn])
            throw std::runtime_error("Tab lost the slider row");
        if (keyMenu(VK_TAB).menuFocus != menuItems[row])
            throw std::runtime_error("Tab lost the action row");
        if (row + 1 < rightRows) keyMenu(VK_DOWN);
    }
    // The last left row is now the music slider, and the right column ends with
    // the two panel buttons.
    if (keyMenu(VK_TAB).menuFocus != DEFAULTS_HIT || keyMenu(VK_UP).menuFocus != EXIT_HIT ||
        keyMenu(VK_DOWN).menuFocus != DEFAULTS_HIT || keyMenu(VK_TAB).menuFocus != MUSIC_Y ||
        keyMenu(VK_TAB).menuFocus != DEFAULTS_HIT || keyMenu(VK_DOWN).menuFocus != RESET_HIT)
        throw std::runtime_error("Slider navigation failed");
    windowProc(window, WM_KEYDOWN, VK_TAB, 1LL << 30);
    if (gameFrame(window, {}).menuFocus != RESET_HIT)
        throw std::runtime_error("Tab repeat changed columns");
    keyMenu(VK_DOWN);
    keyMenu(VK_DOWN);
    auto speed = input.speedOffset;
    if (keyMenu('S').menuFocus != SPEED_Y || keyMenu(VK_RIGHT).speedOffset != speed + 1 ||
        keyMenu('A').speedOffset != speed || keyMenu(VK_UP).menuFocus != SCENE_Y ||
        keyMenu(VK_DOWN).menuFocus != SPEED_Y || keyMenu('D').speedOffset != speed + 1 ||
        keyMenu(VK_LEFT).speedOffset != speed || keyMenu('W').menuFocus != SCENE_Y)
        throw std::runtime_error("Keyboard pause navigation failed");
    keyMenu(VK_UP);
    if (keyMenu(VK_RIGHT).menuFocus != 7 || keyMenu(VK_LEFT).menuFocus != 5 ||
        keyMenu('D').menuFocus != 7 || keyMenu('A').menuFocus != 5 ||
        navigate(RIGHT).menuFocus != 7 || navigate(LEFT).menuFocus != 5)
        throw std::runtime_error("Horizontal navigation lost the toggle row");
    if (gameFrame(window, {.rightShoulder = true, .activity = true}).menuFocus != 7 ||
        gameFrame(window, {.leftShoulder = true, .activity = true}).menuFocus != 5 ||
        keyMenu(VK_RETURN).actions != ACTION_SAFETY)
        throw std::runtime_error("Shoulder navigation or Enter failed");
    gameFrame(window, {.select = true, .activity = true});
    if (!captureRequested) throw std::runtime_error("Select did not request a screenshot");
    captureRequested = false;
    for (size_t i = 0; i < std::size(menuItems); ++i) {
        selected = navigate(i ? DOWN : UP);
        if (selected.menuFocus != menuItems[i] || FooterShortcut(selected.menuFocus)) throw std::runtime_error("Pause traversal failed");
        if (selected.menuFocus == RESET_HIT) {
            Frame prompt = keyMenu(VK_SPACE);
            if (prompt.dialogAction != RESET_HIT || prompt.menuFocus != CANCEL_HIT || prompt.actions)
                throw std::runtime_error("Reset did not default to Cancel");
            gpu.submit(prompt, &padView);
            Frame cancel = keyMenu(VK_SPACE);
            gpu.submit(cancel, &padView);
            const auto& paused = padView.state.header;
            if (cancel.actions || cancel.dialogAction || cancel.menuFocus != RESET_HIT ||
                paused.mode != PAUSED || paused.head != controls.state.header.head ||
                paused.score != controls.state.header.score || paused.undoCount != controls.state.header.undoCount)
                throw std::runtime_error("Cancel changed paused progress");
            if (keyMenu(VK_RETURN).menuFocus != CANCEL_HIT || keyMenu(VK_ESCAPE).menuFocus != RESET_HIT)
                throw std::runtime_error("Esc did not cancel reset");
            auto confirm = [&] { return gameFrame(window, {.undo = true, .undoHeld = true, .activity = true}); };
            if (confirm().menuFocus != CANCEL_HIT || gameFrame(window, {.undoHeld = true}).menuFocus != CANCEL_HIT ||
                navigate(RIGHT).menuFocus != ACCEPT_HIT ||
                gameFrame(window, {.pause = true, .activity = true}).menuFocus != RESET_HIT)
                throw std::runtime_error("Held A or B bypassed reset cancellation");
            if (confirm().menuFocus != CANCEL_HIT || navigate(RIGHT).menuFocus != ACCEPT_HIT)
                throw std::runtime_error("Reopened reset dialog did not reset selection");
            Frame reset = confirm();
            if (reset.actions != ACTION_RESET || reset.dialogAction || undoHeld())
                throw std::runtime_error("Confirmed reset did not dispatch reset alone");
            gpu.submit(reset, &padView);
            if (padView.state.header.mode != READY || padView.state.header.score || padView.state.header.undoCount)
                throw std::runtime_error("Confirmed reset did not clear the round");
            gpu.restoreState(controls.state);
            input.actions = 0;
            std::puts("Reset confirmation passed (default cancel, preserved progress, Esc, held A, B, confirmed reset).");
        }

    }
    if (navigate(DOWN).menuFocus != RESET_HIT || navigate(UP).menuFocus != DEFAULTS_HIT)
        throw std::runtime_error("Pause menu wrap failed");
    const int adjusted = input.brightnessOffset;
    auto restore = gameFrame(window, {.undo = true, .undoHeld = true, .activity = true});
    if (!adjusted || restore.dialogAction != DEFAULTS_HIT || restore.menuFocus != CANCEL_HIT ||
        gameFrame(window, {.undoHeld = true}).menuFocus != CANCEL_HIT ||
        keyMenu(VK_RETURN).menuFocus != DEFAULTS_HIT || input.brightnessOffset != adjusted)
        throw std::runtime_error("Defaults did not preserve values on cancel");
    if (keyMenu(VK_RETURN).menuFocus != CANCEL_HIT || navigate(RIGHT).menuFocus != ACCEPT_HIT ||
        gameFrame(window, {.pause = true, .activity = true}).menuFocus != DEFAULTS_HIT ||
        input.brightnessOffset != adjusted)
        throw std::runtime_error("Back did not cancel defaults");
    if (keyMenu(VK_RETURN).menuFocus != CANCEL_HIT || keyMenu(VK_TAB).menuFocus != ACCEPT_HIT)
        throw std::runtime_error("Defaults did not reopen on Cancel");
    auto restored = gameFrame(window, {.undo = true, .undoHeld = true, .activity = true});
    if (restored.brightnessOffset || restored.actions || restored.dialogAction || !panelOpen)
        throw std::runtime_error("Restore defaults failed");
    std::puts("Defaults confirmation passed (held A, cancel, B, Tab, explicit restore).");
    if (navigate(UP).menuFocus != EXIT_HIT) throw std::runtime_error("Exit must be above defaults");
    auto dialog = gameFrame(window, {.undo = true, .undoHeld = true, .activity = true});
    if (dialog.menuFocus != CANCEL_HIT || dialog.actions || undoHeld())
        throw std::runtime_error("Exit did not open with Cancel focused");
    dialog.language = LANG_ZH;
    gpu.submit(dialog, &padView);
    if (!changed(CANCEL_X - 60, CHOICE_Y - 14, 120) || padView.state.header.mode != PAUSED)
        throw std::runtime_error("Exit dialog was not rendered while paused");
    if (gameFrame(window, {.undoHeld = true}).menuFocus != CANCEL_HIT ||
        navigate(RIGHT).menuFocus != ACCEPT_HIT ||
        gameFrame(window, {.pause = true, .activity = true}).menuFocus != EXIT_HIT)
        throw std::runtime_error("Controller exit cancellation failed");
    if (keyMenu(VK_RETURN).menuFocus != CANCEL_HIT || keyMenu(VK_ESCAPE).menuFocus != EXIT_HIT)
        throw std::runtime_error("Esc did not cancel exit");
    MSG close{};
    if (PeekMessageW(&close, window, WM_CLOSE, WM_CLOSE, PM_REMOVE))
        throw std::runtime_error("Cancel posted a close request");
    if (keyMenu(VK_RETURN).menuFocus != CANCEL_HIT || keyMenu(VK_TAB).menuFocus != ACCEPT_HIT)
        throw std::runtime_error("Exit dialog keyboard selection failed");
    keyMenu(VK_RETURN);
    if (!PeekMessageW(&close, window, WM_CLOSE, WM_CLOSE, PM_REMOVE))
        throw std::runtime_error("Confirmed exit did not request a normal close");
    std::puts("Exit confirmation passed (default cancel, held A, B, Esc, Tab, Enter, WM_CLOSE).");
    auto back = gameFrame(window, {.pause = true, .activity = true});
    if (back.actions != ACTION_SPACE || undoHeld()) throw std::runtime_error("Back triggered rewind");
    gpu.submit(back, &controls);
    syncMode(window, controls.state.header.mode);
    if (panelOpen || controls.state.header.mode != FROZEN)
        throw std::runtime_error("Gamepad Back did not close the menu into freeze");
    input = beforeMenu;
    gpu.submit(gameFrame(window, {.freeze = true, .activity = true}), &controls);
    syncMode(window, controls.state.header.mode);
    gameFrame(window, {.undoHeld = true});
    if (undoHeld() || controls.state.header.mode != PLAYING)
        throw std::runtime_error("Gamepad resume failed or held B triggered undo");
    std::puts("Pause menu passed (WASD, arrows, Tab on all rows, panel-only focus, A confirm, Enter, Space, shoulders, Select, wrap, GPU highlights, sliders, confirm, defaults, back).");
    if (!undoDue(gameFrame(window, {.undo = true, .undoHeld = true})) || pauseView() != PAUSE_REWIND)
        throw std::runtime_error("Gamepad undo failed");
    Frame repeat = gameFrame(window, {.undoHeld = true});
    repeat.speedOffset = 200;
    repeat.deltaMs = 50;
    if (undoDue(repeat) || undoDue(repeat) || !undoDue(repeat) || !undoDue(repeat) ||
        undoDue(gameFrame(window, {})) || pauseView() == PAUSE_REWIND)
        throw std::runtime_error("Gamepad undo repeat or release failed");
    std::puts("Gamepad frame controls passed (GPU turn, release, pause, resume, undo clock).");
    // Queue more turns than the shader can hold before advancing the clock.
    GameState path{};
    head = 13 * COLS + 12;
    path.header.mode = PLAYING;
    path.header.head = head;
    path.header.direction = RIGHT;
    path.header.moving = 1;
    path.header.length = INITIAL_LENGTH;
    path.header.appleCount = 1;
    path.cells[0] = APPLE_CELL;
    for (uint i = 0; i < INITIAL_LENGTH; ++i) path.cells[head - i] = INITIAL_LENGTH - i;
    gpu.restoreState(path);
    TurnBuffer turns;
    auto submitTurn = [&](Frame frame) {
        turns.prepare(frame);
        gpu.submit(frame, &controls);
        turns.observe(controls.state.header);
    };
    for (uint i = 0; i < 20; ++i) {
        WPARAM key = i % 2 ? VK_RIGHT : 'W';
        windowProc(window, WM_KEYDOWN, key, 0);
        windowProc(window, WM_KEYUP, key, 0);
        submitTurn({0, input.direction});
        input.direction = NONE;
    }
    for (uint i = 0; i < 20; ++i) {
        Frame tick{50, NONE};
        tick.speedOffset = PACE_MAX - 100;
        submitTurn(tick);
        head = i % 2 ? head + 1 : head - COLS;
        if (controls.state.header.head != head) throw std::runtime_error("Rapid key sequence lost a turn");
    }
    if (!turns.pending.empty() || turns.queued) throw std::runtime_error("Extra turns after rapid key sequence");
    std::puts("Rapid turns passed (20 taps before the first tick, keyboard callback and GPU queue).");

    path.header.safety = 1;
    head = path.header.head;
    gpu.restoreState(path);
    for (WPARAM key : std::array<WPARAM, 6>{'W', 'W', VK_RIGHT, VK_UP, 'D', 'D'}) {
        windowProc(window, WM_KEYDOWN, key, 0);
        Frame pressFrame{0, input.direction};
        input.direction = NONE;
        windowProc(window, WM_KEYUP, key, 0);
        submitTurn(pressFrame);
        head = key == 'W' || key == VK_UP ? head - COLS : head + 1;
        if (controls.state.header.head != head) throw std::runtime_error("Safety dropped a rapid tap");
    }
    submitTurn({50, NONE});
    if (controls.state.header.head != head || controls.state.header.moving)
        throw std::runtime_error("Safety kept moving after rapid taps");
    std::puts("Rapid safety taps passed (six steps with zero elapsed time, release to stop).");
    RECT before{}, after{};
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if (!GetWindowRect(window, &before) ||
        !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
        throw std::runtime_error("Cannot query window geometry");
    const uint initialHdr = gpu.hdrStatus();
    windowProc(window, WM_KEYDOWN, 'P', 0);
    if (!captureRequested) throw std::runtime_error("Screenshot key failed");
    captureRequested = false;
    windowProc(window, WM_KEYDOWN, 'P', 1LL << 30);
    if (captureRequested) throw std::runtime_error("Repeated screenshot key");
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(std::filesystem::temp_directory_path().c_str(), L"pgu", 0, temp))
        throw std::runtime_error("Cannot create temporary settings file");
    settingsPath = temp;
    struct TempSettings { ~TempSettings() { DeleteFileW(settingsPath.c_str()); } } tempSettings;
    WritePrivateProfileStringW(L"Display", L"Brightness", L"75", temp);
    WritePrivateProfileStringW(L"Display", L"RimPercent", L"275", temp);
    if (loadLanguage(0x0804) != LANG_ZH || loadLanguage(0x0404) != LANG_ZH ||
        loadLanguage(0x0409) != LANG_EN || loadLanguage(0x0411) != LANG_EN)
        throw std::runtime_error("System language selection failed");
    Frame legacy{};
    loadDisplaySettings(legacy);
    if (legacy.brightnessOffset != -66 || legacy.glowOffset != -29)
        throw std::runtime_error("Legacy brightness migration failed");
    WritePrivateProfileStringW(L"Display", L"Brightness", L"219", temp);
    WritePrivateProfileStringW(L"Display", L"RimBrightness", L"20", temp);
    loadDisplaySettings(legacy);
    if (legacy.brightnessOffset || legacy.glowOffset != -29)
        throw std::runtime_error("Calibrated brightness migration failed");
    WritePrivateProfileStringW(L"Display", L"AppleGlowPercent", L"173", temp);
    loadDisplaySettings(legacy);
    if (legacy.glowOffset != 73) throw std::runtime_error("Apple glow setting failed to reload");
    if (!DeleteFileW(temp)) throw std::runtime_error("Cannot clear temporary settings file");
    loadDisplaySettings(input);
    loadPlaySettings(input);
    if (input.volumeOffset || input.speedOffset || input.musicOffset || input.soundOff ||
        input.grassScaleOffset || std::filesystem::exists(settingsPath))
        throw std::runtime_error("Expected default play settings without creating a file");
    WritePrivateProfileStringW(L"Audio", L"VolumePercent", L"-1", temp);
    WritePrivateProfileStringW(L"Game", L"SpeedPercent", L"301", temp);
    WritePrivateProfileStringW(L"Audio", L"MusicPercent", L"101", temp);
    WritePrivateProfileStringW(L"Display", L"PrismSpeedPercent", L"401", temp);
    WritePrivateProfileStringW(L"Display", L"SnakeGlowPercent", L"-1", temp);

    WritePrivateProfileStringW(L"Display", L"AppleGlowBrightnessPercent", L"201", temp);
    // The meadow rows no longer exist, so stale keys must be ignored rather than
    // revived as hidden controls.
    WritePrivateProfileStringW(L"Display", L"GrassCount", L"100001", temp);
    WritePrivateProfileStringW(L"Display", L"GrassScalePercent", L"3001", temp);
    Frame invalid{};
    loadPlaySettings(invalid);
    if (invalid.volumeOffset || invalid.speedOffset || invalid.musicOffset || invalid.flowOffset != 100 || invalid.auraOffset ||
        invalid.grassOffset || invalid.grassScaleOffset || invalid.glowPowerOffset != -83)
        throw std::runtime_error("Invalid volume or speed setting was accepted");
    if (!DeleteFileW(temp)) throw std::runtime_error("Cannot clear invalid settings fixture");
    if (input.brightnessOffset || input.glowOffset != -29 || std::filesystem::exists(settingsPath))
        throw std::runtime_error("Expected display defaults without creating settings");
    smokeSliders(window);
    smokeFooter(window);
    for (WPARAM key : {int('R'), int('V'), int('H'), int('M'), VK_BACK}) {
        windowProc(window, WM_KEYDOWN, key, 0);
        if (input.actions || input.fullscreenWidth || input.vsyncOff || input.soundOff)
            throw std::runtime_error("Removed keyboard binding still active");
    }
    windowProc(window, WM_KEYDOWN, 'F', 0);
    if (!input.fullscreenWidth || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &monitor.rcMonitor) || (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("F key did not enter fullscreen");
    windowProc(window, WM_KEYUP, 'F', 0);
    windowProc(window, WM_KEYDOWN, 'F', 0);
    if (input.fullscreenWidth || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &before) || !(GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("F key did not restore the window");
    auto choose = [&](uint hit) {
        activateItem(window, hit);
        gpu.submit(input);
        input.actions = 0;
    };
    choose(13);
    const uint toggledHdr = gpu.hdrStatus();
    if (toggledHdr != (initialHdr == HDR_OFF ? HDR_ON : HDR_UNAVAILABLE))
        throw std::runtime_error("HDR activation or SDR fallback failed");
    std::puts(toggledHdr == HDR_ON ? "HDR enabled (scRGB)" : "HDR unavailable, verified SDR fallback");
    choose(11);
    if (!input.fullscreenWidth || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &monitor.rcMonitor) || (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("Fullscreen toggle failed");
    choose(12);
    if (!input.vsyncOff) throw std::runtime_error("Disabling VSync failed");
    if (gpu.hdrStatus() != toggledHdr) throw std::runtime_error("HDR changed in fullscreen");
    smokeSliders(window);
    smokeFooter(window);
    std::puts("Language selection passed (system, flags, settings, window and fullscreen).");
    std::puts("Footer controls passed (keyboard, clicks, hover, release, fullscreen).");
    std::puts("Four sliders passed (window, fullscreen, bounds, mouse capture, legacy settings, retired rows, independent music/effects, save and reload).");
    choose(13);
    if (gpu.hdrStatus() != initialHdr) throw std::runtime_error("Restoring SDR failed");
    choose(11);
    if (input.fullscreenWidth || !input.vsyncOff || !GetWindowRect(window, &after) ||
        !EqualRect(&after, &before) || !(GetWindowLongW(window, GWL_STYLE) & WS_CAPTION))
        throw std::runtime_error("Window restoration failed");
    choose(12);
    if (input.vsyncOff) throw std::runtime_error("Enabling VSync failed");
    choose(7);
    if (input.soundOff != 1 || GetPrivateProfileIntW(L"Audio", L"Muted", 0, settingsPath.c_str()) != 1)
        throw std::runtime_error("Mute menu action or persistence failed");
    choose(7);
    if (input.soundOff || GetPrivateProfileIntW(L"Audio", L"Muted", 1, settingsPath.c_str()))
        throw std::runtime_error("Unmute menu action or persistence failed");
    std::puts("Sound controls passed (mute, unmute, saved setting).");
    std::puts("Display smoke passed (fullscreen, window restoration, VSync, HDR, key repeat).");
}

} // namespace snake
