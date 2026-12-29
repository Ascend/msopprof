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

#include <fstream>
#include <string>
#include "smart_pointer.h"
#define private public
#define protected public
#include "common/dbi_defs.h"
#include "profiling/device/data_visualize/warp_timeline_visualize.h"
#include "profiling/device/data_visualize/data_visualize.h"
#include "profiling/device/data_visualize/occupancy.h"
#include "profiling/device/data_visualize/pmu_calculator.h"
#include "profiling/device/data_visualize/timeline_parser/mc2_timeline_parser.h"
#include "profiling/device/data_visualize/timeline_parser/lccl_timeline_parser.h"
#include "profiling/device/data_visualize/timeline_parser/aicore_timeline_parser.h"
#include "common/hal_helper.h"
#undef private
#undef protected

using namespace Visualize;
using namespace Profiling;
using namespace Common;
using namespace Utility;
using namespace std;

TEST(AicoreTimelineBoundary, descriptor_names_validate_numbers_types_length_and_characters)
{
    GlobalMockObject::verify();
    auto &config = CustomInputConfig::Instance();
    const std::string path = "test/ut/resources/descriptor_boundaries.json";
    const auto load = [&](const nlohmann::json &names) {
        config.Reset();
        const nlohmann::json input = {{"mc2_trace_config", {{"descid_display", names}}}};
        EXPECT_TRUE(WriteFileByStream(path, input.dump()));
        std::string msg;
        return config.Load(path, msg);
    };
    ASSERT_TRUE(load({{"65535", "first"}, {"0x10000", "second-name"}}));
    EXPECT_EQ(config.GetMc2TraceConfig().descIdDisplay.size(), 2U);
    EXPECT_EQ(config.GetMc2TraceConfig().descIdDisplay.at(65535), "first");
    EXPECT_EQ(config.GetMc2TraceConfig().descIdDisplay.at(65536), "second-name");
    for (const auto &invalid :
        {nlohmann::json::array(), nlohmann::json{{"bad", "ignored"}}, nlohmann::json{{"65537", 123}},
            nlohmann::json{{"65538", std::string(65, 'a')}}, nlohmann::json{{"65539", "bad!"}}}) {
        EXPECT_FALSE(load(invalid));
    }
    nlohmann::json excessive = nlohmann::json::object();
    for (size_t i = 0; i < 1025; ++i) {
        excessive[std::to_string(i)] = "entry";
    }
    EXPECT_FALSE(load(excessive));
    EXPECT_TRUE(config.GetMc2TraceConfig().descIdDisplay.empty());
    config.Reset();
    RemoveAll(path);
}

TEST(AicoreTimelineBoundary, paired_timestamps_emit_only_events_inside_block_duration)
{
    GlobalMockObject::verify();
    std::unique_ptr<DataHandler> handler = MakeUnique<DataHandler>();
    auto info = MakeShared<OpBasicInfo>(handler);
    auto pmu = MakeShared<BasicPmu>(handler);
    AicoreTimelineParser parser(100, info, pmu);
    parser.aicpuFreq_ = 1000;
    parser.blockDuration_[{"vector", 0}] = {100, 1000};
    MsprofAicTimeStampInfoUpdate start {};
    start.blockId = 0;
    start.descId = TIME_STAMP_START;
    start.syscyc = 200;
    start.curPc = 16;
    start.type = "vector";
    auto end = start;
    end.syscyc = 300;
    auto ignored = start;
    ignored.descId = 1;
    auto outside = start;
    outside.descId = TIME_STAMP_START + 1;
    outside.syscyc = 1100;
    auto outsideEnd = outside;
    outsideEnd.syscyc = 1200;
    parser.ProcessAicoreData({ignored, start, end, outside, outsideEnd});
    auto json = parser.GetTimelineJson();
    ASSERT_EQ(json.size(), 1U);
    EXPECT_EQ(json[0]["ph"], "X");
    EXPECT_EQ(json[0]["dur"], 100);
    EXPECT_EQ(json[0]["args"]["code"], "");
}

TEST(AicoreTimelineBoundary, timestamp_core_types_support_old_and_new_device_formats)
{
    GlobalMockObject::verify();
    std::unique_ptr<DataHandler> handler = MakeUnique<DataHandler>();
    auto info = MakeShared<OpBasicInfo>(handler);
    auto pmu = MakeShared<BasicPmu>(handler);
    AicoreTimelineParser parser(0, info, pmu);
    std::vector<MsprofAicTimeStampInfo> input = {{10, 0, TIME_STAMP_START, 4},
        {20, CUBE_BLOCK_START_INDEX, TIME_STAMP_START, 8}};
    std::vector<MsprofAicTimeStampInfoUpdate> output;
    parser.GetTimeStampType(input, output);
    ASSERT_EQ(output.size(), 2U);
    EXPECT_EQ(output[0].type, AIV_BLOCK);
    EXPECT_EQ(output[1].type, AIC_BLOCK);
    EXPECT_EQ(output[1].blockId, 0U);
    for (auto series : {ChipProductType::ASCEND950_SERIES, ChipProductType::ASCEND910B_SERIES}) {
        parser.chipSeries_ = series;
        input = {{10, (1U << 16) | 3, TIME_STAMP_START, 4},
            {20, (25U << 16) | 4, TIME_STAMP_START, 8}};
        output.clear();
        parser.GetTimeStampType(input, output);
        ASSERT_EQ(output.size(), 2U);
        EXPECT_EQ(output[0].type, AIC_BLOCK);
        EXPECT_EQ(output[1].type, AIV_BLOCK);
        EXPECT_EQ(output[0].blockId, 3U);
        EXPECT_EQ(output[1].blockId, 4U);
    }
}

TEST(AicoreTimelineBoundary, custom_config_is_cached_and_timestamp_files_validate_records)
{
    GlobalMockObject::verify();
    std::unique_ptr<DataHandler> handler = MakeUnique<DataHandler>();
    auto info = MakeShared<OpBasicInfo>(handler);
    auto pmu = MakeShared<BasicPmu>(handler);
    const std::string root = "test/ut/resources/coverage_timestamps";
    RemoveAll(root);
    ASSERT_TRUE(MkdirRecusively(root + "/dump"));
    const std::string config = root + "/config.json";
    AicoreTimelineParser parser(100, info, pmu);
    auto &input = CustomInputConfig::Instance();
    input.Reset();
    ASSERT_TRUE(WriteFileByStream(config,
        R"({"mc2_trace_config":{"enable_block_time":false,"descid_display":{"65535":"custom"}}})"));
    std::string msg;
    ASSERT_TRUE(input.Load(config, msg));
    EXPECT_FALSE(input.GetMc2TraceConfig().enableBlockTime);
    EXPECT_EQ(input.GetMc2TraceConfig().descIdDisplay.at(65535), "custom");
    RemoveAll(config);
    EXPECT_FALSE(input.Load(config, msg));
    EXPECT_FALSE(msg.empty());
    EXPECT_TRUE(input.GetMc2TraceConfig().descIdDisplay.empty());
    ASSERT_TRUE(WriteFileByStream(config, R"({"mc2_trace_config":{"descid_display":{"65535":"updated"}}})"));
    ASSERT_TRUE(input.Load(config, msg));
    EXPECT_TRUE(msg.empty());
    EXPECT_EQ(input.GetMc2TraceConfig().descIdDisplay.at(65535), "updated");
    parser.outputPath_ = root;
    std::vector<MsprofAicTimeStampInfo> records;
    EXPECT_FALSE(parser.GetTimeStamp(records));
    ASSERT_TRUE(WriteFileByStream(root + "/dump/aic_timestamp.bin", "bad"));
    EXPECT_FALSE(parser.GetTimeStamp(records));
    const MsprofAicTimeStampInfo data[] = {{50, 0, TIME_STAMP_START, 4}, {200, 0, TIME_STAMP_START, 8}};
    WriteBinaryFile(root + "/dump/aic_timestamp.bin", reinterpret_cast<const char *>(data), sizeof(data));
    EXPECT_TRUE(parser.GetTimeStamp(records));
    EXPECT_EQ(records.size(), 1U);
    if (!records.empty()) {
        EXPECT_EQ(records[0].syscyc, 200U);
    }
    input.Reset();
    RemoveAll(root);
}

namespace {
constexpr int64_t TEST_AICORE_FREQ = 1000;
constexpr uint32_t TEST_CORE_TYPE_VEC0 = 0U;
constexpr uint32_t TEST_CORE_TYPE_VEC1 = 1U;
constexpr uint32_t TEST_CORE_TYPE_CUBE0 = 2U;

class ScopedAicoreFreqMock {
public:
    ScopedAicoreFreqMock() : oldFunc_(HalHelper::Instance().halGetDeviceInfo_) {
        HalHelper::Instance().halGetDeviceInfo_ = [](uint32_t, int32_t, int32_t, int64_t *value) {
            if (value != nullptr) {
                *value = TEST_AICORE_FREQ;
            }
            return DRV_ERROR_NONE;
        };
    }

    ~ScopedAicoreFreqMock() { HalHelper::Instance().halGetDeviceInfo_ = oldFunc_; }

private:
    halGetDeviceInfoFunc oldFunc_;
};

void WriteWarpTimelineBin(const std::string &outputPath, const std::vector<std::pair<uint64_t, uint64_t>> &warpTimes,
                          uint32_t coreId = 0, uint32_t coreType = TEST_CORE_TYPE_VEC0, bool append = false) {
    const std::string dumpPath = JoinPath({outputPath, "dump"});
    ASSERT_TRUE(MkdirRecusively(dumpPath));

    BlockWarpRecords blockRecords{};
    blockRecords.header.magicWords = DBI_RECORD_MAGIC_WORDS;
    blockRecords.header.warpCount = static_cast<uint32_t>(warpTimes.size());
    blockRecords.header.coreId = coreId;
    blockRecords.header.coreType = coreType;
    for (size_t warpId = 0; warpId < warpTimes.size() && warpId < WARP_NUM_PER_BLOCK; ++warpId) {
        blockRecords.records[warpId].startTime = warpTimes[warpId].first;
        blockRecords.records[warpId].endTime = warpTimes[warpId].second;
    }

    const std::string warpBinPath = JoinPath({dumpPath, WARP_TIMELINE});
    std::ofstream output(warpBinPath, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    ASSERT_TRUE(output.is_open());
    output.write(reinterpret_cast<const char *>(&blockRecords), sizeof(blockRecords));
    ASSERT_TRUE(output.good());
}

nlohmann::json MakeTracePayload(const std::string &profilingType, const std::string &eventName) {
    nlohmann::json payload;
    payload["profilingType"] = profilingType;
    payload["displayTimeUnit"] = "ns";
    payload["schemaVersion"] = 1;
    payload["traceEvents"] = nlohmann::json::array(
        {nlohmann::json{{"name", eventName}, {"ph", "X"}, {"pid", "pid"}, {"tid", "tid"}, {"ts", 1}, {"dur", 2}}});
    return payload;
}
}

MemMapDetail mixPmuMapDetails = {
    .blockId = 0,
    .blockType = "cube",
    .opType = "mix",
    .soc = "Ascend910B4",
    .freq = 111,
    .totalCycles = 234,
    .aiCoreNum = 2,
    .blockDim = 2,
    .eventMap = {
        {1280, 4}, {1282, 1}, {1284, 4}, {1286, 1}, {1288, 4}, {1290, 1}, {1292, 100}, {1293, 100}, {1294, 100},
        {1283, 0}, {1287, 0}, {1291, 0}
    },
    .eventMapVec0 = {
        {1280, 4}, {1282, 1}, {1284, 4}, {1286, 1}, {1288, 4}, {1290, 1}, {1292, 300}, {1293, 300}, {1294, 300},
        {1283, 0}, {1287, 0}, {1291, 0}
    },
    .eventMapVec1 = {
        {1280, 3}, {1282, 3}, {1284, 3}, {1286, 3}, {1288, 3}, {1290, 3}, {1292, 50}, {1293, 50}, {1294, 50},
        {1283, 0}, {1287, 0}, {1291, 0}
    },
    .cycMap = {
        {"Cube", 234}, {"Vector", 135}, {"Vector1", 344}
    }
};

MemMapDetail vecPmuMapDetails1 = {
    .blockId = 0,
    .blockType = "vector0",
    .opType = "vector",
    .soc = "Ascend910B4",
    .freq = 111,
    .totalCycles = 200,
    .aiCoreNum = 2,
    .blockDim = 2,
    .eventMap = {
        {1280, 4}, {1282, 1}, {1284, 4}, {1286, 1}, {1288, 4}, {1290, 1}, {1292, 100}, {1293, 100}, {1294, 100},
        {1283, 0}, {1287, 0}, {1291, 0}
    },
};

MemMapDetail vecPmuMapDetails2 = {
    .blockId = 1,
    .blockType = "vector0",
    .opType = "vector",
    .soc = "Ascend910B4",
    .freq = 111,
    .totalCycles = 500,
    .aiCoreNum = 2,
    .blockDim = 2,
    .eventMap = {
        {1280, 3}, {1282, 3}, {1284, 3}, {1286, 3}, {1288, 3}, {1290, 3}, {1292, 50}, {1293, 50}, {1294, 50}
    },
};

uint64_t minAcsqTimeCyc = 536000000000;
AcsqTimeMapType acsqTimeMap = {
    // {{taskId, streamId}, {taskType, startTime, endTime}}
    {{1, 4},   {1,  minAcsqTimeCyc,        minAcsqTimeCyc + 5000}},
    {{2, 3},   {0,  minAcsqTimeCyc + 100,  minAcsqTimeCyc + 4900}},
    {{3, 53},  {7,  minAcsqTimeCyc + 1300, minAcsqTimeCyc + 1400}},
    {{4, 53},  {7,  minAcsqTimeCyc + 1500, minAcsqTimeCyc + 1700}},
    {{5, 53},  {11, minAcsqTimeCyc + 1300, minAcsqTimeCyc + 1800}},
    {{6, 53},  {11, minAcsqTimeCyc + 2100, minAcsqTimeCyc + 2200}},
    {{7, 54},  {8,  minAcsqTimeCyc + 2000, minAcsqTimeCyc + 3000}},
    {{8, 55},  {20, minAcsqTimeCyc + 2100, minAcsqTimeCyc + 2400}},
    {{9, 56},  {21, minAcsqTimeCyc + 3000, minAcsqTimeCyc + 3100}},
    {{10, 56}, {20, 0, 0}},
};

unique_ptr<DataHandler> &GetHandleTest1(const ChipType &type)
{
    static unique_ptr<DataHandler> handlePtr;
    if (type == ChipType::ASCEND910B) {
        handlePtr = Utility::MakeUnique<DataHandlerOf910B>();
    } else {
        handlePtr = Utility::MakeUnique<DataHandlerOf310P>();
    }
    return handlePtr;
}

inline shared_ptr<Visualize::OpBasicInfo> &GetOpBasicInfoObjTest1(const ChipType &type, unique_ptr<DataHandler> &handler)
{
    static shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr;
    opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    return opBasicInfoPtr;
}

inline shared_ptr<Visualize::BasicPmu> &GetBasicPmuObjTest1(const ChipType &type, unique_ptr<DataHandler> &handler)
{
    static shared_ptr<Visualize::BasicPmu> basicPmuPtr;
    basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);
    return basicPmuPtr;
}

