#include "microexchange/wal/wal.hpp"
#include "microexchange/wal/crc32c.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <sstream>
#include <unistd.h>

namespace microexchange::wal {

namespace {

constexpr std::size_t kHeaderBytes = 16;  // u32 len + u64 seq + u16 type + u16 flags
constexpr std::size_t kTrailerBytes = 4;  // u32 crc32c
constexpr std::uint32_t kMaxPayloadBytes = 16U * 1024U * 1024U;

void write_u16_le(std::uint8_t* dst, std::uint16_t v) noexcept {
    dst[0] = static_cast<std::uint8_t>(v & 0xffU);
    dst[1] = static_cast<std::uint8_t>((v >> 8U) & 0xffU);
}

void write_u32_le(std::uint8_t* dst, std::uint32_t v) noexcept {
    dst[0] = static_cast<std::uint8_t>(v & 0xffU);
    dst[1] = static_cast<std::uint8_t>((v >> 8U) & 0xffU);
    dst[2] = static_cast<std::uint8_t>((v >> 16U) & 0xffU);
    dst[3] = static_cast<std::uint8_t>((v >> 24U) & 0xffU);
}

void write_u64_le(std::uint8_t* dst, std::uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        dst[i] = static_cast<std::uint8_t>((v >> (i * 8)) & 0xffULL);
    }
}

std::uint16_t read_u16_le(const std::uint8_t* src) noexcept {
    return static_cast<std::uint16_t>(src[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(src[1]) << 8U);
}

std::uint32_t read_u32_le(const std::uint8_t* src) noexcept {
    return static_cast<std::uint32_t>(src[0]) |
           (static_cast<std::uint32_t>(src[1]) << 8U) |
           (static_cast<std::uint32_t>(src[2]) << 16U) |
           (static_cast<std::uint32_t>(src[3]) << 24U);
}

std::uint64_t read_u64_le(const std::uint8_t* src) noexcept {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= static_cast<std::uint64_t>(src[i]) << (i * 8);
    }
    return v;
}

std::string format_segment_name(std::uint32_t id) {
    std::ostringstream oss;
    oss << "wal-" << std::setw(6) << std::setfill('0') << id << ".seg";
    return oss.str();
}

bool parse_segment_id(const std::string& filename, std::uint32_t& out_id) {
    if (filename.size() != 14 || filename.rfind("wal-", 0) != 0 ||
        filename.compare(10, 4, ".seg") != 0) {
        return false;
    }
    std::uint32_t id = 0;
    for (std::size_t i = 4; i < 10; ++i) {
        if (filename[i] < '0' || filename[i] > '9') {
            return false;
        }
        id = id * 10U + static_cast<std::uint32_t>(filename[i] - '0');
    }
    if (id == 0) {
        return false;
    }
    out_id = id;
    return true;
}

std::vector<std::pair<std::uint32_t, std::filesystem::path>> list_segments(
    const std::filesystem::path& dir) {
    std::vector<std::pair<std::uint32_t, std::filesystem::path>> segs;
    if (!std::filesystem::exists(dir)) {
        return segs;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        std::uint32_t id = 0;
        if (parse_segment_id(entry.path().filename().string(), id)) {
            segs.emplace_back(id, entry.path());
        }
    }
    std::sort(segs.begin(), segs.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    return segs;
}

bool write_all_fd(int fd, const std::uint8_t* data, std::size_t len, std::string& out_error) {
    std::size_t written = 0;
    while (written < len) {
        const ssize_t n = ::write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            out_error = std::string("WAL write failed: ") + std::strerror(errno);
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

bool read_all_file(const std::filesystem::path& path,
                   std::vector<std::uint8_t>& out_bytes,
                   std::string& out_error) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        out_error = std::string("Failed to open WAL segment ") + path.string() + ": " +
                    std::strerror(errno);
        return false;
    }
    out_bytes.clear();
    std::array<std::uint8_t, 65536> buf{};
    while (true) {
        const ssize_t n = ::read(fd, buf.data(), buf.size());
        if (n > 0) {
            out_bytes.insert(out_bytes.end(), buf.data(), buf.data() + n);
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR) {
                continue;
            }
            out_error = std::string("Failed to read WAL segment ") + path.string() + ": " +
                        std::strerror(errno);
            ::close(fd);
            return false;
        }
    }
    ::close(fd);
    return true;
}

}  // namespace

