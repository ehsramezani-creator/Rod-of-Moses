# The Power of 10 — Practical Editing and Review Guide for Rod-of-Moses

**Document type:** Assistant-facing engineering instructions  
**Primary source:** Gerard J. Holzmann, *The Power of 10: Rules for Developing Safety-Critical Code*, NASA/JPL Laboratory for Reliable Software, June 2006.  
**Applies to:** Code inspection, modification, refactoring, and new code in this repository, especially C++ modules, frame processing, worker processes, and GUI/application boundaries.

## 1. Purpose and authority

Use this document as an operational checklist whenever you inspect or edit project source code. The goal is to make changes simpler, more predictable, easier to review, and easier to verify.

The original ten rules were written primarily for C. They are authoritative for the meaning of the original rules, but they are **not automatically a C++ standard**. This document does not claim that Rod-of-Moses is safety-certified or Power-of-10 compliant.

Use the sources in this order:

1. **Original paper** — authoritative for the ten original rules and their rationale.
2. **Wikipedia article** — secondary summary and cross-check only.
3. **Vhivi/Powerof10-NASA** — community-maintained transcription and language adaptations. Its C text can help cross-check the original; its Python adaptation is an example of adaptation, not an official NASA rule set.

When adapting a rule to C++, preserve its engineering intent. Do not silently change the original rule's meaning, and do not force a literal interpretation that damages correctness, performance, module boundaries, or maintainability.

## 2. Mandatory procedure before editing any source file

For every requested code change:

1. Read the complete target file and directly relevant declarations, callers, callees, tests, and build configuration. Do not edit from a snippet when surrounding behavior matters.
2. Identify the file's role: application/composition root, module implementation, public interface/contract, platform adapter, worker/process boundary, test, or build/deployment file.
3. Understand existing behavior and invariants before changing anything. Preserve public contracts and module boundaries unless the user explicitly asks to change them.
4. Review the proposed change against Rules 1–10 below. Record each rule as **Applicable**, **Not applicable**, or **Exception required**. Do not mark a rule compliant merely because it was not examined.
5. Prefer the smallest coherent change. Do not perform unrelated cleanup, broad renaming, speculative redesign, or API changes as part of a focused fix.
6. Do not add a dependency, allocation, thread, process, global state, macro, or new indirection without understanding why it is needed and what it changes.
7. Update or add focused tests when behavior changes. Do not weaken, delete, or bypass a test just to make a change pass.
8. Inspect the complete final diff. Check for accidental changes, stale comments, mismatched declarations, error paths, resource lifetime problems, and inconsistent naming.
9. Run relevant available builds, tests, static analysis, and formatting checks. If a check cannot be run, state that explicitly; never claim it passed.
10. Report changed files, affected behavior, relevant rule assessments/exceptions, and the exact verification performed.

**Never sacrifice correctness to achieve superficial rule compliance.** If the safest solution needs a justified exception, document it and preserve the rationale.

## 3. Operational interpretation of the ten rules for C++

### Rule 1 — Keep control flow simple; avoid goto and recursion

**Original requirement:** Avoid goto, setjmp/longjmp, and direct or indirect recursion.

**When editing C++:**
- Do not introduce goto, setjmp, or longjmp.
- Do not introduce direct or indirect recursion in project-owned call paths.
- Prefer clear if/else branches, structured loops, early error returns, and small functions.
- Use RAII, scoped guards, and ordinary C++ lifetime management instead of jump-based cleanup.
- Check call chains when extracting or moving functions; a cycle can create indirect recursion even when no function calls itself directly.
- Do not mistake event callbacks or repeated worker iterations for recursion. Trace actual call nesting.

**Review evidence:** Search changed call paths for cycles and prohibited constructs; explain any unavoidable external/library behavior that cannot be controlled by this repository.

### Rule 2 — Make loop bounds and termination behavior explicit

**Original requirement:** Every terminating loop has a fixed upper bound that a checking tool can prove. A deliberately non-terminating scheduler loop must be demonstrably designed not to terminate.

**When editing C++:**
- For for loops, make the iteration range and limit evident.
- For loops over collections, establish a credible maximum collection size where the collection can grow from external input.
- For while loops, identify the termination condition, maximum work per iteration, and what happens if progress stops.
- Validate dimensions, counts, lengths, indexes, packet sizes, and other externally supplied bounds before using them.
- For frame-processing, capture, GUI event, and worker loops that intentionally run until stop/cancel: document the lifecycle condition, cancellation path, wait/block behavior, shutdown behavior, and bounded work performed by each iteration.
- Bound queues and buffers where unbounded growth is possible. Define overflow behavior (reject, drop according to policy, back-pressure, or report an error); do not silently allow unlimited growth.
- Do not add arbitrary iteration limits that break legitimate operation. A justified long-running service loop is an explicit exception to the finite-loop form, not a reason to ignore per-iteration bounds.

