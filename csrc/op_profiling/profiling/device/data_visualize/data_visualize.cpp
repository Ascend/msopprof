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

#include "data_visualize.h"

#include "json.hpp"
#include "log.h"
#include "common/visualize.h"
#include "roofline.h"
#include "warp_timeline_visualize.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Common;
using namespace Profiling;

namespace Visualize {
namespace {
// 拆泳道流水的落盘文件名(dump目录下),trace.json始终保持原始流水
constexpr const char *LANE_SPLIT_TRACE_FILE = "trace_sep.json";

long double PerfettoNanoseconds(const nlohmann::json &value) {
    constexpr int NS_PER_US = 1000;
    const auto us = value.get<double>();
    // Perfetto scales integral microseconds exactly and rounds fractional microseconds after a double multiply.
    return us == std::trunc(us) ? value.get<long double>() * NS_PER_US : std::round(us * NS_PER_US);
}

struct CrossingInterval {
    CrossingInterval(size_t index, const nlohmann::json &ts, const nlohmann::json &dur)
        : eventIndex(index), start(ts.get<double>()), end(start + dur.get<double>()), startNs(PerfettoNanoseconds(ts)),
          endNs(startNs + PerfettoNanoseconds(dur)) {}

    size_t eventIndex;
    double start;
    double end;
    long double startNs;
    long double endNs;
    size_t lane = 0;
};

bool HasTraceEvents(const nlohmann::json &traceJson) {
    return traceJson.contains("traceEvents") && traceJson["traceEvents"].is_array() &&
        !traceJson["traceEvents"].empty();
}

double GetTraceMinTs(const nlohmann::json &traceJson) {
    if (!HasTraceEvents(traceJson)) {
        return 0.0;
    }
    bool hasTs = false;
    double minTs = 0.0;
    for (const auto &event : traceJson["traceEvents"]) {
        if (!event.contains("ts") || !event["ts"].is_number()) {
            continue;
        }
        double ts = event["ts"].get<double>();
        if (!hasTs || ts < minTs) {
            minTs = ts;
            hasTs = true;
        }
    }
    return hasTs ? minTs : 0.0;
}

struct TraceTrack {
    std::vector<CrossingInterval> intervals;
    std::vector<size_t> otherEvents;
    double sortIndex = 0;
    size_t laneCount = 1;
};

struct ProcessTracks {
    std::map<nlohmann::json, TraceTrack> tracks;
    std::set<nlohmann::json> usedTids;
};

using LaneSortKeys = std::map<nlohmann::json, std::pair<std::string, size_t>>;

template <typename Time> struct ActiveEnds {
    // The prefix holds earlier starts, outermost first. The suffix holds slices sharing lastStart.
    std::vector<Time> ends;
    Time lastStart = 0;
    size_t parentCount = 0;

    bool CanFit(Time start, Time end) {
        if (start != lastStart) {
            // Slices with the same start can nest in any input order. Put the shortest one on top.
            std::sort(ends.begin() + parentCount, ends.end(), std::greater<Time>());
            while (!ends.empty() && ends.back() <= start) {
                ends.pop_back();
            }
            parentCount = ends.size();
            lastStart = start;
        }
        // Only a slice that started earlier can partially cross this one.
        return parentCount == 0 || end <= ends[parentCount - 1];
    }
};

size_t AssignLanes(std::vector<CrossingInterval> &intervals) {
    std::stable_sort(intervals.begin(), intervals.end(), [](const CrossingInterval &a, const CrossingInterval &b) {
        if (a.start != b.start) {
            return a.start < b.start;
        }
        return a.startNs == b.startNs ? a.end > b.end : a.startNs < b.startNs;
    });
    struct Lane {
        ActiveEnds<double> raw;
        ActiveEnds<long double> ns;
    };
    std::vector<Lane> lanes(1);
    for (auto &interval : intervals) {
        for (size_t lane = 0;; ++lane) {
            if (lane == lanes.size()) {
                lanes.emplace_back();
            }
            auto &active = lanes[lane];
            if (active.raw.CanFit(interval.start, interval.end) && active.ns.CanFit(interval.startNs, interval.endNs)) {
                active.raw.ends.push_back(interval.end);
                active.ns.ends.push_back(interval.endNs);
                interval.lane = lane;
                break;
            }
        }
    }
    return lanes.size();
}

std::vector<nlohmann::json> GetLaneTids(
    const nlohmann::json &tid, size_t laneCount, std::set<nlohmann::json> &usedTids, LaneSortKeys &laneSortKeys) {
    if (laneCount == 1) {
        return {tid};
    }
    const std::string base = tid.is_string() ? tid.get<std::string>() : tid.dump();
    std::vector<nlohmann::json> tids;
    for (size_t suffix = 1; tids.size() < laneCount; ++suffix) {
        std::string name = base + "_" + std::to_string(suffix);
        if (usedTids.insert(name).second) {
            tids.emplace_back(std::move(name));
            laneSortKeys.emplace(tids.back(), std::make_pair(base, suffix));
        }
    }
    return tids;
}

void SplitTrack(nlohmann::json &events, const nlohmann::json &pid, const TraceTrack &track,
    const std::vector<nlohmann::json> &tids, size_t firstSortIndex) {
    for (const auto &interval : track.intervals) {
        events[interval.eventIndex]["tid"] = tids[interval.lane];
    }
    bool hasSortIndex = false;
    for (const size_t index : track.otherEvents) {
        events[index]["tid"] = tids.front();
        if (events[index].value("ph", "") != "M") {
            continue;
        }
        const bool isSortIndex = events[index].value("name", "") == "thread_sort_index";
        if (isSortIndex) {
            hasSortIndex = true;
            events[index]["args"]["sort_index"] = firstSortIndex;
        } else if (tids.size() > 1) {
            events[index]["args"]["name"] = tids.front();
        }
        for (size_t lane = 1; lane < tids.size(); ++lane) {
            auto metadata = events[index];
            metadata["tid"] = tids[lane];
            if (isSortIndex) {
                metadata["args"]["sort_index"] = firstSortIndex + lane;
            } else {
                metadata["args"]["name"] = tids[lane];
            }
            events.push_back(std::move(metadata));
        }
    }
    if (!hasSortIndex) {
        for (size_t lane = 0; lane < tids.size(); ++lane) {
            events.push_back({{"ph", "M"}, {"name", "thread_sort_index"}, {"pid", pid}, {"tid", tids[lane]},
                {"args", {{"sort_index", firstSortIndex + lane}}}});
        }
    }
}

void SplitProcessTracks(
    nlohmann::json &events, const nlohmann::json &pid, ProcessTracks &process, LaneSortKeys &laneSortKeys) {
    std::multimap<double, nlohmann::json> trackOrder;
    bool hasSplit = false;
    for (auto &entry : process.tracks) {
        auto &track = entry.second;
        track.laneCount = AssignLanes(track.intervals);
        hasSplit = hasSplit || track.laneCount > 1;
        trackOrder.emplace(track.sortIndex, entry.first);
    }
    if (!hasSplit) {
        return;
    }
    // Keep the input's explicit track order and give each pipe a contiguous range of display indices.
    size_t nextSortIndex = 0;
    for (const auto &entry : trackOrder) {
        const auto &track = process.tracks.at(entry.second);
        const auto tids = GetLaneTids(entry.second, track.laneCount, process.usedTids, laneSortKeys);
        SplitTrack(events, pid, track, tids, nextSortIndex);
        nextSortIndex += tids.size();
    }
}

void OrderLaneMetadata(nlohmann::json &events, const LaneSortKeys &laneSortKeys) {
    if (laneSortKeys.empty()) {
        return;
    }
    // Older Perfetto versions display string tids in the order they first appear anywhere in the trace.
    // Declare split lanes by pipe and numeric suffix before the instructions, including lanes first used on later cores.
    auto &records = events.get_ref<nlohmann::json::array_t &>();
    const auto firstEvent = std::stable_partition(records.begin(), records.end(), [&](const nlohmann::json &event) {
        return event.contains("tid") && event.value("ph", "") == "M" &&
            event.value("name", "") == "thread_sort_index" && laneSortKeys.count(event["tid"]) != 0;
    });
    std::stable_sort(records.begin(), firstEvent, [&](const nlohmann::json &a, const nlohmann::json &b) {
        return laneSortKeys.at(a["tid"]) < laneSortKeys.at(b["tid"]);
    });
}
}

void DataVisualize::GenerateVisualizeData(Parse::DataCenter &dataCenter, const std::string &outputPath,
                                          const Common::ProfMetricsAbilityConfig &metrics) {
    GenerateAllVisualizeData(dataCenter, outputPath, metrics);
    CleanupAndLog(dataCenter, outputPath);
}

void DataVisualize::MergeTraceJson(nlohmann::json &dst, nlohmann::json src) {
    if (!HasTraceEvents(src)) {
        return;
    }
    if (!HasTraceEvents(dst)) {
        dst = std::move(src);
        return;
    }
    for (auto &event : src["traceEvents"]) {
        dst["traceEvents"].emplace_back(std::move(event));
    }
}

void DataVisualize::NormalizeCrossingTimeline(nlohmann::json &traceEvents) {
    std::map<nlohmann::json, ProcessTracks> processes;
    for (size_t index = 0; index < traceEvents.size(); ++index) {
        const auto &event = traceEvents[index];
        if (!event.contains("pid") || !event.contains("tid")) {
            continue;
        }
        auto &process = processes[event["pid"]];
        const auto &tid = event["tid"];
        process.usedTids.insert(tid);
        const auto phase = event.value("ph", "");
        if (phase == "X" && event.contains("ts") && event["ts"].is_number() && event.contains("dur") &&
            event["dur"].is_number() && event["dur"].get<double>() > 0) {
            process.tracks[tid].intervals.emplace_back(index, event["ts"], event["dur"]);
        } else if (phase != "M" || event.value("name", "") == "thread_name" ||
            event.value("name", "") == "thread_sort_index") {
            auto &track = process.tracks[tid];
            track.otherEvents.push_back(index);
            if (phase == "M" && event.value("name", "") == "thread_sort_index") {
                const auto args = event.find("args");
                if (args != event.end() && args->contains("sort_index") && (*args)["sort_index"].is_number()) {
                    track.sortIndex = (*args)["sort_index"].get<double>();
                }
            }
        }
    }
    LaneSortKeys laneSortKeys;
    for (auto &process : processes) {
        SplitProcessTracks(traceEvents, process.first, process.second, laneSortKeys);
    }
    OrderLaneMetadata(traceEvents, laneSortKeys);
}

void DataVisualize::WriteLaneSplitTraceJson(const std::string &outputPath, nlohmann::json laneSplitJson) {
    NormalizeCrossingTimeline(laneSplitJson["traceEvents"]);
    const std::string dumpPath = Utility::JoinPath({outputPath, "dump"});
    if (!Utility::IsExist(dumpPath) && !Utility::MkdirRecusively(dumpPath)) {
        Utility::LogWarn("Create %s failed, skip lane split trace", dumpPath.c_str());
        return;
    }
    const std::string laneSplitPath = Utility::JoinPath({dumpPath, LANE_SPLIT_TRACE_FILE});
    if (!Utility::WriteFileByStream(laneSplitPath, laneSplitJson)) {
        Utility::LogWarn("Generate %s failed", laneSplitPath.c_str());
        return;
    }
    Utility::LogInfo("Lane split timeline saved in %s", laneSplitPath.c_str());
}

void DataVisualize::GenerateAllVisualizeData(Profiling::Parse::DataCenter &dataCenter, const std::string &outputPath,
    const Common::ProfMetricsAbilityConfig &metrics) {
    using VT = Utility::VisualizeType;
    opBasicInfo_->OpBasicInfoToJson();
    Utility::Visualize::WriteBin<VT::OP_BASIC_INFO>(outputPath, opBasicInfo_->opBasicFileJson_);

    std::shared_ptr<Parse::ComputeLoadInfo> computeLoadInfoPtr = dataCenter.GetDbPtr<Parse::ComputeLoadInfo>();
    if (computeLoadInfoPtr != nullptr) {
        Utility::Visualize::WriteBin<VT::COMPUTE_LOAD_FIGURE>(outputPath, computeLoadInfoPtr->figure);
        Utility::Visualize::WriteBin<VT::COMPUTE_LOAD_TABLE>(outputPath, computeLoadInfoPtr->table);
    } else {
        Utility::LogDebug("computeLoadInfoPtr is null, skipping writing compute load data");
    }

    storageAccess_->StorageAccessToJson(metrics.isKernelScale, metrics.isMemoryDetail);
    Utility::Visualize::WriteBin<VT::STORAGE_ACCESS_HEAT_MAP>(outputPath,
                                                              storageAccess_->GetStorageAccessHeatMap());
    Utility::Visualize::WriteBin<VT::STORAGE_ACCESS_TABLE>(outputPath,
                                                           storageAccess_->GetStorageAccessTable());

    if (metrics.occupancyEnable) {
        nlohmann::json occupancyMapJson;
        if (occupancy_->GetOccupancyMap(occupancyMapJson)) {
            Utility::Visualize::WriteBin<VT::OCCUPANCY_MAP>(outputPath, occupancyMapJson);
        }
    }

    if (metrics.roofline) {
        auto res = storageAccess_->GetPipeLineRatio();
        for (auto &pair : res) {
            roofLine_->SetPipeLineRatio(pair.first, pair.second);
        }
        roofLine_->RoofLineToJson();
        Utility::Visualize::WriteBin<VT::ROOF_LINE>(outputPath, roofLine_->visualRoofLineJson_);
    }

    GenerateTimeline(outputPath, metrics);
    if (metrics.isMemoryDetail && cachelineHeatMapParser_->ToJson(outputPath)) {
        auto cacheJson = cachelineHeatMapParser_->GetCacheLineHeatMapJson();
        Utility::Visualize::WriteBin<VT::CACHELINE_HEAT_MAP>(outputPath, cacheJson);
    }
}

void DataVisualize::GenerateTimeline(const std::string &outputPath, const Common::ProfMetricsAbilityConfig &metrics) {
    // 仅通算、pipe或instr流水图做多算子合并
    mergeTimelineData_ = {};
    if ((metrics.pipeTimelineEnable || metrics.instrTimelineEnable) && biuTimeline_->TimelineToJson(outputPath)) {
        mergeTimelineData_.timelineJson = biuTimeline_->GetTimelineJson();
        mergeTimelineData_.minCycle = 0;
    } else if (timelineParser_->TimelineToJson(outputPath)) {
        mergeTimelineData_.timelineJson = timelineParser_->GetTimelineJson();
        mergeTimelineData_.minCycle = timelineParser_->GetMinCycle();
        mergeTimelineData_.isCommunication = true;
    }
    // mergeTimelineData_保持原始流水不做拆泳道处理,供trace.json与多算子合并使用
    nlohmann::json traceJson = mergeTimelineData_.timelineJson;
    // warp timeline 要放在最后插入，会取 traceJson 中的最小时间戳作为对齐时间戳
    WarpTimelineVisualize warpTimelineVisualize;
    if (warpTimelineVisualize.TimelineToJson(outputPath, GetTraceMinTs(traceJson), opBasicInfo_->GetSoc())) {
        MergeTraceJson(traceJson, warpTimelineVisualize.GetTimelineJson());
    }
    if (HasTraceEvents(traceJson)) {
        std::string tracePath = Utility::JoinPath({outputPath, "trace.json"});
        if (!Utility::WriteFileByStream(tracePath, traceJson)) {
            Utility::LogWarn("Generate %s failed", tracePath.c_str());
        }
        Utility::Visualize::WriteBin<Utility::VisualizeType::TRACE>(outputPath, traceJson);
        // 拆泳道版本单独落盘到dump目录,不影响原始trace.json
        WriteLaneSplitTraceJson(outputPath, std::move(traceJson));
    }
}

void DataVisualize::CleanupAndLog(Profiling::Parse::DataCenter &dataCenter, const std::string &outputPath) {
    occupancy_->ClearOccupancyJson();
    opBasicInfo_->ClearOpBasicFileJson();
    storageAccess_->ClearStorageAccessJson();
    roofLine_->ClearRoofLineJson();
    dataCenter.DataTableUnRegister({typeid(Parse::ComputeLoadInfo)});
    Utility::LogDebug("Profiling file [%s] saved in %s.", outputPath.c_str(), Utility::VISUALIZE_DATA_BIN);
}

}
