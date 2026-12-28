# Memory placement: the decision model

Status: built. 2026-12-28. Base: 97012088. Answers [memory-placement-requirements.md](memory-placement-requirements.md) (M1 to M6, W1 to W4, S1 to S6). Two rounds of adversarial review; the second charged no element, and its four findings are answered here.

## The model

The unit of decision is one declaration: a member, a local or a static. Objects exist only at run time, so a rule about objects could not be checked in the source (M4). A rule about types alone could not tell a `Vec` local from a `Vec` that others point into.

Take the first rule that matches.

| Rule | Property of the declaration | Mechanism | Declared as | Storage returns |
|---|---|---|---|---|
| P1 | Another owner stores the bytes and outlives the use | none: a view | `std::string_view`, `std::span`, a handle, a pointer to const | with that owner |
| P2 | One object whose type is complete here and not recursive | the holder | a plain member, local or static | with the holder |
| P3 | One object, alone or as a list element, whose type is incomplete, erased or recursive here | shared stack | `std::unique_ptr<T>`; `Function` for a callable, which stays in the holder up to 32 bytes | with the shared stack's owner |
| P4 | Run-time size, and one of: an element's address is kept across growth; an element cannot move; a slot is read before it is written and must read as zero; one store holds the blocks of many holders | own tile | `StableVec`, `PackedStore`, `StringPool`, `Arena32`, `IdArray32`, `NodeIdMap32`, `IdBitSet`, `RobinHoodIndex` | with the container |
| P5 | Text under construction | the holder, then own tile | `Buf` | with the `Buf` |
| P6 | Any other run-time size | shared stack; own tile from the spill limit | `Vec`, `SortedIdVec`, `SortedPairVec` | below the limit with the shared stack's owner; above it with the container |

The table is total: P2 and P3 take every single object, and P6 takes every run-time size that P4 and P5 do not. Which type a P4 site uses follows from the element: variable-size records, fixed-size elements, text, or values keyed by an id.

Two rules restrict use:

- In a loop that the input does not bound, the buffer that each iteration needs is declared outside the loop, or kept by the callee, and reused (S5).
- An object that the allocation path itself uses is a static that is never destroyed (S6), as the shared stack in `bump_alloc.cpp` is.

`std::make_unique` and the framework therefore meet at P3 only: an object that its holder cannot lay out. A P3 object is smaller than the spill limit, because `operator delete` does not return a spilled tile. The largest today is `BuildContext::Impl`, 6528 bytes.

## Parameters the adopter supplies

| Parameter | Putup's value |
|---|---|
| Owner of the shared stack | the process (allowed by W2) |
| Spill limit | 16 KiB (tiled-data-stacks.md, D10) |
| The container types in the "Declared as" column | putup's |

An adopter without W2 gives the shared stack a shorter-lived owner, such as one request, and the stack returns whole when that owner ends. `tiled` offers `Tile`, `Stack` and `PackedStore`. It offers no process-wide heap; the shared stack and `operator new` stay on the client's side, as `mem/bump_alloc` does now.

## Verdicts for putup

Sites that stay as they are:

| Site | Rule | Note |
|---|---|---|
| `BuildContext::Impl`, `Scheduler::Impl`, `MappedFile::Impl` | P3 | hidden types |
| Dependency scanners in the registry | P3 | erased type; at most one object for each scanner kind |
| `Function` | P3 | a callable above 32 bytes stays on the shared stack. The input bounds their number, so S5 holds |
| `Statement` nodes in the AST | P3 | recursive: a `Conditional` holds lists of `Statement`. 182 nodes, 61152 bytes in `putup parse`. The measurement under Alternatives confirms the rule |
| `Index::files_`, `commands_`, `edges_`, `entry.hpp:250-252` | P6 | sequences with one holder each; above the spill limit each has a tile of its own |

Sites that change:

| ID | Site | At the base | Verdict |
|---|---|---|---|
| C1 | `poll_fds`, `process-posix.cpp:475`, and `pfds`, `scheduler.cpp:915` | `new[]` above 64 descriptors at every wakeup, never returned; `pfds` is built again in each iteration | S5: `poll_fds` keeps its spill buffer, as its pair `process-win32.cpp:496` does. `pfds` moves out of the wait loop |
| C2 | `JobSlot[]`, `scheduler.cpp:812` | `new[]`; from 2 slots it spills to a tile that never returns | P4: `StableVec<JobSlot>`. A slot cannot move, because it holds two `Buf`. The reservation is sized from the slot count, because 1 GiB holds only 127704 slots |
| C3 | `std::queue`, `scheduler.cpp:396` and `:802`; `std::stack`, `topo.cpp:122` | `std::deque` storage through `operator new` | P6: `Vec`, as `STYLE.md:17` asks. The queues keep first-in, first-out order with a read position beside the `Vec`, which has no front pop |
| C4 | `Index::edges_from`, `edges_to`, `entry.cpp:190` | copies a slice into a new `Vec` of pointers for each query | P1: a view over the arena slice. S4 obliges each of the 8 call sites not to rebuild or extend the index while it iterates |
| C5 | `DESIGN.md:268-270` and `:274` | says that stored pointers across growth are unrepresentable, and that the heap probes 4 GiB and halves | The first holds for a `Region` only, because `Vec` moves its elements. The second is obsolete since the declared layout |

