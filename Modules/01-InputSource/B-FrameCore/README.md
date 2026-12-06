# B-FrameCore

## Purpose

This directory contains the FrameCore files owned by the `01-InputSource` module.

B-FrameCore provides the source-neutral frame types and contracts shared by:

- `A-Direct`
- `A-Recorded`
- `A-Webcam`
- `B-Common`

## Architectural boundary

B-FrameCore owns shared frame-level contracts and frame data structures. It must not contain:

- Direct, Recorded, or Webcam capture implementations
- Provider-selection UI or device discovery workflows
- Worker-process orchestration, IPC, or source factory logic
- Adaptor processing or algorithm-specific contracts

The three A-* providers may depend on B-FrameCore. B-Common may depend on B-FrameCore and the provider public interfaces. B-FrameCore must not depend on any of those consumers.

## Planned organization

- `include/`: public FrameCore headers
- `src/`: non-header FrameCore implementation
- `tests/`: FrameCore unit tests

The existing FrameCore implementation on `develop` is a reference for migration, not an instruction to copy files without checking API compatibility with the v3 providers. Public contracts and implementation files will be placed here after that compatibility review.
