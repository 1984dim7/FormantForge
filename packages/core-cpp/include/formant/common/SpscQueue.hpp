#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace ff {

// Lock-free Single-Producer Single-Consumer ring buffer (power-of-2 capacity).
template <typename T, size_t Capacity>
class SpscQueue {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of 2");

public:
    bool push(const T& item) noexcept {
        const size_t w = writeIdx_.load(std::memory_order_relaxed);
        const size_t next = (w + 1) & (Capacity - 1);
        if (next == readIdx_.load(std::memory_order_acquire)) {
            return false; // full
        }
        buffer_[w] = item;
        writeIdx_.store(next, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept {
        const size_t r = readIdx_.load(std::memory_order_relaxed);
        if (r == writeIdx_.load(std::memory_order_acquire)) {
            return false; // empty
        }
        out = buffer_[r];
        readIdx_.store((r + 1) & (Capacity - 1), std::memory_order_release);
        return true;
    }

    void clear() noexcept {
        readIdx_.store(writeIdx_.load(std::memory_order_acquire), std::memory_order_release);
    }

private:
    alignas(64) std::atomic<size_t> writeIdx_{0};
    alignas(64) std::atomic<size_t> readIdx_{0};
    std::array<T, Capacity> buffer_{};
};

} // namespace ff
