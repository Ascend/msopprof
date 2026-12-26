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


#include <cstdlib>
#include <unistd.h>
#include <gtest/gtest.h>
#include "mockcpp/mockcpp.hpp"

#include "filesystem.h"
#include "ascend_helper.h"
#include "json_parser.h"
#include "common/prof_args.h"
#include "common/hal_helper.h"
#include "filesystem.h"
#define private public
#include "argparser/arg_checker.h"
#include "argparser/arg_normalize.h"
#undef private
#include "argparser/arg_normalize.h"

using namespace Common;
using namespace Parser;

class AscendEnvSetter {
public:
    AscendEnvSetter(std::string const &value)
    {
        char const *env = getenv("ASCEND_HOME_PATH");
        origin_ = env == nullptr ? "" : env;
        setenv("ASCEND_HOME_PATH", value.c_str(), 1);
    }
    ~AscendEnvSetter(void)
    {
        setenv("ASCEND_HOME_PATH", origin_.c_str(), 1);
    }
private:
    std::string origin_;
};

class LdLibraryPathSetter {
public:
    explicit LdLibraryPathSetter(const std::string &value) {
        const char *env = getenv("LD_LIBRARY_PATH");
        isSet_ = env != nullptr;
        origin_ = env == nullptr ? "" : env;
        setenv("LD_LIBRARY_PATH", value.c_str(), 1);
    }
    ~LdLibraryPathSetter() {
        if (isSet_) {
            setenv("LD_LIBRARY_PATH", origin_.c_str(), 1);
        } else {
            unsetenv("LD_LIBRARY_PATH");
        }
    }

private:
    bool isSet_{false};
    std::string origin_;
};

namespace {
bool ParseA5KernelPathStub(const std::string &, std::string &kernelPath) {
    kernelPath = "./a5_kernel.o";
    return true;
}

bool ParseOtherKernelPathStub(const std::string &, std::string &kernelPath) {
    kernelPath = "./other_kernel.o";
    return true;
}

bool DetectA5KernelStub(const std::string &, bool &isAscend950) {
    isAscend950 = true;
    return true;
}

bool DetectOtherKernelStub(const std::string &, bool &isAscend950) {
    isAscend950 = false;
    return true;
}
} // namespace

