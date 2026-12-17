#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace microexchange::core {

inline constexpr std::size_t kCacheLineBytes = 64;

/// Bounded wait-free Single-Producer Single-Consumer (SPSC) lock-free ring buffer.
/// Producer and consumer indices live on separate cache lines to prevent false sharing.
template <typename T, std::size_t CapacityPow2>
class SpscRingBuffer {
    static_assert(CapacityPow2 >= 2 && (CapacityPow2 & (CapacityPow2 - 1)) == 0,
                  "CapacityPow2 must be a power of 2 >= 2");
    static_assert(std::is_trivially_copyable_v<T>,
                  "SpscRingBuffer element type must be trivially copyable");

public:
    SpscRingBuffer() = default;
    SpscRingBuffer(const SpscRingBuffer&) = delete;
    SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;

    [[nodiscard]] bool try_push(const T& item) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t next = (head + 1) & kMask;
        if (next == cached_tail_) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            if (next == cached_tail_) {
                return false;  // Full
            }
        }
        slots_[head] = item;
        head_.store(next, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool try_pop(T& out_item) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == cached_head_) {
            cached_head_ = head_.load(std::memory_order_acquire);
            if (tail == cached_head_) {
                return false;  // Empty
            }
        }
        out_item = slots_[tail];
        tail_.store((tail + 1) & kMask, std::memory_order_release);
        return true;
    }

    [[nodiscard]] std::size_t approx_size() const noexcept {
        const std::size_t head = head_.load(std::memory_order_acquire);
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        return (head - tail) & kMask;
    }

    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return CapacityPow2 - 1; }

private:
    static constexpr std::size_t kMask = CapacityPow2 - 1;

    alignas(kCacheLineBytes) std::atomic<std::size_t> head_{0};
    alignas(kCacheLineBytes) std::size_t cached_tail_{0};
    alignas(kCacheLineBytes) std::atomic<std::size_t> tail_{0};
    alignas(kCacheLineBytes) std::size_t cached_head_{0};
    alignas(kCacheLineBytes) std::array<T, CapacityPow2> slots_{};
};

}  // namespace microexchange::core
