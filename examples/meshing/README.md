# Voxel meshing demo

原 `C:\Codes\meshing` 演示的原生 C++ / D3D11 迁移版本。启动后直接显示
4096×512×4096 正弦丘陵，使用 32³ chunk、byte 材料、不透明可见面和六方向贪心矩形合并。
不依赖 .NET、Silk.NET 或 OpenGL。

## 构建和运行

在仓库根目录使用支持 C++23 的 MSVC 和 CMake 4.0 以上版本：

```powershell
cmake -S examples/meshing -B build/meshing -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing --config Release --target examples_meshing --parallel 4
& .\build\meshing\Release\examples_meshing.exe --vsync
```

资源在构建后复制到可执行文件旁的 `res/`，可从仓库根目录或可执行文件目录启动。
CLion 也可将本目录作为 CMake 项目，运行 `examples_meshing`。

| 操作 | 效果 |
| --- | --- |
| W / A / S / D | 前后与横向移动 |
| Q / E | 下降 / 上升 |
| Shift | 加速 |
| 按住鼠标右键拖动，或方向键 | 调整视角 |
| 滚轮 | 调整移动速度 |
| R | 重置视角和速度 |
| Space | 切换三角形线框 |
| T | 增删地图中央跨越 X/Y/Z chunk 接缝的塔柱，验证动态重建 |
| F / Auto edit 按钮 | 开关自动连续编辑；默认关闭 |
| Esc | 返回菜单；菜单中退出 |
| Alt + Enter | 切换窗口 / 无边框模式 |

可选参数：`--sdr`、`--hdr`、`--auto`、`--vsync`、`--wireframe`、`--auto-edit`、`--seconds N`。
`--help` 显示完整说明。默认保留当前框架的自动输出模式；离屏场景为 SDR，
由现有合成器适配 SDR/HDR 输出。`--auto-edit` 启动时开启自动编辑；`--auto` 仍表示自动选择输出模式。

地图包含 128×16×128 个 chunk 槽位，丘陵高度约 8～52，初始视角覆盖全图。
相机裁剪距离及默认移动速度随地图宽度缩放；空中 chunk 按需分配，初始地形占用约 1 GiB CPU 内存。
首次生成地形和后台构网需要更多时间；程序会批量提交构网任务并按帧限制 GPU 上传，进度可查看 `Pending chunks`。
无窗口加载基准可使用 `--load-benchmark`，它不会调用 Present 或受显示器刷新率限制。
开启自动编辑后，程序轮流增删分布在 127×127 个接缝交点上的塔群，每秒约五次编辑。
每次先把一排塔柱改成中间宽度，下一帧再扩大或删除，随后移到下一排。
这些连续的真实编辑会使已提交快照过期，同时留出时间显示最新网格。
关闭自动编辑会完成当前编辑的最终状态；剩余后台任务完成后，待处理数应降到零。
中央交点留给 T 键单独控制，自动编辑覆盖其余 16128 处接缝塔柱。

## 实现与修复

- `voxel_chunk`、`voxel_map`、`voxel_mesher` 仅依赖标准 C++，可单独测试。
  使用每片 1 KiB mask 和按需增长的顶点容器，替代原固定的大型临时数组。
- 所有候选面按当前体素坐标采样邻居，修复原算法六方向扩展时的跨 chunk 遮挡问题。
- 世界编辑通过 `Map::SetVoxel`：只在实际变化时标记自身及受影响邻居，
  同时维护精确的列 min/max 高度并递增构网修订号。新建 chunk 和构网选项变化
  同样使相关网格失效；无变化的写入不递增修订号。
- 地图尺寸须为 32 的正整数倍，每轴不超过 4096；使用紧凑槽位和按需 chunk 分配。
- 渲染器共享 HLSL 管线，每个 chunk 保留独立顶点缓冲。enkiTS 在后台构网，
  渲染线程验收并上传当前版本后清除 dirty；空结果移除旧网格，静态帧不重建或重传。
  CPU/GPU 资源由 RAII 管理。
