/* Host bench: run the pack's software GS (hle_gs.c, unchanged) on a PCSX2 GS dump.
 * bench <dump.gs> <vram_offset_in_state> <out_prefix> [frames]
 * Loads the dump's GS memory, feeds every GIF transfer, and at each VSync writes the 512x448 CT32 buffer at
 * bp 6656 (the scene) and bp 0 (display) as BMP. */
#include <stdarg.h>
#include <stdlib.h>
#include "hle_gs.c"
uint32_t hle_gs_csr;
uint8_t *hle_ram;
static int quiet = 1;
void hle_logf(const char *fmt, ...) { if (quiet) return; va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); }
uint64_t hle_gs_priv_read(uint32_t off) { (void)off; return 0; }
void pack_iop_vblank(void) {}
static void bmp(const char *name, uint32_t bp, uint32_t bw, int w, int h)
{
    FILE *f = fopen(name, "wb");
    uint32_t row = (uint32_t)w * 3, img = row * (uint32_t)h, hdr[13] = {0};
    hdr[0] = 54 + img; hdr[2] = 54; hdr[3] = 40; hdr[4] = (uint32_t)w; hdr[5] = (uint32_t)h; hdr[6] = 1 | 24 << 16; hdr[8] = img;
    fwrite("BM", 1, 2, f); fwrite(hdr, 4, 13, f);
    uint8_t *line = malloc(row);
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            uint32_t p = gsm[addr32(bp, bw, (uint32_t)x, (uint32_t)y)];
            line[x * 3] = (uint8_t)(p >> 16); line[x * 3 + 1] = (uint8_t)(p >> 8); line[x * 3 + 2] = (uint8_t)p;
        }
        fwrite(line, 1, row, f);
    }
    free(line); fclose(f);
}
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n); fread(d, 1, (size_t)n, f); fclose(f);
    uint32_t hs, ss; memcpy(&hs, d + 4, 4); memcpy(&ss, d + 12, 4);
    long st = 8 + hs, vo = atol(argv[2]);
    int khgs = !memcmp(d, "KHGS", 4);                 /* the port's own recording (gs_rec.khgs) */
    if (khgs) { st = 8; vo = 0; ss = GS_MEM_BYTES - 8192; }
    if (getenv("BENCH_LOG")) quiet = 0;
    hle_ram = calloc(32u << 20, 1);
    gsm = calloc(GS_MEM_BYTES / 4, 4);
    memcpy(gsm, d + st + vo, GS_MEM_BYTES);
    long p = st + ss + 8192;
    int frame = 0, maxf = argc > 4 ? atoi(argv[4]) : 99;
    uint8_t *buf = NULL; size_t cap = 0;
    while (p < n && frame < maxf) {
        uint8_t t = d[p++];
        if (t == 0) {
            uint32_t sz; int pb = khgs ? 0 : 1;          /* PCSX2 has a path byte, KHGS not */
            memcpy(&sz, d + p + pb, 4); p += 4 + pb;
            if (sz > cap) { cap = sz; buf = realloc(buf, cap); }
            memcpy(buf, d + p, sz);                  /* aligned copy */
            hle_gs_gif_feed(buf, sz);
            p += sz;
        } else if (t == 1) {
            p++; frame++;
            char nm[256];
            snprintf(nm, sizeof nm, "%s_scene_%d.bmp", argv[3], frame); bmp(nm, 6656, 8, 512, 448);
            snprintf(nm, sizeof nm, "%s_disp_%d.bmp", argv[3], frame); bmp(nm, 0, 8, 512, 448);
            fprintf(stderr, "vsync %d\n", frame);
        } else if (t == 2) p += 4;
        else if (t == 3) p += 8192;
        else { fprintf(stderr, "bad packet %u\n", t); break; }
    }
    fprintf(stderr, "prims: pt %u ln %u ls %u tri %u strip %u fan %u spr %u; pixels %u; feeds %u tags %u\n", prims_drawn[0],
            prims_drawn[1], prims_drawn[2], prims_drawn[3], prims_drawn[4], prims_drawn[5], prims_drawn[6], pixels_drawn,
            feeds, tags);
    return 0;
}