inline unique_ptr<Visualize::PmuCalculator> &GetPmuCalculatorObjTest1(const ChipType &type,
                                                                 shared_ptr<OpBasicInfo> &opBasicInfoObj,
                                                                 shared_ptr<BasicPmu> &basicPmuObj)
{
    static unique_ptr<Visualize::PmuCalculator> pmuCalculatorPtr;
    if (type == ChipType::ASCEND910B) {
        pmuCalculatorPtr = Utility::MakeUnique<Visualize::PmuCalculator910B>();
    } else {
        pmuCalculatorPtr = Utility::MakeUnique<Visualize::PmuCalculator310P>();
    }
    pmuCalculatorPtr->Init(basicPmuObj);
    return pmuCalculatorPtr;
}

inline unique_ptr<Visualize::StorageAccess> &GetStorageAccessObjTest1(const ChipType &type,
                                                                 shared_ptr<Visualize::OpBasicInfo> &opBasicInfoObj,
                                                                 shared_ptr<Visualize::BasicPmu> &basicPmuObj,
                                                                 unique_ptr<Visualize::PmuCalculator> &pmuCalculatorObj)
{
    static unique_ptr<Visualize::StorageAccess> storageAccessPtr;
    if (type == ChipType::ASCEND910B) {
        storageAccessPtr = Utility::MakeUnique<StorageAccess910B>(opBasicInfoObj, basicPmuObj, pmuCalculatorObj);
    } else {
        storageAccessPtr = Utility::MakeUnique<StorageAccess310P>(opBasicInfoObj, basicPmuObj, pmuCalculatorObj);
    }
    return storageAccessPtr;
}

inline unique_ptr<Visualize::Occupancy> &GetOccupancyObjTest1(ChipType chipType,
                                                              shared_ptr<Visualize::OpBasicInfo> &opBasicInfoObj,
                                                              shared_ptr<Visualize::BasicPmu> &basicPmuObj)
{
    static unique_ptr<Visualize::Occupancy> occupancyPtr;
    if (chipType == ChipType::ASCEND910B) {
        occupancyPtr = Utility::MakeUnique<Occupancy910B>(opBasicInfoObj, basicPmuObj);
    } else if (chipType == ChipType::ASCEND950) {
        occupancyPtr = Utility::MakeUnique<OccupancyA5>(opBasicInfoObj, basicPmuObj);
    } else {
        occupancyPtr = Utility::MakeUnique<Occupancy>(opBasicInfoObj, basicPmuObj);
    }
    return occupancyPtr;
}

inline unique_ptr<RoofLine> &GetRoofLineObjTest1(const ChipType &type, const int64_t aicoreConst[2],
                                            shared_ptr<OpBasicInfo> &opBasicInfoObj, shared_ptr<BasicPmu> &basicPmuObj,
                                            unique_ptr<PmuCalculator> &pmuCalculatorObj)
{
    static unique_ptr<Visualize::RoofLine> roofLinePtr;
    if (type == ChipType::ASCEND910B) {
        roofLinePtr = MakeUnique<RoofLineOf910B>(aicoreConst[0], aicoreConst[1],
                                                 opBasicInfoObj, basicPmuObj, pmuCalculatorObj);
    } else {
        roofLinePtr = MakeUnique<RoofLineOf310P>(aicoreConst[0], aicoreConst[1],
                                                 opBasicInfoObj, basicPmuObj, pmuCalculatorObj);
    }
    return roofLinePtr;
}


ChipType g_chipType = ChipType::ASCEND910B;
Common::ProfMetricsAbilityConfig metrics;
ParserConfig parserConfig1;
string timeStamp1;
std::map<std::string, ProfBinInfo, FileNameCompare> eventMap_1;

auto &handler1 = GetHandleTest1(g_chipType);
bool rese1 = handler1->ParseDeviceData(parserConfig1, eventMap_1, metrics, timeStamp1);
auto &opBasicInfoObj1 = GetOpBasicInfoObjTest1(g_chipType, handler1);
auto &basicPmuObj1 = GetBasicPmuObjTest1(g_chipType, handler1);
auto &pmuCalculatorObj1 = GetPmuCalculatorObjTest1(g_chipType, opBasicInfoObj1, basicPmuObj1);
auto &storageAccessObj1 = GetStorageAccessObjTest1(g_chipType, opBasicInfoObj1, basicPmuObj1, pmuCalculatorObj1);
Occupancy910B occupancy(opBasicInfoObj1, basicPmuObj1);

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy::MergeSameCorePmu
 * |  用例名  | occupancy_merge_same_core_pmu_and_expect_success
 * | 用例描述 | 测试相同core的PMU数据可以正确合并
 */
