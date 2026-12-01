/* host stub of PS2RC's hle.h: just what hle_gs.c needs */
#include <stdint.h>
#include <stdio.h>
void hle_logf(const char *fmt, ...);
#define LOG(...) hle_logf(__VA_ARGS__)
uint64_t hle_gs_priv_read(uint32_t off);
extern uint32_t hle_gs_csr;
extern uint8_t *hle_ram;
static void gs_dump_bmp_as(const uint32_t *fb, const char *pfx) { (void)fb; (void)pfx; }
static uint32_t gw(uint32_t a) { (void)a; return 0; }
static int hle_pack_write_file(const char *b, const void *d, uint32_t l) { (void)b; (void)d; (void)l; return 1; }
static uint32_t ge_draws;
