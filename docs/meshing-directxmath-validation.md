**meshing DirectXMath 接入与验证记录**

2026-12-09。已完成右手相机矩阵迁移和 chunk 视锥剔除；独立测试、真实 D3D11 GPU
读回及可见窗口自动编辑运行通过。剔除开关对照画面完全一致。相机库替换与旧版相比有少量
浮点舍入造成的棋盘/线框边缘像素差异，下面分别记录。

实现入口为 [voxel_camera.h](../examples/meshing/src/voxel_camera.h) 和
[voxel_renderer.cpp](../examples/meshing/src/voxel_renderer.cpp)。meshing 示例使用子模块的
`DirectXMath` INTERFACE target，纯 CPU chunk/map/mesher 和 enkiTS 调度模块仍独立于该依赖。
顶点格式继续为 36 字节。矩阵存储为 `XMFLOAT4X4`，常量缓冲仍为 80/16 字节，已加布局断言。

相机使用 `XMMatrixLookAtRH`、`XMMatrixPerspectiveFovRH` 和 `XMMatrixMultiply`，
延续行向量 `view * projection`、D3D 0～1 深度与 shader 的 `row_major`，无需转置。
保留长度 `< 1e-6`、无效 up/视线及参数检查，并保留极小 near/far 间隔的投影兼容分支。
Debug `/fp:fast` 回归还发现旧 near 参数比较可能放过 NaN，新实现补了显式有限值检查。

剔除使用 `XMPlaneNormalize` 和 `DirectXCollision.h` 中的 `DirectX::BoundingBox::ContainedBy`。
与原评估中的逆投影方案相比，实际实现直接从**上传的同一份 VP** 提取六个 D3D clip 平面，
省去 inverse(projection)/inverse(view)，也避免 far/near 比较大时反推远平面的误差。
平面向外留出浮点余量；遇到退化或非有限平面则保守地保留 chunk。
完整 32³ chunk 包围盒兼容编辑期间仍显示的旧 GPU 网格。

剔除只发生在 Draw 前。`Rebuild` 先正常领取、验收及上传结果，再继续提交后台任务；
相机或可见性变化不使网格失效。enkiTS 的独占快照、修订号验收、取消、退出 join 和 GPU
资源生命周期路径没有改动。界面新增 `Culled`，`Vertices` 显示实际绘制 / 全部驻留顶点数。

验证环境为 Windows x64、MSVC 19.52 / Visual Studio 18 2026、Windows SDK 10.0.26100.0、
NVIDIA GeForce RTX 4060 Laptop GPU、D3D feature level 11.1。

| 验证 | 结果 |
| --- | --- |
| 示例 Debug / Release 构建 | 通过；显式使用 UTF-8 编译第三方数学头文件 |
| `meshing_cpu` | Debug / Release 通过，保留逐单位材料面 oracle、绕序和跨 chunk 编辑检查 |
| `meshing_async` | Debug / Release 通过，保留实际 enkiTS 工作线程、过期版本、取消和退出检查 |
| 新增 `meshing_camera` | Debug / Release 通过，使用与示例一致的 `/fp:fast`；独立旧标量算法对照 1,059 组相机、50,832 个矩阵分量、29,652 个 clip 分量；检查 52 个非法输入、45,167 个包围盒 |
| 现有 GPU smoke | Debug / Release 通过：六方向亮度、深度遮挡、线框、缩放、UI 状态恢复、旧网格保留、过期结果、世界替换和带任务析构 |
| 新增剔除 GPU 检查 | 两种构建均通过：7 个视角 × 实体/线框，共 14 组开关剔除的 RGBA 全像素相等断言；另有屏外编辑、过期结果及重新转回视角检查 |
| 构建间画面对比 | 新版 Debug / Release 的 34 张固定画面全部逐像素一致 |
| 可见窗口 | Release `--sdr --vsync --auto-edit --seconds 4` 正常退出；连续编辑时累计过期丢弃增长，并观察到任务清空及后续再次提交 |

数值对照包含宽高比 1/16384～16384、FOV 接近允许边界、六方向/非默认 up、随机相机、
最小可表示 near/far 间隔，以及 near/far/四侧平面接触、相机在 chunk 内等情况。
Release 最大归一化矩阵误差 `|Δ|/(1+max(|old|,|new|))` 为 `2.57e-5`；
极端投影的绝对值很大，应同时看条件化误差。所有结果低于测试的 `5e-5` 筛查阈值。
独立八角点 clip oracle 验证剔除安全性，不复用库的平面/AABB 算法。

旧版相机与新版的 17 张共同画面对比通过。差异如下，其余 13 张完全相同：

| 画面 | 不同像素 / 总像素 | 平均绝对通道误差（0～255） | 最大通道误差 |
| --- | --- | --- | --- |
| 原 64³ 丘陵 | 1 / 256,000 | 0.000223 | 57 |
| 原线框 | 3 / 256,000 | 0.000012 | 1 |
| 256×128×256 全图 | 6 / 256,000 | 0.001422 | 77 |
| 256×128×256 局部 | 106 / 256,000 | 0.025301 | 77 |

已查看[画面对照图](../build/meshing-directxmath/image-comparison.png)：每行从左到右为旧版、
新版和放大 8 倍的差异，上中下分别为全图、局部和线框。差异集中于棋盘/线框边缘，
未见构图、轮廓、深度或面方向变化。迁移后的同一矩阵下，剔除开关仍要求完全一致，
不使用上述误差阈值放过误剔除。

