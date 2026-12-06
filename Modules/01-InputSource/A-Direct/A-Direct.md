# A-Direct — Windows Direct Screen-Capture Module

**Document type:** Module architecture and implementation reference  
**Module path:** `Modules/01-InputSource/A-Direct`  
**Current implementation language:** C++20  
**Platform:** Windows  
**Capture API:** Windows Graphics Capture (WinRT)  
**GPU/API layer:** Direct3D 11 and DXGI  
**Image representation:** OpenCV `cv::Mat`  
**Current validation status:** Initial source checks passed; full module build and runtime validation are still pending.

---

## 1. Purpose and responsibility

A-Direct is the Direct screen-capture input module inside the larger `01-InputSource` module.

Its responsibility is to capture frames from a selected Windows application window and expose those frames through the shared frame-source interface expected by the InputSource architecture.

At a high level, A-Direct:

1. Receives a Windows window handle (`HWND`) identifying the window to capture.
2. Creates and owns the Direct3D 11 device/context required by Windows Graphics Capture.
3. Creates a Windows Graphics Capture item, frame pool, and capture session for that window.
4. Retrieves captured frames from the frame pool.
5. Copies GPU frame textures into a bounded set of CPU-readable staging textures.
6. Maps completed staging textures without blocking, copies the BGRA pixels into an owned OpenCV image, and returns a `RawFrame`.
7. Exposes source identity/availability information and Direct-specific diagnostic counters and timings.
8. Releases capture, GPU, and readback resources when closed.

A-Direct is a **source provider**, not a frame-normalization or algorithm module. It obtains pixels from the selected window and returns them in the source-level frame representation. Common frame contracts belong to the shared FrameCore layer; downstream adaptation, processing, algorithms, and GUI responsibilities do not belong here.

### 1.1 Explicit responsibility boundary

A-Direct owns:

- Windows Graphics Capture objects used for this capture session.
- The Direct3D 11 device and immediate context created by this provider.
- The staging-texture ring used for GPU-to-CPU readback.
- Direct-specific diagnostics and operation timing.
- The implementation of the Direct source lifecycle and descriptor.

A-Direct does not own:

- The application-wide InputSource composition root or source-selection UI.
- Recorded-file decoding or webcam device discovery.
- Shared frame contracts such as `RawFrame`, `IFrameSource`, and `SourceDescriptor`.
- Generic frame normalization, color-space conversion policy, resizing, or temporal adaptation.
- Algorithm execution, GameAgent behavior, or GUI presentation.
- A generic worker/process-isolation protocol.

Those responsibilities must remain in their designated modules or shared layers.

---

## 2. Directory and file structure

The current directory contains 13 tracked files:

```text
A-Direct/
├── A-Direct.md
├── CMakeLists.txt
├── include/
│   ├── DirectCaptureSession.h
│   ├── DirectDeviceManager.h
│   ├── DirectDiagnostics.h
│   ├── DirectFrameReadback.h
│   ├── DirectFrameSource.h
│   └── OperationTiming.h
└── src/
    ├── DirectCaptureSession.cpp
    ├── DirectDeviceManager.cpp
    ├── DirectDiagnostics.cpp
    ├── DirectFrameReadback.cpp
    ├── DirectFrameSource.cpp
    └── ScopedTextureUnmap.h
```

The six headers under `include/` define the module's component interfaces and timing utility. The five `.cpp` files implement those components. `ScopedTextureUnmap.h` is a private implementation helper kept beside the source files.

### 2.1 File responsibility map

| File | Single cohesive responsibility |
|---|---|
| `CMakeLists.txt` | Defines and configures the `DirectCapture` build target and its dependencies. |
| `include/DirectFrameSource.h` | Declares the public Direct source object and its coordination state. |
| `src/DirectFrameSource.cpp` | Coordinates open/read/close, frame acquisition, source description, and component interaction. |
| `include/DirectDeviceManager.h` | Declares ownership and access to the native and WinRT Direct3D device objects. |
| `src/DirectDeviceManager.cpp` | Creates, exposes, and releases the Direct3D 11 device/context and WinRT projection. |
| `include/DirectCaptureSession.h` | Declares ownership of the Windows Graphics Capture item, frame pool, and session. |
| `src/DirectCaptureSession.cpp` | Opens, reads from, recreates, and closes the Windows Graphics Capture session resources. |
| `include/DirectFrameReadback.h` | Declares the bounded staging-texture ring and readback operations. |
| `src/DirectFrameReadback.cpp` | Creates staging textures, queues GPU copies, maps completed copies, and produces owned CPU frames. |
| `include/DirectDiagnostics.h` | Defines Direct-specific counters, error state, and timing measurements. |
| `src/DirectDiagnostics.cpp` | Formats the diagnostic state as a readable summary string. |
| `include/OperationTiming.h` | Provides atomic operation counters, maximum-duration tracking, and scoped timing. |
| `src/ScopedTextureUnmap.h` | Provides a scoped RAII guard and helper functions that guarantee Unmap after a successful Map. |

