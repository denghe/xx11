# GPU sand lab

Build from the repository root with Visual Studio and the Windows SDK.

```powershell
cmake -S labs/pure_gpu_sandbox -B build/sand
cmake --build build/sand --config Release
```

The standalone build compiles the engine's DX12 and logging sources directly. The root DX12 build discovers the same target, `labs_pure_gpu_sandbox`, and links it against `xx`.

## Interactive mode

Launch `build/sand/Release/labs_pure_gpu_sandbox.exe` for the interactive demo. VSync is off. The window title reports FPS and sampled GPU simulation time. The default grid and output are both 800 by 800. The display uses nearest-cell sampling, so zoomed-out views can miss individual grains.

Use the main menu to switch tests.

- **Scene** starts with a 16 by 16 palette of all 256 IDs. The ID loop assigns random mobile IDs to half the interior. The 14-material loop uses a half-full random mixture. Stress loops refresh every 16 simulation frames. The generic kernel can also run the original basin, ramp and three-material scenes.
- **Storage** selects 16-bit AoS (default), separate SoA buffers with or without idle skipping, the 8-bit ID lookup kernel, the generic 4+4 kernel or a specialized packed oil, water, dry sand or 32-bit dry sand kernel. **Grid** and **Passes** control dimensions and work per frame.
- **Compare** measures AoS vs SoA, 8-bit IDs vs 16-bit cells, ID lookup vs 4+4, generic vs specialized density exchange, the cost of oil, the cost of water or 32 vs 8-bit sand. **Results** keeps the latest measurements. Changing scenes, storage or dimensions and running a comparison reset the field. Changing the pass count preserves it.
- **Material ID** switches to lookup mode and chooses the exact byte to paint. The menu lists the behavior and density of each ID.
- **Brush** selects one of 14 mobile ranks and enables the generic kernel. Left drag paints that rank (default sand). Shift + left paints water, Ctrl + left paints oil, middle builds walls and right erases. Fluid brushes require a compatible kernel. Scroll to change brush size.
- Space pauses motion. N advances one frame while paused. C clears the field and R restarts the selected scene. Escape exits.
- `--size N` selects a square grid from 32 through 16384 in multiples of 32. `--passes N` sets 1 through 32 substeps per rendered frame, default 4. Use `--bits 16` for stateful cells and `--bits 8` or `--bits 32` to start in a dry mode. Motion speed depends on frame rate and grid size.
- `--frames N` exits interactive mode after N frames for automated smoke runs.

### Local temperature tests with Local State Skip (24 bits)

Use **Storage > Local State + equal temperature skip** or **Local State + conduction threshold + selective writes**. Both variants start from Local State Skip, preserve its fire lifetime and coordinate-based color, and use the same 192 MiB of cell storage at 8192 squared. Only the dense and tiled fused paths change. Existing uniform temperature tags still bypass temperature access for eligible motion-only tiles.

Each fused thread reads four packed temperature words for four independent 2 by 2 blocks. It must read these temperatures to test them. Equal skips conduction if each block is internally isothermal, even when the strips have different temperatures. It skips transport and stores if no moving lane has a gradient and heat did not change. Exact also skips conduction when all horizontal and vertical differences are below four, since the integer transfer rounds toward zero. It only enters the store path when heating, conduction or an actual swap changes temperature. Both keep phase transitions, ignition, fire heating, wake signals and transport of small temperature differences.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/tempbench1.log --timeout 150 -- --local-temp-bench --size 8192 --order 1
```

Checks compare all three planes with Local State Skip on 1024 squared through 133 steps, including thermal edits and seams. A targeted 512 squared case covers isothermal conversions, ignition, one-unit transport and the conduction threshold at differences three and four. FXC cs_5_0 disassembly confirms conditional conduction and stores. RX 9070, Release, 8192 squared, eight passes per frame. GPU simulation P50 in ms, median of three runs with orders 1, 2 and 3, 16 warmup frames and 120 measured frames per case. Positive changes indicate longer simulation times.

| Scene | Band | Local State | Equal | Exact | Equal change | Exact change |
|---|---:|---:|---:|---:|---:|---:|
| rock | 100% | 0.291 | 0.291 | 0.290 | +0.0% | -0.3% |
| rock | 10% | 0.154 | 0.154 | 0.154 | +0.0% | +0.0% |
| id256 | 100% | 5.737 | 5.813 | 6.072 | +1.3% | +5.8% |
| ordinary | 0% | 0.125 | 0.125 | 0.125 | +0.0% | +0.0% |
| reactive | 10% | 1.025 | 1.027 | 1.582 | +0.2% | +54.3% |
| reactive | 100% | 6.176 | 6.329 | 6.498 | +2.5% | +5.2% |
| ordinary | 100% | 2.609 | 2.611 | 2.605 | +0.1% | -0.2% |

The random ID case used fused work everywhere. Both variants were slower in all three runs. Total GPU P95 including 800 by 800 SDR composition without Present was 5.956, 6.055 and 6.266 ms in table order. Ordinary full-width motion skipped temperature in 99.963% of tiles and had no fused work in the coverage replay. The narrow reactive case was sensitive to order and its apparent regression is inconclusive.

Separate GPU counters replayed 128 dense passes on the first measured seed. Percentages below count valid threads entering each path. They do not measure physical memory traffic. Timed kernels contain no instrumentation. Tile scheduling and uniform skip coverage matched across all three modes.

| Scene | Equal conduction | Exact conduction | Local State stores | Equal stores | Exact stores |
|---|---:|---:|---:|---:|---:|
| Random IDs | 97.2665% | 83.1962% | 99.8245% | 97.0770% | 96.9078% |
| Mixed reactions | 100.0000% | 97.8445% | 99.5040% | 99.4858% | 99.3472% |

### On-demand State access and procedural color (24 bits)

Choose **Storage > 24-bit auto tiles + uniform skip + group State skip** or **local State skip**. Both keep the 8-bit ID, State and temperature planes (192 MiB at 8192 squared) and the baseline automatic classifier. Only fire (ID 250) currently needs persistent State for its lifetime. All other State bytes are unspecified. The pixel shader hashes the material ID and grid coordinates for color variation. Grain stays fixed in grid space as particles move. Flame color still uses the lifetime byte.

- **Group** votes on the shifted input footprint of each 16 by 16 thread group, covering up to 4096 cells in four packed strips. Without fire the group skips State except for threads that create flames during the current step. The vote uses groupshared memory and barriers.
- **Local** checks each thread's four packed 2 by 2 blocks (16 cells) after reactions and phase changes. This avoids group synchronization. Both paths check new ignition in heat-only steps and initialize new flames before using their counters. Neither relies on persistent tile metadata. Initialization and painting still access State.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/statefinal1.log --timeout 150 -- --lazy-state-bench --size 8192 --order 1
```

Tests compare ID, temperature and live fire counters with the original uniform-skip path over five scenes and brush edits crossing a packed seam and a tile boundary. They also verify that moving sand, water and oil leave a nonuniform State pattern untouched and that heating oil initializes fire correctly despite stale bytes.

RX 9070, Release, 8192 squared, eight passes per frame. Medians of three simulation P50s in GPU ms with orders 1, 2, 3, 16 warmup and 120 measured frames per case. Negative changes indicate shorter times.

| Scene | Band | Uniform skip | Group | Local | Group change | Local change |
|---|---:|---:|---:|---:|---:|---:|
| rock | 100% | 0.292 | 0.291 | 0.291 | -0.3% | -0.3% |
| rock | 10% | 0.154 | 0.154 | 0.154 | +0.0% | +0.0% |
| id256 | 100% | 5.898 | 6.007 | 5.691 | +1.8% | -3.5% |
| ordinary | 0% | 0.125 | 0.125 | 0.125 | +0.0% | +0.0% |
| reactive | 10% | 1.868 | 1.531 | 1.293 | -18.0% | -30.8% |
| reactive | 100% | 6.164 | 6.289 | 6.142 | +2.0% | -0.4% |
| ordinary | 100% | 4.205 | 2.769 | 2.603 | -34.1% | -38.1% |

A separate 16-frame replay with GPU counters measured the share of full-grid thread groups and valid 16-cell thread footprints entering the State branch. These logical counts exclude painting and drawing. They do not measure hardware memory transactions. All three variants reported identical scheduling and uniform temperature skip coverage.

| Scene | Uniform groups / threads | Group groups / threads | Local groups / threads |
|---|---:|---:|---:|
| Moving sand, water and oil | 99.29% / 98.90% | 0% / 0% | 0% / 0% |
| Random IDs | 99.83% / 99.50% | 65.18% / 64.98% | 65.18% / 1.68% |
| Mixed reactions | 100% / 93.83% | 99.96% / 93.79% | 99.96% / 58.53% |

Local won all three runs in both primary scenes. Including 800 by 800 SDR composition without Present, total P95 fell from 4.320 to 2.686 ms for ordinary motion and from 6.391 to 5.865 ms for random IDs. The 10% reactive band varied substantially with order. Run three also showed elevated idle and rock times. All samples remain included.

