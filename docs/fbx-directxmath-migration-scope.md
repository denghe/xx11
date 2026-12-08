**FBX GPU baker 接入 DirectXMath：改动范围报告**

审计日期：2026-12-09。以下主体保留迁移前的改动范围和验证计划，作为实施前记录。迁移现已完成；最终构建、数值回归和固定帧图像比较结果见本报告末尾。

建议将这次迁移控制在 GPU FBX baker 及其依赖接入：使用 DirectXMath 的原生存储类型和 SIMD 计算接口，保留当前的右手坐标系、变换顺序、自动构图和光照结果。预计必改 **3 个已有文件**；实施时另补用于数值与固定时刻图像对比的验证工具。

**文件范围**

| 文件 | 预计改动 |
| --- | --- |
| [fbx_gpu_frame_baker.h](../examples/window/src/fbx_gpu_frame_baker.h) | 显式包含 `DirectXMath.h`；自定义 `Vec3` 改为 `DirectX::XMFLOAT3` 的类型别名；背景颜色采用 `XMFLOAT4`。相机、模型变换、灯光等成员随之使用原生类型。 |
| [fbx_gpu_frame_baker.cpp](../examples/window/src/fbx_gpu_frame_baker.cpp) | 替换矩阵、三维向量运算；迁移顶点、颜色和常量缓冲类型；预计算模型变换；同步调整材质装填、边界累积及透明批次距离计算。 |
| [examples/window/CMakeLists.txt](../examples/window/CMakeLists.txt) | 接入现有 `DirectXMath` 子模块提供的 `INTERFACE` target，将其头文件路径用于窗口示例。 |

仓库已经添加 `DirectXMath` 子模块及 `.gitmodules` 记录，尚未接入构建。采用该子模块版本，避免无意间包含 Windows SDK 中的另一版本。它不产生额外二进制链接依赖；本次可以只在窗口示例 CMake 中接入，无需修改根 CMake 或扩大 `xx` 的公共依赖。

当前直接调用方是 `scene_frames_gpu.cpp`、`scene_model_viewer.cpp` 和 `scene_model_viewer.h`。保留 `FbxGpuFrameBaker::Vec3` 这个类型别名后，现有 `.x/.y/.z` 访问及花括号初始化可以继续使用，预计调用方无需修改。

**类型迁移**

| 当前数据 | 建议类型 | 保留的语义 |
| --- | --- | --- |
| 自定义 `Vec3` | `using Vec3 = DirectX::XMFLOAT3` | 三个连续 float；相机、缩放、旋转角、平移和灯光 RGB 的默认值保持原样。 |
| 自定义 `Matrix4` | 存储用 `XMFLOAT4X4`，计算用 `XMMATRIX` | 上传矩阵仍为 64 字节。删除原自定义矩阵结构。 |
| 顶点位置、法线 | 两个 `XMFLOAT3` | 保持位置和法线各 12 字节。 |
| 顶点颜色、材质颜色、背景 | `XMFLOAT4` | 分量顺序和 alpha 保持原样。 |
| 常量缓冲中的 `float[4]` | `XMFLOAT4`，点光源使用 `XMFLOAT4[4]` | 一一对应 HLSL 的 `float4`，保留原有槽位含义。 |
| 中间计算值 | `XMVECTOR` / `XMMATRIX` | 尽量连续完成计算后再写回。 |
| `Bounds3` | 保留 min/max 外壳，成员为 `XMFLOAT3` | 保留正负 `FLT_MAX` 的初始哨兵，以及现有自动构图公式。 |

GPU 顶点和常量数据使用普通 `XMFLOAT*` 存储类型。`XMVECTOR`、`XMMATRIX` 用于计算；不将顶点改成带额外对齐填充的 `XMFLOAT3A`。

布局验收应补充精确的 `sizeof` 和关键 `offsetof` 静态断言：

