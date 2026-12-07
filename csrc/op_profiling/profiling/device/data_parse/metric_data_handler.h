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

#ifndef __MSOPPROF_PROFILING_METRIC_DATA_HANDLER_H__
#define __MSOPPROF_PROFILING_METRIC_DATA_HANDLER_H__
#include <map>
#include <vector>

#include "common/prof_args.h"
#include "profiling/device/data_visualize/data_visualize_const.h"
#include "data_bean.h"
#include "metric_csv_header.h"
#include "pmu_formulator.h"
#include "common/dbi_defs.h"
#include "l2cache/l2cache.h"
#include "profiling/op_prof_task.h"
#include "common/dbi_defs.h"

namespace Profiling {
struct ParserConfig {
    std::string rawKernelName;
    std::string outputPath;
    std::set<std::string> aicCalMetricItems;
    std::set<std::string> aivCalMetricItems;
    bool kernelScale;
};

using BlockIDPairType = std::pair<uint16_t, std::string>;
struct BlockProfBinData {
    PmuEventValueMapType pmuEventValueMap;
    uint64_t totalCycles;
    std::string blockType;
    std::pair<uint64_t, uint64_t> systemTime; // last replay start/end systemTime
};
using BlockPmuMapType = std::map<BlockIDPairType, BlockProfBinData>;

struct ProfBinInfo {
    std::vector<uint16_t> aicEvents;
    std::vector<uint16_t> aivEvents;
    std::set<std::string> relatedMetrics;
    inline std::string GetAllRelatedMetrics() const
    {
        return Utility::Join(relatedMetrics.begin(), relatedMetrics.end(), ",");
    }
};

struct DefaultDeviceInfo {
    int64_t aicoreFreq;
    int64_t taskSchedulerFreq;
    int64_t aiCoreNum;
};

// The task scheduler frequency needs to be obtained from the driver and updated after physical goods are available.
constexpr DefaultDeviceInfo DefaultDeviceInfoForA5{1650, 1000000, 32};
constexpr DefaultDeviceInfo DefaultDeviceInfoForA6{1800, 1000000, 54};

struct FileNameCompare {
    static int extractNumberFromFileName(const std::string &fileName)
    {
        // file格式为DeviceProfX.bin，10记录的是数字X的起始位置
        size_t numStart = 10;
        int num = 0;
        for (size_t i = numStart; i < fileName.size(); i++) {
            if (isdigit(fileName[i])) {
                num = num * 10 + (fileName[i] - '0');
            } else {
                break;
            }
        }
        return num;
    }
    bool operator()(const std::string &a, const std::string &b) const
    {
        if (a.length() < 10 || b.length() < 10) {
            return a < b;
        }
        int numA = extractNumberFromFileName(a);
        int numB = extractNumberFromFileName(b);
        if (numA != numB) {
            return numA < numB;
        }
        return a < b;
    }
};

class DataHandler {
public:
    virtual ~DataHandler() = default;
    bool ParseDeviceData(ParserConfig &config, const std::map<std::string, ProfBinInfo, FileNameCompare> &profBinMap,
        const Common::ProfMetricsAbilityConfig &metrics, const std::string &timeStamp);
    void MergeTotalPmuData(SplitBlockPmuData &blockData);
    virtual void ParseProfBin(const std::vector<char> &binData, const size_t &fileSize, const ProfBinInfo &binInfo) {}
    virtual void ParseDurationBin(const std::string &outputPath, const std::vector<char> &binData,
                                  const size_t &fileSize, uint64_t &startTime, uint64_t &endTime) {}
    virtual void ReadAndParseL2CacheBin(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics) {}
    virtual void AddIndexToCsv(const Common::ProfMetricsAbilityConfig &metrics, ParserConfig &config) {};
    std::vector<Common::MemRecord> ParseMemoryChartBin(const std::string &memoryChartBin) const;
    bool ParseL2CacheBin(const std::string &filePath, const std::vector<uint16_t> &pmuVec, SplitBlockPmuData &blockData) const;
    virtual std::string GetOpType() // 在主函数里起到Set的作用
    {
        std::string str;
        return str;
    }
    std::map<uint64_t, uint64_t> GetVisualizeEventMap(const std::string &blockType, const PmuEventValueMapType &originEventMap);

