# Visual Algorithm Development Environment (VADE)
## Concept and Preliminary Architecture for Rod-of-Moses

**Document status:** Concept proposal  
**Target application area:** AlgorithmManager  
**Repository branch:** `develop`  
**Scope:** Product vision, architectural boundaries, reference projects, and a staged development proposal  
**Implementation status:** No implementation is authorized or implied by this document.

---

## 1. Executive Summary

The proposed **Visual Algorithm Development Environment (VADE)** is a graphical, node-based workspace hosted by the separate **AlgorithmManager** window. Its central idea is to let a developer or advanced user design an image-processing and computer-vision pipeline by placing processing blocks on a canvas and connecting their typed inputs and outputs.

The interaction model should be inspired by the block-diagram experience of MATLAB Simulink: a user sees the processing system as a connected graph rather than as a sequence hidden inside source code. However, VADE should be purpose-built for Rod-of-Moses, real-time image streams, and computer-vision workloads. It should not attempt to reproduce all of Simulink.

A typical conceptual pipeline could look like this:

```text
Input Sources
      |
      v
   FrameCore
      |
      v
    Adaptor
      |
      v
  AlgorithmManager
      |
      v
  [Algorithm Graph]
      |
      +----> Color Conversion
      |             |
      |             v
      |        Gaussian Blur
      |             |
      |             v
      |       Feature Extraction
      |             |
      |             v
      |       Object Detection
      |             |
      +----------> Result Viewer
```

The first four stages remain outside the visual algorithm graph. The graph begins at the established Adaptor output boundary. Input acquisition and generic frame preparation must not become algorithm-specific responsibilities.

The key architectural principle is:

> **The visual editor describes a graph; a separate graph runtime validates and executes it. The GUI must not become the processing engine.**

This separation will allow the canvas, algorithm library, graph serialization, execution engine, and individual algorithm modules to evolve independently.

---

## 2. Product Vision

VADE should provide a visual environment in which users can:

1. Browse available algorithm blocks.
2. Place blocks on a workspace.
3. Connect compatible input and output ports.
4. Configure each block through a properties panel.
5. Inspect image data and algorithm results at selected points in the graph.
6. Save and reopen graph definitions.
7. Execute a graph against an input stream.
8. Observe execution state, errors, throughput, and latency.
9. Reuse a group of blocks as a higher-level component when hierarchical graphs are introduced.

The user should be able to understand the structure of an image-processing pipeline by looking at the canvas. A graph should also be inspectable and testable without opening the visual editor.

### 2.1 Design goals

- **Visual clarity:** the graph communicates data flow and processing order.
- **Typed connections:** incompatible data types or frame contracts are rejected before execution.
- **Modularity:** algorithms are independent blocks with explicit contracts.
- **Runtime independence:** the execution engine does not depend on Qt widgets or canvas objects.
- **Real-time awareness:** queues, frame ownership, latency, and overload behavior are explicit.
- **Reproducibility:** graph definitions and block parameters can be saved and versioned.
- **Incremental development:** a small sequential graph should work before advanced graph features are introduced.

### 2.2 Non-goals for the first version

The initial product should not attempt to provide:

- A complete Simulink clone.
- A general-purpose mathematical simulation environment.
- An unrestricted cyclic graph or feedback-control system.
- Dynamic third-party plugin installation or a stable external plugin ABI.
- Distributed graph execution across multiple machines.
- Automatic GPU scheduling or heterogeneous execution optimization.
- A full model-training environment.
- An unrestricted scripting language embedded in every block.

These may be evaluated independently in the future, but they are not prerequisites for a useful first release.

---

## 3. Relationship to the Existing Rod-of-Moses Architecture

The accepted application boundary is:

```text
Input Sources
    |
    v
  FrameCore
    |
    v
  Adaptor
    |
    v
AlgorithmManager
    |
    v
Algorithm Graph
    |
    v
Graph Execution Runtime
    |
    v
Results / Visualization
```

### 3.1 Input Sources

The existing input-source subsystem remains responsible for acquiring images from:

- Direct capture
- Recorded media
- Webcam capture

It must remain independent of individual algorithms and graph-editor concepts.

### 3.2 FrameCore

FrameCore provides the common frame representation and preserves relevant source/session metadata. It remains upstream of the Adaptor and does not become a graph editor component.

