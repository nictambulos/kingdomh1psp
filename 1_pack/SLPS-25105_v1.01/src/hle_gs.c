/* hle_gs.c - Kingdom Hearts (SLPS-25105): a software Graphics Synthesizer for the PSP port.
 *
 * hle_mmio.c hands every GIF DMA transfer (channel 2) to hle_gs_gif_feed(data, bytes). This file keeps the GS state:
 *   - 4 MB of GS local memory. PSMCT32/24 use the real page / block / column layout (so the 4-bit-high / 8-bit-high
 *     formats T4HL/T4HH/T8H, which live in the top byte of CT32 words, alias correctly). PSMT8 and PSMT4 use the real
 *     page and block sizes and the GS column order inside a block (column8 / column4): CT32 uploads read as T8 / T4
 *     alias as on the hardware (2026-11-28; before, a linear order made the field's indexed textures garbage).
 *   - the GIF parser (PACKED / REGLIST / IMAGE), state kept across DMA transfers;
 *   - host->local transfers (BITBLTBUF/TRXPOS/TRXREG/TRXDIR) and local->local copies;
 *   - primitives: point, line, triangle (list/strip/fan), sprite; flat or Gouraud colour, UV or STQ texturing with
 *     CT32/CT24/T8/T4/T8H/T4HL/T4HH textures and CT32 CLUTs (CSM1), TFX/TCC, alpha test, ALPHA blending, scissor,
 *     XYOFFSET, FBMSK; contexts 1 and 2. No Z buffer, no fog, no mipmaps, nearest filtering.
 * hle_pack_vblank (called by the core at every VBlank start) presents the displayed circuit (PMODE / DISPFB /
 * DISPLAY) scaled to the PSP screen.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hle.h"
#ifdef HLE_PSP
#include <pspdisplay.h>
#include <pspkernel.h>
#endif

/* ------------------------------------------------------------------ statistics (session.log) */
static uint32_t feeds, tags, tag_mode[4], image_qw, prims_drawn[8], pixels_drawn, frames_shown, uploads;
static uint32_t psm_tex[64], psm_blt[64], psm_frame[64];
/* host time (microseconds) spent in the parts of the renderer - the report's profile */
#ifdef HLE_PSP
#include <pspkernel.h>
#define GS_PROFILE 0                                   /* 1: host time of the renderer parts (6 syscalls a primitive) */
#if GS_PROFILE
#define GS_NOW() sceKernelGetSystemTimeLow()
#else
#define GS_NOW() 0u
#endif
#else
#define GS_NOW() 0u
#endif
static uint32_t us_feed, us_xfer, us_decode, us_sync, us_vblank, us_readback, us_draw, us_swdraw;

/* ------------------------------------------------------------------ GS local memory */
#define GS_MEM_BYTES (4u << 20)
static uint32_t *gsm;                                    /* 1 M words */
#define TRACE_FRAME 3000u
static uint32_t ft_lines;
static uint32_t ft_frame = 3150u;               /* the frame after the first T8 read of tbp 13824 */
static inline int ft_on(void) { return frames_shown >= ft_frame && frames_shown < ft_frame + 2 && ft_lines < 6000; }