### Fused shader component benchmark (24 bits)

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/components1.log --timeout 150 -- --component-bench --size 8192 --order 1
```

This benchmark compiles five omissions against the automatic tile classifier with uniform temperature skipping. It changes only the dense and tiled fused kernels. The motion-only and heat-only kernels stay intact. Each variant keeps the three 8-bit cell planes. Startup assertions check the five behaviors in isolated blocks and compare dense and tiled outputs.

| Label | Disabled in the fused kernels |
|---|---|
| full | Nothing |
| noCond | Four conductive exchanges per block. Temperature still travels with moving cells. |
| noPhase | Evaporation, condensation, melting and solidification. Thermal ignition and fire heating remain enabled. |
| noPair | Contact class and rule lookup and contact products. Thermal changes and fire aging remain enabled. |
| noState | State reads, resets, transport, writes and flame aging. State stays at its original location. |
| noSwap | All movement masks, including sinking, diagonal and lateral flow, rising steam and transport of state and heat by motion. |

Two measurements answer different questions.

- **Same input** measures a single full-grid dispatch. At each step the six kernels receive fresh copies of the same reference ID, state and heat planes and use the same partition phase. The reference advances with the unmodified scheduler. The three scratch planes add 192 MiB at 8192 squared during this replay. GPU timestamps bracket only the dispatch, including its resource transitions. Copies and reference stepping are outside the interval. After 12 warmup steps, 120 steps rotate execution order on every step.
- **Automatic** measures the simulation portion of a frame with eight steps, including classification and indirect scheduling. Each variant evolves its own grid with matching seeds refreshed every 16 frames. This uses 16 warmup frames and 120 measured frames. Total P95 includes 800 by 800 SDR composition without Present. Fused coverage comes from a separate 16-frame replay, including dense dispatches. Changes to tile activity can bring unchanged specialized kernels back into use.

RX 9070, Release, 8192 squared. Medians of six runs with orders 1, 4, 2, 5, 3, 6. Scene 11 uses random material IDs and scene 16 uses the mixed reaction workload. Times are GPU ms. Savings are relative to the full kernel within the same scene and measurement. Negative values mean the omission took longer. These marginal differences overlap and cannot be added.

| Scene | Variant | Same input P50 | Step saved | Auto P50 | Auto saved (ms) | Auto saved | Total P95 | Fused |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| 11 | full | 0.69379 | +0.0% | 5.9150 | +0.0000 | +0.0% | 6.4330 | 100.000% |
| 11 | noCond | 0.70216 | -1.2% | 6.5650 | -0.6500 | -11.0% | 6.7360 | 100.000% |
| 11 | noPhase | 0.68714 | +1.0% | 6.4530 | -0.5380 | -9.1% | 6.6285 | 100.000% |
| 11 | noPair | 0.74688 | -7.7% | 6.6085 | -0.6935 | -11.7% | 6.7670 | 100.000% |
| 11 | noState | 0.59388 | +14.4% | 5.2565 | +0.6585 | +11.1% | 5.4375 | 100.000% |
| 11 | noSwap | 0.58612 | +15.5% | 4.8850 | +1.0300 | +17.4% | 5.0795 | 66.284% |
| 16 | full | 0.69545 | +0.0% | 6.1770 | +0.0000 | +0.0% | 6.4160 | 100.000% |
| 16 | noCond | 0.71382 | -2.6% | 6.5180 | -0.3410 | -5.5% | 6.6750 | 100.000% |
| 16 | noPhase | 0.69038 | +0.7% | 6.4595 | -0.2825 | -4.6% | 6.6215 | 100.000% |
| 16 | noPair | 0.75329 | -8.3% | 6.6380 | -0.4610 | -7.5% | 6.7865 | 100.000% |
| 16 | noState | 0.60281 | +13.3% | 5.3235 | +0.8535 | +13.8% | 5.4895 | 100.000% |
| 16 | noSwap | 0.69053 | +0.7% | 6.4740 | -0.2970 | -4.8% | 6.6510 | 100.000% |

In scene 11 the largest same-input reductions came from suppressing motion and state. Removing motion also reduced fused coverage to 66.284% in automatic replay. State removal improved both scenes across all six runs. Removing contact reactions slowed both scenes even on identical inputs. FXC cs_5_0 emitted 16 table loads for noPair versus 48 for full, and noState eliminated all four state loads and stores per thread. Static bytecode counts alone cannot explain the timing differences. No hardware performance counters were collected.

### Reaction class masks (24 bits)

Select **Storage > 24-bit auto tiles + uniform skip + reaction masks** or **filtered reaction masks**. Both modes use the original uniform temperature skip path with the same 192 MiB of cell storage at 8192 squared. They retain the original two material lookups per cell. The mask table adds 128 bytes to the existing material and rule buffer.

On each rule upload, bit B in row A is set when ordered class pair (A, B) has a nonzero rule. Six of the 1024 entries are enabled by default. The direct version tests the bit for each edge before loading the full product rule. The filtered version also marks classes that appear on either side of any rule in bit 31 of their material entries. It rejects packed blocks without a possible edge across the two diagonals and iterates only lanes with two participating endpoints. Both versions preserve horizontal precedence and keep thermal transitions independent of the contact mask. FXC cs_5_0 disassembly shows conditional branches guarding rule loads in both kernels.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/rowmask1.log --timeout 150 -- --mask-bench --size 8192 --order 1
```

The benchmark checks all 65,536 ordered ID pairs and compares all three planes to the uniform-skip control through 133 steps on 1024 squared, with brush and seam checks. Timings below are medians of three GPU simulation P50s in ms on an RX 9070, Release, 8192 squared, eight passes per frame, 16 warmup frames and 120 measured frames. Orders 1, 2 and 3 rotate the three kernels through all positions. Positive changes indicate higher elapsed time.

| Scene | Band | Control | Direct mask | Filtered mask | Direct change | Filtered change |
|---|---:|---:|---:|---:|---:|---:|
| rock | 100% | 0.291 | 0.290 | 0.291 | -0.3% | +0.0% |
| rock | 10% | 0.154 | 0.154 | 0.154 | +0.0% | +0.0% |
| id256 | 100% | 5.992 | 6.398 | 6.604 | +6.8% | +10.2% |
| ordinary | 0% | 0.125 | 0.125 | 0.125 | +0.0% | +0.0% |
| reactive | 10% | 1.057 | 1.040 | 1.046 | -1.6% | -1.0% |
| reactive | 100% | 6.272 | 5.845 | 6.448 | -6.8% | +2.8% |
| ordinary | 100% | 4.222 | 4.236 | 4.205 | +0.3% | -0.4% |

The random ID scene ran fused work across the grid. Total GPU P95 including 800 by 800 SDR composition without Present was 6.435, 6.621 and 6.744 ms in table order. Both mask variants lost to the control in all three random-ID runs. The direct mask saved 6.8% in the full-width mixed reaction scene. The narrow reaction band was sensitive to test order.

A separate dense replay of the first measured random-ID seed over 16 frames (128 passes) covered 8,588,886,016 edge pairs. Direct masking tested every pair. Candidate filtering needed 972,213 mask tests. Both issued 16,456 logical product rule lookups (0.000192% of pairs). The replay uses GPU counters for passing branches and filtered candidates. These counts do not measure physical memory transactions or cache misses. The timed shaders have no instrumentation. All three variants reported identical tile coverage in the scheduling replay.

### Single material lookup with automatic tiles (24 bits)

Choose **Storage > 24-bit auto tiles + uniform skip + single material lookup**. This variant uses the same three 8-bit planes (192 MiB at 8192 squared), active lists, dense fallback, uniform temperature skip and 32 by 32 reaction matrix as the control. The control already stores class and motion in the same uint. It fetches the original ID's class before contact reactions and reads movement properties using the resulting ID after reactions and phase changes.

The new 256-entry table keeps density in bits 0..6, lateral flow in bit 7, a motion XOR correction in bits 8..15, the palette in bits 16..26 and the reaction class in bits 27..31. A thread loads one entry for each of its 16 input cells. After contact and thermal conversions it applies the correction only to changed lanes. The CPU derives the corrections from the rules and thermal products at upload. Each source ID must have one common motion byte across its possible conversion products. The experimental path rejects conflicting products. The control still supports them.

FXC cs_5_0 with optimization level 3 emitted 48 structured loads from t0 per thread in the control and 32 in the experiment for dense, fused tile and motion kernels. The 16 reaction matrix reads stay the same. The dense shader's declared temporary register count rose from 29 to 34. These bytecode counts do not measure GPU bandwidth or physical register use. Heat-only work is unchanged.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/delta1.log --timeout 150 -- --reuse-bench --size 8192 --order 1
```

The test compares all three planes against the uniform-skip control on 1024 squared through 133 steps, including thermal brush edits and a separate temperature seam test. RX 9070, Release, 8192 squared, eight passes per frame, 16 warmup frames and 120 measured frames. Times in ms are medians over six runs with orders 1, 2, 3, 4, 5, 2. Positive savings indicate lower simulation time. Total P95 includes 800 by 800 SDR composition without Present. Fused coverage is measured in a separate replay.

| Scene | Band | Control P50 | Single P50 | Time saved | Total P95 control / single | Fused control / single |
|---|---:|---:|---:|---:|---:|---:|
| rock | 100% | 0.2910 | 0.2910 | +0.0% | 0.3560 / 0.3555 | 0.000% / 0.000% |
| rock | 10% | 0.1540 | 0.1540 | +0.0% | 0.1950 / 0.1960 | 0.000% / 0.000% |
| id256 | 100% | 5.8925 | 5.8450 | +0.8% | 6.4260 / 6.2665 | 100.000% / 100.000% |
| ordinary | 0% | 0.1250 | 0.1250 | +0.0% | 0.1620 / 0.1630 | 0.000% / 0.000% |
| reactive | 10% | 1.8550 | 1.5695 | +15.4% | 1.9480 / 1.9010 | 15.675% / 15.675% |
| reactive | 100% | 6.1700 | 6.1595 | +0.2% | 6.3710 / 6.3735 | 100.000% / 100.000% |
| ordinary | 100% | 4.2150 | 4.1410 | +1.8% | 4.4420 / 4.3445 | 0.000% / 0.000% |

The random-ID workload used fused updates throughout. Five of six runs improved, with a median paired saving of 0.8%. Run two regressed by 2.0% and reached 8.520 ms total P95. All runs remain in the table. Partial reactive times vary strongly with order, so the 10% band result is inconclusive. The two paths reported matching motion, heat, fused and uniform skip coverage for every case.

### Groupshared multi-step fusion (24 bits)

Select **Storage > 24-bit dense groupshared x2**, **x4** or **x8**. Selecting a batch raises the pass count to at least its size. Choose eight passes to reproduce the benchmark. This experiment runs fused motion, contact reactions and heat on the entire grid. The existing automatic scheduler with uniform temperature skipping remains a separate control. The dense control runs the same 24-bit rules once per dispatch without classification.

Each group stages a 32 by 32 interior of packed words plus a halo in three groupshared arrays. Each word covers four separate strips. The load rotates bytes at strip seams. The horizontal partition shifts every other step and the vertical partition shifts every step. For B steps the halo on each side is B/2 + 1 words horizontally and B rows vertically. Groups synchronize after loading and after each local phase. Only the interior is written back. An explicit uniform branch selects the source because FXC compiled ternary loads into reads of both buffer sets.

All groups read the same snapshot. Dispatches alternate between the original three SoA planes and a scratch UAV holding three contiguous planes. At 8192 squared this adds 192 MiB for a total of 384 MiB of grid storage. An odd number of batches requires copying the final result back to the original planes. The eight-step case includes this cost. Grids smaller than 128 and leftover passes use the dense single-step kernel.

| Batch | Staged words per plane | Shared bytes per group | Extra 2 by 2 updates | Dispatches per 8 passes |
|---|---:|---:|---:|---:|
| 2 | 36 x 36 | 15,552 | 19.6% | 4 |
| 4 | 38 x 40 | 18,240 | 40.9% | 2 |
| 8 | 42 x 48 | 24,192 | 88.2% | 1 + copy back |

The update overhead is a geometric estimate for interior groups over four partition phases. For example, the four-step kernel averages 18.5 by 19.5 active threads per phase versus 16 by 16 in the dense control. This counts redundant halo computation and excludes synchronization, memory stalls and edge clipping.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/shared-final1.log --timeout 150 -- --shared-bench --size 8192 --order 1
```

The benchmark checks every ID, state and temperature against dense stepping after 8 and 18 passes on 128, 800 and 1024 square grids. The second interval exercises an odd starting phase and a single-step remainder. Timings below are medians of five GPU simulation P50s in ms on an RX 9070, Release, 8192 squared. Each run uses eight passes per frame, 16 warmup frames, 120 measured frames and a seed refresh every 16 frames. Orders 1, 3, 5, 2, 4 rotate each variant through all five positions.

