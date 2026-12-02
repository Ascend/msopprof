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
#include <gtest/gtest.h>
#include "prof_injection/packet.h"
#include <cstring>
#include <experimental/filesystem>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <limits.h>
#include "parse/data_calculator/instr_detail_calculator/ub_bank_conflict_calculator.h"
#include "parse/data_parser/ub_bank_log_parser.h"
#include "parse/data_parser/real_time_data_parser.h"
#include "parse/data_parser/sim_dump_parser.h"
#include "parse/data_visualizer/hotspotmap_visualizer/sim_pc_to_code.h"
#include "parse/data_visualizer/hotspotmap_visualizer/sim_code_to_pc.h"
#include "parse/data_visualizer/utility.h"
#include "parse/data_visualizer/timeline_visualizer/core_timeline/core_timeline_visualizer.h"
#include "parse/data_visualizer/timeline_visualizer/subcore_timeline/subcore_timeline_visualizer.h"
#include "log.h"

using namespace Profiling;
using namespace Profiling::Parse;
namespace {
nlohmann::json ReadVisualizeJson(const std::string &path, Utility::VisualizeType type)
{
    std::ifstream input(path + "/visualize_data.bin", std::ios::binary);
    uint64_t size = 0;
    char fields[4]{};
    while (input.read(reinterpret_cast<char *>(&size), sizeof(size)) && input.read(fields, sizeof(fields))) {
        const auto blockType = static_cast<unsigned char>(fields[0]);
        const auto padding = static_cast<unsigned char>(fields[1]);
        if (blockType == static_cast<unsigned char>(Utility::VisualizeType::CODE)) {
            input.seekg(PATH_MAX, std::ios::cur);
        }
        if (size > 64 * 1024 * 1024 || padding > size) { return {}; }
        std::string payload(size, '\0');
        if (!input.read(&payload[0], payload.size())) { return {}; }
        if (blockType == static_cast<unsigned char>(type)) {
            payload.resize(payload.size() - padding);
            return nlohmann::json::parse(payload);
        }
    }
    return {};
}

Common::DvcUbReqLog Wire(Common::UbReqLogKind kind, uint64_t req = 1)
{
    Common::DvcUbReqLog log{};
    log.version = 1;
    log.kind = kind;
    log.reqId = req;
    log.instrId = req;
    log.time = 100;
    log.subCoreId = 1;
    log.pc = req * 4;
    std::strcpy(log.instrName, "RV_VLD");
    std::strcpy(log.description, "CFLT_BLOCKED");
    return log;
}
ProfStub::PacketParseRet Decode(const Common::DvcUbReqLog &log, Common::DvcUbReqLog *decoded = nullptr)
{
    ProfStub::Packet packet(0);
    const auto message = Communication::Serialize(
        ProfPacketHead{ProfPacketType::UB_REQ_LOG, static_cast<uint32_t>(sizeof(log))}, log);
    size_t index = 0;
    const auto result = packet.ProcessMsg(message, index);
    if (result == ProfStub::PacketParseRet::SUCCESS && decoded != nullptr) {
        *decoded = packet.GetPayload().dvcUbReqLog;
    }
    return result;
}
class UbBankPipeline : public testing::Test {
protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/msopprof-ub-XXXXXX";
        const auto created = mkdtemp(pattern);
        ASSERT_NE(created, nullptr);
        path = created;
        std::experimental::filesystem::create_directory(path + "/dump");
        std::experimental::filesystem::create_directory(path + "/core0.veccore0");
    }
    void TearDown() override { std::experimental::filesystem::remove_all(path); }
    RealTimeSimParseContext GetParseContext(const std::set<int> &coreIds = {}) const
    {
        RealTimeSimParseContext context{};
        context.chipType = ChipProductType::ASCEND950PR_9599;
        context.parseCoreId = coreIds;
        return context;
    }
    std::string path;
};
}



namespace {
MergeInfo Row(uint64_t id, uint64_t pc)
{
    MergeInfo row{};
    row.id = id;
    row.pc = pc;
    row.name = "RV_VLD";
    row.pipe = "RVECLD";
    row.startTick = 90;
    row.endTick = 110;
    row.icacheTick = row.ccuTick = UINT64_MAX;
    return row;
}
std::shared_ptr<InstrDetailTable> Timing(std::vector<MergeInfo> rows)
{
    return std::make_shared<InstrDetailTable>(rows);
}
struct Input {
    UbBankLogTable raw;
    std::vector<MergeInfo> paired;
    void Map(uint64_t req, uint64_t pc, bool admitted = true)
    {
        auto log = Wire(Common::UbReqLogKind::REQUEST, req);
        log.pc = pc;
        raw.logs.push_back(log);
        if (admitted) { paired.push_back(Row(req, pc)); }
    }
    void Access(uint64_t req, uint64_t tick = 100, uint32_t bg = 0, uint32_t bank = 0)
    {
        auto log = Wire(Common::UbReqLogKind::BANK, req);
        log.time = tick; log.bg = bg; log.bank = bank; raw.logs.push_back(log);
    }
    void Block(uint64_t req = 1, uint64_t tick = 100)
    {
        auto log = Wire(Common::UbReqLogKind::CONFLICT, req);
        log.time = tick; raw.logs.push_back(log);
    }
    UbBankConflictTable Calculate() const
    {
        DataCenter center;
        center.DataTableRegister(std::make_shared<UbBankLogTable>(raw));
        center.DataTableRegister(Timing(paired));
        InstrDetailConfig config{ChipProductType::ASCEND950PR_9599};
        UbBankConflictCalculator calculator(center, config);
        EXPECT_EQ(calculator.Run(), PluginErrorCode::SUCCESS);
        const auto result = center.GetDbPtr<UbBankConflictTable>();
        return result == nullptr ? UbBankConflictTable{} : *result;
    }
};
}

