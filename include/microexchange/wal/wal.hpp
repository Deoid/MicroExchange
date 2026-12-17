#pragma once

#include "microexchange/core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace microexchange::wal {

enum class RecordType : std::uint16_t {
    SymbolSeed = 1,
    AccountSeed = 2,
    OrderCommand = 3,
};

enum class DurabilityMode : std::uint8_t {
    SyncEveryBatch = 0,
    GroupCommit = 1,
    AsyncNoSync = 2,
};

struct WalConfig {
    std::filesystem::path directory;
    std::size_t max_segment_bytes{64ULL * 1024ULL * 1024ULL};
    DurabilityMode durability{DurabilityMode::GroupCommit};
};

struct WalRecord {
    core::SeqId seq_id{0};
    RecordType type{RecordType::OrderCommand};
    std::uint16_t flags{0};
    std::vector<std::uint8_t> payload;
};

struct RecoveryResult {
    bool ok{false};
    std::vector<WalRecord> records;
    std::size_t segments_read{0};
    std::size_t truncated_tail_bytes{0};
    std::string error;
};

/// Segmented Write-Ahead Log with CRC32C framing and fsync group commit.
/// Frame layout (little-endian):
///   [length: u32][seq_id: u64][type: u16][flags: u16][payload: length bytes][crc32c: u32]
class WalWriter {
public:
    explicit WalWriter(WalConfig config);
    ~WalWriter();

    WalWriter(const WalWriter&) = delete;
    WalWriter& operator=(const WalWriter&) = delete;

    /// Open or resume WAL directory at the last segment.
    bool open(std::string& out_error);

    /// Append a record into the pending write buffer (call commit() to flush/fsync).
    bool append(core::SeqId seq_id,
                RecordType type,
                std::uint16_t flags,
                const void* payload,
                std::size_t payload_len,
                std::string& out_error);

    /// Write buffered bytes to OS and fsync according to DurabilityMode.
    bool commit(std::string& out_error);

    /// Flush, fsync, and close segment fd cleanly.
    void close() noexcept;

    [[nodiscard]] std::uint64_t total_fsyncs() const noexcept { return total_fsyncs_; }
    [[nodiscard]] std::uint64_t total_records_written() const noexcept { return total_records_; }
    [[nodiscard]] std::uint32_t current_segment_id() const noexcept { return current_segment_id_; }

    /// Scan all segment files in order, verify CRC32C on each frame, and safely
    /// truncate any torn/partial trailing record on the final segment.
    static RecoveryResult recover_and_truncate(const std::filesystem::path& dir);

private:
    bool open_segment(std::uint32_t segment_id, std::string& out_error);
    bool rotate_if_needed(std::size_t next_frame_size, std::string& out_error);
    bool sync_directory(std::string& out_error) const;

    WalConfig config_;
    int fd_{-1};
    std::uint32_t current_segment_id_{1};
    std::size_t current_segment_bytes_{0};
    std::vector<std::uint8_t> buffer_;
    std::uint64_t total_fsyncs_{0};
    std::uint64_t total_records_{0};
};

}  // namespace microexchange::wal
