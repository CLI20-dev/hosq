#import "press.typ": *
#show: edition.with("01","Higher-order schema queries","Higher-order schema queries in C++20")
#show heading: set block(sticky:true)
#show raw.where(block:true): set block(breakable:false)
#opener(date:[14 December 2026])[01][Higher-order schema queries in C++20][A schema in HOSQ specifies a transformation as a sequence of C++20 operations. The library derives the destination type from the storing operation and tracks the possibility of a failed match through nested operations. Overload resolution determines whether the complete sequence can execute with const access to the reader. Examples of ordered choice and overload selection demonstrate why equivalent implementations must preserve the selected alternative and the observable effects of user code in addition to the stored value.]

= 1   Introduction
The type `std::uint64_t` specifies the range of representable station identifiers. A protocol may represent the identifier 42 as the JSON number `42`, the string `"42"`, or either form. The storage type leaves the accepted representations, the validity of zero and the treatment of an absent identifier unspecified.

These properties belong to the transformation from input to application data. When a decoder forms part of a larger operation, its failure semantics also affect the enclosing operation. A failed test on a single item may invalidate an entire array or cause the decoder to try an alternative interpretation of that array.

HOSQ represents a transformation as a pipeline of operations. The application specifies the interpretation of the input and the storage policy. The core derives the types and invocation requirements of the composition from the signatures and storage declarations of its constituent operations.

= 2   Motivation
In the following protocol, the key `station` identifies a required unsigned integer. The corresponding C++ member is named `id`.

```
struct Reading {
  hosq::Field<"station", hosq::types::Uint64> id;
};
```

The first argument of `Field` specifies the external key. The second, `hosq::types::Uint64`, selects the conversion and storage operations for an unsigned 64-bit integer and the corresponding encoder. The conversion supplies the type consumed by the store, so the field declaration specifies the numeric type only once.

A protocol that reserves zero requires an additional check between conversion and storage. The check restricts the accepted inputs without changing the destination type. Its result must also distinguish a validation error from a failed match. A validation error reports a violation of the field constraint. A failed match permits an enclosing ordered choice to evaluate another candidate.

= 3   Design principles
*Minimal specification.* The application specifies each independent choice once. The external key `station` requires an explicit declaration. The type of a vector of station identifiers follows from the item decoder and the collection policy.

*Types follow transformations.* The result of each operation determines the input available to its successor. The storing operation maps its input type to a destination type. Intermediate values may therefore differ in type from the stored result.

*Division of responsibility.* The core composes and invokes operations. The pipeline specifies their meaning and order. A reader recognizes a value in a particular representation, and a writer emits that representation. For example, the JSON reader recognizes the end of a number, while the selected conversion determines the requested integer range.

*Local specialization.* A backend may replace any contiguous sequence of operations with an implementation that preserves the accepted inputs, results, errors and observable effects of user code, including their order. Intermediate computations may be omitted under the same condition.

= 4   Pipeline composition
A higher-order operation takes another operation as an argument. In the array decoder below, the collection operation takes an item decoder as its argument. The item decoder determines both the element type and the conditions under which the entire array matches.

Rule $A$ accepts integer arrays whose elements all equal one. Rule $B$ accepts any integer array. The ordered choice evaluates $A$ first and evaluates $B$ on a failed match. In `[[1,1],[1,2]]`, the first array satisfies both rules and selects $A$ by precedence. The second satisfies only $B$. Each result contains the original integers and the index of the selected alternative.

== Declaration of the alternatives
The declarations use names from `hosq` and the alias `namespace t = hosq::types;`. The pipeline `integer` decodes a scalar as an `int`. The pipeline `one` extends it with a literal match.

```
constexpr auto integer = scan::scalar | decode::integer<int>;
constexpr auto one = integer | match::literal<1>;

template<auto P>
using Series = Elem<scan::array | decode::detail::collect<P> |
                    store::assign, encode::value>;
using Batch = t::Array<t::Variant<Series<one>, Series<integer>>>;
```

== Lifting a scalar test over an array
This implementation example uses the internal `decode::detail::collect` step to propagate an item mismatch to the enclosing candidate. The expression `Series<integer>` collects decoded integers. With `Series<one>`, a failed literal match on any item propagates to the enclosing array candidate. Both instantiations share the array traversal. The latter evaluates the predicate during collection.

The position of `Variant` determines the scope of the choice. In `Batch`, the alternatives are complete series, so each array has one alternative index. A variant in the item decoder would assign an index to each integer. The outer `t::Array` refers to the series retained by the document.