A file may contain several related functions. The intended rule is one cohesive responsibility per file/component, not one function per file.

---

## 3. Component architecture

```mermaid
flowchart TD
    Caller["InputSource caller"]
    Source["DirectFrameSource\nCoordinator / IFrameSource"]
    Session["DirectCaptureSession\nWindows Graphics Capture"]
    Device["DirectDeviceManager\nD3D11 device + context"]
    Readback["DirectFrameReadback\n3-slot staging ring"]
    Diagnostics["DirectDiagnostics\nCounters / errors / timings"]
    Timing["OperationTiming"]
    Frame["RawFrame\nowned OpenCV cv::Mat"]

    Caller --> Source
    Source --> Session
    Source --> Device
    Source --> Readback
    Source --> Diagnostics
    Session --> Device
    Session --> Diagnostics
    Device --> Readback
    Readback --> Diagnostics
    Readback --> Frame
    Diagnostics --> Timing
    Source --> Frame
```

### 3.1 DirectFrameSource — coordinator

`DirectFrameSource` implements the source-facing operations and coordinates the other components. It is intentionally not the owner of every low-level capture detail.

Its main state includes:

- `window_`: the target window handle supplied at construction.
- `opened_`: whether the source has completed its open sequence.
- `captureSessionId_`: an identifier generated for the current capture session.
- `diagnostics_`: shared Direct diagnostics state.
- `deviceManager_`: Direct3D device/context owner.
- `captureSession_`: Windows Graphics Capture session owner.
- `readback_`: staging-texture ring owner.
- `framePoolWidth_` and `framePoolHeight_`: dimensions currently used by the frame pool.

Its main methods are:

- `open()`: validates the window and initializes the device and capture session.
- `read(RawFrame&)`: attempts to return a completed readback frame; otherwise queues another capture frame.
- `isOpened()`: reports whether the source is logically open and has not entered the recorded fatal read-stage states.
- `close()`: stops capture and releases owned resources.
- `name()`: returns the source name, `Direct`.
- `descriptor()`: reports source kind, connection kind, backend, availability, and session identity.
- `diagnosticSummary()`: returns the formatted diagnostics.

The coordinator catches WinRT HRESULT exceptions and other exceptions at the source API boundary. It records the failure and returns the interface's boolean failure result rather than allowing those exceptions to escape from `open()` or `read()`.

### 3.2 DirectDeviceManager — Direct3D device ownership

`DirectDeviceManager` owns:

- A native `ID3D11Device`.
- Its immediate `ID3D11DeviceContext`.
- A WinRT `IDirect3DDevice` projection of the native DXGI device.

Creation sequence:

1. Clear any previously owned device objects.
2. Call `D3D11CreateDevice` using the hardware driver and BGRA support.
3. Query the native device for `IDXGIDevice`.
4. Convert the DXGI device to the WinRT Direct3D device with `CreateDirect3D11DeviceFromDXGIDevice`.
5. Store the resulting WinRT projection.

The component exposes non-owning native pointers for the readback implementation and a WinRT device value for the capture-session API. `reset()` releases the WinRT projection, context, and native device.

### 3.3 DirectCaptureSession — Windows Graphics Capture lifecycle

`DirectCaptureSession` owns:

- `GraphicsCaptureItem`: identifies the selected window.
- `Direct3D11CaptureFramePool`: receives captured frames.
- `GraphicsCaptureSession`: starts and controls capture.
- The `FrameArrived` event registration token.
- A shared reference to `DirectDiagnostics` used by the event callback and cleanup operations.

Its open sequence is:

1. Close any previous session.
2. Validate the window handle, WinRT device, and diagnostics object.
3. Check `GraphicsCaptureSession::IsSupported()`.
4. Create a `GraphicsCaptureItem` for the supplied `HWND`.
5. Read and validate the initial content size.
6. Create a free-threaded frame pool using `B8G8R8A8UIntNormalized` and a frame-pool buffer count of 2.
7. Register a `FrameArrived` callback. The callback only increments the atomic `framesArrived` counter.
8. Create the capture session and call `StartCapture()`.

The component provides:

- `tryGetNextFrame()`: retrieves the next available frame, or a null frame if none is ready.
- `size()`: returns the capture item's current size.
- `recreate()`: recreates the frame pool for a changed frame size.
- `isOpen()`: checks that the session and frame pool exist.
- `close()`: unregisters the event and closes the session and frame pool.

Cleanup is split into small operations so event unregistration, session close, and frame-pool close can each record their own failure. Cleanup methods are `noexcept`; failures are recorded in `lastCleanupError` where possible.

### 3.4 DirectFrameReadback — GPU-to-CPU transfer

`DirectFrameReadback` owns a fixed array of **three** staging slots:

`SlotCount = 3`

Each slot contains:

- A staging `ID3D11Texture2D`.
- The texture width and height.
- A `pending` flag indicating whether a GPU copy is awaiting CPU readback.

The ring is bounded: it cannot grow beyond three slots. A slot is eligible for reuse only when it is not pending.

#### Creating or reusing a slot

`ensureSlot()`:

1. Validates the D3D device and source texture.
2. Finds a slot whose `pending` flag is false.
3. Reads the source texture description.
4. Rejects zero or too-large dimensions, non-BGRA format, multisampled textures, and unsupported mip/array layouts.
5. Creates or recreates a staging texture if the slot does not already match the required dimensions.
6. Configures the staging texture for CPU read access.
7. Returns the selected slot index.

If all three slots are pending, no slot is available and the caller does not queue another copy on that call.

#### Queueing a GPU copy

`queueCopy()` validates the context, source texture, slot index, and slot state. It then calls `ID3D11DeviceContext::CopyResource` to copy the captured GPU texture into the selected staging texture and marks the slot pending.

#### Consuming a completed copy

`consumePending()` scans the fixed three-slot array. For each pending slot it attempts a non-blocking read through `D3D11_MAP_FLAG_DO_NOT_WAIT`.

- `DXGI_ERROR_WAS_STILL_DRAWING` means the GPU copy is not ready yet. The slot remains pending for a later read attempt.
- A failed Map result is recorded, and the affected slot is released for reuse.
- A successful Map is processed while the resource is mapped. The mapped data is copied into an OpenCV `cv::Mat`.
- The slot is marked no longer pending after the mapped operation completes.
- A successful frame receives a monotonic `capturedAt` timestamp and is returned to the caller.

The returned `cv::Mat` owns its pixel memory: `copyMappedFrame()` uses `mappedBgra.copyTo(frame.image)`. The image therefore does not depend on the staging texture remaining mapped after `read()` returns.

The implementation validates that mapped data exists and that `RowPitch` is at least the minimum number of bytes for the BGRA row before constructing the temporary OpenCV view.

### 3.5 ScopedTextureUnmap — mapped-resource lifetime

`ScopedTextureUnmap` is a private RAII helper. It is constructed only after a successful Map operation and calls `Unmap` when leaving scope.

This protects the mapped-resource lifetime on normal return and exception paths. It can optionally measure Unmap duration through `OperationTiming`.

The adjacent helpers:

- `tryMapReadbackTexture()`: performs a non-blocking D3D Map call.
- `withMappedTexture()`: invokes the mapped-data callback only after the supplied Map-success predicate passes, and ensures the RAII guard exists while the mapped callback executes.

The helper does not own the D3D context or texture; it only scopes the Map/Unmap pairing.

### 3.6 DirectDiagnostics — observability

`DirectDiagnostics` stores atomic counters and error codes so state can be updated safely by the capture callback and read by diagnostic queries.

Tracked state includes:

- Number of `FrameArrived` callbacks.
- Last open HRESULT.
- Last operational HRESULT.
- Last cleanup HRESULT.
- Last read-stage value.
- Call counts and maximum durations for open, read, frame retrieval, readback Map, Unmap, GPU copy, frame-pool recreation, event unregistration, session close, frame-pool close, and overall close.

