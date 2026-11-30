/*
 * kd_budget.cpp - Host/cgroup RAM detection, --memory-budget scheduling, and --doctor
 * diagnostics for kd-hifiasm (MalamuteAsm).
 *
 * MIT License
 * Copyright (c) 2026 Kairyu-DNA contributors
 */

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined(__APPLE__) && defined(__MACH__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

#include "kd_budget.h"
#include "kd_gzio.h"
#include "kd_simd_neon.h"

#ifdef __linux__
static int kd_read_u64_file(const char *path, uint64_t *out)
{
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    char buf[128];
    if (!fgets(buf, sizeof(buf), fp)) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    if (strncmp(buf, "max", 3) == 0) return 0;
    char *end = NULL;
    errno = 0;
    unsigned long long val = strtoull(buf, &end, 10);
    if (errno != 0 || end == buf) return 0;
    /* Ignore Linux cgroup v1 sentinel values near INT64_MAX */
    if (val >= (1ULL << 60)) return 0;
    *out = (uint64_t)val;
    return 1;
}
#endif

void kd_detect_host_memory(kd_host_mem_t *out)
{
    memset(out, 0, sizeof(*out));

    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    out->logical_cpus = (ncpu > 0) ? (int)ncpu : 1;

#if defined(__APPLE__) && defined(__MACH__)
    uint64_t memsize = 0;
    size_t sz = sizeof(memsize);
    if (sysctlbyname("hw.memsize", &memsize, &sz, NULL, 0) == 0) {
        out->total_bytes = memsize;
    }
    vm_size_t page_size = 0;
    vm_statistics64_data_t vm_stats;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_page_size(mach_host_self(), &page_size) == KERN_SUCCESS &&
        host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&vm_stats, &count) == KERN_SUCCESS) {
        uint64_t avail_pages = (uint64_t)vm_stats.free_count
                             + (uint64_t)vm_stats.inactive_count
                             + (uint64_t)vm_stats.purgeable_count;
        out->available_bytes = avail_pages * (uint64_t)page_size;
    }
    if (out->available_bytes == 0 || out->available_bytes > out->total_bytes) {
        out->available_bytes = out->total_bytes;
    }
#elif defined(__linux__)
    FILE *fp = fopen("/proc/meminfo", "r");
    if (fp) {
        char line[256];
        while (fgets(line, sizeof(line), fp)) {
            unsigned long long kb = 0;
            if (sscanf(line, "MemTotal: %llu kB", &kb) == 1) {
                out->total_bytes = (uint64_t)kb * 1024ULL;
            } else if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
                out->available_bytes = (uint64_t)kb * 1024ULL;
            }
        }
        fclose(fp);
    }
    uint64_t cg = 0;
    if (kd_read_u64_file("/sys/fs/cgroup/memory.max", &cg) ||
        kd_read_u64_file("/sys/fs/cgroup/memory/memory.limit_in_bytes", &cg)) {
        if (cg > 0 && (out->total_bytes == 0 || cg < out->total_bytes)) {
            out->cgroup_limit_bytes = cg;
            out->has_cgroup_limit = 1;
        }
    }
    if (out->available_bytes == 0) {
        out->available_bytes = out->total_bytes;
    }
#else
    long pages = sysconf(_SC_PHYS_PAGES);
    long psize = sysconf(_SC_PAGESIZE);
    if (pages > 0 && psize > 0) {
        out->total_bytes = (uint64_t)pages * (uint64_t)psize;
        out->available_bytes = out->total_bytes;
    }
#endif
}