性能使用固定 256×128×256 地形、640×400 离屏目标，先等待构网及上传完成。
每个模式 7 批、每批 20 帧；剔除开关交错并轮换顺序，每批前预热并排空 GPU 队列。
正式采样时没有并行构建或其他本任务的 GPU 测试。以下为 Release 每帧中位数：

| 视角 | 实现 / 剔除 | chunk Draw | 绘制顶点 | CPU Render（ms） | GPU 批次跨度 / 帧（ms） |
| --- | --- | --- | --- | --- | --- |
| 全图 | 旧版 | 122 | 215,790 | 0.01922 | 0.78904 |
| 全图 | DirectXMath / 关 | 122 | 215,790 | 0.02332 | 0.76442 |
| 全图 | DirectXMath / 开 | 122 | 215,790 | 0.02731 | 0.76989 |
| 局部飞行 | 旧版 | 122 | 215,790 | 0.01801 | 0.77696 |
| 局部飞行 | DirectXMath / 关 | 122 | 215,790 | 0.02341 | 0.81526 |
| 局部飞行 | DirectXMath / 开 | 49 | 87,606 | 0.01981 | 0.04905 |
| 背对地图 | 旧版 | 122 | 215,790 | 0.02118 | 0.75135 |
| 背对地图 | DirectXMath / 关 | 122 | 215,790 | 0.02542 | 0.79334 |
| 背对地图 | DirectXMath / 开 | 0 | 0 | 0.01247 | 0.00077 |

固定相机位置/目标：全图 `(368,250,368) → (128,28,128)`；
局部 `(128,70,128) → (128,24,240)`；背对 `(368,250,368) → (600,350,600)`。
共同参数为 FOV 60°、near 0.1、far 2000、up `(0,1,0)`。

在同一新版二进制内，局部剔除使 Draw 减少 59.8%、顶点提交减少 59.4%，
GPU 批次跨度从 0.815 ms 降到 0.049 ms。全图没有可剔除 chunk，GPU 基本持平，
CPU 增加约 0.004 ms 的剔除开销。旧版与新版关闭剔除的 CPU 差值也只有数微秒，
本次结果不支持把数学库替换单独描述为 FPS 提升。

CPU 计时覆盖 `Render`（含每帧相机、状态保存/恢复、常量更新与绘制），不含构网、顶点缓冲上传、
画面读回或 query 等待。GPU timestamp 是 20 帧命令在 GPU 时间轴上的整段跨度，
可能包含等待 CPU 提交的间隙，不能视为纯 shader 执行时间。两者均不包含 Present、
最终 UI/合成及完整窗口帧。该结果只代表这台机器和固定场景，不可直接换算成整程序 FPS。

旧版性能使用改动前保存的 `voxel_renderer.cpp`，与新版共用同一 smoke/基准工具。
旧源只适配了新增但不使用的 Render 布尔参数；定义 `MESHING_LEGACY_RENDERER` 跳过新版
剔除专用检查和统计。旧矩阵、提交、异步和上传路径保持原样。原始旧文件 SHA-256 为
`5DF85F05683F9B5DA45CB12715BF21AA9F67D30BDB31F1D772E08D2880ACAFF4`，保存在
`build/meshing-directxmath/legacy_original.cpp`。用于旧版采样的临时 CMake 注入已从当前构建配置清除。

原始产物均位于 `build/meshing-directxmath/`：

- [旧版采样](../build/meshing-directxmath/legacy-release/culling-benchmark.csv)、[GPU/配置](../build/meshing-directxmath/legacy-release/benchmark-info.txt)。
- [新版 Release 采样](../build/meshing-directxmath/current-release/culling-benchmark.csv)、[Debug 采样](../build/meshing-directxmath/current-debug/culling-benchmark.csv)。
- [新旧画面误差](../build/meshing-directxmath/image-comparison.csv)、[Debug/Release 画面误差](../build/meshing-directxmath/debug-release-image-comparison.csv)。
- [Debug 测试日志](../build/meshing-directxmath/ctest-debug.log)、[Release 测试日志](../build/meshing-directxmath/ctest-release.log)。
- `legacy-release/`、`current-release/`、`current-debug/` 中的固定相机 PPM 和 GPU 元信息；
  完整 smoke 输出为同级的 `legacy-release.log`、`current-release.log`、`current-debug.log`。

从仓库根目录复查当前实现：

```powershell
cmake -S examples/meshing -B build/meshing -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing --config Release --target examples_meshing --parallel 4
& .\build\meshing\Release\examples_meshing.exe --smoke C:/Codes/xx11/build/meshing-verify

cmake -S tests/meshing -B build/meshing-cpu -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing-cpu --config Release --parallel 4
ctest --test-dir build/meshing-cpu -C Release --output-on-failure

python tests/meshing/compare_meshing_captures.py `
    build/meshing-directxmath/legacy-release build/meshing-directxmath/current-release `
    --output build/meshing-directxmath/image-comparison.csv
```

Debug 使用相同命令切换配置。`--smoke` 中开关剔除是渲染器的验证入口；正常演示默认启用，
不改变现有按键和编辑操作。
