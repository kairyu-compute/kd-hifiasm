/*
 * kd_gzio.h - Fast gzip, BGZF, and plain-file reader with libdeflate acceleration
 * and automatic zlib streaming fallback.
 *
 * MIT License
 * Copyright (c) 2026 Kairyu-DNA contributors
 */

#ifndef KD_GZIO_H
#define KD_GZIO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kd_gz_s kd_gz_t;

void kd_gzio_set_mem_budget(uint64_t budget_bytes);
const char *kd_gzio_backend_name(void);

kd_gz_t *kd_gzopen(const char *path, const char *mode);
int kd_gzread(kd_gz_t *fp, void *buf, unsigned int len);
int kd_gzclose(kd_gz_t *fp);

#ifdef __cplusplus
}
#endif

#endif /* KD_GZIO_H */
