# msOpProf Cases

This chapter provides performance tuning cases for typical operator performance tuning scenarios, including the following cases:

**Basic Cases**

- [msOpProf Typical Cases](typical_cases.md)

**On-Board Tuning (msOpProf Mode)**

- Basic Vector Optimization
  - [VectorAdd Pipeline Parallelism Optimization](../../../example/sample_double_buffer/README.md)
  - [VectorAdd Inter-Core Load Balancing Optimization](../../../example/sample_inter_core_balance/README.md)
  - [VectorAdd Memory Access Optimization](../../../example/sample_memory_access/README.md)
  - [VectorAdd Overhead Optimization](../../../example/sample_overhead/README.md)
- Complex Operator Analysis
  - [GroupedMatmul On-Board Optimization Analysis](../../../example/sample_npu_metrics_analysis/README.md)
  - [SIMT+SIMD Fused Operator On-Board Analysis (Bias + SiLU + Residual)](../../../example/sample_simt_simd_fused_bias_silu/README.md)
  - [SIMT+SIMD Hybrid Operator On-Board Analysis (Matrix Transpose)](../../../example/sample_simt_simd_matrix_transpose/README.md)

**Simulation Tuning (msOpProf simulator Mode)**

- [GroupedMatmul Simulation Optimization Analysis](../../../example/sample_sim_analysis/README.md)
- [SIMD VF Pipeline Diagnostics Case](../../../example/sample_simd_vf_double_buffer/README.md)
