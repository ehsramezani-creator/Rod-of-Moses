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
- The interface is synchronous. A future Dispatcher owns fan-out, worker
  threads, per-connector target FPS, bounded queues, overflow policies,
  metrics, and failure isolation.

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

## Current scope

This commit adds only the connector contracts and their fake-connector tests.
It does not implement a Dispatcher, queues, scheduling, worker threads, or a
production algorithm connector.
