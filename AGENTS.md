# Design guidance

Use the [HOSQ design principles](docs/design-principles.md) to evaluate changes.

- Derive types and optimizations from the transformation the user specifies. Ask for each choice only once.
- Keep composition and execution in the core, transformation semantics in the pipeline, and wire-format knowledge in readers and writers.
- Express transformations as replaceable steps. Let a backend specialize any contiguous sequence and omit redundant work while preserving accepted inputs, results, errors, and the order and effects of user-defined steps.
- Keep a pipeline usable across all formats and backends that can express its transformation.

# C++ source layout

- Place all `#include` directives at the top of each source file and header, before any declarations or definitions.
