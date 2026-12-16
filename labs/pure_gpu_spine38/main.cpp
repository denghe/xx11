#include "resources/resource.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <future>
#include <map>
#include <memory>
#include <numeric>
#include <spine/spine.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>
#include <windowsx.h>
#include <wrl/client.h>
#define STBI_ONLY_PNG
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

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
    Range rotate, translate, scale;
    uint mode;
};
struct Key {
    float time, x, y, c1, c2, c3, c4;
};
struct Vertex {
    float u, v;
    uint first, count;
    Range tint;
};
struct Weight {
    float x, y, factor;
    uint bone;
    Range deform;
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

struct Frame {
    uint count, bones, columns, rows;
    float seconds, duration, cw, ch;
    Camera camera{};
    uint commandCount;
    uint vertexCount, raptor, morphs;
};
constexpr uint frameWords = sizeof(Frame) / sizeof(uint);
static_assert(sizeof(Bone) == 60 && sizeof(World) == 24 && sizeof(Frame) == 60);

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

struct Command {
    uint type, bone, child, target;
    float mix, bend, offset, length;
};
struct Model {
    std::string name;
    bool aim, raptor;
    uint morphs = 0;
    std::string_view atlasText;
    spine::Atlas atlas;
    spine::SkeletonJson parser{&atlas};
    std::unique_ptr<spine::SkeletonData> data;
    std::unique_ptr<spine::Skeleton> skeleton;
    spine::Animation *walk;
    std::vector<spine::Timeline *> overlay;
    std::vector<Bone> defs;
    std::vector<Key> keys;
    std::vector<Vertex> vertices;
    std::vector<Weight> weights;
    std::vector<Command> commands;
    std::vector<unsigned short> indices;
    std::map<std::string, Range> curves;

    void add(Range &r, Key k) {
        if (!r.count)
            r.start = uint(keys.size());
        require(r.start + r.count == keys.size(), "Noncontiguous track");
        r.count++;
        keys.push_back(k);
    }
    void apply(float t) {
        skeleton->setToSetupPose();
        walk->apply(*skeleton, 0, t, false, nullptr, 1, spine::MixBlend_Setup, spine::MixDirection_In);
        for (auto timeline : overlay)
            timeline->apply(*skeleton, 0, 0, nullptr, 1, spine::MixBlend_Setup, spine::MixDirection_In);
        skeleton->updateWorldTransform();
    }
    static uint index(spine::Bone *b) { return uint(b->getData().getIndex()); }
    void makeCommands() {
        auto &cache = skeleton->getUpdateCacheList();
        uint single = 0, pairs = 0, rotations = 0;
        for (uint i = 0; i < cache.size(); i++) {
            auto u = cache[i];
            if (u->getRTTI().isExactly(spine::Bone::rtti)) {
                commands.push_back({0, index(static_cast<spine::Bone *>(u))});
            } else if (u->getRTTI().isExactly(spine::IkConstraint::rtti)) {
                auto ik = static_cast<spine::IkConstraint *>(u);
                if (ik->getMix() == 0)
                    continue;
                auto &chain = ik->getBones();
                bool pair = chain.size() == 2;
                auto last = chain[chain.size() - 1];
                require(!ik->getStretch() && !ik->getCompress() && !ik->getSoftness() &&
                            (!pair || (defs[index(chain[0])].sx == 1 && defs[index(chain[0])].sy == 1 &&
                                       ik->getMix() == 1)),
                        "Unsupported IK configuration");
                commands.push_back({pair ? 2u : 1u, index(chain[0]), index(last), index(ik->getTarget()),
                                    ik->getMix(), float(ik->getBendDirection()), 0, last->getData().getLength()});
                pair ? ++pairs : ++single;
            } else {
                require(u->getRTTI().isExactly(spine::TransformConstraint::rtti), "Unknown constraint");
                auto tc = static_cast<spine::TransformConstraint *>(u);
                require(!tc->getTranslateMix() && !tc->getScaleMix() && !tc->getShearMix(),
                        "Unsupported transform");
                if (!tc->getRotateMix())
                    continue;
                for (uint j = 0; j < tc->getBones().size(); j++) {
                    commands.push_back({3, index(tc->getBones()[j]), 0, index(tc->getTarget()), tc->getRotateMix(),
                                        0, tc->getData().getOffsetRotation()});
                    ++rotations;
                }
            }
        }
        printf("Update cache: %zu commands, IK single %u paired %u, active rotation constraints %u\n",
               commands.size(), single, pairs, rotations);
    }

