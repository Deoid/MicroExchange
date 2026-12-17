#include "microexchange/wal/crc32c.hpp"

#include <array>

namespace microexchange::wal {

namespace {

consteval std::array<std::uint32_t, 256> make_crc32c_table() noexcept {
    constexpr std::uint32_t kPoly = 0x82F63B78U;
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int b = 0; b < 8; ++b) {
            c = (c & 1U) ? (kPoly ^ (c >> 1U)) : (c >> 1U);
        }
        table[i] = c;
    }
    return table;
}

constexpr auto kCrc32cTable = make_crc32c_table();

}  // namespace

std::uint32_t crc32c(std::uint32_t init, const void* data, std::size_t len) noexcept {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t crc = ~init;
    for (std::size_t i = 0; i < len; ++i) {
        crc = kCrc32cTable[(crc ^ bytes[i]) & 0xffU] ^ (crc >> 8U);
    }
    return ~crc;
}

}  // namespace microexchange::wal
