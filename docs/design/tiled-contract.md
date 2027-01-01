# What `tiled` requires of its caller

Status: in force from 2027-01-01. Requirements R0–R16 are in [tiled-data-stacks.md](tiled-data-stacks.md).

Each rule below names what holds it. **Type**: breaking it does not compile. **Check**: the process stops, or the call is refused, in every build. **Written**: nothing detects it, and the reason is given. A new operation adds its rules here.

## Platform functions, supplied by the host

| Rule | Held by |
|---|---|
| `reserve_at` returns true only for exactly the requested range, and never replaces a mapping that is already there | Written: the framework cannot observe where the OS placed the range |
| `commit` returns only when the range is readable, writable, and zero where it was not committed before; `decommit` returns only when the range no longer uses memory | Written: both return nothing, so the host stops the process on failure. The tests `Stack decommit_above returns pages that read as zero when committed again` and `Tile decommits its memory when destroyed` check a host |
| `fatal` does not return | Written: it is declared `[[noreturn]]`, but a compiler only warns about a definition that returns |
| `page_size` is defined in the executable image | Written: its address is the one compared with the declared image nodes |

`test/standalone/tiled_host.cpp` is a complete host for POSIX and Windows. `make tiled-standalone` runs the framework's tests on it with no pup code.

## `Layout` and `SpaceStorage`

| Rule | Held by |
|---|---|
| The declared ranges are aligned, inside the root, and disjoint | Type: `is_valid` is a constraint of `SpaceStorage`. `Layout validity is checked at compile time` |
| The smallest tile is at least a page, the image lies in a declared node, and the OS grants the range | Check: realization stops the process |
| A space is not copied or moved | Type. `SpaceStorage can be neither copied nor moved` |
| A process has one space for each address range | Check: `reserve_at` refuses the second reservation, if the host keeps its rule |

## `Pool`

| Rule | Held by |
|---|---|
| The geometry is valid and the metadata has the matching size | Check: `make` returns nothing. `Pool construction validates its geometry once` |
| `metadata_bytes` receives a smallest size that is not above the pool size | Written: it computes the size before `make` can refuse. In a constant expression the compiler rejects it |
| The caller reserved the range that starts at `base` | Written: `Pool` is arithmetic and calls no platform function, but a tile decommits its range when it is destroyed. `SpaceStorage` meets the rule |
| The metadata is zero when `make` receives it | Written: a check or a clear would touch every page of it, 2 MiB for pup's layout, before the first allocation. `SpaceStorage` meets the rule by static storage |
| A released block is live and has the size it was acquired with | Check: `release` returns false. `Pool reports a release that does not name a live block` |
| A moved-from pool is not used | Check: it refuses every size. `A moved-from Pool refuses every acquire and release` |
| A pool stays in place and alive while a tile refers to it | Written: a tile holds the pool's address. `SpaceStorage` meets the rule, because it moves the pool once, before any tile exists |

## `Tile` and `Stack`

| Rule | Held by |
|---|---|
| A tile has one owner and returns to the pool once | Type: move-only. `Tile returns its block to the pool exactly once` |
| A push fits the tile, and its alignment is a power of two up to the tile's size | Check: the process stops. `[misuse-full-stack]`, `[misuse-over-aligned]` |
| A moved-from stack is not used | Check: push stops the process, `extend_top` refuses every growth, `base` is null. `[misuse-moved-stack]`, `A moved-from Stack reaches no tile` |
| `extend_top` and `pop_top` receive an address from `push` | Written: a stack keeps no list of its blocks. It accepts any range that ends at the top, so an address and size that cover several blocks resize or pop all of them |
| `extend_top` names a range that ends at the top | Check: returns false. `Stack extend_top and pop_top move only the top block` |
| `pop_top` names a range that ends at the top | Written: any other range is left in place and nothing is reported, because `bump_try_pop` uses it for blocks that may not be on top. The bytes stay allocated until the tile returns |
| Padding before an aligned block is not recovered when that block is popped, so the block below is no longer on top | Written: recovering it needs a header on each block |
| Memory from `push` or `extend_top` is zero only where the page was not committed before | Written: clearing it would cost a write for each byte |
| No access outside a block, after its pop, or after its stack is destroyed | Written: C++ does not check pointers. Once the tile returns, its pages are inaccessible until a later owner commits them |

## `PackedStore`

| Rule | Held by |
|---|---|
| A record is written head first, then each sequence in order, and closed once | Type for the order, `A builder accepts only the open sequence's element, in order`. Check for a builder used after `next`, `close` or a move: `[misuse-push-after-next]`, `[misuse-push-after-close]`, `[misuse-next-after-next]`, `[misuse-close-after-close]`, `[misuse-moved-builder]` |
| Parts have no padding | Type. `A packed store takes only parts without padding` |
| No other record is open or added above an unfinished one | Check: the lower builder's next claim or `close` stops the process; `push` also checks it without `NDEBUG`. The lower builder writes only inside bytes it has claimed, so no other record is damaged before the stop. `[misuse-interleaved-builds]` |
| A builder dropped while another record lies above it leaves its bytes allocated | Written: they are below a live record |
| A record and the store fit the tile, and the tile fits 32-bit offsets | Check: the process stops. `[misuse-full-store]`, `[misuse-store-above-offsets]`, `[misuse-store-above-pool]`, `A record may fill its store to the last byte` |
| The store stays in place while a builder is open | Type: a store does not move. `A packed store stays where its open builders point` |
| An index into a sequence is below its size | Written: a check would cost a comparison for each read, which R16 (f) forbids |
| The store outlives its builders and views | Written: C++ does not check lifetimes |
| An id is used only with a store of the type that made it | Type: `RecordId` is a member of its store. `A packed store takes only ids that its own type made` |
| An id is used only with the store object that made it | Written: telling two stores of one type apart needs an owner in each id or a check at each read, which R16 (f) forbids |

## Limits

The framework has no locks: one thread uses a space. Nothing checks this, because pup has one thread.

Not reached by any test: an image outside the declared nodes, a smallest tile equal to the page size, and a pool of the deepest allowed tree.
