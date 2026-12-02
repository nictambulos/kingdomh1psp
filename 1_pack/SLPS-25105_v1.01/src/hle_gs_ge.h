/* hle_gs_ge.h - the GS primitives drawn by the PSP's GE (sceGu), included by hle_gs.c (it shares its GS state).
 *
 * Model:
 *   - every GS frame buffer (FRAME FBP) the game draws into gets a PSP VRAM surface, 512x272 8888 (3 slots); GS
 *     coordinates are scaled from the game's 512x448 to 480x272 (GE_SX, GE_SY).
 *   - primitives in through mode (GU_TRANSFORM_2D): sprites, triangles (list / strip / fan), points, lines; flat or
 *     Gouraud colour; PS2 colour and alpha 0x80 = 1.0 are doubled for the GE's 0xFF = 1.0.
 *   - textures: decoded from the emulated GS memory (tex_fetch: every format and CLUT the software path knows) into
 *     8888 in RAM, cached by their TEX0/TEXA/CLAMP and dropped on any upload. A texture whose TBP is a surface's
 *     FBP is that surface in VRAM (render to texture).
 *   - ALPHA: (Cs-Cd)*As+Cd, (Cs-0)*As+Cd, the FIX forms and Cs*F; anything else draws unblended (logged once).
 *     TEST: alpha test (AFAIL FB_ONLY / RGB_ONLY: not applied, the colour is written), no Z. FBMSK -> pixel mask.
 *     SCISSOR -> GE scissor.
 *   - one display list per frame: closed, synced and shown at VBlank (hle_pack_vblank -> ge_present).
 * Not drawn by the GE: host->local uploads into a frame buffer's area and local->local copies (GS memory only).
 */
#ifdef HLE_PSP
#include <pspgu.h>

#define GE_SX (480.0f / 512.0f)
#define GE_SY (272.0f / 448.0f)
#define GE_SLOTS 3
#define GE_SLOT_BYTES 0x88000u                       /* 512 x 272 x 4 */
#ifndef GE_T4_SOFTWARE
#define GE_T4_SOFTWARE 0
#endif
#define GE_LIST_BYTES (256 * 1024)                    /* closed and reopened when nearly full (ge_setup): 256 KB
                                                         each leaves the texture pool 512 KB more */
static uint32_t ge_texpool_bytes;                  /* 2-6 MB (ge_init); the title screen keeps ~3.2 MB in use */

typedef struct { float u, v; uint32_t c; float x, y, z; } GeVtx;
#define GE_VFMT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
static struct { uint32_t bp; int used; uint32_t last; } ge_slot[GE_SLOTS];
static unsigned int __attribute__((aligned(16))) *ge_list[2];
static int ge_cur_list, ge_open, ge_ok, ge_failed;
static uint32_t ge_frame, ge_draw_bp = 0xFFFFFFFFu, ge_draws, ge_unsupported_blend, ge_tex_decodes, ge_tex_hits;
static uint32_t ge_list_flushes;                       /* lists closed mid-frame because they were nearly full */
static uint8_t *ge_texpool;
static uint32_t *ge_readback;                          /* RAM copy of a surface for the frame dumps (GE block copy) */
static uint32_t ge_texpool_used;
#define GE_TEXCACHE 160
static struct {
    uint64_t key, key2;
    uint8_t *data;                                     /* 8888, or T8 / T4 indices (row stride st texels) */
    uint32_t *clut;                                    /* indexed: 16 / 256 entries of 8888 for the GE */
    int w, h, st, ix, nclut;
    uint32_t gen, lo, hi, clo, chi;
    uint32_t rh;                                       /* hash of the raw GS blocks (texels + CLUT) when decoded */
} ge_tex[GE_TEXCACHE];
static uint32_t ge_tex_stale, ge_tex_same, ge_flush_full, ge_flush_pool, ge_dec_logged;
static uint64_t ge_dec_bytes;
static uint32_t ge_dec_us[4], ge_dec_n[4], ge_dec_px[4];   /* DIAG: decodes by format: CT32, T8, T4, other */
static int ge_ntex;

static void ge_texcache_flush(void) { ge_ntex = 0; ge_texpool_used = 0; }

static int ge_init(void)
{
    if (ge_ok) return 1;
    if (ge_failed) return 0;
    SceUID id = sceKernelAllocPartitionMemory(2, "ge_lists", PSP_SMEM_High, 2 * GE_LIST_BYTES + GE_SLOT_BYTES + 64, NULL);
    if (id < 0) { ge_failed = 1; LOG("GE: cannot allocate display lists (%08x)\n", (unsigned)id); return 0; }
    uint8_t *base = (uint8_t *)(((uintptr_t)sceKernelGetBlockHeadAddr(id) + 63u) & ~(uintptr_t)63u);
    ge_list[0] = (unsigned int *)base;
    ge_list[1] = (unsigned int *)(base + GE_LIST_BYTES);
    ge_readback = (uint32_t *)(base + 2 * GE_LIST_BYTES);
    /* the texture pool on its own: the largest of 6 / 4 / 3 / 2 MB the kernel can give in one block */
    /* steps of 256 KB below 3 MB: with the VU1 programs the EBOOT grew and 3 MB no longer fitted - the pool fell to
       2 MB and the title (~3.2 MB of textures) decoded them again every frame (3x slower) */
    static const uint32_t sizes[8] = {6u << 20, 4u << 20, 3u << 20, 2816u << 10, 2560u << 10, 2304u << 10, 2u << 20,
                                      1536u << 10};
    SceUID pid = -1;
    for (int i = 0; i < 8 && pid < 0; i++) {
        pid = sceKernelAllocPartitionMemory(2, "ge_texpool", PSP_SMEM_High, sizes[i] + 64, NULL);
        if (pid >= 0) ge_texpool_bytes = sizes[i];
    }
    if (pid < 0) { ge_failed = 1; LOG("GE: cannot allocate the texture pool (%08x)\n", (unsigned)pid); return 0; }
    ge_texpool = (uint8_t *)(((uintptr_t)sceKernelGetBlockHeadAddr(pid) + 63u) & ~(uintptr_t)63u);
    sceGuInit();
    ge_ok = 1;
    LOG("GE: renderer ready (lists %p, texture pool %u KB, %d VRAM surfaces of 512x272)\n", (void *)base,
        ge_texpool_bytes >> 10, GE_SLOTS);
    return 1;
}

/* the VRAM slot of a frame buffer (GS block address); a new one takes the least recently used slot */
static int ge_slot_of(uint32_t bp, int create)
{
    int lru = 0;
    for (int i = 0; i < GE_SLOTS; i++) {
        if (ge_slot[i].used && ge_slot[i].bp == bp) { ge_slot[i].last = ge_frame; return i; }
        if (!ge_slot[i].used || ge_slot[i].last < ge_slot[lru].last) lru = i;
    }
    if (!create) return -1;
    ge_slot[lru].used = 1;
    ge_slot[lru].bp = bp;
    ge_slot[lru].last = ge_frame;
    LOG("GE: frame buffer bp %u -> VRAM surface %d\n", bp, lru);
    return lru;
}
static inline void *ge_slot_vram(int s) { return (void *)(uintptr_t)(s * GE_SLOT_BYTES); }   /* GE-relative */
/* the depth buffer: 512 x 272 x 16 bits right after the 3 surfaces (0x198000 + 0x44000 < 2 MB of VRAM), shared by
   them (only the 3D scene surface tests Z); cleared at the start of every frame's list */
