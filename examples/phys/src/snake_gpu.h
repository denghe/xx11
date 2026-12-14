#pragma once
#include "pch.h"
#include <functional>
#include <span>
#include <vector>

namespace snake {
    struct TrackBounds;

    inline constexpr xx::RGBA8 TrackColor(size_t index) {
        constexpr std::array<xx::RGBA8, 8> colors{{
            0x72CFB5_rgb, 0xF28B97_rgb, 0x82B2F4_rgb, 0xEAC374_rgb,
            0xB99BEC_rgb, 0x71C7D9_rgb, 0xE09E70_rgb, 0xB9D47F_rgb
        }};
        auto color = colors[index % colors.size()];
        color.r = uint8_t(color.r * .65f);
        color.g = uint8_t(color.g * .65f);
        color.b = uint8_t(color.b * .65f);
        return color;
    }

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
        static constexpr uint32_t MaxParts = 102;

        void Init();
        uint32_t Capacity() const { return stateStride; }
        // operation 0: solve samples (zero samples reposes the current chain).
        // operation 1: initialize a straight chain from the first sample, then
        // solve the remaining samples; warm-up may continue in later dispatches.
        // operation 2: retain the chain without solving (pause / unused lanes).
        void Dispatch(std::span<GpuInput const> inputs, std::span<GpuHead const> heads,
            std::function<void()> const& beforeDispatch = {});
        // Draw all outlines, but hide lanes whose warm-up is still in progress.
        void DrawPrepared(xx::Frame& head, xx::Frame& body, xx::Frame& tail, xx::Frame& dot,
            xx::XY screenOrigin, float worldScale, bool attachments, bool outlines = false,
            uint32_t readyCount = UINT32_MAX);
        TrackBounds ReadBounds();

        // Independent descriptors and snake-major poses for offscreen validation.
        void Draw(std::span<GpuInput const> inputs, xx::Frame& head, xx::Frame& body,
            xx::Frame& tail, xx::Frame& dot, xx::XY screenOrigin, float worldScale, bool attachments,
            bool outlines = false);
        void UploadState(std::span<GpuHead const> snakeMajorState);
        // Returns snake-major data, including the unused slots of the 102 stride.
        std::vector<GpuHead> Readback();

    private:
#if XX_DX_VERSION == 11
        template<typename T> using ComPtr = Microsoft::WRL::ComPtr<T>;
#endif
        struct Upload {
#if XX_DX_VERSION == 11
            ComPtr<ID3D11Buffer> buffer;
            ComPtr<ID3D11ShaderResourceView> view;
#else
            xx::DX12Buffer buffer;
#endif
            UINT capacity{}, stride{};
            void Set(void const* data, size_t count, UINT elementStride);
        };
        struct DrawInfo {
            uint32_t count{}, maxParts{};
            void Add(uint32_t parts);
        };
        void InitBounds();
        void EnsureState(uint32_t count, bool preserve);
        void DrawBatch(DrawInfo const& info, Upload const& inputs,
            xx::Frame& head, xx::Frame& body, xx::Frame& tail, xx::Frame& dot,
            xx::XY screenOrigin, float worldScale, bool attachments, bool outlines, uint32_t readyCount);
#if XX_DX_VERSION == 11
        ComPtr<ID3D11ComputeShader> solver;
        ComPtr<ID3D11Buffer> state;
        ComPtr<ID3D11ShaderResourceView> stateView;
        ComPtr<ID3D11UnorderedAccessView> stateWrite;
        ComPtr<ID3D11Buffer> dispatchConstants;
        ComPtr<ID3D11ComputeShader> boundsShader;
        ComPtr<ID3D11Buffer> boundsResult, boundsStaging;
        ComPtr<ID3D11UnorderedAccessView> boundsWrite;
        ComPtr<ID3D11Buffer> outlineEdges;
        ComPtr<ID3D11ShaderResourceView> outlineView;
#else
        xx::DX12Compute solver, boundsShader;
        xx::DX12Buffer state, boundsResult, outlineEdges, markerCorners;
#endif
        uint32_t outlineEdgeCount{};
#if XX_DX_VERSION == 11
        ComPtr<ID3D11Buffer> markerCorners;
        ComPtr<ID3D11ShaderResourceView> markerCornerView;
#endif
        Upload descriptors, samples, validationDescriptors;
        xx::DXPipeline drawing;
        uint32_t stateStride{}, activeCount{};
        DrawInfo preparedDraw;
        bool prepared{};
    };
}