TEST(ArgChecker, args_with_onboard_run_mode_expect_check_success)
{
    ProfArgs args;
    args.runMode = "device";
    std::string msg;
    ArgChecker checker("device");

    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND910B));
    ASSERT_TRUE(checker.CheckRunModeValid(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_onboard_run_mode_expect_check_fail)
{
    ProfArgs args;
    args.runMode = "device";
    std::string msg;
    ArgChecker checker("device");

    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::END_TYPE));
    ASSERT_FALSE(checker.CheckRunModeValid(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_unknown_run_mode_expect_unexpected_run_mode_error)
{
    ProfArgs args;
    args.runMode = "unknown";
    std::string msg;
    ArgChecker checker("unknown");
    ASSERT_FALSE(checker.CheckRunModeValid(args, msg));
    ASSERT_NE(msg.find("unexpected run mode"), std::string::npos);
}

TEST(ArgChecker, args_with_no_ASCEND_HOME_PATH_expect_get_simulators_failed)
{
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");

    AscendEnvSetter setter("");
    ASSERT_FALSE(checker.CheckRunModeValid(args, msg));
    ASSERT_NE(msg.find("get simulators from ascend path failed"), std::string::npos);
}

TEST(ArgChecker, args_with_no_simulator_path_expect_get_simulators_failed)
{
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");

    AscendEnvSetter setter("./");
    ASSERT_FALSE(checker.CheckRunModeValid(args, msg));
    ASSERT_NE(msg.find("get simulators from ascend path failed"), std::string::npos);
}

TEST(ArgChecker, args_with_recorgnized_simulator_type_expect_check_success)
{
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");

    mkdir("/tmp/tools", 0755);
    mkdir("/tmp/tools/simulator", 0755);
    mkdir("/tmp/tools/simulator/Ascend910", 0755);

    AscendEnvSetter setter("/tmp");
    ASSERT_TRUE(checker.CheckRunModeValid(args, msg));

    rmdir("/tmp/tools/simulator/Ascend910");
    rmdir("/tmp/tools/simulator");
    rmdir("/tmp/tools");
}

TEST(ArgChecker, args_with_empty_cmd_expect_no_specific_user_program_error)
{
    ProfArgs args;
    std::string msg;
    ArgChecker checker("");
    ASSERT_FALSE(checker.CheckApplicationValid(args, msg));
    ASSERT_NE(msg.find("Input parameter config, export and application can not be used together or empty at the same time"), std::string::npos);
}

TEST(ArgChecker, args_with_no_application_cmd_expect_error)
{
    ProfArgs args;
    std::string msg;
    ArgChecker checker("");
    args.cmd = {"./app="};
    ASSERT_FALSE(checker.CheckApplicationValid(args, msg));
    ASSERT_FALSE(msg.empty());
}

TEST(ArgChecker, args_with_args_path_and_cmd_expect_can_not_specified_together_error)
{
    ProfArgs args;
    args.argConfig = { "unknown" };
    args.cmd = { "unknown" };
    std::string msg;
    ArgChecker checker("unknown");

    ASSERT_FALSE(checker.CheckApplicationValid(args, msg));
    ASSERT_NE(msg.find("Input parameter config, export and application can not be used together or empty at the same time"), std::string::npos);
}

TEST(ArgChecker, export_with_application_and_confg_expect_false)
{
    mkdir("/tmp/dump1", 0664);
    ProfArgs args;
    args.argConfig = "/tmp/dump1";
    std::string msg;
    ArgChecker checker("");
    args.argExport = "/tmp/dump1";
    ASSERT_FALSE(checker.CheckApplicationValid(args, msg));

    args.argConfig = "";
    args.cmd = {"test"};
    ASSERT_FALSE(checker.CheckApplicationValid(args, msg));
    rmdir("/tmp/dump1");
}

TEST(ArgChecker, args_with_kernel_name_expect_check_failed)
{
    ProfArgs args;
    args.argConfig = { "unknown" };
    args.argKernelName = { "unknown" };
    std::string msg;
    ArgChecker checker("unknown");
    ASSERT_FALSE(checker.CheckKernelNameValid(args, msg));
}

TEST(ArgChecker, application_with_kernel_name_expect_check_success)
{
    ProfArgs args;
    args.argApplication = { "unknown" };
    args.argKernelName = { "unknown" };
    std::string msg;
    ArgChecker checker("unknown");
    ASSERT_TRUE(checker.CheckKernelNameValid(args, msg));
}

TEST(ArgChecker, application_with_invalid_kernel_name_expect_check_failed)
{
    ProfArgs args;
    args.argApplication = { "unknown" };
    args.argKernelName = "a=a";
    std::string msg;
    ArgChecker checker("unknown");
    ASSERT_FALSE(checker.CheckKernelNameValid(args, msg));
}

TEST(ArgChecker, application_with_too_long_kernel_name_expect_check_failed)
{
    ProfArgs args;
    args.argApplication = { "unknown" };
    args.argKernelName = std::string(1025, 'a');
    std::string msg;
    ArgChecker checker("unknown");
    ASSERT_FALSE(checker.CheckKernelNameValid(args, msg));
}

TEST(ArgChecker, test_CheckMstxInclude_with_only_mstx_include_expect_check_failed)
{
    ProfArgs args;
    args.argMstxInclude = "message1|message2";
    args.argMstx = "false";
    std::string msg;
    ArgChecker checker("");
    ASSERT_FALSE(checker.CheckMstxInclude(args, msg));
    ASSERT_TRUE(msg.find("--mstx-include only support when --mstx=true") != std::string::npos);
}

TEST(ArgChecker, test_CheckMstxInclude_with_normal_mstx_usage_expect_check_success)
{
    ProfArgs args;
    args.argMstxInclude = "message1|message2";
    args.argMstx = "true";
    std::string msg;
    ArgChecker checker("");
    ASSERT_TRUE(checker.CheckMstxInclude(args, msg));
}

TEST(ArgChecker, test_CheckMstxInclude_with_invalid_mstx_include_expect_check_failed)
{
    ProfArgs args;
    args.argMstxInclude = "message1,message2";
    args.argMstx = "true";
    std::string msg;
    ArgChecker checker("");
    ASSERT_FALSE(checker.CheckMstxInclude(args, msg));
    ASSERT_TRUE(msg.find("Support characters in one message are: A-Z a-z 0-9 _") != std::string::npos);
}

TEST(ArgChecker, test_CheckMstxInclude_with_too_long_kernel_name_expect_check_failed)
{
    ProfArgs args;
    args.argMstx = "true";
    args.argMstxInclude = std::string(1025, 'a');
    std::string msg;
    ArgChecker checker("");
    ASSERT_FALSE(checker.CheckMstxInclude(args, msg));
    ASSERT_TRUE(msg.find("--mstx-include input length exceeds limitation") != std::string::npos);
}

TEST(ArgChecker, replay_mode_return_should_be_true)
{
    ProfArgs args;
    args.argReplayMode = "application";
    std::string msg;
    ArgChecker checker("");
    ASSERT_TRUE(checker.CheckReplayMode(args, msg));

    args.argReplayMode = "kernel";
    ASSERT_TRUE(checker.CheckReplayMode(args, msg));

    MOCKER(&Common::HalHelper::GetPlatformType)
            .stubs()
            .will(returnValue(Common::ChipType::ASCEND910B));
    args.argReplayMode = "range";
    args.argMstx = "true";
    ASSERT_TRUE(checker.CheckReplayMode(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, replay_mode_return_should_be_false)
{
    ProfArgs args;
    args.argReplayMode = "app";
    std::string msg;
    ArgChecker checker("");
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));

    args.argReplayMode = "application";
    args.argAicMetrics.isDeviceToSimulator = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));

    MOCKER(&Common::HalHelper::GetPlatformType)
            .stubs()
            .will(returnValue(Common::ChipType::ASCEND910B));
    args.argReplayMode = "range";
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));

    args.argReplayMode = "range";
    args.argMstx = "true";
    args.argAicMetrics.isDeviceToSimulator = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));

    args.argReplayMode = "range";
    args.argMstx = "true";
    args.argAicMetrics.isDeviceToSimulator = false;
    args.argAicMetrics.isSource = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));

    args.argReplayMode = "range";
    args.argMstx = "true";
    args.argAicMetrics.isDeviceToSimulator = false;
    args.argAicMetrics.isSource = false;
    args.argAicMetrics.isMemoryDetail = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, ascend950_range_replay_with_unsupported_metrics_expect_return_false) {
    GlobalMockObject::verify();
    ProfArgs args;
    args.argReplayMode = "range";
    args.argMstx = "true";
    std::string msg;
    const std::string expectedMsg =
        "--aic-metrics=Source/PcSampling/Roofline/PipeTimeline/InstrTimeline is invalid when "
        "--replay-mode=range on Ascend 950";
    ArgChecker checker("");
    MOCKER(&Common::HalHelper::GetPlatformType).stubs().will(returnValue(Common::ChipType::ASCEND950));

    ASSERT_TRUE(checker.CheckReplayMode(args, msg));

    args.argAicMetrics.pcSamplingEnable = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));
    ASSERT_EQ(msg, expectedMsg);
    args.argAicMetrics.pcSamplingEnable = false;

    args.argAicMetrics.roofline = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));
    ASSERT_EQ(msg, expectedMsg);
    args.argAicMetrics.roofline = false;

    args.argAicMetrics.isSource = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));
    ASSERT_EQ(msg, expectedMsg);
    args.argAicMetrics.isSource = false;

    args.argAicMetrics.pipeTimelineEnable = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));
    ASSERT_EQ(msg, expectedMsg);
    args.argAicMetrics.pipeTimelineEnable = false;

    args.argAicMetrics.instrTimelineEnable = true;
    ASSERT_FALSE(checker.CheckReplayMode(args, msg));
    ASSERT_EQ(msg, expectedMsg);
    GlobalMockObject::verify();
}