`summary()` formats a snapshot of these values as a string. Formatting uses standard string operations and is intended for diagnostics, not the per-pixel frame-copy path.

### 3.7 OperationTiming — bounded timing telemetry

`OperationTiming` stores:

- `calls`: total recorded calls.
- `maxDurationNanoseconds`: the largest duration successfully recorded.

`ScopedOperationTimer` captures a steady-clock start time and records elapsed nanoseconds when destroyed.

The maximum-duration update uses an atomic compare/exchange loop limited to four attempts. Under contention, a peak update can be missed. This is an intentional trade-off: timing is diagnostic telemetry, not capture control state. The call counter is still incremented.

---

## 4. End-to-end operating mechanism

### 4.1 Opening a source

```text
Caller
  |
  | DirectFrameSource::open()
  v
Validate HWND
  |
  v
DirectDeviceManager::create()
  |-- D3D11CreateDevice
  |-- Query IDXGIDevice
  |-- Create WinRT IDirect3DDevice
  |
  v
DirectCaptureSession::open()
  |-- Create GraphicsCaptureItem for HWND
  |-- Validate initial content size
  |-- Create free-threaded frame pool (2 frames)
  |-- Register FrameArrived counter callback
  |-- Create session and StartCapture()
  |
  v
Store initial frame-pool dimensions and capture session ID
  |
  v
opened_ = true
```

If validation or initialization fails, the HRESULT is recorded in `lastOpenError`, cleanup is attempted, and `open()` returns false.

The capture session identifier is generated from the current process ID and a process-local incrementing counter. It identifies this capture session instance; it is not a stable physical display/window identity.

### 4.2 Reading frames

The current read path is asynchronous and non-blocking with respect to staging-texture Map:

```text
Caller
  |
  | DirectFrameSource::read(frame)
  v
Reset frame.mediaTimestamp
  |
  v
Check source/session/device state
  |
  v
DirectFrameReadback::consumePending()
  |
  +---- completed staging copy found?
  |          |
  |          +-- YES --> Map -> validate mapped data
  |          |           -> copy BGRA into owned cv::Mat
  |          |           -> Unmap via RAII
  |          |           -> return true
  |          |
  |          +-- NO --> continue
  |
  v
DirectFrameSource::queueNextFrameReadback()
  |
  | DirectCaptureSession::tryGetNextFrame()
  |
  +---- no frame available --> return false
  |
  v
Validate ContentSize
  |
  +---- size changed --> close current frame
  |                      -> recreate frame pool
  |                      -> reset staging slots
  |                      -> return false
  |
  v
Obtain native ID3D11Texture2D from captured surface
  |
  v
Find/create a free staging slot
  |
  v
CopyResource(source texture -> staging texture)
  |
  v
Mark slot pending and return false
```

Consequently, a call to `read()` can return false even when capture is functioning normally: it may have queued a frame but not yet have a completed CPU-readable frame to return. The caller must continue polling according to the surrounding InputSource contract.

The implementation uses two separate bounded resource counts:

- Windows Graphics Capture frame-pool buffer count: **2**.
- DirectFrameReadback staging slots: **3**.

These counts belong to different queues/resources and must not be interpreted as a single five-frame queue.

### 4.3 Frame data and timestamps

On entry to `read()`, `frame.mediaTimestamp` is cleared. Direct is a live screen-capture source and currently does not supply a source-media timeline timestamp.

After a successful readback:

- `frame.image` contains an owned BGRA OpenCV image.
- `frame.capturedAt` is set from `std::chrono::steady_clock::now()` after the mapped image copy.
- `frame.mediaTimestamp` remains empty.

The timestamp therefore represents the local monotonic time at which the CPU frame copy completed; it is not a timestamp supplied by Windows Graphics Capture and is not the original presentation time of the captured content.

### 4.4 Content-size changes

If a captured frame reports dimensions different from the dimensions currently used by the frame pool:

1. The current captured frame is closed.
2. The capture frame pool is recreated with the new dimensions.
3. The cached dimensions are updated.
4. All staging slots are reset.
5. No frame is returned by that read call.

The next calls resume acquisition using the recreated pool and newly sized staging resources.

### 4.5 Closing a source

`DirectFrameSource::close()`:

