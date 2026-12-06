# A-Webcam — Webcam Input-Source Module

**Reference:** `develop:InputSource/WebcamCapture`  
**Status:** Source ported/adapted into v3; focused async-core tests and CI validation have been added. Full module build, Windows Media Foundation qualification and real-camera tests remain pending.

## 1. Responsibility

A-Webcam discovers local camera devices and acquires frames from one selected camera. It adapts the selected device to the shared `framecore::IFrameSource` contract and returns `framecore::RawFrame`.

A-Webcam owns camera-specific discovery, backend selection, capture, callback state and Media Foundation Source Reader lifecycle. It does not own shared FrameCore contracts, InputSource-wide orchestration, Worker/IPC/process supervision, GUI, Adaptor, algorithms, project-level tests or deployment packaging. InputSource-specific cross-provider orchestration belongs in the parent module's `B-Common`; contracts used beyond InputSource belong in shared core.

## 2. Runtime files

```text
A-Webcam/
├── A-Webcam.md
├── CMakeLists.txt
├── include/
│   ├── WebcamCapture.h
│   └── WebcamFrameSource.h
└── src/
    ├── WebcamCapture.cpp
    ├── WebcamFrameSource.cpp
    ├── WindowsCameraDeviceProvider.cpp
    ├── WindowsCameraDeviceProvider.h
    ├── AsyncSourceReaderSession.cpp
    └── detail/
        ├── AsyncFrameState.h
        ├── AsyncSourceReaderCallback.h
        └── AsyncSourceReaderSession.h
```

Project-level tests live outside the runtime module at `Tests/01-InputSource/A-Webcam/`.

| File | Responsibility |
|---|---|
| `WebcamCapture.h/.cpp` | Discover/open/read/release a camera and select its capture backend |
| `WindowsCameraDeviceProvider.h/.cpp` | Private Windows camera enumeration and device identity implementation |
| `WebcamFrameSource.h/.cpp` | Adapt a selected camera to the shared FrameCore source contract |
| `detail/AsyncFrameState.h` | Private synchronization for pending reads, latest-frame mailbox, callbacks, errors and flush state |
| `detail/AsyncSourceReaderCallback.h` | Private declaration for constructing the COM Source Reader callback |
| `detail/AsyncSourceReaderSession.h/.cpp` | Private scheduling of asynchronous Source Reader reads and flush/callback draining |

The old `InputSource/WebcamCapture/main.cpp`, standalone `app/main.cpp`, `app/WebcamFrameIntegrationTest.cpp` and module-local tests are intentionally not copied. They are legacy/demo/test assets, not runtime provider responsibilities. Focused async-state/session tests are maintained in the project-level `Tests/01-InputSource/A-Webcam/` directory.

## 3. Backend behavior

### Windows

The Windows path uses Media Foundation device enumeration and an asynchronous `IMFSourceReader`:

1. Initialize COM and Media Foundation for enumeration.
2. Enumerate video-capture devices and read their friendly names and symbolic links.
3. Open the selected device by its provider-issued symbolic link, not by its UI ordinal.
4. Create an asynchronous Source Reader callback.
5. Request RGB32 samples, validate frame dimensions/stride/buffer lengths, reuse a callback-owned BGRA scratch matrix, then convert the sample to an owned BGR `cv::Mat`.
6. Deliver the frame and a monotonic arrival timestamp.

Device processing/probing is capped at 64 entries. The provider still releases every COM activation returned by Media Foundation, including entries beyond the processing cap. If a selected device has a Media Foundation symbolic link and opening it fails, the provider reports failure; it does not silently select another camera. The OpenCV index path remains available when a caller explicitly supplies a camera without a symbolic link. Windows OpenCV fallback has not been qualified.

### Non-Windows

Discovery probes OpenCV camera backends returned by `cv::videoio_registry::getCameraBackends()` and camera indices from zero up to the configured probe limit (maximum 64). A candidate is accepted only after a non-empty frame is read. The selected camera is subsequently opened/read through `cv::VideoCapture`. Backend availability depends on the OpenCV build and host camera stack. This path has not been built or qualified in v3.

## 4. Frame and identity semantics

- Successful reads return an owned BGR `cv::Mat`; the Media Foundation path converts RGB32/BGRA to BGR.
- The provider moves the decoded matrix into `RawFrame`, avoiding the extra clone in the develop implementation.
- The BGRA scratch matrix is reused by the serial Source Reader sample callback. The BGR output still needs owned storage for transfer to the consumer, so OpenCV may allocate per delivered frame.
- Windows frames are limited to 16,384 pixels per dimension and a 256 MiB maximum BGRA input buffer; unsupported or oversized layouts are rejected.
- `capturedAt` is a `std::chrono::steady_clock` arrival timestamp.
- `mediaTimestamp` is cleared; this live-camera provider has no qualified media timeline timestamp.
- A Windows symbolic link is reported as a stable provider-issued `sourceId`. An OpenCV camera index is not treated as stable identity.
- Failed reads clear image and timestamp output to prevent stale-frame reuse.
- The current shared `bool read()` contract cannot distinguish temporary no-frame, device failure and terminal source failure. This remains a shared-contract decision.