#define GE_ZBUF_VRAM ((void *)(uintptr_t)(GE_SLOTS * GE_SLOT_BYTES))
static int ge_zclear_pending = 1;
static uint32_t ge_ztested, ge_znever, ge_clipped;

/* triangle batch: consecutive triangles with the same GS state go to the GE as one GU_TRIANGLES draw (each draw
   with its own state setup cost ~29 us, ~2000 a frame in the field). Flushed before any other GE command. */
#define GE_BAT_MAX 480                                  /* vertices: 11.5 KB, within the list margin of ge_setup */
static GeVtx ge_bat[GE_BAT_MAX];
static int ge_bat_n, ge_bat_valid;
static uint64_t ge_bat_key[12];
static float ge_bat_usc, ge_bat_vsc;
static uint32_t ge_bat_draws, ge_bat_tris, ge_bat_setups;
static void ge_bat_flush(void)
{
    if (!ge_bat_n) return;
    GeVtx *v = (GeVtx *)sceGuGetMemory((uint32_t)ge_bat_n * sizeof(GeVtx));
    memcpy(v, ge_bat, (uint32_t)ge_bat_n * sizeof(GeVtx));
    sceGuDrawArray(GU_TRIANGLES, GE_VFMT, ge_bat_n, 0, v);
    ge_bat_draws++;
    ge_bat_n = 0;
}

static void ge_begin(void)
{
    if (ge_open) return;
    sceGuStart(GU_DIRECT, ge_list[ge_cur_list]);
    sceGuDepthBuffer(GE_ZBUF_VRAM, 512);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    ge_draw_bp = 0xFFFFFFFFu;
    ge_open = 1;
}

/* close the frame's list and wait for the GE (VBlank, or before the texture pool is reused) */
static void ge_end(void)
{
    if (!ge_open) return;
    ge_bat_flush();
    ge_bat_valid = 0;
    uint32_t t_s = GS_NOW();
    sceGuFinish();
    sceGuSync(0, 0);
    us_sync += GS_NOW() - t_s;
    ge_open = 0;
    ge_cur_list ^= 1;
}

static inline uint32_t ge_dbl(uint32_t c)              /* PS2 0x80 = 1.0 -> GE 0xFF = 1.0, every channel */
{
    uint32_t o = 0;
    for (int s = 0; s < 32; s += 8) { uint32_t v = ((c >> s) & 0xFF) * 2; o |= (v > 255 ? 255 : v) << s; }
    return o;
}

static inline uint32_t ge_a2(uint32_t c)              /* alpha 0x80 = 1.0 -> 0xFF */
{
    uint32_t a = (c >> 24) * 2;
    return (c & 0xFFFFFF) | (a > 255 ? 255u : a) << 24;
}

/* the GE format of a GS texture: indexed formats stay indexed (T8 / T4 + the GE CLUT), the rest become 8888 */
static inline int ge_tex_indexed(uint32_t psm)
{
    return psm == 0x13 || psm == 0x1B ? 8 : psm == 0x14 || psm == 0x24 || psm == 0x2C ? 4 : 0;
}

/* the whole texture (tw x th) of TEX0 into dst. Direct formats: 8888, alpha doubled. Indexed formats: one byte (T8)
   or one nibble (T4, low nibble = even x, as the GE reads it) per texel, row stride st texels - the GE applies the
   CLUT. Every texel is one GS memory read (tex_fetch per texel cost ~85 ms a texture). */