#block(breakable:false)[
#tab((1fr,1.18fr,1.55fr),[Expression],[Choice made],[Consequence],
[`integer`],[Scalar conversion],[The item type is `int`.],
[`one`],[Literal match],[A value other than 1 causes a failed match.],
[`Series<P>`],[Collect and assign],[The collection supplies the storage type.],
[`Batch`],[Ordered choice per array],[A successful branch has an index.])

#small[Table 1. Composition from the scalar operation to a collection of classified arrays.]
]

== Alternative identity
Both alternatives have storage type `std::vector<int>`. Type-based access to a `std::variant` requires a unique occurrence of the requested type. HOSQ selects the alternative by index, preserving the identity of the successful rule even when the storage types coincide.

== Empty input and precedence
The empty array satisfies $A$ because no item fails the literal match. It therefore selects index zero. A minimum length of one would require a separate constraint.

Reversing the alternatives preserves the set of accepted arrays. It changes the index for `[1,2]` from one to zero and eliminates evaluation of the literal predicate for all valid integer arrays. The program `example.cc` checks both orders.

= 5   Static analysis
The pipe operator constructs a `Pipeline<Fns...>` from constant action objects. Static analysis and execution use the same invocation order. For a payload `x`, the preferred expression is `f(x, ctx)`, followed by `f(x)` if the first expression is ill formed. In the absence of a payload, the corresponding expressions are `f(ctx)` and `f()`.

#block(breakable:false)[
#tab((1.03fr,1.25fr,1.46fr),[State],[Meaning],[Derivation],
[Payload],[Input to the next operation],[Selected return type after match unwrapping.],
[Storage],[Destination type],[The store’s `storage_type<Input>`.],
[Rejection],[Possibility of a failed match],[Presence of a `MatchResult` return at any step.])

#small[Table 2. Logical state of the compile-time analysis.]
]

On success, an operation returning `MatchResult<T>` supplies a value of type `T` to its successor. The enclosing pipeline retains the possibility of rejection independently of the payload type.

== Storage and terminal types
The operation `store::assign` writes to the destination and returns `void`. Its return type carries no information about the stored value. The analysis obtains the destination type from the storage declaration at the point of assignment, even when further operations follow.

A storing element decoder requires exactly one storage declaration. An encoder consumes existing storage and permits none. Intermediate pipelines within collection and matching operations may pass values to their callers without declaring storage.

== Boolean data and match results
In an array of sensor readings, `false` is a valid Boolean value. Treating it as a failed match would prevent the decoder from representing that reading. A matcher signals rejection through a distinct result type. A subsequent operation returning an ordinary value leaves the possibility of rejection unchanged.

In Section 4, `Series<one>` and `Series<integer>` have identical storage. Only the former propagates a failed literal match through `collect` to the enclosing variant.

== Reader access through the decode context
The decode context separates access to the destination from access to the reader. For a context $C$ with reader $R$, state $S$ and destination $T$, the relevant signatures through `const C&` are

```
auto reader()       const noexcept -> const R&;
auto reader_state() const noexcept -> const S&;
auto value()        const noexcept -> T&;
```

The return type `T&` permits assignment through `ctx.value()`. The other two accessors expose const references. A store can therefore write its result without requiring mutable access to the reader or its state.

== Recursive callability test
The predicate $K(P,C,X)$ denotes the callability of pipeline $P$ with context reference $C$ and initial input type $X$. The symbol $bot$ denotes the absence of a payload. For an operation $f$, $D_f(C,X)$ denotes the payload type after input projection, overload resolution and match unwrapping. A `void` return yields $bot$. If no call is well formed, $D_f$ is undefined.

$ K(f dot P,C,X) = cases(
  K(P,C,D_f(C,X)) & "if the call is well formed," ,
  "false" & "otherwise."
) $

The expression $f dot P$ denotes a leading operation followed by the suffix $P$. The empty suffix satisfies $K$. A change in context qualification can select a different overload of $f$ and hence a different input type for $P$. The recursive test accounts for this dependency at each step.

== Context qualification
Given a mutable context, `Elem::decode` selects `const C&` if $K(P, "const C&", bot)$ holds. Otherwise the pipeline must be well formed with `C&`. The selected qualification applies to the entire invocation, including operations preceding the one that requires mutable access.

The inferred property is callability through a specified interface. It requires no additional access annotation and implies no guarantee of purity. A const reader may update a cache or report errors, and a callback may modify external state.

