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
#include <future>
#include "mockcpp/mockcpp.hpp"

#define private public
#include "communication/communication.h"
#undef private

TEST(Interface, test_send_msg_asyn)
{
    GlobalMockObject::verify();
    MOCKER(&std::condition_variable::notify_one)
        .expects(once())
        .will(ignoreReturnValue());
    Communication::Communication communication;
    std::string testStr = "test";
    communication.SendMsgAsyn(0, testStr);
    GlobalMockObject::verify();
}

TEST(Interface, test_receive_msg_success) {
    Communication::Communication communication;
    communication.runFlag_ = true;
    const std::string expected = "testStr";
    std::string chunk = expected;
    size_t sender = 1;
    communication.MsgHandle(sender, chunk);
    size_t clientId = 0;
    std::string received;
    EXPECT_EQ(communication.ReceiveMsg(clientId, received), expected.size());
    EXPECT_EQ(received, expected);
    EXPECT_EQ(clientId, sender);
}

TEST(Interface, receive_queue_resumes_when_space_is_available) {
    Communication::Communication communication(2);
    communication.runFlag_ = true;
    size_t sender = 1;
    for (size_t i = 0; i < 2; ++i) {
        std::string chunk = "queued";
        communication.MsgHandle(sender, chunk);
    }
    std::promise<void> producerStarted;
    auto started = producerStarted.get_future();
    auto pending = std::async(std::launch::async, [&] {
        std::string chunk = "next";
        producerStarted.set_value();
        communication.MsgHandle(sender, chunk);
    });
    EXPECT_EQ(started.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_EQ(pending.wait_for(std::chrono::milliseconds(50)), std::future_status::timeout);

    size_t clientId = 0;
    std::string received;
    EXPECT_EQ(communication.ReceiveMsg(clientId, received), 6);
    EXPECT_EQ(received, "queued");
    EXPECT_EQ(pending.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    communication.Stop();
    pending.get();
    for (size_t i = 1; i < 2; ++i) {
        ASSERT_EQ(communication.ReceiveMsg(clientId, received), 6);
        EXPECT_EQ(received, "queued");
    }
    EXPECT_EQ(communication.ReceiveMsg(clientId, received), 4);
    EXPECT_EQ(received, "next");
}

TEST(Interface, stop_wakes_reader_when_receive_queue_is_full) {
    Communication::Communication communication(1);
    communication.runFlag_ = true;
    size_t sender = 1;
    std::string chunk = "queued";
    communication.MsgHandle(sender, chunk);
    auto pending = std::async(std::launch::async, [&] {
        std::string extra = "extra";
        communication.MsgHandle(sender, extra);
    });
    EXPECT_EQ(pending.wait_for(std::chrono::milliseconds(50)), std::future_status::timeout);
    communication.Stop();
    const auto status = pending.wait_for(std::chrono::seconds(2));
    EXPECT_EQ(status, std::future_status::ready);
    if (status != std::future_status::ready) {
        communication.receiveSpaceCv_.notify_all();
    }
    pending.get();
    EXPECT_EQ(communication.receiveMsgQueue_.size(), 1U);
    EXPECT_EQ(communication.receiveMsgQueue_.front().msg, "queued");
}