**Review evidence:** State the loop's finite maximum or explain why it is intentionally non-terminating; identify cancellation, progress, and resource bounds.

### Rule 3 — Control dynamic memory allocation and lifetime

**Original requirement:** Do not dynamically allocate memory after initialization.

**C++ adaptation for this project:**
- Treat post-initialization heap allocation as something to minimize, control, and justify, especially in repeated frame, worker, and timing-sensitive paths.
- Prefer reserving capacity, reusing buffers, bounded containers/queues, object reuse, and clear ownership where these fit the design.
- Identify allocations hidden behind library operations such as std::vector growth, std::string growth, make_shared/make_unique, Qt containers, OpenCV matrices, image conversion, and task/thread creation.
- For each recurring allocation, assess frequency, maximum size, failure behavior, ownership, and release timing.
- Do not claim that using a smart pointer eliminates dynamic allocation; smart pointers clarify ownership but may still allocate.
- Do not replace necessary OpenCV/Qt or operating-system behavior with unsafe manual memory management merely to avoid allocations.
- Initialization may include module setup, worker startup, and creation of bounded reusable resources when that is the actual lifecycle boundary. Define the boundary rather than assuming all allocations are initialization-time.
- If runtime allocation is necessary, record why preallocation/reuse is unsuitable and how size, frequency, failure, and cleanup are controlled.

**Review evidence:** Identify new or changed allocation sites, their lifecycle phase, bounds, ownership, and failure handling. If allocation behavior is hidden in a library call and cannot be established, say so.

### Rule 4 — Keep functions short and single-purpose

**Original requirement:** Approximately 60 lines of code per function is the guideline, intended to keep a function understandable and verifiable as one unit.

**Important distinction — one responsibility per file does not mean one function per file:**
- A source or header file may contain multiple functions, methods, constructors, or helper routines.
- All functions in that file should contribute to the same cohesive responsibility of that file or component.
- Do **not** create a separate file for every function merely to satisfy the single-purpose principle or a line-count target.
- If a file contains functions serving unrelated responsibilities, separate those responsibilities into appropriately named files or components.
- Judge cohesion by what the functions collectively do, not by the number of functions in the file. A file with several closely related functions can have one clear responsibility.

**When editing C++:**
- Aim for roughly 60 executable/source lines or fewer per function as a review signal, not as a blind formatting quota.
- Split functions that combine unrelated responsibilities, complex branching, resource management, conversion, and error handling.
- Extract helpers only when they have a clear name, coherent responsibility, and useful test/review boundary.
- Avoid excessive fragmentation into trivial one-line helpers that obscure the flow.
- Count complexity and responsibility, not just physical line count; a short function with deeply nested logic may still violate the intent.

**Review evidence:** Flag long or complex functions and explain whether they were simplified or why they remain.

### Rule 5 — Make invariants explicit with meaningful assertions and recovery

**Original requirement:** Average at least two assertions per function. Assertions must be Boolean, side-effect-free, check conditions that should never fail in valid execution, and have an explicit response when they fail. Assertions that are provably meaningless are not useful.

**C++ adaptation:**
- Add assertions for genuine internal invariants, preconditions guaranteed by the caller, postconditions, state-machine assumptions, and impossible internal states.
- Assertions must not perform work or change state. Never put increments, assignments, resource acquisition, or calls with side effects inside an assertion.
- Do not use assertions as the only validation for untrusted input, malformed frames, user configuration, IPC messages, OS failures, or other runtime conditions that can legitimately fail. Those require normal error handling that remains active in release builds.
- A failed assertion must not be mistaken for recovery. Where execution can continue safely, return/propagate an error or take a defined recovery path; where continuation is unsafe, fail fast with diagnostics according to the component's contract.
- The original two-per-function average is a review target, not a reason to insert meaningless assertions. Explain functions with no valid invariant to assert rather than adding tautologies.
- In C++, account for the configured behavior of assert, Q_ASSERT, and build modes. Do not assume debug assertions execute in Release.
- Do not change project-wide assertion policy without explicit review.

**Review evidence:** Assertions added/retained must test meaningful conditions and be side-effect-free. Runtime validation and recovery paths must be visible separately.

### Rule 6 — Minimize scope and shared mutable state

**Original requirement:** Declare data objects at the smallest possible level of scope.