TEST(DataVisualize, occupancy_merge_same_core_pmu_and_expect_success)
{
    std::vector<MemMapDetail> pmuMapDetails;
    std::vector<MemMapDetail> fusionPmuMapDetails;
    pmuMapDetails.emplace_back(vecPmuMapDetails1);
    pmuMapDetails.emplace_back(vecPmuMapDetails2);
    std::vector<std::pair<uint16_t, uint16_t>> blockIdCoreIdPairVec = {{0, 13}, {1,13}};
    occupancy.blockIdCoreIdPairVec_ = blockIdCoreIdPairVec;
    occupancy.MergeSameCorePmu(pmuMapDetails);
    fusionPmuMapDetails = occupancy.fusionPmuMapDetails_;
    occupancy.ClearOccupancyJson();

    ASSERT_TRUE(fusionPmuMapDetails.size() == 1);
    ASSERT_TRUE(fusionPmuMapDetails[0].totalCycles ==
        vecPmuMapDetails1.totalCycles + vecPmuMapDetails2.totalCycles);
    ASSERT_TRUE(fusionPmuMapDetails[0].eventMap[1280] ==
        vecPmuMapDetails1.eventMap[1280] + vecPmuMapDetails2.eventMap[1280]);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy::GetOccupancyBlockJson
 * |  用例名  | occupancy_calculate_metric_and_expect_success
 * | 用例描述 | 测试生成occupancy块信息时吞吐、周期和命中率指标计算正确
 */
TEST(DataVisualize, occupancy_calculate_metric_and_expect_success)
{
    std::map<std::string, OccupancyMetrics> metricsMapMix;
    std::map<std::string, OccupancyMetrics> metricsMapVector;
    occupancy.GetOccupancyBlockJson(mixPmuMapDetails);
    metricsMapMix = occupancy.metricsMap_;
    occupancy.ClearOccupancyJson();

    occupancy.GetOccupancyBlockJson(vecPmuMapDetails1);
    metricsMapVector = occupancy.metricsMap_;
    occupancy.ClearOccupancyJson();

    ASSERT_TRUE(metricsMapMix["0cube0"].throughput == 38400);
    ASSERT_TRUE(metricsMapMix["0vector0"].throughput == 115200);
    ASSERT_TRUE(metricsMapMix["0vector1"].throughput == 19200);
    ASSERT_TRUE(metricsMapVector["0vector0"].throughput == 38400);
    ASSERT_TRUE(metricsMapMix["0cube0"].cycles == 234);
    ASSERT_TRUE(metricsMapMix["0vector0"].cycles == 135);
    ASSERT_TRUE(metricsMapMix["0vector1"].cycles == 344);
    ASSERT_TRUE(metricsMapVector["0vector0"].cycles == 200);
    ASSERT_TRUE(metricsMapMix["0cube0"].cacheHitRate == 80);
    ASSERT_TRUE(metricsMapMix["0vector0"].cacheHitRate == 80);
    ASSERT_TRUE(metricsMapMix["0vector1"].cacheHitRate == 50);
    ASSERT_TRUE(metricsMapVector["0vector0"].cacheHitRate == 80);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy::AnalyzeOccupy
 * |  用例名  | occupancy_analyze_occupy_and_expect_success
 * | 用例描述 | 测试不同类型occupancy数据可生成预期优化建议
 */
TEST(DataVisualize, occupancy_analyze_occupy_and_expect_success)
{
    std::vector<std::pair<std::string, double>> cyclesOccupancy = {
        {"0vector0", 100}, {"1vector0", 101}, {"2vector0", 98}, {"3vector0", 200}, {"4vector0", 113}
    };
    std::vector<std::pair<std::string, double>> throughputOccupancy = {
        {"0cube0", 1000}, {"1cube0", 1082}, {"2cube0", 1000}, {"3cube0", 1279}, {"4cube0", 1700}
    };
    std::vector<std::pair<std::string, double>> cacheHitRateOccupancy = {
        {"0vector0", 70}, {"0vector1", 72}, {"1vector0", 70}, {"1vector1", 90}
    };
    std::vector<std::pair<std::string, double>> simtInstrOccupancy = {
        {"0vector0", 1792768}, {"1vector0", 448}, {"2vector0", 448}, {"3vector0", 448},
        {"4vector0", 448}, {"5vector0", 448}, {"6vector0", 448}, {"7vector0", 448},
    };

    std::vector<std::string> advicesCycles;
    std::vector<std::string> advicesThroughput;
    std::vector<std::string> advicesCacheHitRate;
    std::vector<std::string> advicesSimtInstr;

    occupancy.opType_ = Common::OpType::VECTOR;
    occupancy.NormalizeOccupy(cyclesOccupancy, Visualize::OccupancyDataType::OCPY_CYCLES);
    occupancy.AnalyzeOccupy(cyclesOccupancy,
        Visualize::OccupancyDataType::OCPY_CYCLES, advicesCycles);
    occupancy.opType_ = Common::OpType::CUBE;
    occupancy.NormalizeOccupy(throughputOccupancy, Visualize::OccupancyDataType::OCPY_THROUGHPUT);
    occupancy.AnalyzeOccupy(throughputOccupancy,
        Visualize::OccupancyDataType::OCPY_THROUGHPUT, advicesThroughput);
    occupancy.opType_ = Common::OpType::MIX;
    occupancy.NormalizeOccupy(cacheHitRateOccupancy, Visualize::OccupancyDataType::OCPY_CACHE_HIT_RATE);
    occupancy.AnalyzeOccupy(cacheHitRateOccupancy,
        Visualize::OccupancyDataType::OCPY_CACHE_HIT_RATE, advicesCacheHitRate);
    occupancy.opType_ = Common::OpType::VECTOR;
    occupancy.NormalizeOccupy(simtInstrOccupancy, Visualize::OccupancyDataType::OCPY_SIMT_INSTR);
    occupancy.AnalyzeOccupy(simtInstrOccupancy,
        Visualize::OccupancyDataType::OCPY_SIMT_INSTR, advicesSimtInstr);

    std::vector<std::string> cyclesRes = {{"vector1 of core[1] take more time than other vector cores"}};
    std::vector<std::string> throughtputRes = {{"cube0 of core[4] write/read more data than other cube cores"}};
    std::vector<std::string> cacheHitRateRes = {{"vector0, vector1 of core[0], vector0 of core[1] cache hit rate lower than other vector cores"}};
    std::vector<std::string> simtInstrRes = {{"vector0 of core[0] execute more instructions than other vector cores"}};

    EXPECT_EQ(advicesCycles, cyclesRes);
    EXPECT_EQ(advicesThroughput, throughtputRes);
    EXPECT_EQ(advicesCacheHitRate, cacheHitRateRes);
    EXPECT_EQ(advicesSimtInstr, simtInstrRes);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy910B::GetOccupancyMap
 * |  用例名  | 910b_gen_occupy_and_expect_success
 * | 用例描述 | 测试910B场景下可以成功生成occupancy地图
 */
TEST(DataVisualize, 910b_gen_occupy_and_expect_success)
{
    std::string soc = "Ascend910B1";
    nlohmann::json occupancyMapJson;
    bool res = occupancy.GetOccupancyMap(occupancyMapJson);
    ASSERT_TRUE(res == true);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy::GetOccupancyMap
 * |  用例名  | 310P_gen_occupy_and_expect_fail
 * | 用例描述 | 测试310P场景下生成occupancy地图时返回空的op_detail
 */
TEST(DataVisualize, 310P_gen_occupy_and_expect_fail)
{
    ChipType chipType = ChipType::ASCEND310P;

    auto &handler2 = GetHandleTest1(chipType);
    bool resu = handler2->ParseDeviceData(parserConfig1, eventMap_1, metrics, timeStamp1);

    auto &opBasicInfoObj = GetOpBasicInfoObjTest1(chipType, handler2);
    auto &basicPmuObj = GetBasicPmuObjTest1(chipType, handler2);
    opBasicInfoObj->SetBlockDetail();

    auto &pmuCalculatorObj = GetPmuCalculatorObjTest1(chipType, opBasicInfoObj, basicPmuObj);

    auto &storageAccessObj = GetStorageAccessObjTest1(chipType, opBasicInfoObj, basicPmuObj, pmuCalculatorObj);

    Occupancy occupancy(opBasicInfoObj, basicPmuObj);
    nlohmann::json occupancyMapJson;
    bool res = occupancy.GetOccupancyMap(occupancyMapJson);
    ASSERT_EQ(occupancyMapJson.at("op_detail").size(), 0);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy::GetOccupancyBlockJson
 * |  用例名  | occupancy_getOccupancyBlockJson_expect_success
 * | 用例描述 | 测试混合算子可正确生成3个occupancy块JSON
 */
TEST(DataVisualize, occupancy_getOccupancyBlockJson_expect_success)
{
    occupancy.opType_ = Common::OpType::MIX;
    MemMapDetail test = mixPmuMapDetails;
    auto res1 = occupancy.GetOccupancyBlockJson(test);
    ASSERT_TRUE(res1.size()==3);
}

/**
 * |  用例集  | DeviceDataParse
 * | 测试函数 | DataHandler::SaveOpBasicInfo
 * |  用例名  | SaveOpBasicInfo_Return_True
 * | 用例描述 | 测试保存算子基础信息成功返回true
 */
TEST(DeviceDataParse, SaveOpBasicInfo_Return_True)
{
    GlobalMockObject::verify();
    DataHandler dataHandler;
    const std::string path = "test/ut/resources/op_profiling/device910B";
    HalHelper::Instance().handleDcmi_ = nullptr;
    ASSERT_TRUE(dataHandler.SaveOpBasicInfo(path));
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | OpBasicInfo::GenFreAdvice
 * |  用例名  | genfreadvice_low_freq_advice
 * | 用例描述 | 测试当前频率低于额定频率时生成低频告警建议
 */
TEST(DataVisualize, genfreadvice_low_freq_advice)
{
    ChipType chipType = ChipType::ASCEND310P;
    auto &handler2 = GetHandleTest1(chipType);
    std::string curFreq = "800";
    std::string ratedFreq = "1850";
    handler2->SetCurFreq(curFreq);
    handler2->SetRatedFreq(ratedFreq);
    auto &opBasicInfoObj = GetOpBasicInfoObjTest1(chipType, handler2);
    auto res = opBasicInfoObj->GenFreAdvice();
    EXPECT_EQ(res.size(), 1);
    EXPECT_EQ(res[0], "The current frequency is lower than the rated frequency");
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | PmuCalculator910B::GetPipeBwByWeight
 * |  用例名  | GetPipeBwByWeight_by_freq_datas_success
 * | 用例描述 | 测试不同频点和数据量下返回正确的pipe带宽权重
 */
TEST(DataVisualize, GetPipeBwByWeight_by_freq_datas_success)
{
    ChipType chipType = ChipType::ASCEND910B;
    auto &handler2 = GetHandleTest1(chipType);
    bool resu = handler2->ParseDeviceData(parserConfig1, eventMap_1, metrics, timeStamp1);
    auto &opBasicInfoObj = GetOpBasicInfoObjTest1(chipType, handler2);
    auto &basicPmuObj = GetBasicPmuObjTest1(chipType, handler2);
    opBasicInfoObj->SetBlockDetail();
    auto &pmuCalculatorObj = GetPmuCalculatorObjTest1(chipType, opBasicInfoObj, basicPmuObj);
    // 输入数据量为0时，取默认数据
    uint64_t l0aData = 0;
    uint64_t l0bData = 0;
    uint64_t l0cToGmData = 0;
    uint64_t l0cToL1Data = 0;
    // 有效可用通路为MTE1\MTE2\MTE3\MTE2 Vector\MTE3 Vector 5种
    auto resB1 = pmuCalculatorObj->GetPipeBwByWeight("Ascend910B1", l0aData, l0bData, l0cToGmData, l0cToL1Data);
    EXPECT_FLOAT_EQ(resB1["MTE1"], 324.0);
    EXPECT_FLOAT_EQ(resB1["MTE2"], 340.1);
    EXPECT_FLOAT_EQ(resB1["MTE3"], 199.43);
    EXPECT_FLOAT_EQ(resB1["MTE2 vector"], 220.06);
    EXPECT_FLOAT_EQ(resB1["MTE3 vector"], 186.8);
    // B2=B3
    auto resB2 = pmuCalculatorObj->GetPipeBwByWeight("Ascend910B2", l0aData, l0bData, l0cToGmData, l0cToL1Data);
    auto resB3 = pmuCalculatorObj->GetPipeBwByWeight("Ascend910B3", l0aData, l0bData, l0cToGmData, l0cToL1Data);
    EXPECT_FLOAT_EQ(resB2["MTE1"], 315.245);
    EXPECT_FLOAT_EQ(resB2["MTE2"], 330.91);
    EXPECT_FLOAT_EQ(resB2["MTE3"], 193.99);
    EXPECT_FLOAT_EQ(resB2["MTE2 vector"], 214.11);
    EXPECT_FLOAT_EQ(resB2["MTE3 vector"], 181.75);
    for (auto &pipe : resB3) {
        EXPECT_FLOAT_EQ(pipe.second, resB2[pipe.first]);
    }
    auto resB4 = pmuCalculatorObj->GetPipeBwByWeight("Ascend910B4", l0aData, l0bData, l0cToGmData, l0cToL1Data);
    EXPECT_FLOAT_EQ(resB4["MTE1"], 271.005);
    EXPECT_FLOAT_EQ(resB4["MTE2"], 222.17);
    EXPECT_FLOAT_EQ(resB4["MTE3"], 189.89);
    EXPECT_FLOAT_EQ(resB4["MTE2 vector"], 195.27);
    EXPECT_FLOAT_EQ(resB4["MTE3 vector"], 176.75);

    // 输入数据量有效时，根据数据占比求峰值带宽
    resB1 = pmuCalculatorObj->GetPipeBwByWeight("Ascend910B1", 100, 300, 100, 700);
    resB4 = pmuCalculatorObj->GetPipeBwByWeight("Ascend910B4", 100, 300, 100, 700);
    EXPECT_FLOAT_EQ(resB1["MTE1"], maxBwRateOf910B1.at(TransportType::MTE_TO_L0A) * 0.25 + maxBwRateOf910B1.at(TransportType::MTE_TO_L0B) * 0.75);
    EXPECT_FLOAT_EQ(resB4["MTE1"], maxBwRateOf910B4.at(TransportType::MTE_TO_L0A) * 0.25 + maxBwRateOf910B4.at(TransportType::MTE_TO_L0B) * 0.75);
    EXPECT_FLOAT_EQ(resB1["FIXP"], maxBwRateOf910B1.at(TransportType::L0C_TO_GM) * 0.125 + maxBwRateOf910B1.at(TransportType::L0C_TO_L1) * 0.875);
    EXPECT_FLOAT_EQ(resB4["FIXP"], maxBwRateOf910B4.at(TransportType::L0C_TO_GM) * 0.125 + maxBwRateOf910B4.at(TransportType::L0C_TO_L1) * 0.875);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | PmuCalculator910B::AddBasicPmu910B
 * |  用例名  | addbasicpmu910b_success
 * | 用例描述 | 测试910B场景下基础PMU指标补充结果正确
 */
TEST(DataVisualize, addbasicpmu910b_success)
{
    ChipType chipType = ChipType::ASCEND910B;
    MOCKER(&BasicPmu::GetL2cacheEvict).stubs().will(returnValue(-1));
    auto &handler2 = GetHandleTest1(chipType);
    bool resu = handler2->ParseDeviceData(parserConfig1, eventMap_1, metrics, timeStamp1);
    auto &opBasicInfoObj = GetOpBasicInfoObjTest1(chipType, handler2);
    auto &basicPmuObj = GetBasicPmuObjTest1(chipType, handler2);
    opBasicInfoObj->SetBlockDetail();

    PmuCalculator910B pmuCalculatorObj910B;
    pmuCalculatorObj910B.Init(basicPmuObj);

    // A2 training vector op
    std::string opType = Common::OpType::VECTOR;
    std::map<uint64_t, uint64_t> eventMap = { {1280, 1280}, {1284, 1284}, {1288, 1288}, {1282, 1282}, {1286, 1286},
                                              {1290, 1290}, {700, 700}, {526, 526}, {771, 771}, {771, 771}, {62, 62},
                                              {61, 61}, {67, 67}, {68, 68}, {55, 55}, {56, 56} };
    MemMapDetail memMapDetail;
    memMapDetail.eventMap = eventMap;
    std::map<std::string, uint64_t> basicPmu;
    pmuCalculatorObj910B.AddBasicPmu910B(opType, memMapDetail, basicPmu);
    EXPECT_EQ(basicPmu["L2Cache Write hit"], 1280);
    EXPECT_EQ(basicPmu["L2Cache Read hit"], 1284 + 1288);
    EXPECT_EQ(basicPmu["L2Cache Write miss"], 1282);
    EXPECT_EQ(basicPmu["L2Cache Read miss"], 1286 + 1290);

    EXPECT_EQ(basicPmu["MTE1 Cyc"], 0);
    EXPECT_EQ(basicPmu["FIXP Ins"], 526);
    EXPECT_EQ(basicPmu["FIXP Cyc"], 771);

    EXPECT_EQ(basicPmu["GM Read Total"], 1286 + 1290);

    EXPECT_EQ(basicPmu["UB MTE Read"], 62);
    EXPECT_EQ(basicPmu["UB MTE Write"], 61);
    EXPECT_EQ(basicPmu["UB Vec Read"], 67);
    EXPECT_EQ(basicPmu["UB Vec Write"], 68);
    EXPECT_EQ(basicPmu["Scalar Read"], 55);
    EXPECT_EQ(basicPmu["Scalar Write"], 56);

    // A2 training cube op
    opType = Common::OpType::CUBE;
    std::map<uint64_t, uint64_t> eventMapCube ={ {50, 5000}, {518, 518}, {49, 49000}, {19, 1900}, {524, 524},
                                                 {518, 518}, {40, 40}, {28, 28}, {27, 27}, {34, 34}, {33, 33}, {42, 42} };
    MemMapDetail memMapDetailCube;
    memMapDetailCube.eventMap = eventMapCube;
    std::map<std::string, uint64_t> basicPmuCube;
    pmuCalculatorObj910B.AddBasicPmu910B(opType, memMapDetailCube, basicPmuCube);

    EXPECT_EQ(basicPmuCube["MTE/GM Read"], 5000 - 518);
    EXPECT_EQ(basicPmuCube["L0A/L0B Write"], 49000 - 4 * 1900 + 524 - 518);
    EXPECT_EQ(basicPmuCube["L1_L0C Read"], 518);
    EXPECT_EQ(basicPmuCube["L1 GM Write"], 4 * 1900 - 524 + 518);
    EXPECT_EQ(basicPmuCube["L0C Read"], 40);
    EXPECT_EQ(basicPmuCube["GM Write"], 524 - 518);
    EXPECT_EQ(basicPmuCube["MTE Write"], 49000);
    EXPECT_EQ(basicPmuCube["L0A Read"], 28);
    EXPECT_EQ(basicPmuCube["L0A Cube Write"], 27);
    EXPECT_EQ(basicPmuCube["L0B Read"], 34);
    EXPECT_EQ(basicPmuCube["L0B Cube Write"], 33);
    EXPECT_EQ(basicPmuCube["L0C Write"], 42);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | PmuCalculator910B::GetTableLineAiCore
 * |  用例名  | gettablelineaicore_success
 * | 用例描述 | 测试不同算子类型对应的AiCore表头信息生成正确
 */
TEST(DataVisualize, gettablelineaicore_success)
{
    std::vector<std::string> ubMem = {"UB Read MTE", "UB Write MTE", "UB Read GM", "UB Write GM", "UB Write Vector",
                                      "UB Read Vector", "UB Read Scalar", "UB Write Scalar"};
    ChipType chipType = ChipType::ASCEND910B;
    auto &handler2 = GetHandleTest1(chipType);
    bool resu = handler2->ParseDeviceData(parserConfig1, eventMap_1, metrics, timeStamp1);
    auto &opBasicInfoObj = GetOpBasicInfoObjTest1(chipType, handler2);
    auto &basicPmuObj = GetBasicPmuObjTest1(chipType, handler2);
    opBasicInfoObj->SetBlockDetail();
    PmuCalculator910B pmuCalculatorObj910B;
    pmuCalculatorObj910B.Init(basicPmuObj);

    // A2 training vector op
    std::string opType = Common::OpType::VECTOR;
    pmuCalculatorObj910B.LoadLineMap(opType);
    auto res = pmuCalculatorObj910B.GetTableLineAiCore();
    std::map<std::string, std::vector<std::string>> vecTable = {
        {"GM", {"Read Main Memory", "Write Main Memory"} },
        {"Cache", {"L2 Cache Write", "L2 Cache Read", "L2 Cache Total", "iCache Total"}},
        {"Pipe", {"MTE1", "MTE2", "MTE3", "FIXP", "Scalar"}},
        {"UB", ubMem},
        {"Vector", {"Vector Write UB", "Vector Read UB"}}
    };
    // test Cache table
    for (auto &table: vecTable) {
        EXPECT_EQ(res.count(table.first), 1);
        for (int i=0; i<table.second.size(); i++) {
            EXPECT_EQ(res[table.first][i], table.second.at(i));
        }
    }
    // A2 training cube op
    opType = Common::OpType::CUBE;
    pmuCalculatorObj910B.LoadLineMap(opType);
    res = pmuCalculatorObj910B.GetTableLineAiCore();
    std::map<std::string, std::vector<std::string>> cubeTable = {
        {"GM", {"Read Main Memory", "Write Main Memory"} },
        {"Cache", {"L2 Cache Write", "L2 Cache Read", "L2 Cache Total", "iCache Total"}},
        {"Pipe", {"MTE1", "MTE2", "MTE3", "FIXP", "Scalar"}},
        {"L1", {"L1 Read MTE", "L1 Write MTE", "L1 Write L0A/L0B", "L1 Read L0C", "L1 Write GM", "L1 Read GM"}},
        {"L0A", {"L0A Read MTE", "L0A Write Cube", "L0A Read L1/GM"}},
        {"L0B", {"L0B Read MTE", "L0B Write Cube", "L0B Read L1/GM"}},
        {"Cube", {"Cube Read L0A", "Cube Read L0B", "Cube Write L0C", "Cube Read L0C"}},
        {"L0C", {"L0C Read Cube", "L0C Write Cube", "L0C Write GM", "L0C Write L1"}}
    };
    // test Cache table
    for (auto &table: cubeTable) {
        EXPECT_EQ(res.count(table.first), 1);
        for (int i=0; i<table.second.size(); i++) {
            EXPECT_EQ(res[table.first][i], table.second.at(i));
        }
    }
    // A2 training mix op
    opType = Common::OpType::MIX;
    pmuCalculatorObj910B.LoadLineMap(opType);
    res = pmuCalculatorObj910B.GetTableLineAiCore();
    std::map<std::string, std::vector<std::string>> mixTable = {
        {"Cache", {"L2 Cache Write", "L2 Cache Read", "L2 Cache Total", "iCache Total"}},
        {"UB Core0", ubMem},{"Vector Core0",  {"Vector Write UB", "Vector Read UB"}},
        {"UB Core1", ubMem}, {"Vector Core1", {"Vector Write UB", "Vector Read UB"}},
        {"GM Cube", {"Read Main Memory", "Write Main Memory"}},
        {"GM Vector Core0", {"Read Main Memory", "Write Main Memory"}}, {"GM Vector Core1", {"Read Main Memory", "Write Main Memory"}},
        {"Pipe Cube", {"MTE1", "MTE2", "MTE3", "FIXP", "Scalar"}},
        {"Pipe Vector Core0", {"MTE2", "MTE3", "Scalar"}}, {"Pipe Vector Core1", {"MTE2", "MTE3", "Scalar"}},
        {"L1", {"L1 Read MTE", "L1 Write MTE", "L1 Write L0A/L0B", "L1 Read L0C", "L1 Write GM", "L1 Read GM"}},
        {"L0A", {"L0A Read MTE", "L0A Write Cube", "L0A Read L1/GM"}},
        {"L0B", {"L0B Read MTE", "L0B Write Cube", "L0B Read L1/GM"}},
        {"Cube", {"Cube Read L0A", "Cube Read L0B", "Cube Write L0C", "Cube Read L0C"}},
        {"L0C", {"L0C Read Cube", "L0C Write Cube", "L0C Write GM", "L0C Write L1"}}
    };
    EXPECT_EQ(res.count("GM"), 0);
    EXPECT_EQ(res.count("Pipe"), 0);
    // test Cache table
    for (auto &table: mixTable) {
        EXPECT_EQ(res.count(table.first), 1);
        for (int i=0; i<table.second.size(); i++) {
            EXPECT_EQ(res[table.first][i], table.second.at(i));
        }
    }
}

/**
 * |  用例集  | MC2TimelineParser
 * | 测试函数 | MC2TimelineParser::ProcessHcclData
 * |  用例名  | ProcessHcclDataSuccess
 * | 用例描述 | 测试处理HCCL数据后生成预期timeline事件
 */
TEST(MC2TimelineParser, ProcessHcclDataSuccess)
{
    unique_ptr<DataHandler> handler = Utility::MakeUnique<DataHandlerOf910B>();
    shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    shared_ptr<Visualize::BasicPmu> basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);
    MC2TimelineParser parser{acsqTimeMap, minAcsqTimeCyc, opBasicInfoPtr, basicPmuPtr};
    parser.aicpuFreq_ = 50000;
    nlohmann::json aicore;
    nlohmann::json aicpu;
    nlohmann::json waitSqe1;
    nlohmann::json waitSqe2;
    nlohmann::json sdmaSqe1;
    nlohmann::json sdmaSqe2;
    nlohmann::json writeValue;
    nlohmann::json cCoreSqe;
    nlohmann::json threadName;
    nlohmann::json threadSortIndex;
    parser.ProcessHcclData();
    EXPECT_EQ(parser.timelineJson_.size(), 14);
    for (const auto &i: parser.timelineJson_) {
        if (i.at("tid") == "AI_CORE" && i.at("name") == "AI_CORE") { aicore = i; }
        if (i.at("tid") == "AI_CPU" && i.at("name") == "AI_CPU") { aicpu = i; }
        if (i.at("tid") == "STREAM53" && i.at("name") == "NOTIFY_WAIT_SQE" && int(i.at("ts")) == 26) { waitSqe1 = i; }
        if (i.at("tid") == "STREAM53" && i.at("name") == "NOTIFY_WAIT_SQE" && int(i.at("ts")) == 30) { waitSqe2 = i; }
        if (i.at("tid") == "STREAM53" && i.at("name") == "SDMA_SQE" && int(i.at("ts")) == 26) { sdmaSqe1 = i; }
        if (i.at("tid") == "STREAM53" && i.at("name") == "SDMA_SQE" && int(i.at("ts")) == 42) { sdmaSqe2 = i; }
        if (i.at("tid") == "STREAM54" && i.at("name") == "WRITE_VALUE_SQE" && int(i.at("ts")) == 40) { writeValue = i; }
        if (i.at("tid") == "STREAM55" && i.at("name") == "C_CORE_SQE" && int(i.at("ts")) == 42) { cCoreSqe = i; }
        if (i.at("tid") == "STREAM53" && i.at("name") == "thread_name") { threadName = i; }
        if (i.at("tid") == "STREAM53" && i.at("name") == "thread_sort_index") { threadSortIndex = i; }
    }
    EXPECT_FLOAT_EQ(aicore.at("dur"), 96);
    EXPECT_FLOAT_EQ(aicpu.at("dur"), 100);
    EXPECT_FLOAT_EQ(waitSqe1.at("dur"), 2);
    EXPECT_FLOAT_EQ(waitSqe2.at("dur"), 4);
    EXPECT_FLOAT_EQ(sdmaSqe1.at("dur"), 10);
    EXPECT_FLOAT_EQ(sdmaSqe2.at("dur"), 2);
    EXPECT_FLOAT_EQ(writeValue.at("dur"), 20);
    EXPECT_FLOAT_EQ(cCoreSqe.at("dur"), 6);
    EXPECT_EQ(threadName.at("args").at("name"), "STREAM53");
    EXPECT_EQ(threadSortIndex.at("args").at("sort_index"), 10053); // SORT_BIAS + streamid
}

/**
 * |  用例集  | MC2TimelineParser
 * | 测试函数 | MC2TimelineParser::ProcessHcclTaskData
 * |  用例名  | ProcessHcclTaskDataSuccess
 * | 用例描述 | 测试处理HCCL task数据后生成预期plane事件
 */
TEST(MC2TimelineParser, ProcessHcclTaskDataSuccess)
{
    unique_ptr<DataHandler> handler = Utility::MakeUnique<DataHandlerOf910B>();
    shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    shared_ptr<Visualize::BasicPmu> basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);
    MC2TimelineParser parser{acsqTimeMap, minAcsqTimeCyc, opBasicInfoPtr, basicPmuPtr};
    parser.aicpuFreq_ = 50000;
    nlohmann::json hcclInfo;
    nlohmann::json notifyRecord;
    nlohmann::json notifyWait;
    MsprofAicpuHcclTaskInfo info1 = {
        0x448d1a5ea052639, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 53, 0, 0, 0, 0, 0, 0, 0, 0,
        {0, 0, 0, 0, 0, 0, 0, 0, 0}
    };
    MsprofAicpuHcclTaskInfo info2 = {
        0x9eb5886f0b5ef22f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 53, 1, 0, 1, 1, 1, 0, 0, 0,
        {0, 0, 0, 0, 0, 0, 0, 0, 0}
    };
    MsprofAicpuHcclTaskInfo info3 = {
        0xab44b101f36f4b07, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 53, 2, 0, 2, 2, 2, 0, 0, 0,
        {0, 0, 0, 0, 0, 0, 0, 0, 0}
    };
    MsprofAicpuHcclTaskInfo info4 = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 56, 0, 0, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0, 0}
    };
    parser.ProcessHcclTaskData({info1, info2, info3, info4});
    EXPECT_EQ(parser.timelineJson_.size(), 9);
    for (const auto &i: parser.timelineJson_) {
        if (i.at("tid") == "PLANE0" && i.at("name") == "hccl_info") { hcclInfo = i; }
        if (i.at("tid") == "PLANE1" && i.at("name") == "Notify_Record") { notifyRecord = i; }
        if (i.at("tid") == "PLANE2" && i.at("name") == "Notify_Wait") { notifyWait = i; }
    }
    EXPECT_FLOAT_EQ(hcclInfo.at("dur"), 2);
    EXPECT_FLOAT_EQ(hcclInfo.at("ts"), 26);
    EXPECT_EQ(hcclInfo.at("args").at("stream id"), "53");
    EXPECT_EQ(hcclInfo.at("args").at("task id"), "3");
    EXPECT_EQ(hcclInfo.at("args").at("transport type"), "SDMA");
    EXPECT_EQ(hcclInfo.at("args").at("data type"), "INT8");
    EXPECT_EQ(hcclInfo.at("args").at("link type"), "ON_CHIP");

    EXPECT_FLOAT_EQ(notifyRecord.at("dur"), 4);
    EXPECT_FLOAT_EQ(notifyRecord.at("ts"), 30);
    EXPECT_EQ(notifyRecord.at("args").at("stream id"), "53");
    EXPECT_EQ(notifyRecord.at("args").at("task id"), "4");
    EXPECT_EQ(notifyRecord.at("args").at("transport type"), "RDMA");
    EXPECT_EQ(notifyRecord.at("args").at("data type"), "INT16");
    EXPECT_EQ(notifyRecord.at("args").at("link type"), "HCCS");

    EXPECT_FLOAT_EQ(notifyWait.at("dur"), 10);
    EXPECT_FLOAT_EQ(notifyWait.at("ts"), 26);
    EXPECT_EQ(notifyWait.at("args").at("stream id"), "53");
    EXPECT_EQ(notifyWait.at("args").at("task id"), "5");
    EXPECT_EQ(notifyWait.at("args").at("transport type"), "LOCAL");
    EXPECT_EQ(notifyWait.at("args").at("data type"), "INT32");
    EXPECT_EQ(notifyWait.at("args").at("link type"), "PCIE");
}

/**
 * |  用例集  | MC2TimelineParser
 * | 测试函数 | MC2TimelineParser::ProcessAicpuTurnData
 * |  用例名  | ProcessAicpuTurnDataSuccess
 * | 用例描述 | 测试处理AICPU turn数据后生成预期turn事件
 */
TEST(MC2TimelineParser, ProcessAicpuTurnDataSuccess)
{
    unique_ptr<DataHandler> handler = Utility::MakeUnique<DataHandlerOf910B>();
    shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    shared_ptr<Visualize::BasicPmu> basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);
    MC2TimelineParser parser{acsqTimeMap, minAcsqTimeCyc, opBasicInfoPtr, basicPmuPtr};
    parser.aicpuFreq_ = 50000;
    AicpuKfcProfCommTurn commTurn1 = {
        536000001000, 536000002000, 536000004000, 536000007000, 536000010000, 536000014000, 536000019000,
        0, 0, 60, 100, 0, 1, 0, {0, 0, 0, 0, 0}
    };
    AicpuKfcProfCommTurn commTurn2 = {
        536000001000, 536000002000, 536000003000, 536000004000, 536000005000, 536000006000, 536000007000,
        0, 0, 61, 101, 0, 2, 1, {0, 0, 0, 0, 0}
    };
    nlohmann::json turn0;
    nlohmann::json turn1;
    nlohmann::json threadName;
    nlohmann::json threadSortIndex;
    parser.ProcessAicpuTurnData({commTurn1, commTurn2});
    EXPECT_EQ(parser.timelineJson_.size(), 16);
    for (const auto &i: parser.timelineJson_) {
        if (i.at("tid") == "TURN0" && i.at("name") == "StartServer") { turn0 = i; }
        if (i.at("tid") == "TURN1" && i.at("name") == "Finalize") { turn1 = i; }
        if (i.at("tid") == "TURN0" && i.at("name") == "thread_name") { threadName = i; }
        if (i.at("tid") == "TURN0" && i.at("name") == "thread_sort_index") { threadSortIndex = i; }
    }
    EXPECT_FLOAT_EQ(turn0.at("dur"), 20);
    EXPECT_FLOAT_EQ(turn0.at("ts"), 20);
    EXPECT_EQ(turn0.at("args").at("stream id"), "60");
    EXPECT_EQ(turn0.at("args").at("task id"), "100");

    EXPECT_FLOAT_EQ(turn1.at("dur"), 20);
    EXPECT_FLOAT_EQ(turn1.at("ts"), 120);
    EXPECT_EQ(turn1.at("args").at("stream id"), "61");
    EXPECT_EQ(turn1.at("args").at("task id"), "101");

    EXPECT_EQ(threadName.at("args").at("name"), "TURN0");
    EXPECT_EQ(threadSortIndex.at("args").at("sort_index"), 10000); // SORT_BIAS + turnid
}

/**
 * |  用例集  | OpProf
 * | 测试函数 | Calculate::CalPipeTime
 * |  用例名  | test_cal_pipe_time_when_timefactor_is_zero_and_expect_no_throw
 * | 用例描述 | 测试timefactor为0时调用CalPipeTime不抛出异常
 */
TEST(OpProf, test_cal_pipe_time_when_timefactor_is_zero_and_expect_no_throw)
{
    Profiling::CalDeviceInfo calDeviceInfo =
        {Common::ChipType::ASCEND910B, mixPmuMapDetails.freq, 0, 0, mixPmuMapDetails.soc};
    Profiling::Calculate cal(std::map<uint16_t, uint64_t>(), 0, calDeviceInfo);
    uint64_t pmu = 1000;
    ASSERT_NO_THROW(cal.CalPipeTime({pmu}));
}

/**
 * |  用例集  | OpProf
 * | 测试函数 | Calculate::CalTransportBwUsageRate
 * |  用例名  | test_cal_transport_bw_usage_rate_when_timefactor_is_zero_and_expect_no_throw
 * | 用例描述 | 测试timefactor为0时调用CalTransportBwUsageRate不抛出异常
 */
TEST(OpProf, test_cal_transport_bw_usage_rate_when_timefactor_is_zero_and_expect_no_throw)
{
    Profiling::CalDeviceInfo calDeviceInfo =
        {Common::ChipType::ASCEND910B, mixPmuMapDetails.freq, 0, 0, mixPmuMapDetails.soc};
    Profiling::Calculate cal(std::map<uint16_t, uint64_t>(), 0, calDeviceInfo);
    const uint64_t type = static_cast<uint64_t>(TransportType::L0C_TO_L1);
    uint64_t pmu = 1000;
    ASSERT_NO_THROW(cal.CalTransportBwUsageRate(pmu, type));
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | Occupancy::AnalyzeOccupy
 * |  用例名  | test_analyze_occupy_when_given_zero_and_expect_no_throw
 * | 用例描述 | 测试occupancy最大值为0时调用AnalyzeOccupy不抛出异常
 */
TEST(DataVisualize, test_analyze_occupy_when_given_zero_and_expect_no_throw)
{
    std::vector<std::pair<std::string, double>> cyclesOccupancy = {
        {"0vector0", 0}, {"1vector0", 0}, {"2vector0", 0}
    };
    std::vector<std::pair<std::string, double>> throughputOccupancy = {
        {"0cube0", 0.0}, {"1cube0", 0.0}, {"2cube0", 0.0}
    };
    std::vector<std::string> adviceList;
    occupancy.opType_ = Common::OpType::VECTOR;
    ASSERT_NO_THROW(occupancy.AnalyzeOccupy(cyclesOccupancy, Visualize::OccupancyDataType::OCPY_CYCLES, adviceList));
    occupancy.opType_ = Common::OpType::CUBE;
    ASSERT_NO_THROW(occupancy.AnalyzeOccupy(throughputOccupancy, Visualize::OccupancyDataType::OCPY_THROUGHPUT, adviceList));
}

/**
 * |  用例集  | WarpTimelineVisualize
 * | 测试函数 | WarpTimelineVisualize::TimelineToJson
 * |  用例名  | timeline_to_json_generates_warp_trace_only_in_memory
 * | 用例描述 | 测试warp timeline仅在内存中生成标准trace数据且不落独立文件
 */
TEST(WarpTimelineVisualize, timeline_to_json_generates_warp_trace_only_in_memory) {
    GlobalMockObject::verify();
    const std::string testDir = "test/ut/resources/op_profiling/warp_timeline_visualize";
    std::experimental::filesystem::remove_all(testDir);
    const std::string outputPath = JoinPath({testDir, "device0/add/0"});
    WriteWarpTimelineBin(outputPath, {{100, 160}});
    ScopedAicoreFreqMock freqMock;

    WarpTimelineVisualize warpTimelineVisualize;
    ASSERT_TRUE(warpTimelineVisualize.TimelineToJson(outputPath));

    nlohmann::json traceJson = warpTimelineVisualize.GetTimelineJson();
    ASSERT_TRUE(traceJson.contains("traceEvents"));
    ASSERT_TRUE(traceJson["traceEvents"].is_array());
    ASSERT_EQ(traceJson["traceEvents"].size(), 2);
    EXPECT_EQ(traceJson["traceEvents"][0]["name"], "Warp_0");
    EXPECT_EQ(traceJson["traceEvents"][0]["pid"], "warp.core0.veccore0");
    EXPECT_EQ(traceJson["traceEvents"][0]["tid"], "Warp 0");
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][0]["ts"].get<double>(), 0.0);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][0]["dur"].get<double>(), 0.06);
    EXPECT_EQ(traceJson["traceEvents"][0]["args"]["core_id"], 0);
    EXPECT_EQ(traceJson["traceEvents"][0]["args"]["core_type"], TEST_CORE_TYPE_VEC0);
    EXPECT_EQ(traceJson["traceEvents"][1]["name"], "thread_sort_index");
    EXPECT_EQ(traceJson["traceEvents"][1]["args"]["sort_index"], 0);
    EXPECT_FALSE(IsExist(JoinPath({outputPath, "warp_timeline_trace.json"})));

    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | WarpTimelineVisualize
 * | 测试函数 | WarpTimelineVisualize::TimelineToJson
 * |  用例名  | timeline_to_json_sorts_warp_threads_by_numeric_id
 * | 用例描述 | 测试warp timeline按warp数字序号排序显示
 */
TEST(WarpTimelineVisualize, timeline_to_json_sorts_warp_threads_by_numeric_id) {
    GlobalMockObject::verify();
    const std::string testDir = "test/ut/resources/op_profiling/warp_timeline_visualize_sort";
    std::experimental::filesystem::remove_all(testDir);
    const std::string outputPath = JoinPath({testDir, "device0/add/0"});
    std::vector<std::pair<uint64_t, uint64_t>> warpTimes(11, {0, 0});
    warpTimes[0] = {100, 160};
    warpTimes[1] = {110, 170};
    warpTimes[10] = {120, 180};
    WriteWarpTimelineBin(outputPath, warpTimes);
    ScopedAicoreFreqMock freqMock;

    WarpTimelineVisualize warpTimelineVisualize;
    ASSERT_TRUE(warpTimelineVisualize.TimelineToJson(outputPath));

    nlohmann::json traceJson = warpTimelineVisualize.GetTimelineJson();
    ASSERT_EQ(traceJson["traceEvents"].size(), 6);
    EXPECT_EQ(traceJson["traceEvents"][3]["name"], "thread_sort_index");
    EXPECT_EQ(traceJson["traceEvents"][3]["tid"], "Warp 0");
    EXPECT_EQ(traceJson["traceEvents"][3]["args"]["sort_index"], 0);
    EXPECT_EQ(traceJson["traceEvents"][4]["name"], "thread_sort_index");
    EXPECT_EQ(traceJson["traceEvents"][4]["tid"], "Warp 1");
    EXPECT_EQ(traceJson["traceEvents"][4]["args"]["sort_index"], 1);
    EXPECT_EQ(traceJson["traceEvents"][5]["name"], "thread_sort_index");
    EXPECT_EQ(traceJson["traceEvents"][5]["tid"], "Warp 10");
    EXPECT_EQ(traceJson["traceEvents"][5]["args"]["sort_index"], 10);

    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | WarpTimelineVisualize
 * | 测试函数 | WarpTimelineVisualize::TimelineToJson
 * |  用例名  | timeline_to_json_normalizes_each_core_warps_to_min_start
 * | 用例描述 | 测试warp timeline按core分别对齐到统一起点
 */
TEST(WarpTimelineVisualize, timeline_to_json_normalizes_each_core_warps_to_min_start) {
    GlobalMockObject::verify();
    const std::string testDir = "test/ut/resources/op_profiling/warp_timeline_visualize_min";
    std::experimental::filesystem::remove_all(testDir);
    const std::string outputPath = JoinPath({testDir, "device0/add/0"});
    WriteWarpTimelineBin(outputPath, {{300, 360}, {340, 380}}, 0, TEST_CORE_TYPE_VEC0);
    WriteWarpTimelineBin(outputPath, {{100, 180}}, 0, TEST_CORE_TYPE_VEC1, true);
    ScopedAicoreFreqMock freqMock;

    WarpTimelineVisualize warpTimelineVisualize;
    ASSERT_TRUE(warpTimelineVisualize.TimelineToJson(outputPath));

    nlohmann::json traceJson = warpTimelineVisualize.GetTimelineJson();
    ASSERT_EQ(traceJson["traceEvents"].size(), 6);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][0]["ts"].get<double>(), 0.0);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][0]["dur"].get<double>(), 0.06);
    EXPECT_EQ(traceJson["traceEvents"][0]["pid"], "warp.core0.veccore0");
    EXPECT_NEAR(traceJson["traceEvents"][1]["ts"].get<double>(), 0.04, 1e-9);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][1]["dur"].get<double>(), 0.04);
    EXPECT_EQ(traceJson["traceEvents"][1]["pid"], "warp.core0.veccore0");
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][2]["ts"].get<double>(), 0.0);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][2]["dur"].get<double>(), 0.08);
    EXPECT_EQ(traceJson["traceEvents"][2]["pid"], "warp.core0.veccore1");

    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | WarpTimelineVisualize
 * | 测试函数 | WarpTimelineVisualize::TimelineToJson
 * |  用例名  | timeline_to_json_aligns_warp_start_to_external_trace_min
 * | 用例描述 | 测试warp timeline使用外部trace最小起点做对齐
 */