TEST(UbBankConflict, ThreeRequestsAllReceiveNMinusOne)
{
    Input in;
    for (uint64_t id : {1,2,3}) { in.Map(id,id*4); in.Access(id); }
    in.Block();
    uint64_t sum=0;
    for (const auto &entry:in.Calculate().byPc) { EXPECT_EQ(entry.second.total.Value(), "2"); sum+=entry.second.total.count; }
    EXPECT_EQ(sum,6U);
}
TEST(UbBankConflict, DuplicateEventsAndRepeatedCalculationDoNotMultiply)
{
    Input in; in.Map(1,4); in.Map(2,8);
    in.Access(1); in.Access(1); in.Access(2); in.Block(); in.Block();
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "1");
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "1");
}
TEST(UbBankConflict, SamePcAcrossRequestsTicksAndGroupsAccumulates)
{
    Input in; in.Map(1,4); in.Map(2,4);
    for (uint64_t tick:{100,101}) { in.Access(1,tick); in.Access(2,tick); in.Block(1,tick); }
    in.Access(1,100,1); in.Access(2,100,1);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "6");
}
TEST(UbBankConflict, OnlySharedBgContributes)
{
    Input in; in.Map(1,4); in.Map(2,8);
    in.Access(1); in.Access(2); in.Access(1,100,1); in.Access(2,100,2); in.Block();
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "1");
}
TEST(UbBankConflict, SameBgAtDifferentTicksDoesNotConflict)
{
    Input in; in.Map(1,4); in.Map(2,8);
    in.Access(1); in.Access(2,101);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "0");
    EXPECT_EQ(in.Calculate().byPc.at(8).total.Value(), "0");
    Input zero; zero.Map(1,4); zero.Access(1);
    EXPECT_EQ(zero.Calculate().byPc.at(4).total.Value(), "0");
}
TEST(UbBankConflict, PeerGrantDirectionAndPeerPcUseBankTime)
{
    Input in;
    in.Map(1, 4);
    in.Map(2, 8);
    in.Map(3, 4);
    in.Access(1, 100, 0);
    in.Access(1, 100, 1);
    in.Access(2, 100, 0);
    in.Access(2, 100, 1);
    in.Access(3, 101, 0);
    auto read = Wire(Common::UbReqLogKind::GRANT, 1);
    read.time = 105;
    std::strcpy(read.description, "rmw_rd");
    auto write = Wire(Common::UbReqLogKind::GRANT, 2);
    std::strcpy(write.description, "WR");
    in.raw.logs.insert(in.raw.logs.end(), {read, write});
    const auto result = in.Calculate();
    nlohmann::json args;
    AddUbBankArgs(args, Row(1, 4), &result);
    EXPECT_EQ(args["ub_bank_conflicts"], "2 (Read: 0, Write: 2)");
    EXPECT_EQ(args["ub_bank_conflict_locations"],
        "PC 0x8 | Type: Write | Conflicts: 2 | Banks (self -> peer): BG 0 [0] -> [0]; BG 1 [0] -> [0]");
    EXPECT_EQ(args.size(), 2U);
    EXPECT_EQ(result.byExecution.at({3, 4}).counts.total.Value(), "0");
    EXPECT_EQ(result.byPc.at(4).read.Value(), "0");
    EXPECT_EQ(result.byPc.at(4).write.Value(), "2");
    EXPECT_EQ(result.byPc.at(8).read.Value(), "2");
    EXPECT_EQ(result.byPc.at(8).write.Value(), "0");
    write.reqId = 1;
    in.raw.logs.push_back(write);
    in.Block();
    UbBankConflictTable ambiguous;
    std::string warnings;
    {
        Utility::LogCaptureGuard capture(&warnings);
        ambiguous = in.Calculate();
    }
    const auto warning = warnings.find("UB Bank data incomplete:");
    EXPECT_NE(warning, std::string::npos);
    EXPECT_EQ(warnings.find("UB Bank data incomplete:", warning + 1), std::string::npos);
    EXPECT_NE(warnings.find("input_complete=1"), std::string::npos);
    EXPECT_EQ(ambiguous.byPc.at(4).total.Value(), "2");
    EXPECT_EQ(ambiguous.byPc.at(4).write.Value(), "2");
    EXPECT_EQ(ambiguous.byPc.at(8).read.Value(), "N/A（数据不完整）");
    EXPECT_EQ(ambiguous.byPc.at(8).write.Value(), "N/A（数据不完整）");
    AddUbBankArgs(args, Row(2, 8), &ambiguous);
    EXPECT_EQ(args["ub_bank_conflicts"], "2 (Read: N/A, Write: N/A; Data incomplete)");
    EXPECT_NE(args["ub_bank_conflict_locations"].get<std::string>().find("Type: Unknown"), std::string::npos);
    EXPECT_TRUE(ambiguous.byExecution.at({2, 8}).counts.read.incomplete);
}
TEST(UbBankConflict, SamePcRequestsRemainPeersAndClassifyReadAndWriteOpponents)
{
    Input in;
    for (uint64_t id : {1, 2, 3, 4}) {
        in.Map(id, id <= 2 ? 4 : id * 4);
        in.Access(id, 100, 4, id <= 2 ? 0 : 2);
        auto grant = Wire(Common::UbReqLogKind::GRANT, id);
        std::strcpy(grant.description, id <= 2 ? "RD" : "RMW_WR");
        in.raw.logs.push_back(grant);
    }
    in.Access(1, 100, 4, 0); // A duplicate BANK must not create a second request.
    const auto result = in.Calculate();
    const auto &first = result.byExecution.at({1, 4});
    EXPECT_EQ(first.counts.total.Value(), "3");
    EXPECT_EQ(first.counts.read.Value(), "1");
    EXPECT_EQ(first.counts.write.Value(), "2");
    EXPECT_EQ(first.peerLocations.at(UbBankPeerLocation{true, 4, 4, {0}, {0}, UbBankDirection::READ}), 1U);
    EXPECT_EQ(result.byPc.at(4).total.Value(), "6");
    EXPECT_EQ(result.byPc.at(4).read.Value(), "2");
    EXPECT_EQ(result.byPc.at(4).write.Value(), "4");
    const auto &writer = result.byExecution.at({3, 12}).counts;
    EXPECT_EQ(writer.read.Value(), "2");
    EXPECT_EQ(writer.write.Value(), "1");
    nlohmann::json args;
    AddUbBankArgs(args, Row(1, 4), &result);
    EXPECT_EQ(args["ub_bank_conflicts"], "3 (Read: 1, Write: 2)");
    auto unknown = Wire(Common::UbReqLogKind::GRANT, 4);
    std::strcpy(unknown.description, "UNKNOWN");
    in.raw.logs.push_back(unknown);
    const auto partial = in.Calculate().byExecution.at({1, 4}).counts;
    EXPECT_EQ(partial.total.Value(), "3");
    EXPECT_EQ(partial.read.Value(), "1（数据不完整）");
    EXPECT_EQ(partial.write.Value(), "1（数据不完整）");
}
TEST(UbBankConflict, TimelineLocationsPreserveBanksWithoutMultiplyingBgConflicts)
{
    Input in;
    in.Map(1, 4); in.Map(2, 8); in.Map(3, 8);
    in.Access(1, 100, 4, 0); in.Access(1, 100, 4, 1); in.Access(1, 100, 4, 0);
    in.Access(2, 100, 4, 2); in.Access(3, 100, 4, 2);
    in.Access(1, 101, 4, 0); in.Access(2, 101, 4, 2);
    in.Access(1, 100, 5, 7); in.Access(2, 100, 5, 8);
    in.Access(1, 102, 6, 0); in.Access(2, 103, 6, 0);
    for (uint64_t id : {2, 3}) {
        auto grant = Wire(Common::UbReqLogKind::GRANT, id);
        std::strcpy(grant.description, id == 2 ? "RD" : "WR");
        in.raw.logs.push_back(grant);
    }
    const auto result = in.Calculate();
    EXPECT_EQ(result.byPc.at(4).total.Value(), "4");
    EXPECT_EQ(result.byPc.at(8).total.Value(), "6");
    const auto &locations = result.byExecution.at({1, 4}).peerLocations;
    ASSERT_EQ(locations.size(), 4U);
    uint64_t sum = 0;
    for (const auto &entry : locations) { sum += entry.second; }
    EXPECT_EQ(sum, result.byExecution.at({1, 4}).counts.total.count);
    nlohmann::json args;
    AddUbBankArgs(args, Row(1, 4), &result);
    EXPECT_EQ(args.count("ub_bank_conflict_peer_pcs"), 0U);
    EXPECT_EQ(args.count("ub_bank_read_conflicts"), 0U);
    EXPECT_EQ(args.count("ub_bank_write_conflicts"), 0U);
    EXPECT_EQ(args.size(), 2U);
    EXPECT_EQ(args["ub_bank_conflict_locations"],
        "PC 0x8 | Type: Read/Write | Conflicts: 4 | Banks (self -> peer): "
        "BG 4 [0, 1] -> [2], [0] -> [2]; BG 5 [7] -> [8]");
    AddUbBankArgs(args, Row(3, 8), &result);
    EXPECT_EQ(args["ub_bank_conflict_locations"],
        "PC 0x4 | Type: Unknown | Conflicts: 1 | Banks (self -> peer): BG 4 [2] -> [0, 1]\n"
        "PC 0x8 | Type: Read | Conflicts: 1 | Banks (self -> peer): BG 4 [2] -> [2]");
    EXPECT_EQ(result.byExecution.at({3, 8}).peerLocations.size(), 2U);
    nlohmann::json missing;
    AddUbBankArgs(missing, Row(99, 4), &result);
    EXPECT_TRUE(missing.empty());
    Input zero; zero.Map(1, 4); zero.Access(1);
    const auto noConflict = zero.Calculate();
    AddUbBankArgs(args, Row(1, 4), &noConflict);
    EXPECT_EQ(args["ub_bank_conflict_locations"], "[]");
    EXPECT_EQ(args["ub_bank_conflicts"], "0 (Read: 0, Write: 0)");
    UbBankConflictTable many;
    auto &execution = many.byExecution[{1, 4}];
    execution.counts.total = UbBankMetric{107, true, false};
    for (uint64_t i = 0; i < 100; ++i) {
        execution.peerLocations[{true, i * 4, static_cast<uint32_t>(i % 8), {0}, {2}, UbBankDirection::UNKNOWN}] = 1;
    }
    execution.peerLocations[{true, UINT64_MAX, UINT32_MAX, {1}, {3}, UbBankDirection::UNKNOWN}] = 7;
    AddUbBankArgs(args, Row(1, 4), &many);
    const auto text = args["ub_bank_conflict_locations"].get<std::string>();
    EXPECT_EQ(text.find("PC 0xffffffffffffffff | Type: Unknown | Conflicts: 7 |"), 0U);
    EXPECT_NE(text.find("PC 0 | Type: Unknown | Conflicts: 1 |"), std::string::npos);
    EXPECT_NE(text.find("PC 0x18c | Type: Unknown | Conflicts: 1 |"), std::string::npos);
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 100);
    size_t conflicts = 0;
    for (size_t pos = 0; (pos = text.find("Conflicts:", pos)) != std::string::npos; ++pos) {
        ++conflicts;
    }
    EXPECT_EQ(conflicts, 101U);

}

