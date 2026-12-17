#pragma once

#include <cstddef>
#include <cstdint>

namespace microexchange::wal {

/// Compute CRC32C (Castagnoli, 0x82F63B78) incrementally or over a buffer.
std::uint32_t crc32c(std::uint32_t init, const void* data, std::size_t len) noexcept;

inline std::uint32_t crc32c(const void* data, std::size_t len) noexcept {
    return crc32c(0U, data, len);
}

}  // namespace microexchange::wal
