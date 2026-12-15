# DX12 重写 Quad，300 万个小方块的实测

2026-12-15，Windows，i7-14700K，Radeon RX 9070，驱动 32.0.32029.2010。MSVC x64 Release，DXC 来自 Windows SDK 10.0.26100.0。

**对于 4K 屏幕上随机分散的 300 万个 2×2 半透明纯色方块，优先选 8 B 数据和 Compute 分桶。** 每帧全量更新，原版 12.60 ms，新路径直接写上传页 1.91 ms，吞吐量约 6.59 倍。如果 CPU 仍从 48 B 数组逐个转换，实测 6.64 ms。能常驻 GPU 且只改变整体位移时，Compute 为 1.47 ms。原版静态常驻 4.80 ms。

需要任意贴图、旋转、亚像素定位或叠加到已有画面时，选 Mesh 路径。16 B 精灵加材质表，全量更新 6.86 ms。这个结果使用一张白图。在 2×2 常驻场景，8 B Mesh 的 4.75 ms 与原版 4.80 ms 差异小于轮次波动。**单靠 Mesh Shader 没有测出稳定的大幅加速。**

## 如何接入

使用 CMake 选项 `XX_DX_VERSION=12`、`XX_ENABLE_MODERN_QUAD=ON`。新模块按需编译，原有 `GameBase::Quad()` 及其默认行为保留。调用者在引擎设备初始化后创建 [ModernQuad](../../include/xx_modern_quad.h)，按设备生命周期复用。它会结束当前引擎 Shader 并立即录制命令。由外层负责每帧提交或 Present。

```cpp
#include <xx_modern_quad.h>

xx::ModernQuad renderer;
renderer.Init(); // 每个设备初始化一次

// 选项一，CPU 原生数据已准备好，内部复制到当前帧上传页
std::vector<xx::TinyQuad> dots{ {0, 0, {128, 0, 0, 192}}, {1, 0, {0, 128, 0, 192}} };
renderer.Draw(dots, xx::TinyPath::Compute, {}, 2);

// 选项二，直接写入映射页，避免临时数组和第二次复制
renderer.DrawGenerated(UINT(dots.size()), xx::TinyPath::Compute,
    [&](std::span<xx::TinyQuad> out) {
        for (size_t i = 0; i < out.size(); ++i) {
            auto q = dots[i];
            q.x += 1;
            out[i] = q;
        }
    });

// 选项三，一次上传，以后只传整体偏移
xx::DX12Buffer resident;
resident.Init(UINT(dots.size() * sizeof(xx::TinyQuad)));
resident.Upload(dots.data(), UINT(dots.size() * sizeof(xx::TinyQuad)));
renderer.Draw(resident, UINT(dots.size()), xx::TinyPath::Compute, {1, 0});
```

上面是三种独立用法。**每次 Compute 调用都从透明黑重新生成整张目标**，空输入也会清屏。一次传全量，避免拆成多次 Compute 绘制。回调中只顺序写满输出，不能保留指针、回读或调用渲染 API。需要覆盖已有画面时，可以用 `TinyPath::Mesh`，也可以先将 Compute 画到独立目标再合成。后者会多一次合成，分层混合时 RGBA8 舍入也可能不同。

精灵路径使用 [QuadMaterial 和 QuadSprite](../../include/xx_modern_quad.h)。下面的 `a` 和 `b` 是两个已有的 `xx::GLTexture`。

```cpp
xx::QuadMaterial materials[]{
    {&a, a.Rect(), 0.5f, 1.f, 0.f, 1.f},
    {&b, {0, 0, 4, 4}, 0.5f, 0.75f, 0.3f, 1.f}
};
xx::QuadSprite sprites[]{
    {{0, 0}, xx::RGBA8_White, 0},
    {{1, 0}, xx::RGBA8_White, 1},
    {{2, 0}, xx::RGBA8_White, 0}
};
renderer.Draw(sprites, materials);
```

支持按调用传入最多 2048 项材质，包含纹理、采样器、UV 矩形、锚点、缩放、弧度和亮度。任意顺序引用，越界材质编号剔除。材质表每次重建，实例也可以通过 `DX12Buffer` 常驻。每个实例保留 FP32 位置、RGBA8 和材质编号。如果 300 万个对象每个都需要独立角度、缩放等属性，此布局不适合直接表示它们。

## 数据与执行路径

