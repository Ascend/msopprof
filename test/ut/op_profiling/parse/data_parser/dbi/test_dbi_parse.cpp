/* -------------------------------------------------------------------------
 *  This file is part of the MindStudio project.
 * Copyright (c) 2025 Huawei Technologies Co.,Ltd.
 *
 * MindStudio is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *
 *          http://license.coscl.org.cn/MulanPSL2
 *
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 * ------------------------------------------------------------------------- */


#include <gtest/gtest.h>
#include "mockcpp/mockcpp.hpp"
#include "communication/serializer.h"

#define private public
#define protected public
#include "profiling/device/data_parse/dbi_parser.h"
#include "log.h"
#undef protected
#undef private

using namespace Profiling;
using namespace Common;

namespace {
template <typename Record>
std::string SerializeRecord(RecordType type, const Record &record)
{
    RecordHeader header{};
    header.recordType = type;
    return Communication::Serialize(header, record);
}

void ParseRecordPayload(DBIParser &parser, std::size_t key, DBIDataHeader header, const std::string &payload)
{
    using namespace ProfStub;
    header.length = static_cast<uint32_t>(payload.size());
    const ProfPacketHead head{ProfPacketType::DBI_DATA,
        static_cast<uint32_t>(sizeof(header) + payload.size())};
    const auto wire = Communication::Serialize(head, header) + payload;
    Packet packet(key);
    std::size_t index = 0;
    ASSERT_EQ(packet.ProcessMsg(wire, index), PacketParseRet::SUCCESS);
    ASSERT_EQ(index, wire.size());
    parser.PacketHandler(key, packet.GetAskMsg());
}
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseLoad2DTransposeRecord
 * |  用例名  | test_parse_load2dtranspose_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_load2dtranspose_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(Load2DTransposeRecord), 0);
    Load2DTransposeRecord record{};
    record.srcMemType = MemType::L1;
    record.dstMemType = MemType::L0B;
    record.repeat = 2;
    if (memcpy_s(&buffer[0], sizeof(Load2DTransposeRecord), &record, sizeof(Load2DTransposeRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseLoad2DTransposeRecord(buffer, index, 0, 0));
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseLoad2DV2Record
 * |  用例名  | test_parse_load2dv2_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_load2dv2_record_expect_return_true)
{
    DBIParser dbiParser("");
    Load2DV2Record record{};
    record.srcMemType = MemType::L1;
    record.dstMemType = MemType::L0A;
    record.mStep = 1;
    record.kStep = 1;
    DBIDataHeader header{};
    header.count = 1;
    ParseRecordPayload(dbiParser, 0, header, SerializeRecord(RecordType::LOAD_2DV2, record));
    const auto &metrics = dbiParser.memoryChartMetrics_.at(0);
    ASSERT_EQ(metrics.memoryRecords.size(), 1U);
    EXPECT_EQ(metrics.memoryRecords.front().src, MemType::L1);
    EXPECT_EQ(metrics.memoryRecords.front().dst, MemType::L0A);
    EXPECT_EQ(metrics.memoryRecords.front().dstMemSize, LOAD_2D_MOV_SIZE);
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseLoadMX2DV2Record
 * |  用例名  | test_parse_loadmx2dv2_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_loadmx2dv2_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(LoadMX2DV2Record), 0);
    LoadMX2DV2Record record{};
    record.srcMemType = MemType::L1;
    record.dstMemType = MemType::L0A;
    if (memcpy_s(&buffer[0], sizeof(LoadMX2DV2Record), &record, sizeof(LoadMX2DV2Record)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseLoadMX2DV2Record(buffer, index, 0, 0));
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseSet2DRecord
 * |  用例名  | test_parse_set2d_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_set2d_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(Set2DRecord), 0);
    Set2DRecord record{};
    record.srcMemType = MemType::REG;
    record.dstMemType = MemType::L1;
    if (memcpy_s(&buffer[0], sizeof(Set2DRecord), &record, sizeof(Set2DRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseSet2DRecord(buffer, index, 0, 0));
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseMovA5Record
 * |  用例名  | test_parse_mova5_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_mova5_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(MovRecord), 0);
    MovRecord record{};
    if (memcpy_s(&buffer[0], sizeof(MovRecord), &record, sizeof(MovRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseMovA5Record(buffer, index, 0, 0));
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseMovV2Record
 * |  用例名  | test_parse_movv2_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_movv2_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(MovV2Record), 0);
    MovV2Record record{};
    if (memcpy_s(&buffer[0], sizeof(MovV2Record), &record, sizeof(MovV2Record)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseMovV2Record(buffer, index, 0, 0));
}

TEST(DBIParser, mov_v2_prefetch_preserves_gm_reads_without_l1_writes)
{
    const uint64_t sourceBytes[] = {64, 2, 4, 8, 16, 32, 64, 64, 64};
    const uint64_t destinationBytes[] = {64, 64, 64, 64, 64, 64, 8, 16, 32};
    for (uint8_t pad = 0; pad <= 8; ++pad) {
        for (const bool prefetch : {false, true}) {
            DBIParser parser("");
            MovV2Record record{};
            record.src = 0x1000;
            record.dst = 0x2000;
            record.srcMemType = MemType::GM;
            record.dstMemType = MemType::L1;
            record.nBurst = 2;
            record.lenBurst = 1;
            record.srcStride = 3;
            record.dstStride = 5;
            record.padMode = static_cast<PadMode>(pad);
            record.isL2Prefetch = prefetch;
            DBIDataHeader header{};
            header.count = 1;
            ParseRecordPayload(parser, 0, header, SerializeRecord(RecordType::MOV_V2_A5, record));
            const auto &records = parser.memoryChartMetrics_.at(0).memoryRecords;
            ASSERT_EQ(records.size(), 2U);
            uint64_t source = 0;
            uint64_t destination = 0;
            for (const auto &item : records) {
                EXPECT_EQ(item.src, MemType::GM);
                EXPECT_EQ(item.dst, prefetch ? MemType::INVALID : MemType::L1);
                if (prefetch) {
                    EXPECT_EQ(item.dstAddr, 0U);
                    EXPECT_EQ(item.dstMemSize, 0U);
                }
                source += item.srcMemSize;
                destination += item.dstMemSize;
            }
            EXPECT_EQ(source, sourceBytes[pad]);
            EXPECT_EQ(destination, prefetch ? 0U : destinationBytes[pad]);
        }
    }
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseFixL0CGMRecord
 * |  用例名  | test_parse_movv2_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_fixccGM_f32_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(FixL0CGMRecord), 0);
    FixL0CGMRecord record{};
    record.srcMemType = MemType::L0C;
    record.dstMemType = MemType::GM;
    record.dataType = DataType::DATA_F32;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    record.mSize = 24; // 确保mSize不为0
    record.nSize = 48; // 确保nSize不为0
    record.srcStride = 64; // 确保srcStride是16的倍数
    record.dstStride = 64; // 确保dstStride是16的倍数
    record.quantPreBits = 32; // 确保quantPreBits是合理的值
    record.enNZ2ND = true;
    record.channelSplit = false;
    record.ndNum = 2;
    record.srcNdStride = 16;
    record.dstNdStride = 32;
    record.srcNzC0Stride = 2;

    if (memcpy_s(&buffer[0], sizeof(FixL0CGMRecord), &record, sizeof(FixL0CGMRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }

    std::size_t index = 0;
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 0);
    ASSERT_TRUE(dbiParser.ParseFixL0CGMRecord(buffer, index, 0, 0));
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 48);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].srcMemSize, 192);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].dstMemSize, 192);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].srcAddr, 0x1500);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].dstAddr, 0x2500);
}

