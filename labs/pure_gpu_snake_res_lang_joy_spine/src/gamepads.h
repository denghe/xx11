#pragma once
#include <windows.h>
#include <memory>
#include "game.h"

namespace snake {
struct PadInput {
    uint direction = NONE;
    bool turn = false;
    bool pause = false;
    bool start = false;
    bool freeze = false;
    bool fullscreen = false;
    bool undo = false;
    bool undoHeld = false;
    bool select = false;
    bool leftShoulder = false;
    bool rightShoulder = false;
    bool activity = false;
    bool disconnected = false;
};

class Gamepads {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Gamepads(HWND window);
    ~Gamepads();
    PadInput poll(bool focused, bool devicesChanged);
    void smoke();
};
}
