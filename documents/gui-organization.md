# GUI Source Organization

## Purpose

The repository-level `gui/` directory groups user-interface and visual-presentation source files separately from stage-owned processing and capture implementation. It is a presentation-layer location, not a stage, module, or Common Module.

The directory is organized by the stage and module whose state or workflow the UI presents:

```text
gui/
├── s01-inputsource/
│   ├── a-webcam/
│   │   ├── main.cpp
│   │   └── app/
│   │       ├── main.cpp
│   │       └── WebcamFrameIntegrationTest.cpp
│   ├── a-recorded/
│   │   └── app/
│   │       ├── main.cpp
│   │       ├── RecordedPlayerWindow.h
│   │       └── RecordedPlayerWindow.cpp
│   ├── a-direct/
│   │   └── main.cpp
│   └── b-sourcecoordinator/
│       └── main.cpp
├── s02-adaptor/
│   └── a-adaptor/
│       ├── include/Adaptor/AdaptorWindow.h
│       └── src/AdaptorWindow.cpp
└── s03-algorithmintegration/
    └── b-algorithmmanagement/
        ├── include/AlgorithmManagement/AlgorithmManagementWindow.h
        └── src/AlgorithmManagementWindow.cpp
```

## Ownership and boundaries

- The owning stage/module remains responsible for its capture, processing, lifecycle, and data contracts.
- GUI files may display state and forward user actions through the owning module's public interfaces.
- A file's physical location under `gui/` does not grant it ownership of capture or processing responsibilities.
- The GUI must not create dependencies between non-adjacent stages.
- Shared code and third-party libraries remain under `comfile/common-module-code/` and `comfile/common-module-lib/`; they do not belong under `gui/`.

## Classification notes

The following files use Qt Widgets or OpenCV HighGUI and were moved because they create or operate visual windows:

- Direct capture standalone window: `gui/s01-inputsource/a-direct/main.cpp`.
- Recorded player window and launcher: `gui/s01-inputsource/a-recorded/app/`.
- Main Input Source application window: `gui/s01-inputsource/b-sourcecoordinator/main.cpp`.
- Webcam preview/visual utility entry points: `gui/s01-inputsource/a-webcam/`.
- Adaptor status panel: `gui/s02-adaptor/a-adaptor/include/Adaptor/AdaptorWindow.h` and `src/AdaptorWindow.cpp`.
- Algorithm Management window shell: `gui/s03-algorithmintegration/b-algorithmmanagement/include/AlgorithmManagement/AlgorithmManagementWindow.h` and `src/AlgorithmManagementWindow.cpp`.

`WebcamFrameIntegrationTest.cpp` was a test utility on `v3.1` and has been removed from `mini`. The `a-webcam/main.cpp` visual utility remains under `gui/` because it creates and drives an OpenCV preview window.

## Legacy mixed-responsibility files

This operation relocates UI-related files; it does not refactor their internal responsibilities.

- The Direct standalone `main.cpp` contains both a Qt window and Direct capture implementation.
- The Input Source application `main.cpp` contains the main Qt window and substantial source orchestration.
- The Recorded player window interacts directly with `RecordedFrameSource`.
- Webcam preview utilities combine capture loops with display code. Test-only sources are excluded from `mini`.

These are not examples of the desired final separation. Future refactoring should extract presentation from capture/orchestration behind explicit module interfaces. Do not move capture or processing logic into a generic GUI module merely because its current source file contains widgets.

## Build integration

The current v3.1 CMake graph references the relocated GUI sources through stage-owned UI targets and the root application composition. The root application composes the S01, S02, and S03 windows; the S01 window does not own the S02 or S03 windows. This describes the current CMake/source wiring only. A fresh build, test run, application launch, and GUI check are not claimed by this document.