static const uint8_t block32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23},
                                      {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
static const uint8_t column32[8][8] = {{0, 1, 4, 5, 8, 9, 12, 13},     {2, 3, 6, 7, 10, 11, 14, 15},
                                       {16, 17, 20, 21, 24, 25, 28, 29}, {18, 19, 22, 23, 26, 27, 30, 31},
                                       {32, 33, 36, 37, 40, 41, 44, 45}, {34, 35, 38, 39, 42, 43, 46, 47},
                                       {48, 49, 52, 53, 56, 57, 60, 61}, {50, 51, 54, 55, 58, 59, 62, 63}};
static const uint8_t block4[8][4] = {{0, 2, 8, 10},   {1, 3, 9, 11},   {4, 6, 12, 14},  {5, 7, 13, 15},
                                     {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};

/* word address of a PSMCT32 pixel: bp in 64-word blocks, bw in 64-pixel units */
static inline uint32_t addr32(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y)
{
    uint32_t page = (x >> 6) + (y >> 5) * (bw ? bw : 1);
    return (bp * 64u + page * 2048u + block32[(y >> 3) & 3][(x >> 3) & 7] * 64u + column32[y & 7][x & 7])
           & (GS_MEM_BYTES / 4 - 1);
}
/* the GS's own pixel order inside a 256-byte block (PSMT8: byte index of a 16x16 block; PSMT4: nibble index of a
   32x16 block). With them a CT32 upload read as T8 / T4 lands on the same bytes as on the hardware (Kingdom Hearts
   uploads its indexed textures as CT32 and samples them as T8 / T4). */
static const uint8_t column8[16][16] = {
    {0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54},
    {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
    {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23},
    {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31},
    {96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86},
    {104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94},
    {65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119},
    {73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127},
    {128, 132, 144, 148, 160, 164, 176, 180, 130, 134, 146, 150, 162, 166, 178, 182},
    {136, 140, 152, 156, 168, 172, 184, 188, 138, 142, 154, 158, 170, 174, 186, 190},
    {161, 165, 177, 181, 129, 133, 145, 149, 163, 167, 179, 183, 131, 135, 147, 151},
    {169, 173, 185, 189, 137, 141, 153, 157, 171, 175, 187, 191, 139, 143, 155, 159},
    {224, 228, 240, 244, 192, 196, 208, 212, 226, 230, 242, 246, 194, 198, 210, 214},
    {232, 236, 248, 252, 200, 204, 216, 220, 234, 238, 250, 254, 202, 206, 218, 222},
    {193, 197, 209, 213, 225, 229, 241, 245, 195, 199, 211, 215, 227, 231, 243, 247},
    {201, 205, 217, 221, 233, 237, 249, 253, 203, 207, 219, 223, 235, 239, 251, 255},
};
static const uint16_t column4[16][32] = {
    {0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110},
    {16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126},
    {65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47},
    {81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63},
    {192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170, 196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174},
    {208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186, 212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190},
    {129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235, 133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239},
    {145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251, 149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255},
    {256, 264, 288, 296, 320, 328, 352, 360, 258, 266, 290, 298, 322, 330, 354, 362, 260, 268, 292, 300, 324, 332, 356, 364, 262, 270, 294, 302, 326, 334, 358, 366},
    {272, 280, 304, 312, 336, 344, 368, 376, 274, 282, 306, 314, 338, 346, 370, 378, 276, 284, 308, 316, 340, 348, 372, 380, 278, 286, 310, 318, 342, 350, 374, 382},
    {321, 329, 353, 361, 257, 265, 289, 297, 323, 331, 355, 363, 259, 267, 291, 299, 325, 333, 357, 365, 261, 269, 293, 301, 327, 335, 359, 367, 263, 271, 295, 303},
    {337, 345, 369, 377, 273, 281, 305, 313, 339, 347, 371, 379, 275, 283, 307, 315, 341, 349, 373, 381, 277, 285, 309, 317, 343, 351, 375, 383, 279, 287, 311, 319},
    {448, 456, 480, 488, 384, 392, 416, 424, 450, 458, 482, 490, 386, 394, 418, 426, 452, 460, 484, 492, 388, 396, 420, 428, 454, 462, 486, 494, 390, 398, 422, 430},
    {464, 472, 496, 504, 400, 408, 432, 440, 466, 474, 498, 506, 402, 410, 434, 442, 468, 476, 500, 508, 404, 412, 436, 444, 470, 478, 502, 510, 406, 414, 438, 446},
    {385, 393, 417, 425, 449, 457, 481, 489, 387, 395, 419, 427, 451, 459, 483, 491, 389, 397, 421, 429, 453, 461, 485, 493, 391, 399, 423, 431, 455, 463, 487, 495},
    {401, 409, 433, 441, 465, 473, 497, 505, 403, 411, 435, 443, 467, 475, 499, 507, 405, 413, 437, 445, 469, 477, 501, 509, 407, 415, 439, 447, 471, 479, 503, 511},
};
/* byte address of a PSMT8 pixel: page 128x64, block 16x16 (32 per page, CT32 block order), GS column order */
static inline uint32_t addr8(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y)
{
    uint32_t pw = (bw + 1) >> 1;
    uint32_t page = (x >> 7) + (y >> 6) * (pw ? pw : 1);
    return (bp * 256u + page * 8192u + block32[(y >> 4) & 3][(x >> 4) & 7] * 256u + column8[y & 15][x & 15])
           & (GS_MEM_BYTES - 1);
}
/* nibble address of a PSMT4 pixel: page 128x128, block 32x16 (CT16 block order), GS column order */
/* 16-bit layouts: page 64x64, block 16x8 (block order per format), column table in halfwords */
static const uint8_t block16[4][8][4] = {
    {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}, {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}},
    {{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26}, {9, 11, 25, 27}, {4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31}},
    {{24, 26, 16, 18}, {25, 27, 17, 19}, {28, 30, 20, 22}, {29, 31, 21, 23}, {8, 10, 0, 2}, {9, 11, 1, 3}, {12, 14, 4, 6}, {13, 15, 5, 7}},
    {{24, 26, 8, 10}, {25, 27, 9, 11}, {16, 18, 0, 2}, {17, 19, 1, 3}, {28, 30, 12, 14}, {29, 31, 13, 15}, {20, 22, 4, 6}, {21, 23, 5, 7}}};
static const uint8_t column16[8][16] = {
    {0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27}, {4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31},
    {32, 34, 40, 42, 48, 50, 56, 58, 33, 35, 41, 43, 49, 51, 57, 59}, {36, 38, 44, 46, 52, 54, 60, 62, 37, 39, 45, 47, 53, 55, 61, 63},
    {64, 66, 72, 74, 80, 82, 88, 90, 65, 67, 73, 75, 81, 83, 89, 91}, {68, 70, 76, 78, 84, 86, 92, 94, 69, 71, 77, 79, 85, 87, 93, 95},
    {96, 98, 104, 106, 112, 114, 120, 122, 97, 99, 105, 107, 113, 115, 121, 123},
    {100, 102, 108, 110, 116, 118, 124, 126, 101, 103, 109, 111, 117, 119, 125, 127}};
/* halfword address; kind 0 CT16, 1 CT16S, 2 Z16, 3 Z16S */
static inline uint32_t addr16(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, int kind)
{
    uint32_t page = (x >> 6) + (y >> 6) * (bw ? bw : 1);
    uint32_t blk = block16[kind][(y >> 3) & 7][(x >> 4) & 3];
    return ((bp + page * 32 + blk) * 128 + column16[y & 7][x & 15]) & (GS_MEM_BYTES / 2 - 1);
}
static inline uint32_t addr4(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y)
{
    uint32_t pw = (bw + 1) >> 1;
    uint32_t page = (x >> 7) + (y >> 7) * (pw ? pw : 1);
    return (bp * 512u + page * 16384u + block4[(y >> 4) & 7][(x >> 5) & 3] * 512u + column4[y & 15][x & 31])
           & (GS_MEM_BYTES * 2 - 1);
}

static inline uint32_t rd_t8(uint32_t a) { return ((uint8_t *)gsm)[a]; }
static inline void wr_t8(uint32_t a, uint32_t v) { ((uint8_t *)gsm)[a] = (uint8_t)v; }
static inline uint32_t rd_t4(uint32_t a) { return (((uint8_t *)gsm)[a >> 1] >> ((a & 1) * 4)) & 15; }
static inline void wr_t4(uint32_t a, uint32_t v)
{
    uint8_t *p = &((uint8_t *)gsm)[a >> 1];
    *p = (a & 1) ? (uint8_t)((*p & 0x0F) | (v << 4)) : (uint8_t)((*p & 0xF0) | (v & 15));
}

/* write one pixel value in format psm at (x, y) of buffer (bp, bw) */
static void put_pixel(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, uint32_t v)
{
    switch (psm) {
    case 0x00: gsm[addr32(bp, bw, x, y)] = v; break;                                       /* CT32 */
    case 0x01: { uint32_t *w = &gsm[addr32(bp, bw, x, y)]; *w = (*w & 0xFF000000u) | (v & 0xFFFFFF); break; }
    case 0x13: wr_t8(addr8(bp, bw, x, y), v); break;                                       /* T8 */
    case 0x14: wr_t4(addr4(bp, bw, x, y), v); break;                                       /* T4 */
    case 0x1B: { uint32_t *w = &gsm[addr32(bp, bw, x, y)]; *w = (*w & 0x00FFFFFFu) | (v << 24); break; }  /* T8H */
    case 0x24: { uint32_t *w = &gsm[addr32(bp, bw, x, y)]; *w = (*w & ~0x0F000000u) | ((v & 15) << 24); break; }
    case 0x2C: { uint32_t *w = &gsm[addr32(bp, bw, x, y)]; *w = (*w & ~0xF0000000u) | ((v & 15) << 28); break; }
    default: break;                                                                        /* CT16 / Z: not used */
    }
}

/* ------------------------------------------------------------------ GS registers */
typedef struct {
    uint64_t tex0, clamp, tex1, xyoffset, scissor, alpha, test, frame, zbuf;
} GsCtx;
static GsCtx ctx[2];
static uint64_t prim, prmodecont = 1, texa, bitbltbuf, trxpos, trxreg, fba[2], pabe, colclamp = 1, dthe;
static uint32_t rgba = 0x80808080u;                     /* R | G << 8 | B << 16 | A << 24 */
static float q_cur = 1.0f, s_cur, t_cur;
static uint32_t u_cur, v_cur;

typedef struct { int32_t x, y; uint32_t z; uint32_t c; float s, t, q; int32_t u, v; } Vtx;   /* x, y, u, v: 1/16 */
static Vtx vq[3];
static int vn;                                          /* vertices in the queue */
static int strip_n;                                     /* vertices since the strip / fan start */

/* host->local transfer in progress */
static struct { int active; uint32_t psm, bp, bw, x0, y0, w, h, x, y; uint32_t carry, ncarry; } xfer;

static uint32_t sw_mark_bp = 0xFFFFFFFFu;               /* the small (software) target last marked dirty */
static void draw_kick(void);
static void draw_triangle_sw(const Vtx *v0, const Vtx *v1, const Vtx *v2);
static void draw_kick_body(uint32_t p);

/* GS memory written by uploads, as block ranges [lo, hi) with a generation (the GE texture cache drops only the
   textures / CLUTs an upload overlaps). Conservative: whole page rows of the buffer. */
#define GS_DIRTY_N 64
static struct { uint32_t lo, hi, gen; } gs_dirty[GS_DIRTY_N];
static uint32_t gs_gen = 1;
/* block range of rows y0..y0+h of a buffer (bp, bw, psm) */
static void gs_block_range(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t y0, uint32_t h, uint32_t *lo, uint32_t *hi)
{
    uint32_t ph = psm == 0x14 ? 128 : psm == 0x13 ? 64 : 32;            /* page height (T4, T8, CT32 family) */
    uint32_t ppr = psm == 0x14 || psm == 0x13 ? (bw + 1) >> 1 : bw;      /* pages per row of the buffer */
    if (!ppr) ppr = 1;
    *lo = bp + (y0 / ph) * ppr * 32;
    *hi = bp + ((y0 + h + ph - 1) / ph) * ppr * 32 + 32;
}
static void gs_mark_dirty(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t y0, uint32_t h)
{
    uint32_t i = gs_gen % GS_DIRTY_N;
    gs_block_range(bp, bw, psm, y0, h, &gs_dirty[i].lo, &gs_dirty[i].hi);
    gs_dirty[i].gen = gs_gen++;
}
/* 1 when a block range was written by an upload after generation g */
static int gs_written_since(uint32_t lo, uint32_t hi, uint32_t g)
{
    if (gs_gen - g >= GS_DIRTY_N) return 1;                               /* older than the ring: assume written */
    for (uint32_t k = g; k < gs_gen; k++) {
        uint32_t i = k % GS_DIRTY_N;
        if (gs_dirty[i].gen == k && gs_dirty[i].lo < hi && lo < gs_dirty[i].hi) return 1;
    }
    return 0;
}

/* Repeated uploads. The title screen uploads the same textures every frame; marking them dirty made the GE texture
   cache decode them again. Each host->local transfer is hashed; when the same transfer (BITBLTBUF, TRXPOS, TRXREG)
   brings the same data as the last time and nothing else wrote that memory since, it marks nothing. */
#define GS_UP_N 64
static struct { uint64_t bbuf, pos, reg; uint32_t hash, lo, hi; int valid; } gs_up[GS_UP_N];
static uint32_t gs_up_next, gs_up_same, gs_up_changed;
static struct { uint64_t bbuf, pos, reg; uint32_t hash; } xup;
static void gs_up_forget(uint32_t lo, uint32_t hi)       /* memory [lo, hi) written: its upload records are stale */
{
    for (int i = 0; i < GS_UP_N; i++)
        if (gs_up[i].valid && gs_up[i].lo < hi && lo < gs_up[i].hi) gs_up[i].valid = 0;
}
static void gs_write_range(uint64_t bb, uint64_t pos, uint64_t reg, uint32_t psm, uint32_t *lo, uint32_t *hi)
{
    gs_block_range((bb >> 32) & 0x3FFF, (bb >> 48) & 63, psm, (pos >> 48) & 0x7FF, (reg >> 32) & 0xFFF, lo, hi);
}
static void xfer_done(int complete)                     /* the end of a host->local transfer (or its abandonment) */
{
    uint32_t lo, hi;
    gs_write_range(xup.bbuf, xup.pos, xup.reg, (xup.bbuf >> 56) & 63, &lo, &hi);
    if (complete)
        for (int i = 0; i < GS_UP_N; i++)
            if (gs_up[i].valid && gs_up[i].bbuf == xup.bbuf && gs_up[i].pos == xup.pos && gs_up[i].reg == xup.reg &&
                gs_up[i].hash == xup.hash) { gs_up_same++; return; }   /* identical data: nothing changed */
    gs_up_changed++;
    gs_mark_dirty((xup.bbuf >> 32) & 0x3FFF, (xup.bbuf >> 48) & 63, (xup.bbuf >> 56) & 63, (xup.pos >> 48) & 0x7FF,
                  (xup.reg >> 32) & 0xFFF);
    gs_up_forget(lo, hi);
    if (!complete) return;
    uint32_t i = gs_up_next++ % GS_UP_N;
    gs_up[i].bbuf = xup.bbuf; gs_up[i].pos = xup.pos; gs_up[i].reg = xup.reg; gs_up[i].hash = xup.hash;
    gs_up[i].lo = lo; gs_up[i].hi = hi; gs_up[i].valid = 1;
}

static uint32_t up_bp[512], up_psm[512], up_n;           /* DIAG: distinct upload destinations (bp, psm) */
static void up_note(uint32_t bp, uint32_t psm)
{
    for (uint32_t i = 0; i < up_n; i++) if (up_bp[i] == bp && up_psm[i] == psm) return;
    if (up_n < 512) { up_bp[up_n] = bp; up_psm[up_n] = psm; up_n++; }
}
static int up_seen(uint32_t bp)
{
    for (uint32_t i = 0; i < up_n; i++) if (up_bp[i] == bp) return (int)up_psm[i] | 0x100;
    return 0;
}
static const uint8_t *gif_src, *rgba_src;            /* (tentative: defined below) */
static uint32_t gs_feed_bytes;
static void start_transfer(uint32_t dir)
{
    {                                                  /* DIAG: where the T4 / T8 uploads come from in guest RAM */
        static uint32_t n4;
        uint32_t dpsm = (uint32_t)(bitbltbuf >> 56) & 63;
        if (dir == 0 && (dpsm == 0x14 || dpsm == 0x13) && n4 < 40) {
            extern uint8_t *hle_ram;
            long ga = gif_src && gif_src >= hle_ram && gif_src < hle_ram + 32u * 1024 * 1024 ? (long)(gif_src - hle_ram) : -1;
            n4++;
            LOG("T4SRC: frame %u dpsm %02x dbp %u dbw %u %ux%u at (%u,%u), GIF data near guest %08lx (feed %u bytes)\n",
                frames_shown, dpsm, (unsigned)((bitbltbuf >> 32) & 0x3FFF), (unsigned)((bitbltbuf >> 48) & 63),
                (unsigned)(trxreg & 0xFFF), (unsigned)((trxreg >> 32) & 0xFFF), (unsigned)((trxpos >> 32) & 0x7FF),
                (unsigned)((trxpos >> 48) & 0x7FF), ga, gs_feed_bytes);
        }
    }
    if (ft_on()) { ft_lines++; LOG("FT: XFER dir %u BITBLTBUF %016llx TRXPOS %llx TRXREG %llx\n", dir,
        (unsigned long long)bitbltbuf, (unsigned long long)trxpos, (unsigned long long)trxreg); }
    if (xfer.active) { xfer.active = 0; xfer_done(0); }  /* an unfinished transfer: whatever it wrote is dirty */
    if (dir == 2) {
        uint32_t lo, hi;
        gs_mark_dirty((bitbltbuf >> 32) & 0x3FFF, (bitbltbuf >> 48) & 63, 0, (trxpos >> 48) & 0x7FF,
                      (trxreg >> 32) & 0xFFF);
        gs_write_range(bitbltbuf, trxpos, trxreg, 0, &lo, &hi);
        gs_up_forget(lo, hi);
    }
    if (dir == 0) {                                     /* host -> local: the IMAGE data follows */
        xup.bbuf = bitbltbuf; xup.pos = trxpos; xup.reg = trxreg; xup.hash = 2166136261u;
        xfer.active = 1;
        xfer.bp = (bitbltbuf >> 32) & 0x3FFF;
        xfer.bw = (bitbltbuf >> 48) & 63;
        xfer.psm = (bitbltbuf >> 56) & 63;
        xfer.x0 = xfer.x = (trxpos >> 32) & 0x7FF;
        xfer.y0 = xfer.y = (trxpos >> 48) & 0x7FF;
        xfer.w = trxreg & 0xFFF;
        xfer.h = (trxreg >> 32) & 0xFFF;
        xfer.ncarry = 0;
        psm_blt[xfer.psm]++;
        uploads++;
        up_note(xfer.bp, xfer.psm);
    } else if (dir == 2) {                              /* local -> local: CT32 family copied pixel by pixel */
        uint32_t sbp = bitbltbuf & 0x3FFF, sbw = (bitbltbuf >> 16) & 63;
        uint32_t dbp = (bitbltbuf >> 32) & 0x3FFF, dbw = (bitbltbuf >> 48) & 63;
        uint32_t sx = trxpos & 0x7FF, sy = (trxpos >> 16) & 0x7FF, dx = (trxpos >> 32) & 0x7FF, dy = (trxpos >> 48) & 0x7FF;
        uint32_t w = trxreg & 0xFFF, h = (trxreg >> 32) & 0xFFF;
        static uint32_t ll_logged;                      /* DIAG */
        if (ll_logged++ < 16) LOG("GSDIAG: local->local %ux%u bp %u bw %u (%u,%u) -> bp %u bw %u (%u,%u) psm %02x, frame %u\n",
                                  w, h, sbp, sbw, sx, sy, dbp, dbw, dx, dy, (unsigned)((bitbltbuf >> 24) & 63), frames_shown);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++)
                gsm[addr32(dbp, dbw, dx + x, dy + y)] = gsm[addr32(sbp, sbw, sx + x, sy + y)];
    }
}

/* one pixel of an IMAGE transfer */
static void xfer_pixel(uint32_t v)
{
    if (!xfer.active) return;
    put_pixel(xfer.psm, xfer.bp, xfer.bw, xfer.x, xfer.y, v);
    if (++xfer.x >= xfer.x0 + xfer.w) {
        xfer.x = xfer.x0;
        if (++xfer.y >= xfer.y0 + xfer.h) { xfer.active = 0; xfer_done(1); }
    }
}

/* n pixels of the current row were written by a fast path (never past the row end) */
static void xfer_skip(uint32_t n)
{
    xfer.x += n;
    if (xfer.x >= xfer.x0 + xfer.w) {
        xfer.x = xfer.x0;
        if (++xfer.y >= xfer.y0 + xfer.h) { xfer.active = 0; xfer_done(1); }
    }
}

/* one qword of IMAGE data */
static void xfer_qword(const uint8_t *b)
{
    if (!xfer.active) return;
    {                                                   /* FNV-1a over the data, 32 bits at a time */
        uint32_t h = xup.hash, w;
        for (int i = 0; i < 16; i += 4) { memcpy(&w, b + i, 4); h = (h ^ w) * 16777619u; }
        xup.hash = h;
    }
    /* fast paths: inside a block a row of 16 T8 / 32 T4 texels is 16 contiguous bytes, and CT32 pixels x, x + 1
       (x even) are adjacent words, so an aligned qword is copied whole instead of texel by texel (put_pixel). */
    uint32_t xe = xfer.x0 + xfer.w;
    if (xfer.psm == 0x13 && !(xfer.x & 15) && xfer.x + 16 <= xe) {
        /* the 16 texels of a block row are NOT contiguous in the real PSMT8 layout (column8): each byte goes to its
           own place (a whole 16-byte copy scrambled every T8 upload - the title menu's Japanese labels) */
        const uint8_t *col = column8[xfer.y & 15];
        uint32_t base = addr8(xfer.bp, xfer.bw, xfer.x, xfer.y) - col[0];
        uint8_t *m = (uint8_t *)gsm;
        for (int i = 0; i < 16; i++) m[(base + col[i]) & (GS_MEM_BYTES - 1)] = b[i];
        xfer_skip(16);
        return;
    }
    if (xfer.psm == 0x14 && !(xfer.x & 31) && xfer.x + 32 <= xe) {
        /* the 32 texels of a block row are NOT contiguous in the real PSMT4 layout (column4): each nibble goes to
           its own place (a whole 16-byte copy scrambled every T4 upload - the title menu labels) */
        /* per row of a block: the byte of each texel and its nibble (the block start is 512-nibble aligned, so the
           parity of the column4 entry is the nibble); built once */
        static uint16_t t4off[16][32];
        static uint8_t t4hi[16][32], t4init;
        if (!t4init) {
            for (int r = 0; r < 16; r++)
                for (int c = 0; c < 32; c++) { t4off[r][c] = (uint16_t)(column4[r][c] >> 1); t4hi[r][c] = column4[r][c] & 1; }
            t4init = 1;
        }
        uint32_t yr = xfer.y & 15;
        uint8_t *blk = (uint8_t *)gsm + (((addr4(xfer.bp, xfer.bw, xfer.x, xfer.y) - column4[yr][0]) >> 1) & (GS_MEM_BYTES - 1));
        const uint16_t *off = t4off[yr];
        const uint8_t *hi = t4hi[yr];
        for (int i = 0; i < 32; i += 2) {
            uint32_t two = b[i >> 1];
            uint8_t *p0 = blk + off[i], *p1 = blk + off[i + 1];
            *p0 = hi[i] ? (uint8_t)((*p0 & 0x0F) | (two << 4)) : (uint8_t)((*p0 & 0xF0) | (two & 15));
            *p1 = hi[i + 1] ? (uint8_t)((*p1 & 0x0F) | (two & 0xF0)) : (uint8_t)((*p1 & 0xF0) | (two >> 4));
        }
        xfer_skip(32);
        return;
    }
    if (xfer.psm == 0x00 && !(xfer.x & 1) && xfer.x + 4 <= xe) {
        memcpy(&gsm[addr32(xfer.bp, xfer.bw, xfer.x, xfer.y)], b, 8);
        memcpy(&gsm[addr32(xfer.bp, xfer.bw, xfer.x + 2, xfer.y)], b + 8, 8);
        xfer_skip(4);
        return;
    }
    switch (xfer.psm) {
    case 0x00: for (int i = 0; i < 16; i += 4) xfer_pixel(b[i] | b[i + 1] << 8 | b[i + 2] << 16 | (uint32_t)b[i + 3] << 24); break;
    case 0x01:                                          /* CT24: 3 bytes a pixel, packed across qwords */
        for (int i = 0; i < 16; i++) {
            xfer.carry |= (uint32_t)b[i] << (8 * xfer.ncarry);
            if (++xfer.ncarry == 3) { xfer_pixel(xfer.carry); xfer.carry = xfer.ncarry = 0; }
        }
        break;
    case 0x13: case 0x1B: for (int i = 0; i < 16; i++) xfer_pixel(b[i]); break;
    case 0x14: case 0x24: case 0x2C:
        for (int i = 0; i < 16; i++) { xfer_pixel(b[i] & 15); xfer_pixel(b[i] >> 4); }
        break;
    default: break;
    }
}

static inline float f32(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

static void add_vertex(int32_t x16, int32_t y16, uint32_t z, int kick)
{
    Vtx *v = &vq[vn < 3 ? vn : 2];
    v->x = x16; v->y = y16; v->z = z; v->c = rgba;
    v->s = s_cur; v->t = t_cur; v->q = q_cur; v->u = (int32_t)u_cur; v->v = (int32_t)v_cur;
    if (vn < 3) vn++;
    strip_n++;
    if (kick) draw_kick();
    else if (vn == 3) {                                    /* ADC vertex (XYZ3 / XYZF3, or packed ADC bit): it still
                                                              enters the queue. KH's field floor sends its fan centre
                                                              again with ADC between edge vertices; without the shift the
                                                              next vertex overwrote it (the near floor vanished) */
        uint32_t pt = (uint32_t)prim & 7;
        if (pt == 4) { vq[0] = vq[1]; vq[1] = vq[2]; vn = 2; }
        else if (pt == 5) { vq[1] = vq[2]; vn = 2; }
    }
}

/* the GS CLUT buffer (256 entries of 32 bits). Loaded when TEX0 / TEX2 is written, per CLD: 0 keep, 1 load,
   2 load + CBP0 = CBP, 3 load + CBP1 = CBP, 4 load if CBP != CBP0 (then CBP0 = CBP), 5 the same with CBP1.
   8-bit: 256 entries from CBP (CSM1, bits 3 and 4 swapped); 4-bit: the 8x2 block at CBP -> entries CSA*16..+15.
   Texels look their colour up here: a texture drawn with CLD 0 uses the palette loaded before (fonts, multi-
   palette textures), not whatever sits at its CBP now. CT32 CLUTs only (CPSM 0). */
static uint32_t clutbuf[256], clut_cbp0 = 0xFFFFFFFFu, clut_cbp1 = 0xFFFFFFFFu, clut_loads;
static void clut_load(uint64_t t)
{
    uint32_t cld = (uint32_t)(t >> 61) & 7, cbp = (uint32_t)(t >> 37) & 0x3FFF, psm = (uint32_t)(t >> 20) & 63;
    uint32_t csa = (uint32_t)(t >> 56) & 15;
    int ix8 = psm == 0x13 || psm == 0x1B, ix4 = psm == 0x14 || psm == 0x24 || psm == 0x2C;
    if (!gsm || (!ix8 && !ix4)) return;
    switch (cld) {
    case 0: return;
    case 2: clut_cbp0 = cbp; break;
    case 3: clut_cbp1 = cbp; break;
    case 4: if (cbp == clut_cbp0) return; clut_cbp0 = cbp; break;
    case 5: if (cbp == clut_cbp1) return; clut_cbp1 = cbp; break;
    default: break;
    }
    clut_loads++;
    if (ix8)
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t j = (i & 0xE7) | ((i & 8) << 1) | ((i & 0x10) >> 1);
            clutbuf[i] = gsm[addr32(cbp, 1, j & 15, (j >> 4) & 15)];
        }
    else
        for (uint32_t i = 0; i < 16; i++) clutbuf[csa * 16 + i] = gsm[addr32(cbp, 1, i & 7, (i >> 3) & 1)];
}

uint32_t gs_feed_origin;                               /* DIAG: 1 while rt_vu1_xgkick feeds */
static uint32_t gs_feed_bytes;
static struct { int active; uint32_t flg, nloop, nreg, l, r; uint64_t regs; } gt;
static const uint8_t *gif_src, *rgba_src;              /* DIAG: the qword being parsed / that set RGBAQ */
uint32_t gs_finishes;                                   /* DIAG: FINISH register writes */
static void gs_write(uint32_t r, uint64_t v)
{
    switch (r) {
    case 0x00: prim = v; vn = 0; strip_n = 0; prims_drawn[7] += 0; break;
    case 0x01: rgba = (uint32_t)v; q_cur = f32((uint32_t)(v >> 32)); rgba_src = gif_src; break;
    case 0x60: hle_gs_csr |= 1u; break;                     /* SIGNAL -> CSR.SIGNAL */
    case 0x61: hle_gs_csr |= 2u; gs_finishes++; break;      /* FINISH -> CSR.FINISH (the game polls it: 0x262c40) */
    case 0x02: s_cur = f32((uint32_t)v); t_cur = f32((uint32_t)(v >> 32)); break;
    case 0x03: u_cur = v & 0x3FFF; v_cur = (v >> 16) & 0x3FFF; break;
    case 0x04: add_vertex(v & 0xFFFF, (v >> 16) & 0xFFFF, (v >> 32) & 0xFFFFFF, 1); break;   /* XYZF2 */
    case 0x05: add_vertex(v & 0xFFFF, (v >> 16) & 0xFFFF, (uint32_t)(v >> 32), 1); break;    /* XYZ2 */
    case 0x0C: add_vertex(v & 0xFFFF, (v >> 16) & 0xFFFF, (v >> 32) & 0xFFFFFF, 0); break;   /* XYZF3 */
    case 0x0D: add_vertex(v & 0xFFFF, (v >> 16) & 0xFFFF, (uint32_t)(v >> 32), 0); break;    /* XYZ3 */
    case 0x06: case 0x07: ctx[r - 6].tex0 = v; psm_tex[(v >> 20) & 63]++; clut_load(v);
        if ((v == 0x4007ac061d30b880ull || v == 0x4007ac861d30b900ull)) {   /* DIAG: where the near-floor layer comes from */
            static uint32_t nl;
            extern uint8_t *hle_ram;
            if (nl++ < 4) {
                long ga = gif_src && gif_src >= hle_ram && gif_src < hle_ram + 32u * 1024 * 1024 ? (long)(gif_src - hle_ram) : -1;
                LOG("LAYERSRC: frame %u TEX0_%u from %s %08lx, feed %u bytes\n", frames_shown, r - 6,
                    ga >= 0 ? "RAM" : gs_feed_origin == 1 ? "XGKICK" : "SPR/DIRECT", ga, gs_feed_bytes);
            }
        }
        if (0 && ft_frame == 0xFFFFFFFFu && frames_shown >= 2400 && (v & 0x3FFF) == 9984 && ((v >> 20) & 63) == 0x13) {
            ft_frame = frames_shown + 1; LOG("FT: tracing frame %u\n", ft_frame); }
        if (ft_on()) { ft_lines++; LOG("FT: TEX0_%u %016llx tbp %u tbw %u psm %02x cbp %u cpsm %u csm %u csa %u cld %u\n", r - 6,
            (unsigned long long)v, (unsigned)(v & 0x3FFF), (unsigned)((v >> 14) & 63), (unsigned)((v >> 20) & 63),
            (unsigned)((v >> 37) & 0x3FFF), (unsigned)((v >> 51) & 15), (unsigned)((v >> 55) & 1), (unsigned)((v >> 56) & 31),
            (unsigned)((v >> 61) & 7)); }
        break;
    case 0x08: case 0x09: ctx[r - 8].clamp = v; break;
    case 0x14: case 0x15: ctx[r - 0x14].tex1 = v; break;
    case 0x16: case 0x17: {                                 /* TEX2: the CLUT part of TEX0 */
        uint64_t m = 0xFFFFFFE003F00000ull;                 /* PSM, CBP, CPSM, CSM, CSA, CLD */
        ctx[r - 0x16].tex0 = (ctx[r - 0x16].tex0 & ~m) | (v & m);
        clut_load(ctx[r - 0x16].tex0);
        break;
    }
    case 0x18: case 0x19: ctx[r - 0x18].xyoffset = v; break;
    case 0x1A: prmodecont = v & 1; break;
    case 0x3B: texa = v; break;
    case 0x40: case 0x41: ctx[r - 0x40].scissor = v; break;
    case 0x42: case 0x43: ctx[r - 0x42].alpha = v; break;
    case 0x45: dthe = v; break;
    case 0x46: colclamp = v; break;
    case 0x47: case 0x48: ctx[r - 0x47].test = v; break;
    case 0x49: pabe = v; break;
    case 0x4A: case 0x4B: fba[r - 0x4A] = v; break;
    case 0x4C: case 0x4D: ctx[r - 0x4C].frame = v; psm_frame[(v >> 24) & 63]++;
        {                                                  /* DIAG: an impossible FRAME = garbage in the GIF stream */
            static uint32_t junk;
            uint32_t fpsm = (uint32_t)(v >> 24) & 63, fbw = (uint32_t)(v >> 16) & 63;
            int ok = (fpsm == 0 || fpsm == 1 || fpsm == 2 || fpsm == 0x0A || fpsm == 0x30 || fpsm == 0x31 ||
                      fpsm == 0x32 || fpsm == 0x3A) && fbw && fbw <= 16 && !(v & 0xC0C0FE00u);
            if (!ok && junk < 6) {
                extern uint8_t *hle_ram;
                long ga = gif_src && gif_src >= hle_ram && gif_src < hle_ram + 32u * 1024 * 1024 ?
                          (long)(gif_src - hle_ram) : -1;
                junk++;
                LOG("GSJUNK: frame %u FRAME_%u %016llx from %s %08lx; tag flg %u nloop %u nreg %u regs %016llx "
                    "l %u r %u; feed %u bytes\n", frames_shown, r - 0x4C, (unsigned long long)v,
                    ga >= 0 ? "RAM" : gs_feed_origin == 1 ? "XGKICK" : "SPR/DIRECT", ga, gt.flg, gt.nloop,
                    gt.nreg, (unsigned long long)gt.regs, gt.l, gt.r, gs_feed_bytes);
            }
        }
        break;
    case 0x4E: case 0x4F: ctx[r - 0x4E].zbuf = v; break;
    case 0x50: bitbltbuf = v; break;
    case 0x51: trxpos = v; break;
    case 0x52: trxreg = v; break;
    case 0x53: start_transfer(v & 3); break;
    default: break;
    }
}

/* PACKED register descriptor d with qword (a, b) */
static void gs_packed(uint32_t d, uint64_t a, uint64_t b)
{
    switch (d) {
    case 0x00: gs_write(0x00, a & 0x7FF); break;
    case 0x01: rgba = (uint32_t)(a & 0xFF) | (uint32_t)((a >> 32) & 0xFF) << 8 | (uint32_t)(b & 0xFF) << 16 |
                      (uint32_t)((b >> 32) & 0xFF) << 24; rgba_src = gif_src; break;
    case 0x02: s_cur = f32((uint32_t)a); t_cur = f32((uint32_t)(a >> 32)); q_cur = f32((uint32_t)b); break;
    case 0x03: u_cur = a & 0x3FFF; v_cur = (a >> 32) & 0x3FFF; break;
    case 0x04: add_vertex(a & 0xFFFF, (a >> 32) & 0xFFFF, (b >> 4) & 0xFFFFFF, !((b >> 47) & 1)); break;
    case 0x05: add_vertex(a & 0xFFFF, (a >> 32) & 0xFFFF, (uint32_t)b, !((b >> 47) & 1)); break;
    case 0x0A: break;                                       /* FOG */
    case 0x0E: gs_write(b & 0xFF, a); break;                /* A+D */
    case 0x0F: break;                                       /* NOP */
    default: gs_write(d, a); break;                         /* TEX0_1 ... XYZ3: the register of that address */
    }
}

/* ------------------------------------------------------------------ rasteriser */
static inline uint32_t clut_entry(const GsCtx *k, uint32_t idx)
{
    uint32_t psm = (uint32_t)(k->tex0 >> 20) & 63, csa = (uint32_t)(k->tex0 >> 56) & 15;
    if (psm == 0x14 || psm == 0x24 || psm == 0x2C) return clutbuf[(csa * 16 + (idx & 15)) & 255];
    return clutbuf[idx & 255];
}

static uint32_t tex_fetch(const GsCtx *k, int32_t u, int32_t v)
{
    uint64_t t = k->tex0;
    uint32_t tbp = t & 0x3FFF, tbw = (t >> 14) & 63, psm = (t >> 20) & 63;
    int32_t tw = 1 << ((t >> 26) & 15), th = 1 << ((t >> 30) & 15);
    uint32_t wms = k->clamp & 3, wmt = (k->clamp >> 2) & 3;
    {
        uint64_t c = k->clamp;
        int32_t minu = (int32_t)((c >> 4) & 0x3FF), maxu = (int32_t)((c >> 14) & 0x3FF);
        int32_t minv = (int32_t)((c >> 24) & 0x3FF), maxv = (int32_t)((c >> 34) & 0x3FF);
        if (wms == 1) u = u < 0 ? 0 : u >= tw ? tw - 1 : u;
        else if (wms == 2) u = u < minu ? minu : u > maxu ? maxu : u;          /* REGION_CLAMP */
        else if (wms == 3) u = (u & minu) | maxu;                               /* REGION_REPEAT */
        else u &= tw - 1;
        if (wmt == 1) v = v < 0 ? 0 : v >= th ? th - 1 : v;
        else if (wmt == 2) v = v < minv ? minv : v > maxv ? maxv : v;
        else if (wmt == 3) v = (v & minv) | maxv;
        else v &= th - 1;
    }
    switch (psm) {
    case 0x00: return gsm[addr32(tbp, tbw, u, v)];
    case 0x01: {
        uint32_t c = gsm[addr32(tbp, tbw, u, v)] & 0xFFFFFF;
        uint32_t ta0 = texa & 0xFF, aem = (texa >> 15) & 1;
        return c | (aem && !c ? 0 : (ta0 ? ta0 : 0x80)) << 24;
    }
    case 0x13: return clut_entry(k, rd_t8(addr8(tbp, tbw, u, v)));
    case 0x14: return clut_entry(k, rd_t4(addr4(tbp, tbw, u, v)));
    case 0x1B: return clut_entry(k, gsm[addr32(tbp, tbw, u, v)] >> 24);
    case 0x24: return clut_entry(k, (gsm[addr32(tbp, tbw, u, v)] >> 24) & 15);
    case 0x2C: return clut_entry(k, gsm[addr32(tbp, tbw, u, v)] >> 28);
    default: return 0x80FF00FFu;                            /* unsupported format: magenta */
    }
}

static inline uint32_t clamp8(int32_t x) { return x < 0 ? 0 : x > 255 ? 255 : (uint32_t)x; }

/* shade, test, blend and write one fragment; c = RGBA of the vertex colour, tc = texel (when textured) */
static void fragment(const GsCtx *k, int x, int y, uint32_t c, int textured, uint32_t tc, uint32_t z)
{
    uint64_t sc = k->scissor;
    if (x < (int)(sc & 0x7FF) || x > (int)((sc >> 16) & 0x7FF) || y < (int)((sc >> 32) & 0x7FF) ||
        y > (int)((sc >> 48) & 0x7FF)) return;
    int32_t r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF, a = c >> 24;
    if (textured) {
        uint32_t tfx = (k->tex0 >> 35) & 3, tcc = (k->tex0 >> 34) & 1;
        int32_t tr = tc & 0xFF, tg = (tc >> 8) & 0xFF, tb = (tc >> 16) & 0xFF, ta = tc >> 24;
        if (tfx == 0) { r = r * tr >> 7; g = g * tg >> 7; b = b * tb >> 7; if (tcc) a = a * ta >> 7; }
        else if (tfx == 1) { r = tr; g = tg; b = tb; if (tcc) a = ta; }
        else { r = (r * tr >> 7) + a; g = (g * tg >> 7) + a; b = (b * tb >> 7) + a; if (tcc) a = tfx == 2 ? a + ta : ta; }
        r = clamp8(r); g = clamp8(g); b = clamp8(b); a = clamp8(a);
    }
    uint64_t te = k->test;
    if (te & 1) {                                           /* alpha test */
        uint32_t aref = (te >> 4) & 0xFF, pass;
        switch ((te >> 1) & 7) {
        case 0: pass = 0; break;              case 1: pass = 1; break;
        case 2: pass = (uint32_t)a < aref; break;  case 3: pass = (uint32_t)a <= aref; break;
        case 4: pass = (uint32_t)a == aref; break; case 5: pass = (uint32_t)a >= aref; break;
        case 6: pass = (uint32_t)a > aref; break;  default: pass = (uint32_t)a != aref; break;
        }
        if (!pass && ((te >> 12) & 3) != 1 && ((te >> 12) & 3) != 3) return;   /* KEEP / ZB_ONLY: no colour write */
        if (!pass) te &= ~(1ull << 16) | 0;           /* FB_ONLY / RGB_ONLY: colour only, no Z write below */
        if (!pass) z = 0xFFFFFFFFu;                    /* marker: test Z but do not write it */
    }
    if ((te >> 16) & 1) {                                   /* ZTE: ZTST against the Z buffer in GS memory */
        uint32_t ztst = (uint32_t)(te >> 17) & 3;
        uint64_t zb = k->zbuf;
        uint32_t zpsm = (uint32_t)(zb >> 24) & 15, zbw = (uint32_t)(k->frame >> 16) & 63;
        if (ztst == 0) return;                                 /* NEVER */
        if (zpsm <= 1) {                                       /* Z32 / Z24 (the CT32 layout) */
            uint32_t *zp = &gsm[addr32((uint32_t)(zb & 0x1FF) * 32, zbw, (uint32_t)x, (uint32_t)y)];
            uint32_t zm = zpsm == 1 ? 0x00FFFFFFu : 0xFFFFFFFFu, zs = z & zm, zd = *zp & zm;
            int nowrite = z == 0xFFFFFFFFu;
            if (nowrite) zs = 0;
            if (!nowrite && ((ztst == 2 && zs < zd) || (ztst == 3 && zs <= zd))) return;
            if (!nowrite && !((zb >> 32) & 1)) *zp = (*zp & ~zm) | zs;
        } else if (zpsm == 2 || zpsm == 10) {                 /* Z16 / Z16S */
            uint16_t *zp = &((uint16_t *)gsm)[addr16((uint32_t)(zb & 0x1FF) * 32, zbw, (uint32_t)x, (uint32_t)y,
                                                      zpsm == 2 ? 2 : 3)];
            uint32_t zs = z & 0xFFFFu, zd = *zp;
            int nowrite = z == 0xFFFFFFFFu;
            if (!nowrite && ((ztst == 2 && zs < zd) || (ztst == 3 && zs <= zd))) return;
            if (!nowrite && !((zb >> 32) & 1)) *zp = (uint16_t)zs;
        }
    }
    uint64_t fr = k->frame;
    uint32_t fbp = (fr & 0x1FF) * 32, fbw = (fr >> 16) & 63, fpsm = (fr >> 24) & 63, fbmsk = (uint32_t)(fr >> 32);
    if (fpsm != 0 && fpsm != 1) return;
    uint32_t *d = &gsm[addr32(fbp, fbw, x, y)];
    if ((prim >> 6) & 1) {                                  /* ABE: (A - B) * C >> 7 + D */
        uint64_t al = k->alpha;
        int32_t dr = *d & 0xFF, dg = (*d >> 8) & 0xFF, db = (*d >> 16) & 0xFF, da = fpsm == 1 ? 0x80 : *d >> 24;
        int32_t sel[3][3] = {{r, g, b}, {dr, dg, db}, {0, 0, 0}};
        uint32_t A = al & 3, B = (al >> 2) & 3, C = (al >> 4) & 3, D = (al >> 6) & 3;
        int32_t cf = C == 0 ? a : C == 1 ? da : (int32_t)((al >> 32) & 0xFF);
        if (A > 2) A = 2; if (B > 2) B = 2; if (D > 2) D = 2;
        r = clamp8(((sel[A][0] - sel[B][0]) * cf >> 7) + sel[D][0]);
        g = clamp8(((sel[A][1] - sel[B][1]) * cf >> 7) + sel[D][1]);
        b = clamp8(((sel[A][2] - sel[B][2]) * cf >> 7) + sel[D][2]);
    }
    uint32_t out = (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16 | (uint32_t)a << 24;
    if (fpsm == 1) fbmsk |= 0xFF000000u;
    *d = (*d & fbmsk) | (out & ~fbmsk);
    pixels_drawn++;
}

static inline int textured(void) { return (prim >> 4) & 1; }
static inline const GsCtx *cur_ctx(void) { return &ctx[(prim >> 9) & 1]; }

static void texel_of(const GsCtx *k, const Vtx *v, float s, float t, float q, float u, float vv, int32_t *tu, int32_t *tv)
{
    (void)v;
    if ((prim >> 8) & 1) { *tu = (int32_t)u >> 4; *tv = (int32_t)vv >> 4; }   /* FST: UV in 1/16 texel */
    else {
        float tw = (float)(1 << ((k->tex0 >> 26) & 15)), th = (float)(1 << ((k->tex0 >> 30) & 15));
        if (q == 0.0f) q = 1.0f;
        *tu = (int32_t)(s / q * tw); *tv = (int32_t)(t / q * th);
    }
}

/* fast path: an untextured sprite into a CT32/CT24 frame (screen clears and fades). Scissor applied once, integer
 * blending, no per-pixel tests. Returns 0 when the case needs the general path (alpha test on). */
static uint32_t fast_fills, fast_pixels;
static int fill_sprite(const GsCtx *k, int px0, int py0, int px1, int py1, uint32_t c)
{
    if (k->test & 1) return 0;
    if (((k->test >> 16) & 1) && !((k->zbuf >> 32) & 1)) return 0;   /* it writes Z: the general path */
    uint64_t fr = k->frame, sc = k->scissor;
    uint32_t fbp = (fr & 0x1FF) * 32, fbw = (fr >> 16) & 63, fpsm = (fr >> 24) & 63, fbmsk = (uint32_t)(fr >> 32);
    if (fpsm != 0 && fpsm != 1) return 0;
    if (fpsm == 1) fbmsk |= 0xFF000000u;
    int sx0 = sc & 0x7FF, sx1 = ((sc >> 16) & 0x7FF) + 1, sy0 = (sc >> 32) & 0x7FF, sy1 = ((sc >> 48) & 0x7FF) + 1;
    if (px0 < sx0) px0 = sx0; if (px1 > sx1) px1 = sx1; if (py0 < sy0) py0 = sy0; if (py1 > sy1) py1 = sy1;
    if (px0 < 0) px0 = 0; if (py0 < 0) py0 = 0;
    if (px0 >= px1 || py0 >= py1) return 1;
    int32_t r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF, a = c >> 24;
    int abe = (prim >> 6) & 1;
    uint64_t al = k->alpha;
    uint32_t A = al & 3, B = (al >> 2) & 3, C = (al >> 4) & 3, D = (al >> 6) & 3;
    if (A > 2) A = 2; if (B > 2) B = 2; if (D > 2) D = 2;
    int32_t fix = (int32_t)((al >> 32) & 0xFF);
    uint32_t solid = (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16 | (uint32_t)a << 24;
    fast_fills++;
    for (int y = py0; y < py1; y++)
        for (int x = px0; x < px1; x++) {
            uint32_t *d = &gsm[addr32(fbp, fbw, x, y)];
            uint32_t out = solid;
            if (abe) {
                int32_t dv = *d, dr = dv & 0xFF, dg = (dv >> 8) & 0xFF, db = (dv >> 16) & 0xFF;
                int32_t da = fpsm == 1 ? 0x80 : (int32_t)((uint32_t)dv >> 24);
                int32_t sr[3] = {r, dr, 0}, sg[3] = {g, dg, 0}, sb[3] = {b, db, 0};
                int32_t cf = C == 0 ? a : C == 1 ? da : fix;
                out = clamp8(((sr[A] - sr[B]) * cf >> 7) + sr[D]) | clamp8(((sg[A] - sg[B]) * cf >> 7) + sg[D]) << 8 |
                      clamp8(((sb[A] - sb[B]) * cf >> 7) + sb[D]) << 16 | (uint32_t)a << 24;
            }
            *d = (*d & fbmsk) | (out & ~fbmsk);
        }
    fast_pixels += (uint32_t)((px1 - px0) * (py1 - py0));
    pixels_drawn += (uint32_t)((px1 - px0) * (py1 - py0));
    return 1;
}

/* the PSP's GE draws the primitives (hle_gs_ge.h); the software rasteriser below stays as the fallback */
#define GS_USE_GE 1
#if defined(HLE_PSP) && GS_USE_GE
#include "hle_gs_ge.h"
#define GE_TRY(call) do { if (call) return; } while (0)
#else
#define GE_TRY(call) do { } while (0)
#endif

/* the software rasterizer draws what the GE refused; garbage geometry (a VU1 program fed wrong data) must not hang
   the game, so it gets a pixel budget a frame */
#define SW_PIXEL_BUDGET (512u * 448u)
static int sw_budget(int w, int h)
{
    static uint32_t frame = 0xFFFFFFFFu, used, skipped;
    if (frame != frames_shown) { frame = frames_shown; used = 0; }
    uint32_t a = (uint32_t)w * (uint32_t)h;
    if (used + a > SW_PIXEL_BUDGET) {
        if (skipped++ < 4) LOG("GS: software primitive of %dx%d skipped (pixel budget of frame %u spent)\n", w, h, frame);
        return 0;
    }
    used += a;
    return 1;
}

static void draw_sprite(const Vtx *a, const Vtx *b)
{
    GE_TRY(ge_sprite(a, b));
    const GsCtx *k = cur_ctx();
    int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
    int32_t x0 = a->x - ox, y0 = a->y - oy, x1 = b->x - ox, y1 = b->y - oy;
    const Vtx *va = a, *vb = b;
    if (x0 > x1) { int32_t t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int32_t t = y0; y0 = y1; y1 = t; }
    int px0 = (x0 + 15) >> 4, px1 = (x1 + 15) >> 4, py0 = (y0 + 15) >> 4, py1 = (y1 + 15) >> 4;
    if (px1 - px0 > 2048 || py1 - py0 > 2048) return;
    int tex = textured();
    if (!tex && fill_sprite(k, px0, py0, px1, py1, b->c)) return;
    {                                                   /* the loop only over the scissor (fx / fy follow x / y) */
        uint64_t sc = k->scissor;
        int sx0 = (int)(sc & 0x7FF), sx1 = (int)((sc >> 16) & 0x7FF) + 1;
        int sy0 = (int)((sc >> 32) & 0x7FF), sy1 = (int)((sc >> 48) & 0x7FF) + 1;
        if (px0 < sx0) px0 = sx0;
        if (px1 > sx1) px1 = sx1;
        if (py0 < sy0) py0 = sy0;
        if (py1 > sy1) py1 = sy1;
    }
    if (px0 >= px1 || py0 >= py1 || !sw_budget(px1 - px0, py1 - py0)) return;
    float du = 0, dv = 0, ds = 0, dt = 0;
    int32_t w16 = (b->x - a->x) ? (b->x - a->x) : 1, h16 = (b->y - a->y) ? (b->y - a->y) : 1;
    if (tex) {
        du = (float)(vb->u - va->u) / w16; dv = (float)(vb->v - va->v) / h16;
        ds = (vb->s - va->s) / w16; dt = (vb->t - va->t) / h16;
    }
    {                                                    /* fast path (see the header of this block) */
        uint64_t te = k->test, al = k->alpha, zb = k->zbuf, fr = k->frame;
        uint32_t A = al & 3, B = (al >> 2) & 3, D = (al >> 6) & 3, fpsm = (uint32_t)(fr >> 24) & 63;
        uint32_t zte = (uint32_t)(te >> 16) & 1, ztst = (uint32_t)(te >> 17) & 3, zpsm = (uint32_t)(zb >> 24) & 15;
        int blend_ok = !((prim >> 6) & 1) || (A == B && D == 0);
        int atest_ok = !(te & 1) || ((te >> 1) & 7) == 1;
        int z_ok = !zte || (ztst == 1 && (zpsm <= 1 || zpsm == 2 || zpsm == 10));
        int tex_ok = !tex || ((prim >> 8) & 1);
        if ((fpsm == 0 || fpsm == 1) && blend_ok && atest_ok && z_ok && tex_ok) {
            uint32_t fbp = (uint32_t)(fr & 0x1FF) * 32, fbw = (uint32_t)(fr >> 16) & 63, fbmsk = (uint32_t)(fr >> 32);
            if (fpsm == 1) fbmsk |= 0xFF000000u;
            uint32_t zbp = (uint32_t)(zb & 0x1FF) * 32, zwrite = zte && !((zb >> 32) & 1);
            uint32_t zm = zpsm == 1 ? 0x00FFFFFFu : 0xFFFFFFFFu, zv = vb->z;
            uint32_t tfx = (uint32_t)(k->tex0 >> 35) & 3, tcc = (uint32_t)(k->tex0 >> 34) & 1;
            uint32_t vc = b->c;
            int32_t vr = vc & 0xFF, vg = (vc >> 8) & 0xFF, vbb = (vc >> 16) & 0xFF, va_ = vc >> 24;
            for (int y = py0; y < py1; y++) {
                float fy = (float)((y << 4) + 8 - (va->y - oy));
                int32_t tv = tex ? (int32_t)(va->v + dv * fy) >> 4 : 0;
                for (int x = px0; x < px1; x++) {
                    int32_t r = vr, g = vg, bl = vbb, a = va_;
                    if (tex) {
                        float fx = (float)((x << 4) + 8 - (va->x - ox));
                        uint32_t tc = tex_fetch(k, (int32_t)(va->u + du * fx) >> 4, tv);
                        int32_t tr = tc & 0xFF, tg = (tc >> 8) & 0xFF, tb = (tc >> 16) & 0xFF, ta = tc >> 24;
                        if (tfx == 0) { r = r * tr >> 7; g = g * tg >> 7; bl = bl * tb >> 7; if (tcc) a = a * ta >> 7; }
                        else if (tfx == 1) { r = tr; g = tg; bl = tb; if (tcc) a = ta; }
                        else { r = (r * tr >> 7) + a; g = (g * tg >> 7) + a; bl = (bl * tb >> 7) + a;
                               if (tcc) a = tfx == 2 ? a + ta : ta; }
                        r = clamp8(r); g = clamp8(g); bl = clamp8(bl); a = clamp8(a);
                    }
                    if (zwrite) {
                        if (zpsm <= 1) { uint32_t *zp = &gsm[addr32(zbp, fbw, (uint32_t)x, (uint32_t)y)]; *zp = (*zp & ~zm) | (zv & zm); }
                        else ((uint16_t *)gsm)[addr16(zbp, fbw, (uint32_t)x, (uint32_t)y, zpsm == 2 ? 2 : 3)] = (uint16_t)zv;
                    }
                    uint32_t out = (uint32_t)r | (uint32_t)g << 8 | (uint32_t)bl << 16 | (uint32_t)a << 24;
                    uint32_t *d = &gsm[addr32(fbp, fbw, (uint32_t)x, (uint32_t)y)];
                    *d = (*d & fbmsk) | (out & ~fbmsk);
                    pixels_drawn++;
                }
            }
            return;
        }
    }
    for (int y = py0; y < py1; y++) {
        float fy = (float)((y << 4) + 8 - (va->y - oy));
        for (int x = px0; x < px1; x++) {
            uint32_t tc = 0;
            if (tex) {
                float fx = (float)((x << 4) + 8 - (va->x - ox));
                int32_t tu, tv;
                texel_of(k, va, va->s + ds * fx, va->t + dt * fy, vb->q, va->u + du * fx, va->v + dv * fy, &tu, &tv);
                tc = tex_fetch(k, tu, tv);
            }
            fragment(k, x, y, b->c, tex, tc, vb->z);
        }
    }
}

static uint32_t us_getry, us_raster, n_rastertri, px_raster0;
static void draw_triangle(const Vtx *v0, const Vtx *v1, const Vtx *v2)
{
    {
        uint32_t t_g = GS_NOW();
        int took = 0;
#if defined(HLE_PSP) && GS_USE_GE
        took = ge_triangle(v0, v1, v2);
#endif
        us_getry += GS_NOW() - t_g;
        if (took) return;
    }
    uint32_t t_r = GS_NOW(), px0 = pixels_drawn;
    n_rastertri++;
    draw_triangle_sw(v0, v1, v2);
    us_raster += GS_NOW() - t_r;
    px_raster0 += pixels_drawn - px0;
}
static void draw_triangle_sw(const Vtx *v0, const Vtx *v1, const Vtx *v2)
{
    const GsCtx *k = cur_ctx();
    int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
    float x0 = (v0->x - ox) / 16.0f, y0 = (v0->y - oy) / 16.0f, x1 = (v1->x - ox) / 16.0f, y1 = (v1->y - oy) / 16.0f;
    float x2 = (v2->x - ox) / 16.0f, y2 = (v2->y - oy) / 16.0f;
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (area == 0.0f) return;
    int minx = (int)(x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2));
    int maxx = (int)(x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2)) + 1;
    int miny = (int)(y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2));
    int maxy = (int)(y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2)) + 1;
    {                                       /* the box clipped to the scissor first: a triangle the GE refused (VU1
                                               geometry) may span the whole 2048 x 2048 space - seconds a triangle */
        uint64_t sc = k->scissor;
        int sx0 = (int)(sc & 0x7FF), sx1 = (int)((sc >> 16) & 0x7FF) + 1;
        int sy0 = (int)((sc >> 32) & 0x7FF), sy1 = (int)((sc >> 48) & 0x7FF) + 1;
        if (minx < sx0) minx = sx0;
        if (maxx > sx1) maxx = sx1;
        if (miny < sy0) miny = sy0;
        if (maxy > sy1) maxy = sy1;
    }
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (minx >= maxx || miny >= maxy || maxx - minx > 2048 || maxy - miny > 2048) return;
    if (!sw_budget(maxx - minx, maxy - miny)) return;
    {
        static uint32_t sw_tris;                        /* DIAG: why the GE did not draw it */
        if (sw_tris++ < 8)
            LOG("GS: triangle drawn in software (%dx%d box): FRAME %016llx, TEX0 %016llx, PRIM %03x\n", maxx - minx,
                maxy - miny, (unsigned long long)k->frame, (unsigned long long)k->tex0, (unsigned)(prim & 0x7FF));
    }
    int tex = textured(), gouraud = (prim >> 3) & 1;
    if (!tex) {                                          /* fast path (see tri_fast_ok): identical results */
        uint64_t te = k->test, al = k->alpha, zb = k->zbuf, fr = k->frame;
        uint32_t fpsm = (uint32_t)(fr >> 24) & 63, zpsm = (uint32_t)(zb >> 24) & 15, zte = (uint32_t)(te >> 16) & 1;
        uint32_t A = al & 3, B = (al >> 2) & 3, D = (al >> 6) & 3;
        int blend_ok = !((prim >> 6) & 1) || (A == B && D == 0);
        int atest_ok = !(te & 1) || ((te >> 12) & 3) == 0;
        int z_ok = !zte || zpsm == 2 || zpsm == 10;
        if ((fpsm == 0 || fpsm == 1) && blend_ok && atest_ok && z_ok) {
            uint32_t fbp = (uint32_t)(fr & 0x1FF) * 32, fbw = (uint32_t)(fr >> 16) & 63, fbmsk = (uint32_t)(fr >> 32);
            if (fpsm == 1) fbmsk |= 0xFF000000u;
            uint32_t ztst = (uint32_t)(te >> 17) & 3, zbp = (uint32_t)(zb & 0x1FF) * 32, zmsk = (uint32_t)(zb >> 32) & 1;
            int zkind = zpsm == 2 ? 2 : 3, ate = (int)(te & 1), atst = (int)((te >> 1) & 7);
            uint32_t aref = (uint32_t)(te >> 4) & 0xFF;
            if (zte && ztst == 0) return;                     /* ZTST NEVER */
            float inv = 1.0f / area;
            float a0 = (x1 * y2 - x2 * y1) * inv, bx0 = (y1 - y2) * inv, by0 = (x2 - x1) * inv;
            float a1 = (x2 * y0 - x0 * y2) * inv, bx1 = (y2 - y0) * inv, by1 = (x0 - x2) * inv;
            float c0[4], c1[4], c2[4];
            for (int ch = 0; ch < 4; ch++) {
                c0[ch] = (float)((v0->c >> (8 * ch)) & 0xFF); c1[ch] = (float)((v1->c >> (8 * ch)) & 0xFF);
                c2[ch] = (float)((v2->c >> (8 * ch)) & 0xFF);
            }
            float z0 = (float)v0->z, z1 = (float)v1->z, z2 = (float)v2->z;
            uint16_t *z16 = (uint16_t *)gsm;
            float a2 = 1.0f - a0 - a1, bx2 = -bx0 - bx1, by2 = -by0 - by1;
            for (int y = miny; y < maxy; y++) {
                float py = y + 0.5f;
                /* the span of this row inside the three edges (w_i(px) = a_i + bx_i px + by_i py >= 0), widened by a
                   pixel: thin strips covered a fraction of their box; the per-pixel test below stays exact */
                float lo = (float)minx, hi = (float)maxx;
                {
                    const float av[3] = {a0, a1, a2}, bv[3] = {bx0, bx1, bx2}, cv[3] = {by0, by1, by2};
                    for (int e = 0; e < 3; e++) {
                        float base = av[e] + cv[e] * py, bxe = bv[e];
                        if (bxe > 1e-12f) { float t = -base / bxe - 0.5f - 1.0f; if (t > lo) lo = t; }
                        else if (bxe < -1e-12f) { float t = -base / bxe - 0.5f + 2.0f; if (t < hi) hi = t; }
                        else if (base < -1e-6f) { lo = hi; break; }
                    }
                }
                int xs = lo <= (float)minx ? minx : (int)lo, xe = hi >= (float)maxx ? maxx : (int)hi;
                if (xs < minx) xs = minx;
                if (xe > maxx) xe = maxx;
                if (xs >= xe) continue;
                float px = xs + 0.5f;
                float w0 = a0 + bx0 * px + by0 * py, w1 = a1 + bx1 * px + by1 * py;
                for (int x = xs; x < xe; x++, w0 += bx0, w1 += bx1) {
                    float w2 = 1.0f - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    uint32_t c = v2->c;
                    if (gouraud) {
                        c = 0;
                        for (int ch = 0; ch < 4; ch++)
                            c |= clamp8((int32_t)(c0[ch] * w0 + c1[ch] * w1 + c2[ch] * w2)) << (8 * ch);
                    }
                    if (ate) {                                /* AFAIL KEEP: a failing pixel writes nothing */
                        uint32_t a = c >> 24, pass;
                        switch (atst) {
                        case 0: pass = 0; break;              case 1: pass = 1; break;
                        case 2: pass = a < aref; break;       case 3: pass = a <= aref; break;
                        case 4: pass = a == aref; break;      case 5: pass = a >= aref; break;
                        case 6: pass = a > aref; break;       default: pass = a != aref; break;
                        }
                        if (!pass) continue;
                    }
                    if (zte) {
                        uint32_t zs = (uint32_t)(z0 * w0 + z1 * w1 + z2 * w2) & 0xFFFFu;
                        uint16_t *zp = &z16[addr16(zbp, fbw, (uint32_t)x, (uint32_t)y, zkind)];
                        if ((ztst == 2 && zs < *zp) || (ztst == 3 && zs <= *zp)) continue;
                        if (!zmsk) *zp = (uint16_t)zs;
                    }
                    uint32_t *d = &gsm[addr32(fbp, fbw, (uint32_t)x, (uint32_t)y)];
                    *d = (*d & fbmsk) | (c & ~fbmsk);
                    pixels_drawn++;
                }
            }
            return;
        }
    }
    for (int y = miny; y < maxy; y++)
        for (int x = minx; x < maxx; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area;
            float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            uint32_t c = v2->c;
            if (gouraud) {
                c = 0;
                for (int s = 0; s < 32; s += 8)
                    c |= clamp8((int32_t)(((v0->c >> s) & 0xFF) * w0 + ((v1->c >> s) & 0xFF) * w1 +
                                          ((v2->c >> s) & 0xFF) * w2)) << s;
            }
            uint32_t tc = 0;
            if (tex) {
                int32_t tu, tv;
                texel_of(k, v0, v0->s * w0 + v1->s * w1 + v2->s * w2, v0->t * w0 + v1->t * w1 + v2->t * w2,
                         v0->q * w0 + v1->q * w1 + v2->q * w2, v0->u * w0 + v1->u * w1 + v2->u * w2,
                         v0->v * w0 + v1->v * w1 + v2->v * w2, &tu, &tv);
                tc = tex_fetch(k, tu, tv);
            }
            fragment(k, x, y, c, tex, tc, (uint32_t)((float)v0->z * w0 + (float)v1->z * w1 + (float)v2->z * w2));
        }
}