**When editing C++:**
- Declare local variables close to first use and in the narrowest block that needs them.
- Prefer const and immutable values when possible.
- Keep mutable state inside the owning object or module; avoid new globals and hidden shared state.
- Reduce object lifetime and avoid reusing one variable for unrelated purposes.
- Make ownership, thread access, and synchronization explicit for state shared across threads or processes.
- Do not move state across module boundaries merely to make it accessible. Preserve encapsulation and contracts.

**Review evidence:** Identify new state, its owner, scope, lifetime, and concurrency rules.

### Rule 7 — Check results and validate inputs

**Original requirement:** Callers check non-void return values; callees validate parameters.

**When editing C++:**
- Inspect every changed call site and handle meaningful return values, status codes, std::optional, std::expected (if used), Qt status results, OpenCV results/exceptions, and OS/API errors according to their contracts.
- Do not silently discard a result that can indicate failure. If ignoring a result is genuinely safe, make the intent explicit and explain it; use the project's established style.
- Consider [[nodiscard]] for project APIs whose results must not be ignored, where compatible with the project's toolchain and conventions.
- Validate public inputs and data crossing trust or module boundaries: null/empty handles, invalid dimensions, unsupported formats, out-of-range values, malformed IPC payloads, invalid state transitions, and resource availability.
- Avoid redundant checks for facts guaranteed by a narrow private contract; prefer clear preconditions and assertions for internal invariants.
- Do not convert every failure into a generic success, empty frame, or silent fallback. Preserve error meaning and propagate it to the correct owner.

**Review evidence:** Check all affected call sites and parameter contracts; list any intentionally ignored return value with its reason.

### Rule 8 — Keep preprocessor use simple and limited

**Original requirement:** Primarily use includes and simple macros; avoid token-pasting, variadic/recursive macros, and excessive conditional compilation.

**When editing C++:**
- Prefer constexpr, templates, inline functions, enum class, and typed language features over function-like macros when they provide a clearer and safer solution.
- Do not introduce token-pasting, variadic, or recursive macros.
- Keep platform/build conditional compilation localized and justified; avoid scattering many #if branches through business logic.
- Preserve required include guards or pragma once and framework/compiler macros already required by the project.
- Qt macros, Windows SDK/compiler annotations, and platform-specific declarations may be necessary. Do not remove required framework macros merely to satisfy a literal C rule.
- Keep each conditional compilation branch understandable and ensure supported configurations are built/tested where possible.

**Review evidence:** Explain new macros or conditional branches and why a normal C++ construct or isolated platform adapter is not appropriate.

### Rule 9 — Limit pointer indirection and indirect control flow

**Original requirement:** No more than one pointer dereference level; do not hide dereferences in macros/typedefs; no function pointers.

**C++ adaptation:**
- Prefer references for required non-owning parameters, values for small value types, and explicit ownership types for owned resources.
- Avoid chains of raw-pointer indirection and expressions whose ownership/nullability is difficult to follow.
- Check nullability and lifetime before dereferencing raw pointers; never dereference an unvalidated external handle.
- Do not use casts or wrapper types to hide complicated pointer indirection.
- Do not assume std::unique_ptr or std::shared_ptr removes indirection or allocation; use them for ownership semantics, not to disguise complexity.
- The original prohibition on C function pointers must be assessed carefully in C++: callbacks, Qt signals/slots, virtual dispatch, lambdas, and std::function are not all interchangeable with a raw C function pointer. Do not introduce callback/function-pointer mechanisms without a clear need and a documented design choice. Prefer direct calls or simple interfaces when they keep control flow more analyzable.
- Existing APIs may require pointers (for example, Windows and OpenCV interfaces). Keep such use localized at the boundary and avoid spreading pointer-heavy details through unrelated modules.

**Review evidence:** Identify pointer depth, ownership, nullability, callback/dispatch mechanisms, and any justified exception.

### Rule 10 — Enable strict diagnostics and static analysis continuously

**Original requirement:** Compile from the beginning with the highest practical warning level, no warnings, and run at least one strong static analyzer regularly (the paper says daily).

**When editing C++:**
- Preserve and improve the repository's existing compiler warning configuration; do not lower warning levels to hide a defect.
- Resolve warnings introduced by the change. Do not silence a warning globally.
- If a suppression is unavoidable, make it as narrow as possible and document the reason and scope.
- Run the relevant configured compiler/build and tests for the changed component.
- Run available static analysis or lint tools applicable to the changed files. Record tool names and results.
- Treat a successful build as distinct from successful tests, static analysis, runtime integration tests, and deployment validation.
- Do not claim a check was run unless its result is available in the current work.
- If the required toolchain or environment is unavailable, state the limitation and the exact unperformed check.

**Review evidence:** Report build configuration, warning status, tests, static-analysis tools, and any checks not run.

## 4. Rod-of-Moses-specific safeguards