- `Vertex`：96 字节；position、normal、color、UV 偏移分别为 0、12、24、40。
- `CameraConstants`：304 字节；viewProjection、cameraPosition、pointLightPositionRange、pointLightColorIntensity、pointLightCount 偏移分别为 0、64、160、224、288。
- `MaterialConstants`：112 字节，各 `float4` 仍以 16 字节间隔排列。

`XMFLOAT4` 没有 `std::array` 的 `[]`、迭代器和 `.data()`，因此材质装填、背景检查和清屏代码需要一起调整。需要数组指针的 D3D API 在边界处使用明确的四分量数组。现有零值成员继续显式使用 `{}`；原生类型的裸默认声明不保证清零。

**计算替换与优化**

| 当前手写实现或路径 | DirectXMath 对应方案 |
| --- | --- |
| 三重循环矩阵乘法 `Multiply` | `XMMatrixMultiply`。 |
| `LookAtRH` | 保留输入校验后调用 `XMMatrixLookAtRH`。 |
| `PerspectiveFovRH` | 常规参数使用 `XMMatrixPerspectiveFovRH`。 |
| `Add/Sub/Mul/Hadamard` | `XMVectorAdd/Subtract/Scale/Multiply`。 |
| `Dot/Cross/Length/Normalize` | `XMVector3Dot/Cross/Length/Normalize`；保留原异常检查。 |
| `RotateEulerDegrees` | 显式构造 `Rx * Ry * Rz`，每组变换预计算一次。 |
| 模型位置变换 | 保持 `S * Rx * Ry * Rz * T` 的应用顺序，使用 SIMD 仿射变换。 |
| 模型法线变换 | 预计算 `S^-1 * Rx * Ry * Rz`，使用 `XMVector3TransformNormal` 后归一化。 |
| 节点法线变换 | 使用 DirectXMath 的叉积、点积和变换接口构造现有逆转置结果，保留行列式阈值及奇异回退；可按节点预计算。 |
| 边界、包围球、透明批次距离 | 向量累积、`XMVectorMin/Max`、长度或长度平方；保持当前算法。 |

主要性能收益预计来自消除逐顶点重复的三轴 `sin/cos`，以及重复构造法线变换。当前边界扫描和最终渲染均应用模型变换，迁移后应共享预计算结果；骨骼采样、实时播放和离线烘焙路径都要覆盖。实际收益在实现后测量，不预设提速倍数。

**保持渲染效果的约束**

1. 当前使用右手相机、D3D 0～1 深度、行向量数学约定。shader 已声明 `row_major`，并执行 `mul(float4(position, 1), viewProjection)`；继续上传 `view * projection`，通过 `XMStoreFloat4x4` 写回，无需额外转置。
2. 当前旋转按 **X→Y→Z** 执行。使用显式 `Rx * Ry * Rz`，不能直接换成应用顺序不同的 `XMMatrixRotationRollPitchYaw`。位置仍先缩放、再旋转、最后平移。
3. 法线保持逆转置语义，包含非均匀缩放和负缩放。`XMVector3TransformNormal` 本身不负责求逆转置，必须传入正确的法线矩阵。
4. 节点法线保留带符号行列式；`abs(det) < 1e-10f` 时继续使用现有 `ufbx_transform_direction` 回退。归一化保留长度 `<= 1e-8f` 或非有限值时抛异常的行为；相机方向和 up 共线也继续拒绝。
5. `ufbx` 默认以 double 处理场景。位置桥接继续先执行 `ufbx_transform_position`，再转 float；不把节点位置变换提前降为 float。动画求值、蒙皮和 UV 变换继续由 ufbx 负责。
6. 自动构图继续使用当前 min/max、包围球半径、FOV 和 margin 公式；保持透明批次中心、距离平方和排序规则，不引入另一套裁剪或排序算法。
7. DirectXMath 投影函数的 Debug 断言比当前校验严格：它要求 aspect 与零、far 与 near 的差值不在 `1e-5` 范围内。现有代码允许更小的正 aspect 和裁剪间隔。常规参数走库函数；这些旧有合法边界应保留小型兼容分支，使用 `XMMatrixSet` 装配原投影系数，避免通过收紧参数范围改变现有行为。
8. SIMD、矩阵组合与三角函数实现会改变部分浮点舍入。验收目标是数学语义和视觉效果一致，并记录实际误差；不能预先承诺所有输出逐位相同。