## 5. Dependencies

### Project/external dependencies

| Dependency | Use |
|---|---|
| C++20 standard library | strings, vectors, chrono, synchronization, smart pointers and atomics |
| Shared `FrameCore` target | `IFrameSource`, `RawFrame`, `SourceDescriptor`, lifecycle contract |
| OpenCV 4 `core` | `cv::Mat` and image storage |
| OpenCV 4 `imgproc` | BGRA-to-BGR conversion |
| OpenCV 4 `videoio` | `cv::VideoCapture` and backend registry |

The parent build must configure:

```cmake
find_package(OpenCV 4 REQUIRED COMPONENTS
    core
    imgproc
    videoio
)
find_package(Threads REQUIRED)
```

OpenCV and FrameCore are public usage requirements because their types appear in the public Webcam interface. Windows camera enumeration and asynchronous Media Foundation headers are private implementation details under `src/` and are not exported through the target's public include directory.

### Windows SDK / operating system

The Windows implementation uses COM and Media Foundation APIs and links these import libraries:

| Library | Purpose |
|---|---|
| `mfplat` | Media Foundation platform, startup/shutdown, attributes and media-source primitives |
| `mfreadwrite` | Source Reader |
| `mfuuid` | Media Foundation GUID definitions |
| `ole32` | COM initialization and COM task-memory allocation |

Windows SDK headers include `Windows.h`, `mfapi.h`, `mfidl.h`, `mfobjects.h`, `mfreadwrite.h` and `mferror.h`. The host also needs a functioning camera/driver, Media Foundation runtime components and permission for the application to access the camera. These are OS/device prerequisites, not project files to copy here.

### Not direct A-Webcam dependencies

Qt 6 is used by application/UI and pipeline layers, not this provider library. Worker, IPC, Named Pipes, process supervision and source-factory code are parent InputSource integration concerns. Adaptor and vision algorithms are downstream consumers, not Webcam dependencies.

## 6. CMake integration contract

The static target is `WebcamCapture`. Private implementation headers are stored under `src/` and are not exposed through the public include directory. The module CMake requires the parent to define `FrameCore`, discover OpenCV and provide `Threads::Threads` before adding A-Webcam. It does not create fallback shared targets, discover project-wide dependencies, add sibling directories, or create tests/demo executables.

On Windows, Media Foundation and COM import libraries are linked privately. FrameCore and OpenCV are public because public headers expose their types.

The v3 repository currently has no root CMake build, no `Modules/01-InputSource/CMakeLists.txt`, and no v3 FrameCore target/header. Therefore the complete `WebcamCapture` target cannot yet be configured or built from v3. The independent async-core test target can be configured separately using OpenCV 4 core and Threads.

## 7. Power of 10 source review

This is a source-level review against `Documents/01-Power-of-10.md`, not a formal proof, certification or claim of full compliance.

| Rule | Assessment | Evidence / limitation |
|---|---|---|
| 1 — Simple control flow | Partial | No explicit `goto`, `setjmp` or `longjmp`; full call-graph/indirect-recursion analysis not run. |
| 2 — Bounded loops | Partial; shutdown exception | Device processing/probing capped at 64; COM activation cleanup follows the count returned by the OS API; pixel-copy loop is bounded by validated frame height and frame-size limits. Backend calls/callbacks are external. Flush and callback-drain waits remain unbounded because releasing COM callback state on timeout would risk use-after-free; bounded containment requires a parent process boundary. |
| 3 — Dynamic allocation | Exception required | BGRA scratch storage is reused within the callback; the owned BGR output, OpenCV conversion internals, vectors, strings, `make_shared` and `make_unique` may still allocate. Windows input buffer size is capped at 256 MiB and exceptions in sample conversion are converted to failure. OpenCV allocator behavior and peak process memory are not measured. |
| 4 — Short/cohesive functions | Partial; substantially improved | `WindowsCapture::open`, `close`, sample conversion and camera discovery now delegate to cohesive helpers. Most reviewed functions are at or below the approximate 60-line guide; `readFrameLayout` remains near the threshold. No automated complexity metric has run. |
| 5 — Assertions | Partial | Frame-layout preconditions and callback-count invariants are asserted, with runtime validation/recovery kept separate. The complete function-by-function assertion review remains open; no meaningless two-assertions-per-function padding was added. |
| 6 — Smallest scope | Source-level improvement | Mutable capture/callback state is instance-owned. WebcamCapture is explicitly non-thread-safe; an opened Windows capture enforces same-thread open/read/release/destruction to preserve COM apartment ownership. The host must honor that contract. |
| 7 — Inputs/results | Improved; API exception remains | Frame dimensions, stride, buffer lengths and Media Foundation object creation results are checked. COM-allocated strings and activation arrays use RAII; other COM interfaces use explicit release paths. Shutdown HRESULT failures are sent to Windows debug output. The shared bool read API still conflates no-frame and failure states. |
| 8 — Preprocessor | Platform branches localized | Windows-specific implementation is isolated behind `_WIN32`; no project-specific macro metaprogramming. |
| 9 — Pointers/ownership | Explicit platform exception | COM interface pointers and the COM callback are required by Media Foundation and remain localized in `src`. The Source Reader owns callback references; the module retains state/session resources until callback drain. |
| 10 — Diagnostics/static analysis | Partially automated | GitHub Actions builds/tests the standalone async core in Debug and Release and runs Clang Static Analyzer checks on `AsyncSourceReaderSession.cpp` and its test executable. The Windows Media Foundation implementation and complete FrameCore-linked module are not compiled or analyzed by this workflow. |

