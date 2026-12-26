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

#ifndef __MSOPPROF_COMMON_DEFS_H__
#define __MSOPPROF_COMMON_DEFS_H__

#include <cstdint>
#include <linux/limits.h>
#include <map>
#include <vector>
#include <string>
#include <set>
#include <algorithm>
#include "core/PlatformConfig.h"
#include "include/opprof/CamodelLogProtocol.h"
#include "ustring.h"

namespace Common {

constexpr int RADIX = 8;
// MetricEventsMapType:{{metric name, pmu events vector}} eg:{{"memory", {4, 5, 6}}}
using MetricEventsMapType = std::map<std::string, std::vector<uint16_t>>;

/// 算子 profiling 数据获取模式
enum class OpProfileMode : uint32_t {
    ON_BOARD = 0,
    SIMULATOR
};

struct Enc128 {
    uint64_t low64;
    uint64_t high64;
    bool operator==(const Enc128 &v) const
    {
        return low64 == v.low64 && high64 == v.high64;
    }
    Enc128 operator&(const Enc128 &v) const
    {
        return Enc128{ low64 & v.low64, high64 & v.high64 };
    }
};

struct Enc128Hash {
    size_t operator()(const Enc128 &v) const
    {
        constexpr uint64_t prime = 0x9e3779b97f4a7c15; // 一个大的质数，用于减少哈希冲突的概率
        return std::hash<uint64_t>{}(v.low64) * prime + std::hash<uint64_t>{}(v.high64);
    }
};

/// profiling 数据采集类型
/// RESOURCE_CONFLICT_RATIO 也用于仿真关闭SET/WAIT_FLAG指令
enum class ProfMetrics : uint32_t {
    PIPE_UTILIZATION = 0,
    ARITHMETIC_UTILIZATION,
    L2_CACHE,
    MEMORY,
    RESOURCE_CONFLICT_RATIO,
    MEMORY_L0,
    MEMORY_UB,
    OCCUPANCY,
    ROOFLINE,
    COUNT
};

/// 运行芯片平台类型
enum class ChipType : uint32_t {
    ASCEND310 = 0,
    ASCEND910A,
    ASCEND610,
    ASCEND615,
    ASCEND310P,
    ASCEND910B,
    ASCEND310B = 7,
    ASCEND950 = 15,
    ASCEND960 = 16,
    END_TYPE
};

const std::map<ChipType, ChipProductType> CHIP_ARCHITECTURE_TO_PRODUCT_SERIES{
    {ChipType::ASCEND310,   ChipProductType::ASCEND310_SERIES},
    {ChipType::ASCEND910A,  ChipProductType::ASCEND910A_SERIES},
    {ChipType::ASCEND610,   ChipProductType::ASCEND610_SERIES},
    {ChipType::ASCEND615,   ChipProductType::ASCEND615_SERIES},
    {ChipType::ASCEND310P,  ChipProductType::ASCEND310P_SERIES},
    {ChipType::ASCEND910B,  ChipProductType::ASCEND910B_SERIES},
    {ChipType::ASCEND310B,   ChipProductType::ASCEND310B_SERIES},
    {ChipType::ASCEND950, ChipProductType::ASCEND950_SERIES},
    {ChipType::ASCEND960, ChipProductType::ASCEND960_SERIES}
};

/// 时间类型
enum class TimeType : uint16_t {
    START = 0,
    END,
    OTHERS
};

/// 上板 profiling 输出的.bin文件名前缀
constexpr char const *MSPROF_DUMPFILE_PREFIX = "DeviceProf";
/// 上板 profiling 空指标值
constexpr char const *EMPTY_METRIC_VALUE = "NA";
constexpr uint64_t EMPTY_PMU_VALUE = UINT64_MAX;
constexpr char const *AICORE_KERNEL_NAME = "aicore_binary.o";
constexpr char const *CHECK_DUMP_FILE = "^\\S*\\.dump(\\.[0-9]{1})?$";  // 匹配dump文件 例如 .dump.0 .dump.1
constexpr char const *TMP_DUMP = "tmp_dump";
constexpr char const *DUMP = "dump";
constexpr char const *TLV_DATA = "lrm.bin";
/// 上板动态插桩输出件
constexpr char const *MEMORY_CHART_BIN = "MemoryChart.bin";

/// profiling aic-metric输入参数
struct MsprofMetrics {
    static constexpr char const *PIPE_UTILIZATION = "pipeutilization";
    static constexpr char const *ARITHMETIC_UTILIZATION = "arithmeticutilization";
    static constexpr char const *L2_CACHE = "l2cache";
    static constexpr char const *MEMORY = "memory";
    static constexpr char const *MEMORY_L0 = "memoryl0";
    static constexpr char const *MEMORY_UB = "memoryub";
    static constexpr char const *RESOURCE_CONFLICT_RATIO = "resourceconflictratio";
    static constexpr char const *DEFAULT = "default";
    static constexpr char const *KERNEL_SCALE = "kernelscale";
    static constexpr char const *OCCUPANCY = "occupancy";
    static constexpr char const *TIMELINE_DETAIL = "timelinedetail";
    static constexpr char const *ROOFLINE = "roofline";
    static constexpr char const *PIPE_TIMELINE = "pipetimeline";
    static constexpr char const *INSTR_TIMELINE = "instrtimeline";
    static constexpr char const *PCSAMPLING = "pcsampling";
    static constexpr char const *BASIC_INFO = "basicinfo";
    static constexpr char const *SOURCE = "source";
    static constexpr char const *MEMORYDETAIL = "memorydetail";
    static constexpr char const *PMSAMPLING = "pmsampling";
    static constexpr char const *OVERHEAD = "overhead";
};

const std::map<const char*, const char*> METRICS_CSV_MAP {
    {MsprofMetrics::PIPE_UTILIZATION,           "PipeUtilization"},
    {MsprofMetrics::ARITHMETIC_UTILIZATION,     "ArithmeticUtilization"},
    {MsprofMetrics::L2_CACHE,                   "L2Cache"},
    {MsprofMetrics::MEMORY,                     "Memory"},
    {MsprofMetrics::MEMORY_L0,                  "MemoryL0"},
    {MsprofMetrics::MEMORY_UB,                  "MemoryUB"},
    {MsprofMetrics::RESOURCE_CONFLICT_RATIO,    "ResourceConflictRatio"},
};

struct Path {
    static constexpr char const *MSPROF_PATH_FROM_CANN = "/bin/msprof";
    static constexpr char const *MSOPPROF_INJECTION_LIB_PATH_FROM_MSOPPROF = "lib64/libmsopprof_injection.so";
    static constexpr char const *KERNEL_LAUNCHER_PATH_FROM_MSOPPROF = "bin/kernel-launcher";
    static constexpr char const *SIMULATOR_PATH_FROM_CANN = "/tools/simulator";
    static constexpr char const *MSOPPROF_DIR_PREFIX = "/OPPROF";
};

struct OpRunnerMode {
    static constexpr char const *EXECUTE_BINARY = "ExecBinary";
    static constexpr char const *RUN_KERNEL = "RunKernel";
};

struct OpType {
    static constexpr char const *VECTOR = "vector";
    static constexpr char const *CUBE = "cube";
    static constexpr char const *MIX = "mix";
    // default op type for 310P
    static constexpr char const *AI_CORE = "AiCore";
};

struct DfxPipe {
    static constexpr char const *CUBE = "CUBE";
    static constexpr char const *FIXP = "FIXP";
    static constexpr char const *VECTOR = "VECTOR";
    static constexpr char const *MTE1 = "MTE1";
    static constexpr char const *MTE2 = "MTE2";
    static constexpr char const *MTE3 = "MTE3";
    static bool IsValidDfxPipe(const std::string &pipe) {
        const std::vector<const char *> validPipes = {CUBE, FIXP, VECTOR, MTE1, MTE2, MTE3};
        std::string str = Utility::ToUpper(pipe);
        return std::any_of(validPipes.begin(), validPipes.end(), [&](const char *p) { return str == p; });
    }
};

const MetricEventsMapType AIC_EVENTS_FOR_910B = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {9, 10, 12, 13, 84, 85, 87, 770, 771,
                                                                    1792, 1793, 1794, 1795, 1796, 1797, 1798, 1799,
                                                                    1780, 1781, 1782, 1783, 1784, 1785, 1786, 1787,
                                                                    107,  108,  109,  110,  112,  113, 114}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {3, 10, 73, 74, 1032, 1033}},
    {std::string(Common::MsprofMetrics::L2_CACHE),                {1280, 1282, 1283, 1284, 1286, 1287, 1288, 1290, 1291}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {4, 5, 6, 12, 13, 19, 49, 50, 518, 524, 526,
                                                                   770, 1292, 1293, 1294}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {88, 90, 91, 92}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {27, 28, 33, 34, 40, 42}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {}},
    {std::string(Common::MsprofMetrics::OCCUPANCY),               {1280, 1282, 1283, 1284, 1286, 1287,
                                                                   1288, 1290, 1291, 1292, 1293, 1294}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {19, 28, 33, 34, 49, 50, 73, 74, 518, 524,
                                                                   1280, 1282, 1284, 1286, 1288, 1290, 1292, 1293, 1294}}
};