TEST(ArgChecker, ascend910b_range_replay_with_roofline_expect_return_true) {
    GlobalMockObject::verify();
    ProfArgs args;
    args.argReplayMode = "range";
    args.argMstx = "true";
    args.argAicMetrics.roofline = true;
    std::string msg;
    ArgChecker checker("");
    MOCKER(&Common::HalHelper::GetPlatformType).stubs().will(returnValue(Common::ChipType::ASCEND910B));

    ASSERT_TRUE(checker.CheckReplayMode(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, config_with_launch_count_check)
{
    ProfArgs args;
    args.cmd = { "unknown" };
    std::string msg;
    ArgChecker checker("unknown");
    // launch count should in range [1, 5000]
    args.argLaunchCount = { "100" };
    ASSERT_TRUE(checker.CheckLaunchCount(args, msg));
    args.argLaunchCount = { "1" };
    ASSERT_TRUE(checker.CheckLaunchCount(args, msg));
    // launch count can not be 0
    args.argLaunchCount = { "0" };
    ASSERT_FALSE(checker.CheckLaunchCount(args, msg));
    // launch count string length cannot more than 4
    args.argLaunchCount = { "11111" };
    ASSERT_FALSE(checker.CheckLaunchCount(args, msg));
    // launch count illegal number
    args.argLaunchCount = { "-1" };
    ASSERT_FALSE(checker.CheckLaunchCount(args, msg));
    args.argLaunchCount = { "5001" };
    ASSERT_FALSE(checker.CheckLaunchCount(args, msg));
    // launch count not a number
    args.argLaunchCount = { "10a" };
    ASSERT_FALSE(checker.CheckLaunchCount(args, msg));
}

TEST(ArgChecker, args_with_launch_skip_before_match_check)
{
    ProfArgs args;
    args.cmd = { "unknown" };
    std::string msg;
    ArgChecker checker("unknown");
    args.argLaunchSkipBeforeMatch = { "0" };
    ASSERT_TRUE(checker.CheckLaunchSkipBeforeMatch(args, msg));
    args.argLaunchSkipBeforeMatch = { "1000" };
    ASSERT_TRUE(checker.CheckLaunchSkipBeforeMatch(args, msg));
    args.argLaunchSkipBeforeMatch = { "-1" };
    ASSERT_FALSE(checker.CheckLaunchSkipBeforeMatch(args, msg));
    args.argLaunchSkipBeforeMatch = { "10a" };
    ASSERT_FALSE(checker.CheckLaunchSkipBeforeMatch(args, msg));
}

TEST(ArgChecker, args_with_kill_check)
{
    ProfArgs args;
    std::string msg;
    ArgChecker checker("");
    // kill should be true/false
    args.argKill = { "true" };
    ASSERT_TRUE(checker.CheckKillAdvance(args, msg));
    args.argKill = { "false" };
    ASSERT_TRUE(checker.CheckKillAdvance(args, msg));
    args.argKill = { "false" };
    ASSERT_TRUE(checker.CheckKillAdvance(args, msg));
    // kill illegal
    args.argKill = { "off1" };
    ASSERT_FALSE(checker.CheckKillAdvance(args, msg));
}

TEST(ArgChecker, args_with_sim_soc_version_check_success)
{
    ProfArgs args;
    std::string msg;
    ArgChecker checker1("device");
    // no need to get simulators
    args.runMode = { "device" };
    ASSERT_TRUE(checker1.CheckSimSocVersion(args, msg));

    ArgChecker checker2("simulator");
    LdLibraryPathSetter ldLibraryPathSetter("");
    args.argSocVersion = { "" };
    args.runMode = { "simulator" };
    ASSERT_TRUE(checker2.CheckSimSocVersion(args, msg));
}

TEST(ArgChecker, args_with_sim_soc_version_in_chip_product_success)
{
    ProfArgs args;
    std::string msg;
    MOCKER(&Utility::GetAscendHomePath)
        .stubs()
        .will(returnValue(true));
    ArgChecker checker("simulator");
    args.argConfig = {"./config.json"};
    args.runMode = { "simulator" };
    args.argSocVersion = { "Ascend950DT_9573" };
    ASSERT_TRUE(checker.CheckSimSocVersion(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_ascend950_from_ld_library_path_requires_soc_version) {
    AscendEnvSetter ascendHomeSetter("/tmp");
    LdLibraryPathSetter ldLibraryPathSetter("/tmp/tools/simulator/dav_3510/lib");
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");

    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_TRUE(msg.find("Ascend950 simulator requires --soc-version") != std::string::npos);
}

TEST(ArgChecker, args_with_ascend950_binary_lib_path_requires_soc_version) {
    GlobalMockObject::verify();
    LdLibraryPathSetter ldLibraryPathSetter("");
    ProfArgs args;
    args.runMode = "simulator";
    args.cmd = {"./a5_operator"};
    std::string msg;
    ArgChecker checker("simulator");
    MOCKER(&Utility::GetAscend950SimulatorLibPath)
        .expects(once())
        .will(returnValue(true));

    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_TRUE(msg.find("Ascend950 simulator requires --soc-version") != std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_ascend960_from_ld_library_path_requires_soc_version) {
    AscendEnvSetter ascendHomeSetter("/tmp");
    LdLibraryPathSetter ldLibraryPathSetter("/tmp/tools/simulator/dav_9201/camodel");
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");

    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_NE(msg.find("Ascend960 simulator requires --soc-version"), std::string::npos);
}

TEST(ArgChecker, args_with_ascend960_binary_camodel_path_requires_soc_version) {
    GlobalMockObject::verify();
    LdLibraryPathSetter ldLibraryPathSetter("");
    ProfArgs args;
    args.runMode = "simulator";
    args.cmd = {"./a6_operator"};
    std::string msg;
    ArgChecker checker("simulator");
    MOCKER(&Utility::GetAscend960SimulatorCamodelPath).expects(once()).will(returnValue(true));

    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_NE(msg.find("Ascend960 simulator requires --soc-version"), std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, config_with_ascend950_kernel_requires_soc_version) {
    GlobalMockObject::verify();
    ProfArgs args;
    args.runMode = "simulator";
    args.argConfig = "./config.json";
    std::string msg;
    // config 在完整解析前只提取 kernel_path，并通过 ELF 结果强制 A5 显式指定 SoC。
    MOCKER(&Utility::ParseKernelPath).expects(once()).will(invoke(ParseA5KernelPathStub));
    MOCKER(&Utility::DetectAscend950Kernel).expects(once()).will(invoke(DetectA5KernelStub));
    MOCKER(&Utility::GetSocVersionFromEnvVar).stubs().will(returnValue(false));
    ArgChecker checker("simulator");

    EXPECT_FALSE(checker.CheckSimSocVersion(args, msg));
    EXPECT_NE(msg.find("Ascend950 simulator requires --soc-version"), std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, config_with_other_valid_kernel_keeps_legacy_soc_behavior) {
    GlobalMockObject::verify();
    ProfArgs args;
    args.runMode = "simulator";
    args.argConfig = "./config.json";
    std::string msg;
    // 非 A5 的合法 ELF 不改变旧逻辑：未指定 SoC 仍可继续进入后续校验。
    MOCKER(&Utility::ParseKernelPath).expects(once()).will(invoke(ParseOtherKernelPathStub));
    MOCKER(&Utility::DetectAscend950Kernel).expects(once()).will(invoke(DetectOtherKernelStub));
    MOCKER(&Utility::GetSocVersionFromEnvVar).stubs().will(returnValue(false));
    ArgChecker checker("simulator");

    EXPECT_TRUE(checker.CheckSimSocVersion(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, config_with_invalid_kernel_path_or_elf_is_rejected) {
    GlobalMockObject::verify();
    ProfArgs args;
    args.runMode = "simulator";
    args.argConfig = "./config.json";
    std::string msg;
    std::string kernelPath = "./invalid.o";
    MOCKER(&Utility::ParseKernelPath)
        .stubs()
        .with(any(), outBound(kernelPath))
        .will(returnValue(false))
        .then(returnValue(true));
    MOCKER(&Utility::DetectAscend950Kernel).expects(once()).will(returnValue(false));
    ArgChecker checker("simulator");

    EXPECT_FALSE(checker.CheckSimSocVersion(args, msg));
    EXPECT_NE(msg.find("valid kernel_path"), std::string::npos);
    EXPECT_FALSE(checker.CheckSimSocVersion(args, msg));
    EXPECT_NE(msg.find("kernel ELF header"), std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_sim_soc_version_910_93_in_chip_product_success)
{
    ProfArgs args;
    std::string msg;
    MOCKER(&Utility::GetAscendHomePath)
        .stubs()
        .will(returnValue(true));
    ArgChecker checker("simulator");
    args.cmd = { "./app" };
    args.runMode = { "simulator" };
    args.argSocVersion = { "Ascend910_9391" };
    ASSERT_TRUE(checker.CheckSimSocVersion(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_sim_soc_version_get_ascend_home_path_failed)
{
    MOCKER(&Utility::GetAscendHomePath)
        .stubs()
        .will(returnValue(false));
    ProfArgs args;
    std::string msg;
    ArgChecker checker("simulator");
    args.cmd = { "./app" };
    args.runMode = { "simulator" };
    args.argSocVersion = { "Ascend910B1" };
    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_TRUE(msg.find("$ASCEND_HOME_PATH not found") != std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_sim_soc_version_get_file_names_failed)
{
    ProfArgs args;
    std::string msg;
    ArgChecker checker("simulator");
    args.cmd = { "./app" };
    args.runMode = { "simulator" };
    args.argSocVersion = { "Ascend910B1" };
    MOCKER(&Utility::GetAscendHomePath)
        .stubs()
        .will(returnValue(true));
    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_TRUE(msg.find("get simulator failed") != std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_sim_soc_version_str_failed)
{
    ProfArgs args;
    std::string msg;
    ArgChecker checker("simulator");
    args.cmd = { "./app" };
    args.runMode = { "simulator" };
    args.argSocVersion = { "Ascend910xxx" };
    MOCKER(&Utility::GetAscendHomePath)
        .stubs()
        .will(returnValue(true));
    MOCKER(&Utility::GetFileNames)
        .stubs()
        .will(returnValue(true));
    ASSERT_FALSE(checker.CheckSimSocVersion(args, msg));
    ASSERT_TRUE(msg.find("--soc-version is invalid") != std::string::npos);
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_core_id_expect_failed)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    std::string msg;
    // test too long input
    auto str = std::string(201, '1');
    args.argCoreId = str;
    ASSERT_FALSE(checker.CheckCoreId(args, msg));
    ASSERT_TRUE(msg.find("--core-id input length exceeds limitation") != std::string::npos);
    // test StringToNum failed
    args.argCoreId = "12a";
    ASSERT_FALSE(checker.CheckCoreId(args, msg));
    ASSERT_TRUE(msg.find("should be an integer which within [0, 49]") != std::string::npos);
    // test core id smaller than 0
    args.argCoreId = "-1";
    ASSERT_FALSE(checker.CheckCoreId(args, msg));
    ASSERT_TRUE(msg.find("should be an integer which within [0, 49]") != std::string::npos);
    // test core id larger than 49
    args.argCoreId = "50";
    ASSERT_FALSE(checker.CheckCoreId(args, msg));
    ASSERT_TRUE(msg.find("should be an integer which within [0, 49]") != std::string::npos);
}

TEST(ArgChecker, args_with_core_id_expect_success)
{
    ArgChecker checker("simulator");
    Common::ProfArgs args;
    std::string msg;
    args.runMode = "simulator";
    // test empty input
    args.argCoreId = "";
    ASSERT_TRUE(checker.CheckCoreId(args, msg));
    // test normal input
    args.argCoreId = "0|2|49";
    ASSERT_TRUE(checker.CheckCoreId(args, msg));
}

TEST(ArgChecker, device_core_id_on_ascend950_requires_timeline_detail) {
    GlobalMockObject::verify();
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    args.runMode = "device";
    args.argCoreId = "0";
    MOCKER(&Common::HalHelper::GetPlatformType).stubs().will(returnValue(Common::ChipType::ASCEND950));

    ASSERT_FALSE(checker.CheckCoreId(args, msg));
    ASSERT_EQ(msg, "--core-id requires --aic-metrics=TimelineDetail.");

    args.argAicMetrics.isDeviceToSimulator = true;
    ASSERT_TRUE(checker.CheckCoreId(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, args_with_timeout)
{
    ArgChecker checker("simulator");
    Common::ProfArgs args;
    std::string msg;
    // test empty input
    args.argTimeout = "";
    ASSERT_TRUE(checker.CheckTimeout(args, msg));
    // test normal input
    args.argTimeout = "2880";
    ASSERT_TRUE(checker.CheckTimeout(args, msg));
    // test StringToNum failed
    args.argTimeout = "abc";
    ASSERT_FALSE(checker.CheckTimeout(args, msg));
    // test timeout smaller than 1
    args.argTimeout = "0";
    ASSERT_FALSE(checker.CheckTimeout(args, msg));
    // test timeout larger than 2880
    args.argTimeout = "2881";
    ASSERT_FALSE(checker.CheckTimeout(args, msg));
}

TEST(ArgChecker, mstx_args_check)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    std::string msg;
    // test correct input
    args.argMstx = "true";
    ASSERT_TRUE(checker.CheckMstx(args, msg));
    args.argMstx = "false";
    ASSERT_TRUE(checker.CheckMstx(args, msg));

    // test empty input
    args.argMstx = "";
    ASSERT_TRUE(checker.CheckMstx(args, msg));

    // test illegal input
    args.argMstx = "ofn";
    ASSERT_FALSE(checker.CheckMstx(args, msg));
    ASSERT_TRUE(msg.find("--mstx should use true/false") != std::string::npos);
}

TEST(ArgChecker, warm_up_args_check)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    std::string msg;
    // test Non-numeric input
    args.argWarmUp = "aa";
    ASSERT_FALSE(checker.CheckWarmUp(args, msg));
    ASSERT_TRUE(msg.find("should be number and within [0, 500]") != std::string::npos);
    // test numeric input
    args.argWarmUp = "400";
    ASSERT_TRUE(checker.CheckWarmUp(args, msg));

    // test Inputs that exceed the maximum value
    args.argWarmUp = "501";
    ASSERT_FALSE(checker.CheckWarmUp(args, msg));
    ASSERT_TRUE(msg.find("should within [0, 500]") != std::string::npos);
    // test inputs with a negative value
    args.argWarmUp = "-4294967294";
    ASSERT_FALSE(checker.CheckWarmUp(args, msg));
    ASSERT_TRUE(msg.find("should be number and within [0, 500]") != std::string::npos);
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | ArgChecker
* |  用例名  | test_CheckExportPathValid_expect_return_true
* | 用例描述 | 测试不输入或输入路径权限正确CheckExportPathValid成功
*/
TEST(ArgChecker, test_CheckExportPathValid_expect_return_true)
{
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");
    // 不输入
    args.argExport = "";
    ASSERT_TRUE(checker.CheckExportPathValid(args, msg));
    // 输入路径权限正确
    args.argExport = "test/ut/resources/op_profiling/simulator_sample/dump";
    ASSERT_TRUE(checker.CheckExportPathValid(args, msg));
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | ArgChecker
* |  用例名  | test_CheckExportPathValid_with_permission_warning_expect_return_true
* | 用例描述 | 测试export路径权限问题降级为告警时CheckExportPathValid成功
*/
TEST(ArgChecker, test_CheckExportPathValid_with_permission_warning_expect_return_true) {
    ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    ArgChecker checker("simulator");
    // 输入路径没有写权限时仅告警，不阻断
    args.argExport = "test/ut/resources/op_profiling/simulator_sample/dump";
    ASSERT_TRUE(checker.CheckExportPathValid(args, msg));
    ASSERT_TRUE(msg.empty());
    GlobalMockObject::verify();

    // 输入路径父目录权限问题时仅告警，不阻断
    MOCKER(&Utility::CheckInputFileValid)
        .stubs()
        .will(returnValue(false));
    ASSERT_TRUE(checker.CheckExportPathValid(args, msg));
    ASSERT_TRUE(msg.empty());
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | ArgChecker
* |  用例名  | test_CheckOutputPathValid_expect_return_true
* | 用例描述 | 测试输出路径权限正确CheckOutputPathValid成功
*/
TEST(ArgChecker, test_CheckOutputPathValid_expect_return_true)
{
    mkdir("/tmp/dump1", 0640);
    ProfArgs args;
    args.runMode = "device";
    std::string msg;
    ArgChecker checker("device");
    args.argOutput = "/tmp/dump1";
    ASSERT_TRUE(checker.CheckOutputPathValid(args, msg));
    rmdir("/tmp/dump1");
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | ArgChecker
* |  用例名  | test_CheckOutputPathValid_with_warning_and_invalid_cases
* | 用例描述 | 测试输出路径权限/属主问题告警放行，非文件夹、长度、字符问题失败
*/
TEST(ArgChecker, test_CheckOutputPathValid_with_warning_and_invalid_cases) {
    mkdir("/tmp/dump1", 0400);
    ProfArgs args;
    args.runMode = "device";
    std::string msg;
    ArgChecker checker("device");
    args.argOutput = "/tmp/dump1";
    // 输出路径没有写权限时仅告警，不阻断
    ASSERT_TRUE(checker.CheckOutputPathValid(args, msg));
    ASSERT_TRUE(msg.empty());
    ASSERT_TRUE(checker.CheckOutputPathValid(args, msg));
    ASSERT_TRUE(msg.empty());
    GlobalMockObject::verify();

    // 输出路径长度问题
    MOCKER(&Utility::PathLenCheckValid)
        .stubs()
        .will(returnValue(false));
    ASSERT_FALSE(checker.CheckOutputPathValid(args, msg));
    ASSERT_TRUE(msg.find("--output parameter is too long") != std::string::npos);
    // 输出路径字符不合规
    MOCKER(&Utility::IsStringCharValid)
        .stubs()
        .will(returnValue(false));
    ASSERT_FALSE(checker.CheckOutputPathValid(args, msg));
    ASSERT_TRUE(msg.find("--output parameter contains") != std::string::npos);
    // 输出路径存在但非文件夹
    MOCKER(&Utility::IsDir)
        .stubs()
        .will(returnValue(false));
    ASSERT_FALSE(checker.CheckOutputPathValid(args, msg));
    ASSERT_TRUE(msg.find("--output parameter is not a folder but already exist") != std::string::npos);
    rmdir("/tmp/dump1");
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | ArgChecker
* |  用例名  | test_ArgChecker_size_expect_return_true
* | 用例描述 | 测试不同场景下按照runmode分类的argcheck的size大小满足预期
*/
TEST(ArgChecker, test_ArgChecker_size_expect_return_true)
{
    ArgChecker checker1("device");
    ASSERT_TRUE(checker1.checkers_.size() == 18);

    ArgChecker checker2("simulator");
    ASSERT_TRUE(checker2.checkers_.size() == 13);

    ArgChecker checker3("");
    ASSERT_TRUE(checker3.checkers_.size() == 18);
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_device_platform_get_failed_expect_return_false
* | 用例描述 | 测试device场景芯片型号获取失败，CheckAicMetrics失败
*/
TEST(ArgChecker, test_CheckAicMetrics_device_platform_get_failed_expect_return_false)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "device";
    std::string msg;
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::END_TYPE));
    ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(msg.find("not support") != std::string::npos);
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_device_metric_failed_expect_return_false
* | 用例描述 | 测试device场景metric校验失败，CheckAicMetrics失败
*/
TEST(ArgChecker, test_CheckAicMetrics_device_metric_failed_expect_return_false)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "device";
    std::string msg;
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND910B));
    // 测试错误metric
    args.argAicMetrics.metricVec = {{"test"}};
    ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(msg.find("maybe in wrong run mode") != std::string::npos);
    // 测试芯片型号不支持的metric
    args.argAicMetrics.metricVec = {{"pipetimeline"}};
    ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(msg.find("maybe in wrong soc platform") != std::string::npos);
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_device_timeline_metric_both_exist_expect_return_false
* | 用例描述 | 测试device场景两种timeline metric不能同时存在，CheckAicMetrics失败
*/
TEST(ArgChecker, test_CheckAicMetrics_device_timeline_metric_both_exist_expect_return_false)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "device";
    std::string msg;
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND950));
    args.argAicMetrics.metricVec = {{"pipetimeline", "instrtimeline"}};
    args.argAicMetrics.pipeTimelineEnable = true;
    args.argAicMetrics.instrTimelineEnable = true;
    ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(msg.find("'PipeTimeline' and 'InstrTimeline' cannot be specified together") != std::string::npos);
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_device_expect_return_true
* | 用例描述 | 测试device场景CheckAicMetrics成功
*/
TEST(ArgChecker, test_CheckAicMetrics_device_expect_return_true)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "device";
    std::string msg;
    args.argAicMetrics.metricVec = {{"pipetimeline"}};
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND950));
    ASSERT_TRUE(checker.CheckAicMetrics(args, msg));
    GlobalMockObject::verify();
}

TEST(ArgChecker, test_CheckAicMetrics_device_a6_supports_core_metrics) {
    GlobalMockObject::verify();
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "device";
    std::string msg;
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND960));

    const std::vector<std::string> supportedMetrics = {
        Common::MsprofMetrics::BASIC_INFO,
        Common::MsprofMetrics::PCSAMPLING,
        Common::MsprofMetrics::ROOFLINE,
        Common::MsprofMetrics::MEMORYDETAIL,
        Common::MsprofMetrics::OCCUPANCY,
    };
    for (const std::string &metric : supportedMetrics) {
        SCOPED_TRACE(metric);
        args.argAicMetrics.metricVec = {metric};
        EXPECT_TRUE(checker.CheckAicMetrics(args, msg));
    }

    GlobalMockObject::verify();
}

TEST(ArgChecker, ascend960_timeline_can_be_combined_with_pmu_metrics) {
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "device";
    std::string msg;
    MOCKER(&Common::HalHelper::GetPlatformType).stubs().will(returnValue(Common::ChipType::ASCEND960));

    ASSERT_TRUE(Common::ParseValue("PipeTimeline,Memory", args.argAicMetrics));
    EXPECT_TRUE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(Common::ParseValue("InstrTimeline,Memory", args.argAicMetrics));
    EXPECT_TRUE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(Common::ParseValue("PipeTimeline,InstrTimeline", args.argAicMetrics));
    EXPECT_FALSE(checker.CheckAicMetrics(args, msg));
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_sim_expect_return_false
* | 用例描述 | 测试simulator场景CheckAicMetrics失败
*/
TEST(ArgChecker, test_CheckAicMetrics_sim_expect_return_false)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    args.argSocVersion = "Ascend310P3";
    // 测试错误metric
    args.argAicMetrics.metricVec = {{"test"}};
    ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(msg.find("maybe in wrong run mode") != std::string::npos);
    // 测试芯片型号不支持的metric
    args.argAicMetrics.metricVec = {{"pmsampling"}};
    ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
    ASSERT_TRUE(msg.find("maybe in wrong soc platform") != std::string::npos);
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_sim_expect_return_true
* | 用例描述 | 测试simulator场景CheckAicMetrics成功
*/
TEST(ArgChecker, test_CheckAicMetrics_sim_expect_return_true)
{
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "simulator";
    std::string msg;
    args.argAicMetrics.metricVec = {{"pipeutilization"}};
    ASSERT_TRUE(checker.CheckAicMetrics(args, msg));
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_sim_a5_unsupported_metrics_expect_return_false
* | 用例描述 | 测试A5仿真场景不支持PMSampling和Overhead
*/
TEST(ArgChecker, test_CheckAicMetrics_sim_a5_unsupported_metrics_expect_return_false) {
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "simulator";
    args.argSocVersion = "Ascend950PR_9599";
    std::string msg;

    for (const std::string &metric : {"pmsampling", "overhead"}) {
        SCOPED_TRACE(metric);
        args.argAicMetrics.metricVec = {metric};
        ASSERT_FALSE(checker.CheckAicMetrics(args, msg));
        ASSERT_TRUE(msg.find("maybe in wrong soc platform") != std::string::npos);
    }
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckAicMetrics
* |  用例名  | test_CheckAicMetrics_sim_a2_a3_supported_metrics_expect_return_true
* | 用例描述 | 测试A2和A3仿真场景仍支持PMSampling和Overhead
*/
TEST(ArgChecker, test_CheckAicMetrics_sim_a2_a3_supported_metrics_expect_return_true) {
    ArgChecker checker("");
    Common::ProfArgs args;
    args.runMode = "simulator";
    args.argAicMetrics.metricVec = {"pmsampling", "overhead"};
    std::string msg;

    for (const std::string &socVersion : {"Ascend910B1", "Ascend910_9391"}) {
        SCOPED_TRACE(socVersion);
        args.argSocVersion = socVersion;
        ASSERT_TRUE(checker.CheckAicMetrics(args, msg));
    }
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckDump
* |  用例名  | test_CheckDump_expect_return_false
* | 用例描述 | 测试异常输入CheckDump失败
*/
TEST(ArgChecker, test_CheckDump_expect_return_false)
{
    ArgChecker checker("simulator");
    Common::ProfArgs args;
    std::string msg;
    args.runMode = "simulator";
    args.argDump = "test";
    ASSERT_FALSE(checker.CheckDump(args, msg));
    ASSERT_TRUE(msg.find("--dump should be true/false") != std::string::npos);
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckDump
* |  用例名  | test_CheckDump_device_unsupported_soc_expect_return_false
* | 用例描述 | 测试device模式下950不支持--dump参数
*/
TEST(ArgChecker, test_CheckDump_device_unsupported_soc_expect_return_false) {
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    args.runMode = "device";
    args.argDump = "true";
    args.argAicMetrics.isDeviceToSimulator = true;
    MOCKER(&Common::HalHelper::GetPlatformType).stubs().will(returnValue(Common::ChipType::ASCEND950));
    ASSERT_FALSE(checker.CheckDump(args, msg));
    ASSERT_TRUE(msg.find("wrong soc platform") != std::string::npos);
    args.argDump = "false";
    ASSERT_TRUE(checker.CheckDump(args, msg));
    GlobalMockObject::verify();
}

/**
* |  用例集  | ArgChecker
* | 测试函数 | CheckDump
* |  用例名  | test_CheckDump_expect_return_true
* | 用例描述 | 测试输入true/false CheckDump均成功
*/
TEST(ArgChecker, test_CheckDump_expect_return_true)
{
    ArgChecker checker("simulator");
    Common::ProfArgs args;
    std::string msg;
    args.runMode = "simulator";
    args.argSocVersion = "Ascend910B1";
    args.argDump = "true";
    ASSERT_TRUE(checker.CheckDump(args, msg));
    args.argDump = "false";
    ASSERT_TRUE(checker.CheckDump(args, msg));
}

/**
* |  用例集 | ArgChecker
* | 测试函数 | CheckInstrTimelinePipe
* |  用例名  | test_CheckInstrTimelinePipe_expect_return_true
* | 用例描述 | 测试输入正确字符串或为空 CheckInstrTimelinePipe均pass
*/
TEST(ArgChecker, test_CheckInstrTimelinePipe_expect_return_true)
{
    GlobalMockObject::verify();
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    // 空字符
    args.argInstrTimelinePipe = "";
    ASSERT_TRUE(checker.CheckInstrTimelinePipe(args, msg));

    // 正确字符串
    args.argInstrTimelinePipe = "CUBE|mte1|Vector";
    args.argAicMetrics.instrTimelineEnable = true;
    ASSERT_TRUE(checker.CheckInstrTimelinePipe(args, msg));
}

/**
* |  用例集 | ArgChecker
* | 测试函数 | CheckInstrTimelinePipe
* |  用例名  | test_CheckInstrTimelinePipe_expect_return_false
* | 用例描述 | 测试输入错误或不合规字符串 CheckInstrTimelinePipe均fail
*/
TEST(ArgChecker, test_CheckInstrTimelinePipe_expect_return_false)
{
    GlobalMockObject::verify();
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    // instrTimelineEnable未开启
    args.argInstrTimelinePipe = "fixp|vector";
    args.argAicMetrics.instrTimelineEnable = false;
    ASSERT_FALSE(checker.CheckInstrTimelinePipe(args, msg));
    ASSERT_TRUE(msg.find("only support when --aic-metrics include InstrTimeline") != std::string::npos);

    // 字符串超限
    args.argInstrTimelinePipe = std::string(201, '|');
    args.argAicMetrics.instrTimelineEnable = true;
    ASSERT_FALSE(checker.CheckInstrTimelinePipe(args, msg));
    ASSERT_TRUE(msg.find("input length exceeds limitation") != std::string::npos);

    // 字符串错误
    args.argInstrTimelinePipe = "simd|simt";
    args.argAicMetrics.instrTimelineEnable = true;
    ASSERT_FALSE(checker.CheckInstrTimelinePipe(args, msg));
    ASSERT_TRUE(msg.find("only support pipes in [cube fixp vector mte1 mte2 mte3]") != std::string::npos);
}

/**
* |  用例集 | ArgChecker
* | 测试函数 | CheckCustomInput
* |  用例名  | test_CheckCustomInput_expect_return_true
* | 用例描述 | 测试custom-input参数返回true
*/
TEST(ArgChecker, test_CheckCustomInput_expect_return_true) {
    Common::CustomInputConfig::Instance().Reset();
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    args.argCustomInput = "";
    ASSERT_TRUE(checker.CheckCustomInput(args, msg));
    args.argCustomInput = "test/ut/resources/config_json/test_custom_input.json";
    ASSERT_TRUE(
        Utility::WriteFileByStream(args.argCustomInput, "{\"mc2_trace_config\":{\"enable_block_time\":false}}"));
    ASSERT_TRUE(checker.CheckCustomInput(args, msg));
    EXPECT_FALSE(Common::CustomInputConfig::Instance().GetMc2TraceConfig().enableBlockTime);
    Utility::RemoveAll(args.argCustomInput);
    Common::CustomInputConfig::Instance().Reset();
    GlobalMockObject::verify();
}

/**
* |  用例集 | ArgChecker
* | 测试函数 | CheckCustomInput
* |  用例名  | test_CheckCustomInput_expect_return_false
* | 用例描述 | 测试无效文件时CheckCustomInput返回false
*/
TEST(ArgChecker, test_CheckCustomInput_expect_return_false) {
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    args.argCustomInput = "test/ut/resources/config_json/not_exist.json";
    MOCKER(&Utility::CheckInputFileValid).stubs().will(returnValue(false));
    ASSERT_FALSE(checker.CheckCustomInput(args, msg));
    GlobalMockObject::verify();
}

/**
* |  用例集 | ArgChecker
* | 测试函数 | CheckCustomInput
* |  用例名  | custom_input_timeline_merge_requires_mstx
* | 用例描述 | 非空timeline_merge_config在MSTX未指定或关闭时校验失败并提示开启，开启时校验成功；空数组不要求开启MSTX
*/
TEST(ArgChecker, custom_input_timeline_merge_requires_mstx) {
    Common::CustomInputConfig::Instance().Reset();
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    args.argCustomInput = "test/ut/resources/config_json/test_custom_input_mstx.json";
    ASSERT_TRUE(Utility::WriteFileByStream(args.argCustomInput,
        R"({"timeline_merge_config":[{"kernel_name":"*","mstx_name":"mstx","rank_count":2,"launch_count":1}]})"));
    EXPECT_FALSE(checker.CheckCustomInput(args, msg));
    EXPECT_EQ(msg, "timeline_merge_config in --custom-input requires --mstx=true.");
    args.argMstx = "false";
    EXPECT_FALSE(checker.CheckCustomInput(args, msg));
    args.argMstx = "true";
    EXPECT_TRUE(checker.CheckCustomInput(args, msg));
    args.argMstx = "false";
    ASSERT_TRUE(Utility::WriteFileByStream(args.argCustomInput, R"({"timeline_merge_config":[]})"));
    EXPECT_TRUE(checker.CheckCustomInput(args, msg));
    Utility::RemoveAll(args.argCustomInput);
    Common::CustomInputConfig::Instance().Reset();
    GlobalMockObject::verify();
}

TEST(ArgChecker, set_in_simulator_expect_error)
{
    ArgChecker checker("simulator");
    Common::ProfArgs args;
    args.runMode = "simulator";
    args.argSet = "default";
    args.isSetSpecified = true;
    std::string msg;
    ASSERT_FALSE(checker.CheckSet(args,msg));
    ASSERT_NE(msg.find("--set is not supported in simulator mode"), std::string::npos);
}

TEST(ArgChecker, set_without_set_expect_skip)
{
    ArgChecker checker("device");
    Common::ProfArgs args;
    std::string msg;
    ASSERT_TRUE(checker.CheckSet(args,msg));
}

TEST(ArgChecker, set_full_range_replay_expect_error)
{
    ArgChecker checker("device");
    Common::ProfArgs args;
    args.argSet = "full";
    args.isSetSpecified = true;
    args.argReplayMode = "range";
    args.argAicMetrics.isMemoryDetail = true;
    std::string msg;
    ASSERT_FALSE(checker.CheckSet(args,msg));
    ASSERT_NE(msg.find("--set and --replay-mode=range cannot be specified together"), std::string::npos);
}

TEST(ArgChecker, set_detailed_range_replay_expect_error) {
    ArgChecker checker("device");
    Common::ProfArgs args;
    args.argSet = "detailed";
    args.isSetSpecified = true;
    args.argReplayMode = "range";
    std::string msg;
    ASSERT_FALSE(checker.CheckSet(args, msg));
    ASSERT_NE(msg.find("--set and --replay-mode=range cannot be specified together"), std::string::npos);
}

TEST(ArgChecker, set_implicit_default_range_replay_expect_success) {
    ArgChecker checker("device");
    Common::ProfArgs args;
    args.argSet = "default";
    args.argReplayMode = "range";
    std::string msg;
    ASSERT_TRUE(checker.CheckSet(args,msg));
}

TEST(ArgChecker, set_default_expect_success) {
    ArgChecker checker("device");
    Common::ProfArgs args;
    args.argSet = "default";
    args.isSetSpecified = true;
    std::string msg;
    ASSERT_TRUE(checker.CheckSet(args, msg));
}

TEST(ArgChecker, set_full_kernel_replay_expect_success)
{
    ArgChecker checker("device");
    Common::ProfArgs args;
    args.argSet = "full";
    args.isSetSpecified = true;
    args.argReplayMode = "kernel";
    args.argAicMetrics.isMemoryDetail = true;
    std::string msg;
    ASSERT_TRUE(checker.CheckSet(args,msg));
}

TEST(ArgNormalize, normalize_set_both_set_and_aic_metrics_expect_error)
{
    Common::ProfArgs args;
    args.argSet = "default";
    args.argAicMetrics.metricVec = {"default"};
    std::string msg;
    ArgNormalize normalizer;
    ASSERT_FALSE(normalizer.Normalize(args,msg));
    ASSERT_NE(msg.find("--set and --aic-metrics cannot be specified together"), std::string::npos);
}

TEST(ArgNormalize, normalize_set_neither_expect_default_expand)
{
 	MOCKER(&Common::HalHelper::GetPlatformType)
 	    .stubs()
 	    .will(returnValue(Common::ChipType::ASCEND910B));
 	Common::ProfArgs args;
 	args.argOutput = "/tmp/msopt_test";
 	mkdir("/tmp/msopt_test", 0755);
 	std::string msg;
 	ArgNormalize normalizer;
    ASSERT_TRUE(normalizer.Normalize(args, msg));
 	ASSERT_EQ(args.argSet, "default");
 	ASSERT_TRUE(args.argAicMetrics.HasEnabledAllPmu());
 	rmdir("/tmp/msopt_test");
 	GlobalMockObject::verify();
 }

TEST(ArgNormalize, normalize_set_with_set_name_only_expect_expand)
{
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND910B));
    Common::ProfArgs args;
    args.argSet = "detailed";
    args.argOutput = "/tmp/msopt_test";
    mkdir("/tmp/msopt_test", 0755);
    std::string msg;
    ArgNormalize normalizer;
    ASSERT_TRUE(normalizer.Normalize(args,msg));
    ASSERT_TRUE(args.argAicMetrics.occupancyEnable);
    ASSERT_TRUE(args.argAicMetrics.roofline);
    rmdir("/tmp/msopt_test");
    GlobalMockObject::verify();
}

TEST(ArgNormalize, normalize_set_with_invalid_name_expect_error)
{
 	 MOCKER(&Common::HalHelper::GetPlatformType)
 	      .stubs()
 	      .will(returnValue(Common::ChipType::ASCEND910B));
 	 Common::ProfArgs args;
 	 args.argSet = "invalid";
 	 args.argOutput = "/tmp/msopt_test";
 	 mkdir("/tmp/msopt_test", 0755);
 	 std::string msg;
 	 ArgNormalize normalizer;
 	 ASSERT_FALSE(normalizer.Normalize(args, msg));
 	 ASSERT_NE(msg.find("--set must be one of"), std::string::npos);
 	 rmdir("/tmp/msopt_test");
 	 GlobalMockObject::verify();
}

TEST(ArgNormalize, normalize_set_case_insensitive_expect_success)
{
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND910B));
    Common::ProfArgs args;
    args.argSet = "DEFAULT";
    args.argOutput = "/tmp/msopt_test";
    mkdir("/tmp/msopt_test", 0755);
    std::string msg;
    ArgNormalize normalizer;
    ASSERT_TRUE(normalizer.Normalize(args, msg));
    ASSERT_EQ(args.argSet, "default");
    ASSERT_TRUE(args.argAicMetrics.HasEnabledAllPmu());
 	rmdir("/tmp/msopt_test");
    GlobalMockObject::verify();
}

TEST(ArgNormalize, normalize_aic_metrics_default_not_mapped_to_set)
{
    MOCKER(&Common::HalHelper::GetPlatformType)
        .stubs()
        .will(returnValue(Common::ChipType::ASCEND910B));
    Common::ProfArgs args;
    args.argAicMetrics.metricVec = {"default"};
    args.argOutput = "/tmp/msopt_test";
    mkdir("/tmp/msopt_test", 0755);
    std::string msg;
    ArgNormalize normalizer;
    ASSERT_TRUE(normalizer.Normalize(args, msg));
    ASSERT_TRUE(args.argSet.empty());
    ASSERT_EQ(args.argAicMetrics.metricVec.size(), 1u);
    ASSERT_EQ(args.argAicMetrics.metricVec[0], "default");
    ASSERT_TRUE(args.argAicMetrics.HasEnabledAllPmu());
    ASSERT_FALSE(args.argAicMetrics.occupancyEnable);
    rmdir("/tmp/msopt_test");
    GlobalMockObject::verify();
}

TEST(ArgNormalize, normalize_aic_metrics_with_set_expect_error_lowercase)
{
    Common::ProfArgs args;
    args.argSet = "DEFAULT";
    args.argAicMetrics.metricVec = {"arithmeticutilization"};
    std::string msg;
    ArgNormalize normalizer;
    ASSERT_FALSE(normalizer.Normalize(args, msg));
    ASSERT_NE(msg.find("--set and --aic-metrics cannot be specified together"), std::string::npos);
}

TEST(ArgChecker, check_kernel_id_validation_and_conflicts) {
    ArgChecker checker("device");
    Common::ProfArgs args;
    args.runMode = "device";
    args.argReplayMode = "kernel";
    args.cmd = {"./app"};
    args.argKernelId = "0:2:add*:1";
    std::string msg;
    EXPECT_TRUE(checker.CheckKernelSelection(args, msg));

    args.argKernelName = "add";
    EXPECT_TRUE(checker.CheckKernelSelection(args, msg));

    args.argKernelName.clear();
    args.argLaunchSkipBeforeMatch = "1";
    EXPECT_TRUE(checker.CheckKernelSelection(args, msg));

    args.argLaunchSkipBeforeMatch = "0";
    args.argReplayMode = "application";
    EXPECT_FALSE(checker.CheckKernelSelection(args, msg));

    args.argReplayMode = "kernel";
    args.argKernelId = "bad_format";
    EXPECT_FALSE(checker.CheckKernelSelection(args, msg));
}
