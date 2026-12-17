#include "resources/resource.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <numeric>
#include <psapi.h>
#include <spine/spine.h>
#include <stb_image.h>
#include <stb_image_write.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <windowsx.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
using Resource = ComPtr<ID3D12Resource>;
using Clock = std::chrono::steady_clock;
using uint = unsigned;
constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr uint maxBatch = 32;
struct Range {
    uint start, count;
};
struct Bone {
    int parent;
    float x, y, rotation, sx, sy, hx, hy;
    Range rotate, translate, scale, shear;
    uint mode;
};
struct Key {
    float time, x, y, c1, c2, c3, c4;
};
struct Vertex {
    float u, v;
    uint first, count;
    Range rg, ba, visible;
    float red, green, blue, alpha;
    uint additive, clipped;
    Range alternate;
    uint colorLayer, visibilityLayer;
    Range darkRG, darkB;
    float darkR, darkG, darkBlue;
};
struct Weight {
    float x, y, factor;
    uint bone;
    Range deform, secondDeform;
};
struct World {
    float a, c, b, d, x, y;
};
struct Camera {
    float zoom = 1, x = 0, y = 0;

    void zoomAt(float px, float py, float steps) {
        float next = std::clamp(zoom * std::pow(1.2f, steps), 0.25f, 256.f);
        x += (px - x) * (1 - next / zoom);
        y += (py - y) * (1 - next / zoom);
        zoom = next;
    }
};

struct PreviewInput {
    Camera &camera;
    POINT last{};
    bool switchRequested = false;

