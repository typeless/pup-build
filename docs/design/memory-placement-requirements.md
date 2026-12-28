# Memory placement: problem, requirements, specification

Status: settled by the maintainer on 2026-12-28, under the project owner's delegation. Base: 97012088. The design that answers this file is [memory-placement.md](memory-placement.md). The requirements of the `tiled` framework itself (R0 to R16) stay in [tiled-data-stacks.md](tiled-data-stacks.md); this file covers the question they leave open: which mechanism a piece of data uses.

## Problem

Putup mixes several memory mechanisms: `std::make_unique`, `new[]`, `Vec` on the shared heap, `Region` tiles, packed records. No rule says which one a piece of data uses, so each site follows habit. Three harms follow: faults are possible, some memory is not reclaimed, and a reader cannot predict a placement.

## Intent

Give a model that selects the mechanism, so that a decision can be justified from stated premises and checked by a tool. The model belongs to a framework that other programs can adopt.

## Requirements

In order of precedence. When two conflict, the earlier one wins.

- **M1, no placement faults.** The choice of mechanism introduces none of these: use after release, double release, release with a wrong size, a stale pointer after data moves or is overwritten. A fault is in scope only if the choice of mechanism changes whether it can occur; an index past the end and a read of unwritten memory can occur under every mechanism, so they are out of scope.
- **M2, reclamation at a named point.** The storage of each datum returns to its grantor no later than the end of an owner that the source names. The storage a program holds does not grow with the number of repetitions of a loop that its input does not bound.
- **M3, predictable placement.** A reader knows the placement of a datum from its declaration.
- **M4, justified and checked.** Each decision follows from properties of the data that the source shows. A tool checks conformance wherever the source text is enough to decide it; what no tool checks is listed.
- **M5, general.** The model states no fact that only putup has. Such a fact is a parameter that the adopter supplies.
- **M6, measured cost.** The model adds no run-time bookkeeping (R16 f) and is judged on measured memory traffic (R14). Among mechanisms that meet M1 to M5, the order is: fewer bytes copied, then less memory held, then less code.

## World assumptions

| ID | Statement | Kind | Evidence |
|---|---|---|---|
| W1 | One thread uses a `Pool` and its stacks | premise for every adopter | putup: no thread, mutex or atomic in `src/` or `include/` (tiled-data-stacks.md, Facts at the base) |
| W2 | The program ends after a bounded amount of input | parameter; true of putup | putup runs one command and exits |
| W3 | Allocation happens before `main` and after static destruction | property of the platform | R7 |
| W4 | Each datum has one owner, and the owner's life ends at a scope exit or at process exit | premise for every adopter; true of putup | no `shared_ptr`; inventory of the 13 `make_unique` and 2 `new[]` sites |

W4 puts shared ownership outside the model. An adopter that needs it gives the shared datum one owner that outlives every user.

## Specification

"Grantor" is the party that hands out a resource: the pool grants tiles, a stack grants byte ranges in its tile, the operating system grants committed pages.

- **S1.** Every datum that has storage lies in exactly one of: its holder, a tile of its own, or a stack shared with other data. Its storage returns when the holder, the tile's owner, or the stack's owner ends. An earlier return from a shared stack is an optimization on which no reader and no other rule relies.
- **S2.** The decision is a total function of the declaration's properties, and each declared type names one mechanism.
- **S3.** Only container implementations call an operation that releases storage by address and size.
- **S4.** A pointer, reference or view into a container is not used after an operation of the container that can move or overwrite what it points to.
- **S5.** The storage that a loop takes from a shared stack is bounded by the input, not by the number of iterations. A buffer that each iteration needs is therefore reused.
- **S6.** Storage that code uses before `main` or after static destruction has an owner that is never destroyed.

## Why the specification gives the requirements

| Requirement | Follows from |
|---|---|
| M1, double release and wrong size | S3: the address and the size come from the container's own fields, in a few files that tests cover |
| M1, use after release | S1 and S6: storage outlives the holder's scope only under an owner that the source names; W4 excludes a second owner. A view that outlives its owner is not excluded by S1 and is a listed residual |
| M1, stale pointer | S4 |
| M2, named point | S1 |
| M2, unbounded loops | S5 |
| M3 | S2: the declared type names the mechanism, so a reader does not need the properties |
| M4 | S2 gives each decision its reason. Some properties are about use, not about the declaration text; no tool decides those, and the design lists them |
| M5 | W1 and W4 are stated as premises, W2 as a parameter |
| M6 | not implied; it is measured for each change |