typedef struct { int o, n, lim, sh, clampw; } GeAxis;
static GeAxis ge_ax, ge_ay;                            /* the region of the texture being decoded / drawn */
static inline int ge_pow2(int n) { int p = 1; while (p < n) p <<= 1; return p; }
static GeAxis ge_axis(uint32_t wm, int32_t mn, int32_t mx, int full)
{
    GeAxis a = {0, full, -1, 0, wm == 1};
    if (wm == 3 && mn >= 0 && ((mn + 1) & mn) == 0 && !(mx & mn) && mn + 1 <= full) {
        a.o = mx; a.n = mn + 1;                         /* REGION_REPEAT: the tile (u & mask) | fix, repeated */
    } else if (wm == 2 && mx >= mn) {
        a.o = mn; a.n = ge_pow2(mx - mn + 1); a.lim = mx; a.sh = mn; a.clampw = 1;   /* REGION_CLAMP */
        if (a.n > 512) a.n = 512;
    }
    return a;
}
static void ge_region(const GsCtx *k, int tw, int th)
{
    uint64_t c = k->clamp;
    ge_ax = ge_axis((uint32_t)c & 3, (int32_t)((c >> 4) & 0x3FF), (int32_t)((c >> 14) & 0x3FF), tw);
    ge_ay = ge_axis((uint32_t)(c >> 2) & 3, (int32_t)((c >> 24) & 0x3FF), (int32_t)((c >> 34) & 0x3FF), th);
}
static inline uint32_t GX(int x) { x += ge_ax.o; return (uint32_t)(ge_ax.lim >= 0 && x > ge_ax.lim ? ge_ax.lim : x); }
static inline uint32_t GY(int y) { y += ge_ay.o; return (uint32_t)(ge_ay.lim >= 0 && y > ge_ay.lim ? ge_ay.lim : y); }
/* the decoded rectangle never reaches a REGION_CLAMP limit: GX / GY are plain offsets there */
#define GE_NOCLAMP(tw, th) ((ge_ax.lim < 0 || ge_ax.o + (tw) - 1 <= ge_ax.lim) && (ge_ay.lim < 0 || ge_ay.o + (th) - 1 <= ge_ay.lim))
static void ge_decode(const GsCtx *k, void *dst, int tw, int th, int st)
{
    uint64_t t = k->tex0;
    uint32_t tbp = t & 0x3FFF, tbw = (t >> 14) & 63, psm = (t >> 20) & 63;
    uint32_t *d = (uint32_t *)dst;
    uint8_t *b = (uint8_t *)dst;
    switch (psm) {
    case 0x00:
        if (GE_NOCLAMP(tw, th) && !(ge_ax.o & 7) && !(ge_ay.o & 7) && !(tw & 7) && !(th & 7)) {
            for (int by = 0; by < th; by += 8)             /* by 8x8 GS blocks (see the T8 case) */
                for (int bx = 0; bx < tw; bx += 8) {
                    uint32_t base = addr32(tbp, tbw, (uint32_t)(bx + ge_ax.o), (uint32_t)(by + ge_ay.o));
                    for (int yy = 0; yy < 8; yy++) {
                        uint32_t *row = d + (by + yy) * tw + bx;
                        const uint8_t *c32 = column32[yy];
                        for (int xx = 0; xx < 8; xx++) row[xx] = ge_a2(gsm[(base + c32[xx]) & (GS_MEM_BYTES / 4 - 1)]);
                    }
                }
            break;
        }
        for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) d[y * tw + x] = ge_a2(gsm[addr32(tbp, tbw, GX(x), GY(y))]);
        break;
    case 0x01: {
        uint32_t ta0 = texa & 0xFF, aem = (texa >> 15) & 1;
        uint32_t a = ta0 ? ta0 * 2 : 0xFF;
        if (a > 255) a = 255;
        for (int y = 0; y < th; y++)
            for (int x = 0; x < tw; x++) {
                uint32_t c = gsm[addr32(tbp, tbw, GX(x), GY(y))] & 0xFFFFFF;
                d[y * tw + x] = c | (aem && !c ? 0 : a) << 24;
            }
        break;
    }
    case 0x13:
        if (GE_NOCLAMP(tw, th) && !(ge_ax.o & 15) && !(ge_ay.o & 15) && !(tw & 15) && !(th & 15)) {
            /* by 16x16 GS blocks: one block address, then the column table (the per-texel addr8 cost ~4x more) */
            const uint8_t *g8 = (const uint8_t *)gsm;
            for (int by = 0; by < th; by += 16)
                for (int bx = 0; bx < tw; bx += 16) {
                    uint32_t base = addr8(tbp, tbw, (uint32_t)(bx + ge_ax.o), (uint32_t)(by + ge_ay.o));   /* column8[0][0] = 0 */
                    for (int yy = 0; yy < 16; yy++) {
                        uint8_t *row = b + (by + yy) * st + bx;
                        const uint8_t *c8 = column8[yy];
                        for (int xx = 0; xx < 16; xx++) row[xx] = g8[(base + c8[xx]) & (GS_MEM_BYTES - 1)];
                    }
                }
            break;
        }
        for (int y = 0; y < th; y++)
            for (int x = 0; x < tw; x++) b[y * st + x] = (uint8_t)rd_t8(addr8(tbp, tbw, GX(x), GY(y)));
        break;
    case 0x1B:
        for (int y = 0; y < th; y++)
            for (int x = 0; x < tw; x++) b[y * st + x] = (uint8_t)(gsm[addr32(tbp, tbw, GX(x), GY(y))] >> 24);
        break;
    case 0x14: case 0x24: case 0x2C: {
        int sh = psm == 0x24 ? 24 : 28;
        if (psm == 0x14 && GE_NOCLAMP(tw, th) && !(ge_ax.o & 31) && !(ge_ay.o & 15) && !(tw & 31) &&
            !(th & 15)) {                                  /* by 32x16 GS blocks (see the T8 case); d is zeroed */
            const uint8_t *g8 = (const uint8_t *)gsm;
            for (int by = 0; by < th; by += 16)
                for (int bx = 0; bx < tw; bx += 32) {
                    uint32_t base = addr4(tbp, tbw, (uint32_t)(bx + ge_ax.o), (uint32_t)(by + ge_ay.o));   /* column4[0][0] = 0 */
                    for (int yy = 0; yy < 16; yy++) {
                        uint8_t *r = b + (by + yy) * (st >> 1) + (bx >> 1);
                        const uint16_t *c4 = column4[yy];
                        for (int xx = 0; xx < 32; xx += 2) {
                            uint32_t a0 = (base + c4[xx]) & (GS_MEM_BYTES * 2 - 1), a1 = (base + c4[xx + 1]) & (GS_MEM_BYTES * 2 - 1);
                            uint32_t i0 = (g8[a0 >> 1] >> ((a0 & 1) * 4)) & 15, i1 = (g8[a1 >> 1] >> ((a1 & 1) * 4)) & 15;
                            r[xx >> 1] = (uint8_t)(i0 | i1 << 4);
                        }
                    }
                }
            break;
        }
        for (int y = 0; y < th; y++) {
            uint8_t *r = b + y * (st >> 1);
            for (int x = 0; x < tw; x++) {
                uint32_t i = psm == 0x14 ? rd_t4(addr4(tbp, tbw, GX(x), GY(y))) : (gsm[addr32(tbp, tbw, GX(x), GY(y))] >> sh) & 15;
                r[x >> 1] |= (uint8_t)(i << ((x & 1) * 4));
            }
        }
        break;
    }
    default: {                                             /* anything else: the general per-texel path */
        GsCtx kk = *k;
        kk.clamp = 0;
        for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) d[y * tw + x] = ge_a2(tex_fetch(&kk, (int32_t)GX(x), (int32_t)GY(y)));
    }
    }
}

/* texture pool memory (64-byte aligned). A full pool or cache syncs the GE and drops every texture: *flushed = 1 */
static uint8_t *ge_pool_alloc(uint32_t bytes, int *flushed)
{
    if (ge_ntex == GE_TEXCACHE || ge_texpool_used + bytes > ge_texpool_bytes) {
        if (ge_ntex == GE_TEXCACHE) ge_flush_full++; else ge_flush_pool++;
        ge_end();                                          /* the GE may still read the textures being dropped */
        ge_texcache_flush();
        ge_begin();
        ge_draw_bp = 0xFFFFFFFFu;
        *flushed = 1;
        if (bytes > ge_texpool_bytes) return NULL;
    }
    uint8_t *p = ge_texpool + ge_texpool_used;
    ge_texpool_used += (bytes + 63u) & ~63u;
    return p;
}

/* the cache entry of the current texture, or -1. An entry an upload overwrote is decoded again; when the texels and
   CLUT come out identical (the title screen uploads the same textures every frame) the old copy - already written
   back for the GE - is kept and the new memory given back. */
/* hash of GS memory blocks [lo, hi) (256 bytes each), read linearly: far cheaper than decoding the swizzled texels.
   The game reuses the same GS memory for different textures within a frame, so an upload over a texture usually
   puts the same bytes back; this tells it without a decode. */
static uint32_t ge_raw_hash(uint32_t lo, uint32_t hi)
{
    if (hi > 16384) hi = 16384;
    if (lo >= hi) return 0;
    const uint32_t *p = gsm + lo * 64, *e = gsm + hi * 64;
    uint32_t a = 0x9E3779B9u, b = 0x85EBCA6Bu;
    for (; p < e; p += 4) {
        a = (a ^ p[0]) * 0x01000193u + p[1];
        b = (b ^ p[2]) * 0x01000193u + p[3];
    }
    return a ^ (b * 0xC2B2AE35u);
}

