# 01-InputSource

## Module responsibility

01-InputSource acquires image frames from independent providers and delivers source-neutral frames to the downstream Adaptor boundary. It does not own spatial normalization, processing profiles, algorithm execution, or algorithm-specific contracts.

## Internal modules

- `A-Direct`: Windows window capture and Direct-specific device, capture-session, readback, and diagnostics components.
- `A-Recorded`: recorded-media decoding, seeking, and media-range handling.
- `A-Webcam`: camera discovery and webcam capture, including the Windows Media Foundation implementation.
- `B-FrameCore`: provider-independent source/frame contracts, frame standardization, and bounded frame queue.
- `B-Common`: provider composition, source factory, worker process/IPC, session orchestration, lifecycle coordination, and the optional Adaptor forwarding pipeline.
- `Application/`: application entry point. It is composed only when the containing project supplies the Adaptor and AlgorithmManagementUi targets.

The three A-* providers are peers. They must not depend on one another. Each provider depends on B-FrameCore. B-Common coordinates providers through their public contracts and must not absorb provider-specific capture implementations.

## Frame flow

### Windows worker route

`Application → B-Common/CapturePipeline → B-Common/ProcessIsolation → InputSourceWorker → A-Direct | A-Recorded | A-Webcam → worker frame protocol → Windows named pipe → parent worker session → B-FrameCore/FrameManager → StandardFrame → Adaptor`

The worker process chooses a provider through `CaptureWorkerSourceFactory`. The worker serializes frame metadata and BGR24 pixel data. The parent validates the descriptor and payload, reconstructs a `RawFrame`, and FrameManager converts supported pixel formats into owned BGR8 data while preserving native dimensions. When the external Adaptor target is present, CapturePipeline submits the resulting frame through `AdaptorProcessor::submitFrame`.

### Other platforms

The Windows worker, named-pipe, and process-supervision targets are Windows-only. The provider libraries and source-neutral FrameCore remain separately buildable on supported non-Windows configurations. The Windows application handoff is not claimed to be available on those platforms.

## Build composition

`CMakeLists.txt` defines FrameCore first, then adds the three providers, then B-Common. The module discovers Qt Core, OpenCV core/imgproc/videoio, and Threads. The UI application is conditional on the containing project providing both `Adaptor` and `AlgorithmManagementUi`; this keeps those modules outside 01-InputSource.

The v3 repository currently has no root CMake project. This module CMake file is the module-level composition point and does not create a repository root build.

## Migration and validation notes

The shared FrameCore implementation, process-isolation implementation, worker/session orchestration, and related tests were migrated from develop. Existing v3 A-* provider implementations were retained rather than overwritten by older provider implementations from develop. The existing v3 `FrameSource.h` was retained because its blob is identical to develop.

No build, CTest run, live capture, or Adaptor integration test is claimed by this migration alone. Those checks must run in a Windows/MSVC environment with the v3 dependency graph and the external Adaptor/AlgorithmManagementUi targets available.
