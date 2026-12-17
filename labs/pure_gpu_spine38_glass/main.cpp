#include "binary.h"
#include <memory>
#include <numeric>
#include <string>

#include <wrl/client.h>
#include <chrono>
#include <random>
#include <vector>
#include <algorithm>
#include <cmath>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
using namespace gpu38;
using namespace spine;
std::string_view asset(int id) { return resource(id, "Plant asset"); }
using U = unsigned;

constexpr U W = 1920, H = 1080;
using Plant = gpu38::Instance;
struct MeshVertex {
    float u, v;
    U first, count;
};
struct Influence {
    float x, y, factor;
    U bone;
};
static_assert(sizeof(MeshVertex) == 16 && sizeof(Influence) == 16);
struct Rig {
    U first, n, vertexFirst, vertexCount;
    float duration;
    std::vector<U> indices;
};
struct Scene {
    std::vector<gpu38::Bone> joints;
    std::vector<Key> keys;
    std::vector<MeshVertex> verts;
    std::vector<Influence> weights;
    std::vector<Plant> plants;
    std::vector<U> indices;
    std::vector<U> cover;
    Rig rigs[6]{};
    U poses = 0;
    void load(U i) {
        auto a = asset(100 + i * 3), b = asset(101 + i * 3);
        Atlas atlas(a.data(), int(a.size()), "", nullptr, false);
        BinaryTracks tracks;
        auto d = tracks.parse(atlas, b);
        Skeleton s(d.get());
        auto anim = d->findAnimation("idle");
        require(anim && anim->getDuration() > 0, "Missing idle");
        auto &r = rigs[i];
        r.first = U(joints.size());
        r.vertexFirst = U(verts.size());
        r.n = U(s.getBones().size());
        r.duration = anim->getDuration();
        tracks.append(s, *anim, joints, keys);
        require(s.getUpdateCacheList().size() == r.n, "Unexpected constraints");
        for (U j = 0; j < s.getDrawOrder().size(); j++) {
            auto slot = s.getDrawOrder()[j];
            auto at = slot->getAttachment();
            if (!at)
                continue;
            require(at->getRTTI().isExactly(MeshAttachment::rtti), "Expected mesh");
            auto m = static_cast<MeshAttachment *>(at);
            auto &uv = m->getUVs();
            auto &ids = m->getBones();
            auto &xy = m->getVertices();
            auto &tri = m->getTriangles();
            U base = U(verts.size()), bi = 0, vi = 0;
            for (U t = 0; t < tri.size(); t++)
                r.indices.push_back(base + tri[t]);
            for (U v = 0; v < uv.size(); v += 2) {
                U n = ids.size() ? ids[bi++] : 1;
                require(n > 0 && n <= 5, "Unsupported influence count");
                verts.push_back({uv[v], uv[v + 1], U(weights.size()), n});
                for (U l = 0; l < n; l++) {
                    U joint = ids.size() ? ids[bi++] : slot->getBone().getData().getIndex();
                    weights.push_back({xy[vi], xy[vi + 1], ids.size() ? xy[vi + 2] : 1.f, joint});
                    vi += ids.size() ? 3 : 2;
                }
            }
            require(vi == xy.size() && bi == ids.size(), "Mesh layout");
        }
        r.vertexCount = U(verts.size()) - r.vertexFirst;
        printf("Plant %u: %u joints, %zu triangles, %.3fs\n", i, r.n, r.indices.size() / 3, r.duration);
    }
    Scene() {
        for (U i = 0; i < 6; i++)
            load(i);
        // SV_VertexID packs a 17-bit plant ID above the shared mesh vertex.
        require(verts.size() <= 32768, "Vertex index overflow");
    }
    void scatter(U count, U mask) {
        require(count > 0 && count <= 100000 && mask && mask < 64, "Invalid meadow");
        plants.clear();
        indices.clear();
        poses = 0;
        plants.reserve(count);
        std::mt19937 rng(5319);
        auto rand01 = [&] { return float(rng() >> 8) / 16777216.f; };
        U totals[6]{};
        size_t length = 0;
        for (U j = 0; j < count; ++j) {
            float t = (j + rand01()) / count;
            float depth = t * t * t;
            float x = rand01();
            float h = .026f + .164f * depth;
            float y = .364f + .636f * depth + .018f * sin(9 * x) * (1 - depth);
            float patch = sin(x * 27 + y * 18) + sin(x * 46 - y * 31);
            float weightsByType[] = {.018f + .085f * std::max(0.f, patch), .078f, .18f, .18f, .22f, .28f};
            float total = 0;
            for (U k = 0; k < 6; k++)
                if (mask & (1u << k))
                    total += weightsByType[k];
            float choice = rand01() * total;
            U i = 0;
            for (U k = 0; k < 6; k++)
                if (mask & (1u << k)) {
                    i = k;
                    if ((choice -= weightsByType[k]) <= 0)
                        break;
                }
            auto &r = rigs[i];
            ++totals[i];
            length += r.indices.size();
            float scale = h * (.66f + .58f * rand01()) * (i < 2 ? 1.29f : 1.f) / 410;
            plants.push_back({x, y, scale, 2.6f * x + y + .2f * rand01(), .32f + .10f * rand01(),
                              .89f + .23f * rand01() + .06f * patch, r.first, r.n, 0, i, r.duration,
                              (rand01() < .5f ? -1.f : 1.f) * H / W});
        }
        printf("Species: %u %u %u %u %u %u\n", totals[0], totals[1], totals[2], totals[3], totals[4],
               totals[5]);
        indices.reserve(length);
        std::sort(plants.begin(), plants.end(), [](auto &a, auto &b) { return a.y < b.y; });

        // Group compute lanes by rig while keeping alpha blending in depth order.
        U next[6]{};
        std::partial_sum(totals, totals + 5, next + 1);
        std::vector<Plant> grouped(count);
        for (const auto &a : plants) {
            U id = next[a.layer]++;
            grouped[id] = a;
            for (auto v : rigs[a.layer].indices)
                indices.push_back((id << 15) | v);
        }
        // A few thousand front-to-back occluders amortize the depth pass.
        // The full back-to-front color index stream is unchanged.
        const int step = count <= 10000 ? 4 : count <= 50000 ? 14 : 32;
        cover.clear();
        for (int k = int(count) - 1; k >= 0; --k) {
            auto layer = plants[k].layer;
            U id = --next[layer];
            if (k % step)
                continue;
            for (auto v : rigs[layer].indices)
                cover.push_back((id << 15) | v);
        }
        plants.swap(grouped);
        for (auto &a : plants) {
            a.pose = poses;
            poses += a.n;
        }
        require(indices.size() == length && indices.back() >> 15 < count, "Instance packing");
        printf("%zu plants, %u bones, %zu triangles\n", plants.size(), poses, indices.size() / 3);
    }
};