| Full-width scene | Auto + uniform skip | Dense | Shared x2 | Shared x4 | Shared x8 |
|---|---:|---:|---:|---:|---:|
| Random IDs | 5.896 | 5.790 | 8.184 | 7.937 | 11.984 |
| Mixed reactions | 6.174 | 6.083 | 8.542 | 8.309 | 12.043 |
| Sand, water and oil | 4.202 | 5.610 | 7.700 | 7.450 | 11.180 |

For the 256-ID scene, x4 increased simulation time by 34.6% versus automatic scheduling and 37.1% versus single-step dense dispatch. Median total GPU P95 including 800 by 800 SDR composition without Present was 6.423, 6.026, 8.381, 8.191 and 12.607 ms in table order. All three shared variants lost to both controls in every random-ID run. The ordinary scene also loses the automatic scheduler's motion-only temperature skip. Hardware counters were not collected.

### Packed state and temperature

Select **Storage > Auto tiles: 8-bit ID + 4-bit state + 4-bit temperature**. The first SoA plane retains all 256 material IDs. The second byte holds state in bits 0-3 and temperature in bits 4-7. At 8192 squared these two planes use 128 MiB, down from 192 MiB for three planes. Motion moves the whole byte with the ID. Heat and fused kernels unpack the fields and merge their updates. Automatic tile classification stays enabled. There is no separate temperature plane to skip, so this mode omits uniform summaries and its skipped counter is always zero.

Temperature maps to the nearest of 16 levels using integer division of (t + 8) by 17. Conduction transfers a rounded quarter of the difference, conserving the pair sum and stopping at a one-level difference. Water evaporates at 6 or higher and steam condenses at 5 or lower. Rock melts at 12 and lava solidifies at 11. Oil ignites at 8 and wood at 9. Fire stays at 15 and its state counter ticks once every four phases. The coarser fields change shades, fire timing and thermal evolution. Timings include those changes.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/nibble1.log --timeout 120 -- --nibble-bench --size 8192 --passes 8 --order 1
```

RX 9070, Release, 8192 squared, eight material passes per frame, 16 warmup and 120 measured frames per case. The table reports medians across six runs with orders 1, 2, 3, 2, 1, 2. The 24-bit control uses uniform temperature skipping. P50 measures GPU simulation in ms. Total P95 includes 800 by 800 SDR composition without Present. Fused coverage comes from a separate 16-frame replay.

| Scene | Band | 24-bit P50 | 16-bit P50 | Time saved | Total P95 24 / 16 | Fused 24 / 16 |
|---|---:|---:|---:|---:|---:|---:|
| rock | 100% | 0.2910 | 0.2835 | +2.6% | 0.3550 / 0.3150 | 0.000% / 0.000% |
| rock | 10% | 0.1540 | 0.1400 | +9.1% | 0.1950 / 0.1650 | 0.000% / 0.000% |
| id256 | 100% | 5.8900 | 5.5145 | +6.4% | 6.2610 / 5.7215 | 100.000% / 100.000% |
| ordinary | 0% | 0.1250 | 0.1110 | +11.2% | 0.1615 / 0.1355 | 0.000% / 0.000% |
| reactive | 10% | 1.4285 | 0.9795 | +31.4% | 1.5475 / 1.0340 | 15.675% / 15.661% |
| reactive | 100% | 6.1670 | 5.7615 | +6.6% | 6.3990 / 5.9180 | 100.000% / 100.000% |
| ordinary | 100% | 4.2345 | 4.2060 | +0.7% | 4.5310 / 4.4650 | 0.000% / 0.000% |

The random ID case used fused work throughout. Packed simulation won five runs at 5.426 to 5.597 ms. Run three regressed to 8.547 ms against 5.953 ms and remains in the sample. Ordinary full-width motion already skips nearly all temperature traffic in the control. The partial reactive control varied strongly with order (1.022 to 1.875 ms), so its savings estimate is unstable.

### Uniform temperature skip

Choose **Storage > Auto tiles + uniform temperature skip**. The original automatic tile option is the control. The motion kernel skips all temperature loads and stores for flagged groups. Heat-only work, fused passes, painting and rendering retain temperature access.

A GPU summary stores the common temperature plus one per packed 32 by 32 half-tile. Zero means unknown or mixed. Aligned phases reduce the temperature range when a summary needs rebuilding. Already flagged motion groups reuse the summary without resampling. The classifier requires matching positive tags in both halves, the next row and the neighboring packed column, including strip wrap. This conservative test can reject safe tiles. Edits and shifted thermal changes invalidate affected summaries. The extra summary data uses 64 KiB at 8192 squared plus one counter. No additional grid pass is needed.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/uniform1.log --timeout 120 -- --uniform-bench --size 8192 --order 1
```

RX 9070, Release, 8192 squared, eight material passes per frame, 16 warmup frames and 120 measured frames. Medians across four runs with orders 1, 2, 3, 2. GPU times are in ms. Positive savings indicate shorter simulation time. Total P95 includes 800 by 800 SDR composition without Present. The coverage pair gives motion-only and flagged tiles as shares of all tiles per material pass over a separate 16-frame replay. The flag counter measures scheduling decisions. Hardware bandwidth was not profiled.

| Scene | Band | Auto P50 | Skip P50 | Time saved | Total P95 auto / skip | Motion / skipped |
|---|---:|---:|---:|---:|---:|---:|
| rock | 100% | 0.2875 | 0.2910 | -1.2% | 0.3500 / 0.3770 | 0.000% / 0.000% |
| rock | 10% | 0.1535 | 0.1540 | -0.3% | 0.2015 / 0.2045 | 0.000% / 0.000% |
| id256 | 100% | 5.8815 | 5.9330 | -0.9% | 6.2065 / 6.4630 | 0.000% / 0.000% |
| ordinary | 0% | 0.1250 | 0.1250 | +0.0% | 0.1625 / 0.1625 | 0.000% / 0.000% |
| reactive | 10% | 1.7770 | 1.7855 | -0.5% | 1.9450 / 1.8770 | 0.000% / 0.000% |
| reactive | 100% | 6.1700 | 6.1695 | +0.0% | 6.3225 / 6.3900 | 0.000% / 0.000% |
| ordinary | 100% | 6.6990 | 4.2265 | +36.9% | 6.8525 / 4.3435 | 99.963% / 99.963% |

Every ordinary full-width run improved. The random ID workload dispatched fused work across the entire grid and had no eligible motion-only tiles. Partial reactive timings varied with run order. The 1024 squared checks compare ID, state and temperature against the automatic baseline, including hot and cold edits and a one-unit temperature discontinuity across packed boundaries.

### Automatic motion, heat and fused tiles

Select **Storage > Automatic motion / heat / fused tiles** and **Passes > 8**. The classifier scans movement and thermal timestamps over the same wrapped neighborhood. Each tile goes to at most one list segment. Three indirect kernels share the same 2 by 2 partition for each material step. This preserves exclusive word ownership during cross-tile exchanges.

- Movement in the last four steps activates material updates. They carry temperature and detect when thermal work becomes necessary.
- Thermal activity persists for 32 material steps. A heat-only tile runs on one rotating phase per eight steps. A conversion wakes movement. Temperature-only edits avoid waking movement and isothermal edits avoid waking heat unless insulation changes.
- A tile active in both categories runs the fused kernel every step. If every tile qualifies, the GPU runs the original full-grid kernel for 60 steps and refreshes timestamps with four tracked fused steps. The first four steps after reset also run fused.
- Idle tiles have no simulation work. Classification and zero-sized indirect commands still cost time. Local conduction frequency changes with activity, so thermal trajectories can differ from either fixed schedule.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/hybrid1.log --timeout 120 -- --hybrid-bench --size 8192 --order 1
```

RX 9070, Release, 8192 squared, eight material steps, 16 warmup and 120 measured frames per run. Median of three rotated runs using orders 1, 2 and 3. Simulation P50 is in GPU ms. Changes compare automatic time to fused and split respectively. Total P95 includes 800 by 800 SDR composition without Present in fused / split / automatic order. The last column averages dispatch coverage per material step over a separate 16-frame replay. Full-grid updates count as fused. The rock bed spans the lower half. Its 6.348% average heat-only coverage corresponds to 50.78% of tiles on one step in eight.

| Scene | Band | Fused x8 | Split x1 | Auto | Change vs fused / split | Total P95 ms | Auto motion / heat / fused |
|---|---:|---:|---:|---:|---:|---:|---:|
| rock | 100% | 2.614 | 0.250 | 0.287 | -89.0% / +14.8% | 2.996 / 0.444 / 0.331 | 0.000% / 6.348% / 0.000% |
| rock | 10% | 0.504 | 0.113 | 0.153 | -69.6% / +35.4% | 0.729 / 0.441 / 0.193 | 0.000% / 0.992% / 0.000% |
| id256 | 100% | 6.054 | 6.890 | 6.079 | +0.4% / -11.8% | 6.586 / 7.229 / 6.622 | 0.000% / 0.000% / 100.000% |
| ordinary | 0% | 0.075 | 0.086 | 0.125 | +66.7% / +45.3% | 0.118 / 0.441 / 0.164 | 0.000% / 0.000% / 0.000% |
| reactive | 10% | 0.988 | 1.428 | 1.046 | +5.9% / -26.8% | 1.390 / 1.841 / 1.172 | 0.000% / 0.000% / 15.675% |
| reactive | 100% | 6.138 | 7.252 | 6.168 | +0.5% / -14.9% | 6.508 / 7.592 / 6.580 | 0.000% / 0.000% / 100.000% |
| ordinary | 100% | 6.418 | 6.701 | 6.754 | +5.2% / +0.8% | 6.784 / 7.036 / 7.075 | 99.963% / 0.000% / 0.000% |

The 10% reactive case varied with run order. At 1024 squared the tests check dense and motion parity, all three simultaneous lists for disjoint ownership, mixed updates against a fused step, heat brush wake and rock temperatures at equal conduction counts.

### Separate material and heat activity lists

Choose **Passes > 8** and **Storage > Split heat: 1 pass/frame** or **Split heat: 2 passes/frame**. The original **SoA 32 classes + temperature** mode runs conduction on every movement pass. The split kernels still transport temperature with each swap and heat burning cells. Conduction and thermal transformations run after material pass 8 or after passes 4 and 8. Each heat pass advances its own block phase. This reduces diffusion per frame and can delay threshold crossings. Fire aging stays on the material clock.

Each list has independent timestamps and GPU dispatch arguments. The material path retains adaptive full-grid dispatch. The thermal path always compacts its own tiles. Temperature swaps and reactions wake heat work. Heat transfer alone keeps only heat tiles awake. Thermal conversions wake the material neighborhood for subsequent movement. At 8192 squared the second list and timestamps require another 96 KiB plus 12 argument bytes before alignment. The three cell planes still occupy 192 MiB.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/split.log --timeout 120 -- --split-heat-bench --size 8192 --order 1
```

RX 9070, Release. The benchmark fixes eight material passes and rotates the three modes using orders 1, 2 and 3. Results are medians across the three runs, each with 16 warmup frames and 120 measured frames. GPU simulation P50 includes both lists. Savings compare split x1 and x2 against fused x8. Total P95 includes 800 by 800 SDR composition without Present, in x8 / x1 / x2 order. Coverage columns give the mean scheduled percentage per pass for movement / heat over the last eight frames of a separate 16-frame replay. Scene resets and the initial untimed frame follow the thermal benchmark below. The random ID loop starts immediately.