TEST(UbBankConflict, RequestMappingCanArriveLast)
{
    Input in; in.Access(1); in.Access(2); in.Block(); in.Map(1,4); in.Map(2,8);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "1");
    in.Map(1,12);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "N/A（数据不完整）");
}
TEST(UbBankConflict, MissingMappingDoesNotManufacturePcZero)
{
    Input in; in.Map(1,4); in.Access(1); in.Access(2); in.Block();
    const auto result=in.Calculate();
    EXPECT_EQ(result.byPc.count(0),0U);
    EXPECT_EQ(result.byPc.at(4).total.Value(),"1（数据不完整）");
    EXPECT_EQ(result.unmappedRequests, 1U);
    EXPECT_EQ(result.unmappedCounts.total.count, 1U);
    nlohmann::json args;
    AddUbBankArgs(args, Row(1, 4), &result);
    EXPECT_EQ(args["ub_bank_conflicts"], "1 (Read: N/A, Write: N/A; Data incomplete)");
    EXPECT_EQ(args.size(), 2U);
    EXPECT_EQ(args["ub_bank_conflict_locations"],
        "Unknown PC | Type: Unknown | Conflicts: 1 | Banks (self -> peer): BG 0 [0] -> [0]");
}
TEST(UbBankConflict, SamePcUnpairedRequestsCannotContributeToTheTotal)
{
    Input in; in.Map(1,4); in.Map(2,4,false);
    in.Access(1); in.Access(2); in.Block();
    // Request 2 still competes, but its own contribution is not attributed.
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"1");
    in.Map(3,4,false); // It cannot add to the PC, but its missing BANK leaves possible competition unknown.
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"1（数据不完整）");
}
TEST(UbBankConflict, IdPcAndNameAllBelongToThePairedInstruction)
{
    Input in; in.Map(1,4,false); in.Access(1);
    in.paired.push_back(Row(2,4));
    in.paired.push_back(Row(1,8));
    auto wrongName=Row(1,4); wrongName.name="RV_VST"; in.paired.push_back(wrongName);
    EXPECT_TRUE(in.Calculate().byPc.empty());
    in.paired.back() = Row(1,4);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0");
}
TEST(UbBankConflict, PairedSnapshotsDoNotMultiplyRequestTotals)
{
    Input in; in.Map(1,4); in.Access(1);
    in.paired.push_back(in.paired.front());
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0");
    EXPECT_EQ(in.Calculate().byPc.size(),1U);
}
TEST(UbBankConflict, EmptyPairedInputCannotProducePcResults)
{
    Input in; in.Map(1,4,false); in.Map(2,8,false); in.Access(1); in.Access(2); in.Block();
    EXPECT_TRUE(in.Calculate().byPc.empty());
}
TEST(UbBankConflict, MissingObservationPreservesConfirmedCountsAtTheSamePc)
{
    Input in; in.Map(1,4); in.Map(2,4); in.Access(1);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0（数据不完整）");
    in.Map(3, 8); in.Access(3);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(), "1（数据不完整）");
}
TEST(UbBankConflict, LossAndInvalidVersionMarkConfirmedCountsIncomplete)
{
    Input in; in.Map(1,4); in.Access(1); in.raw.invalid=true;
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0（数据不完整）");
    in.raw.invalid=false; auto bad=Wire(Common::UbReqLogKind::BANK); bad.version=2;
    in.raw.logs.push_back(bad);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0（数据不完整）");
}
TEST(UbBankConflict, MaximumIdsAndSparseBgAreNotIndices)
{
    Input in; in.Map(UINT64_MAX,0); in.Map(UINT64_MAX-1,4);
    in.Access(UINT64_MAX,UINT64_MAX,UINT32_MAX);
    in.Access(UINT64_MAX-1,UINT64_MAX,UINT32_MAX); in.Block(UINT64_MAX,UINT64_MAX);
    EXPECT_EQ(in.Calculate().byPc.at(0).total.Value(),"1");
}
TEST(UbBankConflict, GrantAndDoneCannotInventAccesses)
{
    Input in; in.Map(1,4);
    in.raw.logs.push_back(Wire(Common::UbReqLogKind::GRANT));
    in.raw.logs.push_back(Wire(Common::UbReqLogKind::DONE));
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"N/A（数据不完整）");
}

TEST(UbBankMetric, OverflowAndUnobservedRemainUnavailable)
{
    UbBankMetric metric;
    EXPECT_EQ(metric.Value(), "N/A");
    metric.observed = true;
    metric.count = UINT64_MAX;
    metric.Add(UbBankMetric{1, true, false});
    EXPECT_EQ(metric.Value(), "N/A");
    UbBankConflictTable table;
    table.byExecution[{1, 4}].counts.total = metric;
    nlohmann::json args;
    AddUbBankArgs(args, Row(1, 4), &table);
    EXPECT_EQ(args["ub_bank_conflicts"], "N/A (Read: N/A, Write: N/A)");
    EXPECT_EQ(args["ub_bank_conflict_locations"], "N/A");
    EXPECT_EQ(args.size(), 2U);
}
TEST_F(UbBankPipeline, InvalidBoundedPacketsPropagateLossThroughCompletionAndReset)
{
    auto badVersion = Wire(Common::UbReqLogKind::REQUEST);
    badVersion.version = 2;
    auto badCore = Wire(Common::UbReqLogKind::BANK);
    badCore.subCoreId = 10;
    auto badKind = Wire(static_cast<Common::UbReqLogKind>(100));
    auto badName = Wire(Common::UbReqLogKind::REQUEST);
    std::memset(badName.instrName, 'x', sizeof(badName.instrName));
    auto badDescription = Wire(Common::UbReqLogKind::GRANT);
    std::memset(badDescription.description, 'x', sizeof(badDescription.description));
    for (const auto &invalid : {badVersion, badCore, badKind, badName, badDescription}) {
        RealTimeUbBankParser parser(GetParseContext());
        for (int session = 0; session < 2; ++session) {
            parser.Start();
            const auto valid = Wire(Common::UbReqLogKind::REQUEST);
            Common::DvcUbReqLog decoded{};
            ASSERT_EQ(Decode(valid, &decoded), ProfStub::PacketParseRet::SUCCESS);
            parser.SetUbBankLog(decoded);
            if (session == 0) {
                ASSERT_EQ(Decode(invalid, &decoded), ProfStub::PacketParseRet::SUCCESS);
                EXPECT_EQ(decoded.kind, Common::UbReqLogKind::LOSS);
                EXPECT_EQ(decoded.version, 1U);
                EXPECT_EQ(decoded.instrName[0], '\0');
                parser.SetUbBankLog(decoded);
            }
            parser.Stop();
            auto center = std::make_shared<DataCenter>();
            center->DataTableRegister(Timing({Row(1, 4)}));
            parser.Merge({{"core0.veccore0", center}}, true);
            const auto input = center->GetDbPtr<UbBankLogTable>();
            ASSERT_NE(input, nullptr);
            EXPECT_EQ(input->invalid, session == 0);
            ASSERT_EQ(input->logs.size(), 1U);
            EXPECT_EQ(input->logs[0].kind, Common::UbReqLogKind::REQUEST);
        }
    }
}

TEST_F(UbBankPipeline, LossWithoutRetainedEventsReachesPairedCoresAndDumpAndResets)
{
    RealTimeUbBankParser parser(GetParseContext());
    for (const bool loss : {true, false}) {
        const auto dump = path + "/dump/" + std::to_string(loss);
        std::experimental::filesystem::create_directory(dump);
        auto center = std::make_shared<DataCenter>();
        auto logical = std::make_shared<DataCenter>();
        auto unpaired = std::make_shared<DataCenter>();
        center->DataTableRegister(Timing({Row(1, 4)}));
        logical->DataTableRegister(Timing({Row(2, 8)}));
        logical->DataTableRegister(std::make_shared<PhysicalAndLogicalPair>("core0.veccore1", "logical"));
        unpaired->DataTableRegister(Timing({}));
        std::string warnings;
        {
            Utility::LogCaptureGuard capture(&warnings);
            parser.Start();
            if (loss) { parser.SetUbBankLog(Wire(Common::UbReqLogKind::LOSS)); }
            parser.Stop();
            parser.Merge({{"core0.veccore0", center}, {"logical", logical}, {"core0.cubecore0", unpaired}}, true, dump);
        }
        EXPECT_EQ(unpaired->GetDbPtr<UbBankLogTable>(), nullptr);
        EXPECT_FALSE(std::experimental::filesystem::exists(dump + "/core0.cubecore0.ub.dump"));
        for (const auto &core : std::map<std::string, std::shared_ptr<DataCenter>>{
            {"core0.veccore0", center}, {"core0.veccore1", logical}}) {
            const auto input = core.second->GetDbPtr<UbBankLogTable>();
            EXPECT_EQ(input != nullptr, loss);
            const auto file = dump + "/" + core.first + ".ub.dump";
            EXPECT_EQ(std::experimental::filesystem::exists(file), loss);
            if (!loss) { continue; }
            ASSERT_NE(input, nullptr);
            EXPECT_TRUE(input->invalid);
            EXPECT_TRUE(input->logs.empty());
            DataCenter offline;
            SimDataParserConfig config(dump, {core.first, core.first + "."},
                {}, false, false, ChipProductType::ASCEND950PR_9599);
            UbBankLogParser reader(offline, config);
            ASSERT_EQ(reader.Run(), PluginErrorCode::SUCCESS);
            const auto restored = offline.GetDbPtr<UbBankLogTable>();
            ASSERT_NE(restored, nullptr);
            EXPECT_TRUE(restored->invalid);
            EXPECT_TRUE(restored->logs.empty());
        }
        const auto found = warnings.find("UB Bank data incomplete:");
        EXPECT_EQ(found != std::string::npos, loss);
        if (loss) { EXPECT_EQ(warnings.find("UB Bank data incomplete:", found + 1), std::string::npos); }
    }
}

