#include "pch.h"
#include "game.h"
#include "scene_ui_window.h"
#include <charconv>
#include <chrono>
#include <fstream>

// Diagnostic only: run through run_silent.py, never on the input desktop.
// Uses the real AddEmptyWindow path. Mouse coordinates are in-process state;
// no OS mouse/keyboard events are generated. CPU times exclude GPU query waits.
namespace {
using Clock = std::chrono::steady_clock;
void VerifyDesktop() {
    wchar_t expected[256]{}, actual[256]{};
    auto length = GetEnvironmentVariableW(L"XX11_SILENT_DESKTOP", expected, 256);
    DWORD needed{};
    if (!length || length >= 256
        || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, actual, sizeof(actual), &needed)
        || std::wstring_view(actual) != std::wstring_view(expected, length))
        throw std::runtime_error("Use tests/phys/run_silent.py: private desktop verification failed");
    std::cout << "Silent desktop verified before window creation: PID=" << GetCurrentProcessId() << '\n' << std::flush;
}
double Millis(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
#if XX_DX_VERSION == 11
using Microsoft::WRL::ComPtr;
void Check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error("D3D11 query failed");
}
template<class T> void ReadQuery(ID3D11Query* query, T& value) {
    auto context = xx::DX11GetContext();
    auto start = Clock::now();
    for (;;) {
        auto hr = context->GetData(query, &value, sizeof(value), 0);
        Check(hr);
        if (hr == S_OK) return;
        if (Millis(start) > 10000.) throw std::runtime_error("GPU query timeout");
        Sleep(0);
    }
}
struct Queries {
    ComPtr<ID3D11Query> disjoint, begin, end;
    Queries() {
        auto device = xx::DX11GetDevice();
        D3D11_QUERY_DESC desc{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
        Check(device->CreateQuery(&desc, &disjoint));
        desc.Query = D3D11_QUERY_TIMESTAMP;
        Check(device->CreateQuery(&desc, &begin));
        Check(device->CreateQuery(&desc, &end));
    }
};
#endif
struct Mode {
    char const* name;
    xx::XY pointer;
    bool skipScroll{}, skipBar{}, hideBackground{}, hideTitle{};
};
struct FilteredUpdates {
    xx::List<xx::Weak<xx::Node>> registrations;
    bool filtered;
    explicit FilteredUpdates(Mode const& mode) : filtered(mode.skipScroll || mode.skipBar) {
        if (!filtered) return;
        registrations = std::move(gg.uiAutoUpdates);
        // Diagnostic scenes keep their registrations stable while sampling.
        // Filter once so every measured frame uses the engine's actual update path.
        for (auto const& weak : registrations) {
            auto node = weak.TryGetPointer();
            if (node && ((mode.skipScroll && node->IsBaseOf<xx::ScrollView>())
                || (mode.skipBar && node->IsBaseOf<xx::TaskBar>()))) continue;
            gg.uiAutoUpdates.Add(weak);
        }
    }
    void Restore() {
        if (!filtered) return;
        gg.uiAutoUpdates = std::move(registrations);
        filtered = false;
    }
    ~FilteredUpdates() { Restore(); }
};
// Check outside the timed regions, without another layout pass that could mask a late update.
uint32_t VerifyWindows(SceneUIWindow& scene, uint32_t count, uint32_t limit) {
    if (scene.ui->GetWindowLimit() != limit)
        throw std::runtime_error("The window parent did not retain its requested limit");
    auto bar = scene.taskBar.Lock();
    if (scene.demos.len != count || !bar || bar->GetWindowCount() != count)
        throw std::runtime_error(std::format("Expected {} windows in both the scene and taskbar", count));
    // AddEmptyWindow raises each new window. Verify that order too, so a correct
    // total cannot hide a stale window left active after the next batch.
    auto firstActive = limit && limit < count ? count - limit : 0u;
    uint32_t culled{};
    int64_t previousZ{};
    for (uint32_t i = 0; i < count; ++i) {
        auto window = scene.demos[i]->window.TryGetPointer();
        if (!window || window->IsClosed() || window->parent.TryGetPointer() != scene.ui.pointer
            || window->GetTaskBar().TryGetPointer() != bar.pointer)
            throw std::runtime_error(std::format("Window {} was closed, destroyed or detached", i));
        if (i && window->z <= previousZ)
            throw std::runtime_error(std::format("Window {} is out of stacking order", i));
        previousZ = window->z;
        if (window->culled != (i < firstActive))
            throw std::runtime_error(std::format("Window {} of {} has culled={} with limit={}", i, count, window->culled, limit));
        if (window->culled) ++culled;
    }
    return culled;
}
void Measure(SceneUIWindow& scene, int count, uint32_t limit, Mode const& mode, std::ostream& csv) {
    for (auto const& demo : scene.demos) {
        auto window = demo->window.Lock();
        window->RefBackground().visible = !mode.hideBackground;
        window->RefTitle().visible = !mode.hideTitle;
    }
    gg.mousePos = mode.pointer;
    gg.delta = 1.f / 120.f;
    FilteredUpdates filteredUpdates(mode);
#if XX_DX_VERSION == 11
    Queries queries;
#else
    xx::DX12Timestamps queries;
    queries.Init(2);
    auto frequency = queries.Frequency();
#endif
    xx::List<xx::ZNode> nodes;
    double update{}, sceneUpdate{}, gather{}, sort{}, submit{}, gpu{}, wall{};
    int validGPU{}, draws{}, verts{}, nodeCount{};
    constexpr int warmup = 3, frames = 16;
    for (int frame = -warmup; frame < frames; ++frame) {
        auto startFrame = Clock::now();
        auto start = Clock::now();
        gg.UpdateUI();
        auto tUpdate = Millis(start);
        start = Clock::now();
        scene.Update();
        gg.UpdateUILayout();
        auto tScene = Millis(start);
        start = Clock::now();
        xx::FillZNodes(nodes, scene.ui.pointer);
        auto tGather = Millis(start);
        start = Clock::now();
        std::sort(nodes.buf, nodes.buf + nodes.len, xx::ZNode::LessThanComparer);
        auto tSort = Millis(start);
#if XX_DX_VERSION == 11
        auto context = xx::DX11GetContext();
        context->Begin(queries.disjoint.Get());
        context->End(queries.begin.Get());
#else
        queries.Write(0);
#endif
        gg.GLClear(gg.clearColor);
        gg.drawCall = gg.drawVerts = 0;
        start = Clock::now();
        for (auto& node : nodes) node->Draw();
        gg.ShaderEnd();
        auto tSubmit = Millis(start);
#if XX_DX_VERSION == 11
        context->End(queries.end.Get());
        context->End(queries.disjoint.Get());
        context->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        UINT64 ticks[2]{};
        ReadQuery(queries.disjoint.Get(), disjoint);
        ReadQuery(queries.begin.Get(), ticks[0]);
        ReadQuery(queries.end.Get(), ticks[1]);
        auto frequency = disjoint.Disjoint ? 0 : disjoint.Frequency;
#else
        queries.Write(1);
        queries.Resolve();
        xx::DX12WaitIdle();
        UINT64 ticks[2]{};
        if (!queries.TryRead(ticks)) throw std::runtime_error("GPU timestamps unavailable after wait");
#endif
        if (frame >= 0) {
            update += tUpdate; sceneUpdate += tScene; gather += tGather; sort += tSort; submit += tSubmit;
            wall += Millis(startFrame);
            draws += gg.drawCall; verts += gg.drawVerts; nodeCount += nodes.len;
            if (frequency && ticks[1] >= ticks[0]) {
                gpu += double(ticks[1] - ticks[0]) * 1000. / frequency;
                ++validGPU;
            }
        }
        nodes.Clear();
    }
    filteredUpdates.Restore();
    auto culled = VerifyWindows(scene, count, limit);
    auto point = gg.uiGrid.worldSize * .5f + mode.pointer;
    auto cell = (point * gg.uiGrid._1_cellSize).As<int32_t>();
    size_t candidates{};
    if (point.x >= 0 && point.y >= 0 && point.x < gg.uiGrid.worldSize.x && point.y < gg.uiGrid.worldSize.y)
        candidates = gg.uiGrid.cells[cell.y * gg.uiGrid.gridSize.x + cell.x].len;
    int viewsAtPointer{};
    for (auto const& weak : gg.uiAutoUpdates)
        if (auto node = weak.TryGetPointer(); node && node->IsBaseOf<xx::ScrollView>() && node->PosInArea(mode.pointer)) ++viewsAtPointer;
    auto row = std::format("{},{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{},{},{},{},{},{},{},{}\n",
        count, mode.name, update / frames, sceneUpdate / frames, gather / frames, sort / frames,
        submit / frames, validGPU ? gpu / validGPU : -1., wall / frames,
        draws / frames, verts / frames, nodeCount / frames, gg.uiAutoUpdates.len, viewsAtPointer, candidates, limit, culled);
    csv << row << std::flush;
    std::cout << "BENCH " << row << std::flush;
}
}

