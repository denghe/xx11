**meshing 接入 DirectXMath：代码评估**

审计日期：2026-12-09。范围为 `examples/meshing`、`tests/meshing` 和仓库内的
`DirectXMath`。本文保留首次评估时的建议，当时只做源码分析。
后续已完成相机矩阵迁移、chunk 视锥剔除及画面/性能验证，结果见
[接入验证记录](meshing-directxmath-validation.md)。实际实现直接从上传的 VP 提取裁剪平面，
避免逆投影重建远平面时的精度损失；下面的 `BoundingFrustum` 流程为原评估方案。

**建议接入，但优先用于相机矩阵和 chunk 视锥剔除。核心贪心构网不适合作为第一批替换目标。**
相机矩阵迁移能删除重复数学代码；视锥剔除有机会减少实际绘制工作。
两者的收益来源不同，应分步实现和验证。

| 优先级 | 位置 | 建议 | 收益与边界 |
| --- | --- | --- | --- |
| 第一批 | [voxel_renderer.cpp](../examples/meshing/src/voxel_renderer.cpp) 的 `ViewProjection`，29–75 行 | 手写向量、LookAt、投影和三重循环矩阵乘法改为 DirectXMath | 接入小、约定匹配，主要收益是维护和统一数学实现；每帧只有一套 VP，不能据此预期明显 FPS 提升 |
| 第二批 | 同文件 `Render`，398–410 行 | 利用同仓库 `DirectXCollision.h` 给 chunk 增加视锥剔除 | 当前所有非空 GPU 网格每帧都提交 Draw；朝向局部地形时可省去视野外的常量更新、缓冲绑定和顶点处理。初始全图视角的收益可能很小 |
| 可随第一批整理 | [scene_meshing.cpp](../examples/meshing/src/scene_meshing.cpp)，11–14、140–160 行 | 飞行方向、移动合成和归一化可用 `XMVector*`；重复的 yaw/pitch 三角函数可复用 | 每帧少量运算，主要是代码一致性，优先级低于剔除 |
| 可选 | [voxel_mesher.h](../examples/meshing/src/voxel_mesher.h)，11–26 行 | `Float2/Float3` 可统一为 `XMFLOAT2/XMFLOAT3` | 属于存储类型统一，不会自动产生 SIMD 加速；会扩大纯 CPU 模块及测试的依赖范围 |
| 暂不建议替换 | [voxel_mesher.cpp](../examples/meshing/src/voxel_mesher.cpp)，54–105 行 | 保留整数索引、byte mask 和贪心合并 | 热循环主要是材质读取、遮挡判断、分支及矩形扫描，不是向量矩阵计算 |

现有 enkiTS 接入已经把构网放到工作线程，GPU 上传在渲染线程验收后执行。
DirectXMath 本身不提供任务调度，也不改变过期结果验收、取消或退出等待的要求。

相机矩阵的具体替换关系如下。

| 当前实现 | 库接口 / 数据类型 |
| --- | --- |
| `Subtract/Dot/Cross/Normalize` | `XMVectorSubtract`、`XMVector3Dot/Cross/Normalize`，并保留当前输入校验 |
| `Matrix4`、`Multiply` | 计算用 `XMMATRIX`、`XMMatrixMultiply`；上传存储用 `XMFLOAT4X4` |
| `ViewProjection` 内的手写 view | `XMMatrixLookAtRH(eye, target, up)` |
| 手写 perspective | 常规参数使用 `XMMatrixPerspectiveFovRH` |
| 常量缓冲矩阵装填 | `XMStoreFloat4x4(..., XMMatrixMultiply(view, projection))` |

当前相机使用右手系、D3D 的 0～1 深度。HLSL 在 `voxel_renderer.cpp:87` 声明
`row_major float4x4`，107 行执行 `mul(float4(p, 1), viewProjection)`。
DirectXMath 可以直接延续 **`view * projection`，上传时无需转置**。
继续使用 RH 接口，保持当前三角形绕序及 `FrontCounterClockwise = TRUE`。

迁移时有三个实际兼容点。