TEST_F(UbBankPipeline, TimelineEntriesCarryMetricsOnlyForTheMatchingExecution)
{
    for (int mode : {0, 1, 2}) {
        const auto output = path + "/trace-" + std::to_string(mode);
        std::experimental::filesystem::create_directory(output);
        std::experimental::filesystem::create_directory(output + "/core0.veccore0");
        auto measured = Row(1, 4);
        auto unmeasured = Row(2, 4);
        measured.warpId = unmeasured.warpId = mode == 2 ? 0 : -1;
        measured.schId = unmeasured.schId = mode == 2 ? 0 : -1;
        unmeasured.startTick = 120; unmeasured.endTick = 140;
        auto table = std::make_shared<UbBankConflictTable>();
        auto &metric = table->byExecution[{1, 4}];
        metric.counts = {{1, true, false}, {0, true, false}, {1, true, false}};
        metric.peerLocations[{true, 8, 4, {0}, {1}, UbBankDirection::WRITE}] = 1;
        auto cores = std::make_shared<std::map<std::string, SimData>>();
        (*cores)["core0.veccore0"] = {Timing({measured, unmeasured}), nullptr, nullptr, nullptr, table};
        DataCenter center;
        ASSERT_TRUE(center.DataTableRegister(cores));
        Pc2CodeMap mapping;
        SimVisualizerConfig config{output, mapping, 1, ChipProductType::ASCEND950PR_9599};
        if (mode == 0) {
            CoreTimeLineVisualizer visualizer(center, config);
            ASSERT_EQ(visualizer.Entry(), PluginErrorCode::SUCCESS);
        } else {
            SubcoreTimelineVisualizer visualizer(center, config);
            ASSERT_EQ(visualizer.Entry(), PluginErrorCode::SUCCESS);
        }
        std::ifstream file(output + (mode == 0 ? "/trace.json" : "/core0.veccore0/trace.json"));
        ASSERT_TRUE(file.is_open());
        const auto trace = nlohmann::json::parse(file);
        size_t instructions = 0;
        size_t withMetrics = 0;
        for (const auto &event : trace.at("traceEvents")) {
            if (event.value("ph", "") != "X" || !event.at("args").count("pc_addr")) { continue; }
            ++instructions;
            if (event.at("args").count("ub_bank_conflicts")) {
                ++withMetrics;
                EXPECT_EQ(event.at("args").at("ub_bank_conflicts"), "1 (Read: 0, Write: 1)");
                EXPECT_NE(event.at("args").at("ub_bank_conflict_locations").get<std::string>().find("PC 0x8"), std::string::npos);
                EXPECT_NEAR(event.at("ts").get<double>(), GetMicrosecond(config.GetChipType(), 90), 0.0001);
            }
        }
        EXPECT_EQ(instructions, 2U);
        EXPECT_EQ(withMetrics, 1U);
    }
}
TEST(UbBankProtocol, TruncatedAndOversizedPayloadsAreRejected)
{
    const auto log = Wire(Common::UbReqLogKind::REQUEST);
    ProfStub::Packet packet(0);
    auto msg = Communication::Serialize(ProfPacketHead{ProfPacketType::UB_REQ_LOG, sizeof(log) - 1}, log);
    size_t index = 0;
    EXPECT_EQ(packet.ProcessMsg(msg, index), ProfStub::PacketParseRet::FAILED);
    ProfStub::Packet oversized(0);
    msg = Communication::Serialize(ProfPacketHead{ProfPacketType::UB_REQ_LOG, sizeof(log) + 1}, log);
    index = 0;
    EXPECT_EQ(oversized.ProcessMsg(msg, index), ProfStub::PacketParseRet::FAILED);
}
TEST(UbBankMetric, SerializationKeepsValuesBeyondJsIntegerPrecision)
{
    Serialization::InstrInfo row{};
    row.ubReadConflict = {7};
    row.ubWriteConflict = {8};
    nlohmann::json legacy;
    row.ToJson(legacy, false, false);
    EXPECT_EQ(legacy["UB Read Conflict"][0], 7);
    EXPECT_EQ(legacy["UB Write Conflict"][0], 8);
    EXPECT_EQ(legacy.count("UB Bank Conflicts"), 0U);
    const UbBankMetric metric{9007199254740993ULL, true, false};
    row.ubBank.push_back(UbBankCounts{metric, metric, {0, true, false}});
    nlohmann::json json;
    row.ToJson(json, false, false);
    EXPECT_EQ(json.count("UB Bank Conflicts"), 0U);
    EXPECT_EQ(json["UB Read Conflict"][0], "9007199254740993");
    EXPECT_EQ(json["UB Write Conflict"][0], "0");
    row.ubBank[0].write.count = UINT64_MAX;
    row.ubBank[0].read.invalid = true;
    row.ToJson(json, false, false);
    EXPECT_EQ(json["UB Write Conflict"][0], "18446744073709551615");
    EXPECT_EQ(json["UB Read Conflict"].size(), 1U);
    EXPECT_EQ(json["UB Read Conflict"][0], "N/A");
    row.ubBank[0].write = UbBankMetric{5, true, false, true};
    row.ToJson(json, false, false);
    EXPECT_EQ(json["UB Write Conflict"][0], "5（数据不完整）");
    EXPECT_EQ(json.count("UB Bank Conflicts"), 0U);
}
TEST(UbBankMetric, SourceSerializationReusesColumnsForA5)
{
    Serialization::CodeLine row{};
    row.ubReadConflict = {2};
    row.ubWriteConflict = {1};
    row.ubBank = {UbBankCounts{{7, true, false}, {2, true, false}, {5, true, false}}};
    nlohmann::json json;
    row.ToJson(json);
    EXPECT_EQ(json["UB Read Conflict"][0], "2");
    EXPECT_EQ(json["UB Write Conflict"][0], "5");
    EXPECT_EQ(json.count("UB Bank Conflicts"), 0U);
    EXPECT_EQ(json.count("UB Bank Conflict Count"), 0U);
    EXPECT_EQ(json.count("UB Bank Read Conflict Count"), 0U);
    EXPECT_EQ(json.count("UB Bank Write Conflict Count"), 0U);
}

TEST_F(UbBankPipeline, ReceiveOnlyPublishesRawInputToExistingPairedCores)
{
    RealTimeUbBankParser parser(GetParseContext());
    parser.Start();
    for (auto kind:{Common::UbReqLogKind::REQUEST,Common::UbReqLogKind::BANK}) {
        parser.SetUbBankLog(Wire(kind));
        auto other=Wire(kind); other.coreId=1; parser.SetUbBankLog(other);
    }
    auto center=std::make_shared<DataCenter>();
    center->DataTableRegister(Timing(std::vector<MergeInfo>{Row(1,4)}));
    auto unpaired=std::make_shared<DataCenter>();
    std::map<std::string,std::shared_ptr<DataCenter>> centers{{"core0.veccore0",center},{"core1.veccore0",unpaired}};
    parser.Stop();
    parser.Merge(centers, true);
    ASSERT_NE(center->GetDbPtr<UbBankLogTable>(),nullptr);
    EXPECT_EQ(center->GetDbPtr<UbBankConflictTable>(),nullptr);
    EXPECT_EQ(unpaired->GetDbPtr<UbBankLogTable>(),nullptr);
    InstrDetailConfig config{ChipProductType::ASCEND950PR_9599};
    UbBankConflictCalculator calculator(*center,config);
    ASSERT_EQ(calculator.Run(),PluginErrorCode::SUCCESS);
    EXPECT_EQ(center->GetDbPtr<UbBankConflictTable>()->byPc.at(4).total.Value(),"0");
}
TEST_F(UbBankPipeline, SharedNormalFinishLossAndAbortedStopPreserveIntegrity)
{
    using Kind = Common::UbReqLogKind;
    for (const bool normalFinish : {false, true}) {
        for (const bool loss : {false, true}) {
            RealTimeUbBankParser parser(GetParseContext());
            parser.Start();
            parser.SetUbBankLog(Wire(Kind::REQUEST));
            parser.SetUbBankLog(Wire(Kind::BANK));
            if (loss) {
                auto status = Wire(Kind::LOSS);
                status.subCoreId = UINT32_MAX; // Loss applies to the session, without a valid core payload.
                EXPECT_EQ(Decode(status), ProfStub::PacketParseRet::SUCCESS);
                parser.SetUbBankLog(status);
            }
            auto center = std::make_shared<DataCenter>();
            center->DataTableRegister(Timing({Row(1, 4)}));
            parser.Stop();
            parser.Merge({{"core0.veccore0", center}}, normalFinish, path + "/dump");
            const auto input = center->GetDbPtr<UbBankLogTable>();
            ASSERT_NE(input, nullptr);
            EXPECT_EQ(input->invalid, loss || !normalFinish);
            EXPECT_EQ(input->logs.size(), 2U);
            std::ifstream file(path + "/dump/core0.veccore0.ub.dump");
            const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            EXPECT_EQ(text.find("[UB_DUMP_END]") != std::string::npos, normalFinish && !loss);
        }
    }
}

