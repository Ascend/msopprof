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


#include "sim_code_to_pc.h"
#include <algorithm>
#include <vector>
#include "parse/data_visualizer/utility.h"
#include "ustring.h"
#include "filesystem.h"
#include "thread_pool.h"
#include "pc_process.h"

using namespace Utility;
using namespace Serialization;
namespace Profiling {
namespace Parse {

struct UpdateCode {
    int callCount = 0;
    int cycles = 0;
    int gprCount = -1;
    int processBytes = 0;
    std::set<uint64_t> pcSet;
    float vecUtilization = -1.0f;
    int ubReadConflict = -1;
    int ubWriteConflict = -1;
    UbBankCounts ubBank;
};

namespace {
UpdateCode CollectSourceLineStats(
    const std::vector<MergeInfo> &instrs, const SimData &data, ChipProductType chipSeries) {
    UpdateCode stats;
    stats.callCount = static_cast<int>(instrs.size());
    stats.cycles = CalCycles(instrs);
    for (const auto &instr : instrs) {
        stats.pcSet.insert(instr.pc);
        // UserMark 保留地址映射，GPR、搬运量和旧版 UB 冲突指标无此类指令的数据。
        if (instr.pipe == USER_MARK) {
            continue;
        }
        stats.gprCount = std::max(stats.gprCount, instr.gprCount);
        stats.processBytes += instr.processBytes;
        if (chipSeries != ChipProductType::ASCEND950_SERIES) {
            stats.ubReadConflict = std::max(stats.ubReadConflict, instr.ubReadConflict);
            stats.ubWriteConflict = std::max(stats.ubWriteConflict, instr.ubWriteConflict);
        }
    }

    if (data.simdVf == nullptr && data.ubBank == nullptr) {
        return stats;
    }
    // 这两张表已经按 PC 汇总，同一源码行中的重复执行只取一次。
    SimdVfUtilization utilization;
    for (const auto pc : stats.pcSet) {
        if (data.simdVf != nullptr) {
            const auto metric = data.simdVf->byPc.find(pc);
            if (metric != data.simdVf->byPc.end()) {
                utilization.Add(metric->second);
            }
        }
        if (data.ubBank != nullptr) {
            const auto metric = data.ubBank->byPc.find(pc);
            if (metric != data.ubBank->byPc.end()) {
                stats.ubBank.Add(metric->second);
            }
        }
    }
    stats.vecUtilization = utilization.Percentage();
    return stats;
}
} // namespace

void SimCodeToPc::CalCulate()
{
    auto simDataMapPtr = dataCenter_.GetDbPtr<std::map<std::string, SimData>>();
    if (simDataMapPtr == nullptr) {
        return;
    }
    hasUbBankData_ = simConfig_.GetChipTypeProduct() == ChipProductType::ASCEND950_SERIES &&
        HasUbBankData(*simDataMapPtr);
    ThreadPool pool(simConfig_.GetThreads());
    pool.Start();
    for (auto &coreNameWithData: *simDataMapPtr) {
        pool.AddTask([this, &coreNameWithData]() {
            Statistic(coreNameWithData.first, coreNameWithData.second);
        });
    }
    pool.WaitAllTasks();
    pool.Stop();
    // 所有核完成统计后，再统一合并每一行的 PC 范围。
    CalAddrRange();
}

void SimCodeToPc::Statistic(const std::string &coreName, SimData &data)
{
    const auto coreIndex = static_cast<size_t>(distance(cores_.begin(), find(cores_.begin(), cores_.end(), coreName)));
    if (coreIndex >= cores_.size()) {
        LogWarn("Core index error, core name:%s", coreName.c_str());
        return;
    }
    auto instrPtr = data.instrs;
    std::vector<MergeInfo> instrs = *instrPtr->GetColumnData<MergeInfo>(Parse::InstrDetailTable::MERGE_INFO);
    sort(instrs.begin(), instrs.end(),
        [](MergeInfo &instr1, MergeInfo &instr2) {
            if (instr1.endTick != instr2.endTick) {
                return instr1.endTick < instr2.endTick;
            }
            return instr1.pc < instr2.pc;
        });
    std::vector<CodeExe> exeStatList;
    std::map<std::string, std::vector<MergeInfo>> codeMap = !pc2code_.Empty() ?
        MergeInstr(instrs) : std::map<std::string, std::vector<MergeInfo>> {};
    const auto chipSeries = simConfig_.GetChipTypeProduct();
    for (auto &instrList : codeMap) {
        const auto &location = instrList.first;
        const auto separator = location.rfind(':');
        if (separator == std::string::npos || separator == 0) {
            LogWarn("Invalid source location [%s]", location.c_str());
            continue;
        }
        const auto line = location.substr(separator + 1);
        int lineNumber = 0;
        if (!StringToNum(line, lineNumber)) {
            LogWarn("Invalid line number in source location [%s]", location.c_str());
            continue;
        }
        const auto stats = CollectSourceLineStats(instrList.second, data, chipSeries);
        const auto runningTime = CalculateRunningTime(instrList.second, simConfig_.GetChipType());
        UpdateCodeStat(stats, location.substr(0, separator), line, lineNumber, coreIndex);
        // CSV 只需要源码位置和耗时统计，即使本机没有对应的源码文件也可输出。
        exeStatList.push_back({stats.callCount, stats.cycles, runningTime, location});
    }
    if (!WriteExeStat(coreName, exeStatList)) {
        LogError("Failed to write csv of %s", coreName.c_str());
    }
}

std::map <std::string, std::vector<MergeInfo>> SimCodeToPc::MergeInstr(const std::vector <MergeInfo> &instrs)
{
    std::map<std::string, std::vector<MergeInfo>> codeMap;
    for (const auto &instr: instrs) {
        std::vector<std::string> codeStack = pc2code_[instr.pc]; // get code according to pc
        for (const std::string &code: codeStack) {
            if (code.find("ascend-toolkit") == std::string::npos) {
                codeMap[code].emplace_back(instr);
            }
        }
    }
    return codeMap;
}

void SimCodeToPc::UpdateCodeStat(const struct UpdateCode &updateCode, const std::string &codeFile,
    const std::string &line, int lineNumber, size_t coreIndex) {
    std::lock_guard<std::mutex> lock(codeLineMappingMutex_);
    auto fileIt = codeInfoMap_.find(codeFile);
    if (fileIt == codeInfoMap_.end()) {
        if (!VisualizeKernelFiles(simConfig_.GetOutputPath(), codeFile)) {
            return;
        }
        fileIt = codeInfoMap_.emplace(codeFile, std::map<std::string, CodeLine>{}).first;
    }
    auto &lines = fileIt->second;
    auto lineIt = lines.find(line);
    if (lineIt == lines.end()) {
        lineIt = lines.emplace(line, CodeLine{}).first;
        auto &newLine = lineIt->second;
        newLine.line = lineNumber;
        newLine.callCount.resize(cores_.size(), 0);
        newLine.cycles.resize(cores_.size(), 0);
        newLine.gprCount.resize(cores_.size(), 0);
        newLine.processBytes.resize(cores_.size(), -1);
        newLine.vecUtilization.resize(cores_.size(), -1.0f);
        newLine.ubReadConflict.resize(cores_.size(), -1);
        newLine.ubWriteConflict.resize(cores_.size(), -1);
        if (hasUbBankData_) {
            newLine.ubBank.resize(cores_.size());
        }
    }
    auto &lineStats = lineIt->second;
    lineStats.callCount[coreIndex] = updateCode.callCount;
    lineStats.cycles[coreIndex] = updateCode.cycles;
    lineStats.gprCount[coreIndex] = updateCode.gprCount;
    lineStats.vecUtilization[coreIndex] = updateCode.vecUtilization;
    lineStats.ubReadConflict[coreIndex] = updateCode.ubReadConflict;
    lineStats.ubWriteConflict[coreIndex] = updateCode.ubWriteConflict;
    if (!lineStats.ubBank.empty()) {
        lineStats.ubBank[coreIndex] = updateCode.ubBank;
    }
    if (updateCode.processBytes != 0) {
        // updateCode.processBytes=0 should be displayed as NA
        lineStats.processBytes[coreIndex] = updateCode.processBytes;
    }
    lineAdrrMap_[codeFile][line].insert(updateCode.pcSet.begin(), updateCode.pcSet.end());
}

void SimCodeToPc::CalAddrRange() {
    for (auto &codeInfo: codeInfoMap_) {
        const auto pcFile = lineAdrrMap_.find(codeInfo.first);
        if (pcFile == lineAdrrMap_.end()) {
            LogWarn("Missing PCs for source file [%s]", codeInfo.first.c_str());
            continue;
        }
        for (auto &lineCode: codeInfo.second) {
            const auto pcLine = pcFile->second.find(lineCode.first);
            auto &addrRange = lineCode.second.addrRange;
            addrRange = pcLine == pcFile->second.end() ? std::vector<std::vector<std::string>>{}
                                                       : MergeAddrRange(pcLine->second);
            if (addrRange.empty()) {
                LogWarn("Failed to merge PC ranges for source location [%s:%s]", codeInfo.first.c_str(),
                    lineCode.first.c_str());
            }
        }
    }
}

bool SimCodeToPc::WriteExeStat(const std::string &coreName, std::vector<CodeExe> &exeStatList)
{
    std::string timeStamp;
    GenerateTimeStamp(timeStamp, TimeAccuracy::MILLISECOND);
    std::string csvPath = JoinPath({simConfig_.GetOutputPath(), coreName, coreName + "_code_exe_" + timeStamp +".csv"});
    std::ofstream writeFile(csvPath, std::fstream::out | std::fstream::trunc);
    if (!writeFile.is_open()) {
        LogWarn("Can not create file [%s]", csvPath.c_str());
        return false;
    }
    std::vector<std::string> CodeHeads = {"code", "call_count", "cycles", "running_time(us)"};
    std::string heads = Join(CodeHeads.begin(), CodeHeads.end(), ",");
    writeFile << heads << std::endl;
    sort(exeStatList.begin(), exeStatList.end(),
         [](CodeExe &code1, CodeExe &code2) { return code1.cycles > code2.cycles; });
    for (const CodeExe &exeStat: exeStatList) {
        std::string eventStr = exeStat.code + "," + std::to_string(exeStat.callCount) + "," +
        std::to_string(exeStat.cycles) + "," + std::to_string(exeStat.runningTimeUS) + "\n";
        writeFile << eventStr;
    }
    writeFile.close(); // finish writing of cores[i]

    chmod(csvPath.c_str(), Utility::SAVE_DATA_FILE_AUTHORITY);
    LogDebug("Save code execution statistic info in [%s]", csvPath.c_str());
    return true;
}

bool SimCodeToPc::VisualizeKernelFiles(const std::string &outputPath, const std::string &filePath) const
{
    auto fileContent = CheckAndReadFile(filePath, "cpp", INPUT_CPP_FILE_MAX_SIZE, "", Utility::LogLv::DEBUG);
    if (fileContent.empty()) {
        return false;
    }
    Visualize::WriteBin<VisualizeType::CODE>(outputPath, fileContent, filePath);
    return true;
}

std::vector<CodeFile> SimCodeToPc::GetCodeFile()
{
    std::vector<CodeFile> files;
    for (const auto &codeInfo: codeInfoMap_) {
        CodeFile codeFile;
        codeFile.file = codeInfo.first;
        for (const auto &codeLines: codeInfo.second) {
            auto line = codeLines.second;
            // Source UB columns belong to A5 result counts; legacy products keep their schema.
            line.ubReadConflict.clear();
            line.ubWriteConflict.clear();
            codeFile.lines.emplace_back(std::move(line));
        }
        files.emplace_back(codeFile);
    }
    return files;
}
}
}