TEST(DBIParser, test_parse_fixccGM_s32_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(FixL0CGMRecord), 0);
    FixL0CGMRecord record{};
    record.srcMemType = MemType::L0C;
    record.dstMemType = MemType::GM;
    record.dataType = DataType::DATA_S32;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    record.mSize = 24; // 确保mSize不为0
    record.nSize = 48; // 确保nSize不为0
    record.srcStride = 64; // 确保srcStride是16的倍数
    record.dstStride = 64; // 确保dstStride是16的倍数
    record.quantPreBits = 32; // 确保quantPreBits是合理的值
    record.enNZ2ND = false;
    record.channelSplit = true;
    record.ndNum = 2;
    record.srcNdStride = 16;
    record.dstNdStride = 32;
    record.srcNzC0Stride = 2;
    if (memcpy_s(&buffer[0], sizeof(FixL0CGMRecord), &record, sizeof(FixL0CGMRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }

    std::size_t index = 0;
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 0);
    ASSERT_TRUE(dbiParser.ParseFixL0CGMRecord(buffer, index, 0, 0));
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 6);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].srcMemSize, 768);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].dstMemSize, 768);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].srcAddr, 0x1800);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].dstAddr, 0x2800);
}
/*
 * | 测试函数 | ParseMovAlignV2Record
 * |  用例名  | test_parse_movalign2d_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_movalign2d_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(MovAlignV2Record), 0);
    MovAlignV2Record record{};
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.dstStride = 64;
    record.srcStride = 48;
    record.loop1DstStride = 128;
    record.loop2DstStride = 64;
    record.loop1SrcStride = 96;
    record.loop2SrcStride = 48;
    record.loop1Size = 1;
    record.loop2Size = 1;
    record.nBurst = 2;
    record.lenBurst = 48;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    if (memcpy_s(&buffer[0], sizeof(MovAlignV2Record), &record, sizeof(MovAlignV2Record)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseMovAlignV2Record(buffer, index, 0, 0));
}

TEST(DBIParser, a6_gather_scatter_keeps_21_bit_offset_and_64_bit_byte_count)
{
    constexpr uint64_t burstLen = (1ULL << 21) - 1;
    constexpr uint64_t offsetNum = (1ULL << 21) - 1;
    constexpr uint64_t strideBits = burstLen << 21;
    constexpr uint64_t highNeighborBits = 1ULL << 63;
    constexpr uint64_t xt = burstLen | strideBits | (offsetNum << 42) | highNeighborBits;
    constexpr uint64_t expectedBytes = 4398042316801ULL;
    ASSERT_GT(expectedBytes, (uint64_t{1} << 32));

    GatherRecord gather{};
    gather.pc = 0x4000;
    gather.src = 0x1000;
    gather.dst = 0x2000;
    gather.srcMemType = MemType::GM;
    gather.dstMemType = MemType::UB;
    gather.xt = xt;

    ScatterRecord scatter{};
    scatter.pc = 0x4010;
    scatter.src = gather.dst;
    scatter.dst = gather.src;
    scatter.srcMemType = MemType::UB;
    scatter.dstMemType = MemType::GM;
    scatter.xt = xt;

    DBIDataHeader header{};
    header.count = 2;
    header.blockId = 7;
    DBIParser parser("");
    const auto payload = SerializeRecord(RecordType::GATHER_OUT_TO_UB, gather) +
                         SerializeRecord(RecordType::SCATTER_UB_TO_OUT, scatter);
    ParseRecordPayload(parser, 0, header, payload);

    const auto &metrics = parser.memoryChartMetrics_.at(0);
    const auto gatherType = static_cast<size_t>(RecordType::GATHER_OUT_TO_UB);
    const auto scatterType = static_cast<size_t>(RecordType::SCATTER_UB_TO_OUT);
    EXPECT_EQ(metrics.typeProcessed[gatherType], 1U);
    EXPECT_EQ(metrics.typeProcessed[scatterType], 1U);
    EXPECT_EQ(metrics.typeFailed[gatherType], 0U);
    EXPECT_EQ(metrics.typeFailed[scatterType], 0U);
    EXPECT_EQ(metrics.droppedRecord, 0U);
    ASSERT_EQ(metrics.memoryRecords.size(), 2U);

    const auto &gatherRecord = metrics.memoryRecords[0];
    EXPECT_EQ(gatherRecord.pc, gather.pc);
    EXPECT_EQ(gatherRecord.blockId, header.blockId);
    EXPECT_EQ(gatherRecord.src, MemType::GM);
    EXPECT_EQ(gatherRecord.dst, MemType::UB);
    EXPECT_EQ(gatherRecord.srcMemSize, expectedBytes);
    EXPECT_EQ(gatherRecord.dstMemSize, 4398042316832ULL);
    EXPECT_EQ(gatherRecord.srcAddr, 0U);
    EXPECT_EQ(gatherRecord.dstAddr, 0U);

    const auto &scatterRecord = metrics.memoryRecords[1];
    EXPECT_EQ(scatterRecord.pc, scatter.pc);
    EXPECT_EQ(scatterRecord.blockId, header.blockId);
    EXPECT_EQ(scatterRecord.src, MemType::UB);
    EXPECT_EQ(scatterRecord.dst, MemType::GM);
    EXPECT_EQ(scatterRecord.srcMemSize, expectedBytes);
    EXPECT_EQ(scatterRecord.dstMemSize, expectedBytes);
    EXPECT_EQ(scatterRecord.srcAddr, 0U);
    EXPECT_EQ(scatterRecord.dstAddr, 0U);
}

TEST(DBIParser, a6_gather_padding_counts_writes_without_stride_gaps)
{
    struct Case {
        uint64_t burstLen;
        uint64_t dstStride;
        uint64_t offsetNum;
        uint64_t expectedRead;
        uint64_t expectedWrite;
    };
    const Case cases[] = {
        {33, 128, 3, 99, 192},
        {33, 33, 3, 99, 128},
        {33, 128, 0, 0, 0},
    };
    for (const auto &item : cases) {
        SCOPED_TRACE(item.dstStride);
        GatherRecord record{};
        record.srcMemType = MemType::GM;
        record.dstMemType = MemType::UB;
        record.xt = item.burstLen | (item.dstStride << 21) | (item.offsetNum << 42);
        DBIDataHeader header{};
        header.count = 1;
        DBIParser parser("");
        ParseRecordPayload(parser, 0, header, SerializeRecord(RecordType::GATHER_OUT_TO_UB, record));
        const auto &records = parser.memoryChartMetrics_.at(0).memoryRecords;
        ASSERT_EQ(records.size(), 1U);
        EXPECT_EQ(records[0].srcMemSize, item.expectedRead);
        EXPECT_EQ(records[0].dstMemSize, item.expectedWrite);
        EXPECT_EQ(records[0].srcAddr, 0U);
        EXPECT_EQ(records[0].dstAddr, 0U);
    }
}

TEST(DBIParser, a6_mov_align_v2_compact_ub_handles_large_burst_count)
{
    MovAlignV2Record record{};
    record.pc = 0x4000;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::UB;
    record.dataType = DataType::DATA_B8;
    record.lenBurst = 1U << 20;
    record.nBurst = 1U << 16;
    record.dstStride = record.lenBurst;
    record.loop1Size = 1;
    record.loop2Size = 1;

    constexpr uint64_t expectedBytes = 68719476736ULL;
    DBIDataHeader header{};
    header.count = 1;
    header.blockId = 9;
    DBIParser parser("");
    ParseRecordPayload(parser, 0, header, SerializeRecord(RecordType::MOV_ALIGN_V2, record));

    const auto &metrics = parser.memoryChartMetrics_.at(0);
    const auto typeIndex = static_cast<size_t>(RecordType::MOV_ALIGN_V2);
    EXPECT_EQ(metrics.typeProcessed[typeIndex], 1U);
    EXPECT_EQ(metrics.typeFailed[typeIndex], 0U);
    EXPECT_EQ(metrics.droppedRecord, 0U);
    ASSERT_EQ(metrics.memoryRecords.size(), 1U);

    const auto &memRecord = metrics.memoryRecords.front();
    EXPECT_EQ(memRecord.pc, record.pc);
    EXPECT_EQ(memRecord.blockId, header.blockId);
    EXPECT_EQ(memRecord.src, MemType::GM);
    EXPECT_EQ(memRecord.dst, MemType::UB);
    EXPECT_EQ(memRecord.srcAddr, record.src);
    EXPECT_EQ(memRecord.dstAddr, record.dst);
    EXPECT_EQ(memRecord.srcMemSize, expectedBytes);
    EXPECT_EQ(memRecord.dstMemSize, expectedBytes);
}

namespace {
void ParseDavRecord(DBIParser &dbiParser, RecordType type, const DmaMovNd2nzDavRecord &record, std::size_t key)
{
    RecordHeader header{};
    header.recordType = type;
    DBIDataHeader dataHeader{};
    dataHeader.count = 1;
    dataHeader.blockId = 7;
    auto &metrics = dbiParser.memoryChartMetrics_[key];
    ParseRecordPayload(dbiParser, key, dataHeader, Communication::Serialize(header, record));
    const auto typeIndex = static_cast<uint32_t>(type);
    EXPECT_EQ(metrics.typeProcessed[typeIndex], 1U);
    EXPECT_EQ(metrics.typeFailed[typeIndex], 0U);
    ASSERT_FALSE(metrics.memoryRecords.empty());
    EXPECT_EQ(metrics.memoryRecords.front().blockId, dataHeader.blockId);
}

struct DavRecordCase {
    uint8_t recordId;
    RecordType expectedType;
    bool smallC0;
    uint16_t nValue;
    uint32_t dValue;
    uint64_t rowsPerMatrix;
    uint64_t srcBytesPerRow;
    uint64_t dstBytesPerRow;
    uint64_t dstRowStride;
    uint16_t dstZStride;
};

class DavRecordDispatch : public testing::TestWithParam<DavRecordCase> {};
}

TEST_P(DavRecordDispatch, parses_reported_type_and_preserves_row_order)
{
    const auto &test = GetParam();
    DmaMovNd2nzDavRecord record{};
    record.recordId = test.recordId;
    record.dataType = DataType::DATA_B16;
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    record.smallC0 = test.smallC0;
    record.nValue = test.nValue;
    record.dValue = test.dValue;
    record.ndNum = 2;
    const bool isDn = test.expectedType == RecordType::DMA_MOV_DN2NZ_D;
    record.loop1SrcStride = isDn ? 32 : 64;
    record.loop2DstStride = 2;
    record.loop3DstStride = test.dstZStride;
    record.loop4SrcStride = 960;
    record.loop4DstStride = 256;

    DBIDataHeader header{};
    header.count = 1;
    header.blockId = 7;
    DBIParser parser("");
    auto &metrics = parser.memoryChartMetrics_[0];
    ParseRecordPayload(parser, 0, header, SerializeRecord(test.expectedType, record));
    const auto expectedTypeIndex = static_cast<size_t>(test.expectedType);
    EXPECT_EQ(metrics.typeProcessed[expectedTypeIndex], 1U);
    EXPECT_EQ(metrics.typeFailed[expectedTypeIndex], 0U);
    const auto &records = metrics.memoryRecords;
    ASSERT_EQ(records.size(), test.rowsPerMatrix * record.ndNum);
    const bool smallDn = test.smallC0 && isDn;
    const uint64_t sourceRows = isDn ? test.dValue : test.nValue;
    const uint64_t dstRows = ((test.dValue + 15) / 16) * test.nValue;
    uint64_t sourceBytes = 0;
    uint64_t destinationBytes = 0;
    for (size_t i = 0; i < records.size(); ++i) {
        SCOPED_TRACE(i);
        const auto matrix = i / test.rowsPerMatrix;
        const auto row = i % test.rowsPerMatrix;
        EXPECT_EQ(records[i].blockId, header.blockId);
        EXPECT_EQ(records[i].pc, record.pc);
        EXPECT_EQ(records[i].src, record.srcMemType);
        EXPECT_EQ(records[i].dst, record.dstMemType);
        const uint64_t srcBase = record.src + matrix * 960;
        const uint64_t dstBase = record.dst + matrix * 8192;
        if (!test.smallC0) {
            const auto z = row / test.nValue;
            const auto n = row % test.nValue;
            EXPECT_EQ(records[i].srcAddr, row < sourceRows ? srcBase + row * record.loop1SrcStride : 0U);
            EXPECT_EQ(records[i].dstAddr, row < dstRows ? dstBase + z * test.dstZStride * 32 + n * 64 : 0U);
            EXPECT_EQ(records[i].srcMemSize, row < sourceRows ? test.srcBytesPerRow : 0U);
            EXPECT_EQ(records[i].dstMemSize, row < dstRows ? 32U : 0U);
        } else {
            EXPECT_EQ(records[i].srcAddr, srcBase + row * record.loop1SrcStride);
            EXPECT_EQ(records[i].dstAddr, dstBase + row * test.dstRowStride);
            EXPECT_EQ(records[i].srcMemSize, test.srcBytesPerRow);
            EXPECT_EQ(records[i].dstMemSize, smallDn && row != 0 ? 0U : test.dstBytesPerRow);
        }
        sourceBytes += records[i].srcMemSize;
        destinationBytes += records[i].dstMemSize;
    }
    if (!test.smallC0) {
        EXPECT_EQ(sourceBytes, record.ndNum * sourceRows * test.srcBytesPerRow);
        EXPECT_EQ(destinationBytes, record.ndNum * dstRows * 32U);
    }
}

INSTANTIATE_TEST_SUITE_P(NdDnAndC0Modes, DavRecordDispatch, testing::Values(
    DavRecordCase{1, RecordType::DMA_MOV_ND2NZ_DAV, false, 8, 23, 16, 46, 32, 64, 37},
    DavRecordCase{1, RecordType::DMA_MOV_ND2NZ_DAV, false, 8, 23, 16, 46, 32, 64, 47},
    DavRecordCase{0, RecordType::DMA_MOV_DN2NZ_D, false, 8, 23, 23, 16, 32, 64, 37},
    DavRecordCase{0, RecordType::DMA_MOV_DN2NZ_D, false, 8, 23, 23, 16, 32, 64, 47},
    DavRecordCase{0, RecordType::DMA_MOV_DN2NZ_D, false, 8, 2, 8, 16, 32, 64, 1},
    DavRecordCase{1, RecordType::DMA_MOV_ND2NZ_DAV, true, 8, 3, 8, 6, 8, 8, 1},
    DavRecordCase{0, RecordType::DMA_MOV_DN2NZ_D, true, 8, 3, 3, 16, 64, 0, 1},
    DavRecordCase{0, RecordType::DMA_MOV_DN2NZ_D, true, 7, 3, 3, 14, 64, 0, 1},
    DavRecordCase{1, RecordType::DMA_MOV_ND2NZ_DAV, false, 1, 16, 1, 32, 32, 64, 1},
    DavRecordCase{1, RecordType::DMA_MOV_ND2NZ_DAV, false, 1, 24, 2, 48, 32, 64, 1}));

TEST(DBIParser, test_parse_nd_dn2nz_prefetch)
{
    DBIParser parser("");
    DmaMovNd2nzDavRecord record{};
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.dataType = DataType::DATA_B8;
    record.ndNum = 1;
    record.nValue = 2;
    record.dValue = 1;

    record.cachePolicy = 0x3;
    ParseDavRecord(parser, RecordType::DMA_MOV_DN2NZ_D, record, 0);
    const auto &dn = parser.memoryChartMetrics_[0].memoryRecords;
    ASSERT_EQ(dn.size(), 1U);
    EXPECT_EQ(dn[0].srcMemSize, 2U);
    EXPECT_EQ(dn[0].dstMemSize, 0U);

    record.recordId = 1;
    record.smallC0 = true;
    for (uint8_t policy : {0xb, 0xf}) {
        record.cachePolicy = policy;
        ParseDavRecord(parser, RecordType::DMA_MOV_ND2NZ_DAV, record, policy);
        const auto &nd = parser.memoryChartMetrics_[policy].memoryRecords;
        ASSERT_EQ(nd.size(), 2U);
        for (const auto &row : nd) {
            EXPECT_EQ(row.srcMemSize, 1U);
            EXPECT_EQ(row.dstMemSize, 0U);
        }
    }
}

TEST(DBIParser, consumes_empty_dav_transfers_and_keeps_the_next_record)
{
    DmaMovNd2nzDavRecord transfer{};
    transfer.recordId = 0; // DN
    transfer.dataType = DataType::DATA_B16;
    transfer.srcMemType = MemType::GM;
    transfer.dstMemType = MemType::L1;
    transfer.ndNum = 1;
    transfer.nValue = 1;
    transfer.dValue = 1;

    auto noMatrix = transfer;
    noMatrix.ndNum = 0;
    auto noN = transfer;
    noN.nValue = 0;
    auto noD = transfer;
    noD.dValue = 0;
    transfer.pc = 0x4000;
    transfer.src = 0x1000;
    transfer.dst = 0x2000;

    constexpr auto recordType = RecordType::DMA_MOV_DN2NZ_D;
    DBIDataHeader header{};
    header.count = 4;
    header.blockId = 7;
    DBIParser parser("");
    auto &metrics = parser.memoryChartMetrics_[0];
    const auto payload = SerializeRecord(recordType, noMatrix) + SerializeRecord(recordType, noN) +
        SerializeRecord(recordType, noD) + SerializeRecord(recordType, transfer);
    ParseRecordPayload(parser, 0, header, payload);

    const auto typeIndex = static_cast<size_t>(RecordType::DMA_MOV_DN2NZ_D);
    EXPECT_EQ(metrics.typeProcessed[typeIndex], 4U);
    EXPECT_EQ(metrics.typeFailed[typeIndex], 0U);
    EXPECT_EQ(metrics.droppedRecord, 0U);
    ASSERT_EQ(metrics.memoryRecords.size(), 1U);
    const auto &record = metrics.memoryRecords.front();
    EXPECT_EQ(record.blockId, header.blockId);
    EXPECT_EQ(record.pc, transfer.pc);
    EXPECT_EQ(record.srcAddr, transfer.src);
    EXPECT_EQ(record.dstAddr, transfer.dst);
    EXPECT_EQ(record.srcMemSize, 2U);
    EXPECT_EQ(record.dstMemSize, 32U);
}

TEST(DBIParser, rejects_unknown_dav_width_without_losing_following_records)
{
    DmaMovNd2nzDavRecord record{};
    record.nValue = 1;
    record.dValue = 2;
    record.ndNum = 1;
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    constexpr auto recordType = RecordType::DMA_MOV_ND2NZ_DAV;
    record.dataType = static_cast<DataType>(0xff);
    auto payload = SerializeRecord(recordType, record);
    for (auto type : {DataType::DATA_B8, DataType::DATA_B16, DataType::DATA_B32}) {
        record.dataType = type;
        payload += SerializeRecord(recordType, record);
    }

    DBIParser parser("");
    DBIDataHeader header{};
    header.count = 4;
    ParseRecordPayload(parser, 0, header, payload);
    const auto &metrics = parser.memoryChartMetrics_.at(0);
    const auto typeIndex = static_cast<size_t>(RecordType::DMA_MOV_ND2NZ_DAV);
    EXPECT_EQ(metrics.invalidParam, 1U);
    EXPECT_EQ(metrics.typeProcessed[typeIndex], 4U);
    EXPECT_EQ(metrics.typeFailed[typeIndex], 1U);
    EXPECT_EQ(metrics.droppedRecord, 0U);
    ASSERT_EQ(metrics.memoryRecords.size(), 3U);
    EXPECT_EQ(metrics.memoryRecords[0].srcMemSize, 2U);
    EXPECT_EQ(metrics.memoryRecords[1].srcMemSize, 4U);
    EXPECT_EQ(metrics.memoryRecords[2].srcMemSize, 8U);
    for (const auto &entry : metrics.memoryRecords) {
        EXPECT_EQ(entry.dstMemSize, 32U);
    }
}

template <typename T>
class DBIRecordLogTest : public testing::Test {};

using DBIRecordLogTypes = testing::Types<MemRecord, MovRecord, LoadMX2DV2Record, MovV2Record, Set2DRecord,
    Load2DV2Record, Load2DV2DecRecord, Load2DTransposeRecord, DmaMovNd2nzRecord, DmaMovNd2nzDavRecord,
    MovAlignRecord, MovAlignV2Record, DmaMovRecord, FixL0CGMRecord, NdDMAOut2UbRecord, LoadStoreRecord, AtomRedRecord>;
TYPED_TEST_SUITE(DBIRecordLogTest, DBIRecordLogTypes);

TYPED_TEST(DBIRecordLogTest, record_log_respects_info_and_debug_levels)
{
    using namespace Utility;
    TypeParam record{};
    record.pc = 0x4000;
    auto &log = Log::GetLog();
    const auto oldLevel = log.GetLogLv();
    std::string infoOutput;
    std::string debugOutput;
    {
        LogCaptureGuard capture(&infoOutput);
        log.lv_ = LogLv::INFO;
        DBIHelper::Instance().PrintRecord(record);
    }
    {
        LogCaptureGuard capture(&debugOutput);
        log.lv_ = LogLv::DEBUG;
        DBIHelper::Instance().PrintRecord(record);
    }
    log.lv_ = oldLevel;
    EXPECT_TRUE(infoOutput.empty());
    EXPECT_NE(debugOutput.find("DBI record "), std::string::npos);
    const char *expectedField = std::is_same<TypeParam, FixL0CGMRecord>::value ? "nSize:0" : "pc:0x4000";
    EXPECT_NE(debugOutput.find(expectedField), std::string::npos);
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseMemoryChart
 * |  用例名  | test_parse_dma_mov_nd2nz_dav_record_normal_mode_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_dma_mov_nd2nz_dav_record_normal_mode_expect_return_true)
{
    DBIParser dbiParser("");
    DmaMovNd2nzDavRecord record{};
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    record.smallC0 = false;
    record.dataType = DataType::DATA_B8;
    record.ndNum = 2;
    record.dValue = 10;
    record.nValue = 3;
    record.loop1SrcStride = 10;
    record.loop2DstStride = 8;
    record.loop3DstStride = 16;
    record.loop4SrcStride = 32;
    record.loop4DstStride = 64;
    ParseDavRecord(dbiParser, RecordType::DMA_MOV_ND2NZ_DAV, record, 0);
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 6);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].srcMemSize, 10);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].dstMemSize, 32);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].srcAddr, 0x1034);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[5].dstAddr, 0x2a00);
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseMemoryChart
 * |  用例名  | test_parse_dma_mov_nd2nz_dav_record_small_c0_mode_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_dma_mov_nd2nz_dav_record_small_c0_mode_expect_return_true)
{
    DBIParser dbiParser("");
    DmaMovNd2nzDavRecord record{};
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    record.smallC0 = true;
    record.dataType = DataType::DATA_B16;
    record.ndNum = 1;
    record.dValue = 3;
    record.nValue = 5;
    record.loop1SrcStride = 6;
    record.loop4DstStride = 4;
    ParseDavRecord(dbiParser, RecordType::DMA_MOV_ND2NZ_DAV, record, 0);
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 5);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[4].srcMemSize, 6);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[4].dstMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[4].srcAddr, 0x1018);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[4].dstAddr, 0x2020);
}


/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseMovAlignV2Record
 * |  用例名  | test_parse_mov_align2d_record_with_unaligned_ub_to_gm_expect_parse_correct
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_mov_align2d_record_with_unaligned_ub_to_gm_expect_parse_correct)
{
    DBIParser dbiParser("");
    uint32_t key = 0;
    ASSERT_EQ(dbiParser.memoryChartMetrics_[key].memoryRecords.size(), 0); // manual insert key into chart metrics
    std::string buffer(sizeof(MovAlignV2Record), 0);
    MovAlignV2Record record{};
    record.srcMemType = MemType::UB;
    record.dstMemType = MemType::GM;
    record.dstStride = 64;
    record.srcStride = 32;
    record.loop1DstStride = 128;
    record.loop2DstStride = 64;
    record.loop1SrcStride = 96;
    record.loop2SrcStride = 32;
    record.loop1Size = 1;
    record.loop2Size = 1;
    record.nBurst = 2;
    record.lenBurst = 48;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    if (!memcpy_s(&buffer[0], sizeof(MovAlignV2Record), &record, sizeof(MovAlignV2Record)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_TRUE(dbiParser.ParseMovAlignV2Record(buffer, index, key, 0));
    // ub is 48b per bust, unaligned.
    printf("before insert %zu %zu\n", dbiParser.memoryChartMetrics_.size(), dbiParser.memoryChartMetrics_[0].memoryRecords.size());
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 2);
    ASSERT_TRUE(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize == 64u);
    ASSERT_TRUE(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstMemSize == 48u);
    ASSERT_TRUE(dbiParser.memoryChartMetrics_[0].memoryRecords[1].srcMemSize == 64u);
    ASSERT_TRUE(dbiParser.memoryChartMetrics_[0].memoryRecords[1].dstMemSize == 48u);
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseMemoryChart
 * |  用例名  | test_parse_dma_mov_dn2nz_dav_expect_parse_correct
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_dma_mov_dn2nz_dav_expect_parse_correct)
{
    DBIParser dbiParser("");

    uint32_t key = 0;
    ASSERT_EQ(dbiParser.memoryChartMetrics_[key].memoryRecords.size(), 0); // manual insert key into chart metrics
    DmaMovNd2nzDavRecord record{};
    record.loop4SrcStride = 960;
    record.loop1SrcStride = 32;
    record.dValue = 24;
    record.nValue = 8;
    record.ndNum = 2;
    record.loop2DstStride = 2;
    record.loop3DstStride = 37;
    record.loop4DstStride = 256;
    record.smallC0 = 0;
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.dataType = Common::DataType::DATA_B16;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    ParseDavRecord(dbiParser, RecordType::DMA_MOV_DN2NZ_D, record, key);
    ASSERT_EQ(dbiParser.memoryChartMetrics_[key].memoryRecords.size(), record.dValue * record.ndNum);
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize, record.nValue * 2); // b16
    const auto &records = dbiParser.memoryChartMetrics_[key].memoryRecords;
    EXPECT_EQ(records[1].dstAddr, record.dst + 64);
    EXPECT_EQ(records[1].dstMemSize, 32U);
    EXPECT_EQ(records[record.nValue].dstAddr, record.dst + 37 * 32);
    EXPECT_EQ(records[record.nValue].dstMemSize, 32U);
}
/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseNdDMAOut2UbRecord
 * |  用例名  | test_parse_NdDMAOut2UbRecord_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */
