/*
 * kd_budget.h - Host/cgroup RAM detection, --memory-budget scheduling, and --doctor
 * diagnostics for kd-hifiasm (MalamuteAsm).
 *
 * MIT License
 * Copyright (c) 2026 Kairyu-DNA contributors
 */

#ifndef KD_BUDGET_H
#define KD_BUDGET_H

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t total_bytes;
    uint64_t available_bytes;
    uint64_t cgroup_limit_bytes;
    int has_cgroup_limit;
    int logical_cpus;
} kd_host_mem_t;

typedef struct {
    uint64_t requested_bytes;
    uint64_t effective_budget_bytes;
    int bf_shift;
    uint64_t bloom_bytes;
    int threads;
    int bf_overridden_by_user;
    int bf_exceeds_budget;
    int threads_capped;
} kd_hifiasm_plan_t;

int kd_parse_memory_budget(const char *arg, uint64_t *out_bytes, int *is_auto);
void kd_detect_host_memory(kd_host_mem_t *out);
uint64_t kd_bloom_bytes_for_shift(int bf_shift);
int kd_recommend_bf_shift(uint64_t budget_bytes);
void kd_plan_hifiasm_budget(
    const kd_host_mem_t *host,
    uint64_t requested_bytes,
    int is_auto,
    int user_set_bf,
    int current_bf,
    int user_set_threads,
    int current_threads,
    kd_hifiasm_plan_t *plan);
void kd_print_hifiasm_doctor(FILE *fp, const char *kd_version, const char *upstream_version);

#ifdef __cplusplus
}
#endif

#endif /* KD_BUDGET_H */