TEST_F(UbBankPipeline, RawOnlyCoreCannotCreateDataCenter)
{
    RealTimeUbBankParser parser(GetParseContext()); parser.Start();
    parser.SetUbBankLog(Wire(Common::UbReqLogKind::REQUEST));
    parser.SetUbBankLog(Wire(Common::UbReqLogKind::BANK));
    std::map<std::string,std::shared_ptr<DataCenter>> centers;
    parser.Stop();
    parser.Merge(centers, true);
    EXPECT_TRUE(centers.empty());
}
TEST_F(UbBankPipeline, CoreSelectionAndResetKeepPublishedInputIndependent)
{
    RealTimeUbBankParser parser(GetParseContext({0}));
    parser.Start();
    parser.SetUbBankLog(Wire(Common::UbReqLogKind::REQUEST));
    auto other=Wire(Common::UbReqLogKind::REQUEST); other.coreId=1; parser.SetUbBankLog(other);
    auto center=std::make_shared<DataCenter>();
    auto excluded=std::make_shared<DataCenter>();
    for (auto c:{center,excluded}) {
        c->DataTableRegister(Timing(std::vector<MergeInfo>{Row(1,4)}));
    }
    std::map<std::string,std::shared_ptr<DataCenter>> centers{{"core0.veccore0",center},{"core1.veccore0",excluded}};
    parser.Stop();
    parser.Merge(centers, true);
    auto previous=center->GetDbPtr<UbBankLogTable>();
    ASSERT_NE(previous,nullptr);
    EXPECT_EQ(excluded->GetDbPtr<UbBankLogTable>(),nullptr);
    EXPECT_FALSE(previous->invalid);
    parser.Start();
    auto nextCenter = std::make_shared<DataCenter>();
    nextCenter->DataTableRegister(Timing({Row(1, 4)}));
    parser.SetUbBankLog(other);
    parser.SetUbBankLog(Wire(Common::UbReqLogKind::REQUEST));
    parser.Stop();
    parser.Merge({{"core0.veccore0", nextCenter}, {"core1.veccore0", excluded}}, true);
    const auto nextInput = nextCenter->GetDbPtr<UbBankLogTable>();
    ASSERT_NE(nextInput, nullptr);
    EXPECT_FALSE(nextInput->invalid);
    EXPECT_EQ(nextInput->logs.size(), 1U);
    EXPECT_EQ(excluded->GetDbPtr<UbBankLogTable>(), nullptr);
    EXPECT_EQ(previous->logs.size(), 1U);
}
TEST_F(UbBankPipeline, LargeRawInputKeepsTailEventsAndCompleteness)
{
    using Kind = Common::UbReqLogKind;
    constexpr size_t requestRecords = 300001;
    RealTimeUbBankParser parser(GetParseContext({0}));
    parser.Start();
    auto excluded = Wire(Kind::REQUEST);
    excluded.coreId = 1;
    for (size_t i = 0; i < requestRecords; ++i) {
        parser.SetUbBankLog(excluded);
        parser.SetUbBankLog(Wire(Kind::REQUEST));
    }
    parser.SetUbBankLog(Wire(Kind::REQUEST, 2));
    for (uint64_t id : {1, 2}) {
        parser.SetUbBankLog(Wire(Kind::BANK, id));
        auto grant = Wire(Kind::GRANT, id);
        std::strcpy(grant.description, "RD");
        parser.SetUbBankLog(grant);
    }
    parser.Stop();
    auto center = std::make_shared<DataCenter>();
    center->DataTableRegister(Timing({Row(1, 4)}));
    parser.Merge({{"core0.veccore0", center}}, true);
    const auto input = center->GetDbPtr<UbBankLogTable>();
    ASSERT_NE(input, nullptr);
    EXPECT_FALSE(input->invalid);
    ASSERT_EQ(input->logs.size(), requestRecords + 5);
    EXPECT_EQ(input->logs.back().kind, Kind::GRANT);
    EXPECT_EQ(input->logs.back().reqId, 2U);
    InstrDetailConfig config{ChipProductType::ASCEND950PR_9599};
    UbBankConflictCalculator calculator(*center, config);
    ASSERT_EQ(calculator.Run(), PluginErrorCode::SUCCESS);
    const auto result = center->GetDbPtr<UbBankConflictTable>();
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->byPc.at(4).read.Value(), "1");
}
TEST_F(UbBankPipeline, CombineBothOverloadsRejectUbOnlyCore)
{
    auto center=std::make_shared<DataCenter>();
    center->DataTableRegister(std::make_shared<UbBankConflictTable>());
    std::map<std::string,std::shared_ptr<DataCenter>> centers{{"core0.veccore0",center}};
    for (bool chipOverload:{false,true}) {
        auto result=std::make_shared<DataCenter>();
        ASSERT_TRUE(chipOverload ? CombineCoreData(centers,ChipProductType::ASCEND950PR_9599,result) :
                                  CombineCoreData(centers,result));
        EXPECT_TRUE((result->GetDbPtr<std::map<std::string,SimData>>()->empty()));
    }
}
TEST_F(UbBankPipeline, SharedPcCannotBorrowAnotherCoresTiming)
{
    auto core0=std::make_shared<DataCenter>();
    auto core1=std::make_shared<DataCenter>();
    core0->DataTableRegister(Timing(std::vector<MergeInfo>{Row(1,4)}));
    core1->DataTableRegister(Timing(std::vector<MergeInfo>{}));
    auto phantom=std::make_shared<UbBankConflictTable>();
    phantom->byPc[4].total=UbBankMetric{7,true,false};
    phantom->byPc[8].total=UbBankMetric{9,true,false};
    core1->DataTableRegister(phantom);
    std::map<std::string,std::shared_ptr<DataCenter>> centers{{"core0.veccore0",core0},{"core1.veccore0",core1}};
    auto combined=std::make_shared<DataCenter>(); ASSERT_TRUE(CombineCoreData(centers,combined));
    Pc2CodeMap mapping; std::vector<std::string> names{"core0.veccore0","core1.veccore0"};
    SimVisualizerConfig config{path,mapping,2,ChipProductType::ASCEND950PR_9599};
    SimPcToCode pc{config,*combined,names}; pc.CalCulate();
    const auto rows=pc.GetInstrInfo(); ASSERT_EQ(rows.size(),1U);
    EXPECT_EQ(rows[0].addr,"0x4");
    EXPECT_EQ(rows[0].ubBank[1].total.Value(),"N/A");
}

TEST_F(UbBankPipeline, ExistingTimelineCountsArePreservedAndUbTotalIsAttachedOnce)
{
    MergeInfo row{};
    row.pc = 4;
    row.name = "RV_VLD";
    row.pipe = "RVECLD";
    row.startTick = 100;
    row.endTick = 102;
    row.icacheTick = UINT64_MAX;
    row.ccuTick = UINT64_MAX;
    row.ubReadConflict = 3;
    row.ubWriteConflict = 4;
    std::vector<MergeInfo> rows{row, row, row};
    auto table = std::make_shared<UbBankConflictTable>();
    table->byPc[4].total.observed = true;
    table->byPc[4].total.count = 5;
    table->byPc[4].read = UbBankMetric{4, true, false};
    table->byPc[4].write = UbBankMetric{1, true, false};
    auto center = std::make_shared<DataCenter>();
    center->DataTableRegister(std::make_shared<InstrDetailTable>(rows));
    center->DataTableRegister(table);
    std::map<std::string, std::shared_ptr<DataCenter>> centers{{"core0.veccore0", center}};
    auto combined = std::make_shared<DataCenter>();
    ASSERT_TRUE(CombineCoreData(centers, combined));
    Pc2CodeMap mapping;
    SimVisualizerConfig config(path, mapping, 1, ChipProductType::ASCEND950PR_9599);
    std::vector<std::string> cores{"core0.veccore0"};
    SimPcToCode pc(config, *combined, cores);
    pc.CalCulate();
    const auto instructions = pc.GetInstrInfo();
    ASSERT_EQ(instructions.size(), 1U);
    EXPECT_EQ(instructions[0].callCount[0], 3);
    EXPECT_EQ(instructions[0].cycles[0], 6);
    EXPECT_EQ(instructions[0].ubBank[0].total.count, 5U);
    EXPECT_EQ(instructions[0].ubReadConflict[0], -1);
    EXPECT_EQ(instructions[0].ubWriteConflict[0], -1);
    nlohmann::json json;
    instructions[0].ToJson(json, false, false);
    EXPECT_EQ(json.count("UB Bank Conflicts"), 0U);
    EXPECT_EQ(json["UB Read Conflict"][0], "4");
    EXPECT_EQ(json["UB Write Conflict"][0], "1");
    EXPECT_EQ(json.count("UB Bank Conflict Count"), 0U);
    EXPECT_EQ(json.count("UB Bank Read Conflict Count"), 0U);
    EXPECT_EQ(json.count("UB Bank Write Conflict Count"), 0U);
}
TEST_F(UbBankPipeline, SourceLineCountsEachPcOnceAndPreservesCoreSlots) {
    const auto source = path + "/kernel.cpp";
    std::ofstream(source) << "void kernel() {\n}\n";
    std::vector<MergeInfo> rows{Row(1, 4), Row(2, 8), Row(3, 8)};
    rows[0].ubReadConflict = 2;
    rows[1].ubReadConflict = 5;
    rows[2].ubReadConflict = 3;
    rows[0].ubWriteConflict = 1;
    rows[1].ubWriteConflict = 0;
    rows[2].ubWriteConflict = 4;
    auto metrics = std::make_shared<UbBankConflictTable>();
    metrics->byPc[4].total = UbBankMetric{2, true, false};
    metrics->byPc[8].total = UbBankMetric{3, true, false};
    metrics->byPc[4].read = UbBankMetric{2, true, false};
    metrics->byPc[4].write = UbBankMetric{0, true, false};
    metrics->byPc[8].read = UbBankMetric{1, true, false};
    metrics->byPc[8].write = UbBankMetric{2, true, false};
    auto cores = std::make_shared<std::map<std::string, SimData>>();
    cores->emplace("core0.veccore0", SimData{Timing(rows), nullptr, nullptr, nullptr, metrics});
    DataCenter center;
    ASSERT_TRUE(center.DataTableRegister(cores));
    Pc2CodeMap mapping;
    mapping.Insert({4, {path + "/missing_intrinsics.h:99", source + ":1", source + ":2", source + ":2"}});
    mapping.Insert({8, {source + ":1"}});
    std::vector<std::string> names{"core0.veccore0", "core1.veccore0"};
    SimVisualizerConfig config{path, mapping, 1, ChipProductType::ASCEND950PR_9599};
    SimCodeToPc code{config, center, names};
    code.CalCulate();
    const auto files = code.GetCodeFile();
    ASSERT_EQ(files.size(), 1U);
    const auto &line = files[0].lines.at(0);
    EXPECT_EQ(line.ubBank.at(0).total.Value(), "5");
    ASSERT_EQ(files[0].lines.size(), 2U);
    EXPECT_EQ(files[0].lines[1].ubBank.at(0).total.Value(), "2");
    EXPECT_EQ(files[0].lines[1].ubBank.at(0).read.Value(), "2");
    EXPECT_EQ(files[0].lines[1].ubBank.at(0).write.Value(), "0");
    EXPECT_EQ(line.ubBank.at(1).total.Value(), "N/A");
    EXPECT_TRUE(line.ubReadConflict.empty());
    EXPECT_TRUE(line.ubWriteConflict.empty());
    EXPECT_EQ(line.callCount.at(0), 3);
    Serialization::CodeInstrData data{false, false, names, files, {}};
    nlohmann::json json;
    ASSERT_TRUE(Serialization::ApiData::FileStats(data, path, json));
    json = ReadVisualizeJson(path, Utility::VisualizeType::FILE_API);
    ASSERT_TRUE(json.is_object());
    const auto &serialized = json["Files"][0]["Lines"][0];
    EXPECT_EQ(serialized["UB Read Conflict"][0], "3");
    EXPECT_EQ(serialized["UB Write Conflict"][0], "2");
    EXPECT_EQ(serialized["UB Read Conflict"][1], "N/A");
    EXPECT_EQ(json["Files"][0]["Lines"][1]["UB Read Conflict"][0], "2");
    EXPECT_EQ(json["Files"][0]["Lines"][1]["UB Write Conflict"][0], "0");
    EXPECT_EQ(serialized.count("UB Bank Conflicts"), 0U);
    EXPECT_EQ(serialized.count("UB Bank Conflict Count"), 0U);
    EXPECT_EQ(serialized.count("UB Bank Read Conflict Count"), 0U);
    EXPECT_EQ(serialized.count("UB Bank Write Conflict Count"), 0U);
    const auto stringType = static_cast<int>(Utility::VisualizeBinDType::STRING);
    EXPECT_EQ(json["Files Dtype"]["Lines"]["UB Read Conflict"], stringType);
    EXPECT_EQ(json["Files Dtype"]["Lines"]["UB Write Conflict"], stringType);
    SimVisualizerConfig legacyConfig{path, mapping, 1, ChipProductType::ASCEND910B1};
    SimCodeToPc legacyCode{legacyConfig, center, names};
    legacyCode.CalCulate();
    const auto legacyFiles = legacyCode.GetCodeFile();
    ASSERT_EQ(legacyFiles.size(), 1U);
    EXPECT_TRUE(legacyFiles[0].lines[0].ubBank.empty());
    nlohmann::json legacy;
    auto legacyLine = legacyFiles[0].lines[0];
    legacyLine.ToJson(legacy);
    EXPECT_EQ(legacy.count("UB Read Conflict"), 0U);
    EXPECT_EQ(legacy.count("UB Write Conflict"), 0U);
}