static uint32_t ge_dec13824, ge_hit13824;
int hle_pack_write_file(const char *base, const void *data, uint32_t len);
static int ge_texture(const GsCtx *k)
{
    sw_mark_bp = 0xFFFFFFFFu;                          /* later software draws mark their target again */
    uint64_t t = k->tex0;
    uint32_t psm = (t >> 20) & 63;
    int tw = 1 << ((t >> 26) & 15), th = 1 << ((t >> 30) & 15);
    if (tw > 1024) tw = 1024;
    if (th > 1024) th = 1024;
    ge_region(k, tw, th);
    tw = ge_ax.n; th = ge_ay.n;
    if (tw > 512) tw = 512;
    if (th > 512) th = 512;
    int ix = ge_tex_indexed(psm);
    int st = ix == 8 ? (tw < 16 ? 16 : tw) : ix == 4 ? (tw < 32 ? 32 : tw) : tw;   /* GE rows: 16-byte multiples */
    uint32_t bytes = ix == 8 ? (uint32_t)(st * th) : ix == 4 ? (uint32_t)(st * th / 2) : (uint32_t)(tw * th) * 4u;
    uint32_t tbytes = (bytes + 15u) & ~15u;            /* CLUT after the texels, 16-byte aligned */
    int nclut = ix == 8 ? 256 : ix == 4 ? 16 : 0;
    uint64_t key = t & 0x1FFFFFFFFFFFFFFFull, key2 = texa;
    key2 ^= ((uint64_t)(uint32_t)(ge_ax.o | ge_ax.n << 10 | (ge_ax.lim & 0x3FF) << 21) * 0x9E3779B1ull) ^
            ((uint64_t)(uint32_t)(ge_ay.o | ge_ay.n << 10 | (ge_ay.lim & 0x3FF) << 21) * 0xC2B2AE3Dull << 13);
    if (nclut) {                                       /* the palette in use (GS CLUT buffer, CLD 0 keeps an older
                                                          one): part of the key, the same TEX0 may use another */
        uint32_t h = 2166136261u;
        for (int i = 0; i < nclut; i++) h = (h ^ clut_entry(k, (uint32_t)i)) * 16777619u;
        key2 ^= (uint64_t)h << 32;
    }
    int old = -1;
    for (int i = 0; i < ge_ntex; i++)
        if (ge_tex[i].key == key && ge_tex[i].key2 == key2) {
            if (!gs_written_since(ge_tex[i].lo, ge_tex[i].hi, ge_tex[i].gen) &&
                !gs_written_since(ge_tex[i].clo, ge_tex[i].chi, ge_tex[i].gen)) {
                ge_tex_hits++;
                if ((t & 0x3FFF) == 13824) ge_hit13824++;
                return i;
            }
            old = i;
            break;
        }
    uint32_t t_d = GS_NOW();
    uint32_t lo, hi, cbp = (t >> 37) & 0x3FFF;
    gs_block_range(t & 0x3FFF, (t >> 14) & 63, psm == 0x13 || psm == 0x14 ? psm : 0, 0, (uint32_t)(ge_ay.o + th), &lo, &hi);
    uint32_t rh = ge_raw_hash(lo, hi) ^ (nclut ? ge_raw_hash(cbp, cbp + 32) * 31u : 0);
    if (old >= 0 && ge_tex[old].rh == rh) {            /* the same GS bytes as when decoded: nothing to do */
        ge_tex[old].gen = gs_gen;
        ge_tex_same++;
        us_decode += GS_NOW() - t_d;
        return old;
    }
    uint32_t used0 = ge_texpool_used;
    int flushed = 0;
    uint8_t *d = ge_pool_alloc(tbytes + (uint32_t)nclut * 4u, &flushed);
    if (!d) return -1;
    if (flushed) { old = -1; used0 = 0; }
    uint32_t *clut = nclut ? (uint32_t *)(d + tbytes) : NULL;
    if (ix == 4) memset(d, 0, bytes);
    { uint32_t t_x = GS_NOW(); ge_decode(k, d, tw, th, st); uint32_t dt = GS_NOW() - t_x;
      int pi = psm == 0 ? 0 : psm == 0x13 ? 1 : psm == 0x14 ? 2 : 3; ge_dec_us[pi] += dt; ge_dec_n[pi]++; ge_dec_px[pi] += (uint32_t)(tw * th); }
    for (int i = 0; i < nclut; i++) clut[i] = ge_a2(clut_entry(k, (uint32_t)i));
    if (old >= 0 && !memcmp(ge_tex[old].data, d, bytes) &&
        (!nclut || !memcmp(ge_tex[old].clut, clut, (uint32_t)nclut * 4u))) {
        ge_texpool_used = used0;                       /* unchanged: the GE keeps reading the old copy */
        ge_tex[old].gen = gs_gen;
        ge_tex[old].rh = rh;
        ge_tex_same++;
        us_decode += GS_NOW() - t_d;
        return old;
    }
    (void)used0;
    if (old >= 0) { ge_tex[old].key = ~0ull; ge_tex_stale++; }   /* changed (its memory is freed at the next reset) */
    sceKernelDcacheWritebackRange(d, tbytes + (uint32_t)nclut * 4u);
    us_decode += GS_NOW() - t_d;
    int e = ge_ntex++;
    ge_tex[e].key = key; ge_tex[e].key2 = key2; ge_tex[e].data = d; ge_tex[e].clut = clut;
    ge_tex[e].w = tw; ge_tex[e].h = th; ge_tex[e].st = st; ge_tex[e].ix = ix; ge_tex[e].nclut = nclut;
    ge_tex[e].gen = gs_gen;
    ge_tex[e].lo = lo; ge_tex[e].hi = hi; ge_tex[e].rh = rh;
    ge_tex[e].clo = nclut ? cbp : 0;
    ge_tex[e].chi = nclut ? cbp + 32 : 0;
    ge_tex_decodes++;
    if ((t & 0x3FFF) == 13824) {
        ge_dec13824++;
    }
    ge_dec_bytes += tbytes;
    if (ge_dec_logged < 60 && ge_tex_decodes > 2000) {  /* the title screen: what keeps being decoded */
        ge_dec_logged++;
        LOG("GE: decode #%u psm %02x %dx%d %u bytes tbp %u cbp %u (%s), pool %u KB, %d entries\n", ge_tex_decodes,
            psm, tw, th, tbytes, (uint32_t)(t & 0x3FFF), cbp, old >= 0 ? "changed" : "miss", ge_texpool_used >> 10, ge_ntex);
    }
    return e;
}