WalWriter::WalWriter(WalConfig config) : config_(std::move(config)) {
    buffer_.reserve(65536);
}

WalWriter::~WalWriter() {
    close();
}

bool WalWriter::open(std::string& out_error) {
    std::error_code ec;
    std::filesystem::create_directories(config_.directory, ec);
    if (ec) {
        out_error = "Failed to create WAL directory: " + ec.message();
        return false;
    }

    auto segs = list_segments(config_.directory);
    std::uint32_t target_id = 1;
    if (!segs.empty()) {
        target_id = segs.back().first;
        const std::size_t last_size = std::filesystem::file_size(segs.back().second, ec);
        if (!ec && last_size >= config_.max_segment_bytes) {
            target_id = segs.back().first + 1U;
        }
    }
    return open_segment(target_id, out_error);
}

bool WalWriter::open_segment(std::uint32_t segment_id, std::string& out_error) {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    const auto path = config_.directory / format_segment_name(segment_id);
    const bool existed = std::filesystem::exists(path);
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0640);
    if (fd < 0) {
        out_error = std::string("Failed to open WAL segment ") + path.string() + ": " +
                    std::strerror(errno);
        return false;
    }

    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    current_segment_bytes_ = ec ? 0 : static_cast<std::size_t>(sz);
    current_segment_id_ = segment_id;
    fd_ = fd;

    if (!existed) {
        if (!sync_directory(out_error)) {
            return false;
        }
    }
    return true;
}

bool WalWriter::sync_directory(std::string& out_error) const {
    const int dir_fd = ::open(config_.directory.c_str(), O_RDONLY | O_DIRECTORY);
    if (dir_fd < 0) {
        out_error = std::string("Failed to open WAL dir for fsync: ") + std::strerror(errno);
        return false;
    }
    const int rc = ::fsync(dir_fd);
    ::close(dir_fd);
    if (rc != 0) {
        out_error = std::string("WAL dir fsync failed: ") + std::strerror(errno);
        return false;
    }
    return true;
}

bool WalWriter::rotate_if_needed(std::size_t next_frame_size, std::string& out_error) {
    if (current_segment_bytes_ > 0 &&
        current_segment_bytes_ + buffer_.size() + next_frame_size > config_.max_segment_bytes) {
        if (!commit(out_error)) {
            return false;
        }
        return open_segment(current_segment_id_ + 1U, out_error);
    }
    return true;
}

bool WalWriter::append(core::SeqId seq_id,
                       RecordType type,
                       std::uint16_t flags,
                       const void* payload,
                       std::size_t payload_len,
                       std::string& out_error) {
    if (fd_ < 0) {
        out_error = "WAL is not open";
        return false;
    }
    if (payload_len > kMaxPayloadBytes) {
        out_error = "WAL payload exceeds maximum frame size";
        return false;
    }

    const std::size_t frame_bytes = kHeaderBytes + payload_len + kTrailerBytes;
    if (!rotate_if_needed(frame_bytes, out_error)) {
        return false;
    }

    const std::size_t offset = buffer_.size();
    buffer_.resize(offset + frame_bytes);
    std::uint8_t* dst = buffer_.data() + offset;

    write_u32_le(dst, static_cast<std::uint32_t>(payload_len));
    write_u64_le(dst + 4, seq_id);
    write_u16_le(dst + 12, static_cast<std::uint16_t>(type));
    write_u16_le(dst + 14, flags);
    if (payload_len > 0 && payload != nullptr) {
        std::memcpy(dst + kHeaderBytes, payload, payload_len);
    }

    const std::uint32_t crc = crc32c(dst, kHeaderBytes + payload_len);
    write_u32_le(dst + kHeaderBytes + payload_len, crc);
    ++total_records_;

    if (config_.durability == DurabilityMode::SyncEveryBatch) {
        return commit(out_error);
    }
    return true;
}