1. Marks the source as not opened.
2. Clears the current capture session ID.
3. Unregisters the FrameArrived callback.
4. Closes the Windows capture session.
5. Closes the frame pool.
6. Clears the capture item and diagnostics reference held by the session component.
7. Releases all staging textures and clears slot state.
8. Releases the WinRT device projection, immediate context, and native D3D device.
9. Resets cached frame-pool dimensions.

The destructors of `DirectFrameSource` and `DirectCaptureSession` also call their respective close operations, making cleanup repeatable through the current ownership design.

---

## 5. Source-facing contract

The implementation is designed to implement the shared `framecore::IFrameSource` contract. The shared contract is not defined inside A-Direct; the current CMake file expects it to be supplied by the `FrameCore` target.

The source-facing behavior is:

| Interface member | A-Direct behavior |
|---|---|
| `open()` | Initializes Direct3D and Windows Graphics Capture; returns false and records the open HRESULT on failure. |
| `read(RawFrame&)` | Returns true only when a completed staging readback has been copied into the output frame. Returns false when no frame is ready or an error occurs. |
| `isOpened()` | Requires the logical open flag, a valid window, and a read-stage value other than the two recorded fatal read states (7 and 8). |
| `close()` | No-throw cleanup of capture, readback, and device resources. |
| `name()` | Returns `Direct`. |
| `descriptor()` | Reports ScreenCapture / LocalDevice / Windows.Graphics.Capture, current window availability, and a per-session source ID when open. |
| `diagnosticSummary()` | A Direct-specific extension for reporting counters, HRESULTs, and timings; it is not part of the common interface shown in FrameCore. |

### 5.1 Descriptor semantics

The current descriptor reports:

- `displayName`: the window title converted to UTF-8 when available; otherwise `Direct`.
- `sourceKind`: `SourceKind::ScreenCapture`.
- `connectionKind`: `ConnectionKind::LocalDevice`.
- `backendId`: `Windows.Graphics.Capture`.
- `available`: whether the stored `HWND` currently passes `IsWindow`.
- `sourceId`: the generated capture session ID while a session is open; otherwise empty.
- `identityStable`: false, because this identifier is a session instance identifier rather than a stable identity for a physical source.

This descriptor does not claim that a window handle or generated session ID is a stable identity across application restarts.

### 5.2 Lifecycle qualification is not yet implemented here

The current shared FrameCore interface in the existing project also defines a bounded-lifecycle contract through `IFrameSource::lifecycleContract()`. The A-Direct class currently does **not** declare an override for that method. Under the shared interface's fail-closed default, Direct is therefore not qualified for bounded-worker admission until explicit Open/Read/Close cancellation and maximum-blocking guarantees, evidence references, and environment scope are implemented.

This is an integration item, not proof that the current calls are bounded. The non-blocking staging Map alone does not establish a bounded lifecycle for the complete `open()`, `read()`, or `close()` operation.

---

## 6. Build configuration and dependencies

The local `CMakeLists.txt` defines a static library target:

`DirectCapture`

It:

- Rejects non-Windows platforms.
- Requires a pre-existing CMake target named `FrameCore`.
- Compiles the five implementation source files.
- Exposes the module's `include/` directory to consumers.
- Requires C++20 and disables compiler-specific C++ extensions.
- Enables `/W4 /permissive-` for MSVC, or `-Wall -Wextra -Wpedantic` for other compilers.
- Links `FrameCore`, `windowsapp`, `d3d11`, and `dxgi`.
- Defines `WIN32_LEAN_AND_MEAN` and `NOMINMAX` privately.

### 6.1 Expected external contracts and libraries

| Dependency | Why it is needed |
|---|---|
| `FrameCore` | Supplies `IFrameSource`, `RawFrame`, `SourceDescriptor`, and shared source enums/types. |
| Windows SDK / WinRT | Windows Graphics Capture, window handles, WinRT projections, and interop declarations. |
| Direct3D 11 / DXGI | Device creation, GPU textures, staging resources, copy, Map, and Unmap. |
| OpenCV core | `cv::Mat` construction and owned image copying. |
| C++20 standard library | Atomics, arrays, chrono, strings, memory, and related utilities. |

The module currently relies on the `FrameCore` target to expose the required shared include paths and any transitive OpenCV include/link requirements. Those target properties must be confirmed when the v3 shared layer is added.

### 6.2 Current integration blocker