static uint32_t dt_bp[8], dt_n[8], dt_other, d0_logged;  /* DIAG: draws per FRAME bp since the last activity line */
static uint64_t tx_key[16];
static uint32_t tx_n[16];
static struct { uint32_t n[8], tex, x0, y0, x1, y1, fpsm, fbw, logged; } rt_st[2];   /* DIAG: 14848, 13824 */
static void draw_target_count(uint32_t p)
{
    {
        const GsCtx *kk = cur_ctx();
        uint32_t fbp = (uint32_t)(kk->frame & 0x1FF) * 32;
        int r = fbp == 14848 ? 0 : fbp == 13824 ? 1 : -1;
        int need = p == 6 ? 2 : (p >= 3 && p <= 5) ? 3 : 1;
        if (r >= 0 && vn >= need) {
            int32_t ox = kk->xyoffset & 0xFFFF, oy = (kk->xyoffset >> 32) & 0xFFFF;
            rt_st[r].n[p & 7]++;
            if ((prim >> 4) & 1) rt_st[r].tex++;
            rt_st[r].fpsm = (uint32_t)(kk->frame >> 24) & 63;
            rt_st[r].fbw = (uint32_t)(kk->frame >> 16) & 63;
            for (int j = 0; j < need; j++) {
                int32_t x = (vq[j].x - ox) >> 4, y = (vq[j].y - oy) >> 4;
                if (rt_st[r].n[0] + rt_st[r].n[1] + rt_st[r].n[2] + rt_st[r].n[3] + rt_st[r].n[4] + rt_st[r].n[5] +
                    rt_st[r].n[6] == 1 && j == 0) { rt_st[r].x0 = rt_st[r].x1 = (uint32_t)x; rt_st[r].y0 = rt_st[r].y1 = (uint32_t)y; }
                if ((int32_t)rt_st[r].x0 > x) rt_st[r].x0 = (uint32_t)x;
                if ((int32_t)rt_st[r].x1 < x) rt_st[r].x1 = (uint32_t)x;
                if ((int32_t)rt_st[r].y0 > y) rt_st[r].y0 = (uint32_t)y;
                if ((int32_t)rt_st[r].y1 < y) rt_st[r].y1 = (uint32_t)y;
            }
            if (rt_st[r].logged < 4 && frames_shown > 2400) {
                rt_st[r].logged++;
                LOG("GSDIAG: into bp %u: prim %u (%d,%d) (%d,%d) TEX0 %016llx rgba %08x TEST %llx ALPHA %llx\n", fbp, p,
                    (vq[0].x - ox) >> 4, (vq[0].y - oy) >> 4, (vq[need - 1].x - ox) >> 4, (vq[need - 1].y - oy) >> 4,
                    (unsigned long long)kk->tex0, vq[need - 1].c, (unsigned long long)kk->test,
                    (unsigned long long)kk->alpha);
            }
        }
    }
    {                                                      /* DIAG: textures sampled by the 3D scene (bp 6656) */
        const GsCtx *kk = cur_ctx();
        if (((kk->frame & 0x1FF) * 32) == 6656 && ((prim >> 4) & 1)) {
            uint64_t key = kk->tex0 & 0x1FFFFFFFFFFFFFull;  /* TBP, TBW, PSM, TW, TH, TCC, TFX, CBP */
            int i;
            for (i = 0; i < 16 && tx_n[i] && tx_key[i] != key; i++) {}
            if (i < 16) { tx_key[i] = key; tx_n[i]++; }
        }
    }
    const GsCtx *k = cur_ctx();
    uint32_t bp = (uint32_t)(k->frame & 0x1FF) * 32;
    int i;
    for (i = 0; i < 8 && dt_n[i] && dt_bp[i] != bp; i++) {}
    if (i < 8) { dt_bp[i] = bp; dt_n[i]++; } else dt_other++;
    if (bp == 0 && d0_logged < 12) {
        d0_logged++;
        LOG("GSDIAG: prim %u into bp 0 (frame %u): PRIM %03x TEX0 tbp %u tbw %u psm %02x, FRAME %016llx, TEST %llx, ALPHA %llx\n",
            p, frames_shown, (unsigned)(prim & 0x7FF), (unsigned)(k->tex0 & 0x3FFF), (unsigned)((k->tex0 >> 14) & 63),
            (unsigned)((k->tex0 >> 20) & 63), (unsigned long long)k->frame, (unsigned long long)k->test,
            (unsigned long long)k->alpha);
    }
    static uint32_t g_logged, c_logged;                    /* DIAG: where the 3D scene (VU1) lands, in pixels */
    if (frames_shown > 2400 && p >= 3 && p <= 5 && vn >= 3 && g_logged < 12) {
        g_logged++;
        int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
        LOG("GSDIAG: tri (prim %u, ctx %u) into bp %u: XYOFFSET %d,%d SCISSOR %llx -> pixels (%.1f,%.1f) (%.1f,%.1f) "
            "(%.1f,%.1f), z %08x, rgba %08x, FRAME %llx ZBUF %llx TEST %llx\n", p, (unsigned)((prim >> 9) & 1), bp, ox / 16,
            oy / 16, (unsigned long long)k->scissor, (vq[0].x - ox) / 16.0, (vq[0].y - oy) / 16.0, (vq[1].x - ox) / 16.0,
            (vq[1].y - oy) / 16.0, (vq[2].x - ox) / 16.0, (vq[2].y - oy) / 16.0, vq[2].z, vq[2].c,
            (unsigned long long)k->frame, (unsigned long long)k->zbuf, (unsigned long long)k->test);
    }
    {                                                      /* DIAG: the copy colour over time, and its address */
        static uint32_t last_period = 0xFFFFFFFFu;
        extern uint8_t *hle_ram;
        if (bp == 0 && p == 6 && (k->tex0 & 0x3FFF) == 6656 && frames_shown / 300 != last_period) {
            last_period = frames_shown / 300;
            long ga = rgba_src && rgba_src >= hle_ram && rgba_src < hle_ram + 32u * 1024 * 1024 ? (long)(rgba_src - hle_ram) : -1;
            LOG("GSDIAG: copy to bp 0 at frame %u: rgba %08x (RGBAQ from guest %08lx)\n", frames_shown, vq[1].c, ga);
        }
    }
    if (frames_shown > 2400 && bp == 0 && c_logged < 6) {   /* the copy of the scene to the displayed buffer */
        c_logged++;
        int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
        LOG("GSDIAG: prim %u into bp 0: PRIM %03x TEX0 %016llx (tbp %u) pixels (%.1f,%.1f)-(%.1f,%.1f) uv (%d,%d)-(%d,%d) "
            "rgba %08x ALPHA %llx TEST %llx\n", p, (unsigned)(prim & 0x7FF), (unsigned long long)k->tex0,
            (unsigned)(k->tex0 & 0x3FFF), (vq[0].x - ox) / 16.0, (vq[0].y - oy) / 16.0, (vq[1].x - ox) / 16.0,
            (vq[1].y - oy) / 16.0, (int)vq[0].u, (int)vq[0].v, (int)vq[1].u, (int)vq[1].v, vq[1].c,
            (unsigned long long)k->alpha, (unsigned long long)k->test);
    }
}