### 3.3 Adaptor

Adaptor remains the generic boundary that validates, normalizes, and temporally delivers frames. It must not know which algorithms appear in a graph, which nodes are connected, or how a particular algorithm preprocesses an image.

The established normalized-frame contract is the intended ingress for the first graph integration stage. The graph runtime should consume that contract through the AlgorithmManager boundary rather than creating a second capture or normalization path.

### 3.4 AlgorithmManager

AlgorithmManager is the application-facing algorithm management boundary. Its responsibilities should include:

- Owning or coordinating the algorithm registry and module lifecycle.
- Accepting normalized frames from the Adaptor boundary.
- Managing the selected graph definition and its execution lifecycle.
- Submitting work to the graph runtime.
- Exposing execution state and results to the management UI.

The management window must not own the lifetime of the application-level manager. Opening or closing the window must not start or stop input capture, reset Adaptor, or destroy the manager.

### 3.5 Algorithm Graph

The graph is a data structure describing:

- Node instances.
- Node types and versions.
- Input and output ports.
- Connections between ports.
- Per-node parameter values.
- Graph-level input and output declarations.
- Optional presentation metadata such as node positions and canvas layout.

The graph model must not contain Qt widget pointers, canvas coordinates as execution semantics, or direct references to live image buffers.

### 3.6 Graph Execution Runtime

The runtime validates and executes the graph. It should be a separate library or subsystem that can be unit-tested without opening the AlgorithmManager window.

The runtime is responsible for scheduling, transferring data between nodes, propagating errors, managing bounded queues, and reporting execution metrics. The UI observes and controls it through a defined service/API boundary.

---

## 4. Proposed User Interface

The AlgorithmManager window can evolve into a workspace with five principal areas.

### 4.1 Algorithm Library

A searchable panel containing available blocks, grouped by function:

- Input and frame utilities
- Image conversion
- Image filtering and enhancement
- Geometry and transformations
- Feature extraction
- Matching and tracking
- Object detection and classification
- OCR and text analysis
- Result processing and visualization
- Custom or project-specific modules

The library should display a short description, supported input/output types, and availability status. A block should not appear connectable merely because its name sounds compatible; its declared port contract determines compatibility.

### 4.2 Graph Canvas

The central workspace should support:

- Dragging blocks from the library.
- Moving and selecting nodes.
- Connecting output ports to input ports.
- Zooming and panning.
- Selecting, duplicating, and removing nodes.
- Clear visual indication of selected, invalid, disabled, running, and failed nodes.
- Navigation in larger graphs.
- Undo/redo as the editor matures.

Connections should communicate direction and data type. The canvas is a visual representation of the graph model, not the owner of its execution state.

### 4.3 Properties Panel

When a node is selected, this panel displays its parameters and metadata.

Examples:

- Gaussian Blur: kernel size, sigma values, border mode.
- Color Conversion: source and destination color spaces.
- Template Matching: method, threshold, and template configuration.
- Object Detection: model selection, confidence threshold, and class filters.

Parameter controls should be generated from validated block metadata or a well-defined block-specific UI contract. The runtime must still validate parameter values; GUI validation alone is insufficient.

### 4.4 Preview and Result Panel

The user should be able to inspect:

- The Adaptor input frame.
- The output of a selected node.
- The final graph output.
- Structured results such as boxes, masks, keypoints, labels, or text.
- Frame identity and timestamps where available.

Preview should be optional and bounded. It must not retain an unlimited history of full-resolution frames or interfere with the processing path.

### 4.5 Execution Monitor

The monitor should present:

- Graph state: stopped, starting, running, stopping, completed, or failed.
- Per-node state and last error.
- Frames received and processed.
- Queue depth and dropped-frame counts where applicable.
- Processing duration and observed latency.
- Effective throughput.
- Resource usage when reliable measurements are available.

Measurements must be labelled accurately. An observed maximum or recent average is not a guaranteed upper bound.

---

## 5. Graph and Block Model

### 5.1 Block contract

Every executable block should declare a stable identity and version, a human-readable name, input and output ports, parameter definitions, and an execution contract.

A conceptual block definition includes:

| Area | Required information |
|---|---|
| Identity | Stable block ID, implementation version, display name |
| Inputs | Port ID, data type, required/optional, cardinality |
| Outputs | Port ID, data type, cardinality |
| Parameters | Name, type, default, constraints, description |
| Execution | Synchronous/asynchronous behavior, statefulness, resource expectations |
| Errors | Defined failure and empty-result semantics |
| Provenance | Implementation source, dependencies, license where relevant |

A block should not accept arbitrary input merely because it can be converted to an image. Input compatibility must be explicit.

### 5.2 Typed ports

Examples of conceptual data types include:

- NormalizedFrame
- ImageFrame
- GrayImage
- BinaryMask
- FeatureSet
- MatchResult
- DetectionSet
- ClassificationResult
- TextResult
- TrackingResult
- Scalar / Boolean / configuration data

Types should include relevant details when necessary: pixel format, channel order, color space, dimensions, coordinate system, ownership/lifetime rules, and temporal semantics.

For example, a BGR8 image port must not silently accept an RGB image without a declared conversion. A detection result must identify the coordinate space in which its boxes are expressed.

### 5.3 Node instances versus block definitions

A block definition describes reusable functionality. A node instance is one use of that block in a graph, with its own parameters and connections.

Multiple instances of the same block definition may appear in one graph with different settings.

### 5.4 Graph validation

Before execution, the graph validator should check at least:

- All required input ports are connected or have valid defaults.
- Every connection references existing nodes and ports.
- Port data types are compatible.
- Parameter values satisfy declared constraints.
- Required block versions are available.
- The graph has valid input and output boundaries.
- The graph is acyclic in the initial execution model.
- No unsupported or ambiguous conversion is silently inserted.

Validation errors should identify the exact node, port, or connection and explain how to resolve the problem.

---

## 6. Execution Model and Real-Time Considerations

A visual graph is useful only if its execution semantics are predictable. Real-time frame processing introduces constraints that are less important in many offline workflow editors.

### 6.1 Start with a directed acyclic graph (DAG)

The first runtime should support a directed acyclic graph. This provides a clear topological execution order and avoids the additional complexity of feedback loops, cyclic scheduling, and state synchronization.

Branching can be supported after the sequential pipeline is reliable. For example, one frame may feed both a display branch and an object-detection branch.

Feedback loops, temporal graph cycles, and stateful control structures should be considered later with explicit semantics.

### 6.2 Separate graph declaration from graph execution

The graph editor describes what should happen. The runtime determines how it happens.

The graph should be validated and prepared before processing starts. Runtime execution should not depend on repeatedly reading canvas widgets or reconstructing connections from the UI.

This separation follows an important pattern in OpenCV G-API: graph construction and execution are distinct concepts, and graph declarations can be independent of the actual frame data.

### 6.3 Streaming frames and bounded memory

A live source may produce frames continuously while some algorithm nodes take longer to process them. If every intermediate frame is queued without a limit, memory use and latency can grow without bound.

The runtime therefore needs explicit policies for:

- Maximum queue capacity.
- Queue overflow behavior.
- Whether freshness or completeness is preferred for a particular path.
- Frame ownership and release.
- Cancellation and shutdown.
- Behavior when a node fails.
- Propagation of frame identity and timestamps.

Possible policies include bounded FIFO, latest-frame replacement, and controlled dropping. The correct policy may differ by graph or node and must be specified rather than hidden inside an implementation.

The first version should prefer a simple, measurable policy over sophisticated scheduling. It must never silently create an unbounded queue.

### 6.4 Branching and shared data

A graph may send one frame to multiple downstream nodes. The implementation must define whether data is immutable and shared, copied, or transformed into a new owned buffer.

Avoid unnecessary full-frame copies, but do not compromise lifetime safety. A node must never read a buffer after its owner has released it or mutate data that another branch assumes is immutable.

### 6.5 Failure and stop behavior

The runtime needs deterministic rules for:

- A node returning an error.
- A downstream node receiving no result.
- A graph being stopped while work is in flight.
- A source session being reset.
- A node failing repeatedly.
- A graph being replaced while it is running.

The graph runtime must integrate with the project's source-session and lifecycle guarantees. It must not claim bounded cancellation or shutdown unless those properties are demonstrated for every relevant operation and backend.

### 6.6 Performance instrumentation

Per-node metrics should distinguish at least:

- Processing duration.
- Input and output frame counts.
- Queue wait time, where measurable.
- Dropped or rejected frames.
- End-to-end observed latency.

A single average for the whole graph is not enough to identify a slow block. Metrics should be optional or sampled so that instrumentation itself does not become a significant source of latency.

---

## 7. Persistence and Reproducibility

A graph should be stored in a versioned, human-inspectable format, likely JSON or another documented structured format.

The persisted graph should include:

- Graph schema version.
- Graph ID and user-facing name.
- Node instance IDs.
- Block IDs and required versions.
- Parameter values.
- Port-to-port connections.
- Graph input/output declarations.
- Optional canvas layout metadata.

Canvas position and color are presentation metadata; they must not alter execution semantics.

On loading, the application should validate the schema and check block availability. If a block or version is missing, the graph should be reported as incomplete rather than silently substituting another implementation.

Future work may add graph migration, reusable subgraphs, provenance reports, and portable execution profiles.

---

## 8. Similar and Reference Projects

The following projects are useful references. They solve different problems; none should be treated as a complete blueprint for VADE.

| Project | Main concept | Ideas worth studying | Important difference |
|---|---|---|---|
| **MATLAB Simulink** | Graphical block-diagram modeling and simulation | Canvas interaction, block libraries, typed signal flow, block parameters, hierarchical subsystems, model validation | General model-based design and simulation platform; much broader than this CV application |
| **NI LabVIEW** | Graphical dataflow programming | Dataflow semantics, wires and nodes, execution visualization, modular instruments and processing components | General engineering and measurement environment, not specifically a CV graph editor |
| **OpenCV G-API** | Graph-based computer-vision execution framework | Separation of graph declaration and execution, typed graph operations, backend abstraction, streaming execution | Primarily a C++ API/runtime framework, not a full end-user visual editor |
| **NVIDIA DeepStream Graph Composer / GXF** | Visual composition of streaming applications | Graph components, extension model, multimedia pipelines, runtime composition and observability | NVIDIA ecosystem and deployment assumptions; hardware/backend strategy differs |
| **Google Visual Blocks** | Visual prototyping of machine-learning pipelines | Node graph editor, reusable ML node library, graph serialization, separate runner/runtime | Research/prototyping framework; not a direct desktop Qt/C++ application template |
| **KNIME Analytics Platform** | Node-based data-science workflows | Searchable node repository, workflow composition, component reuse, configuration dialogs, workflow inspection | Primarily data analytics and data-science workflows |
| **Orange Data Mining** | Visual data-analysis workflows | Simple widget-based graph design, clear input/output channels, interactive visualization | Focused on data mining and exploratory analysis |
| **Node-RED** | Flow-based programming for event-driven systems | Lightweight node/wire interaction, flow organization, deploy/run separation, ecosystem concepts | General event and integration flows rather than high-performance image-frame processing |

### 8.1 Recommended study order

1. **Simulink** — study the overall user experience: canvas, library, ports, block parameters, hierarchy, and model validation.
2. **OpenCV G-API** — study the separation between graph description, graph compilation/preparation, and execution, plus streaming considerations.
3. **NVIDIA Graph Composer / GXF** — study visual composition of streaming multimedia components and runtime integration.
4. **Google Visual Blocks** — study the separation between node editor, node definitions, and graph runner.
5. **LabVIEW** — study dataflow semantics and how execution state can be communicated visually.
6. **KNIME and Orange** — study discoverability, user-friendly configuration panels, and result inspection.
7. **Node-RED** — study the simplicity of graph editing and the distinction between editing a flow and deploying it.

### 8.2 Lessons to adopt selectively

- From Simulink: a coherent canvas, block libraries, parameter dialogs, hierarchy, and explicit graph structure.
- From LabVIEW: clear dataflow semantics and visible execution state.
- From OpenCV G-API: keep graph declaration independent of concrete frame instances and separate graph semantics from backend execution.
- From NVIDIA Graph Composer: treat streaming components and runtime connections as first-class concepts.
- From Google Visual Blocks: separate the editor, node specifications, and runner.
- From KNIME/Orange: make blocks discoverable and results easy to inspect.
- From Node-RED: keep the basic editing interaction approachable.

### 8.3 Reference links