== Observable effects of overload selection
In `context.cc`, two overloads of `Store` assign the same string and increment separate counters. For the JSON member `{"id":"text"}`, ordinary execution selects the const overload. Passing a mutable local context directly to the store would preserve the string and increment the counter for the other overload.

== Constraints imposed by subsequent operations
Two further decoders in `context.cc` convert the JSON string `"text"` to a string view. Before storage, an operation named `Tag` wraps the view in one of two distinct types and increments the corresponding counter. Its abbreviated signatures are

```
A Tag::operator()(std::string_view, const C&) const;
B Tag::operator()(std::string_view,       C&) const;
```

Both wrappers contain the same view and neither converts to the other. The final operation, `Finish`, takes a const context in every overload. The first decoder accepts either wrapper at this step. The second accepts only $B$.

== Intermediate types and callability
For a decoded view of type $X$ and context references $C_c$ (const) and $C_m$ (mutable), overload resolution yields

$ D_"Tag"(C_c,X) = A, quad D_"Tag"(C_m,X) = B. $

Table 3 gives the validity of the subsequent call to `Finish` under each qualification and the overload of `Tag` selected for execution.

#block(breakable:false)[
#tab((1.25fr,1.45fr,1.45fr,1fr),[Accepted by `Finish`],[Through $C_c$],[Through $C_m$],[Call observed],
[$A$ or $B$],[Valid for $A$],[Valid for $B$],[`Tag` → $A$],
[$B$ only],[Invalid for $A$],[Valid for $B$],[`Tag` → $B$])

#small[Table 3. An invalid call excludes a context qualification at compile time, before any input is consumed.]
]

== Limits of per-operation analysis
In the second decoder, both `Tag` and `Finish` admit calls with a const context in isolation. However, the const overload of `Tag` produces $A$, whereas `Finish` requires $B$. Only the mutable overload produces $B$. Independent flags for const access would omit this dependency.

The compiler resolves the qualification before execution. After one invocation of each decoder, the counters contain $(1,1)$. A runtime implementation that executed the const prefix before retrying the second decoder would produce $(2,1)$ for the same stored string.

The companion program `context.cc` checks both the inferred qualification and the observed calls for `Tagged<true>` and `Tagged<false>`.

= 6   Execution semantics
For the second array `[1,2]` in Section 4, the variant records the reader position at the opening bracket. Each candidate has separate storage. Candidate $A$ accepts the first integer before the second integer fails the literal match.

#block(breakable:false)[
#tab((.8fr,1fr,1.7fr),[Operation],[Input position],[Candidate state],
[Checkpoint],[Opening bracket],[No stored alternative],
[Try $A$],[After the first 1],[Prefix $[1]$ satisfies the predicate],
[Decline $A$],[At 2],[Discard the local candidate],
[Rollback],[Opening bracket],[Resume before either item],
[Try $B$],[After the bracket],[Commit `[1,2]` at index 1])
#small[Table 4. Reader position and candidate storage during the retry of `[1,2]`. The test verifies that the result retains the initial 1.]
]

== Candidate outcomes
*Acceptance.* An ordinary decoder may finish with `void`. A matching decoder must also report a match. In both cases the reader must be free of errors before the variant moves the candidate’s storage into the selected alternative.

*Rejection.* The integer 2 is valid input for the conversion but fails the literal match. This outcome permits evaluation of $B$. Reporting a validation error at the same point would change the failure semantics.

*Malformed input.* The variant retains the furthest relevant syntax error encountered during candidate evaluation. Restoring the reader position therefore preserves information needed for diagnostics.

== Checkpoint scope
The placement of the variant at the array boundary determines the checkpoint. A checkpoint at the start of the batch would repeat processing of the first array. A checkpoint at the second integer would omit the first integer from the result of $B$.

== Effects outside the reader
A callback that increments a counter before each literal test modifies state outside the reader. Restoring the reader position leaves those increments intact. For `[1,2]`, an implementation that inspected the last item first and selected $B$ directly would omit calls made during the evaluation of $A$, even if it returned the same vector.

= 7   Specialization
A specialization must preserve the observable behavior of the sequence it replaces. For a scan $S$, a conversion $D$, a range check $R$ and a user operation $U$, a replacement $F$ for the first three operations must satisfy

$ U compose R compose D compose S equiv U compose F. $

The equivalence relation $equiv$ includes accepted inputs, results, error classification and location, reader position and the order and effects of user calls. Moving $U$ ahead of $R$, for example, could expose an out-of-range value to the application even if execution subsequently failed.

== Scalar decoding and storage
For a recognized sequence of scan, decode and store operations, `StoredDecoder` invokes the following expression.

