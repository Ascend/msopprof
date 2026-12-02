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
TEST(UbBankConflict, SamePcUnpairedRequestsCannotContributeToTheTotal)
{
    Input in; in.Map(1,4); in.Map(2,4,false);
    in.Access(1); in.Access(2); in.Block();
    // Request 2 still competes, but its own contribution is not attributed.
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"1");
    in.Map(3,4,false); // It cannot add to the PC, but its missing BANK leaves possible competition unknown.
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"1（数据不完整）");
}
TEST(UbBankConflict, PairedSnapshotsDoNotMultiplyRequestTotals)
{
    Input in; in.Map(1,4); in.Access(1);
    in.paired.push_back(in.paired.front());
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0");
    EXPECT_EQ(in.Calculate().byPc.size(),1U);
}
TEST(UbBankConflict, LossAndInvalidVersionMarkConfirmedCountsIncomplete)
{
    Input in; in.Map(1,4); in.Access(1); in.raw.invalid=true;
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0（数据不完整）");
    in.raw.invalid=false; auto bad=Wire(Common::UbReqLogKind::BANK); bad.version=2;
    in.raw.logs.push_back(bad);
    EXPECT_EQ(in.Calculate().byPc.at(4).total.Value(),"0（数据不完整）");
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