- [引擎接入](../../src/xx_modern_quad.inl)沿用现有三帧上传页、描述符页、资源屏障及 Fence。新模块要求 SM 6.6、Resource Binding Tier 3、Mesh Tier 1、WaveOps 且最小波宽 32、原生 16 位运算。缺失时初始化报错。[构建规则](../../cmake/modern-quad.cmake)把 DXIL 嵌入引擎，无需运行时 DXC。
- `TinyQuad` 是左下角有符号 16 位整数坐标和预乘 RGBA8，边长由整批共享，可选 1、2、3、4。使用原生 `int16_t2` 和 `uint16_t4` 读取整数坐标和 UV 矩形。4K 下不把通用位置量化到 FP16。48 B、16 B、8 B 三种格式在 300 万实例时的单帧输入分别为 144、48、24 MB，三槽对应 432、144、72 MB。120 Hz 下 8 B 输入每秒写 2.88 GB。
- [Mesh Shader](../../src/xx_quad_mesh.hlsl)每组 32 个对象，按 wave 内顺序分配实例，使用 `WavePrefixCountBits` 和 `WaveActiveCountBits` 去除离屏和无效对象，紧凑输出四顶点、两三角形。300 万个对象拆成两次顺序 `DispatchMesh`，不按纹理重排透明对象。像素着色器通过 `ResourceDescriptorHeap` 和 `SamplerDescriptorHeap` 逐图元非一致索引。全部可见时仍要处理 600 万个三角形，Wave 剔除几乎没有机会减少工作。
- [Compute 分桶与像素合成](../../src/xx_quad_bins.hlsl)每实例只向其左下角位置插入一次。用逆序编号做 `InterlockedMax`，保留较早的编号，把较晚的对象继续插入后继槽。UAV 屏障和状态转换后，覆盖全屏的单个三角形为每个像素归并可能覆盖它的起点链表。2×2 时只看四个起点。按原始顺序逐层混合，无需为每个小方块生成三角形。
- 直接用 FP32 公式逐层舍入，在本机 2×2 参考图有 312,818 个像素不一致。首个 Compute 调用使用同设备硬件混合绘制两次，生成 4096×2048 RGBA8 查找表。R/G 存两组源颜色，A 存独立的透明度结果，覆盖所有源、目标和 Alpha 字节组合，保留原 Shader 的 RGB 偏置。表占 32 MiB，4K 300 万实例的链表与计数约 59.33 MB，两者合计约 92.88 MB，另计实例、目标和驱动分配。初始化不在稳态计时内。
- 一个 4×4 起点区域超过 64 个实例时，GPU 置溢出标志。全屏阶段输出透明黑，`ExecuteIndirect` 读取同一标志，改由 Mesh 按原顺序重画整批。正常帧间接执行次数为零。这样限制单个链表长度且不丢层，无需 CPU 回读。将前 513 个起点集中在原点，其余分布不变，常驻耗时升至 4.96 ms。经常聚集时建议直接选 Mesh。引擎的 Compute 绘制统计只计全屏三角形，不计 GPU 决定是否执行的间接绘制。
- Compute 要求偶数尺寸、全目标 1:1 视口、RGBA8 UNORM、预乘 Alpha、整数平移、正向 Y、关闭深度、裁剪、面剔除及 MSAA。每帧都处理整张目标，稀少对象或更高分辨率需要重测。Mesh 使用引擎的混合、深度、视口和裁剪状态。

## 2×2 单纹理实测

采用[原基准](dx12_quad_benchmark.cpp)的 `mt19937(77)`、3840×2160 SDR、300 万个随机位置、白图、随机颜色和 192/255 透明度，保留覆盖顺序。原版每批 20 万，共 15 批。原版常驻静止，新常驻传根常量做整体平移。动态测试每帧在 −1、0、+1 像素间改变 X，全部 300 万条都写入。独立位移只做正确性校验，不含粒子模拟。

固定基准主线程到本机逻辑 CPU 6。9 轮，每轮随机排列模式，每模式常驻预热 25 帧后测 144 帧，动态预热 5 帧后测 36 帧。单位为 ms/帧，取各轮均值的中位数。耗时范围也是各轮均值的范围。墙钟包含清屏、生成、上传、绘制、提交、槽复用和轮末 GPU 等待，排除预热、读回、Present、游戏逻辑。GPU 时间戳从清屏前至绘制完成，与 CPU 可重叠。结果仅代表离屏吞吐量。

| 模式 | 输入与处理 | 墙钟 | 范围 | GPU |
|---|---|---:|---:|---:|
| legacy_resident | 原版 48 B 常驻 | 4.80 | 4.49–5.50 | 4.77 |
| mesh_resident | 8 B 常驻，Mesh | 4.75 | 4.07–5.03 | 4.61 |
| compute_resident | 8 B 常驻，Compute | **1.47** | 1.19–1.72 | 1.36 |
| legacy_fill | 原版 48 B 逐批 Fill 再复制 | 12.60 | 11.83–16.02 | 7.40 |
| sprite_fill | 16 B 精灵，CPU 临时数组再复制 | 6.86 | 5.45–6.94 | 6.67 |
| mesh_pack48 | 48 B 转 8 B 再复制，Mesh | 7.19 | 6.33–8.16 | 5.02 |
| mesh_fill | 原生 8 B 再复制，Mesh | 6.17 | 4.45–6.69 | 6.05 |
| compute_pack48 | 48 B 转 8 B 再复制，Compute | 7.50 | 6.39–8.40 | 1.93 |
| compute_direct48 | 48 B 直接转到映射页，Compute | 6.64 | 5.76–8.18 | 1.82 |
| compute_fill | 原生 8 B 再复制，Compute | 3.13 | 2.72–3.75 | 1.90 |
| compute_direct | 原生 8 B 直接写映射页，Compute | **1.91** | 1.64–2.84 | 1.58 |

