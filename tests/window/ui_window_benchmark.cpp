#include "pch.h"
#include "game.h"
#include "scene_ui_window.h"
#include <chrono>
#include <fstream>

// Diagnostic only: run through run_silent.py, never on the input desktop.
// Uses the real AddEmptyWindow path. Mouse coordinates are in-process state;
// no OS mouse/keyboard events are generated. CPU times exclude GPU query waits.
namespace {
using Clock = std::chrono::steady_clock;
using Microsoft::WRL::ComPtr;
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
void Measure(SceneUIWindow& scene, int count, Mode const& mode, std::ostream& csv) {
    auto bar = scene.taskBar.Lock();
    for (auto const& demo : scene.demos) {
        auto window = demo->window.Lock();
        window->RefBackground().visible = !mode.hideBackground;
        window->RefTitle().visible = !mode.hideTitle;
    }
    gg.mousePos = mode.pointer;
    gg.delta = 1.f / 120.f;
    FilteredUpdates filteredUpdates(mode);
    Queries queries;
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
        auto context = xx::DX11GetContext();
        context->Begin(queries.disjoint.Get());
        context->End(queries.begin.Get());
        gg.GLClear(gg.clearColor);
        gg.drawCall = gg.drawVerts = 0;
        start = Clock::now();
        for (auto& node : nodes) node->Draw();
        gg.ShaderEnd();
        auto tSubmit = Millis(start);
        context->End(queries.end.Get());
        context->End(queries.disjoint.Get());
        context->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        UINT64 begin{}, end{};
        ReadQuery(queries.disjoint.Get(), disjoint);
        ReadQuery(queries.begin.Get(), begin);
        ReadQuery(queries.end.Get(), end);
        if (frame >= 0) {
            update += tUpdate; sceneUpdate += tScene; gather += tGather; sort += tSort; submit += tSubmit;
            wall += Millis(startFrame);
            draws += gg.drawCall; verts += gg.drawVerts; nodeCount += nodes.len;
            if (!disjoint.Disjoint) { gpu += double(end - begin) * 1000. / disjoint.Frequency; ++validGPU; }
        }
        nodes.Clear();
    }
    filteredUpdates.Restore();
    auto point = gg.uiGrid.worldSize * .5f + mode.pointer;
    auto cell = (point * gg.uiGrid._1_cellSize).As<int32_t>();
    size_t candidates{};
    if (point.x >= 0 && point.y >= 0 && point.x < gg.uiGrid.worldSize.x && point.y < gg.uiGrid.worldSize.y)
        candidates = gg.uiGrid.cells[cell.y * gg.uiGrid.gridSize.x + cell.x].len;
    int viewsAtPointer{};
    for (auto const& weak : gg.uiAutoUpdates)
        if (auto node = weak.TryGetPointer(); node && node->IsBaseOf<xx::ScrollView>() && node->PosInArea(mode.pointer)) ++viewsAtPointer;
    auto row = std::format("{},{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{},{},{},{},{},{}\n",
        count, mode.name, update / frames, sceneUpdate / frames, gather / frames, sort / frames,
        submit / frames, validGPU ? gpu / validGPU : -1., wall / frames,
        draws / frames, verts / frames, nodeCount / frames, gg.uiAutoUpdates.len, viewsAtPointer, candidates);
    csv << row << std::flush;
    std::cout << "BENCH " << row << std::flush;
}
}