/* the GS state of one primitive -> GE state. Returns 0 when the primitive cannot be drawn. *uvs: texel scale */
static int ge_setup(const GsCtx *k, int tex, float *usc, float *vsc)
{
    ge_bat_flush();
    ge_bat_valid = 0;
    if (!ge_init()) return 0;
    ge_begin();
    if (sceGuCheckList() > GE_LIST_BYTES - 16384) {        /* the list is nearly full (thousands of VU1 primitives a
                                                              frame): the GE draws what it has, the other list goes on
                                                              (sceGuGetMemory does not check the end of the list) */
        ge_end();
        ge_begin();
        ge_list_flushes++;
    }
    uint64_t fr = k->frame;
    uint32_t fbp = (fr & 0x1FF) * 32, fpsm = (fr >> 24) & 63, fbmsk = (uint32_t)(fr >> 32);
    if (fpsm != 0 && fpsm != 1) return 0;
    /* small render targets (FBW <= 4: 256 px or less) go to the software rasteriser, i.e. into GS memory: Kingdom
       Hearts draws 256x256 CT32 buffers (0xe800 = 14848, 0xd800 = 13824) and then reads them back as T8 / T4 textures
       and as a CLUT - data the GE (VRAM) never gives to GS memory (the field showed specks on black) */
    if (((fr >> 16) & 63) <= 4) return 0;
    /* the texture first: decoding it may close and reopen the display list (texture pool reuse) */
    int fs = -1, tix = -1;
    if (tex) {
        uint32_t tpsm = (uint32_t)(k->tex0 >> 20) & 63;     /* render to texture only for a colour format: a T8 /
                                                              T4 view of the same address (KH's CT32-uploaded
                                                              indexed textures) is decoded from GS memory */
        fs = (tpsm == 0 || tpsm == 1 || tpsm == 2 || tpsm == 10) ? ge_slot_of(k->tex0 & 0x3FFF, 0) : -1;
        if (GE_T4_SOFTWARE && fs < 0 && ((k->tex0 >> 20) & 63) == 0x14) return 0;   /* TEST: T4 in software */
        if (fs < 0 && (tix = ge_texture(k)) < 0) return 0;
    }
    int s = ge_slot_of(fbp, 1);
    if (ge_draw_bp != fbp) {
        sceGuDrawBufferList(GU_PSM_8888, ge_slot_vram(s), 512);
        sceGuOffset(2048 - 240, 2048 - 136);
        sceGuViewport(2048, 2048, 480, 272);
        ge_draw_bp = fbp;
    }
    if (ge_zclear_pending) {                               /* a new frame: depth 0 (= farthest, GS GEQUAL) */
        sceGuScissor(0, 0, 480, 272);
        sceGuClearDepth(0);
        sceGuClear(GU_DEPTH_BUFFER_BIT);
        ge_zclear_pending = 0;
    }
    if (fpsm == 1) fbmsk |= 0xFF000000u;
    sceGuPixelMask(fbmsk);
    {                                                      /* depth: TEST.ZTE / ZTST, ZBUF.ZMSK */
        uint64_t tz = k->test;
        int zte = (int)(tz >> 16) & 1, ztst = (int)(tz >> 17) & 3, zmsk = (int)(k->zbuf >> 32) & 1;
        /* ATE with ATST NEVER and AFAIL FB_ONLY (1) / RGB_ONLY (3): every pixel fails the alpha test, so the GS writes
           colour only - never Z. KH draws the field's backdrop this way (z up to 0x11d38); writing its depth made the
           stained-glass floor (ZTST GEQUAL) fail under it: the black floor and wedges near the camera. */
        if ((tz & 1) && ((tz >> 1) & 7) == 0 && (((tz >> 12) & 3) == 1 || ((tz >> 12) & 3) == 3)) zmsk = 1;
        if (zte && ztst == 0) { ge_znever++; return 0; }    /* NEVER: nothing is drawn */
        if (zte) {
            sceGuEnable(GU_DEPTH_TEST);
            sceGuDepthFunc(ztst == 1 ? GU_ALWAYS : ztst == 2 ? GU_GEQUAL : GU_GREATER);
            sceGuDepthMask(zmsk ? GU_TRUE : GU_FALSE);       /* GU_TRUE = no depth writes */
            ge_ztested++;
        } else {
            sceGuDisable(GU_DEPTH_TEST);
            sceGuDepthMask(GU_TRUE);
        }
    }
    uint64_t sc = k->scissor;
    int x0 = (int)((sc & 0x7FF) * GE_SX), x1 = (int)((((sc >> 16) & 0x7FF) + 1) * GE_SX);
    int y0 = (int)(((sc >> 32) & 0x7FF) * GE_SY), y1 = (int)((((sc >> 48) & 0x7FF) + 1) * GE_SY);
    sceGuScissor(x0, y0, x1 > 480 ? 480 : x1, y1 > 272 ? 272 : y1);
    /* alpha blending */
    if ((prim >> 6) & 1) {
        uint64_t al = k->alpha;
        uint32_t A = al & 3, B = (al >> 2) & 3, C = (al >> 4) & 3, D = (al >> 6) & 3, fx = (uint32_t)((al >> 32) & 0xFF) * 2;
        if (fx > 255) fx = 255;
        uint32_t fix = fx | fx << 8 | fx << 16, ifix = (255 - fx) | (255 - fx) << 8 | (255 - fx) << 16;
        sceGuEnable(GU_BLEND);
        if (A == 0 && B == 1 && C == 0 && D == 1) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        else if (A == 0 && B == 2 && C == 0 && D == 1) sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFF);
        else if (A == 0 && B == 1 && C == 2 && D == 1) sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, fix, ifix);
        else if (A == 0 && B == 2 && C == 2 && D == 1) sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, fix, 0xFFFFFF);
        else if (A == 0 && B == 2 && C == 2 && D == 2) sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, fix, 0);
        else if (A == 1 && B == 0 && C == 0 && D == 0) sceGuBlendFunc(GU_ADD, GU_ONE_MINUS_SRC_ALPHA, GU_SRC_ALPHA, 0, 0);
        else if (A == 1 && B == 0 && C == 0 && D == 2)     /* (Cd - Cs) * As = Cd*As - Cs*As */
            sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_SRC_ALPHA, GU_SRC_ALPHA, 0, 0);
        else if (A == 2 && B == 0 && C == 0 && D == 1)
            sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFF);
        else {
            sceGuDisable(GU_BLEND);
            if (ge_unsupported_blend++ < 8) LOG("GE: ALPHA A%u B%u C%u D%u not mapped - drawn unblended\n", A, B, C, D);
        }
    } else
        sceGuDisable(GU_BLEND);
    /* alpha test */
    uint64_t te = k->test;
    uint32_t afail = (uint32_t)(te >> 12) & 3;
    /* AFAIL FB_ONLY / RGB_ONLY: a failing pixel still writes its colour (only Z / alpha are kept) - without Z here the
       test does not apply. Kingdom Hearts draws its 3D scene with ATST NEVER + AFAIL FB_ONLY (colour, no Z write). */
    if ((te & 1) && afail != 1 && afail != 3) {
        static const int fn[8] = {GU_NEVER, GU_ALWAYS, GU_LESS, GU_LEQUAL, GU_EQUAL, GU_GEQUAL, GU_GREATER, GU_NOTEQUAL};
        uint32_t aref = ((te >> 4) & 0xFF) * 2;
        sceGuEnable(GU_ALPHA_TEST);
        sceGuAlphaFunc(fn[(te >> 1) & 7], aref > 255 ? 255 : (int)aref, 0xFF);
    } else
        sceGuDisable(GU_ALPHA_TEST);
    *usc = *vsc = 1.0f;
    if (!tex) { sceGuDisable(GU_TEXTURE_2D); return 1; }
    uint64_t t = k->tex0;
    uint32_t tfx = (t >> 35) & 3, tcc = (t >> 34) & 1;
    sceGuEnable(GU_TEXTURE_2D);
    if (fs >= 0) {                                         /* render to texture: the surface in VRAM */
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, 512, 512, 512, (void *)(0x04000000u + (uint32_t)(uintptr_t)ge_slot_vram(fs)));
        *usc = GE_SX; *vsc = GE_SY;
    } else {
        int ix = ge_tex[tix].ix;
        if (ix) {                                          /* indexed: the GE looks the texels up in the CLUT */
            sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
            sceGuClutLoad(ge_tex[tix].nclut / 8, ge_tex[tix].clut);
        }
        sceGuTexMode(ix == 8 ? GU_PSM_T8 : ix == 4 ? GU_PSM_T4 : GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, ge_tex[tix].w, ge_tex[tix].h, ge_tex[tix].st, ge_tex[tix].data);
    }
    sceGuTexFunc(tfx == 1 ? GU_TFX_REPLACE : GU_TFX_MODULATE, tcc ? GU_TCC_RGBA : GU_TCC_RGB);
    if (fs >= 0) { GeAxis z = {0, 512, -1, 0, 0}; ge_ax = ge_ay = z; ge_ax.clampw = (k->clamp & 3) == 1;
                   ge_ay.clampw = ((k->clamp >> 2) & 3) == 1; }
    sceGuTexWrap(ge_ax.clampw ? GU_CLAMP : GU_REPEAT, ge_ay.clampw ? GU_CLAMP : GU_REPEAT);
    {                                                      /* TEX1 MMAG (bit 5) / MMIN (bits 6-8): bilinear when asked
                                                              (KH's 64x64 detail tiles: TEX1 0x60); mip levels: LINEAR */
        uint32_t mmag = (uint32_t)(k->tex1 >> 5) & 1, mmin = (uint32_t)(k->tex1 >> 6) & 7;
        int lin_min = mmin == 1 || mmin == 3 || mmin == 5;
        sceGuTexFilter(lin_min ? GU_LINEAR : GU_NEAREST, mmag ? GU_LINEAR : GU_NEAREST);
    }
    sceGuTexFlush();
    return 1;
}

