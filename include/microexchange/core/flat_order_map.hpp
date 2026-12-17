#pragma once

#include "microexchange/core/slab_pool.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace microexchange::core {

/// Preallocated open-addressed hash table (uint64_t key -> uint32_t value)
/// using linear probing with backward-shift deletion.
/// Zero heap allocations after construction and zero tombstones.
class FlatOrderMap {
public:
    explicit FlatOrderMap(std::size_t min_capacity) {
        std::size_t cap = 16;
        const std::size_t target = min_capacity < 8 ? 16 : min_capacity * 2;
        while (cap < target) {
            cap <<= 1;
        }
        buckets_.resize(cap);
        mask_ = cap - 1;
    }

    void clear() noexcept {
        for (auto& b : buckets_) {
            b.occupied = false;
            b.key = 0;
            b.value = 0;
        }
        size_ = 0;
    }

    [[nodiscard]] bool insert(std::uint64_t key, std::uint32_t value) noexcept {
        if (size_ + 1 >= buckets_.size()) {
            return false;
        }
        std::size_t idx = hash(key) & mask_;
        while (buckets_[idx].occupied) {
            if (buckets_[idx].key == key) {
                return false;  // Duplicate key
            }
            idx = (idx + 1) & mask_;
        }
        buckets_[idx].occupied = true;
        buckets_[idx].key = key;
        buckets_[idx].value = value;
        ++size_;
        return true;
    }

    [[nodiscard]] std::uint32_t find(std::uint64_t key) const noexcept {
        std::size_t idx = hash(key) & mask_;
        while (buckets_[idx].occupied) {
            if (buckets_[idx].key == key) {
                return buckets_[idx].value;
            }
            idx = (idx + 1) & mask_;
        }
        return kNullIndex;
    }

    bool erase(std::uint64_t key) noexcept {
        std::size_t idx = hash(key) & mask_;
        while (buckets_[idx].occupied) {
            if (buckets_[idx].key == key) {
                break;
            }
            idx = (idx + 1) & mask_;
        }
        if (!buckets_[idx].occupied) {
            return false;
        }

        // Backward-shift deletion preserves probe invariants without tombstones.
        std::size_t hole = idx;
        std::size_t cur = (hole + 1) & mask_;
        while (buckets_[cur].occupied) {
            const std::size_t home = hash(buckets_[cur].key) & mask_;
            const bool cur_wraps = cur < hole;
            const bool home_between =
                cur_wraps ? (home > hole || home <= cur) : (home > hole && home <= cur);
            if (!home_between) {
                buckets_[hole] = buckets_[cur];
                hole = cur;
            }
            cur = (cur + 1) & mask_;
        }
        buckets_[hole].occupied = false;
        buckets_[hole].key = 0;
        buckets_[hole].value = 0;
        --size_;
        return true;
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return buckets_.size(); }

private:
    struct Bucket {
        std::uint64_t key{0};
        std::uint32_t value{0};
        bool occupied{false};
    };

    static std::uint64_t hash(std::uint64_t x) noexcept {
        // SplitMix64 finalizer for uniform distribution on sequential OrderIds.
        x += 0x9e3779b97f4a7c15ULL;
        x = (x ^ (x >> 30U)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27U)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31U);
    }

    std::vector<Bucket> buckets_;
    std::size_t mask_{0};
    std::size_t size_{0};
};

}  // namespace microexchange::core