- 相机使用 DirectXMath 的右手 LookAt、透视及矩阵乘法；保持 `view * projection`、
  HLSL `row_major` 和 D3D 0～1 深度约定，上传时无需转置。
- 每帧直接从上传的 VP 提取六个裁剪平面，以 DirectXCollision 的 `BoundingBox::ContainedBy`
  保守判断完整 32³ chunk 包围盒，省去视野外非空网格的绘制。平面向外保留浮点误差余量；
  无法可靠提取平面时保留绘制。此路径无需计算 inverse(projection)，避免近远距离比很大时
  由投影逆矩阵重建视锥造成远平面误差。
- 专用颜色/深度目标负责遮挡、背面剔除和线框；恢复调用方状态后显示现有 UI。

后台任务独占中心 chunk 和六个邻接面快照，每份约 40 KiB，结果携带唯一世界 ID、
chunk 槽位和修订号。编辑期间到达的过期结果直接丢弃；待新结果上传期间保留旧 GPU
网格，构网或上传失败保留 dirty 并重试。所有 D3D11 操作均在渲染线程执行。
视锥判断仅影响 Draw：视野外的后台任务仍正常提交、验收和上传，相机移动不使网格 dirty。
包围盒始终覆盖整个 chunk，兼容编辑期间仍显示旧 GPU 网格的情况；此判断不提供遮挡剔除。

工作线程数默认为硬件线程数减一，限制在 1～4；使用仅绑定工作线程的 enkiTS
`IPinnedTask`，避免普通任务队列满时在提交线程执行构网。每个工作线程最多排队 16 个任务，
限制快照和结果数量。输出容器按槽位复用，单槽最多缓存 2 MiB，空闲缓存合计最多 8 MiB；
超限输出在领取后释放。退出时先取消、
排空并等待线程结束，再释放任务和 GPU 资源；已开始的单个 chunk 构网会正常完成，
未开始的取消任务跳过。

UI 的 `Chunks` 显示实际绘制数 / 已分配 chunk 数，`Culled` 是本帧被视锥排除的非空驻留 GPU
网格数；尚无网格或网格为空的 chunk 不计入 `Culled`。`Vertices` 显示实际绘制顶点数 /
全部驻留 GPU 网格顶点数，因此转动相机可改变前者，后者由构网结果决定。
`Tasks` 显示当前在途任务数 / 容量，包括正在执行和已完成待领取的任务；
`Pending chunks` 表示尚未上传当前版本的 chunk 数，可超过任务容量。
`Discarded (total)` 是渲染器存活期间累计丢弃的过期或已取消结果数，返回菜单后重新进入会归零。
计数逐帧累计，界面定期刷新；扩大地图后的首轮构网也会使待处理计数暂时升高。
`Mesh` 为本次领取的后台任务执行耗时之和，可能含过期任务；`Upload` 为渲染线程上传耗时，
不能将前者视作单帧停顿。
当前范围不包含后台流式世界、透明体素、AO、LOD、碰撞或存档。

## 验证

独立测试入口包括纯 CPU 对照、实际 enkiTS 工作线程及无需窗口的相机数学测试。CPU 测试以逐体素逐面的
参照实现核对有向材料面集合，并检查重复覆盖、绕序、六方向边界反例、棋盘、多材料、
随机多 chunk、重复编辑、高度图和尺寸限制；实时地图与快照输出均与独立参照核对：

```powershell
cmake -S tests/meshing -B build/meshing-cpu -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing-cpu --config Release --parallel 4
ctest --test-dir build/meshing-cpu -C Release --output-on-failure
& .\build\meshing-cpu\Release\meshing_cpu_benchmark.exe
```

异步测试覆盖快照独立性、任务容量、构网线程、六面编辑及选项变更后的结果失效、
同地址世界替换、世界移动、异常与重试，以及任务运行时取消、关闭和析构。
本轮新增的 `meshing_camera` 以迁移前的独立标量实现对照矩阵及投影坐标，检查退化输入和
near/far 小间隔兼容，并以八个包围盒角点的 D3D clip 不等式作为独立剔除参照。

