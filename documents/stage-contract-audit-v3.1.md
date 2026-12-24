> **Historical audit — superseded for current runtime status.** This report describes the source state revalidated at commit `bc184f27c0a8546cf45154cadebff7a17ed840cf` on 2026-12-10. It must not be used as a description of the current v3.1 runtime. Subsequent commits connected the S01→S02 contract through the root-owned Application Runtime Bridge, removed S01's direct S02 implementation/UI dependencies, and added the versioned S02→S03 `FrameV1` publisher/consumer path. TemplateMatching was also added to S03. The findings below are retained as historical audit evidence, not current open defects. For the later transfer acceptance evidence, see [TEMP-TRANSFER-COMPLETION-PLAN.md](../doc/TEMP-TRANSFER-COMPLETION-PLAN.md). The current S02→S03 implementation still warrants its own contract/code review; this notice does not claim that every design recommendation in this historical audit has been fulfilled.

# Stage Boundary Contract Audit — v3.1

- **Audited branch:** `v3.1`
- **Audited source baseline:** `869e744b2c2a7791d51027929286bcc237733e32`
- **Revalidated current branch:** `v3.1` at `bc184f27c0a8546cf45154cadebff7a17ed840cf`
- **Audit date:** 2026-12-10
- **Scope:** Implemented source and build composition for S01→S02, S02→S03, and S03→S04.
- **Method:** Source inspection of public headers, implementation call sites, stage CMake files, and stage documentation. This is a static architecture review, not a runtime integration test.
- **Code changes:** None in this audit.

## 1. Executive finding

The CMake boundary audit reports zero non-adjacent Stage dependency edges. That result is useful but insufficient to establish contract isolation.

The current implementation has a more important issue: **S01 directly owns and invokes S02 processing and presentation types instead of publishing an acquired-frame handoff and allowing the application composition layer to connect the two stages.** The current code compiles and its tests pass, but the stage boundary is not yet a replaceable, explicit contract.

The S02→S03 boundary has a real data type (`adaptor::NormalizedFrame`) and connector input wrapper, but the frame contract is not independently versioned and carries S01 source-descriptor metadata into S03. The S03→S04 direction has a generic typed-output foundation, but no implemented S04 consumer or complete stage handoff is established by the inspected sources.

## 2. S01→S02 — acquired-frame handoff

### Observed implementation

- `stages/s01-inputsource/b-sourcecoordinator/src/CapturePipeline.h` includes `Adaptor/AdaptorProcessor.h`, `Adaptor/InputFrameInfo.h`, and `Adaptor/TemporalController.h`. Its `Event` contains S02 presentation/statistics types, and the class owns an `adaptor::AdaptorProcessor`.
- `CapturePipeline::initialize()` in `CapturePipeline.cpp` constructs an S02 `ProcessingProfile` and `AlgorithmInputSpec` and configures the Adaptor itself.
- `CapturePipeline::processFrame()` submits acquired frames to `AdaptorProcessor::submitFrame()`, pulls `NormalizedFrame` objects with `tryGetNext()`, and publishes S02 status/statistics inside an S01 event.
- `CapturePipeline::setAdaptorActive()`, `submitLatestFrameToAdaptor()`, and `resetAdaptor()` directly control S02 processing and its temporal state.
- The S01 CMake file adds the S02 directory and links `CapturePipeline` to `Adaptor`; `InputSourceUi` also links `Adaptor` and `AdaptorUi`.
- `gui/s01-inputsource/b-sourcecoordinator/main.cpp` includes and constructs `adaptor::AdaptorWindow`. It also contains a second, non-Windows path that directly owns and calls `AdaptorProcessor`.

### Assessment

This is adjacent-stage coupling, not a non-adjacent edge, but it is not a clean handoff. S01 knows S02 implementation classes, configuration types, output types, temporal statistics, and UI. The Windows capture pipeline and non-Windows GUI also implement separate Adaptor forwarding paths.

S01 should publish only acquired-frame/session information. It must not configure, run, reset, inspect, or display S02 internals. The source-stage contract must not contain Adaptor profiles, normalized frames, or Adaptor statistics.

### Required target design

