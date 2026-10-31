# Algorithm Connector

This module defines the stable boundary between normalized video frames and
individual image-processing algorithms.

## Responsibility

- Accept frames through the shared `adaptor::NormalizedFrame` contract.
- Expose algorithm identity and declared input capabilities.
- Define a common lifecycle and per-frame processing interface.
- Return algorithm-neutral result metadata and status.

## Architecture boundaries

- This module depends on Adaptor's public normalized-frame contract.
- Adaptor does not depend on this module.
- This module does not depend on Direct, Recorded, Webcam, or capture-source
  implementations.
- Algorithm-specific libraries and result payloads remain behind concrete
  connector implementations.
- The interface is synchronous. The Dispatcher will own fan-out, worker
  threads, per-connector target FPS, queue scheduling, metrics, and failure
  isolation.
- `BoundedFrameQueue` is the first implemented Dispatcher building block. It
  provides a fixed-capacity ring buffer, independent queue instances, the
  `Latest`, `FIFO`, and `FixedInterval` overflow behavior, and stop-token-aware
  waiting. It does not create workers or implement FPS scheduling.

## Frame ownership

`AlgorithmInput` carries a `std::shared_ptr<const
adaptor::NormalizedFrame>`. The shared frame is read-only by contract and its
lifetime is retained while consumers hold the shared pointer. Connectors must
not mutate the frame or its underlying image storage.

The const-qualified shared pointer establishes the API-level read-only
contract. Since OpenCV's `cv::Mat` exposes mutable storage through low-level
pointers, implementations must preserve the no-mutation rule; stronger
read-only pixel storage can be introduced if required by a future API review.

## Build and test

Run CMake from this directory:

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

OpenCV core must be discoverable by CMake. The Adaptor public headers are
referenced through the sibling `../Adaptor/include` directory.

## Current implementation scope

Implemented:
- Stable synchronous connector contracts.
- Fake-connector contract tests.
- A preallocated, fixed-capacity `BoundedFrameQueue` with a default capacity
  of three frames.
- `Latest` replacement and `FIFO` / `FixedInterval` reject-on-full behavior.
- Queue close/wakeup behavior and deterministic unit tests.

Not implemented yet:
- Algorithm registration and removal.
- Dispatcher fan-out.
- Per-connector worker threads and lifecycle orchestration.
- Target-FPS / FixedInterval scheduling.
- Per-connector metrics and fault isolation at the worker boundary.
- A production algorithm connector.

The queue is a standalone building block; it must not be mistaken for a
complete AlgorithmDispatcher.
