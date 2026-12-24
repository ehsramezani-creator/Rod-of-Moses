> **Historical design note:** The material below records the original proposal and migration plan, not the final V1 schema. It contains requirements that differ from the implemented contract (notably the proposed omission of source metadata). For current field names, validation rules, and runtime behavior, the authoritative sources are `contracts/s01-to-s02/`, `stages/s01-inputsource/b-sourcecoordinator/contract-publisher/`, `stages/s02-adaptor/a-adaptor/src/S01ToS02ContractConsumer.cpp`, and `app/runtime-bridge/`. Do not treat the proposal tables or acceptance checklist below as a specification of the shipped V1 API. The source-metadata design question is tracked in [the S01 stage record](../stages/s01-inputsource.md#11-open-questions-and-decisions).

> **Status update (2026-12-24):** This document began as a contract proposal and migration plan. The S01→S02 contract is now implemented and connected to the runtime. The proposal text below is retained as design history; where it conflicts with the actual public types, implementation and tests under `contracts/s01-to-s02/`, `stages/s01-inputsource/`, `stages/s02-adaptor/`, and `app/runtime-bridge/` are authoritative. Do not treat the former acceptance checklist as still outstanding. This source review did not freshly execute CI or CTest.

# S01→S02 Acquired Frame Handoff — Contract Proposal V1

- **Status:** Proposed runtime design. A standalone C++ contract type, validator, CMake target, and contract tests now exist under `contracts/s01-to-s02/`; they are not yet connected to the live S01→S02 data path, and the proposal is not accepted as the production runtime contract.
- **Direction:** s01-inputsource → s02-adaptor only.
- **Prepared against:** `v3.1`, source baseline `869e744b2c2a7791d51027929286bcc237733e32`.
- **Purpose:** Replace S01's direct calls to Adaptor implementation with a source-neutral acquired-frame/session handoff.

## 1. Boundary rule

S01 owns acquisition and source lifecycle. It publishes acquired image data and the minimum metadata required to identify ordering and session boundaries. S02 owns profile validation, spatial/pixel normalization, temporal selection, and preparation for S03.

S01 must not know or include `AdaptorProcessor`, `ProcessingProfile`, `AlgorithmInputSpec`, `NormalizedFrame`, `InputFrameInfo`, or S02 temporal statistics. S02 must not require S01 capture implementation classes or device/backend internals.

The application composition layer may connect the producer and consumer. It must not move either Stage's implementation into the other Stage.

## 2. Historical proposed event model

The handoff is an ordered stream of versioned events:

| Event | Required information | Meaning |
|---|---|---|
| `SessionStartedV1` | `contractVersion=1`, opaque `sessionId`, `generation` | A new acquisition session is ready to publish frames. |
| `FrameAcquiredV1` | `contractVersion=1`, `sessionId`, `generation`, `sequence`, image, `capturedAt`, optional `mediaTimestamp` | One valid acquired frame is delivered to S02. |
| `SessionEndedV1` | `contractVersion=1`, `sessionId`, `generation`, end reason, optional diagnostic | No more frames will be published for this session; S02 must invalidate pending temporal input for it. |

The event stream is strictly ordered for each session. A frame cannot precede its matching start event or follow its end event. A new session receives a new opaque ID and a strictly newer generation within the lifetime of the producer process. Frame sequence starts at 1 and increases monotonically within that session. Sequence is not a physical media frame number; media position is carried separately.

## 3. Historical proposed frame payload

V1 deliberately uses the standardized image already produced by S01's FrameManager:

- Pixel storage: non-empty OpenCV `cv::Mat`, exactly `CV_8UC3` (8-bit, three-channel BGR).
- Dimensions: positive width and height; no fixed resolution is imposed by this boundary.
- Row stride: the consumer reads the actual `cv::Mat::step`; it must not assume tightly packed rows.
- Capture time: `std::chrono::steady_clock::time_point`, representing the monotonic time at which the source frame was acquired/read. It is not wall-clock time and must not be persisted as a calendar timestamp.
- Optional media time: nanoseconds on the source media timeline, with an explicit clock-domain tag. It must never be substituted for `capturedAt`.
- Identity: opaque `sessionId` and `generation`; no source label, source kind, physical device ID, backend ID, connection kind, file path, HWND, process ID, or source-specific descriptor is part of the S02 handoff.

V1 fixes BGR8 to keep the boundary small and match the current FrameManager output. Supporting other input layouts requires a deliberate contract revision rather than silently changing the meaning of V1.

## 4. Historical ownership and mutation proposal

The producer must deliver pixel storage whose lifetime is independent of the capture worker's temporary buffers. If the preview/UI retains its own copy, that copy must not alias storage that the consumer may mutate.

The handoff value owns its image storage for as long as the consumer retains the event/frame. The consumer must treat the acquired image as read-only. Any operation that mutates pixels must first create an owned working copy. A future implementation may strengthen this convention with an immutable byte-buffer abstraction; the current OpenCV type does not mechanically enforce deep pixel immutability through `const cv::Mat`.

The contract must not rely on borrowed pointers into worker-process or capture-backend memory.

## 5. Historical lifecycle and failure proposal

- `SessionStartedV1` is published only after S01 has accepted and opened the source session.
- `SessionEndedV1` is published for normal end-of-stream, user stop, source loss, or failed/aborted session retirement. The reason is a stable enum; free-form text is diagnostic only.
- After `SessionEndedV1`, S02 must reject late frames for that generation and clear pending temporal frames associated with that session.
- A failed session must not be represented as a valid empty frame.
- A new session supersedes the old one only after S01 has established the new session according to its own lifecycle rules.
- S02 processing/configuration errors are not sent backward as Stage data. The application composition layer may report them in S02's UI/logging, but S01's acquisition contract remains independent of Adaptor internals.

## 6. Historical backpressure and ordering proposal

The event producer must preserve sequence order. The application composition layer is responsible for connecting the producer to S02 and choosing a bounded delivery policy. It must not create an unbounded queue.

If a frame is dropped before S02 accepts it, the sequence gap remains visible; the sequence must not be renumbered to conceal the drop. S02 may apply its configured temporal selection policy after accepting the handoff. Session start/end events must never be dropped behind frame traffic.

The first implementation should retain the current practical behavior of one outstanding capture/read and bounded presentation acknowledgement. Any change to that scheduling behavior requires dedicated tests and must not be bundled into the contract extraction.

## 7. Original proposed contract validation checklist

The first contract test suite must cover:

1. Supported contract version and rejection of unknown versions.
2. Valid BGR8 image, dimensions, and row-stride handling.
3. Rejection of empty images and non-`CV_8UC3` payloads.
4. Session start → ordered frames → session end.
5. Monotonic generation and per-session sequence rules.
6. Rejection of stale-generation and post-end frames.
7. Separation of steady-clock capture time from optional media time.
8. Image ownership after the producer releases its original frame.
9. Explicit handling of sequence gaps without silent renumbering.
10. No source-specific acquisition fields in the public handoff type.

## 8. Historical composition and migration plan

The target migration is:

`S01 CapturePipeline / source modules → AcquiredFrameV1 events → root application composition → S02 AdaptorProcessor → NormalizedFrame → S03 AlgorithmConnector`

The application root owns the bridge and may translate UI actions into local application orchestration. It must not become a hidden data store shared by stages. The stage data path remains strictly forward and adjacent.

During migration:
- Keep the current user-visible source selection and Adaptor activation behavior.
- Keep source-selection locking local to S01's own UI/source policy; do not make S01 query Adaptor internals.
- Move the Adaptor window into root-level presentation composition while keeping its implementation owned by S02.
- Remove both the Windows `CapturePipeline`→`AdaptorProcessor` path and the non-Windows S01 GUI→`AdaptorProcessor` path; use one root-owned bridge.
- Preserve capture-worker lifecycle, read scheduling, frame acknowledgement, playback, seek, and source retirement behavior.
- Do not restore or register R26 as part of this migration.

## 9. Acceptance criteria

This proposal becomes an implemented contract only when all of the following are true:

- A canonical public contract type and contract tests exist.
- S01 builds without S02 include paths, target links, or S02-specific event fields.
- S01 does not construct S02 widgets or call S02 processing methods.
- The root application is the only composition layer that connects S01 output to S02 input.
- Windows and non-Windows use the same handoff semantics.
- S01, S02, S03 isolated builds/tests and full Debug/Release CI pass.
- A source-level audit confirms there is no S01→S02 implementation leakage or reverse S02→S01 data path.

Until these criteria pass, this document remains a proposal and the current runtime coupling must be treated as unresolved.