GPU 检查使用隐藏窗口及真实 D3D11 读回，输出 PPM 图像：

```powershell
& .\build\meshing\Release\examples_meshing.exe --smoke C:/Codes/xx11/build/meshing-smoke
```

首次加载基准：

```powershell
& .\build\meshing\Release\examples_meshing.exe --load-benchmark C:/Codes/xx11/build/meshing-load
```

本机 Release 结果为高度图初始化约 433 ms、全图构网和上传约 8.3 s；旧的逐体素初始化约 3.2 s。
普通窗口默认关闭垂直同步；只有显式传入 `--vsync` 时，Present 才会等待显示器刷新率。

检查静态 chunk 缓冲保留、线框差异、边界反复编辑、目标缩放、六面亮度和剔除、
近远深度遮挡、嵌套离屏绘制后的 UI 状态恢复，以及全部删除后清除旧网格。
异步路径还检查首帧延后生成、等待期间保留旧显示、丢弃编辑期间的过期结果、
存在任务时替换世界，以及反复带任务退出渲染器。原有异步 GPU 读回检查在此前已通过 Debug/Release。

本轮 `--smoke` 另外检查七种固定相机、实体及线框共 14 组剔除开/关画面逐像素完全相同，
涵盖正面、侧面、背后、内部、近远及侧平面相交；检查绘制量统计、相机移动不重建，以及
视野外连续编辑的过期结果丢弃和最终上传。

同一次运行保留固定的 256×128×256 回归地图，为全图、内部局部及背对地图三种视角输出固定相机 PPM、
`benchmark-info.txt` 和 `culling-benchmark.csv`。每模式 7 批、每批 20 帧，交错测试剔除开关，
静态计时排除 chunk 构网、顶点缓冲上传、预热、读回及 query 等待，包含每帧相机及常量更新和绘制。
CPU 是 Render 墙钟时间；GPU 是 D3D11
timestamp 测得的批次经过时间，可能包含 CPU 提交间隙，不含 Present，不能等同 GPU 活跃执行时间。

迁移前后分别保留 `--smoke` 输出目录，再使用脚本比较同名 PPM；默认检查平均通道绝对误差
不超过 0.05（0～255 尺度）且变化像素不超过 1%，输出逐图指标，超限返回非零：

```powershell
python tests/meshing/compare_meshing_captures.py build/meshing-before build/meshing-after --output build/meshing-image-comparison.csv
```

剔除开关的同版本对照在程序中要求完全一致，独立于上述跨版本误差阈值。
本轮结果及性能数据见 [DirectXMath 接入验证记录](../../docs/meshing-directxmath-validation.md)。

以下为本轮接入前的历史验证。2026-12-09，CPU 与异步测试均通过 Debug/Release 验证。
扩大地图后已重新通过 Debug/Release 构建及 GPU 检查；实际窗口验证 F 键和按钮开关、
累计丢弃数增长、停止后任务归零且丢弃数保持、缩放和菜单重新进入。

首次同步迁移的本机验证（2026-12-09）：MSVC 19.52，Debug/Release 构建和 GPU 检查通过；
CPU 测试通过 14,185,348 项检查。原 64×64×64 丘陵有 36,480 个体素，合并为 2,019 个
四边形 / 12,114 个顶点；顶点有效数据约 426 KiB。独立 Release 基准在预热后
200 次同步全量重建的平均耗时约 3.9 ms，仅代表本机该算法和场景，静态帧不执行全量重建。
实际窗口还验证了塔柱开关、线框、缩放、菜单返回及重新进入。

## 来源

源项目：Vercidium meshing，版本 `2c26c1bb5afa3fcb24ec72cca3d6cdb806f192a9`。
源 MIT 版权与许可保留在 [vercidium-meshing-MIT.txt](../../third_party/licenses/vercidium-meshing-MIT.txt)。
原调研见 [迁移可行性报告](../../docs/meshing-migration-feasibility.md)。
