/* Portable byte-order helpers and checked allocation for the asset converter.
 * Everything here is plain C99 so the converter builds both on the host and on AmigaOS. */
#ifndef H2_IO_H
#define H2_IO_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static inline uint16_t rd_le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void die(const char *fmt, ...);

/* Big-endian output stream, buffered in memory and written in one go. */
typedef struct {
    uint8_t *buf;
    size_t len, cap;
} OutBuf;

void ob_init(OutBuf *o);
void ob_free(OutBuf *o);
void ob_u8(OutBuf *o, unsigned v);
void ob_be16(OutBuf *o, unsigned v);
void ob_be32(OutBuf *o, uint32_t v);
void ob_bytes(OutBuf *o, const void *p, size_t n);
void ob_align(OutBuf *o, size_t a);
void ob_patch_be32(OutBuf *o, size_t at, uint32_t v);
void ob_save(const OutBuf *o, const char *path);

uint8_t *load_file(const char *path, size_t *len);

/* The target the converter writes for (h2conv -t): 0 AGA (planar, the 128 + 128 palette), 1 RTG
 * (chunky, the original palette; see docs/rtg.md). */
extern int conv_rtg;

#endif