TEST(DBIParser, test_parse_NdDMAOut2UbRecord_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(NdDMAOut2UbRecord), 0);
    NdDMAOut2UbRecord record{};
    LoopInfo info = {5, 10, 1, 2, 3};
    for (auto & i : record.loop) {
        i = info;
    }
    record.coreID = 0;
    record.dataType = DataType::DATA_B8;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    if (memcpy_s(&buffer[0], sizeof(NdDMAOut2UbRecord), &record, sizeof(NdDMAOut2UbRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    dbiParser.memoryChartMetrics_[0] = {};
    ASSERT_TRUE(dbiParser.ParseNdDMAOut2UbRecord(buffer, index, 0, 0));
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), pow(6, 5));
}

/**
 * |  用例集 | DBIParser
 * | 测试函数 | ParseLoad2DV2DecRecord
 * |  用例名  | test_parse_load2dv2dec_record_expect_return_true
 * | 用例描述 | 输入有效值，返回true
 */

TEST(DBIParser, test_parse_load2dv2dec_record_expect_return_true)
{
    DBIParser dbiParser("");
    std::string buffer(sizeof(Load2DV2DecRecord), 0);
    Load2DV2DecRecord record{};
    record.srcMemType = MemType::GM;
    record.dstMemType = MemType::L1;
    record.decompMode = 0;
    record.srcStride = 1;
    record.kStartPos = 0;
    record.mStartPos = 0;
    record.kStep = 1;
    record.mStep = 1;
    record.src = 0x1000;
    record.dst = 0x2000;
    record.pc = 0x4000;
    if (memcpy_s(&buffer[0], sizeof(Load2DV2DecRecord), &record, sizeof(Load2DV2DecRecord)) != EOK) {
        printf("memcpy_s failed\n");
    }
    std::size_t index = 0;
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 0);
    ASSERT_TRUE(dbiParser.ParseLoad2DV2DecRecord(buffer, index, 0, 0));
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 1);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize, 512);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstMemSize, 512);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcAddr, 0x1000);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstAddr, 0x2000);
}