const MetricEventsMapType AIV_EVENTS_FOR_910B = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {8, 9, 12, 13, 84, 85, 87, 770, 771,
                                                                    1792, 1793, 1794, 1795, 1796, 1797, 1798, 1799,
                                                                    1780, 1781, 1782, 1783, 1784, 1785, 1786, 1787,
                                                                    106,  108,  109,  111,  112,  113, 114}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {1, 8, 75, 76, 77, 78, 79, 174, 184, 185, 186}},
    {std::string(Common::MsprofMetrics::L2_CACHE),                {1280, 1282, 1283, 1284, 1286, 1287, 1288, 1290, 1291}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {4, 5, 6, 12, 13, 61, 62, 526, 1292, 1293, 1294}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {89, 90, 91, 92, 100, 101, 102, 103}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {55, 56, 67, 68}},
    {std::string(Common::MsprofMetrics::OCCUPANCY),               {1280, 1282, 1283, 1284, 1286, 1287,
                                                                   1288, 1290, 1291, 1292, 1293, 1294}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {61, 62, 67, 68, 75, 76, 77, 78, 79, 174, 186,
                                                                   1280, 1282, 1284, 1286, 1288, 1290, 1292, 1293, 1294}}
};

// Eight pmu numbers for each group, add zeros to the end if not enough, put interdependent numbers together.
const std::vector<uint16_t> REPLAY_AIC_EVENTS_FOR_910B = {
    1032, 1033, 1280, 1282, 1283, 1292, 0,    0,
    1284, 1286, 1287, 1288, 1290, 1291, 1293, 1294,
    19,   49,   50,   518,  524,  0,    0,    0,
    3,    4,    5,    6,    526,  0,    0,    0,
    27,   28,   33,   34,   40,   42,   84,   85,
    1792, 1793, 1794, 1795, 1796, 1797, 1798, 1799,
    1780, 1781, 1782, 1783, 1784, 1785, 1786, 1787,
    106,  107,  108,  109,  110,  111,  112,  113,
    13,   73,   74,   87,   92,   114,    0,    0,
    9,    10,   12,   88,   90,   91,   770,  771,
};