| Scene | Band | Fused x8 ms | Split x1 ms | Split x2 ms | Time saved x1 / x2 | Total P95 ms | x1 coverage | x2 coverage |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| rock | 100% | 2.619 | 0.249 | 0.416 | +90.5% / +84.1% | 2.736 / 0.442 / 0.754 | 0.00% / 50.78% | 0.00% / 50.78% |
| rock | 10% | 0.501 | 0.113 | 0.146 | +77.4% / +70.9% | 0.555 / 0.440 / 0.755 | 0.00% / 7.93% | 0.00% / 7.93% |
| id256 | 100% | 5.915 | 6.819 | 6.973 | -15.3% / -17.9% | 6.163 / 7.102 / 7.398 | 100.00% / 100.00% | 100.00% / 100.00% |
| ordinary | 0% | 0.074 | 0.085 | 0.090 | -14.9% / -21.6% | 0.117 / 0.439 / 0.756 | 0.00% / 0.00% | 0.00% / 0.00% |
| reactive | 10% | 1.170 | 1.490 | 1.582 | -27.4% / -35.2% | 1.323 / 1.757 / 2.075 | 15.70% / 15.69% | 15.69% / 15.67% |
| reactive | 100% | 6.162 | 7.190 | 7.648 | -16.7% / -24.1% | 6.328 / 7.417 / 7.934 | 100.00% / 100.00% | 100.00% / 100.00% |

In the rock bed the original shared list covered 50.78% at full width and 7.94% at 10% width. Split movement slept throughout the measured interval. Full-width heat coverage averaged 60.01% at x1 and 53.86% at x2 across all 16 replay frames because the initial four thermal phases cover the whole grid. This startup cost recurs on each reset and affects P95. Random IDs kept both lists at 100%, requiring additional full-grid passes. The 10% reactive timing varied with run order.

At 512 squared both split rates were checked against forced full coverage at the same cadence, including temperature-only brush edits. A separate test melts a patch of sleeping rock and checks that motion wakes on the following pass.

### Independent 8-bit temperature

Choose **Storage > SoA 32 classes + temperature** and **Scene > Lava, steam and burning wood**. Select **Reactions > Heat brush (240)** or **Cold brush (0)** and use the left button. Select a material to resume painting. Red and blue tints indicate temperatures above and below ambient. The temperature plane uses the same four-strip packing as IDs and state. It adds 64 MiB at 8192 squared for a total of 192 MiB of cell buffers.

Temperature uses game units from 0 to 255. Ambient is 24, fresh steam 120, lava 240 and fire 255. Each phased block exchanges a quarter of the signed difference along horizontal edges then vertical edges, rounding toward zero. Walls insulate. Air conducts. Differences under four stop transferring heat. There is no latent heat, material-specific conductivity or ambient cooling. Fire maintains 255 until it expires. Contact products skip thermal conversion for one pass. Rock melts at 200 or above, lava solidifies at 180 or below, water evaporates at 100 or above, and steam condenses at 80 or below. Oil ignites at 135 and wood at 155. Temperature follows the same exchange masks as ID and state.

The dense and sparse kernels both integrate heat in the movement pass. Thermal edits and heat transfer mark the existing activity timestamps even when IDs are unchanged. A tile can sleep once its neighborhood has stopped changing for four phases. The existing 85% dense dispatch threshold is unchanged. The benchmark checks heat conservation across insulated test edges, movement, transitions, packed seams, stationary brush wake and return to sleep. It compares all three planes with full-grid updates through 136 passes.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/heat.log --timeout 120 -- --thermal-bench --size 8192 --passes 8 --order 1
```

RX 9070, Release, 8192 squared, 8 passes per frame, 16 warmup frames and 120 samples. Medians of four runs with orders 1, 2, 3, 2. Times are GPU milliseconds. Paired fields show the 32-class baseline followed by thermal. Total P95 includes 800 by 800 SDR composition without Present. Coverage and dense share are measured by replaying the first timed 16-frame interval outside the timing queries. Coverage counts full-grid passes as 100% and tiled passes by list size. Dense share counts passes that use the full-grid kernel.

The ordinary and reactive bands follow the class benchmark below. The stationary rock bed fills the bottom half. Inside its band, alternating 16-row stripes start at 160 and 24, below the melting threshold. Rock frames therefore isolate heat activity without moving cells. Scenes refresh every 16 frames with eight untimed settling passes except id256, which starts measuring immediately. Coverage describes this interval, not long-term equilibrium.

| Scene | Band | Baseline P50 | Heat P50 | Extra ms | Change | Coverage | Dense share | Total P95 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| ordinary | 0% | 0.0690 | 0.0740 | +0.0050 | +7.2% | 0.000% / 0.000% | 0.00% / 0.00% | 0.1010 / 0.1160 |
| ordinary | 10% | 0.5325 | 0.9715 | +0.4390 | +82.4% | 15.619% / 15.619% | 0.00% / 0.00% | 0.5700 / 1.0460 |
| ordinary | 100% | 3.9930 | 6.2290 | +2.2360 | +56.0% | 100.000% / 100.000% | 93.75% / 93.75% | 4.1160 / 6.4010 |
| reactive | 10% | 0.5695 | 1.0655 | +0.4960 | +87.1% | 15.672% / 15.675% | 0.00% / 0.00% | 0.6165 / 1.1710 |
| reactive | 50% | 2.3570 | 3.4360 | +1.0790 | +45.8% | 56.278% / 56.273% | 0.00% / 0.00% | 2.4395 / 3.5580 |
| reactive | 100% | 3.9765 | 6.1165 | +2.1400 | +53.8% | 100.000% / 100.000% | 93.75% / 93.75% | 4.1035 / 6.2935 |
| rock | 10% | 0.0690 | 0.5020 | +0.4330 | +627.5% | 0.000% / 7.935% | 0.00% / 0.00% | 0.0990 / 0.5470 |
| rock | 100% | 0.0690 | 2.6200 | +2.5510 | +3697.1% | 0.000% / 50.781% | 0.00% / 0.00% | 0.1000 / 2.7405 |
| id256 | 100% | 3.9425 | 5.8545 | +1.9120 | +48.5% | 100.000% / 100.000% | 93.75% / 93.75% | 4.0610 / 6.1880 |

### 32 reaction classes for 256 IDs

Select **Storage > SoA adaptive + 32 reaction classes**, then **Scene > 256 ID loop**. The original **SoA adaptive + reaction table** remains available. Both use the same grid layout, material IDs, initial states and adaptive scheduling.

The upper byte of each material property holds a class index. Classes 27 through 31 are water, lava, oil, wood and fire respectively. Other IDs share classes 0 through 26 by density, with high ranks capped at 26 and steam and rock assigned to 26. The CPU converts the existing rules into 1024 four-byte entries at initialization. The low two bytes specify product IDs and the upper two bytes select endpoints to replace. An unchanged endpoint keeps its original ID. If IDs sharing a class require incompatible rules, initialization fails so the developer can revise the mapping or use the full matrix. The GPU matrix shrinks from 256 KiB to 4 KiB. The shader looks up each input class once and reuses it across both edges.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/classes.log --timeout 120 -- --reaction-class-bench --size 8192 --passes 8 --order 1
```

RX 9070, 8192 squared, Release, 8 passes per frame, 16 warmup and 120 measured frames. Medians of four runs with orders 1, 2, 3, 2. Band is initial width. The id256 loop uses random IDs 1 through 254 on half the interior, air elsewhere and walls at the perimeter. GPU times in ms. Negative changes indicate less simulation time. Total P95 includes 800 by 800 SDR output without Present.

| Workload | Band | 256 P50 | 32 P50 | Delta ms | Change | Total P95 256 / 32 |
|---|---:|---:|---:|---:|---:|---:|
| ordinary | 0% | 0.0695 | 0.0690 | -0.0005 | -0.7% | 0.1015 / 0.1000 |
| ordinary | 10% | 0.5425 | 0.6000 | +0.0575 | +10.6% | 0.6420 / 0.6435 |
| ordinary | 50% | 1.8870 | 2.2580 | +0.3710 | +19.7% | 2.1055 / 2.3945 |
| ordinary | 100% | 3.9650 | 3.9660 | +0.0010 | +0.0% | 4.2315 / 4.3525 |
| reactive | 0% | 0.0695 | 0.0690 | -0.0005 | -0.7% | 0.1000 / 0.1005 |
| reactive | 10% | 0.6435 | 0.6365 | -0.0070 | -1.1% | 0.8225 / 0.7780 |
| reactive | 50% | 2.1515 | 2.3925 | +0.2410 | +11.2% | 2.3850 / 2.5380 |
| reactive | 100% | 3.9725 | 3.9570 | -0.0155 | -0.4% | 4.2800 / 4.1680 |
| burst | 100% | 3.8955 | 3.9195 | +0.0240 | +0.6% | 4.0460 / 4.0860 |
| id256 | 100% | 5.9255 | 3.9305 | -1.9950 | -33.7% | 6.1170 / 4.1340 |

Partial-band measurements varied with run order. The 32-class kernel was faster in all four random ID runs. Tests compare both ID and state across 65536 ordered input pairs with the default rules and through 136 passes on four scenes. The random ID test stresses table addressing with the same three reactions as the original benchmark.

### 256 by 256 reaction matrix

Choose **Storage > SoA adaptive + reaction table** and **Scene > Lava, steam and burning wood**. The Reactions brushes work with both reaction kernels. The original **SoA adaptive + reactions** option keeps the hardcoded rules.

The matrix follows the 256 material properties in the same GPU buffer. Each of 65536 ordered pairs uses one 32-bit entry (256 KiB total). The two low bytes hold changes to XOR into the first and second IDs. A zero entry leaves both cells untouched. Edit `defaultReactions()` in `main.cpp` to register pairs with `add(a, b, productA, productB)`. It also fills the reverse direction for distinct IDs. The default table contains water/lava, oil/fire and wood/fire. The existing fire lifetime, steam movement and material properties still run in shader code.

