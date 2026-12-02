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
#ifndef MSOPPROF_UB_BANK_CONFLICT_CALCULATOR_H
#define MSOPPROF_UB_BANK_CONFLICT_CALCULATOR_H
#include "instr_detail_calculator.h"
#include "profiling/simulator/data_parse/sim_defs.h"

namespace Profiling {
namespace Parse {
class UbBankConflictCalculator : public InstrDetailCalculator {
public:
    explicit UbBankConflictCalculator(DataCenter &center, InstrDetailConfig &config)
        : InstrDetailCalculator(center, config) {}
    void DependencyRegister() override;
    PluginErrorCode Entry() override;
};
}
}
#endif
