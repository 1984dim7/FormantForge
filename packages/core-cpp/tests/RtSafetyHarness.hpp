#pragma once

#include <atomic>
#include <cstdlib>
#include <new>

namespace ff::test {

inline thread_local bool g_rtGuardActive = false;
inline std::atomic<size_t> g_rtAllocCount{0};
inline std::atomic<size_t> g_rtFreeCount{0};

struct ScopedRtGuard {
    ScopedRtGuard() noexcept {
        g_rtAllocCount.store(0, std::memory_order_relaxed);
        g_rtFreeCount.store(0, std::memory_order_relaxed);
        g_rtGuardActive = true;
    }
    ~ScopedRtGuard() noexcept {
        g_rtGuardActive = false;
    }
    size_t allocs() const noexcept { return g_rtAllocCount.load(std::memory_order_relaxed); }
    size_t frees() const noexcept { return g_rtFreeCount.load(std::memory_order_relaxed); }
};

} // namespace ff::test

void* operator new(std::size_t sz) {
    if (ff::test::g_rtGuardActive) {
        ff::test::g_rtAllocCount.fetch_add(1, std::memory_order_relaxed);
    }
    if (sz == 0) sz = 1;
    void* p = std::malloc(sz);
    if (!p) throw std::bad_alloc();
    return p;
}

void operator delete(void* ptr) noexcept {
    if (ff::test::g_rtGuardActive && ptr != nullptr) {
        ff::test::g_rtFreeCount.fetch_add(1, std::memory_order_relaxed);
    }
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    if (ff::test::g_rtGuardActive && ptr != nullptr) {
        ff::test::g_rtFreeCount.fetch_add(1, std::memory_order_relaxed);
    }
    std::free(ptr);
}

void* operator new[](std::size_t sz) {
    return ::operator new(sz);
}

void operator delete[](void* ptr) noexcept {
    ::operator delete(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
    ::operator delete(ptr);
}
