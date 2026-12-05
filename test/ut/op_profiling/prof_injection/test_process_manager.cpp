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


#include <gtest/gtest.h>
#include "mockcpp/mockcpp.hpp"

#include "prof_injection/device_process_manager.h"
#include "common/prof_args.h"

using namespace ProfStub;

TEST(DeviceProcessManager, test_ProcessKernelEvent_with_empty_packet_expect_empty)
{
    DeviceProcessManager manager;
    auto res = manager.ProcessKernelEvent(nullptr, 0);
    ASSERT_EQ(res, "\n");
}

TEST(DeviceProcessManager, test_ProcessKernelEvent_not_reach_skip_times_expect_empty)
{
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    // profSkipTimes_ = 1
    Common::ProfConfig profConfig{"", "", 1, 1};
    manager.SetProfConfig(profConfig);
    Packet::Payload payload{.profDataPathConfig={"kernelName", 0}};
    MOCKER(&Packet::GetPayload)
            .stubs()
            .will(returnValue(payload));
    auto res = manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    ASSERT_EQ(res, "\n");
}

TEST(DeviceProcessManager, test_ProcessKernelEvent_has_reach_max_times_expect_empty)
{
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    // profMaxTimes_ = 1
    Common::ProfConfig profConfig{"", "", 1, 0};
    manager.SetProfConfig(profConfig);
    Packet::Payload payload{.profDataPathConfig={"kernelName", 0}};
    MOCKER(&Packet::GetPayload)
            .stubs()
            .will(returnValue(payload));
    manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    auto res = manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    ASSERT_EQ(res, "\n");
}

TEST(DeviceProcessManager, test_ProcessKernelEvent_kernel_name_check_failed_expect_empty)
{
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    // kernelName_ = "add"
    Common::ProfConfig profConfig{"", "add", 1, 0};
    manager.SetProfConfig(profConfig);
    Packet::Payload payload{.profDataPathConfig={"kernelName", 0}};
    MOCKER(&Packet::GetPayload)
            .stubs()
            .will(returnValue(payload));
    auto res = manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    ASSERT_EQ(res, "\n");
}

TEST(DeviceProcessManager, test_ProcessKernelEvent_need_prof_expect_path)
{
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    Common::ProfConfig profConfig{"", "add", 2, 0};
    manager.SetProfConfig(profConfig);
    Packet::Payload payload{.profDataPathConfig = {"add", 0, -1}};
    MOCKER(&Packet::GetPayload)
            .stubs()
            .will(returnValue(payload));
    auto res = manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    ASSERT_EQ(res, "device0/add/0/dump\n");

    GlobalMockObject::verify();
    Packet::Payload payloadWithStream{.profDataPathConfig = {"add", 0, 0}};
    MOCKER(&Packet::GetPayload).stubs().will(returnValue(payloadWithStream));
    res = manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    ASSERT_EQ(res, "device0/stream0/add/0/dump\n");
}

TEST(DeviceProcessManager, test_ProcessCtrl_has_reach_max_times_need_kill_expect_empty)
{
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    // profMaxTimes_ = 0
    Common::ProfConfig profConfig{"", "", 0, 0};
    manager.SetProfConfig(profConfig);
    Packet::Payload payload{.processCtrlReq={1, 0}};
    MOCKER(&Packet::GetPayload)
            .stubs()
            .will(returnValue(payload));
    auto res = manager.ProcessCtrl(std::make_shared<Packet>(0), 0);
    ASSERT_EQ(res, "\x1");
}

TEST(DeviceProcessManager, multistream_isolates_directories_and_matches_kernel_id_ordinal) {
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    Common::ProfConfig profConfig{"/out", "", 2, 1};
    ASSERT_TRUE(Common::ParseKernelIdSelectors("0:3:add:2|0:5:mul:1", profConfig.kernelIdSelectors_));
    manager.SetProfConfig(profConfig);

    auto sendReq = [&](const char *name, uint32_t devId, int32_t streamId) {
        GlobalMockObject::verify();
        Packet::Payload payload{};
        std::strncpy(payload.profDataPathConfig.kernelName, name, sizeof(payload.profDataPathConfig.kernelName) - 1);
        payload.profDataPathConfig.deviceId = devId;
        payload.profDataPathConfig.streamId = streamId;
        MOCKER(&Packet::GetPayload).stubs().will(returnValue(payload));
        return manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0);
    };

    // 第 1 次 launch 被 --launch-skip-before-match=1 跳过，不计入 matchOrdinal
    EXPECT_EQ(sendReq("add", 0, 3), "\n");
    // 跳过后的第 1 次命中 stream3 add（ordinal=2 未到）→ 跳过
    EXPECT_EQ(sendReq("add", 0, 3), "\n");
    // stream5 mul 第 1 次命中 → 分配 device0/stream5/mul/0/dump
    EXPECT_EQ(sendReq("mul", 0, 5), "/out/device0/stream5/mul/0/dump\n");
    // 第 2 次命中 stream3 add → 分配 device0/stream3/add/0/dump
    EXPECT_EQ(sendReq("add", 0, 3), "/out/device0/stream3/add/0/dump\n");
    EXPECT_TRUE(manager.CheckCollectionResults());

    GlobalMockObject::verify();
    Packet::Payload ctrlPayload{};
    ctrlPayload.processCtrlReq = {1, 0};
    MOCKER(&Packet::GetPayload).stubs().will(returnValue(ctrlPayload));
    EXPECT_EQ(manager.ProcessCtrl(std::make_shared<Packet>(0), 0), "\x1");
}

TEST(DeviceProcessManager, kernel_id_stops_at_launch_count_without_error) {
    GlobalMockObject::verify();
    DeviceProcessManager manager;
    Common::ProfConfig profConfig{"/out", "", 1, 0};
    ASSERT_TRUE(Common::ParseKernelIdSelectors("0:1:add:1|0:2:mul:1", profConfig.kernelIdSelectors_));
    manager.SetProfConfig(profConfig);

    Packet::Payload p1{};
    std::strncpy(p1.profDataPathConfig.kernelName, "add", sizeof(p1.profDataPathConfig.kernelName) - 1);
    p1.profDataPathConfig.deviceId = 0;
    p1.profDataPathConfig.streamId = 1;
    MOCKER(&Packet::GetPayload).stubs().will(returnValue(p1));
    EXPECT_EQ(manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0), "/out/device0/stream1/add/0/dump\n");

    GlobalMockObject::verify();
    Packet::Payload p2{};
    std::strncpy(p2.profDataPathConfig.kernelName, "mul", sizeof(p2.profDataPathConfig.kernelName) - 1);
    p2.profDataPathConfig.deviceId = 0;
    p2.profDataPathConfig.streamId = 2;
    MOCKER(&Packet::GetPayload).stubs().will(returnValue(p2));
    EXPECT_EQ(manager.ProcessKernelEvent(std::make_shared<Packet>(0), 0), "\n");
    EXPECT_TRUE(manager.CheckCollectionResults());
}