bool WalWriter::commit(std::string& out_error) {
    if (fd_ < 0) {
        out_error = "WAL is not open";
        return false;
    }
    if (buffer_.empty()) {
        return true;
    }
    if (!write_all_fd(fd_, buffer_.data(), buffer_.size(), out_error)) {
        return false;
    }
    current_segment_bytes_ += buffer_.size();
    buffer_.clear();

    if (config_.durability != DurabilityMode::AsyncNoSync) {
        if (::fdatasync(fd_) != 0) {
            out_error = std::string("WAL fdatasync failed: ") + std::strerror(errno);
            return false;
        }
        ++total_fsyncs_;
    }
    return true;
}

void WalWriter::close() noexcept {
    if (fd_ >= 0) {
        std::string ignored;
        (void)commit(ignored);
        ::close(fd_);
        fd_ = -1;
    }
}

RecoveryResult WalWriter::recover_and_truncate(const std::filesystem::path& dir) {
    RecoveryResult res{};
    auto segs = list_segments(dir);
    if (segs.empty()) {
        res.ok = true;
        return res;
    }

    std::vector<std::uint8_t> bytes;
    for (std::size_t s = 0; s < segs.size(); ++s) {
        const auto& seg_path = segs[s].second;
        const bool is_last_segment = (s + 1 == segs.size());

        std::string err;
        if (!read_all_file(seg_path, bytes, err)) {
            res.ok = false;
            res.error = err;
            return res;
        }
        ++res.segments_read;

        std::size_t pos = 0;
        bool torn_tail = false;
        while (pos < bytes.size()) {
            const std::size_t remaining = bytes.size() - pos;
            if (remaining < kHeaderBytes + kTrailerBytes) {
                torn_tail = true;
                break;
            }
            const std::uint32_t payload_len = read_u32_le(bytes.data() + pos);
            if (payload_len > kMaxPayloadBytes) {
                torn_tail = true;
                break;
            }
            const std::size_t frame_bytes = kHeaderBytes + static_cast<std::size_t>(payload_len) + kTrailerBytes;
            if (remaining < frame_bytes) {
                torn_tail = true;
                break;
            }

            const std::uint32_t expected_crc = read_u32_le(bytes.data() + pos + kHeaderBytes + payload_len);
            const std::uint32_t actual_crc = crc32c(bytes.data() + pos, kHeaderBytes + payload_len);
            if (expected_crc != actual_crc) {
                if (is_last_segment) {
                    torn_tail = true;
                    break;
                }
                res.ok = false;
                res.error = "CRC32C mismatch in non-tail WAL segment " + seg_path.string();
                return res;
            }

            WalRecord rec{};
            rec.seq_id = read_u64_le(bytes.data() + pos + 4);
            rec.type = static_cast<RecordType>(read_u16_le(bytes.data() + pos + 12));
            rec.flags = read_u16_le(bytes.data() + pos + 14);
            rec.payload.assign(bytes.data() + pos + kHeaderBytes,
                               bytes.data() + pos + kHeaderBytes + payload_len);
            res.records.push_back(std::move(rec));
            pos += frame_bytes;
        }

        if (torn_tail) {
            if (!is_last_segment) {
                res.ok = false;
                res.error = "Truncated record in non-tail WAL segment " + seg_path.string();
                return res;
            }
            res.truncated_tail_bytes = bytes.size() - pos;
            if (::truncate(seg_path.c_str(), static_cast<off_t>(pos)) != 0) {
                res.ok = false;
                res.error = std::string("Failed to truncate torn WAL tail: ") + std::strerror(errno);
                return res;
            }
        }
    }

    res.ok = true;
    return res;
}

}  // namespace microexchange::wal