    static LRESULT CALLBACK handle(HWND window, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCCREATE) {
            auto create = reinterpret_cast<CREATESTRUCTW *>(l);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto self = reinterpret_cast<PreviewInput *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!self)
            return DefWindowProcW(window, msg, w, l);
        POINT pos{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        switch (msg) {
        case WM_KEYDOWN:
            if (w == VK_SPACE && !(l & (1LL << 30)))
                self->switchRequested = true;
            if (w == VK_ESCAPE) {
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_RBUTTONDOWN:
            self->last = pos;
            SetCapture(window);
            return 0;
        case WM_RBUTTONUP:
        case WM_CANCELMODE:
            if (GetCapture() == window)
                ReleaseCapture();
            return 0;
        case WM_MOUSEMOVE:
        case WM_MOUSEWHEEL: {
            RECT rect{};
            if (!GetClientRect(window, &rect) || !rect.right || !rect.bottom)
                return 0;
            float sx = 2.f / rect.right, sy = -2.f / rect.bottom;
            auto &view = self->camera;
            if (msg == WM_MOUSEWHEEL) {
                if (ScreenToClient(window, &pos))
                    view.zoomAt(pos.x * sx - 1, pos.y * sy + 1, float(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA);
            } else if (GetCapture() == window && (w & MK_RBUTTON)) {
                view.x += (pos.x - self->last.x) * sx;
                view.y += (pos.y - self->last.y) * sy;
                self->last = pos;
            }
            return 0;
        }
        }
        return DefWindowProcW(window, msg, w, l);
    }
};

struct Bounds {
    float x, y, w, h;
};
struct ProbePoint {
    float x, y, visible, r, g, b, a, dr, dg, db;
};
// Track zero can alternate between two clips. Higher tracks replace keyed properties only.
enum Playback : uint { Single, Transition, Overlay, Triple, TransitionOverlay, Queued };
struct Frame {
    uint count, bones, columns, rows;
    float cycles, duration, cw, ch;
    Camera camera{};
    uint commandCount;
    uint vertexCount, clipBone, morphs, clipFirst;
    Bounds bounds;
    uint clipSize, scratch, sampleBase;
    uint mode;
    float secondDuration, thirdDuration, elapsed, fade;
    float targetX, targetY;
    int targetBone = -1;
    float switchAt = -1, previousAt = -1;
    uint reverse = 0;
    float alpha = 1, firstSwitch = -1;
    int followX = -1;
    Range order{};
    uint orderLayer = 0;
    uint queueBase = 0, queueSize = 0, queueStart = 0;
    float delta = -1;
    uint eventStride = 0;
    void switchClip(float now) {
        if (mode != Transition && mode != TransitionOverlay)
            return;
        if (switchAt >= 0 && (now - switchAt) * (count == 1 ? 1.f : .8f) < fade)
            return;
        if (firstSwitch < 0)
            firstSwitch = now;
        previousAt = switchAt;
        reverse = 1 - reverse;
        switchAt = now;
    }
    void aimAt(int bone, float x, float y, float width, float height) {
        targetBone = bone;
        targetX = 2 * x / width - 1;
        targetY = 1 - 2 * y / height;
    }
};
constexpr uint frameWords = sizeof(Frame) / sizeof(uint);
static_assert(sizeof(Bone) == 68 && sizeof(World) == 24 && sizeof(Frame) == 180 && sizeof(Vertex) == 108);

void require(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}
void check(HRESULT hr) {
    if (FAILED(hr)) {
        char msg[80];
        snprintf(msg, sizeof msg, "D3D failure 0x%08lx", hr);
        throw std::runtime_error(msg);
    }
}
std::string_view resource(int id, const char *name) {
    auto info = FindResource(nullptr, MAKEINTRESOURCE(id), RT_RCDATA);
    require(info != nullptr, name);
    auto handle = LoadResource(nullptr, info);
    auto bytes = static_cast<const char *>(LockResource(handle));
    auto size = SizeofResource(nullptr, info);
    require(bytes && size, name);
    return {bytes, size};
}

// Resource strings and blocks borrow the executable's read-only resource storage.
struct TrackReader {
    std::string_view bytes;
    std::string_view take(size_t n) {
        require(n <= bytes.size(), "Truncated track resource");
        auto result = bytes.substr(0, n);
        bytes.remove_prefix(n);
        return result;
    }
    const char *text() {
        auto n = bytes.find('\0');
        require(n != bytes.npos, "Invalid track name");
        return take(n + 1).data();
    }
    template <class T> T number() {
        T value;
        memcpy(&value, take(sizeof(T)).data(), sizeof(T));
        return value;
    }
};
struct PackedClip {
    const char *model, *name;
    int fixture;
    std::string_view block;
};
const std::vector<PackedClip> &packedClips() {
    static const auto clips = [] {
        TrackReader reader{resource(IDR_TRACKS, "tracks.bin")};
        require(reader.take(5) == "SP38\x01", "Invalid track format");
        std::vector<PackedClip> entries;
        while (!reader.bytes.empty()) {
            auto model = reader.text();
            auto name = reader.text();
            int fixture = reader.number<signed char>();
            auto length = reader.number<uint>();
            entries.push_back({model, name, fixture, reader.take(length)});
        }
        require(!entries.empty(), "Empty track resource");
        return entries;
    }();
    return clips;
}

struct Command {
    uint type, bone, child, target;
    float mix, bend, offset, length;
    Range mixKeys;
    float dx, dy, translateMix, scaleMix, shearMix;
    Range extraKeys;
    float softness, offsetScaleX, offsetScaleY, offsetShear;
    uint flags;
    int source = -1, otherSource = -1, save = -1, saveChild = -1;
    float parentLength;
    int rawShear = -1;
    uint layer = 0;
};
static_assert(sizeof(Command) == 116);
struct PathData {
    struct Layer {
        Range position, spacing, mix, deform, attachment;
    };
    Layer layers[3]{};
    uint setup = 0;
    float position, spacing, rotateMix, translateMix, offset;
    uint spacingMode, rotateMode, percent, closed, constantSpeed;
    uint points, vertices, curves, lengths;
};
static_assert(sizeof(PathData) == 180);

struct Playlist {
    const char *model, *label, *first, *second, *third;
    Playback mode;
    float fade = .35f, alpha = 1;
};
constexpr Playlist playlists[] = {
    {"spineboy-ess", "walk > run", "walk", "run", nullptr, Transition},
    {"spineboy-ess", "idle > walk", "idle", "walk", nullptr, Transition},
    {"spineboy-ess", "walk > run (cut)", "walk", "run", nullptr, Transition, 0},
    {"spineboy-ess", "walk + shoot", "walk", "shoot", nullptr, Overlay},
    {"spineboy-ess", "walk + shoot (50%)", "walk", "shoot", nullptr, Overlay, .35f, .5f},
    {"spineboy-ess", "walk > run + shoot", "walk", "run", "shoot", TransitionOverlay},
    {"spineboy-pro", "walk > run", "walk", "run", nullptr, Transition},
    {"spineboy-pro", "walk + aim", "walk", "aim", nullptr, Overlay},
    {"spineboy-pro", "walk + aim + shoot", "walk", "aim", "shoot", Triple},
    {"raptor-pro", "walk + gun-grab", "walk", "gun-grab", nullptr, Overlay},
    {"raptor-pro", "walk + gun-holster", "walk", "gun-holster", nullptr, Overlay},
    {"tank-pro", "drive + shoot", "drive", "shoot", nullptr, Overlay},
    {"mix-and-match-pro", "walk + blink", "walk", "blink", nullptr, Overlay},
    {"tank-pro", "shoot + drive (50%)", "shoot", "drive", nullptr, Overlay, .35f, .5f},
    {"path-cases", "switch + override", "switch", "override", nullptr, Overlay, .35f, .4f},
    {"path-cases", "switch > override", "switch", "override", nullptr, Transition},
    {"path-cases", "switch + override + mix", "switch", "override", "mix", Triple, .35f, .6f},
    {"path-cases", "switch > override + spacing", "switch", "override", "spacing", TransitionOverlay},
};
// Each slash starts a track. A comma appends an entry to its queue.
struct QueueDemo {
    const char *model, *label, *spec;
};
constexpr QueueDemo queueDemos[] = {
    {"spineboy-ess", "Events: run", "run"},
    {"spineboy-pro", "Events: walk > run > jump", "walk,run:1.5:.4,jump:1.2:.3:1:once,walk:0:.25"},
    {"spineboy-ess", "Queue: walk > jump > run > idle", "walk,jump:0:.15:1:once,run:0:.18,idle:1:.25"},
    {"spineboy-ess", "Additive: walk + shoot", "walk/shoot:0:0:.45:add"},
    {"spineboy-ess", "Interrupt: walk > run > hit > jump > idle",
     "walk,run:.35:.8,hit:.12:.65,jump:.09:.45,idle:.14:.5"},
    {"spineboy-ess", "Queue: four tracks",
     "walk,run:.6:.3,idle:1:.25/shoot:.12:0:.4:add,hit:.5:.3:.25:add/idle:0:0:.2/run:0:0:.15:add"},
    {"spineboy-pro", "Additive: idle + shoot", "idle/shoot:0:0:.55:add"},
    {"spineboy-pro", "Interrupt: idle > shoot > run-to-idle", "idle,shoot:.3:.7,run-to-idle:.12:.4,idle:.15:.6"},
    {"mix-and-match-pro", "Additive: aware + idle", "aware/idle:0:0:.3:add"},
    {"mix-and-match-pro", "Queue: idle > blink > aware", "idle,blink:.4:.5,aware:.12:.35,idle:.65:.25"},
    {"spineboy-ess", "Queue: cut, hold, time scale",
     "walk:::1::1.3,run:.32:0:1::0.7,jump:.31:.45:1:hold,idle:.11:.38,walk:.12:.2,hit:.1:.2,run:.1:.3"},
    {"spineboy-pro", "Queue: walk > run > idle", "walk,run:.4:.6,idle:.15:.4"},
    {"raptor-pro", "Queue: walk > roar > jump", "walk,roar:.4:.45,jump:.19:.6,walk:1:.4"},
    {"raptor-pro", "Additive: walk + gun-grab", "walk/gun-grab:0:0:.4:add"},
    {"mix-and-match-pro", "Queue: walk > dance > idle", "walk,dance:.25:.4,idle:.1:.65"},
    {"tank-pro", "Additive: shoot + drive", "shoot/drive:0:0:.35:add"},
    {"tank-pro", "Queue: drive > shoot > drive", "drive,shoot:.4:.5,drive:.2:.4"},
    {"vine-pro", "Queue: grow > grow", "grow,grow:1.5:.7"},
    {"stretchyman-pro", "Queue: sneak > sneak", "sneak,sneak:.8:.5"},
    {"spineboy-ess", "Manual: walk > run > jump > hit > idle",
     "walk,run:2:.75:1:set,jump:2:.6:1:set,hit:2:.55:1:set,idle:2:.3:1:set"},
    {"raptor-pro", "Interrupt: roar > jump > walk",
     "roar,jump:.4:.8:1:set,walk:.09:.7:1:set,roar:.08:.6:1:set,walk:.14:.45:1:set"},
    {"spineboy-pro", "Interrupt: walk > run > idle + aim", "walk,run:.55:.65:1:set,idle:.13:.6:1:set/aim"},
    {"raptor-pro", "Additive: walk + roar", "walk/roar:0:0:.38:add"},
    {"spineboy-ess", "Queue: sparse tracks",
     "idle,walk:-.08:.3,hit:.1:.3:1:set,run:.28:.25///shoot:.18:0:.45:add"},
};
struct Entry {
    uint track;
    spine::Animation *anim;
    float delay = 0, fade = .25f, alpha = 1, speed = 1;
    float threshold = 0;
    bool loop = true, add = false, hold = false, interrupt = false;
};
std::vector<std::string> splitFields(std::string_view s, char delim) {
    std::vector<std::string> result;
    for (;;) {
        auto n = s.find(delim);
        result.emplace_back(s.substr(0, n));
        if (n == s.npos)
            return result;
        s.remove_prefix(n + 1);
    }
}
std::vector<Entry> parseQueue(spine::SkeletonData &data, std::string_view spec) {
    std::vector<Entry> result;
    uint track = 0;
    for (auto &line : splitFields(spec, '/')) {
        if (!line.empty())
            for (auto &item : splitFields(line, ',')) {
                auto parts = splitFields(item, ':');
                require(!parts[0].empty() && parts.size() <= 7,
                        "Expected clip:delay:mix:alpha:flags:speed:eventThreshold");
                Entry e{track, data.findAnimation(parts[0].c_str())};
                require(e.anim, "Unknown queue animation");
                auto number = [&](size_t i, float &dest) {
                    if (i >= parts.size() || parts[i].empty())
                        return;
                    size_t n;
                    dest = std::stof(parts[i], &n);
                    require(n == parts[i].size() && std::isfinite(dest), "Invalid queue number");
                };
                number(1, e.delay);
                number(2, e.fade);
                number(3, e.alpha);
                number(5, e.speed);
                number(6, e.threshold);
                require(e.threshold >= 0 && e.threshold <= 1, "Invalid event threshold");
                require(e.fade >= 0 && e.alpha >= 0 && e.alpha <= 1 && e.speed >= 0,
                        "Invalid mix, weight or speed");
                if (parts.size() > 4)
                    for (auto &flag : splitFields(parts[4], '+')) {
                        if (flag == "once")
                            e.loop = false;
                        else if (flag == "add")
                            e.add = true;
                        else if (flag == "set")
                            e.interrupt = true;
                        else if (flag == "hold")
                            e.hold = true;
                        else
                            require(flag.empty(), "Unknown queue flag");
                    }
                require(!e.add || track, "Spine reserves track zero for First blending");
                require(!e.interrupt || (!result.empty() && result.back().track == track && e.delay >= 0),
                        "Set needs a preceding entry and nonnegative delay");
                result.push_back(e);
            }
        ++track;
    }
    require(!result.empty(), "Empty queue");
    return result;
}

struct Notification {
    uint instance, track, entry;
    spine::EventType type;
    spine::Animation *animation;
    spine::Event *event;
    bool operator==(const Notification &) const = default;
};

struct EventSink {
    using Listener = std::function<void(const Notification &)>;
    Listener state;
    std::vector<Listener> entries;
    uint64_t counts[6]{};
    double dispatchSeconds = 0;
    void invoke(Notification n) {
        ++counts[n.type];
        if (entries[n.entry])
            entries[n.entry](n);
        if (state)
            state(n);
    }
    void deliver(Notification n) {
        invoke(n);
        if (n.type == spine::EventType_End) {
            n.type = spine::EventType_Dispose;
            invoke(n);
        }
    }
};

struct ReferenceEvents : spine::AnimationStateListenerObject {
    std::map<spine::TrackEntry *, uint> indices;
    uint creating = 0;
    std::vector<Notification> log;
    void callback(spine::AnimationState *, spine::EventType type, spine::TrackEntry *t,
                  spine::Event *event) override {
        if (!indices.contains(t))
            indices[t] = creating;
        log.push_back({0, uint(t->getTrackIndex()), indices.at(t), type, t->getAnimation(), event});
        if (type == spine::EventType_Dispose)
            indices.erase(t);
    }
};

struct Model {
    ReferenceEvents *referenceEvents = nullptr;
    std::vector<Notification> notifications;
    uint eventStride = 1;
    void packEvents() {
        static_assert(spine::EventType_Start == 0 && spine::EventType_Interrupt == 1 &&
                      spine::EventType_End == 2 && spine::EventType_Complete == 3 &&
                      spine::EventType_Dispose == 4 && spine::EventType_Event == 5);
        auto base = keys.size();
        keys.resize(base + queue.size());
        for (uint i = 0; i < queue.size(); ++i) {
            auto &e = queue[i];
            uint first = uint(notifications.size());
            for (uint k = 0; k < 5; ++k)
                notifications.push_back({0, e.track, i, spine::EventType(k), e.anim, nullptr});
            uint start = uint(keys.size());
            auto &ts = e.anim->getTimelines();
            for (uint j = 0; j < ts.size(); ++j)
                if (ts[j]->getRTTI().isExactly(spine::EventTimeline::rtti)) {
                    auto &list = static_cast<spine::EventTimeline *>(ts[j])->getEvents();
                    for (uint h = 0; h < list.size(); ++h) {
                        keys.push_back({list[h]->getTime()});
                        notifications.push_back({0, e.track, i, spine::EventType_Event, e.anim, list[h]});
                    }
                }
            uint n = uint(keys.size()) - start;
            require(notifications.size() < 16777216 && keys.size() < 16777216,
                    "Event index exceeds float precision");
            keys[base + i] = {e.threshold, float(n), float(first), float(start)};
            // An entry can start, be interrupted, end, complete and cross each key at most once per update.
            eventStride += (queue.size() == 1 ? 2 : 4) + n;
        }
    }

    std::vector<Entry> queue;
    uint queueBase = 0, historySize = 0;
    std::vector<float> steps;
    std::unique_ptr<spine::AnimationStateData> queueConfig;
    std::unique_ptr<spine::AnimationState> cpuState;
    std::vector<uint> pending;
    void enqueueReference(uint start) {
        auto track = queue[start].track;
        pending[track] = UINT_MAX;
        for (uint i = start; i < queue.size() && queue[i].track == track; i++) {
            auto &e = queue[i];
            if (i != start && e.interrupt) {
                pending[track] = i;
                break;
            }
            queueConfig->setDefaultMix(e.fade);
            if (referenceEvents)
                referenceEvents->creating = i;
            auto t = e.interrupt ? cpuState->setAnimation(track, e.anim, e.loop)
                                 : cpuState->addAnimation(track, e.anim, e.loop, e.delay);
            if (referenceEvents)
                referenceEvents->indices[t] = i;
            t->setEventThreshold(e.threshold);
            t->setAlpha(e.alpha);
            t->setTimeScale(e.speed);
            t->setHoldPrevious(e.hold);
            t->setMixBlend(e.add ? spine::MixBlend_Add : spine::MixBlend_Replace);
        }
    }
    void startReference() {
        cpuState.reset();
        queueConfig = std::make_unique<spine::AnimationStateData>(data.get());
        cpuState = std::make_unique<spine::AnimationState>(queueConfig.get());
        if (referenceEvents)
            cpuState->setListener(referenceEvents);
        pending.assign(queue.back().track + 1, UINT_MAX);
        for (uint i = 0; i < queue.size(); ++i)
            if (!i || queue[i - 1].track != queue[i].track)
                enqueueReference(i);
    }
    void queueReference(Frame f, uint id, const World *result) {
        float speed = f.count == 1 ? 1.f : .8f + (id % 41) * .01f;
        bool restart = f.count != 1 || steps.size() == 1;
        if (restart)
            startReference();
        for (size_t i = restart ? 0 : steps.size() - 1; i < steps.size(); ++i) {
            skeleton->setToSetupPose();
            if (i)
                for (uint n : pending)
                    if (n != UINT_MAX) {
                        auto &e = queue[n];
                        auto from = cpuState->getCurrent(e.track);
                        if (!from->getNext() && from->getDelay() <= 0 &&
                            (from->getTrackTime() >= e.delay || (f.reverse && e.track == 0)))
                            enqueueReference(n);
                    }
            cpuState->update(steps[i] * speed);
            cpuState->apply(*skeleton);
        }
        updateTarget(f, id);
        for (uint j = 0; j < queue.size(); ++j) {
            auto &e = queue[j];
            if (j + 1 < queue.size() && queue[j + 1].track == e.track)
                continue;
            auto t = cpuState->getCurrent(e.track);
            for (int k = int(j); k >= 0 && queue[k].track == e.track; --k) {
                auto &w = result[(f.queueStart + 2 * k) * f.count + id];
                require(std::isfinite(w.b) && std::isfinite(w.d), "Invalid queue link");
                if (w.b < 0)
                    continue;
                require(t && t->getAnimation() == queue[k].anim &&
                            fabsf(t->getTrackTime() - std::max(0.f, w.a)) < .00002f &&
                            fabsf(t->getMixTime() - w.c) < .00002f,
                        "Queue chain or clock mismatch");
                t = t->getMixingFrom();
            }
            require(!t, "GPU dropped a mixing entry");
        }
    }

    std::string name, clip;
    Bounds bounds{};
    uint clipBone = 0, clipFirst = 0, clipSize = 0;
    struct Part {
        spine::Slot *slot;
        spine::Attachment *attachment;
        uint first;
    };
    std::vector<Part> parts;
    bool aim, raptor;
    uint morphs = 0;
    Range order{};
    uint orderLayer = 0;
    std::string_view atlasText;
    spine::Atlas atlas;
    spine::SkeletonJson parser{&atlas};
    std::unique_ptr<spine::SkeletonData> data;
    std::unique_ptr<spine::Skeleton> skeleton;
    spine::Animation *animation;
    const Playlist *playlist = nullptr;
    std::vector<spine::Animation *> layers = std::vector<spine::Animation *>(3);
    uint layerCount = 1;
    std::vector<Bone> packedBones;
    std::map<std::string, uint> constraintLayer;
    std::vector<std::map<std::string, Range>> layerCurves;
    int aimBone = -1, followX = -1;
    bool transitions() const {
        return playlist && (playlist->mode == Transition || playlist->mode == TransitionOverlay);
    }
    void reference(Frame f, uint id) {
        float phase = (id * 7919u % 10000u) * .0001f;
        float speed = f.count == 1 ? 1.f : .8f + (id % 41) * .01f;
        float clock = phase * 4 + f.elapsed * speed;
        skeleton->setToSetupPose();
        spine::AnimationStateData config(data.get());
        spine::AnimationState state(&config);
        if (transitions()) {
            int interval = int(clock / 2);
            float age = clock - interval * 2;
            int to = interval % 2;
            float oldTime = 2;
            if (f.switchAt >= 0) {
                float initial = phase * 4 + f.firstSwitch * speed;
                to = (int(initial / 2) % 2) ^ f.reverse;
                age = (f.elapsed - f.switchAt) * speed;
                oldTime = f.previousAt >= 0 ? (f.switchAt - f.previousAt) * speed : std::fmod(initial, 2.f);
                interval = 1;
            }
            if (interval && age < f.fade) {
                state.setAnimation(0, layers[1 - to], true)->setTrackTime(oldTime);
                state.apply(*skeleton);
                state.setAnimation(0, layers[to], true)->setMixDuration(f.fade);
                state.update(age);
            } else
                state.setAnimation(0, layers[to], true)->setTrackTime(age);
        } else {
            state.setAnimation(0, animation, true)->setTrackTime(clock);
            if (layers[1]) {
                auto entry = state.setAnimation(1, layers[1], true);
                entry->setTrackTime(clock);
                entry->setAlpha(f.alpha);
            }
        }
        if (layers[2])
            state.setAnimation(transitions() ? 1 : 2, layers[2], true)->setTrackTime(clock);
        state.apply(*skeleton);
        updateTarget(f, id);
    }
    void updateTarget(Frame f, uint id) {
        if (f.targetBone >= 0) {
            auto b = skeleton->getBones()[f.targetBone];
            float scale = std::min(f.cw / f.bounds.w, f.ch / f.bounds.h);
            float x = ((f.targetX - f.camera.x) / f.camera.zoom + 1) * .5f * f.columns - id % f.columns - .5f;
            float y = (1 - (f.targetY - f.camera.y) / f.camera.zoom) * .5f * f.rows - id / f.columns - .5f;
            auto root = b->getParent();
            root->updateWorldTransform();
            float lx, ly;
            root->worldToLocal(f.bounds.x + x * f.cw / scale, f.bounds.y - y * f.ch / scale, lx, ly);
            b->setX(lx);
            b->setY(ly);
        }
        skeleton->updateWorldTransform();
    }
    std::vector<Bone> defs;
    std::vector<Key> keys;
    std::vector<Vertex> vertices;
    std::vector<Weight> weights;
    std::vector<Command> commands;
    std::vector<unsigned short> indices;
    std::map<std::string, Range> curves;
    using Tracks = std::pair<Range, Range>;
    std::map<std::string, Tracks> ikTracks, transformTracks;
    uint scratch = 0, sampleBase = 0;

    std::vector<float> sampleTimes;

    void add(Range &r, Key k) {
        if (!r.count)
            r.start = uint(keys.size());
        require(r.start + r.count == keys.size(), "Noncontiguous track");
        r.count++;
        keys.push_back(k);
    }
    void apply(float t) {
        skeleton->setToSetupPose();
        // Replace on the freshly reset skeleton samples the current IK bend key in this 3.8 runtime.
        animation->apply(*skeleton, 0, t, false, nullptr, 1, spine::MixBlend_Replace, spine::MixDirection_In);

        skeleton->updateWorldTransform();
    }
    static uint index(spine::Bone *b) { return uint(b->getData().getIndex()); }
    struct PathTracks {
        Range position, spacing, mix;
    };
    std::vector<std::map<std::string, PathTracks>> pathTracks;
    std::vector<PathData> paths;
    // Capture the controls before writing any constrained bone. A later constraint
    // can reuse the same temporary region once the chain has finished.
    uint pathScratch = 0;
    using QueueTracks = std::map<std::string, std::vector<Tracks>>;
    QueueTracks queuedIk, queuedTransform;
    Range packTracks(const std::vector<Tracks> &table) {
        Range r{};
        for (auto [a, b] : table)
            add(r, {0, float(a.start), float(a.count), float(b.start), float(b.count)});
        return r;
    }
    // Each influence has a sparse table of curves. Reuse the curve interpolation of regular keys.
    Range queueDeforms(const std::vector<Range> &ranges, const std::vector<spine::DeformTimeline *> &deforms,
                       const Weight &w, uint di, bool weighted) {
        if (std::none_of(deforms.begin(), deforms.end(), [](auto v) { return v != nullptr; }))
            return {};
        std::vector<Tracks> table(layerCount);
        for (uint l = 0; l < layerCount; l++)
            if (auto dt = deforms[l]) {
                auto r = ranges[l];
                for (uint k = 0; k < r.count; k++) {
                    auto &v = dt->getVertices()[k];
                    Key key = keys[r.start + k];
                    key.x = v[di] - (weighted ? 0 : w.x);
                    key.y = v[di + 1] - (weighted ? 0 : w.y);
                    add(table[l].first, key);
                }
            }
        return packTracks(table);
    }
    void makePath(spine::PathConstraint &pc) {
        auto &d = pc.getData();
        auto slot = pc.getTarget();
        uint first = uint(paths.size());
        std::vector<spine::Attachment *> candidates;
        auto lookup = [&](spine::Attachment *a) -> uint {
            if (!a || !a->getRTTI().isExactly(spine::PathAttachment::rtti))
                return 0;
            auto it = std::find(candidates.begin(), candidates.end(), a);
            if (it == candidates.end()) {
                candidates.push_back(a);
                return uint(candidates.size());
            }
            return uint(it - candidates.begin()) + 1;
        };
        PathData base{};
        std::vector<PathData::Layer> dynamic(layerCount);
        auto &setup = slot->getData().getAttachmentName();
        int slotIndex = slot->getData().getIndex();
        base.setup = lookup(setup.isEmpty() ? nullptr : skeleton->getAttachment(slotIndex, setup));
        for (uint l = 0; l < layerCount; l++) {
            auto tracks = pathTracks[l][d.getName().buffer()];
            auto &layer = queue.empty() ? base.layers[l] : dynamic[l];
            layer = {tracks.position, tracks.spacing, tracks.mix};
            auto &timelines = layers[l]->getTimelines();
            for (uint j = 0; j < timelines.size(); j++) {
                auto t = timelines[j];
                if (!t->getRTTI().isExactly(spine::AttachmentTimeline::rtti))
                    continue;
                auto at = static_cast<spine::AttachmentTimeline *>(t);
                if (at->getSlotIndex() != slotIndex)
                    continue;
                for (uint k = 0; k < at->getFrameCount(); k++) {
                    auto &label = at->getAttachmentNames()[k];
                    uint selected = lookup(label.isEmpty() ? nullptr : skeleton->getAttachment(slotIndex, label));
                    add(layer.attachment, {at->getFrames()[k], float(selected), 0, -2});
                }
            }
        }
        if (!queue.empty()) {
            std::vector<Tracks> position, spacing, mix, attachments;
            for (auto &v : dynamic) {
                position.emplace_back(v.position, Range{});
                spacing.emplace_back(v.spacing, Range{});
                mix.emplace_back(v.mix, Range{});
                attachments.emplace_back(v.attachment, Range{});
            }
            base.layers[0] = {
                packTracks(position), packTracks(spacing), packTracks(mix), {}, packTracks(attachments)};
        }
        if (candidates.empty())
            return;
        base.position = d.getPosition();
        base.spacing = d.getSpacing();
        base.rotateMix = d.getRotateMix();
        base.translateMix = d.getTranslateMix();
        base.offset = d.getOffsetRotation();
        base.spacingMode = uint(d.getSpacingMode());
        base.rotateMode = uint(d.getRotateMode());
        base.percent = uint(d.getPositionMode());
        for (auto a : candidates) {
            auto path = static_cast<spine::PathAttachment *>(a);
            auto p = base;
            p.closed = path->isClosed();
            p.constantSpeed = path->isConstantSpeed();
            packControls(p, slot, path, false);
        }
        auto &chain = pc.getBones();
        require(chain.size() > 0, "Empty path chain");
        commands.push_back({5, first, uint(chain.size()), index(&slot->getBone())});
        for (uint j = 0; j < chain.size(); j++) {
            Command step{6, index(chain[j])};
            step.length = chain[j]->getData().getLength();
            commands.push_back(step);
        }
    }
    void packControls(PathData p, spine::Slot *slot, spine::VertexAttachment *path, bool mask) {
        p.vertices = uint(path->getWorldVerticesLength() / 2);
        if (!mask) {
            require(p.vertices >= (p.closed ? 3u : 6u) && p.vertices % 3 == 0, "Invalid path controls");
            p.curves = p.vertices / 3 - (p.closed ? 0 : 1);
            p.lengths = uint(keys.size());
            for (uint j = 0; j < p.curves; ++j)
                keys.push_back({0, static_cast<spine::PathAttachment *>(path)->getLengths()[j]});
        }
        std::vector<spine::DeformTimeline *> deforms(layerCount);
        std::vector<Range> ranges(layerCount);
        for (uint l = 0; l < layerCount; l++) {
            auto &timelines = layers[l]->getTimelines();
            for (uint j = 0; j < timelines.size(); j++) {
                auto t = timelines[j];
                if (!t->getRTTI().isExactly(spine::DeformTimeline::rtti))
                    continue;
                auto dt = static_cast<spine::DeformTimeline *>(t);
                if (dt->getAttachment() != path)
                    continue;
                deforms[l] = dt;
                auto &r = queue.empty() ? p.layers[l].deform : ranges[l];
                r = layerCurves[l].at(std::string(slot->getData().getName().buffer()) + "/" +
                                      path->getName().buffer());
                require(r.count == dt->getVertices().size(), "Path deform size mismatch");
                for (uint k = 0; k < r.count; k++)
                    keys[r.start + k].x = float(k + 1);
            }
        }
        p.points = uint(keys.size());
        keys.resize(keys.size() + p.vertices);
        auto &bones = path->getBones();
        auto &xy = path->getVertices();
        uint bi = 0, vi = 0, di = 0;
        for (uint j = 0; j < p.vertices; j++) {
            uint n = bones.size() ? uint(bones[bi++]) : 1;
            keys[p.points + j] = {0, float(weights.size()), float(n)};
            for (uint h = 0; h < n; h++) {
                Weight w{xy[vi], xy[vi + 1], 1, index(&slot->getBone())};
                vi += 2;
                if (bones.size()) {
                    w.bone = uint(bones[bi++]);
                    w.factor = xy[vi++];
                }
                if (!queue.empty())
                    w.deform = queueDeforms(ranges, deforms, w, di, bones.size() != 0);
                else {
                    // Pack the three optional deform streams consecutively per influence.
                    w.deform.start = uint(keys.size());
                    for (uint l = 0; l < layerCount; l++)
                        if (auto deform = deforms[l]) {
                            keys.push_back({});
                            for (uint k = 0; k < p.layers[l].deform.count; k++) {
                                auto &v = deform->getVertices()[k];
                                keys.push_back(
                                    {0, v[di] - (bones.size() ? 0 : w.x), v[di + 1] - (bones.size() ? 0 : w.y)});
                            }
                        }
                }
                weights.push_back(w);
                di += 2;
            }
        }
        require(vi == xy.size() && bi == bones.size(), "Invalid path weights");
        pathScratch = std::max(pathScratch, p.vertices);
        paths.push_back(p);
    }
    void makeCommands() {
        auto &cache = skeleton->getUpdateCacheList();
        for (uint i = 0; i < cache.size(); i++) {
            auto u = cache[i];
            if (u->getRTTI().isExactly(spine::Bone::rtti)) {
                uint b = index(static_cast<spine::Bone *>(u));
                commands.push_back({0, b});
            } else if (u->getRTTI().isExactly(spine::IkConstraint::rtti)) {
                auto ik = static_cast<spine::IkConstraint *>(u);
                auto &d = ik->getData();
                auto &chain = ik->getBones();
                require(chain.size() == 1 || chain.size() == 2, "Unsupported IK chain");
                auto last = chain[chain.size() - 1];
                auto tracks = ikTracks[d.getName().buffer()];
                Command op{uint(chain.size()), index(chain[0]), index(last), index(ik->getTarget())};
                op.layer = constraintLayer[d.getName().buffer()];
                op.mix = ik->getMix();
                op.bend = float(ik->getBendDirection());
                op.softness = ik->getSoftness();
                op.flags = uint(ik->getCompress()) + 2u * ik->getStretch() + 4u * d.getUniform();
                op.length = last->getData().getLength();
                op.parentLength = chain[0]->getData().getLength();
                op.mixKeys = tracks.first;
                op.extraKeys = tracks.second;
                commands.push_back(op);
            } else if (u->getRTTI().isExactly(spine::TransformConstraint::rtti)) {
                auto tc = static_cast<spine::TransformConstraint *>(u);
                auto &d = tc->getData();
                auto tracks = transformTracks[d.getName().buffer()];
                if (!d.isLocal() && !tracks.first.count && !tc->getRotateMix() && !tc->getTranslateMix() &&
                    !tc->getScaleMix() && !tc->getShearMix())
                    continue;
                for (uint j = 0; j < tc->getBones().size(); j++) {
                    Command op{3, index(tc->getBones()[j]), 0, index(tc->getTarget())};
                    op.layer = constraintLayer[d.getName().buffer()];
                    op.flags = uint(d.isRelative()) + 2u * d.isLocal();
                    op.mix = tc->getRotateMix();
                    op.translateMix = tc->getTranslateMix();
                    op.scaleMix = tc->getScaleMix();
                    op.shearMix = tc->getShearMix();
                    op.offset = d.getOffsetRotation();
                    op.dx = d.getOffsetX();
                    op.dy = d.getOffsetY();
                    op.offsetScaleX = d.getOffsetScaleX();
                    op.offsetScaleY = d.getOffsetScaleY();
                    op.offsetShear = d.getOffsetShearY();
                    op.mixKeys = tracks.first;
                    op.extraKeys = tracks.second;
                    commands.push_back(op);
                }
            } else {
                require(u->getRTTI().isExactly(spine::PathConstraint::rtti), "Unsupported constraint");
                makePath(*static_cast<spine::PathConstraint *>(u));
            }
        }
        // Preserve applied values only when another constraint consumes them before a bone reset.
        std::vector<int *> last(defs.size());
        auto source = [&](uint b) {
            int *slot = last[b];
            if (!slot)
                return -1;
            if (*slot < 0)
                *slot = int(scratch++);
            return *slot;
        };
        // Absolute local transforms also mutate raw shear, observed on a later bone reset.
        std::vector<int> rawShear(defs.size(), -1);
        for (auto &op : commands) {
            if (op.type == 5)
                continue;
            if (op.type == 3 && op.flags == 2) {
                if (rawShear[op.bone] < 0) {
                    rawShear[op.bone] = int(scratch++);
                    op.flags |= 4; // First write in this update.
                }
                op.rawShear = rawShear[op.bone];
            }
            if (op.type == 2)
                op.rawShear = rawShear[op.child];
            if (!op.type) {
                op.rawShear = rawShear[op.bone];
                last[op.bone] = op.rawShear < 0 ? nullptr : &op.save;
                continue;
            }
            op.source = source(op.bone);
            if (op.type == 2)
                op.otherSource = source(op.child);
            if (op.type == 3 && (op.flags & 2))
                op.otherSource = source(op.target);
            last[op.bone] = &op.save;
            if (op.type == 2)
                last[op.child] = &op.saveChild;
        }
    }

    Model(std::string selected, bool useAim, std::string animationName = "walk", bool checkOnly = false,
          int fixture = -1)
        : name(selected), clip(animationName), aim(useAim), raptor(name == "raptor-pro"),
          atlasText(resource(name == "stretchyman-pro"                      ? 306
                             : name == "vine-pro"                           ? 310
                             : name == "tank-pro"                           ? 312
                             : name == "mix-and-match-pro"                  ? 314
                             : fixture >= 0 && fixture != 3 && fixture != 7 ? 302 + 2 * fixture
                             : raptor                                       ? IDR_RAPTOR_ATLAS
                                                                            : IDR_ATLAS,
                             "atlas")),
          atlas(atlasText.data(), int(atlasText.size()), "", nullptr, false),
          data(parser.readSkeletonData(std::string(resource(name == "stretchyman-pro"     ? 305
                                                            : name == "vine-pro"          ? 309
                                                            : name == "tank-pro"          ? 311
                                                            : name == "mix-and-match-pro" ? 313
                                                            : fixture >= 0                ? 301 + 2 * fixture
                                                            : raptor                      ? IDR_RAPTOR
                                                            : name == "spineboy-pro"      ? IDR_PRO
                                                                                          : IDR_JSON,
                                                            "json"))
                                           .c_str())) {
        require(data != nullptr, "Spine JSON parse failed");
        skeleton = std::make_unique<spine::Skeleton>(data.get());
        if (name == "mix-and-match-pro") {
            skeleton->setSkin("full-skins/girl");
            skeleton->setSlotsToSetupPose();
        }
        if (aim && clip == "walk")
            clip = "walk + aim";
        for (auto &p : playlists)
            if (name == p.model && clip == p.label)
                playlist = &p;
        for (auto &d : queueDemos)
            if (name == d.model && clip == d.label)
                queue = parseQueue(*data, d.spec);
        if (clip.starts_with("queue="))
            queue = parseQueue(*data, clip.substr(6));
        if (!queue.empty()) {
            layerCount = uint(queue.size());
            layers.resize(std::max(3u, layerCount));
            for (uint l = 0; l < layerCount; l++) {
                layers[l] = queue[l].anim;
            }
        }
        if (playlist) {
            layers[1] = data->findAnimation(playlist->second);
            if (playlist->third)
                layers[2] = data->findAnimation(playlist->third);
            layerCount = playlist->third ? 3 : 2;
            require(layers[1] && (layerCount == 2 || layers[2]), "Missing playlist clip");
        }
        if (name == "spineboy-pro" && clip.find("aim") != std::string::npos)
            aimBone = int(index(skeleton->findBone("crosshair")));
        layerCurves.resize(layerCount);
        pathTracks.resize(layerCount);
        layers[0] = animation =
            !queue.empty() ? layers[0] : data->findAnimation(playlist ? playlist->first : clip.c_str());
        require(animation != nullptr, "Unknown animation");
        auto &bones = skeleton->getBones();
        for (uint i = 0; i < bones.size(); ++i) {
            auto b = bones[i];
            int parent = b->getParent() ? int(index(b->getParent())) : -1;
            auto mode = uint(b->getData().getTransformMode());
            require(parent < int(i) && mode <= 4, "Unsupported bone");
            defs.push_back({parent,
                            b->getX(),
                            b->getY(),
                            b->getRotation(),
                            b->getScaleX(),
                            b->getScaleY(),
                            b->getShearX(),
                            b->getShearY(),
                            {},
                            {},
                            {},
                            {},
                            mode});
        }
        auto setup = defs;
        for (uint layer = 0; layer < layerCount; layer++) {
            defs = setup;
            curves.clear();
            std::string clip = layers[layer]->getName().buffer();
            std::map<std::string, Tracks> ikTracks, transformTracks;
            auto &pathTracks = this->pathTracks[layer];
            const auto &clips = packedClips();
            auto entry = std::find_if(clips.begin(), clips.end(),
                                      [&](const PackedClip &p) { return name == p.model && clip == p.name; });
            require(entry != clips.end(), "Missing packed clip");
            TrackReader reader{entry->block};
            while (!reader.bytes.empty()) {
                uint code = reader.number<unsigned char>();
                auto target = reader.text();
                auto count = reader.number<uint>();
                Range *range = nullptr;
                switch (code) {
                case 0:
                    range = &defs.at(std::stoul(target)).rotate;
                    break;
                case 1:
                    range = &defs.at(std::stoul(target)).translate;
                    break;
                case 2:
                    range = &defs.at(std::stoul(target)).scale;
                    break;
                case 3:
                    range = &defs.at(std::stoul(target)).shear;
                    break;
                case 4:
                    range = &pathTracks[target].position;
                    break;
                case 5:
                    range = &pathTracks[target].spacing;
                    break;
                case 6:
                    range = &pathTracks[target].mix;
                    break;
                case 7:
                    range = &ikTracks[target].first;
                    break;
                case 8:
                    range = &ikTracks[target].second;
                    break;
                case 9:
                    range = &transformTracks[target].first;
                    break;
                case 10:
                    range = &transformTracks[target].second;
                    break;
                case 11:
                    range = &curves[target];
                    break;
                default:
                    throw std::runtime_error("Unknown packed channel");
                }
                static_assert(sizeof(Key) == 28);
                auto data = reader.take(size_t(count) * sizeof(Key));
                require(count && !range->count, "Invalid packed key range");
                *range = {uint(keys.size()), count};
                keys.resize(keys.size() + count);
                memcpy(keys.data() + range->start, data.data(), data.size());
            }
            for (auto *group : {&ikTracks, &transformTracks}) {
                auto &dest = group == &ikTracks ? this->ikTracks : this->transformTracks;
                for (auto &[key, value] : *group) {
                    if (!queue.empty()) {
                        auto &table = (group == &ikTracks ? queuedIk : queuedTransform)[key];
                        table.resize(layerCount);
                        table[layer] = value;
                        continue;
                    }
                    require(!dest.count(key), "Overlapping constraint tracks");
                    dest[key] = value;
                    constraintLayer[key] = layer;
                }
            }
            layerCurves[layer] = curves;
            packedBones.insert(packedBones.end(), defs.begin(), defs.end());
        }
        if (!queue.empty()) {
            for (auto &[key, table] : queuedIk)
                ikTracks[key].first = packTracks(table);
            for (auto &[key, table] : queuedTransform)
                transformTracks[key].first = packTracks(table);
            queueBase = uint(keys.size());
            for (uint l = 0; l < layerCount; ++l) {
                auto &e = queue[l];
                bool first = !l || queue[l - 1].track != e.track;
                bool last = l + 1 == layerCount || queue[l + 1].track != e.track;
                float delay = e.delay;
                if (!first && !e.interrupt && delay <= 0) {
                    float d = layers[l - 1]->getDuration();
                    delay = d > 0 ? delay + d - e.fade : 0;
                }
                uint flags = first + 2 * e.loop + 4 * e.add + 8 * e.hold + 16 * last + 32 * e.interrupt;
                keys.push_back({e.anim->getDuration(), delay, first ? 0.f : e.fade, e.alpha, e.speed, float(flags),
                                float(e.track)});
            }
            packEvents();
            for (auto &b : packedBones)
                if (b.rotate.count)
                    b.mode |= (++historySize) << 3;
        }
        defs.assign(packedBones.begin(), packedBones.begin() + setup.size());
        if (checkOnly && !queue.empty()) {
            skeleton->setToSetupPose();
            makeCommands();
            return;
        }
        if (checkOnly) {
            apply(0);
            makeCommands();
            // Cover the entire clip plus both sides of stepped keys, including exact endpoints.
            float duration = playlist ? 4.6f : animation->getDuration();
            for (int k = 0; k <= 512; k++)
                sampleTimes.push_back(duration * k / 512);
            auto sampleAround = [&](float time) {
                for (float delta : {-0.00001f, 0.f, 0.00001f})
                    sampleTimes.push_back(std::clamp(time + delta, 0.f, duration));
            };
            for (auto key : keys)
                sampleAround(key.time);
            if (playlist) {
                // Replay stepped keys around forward and reverse switches, including fade endpoints.
                for (float start : {2.f, 4.f}) {
                    sampleAround(start);
                    sampleAround(start + playlist->fade);
                    for (auto key : keys)
                        sampleAround(start + key.time);
                }
            }
            std::sort(sampleTimes.begin(), sampleTimes.end());
            sampleTimes.erase(std::unique(sampleTimes.begin(), sampleTimes.end()), sampleTimes.end());
            keys.push_back({});
            sampleBase = uint(keys.size());
            for (float time : sampleTimes)
                keys.push_back({time});
            return;
        }
        // The sneak clip travels over 1300 units per loop. Follow horizontal motion in the view only.
        if (name == "stretchyman-pro")
            followX = int(index(skeleton->findBone("hip")));
        // Sample just the camera extent. Poses and attachments are evaluated live.
        if (name == "tank-pro") {
            followX = int(index(skeleton->findBone("tank-root")));
            bounds = {0, 260, 2750, 1620};
        } else if (!queue.empty() && name.starts_with("spineboy"))
            bounds = {20, 440, 1050, 1230};
        else if ((clip == "walk" || playlist) && name != "mix-and-match-pro")
            bounds = raptor ? Bounds{-50, 460, 1830, 1270} : Bounds{20, 365, 680, 830};
        else {
            spine::Vector<float> scratch;
            float left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
            for (int j = 0; j <= 90; ++j) {
                apply(animation->getDuration() * j / 90);
                float x, y, w, h;
                skeleton->getBounds(x, y, w, h, scratch);
                if (followX >= 0)
                    x -= skeleton->getBones()[followX]->getWorldX();
                if (w <= 0 || h <= 0)
                    continue;
                left = std::min(left, x);
                right = std::max(right, x + w);
                bottom = std::min(bottom, y);
                top = std::max(top, y + h);
            }
            bounds = {(left + right) / 2, (bottom + top) / 2, (right - left) * 1.1f, (top - bottom) * 1.1f};
            require(bounds.w > 0 && bounds.h > 0, "Empty clip bounds");
        }
        apply(0);
        if (!queue.empty())
            skeleton->setToSetupPose();
        makeCommands();
        auto &slots = skeleton->getDrawOrder();
        if (playlist || !queue.empty())
            skeleton->setToSetupPose();
        uint meshes = 0, weighted = 0, maxWeights = 1;
        int clipEnd = -1;
        std::vector<uint> boundaries;
        for (uint i = 0; i < slots.size(); i++) {
            boundaries.push_back(uint(indices.size()));
            auto slot = slots[i];
            std::string slotName = slot->getData().getName().buffer();
            auto &setup = slot->getData().getColor();
            Range rg{}, ba{}, darkRG{}, darkB{};
            auto &dark = slot->getData().getDarkColor();
            using Switches = std::vector<std::pair<float, spine::Attachment *>>;
            std::vector<Switches> choices(queue.empty() ? 2 : layerCount);
            std::vector<Range> colors(layerCount), alphas(layerCount), dark0(layerCount), dark1(layerCount);
            std::vector<bool> hasSlot(layerCount);
            for (auto &list : choices)
                list.emplace_back(0.f, slot->getAttachment());
            uint colorLayer = 0, visibilityLayer = 0;
            bool secondary = false;
            for (uint layer = 0; layer < layerCount; layer++) {
                auto &timelines = layers[layer]->getTimelines();
                for (uint j = 0; j < timelines.size(); j++) {
                    auto t = timelines[j];
                    if (t->getRTTI().isExactly(spine::AttachmentTimeline::rtti)) {
                        auto at = static_cast<spine::AttachmentTimeline *>(t);
                        if (at->getSlotIndex() != i)
                            continue;
                        bool basePair = transitions() && layer < 2;
                        secondary = basePair;
                        visibilityLayer = basePair ? 0 : layer;
                        auto &list = choices[basePair || !queue.empty() ? layer : 0];
                        if (!queue.empty()) {
                            list.clear();
                            hasSlot[layer] = true;
                        }
                        for (uint k = 0; k < at->getFrameCount(); k++) {
                            auto &label = at->getAttachmentNames()[k];
                            auto a = label.isEmpty() ? nullptr : skeleton->getAttachment(int(i), label);
                            if (queue.empty() && at->getFrames()[k] == 0)
                                list.front().second = a;
                            else
                                list.emplace_back(at->getFrames()[k], a);
                        }
                    } else if (t->getRTTI().isExactly(spine::TwoColorTimeline::rtti)) {
                        if (static_cast<spine::TwoColorTimeline *>(t)->getSlotIndex() != i)
                            continue;
                        colorLayer = layer;
                        auto &source = layerCurves[layer];
                        rg = source.at(slotName + "/dual0");
                        ba = source.at(slotName + "/dual1");
                        darkRG = source.at(slotName + "/dual2");
                        darkB = source.at(slotName + "/dual3");
                        colors[layer] = rg;
                        alphas[layer] = ba;
                        dark0[layer] = darkRG;
                        dark1[layer] = darkB;
                    } else if (t->getRTTI().isExactly(spine::ColorTimeline::rtti)) {
                        auto ct = static_cast<spine::ColorTimeline *>(t);
                        if (ct->getSlotIndex() != int(i))
                            continue;
                        if (!queue.empty()) {
                            rg = {};
                            ba = {};
                        }
                        require(!rg.count, "Overlapping color tracks");
                        colorLayer = layer;
                        auto &f = ct->getFrames();
                        Range range = layerCurves[layer].at(slotName + "/color");
                        for (int pair = 0; pair < 2; pair++)
                            for (uint k = 0; k < range.count; k++) {
                                Key key = keys[range.start + k];
                                key.x = f[5 * k + 1 + 2 * pair];
                                key.y = f[5 * k + 2 + 2 * pair];
                                add(pair ? ba : rg, key);
                                colors[layer] = rg;
                                alphas[layer] = ba;
                            }
                    }
                }
            }
            std::vector<spine::Attachment *> candidates;
            if (!queue.empty() && slot->getAttachment())
                candidates.push_back(slot->getAttachment());
            for (uint l = 0; l < (queue.empty() ? (secondary ? 2u : 1u) : layerCount); l++)
                for (auto [time, a] : choices[l])
                    if (a && std::find(candidates.begin(), candidates.end(), a) == candidates.end())
                        candidates.push_back(a);
            for (auto a : candidates) {
                uint base = uint(vertices.size()), bone = index(&slot->getBone());
                if (a->getRTTI().isExactly(spine::ClippingAttachment::rtti)) {
                    auto mask = static_cast<spine::ClippingAttachment *>(a);
                    require(!clipSize && choices[0].size() == 1, "Unsupported dynamic mask");
                    clipBone = bone;
                    clipFirst = uint(keys.size());
                    clipSize = uint(mask->getVertices().size() / 2);
                    clipEnd = mask->getEndSlot() ? mask->getEndSlot()->getIndex() : int(slots.size());
                    if (mask->getBones().size()) {
                        clipBone = UINT_MAX;
                        clipSize = uint(mask->getWorldVerticesLength() / 2);
                        commands.push_back({7, uint(paths.size())});
                        packControls({}, slot, mask, true);
                        continue;
                    }
                    for (uint k = 0; k < clipSize; k++)
                        keys.push_back({0, mask->getVertices()[k * 2], mask->getVertices()[k * 2 + 1]});
                    continue;
                }
                if (a->getRTTI().isExactly(spine::BoundingBoxAttachment::rtti) ||
                    a->getRTTI().isExactly(spine::PathAttachment::rtti))
                    continue;
                parts.push_back({slot, a, base});
                Range visible{}, alternate{};
                if (!queue.empty()) {
                    std::vector<Range> ranges(layerCount);
                    for (uint l = 0; l < layerCount; l++)
                        if (hasSlot[l])
                            for (auto [time, obj] : choices[l])
                                add(ranges[l], {time, float(obj == a), 0, -2});
                    visible = {uint(keys.size()), uint(slot->getAttachment() == a)};
                    for (uint l = 0; l < layerCount; l++)
                        keys.push_back({0, float(ranges[l].start), float(ranges[l].count), float(colors[l].start),
                                        float(colors[l].count), float(alphas[l].start), float(alphas[l].count)});
                    std::vector<Tracks> light, darkKeys;
                    for (uint l = 0; l < layerCount; ++l) {
                        light.emplace_back(colors[l], alphas[l]);
                        darkKeys.emplace_back(dark0[l], dark1[l]);
                    }
                    colorLayer = packTracks(light).start;
                    visibilityLayer = packTracks(darkKeys).start;
                    darkRG = {};
                    darkB = {};
                    rg = {};
                    ba = {};
                } else if (secondary || choices[0].size() > 1)
                    for (uint l = 0; l <= (secondary ? 1u : 0u); l++)
                        for (auto [time, attachment] : choices[l])
                            add(l ? alternate : visible, {time, attachment == a ? 1.f : 0.f, 0, -2});
                auto vertex = [&](float u, float v, uint n) {
                    vertices.push_back({u,
                                        v,
                                        uint(weights.size()),
                                        n,
                                        rg,
                                        ba,
                                        visible,
                                        setup.r,
                                        setup.g,
                                        setup.b,
                                        setup.a,
                                        uint(slot->getData().getBlendMode() == spine::BlendMode_Additive),
                                        uint(int(i) <= clipEnd),
                                        alternate,
                                        colorLayer,
                                        visibilityLayer,
                                        darkRG,
                                        darkB,
                                        dark.r,
                                        dark.g,
                                        dark.b});
                };
                if (a->getRTTI().isExactly(spine::RegionAttachment::rtti)) {
                    auto region = static_cast<spine::RegionAttachment *>(a);
                    auto &pos = region->getOffset();
                    auto &uv = region->getUVs();
                    for (int j = 0; j < 4; ++j) {
                        int k = (j + 3) % 4 * 2;
                        vertex(uv[j * 2], uv[j * 2 + 1], 1);
                        weights.push_back({pos[k], pos[k + 1], 1, bone});
                    }
                    for (int n : {0, 1, 2, 2, 3, 0})
                        indices.push_back(static_cast<unsigned short>(base + n));
                    continue;
                }
                require(a->getRTTI().isExactly(spine::MeshAttachment::rtti), "Unsupported attachment");
                auto mesh = static_cast<spine::MeshAttachment *>(a);
                auto &uv = mesh->getUVs();
                auto &ids = mesh->getBones();
                auto &xy = mesh->getVertices();
                auto &tris = mesh->getTriangles();
                meshes++;
                weighted += ids.size() != 0;
                std::vector<Range> ranges(std::max(2u, layerCount));
                uint idsMorph[2]{};
                std::vector<spine::DeformTimeline *> deforms(ranges.size());
                for (uint layer = 0; layer < layerCount; layer++) {
                    auto &timelines = layers[layer]->getTimelines();
                    for (uint j = 0; j < timelines.size(); j++) {
                        auto t = timelines[j];
                        if (!t->getRTTI().isExactly(spine::DeformTimeline::rtti))
                            continue;
                        auto dt = static_cast<spine::DeformTimeline *>(t);
                        if (dt->getAttachment() != a)
                            continue;
                        uint l = transitions() || !queue.empty() ? layer : 0;
                        require(!queue.empty() || l < 2, "Unsupported deform layer");
                        deforms[l] = dt;
                        auto &r = ranges[l];
                        r = layerCurves[layer].at(slotName + "/" + a->getName().buffer());
                        require(dt->getVertices().size() == r.count, "Unexpected deform timeline");
                        for (uint k = 0; k < r.count; k++)
                            keys[r.start + k].x = float(k + 1);
                        if (!queue.empty())
                            continue;
                        Command op{4, morphs++, r.start, r.count + 1};
                        op.layer = layer;
                        idsMorph[l] = morphs;
                        commands.push_back(op);
                    }
                }
                uint bi = 0, vi = 0, di = 0;
                for (uint j = 0; j < uv.size(); j += 2) {
                    uint n = ids.size() ? uint(ids[bi++]) : 1;
                    maxWeights = std::max(maxWeights, n);
                    vertex(uv[j], uv[j + 1], n);
                    for (uint h = 0; h < n; h++) {
                        Weight w{xy[vi], xy[vi + 1], 1, bone};
                        vi += 2;
                        if (ids.size()) {
                            w.bone = uint(ids[bi++]);
                            w.factor = xy[vi++];
                        }
                        if (!queue.empty())
                            w.deform = queueDeforms(ranges, deforms, w, di, ids.size() != 0);
                        else
                            for (uint l = 0; l < 2; l++) {
                                auto r = ranges[l];
                                auto deform = deforms[l];
                                for (uint k = 0; k < r.count; k++) {
                                    auto &coords = deform->getVertices()[k];
                                    Key key = keys[r.start + k];
                                    key.x = coords[di] - (ids.size() ? 0 : w.x);
                                    key.y = coords[di + 1] - (ids.size() ? 0 : w.y);
                                    if (k == 0) {
                                        (l ? w.secondDeform : w.deform) = {uint(keys.size()), idsMorph[l]};
                                        keys.push_back({});
                                    }
                                    keys.push_back({0, key.x, key.y});
                                }
                            }
                        di += 2;
                        weights.push_back(w);
                    }
                }
                require(vi == xy.size() && bi == ids.size(), "Mesh layout mismatch");
                for (uint j = 0; j < tris.size(); j++)
                    indices.push_back(static_cast<unsigned short>(base + tris[j]));
            }
        }
        boundaries.push_back(uint(indices.size()));
        std::vector<Tracks> orders(layerCount);
        for (uint l = 0; l < layerCount; l++) {
            auto &ts = layers[l]->getTimelines();
            for (uint j = 0; j < ts.size(); j++) {
                if (!ts[j]->getRTTI().isExactly(spine::DrawOrderTimeline::rtti))
                    continue;
                auto dt = static_cast<spine::DrawOrderTimeline *>(ts[j]);
                if (!queue.empty())
                    order = {};
                orderLayer = l;
                for (uint k = 0; k < dt->getFrameCount(); k++) {
                    auto &map = dt->getDrawOrders()[k];
                    uint first = uint(keys.size());
                    for (uint z = 0; z < slots.size(); z++) {
                        uint slot = map.size() ? map[z] : z;
                        for (uint h = boundaries[slot]; h < boundaries[slot + 1]; h++)
                            keys.push_back({0, float(indices[h])});
                    }
                    require(keys.size() - first == indices.size(), "Invalid draw order");
                }
                uint first = uint(keys.size() - indices.size() * dt->getFrameCount());
                for (uint k = 0; k < dt->getFrameCount(); k++)
                    add(order, {dt->getFrames()[k], float(first + k * indices.size()), 0, -2});
                uint original = uint(keys.size());
                for (auto index : indices)
                    keys.push_back({0, float(index)});
                for (uint k = 0; k < order.count; k++)
                    keys[order.start + k].y = float(original);
                orders[l].first = order;
            }
        }
        if (!queue.empty() && order.count)
            order = packTracks(orders);
        printf("%s %s%s: %zu bones, %u meshes (%u weighted), %zu vertices, %zu influences (max %u), %zu "
               "triangles, %.4fs\n",
               name.c_str(), clip.c_str(), aimBone >= 0 ? " (mouse aim)" : "", defs.size(), meshes, weighted,
               vertices.size(), weights.size(), maxWeights, indices.size() / 3, animation->getDuration());
    }

    void validate(Frame f, const World *result, const ProbePoint *points) {
        double worst = 0, position = 0, vertexError = 0;
        uint samples = std::min(f.count, 10000u);
        std::vector<float> cpu(vertices.size() * 2);
        const char *worstBone = "";
        size_t checkedVertices = 0;
        for (uint n = 0; n < samples; n++) {
            uint id = n * (f.count - 1) / std::max(1u, samples - 1);
            float t = (id * 7919u % 10000u) * 0.0001f + f.cycles * (f.count == 1 ? 1.f : 0.8f + (id % 41) * 0.01f);
            if (!queue.empty())
                queueReference(f, id, result);
            else if (playlist || f.targetBone >= 0)
                reference(f, id);
            else
                apply(f.duration > 0 ? (t - floorf(t)) * f.duration : 0);
            auto diff = [](float x, float y) {
                require(std::isfinite(x - y), "Invalid GPU value");
                return std::abs(double(x) - y);
            };
            for (uint i = 0; i < f.bones; i++) {
                auto b = skeleton->getBones()[i];
                auto w = result[id * f.bones + i];
                auto error = std::max(
                    {diff(w.a, b->getA()), diff(w.b, b->getB()), diff(w.c, b->getC()), diff(w.d, b->getD())});
                if (int(i) == f.targetBone) {
                    float scale = std::min(f.cw / f.bounds.w, f.ch / f.bounds.h);
                    float u = ((id % f.columns + .5f) + (w.x - f.bounds.x) * scale / f.cw) / f.columns;
                    float v = ((id / f.columns + .5f) - (w.y - f.bounds.y) * scale / f.ch) / f.rows;
                    require(diff((2 * u - 1) * f.camera.zoom + f.camera.x, f.targetX) < .0001 &&
                                diff((1 - 2 * v) * f.camera.zoom + f.camera.y, f.targetY) < .0001,
                            "Cursor projection mismatch");
                }
                if (error > worst) {
                    worst = error;
                    worstBone = b->getData().getName().buffer();
                }
                position = std::max({position, diff(w.x, b->getWorldX()), diff(w.y, b->getWorldY())});
            }
            if (n >= 64)
                continue;
            for (auto part : parts) {
                auto s = part.slot;
                auto a = part.attachment;
                auto gpu = points + n * vertices.size() + part.first;
                bool active = a == s->getAttachment();
                require(active == (gpu->visible > 0.5f), "GPU attachment mismatch");
                if (!active)
                    continue;
                auto &color = s->getColor();
                require(std::max({diff(gpu->r, color.r), diff(gpu->g, color.g), diff(gpu->b, color.b),
                                  diff(gpu->a, color.a)}) < 0.0005,
                        "GPU color mismatch");
                if (s->getData().hasDarkColor()) {
                    auto &dark = s->getDarkColor();
                    require(std::max({diff(gpu->dr, dark.r), diff(gpu->dg, dark.g), diff(gpu->db, dark.b)}) <
                                .0005,
                            "Dark tint mismatch");
                }
                size_t length = 8;
                if (a->getRTTI().isExactly(spine::RegionAttachment::rtti))
                    static_cast<spine::RegionAttachment *>(a)->computeWorldVertices(s->getBone(), cpu.data(), 0,
                                                                                    2);
                else {
                    auto mesh = static_cast<spine::MeshAttachment *>(a);
                    length = mesh->getWorldVerticesLength();
                    mesh->computeWorldVertices(*s, 0, length, cpu.data(), 0, 2);
                }
                if (diff(cpu[0], gpu->x) > .05 || diff(cpu[1], gpu->y) > .05)
                    printf("vertex %s %.5f %.5f vs %.5f %.5f\n", a->getName().buffer(), cpu[0], cpu[1], gpu->x,
                           gpu->y);
                checkedVertices += length / 2;
                for (size_t j = 0; j < length / 2; j++)
                    vertexError =
                        std::max({vertexError, diff(cpu[2 * j], gpu[j].x), diff(cpu[2 * j + 1], gpu[j].y)});
            }
        }
        printf(
            "reference: %u matrices, max basis error %.7f (%s), translation %.7f, %zu vertices max error %.7f\n",
            samples * f.bones, worst, worstBone, position, checkedVertices, vertexError);
        require(worst < 0.0005 && position < 0.05 && vertexError < 0.05, "GPU/CPU mismatch");
    }
};
ComPtr<ID3DBlob> shader(const char *entry, const char *target, bool queued = false, bool withEvents = false) {
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    static std::map<std::pair<std::string, std::string>, ComPtr<ID3DBlob>> cache;
    auto &code = cache[{entry, queued ? std::string(target) + (withEvents ? "E" : "Q") : target}];
    if (code)
        return code;
    auto started = Clock::now();
    ComPtr<ID3DBlob> error;
    auto source = resource(IDR_SHADER, "spine.hlsl");
    D3D_SHADER_MACRO macros[] = {{"QUEUE", "1"},
                                 {std::string_view(entry) == "Animate" ? "QUEUE_COMPUTE" : "QUEUE_RENDER", "1"},
                                 {withEvents ? "EVENT_PASS" : nullptr, withEvents ? "1" : nullptr},
                                 {nullptr, nullptr}};
    HRESULT hr = D3DCompile(source.data(), source.size(), "spine.hlsl", queued ? macros : nullptr, nullptr, entry,
                            target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &error);
    if (error)
        fprintf(stderr, "%s\n", (char *)error->GetBufferPointer());
    check(hr);
    printf("shader compile entry=%s target=%s queued=%d events=%d ms=%.3f bytes=%zu\\n", entry, target,
           int(queued), int(withEvents), std::chrono::duration<double, std::milli>(Clock::now() - started).count(),
           code->GetBufferSize());
    return code;
}

// Compile all shader variants while the menu is idle so the first preview
// does not hide the menu during the D3D compiler's initial optimization pass.
void warmShaders() {
    shader("Animate", "cs_5_1");
    shader("VS", "vs_5_1");
    shader("PS", "ps_5_1");
    shader("Probe", "cs_5_1");
    shader("Animate", "cs_5_1", true);
    shader("Animate", "cs_5_1", true, true);
    shader("VS", "vs_5_1", true);
    shader("Probe", "cs_5_1", true);
}

struct Gpu {
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter3> memoryAdapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue, copyQueue;
    ComPtr<ID3D12Fence> copyFence;
    UINT64 copyTicket = 0;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> cs, probe, draw;
    ComPtr<ID3D12DescriptorHeap> srv, rtv;
    ComPtr<ID3D12QueryHeap> queries;
    Resource pathData, commands, weights, target, texture, defs, keys, vertices, indices, poses;
    UINT64 ticket = 0, hz = 0;
    uint width, height, indexCount;
    Frame frame{};
    int aimIndex = -1;
    Gpu(Model &model, uint count, uint w, uint h) : width(w), height(h), indexCount(uint(model.indices.size())) {
        uint cols = uint(ceil(sqrt(double(count) * w / h * 0.85)));
        cols = std::min(cols, count);
        uint rows = (count + cols - 1) / cols;
        frame = {count,
                 uint(model.defs.size()),
                 cols,
                 rows,
                 0,
                 model.animation->getDuration(),
                 float(w) / cols,
                 float(h) / rows,
                 {},
                 uint(model.commands.size()),
                 uint(model.vertices.size()),
                 model.clipBone,
                 model.morphs,
                 model.clipFirst,
                 model.bounds,
                 model.clipSize,
                 model.scratch,
                 model.sampleBase};
        if (!model.queue.empty()) {
            frame.mode = Queued;
            frame.queueSize = model.layerCount;
            frame.queueBase = model.queueBase;
            frame.queueStart = frame.bones + model.pathScratch + frame.morphs + 2 * frame.scratch + 1;
        }
        if (model.playlist) {
            frame.mode = model.playlist->mode;
            frame.fade = model.playlist->fade;
            frame.alpha = model.playlist->alpha;
            frame.secondDuration = model.layers[1]->getDuration();
            if (model.layers[2])
                frame.thirdDuration = model.layers[2]->getDuration();
        }
        frame.order = model.order;
        frame.orderLayer = model.orderLayer;
        frame.followX = model.followX;
        aimIndex = model.aimBone;
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> adapter;
        check(
            factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
        check(adapter.As(&memoryAdapter));
        DXGI_ADAPTER_DESC1 desc{};
        check(adapter->GetDesc1(&desc));
        require(!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE), "Hardware adapter required");
        printf("GPU %ls, %ux%u, %u instances, %ux%u grid, %u triangles\n", desc.Description, w, h, count, cols,
               rows, count * indexCount / 3);
        check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        check(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        check(queue->GetTimestampFrequency(&hz));
        for (auto &s : ring)
            check(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&s.allocator)));
        check(device->CreateCommandList(0, q.Type, ring[0].allocator.Get(), nullptr, IID_PPV_ARGS(&cmd)));
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        require(fenceEvent != nullptr, "Direct fence event creation failed");
        D3D12_QUERY_HEAP_DESC query{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 3 * maxBatch + 2};
        check(device->CreateQueryHeap(&query, IID_PPV_ARGS(&queries)));
        for (auto &s : ring)
            s.timestamps = buffer((3 * maxBatch + 2) * 8, D3D12_HEAP_TYPE_READBACK);
        pipeline();
        initResources(model);
    }
    EventSink events;
    static constexpr uint depth = 4;
    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator;
        Resource output, read, timestamps, matrices;
        ComPtr<ID3D12CommandAllocator> copyAllocator;
        ComPtr<ID3D12GraphicsCommandList> copyList;
        uint records = 0, primary = 0;
        UINT64 spillOffset = 0;
        UINT64 readBytes = 0;
        uint quietUses = 0;
        UINT64 quietMax = 0;
        bool copied = false;
        UINT64 fenceValue = 0;
        bool hasEvents = false;
        std::function<void(Slot &)> completed;
        uint64_t sequence = 0;
        Clock::time_point submitted{};
        bool split = false;
        ComPtr<ID3D12CommandAllocator> dmaAllocator;
        ComPtr<ID3D12GraphicsCommandList> dmaList;
        bool dma = false;
        UINT64 prefix = 0;
        const uint *mapped = nullptr;
        uint emptyUses = 0;
        void unmap() {
            if (mapped) {
                D3D12_RANGE empty{};
                read->Unmap(0, &empty);
                mapped = nullptr;
            }
        }
        ~Slot() { unmap(); }
    };
    Slot ring[depth];
    uint current = 0, pending = 0;
    uint64_t submitSequence = 0;
    bool lowLatency = true, measureLatency = false, independent = true;
    std::vector<double> firstListener, lastListener;
    std::vector<uint> frameLag;
    bool asynchronous = false;
    uint capacity = 0, eventBits = 0, recordBytes = 0;
    uint64_t transferBytes = 0, extraBytes = 0, inlineBatches = 0;
    bool coalesce = true;
    UINT64 blocks = 0;
    double waitMs = 0;
    HANDLE fenceEvent = nullptr;
    HANDLE copyFenceEvent = nullptr;
    // A persistent readback mapping is only inspected after its producer fence.
    void mapRead(Slot &slot) {
        if (slot.mapped)
            return;
        void *base;
        check(slot.read->Map(0, nullptr, &base));
        slot.mapped = static_cast<const uint *>(base);
    }
    Resource zeroCounter;
    bool fixedCapacity = false;
    static constexpr UINT64 page = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    uint grows = 0, shrinks = 0, quietFrames = 0, scratchMax = 0;
    UINT64 liveRead = 0, peakRead = 0;
    UINT64 readSize(UINT64 bytes) const {
        return std::min<UINT64>(4 + UINT64(capacity) * recordBytes, (bytes + page - 1) / page * page);
    }
    void resizeRead(Slot &slot, UINT64 bytes) {
        slot.unmap();
        slot.read = buffer(bytes, D3D12_HEAP_TYPE_READBACK);
        liveRead = liveRead - slot.readBytes + bytes;
        peakRead = std::max(peakRead, liveRead);
        slot.readBytes = bytes;
        slot.quietUses = 0;
        slot.quietMax = 0;
    }
    // Return true when resizing invalidates the counter copy and its prefix.
    bool fitRead(Slot &slot, UINT64 bytes) {
        if (fixedCapacity)
            return false;
        UINT64 needed = readSize(bytes);
        // A coalesced prefix is already resident in this allocation. Keep
        // the slot until delivery completes instead of shrinking underneath
        // the prefix and losing the records that precede the current count.
        if (slot.prefix && needed < slot.readBytes)
            return false;
        if (needed > slot.readBytes) {
            resizeRead(slot, readSize(bytes + bytes / 4));
            ++grows;
            return true;
        } else if (needed < slot.readBytes && bytes <= slot.readBytes / 2) {
            slot.quietMax = std::max(slot.quietMax, needed);
            if (++slot.quietUses == 16) {
                resizeRead(slot, slot.quietMax);
                ++shrinks;
                return true;
            }
        } else {
            slot.quietUses = 0;
            slot.quietMax = 0;
        }
        return false;
    }
    // Output N is shared with N-2. Each slot keeps a reference to its
    // generation until its own payload fence retires, including during resize.
    struct Output {
        Resource buffer;
        UINT64 target = 0, quietMax = 0;
        uint quiet = 0;
    } outputs[2];
    bool dynamicOutput = false;
    UINT64 minOutput = 0;
    uint outGrows = 0, outShrinks = 0, spills = 0;
    UINT64 spillBytes = 0, peakOutput = 0;
    UINT64 outputUsage() {
        UINT64 total = 0;
        ID3D12Resource *seen[depth + 2]{};
        uint n = 0;
        auto add = [&](const Resource &r) {
            if (!r || std::find(seen, seen + n, r.Get()) != seen + n)
                return;
            seen[n++] = r.Get();
            total += (r->GetDesc().Width + page - 1) / page * page;
        };
        for (auto &o : outputs)
            add(o.buffer);
        for (auto &slot : ring)
            add(slot.output);
        return total;
    }
    void allocateOutput(Output &o) {
        o.buffer = buffer(o.target, D3D12_HEAP_TYPE_DEFAULT);
        transition(o.buffer.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        peakOutput = std::max(peakOutput, outputUsage());
    }
    void fitOutput(Slot &slot, UINT64 bytes) {
        if (!dynamicOutput)
            return;
        auto &o = outputs[(&slot - ring) % 2];
        auto needed = std::max(minOutput, readSize(bytes));
        if (needed > o.target) {
            o.target = readSize(bytes + bytes / 4);
            ++outGrows;
        } else if (needed < o.target && bytes <= o.target / 2) {
            o.quietMax = std::max(o.quietMax, needed);
            if (++o.quiet < 16)
                return;
            o.target = o.quietMax;
            ++outShrinks;
        }
        o.quiet = 0;
        o.quietMax = 0;
    }
    std::vector<uint64_t> records, scratch;
    const std::vector<Notification> *eventTable = nullptr;
    ComPtr<ID3D12PipelineState> eventCS;
    bool listening = false, awaiting = false;

    // Never release resources referenced by queued commands on an exceptional exit.
    ~Gpu() {
        if (paceTimer)
            CloseHandle(paceTimer);
        if (ticket && fence && fence->GetCompletedValue() < ticket)
            fence->SetEventOnCompletion(ticket, nullptr);
        if (copyTicket && copyFence && copyFence->GetCompletedValue() < copyTicket)
            copyFence->SetEventOnCompletion(copyTicket, nullptr);
        if (fenceEvent)
            CloseHandle(fenceEvent);
        if (copyFenceEvent)
            CloseHandle(copyFenceEvent);
    }
    void enableEvents(Model &m, bool force32 = false, bool fixed = false, bool adaptive = true) {
        require(frame.mode == Queued, "Events require AnimationState queue playback");
        if (!eventCS) {
            D3D12_COMMAND_QUEUE_DESC cq{D3D12_COMMAND_LIST_TYPE_COPY};
            check(device->CreateCommandQueue(&cq, IID_PPV_ARGS(&copyQueue)));
            check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copyFence)));
            copyFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            require(copyFenceEvent != nullptr, "Copy fence event creation failed");

