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


#ifndef MSOPT_DEVICE_PROCESS_MANAGER_H
#define MSOPT_DEVICE_PROCESS_MANAGER_H
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include "packet.h"
#include "filesystem.h"
namespace ProfStub {
class DeviceProcessManager {
public:
    DeviceProcessManager() = default;
    std::string ProcessKernelEvent(const std::shared_ptr<Packet>& packPtr, size_t clientId);
    std::string ProcessCtrl(const std::shared_ptr<Packet>& packPtr, size_t clientId);
    void SetProfConfig(const Common::ProfConfig &profConfig);
    bool CheckCollectionResults() const;

private:
    struct KernelSelector {
        std::set<std::string> nameSet;
        std::vector<Common::KernelIdSelector> selectors;
        std::map<std::pair<size_t, uint32_t>, std::vector<uint64_t>> counts;
        std::vector<bool> assigned;

        void Reset(const Common::ProfConfig &cfg);
        bool Match(
            const ProfDataPathConfig &req, const std::string &name, size_t clientId, std::vector<size_t> &matches);
        void MarkAssigned(const std::vector<size_t> &matches);
        bool AllResolved(size_t clientId) const;
        void Report() const;
    };

    struct SamplePathAllocator {
        // map<(deviceId, streamId, kernelDir), kernel running times>
        std::map<std::tuple<uint32_t, int32_t, std::string>, uint64_t> nextNumber;
        std::string MakeSafeKernelDirName(const std::string &kernelName) const;
        std::string Reserve(
            const std::string &root, uint32_t deviceId, int32_t streamId, const std::string &kernelDir) const;
        void Commit(uint32_t deviceId, int32_t streamId, const std::string &kernelDir) {
            ++nextNumber[{deviceId, streamId, kernelDir}];
        }
    };

    Common::ProfConfig profConfig_;
    KernelSelector selector_;
    SamplePathAllocator allocator_;
    // map<(deviceid, clientid), skiped kernels numbers>
    std::map<std::string, uint16_t> skipedKernels_;
    // map<(deviceid, clientid), profed kernels numbers>
    std::map<std::string, uint16_t> profedKernels_;
    bool dataPathAllocationFailed_{false};
};
}
#endif // MSOPT_DEVICE_PROCESS_MANAGER_H