These safeguards apply in addition to the ten rules:

- **Preserve module independence.** Do not make Direct, Recorded, or Webcam depend on one another. Keep shared contracts and orchestration in their designated layers.
- **Respect architecture boundaries.** Input capture, frame adaptation/normalization, algorithms, GUI, worker/process isolation, and application composition have different responsibilities. Do not move code between them without understanding the contract and obtaining the required direction.
- **Keep platform code at platform boundaries.** Windows Graphics Capture, WinRT, D3D11, DXGI, Qt, and OpenCV dependencies must remain in the appropriate component; do not spread them into generic contracts without need.
- **Protect frame-processing paths.** Consider latency, allocation frequency, frame ownership, queue capacity, back-pressure, cancellation, and shutdown. A change that passes unit tests may still affect frame timing or resource lifetime.
- **Protect worker/process contracts.** Validate IPC data and lifecycle transitions; handle worker failure, cancellation, stale sessions, and resource cleanup explicitly.
- **Do not infer that a folder or module is implemented because its directory exists.** Verify actual source, CMake targets, dependencies, and tests.
- **Do not treat historical documentation as current implementation evidence.** Check current source and build configuration before asserting behavior.
- **Do not copy code or architecture from the community repository blindly.** Use it only as an example of how rules may be adapted.

## 5. Exception and applicability record

For each changed file, use a compact record in the work report:

| Rule | Assessment | Required note |
|---|---|---|
| 1–10 | Applicable / Not applicable / Exception required | Evidence, rationale, or reason the rule does not apply |

An exception is acceptable only when:
- the rule's intent has been considered;
- the exception is necessary for a documented requirement or existing framework/platform contract;
- the scope is kept as narrow as practical;
- risks and compensating controls are stated; and
- the exception is not presented as full compliance.

Do not create a repository-wide exception silently. If an exception would establish a new architectural or project-wide policy, ask the user before adopting it.

## 6. Final review checklist before reporting a code edit

- [ ] The complete relevant source and its dependencies were inspected.
- [ ] Existing behavior and public contracts were understood and preserved.
- [ ] Rules 1–10 were assessed; exceptions are explicit.
- [ ] Loops, queues, memory, object lifetimes, and shutdown behavior were reviewed where relevant.
- [ ] Inputs, return values, and error paths were checked.
- [ ] No unrelated files or behavior were changed.
- [ ] Tests were added/updated where appropriate.
- [ ] The complete diff was reviewed.
- [ ] Build, tests, and static-analysis results are reported accurately.
- [ ] Unverified behavior and unrun checks are clearly identified.

## 7. Required assistant behavior

When asked to edit project files, follow this guide as an engineering procedure, not as a reason to make unsolicited changes.

- First establish the target branch and current file contents. Never assume a local copy matches GitHub.
- Make only the changes requested or strictly necessary to fulfill the request.
- Do not change master for development work. Follow the user's current branch instructions.
- Do not delete files, rewrite unrelated architecture, or introduce broad refactors without explicit authorization.
- Preserve existing APIs and compatibility unless the requested change requires otherwise.
- If a rule conflicts with correctness, platform requirements, performance, or an established module contract, do not silently choose one. Explain the conflict and request direction when it changes project policy; otherwise make the narrowest justified exception and document it.
- Return a concise but concrete report: branch, commit, files changed, behavior changed, rule exceptions, checks actually run, and checks not run.
- Never claim that a file is compliant with all ten rules unless every applicable rule has been evaluated with adequate evidence. Prefer precise statements such as "reviewed against this guide" or "no violations found in the inspected scope."

## 8. References

1. **Primary paper:** Gerard J. Holzmann, *The Power of 10: Rules for Developing Safety-Critical Code*, NASA/JPL Laboratory for Reliable Software, June 2006.  
   https://web.eecs.umich.edu/~imarkov/10rules.pdf
2. **Secondary overview:** Wikipedia, *The Power of 10: Rules for Developing Safety-Critical Code*.  
   https://en.wikipedia.org/wiki/The_Power_of_10:_Rules_for_Developing_Safety-Critical_Code
3. **Community examples/adaptations:** Vhivi, *Powerof10-NASA* (community-maintained; not an official NASA repository).  
   https://github.com/Vhivi/Powerof10-NASA
   - Original-rule transcription: https://github.com/Vhivi/Powerof10-NASA/blob/main/rules/Powerof10-C.md
   - Personal Python adaptation: https://github.com/Vhivi/Powerof10-NASA/blob/main/rules/Powerof10-Python.md

---

**Status:** This document is a practical review and editing guide for the assistant. It is not a certification, a completed compliance audit, or proof that the repository currently satisfies the Power of 10 rules.