const std::vector<uint16_t> REPLAY_AIV_EVENTS_FOR_910B = {
    55,   56,   1280, 1282, 1283, 1292, 0,    0,
    1284, 1286, 1287, 1288, 1290, 1291, 1293, 1294,
    61,   62,   67,   68,   0,    0,    0,   0,
    1,    75,   76,   77,   78,   79,   174,  186,
    5,    6,    100,  101,  102,  103,  184,  185,
    1792, 1793, 1794, 1795, 1796, 1797, 1798, 1799,
    1780, 1781, 1782, 1783, 1784, 1785, 1786, 1787,
    106,  107,  108,  109,  110,  111,  112,  113,
    4,    84,   85,   526,  13,   87,   92,   114,
    8,    9,    12,   770,  771,  89,   90,   91,
};

const std::vector<uint16_t> REPLAY_AIC_EVENTS_FOR_310P = {
    3,    73,   74,   75,   76,   77,   78,   79,
    174,  184,  185,  186,  4,    5,    6,    18,
    19,   44,   49,   50,   61,   62,   27,   28,
    33,   34,   39,   40,   41,   42,   55,   56,
    67,   68,   1,    84,   85,   87,   100,  101,
    102,  103,  9,    13,   92,   0,    0,    0,
    8,    10,   11,   12,   88,   89,   90,   91,
};

