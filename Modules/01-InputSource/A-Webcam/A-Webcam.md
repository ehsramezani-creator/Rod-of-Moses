# A-Webcam — Webcam Input-Source Module

**Reference:** `develop:InputSource/WebcamCapture`  
**Status:** Source ported/adapted into v3; build, tests and runtime qualification pending.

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
│   ├── WebcamFrameSource.h
│   ├── WindowsCameraDeviceProvider.h
│   └── detail/
│       ├── AsyncFrameState.h
│       ├── AsyncSourceReaderCallback.h
│       └── AsyncSourceReaderSession.h
└── src/
    ├── AsyncSourceReaderSession.cpp
    ├── WebcamCapture.cpp
    ├── WebcamFrameSource.cpp
    └── WindowsCameraDeviceProvider.cpp
```

| File | Responsibility |
|---|---|
| `WebcamCapture.h/.cpp` | Discover/open/read/release a camera and select its capture backend |
| `WindowsCameraDeviceProvider.h/.cpp` | Enumerate Windows cameras and retrieve friendly names and symbolic-link identities |
| `WebcamFrameSource.h/.cpp` | Adapt a selected camera to the shared FrameCore source contract |
| `detail/AsyncFrameState.h` | Synchronize pending reads, latest-frame mailbox, callbacks, errors and flush state |
| `detail/AsyncSourceReaderCallback.h` | Declare construction of the private COM Source Reader callback |
| `detail/AsyncSourceReaderSession.h/.cpp` | Schedule asynchronous Source Reader reads and coordinate flush/callback draining |

The old `InputSource/WebcamCapture/main.cpp`, standalone `app/main.cpp`, `app/WebcamFrameIntegrationTest.cpp` and module-local tests are intentionally not copied. They are legacy/demo/test assets, not runtime provider responsibilities. Tests are deferred to the project-level test structure selected for v3.

## 3. Backend behavior

### Windows

The Windows path uses Media Foundation device enumeration and an asynchronous `IMFSourceReader`:

1. Initialize COM and Media Foundation for enumeration.
2. Enumerate video-capture devices and read their friendly names and symbolic links.
3. Open the selected device by its provider-issued symbolic link, not by its UI ordinal.
4. Create an asynchronous Source Reader callback.
5. Request RGB32 samples, copy the sample buffer to an owned BGRA `cv::Mat`, then convert it to BGR.
6. Deliver the frame and a monotonic arrival timestamp.

Device processing/probing is capped at 64 entries. The provider still releases every COM activation returned by Media Foundation, including entries beyond the processing cap. If a selected device has a Media Foundation symbolic link and opening it fails, the provider reports failure; it does not silently select another camera. The OpenCV index path remains available when a caller explicitly supplies a camera without a symbolic link. Windows OpenCV fallback has not been qualified.

### Non-Windows

Discovery probes OpenCV camera backends returned by `cv::videoio_registry::getCameraBackends()` and camera indices from zero up to the configured probe limit (maximum 64). A candidate is accepted only after a non-empty frame is read. The selected camera is subsequently opened/read through `cv::VideoCapture`. Backend availability depends on the OpenCV build and host camera stack. This path has not been built or qualified in v3.

## 4. Frame and identity semantics

- Successful reads return an owned BGR `cv::Mat`; the Media Foundation path converts RGB32/BGRA to BGR.
- The provider moves the decoded matrix into `RawFrame`, avoiding the extra clone in the develop implementation.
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

OpenCV and FrameCore are public usage requirements because their types appear in the public Webcam interface.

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

The static target is `WebcamCapture`. The module CMake requires the parent to define `FrameCore`, discover OpenCV and provide `Threads::Threads` before adding A-Webcam. It does not create fallback shared targets, discover project-wide dependencies, add sibling directories, or create tests/demo executables.

On Windows, Media Foundation and COM import libraries are linked privately. FrameCore and OpenCV are public because public headers expose their types.

The v3 repository currently has no root CMake build, no `Modules/01-InputSource/CMakeLists.txt`, and no v3 FrameCore target/header. Therefore this target cannot yet be configured or built from v3. CMake presence is not build evidence.

## 7. Power of 10 source review

This is a source-level review against `Documents/01-Power-of-10.md`, not a formal proof, certification or claim of full compliance.

| Rule | Assessment | Evidence / limitation |
|---|---|---|
| 1 — Simple control flow | Partial | No explicit `goto`, `setjmp` or `longjmp`; full call-graph/indirect-recursion analysis not run. |
| 2 — Bounded loops | Partial; shutdown exception | Device processing/probing capped at 64; COM activation cleanup follows the count returned by the OS API; pixel-copy loop is bounded by validated frame height. Backend calls/callbacks are external. Flush and callback-drain waits have no timeout, so Close is not bounded. |
| 3 — Dynamic allocation | Exception required | OpenCV matrices/conversion, vectors, strings, `make_shared` and `make_unique` may allocate. Frequency, maximum bytes and allocation-failure behavior are unmeasured. |
| 4 — Short/cohesive functions | Not fully measured | State/session helpers are cohesive; `WindowsCapture::open` and COM/backend functions are substantial. No automated function-length/complexity metrics run. |
| 5 — Assertions | Pending review | Runtime inputs and HRESULT/status results are checked. No artificial assertions were added; invariant/assertion review remains pending. |
| 6 — Smallest scope | Source-level review only | Mutable capture/callback state is instance-owned; operation temporaries are local. Concurrency/lifetime review needs targeted tests. |
| 7 — Inputs/results | Source-level improvements | Probe counts and conversion dimensions/lengths are checked; important API results are marked `[[nodiscard]]`. The bool read API still conflates no-frame and failure states. |
| 8 — Preprocessor | Platform branches localized | Windows-specific implementation is isolated behind `_WIN32`; no project-specific macro metaprogramming. |
| 9 — Pointers/ownership | Explicit platform exception | COM interface pointers and callback are required by Media Foundation. Ownership is localized; callback lifetime depends on flush/drain coordination. |
| 10 — Diagnostics/static analysis | Not verified | CMake enables `/W4 /permissive-` or `-Wall -Wextra -Wpedantic`; no v3 build, warning report or static-analysis run exists. |

### Lifecycle limitation

Asynchronous sample delivery does not prove bounded shutdown. `waitForFlush()` and `waitForReadAndCallbacks()` wait without a timeout. If a required callback never completes, Close may wait indefinitely. Worker-process termination in a future parent architecture may provide containment, but it does not prove bounded cancellation inside A-Webcam. The lifecycle contract therefore remains fail-closed/unqualified; no Open, Read or Close operation is marked bounded without backend-specific evidence.

## 8. Verification and deferred work

### Completed in this port

- Webcam-specific runtime headers and sources are placed in A-Webcam.
- Windows Media Foundation discovery and asynchronous Source Reader support are included.
- The adapter consumes the shared FrameCore contract without copying FrameCore or Worker code into A-Webcam.
- CMake declares OpenCV and Windows SDK dependencies and requires parent-owned FrameCore.
- Enumeration/probing is capped at 64; failed reads clear output and successful reads move frame storage.
- Standalone demos and module-local tests are not copied.

### Not verified

- v3 Debug/Release configure/build.
- Unit/integration tests or real-camera tests.
- Windows Media Foundation on supported Windows versions/drivers.
- Non-Windows OpenCV backends or Windows OpenCV fallback.
- Callback race/lifetime stress, disconnect/reconnect and device removal.
- Zero-warning build or static analysis.
- Bounded Open/Read/Close behavior.

### Deferred completion

Resume after A-Recorded, A-Webcam and A-Direct have all completed module-level implementation and shared InputSource build/test infrastructure exists:

1. Finalize FrameCore contracts, error/EOF semantics, frame ownership and module boundaries.
2. Add parent `Modules/01-InputSource/CMakeLists.txt` and integrate all providers.
3. Add project-level Webcam tests outside this runtime module for discovery, invalid/removed devices, open/read/close, output clearing, identity, callback errors, flush and reconnect.
4. Run Debug/Release builds and tests plus static analysis in GitHub Actions, retaining reports.
5. Validate real cameras on Windows and representative OpenCV backends on non-Windows; separately qualify any Windows OpenCV fallback.
6. Revisit all ten rules with call-graph, complexity, allocation and lifecycle evidence.

**Current disposition:** Webcam runtime source has been ported into v3, but A-Webcam remains unbuilt, untested and not runtime-qualified. Full Power of 10 compliance and bounded lifecycle are not claimed.
