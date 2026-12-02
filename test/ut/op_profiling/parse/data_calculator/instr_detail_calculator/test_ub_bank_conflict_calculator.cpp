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
#include "parse/data_parser/ub_bank_log_parser.h"
#include "parse/data_parser/real_time_data_parser.h"
#include "parse/data_parser/sim_dump_parser.h"
#include "log.h"

using namespace Profiling;
using namespace Profiling::Parse;
namespace {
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