TEST(DBIParser, test_parse_LD_load_store_record_expect_return_true)
{
    DBIParser dbiParser("");
    LoadStoreRecord record{};
    record.reg = 0x110000;
    record.addr = 0x100000;
    record.size = 8;
    record.coreID = 0;
    record.memType = MemType::GM;
    record.simtType = SimtType::LD;
    record.dataType = OperandType::DATA_B64;

    Load2DV2Record next{};
    next.srcMemType = MemType::L1;
    next.dstMemType = MemType::L0A;
    next.pc = 0x4000;
    DBIDataHeader header{};
    header.count = 2;
    const auto payload = SerializeRecord(RecordType::SIMT_LOAD_STORE, record) +
        SerializeRecord(RecordType::LOAD_2DV2, next);
    ParseRecordPayload(dbiParser, 0, header, payload);
    const auto &metrics = dbiParser.memoryChartMetrics_.at(0);
    EXPECT_EQ(metrics.typeProcessed[static_cast<size_t>(RecordType::SIMT_LOAD_STORE)], 1U);
    EXPECT_EQ(metrics.typeProcessed[static_cast<size_t>(RecordType::LOAD_2DV2)], 1U);
    EXPECT_EQ(metrics.droppedRecord, 0U);
    ASSERT_EQ(metrics.memoryRecords.size(), 2U);
    EXPECT_EQ(metrics.memoryRecords.back().pc, next.pc);
    EXPECT_EQ(metrics.memoryRecords.back().dst, MemType::L0A);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].src, MemType::GM);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dst, MemType::REG);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcAddr, 0x100000);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstAddr, 0x110000);
}

