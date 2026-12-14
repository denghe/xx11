# xx11 绘制 300 万个小 Quad 的 DX11 / DX12 对照

2026-12-15，Windows，Intel Core i7-14700K，AMD Radeon RX 9070，驱动 32.0.32029.2010。前两次实验使用临时 DX12 渲染管线和当时的 DX11 主渲染器。迁移后引擎使用原生 D3D12，见[主渲染器复测](#主渲染器复测)。

## 新会话先读

**本机每帧重新生成并上传 300 万个实例时，现有 DX11 路径耗时 32.16 ms，DX12 普通 `UPLOAD` 路径耗时 15.73 ms，离屏吞吐量约为原来的 2.04 倍。** 实例常驻显存时分别为 4.66 和 4.50 ms，差值落在轮次波动范围内。能否受益主要取决于每帧需要传多少数据。

第二次实验修正了最初对持久映射的解释。两边都用三帧环形缓冲时，**主要差距出现在 CPU 向映射地址执行 `memcpy` 的阶段**。DX11 每帧映射次数从 15 次减到 1 次，只节省约 0.007 ms 的映射开销。DX12 保持持久映射，改用 CPU 可写的本地显存 `GPU_UPLOAD` 后，复制时间与 DX11 几乎相同。

如果后续目标是 120 FPS，每帧总预算只有 8.33 ms。单看当前 DX12 动态路径仍超出预算。建议先确认哪些字段必须由 CPU 每帧更新，再评估紧凑实例格式、GPU 常驻数据和 DX11 其他上传路径。

## 负载与计时口径

- 3840×2160，SDR RGBA8，300 万个随机分布的 2×2 像素 Quad，零旋转，单张 1×1 白色纹理，随机颜色，Alpha 为 192/255，预乘 Alpha 混合。允许重叠，读回有 6,338,643 个非零像素。
- [Shader_QuadData 与批次上限](../../include/xx_shader_quad.h#L7) 在本次 x64 构建中为 48 B，包含 4 B 对齐填充。每批 20 万个实例，9.6 MB。每帧 15 批共 144 MB，三帧环共 432 MB。60 FPS 需要每秒写入 8.64 GB，120 FPS 需要 17.28 GB，均按十进制计算。
- [Quad 着色器与 Commit](../../src/xx_shader_quad.cpp#L12) 在两条路径使用相同的 HLSL 和输入布局。每批 `DrawInstanced(4, 200000, …)`，三角形带，每帧 1200 万个输入顶点、600 万个三角形。同纹理连续合批才有这里的 15 次绘制。引擎的 `drawVerts += count * 6` 是统计口径。
- 迁移前的 `39a12ad:src/xx_dx11.cpp` 默认每批 `WRITE_DISCARD`、`memcpy`、`Unmap`。实验中的 DX11 环形缓冲改用 `WRITE_NO_OVERWRITE`，按槽使用 `D3D11_QUERY_EVENT`，每帧显式 `Flush`。DX12 持久映射三槽缓冲，按槽使用 Fence。
- “预备好”表示源实例已在普通内存，每帧仍全量复制。“重新 Fill”表示逐批从源数组读取，改变横坐标，调用 `Shader_QuadData::Fill` 写入普通内存临时数组，再复制到映射地址。两端都没有直接向映射地址逐实例 Fill。
- MSVC Release `/O2`。各模式预热，三轮，每轮动态场景 36 帧、常驻场景 144 帧。用连续多帧的墙钟总时间除以帧数，计入清屏、提交、槽复用等待和轮末 GPU 完成等待，取三轮均值的中位数。分项独立取中位数，CPU 与 GPU 可重叠。
- 离屏测试不含 `Present`、窗口合成、游戏逻辑、物理或逐对象调用 `Quad().Draw()` 的开销。帧率按 `1000 / 毫秒` 折算。两次正式测试均在独立不可见桌面退出 0，静态与移动画面跨路径读回逐像素一致。

## 实验一 · 升级的潜在收益

单位为 ms/帧。常驻数据仅在初始化时上传一次。表中模式号对应第一份日志的 `api` 和 `mode`。

| 路径 | 数据常驻 | 预备好，每帧上传 | 重新 Fill 并上传 |
|---|---:|---:|---:|
| DX11 `IMMUTABLE`，模式 0 | 4.66 | — | — |
| DX12 `DEFAULT`，模式 0 | 4.50 | — | — |
| DX11 当前逐批 `DISCARD`，模式 1 | — | 21.99 | 32.16 |
| DX11 三槽 `NO_OVERWRITE`，模式 2 | — | 13.91 | 25.52 |
| DX12 直接从 `UPLOAD` 绘制，模式 1 | — | 7.73 | 15.73 |
| DX12 `UPLOAD` 复制到 `DEFAULT` 再画，模式 2 | — | 13.27 | 16.42 |

重新 Fill 时，当前 DX11、DX11 环形缓冲、DX12 直接读取 `UPLOAD` 分别约为 31、39、64 FPS。以 DX11 环形缓冲为基线，DX12 吞吐量提升约 62%。以当前逐批 `DISCARD` 为基线，提升约 104%。这里同时换了 API 和上传策略。常驻场景三轮分别为 DX11 的 5.39 / 4.66 / 4.44 ms 和 DX12 的 4.50 / 4.99 / 4.40 ms，无法据此认定 DX12 稳定更快。

## 实验二 · 同为三帧环形缓冲，差距在哪里

保持负载、每批复制大小和三槽复用规则一致。DX11 另测先写完全部批次再统一绘制，DX12 增加 `D3D12_HEAP_TYPE_GPU_UPLOAD` 对照。下表为源数据预备好时的 ms/帧，Map 和 Unmap 仅统计实例缓冲。

| 路径与诊断日志模式 | Map + Unmap | memcpy | 含绘制总耗时 |
|---|---:|---:|---:|
| DX11 `2`，映射 15 次，逐批绘制 | 0.00900 | 13.66 | 14.00 |
| DX11 `4`，映射 15 次，统一绘制 | 0.00846 | 13.71 | 14.04 |
| DX11 `3`，映射 1 次，统一绘制 | 0.00167 | 13.65 | 13.97 |
| DX12 `1`，持久映射 `UPLOAD` | 0 | 7.36 | 7.60 |
| DX12 `3`，持久映射 `GPU_UPLOAD` | 0 | 13.59 | 13.85 |

上述路径每帧复用旧槽的等待中位数都低于 0.001 ms。每帧重新 Fill 后，同一批源数据刚写入临时数组，复制耗时也会变化。该组独立测量如下。

| 重新 Fill 并绘制 | memcpy（ms） | 总耗时（ms） |
|---|---:|---:|
| DX11 逐批映射、逐批绘制 | 13.70 | 26.23 |
| DX11 逐批映射、统一绘制 | 13.72 | 25.69 |
| DX11 每帧映射一次 | 13.64 | 25.28 |
| DX12 `UPLOAD` | 4.11 | 16.72 |
| DX12 `GPU_UPLOAD` | 13.67 | 25.95 |

再关闭全部 Quad 绘制，仍保留清屏、提交和同步。仅取每帧 15 次 `memcpy` 的合计时间，用 144 MB 除以该时间计算有效带宽。

| 无 Quad 绘制 | memcpy（ms） | CPU 有效复制带宽（GB/s） |
|---|---:|---:|
| DX11 单次映射 | 13.66 | 10.54 |
| DX12 `UPLOAD` | 6.59 | 21.85 |
| DX12 `GPU_UPLOAD` | 13.75 | 10.47 |

### 内存位置的证据和解释边界

`IDXGIAdapter3::QueryVideoMemoryInfo` 记录了进程在两个内存段的用量。DX11 首次绘制还会分配其他资源，因此用释放缓冲前后的差额判断其位置。

| 操作 | 本地段变化 | 非本地段变化 |
|---|---:|---:|
| 创建并写入 DX12 `UPLOAD` | 0 MB | +432.00 MB |
| 创建并写入 DX12 `GPU_UPLOAD` | +432.02 MB | 0 MB |
| 释放 DX11 动态环形缓冲 | 1444.73 → 1012.72 MB | 584.06 → 584.06 MB |

三种映射的 `VirtualQuery` 均返回 `0x404`，即 `PAGE_READWRITE | PAGE_WRITECOMBINE`。页保护属性本身无法判断物理位置。进程内存段变化、无绘制复制带宽和 DX12 更换堆类型的对照，共同支持本机 DX11 环形缓冲位于本地显存的推断。这里没有直接测量 PCIe 总线流量或单个资源的物理地址。

在这块独显上，普通 `UPLOAD` 允许 CPU 先写系统内存，随后 GPU 跨 PCIe 读取，读写可跨帧重叠。`GPU_UPLOAD` 让 CPU 向本地显存写入，GPU 再从本地读取。每帧全量更新、每份数据只绘制一次时，前一种方式在本机更快。换驱动、硬件、缓冲大小、复用次数或使用统一内存架构后需要重测。

DX11 的 `NO_OVERWRITE` 要求应用避开 GPU 仍在读取的区间，[Unmap 后指针失效](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-unmap)。[DX12 Map](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12resource-map) 允许持久映射，应用仍要保证写入完成并安全复用槽。DX11 动态顶点缓冲由驱动选择内存放置，缺少与 [DX12 堆类型](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_heap_type) 等价的显式选择。`GPU_UPLOAD` 需要查询 `D3D12_FEATURE_DATA_D3D12_OPTIONS16::GPUUploadHeapSupported`。

## 继续实验

1. 如果每帧必须由 CPU 更新，先测 16 B 的 `float2 pos + RGBA8 + uint16 size + uint16 texId`，固定尺寸可测 12 B，允许 16 位屏幕坐标时可测 8 B。每帧数据量分别为 48、36、24 MB。它们会牺牲部分通用精灵功能，帧率收益尚未实测。
2. 若大部分属性不变，分离动态与静态字段，复用 GPU 常驻实例。位置能由 GPU 计算时，可在 DX11 用 Compute Shader、StructuredBuffer 和 `DrawInstancedIndirect` 验证。参考 [phys 的 GPU 优化记录](../phys/COMPUTE_PERFORMANCE.md)。
3. 若要保留 DX11 和 48 B 格式，可对照 `STAGING` 加 `CopySubresourceRegion`、`DEFAULT` 加 `UpdateSubresource`、三个独立缓冲和不同缓冲大小。记录本地与非本地用量、复制、等待及完整吞吐量。额外复制可能抵消收益，这些方案尚未验证。
4. 若要决定是否迁移整个后端，补测真实场景的纹理切换、遮挡、更新比例、CPU 逻辑和 `Present`，并在其他 GPU 上验证。已有 [50 万个 1×1 Quad 的 DX11 上传基准](DX11_UPLOAD_RING_BENCHMARK.md) 可作参考，其负载和计时边界不同。

## 历史临时实验的文件位置

下述临时程序依赖迁移前的 DX11 API 和原始 HLSL 文件位置。仅在 `39a12ad` 的源码及匹配的构建目录下运行。新版引擎的复测使用下文 CMake 目标。

两个临时目录都在 Git 忽略的 `build/` 下，各自含 `main.cpp`、`twelve.h`、`build.py`、`cmp.exe`、`rounds.log`。本文保留关键数据，清理构建目录或换机器后，临时源码与日志可能不在。仓库中现有的 `d3d11_upload_ring_benchmark.cpp` 仅覆盖 DX11，默认不支持本次 300 万实例的完整对照。

若临时程序仍在，从仓库根目录通过 [静默启动器](../phys/run_silent.py) 运行。参数 `3 36` 表示三轮、每轮 36 个动态样本。以下命令将新结果写入 `rerun.log`，保留原始日志。

```powershell
python tests/phys/run_silent.py --exe build/dxcmp3m/cmp.exe --log build/dxcmp3m/rerun.log --timeout 90 -- 3 36
python tests/phys/run_silent.py --exe build/dxcmp3m-diag/cmp.exe --log build/dxcmp3m-diag/rerun.log --timeout 90 -- 3 36
```

重新编译需要 MSVC、Windows SDK 和 `cmake-build-release` 的 Ninja 构建配置及依赖。第一份 `build/dxcmp3m/build.py` 链接已有 `xx.lib`，先确保它和当前头文件一致。诊断初次启动曾因旧库和头文件布局不匹配出现 `0xC0000005`，改为用当前源码单独编译 `xx.obj` 后通过。优先用 `python -B build/dxcmp3m-diag/build.py` 构建诊断版。程序运行时从 `src/xx_shader_quad.cpp` 读取 HLSL，若着色器或实例布局变化，两端需要同步重建并重新校验画面。

## 主渲染器复测

2026-12-15，同机。迁移前使用 `39a12ad` 的引擎和实验一的 DX11 测试代码，迁移后使用 [dx12_quad_benchmark.cpp](dx12_quad_benchmark.cpp) 调用[正式后端](../../src/xx_dx12.cpp)。两端基准与引擎均使用 MSVC `/O2 /GL` 和 `/LTCG`，关闭调试层。分别运行两个程序，每个程序测五轮，表中为各轮平均 ms/帧的中位数。每轮动态 36 帧，常驻 144 帧。保留清屏、提交、槽复用和轮末等待，排除读回与 Present。仍使用 48 B 实例和相同的 [Quad HLSL](../../src/xx_shader_quad_hlsl.h)。

| 主线程调度 | 负载 | DX11 | DX12 | DX12 吞吐倍率 |
|---|---|---:|---:|---:|
| 系统默认 | 显存常驻 | 4.56 | 4.79 | 0.95× |
| 系统默认 | 预备好并上传 | 26.90 | 15.92 | 1.69× |
| 系统默认 | 重新 Fill 并上传 | 43.85 | 26.28 | 1.67× |
| 固定同一性能核 | 显存常驻 | 4.65 | 4.78 | 0.97× |
| 固定同一性能核 | 预备好并上传 | 23.13 | 7.84 | 2.95× |
| 固定同一性能核 | 重新 Fill 并上传 | 32.16 | 13.62 | 2.36× |

默认调度下波动明显。DX12 重新 Fill 在先前三轮中为 13.56、13.02、26.21 ms，五轮中为 13.52、13.47、26.37、26.28、27.24 ms。额外对照只在临时测试程序入口用 `SetThreadAffinityMask(GetCurrentThread(), 1ull << 6)` 将两边主线程限制到本机逻辑 CPU 6，DX11 范围 31.02–34.10 ms，DX12 范围 12.86–13.80 ms。该结果不能单独确定波动原因。引擎和仓库内基准均不修改线程亲和性。动态场景有明显收益，常驻场景未见提速。即使固定性能核，全量 Fill 仍超过 120 FPS 的 8.33 ms 预算。

两组测试都对静态和横移一像素的完整 RGBA8 画面做了跨 API 比较，每张 33,177,600 字节完全一致，静态非零像素 6,338,643。日志在本机 `build/dx12-check/` 的 `dx11-five.log`、`dx12-five.log`、`pin11.log` 和 `pin12.log`。另用 [FBX 回归工具](FBX_REGRESSION.md) 对照 16 组图像，所有通道逐字节相同。

### 复测当前引擎

在 MSVC x64 开发环境中使用仓库根目录的 Ninja Release 配置。最后一个参数是可选的已有输出目录，提供时会写出 `dx12.rgba` 和 `dx12-moved.rgba`。基准自动检查三条路径的静态读回、三槽环绕和移动帧变化。跨 API 比较另需旧版读回。

```powershell
cmake --build cmake-build-release --target dx12_quad_benchmark
python tests/phys/run_silent.py --exe cmake-build-release/dx12_quad_benchmark.exe --log build/dx12-quad.log --timeout 90 -- 5 36 "$PWD/build"
```

### 接口变更

Windows 引擎与示例使用 [xx_dx12.h](../../include/xx_dx12.h)，需要支持 D3D12 的硬件和驱动，最低功能级别 11.0。原 `DX11*` 底层接口已移除。使用 `GameBase`、`Quad()`、`FrameBuffer` 的上层绘制方式保留。历史 DX11 上传诊断独立创建 D3D11 设备，仅该测试链接 `d3d11.lib`。

- `UpdateInstances` 从普通内存复制到持久映射的普通 `UPLOAD` 页并直接绘制。三槽分别跟踪分配器、上传页、描述符和在途资源。跨帧沿用的绑定会保留对应页，复用槽前等待其 Fence。
- 多帧复用的实例可用 `DX12Buffer::Init/Upload` 一次写入 `DEFAULT`，再调用 `SetInstanceBuffer(buffer, firstInstance)` 选择批次。频繁更新的数据仍建议先测 `UpdateInstances`。
- `DX12Present()` 自动提交，离屏循环每帧调用 `DX12Submit()`。`DX12WaitIdle()` 和 `Read()` 会等待 GPU。交换链纹理的副本应在尺寸或输出模式变化前释放。
- 可在有 Windows 图形工具的环境中设置 `XX12_DEBUG=1` 开启调试层。运行性能基准前移除该环境变量。不同清屏颜色在部分测试中会触发性能提示 820。