    std::map<std::string, std::vector<std::string>> metricHeader = {};
    FormulaMap formula_;
    std::map<std::string, CalInfo> formula = {};
    std::vector<std::string> opBasicHeader = {};
    // 最后一次重放采集的BlockId与对应物理CoreId，因为每次重放的物理coreId不相同，BlockId相同，所以只记录最后一次重放的coreId数据
    std::vector<std::pair<uint16_t, uint16_t>> blockIdCoreIdPairVec_;

    std::map<uint16_t, std::vector<float>> GetBlockDetailMap() const { return blockDetailMap_; }
    std::vector<Visualize::ComputeLoadBlockDetail> GetComputeLoadBlockDetailVec() const { return computeLoadBlockDetailVec_; }
    std::vector<Visualize::MemMapDetail> GetMemMapDetail() const { return memMapDetail_; }
    std::vector<std::pair<uint16_t, uint16_t>> GetBlockIdCoreIdPairVec() const { return blockIdCoreIdPairVec_; }
    Visualize::AcsqTimeMapType GetAcsqTimeMap() const { return acsqTimeMap_; }
    inline uint64_t GetMinMc2TimeCyc() const { return minMc2TimeCyc_; }
    inline uint64_t GetMinLcclTimeCyc() const { return minLcclTimeCyc_; }
    inline uint64_t GetMinTimeCyc() const { return minTimeCyc_; }
    BlockPmuMapType GetTotalPmuData() const { return totalPmuData_; }
    const std::shared_ptr<L2Cache> &GetL2CacheObj() const { return l2Cache_; }

    inline std::string GetOpName() const { return opName_; }
    inline std::string GetSoc() const { return soc_; }
    inline std::string GetBlockDim() const { return basicBlockDim_; }
    inline std::string GetMixBlockDim() const { return mixBlockDim_; }
    inline std::string GetDeviceId() const { return deviceId_; }
    inline std::string GetPid() const { return pid_; }
    inline std::string GetCurFreq() const { return basicCurFreq_; }
    inline std::string GetRatedFreq() const { return ratedFreq_; }
    inline bool GetMC2Flag() const { return isMC2_; }
    inline bool GetLcclFlag() const { return isLccl_; }
    inline float GetDuration() const { return duration_; }
    const std::map<std::string, std::string> &GetOpInfo() const { return opInfoMap_; }
    uint64_t GetStartTime() const { return startTime_; }
    inline void SetOpName(const std::string& name) { opName_ = name; }
    inline void SetSoc(const std::string& soc) { soc_ = soc; }
    inline void ClearOpType() { opType_ = ' '; }
    inline void SetBlockDim(const std::string& blockDim) { basicBlockDim_ = blockDim; }
    inline void SetMixBlockDim(const std::string& mixBlockDim) { mixBlockDim_ = mixBlockDim; }
    inline void SetDeviceId(const std::string& deviceId) { deviceId_ = deviceId; }
    inline void SetPid(const std::string& pid) { pid_ = pid; }
    inline void SetCurFreq(const std::string& curFreq) { basicCurFreq_ = curFreq; }
    inline void SetRatedFreq(const std::string& ratedFreq) { ratedFreq_ = ratedFreq; }
    inline void SetDuration(float duration) { duration_ = duration; }
    inline std::map<uint64_t, std::map<std::string, uint64_t>> GetDbiMap() { return dbiMap_; }
    inline int64_t GetL2CacheEvict() const { return l2CacheEvict_; }
    inline bool GetHasSimt() const { return hasSimt_; }

    // 样本的运行时流号由注入侧写入 op_basic_info.txt 的 "Stream Id="，用于过滤同卡背景流的 PMU/STARS 记录。
    // A5/V6 硬件 PMU/ACSQ 记录无 streamId 字段（解码为 INVALID_STREAM_ID），不按流号丢弃。
    bool IsFilteredByStream(uint16_t streamId) const {
        if (targetStreamId_ < 0 || streamId == INVALID_STREAM_ID) {
            return false;
        }
        return streamId != static_cast<uint16_t>(targetStreamId_);
    }
    // 采集侧通过 MsprofCompactInfo(level=5000, type=804) 落盘的 "Stream Expand="，未写时默认 false（与 msprof 一致）。
    bool IsStreamExpand() const { return isStreamExpand_; }
    // 整个 bin 的记录全部被流号过滤掉时，指标会静默为空，必须告警出运行时流号以便定位口径不一致。
    void WarnIfAllFilteredByStream(std::size_t dropped, std::size_t kept, const char *source) const;

