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
- No test sources are stored in this runtime provider module; project-level tests are deferred to the repository test layer.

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

```text
A-Recorded/
├── A-Recorded.md
├── CMakeLists.txt
├── include/
│   └── RecordedFrameSource.h
└── src/
    └── RecordedFrameSource.cpp
```

| File | Single cohesive responsibility |
|---|---|
| `CMakeLists.txt` | Defines the reusable RecordedCapture library target |
| `include/RecordedFrameSource.h` | Declares the public Recorded source API and its owned state |
| `src/RecordedFrameSource.cpp` | Implements the OpenCV-backed recorded-file source lifecycle |
| `A-Recorded.md` | Explains the module's design, behavior, boundaries and verification status |

There is deliberately no module-local test executable or test directory. Development tests are not runtime files and must be maintained outside this provider module if/when a central test location is established.

A file may contain multiple related functions. The implementation methods in `RecordedFrameSource.cpp` collectively implement one responsibility: the Recorded source provider. The code is not split into one file per function.

## 4. Public contract

\`RecordedFrameSource\` implements \`framecore::IFrameSource\`.

### Main operations

- \`open()\`: closes any prior capture, validates that a path was supplied, opens it with OpenCV, and initializes the default range from reported duration when available.
- \`read(RawFrame&)\`: coordinates output reset, pre-read range enforcement, frame decoding, transfer of the decoded \`cv::Mat\` into the output frame, and timestamp attachment.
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

This removes the explicit extra full-frame clone from the module's hot path. It does **not** prove that OpenCV, its selected decoder, or later pipeline stages perform no allocations or copies. The returned \`cv::Mat\` owns/ref-counts its image storage and remains valid after the local variable is destroyed. This ownership behavior has not yet been verified by an executable v3 regression test because module-local tests were removed and no project-level test target exists yet.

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

For each call to `read()`:

1. Release the caller's previous output image and clear its previous media timestamp and arrival timestamp.
2. Reject the operation if the capture is not open.
3. Query the backend's pre-read media position. If the query throws or is unavailable, decoding may continue without a position-based boundary check.
4. When a range is active and the pre-read position is known, reject a position before the inclusive start or at/after the exclusive end.
5. Ask the exception-safe decode helper to obtain one frame in a local `cv::Mat`. A failed read, empty frame, or thrown exception returns false.
6. Query the backend-reported post-decode media position. Failure to query it does not invalidate an otherwise decoded frame.
7. Move the decoded image into `RawFrame::image`.
8. Attach a media timestamp only if the reported position is finite, nonnegative and safely representable in nanoseconds.
9. Record `capturedAt` using `std::chrono::steady_clock` only after a successful decode.

The implementation keeps `read()` as the orchestration operation. Output reset, exception-safe position queries, active-range evaluation, and exception-safe decoding are isolated in small internal helpers in the same source file. These helpers remain part of the Recorded provider responsibility; no additional directory or module boundary is introduced.

The range is checked against the position reported before decoding. The post-decode position is not used to reject the frame because some backends report the decoder cursor after the frame; using that value as the frame's position can incorrectly discard the final frame inside a half-open range.

If the backend cannot report a usable pre-read position, the provider cannot independently prove the range boundary for that read. Successful Seek acceptance is not proof of exact decoder positioning.

A false return can mean EOF, range completion, a closed source, or a decode failure. The worker integration historically distinguishes Recorded EOF at its source-command boundary; the provider's bool interface itself does not encode those separate outcomes.

### Timestamp semantics

Two different clocks are deliberately kept separate:

- `mediaTimestamp`: a backend-reported position in the media timeline, converted to nanoseconds and marked `MediaTimeline`. It is sampled after decoding and may be approximate or represent the decoder cursor rather than exact frame PTS.
- `capturedAt`: a monotonic steady-clock timestamp for the successful decode/arrival operation.

The media timestamp is not guaranteed to be an exact container presentation timestamp (PTS). OpenCV backend behavior varies. A missing/invalid backend position produces no media timestamp; it is not fabricated as a valid zero timestamp.

## 8. Seeking

`seekMilliseconds()`:

1. Requires an open capture and a finite, nonnegative target.
2. When a range is active, rejects targets before its inclusive start or at/after its exclusive end.
3. Clamps the target to the reported media duration when duration is known.
4. Requires a finite positive nominal frame rate to derive a frame index.
5. Calculates a frame index rounded upward so the selected frame is not intentionally earlier than the requested time.
6. Detects a likely exhausted decoder using the reported frame count/position.
7. If at EOF, reopens the file and seeks by frame index.
8. Otherwise tries `CAP_PROP_POS_MSEC`, then `CAP_PROP_POS_FRAMES`, then a reopen-and-frame-seek fallback.

The private `seekMillisecondsInternal()` performs the backend operation without applying the currently active range. It is used by `setRangeMilliseconds()` to seek to a proposed new start before committing the new interval.

A successful `VideoCapture::set()` is only the backend's acceptance signal. It is not proof that the next decoded frame has the exact requested timestamp. Codec, container, keyframe spacing, backend, and variable-frame-rate behavior can affect seek precision.

## 9. Range selection

`setRangeMilliseconds(start, end)` configures the half-open interval:

```text
[startMilliseconds, endMilliseconds)
```

Validation requires:

- An open capture.
- Finite start and end values.
- A nonnegative start.
- An end strictly greater than start.
- A known positive duration.
- Start before duration and end no later than duration.

The decoder is asked to seek to the proposed start before the stored range is updated. The active range is committed only after the backend accepts that seek. Public `seekMilliseconds()` subsequently rejects targets outside the active interval.

During reads, a known pre-read position outside the interval is rejected before decoding. If the backend does not report a usable position, exact range enforcement cannot be guaranteed by this provider. Backend-specific boundary behavior therefore remains a runtime qualification requirement.

A failed seek does not guarantee that the backend decoder position is unchanged. Callers must treat a failed operation as failure and must not infer that the previous decoder position was preserved.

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

```text
RecordedCapture
```

Required dependencies:

- C++20
- Shared `FrameCore` target, supplied by the future parent InputSource build
- OpenCV 4 components `core` and `videoio`, configured by the parent build

The CMake file intentionally fails if `FrameCore` has not already been defined. It does not fabricate a placeholder target or silently create a second copy of shared contracts.

The module CMake file does not create a standalone player or test executable. It expects the parent build to have configured OpenCV and to expose the OpenCV include directories through the appropriate public dependency target. The parent InputSource/FrameCore build integration is intentionally not being implemented at this stage.

There is no standalone GUI executable in this module. GUI composition is outside the provider's responsibility.

## 13. Power of 10 review

This is a source-level assessment against `Documents/01-Power-of-10.md`, not a formal certification or proof of compliance. The original rules were primarily written for C; the repository document defines the project's practical C++ interpretation.

| Rule | Assessment | Evidence and remaining gap |
|---|---|---|
| 1 — Simple control flow | Applicable — source-level pass | No project-owned `goto`, `setjmp`, `longjmp`, or recursive call path is present in the inspected provider. |
| 2 — Bounded loops | Applicable — no explicit loops; backend limitation | The provider source contains no explicit loop. OpenCV open/read/seek/release calls are synchronous library operations with no proven maximum blocking time. No bounded-lifecycle claim is made. |
| 3 — Dynamic allocation | Exception required | OpenCV decoding and `cv::Mat` storage may allocate during reads. `std::string` construction/copy/substr and returned metadata strings may also allocate. Their exact frequency, size bounds and failure behavior have not been established. Removing the explicit per-frame `clone()` does not make the path allocation-free. |
| 4 — Short, cohesive functions | Applicable — source-level improvement; metrics pending | `read()` now coordinates focused helpers for output reset, position queries, range evaluation and decoding. Related helpers remain in the same implementation file because they serve the single Recorded-provider responsibility. No automated function-length/complexity metric has been run, so a measured 60-line result is not claimed. |
| 5 — Assertions | Applicable — meaningful invariants checked; density target not claimed | `assertValidRangeState()` checks the private range invariant and is used at range-sensitive boundaries. `read()` also asserts the postcondition that a successful decode produced a non-empty image; the normal runtime check remains in place for Release builds. Assertions are side-effect-free and do not replace validation of external inputs. The original two-assertions-per-function average is not manufactured with tautologies; functions without another meaningful invariant are not given artificial assertions. |
| 6 — Smallest scope | Applicable — source-level pass | Temporary values are local to the operation that uses them. Persistent mutable state is limited to the file path, capture object and active range, owned by the source instance. |
| 7 — Return values and inputs | Applicable — strengthened source-level handling with interface limitation | Public numeric inputs are validated; OpenCV open/read/set results are checked; backend property values are checked before conversion; read exceptions are caught. `[[nodiscard]]` marks the concrete source's status, descriptor, lifecycle, metadata, position, seek and range results so callers using `RecordedFrameSource` directly are warned when they discard them. Calls through the shared base interface still depend on that interface's own annotations. The bool read API still conflates EOF, range completion and decode failure. |
| 8 — Preprocessor | Applicable — source-level pass | The module uses only `#pragma once` and ordinary includes; no project-specific macro or conditional-compilation logic is introduced. |
| 9 — Pointers and indirection | Applicable — source-level pass with interface dispatch | No raw pointer ownership or function-pointer dispatch is introduced. The class uses the required virtual `IFrameSource` interface and OpenCV value/RAII types. |
| 10 — Diagnostics and static analysis | Not verified | CMake enables `/W4 /permissive-` on MSVC and `-Wall -Wextra -Wpedantic` elsewhere. No v3 build, zero-warning result, static-analysis run or runtime test has been performed. |

