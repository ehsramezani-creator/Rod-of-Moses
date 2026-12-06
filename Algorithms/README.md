# Algorithms subsystem

This directory contains algorithm-side code, separate from the input-source and Adaptor implementation.

## Modules

- `AlgorithmConnector/` — algorithm input/result contracts, bounded queues, dispatcher, and worker execution infrastructure.
- `AlgorithmManagement/` — AlgorithmRegistry, AlgorithmManager, frame-preparation foundations, and the separate Algorithm Management UI shell target.
- `TemplateMatching/` — the existing OpenCV Template Matching connector and its former UI helper headers under `ui/`.

## Dependency direction

The algorithm subsystem consumes the public FrameCore and Adaptor frame contracts. Neither FrameCore nor Adaptor depends on AlgorithmConnector, AlgorithmManagement, or a concrete algorithm module.

The current InputSource application links only `AlgorithmManagementUi` to open the independent window. It does not link the AlgorithmManager core or TemplateMatching runtime into MainWindow. The window is currently a placeholder shell and does not own AlgorithmManager.

## Development boundary

The source relocation is structural only. Existing AlgorithmManager and TemplateMatching behavior is preserved. Registration of TemplateMatching as an `IAlgorithmModule`, manager composition/ownership, settings/results UI, and managed frame delivery are deferred until Input Sources & Adaptor development is complete.