    int64_t aicoreFreq_;
    int64_t taskSchedulerFreq_;
    int64_t aiCoreNum_;
    int32_t targetStreamId_ = -1;
    bool isStreamExpand_ = false;
    Common::ChipType chipType_;
    int64_t l2CacheEvict_ = -1;
    uint64_t pcOffsetByPcSampling_ = 0;
protected:
    virtual void ParseMemoryChartData(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics,
                                      std::vector<Common::MemRecord> &memoryRecords,
                                      const std::string &kernelName) {}
    virtual void Statics(std::vector<Common::MemRecord> &memoryRecords,
                         std::map<uint64_t, std::map<std::string, uint64_t>> &dataSize) {}
    virtual void PrepareDbiParams(CalculateParams &params, uint64_t blockId, const std::string &subBlockId) {}
    void InitPlatformInfo();
    DefaultDeviceInfo defaultDeviceInfo_;
    // For MC2 timeline, record stars times
    Visualize::AcsqTimeMapType acsqTimeMap_;
    uint64_t minMc2TimeCyc_ = UINT64_MAX;
    uint64_t minLcclTimeCyc_ = UINT64_MAX;
    uint64_t minTimeCyc_ = UINT64_MAX;
    bool isMC2_ = false;
    bool isLccl_ = false;
    std::vector<Visualize::MemMapDetail> memMapDetail_;
    std::shared_ptr<L2Cache> l2Cache_;

private:
    uint64_t startTime_ = 0;
    bool SaveOpBasicInfo(const std::string &outputPath);
    void HandleDuration(const std::string &outputPath);
    bool ParseBasicInfoFile(const std::string &filePath);
    bool HandlePmuData(const std::string &outputPath, const std::map<std::string, ProfBinInfo, FileNameCompare> &profBinMap,
                       Common::ProfMetricsAbilityConfig metrics);
    bool CalMetrics(const ParserConfig &config, const Common::ProfMetricsAbilityConfig &metrics,
                    std::map<uint64_t, std::map<std::string, uint64_t>> &dbiMap);
    bool SaveMetrics(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics,
                     std::vector<std::map<std::string, std::string>> &totalCalValues);
    void SetOpVisualizeData();
    void AddComputeBlockDetailToVisualize(const BlockIDPairType& blockIdPairType, const BlockProfBinData &blockProfBinData,
        const Visualize::TypeOperandRecord &recordMap, std::vector<Visualize::ComputeLoadBlockDetail> &blockDetailMap);
    void AddMemMapDetailToVisualize(const BlockIDPairType& blockIdPairType,
        const BlockProfBinData &blockProfBinData, std::vector<Visualize::MemMapDetail> &memMapDetail);
    bool LoadOpBasicInfoTxtFile(const std::string &filePath);
    void ParseOperandRecords(const std::string &recordBinPath);
    Visualize::TypeOperandRecord GetOperandRecordMap(uint16_t blockId, const std::string &subBlockId, const std::string &opType);
    void ParsePcSamplingRecords(const std::string &recordBinPath);

    std::string opName_;
    std::string soc_;
    // std::string opType_;
    std::string basicBlockDim_;
    std::string mixBlockDim_;   // mix_block_dim for mix op
    std::string deviceId_;
    std::string pid_;
    std::string basicCurFreq_;
    std::string ratedFreq_;
    // float duration_;
    std::map<uint16_t, std::vector<float>> blockDetailMap_;
    std::vector<Visualize::ComputeLoadBlockDetail> computeLoadBlockDetailVec_{};

    uint64_t blockDim_{};
    std::string socVersion_;
    std::map<std::string, std::string> opInfoMap_;
    BlockPmuMapType totalPmuData_;
    std::string profilingFileTimeStamp_ {"19700101"};
    int64_t curFreq_;
    float duration_ = 0.0f;
    std::string opType_;
    bool hasSimt_ = false;
    std::map<uint64_t, std::map<std::string, uint64_t>> dbiMap_;
    std::vector<Visualize::TypeOperandRecord> operandRecords_;
};

class DataHandlerOf910B : public DataHandler {
public:
    DataHandlerOf910B()
    {
        metricHeader = MetricHeaderFor910B;
        formula = FormulaFor910B;
        opBasicHeader = OpBasicHeaderFor910B;
        defaultDeviceInfo_ = {DEFAULT_AICORE_FREQ, DEFAULT_TSCPU_FREQ, DEFAULT_AICORE_NUM};
        chipType_ = Common::ChipType::ASCEND910B;
        InitPlatformInfo();
    }