            auto code = shader("Animate", "cs_5_1", true, true);
            D3D12_COMPUTE_PIPELINE_STATE_DESC cp{};
            cp.pRootSignature = root.Get();
            cp.CS = {code->GetBufferPointer(), code->GetBufferSize()};
            check(device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&eventCS)));
            const uint codes = uint(m.notifications.size());
            eventBits = force32 ? 32 : codes <= 16 ? 4 : codes <= 256 ? 8 : codes <= 65536 ? 16 : 32;
            if (eventBits < 32 && frame.count > (UINT_MAX >> eventBits) + 1)
                eventBits = 32;
            recordBytes = eventBits == 32 ? 8 : 4;
            fixedCapacity = fixed;
            uint limit = m.eventStride - 1;
            // A positive-duration single entry starts at zero and cannot
            // complete on that update. Each key can occur at most once.
            if (!fixed && m.queue.size() == 1 && m.queue.front().anim->getDuration() > 0)
                --limit;
            const uint64_t maxRecords = uint64_t(limit) * frame.count;
            require(limit < (1u << 26) && maxRecords <= (UINT_MAX - 1) / (recordBytes / 4),
                    "Event buffer too large");
            capacity = uint(maxRecords);
            uint width = eventBits == 4 ? 0 : eventBits == 8 ? 1 : eventBits == 16 ? 2 : 3;
            frame.eventStride = limit | (width << 26);
            dynamicOutput = adaptive && !fixed;
            if (dynamicOutput) {
                // Each parity has half the unused queued state snapshot.
                // Keep enough primary records to cover even the full queue bound.
                UINT64 reserve = UINT64(frame.count) * sizeof(World) / 2 / recordBytes;
                minOutput = readSize(4 + (maxRecords - std::min(maxRecords, reserve)) * recordBytes);
                for (auto &o : outputs) {
                    o.target = minOutput;
                    allocateOutput(o);
                }
            }
            const uint zero = 0;
            zeroCounter = upload(&zero, 1);
            for (uint i = 0; i < depth; ++i) {
                auto &slot = ring[i];
                const auto bytes = 4 + maxRecords * recordBytes;
                if (dynamicOutput)
                    slot.output = outputs[i % 2].buffer;
                else if (!fixed && i >= 2)
                    slot.output = ring[i % 2].output;
                else {
                    slot.output = buffer(bytes, D3D12_HEAP_TYPE_DEFAULT);
                    transition(slot.output.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
                }
                resizeRead(slot, fixed ? bytes : readSize(4));
                check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                     IID_PPV_ARGS(&slot.copyAllocator)));
                check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.copyAllocator.Get(),
                                                nullptr, IID_PPV_ARGS(&slot.copyList)));
                check(slot.copyList->Close());
                check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY,
                                                     IID_PPV_ARGS(&slot.dmaAllocator)));
                check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY, slot.dmaAllocator.Get(), nullptr,
                                                IID_PPV_ARGS(&slot.dmaList)));
                check(slot.dmaList->Close());
            }
            eventTable = &m.notifications;
            events.entries.resize(m.queue.size());
            printf("Sparse events: 4-byte count + %u bytes/record, %u-bit codes, capacity %u\n", recordBytes,
                   eventBits, capacity);
        }
        asynchronous = listening = true;
    }
    // Avoid a kernel round trip for a short transfer, then block on the fence.
    void waitForTicket(ID3D12Fence *target, UINT64 value, bool shortWait) {
        if (target->GetCompletedValue() >= value)
            return;
        if (shortWait) {
            const auto until = Clock::now() + std::chrono::microseconds(40);
            do {
                for (int i = 0; i < 8; ++i)
                    YieldProcessor();
                if (target->GetCompletedValue() >= value)
                    return;
            } while (Clock::now() < until);
        }
        ++blocks;
        HANDLE event = target == fence.Get() ? fenceEvent : copyFenceEvent;
        require(event != nullptr, "Fence wait event is not initialized");
        check(target->SetEventOnCompletion(value, event));
        require(WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0, "Fence wait failed");
    }
    void waitForFrame(Slot &slot) {
        waitForTicket(fence.Get(), slot.fenceValue, slot.split && slot.dma && frame.count <= 10000);
        check(device->GetDeviceRemovedReason());
    }
    // The host must see the count before recording the exact-length payload.
    // The Direct fence covers both animation and the counter readback.
    bool preparePayload(Slot &slot, bool dma = false) {
        if (!slot.hasEvents || slot.copied)
            return false;
        auto begin = Clock::now();
        waitForFrame(slot);
        waitMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        if (slot.prefix) {
            slot.records = *slot.mapped;
            slot.emptyUses = slot.records ? 0 : std::min(4u, slot.emptyUses + 1);
        } else {
            D3D12_RANGE header{0, 4}, empty{};
            void *ptr;
            check(slot.read->Map(0, &header, &ptr));
            slot.records = *static_cast<const uint *>(ptr);
            slot.read->Unmap(0, &empty);
        }
        require(slot.records <= capacity, "GPU event stream overflow");
        slot.copied = true;
        const UINT64 bytes = UINT64(slot.records) * recordBytes;
        UINT64 first = UINT64(std::min(slot.primary, slot.records)) * recordBytes;
        fitOutput(slot, 4 + bytes);
        transferBytes += 4 + bytes;
        if (slot.prefix && bytes <= slot.prefix) {
            extraBytes += slot.prefix - bytes;
            inlineBatches += slot.records != 0;
            return false;
        }
        // A partial prefix survives only if the allocation survives. A
        // shrink on the sixteenth quiet use also discards that prefix.
        UINT64 skip = slot.prefix;
        if (fitRead(slot, 4 + bytes)) {
            extraBytes += skip;
            skip = 0;
        }
        if (!bytes)
            return false;
        auto list = dma ? slot.dmaList.Get() : slot.copyList.Get();
        auto allocator = dma ? slot.dmaAllocator.Get() : slot.copyAllocator.Get();
        check(allocator->Reset());
        check(list->Reset(allocator, nullptr));
        if (!dma)
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3 * maxBatch);
        if (first > skip)
            list->CopyBufferRegion(slot.read.Get(), 4 + skip, slot.output.Get(), 4 + skip, first - skip);
        if (first < bytes) {
            require(dynamicOutput && bytes - first <= UINT64(frame.count) * sizeof(World) / 2,
                    "Event spill exceeds pose storage");
            ++spills;
            spillBytes += bytes - first;
            if (!dma)
                transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_COPY_SOURCE, list);
            list->CopyBufferRegion(slot.read.Get(), 4 + first, poses.Get(), slot.spillOffset, bytes - first);
            if (!dma)
                transition(poses.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, poseRead, list);
        }
        if (!dma) {
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3 * maxBatch + 1);
            list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3 * maxBatch, 2,
                                   slot.timestamps.Get(), 3 * maxBatch * 8);
        }
        check(list->Close());
        return true;
    }
    void finishPayload(Slot &slot) {
        if (!preparePayload(slot))
            return;
        ID3D12CommandList *lists[] = {slot.copyList.Get()};
        queue->ExecuteCommandLists(1, lists);
        check(queue->Signal(fence.Get(), ++ticket));
        slot.fenceValue = ticket;
    }
    // The animation fence covers the four-byte count and the UAV writes.
    // Buffers decay to COMMON between queue executions. Only read-only
    // accesses are allowed until the copy fence has completed.
    void transferEvents(Slot &slot) {
        if (!preparePayload(slot, true))
            return;
        ID3D12CommandList *lists[] = {slot.dmaList.Get()};
        copyQueue->ExecuteCommandLists(1, lists);
        check(copyQueue->Signal(copyFence.Get(), ++copyTicket));
        auto begin = Clock::now();
        waitForTicket(copyFence.Get(), copyTicket, true);
        waitMs += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        check(device->GetDeviceRemovedReason());
    }
    void deliverFrame(Slot &slot) {
        drainEvents(slot);
        // A shrink can release the mapped prefix, so defer it until after delivery.
        if (slot.prefix && UINT64(slot.records) * recordBytes <= slot.prefix)
            fitRead(slot, 4 + UINT64(slot.records) * recordBytes);
    }
    void drainEvents(Slot &slot) {
        // Release the sorting workspace after a sustained drop in occupancy.
        if (!fixedCapacity && records.capacity() > 1024 && slot.records <= records.capacity() / 4) {
            scratchMax = std::max(scratchMax, slot.records);
            if (++quietFrames == 64) {
                std::vector<uint64_t>(scratchMax).swap(records);
                if (frame.count > 1)
                    std::vector<uint64_t>(scratchMax).swap(scratch);
                quietFrames = scratchMax = 0;
            }
        } else
            quietFrames = scratchMax = 0;
        if (!slot.records)
            return;
        auto start = Clock::now();
        records.resize(slot.records);
        D3D12_RANGE range{4, 4 + SIZE_T(slot.records) * recordBytes}, empty{};
        void *memory = nullptr;
        if (slot.prefix)
            mapRead(slot);
        else
            check(slot.read->Map(0, &range, &memory));
        auto words = (slot.prefix ? slot.mapped : static_cast<const uint *>(memory)) + 1;
        if (eventBits == 32) {
            uint i = 0;
            for (; i < std::min(slot.primary, slot.records); ++i, words += 2)
                records[i] = (uint64_t(words[1]) << 32) | words[0];
            // Wide spill pairs use exact numeric floats in the pose buffer.
            for (; i < slot.records; ++i, words += 2) {
                float pair[2];
                memcpy(pair, words, sizeof(pair));
                records[i] = (uint64_t(pair[1]) << 32) | uint(pair[0]);
            }
        } else {
            uint mask = UINT_MAX >> (32 - eventBits);
            for (auto &r : records) {
                uint word = *words++;
                r = (uint64_t(word >> eventBits) << 32) | (word & mask);
            }
        }
        if (!slot.prefix)
            slot.read->Unmap(0, &empty);
        // Stable radix passes preserve each lane's append order, including
        // multiple events for one instance. No scan over inactive instances.
        if (frame.count > 1) {
            scratch.resize(records.size());
            for (uint shift = 0; shift < 32 && ((frame.count - 1) >> shift); shift += 9) {
                uint bins[512]{};
                auto bucket = [shift](uint64_t r) { return uint(r >> (32 + shift)) & 511; };
                for (auto r : records)
                    ++bins[bucket(r)];
                uint sum = 0;
                for (auto &n : bins) {
                    uint old = n;
                    n = sum;
                    sum += old;
                }
                for (auto r : records)
                    scratch[bins[bucket(r)]++] = r;
                records.swap(scratch);
            }
        }
        const bool timed = measureLatency && profileMemory;
        auto lag = uint(submitSequence - slot.sequence);
        if (lowLatency)
            require(lag == 0, "Event delivery escaped its source frame");
        Clock::time_point first;
        for (auto &r : records) {
            auto message = eventTable->at(uint(r));
            message.instance = uint(r >> 32);
            require(message.instance < frame.count, "Invalid event instance");
            if (timed && &r == records.data())
                first = Clock::now();
            events.deliver(message);
        }
        if (timed) {
            auto end = Clock::now();
            firstListener.push_back(std::chrono::duration<double, std::milli>(first - slot.submitted).count());
            lastListener.push_back(std::chrono::duration<double, std::milli>(end - slot.submitted).count());
            frameLag.push_back(lag);
        }
        events.dispatchSeconds += std::chrono::duration<double>(Clock::now() - start).count();
    }
    void retire() {
        auto &slot = ring[(current + depth - pending) % depth];
        finishPayload(slot);
        waitForFrame(slot);
        --pending;
        auto done = std::move(slot.completed);
        if (slot.hasEvents)
            deliverFrame(slot);
        if (dynamicOutput)
            slot.output.Reset();
        if (done)
            done(slot);
    }
    // Start animation before recording the draw. The allocator stays live
    // until the final draw fence, even when callbacks have already run.
    void submitAnimation() {
        auto &slot = ring[current];
        check(cmd->Close());
        ID3D12CommandList *lists[] = {cmd.Get()};
        slot.sequence = ++submitSequence;
        if (measureLatency)
            slot.submitted = Clock::now();
        queue->ExecuteCommandLists(1, lists);
        check(queue->Signal(fence.Get(), ++ticket));
        slot.fenceValue = ticket;
        slot.hasEvents = true;
        slot.copied = false;
        slot.records = 0;
        slot.split = true;
        check(cmd->Reset(slot.allocator.Get(), nullptr));
    }
    void flush() {
        while (pending)
            retire();
    }
    void clearEvents() {
        flush();
        if (!listening || lastTime < 0)
            return;
        frame.delta = -2;
        animate();
        submit();
        lastTime = -1;
    }
    void submit(bool defer = false, std::function<void(Slot &)> done = {}) {
        check(cmd->Close());
        auto &slot = ring[current];
        const bool split = slot.split;
        slot.dma = split && independent;
        if (split) {
            // In independent mode submit the draw before reading the counter
            // so rasterization can overlap the copy engine and CPU dispatch.
            if (!slot.dma)
                finishPayload(slot);
            ID3D12CommandList *lists[] = {cmd.Get()};
            queue->ExecuteCommandLists(1, lists);
            check(queue->Signal(fence.Get(), ++ticket));
            if (slot.dma)
                transferEvents(slot);
            else
                waitForFrame(slot);
            slot.split = false;
            slot.hasEvents = false;
        } else {
            auto &older = ring[(current + depth - 2) % depth];
            bool copy = pending >= 2 && preparePayload(older);
            ID3D12CommandList *lists[] = {cmd.Get(), older.copyList.Get()};
            if (copy && !fixedCapacity)
                std::swap(lists[0], lists[1]);
            slot.sequence = ++submitSequence;
            if (measureLatency)
                slot.submitted = Clock::now();
            queue->ExecuteCommandLists(copy ? 2 : 1, lists);
            check(queue->Signal(fence.Get(), ++ticket));
            if (copy)
                older.fenceValue = ticket;
            slot.hasEvents = awaiting;
            slot.copied = false;
            slot.records = 0;
        }
        slot.fenceValue = ticket;
        awaiting = false;
        slot.completed = std::move(done);
        ++pending;
        current = (current + 1) % depth;
        if (split)
            deliverFrame(slot);
        if (!defer || (lowLatency && slot.hasEvents))
            flush();
        else if (pending == depth)
            retire();
        auto &next = ring[current];
        check(next.allocator->Reset());
        check(cmd->Reset(next.allocator.Get(), nullptr));
    }
    Resource create(D3D12_RESOURCE_DESC desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
        Resource res;
        D3D12_HEAP_PROPERTIES heap{type};
        check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                              IID_PPV_ARGS(&res)));
        return res;
    }
    Resource buffer(UINT64 size, D3D12_HEAP_TYPE type) {
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                              D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
        if (type == D3D12_HEAP_TYPE_DEFAULT)
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return create(d, type,
                      type == D3D12_HEAP_TYPE_UPLOAD     ? D3D12_RESOURCE_STATE_GENERIC_READ
                      : type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST
                                                         : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    void transition(ID3D12Resource *res, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after,
                    ID3D12GraphicsCommandList *list = nullptr) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {res, 0, before, after};
        (list ? list : cmd.Get())->ResourceBarrier(1, &b);
    }
    template <class T> Resource upload(const T *data, size_t count) {
        size_t size = count * sizeof(T);
        auto res = buffer(size, D3D12_HEAP_TYPE_UPLOAD);
        void *mapped;
        check(res->Map(0, nullptr, &mapped));
        memcpy(mapped, data, size);
        res->Unmap(0, nullptr);
        return res;
    }

    void pipeline() {
        D3D12_ROOT_PARAMETER params[11]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, frameWords};
        for (uint i = 0; i < 4; i++) {
            params[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[i + 1].Descriptor = {i, 0};
        }
        params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 4};
        params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[6].DescriptorTable = {1, &range};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy = 1;
        for (uint i = 7; i <= 8; i++) {
            params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[i].Descriptor = {i - 2, 0};
        }
        params[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[9].Descriptor = {1, 0};
        params[10].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[10].Descriptor = {7, 0};
        D3D12_ROOT_SIGNATURE_DESC desc{11, params, 1, &sampler};
        ComPtr<ID3DBlob> blob;
        check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
        check(
            device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));
        auto compute = shader("Animate", "cs_5_1", frame.mode == Queued),
             vs = shader("VS", "vs_5_1", frame.mode == Queued), ps = shader("PS", "ps_5_1");
        D3D12_COMPUTE_PIPELINE_STATE_DESC cp{};
        cp.pRootSignature = root.Get();
        cp.CS = {compute->GetBufferPointer(), compute->GetBufferSize()};
        check(device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&cs)));
        auto test = shader("Probe", "cs_5_1", frame.mode == Queued);
        cp.CS = {test->GetBufferPointer(), test->GetBufferSize()};
        check(device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&probe)));
        D3D12_GRAPHICS_PIPELINE_STATE_DESC gp{};
        gp.pRootSignature = root.Get();
        gp.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        gp.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        gp.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        gp.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        gp.RasterizerState.DepthClipEnable = TRUE;
        gp.BlendState.RenderTarget[0] = {TRUE,
                                         FALSE,
                                         D3D12_BLEND_ONE,
                                         D3D12_BLEND_INV_SRC_ALPHA,
                                         D3D12_BLEND_OP_ADD,
                                         D3D12_BLEND_ONE,
                                         D3D12_BLEND_INV_SRC_ALPHA,
                                         D3D12_BLEND_OP_ADD,
                                         D3D12_LOGIC_OP_NOOP,
                                         D3D12_COLOR_WRITE_ENABLE_ALL};
        gp.SampleMask = UINT_MAX;
        gp.SampleDesc.Count = 1;
        gp.NumRenderTargets = 1;
        gp.RTVFormats[0] = format;
        gp.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        check(device->CreateGraphicsPipelineState(&gp, IID_PPV_ARGS(&draw)));
    }
    void initResources(Model &m) {
        commands = upload(m.commands.data(), m.commands.size());

        defs = upload(m.packedBones.data(), m.packedBones.size());
        keys = upload(m.keys.data(), m.keys.size());

        if (!m.paths.empty())
            pathData = upload(m.paths.data(), m.paths.size());
        if (!m.weights.empty())
            weights = upload(m.weights.data(), m.weights.size());
        poses = buffer(size_t(frame.count) *
                           (frame.bones + m.pathScratch + frame.morphs + 2 * frame.scratch +
                            (frame.mode != Single) + 2 * frame.queueSize + m.historySize) *
                           sizeof(World),
                       D3D12_HEAP_TYPE_DEFAULT);
        transition(poses.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, poseRead);
        if (m.sampleBase || m.vertices.empty()) {
            submit();
            return;
        }

        vertices = upload(m.vertices.data(), m.vertices.size());
        indices = upload(m.indices.data(), m.indices.size());
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv)));
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&srv)));
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, format, {1, 0}};
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        target = create(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        device->CreateRenderTargetView(target.Get(), nullptr, rtv->GetCPUDescriptorHandleForHeapStart());
        int w, h, n;
        auto png = resource(m.name == "stretchyman-pro"     ? 308
                            : m.name == "vine-pro"          ? IDR_VINE_PNG
                            : m.name == "tank-pro"          ? IDR_TANK_PNG
                            : m.name == "mix-and-match-pro" ? IDR_MIX_PNG
                            : m.raptor                      ? IDR_RAPTOR_PNG
                                                            : IDR_PNG,
                            "atlas PNG");
        auto pixels =
            stbi_load_from_memory(reinterpret_cast<const stbi_uc *>(png.data()), int(png.size()), &w, &h, &n, 4);
        require(pixels && w > 0 && h > 0, "Invalid atlas image");
        auto temp = upload(pixels, w * h * 4);
        stbi_image_free(pixels);
        d.Width = w;
        d.Height = h;
        d.Flags = D3D12_RESOURCE_FLAG_NONE;
        texture = create(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION src{temp.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        device->GetCopyableFootprints(&d, 0, 1, 0, &src.PlacedFootprint, nullptr, nullptr, nullptr);
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        device->CreateShaderResourceView(texture.Get(), nullptr, srv->GetCPUDescriptorHandleForHeapStart());
        submit();
    }
    static constexpr auto poseRead =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    void animate() {
        transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(root.Get());
        if (listening) {
            require(!awaiting, "Submit each event frame before recording another");
            auto &slot = ring[current];
            if (dynamicOutput) {
                auto &o = outputs[current % 2];
                if (o.target != o.buffer->GetDesc().Width)
                    allocateOutput(o);
                slot.output = o.buffer;
                slot.spillOffset =
                    UINT64(frame.count) * sizeof(World) * (frame.bones + frame.morphs + 2 * frame.scratch) +
                    (current % 2) * (UINT64(frame.count) * sizeof(World) / 2 / recordBytes) * recordBytes;
            }
            slot.primary = uint((slot.output->GetDesc().Width - 4) / recordBytes);
            auto out = ring[current].output.Get();
            transition(out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyBufferRegion(out, 0, zeroCounter.Get(), 0, 4);
            transition(out, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRootUnorderedAccessView(9, out->GetGPUVirtualAddress());
        }
        cmd->SetPipelineState(listening ? eventCS.Get() : cs.Get());
        Frame dispatch = frame;
        if (listening) {
            // EVENT_PASS reuses the sampling offset constant for the primary record count.
            dispatch.sampleBase = ring[current].primary;
            dispatch.eventStride |= (current % 2) << 28;
        }
        cmd->SetComputeRoot32BitConstants(0, frameWords, &dispatch, 0);
        // Bind valid fallback buffers on rigs without path commands.
        cmd->SetComputeRootShaderResourceView(10, (pathData ? pathData : defs)->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(8, (weights ? weights : defs)->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(1, defs->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(2, keys->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(7, commands->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(5, poses->GetGPUVirtualAddress());
        cmd->Dispatch((frame.count + 63) / 64, 1, 1);
        transition(poses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, poseRead);
        if (listening) {
            auto out = ring[current].output.Get();
            transition(out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            auto &slot = ring[current];
            slot.prefix = 0;
            if (coalesce && lowLatency && independent) {
                // Size both sides before recording the copy. Never decode padding.
                // Start with one record per eight instances. Repeated empty
                // frames reduce this slot to a single cache line.
                UINT64 budget =
                    std::min<UINT64>(page, ((4 + UINT64(frame.count) * recordBytes / 8 + 255) / 256) * 256);
                if (slot.emptyUses >= 4)
                    budget = 64;
                slot.prefix = std::min({budget - 4, slot.readBytes - 4, UINT64(slot.primary) * recordBytes});
                slot.prefix -= slot.prefix % recordBytes;
                mapRead(slot);
            } else
                slot.unmap();
            cmd->CopyBufferRegion(slot.read.Get(), 0, out, 0, 4 + slot.prefix);
            awaiting = true;
        }
    }
    void compareRig(Model &model) {
        auto storage = buffer(poses->GetDesc().Width, D3D12_HEAP_TYPE_READBACK);
        animate();
        transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyResource(storage.Get(), poses.Get());
        submit();
        void *memory;
        check(storage->Map(0, nullptr, &memory));
        float basis = 0, pos = 0, worst = 0, when = 0;
        const char *label = "-";
        auto &bones = model.skeleton->getBones();
        for (uint i = 0; i < frame.count; i++) {
            if (model.playlist) {
                auto f = frame;
                f.elapsed = model.sampleTimes[i];
                f.count = 1;
                model.reference(f, 0);
            } else
                model.apply(model.sampleTimes[i]);
            for (uint j = 0; j < frame.bones; j++) {
                auto b = bones[j];
                auto w = static_cast<const World *>(memory)[i * frame.bones + j];
                auto diff = [](float x, float y) { return std::isfinite(x - y) ? std::abs(x - y) : INFINITY; };
                float e = std::max(
                    {diff(w.a, b->getA()), diff(w.b, b->getB()), diff(w.c, b->getC()), diff(w.d, b->getD())});
                float p = std::max(diff(w.x, b->getWorldX()), diff(w.y, b->getWorldY()));
                if (e >= .0005f && i < 3)
                    printf("Mismatch %s %.7f cpu %.9g %.9g %.9g %.9g gpu %.9g %.9g %.9g %.9g\n",
                           b->getData().getName().buffer(), model.sampleTimes[i], b->getA(), b->getC(), b->getB(),
                           b->getD(), w.a, w.c, w.b, w.d);
                if (std::max(e, p / 100) > worst) {
                    worst = std::max(e, p / 100);
                    when = model.sampleTimes[i];
                    label = b->getData().getName().buffer();
                }
                basis = std::max(basis, e);
                pos = std::max(pos, p);
            }
        }
        storage->Unmap(0, nullptr);
        bool pass = basis < 0.0005f && pos < 0.05f;
        printf("%s %s/%s samples=%u bones=%u/%u basis=%.8f position=%.8f worst=%s time=%.7f\n",
               pass ? "PASS" : "FAIL", model.name.c_str(), model.clip.c_str(), frame.count, frame.bones,
               frame.bones, basis, pos, label, when);
        require(pass, "Constraint mismatch");
    }
    float lastTime = -1;
    void render(float seconds, uint q) {
        frame.delta = lastTime < 0 || seconds < lastTime ? -1.f : seconds - lastTime;
        lastTime = seconds;
        frame.elapsed = std::max(0.f, seconds);
        frame.cycles = seconds < 0 ? seconds : (frame.duration > 0 ? seconds / frame.duration : 0);
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q);
        animate();
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q + 1);
        if (listening && lowLatency)
            submitAnimation();
        ID3D12DescriptorHeap *heaps[] = {srv.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetPipelineState(draw.Get());
        cmd->SetGraphicsRoot32BitConstants(0, frameWords, &frame, 0);
        cmd->SetGraphicsRootShaderResourceView(2, keys->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(8, weights->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(3, vertices->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(4, poses->GetGPUVirtualAddress());
        cmd->SetGraphicsRootDescriptorTable(6, srv->GetGPUDescriptorHandleForHeapStart());
        D3D12_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
        D3D12_RECT rect{0, 0, LONG(width), LONG(height)};
        cmd->RSSetViewports(1, &vp);
        cmd->RSSetScissorRects(1, &rect);
        auto handle = rtv->GetCPUDescriptorHandleForHeapStart();
        float clear[] = {0.055f, 0.095f, 0.155f, 1};
        cmd->OMSetRenderTargets(1, &handle, FALSE, nullptr);
        cmd->ClearRenderTargetView(handle, clear, 0, nullptr);
        D3D12_INDEX_BUFFER_VIEW ib{indices->GetGPUVirtualAddress(), indexCount * 2, DXGI_FORMAT_R16_UINT};
        cmd->IASetIndexBuffer(&ib);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (frame.order.count)
            cmd->DrawInstanced(indexCount, frame.count, 0, 0);
        else
            cmd->DrawIndexedInstanced(indexCount, frame.count, 0, 0, 0);
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q + 2);
    }
    void validate(Model &m, const char *screenshot, bool sweep = false) {
        auto sizePoints = 64 * frame.vertexCount * sizeof(ProbePoint);
        auto points = buffer(sizePoints, D3D12_HEAP_TYPE_DEFAULT);
        auto readPoints = buffer(sizePoints, D3D12_HEAP_TYPE_READBACK);
        auto matrices = buffer(poses->GetDesc().Width, D3D12_HEAP_TYPE_READBACK);
        auto desc = target->GetDesc();
        UINT64 size;
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &dst.PlacedFootprint, nullptr, nullptr, &size);
        auto pixels = buffer(size, D3D12_HEAP_TYPE_READBACK);
        dst.pResource = pixels.Get();
        D3D12_TEXTURE_COPY_LOCATION src{target.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        std::vector<float> samples{0.f, .371f, 2.25f};
        if (sweep) {
            for (int i = 0; i <= 96; i++)
                samples.push_back(i / 20.f);
            for (float t : {.1333f, .2333f, .3f, .3667f, .4667f, .6667f, 2.f, 2.35f, 4.f, 4.35f})
                for (float dt : {-.00001f, 0.f, .00001f})
                    samples.push_back(t + dt);
        }
        if (!m.queue.empty()) {
            m.steps.clear();
            lastTime = -1;
            if (sweep) {
                samples.clear();
                for (int i = 0; i <= 300; i++)
                    samples.push_back(float(i) / 60 + (i % 3 == 1 ? .004f : i % 3 == 2 ? -.002f : 0.f));
            }
        }
        size_t automatic = samples.size();
        if (sweep && m.transitions()) {
            for (float start : {5.13f, 6.21f})
                for (float dt : {0.f, .01f, .175f, .34999f, .35f, .351f, .6f})
                    samples.push_back(start + dt);
        }
        for (size_t k = 0; k < samples.size(); k++) {
            float t = samples[k];
            if (k >= automatic && (k - automatic) % 7 == 0)
                frame.switchClip(t);
            if (sweep && aimIndex >= 0) {
                frame.aimAt(aimIndex, 400 + 260 * cosf(t * 3), 225 - 157.5f * sinf(t * 2), 800, 450);
                frame.camera = {1.4f, .1f, -.15f};
            }
            if (frame.mode == Queued)
                frame.reverse =
                    sweep && m.clip.starts_with("Manual:") && (k == 12 || k == 14 || k == 17 || k == 18);
            render(t, 0);
            if (!m.queue.empty())
                m.steps.push_back(std::max(0.f, frame.delta));
            transition(points.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                       D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            // The early animation submit resets the command list. Bind the
            // probe independently of compute state from the animation pass.
            cmd->SetComputeRootSignature(root.Get());
            cmd->SetComputeRoot32BitConstants(0, frameWords, &frame, 0);
            cmd->SetComputeRootShaderResourceView(1, defs->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(2, keys->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(7, commands->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(10, (pathData ? pathData : defs)->GetGPUVirtualAddress());
            cmd->SetPipelineState(probe.Get());
            cmd->SetComputeRootShaderResourceView(3, vertices->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(4, poses->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(8, weights->GetGPUVirtualAddress());
            cmd->SetComputeRootUnorderedAccessView(9, points->GetGPUVirtualAddress());
            cmd->Dispatch((frame.vertexCount + 63) / 64, std::min(64u, frame.count), 1);
            transition(points.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyResource(readPoints.Get(), points.Get());
            transition(points.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                       D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyResource(matrices.Get(), poses.Get());
            transition(poses.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, poseRead);
            submit();
            void *ptr;
            check(matrices->Map(0, nullptr, &ptr));
            void *xy;
            check(readPoints->Map(0, nullptr, &xy));
            try {
                m.validate(frame, static_cast<World *>(ptr), static_cast<ProbePoint *>(xy));
            } catch (...) {
                fprintf(stderr, "Mismatch at %.7fs\n", t);
                throw;
            }
            readPoints->Unmap(0, nullptr);
            matrices->Unmap(0, nullptr);
        }
        if (sweep)
            return;
        auto capture = [&](float time) {
            render(time, 0);
            transition(target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            transition(target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            submit();
            void *ptr;
            check(pixels->Map(0, nullptr, &ptr));
            return static_cast<const unsigned char *>(ptr);
        };
        uint stride = dst.PlacedFootprint.Footprint.RowPitch;
        {
            auto ptr = capture(2.25f);
            uint hits = 0;
            for (uint id = 0; id < frame.count; id++) {
                uint col = id % frame.columns, row = id / frame.columns;
                auto edge = [](uint i, uint size, uint n) { return (i * size + n / 2) / n; };
                bool found = false;
                for (uint y = edge(row, height, frame.rows); y < edge(row + 1, height, frame.rows) && !found;
                     ++y) {
                    for (uint x = edge(col, width, frame.columns); x < edge(col + 1, width, frame.columns); ++x) {
                        auto pixel = ptr + y * stride + x * 4;
                        if (abs(pixel[0] - 14) + abs(pixel[1] - 24) + abs(pixel[2] - 40) > 10) {
                            found = true;
                            break;
                        }
                    }
                }
                hits += found;
            }
            printf("Native grid foreground: %u/%u\n", hits, frame.count);
            if (screenshot)
                require(stbi_write_png(screenshot, width, height, 4, ptr, stride) != 0, "PNG write failed");
            pixels->Unmap(0, nullptr);
        }

        // Inspect dense grids in tiles so small features survive pixel sampling.
        float zoom = std::max(1.f, (m.followX >= 0     ? 40.f
                                    : m.clip == "walk" ? 12.f
                                                       : 22.f) /
                                       std::min(frame.cw, frame.ch));
        float cw = frame.cw * zoom, ch = frame.ch * zoom;
        uint cols = std::max(1u, uint(width / cw)), rows = std::max(1u, uint(height / ch));
        uint visible = 0;
        for (uint top = 0; top < frame.rows; top += rows) {
            for (uint left = 0; left < frame.columns; left += cols) {
                frame.camera = {zoom, zoom * (1 - 2.f * left / frame.columns) - 1,
                                1 - zoom * (1 - 2.f * top / frame.rows)};
                // The portal closes and the vine starts at zero scale. Check coverage at a visible phase.
                auto ptr = capture(m.queue.empty() && (m.clipSize || m.name == "vine-pro") ? -0.58f : 2.25f);
                for (uint y = 0; y < rows && top + y < frame.rows; ++y) {
                    for (uint x = 0; x < cols && left + x < frame.columns; ++x) {
                        if ((top + y) * frame.columns + left + x >= frame.count)
                            break;
                        bool found = false;
                        for (uint j = uint(y * ch); j < std::min(height, uint((y + 1) * ch)) && !found; ++j) {
                            auto line = ptr + j * stride;
                            for (uint i = uint(x * cw); i < std::min(width, uint((x + 1) * cw)); ++i)
                                if (line[i * 4] > 65) {
                                    found = true;
                                    break;
                                }
                        }
                        visible += found;
                    }
                }
                pixels->Unmap(0, nullptr);
            }
        }
        frame.camera = {};
        printf("Tile validation foreground: %u/%u\n", visible, frame.count);
        require(visible == frame.count, "Missing rendered cells");
    }

    void preview(uint seconds, const wchar_t *label = L"GPU walk", bool fromMenu = false) {
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        lastTime = -1;
        PreviewInput input{frame.camera};
        wc.lpfnWndProc = PreviewInput::handle;
        wc.lpszClassName = L"Spine38Preview";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        require(RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS,
                "Window registration failed");
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        float fit = fromMenu && work.right > work.left ? std::min({1.f, .92f * (work.right - work.left) / width,
                                                                   .88f * (work.bottom - work.top) / height})
                                                       : 1.f;
        RECT rect{0, 0, LONG(width * fit), LONG(height * fit)};
        DWORD style = WS_OVERLAPPEDWINDOW;
        AdjustWindowRect(&rect, style, FALSE);
        auto window =
            CreateWindowW(wc.lpszClassName, L"Spine 3.8 | GPU walk", style, CW_USEDEFAULT, CW_USEDEFAULT,
                          rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, &input);
        require(window != nullptr, "Window creation failed");
        DXGI_SWAP_CHAIN_DESC1 sc{};
        sc.Width = width;
        sc.Height = height;
        sc.Format = format;
        sc.SampleDesc.Count = 1;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount = 2;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        BOOL tearing = FALSE;
        const bool allowTearing = SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                                         &tearing, sizeof(tearing))) &&
                                  tearing;
        if (allowTearing)
            sc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        const UINT presentFlags = allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
        ComPtr<IDXGISwapChain1> base;
        check(factory->CreateSwapChainForHwnd(queue.Get(), window, &sc, nullptr, nullptr, &base));
        check(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER));
        ComPtr<IDXGISwapChain3> chain;
        check(base.As(&chain));
        Resource backs[2];
        for (uint i = 0; i < 2; i++)
            check(chain->GetBuffer(i, IID_PPV_ARGS(&backs[i])));
        auto updateTitle = [&](double fps) {
            wchar_t title[128];
            std::swprintf(title, 128, L"Spine 3.8 | %ls | %.1f FPS | %u | %u x %u%ls", label, fps, frame.count,
                          width, height, fromMenu ? L" | Esc 返回菜单" : L"");
            if (listening) {
                wchar_t suffix[64];
                std::swprintf(suffix, 64, L" | Events %llu", events.counts[5]);
                SetWindowTextW(window, (std::wstring(title) + suffix).c_str());
            } else
                SetWindowTextW(window, title);
        };
        updateTitle(0);
        ShowWindow(window, seconds ? SW_SHOWNOACTIVATE : SW_SHOW);
        printf("Spine preview: VSync off, tearing %s. Close the window to exit.\n",
               allowTearing ? "allowed" : "unsupported");
        auto start = Clock::now();
        auto sampleStart = start;
        uint presented = 0;
        uint frames = 0, occluded = 0;
        double elapsed = 0;
        while (true) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            elapsed = std::chrono::duration<double>(Clock::now() - start).count();
            if (!IsWindow(window) || (seconds && elapsed >= seconds))
                break;
            if (frame.mode == Queued)
                frame.reverse = input.switchRequested;
            else if (input.switchRequested)
                frame.switchClip(float(elapsed));
            input.switchRequested = false;
            if (aimIndex >= 0) {
                POINT cursor{};
                RECT client{};
                if (GetCursorPos(&cursor) && ScreenToClient(window, &cursor) && GetClientRect(window, &client) &&
                    client.right && client.bottom) {
                    frame.aimAt(aimIndex, float(cursor.x), float(cursor.y), float(client.right),
                                float(client.bottom));
                }
            }
            render(float(elapsed), 0);
            auto back = backs[chain->GetCurrentBackBufferIndex()].Get();
            transition(target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            transition(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyResource(back, target.Get());
            transition(back, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
            transition(target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            submit(asynchronous);
            auto hr = chain->Present(0, presentFlags);
            check(hr);
            if (!seconds && hr == DXGI_STATUS_OCCLUDED)
                Sleep(50);
            occluded += hr == DXGI_STATUS_OCCLUDED;
            ++frames;
            presented += hr == S_OK;
            auto now = Clock::now();
            double interval = std::chrono::duration<double>(now - sampleStart).count();
            if (interval >= 0.5) {
                updateTitle(presented / interval);
                sampleStart = now;
                presented = 0;
            }
        }
        clearEvents();
        printf("preview: %u Present calls in %.3f s, %.1f/s, %u occluded\n", frames, elapsed,
               frames / std::max(elapsed, 1e-6), occluded);
        if (IsWindow(window))
            DestroyWindow(window);
    }

    HANDLE paceTimer = nullptr;
    bool profileMemory = false;
    void reportMemory(const char *stage) {
        if (!profileMemory || !listening)
            return;
        UINT64 gpuBytes = 0, readBytes = 0, allocation = 0;
        auto add = [&](Resource &r, UINT64 &sum) {
            if (!r)
                return;
            auto desc = r->GetDesc();
            sum += desc.Width;
            allocation += device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
        };
        for (auto &slot : ring) {
            if (!dynamicOutput && (fixedCapacity || &slot < ring + 2))
                add(slot.output, gpuBytes);
            add(slot.read, readBytes);
        }
        if (dynamicOutput)
            for (auto &o : outputs)
                add(o.buffer, gpuBytes);
        printf("output %s grows=%u shrinks=%u spillFrames=%u spillBytes=%llu peakAllocation=%llu\n", stage,
               outGrows, outShrinks, spills, spillBytes, peakOutput);
        printf("capacity %s grows=%u shrinks=%u peakRead=%llu\n", stage, grows, shrinks, peakRead);
        DXGI_QUERY_VIDEO_MEMORY_INFO local{}, shared{};
        check(memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local));
        check(memoryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared));
        PROCESS_MEMORY_COUNTERS_EX p{};
        require(K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&p),
                                        sizeof(p)) != 0,
                "Process memory query failed");
        printf("memory %s gpu=%llu read=%llu allocation=%llu scratch=%zu local=%llu shared=%llu private=%zu "
               "working=%zu\n",
               stage, gpuBytes, readBytes, allocation,
               (records.capacity() + scratch.capacity()) * sizeof(uint64_t), local.CurrentUsage,
               shared.CurrentUsage, p.PrivateUsage, p.WorkingSetSize);
    }
    struct Result {
        double animation, draw, total, fps;
    };
    Result benchmark(uint rounds, uint batch, bool paced = false) {
        require(!listening || batch == 1, "Event callbacks require one animation frame per submit");
        if (paced && !paceTimer) {
            paceTimer =
                CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
            require(paceTimer != nullptr, "Unable to create pacing timer");
        }
        lastTime = -1;
        measureLatency = false;
        const uint warmup = 96 / batch;
        printf("Animation frames per batch: %u\n", batch);
        std::vector<double> anim, raster, total, frameWall;
        Clock::time_point start;
        uint startGrows = 0, startShrinks = 0;
        UINT64 startCopies = 0;
        auto cpuTime = []() {
            FILETIME created, exited, kernel, user;
            require(GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user) != 0,
                    "CPU time failed");
            auto ticks = [](FILETIME t) { return (UINT64(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
            return ticks(kernel) + ticks(user);
        };
        UINT64 startCPU = 0, startCycles = 0;
        for (uint r = 0; r < rounds + warmup; r++) {
            if (r == warmup) {
                flush();
                std::fill(std::begin(events.counts), std::end(events.counts), 0);
                events.dispatchSeconds = 0;
                transferBytes = extraBytes = inlineBatches = blocks = 0;
                waitMs = 0;
                startCopies = copyTicket;
                startGrows = grows;
                startShrinks = shrinks;
                peakRead = liveRead;
                peakOutput = outputUsage();
                outGrows = outShrinks = spills = 0;
                spillBytes = 0;
                measureLatency = profileMemory && listening;
                firstListener.clear();
                lastListener.clear();
                frameLag.clear();
                if (measureLatency) {
                    firstListener.reserve(rounds);
                    lastListener.reserve(rounds);
                    frameLag.reserve(rounds);
                }
                startCPU = cpuTime();
                require(QueryProcessCycleTime(GetCurrentProcess(), &startCycles) != 0, "CPU cycle query failed");
                start = Clock::now();
            }
            if (paced && r > warmup) {
                auto deadline = start + std::chrono::nanoseconds(uint64_t(r - warmup) * 1000000000 / 60);
                auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now()).count();
                if (left > 0) {
                    LARGE_INTEGER due{};
                    due.QuadPart = -std::max<long long>(1, left / 100);
                    require(SetWaitableTimer(paceTimer, &due, 0, nullptr, nullptr, FALSE) &&
                                WaitForSingleObject(paceTimer, 1000) == WAIT_OBJECT_0,
                            "Frame pacing failed");
                }
            }
            auto beginFrame = Clock::now();
            for (uint i = 0; i < batch; i++)
                render(float(r * batch + i) / 60, 3 * i);
            cmd->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 3 * batch,
                                  ring[current].timestamps.Get(), 0);
            submit(asynchronous, [&, r](Slot &slot) {
                if (r < warmup)
                    return;
                void *ptr;
                check(slot.timestamps->Map(0, nullptr, &ptr));
                auto t = static_cast<const UINT64 *>(ptr);
                for (uint i = 0; i < batch * 3; i += 3) {
                    double copyMs =
                        slot.records && !slot.dma ? (t[3 * maxBatch + 1] - t[3 * maxBatch]) * 1000.0 / hz : 0;
                    // Split-mode payload timestamps are inside the overall frame interval.
                    double extra = listening && lowLatency ? 0 : copyMs;
                    anim.push_back((t[i + 1] - t[i]) * 1000.0 / hz + copyMs);
                    raster.push_back((t[i + 2] - t[i + 1]) * 1000.0 / hz + extra - copyMs);
                    total.push_back((t[i + 2] - t[i]) * 1000.0 / hz + extra);
                }
                slot.timestamps->Unmap(0, nullptr);
            });
            if (r < warmup)
                continue;
            frameWall.push_back(std::chrono::duration<double, std::milli>(Clock::now() - beginFrame).count() /
                                batch);
        }
        flush();
        require(total.size() == rounds * batch, "Lost timestamp frame");
        double wall = std::chrono::duration<double>(Clock::now() - start).count();
        UINT64 cycles = 0;
        require(QueryProcessCycleTime(GetCurrentProcess(), &cycles) != 0, "CPU cycle query failed");
        double cpuMs = double(cpuTime() - startCPU) / 10000;
        auto cores = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        printf("cpu msPerFrame=%.6f corePct=%.5f machinePct=%.5f cyclesPerFrame=%.0f processors=%u blocks=%llu "
               "eventWaitMs=%.6f\n",
               cpuMs / total.size(), cpuMs / (wall * 10), cpuMs / (wall * 10 * cores),
               double(cycles - startCycles) / total.size(), cores, blocks, waitMs / total.size());
        printf("offscreen: 96 warmup, %zu timed frames, %.3f seconds, %.1f fps\n", total.size(), wall,
               total.size() / wall);
        auto stats = [](const char *name, std::vector<double> &values) {
            std::sort(values.begin(), values.end());
            double mean = std::accumulate(values.begin(), values.end(), 0.) / values.size();
            printf("%s ms: mean %.4f median %.4f p95 %.4f p99 %.4f\n", name, mean, values[values.size() / 2],
                   values[values.size() * 95 / 100], values[values.size() * 99 / 100]);
            return mean;
        };
        Result result{stats("animation", anim), stats("draw", raster), stats("GPU total", total),
                      total.size() / wall};
        stats("submission per frame", frameWall);
        if (measureLatency && !frameLag.empty()) {
            auto report = [](const char *label, auto &v) {
                std::sort(v.begin(), v.end());
                printf("latency %s mean=%.6f median=%.6f p95=%.6f p99=%.6f max=%.6f samples=%zu\n", label,
                       std::accumulate(v.begin(), v.end(), 0.) / v.size(), double(v[v.size() / 2]),
                       double(v[v.size() * 95 / 100]), double(v[v.size() * 99 / 100]), double(v.back()), v.size());
            };
            printf("Copy queue payloads: %llu\n", copyTicket - startCopies);
            if (independent && lowLatency)
                require(copyTicket - startCopies + inlineBatches == frameLag.size() && frameLag.back() == 0,
                        "Missing same-frame copy");
            report("frames", frameLag);
            report("first_ms", firstListener);
            report("last_ms", lastListener);
            printf("callback batches over 16.67 ms: %zu of %zu\n",
                   size_t(std::count_if(lastListener.begin(), lastListener.end(),
                                        [](double v) { return v > 1000. / 60; })),
                   lastListener.size());
        }
        measureLatency = false;
        printf("Readback useful=%llu extra=%llu bytesPerFrame=%.3f inline=%llu\n", transferBytes, extraBytes,
               double(transferBytes + extraBytes) / total.size(), inlineBatches);
        printf("event timing enabled=%d gpu=%.6f wall=%.6f dispatch=%.6f keyed=%llu complete=%llu\n",
               int(listening), result.total, wall * 1000 / total.size(),
               events.dispatchSeconds * 1000 / total.size(), events.counts[5], events.counts[3]);
        if (listening) {
            uint64_t encoded = 0;
            for (auto n : events.counts)
                encoded += n;
            encoded -= events.counts[spine::EventType_End];
            require(transferBytes == 4 * total.size() + encoded * recordBytes, "Unexpected sparse readback size");
        }
        if (profileMemory && listening)
            printf("timed capacity grows=%u shrinks=%u peak=%llu\n", grows - startGrows, shrinks - startShrinks,
                   peakRead);
        reportMemory("steady");
        clearEvents();
        reportMemory("clear");
        return result;
    }
};

#include "menu.h"

int checkConstraints(bool pathOnly = false) {
    const auto &tests = packedClips();
    int failed = 0;
    int tested = 0;
    for (auto test : tests) {
        if (pathOnly && test.fixture != 2 && test.fixture < 4)
            continue;
        tested++;
        try {
            Model model(test.model, false, test.name, true, test.fixture);
            Gpu gpu(model, uint(model.sampleTimes.size()), 128, 128);
            if (pathOnly)
                require(!model.paths.empty(), "Missing active path");
            gpu.compareRig(model);
        } catch (const std::exception &e) {
            fprintf(stderr, "ERROR %s/%s: %s\n", test.model, test.name, e.what());
            ++failed;
        }
    }
    printf("Constraint comparisons: %d tests, %d failed\n", tested, failed);
    return failed ? 1 : 0;
}

int checkStates(bool queued = false) {
    int failed = 0;
    auto run = [&](const char *model, const char *label) {
        try {
            if (std::string_view(model) == "path-cases") {
                Model m(model, false, label, true, 7);
                Gpu gpu(m, uint(m.sampleTimes.size()), 128, 128);
                gpu.compareRig(m);
                return;
            }
            Model m(model, false, label);
            Gpu gpu(m, 1, 320, 180);
            if (m.clip.starts_with("Events:"))
                gpu.enableEvents(m);
            gpu.validate(m, nullptr, true);
            printf("PASS %s/%s %d samples\n", model, label, queued ? 301 : m.transitions() ? 144 : 130);
        } catch (const std::exception &e) {
            fprintf(stderr, "FAIL %s/%s: %s\n", model, label, e.what());
            ++failed;
        }
    };
    if (queued) {
        for (auto &d : queueDemos)
            run(d.model, d.label);
        printf("Queue tests: %zu cases, %d failed\n", std::size(queueDemos), failed);
        return failed ? 1 : 0;
    }
    for (auto &p : playlists)
        run(p.model, p.label);
    run("spineboy-pro", "aim");
    printf("State tests: %zu cases, %d failed\n", std::size(playlists) + 1, failed);
    return failed ? 1 : 0;
}

// Replay each distinct speed with the official listener, then expand the
// reference in instance order across workgroups and both radix passes.
void checkCrowdEvents(uint population) {
    const uint frames = population >= 50000 ? 2144 : 121;
    ReferenceEvents cpu;
    Model m("spineboy-ess", false, population >= 10000 ? "queue=run" : "queue=run/run");
    m.referenceEvents = &cpu;
    std::vector<std::vector<Notification>> groups(41 * (frames + 1));
    for (uint g = 0; g < 41; ++g) {
        m.startReference();
        for (uint i = 0; i <= frames; ++i) {
            if (i == frames)
                m.cpuState->clearTracks();
            else {
                m.skeleton->setToSetupPose();
                float dt = i ? i / 60.f - (i - 1) / 60.f : 0.f;
                m.cpuState->update(dt * (.8f + g * .01f));
                m.cpuState->apply(*m.skeleton);
            }
            groups[i * 41 + g].swap(cpu.log);
        }
    }
    uint64_t bytes = 4 * (frames + 1);
    Gpu gpu(m, population, 320, 180);
    gpu.enableEvents(m);
    std::vector<Notification> got;
    gpu.events.state = [&](const Notification &n) { got.push_back(n); };
    auto compare = [&](uint i) {
        size_t pos = 0;
        for (uint id = 0; id < population; ++id)
            for (auto n : groups[i * 41 + id % 41]) {
                n.instance = id;
                if (pos >= got.size() || !(n == got[pos])) {
                    printf("Mismatch population=%u frame=%u instance=%u index=%zu\n", population, i, id, pos);
                    throw std::runtime_error("Sparse crowd event order mismatch");
                }
                ++pos;
                if (n.type != spine::EventType_Dispose)
                    bytes += 4;
            }
        require(pos == got.size(), "Unexpected crowd callbacks");
        got.clear();
    };
    for (uint i = 0; i < frames; ++i) {
        gpu.frame.elapsed = i / 60.f;
        gpu.frame.delta = i ? gpu.frame.elapsed - gpu.lastTime : -1.f;
        gpu.lastTime = gpu.frame.elapsed;
        gpu.animate();
        gpu.submitAnimation();
        gpu.submit(true);
        compare(i);
    }
    gpu.clearEvents();
    compare(frames);
    require(gpu.transferBytes == bytes, "Sparse crowd byte count mismatch");
    if (population == 10000)
        require(gpu.grows && gpu.shrinks && gpu.liveRead == Gpu::depth * Gpu::page,
                "Capped readback did not shrink");
    if (population == 5003) {
        require(gpu.grows && gpu.shrinks, "Burst did not exercise readback resizing");
        auto prior = gpu.grows;
        gpu.frame.delta = -1;
        gpu.frame.elapsed = gpu.lastTime = 0;
        gpu.animate();
        gpu.submit();
        compare(0);
        require(gpu.grows > prior, "Missing second burst growth");
        gpu.clearEvents();
        compare(frames);
        printf("Burst test: grows=%u shrinks=%u peakRead=%llu\n", gpu.grows, gpu.shrinks, gpu.peakRead);
    }
    printf("PASS spineboy-ess %zu run tracks, %u instances, %u frames plus clear, %llu bytes\n", m.queue.size(),
           population, frames, bytes);
}

// Use an odd population so the second spill half starts mid-World.
// Compare each in-flight burst to a fresh official CPU track at time zero.
void checkOutputBursts(bool wide) {
    constexpr uint population = 20003;
    ReferenceEvents cpu;
    Model m("spineboy-ess", false, "queue=run");
    m.referenceEvents = &cpu;
    m.startReference();
    m.cpuState->update(0);
    m.cpuState->apply(*m.skeleton);
    auto reset = std::move(cpu.log);
    cpu.log.clear();
    m.cpuState->clearTracks();
    auto clear = std::move(cpu.log);
    require(reset.size() == 2 && clear.size() == 2, "Unexpected burst reference");
    Gpu gpu(m, population, 320, 180);
    gpu.enableEvents(m, wide);
    std::vector<Notification> got;
    gpu.events.state = [&](const Notification &n) { got.push_back(n); };
    uint completed = 0;
    UINT64 expectedBytes = 0;
    auto step = [&](int delta) {
        gpu.frame.delta = float(delta);
        gpu.animate();
        expectedBytes += 4 + UINT64(population) * gpu.recordBytes * (delta == -1 ? 2 : delta == -2 ? 1 : 0);
        gpu.submitAnimation();
        gpu.submit(true);
        auto index = completed++;
        if (!delta)
            require(got.empty(), "Unexpected quiet frame event");
        else {
            auto &ref = delta == -1 ? reset : clear;
            require(got.size() == population * ref.size(), "Lost burst callbacks");
            size_t pos = 0;
            for (uint id = 0; id < population; ++id)
                for (auto n : ref) {
                    n.instance = id;
                    const auto &actual = got[pos++];
                    if (!(n == actual)) {
                        printf("Frame %u record %zu expected instance %u type %d got instance %u type %d\n", index,
                               pos - 1, id, int(n.type), actual.instance, int(actual.type));
                        throw std::runtime_error("Burst payload mismatch");
                    }
                }
        }
        got.clear();
    };
    for (int cycle = 0; cycle < 2; ++cycle) {
        uint before = gpu.spills;
        for (int i = 0; i < 8; ++i)
            step(!wide && i % 2 ? -2 : -1);
        step(-1);
        for (int i = 0; i < 48; ++i)
            step(0);
        gpu.flush();
        require(gpu.spills >= before + 2, "Both frame parities must spill");
        for (auto &o : gpu.outputs)
            require(o.buffer->GetDesc().Width == gpu.minOutput, "GPU output failed to shrink");
    }
    step(-2);
    gpu.flush();
    require(completed == 115 && gpu.outGrows >= 4 && gpu.outShrinks >= 4, "Incomplete GPU output resize cycle");
    printf("PASS output bursts %u bytes/record frames=%u spills=%u grows=%u shrinks=%u peak=%llu bytes\n",
           gpu.recordBytes, completed, gpu.spills, gpu.outGrows, gpu.outShrinks, gpu.peakOutput);
}

int checkEvents() {
    struct Case {
        const char *model;
        std::string spec;
        bool force32 = false;
    };
    std::vector<Case> cases = {
        {"spineboy-ess", "run"},
        {"spineboy-pro", "walk"},
        {"spineboy-pro", "run"},
        {"spineboy-pro", "jump:0:0:1:once"},
        {"alien-pro", "death"},
        {"spineboy-ess", "run,idle:.25:.6"},
        {"spineboy-ess", "run::::::1,idle:.25:.6"},
        {"spineboy-pro", "walk,run:.45:.35,jump:.12:.5:1:set,walk:.13:.4:1:set"},
        {"spineboy-ess", "walk//run:.2:0:.35:add"},
        {"spineboy-pro", "walk/aim"},
        {"spineboy-ess", "run,jump:.5:0,idle:8:.2"},
        {"spineboy-ess", "run,walk:1:.2,hit:2:.4"},
        {"spineboy-ess", "walk,run:.25:.3/run,idle:.25:.35:1:set"},
        {"spineboy-pro", "walk,run:.1:.6,jump:.05:.5:1:set,idle:2:.3"},
        {"spineboy-ess", "run:0:0:1:once:0"},
        {"spineboy-pro", "run:0:0:1::2/idle,walk:.2:.4"},
        {"spineboy-ess", "run::::::.5,walk:.25:.4"},
        {"spineboy-ess", "run", true},
    };
    for (int tracks : {12, 46}) {
        std::string spec = "run";
        for (int i = 1; i < tracks; ++i)
            spec += tracks == 46 && i % 2 ? "/idle" : "/run";
        cases.push_back({"spineboy-ess", spec});
    }
    int failed = 0;
    for (auto &test : cases)
        try {
            ReferenceEvents cpu;
            bool alien = std::string_view(test.model) == "alien-pro";
            Model m(test.model, false, std::string("queue=") + test.spec, alien, alien ? 0 : -1);
            m.referenceEvents = &cpu;
            Gpu gpu(m, 1, 320, 180);
            gpu.enableEvents(m, test.force32);
            std::vector<Notification> got, local;
            for (auto &fn : gpu.events.entries)
                fn = [&](const Notification &n) { local.push_back(n); };
            gpu.events.state = [&](const Notification &n) {
                require(local.size() == got.size() + 1 && local.back() == n, "Listener order mismatch");
                got.push_back(n);
            };
            auto compare = [&](int frame) {
                if (got != cpu.log) {
                    printf("Mismatch frame=%d", frame);
                    for (auto list : {&cpu.log, &got}) {
                        printf(" |");
                        for (auto &v : *list)
                            printf(" %u/%d@%.5f", v.entry, int(v.type), v.event ? v.event->getTime() : -1.f);
                    }
                    printf("\n");
                    throw std::runtime_error("Event sequence mismatch");
                }
                got.clear();
                local.clear();
                cpu.log.clear();
            };
            for (auto &slot : gpu.ring)
                slot.matrices = gpu.buffer(gpu.poses->GetDesc().Width, D3D12_HEAP_TYPE_READBACK);
            int completed = 0;
            int frames = std::string_view(test.spec).ends_with("hit:2:.4") ? 12 : 301;
            if (std::string_view(test.spec).ends_with("idle:2:.3"))
                frames = 14;
            for (int i = 0; i < frames; i++) {
                auto &f = gpu.frame;
                float time = i / 60.f;
                if (i == 1)
                    time = 0;
                if (i == 26)
                    time = .4333f;
                if (i == 22)
                    time = .3667f;
                if (i == 68)
                    time = 1.1333f;
                f.delta = i ? time - f.elapsed : -1;
                f.elapsed = time;
                gpu.lastTime = time;
                gpu.animate();
                gpu.submitAnimation();
                gpu.transition(gpu.poses.Get(), Gpu::poseRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
                gpu.cmd->CopyResource(gpu.ring[gpu.current].matrices.Get(), gpu.poses.Get());
                gpu.transition(gpu.poses.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, Gpu::poseRead);
                gpu.submit(false, [&, f, i](Gpu::Slot &slot) {
                    require(completed++ == i, "Frame order mismatch");
                    m.steps.push_back(std::max(0.f, f.delta));
                    auto &matrices = slot.matrices;
                    void *memory;
                    check(matrices->Map(0, nullptr, &memory));
                    auto worlds = static_cast<World *>(memory);
                    m.queueReference(f, 0, worlds);
                    for (uint b = 0; b < f.bones; ++b) {
                        auto bone = m.skeleton->getBones()[b];
                        auto &v = worlds[b];
                        require(fabsf(v.a - bone->getA()) < .0005f && fabsf(v.b - bone->getB()) < .0005f &&
                                    fabsf(v.c - bone->getC()) < .0005f && fabsf(v.d - bone->getD()) < .0005f &&
                                    fabsf(v.x - bone->getWorldX()) < .05f && fabsf(v.y - bone->getWorldY()) < .05f,
                                "Event pose mismatch");
                    }
                    matrices->Unmap(0, nullptr);
                    compare(i);
                });
            }
            gpu.flush();
            require(completed == frames, "Missing frame on drain");
            m.cpuState->clearTracks();
            gpu.clearEvents();
            compare(frames);
            auto c = gpu.events.counts;
            printf(
                "PASS %s/%s frames=%d start=%llu interrupt=%llu end=%llu complete=%llu dispose=%llu event=%llu\n",
                test.model, test.spec.c_str(), frames, c[0], c[1], c[2], c[3], c[4], c[5]);
        } catch (const std::exception &e) {
            fprintf(stderr, "FAIL %s/%s %s\n", test.model, test.spec.c_str(), e.what());
            ++failed;
        }
    checkCrowdEvents(1025);
    checkCrowdEvents(5003);
    // A capped allocation can be smaller than two whole pages.
    checkCrowdEvents(10000);
    checkCrowdEvents(50000);
    checkCrowdEvents(100000);
    checkOutputBursts(false);
    checkOutputBursts(true);
    printf("Event tests: %zu cases, %d failed\n", std::size(cases) + 7, failed);
    return failed ? 1 : 0;
}

int eventBench(bool asynchronous, bool fixed = false, bool adaptive = true, bool immediate = true,
               bool paced = false, bool paired = false, bool cpuComparison = false) {
    Model m("spineboy-ess", false, "queue=run");
    // Spineboy ESS run at 41 speeds, 96 warmup frames and 512 timed frames.
    struct Expected {
        uint n, keyed, complete;
    };
    printf("Readback mode: %s, GPU output: %s\n", asynchronous ? "asynchronous" : "synchronous",
           fixed      ? "four fixed"
           : adaptive ? "adaptive"
                      : "two fixed");
    for (auto [n, keyed, complete] :
         {Expected{10000, 213154, 107310}, Expected{50000, 1065810, 536569}, Expected{100000, 2131703, 1073169}}) {
        Gpu gpu(m, n, 1920, 1080);
        gpu.validate(m, nullptr);
        gpu.enableEvents(m, false, fixed, adaptive);
        gpu.asynchronous = asynchronous;
        gpu.lowLatency = immediate && asynchronous;
        gpu.profileMemory = true;
        gpu.reportMemory("init");
        uint64_t hash = 0;
        gpu.events.state = [&](const Notification &n) {
            hash += n.instance + 1 + uint(n.type) + (n.event ? n.event->getIntValue() : 0);
        };
        auto selectPolicy = [&](uint mode) {
            gpu.listening = mode != 0;
            gpu.lowLatency = mode >= 2;
            gpu.independent = mode >= 3;
            gpu.coalesce = mode == 4;
        };
        if (paired || paced) {
            std::vector<uint> modes =
                cpuComparison ? std::vector<uint>{0, 3, 4} : std::vector<uint>{0, 1, 2, 3, 4};
            if (paced)
                modes.erase(modes.begin());
            for (auto mode : modes) {
                selectPolicy(mode);
                gpu.benchmark(128, 1);
            }
            uint frames = paced ? (cpuComparison ? 360 : 180) : (cpuComparison ? 2048 : 512);
            uint repeats = paced ? (cpuComparison ? 2 : 1) : 3;
            for (uint round = 0; round < repeats; ++round) {
                uint64_t reference = 0, expectedKeys = 0, expectedCompletions = 0, expectedBytes = 0;
                for (uint j = 0; j < modes.size(); ++j) {
                    auto mode = modes[(round + j) % modes.size()];
                    selectPolicy(mode);
                    hash = 0;
                    printf("Latency comparison instances=%u round=%u mode=%u\n", n, round, mode);
                    gpu.benchmark(frames, 1, paced);
                    if (mode == 4)
                        require(gpu.inlineBatches > 0, "Prefix delivery inactive");
                    if (!mode)
                        continue;
                    auto keys = gpu.events.counts[5], completions = gpu.events.counts[3];
                    if (frames == 512)
                        require(keys == keyed && completions == complete, "Paired count mismatch");
                    if (reference &&
                        !(hash == reference && keys == expectedKeys && completions == expectedCompletions)) {
                        printf("Paired mismatch n=%u mode=%u hash=%llu/%llu keys=%llu/%llu complete=%llu/%llu\n",
                               n, mode, hash, reference, keys, expectedKeys, completions, expectedCompletions);
                        throw std::runtime_error("Paired callback mismatch");
                    }
                    require(keys && completions && hash, "Missing benchmark events");
                    reference = hash;
                    expectedKeys = keys;
                    expectedCompletions = completions;
                    expectedBytes = gpu.transferBytes;
                    printf("Paired checksum %llu\n", hash);
                }
            }
            continue;
        }
        printf("Callback policy: %s\n", gpu.lowLatency ? "same frame, combined readback"
                                        : asynchronous ? "deferred"
                                                       : "synchronous");
        // Exercise both pipeline variants before collecting paired measurements.
        for (bool on : {false, true}) {
            gpu.listening = on;
            gpu.benchmark(128, 1);
        }
        printf("Paired runs %u\n", n);
        for (bool on : {false, true, true, false, false, true}) {
            gpu.listening = on;
            gpu.benchmark(512, 1);
            if (on)
                require(gpu.events.counts[5] == keyed && gpu.events.counts[3] == complete,
                        "Crowd event count mismatch");
        }
        printf("Callback checksum %llu\n", hash);
    }
    return 0;
}

int main(int argc, char **argv) try {
    setvbuf(stdout, nullptr, _IONBF, 0);
    wchar_t expected[256]{}, actual[256]{};
    if (GetEnvironmentVariableW(L"XX11_SILENT_DESKTOP", expected, 256)) {
        DWORD bytes = 0;
        require(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, actual, sizeof actual,
                                          &bytes) &&
                    wcscmp(expected, actual) == 0,
                "Silent desktop mismatch");
        printf("Private desktop verified: %ls\n", actual);
    }
    spine::DefaultSpineExtension extension;
    spine::SpineExtension::setInstance(&extension);
    if (argc == 2 && std::string_view(argv[1]) == "--event-burst-check") {
        checkOutputBursts(true);
        checkOutputBursts(false);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--event-check")
        return checkEvents();
    if (argc == 2 && std::string_view(argv[1]) == "--event-bench")
        return eventBench(true);
    if (argc == 2 && std::string_view(argv[1]) == "--event-bench-deferred")
        return eventBench(true, false, true, false);
    if (argc == 2 && std::string_view(argv[1]) == "--event-latency")
        return eventBench(true, false, true, true, false, true);
    if (argc == 2 && std::string_view(argv[1]) == "--event-latency-60")
        return eventBench(true, false, true, true, true);
    if (argc == 2 && std::string_view(argv[1]) == "--event-cpu")
        return eventBench(true, false, true, true, false, true, true);
    if (argc == 2 && std::string_view(argv[1]) == "--event-cpu-60")
        return eventBench(true, false, true, true, true, false, true);
    if (argc == 2 && std::string_view(argv[1]) == "--event-bench-fixed")
        return eventBench(true, true);
    if (argc == 2 && std::string_view(argv[1]) == "--event-bench-fixed-output")
        return eventBench(true, false, false);
    if (argc == 2 && std::string_view(argv[1]) == "--event-bench-sync")
        return eventBench(false);
    if (argc == 2 && std::string_view(argv[1]) == "--queue-check")
        return checkStates(true);
    if (argc == 2 && std::string_view(argv[1]) == "--p2-check")
        return checkStates();
    if (argc == 2 && std::string_view(argv[1]) == "--p1-check")
        return checkConstraints();
    if (argc == 2 && std::string_view(argv[1]) == "--p3-check")
        return checkConstraints(true);
    if (argc == 2 && std::string_view(argv[1]) == "--menu-all")
        return Menu{}.run(true, true);
    if (argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--menu-smoke"))
        return Menu{}.run(argc == 2);
    uint count = 100000, w = 1920, h = 1080, rounds = 32, preview = 0, batch = maxBatch;
    std::string selected = "spineboy-ess", clip = "walk";
    const char *png = nullptr;
    bool listen = false;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--events") {
            listen = true;
            continue;
        }
        require(i + 1 < argc, "Missing argument");
        const char *v = argv[++i];
        if (arg == "--count")
            count = std::stoul(v);
        else if (arg == "--queue")
            clip = std::string("queue=") + v;
        else if (arg == "--animation")
            clip = v;
        else if (arg == "--model")
            selected = v;
        else if (arg == "--width")
            w = std::stoul(v);
        else if (arg == "--height")
            h = std::stoul(v);
        else if (arg == "--batches")
            rounds = std::stoul(v);
        else if (arg == "--batch-size")
            batch = std::stoul(v);
        else if (arg == "--preview-seconds")
            preview = std::stoul(v);
        else if (arg == "--png")
            png = v;
        else
            throw std::runtime_error("Unknown option");
    }
    require(count && count <= 100000 && w >= 64 && h >= 64 && w <= 8192 && h <= 8192 && rounds && rounds <= 10000,
            "Arguments out of range");
    require(batch == 1 || batch == maxBatch, "Use batch size 1 or 32");
    if (selected == "stretchyman-pro" && clip == "walk")
        clip = "sneak";
    if (selected == "vine-pro" && clip == "walk")
        clip = "grow";
    if (selected == "tank-pro" && clip == "walk")
        clip = "drive";
    bool aim = selected == "spineboy-aim";
    if (aim)
        require(clip == "walk" || clip == "walk + aim" || clip == "walk + aim + shoot", "Unknown aim playlist");
    if (aim)
        selected = "spineboy-pro";
    require(selected == "spineboy-ess" || selected == "spineboy-pro" || selected == "raptor-pro" ||
                selected == "stretchyman-pro" || selected == "vine-pro" || selected == "tank-pro" ||
                selected == "mix-and-match-pro",
            "Unknown model");
    listen = listen || clip.starts_with("Events:");
    if (listen && !clip.starts_with("queue=")) {
        bool preset = false;
        for (auto &d : queueDemos)
            if (selected == d.model && clip == d.label)
                preset = true;
        if (!preset)
            clip = "queue=" + clip;
    }
    Model model(selected, aim, clip);
    Gpu gpu(model, count, w, h);
    gpu.validate(model, png);
    if (listen) {
        gpu.enableEvents(model);
        batch = 1;
        gpu.events.state = [](const Notification &n) {
            if (n.instance)
                return;
            const char *names[] = {"start", "interrupt", "end", "complete", "dispose", "event"};
            printf("callback instance=%u track=%u entry=%u clip=%s %s", n.instance, n.track, n.entry,
                   n.animation->getName().buffer(), names[n.type]);
            if (auto e = n.event)
                printf(" %s time=%.5f int=%d float=%g string=%s", e->getData().getName().buffer(), e->getTime(),
                       e->getIntValue(), e->getFloatValue(),
                       e->getStringValue().buffer() ? e->getStringValue().buffer() : "");
            printf("\n");
        };
    }
    gpu.benchmark(rounds, batch);
    if (preview)
        gpu.preview(preview, std::wstring(clip.begin(), clip.end()).c_str());
    return 0;
} catch (const std::exception &e) {
    fprintf(stderr, "ERROR: %s\n", e.what());
    return 1;
}
