#pragma once
#include "animation_state.h"
struct Renderer : PlaybackRuntime {
    static constexpr U descriptorCount = 2;
    U count = 0;
    ComPtr<IDXGISwapChain3> chain;
    Resource back[2];
    ComPtr<ID3D12PipelineState> sky;
    bool tearing = false;
    UINT stride = 0;
    ComPtr<ID3D12DescriptorHeap> dsv;
    ComPtr<ID3D12PipelineState> prepass, masked;
    Resource z, cover;
    U coverCount;
    void waitIdle() { flush(); }
    void submit() { PlaybackRuntime::submit(true); }
    meadow::Hud hud;
    Resource font, uiBuffers[depth];
    ComPtr<ID3D12PipelineState> overlay;
    void initUI() {
        overlay = graphicsState(516, 517);
        auto pixels = hud.build();
        constexpr U side = meadow::ATLAS_WIDTH;
        D3D12_RESOURCE_DESC d{
            D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, side, side, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0},
            D3D12_TEXTURE_LAYOUT_UNKNOWN};
        font = create(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        auto stage = upload(pixels.data(), pixels.size());
        D3D12_TEXTURE_COPY_LOCATION src{stage.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint = {0, {d.Format, side, side, 1, side}};
        D3D12_TEXTURE_COPY_LOCATION dst{font.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(font.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        auto cpu = srv->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += stride;
        device->CreateShaderResourceView(font.Get(), nullptr, cpu);
        for (auto &buf : uiBuffers)
            buf = buffer(sizeof(meadow::Quad) * 512, D3D12_HEAP_TYPE_UPLOAD);
        submit();
        waitIdle();
    }
    void drawUI() {
        auto &buf = uiBuffers[current];
        require(hud.items.size() <= 512, "HUD overflow");
        void *dest;
        check(buf->Map(0, nullptr, &dest));
        memcpy(dest, hud.items.data(), hud.items.size() * sizeof(meadow::Quad));
        buf->Unmap(0, nullptr);
        auto gpu = srv->GetGPUDescriptorHandleForHeapStart();
        gpu.ptr += stride;
        cmd->SetPipelineState(overlay.Get());
        cmd->SetGraphicsRootDescriptorTable(6, gpu);
        cmd->SetGraphicsRootShaderResourceView(3, buf->GetGPUVirtualAddress());
        cmd->DrawInstanced(6, U(hud.items.size()), 0, 0);
    }
    Renderer(HWND w, const Scene &scene) : PlaybackRuntime(W, H, U(scene.indices.size())) {
        frame.count = U(scene.plants.size());
        initPlayback();
        pipeline(510, 511, 512, 515);
        sky = graphicsState(513, 514);
        BOOL allow = FALSE;
        tearing =
            SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof allow)) &&
            allow;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = W;
        desc.Height = H;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (tearing)
            desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        ComPtr<IDXGISwapChain1> base;
        check(factory->CreateSwapChainForHwnd(queue.Get(), w, &desc, nullptr, nullptr, &base));
        check(factory->MakeWindowAssociation(w, DXGI_MWA_NO_ALT_ENTER));
        check(base.As(&chain));
        for (U i = 0; i < 2; i++)
            check(chain->GetBuffer(i, IID_PPV_ARGS(&back[i])));
        printf("DX12 SM6 sync=0 tearing=%d keys=%zu\n", int(tearing), scene.keys.size());
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv)));
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, descriptorCount,
                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&srv)));
        stride = device->GetDescriptorHandleIncrementSize(heap.Type);
        D3D12_RESOURCE_DESC d{
            D3D12_RESOURCE_DIMENSION_TEXTURE2D,     0, W, H, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        target = create(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        device->CreateRenderTargetView(target.Get(), nullptr, rtv->GetCPUDescriptorHandleForHeapStart());
        prepass = graphicsState(511, 518, Depth::WriteOpaque);
        masked = graphicsState(511, 512, Depth::Test);
        auto ds = d;
        ds.Format = DXGI_FORMAT_D32_FLOAT;
        ds.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        z = create(ds, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1};
        check(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dsv)));
        device->CreateDepthStencilView(z.Get(), nullptr, dsv->GetCPUDescriptorHandleForHeapStart());
        d.Width = d.Height = 1024;
        d.DepthOrArraySize = 6;
        d.Flags = D3D12_RESOURCE_FLAG_NONE;
        texture = create(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        std::vector<U> rgba(6 * 1024 * 1024);
        for (int i = 0; i < 6; i++) {
            auto png = asset(102 + 3 * i);
            int width, height;
            auto pixels = stbi_load_from_memory((const stbi_uc *)png.data(), int(png.size()), &width, &height,
                                                nullptr, 4);
            require(pixels && width == height && (width == 512 || width == 1024), "Invalid PNG");
            for (int y = 0; y < 1024; y++)
                for (int x = 0; x < 1024; x++)
                    memcpy(&rgba[(i * 1024 + y) * 1024 + x],
                           pixels + 4 * ((y * height / 1024) * width + x * width / 1024), 4);
            stbi_image_free(pixels);
        }
        auto stage = upload(rgba.data(), rgba.size());
        for (U i = 0; i < 6; i++) {
            D3D12_TEXTURE_COPY_LOCATION dst{texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            dst.SubresourceIndex = i;
            D3D12_TEXTURE_COPY_LOCATION src{stage.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint = {UINT64(i) * 4194304, {format, 1024, 1024, 1, 4096}};
            cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        transition(texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        device->CreateShaderResourceView(texture.Get(), nullptr, srv->GetCPUDescriptorHandleForHeapStart());
        defs = upload(scene.joints.data(), scene.joints.size());
        keys = upload(scene.keys.data(), scene.keys.size());
        vertices = upload(scene.verts.data(), scene.verts.size());
        weights = upload(scene.weights.data(), scene.weights.size());
        submit();
        waitIdle();
        initUI();
        update(scene);
    }
    void update(const Scene &s) {
        waitIdle();
        count = frame.count = U(s.plants.size());
        indexCount = U(s.indices.size());
        auto stagedPlants = upload(s.plants.data(), s.plants.size());
        commands = buffer(s.plants.size() * sizeof(Plant), D3D12_HEAP_TYPE_DEFAULT);
        transition(commands.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(commands.Get(), stagedPlants.Get());
        transition(commands.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        poses = buffer(UINT64(s.poses) * sizeof(World), D3D12_HEAP_TYPE_DEFAULT);
        transition(poses.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, poseRead);
        coverCount = U(s.cover.size());
        auto staged = upload(s.cover.data(), coverCount);
        cover = buffer(coverCount * 4, D3D12_HEAP_TYPE_DEFAULT);
        transition(cover.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(cover.Get(), staged.Get());
        transition(cover.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER);
        auto temp = upload(s.indices.data(), s.indices.size());
        indices = buffer(UINT64(indexCount) * 4, D3D12_HEAP_TYPE_DEFAULT);
        transition(indices.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(indices.Get(), temp.Get());
        transition(indices.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER);
        submit();
        waitIdle();
    }
    void animate(float time) {
        frame.elapsed = time;
        PlaybackRuntime::animate();
    }
    void draw(float time, float zoom, bool computeOnly = false, bool useDepth = true) {
        frame.camera.zoom = zoom;
        animate(time);
        if (computeOnly)
            return;
        bindScene();
        cmd->SetGraphicsRootShaderResourceView(7, commands->GetGPUVirtualAddress());
        cmd->SetPipelineState(sky.Get());
        cmd->DrawInstanced(3, 1, 0, 0);
        auto depth = dsv->GetCPUDescriptorHandleForHeapStart();
        auto color = rtv->GetCPUDescriptorHandleForHeapStart();
        // Reuse live poses and the same vertex shader in both passes.
        if (useDepth) {
            cmd->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);
            cmd->OMSetRenderTargets(0, nullptr, FALSE, &depth);
            cmd->SetPipelineState(prepass.Get());
            D3D12_INDEX_BUFFER_VIEW mask{cover->GetGPUVirtualAddress(), coverCount * 4, DXGI_FORMAT_R32_UINT};
            cmd->IASetIndexBuffer(&mask);
            cmd->DrawIndexedInstanced(coverCount, 1, 0, 0, 0);
            cmd->OMSetRenderTargets(1, &color, FALSE, &depth);
            cmd->SetPipelineState(masked.Get());
        } else
            cmd->SetPipelineState(Runtime::draw.Get());
        D3D12_INDEX_BUFFER_VIEW ib{indices->GetGPUVirtualAddress(), indexCount * 4, DXGI_FORMAT_R32_UINT};
        cmd->IASetIndexBuffer(&ib);
        cmd->DrawIndexedInstanced(indexCount, 1, 0, 0, 0);
        if (useDepth)
            cmd->OMSetRenderTargets(1, &color, FALSE, nullptr);
    }
    HRESULT present() {
        auto out = back[chain->GetCurrentBackBufferIndex()].Get();
        transition(out, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
        transition(target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyResource(out, target.Get());
        transition(target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        transition(out, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
        submit();
        auto hr = chain->Present(0, tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
        check(hr);
        return hr;
    }
    template <class T> std::vector<T> read(Resource &src, size_t n) {
        void *ptr;
        check(src->Map(0, nullptr, &ptr));
        auto data = static_cast<T *>(ptr);
        std::vector<T> out(data, data + n);
        D3D12_RANGE empty{};
        src->Unmap(0, &empty);
        return out;
    }
    std::vector<U> capture() {
        auto temp = buffer(W * H * 4, D3D12_HEAP_TYPE_READBACK);
        D3D12_TEXTURE_COPY_LOCATION dst{temp.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dst.PlacedFootprint = {0, {format, W, H, 1, W * 4}};
        D3D12_TEXTURE_COPY_LOCATION src{target.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        transition(target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        transition(target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        submit();
        waitIdle();
        return read<U>(temp, W * H);
    }
    void validate(const Scene &scene) {
        auto saved = commands;
        Frame before = frame;
        for (U i = 0; i < 6; ++i) {
            const Rig &r = scene.rigs[i];
            auto a = asset(100 + i * 3), b = asset(101 + i * 3);
            Atlas atlas(a.data(), int(a.size()), "", nullptr, false);
            SkeletonBinary parser(&atlas);
            std::unique_ptr<SkeletonData> data(
                parser.readSkeletonData((const unsigned char *)b.data(), int(b.size())));
            require(data != nullptr, "CPU reference parse");
            Skeleton sk(data.get());
            auto anim = data->findAnimation("idle");
            Plant plant{0, 0, 1, 0, 1, 1, r.first, r.n, 0, i, r.duration, 1};
            commands = upload(&plant, 1);
            frame.count = 1;
            frame.vertexCount = r.vertexCount;
            frame.clipFirst = r.vertexFirst;
            std::vector<float> times;
            for (int j = 0; j <= 128; j++)
                times.push_back(j * r.duration / 127);
            for (U j = 0; j < r.n; ++j) {
                auto &bone = scene.joints[r.first + j];
                for (auto track : {bone.rotate, bone.translate, bone.scale, bone.shear})
                    for (U k = 0; k < track.count; k++)
                        for (float dt : {-.0001f, 0.f, .0001f})
                            times.push_back(scene.keys[track.start + k].time + dt);
            }
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());
            const UINT64 nb = r.n * sizeof(World), nv = r.vertexCount * 2 * sizeof(float);
            auto output = buffer(nv, D3D12_HEAP_TYPE_DEFAULT);
            auto matrices = buffer(nb * times.size(), D3D12_HEAP_TYPE_READBACK);
            auto points = buffer(nv * times.size(), D3D12_HEAP_TYPE_READBACK);
            for (size_t j = 0; j < times.size(); ++j) {
                animate(times[j]);
                transition(output.Get(),
                           j ? D3D12_RESOURCE_STATE_COPY_SOURCE
                             : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                cmd->SetPipelineState(probe.Get());
                cmd->SetComputeRootShaderResourceView(3, vertices->GetGPUVirtualAddress());
                cmd->SetComputeRootShaderResourceView(4, poses->GetGPUVirtualAddress());
                cmd->SetComputeRootUnorderedAccessView(9, output->GetGPUVirtualAddress());
                cmd->Dispatch((r.vertexCount + 63) / 64, 1, 1);
                transition(output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
                transition(poses.Get(), poseRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
                cmd->CopyBufferRegion(matrices.Get(), j * nb, poses.Get(), 0, nb);
                cmd->CopyBufferRegion(points.Get(), j * nv, output.Get(), 0, nv);
                transition(poses.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, poseRead);
            }
            submit();
            waitIdle();
            auto gpu = read<float>(matrices, times.size() * r.n * 6);
            auto xy = read<float>(points, times.size() * r.vertexCount * 2);
            float basis = 0, pos = 0, vertex = 0;
            auto measure = [](float &peak, float diff) {
                require(std::isfinite(diff), "Nonfinite pose");
                peak = std::max(peak, std::abs(diff));
            };
            std::vector<float> cpu(2 * r.vertexCount);
            for (size_t j = 0; j < times.size(); ++j) {
                float t = times[j] / r.duration;
                sk.setToSetupPose();
                anim->apply(sk, 0, (t - std::floor(t)) * r.duration, false, nullptr, 1, MixBlend_Replace,
                            MixDirection_In);
                sk.updateWorldTransform();
                for (U k = 0; k < r.n; k++) {
                    auto joint = sk.getBones()[k];
                    float ref[] = {joint->getA(), joint->getC(),      joint->getB(),
                                   joint->getD(), joint->getWorldX(), joint->getWorldY()};
                    for (U l = 0; l < 6; ++l)
                        measure(l < 4 ? basis : pos, ref[l] - gpu[(j * r.n + k) * 6 + l]);
                }
                U offset = 0;
                for (U k = 0; k < sk.getDrawOrder().size(); k++) {
                    auto slot = sk.getDrawOrder()[k];
                    auto at = slot->getAttachment();
                    if (!at)
                        continue;
                    require(at->getRTTI().isExactly(MeshAttachment::rtti), "Reference mesh");
                    auto m = static_cast<MeshAttachment *>(at);
                    U n = m->getWorldVerticesLength();
                    require(offset + n <= cpu.size(), "Mesh overflow");
                    m->computeWorldVertices(*slot, 0, n, cpu.data(), offset, 2);
                    offset += n;
                }
                require(offset == cpu.size(), "Reference mesh size");
                for (U k = 0; k < offset; k++)
                    measure(vertex, cpu[k] - xy[j * offset + k]);
            }
            printf("CPU/GPU rig=%u times=%zu bones=%u verts=%u max basis=%.8f position=%.7f vertex=%.7f\n", i,
                   times.size(), r.n, r.vertexCount, basis, pos, vertex);
            require(basis < .0005f && pos < .05f && vertex < .05f, "CPU/GPU regression");
        }
        commands = saved;
        frame = before;
    }
    void verifyDepth(float t, float zoom) {
        draw(t, zoom, false, false);
        auto ref = capture();
        draw(t, zoom);
        auto img = capture();
        int maxDiff = 0;
        U changed = 0;
        for (size_t j = 0; j < ref.size(); j++)
            if (ref[j] != img[j]) {
                ++changed;
                for (int k = 0; k < 32; k += 8)
                    maxDiff = std::max(maxDiff, std::abs(int(ref[j] >> k & 255) - int(img[j] >> k & 255)));
            }
        printf("Occlusion comparison n=%u time=%.3f zoom=%.1f changed=%u maxDiff=%d\n", count, t, zoom, changed,
               maxDiff);
        require(maxDiff <= 1 && changed < W * H / 1000, "Occlusion regression");
    }
    void benchmark() {
        constexpr U n = 256;
        D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS, 1};
        ComPtr<ID3D12QueryHeap> stats;
        check(device->CreateQueryHeap(&q, IID_PPV_ARGS(&stats)));
        auto temp = buffer((n + 1) * 8, D3D12_HEAP_TYPE_READBACK);
        cmd->BeginQuery(stats.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0);
        draw(0, 1);
        cmd->EndQuery(stats.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0);
        cmd->ResolveQueryData(stats.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0, 1, temp.Get(), 0);
        submit();
        waitIdle();
        auto work = read<D3D12_QUERY_DATA_PIPELINE_STATISTICS>(temp, 1)[0];
        printf("IA primitives=%llu CS threads=%llu VS calls=%llu\n", work.IAPrimitives, work.CSInvocations,
               work.VSInvocations);
        printf("depth triangles=%u PS calls=%llu\n", coverCount / 3, work.PSInvocations);
        require(work.IAPrimitives == (indexCount + coverCount) / 3 + 1 &&
                    work.CSInvocations == (count + 63) / 64 * 64,
                "Workload mismatch");
        q = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, n + 1};
        check(device->CreateQueryHeap(&q, IID_PPV_ARGS(&queries)));
        for (bool compute : {false, true}) {
            for (U i = 0; i < 32; i++)
                draw(i / 60.f, 1, compute);
            submit();
            waitIdle();
            auto start = Clock::now();
            cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
            for (U i = 0; i < n; i++) {
                if (i && i % 32 == 0)
                    submit();
                draw((i + 32) / 60.f, 1, compute);
                cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i + 1);
            }
            cmd->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, n + 1, temp.Get(), 0);
            submit();
            waitIdle();
            auto stamps = read<UINT64>(temp, n + 1);
            double wall = std::chrono::duration<double, std::milli>(Clock::now() - start).count() / n;
            std::vector<double> ms;
            for (U i = 0; i < n; i++) {
                require(stamps[i + 1] > stamps[i], "Invalid GPU timestamp");
                ms.push_back((stamps[i + 1] - stamps[i]) * 1000. / hz);
            }
            std::sort(ms.begin(), ms.end());
            double avg = std::accumulate(ms.begin(), ms.end(), 0.) / n;
            printf("bench instances=%u pass=%s frames=%u gpu=%.4f p95=%.4f wall=%.4f gpu_fps=%.1f\n", count,
                   compute ? "animation" : "full", n, avg, ms[n * 95 / 100], wall, 1000 / avg);
        }
    }
};
