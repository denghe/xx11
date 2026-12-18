#pragma once

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <vector>
#include <filesystem>

#include "game.h"


namespace snake {

using Microsoft::WRL::ComPtr;

#ifndef SNAKE_RES_BASELINE
GameState lightingScene();
GameState appleLightScene();
#endif
bool verifyTestDesktop();
std::filesystem::path executablePath();

// Pixel readback is only used by smoke tests.
struct Snapshot {
    GameState state;
    std::vector<uint> rgba;
    std::vector<std::uint16_t> rgba16f;
};

class Gpu {
public:
    static constexpr uint bufferCount = 2;
    Gpu(HWND window, bool validate);
    ~Gpu();
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    void submit(Frame frame, Snapshot* snapshot = nullptr);
    uint hdrStatus() const { return hdr; }
    void checkDiagnostics();
    void benchmark(bool glow = false);
    void enableSoundEvents();
#ifndef SNAKE_RES_BASELINE
    SoundEvents takeSoundEvents();
    void trackProgress() { wait(submitted); collectReady(); tracking = true; }
    void drainProgress(std::vector<GameState>& output, bool sync);
    void restoreState(const GameState& state);
#endif

private:
    friend void smokeTest(Gpu& gpu, bool capture, Frame defaults);
#ifdef SNAKE_RES_BASELINE
    void restoreState(const GameState& state);
#endif
    void createDevice(bool validate);
    void createSwapChain(HWND window);
    void updateOutput(const Frame& frame);
    void bindBackBuffers();
    void createState();
    void createPipelines();
    void uploadTextures();
    void recordReadback(ID3D12Resource* image);
    void wait(UINT64 value);

    ComPtr<ID3D12Device> device;
    ComPtr<IDXGIFactory6> factory;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> swapChain;
    uint width = CANVAS_W, height = CANVAS_H;
    bool hdrRequested = true;
    uint hdr = HDR_UNAVAILABLE;
    UINT swapFlags = 0;
    ComPtr<ID3D12DescriptorHeap> renderTargets, views;
    ComPtr<ID3D12Resource> state, readback;
#ifdef SNAKE_RES_BASELINE
    static constexpr uint textureCount = 0, plantCount = 0;
#else
    static constexpr uint textureCount = 8; // Seven board assets and the live grass layer.
    static constexpr uint plantCount = 6;
    ComPtr<ID3D12Resource> plantTextures[plantCount];
    ComPtr<ID3D12RootSignature> grassRoot;
    ComPtr<ID3D12PipelineState> grassCompute, grassPipeline;
    ComPtr<ID3D12DescriptorHeap> grassRtv;
    ComPtr<ID3D12Resource> grassVertices, grassInstances, grassBones, grassKeys, grassWeights;
    ComPtr<ID3D12Resource> grassDepth;
    ComPtr<ID3D12Resource> grassIndices, grassPoses;
    std::vector<uint> grassPrefix;
    void createGrass(bool validate);
    void drawGrass(float elapsed, uint count, float scale);
    ComPtr<ID3D12Resource> textures[textureCount];
#endif
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> simulate, render, renderHdr;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<ID3D12Fence> fence;
    UINT64 submitted = 0;
#ifndef SNAKE_RES_BASELINE
    bool tracking = false;
    std::vector<GameState> progress;
    void collectReady();
    SoundEvents pendingSounds;
    UINT64 pendingSoundTimes[SOUND_COUNT]{};
#endif

    // Allocated only by --benchmark.
    ComPtr<ID3D12QueryHeap> timestamps;
    ComPtr<ID3D12Resource> timings;
    uint queryIndex = 0;

    // A command allocator cannot be reset while its work is in flight.
    // Each back buffer owns one allocator and the fence value guarding it.
    struct Slot {
        ComPtr<ID3D12Resource> image;
        ComPtr<ID3D12CommandAllocator> allocator;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        UINT64 done = 0;
        ComPtr<ID3D12Resource> soundReadback;
        bool soundPending = false;
    };
    Slot slots[bufferCount];
    void collectSoundEvents(Slot& slot);
};

void smokeTest(Gpu& gpu, bool capture, Frame defaults);

} // namespace snake