- Simulink documentation: https://www.mathworks.com/help/simulink/index.html
- Simulink block-diagram concepts: https://www.mathworks.com/help/simulink/slref/simulink-concepts-models.html
- LabVIEW documentation: https://www.ni.com/docs/en-US/bundle/labview/
- OpenCV G-API documentation: https://docs.opencv.org/4.12.0/da/dc5/gapi.html
- OpenCV G-API high-level design: https://docs.opencv.org/4.12.0/de/d4d/gapi_hld.html
- NVIDIA DeepStream Graph Composer documentation: https://docs.nvidia.com/metropolis/deepstream/8.0/graphtools-docs/
- Google Visual Blocks repository: https://github.com/google/visualblocks
- KNIME documentation: https://docs.knime.com/
- Orange Visual Programming documentation: https://orange3.readthedocs.io/
- Node-RED documentation: https://nodered.org/docs/

Project capabilities, versions, licensing, and maintenance status should be rechecked before adopting code or dependencies. This list is a design-reference list, not a dependency recommendation.

---

## 9. Proposed Development Phases

The phases below are a proposal, not an approved implementation schedule.

### Phase 0 — Architecture and contracts

- Define graph schema and versioning strategy.
- Define block identity and version rules.
- Define typed port and data contracts.
- Define graph validation rules.
- Define the runtime lifecycle and error model.
- Define the relationship between AlgorithmManager and the graph runtime.
- Decide how graph definitions are persisted.
- Define real-time queue and overload policies.

**Exit condition:** the graph and block contracts can be reviewed without depending on a particular GUI implementation.

### Phase 1 — Minimal visual editor

- Build the canvas and node representation.
- Add a small library panel.
- Support node placement, selection, movement, and connections.
- Add a basic properties panel.
- Validate simple graph structure.
- Save and reopen a graph definition.

**Exit condition:** a user can create, save, reload, and validate a simple graph without executing image processing.

### Phase 2 — Minimal graph runtime

- Implement graph loading and validation.
- Implement DAG ordering.
- Execute a small set of test blocks using synthetic data.
- Propagate outputs and errors.
- Add deterministic stop behavior for the supported test runtime.
- Test the runtime independently from the GUI.

**Exit condition:** graph execution works in automated tests without requiring the AlgorithmManager window.

### Phase 3 — Adaptor integration

- Connect the graph runtime to the established normalized-frame ingress.
- Preserve frame identity, timestamps, and relevant metadata.
- Define bounded queue behavior and overload policy.
- Verify start, stop, reset, and failure transitions.
- Ensure the graph runtime does not acquire frames directly from capture sources.

**Exit condition:** a simple graph receives Adaptor frames through one authoritative boundary and does not introduce unbounded buffering.

### Phase 4 — Initial computer-vision block library

Begin with a small, useful set of blocks, for example:

- Color conversion
- Resize
- Crop
- Gaussian blur
- Thresholding
- Edge detection
- Image display
- Template Matching, after its planned migration into the managed algorithm architecture

Each block must have explicit input/output contracts and focused tests.

**Exit condition:** several useful CV pipelines can be assembled without algorithm-specific logic being added to MainWindow or Adaptor.

### Phase 5 — Observability and usability

- Per-node preview.
- Execution monitor and error presentation.
- Throughput, queue, and latency metrics.
- Undo/redo.
- Graph organization and navigation.
- Reusable subgraphs, after the base graph model is stable.

### Phase 6 — Advanced execution

Evaluate only after the preceding phases are stable:

- Parallel branches and scheduling policies.
- Stateful and temporal blocks.
- Multi-input synchronization.
- CPU/GPU/backend selection.
- Graph optimization and fusion.
- Dynamic extension loading.
- Cyclic graphs or feedback loops.

---

## 10. Architectural Risks and Decisions to Keep Explicit

