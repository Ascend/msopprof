# msOpProf 案例

本章节通过算子性能调优的典型场景提供对应的性能调优案例，包含如下案例：

**基础案例**

- [msOpProf 典型案例](typical_cases.md)

**上板调优（msOpProf 模式）**

- Vector 基础优化类
  - [VectorAdd 流水并行优化案例](../../../example/sample_double_buffer/README.md)
  - [VectorAdd 核间负载均衡优化案例](../../../example/sample_inter_core_balance/README.md)
  - [VectorAdd 内存访问优化案例](../../../example/sample_memory_access/README.md)
  - [VectorAdd 头开销优化案例](../../../example/sample_overhead/README.md)
- 复杂算子分析类
  - [GroupedMatmul 上板优化分析案例](../../../example/sample_npu_metrics_analysis/README.md)
  - [SIMT+SIMD 融合算子上板优化分析案例（Bias + SiLU + Residual）](../../../example/sample_simt_simd_fused_bias_silu/README.md)
  - [SIMT+SIMD 混合算子上板优化分析案例（Matrix Transpose）](../../../example/sample_simt_simd_matrix_transpose/README.md)

**仿真调优（msOpProf simulator 模式）**

- [GroupedMatmul 仿真优化分析案例](../../../example/sample_sim_analysis/README.md)
- [SIMD VF 流水诊断案例](../../../example/sample_simd_vf_double_buffer/README.md)