#include "hud.h"
#include "renderer.h"
#include <windowsx.h>
struct Rect {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
struct App {
    static constexpr U amounts[] = {1000, 5600, 10000, 50000, 100000};
    U density = 2, mask = 63;
    bool menu = true, paused = false, quit = false;
    float zoom = 1, speed = 1, time = 0;
    double fps = 0;
    Scene scene;
    std::unique_ptr<Renderer> renderer;
    std::exception_ptr failure;
    int hover = -1, pressed = -1, focus = -1;
    App(HWND w) {
        scene.scatter(amounts[density], mask);
        renderer = std::make_unique<Renderer>(w, scene);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    ~App() { renderer->waitIdle(); }
    void choose(U d, U m) {
        if (!m || (m == mask && d == density))
            return;
        require(d < std::size(amounts) && m <= 63, "Invalid selection");
        scene.scatter(amounts[d], m);
        renderer->update(scene);
        density = d;
        mask = m;
        fps = 0;
    }
    void toggle(U i) { choose(density, mask ^ (1u << i)); }
    void reset() {
        zoom = speed = 1;
        paused = false;
        choose(2, 63);
    }
    void switchMenu() {
        menu = !menu;
        focus = hover = pressed = -1;
    }
    static constexpr int slider = 13;
    Rect area(int i) const {
        if (!menu)
            return i == 0 ? Rect{44, 44, 178, 58} : Rect{234, 44, 224, 58};
        if (i == 0)
            return {405, 201, 75, 44};
        if (i == 1)
            return {490, 201, 81, 44};
        if (i < 8)
            return {92 + 163.f * ((i - 2) % 3), 265 + 70.f * ((i - 2) / 3), 153, 58};
        if (i < 13)
            return {92 + 98.f * (i - 8), 478, 88, 58};
        if (i == slider)
            return {92, 671, 480, 48};
        if (i == 14)
            return {92, 754, 230, 56};
        if (i == 15)
            return {336, 754, 236, 56};
        return {92, 840, 480, 78};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < (menu ? 17 : 2); i++)
            if (area(i).contains(x, y))
                return i;
        return -1;
    }
    void action(int i) {
        if (i < 0)
            return;
        if (!menu) {
            if (i == 0)
                switchMenu();
            else
                paused = !paused;
            return;
        }
        if (i <= 1)
            choose(density, i ? 60 : 63);
        else if (i < 8)
            toggle(i - 2);
        else if (i < 13)
            choose(i - 8, mask);
        else if (i == 14)
            paused = !paused;
        else if (i == 15)
            reset();
        else if (i == 16)
            switchMenu();
    }
    void pointer(UINT msg, float x, float y, float wheel = 0) {
        if (msg == WM_MOUSEWHEEL) {
            if (!(menu ? Rect{54, 54, 556, 972} : Rect{32, 32, 438, 82}).contains(x, y) &&
                !Rect{1460, 32, 428, 82}.contains(x, y))
                zoom = std::clamp(zoom * std::pow(1.12f, wheel), 1.f, 4.f);
            return;
        }
        hover = hit(x, y);
        if (msg == WM_LBUTTONDOWN) {
            pressed = hover;
            focus = -1;
        }
        if (pressed == slider)
            speed = .1f + 2.9f * std::clamp((x - 108) / 448, 0.f, 1.f);
        if (msg == WM_LBUTTONUP) {
            int id = pressed;
            pressed = -1;
            if (id == hover)
                action(id);
        }
    }
    void key(int k, bool shift = false) {
        if (k == VK_ESCAPE) {
            if (menu)
                quit = true;
            else
                switchMenu();
        }
        if (k == 'M')
            switchMenu();
        if (k == 'R')
            reset();
        if (k == VK_SPACE)
            paused = !paused;
        if (k >= '1' && k <= '5')
            choose(k - '1', mask);
        if (k == VK_RETURN)
            action(focus);
        if (focus == slider && (k == VK_LEFT || k == VK_RIGHT)) {
            speed = std::clamp(speed + (k == VK_LEFT ? -.1f : .1f), .1f, 3.f);
            return;
        }
        if (k == VK_TAB || k == VK_UP || k == VK_DOWN || k == VK_LEFT || k == VK_RIGHT) {
            int n = menu ? 17 : 2;
            bool prev = k == VK_UP || k == VK_LEFT || (k == VK_TAB && shift);
            focus = focus < 0 ? (prev ? n - 1 : 0) : (focus + n + (prev ? -1 : 1)) % n;
        }
    }
    void ui(float dt, bool presenting = false) {
        if (!paused)
            time += dt * speed;
        auto &h = renderer->hud;
        h.items.clear();
        auto tr = [&](const wchar_t *cn, const wchar_t *en) { return h.chinese ? cn : en; };
        constexpr U mint = 0x9bdabe, gold = 0xffd35b;
        auto button = [&](int id, std::wstring_view name, int state = 0, float size = 22) {
            auto [x, y, w, b] = area(id);
            bool hot = id == hover;
            if (focus == id)
                h.box(x - 3, y - 3, w + 6, b + 6, gold, 18);
            U bg = state == 2 ? gold : state ? 0xa1e7b8 : 0x275249;
            if (hot)
                bg = state ? 0xffe991 : 0x356c5a;
            if (pressed == id)
                bg = 0x5ba482;
            h.box(x, y, w, b, bg, 15);
            h.text(x + w / 2, y + b / 2, size, name, state ? 0x0b372c : 0xeaf6e4, true);
        };
        wchar_t buf[96];
        if (menu) {
            h.box(54, 54, 556, 972, 0x092522, 32, .965f);
            h.text(92, 95, 20, L"SPINE  3.8     /     GPU  MEADOW", mint);
            h.text(90, 149, 50, tr(L"夏日草甸", L"Summer Meadow"));
            h.text(92, 223, 23, tr(L"花草种类", L"Plants"));
            button(0, tr(L"全部", L"All"), mask == 63, 19);
            button(1, tr(L"纯草", L"Grass"), mask == 60, 19);
            const wchar_t *cn[] = {L"雏菊", L"麦穗", L"细叶草", L"阔叶草", L"嫩芽", L"丛生草"};
            const wchar_t *en[] = {L"Daisy", L"Wheat", L"Blades", L"Leaves", L"Sprout", L"Tuft"};
            for (int i = 0; i < 6; i++) {
                bool on = (mask >> i) & 1;
                button(2 + i, std::wstring(on ? L"-  " : L"+  ") + tr(cn[i], en[i]), on);
            }
            h.text(92, 442, 23, tr(L"草地密度", L"Density"));
            const wchar_t *labels[] = {L"1k", L"5.6k", L"10k", L"50k", L"100k"};
            for (U i = 0; i < 5; i++)
                button(8 + i, labels[i], density == i);
            swprintf_s(buf, tr(L"%u 株    /    %u 根骨骼", L"%u plants    /    %u bones"), renderer->count,
                       scene.poses);
            h.text(92, 568, 21, buf, mint);
            h.text(92, 640, 23, tr(L"摇摆速度", L"Wind speed"));
            swprintf_s(buf, L"%.2fx", speed);
            h.text(488, 640, 22, buf, mint);
            if (focus == slider)
                h.box(89, 674, 486, 42, gold, 20);
            h.box(92, 677, 480, 36, 0x1f4a42, 17);
            h.box(92 + 448 * (speed - .1f) / 2.9f, 679, 32, 32, hover == slider ? 0xffed94 : gold, 15);
            button(14, paused ? tr(L"继续动画", L"Resume") : tr(L"暂停动画", L"Pause"));
            button(15, tr(L"恢复默认", L"Reset"));
            button(16, tr(L"进入草地", L"Explore meadow"), 2, 29);
            h.text(
                92, 966, 19,
                tr(L"滚轮缩放    ·    空格暂停    ·    Esc 退出", L"Wheel: zoom    Space: pause    Esc: exit"),
                mint);
        } else {
            h.box(32, 32, 438, 82, 0x092522, 32, .965f);
            button(0, tr(L"菜单   Esc", L"Menu   Esc"));
            button(1, paused ? tr(L"继续   Space", L"Play   Space") : tr(L"暂停   Space", L"Pause   Space"));
        }
        h.box(1460, 32, 428, 82, 0x092522, 32, .965f);
        swprintf_s(buf, L"%.0f FPS", fps);
        h.text(1482, 73, 28, fps > 0 ? buf : L"-- FPS", gold);
        swprintf_s(buf, L"%u   /   VSync OFF", renderer->count);
        h.text(1644, 73, 20, buf);
        renderer->draw(time, zoom);
        renderer->drawUI();
        if (!presenting)
            renderer->submit();
    }
};

LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    try {
        if (app)
            switch (msg) {
            case WM_KEYDOWN:
                if (!(lp & (1LL << 30)) || wp == VK_LEFT || wp == VK_RIGHT)
                    app->key(int(wp), GetKeyState(VK_SHIFT) < 0);
                return 0;
            case WM_CAPTURECHANGED:
            case WM_CANCELMODE:
                app->pressed = -1;
                break;
            case WM_MOUSELEAVE:
                app->hover = -1;
                break;
            case WM_MOUSEWHEEL:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_MOUSEMOVE: {
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (msg == WM_MOUSEWHEEL)
                    ScreenToClient(w, &pt);
                if (msg == WM_LBUTTONDOWN)
                    SetCapture(w);
                if (msg == WM_MOUSEMOVE) {
                    TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, w};
                    TrackMouseEvent(&t);
                }
                RECT r{};
                GetClientRect(w, &r);
                app->pointer(msg, float(pt.x) * W / std::max(1L, r.right),
                             float(pt.y) * H / std::max(1L, r.bottom), GET_WHEEL_DELTA_WPARAM(wp) / 120.f);
                if (msg == WM_LBUTTONUP && GetCapture() == w)
                    ReleaseCapture();
                return 0;
            }
            }
    } catch (...) {
        app->failure = std::current_exception();
        app->quit = true;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

void save(Renderer &r, const char *name) {
    auto image = r.capture();
    auto path = std::string(name) + "-" +
                std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".png";
    require(stbi_write_png(path.c_str(), W, H, 4, image.data(), W * 4), "PNG write failed");
    printf("Saved %s\n", path.c_str());
}
int main(int argc, char **argv) try {
    setbuf(stdout, nullptr);
    static DefaultSpineExtension ext;
    SpineExtension::setInstance(&ext);
    std::string_view mode = argc > 1 ? argv[1] : "";
    bool test = mode == "--test", bench = mode == "--bench";
    require(test || bench || mode.empty(), "Use --bench or --test");
    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Meadow38";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    require(RegisterClassW(&wc), "Window registration");
    RECT rr{0, 0, 1280, 720};
    AdjustWindowRect(&rr, WS_OVERLAPPEDWINDOW, false);
    HWND w = CreateWindowW(wc.lpszClassName, L"Summer Meadow  |  Spine 3.8  |  VSync OFF", WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, rr.right - rr.left, rr.bottom - rr.top, nullptr,
                           nullptr, wc.hInstance, nullptr);
    require(w, "Window creation");
    {
        App app(w);
        auto &r = *app.renderer;
        if (bench) {
            for (U i : {2u, 3u, 4u}) {
                app.choose(i, 63);
                for (int round = 0; round < 3; round++)
                    r.benchmark();
            }
        } else if (test) {
            r.validate(app.scene);
            auto click = [&](float x, float y) {
                app.pointer(WM_LBUTTONDOWN, x, y);
                app.pointer(WM_LBUTTONUP, x, y);
            };
            click(505, 225);
            require(app.mask == 60, "Grass button");
            click(422, 225);
            click(118, 285);
            require(app.mask == 62, "Flower toggle");
            click(130, 500);
            require(r.count == 1000, "Density button");
            app.pointer(WM_LBUTTONDOWN, 115, 690);
            app.pointer(WM_LBUTTONUP, 650, 700);
            require(app.speed == 3, "Wind drag");
            click(383, 784);
            require(app.mask == 63 && app.speed == 1 && r.count == 10000, "Reset button");
            click(300, 885);
            require(!app.menu, "Explore button");
            app.pointer(WM_MOUSEWHEEL, 1100, 700, 2);
            require(app.zoom > 1, "Wheel zoom");
            app.key(VK_ESCAPE);
            app.key(VK_TAB);
            app.key(VK_TAB);
            app.key(VK_RETURN);
            require(app.menu && app.mask == 60, "Keyboard navigation");
            app.key('R');
            app.switchMenu();
            app.switchMenu();
            printf("PASS direct UI callbacks and keyboard navigation\n");
            app.ui(0);
            app.ui(0);
            save(r, "menu");
            app.menu = false;
            app.ui(0);
            auto a = r.capture();
            app.ui(.53f);
            auto b = r.capture();
            U changed = 0;
            for (U i = W * H / 2; i < W * H; i++)
                changed += a[i] != b[i];
            require(changed > 10000, "Static meadow");
            save(r, "field");
            app.paused = true;
            app.ui(0);
            a = r.capture();
            app.ui(.5f);
            require(a == r.capture(), "Pause failed");
            app.zoom = 2;
            app.ui(0);
            require(a != r.capture(), "Zoom failed");
            app.zoom = 1;
            app.paused = false;
            app.speed = 2;
            float initial = app.time;
            app.ui(.125f);
            require(std::abs(app.time - initial - .25f) < 1e-6f, "Wind speed failed");
            app.menu = true;
            app.choose(1, 60);
            for (const auto &plant : app.scene.plants)
                require(plant.layer >= 2, "Grass filter failed");
            for (U i = 0; i < 6; i++) {
                app.choose(0, 1u << i);
                app.toggle(i);
                require(app.mask == (1u << i) && app.scene.plants.back().layer == i, "Selection mismatch");
                r.verifyDepth(.53f, 1);
                app.ui(0, true);
                r.present();
            }
            for (U i = 0; i < 5; i++) {
                app.choose(i, 63);
                for (float t : {0.f, .53f, 1.172f})
                    r.verifyDepth(t, 1);
                r.verifyDepth(.371f, 2.2f);
                app.ui(0, true);
                require(r.count == App::amounts[i], "Density mismatch");
                r.present();
            }
            printf(
                "PASS menu, six species, five densities, pause, zoom, wind, grass filter, sync=0, changed=%u\n",
                changed);
        } else {
            ShowWindow(w, SW_SHOW);
            auto last = Clock::now(), start = last;
            U frames = 0;
            while (!app.quit) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) {
                        app.quit = true;
                        break;
                    }
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (app.failure)
                    std::rethrow_exception(app.failure);
                if (app.quit)
                    break;
                if (IsIconic(w)) {
                    WaitMessage();
                    last = start = Clock::now();
                    frames = 0;
                    continue;
                }
                auto now = Clock::now();
                if (app.fps == 0) {
                    start = now;
                    frames = 0;
                    app.fps = -1;
                }
                app.ui(std::min(.1f, std::chrono::duration<float>(now - last).count()), true);
                last = now;
                if (r.present() == DXGI_STATUS_OCCLUDED) {
                    Sleep(50);
                    start = Clock::now();
                    frames = 0;
                    continue;
                }
                ++frames;
                double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
                if (elapsed >= .5) {
                    app.fps = frames / elapsed;
                    frames = 0;
                    start = Clock::now();
                }
            }
        }
    }
    if (IsWindow(w)) {
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        DestroyWindow(w);
    }
    return 0;
} catch (const std::exception &e) {
    fprintf(stderr, "ERROR: %s\n", e.what());
    return 1;
}