TEST(WarpTimelineVisualize, timeline_to_json_aligns_warp_start_to_external_trace_min) {
    GlobalMockObject::verify();
    const std::string testDir = "test/ut/resources/op_profiling/warp_timeline_visualize_external_min";
    std::experimental::filesystem::remove_all(testDir);
    const std::string outputPath = JoinPath({testDir, "device0/add/0"});
    WriteWarpTimelineBin(outputPath, {{300, 360}}, 0, TEST_CORE_TYPE_VEC0);
    WriteWarpTimelineBin(outputPath, {{100, 180}}, 0, TEST_CORE_TYPE_VEC1, true);
    ScopedAicoreFreqMock freqMock;

    WarpTimelineVisualize warpTimelineVisualize;
    ASSERT_TRUE(warpTimelineVisualize.TimelineToJson(outputPath, 7.5));

    nlohmann::json traceJson = warpTimelineVisualize.GetTimelineJson();
    ASSERT_EQ(traceJson["traceEvents"].size(), 4);
    EXPECT_NEAR(traceJson["traceEvents"][0]["ts"].get<double>(), 7.5, 1e-9);
    EXPECT_NEAR(traceJson["traceEvents"][1]["ts"].get<double>(), 7.5, 1e-9);

    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | WarpTimelineVisualize
 * | 测试函数 | WarpTimelineVisualize::TimelineToJson
 * |  用例名  | timeline_to_json_reports_unexpected_cube_warp_records
 * | 用例描述 | 测试warp timeline不静默过滤异常cube记录
 */
TEST(WarpTimelineVisualize, timeline_to_json_reports_unexpected_cube_warp_records) {
    GlobalMockObject::verify();
    const std::string testDir = "test/ut/resources/op_profiling/warp_timeline_visualize_cube";
    std::experimental::filesystem::remove_all(testDir);
    const std::string outputPath = JoinPath({testDir, "device0/add/0"});
    WriteWarpTimelineBin(outputPath, {{300, 360}}, 0, TEST_CORE_TYPE_CUBE0);
    WriteWarpTimelineBin(outputPath, {{100, 160}}, 0, TEST_CORE_TYPE_VEC0, true);
    ScopedAicoreFreqMock freqMock;

    WarpTimelineVisualize warpTimelineVisualize;
    ASSERT_TRUE(warpTimelineVisualize.TimelineToJson(outputPath));

    nlohmann::json traceJson = warpTimelineVisualize.GetTimelineJson();
    ASSERT_EQ(traceJson["traceEvents"].size(), 4);
    EXPECT_EQ(traceJson["traceEvents"][0]["pid"], "warp.core0.cubecore0");
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][0]["ts"].get<double>(), 0.0);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][0]["dur"].get<double>(), 0.06);
    EXPECT_EQ(traceJson["traceEvents"][0]["args"]["core_type"], TEST_CORE_TYPE_CUBE0);
    EXPECT_EQ(traceJson["traceEvents"][1]["pid"], "warp.core0.veccore0");
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][1]["ts"].get<double>(), 0.0);
    EXPECT_DOUBLE_EQ(traceJson["traceEvents"][1]["dur"].get<double>(), 0.06);
    EXPECT_EQ(traceJson["traceEvents"][1]["args"]["core_type"], TEST_CORE_TYPE_VEC0);

    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | WarpTimelineVisualize
 * | 测试函数 | WarpTimelineVisualize::TimelineToJson
 * |  用例名  | timeline_to_json_maps_a6_cube_core_type
 * | 用例描述 | 测试A6将coreType 1识别为Cube小核
 */
