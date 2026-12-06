# B-Common

## Responsibility

B-Common coordinates the three independent input providers and owns the shared integration machinery required to turn provider output into the module's frame stream.

## Contents

- `ProcessIsolation/`: worker source factory, worker executable, protocol serialization, Windows named pipe, process supervision, and asynchronous worker controller.
- `src/RecordedWorkerSession.*`: parent-side worker session and validated frame reconstruction.
- `src/CapturePipeline.*`: Windows capture scheduling, source/session lifecycle, FrameCore standardization, and the optional Adaptor handoff.
- `src/AdaptorForwardingGate.h`: source-lock and frame-sequence forwarding state.
- `src/LifecycleTaskRunner.h`: asynchronous lifecycle-task execution.
- `tests/`: focused tests for B-Common utilities.
- `ProcessIsolation/tests/`: protocol, factory, worker, supervisor, session, and capture-pipeline tests.

## Dependency direction

B-Common may depend on B-FrameCore and the public interfaces of A-Direct, A-Recorded, and A-Webcam. The providers must not depend on B-Common. B-Common must not contain capture implementation details that belong to a provider.

The process-isolation targets are Windows-specific where they use Win32 process and named-pipe APIs. The source protocol and source factory are kept as separate targets.

## Adaptor boundary

CapturePipeline is built only on Windows and only when the containing project has already defined the `Adaptor` target. It owns the handoff call; it does not own Adaptor normalization or algorithm processing. The module does not import Adaptor implementation files into B-Common.

## Validation

Files were migrated from develop and CMake paths were adapted to the v3 module layout. Build and runtime validation remain pending on the v3 branch.