/* texel coordinates of a vertex (UV in 1/16 texel with FST, else STQ normalised) */
static inline void ge_uv(const GsCtx *k, const Vtx *v, float usc, float vsc, float *u, float *vv)
{
    if ((prim >> 8) & 1) { *u = v->u / 16.0f; *vv = v->v / 16.0f; }
    else {
        float tw = (float)(1 << ((k->tex0 >> 26) & 15)), th = (float)(1 << ((k->tex0 >> 30) & 15));
        float q = v->q != 0.0f ? v->q : 1.0f;
        *u = v->s / q * tw; *vv = v->t / q * th;
    }
    *u -= (float)ge_ax.sh; *vv -= (float)ge_ay.sh;          /* REGION_CLAMP: the rectangle starts at MIN */
    *u *= usc; *vv *= vsc;
}

static void ge_vertex(GeVtx *o, const GsCtx *k, const Vtx *v, uint32_t c, int tex, float usc, float vsc)
{
    int32_t ox = k->xyoffset & 0xFFFF, oy = (k->xyoffset >> 32) & 0xFFFF;
    o->x = (v->x - ox) / 16.0f * GE_SX;
    o->y = (v->y - oy) / 16.0f * GE_SY;
    {                                                      /* GS z (Z24 / Z32 / Z16) -> 16-bit GE depth: the scene's
                                                              values are small (0x3f0..0x6bb): saturate, no scale */
        uint32_t zpsm = (uint32_t)(k->zbuf >> 24) & 15, z = v->z;
        if (zpsm == 2 || zpsm == 10) z &= 0xFFFFu;
        else z >>= 1;                                      /* Z24 / Z32: the field's floor near the camera reaches
                                                              0x11d38 - saturated, its triangles were not drawn */
        o->z = (float)(z > 0xFFFEu ? 0xFFFEu : z);
    }
    o->c = ge_dbl(c);
    o->u = o->v = 0.0f;
    if (tex) ge_uv(k, v, usc, vsc, &o->u, &o->v);
}


static int ge_sprite(const Vtx *a, const Vtx *b)
{
    const GsCtx *k = cur_ctx();
    int tex = textured();
    float usc, vsc;
    if (!ge_setup(k, tex, &usc, &vsc)) return 0;
    GeVtx *v = (GeVtx *)sceGuGetMemory(2 * sizeof(GeVtx));
    ge_vertex(&v[0], k, a, b->c, tex, usc, vsc);
    ge_vertex(&v[1], k, b, b->c, tex, usc, vsc);
    {                                                      /* DIAG: the copy of the scene to the displayed buffer */
        static uint32_t logged;
        if (frames_shown > 2400 && (k->frame & 0x1FF) == 0 && logged < 6) {
            logged++;
            uint64_t sc = k->scissor;
            LOG("GEDIAG: sprite into bp 0: GE (%.1f,%.1f)-(%.1f,%.1f) uv (%.1f,%.1f)-(%.1f,%.1f) colour %08x, tex %d "
                "(tbp %u slot %d), TFX %u TCC %u, scissor %u-%u x %u-%u, FRAME %llx, draw slot %d\n", v[0].x, v[0].y,
                v[1].x, v[1].y, v[0].u, v[0].v, v[1].u, v[1].v, v[1].c, tex, (unsigned)(k->tex0 & 0x3FFF),
                ge_slot_of(k->tex0 & 0x3FFF, 0), (unsigned)((k->tex0 >> 35) & 3), (unsigned)((k->tex0 >> 34) & 1),
                (unsigned)(sc & 0x7FF), (unsigned)((sc >> 16) & 0x7FF), (unsigned)((sc >> 32) & 0x7FF),
                (unsigned)((sc >> 48) & 0x7FF), (unsigned long long)k->frame, ge_slot_of(0, 0));
        }
    }
    sceGuDrawArray(GU_SPRITES, GE_VFMT, 2, 0, v);
    ge_draws++;
    return 1;
}

