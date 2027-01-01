// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Pup authors

#include "catch_amalgamated.hpp"
#include "tiled/layout.hpp"
#include "tiled/platform.hpp"
#include "tiled/space_storage.hpp"
#include "tiled/stack.hpp"
#include "tiled/tile.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <random>
#include <utility>
#include <vector>

using tiled::Stack;
using tiled::Tile;

namespace {

constexpr auto stack_layout = tiled::Layout {
    .root_log2 = 47,
    .image_nodes = { { 0, 33 }, { std::uint64_t { 1 } << 46, 46 } },
    .base = std::uint64_t { 0x3100'0000'0000 },
    .pool_log2 = 30,
    .heap_log2 = 26,
    .min_tile_log2 = 24,
};

constinit tiled::SpaceStorage<stack_layout> stack_space; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

constexpr auto TILE_LOG2 = std::uint8_t { 24 };
constexpr auto TILE_BYTES = std::size_t { 1 } << TILE_LOG2;

auto fresh_stack() -> Stack
{
    return Stack { Tile::acquire(stack_space.pool(), TILE_LOG2) };
}

auto round_up_to_page(std::size_t n) -> std::size_t
{
    auto const page = tiled::page_size();
    return (n + page - 1) / page * page;
}

} // namespace

TEST_CASE("Stack starts empty over the whole tile", "[tiled][stack]")
{
    auto const stack = fresh_stack();
    REQUIRE(stack.top() == 0);
    REQUIRE(stack.committed() == 0);
    REQUIRE(stack.reserved() == TILE_BYTES);
    REQUIRE(reinterpret_cast<std::uintptr_t>(stack.base()) % TILE_BYTES == 0);
}

TEST_CASE("Stack push returns usable committed memory at the cursor's offset", "[tiled][stack]")
{
    auto stack = fresh_stack();
    auto const page = tiled::page_size();

    auto* const first = static_cast<std::byte*>(stack.push(10, 8));
    REQUIRE(first == stack.base());
    auto* const second = static_cast<std::byte*>(stack.push(page, 64));
    REQUIRE(second == static_cast<std::byte*>(stack.base()) + 64);
    REQUIRE(stack.top() == 64 + page);
    REQUIRE(stack.committed() == round_up_to_page(64 + page));

    std::memset(first, 0x11, 10);
    std::memset(second, 0x22, page);
    REQUIRE(second[page - 1] == std::byte { 0x22 });
}

TEST_CASE("Stack extend_top and pop_top move only the top block", "[tiled][stack]")
{
    auto stack = fresh_stack();
    auto* const below = stack.push(100, 8);
    auto* const top = stack.push(100, 8);

    REQUIRE_FALSE(stack.extend_top(below, 100, 200));
    REQUIRE(static_cast<std::byte*>(top) == static_cast<std::byte*>(below) + 104);
    stack.pop_top(below, 100);
    REQUIRE(stack.top() == 204);

    auto const page = tiled::page_size();
    REQUIRE(stack.extend_top(top, 100, 3 * page));
    REQUIRE(stack.committed() == round_up_to_page(104 + 3 * page));
    static_cast<std::byte*>(top)[3 * page - 1] = std::byte { 0x33 };

    REQUIRE_FALSE(stack.extend_top(top, 3 * page, TILE_BYTES));
    stack.pop_top(top, 3 * page);
    REQUIRE(stack.top() == 104);
}

TEST_CASE("Stack refuses extend_top and ignores pop_top for a pointer outside its tile", "[tiled][stack]")
{
    auto stack = fresh_stack();
    auto* const block = static_cast<std::byte*>(stack.push(100, 8));
    auto* const below = block - 8;
    auto* const above = block + TILE_BYTES;

    REQUIRE_FALSE(stack.extend_top(below, 108, 200));
    REQUIRE_FALSE(stack.extend_top(above, 0, 8));
    stack.pop_top(below, 108);
    stack.pop_top(above, 0);
    REQUIRE(stack.top() == 100);
}

