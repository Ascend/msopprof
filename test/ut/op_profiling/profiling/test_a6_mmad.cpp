/* -------------------------------------------------------------------------
 * This file is part of the MindStudio project.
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
#include <cstdint>
#include <algorithm>
#include <vector>
#include <string>
#include <fstream>
#include <cstdio>
#define private public
#define protected public
#include "profiling/device/data_visualize/roofline.h"
#include "profiling/device/data_visualize/pmu_calculator.h"
#include "smart_pointer.h"
#undef private
#undef protected
#define __aicore__
#define __gm__
#define __cc__
#define __ca__
#define __cb__
#define __NPU_ARCH__ 9201
static int64_t get_coreid() { return 0; }
#include "plugin/operand_record/recorder.h"
#undef MSOPPROF_REPORT
#define MSOPPROF_REPORT(func, ...) static void Probe_##func(EXTRA_PARAMS_DEC, ## __VA_ARGS__)
#include "plugin/operand_record/operand_record_stub/cube_instructions.cpp"
#undef MSOPPROF_REPORT
#undef __NPU_ARCH__

#define MSBitAtInit MmadBindingsAtInit
#include "plugin/operand_record/dynamic_bind.cpp"
#undef MSBitAtInit

using namespace Common;
namespace {
struct CapturedBind {
    InstrType id;
    std::string symbol;
    std::vector<uint16_t> args;
    InstrForCore core;
    InstrForArch arch;
};
std::vector<CapturedBind> captured;
using Probe = void (*)(uint8_t *, uint64_t, uint32_t, void *, void *, void *, uint64_t);
struct ProbeCase { uint32_t id; Probe probe; OperandType dtype; bool mx; bool scaleA; };
const ProbeCase cases[] = {
    {491, Probe_mad_u8, OperandType::DATA_U8, false, false},
    {492, Probe_mad_s8s4_c310, OperandType::DATA_S8, false, false},
    {493, Probe_mad_f16s4_c310, OperandType::DATA_F16, false, false},
    {494, Probe_mad_f16s8_c310, OperandType::DATA_F16, false, false},
    {495, Probe_mad_f16e4m3_c310, OperandType::DATA_F16, false, false},
    {496, Probe_mad_f16e5m2_c310, OperandType::DATA_F16, false, false},
    {497, Probe_mad_bf16s4_c310, OperandType::DATA_BF16, false, false},
    {498, Probe_mad_bf16s8_c310, OperandType::DATA_BF16, false, false},
    {499, Probe_mad_bf16e4m3_c310, OperandType::DATA_BF16, false, false},
    {500, Probe_mad_bf16e5m2_c310, OperandType::DATA_BF16, false, false},
    {501, Probe_mmad_mx_e4m3e1m2x2, OperandType::DATA_E4M3, true, true},
    {502, Probe_mmad_mx_e4m3e2m1x2, OperandType::DATA_E4M3, true, true},
    {503, Probe_mmad_mx_e5m2e1m2x2, OperandType::DATA_E5M2, true, true},
    {504, Probe_mmad_mx_e5m2e2m1x2, OperandType::DATA_E5M2, true, true},
    {505, Probe_mmad_mx_hif4hif4, OperandType::DATA_HIF4, true, true},
    {506, Probe_mmad_mx_e4m3hif4, OperandType::DATA_E4M3, true, true},
    {507, Probe_mmad_mx_e5m2hif4, OperandType::DATA_E5M2, true, true},
    {508, Probe_mmad_mx_f16e2m1x2, OperandType::DATA_F16, true, false},
    {509, Probe_mmad_mx_bf16e2m1x2, OperandType::DATA_BF16, true, false},
};
std::vector<uint8_t> NewBuffer()
{
    uint64_t block = 0;
    EXPECT_TRUE(TryGetBlockIdx(block));
    return std::vector<uint8_t>(sizeof(OperandHeader) + (block + 1) * sizeof(BlockOperandRecords), 0);
}
OperandRecord ReadRecord(std::vector<uint8_t> &buffer, OperandType type)
{
    uint64_t block = 0;
    EXPECT_TRUE(TryGetBlockIdx(block));
    auto *records = reinterpret_cast<BlockOperandRecords *>(buffer.data() + sizeof(OperandHeader));
    return records[block].simdRecord.records[static_cast<uint32_t>(type)];
}
uint64_t Config(uint32_t m, uint32_t k, uint32_t n, bool gemv = false)
{
    return m | (static_cast<uint64_t>(k) << 12U) | (static_cast<uint64_t>(n) << 24U) |
        (static_cast<uint64_t>(!gemv) << 61U);
}
}
void Bind(InstrType id, const std::string &symbol, const std::vector<uint16_t> &args,
          InstrForCore core, InstrForArch arch)
{
    captured.push_back({id, symbol, args, core, arch});
}

TEST(A6Mmad, all_19_ids_use_existing_binding_signature_and_four_instruction_arguments)
{
    captured.clear();
    MmadBindingsAtInit();
    size_t count = 0;
    for (const auto &binding : captured) {
        const auto id = static_cast<uint32_t>(binding.id);
        if (id < 491 || id > 509) {
            EXPECT_EQ(binding.arch, InstrForArch::ARCH_ALL);
            continue;
        }
        EXPECT_EQ(id, 491U + count++);
        EXPECT_EQ(binding.core, InstrForCore::MIX);
        EXPECT_EQ(binding.args, (std::vector<uint16_t>{0, 1, 2, 3}));
        EXPECT_EQ(binding.arch, InstrForArch::ARCH_ALL);
        EXPECT_EQ(binding.symbol.find("__msopprof_report_"), 0U);
    }
    EXPECT_EQ(count, 19U);
}

TEST(A6Mmad, all_19_probes_write_expected_dtype_id_count_and_operand_total)
{
    for (const auto &item : cases) {
        SCOPED_TRACE(item.id);
        auto buffer = NewBuffer();
        item.probe(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(16, 64, 16));
        const auto record = ReadRecord(buffer, item.dtype);
        EXPECT_EQ(record.funcType, item.id);
        EXPECT_EQ(record.instructions, 1U);
        EXPECT_EQ(record.operands, item.mx ? (item.scaleA ? 34816U : 33792U) : 32768U);
    }
}

TEST(A6Mmad, aligned_tiles_and_repeated_calls_preserve_existing_profiler_counting)
{
    for (const auto &item : cases) {
        SCOPED_TRACE(item.id);
        auto buffer = NewBuffer();
        const uint64_t expected = 2ULL * 32 * 48 * 128 +
            (item.mx ? 128ULL * ((item.scaleA ? 32 : 0) + 48) : 0);
        for (int repeat = 0; repeat < 4; ++repeat) {
            item.probe(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(17, 128, 33));
        }
        const auto record = ReadRecord(buffer, item.dtype);
        EXPECT_EQ(record.instructions, 4U);
        EXPECT_EQ(record.operands, 4 * expected);
    }
}

TEST(A6Mmad, packed_source_scale_addresses_and_unrelated_control_bits_do_not_change_flops)
{
    for (const auto &item : cases) {
        SCOPED_TRACE(item.id);
        auto buffer = NewBuffer();
        auto *a = reinterpret_cast<void *>((0x400ULL << 32U) | 0x2000ULL);
        auto *b = reinterpret_cast<void *>((0x800ULL << 32U) | 0x3000ULL);
        const auto config = Config(16, 64, 16) | (3ULL << 55U) | (3ULL << 62U);
        item.probe(buffer.data(), 0, 0, nullptr, a, b, config);
        const auto record = ReadRecord(buffer, item.dtype);
        EXPECT_EQ(record.operands, item.mx ? (item.scaleA ? 34816U : 33792U) : 32768U);
        item.probe(nullptr, 0, 0, nullptr, a, b, config);
    }
}

TEST(A6Mmad, gemv_mode_is_distinct_from_one_row_gemm_and_old_a5_mx_remains_unchanged)
{
    auto buffer = NewBuffer();
    Probe_mad_e4m3_e4m3(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(1, 65, 16, true));
    EXPECT_EQ(ReadRecord(buffer, OperandType::DATA_E4M3).operands, 40960U);
    buffer = NewBuffer();
    Probe_mad_e4m3_e4m3(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(1, 65, 16));
    EXPECT_EQ(ReadRecord(buffer, OperandType::DATA_E4M3).operands, 49152U);
    buffer = NewBuffer();
    Probe_mad_mx_e4m3_e4m3(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(16, 64, 16));
    EXPECT_EQ(ReadRecord(buffer, OperandType::DATA_E4M3).operands, 34816U);
}

// The existing binding table is shared by architectures. Older devices need symbols,
// while the A6-only instruction bodies must not record on those devices.
#define __NPU_ARCH__ 3101
#define MSOPPROF_REPORT(func, ...) static void A5Probe_##func(EXTRA_PARAMS_DEC, ## __VA_ARGS__)
#include "plugin/operand_record/operand_record_stub/cube_instructions.cpp"
#undef MSOPPROF_REPORT
#undef __NPU_ARCH__

TEST(A6Mmad, new_instruction_symbols_are_no_ops_when_compiled_for_a5)
{
    const Probe probes[] = {
        A5Probe_mad_u8,
        A5Probe_mad_s8s4_c310,
        A5Probe_mad_f16s4_c310,
        A5Probe_mad_f16s8_c310,
        A5Probe_mad_f16e4m3_c310,
        A5Probe_mad_f16e5m2_c310,
        A5Probe_mad_bf16s4_c310,
        A5Probe_mad_bf16s8_c310,
        A5Probe_mad_bf16e4m3_c310,
        A5Probe_mad_bf16e5m2_c310,
        A5Probe_mmad_mx_e4m3e1m2x2,
        A5Probe_mmad_mx_e4m3e2m1x2,
        A5Probe_mmad_mx_e5m2e1m2x2,
        A5Probe_mmad_mx_e5m2e2m1x2,
        A5Probe_mmad_mx_hif4hif4,
        A5Probe_mmad_mx_e4m3hif4,
        A5Probe_mmad_mx_e5m2hif4,
        A5Probe_mmad_mx_f16e2m1x2,
        A5Probe_mmad_mx_bf16e2m1x2,
    };
    auto buffer = NewBuffer();
    for (auto probe : probes) {
        probe(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(16, 64, 16));
    }
    EXPECT_TRUE(std::all_of(buffer.begin(), buffer.end(), [](uint8_t byte) { return byte == 0; }));
}

TEST(A6Mmad, hif4_has_a_distinct_name_and_four_bit_width)
{
    EXPECT_EQ(GetDataBits(OperandType::DATA_HIF4), 4U);
    EXPECT_EQ(OperandTypeStrMap.at(OperandType::DATA_HIF4), "HIF4");
    EXPECT_EQ(GetDataBits(OperandType::DATA_B4), 4U);
    EXPECT_EQ(OperandTypeStrMap.at(OperandType::DATA_B4), "B4");
    EXPECT_NE(OperandType::DATA_HIF4, OperandType::DATA_B4);
}

TEST(A6Mmad, hif4_production_record_survives_host_binary_parsing_in_its_own_slot)
{
    auto buffer = NewBuffer();
    Probe_mmad_mx_hif4hif4(buffer.data(), 0, 0, nullptr, nullptr, nullptr, Config(16, 64, 16));
    struct ScopedFile {
        const char *path;
        ~ScopedFile() { std::remove(path); }
    } file{"test/ut/resources/a6_hif4_operand_roundtrip.bin"};
    {
        std::ofstream output(file.path, std::ios::binary);
        ASSERT_TRUE(output.is_open());
        output.write(reinterpret_cast<const char *>(buffer.data()), buffer.size());
        ASSERT_TRUE(output.good());
    }
    Profiling::DataHandlerOf91095 handler(ChipType::ASCEND960, Profiling::DefaultDeviceInfoForA6);
    handler.ParseOperandRecords(file.path);
    uint64_t block = 0;
    ASSERT_TRUE(TryGetBlockIdx(block));
    ASSERT_EQ(handler.operandRecords_.size(), block + 1);
    const auto &records = handler.operandRecords_.at(block).simdMap;
    EXPECT_EQ(records.at(OperandType::DATA_HIF4).instructions, 1U);
    EXPECT_EQ(records.at(OperandType::DATA_HIF4).operands, 34816U);
    EXPECT_EQ(records.at(OperandType::DATA_B4).instructions, 0U);
    EXPECT_EQ(records.at(OperandType::DATA_B4).operands, 0U);
    const auto cube = handler.GetOperandRecordMap(0, "cube0", OpType::CUBE);
    EXPECT_EQ(cube.simdMap.at(OperandType::DATA_HIF4).instructions, 1U);
    EXPECT_EQ(cube.simdMap.at(OperandType::DATA_HIF4).operands, 34816U);
    const size_t oldThreadBytes = static_cast<size_t>(OperandType::DATA_HIF4) * sizeof(OperandRecord) +
        SIMT_THREAD_GAP;
    std::vector<char> oldLayout(sizeof(OperandHeader) + (MAX_THREAD_NUM + 1) * oldThreadBytes + BLOCK_GAP, 0);
    {
        std::ofstream output(file.path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(output.is_open());
        output.write(oldLayout.data(), oldLayout.size());
        ASSERT_TRUE(output.good());
    }
    Profiling::DataHandler oldInput;
    oldInput.ParseOperandRecords(file.path);
    EXPECT_TRUE(oldInput.operandRecords_.empty()); // Old slot layout must not be silently reinterpreted.
}

TEST(A6Mmad, hif4_reaches_fp4_cube_and_float_vector_statistics_without_reclassifying_b4)
{
    std::unique_ptr<Profiling::DataHandler> handler = Utility::MakeUnique<Profiling::DataHandler>();
    Visualize::ComputeLoadBlockDetail cube{};
    cube.blockType = "cube0";
    cube.operandRecordMap.simdMap[OperandType::DATA_HIF4] = {1, 34816, 505};
    cube.operandRecordMap.simdMap[OperandType::DATA_E2M1] = {1, 1000, 0};
    cube.operandRecordMap.simdMap[OperandType::DATA_S8] = {1, 512, 0};
    cube.operandRecordMap.simdMap[OperandType::DATA_B4] = {1, 128, 0};
    Visualize::ComputeLoadBlockDetail vector{};
    vector.blockType = "vector0";
    vector.operandRecordMap.simtMap[OperandType::DATA_HIF4] = {1, 100, 0};
    vector.operandRecordMap.simtMap[OperandType::DATA_B4] = {1, 50, 0};
    handler->computeLoadBlockDetailVec_ = {cube, vector};
    auto info = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    auto pmu = Utility::MakeShared<Visualize::BasicPmu>(handler);
    std::unique_ptr<Visualize::PmuCalculator> calculator = Utility::MakeUnique<Visualize::PmuCalculatorA5>();
    calculator->Init(pmu);
    Visualize::RoofLineOfA5 roofline(1800, 1, info, pmu, calculator);
    roofline.CalCubeBaseData(1);
    ASSERT_EQ(roofline.cubeProperties_.size(), 2U);
    EXPECT_EQ(roofline.cubeProperties_[0].computilityName, "Eighth Precision");
    EXPECT_EQ(roofline.cubeProperties_[0].fops, 35816U);
    EXPECT_EQ(roofline.cubeProperties_[1].computilityName, "Integer");
    EXPECT_EQ(roofline.cubeProperties_[1].fops, 512U);
    roofline.CalVecBaseData(1);
    ASSERT_EQ(roofline.vecSimtProperties_.size(), 2U);
    EXPECT_EQ(roofline.vecSimtProperties_[0].computilityName, "Float");
    EXPECT_EQ(roofline.vecSimtProperties_[0].fops, 100U);
    EXPECT_EQ(roofline.vecSimtProperties_[1].computilityName, "Integer");
    EXPECT_EQ(roofline.vecSimtProperties_[1].fops, 50U);
}

TEST(A6Mmad, operand_slot_mapping_preserves_a5_and_uses_one_vector_for_a6)
{
    for (const auto chip : {ChipType::ASCEND950, ChipType::ASCEND960}) {
        const uint16_t vectors = chip == ChipType::ASCEND960 ? 1 : 2;
        const uint16_t stride = vectors + 1;
        Profiling::DataHandlerOf91095 handler(chip, chip == ChipType::ASCEND960 ?
            Profiling::DefaultDeviceInfoForA6 : Profiling::DefaultDeviceInfoForA5);
        handler.operandRecords_.resize(2 * stride);
        for (uint16_t slot = 0; slot < 2 * stride; ++slot) {
            handler.operandRecords_[slot].simdMap[OperandType::DATA_F16] = {1, 100U + slot, 0};
        }
        for (uint16_t block = 0; block < 2; ++block) {
            const auto cube = handler.GetOperandRecordMap(block, "cube0", OpType::CUBE);
            EXPECT_EQ(cube.simdMap.at(OperandType::DATA_F16).operands, 100U + block * stride + vectors);
            const auto vector = handler.GetOperandRecordMap(block, "vector0", OpType::MIX);
            EXPECT_EQ(vector.simdMap.at(OperandType::DATA_F16).operands, 100U + block * stride);
        }
        for (uint16_t vector = 0; vector < 2 * vectors; ++vector) {
            const auto record = handler.GetOperandRecordMap(vector, "vector0", OpType::VECTOR);
            EXPECT_EQ(record.simdMap.at(OperandType::DATA_F16).operands,
                      100U + (vector / vectors) * stride + vector % vectors);
        }
        const auto secondVector = handler.GetOperandRecordMap(1, "vector1", OpType::MIX);
        if (vectors == 1) {
            EXPECT_TRUE(secondVector.simdMap.empty());
        } else {
            EXPECT_EQ(secondVector.simdMap.at(OperandType::DATA_F16).operands, 104U);
        }
    }
}
