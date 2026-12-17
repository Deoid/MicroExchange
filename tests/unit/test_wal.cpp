#include "microexchange/wal/crc32c.hpp"
#include "microexchange/wal/wal.hpp"

#include <gtest/gtest.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

using namespace microexchange::wal;

class WalTest : public ::testing::Test {
protected:
    void SetUp() override {
        dir_ = std::filesystem::temp_directory_path() / "microexchange_wal_test";
        std::filesystem::remove_all(dir_);
    }
    void TearDown() override { std::filesystem::remove_all(dir_); }
    std::filesystem::path dir_;
};

TEST(Crc32cTest, StandardCheckVector) {
    const char* msg = "123456789";
    EXPECT_EQ(crc32c(msg, 9), 0xE3069283U);
}

TEST_F(WalTest, SegmentRotationAndRecoveryRoundTrip) {
    WalWriter writer(WalConfig{
        .directory = dir_,
        .max_segment_bytes = 128,
        .durability = DurabilityMode::SyncEveryBatch,
    });
    std::string err;
    ASSERT_TRUE(writer.open(err)) << err;

    for (std::uint64_t seq = 1; seq <= 20; ++seq) {
        std::string payload = "cmd-" + std::to_string(seq) + "-payload-data";
        ASSERT_TRUE(writer.append(seq, RecordType::OrderCommand, 0,
                                  payload.data(), payload.size(), err))
            << err;
    }
    EXPECT_GE(writer.current_segment_id(), 2U);
    writer.close();

    const auto rec = WalWriter::recover_and_truncate(dir_);
    ASSERT_TRUE(rec.ok) << rec.error;
    EXPECT_EQ(rec.truncated_tail_bytes, 0U);
    ASSERT_EQ(rec.records.size(), 20U);
    for (std::size_t i = 0; i < 20; ++i) {
        EXPECT_EQ(rec.records[i].seq_id, i + 1);
        const std::string got(rec.records[i].payload.begin(), rec.records[i].payload.end());
        EXPECT_EQ(got, "cmd-" + std::to_string(i + 1) + "-payload-data");
    }
}

TEST_F(WalTest, TruncatesTornTailRecordSafely) {
    {
        WalWriter writer(WalConfig{
            .directory = dir_,
            .max_segment_bytes = 1024 * 1024,
            .durability = DurabilityMode::SyncEveryBatch,
        });
        std::string err;
        ASSERT_TRUE(writer.open(err)) << err;
        const std::string p1 = "valid-record-1";
        const std::string p2 = "valid-record-2";
        ASSERT_TRUE(writer.append(1, RecordType::OrderCommand, 0, p1.data(), p1.size(), err));
        ASSERT_TRUE(writer.append(2, RecordType::OrderCommand, 0, p2.data(), p2.size(), err));
        writer.close();
    }

    // Append 7 garbage bytes simulating a partial write during kill -9
    const auto seg_path = dir_ / "wal-000001.seg";
    const auto valid_size = std::filesystem::file_size(seg_path);
    {
        std::ofstream ofs(seg_path, std::ios::binary | std::ios::app);
        const char garbage[7] = {'\x10', '\x00', '\x00', '\x00', 'B', 'A', 'D'};
        ofs.write(garbage, sizeof(garbage));
    }

    const auto rec = WalWriter::recover_and_truncate(dir_);
    ASSERT_TRUE(rec.ok) << rec.error;
    EXPECT_EQ(rec.truncated_tail_bytes, 7U);
    ASSERT_EQ(rec.records.size(), 2U);
    EXPECT_EQ(std::filesystem::file_size(seg_path), valid_size);
}

}  // namespace