| Risk / open decision | Why it matters | Recommended initial position |
|---|---|---|
| GUI owns execution | Couples processing to window lifetime and makes testing difficult | Keep graph model/runtime independent of Qt widgets |
| Unbounded frame queues | Can create memory growth and increasing latency | Require bounded queues and explicit overflow policy |
| Implicit data conversion | Can hide expensive copies or change image meaning | Require declared compatible ports or explicit conversion blocks |
| Ambiguous coordinate systems | Detection and matching results may be displayed in the wrong location | Carry coordinate-space metadata and transformations in contracts |
| Unclear buffer ownership | Can cause races, stale frames, or use-after-free | Define immutable/shared or owned-buffer semantics explicitly |
| Cyclic graphs too early | Adds scheduling and state semantics before basic execution is proven | Start with DAGs |
| Dynamic plugin loading too early | Adds ABI, security, dependency, and lifetime complexity | Retain static/compile-time registration initially |
| Preview retains too much data | Can disrupt real-time processing and increase memory use | Use bounded preview buffers and sampling |
| Misleading performance metrics | An observed maximum is not a guaranteed deadline | Label observed values and contractual bounds separately |
| Algorithm-specific logic in Adaptor | Couples generic frame delivery to downstream algorithms | Keep Adaptor algorithm-agnostic |

---

## 11. Relationship to Existing Work Items

This concept must preserve the already accepted project boundaries:

- **ENG-R22:** Input Sources, FrameCore, Adaptor scheduling, source lifecycle, and normalized-frame delivery. VADE does not replace or expand this work.
- **ENG-R19:** AlgorithmManager as the application-facing algorithm lifecycle and submission boundary; AlgorithmDispatcher remains an internal execution/fan-out component where applicable.
- **ALG-2B:** Independent Algorithm Management window and migration of the Template Matching test harness into a managed algorithm module. The current Phase 1 separation is validated; runtime integration remains deferred until Input Sources & Adaptor development is complete.

The current AlgorithmManager window is a placeholder shell. This document describes a possible future direction for that environment; it does not claim that a graph editor, graph model, or graph execution runtime already exists.

The first practical implementation should begin only after the Project Owner confirms that Input Sources & Adaptor development is complete and approves the graph/block contracts. Until then, this document is an architectural reference, not a change to the current runtime.

---

## 12. Recommended Initial Product Definition

The recommended direction is:

**Build a Simulink-inspired, computer-vision-focused visual pipeline editor inside AlgorithmManager, using a typed DAG model and a separate streaming graph runtime.**

The most important early decisions are not the appearance of the canvas or the number of available algorithms. They are:

1. What exactly is a block?
2. What data types can flow through its ports?
3. Who owns each frame and intermediate result?
4. How are frames scheduled and buffered?
5. What happens when a node is slow, fails, or is stopped?
6. How is a graph saved, validated, and versioned?
7. How does the runtime remain independent of the GUI?

If these foundations are sound, the visual editor can grow incrementally without tying the application to a fragile collection of UI callbacks or algorithm-specific paths.

---

## 13. Research and Adoption Notes

The reference projects should be studied for interaction patterns and architectural lessons, not copied wholesale. Before adopting any library, framework, or source code, evaluate:

- License and attribution obligations.
- Supported Windows versions and compiler toolchains.
- Compatibility with the project's Qt/C++ architecture.
- Runtime dependencies and deployment footprint.
- Data ownership and threading model.
- Streaming and backpressure behavior.
- Maintenance activity and release stability.
- Whether the component can be isolated behind a project-owned interface.

No external visual-graph framework is selected by this proposal. A custom Qt-based editor, an existing graph UI library, or a hybrid approach should be compared only after the graph and block contracts are agreed.

**End of document.**

## Repository-wide local working-copy path rule (effective 2026-12-04)

The Project Owner has designated exactly one authorized local working-copy root on the owner's computer:

\`C:\Users\ehsra\Documents\GitHub\Rod-of-Moses\`

All manual project work, source edits, repository-local documentation edits, Git operations, and local project commands that operate on the working copy must target this exact repository root (or paths beneath it). Do not use another clone, copied source tree, alternate checkout, Git worktree, mirror, or external directory as a project working root or editable source of truth. Do not manually edit generated copies or build-tree source snapshots.

This is a repository-wide operating constraint, not a statement that the assistant can inspect or control the owner's computer. The path is the required local location; it does not authorize moving, copying, deleting, or recreating any local files. If the repository is absent from this exact path, stop and ask the Project Owner rather than silently using or creating an alternate location.

Tool-managed build directories, caches, logs, reports, and generated source snapshots outside the repository root are not alternate working copies only when they are produced by the project's documented automation, remain generated artifacts, and are not manually edited or treated as the source of truth. Any command or automation that selects a repository root must verify this exact path before operating.