1. Define a small, versioned S01→S02 boundary contract for acquired frames and source-session lifecycle events.
2. Keep the payload source-neutral: image pixels/layout, per-session sequence, capture and optional media timestamps with explicit clock domains, opaque session identity/generation, validity, and well-defined ownership. Do not expose source backend, device identity, or source-kind details unless a concrete S02 requirement is justified.
3. Have S01 publish the contract through a narrow callback/interface. S01 must not include or link to `AdaptorProcessor`, `AdaptorUi`, or S02 implementation headers.
4. Let the root application composition layer connect S01's output to S02's public input API and own the forwarding/session orchestration.
5. Move S02 presentation composition out of the S01 UI. The root application should assemble the S01 and S02 views; S01 should not construct an S02 widget.
6. Keep the existing source-selection lock behavior as S01-local UI/source policy. Do not make it depend on S02 internal state or send reverse stage data. The application may coordinate user actions, but the stage information path remains forward-only.
7. Replace the duplicated Windows/non-Windows Adaptor integration paths with one application-level handoff path.

## 3. S02→S03 — normalized algorithm input

### Observed implementation

- `stages/s02-adaptor/a-adaptor/include/Adaptor/NormalizedFrame.h` defines a useful normalized image payload: image, pixel format, color space, timestamps, sequence, and optional coordinate transform.
- `stages/s03-algorithmintegration/a-algorithmconnector/include/AlgorithmConnector/AlgorithmInput.h` wraps a shared pointer to a const `NormalizedFrame`, delivery time, generation, and configuration epoch.
- S03's `AlgorithmDescriptor.h` uses S02 pixel-format and color-space enums to describe algorithm capabilities.
- `NormalizedFrame` also embeds `framecore::SourceDescriptor` and a source name. That descriptor contains S01-oriented fields such as source kind, connection kind, backend ID, physical/source ID, source generation, and source-session ID.
- The normalized-frame type has validation, but no explicit top-level contract/schema version. The coordinate transform itself has a V1 type.
- The S03 connector target includes S02 headers and links FrameCore. The current connector input therefore depends on both the S02 normalized-frame type and FrameCore's source metadata.

### Assessment

The image-preparation contract is a good starting point, but S03 receives source-acquisition details that belong to S01 and should not be needed to consume normalized algorithm input. Passing the full source descriptor through S02 preserves knowledge of the original source instead of presenting a fully source-neutral algorithm input.

The const shared pointer expresses an intended read-only convention, but `cv::Mat` storage is not deeply immutable merely because the containing frame is const. The contract needs an explicit ownership/mutation guarantee or an immutable pixel-buffer abstraction.

### Required target design

1. Publish an explicitly versioned S02→S03 normalized-input contract.
2. Keep only algorithm-relevant, source-neutral metadata: normalized dimensions/layout, pixel/color-space identifiers, sequence, opaque stream generation, capture/normalization/delivery timing semantics, profile/configuration epoch, validity, and coordinate mapping where applicable.
3. Replace the embedded `SourceDescriptor` with an opaque stream/session token or another S02-owned neutral identifier. Do not expose device/backend/source-kind fields to S03.
4. Specify pixel-buffer lifetime, deep-copy/shared-ownership behavior, stride/contiguity, and whether mutation is prohibited or mechanically prevented.
5. Define compatibility rules for new pixel formats, color spaces, coordinate-transform versions, and normalized-frame schema versions.
6. Keep algorithm capability declarations expressed against the published S02 input contract, not unstable implementation details.

## 4. S03→S04 — algorithm output handoff

### Observed implementation

- `AlgorithmExecution` contains common `AlgorithmResult` metadata and an optional `shared_ptr<const IAlgorithmOutput>`.
- `IAlgorithmOutput` requires a stable `typeId()` and `schemaVersion()`.
- Template Matching output types demonstrate typed payloads, including a V2 payload with explicit coordinate-space and transform metadata.
- The stage documentation identifies S04 as the next stage, but the inspected repository state does not establish a concrete S04 consumer or a complete S03→S04 handoff.

### Assessment

The typed-output base is a useful extension point and is more explicit than an untyped result map. It is not, by itself, proof that the S03→S04 boundary is complete. A receiving-side contract, supported output schemas, sequence/session correlation, validity/error semantics, and ownership guarantees still need to be documented and tested when S04 is implemented.

### Required target design

1. Keep common execution status separate from typed algorithm payloads.
2. Require each payload to identify its stable type and schema version.
3. Include the input sequence and opaque stream generation in every output so S04 can correlate observations without learning source internals.
4. Define coordinate spaces, units, confidence/uncertainty semantics, timestamps, and payload lifetime per output schema.
5. Add S04 consumer contract tests when S04 implementation begins. Do not create a speculative S04 implementation in this audit.

## 5. Cross-cutting findings

