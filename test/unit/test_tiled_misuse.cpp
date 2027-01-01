// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Pup authors

#include "catch_amalgamated.hpp"
#include "e2e_fixture.hpp"
#include "pup/mem/bump_alloc.hpp"
#include "tiled/layout.hpp"
#include "tiled/packed_store.hpp"
#include "tiled/space_storage.hpp"
#include "tiled/stack.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace {

constexpr auto misuse_layout = tiled::Layout {
    .root_log2 = 47,
    .image_nodes = { { 0, 33 }, { std::uint64_t { 1 } << 46, 46 } },
    .base = std::uint64_t { 0x3300'0000'0000 },
    .pool_log2 = 30,
    .heap_log2 = 26,
    .min_tile_log2 = 24,
};

constinit tiled::SpaceStorage<misuse_layout> misuse_space; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

constexpr auto TILE_LOG2 = std::uint8_t { 24 };

struct Head {
    std::uint32_t value;
};

using Store = tiled::PackedStore<Head, std::uint32_t, std::uint16_t>;

auto fresh_stack() -> tiled::Stack
{
    return tiled::Stack { tiled::Tile::acquire(misuse_space.pool(), TILE_LOG2) };
}

struct Misuse {
    std::string_view tag;
    std::string_view message;
};

constexpr auto INTERRUPTED = std::string_view { "tiled: a packed record's build was interrupted" };
constexpr auto PUSH_REFUSED = std::string_view { "tiled: stack push refused" };

constexpr Misuse MISUSES[] = {
    { "[misuse-moved-stack]", PUSH_REFUSED },
    { "[misuse-full-stack]", PUSH_REFUSED },
    { "[misuse-over-aligned]", PUSH_REFUSED },
    { "[misuse-moved-builder]", INTERRUPTED },
    { "[misuse-push-after-next]", INTERRUPTED },
    { "[misuse-push-after-close]", INTERRUPTED },
    { "[misuse-next-after-next]", INTERRUPTED },
    { "[misuse-close-after-close]", INTERRUPTED },
    { "[misuse-interleaved-builds]", INTERRUPTED },
    { "[misuse-full-store]", INTERRUPTED },
    { "[misuse-store-above-offsets]", "tiled: a packed store holds at most 2^32 bytes" },
    { "[misuse-store-above-pool]", "tiled: the pool has no free tile of 2^32" },
    { "[misuse-over-aligned-spill]", "fatal: a spilled allocation's alignment is not a power of two up to its tile's size" },
    { "[misuse-odd-aligned-spill]", "fatal: a spilled allocation's alignment is not a power of two up to its tile's size" },
    { "[misuse-spill-above-pool]", "fatal: the pool has no free tile for a spilled allocation" },
};

} // namespace

// NOLINTBEGIN(bugprone-use-after-move)

TEST_CASE("Pushing on a moved-from stack", "[.][misuse-moved-stack]")
{
    auto source = fresh_stack();
    auto const moved = tiled::Stack { std::move(source) };
    (void)source.push(1, 1);
}

TEST_CASE("Pushing past a stack's tile", "[.][misuse-full-stack]")
{
    auto stack = fresh_stack();
    (void)stack.push(std::size_t { 1 } << TILE_LOG2, 1);
    (void)stack.push(1, 1);
}

TEST_CASE("Pushing with an alignment above the tile's size", "[.][misuse-over-aligned]")
{
    auto stack = fresh_stack();
    (void)stack.push(1, std::size_t { 1 } << (TILE_LOG2 + 1));
}

TEST_CASE("Pushing on a moved-from builder", "[.][misuse-moved-builder]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto source = store.open(Head { 1 });
    source.push(1);
    auto const moved = std::move(source);
    source.push(2);
}

TEST_CASE("Pushing on a builder after next", "[.][misuse-push-after-next]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto first = store.open(Head { 1 });
    first.push(1);
    auto const second = std::move(first).next();
    first.push(2);
}

TEST_CASE("Pushing on a builder after close", "[.][misuse-push-after-close]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto last = store.open(Head { 1 }).next();
    last.push(1);
    (void)std::move(last).close();
    last.push(2);
}

TEST_CASE("Ending a sequence twice", "[.][misuse-next-after-next]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto first = store.open(Head { 1 });
    auto const second = std::move(first).next();
    auto const third = std::move(first).next();
}

TEST_CASE("Closing a record twice", "[.][misuse-close-after-close]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto last = store.open(Head { 1 }).next();
    (void)std::move(last).close();
    (void)std::move(last).close();
}

// NOLINTEND(bugprone-use-after-move)

TEST_CASE("Closing a record under a later record", "[.][misuse-interleaved-builds]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto under = store.open(Head { 1 }).next();
    auto over = store.open(Head { 2 }).next();
    (void)std::move(over).close();
    (void)std::move(under).close();
}

TEST_CASE("Building a record past its store's tile", "[.][misuse-full-store]")
{
    auto store = Store { misuse_space.pool(), TILE_LOG2 };
    auto ids = store.open(Head { 1 });
    for (auto i = std::uint32_t { 0 }; i < (std::uint32_t { 1 } << (TILE_LOG2 - 2)); ++i) {
        ids.push(i);
    }
}

TEST_CASE("Making a store larger than its offsets reach", "[.][misuse-store-above-offsets]")
{
    auto const store = Store { misuse_space.pool(), 33 };
}

TEST_CASE("Making a store larger than its pool", "[.][misuse-store-above-pool]")
{
    auto const store = Store { misuse_space.pool(), 32 };
}

TEST_CASE("Spilling an allocation with an alignment above its tile's size", "[.][misuse-over-aligned-spill]")
{
    (void)pup::mem::bump_alloc(pup::mem::SPILL_BYTES, std::size_t { 1 } << 26);
}

TEST_CASE("Spilling an allocation with an alignment that is not a power of two", "[.][misuse-odd-aligned-spill]")
{
    (void)pup::mem::bump_alloc(pup::mem::SPILL_BYTES, 3);
}

TEST_CASE("Spilling an allocation larger than the address space", "[.][misuse-spill-above-pool]")
{
    (void)pup::mem::bump_alloc(~std::size_t { 15 }, 16);
}

TEST_CASE("Each misuse stops the process and names its cause", "[tiled][e2e]")
{
    auto f = pup::test::E2EFixture { "glob_mixed_space" };

    for (auto const& misuse : MISUSES) {
        auto result = f.run(pup::test::test_executable(), { std::string { misuse.tag } });

        INFO(misuse.tag << " stderr: " << result.stderr_output);
        CHECK(result.exit_code != 0);
        CHECK(result.stderr_output.find(misuse.message) != std::string::npos);
    }
}