static void draw_kick(void)
{
    uint32_t p = prim & 7;
    {                                                      /* a draw into a small buffer (the software rasteriser
                                                              writes GS memory): textures read from it are stale -
                                                              marked once per target between two texture lookups */
        const GsCtx *k = cur_ctx();
        uint32_t fbp = (uint32_t)(k->frame & 0x1FF) * 32, fbw = (uint32_t)(k->frame >> 16) & 63;
        if (fbw <= 4 && fbp != sw_mark_bp) {
            gs_mark_dirty(fbp, fbw ? fbw : 1, 0, 0, 512);
            sw_mark_bp = fbp;
        }
    }
    if (ft_on()) {
        const GsCtx *k = cur_ctx();
        uint32_t fbp = (uint32_t)(k->frame & 0x1FF) * 32, tbp = (uint32_t)(k->tex0 & 0x3FFF);
        int need = p == 6 ? 2 : (p >= 3 && p <= 5) ? 3 : p == 0 ? 1 : 2;
        int tx = (prim >> 4) & 1;
        static uint32_t n148;
        static uint32_t nfloor;
        int hit = (tx && tbp >= 13824 && tbp < 15872) || ((fbp == 14848 || fbp == 13824) && n148++ < 40) ||
                  (tx && tbp == 9984 && nfloor++ < 300);
        if (!hit && vn >= need && ft_lines < 5500) {     /* every other primitive: one line, no vertices */
            ft_lines++;
            LOG("FT: P %03x fbp %u tbp %u psm %02x CLAMP %llx c %08x\n", (unsigned)(prim & 0x7FF), fbp,
                tx ? tbp : 0, tx ? (unsigned)((k->tex0 >> 20) & 63) : 0, (unsigned long long)k->clamp, vq[need - 1].c);
        }
        if (hit && vn >= need) {
            int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
            ft_lines++;
            LOG("FT: PRIM %03x fbp %u fbw %u fpsm %02x fbmsk %08x TEX0 %016llx CLAMP %llx TEX1 %llx ALPHA %llx TEST %llx ZBUF %llx\n",
                (unsigned)(prim & 0x7FF), fbp, (unsigned)((k->frame >> 16) & 63), (unsigned)((k->frame >> 24) & 63),
                (unsigned)(k->frame >> 32), (unsigned long long)k->tex0, (unsigned long long)k->clamp,
                (unsigned long long)k->tex1, (unsigned long long)k->alpha, (unsigned long long)k->test,
                (unsigned long long)k->zbuf);
            for (int j = 0; j < need; j++) {
                ft_lines++;
                LOG("FT:   v%d xy %.2f,%.2f z %08x c %08x uv %.2f,%.2f stq %g %g %g\n", j, (vq[j].x - ox) / 16.0,
                    (vq[j].y - oy) / 16.0, vq[j].z, vq[j].c, vq[j].u / 16.0, vq[j].v / 16.0, vq[j].s, vq[j].t, vq[j].q);
            }
        }
    }
    draw_target_count(p);
    uint32_t t_draw = GS_NOW(), ge0 = 0;
#if defined(HLE_PSP) && GS_USE_GE
    ge0 = ge_draws;
#endif
    draw_kick_body(p);
    {
        uint32_t dt = GS_NOW() - t_draw;
        us_draw += dt;
#if defined(HLE_PSP) && GS_USE_GE
        if (ge_draws == ge0) us_swdraw += dt;              /* not taken by the GE: the software rasteriser */
#endif
    }
}