The kernel reads the four edges of each phased 2 by 2 block using original IDs. If both axes change one cell, the horizontal change wins for that cell. Products on other cells apply independently. Changed IDs reset state, with a fresh lifetime for fire. The benchmark checks all ordered inputs with a synthetic table and compares both bytes against the hardcoded kernel on the demo, ordinary, reactive and random ID scenes.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/lut.log --timeout 120 -- --reaction-table-bench --size 8192 --passes 8 --order 1
```

RX 9070, Release, 8192 squared, 8 passes per frame, 16 warmup frames and 120 measured frames. Medians of four runs with orders 1, 2, 3, 2. Each kernel runs first twice. Both variants use the same adaptive scheduler and seeds. Ordinary, reactive and burst use the workloads below. The id256 test uses the half-full full-width ID loop with random IDs 1 through 254, air and wall boundaries, refreshed every 16 frames without settling. Coverage denotes initial band width. Times are GPU milliseconds. Total P95 includes SDR rendering and composition without Present. Positive changes indicate slower simulation.

| Workload | Band | Hardcoded P50 | Table P50 | Extra ms | Change | Total P95 hardcoded / table |
|---|---:|---:|---:|---:|---:|---:|
| ordinary | 0% | 0.0690 | 0.0690 | +0.0000 | +0.0% | 0.0980 / 0.0990 |
| ordinary | 10% | 0.6105 | 0.5835 | -0.0270 | -4.4% | 0.7085 / 0.6665 |
| ordinary | 50% | 2.2195 | 2.2110 | -0.0085 | -0.4% | 2.3365 / 2.3255 |
| ordinary | 100% | 4.0290 | 4.0190 | -0.0100 | -0.2% | 4.1550 / 4.1455 |
| reactive | 0% | 0.0690 | 0.0690 | +0.0000 | +0.0% | 0.0980 / 0.0990 |
| reactive | 10% | 0.6880 | 0.6845 | -0.0035 | -0.5% | 0.8070 / 0.7985 |
| reactive | 50% | 2.3710 | 2.3590 | -0.0120 | -0.5% | 2.4945 / 2.4940 |
| reactive | 100% | 4.0785 | 4.0215 | -0.0570 | -1.4% | 4.2855 / 4.1595 |
| burst | 100% | 3.9565 | 3.8365 | -0.1200 | -3.0% | 4.1390 / 3.9705 |
| id256 | 100% | 4.0565 | 5.8435 | +1.7870 | +44.1% | 4.2220 / 6.0635 |

The random ID case samples a larger part of the matrix even though only the same three material pairs have rules. The benchmark does not measure cache hit rates.

### Material reactions

Choose **Scene > Lava, steam and burning wood** to load the demo and enable **Storage > SoA adaptive + reactions**. The **Reactions** menu selects a left-button brush and enables the same kernel. Use Shift for water, Ctrl for oil, middle for walls and right to erase. Pause and single-step to inspect a fast reaction.

The reaction variant uses water 229 and oil 40. It reserves IDs 248 through 252 for flowing lava, wood, fire, steam and rock. These overrides are local to this variant and its benchmark control. The generic Material ID menu displays the original table. No additional cell buffers or reaction dispatches are needed.

Within each phased 2 by 2 block, a cell checks its two edge neighbors using the pre-reaction IDs. All matching contacts react simultaneously. Water becomes steam and lava becomes solid rock. Fire converts adjacent oil and wood into stationary fire. Fire consumes one of 64 state ticks per update, including ignition, and expires into air. Steam swaps vertically with air above and accumulates under obstructions. There is no heat diffusion, condensation or smoke. Contacts across a block boundary wait for a matching phase. Fire timers and reaction changes keep tiles awake. The same rules run in sparse and dense passes.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/chem.log --timeout 120 -- --reaction-bench --size 8192 --passes 8 --order 1
```

The inert control uses the adaptive scheduler, identical initial bytes and the same density and rendering tables with reaction code compiled out. The ordinary band contains only sand, water and oil. The reactive band replaces three of sixteen equally likely material slots with lava, wood and fire. Each band starts half occupied and repeats across all four packed strips. The rest is a level sand bed. Band width describes initialization, not measured scheduling coverage. The ordinary test isolates rule overhead. Reactive trajectories, motion and sleep coverage can diverge after the first update.

The regular tests reseed every 16 frames and run eight untimed passes after each reset. Burst reseeds every frame and times the first eight passes. Reset writes are excluded. RX 9070, Release, 8192 squared, eight passes, 16 warmup and 120 measured frames per run. Four runs used orders 1, 2, 3, 2 so each kernel ran first twice. Values are medians of per-run GPU timings in ms. Total P95 includes 800 by 800 SDR rendering and composition without Present.

| Workload | Band | Inert P50 | Reactions P50 | Extra ms | Change | Total P95 off / on |
|---|---:|---:|---:|---:|---:|---:|
| ordinary | 0% | 0.0670 | 0.0670 | +0.0000 | +0.0% | 0.1025 / 0.0975 |
| ordinary | 10% | 0.6135 | 0.5870 | -0.0265 | -4.3% | 0.9600 / 0.9765 |
| ordinary | 50% | 2.1380 | 2.1170 | -0.0210 | -1.0% | 2.5540 / 2.6030 |
| ordinary | 100% | 4.2620 | 4.2300 | -0.0320 | -0.8% | 4.5670 / 4.5685 |
| reactive | 0% | 0.0675 | 0.0670 | -0.0005 | -0.7% | 0.1030 / 0.0995 |
| reactive | 10% | 0.7135 | 0.6670 | -0.0465 | -6.5% | 1.1325 / 1.1135 |
| reactive | 50% | 2.3240 | 2.3475 | +0.0235 | +1.0% | 2.7625 / 3.0290 |
| reactive | 100% | 4.3065 | 4.4125 | +0.1060 | +2.5% | 4.6260 / 4.7060 |
| burst | 100% | 4.1590 | 4.4035 | +0.2445 | +5.9% | 4.5835 / 4.6360 |

Tests cover individual products, flame lifetime, rising steam, contacts across a packed strip seam and tile row, inert parity on ordinary materials and exact agreement with the full-grid reaction kernel.

### GPU active tiles

Select **Storage > SoA active tiles (ExecuteIndirect)**. The indirect variant shares the SoA Skip exchange masks, phase offsets, seam rotation and state updates. Each tile spans 32 packed words by 64 rows, covering four separated 32 by 64 regions. At 8192 squared this gives 64 by 128 tiles. Metadata adds 96 KiB plus 12 bytes of dispatch arguments before allocation alignment.

Each pass resets the argument buffer to (0, 2, 1). A GPU scan checks the last exchange timestamps of both halves of each tile and its eight neighbors, wrapping across the packed seam. It appends eligible coordinates and increments X. ExecuteIndirect launches two 16 by 16 groups per entry. Each group records the pass of its latest exchange. A tile can sleep after four unchanged phases across its neighborhood. Resets wake the entire grid for four passes. A brush stamps only packed words with changed IDs, including wrapped columns. The neighborhood scan wakes their surrounding tiles. State-only edits need no wake because movement depends on IDs. Ordinary simulation needs no CPU count readback. The maximum grid uses 32768 entries, within the dispatch X limit.

Run the following from the repository root. Repeat with orders 2 and 3 to rotate the workloads.

```powershell
python tests/phys/run_silent.py --exe build/sand/Release/labs_pure_gpu_sandbox.exe --log build/sand/active-final1.log --timeout 120 -- --active-bench --size 8192 --passes 8 --order 1
```

Both paths start half full with alternating rows of random mobile IDs in a band repeated across the four strips and level sand elsewhere. The band sets initial conditions only. Scheduled coverage includes neighbors and recent motion, measured from GPU argument counts during a separate 16-frame replay with the first timed seed. Spatially scattered changes can wake more tiles. Each refresh every 16 frames runs eight untimed settling passes on both paths, so the results exclude reset and initial wake costs. Continuous brush input can reduce savings.

AMD Radeon RX 9070, Release, 8192 squared, 8 passes per frame, 16 warmup frames and 120 samples per run. Entries are medians of three runs in GPU milliseconds. Simulation includes list generation, argument setup and indirect execution. Total includes 800 by 800 SDR rendering and composition without Present. Paired totals list Skip first. Positive savings mean shorter simulation time.

| Band | Scheduled | Skip P50 | Active P50 | Speedup | Time saved | Total P50 | Total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0% | 0.00% | 0.826 | 0.039 | 21.18x | +95.3% | 0.866 / 0.058 | 0.949 / 0.070 |
| 1% | 6.25% | 1.271 | 0.348 | 3.65x | +72.6% | 1.311 / 0.371 | 1.425 / 0.406 |
| 5% | 10.94% | 1.343 | 0.408 | 3.29x | +69.6% | 1.384 / 0.435 | 1.513 / 0.473 |
| 10% | 15.62% | 1.565 | 0.501 | 3.12x | +68.0% | 1.605 / 0.526 | 1.705 / 0.576 |
| 25% | 29.71% | 1.896 | 1.253 | 1.51x | +33.9% | 1.938 / 1.285 | 2.032 / 1.375 |
| 50% | 54.70% | 2.619 | 2.147 | 1.22x | +18.0% | 2.663 / 2.181 | 2.757 / 2.280 |
| 75% | 79.70% | 3.495 | 3.138 | 1.11x | +10.2% | 3.550 / 3.180 | 3.675 / 3.280 |
| 85% | 90.60% | 3.657 | 3.807 | 0.96x | -4.1% | 3.712 / 3.856 | 3.796 / 3.944 |
| 90% | 95.29% | 3.903 | 4.083 | 0.96x | -4.6% | 3.962 / 4.135 | 4.044 / 4.205 |
| 100% | 99.98% | 3.862 | 4.086 | 0.95x | -5.8% | 3.917 / 4.142 | 3.994 / 4.224 |

The measured benefit changes sign between 79.70% and 90.60% coverage for this workload. The table above records the original two-path comparison. The benchmark checks empty lists, brush wake, cross-tile propagation and cell-by-cell agreement of both bytes through 256 passes.

### Adaptive GPU scheduling

Select **Storage > SoA adaptive (GPU)**. The same `--active-bench` command above measures all three paths and a moving brush. The selector writes two indirect dispatch records on the GPU. An X count of zero disables the unused kernel. No per-pass CPU readback is required.

The first four passes populate activity history. At 85% scheduled coverage the selector switches to the unmodified full-grid SoA Skip kernel for 60 passes. The list builder returns early during this interval. Four full-coverage tiled passes then rebuild timestamps before the next decision. At eight passes per frame the delay before detecting a return to sparse activity can reach eight frames. The threshold and interval are tuning choices for this experiment. Even in sparse mode the selector and unused dispatch have a cost.

The table uses the same RX 9070, grid, timing method and three rotated runs as above. Coverage comes from the fixed tiled replay. Dense share measures the percentage of adaptive replay passes running the full-grid kernel. Skip, tiles and adaptive columns show simulation P50 in ms. Adaptive total P95 includes rendering. Savings compare adaptive simulation with Skip.

| Band | Coverage | Dense share | Skip | Tiles | Adaptive | Adaptive total P95 | Savings |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0% | 0.00% | 0.00% | 0.824 | 0.038 | 0.067 | 0.101 | +91.9% |
| 1% | 6.25% | 0.00% | 1.270 | 0.353 | 0.380 | 0.433 | +70.1% |
| 5% | 10.94% | 0.00% | 1.317 | 0.344 | 0.372 | 0.420 | +71.8% |
| 10% | 15.62% | 0.00% | 1.560 | 0.505 | 0.554 | 0.608 | +64.5% |
| 25% | 29.71% | 0.00% | 1.909 | 1.283 | 1.067 | 1.134 | +44.1% |
| 50% | 54.70% | 0.00% | 2.666 | 2.065 | 2.096 | 2.193 | +21.4% |
| 75% | 79.70% | 0.00% | 3.368 | 3.208 | 3.271 | 3.363 | +2.9% |
| 85% | 90.60% | 93.75% | 3.660 | 3.872 | 3.869 | 3.945 | -5.7% |
| 90% | 95.29% | 93.75% | 3.922 | 4.088 | 3.892 | 3.999 | +0.8% |
| 100% | 99.98% | 93.75% | 3.927 | 4.160 | 3.916 | 4.131 | +0.3% |