int kd_parse_memory_budget(const char *arg, uint64_t *out_bytes, int *is_auto)
{
    if (!arg || arg[0] == '\0') return 0;
    if (is_auto) *is_auto = 0;
    if (strcmp(arg, "auto") == 0 || strcmp(arg, "AUTO") == 0) {
        if (out_bytes) *out_bytes = 0;
        if (is_auto) *is_auto = 1;
        return 1;
    }

    char *end = NULL;
    errno = 0;
    double val = strtod(arg, &end);
    if (errno != 0 || end == arg || !(val > 0.0) || !isfinite(val)) return 0;

    while (*end && isspace((unsigned char)*end)) ++end;

    double mult = 1.0;
    if (*end == '\0' || strcmp(end, "B") == 0 || strcmp(end, "b") == 0) {
        mult = 1.0;
    } else if (strcmp(end, "K") == 0 || strcmp(end, "k") == 0 ||
               strcmp(end, "KB") == 0 || strcmp(end, "KiB") == 0 || strcmp(end, "kb") == 0) {
        mult = 1024.0;
    } else if (strcmp(end, "M") == 0 || strcmp(end, "m") == 0 ||
               strcmp(end, "MB") == 0 || strcmp(end, "MiB") == 0 || strcmp(end, "mb") == 0) {
        mult = 1024.0 * 1024.0;
    } else if (strcmp(end, "G") == 0 || strcmp(end, "g") == 0 ||
               strcmp(end, "GB") == 0 || strcmp(end, "GiB") == 0 || strcmp(end, "gb") == 0) {
        mult = 1024.0 * 1024.0 * 1024.0;
    } else if (strcmp(end, "T") == 0 || strcmp(end, "t") == 0 ||
               strcmp(end, "TB") == 0 || strcmp(end, "TiB") == 0 || strcmp(end, "tb") == 0) {
        mult = 1024.0 * 1024.0 * 1024.0 * 1024.0;
    } else {
        return 0;
    }

    double bytes = val * mult;
    if (bytes < (64.0 * 1024.0 * 1024.0)) return 0; /* minimum 64 MiB */
    if (out_bytes) *out_bytes = (uint64_t)bytes;
    return 1;
}

uint64_t kd_bloom_bytes_for_shift(int bf_shift)
{
    /* yak_bf_init requires bf_shift - pre(12) >= YAK_BLK_SHIFT(9), so shift >= 21. */
    if (bf_shift < 21 || bf_shift > 42) return 0;
    return 1ULL << (bf_shift - 3);
}

int kd_recommend_bf_shift(uint64_t budget_bytes)
{
    /*
     * Target bloom filter memory <= 25% of effective RAM budget so 8-16 GiB Macs
     * never OOM on hifiasm's upstream 37-bit (16 GiB) default bloom filter.
     * For budgets below 768 MiB, disable bloom filtering (0) to save fixed overhead.
     */
    const uint64_t MiB = 1024ULL * 1024ULL;
    const uint64_t GiB = 1024ULL * MiB;
    if (budget_bytes < 768ULL * MiB) return 0;
    if (budget_bytes < 1536ULL * MiB) return 31;  /* 256 MiB */
    if (budget_bytes < 3ULL * GiB)    return 32;  /* 512 MiB */
    if (budget_bytes < 6ULL * GiB)    return 33;  /* 1 GiB */
    if (budget_bytes < 12ULL * GiB)   return 34;  /* 2 GiB (safe on 8 GiB Macs) */
    if (budget_bytes < 24ULL * GiB)   return 35;  /* 4 GiB (safe on 16 GiB Macs) */
    if (budget_bytes < 48ULL * GiB)   return 36;  /* 8 GiB (safe on 32 GiB Macs) */
    return 37;                                    /* 16 GiB (stock default on >=48 GiB) */
}

static int kd_max_safe_threads(uint64_t budget_bytes, int logical_cpus)
{
    const uint64_t GiB = 1024ULL * 1024ULL * 1024ULL;
    int cap = logical_cpus > 0 ? logical_cpus : 1;
    if (budget_bytes <= 2ULL * GiB) {
        if (cap > 4) cap = 4;
    } else if (budget_bytes <= 4ULL * GiB) {
        if (cap > 6) cap = 6;
    } else if (budget_bytes <= 8ULL * GiB) {
        if (cap > 8) cap = 8;
    } else if (budget_bytes <= 16ULL * GiB) {
        if (cap > 12) cap = 12;
    }
    return cap > 0 ? cap : 1;
}