TEST_F(UbBankPipeline, SourceLinesPropagateInvalidAndPreserveObservedZero) {
    const auto source = path + "/kernel.cpp";
    std::ofstream(source) << "void a() {}\nvoid b() {}\n";
    auto metrics = std::make_shared<UbBankConflictTable>();
    metrics->byPc[4].total = UbBankMetric{0, true, false};
    metrics->byPc[8].total = UbBankMetric{1, true, true};
    auto cores = std::make_shared<std::map<std::string, SimData>>();
    cores->emplace("core0.veccore0", SimData{Timing({Row(1, 4), Row(2, 8)}), nullptr, nullptr, nullptr, metrics});
    DataCenter center;
    ASSERT_TRUE(center.DataTableRegister(cores));
    Pc2CodeMap mapping;
    mapping.Insert({4, {source + ":1", source + ":2"}});
    mapping.Insert({8, {source + ":2"}});
    std::vector<std::string> names{"core0.veccore0"};
    SimVisualizerConfig config{path, mapping, 1, ChipProductType::ASCEND950PR_9599};
    SimCodeToPc code{config, center, names};
    code.CalCulate();
    const auto files = code.GetCodeFile();
    ASSERT_EQ(files.size(), 1U);
    ASSERT_EQ(files[0].lines.size(), 2U);
    EXPECT_EQ(files[0].lines[0].ubBank.at(0).total.Value(), "0");
    EXPECT_EQ(files[0].lines[1].ubBank.at(0).total.Value(), "N/A");
}

TEST(UbBankMetric, LegacySourceAggregateLayoutStaysCompatible)
{
    Serialization::CodeLine line{10, {0}, {0}, {1}, {1}, {{"0x0"}, {"0x4"}}};
    EXPECT_EQ(line.addrRange.at(1).at(0), "0x4");
    EXPECT_TRUE(line.ubReadConflict.empty());
    EXPECT_TRUE(line.ubWriteConflict.empty());
    EXPECT_TRUE(line.ubBank.empty());
}


TEST_F(UbBankPipeline, OfflineTextRestoresFilenameCoreAndEscapedValues)
{
    const auto file = path + "/dump/core17.veccore1.ub.dump";
    std::ofstream(file) <<
        "[info] [0000000100] [UB_RD_REQ] [VEC_LSU_R] req_id = 1 instr_id = 1 "
        "instr_name = RV_\\u0022LD master_id = 7 PC = 0x4\n"
        "[info] [0000000100] [VP_RECV] req_id = 1 addr = 0x80 bank = 4 bg = 4\n"
        "[info] [0000000101] [GRANT] req_id = 1 grt_type = RMW_RD "
        "uop_size = 32 uop_cnt = 8 grant_size = 256\n"
        "[info] [0000000102] [CFLT] req_id = 1 cflt_type = CFLT\n"
        "[info] [0000000103] [DONE] payload_unavailable = true\n"
        "[info] [UB_DUMP_END] version = 1 records = 5\n";
    DataCenter center;
    SimDataParserConfig config(path + "/dump", {"core17.veccore1", "core17.veccore1."},
        {}, false, false, ChipProductType::ASCEND950PR_9599);
    UbBankLogParser parser(center, config);
    ASSERT_EQ(parser.Run(), PluginErrorCode::SUCCESS);
    const auto table = center.GetDbPtr<UbBankLogTable>();
    ASSERT_NE(table, nullptr);
    ASSERT_FALSE(table->invalid);
    ASSERT_EQ(table->logs.size(), 5U);
    EXPECT_EQ(table->logs[0].coreId, 17U);
    EXPECT_EQ(table->logs[0].subCoreId, 2U);
    EXPECT_STREQ(table->logs[0].instrName, "RV_\"LD");
    EXPECT_EQ(table->logs[0].pc, 4U);
    EXPECT_EQ(table->logs[1].bg, 4U);
    EXPECT_STREQ(table->logs[2].description, "RMW_RD");
    EXPECT_STREQ(table->logs[0].description, "VEC_LSU_R");
    EXPECT_EQ(table->logs[0].masterId, 7U);
    EXPECT_EQ(table->logs[1].addr, 0x80U);
    EXPECT_EQ(table->logs[1].bank, 4U);
    EXPECT_EQ(table->logs[2].uopSize, 32U);
    EXPECT_EQ(table->logs[2].uopCount, 8U);
    EXPECT_EQ(table->logs[2].grantSize, 256U);
    EXPECT_EQ(table->logs[3].kind, Common::UbReqLogKind::CONFLICT);
    EXPECT_EQ(table->logs[3].reqId, 1U);
    EXPECT_STREQ(table->logs[3].description, "CFLT");
    EXPECT_EQ(table->logs[4].kind, Common::UbReqLogKind::DONE);
}