1. 当前 `Normalize` 对非有限长度及长度 `< 1e-6f` 抛异常；相机位置、目标、FOV 和
   near/far 也有显式检查。库函数的 Debug 断言或零向量返回值不能替代这些校验，
   应继续拒绝相机位置等于目标、无效 up，以及 up 与视线共线等退化输入。
2. `XMMatrixPerspectiveFovRH` 还断言 near/far 之差不在约 `1e-5` 的范围内，
   当前代码只要求 `far > near`。若要完整保留既有合法参数范围，小间隔分支可用
   `XMMatrixSet` 装配原系数。当前 Render 的合法宽高范围已使 aspect 大于库的近零阈值。
3. 当前 `SceneConstants` 的矩阵为 64 字节，wireframe 偏移为 64，总大小为 80；
   `ChunkConstants` 为 16 字节。替换后补布局断言。新旧三角函数和浮点组合可能有舍入差异，
   应检查数值误差及画面，而不是要求跨版本图像逐字节相同。

第一批可以只改 `examples/meshing/CMakeLists.txt` 和 `voxel_renderer.cpp`。
相机的现有 `Float3` 仍可作为存储边界，进入数学计算时用 `XMVectorSet` 显式读取分量。
无需为了替换矩阵就让纯 CPU 构网模块依赖 DirectXMath，也不应把自定义 `Float3*`
强转为 `XMFLOAT3*`。

视锥剔除是值得单独实施的性能改进。当前 `Render` 只判断 `gpu.vertexCount != 0`，
随后逐 chunk 更新常量、绑定顶点缓冲并 Draw；已有背面剔除不能省去这些 CPU 提交及顶点处理。
建议流程为：

1. 每帧保留独立的 view 和 projection；调用
   `BoundingFrustum::CreateFromMatrix(frustum, projection, true)`。
   第三个参数必须启用 RH；这里传入纯投影矩阵。
2. 用 inverse(view) 将视锥变到世界空间，再用 `GetPlanes` 每帧提取一次六平面。
   `CreateFromMatrix` 的限制见 `DirectXCollision.inl:4214`；直接传入 VP 会产生错误视锥。
3. 每个 chunk 的包围盒中心为 `position * 32 + (16,16,16)`，半尺寸为 `(16,16,16)`。
   使用 `BoundingBox::ContainedBy` 测六平面，仅当结果为 `DISJOINT` 时跳过 Draw。
   预先提取平面，避免每个 chunk 调 `Contains` 时重复构造和归一化平面。
4. 使用完整 32³ 包围盒，边界测试保持保守。编辑期间屏幕上可能仍是旧 GPU 网格，
   若按最新体素高度直接收紧包围盒，可能提前裁掉仍在显示的旧几何。
5. `Rebuild` 继续正常 Poll、验收、上传和提交后台工作，剔除发生在绘制阶段。
   相机变化无需使 chunk dirty；视野外 chunk 的工作也应能完成并清除 pending。

该方案只判断视野范围，不提供遮挡剔除；被山丘挡住的视锥内 chunk 仍可能提交。
可记录 `culledChunkCount` 和实际绘制顶点数。当前 `stats.vertexCount/quadCount`
在 `Rebuild` 汇总所有已驻留 GPU 网格，不能直接当作剔除后的绘制量。
第二批主要涉及 `voxel_renderer.cpp`、统计所需的 `voxel_renderer.h` 以及 GPU 检查；
若把新增统计显示到 UI，再调整 `scene_meshing.cpp`。

构网部分的判断有明确的工作量依据。`GenerateMesh` 每 chunk 遍历
3 轴 × 2 朝向 × 32 层 × 32²，即 196,608 个候选面，执行高度范围检查、材质读取和邻接采样，
然后在 1 KiB byte mask 上扩展矩形。即使高度范围跳过了读取，循环本身仍存在。
`EmitQuad` 只把整数边界转成 float，法线直接设为六个坐标轴方向，不需要叉积或归一化。
逐角点改用 `XMVectorAdd` 没有可靠的收益依据。