At the time this document is written, the v3 branch does not yet contain all of the build integration required to build A-Direct as part of the complete project:

- A repository-root `CMakeLists.txt` is not present.
- The `Modules/01-InputSource/CMakeLists.txt` parent entry point is not present.
- The `FrameCore` target definition is not present in the v3 tree.

A-Direct's own CMake file is therefore a module-level build definition with an explicit prerequisite, not a standalone complete build entry point. Do not create a dummy `FrameCore` target merely to make this target appear to configure successfully.

---

## 7. Error handling and diagnostic stages

### 7.1 Error storage

- `lastOpenError`: last failure from source opening.
- `lastError`: last operational/readback failure.
- `lastCleanupError`: last recorded cleanup failure.
- `lastReadStage`: compact stage indicator used to diagnose the current/last read path.
- Timing counters: call count and maximum observed duration for selected operations.

HRESULT values are stored as signed 32-bit values and formatted as eight hexadecimal digits in the summary.

### 7.2 Read-stage values currently written

| Value | Meaning in the current implementation |
|---:|---|
| 0 | Reset/open baseline state. |
| 1 | Read operation has passed the initial source/device checks. |
| 2 | A captured frame was obtained. |
| 3 | Captured frame size is valid and processing continues. |
| 4 | A readback slot was selected. |
| 5 | GPU copy was queued into a staging slot. |
| 6 | A pending readback was successfully copied into the output frame. |
| 7 | A recorded fatal read-state/exception path. |
| 8 | An unexpected exception path. |
| 9 | Staging-texture Map failed. |
| 10 | Mapped-frame data validation or image-copy path did not produce a frame. |

These are implementation diagnostic codes, not a stable public protocol. If external tools begin consuming them, they should be promoted into a documented enum/contract rather than relying on unexplained integer values.

### 7.3 Failure behavior worth knowing

- Invalid or destroyed window handles prevent opening or reading.
- Unsupported Windows Graphics Capture produces an open failure.
- Invalid capture dimensions are rejected.
- Unsupported source texture formats/layouts are rejected before staging texture creation.
- A pending GPU copy is treated as “not ready yet,” not as a fatal Map error.
- Failed Map operations are recorded and the affected slot is made reusable.
- A failed image copy is not returned as a successful frame.
- Exceptions from the source read path are caught at the coordinator and converted to false with diagnostics.
- Cleanup errors are recorded where possible; cleanup remains no-throw.

A false result from `read()` is not, by itself, proof of a fault. It can mean no frame is available yet, the GPU copy is still pending, all staging slots are occupied, the frame pool was recreated after a size change, or an error occurred. Callers must use the diagnostics and source lifecycle state when they need to distinguish these cases.

---

## 8. Resource, memory, and concurrency model

### 8.1 Bounded resources

- The Windows frame pool is created with a buffer count of 2.
- The CPU readback staging ring has exactly 3 slots.
- The atomic maximum-duration update attempts at most 4 compare/exchange operations.
- The readback loop scans only the fixed three-slot array.

These bounds limit the resources controlled directly by the module. They do not prove that all allocations performed internally by WinRT, the Windows SDK, or OpenCV are allocation-free or globally bounded.

### 8.2 Memory ownership

- COM/WinRT resources are held through WinRT object wrappers and `winrt::com_ptr`.
- The staging ring owns its staging textures.
- The device manager owns the D3D device/context and WinRT projection.
- The capture-session component owns the capture item, frame pool, and session.
- The diagnostics object is shared with the FrameArrived callback so the callback does not refer to a destroyed coordinator object.
- The output `cv::Mat` is populated by `copyTo`, so it owns pixel storage independently of the mapped staging resource.

The copy into `RawFrame.image` is intentional: returning a view into a mapped staging texture would make the output frame's validity depend on the Map/Unmap and staging-slot reuse lifetime.

### 8.3 Threading

The capture frame pool is created with `CreateFreeThreaded`. The FrameArrived callback may therefore run independently of the caller's read loop. Its current work is deliberately small: it increments an atomic counter.

Diagnostics counters and timing values are atomic. The staging ring, device manager, and coordinator state are not generally protected by a mutex. The current implementation should therefore be treated as requiring serialized calls to the source lifecycle/read operations unless a higher-level contract explicitly guarantees otherwise. The callback is not permission for multiple callers to invoke `read()`, `open()`, and `close()` concurrently.