    void ParseProfBin(const std::vector<char> &binData, const size_t &fileSize, const ProfBinInfo &binInfo) override;
    void ParseDurationBin(const std::string &outputPath, const std::vector<char> &binData, const size_t &fileSize,
                          uint64_t &startTime, uint64_t &endTime) override;
    std::string GetOpType() override;
    void AddIndexToCsv(const Common::ProfMetricsAbilityConfig &metrics, ParserConfig &config) override;
    void ReadAndParseL2CacheBin(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics) override;
private:
    void ParseMemoryChartData(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics,
std::vector<Common::MemRecord> &memoryRecords,
                               const std::string &kernelName) override;
    void Statics(std::vector<Common::MemRecord> &memoryRecords,
                 std::map<uint64_t, std::map<std::string, uint64_t>> &dataSize) override;
    static constexpr int64_t DEFAULT_AICORE_FREQ = 1850;
    static constexpr int64_t DEFAULT_TSCPU_FREQ = 50000;
    static constexpr int64_t DEFAULT_AICORE_NUM = 24;
    bool isAic_ = false;
    bool isAiv_ = false;
};

class DataHandlerOf310P : public DataHandler {
public:
    DataHandlerOf310P()
    {
        metricHeader = MetricHeaderFor310P;
        formula = FormulaFor310P;
        opBasicHeader = OpBasicHeaderFor310P;
        defaultDeviceInfo_ = {DEFAULT_AICORE_FREQ, DEFAULT_TSCPU_FREQ, DEFAULT_AICORE_NUM};
        chipType_ = Common::ChipType::ASCEND310P;
        InitPlatformInfo();
    }

    void ParseProfBin(const std::vector<char> &binData, const size_t &fileSize, const ProfBinInfo &binInfo) override;
    void ParseDurationBin(const std::string &outputPath, const std::vector<char> &binData, const size_t &fileSize,
                          uint64_t &startTime, uint64_t &endTime) override;
    void ReadAndParseL2CacheBin(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics) override;
    std::string GetOpType() override;
private:
    static constexpr int64_t DEFAULT_AICORE_FREQ = 1060;
    static constexpr int64_t DEFAULT_TSCPU_FREQ = 38400;
    static constexpr int64_t DEFAULT_AICORE_NUM = 10;
};

class DataHandlerOf91095 : public DataHandler {
public:
    DataHandlerOf91095() : DataHandlerOf91095(Common::ChipType::ASCEND950, DefaultDeviceInfoForA5) {}

    DataHandlerOf91095(Common::ChipType chipType, const DefaultDeviceInfo &defaultDeviceInfo)
    {
        metricHeader = chipType == Common::ChipType::ASCEND960 ? MetricHeaderForA6 : MetricHeaderForA5;
        formula_ = chipType == Common::ChipType::ASCEND960 ? FormulaForA6 : FormulaForA5;
        opBasicHeader = OpBasicHeaderForA5;
        defaultDeviceInfo_ = defaultDeviceInfo;
        chipType_ = chipType;
        InitPlatformInfo();
    }

    void ParseProfBin(const std::vector<char> &binData, const size_t &fileSize, const ProfBinInfo &binInfo) override;
    void ParseDurationBin(const std::string &outputPath, const std::vector<char> &binData, const size_t &fileSize,
                          uint64_t &startTime, uint64_t &endTime) override;
    std::string GetOpType() override;
private:
    void ParseMemoryChartData(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics,
std::vector<Common::MemRecord> &memoryRecords,
                               const std::string &kernelName) override;
    void Statics(std::vector<Common::MemRecord> &memoryRecords,
                 std::map<uint64_t, std::map<std::string, uint64_t>> &dataSize) override;
    static uint64_t CalcRequest(uint64_t x, uint64_t align);
    void PrepareDbiParams(CalculateParams &params, uint64_t blockId, const std::string &subBlockId) override;
    void CollectStats(const Common::MemRecord &record,
        std::map<uint16_t, std::map<std::string, uint64_t>> &subblockStats,
        std::map<uint16_t, std::map<std::string, uint64_t>> &aicoreStats);
    bool isAic_ = false;
    bool isAiv_ = false;
};
}
#endif // __MSOPPROF_PROFILING_METRIC_DATA_HANDLER_H__
