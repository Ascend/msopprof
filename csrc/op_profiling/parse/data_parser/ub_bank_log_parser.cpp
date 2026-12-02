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
#include "ub_bank_log_parser.h"
#include <algorithm>
#include <fstream>
#include <regex>
#include <iomanip>
#include <cstring>
#include <utility>
#include <cerrno>
#include "filesystem.h"
#include "json.hpp"
#include "log.h"
#include "smart_pointer.h"

namespace Profiling {
namespace Parse {
namespace {
std::string UbText(const char *value)
{
    const auto quoted = nlohmann::json(value).dump();
    std::string text = quoted.substr(1, quoted.size() - 2);
    static const std::pair<const char *, const char *> escapes[] = {std::make_pair("\\\"", "\\u0022"),
        std::make_pair("[", "\\u005b"), std::make_pair("]", "\\u005d")};
    for (const auto &escape : escapes) {
        size_t offset = 0;
        while ((offset = text.find(escape.first, offset)) != std::string::npos) {
            text.replace(offset, std::strlen(escape.first), escape.second);
            offset += std::strlen(escape.second);
        }
    }
    return text;
}

std::string UbHexText(const char *value)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string text;
    for (const auto *byte = reinterpret_cast<const unsigned char *>(value); *byte != 0; ++byte) {
        text.push_back(digits[*byte >> 4]);
        text.push_back(digits[*byte & 15]);
    }
    return text;
}

bool WriteUbRecord(std::ostream &output, const Common::DvcUbReqLog &log)
{
    using Kind = Common::UbReqLogKind;
    if (log.version != 1) {
        return false;
    }
    std::string name;
    std::string description;
    bool hexEncoded = false;
    try {
        if (log.kind == Kind::REQUEST) {
            name = UbText(log.instrName);
        }
        if (log.kind == Kind::REQUEST || log.kind == Kind::GRANT || log.kind == Kind::CONFLICT) {
            description = UbText(log.description);
        }
    } catch (const nlohmann::json::type_error &) {
        // The marker is outside field values; preserve invalid UTF-8 as original bytes.
        hexEncoded = true;
        name = UbHexText(log.instrName);
        description = UbHexText(log.description);
    }
    output << "[info] [" << std::setfill('0') << std::setw(10) << std::dec << log.time << "] ";
    if (hexEncoded) {
        output << "[text_encoding=hex-v1] ";
    }
    switch (log.kind) {
        case Kind::REQUEST: {
            const std::string master = log.description;
            const char *type = master == "MTE_R" || master == "VEC_LSU_R" ? "UB_RD_REQ" :
                (master == "MTE_W" || master == "VEC_LSU_W" ? "UB_WR_REQ" : "UB_REQ");
            output << '[' << type << "] [" << description << "] req_id = " << log.reqId
                << " instr_id = " << log.instrId << " instr_name = " << name
                << " master_id = " << log.masterId << " PC = 0x" << std::hex << log.pc << std::dec;
            break;
        }
        case Kind::BANK:
            output << "[VP_RECV] req_id = " << log.reqId << " addr = 0x" << std::hex << log.addr << std::dec
                << " bank = " << log.bank << " bg = " << log.bg;
            break;
        case Kind::GRANT:
            output << "[GRANT] req_id = " << log.reqId << " grt_type = " << description
                << " uop_size = " << log.uopSize << " uop_cnt = " << log.uopCount
                << " grant_size = " << log.grantSize;
            break;
        case Kind::CONFLICT:
            output << "[CFLT] req_id = " << log.reqId << " cflt_type = " << description;
            break;
        case Kind::DONE:
            output << "[DONE] payload_unavailable = true";
            break;
        default:
            return false;
    }
    output << '\n';
    return output.good();
}

uint64_t ReadNumber(const std::ssub_match &match, int base = 10, uint64_t max = UINT64_MAX)
{
    const auto number = std::stoull(match.str(), nullptr, base);
    if (number > max) {
        throw std::invalid_argument("invalid UB numeric field");
    }
    return number;
}

template <size_t N>
void ReadString(const std::ssub_match &match, char (&output)[N], bool hexEncoded)
{
    std::string text;
    if (hexEncoded) {
        const auto encoded = match.str();
        if (encoded.size() % 2 != 0 || encoded.size() >= 2 * N ||
            encoded.find_first_not_of("0123456789abcdef") != std::string::npos) {
            throw std::invalid_argument("invalid UB hex field");
        }
        for (size_t i = 0; i < encoded.size(); i += 2) {
            text.push_back(static_cast<char>(std::stoul(encoded.substr(i, 2), nullptr, 16)));
        }
    } else {
        text = nlohmann::json::parse("\"" + match.str() + "\"").get<std::string>();
    }
    if (text.size() >= N || text.find(char{0}) != std::string::npos) {
        throw std::invalid_argument("invalid UB text field");
    }
    std::copy(text.begin(), text.end(), output);
    output[text.size()] = '\0';
}

Common::DvcUbReqLog DecodeDumpRecord(const std::string &line)
{
    static const std::regex header(
        R"ub(\[info\] \[([0-9]+)\] (\[text_encoding=hex-v1\] )?\[([A-Z_]+)\] (.*))ub");
    static const std::regex request(
        R"ub(\[([^\]]*)\] req_id\s*=\s*([0-9]+) instr_id\s*=\s*([0-9]+) instr_name\s*= ?(.*) master_id\s*=\s*([0-9]+) PC\s*=\s*0x([0-9a-fA-F]+))ub");
    static const std::regex grant(
        R"ub(req_id\s*=\s*([0-9]+) grt_type\s*= ?(.*) uop_size\s*=\s*([0-9]+) uop_cnt\s*=\s*([0-9]+) grant_size\s*=\s*([0-9]+))ub");
    static const std::regex bank(
        R"ub(req_id\s*=\s*([0-9]+) addr\s*=\s*0x([0-9a-fA-F]+) bank\s*=\s*([0-9]+) bg\s*=\s*([0-9]+))ub");
    static const std::regex conflict(R"ub(req_id\s*=\s*([0-9]+) cflt_type\s*= ?(.*))ub");
    std::smatch match;
    if (!std::regex_match(line, match, header)) {
        throw std::invalid_argument("invalid UB event header");
    }
    Common::DvcUbReqLog log{};
    log.version = 1;
    log.time = ReadNumber(match[1]);
    const bool hexEncoded = match[2].matched;
    const auto op = match[3].str();
    const auto payload = match[4].str();
    using Kind = Common::UbReqLogKind;
    if ((op == "UB_RD_REQ" || op == "UB_WR_REQ" || op == "UB_REQ") &&
        std::regex_match(payload, match, request)) {
        log.kind = Kind::REQUEST;
        if (match[1] == "null" || match[4] == "null") {
            throw std::invalid_argument("null UB request string");
        }
        ReadString(match[1], log.description, hexEncoded);
        log.reqId = ReadNumber(match[2]);
        log.instrId = ReadNumber(match[3]);
        ReadString(match[4], log.instrName, hexEncoded);
        log.masterId = ReadNumber(match[5], 10, UINT32_MAX);
        log.pc = ReadNumber(match[6], 16);
    } else if (op == "GRANT" && std::regex_match(payload, match, grant)) {
        log.kind = Kind::GRANT;
        log.reqId = ReadNumber(match[1]);
        ReadString(match[2], log.description, hexEncoded);
        log.uopSize = ReadNumber(match[3], 10, UINT32_MAX);
        log.uopCount = ReadNumber(match[4], 10, UINT32_MAX);
        log.grantSize = ReadNumber(match[5]);
    } else if (op == "VP_RECV" && std::regex_match(payload, match, bank)) {
        log.kind = Kind::BANK;
        log.reqId = ReadNumber(match[1]);
        log.addr = ReadNumber(match[2], 16);
        log.bank = ReadNumber(match[3], 10, UINT32_MAX);
        log.bg = ReadNumber(match[4], 10, UINT32_MAX);
    } else if (op == "CFLT" && std::regex_match(payload, match, conflict)) {
        log.kind = Kind::CONFLICT;
        log.reqId = ReadNumber(match[1]);
        ReadString(match[2], log.description, hexEncoded);
    } else if (op == "DONE" && payload == "payload_unavailable = true") {
        log.kind = Kind::DONE;
    } else {
        throw std::invalid_argument("invalid UB event payload");
    }
    return log;
}
}

bool WriteUbBankDump(const std::string &filePath, const UbBankLogTable &table)
{
    std::ofstream output(filePath, std::ios::out | std::ios::trunc);
    if (!output.is_open() || chmod(filePath.c_str(), Utility::SAVE_DATA_FILE_AUTHORITY) != 0) {
        Utility::LogWarn("Cannot open UB dump %s", filePath.c_str());
        return false;
    }
    for (const auto &log : table.logs) {
        if (!WriteUbRecord(output, log)) {
            Utility::LogWarn("Cannot write UB dump %s", filePath.c_str());
            return false;
        }
    }
    if (!table.invalid) {
        output << UB_REQ_DUMP_END << table.logs.size() << '\n';
    }
    output.close();
    if (!output) {
        Utility::LogWarn("Cannot close UB dump %s", filePath.c_str());
        return false;
    }
    return true;
}

PluginErrorCode UbBankLogParser::Entry()
{
    const auto &coreName = dataParserConfig_.GetCoreName();
    const auto path = Utility::JoinPath({dataParserConfig_.GetDumpDir(), coreName + UB_REQ_DUMP_SUFFIX});
    std::ifstream file(path, std::ios::ate);
    if (!file.is_open()) {
        struct stat info {};
        if (lstat(path.c_str(), &info) != 0 && errno == ENOENT) {
            return PluginErrorCode::SUCCESS;
        }
        Utility::LogWarn("UB dump is unreadable: %s", path.c_str());
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    if (file.tellg() < 0) {
        Utility::LogWarn("UB dump is unreadable: %s", path.c_str());
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    file.seekg(0);
    auto table = Utility::MakeShared<UbBankLogTable>();
    if (table == nullptr) {
        Utility::LogWarn("Failed to create UB input table for %s", coreName.c_str());
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    table->coreName = coreName;
    bool complete = false;
    try {
        static const std::regex corePattern(R"ub(core([0-9]+)\.(cubecore0|veccore[01]))ub");
        std::smatch core;
        if (!std::regex_match(coreName, core, corePattern)) {
            throw std::invalid_argument("invalid UB dump core name");
        }
        const auto coreId = ReadNumber(core[1], 10, UINT32_MAX);
        const auto &coreIds = dataParserConfig_.GetParseCoreId();
        if (!coreIds.empty() && coreIds.count(coreId) == 0) {
            return PluginErrorCode::SUCCESS;
        }
        const uint32_t subCoreId = core[2] == "cubecore0" ? 0 : (core[2] == "veccore0" ? 1 : 2);
        std::string line;
        const std::string footer = UB_REQ_DUMP_END;
        while (std::getline(file, line)) {
            if (line.compare(0, footer.size(), footer) == 0) {
                complete = line.substr(footer.size()) == std::to_string(table->logs.size()) &&
                    file.peek() == std::ifstream::traits_type::eof() && !file.bad();
                break;
            }
            constexpr size_t MAX_RECORD_SIZE = 4096;
            if (line.size() > MAX_RECORD_SIZE) {
                throw std::invalid_argument("UB callback line is too long");
            }
            auto record = DecodeDumpRecord(line);
            record.coreId = coreId;
            record.subCoreId = subCoreId;
            table->logs.push_back(record);
        }
    } catch (const std::exception &error) {
        Utility::LogDebug("Invalid UB dump %s: %s", path.c_str(), error.what());
    }
    table->invalid = !complete;
    if (!dataCenter_.DataTableRegister(table)) {
        Utility::LogWarn("Failed to register UB dump for %s", coreName.c_str());
        return PluginErrorCode::NONBLOCKING_ERROR;
    }
    return PluginErrorCode::SUCCESS;
}

}
}