The exact synchronization and shutdown behavior must be verified by runtime tests when the full v3 build is available.

---

## 9. Power of 10 review considerations

The project guide in `Documents/01-Power-of-10.md` adapts the original C rules to C++ and explicitly distinguishes review evidence from a claim of formal compliance.

The following is a scope-aware summary for the current A-Direct source. It is not a certification or a complete semantic static-analysis result.

| Rule | Current design/evidence | Remaining qualification |
|---|---|---|
| 1 — Simple control flow | The inspected source uses structured control flow and RAII; no project-owned `goto`, `setjmp`, or `longjmp` was found in the lightweight scan. | Full call-graph recursion analysis has not been run. |
| 2 — Bounded loops | The staging ring scan is limited to 3 slots; timing peak updates are limited to 4 attempts; HRESULT formatting iterates over 8 digits. | Windows/WinRT calls and the overall capture lifecycle do not yet have proven maximum-blocking/cancellation bounds. |
| 3 — Dynamic memory | Staging slots are fixed in number and reused; the returned frame is copied into owned OpenCV storage. | WinRT object creation, shared diagnostics allocation, strings, and OpenCV allocation/resize may allocate. No allocation-free runtime claim is made. |
| 4 — Short, cohesive functions/files | Capture session, device ownership, readback, diagnostics, timing, and coordination are separated into cohesive components. | Function complexity and line length still require ongoing review; the guideline is not a mechanical file-per-function rule. |
| 5 — Assertions and recovery | The coordinator contains assertions for selected internal device/session invariants; runtime failures use explicit checks and diagnostics. | The original two-assertions-per-function average is not claimed. Assertions are not a substitute for runtime error handling. |
| 6 — Small scope/state | State is held by the component that owns it; local variables are generally scoped to their operation; shared callback diagnostics use atomics. | Concurrency and lifecycle ownership still need runtime verification. |
| 7 — Check results/validate inputs | Window/device/session, dimensions, texture format/layout, mapped data, row pitch, HRESULTs, and UTF-8 conversion results are checked in the inspected paths. | Full API-contract and failure-injection testing has not been completed. |
| 8 — Preprocessor simplicity | The code uses include guards via `#pragma once` and straightforward Windows guards. | Windows SDK and platform-specific declarations still require compilation in the integrated target. |
| 9 — Pointer/indirection | COM ownership is explicit; raw pointers are used at D3D/Windows API boundaries; no custom function-pointer dispatch is introduced in the inspected code. | A complete pointer-depth/callable analysis has not been run; platform and library APIs still define their own callback mechanisms. |
| 10 — Warnings/static analysis | CMake requests MSVC `/W4` and `/permissive-`; a dedicated OperationTiming header smoke compile has passed with `/W4 /WX /EHsc`. | The full A-Direct target has not been compiled, and no full static-analyzer run has been recorded. |

Do not describe A-Direct as Power-of-10 compliant based only on the current workflow. The guide requires actual build/test/static-analysis evidence and explicit assessment of the rules.

---

## 10. Current verification status

The following verification was available on the v3 branch at the time of this document:

**GitHub Actions run:** [47684846007](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/47684846007)  
**Tested commit:** `bf60c466f6e09a1805bb8454e6b378da945908db`  
**Workflow:** `.github/workflows/v3-direct-validation.yml`

Successful checks:

- Checkout of the v3 source.
- MSVC environment setup.
- Compilation of the `OperationTiming.h` smoke-test translation unit using C++20, `/EHsc`, `/W4`, and `/WX`.
- Lightweight lexical Power of 10 source checks.
- Detection and reporting of the missing full-build prerequisites.
- Creation and upload of the validation report artifact.

Not performed in that run:

- Full CMake configure of the v3 project.
- Compilation/linking of the complete `DirectCapture` target.
- Unit tests or integration tests for A-Direct.
- Live Windows Graphics Capture execution.
- GPU readback behavior tests on a real Windows desktop.
- Full static analysis.
- Performance, frame-loss, shutdown, and concurrency stress tests.

The workflow run is green because all checks that were eligible to run succeeded and the missing full-build prerequisites were reported as a blocker. The full A-Direct build step was skipped; the green result must not be interpreted as a successful full-module build.

### 10.1 Required evidence before calling the module fully validated