The brush workload starts with a half-full level bed. Each 16-frame interval moves a radius-18 brush in 800-pixel display coordinates across a packed seam. The timer includes one stroke and eight passes per frame. Full-grid Skip took 0.858 ms. Fixed tiles took 0.476 ms with four forced full passes per stroke and 0.075 ms with local wake. Both use the same edit shader. Adaptive local wake took 0.102 ms. Tests check partial wake, dense entry, return to sleep after erasing the field and exact ID and state parity.

### Comparing interleaved and separate state

Select **Grid > 8192 x 8192** and **Compare > AoS vs SoA ID + state**. The comparison uses the mixed 256 ID loop unless **Scene > Mostly settled sand + active strip** is selected. The latter scene starts with a flat bed of stationary sand and a moving central band about 1/16 of the grid width. Both start half full and refresh every 16 frames. Band width is an initialization parameter, not a measurement of active fraction.

- **aos** packs two 16-bit cells per word. Each thread updates eight cells.
- **soa** uses two independent UAVs with four ID bytes or four state bytes per word. Each thread updates sixteen cells. It always reads and writes both buffers.
- **skip** uses the same SoA layout and skips the state buffer when none of a thread's sixteen cells exchange. The full ID pass still runs. This optimization assumes state does not evolve independently of movement.

All three use identical physics, seeds, initial state and state shading. The grid takes two bytes per cell in all cases. Automated tests compare complete 16-bit values at several phases through 256 passes in four scenes. The two split paths also run the scalar movement, histogram and brush tests.

### 16-bit cells

The low byte is a material ID and the high byte is independent state. A deterministic hash initializes state for each mobile particle, including brush strokes. Air and fixed walls start with state zero. The pixel shader uses the state to vary brightness from 80% through 100%. The simulation transports state without modifying it, so the comparison isolates storage and movement costs from any new reaction or temperature rules.

The 16-bit AoS kernel packs two strips per 32-bit word. It processes two 2 by 2 blocks (eight cells) per thread. The 8-bit kernel processes four blocks (sixteen cells). Both look up the same material properties. Replicating the lookup result into both bytes produces matching masks for the ID and state during all swaps. Both paths perform one dispatch per pass.

### 8-bit material IDs

Each byte is an opaque ID. A read-only GPU structured buffer holds 256 constant entries of four bytes each. Each lookup pipeline uploads an identical 1 KiB table once at initialization. Simulation reads it through t0, rendering through t1. Grid memory and dispatch count are unchanged. The benchmark measures this SRV implementation. A DX12 constant buffer with dynamically indexed arrays could have different costs.

| Entry bits | Meaning |
|---|---|
| 0 to 6 | Density from 0 to 127 |
| 7 | Allow sideways spreading with air |
| 8 and above | Palette code |

ID 0 is air and ID 255 is a fixed wall. The other 254 entries are mobile. The demo assigns 224 entries to the original 14 ranks with 16 colors each. The remaining 30 entries demonstrate 15 pairs with equal densities and different flow flags. The ID permutation separates numeric ID order from density order. The sample has 29 mobile densities and two movement styles. Edit `makeMaterials()` in `main.cpp` to change the constant properties. Changing the table can invalidate the benchmark equivalence assumptions.

One thread still processes 16 cells. It looks up each ID, packs four densities and flow flags per word, then applies the same guarded byte comparisons as 4+4. Full IDs travel with moving cells. There are no independent per-cell state bits left in this encoding.

### Generic 4+4 layout

The generic kernel stores a rank in the upper nibble and a 0 through 15 shade or state in the lower nibble. Rank determines both material identity and density. Two different ranks cannot share a density. Only rank participates in movement decisions. Every swap moves the full byte.

| Rank | Behavior | Brush shortcut |
|---|---|---|
| 0 | Air | Right |
| 1 to 7 | Liquids that spread laterally | Oil 2, water 5 |
| 8 to 14 | Granular materials | Sand 10 |
| 15 | Fixed wall | Middle |

Higher mobile ranks sink through lower ones. Equal ranks never displace each other. A diagonal move requires a lighter neighbor and destination and no vertical move in that block column pair. When blocked, liquids can spread into air. Each rank defines one material with one of these two movement styles.

Four comparisons run in parallel within a 32-bit word. For each byte, 127 + source rank - target rank lies between 112 and 142. The top bit of each result tests strictly greater density without carry or borrow across bytes. The shader expands these bits into byte masks and exchanges the original cells in place. This costs one byte per cell and one dispatch per pass.

### Specialized layouts and shared scheduling

The reference grid uses one 32-bit word per cell. The specialized packed grids use one byte per cell. Zero means air, one marks a fixed wall, 2 through 253 encode sand shades, 254 marks oil and 255 marks water. Reference threads update one disjoint 2 by 2 block in place. Packed threads update four such blocks in parallel using bit masks. Each word holds one cell from each of four equally wide vertical strips. At a strip boundary the shader rotates the neighboring word by one byte before processing and rotates it back before storing. This keeps ownership exclusive even when blocks shift horizontally. The outer wall prevents wraparound. The origin cycles through (0,0), (1,1), (1,0) and (0,1). The outer wall stays fixed. The framework inserts a UAV barrier between passes. A grain can descend at most one row per pass. Local rules prioritize falling and allow sliding into an open diagonal. There is no velocity, pressure, sleeping or free-particle collision system.

### Fluid model

Each lane uses the density order sand > water > oil > air. Walls never move. A grain above water trades places with it, moving the water up by one row. Blocked grains can also displace water diagonally underwater. Water sinks through oil. Both liquids fall into air and spread laterally over supported cells. In the specialized oil kernel, vertical swaps take priority over diagonal moves, then lateral flow. All swaps within a block are disjoint. Adding either liquid requires no extra grid memory, atomics or simulation passes. This local approximation has no pressure solver or inertia. Isolated surface cells can oscillate.

## Repeatable benchmarks

```powershell
$exe = "build/sand/Release/labs_pure_gpu_sandbox.exe"
foreach ($order in 1,2,3) {
    foreach ($passes in 4,8) {
        python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/layout$passes-r$order.log" -- --layout-bench --size 8192 --passes $passes --order $order
    }
}
foreach ($passes in 4,8) {
    python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/state$passes.log" -- --state-bench --passes $passes
    python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/id$passes.log" -- --id-bench --passes $passes
    python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/density$passes.log" -- --density-bench --passes $passes
    python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/oil$passes.log" -- --oil-bench --passes $passes
    python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/water$passes.log" -- --water-bench --passes $passes
    python tests/phys/run_silent.py --exe $exe --timeout 90 --log "build/sand/bench$passes.log" -- --bench --passes $passes
}
python tests/phys/run_silent.py --exe $exe --log build/sand/smoke.log -- --menu-smoke
```

Add `--size 8192` after `--state-bench`, `--id-bench`, `--density-bench`, `--bench`, `--water-bench` or `--oil-bench` to test one size. The dry sweep runs both formats. Each fluid sweep runs three 8-bit cases. Use `--bits 16` for stateful cells and `--bits 8` or `--bits 32` to time just one. Each benchmark starts with a small GPU readback test for gravity, grain conservation, immobile walls, initial density, brushes and SDR output. It also compares complete grids from both paths across multiple phases, sizes, strip seams and brush edits. Water tests check exact dry parity, a direct sand and water swap, lateral flow over a wall, initial material counts and conservation after 256 passes. The oil test checks conservation, walls and downward priority for all 625 local arrangements of air, wall, sand, water and oil. It also checks oil rise, the brush, material counts and exact agreement with the water kernel on an oil-free grid. The generic kernel is checked against a scalar reference for all 65,536 local rank patterns in each byte lane. Additional tests compare the oil kernel and generic material IDs over 256 passes and check conservation of complete bytes in the 14-rank scene. The ID test compares decoded cells against 4+4 at multiple phases through 256 passes. It checks all 256 IDs against a scalar simulation for 16 passes and verifies their histogram after 256 passes. The state test checks coverage of all 256 byte values, circular brush boundaries across a packed seam, exact ID parity at multiple phases, scalar 16-bit movement and conservation of ID/state pairs over 256 passes. Normal gameplay never reads cells back to the CPU.

The stress test fills half of the interior using complementary mirrored pairs. Grain count is (N - 2)^2 / 2, including stationary grains. All blocks are processed each pass. The GPU reseeds every 16 frames outside the timed interval. After 16 warmup frames, GPU timestamps measure 120 frames. Draw includes transition to shader reads, the 800 by 800 world pass and SDR composition. Total excludes CPU time, reseeding and Present. Each column is calculated independently. These timings measure GPU workload only.

### AoS and SoA on Radeon RX 9070

Release build, GPU milliseconds. The 8192 by 8192 grid uses 128 MiB for all three layouts. The two SoA buffers are 64 MiB each. The tests rotate the starting layout across three runs. Each column reports the median of three independently measured values from 120 timed frames per run. Delta is simulation P50 relative to AoS. Total includes state shading and SDR composition at 800 by 800. It excludes reseeding, CPU time and Present.

| Passes | Workload | Layout | Sim P50 | Delta | Total P50 | Total P95 |
|---:|---|---|---:|---:|---:|---:|
| 4 | mixed | aos | 1.919 | +0.0% | 1.966 | 2.028 |
| 4 | mixed | soa | 1.999 | +4.2% | 2.049 | 2.093 |
| 4 | mixed | skip | 1.948 | +1.5% | 1.999 | 2.108 |
| 4 | strip | aos | 1.938 | +0.0% | 1.983 | 2.052 |
| 4 | strip | soa | 1.998 | +3.1% | 2.045 | 2.099 |
| 4 | strip | skip | 0.976 | -49.6% | 1.019 | 1.050 |
| 8 | mixed | aos | 3.839 | +0.0% | 3.884 | 3.962 |
| 8 | mixed | soa | 3.976 | +3.6% | 4.023 | 4.137 |
| 8 | mixed | skip | 3.900 | +1.6% | 3.947 | 4.019 |
| 8 | strip | aos | 3.874 | +0.0% | 3.919 | 3.962 |
| 8 | strip | soa | 3.995 | +3.1% | 4.041 | 4.133 |
| 8 | strip | skip | 1.945 | -49.8% | 1.986 | 2.053 |

#### Simulation P50 by size, eight passes

