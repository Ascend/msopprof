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

#include "data_bean.h"
#include "securec.h"

using namespace std;
namespace Profiling {

void DecodeStarsStreamAndTaskId(ChipProductType chip, uint16_t rawStreamId, uint16_t rawTaskId, uint16_t &streamId,
    uint32_t &taskId, bool streamExpand, uint16_t sqeType) {
    // A5 / A6：参考 msprof Chip6PmuParseItem / AcsqLogParseItem_V6 / set_unique_task_id，
    // 硬件 PMU/ACSQ 记录无 streamId 字段（置 INVALID_STREAM_ID），原 streamId(低16位) 与 taskId(高16位) 合并为 32 位唯一 taskId。
    if (IsChipSeriesTypeValid(chip, ChipProductType::ASCEND950_SERIES) ||
        IsChipSeriesTypeValid(chip, ChipProductType::ASCEND960_SERIES)) {
        constexpr uint32_t taskHighShift = 16;
        streamId = INVALID_STREAM_ID;
        taskId = (static_cast<uint32_t>(rawTaskId) << taskHighShift) | static_cast<uint32_t>(rawStreamId);
        return;
    }

    // A2 / A3（STARS V4）：严格对齐 msprof StarsCommon::GetStreamId / GetTaskId
    constexpr uint16_t streamLowMod = 1u << 11;
    constexpr uint16_t streamBit12Mask = 0x1000;
    constexpr uint16_t streamBit13Mask = 0x2000;
    constexpr uint16_t streamBit15Mask = 0x8000;
    constexpr uint16_t taskLowMask = 0x1FFF;
    constexpr uint16_t streamHighMask = 0xE000;
    constexpr uint16_t commonLowMask = 0x0FFF;
    constexpr uint16_t commonHighMask = 0xF000;
    constexpr uint16_t expandingLowMask = 0x7FFF;

    if (streamExpand) {
        const bool isNoSwapSqe = (sqeType == PLACE_HOLDER_SQE || sqeType == EVENT_RECORD_SQE);
        if (isNoSwapSqe || (rawStreamId & streamBit15Mask) == 0) {
            streamId = rawStreamId & expandingLowMask;
            taskId = rawTaskId;
        } else {
            streamId = rawTaskId & expandingLowMask;
            taskId = (rawTaskId & streamBit15Mask) | (rawStreamId & expandingLowMask);
        }
        return;
    }

    if ((rawStreamId & streamBit12Mask) != 0) {
        taskId = (rawTaskId & taskLowMask) | (rawStreamId & streamHighMask);
        streamId = rawStreamId % streamLowMod;
    } else if ((rawStreamId & streamBit13Mask) != 0) {
        taskId = (rawTaskId & commonHighMask) | (rawStreamId & commonLowMask);
        streamId = (rawTaskId & commonLowMask) % streamLowMod;
    } else {
        taskId = rawTaskId;
        streamId = rawStreamId % streamLowMod;
    }
}

FftsBlockBean::FftsBlockBean(const ChipProductType &chip, const vector<char> &bin, bool streamExpand) {
    if (IsChipSeriesTypeValid(chip, ChipProductType::ASCEND950_SERIES)) {
        InitA5(bin);
    } else if (IsChipSeriesTypeValid(chip, ChipProductType::ASCEND960_SERIES)) {
        InitA6(bin);
    } else {
        InitA2(chip, bin, streamExpand);
    }
}

void FftsBlockBean::InitA6(const vector<char> &bin)
{
    if (memcpy_s(&fftsConstructA6_, sizeof(fftsConstructA6_), bin.data(), bin.size()) != EOK) {
        return;
    }
    constexpr uint16_t blockIdIndex = 1;
    constexpr uint16_t coreInfoIndex = 2;
    constexpr uint16_t subBlockIdIndex = 3;
    constexpr uint16_t coreIdOffset = 8;
    constexpr uint16_t coreIdAndOperation = 0xff;
    constexpr uint16_t coreTypeAndOperation = 1;
    constexpr uint16_t totalCyclesIndex = 0;
    constexpr uint16_t pmuBeginIndex = 1;
    constexpr uint16_t pmuTotalNum = 10;
    constexpr uint16_t startTimeIndex = pmuBeginIndex + pmuTotalNum;
    constexpr uint16_t endTimeIndex = startTimeIndex + 1;
    constexpr uint16_t funcTypeMask = 0x3f;
    constexpr uint16_t funcTypeIndex = 0;
    constexpr uint16_t streamIdIndex = 2;
    constexpr uint16_t taskIdIndex = 3;

    fftsBlockData_.funcType = fftsConstructA6_.shortNums1[funcTypeIndex] & funcTypeMask;
    fftsBlockData_.blockId = fftsConstructA6_.shortNums2[blockIdIndex];
    fftsBlockData_.subBlockId = fftsConstructA6_.shortNums2[subBlockIdIndex];
    fftsBlockData_.coreId = (fftsConstructA6_.shortNums2[coreInfoIndex] >> coreIdOffset) & coreIdAndOperation;
    fftsBlockData_.coreType = fftsConstructA6_.shortNums2[coreInfoIndex] & coreTypeAndOperation;
    fftsBlockData_.totalCycles = fftsConstructA6_.longlongNums1[totalCyclesIndex];
    DecodeStarsStreamAndTaskId(ChipProductType::ASCEND960_SERIES,
        fftsConstructA6_.shortNums1[streamIdIndex], fftsConstructA6_.shortNums1[taskIdIndex],
        fftsBlockData_.streamId, fftsBlockData_.taskId);
    for (uint16_t i = pmuBeginIndex; i < pmuBeginIndex + pmuTotalNum; i++) {
        fftsBlockData_.pmuValues.emplace_back(fftsConstructA6_.longlongNums2[i]);
    }
    fftsBlockData_.startSystemTime = fftsConstructA6_.longlongNums2[startTimeIndex];
    fftsBlockData_.endSystemTime = fftsConstructA6_.longlongNums2[endTimeIndex];
}

void FftsBlockBean::InitA5(const vector<char> &bin)
{
    if (memcpy_s(&fftsConstructA5_, sizeof(fftsConstructA5_), &bin[0], bin.size()) != EOK) {
        return;
    }
    constexpr uint16_t blockIdIndex = 1;
    constexpr uint16_t subBlockIdIndex = 0;
    constexpr uint16_t typeIndex = 2;
    constexpr uint16_t coreIdOffset = 8;
    constexpr uint16_t coreIdAndOperation = 0xff;
    constexpr uint16_t coreTypeAndOperation = 1;
    constexpr uint16_t totalCyclesIndex = 0;
    constexpr uint16_t pmuBeginIndex = 0;
    constexpr uint16_t pmuTotalNum = 10;
    constexpr uint16_t startTimeIndex = 10;
    constexpr uint16_t endTimeIndex = 11;
    constexpr uint16_t funcTypeMask = 0x3f;
    constexpr uint16_t funcTypeIndex = 0;
    constexpr uint16_t streamIdIndex = 2;
    constexpr uint16_t taskIdIndex = 3;
    fftsBlockData_.funcType = fftsConstructA5_.shortNums1[funcTypeIndex] & funcTypeMask;
    fftsBlockData_.blockId = fftsConstructA5_.shortNums3[blockIdIndex];
    fftsBlockData_.subBlockId = fftsConstructA5_.shortNums3[subBlockIdIndex];
    fftsBlockData_.coreId = (fftsConstructA5_.shortNums2[typeIndex] >> coreIdOffset) & coreIdAndOperation;
    fftsBlockData_.coreType = fftsConstructA5_.shortNums2[typeIndex] & coreTypeAndOperation;
    fftsBlockData_.totalCycles = fftsConstructA5_.longlongNums1[totalCyclesIndex];
    DecodeStarsStreamAndTaskId(ChipProductType::ASCEND950_SERIES, fftsConstructA5_.shortNums1[streamIdIndex],
        fftsConstructA5_.shortNums1[taskIdIndex], fftsBlockData_.streamId, fftsBlockData_.taskId);
    for (uint16_t i = pmuBeginIndex; i < pmuBeginIndex + pmuTotalNum; i++) {
        fftsBlockData_.pmuValues.emplace_back(fftsConstructA5_.longlongNums2[i]);
    }
    fftsBlockData_.startSystemTime = fftsConstructA5_.longlongNums2[startTimeIndex];
    fftsBlockData_.endSystemTime = fftsConstructA5_.longlongNums2[endTimeIndex];
}

void FftsBlockBean::InitA2(const ChipProductType &chip, const vector<char> &bin, bool streamExpand) {
    if (memcpy_s(&fftsConstruct_, sizeof(fftsConstruct_), &bin[0], bin.size()) != EOK) {
        return;
    }
    constexpr uint16_t blockIdIndex = 1;
    constexpr uint16_t subBlockIdIndex = 0;
    constexpr uint16_t typeIndex = 2;
    constexpr uint16_t coreIdOffset = 1;
    constexpr uint16_t coreIdAndOperation = 0x7f;
    constexpr uint16_t coreTypeAndOperation = 1;
    constexpr uint16_t totalCyclesIndex = 0;
    constexpr uint16_t pmuBeginIndex = 2;
    constexpr uint16_t pmuTotalNum = 8;
    constexpr uint16_t startTimeIndex = 10;
    constexpr uint16_t endTimeIndex = 11;
    constexpr uint16_t streamIdIndex = 2;
    constexpr uint16_t taskIdIndex = 3;
    fftsBlockData_.blockId = fftsConstruct_.shortNums3[blockIdIndex];
    fftsBlockData_.subBlockId = fftsConstruct_.shortNums3[subBlockIdIndex];
    fftsBlockData_.coreId = (fftsConstruct_.shortNums2[typeIndex] >> coreIdOffset) & coreIdAndOperation;
    fftsBlockData_.coreType = fftsConstruct_.shortNums2[typeIndex] & coreTypeAndOperation;
    DecodeStarsStreamAndTaskId(chip, fftsConstruct_.shortNums1[streamIdIndex], fftsConstruct_.shortNums1[taskIdIndex],
        fftsBlockData_.streamId, fftsBlockData_.taskId, streamExpand);
    fftsBlockData_.totalCycles = fftsConstruct_.longlongNums2[totalCyclesIndex];
    for (uint16_t i = pmuBeginIndex; i < pmuBeginIndex + pmuTotalNum; i++) {
        fftsBlockData_.pmuValues.emplace_back(fftsConstruct_.longlongNums2[i]);
    }
    fftsBlockData_.startSystemTime = fftsConstruct_.longlongNums2[startTimeIndex];
    fftsBlockData_.endSystemTime = fftsConstruct_.longlongNums2[endTimeIndex];
}

SplitBlockPmuData FftsBlockBean::GetBlockData(const vector<uint16_t> &aicEvents,
                                              const vector<uint16_t> &aivEvents) const
{
    PmuEventValueMapType pmuEventValueMap = {};
    vector<uint64_t> pmuValues = GetPmuValues();
    string blockType = Common::OpType::VECTOR;
    vector<uint16_t> events = aivEvents;
    if (GetCoreType() == 0) {
        events = aicEvents;
        blockType = Common::OpType::CUBE;
    }
    for (size_t i = 0; i < events.size(); i++) {
        pmuEventValueMap[events[i]] = pmuValues[i];
    }
    return {pmuEventValueMap, blockType, GetTotalCycles(), GetBlockId(), blockType + to_string(GetSubBlockId()),
            GetCoreId(), GetStartSystemTime(), GetEndSystemTime()};
}

Common::TimeType CommonGetTimeType(uint16_t funcType)
{
    if (funcType == 0) {
        return Common::TimeType::START;
    } else if (funcType == 1) {
        return Common::TimeType::END;
    }
    return Common::TimeType::OTHERS;
}

AcsqBean::AcsqBean(const ChipProductType &chip, const vector<char> &bin, bool streamExpand) {
    constexpr uint16_t typeIndex = 0;
    constexpr uint16_t streamIdIndex = 2;
    constexpr uint16_t taskIdIndex = 3;
    constexpr uint16_t taskTypeOffset = 10;
    constexpr uint16_t funcTypeAndOperation = 63;
    constexpr uint16_t systemTimeIndex = 0;
    // A6 duration records use the shared 32-byte task layout.
    if (IsChipSeriesTypeValid(chip, ChipProductType::ASCEND950_SERIES) ||
        IsChipSeriesTypeValid(chip, ChipProductType::ASCEND960_SERIES)) {
        if (memcpy_s(&acsqA5Construct_, sizeof(acsqA5Construct_), &bin[0], bin.size()) != EOK) {
            return;
        }
        acsqData_.taskType = acsqA5Construct_.shortNums1[typeIndex] >> taskTypeOffset;
        acsqData_.funcType = acsqA5Construct_.shortNums1[typeIndex] & funcTypeAndOperation;
        acsqData_.systemTime = acsqA5Construct_.longlongNums[systemTimeIndex];
        DecodeStarsStreamAndTaskId(chip, acsqA5Construct_.shortNums1[streamIdIndex],
            acsqA5Construct_.shortNums1[taskIdIndex], acsqData_.streamId, acsqData_.taskId, streamExpand,
            acsqData_.taskType);
    } else {
        if (memcpy_s(&acsqConstruct_, sizeof(acsqConstruct_), &bin[0], bin.size()) != EOK) {
            return;
        }
        acsqData_.taskType = acsqConstruct_.shortNums1[typeIndex] >> taskTypeOffset;
        acsqData_.funcType = acsqConstruct_.shortNums1[typeIndex] & funcTypeAndOperation;
        acsqData_.systemTime = acsqConstruct_.longlongNums[systemTimeIndex];
        DecodeStarsStreamAndTaskId(chip, acsqConstruct_.shortNums1[streamIdIndex],
            acsqConstruct_.shortNums1[taskIdIndex], acsqData_.streamId, acsqData_.taskId, streamExpand,
            acsqData_.taskType);
    }
}

uint16_t AcsqBean::GetTaskType() const
{
    return acsqData_.taskType;
}

Common::TimeType AcsqBean::GetTimeType() const
{
    return CommonGetTimeType(acsqData_.funcType);
}

uint16_t AcsqBean::GetStreamId() const
{
    return acsqData_.streamId;
}

uint32_t AcsqBean::GetTaskId() const { return acsqData_.taskId; }

uint64_t AcsqBean::GetSystemTime() const
{
    return acsqData_.systemTime;
}

AiCoreBean::AiCoreBean(const vector<char> &bin)
{
    constexpr uint16_t totalCyclesIndex = 0;
    constexpr uint16_t pmuBeginIndex = 2;
    constexpr uint16_t pmuTotalNum = 8;
    if (memcpy_s(&aiCoreConstruct_, sizeof(aiCoreConstruct_),
                 &bin[0], bin.size()) != EOK) {
        return;
    }

    aiCoreData_.totalCycles = aiCoreConstruct_.longlongNums[totalCyclesIndex];
    for (uint16_t i = pmuBeginIndex; i < pmuBeginIndex + pmuTotalNum; i++) {
        aiCoreData_.pmuValues.emplace_back(aiCoreConstruct_.longlongNums[i]);
    }
}

SplitBlockPmuData AiCoreBean::GetAiCoreData(const vector<uint16_t> &events) const
{
    PmuEventValueMapType pmuEventValueMap = {};
    vector<uint64_t> pmuValues = GetPmuValues();
    for (size_t i = 0; i < events.size(); i++) {
        pmuEventValueMap[events[i]] = pmuValues[i];
    }
    return {pmuEventValueMap,
            Common::OpType::CUBE,
            GetTotalCycles()};
}

uint64_t AiCoreBean::GetTotalCycles() const
{
    return aiCoreData_.totalCycles;
}

vector<uint64_t> AiCoreBean::GetPmuValues() const
{
    return aiCoreData_.pmuValues;
}

L2CacheBean::L2CacheBean(const vector<char> &bin)
{
    constexpr uint16_t pmuBeginIndex = 0;
    constexpr uint16_t pmuTotalNum = 8;
    if (memcpy_s(&l2CacheConstruct_, sizeof(l2CacheConstruct_),
                 &bin[0], bin.size()) != EOK) {
        return;
    }

    for (uint16_t i = pmuBeginIndex; i < pmuBeginIndex + pmuTotalNum; i++) {
        l2CacheData_.pmuValues.emplace_back(l2CacheConstruct_.longlongNums[i]);
    }
}

SplitBlockPmuData L2CacheBean::GetL2CacheData(const vector<uint16_t> &events) const
{
    PmuEventValueMapType pmuEventValueMap = {};
    vector<uint64_t> pmuValues = GetPmuValues();
    for (size_t i = 0; i < events.size(); i++) {
        pmuEventValueMap[events[i]] = pmuValues[i];
    }
    return {pmuEventValueMap, Common::OpType::CUBE};
}

HwtsBean::HwtsBean(const vector<char> &bin)
{
    constexpr uint16_t typeIndex = 0;
    constexpr uint16_t funcTypeAndOperation = 7;
    constexpr uint16_t systemTimeIndex = 0;
    if (memcpy_s(&hwtsConstruct_, sizeof(hwtsConstruct_),
                 &bin[0], bin.size()) != EOK) {
        return;
    }
    hwtsData_.funcType = hwtsConstruct_.charNums[typeIndex] & funcTypeAndOperation;
    hwtsData_.systemTime = hwtsConstruct_.longlongNums[systemTimeIndex];
}

vector<uint64_t> L2CacheBean::GetPmuValues() const
{
    return l2CacheData_.pmuValues;
}

Common::TimeType HwtsBean::GetTimeType() const
{
    return CommonGetTimeType(hwtsData_.funcType);
}

uint64_t HwtsBean::GetSystemTime() const
{
    return hwtsData_.systemTime;
}
}