```
store_decoded<Store>(read_scalar<Scan, Decode>(ctx), ctx);
```

The scalar helper projects the scanned view through `ext::InputView` for the selected conversion. The store retains responsibility for its own errors. The specialization eliminates generic dispatch while preserving both input projection and error handling.

== Context qualification in JSON member decoding
For the overloaded store in Section 5, the JSON scalar member specialization determines the context qualification from the ordinary pipeline. It then substitutes the native `MemberInput` tag for the initial input. The resulting pipeline must remain callable under the selected qualification and have a `void` terminal type. Failure of either condition excludes the specialization.

== Input views in encoding
A writer may specialize `ext::EncodePipeline<W, P>` for a stored pipeline. An identity input view permits direct access to the original storage. For unsupported shapes, the ordinary path retains its input snapshot. Unconditional access to the original storage would bypass any transformation specified by the view.

== Differential verification
#block(breakable:false)[
#tab((1fr,1.85fr),[Test condition],[Required agreement],
[Replacement of `1` by `2`],[Candidate index and complete vector after rollback.],
[String `"1"` in an integer field],[Acceptance or rejection and any diagnostic.],
[Instrumented callback],[Number and order of observable calls.],
[Ordinary execution as reference],[Results and diagnostics, including failure location.])

#small[Table 5. Differential checks for a candidate replacement.]
]

= 8   Format independence
The complete `Reading` declaration in `example.cc` extends the station schema of Section 2 with a sequence of samples.

```
struct Reading {
  hosq::Field<"station", t::Uint64> id;
  hosq::Field<"samples", t::Array<t::Int32>> values;
};
```

The schema associates the key `station` with the member `id` independently of their spelling. The two fields may occur in either order. Omitting either field violates the schema.

The input `{"samples":[1,2],"station":3}` presents the keys in reverse declaration order. The JSON reader identifies the keys in the token stream. The schema maps each key to its destination. The example verifies that `id` contains 3.

== Alternative identity across formats
The round-trip test in `example.cc` uses the `Batch` schema of Section 4. It decodes JSON, encodes the batch as MessagePack and decodes the resulting bytes under the same schema. The test verifies the alternative indices, the first integer after rollback and equality of the two batches.

Both alternatives encode an array of integers without an explicit index. The recipient reconstructs the index by applying the ordered predicates. A recipient that reverses their order can therefore obtain a different index from identical bytes. A protocol that requires the producer’s selection to survive such a change needs an explicit discriminator.

= 9   Limitations and future work
Portability depends on the information available in each representation. A binary integer generally carries no record of the spelling of a JSON number. A predicate on that spelling is representation dependent. A predicate on the converted integer, such as exclusion of zero, applies to both representations.

Static analysis establishes callability. It cannot prove the absence of side effects in arbitrary user code or the preservation of all diagnostics by a handwritten specialization. The differential checks in Table 5 establish agreement only for the inputs examined.

== Schema projection with C++26 reflection
A possible extension would use reflection to generate ordinary C++ members from the storage types derived from a schema. The schema would retain the acceptance rules. Such a projection requires policies for member names, nested wrappers and ownership. The implementation and examples described here require only C++20.

#block(breakable:false)[
= 10   Conclusion
HOSQ derives storage and invocation requirements from the operations that define a transformation. In the station schema, the application specifies the accepted representation and any restriction on zero. The conversion and store determine the resulting C++ type. In a composed decoder, a failed item match can propagate to an enclosing alternative, and a constraint on the final store can determine the overload selected earlier in the pipeline.

These dependencies define observable requirements for specialization. Equality of the decoded vectors does not imply equality of alternative indices. Equality of the stored strings does not imply the same sequence of callback invocations. The ordinary pipeline supplies the reference behavior for both comparisons.

== Implementation and reproducibility
The C++20 examples and build commands accompany this paper in #link("https://github.com/CLI20-dev/hosq")[HOSQ] under `docs/whitepapers/`. The analysis in Section 5 follows `detail/pipeline_analysis.hh`, `context.hh` and `element.hh` under `include/hosq/`. Sections 6 and 7 follow `pipeline/variant.hh` and `supports_scalar_fast_path` in `format/json/reader.hh`. The tests in `tests/test_execution_paths.cc` verify specialization selection.

#small[This report revisits gen740’s #link("https://github.com/CLI20-dev/hosq/blob/5a6d901/docs/whitepaper.typ")[earlier paper] using the December 14 working tree. The design principles are maintained in `docs/design-principles.md`.]


]