| Side | Mixed AoS | Mixed SoA | Mixed skip | Strip AoS | Strip SoA | Strip skip |
|---:|---:|---:|---:|---:|---:|---:|
| 4096 | 0.339 | 0.356 | 0.339 | 0.346 | 0.362 | 0.233 |
| 6144 | 1.697 | 1.498 | 1.577 | 1.695 | 1.504 | 0.511 |
| 8192 | 3.839 | 3.976 | 3.900 | 3.874 | 3.995 | 1.945 |
| 10240 | 6.298 | 6.686 | 6.515 | 6.370 | 6.704 | 4.336 |
| 16384 | 16.071 | 15.780 | 15.542 | 16.043 | 15.796 | 10.289 |

### Earlier 8-bit ID vs 16-bit state performance on Radeon RX 9070

Release build, GPU milliseconds. Each column is the median of three runs of 120 timed frames after warmup. Both paths use the same 256-entry table, seed sequence and 50% interior occupancy, and the same 800 by 800 SDR output. The ratio divides 16-bit simulation P50 by 8-bit simulation P50. Grid memory excludes all other resources. Total includes drawing and composition but excludes CPU, reseeding and Present.

#### 4 passes per frame

| Side | 16-bit MiB | 8-bit sim P50 | 16-bit sim P50 | Ratio | 8-bit total P50 | 16-bit total P50 | 16-bit total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.50 | 0.008 | 0.009 | 1.12x | 0.023 | 0.024 | 0.024 |
| 1024 | 2.00 | 0.012 | 0.016 | 1.33x | 0.026 | 0.030 | 0.032 |
| 2048 | 8.00 | 0.027 | 0.042 | 1.56x | 0.041 | 0.059 | 0.068 |
| 4096 | 32.00 | 0.091 | 0.171 | 1.88x | 0.111 | 0.192 | 0.202 |
| 6144 | 72.00 | 0.197 | 0.875 | 4.44x | 0.221 | 0.905 | 1.018 |
| 8192 | 128.00 | 0.375 | 1.928 | 5.14x | 0.401 | 1.973 | 2.125 |
| 10240 | 200.00 | 1.431 | 3.144 | 2.20x | 1.472 | 3.209 | 3.250 |
| 12288 | 288.00 | 2.270 | 4.614 | 2.03x | 2.316 | 4.695 | 4.731 |
| 14336 | 392.00 | 3.112 | 6.616 | 2.13x | 3.166 | 6.723 | 6.789 |
| 15360 | 450.00 | 3.571 | 7.376 | 2.07x | 3.631 | 7.492 | 7.653 |
| 16384 | 512.00 | 3.891 | 8.069 | 2.07x | 3.951 | 8.179 | 8.213 |

#### 8 passes per frame

| Side | 16-bit MiB | 8-bit sim P50 | 16-bit sim P50 | Ratio | 8-bit total P50 | 16-bit total P50 | 16-bit total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.50 | 0.024 | 0.022 | 0.92x | 0.047 | 0.043 | 0.051 |
| 1024 | 2.00 | 0.022 | 0.029 | 1.32x | 0.036 | 0.044 | 0.046 |
| 2048 | 8.00 | 0.051 | 0.084 | 1.65x | 0.067 | 0.103 | 0.113 |
| 4096 | 32.00 | 0.190 | 0.340 | 1.79x | 0.211 | 0.363 | 0.377 |
| 6144 | 72.00 | 0.425 | 1.748 | 4.11x | 0.447 | 1.775 | 1.858 |
| 8192 | 128.00 | 0.809 | 3.866 | 4.78x | 0.835 | 3.913 | 3.954 |
| 10240 | 200.00 | 2.827 | 6.307 | 2.23x | 2.863 | 6.372 | 6.462 |
| 12288 | 288.00 | 4.532 | 9.250 | 2.04x | 4.575 | 9.331 | 9.398 |
| 14336 | 392.00 | 6.228 | 13.252 | 2.13x | 6.283 | 13.363 | 13.706 |
| 15360 | 450.00 | 7.144 | 14.729 | 2.06x | 7.201 | 14.834 | 15.008 |
| 16384 | 512.00 | 7.771 | 16.180 | 2.08x | 7.829 | 16.295 | 16.687 |

#### Additional 8-pass samples around 64 MiB

| Side | 16-bit MiB | 8-bit sim P50 | 16-bit sim P50 |
|---:|---:|---:|---:|
| 5120 | 50.00 | 0.283 | 0.510 |
| 5632 | 60.50 | 0.339 | 0.624 |
| 5760 | 63.28 | 0.357 | 0.669 |
| 5792 | 63.99 | 0.369 | 0.687 |
| 5824 | 64.70 | 0.371 | 0.785 |
| 5888 | 66.12 | 0.372 | 1.023 |
| 6016 | 69.03 | 0.394 | 1.359 |

The change in timing near this working set size is consistent with a cache capacity effect. These measurements do not include cache counters.

### Earlier material ID performance on Radeon RX 9070

Release build, GPU milliseconds. Each column reports the median of three runs of 120 timed frames. The 4+4 and matched ID cases start with identical ranks, shades and occupancy. The full ID case assigns random mobile IDs at the same occupied positions. Air and boundary walls complete the 256-entry set. The delta compares the matched simulation medians using rounded timings. Small changes may reflect run-to-run variation.

#### 4 passes per frame

| Side | 4+4 sim P50 | Matched ID sim P50 | Delta | Full ID sim P50 | 4+4 total P50 | Matched total P50 | Full ID total P50 | Full ID total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.009 | 0.012 | +33.3% | 0.008 | 0.032 | 0.035 | 0.022 | 0.023 |
| 1024 | 0.009 | 0.012 | +33.3% | 0.012 | 0.023 | 0.026 | 0.026 | 0.026 |
| 2048 | 0.022 | 0.027 | +22.7% | 0.027 | 0.036 | 0.042 | 0.042 | 0.050 |
| 4096 | 0.086 | 0.090 | +4.7% | 0.092 | 0.105 | 0.110 | 0.112 | 0.119 |
| 6144 | 0.181 | 0.197 | +8.8% | 0.215 | 0.202 | 0.219 | 0.239 | 0.248 |
| 8192 | 0.357 | 0.384 | +7.6% | 0.390 | 0.382 | 0.409 | 0.416 | 0.454 |
| 10240 | 1.420 | 1.454 | +2.4% | 1.417 | 1.461 | 1.492 | 1.453 | 1.640 |
| 12288 | 2.265 | 2.287 | +1.0% | 2.287 | 2.316 | 2.338 | 2.332 | 2.438 |
| 14336 | 3.123 | 3.147 | +0.8% | 3.135 | 3.178 | 3.204 | 3.196 | 3.303 |
| 15360 | 3.576 | 3.592 | +0.4% | 3.583 | 3.641 | 3.656 | 3.655 | 3.785 |
| 16384 | 3.921 | 3.882 | -1.0% | 3.909 | 3.985 | 3.945 | 4.007 | 4.092 |

#### 8 passes per frame

| Side | 4+4 sim P50 | Matched ID sim P50 | Delta | Full ID sim P50 | 4+4 total P50 | Matched total P50 | Full ID total P50 | Full ID total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.019 | 0.023 | +21.1% | 0.014 | 0.042 | 0.047 | 0.028 | 0.029 |
| 1024 | 0.017 | 0.022 | +29.4% | 0.023 | 0.030 | 0.035 | 0.035 | 0.037 |
| 2048 | 0.041 | 0.053 | +29.3% | 0.053 | 0.056 | 0.069 | 0.069 | 0.079 |
| 4096 | 0.180 | 0.190 | +5.6% | 0.193 | 0.200 | 0.211 | 0.213 | 0.228 |
| 6144 | 0.369 | 0.447 | +21.1% | 0.452 | 0.392 | 0.471 | 0.476 | 0.573 |
| 8192 | 0.727 | 0.793 | +9.1% | 0.798 | 0.752 | 0.820 | 0.824 | 0.857 |
| 10240 | 2.869 | 2.901 | +1.1% | 2.896 | 2.905 | 2.940 | 2.938 | 3.072 |
| 12288 | 4.570 | 4.590 | +0.4% | 4.673 | 4.624 | 4.636 | 4.722 | 4.778 |
| 14336 | 6.281 | 6.323 | +0.7% | 6.316 | 6.342 | 6.382 | 6.388 | 6.509 |
| 15360 | 7.139 | 7.204 | +0.9% | 7.311 | 7.203 | 7.278 | 7.396 | 7.587 |
| 16384 | 7.972 | 7.811 | -2.0% | 7.815 | 8.040 | 7.875 | 7.925 | 8.090 |

### Earlier generic density performance on Radeon RX 9070

Release, GPU milliseconds. Each column reports the median of three runs of 120 timed frames. The oil kernel and rank3 start with identical material locations (25% sand, approximately 12.5% water and 12.5% oil). Rank14 replaces occupied cells with uniformly sampled mobile ranks. The occupancy mask is unchanged. The delta compares the two three-material simulation medians using rounded values. Small changes may reflect run-to-run variation.

#### 4 passes per frame

| Side | Oil sim P50 | Rank3 sim P50 | Delta | Rank14 sim P50 | Oil total P50 | Rank3 total P50 | Rank14 total P50 | Rank14 total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.012 | 0.010 | -16.7% | 0.010 | 0.033 | 0.033 | 0.033 | 0.035 |
| 1024 | 0.019 | 0.015 | -21.1% | 0.015 | 0.041 | 0.038 | 0.038 | 0.040 |
| 2048 | 0.049 | 0.035 | -28.6% | 0.035 | 0.073 | 0.059 | 0.059 | 0.062 |
| 4096 | 0.161 | 0.109 | -32.3% | 0.105 | 0.186 | 0.135 | 0.131 | 0.136 |
| 6144 | 0.311 | 0.206 | -33.8% | 0.198 | 0.335 | 0.230 | 0.222 | 0.237 |
| 8192 | 0.436 | 0.358 | -17.9% | 0.353 | 0.461 | 0.383 | 0.378 | 0.400 |
| 10240 | 1.413 | 1.401 | -0.8% | 1.402 | 1.447 | 1.437 | 1.438 | 1.467 |
| 12288 | 2.266 | 2.250 | -0.7% | 2.250 | 2.311 | 2.292 | 2.295 | 2.333 |
| 14336 | 3.130 | 3.095 | -1.1% | 3.098 | 3.185 | 3.149 | 3.153 | 3.195 |
| 15360 | 3.548 | 3.566 | +0.5% | 3.562 | 3.609 | 3.626 | 3.622 | 3.673 |
| 16384 | 3.815 | 3.836 | +0.6% | 3.836 | 3.872 | 3.892 | 3.895 | 3.941 |

#### 8 passes per frame