    Model(std::string selected, bool useAim)
        : name(selected), aim(useAim), raptor(name == "raptor-pro"),
          atlasText(resource(raptor ? IDR_RAPTOR_ATLAS : IDR_ATLAS, "atlas")),
          atlas(atlasText.data(), int(atlasText.size()), "", nullptr, false),
          data(parser.readSkeletonData(std::string(resource(raptor                   ? IDR_RAPTOR
                                                            : name == "spineboy-pro" ? IDR_PRO
                                                                                     : IDR_JSON,
                                                            "json"))
                                           .c_str())) {
        require(data != nullptr, "Spine JSON parse failed");
        skeleton = std::make_unique<spine::Skeleton>(data.get());
        walk = data->findAnimation("walk");
        require(walk != nullptr, "Missing walk");
        auto &bones = skeleton->getBones();
        for (uint i = 0; i < bones.size(); ++i) {
            auto b = bones[i];
            int parent = b->getParent() ? int(index(b->getParent())) : -1;
            auto mode = uint(b->getData().getTransformMode());
            require(parent < int(i) && mode <= 2, "Unsupported bone");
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
                            mode});
        }
#include "walk.h"
        if (aim) {
            auto &timelines = data->findAnimation("aim")->getTimelines();
            for (uint i = 0; i < timelines.size(); i++) {
                auto t = timelines[i];
                if (t->getRTTI().isExactly(spine::IkConstraintTimeline::rtti) ||
                    t->getRTTI().isExactly(spine::TransformConstraintTimeline::rtti))
                    overlay.push_back(t);
            }
        }
        apply(0);
        makeCommands();
        auto &slots = skeleton->getDrawOrder();
        auto &timelines = walk->getTimelines();
        uint meshes = 0, weighted = 0, maxWeights = 1;
        for (uint i = 0; i < slots.size(); i++) {
            auto slot = slots[i];
            auto a = slot->getAttachment();
            if (!a)
                continue;
            std::string slotName = slot->getData().getName().buffer();
            uint base = uint(vertices.size()), bone = index(&slot->getBone());
            Range tint{};
            spine::DeformTimeline *deform = nullptr;
            for (uint j = 0; j < timelines.size(); j++) {
                auto t = timelines[j];
                if (t->getRTTI().isExactly(spine::DeformTimeline::rtti)) {
                    auto dt = static_cast<spine::DeformTimeline *>(t);
                    if (dt->getAttachment() == a)
                        deform = dt;
                } else if (t->getRTTI().isExactly(spine::ColorTimeline::rtti)) {
                    auto ct = static_cast<spine::ColorTimeline *>(t);
                    if (ct->getSlotIndex() != int(i))
                        continue;
                    auto &f = ct->getFrames();
                    Range r = curves.at(slotName + "/color");
                    for (uint k = 0; k < r.count; k++) {
                        Key key = keys[r.start + k];
                        require(f[5 * k + 1] == f[5 * k + 2] && f[5 * k + 2] == f[5 * k + 3],
                                "Expected grayscale");
                        key.x = f[5 * k + 1];
                        key.y = f[5 * k + 4];
                        add(tint, key);
                    }
                }
            }
            if (a->getRTTI().isExactly(spine::RegionAttachment::rtti)) {
                auto region = static_cast<spine::RegionAttachment *>(a);
                auto &pos = region->getOffset();
                auto &uv = region->getUVs();
                for (int j = 0; j < 4; ++j) {
                    int k = (j + 3) % 4 * 2;
                    vertices.push_back({uv[j * 2], uv[j * 2 + 1], uint(weights.size()), 1, tint});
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
            Range r{};
            if (deform)
                r = curves.at(slotName + "/" + a->getName().buffer());
            // A mesh shares a single curve lookup across all its vertex influences.
            if (deform) {
                require(deform->getVertices().size() == r.count && keys[r.start].time == 0,
                        "Unexpected deform timeline");
                for (uint k = 0; k < r.count; k++) {
                    keys[r.start + k].x = float(k);
                    keys[r.start + k].y = 0;
                }
                commands.push_back({4, morphs++, r.start, r.count});
            }
            uint bi = 0, vi = 0, di = 0;
            for (uint j = 0; j < uv.size(); j += 2) {
                uint n = ids.size() ? uint(ids[bi++]) : 1;
                maxWeights = std::max(maxWeights, n);
                vertices.push_back({uv[j], uv[j + 1], uint(weights.size()), n, tint});
                for (uint h = 0; h < n; h++) {
                    Weight w{xy[vi], xy[vi + 1], 1, bone};
                    vi += 2;
                    if (ids.size()) {
                        w.bone = uint(ids[bi++]);
                        w.factor = xy[vi++];
                    }
                    for (uint k = 0; k < r.count; k++) {
                        auto &coords = deform->getVertices()[k];
                        Key key = keys[r.start + k];
                        key.x = coords[di] - (ids.size() ? 0 : w.x);
                        key.y = coords[di + 1] - (ids.size() ? 0 : w.y);
                        if (k == 0)
                            w.deform = {uint(keys.size()), morphs};
                        keys.push_back({0, key.x, key.y});
                    }
                    di += 2;
                    weights.push_back(w);
                }
            }
            require(vi == xy.size() && bi == ids.size(), "Mesh layout mismatch");
            for (uint j = 0; j < tris.size(); j++)
                indices.push_back(static_cast<unsigned short>(base + tris[j]));
        }
        printf("%s walk%s: %zu bones, %u meshes (%u weighted), %zu vertices, %zu influences (max %u), %zu "
               "triangles, %.4fs\n",
               name.c_str(), aim ? " + aim constraints" : "", defs.size(), meshes, weighted, vertices.size(),
               weights.size(), maxWeights, indices.size() / 3, walk->getDuration());
    }

    void validate(Frame f, const World *result, const float *points) {
        double worst = 0, position = 0, vertexError = 0;
        uint samples = std::min(f.count, 10000u);
        std::vector<float> cpu(vertices.size() * 2);
        const char *worstBone = "";
        for (uint n = 0; n < samples; n++) {
            uint id = n * (f.count - 1) / std::max(1u, samples - 1);
            float t = (id * 7919u % 10000u) * 0.0001f + f.seconds * (0.8f + (id % 41) * 0.01f) / f.duration;
            apply((t - floorf(t)) * f.duration);
            auto diff = [](float x, float y) {
                require(std::isfinite(x - y), "Invalid GPU value");
                return std::abs(double(x) - y);
            };
            for (uint i = 0; i < f.bones; i++) {
                auto b = skeleton->getBones()[i];
                auto w = result[id * f.bones + i];
                auto error = std::max(
                    {diff(w.a, b->getA()), diff(w.b, b->getB()), diff(w.c, b->getC()), diff(w.d, b->getD())});
                if (error > worst) {
                    worst = error;
                    worstBone = b->getData().getName().buffer();
                }
                position = std::max({position, diff(w.x, b->getWorldX()), diff(w.y, b->getWorldY())});
            }
            if (n >= 64)
                continue;
            auto &slots = skeleton->getDrawOrder();
            size_t offset = 0;
            for (uint i = 0; i < slots.size(); i++) {
                auto s = slots[i];
                auto a = s->getAttachment();
                if (!a)
                    continue;
                if (a->getRTTI().isExactly(spine::RegionAttachment::rtti)) {
                    static_cast<spine::RegionAttachment *>(a)->computeWorldVertices(s->getBone(), cpu.data(),
                                                                                    offset, 2);
                    offset += 8;
                } else {
                    auto mesh = static_cast<spine::MeshAttachment *>(a);
                    auto length = mesh->getWorldVerticesLength();
                    mesh->computeWorldVertices(*s, 0, length, cpu.data(), offset, 2);
                    offset += length;
                }
            }
            require(offset == cpu.size(), "Attachment count changed");
            for (size_t i = 0; i < offset; i++)
                vertexError = std::max(vertexError, diff(cpu[i], points[n * offset + i]));
        }
        printf(
            "reference: %u matrices, max basis error %.7f (%s), translation %.7f, %zu vertices max error %.7f\n",
            samples * f.bones, worst, worstBone, position, std::min(64u, samples) * vertices.size(), vertexError);
        require(worst < 0.0005 && position < 0.05 && vertexError < 0.05, "GPU/CPU mismatch");
    }
};
ComPtr<ID3DBlob> shader(const char *entry, const char *target) {
    ComPtr<ID3DBlob> code, error;
    auto source = resource(IDR_SHADER, "spine.hlsl");
    HRESULT hr = D3DCompile(source.data(), source.size(), "spine.hlsl", nullptr, nullptr, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &error);
    if (error)
        fprintf(stderr, "%s\n", (char *)error->GetBufferPointer());
    check(hr);
    return code;
}

struct Gpu {
    ComPtr<IDXGIFactory6> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> cs, probe, draw;
    ComPtr<ID3D12DescriptorHeap> srv, rtv;
    ComPtr<ID3D12QueryHeap> queries;
    Resource commands, weights, target, texture, defs, keys, vertices, indices, poses, times;
    UINT64 ticket = 0, hz = 0;
    uint width, height, indexCount;
    Frame frame{};
    Gpu(Model &model, uint count, uint w, uint h) : width(w), height(h), indexCount(uint(model.indices.size())) {
        uint cols = uint(ceil(sqrt(double(count) * w / h * 0.85)));
        cols = std::min(cols, count);
        uint rows = (count + cols - 1) / cols;
        frame = {count,
                 uint(model.defs.size()),
                 cols,
                 rows,
                 0,
                 model.walk->getDuration(),
                 float(w) / cols,
                 float(h) / rows,
                 {},
                 uint(model.commands.size()),
                 uint(model.vertices.size()),
                 uint(model.raptor),
                 model.morphs};
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> adapter;
        check(
            factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
        DXGI_ADAPTER_DESC1 desc{};
        check(adapter->GetDesc1(&desc));
        require(!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE), "Hardware adapter required");
        printf("GPU %ls, %ux%u, %u instances, %ux%u grid, %u triangles\n", desc.Description, w, h, count, cols,
               rows, count * indexCount / 3);
        check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        check(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        check(queue->GetTimestampFrequency(&hz));
        check(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)));
        check(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&cmd)));
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        D3D12_QUERY_HEAP_DESC query{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 3 * maxBatch};
        check(device->CreateQueryHeap(&query, IID_PPV_ARGS(&queries)));
        times = buffer(3 * maxBatch * 8, D3D12_HEAP_TYPE_READBACK);
        pipeline();
        initResources(model);
    }
    void submit() {
        check(cmd->Close());
        ID3D12CommandList *lists[] = {cmd.Get()};
        queue->ExecuteCommandLists(1, lists);
        check(queue->Signal(fence.Get(), ++ticket));
        check(fence->SetEventOnCompletion(ticket, nullptr));
        check(device->GetDeviceRemovedReason());
        check(allocator->Reset());
        check(cmd->Reset(allocator.Get(), nullptr));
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
    void transition(ID3D12Resource *res, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {res, 0, before, after};
        cmd->ResourceBarrier(1, &b);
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
        D3D12_ROOT_PARAMETER params[10]{};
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
        D3D12_ROOT_SIGNATURE_DESC desc{10, params, 1, &sampler};
        ComPtr<ID3DBlob> blob;
        check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
        check(
            device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));
        auto compute = shader("Animate", "cs_5_1"), vs = shader("VS", "vs_5_1"), ps = shader("PS", "ps_5_1");
        D3D12_COMPUTE_PIPELINE_STATE_DESC cp{};
        cp.pRootSignature = root.Get();
        cp.CS = {compute->GetBufferPointer(), compute->GetBufferSize()};
        check(device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&cs)));
        auto test = shader("Probe", "cs_5_1");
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
                                         D3D12_BLEND_SRC_ALPHA,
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
        weights = upload(m.weights.data(), m.weights.size());
        defs = upload(m.defs.data(), m.defs.size());
        keys = upload(m.keys.data(), m.keys.size());
        vertices = upload(m.vertices.data(), m.vertices.size());
        indices = upload(m.indices.data(), m.indices.size());
        poses = buffer(frame.count * (frame.bones + frame.morphs) * sizeof(World), D3D12_HEAP_TYPE_DEFAULT);
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv)));
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&srv)));
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, format, {1, 0}};
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        target = create(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        device->CreateRenderTargetView(target.Get(), nullptr, rtv->GetCPUDescriptorHandleForHeapStart());
        int w, h, n;
        auto png = resource(m.raptor ? IDR_RAPTOR_PNG : IDR_PNG, "atlas PNG");
        auto pixels =
            stbi_load_from_memory(reinterpret_cast<const stbi_uc *>(png.data()), int(png.size()), &w, &h, &n, 4);
        require(pixels && w == 1024 && h == (m.raptor ? 512 : 256), "Invalid atlas image");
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
    void render(float seconds, uint q) {
        frame.seconds = seconds;
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q);
        transition(poses.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetPipelineState(cs.Get());
        cmd->SetComputeRoot32BitConstants(0, frameWords, &frame, 0);
        cmd->SetComputeRootShaderResourceView(1, defs->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(2, keys->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(7, commands->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(5, poses->GetGPUVirtualAddress());
        cmd->Dispatch((frame.count + 63) / 64, 1, 1);
        transition(poses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q + 1);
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
        cmd->DrawIndexedInstanced(indexCount, frame.count, 0, 0, 0);
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, q + 2);
    }
    void validate(Model &m, const char *screenshot) {
        auto sizePoints = 64 * frame.vertexCount * 8;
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
        for (float t : {0.f, 0.371f, 2.25f}) {
            render(t, 0);
            transition(points.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                       D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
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
            transition(poses.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                       D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyResource(matrices.Get(), poses.Get());
            transition(poses.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                       D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            submit();
            void *ptr;
            check(matrices->Map(0, nullptr, &ptr));
            void *xy;
            check(readPoints->Map(0, nullptr, &xy));
            m.validate(frame, static_cast<World *>(ptr), static_cast<float *>(xy));
            readPoints->Unmap(0, nullptr);
            matrices->Unmap(0, nullptr);
        }
        auto capture = [&]() {
            render(2.25f, 0);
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
            auto ptr = capture();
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
        float zoom = std::max(1.f, 12.f / std::min(frame.cw, frame.ch));
        float cw = frame.cw * zoom, ch = frame.ch * zoom;
        uint cols = std::max(1u, uint(width / cw)), rows = std::max(1u, uint(height / ch));
        uint visible = 0;
        for (uint top = 0; top < frame.rows; top += rows) {
            for (uint left = 0; left < frame.columns; left += cols) {
                frame.camera = {zoom, zoom * (1 - 2.f * left / frame.columns) - 1,
                                1 - zoom * (1 - 2.f * top / frame.rows)};
                auto ptr = capture();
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
            render(float(elapsed), 0);
            auto back = backs[chain->GetCurrentBackBufferIndex()].Get();
            transition(target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            transition(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyResource(back, target.Get());
            transition(back, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
            transition(target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            submit();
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
        printf("preview: %u Present calls in %.3f s, %.1f/s, %u occluded\n", frames, elapsed,
               frames / std::max(elapsed, 1e-6), occluded);
        if (IsWindow(window))
            DestroyWindow(window);
    }

    struct Result {
        double animation, draw, total, fps;
    };
    Result benchmark(uint rounds, uint batch) {
        const uint warmup = 96 / batch;
        printf("Frames per submission: %u\n", batch);
        std::vector<double> anim, raster, total;
        Clock::time_point start;
        for (uint r = 0; r < rounds + warmup; r++) {
            if (r == warmup)
                start = Clock::now();
            for (uint i = 0; i < batch; i++)
                render(float(r * batch + i) / 60, 3 * i);
            cmd->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 3 * batch, times.Get(), 0);
            submit();
            if (r < warmup)
                continue;
            void *ptr;
            check(times->Map(0, nullptr, &ptr));
            auto t = static_cast<const UINT64 *>(ptr);
            for (uint i = 0; i < batch * 3; i += 3) {
                anim.push_back((t[i + 1] - t[i]) * 1000.0 / hz);
                raster.push_back((t[i + 2] - t[i + 1]) * 1000.0 / hz);
                total.push_back((t[i + 2] - t[i]) * 1000.0 / hz);
            }
            times->Unmap(0, nullptr);
        }
        double wall = std::chrono::duration<double>(Clock::now() - start).count();
        printf("offscreen: 96 warmup, %zu timed frames, %.3f seconds, %.1f fps\n", total.size(), wall,
               total.size() / wall);
        auto stats = [](const char *name, std::vector<double> &values) {
            std::sort(values.begin(), values.end());
            double mean = std::accumulate(values.begin(), values.end(), 0.) / values.size();
            printf("%s ms: mean %.4f median %.4f p95 %.4f p99 %.4f\n", name, mean, values[values.size() / 2],
                   values[values.size() * 95 / 100], values[values.size() * 99 / 100]);
            return mean;
        };
        return {stats("animation", anim), stats("draw", raster), stats("GPU total", total), total.size() / wall};
    }
};

#include "menu.h"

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
    if (argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--menu-smoke"))
        return Menu{}.run(argc == 2);
    uint count = 100000, w = 1920, h = 1080, rounds = 32, preview = 0, batch = maxBatch;
    std::string selected = "spineboy-ess";
    const char *png = nullptr;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        require(i + 1 < argc, "Missing argument");
        const char *v = argv[++i];
        if (arg == "--count")
            count = std::stoul(v);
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
    bool aim = selected == "spineboy-aim";
    if (aim)
        selected = "spineboy-pro";
    require(selected == "spineboy-ess" || selected == "spineboy-pro" || selected == "raptor-pro", "Unknown model");
    Model model(selected, aim);
    Gpu gpu(model, count, w, h);
    gpu.validate(model, png);
    gpu.benchmark(rounds, batch);
    if (preview)
        gpu.preview(preview);
    return 0;
} catch (const std::exception &e) {
    fprintf(stderr, "ERROR: %s\n", e.what());
    return 1;
}