TEST_CASE("Stack decommit_above returns pages that read as zero when committed again", "[tiled][stack]")
{
    auto stack = fresh_stack();
    auto const page = tiled::page_size();
    auto* const block = static_cast<std::byte*>(stack.push(4 * page, 8));
    std::memset(block, 0x44, 4 * page);
    stack.pop_top(block, 4 * page);

    stack.decommit_above(page);
    REQUIRE(stack.committed() == page);

    auto* const again = static_cast<std::byte*>(stack.push(4 * page, 8));
    REQUIRE(again == block);
    REQUIRE(again[0] == std::byte { 0x44 });
    REQUIRE(again[page] == std::byte { 0 });
    REQUIRE(again[4 * page - 1] == std::byte { 0 });
}

TEST_CASE("Stack returns its tile when destroyed", "[tiled][stack]")
{
    void* base = nullptr;
    {
        auto const stack = fresh_stack();
        base = stack.base();
    }
    auto const again = fresh_stack();
    REQUIRE(again.base() == base);
}

// NOLINTBEGIN(bugprone-use-after-move)

TEST_CASE("A moved-from Stack reaches no tile", "[tiled][stack]")
{
    auto source = fresh_stack();
    auto* const block = source.push(64, 8);
    auto const moved = Stack { std::move(source) };

    REQUIRE(moved.base() == block);
    REQUIRE(moved.top() == 64);
    REQUIRE(source.base() == nullptr);
    REQUIRE(source.top() == 0);
    REQUIRE(source.committed() == 0);
    REQUIRE(source.reserved() == 0);
    REQUIRE_FALSE(source.extend_top(block, 64, 128));
    REQUIRE_FALSE(source.extend_top(source.base(), 0, 1));
}

// NOLINTEND(bugprone-use-after-move)

TEST_CASE("Stack keeps the bytes of every live block over random sequences", "[tiled][stack]")
{
    struct Block {
        std::byte* at;
        std::size_t bytes;
        std::byte fill;
    };
    auto rng = std::mt19937 { 20270101 };
    auto stack = fresh_stack();
    auto blocks = std::vector<Block> {};
    auto const pages = [&] { return 1 + (rng() % (3 * tiled::page_size())); };

    for (auto step = 0; step < 4000; ++step) {
        auto const choice = blocks.empty() ? 0 : rng() % 6;
        if (choice <= 1 && blocks.size() < 64) {
            auto const bytes = pages();
            auto const align = std::size_t { 1 } << (rng() % 13);
            auto* const at = static_cast<std::byte*>(stack.push(bytes, align));
            REQUIRE(reinterpret_cast<std::uintptr_t>(at) % align == 0);
            blocks.push_back({ at, bytes, static_cast<std::byte>(rng()) });
            std::memset(at, static_cast<int>(blocks.back().fill), bytes);
        } else if (choice == 2) {
            auto const bytes = pages();
            auto& top = blocks.back();
            auto const ends_at_top = top.at + top.bytes == static_cast<std::byte*>(stack.base()) + stack.top();
            REQUIRE(stack.extend_top(top.at, top.bytes, bytes) == ends_at_top);
            if (ends_at_top) {
                top.bytes = bytes;
                std::memset(top.at, static_cast<int>(top.fill), bytes);
            }
        } else if (choice == 3 && blocks.size() > 1) {
            auto const& under = blocks[blocks.size() - 2];
            REQUIRE_FALSE(stack.extend_top(under.at, under.bytes, under.bytes + 1));
            stack.pop_top(under.at, under.bytes);
        } else if (choice == 4) {
            stack.decommit_above(0);
        } else if (!blocks.empty()) {
            stack.pop_top(blocks.back().at, blocks.back().bytes);
            blocks.pop_back();
        }
        for (auto const& block : blocks) {
            REQUIRE(block.at[0] == block.fill);
            REQUIRE(block.at[block.bytes - 1] == block.fill);
        }
    }
}
