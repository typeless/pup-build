// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Pup authors

#include "tiled/platform.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#    include <windows.h>
#else
#    include <sys/mman.h>
#    include <unistd.h>
#endif

namespace tiled {

#ifdef _WIN32

auto page_size() -> std::size_t
{
    auto info = SYSTEM_INFO {};
    ::GetSystemInfo(&info);
    return info.dwPageSize;
}

auto reserve_at(void* address, std::size_t bytes) -> bool
{
    return ::VirtualAlloc(address, bytes, MEM_RESERVE, PAGE_NOACCESS) == address;
}

auto commit(void* address, std::size_t bytes) -> void
{
    if (::VirtualAlloc(address, bytes, MEM_COMMIT, PAGE_READWRITE) == nullptr) {
        std::abort();
    }
}

auto decommit(void* address, std::size_t bytes) -> void
{
    if (::VirtualFree(address, bytes, MEM_DECOMMIT) == 0) {
        std::abort();
    }
}

#else

auto page_size() -> std::size_t
{
    return static_cast<std::size_t>(::getpagesize());
}

auto reserve_at(void* address, std::size_t bytes) -> bool
{
    auto* const placed = ::mmap(address, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (placed != address && placed != MAP_FAILED) {
        ::munmap(placed, bytes);
    }
    return placed == address;
}

auto commit(void* address, std::size_t bytes) -> void
{
    if (::mprotect(address, bytes, PROT_READ | PROT_WRITE) != 0) {
        std::abort();
    }
}

auto decommit(void* address, std::size_t bytes) -> void
{
    if (::mmap(address, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1, 0) != address) {
        std::abort();
    }
}

#endif

auto fatal(char const* message, std::size_t length) -> void
{
    std::fwrite(message, 1, length, stderr);
    std::fputc('\n', stderr);
    std::abort();
}

} // namespace tiled