### Lifecycle and threading limitations

Asynchronous sample delivery does not prove bounded shutdown. `waitForFlush()` and `waitForReadAndCallbacks()` wait without a timeout. If a required callback never completes, Close may wait indefinitely. Releasing the Source Reader, callback or state after a timeout would risk use-after-free; therefore the provider deliberately retains the safe drain wait. Bounded containment requires the future parent Worker/process boundary and is not claimed inside A-Webcam.

COM initialization and Media Foundation interface use are thread-affine. An opened Windows `WebcamCapture` must be opened, read, released and destroyed on the same thread. A wrong-thread close fails fast rather than releasing COM resources from an invalid apartment. The class is not thread-safe.

## 8. Verification and deferred work

### Completed in this port

- Webcam-specific runtime headers and sources are placed in A-Webcam.
- Windows Media Foundation discovery and asynchronous Source Reader support are included.
- The adapter consumes the shared FrameCore contract without copying FrameCore or Worker code into A-Webcam.
- CMake declares OpenCV and Windows SDK dependencies and requires parent-owned FrameCore.
- Private implementation headers are kept under `src/`; only Webcam public interfaces remain under `include/`.
- Enumeration/probing is capped at 64; frame dimensions, stride and buffer lengths are validated; failed reads clear output and successful reads move frame storage.
- A reusable callback-owned BGRA scratch matrix reduces recurring temporary allocation.
- Project-level async-state/session tests and a Debug/Release GitHub Actions workflow have been added.
- Standalone demos and module-local tests are not copied.

### Verified

- GitHub Actions run [47694552254](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/47694552254): standalone async-core CMake configure, build and CTest passed in both Debug and Release; the Clang Static Analyzer job also passed for the session implementation and test executable.

### Not verified

- Full v3 Debug/Release module configure/build (the parent FrameCore target is absent).
- Windows Media Foundation compile and real-camera tests.
- Windows Media Foundation on supported Windows versions/drivers.
- Non-Windows OpenCV backends or Windows OpenCV fallback.
- Callback race/lifetime stress, disconnect/reconnect and device removal.
- Full-module zero-warning build and static analysis of the Windows Media Foundation path.
- Bounded Open/Read/Close behavior.

### Deferred completion

Resume after A-Recorded, A-Webcam and A-Direct have all completed module-level implementation and shared InputSource build/test infrastructure exists:

1. Finalize FrameCore contracts, error/EOF semantics, frame ownership and module boundaries.
2. Add parent `Modules/01-InputSource/CMakeLists.txt` and integrate all providers.
3. Extend the project-level tests for discovery, invalid/removed devices, output clearing, identity, actual Media Foundation callback races, flush and reconnect.
4. Add Windows CI that compiles the complete Webcam target once FrameCore and parent CMake integration exist.
5. Run Debug/Release builds and tests plus static analysis in GitHub Actions, retaining reports.
6. Validate real cameras on Windows and representative OpenCV backends on non-Windows; separately qualify any Windows OpenCV fallback.
7. Revisit all ten rules with call-graph, complexity, allocation and lifecycle evidence.

**Current disposition:** The focused asynchronous state/session test target passed in Debug and Release, and the Clang Static Analyzer job passed for the generic async-core files, in GitHub Actions run `47694552254`. The complete A-Webcam target remains unbuilt because v3 lacks parent FrameCore/CMake integration; Windows Media Foundation and real-camera behavior remain unqualified. Full Power of 10 compliance and bounded Close are not claimed.
