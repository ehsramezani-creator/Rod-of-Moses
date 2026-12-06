# B-FrameCore

## Responsibility

B-FrameCore owns source-neutral frame contracts and shared frame operations used by A-Direct, A-Recorded, A-Webcam, and B-Common.

## Contents

- `include/FrameSource.h`: shared source identity, timestamp, raw-frame, lifecycle, and `IFrameSource` contracts.
- `include/StandardFrame.h`: owned standardized-frame representation.
- `include/FrameManager.h` and `src/FrameManager.cpp`: pixel-format conversion to 8-bit, three-channel BGR.
- `include/FramePipeline.h` and `src/FramePipeline.cpp`: bounded, thread-safe frame queue with an explicit oldest-frame drop policy.
- `tests/FrameCoreTests.cpp`: unit tests for frame contracts and operations.

## Processing boundary

FrameManager preserves the source's native width and height. It converts supported pixel formats to BGR but does not resize, crop, letterbox, or enforce an algorithm-specific resolution. Spatial normalization belongs to the downstream Adaptor.

FramePipeline is reusable shared infrastructure. Its presence does not imply that every capture route must use it; the Windows worker route currently transfers frames through the process protocol and parent session.

## Dependencies and direction

B-FrameCore depends on OpenCV core/imgproc and the C++ standard library. It must not depend on provider implementations, Qt UI, process isolation, Adaptor, or algorithms.

Dependency direction:

`A-Direct / A-Recorded / A-Webcam / B-Common → B-FrameCore`

B-FrameCore must not depend on its consumers.

## Validation status

The source and tests were migrated from develop. This migration commit does not itself establish that the module has been configured, built, or tested on the v3 branch.