/* the surface the GE draws (480 x 272 VRAM surfaces): triangles reaching far outside it are clipped to it */
#define GE_CLIP_W 480.0f
#define GE_CLIP_H 272.0f
static inline float ge_edge(const GeVtx *v, int axis)
{ return axis == 0 ? v->x : axis == 1 ? v->y : axis == 2 ? GE_CLIP_W - v->x : GE_CLIP_H - v->y; }
static inline int ge_inside(const GeVtx *v) { return v->x >= 0.0f && v->y >= 0.0f && v->x <= GE_CLIP_W && v->y <= GE_CLIP_H; }
/* the triangle clipped to the surface (see ge_triangle): the polygon in p (up to 7 vertices), its vertex count */
static int ge_clip(const GeVtx *t3, GeVtx *p, int gouraud)
{
    p[0] = t3[0]; p[1] = t3[1]; p[2] = t3[2];
    if (ge_inside(&t3[0]) && ge_inside(&t3[1]) && ge_inside(&t3[2])) return 3;
    GeVtx q[8];
    int n = 3;
    for (int axis = 0; axis < 4 && n >= 3; axis++) {
        int m = 0;
        for (int i = 0; i < n; i++) {
            const GeVtx *s = &p[i], *e = &p[(i + 1) % n];
            float ds = ge_edge(s, axis), de = ge_edge(e, axis);
            if (ds >= 0.0f) q[m++] = *s;
            if ((ds >= 0.0f) != (de >= 0.0f)) {
                float f = ds / (ds - de);
                GeVtx r;
                r.x = s->x + (e->x - s->x) * f; r.y = s->y + (e->y - s->y) * f; r.z = s->z + (e->z - s->z) * f;
                r.u = s->u + (e->u - s->u) * f; r.v = s->v + (e->v - s->v) * f;
                uint32_t cc = 0;
                for (int sh = 0; sh < 32; sh += 8) {
                    float cs = (float)((s->c >> sh) & 0xFF), ce = (float)((e->c >> sh) & 0xFF);
                    cc |= (uint32_t)(cs + (ce - cs) * f + 0.5f) << sh;
                }
                r.c = gouraud ? cc : t3[2].c;
                if (axis == 0) r.x = 0.0f; else if (axis == 1) r.y = 0.0f; else if (axis == 2) r.x = GE_CLIP_W; else r.y = GE_CLIP_H;
                q[m++] = r;
            }
        }
        n = m;
        for (int i = 0; i < n; i++) p[i] = q[i];
    }
    return n;
}
static int ge_triangle(const Vtx *a, const Vtx *b, const Vtx *c)
{
    const GsCtx *k = cur_ctx();
    if (((k->frame >> 16) & 63) <= 4) return 0;         /* small render targets: software (see ge_setup), no GE setup */
    int tex = textured(), gouraud = (prim >> 3) & 1;
    float usc, vsc;
    {                                                      /* DIAG: ge_skip.txt "prim tbp" skips those triangles */
        static int rd; static unsigned sp = 0xFFFF, st = 0xFFFF, sm = 0;
        if (!rd) { rd = 1; SceUID f = sceIoOpen("umd0:/ge_skip.txt", PSP_O_RDONLY, 0);
                   if (f >= 0) { char b[32] = {0}; sceIoRead(f, b, 31); sceIoClose(f); sscanf(b, "%x %u %u", &sp, &st, &sm);
                                 LOG("GESKIP: prim %x tbp %u mode %u\n", sp, st, sm); } }
        if (sm == 5 && (prim & 0x7FF) != sp && (prim & 0x7FF) != 0x23d && (k->frame & 0x1FF) * 32 == 6656) return 1;   /* only that layer (+ fans) in the scene */
        if ((prim & 0x7FF) == sp && (st == 0xFFFF || (k->tex0 & 0x3FFF) == st)) {
            if (sm == 0) return 1;
            if (!ge_setup(k, tex, &usc, &vsc)) { static unsigned nf; if (nf++ < 40) LOG("GESETUPFAIL: tbp %u psm %02x tex0 %llx clamp %llx\n", (unsigned)(k->tex0 & 0x3FFF), (unsigned)((k->tex0 >> 20) & 63), (unsigned long long)k->tex0, (unsigned long long)k->clamp); return 0; }
            if (sm == 1) sceGuDisable(GU_ALPHA_TEST);
            if (sm == 2) sceGuDisable(GU_DEPTH_TEST);
            if (sm == 3) { sceGuDisable(GU_TEXTURE_2D); tex = 0; }
            if (sm == 4) {
                static unsigned nlog;
                GeVtx t3[3];
                ge_vertex(&t3[0], k, a, a->c, tex, usc, vsc); ge_vertex(&t3[1], k, b, b->c, tex, usc, vsc);
                ge_vertex(&t3[2], k, c, c->c, tex, usc, vsc);
                if (nlog < 120 && frames_shown >= 60 && (t3[0].y + t3[1].y + t3[2].y > 540.0f && t3[0].x + t3[1].x + t3[2].x > 180.0f && t3[0].x + t3[1].x + t3[2].x < 1260.0f)) {
                    nlog++;
                    LOG("GETRI: f %u sc %llx xyoff %llx | %.1f,%.1f,%.0f uv %.1f,%.1f | %.1f,%.1f,%.0f uv %.1f,%.1f | %.1f,%.1f,%.0f uv %.1f,%.1f | c %08x q %g %g %g\n",
                        frames_shown, (unsigned long long)k->scissor, (unsigned long long)k->xyoffset,
                        t3[0].x, t3[0].y, t3[0].z, t3[0].u, t3[0].v, t3[1].x, t3[1].y, t3[1].z, t3[1].u, t3[1].v,
                        t3[2].x, t3[2].y, t3[2].z, t3[2].u, t3[2].v, t3[0].c, a->q, b->q, c->q);
                }
            }
            goto set;
        }
    }
    {
        uint64_t key[12] = {k->frame, k->zbuf, k->tex0, k->tex1, k->clamp, k->alpha, k->test, k->scissor, texa,
                            (prim & 0x7F8) | (uint64_t)tex << 32 | (uint64_t)(k == &ctx[1]) << 33, gs_gen,
                            (uint64_t)ge_zclear_pending};
        if (ge_bat_valid && ge_open && !memcmp(key, ge_bat_key, sizeof key)) {
            usc = ge_bat_usc; vsc = ge_bat_vsc;
            goto batch;
        }
        if (!ge_setup(k, tex, &usc, &vsc)) return 0;
        ge_bat_setups++;
        sceGuShadeModel(gouraud ? GU_SMOOTH : GU_FLAT);
        memcpy(ge_bat_key, key, sizeof key);
        ge_bat_key[10] = gs_gen; ge_bat_key[11] = (uint64_t)ge_zclear_pending;
        ge_bat_usc = usc; ge_bat_vsc = vsc;
        ge_bat_valid = 1;
    }
batch:
    {
        GeVtx t3[3];
        ge_vertex(&t3[0], k, a, gouraud ? a->c : c->c, tex, usc, vsc);
        ge_vertex(&t3[1], k, b, gouraud ? b->c : c->c, tex, usc, vsc);
        ge_vertex(&t3[2], k, c, c->c, tex, usc, vsc);
        GeVtx p[8];
        int n = ge_clip(t3, p, gouraud);
        if (n < 3) { ge_draws++; return 1; }
        if (ge_bat_n + (n - 2) * 3 > GE_BAT_MAX) {
            ge_bat_flush();
            if (sceGuCheckList() > GE_LIST_BYTES - 16384) ge_bat_valid = 0;   /* list nearly full: full setup next */
        }
        for (int i = 1; i + 1 < n; i++) {
            ge_bat[ge_bat_n++] = p[0]; ge_bat[ge_bat_n++] = p[i]; ge_bat[ge_bat_n++] = p[i + 1];
        }
        if (n > 3) ge_clipped++;
        ge_bat_tris++;
        ge_draws++;
        if (!ge_bat_valid) ge_bat_flush();
        return 1;
    }
set:
    sceGuShadeModel(gouraud ? GU_SMOOTH : GU_FLAT);
    GeVtx t3[3];
    ge_vertex(&t3[0], k, a, gouraud ? a->c : c->c, tex, usc, vsc);
    ge_vertex(&t3[1], k, b, gouraud ? b->c : c->c, tex, usc, vsc);
    ge_vertex(&t3[2], k, c, c->c, tex, usc, vsc);
    if (ge_inside(&t3[0]) && ge_inside(&t3[1]) && ge_inside(&t3[2])) {
        GeVtx *v = (GeVtx *)sceGuGetMemory(3 * sizeof(GeVtx));
        v[0] = t3[0]; v[1] = t3[1]; v[2] = t3[2];
        sceGuDrawArray(GU_TRIANGLES, GE_VFMT, 3, 0, v);
    } else {
        /* the GE in through mode (2D) does not draw vertices left of / above the surface (negative x / y): the field's
           floor near the camera reaches x = -236, so its triangles vanished (black wedges). Clip at x = 0 and y = 0
           (attributes are interpolated linearly in screen space, as the GE does) and draw the polygon as a fan. */
        GeVtx p[8], q[8];
        int n = 3;
        p[0] = t3[0]; p[1] = t3[1]; p[2] = t3[2];
        for (int axis = 0; axis < 4 && n >= 3; axis++) {
            int m = 0;
            for (int i = 0; i < n; i++) {
                const GeVtx *s = &p[i], *e = &p[(i + 1) % n];
                float ds = ge_edge(s, axis), de = ge_edge(e, axis);
                if (ds >= 0.0f) q[m++] = *s;
                if ((ds >= 0.0f) != (de >= 0.0f)) {
                    float f = ds / (ds - de);
                    GeVtx r;
                    r.x = s->x + (e->x - s->x) * f; r.y = s->y + (e->y - s->y) * f; r.z = s->z + (e->z - s->z) * f;
                    r.u = s->u + (e->u - s->u) * f; r.v = s->v + (e->v - s->v) * f;
                    uint32_t cc = 0;
                    for (int sh = 0; sh < 32; sh += 8) {
                        float cs = (float)((s->c >> sh) & 0xFF), ce = (float)((e->c >> sh) & 0xFF);
                        cc |= (uint32_t)(cs + (ce - cs) * f + 0.5f) << sh;
                    }
                    r.c = gouraud ? cc : s->c;
                    if (axis == 0) r.x = 0.0f; else if (axis == 1) r.y = 0.0f; else if (axis == 2) r.x = GE_CLIP_W; else r.y = GE_CLIP_H;
                    q[m++] = r;
                }
            }
            n = m;
            for (int i = 0; i < n; i++) p[i] = q[i];
        }
        if (n < 3) { ge_draws++; return 1; }               /* wholly off the surface */
        GeVtx *v = (GeVtx *)sceGuGetMemory((uint32_t)n * sizeof(GeVtx));
        for (int i = 0; i < n; i++) { v[i] = p[i]; if (!gouraud) v[i].c = t3[2].c; }
        sceGuDrawArray(GU_TRIANGLE_FAN, GE_VFMT, n, 0, v);
        ge_clipped++;
    }
    ge_draws++;
    return 1;
}