TEST_F(UbBankPipeline, ReceiverDumpRoundTripsFieldsAndSelectedSubcores)
{
    using Kind = Common::UbReqLogKind;
    auto request = Wire(Kind::REQUEST, UINT64_MAX);
    request.time = UINT64_MAX;
    request.instrId = 827;
    request.pc = UINT64_MAX;
    request.masterId = UINT32_MAX;
    std::strcpy(request.instrName, "V[0]\\path\t\r\n\"");
    std::strcpy(request.description, "MTE_W");
    auto bank = Wire(Kind::BANK, UINT64_MAX);
    bank.addr = UINT64_MAX;
    bank.bank = bank.bg = UINT32_MAX;
    auto grant = Wire(Kind::GRANT, UINT64_MAX);
    grant.uopSize = grant.uopCount = UINT32_MAX;
    grant.grantSize = UINT64_MAX;
    std::strcpy(grant.description, "rmw_wr");
    auto conflict = Wire(Kind::CONFLICT, UINT64_MAX);
    std::strcpy(conflict.description, "CFLT\n[blocked]");
    const auto done = Wire(Kind::DONE, 0);
    RealTimeUbBankParser receiver(GetParseContext({0}));
    receiver.Start();
    for (uint32_t sub : {0, 1, 2}) {
        for (auto log : {request, bank, grant, conflict, done}) {
            log.subCoreId = sub;
            receiver.SetUbBankLog(log);
            log.coreId = 1;
            receiver.SetUbBankLog(log); // Excluded cores must not produce UB files.
        }
    }
    receiver.Stop();
    std::map<std::string, std::shared_ptr<DataCenter>> centers;
    receiver.Merge(centers, true);
    EXPECT_FALSE(std::experimental::filesystem::exists(path + "/dump/core0.veccore0.ub.dump"));
    receiver.Merge(centers, true, path + "/dump");
    EXPECT_TRUE(centers.empty()); // Dumping raw data cannot create unpaired instruction rows.
    for (uint32_t sub : {0, 1, 2}) {
        const std::string core = std::string("core0.") + Common::GetDvcSubCoreName(sub);
        DataCenter center;
        SimDataParserConfig config(path + "/dump", {core, core + "."}, {}, false, false,
            ChipProductType::ASCEND950PR_9599);
        UbBankLogParser parser(center, config);
        ASSERT_EQ(parser.Run(), PluginErrorCode::SUCCESS);
        const auto input = center.GetDbPtr<UbBankLogTable>();
        ASSERT_NE(input, nullptr);
        ASSERT_EQ(input->logs.size(), 5U);
        EXPECT_FALSE(input->invalid);
        EXPECT_EQ(input->logs[0].subCoreId, sub);
        EXPECT_EQ(input->logs[0].time, UINT64_MAX);
        EXPECT_EQ(input->logs[0].reqId, UINT64_MAX);
        EXPECT_EQ(input->logs[0].instrId, 827U);
        EXPECT_EQ(input->logs[0].pc, UINT64_MAX);
        EXPECT_EQ(input->logs[0].masterId, UINT32_MAX);
        EXPECT_STREQ(input->logs[0].instrName, request.instrName);
        EXPECT_STREQ(input->logs[0].description, "MTE_W");
        EXPECT_EQ(input->logs[1].addr, UINT64_MAX);
        EXPECT_EQ(input->logs[1].bank, UINT32_MAX);
        EXPECT_EQ(input->logs[1].bg, UINT32_MAX);
        EXPECT_EQ(input->logs[2].grantSize, UINT64_MAX);
        EXPECT_EQ(input->logs[2].uopCount, UINT32_MAX);
        EXPECT_EQ(input->logs[2].uopSize, UINT32_MAX);
        EXPECT_STREQ(input->logs[2].description, "rmw_wr");
        EXPECT_STREQ(input->logs[3].description, conflict.description);
        EXPECT_EQ(input->logs[4].kind, Kind::DONE);
        EXPECT_EQ(input->logs[4].reqId, 0U);
        struct stat info {};
        ASSERT_EQ(stat((path + "/dump/" + core + ".ub.dump").c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0640U);
        EXPECT_FALSE(std::experimental::filesystem::exists(path + "/dump/core1." + Common::GetDvcSubCoreName(sub) + ".ub.dump"));
    }
}

TEST_F(UbBankPipeline, DumpPreservesMasterTypesAndOriginalInvalidUtf8Bytes)
{
    UbBankLogTable input;
    for (const char *master : {"MTE_R", "VEC_LSU_R", "MTE_W", "VEC_LSU_W", "FUTURE_MASTER"}) {
        auto log = Wire(Common::UbReqLogKind::REQUEST);
        std::strcpy(log.description, master);
        const std::string name(63, 'x');
        std::copy_n(name.c_str(), name.size() + 1, log.instrName);
        input.logs.push_back(log);
    }
    auto invalid = Wire(Common::UbReqLogKind::REQUEST);
    std::fill_n(invalid.instrName, 63, 'x'); invalid.instrName[62] = static_cast<char>(0xff);
    invalid.instrName[63] = '\0';
    std::fill_n(invalid.description, 63, 'y'); invalid.description[62] = static_cast<char>(0xff);
    invalid.description[63] = '\0';
    input.logs.push_back(invalid);
    input.logs.push_back(Wire(Common::UbReqLogKind::BANK, 2));
    const auto file = path + "/dump/core0.veccore0.ub.dump";
    ASSERT_TRUE(WriteUbBankDump(file, input));
    std::ifstream stream(file);
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    for (const char *prefix : {"[UB_RD_REQ] [MTE_R]", "[UB_RD_REQ] [VEC_LSU_R]",
        "[UB_WR_REQ] [MTE_W]", "[UB_WR_REQ] [VEC_LSU_W]", "[UB_REQ] [FUTURE_MASTER]"}) {
        EXPECT_NE(text.find(prefix), std::string::npos);
    }
    EXPECT_NE(text.find("[text_encoding=hex-v1] [UB_REQ]"), std::string::npos);
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), input.logs.size() + 1);
    DataCenter center;
    SimDataParserConfig config(path + "/dump", {"core0.veccore0", "core0.veccore0."},
        {}, false, false, ChipProductType::ASCEND950PR_9599);
    UbBankLogParser parser(center, config);
    ASSERT_EQ(parser.Run(), PluginErrorCode::SUCCESS);
    const auto restored = center.GetDbPtr<UbBankLogTable>();
    ASSERT_NE(restored, nullptr);
    ASSERT_FALSE(restored->invalid);
    ASSERT_EQ(restored->logs.size(), input.logs.size());
    EXPECT_STREQ(restored->logs[5].instrName, invalid.instrName);
    EXPECT_STREQ(restored->logs[5].description, invalid.description);
    EXPECT_EQ(restored->logs.back().reqId, 2U);
}

TEST_F(UbBankPipeline, DumpFilesCloseOnFailureAndPartialInputHasNoCompletionFooter)
{
    auto countFds = [] {
        return std::distance(std::experimental::filesystem::directory_iterator("/proc/self/fd"),
            std::experimental::filesystem::directory_iterator{});
    };
    const auto before = countFds();
    const auto file = path + "/dump/core0.veccore0.ub.dump";
    UbBankLogTable input;
    input.logs.push_back(Wire(Common::UbReqLogKind::DONE, 0));
    input.invalid = true;
    for (size_t i = 0; i < 10; ++i) {
        ASSERT_TRUE(WriteUbBankDump(file, input));
        EXPECT_EQ(countFds(), before);
    }
    {
        std::ifstream stream(file);
        const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        EXPECT_EQ(text.find(UB_REQ_DUMP_END), std::string::npos);
    }
    std::string warnings;
    {
        Utility::LogCaptureGuard capture(&warnings);
        EXPECT_FALSE(WriteUbBankDump(path + "/missing/file.ub.dump", input));
        EXPECT_FALSE(WriteUbBankDump(path + "/dump", input));
        input.logs.front().version = 2;
        EXPECT_FALSE(WriteUbBankDump(file, input));
    }
    EXPECT_EQ(countFds(), before);
    input.invalid = false;
    input.logs.front().version = 1;
    ASSERT_TRUE(WriteUbBankDump(file, input));
    EXPECT_EQ(countFds(), before);
    std::ifstream stream(file);
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    EXPECT_NE(text.find("[info] [UB_DUMP_END] version = 1 records = 1\n"), std::string::npos);
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 2);
}

TEST_F(UbBankPipeline, IncompleteDumpWarnsOnceAfterTheCoreIsCalculated)
{
    const std::string core = "core0.veccore0";
    std::ofstream(path + "/dump/" + core + ".ub.dump") <<
        "[info] [100] [UB_RD_REQ] [VEC_LSU_R] req_id = 1 instr_id = 1 instr_name = RV_VLD master_id = 0 PC = 0x4\n"
        "[info] [100] [VP_RECV] req_id = 1 addr = 0x0 bank = 0 bg = 0\n"
        "[info] [100] [UB_RD_REQ] [VEC_LSU_R] req_id = 2 instr_id = 2 instr_name = RV_VLD master_id = 0 PC = 0x8\n"
        "invalid callback line\n";
    DataCenter center;
    center.DataTableRegister(Timing({Row(1, 4)}));
    SimDataParserConfig parserConfig(path + "/dump", {core, core + "."},
        {}, false, false, ChipProductType::ASCEND950PR_9599);
    UbBankLogParser parser(center, parserConfig);
    InstrDetailConfig calculatorConfig{ChipProductType::ASCEND950PR_9599};
    UbBankConflictCalculator calculator(center, calculatorConfig);
    std::string logs;
    {
        Utility::LogCaptureGuard capture(&logs);
        EXPECT_EQ(parser.Run(), PluginErrorCode::SUCCESS);
        EXPECT_EQ(logs.find("[WARN]"), std::string::npos);
        EXPECT_EQ(calculator.Run(), PluginErrorCode::SUCCESS);
    }
    const auto warning = logs.find("UB Bank data incomplete:");
    EXPECT_NE(warning, std::string::npos);
    EXPECT_EQ(logs.find("UB Bank data incomplete:", warning + 1), std::string::npos);
    EXPECT_NE(logs.find("core=core0.veccore0 input_complete=0"), std::string::npos);
    EXPECT_EQ(center.GetDbPtr<UbBankConflictTable>()->byPc.at(4).total.Value(), "0（数据不完整）");
}

