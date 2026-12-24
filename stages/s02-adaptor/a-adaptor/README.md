# Adaptor — S02

This directory contains the S02 processing implementation. The QWidget presentation is maintained separately under `gui/s02-adaptor/a-adaptor/`.

## Implemented scope (v3.1)

The current source includes:

- Input acceptance through the S01→S02 contract consumer.
- Processing-profile and algorithm-input validation.
- Spatial/pixel normalization and coordinate-transform support.
- Temporal frame handling and normalized-frame production.
- Publication of the versioned S02→S03 `FrameV1` contract.
- Unit tests for the processing components, contract consumer, and S02→S03 publisher.

The application composition in `app/desktop/main.cpp` connects the S01 producer to the S02 consumer through `ApplicationRuntimeBridge`, then publishes normalized S02 frames to S03 through `S02ToS03FramePublisher`.

## Main source areas

- `include/Adaptor/` and `src/`: S02 processing interfaces and implementation.
- `tests/`: S02 unit tests.
- `S01ToS02ContractConsumer`: S01 contract boundary adapter owned by S02.
- `S02ToS03FramePublisher`: S02-owned publisher for the adjacent S03 contract.
- `gui/s02-adaptor/a-adaptor/`: S02 presentation implementation.

## Dependency boundary

S02 consumes the neutral S01→S02 contract and publishes the adjacent S02→S03 contract. S03 must consume the public S02→S03 contract, not S02 private implementation targets. Cross-window composition belongs to the root application.

## Verification note

The presence of source files and registered tests establishes implementation in the repository, not that tests have been run for every current commit. Check the CI run for the exact commit before claiming validation.