TEST(WarpTimelineVisualize, timeline_to_json_maps_a6_cube_core_type) {
    GlobalMockObject::verify();
    const std::string testDir = "test/ut/resources/op_profiling/warp_timeline_visualize_a6";
    std::experimental::filesystem::remove_all(testDir);
    const std::string outputPath = JoinPath({testDir, "device0/add/0"});
    constexpr uint32_t a6CubeCoreType = 1U;
    WriteWarpTimelineBin(outputPath, {}, 0, TEST_CORE_TYPE_VEC0);
    WriteWarpTimelineBin(outputPath, {}, 0, a6CubeCoreType, true);
    WriteWarpTimelineBin(outputPath, {{300, 360}}, 35, TEST_CORE_TYPE_VEC0, true);
    WriteWarpTimelineBin(outputPath, {{300, 360}}, 0, a6CubeCoreType, true);
    WarpTimelineVisualize warpTimelineVisualize;
    ScopedAicoreFreqMock freqMock;
    ASSERT_TRUE(warpTimelineVisualize.TimelineToJson(outputPath, 0.0, "Ascend960DT_966B8"));

    nlohmann::json traceJson = warpTimelineVisualize.GetTimelineJson();
    const auto &events = traceJson["traceEvents"];
    ASSERT_EQ(events.size(), 4);
    EXPECT_EQ(events[0]["pid"], "warp.core35.veccore0");
    EXPECT_EQ(events[0]["args"]["block_id"], 1);
    EXPECT_DOUBLE_EQ(events[0]["dur"].get<double>(), 0.06);
    EXPECT_EQ(events[1]["pid"], "warp.core0.cubecore0");
    EXPECT_EQ(events[1]["args"]["block_id"], 1);
    EXPECT_EQ(events[1]["args"]["core_type"], a6CubeCoreType);

    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | DataVisualize::MergeTraceJson
 * |  用例名  | merge_trace_json_appends_warp_events_without_overwriting_metadata
 * | 用例描述 | 测试合并warp trace时追加事件且不覆盖基础元数据
 */
TEST(DataVisualize, merge_trace_json_appends_warp_events_without_overwriting_metadata) {
    nlohmann::json baseTrace = MakeTracePayload("op-biuperf", "base_event");
    nlohmann::json warpTrace = MakeTracePayload("op", "warp_event");

    DataVisualize::MergeTraceJson(baseTrace, warpTrace);

    ASSERT_TRUE(baseTrace.contains("traceEvents"));
    ASSERT_TRUE(baseTrace["traceEvents"].is_array());
    EXPECT_EQ(baseTrace["traceEvents"].size(), 2);
    EXPECT_EQ(baseTrace["traceEvents"][0]["name"], "base_event");
    EXPECT_EQ(baseTrace["traceEvents"][1]["name"], "warp_event");
    EXPECT_EQ(baseTrace["profilingType"], "op-biuperf");
    EXPECT_EQ(baseTrace["displayTimeUnit"], "ns");
    EXPECT_EQ(baseTrace["schemaVersion"], 1);
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | DataVisualize::MergeTraceJson
 * |  用例名  | merge_trace_json_uses_warp_payload_when_base_trace_missing
 * | 用例描述 | 测试基础trace缺失时直接使用warp payload作为最终trace
 */
TEST(DataVisualize, merge_trace_json_uses_warp_payload_when_base_trace_missing) {
    nlohmann::json baseTrace;
    nlohmann::json warpTrace = MakeTracePayload("op", "warp_event");

    DataVisualize::MergeTraceJson(baseTrace, warpTrace);

    ASSERT_TRUE(baseTrace.contains("traceEvents"));
    EXPECT_EQ(baseTrace["profilingType"], "op");
    EXPECT_EQ(baseTrace["traceEvents"].size(), 1);
    EXPECT_EQ(baseTrace["traceEvents"][0]["name"], "warp_event");
}

/**
 * |  用例集  | DataVisualize
 * | 测试函数 | DataVisualize::MergeTraceJson
 * |  用例名  | merge_trace_json_ignores_invalid_warp_payload
 * | 用例描述 | 测试warp payload无效时不会污染已有trace数据
 */
TEST(DataVisualize, merge_trace_json_ignores_invalid_warp_payload) {
    nlohmann::json baseTrace = MakeTracePayload("op-biuperf", "base_event");
    nlohmann::json beforeMerge = baseTrace;
    nlohmann::json invalidWarpTrace;
    invalidWarpTrace["profilingType"] = "op";
    invalidWarpTrace["traceEvents"] = nlohmann::json::array();

    DataVisualize::MergeTraceJson(baseTrace, invalidWarpTrace);
    EXPECT_EQ(baseTrace, beforeMerge);
}

TEST(DataVisualize, split_crossing_events_reuses_tracks_and_preserves_event_data) {
    nlohmann::json events = nlohmann::json::array();
    auto add = [&](int start, int duration) {
        events.push_back({{"ph", "X"}, {"pid", 1}, {"tid", "MTE1"}, {"ts", start}, {"dur", duration}});
    };
    add(5, 10);
    add(0, 10);
    add(1, 2); // nested
    add(15, 10);
    add(20, 10);
    events.push_back({{"ph", "s"}, {"pid", 1}, {"tid", "MTE1"}, {"ts", 5}, {"id", 7}});
    events.push_back({{"ph", "M"}, {"pid", 1}, {"tid", "MTE1"}, {"name", "thread_name"}, {"args", {{"name", "MTE1"}}}});
    auto expected = events;
    for (auto &event : expected) {
        event["tid"] = "MTE1_1";
    }
    expected[0]["tid"] = "MTE1_2";
    expected[4]["tid"] = "MTE1_2";
    expected.back()["args"]["name"] = "MTE1_1";
    expected.push_back(
        {{"ph", "M"}, {"pid", 1}, {"tid", "MTE1_2"}, {"name", "thread_name"}, {"args", {{"name", "MTE1_2"}}}});
    for (int lane = 0; lane < 2; ++lane) {
        nlohmann::json metadata = {{"ph", "M"}, {"pid", 1}, {"tid", "MTE1_" + std::to_string(lane + 1)},
            {"name", "thread_sort_index"}, {"args", {{"sort_index", lane}}}};
        expected.insert(expected.begin() + lane, metadata);
    }

    DataVisualize::NormalizeCrossingTimeline(events);
    EXPECT_EQ(events, expected);
}

TEST(DataVisualize, split_lane_numbers_skip_names_in_use_by_the_same_process) {
    nlohmann::json events = nlohmann::json::array({
        {{"ph", "X"}, {"pid", 1}, {"tid", "MTE1"}, {"ts", 0}, {"dur", 10}},
        {{"ph", "X"}, {"pid", 1}, {"tid", "MTE1"}, {"ts", 5}, {"dur", 10}},
        {{"ph", "X"}, {"pid", 1}, {"tid", "MTE1_1"}, {"ts", 0}, {"dur", 1}},
        {{"ph", "X"}, {"pid", 2}, {"tid", "MTE1_2"}, {"ts", 0}, {"dur", 1}},
    });
    auto expected = events;
    expected[0]["tid"] = "MTE1_2";
    expected[1]["tid"] = "MTE1_3";
    DataVisualize::NormalizeCrossingTimeline(events);
    ASSERT_EQ(events.size(), expected.size() + 3);
    EXPECT_EQ(events[0]["tid"], "MTE1_2");
    EXPECT_EQ(events[1]["tid"], "MTE1_3");
    EXPECT_TRUE(std::equal(expected.begin(), expected.end(), events.begin() + 2));
}

TEST(DataVisualize, split_checks_raw_and_perfetto_intervals_and_reuses_two_lanes) {
    nlohmann::json events = nlohmann::json::array();
    auto add = [&](const char *name, double start, double dur) {
        events.push_back({{"ph", "X"}, {"pid", 1}, {"tid", "MTE1"}, {"name", name}, {"ts", start}, {"dur", dur}});
    };
    // The first two cross only in the source trace. The next two touch there but cross at [7,20), [19,32) ns.
    add("raw A", 0, 0.0012);
    add("raw B", 0.0011, 0.0013);
    add("A", 11.0f / 1650, 21.0f / 1650);
    add("B", 32.0f / 1650, 21.0f / 1650);
    // MatMul core4: the nested load ends one nanosecond after RLS_BUF in Perfetto.
    add("LOAD_L1_TO_L0B_2DV2", 11.234545707702637, 0.09575757384300232);
    add("RLS_BUF", 9.288484573364258, 2.042424201965332);
    // The raw slices touch at this timestamp, beyond the range of exact integer nanoseconds in a double.
    add("large A", 10000000000001.0, 0.0025);
    add("large B", 10000000000001.002, 0.002);
    events.push_back({{"ph", "f"}, {"pid", 1}, {"tid", "MTE1"}, {"ts", 11.234545707702637}, {"id", 7}});
    auto expected = events;
    for (auto &event : expected) {
        event["tid"] = "MTE1_1";
    }
    for (size_t index : {1U, 3U, 4U, 7U}) {
        expected[index]["tid"] = "MTE1_2";
    }

    DataVisualize::NormalizeCrossingTimeline(events);
    ASSERT_EQ(events.size(), expected.size() + 2);
    EXPECT_EQ(nlohmann::json(events.begin() + 2, events.end()), expected);
}

namespace {
void ExpectBiuPairOnSeparateLanes(int firstStart, int firstDuration, int secondStart, int secondDuration) {
    const auto instruction = [](int startCycle, int durationCycles) -> nlohmann::json {
        constexpr float frequencyMHz = 1650.0f;
        return {{"ph", "X"}, {"pid", "core4.cubecore"}, {"tid", "MTE1"}, {"ts", startCycle / frequencyMHz},
            {"dur", durationCycles / frequencyMHz}};
    };
    auto first = instruction(firstStart, firstDuration);
    auto second = instruction(secondStart, secondDuration);
    auto events = nlohmann::json::array({second, first}); // also check that input order is preserved

    DataVisualize::NormalizeCrossingTimeline(events);

    first["tid"] = "MTE1_1";
    second["tid"] = "MTE1_2";
    ASSERT_EQ(events.size(), 4U);
    EXPECT_EQ(events.at(2), second);
    EXPECT_EQ(events.at(3), first);
}
}

TEST(DataVisualize, splits_touching_instructions_when_perfetto_rounding_creates_a_crossing) {
    // The instructions touch at cycle 32. Perfetto imports them as [7,20) and [19,32) ns.
    ExpectBiuPairOnSeparateLanes(11, 21, 32, 21);
}

TEST(DataVisualize, splits_nested_matmul_instructions_when_perfetto_rounding_creates_a_crossing) {
    // RLS_BUF contains LOAD_L1_TO_L0B_2DV2 in cycles. Their rounded ends are 11330 and 11331 ns.
    ExpectBiuPairOnSeparateLanes(15326, 3370, 18537, 158);
}

TEST(DataVisualize, rounded_equal_starts_zero_duration_nesting_and_touching_can_share_one_lane) {
    nlohmann::json events = nlohmann::json::array();
    auto add = [&](double start, double dur) {
        events.push_back({{"ph", "X"}, {"pid", 1}, {"tid", "MTE1"}, {"ts", start}, {"dur", dur}});
    };
    add(0.01051, 0.00060); // [11,12) ns
    add(0.01120, 0.00500); // [11,16) ns, same rounded start with a later end
    add(0.01200, 0.00025); // [12,12) ns
    add(0.01300, 0.00200); // [13,15) ns, nested in the second slice
    add(0.01700, 0.00100); // [17,18) ns
    add(0.01801, 0.00100); // [18,19) ns
    const auto expected = events;

    DataVisualize::NormalizeCrossingTimeline(events);
    EXPECT_EQ(events, expected);
}

TEST(DataVisualize, split_sibling_tracks_have_consecutive_sort_indices_within_each_core) {
    nlohmann::json events = nlohmann::json::array();
    for (auto pipe : {"MTE2", "CUBE", "MTE1"}) {
        events.push_back({{"ph", "X"}, {"pid", "core1"}, {"tid", pipe}, {"ts", 0}, {"dur", 10}});
        events.push_back({{"ph", "X"}, {"pid", "core1"}, {"tid", pipe}, {"ts", 5}, {"dur", 10}});
    }
    events.push_back({{"ph", "M"}, {"pid", "core1"}, {"tid", "MTE2"}, {"name", "thread_sort_index"},
        {"args", {{"sort_index", -5}}}});
    events.push_back({{"ph", "X"}, {"pid", "core0"}, {"tid", "MTE2"}, {"ts", 0}, {"dur", 1}});
    const auto otherCore = events.back();
    DataVisualize::NormalizeCrossingTimeline(events);
    EXPECT_EQ(events.back(), otherCore);

    std::map<std::string, int> indices;
    for (const auto &event : events) {
        if (event.value("name", "") == "thread_sort_index") {
            EXPECT_EQ(event["pid"], "core1");
            EXPECT_TRUE(
                indices.emplace(event.at("tid").get<std::string>(), event["args"]["sort_index"].get<int>()).second);
        }
    }
    ASSERT_EQ(indices.size(), 6U);
    EXPECT_EQ(indices.at("MTE2_1"), 0);
    for (auto pipe : {"CUBE", "MTE1", "MTE2"}) {
        EXPECT_EQ(indices.at(std::string(pipe) + "_2"), indices.at(std::string(pipe) + "_1") + 1);
    }
}

TEST(DataVisualize, split_lanes_are_declared_in_numeric_order_across_cores_before_instructions) {
    nlohmann::json events = nlohmann::json::array();
    auto add = [&](int core, const char *pipe, int ts) {
        events.push_back({{"pid", core}, {"tid", pipe}, {"ph", "X"}, {"ts", ts}, {"dur", 20}});
    };
    for (int ts = 0; ts < 2; ++ts) {
        add(0, "MTE2", ts);
        add(0, "CUBE", ts);
    }
    for (int ts = 0; ts < 10; ++ts) {
        add(1, "CUBE", ts);
    }
    DataVisualize::NormalizeCrossingTimeline(events);
    std::vector<std::string> firstSeen;
    for (const auto &event : events) {
        if (event["ph"] != "M") {
            break;
        }
        const auto tid = event.at("tid").get<std::string>();
        if (std::find(firstSeen.begin(), firstSeen.end(), tid) == firstSeen.end()) {
            firstSeen.push_back(tid);
        }
    }
    std::vector<std::string> expected;
    for (int lane = 1; lane <= 10; ++lane) {
        expected.push_back("CUBE_" + std::to_string(lane));
    }
    expected.push_back("MTE2_1");
    expected.push_back("MTE2_2");
    EXPECT_EQ(firstSeen, expected);
}

TEST(DataVisualize, writes_separate_trace_even_without_crossing) {
    const std::string outputPath = "./test_lane_split_trace_ut";
    const std::string splitPath = outputPath + "/dump/trace_sep.json";
    nlohmann::json trace = {{"traceEvents",
        nlohmann::json::array({
            {{"ph", "X"}, {"pid", 0}, {"tid", "pipe"}, {"ts", 0}, {"dur", 10}},
        })}};
    const auto original = trace;
    DataVisualize::WriteLaneSplitTraceJson(outputPath, trace);
    std::ifstream input(splitPath);
    ASSERT_TRUE(input.good());
    nlohmann::json result;
    input >> result;
    EXPECT_EQ(result, original);
    EXPECT_EQ(trace, original);
    std::remove(splitPath.c_str());
    std::remove((outputPath + "/dump").c_str());
    std::remove(outputPath.c_str());
}

/**
 * |  用例集  | LcclTimelineParser
 * | 测试函数 | LcclTimelineParser::ProcessAicoreData
 * |  用例名  | test_lccl_process_data_correct
 * | 用例描述 | 测试处理LCCL算子AICORE数据后生成正确的timeline事件
 */
TEST(LcclTimelineParser, test_lccl_process_data_correct)
{
    unique_ptr<DataHandler> handler = Utility::MakeUnique<DataHandlerOf910B>();
    shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    shared_ptr<Visualize::BasicPmu> basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);

    LcclTimelineParser parser{0, opBasicInfoPtr, basicPmuPtr};

    parser.blockSystemTimes_  = {{0, {{48117105577516, 48117105578916}, {48117105577516, 48117105581350},
                                                 {48117105577516, 48117105581921}}}};
    LcclDumpLogInfo info1 = {1, 0, 48117105578953};
    LcclDumpLogInfo info2 = {1, 0, 48117105578999};
    LcclDumpLogInfo info3 = {2, 0, 48117105579953};
    LcclDumpLogInfo info4 = {2, 0, 48117105579999};
    vector<LcclDumpLogInfo> aicoreTimeStamps = {info1, info2, info3, info4};
    parser.ProcessAicoreData(aicoreTimeStamps);
    EXPECT_EQ(parser.timelineJson_.size(), 9);
}

/**
 * |  用例集  | LcclTimelineParser
 * | 测试函数 | LcclTimelineParser::ProcessAicoreData
 * |  用例名  | test_lccl_process_data_skips_invalid_log_id
 * | 用例描述 | 非法logId记录被忽略，不进入AICORE时间线
 */
TEST(LcclTimelineParser, test_lccl_process_data_skips_invalid_log_id)
{
    unique_ptr<DataHandler> handler = Utility::MakeUnique<DataHandlerOf910B>();
    shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    shared_ptr<Visualize::BasicPmu> basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);
    LcclTimelineParser parser{0, opBasicInfoPtr, basicPmuPtr};

    vector<LcclDumpLogInfo> aicoreTimeStamps = {
        {UINT32_MAX, 0, 48117105578953},
        {UINT32_MAX, 0, 48117105578999},
    };
    EXPECT_NO_THROW(parser.ProcessAicoreData(aicoreTimeStamps));
}

