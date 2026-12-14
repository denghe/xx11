#pragma once
#include "xx.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace snake {
    // Only enabled by --snake-benchmark. GPU timestamps use a delayed query ring;
    // normal frames never wait for a query, nor read any simulated body state.
    class Benchmark {
        using Clock = std::chrono::steady_clock;
#if XX_DX_VERSION == 11
        template<typename T> using ComPtr = Microsoft::WRL::ComPtr<T>;
#endif
        struct QueryFrame {
#if XX_DX_VERSION == 11
            ComPtr<ID3D11Query> disjoint, solveBegin, solveEnd, drawEnd;
#else
            xx::DX12Timestamps timestamps;
#endif
            bool pending{};
            bool gpuSolve{};
        };
        std::array<QueryFrame, 32> queries;
        QueryFrame* current{};
        int target{}, warmup{60}, frame{}, skipped{}, disjointCount{};
        bool measured{}, previousMeasured{}, gpu{}, solveStarted{};
        Clock::time_point cpuBegin{}, cpuDrawBegin{}, previousBegin{};
        std::vector<double> cpuSolve, cpuDraw, gpuSolve, gpuDraw, frameWall;

        static void Check(HRESULT result, char const* operation) {
            if (FAILED(result)) throw std::runtime_error(std::format(
                "Snake benchmark {} failed: HRESULT={:08x}", operation, uint32_t(result)));
        }
        static double Milliseconds(Clock::duration value) {
            return std::chrono::duration<double, std::milli>(value).count();
        }
        static std::string Quote(std::string_view value) {
            std::string result = "\"";
            for (unsigned char c : value) {
                if (c == '\\' || c == '"') { result += '\\'; result += char(c); }
                else if (c < 32) result += std::format("\\u{:04x}", unsigned(c));
                else result += char(c);
            }
            return result + '"';
        }
        static std::string Summary(std::vector<double> values) {
            if (values.empty()) return R"({"samples":0,"mean":null,"p50":null,"p95":null})";
            auto sum = std::accumulate(values.begin(), values.end(), 0.);
            std::sort(values.begin(), values.end());
            auto percentile = [&](double fraction) {
                auto position = fraction * (values.size() - 1);
                auto first = size_t(position);
                auto next = std::min(first + 1, values.size() - 1);
                return values[first] + (values[next] - values[first]) * (position - first);
            };
            return std::format(R"({{"samples":{},"mean":{:.6f},"p50":{:.6f},"p95":{:.6f},"min":{:.6f},"max":{:.6f}}})",
                values.size(), sum / values.size(), percentile(.5), percentile(.95), values.front(), values.back());
        }
        static std::string Adapter() {
#if XX_DX_VERSION == 11
            ComPtr<IDXGIDevice> device;
            ComPtr<IDXGIAdapter> adapter;
            DXGI_ADAPTER_DESC desc{};
            Check(xx::DX11GetDevice()->QueryInterface(IID_PPV_ARGS(&device)), "query DXGI device");
            Check(device->GetAdapter(&adapter), "get adapter");
            Check(adapter->GetDesc(&desc), "get adapter description");
#else
            DXGI_ADAPTER_DESC1 desc{};
            Check(xx::DX12GetAdapter()->GetDesc1(&desc), "get adapter description");
#endif
            int bytes = WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nullptr, 0, nullptr, nullptr);
            std::string name(size_t(std::max(bytes, 1)), '\0');
            if (bytes > 0) {
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name.data(), bytes, nullptr, nullptr);
                name.pop_back();
            }
            return name;
        }
        bool Poll(QueryFrame& item) {
            if (!item.pending) return true;
#if XX_DX_VERSION == 11
            auto context = xx::DX11GetContext();
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT timing{};
            auto ready = context->GetData(item.disjoint.Get(), &timing, sizeof(timing), D3D11_ASYNC_GETDATA_DONOTFLUSH);
            Check(ready, "read disjoint query");
            if (ready == S_FALSE) return false;
            UINT64 begin{}, solve{}, end{};
            for (auto [query, output] : std::array<std::pair<ID3D11Query*, UINT64*>, 3>{{
                     {item.solveBegin.Get(), &begin}, {item.solveEnd.Get(), &solve}, {item.drawEnd.Get(), &end}}}) {
                ready = context->GetData(query, output, sizeof(*output), D3D11_ASYNC_GETDATA_DONOTFLUSH);
                Check(ready, "read timestamp query");
                if (ready == S_FALSE) return false;
            }
            auto frequency = timing.Disjoint ? 0 : timing.Frequency;
#else
            UINT64 ticks[3]{};
            if (!item.timestamps.TryRead(ticks)) return false;
            auto [begin, solve, end] = ticks;
            auto frequency = item.timestamps.Frequency();
#endif
            if (frequency && begin <= solve && solve <= end) {
                auto scale = 1000. / double(frequency);
                gpuSolve.push_back(item.gpuSolve ? double(solve - begin) * scale : 0.);
                gpuDraw.push_back(double(end - solve) * scale);
            } else ++disjointCount;
            item.pending = false;
            return true;
        }

    public:
        void Configure(int sampleFrames, int warmupFrames = 60) {
            if (sampleFrames < 2 || warmupFrames < 0) throw std::invalid_argument("Invalid snake benchmark frame counts");
            target = sampleFrames;
            warmup = warmupFrames;
            frame = skipped = disjointCount = 0;
            previousMeasured = measured = false;
            current = nullptr;
            cpuSolve.clear(); cpuDraw.clear(); gpuSolve.clear(); gpuDraw.clear(); frameWall.clear();
#if XX_DX_VERSION == 11
            auto device = xx::DX11GetDevice();
#endif
            for (auto& item : queries) {
                item = {};
#if XX_DX_VERSION == 11
                D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
                Check(device->CreateQuery(&desc, &item.disjoint), "create disjoint query");
                desc.Query = D3D11_QUERY_TIMESTAMP;
                Check(device->CreateQuery(&desc, &item.solveBegin), "create timestamp query");
                Check(device->CreateQuery(&desc, &item.solveEnd), "create timestamp query");
                Check(device->CreateQuery(&desc, &item.drawEnd), "create timestamp query");
#else
                item.timestamps.Init(3);
#endif
            }
        }

        void BeginFrame(bool gpuBackend) {
            if (!target || Complete()) return;
            auto now = Clock::now();
            if (previousMeasured) frameWall.push_back(Milliseconds(now - previousBegin));
            previousBegin = now;
            measured = frame >= warmup;
            previousMeasured = measured;
            gpu = gpuBackend;
            solveStarted = false;
            current = nullptr;
            // Retire completed frames before starting CPU submission timers.
            for (auto& item : queries) Poll(item);
            if (measured) {
                for (auto& item : queries) if (!item.pending) { current = &item; break; }
                if (current) {
                    current->gpuSolve = gpu;
#if XX_DX_VERSION == 11
                    xx::DX11GetContext()->Begin(current->disjoint.Get());
#endif
                } else ++skipped;
            }
            cpuBegin = Clock::now();
        }

        // Emit this after CPU head preparation, immediately before compute.
        void SolveGpuBegin() {
#if XX_DX_VERSION == 11
            if (current && !solveStarted) xx::DX11GetContext()->End(current->solveBegin.Get());
#else
            if (current && !solveStarted) current->timestamps.Write(0);
#endif
            solveStarted = true;
        }

        void SolveSubmitted() {
            if (!target || Complete()) return;
            auto now = Clock::now();
            if (measured) cpuSolve.push_back(Milliseconds(now - cpuBegin));
            if (current) {
#if XX_DX_VERSION == 11
                if (!solveStarted) xx::DX11GetContext()->End(current->solveBegin.Get());
                xx::DX11GetContext()->End(current->solveEnd.Get());
#else
                if (!solveStarted) current->timestamps.Write(0);
                current->timestamps.Write(1);
#endif
            }
            cpuDrawBegin = Clock::now();
        }

        // Call after all scene quads have been submitted by ShaderEnd().
        void EndFrame() {
            if (!target || Complete()) return;
            auto now = Clock::now();
            if (measured) cpuDraw.push_back(Milliseconds(now - cpuDrawBegin));
            if (current) {
#if XX_DX_VERSION == 11
                auto context = xx::DX11GetContext();
                context->End(current->drawEnd.Get());
                context->End(current->disjoint.Get());
#else
                current->timestamps.Write(2);
                current->timestamps.Resolve();
#endif
                current->pending = true;
                current = nullptr;
            }
            ++frame;
        }

        bool Complete() const { return target > 0 && frame >= target + warmup; }

        void Finish() {
            if (!target) return;
            // One final drain, outside measured frames. No body-state readback.
#if XX_DX_VERSION == 11
            auto context = xx::DX11GetContext();
            context->Flush();
#else
            xx::DX12Submit();
#endif
            auto deadline = Clock::now() + std::chrono::seconds(10);
            for (;;) {
                bool done = true;
                for (auto& item : queries) done = Poll(item) && done;
                if (done) break;
                if (Clock::now() >= deadline) throw std::runtime_error("Snake benchmark timestamp drain timed out");
                Sleep(1);
            }
        }

        void Print(std::string_view backend, int tracks, int bodies, double speed, double scale, bool markers) const {
            auto info = xx::DXGetOutputInfo();
#if XX_DX_VERSION == 11
            auto featureLevel = xx::DX11GetDevice()->GetFeatureLevel();
#else
            auto featureLevel = xx::DX12GetFeatureLevel();
#endif
            auto json = std::format(R"({{"backend":{},"adapter":{},"feature_level":{},"tracks":{},"bodies":{},"speed":{},"scale":{},"markers":{},"fixed_dt":0.016666666666666666,"warmup_frames":{},"measured_frames":{},"timestamp_skipped":{},"timestamp_disjoint":{},"vsync":{},"cpu_solve_ms":{},"cpu_draw_ms":{},"gpu_solve_ms":{},"gpu_draw_ms":{},"frame_ms":{}}})",
                Quote(backend), Quote(Adapter()), uint32_t(featureLevel), tracks, bodies, speed, scale,
                markers ? "true" : "false", warmup, cpuSolve.size(), skipped, disjointCount,
                info.vsync ? "true" : "false", Summary(cpuSolve), Summary(cpuDraw), Summary(gpuSolve), Summary(gpuDraw), Summary(frameWall));
            xx::CoutN("SNAKE_BENCHMARK ", json);
            xx::CoutFlush();
        }
    };
}
