# DX11 动态实例缓冲：WRITE_DISCARD 与 WRITE_NO_OVERWRITE

2026-12-13 在 AMD Radeon RX 9070、MSVC Release `/O2` 下，以 50 万个 Quad 比较逐批 `WRITE_DISCARD` 与 `WRITE_NO_OVERWRITE` 环形缓冲。两条路径都先在普通 RAM 中执行相同的 `Shader_QuadData::Fill`，随后将每批 20 万、20 万、10 万个实例复制到动态顶点缓冲。结果显示环形缓冲将 CPU 样本中位数从 **4.312 ms 降到 3.928 ms**，约快 **8.9%**。

| 路径 | CPU 中位数 | CPU P95 | RAM Fill | Map | 复制 | Unmap 与绑定 | 段复用等待均值 | Flush 中位数 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 每批 `WRITE_DISCARD` | 4.312 ms | 4.871 ms | 1.643 ms | 0.343 ms | 2.290 ms | 0.0026 ms | 0.00072 ms | 0.056 ms |
| `WRITE_NO_OVERWRITE` 环 | 3.928 ms | 4.693 ms | 1.628 ms | 0.0013 ms | 2.279 ms | 0.0018 ms | 0.00066 ms | 0.075 ms |

两种路径各有 192 个样本，分三轮交错测量。NO_OVERWRITE 将三个 Map 的合计中位数从约 **0.343 ms 降到 0.0013 ms**；复制仍约 **2.28 ms**，几乎不变。CPU 总耗时减少约 **0.385 ms**，主要来自 Map 开销下降。环形缓冲的显式复用等待中位数约 **0.0007 ms（0.7 微秒）**；本次四帧段复用时没有测到明显等待。

环形缓冲使用四个完整帧段，总容量 **96 MB**，每段 24 MB。每段关联一个 D3D11 event query，只有前次绘制完成才允许再次写入。两种模式都采用相同的四帧在途上限；等待在帧计时外单独记录，并另外列出 `CPU + 段复用等待`。基准每帧 Flush 以推进并退休 event query；Flush 单独计时，不计入表中 CPU 时间。NO_OVERWRITE 的 Flush 中位数略高，约多 **0.019 ms**。实际引擎不会每帧显式 Flush，因此这个值属于基准中的查询退休方式。

验证检查了上传缓冲中全部 Quad 绘制字段，并确认两种上传路径的最终画面逐字节一致。数据容量为 50 万实例、24 MB，分三次绘制；EXE 在创建窗口前确认处于不可见的独立桌面，静默运行退出码为 0。

本次负载是 CPU 准备数据较重的 50 万个 1×1 Quad，测得的四帧段复用等待接近查询轮询本身。若 GPU 长时间忙于绘制，环形段可能到复用时仍未退休，等待会增加；本基准没有覆盖这种 GPU 背压。因此约 **8.9%** 是当前负载下上传路径的 CPU 改善，不代表一般场景 FPS 提升。

复现：

```powershell
python tests/window/build_d3d11_upload_ring_benchmark.py --build-dir cmake-build-release --run -- build/d3d11-upload-ring/results-500000.csv 500000
```

实现：[d3d11_upload_ring_benchmark.cpp](d3d11_upload_ring_benchmark.cpp)；构建与静默运行：[build_d3d11_upload_ring_benchmark.py](build_d3d11_upload_ring_benchmark.py)。汇总、逐帧数据和隔离桌面日志分别写入 `build/d3d11-upload-ring/results-500000.csv`、`build/d3d11-upload-ring/results-500000.samples.csv` 和 `build/d3d11-upload-ring/benchmark.log`。