static void draw_kick_body(uint32_t p)
{
    switch (p) {
    case 0:                                                 /* point */
        if (vn >= 1) {
            const GsCtx *k = cur_ctx();
            int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
#if defined(HLE_PSP) && GS_USE_GE
            if (!ge_point(&vq[0]))
#endif
                fragment(k, (vq[0].x - ox) >> 4, (vq[0].y - oy) >> 4, vq[0].c, 0, 0, vq[0].z);
            prims_drawn[0]++;
            vn = 0;
        }
        break;
    case 1: case 2:                                         /* line / line strip (software: not drawn) */
        if (vn >= 2) {
#if defined(HLE_PSP) && GS_USE_GE
            ge_line(&vq[0], &vq[1]);
#endif
            prims_drawn[p]++;
            if (p == 1) vn = 0; else { vq[0] = vq[1]; vn = 1; }
        }
        break;
    case 3:                                                 /* triangle */
        if (vn >= 3) { draw_triangle(&vq[0], &vq[1], &vq[2]); prims_drawn[3]++; vn = 0; }
        break;
    case 4:                                                 /* triangle strip */
        if (vn >= 3) { draw_triangle(&vq[0], &vq[1], &vq[2]); prims_drawn[4]++; vq[0] = vq[1]; vq[1] = vq[2]; vn = 2; }
        break;
    case 5:                                                 /* triangle fan */
        if (vn >= 3) { draw_triangle(&vq[0], &vq[1], &vq[2]); prims_drawn[5]++; vq[1] = vq[2]; vn = 2; }
        break;
    case 6:                                                 /* sprite */
        if (vn >= 2) { draw_sprite(&vq[0], &vq[1]); prims_drawn[6]++; vn = 0; }
        break;
    default: vn = 0; break;
    }
}

