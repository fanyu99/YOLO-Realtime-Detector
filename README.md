# YOLO: realtime object detection desktop application

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](CMakeLists.txt)
[![Qt 6](https://img.shields.io/badge/Qt-6-41CD52.svg)](https://www.qt.io/)
[![ONNX Runtime](https://img.shields.io/badge/ONNX%20Runtime-1.30-005CED.svg)](https://onnxruntime.ai/)
[![OpenCV](https://img.shields.io/badge/OpenCV-5.0-5C3EE8.svg)](https://opencv.org/)

[简体中文](README.zh-CN.md)

This project uses Qt Quick/QML for the desktop interface and C++ for frame acquisition and inference. It currently supports images, video files, ordinary cameras through FFmpeg, and Hikvision industrial cameras through the MVS SDK.

You can use it to test a YOLO model exported in ONNXRuntime format, view detection results from videos or cameras, review processed frames, and save images and videos with detection boxes.
You can also use it to understand how QML and C++ hand off work, how CPU/GPU inference flows are split, and how stages are timed.

The current build and dependency deployment target Windows x64. CMake contains Windows library and DLL handling logic; other platforms require further adjustments to the build and device integration code.

## Contents

- [Technology stack](#technology-stack)
- [Architecture](#architecture)
- [Performance monitoring](#performance-monitoring)
- [Result table display](#result-table-display)
- [Directory structure](#directory-structure)
- [Build](#build)
- [Usage and configuration](#usage-and-configuration)
- [Model contract and output](#model-contract-and-output)
- [Troubleshooting](#troubleshooting)
- [License](#license)

## Technology stack

| Area | Technology and responsibility |
|---|---|
| Language | C++23 in the top-level CMake configuration; CUDA sources use C++17 |
| Interface | Qt 6, Qt Quick/QML, Quick Controls, Qt Multimedia |
| Model runtime | ONNX Runtime; existing dependency setup uses 1.30, with CPU/CUDA execution paths |
| Image processing | OpenCV; existing setup uses 5.0, for image reading, CPU preprocessing, drawing, and conversion |
| Media input | FFmpeg, including software decode and CUDA hardware contexts |
| GPU | CUDA Toolkit, cuDNN, custom BGR/NV12 preprocessing kernels |
| Industrial cameras | Hikvision MVS SDK; the configure warns and skips this layer when the SDK is absent |
| Monitoring | `IPerformanceMonitor`, `PerformanceMonitor`, `NullPerformanceMonitor`, `ScopedStageTimer` |
| Build and tests | CMake, Ninja/MSVC, Qt Test, CTest |

## Architecture

The project consists of a QML interface, an application layer, a core layer, and a plugin layer. Here is the architecture diagram:

[![YOLO project architecture](docs/assets/project-architecture.png)](docs/assets/project-architecture.png)

See [ARCHITECTURE.md](docs/ARCHITECTURE.md) for detailed module responsibilities, threading, and design notes.

### Current execution model

`DetectionApp` submits a frame-source description. `DetectionManager` creates a Job and its Tasks from that description and submits the Tasks to `DetectionWorker`. The worker still uses `std::queue<std::unique_ptr<DetectionTask>>` internally; it has not yet been changed to a Job queue.

The worker creates and holds a Session on its thread. The Session selects the corresponding factory based on CPU/GPU mode, creates the frame source, and holds the Flow. Session creation, reuse, and recovery currently follow the Worker's initialization and recovery flow; the complete model in which a Session is created at the start of each Job and destroyed at the end has not been implemented yet. The Manager manages Job state and synchronizes fallback information, while the Worker performs the actual session recovery.

| Module | Responsibility |
|---|---|
| `DetectionApp` | QML commands, detection configuration, progress, result review, banners |
| `DetectionManager` | Job/Task construction, task-event aggregation, cancellation, fallback updates |
| `DetectionWorker` | Task queue, execution loop, Session ownership, frame processing and result publication |
| `DetectionSession` | Mode selection, source/flow factories, warm-up, CPU-image upload for the GPU path |
| `FrameSource` / `FrameHandle` | Separate input type from frame storage; image, FFmpeg, and Hikvision sources share the handle contract |
| `CpuDetectionFlow` / `GpuDetectionFlow` | Preprocessing, ONNX inference, common CPU postprocessing |
| Renderer / ImageProvider / ResultSaver | Draw annotated frames, publish QImage results for review, save files |
| `PerformanceApp` | Own the monitor and expose snapshots and configuration to QML |

### CPU/GPU paths and display
#### Paths:
```text
CPU: CPU BGR frame -> CpuPreprocessor -> CpuDetector -> CPU postprocessing/NMS
GPU video: CUDA/NV12 frame -> CudaPreprocessor -> GpuDetector -> CPU postprocessing/NMS
GPU image: CPU BGR frame -> Session upload -> BGR CUDA kernel -> GpuDetector -> CPU postprocessing/NMS
```
#### Display:
There are two modes:
1. Realtime preview (Realtime)
1. Offline review (Offline)

The specific modes are shown in the following table:

| User-selected ViewMode | Effective FlowMode | Save | Actual backend | Download |
|---|---|---|---|---|
| Realtime | GPU, interop available | Off | Overlay (zero-copy) | No, GPU pixels are used directly |
| Realtime | GPU, interop available | **On** | Overlay (zero-copy) | Yes, rendering is needed for saving |
| Realtime | GPU, interop failed | Any | Overlay (upload) | Yes, needs download to CPU for use |
| Realtime | CPU | Any | Overlay (upload) | No, CPU data is used directly |
| Offline | Any | Any | ImageProvider | Yes, detection boxes must be rendered and converted to QImage |

## Performance monitoring

`PerformanceApp` is created before the QML interface and passed to `DetectionApp`. The detector and its lower layers borrow an `IPerformanceMonitor` pointer. `ScopedStageTimer` records elapsed time at scope exit or an explicit `end()` call; disabled stages are filtered by a bitmask.

The monitor accumulates records under a lock and generates snapshots. `PerformanceApp` converts nanoseconds to milliseconds at the display boundary and exposes stage averages, maxima, sample counts, FPS, successful/failed frame counts, and end-to-end statistics. Snapshots are emitted only while detection is running. These are timings of the instrumented host scopes; they should not be treated as CUDA-event measurements of kernel execution or as isolated UI-renderer latency.

| Level | Current collection points |
|---|---|
| Off | `NullPerformanceMonitor`; no stage collection |
| Basic | End-to-end statistics and overall frame counts/FPS; startup default |
| Detailed | Basic plus read-frame, preprocessing, inference, postprocessing, drawing, and saving |
| Full | Detailed plus the upload stage + GPU device-side timings (CUDA kernel and Overlay interop conversion) |

The default report interval is 300 ms. While enabled, switching levels or changing the report interval takes effect at runtime and resets the statistics window. Switching between Off and enabled states prompts that a restart is required and rejects the change;
persistent saving and loading of this configuration are already implemented.

## Directory structure

```text
.
├── CMakeLists.txt
├── cmake/
├── src/
│   ├── main.cpp
│   ├── app/
│   │   ├── configs/       # Application configuration loading and writing
│   │   ├── runtime/       # DetectionApp, Manager, Worker, Session, PluginManager
│   │   ├── qml_models/    # Per-frame result table model FrameResultTableModel
│   │   └── components/    # Rendering, saving, logging, performance monitoring
│   ├── core/
│   │   ├── base/          # Shared types, errors, plugin interfaces
│   │   ├── frame/         # Frame sources, handles, frame-source plugin interface
│   │   ├── factories/     # CPU/GPU source and detection-flow factories
│   │   ├── inference/     # CPU/GPU flows and preprocessing/postprocessing
│   │   ├── cuda/          # CUDA device and preprocessing kernels
│   │   └── performance/   # Monitor interfaces and timers
│   └── plugins/
│       ├── Hik/           # Hikvision camera frame-source plugin (with qml/ device dialog)
│       └── Performance/   # Performance plugin and Windows/Linux memory monitors (with Memory/qml/ panel)
├── qml/
│   ├── windows/           # Main window, configuration/device dialogs, performance view
│   └── components/        # UI components, result table view, log view
├── tests/                 # Qt Test tests
│   └── test_performance/  # Performance tests
└── docs/
    ├── ARCHITECTURE.md
    └── assets/
        └── project-architecture.png
```

## Result table display

The backend currently uses `FrameResultTableModel` to store per-frame detection results and `FrameResultTableView` to display the per-frame detection results.

Performance optimizations for table display during detection:
- Added a throttling timer for model updates to prevent updating model data too frequently
- Removed the full model rebuild when updating model data: rows are inserted when added and removed when reduced, then update signals are sent to the table view only for rows whose data changed (comparing whether the Box data is the same), reducing refresh overhead
- Cached each row's display text when updating model data; `data()` returns the cached display text for the row, reducing the previous overhead of creating row text strings twice (once in `data()`, once when adding the result)
- Added a `tableVisible` property to the backend App, controlled by a frontend `button`; when the `tableview` is not visible, results are not added to the model at all, avoiding refresh overhead while the table is hidden
- Used `reuseItems` to reuse rows, reducing the overhead of rebuilding the model


## Build

Windows x64 with MSVC and Ninja. Start an x64 MSVC developer shell (vcvars64) first: the presets reuse the toolchain already present in the environment instead of setting one up.

Install a C++23-capable MSVC, Ninja, and the development packages for Qt 6 (Core, Gui, Qml, Quick, QuickControls2, Multimedia, Test), OpenCV, ONNX Runtime and FFmpeg. The GPU path additionally needs the CUDA Toolkit and cuDNN. The Hikvision MVS SDK is optional — without it the build drops the Hik camera layer and says so in a warning.

### Point CMake at the dependencies

Every dependency directory is read from an environment variable and converted into a cache variable, so each one can also be overridden with `-D`. Nothing is hard-coded in the repository.

| Environment variable | Value |
|---|---|
| `QTDIR` | Qt 6 installation directory (`CMAKE_PREFIX_PATH` and `Qt6_DIR` work as well) |
| `YOLO_OPENCV_RELEASE_DIR` | Directory containing the Release package's `OpenCVConfig.cmake` |
| `YOLO_OPENCV_DEBUG_DIR` | Same for the Debug package; only needed for `debug` builds |
| `ONNXRUNTIME_ROOT` | ONNX Runtime package root, containing `include/` and `lib/` |
| `FFMPEG_DIR` | FFmpeg installation directory, containing `include/`, `lib/` and `bin/` |
| `MVCAM_COMMON_RUNENV` | MVS SDK root; the MVS installer sets this one itself |

Example values for a typical layout:

```powershell
$env:QTDIR = "D:/Qt/6.11.1/msvc2022_64"
$env:YOLO_OPENCV_RELEASE_DIR = "D:/opencv/build"
$env:YOLO_OPENCV_DEBUG_DIR = "D:/opencv/build-debug"
$env:ONNXRUNTIME_ROOT = "D:/onnxruntime-win-x64-gpu_cuda13-1.30.0"
$env:FFMPEG_DIR = "D:/ffmpeg"
$env:MVCAM_COMMON_RUNENV = "D:/MVS/Development"
```

### Configure and build

```powershell
git clone https://github.com/fanyu99/YOLO-Realtime-Detector.git
cd YOLO-Realtime-Detector
cmake --preset release
cmake --build out/build/release --parallel
.\out\build\release\YOLO.exe
```

`CMakePresets.json` provides two presets: `release`, and `debug` for a Debug build against the Debug OpenCV package. It describes the generator, output directory and build type only, and contains no absolute paths. Machine-specific layout belongs in the untracked `CMakeUserPresets.json`, which inherits these presets and adds an `environment` block — copy its `local-deps` preset when setting up a new machine.

The same configure works without presets:

```powershell
cmake -S . -B out/build/release -G Ninja
cmake --build out/build/release --parallel
```

### Options

| Variable (environment, or `-D` cache) | Default / behavior |
|---|---|
| `YOLO_BUILD_DEBUG` | `OFF`: Release build with the Release OpenCV package. `ON` selects the Debug build and the Debug OpenCV package |
| `YOLO_ENABLE_HIK` | `ON`; without a usable MVS SDK the configure warns and skips the Hik plugin. The switch keeps your intent — re-run configure after installing the SDK |
| `YOLO_ENABLE_CUDA` | `ON`; without a Toolkit the configure warns and skips the custom CUDA sources |
| `CMAKE_CUDA_ARCHITECTURES` | `120` (Blackwell / RTX 50 series); set it to match the target GPU |
| `BUILD_TESTS` | `ON`; adds `tests/` when `tests/CMakeLists.txt` exists |
| `DEPLOY_CUDA_RUNTIME` | `ON`; copies CUDA/cuDNN runtime DLLs next to the executable |
| `DEPLOY_MVS_RUNTIME` | `ON`; copies the MVS runtime next to the executable; `MVS_RUNTIME_DIR` overrides discovery |

`FFMPEG_DIR` is required: the configure stops with an explicit message when it is unset or when `libavcodec/avcodec.h` is missing underneath it. Leaving `YOLO_OPENCV_*_DIR` empty is supported — `find_package(OpenCV)` then searches `OpenCV_DIR` and `CMAKE_PREFIX_PATH`, so a standard OpenCV installation needs no configuration. Two variables are kept instead of one because a single cached `OpenCV_DIR` would keep pointing at the previous build type's package after switching `YOLO_BUILD_DEBUG`.

### Runtime deployment

The Release executable is written to `out/build/release/YOLO.exe`; the Debug executable is written to `out/build/debug/YOLO.exe`. OpenCV and ONNX Runtime DLLs, plus CUDA/cuDNN and MVS runtimes when enabled and found, are copied beside the executable. The Hikvision and performance plugins are deployed under `plugins/framesource/` and `plugins/performance/`. The application reads and persists settings in `settings/app.json` beside the executable. CUDA and MVS deployment probe standard vendor locations (`CUDA_PATH`, `CUDNN_PATH`, `C:\Program Files\...\MVS\Runtime`) and warn when none is found. Check runtime dependencies and hardware requirements before distributing the build directory.

### Tests

```powershell
ctest --test-dir out/build/release --output-on-failure
```

Test sources live in `tests/` and are tracked in git. Keep large test videos and models out of the repository and point the tests at them through environment variables.

## Usage and configuration

1. Open `YOLO.exe` and use `修改配置` to select an ONNX model, ordered class names, thresholds, input size, thread count, and CUDA device/mode. Stop detection before changing detector configuration.
2. Select a file or a mixed batch, use the FFmpeg device dialog for an ordinary camera, or select a Hikvision camera and trigger mode.
3. Review results with Previous, Next, and Follow live. Reviewing buffered results does not intentionally block inference. Stop detection to cancel an active stream or batch.
4. Open `性能监控` for the non-modal statistics/log window. Use Detailed or Full to inspect the available stage samples.
5. Enable `保存推理结果` and choose an output directory if annotated output is needed.

Detector configuration includes model path, class-name order, confidence and IoU/NMS thresholds, input width/height, intra-op thread count, CUDA device ID, and CPU/GPU preference. Settings are stored in the shared configuration file and can be edited through the QML configuration dialog. A fixed model input size can override the configured dimensions and produce a warning.

## Model contract and output

Use a YOLO detection ONNX model with one float32 NCHW input `[1, 3, H, W]` and output `[1, 4 + class_count, anchor_count]`. The parser derives class and anchor counts from that output. Models with a different head layout, segmentation masks, pose outputs, or integrated NMS require parser changes. Class names must match training order.

Annotated images and videos are written below `<selected directory>/detection_results/` as `.jpg` and `.mp4`. This output is for visual review; it does not contain training labels or evaluation metrics. A write failure is reported and disables saving for that task while detection continues.

## Troubleshooting

| Symptom | Check |
|---|---|
| OpenCV configure or link failure | Point `YOLO_OPENCV_RELEASE_DIR` / `YOLO_OPENCV_DEBUG_DIR` at the matching package, and keep toolchain and architecture consistent |
| Missing FFmpeg headers or libraries | Check `FFMPEG_DIR` (`include/`, `lib/`, `bin/`) and the import libraries CMake expects |
| Missing `MvCameraControl` or startup DLL failure | Set `MVCAM_COMMON_RUNENV` (or `-DMVS_SDK_ROOT=`); check the deployed runtime and PATH. A missing DLL means the Hik layer was built, so the SDK was present at configure time |
| GPU mode falls back | Check Toolkit/build support, CUDA/cuDNN/ORT runtime compatibility, GPU architecture, and the fallback log |
| No stage rows in monitoring | Basic only collects end-to-end data; select Detailed/Full and run a job |
| Off/On change does not apply | Switching between Off and enabled states requires a restart; related settings are saved in the shared configuration file |
| Shifted boxes or wrong classes | Check model head format, input dimensions, class order, and preprocessing warnings |

## License

[MIT](LICENSE). Qt, OpenCV, ONNX Runtime, FFmpeg, CUDA/cuDNN, and the MVS SDK retain their own licensing and redistribution terms. Check the licenses of the dependency builds you distribute.
