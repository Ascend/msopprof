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

#include "plugin/operand_record/recorder.h"
#include "plugin/utils.h"
#include "kernel_injection/include/MSBit.h"
using namespace Common;

MSOPPROF_REPORT(mad_s8, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_S8, OperandType::DATA_S8>(memInfo, config);
}

MSOPPROF_REPORT(mad_f16_f32, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_F16_F32, OperandType::DATA_F16>(memInfo, config);
}

MSOPPROF_REPORT(mad_bf16_f32, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_BF16_F32, OperandType::DATA_BF16>(memInfo, config);
}

MSOPPROF_REPORT(mad_f32_f32, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_F32_F32, OperandType::DATA_F32>(memInfo, config);
}

MSOPPROF_REPORT(mad_e4m3_e4m3, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_E4M3_E4M3, OperandType::DATA_E4M3>(memInfo, config);
}

MSOPPROF_REPORT(mad_e4m3_e5m2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_E4M3_E5M2, OperandType::DATA_E4M3>(memInfo, config);
}

MSOPPROF_REPORT(mad_e5m2_e4m3, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_E5M2_E4M3, OperandType::DATA_E5M2>(memInfo, config);
}

MSOPPROF_REPORT(mad_e5m2_e5m2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_E5M2_E5M2, OperandType::DATA_E5M2>(memInfo, config);
}

MSOPPROF_REPORT(mad_mx_e1m2_e1m2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E1M2X2_E1M2X2, OperandType::DATA_E1M2>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e1m2_e2m1, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E1M2X2_E2M1X2, OperandType::DATA_E1M2>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e2m1_e1m2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E2M1X2_E1M2X2, OperandType::DATA_E2M1>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e2m1_e2m1, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E2M1X2_E2M1X2, OperandType::DATA_E2M1>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e4m3_e4m3, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E4M3_E4M3, OperandType::DATA_E4M3>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e4m3_e5m2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E4M3_E5M2, OperandType::DATA_E4M3>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e5m2_e4m3, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E5M2_E4M3, OperandType::DATA_E5M2>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_mx_e5m2_e5m2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
    RecordMmadA5<InstrType::MAD_MX_E5M2_E5M2, OperandType::DATA_E5M2>(memInfo, config, 1);
}

MSOPPROF_REPORT(mad_u8, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_U8, OperandType::DATA_U8>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_s8s4_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_S8S4_C310, OperandType::DATA_S8>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_f16s4_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_F16S4_C310, OperandType::DATA_F16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_f16s8_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_F16S8_C310, OperandType::DATA_F16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_f16e4m3_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_F16E4M3_C310, OperandType::DATA_F16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_f16e5m2_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_F16E5M2_C310, OperandType::DATA_F16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_bf16s4_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_BF16S4_C310, OperandType::DATA_BF16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_bf16s8_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_BF16S8_C310, OperandType::DATA_BF16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_bf16e4m3_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_BF16E4M3_C310, OperandType::DATA_BF16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mad_bf16e5m2_c310, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_BF16E5M2_C310, OperandType::DATA_BF16>(memInfo, config);
#endif
}

MSOPPROF_REPORT(mmad_mx_e4m3e1m2x2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_E4M3_E1M2X2, OperandType::DATA_E4M3>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_e4m3e2m1x2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_E4M3_E2M1X2, OperandType::DATA_E4M3>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_e5m2e1m2x2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_E5M2_E1M2X2, OperandType::DATA_E5M2>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_e5m2e2m1x2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_E5M2_E2M1X2, OperandType::DATA_E5M2>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_hif4hif4, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_HIF4X2_HIF4X2, OperandType::DATA_HIF4>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_e4m3hif4, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_E4M3_HIF4X2, OperandType::DATA_E4M3>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_e5m2hif4, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_E5M2_HIF4X2, OperandType::DATA_E5M2>(memInfo, config, 1);
#endif
}

MSOPPROF_REPORT(mmad_mx_f16e2m1x2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_F16_E2M1X2, OperandType::DATA_F16>(memInfo, config, 1, false);
#endif
}

MSOPPROF_REPORT(mmad_mx_bf16e2m1x2, __cc__ void *c, __ca__ void *a, __cb__ void *b, uint64_t config)
{
#if defined(__NPU_ARCH__) && (__NPU_ARCH__ == 9201)
    RecordMmadA5<InstrType::MAD_MX_BF16_E2M1X2, OperandType::DATA_BF16>(memInfo, config, 1, false);
#endif
}