One class of site stays outside the model. The Windows code in `hash.cpp`, `file_io-win32.cpp` and `process-win32.cpp` builds `std::wstring` values for the wide-character API. P5 gives them a `Buf`, but no wide `Buf` exists, so they stay and the check lists the three files. Each value is one path, command line or environment block.

C4's result is a `std::views::transform` over the arena slice, so it adds no type. It reads the index at each step, so it does not outlive the index or survive a move of it.

## The check

`make placement` (`.github/scripts/placement`) checks `src/` and `include/`:

1. `bump_alloc`, `bump_try_extend`, `bump_try_pop` and `process_pool` appear only in `mem/`, the container and `operator new` files that use them today, and the `CommandStore` initializer in `dag.hpp` (S3).
2. No `new` expression except placement `new`, no `delete` expression, no `make_unique<T[]>`, and no direct call to `operator new` or `malloc`.
3. `unique_ptr` and `make_unique` appear only for the types in a list; each entry is a P3 type. A file that calls `make_unique<T>` holds a `static_assert` that keeps `T` below the spill limit.
4. No owning standard container (`std::vector`, `std::string`, `std::deque`, `std::queue`, `std::stack`, `std::map` and the like), except `std::wstring` in the three Windows files.

## Evidence

Measured 2026-12-28 on macOS arm64 with a scratch build of 97012088 that adds counters to `bump_alloc.cpp`; self-host tree.

| Workload | Heap top at exit | Blocks returned from the top | Blocks buried when released | Bytes buried |
|---|---|---|---|---|
| `putup parse` | 575408 | 3603 | 6571 | 481213 |
| clean build | 2884564 | 15284 | 9151 | 2784537 |
| null build | 701824 | 4943 | 7995 | 607532 |
| header-edit rebuild | 4209932 | 263165 | 258288 | 4110032 |

A release that is not at the top does not return storage, so S1 names the end of the stack's owner as the return point. Holding at most 4.1 MB of dead data until exit is the price that M6 accepts for having no bookkeeping.

C1, 40 jobs that each print a line every 20 ms:

| Parallel jobs | Descriptors | Lines per job | Heap top at exit |
|---|---|---|---|
| 30 | 60 | 10 | 160260 |
| 30 | 60 | 80 | 160260 |
| 40 | 80 | 10 | 731916 |
| 40 | 80 | 80 | 4540028 |

The growth comes from `poll_fds`. At 30 jobs `pfds` returns in every iteration; it moves because S1 forbids a rule that relies on that.

C4: a header-edit rebuild makes 521856 allocations, and 248904 of them, 1992400 bytes, are `Vec<EdgeEntry const*>`. The loop in `reachable_from_producers` (`cmd_build.cpp:880`) pushes to its queue while such a vector is live, which can bury it.

## Alternatives rejected

| Alternative | Fails |
|---|---|
| Free lists on the shared stack, so that any block returns when its owner dies | M6: run-time bookkeeping on every release, to recover at most 4.1 MB in the measured runs |
| Scope marks that rewind the shared stack | M1: a value moved out of the scope becomes a use after release, and the C++ compiler does not check it |
| A tile for every `Vec` | D10 settled this: small blocks waste committed memory |
| `Vec<Statement>` by value | M6: prototyped. In two runs on one tree, `putup parse` copied 164772 → 228228 bytes and the heap top rose 631456 → 678512. That tree had changed since the table above, so compare only this pair |
| No `unique_ptr` at all | M6 (less code): the hidden types would need full definitions in headers or new storage types, and no fault or return point changes |
| Constant scanner objects; returning `Function` blocks early | no requirement asks for either |

## Residuals

No tool checks these; they are review questions.

- S4: whether a pointer or view is used after its container moved or overwrote the data. ASan reports it only when the old block's tile returned.
- P1: whether the owner outlives the view.
- C2: the unit-test binary uses the C++ library's `operator new`, so no test observes that the slot tile returns. The check rejects the `new[]`.
- The check reads text, not types. Two nested types with one name in one file, such as `Impl`, share one `static_assert`.
- P4 against P6: whether an address is kept across growth.
- P3: whether a type is recursive. `Statement` is the only one that P3 covers today.
- S5: whether the input bounds a loop. The scheduler's wait loop is the one known case.
- S6: whether code uses a static after its destruction. `global_pool()` (`global_pool.cpp:11`) is a static with a destructor, and its users after `main` are not checked.

The measurements cover one tree on one platform. The generality of the property list (M5) is untested until a second program adopts the model.