static int ge_line(const Vtx *a, const Vtx *b)
{
    const GsCtx *k = cur_ctx();
    int tex = textured();
    float usc, vsc;
    if (!ge_setup(k, tex, &usc, &vsc)) return 0;
    GeVtx *v = (GeVtx *)sceGuGetMemory(2 * sizeof(GeVtx));
    ge_vertex(&v[0], k, a, ((prim >> 3) & 1) ? a->c : b->c, tex, usc, vsc);
    ge_vertex(&v[1], k, b, b->c, tex, usc, vsc);
    sceGuDrawArray(GU_LINES, GE_VFMT, 2, 0, v);
    ge_draws++;
    return 1;
}

static int ge_point(const Vtx *a)
{
    Vtx b = *a;
    b.x += 16; b.y += 16;
    return ge_sprite(a, &b);
}

/* VBlank: finish the frame's list, show the surface of the displayed frame buffer. Returns the 8888 pixels shown
   (uncached VRAM) or NULL. */
static uint32_t *ge_present(uint32_t disp_bp)
{
    if (!ge_ok) return NULL;
    ge_end();
    ge_frame++;
    if (ge_frame % 120 == 0) {                         /* DIAG: batching */
        static uint32_t pt, ps, pd;
        LOG("GEBATCH: frame %u: %u triangles, %u setups, %u batch draws (last 120 frames)\n", ge_frame, ge_bat_tris - pt,
            ge_bat_setups - ps, ge_bat_draws - pd);
        pt = ge_bat_tris; ps = ge_bat_setups; pd = ge_bat_draws;
        static uint32_t qd, qh, qs, qst, qf, qp, qb;
        LOG("GETEX: decodes %u (%u KB), hits %u, same %u, stale %u, flushes full %u pool %u\n", ge_tex_decodes - qd,
            (uint32_t)((ge_dec_bytes - qb) >> 10), ge_tex_hits - qh, ge_tex_same - qs, ge_tex_stale - qst, ge_flush_full - qf, ge_flush_pool - qp);
        LOG("GEDEC: ct32 %u/%u kpx/%u ms, t8 %u/%u/%u, t4 %u/%u/%u, other %u/%u/%u\n", ge_dec_n[0], ge_dec_px[0] >> 10, ge_dec_us[0] / 1000,
            ge_dec_n[1], ge_dec_px[1] >> 10, ge_dec_us[1] / 1000, ge_dec_n[2], ge_dec_px[2] >> 10, ge_dec_us[2] / 1000,
            ge_dec_n[3], ge_dec_px[3] >> 10, ge_dec_us[3] / 1000);
        for (int i = 0; i < 4; i++) ge_dec_us[i] = ge_dec_n[i] = ge_dec_px[i] = 0;
        qd = ge_tex_decodes; qh = ge_tex_hits; qs = ge_tex_same; qst = ge_tex_stale; qf = ge_flush_full; qp = ge_flush_pool; qb = (uint32_t)ge_dec_bytes;
    }
    ge_zclear_pending = 1;
    int s = ge_slot_of(disp_bp, 0);
    if (s < 0) return NULL;
    void *vram = (void *)(0x04000000u + (uint32_t)(uintptr_t)ge_slot_vram(s));
    sceDisplaySetFrameBuf(vram, 512, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
    return (uint32_t *)(0x44000000u + (uint32_t)(uintptr_t)ge_slot_vram(s));
}

/* the pixels of the displayed surface as the GE drew them, copied to RAM by the GE itself: an emulator with a hardware
   renderer (PPSSPP) keeps the frame buffer on the host GPU, so a CPU read of VRAM can see zeros */
static uint32_t *ge_readback_surface(uint32_t disp_bp)
{
    int s = ge_slot_of(disp_bp, 0);
    if (!ge_ok || s < 0 || !ge_readback) return NULL;
    sceGuStart(GU_DIRECT, ge_list[ge_cur_list]);
    sceGuCopyImage(GU_PSM_8888, 0, 0, 480, 272, 512, (void *)(0x04000000u + (uint32_t)(uintptr_t)ge_slot_vram(s)),
                   0, 0, 512, ge_readback);
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(0, 0);
    ge_cur_list ^= 1;
    sceKernelDcacheInvalidateRange(ge_readback, GE_SLOT_BYTES);
    return ge_readback;
}

static void ge_report(void)
{
    LOG("GE: %u primitives, %u texture decodes, %u cache hits, %u stale (overwritten by uploads), %u re-uploaded "
        "unchanged (kept), %u frames, %u unmapped blends\n", ge_draws, ge_tex_decodes, ge_tex_hits, ge_tex_stale,
        ge_tex_same, ge_frame, ge_unsupported_blend);
    LOG("GE: texture cache flushes %u (entries full) + %u (pool full), %u MB decoded\n", ge_flush_full, ge_flush_pool,
        (uint32_t)(ge_dec_bytes >> 20));
}
#endif
