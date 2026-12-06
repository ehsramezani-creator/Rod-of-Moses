# A-Recorded — Recorded Media Input Module

**Branch:** \`v3\`  
**Module path:** \`Modules/01-InputSource/A-Recorded/\`  
**Status:** Initial v3 implementation and source-level review; full build and runtime validation are pending.

## 1. Purpose

A-Recorded is the input-provider module responsible for decoding frames from a previously recorded media file.

Its responsibility is deliberately narrow:

- Open and release a recorded media resource.
- Decode the next video frame.
- Expose media metadata when the selected OpenCV backend reports it.
- Expose the media timeline position and zero-based decoded-frame position.
- Seek to a requested media time.
- Restrict decoding to a selected half-open media interval \`[start, end)\`.
- Return frames through the shared \`framecore::IFrameSource\` contract.

The module is a source provider. It does not decide how frames are normalized for algorithms, how algorithms execute, how a GUI is presented, or how worker processes are supervised.

## 2. Responsibility boundaries

### Owned by A-Recorded

- The \`RecordedFrameSource\` implementation.
- OpenCV \`VideoCapture\` ownership and calls for this source.
- Recorded-file metadata access.
- Media-time conversion and range checks.
- Source-specific open/read/seek/close behavior.
- Focused tests for the recorded source.

### Not owned by A-Recorded

| Concern | Responsible layer |
|---|---|
| Common frame and source contracts | Shared FrameCore |
| Frame normalization, dimensions and processing profiles | Adaptor |
| Worker process, named-pipe transport and source factory | InputSource integration / ProcessIsolation |
| Application startup and source-selection orchestration | Application composition |
| Video-player GUI and timeline controls | GUI / Application layer |
| Algorithm execution | Algorithms |
| Game interpretation and decisions | GameAgent |

The historical \`RecordedPlayerWindow\` is a GUI consumer of the recorded source, not part of this backend module. It is intentionally not copied into A-Recorded. The v3 application/GUI placement must be defined by the broader v3 architecture rather than hidden inside a source provider.

## 3. Directory and file structure

\`\`\`text
A-Recorded/
├── A-Recorded.md
├── CMakeLists.txt
├── include/
│   └── RecordedFrameSource.h
├── src/
│   └── RecordedFrameSource.cpp
└── tests/
    └── RecordedFrameSourceTests.cpp
\`\`\`

| File | Single cohesive responsibility |
|---|---|
| \`CMakeLists.txt\` | Defines the RecordedCapture library and its focused test target |
| \`include/RecordedFrameSource.h\` | Declares the public Recorded source API and its owned state |
| \`src/RecordedFrameSource.cpp\` | Implements the OpenCV-backed recorded-file source lifecycle |
| \`tests/RecordedFrameSourceTests.cpp\` | Exercises source metadata, frame ownership, seeking, range playback and lifecycle |
| \`A-Recorded.md\` | Explains the module's design, behavior, boundaries and verification status |

A file may contain multiple related functions. The implementation methods in \`RecordedFrameSource.cpp\` collectively implement one responsibility: the Recorded source provider. The code is not split into one file per function.

## 4. Public contract

\`RecordedFrameSource\` implements \`framecore::IFrameSource\`.

### Main operations

- \`open()\`: closes any prior capture, validates that a path was supplied, opens it with OpenCV, and initializes the default range from reported duration when available.
- \`read(RawFrame&)\`: clears stale output, checks the active range, decodes one frame, transfers the decoded \`cv::Mat\` into the output frame, and attaches media/arrival timestamps when available.
- \`isOpened()\`: reports the current OpenCV capture state.
- \`close()\`: releases the OpenCV capture and is safe to call repeatedly.
- \`descriptor()\`: describes the source as a recorded file using the OpenCV VideoCapture backend.
- \`lifecycleContract()\`: declares Seek as a required operation and does not claim that any operation has a proven bounded stop-to-return guarantee.

### Metadata accessors

- \`filePath()\`
- \`fps()\`
- \`width()\`
- \`height()\`
- \`durationSeconds()\`
- \`frameCount()\`
- \`positionMilliseconds()\`
- \`currentFrameNumber()\`

For metadata that OpenCV cannot report reliably, numeric accessors return zero. Zero therefore means either a legitimate zero position or unavailable/invalid metadata depending on the accessor; callers must not treat every zero as proof of a known value.

## 5. Internal state and ownership

The class owns:

- \`filePath_\`: the selected media path.
- \`capture_\`: the OpenCV \`cv::VideoCapture\` instance.
- \`rangeStartMilliseconds_\`: inclusive start of the selected interval.
- \`rangeEndMilliseconds_\`: exclusive end of the selected interval.

The source is synchronous and is not internally thread-safe. The application or worker must serialize calls to Open, Read, Seek, and Close and must keep the source alive until an in-flight call has returned.

### Frame ownership

The implementation transfers the decoded local \`cv::Mat\` into \`RawFrame::image\` using move assignment. It does not call \`clone()\` on every frame.

This removes the explicit extra full-frame clone from the module's hot path. It does **not** prove that OpenCV, its selected decoder, or later pipeline stages perform no allocations or copies. The returned \`cv::Mat\` owns/ref-counts its image storage and remains valid after the local variable is destroyed. The focused test retains a frame view across a subsequent read and compares it with a saved copy.

## 6. Open and initialization flow

1. \`open()\` first calls \`close()\` so a previous capture is not retained.
2. The selected range is reset.
3. An empty path is rejected.
4. OpenCV attempts to open the file.
5. The module checks \`isOpened()\`.
6. Duration is calculated only when frame count and FPS are finite and positive.
7. When duration is known, the default range becomes \`[0, duration)\`.
8. If OpenCV throws during opening or metadata setup, the source is closed and the operation returns failure.

The module does not pre-read a frame during Open. A successful Open means the selected backend accepted the media resource; it does not guarantee that every later frame can be decoded.

## 7. Frame-read flow

For each call to \`read()\`:

1. Release the caller's previous output image and clear its previous media timestamp.
2. Reject the operation if the capture is not open.
3. Query the backend's pre-read media position.
4. If the current position is known and has reached the exclusive range end, return false.
5. Ask OpenCV to decode one frame into a local \`cv::Mat\`.
6. Reject failed or empty decode output.
7. Query the backend-reported post-decode media position.
8. If that position is known and at/after the exclusive range end, discard the decoded frame.
9. Move the decoded image into \`RawFrame::image\`.
10. Attach a media timestamp only if the reported position is finite, nonnegative and safely representable in nanoseconds.
11. Record \`capturedAt\` using \`std::chrono::steady_clock\`.

A false return can mean EOF, range completion, a closed source, or a decode failure. The worker integration historically distinguishes Recorded EOF at its source-command boundary; the provider's bool interface itself does not encode those separate outcomes.

### Timestamp semantics

Two different clocks are deliberately kept separate:

- \`mediaTimestamp\`: a backend-reported position in the media timeline, converted to nanoseconds and marked \`MediaTimeline\`.
- \`capturedAt\`: a monotonic steady-clock timestamp for the successful decode/arrival operation.

The media timestamp is not guaranteed to be an exact container presentation timestamp (PTS). OpenCV backend behavior varies: some backends expose the decoded frame position after Read, while others may report a lagging or approximate position. A missing/invalid backend position produces no media timestamp; it is not fabricated as a valid zero timestamp.

## 8. Seeking

\`seekMilliseconds()\`:

1. Requires an open capture and a finite, nonnegative target.
2. Clamps the target to the reported duration when duration is known.
3. Requires a finite positive nominal frame rate to derive a frame index.
4. Calculates a frame index rounded upward so the selected frame is not intentionally earlier than the requested time.
5. Detects a likely exhausted decoder using the reported frame count/position.
6. If at EOF, reopens the file and seeks by frame index.
7. Otherwise tries \`CAP_PROP_POS_MSEC\`, then \`CAP_PROP_POS_FRAMES\`, then a reopen-and-frame-seek fallback.

A successful \`VideoCapture::set()\` is only the backend's acceptance signal. It is not proof that the next decoded frame has the exact requested timestamp. Codec, container, keyframe spacing, backend, and variable-frame-rate behavior can affect seek precision.

## 9. Range selection

\`setRangeMilliseconds(start, end)\` configures the half-open interval:

\`\`\`text
[startMilliseconds, endMilliseconds)
\`\`\`

Validation requires:

- An open capture.
- Finite start and end values.
- A nonnegative start.
- An end strictly greater than start.
- A known positive duration.
- Start before duration and end no later than duration.

The decoder is asked to seek to the new start before the stored range is updated. An invalid range or rejected seek does not commit the new range values. A backend may nevertheless have changed its internal decoder position while attempting a seek; callers should treat a failed seek as an unsuccessful operation, not as a guarantee that decoder position is unchanged.

The read path checks both the pre-read and post-read backend-reported positions. Because those values are backend-dependent, exact boundary behavior must be qualified against each supported backend and media type.

## 10. EOF, close and replay

- EOF does not necessarily make \`VideoCapture::isOpened()\` false. The source can remain open after its final frame.
- The provider returns false when no further frame is delivered.
- The worker layer can translate this false result into an explicit EndOfStream protocol response for Recorded sources.
- Seeking/reapplying a range after EOF may require reopening the decoder.
- \`close()\` releases the OpenCV capture; repeated close calls are allowed.
- The destructor calls \`close()\`.
- Reopening the same object is supported.

The source does not own playback pacing. A GUI timer or the parent capture pipeline decides when the next Read request is issued.

## 11. Historical integration with ProcessIsolation

The previous implementation on \`develop\` integrated Recorded through the shared worker architecture:

1. The parent supplies a versioned \`SourceConfiguration\` containing the UTF-8 media path and optional range boundaries.
2. The worker source factory creates \`recorded::RecordedFrameSource\`.
3. The worker opens the source and applies the configured range.
4. The worker reports source metadata.
5. For each Read request, the worker obtains a \`RawFrame\`, validates/normalizes supported pixel layout to BGR24, and encodes a bounded frame payload.
6. The frame descriptor carries sequence, source generation, display frame number, QPC arrival time and optional media timestamp.
7. Seek requests update the selected range and decoder position.
8. At EOF, the worker returns an EndOfStream message rather than treating ordinary file completion as a live-device disconnect.

These integration files are **not part of A-Recorded** and have not yet been ported into v3. They belong to the shared InputSource/ProcessIsolation integration boundary. The v3 module must not create its own worker, named-pipe protocol, or duplicate source factory.

The historical protocol was version 1.2. No protocol change is part of this module implementation.

## 12. CMake and dependencies

The module defines the static library target:

\`\`\`text
RecordedCapture
\`\`\`

Required dependencies:

- C++20
- Shared \`FrameCore\` target
- OpenCV 4 components \`core\` and \`videoio\`

The CMake file intentionally fails if \`FrameCore\` has not already been defined by the parent project. It does not fabricate a placeholder target or silently create a second copy of shared contracts.

When \`BUILD_TESTING\` is enabled, CMake registers:

\`\`\`text
RecordedFrameSourceUnitTests
\`\`\`

There is no standalone GUI executable in this module. GUI composition is outside the provider's responsibility.

## 13. Power of 10 review

This is a practical C++ review, not a formal certification or proof of compliance.

| Rule | Current assessment |
|---|---|
| 1 — Simple control flow | No project-owned goto, setjmp/longjmp or recursion is introduced. RAII owns OpenCV capture lifetime. |
| 2 — Bounded loops | The module has no explicit loops. OpenCV decoder internals and synchronous backend calls are outside the module's ability to bound. |
| 3 — Dynamic allocation | The explicit per-frame \`clone()\` was removed. OpenCV decode/storage and downstream conversions may still allocate; no allocation-free claim is made. |
| 4 — Short, cohesive functions | The source implementation is split into related lifecycle/metadata/seek/range methods. The source file retains one cohesive provider responsibility. |
| 5 — Assertions | No artificial assertions were added. External media/backend values are checked through normal validation paths. |
| 6 — Smallest scope | Local decode/metadata values are scoped to the operations that use them. |
| 7 — Return values and inputs | OpenCV open/read/set results and metadata bounds are checked. Backend property semantics remain a qualification concern. |
| 8 — Preprocessor | No project-specific preprocessor branching or complex macro system is introduced. |
| 9 — Pointers | No raw pointer ownership or function-pointer dispatch is introduced in the provider. OpenCV owns its internal resources. |
| 10 — Warnings and analysis | CMake enables strong compiler warnings. Actual MSVC build, warning review and static analysis have not yet run on v3. |

### Lifecycle qualification

The source intentionally does not advertise bounded lifecycle. OpenCV \`open()\`, \`read()\`, \`set()\`/Seek, and \`release()\` are synchronous backend calls whose maximum blocking and cancellation behavior have not been established for all supported media, codecs, storage devices, and OpenCV backends.

Worker-process termination is containment, not proof of cooperative cancellation inside an OpenCV call. A sampled maximum duration is not a contractual upper bound.

## 14. Tests

The focused test source creates a temporary eight-frame MJPEG AVI fixture and checks:

- Construction and source descriptor.
- Empty and nonexistent paths.
- Open, metadata, read and close.
- Zero-based frame numbering.
- Media timeline and monotonic arrival timestamps.
- Retained frame ownership across a later read.
- Seek to the beginning.
- Half-open range playback.
- Clearing stale image/timestamp output on a failed read.
- Rejection of an invalid range without replacing the stored range.
- Replay after EOF and reopen after close.
- Temporary fixture cleanup.

The test fixture depends on the OpenCV build exposing the MJPEG writer backend. A failure to create that fixture is a test-environment/dependency failure and must not be hidden.

## 15. Current v3 verification status

At the time this document was prepared:

- The source, header, CMake definition and focused test have been added to the v3 module.
- Source-level review has been performed.
- The v3 repository still has no root \`CMakeLists.txt\`.
- The v3 repository still has no \`Modules/01-InputSource/CMakeLists.txt\`.
- The v3 repository still has no v3 \`FrameCore\` target or shared \`FrameSource.h\` contract.
- Consequently, the complete RecordedCapture target cannot yet be configured/built from v3.
- No v3 Recorded unit test, integration test, hosted Actions run, static analysis, GUI test or real-media acceptance run is claimed.

The historical \`develop\` implementation and its owner-reported normal playback/seek/EOF/replay observations are reference material only. They are not validation evidence for the new v3 source files.

## 16. Work required before full acceptance

1. Establish the v3 shared FrameCore contract and parent CMake integration.
2. Configure and build RecordedCapture with the supported Windows/MSVC and OpenCV dependency set.
3. Run \`RecordedFrameSourceUnitTests\` in Debug and Release.
4. Validate representative MP4/AVI media, multiple codecs, variable-frame-rate media, long-GOP seeking, damaged/truncated files and slow storage.
5. Measure Open, Read, Seek and Close behavior separately.
6. Verify range boundaries against actual decoded media timestamps for each supported backend.
7. Integrate the module through the shared source factory and worker boundary without adding worker/protocol responsibilities to A-Recorded.
8. Perform real GUI playback, forward/backward seeking, EOF, replay and Stop/source-switch scenarios.
9. Keep the module Containment-only until backend-specific cancellation, teardown and stop-to-return evidence supports any stronger lifecycle claim.

**Current disposition:** A-Recorded has an initial v3 provider implementation and focused test definition. It is not yet build-validated, runtime-qualified, or Bounded-qualified.