const MetricEventsMapType AIC_EVENTS_FOR_310P = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {1, 8, 9, 10, 11, 12, 13, 84, 85, 87}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {3, 8, 10, 73, 74, 75, 76, 77, 78, 79, 174, 184,
                                                                   185, 186}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {4, 5, 6, 11, 12, 13, 18, 19, 44, 49, 50, 61, 62}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {88, 89, 90, 91, 92, 100, 101, 102, 103}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {27, 28, 33, 34, 39, 40, 41, 42}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {55, 56, 61, 62, 67, 68}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {28, 33, 34, 44, 49, 50, 61, 62, 67, 68, 73, 74,
                                                                   75, 76, 77, 78, 79, 174, 186}}
};

const MetricEventsMapType AIC_EVENTS_FOR_A5 = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {0, 1, 10, 36, 52, 53, 514, 515, 810, 1794, 1812, 1813}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {768, 789, 790, 808, 809, 810}},
    {std::string(Common::MsprofMetrics::L2_CACHE),                {1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {512, 513, 514, 515, 1058, 1059,
                                                                   1792, 1794, 1799, 1801, 1804, 1806, 1815}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {11, 13, 14, 15}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {772, 774, 776, 778, 1795, 1797}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {}},
    {std::string(Common::MsprofMetrics::OCCUPANCY),               {1058, 1059, 1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {1058, 1059, 1795, 1797, 1799, 1801, 1804, 1806, 1815,
                                                                   1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}}
};

const MetricEventsMapType AIV_EVENTS_FOR_A5 = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {0, 1, 10, 52, 53, 514, 515, 1281, 1282, 1284,
                                                                   1320, 1466, 1467, 1468}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {1281, 1282, 1283, 1284}},
    {std::string(Common::MsprofMetrics::L2_CACHE),                {1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {512, 513, 514, 515, 516, 518, 1058, 1059,
                                                                   1395, 1396, 1397, 1398, 1400, 1404, 1407, 1408}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {12, 14, 15, 1344, 1366, 1376, 1377, 1378, 1379}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {1058, 1059, 1393, 1394, 1397, 1398, 1407, 1408}},
    {std::string(Common::MsprofMetrics::OCCUPANCY),               {1058, 1059, 1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071, 1466, 1467, 1468}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {1058, 1059, 1397, 1398, 1407, 1408,
                                                                   1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}}
};