void kd_plan_hifiasm_budget(
    const kd_host_mem_t *host,
    uint64_t requested_bytes,
    int is_auto,
    int user_set_bf,
    int current_bf,
    int user_set_threads,
    int current_threads,
    kd_hifiasm_plan_t *plan)
{
    memset(plan, 0, sizeof(*plan));
    plan->requested_bytes = requested_bytes;

    uint64_t host_cap = host->total_bytes;
    if (host->has_cgroup_limit && (host_cap == 0 || host->cgroup_limit_bytes < host_cap)) {
        host_cap = host->cgroup_limit_bytes;
    }

    uint64_t eff = requested_bytes;
    if (is_auto || eff == 0) {
        /* Reserve 20% headroom for OS and file cache in auto mode */
        eff = (host_cap > 0) ? (uint64_t)(host_cap * 4ULL / 5ULL) : (8ULL << 30);
    } else if (host_cap > 0 && eff > host_cap) {
        eff = host_cap;
    }
    plan->effective_budget_bytes = eff;

    if (user_set_bf) {
        plan->bf_shift = current_bf;
        plan->bf_overridden_by_user = 1;
    } else {
        plan->bf_shift = kd_recommend_bf_shift(eff);
    }
    plan->bloom_bytes = kd_bloom_bytes_for_shift(plan->bf_shift);
    if (plan->bloom_bytes > eff) {
        plan->bf_exceeds_budget = 1;
    }

    int safe_thr = kd_max_safe_threads(eff, host->logical_cpus);
    if (user_set_threads && current_threads > safe_thr) {
        plan->threads = safe_thr;
        plan->threads_capped = 1;
    } else {
        plan->threads = current_threads;
    }
}

void kd_print_hifiasm_doctor(FILE *fp, const char *kd_version, const char *upstream_version)
{
    kd_host_mem_t host;
    kd_detect_host_memory(&host);

    uint64_t host_cap = host.total_bytes;
    if (host.has_cgroup_limit && (host_cap == 0 || host.cgroup_limit_bytes < host_cap)) {
        host_cap = host.cgroup_limit_bytes;
    }
    uint64_t auto_budget = (host_cap > 0) ? (host_cap * 4ULL / 5ULL) : (8ULL << 30);
    int rec_bf = kd_recommend_bf_shift(auto_budget);
    uint64_t rec_bloom = kd_bloom_bytes_for_shift(rec_bf);
    int rec_thr = kd_max_safe_threads(auto_budget, host.logical_cpus);

    const double GiB = 1024.0 * 1024.0 * 1024.0;
    fprintf(fp, "kd-hifiasm doctor\n");
    fprintf(fp, "  version:           %s (upstream hifiasm %s)\n", kd_version, upstream_version);
    fprintf(fp, "  simd_backend:      %s\n", KD_SIMD_BACKEND);
    fprintf(fp, "  gzip_backend:      %s\n", kd_gzio_backend_name());
    fprintf(fp, "  logical_cpus:      %d\n", host.logical_cpus);
    fprintf(fp, "  host_ram_gib:      %.2f\n", host.total_bytes / GiB);
    fprintf(fp, "  available_ram_gib: %.2f\n", host.available_bytes / GiB);
    if (host.has_cgroup_limit) {
        fprintf(fp, "  cgroup_limit_gib:  %.2f\n", host.cgroup_limit_bytes / GiB);
    } else {
        fprintf(fp, "  cgroup_limit_gib:  none\n");
    }
    fprintf(fp, "  auto_budget_gib:   %.2f\n", auto_budget / GiB);
    fprintf(fp, "  recommended_f:     %d (bloom filter %.2f GiB; stock default -f 37 uses 16.00 GiB)\n",
            rec_bf, rec_bloom / GiB);
    fprintf(fp, "  recommended_t_cap: %d\n", rec_thr);
}