从旧数组读 144 MB 仍然昂贵。若目标是 120 Hz，8.33 ms 预算下，直接转码仅剩约 1.69 ms，原生紧凑数据直接写入还剩约 6.42 ms。场景的其余开销需另计。系统默认调度另测 5 轮，动态 24 帧、常驻 96 帧，原版 Fill、Compute 直接转码、原生直接写入、Compute 常驻分别为 13.38、6.50、1.71、1.20 ms。

## 尺寸与切换纹理的影响

保持全部左下角位置不变，只改边长，边缘由渲染器裁切。1、3、4 像素边长各测 7 轮，每轮常驻 96 帧、动态 24 帧。2 像素沿用上表。单位 ms/帧。

| 边长 | 非零像素 | 原版常驻 | Mesh 常驻 | Compute 常驻 | Compute 每帧直接写 8 B |
|---|---:|---:|---:|---:|---:|
| 1 | 2,516,808 | 3.77 | 3.39 | 1.05 | 1.85 |
| 2 | 6,338,643 | 4.80 | 4.75 | 1.47 | 1.91 |
| 3 | 7,968,412 | 4.64 | 3.86 | 1.87 | 2.18 |
| 4 | 8,264,079 | 4.69 | 3.98 | 2.74 | 3.13 |

在本机测试的尺寸内，Compute 均领先，尺寸增大时需要归并更多起点，优势缩小。没有测量更大尺寸。

多纹理另用四张 1×1 红、绿、蓝、白纹理循环，交替近邻与线性采样器，2×2 实例常驻。原版按同纹理段提交，16 B 精灵使用两次 Mesh 调度。每次运行附带单白图对照，单位 ms/帧。

| 连续同纹理数量 | 原版绘制次数 | 原版四纹理 | 精灵四纹理 | 原版单白图 | 精灵单白图 |
|---|---:|---:|---:|---:|---:|
| 256，9 轮 × 96 帧 | 11,719 | 2.48 | 4.18 | 4.67 | 4.23 |
| 32，7 轮 × 32 帧 | 93,750 | 20.23 | 5.15 | 5.52 | 5.48 |

每 32 个换图时，精灵路径吞吐量约 3.93 倍。每 256 个换图时，原版更快，GPU 时间戳也较低（2.23 对 3.86 ms）。两次测试同时改变了分批、资源读取和几何生成，无法单独归因于 Bindless 或推导通用切换阈值。单张白图无需逐对象选纹理。

## 复现与校验

在 MSVC x64 开发环境、仓库根目录使用 Ninja。缺少 DXC 搜索路径时可向 CMake 提供 `-DXX_DXC=.../x64/dxc.exe`。所有 EXE 均通过独立不可见桌面启动。固定 CPU 编号仅用于本机对照，省略第三项及后续参数即使用系统默认调度。轮数为 0 时只校验。

```powershell
cmake -S . -B build/quad-modern -G Ninja -DCMAKE_BUILD_TYPE=Release -DXX_DX_VERSION=12 -DXX_ENABLE_MODERN_QUAD=ON
cmake --build build/quad-modern --target dx12_modern_quad_benchmark
$exe = 'build/quad-modern/dx12_modern_quad_benchmark.exe'
$env:XX12_DEBUG = '1'
python tests/phys/run_silent.py --exe $exe --log build/quad-modern/check.log --timeout 60 -- 0 1 6 2 textures 32
Remove-Item Env:XX12_DEBUG
python tests/phys/run_silent.py --exe $exe --log build/quad-modern/perf2.log --timeout 180 -- 9 36 6 2
python tests/phys/run_silent.py --exe $exe --log build/quad-modern/perf-default.log --timeout 180 -- 5 24
foreach ($side in 1,3,4) {
    python tests/phys/run_silent.py --exe $exe --log "build/quad-modern/perf$side.log" --timeout 180 -- 7 24 6 $side sizes
}
python tests/phys/run_silent.py --exe $exe --log build/quad-modern/perf-textures.log --timeout 180 -- 9 24 6 2 textures 256
python tests/phys/run_silent.py --exe $exe --log build/quad-modern/perf-textures32.log --timeout 180 -- 7 8 6 2 textures 32
```

[测试源码](dx12_modern_quad_benchmark.cpp)在计时前读回完整 RGBA8 图像，逐字节对照原版。四种边长、移动和三槽复用、部分裁切、空输入、非整组尾部、513 个起点重叠后恢复、5 万个 Alpha 覆盖 0–255 的对象、两张非白图的旋转和 UV 子矩形、无效材质剔除、混用旧管线均在本机通过。多纹理参数另外校验四张图的 300 万实例。单文件与拆分构建都已用 DX12 调试层校验，性能数据关闭调试层。其他显卡需重新校验图像和性能。