const MetricEventsMapType AIC_EVENTS_FOR_A6 = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {0, 1, 10, 36, 52, 53, 514, 515, 810, 1794, 1812, 1813,
                                                                   1799, 1058, 1801, 1806, 1804, 1815, 1059}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {768, 789, 790, 808, 809, 810}},
    {std::string(Common::MsprofMetrics::L2_CACHE),                {1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {512, 513, 514, 515, 1058, 1059,
                                                                   1792, 1794, 1799, 1801, 1804, 1806, 1815}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {11, 13, 14, 15}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {772, 774, 776, 778, 1795, 1797}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {1058, 1059, 1795, 1797, 1799, 1801, 1804, 1806, 1815,
                                                                   1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
};

const MetricEventsMapType AIV_EVENTS_FOR_A6 = {
    {std::string(Common::MsprofMetrics::PIPE_UTILIZATION),        {0, 1, 10, 52, 53, 514, 515, 1281, 1058, 1407, 1408, 1282, 1284, 1320, 1466, 1467, 1468}},
    {std::string(Common::MsprofMetrics::ARITHMETIC_UTILIZATION),  {1281, 1282, 1283, 1284}},
    {std::string(Common::MsprofMetrics::L2_CACHE),                {1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
    {std::string(Common::MsprofMetrics::MEMORY),                  {512, 513, 514, 515, 516, 518, 1058, 1059, 1395, 1396, 1397, 1398, 1400, 1404, 1407, 1408}},
    {std::string(Common::MsprofMetrics::RESOURCE_CONFLICT_RATIO), {12, 14, 15, 1344, 1366, 1376, 1377, 1378, 1379}},
    {std::string(Common::MsprofMetrics::MEMORY_L0),               {}},
    {std::string(Common::MsprofMetrics::MEMORY_UB),               {1058, 1059, 1393, 1394, 1397, 1398, 1407, 1408}},
    {std::string(Common::MsprofMetrics::ROOFLINE),                {1058, 1059, 1397, 1398, 1407, 1408,
                                                                   1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069, 1070, 1071}},
};

// Ten pmu numbers for each group, put interdependent numbers together, must contain at least one 0 for pmu=0 is valid.
const std::vector<uint16_t> REPLAY_AIC_EVENTS_FOR_A6 = {
    1060, 1061, 1062, 1063, 1064, 1065, 768,  789,  790,  0,
    1066, 1067, 1068, 1069, 1070, 1071, 512,  513,  1792, 1813,
    52,   53,   772,  774,  776,  778,  1058, 1059, 0,    0,
    1795, 1797, 1799, 1801, 1804, 1806, 1815, 0,    0,    0,
    10,   11,   13,   14,   15,   36,   0,    0,    0,    0,
    1,    514,  515,  808,  809,  810,  1794, 1812, 0,    0
};

const std::vector<uint16_t> REPLAY_AIV_EVENTS_FOR_A6 = {
    1060, 1061, 1062, 1063, 1064, 1065, 512,  513,  0,    0,
    1066, 1067, 1068, 1069, 1070, 1071, 52,   53,   0,    0,
    516,  518,  1344, 1366, 1376, 1377, 1378, 1379, 1393, 1394,
    1395, 1396, 1397, 1398, 1400, 1404, 1407, 1408, 1058, 1059,
    1,    10,    12,   14,   15,   0,    0,    0,    0,    0,
    514,  515,  1281, 1282, 1283, 1284, 1320, 1466, 1467, 1468,
};

const std::vector<uint16_t> REPLAY_AIC_EVENTS_FOR_A5 = {
    1060, 1061, 1062, 1063, 1064, 1065, 768,  789,  790,  0,
    1066, 1067, 1068, 1069, 1070, 1071, 512,  513,  1792, 1813,
    52,   53,   772,  774,  776,  778,  1058, 1059, 0,    0,
    1795, 1797, 1799, 1801, 1804, 1806, 1815, 0,    0,    0,
    10,   11,   13,   14,   15,   36,   0,    0,    0,    0,
    1,    514,  515,  808,  809,  810,  1794, 1812, 0,    0
};

const std::vector<uint16_t> REPLAY_AIV_EVENTS_FOR_A5 = {
    1060, 1061, 1062, 1063, 1064, 1065, 512,  513,  0,    0,
    1066, 1067, 1068, 1069, 1070, 1071, 52,   53,   0,    0,
    516,  518,  1344, 1366, 1376, 1377, 1378, 1379, 1393, 1394,
    1395, 1396, 1397, 1398, 1400, 1404, 1407, 1408, 1058, 1059,
    1,    10,    12,   14,   15,   0,    0,    0,    0,    0,
    514,  515,  1281, 1282, 1283, 1284, 1320, 1466, 1467, 1468,
};

const std::vector<std::string> MAGICS = {"RT_DEV_BINARY_MAGIC_ELF_AIVEC", "RT_DEV_BINARY_MAGIC_ELF_AICUBE",
                                         "RT_DEV_BINARY_MAGIC_ELF"};
const std::vector<uint16_t> L2_CACHE_EVENTS_FOR_310P = {106, 120, 121};
const std::vector<uint16_t> L2_CACHE_EVENTS_FOR_A2_A3 = {0xFB, 0xFc, 0xF6, 0xFD, 0x9C, 0x9D, 0x4F, 0x07};
constexpr uint32_t MAX_KERNEL_NAME_LENGTH = 1024;
constexpr uint32_t MAX_MSTX_INCLUDE_NAME_LENGTH = 1024;
constexpr uint32_t MAX_INPUT_STR_LENGTH = 200;

// DumpMessageType order can not be change!!!
enum class DumpMessageType : uint8_t {
    BIN_PATH = 0,
    BLOCK_DIM,
    DEVICE_ID,
    FFTS,
    INPUT_PATH,
    INPUT_SIZE,
    KERNEL_NAME,
    MAGIC,
    TILING_DATA,
    TILING_KEY,
    END
};
constexpr char const *PC_START_PATH = "pc_start_addr.txt";
constexpr char const *BIN_PATH = "bin_path";
constexpr char const *BLOCK_DIM = "block_dim";
constexpr char const *DEVICE_ID = "device_id";
constexpr char const *FFTS = "ffts";
constexpr char const *INPUT_PATH = "input_path";
constexpr char const *INPUT_SIZE = "input_size";
constexpr char const *KERNEL_NAME = "kernel_name";
constexpr char const *MAGIC = "magic";
constexpr char const *TILING_DATA = "tiling_data_path";
constexpr char const *TILING_KEY = "tiling_key";
constexpr char const *L1_TO_GM = "L1_TO_GM";
constexpr char const *L0C_TO_L1 = "L0C_TO_L1";
constexpr char const *L0C_TO_GM = "L0C_TO_GM";
constexpr char const *GM_TO_UB = "GM_TO_UB";
constexpr char const *UB_TO_GM = "UB_TO_GM";
constexpr char const *GM_TO_L0A = "GM_TO_L0A";
constexpr char const *GM_TO_L0B = "GM_TO_L0B";
constexpr char const *L1_TO_L0A = "L1_TO_L0A";
constexpr char const *L1_TO_L0B = "L1_TO_L0B";
constexpr char const *SU_PIPE = "SCALAR";
constexpr char const *FC_PIPE = "FLOWCTRL";
constexpr char const *MTE_PIPE = "MTE";
constexpr char const *SIMD_PIPE = "SIMD";
constexpr char const *FIXP_PIPE = "FIXP";
constexpr char const *CUBE_PIPE = "CUBE";
constexpr char const *VEC_PIPE = "VECTOR";
constexpr char const *GM_TO_L1 = "GM_TO_L1";
constexpr char const *GM_TO_L0A_DATA = "GM_TO_L0A_DATA";
constexpr char const *GM_TO_L0B_DATA = "GM_TO_L0B_DATA";
constexpr char const *GM_TO_L1_DATA = "GM_TO_L1_DATA";
constexpr char const * MIX_AIC_TAIL = "_mix_aic";
constexpr char const * MIX_AIV_TAIL = "_mix_aiv";
constexpr char const * L1_TO_UB = "L1_TO_UB";
constexpr char const * UB_TO_L1 = "UB_TO_L1";
constexpr char const * UB_TO_VEC = "UB_TO_VEC";
constexpr char const * VEC_TO_UB = "VEC_TO_UB";
constexpr char const * GM_TO_DCACHE = "GM_TO_DCACHE";
constexpr char const * DCACHE_TO_GM = "DCACHE_TO_GM";
constexpr char const * DCACHE_TO_VEC = "DCACHE_TO_VEC";
constexpr char const * VEC_TO_DCACHE = "VEC_TO_DCACHE";
constexpr char const * DCACHE_TO_VEC_DATA = "DCACHE_TO_VEC_DATA";
constexpr char const * VEC_TO_DCACHE_DATA = "VEC_TO_DCACHE_DATA";
constexpr char const * L1_TO_UB_DATA = "L1_TO_UB_DATA";
constexpr char const * UB_TO_L1_DATA = "UB_TO_L1_DATA";
constexpr char const * UB_TO_GM_DATA = "UB_TO_GM_DATA";
constexpr char const * UB_TO_VEC_DATA = "UB_TO_VEC_DATA";
constexpr char const * VEC_TO_UB_DATA = "VEC_TO_UB_DATA";
constexpr char const * GM_TO_DCACHE_DATA = "GM_TO_DCACHE_DATA";
constexpr char const * DCACHE_TO_GM_DATA = "DCACHE_TO_GM_DATA";
constexpr char const * GM_TO_UB_DATA = "GM_TO_UB_DATA";

const std::map<DumpMessageType, std::string> DUMP_MESSAGE_TYPE_ENUM_TO_STRING {
    {DumpMessageType::BIN_PATH, BIN_PATH},
    {DumpMessageType::BLOCK_DIM, BLOCK_DIM},
    {DumpMessageType::DEVICE_ID, DEVICE_ID},
    {DumpMessageType::FFTS, FFTS},
    {DumpMessageType::INPUT_PATH, INPUT_PATH},
    {DumpMessageType::INPUT_SIZE, INPUT_SIZE},
    {DumpMessageType::KERNEL_NAME, KERNEL_NAME},
    {DumpMessageType::MAGIC, MAGIC},
    {DumpMessageType::TILING_DATA, TILING_DATA},
    {DumpMessageType::TILING_KEY, TILING_KEY},
};

// Manufacturers and the corresponding GM types.
enum class GmType {
    SK = 86,
    SS = 87,
    CJ = 88,
    DEFAULT = 0
};

const std::map<unsigned short, GmType> GM_PRODUCT {
    {86, GmType::SK},
    {87, GmType::SS},
    {88, GmType::CJ},
    {0, GmType::DEFAULT},
};

// --kernel-id 的单条筛选规则，对应 "[deviceId]:[streamId]:[kernelPattern]:[matchOrdinal]"。
struct KernelIdSelector {
    KernelIdSelector() = default;
    KernelIdSelector(
        uint32_t devId, uint32_t strmId, std::string name, uint64_t ord = 0, bool hasDev = true, bool hasStrm = true)
        : deviceId(devId), streamId(strmId), kernelName(std::move(name)), ordinal(ord), hasDeviceId(hasDev),
          hasStreamId(hasStrm) {}

    bool Matches(uint32_t devId, uint32_t strmId, const std::string &name) const {
        return (!hasDeviceId || deviceId == devId) && (!hasStreamId || streamId == strmId) &&
            (kernelName.empty() || Utility::StringMatch(name, kernelName));
    }

    std::string Format() const {
        return (hasDeviceId ? std::to_string(deviceId) : "") + ":" + (hasStreamId ? std::to_string(streamId) : "") +
            ":" + kernelName + ":" + (ordinal != 0 ? std::to_string(ordinal) : "");
    }

    uint32_t deviceId{0};
    uint32_t streamId{0};
    std::string kernelName;
    uint64_t ordinal{0}; // 0 表示不限次序；>= 1 表示仅采集第 N 次命中。
    bool hasDeviceId{false};
    bool hasStreamId{false};
};

struct ProfConfig {
    ProfConfig(std::string outputPath, std::string kernelName, uint16_t profMaxTimes, uint16_t profSkipTimes)
        :   outputPath_(std::move(outputPath)), kernelName_(std::move(kernelName)),
        profMaxTimes_(profMaxTimes), profSkipTimes_(profSkipTimes) {}
    ProfConfig() = default;
    std::string outputPath_;
    std::string kernelName_;
    uint16_t profMaxTimes_ {1};
    uint16_t profSkipTimes_{0};
    std::vector<KernelIdSelector> kernelIdSelectors_;
};

template<class TKey, class TValue>
using PairVector = std::vector<std::pair<TKey, TValue>>;

template<class T>
using RefOf = std::reference_wrapper<T>;
} // namespace Common

#endif  // __MSOPPROF_COMMON_DEFS_H__
