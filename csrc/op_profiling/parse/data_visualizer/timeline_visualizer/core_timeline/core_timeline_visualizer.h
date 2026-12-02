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


#ifndef MSOPT_SINGLE_WHOLE_TIME_LINE_H
#define MSOPT_SINGLE_WHOLE_TIME_LINE_H

#include <vector>
#include <regex>
#include "json.hpp"
#include "parse/data_center/data_center.h"
#include "parse/plugin/plugin_interface.h"
#include "parse/data_visualizer/sim_visualizer_config.h"
#include "parse/data_visualizer/sim_data_visualizer.h"
#include "parse/data_table/instr_detail_table.h"
#include "parse/data_table/cache_detail_table.h"
#include "parse/data_visualizer/timeline_visualizer/timeline_defs.h"

namespace Profiling {
namespace Parse {

struct IntraFlag {
    std::string coreId;
    std::string subcore;
    std::string instrName;
    std::string matchCoreName;
    int syncId;
    size_t idx;
    std::pair<MergeInfo, bool> *intraFlag;
};

class CoreTimeLineVisualizer : public SimDataVisualizer {
public:
    CoreTimeLineVisualizer(DataCenter &dataCenter, SimVisualizerConfig &config)
        : SimDataVisualizer(dataCenter, config), pc2code_(config.GetPc2Code())
    {
        auto chipTypeSerious = GetProductSeriesType(config.GetChipType());
        if (chipTypeSerious == ChipProductType::ASCEND310P_SERIES) {
            // 310P series
            waitFlagName_ = Profiling::WAIT_EVENT;
            setFlagName_ = Profiling::SET_EVENT;
        } else {
            // other series, include A2, 910_93
            waitFlagName_ = Profiling::WAIT_FLAG;
            setFlagName_ = Profiling::SET_FLAG;
        }
    };

    PluginErrorCode Entry() override;

    void DependencyRegister() override
    {
        RegisterPluginName("CoreTimeLineVisualizer");
        RegisterMandatoryDb({typeid(std::map<std::string, SimData>)});
        RegisterChip({ChipProductType::ALL_PRODUCT_TYPE});
    }

private:
    bool ParseByCore(const std::string &coreName, SimData &data);
    void CollectInstrEvents(const std::string &coreName, std::vector<MergeInfo> &instrs,
        std::vector<nlohmann::json> &coreJson, const UbBankConflictTable *ubBank);
    void CollectFlowEvents(std::map<std::string, std::vector<SetWaitFlag>> &setFlagRecord,
        std::map<std::string, std::vector<SetWaitFlag>> &waitFlagRecord, std::vector<nlohmann::json> &coreJson);
    void AddFlag(const SetWaitFlag &flag, const std::string &id, std::vector<nlohmann::json> &coreJson);
    void GetFlowEvents(SetWaitFlag &begin, SetWaitFlag &end, std::string &id,
                       std::vector<nlohmann::json> &coreJson) const;
    void CollectUserMarkEvents(const std::string &coreName, const SimData &data, std::vector<nlohmann::json> &coreJson);
    void GenerateEvent(const MergeInfo &instr, const EventArgs &evtArgs,
        const std::string &coreName, const std::string &groupId, std::vector<nlohmann::json> &json, const UbBankConflictTable *ubBank) const;
    void WriteFile(const std::string &filePath);
    void CollectLaneOrderEvents(const std::string &coreName, std::vector<MergeInfo> &instrs,
        std::vector<nlohmann::json> &coreJson);
    void AddCoreNameOrder(const std::string &coreName);
    uint32_t ExtraNumAfterKey(const std::string &str, const std::string &key);
    bool AddScalarHeadEvents(const MergeInfo &instr, const std::string &groupId, const Event &event, std::vector<nlohmann::json> &json) const;
    bool AddScalarHeadEvents(const SetWaitFlag &flag, const std::string &groupId, std::vector<nlohmann::json> &json) const;
    bool GetIntraMatchCoreInfo(IntraFlag &intraFlag);
    // intra-block sync
    void CollectIntraBlockFlowEvents();
    bool IsIntraBlockInstr(const std::string &name);
    std::pair<std::string, std::string> SplitCoreName(const std::string &coreName);
    void AddIntraBlockFlow(const MergeInfo &setInstr, const MergeInfo &waitInstr,
        const std::string &setCoreName, const std::string &waitCoreName,
        int flowId);
    void AddFlag(const MergeInfo &instr, const std::string &pid, const std::string &id);
    std::string waitFlagName_;
    std::string setFlagName_;
    std::mutex timeLineLock_;
    std::vector<nlohmann::json> coresJsonList_;
    std::vector<nlohmann::json> laneJsonList_;
    Pc2CodeMap& pc2code_;

    // recordIntraSetFlag_[{coreId, subcore}][{baseName, syncId}] = SET instrs , false, bool记录当前指令是否参与连线
    std::map<std::pair<std::string, std::string>,
        std::map<std::pair<std::string, int>, std::vector<std::pair<MergeInfo, bool>>>>
        recordIntraSetFlag_;

    // recordIntraWaitFlag_[{coreId, subcore}][{baseName, syncId}] = WAIT instrs, false, bool记录当前指令是否参与连线
    std::map<std::pair<std::string, std::string>,
        std::map<std::pair<std::string, int>, std::vector<std::pair<MergeInfo, bool>>>>
        recordIntraWaitFlag_;
};
}
}

#endif // MSOPT_SINGLE_WHOLE_TIME_LINE_H
