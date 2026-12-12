#pragma once
#include "pch.h"
#include <functional>
#include <span>
#include <vector>

namespace snake {
    struct GpuHead {
        float x{}, y{}, angle{}, pad{};
    };

    // Head samples and body poses are local to the track. CPU lap distances are
    // deliberately absent: only bounded, freshly sampled positions reach float.
    struct GpuInput {
        uint32_t headOffset{}, headCount{}, partCount{}, operation{};
        float scale{}, minRadians{}, maxRadians{}, pad{};
        float centerX{}, centerY{}, pad2{}, pad3{};
    };

    class GpuSolver {
    public:
        static constexpr uint32_t MaxSnakes = 1000, MaxParts = 102;

        void Init();
        // operation 0: solve samples (zero samples reposes the current chain).
        // operation 1: initialize a straight chain from the first sample, then
        // solve the remaining samples; warm-up may continue in later dispatches.
        // operation 2: retain the chain without solving (pause / unused lanes).
        void Dispatch(std::span<GpuInput const> inputs, std::span<GpuHead const> heads,
            std::function<void()> const& beforeDispatch = {});
        void Draw(std::span<GpuInput const> inputs, xx::Frame& head, xx::Frame& body,
            xx::Frame& tail, xx::Frame& dot, xx::XY screenOrigin, float worldScale, bool attachments);
        void UploadState(std::span<GpuHead const> snakeMajorState);
        // Explicit Fit view or validation only; never used by frame updates/drawing.
        // Returns snake-major data, including the unused slots of the 102 stride.
        std::vector<GpuHead> Readback();

    private:
        template<typename T> using ComPtr = Microsoft::WRL::ComPtr<T>;
        struct Upload {
            ComPtr<ID3D11Buffer> buffer;
            ComPtr<ID3D11ShaderResourceView> view;
            UINT capacity{}, stride{};
            void Set(void const* data, UINT count, UINT elementStride);
        };
        ComPtr<ID3D11ComputeShader> solver;
        ComPtr<ID3D11Buffer> state;
        ComPtr<ID3D11ShaderResourceView> stateView;
        ComPtr<ID3D11UnorderedAccessView> stateWrite;
        ComPtr<ID3D11Buffer> dispatchConstants;
        Upload descriptors, samples;
        xx::DX11Pipeline drawing;
        uint32_t activeCount{};
    };
}