int main(int argc, char** argv) try {
    VerifyDesktop();
    if (argc < 3) throw std::runtime_error("ui_window_benchmark <resources-dir> <output.csv> [max-windows]");
    auto output = std::filesystem::absolute(argv[2]);
    auto maxCount = argc > 3 ? std::stoi(argv[3]) : 3000;
    if (maxCount < 100 || maxCount > 5000) throw std::runtime_error("max-windows must be between 100 and 5000");
    std::filesystem::current_path(std::filesystem::absolute(argv[1]));
    std::ofstream csv(output);
    if (!csv) throw std::runtime_error("Cannot write CSV");
    csv << "windows,mode,ui_update_ms,scene_update_ms,gather_ms,sort_ms,submit_ms,gpu_ms,serial_frame_ms,draw_calls,vertices,draw_nodes,auto_updates,views_at_pointer,cell_candidates\n";
    gg.outputConfig.mode = xx::DX11OutputMode::SDR;
    gg.hiddenWindow = true;
    bool complete{};
    // Registered before GLInit's deferred scene selection, so make our scene directly.
    gg.delayUpdates.Emplace([&] {
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC adapterDesc{};
        Check(xx::DX11GetDevice()->QueryInterface(IID_PPV_ARGS(&dxgiDevice)));
        Check(dxgiDevice->GetAdapter(&adapter));
        Check(adapter->GetDesc(&adapterDesc));
        std::wcout << L"GPU adapter: " << adapterDesc.Description << '\n' << std::flush;
        auto created = gg.MakeScene<SceneUIWindow>();
        created->Init();
        auto& scene = *created;
        for (auto const& demo : scene.demos) if (auto w = demo->window.Lock()) { w->onClosed = [] {}; w->Close(); }
        scene.demos.Clear();
        scene.nextId = 0;
        scene.rnd.SetSeed(123456);
        int count{};
        for (auto target : { 100, 1000, 3000, 5000 }) {
            if (target > maxCount) break;
            auto start = Clock::now();
            for (; count < target; ++count) scene.AddEmptyWindow();
            std::cout << std::format("CREATE windows={} batch_ms={:.3f} content_size={}x{} window_size={}x{}\n", target, Millis(start),
                scene.demos.Back()->window->RefContent().size.x, scene.demos.Back()->window->RefContent().size.y,
                scene.demos.Back()->window->size.x, scene.demos.Back()->window->size.y) << std::flush;
            for (auto const& mode : {
                Mode{ "baseline", { -120, -60 } },
                Mode{ "pointer_outside", { 600, 260 } },
                Mode{ "skip_scroll_update", { -120, -60 }, true },
                Mode{ "skip_taskbar_update", { -120, -60 }, false, true },
                Mode{ "hide_background", { -120, -60 }, false, false, true },
                Mode{ "hide_title", { -120, -60 }, false, false, false, true }
            }) Measure(scene, target, mode, csv);
            for (auto const& demo : scene.demos) {
                demo->window->RefBackground().visible = true;
                demo->window->RefTitle().visible = true;
            }
        }
        if (count == 5000) {
            // Invoke the scene's real button callback without OS input. Include
            // its status/log work, then time the next UI update separately so
            // deferred task-bar work remains visible in the comparison.
            std::function<void()> addEmptyWindows;
            for (auto const& child : scene.ui->children) {
                if (child && child->IsBaseOf<xx::LabelButton>()) {
                    auto& button = *static_cast<xx::LabelButton*>(child.pointer);
                    if (button.RefText().text == U"Empty windows") addEmptyWindows = button.onClicked;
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
            if (added != 100 || scene.taskBar->GetWindowCount() != size_t(count + added))
                throw std::runtime_error("Empty windows callback did not register exactly 100 windows");
            std::cout << std::format("EMPTY_WINDOWS windows_before={} added={} callback_ms={:.4f} per_window_ms={:.4f} first_ui_update_ms={:.4f}\n",
                count, added, callbackMs, callbackMs / added, firstUpdateMs) << std::flush;
            auto creationOutput = output;
            creationOutput.replace_extension(".creation.csv");
            std::ofstream creation(creationOutput);
            if (!creation) throw std::runtime_error("Cannot write creation CSV");
            creation << "windows_before,added,callback_ms,per_window_ms,first_ui_update_ms\n"
                << std::format("{},{},{:.4f},{:.4f},{:.4f}\n", count, added, callbackMs, callbackMs / added, firstUpdateMs);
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