/**
 * |  用例集  | LcclTimelineParser
 * | 测试函数 | LcclTimelineParser::TimelineToJson
 * |  用例名  | test_generate_lccl_timeline_correct
 * | 用例描述 | 测试LCCL算子通算流水图可正确生成traceEvents输出
 */
TEST(LcclTimelineParser, test_generate_lccl_timeline_correct)
{
    GlobalMockObject::verify();
    std::string testDir = "test/ut/resources/op_profiling/OPPO";
    auto outputPath = JoinPath({testDir, "device0/add/0"});
    MkdirRecusively(outputPath);
    unique_ptr<DataHandler> handler = Utility::MakeUnique<DataHandlerOf910B>();
    shared_ptr<Visualize::OpBasicInfo> opBasicInfoPtr = Utility::MakeShared<Visualize::OpBasicInfo>(handler);
    shared_ptr<Visualize::BasicPmu> basicPmuPtr = Utility::MakeShared<Visualize::BasicPmu>(handler);
    opBasicInfoPtr->soc_ = "Ascend910B1";
    LcclTimelineParser parser{0, opBasicInfoPtr, basicPmuPtr};
    MOCKER(&LcclTimelineParser::GetTimeStamp<LcclDumpLogInfo>).stubs().will(returnValue(true));
    ASSERT_TRUE(parser.TimelineToJson(outputPath));
    ASSERT_TRUE(parser.timelineJson_.contains("traceEvents"));
    ASSERT_TRUE(parser.timelineJson_["traceEvents"].is_array());
    std::experimental::filesystem::remove_all(testDir);
    GlobalMockObject::verify();
}

