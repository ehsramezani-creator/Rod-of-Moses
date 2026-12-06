# The Power of 10: Rules for Developing Safety-Critical Code

**Primary source:** Gerard J. Holzmann, *The Power of 10: Rules for Developing Safety-Critical Code*, NASA/JPL Laboratory for Reliable Software, June 2006.

**Purpose:** These rules promote code that is simple, predictable, analyzable, and suitable for rigorous verification. The original rules were formulated primarily for the C programming language. They should not be treated as an automatically applicable C++ coding standard without a deliberate, documented adaptation.

## Rule 1 — Restrict to very simple control flow

Use only plain control-flow constructs: if/else, loops with a clearly structured form, and function calls. Do not use goto, setjmp, or longjmp. Do not use direct or indirect recursion.

**Intent:** Keep the program's control-flow structure easy to understand and analyze.

## Rule 2 — Give every loop a fixed upper bound

Every loop must have a statically evident upper bound. If a loop cannot terminate under normal operation (for example, a scheduler loop), this must be explicit and its behavior must be justified and bounded in the relevant safety analysis.

**Intent:** Make it possible to reason about worst-case execution time and prevent unbounded looping.

## Rule 3 — Do not use dynamic memory allocation after initialization

Avoid dynamic memory allocation after the program's initialization phase. Where dynamic allocation is used during initialization, its size and failure behavior must be controlled.

**Intent:** Avoid unpredictable memory exhaustion, fragmentation, and runtime allocation failures.

## Rule 4 — Keep functions short

Keep functions small and focused. The paper gives a limit of approximately 60 lines of code per function, with the aim of making each function understandable as a single unit.

**Intent:** Improve readability, reviewability, and the effectiveness of analysis.

## Rule 5 — Use assertions to check invariants

Use at least two assertions per function on average. Assertions must not have side effects. If an assertion can fail, the failure must lead to a defined and appropriate response; assertions must not be used as a substitute for required runtime error handling.

**Intent:** Make assumptions and invariants explicit and checkable.

## Rule 6 — Declare data objects at the smallest possible scope

Minimize the scope and lifetime of variables and other data objects. Declare each object as close as possible to its first use, and avoid unnecessarily shared or global state.

**Intent:** Reduce hidden dependencies and make data flow easier to reason about.

## Rule 7 — Check function return values and validate parameters

Every caller must check the return value of each non-void function, unless intentionally and explicitly documented otherwise. Every function must validate the values of parameters it receives, to the extent appropriate for its contract.

**Intent:** Prevent errors from being silently ignored and prevent invalid inputs from propagating.

## Rule 8 — Restrict the use of the preprocessor

Limit preprocessor use to header-file inclusion and simple macro definitions. Avoid token-pasting, variadic or recursive macros, and complicated conditional compilation. Keep conditional compilation to a minimum.

**Intent:** Keep the source code visible and understandable to compilers, static analyzers, and reviewers.

## Rule 9 — Restrict pointer use

Do not use more than one level of pointer dereferencing. Do not use function pointers.

**Intent:** Reduce indirection and make data access and control flow easier to analyze.

## Rule 10 — Compile with the highest warning level and use static analysis

Compile with the compiler's highest practical warning level from the beginning of development. Resolve all warnings rather than suppressing them without justification. Use at least one static source-code analyzer regularly (the paper calls for daily analysis), and aim for zero reported warnings.

**Intent:** Detect defects early and continuously, rather than relying only on runtime tests.

---

## Applying these rules to a project

The ten rules above summarize the original Power of 10 guidance; they are not, by themselves, a project-specific compliance claim. Before applying them to this repository—especially to C++ code—each rule should be reviewed for applicability, interpretation, exceptions, and the verification method. Any adaptation should be documented separately and must not be presented as wording from the original paper.

## References

1. Gerard J. Holzmann, *The Power of 10: Rules for Developing Safety-Critical Code* (NASA/JPL, June 2006): https://web.eecs.umich.edu/~imarkov/10rules.pdf
2. Wikipedia overview: https://en.wikipedia.org/wiki/The_Power_of_10:_Rules_for_Developing_Safety-Critical_Code
3. Community-maintained examples and adaptations (not an official NASA repository): https://github.com/Vhivi/Powerof10-NASA