int main(int argc, char** argv) try {
    VerifyDesktop();
    if (argc < 3 || argc > 5)
        throw std::runtime_error("ui_window_benchmark <resources-dir> <output.csv> [max-windows] [window-limit (default 100, 0 disables)]");
    auto output = std::filesystem::absolute(argv[2]);
    auto maxCount = argc > 3 ? std::stoi(argv[3]) : 3000;
    if (maxCount < 100 || maxCount > 5000) throw std::runtime_error("max-windows must be between 100 and 5000");
    uint32_t limit = xx::Node::defaultWindowLimit;
    if (argc > 4) {
        std::string_view arg = argv[4];
        auto end = arg.data() + arg.size();
        auto result = std::from_chars(arg.data(), end, limit);
        if (result.ec != std::errc{} || result.ptr != end)
            throw std::runtime_error("window-limit must be an unsigned 32-bit integer (0 disables)");
    }
    std::filesystem::current_path(std::filesystem::absolute(argv[1]));
    std::ofstream csv(output);
    if (!csv) throw std::runtime_error("Cannot write CSV");
    csv << "windows,mode,ui_update_ms,scene_update_ms,gather_ms,sort_ms,submit_ms,gpu_ms,serial_frame_ms,draw_calls,vertices,draw_nodes,auto_updates,views_at_pointer,cell_candidates,window_limit,culled\n";
    gg.outputConfig.mode = xx::DXOutputMode::SDR;
    gg.hiddenWindow = true;
    bool complete{};
    // Registered before GLInit's deferred scene selection, so make our scene directly.
    gg.delayUpdates.Emplace([&] {
#if XX_DX_VERSION == 11
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC adapterDesc{};
        Check(xx::DX11GetDevice()->QueryInterface(IID_PPV_ARGS(&dxgiDevice)));
        Check(dxgiDevice->GetAdapter(&adapter));
        Check(adapter->GetDesc(&adapterDesc));
#else
        auto adapter = xx::DX12GetAdapter();
        DXGI_ADAPTER_DESC1 adapterDesc{};
        if (!adapter || FAILED(adapter->GetDesc1(&adapterDesc)))
            throw std::runtime_error("Cannot query DX12 adapter");
#endif
        std::wcout << L"GPU adapter: " << adapterDesc.Description << '\n' << std::flush;
        auto created = gg.MakeScene<SceneUIWindow>();
        created->Init();
        auto& scene = *created;
        for (auto const& demo : scene.demos) if (auto w = demo->window.Lock()) { w->onClosed = [] {}; w->Close(); }
        scene.demos.Clear();
        scene.ui->SetWindowLimit(limit);
        scene.nextId = 0;
        scene.rnd.SetSeed(123456);
        int count{};
        for (auto target : { 100, 1000, 3000, 5000 }) {
            if (target > maxCount) break;
            auto start = Clock::now();
            for (; count < target; ++count) scene.AddEmptyWindow();
            auto batchMs = Millis(start);
            gg.UpdateUILayout();
            auto culled = VerifyWindows(scene, target, limit);
            std::cout << std::format("CREATE windows={} batch_ms={:.3f} content_size={}x{} window_size={}x{} window_limit={} culled={}\n", target, batchMs,
                scene.demos.Back()->window->RefContent().size.x, scene.demos.Back()->window->RefContent().size.y,
                scene.demos.Back()->window->size.x, scene.demos.Back()->window->size.y, limit, culled) << std::flush;
            for (auto const& mode : {
                Mode{ "baseline", { -120, -60 } },
                Mode{ "pointer_outside", { 600, 260 } },
                Mode{ "skip_scroll_update", { -120, -60 }, true },
                Mode{ "skip_taskbar_update", { -120, -60 }, false, true },
                Mode{ "hide_background", { -120, -60 }, false, false, true },
                Mode{ "hide_title", { -120, -60 }, false, false, false, true }
            }) Measure(scene, target, limit, mode, csv);
            for (auto const& demo : scene.demos) {
                demo->window->RefBackground().visible = true;
                demo->window->RefTitle().visible = true;
            }
        }
        if (count == 5000) {
            // Invoke the scene's real button callback without OS input. Include
            // its status/log work, then time the next UI update separately so
            // deferred task-bar work remains visible in the comparison.
            std::function<void()> addEmptyWindows, toggleLimit;
            for (auto const& child : scene.ui->children) {
                if (child && child->IsBaseOf<xx::LabelButton>()) {
                    auto& button = *static_cast<xx::LabelButton*>(child.pointer);
                    if (button.RefText().txt.text == U"Empty windows") addEmptyWindows = button.onClicked;
                    if (button.RefText().txt.text.starts_with(U"Window limit")) toggleLimit = button.onClicked;
                }
            }
            if (!addEmptyWindows) throw std::runtime_error("Cannot find Empty windows callback");
            auto start = Clock::now();
            addEmptyWindows();
            auto callbackMs = Millis(start);
            start = Clock::now();
            gg.UpdateUI();
            auto firstUpdateMs = Millis(start);
            auto added = scene.demos.len - count;
            if (added != 100) throw std::runtime_error("Empty windows callback did not add exactly 100 windows");
            auto culled = VerifyWindows(scene, count + added, limit);
            std::cout << std::format("EMPTY_WINDOWS windows_before={} added={} callback_ms={:.4f} per_window_ms={:.4f} first_ui_update_ms={:.4f} window_limit={} culled={}\n",
                count, added, callbackMs, callbackMs / added, firstUpdateMs, limit, culled) << std::flush;
            auto creationOutput = output;
            creationOutput.replace_extension(".creation.csv");
            std::ofstream creation(creationOutput);
            if (!creation) throw std::runtime_error("Cannot write creation CSV");
            creation << "windows_before,added,callback_ms,per_window_ms,first_ui_update_ms,window_limit,culled\n"
                << std::format("{},{},{:.4f},{:.4f},{:.4f},{},{}\n", count, added, callbackMs, callbackMs / added, firstUpdateMs, limit, culled);
            // Exercise the actual example toggle after all timed samples.
            if (!toggleLimit) throw std::runtime_error("Cannot find Window limit callback");
            auto expected = limit;
            for (int i = 0; i < 2; ++i) {
                toggleLimit();
                gg.UpdateUI();
                expected = expected ? 0u : xx::Node::defaultWindowLimit;
                VerifyWindows(scene, count + added, expected);
            }
            std::cout << "Window limit toggle passed\n" << std::flush;
        }
        complete = true;
        gg.running = false;
    });
    auto result = gg.Run();
    return result ? result : complete ? 0 : 3;
}
catch (std::exception const& error) { std::cerr << error.what() << '\n'; return 1; }
catch (std::string const& error) { std::cerr << error << '\n'; return 1; }
catch (...) { std::cerr << "Unknown benchmark failure\n"; return 1; }