Once the v3 root build, InputSource parent build, and FrameCore target exist, validation should include:

1. Configure and compile the complete `DirectCapture` target with the supported Windows/MSVC toolchain and warnings treated appropriately.
2. Unit tests for readback slot selection, dimension changes, Map success/failure, pending GPU copies, and cleanup paths.
3. Integration tests for valid/invalid/destroyed window handles, unsupported capture environments, session open/close, and repeated open/close.
4. Runtime checks for BGRA output dimensions, owned image lifetime after Unmap, and behavior during window resizing.
5. Tests for the three-slot-full condition and recovery after a pending slot becomes readable.
6. Verification of callback lifetime and safe shutdown while capture events are being delivered.
7. Static analysis and review of all warnings.
8. Evidence for the lifecycle/cancellation contract if Direct is to be admitted to a bounded worker.

These are future validation requirements, not tests claimed to have passed.

---

## 11. Known limitations and integration questions

The following points should remain visible during future development:

1. **Full build integration is missing in v3.** The root CMake entry point, InputSource parent CMake file, and FrameCore target must be supplied before the module can be built as part of v3.
2. **The shared FrameCore contract is external.** A-Direct includes `FrameSource.h`, but that header is not stored inside this directory. The exact v3 contract and transitive OpenCV configuration must be checked when FrameCore is introduced.
3. **Bounded lifecycle is not qualified.** The current class does not override the shared `lifecycleContract()` API described by the existing FrameCore contract. No maximum-blocking evidence is currently recorded.
4. **Read is asynchronous.** A call can queue a frame and return false; callers must understand this behavior and must not treat every false result as a fatal error.
5. **Read-stage integers are implicit.** They are currently internal diagnostic values. A typed enum would be clearer if these stages become a stable external diagnostic contract.
6. **Thread-safety is limited.** Atomic diagnostics protect counters, not the entire source lifecycle or staging ring. Concurrent public lifecycle/read calls require a defined synchronization policy.
7. **Allocation behavior is not fully measured.** OpenCV copies and Windows/WinRT resource creation may allocate. Reuse is present for matching output matrices and staging textures, but no global no-allocation guarantee exists.
8. **Runtime behavior has not yet been validated.** The successful workflow currently covers a timing-header smoke compile and lightweight source checks, not a full build or live capture test.

---

## 12. Glossary

| Term | Meaning in A-Direct |
|---|---|
| `HWND` | Windows handle identifying the target application window. |
| Windows Graphics Capture | Windows API used to capture the selected window's content. |
| `GraphicsCaptureItem` | WinRT object representing the selected capture target. |
| Frame pool | Windows-managed queue/buffer pool containing captured frames. |
| `ID3D11Device` | Direct3D 11 device used to create GPU resources. |
| Immediate context | D3D11 context used to issue operations such as `CopyResource`, `Map`, and `Unmap`. |
| Staging texture | D3D11 texture configured for CPU read access. |
| Readback | Transfer of captured GPU pixels into CPU-readable memory. |
| Map / Unmap | D3D11 operations that expose and release CPU access to a resource. |
| `RowPitch` | Byte distance between the starts of consecutive mapped image rows; it may exceed width × bytes-per-pixel. |
| BGRA | Four-channel pixel layout used by the current capture frame pool. |
| `RawFrame` | Shared source-level frame container supplied by FrameCore. |
| `capturedAt` | Monotonic time recorded after the CPU image copy completes. |
| `mediaTimestamp` | Optional source/media timeline timestamp; currently absent for Direct. |

---

## 13. References

- Project Power of 10 guide: [`Documents/01-Power-of-10.md`](../../../Documents/01-Power-of-10.md)
- Microsoft Windows Graphics Capture documentation: https://learn.microsoft.com/windows/uwp/audio-video-camera/screen-capture
- Microsoft Direct3D 11 documentation: https://learn.microsoft.com/windows/win32/direct3d11/atoc-dx-graphics
- Microsoft DXGI documentation: https://learn.microsoft.com/windows/win32/direct3ddxgi/dx-graphics-dxgi
- OpenCV `cv::Mat` reference: https://docs.opencv.org/4.x/d3/d63/classcv_1_1Mat.html

---

**Document status:** Describes the source files currently present in A-Direct and the observed v3 validation state. It is an implementation reference, not a substitute for compiling, testing, or validating the module on a Windows system.