| ID | Finding | Severity | Required response |
|---|---|---|---|
| C-01 | S01 directly constructs/configures/runs/resets S02 processing | Critical | Extract S01→S02 handoff; root composes stages |
| C-02 | S01 UI constructs S02 UI and exposes S02 statistics | High | Move cross-stage UI composition to root |
| C-03 | Windows and non-Windows have separate Adaptor integration paths | High | Consolidate on one handoff path |
| C-04 | S02→S03 payload exposes S01 source descriptor metadata | High | Replace with S02-owned neutral stream metadata |
| C-05 | Normalized-frame top-level schema version and pixel immutability guarantees are absent/implicit | Medium | Version and specify payload ownership/layout |
| C-06 | S03→S04 generic output exists, but receiving contract/consumer is not established | Deferred | Define when S04 work starts |

## 6. Recommended implementation order

1. **S01→S02 contract first:** define the acquired-frame/session contract and its contract tests without changing runtime behavior.
2. **Remove S01's S02 implementation dependency:** make S01 publish frames only; move forwarding, Adaptor configuration, temporal handling, and normalized-frame delivery to the root composition layer.
3. **Move S02 UI composition to root:** retain S02 widget ownership in S02, but instantiate and arrange it from the application composition layer.
4. **Unify platform paths:** eliminate the duplicate Adaptor pipeline currently present in the Windows capture pipeline and non-Windows S01 GUI.
5. **S02→S03 contract hardening:** remove source-descriptor leakage, add schema/version and memory semantics, and test compatibility.
6. **S03→S04 contract preparation:** document the generic output envelope now; implement receiver-specific schemas/tests only when S04 begins.

Each step should be a small checkpoint on `v3.1`, followed by the applicable GitHub Actions build, unit, stage-isolation, and boundary checks. Do not modify `master` or `develop`. Keep R26 parked as previously agreed.

## 7. Verification boundary

The successful Windows Debug/Release and Stage Isolation workflows on commit `869e744b2c2a7791d51027929286bcc237733e32` establish that the current code builds and its registered tests pass in CI. They do not establish that these stage handoffs are architecturally independent or that the S01→S02 and S02→S03 contracts are complete.

The Stage Boundary Dependency Audit is a CMake dependency scan. A zero count of non-adjacent CMake edges must not be interpreted as proof that concrete implementation coupling, data leakage, reverse control paths, or ownership violations are absent.


## 8. Revalidation after the standalone S01→S02 contract (2026-12-10)

The source and build files were rechecked on `v3.1` at commit `5a9337669189208ce4847a54293a822543803ad8`. The findings below remain open:

- The standalone contract now exists at `contracts/s01-to-s02/`, with a validator, CMake target, and contract tests. Its isolated test passed in Stage Isolation run `48467703871` on commit `ba8c7b4d12ae1521de6a17770e593b030b6ee517`.
- The new contract is not yet used by `CapturePipeline` or the root application. S01 still includes and owns `adaptor::AdaptorProcessor`; its event still exposes Adaptor types; S01 CMake still adds S02 and links `CapturePipeline`/ `InputSourceUi` to `Adaptor` and `AdaptorUi`.
- The S01 GUI still constructs the Adaptor window. The root entry point creates the S01 main window and Algorithm Management window, but does not yet own a single S01→S02 frame bridge.
- `adaptor::NormalizedFrame` still embeds `framecore::SourceDescriptor` and `sourceName`; the top-level normalized-frame schema remains unversioned. `shared_ptr<const NormalizedFrame>` is a read-only convention, not a mechanical guarantee that the underlying `cv::Mat` storage cannot be mutated.
- The enhanced boundary scanner now reports adjacent and non-adjacent CMake/include edges and explicitly counts S01→S02 implementation-coupling edges. On run `48470963871` (commit `bc184f27c0a8546cf45154cadebff7a17ed840cf`), it found 14 cross-stage edges: 14 adjacent, 0 non-adjacent, and 11 S01→S02 implementation-coupling edges. The workflow completed successfully because the scan is report-only; the architecture assessment is still a warning. The scanner does not detect every possible source-level or runtime information path and does not block the build.

Therefore, the S01→S02 and S02→S03 boundaries remain **not architecturally accepted**. The next implementation work is to integrate the existing contract through one root-owned bridge, remove S01's S02 implementation/UI dependencies, and then harden the S02→S03 payload. Preserve source-selection locking, capture scheduling, frame acknowledgement, playback, seek, and source retirement while doing so.


### 8.1 Boundary scan evidence

The expanded report distinguishes the rule "no non-adjacent stage dependencies" from the stronger ownership rule that S01 must not depend on S02 implementation/UI. The latest report therefore does **not** mean the architecture passed: it records zero non-adjacent edges while explicitly identifying eleven S01→S02 implementation-coupling edges. See workflow run [48470963871](https://github.com/ehsramezani-creator/Rod-of-Moses/actions/runs/48470963871).