/**
/* | 用例集 | DataHandlerOf91095
/* |测试函数| Statics
/* | 用例名 | test_statics_mix_operator
/* |用例描述| 测试MIX算子类型的内存数据统计功能
*/
TEST(DataHandlerOf91095, test_statics_mix_operator) {
    // 创建测试对象
    DataHandlerOf91095 handler;

    // 设置 MIX 算子的 memMapDetail_
    handler.memMapDetail_.push_back({
        .blockId = 0,
        .blockType = "cube",
        .opType = Common::OpType::MIX
    });

    // 创建测试的内存记录
    std::vector<Common::MemRecord> memoryRecords;

    // 1. 添加 GM -> REG 的内存访问记录 (subblockId = 0, vec0 子块)
    Common::MemRecord rec1 {};
    rec1.srcMemSize = 1024;
    rec1.blockId = 0;
    rec1.subBlockID = 0;
    rec1.src = Common::MemType::GM;
    rec1.dst = Common::MemType::REG;
    memoryRecords.push_back(rec1);

    // 2. 添加 UB -> L1 的内存访问记录 (subblockId = 1, vec1 子块)
    Common::MemRecord rec2 {};
    rec2.srcMemSize = 512;
    rec2.blockId = 1;
    rec2.subBlockID = 0;
    rec2.src = Common::MemType::UB;
    rec2.dst = Common::MemType::L1;
    memoryRecords.push_back(rec2);

    // 3. 添加 L1 -> UB 的内存访问记录 (subblockId = 2, cube 子块)
    Common::MemRecord rec3 {};
    rec3.srcMemSize = 256;
    rec3.blockId = 2;
    rec3.subBlockID = 0;
    rec3.src = Common::MemType::L1;
    rec3.dst = Common::MemType::UB;
    memoryRecords.push_back(rec3);

    // 4. 添加 REG -> GM 的内存访问记录 (subblockId = 0, vec0 子块)
    Common::MemRecord rec4 {};
    rec4.srcMemSize = 768;
    rec4.blockId = 0;
    rec4.subBlockID = 0;
    rec4.src = Common::MemType::REG;
    rec4.dst = Common::MemType::GM;
    memoryRecords.push_back(rec4);

    // 调用 Statics 函数
    std::map<uint64_t, std::map<std::string, uint64_t>> dataSize;
    handler.Statics(memoryRecords, dataSize);

    // 验证 vec0 数据统计 (subblockId = 0)
    auto &vec0Trans = handler.memMapDetail_[0].apiDataTransVolumeVec0;
    ASSERT_FALSE(vec0Trans.empty());
    ASSERT_TRUE(vec0Trans.find("GM_TO_DCACHE") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("DCACHE_TO_VEC") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("VEC_TO_DCACHE") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("DCACHE_TO_GM") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("GM_TO_DCACHE_DATA") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("DCACHE_TO_VEC_DATA") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("VEC_TO_DCACHE_DATA") != vec0Trans.end());
    ASSERT_TRUE(vec0Trans.find("DCACHE_TO_GM_DATA") != vec0Trans.end());

    // 验证 vec1 数据统计 (subblockId = 1)
    auto &vec1Trans = handler.memMapDetail_[0].apiDataTransVolumeVec1;
    ASSERT_FALSE(vec1Trans.empty());
    ASSERT_TRUE(vec1Trans.find("UB_TO_L1") != vec1Trans.end());
    ASSERT_TRUE(vec1Trans.find("UB_TO_L1_DATA") != vec1Trans.end());

    // 验证 cube 数据统计 (subblockId = 2)
    auto &cubeTrans = handler.memMapDetail_[0].ApiDataTransVolume_;
    ASSERT_FALSE(cubeTrans.empty());
    ASSERT_TRUE(cubeTrans.find("L1_TO_UB") != cubeTrans.end());
    ASSERT_TRUE(cubeTrans.find("L1_TO_UB_DATA") != cubeTrans.end());

    // 验证 dataSize 统计
    ASSERT_TRUE(dataSize.find(0) != dataSize.end());
    auto &aicore0Data = dataSize[0];
    ASSERT_FALSE(aicore0Data.empty());
    // 所有数据应该汇总到 aicoreId = 0
}

/**
/* | 用例集 | DataHandlerOf91095
/* |测试函数| Statics
/* | 用例名 | test_statics_non_mix_operator
/* |用例描述| 测试非MIX算子类型的内存数据统计功能
*/
TEST(DataHandlerOf91095, test_statics_non_mix_operator) {
    // 创建测试对象
    DataHandlerOf91095 handler;

    // 设置非 MIX 算子的 memMapDetail_
    handler.memMapDetail_.push_back({
        .blockId = 0,
        .blockType = "vector0",
        .opType = Common::OpType::VECTOR
    });

    // 创建测试的内存记录
    std::vector<Common::MemRecord> memoryRecords;

    // 1. 添加 GM -> UB 的内存访问记录 (subblockId = 0)
    Common::MemRecord rec1 {};
    rec1.srcMemSize = 2048;
    rec1.blockId = 0;
    rec1.subBlockID = 0;
    rec1.src = Common::MemType::GM;
    rec1.dst = Common::MemType::UB;
    memoryRecords.push_back(rec1);

    // 2. 添加 REG -> GM 的内存访问记录 (subblockId = 1)
    Common::MemRecord rec2 {};
    rec2.srcMemSize = 1024;
    rec2.blockId = 1;
    rec2.subBlockID = 0;
    rec2.src = Common::MemType::REG;
    rec2.dst = Common::MemType::GM;
    memoryRecords.push_back(rec2);

    // 3. 添加 UB -> VEC 的内存访问记录 (subblockId = 0)
    Common::MemRecord rec3 {};
    rec3.srcMemSize = 512;
    rec3.blockId = 0;
    rec3.subBlockID = 0;
    rec3.src = Common::MemType::UB;
    rec3.dst = Common::MemType::REG;
    memoryRecords.push_back(rec3);

    // 4. 添加 GM -> REG 的内存访问记录 (subblockId = 1, vec1)
    Common::MemRecord rec4 {};
    rec4.srcMemSize = 768;
    rec4.blockId = 1;
    rec4.subBlockID = 0;
    rec4.src = Common::MemType::GM;
    rec4.dst = Common::MemType::REG;
    memoryRecords.push_back(rec4);

    // 调用 Statics 函数
    std::map<uint64_t, std::map<std::string, uint64_t>> dataSize;
    handler.Statics(memoryRecords, dataSize);

    // 验证通用数据统计
    auto &transVolume = handler.memMapDetail_[0].ApiDataTransVolume_;
    ASSERT_FALSE(transVolume.empty());
    ASSERT_TRUE(transVolume.find("GM_TO_UB") != transVolume.end());
    ASSERT_TRUE(transVolume.find("GM_TO_UB_DATA") != transVolume.end());
    ASSERT_TRUE(transVolume.find("VEC_TO_DCACHE") != transVolume.end());
    ASSERT_TRUE(transVolume.find("DCACHE_TO_GM") != transVolume.end());
    ASSERT_TRUE(transVolume.find("VEC_TO_DCACHE_DATA") != transVolume.end());
    ASSERT_TRUE(transVolume.find("DCACHE_TO_GM_DATA") != transVolume.end());
    ASSERT_TRUE(transVolume.find("UB_TO_VEC") != transVolume.end());
    ASSERT_TRUE(transVolume.find("UB_TO_VEC_DATA") != transVolume.end());
    ASSERT_TRUE(transVolume.find("GM_TO_DCACHE") != transVolume.end());
    ASSERT_TRUE(transVolume.find("DCACHE_TO_VEC") != transVolume.end());
    ASSERT_TRUE(transVolume.find("GM_TO_DCACHE_DATA") != transVolume.end());
    ASSERT_TRUE(transVolume.find("DCACHE_TO_VEC_DATA") != transVolume.end());

    // 验证非 MIX 算子不会填充 vec0/vec1 特定字段
    ASSERT_TRUE(handler.memMapDetail_[0].apiDataTransVolumeVec0.empty());
    ASSERT_TRUE(handler.memMapDetail_[0].apiDataTransVolumeVec1.empty());

    // 验证 dataSize 统计
    ASSERT_TRUE(dataSize.find(0) != dataSize.end());
    auto &aicore0Data = dataSize[0];
    ASSERT_FALSE(aicore0Data.empty());
    // 所有数据应该汇总到 aicoreId = 0
}

/**
/* | 用例集 | DataHandlerOf91095
/* |测试函数| Statics
/* | 用例名 | test_statics_empty_records
/* |用例描述| 测试空内存记录的处理
*/
TEST(DataHandlerOf91095, test_statics_empty_records) {
    // 创建测试对象
    DataHandlerOf91095 handler;

    // 设置 memMapDetail_
    handler.memMapDetail_.push_back({
        .blockId = 0,
        .blockType = "vector0",
        .opType = Common::OpType::VECTOR
    });

    // 空的内存记录
    std::vector<Common::MemRecord> memoryRecords;

    // 调用 Statics 函数
    std::map<uint64_t, std::map<std::string, uint64_t>> dataSize;
    handler.Statics(memoryRecords, dataSize);

    // 验证结果：应该为空
    ASSERT_TRUE(handler.memMapDetail_[0].ApiDataTransVolume_.empty());
    ASSERT_TRUE(handler.memMapDetail_[0].apiDataTransVolumeVec0.empty());
    ASSERT_TRUE(handler.memMapDetail_[0].apiDataTransVolumeVec1.empty());
    ASSERT_TRUE(dataSize.empty());
}

/**
 * |  用例集  | CachelineHeatMap
 * | 测试函数 | CachelineHeatMap::ToJson
 * | 测试场景 | CachelineHeatMap未填入任何cacheline数据，调用ToJson。
 * | 预期结果 | ToJson返回false。
 */
TEST(CachelineHeatMap, to_json_without_cacheline_data_expect_false) {
    const std::string root = "test/ut/resources/cacheline_heat_map_empty";
    RemoveAll(root);
    CachelineHeatMap heatMap(nullptr);
    EXPECT_FALSE(heatMap.ToJson(root));
    RemoveAll(root);
}

/**
 * |  用例集  | CachelineHeatMap
 * | 测试函数 | CachelineHeatMap::ToJson
 * | 测试场景 | 起始PC为0x1000，cacheline 0有2次命中、1次未命中。
 * | 预期结果 | ToJson返回true，生成1条Cacheline Id为0的记录，Hit计数为2、Miss计数为1。
 */
TEST(CachelineHeatMap, to_json_with_two_hits_and_one_miss_expect_matching_cacheline_counts) {
    const std::string root = "test/ut/resources/cacheline_heat_map";
    RemoveAll(root);
    const std::string dump = JoinPath({root, "dump"});
    ASSERT_TRUE(MkdirRecusively(dump));
    ASSERT_TRUE(WriteFileByStream(JoinPath({dump, "pc_start_addr.txt"}), "0x1000\n"));

    CachelineHeatMap heatMap(nullptr);
    CacheMetrics metric(0);
    metric.Hit(0x1000);
    metric.Hit(0x1010);
    metric.Miss(0x2000);
    heatMap.clidBasedCacheData_.push_back(metric);

    ASSERT_TRUE(heatMap.ToJson(root));
    nlohmann::json json = heatMap.GetCacheLineHeatMapJson();
    ASSERT_TRUE(json.contains("Cacheline Records"));
    ASSERT_EQ(json["Cacheline Records"].size(), 1U);
    EXPECT_EQ(json["Cacheline Records"][0]["Cacheline Id"], 0);
    EXPECT_EQ(json["Cacheline Records"][0]["Hit"]["Value"][0], 2);
    EXPECT_EQ(json["Cacheline Records"][0]["Miss"]["Value"][0], 1);
    RemoveAll(root);
}


TEST(AicoreTimelineBoundary, a5_a6_preserve_old_and_packed_formats_on_unambiguous_inputs)
{
    for (const auto *soc : {"Ascend950DT_9571", "Ascend960DT_966B8"}) {
        const bool a6 = std::string(soc).find("Ascend960") == 0;
        std::unique_ptr<DataHandler> handler = MakeUnique<DataHandler>();
        auto info = MakeShared<OpBasicInfo>(handler);
        auto pmu = MakeShared<BasicPmu>(handler);
        info->soc_ = soc;
        AicoreTimelineParser parser(0, info, pmu);
        parser.chipSeries_ = parser.GetChipTypeSeries();
        for (const bool cube : {false, true}) {
            parser.aicBlocKNum_ = cube ? 2 : 0;
            parser.aivBlockNum_ = cube ? 0 : 2;
            for (const bool packed : {false, true}) {
                const uint32_t physical = cube ? 1 : (a6 ? 35 : 18);
                const uint32_t id = packed ? physical << 16U : (cube ? CUBE_BLOCK_START_INDEX : 0);
                std::vector<MsprofAicTimeStampInfo> input = {
                    {3000, id, TIME_STAMP_START, 4}, {4000, id + 1, TIME_STAMP_START, 8}};
                std::vector<MsprofAicTimeStampInfoUpdate> output;
                parser.GetTimeStampType(input, output);
                ASSERT_EQ(output.size(), 2U);
                for (uint32_t i = 0; i < output.size(); ++i) {
                    EXPECT_EQ(output[i].blockId, i);
                    EXPECT_EQ(output[i].type, cube ? AIC_BLOCK : AIV_BLOCK);
                }
            }
        }
    }
}

