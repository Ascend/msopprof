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


#include "real_time_data_parser.h"
#include "profiling/simulator/data_parse/sim_defs.h"
#include <algorithm>
#include <utility>
#include "json.hpp"
#include "sim_data_parser.h"
#include "sim_dump_parser.h"
#include "ub_bank_log_parser.h"
#include "ustring.h"
#include "instr_encoding/instr_disassembler.h"
namespace Profiling {
namespace Parse {
using namespace Utility;
const char *const CORE = "core";
const std::regex INSTR_PATTERN(
    R"(\(PC: 0x[0-9a-f]{1,16}\)\s*([A-Za-z0-3_]+)\s*\:\s*\(Binary\: (0x[0-9a-f]{8})\)\s*([0-9a-zA-Z_-]*))");
const std::regex A5_INSTR_PATTERN(
    R"(\(PC:\s*0x[0-9a-fA-F]{1,16}\)\s*([A-Za-z0-9_]+)\s*:\s*\(Binary:\s*(0x[0-9a-fA-F ]{8,34})\)\s*\(ID:\s*([0-9]{1,20})\)\s*([0-9a-zA-Z_-]+).*)");
struct PairHash {
public:
    size_t operator()(const std::pair<uint32_t, uint32_t>& p) const
    {
        return (p.second << 5) | p.first; // 2^5 = 32 > 24
    }
};
PluginErrorCode RealTimeICacheParserPlugin::Entry()
{
    cacheInstrMap_.clear();
    auto ptr = dataCenter_.GetStreamPtr<IcacheParseInfoForRealTime>();
    SetEntry(true);
    LogDebug("Cache real time plugin entry");
    IcacheParseInfoForRealTime icacheInfo{};
    while (ptr != nullptr && ptr->Pop(icacheInfo)) {
        if (icacheInfo.opType == "miss_read") {
            ParseLine(icacheInfo);
        } else {
            ParseScalar(icacheInfo);
        }
    }
    std::map<std::string, Parse::CacheDetailTable> cacheDetailTableMap;
    for (const auto &cacheInstr : cacheInstrMap_) {
        if (cacheInstr.second.empty()) {
            LogDebug("Parser %s cache info is empty because all hit", cacheInstr.first.c_str());
            continue;
        }
        Parse::CacheDetailTable cacheDetailTable(cacheInstr.second);
        cacheDetailTableMap[cacheInstr.first] = std::move(cacheDetailTable);
    }
    auto cacheDetailTableMapPtr =
        Utility::MakeShared<std::map<std::string, Parse::CacheDetailTable>>(cacheDetailTableMap);
    if (!dataCenter_.DataTableRegister(cacheDetailTableMapPtr)) {
        LogWarn("Failed to register cache table");
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    if (!scalarMap_.empty()) {
        auto scalarTable = Utility::MakeShared<std::map<std::string, scalarHeadCache>>(scalarMap_);
        if (scalarTable != nullptr && !dataCenter_.DataTableRegister(scalarTable)) {
            LogWarn("Failed to register icache scalar table");
        }
    }
    SetEntry(false);
    return PluginErrorCode::SUCCESS;
}

void RealTimeICacheParserPlugin::ParseScalar(const IcacheParseInfoForRealTime &info) {
    for (auto i = 0; i < 4; i++) {
        scalarMap_[info.coreName][info.pc + i * 4].insert(info.tick);
    }
}

void RealTimeICacheParserPlugin::ParseLine(const IcacheParseInfoForRealTime &info)
{
    MergeInfo merge{};
    merge.startTick = info.tick;
    merge.endTick = info.tick + 1;
    merge.pc = info.pc;
    merge.pipe = "CACHEMISS";
    std::ostringstream oss;
    // In hexadecimal format, 8 is reserved for display.
    oss << "0x" << std::hex << std::nouppercase << std::setw(8) << std::setfill('0') << info.pc;
    merge.name = oss.str();
    merge.detail = info.detail;
    Utility::TrimBlank(merge.detail);
    merge.gprCount = 0;
    merge.ubWriteConflict = DEFAULT_INT_VALUE;
    merge.ubReadConflict = DEFAULT_INT_VALUE;
    merge.vecUtilization = static_cast<float>(DEFAULT_INT_VALUE);
    merge.processBytes = DEFAULT_INT_VALUE;
    merge.warpId = DEFAULT_INT_VALUE;
    merge.schId = DEFAULT_INT_VALUE;
    cacheInstrMap_[info.coreName].emplace_back(merge);
}

RealTimeICacheParser::RealTimeICacheParser(RealTimeSimParseContext context) : RealTimeLogParer(std::move(context), 1)
{
    realTimeICacheParserPlugin_ = Utility::MakeShared<RealTimeICacheParserPlugin>(dataCenter_, context_.chipType);
    pluginManager_.AddPlugin(realTimeICacheParserPlugin_);
}

void RealTimeICacheParser::SetICacheLog(const IcacheParseInfoForRealTime &iCacheParseInfo)
{
    auto ptr = dataCenter_.GetStreamPtr<IcacheParseInfoForRealTime>();
    if (ptr == nullptr) {
        LogWarn("Set pop instr log failed, can not match object target format");
        return;
    }
    ptr->Push(iCacheParseInfo);
}

const std::string &GetCoreName(uint32_t coreId, uint32_t subCoreId)
{
    static std::unordered_map<std::pair<uint32_t, uint32_t>, std::string, PairHash> coreNameMap;
    auto iter = coreNameMap.find({coreId, subCoreId});
    if (iter != coreNameMap.end()) {
        return iter->second;
    }
    static std::string nullCore;
    static std::mutex mtx;
    std::lock_guard<std::mutex> lock(mtx);
    const char *subCoreName = Common::GetDvcSubCoreName(subCoreId);
    if (subCoreName == nullptr) {
        return nullCore;
    }
    std::string coreName = CORE + std::to_string(coreId) + "." + subCoreName;
    coreNameMap[{coreId, subCoreId}] = coreName;
    return coreNameMap[{coreId, subCoreId}];
}

bool GetInstrDetail(const std::string &decodeDescr, std::smatch &lineMatch)
{
    return std::regex_match(decodeDescr, lineMatch, INSTR_PATTERN);
}

namespace {
template <size_t N>
std::string ReadFixedString(const char (&value)[N])
{
    return std::string(value, std::find(value, value + N, '\0'));
}

bool GetA5InstrParseInfo(const Common::DvcInstrLogV2 &dvcInstrLog, InstrParseInfo &instrParseInfo,
                         std::string &coreName)
{
    const std::string decodeDescr = ReadFixedString(dvcInstrLog.decodeDescr);
    std::smatch lineMatch;
    if (!std::regex_match(decodeDescr, lineMatch, A5_INSTR_PATTERN)) {
        return false;
    }
    uint64_t instrId = 0;
    if (!StoullConverter(lineMatch[3].str(), instrId)) {
        return false;
    }
    coreName = GetCoreName(dvcInstrLog.coreId, dvcInstrLog.subCoreId);
    if (coreName.empty()) {
        return false;
    }
    const std::string detail = ReadFixedString(dvcInstrLog.extendParamsJson);
    instrParseInfo = {dvcInstrLog.time, dvcInstrLog.pc, instrId, DEFAULT_INT_VALUE, DEFAULT_INT_VALUE,
        lineMatch[1].str(), lineMatch[4].str(), detail, {}, "",
        Encode::InstrDisassembler::ParseBinary(lineMatch[2].str())};
    return true;
}
}

void RealTimeDataParser::SetInstrLog(const Common::DvcInstrLog &dvcInstrLog)
{
    // smatch 的迭代器指向该字符串内部缓冲区，必须让它存活到本函数结束，否则为悬垂指针
    const std::string decodeDescr(dvcInstrLog.decodeDescr);
    std::smatch lineMatch;
    if (!GetInstrDetail(decodeDescr, lineMatch)) {
        LogWarn("Set instr log failed, can not match object target format, describe is %s", decodeDescr.c_str());
        return;
    }
    const std::string &coreName = GetCoreName(dvcInstrLog.coreId, dvcInstrLog.subCoreId);
    if (coreName.empty()) {
        LogWarn("Set instr log failed, core name is empty");
        return;
    }
    // index 1 is pipe, index 2 is binary, index 3 is name
    InstrParseInfoForRealTime instrParseInfo = {
        {dvcInstrLog.time, dvcInstrLog.pc, 0, DEFAULT_INT_VALUE, DEFAULT_INT_VALUE, lineMatch[1].str(),
            lineMatch[3].str(), dvcInstrLog.execDescr, {}, "",
            Encode::InstrDisassembler::ParseBinary(lineMatch[2].str())},
        coreName};
    realTimeInstrParser_.SetInstrLog(instrParseInfo);
}

void RealTimeDataParser::SetPopInstrLog(const Common::DvcInstrLog &dvcInstrLog)
{
    // smatch 的迭代器指向该字符串内部缓冲区，必须让它存活到本函数结束，否则为悬垂指针
    const std::string decodeDescr(dvcInstrLog.decodeDescr);
    std::smatch lineMatch;
    if (!GetInstrDetail(decodeDescr, lineMatch)) {
        LogWarn("Set pop instr log failed, can not match object target format, describe is %s", decodeDescr.c_str());
        return;
    }
    const std::string &coreName = GetCoreName(dvcInstrLog.coreId, dvcInstrLog.subCoreId);
    if (coreName.empty()) {
        LogWarn("Set pop instr log failed, core name is empty");
        return;
    }
    PoppedInstrParseInfo poppedInstrParseInfo({dvcInstrLog.time, dvcInstrLog.pc, 0, DEFAULT_INT_VALUE,
        DEFAULT_INT_VALUE, lineMatch[1].str(), lineMatch[3].str(), dvcInstrLog.execDescr, {}, "",
        Encode::InstrDisassembler::ParseBinary(lineMatch[2].str())});
    PoppedInstrParseInfoForRealTime instrParseInfo(poppedInstrParseInfo, coreName);
    realTimeInstrParser_.SetPopInstrLog(instrParseInfo);
}

void RealTimeDataParser::SetInstrLog(const Common::DvcInstrLogV2 &dvcInstrLog)
{
    InstrParseInfo instrParseInfo{};
    std::string coreName;
    if (!GetA5InstrParseInfo(dvcInstrLog, instrParseInfo, coreName)) {
        LogWarn("Set simulator instr log failed, payload format is invalid");
        return;
    }
    realTimeInstrParser_.SetInstrLog({instrParseInfo, std::move(coreName)});
}

void RealTimeDataParser::SetPopInstrLog(const Common::DvcInstrLogV2 &dvcInstrLog)
{
    InstrParseInfo instrParseInfo{};
    std::string coreName;
    if (!GetA5InstrParseInfo(dvcInstrLog, instrParseInfo, coreName)) {
        LogWarn("Set simulator popped instr log failed, payload format is invalid");
        return;
    }
    PoppedInstrParseInfo poppedInstrParseInfo(instrParseInfo);
    PoppedInstrParseInfoForRealTime realTimeInfo(poppedInstrParseInfo, std::move(coreName));
    realTimeInstrParser_.SetPopInstrLog(realTimeInfo);
}

void RealTimeDataParser::SetICacheLog(const Common::DvciCacheLog &iCacheLog)
{
    if (!IsCacheAndCcuSupported()) {
        return;
    }
    // need to test
    std::ostringstream oss;
    // In hexadecimal format, 8 is reserved for display.
    oss << "size is 0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') <<
        iCacheLog.size << ", type:" << iCacheLog.type << ", last:"
        << static_cast<uint32_t>(iCacheLog.last) << ",status is MISS";
    const std::string &coreName = GetCoreName(iCacheLog.coreId, iCacheLog.subCoreId);
    if (coreName.empty()) {
        LogWarn("Set iCache log failed, core name is empty");
        return;
    }
    IcacheParseInfoForRealTime iCacheParseInfo = {
        iCacheLog.time, iCacheLog.addr, coreName, oss.str(), iCacheLog.opType};
    realTimeICacheParser_.SetICacheLog(iCacheParseInfo);
}

void RealTimeDataParser::SetUbBankLog(const Common::DvcUbReqLog &log)
{
    realTimeUbBankParser_.SetUbBankLog(log);
}

void RealTimeDataParser::SetMteLog(const Common::DvcMteLog &dvcMteLog)
{
    realTimeMteParser_.SetMteLog(dvcMteLog);
}

void RealTimeDataParser::ProcessAfterKernelExit(bool normalFinish)
{
    std::map<std::string, std::shared_ptr<Profiling::Parse::DataCenter>> dateCenterMap;
    realTimeInstrParser_.Merge(dateCenterMap);
    realTimeUbBankParser_.Merge(dateCenterMap, normalFinish,
        dumpCallbackLog_ ? JoinPath({outputPath_, "dump"}) : "");
    std::shared_ptr<Profiling::Parse::DataCenter> InteDataCenterPtr = MakeShared<Profiling::Parse::DataCenter>();
    if (InteDataCenterPtr == nullptr) {
        LogWarn("Inter data center ptr create failed");
        return;
    }
    if (IsCacheAndCcuSupported()) {
        InsertCache(dateCenterMap);
        if (context_.metricsConfig.overHead) {
            InsertScalar(dateCenterMap);
        }
    }
    if (context_.metricsConfig.pmSamplingEnable) {
        realTimeMteParser_.MteProcessAfterExit(InteDataCenterPtr);
    }
    std::string dumpPath = JoinPath({outputPath_, "dump"});
    bool isNeedGetPc2Code = true;
    if (pc2Code_ != nullptr && pc2CodeThr_.joinable()) {
        pc2CodeThr_.join();
        isNeedGetPc2Code = false;
    } else {
        pc2Code_ = Utility::MakeShared<ParsePcCode>(dumpPath);
        if (pc2Code_ == nullptr) {
            LogWarn("Pc2code create failed");
            return;
        }
    }
    CalCulate(dateCenterMap, pc2Code_, context_.metricsConfig, isNeedGetPc2Code, context_.chipType);

    auto pcToCode = pc2Code_->GetPc2Code();
    std::shared_ptr<Pc2CodeMap> pc2codePtr = MakeShared<Pc2CodeMap>(pcToCode);

    CombineCoreData(dateCenterMap, InteDataCenterPtr);
    auto systemCores = static_cast<uint32_t>(std::thread::hardware_concurrency() * MAX_THREAD_USAGE_RATIO);
    std::string simulatorPath = JoinPath({outputPath_, "simulator"});
    Mkdir(simulatorPath);
    std::string kernelPath = JoinPath({dumpPath, Common::AICORE_KERNEL_NAME});
    if (pc2codePtr == nullptr) {
        Pc2CodeMap empty;
        LogWarn("Can not get kernel file of %s. code information will be missing", outputPath_.c_str());
        Visualizedata(simulatorPath, context_.chipType, empty, InteDataCenterPtr, systemCores, kernelPath);
    } else  {
        Visualizedata(simulatorPath, context_.chipType, *pc2codePtr, InteDataCenterPtr, systemCores, kernelPath);
    }
}

void RealTimeDataParser::GetPc2Code()
{
    pc2Code_ = Utility::MakeShared<ParsePcCode>(JoinPath({outputPath_, "dump"}));
    if (pc2Code_ == nullptr) {
        LogWarn("Pc2code create failed");
        return;
    }
    if (!pc2Code_->GetPcSetByKernelName(kernelName_)) {
        pc2Code_ = nullptr;
        return;
    }
    pc2CodeThr_ = std::thread([this] {
        pc2Code_->Parse();
    });
}

void RealTimeDataParser::Stop(bool normalFinish)
{
    if (isStop_.exchange(true)) {
        return;
    }
    Utility::LogDebug("Real time all plugin will stop");
    if (IsCacheAndCcuSupported()) {
        realTimeICacheParser_.Stop();
        realTimeCcuParser_.Stop();
    }
    if (context_.metricsConfig.pmSamplingEnable) {
        realTimeMteParser_.Stop();
    }
    realTimeInstrParser_.Stop();
    if (::GetProductSeriesType(context_.chipType) == ChipProductType::ASCEND950_SERIES) {
        realTimeUbBankParser_.Stop();
    }
    Utility::LogDebug("Real time all plugin stopped");
    {
        std::lock_guard<std::mutex> lock(mtx_);
        afterExitProcessThr_ = std::thread([this, normalFinish] {
            ProcessAfterKernelExit(normalFinish);
        });
    }
}

void RealTimeDataParser::Start(const std::string &outputPath, const std::string &kernelName)
{
    {
        std::lock_guard<std::mutex> lock(mtx_);
        if (afterExitProcessThr_.joinable()) {
            afterExitProcessThr_.join();
        }
        isStop_ = false;
    }
    outputPath_ = outputPath;
    kernelName_ = kernelName;
    Utility::RollbackPath(outputPath_, 1);
    const ChipProductType seriesType = ::GetProductSeriesType(context_.chipType);
    if (seriesType == ChipProductType::ASCEND950_SERIES) {
        Utility::LogDebug("Start to dispose ub bank log");
        realTimeUbBankParser_.Start();
    }
    if (seriesType == ChipProductType::ASCEND950_SERIES || seriesType == ChipProductType::ASCEND960_SERIES) {
        // A5/A6 kernels may execute helper functions outside the main kernel symbol range. Defer source mapping until
        // all actual PCs are collected so that real-time and offline parsing use the same PC set.
        pc2Code_ = nullptr;
    } else {
        GetPc2Code();
    }
    realTimeInstrParser_.Start();
    if (IsCacheAndCcuSupported()) {
        realTimeICacheParser_.Start();
        realTimeCcuParser_.Start();
    }
    if (context_.metricsConfig.pmSamplingEnable) {
        Utility::LogDebug("PMSampling is enabled. Start to dispose mte log");
        realTimeMteParser_.Start();
    }
}

namespace {
using UbBankLogMap = std::map<std::string, std::shared_ptr<UbBankLogTable>>;
struct UbBankSession {
    UbBankLogMap logs;
    bool loss = false; // Session-wide loss must survive even when no core retained an event.
};
}

RealTimeUbBankParser::RealTimeUbBankParser(RealTimeSimParseContext context)
    : RealTimeLogParer(std::move(context), 1)
{
    realTimeUbBankParserPlugin_ = MakeShared<RealTimeUbBankParserPlugin>(dataCenter_,
        SimDataParserConfig("", context_.parseCoreId, context_.enableResourceConflictRatio,
            context_.metricsConfig.overHead, context_.chipType));
    pluginManager_.AddPlugin(realTimeUbBankParserPlugin_);
}

void RealTimeUbBankParser::SetUbBankLog(const Common::DvcUbReqLog &log)
{
    using Kind = Common::UbReqLogKind;
    if (log.kind != Kind::LOSS && !context_.parseCoreId.empty() && context_.parseCoreId.count(log.coreId) == 0) {
        return;
    }
    const auto stream = dataCenter_.GetStreamPtr<Common::DvcUbReqLog>();
    if (stream == nullptr) {
        LogWarn("Cannot find DvcUbReqLog in data center");
        return;
    }
    stream->Push(log);
}

PluginErrorCode RealTimeUbBankParserPlugin::Entry()
{
    const auto stream = dataCenter_.GetStreamPtr<Common::DvcUbReqLog>();
    SetEntry(true);
    UbBankSession session;
    auto &logs = session.logs;
    auto &loss = session.loss;
    Common::DvcUbReqLog log{};
    while (stream != nullptr && stream->Pop(log)) {
        using Kind = Common::UbReqLogKind;
        if (log.kind == Kind::LOSS) {
            loss = true;
            continue;
        }
        const char *subCoreName = Common::GetDvcSubCoreName(log.subCoreId);
        if (subCoreName == nullptr) {
            loss = true;
            continue;
        }
        const std::string coreName = CORE + std::to_string(log.coreId) + "." + subCoreName;
        auto &table = logs[coreName];
        if (table == nullptr) {
            table = MakeShared<UbBankLogTable>();
        }
        if (table == nullptr) {
            LogWarn("Failed to create UB input table for %s", coreName.c_str());
            logs.erase(coreName);
            loss = true;
            continue;
        }
        table->logs.push_back(log);
    }
    if (loss && logs.empty()) {
        LogWarn("UB Bank data incomplete: no UB events retained after loss");
    }
    for (auto &core : logs) {
        core.second->invalid = loss;
    }
    const auto table = MakeShared<UbBankSession>(std::move(session));
    const bool registered = dataCenter_.DataTableRegister(table);
    SetEntry(false);
    if (!registered) {
        LogWarn("Failed to register real-time UB input map");
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    return PluginErrorCode::SUCCESS;
}

void RealTimeUbBankParser::Merge(const std::map<std::string, std::shared_ptr<DataCenter>> &centers,
    bool normalFinish, const std::string &dumpDir)
{
    const auto session = dataCenter_.GetDbPtr<UbBankSession>();
    if (session == nullptr) {
        return;
    }
    auto &logs = session->logs;
    // centers already contains only the instruction cores admitted by the existing core filter.
    if (session->loss) {
        for (const auto &core : centers) {
            const auto instrs = core.second == nullptr ? nullptr : core.second->GetDbPtr<InstrDetailTable>();
            const auto paired = instrs == nullptr ? nullptr : instrs->GetColumnData<MergeInfo>(InstrDetailTable::MERGE_INFO);
            if (paired == nullptr || paired->empty()) {
                continue;
            }
            const auto names = core.second->GetDbPtr<PhysicalAndLogicalPair>();
            const auto &physicalName = names == nullptr ? core.first : names->first;
            if (logs.count(physicalName) != 0) {
                continue;
            }
            auto table = MakeShared<UbBankLogTable>();
            if (table == nullptr) {
                LogWarn("Failed to create incomplete UB input table for %s", physicalName.c_str());
                continue;
            }
            table->invalid = true;
            table->coreName = physicalName;
            logs.emplace(physicalName, std::move(table));
        }
    }
    for (const auto &core : logs) {
        core.second->invalid = core.second->invalid || !normalFinish;
    }
    if (!dumpDir.empty()) {
        for (const auto &core : logs) {
            WriteUbBankDump(JoinPath({dumpDir, core.first + UB_REQ_DUMP_SUFFIX}), *core.second);
        }
    }
    for (const auto &core : centers) {
        if (core.second == nullptr || core.second->GetDbPtr<InstrDetailTable>() == nullptr) {
            continue;
        }
        const auto names = core.second->GetDbPtr<PhysicalAndLogicalPair>();
        const auto &physicalName = names == nullptr ? core.first : names->first;
        const auto found = logs.find(physicalName);
        if (found != logs.end() && !core.second->DataTableRegister(found->second)) {
            LogWarn("Failed to register UB input table for %s", core.first.c_str());
        }
    }
}

PluginErrorCode RealTimeMteParserPlugin::Entry()
{
    auto ptr = dataCenter_.GetStreamPtr<Common::DvcMteLog>();
    SetEntry(true);
    LogDebug("Mte real time plugin entry");
    Common::DvcMteLog mteInfo{};
    while (ptr != nullptr && ptr->Pop(mteInfo)) {
        ParseMTELogLine(mteInfo, mteLogInstrVec_[mteInfo.coreId]);
    }
    auto MteLogInstrMapPtr = Utility::MakeShared<std::vector<Parse::MteLogInstrMap>>(mteLogInstrVec_);
    if (!dataCenter_.DataTableRegister(MteLogInstrMapPtr)) {
        LogDebug("DataCenter Register MteLogInstrMap failed");
        return PluginErrorCode::FATAL_ERROR;
    }
    SetEntry(false);
    return PluginErrorCode::SUCCESS;
}

void RealTimeMteParser::SetMteLog(const Common::DvcMteLog &mteLog)
{
    auto ptr = dataCenter_.GetStreamPtr<Common::DvcMteLog>();
    if (ptr == nullptr) {
        LogWarn("Can not find DvcMteLog type in data center");
        return;
    }
    ptr->Push(mteLog);
}

RealTimeMteParser::RealTimeMteParser(RealTimeSimParseContext context) : RealTimeLogParer(std::move(context), 1)
{
    realTimeMteParserPlugin_ = Utility::MakeShared<RealTimeMteParserPlugin>(dataCenter_, context_.chipType);
    pluginManager_.AddPlugin(realTimeMteParserPlugin_);
}

void RealTimeMteParser::MteProcessAfterExit(const std::shared_ptr<Profiling::Parse::DataCenter> &InteDataCenterPtr)
{
    std::vector<Parse::PluginErrorCode> results;
    // 计算
    Parse::PluginManager calPluginManager(1);
    calPluginManager.AddPlugin<Parse::MteLogCalculator>(dataCenter_, context_.chipType);
    calPluginManager.RunAllPlugins(results);

    // 可视化
    Parse::PluginManager visPluginManager(1);
    visPluginManager.AddPlugin<Parse::MteLogVisualizer>(dataCenter_, context_.chipType);
    visPluginManager.RunAllPlugins(results);

    InteDataCenterPtr->DataTableRegister(dataCenter_.GetDbPtr<std::vector<nlohmann::json>>());
}

PluginErrorCode RealTimeCcuParserPlugin::Entry() {
    ccuInstrMap_.clear();
    auto ptr = dataCenter_.GetStreamPtr<CcuParseInfoForRealTime>();
    SetEntry(true);
    LogDebug("Ccu real time plugin entry");
    CcuParseInfoForRealTime ccuInfo{};
    while (ptr != nullptr && ptr->Pop(ccuInfo)) {
        ccuInstrMap_[ccuInfo.coreName][ccuInfo.pc].emplace_back(ScalarInstrInfo{UINT64_MAX, ccuInfo.tick, ccuInfo.pc});
    }
    auto ccuPtr = MakeShared<std::map<std::string, scalarHead>>(ccuInstrMap_);
    if (!dataCenter_.DataTableRegister(ccuPtr)) {
        LogDebug("Failed to register ccu table");
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    SetEntry(false);
    return PluginErrorCode::SUCCESS;
}

void RealTimeCcuParser::SetCcuLog(const CcuParseInfoForRealTime &ccuLog) {
    auto ptr = dataCenter_.GetStreamPtr<CcuParseInfoForRealTime>();
    if (ptr == nullptr) {
        LogWarn("Set ccu log failed, can not match object format");
        return;
    }
    ptr->Push(ccuLog);
}

RealTimeCcuParser::RealTimeCcuParser(RealTimeSimParseContext context) : RealTimeLogParer(std::move(context), 1) {
    realTimeCcuParserPlugin_ = Utility::MakeShared<RealTimeCcuParserPlugin>(dataCenter_, context_.chipType);
    pluginManager_.AddPlugin(realTimeCcuParserPlugin_);
}

void RealTimeDataParser::SetCcuLog(const Common::DvcCcuLog &ccuLog) {
    if (!IsCacheAndCcuSupported()) {
        return;
    }
    const std::string &coreName = GetCoreName(ccuLog.coreId, ccuLog.subCoreId);
    if (coreName.empty()) {
        LogDebug("Set iCache log failed, core name is empty");
        return;
    }
    CcuParseInfoForRealTime ccuParseInfo = {ccuLog.time, ccuLog.pc, coreName};
    realTimeCcuParser_.SetCcuLog(ccuParseInfo);
}

void RealTimeDataParser::InsertScalar(
    std::map<std::string, std::shared_ptr<Profiling::Parse::DataCenter>> &dataCenterMap) {
    auto ccuPtr = realTimeCcuParser_.dataCenter_.GetDbPtr<std::map<std::string, scalarHead>>();
    auto cacheScalarPtr = realTimeICacheParser_.dataCenter_.GetDbPtr<std::map<std::string, scalarHeadCache>>();
    if (ccuPtr == nullptr || cacheScalarPtr == nullptr) {
        LogDebug("Failed to register scalar info");
        return;
    }

    for (auto iter : dataCenterMap) {
        std::string logicName = iter.first;
        auto dataCenter = iter.second;
        auto physisToLogicalPtr = dataCenter->GetDbPtr<PhysicalAndLogicalPair>();
        if (physisToLogicalPtr == nullptr) {
            LogDebug("Failed to merge scalar because physical core name lost");
            continue;
        }
        std::string phyCoreName = physisToLogicalPtr->first;
        if ((*ccuPtr).find(phyCoreName) != (*ccuPtr).end() &&
            (*cacheScalarPtr).find(phyCoreName) != (*cacheScalarPtr).end()) {
            auto scalarCcuPtr = Utility::MakeShared<scalarHead>((*ccuPtr)[phyCoreName]);
            auto scalarCachePtr = Utility::MakeShared<scalarHeadCache>((*cacheScalarPtr)[phyCoreName]);
            if (!dataCenter->DataTableRegister(scalarCcuPtr) || !dataCenter->DataTableRegister(scalarCachePtr)) {
                LogDebug("Failed register ccu instr for core %s", phyCoreName.c_str());
            }
        }
    }
}

void RealTimeDataParser::InsertCache(
    std::map<std::string, std::shared_ptr<Profiling::Parse::DataCenter>> &dateCenterMap) {
    auto cacheMapPtr = realTimeICacheParser_.dataCenter_.GetDbPtr<std::map<std::string, Parse::CacheDetailTable>>();
    if (cacheMapPtr == nullptr) {
        return;
    }
    for (const auto &iter : dateCenterMap) {
        std::string logicName = iter.first;
        auto dataCenter = iter.second;
        auto physisToLogicalPtr = dataCenter->GetDbPtr<PhysicalAndLogicalPair>();
        if (physisToLogicalPtr == nullptr) {
            continue;
        }
        std::string phyCoreName = physisToLogicalPtr->first;
        if ((*cacheMapPtr).find(phyCoreName) != (*cacheMapPtr).end()) {
            auto cachePtr = Utility::MakeShared<Parse::CacheDetailTable>((*cacheMapPtr)[phyCoreName]);
            if (!dataCenter->DataTableRegister(cachePtr)) {
                LogDebug("Failed register cache instr for core %s", phyCoreName.c_str());
            }
        }
    }
}
}
}