The most important remaining limitations are dynamic allocation inside OpenCV, the ambiguous bool read result inherited from the shared interface, backend-dependent media-position semantics, and the absence of build/static-analysis evidence. The internal range invariant is now asserted; no claim is made that every function needs artificial assertions.

### Lifecycle qualification

The source intentionally does not advertise bounded lifecycle. OpenCV \`open()\`, \`read()\`, \`set()\`/Seek, and \`release()\` are synchronous backend calls whose maximum blocking and cancellation behavior have not been established for all supported media, codecs, storage devices, and OpenCV backends.

Worker-process termination is containment, not proof of cooperative cancellation inside an OpenCV call. A sampled maximum duration is not a contractual upper bound.

## 14. Tests and test-file placement

The module-local `tests/` directory and its standalone test executable have been removed as requested. No test source is currently stored inside A-Recorded, and the module CMake file does not register tests.

This does not mean the implementation has passed tests. A future project-level test location and test integration have not been established in v3. Until then, unit-test execution and regression coverage remain outstanding; the absence of tests must not be reported as a pass.

## 15. Current v3 verification status

At the time of this review:

- The source, public header and reusable library CMake definition exist in the v3 module.
- The module-local test directory and test executable are absent, as requested.
- The source has received a focused Power of 10 review and corrections for seek-range handling, stale output timestamps, decode exceptions, meaningful range-state assertions, focused frame-read helpers, and broader `[[nodiscard]]` result annotations.
- The v3 repository still has no root `CMakeLists.txt`.
- The v3 repository still has no `Modules/01-InputSource/CMakeLists.txt`.
- The v3 repository still has no v3 `FrameCore` target or shared `FrameSource.h` contract.
- Consequently, the complete `RecordedCapture` target cannot yet be configured or built from v3.
- No v3 unit test, integration test, hosted Actions run, static analysis, GUI test or real-media acceptance run is claimed.

The historical `develop` implementation and any previous observations are reference material only. They are not validation evidence for these v3 source files.

## 16. Work required before full acceptance

The following work is deliberately deferred where it depends on the shared InputSource architecture; this review does not implement FrameCore or the parent CMake structure.

1. Establish a project-level test location and restore focused Recorded regression coverage outside the runtime module.
2. Build the module when the shared FrameCore contract and parent CMake integration are introduced.
3. Run Debug and Release builds with zero warnings.
4. Run an applicable static analyzer and record its exact result.
5. Validate representative MP4/AVI media, multiple codecs, variable-frame-rate media, long-GOP seeking, damaged/truncated files and slow storage.
6. Verify range boundaries against actual decoded media timestamps for each supported backend.
7. Measure Open, Read, Seek and Close behavior separately; do not claim bounded lifecycle without backend-specific evidence.
8. Integrate the module through the shared source factory and worker boundary without adding worker/protocol responsibilities to A-Recorded.
9. Perform real playback, forward/backward seeking, EOF, replay and Stop/source-switch scenarios.

**Current disposition:** The source-level review corrections that can be made within A-Recorded are applied. The module remains unbuilt, untested and not runtime-qualified. Rule 3 still requires a documented exception until the decoder/allocation policy can be controlled or measured; Rule 7 needs a shared-contract decision to distinguish EOF, range completion and decode failure; Rule 10 remains unverified until the v3 build, tests and static analysis infrastructure exist.

## 17. Deferred completion plan — after all three input-source modules

The work below is intentionally **deferred**. It is to be resumed only after all three input-source provider modules — `A-Recorded`, `A-Webcam`, and `A-Direct` — have completed their module-level implementation and the shared architecture and infrastructure make the work possible.

This section records the remaining work so it can be completed systematically later. It is a plan, not evidence that these tasks have already been performed. No additional directories or files are required by this plan at this stage.

### 17.1 Finalize shared InputSource contracts

After all three providers are ready, review and finalize the shared contracts they depend on:

- `IFrameSource` and its lifecycle and operation semantics.
- `RawFrame`, `SourceDescriptor`, and media/arrival timestamp definitions.
- Error reporting, including distinct semantics where appropriate for EOF, range completion, unavailable source, and decode/read failure.
- Frame ownership, lifetime, copying and move semantics across provider and consumer boundaries.
- The division of responsibility between shared FrameCore, the three providers, and `B-Common`.

The contracts must allow each provider to remain independent. `B-Common` is for common orchestration/integration responsibilities belonging specifically to the InputSource module; contracts shared more broadly must be placed in the appropriate shared core layer. The final placement is an architecture decision to be made during this deferred review.

### 17.2 Complete shared build integration

Once the shared contracts and their ownership are settled:

- Establish the FrameCore target and its public headers in the architecture-approved location.
- Establish the parent `Modules/01-InputSource/CMakeLists.txt`.
- Integrate `A-Recorded`, `A-Webcam`, and `A-Direct` as child modules without duplicating shared targets.
- Verify OpenCV component discovery, include propagation, library linkage and compiler settings.
- Verify that each child target depends only on its declared contracts and required libraries.

Do not create placeholder targets merely to make a child module appear buildable. The parent must define real shared dependencies before adding the provider subdirectories.

### 17.3 Establish project-level Recorded tests

Keep tests outside the runtime provider directory, in the project-level test structure selected for v3. Add focused regression coverage for at least:

- Opening valid, missing, unsupported and damaged media files.
- Reading sequential frames and checking output image validity.
- EOF behavior and repeated reads after EOF.
- Seeking to valid, invalid, before-range, and end-exclusive positions.
- Setting, changing and rejecting invalid playback ranges.
- Timestamp presence, absence, units, clock domain and consistency.
- Frame number and metadata behavior when backend properties are unavailable.
- Decode failures and exceptions.
- Clearing stale image and timestamp output on every unsuccessful read.
- Frame storage ownership and lifetime after the local decode buffer is destroyed.
- Reopening, closing repeatedly, and recovery after EOF where supported.

Use deterministic generated fixtures where practical; do not make tests depend on an unavailable external media file or a particular codec unless the test explicitly qualifies that backend.

### 17.4 Complete the evidence-based Power of 10 review

Revisit all ten rules against the final shared contracts and implementation of all three providers. For A-Recorded, explicitly close or document these outstanding points:

- Rule 1: inspect call paths and verify the absence of recursion, not only the absence of explicit recursion syntax in one source file.
- Rule 2: assess blocking behavior and lifecycle limits of OpenCV backend calls; do not claim bounded execution without enforceable evidence.
- Rule 3: identify and measure or document allocations in OpenCV decoding, `cv::Mat`, and standard-library operations; record justified exceptions where allocation cannot be controlled.
- Rule 4: run function-length and complexity measurements and review any outliers while preserving cohesive file responsibilities.
- Rule 5: review meaningful invariants and assertions; do not add artificial assertions merely to meet a numeric density target.
- Rule 6: review variable and object scope.
- Rule 7: verify input validation, checked return values and the final shared error/EOF contract; ensure callers cannot silently discard important results.
- Rule 8: review preprocessor use and conditional compilation.
- Rule 9: review pointer use, ownership, lifetime and indirection.
- Rule 10: run the selected compiler warnings and static-analysis tools and retain their actual reports.

The result must distinguish verified rules, partial compliance, justified exceptions and items that remain unverified. Do not describe a source inspection as a formal proof or certification.

### 17.5 Build, test and automate with GitHub Actions

After parent build and test infrastructure exists:

- Configure and build Debug.
- Configure and build Release.
- Run the project-level test suite in both configurations.
- Run the selected static-analysis checks.
- Retain compiler, test and analyzer logs/reports as workflow artifacts or equivalent reviewable outputs.
- Verify the workflow run for the exact final commit and record its URL and result.

A successful smoke check is not a substitute for a full provider build and test run. Report skipped or blocked checks explicitly.

### 17.6 Perform real-media and integration qualification

When the shared InputSource integration is available:

- Exercise representative real media, codecs and backend configurations.
- Verify playback, pause/stop behavior as applicable, seeking in both directions, range boundaries, EOF and replay.
- Exercise damaged/truncated media and unavailable metadata.
- Check behavior with slow storage and long-running playback.
- Integrate through the shared InputSource composition/worker boundary without adding worker, GUI, or protocol responsibilities to A-Recorded.
- Verify source switching and lifecycle behavior alongside A-Webcam and A-Direct.
- Record the tested environment, media/backend coverage, observed limitations and exact results.

### 17.7 Completion criteria

A-Recorded's deferred work is complete only when:

1. Shared contracts and responsibility boundaries are documented and accepted.
2. The parent build configures and builds the three providers without placeholder dependencies.
3. Project-level Recorded regression tests exist and pass.
4. The Power of 10 assessment is updated with measurable evidence and explicit exceptions.
5. Debug/Release CI, tests and static analysis have completed successfully for the reviewed commit, with any limitations disclosed.
6. Real-media and cross-provider integration qualification has been performed and recorded.

Until these conditions can be evaluated, retain the current disposition: **source-level corrections applied; full build, tests, static analysis and runtime qualification pending**.