TEST(AicoreTimelineBoundary, a5_a6_shared_file_pipeline_keeps_vector_counts_and_both_formats)
{
    GlobalMockObject::verify();
    CustomInputConfig::Instance().Reset();
    const std::string root = "test/ut/resources/shared_a5_a6_timeline";
    ASSERT_TRUE(MkdirRecusively(root + "/dump"));
    for (const auto *soc : {"Ascend950DT_9571", "Ascend960DT_966B8"}) {
        const bool a6 = std::string(soc).find("Ascend960") == 0;
        for (const auto &type : {OpType::CUBE, OpType::VECTOR, OpType::MIX}) {
            for (const bool packed : {false, true}) {
                SCOPED_TRACE(std::string(soc) + "/" + type + (packed ? "/packed" : "/old"));
                std::unique_ptr<DataHandler> handler = MakeUnique<DataHandlerOf91095>(
                    a6 ? ChipType::ASCEND960 : ChipType::ASCEND950,
                    a6 ? DefaultDeviceInfoForA6 : DefaultDeviceInfoForA5);
                handler->soc_ = soc;
                auto david = static_cast<DataHandlerOf91095 *>(handler.get());
                david->isAic_ = type != OpType::VECTOR;
                david->isAiv_ = type != OpType::CUBE;
                std::vector<MsprofAicTimeStampInfo> stamps;
                std::vector<std::string> expectedTracks;
                auto append = [&](bool cube, uint16_t subcore) {
                    const std::string name = (cube ? "cube" : "vector") + std::to_string(subcore);
                    const uint16_t logical = type == OpType::CUBE ? 1 : subcore;
                    SplitBlockPmuData row{{}, cube ? OpType::CUBE : OpType::VECTOR,
                        100, static_cast<uint16_t>(type == OpType::MIX ? 0 : logical), name, 0, 2000, 5000};
                    handler->MergeTotalPmuData(row);
                    const uint32_t physical = cube ? 0 : (a6 ? 35 : 18) + subcore;
                    const uint32_t block = packed ? (physical << 16U) | logical :
                        (cube ? CUBE_BLOCK_START_INDEX + logical : logical);
                    stamps.push_back({3000, block, TIME_STAMP_START + 1, 4});
                    stamps.push_back({4000, block, TIME_STAMP_START + 1, 8});
                    stamps.push_back({1500, block, TIME_STAMP_START + 2, 4});
                    stamps.push_back({1600, block, TIME_STAMP_START + 2, 8});
                    expectedTracks.push_back("core" + std::to_string(type == OpType::MIX ? 0 : logical) +
                        "." + std::string(cube ? "cubecore" : "veccore") +
                        std::to_string(type == OpType::VECTOR ? 0 : subcore));
                };
                if (david->isAic_) { append(true, 0); }
                if (david->isAiv_) {
                    for (uint16_t i = 0; i < (a6 ? 1 : 2); ++i) { append(false, i); }
                }
                auto info = MakeShared<OpBasicInfo>(handler);
                auto pmu = MakeShared<BasicPmu>(handler);
                AicoreTimelineParser parser(1000, info, pmu);
                parser.aicpuFreq_ = 1000000;
                WriteBinaryFile(root + "/dump/aic_timestamp.bin",
                    reinterpret_cast<const char *>(stamps.data()), stamps.size() * sizeof(stamps[0]));
                ASSERT_TRUE(parser.TimelineToJson(root));
                const auto trace = parser.GetTimelineJson();
                std::map<std::string, std::pair<float, float>> intervals;
                for (const auto &event : trace.at("traceEvents")) {
                    EXPECT_NE(event.at("name"), std::to_string(TIME_STAMP_START + 2));
                    if (event.at("name") == std::to_string(TIME_STAMP_START + 1)) {
                        intervals[event.at("tid").get<std::string>()] = {
                            event.at("ts").get<float>(), event.at("dur").get<float>()};
                    }
                }
                ASSERT_EQ(intervals.size(), expectedTracks.size());
                for (const auto &track : expectedTracks) {
                    EXPECT_EQ(intervals.at(track), std::make_pair(2.0F, 1.0F));
                }
                EXPECT_EQ(trace.at("profilingType"), "op");
                EXPECT_EQ(trace.at("schemaVersion"), 1);
            }
        }
    }
    RemoveAll(root);
    CustomInputConfig::Instance().Reset();
    GlobalMockObject::verify();
}

TEST(AicoreTimelineBoundary, shared_pmu_windows_keep_existing_overall_baseline_and_time_option)
{
    for (const auto *soc : {"Ascend950DT_9571", "Ascend960DT_966B8"}) {
        for (const bool detail : {false, true}) {
            for (const bool validDuration : {false, true}) {
                std::unique_ptr<DataHandler> handler = MakeUnique<DataHandler>();
                auto info = MakeShared<OpBasicInfo>(handler);
                auto pmu = MakeShared<BasicPmu>(handler);
                info->soc_ = soc;
                info->opType_ = OpType::CUBE;
                info->duration_ = validDuration ? 5.0F : 0.0F;
                BlockProfBinData row{};
                row.blockType = OpType::CUBE;
                row.systemTime = {500, 1500};
                pmu->totalPmuData_[{0, "cube0"}] = row;
                AicoreTimelineParser parser(validDuration ? 1000 : UINT64_MAX, info, pmu);
                parser.aicpuFreq_ = 1000000;
                EXPECT_EQ(parser.GetMinCycle(), 500U);
                parser.ProcessAicoreBlockDur(detail);
                parser.AddAicoreDuration(parser.GetMinCycle());
                const auto events = parser.GetTimelineJson();
                size_t markers = 0;
                for (const auto &event : events) {
                    if (event.at("ph") != "X") { continue; }
                    if (event.at("name") == "AI_CORE") {
                        EXPECT_FLOAT_EQ(event.at("ts").get<float>(), 0.0F);
                        EXPECT_FLOAT_EQ(event.at("dur").get<float>(), validDuration ? 5.0F : 0.0F);
                    } else {
                        ++markers;
                        EXPECT_FLOAT_EQ(event.at("dur").get<float>(), detail ? 1.0F : 0.0F);
                    }
                }
                EXPECT_EQ(markers, detail ? 1U : 2U);
            }
        }
    }
}

TEST(AicoreTimelineBoundary, shared_missing_timestamps_fail_without_product_specific_admission)
{
    const std::string root = "test/ut/resources/shared_timeline_missing";
    RemoveAll(root);
    for (const auto *soc : {"Ascend950DT_9571", "Ascend960DT_966B8"}) {
        std::unique_ptr<DataHandler> handler = MakeUnique<DataHandler>();
        auto info = MakeShared<OpBasicInfo>(handler);
        auto pmu = MakeShared<BasicPmu>(handler);
        info->soc_ = soc;
        AicoreTimelineParser parser(1000, info, pmu);
        parser.outputPath_ = root;
        std::vector<MsprofAicTimeStampInfoUpdate> output;
        EXPECT_FALSE(parser.GetAicoreTimeStamps(output));
        ASSERT_TRUE(MkdirRecusively(root + "/dump"));
        const MsprofAicTimeStampInfo stamp{500, 0, TIME_STAMP_START + 1, 4};
        WriteBinaryFile(root + "/dump/aic_timestamp.bin", reinterpret_cast<const char *>(&stamp), sizeof(stamp));
        EXPECT_FALSE(parser.GetAicoreTimeStamps(output));
        EXPECT_TRUE(output.empty());
        RemoveAll(root);
    }
}

TEST(DataVisualize, mix_duration_columns_match_platform_core_count) {
    for (const auto *soc : {"Ascend960DT_966B8", "Ascend950DT_9591"}) {
        auto handler = Utility::MakeUnique<DataHandler>();
        OpBasicInfo info(handler);
        info.soc_ = soc;
        info.opType_ = "mix";
        const bool isA6 = StartsWith(soc, "Ascend960");
        info.blockDetailMap_ = {{0, isA6 ? std::vector<float>{10, 12} : std::vector<float>{10, 12, 13}}};
        info.OpBasicInfoToJson();
        const auto &detail = info.opBasicFileJson_["mix_block_detail"];
        const auto &header = detail["head_name"];
        EXPECT_EQ(header.size(), isA6 ? 3U : 4U);
        EXPECT_EQ(detail["row"][0]["value"].size(), header.size());
        EXPECT_EQ(detail["size"][1], header.size());
        EXPECT_EQ(header[1], "Cube0 Duration (μs)");
        EXPECT_EQ(header[2], "Vector0 Duration (μs)");
        if (!isA6) {
            EXPECT_EQ(header[3], "Vector1 Duration (μs)");
        }
    }
}

TEST(DataVisualize, a6_occupancy_reuses_core_aggregation_and_reports_single_vector) {
    for (const auto *soc : {"Ascend960DT_966B8", "Ascend950DT_9591"}) {
        auto handler = Utility::MakeUnique<DataHandler>();
        auto info = Utility::MakeShared<OpBasicInfo>(handler);
        info->soc_ = soc;
        auto basic = Utility::MakeShared<BasicPmu>(handler);
        for (const auto &opType : {Common::OpType::VECTOR, Common::OpType::CUBE}) {
            basic->MemMapDetails_.clear();
            for (uint8_t blockId = 0; blockId < 5; ++blockId) {
                MemMapDetail block{};
                block.opType = opType;
                block.blockType = std::string(opType) + "0";
                block.blockId = blockId;
                block.totalCycles = 30;
                block.eventMap = {{1058, blockId + 1U}, {1059, 0}, {1060, blockId + 1U}};
                basic->MemMapDetails_.push_back(block);
            }
            OccupancyA5 occupancy(info, basic);
            occupancy.blockIdCoreIdPairVec_ = {{0, 10}, {1, 10}, {2, 11}, {3, 11}, {4, 12}};
            const auto perCore = occupancy.GetOccupancyJson();
            ASSERT_EQ(perCore.size(), 3U);
            const uint64_t expectedCycles[] = {60, 60, 30};
            const uint64_t expectedRequests[] = {3, 7, 5};
            uint64_t totalCycles = 0;
            uint64_t totalRequests = 0;
            for (size_t index = 0; index < perCore.size(); ++index) {
                EXPECT_EQ(perCore[index]["core_id"], index * 2U);
                EXPECT_EQ(perCore[index]["core_detail"][0]["subcore_type"], opType);
                EXPECT_EQ(perCore[index]["core_detail"][0]["cycles"], std::to_string(expectedCycles[index]));
                EXPECT_EQ(
                    perCore[index]["core_detail"][0]["throughput"], std::to_string(expectedRequests[index] * 128U));
                EXPECT_EQ(occupancy.fusionPmuMapDetails_[index].eventMap.at(1058), expectedRequests[index]);
                totalCycles += occupancy.fusionPmuMapDetails_[index].totalCycles;
                totalRequests += occupancy.fusionPmuMapDetails_[index].eventMap.at(1058);
            }
            EXPECT_EQ(totalCycles, 150U);
            EXPECT_EQ(totalRequests, 15U);
        }
        OccupancyA5 occupancy(info, basic);
        occupancy.opType_ = Common::OpType::VECTOR;
        Common::PairVector<std::string, double> scores{{"3vector0", 0.95}};
        std::vector<std::string> advice;
        occupancy.AnalyzeOccupy(scores, OccupancyDataType::OCPY_CYCLES, advice);
        ASSERT_EQ(advice.size(), 1U);
        const bool isA6 = std::string(soc).find("Ascend960") == 0;
        EXPECT_NE(advice.front().find(isA6 ? "vector0 of core[3]" : "vector1 of core[1]"), std::string::npos);
    }
}

TEST(DataVisualize, occupancy_advice_preserves_three_digit_block_ids_and_rejects_partial_keys) {
    for (const auto *soc : {"Ascend960DT_966B8", "Ascend950DT_9591"}) {
        auto handler = Utility::MakeUnique<DataHandler>();
        auto info = Utility::MakeShared<OpBasicInfo>(handler);
        info->soc_ = soc;
        info->opType_ = Common::OpType::MIX;
        auto basic = Utility::MakeShared<BasicPmu>(handler);
        for (uint16_t blockId = 0; blockId <= 101; ++blockId) {
            MemMapDetail block{};
            block.opType = Common::OpType::MIX;
            block.blockId = static_cast<uint8_t>(blockId);
            block.cycMap = {
                {"Cube", blockId == 100 ? 300U : 30U}, {"Vector", blockId == 100 ? 300U : 30U}, {"Vector1", 30U}};
            basic->MemMapDetails_.push_back(block);
        }
        OccupancyA5 occupancy(info, basic);
        nlohmann::json result;
        ASSERT_TRUE(occupancy.GetOccupancyMap(result));
        ASSERT_EQ(result["op_detail"].size(), 102U);
        const auto advice = result["advice"].get<std::string>();
        EXPECT_NE(advice.find("vector0 of core[100]"), std::string::npos);
        EXPECT_NE(advice.find("cube0 of core[100]"), std::string::npos);
        EXPECT_EQ(advice.find("core[0]"), std::string::npos);
        Common::PairVector<std::string, double> scores{{"99vector0", 0.95}, {"100vector0", 0.95}, {"101vector0", 0.95},
            {"x100vector0", 0.95}, {"100vector0tail", 0.95}, {"65536vector0", 0.95}};
        std::vector<std::string> directAdvice;
        occupancy.AnalyzeOccupy(scores, OccupancyDataType::OCPY_CYCLES, directAdvice);
        ASSERT_EQ(directAdvice.size(), 1U);
        EXPECT_NE(directAdvice.front().find("vector0 of core[99,100,101]"), std::string::npos);
    }
}

TEST(DataVisualize, a6_occupancy_preserves_valid_metrics_and_a5_mix_layout) {
    auto handler = Utility::MakeUnique<DataHandler>();
    auto info = Utility::MakeShared<OpBasicInfo>(handler);
    auto basic = Utility::MakeShared<BasicPmu>(handler);
    for (const auto &soc : {"Ascend960DT_966B8", "Ascend950DT_9591"}) {
        info->soc_ = soc;
        OccupancyA5 occupancy(info, basic);
        std::map<uint64_t, uint64_t> events{{1058, 1}, {1059, 2}};
        for (uint64_t id = 1060; id <= 1071; ++id) {
            events[id] = 0;
        }
        events[1060] = events[1061] = 2;
        events[1284] = 4;
        events[1466] = 3;
        events[1467] = 2;
        events[1468] = 3;
        const auto metric = occupancy.GetSubBlockData(events, 100);
        EXPECT_EQ(metric.cycles, 100U);
        EXPECT_EQ(metric.throughput, 384U);
        EXPECT_FLOAT_EQ(metric.cacheHitRate, 50.0f);
        EXPECT_TRUE(metric.hasSimtMetrics);
        EXPECT_EQ(metric.simtMetrics.instrNum, 8U);
        EXPECT_EQ(metric.simtMetrics.cycles, 4U);
        MemMapDetail block{};
        block.opType = Common::OpType::MIX;
        block.eventMap = block.eventMapVec0 = block.eventMapVec1 = events;
        block.cycMap = {{"Cube", 100}, {"Vector", 60}, {"Vector1", 999}};
        const auto rows = occupancy.GetOccupancyBlockJson(block);
        const bool isA6 = std::string(soc).find("Ascend960") == 0;
        ASSERT_EQ(rows.size(), isA6 ? 2U : 3U);
        EXPECT_EQ(occupancy.metricsMap_.count("0vector1"), isA6 ? 0U : 1U);
        EXPECT_EQ(info->GetVecSubBlockNum(), isA6 ? 1U : 2U);
        EXPECT_EQ(rows[1]["cycles"], "60");
        EXPECT_EQ(rows[1]["throughput"], "384");
        EXPECT_EQ(rows[1]["simt_vf_instructions"]["instructions"], 8U);
        EXPECT_EQ(rows[1]["simt_vf_instructions"]["instruction_per_cycle"], 2.0);
        if (!isA6) {
            EXPECT_EQ(rows[2]["subcore_id"], "1");
        }
    }
}