TEST(DBIParser, test_parse_ST_load_store_record_expect_return_true)
{
    DBIParser dbiParser("");
    LoadStoreRecord record{};
    record.reg = 0x110000;
    record.addr = 0x100000;
    record.size = 8;
    record.coreID = 0;
    record.memType = MemType::GM;
    record.simtType = SimtType::ST;
    record.dataType = OperandType::DATA_B64;

    DBIDataHeader header{};
    header.count = 1;
    ParseRecordPayload(dbiParser, 0, header, SerializeRecord(RecordType::SIMT_LOAD_STORE, record));
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 1);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].src, MemType::REG);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dst, MemType::GM);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcAddr, 0x110000);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstAddr, 0x100000);
}

TEST(DBIParser, test_parse_ATOM_GM_record_expect_return_true)
{
    DBIParser dbiParser("");
    AtomRedRecord record{};
    record.src = 0x100000;           // 内存地址
    record.dst = 0x110000;           // 寄存器地址
    record.size = 4;                  // 数据大小
    record.coreID = 0;
    record.memType = MemType::GM;     // GM 内存类型
    record.simtType = SimtType::ATOM;
    record.dataType = OperandType::DATA_S32;

    DBIDataHeader header{};
    header.count = 1;
    ParseRecordPayload(dbiParser, 0, header, SerializeRecord(RecordType::SIMT_ATOM_RED, record));
    // ATOM 是读-修改-写操作，应该产生两个内存记录：读取路径和写回路径
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 2);

    // 验证读取路径：GM -> REG
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize, 4);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstMemSize, 4);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].src, MemType::GM);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dst, MemType::REG);

    // 验证写回路径：REG -> GM
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].srcMemSize, 4);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].dstMemSize, 4);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].src, MemType::REG);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[1].dst, MemType::GM);
}

TEST(DBIParser, test_parse_RED_UB_record_expect_return_true)
{
    DBIParser dbiParser("");
    AtomRedRecord record{};
    record.src = 0x80000;            // UB 内存地址
    record.dst = 0x110000;           // 寄存器地址
    record.size = 8;                  // 数据大小
    record.coreID = 1;
    record.memType = MemType::UB;     // UB 内存类型
    record.simtType = SimtType::RED;
    record.dataType = OperandType::DATA_S64;

    DBIDataHeader header{};
    header.count = 1;
    ParseRecordPayload(dbiParser, 0, header, SerializeRecord(RecordType::SIMT_ATOM_RED, record));
    // RED 是读-修改操作，应该产生一个内存记录
    ASSERT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords.size(), 1);

    // 验证读取路径：UB -> REG
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].srcMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dstMemSize, 8);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].src, MemType::UB);
    EXPECT_EQ(dbiParser.memoryChartMetrics_[0].memoryRecords[0].dst, MemType::REG);
}
