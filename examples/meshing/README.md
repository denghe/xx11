# Voxel meshing demo

原 `C:\Codes\meshing` 演示的原生 C++ / D3D11 迁移版本。启动后直接显示
64×64×64 正弦丘陵，使用 32³ chunk、byte 材料、不透明可见面和六方向贪心矩形合并。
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
| T | 增删跨越 X/Y/Z chunk 接缝的塔柱，验证动态重建 |
| Esc | 返回菜单；菜单中退出 |
| Alt + Enter | 切换窗口 / 无边框模式 |

可选参数：`--sdr`、`--hdr`、`--auto`、`--vsync`、`--wireframe`、`--seconds N`。
`--help` 显示完整说明。默认保留当前框架的自动输出模式；离屏场景为 SDR，
由现有合成器适配 SDR/HDR 输出。

## 实现与修复

- `voxel_chunk`、`voxel_map`、`voxel_mesher` 仅依赖标准 C++，可单独测试。
  使用每片 1 KiB mask 和按需增长的顶点容器，替代原固定的大型临时数组。
- 所有候选面按当前体素坐标采样邻居，修复原算法六方向扩展时的跨 chunk 遮挡问题。
- 世界编辑通过 `Map::SetVoxel`：只在实际变化时标记自身及受影响邻居，
  同时维护精确的列 min/max 高度。构图选项变化会使相关网格失效。
- 地图尺寸须为 32 的正整数倍，每轴不超过 1024；使用紧凑槽位和按需 chunk 分配。
- 渲染器共享 HLSL 管线，每个 chunk 保留独立顶点缓冲。构网和上传成功后清除 dirty；
  空结果移除旧网格，静态帧不重建或重传。CPU/GPU 资源由 RAII 管理。
- 专用颜色/深度目标负责遮挡、背面剔除和线框；恢复调用方状态后显示现有 UI。

当前构网同步运行，不包含后台流式世界、透明体素、AO、LOD、碰撞或存档。

## 验证

纯 CPU 测试以逐体素逐面的独立参照实现核对有向材料面集合，并检查重复覆盖、
绕序、六方向边界反例、棋盘、多材料、随机多 chunk、重复编辑、高度图和尺寸限制：

```powershell
cmake -S tests/meshing -B build/meshing-cpu -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing-cpu --config Release --parallel 4
ctest --test-dir build/meshing-cpu -C Release --output-on-failure
& .\build\meshing-cpu\Release\meshing_cpu_benchmark.exe
```

GPU 检查使用隐藏窗口及真实 D3D11 读回，输出 PPM 图像：

```powershell
& .\build\meshing\Release\examples_meshing.exe --smoke C:/Codes/xx11/build/meshing-smoke
```

检查静态 chunk 缓冲保留、线框差异、边界反复编辑、目标缩放、六面亮度和剔除、
近远深度遮挡、嵌套离屏绘制后的 UI 状态恢复，以及全部删除后清除旧网格。

2026-12-09 本机验证：MSVC 19.52，Debug/Release 构建和 GPU 检查通过；
CPU 测试通过 14,185,348 项检查。原丘陵有 36,480 个体素，合并为 2,019 个
四边形 / 12,114 个顶点；顶点有效数据约 426 KiB。独立 Release 基准在预热后
200 次全量重建的平均耗时约 3.9 ms，仅代表本机该场景，静态帧不执行全量重建。
实际窗口还验证了塔柱开关、线框、缩放、菜单返回及重新进入。

## 来源

源项目：Vercidium meshing，版本 `2c26c1bb5afa3fcb24ec72cca3d6cdb806f192a9`。
源 MIT 版权与许可保留在 [vercidium-meshing-MIT.txt](../../third_party/licenses/vercidium-meshing-MIT.txt)。
原调研见 [迁移可行性报告](../../docs/meshing-migration-feasibility.md)。
