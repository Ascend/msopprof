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

#ifndef __MSOPPROF_DATA_VISUALIZE_H__
#define __MSOPPROF_DATA_VISUALIZE_H__

#include <string>
#include <map>
#include "json.hpp"
#include "profiling/device/data_parse/pmu_calculate.h"
#include "common/prof_args.h"
#include "filesystem.h"
#include "basic_op_and_pmu.h"
#include "biu_timeline.h"
#include "data_visualize_const.h"
#include "storage_access.h"
#include "roofline.h"
#include "occupancy.h"
#include "timeline_parser/mc2_timeline_parser.h"
#include "timeline_parser/lccl_timeline_parser.h"
#include "cacheline_heat_map.h"
#include "parse/data_calculator/compute_load_calculator.h"

namespace Visualize {
struct DataVisualizePtr {
    std::shared_ptr<OpBasicInfo> &opBasicInfo;
    std::unique_ptr<StorageAccess> &storageAccess;
    std::unique_ptr<Occupancy> &occupancy;
    std::unique_ptr<RoofLine> &roofLine;
    std::unique_ptr<TimelineParser> &timelineParser;
    std::unique_ptr<BiuTimeline> &biuTimeline;
    std::unique_ptr<CachelineHeatMap> &cachelineHeatMapParser;
};

class DataVisualize {
public:
    explicit DataVisualize(DataVisualizePtr ptr)
        : opBasicInfo_(ptr.opBasicInfo),
          storageAccess_(ptr.storageAccess),
          occupancy_(ptr.occupancy),
          roofLine_(ptr.roofLine),
          timelineParser_(ptr.timelineParser),
          biuTimeline_(ptr.biuTimeline),
          cachelineHeatMapParser_(ptr.cachelineHeatMapParser)
    {}

    void GenerateVisualizeData(Profiling::Parse::DataCenter &dataCenter, const std::string &outputPath,
                               const Common::ProfMetricsAbilityConfig &metrics);
    void GenerateAllVisualizeData(Profiling::Parse::DataCenter &dataCenter, const std::string &outputPath,
                               const Common::ProfMetricsAbilityConfig &metrics);
    void CleanupAndLog(Profiling::Parse::DataCenter &dataCenter, const std::string &outputPath);
    const MergeTimelineData &GetMergeTimelineData() const { return mergeTimelineData_; }

private:
    void GenerateTimeline(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics);
    static void MergeTraceJson(nlohmann::json &dst, nlohmann::json src);
    // 将同轨道部分重叠的完整事件拆到独立泳道
    static void NormalizeCrossingTimeline(nlohmann::json &traceEvents);
    // 保持trace.json为原始流水,拆泳道版本单独落盘到dump目录
    static void WriteLaneSplitTraceJson(const std::string &outputPath, nlohmann::json laneSplitJson);

    std::shared_ptr<OpBasicInfo> &opBasicInfo_;
    std::unique_ptr<StorageAccess> &storageAccess_;
    std::unique_ptr<Occupancy> &occupancy_;
    std::unique_ptr<RoofLine> &roofLine_;
    std::unique_ptr<TimelineParser> &timelineParser_;
    std::unique_ptr<BiuTimeline> &biuTimeline_;
    std::unique_ptr<CachelineHeatMap> &cachelineHeatMapParser_;
    MergeTimelineData mergeTimelineData_;
};
} // namespace Visualize


#endif // __MSOPPROF_DATA_VISUALIZE_H__
