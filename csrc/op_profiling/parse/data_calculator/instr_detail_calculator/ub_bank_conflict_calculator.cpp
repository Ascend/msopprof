/* -------------------------------------------------------------------------
 * This file is part of the MindStudio project.
 * Copyright (c) 2026 Huawei Technologies Co.,Ltd.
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
#include "ub_bank_conflict_calculator.h"
#include <algorithm>
#include <cstring>
#include <set>
#include "log.h"
#include "smart_pointer.h"
#include "parse/data_table/instr_detail_table.h"

namespace Profiling {
namespace Parse {
namespace {
UbBankDirection GetGrantDirection(const char *type)
{
    if (std::strcmp(type, "RD") == 0 || std::strcmp(type, "RMW_RD") == 0 ||
        std::strcmp(type, "rmw_rd") == 0) {
        return UbBankDirection::READ;
    }
    if (std::strcmp(type, "WR") == 0 || std::strcmp(type, "RMW_WR") == 0 ||
        std::strcmp(type, "rmw_wr") == 0) {
        return UbBankDirection::WRITE;
    }
    return UbBankDirection::UNKNOWN;
}

struct Request {
    const Common::DvcUbReqLog *metadata = nullptr;
    UbBankDirection direction = UbBankDirection::UNSEEN;
    bool ambiguous = false;
    bool hasBank = false;
    UbBankExecutionConflict conflict;
};

using ExecutionKey = std::pair<uint64_t, uint64_t>;
using BucketKey = std::pair<uint64_t, uint32_t>;
using BanksByRequest = std::map<uint64_t, std::set<uint32_t>>;
using RequestsByBucket = std::map<BucketKey, BanksByRequest>;

void CalculateBucketConflicts(uint32_t bg, const BanksByRequest &accesses, std::map<uint64_t, Request> &requests)
{
    const auto count = accesses.size() - 1;
    for (const auto &access : accesses) {
        auto &conflict = requests.at(access.first).conflict;
        uint64_t read = 0;
        uint64_t write = 0;
        bool unknownDirection = false;
        for (const auto &peerAccess : accesses) {
            if (peerAccess.first == access.first) {
                continue;
            }
            const auto &peer = requests.at(peerAccess.first);
            if (peer.direction == UbBankDirection::READ) {
                ++read;
            } else if (peer.direction == UbBankDirection::WRITE) {
                ++write;
            } else {
                unknownDirection = true;
            }
            const bool known = peer.metadata != nullptr && !peer.ambiguous;
            ++conflict.peerLocations[{known, known ? peer.metadata->pc : 0,
                bg, access.second, peerAccess.second, peer.direction}];
        }
        const bool observed = count == 0 || read != 0 || write != 0;
        conflict.counts.total.Add({count, true, false});
        conflict.counts.read.Add({read, observed, false, unknownDirection});
        conflict.counts.write.Add({write, observed, false, unknownDirection});
    }
}

UbBankConflictTable CalculateUbBankConflicts(const UbBankLogTable &input, const std::vector<MergeInfo> &paired)
{
    std::map<ExecutionKey, std::string> eligible;
    for (const auto &row : paired) {
        eligible.emplace(ExecutionKey{row.id, row.pc}, row.name);
    }
    std::map<uint64_t, Request> requests;
    RequestsByBucket buckets;
    bool incomplete = input.invalid;
    for (const auto &log : input.logs) {
        using Kind = Common::UbReqLogKind;
        if (log.version != 1 || log.kind == Kind::LOSS) {
            incomplete = true;
            continue;
        }
        switch (log.kind) {
            case Kind::REQUEST: {
                auto &request = requests[log.reqId];
                const auto *previous = request.metadata;
                if (previous != nullptr &&
                    (previous->pc != log.pc || previous->instrId != log.instrId ||
                    std::strcmp(previous->instrName, log.instrName) != 0)) {
                    request.ambiguous = true;
                } else {
                    request.metadata = &log;
                }
                break;
            }
            case Kind::GRANT: {
                auto &direction = requests[log.reqId].direction;
                const auto value = GetGrantDirection(log.description);
                direction = (direction == UbBankDirection::UNSEEN || direction == value) ? value : UbBankDirection::UNKNOWN;
                break;
            }
            case Kind::BANK:
                requests[log.reqId].hasBank = true;
                buckets[{log.time, log.bg}][log.reqId].insert(log.bank);
                break;
            case Kind::CONFLICT:
            case Kind::DONE:
            case Kind::LOSS:
                break;
        }
    }
    // A request with unknown BG/tick may have competed with any observed bucket in this core.
    incomplete = incomplete || std::any_of(requests.begin(), requests.end(), [](const std::pair<const uint64_t, Request> &entry) {
        return entry.second.metadata == nullptr || !entry.second.hasBank || entry.second.ambiguous;
    });
    for (const auto &bucket : buckets) {
        CalculateBucketConflicts(bucket.first.second, bucket.second, requests);
    }
    UbBankConflictTable result;
    for (auto &entry : requests) {
        auto &request = entry.second;
        auto &counts = request.conflict.counts;
        counts.total.incomplete = incomplete;
        counts.read.incomplete = counts.read.incomplete || counts.total.incomplete;
        counts.write.incomplete = counts.write.incomplete || counts.total.incomplete;
        const auto *metadata = request.metadata;
        if (metadata == nullptr || request.ambiguous) {
            ++result.unmappedRequests;
            result.unmappedCounts.Add(counts);
        }
        if (metadata == nullptr) {
            continue;
        }
        const ExecutionKey key{metadata->instrId, metadata->pc};
        const auto instr = eligible.find(key);
        if (instr == eligible.end() || instr->second != metadata->instrName) {
            continue;
        }
        auto &execution = result.byExecution[key];
        if (request.ambiguous) {
            execution.counts.total.incomplete = true;
            execution.counts.read.incomplete = true;
            execution.counts.write.incomplete = true;
            continue;
        }
        // All BG/tick increments have been settled on this request; attribute it exactly once.
        execution.counts.Add(counts);
        for (const auto &peer : request.conflict.peerLocations) {
            execution.peerLocations[peer.first] += peer.second;
        }
    }
    for (const auto &entry : result.byExecution) {
        result.byPc[entry.first.second].Add(entry.second.counts);
    }
    return result;
}
}

void UbBankConflictCalculator::DependencyRegister()
{
    RegisterPluginName("UB Bank Conflict Calculation");
    RegisterMandatoryDb({typeid(UbBankLogTable), typeid(InstrDetailTable)});
    RegisterChip({ChipProductType::ASCEND950_SERIES});
}

PluginErrorCode UbBankConflictCalculator::Entry()
{
    const auto input = dataCenter_.GetDbPtr<UbBankLogTable>();
    const auto instrs = dataCenter_.GetDbPtr<InstrDetailTable>();
    if (input == nullptr || instrs == nullptr) {
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    const auto paired = instrs->GetColumnData<MergeInfo>(InstrDetailTable::MERGE_INFO);
    if (paired == nullptr) {
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    auto table = Utility::MakeShared<UbBankConflictTable>(CalculateUbBankConflicts(*input, *paired));
    const auto core = dataCenter_.GetDbPtr<PhysicalAndLogicalPair>();
    const auto &coreName = core == nullptr ? input->coreName : core->first;
    if (table != nullptr) {
        const auto incompletePcs = std::count_if(table->byPc.begin(), table->byPc.end(),
            [](const std::pair<const uint64_t, UbBankCounts> &entry) {
                return entry.second.total.incomplete || entry.second.read.incomplete || entry.second.write.incomplete;
            });
        if (input->invalid || table->unmappedRequests != 0 || incompletePcs != 0) {
            Utility::LogWarn("UB Bank data incomplete: core=%s input_complete=%d incomplete_pcs=%llu "
                "unmapped_requests=%llu confirmed_unmapped_conflicts=%s",
                coreName.empty() ? "unknown" : coreName.c_str(), !input->invalid,
                static_cast<unsigned long long>(incompletePcs),
                static_cast<unsigned long long>(table->unmappedRequests), table->unmappedCounts.total.Value().c_str());
        }
    }
    if (table == nullptr || ((!table->byPc.empty() || table->unmappedRequests != 0) &&
        !dataCenter_.DataTableRegister(table))) {
        Utility::LogWarn("Failed to publish UB Bank conflict result for %s",
            coreName.empty() ? "unknown" : coreName.c_str());
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    return PluginErrorCode::SUCCESS;
}
}
}