| Side | Oil sim P50 | Rank3 sim P50 | Delta | Rank14 sim P50 | Oil total P50 | Rank3 total P50 | Rank14 total P50 | Rank14 total P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.025 | 0.020 | -20.0% | 0.020 | 0.049 | 0.046 | 0.046 | 0.047 |
| 1024 | 0.039 | 0.030 | -23.1% | 0.030 | 0.063 | 0.056 | 0.055 | 0.057 |
| 2048 | 0.104 | 0.070 | -32.7% | 0.068 | 0.129 | 0.096 | 0.093 | 0.099 |
| 4096 | 0.319 | 0.207 | -35.1% | 0.196 | 0.344 | 0.232 | 0.221 | 0.230 |
| 6144 | 0.533 | 0.375 | -29.6% | 0.370 | 0.556 | 0.398 | 0.392 | 0.405 |
| 8192 | 0.888 | 0.727 | -18.1% | 0.726 | 0.912 | 0.752 | 0.751 | 0.777 |
| 10240 | 2.838 | 2.816 | -0.8% | 2.816 | 2.872 | 2.854 | 2.851 | 2.887 |
| 12288 | 4.527 | 4.494 | -0.7% | 4.492 | 4.572 | 4.537 | 4.536 | 4.582 |
| 14336 | 6.254 | 6.205 | -0.8% | 6.201 | 6.309 | 6.259 | 6.257 | 6.308 |
| 15360 | 7.084 | 7.133 | +0.7% | 7.136 | 7.148 | 7.194 | 7.199 | 7.260 |
| 16384 | 7.649 | 7.675 | +0.3% | 7.683 | 7.711 | 7.737 | 7.745 | 7.781 |

### Earlier oil performance on Radeon RX 9070

Release build, GPU milliseconds. Each column reports the median of three runs of 120 timed frames. The reference uses the water shader with 25% sand and 25% water. Enabled uses the oil shader on exactly the same input. Mixed keeps all sand positions and replaces half the water (rounded down) with oil. The three cases share the same 50% interior occupancy. Percentages compare rounded simulation medians. The grid still takes one byte per cell.

#### 4 passes per frame

| Side | Reference sim P50 | Enabled sim P50 | Mixed sim P50 | Mixed vs reference | Mixed total P50 | Mixed total P95 |
|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.012 | 0.013 | 0.013 | +8.3% | 0.036 | 0.036 |
| 1024 | 0.017 | 0.020 | 0.020 | +17.6% | 0.043 | 0.045 |
| 2048 | 0.044 | 0.052 | 0.051 | +15.9% | 0.075 | 0.079 |
| 4096 | 0.141 | 0.163 | 0.155 | +9.9% | 0.179 | 0.184 |
| 6144 | 0.252 | 0.285 | 0.265 | +5.2% | 0.289 | 0.300 |
| 8192 | 0.359 | 0.399 | 0.434 | +20.9% | 0.458 | 0.482 |
| 10240 | 1.413 | 1.401 | 1.399 | -1.0% | 1.436 | 1.463 |
| 12288 | 2.259 | 2.259 | 2.256 | -0.1% | 2.301 | 2.340 |
| 14336 | 3.126 | 3.103 | 3.103 | -0.7% | 3.160 | 3.199 |
| 15360 | 3.547 | 3.567 | 3.558 | +0.3% | 3.620 | 3.670 |
| 16384 | 3.812 | 3.809 | 3.809 | -0.1% | 3.865 | 3.902 |

At 8192 squared, mixed total P95 varied across runs (4.682, 0.482, 0.471 ms). The cause of the first spike is unknown.

#### 8 passes per frame

| Side | Reference sim P50 | Enabled sim P50 | Mixed sim P50 | Mixed vs reference | Mixed total P50 | Mixed total P95 |
|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.022 | 0.025 | 0.025 | +13.6% | 0.048 | 0.049 |
| 1024 | 0.034 | 0.039 | 0.038 | +11.8% | 0.062 | 0.064 |
| 2048 | 0.089 | 0.103 | 0.100 | +12.4% | 0.124 | 0.129 |
| 4096 | 0.263 | 0.294 | 0.274 | +4.2% | 0.296 | 0.307 |
| 6144 | 0.442 | 0.491 | 0.456 | +3.2% | 0.476 | 0.495 |
| 8192 | 0.746 | 0.881 | 0.885 | +18.6% | 0.909 | 0.934 |
| 10240 | 2.837 | 2.813 | 2.818 | -0.7% | 2.855 | 2.889 |
| 12288 | 4.526 | 4.499 | 4.499 | -0.6% | 4.544 | 4.592 |
| 14336 | 6.247 | 6.208 | 6.205 | -0.7% | 6.260 | 6.312 |
| 15360 | 7.078 | 7.143 | 7.147 | +1.0% | 7.207 | 7.285 |
| 16384 | 7.633 | 7.628 | 7.626 | -0.1% | 7.683 | 7.733 |

### Earlier water performance on Radeon RX 9070

Release build, 800 by 800 SDR, GPU milliseconds. Each column reports the median of three runs of 120 timed frames. All three cases use identical occupied positions at initialization. Dry uses the original packed sand rules. Enabled runs the water rules with the same dry input. Mixed uses the water rules with exactly 25% sand and 25% water in the interior. Relative changes use rounded simulation medians. Small differences can reflect measurement noise.

#### 4 passes per frame

| Side | Dry sim P50 | Enabled sim P50 | Mixed sim P50 | Mixed vs dry | Mixed total P50 | Mixed total P95 |
|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.009 | 0.011 | 0.011 | +22.2% | 0.032 | 0.032 |
| 1024 | 0.014 | 0.016 | 0.016 | +14.3% | 0.037 | 0.038 |
| 2048 | 0.035 | 0.041 | 0.040 | +14.3% | 0.061 | 0.067 |
| 4096 | 0.112 | 0.131 | 0.126 | +12.5% | 0.150 | 0.157 |
| 6144 | 0.218 | 0.239 | 0.227 | +4.1% | 0.249 | 0.260 |
| 8192 | 0.372 | 0.348 | 0.336 | -9.7% | 0.360 | 0.379 |
| 10240 | 1.418 | 1.403 | 1.400 | -1.3% | 1.439 | 1.471 |
| 12288 | 2.260 | 2.275 | 2.273 | +0.6% | 2.317 | 2.343 |
| 14336 | 3.143 | 3.095 | 3.094 | -1.6% | 3.151 | 3.201 |
| 15360 | 3.584 | 3.560 | 3.564 | -0.6% | 3.623 | 3.660 |
| 16384 | 3.821 | 3.822 | 3.813 | -0.2% | 3.878 | 3.971 |

#### 8 passes per frame

| Side | Dry sim P50 | Enabled sim P50 | Mixed sim P50 | Mixed vs dry | Mixed total P50 | Mixed total P95 |
|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.019 | 0.022 | 0.022 | +15.8% | 0.045 | 0.046 |
| 1024 | 0.030 | 0.033 | 0.033 | +10.0% | 0.055 | 0.057 |
| 2048 | 0.073 | 0.085 | 0.082 | +12.3% | 0.106 | 0.112 |
| 4096 | 0.223 | 0.250 | 0.236 | +5.8% | 0.259 | 0.269 |
| 6144 | 0.410 | 0.416 | 0.384 | -6.3% | 0.406 | 0.417 |
| 8192 | 0.704 | 0.732 | 0.740 | +5.1% | 0.764 | 0.778 |
| 10240 | 2.841 | 2.816 | 2.817 | -0.8% | 2.853 | 2.899 |
| 12288 | 4.543 | 4.539 | 4.526 | -0.4% | 4.571 | 4.638 |
| 14336 | 6.207 | 6.226 | 6.229 | +0.4% | 6.283 | 6.811 |
| 15360 | 7.143 | 7.144 | 7.122 | -0.3% | 7.182 | 7.280 |
| 16384 | 7.652 | 7.639 | 7.648 | -0.1% | 7.713 | 7.765 |

### Earlier dry sand measurements

AMD Radeon RX 9070, Release, milliseconds. Grid memory excludes render targets and framework allocations.

Each pair uses the same seed schedule. Speedup includes the packed shader's four-way processing and the smaller memory footprint. It does not isolate the effect of bandwidth alone.

#### 4 passes per frame

| Side | 8-bit MiB | Sim 32 P50 | Sim 8 P50 | Sim speedup | Total 32 P50 | Total 8 P50 | Total 32 P95 | Total 8 P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.25 | 0.014 | 0.009 | 1.56x | 0.033 | 0.029 | 0.033 | 0.029 |
| 1024 | 1.00 | 0.034 | 0.014 | 2.43x | 0.054 | 0.035 | 0.056 | 0.036 |
| 2048 | 4.00 | 0.113 | 0.035 | 3.23x | 0.136 | 0.056 | 0.143 | 0.059 |
| 4096 | 16.00 | 0.423 | 0.111 | 3.81x | 0.453 | 0.136 | 0.468 | 0.141 |
| 6144 | 36.00 | 2.307 | 0.182 | 12.68x | 2.369 | 0.203 | 2.473 | 0.209 |
| 8192 | 64.00 | 4.019 | 0.347 | 11.58x | 4.108 | 0.370 | 4.162 | 0.400 |
| 10240 | 100.00 | 6.668 | 1.412 | 4.72x | 6.807 | 1.446 | 6.921 | 1.489 |
| 12288 | 144.00 | 9.799 | 2.266 | 4.32x | 9.957 | 2.310 | 10.737 | 2.363 |
| 14336 | 196.00 | 13.588 | 3.111 | 4.37x | 13.767 | 3.165 | 14.620 | 3.235 |
| 15360 | 225.00 | 15.449 | 3.582 | 4.31x | 15.639 | 3.643 | 16.528 | 3.728 |
| 16384 | 256.00 | 16.716 | 3.828 | 4.37x | 16.911 | 3.886 | 17.811 | 3.948 |

#### 8 passes per frame

| Side | 8-bit MiB | Sim 32 P50 | Sim 8 P50 | Sim speedup | Total 32 P50 | Total 8 P50 | Total 32 P95 | Total 8 P95 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 | 0.25 | 0.029 | 0.019 | 1.53x | 0.049 | 0.042 | 0.051 | 0.042 |
| 1024 | 1.00 | 0.072 | 0.029 | 2.48x | 0.095 | 0.052 | 0.098 | 0.053 |
| 2048 | 4.00 | 0.241 | 0.073 | 3.30x | 0.265 | 0.095 | 0.282 | 0.100 |
| 4096 | 16.00 | 0.814 | 0.198 | 4.11x | 0.842 | 0.221 | 0.906 | 0.227 |
| 6144 | 36.00 | 4.608 | 0.369 | 12.49x | 4.670 | 0.389 | 4.790 | 0.412 |
| 8192 | 64.00 | 8.050 | 0.701 | 11.48x | 8.137 | 0.724 | 8.929 | 0.765 |
| 10240 | 100.00 | 13.390 | 2.844 | 4.71x | 13.528 | 2.878 | 14.270 | 2.937 |
| 12288 | 144.00 | 19.639 | 4.525 | 4.34x | 19.799 | 4.570 | 20.667 | 4.666 |
| 14336 | 196.00 | 27.216 | 6.221 | 4.37x | 27.396 | 6.275 | 28.246 | 6.380 |
| 15360 | 225.00 | 30.972 | 7.171 | 4.32x | 31.163 | 7.233 | 32.173 | 7.328 |
| 16384 | 256.00 | 33.425 | 8.183 | 4.08x | 33.621 | 8.620 | 33.728 | 9.508 |
