# HOSQ design principles

1. **Minimal specification.** Users state each choice that determines a transformation once, and implementations use everything that follows from those choices to optimize execution.
2. **Types follow transformations.** The steps that interpret, validate, and store a value determine its resulting type.
3. **Boundaries of responsibility.** The core provides composition and execution, the pipeline defines what the transformation means, and readers and writers handle the wire format.
   - Keep each format's `reader.hh` and `writer.hh` self-contained. Similar code may stay in multiple formats when that keeps responsibility clear, especially for performance-sensitive paths that need independent tuning.
4. **The pipeline rule.** A transformation is a sequence of replaceable steps.
   - **Local specialization.** An implementation may replace any contiguous sequence of steps with a specialized operation, and the core must allow it to skip any work that operation makes unnecessary.
   - **Preservation of meaning.** A replacement must accept the same inputs and preserve results, errors, and the observable effects of user-defined steps, including their order.
5. **One successful path, as many cold paths as needed.** Keep one path for successful inputs so the hot path stays fast. Use as many cold paths as needed for error classification, diagnostic reconstruction, and recovery. This must not remove required validation or change observable failure behavior.
6. **Interchangeable formats and backends.** Users can switch formats or backends with the same pipeline whenever both can express the transformation it defines.