/* ------------------------------------------------------------------ GIF parser */

/* DIAG: GIF recorder and replayer for fast tests.
   Recorder: at frame GS_REC_FRAME the GS memory, then every GIF transfer of GS_REC_FRAMES frames, streamed to
   gs_rec.khgs: "KHGS" u32 4MB, the memory, then packets (u8 0, u32 size, data) and (u8 1) at each VSync. Everything
   is written on the game thread (the VBlank only counts), so the records never interleave.
   Replayer: when gs_rec.khgs exists at boot (and no gs_rec.off), the first GIF feed plays the recording in a loop
   instead of running the game: the scene through this GS / GE in seconds (host bench: 3_scripts/gsbench). */
#define GS_REC_FRAME 3150u
#define GS_REC_FRAMES 3u
#ifdef HLE_PSP
static SceUID gs_rec_fd = -1;
static uint32_t gs_rec_left, gs_rec_done, gs_rec_from = 0xFFFFFFFFu;   /* the frame in gs_rec.on */
static volatile uint32_t gs_rec_vsyncs;
static void gs_rec_write(const void *p, uint32_t n) { if (gs_rec_fd >= 0) sceIoWrite(gs_rec_fd, p, n); }
static void gs_rec_vsync(void) { gs_rec_vsyncs++; }
static void gs_rec_feed(const void *data, uint32_t bytes)
{
    if (gs_rec_done || !gsm) return;
    if (gs_rec_fd < 0) {
        if (gs_rec_from == 0xFFFFFFFFu) {                  /* once: gs_rec.on holds the first frame (or nothing) */
            SceUID on = sceIoOpen("umd0:/gs_rec.on", PSP_O_RDONLY, 0);
            if (on < 0) { gs_rec_done = 1; return; }      /* recording only when asked for (slow file I/O) */
            char b[16] = {0};
            sceIoRead(on, b, sizeof b - 1);
            sceIoClose(on);
            gs_rec_from = (uint32_t)atoi(b);
            if (!gs_rec_from) gs_rec_from = GS_REC_FRAME;
            LOG("GSREC: will record from frame %u\n", gs_rec_from);
        }
        if (frames_shown < gs_rec_from) return;
        gs_rec_fd = sceIoOpen("umd0:/gs_rec.khgs", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
        if (gs_rec_fd < 0) gs_rec_fd = sceIoOpen("gs_rec.khgs", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
        LOG("GSREC: recording from frame %u: %s\n", frames_shown, gs_rec_fd >= 0 ? "open" : "CANNOT OPEN");
        if (gs_rec_fd < 0) { gs_rec_done = 1; return; }
        uint32_t sz = GS_MEM_BYTES;
        gs_rec_write("KHGS", 4); gs_rec_write(&sz, 4); gs_rec_write(gsm, GS_MEM_BYTES);
        gs_rec_left = GS_REC_FRAMES;
        gs_rec_vsyncs = 0;
    }
    while (gs_rec_vsyncs) {
        uint8_t t = 1;
        gs_rec_vsyncs--;
        gs_rec_write(&t, 1);
        if (!--gs_rec_left) { sceIoClose(gs_rec_fd); gs_rec_fd = -1; gs_rec_done = 1; LOG("GSREC: done\n"); return; }
    }
    uint8_t t = 0;
    gs_rec_write(&t, 1); gs_rec_write(&bytes, 4); gs_rec_write(data, bytes);
}
void hle_gs_gif_feed(const void *data, uint32_t bytes);
void hle_pack_vblank(void);
static int gs_replaying;
static void gs_replay(void)
{
    SceUID f = sceIoOpen("umd0:/gs_rec.khgs", PSP_O_RDONLY, 0);
    if (f < 0) f = sceIoOpen("gs_rec.khgs", PSP_O_RDONLY, 0);
    if (f < 0) return;
    SceUID off = sceIoOpen("umd0:/gs_rec.off", PSP_O_RDONLY, 0);
    if (off >= 0) { sceIoClose(off); sceIoClose(f); return; }
    char m[8];
    if (sceIoRead(f, m, 8) != 8 || memcmp(m, "KHGS", 4)) { sceIoClose(f); return; }
    LOG("GSREPLAY: playing gs_rec.khgs instead of the game\n");
    gs_replaying = 1;
    static uint8_t *buf;
    static uint32_t cap;
    for (int loop = 0; ; loop++) {
        sceIoLseek(f, 8, PSP_SEEK_SET);
        sceIoRead(f, gsm, GS_MEM_BYTES);
        gs_up_forget(0, 1u << 20);
        gs_gen++;
        for (;;) {
            uint8_t t;
            if (sceIoRead(f, &t, 1) != 1) break;
            if (t == 1) { hle_pack_vblank(); sceKernelDelayThread(16000); continue; }
            uint32_t n;
            if (t != 0 || sceIoRead(f, &n, 4) != 4) break;
            if (n > cap) { free(buf); cap = n; buf = malloc(cap); }
            if (!buf || sceIoRead(f, buf, n) != (int)n) break;
            hle_gs_gif_feed(buf, n);
        }
        LOG("GSREPLAY: loop %d done, frame %u\n", loop, frames_shown);
    }
}
#endif
void hle_gs_gif_feed(const void *data, uint32_t bytes)
{
    const uint64_t *q = data;
    uint32_t nq = bytes / 16, i = 0;
    if (!gsm) {
        static int failed;
        if (failed) return;
#ifdef HLE_PSP
        SceUID id = sceKernelAllocPartitionMemory(2, "gs_local", PSP_SMEM_High, GS_MEM_BYTES + 64, NULL);
        if (id >= 0) {
            gsm = (uint32_t *)(((uintptr_t)sceKernelGetBlockHeadAddr(id) + 63u) & ~(uintptr_t)63u);
            memset(gsm, 0, GS_MEM_BYTES);
        }
#else
        gsm = calloc(GS_MEM_BYTES / 4, 4);
#endif
        if (!gsm) { failed = 1; LOG("GS: cannot allocate the 4 MB GS memory - no rendering\n"); return; }
        LOG("GS: software GS ready (4 MB local memory at %p)\n", (void *)gsm);
    }
#ifdef HLE_PSP
    {
        static int checked;
        if (!checked) { checked = 1; gs_replay(); }      /* never returns when a recording is replayed */
        if (!gs_replaying) gs_rec_feed(data, bytes);
    }
#endif
    feeds++;
    gs_feed_bytes = bytes;
    uint32_t t_feed = GS_NOW();
    while (i < nq) {
        if (!gt.active) {                                       /* a new GIFtag */
            uint64_t lo = q[2 * i], hi = q[2 * i + 1];
            gt.nloop = lo & 0x7FFF;
            gt.flg = (lo >> 58) & 3;
            gt.nreg = (lo >> 60) & 15;
            if (!gt.nreg) gt.nreg = 16;
            gt.regs = hi;
            gt.l = gt.r = 0;
            tags++;
            tag_mode[gt.flg]++;
            if (gt.flg < 2 && gt.nloop * gt.nreg > 32768u) {   /* PACKED / REGLIST of > 512 KB: not a GIF packet
                                                              (the skipped movie's unfilled buffer, frame 2751):
                                                              drop the rest of this transfer instead of reading
                                                              ~2 MB of following data as registers */
                static uint32_t bad;
                if (bad++ < 8) LOG("GS: invalid GIFtag %016llx %016llx (flg %u nloop %u nreg %u) - rest of the %u-byte transfer dropped\n",
                                   (unsigned long long)lo, (unsigned long long)hi, gt.flg, gt.nloop, gt.nreg, bytes);
                gt.active = 0;
                break;
            }
            if (((lo >> 46) & 1) && gt.flg == 0) gs_write(0x00, (lo >> 47) & 0x7FF);   /* PRE: PRIM field */
            i++;
            gt.active = gt.nloop != 0;
            continue;
        }
        gif_src = (const uint8_t *)&q[2 * i];
        if (gt.flg == 0) {                                      /* PACKED */
            uint32_t d = (gt.regs >> (4 * gt.r)) & 15;
            gs_packed(d, q[2 * i], q[2 * i + 1]);
            i++;
            if (++gt.r == gt.nreg) { gt.r = 0; if (++gt.l == gt.nloop) gt.active = 0; }
        } else if (gt.flg == 1) {                               /* REGLIST: two registers per qword */
            uint32_t n = gt.nloop * gt.nreg;
            for (int half = 0; half < 2 && gt.active; half++) {
                uint32_t k = gt.l * gt.nreg + gt.r;
                uint32_t d = (gt.regs >> (4 * gt.r)) & 15;
                if (d != 0x0E && d != 0x0F) gs_write(d, q[2 * i + half]);
                if (++gt.r == gt.nreg) { gt.r = 0; gt.l++; }
                if (k + 1 == n) gt.active = 0;
            }
            i++;
        } else {                                                /* IMAGE */
            uint32_t take = nq - i < gt.nloop - gt.l ? nq - i : gt.nloop - gt.l;
            uint32_t t_x = GS_NOW();
            {                                              /* DIAG: guest address of the label bands' pixels */
                static uint32_t nimg;
                extern uint8_t *hle_ram;
                const uint8_t *src = (const uint8_t *)&q[2 * i];
                if (nimg < 24 && gt.l == 0 && xfer.active && (xfer.bp == 13984 || xfer.bp == 14176 || xfer.bp == 14336 ||
                    xfer.bp == 14496 || xfer.bp == 11776 || xfer.bp == 12800)) {
                    nimg++;
                    long ga = src >= hle_ram && src < hle_ram + 32u * 1024 * 1024 ? (long)(src - hle_ram) : -1;
                    LOG("T4IMG: frame %u dbp %u psm %02x %u qw from guest %08lx: %08x %08x %08x %08x\n", frames_shown, xfer.bp,
                        xfer.psm, gt.nloop, ga, ((const uint32_t *)src)[0], ((const uint32_t *)src)[1],
                        ((const uint32_t *)src)[2], ((const uint32_t *)src)[3]);
                }
            }
            for (uint32_t k = 0; k < take; k++) xfer_qword((const uint8_t *)&q[2 * (i + k)]);
            us_xfer += GS_NOW() - t_x;
            image_qw += take;
            gt.l += take;
            i += take;
            if (gt.l == gt.nloop) gt.active = 0;
        }
    }
    us_feed += GS_NOW() - t_feed;
}

/* ------------------------------------------------------------------ presentation */
#define PSP_W 480
#define PSP_H 272
#define PSP_STRIDE 512
#define PSP_FB_OFFSET 0x110000u                    /* VRAM offset: above the debug console and the splash buffer */

#ifdef HLE_PSP
#include <pspiofilemgr.h>
/* a file next to the EBOOT (umd0: first, else the EBOOT folder by its ms0: path); 0 on success */
int hle_pack_write_file(const char *base, const void *data, uint32_t len);
int hle_pack_write_file(const char *base, const void *data, uint32_t len)
{
    char name[96];
    snprintf(name, sizeof name, "umd0:/%s", base);
    SceUID f = sceIoOpen(name, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f < 0) f = sceIoOpen(base, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f < 0) { LOG("PACK: cannot write %s (%08x)\n", base, (unsigned)f); return -1; }
    int w = sceIoWrite(f, data, len);
    sceIoClose(f);
    return w == (int)len ? 0 : -1;
}

static void gs_dump_bmp_as(const uint32_t *fb, const char *pfx)
{
    static uint8_t row[PSP_W * 3];
    char name[64];
    snprintf(name, sizeof name, "umd0:/%s_%04u.bmp", pfx, frames_shown);
    SceUID f = sceIoOpen(name, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f < 0) {                                   /* umd0: may be read-only: try the EBOOT folder by its ms0: path */
        snprintf(name, sizeof name, "%s_%04u.bmp", pfx, frames_shown);
        f = sceIoOpen(name, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    }
    if (f < 0) { LOG("GS: cannot write %s (%08x)\n", name, (unsigned)f); return; }
    uint32_t img = PSP_W * PSP_H * 3, hdr[13] = {0};
    uint8_t h[54] = {'B', 'M'};
    hdr[0] = 54 + img; hdr[2] = 54; hdr[3] = 40; hdr[4] = PSP_W; hdr[5] = PSP_H; hdr[6] = 1 | 24 << 16; hdr[8] = img;
    memcpy(h + 2, hdr, 52);
    sceIoWrite(f, h, 54);
    for (int y = PSP_H - 1; y >= 0; y--) {
        for (int x = 0; x < PSP_W; x++) {
            uint32_t p = fb[y * PSP_STRIDE + x];
            row[3 * x] = (uint8_t)(p >> 16); row[3 * x + 1] = (uint8_t)(p >> 8); row[3 * x + 2] = (uint8_t)p;
        }
        sceIoWrite(f, row, sizeof row);
    }
    sceIoClose(f);
    LOG("GS: frame %u saved as %s\n", frames_shown, name);
}
#endif

void pack_iop_vblank(void);                    /* pack_main.c: the IOP side once a frame (pad DMA, sound) */

static void gs_dump_bmp(const uint32_t *fb) { gs_dump_bmp_as(fb, "gs_frame"); }

static void hle_pack_vblank_body(void);
void hle_pack_vblank(void)
{
    uint32_t t_v = GS_NOW();
    hle_pack_vblank_body();
    us_vblank += GS_NOW() - t_v;
}

static void hle_pack_vblank_body(void)
{
    pack_iop_vblank();
    {                                   /* the game's boot state machine (fn_00109580: switch on the word at 0x2b8330) */
        static uint32_t last_state = 0xFFFFFFFFu, last_sub = 0xFFFFFFFFu, nchg;
        uint32_t st = gw(0x2B8330u), sub = gw(0x2B8350u);
        if ((st != last_state || sub != last_sub) && nchg < 200) {
            LOG("BOOT: frame %u state %u (word 0x2b8350 = %u)\n", frames_shown, st, sub);
            last_state = st; last_sub = sub; nchg++;
        }
    }
    if (!gsm) return;
    uint64_t pmode = hle_gs_priv_read(0x00);
#ifdef HLE_PSP
    if (gs_replaying) pmode = 1;                       /* replay: the scene's display (circuit 1, bp 0) */
#endif
    int circ = (pmode & 2) && !(pmode & 1) ? 1 : 0;     /* circuit 2 only when circuit 1 is off */
    if (!(pmode & 3)) return;
    uint64_t dispfb = hle_gs_priv_read(circ ? 0x90 : 0x70), display = hle_gs_priv_read(circ ? 0xA0 : 0x80);
#ifdef HLE_PSP
    if (gs_replaying) { dispfb = 8u << 9; display = 0; }
#endif
    uint32_t fbp = (dispfb & 0x1FF) * 32, fbw = (dispfb >> 9) & 63, psm = (dispfb >> 15) & 31;
    uint32_t dbx = (dispfb >> 32) & 0x7FF, dby = (dispfb >> 43) & 0x7FF;
    uint32_t magh = ((display >> 23) & 15) + 1, dw = (((display >> 32) & 0xFFF) + 1) / magh;
    uint32_t dh = ((display >> 44) & 0x7FF) + 1;
    if (dw < 64 || dw > 1024) dw = 640;
    if (dh < 64 || dh > 1024) dh = 448;
    if (dh > 300 && (hle_gs_priv_read(0x1000) & 0)) dh /= 2;
    frames_shown++;
#ifdef HLE_PSP
    gs_rec_vsync();
#endif
    if (frames_shown == 2900 && gsm) {                     /* DIAG: the whole GS memory once, for offline layout checks */
        int wr = hle_pack_write_file("gs_mem_f2900.bin", gsm, GS_MEM_BYTES);
        LOG("GSDIAG: GS memory dumped as gs_mem_f2900.bin (%s)\n", wr ? "NOT written" : "written");
    }
    if (frames_shown == 1 || frames_shown % 600 == 0)
        LOG("GS: circuits PMODE %llx  DISPFB1 %016llx DISPLAY1 %016llx  DISPFB2 %016llx DISPLAY2 %016llx  BGCOLOR %llx\n",
            (unsigned long long)pmode, (unsigned long long)hle_gs_priv_read(0x70),
            (unsigned long long)hle_gs_priv_read(0x80), (unsigned long long)hle_gs_priv_read(0x90),
            (unsigned long long)hle_gs_priv_read(0xA0), (unsigned long long)hle_gs_priv_read(0xE0));
    if (frames_shown == 1 || frames_shown % 600 == 0)
        LOG("GS: present #%u PMODE %llx DISPFB %016llx DISPLAY %016llx -> %ux%u psm %u from fbp %u fbw %u, "
            "%u pixels drawn\n", frames_shown, (unsigned long long)pmode, (unsigned long long)dispfb,
            (unsigned long long)display, dw, dh, psm, fbp, fbw, pixels_drawn);
    if (frames_shown % 120 == 0) {                     /* activity since the last line (no end report when a run hangs) */
        static uint32_t p_feeds, p_tags, p_up, p_prims, p_ge;
        uint32_t prims = 0;
        for (int i = 0; i < 8; i++) prims += prims_drawn[i];
#if GS_USE_GE
        uint32_t ged = ge_draws;
#else
        uint32_t ged = 0;
#endif
        LOG("GS: activity frames %u: GIF feeds +%u, GIFtags +%u, uploads +%u, primitives +%u, GE draws +%u\n",
            frames_shown, feeds - p_feeds, tags - p_tags, uploads - p_up, prims - p_prims, ged - p_ge);
        {
            static uint32_t q_feed, q_xfer, q_dec, q_sync, q_vbl, q_draw, q_sw;
            LOG("GS: host ms in these frames: GIF feed %u (uploads %u, draws %u of which software %u, texture decodes %u), "
                "GE syncs %u, VBlank %u\n", (us_feed - q_feed) / 1000, (us_xfer - q_xfer) / 1000, (us_draw - q_draw) / 1000,
                (us_swdraw - q_sw) / 1000, (us_decode - q_dec) / 1000, (us_sync - q_sync) / 1000, (us_vblank - q_vbl) / 1000);
            q_feed = us_feed; q_xfer = us_xfer; q_dec = us_decode; q_sync = us_sync; q_vbl = us_vblank; q_draw = us_draw;
            q_sw = us_swdraw;
            static uint32_t q_g, q_r, q_n, q_p;
            LOG("GS: triangles: GE attempt %u ms; software %u triangles, %u pixels, %u ms\n", (us_getry - q_g) / 1000,
                n_rastertri - q_n, px_raster0 - q_p, (us_raster - q_r) / 1000);
            q_g = us_getry; q_r = us_raster; q_n = n_rastertri; q_p = px_raster0;
        }
        p_feeds = feeds; p_tags = tags; p_up = uploads; p_prims = prims; p_ge = ged;
        LOG("GSDIAG: draws per FRAME bp:");
        for (int i = 0; i < 8 && dt_n[i]; i++) LOG(" %u:%u", dt_bp[i], dt_n[i]);
#if defined(HLE_PSP) && GS_USE_GE
        LOG(" other %u; GE lists closed when nearly full: %u; depth-tested %u, ZTST NEVER %u\n", dt_other,
            ge_list_flushes, ge_ztested, ge_znever);
        LOG("GSDIAG: tbp 13824 textures: %u decoded, %u from the cache\n", ge_dec13824, ge_hit13824);
#else
        LOG(" other %u\n", dt_other);
#endif
        memset(dt_n, 0, sizeof dt_n); dt_other = 0;
        for (int i = 0; i < 16 && tx_n[i]; i++) {
            uint64_t t = tx_key[i];
            uint32_t tbp = (uint32_t)(t & 0x3FFF), psm = (uint32_t)(t >> 20) & 63, cbp = (uint32_t)(t >> 37) & 0x3FFF;
            int u = up_seen(tbp), uc = up_seen(cbp);
            LOG("GSDIAG: scene texture tbp %u tbw %u psm %02x %ux%u cbp %u: %u prims; upload at tbp: %s psm %02x; at cbp: %s\n",
                tbp, (uint32_t)(t >> 14) & 63, psm, 1u << ((t >> 26) & 15), 1u << ((t >> 30) & 15), cbp, tx_n[i],
                u ? "yes" : "NO", u & 0xFF, uc ? "yes" : "NO");
        }
        memset(tx_n, 0, sizeof tx_n);
        for (int r = 0; r < 2; r++) {
            LOG("GSDIAG: drawn into bp %u (FRAME psm %02x fbw %u): pt %u ln %u ls %u tri %u strip %u fan %u spr %u, textured %u,"
                " box (%d,%d)-(%d,%d)\n", r ? 13824u : 14848u, rt_st[r].fpsm, rt_st[r].fbw, rt_st[r].n[0], rt_st[r].n[1],
                rt_st[r].n[2], rt_st[r].n[3], rt_st[r].n[4], rt_st[r].n[5], rt_st[r].n[6], rt_st[r].tex,
                (int32_t)rt_st[r].x0, (int32_t)rt_st[r].y0, (int32_t)rt_st[r].x1, (int32_t)rt_st[r].y1);
            uint32_t lg = rt_st[r].logged;
            memset(&rt_st[r], 0, sizeof rt_st[r]);
            rt_st[r].logged = lg;
        }
    }
#ifdef HLE_PSP
#if GS_USE_GE
    if (ge_ok) {                                        /* the GE drew the frame: show its surface */
        uint32_t *gfb = ge_present(fbp);
        extern uint32_t pack_dump_request;
        uint32_t pack_autopad_vbl(void);
        int req = pack_dump_request && pack_autopad_vbl() >= pack_dump_request;
        if (req) pack_dump_request = 0;
        if (gfb && (req || (frames_shown % 30 == 0 && frames_shown <= 600) || frames_shown % 300 == 0 || (frames_shown >= 2900 && frames_shown <= 3600 && frames_shown % 50 == 0))) {
            uint32_t *rb = ge_readback_surface(fbp);         /* the GE copies the surface to RAM: see ge_readback_surface */
            gs_dump_bmp(rb ? rb : gfb);
        }
        if (frames_shown == 980) {                               /* DIAG: the title label buffers in guest RAM */
            extern uint8_t *hle_ram;
            int r = hle_pack_write_file("label_ram.bin", hle_ram + 0xA60000u, 0x40000u);
            LOG("GSDIAG: label_ram.bin (guest 00a60000, 256 KB) %s\n", r ? "NOT written" : "written");
        }
        if (frames_shown == 1500 || frames_shown == 1560) {      /* DIAG: title stages - GE surface of 6656 + GS memory */
            uint32_t *sb = ge_readback_surface(6656);
            if (sb) gs_dump_bmp_as(sb, "gs_ge6656");
            static uint8_t row[54 + 512 * 3];
            for (int which = 0; which < 2; which++) {
                uint32_t bp = which ? 0 : 6656, w = 512, h = 448, img = w * 3 * h, hdr[13] = {0};
                char nm[48];
                snprintf(nm, sizeof nm, "gs_mem%u_f%u.bmp", bp, frames_shown);
                char un[64]; snprintf(un, sizeof un, "umd0:/%s", nm);
                SceUID f = sceIoOpen(un, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
                if (f < 0) continue;
                hdr[0] = 54 + img; hdr[2] = 54; hdr[3] = 40; hdr[4] = w; hdr[5] = h; hdr[6] = 1 | 24 << 16; hdr[8] = img;
                row[0] = 'B'; row[1] = 'M'; memcpy(row + 2, hdr, 52);
                sceIoWrite(f, row, 54);
                for (int y = (int)h - 1; y >= 0; y--) {
                    for (uint32_t x = 0; x < w; x++) {
                        uint32_t p = gsm[addr32(bp, 8, x, (uint32_t)y)];
                        row[x * 3] = (uint8_t)(p >> 16); row[x * 3 + 1] = (uint8_t)(p >> 8); row[x * 3 + 2] = (uint8_t)p;
                    }
                    sceIoWrite(f, row, w * 3);
                }
                sceIoClose(f);
            }
        }
        if ((frames_shown > 2000 && frames_shown % 300 == 150) || frames_shown == 90) {   /* DIAG: the 3D scene buffer of the field (bp 6656) */
            uint32_t *sb = ge_readback_surface(6656);
            if (sb) gs_dump_bmp_as(sb, "gs_scene");
        }
        if (gfb) return;
    }
#endif
    uint32_t *fb = (uint32_t *)(0x44000000u + PSP_FB_OFFSET);
    for (int y = 0; y < PSP_H; y++) {
        uint32_t sy = dby + (uint32_t)y * dh / PSP_H;
        for (int x = 0; x < PSP_W; x++) {
            uint32_t sx = dbx + (uint32_t)x * dw / PSP_W;
            fb[y * PSP_STRIDE + x] = gsm[addr32(fbp, fbw, sx, sy)] | 0xFF000000u;
        }
    }
    sceDisplaySetFrameBuf((void *)(0x04000000u + PSP_FB_OFFSET), PSP_STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
                          PSP_DISPLAY_SETBUF_NEXTFRAME);
    /* a few frames saved next to the EBOOT (gs_frame_NNNN.bmp), to check the picture without a screen capture */
    if ((frames_shown % 30 == 0 && frames_shown <= 600) || frames_shown % 300 == 0)
        gs_dump_bmp(fb);
#endif
}

void hle_gs_report(void)
{
    static const char *pn[8] = {"point", "line", "lstrip", "tri", "tstrip", "tfan", "sprite", "?"};
    LOG("GS: %u feeds, %u GIFtags (PACKED %u, REGLIST %u, IMAGE %u), %u image qwords, %u uploads, %u pixels drawn, "
        "%u frames presented\n", feeds, tags, tag_mode[0], tag_mode[1], tag_mode[2] + tag_mode[3], image_qw, uploads,
        pixels_drawn, frames_shown);
    LOG("GS: uploads identical to the last one (memory left clean) %u, changed %u\n", gs_up_same, gs_up_changed);
    for (int p = 0; p < 8; p++) if (prims_drawn[p]) LOG("GS: drawn %s %u\n", pn[p], prims_drawn[p]);
    LOG("GS: fast fills %u (%u pixels)\n", fast_fills, fast_pixels);
    LOG("GS: host time ms - GIF feed %u (of which image uploads %u, texture decodes %u, GE syncs %u), VBlank %u\n",
        us_feed / 1000, us_xfer / 1000, us_decode / 1000, us_sync / 1000, us_vblank / 1000);
#if defined(HLE_PSP) && GS_USE_GE
    ge_report();
#endif
    for (int p = 0; p < 64; p++) {
        if (psm_tex[p]) LOG("GS: TEX0 psm %02x %u\n", p, psm_tex[p]);
        if (psm_blt[p]) LOG("GS: upload psm %02x %u\n", p, psm_blt[p]);
        if (psm_frame[p]) LOG("GS: FRAME psm %02x %u\n", p, psm_frame[p]);
    }
}
