#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace microexchange::core {

inline constexpr std::uint32_t kNullIndex = std::numeric_limits<std::uint32_t>::max();

/// Contiguous preallocated slab pool with an intrusive O(1) free list.
/// Allocates memory exclusively during construction so hot-path operations
/// perform zero heap allocations.
template <typename T>
class SlabPool {
public:
    explicit SlabPool(std::size_t capacity)
        : slots_(capacity), next_free_(capacity), capacity_(capacity) {
        reset();
    }

    void reset() noexcept {
        allocated_count_ = 0;
        if (capacity_ == 0) {
            free_head_ = kNullIndex;
            return;
        }
        free_head_ = 0;
        for (std::size_t i = 0; i + 1 < capacity_; ++i) {
            next_free_[i] = static_cast<std::uint32_t>(i + 1);
        }
        next_free_[capacity_ - 1] = kNullIndex;
    }

    [[nodiscard]] std::uint32_t allocate() noexcept {
        if (free_head_ == kNullIndex) {
            return kNullIndex;
        }
        const std::uint32_t idx = free_head_;
        free_head_ = next_free_[idx];
        ++allocated_count_;
        slots_[idx] = T{};
        return idx;
    }

    void deallocate(std::uint32_t idx) noexcept {
        if (idx >= capacity_) {
            return;
        }
        next_free_[idx] = free_head_;
        free_head_ = idx;
        --allocated_count_;
    }

    [[nodiscard]] T& get(std::uint32_t idx) noexcept { return slots_[idx]; }
    [[nodiscard]] const T& get(std::uint32_t idx) const noexcept { return slots_[idx]; }

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t size() const noexcept { return allocated_count_; }
    [[nodiscard]] bool full() const noexcept { return free_head_ == kNullIndex; }

private:
    std::vector<T> slots_;
    std::vector<std::uint32_t> next_free_;
    std::size_t capacity_{0};
    std::size_t allocated_count_{0};
    std::uint32_t free_head_{kNullIndex};
};

}  // namespace microexchange::core
