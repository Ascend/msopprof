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


#include "device_process_manager.h"
#include <algorithm>
#include "log.h"
#include "smart_pointer.h"

namespace ProfStub {
namespace {
constexpr size_t KERNEL_NAME_RESERVED = 72;
} // namespace

void DeviceProcessManager::KernelSelector::Reset(const Common::ProfConfig &cfg) {
    nameSet.clear();
    Utility::SplitString(cfg.kernelName_, '|', nameSet);
    selectors = cfg.kernelIdSelectors_;
    counts.clear();
    assigned.assign(selectors.size(), false);
}

bool DeviceProcessManager::KernelSelector::Match(
    const ProfDataPathConfig &req, const std::string &name, size_t clientId, std::vector<size_t> &matches) {
    if (selectors.empty()) {
        if (name.empty()) {
            return false;
        }
        if (nameSet.empty()) {
            return true;
        }
        const bool matched = std::any_of(
            nameSet.begin(), nameSet.end(), [&](const std::string &pat) { return Utility::StringMatch(name, pat); });
        if (!matched) {
            Utility::LogInfo("Kernel %s skipped: not selected via --kernel-name.", name.c_str());
        }
        return matched;
    }
    auto &deviceCounts = counts[{clientId, req.deviceId}];
    deviceCounts.resize(selectors.size());
    const uint32_t streamId = static_cast<uint32_t>(req.streamId);
    for (size_t i = 0; i < selectors.size(); ++i) {
        const auto &s = selectors[i];
        auto &count = deviceCounts[i];
        if ((s.ordinal != 0 && count >= s.ordinal) || !s.Matches(req.deviceId, streamId, name)) {
            continue;
        }
        if (s.ordinal == 0 || ++count == s.ordinal) {
            matches.push_back(i);
        }
    }
    return !matches.empty();
}

void DeviceProcessManager::KernelSelector::MarkAssigned(const std::vector<size_t> &matches) {
    for (size_t i : matches) {
        assigned[i] = true;
    }
}

bool DeviceProcessManager::KernelSelector::AllResolved(size_t clientId) const {
    if (selectors.empty()) {
        return false;
    }
    for (size_t i = 0; i < selectors.size(); ++i) {
        const auto &s = selectors[i];
        if (!s.hasDeviceId || s.ordinal == 0) {
            return false;
        }
        const auto it = counts.find({clientId, s.deviceId});
        const bool resolved =
            assigned[i] || (it != counts.end() && i < it->second.size() && it->second[i] >= s.ordinal);
        if (!resolved) {
            return false;
        }
    }
    return true;
}

void DeviceProcessManager::KernelSelector::Report() const {
    for (size_t i = 0; i < selectors.size(); ++i) {
        if (!assigned[i]) {
            Utility::LogInfo("Kernel ID %s: no matching launch.", selectors[i].Format().c_str());
        }
    }
}

std::string DeviceProcessManager::SamplePathAllocator::MakeSafeKernelDirName(const std::string &kernelName) const {
    // kernelName 由被调优进程经 socket 传入，属于外部输入，必须逐字节过滤后才能作为目录名：
    // '/' 和 '\\' 防目录穿越，控制字符兼防终端转义与回复行（path + "\n"）注入，
    // 名字整体为 "." 或 ".." 时整串替换，避免替换后仍指向当前/父目录。
    const bool dot = kernelName == "." || kernelName == "..";
    std::string safe = kernelName;
    for (char &ch : safe) {
        // 必须按 unsigned 比较：char 在本平台为 signed，UTF-8 字节会被误判成控制字符。
        const auto uch = static_cast<unsigned char>(ch);
        if (dot || ch == '/' || ch == '\\' || uch < 32 || uch == 127) {
            ch = '_';
        }
    }
    if (safe.size() < static_cast<size_t>(Utility::FILE_NAME_LENGTH_LIMIT)) {
        return safe;
    }
    // 过滤逐字节替换、不改变长度，故此处必有 kernelName.size() == safe.size() >= FILE_NAME_LENGTH_LIMIT。
    // 保留前 KERNEL_NAME_RESERVED 字节便于肉眼识别算子，再用被截掉后缀的哈希区分同前缀的超长名字；
    // 哈希源取未过滤的原名，过滤是有损映射，原名区分度更高。
    static_assert(KERNEL_NAME_RESERVED < static_cast<size_t>(Utility::FILE_NAME_LENGTH_LIMIT),
        "KERNEL_NAME_RESERVED must stay below FILE_NAME_LENGTH_LIMIT, otherwise the hash source may be out of range.");
    return safe.substr(0, KERNEL_NAME_RESERVED) + "_" +
        std::to_string(std::hash<std::string>{}(kernelName.substr(KERNEL_NAME_RESERVED)));
}

std::string DeviceProcessManager::SamplePathAllocator::Reserve(
    const std::string &root, uint32_t deviceId, int32_t streamId, const std::string &kernelDir) const {
    const auto it = nextNumber.find({deviceId, streamId, kernelDir});
    const uint64_t num = it == nextNumber.end() ? 0 : it->second;
    if (streamId >= 0) {
        return Utility::JoinPath({root, "device" + std::to_string(deviceId), "stream" + std::to_string(streamId),
            kernelDir, std::to_string(num), "dump"});
    }
    return Utility::JoinPath({root, "device" + std::to_string(deviceId), kernelDir, std::to_string(num), "dump"});
}

std::string DeviceProcessManager::ProcessKernelEvent(const std::shared_ptr<Packet>& packPtr, size_t clientId)
{
    if (packPtr == nullptr) {
        return "\n";
    }
    const auto &req = packPtr->GetPayload().profDataPathConfig;
    const bool hasKernelId = !selector_.selectors.empty();
    if (req.kernelName[0] == '\0' || (hasKernelId && req.streamId < 0)) {
        return "\n";
    }
    const std::string kernelName = req.kernelName;
    const std::string key = std::to_string(clientId) + "_" + std::to_string(req.deviceId);
    if (skipedKernels_[key] < profConfig_.profSkipTimes_) {
        ++skipedKernels_[key];
        Utility::LogDebug("Skip kernel, kernel name is %s, skip time is %d",
                          kernelName.c_str(), skipedKernels_[key]);
        return "\n";
    }
    if (profedKernels_[key] >= profConfig_.profMaxTimes_) {
        Utility::LogDebug(
            "Prof stop, kernel name is %s, max prof time is %d", kernelName.c_str(), profConfig_.profMaxTimes_);
        return "\n";
    }
    std::vector<size_t> matches;
    if (!selector_.Match(req, kernelName, clientId, matches)) {
        return "\n";
    }
    const std::string kernelDir = allocator_.MakeSafeKernelDirName(kernelName);
    const std::string path = allocator_.Reserve(profConfig_.outputPath_, req.deviceId, req.streamId, kernelDir);
    if (path.size() >= PATH_MAX_LENGTH || path.find('\n') != std::string::npos) {
        Utility::LogError("Cannot reserve a capture path for device %u, stream %d, kernel %s.", req.deviceId,
            req.streamId, kernelName.c_str());
        dataPathAllocationFailed_ = true;
        return "\n";
    }
    allocator_.Commit(req.deviceId, req.streamId, kernelDir);
    ++profedKernels_[key];
    selector_.MarkAssigned(matches);
    return path + "\n";
}

bool DeviceProcessManager::CheckCollectionResults() const {
    selector_.Report();
    return !dataPathAllocationFailed_;
}

std::string DeviceProcessManager::ProcessCtrl(const std::shared_ptr<Packet> &packPtr, size_t clientId)
{
    ProcessCtrl::Rsp rep{};
    const auto &req = packPtr->GetPayload().processCtrlReq;
    const std::string key = std::to_string(clientId) + "_" + std::to_string(req.deviceId);
    if (req.done > 0 && (profedKernels_[key] >= profConfig_.profMaxTimes_ || selector_.AllResolved(clientId))) {
        rep.termination = 1;
        Utility::LogDebug("Process will be killed, client id is %zu", clientId);
    }
    return Communication::Serialize<ProcessCtrl::Rsp>(rep);
}

void DeviceProcessManager::SetProfConfig(const Common::ProfConfig &profConfig) {
    profConfig_ = profConfig;
    selector_.Reset(profConfig_);
    allocator_.nextNumber.clear();
    skipedKernels_.clear();
    profedKernels_.clear();
    dataPathAllocationFailed_ = false;
}
}