现有测试中，一个实心 chunk 合并为 6 个 quad / 36 个顶点
（`meshing_tests.cpp:170`）；32³ 棋盘格产生 589,824 个顶点
（同文件 193 行），按当前布局是 20.25 MiB 有效顶点数据。
前者更应关注整数扫描，后者还应关注输出写入和上传量。
若后续目标是提高构网吞吐，应先测快照捕获、mask 构造、矩形合并、顶点输出和 GPU 上传的占比，
再考虑位掩码、连续访问或专门的整数 SIMD。多材料合并语义仍需保留。

顶点若统一使用 `XMFLOAT2/XMFLOAT3`，应继续保持 36 字节及偏移 0/12/24/32。
`XMVECTOR` 和带 A 后缀的对齐类型不适合作为当前顶点成员；36 字节 stride 也不能保证每个顶点
的 position/normal 都满足对齐加载要求。使用普通存储类型和对应非对齐加载即可。
另外，自定义 `Float2/Float3` 当前逐分量默认清零；改成原生存储类型后仍应显式初始化需要的零值。

库内另有 `DirectXPackedVector.h`，可作为未来压缩 GPU 顶点格式的工具。
不过轴向法线和固定重心值本身很容易直接编码；真正减少带宽的是更改顶点格式、input layout
和相关检查，不是只把成员类型换成库类型。应在输出或上传确为瓶颈后独立评估。

场景初始化的 `HeightAt` 在每个 XZ 列重复求两个可分离的 sin；若启动耗时值得优化，
可先按 X/Z 分别预计算整数高度贡献。256² 列的公式求值可从每列两个 sin 减为每轴各 256 个。
直接改为批量 SIMD sin 再转整数可能改变截断边界，从而改变地形；保留现有标量公式并缓存
比单纯换库更容易验证。初始化中的大量 `Map::SetVoxel` 成本也要一起测量。

构建接入可以沿用窗口示例已有方式：在 meshing 示例内添加
`add_subdirectory(../../DirectXMath DirectXMath)`，链接其 `INTERFACE` target `DirectXMath`。
库是头文件实现，不新增运行时 DLL；由 target 引入子模块的 `Inc`，避免意外使用 SDK 内的另一版本。
当前 meshing 示例尚未接入该 target；窗口示例的接入不会自动传播到独立的 meshing CMake 工程。
若以后改动 CPU 公共顶点类型，还需给独立 `tests/meshing` target 配置该依赖。

实施后的验证应与改动范围对应。

| 改动 | 验证 |
| --- | --- |
| 相机矩阵 | Debug/Release 构建；对照旧 VP 及代表点的投影结果；覆盖六方向相机、非默认 up、窗口宽高比、退化输入和 near/far 小间隔；运行现有 GPU smoke 的六面亮度、深度、线框、缩放和 UI 状态恢复检查 |
| 视锥剔除 | 同一相机对比开关剔除后的可见画面；覆盖视野外/背后、相机位于 chunk 内、近远及侧平面相交；检查 Draw 减少，移动相机不重建，视野外编辑正常完成，旧网格保留及退出清理仍正确 |
| 公共顶点类型或构网 | 保留全部大小及偏移断言，运行单位面 oracle 和真实 enkiTS 异步测试；修改布局时同步调整 input layout 和验证工具 |

GPU smoke 中有固定 `drawnChunkCount` 的断言，例如 `meshing_smoke.cpp:285/292`；
接入剔除时应复核对应相机是否覆盖所有测试块，并增加明确的视野内外场景。
基线和迁移版本的画面对比需固定地图、相机、分辨率及 wireframe 状态。

现有 `meshing_cpu_benchmark` 只计时原 64³ 丘陵的同步 `Mesher::Generate(map, chunk)`，
不包含当前 256×128×256 场景的快照捕获、enkiTS 调度、GPU 上传或绘制。
UI 的 `Mesh` 也只是本次领取任务的执行耗时之和，不能当作单帧停顿。
相机迁移和剔除的收益应分别测渲染线程 CPU 时间、Draw/实际绘制顶点数及 GPU 时间；
构网优化则另测各阶段和工作线程吞吐。
