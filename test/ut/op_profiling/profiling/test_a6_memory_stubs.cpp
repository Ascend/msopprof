/* -------------------------------------------------------------------------
 *  This file is part of the MindStudio project.
 * Copyright (c) 2026 Huawei Technologies Co.,Ltd.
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
#include <cstring>
#include <vector>
#include "common/dbi_defs.h"
#define __aicore__
#define __gm__
#ifndef __NPU_ARCH__
#define __NPU_ARCH__ 9201
#endif
constexpr bool PREFETCH_ENABLED = __NPU_ARCH__ == 9201;
#include "plugin/defs.h"
// Isolate host probe definitions from other architecture UT translation units.
namespace A6MemoryStubTest {
static int64_t get_coreid() { return 35; }
namespace Common { using namespace ::Common; }
#include "plugin/memory_chart/record_dma_mov.h"
#include "plugin/memory_chart/record_simt.h"
}
#undef __NPU_ARCH__
using namespace Common;

namespace {
template<class Record>
Record ReadA6StubRecord(const std::vector<uint8_t> &buffer, RecordType type)
{
    const auto offset = sizeof(BlockHeader) + sizeof(MemoryChartSegmentHeader);
    RecordHeader header{};
    std::memcpy(&header, buffer.data() + offset, sizeof(header));
    EXPECT_EQ(header.recordType, type);
    Record record{};
    std::memcpy(&record, buffer.data() + offset + sizeof(header), sizeof(record));
    return record;
}
}

TEST(A6MemoryStub, nddma_control_bits_preserve_payload_and_do_not_truncate_upper_ub_addresses)
{
    for (uint64_t dst : {0ULL, 256ULL * 1024, 320ULL * 1024, 384ULL * 1024 - 4}) {
        for (uint64_t controls : {0ULL, 1ULL << 58, 1ULL << 59, 3ULL << 58}) {
            std::vector<uint8_t> buffer(1024, 0);
            auto header = reinterpret_cast<BlockHeader *>(buffer.data());
            header->loop0StrideNdDma = 1U | (1ULL << 20);
            const uint64_t xm = (2ULL << 4) | (1ULL << 24) | (1ULL << 44);
            const uint64_t xt = 1U | (1ULL << 20) | controls;
            A6MemoryStubTest::Common::RecordNdDMAOut2Ub<DataType::DATA_B16>(
                {buffer.data(), 0x1234, 0, dst, 0x1000}, xm, xt);
            const auto record = ReadA6StubRecord<NdDMAOut2UbRecord>(buffer, RecordType::ND_DMA_OUT_TO_UB);
            EXPECT_EQ(record.dst, dst);
            EXPECT_EQ(record.src, 0x1000U);
            EXPECT_EQ(record.dataType, DataType::DATA_B16);
            EXPECT_EQ(record.loop[0].loopSize, 2U);
            EXPECT_EQ(record.loop[0].loopSrcStride, 1U);
            EXPECT_EQ(record.loop[0].loopDstStride, 1U);
            EXPECT_EQ(record.loop[4].loopSize, 1U);
        }
    }
}

TEST(A6MemoryStub, out_to_l1_prefetch_modes_preserve_pad_and_strides)
{
    for (uint64_t pad = 0; pad <= 8; ++pad) {
        for (uint64_t hint : {0U, 3U, 11U, 15U}) {
            std::vector<uint8_t> buffer(1024, 0);
            A6MemoryStubTest::Common::RecordMovV2Event<MemType::GM, MemType::L1, DataType::DATA_B8>(
                {buffer.data(), 0x1234, 0, 0x100, 0x1000},
                (pad << 56) | (hint << 60) | (2ULL << 4) | (3ULL << 25), 5ULL | (7ULL << 40));
            const auto record = ReadA6StubRecord<MovV2Record>(buffer, RecordType::MOV_V2_A5);
            EXPECT_EQ(record.padMode, static_cast<PadMode>(pad));
            EXPECT_EQ(record.nBurst, 2U);
            EXPECT_EQ(record.lenBurst, 3U);
            EXPECT_EQ(record.srcStride, 5U);
            EXPECT_EQ(record.dstStride, 7U);
            EXPECT_EQ(record.isL2Prefetch, PREFETCH_ENABLED && (hint == 3 || hint == 11 || hint == 15));
        }
    }
}

TEST(A6MemoryStub, private_offsets_scale_once_for_signed_b32_and_b16_elements)
{
    using namespace A6MemoryStubTest::Common;
    using Recorder = void (*)(RecordFixParams &&, MemType, int64_t);
    const std::pair<Recorder, uint64_t> cases[] = {
        {RecordLoadStoreEvent<OperandType::DATA_B32, SimtType::LDK>, 4},
        {RecordLoadStoreEvent<OperandType::DATA_B32, SimtType::STK>, 4},
        {RecordLoadStoreEvent<OperandType::DATA_U16, SimtType::LDK>, 2},
        {RecordLoadStoreEvent<OperandType::DATA_B16, SimtType::STK>, 2},
    };
    for (const auto &entry : cases) {
        for (int64_t offset : {-3, 0, 3}) {
            std::vector<uint8_t> buffer(1024, 0);
            entry.first({buffer.data(), 0x1234, 0, 5, 0x40}, MemType::PRIVATE, offset);
            const auto record = ReadA6StubRecord<LoadStoreRecord>(buffer, RecordType::SIMT_LOAD_STORE);
            EXPECT_EQ(record.addr, 0x40 + offset * entry.second);
            EXPECT_EQ(record.size, entry.second);
            EXPECT_EQ(record.memType, MemType::PRIVATE);
        }
    }
}