TEST_F(UbBankPipeline, LargeOfflineDumpKeepsTailEventsAndCompleteness)
{
    const std::string file = path + "/dump/core0.veccore0.ub.dump";
    const std::string bank = "[info] [100] [VP_RECV] req_id = 1 addr = 0x0 bank = 0 bg = 0\n";
    constexpr size_t previousSizeLimit = 64U * 1024U * 1024U;
    const size_t bankRecords = previousSizeLimit / bank.size() + 1;
    std::ofstream output(file);
    output << "[info] [100] [UB_RD_REQ] [VEC_LSU_R] req_id = 1 instr_id = 1 "
              "instr_name = RV_VLD master_id = 0 PC = 0x4\n";
    for (size_t i = 0; i < bankRecords; ++i) {
        output << bank;
    }
    output << "[info] [100] [UB_RD_REQ] [VEC_LSU_R] req_id = 2 instr_id = 2 "
              "instr_name = RV_VLD master_id = 0 PC = 0x8\n"
              "[info] [100] [VP_RECV] req_id = 2 addr = 0x0 bank = 1 bg = 0\n"
              "[info] [101] [GRANT] req_id = 1 grt_type = RD uop_size = 32 uop_cnt = 1 grant_size = 32\n"
              "[info] [101] [GRANT] req_id = 2 grt_type = RD uop_size = 32 uop_cnt = 1 grant_size = 32\n"
           << "[info] [UB_DUMP_END] version = 1 records = " << bankRecords + 5 << '\n';
    ASSERT_TRUE(output.good());
    ASSERT_GT(output.tellp(), static_cast<std::streamoff>(previousSizeLimit));
    output.close();
    DataCenter center;
    center.DataTableRegister(Timing({Row(1, 4)}));
    SimDataParserConfig parserConfig(path + "/dump", {"core0.veccore0", "core0.veccore0."},
        {}, false, false, ChipProductType::ASCEND950PR_9599);
    UbBankLogParser parser(center, parserConfig);
    ASSERT_EQ(parser.Run(), PluginErrorCode::SUCCESS);
    const auto input = center.GetDbPtr<UbBankLogTable>();
    ASSERT_NE(input, nullptr);
    EXPECT_FALSE(input->invalid);
    ASSERT_EQ(input->logs.size(), bankRecords + 5);
    EXPECT_EQ(input->logs.back().reqId, 2U);
    InstrDetailConfig config{ChipProductType::ASCEND950PR_9599};
    UbBankConflictCalculator calculator(center, config);
    ASSERT_EQ(calculator.Run(), PluginErrorCode::SUCCESS);
    const auto result = center.GetDbPtr<UbBankConflictTable>();
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->byPc.at(4).read.Value(), "1");
}

TEST_F(UbBankPipeline, OfflineFileEntryUsesTheSameCalculatorAndPairedAdmission)
{
    const std::string core = "core0.veccore0";
    const std::string event = " (PC: 0x4) RVECLD : (Binary: 0x00180008) (ID: 1) RV_VLD\n";
    std::ofstream(path + "/dump/" + core + ".instr_popped_log.dump") << "[info] [90]" << event;
    std::ofstream(path + "/dump/" + core + ".instr_log.dump") << "[info] [110]" << event;
    std::ofstream(path + "/dump/" + core + ".ub.dump") <<
        "[info] [100] [UB_RD_REQ] [VEC_LSU_R] req_id = 1 instr_id = 1 instr_name = RV_VLD master_id = 0 PC = 0x4\n"
        "[info] [100] [UB_RD_REQ] [VEC_LSU_R] req_id = 2 instr_id = 2 instr_name = RV_VLD master_id = 0 PC = 0x8\n"
        "[info] [100] [VP_RECV] req_id = 1 addr = 0x0 bank = 1 bg = 4\n"
        "[info] [100] [VP_RECV] req_id = 2 addr = 0x0 bank = 2 bg = 4\n"
        "[info] [101] [GRANT] req_id = 1 grt_type = RD uop_size = 32 uop_cnt = 1 grant_size = 32\n"
        "[info] [101] [GRANT] req_id = 2 grt_type = WR uop_size = 32 uop_cnt = 1 grant_size = 32\n"
        "[info] [UB_DUMP_END] version = 1 records = 6\n";
    SimParseContext context{};
    context.dumpPath = path + "/dump";
    context.outputPath = path;
    context.chipType = ChipProductType::ASCEND950PR_9599;
    context.coresNamePair.emplace(core, core + ".");
    auto combined = std::make_shared<DataCenter>();
    std::shared_ptr<Pc2CodeMap> mapping;
    ASSERT_TRUE(ParseDumpFile(context, combined, mapping, 2));
    const auto cores = combined->GetDbPtr<std::map<std::string, SimData>>();
    ASSERT_NE(cores, nullptr);
    ASSERT_EQ(cores->size(), 1U);
    const auto result = cores->at(core).ubBank;
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(result->byPc.at(4).read.Value(), "0");
    EXPECT_EQ(result->byPc.at(4).write.Value(), "1");
    EXPECT_EQ(result->byPc.count(8), 0U); // Unpaired competitors cannot create instruction rows.

    RealTimeUbBankParser realtime(GetParseContext());
    realtime.Start();
    realtime.SetUbBankLog(Wire(Common::UbReqLogKind::REQUEST, 1));
    realtime.SetUbBankLog(Wire(Common::UbReqLogKind::REQUEST, 2));
    for (uint64_t id : {1, 2}) {
        auto bank = Wire(Common::UbReqLogKind::BANK, id);
        bank.bg = 4;
        bank.bank = id;
        realtime.SetUbBankLog(bank);
    }
    for (uint64_t id : {1, 2}) {
        auto grant = Wire(Common::UbReqLogKind::GRANT, id);
        std::strcpy(grant.description, id == 1 ? "RD" : "WR");
        realtime.SetUbBankLog(grant);
    }
    realtime.Stop();
    auto realtimeCenter = std::make_shared<DataCenter>();
    realtimeCenter->DataTableRegister(Timing({Row(1, 4)}));
    realtime.Merge({{core, realtimeCenter}}, true);
    CalCulateDetail(*realtimeCenter, context.chipType, context.metricsConfig, 1);
    const auto realtimeResult = realtimeCenter->GetDbPtr<UbBankConflictTable>();
    ASSERT_NE(realtimeResult, nullptr);
    EXPECT_EQ(realtimeResult->byPc.at(4).total.Value(), result->byPc.at(4).total.Value());
    EXPECT_EQ(realtimeResult->byPc.at(4).read.Value(), result->byPc.at(4).read.Value());
    EXPECT_EQ(realtimeResult->byPc.at(4).write.Value(), result->byPc.at(4).write.Value());
    nlohmann::json onlineArgs, offlineArgs;
    AddUbBankArgs(onlineArgs, Row(1, 4), realtimeResult.get());
    AddUbBankArgs(offlineArgs, Row(1, 4), result.get());
    EXPECT_EQ(onlineArgs, offlineArgs);
    EXPECT_EQ(offlineArgs["ub_bank_conflict_locations"],
        "PC 0x8 | Type: Write | Conflicts: 1 | Banks (self -> peer): BG 4 [1] -> [2]");
    EXPECT_EQ(offlineArgs["ub_bank_conflicts"], "1 (Read: 0, Write: 1)");
    EXPECT_EQ(offlineArgs.size(), 2U);

    // A missing completion footer stays unavailable through the real file entry.
    const auto ubFile = path + "/dump/" + core + ".ub.dump";
    std::ifstream input(ubFile);
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();
    std::ofstream(ubFile) << text.substr(0, text.find("[info] [UB_DUMP_END]"));
    combined = std::make_shared<DataCenter>();
    ASSERT_TRUE(ParseDumpFile(context, combined, mapping, 2));
    const auto invalid = combined->GetDbPtr<std::map<std::string, SimData>>();
    ASSERT_NE(invalid, nullptr);
    ASSERT_NE(invalid->at(core).ubBank, nullptr);
    EXPECT_EQ(invalid->at(core).ubBank->byPc.at(4).total.Value(), "1（数据不完整）");

    std::ofstream(path + "/dump/" + core + ".instr_popped_log.dump");
    combined = std::make_shared<DataCenter>();
    ASSERT_TRUE(ParseDumpFile(context, combined, mapping, 2));
    const auto unpaired = combined->GetDbPtr<std::map<std::string, SimData>>();
    ASSERT_NE(unpaired, nullptr);
    EXPECT_TRUE(unpaired->empty());
}

TEST_F(UbBankPipeline, NoUbDataKeepsOldA5SchemaAndZeroDataKeepsMissingCoreSlots)
{
    const auto source = path + "/kernel.cpp";
    std::ofstream(source) << "void kernel() {}\n";
    auto cores = std::make_shared<std::map<std::string, SimData>>();
    (*cores)["core0.veccore0"].instrs = Timing({Row(1, 4)});
    DataCenter center;
    ASSERT_TRUE(center.DataTableRegister(cores));
    Pc2CodeMap mapping;
    mapping.Insert({4, {source + ":1"}});
    std::vector<std::string> names{"core0.veccore0", "core1.veccore0"};
    SimVisualizerConfig config{path, mapping, 1, ChipProductType::ASCEND950PR_9599};
    for (const bool available : {false, true}) {
        if (available) {
            auto metrics = std::make_shared<UbBankConflictTable>();
            metrics->byPc[4] = {{0, true, false}, {0, true, false}, {0, true, false}};
            (*cores)["core0.veccore0"].ubBank = metrics;
        }
        SimPcToCode pc{config, center, names};
        SimCodeToPc code{config, center, names};
        pc.CalCulate();
        code.CalCulate();
        const auto rows = pc.GetInstrInfo();
        const auto files = code.GetCodeFile();
        ASSERT_EQ(rows.size(), 1U);
        ASSERT_EQ(files.size(), 1U);
        nlohmann::json instruction, line;
        rows[0].ToJson(instruction, false, false);
        auto sourceLine = files[0].lines.at(0);
        sourceLine.ToJson(line);
        EXPECT_EQ(rows[0].ubBank.empty(), !available);
        EXPECT_EQ(sourceLine.ubBank.empty(), !available);
        EXPECT_EQ(line.count("UB Read Conflict"), available ? 1U : 0U);
        if (available) {
            for (const auto &json : {instruction, line}) {
                EXPECT_EQ(json["UB Read Conflict"][0], "0");
                EXPECT_EQ(json["UB Write Conflict"][0], "0");
                EXPECT_EQ(json["UB Read Conflict"][1], "N/A");
            }
        } else {
            EXPECT_EQ(instruction["UB Read Conflict"][0], -1);
            EXPECT_TRUE(instruction["UB Read Conflict"][0].is_number_integer());
        }
    }
}