**验证安排**

实施前先保存当前源码对应的构建和渲染基线，再与迁移版本比较。本轮尚未生成基线。

1. **布局与构建**：检查上述字节布局，构建窗口示例的 Release 和 Debug，确认使用子模块头文件且未引入新的断言失败。
2. **数值回归**：对比旧/新 VP、变换位置、单位法线及 bounds。覆盖默认和手动相机、多轴复合旋转、平移、非均匀/负缩放，以及退化输入和奇异回退。记录最大绝对/相对误差；初始可用 `1e-5 + 1e-5 * max(abs(old), abs(new))` 筛查普通数值，边界行为另按原阈值检查。
3. **固定时刻图像对比**：使用现有 `cube_rotate.fbx`、`cube_scale.fbx`、`mage.fbx`，固定帧索引或 `Seek(time)`、相机、变换、分辨率和 MSAA。优先直接读取 baker 的输出纹理，比较 RGBA、轮廓、构图、光照和透明混合；同时覆盖 `BakeFrame` 与实时 `RenderFrame`，以及 General/Auto shader 路径。
4. **运行与性能复查**：运行 `--gpu-frames`、`--model-viewer`，确认播放和相机交互；对相同模型、姿态与配置比较 CPU 几何变换耗时。总帧时间另受 ufbx 求值和 GPU 开销影响。

目前没有现成的 FBX 固定时刻图像基线测试。`render_smoke.h` 有 staging readback 的参考实现，`tests/window/capture_client.py` 可以辅助截图，但前者只测试三角形，后者按墙钟截取实时动画无法保证同一姿态。实施阶段预计需补少量专用验证程序或脚本，避免把普通启动成功当作渲染一致性证据。

**范围边界**

二维 `xx::XY`、二维数学库、UI、UV 数据布局和 CPU `fbx_frame_baker.cpp` 不纳入本次迁移；其他三维示例也不扩展修改。shader、材质公式、纹理加载、采样、MSAA 和动画行为作为回归对照保持现状。保留 ufbx 的数据类型和必要的转换边界，不迁移第三方源码。工作区已有的其他修改不属于本报告的实现范围。

**实施与验证结果**

- 已按范围接入 `DirectXMath`，使用 `XMFLOAT*` 存储、`XMVECTOR/XMMATRIX` 计算，并对顶点及常量缓冲的大小和偏移添加静态断言。相机矩阵、投影、法线和向量计算已迁移；模型位置保留预计算正弦/余弦和原有 X→Y→Z 求值顺序，以避免组合矩阵的浮点舍入改变边缘像素。
- Release 配置下，`examples_window`、`fbx_math_regression` 和 `fbx_math_numeric` 均构建通过；Debug 下 `examples_window` 和 `fbx_math_numeric` 构建通过。两种配置的数值回归均覆盖 117 组、1454 个数值，0 失败。Release 最大绝对误差为 `7.62939453e-06`；Debug 为 `0.0625`（对应大数值输入，仍在相对误差容差内）。
- 使用迁移前保存的二进制和源码快照建立基线，固定帧 GPU 对比覆盖 16 种 baker 场景。最终结果为 16/16 通过、15/16 张图逐字节相同；剩余一张在 3 个像素有 1/255 的 RGB 通道差异，透明覆盖完全相同。结果文件：[`comparison.json`](../.codex-build-window/fbx-directxmath/final-comparison-3/comparison.json)。基线、候选截图和差异图保存在 [`fbx-directxmath`](../.codex-build-window/fbx-directxmath/)。
- 固定帧工具和比较方法见 [FBX GPU baker 回归说明](../tests/window/FBX_REGRESSION.md)。本次未迁移二维数学、UI、UV 布局或 CPU `fbx_frame_baker.cpp`。
