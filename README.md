# A Comparative Matrix of Rendering Architectures: Evaluating OOP and DOP across Traditional and Bindless GPU Pipelines

<p align="center">
  <img src="docs/media/thumbnail.webp" alt="A Comparative Matrix of Rendering Architectures" width="720">
</p>

> **MSc Dissertation Research Project**
> 
> *Department of Computer Science and Technology, University of Hull*
>
> [Read the full dissertation (PDF)](docs/MSc-Dissertation-A-Comparative-Matrix-of-Rendering-Architectures.pdf)
> 
> A short, less formal write-up of this project — key findings and analysis in blog-post form — is available at [the blog post on my website](https://erkam.uzuncayir.dev/#blog/msc-a-comparative-matrix-of-rendering-architectures).

| Metadata | Details |
| :--- | :--- |
| **Student** | Erkam Uzuncayir |
| **Supervisor** | Warren Viant |
| **Degree** | MSc Computer Science for Games Programming |
| **Institution** | University of Hull |
| **Duration** | June - September 2026 |



---

## 1. Project Overview

This repository accompanies an MSc dissertation in Computer Science for Games Programming at the University of Hull. It implements a custom, high-performance Vulkan 1.3 benchmarking engine designed to isolate, quantify, and evaluate the performance intersections between host CPU architectural paradigms and device GPU rendering pipelines:

1. **Host CPU Data Paradigms:**
   - **Object-Oriented Programming (OOP):** Pointer-linked, heap-allocated polymorphic entity graphs with virtual table dispatching and dynamic runtime allocations (`std::unique_ptr` / `new`/`delete`).
   - **Data-Oriented Programming (DOP):** Cache-friendly, contiguous Structure-of-Arrays (SoA), packed Sparse Set entity component systems (ECS), and deterministic $O(1)$ Swap-and-Pop memory management.

2. **Device GPU Pipelines:**
   - **Traditional Discrete Draw Pipeline:** Host-driven per-object binding, implemented in three distinct configurations:
     - **Push Constants:** Per-entity matrices written inline into the command stream (1:1 draws per entity).
     - **Dynamic UBO:** Monolithic uniform buffer partitioned into per-entity dynamic offsets (1:1 draws per entity).
     - **Hardware Instancing:** Homogeneous meshes batched into instanced draws of up to 512 entities per batch.
   - **Bindless GPU Pipeline:** Zero host-draw binding overhead via 64-bit Buffer Device Addresses (BDA, `VK_KHR_buffer_device_address`) and dynamic descriptor indexing (`VK_EXT_descriptor_indexing`).

### The Architectural Matrix
The engine isolates these paradigms into four distinct, independently compilable engine configurations:
- **`DOP-Bindless`**: Data-Oriented CPU + Bindless GPU Architecture
- **`DOP-Traditional`**: Data-Oriented CPU + Traditional Resource-Binding Pipeline
- **`OOP-Bindless`**: Object-Oriented CPU + Bindless GPU Architecture
- **`OOP-Traditional`**: Object-Oriented CPU + Traditional Resource-Binding Pipeline

Each Traditional binary additionally exposes three runtime render modes (`--render-mode push|ubo|instanced`), so the automated benchmark suite evaluates **8 pipeline configurations** in total: 2 host paradigms × 4 GPU pipelines (Push Constants, Dynamic UBO, Hardware Instancing, Bindless).

### Benchmark Workloads & Scales
All eight pipeline configurations are evaluated across **six entity scales** (1k, 10k, 50k, 100k, 250k, 1,000,000 simulated instances) and **four workload presets**:
- **`Mixed AAA` (`0`)**: Balanced representative scene (80% Low-Poly, 15% Mid-Poly, 5% High-Poly).
- **`CPU Stress` (`1`)**: 100% Low-Poly entities maximising iteration count and dispatch frequency.
- **`GPU-Bound` (`2`)**: 50% Mid-Poly Suzanne, 50% High-Poly Stanford Dragon / Happy Buddha stressing rasterisation, geometric density, and shading pipelines.
- **`Dynamic` (`3`)**: Continuous per-frame entity churn (spawn/despawn) and material property mutations stressing memory allocators and dynamic cache locality.

---
## 2. Project Showcase

The engine in action. Screenshots and video captures of the benchmark engine running under different workload presets — the full empirical charts and analysis are in the [dissertation PDF](docs/MSc-Dissertation-A-Comparative-Matrix-of-Rendering-Architectures.pdf) (Chapter 5).

**Mixed AAA workload** — balanced production preset (entity churn + material mutation + heavy geometry):

[![Engine running under the Mixed AAA workload preset](docs/media/mixed-aaa-screenshot.webp)](docs/media/mixed-aaa-run.mp4)

**CPU Stress preset** — extreme entity churn (allocation/deallocation pressure on the host):

[![Engine running under the CPU Stress preset](docs/media/cpu-stress-screenshot.webp)](docs/media/cpu-stress-run.mp4)

## 3. System Requirements

- **Graphics Hardware:** Vulkan 1.3 capable GPU supporting:
  - Buffer Device Address (`VK_KHR_buffer_device_address`)
  - Descriptor Indexing (`VK_EXT_descriptor_indexing`, `descriptorBindingPartiallyBound`, `runtimeDescriptorArray`)
  - Shader 64-bit integers (`shaderInt64`)
- **Software & SDKs:**
  - Vulkan SDK 1.3+ (with `glslc` shader compiler in `PATH`)
  - CMake 3.24+ and Ninja build system
  - C++20 compliant compiler:
    - Linux: GCC 13+ or Clang 17+
    - Windows: MSVC 2022 or Clang-cl
  - Python 3.10+ (for matrix automation, empirical plotting, and profiling harnesses)
- **Hardware Telemetry Profilers (Optional for deep analysis):**
  - Intel VTune Profiler (`vtune`)
  - NVIDIA Nsight Graphics (`ngfx`)

---

## 4. Repository Directory Structure

```
├── assets/
│   ├── models/                   # Low-Poly (Kenney), Mid-Poly (Suzanne), High-Poly (Stanford)
│   └── shaders/                  # GLSL sources (lit.glsl, unlit.glsl) & compiled SPIR-V binaries
├── docs/
│   ├── benchmark_results/        # Empirical telemetry CSV datasets & traces (gitignored, generated at runtime)
│   │   ├── nsight_profiles/      # NVIDIA Nsight Graphics GPU trace exports
│   │   ├── vtune_profiles/       # Intel VTune microarchitectural profiling reports
│   │   └── run_*/                # Timestamped multi-scale matrix benchmark runs
│   ├── media/                    # Engine capture screenshots & videos
│   ├── MSc-Dissertation-         # Dissertation Publication
│   │   A-Comparative-Matrix-of-
│   │   Rendering-Architectures.pdf
│   └── Used-Benchmark-Results.ods  # Consolidated empirical data analysis spreadsheet
├── include/                      # Engine header architecture
│   ├── Common/                   # Math primitives, logging, and profiling definitions
│   ├── Core/                     # Engine lifecycle, CLI parser, GLFW windowing
│   ├── DOP/                      # Data-Oriented engine (SparseSet, ECS, systems)
│   ├── Graphics/                 # Camera, mesh geometry, material descriptors
│   ├── OOP/                      # Object-Oriented engine (GameObject hierarchy, vtables)
│   ├── RHI/                      # Vulkan 1.3 Rendering Hardware Interface abstractions
│   └── Utilities/                # I/O utilities, logger, profiler, timer
├── src/                          # Engine implementation sources
│   └── Vendor/                   # Vendored single-header libraries (stb_image.h, tiny_obj_loader.h)
├── scripts/
│   ├── run_matrix_benchmark.py           # Automated benchmark matrix runner
│   ├── run_vtune_matrix_experiments.py   # Intel VTune microarchitecture automation suite
│   ├── run_nsight_matrix_experiments.py  # NVIDIA Nsight GPU trace automation suite
│   └── main-performance-table.csv        # Canonical experiment definition template (192 test matrix)
├── CMakeLists.txt                # Root CMake build configuration
├── CMakePresets.json             # CMake Presets
└── README.md                     # Project documentation
```

---

## 5. Building the Engine

The 2x2 architectural permutations are configured via standard CMake presets defined in `CMakePresets.json`.

### Building via CMake Presets (Linux - GCC)
```bash
# Configure and compile DOP-Bindless:
cmake --preset Release-GCC-Linux-DOP-Bindless
cmake --build --preset Release-GCC-Linux-DOP-Bindless -j$(nproc)

# Configure and compile DOP-Traditional:
cmake --preset Release-GCC-Linux-DOP-Traditional
cmake --build --preset Release-GCC-Linux-DOP-Traditional -j$(nproc)

# Configure and compile OOP-Bindless:
cmake --preset Release-GCC-Linux-OOP-Bindless
cmake --build --preset Release-GCC-Linux-OOP-Bindless -j$(nproc)

# Configure and compile OOP-Traditional:
cmake --preset Release-GCC-Linux-OOP-Traditional
cmake --build --preset Release-GCC-Linux-OOP-Traditional -j$(nproc)
```

*(For Clang on Linux, replace `GCC` with `Clang`. For Windows, use presets `Release-MSVC-*` or `Release-Clang-Windows-*`. Note that `Release-*` presets configure `CMAKE_BUILD_TYPE=RelWithDebInfo`.)*

> **Note:** CMake automatically compiles all GLSL shaders in `assets/shaders/` to SPIR-V binaries (`assets/shaders/bindless/` and `assets/shaders/traditional/`) using `glslc` during the build step.

---

## 6. Running the Engine Interactively

Executables are placed in `build/<Preset-Name>/DissertationProject`.

```bash
# Launch interactive DOP-Bindless session at 50,000 entities with Mixed AAA preset:
./build/Release-GCC-Linux-DOP-Bindless/DissertationProject --preset mixed_aaa --scale 50000

# Launch interactive OOP-Traditional session with Push Constants:
./build/Release-GCC-Linux-OOP-Traditional/DissertationProject --preset cpu_stress --scale 10000 --render-mode push
```

### Free-Fly Camera Controls
- `W` / `S`: Fly Forward / Backward
- `A` / `D`: Strafe Left / Right
- `E`: Fly Up (World +Y)
- `Q`: Fly Down (World -Y)
- `Left/Right Shift` (Hold): 2.5x Movement speed boost
- `Right Mouse Button` (Hold) + Mouse: Free-look pitch and yaw navigation

### Interactive ImGui Control Panel
When launched with UI enabled (default), press `F1` or `` ` `` (grave accent) to toggle the UI overlay, then use the mouse cursor to toggle presets, adjust entity populations, trigger dynamic churn/mutation, and monitor live frame time, 1% low FPS, and CPU active time counters.

---

## 7. Automated Benchmark Suite (`scripts/run_matrix_benchmark.py`)

The benchmark suite provides a fully automated test runner that systematically iterates through the matrix configurations across all target entity scales and presets.

```bash
# Full dissertation run — builds any missing presets first, then runs the
# complete matrix (all pipeline configurations × all entity scales × all presets).
# Expect roughly 2-3 hours at the default 30s duration per test:
python3 scripts/run_matrix_benchmark.py --compiler clang --auto-build --build-jobs $(nproc)

# Run the complete dissertation matrix (all 8 pipeline configurations, 6 scales, 4 presets):
python3 scripts/run_matrix_benchmark.py

# Filter to a specific scale (e.g., 50,000 entities):
python3 scripts/run_matrix_benchmark.py --entity-count 50000

# Run a rapid verification (limit to 2 tests, 5 seconds each):
python3 scripts/run_matrix_benchmark.py --limit 2 --entity-count 50000 --duration 5.0

# Customise output directory, duration, warmup, and cooldown:
python3 scripts/run_matrix_benchmark.py --duration 30.0 --warmup 2.0 --cooldown 2.0 --output-dir docs/benchmark_results/custom_run

# View all CLI options:
python3 scripts/run_matrix_benchmark.py --help
```

### Build Configuration & Auto-Build

The runner locates executables via `build/<prefix>-<CPU Arch>-<GPU Family>/DissertationProject[.exe]`, matching the CMake preset naming scheme. The toolchain and configuration are selected with two flags:

- `--compiler` (default: `gcc`): `gcc`, `clang` (Linux) · `clang-windows`, `msvc` (Windows)
- `--build-type` (default: `release`): `release`, `debug`

Valid combinations map to the CMake presets:

| `--compiler` | `--build-type` | Build folder prefix |
|---|---|---|
| `gcc` | `release` / `debug` | `Release-GCC-Linux` / `Debug-GCC-Linux` |
| `clang` | `release` / `debug` | `Release-Clang-Linux` / `Debug-Clang-Linux` |
| `clang-windows` | `release` only | `Release-Clang-Windows` |
| `msvc` | `release` only | `Release-MSVC` |

```bash
# Default: GCC Release Linux binaries
python3 scripts/run_matrix_benchmark.py

# Clang Release Linux binaries:
python3 scripts/run_matrix_benchmark.py --compiler clang

# Debug builds (Linux toolchains only):
python3 scripts/run_matrix_benchmark.py --compiler clang --build-type debug

# Windows toolchains (must be run on Windows):
python3 scripts/run_matrix_benchmark.py --compiler msvc
python3 scripts/run_matrix_benchmark.py --compiler clang-windows

# One-command smoke test: configure and build only the presets the selected
# tests need, then run them (skips presets that are already built):
python3 scripts/run_matrix_benchmark.py --compiler clang --auto-build \
    --limit 1 --entity-count 1000 --duration 2 --warmup 0.5

# Control parallel build jobs (default: auto-detect CPU count):
python3 scripts/run_matrix_benchmark.py --compiler clang --auto-build --build-jobs 8
```

### Guardrails

- **Wrong platform:** `gcc`/`clang` require Linux; `clang-windows`/`msvc` require Windows. The runner exits immediately with a clear error if the selected compiler does not match the host OS — in either direction (e.g. `--compiler gcc` on Windows is rejected just as `--compiler msvc` on Linux is).
- **Missing compiler:** before `--auto-build` invokes `cmake`, the runner verifies the toolchain is on `PATH` (`gcc`+`g++`, `clang`+`clang++`, `clang-cl`+`lld-link`, `cl`) and aborts if anything is missing. `msvc` only warns, since `cl.exe` typically lives inside the Visual Studio environment rather than `PATH`.
- **Invalid combinations:** Windows toolchains have no Debug presets, so `--compiler msvc --build-type debug` is rejected upfront.
- **Partial results protection:** a failed `cmake` configure/build aborts the whole session so the results CSV is never half-populated.
- On Windows the runner automatically targets `DissertationProject.exe`. When a required binary is missing, the runner lists the builds it detected and suggests the matching `--compiler`/`--build-type` values.

### Telemetry Output
Each benchmark run directory exports:
- `main_performance_table.csv`: Populated copy of the canonical matrix template with aggregated FPS, 1% Low, 0.1% Low, frame time stats, GPU render time, draw calls, CPU active/wait times, and top 5 scoped profiler phases.
- `raw/<scale>/<arch>/<pipeline>/<preset>/frametimes.csv`: Per-frame metric traces used for Kernel Density Estimation (KDE) and jitter analysis.
- `raw/<scale>/<arch>/<pipeline>/<preset>/console.log`: Captured stdout/stderr output from the engine run.

*(When running the `DissertationProject` binary directly with `--auto-csv`, it defaults to writing summary rows to `benchmark_summary.csv`.)*

### Canonical Test Matrix Template (`scripts/main-performance-table.csv`)
The canonical matrix template resides at `scripts/main-performance-table.csv`:
- **Role:** It acts as the primary configuration blueprint and single source of truth for the automated harness. `scripts/run_matrix_benchmark.py` defaults to `--csv scripts/main-performance-table.csv`.
- **Contents:** Defines all **192 canonical benchmark permutations** — 8 pipeline configurations (`OOP`/`DOP` × `Push Constants`, `Dynamic UBO`, `Hardware Instancing`, `Bindless`; each Traditional binary is executed in three render modes via `--render-mode push|ubo|instanced`), 6 entity scales ($1\text{k}$ to $1\text{M}$), and 4 workload presets (`Mixed AAA`, `CPU Stress`, `GPU-Bound`, `Dynamic`) — along with column headers for CPU Active Time, GPU Render Time, Draw Calls, and Scoped Profiler phase breakdowns.
- **Workflow:** When executing benchmarks, `scripts/run_matrix_benchmark.py` treats `scripts/main-performance-table.csv` as a read-only template. It clones the matrix structure into `docs/benchmark_results/run_<timestamp>/main_performance_table.csv`, populating each cell with measured empirical telemetry as tests complete.

---

## 8. Microarchitectural & Hardware Profiling Suites

### Intel VTune Profiling (`scripts/run_vtune_matrix_experiments.py`)
Collects hardware performance counters (L1D/L2 hit rates, execution stalls, memory bandwidth, instructions per cycle):

```bash
# List all canonical dissertation profiling experiments:
python3 scripts/run_vtune_matrix_experiments.py --list

# Run Hotspots analysis comparing Traditional Push Constants vs. Bindless at 50k entities:
python3 scripts/run_vtune_matrix_experiments.py --run 5,6 --scale 50000 --duration 6.0

# Run all canonical experiments (Memory Access, Microarchitecture Exploration, Hotspots):
python3 scripts/run_vtune_matrix_experiments.py --run all
```

### NVIDIA Nsight Graphics GPU Profiling (`scripts/run_nsight_matrix_experiments.py`)
Captures GPU frame-level hardware trace counters (SM throughput, texture-cache hits, WFI stalls, PCIe):

```bash
# List all GPU profiling experiments:
python3 scripts/run_nsight_matrix_experiments.py --list

# Run GPU trace on DOP Push Constants vs DOP Dynamic UBO at 50,000 entities:
python3 scripts/run_nsight_matrix_experiments.py --run 1,2 --scale 50000 --frames 100

# Run GPU trace on DOP Push Constants vs DOP Bindless at 50,000 entities:
python3 scripts/run_nsight_matrix_experiments.py --run 1,4 --scale 50000 --frames 100

# Run the complete 4-configuration GPU trace suite:
python3 scripts/run_nsight_matrix_experiments.py --run all
```

---

## 9. Third-Party Libraries and Asset Attributions

In accordance with academic integrity guidelines, the external open-source libraries and public domain assets utilised in this study are formally acknowledged:

### Software Libraries
- **[GLFW 3.4](https://www.glfw.org/):** Multi-platform library for window management and Vulkan surface creation (Zlib license).
- **[GLM 1.0.2](https://github.com/g-truc/glm):** Header-only mathematics library for graphics software based on the GLSL specification (Happy Bunny / MIT license).
- **[Dear ImGui (`docking` branch)](https://github.com/ocornut/imgui):** Immediate-mode graphical user interface library (MIT license). Docking feature is not used, other up-to date versions may also usable.
- **[tinyobjloader (`v2.0.0rc13`)](https://github.com/tinyobjloader/tinyobjloader):** Wavefront `.obj` mesh geometry loader, fetched via CMake FetchContent (with a vendored copy also present at `src/Vendor/tiny_obj_loader.h`, MIT license).
- **[stb_image](https://github.com/nothings/stb):** Single-header image decoding library vendored at `src/Vendor/stb_image.h` (Public Domain / MIT license).

### Geometric Assets
- **Low-Poly Character Models:** Kenney Characters ([Kenney.nl](https://kenney.nl/), CC0 1.0 Universal - Public Domain).
- **Mid-Poly Benchmark Model:** Suzanne Monkey Head ([Blender Foundation](https://www.blender.org/), Open Benchmark Asset).
- **High-Poly Scanning Models:** Stanford Dragon and Happy Buddha ([Stanford Computer Graphics Laboratory](http://graphics.stanford.edu/data/3Dscanrep/), Stanford 3D Scanning Repository).

