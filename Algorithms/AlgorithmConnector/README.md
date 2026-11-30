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
- The synchronous connector interface is consumed by `AlgorithmDispatcher`.
- `BoundedFrameQueue` provides a fixed-capacity ring buffer, the `Latest`,
  `FIFO`, and `FixedInterval` full-queue behavior, and stop-token-aware waiting.
- `AlgorithmDispatcher` currently provides multi-connector fan-out, one
  independent `std::jthread` worker and bounded queue per connector,
  per-connector target-FPS admission, result callbacks, basic counters, and
  exception isolation. FixedInterval eligibility is evaluated at dispatch time;
  missed intervals are skipped rather than caught up.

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

This is a child module of the top-level `Algorithms/` subsystem and is built
through the parent `InputSource/CMakeLists.txt` project. The parent project
creates the FrameCore and Adaptor targets required by this module before
adding Algorithms. Configure/build/test using the repository's InputSource
build instructions; do not configure this directory as a standalone project.

The Adaptor public headers are referenced through
`../../Adaptor/include` relative to this module directory.

## Current implementation scope

Implemented:
- Stable synchronous connector contracts and fake-connector contract tests.
- A preallocated, fixed-capacity `BoundedFrameQueue` (default capacity: three).
- `Latest` replacement and `FIFO` / `FixedInterval` reject-on-full behavior.
- `AlgorithmDispatcher::addConnector()`, start/stop lifecycle, and fan-out.
- One independent `std::jthread` worker and bounded queue per connector.
- Per-connector target-FPS admission using `steady_clock`; no catch-up bursts.
- Per-connector counters for submissions, enqueue, replacement, rejection,
  processing, failures, and exceptions.
- Worker exception isolation and result-handler exception isolation.
- Unit tests for fan-out, worker lifecycle, and connector fault isolation.

Not implemented yet:
- Dynamic connector removal/replacement while the dispatcher is running.
- Queue-depth/high-water, queue-wait, processing-latency, and measured-FPS metrics.
- Cooperative cancellation inside a connector's synchronous `process()` call.
- A production algorithm connector and end-to-end integration with AdaptorProcessor.

The dispatcher is an initial implementation, not yet a production-complete
runtime. Its build and tests must be run in the user's Windows environment
before considering it verified.

The queue is a standalone building block; it must not be mistaken for a
complete AlgorithmDispatcher.
